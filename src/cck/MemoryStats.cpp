// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "cck/MemoryStats.h"

#include <cmath>
#include <limits>

namespace fasor {

std::vector<EnergyBar> energyBars(const std::vector<MemoryInterval>& intervals, LocalTime from, LocalTime to, std::chrono::seconds step) {
    std::vector<EnergyBar> bars;
    for (const auto& i : intervals) { // em ordem
        const double energy = i[MemoryValue::Energy];
        if (i.start < from || i.start >= to || std::isnan(energy)) continue;
        const LocalTime start = from + (i.start - from) / step * step;
        if (bars.empty() || bars.back().start != start) bars.push_back({start});
        bars.back().energy += energy;
        ++bars.back().intervals;
    }
    for (auto& b : bars) b.partial = b.intervals < step / MassMemory::kStep;
    return bars;
}

std::vector<MemoryInterval> demandWindows(const std::vector<MemoryInterval>& intervals) {
    std::vector<MemoryInterval> windows;
    int count = 0;
    const auto close = [&] {
        if (windows.empty()) return;
        auto& energy = windows.back()[MemoryValue::Energy];
        energy = count == kDemandWindow / MassMemory::kStep ? energy * (std::chrono::hours(1) / kDemandWindow) : std::numeric_limits<double>::quiet_NaN();
    };
    for (const auto& i : intervals) { // em ordem
        if (const auto start = quarterOf(i.start); windows.empty() || windows.back().start != start) {
            close();
            windows.emplace_back().start = start;
            windows.back()[MemoryValue::Energy] = 0;
            count = 0;
        }
        windows.back()[MemoryValue::Energy] += i[MemoryValue::Energy]; // um intervalo sem registro (NaN) esvazia a janela
        ++count;
    }
    close();
    return windows;
}

std::optional<Extremes> extremes(const std::vector<MemoryInterval>& intervals, const std::vector<MemoryValue>& values) {
    Extremes e;
    size_t count = 0;
    for (const auto& i : intervals)
        for (size_t s = 0; s < values.size(); ++s) {
            const double value = i[values[s]];
            if (std::isnan(value)) continue;
            if (!count || value < e.lowest.value) e.lowest = {value, i.start, s};
            if (!count || value > e.highest.value) e.highest = {value, i.start, s};
            e.mean += value;
            ++count;
        }
    if (!count) return std::nullopt;
    e.mean /= static_cast<double>(count);
    return e;
}

} // namespace fasor
