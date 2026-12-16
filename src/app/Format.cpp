// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "app/Format.h"

#include <cmath>
#include <cstdio>

namespace fasor {

std::string formatNumber(double value, int decimals) {
    if (!std::isfinite(value)) return "--";
    char buffer[400];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, std::fabs(value));
    std::string digits = buffer;
    std::string fraction;
    if (decimals > 0) {
        const auto split = digits.size() - static_cast<size_t>(decimals) - 1;
        fraction = "," + digits.substr(split + 1);
        digits.resize(split);
    }
    for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(static_cast<size_t>(i), ".");
    const std::string text = digits + fraction;
    const bool isZero = text.find_first_not_of("0.,") == std::string::npos;
    return value < 0 && !isZero ? "-" + text : text;
}

std::string formatAge(std::chrono::steady_clock::duration age) {
    const auto s = std::chrono::duration_cast<std::chrono::seconds>(age).count();
    if (s < 2) return "agora";
    if (s < 60) return "há " + std::to_string(s) + " s";
    if (s < 3600) return "há " + std::to_string(s / 60) + " min";
    if (s < 86400) return "há " + std::to_string(s / 3600) + " h";
    return "há " + std::to_string(s / 86400) + " d";
}

} // namespace fasor
