// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "medidor/RegisterMap.h"
#include "medidor/TransformerRatio.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

using namespace fasor;

namespace {

std::string yamlWith(const std::string& order, const std::string& parameter) {
    return "medidor: { marca: X, modelos: [Y] }\n"
           "leitura: { ordem_bytes: " + order + ", blocos: [ { inicio: 100, quantidade: 4 } ] }\n"
           "parametros:\n  - " + parameter + "\n";
}

double decodeOne(const std::string& order, const std::string& type, std::vector<uint8_t> bytes,
                 const std::string& scale = "1", double rtc = 1, double rtp = 1) {
    const auto map = RegisterMap::parse(yamlWith(
        order, "{ id: x, nome: X, endereco: 100, tipo: " + type + ", escala: " + scale + " }"));
    return map.decode({std::move(bytes)}, rtc, rtp).at(0);
}

} // namespace

// 220.5f = 0x435C8000
TEST_CASE("float32 nas quatro ordens de bytes") {
    CHECK(decodeOne("ABCD", "float32", {0x43, 0x5C, 0x80, 0x00}) == 220.5);
    CHECK(decodeOne("BADC", "float32", {0x5C, 0x43, 0x00, 0x80}) == 220.5);
    CHECK(decodeOne("CDAB", "float32", {0x80, 0x00, 0x43, 0x5C}) == 220.5);
    CHECK(decodeOne("DCBA", "float32", {0x00, 0x80, 0x5C, 0x43}) == 220.5);
}

TEST_CASE("tipos inteiros com sinal e sem sinal") {
    CHECK(decodeOne("ABCD", "int16", {0xFF, 0xFE}) == -2);
    CHECK(decodeOne("ABCD", "uint16", {0xFF, 0xFE}) == 65534);
    CHECK(decodeOne("BADC", "uint16", {0xFE, 0xFF}) == 65534);
    CHECK(decodeOne("CDAB", "int32", {0xFF, 0xFE, 0xFF, 0xFF}) == -2);
    CHECK(decodeOne("ABCD", "uint32", {0xFF, 0xFF, 0xFF, 0xFE}) == 4294967294.0);
}

TEST_CASE("escalas") {
    const std::vector<uint8_t> raw{0x43, 0x5C, 0x80, 0x00};
    CHECK(decodeOne("ABCD", "float32", raw, "rtc", 10, 3) == 2205);
    CHECK(decodeOne("ABCD", "float32", raw, "rtp", 10, 3) == 661.5);
    CHECK(decodeOne("ABCD", "float32", raw, "rtc*rtp", 10, 3) == 6615);
    CHECK(decodeOne("ABCD", "float32", raw, "0.5", 10, 3) == 110.25);
    CHECK(decodeOne("ABCD", "float32", raw, "0.5*rtc*rtp", 10, 3) == 3307.5);
}

TEST_CASE("energia em par de floats não perde a parte fracionária") {
    // 1234567.0f = 0x4996B438 e 890000.0f = 0x49594900; em float32 o resultado seria 1234567.875
    const double v = decodeOne("ABCD", "float32_par", {0x49, 0x96, 0xB4, 0x38, 0x49, 0x59, 0x49, 0x00});
    CHECK(v == doctest::Approx(1234567.89).epsilon(1e-12));
}

TEST_CASE("valor não finito ou dado faltando vira NaN") {
    CHECK(std::isnan(decodeOne("ABCD", "float32", {0x7F, 0xC0, 0x00, 0x00})));
    CHECK(std::isnan(decodeOne("ABCD", "float32", {0x7F, 0x80, 0x00, 0x00})));
    CHECK(std::isnan(decodeOne("ABCD", "float32", {0x43, 0x5C})));
}

TEST_CASE("mapa inválido é recusado") {
    const auto rejects = [](const std::string& order, const std::string& parameter) {
        CHECK_THROWS_AS(RegisterMap::parse(yamlWith(order, parameter)), std::runtime_error);
    };
    rejects("XYZW", "{ id: x, nome: X, endereco: 100, tipo: float32 }");
    rejects("ABCD", "{ id: x, nome: X, endereco: 100, tipo: float99 }");
    rejects("ABCD", "{ id: x, nome: X, endereco: 100, tipo: float32, escala: rtx }");
    for (const char* scale : {"0", "''", "rtc*", "rtc*rtc", "2*x"})
        rejects("ABCD", std::string("{ id: x, nome: X, endereco: 100, tipo: float32, escala: ") + scale + " }");
    rejects("ABCD", "{ id: x, nome: X, endereco: 100, tipo: float32, ordem_bytes: XYZW }");
    rejects("ABCD", "{ id: x, nome: X, endereco: 103, tipo: float32 }"); // passa do fim do bloco
    rejects("ABCD", "{ id: x, nome: X, endereco: 99, tipo: float32 }");
    rejects("ABCD", "{ id: x, endereco: 100, tipo: float32 }"); // sem nome
    rejects("ABCD", "{ id: x, nome: X, endereco: 100, tipo: int16 }\n"
                    "  - { id: x, nome: X, endereco: 101, tipo: int16 }"); // id repetido
    CHECK_THROWS_AS(RegisterMap::parse("medidor: ["), std::runtime_error);
    CHECK_THROWS_AS(RegisterMap::parse(""), std::runtime_error);
    CHECK_THROWS_AS(RegisterMap::load("nao-existe.yaml"), std::runtime_error);
}

TEST_CASE("ordem de bytes e sinal por parâmetro") {
    const auto map = RegisterMap::parse(yamlWith("DCBA", "{ id: x, nome: X, endereco: 100, tipo: float32, absoluto: true }\n"
                                                         "  - { id: y, nome: Y, endereco: 102, tipo: uint16, escala: 0.01, ordem_bytes: ABCD }"));
    const auto values = map.decode({{0x00, 0x80, 0x5C, 0xC3, 0x00, 0xD2}}, 1, 1); // -220.5 e 210
    CHECK(values[0] == 220.5);
    CHECK(values[1] == doctest::Approx(2.1));
}

// Bytes dos exemplos dos manuais
TEST_CASE("mapas Kron e Embrasul") {
    const auto value = [](const RegisterMap& map, const char* id, std::vector<uint8_t> bytes) {
        const auto& p = map.parameters.at(static_cast<size_t>(map.indexOf(id)));
        std::vector<std::vector<uint8_t>> data;
        for (const auto& b : map.blocks) {
            data.emplace_back(b.count * 2u);
            if (p.address >= b.start && p.address < b.start + b.count)
                std::copy(bytes.begin(), bytes.end(), data.back().begin() + (p.address - b.start) * 2);
        }
        return map.decode(data, 40, 1).at(static_cast<size_t>(map.indexOf(id)));
    };
    const auto folder = std::filesystem::path(FASOR_MAPAS);
    const auto konect = RegisterMap::load(folder / "kron_konect.yaml");
    CHECK(konect.unit == 255);
    CHECK(konect.settleMs == 200);
    CHECK(value(konect, "freq", {0x00, 0x00, 0x70, 0x42}) == 60);
    CHECK(value(konect, "v_a", {0x00, 0x00, 0x61, 0x43}) == 225);
    const auto multK = RegisterMap::load(folder / "kron_mult-k.yaml");
    CHECK(value(multK, "freq", {0x00, 0x00, 0x70, 0x42}) == 60);
    const auto embrasul = RegisterMap::load(folder / "embrasul.yaml");
    CHECK(embrasul.port == 1001);
    CHECK(value(embrasul, "v_a", {0x38, 0x88, 0x43, 0x16}) == doctest::Approx(150.2208)); // 43163888
    for (const auto* map : {&konect, &multK, &embrasul}) {
        CHECK(!map->usesRatios());
        for (const char* id : {"v_a", "v_b", "v_c", "p_3f", "fp_3f", "kwh_pos", "kwh_neg", "kvarh_ind", "kvarh_cap"}) CHECK(map->indexOf(id) >= 0);
    }
}

TEST_CASE("mapa CCK distribuído") {
    const auto map = RegisterMap::load(std::filesystem::path(FASOR_MAPAS) / "cck.yaml");
    CHECK(map.brand == "CCK");
    CHECK(map.models == std::vector<std::string>{"CCK7550", "CCK7200"});
    CHECK(map.byteOrder == ByteOrder::CDAB);
    CHECK(map.parameters.size() == 34);
    CHECK(map.usesRatios());
    CHECK(map.unit == 1);
    CHECK(map.indexOf("v_a") >= 0);
    CHECK(map.indexOf("inexistente") == -1);
}

TEST_CASE("mapa CCK decodifica bytes capturados de um medidor real") {
    const auto map = RegisterMap::load(std::filesystem::path(FASOR_MAPAS) / "cck.yaml");
    std::vector<uint8_t> block(244, 0);
    const std::vector<uint8_t> firmware{0x00, 0x00, 0x40, 0x60}; // registradores 1024 e 1025
    std::copy(firmware.begin(), firmware.end(), block.begin());
    CHECK(map.decode({block}, 1, 1).at(static_cast<size_t>(map.indexOf("fw_ver"))) == 3.5);
}

TEST_CASE("RTC e RTP programadas no medidor") {
    using Source = TransformerRatio::Source;
    // Bytes de um CCK7550 real (firmware 3.5), de 1144 a 1151: TP 380/380 e TC 400/5
    const std::vector<uint8_t> data{0x00, 0x00, 0x43, 0xBE, 0x00, 0x00, 0x43, 0xBE, 0x00, 0x00, 0x40, 0xA0, 0x00, 0x00, 0x43, 0xC8};
    const auto map = RegisterMap::load(std::filesystem::path(FASOR_MAPAS) / "cck.yaml");
    REQUIRE(map.ratios);
    CHECK(map.ratios->block.start == 1144);
    CHECK(map.ratios->block.count == 8);
    const auto& r = *map.ratios;
    const auto rtc = ratioFromDevice(map.decodeRatio(data, r.tc[0]), map.decodeRatio(data, r.tc[1]), 1);
    const auto rtp = ratioFromDevice(map.decodeRatio(data, r.tp[0]), map.decodeRatio(data, r.tp[1]), 1);
    CHECK(rtc.value == 80);
    CHECK(rtc.text == "400/5");
    CHECK(rtp.value == 1);
    CHECK(rtp.fromDevice());
    CHECK(ratioWarning(rtc, rtp).empty());
    CHECK(ratioFromDevice(400, 5, 1).value == 80); // ordem do manual

    for (const auto& [a, b] : {std::pair(1.0, 1.0), {0.0, 0.0}, {0.0, 5.0}, {-400.0, 5.0}, {std::nan(""), 5.0}, {1e30, 5.0}}) {
        const auto fallback = ratioFromDevice(a, b, 40);
        CHECK(fallback.source == Source::NotProgrammed);
        CHECK(fallback.value == 40);
        CHECK(ratioWarning(fallback, rtp).find("cadastro: 40") != std::string::npos);
    }
    // Sem TP programado nem cadastrado é o normal em baixa tensão
    CHECK(ratioWarning(rtc, ratioFromDevice(1, 1, 1)).empty());
    CHECK(!ratioWarning(rtc, ratioFromDevice(1, 1, 120)).empty());
}
