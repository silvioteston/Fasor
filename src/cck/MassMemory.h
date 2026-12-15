#pragma once

#include "consumo/LocalTime.h"

#include <chrono>
#include <string>
#include <vector>

namespace fasor {

// Um intervalo de 5 minutos, no relógio do medidor. Valores do secundário.
struct MemoryInterval {
    LocalTime start{};
    double energy = 0;  // Wh consumidos
    double voltage = 0; // média da fase A, em V

    // Medidor sem alimentação, ou sem registro: não dá para distinguir.
    bool missing() const { return energy == 0 && voltage == 0; }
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
