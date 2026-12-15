#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fasor {

enum class ByteOrder { ABCD, BADC, CDAB, DCBA };
enum class ValueType { Float32, Float32Pair, Int16, UInt16, Int32, UInt32 };

struct Scale {
    double factor = 1.0;
    bool rtc = false;
    bool rtp = false;
    double apply(double value, double rtcRatio, double rtpRatio) const {
        return value * factor * (rtc ? rtcRatio : 1.0) * (rtp ? rtpRatio : 1.0);
    }
};

struct Parameter {
    std::string id;
    std::string name;
    std::string group;
    std::string unit;
    uint16_t address = 0;
    ValueType type = ValueType::Float32;
    Scale scale;
    int decimals = 2;
};

struct RegisterBlock {
    uint16_t start = 0;
    uint16_t count = 0;
};

// Onde o medidor guarda o TC e o TP programados: dois float32 cada, primário e secundário.
struct RatioRegisters {
    std::array<uint16_t, 2> tc{};
    std::array<uint16_t, 2> tp{};
    RegisterBlock block; // cobre os quatro
};

// Mapa de registradores de uma marca, carregado de mapas/*.yaml
struct RegisterMap {
    std::string brand;
    std::vector<std::string> models;
    uint16_t port = 502;
    int timeoutMs = 1000;
    uint8_t function = 3;
    ByteOrder byteOrder = ByteOrder::ABCD;
    std::vector<RegisterBlock> blocks;
    std::vector<Parameter> parameters;
    std::optional<RatioRegisters> ratios;

    // Lançam std::runtime_error com mensagem para o usuário se o mapa for inválido.
    static RegisterMap load(const std::filesystem::path& file);
    static RegisterMap parse(const std::string& yaml);

    // Índice em parameters, ou -1
    int indexOf(std::string_view id) const;

    // blockData[i] são os bytes do blocks[i]. O resultado segue a ordem de parameters,
    // com NaN onde o medidor não forneceu um número válido.
    std::vector<double> decode(const std::vector<std::vector<uint8_t>>& blockData,
                               double rtc, double rtp) const;
    // Um float32 do bloco de relações; NaN se address estiver fora dele.
    double decodeRatio(const std::vector<uint8_t>& data, uint16_t address) const;
};

} // namespace fasor
