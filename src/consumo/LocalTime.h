// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <chrono>
#include <optional>
#include <string>

namespace fasor {

// Data e hora no fuso do computador, sem informação de fuso (é o que vai para o CSV).
using LocalTime = std::chrono::local_seconds;

struct Month {
    int year = 0;
    int month = 0; // 1 a 12
    auto operator<=>(const Month&) const = default;
    Month plus(int months) const {
        const int n = year * 12 + month - 1 + months;
        return {n / 12, n % 12 + 1};
    }
    int since(const Month& other) const { return (year - other.year) * 12 + month - other.month; }
};

LocalTime toLocal(std::chrono::system_clock::time_point time);
Month monthOf(LocalTime time);

// Mês que uma leitura fecha por padrão: até o dia 15, o anterior; depois, o próprio mês.
Month closingMonth(LocalTime time);
// Primeiro mês a faturar depois de uma abertura: o próprio, ou o seguinte se for nos últimos dias.
Month openingMonth(LocalTime time);

std::string formatDateTime(LocalTime time);  // 01/12/2026 08:30:00
std::string formatDate(LocalTime time);      // 01/12/2026
std::string formatMonth(const Month& month); // 11/2026
const char* monthName(int month);            // "novembro"

// "dd/mm/aaaa", com " hh:mm" e ":ss" opcionais. Sem hora, 00:00.
std::optional<LocalTime> parseDateTime(const std::string& text);

} // namespace fasor
