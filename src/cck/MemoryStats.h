#pragma once

#include "cck/MassMemory.h"

#include <optional>

namespace fasor {

// Consumo somado em uma hora ou um dia
struct EnergyBar {
    LocalTime start{};
    double energy = 0;   // na unidade dos intervalos
    int intervals = 0;   // com registro
    bool partial = false; // falta algum intervalo: por falha, ou porque o período não acabou
};

// Uma barra por step, de from até to. Sem nenhum registro, a barra fica de fora.
std::vector<EnergyBar> energyBars(const std::vector<MemoryInterval>& intervals, LocalTime from, LocalTime to, std::chrono::seconds step);

struct Extremes {
    struct Point {
        double value = 0;
        LocalTime at{};
        size_t series = 0; // posição em values
    };
    Point lowest, highest;
    double mean = 0;
};
// Menor, maior e média das grandezas pedidas, ignorando NaN. Vazio se não há nenhum valor.
std::optional<Extremes> extremes(const std::vector<MemoryInterval>& intervals, const std::vector<MemoryValue>& values);

} // namespace fasor
