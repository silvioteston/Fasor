// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "medidor/PolarityWatch.h"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

namespace fasor {

enum class MeterState {
    Connecting,  // ainda sem resultado
    Online,
    Offline,     // sem resposta, recusado ou queda de conexão
    ModbusError, // responde, mas com código de erro
    Disabled,    // monitoramento desativado pelo usuário: não há leitor
};

struct MeterSnapshot {
    MeterState state = MeterState::Connecting;
    std::string message;         // motivo, quando Offline ou ModbusError
    std::optional<Reading> last; // última leitura boa, mesmo que o medidor tenha caído
    std::chrono::steady_clock::time_point lastAt;
    std::string reversedPhases;  // "B e C": potência negativa persistente, possível TC invertido
};

// Lê um medidor em sua própria thread, no intervalo pedido, e tenta de novo quando ele cai.
class MeterWorker {
public:
    MeterWorker(std::shared_ptr<const RegisterMap> map, MeterConnection connection, std::chrono::milliseconds interval,
                Generation generation = Generation::None, std::function<void(const Reading&)> onReading = {});

    MeterSnapshot snapshot() const;

    // Adianta a próxima leitura se a última tiver mais que maxAge. Pode ser chamada a cada quadro da
    // interface. Só vale com o medidor online: fora do ar, quem decide quando insistir é a própria thread.
    void keepFresh(std::chrono::milliseconds maxAge);

    // Pode ser chamada a cada quadro: só age se o intervalo mudar.
    void setInterval(std::chrono::milliseconds interval);

    // Suspende as leituras, mantendo a última. Ao voltar, lê na mesma hora.
    void setPaused(bool paused);

    // O destrutor espera a leitura em curso, que pode levar até o timeout. Para não travar
    // a interface, chame stop() e destrua só quando finished() for verdadeiro.
    void stop() { m_thread.request_stop(); }
    bool finished() const { return m_finished; }

private:
    void run(std::stop_token stop);

    MeterReader m_reader;
    PolarityWatch m_polarity;
    std::function<void(const Reading&)> m_onReading; // chamada na thread do leitor, a cada leitura boa
    mutable std::mutex m_mutex;
    std::condition_variable_any m_wake;
    MeterSnapshot m_snapshot;
    std::chrono::milliseconds m_interval;
    bool m_refresh = false, m_paused = false;
    std::atomic<bool> m_finished = false;
    std::jthread m_thread; // por último: para antes de os outros membros serem destruídos
};

} // namespace fasor
