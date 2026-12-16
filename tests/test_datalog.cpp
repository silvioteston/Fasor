// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "datalog/Datalog.h"
#include "medidor/RecentReadings.h"

#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>
#include <map>

using namespace fasor;
using namespace std::chrono_literals;

namespace {

LocalTime at(const char* text) { return parseDateTime(text).value(); }

WindowStats statsOf(std::initializer_list<double> values) {
    WindowStats s;
    for (const double v : values) s.add(v);
    return s;
}

std::shared_ptr<const RegisterMap> cck() {
    static const auto map = std::make_shared<const RegisterMap>(RegisterMap::load(std::string(FASOR_MAPAS) + "/cck.yaml"));
    return map;
}

std::vector<double> values(const RegisterMap& map, std::map<std::string, double> known) {
    std::vector<double> v(map.parameters.size(), std::numeric_limits<double>::quiet_NaN());
    for (const auto& [id, value] : known) v[static_cast<size_t>(map.indexOf(id))] = value;
    return v;
}

std::filesystem::path freshFile(const char* name) {
    const auto file = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove(file);
    return file;
}

} // namespace

TEST_CASE("resumo de uma janela") {
    auto s = statsOf({220, 222, std::nan(""), 218, 224});
    CHECK(s.count == 4);
    CHECK(s.mean == doctest::Approx(221));
    CHECK(s.deviation() == doctest::Approx(std::sqrt(5.0)));
    CHECK(s.minimum == 218);
    CHECK(s.maximum == 224);
    CHECK(s.first == 220);
    CHECK(s.last == 224);
    CHECK(std::isnan(WindowStats{}.deviation()));

    // Juntar dois resumos dá o mesmo que resumir tudo de uma vez.
    auto joined = statsOf({220, 222});
    joined.merge({});
    joined.merge(statsOf({218, 224}));
    CHECK(joined.count == s.count);
    CHECK(joined.mean == doctest::Approx(s.mean));
    CHECK(joined.deviation() == doctest::Approx(s.deviation()));
    CHECK(joined.first == 220);
    CHECK(joined.last == 224);
    joined.scale(0.1);
    CHECK(joined.mean == doctest::Approx(22.1));
    CHECK(joined.deviation() == doctest::Approx(std::sqrt(0.05)));
}

TEST_CASE("janelas juntadas e consumo") {
    std::vector<Window> w;
    for (int i = 0; i < 20; ++i) w.push_back({at("15/12/2026 08:50:00") + i * 1min, statsOf({100.0 + i, 100.5 + i})}); // 1 por minuto
    const auto hours = rollUp(w, 1h);
    REQUIRE(hours.size() == 2);
    CHECK(hours[0].start == at("15/12/2026 08:00"));
    CHECK(hours[0].stats.count == 20);
    CHECK(hours[1].stats.minimum == 110);

    auto bars = consumptionBars(w, 1min, 10min);
    REQUIRE(bars.size() == 2);
    CHECK(bars[0].energy == doctest::Approx(9.5)); // a primeira janela não tem anterior
    CHECK(bars[1].energy == doctest::Approx(10));
    CHECK_FALSE(bars[1].partial);
    CHECK(totalConsumption(w) == doctest::Approx(19.5));

    // Lacuna de 08:55 a 09:04: fica no total, mas não dá para dizer em qual das barras.
    w.erase(w.begin() + 5, w.begin() + 15);
    bars = consumptionBars(w, 1min, 10min);
    CHECK(bars[0].energy == doctest::Approx(4.5));
    CHECK(bars[0].partial);
    CHECK(bars[1].energy == doctest::Approx(4.5));
    CHECK(totalConsumption(w) == doctest::Approx(19.5));
    CHECK(consumptionBars(w, 1min, 24h)[0].energy == doctest::Approx(19.5)); // a lacuna cabe na barra do dia

    // Medidor zerado: não vira consumo negativo.
    w.push_back({w.back().start + 1min, statsOf({0, 2})});
    CHECK(totalConsumption(w) == doctest::Approx(21.5));
}

TEST_CASE("janelas alinhadas ao relógio") {
    DatalogMeter meter;
    meter.series = {{1, "v_a", "", "", "", 1, false}, {2, "kwh_pos", "", "", "", 2, true}, {3, "nao_existe", "", "", "", 1, false}};
    WindowBuilder builder(10min, meter);
    const auto& map = *cck();
    std::vector<SeriesWindow> out;
    builder.add(map, values(map, {{"v_a", 220}, {"kwh_pos", 50}}), at("15/12/2026 08:07"), out);
    builder.add(map, values(map, {{"v_a", 222}, {"kwh_pos", 51}}), at("15/12/2026 08:09:59"), out);
    CHECK(out.empty());
    builder.add(map, values(map, {{"v_a", 230}}), at("15/12/2026 08:10"), out);
    REQUIRE(out.size() == 2);
    CHECK(out[0].window.start == at("15/12/2026 08:00"));
    CHECK(out[0].window.stats.mean == 221);
    CHECK(out[1].counter);
    CHECK(out[1].window.stats.last == 51);
    builder.closeEnded(at("15/12/2026 08:20"), out);
    CHECK(out.size() == 2);
    builder.closeEnded(at("15/12/2026 08:20:02"), out);
    CHECK(out.size() == 3);
    builder.closeEnded(at("15/12/2026 09:00"), out); // sem leitura, sem janela
    CHECK(out.size() == 3);
}

TEST_CASE("sessão gravada, retomada e excluída") {
    const auto file = freshFile("fasor-teste-datalog.db");
    const auto map = cck();
    Reading reading;
    // Longe da virada da hora, para tudo cair em uma janela só.
    reading.time = std::chrono::floor<std::chrono::hours>(std::chrono::system_clock::now()) + 20min;
    int session = 0;
    {
        Datalog log(file);
        CHECK_FALSE(log.recording());
        session = log.start({"Teste", 1h, 5s, 0s, {{7, "RU", map}}});
        CHECK(log.recording(7));
        CHECK(log.interval(7) == 5s);
        CHECK_FALSE(log.interval(8));
        reading.values = values(*map, {{"v_a", 220}, {"kwh_pos", 10}, {"p_a", 1000}, {"s_a", 1000}, {"fp_a", 1}, {"fw_ver", 3.5}});
        log.add(7, *map, reading);
        log.add(8, *map, reading);
    } // fechar o programa grava a janela incompleta
    {
        Datalog log(file);
        CHECK(log.recording(7));
        reading.values = values(*map, {{"v_a", 224}, {"kwh_pos", 12}, {"p_a", 100}, {"s_a", 200}, {"fp_a", 0.5}});
        log.add(7, *map, reading);
        log.stop(session);
        CHECK_FALSE(log.recording());
        const auto sessions = log.sessions();
        REQUIRE(sessions.size() == 1);
        CHECK(sessions[0].end);
        CHECK(sessions[0].window == 1h);
        const auto& meter = sessions[0].meters.at(0);
        CHECK(meter.name == "RU");
        CHECK(!meter.find("fw_ver"));
        const auto v = log.windows(meter, *meter.find("v_a"), 1h);
        REQUIRE(v.size() == 1);
        CHECK(v[0].stats.count == 2);
        CHECK(v[0].stats.mean == doctest::Approx(222));
        CHECK(v[0].stats.deviation() == doctest::Approx(2));
        const auto energy = log.windows(meter, *meter.find("kwh_pos"), 1h);
        CHECK(energy.at(0).stats.first == 10);
        CHECK(energy.at(0).stats.last == 12);
        const auto factor = log.windows(meter, *meter.find("fp_a"), 1h);
        CHECK(factor.at(0).stats.mean == doctest::Approx(1100.0 / 1200)); // e não 0,75
        CHECK(factor.at(0).stats.minimum == 0.5);
        log.erase(session);
        CHECK(log.sessions().empty());
        CHECK(log.windows(meter, *meter.find("v_a"), 1h).empty());
    }
    std::filesystem::remove(file);
}

TEST_CASE("sessão com tempo definido termina sozinha") {
    const auto file = freshFile("fasor-teste-datalog-fim.db");
    {
        Datalog log(file);
        log.start({"Curta", 60s, 1s, 1s, {{1, "A", cck()}}});
        for (int i = 0; i < 100 && log.recording(); ++i) std::this_thread::sleep_for(100ms);
        CHECK_FALSE(log.recording());
        for (int i = 0; i < 20 && !log.sessions()[0].end; ++i) std::this_thread::sleep_for(100ms);
        const auto s = log.sessions()[0];
        CHECK(s.end == s.plannedEnd);
    }
    std::filesystem::remove(file);
}

TEST_CASE("última hora de leituras") {
    RecentReadings recent;
    const auto start = at("15/12/2026 08:00");
    for (int i = 0; i < 5; ++i) recent.add(start + i * 10s, {1.0 * i, 10.0 * i});
    recent.add(start + 40s, {9, 90}); // mesmo segundo: fica a última
    recent.add(start + 100s, {5, 50});
    const auto c = recent.since(start + 20s, {1}, 25s);
    REQUIRE(c.times.size() == 5); // 20, 30 e 40 s, o vazio, e 100 s
    CHECK(c.values[0][0] == 20);
    CHECK(c.values[0][2] == 90);
    CHECK(std::isnan(c.values[0][3]));
    CHECK(c.values[0][4] == 50);
    recent.add(start + 1h + 30s, {7, 70});
    CHECK(recent.since(start, {0}, 24h).times.front() == start + 30s);
    recent.add(start + 35s, {8, 80}); // o relógio voltou: some só o que é depois disso
    const auto after = recent.since(start, {0}, 24h);
    CHECK(after.times == std::vector{start + 30s, start + 35s});
    CHECK(after.values[0][1] == 8);
}
