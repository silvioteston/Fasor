// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "app/Config.h"
#include "medidor/VoltageWatch.h"

#include <doctest/doctest.h>

#include <cmath>
#include <string>

using namespace fasor;
using namespace std::chrono_literals;

namespace {

RegisterMap voltages() {
    RegisterMap map;
    for (const char* id : {"v_a", "v_b", "v_c"}) {
        map.parameters.emplace_back();
        map.parameters.back().id = id;
    }
    return map;
}

// Lê a fase A em um medidor 380/220 fase-neutro, de step em step. B e C ficam em 220 V.
struct Bench {
    RegisterMap map = voltages();
    VoltageWatch watch{voltageLimits("380/220", 0, VoltageKind::PhaseNeutral).value(), 10s};
    LocalTime start = parseDateTime("15/12/2026 08:00").value(), time = start;
    std::chrono::steady_clock::time_point at{};

    void read(double v, int times, std::chrono::seconds step = 1s) {
        for (int i = 0; i < times; ++i) {
            watch.add(map, {v, 220, 220}, time, at);
            time += step;
            at += step;
        }
    }
};

} // namespace

TEST_CASE("faixas do PRODIST") {
    const auto low = voltageLimits("380/220", 0, VoltageKind::PhaseNeutral).value();
    CHECK(low.classify(202) == VoltageBand::Adequate);
    CHECK(low.classify(231) == VoltageBand::Adequate);
    CHECK(low.classify(231.1) == VoltageBand::Precarious);
    CHECK(low.classify(233) == VoltageBand::Precarious);
    CHECK(low.classify(233.1) == VoltageBand::Critical);
    CHECK(low.classify(201.9) == VoltageBand::Precarious);
    CHECK(low.classify(191) == VoltageBand::Precarious);
    CHECK(low.classify(190.9) == VoltageBand::Critical);
    CHECK(low.classify(0) == VoltageBand::Critical);
    CHECK(voltageLimits("380/220", 0, VoltageKind::PhasePhase) == VoltageLimits{331, 350, 399, 403});
    CHECK(voltageLimits("220/127", 0, VoltageKind::PhaseNeutral) == VoltageLimits{110, 117, 133, 135});
    for (const char* system : kLowVoltageSystems)
        for (const auto kind : {VoltageKind::PhaseNeutral, VoltageKind::PhasePhase}) { // a nominal é adequada, e os limites estão em ordem
            const auto l = voltageLimits(system, 0, kind).value();
            const std::string text = system;
            const double nominal = std::stod(kind == VoltageKind::PhasePhase ? text : text.substr(text.find('/') + 1));
            CHECK(l.classify(nominal) == VoltageBand::Adequate);
            CHECK(l.criticalLow < l.adequateLow);
            CHECK(l.adequateHigh < l.criticalHigh);
        }
    const auto medium = voltageLimits(kMediumVoltage, 13800, VoltageKind::PhasePhase).value();
    CHECK(medium.classify(13800 * 0.94) == VoltageBand::Adequate);
    CHECK(medium.classify(13800 * 0.92) == VoltageBand::Precarious);
    CHECK(medium.classify(13800 * 0.89) == VoltageBand::Critical);
    CHECK(medium.classify(13800 * 1.06) == VoltageBand::Critical); // não há precária acima
    CHECK(voltageLimits(kMediumVoltage, 13800, VoltageKind::PhaseNeutral)->classify(7967) == VoltageBand::Adequate);
    CHECK_FALSE(voltageLimits("outro", 0, VoltageKind::PhaseNeutral));

    MeterConfig config; // 380/220, fase-neutro
    CHECK(limitsOf(config, "v_b")->adequateLow == 202);
    CHECK(limitsOf(config, "v_bc")->adequateLow == 350);
    CHECK_FALSE(limitsOf(config, "i_a"));
}

TEST_CASE("ocorrências de tensão") {
    Bench b;
    b.read(220, 10);
    SUBCASE("um desvio curto não conta") {
        b.read(180, 4);
        b.read(220, 1);
        b.read(180, 4);
        b.read(220, 5);
        CHECK(b.watch.active().empty());
        CHECK_FALSE(b.watch.takeAlarm());
    }
    SUBCASE("uma leitura isolada não conta, mesmo com intervalo longo") {
        b.read(180, 1, 10s);
        b.read(220, 3, 10s);
        CHECK(b.watch.active().empty());
    }
    SUBCASE("começo, piora e fim") {
        const auto start = b.time;
        b.read(200, 10);
        auto active = b.watch.active();
        REQUIRE(active.size() == 1);
        CHECK(active[0].phase == 0);
        CHECK_FALSE(active[0].high);
        CHECK(active[0].start == start);
        CHECK(active[0].worst == VoltageBand::Precarious);
        CHECK(b.watch.takeAlarm());
        CHECK_FALSE(b.watch.takeAlarm());
        CHECK(b.watch.take().size() == 1);
        CHECK(b.watch.take().empty()); // nada novo para gravar

        b.read(185, 1);
        CHECK(b.watch.takeAlarm()); // virou crítica
        b.read(195, 5);
        active = b.watch.active();
        CHECK(active[0].worst == VoltageBand::Critical);
        CHECK(active[0].extreme == 185);
        CHECK(active[0].now == VoltageBand::Precarious);

        b.read(220, 30); // volta por pouco tempo: é a mesma ocorrência
        b.read(200, 1);
        CHECK(b.watch.active()[0].start == start);
        const auto end = b.time;
        b.read(220, 62);
        CHECK(b.watch.active().empty());
        const auto changed = b.watch.take();
        REQUIRE(changed.size() == 1); // só a última versão
        CHECK_FALSE(changed[0].open);
        CHECK(changed[0].last == end);
        CHECK_FALSE(b.watch.takeAlarm());
    }
    SUBCASE("de um lado ao outro são duas") {
        b.read(200, 10);
        const auto high = b.time;
        b.read(232, 10);
        const auto changed = b.watch.take();
        REQUIRE(changed.size() == 2);
        CHECK_FALSE(changed[0].open);
        CHECK(changed[0].last == high);
        CHECK(changed[1].high);
        CHECK(changed[1].start == high);
        CHECK(changed[1].open);
    }
    SUBCASE("sem leituras por muito tempo, termina na última") {
        b.read(200, 10);
        const auto last = b.time - 1s;
        b.time += 1h;
        b.at += 1h;
        b.read(200, 1);
        CHECK(b.watch.active().empty());
        const auto changed = b.watch.take();
        REQUIRE(changed.size() == 1);
        CHECK(changed[0].last == last);
        CHECK_FALSE(changed[0].open);
    }
    SUBCASE("ao terminar, encerra e ignora o resto") {
        b.read(200, 10);
        b.watch.finish();
        b.read(200, 10);
        CHECK(b.watch.active().empty());
        CHECK_FALSE(b.watch.take().back().open);
    }
    SUBCASE("valor que o medidor não informou não muda nada") {
        b.read(200, 10);
        b.read(std::nan(""), 100);
        CHECK(b.watch.active().size() == 1);
    }
}
