#include "cck/MemoryStats.h"

#include <cmath>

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
