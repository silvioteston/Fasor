// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "medidor/MeterReader.h"

#include <array>
#include <string>

namespace fasor {

// Geração própria na instalação: com ela, potência negativa pode ser normal.
enum class Generation { None, Solar, Other };

// Procura fase com potência ativa negativa por tempo bastante para suspeitar de TC invertido.
class PolarityWatch {
public:
    explicit PolarityWatch(Generation generation) : m_generation(generation) {}

    // at mede a duração: o relógio do computador pode ser acertado no meio dela.
    void add(const RegisterMap& map, const Reading& reading, std::chrono::steady_clock::time_point at);
    std::string phases() const; // "B e C", ou vazio

private:
    struct Phase {
        int readings = 0; // negativas seguidas
        std::chrono::steady_clock::time_point since;
        bool suspect = false;
    };
    Generation m_generation;
    std::array<Phase, 3> m_phases;
};

} // namespace fasor
