// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "medidor/RecentReadings.h"

#include <algorithm>
#include <limits>

namespace fasor {

void RecentReadings::add(LocalTime at, std::vector<double> values) {
    std::lock_guard lock(m_mutex);
    while (!m_entries.empty() && m_entries.back().at >= at) m_entries.pop_back();
    m_entries.push_back({at, std::move(values)});
    while (m_entries.front().at < at - kKeep) m_entries.pop_front();
}

RecentReadings::Columns RecentReadings::since(LocalTime from, const std::vector<size_t>& indexes, std::chrono::seconds gap) const {
    Columns out;
    out.values.resize(indexes.size());
    std::lock_guard lock(m_mutex);
    auto it = std::lower_bound(m_entries.begin(), m_entries.end(), from, [](const Entry& e, LocalTime t) { return e.at < t; });
    for (; it != m_entries.end(); ++it) {
        if (!out.times.empty() && it->at - out.times.back() > gap) {
            out.times.push_back(out.times.back() + std::chrono::seconds(1));
            for (auto& column : out.values) column.push_back(std::numeric_limits<double>::quiet_NaN());
        }
        out.times.push_back(it->at);
        for (size_t i = 0; i < indexes.size(); ++i) out.values[i].push_back(it->values[indexes[i]]);
    }
    return out;
}

} // namespace fasor
