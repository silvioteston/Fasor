// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "datalog/WindowStats.h"

#include <algorithm>
#include <cmath>

namespace fasor {

namespace {

LocalTime aligned(LocalTime at, std::chrono::seconds step) {
    const auto midnight = std::chrono::floor<std::chrono::days>(at);
    return midnight + (at - midnight) / step * step;
}

} // namespace

void WindowStats::add(double value) {
    if (std::isnan(value)) return;
    WindowStats one;
    one.count = 1;
    one.mean = one.minimum = one.maximum = one.first = one.last = value;
    merge(one);
}

void WindowStats::merge(const WindowStats& later) {
    if (!later.count) return;
    if (!count) {
        *this = later;
        return;
    }
    const auto a = static_cast<double>(count), b = static_cast<double>(later.count);
    const double difference = later.mean - mean;
    squares += later.squares + difference * difference * a * b / (a + b);
    mean += difference * b / (a + b);
    count += later.count;
    minimum = std::min(minimum, later.minimum);
    maximum = std::max(maximum, later.maximum);
    last = later.last;
}

void WindowStats::scale(double factor) {
    for (double* v : {&mean, &minimum, &maximum, &first, &last}) *v *= factor;
    squares *= factor * factor;
}

double WindowStats::deviation() const {
    return count ? std::sqrt(squares / static_cast<double>(count)) : std::numeric_limits<double>::quiet_NaN();
}

std::vector<Window> rollUp(const std::vector<Window>& windows, std::chrono::seconds step) {
    std::vector<Window> out;
    for (const auto& w : windows) {
        const auto start = aligned(w.start, step);
        if (out.empty() || out.back().start != start) out.push_back({start, {}});
        out.back().stats.merge(w.stats);
    }
    return out;
}

std::vector<ConsumptionBar> consumptionBars(const std::vector<Window>& windows, std::chrono::seconds window, std::chrono::seconds step) {
    std::vector<ConsumptionBar> bars;
    std::vector<int64_t> counts;
    for (size_t i = 0; i < windows.size(); ++i) {
        const auto& w = windows[i];
        const auto start = aligned(w.start, step);
        if (bars.empty() || bars.back().start != start) {
            bars.push_back({start});
            counts.push_back(0);
        }
        ++counts.back();
        const bool joined = i && (w.start - windows[i - 1].start == window || aligned(windows[i - 1].start, step) == start);
        double energy = w.stats.last - (joined ? windows[i - 1].stats.last : w.stats.first);
        if (energy < 0) energy = std::max(0.0, w.stats.last - w.stats.first); // reset
        bars.back().energy += energy;
    }
    for (size_t i = 0; i < bars.size(); ++i) bars[i].partial = counts[i] < step / window;
    return bars;
}

double totalConsumption(const std::vector<Window>& windows) {
    double total = 0;
    for (size_t i = 0; i < windows.size(); ++i) {
        const auto& s = windows[i].stats;
        const double energy = s.last - (i ? windows[i - 1].stats.last : s.first);
        total += energy < 0 ? std::max(0.0, s.last - s.first) : energy;
    }
    return total;
}

} // namespace fasor
