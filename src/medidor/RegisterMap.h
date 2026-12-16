// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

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
    std::optional<ByteOrder> byteOrder; // se for diferente da do mapa
    bool absolute = false;              // descarta o sinal
    int decimals = 2;
};

struct RegisterBlock {
    uint16_t start = 0;
    uint16_t count = 0;
    bool optional = false; // nem todo modelo tem: uma exceção Modbus aqui não derruba a leitura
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
    int unit = 1; // sugerido no cadastro
    int timeoutMs = 1000;
    int settleMs = 0; // espera entre conectar e a primeira leitura
    uint8_t function = 3;
    ByteOrder byteOrder = ByteOrder::ABCD;
    std::vector<RegisterBlock> blocks;
    std::vector<Parameter> parameters;
    std::optional<RatioRegisters> ratios;
    int memoryPort = 0; // porta sugerida da memória de massa; 0 = o app não sabe lê-la neste medidor

    // Lançam std::runtime_error com mensagem para o usuário se o mapa for inválido.
    static RegisterMap load(const std::filesystem::path& file);
    static RegisterMap parse(const std::string& yaml);

    // Índice em parameters, ou -1
    int indexOf(std::string_view id) const;
    // Falso se o medidor já entrega tudo no primário, caso em que RTC e RTP não têm efeito.
    bool usesRatios() const;

    // blockData[i] são os bytes do blocks[i]. O resultado segue a ordem de parameters,
    // com NaN onde o medidor não forneceu um número válido.
    std::vector<double> decode(const std::vector<std::vector<uint8_t>>& blockData,
                               double rtc, double rtp) const;
    // Um float32 do bloco de relações; NaN se address estiver fora dele.
    double decodeRatio(const std::vector<uint8_t>& data, uint16_t address) const;
};

} // namespace fasor
