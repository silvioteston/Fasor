#pragma once

#include "medidor/PolarityWatch.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fasor {

enum class VoltageKind { PhaseNeutral, PhasePhase };

// Nomes gravados no banco. Os "From" caem no padrão se o nome não for reconhecido.
const char* voltageKindName(VoltageKind kind); // "fase-neutro", "fase-fase"
VoltageKind voltageKindFrom(const std::string& name);
const char* generationName(Generation generation); // "nao", "solar", "outra"
Generation generationFrom(const std::string& name);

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
    Generation generation = Generation::None;
    int intervalS = 10; // 1 s a 1 h
    int memoryPort = 5003; // da memória de massa, nos modelos em que o app a lê

    bool operator==(const MeterConfig&) const = default;
};

std::string trimmed(const std::string& text);

// Aceita "40", "1,5" e "200/5". Vazio se não for uma relação positiva.
std::optional<double> parseRatio(const std::string& text);

// Erros por campo (nomes das colunas no banco). Vazio quando o cadastro é válido.
// A unicidade do nome é verificada por quem conhece os outros medidores.
std::map<std::string, std::string> validate(const MeterConfig& meter);

// Nomes que diferem só por maiúsculas ou espaços nas pontas são iguais: viram o mesmo arquivo no Windows.
bool sameName(const std::string& a, const std::string& b);

// Lê o fasor.yaml das versões até a 0.3, para importar. Arquivo inválido lança std::runtime_error.
std::vector<MeterConfig> loadConfig(const std::filesystem::path& file);

} // namespace fasor
