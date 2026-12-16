// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "consumo/LocalTime.h"
#include "medidor/VoltageLimits.h"

#include <imgui.h>

#include <string>
#include <vector>

namespace fasor::ui {

namespace color {
// Fases A, B e C, nesta ordem. Distinguíveis por daltônicos sobre o fundo do painel.
inline constexpr ImVec4 total{0.780f, 0.800f, 0.830f, 1.0f}; // a soma das fases: neutra, não é uma quarta categoria
inline constexpr ImVec4 series[3]{{0.200f, 0.549f, 0.929f, 1.0f}, {0.906f, 0.400f, 0.141f, 1.0f}, {0.000f, 0.659f, 0.533f, 1.0f}};
} // namespace color

struct TimeSeries {
    std::string name;
    std::vector<double> values{}; // NaN = vazio: a linha se interrompe
    ImVec4 ink;
    // Opcionais, do tamanho de values. Com uma série só, viram faixas atrás da linha; a dica mostra sempre.
    std::vector<double> minimum{}, maximum{}, deviation{};
};

// Dados de um gráfico em função do tempo. As séries têm o tamanho de times, em ordem.
struct TimePlotData {
    std::vector<LocalTime> times;
    std::vector<TimeSeries> series;
    LocalTime from{}, to{};           // período inteiro, ao qual o zoom se limita
    std::string unit;
    int decimals = 1;
    bool fromZero = false;            // escala vertical a partir do zero
    std::chrono::seconds step{300};   // duração que cada instante representa; menos de 1 min = leitura avulsa
    std::chrono::seconds barStep{0};  // > 0: barras dessa duração, a partir de cada instante
    std::optional<VoltageLimits> limits{}; // faixas ao fundo, que a escala vertical passa a incluir
    std::vector<std::string> details; // linha extra da dica, por instante; opcional
};

// A roda do mouse aproxima, arrastar move e o duplo clique volta ao período inteiro, como reset.
void drawTimePlot(const char* id, const TimePlotData& data, float height, bool reset);

} // namespace fasor::ui
