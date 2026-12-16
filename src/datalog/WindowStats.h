// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "consumo/LocalTime.h"

#include <cstdint>
#include <limits>
#include <vector>

namespace fasor {

// Resumo das leituras de uma grandeza em uma janela. Dois resumos se juntam sem perda.
struct WindowStats {
    int64_t count = 0;
    double mean = 0;
    double squares = 0; // soma dos quadrados das diferenças para a média
    double minimum = std::numeric_limits<double>::quiet_NaN(), maximum = minimum;
    double first = minimum, last = minimum; // para os acumuladores de energia

    void add(double value); // ignora NaN
    void merge(const WindowStats& later);
    void scale(double factor); // positivo: muda de unidade
    double deviation() const; // desvio padrão (populacional); NaN sem leituras
};

struct Window {
    LocalTime start{};
    WindowStats stats;
};

// Junta janelas em ordem em outras maiores, alinhadas à meia-noite.
std::vector<Window> rollUp(const std::vector<Window>& windows, std::chrono::seconds step);

// Consumo a partir dos valores inicial e final de um acumulador
struct ConsumptionBar {
    LocalTime start{};
    double energy = 0;
    bool partial = false; // falta alguma janela
};
// window é a das janelas; step, a das barras. O que passou em uma lacuna só entra na barra se a lacuna couber
// inteira nela.
std::vector<ConsumptionBar> consumptionBars(const std::vector<Window>& windows, std::chrono::seconds window, std::chrono::seconds step);
// Do primeiro ao último valor, com as lacunas. Depois de um reset do medidor, volta a contar do zero dele.
double totalConsumption(const std::vector<Window>& windows);

} // namespace fasor
