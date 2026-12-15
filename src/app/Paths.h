#pragma once

#include <filesystem>
#include <string>

namespace fasor {

// Pasta do executável: é onde ficam fasor.yaml, mapas/ e dados/.
std::filesystem::path executableDir();

std::string toUtf8(const std::filesystem::path& path);
std::filesystem::path fromUtf8(const std::string& text);

// Abre a pasta no gerenciador de arquivos do sistema.
void openFolder(const std::filesystem::path& folder);

} // namespace fasor
