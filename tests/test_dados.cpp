// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "app/Paths.h"
#include "dados/Store.h"

#include <doctest/doctest.h>

#include <cmath>
#include <fstream>
#include <iterator>
#include <random>
#include <stdexcept>

using namespace fasor;
namespace fs = std::filesystem;

namespace {

struct Folder {
    fs::path path = fs::temp_directory_path() / fs::path(u8"fasor dados ç " + fs::path(std::to_string(std::random_device{}())).u8string());
    Folder() { fs::create_directories(path); }
    ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
    void write(const fs::path& name, const std::string& text) const {
        fs::create_directories((path / name).parent_path());
        std::ofstream(path / name, std::ios::binary) << text;
    }
    std::string read(const fs::path& name) const {
        std::ifstream in(path / name, std::ios::binary);
        return {(std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()};
    }
    std::vector<std::string> copies() const {
        std::vector<std::string> names;
        std::error_code ec;
        for (const auto& f : fs::directory_iterator(path / "copias", ec)) names.push_back(toUtf8(f.path().filename()));
        return names;
    }
};

MeterConfig meter(const std::string& name) {
    MeterConfig m;
    m.name = name;
    m.campus = "Depósito";
    m.map = "cck";
    m.model = "CCK7550";
    m.host = "medidor";
    m.rtc = "200/5";
    m.system = kMediumVoltage;
    m.referenceV = 13800.5;
    m.voltageKind = VoltageKind::PhasePhase;
    m.generation = Generation::Solar;
    m.intervalS = 60;
    m.memoryPort = 5013;
    m.voltageAlerts = false;
    m.monitored = false;
    return m;
}

Closing reading(Month month, const std::string& at, double active) {
    Closing c;
    c.month = month;
    c.at = parseDateTime(at).value();
    c.raw = {active, 0, 0.1, kNoValue};
    c.factor = 40;
    c.factorSource = FactorSource::Device;
    c.note = "Lido por João; \"ok\"";
    return c;
}

Closing opening(Month month, const std::string& at, double active) {
    auto c = reading(month, at, active);
    c.kind = ReadingKind::Opening;
    return c;
}

const std::string kYaml = "versao: 1\nmedidores: [ { nome: Bloco A/B, host: h, mapa: cck, modelo: X }, { nome: C, host: h, mapa: cck, modelo: X } ]";
const std::string kCsv = "ano;mes;data_leitura;fator;ativa_leitura\n2025;10;31/10/2025;40;100\n2025;11;30/11/2025;40;150\n";

// Tabelas como a versão 1 as criava
const char* kVersion1 = R"(CREATE TABLE medidores (
    id INTEGER PRIMARY KEY,
    nome TEXT NOT NULL,
    campus TEXT NOT NULL,
    local TEXT NOT NULL,
    mapa TEXT NOT NULL,
    modelo TEXT NOT NULL,
    host TEXT NOT NULL,
    porta INTEGER NOT NULL,
    unit INTEGER NOT NULL,
    rtc TEXT NOT NULL,
    rtp TEXT NOT NULL,
    sistema TEXT NOT NULL,
    tensao_referencia REAL NOT NULL,
    tensao_lida TEXT NOT NULL,
    intervalo_s INTEGER NOT NULL,
    geracao TEXT NOT NULL,
    excluido_em TEXT
) STRICT;

CREATE TABLE leituras (
    medidor INTEGER NOT NULL REFERENCES medidores(id),
    ano INTEGER NOT NULL,
    mes INTEGER NOT NULL,
    lida_em TEXT NOT NULL,
    origem TEXT NOT NULL,
    fator REAL NOT NULL,
    fator_origem TEXT NOT NULL,
    reset INTEGER NOT NULL,
    observacao TEXT NOT NULL,
    ativa_leitura REAL, ativa_final_antes REAL, ativa_inicial_depois REAL,
    fornecida_leitura REAL, fornecida_final_antes REAL, fornecida_inicial_depois REAL,
    indutiva_leitura REAL, indutiva_final_antes REAL, indutiva_inicial_depois REAL,
    capacitiva_leitura REAL, capacitiva_final_antes REAL, capacitiva_inicial_depois REAL,
    PRIMARY KEY (medidor, ano, mes)
) STRICT, WITHOUT ROWID;

CREATE TABLE leituras_anteriores (
    id INTEGER PRIMARY KEY,
    alterada_em TEXT NOT NULL,
    acao TEXT NOT NULL,
    medidor INTEGER NOT NULL REFERENCES medidores(id),
    ano INTEGER NOT NULL,
    mes INTEGER NOT NULL,
    lida_em TEXT NOT NULL,
    origem TEXT NOT NULL,
    fator REAL NOT NULL,
    fator_origem TEXT NOT NULL,
    reset INTEGER NOT NULL,
    observacao TEXT NOT NULL,
    ativa_leitura REAL, ativa_final_antes REAL, ativa_inicial_depois REAL,
    fornecida_leitura REAL, fornecida_final_antes REAL, fornecida_inicial_depois REAL,
    indutiva_leitura REAL, indutiva_final_antes REAL, indutiva_inicial_depois REAL,
    capacitiva_leitura REAL, capacitiva_final_antes REAL, capacitiva_inicial_depois REAL
) STRICT;
CREATE INDEX leituras_anteriores_mes ON leituras_anteriores (medidor, ano, mes);
)";

} // namespace

TEST_CASE("cadastro e leituras voltam iguais ao reabrir") {
    Folder dir;
    int id = 0;
    {
        Store store(dir.path);
        id = store.insertMeter(meter("Ática"));
        store.putClosing(id, opening({2025, 11}, "31/10/2025 18:00:01", 7085.65791));
        auto c = reading({2025, 11}, "30/11/2025", 20);
        c.restarted = true;
        c.lastOld[0] = 7090;
        c.raw[2] = kNoValue;
        store.putClosing(id, c);
        CHECK(store.notices().empty());
    }
    Store store(dir.path);
    const auto all = store.meters();
    REQUIRE(all.size() == 1);
    CHECK(all[0].id == id);
    CHECK(all[0].config == meter("Ática"));
    const auto& closings = all[0].log.closings();
    REQUIRE(closings.size() == 2);
    CHECK(closings[0].raw[0] == 7085.65791);
    CHECK(std::isnan(closings[0].raw[3]));
    CHECK(formatDateTime(closings[0].at) == "31/10/2025 18:00:01");
    CHECK(closings[0].factorSource == FactorSource::Device);
    CHECK(closings[0].note == "Lido por João; \"ok\"");
    CHECK(closings[1].consumption[0] == doctest::Approx((7090 - 7085.65791 + 20) * 40));
}

TEST_CASE("medidor excluído some da lista e volta com o histórico") {
    Folder dir;
    Store store(dir.path);
    const int id = store.insertMeter(meter("Água"));
    store.putClosing(id, opening({2025, 11}, "31/10/2025", 1));
    store.removeMeter(id);
    CHECK(store.meters().empty());
    CHECK(store.insertMeter(meter("Outro")) != id);
    CHECK(store.insertMeter(meter(" ÁGUA")) == id);
    CHECK(store.log(id).closings().size() == 1);
}

TEST_CASE("correções e exclusões guardam a leitura anterior") {
    Folder dir;
    Store store(dir.path);
    const int id = store.insertMeter(meter("A"));
    auto c = opening({2025, 11}, "31/10/2025", 100);
    c.id = store.putClosing(id, c).closings()[0].id;
    store.putClosing(id, c); // nada mudou
    CHECK(store.closingChanges(c.id).empty());
    c.raw[0] = 120;
    store.putClosing(id, c);
    store.eraseClosing(id, c.id);
    const auto changes = store.closingChanges(c.id);
    REQUIRE(changes.size() == 2);
    CHECK(changes[0].erased);
    CHECK(changes[0].before.raw[0] == 120);
    CHECK(!changes[1].erased);
    CHECK(changes[1].before.raw[0] == 100);
    CHECK(store.log(id).closings().empty());
}

TEST_CASE("marca de edição manual") {
    Folder dir;
    int id = 0;
    const auto edit = [&](Store& store) { return store.log(id).closings()[0].edit; };
    auto c = opening({2025, 11}, "31/10/2025", 100);
    {
        Store store(dir.path);
        id = store.insertMeter(meter("A"));
        auto log = store.putClosing(id, c);
        CHECK(!log.closings()[0].edit);
        c.id = log.closings()[0].id;
        c.note = "só a observação";
        CHECK(!store.putClosing(id, c).closings()[0].edit);
        c.raw[0] = 120;
        c.origin = ReadingOrigin::Typed;
        log = store.putClosing(id, c);
        REQUIRE(log.closings()[0].edit);
        CHECK(log.closings()[0].edit->text() == "energia ativa consumida de 100,000 para 120,000");
        c.raw[0] = 130; // compara com a do medidor, e não com a edição anterior
        c.factor = 80;
        CHECK(store.putClosing(id, c).closings()[0].edit->text() == "energia ativa consumida de 100,000 para 130,000; fator de 40 para 80");
        log = store.putClosing(id, reading({2025, 11}, "30/11/2025", 150)); // outra leitura não apaga a marca
        CHECK(log.closings()[0].edit);
        CHECK(!log.closings()[1].edit);
        CHECK(log.toCsv().find(": energia ativa consumida de 100,000 para 130,000; fator de 40 para 80\"") != std::string::npos);
        store.eraseClosing(id, log.closings()[1].id);
    }
    Store store(dir.path);
    CHECK(edit(store));

    c.raw[0] = 100;
    c.factor = 40;
    store.putClosing(id, c);
    CHECK(!edit(store)); // voltou ao que o medidor informou
    store.eraseClosing(id, c.id); // excluir e digitar outra não escapa da marca
    c.id = 0;
    c.raw[0] = 90;
    store.putClosing(id, c);
    CHECK(edit(store));
    auto again = opening({2025, 11}, "01/11/2025 08:00:00", 101);
    again.id = store.log(id).closings()[0].id;
    store.putClosing(id, again);
    CHECK(!edit(store)); // lida de novo do medidor
}

TEST_CASE("pausa e dois ciclos no mês ficam gravados") {
    Folder dir;
    int id = 0;
    {
        Store store(dir.path);
        id = store.insertMeter(meter("A"));
        store.putClosing(store.insertMeter(meter("B")), opening({2025, 10}, "30/09/2025", 5)); // os ids não se misturam
        store.putClosing(id, opening({2025, 10}, "30/09/2025", 100));
        auto c = reading({2025, 10}, "10/10/2025", 110);
        c.kind = ReadingKind::Pause;
        store.putClosing(id, c);
        store.putClosing(id, opening({2025, 10}, "20/10/2025", 115));
        store.putClosing(id, reading({2025, 10}, "31/10/2025", 125));
    }
    Store store(dir.path);
    const auto log = store.log(id);
    REQUIRE(log.closings().size() == 4);
    CHECK(log.closings()[1].kind == ReadingKind::Pause);
    CHECK(log.closings()[2].unbilled[0] == 200);
    CHECK(log.total({2025, 10}).consumption[0] == 800);
    CHECK(store.meters()[1].log.closings().size() == 1);
}

TEST_CASE("banco da versão 1 é convertido, com uma cópia antes") {
    Folder dir;
    {
        Database db(dir.path / "fasor.db");
        db.run(kVersion1);
        db.run("INSERT INTO medidores VALUES (3, 'A', '', '', 'cck', 'X', 'h', 502, 1, '1', '1', '380/220', 13800, 'fase-neutro', 10, 'nao', NULL)");
        const auto insert = [&](const std::string& table, const std::string& values, int month, const std::string& day, int active) {
            db.run("INSERT INTO " + table + " (" + (values.empty() ? "" : "alterada_em, acao, ") +
                   "medidor, ano, mes, lida_em, origem, fator, fator_origem, reset, observacao, ativa_leitura) VALUES (" + values + "3, 2025, " +
                   std::to_string(month) + ", '" + day + " 18:00:00', 'modbus', 2, 'medidor', 0, 'obs', " + std::to_string(active) + ")");
        };
        insert("leituras", "", 12, "2025-12-31", 130);
        insert("leituras", "", 11, "2025-11-30", 110);
        insert("leituras", "", 10, "2025-10-31", 100);
        insert("leituras_anteriores", "'2025-12-01 08:00:00', 'corrigida', ", 11, "2025-11-30", 105);
        insert("leituras_anteriores", "'2025-12-01 08:00:00', 'excluida', ", 9, "2025-09-30", 90);
        db.run("PRAGMA user_version = 1");
    }
    Store store(dir.path);
    const auto log = store.log(3);
    REQUIRE(log.closings().size() == 3);
    CHECK(log.closings()[0].kind == ReadingKind::Opening);
    CHECK(log.closings()[0].month == Month{2025, 11});
    CHECK(log.closings()[1].consumption[0] == 20);
    CHECK(log.closings()[1].months == 1);
    CHECK(log.closings()[1].edit->text() == "energia ativa consumida de 105,000 para 110,000");
    CHECK(!log.closings()[0].edit);
    CHECK(log.closings()[2].consumption[0] == 40);
    CHECK(fs::exists(dir.path / "copias" / "antes-da-versao-5.db"));
    CHECK(store.notices().empty());
    CHECK(store.meters()[0].config.memoryPort == 5003);
    CHECK(store.meters()[0].config.monitored);
    CHECK(Store(dir.path).log(3).closings().size() == 3); // só converte uma vez
}

TEST_CASE("memória de massa: origem da leitura e intervalos guardados") {
    Folder dir;
    Store store(dir.path);
    const int id = store.insertMeter(meter("A"));
    store.putClosing(id, opening({2025, 11}, "31/10/2025", 100));
    auto c = reading({2025, 11}, "01/12/2025", 150);
    c.origin = ReadingOrigin::Memory;
    c.raw = {150, 0, kNoValue, kNoValue}; // a memória não tem as reativas
    auto log = store.putClosing(id, c);
    CHECK(log.closings()[1].origin == ReadingOrigin::Memory);
    CHECK(log.closings()[1].consumption[0] == 2000);
    CHECK(std::isnan(log.closings()[1].consumption[2]));
    c = log.closings()[1]; // corrigir à mão marca a leitura como editada
    c.origin = ReadingOrigin::Typed;
    c.raw[0] = 160;
    CHECK(store.putClosing(id, c).closings()[1].edit->text() == "energia ativa consumida de 150,000 para 160,000");

    // Corrigir a abertura pela memória de massa, para uma data anterior, é ler de novo: não conta como edição.
    auto moved = store.log(id).closings()[0];
    moved.at = parseDateTime("20/10/2025").value();
    moved.origin = ReadingOrigin::Memory;
    moved.raw[0] = 90;
    moved.month = {2025, 11};
    log = store.putClosing(id, moved);
    CHECK(!log.closings()[0].edit);
    CHECK(log.closings()[1].consumption[0] == 2800);

    const auto start = parseDateTime("01/12/2025").value();
    const auto interval = [](LocalTime at, double energy, double voltage) {
        MemoryInterval i;
        i.start = at;
        i[MemoryValue::Energy] = energy;
        i[MemoryValue::VoltageA] = voltage;
        return i;
    };
    CHECK(!store.memoryRange(id).first);
    store.putMemory(id, {interval(start, 10, 220), interval(start + MassMemory::kStep, 12.5, 220)}, 80, 1);
    auto complete = interval(start + MassMemory::kStep, 13, 221);
    complete.values.fill(5);
    CHECK(!store.memoryRange(id).lastComplete);
    store.putMemory(id, {complete}, 80, 1);
    store.putMemory(id, {interval(start + MassMemory::kStep, 14, 222)}, kNoValue, 1); // de novo, só para uma leitura
    const auto stored = store.memory(id, start, start + std::chrono::days(1));
    REQUIRE(stored.size() == 2);
    CHECK(stored[0].rtc == 80);
    CHECK(std::isnan(stored[0].interval[MemoryValue::CurrentB]));
    CHECK(stored[1].interval[MemoryValue::Energy] == 14);
    CHECK(stored[1].interval[MemoryValue::CurrentB] == 5); // o que já havia continua
    CHECK(stored[1].rtc == 80);
    CHECK(store.memory(id, start, start + MassMemory::kStep).size() == 1);
    CHECK(store.memoryRange(id).first == start);
    CHECK(store.memoryRange(id).lastComplete == start + MassMemory::kStep);
}

TEST_CASE("alteração recusada não muda o banco") {
    Folder dir;
    Store store(dir.path);
    const int id = store.insertMeter(meter("A"));
    store.putClosing(id, opening({2025, 11}, "31/10/2025", 100));
    CHECK_THROWS_AS(store.putClosing(id, reading({2025, 11}, "30/11/2025", 50)), std::runtime_error);
    CHECK(store.log(id).closings().size() == 1);
    store.putClosing(id, reading({2025, 11}, "30/11/2025", 150)); // a transação anterior foi desfeita
    CHECK(store.log(id).closings().size() == 2);
}

TEST_CASE("importa o fasor.yaml e os CSVs uma vez só, sem alterá-los") {
    Folder dir;
    dir.write("fasor.yaml", kYaml);
    dir.write("consumo/Bloco A-B.csv", kCsv);
    {
        Store store(dir.path);
        REQUIRE(store.meters().size() == 2);
        CHECK(store.meters()[0].log.closings().at(1).consumption[0] == 2000);
        REQUIRE(store.notices().size() == 1);
        CHECK(store.notices()[0].find("2 medidores e 2 leituras") != std::string::npos);
        store.removeMeter(store.meters()[1].id);
    }
    Store again(dir.path);
    CHECK(again.meters().size() == 1);
    CHECK(again.notices().empty());
    CHECK(dir.read("fasor.yaml") == kYaml);
    CHECK(dir.read("consumo/Bloco A-B.csv") == kCsv);
}

TEST_CASE("importação com erro não deixa nada pela metade") {
    Folder dir;
    dir.write("fasor.yaml", kYaml);
    dir.write("consumo/Bloco A-B.csv", kCsv);
    dir.write("consumo/C.csv", "ano;mes;data_leitura;fator;ativa_leitura\n2025;10;31/10/2025;40;7.085\n");
    CHECK_THROWS_WITH_AS(Store(dir.path), doctest::Contains("C.csv, linha 2"), std::runtime_error);
    dir.write("consumo/C.csv", kCsv); // corrigido: a próxima abertura importa tudo
    CHECK(Store(dir.path).meters().size() == 2);
}

TEST_CASE("cópia de segurança diária guarda as dez últimas") {
    Folder dir;
    { Store(dir.path).insertMeter(meter("A")); }
    CHECK(dir.copies().empty()); // o banco acabou de ser criado
    for (int day = 10; day < 22; ++day) dir.write(fs::path("copias") / ("fasor-2025-01-" + std::to_string(day) + ".db"), "x");
    dir.write("copias/meu.db", "x");
    { Store store(dir.path); CHECK(store.notices().empty()); }
    CHECK(dir.copies().size() == 11); // dez do Fasor e a do usuário
    CHECK(!fs::exists(dir.path / "copias" / "fasor-2025-01-12.db"));
    CHECK(fs::exists(dir.path / "copias" / "fasor-2025-01-13.db"));

    // A cópia de hoje serve para restaurar.
    std::string today;
    for (const auto& name : dir.copies()) if (name.rfind("fasor-2025", 0) != 0 && name != "meu.db") today = name;
    fs::create_directories(dir.path / "nova");
    fs::copy_file(dir.path / "copias" / today, dir.path / "nova" / "fasor.db");
    CHECK(Store(dir.path / "nova").meters().size() == 1);
}

TEST_CASE("banco danificado ou de versão mais nova é recusado e preservado") {
    Folder dir;
    const std::string junk(5000, 'x');
    dir.write("fasor.db", junk);
    CHECK_THROWS_WITH_AS(Store(dir.path), doctest::Contains("danificado"), std::runtime_error);
    CHECK(dir.read("fasor.db") == junk);

    fs::remove(dir.path / "fasor.db");
    { Store(dir.path).insertMeter(meter("A")); }
    Database(dir.path / "fasor.db").run("PRAGMA user_version = 99");
    CHECK_THROWS_WITH_AS(Store(dir.path), doctest::Contains("mais nova"), std::runtime_error);
}

TEST_CASE("ocorrências de tensão e preferências no banco") {
    Folder dir;
    VoltageEvent e;
    e.phase = 1;
    e.extreme = 199.5;
    e.start = e.last = parseDateTime("15/12/2026 08:00:05").value();
    {
        Store store(dir.path);
        const int id = store.insertMeter(meter("QGBT"));
        store.putVoltageEvents(id, {e});
        e.worst = VoltageBand::Critical; // a mesma, atualizada
        e.extreme = 180;
        e.last += std::chrono::minutes(3);
        auto later = e;
        later.start = later.last = e.last + std::chrono::hours(1);
        later.high = true;
        later.open = false;
        store.putVoltageEvents(id, {e, later});
        const auto events = store.voltageEvents(-1);
        REQUIRE(events.size() == 2);
        CHECK(events[0].event.high); // a mais nova primeiro
        CHECK(events[1].name == "QGBT");
        CHECK(events[1].event.phase == 1);
        CHECK(events[1].event.worst == VoltageBand::Critical);
        CHECK(events[1].event.extreme == 180);
        CHECK(events[1].event.last == e.last);
        CHECK(events[1].event.open);
        CHECK(store.voltageEvents(1).size() == 1);

        CHECK(store.preference("som").empty());
        store.setPreference("som", "0");
        store.setPreference("som", "1");
        store.removeMeter(id); // o histórico fica
    }
    Store store(dir.path);
    CHECK(store.preference("som") == "1");
    REQUIRE(store.voltageEvents(-1).size() == 2);
    CHECK_FALSE(store.voltageEvents(-1)[1].event.open); // o programa fechou no meio
}
