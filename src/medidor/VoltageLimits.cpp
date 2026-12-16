// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "medidor/VoltageLimits.h"

#include <cmath>
#include <iterator>

namespace fasor {

namespace {

// Na ordem de kLowVoltageSystems: fase-fase e fase-neutro. São tabelados, e não uma porcentagem da nominal.
constexpr VoltageLimits kTables[][2] = {
    {{331, 350, 399, 403}, {191, 202, 231, 233}}, // 380/220
    {{191, 202, 231, 233}, {110, 117, 133, 135}}, // 220/127
    {{221, 234, 267, 269}, {110, 117, 133, 135}}, // 254/127
    {{383, 405, 462, 466}, {191, 202, 231, 233}}, // 440/220
    {{181, 191, 218, 220}, {104, 110, 126, 127}}, // 208/120
    {{200, 212, 242, 244}, {100, 106, 121, 122}}, // 230/115
    {{209, 221, 252, 254}, {104, 110, 126, 127}}, // 240/120
    {{191, 202, 231, 233}, {96, 101, 116, 117}},  // 220/110
};
static_assert(std::size(kTables) == std::size(kLowVoltageSystems));

} // namespace

const char* voltageBandName(VoltageBand band) {
    switch (band) {
    case VoltageBand::Precarious: return "precária";
    case VoltageBand::Critical: return "crítica";
    default: return "adequada";
    }
}

VoltageBand VoltageLimits::classify(double v) const {
    if (v < criticalLow || v > criticalHigh) return VoltageBand::Critical;
    return v < adequateLow || v > adequateHigh ? VoltageBand::Precarious : VoltageBand::Adequate;
}

std::optional<VoltageLimits> voltageLimits(const std::string& system, double referenceV, VoltageKind kind) {
    const bool phasePhase = kind == VoltageKind::PhasePhase;
    if (system == kMediumVoltage) { // tabela 3: acima da adequada já é crítica
        const double tr = phasePhase ? referenceV : referenceV / std::sqrt(3.0);
        return VoltageLimits{0.90 * tr, 0.93 * tr, 1.05 * tr, 1.05 * tr};
    }
    for (size_t i = 0; i < std::size(kTables); ++i)
        if (system == kLowVoltageSystems[i]) return kTables[i][phasePhase ? 0 : 1];
    return std::nullopt;
}

} // namespace fasor
