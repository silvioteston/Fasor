// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "app/Config.h"
#include "app/Format.h"
#include "app/MeterService.h"
#include "app/Paths.h"
#include "app/Version.h"

#include <doctest/doctest.h>

#include <atomic>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <random>
#include <stdexcept>
#include <tuple>

using namespace fasor;
namespace fs = std::filesystem;

namespace {

// Pasta temporária com acento, para cobrir caminhos não ASCII no Windows.
struct TempDir {
    fs::path path;
    TempDir() {
        static std::atomic<int> counter = 0;
        path = fs::temp_directory_path() /
               (u8"fasor medição " + fs::path(std::to_string(std::random_device{}()) + "-" + std::to_string(counter++)).u8string());
        fs::create_directories(path / "mapas");
        fs::copy_file(fs::path(FASOR_MAPAS) / "cck.yaml", path / "mapas" / "cck.yaml");
    }
    ~TempDir() { std::error_code ec; fs::remove_all(path, ec); }
    void write(const std::string& text) const { std::ofstream(path / "fasor.yaml", std::ios::binary) << text; }
};

MeterConfig sample() {
    MeterConfig m;
    m.name = "Subestação \"Bloco A\": #1";
    m.campus = "Depósito";
    m.location = "~";
    m.map = "cck";
    m.model = "CCK7550";
    m.host = "127.0.0.1";
    m.port = 1; // nada escuta aqui
    m.unit = 7;
    m.rtc = "200/5";
    m.rtp = "1,5";
    m.system = "220/127";
    m.voltageKind = VoltageKind::PhasePhase;
    m.intervalS = 15;
    return m;
}

} // namespace

TEST_CASE("relação de transformação") {
    CHECK(parseRatio("40") == 40.0);
    CHECK(parseRatio(" 200/5 ") == 40.0);
    CHECK(parseRatio("13800 / 115") == 120.0);
    CHECK(parseRatio("1,5") == 1.5);
    CHECK(parseRatio("1.5") == 1.5);
    for (const char* bad : {"", "abc", "0", "-5", "200/0", "200/", "/5", "200/5/2", "1e3", "nan", "inf", "40A"})
        CHECK_MESSAGE(!parseRatio(bad), bad);
}

TEST_CASE("validação do cadastro") {
    CHECK(validate(sample()).empty());
    auto m = sample();
    m.name = "  ";
    m.host = "10.0.0.1:502";
    m.port = 0;
    m.unit = 256;
    m.intervalS = 0;
    m.rtc = "x";
    m.system = "999/1";
    m.model = "";
    const auto errors = validate(m);
    for (const char* field : {"nome", "host", "porta", "unit", "intervalo_s", "rtc", "sistema", "modelo"})
        CHECK_MESSAGE(errors.count(field) == 1, field);

    for (const auto& [seconds, valid] : {std::pair(1, true), std::pair(3600, true), std::pair(3601, false)}) {
        m = sample();
        m.intervalS = seconds;
        CHECK(validate(m).empty() == valid);
    }

    m = sample();
    m.system = kMediumVoltage;
    m.referenceV = 13800;
    CHECK(validate(m).empty());
    m.referenceV = 220;
    CHECK(validate(m).count("tensao_referencia") == 1);
}

TEST_CASE("fasor.yaml das versões anteriores") {
    TempDir dir;
    const auto file = dir.path / "fasor.yaml";
    dir.write("versao: 1\nmedidores: [ { nome: A, host: h, mapa: cck, modelo: X, rateio: false, tensao_lida: fase-fase } ]");
    REQUIRE(loadConfig(file).size() == 1);
    CHECK(loadConfig(file)[0].intervalS == 10);
    CHECK(loadConfig(file)[0].voltageKind == VoltageKind::PhasePhase);
    for (const char* bad : {"", "medidores: [", "versao: 99", "versao: 1\nmedidores: 5",
                            "versao: 1\nmedidores: [ { nome: A } ]",
                            "versao: 1\nmedidores: [ { nome: A, host: h, mapa: cck, modelo: X, porta: abc } ]",
                            "versao: 1\nmedidores: [ { nome: A, host: h, mapa: cck, modelo: X }, { nome: a, host: h, mapa: cck, modelo: X } ]"}) {
        dir.write(bad);
        CHECK_THROWS_AS_MESSAGE(loadConfig(file), std::runtime_error, bad);
    }
}

TEST_CASE("formatação em português") {
    CHECK(formatNumber(12345.678, 2) == "12.345,68");
    CHECK(formatNumber(1234567, 0) == "1.234.567");
    CHECK(formatNumber(999.95, 1) == "1.000,0"); // 999,95 é 999,9500...1 em binário
    CHECK(formatNumber(-1234.5, 1) == "-1.234,5");
    CHECK(formatNumber(-0.001, 2) == "0,00");
    CHECK(formatNumber(0, 0) == "0");
    CHECK(formatNumber(std::numeric_limits<double>::quiet_NaN(), 2) == "--");
    CHECK(formatAge(std::chrono::seconds(0)) == "agora");
    CHECK(formatAge(std::chrono::seconds(59)) == "há 59 s");
    CHECK(formatAge(std::chrono::seconds(125)) == "há 2 min");
    CHECK(formatAge(std::chrono::hours(49)) == "há 2 d");
}

TEST_CASE("serviço cadastra, altera, exclui e recarrega") {
    TempDir dir;
    std::map<std::string, std::string> errors;
    {
        MeterService service(dir.path);
        CHECK(service.mapErrors().empty());
        const int first = service.save(0, sample(), errors);
        CHECK(first > 0);
        CHECK(errors.empty());

        auto other = sample();
        other.name = " subestação \"bloco a\": #1 ";
        CHECK(service.save(0, other, errors) == 0);
        CHECK(errors.count("nome") == 1);

        other.name = "  Antes  ";
        const int second = service.save(0, other, errors);
        CHECK(service.find(second)->config.name == "Antes");
        CHECK(service.meters().front().id == second); // ordem alfabética

        auto renamed = service.find(second)->config;
        renamed.name = "Zona norte";
        CHECK(service.save(second, renamed, errors) == second);
        CHECK(service.meters().back().id == second);
        CHECK(service.remove(first).empty());
        CHECK(service.find(first) == nullptr);
    }
    MeterService reloaded(dir.path);
    REQUIRE(reloaded.meters().size() == 1);
    CHECK(reloaded.meters()[0].config.name == "Zona norte");
}

TEST_CASE("monitoramento desativado, por medidor e geral") {
    TempDir dir;
    std::map<std::string, std::string> errors;
    int first = 0, second = 0;
    {
        MeterService service(dir.path);
        auto config = sample();
        config.name = "A";
        first = service.save(0, config, errors);
        config.name = "B";
        second = service.save(0, config, errors);
        REQUIRE(service.find(second)->worker);

        CHECK(service.setMonitored(first, false).empty());
        CHECK(!service.find(first)->worker);
        CHECK(service.find(first)->snapshot().state == MeterState::Disabled);
        CHECK(service.find(second)->snapshot().state != MeterState::Disabled);

        // Editar o cadastro não volta a ativar.
        auto edited = service.find(first)->config;
        edited.location = "Sala 2";
        CHECK(service.save(first, edited, errors) == first);
        CHECK(!service.find(first)->worker);

        // Continua pendente, mas separado de quem não respondeu.
        const auto batch = service.registerAll({2025, 11});
        CHECK(batch.disabled == std::vector<std::string>{"A"});
        CHECK(batch.offline == std::vector<std::string>{"B"});

        // O datalog não aceita um desativado, e quem está nele não pode ser desativado.
        int session = 0;
        const auto start = [&](int id) { return service.startDatalog("x", {id}, std::chrono::seconds(60), std::chrono::seconds(1), std::chrono::seconds(0), session); };
        CHECK(start(first).find("desativado") != std::string::npos);
        REQUIRE(start(second).empty());
        CHECK(service.setMonitored(second, false).find("datalog") != std::string::npos);
        CHECK(service.setAllMonitored(true).empty());
        CHECK(service.find(first)->worker);
        CHECK(service.setAllMonitored(false).find("datalog: B") != std::string::npos);
        CHECK(!service.find(first)->worker);
        CHECK(service.find(second)->worker);
        service.datalog()->stop(session);
        CHECK(service.setAllMonitored(false).empty());
        CHECK(!service.find(second)->worker);
    }
    MeterService reloaded(dir.path);
    CHECK(reloaded.find(first)->snapshot().state == MeterState::Disabled);
    CHECK(reloaded.setMonitored(second, true).empty());
    CHECK(reloaded.find(second)->worker);
    CHECK(!reloaded.find(first)->worker);
}

TEST_CASE("exportação do histórico com a demanda de 15 minutos") {
    TempDir dir;
    const auto start = parseDateTime("02/12/2026").value();
    int id = 0;
    {
        Store store(dir.path);
        auto config = sample();
        config.monitored = false;
        id = store.insertMeter(config);
        std::vector<MemoryInterval> intervals;
        for (int i = 0; i < 5; ++i) { // a segunda janela está incompleta
            MemoryInterval m;
            m.start = start + i * MassMemory::kStep;
            m.values.fill(1);
            m[MemoryValue::Energy] = 100 * (i + 1); // Wh, no secundário
            intervals.push_back(m);
        }
        store.putMemory(id, intervals, 10, 1);
    }
    MeterService service(dir.path);
    fs::path file;
    REQUIRE(service.exportMemory(id, start, start + std::chrono::days(1), file).empty());
    std::ifstream in(file, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(text.find("data_hora;energia_kwh;demanda_15min_kw;") != std::string::npos);
    const auto has = [&](const std::string& time, double energy, const std::string& demand) {
        return text.find("02/12/2026 " + time + ";" + plainNumber(energy, 4) + ";" + demand + ";") != std::string::npos;
    };
    CHECK(has("00:00:00", 1, plainNumber(24, 3))); // 1 + 2 + 3 kWh em um quarto de hora
    CHECK(has("00:10:00", 3, plainNumber(24, 3)));
    CHECK(has("00:15:00", 4, ""));
    CHECK(has("00:20:00", 5, ""));
}

TEST_CASE("falha de gravação não altera o cadastro") {
    TempDir dir;
    MeterService service(dir.path);
    Database other(dir.path / "fasor.db");
    const Transaction busy(other); // outro programa gravando
    std::map<std::string, std::string> errors;
    CHECK(service.save(0, sample(), errors) == 0);
    CHECK(errors["geral"].find("em uso") != std::string::npos);
    CHECK(service.meters().empty());
}

TEST_CASE("mapa ausente ou inválido não impede abrir") {
    TempDir dir;
    auto m = sample();
    m.map = "kron";
    Store(dir.path).insertMeter(m);
    std::ofstream(dir.path / "mapas" / "ruim.yaml") << "medidor: [";
    MeterService service(dir.path);
    CHECK(service.maps().size() == 1);
    CHECK(service.mapErrors().size() == 1);
    REQUIRE(service.meters().size() == 1);
    CHECK(service.meters()[0].snapshot().state == MeterState::Offline);
}

namespace {

Closing closingAt(Month month, const char* at, double active) {
    Closing c;
    c.month = month;
    c.at = parseDateTime(at).value();
    c.raw[kActiveEnergy] = active;
    c.origin = ReadingOrigin::Typed;
    return c;
}

Closing openingAt(Month month, const char* at, double active) {
    auto c = closingAt(month, at, active);
    c.kind = ReadingKind::Opening;
    return c;
}

} // namespace

TEST_CASE("histórico de consumo acompanha o medidor") {
    TempDir dir;
    std::map<std::string, std::string> errors;
    MeterService service(dir.path);
    const int a = service.save(0, sample(), errors);
    CHECK(service.putClosing(a, openingAt({2025, 11}, "31/10/2025", 100)).empty());

    auto config = service.find(a)->config;
    config.name = "Bloco A/B";
    CHECK(service.save(a, config, errors) == a);
    CHECK(service.find(a)->log.closings().size() == 1);

    auto other = sample();
    other.name = "bloco a-b"; // nome diferente, mas o mesmo nome de arquivo ao exportar
    CHECK(service.save(0, other, errors) == 0);
    CHECK(errors.count("nome") == 1);

    CHECK(service.remove(a).empty());
    other.name = "Novo";
    const int b = service.save(0, other, errors);
    CHECK(b != a);
    CHECK(service.find(b)->log.closings().empty());
    other.name = "BLOCO A/B"; // cadastrar de novo o excluído traz o histórico
    CHECK(service.save(0, other, errors) == a);
    CHECK(service.find(a)->log.closings().size() == 1);
}

TEST_CASE("suspeita de TC invertido pela energia fornecida") {
    TempDir dir;
    std::map<std::string, std::string> errors;
    MeterService service(dir.path);
    const int id = service.save(0, sample(), errors);
    const auto with = [](Month month, const char* at, double in, double out) {
        auto c = closingAt(month, at, in);
        c.raw[1] = out;
        return c;
    };
    const auto first = [&](const char* at, double in, double out) {
        auto c = with({2025, 11}, at, in, out);
        c.kind = ReadingKind::Opening;
        return c;
    };
    // Como no medidor real: 1,2 kWh consumidos e 1074 fornecidos
    CHECK(!service.find(id)->suppliedWarning(first("31/10/2025", 1.2, 1074)).empty());
    CHECK(service.find(id)->suppliedWarning(first("31/10/2025", 1000, 5)).empty());
    CHECK(service.putClosing(id, first("31/10/2025", 1000, 500)).empty());
    CHECK(service.check(*service.find(id), with({2025, 11}, "30/11/2025", 1100, 500)).warnings.empty()); // só o do mês conta
    CHECK(service.check(*service.find(id), with({2025, 11}, "30/11/2025", 1100, 550)).warnings.size() == 1);

    auto config = service.find(id)->config;
    config.generation = Generation::Solar;
    CHECK(service.save(id, config, errors) == id);
    CHECK(service.check(*service.find(id), with({2025, 11}, "30/11/2025", 1100, 550)).warnings.empty());
}

TEST_CASE("potência negativa persistente") {
    const auto map = RegisterMap::load(fs::path(FASOR_MAPAS) / "cck.yaml");
    const auto reading = [&](const char* at, double pa, double pb, double ib = 10) {
        Reading r;
        // O fuso não importa: toLocal tem de devolver a hora pedida.
        const auto wanted = parseDateTime(at).value();
        r.time = std::chrono::system_clock::time_point(std::chrono::duration_cast<std::chrono::system_clock::duration>(wanted.time_since_epoch()));
        r.time += std::chrono::duration_cast<std::chrono::system_clock::duration>(wanted - toLocal(r.time));
        r.rtc.value = 40;
        r.values.assign(map.parameters.size(), 0);
        const auto set = [&](const char* id, double v) { r.values[static_cast<size_t>(map.indexOf(id))] = v; };
        for (const char* id : {"s_a", "s_b", "s_c"}) set(id, 1000);
        for (const char* id : {"i_a", "i_c"}) set(id, 10);
        set("i_b", ib);
        set("p_a", pa);
        set("p_b", pb);
        set("p_c", -900);
        return r;
    };
    const auto add = [&](PolarityWatch& w, const Reading& r) {
        w.add(map, r, std::chrono::steady_clock::time_point(std::chrono::duration_cast<std::chrono::steady_clock::duration>(r.time.time_since_epoch())));
    };
    PolarityWatch watch(Generation::None);
    add(watch, reading("15/12/2025 12:00:00", 900, -900));
    add(watch, reading("15/12/2025 12:01:00", 900, -900));
    CHECK(watch.phases().empty()); // ainda pode ser passageiro
    add(watch, reading("15/12/2025 12:02:00", 900, -900));
    CHECK(watch.phases() == "B e C");
    add(watch, reading("15/12/2025 12:03:00", 900, 100)); // FP baixo demais para concluir
    add(watch, reading("15/12/2025 12:03:30", 900, 900, 0.1)); // corrente desprezível
    CHECK(watch.phases() == "B e C");
    add(watch, reading("15/12/2025 12:04:00", 900, 900));
    CHECK(watch.phases() == "C");

    PolarityWatch solar(Generation::Solar), other(Generation::Other);
    for (const char* at : {"15/12/2025 12:00:00", "15/12/2025 12:30:00", "15/12/2025 13:00:00", "15/12/2025 19:59:59"}) add(solar, reading(at, 900, -900));
    CHECK(solar.phases().empty());
    for (const char* at : {"15/12/2025 23:58:00", "16/12/2025 00:00:00", "16/12/2025 04:00:00"}) {
        add(solar, reading(at, -900, -900));
        add(other, reading(at, -900, -900));
    }
    CHECK(solar.phases() == "A, B e C");
    CHECK(other.phases().empty());

    PolarityWatch adjusted(Generation::None); // o relógio do computador foi atrasado em uma hora
    const std::chrono::steady_clock::time_point start;
    adjusted.add(map, reading("15/12/2025 12:00:00", 900, -900), start);
    adjusted.add(map, reading("15/12/2025 11:01:00", 900, -900), start + std::chrono::minutes(1));
    adjusted.add(map, reading("15/12/2025 11:02:00", 900, -900), start + std::chrono::minutes(2));
    CHECK(adjusted.phases() == "B e C");
}

TEST_CASE("relatório e exportação de um medidor") {
    TempDir dir;
    std::map<std::string, std::string> errors;
    MeterService service(dir.path);
    const auto add = [&](const char* name) {
        auto m = sample();
        m.name = name;
        return service.save(0, m, errors);
    };
    const int a = add("A"), b = add("B");
    CHECK(service.putClosing(a, openingAt({2025, 11}, "31/10/2025", 100)).empty());
    CHECK(service.putClosing(a, closingAt({2025, 11}, "30/11/2025", 400)).empty());
    const auto last = [&](int id) { return service.find(id)->log.closings().back(); };
    CHECK(last(a).consumption[kActiveEnergy] == 300);

    fs::path file;
    const auto read = [](const fs::path& path) {
        std::ifstream stream(path, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    };
    const auto count = [](const std::string& all, const std::string& part) {
        int n = 0;
        for (size_t at = all.find(part); at != std::string::npos; at = all.find(part, at + 1)) ++n;
        return n;
    };
    CHECK(service.exportLog(a, file).empty());
    CHECK(file == dir.path / "exportados" / "A.csv");
    CHECK(count(read(file), "\r\n") == 3); // cabeçalho e duas leituras
    CHECK(service.writeReport(a, last(a).id, file).empty());
    CHECK(file == dir.path / "relatorios" / "2025-11 A.html");
    std::string html = read(file);
    CHECK(count(html, "<section") == 1);
    CHECK(html.find("300,00 kWh") != std::string::npos);
    CHECK(html.find("Gerado pelo Fasor " + appVersion()) != std::string::npos);
    CHECK(html.find("edição manual") == std::string::npos);

    // A edição da abertura altera o consumo de novembro, e a observação dela também aparece.
    auto edited = service.find(a)->log.closings()[0];
    edited.raw[kActiveEnergy] = 110;
    edited.note = "Conforme a foto do visor";
    CHECK(service.putClosing(a, edited).empty());
    CHECK(service.writeReport(a, last(a).id, file).empty());
    html = read(file);
    CHECK(html.find("290,00 kWh*") != std::string::npos);
    CHECK(html.find("Abertura*") != std::string::npos);
    CHECK(html.find("Atual*") == std::string::npos);
    CHECK(html.find("energia ativa consumida de 100,000 para 110,000. Observação: Conforme a foto do visor") != std::string::npos);

    // Leituras da memória de massa: a origem aparece, e a observação da abertura também.
    const int m = add("M");
    auto fromMemory = openingAt({2025, 11}, "01/11/2025", 100);
    fromMemory.origin = ReadingOrigin::Memory;
    fromMemory.note = "45 minutos sem registro";
    CHECK(service.putClosing(m, fromMemory).empty());
    fromMemory = closingAt({2025, 11}, "01/12/2025", 400);
    fromMemory.origin = ReadingOrigin::Memory;
    CHECK(service.putClosing(m, fromMemory).empty());
    CHECK(service.writeReport(m, last(m).id, file).empty());
    html = read(file);
    CHECK(html.find("<dd class=\"wide\">Memória de massa do medidor") != std::string::npos);
    CHECK(html.find("<dt>Abertura</dt><dd class=\"wide\">Da memória de massa do medidor. 45 minutos sem registro</dd>") != std::string::npos);
    CHECK(html.find("edição manual") == std::string::npos);

    // A energia reativa fica fora do relatório, e editar só ela não marca o consumo.
    auto reactive = closingAt({2025, 12}, "31/12/2025", 500);
    reactive.raw[1] = 3;
    reactive.raw[2] = 10;
    auto start = openingAt({2025, 12}, "30/11/2025", 400);
    start.raw[1] = 1;
    CHECK(service.putClosing(b, start).empty());
    CHECK(service.putClosing(b, reactive).empty());
    reactive.id = last(b).id;
    reactive.raw[2] = 20;
    CHECK(service.putClosing(b, reactive).empty());
    CHECK(last(b).edit->text() == "energia reativa indutiva de 10,000 para 20,000");
    CHECK(service.writeReport(b, last(b).id, file).empty());
    html = read(file);
    CHECK(html.find("eativa") == std::string::npos);
    CHECK(html.find("ativa fornecida") == std::string::npos);
    CHECK(html.find("*</") == std::string::npos);
    CHECK(html.find("edição manual") == std::string::npos);
    auto solar = service.find(b)->config;
    solar.generation = Generation::Solar;
    CHECK(service.save(b, solar, errors) == b);
    CHECK(service.writeReport(b, last(b).id, file).empty());
    CHECK(read(file).find("Energia ativa fornecida") != std::string::npos);

    // Outro ciclo no mesmo mês tem o próprio relatório.
    auto second = closingAt({2025, 12}, "01/01/2026", 503);
    second.raw[1] = 3;
    CHECK(service.putClosing(b, second).empty());
    CHECK(service.writeReport(b, last(b).id, file).empty());
    CHECK(toUtf8(file.filename()) == "2025-12 B ciclo 2.html");
    CHECK(read(file).find("dezembro de 2025, ciclo 2 de 2") != std::string::npos);
    while (!service.find(b)->log.closings().empty()) REQUIRE(service.eraseClosing(b, last(b).id).empty());

    // Sem conexão, nada é registrado, e quem já tem leitura fica de fora.
    const auto batch = service.registerAll({2025, 11});
    CHECK(batch.registered == 0);
    CHECK(batch.offline == std::vector<std::string>{"B"});
    CHECK(service.find(b)->log.closings().empty());

    auto odd = service.find(a)->config;
    odd.name = "A <b>&\"";
    CHECK(service.save(a, odd, errors) == a);
    CHECK(service.writeReport(a, last(a).id, file).empty());
    html = read(file);
    CHECK(count(html, "<section") == 1);
    CHECK(html.find("<h1>A &lt;b&gt;&amp;&quot;</h1>") != std::string::npos);

    CHECK(service.eraseClosing(a, edited.id).empty());
    CHECK(last(a).kind == ReadingKind::Opening); // virou a primeira
}

TEST_CASE("fator de energia segue a escala do mapa") {
    const auto with = [](const char* file) {
        Meter m;
        m.map = std::make_shared<const RegisterMap>(RegisterMap::load(fs::path(FASOR_MAPAS) / file));
        return m;
    };
    CHECK(with("cck.yaml").energyFactor(80, 2) == 160);
    CHECK(with("kron_konect.yaml").energyFactor(80, 2) == 1);
    CHECK(with("embrasul.yaml").energyFactor(80, 2) == 1); // o Wh para kWh não entra no fator

    Reading reading;
    CHECK(with("cck.yaml").factorSource(reading) == FactorSource::Registry);
    CHECK(with("kron_konect.yaml").factorSource(reading) == FactorSource::Included);
}
