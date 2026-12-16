// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <string>

namespace fasor {

// Dados do Git no momento da compilação (cmake/Versao.cmake).
std::string appVersion(); // "0.3.12"
std::string appCommit();  // "8596ffd, de 15/12/2026, com alterações locais"

} // namespace fasor
