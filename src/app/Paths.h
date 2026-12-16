// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <filesystem>
#include <string>

namespace fasor {

// Pasta do executável: é onde ficam fasor.db e mapas/.
std::filesystem::path executableDir();

std::string toUtf8(const std::filesystem::path& path);
std::filesystem::path fromUtf8(const std::string& text);

// Abre com o programa padrão do sistema: pasta no gerenciador de arquivos, HTML no navegador.
void openWithSystem(const std::filesystem::path& target);
void openFolder(const std::filesystem::path& folder); // cria antes, se não existir

} // namespace fasor
