// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "app/Config.h"
#include "datalog/DatalogStore.h"

#include <imgui.h>

namespace fasor::ui {

// Grandezas que dividem um gráfico: as fases e o total, as tensões entre fases, ou uma sozinha
struct Quantity {
    std::string name; // sem a fase: "Tensão"
    struct Item {
        const DatalogSeries* series;
        std::string label;
        ImVec4 ink;
    };
    std::vector<Item> items;
};

// Os itens apontam para series, que precisa continuar existindo.
std::vector<Quantity> quantitiesOf(const std::vector<DatalogSeries>& series);

// Acima de 10 mil W, VA ou VAr, o gráfico fica em milhares, com duas casas. Retorna o fator a aplicar aos valores.
double scaleFor(double largest, std::string& unit, int& decimals);

// As faixas do PRODIST dos itens mostrados, se forem tensões e tiverem todas as mesmas.
std::optional<VoltageLimits> limitsOf(const MeterConfig& meter, const std::vector<Quantity::Item>& items);

// Faixas que só variam perto de um valor, como a tensão, não partem do zero.
bool startsAtZero(const DatalogSeries& series);

} // namespace fasor::ui
