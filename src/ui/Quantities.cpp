// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "ui/Quantities.h"

#include "ui/TimePlot.h"

#include <algorithm>

namespace fasor::ui {

std::vector<Quantity> quantitiesOf(const std::vector<DatalogSeries>& series) {
    constexpr std::pair<const char*, int> kSuffixes[] = {{"a", 0}, {"b", 1}, {"c", 2}, {"3f", 3}, {"ab", 4}, {"bc", 5}, {"ca", 6}};
    std::vector<Quantity> found;
    for (const auto& s : series) {
        const auto cut = s.parameter.rfind('_');
        const auto suffix = cut == std::string::npos ? "" : s.parameter.substr(cut + 1);
        const auto it = std::find_if(std::begin(kSuffixes), std::end(kSuffixes), [&](const auto& k) { return suffix == k.first; });
        if (s.counter || it == std::end(kSuffixes)) {
            found.push_back({s.name, {{&s, s.name, color::series[0]}}});
            continue;
        }
        const int kind = it->second;
        const bool line = kind >= 4;
        const auto name = s.name.substr(0, s.name.rfind(' ')) + (line ? " entre fases" : ""); // "Tensão A" -> "Tensão"
        auto q = std::find_if(found.begin(), found.end(), [&](const Quantity& x) { return x.name == name; });
        if (q == found.end()) q = found.insert(found.end(), {name, {}});
        static constexpr const char* kLabels[] = {"Fase A", "Fase B", "Fase C", "Total", "AB", "BC", "CA"};
        q->items.push_back({&s, kLabels[kind], kind == 3 ? color::total : color::series[line ? kind - 4 : kind]});
    }
    return found;
}

double scaleFor(double largest, std::string& unit, int& decimals) {
    if (largest < 10000 || (unit != "W" && unit != "VA" && unit != "VAr")) return 1;
    unit = "k" + unit;
    decimals = 2;
    return 0.001;
}

std::optional<VoltageLimits> limitsOf(const MeterConfig& meter, const std::vector<Quantity::Item>& items) {
    std::optional<VoltageLimits> common;
    for (const auto& item : items) {
        const auto limits = fasor::limitsOf(meter, item.series->parameter);
        if (!limits || (common && *common != *limits)) return std::nullopt;
        common = limits;
    }
    return common;
}

bool startsAtZero(const DatalogSeries& series) {
    return series.group != "Tensões" && series.group != "Frequência" && series.group != "Fator de potência";
}

} // namespace fasor::ui
