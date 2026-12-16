// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "cck/MassMemory.h"

#include <optional>

namespace fasor {

// Consumo somado em uma hora ou um dia
struct EnergyBar {
    LocalTime start{};
    double energy = 0;   // na unidade dos intervalos
    int intervals = 0;   // com registro
    bool partial = false; // falta algum intervalo: por falha, ou porque o período não acabou
};

// Uma barra por step, de from até to. Sem nenhum registro, a barra fica de fora.
std::vector<EnergyBar> energyBars(const std::vector<MemoryInterval>& intervals, LocalTime from, LocalTime to, std::chrono::seconds step);

// Demanda média em janelas de 15 minutos alinhadas ao relógio do medidor, como na fatura: energia por hora (de kWh,
// kW) no lugar de MemoryValue::Energy, sem as outras grandezas. Uma janela sem os três intervalos fica vazia (NaN),
// porque daria uma demanda menor que a real.
inline constexpr std::chrono::minutes kDemandWindow{15};
std::vector<MemoryInterval> demandWindows(const std::vector<MemoryInterval>& intervals);

struct Extremes {
    struct Point {
        double value = 0;
        LocalTime at{};
        size_t series = 0; // posição em values
    };
    Point lowest, highest;
    double mean = 0;
};
// Menor, maior e média das grandezas pedidas, ignorando NaN. Vazio se não há nenhum valor.
std::optional<Extremes> extremes(const std::vector<MemoryInterval>& intervals, const std::vector<MemoryValue>& values);

} // namespace fasor
