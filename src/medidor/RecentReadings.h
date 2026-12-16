// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "consumo/LocalTime.h"

#include <deque>
#include <mutex>
#include <vector>

namespace fasor {

// As leituras da última hora, em memória, para o gráfico ao vivo. Pode ser usada de várias threads.
class RecentReadings {
public:
    static constexpr std::chrono::seconds kKeep = std::chrono::hours(1);

    // Duas leituras no mesmo segundo: fica a última. Se o relógio do computador voltar, o trecho repetido é descartado.
    void add(LocalTime at, std::vector<double> values);

    struct Columns {
        std::vector<LocalTime> times;
        std::vector<std::vector<double>> values; // uma por índice pedido
    };
    // Os valores de indexes desde from. Um intervalo maior que gap ganha um ponto vazio (NaN).
    Columns since(LocalTime from, const std::vector<size_t>& indexes, std::chrono::seconds gap) const;

private:
    struct Entry {
        LocalTime at;
        std::vector<double> values;
    };
    mutable std::mutex m_mutex;
    std::deque<Entry> m_entries;
};

} // namespace fasor
