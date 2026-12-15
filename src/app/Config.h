#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fasor {

enum class VoltageKind { PhaseNeutral, PhasePhase };

// Sistemas de baixa tensão do PRODIST (Módulo 8, Anexo 8.A, tabelas 4 a 11)
inline constexpr const char* kLowVoltageSystems[] = {
    "380/220", "220/127", "254/127", "440/220", "208/120", "230/115", "240/120", "220/110"};
// Acima de 2,3 kV não há tabela em volts: as faixas são relativas a referenceV.
inline constexpr const char* kMediumVoltage = "media_tensao";

struct MeterConfig {
    std::string name;
    std::string campus;
    std::string location;
    std::string map;   // nome do arquivo em mapas/, sem extensão
    std::string model;
    std::string host;
    int port = 502;
    int unit = 1;
    std::string rtc = "1"; // como o usuário digitou: "40" ou "200/5"
    std::string rtp = "1";
    std::string system = kLowVoltageSystems[0];
    double referenceV = 13800.0; // fase-fase, só em média tensão
    VoltageKind voltageKind = VoltageKind::PhaseNeutral;
    int intervalS = 1;
    bool apportion = true; // entra no rateio do fechamento mensal

    bool operator==(const MeterConfig&) const = default;
};

std::string trimmed(const std::string& text);

// Aceita "40", "1,5" e "200/5". Vazio se não for uma relação positiva.
std::optional<double> parseRatio(const std::string& text);

// Erros por campo (chaves do fasor.yaml). Vazio quando o cadastro é válido.
// A unicidade do nome é verificada por quem conhece os outros medidores.
std::map<std::string, std::string> validate(const MeterConfig& meter);

// Nomes que diferem só por maiúsculas ou espaços nas pontas são iguais: viram o mesmo arquivo no Windows.
bool sameName(const std::string& a, const std::string& b);

// Arquivo inexistente resulta em lista vazia. Arquivo inválido lança std::runtime_error.
std::vector<MeterConfig> loadConfig(const std::filesystem::path& file);

// Grava em arquivo temporário e renomeia, para uma queda de energia não corromper o atual.
void saveConfig(const std::filesystem::path& file, const std::vector<MeterConfig>& meters);

} // namespace fasor
