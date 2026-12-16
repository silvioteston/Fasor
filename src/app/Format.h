// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <chrono>
#include <string>

namespace fasor {

// Número em português: 12345.678 com 2 casas vira "12.345,68". NaN vira "--".
std::string formatNumber(double value, int decimals);

// "agora", "há 12 s", "há 3 min", "há 2 h", "há 4 d"
std::string formatAge(std::chrono::steady_clock::duration age);

} // namespace fasor
