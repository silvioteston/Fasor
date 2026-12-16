// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "cck/MassMemory.h"

#include <algorithm>

namespace fasor {

double MassMemory::energySince(LocalTime at) const {
    double wh = pending;
    for (const auto& i : intervals) if (i.start >= at) wh += i[MemoryValue::Energy];
    return wh / 1000;
}

int MassMemory::missingSince(LocalTime at) const {
    return static_cast<int>(std::count_if(intervals.begin(), intervals.end(), [&](const auto& i) { return i.start >= at && i.missing(); }));
}

std::string MassMemory::missingText(LocalTime at) const {
    constexpr int kShown = 3;
    std::string text;
    int runs = 0;
    for (size_t i = 0; i < intervals.size(); ++i) {
        if (intervals[i].start < at || !intervals[i].missing()) continue;
        const auto start = intervals[i].start;
        while (i + 1 < intervals.size() && intervals[i + 1].missing()) ++i;
        if (++runs > kShown) continue;
        const auto end = intervals[i].start + kStep;
        const bool sameDay = std::chrono::floor<std::chrono::days>(start) == std::chrono::floor<std::chrono::days>(end);
        text += (text.empty() ? "" : "; ") + formatDate(start) + " das " + formatDateTime(start).substr(11, 5) + " às " +
                (sameDay ? "" : formatDate(end) + " ") + formatDateTime(end).substr(11, 5);
    }
    if (runs > kShown) text += "; e mais " + std::to_string(runs - kShown);
    return text;
}

LocalTime quarterOf(LocalTime at) { return at - at.time_since_epoch() % std::chrono::minutes(15); }

} // namespace fasor
