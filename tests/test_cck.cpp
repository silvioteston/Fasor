#include "cck/CckClient.h"
#include "cck/MassMemory.h"
#include "cck/MemoryStats.h"

#include <doctest/doctest.h>

using namespace fasor;

namespace {

std::string hex(const std::vector<uint8_t>& bytes) {
    std::string out;
    for (const uint8_t b : bytes) for (const int n : {b >> 4, b & 15}) out += "0123456789abcdef"[n];
    return out;
}

std::string frame(uint8_t command, std::vector<uint8_t> data = {}) { return hex(CckClient::frame(1, command, data)); }
MemoryInterval interval(LocalTime start, double energy, double voltage) {
    MemoryInterval i;
    i.start = start;
    i[MemoryValue::Energy] = energy;
    i[MemoryValue::VoltageA] = voltage;
    return i;
}

LocalTime at(const char* text) { return parseDateTime(text).value(); }

// De 00:00 a 00:30 do dia 2, com 10 Wh por intervalo e 3 Wh no de 15 minutos em curso
MassMemory sample() {
    MassMemory m;
    for (int i = 0; i < 6; ++i) m.intervals.push_back(interval(at("02/12/2026") + i * MassMemory::kStep, 10, 220));
    m.until = at("02/12/2026 00:30");
    m.clock = at("02/12/2026 00:34:10");
    m.computer = at("02/12/2026 00:30:10");
    m.pending = 3;
    return m;
}

} // namespace

TEST_CASE("pedidos ao CCK iguais aos capturados do software do fabricante") {
    CHECK(frame(0x01) == "000007000000000701aa000a001002014d0110033d7b");
    CHECK(frame(0x05, {20, 11, 26, 0, 0, 0x20, 1, 0}) == "000007000000000701010012001002014d05140b1a000020010010039132");
    CHECK(frame(0x05, {16, 11, 26, 0, 0, 0x20, 1, 0}).find("4d0510100b1a0000200100") != std::string::npos); // 10 vai em dobro
}

TEST_CASE("leitura em um instante passado") {
    auto m = sample();
    CHECK(m.energySince(at("02/12/2026")) == doctest::Approx(0.063));
    CHECK(m.energySince(at("02/12/2026 00:20")) == doctest::Approx(0.023));
    CHECK(m.energySince(at("02/12/2026 00:30")) == doctest::Approx(0.003));
    CHECK(m.covers(at("02/12/2026 00:30")));
    CHECK_FALSE(m.covers(at("02/12/2026 00:35")));
    CHECK_FALSE(m.covers(at("02/12/2026 00:12")));
    CHECK_FALSE(m.covers(at("01/12/2026 23:55")));
    CHECK(m.clockError() == std::chrono::minutes(4));
    CHECK(quarterOf(at("02/12/2026 00:34:10")) == at("02/12/2026 00:30"));
    CHECK(quarterOf(at("02/12/2026 00:30")) == at("02/12/2026 00:30"));
}

TEST_CASE("intervalos sem registro") {
    auto m = sample();
    CHECK(m.missingSince(m.from()) == 0);
    CHECK(m.missingText(m.from()).empty());
    m.intervals[0][MemoryValue::Energy] = 0; // sem consumo, mas com tensão: registro válido
    m.intervals[2] = interval(m.intervals[2].start, 0, 0);
    m.intervals[3] = interval(m.intervals[3].start, 0, 0);
    m.intervals[5] = interval(m.intervals[5].start, 0, 0);
    CHECK(m.missingSince(m.from()) == 3);
    CHECK(m.missingText(m.from()) == "02/12/2026 das 00:10 às 00:20; 02/12/2026 das 00:25 às 00:30");
    CHECK(m.missingSince(at("02/12/2026 00:20")) == 1);
    CHECK(m.missingText(at("02/12/2026 00:15")) == "02/12/2026 das 00:15 às 00:20; 02/12/2026 das 00:25 às 00:30");
}

TEST_CASE("consumo por hora e extremos do histórico") {
    std::vector<MemoryInterval> v;
    for (int i = 0; i < 18; ++i) v.push_back(interval(at("02/12/2026") + i * MassMemory::kStep, 2, 220 + i)); // até 01:30
    v[3].values.fill(std::numeric_limits<double>::quiet_NaN());
    const auto bars = energyBars(v, at("02/12/2026"), at("03/12/2026"), std::chrono::hours(1));
    REQUIRE(bars.size() == 2);
    CHECK(bars[0].energy == 22);
    CHECK(bars[0].partial);
    CHECK(bars[1].start == at("02/12/2026 01:00"));
    CHECK(bars[1].energy == 12);
    v[3] = interval(v[3].start, 2, 200);
    CHECK_FALSE(energyBars(v, at("02/12/2026"), at("03/12/2026"), std::chrono::hours(1))[0].partial);
    CHECK(energyBars(v, at("02/12/2026 00:30"), at("02/12/2026 00:40"), std::chrono::hours(1))[0].energy == 4);
    const auto e = extremes(v, {MemoryValue::VoltageB, MemoryValue::VoltageA}); // B não foi baixada
    REQUIRE(e);
    CHECK(e->lowest.value == 200);
    CHECK(e->lowest.at == at("02/12/2026 00:15"));
    CHECK(e->highest.value == 237);
    CHECK(e->highest.series == 1);
    CHECK_FALSE(extremes(v, {MemoryValue::CurrentA}));
}
