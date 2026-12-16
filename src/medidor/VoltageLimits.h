// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <optional>
#include <string>

namespace fasor {

enum class VoltageKind { PhaseNeutral, PhasePhase };

// Sistemas de baixa tensão do PRODIST (Módulo 8, Anexo 8.A, tabelas 4 a 11)
inline constexpr const char* kLowVoltageSystems[] = {
    "380/220", "220/127", "254/127", "440/220", "208/120", "230/115", "240/120", "220/110"};
// De 2,3 kV a menos de 69 kV não há tabela em volts: as faixas são relativas à tensão contratada.
inline constexpr const char* kMediumVoltage = "media_tensao";

enum class VoltageBand { Adequate, Precarious, Critical };
const char* voltageBandName(VoltageBand band); // "adequada", "precária", "crítica"

// Faixas do PRODIST, em volts. Os próprios limites pertencem à faixa melhor.
struct VoltageLimits {
    double criticalLow = 0, adequateLow = 0, adequateHigh = 0, criticalHigh = 0;

    VoltageBand classify(double voltage) const; // a tensão não pode ser NaN
    bool operator==(const VoltageLimits&) const = default;
};

// referenceV: tensão contratada, fase-fase, só para a média tensão. Vazio se o sistema não é conhecido.
std::optional<VoltageLimits> voltageLimits(const std::string& system, double referenceV, VoltageKind kind);

} // namespace fasor
