// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "medidor/PolarityWatch.h"

#include "consumo/LocalTime.h"

#include <cmath>

namespace fasor {

namespace {

constexpr int kReadings = 3;
constexpr std::chrono::minutes kDuration{2};
// Abaixo disso a potência é ruído, e o sinal não quer dizer nada.
constexpr double kSecondaryCurrent = 0.02; // A
constexpr double kPowerFactor = 0.3;
// Sem sol em qualquer época do ano no Brasil
constexpr int kNightStart = 20, kNightEnd = 5;

} // namespace

void PolarityWatch::add(const RegisterMap& map, const Reading& reading, std::chrono::steady_clock::time_point at) {
    if (m_generation == Generation::Other) return;
    if (m_generation == Generation::Solar) {
        const auto local = toLocal(reading.time);
        const auto hour = std::chrono::duration_cast<std::chrono::hours>(local - std::chrono::floor<std::chrono::days>(local)).count();
        if (hour < kNightStart && hour >= kNightEnd) return;
    }
    const auto value = [&](const char* prefix, size_t phase) {
        const int i = map.indexOf(prefix + std::string(1, static_cast<char>('a' + phase)));
        return i < 0 ? std::nan("") : reading.values[static_cast<size_t>(i)];
    };
    for (size_t k = 0; k < m_phases.size(); ++k) {
        auto& phase = m_phases[k];
        const double p = value("p_", k), s = std::fabs(value("s_", k)), i = std::fabs(value("i_", k));
        if (!(i / reading.rtc.value >= kSecondaryCurrent) || !(std::fabs(p) >= kPowerFactor * s)) continue; // sem conclusão
        if (p >= 0) {
            phase = {};
            continue;
        }
        if (!phase.readings++) phase.since = at;
        if (phase.readings >= kReadings && at - phase.since >= kDuration) phase.suspect = true;
    }
}

std::string PolarityWatch::phases() const {
    std::string text;
    size_t left = 0;
    for (const auto& phase : m_phases) left += phase.suspect;
    for (size_t k = 0; k < m_phases.size(); ++k) {
        if (!m_phases[k].suspect) continue;
        text += static_cast<char>('A' + k);
        if (--left) text += left == 1 ? " e " : ", ";
    }
    return text;
}

} // namespace fasor
