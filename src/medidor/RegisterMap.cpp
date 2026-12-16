// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "medidor/RegisterMap.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace fasor {

namespace {

constexpr int kMaxRegistersPerRequest = 125;

[[noreturn]] void invalid(const std::string& message) { throw std::runtime_error(message); }

template <typename T>
T required(const YAML::Node& node, const char* key, const std::string& where) {
    if (!node.IsMap() || !node[key]) invalid(where + ": falta o campo '" + key + "'");
    try {
        return node[key].as<T>();
    } catch (const YAML::Exception&) {
        invalid(where + ": valor inválido em '" + key + "'");
    }
}

template <typename T>
T optional(const YAML::Node& node, const char* key, T fallback, const std::string& where) {
    return node && node.IsMap() && node[key] ? required<T>(node, key, where) : fallback;
}

int inRange(int value, int min, int max, const char* key, const std::string& where) {
    if (value < min || value > max)
        invalid(where + ": '" + key + "' deve estar entre " + std::to_string(min) + " e " + std::to_string(max));
    return value;
}

ByteOrder parseByteOrder(const std::string& s, const std::string& where) {
    if (s == "ABCD") return ByteOrder::ABCD;
    if (s == "BADC") return ByteOrder::BADC;
    if (s == "CDAB") return ByteOrder::CDAB;
    if (s == "DCBA") return ByteOrder::DCBA;
    invalid(where + ": ordem_bytes desconhecida '" + s + "'");
}

ValueType parseType(const std::string& s, const std::string& where) {
    if (s == "float32") return ValueType::Float32;
    if (s == "float32_par") return ValueType::Float32Pair;
    if (s == "int16") return ValueType::Int16;
    if (s == "uint16") return ValueType::UInt16;
    if (s == "int32") return ValueType::Int32;
    if (s == "uint32") return ValueType::UInt32;
    invalid(where + ": tipo desconhecido '" + s + "'");
}

Scale parseScale(const YAML::Node& node, const std::string& where) {
    if (!node) return {};
    const auto text = node.as<std::string>("");
    Scale scale;
    for (size_t begin = 0; begin <= text.size();) {
        const size_t end = std::min(text.find('*', begin), text.size());
        const auto term = text.substr(begin, end - begin);
        begin = end + 1;
        double factor = 0.0;
        if (term == "rtc" && !scale.rtc) scale.rtc = true;
        else if (term == "rtp" && !scale.rtp) scale.rtp = true;
        else if (YAML::convert<double>::decode(YAML::Node(term), factor) && std::isfinite(factor) && factor != 0) scale.factor *= factor;
        else invalid(where + ": escala desconhecida '" + text + "'");
    }
    return scale;
}

int registersOf(ValueType type) {
    switch (type) {
        case ValueType::Int16:
        case ValueType::UInt16:      return 1;
        case ValueType::Float32Pair: return 4;
        default:                     return 2;
    }
}

uint16_t word16(const uint8_t* p, ByteOrder order) {
    const bool swapped = order == ByteOrder::BADC || order == ByteOrder::DCBA;
    return static_cast<uint16_t>(swapped ? (p[1] << 8) | p[0] : (p[0] << 8) | p[1]);
}

uint32_t word32(const uint8_t* p, ByteOrder order) {
    const uint32_t first = word16(p, order);
    const uint32_t second = word16(p + 2, order);
    const bool lowWordFirst = order == ByteOrder::CDAB || order == ByteOrder::DCBA;
    return lowWordFirst ? (second << 16) | first : (first << 16) | second;
}

double decodeRaw(const uint8_t* p, ValueType type, ByteOrder order) {
    const auto real = [&](const uint8_t* q) { return static_cast<double>(std::bit_cast<float>(word32(q, order))); };
    switch (type) {
        case ValueType::Float32:     return real(p);
        case ValueType::Float32Pair: return real(p) + real(p + 4) * 1e-6;
        case ValueType::Int16:       return static_cast<int16_t>(word16(p, order));
        case ValueType::UInt16:      return word16(p, order);
        case ValueType::Int32:       return static_cast<int32_t>(word32(p, order));
        case ValueType::UInt32:      return word32(p, order);
    }
    return std::numeric_limits<double>::quiet_NaN();
}

bool contains(const RegisterBlock& block, const Parameter& p) {
    return p.address >= block.start && p.address + registersOf(p.type) <= block.start + block.count;
}

RegisterMap build(const YAML::Node& root) {
    if (!root.IsMap()) invalid("o arquivo não é um mapa de registradores");
    RegisterMap map;

    const auto meter = root["medidor"];
    if (!meter) invalid("falta a seção 'medidor'");
    map.brand = required<std::string>(meter, "marca", "medidor");
    map.models = required<std::vector<std::string>>(meter, "modelos", "medidor");
    if (map.models.empty()) invalid("medidor: informe ao menos um modelo");

    const auto connection = root["conexao"];
    map.port = static_cast<uint16_t>(inRange(optional(connection, "porta", 502, "conexao"), 1, 65535, "porta", "conexao"));
    map.timeoutMs = inRange(optional(connection, "timeout_ms", 1000, "conexao"), 50, 60000, "timeout_ms", "conexao");
    map.unit = inRange(optional(connection, "unit", 1, "conexao"), 0, 255, "unit", "conexao");
    map.settleMs = inRange(optional(connection, "espera_ms", 0, "conexao"), 0, 5000, "espera_ms", "conexao");

    const auto reading = root["leitura"];
    if (!reading) invalid("falta a seção 'leitura'");
    map.function = static_cast<uint8_t>(inRange(optional(reading, "funcao", 3, "leitura"), 3, 4, "funcao", "leitura"));
    map.byteOrder = parseByteOrder(required<std::string>(reading, "ordem_bytes", "leitura"), "leitura");
    const auto blocks = reading["blocos"];
    if (!blocks || !blocks.IsSequence() || blocks.size() == 0) invalid("leitura: informe ao menos um bloco");
    for (const auto& node : blocks) {
        const int start = inRange(required<int>(node, "inicio", "bloco"), 0, 65535, "inicio", "bloco");
        const int count = inRange(required<int>(node, "quantidade", "bloco"), 1, kMaxRegistersPerRequest, "quantidade", "bloco");
        if (start + count > 65536) invalid("bloco: passa do último endereço Modbus");
        map.blocks.push_back({static_cast<uint16_t>(start), static_cast<uint16_t>(count), optional(node, "opcional", false, "bloco")});
    }

    if (const auto ratios = root["relacoes"]) {
        RatioRegisters r;
        for (const auto& [key, target] : {std::pair("tc", &r.tc), std::pair("tp", &r.tp)}) {
            const auto addresses = required<std::vector<int>>(ratios, key, "relacoes");
            if (addresses.size() != 2) invalid(std::string("relacoes: '") + key + "' precisa de dois endereços");
            for (size_t i = 0; i < 2; ++i) (*target)[i] = static_cast<uint16_t>(inRange(addresses[i], 0, 65534, key, "relacoes"));
        }
        const auto [first, last] = std::minmax({r.tc[0], r.tc[1], r.tp[0], r.tp[1]});
        if (last - first + 2 > kMaxRegistersPerRequest) invalid("relacoes: os endereços precisam caber em uma leitura");
        r.block = {first, static_cast<uint16_t>(last - first + 2)};
        map.ratios = r;
    }

    if (const auto memory = root["memoria_massa"]) {
        if (required<std::string>(memory, "protocolo", "memoria_massa") != "cck") invalid("memoria_massa: protocolo desconhecido");
        map.memoryPort = inRange(optional(memory, "porta", 5003, "memoria_massa"), 1, 65535, "porta", "memoria_massa");
    }

    const auto parameters = root["parametros"];
    if (!parameters || !parameters.IsSequence() || parameters.size() == 0) invalid("falta a lista 'parametros'");
    std::set<std::string> ids;
    for (const auto& node : parameters) {
        Parameter p;
        p.id = required<std::string>(node, "id", "parâmetro");
        const std::string where = "parâmetro '" + p.id + "'";
        if (!ids.insert(p.id).second) invalid(where + ": id repetido");
        p.name = required<std::string>(node, "nome", where);
        p.group = optional<std::string>(node, "grupo", "Outros", where);
        p.unit = optional<std::string>(node, "unidade", "", where);
        p.address = static_cast<uint16_t>(inRange(required<int>(node, "endereco", where), 0, 65535, "endereco", where));
        p.type = parseType(required<std::string>(node, "tipo", where), where);
        p.scale = parseScale(node["escala"], where);
        if (node["ordem_bytes"]) p.byteOrder = parseByteOrder(required<std::string>(node, "ordem_bytes", where), where);
        p.absolute = optional(node, "absoluto", false, where);
        p.decimals = inRange(optional(node, "casas", 2, where), 0, 6, "casas", where);

        bool covered = false;
        for (const auto& block : map.blocks) covered = covered || contains(block, p);
        if (!covered) invalid(where + ": endereço fora dos blocos de leitura");
        map.parameters.push_back(std::move(p));
    }
    return map;
}

} // namespace

RegisterMap RegisterMap::parse(const std::string& yaml) {
    try {
        return build(YAML::Load(yaml));
    } catch (const YAML::ParserException& e) {
        invalid("YAML inválido na linha " + std::to_string(e.mark.line + 1) + ": " + e.msg);
    } catch (const YAML::Exception& e) {
        invalid(std::string("YAML inválido: ") + e.what());
    }
}

RegisterMap RegisterMap::load(const std::filesystem::path& file) {
    const auto u8name = file.filename().u8string();
    const std::string name(u8name.begin(), u8name.end());
    // Abre pelo path, e não por string: no Windows isso preserva acentos no caminho.
    std::ifstream in(file, std::ios::binary);
    if (!in) invalid("Não foi possível abrir o mapa " + name);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    try {
        return parse(text);
    } catch (const std::runtime_error& e) {
        invalid(name + ": " + e.what());
    }
}

int RegisterMap::indexOf(std::string_view id) const {
    for (size_t i = 0; i < parameters.size(); ++i)
        if (parameters[i].id == id) return static_cast<int>(i);
    return -1;
}

bool RegisterMap::usesRatios() const {
    return std::any_of(parameters.begin(), parameters.end(), [](const Parameter& p) { return p.scale.rtc || p.scale.rtp; });
}

double RegisterMap::decodeRatio(const std::vector<uint8_t>& data, uint16_t address) const {
    if (!ratios || address < ratios->block.start) return std::numeric_limits<double>::quiet_NaN();
    const size_t offset = static_cast<size_t>(address - ratios->block.start) * 2;
    if (offset + 4 > data.size()) return std::numeric_limits<double>::quiet_NaN();
    return decodeRaw(data.data() + offset, ValueType::Float32, byteOrder);
}

std::vector<double> RegisterMap::decode(const std::vector<std::vector<uint8_t>>& blockData,
                                        double rtc, double rtp) const {
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    std::vector<double> values;
    values.reserve(parameters.size());
    for (const auto& p : parameters) {
        double value = kNaN;
        for (size_t i = 0; i < blocks.size() && i < blockData.size(); ++i) {
            if (!contains(blocks[i], p)) continue;
            const size_t offset = static_cast<size_t>(p.address - blocks[i].start) * 2;
            if (offset + static_cast<size_t>(registersOf(p.type)) * 2 <= blockData[i].size())
                value = p.scale.apply(decodeRaw(blockData[i].data() + offset, p.type, p.byteOrder.value_or(byteOrder)), rtc, rtp);
            if (p.absolute) value = std::abs(value);
            break;
        }
        values.push_back(std::isfinite(value) ? value : kNaN);
    }
    return values;
}

} // namespace fasor
