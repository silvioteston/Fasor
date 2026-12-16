// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "medidor/VoltageWatch.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace fasor {

namespace {

using namespace std::chrono_literals;

constexpr const char* kIds[] = {"v_a", "v_b", "v_c"};
constexpr std::chrono::seconds kWrite = 60s; // de quanto em quanto tempo o fim de uma ocorrência aberta é gravado

// Retorna se a ocorrência piorou.
bool extend(VoltageEvent& e, double v, VoltageBand band, LocalTime time) {
    const bool further = e.high ? v > e.extreme : v < e.extreme;
    if (further) e.extreme = v;
    e.worst = std::max(e.worst, band);
    e.last = std::max(e.start, time);
    return further;
}

} // namespace

VoltageWatch::VoltageWatch(VoltageLimits limits, std::chrono::seconds interval)
    : m_limits(limits), m_gap(std::max<std::chrono::seconds>(5min, 3 * interval)) {} // baixar o histórico suspende as leituras por uns 2 min

void VoltageWatch::add(const RegisterMap& map, const std::vector<double>& values, LocalTime time, Clock::time_point at) {
    std::lock_guard lock(m_mutex);
    if (m_finished) return;
    if (m_last && at - *m_last > m_gap)
        for (auto& p : m_phases) {
            if (p.event) close(p, p.event->last, at);
            p.candidate.reset();
        }
    m_last = at;
    for (size_t k = 0; k < m_phases.size(); ++k) {
        auto& p = m_phases[k];
        const int i = map.indexOf(kIds[k]);
        const double v = i < 0 ? std::nan("") : values[static_cast<size_t>(i)];
        if (std::isnan(v)) continue;
        const auto band = m_limits.classify(v);
        const bool out = band != VoltageBand::Adequate, high = v > m_limits.adequateHigh;

        if (p.event) {
            p.event->now = band;
            if (out && high == p.event->high) {
                const auto before = p.event->worst;
                const bool further = extend(*p.event, v, band, time);
                p.returning.reset();
                p.candidate.reset();
                if (p.event->worst != before) m_alarm = true;
                if (further || p.event->worst != before || at - p.written >= kWrite) change(p, at);
                continue;
            }
            if (!p.returning) p.returning = {time, at};
            else if (at - p.returning->second >= kReturn) close(p, p.returning->first, at);
        }
        if (!out) {
            p.candidate.reset();
            continue;
        }
        if (!p.candidate || p.candidate->event.high != high) {
            p.candidate = Candidate{{static_cast<int>(k), high, band, v, time, time, true, band}, at};
            continue;
        }
        extend(p.candidate->event, v, band, time);
        p.candidate->event.now = band;
        if (at - p.candidate->since < kHold) continue;
        if (p.event) close(p, p.candidate->event.start, at); // passou de um lado ao outro
        p.event = p.candidate->event;
        p.candidate.reset();
        m_alarm = true;
        change(p, at);
    }
}

void VoltageWatch::change(Phase& phase, Clock::time_point at) {
    const auto& e = *phase.event;
    phase.written = at;
    const auto same = std::find_if(m_changed.begin(), m_changed.end(), [&](const VoltageEvent& c) { return c.phase == e.phase && c.start == e.start; });
    if (same != m_changed.end()) *same = e;
    else m_changed.push_back(e);
}

void VoltageWatch::close(Phase& phase, LocalTime end, Clock::time_point at) {
    phase.event->open = false;
    phase.event->last = std::max(phase.event->start, end);
    change(phase, at);
    phase.event.reset();
    phase.returning.reset();
}

void VoltageWatch::finish() {
    std::lock_guard lock(m_mutex);
    m_finished = true;
    for (auto& p : m_phases)
        if (p.event) close(p, p.returning ? p.returning->first : p.event->last, Clock::now());
}

std::vector<VoltageEvent> VoltageWatch::active() const {
    std::lock_guard lock(m_mutex);
    std::vector<VoltageEvent> events;
    for (const auto& p : m_phases) if (p.event) events.push_back(*p.event);
    return events;
}

std::vector<VoltageEvent> VoltageWatch::take() {
    std::lock_guard lock(m_mutex);
    return std::exchange(m_changed, {});
}

bool VoltageWatch::takeAlarm() {
    std::lock_guard lock(m_mutex);
    return std::exchange(m_alarm, false);
}

} // namespace fasor
