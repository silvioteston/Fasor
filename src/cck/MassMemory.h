// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "consumo/LocalTime.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace fasor {

// Grandezas da memória de massa, na ordem de kMemoryValues
enum class MemoryValue : size_t {
    Energy, VoltageA, VoltageB, VoltageC, CurrentA, CurrentB, CurrentC, ThdVoltageA, ThdVoltageB, ThdVoltageC,
    ThdCurrentA, ThdCurrentB, ThdCurrentC, Reactive1, Reactive2,
};
struct MemoryValueInfo {
    uint8_t code;       // no pedido ao medidor
    const char* column; // no banco e no CSV
    double scale;       // do valor bruto
};
inline constexpr std::array<MemoryValueInfo, 15> kMemoryValues{{
    {0x06, "energia_wh", 0.1},
    {0x00, "tensao_a", 0.01}, {0x01, "tensao_b", 0.01}, {0x02, "tensao_c", 0.01},
    {0x03, "corrente_a", 0.01}, {0x04, "corrente_b", 0.01}, {0x05, "corrente_c", 0.01},
    {0x0C, "dht_tensao_a", 0.01}, {0x0D, "dht_tensao_b", 0.01}, {0x0E, "dht_tensao_c", 0.01},
    {0x0F, "dht_corrente_a", 0.01}, {0x10, "dht_corrente_b", 0.01}, {0x11, "dht_corrente_c", 0.01},
    {0x07, "reativa_1_varh", 0.1}, {0x08, "reativa_2_varh", 0.1},
}};
// Para calcular uma leitura bastam estas: a energia e a tensão, que separa consumo zero de falta de registro.
inline constexpr size_t kReadingValues = 2;

// Um intervalo de 5 minutos, no relógio do medidor. Como vem do medidor, é do secundário.
struct MemoryInterval {
    LocalTime start{};
    std::array<double, kMemoryValues.size()> values = [] {
        std::array<double, kMemoryValues.size()> none{};
        none.fill(std::numeric_limits<double>::quiet_NaN());
        return none;
    }();

    double operator[](MemoryValue v) const { return values[static_cast<size_t>(v)]; }
    double& operator[](MemoryValue v) { return values[static_cast<size_t>(v)]; }
    // Medidor sem alimentação, ou sem registro: não dá para distinguir.
    bool missing() const { return (*this)[MemoryValue::Energy] == 0 && (*this)[MemoryValue::VoltageA] == 0; }
};

// O que foi baixado da memória de massa, do começo de um dia até o intervalo de 15 minutos em curso. O medidor
// guarda o consumo de cada intervalo, e não o acumulador: o valor em um instante sai do acumulador de agora
// menos o que foi consumido desde então.
struct MassMemory {
    static constexpr std::chrono::minutes kStep{5};

    std::vector<MemoryInterval> intervals; // seguidos, sem falhas, até until
    LocalTime until{};       // início do intervalo de 15 minutos em curso
    double pending = 0;      // Wh consumidos de until até clock
    LocalTime clock{};       // relógio do medidor na leitura do tempo real...
    LocalTime computer{};    // ...e o do computador no mesmo momento
    std::chrono::steady_clock::time_point readAt{}; // esse momento, para achar o acumulador lido logo depois

    LocalTime from() const { return intervals.empty() ? until : intervals.front().start; }
    bool covers(LocalTime at) const { return at >= from() && at <= until && (at - from()) % kStep == std::chrono::seconds(0); }
    // kWh no secundário de at até clock. Só vale se covers(at).
    double energySince(LocalTime at) const;
    // Intervalos sem registro a partir de at, como "02/12/2026 das 08:40 às 09:25". Vazio se não há.
    int missingSince(LocalTime at) const;
    std::string missingText(LocalTime at) const;
    // Quanto o relógio do medidor está adiantado em relação ao do computador.
    std::chrono::seconds clockError() const { return clock - computer; }
};

// Começo do intervalo de 15 minutos que contém at
LocalTime quarterOf(LocalTime at);

} // namespace fasor
