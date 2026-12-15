#include "app/Config.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace fasor {

namespace {

constexpr int kVersion = 1;

std::optional<double> parseDecimal(std::string text) {
    text = trimmed(text);
    std::replace(text.begin(), text.end(), ',', '.');
    double value = 0;
    const char* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, value, std::chars_format::fixed);
    if (ec != std::errc() || ptr != end || !std::isfinite(value)) return std::nullopt;
    return value;
}

template <typename T>
void read(const YAML::Node& node, const char* key, T& target) {
    if (!node[key]) return;
    try {
        target = node[key].as<T>();
    } catch (const YAML::Exception&) {
        throw std::runtime_error(std::string("valor inválido em '") + key + "'");
    }
}

MeterConfig readMeter(const YAML::Node& node) {
    if (!node.IsMap()) throw std::runtime_error("item inválido na lista de medidores");
    MeterConfig m;
    read(node, "nome", m.name);
    read(node, "campus", m.campus);
    read(node, "local", m.location);
    read(node, "mapa", m.map);
    read(node, "modelo", m.model);
    read(node, "host", m.host);
    read(node, "porta", m.port);
    read(node, "unit", m.unit);
    read(node, "rtc", m.rtc);
    read(node, "rtp", m.rtp);
    read(node, "sistema", m.system);
    read(node, "tensao_referencia", m.referenceV);
    read(node, "intervalo_s", m.intervalS);
    read(node, "rateio", m.apportion);
    std::string kind = "fase-neutro";
    read(node, "tensao_lida", kind);
    if (kind == "fase-fase") m.voltageKind = VoltageKind::PhasePhase;
    else if (kind != "fase-neutro") throw std::runtime_error("valor inválido em 'tensao_lida'");

    if (const auto errors = validate(m); !errors.empty())
        throw std::runtime_error("medidor '" + m.name + "', campo '" + errors.begin()->first + "': " + errors.begin()->second);
    return m;
}

} // namespace

std::string trimmed(const std::string& text) {
    const char* blanks = " \t\r\n";
    const auto begin = text.find_first_not_of(blanks);
    if (begin == std::string::npos) return {};
    return text.substr(begin, text.find_last_not_of(blanks) - begin + 1);
}

std::optional<double> parseRatio(const std::string& text) {
    std::optional<double> ratio;
    if (const auto slash = text.find('/'); slash != std::string::npos) {
        const auto primary = parseDecimal(text.substr(0, slash));
        const auto secondary = parseDecimal(text.substr(slash + 1));
        if (primary && secondary && *secondary > 0) ratio = *primary / *secondary;
    } else {
        ratio = parseDecimal(text);
    }
    if (!ratio || !(*ratio > 0) || *ratio > 1e6) return std::nullopt;
    return ratio;
}

std::map<std::string, std::string> validate(const MeterConfig& m) {
    std::map<std::string, std::string> errors;
    if (trimmed(m.name).empty()) errors["nome"] = "Informe o nome";
    const auto host = trimmed(m.host);
    if (host.empty()) errors["host"] = "Informe o IP";
    else if (host.find_first_of(" \t/:") != std::string::npos) errors["host"] = "Use só o IP ou nome, sem porta";
    if (m.map.empty() || m.model.empty()) errors["modelo"] = "Escolha o modelo";
    if (m.port < 1 || m.port > 65535) errors["porta"] = "Use um valor de 1 a 65535";
    if (m.unit < 0 || m.unit > 255) errors["unit"] = "Use um valor de 0 a 255";
    if (m.intervalS < 1 || m.intervalS > 3600) errors["intervalo_s"] = "Use um valor de 1 a 3600 s";
    if (!parseRatio(m.rtc)) errors["rtc"] = "Use um número ou uma relação, como 200/5";
    if (!parseRatio(m.rtp)) errors["rtp"] = "Use um número ou uma relação, como 13800/115";
    if (m.system == kMediumVoltage) {
        if (!(m.referenceV >= 2300 && m.referenceV < 69000))
            errors["tensao_referencia"] = "Use um valor de 2300 V a menos de 69000 V";
    } else if (std::find(std::begin(kLowVoltageSystems), std::end(kLowVoltageSystems), m.system) ==
               std::end(kLowVoltageSystems)) {
        errors["sistema"] = "Escolha a tensão nominal";
    }
    return errors;
}

bool sameName(const std::string& a, const std::string& b) {
    const auto lower = [](std::string s) {
        for (size_t i = 0; i < s.size(); ++i) {
            const auto c = static_cast<unsigned char>(s[i]);
            const auto next = i + 1 < s.size() ? static_cast<unsigned char>(s[i + 1]) : 0;
            if (c >= 'A' && c <= 'Z') s[i] = static_cast<char>(c + 32);
            else if (c == 0xC3 && next >= 0x80 && next <= 0x9E && next != 0x97) s[i + 1] = static_cast<char>(next + 32); // À a Þ
        }
        return s;
    };
    return lower(trimmed(a)) == lower(trimmed(b));
}

std::vector<MeterConfig> loadConfig(const std::filesystem::path& file) {
    if (!std::filesystem::exists(file)) return {};
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("não foi possível abrir o arquivo");
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    YAML::Node root;
    try {
        root = YAML::Load(text);
    } catch (const YAML::ParserException& e) {
        throw std::runtime_error("YAML inválido na linha " + std::to_string(e.mark.line + 1));
    }
    if (!root.IsMap()) throw std::runtime_error("o conteúdo não é uma configuração do Fasor");
    int version = 0;
    read(root, "versao", version);
    if (version != kVersion) throw std::runtime_error("versão de arquivo não suportada");

    std::vector<MeterConfig> meters;
    const auto list = root["medidores"];
    if (list && !list.IsNull() && !list.IsSequence()) throw std::runtime_error("'medidores' deve ser uma lista");
    for (const auto& node : list) {
        auto meter = readMeter(node);
        for (const auto& other : meters)
            if (sameName(other.name, meter.name)) throw std::runtime_error("nome repetido: '" + meter.name + "'");
        meters.push_back(std::move(meter));
    }
    return meters;
}

void saveConfig(const std::filesystem::path& file, const std::vector<MeterConfig>& meters) {
    YAML::Emitter out;
    const auto text = [&](const char* key, const std::string& value) {
        out << YAML::Key << key << YAML::Value << YAML::DoubleQuoted << value;
    };
    const auto number = [&](const char* key, auto value) { out << YAML::Key << key << YAML::Value << value; };

    out << YAML::BeginMap;
    number("versao", kVersion);
    out << YAML::Key << "medidores" << YAML::Value << YAML::BeginSeq;
    for (const auto& m : meters) {
        out << YAML::BeginMap;
        text("nome", m.name);
        text("campus", m.campus);
        text("local", m.location);
        text("mapa", m.map);
        text("modelo", m.model);
        text("host", m.host);
        number("porta", m.port);
        number("unit", m.unit);
        text("rtc", m.rtc);
        text("rtp", m.rtp);
        text("sistema", m.system);
        if (m.system == kMediumVoltage) number("tensao_referencia", m.referenceV);
        text("tensao_lida", m.voltageKind == VoltageKind::PhasePhase ? "fase-fase" : "fase-neutro");
        number("intervalo_s", m.intervalS);
        number("rateio", m.apportion);
        out << YAML::EndMap;
    }
    out << YAML::EndSeq << YAML::EndMap;

    auto temporary = file;
    temporary += ".tmp";
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        stream << "# Configuração do Fasor. Feche o programa antes de editar à mão.\n" << out.c_str() << '\n';
        stream.flush();
        if (!stream) throw std::runtime_error("não foi possível gravar na pasta do programa");
    }
    std::error_code ec;
    std::filesystem::rename(temporary, file, ec);
    if (ec) throw std::runtime_error("não foi possível substituir o arquivo de configuração");
}

} // namespace fasor
