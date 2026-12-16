// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "consumo/LocalTime.h"
#include "medidor/MeterReader.h"
#include "medidor/VoltageLimits.h"

#include <array>
#include <mutex>

namespace fasor {

// Uma tensão fora da faixa adequada, do começo até voltar
struct VoltageEvent {
    int phase = 0;                                // 0 a 2: v_a, v_b e v_c
    bool high = false;                            // acima, ou abaixo
    VoltageBand worst = VoltageBand::Precarious;  // a pior faixa a que chegou
    double extreme = 0;                           // a tensão mais distante da adequada
    LocalTime start{}, last{};                    // last: o fim, ou a última leitura fora da faixa se ainda está aberta
    bool open = true;
    VoltageBand now = VoltageBand::Adequate;      // a da última leitura; não é gravada
};

// Classifica as tensões de um medidor e abre uma ocorrência quando uma delas fica fora da faixa por alguns
// segundos, em leituras seguidas. Só fecha depois de um minuto de volta: perto do limite, a tensão entra e sai a
// toda hora. Pode ser usada de várias threads.
class VoltageWatch {
public:
    static constexpr std::chrono::seconds kHold{5}, kReturn{60};

    // interval é o maior entre duas leituras: um espaço bem maior que ele encerra as ocorrências.
    VoltageWatch(VoltageLimits limits, std::chrono::seconds interval);

    // at mede a duração: o relógio do computador pode ser acertado no meio dela.
    void add(const RegisterMap& map, const std::vector<double>& values, LocalTime time, std::chrono::steady_clock::time_point at);
    void finish(); // encerra tudo e ignora as leituras seguintes

    std::vector<VoltageEvent> active() const;
    std::vector<VoltageEvent> take(); // as que mudaram desde a última chamada, para gravar
    bool takeAlarm();                 // verdadeiro uma vez, quando uma ocorrência começa ou vira crítica

private:
    using Clock = std::chrono::steady_clock;
    struct Candidate {
        VoltageEvent event;
        Clock::time_point since;
    };
    struct Phase {
        std::optional<VoltageEvent> event;
        std::optional<Candidate> candidate;                               // fora da faixa há pouco tempo
        std::optional<std::pair<LocalTime, Clock::time_point>> returning; // de volta há pouco tempo
        Clock::time_point written;
    };
    void change(Phase& phase, Clock::time_point at);
    void close(Phase& phase, LocalTime end, Clock::time_point at);

    const VoltageLimits m_limits;
    const std::chrono::seconds m_gap;
    mutable std::mutex m_mutex;
    std::array<Phase, 3> m_phases;
    std::optional<Clock::time_point> m_last;
    std::vector<VoltageEvent> m_changed;
    bool m_alarm = false, m_finished = false;
};

} // namespace fasor
