// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <array>
#include <limits>
#include <string>

namespace fasor::ui {

struct MonthlyBar {
    double value = std::numeric_limits<double>::quiet_NaN(); // NaN = sem dado
    bool unsure = false;  // consumo mínimo ou de vários meses
    std::string detail;   // linha extra da dica
};
using MonthlyBars = std::array<MonthlyBar, 12>;

// Colunas de janeiro a dezembro: o ano escolhido em destaque, o anterior em cinza ao lado.
void drawMonthlyChart(const char* id, int year, const MonthlyBars& current, const MonthlyBars& previous,
                      const char* unit, float height);

} // namespace fasor::ui
