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

TEST_CASE("configuração gravada volta igual") {
    TempDir dir;
    auto mt = sample();
    mt.name = "MT";
    mt.system = kMediumVoltage;
    mt.referenceV = 13800.5;
    mt.voltageKind = VoltageKind::PhaseNeutral;
    const std::vector<MeterConfig> meters{sample(), mt};
    saveConfig(dir.path / "fasor.yaml", meters);
    CHECK(loadConfig(dir.path / "fasor.yaml") == meters);
    CHECK(!fs::exists(dir.path / "fasor.yaml.tmp"));
    // Arquivo de uma versão anterior: o campo "rateio" não existe mais e o intervalo tem padrão.
    dir.write("versao: 1\nmedidores: [ { nome: A, host: h, mapa: cck, modelo: X, rateio: false } ]");
    REQUIRE(loadConfig(dir.path / "fasor.yaml").size() == 1);
    CHECK(loadConfig(dir.path / "fasor.yaml")[0].intervalS == 10);
    saveConfig(dir.path / "fasor.yaml", {}); // substitui um arquivo existente
    CHECK(loadConfig(dir.path / "fasor.yaml").empty());
}

TEST_CASE("configuração ausente é vazia e inválida é recusada") {
    TempDir dir;
    const auto file = dir.path / "fasor.yaml";
    CHECK(loadConfig(file).empty());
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

TEST_CASE("falha de gravação não altera o cadastro") {
    TempDir dir;
    MeterService service(dir.path);
    fs::create_directory(dir.path / "fasor.yaml.tmp"); // impede criar o arquivo temporário
    std::map<std::string, std::string> errors;
    CHECK(service.save(0, sample(), errors) == 0);
    CHECK(errors.count("geral") == 1);
    CHECK(service.meters().empty());
}

TEST_CASE("mapa ausente ou inválido não impede abrir") {
    TempDir dir;
    auto m = sample();
    m.map = "kron";
    saveConfig(dir.path / "fasor.yaml", {m});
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
    c.manual = true;
    return c;
}

} // namespace

TEST_CASE("histórico de consumo acompanha o nome do medidor") {
    TempDir dir;
    std::map<std::string, std::string> errors;
    MeterService service(dir.path);
    const int a = service.save(0, sample(), errors);
    CHECK(service.putClosing(a, closingAt({2025, 10}, "31/10/2025", 100)).empty());

    auto config = service.find(a)->config;
    config.name = "Bloco A/B";
    CHECK(service.save(a, config, errors) == a);
    CHECK(fs::exists(dir.path / "consumo" / "Bloco A-B.csv"));
    CHECK(service.find(a)->log.closings().size() == 1);

    config.name = "BLOCO A/B"; // só maiúsculas: no Windows é o mesmo arquivo
    CHECK(service.save(a, config, errors) == a);
    CHECK(service.find(a)->log.closings().size() == 1);

    auto other = sample();
    other.name = "bloco a-b"; // nome diferente, mesmo arquivo
    CHECK(service.save(0, other, errors) == 0);
    CHECK(errors.count("nome") == 1);

    // Histórico de um medidor excluído fica guardado e não pode ser sobrescrito por uma mudança de nome.
    CHECK(service.remove(a).empty());
    other.name = "Novo";
    const int b = service.save(0, other, errors);
    CHECK(service.putClosing(b, closingAt({2025, 10}, "31/10/2025", 5)).empty());
    other.name = "BLOCO A-B";
    CHECK(service.save(b, other, errors) == 0);
    CHECK(errors.count("nome") == 1);
    CHECK(service.find(b)->config.name == "Novo");
}

TEST_CASE("resumo mensal e exportação") {
    TempDir dir;
    std::map<std::string, std::string> errors;
    MeterService service(dir.path);
    const auto add = [&](const char* name) {
        auto m = sample();
        m.name = name;
        return service.save(0, m, errors);
    };
    const int a = add("A"), b = add("B");
    add("C");
    for (const auto& [id, first, second] : {std::tuple(a, 100.0, 400.0), std::tuple(b, 50.0, 150.0)}) {
        CHECK(service.putClosing(id, closingAt({2025, 10}, "31/10/2025", first)).empty());
        CHECK(service.putClosing(id, closingAt({2025, 11}, "30/11/2025", second)).empty());
    }
    const auto s = service.summary({2025, 11});
    REQUIRE(s.rows.size() == 3);
    CHECK(s.missing == 1);
    CHECK(s.first == 0);
    CHECK(s.rows[0].closing->consumption[kActiveEnergy] == 300);
    CHECK(s.rows[2].closing == nullptr);

    fs::path file;
    CHECK(service.exportMonth({2025, 11}, file).empty());
    std::ifstream in(file, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(text.find("31/10/2025 00:00:00;100;30/11/2025 00:00:00;400;30;1;cadastro;300;10;manual;\"Normal\"") != std::string::npos);
    CHECK(text.find("Falta registrar") != std::string::npos);

    const auto read = [](const fs::path& path) {
        std::ifstream stream(path, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    };
    const auto count = [](const std::string& all, const std::string& part) {
        int n = 0;
        for (size_t at = all.find(part); at != std::string::npos; at = all.find(part, at + 1)) ++n;
        return n;
    };
    CHECK(service.writeReport(0, {2025, 11}, file).empty());
    CHECK(toUtf8(file.filename()) == "2025-11.html");
    std::string html = read(file);
    CHECK(count(html, "<section") == 3); // resumo, A e B; C não tem leitura
    CHECK(html.find("300,00 kWh") != std::string::npos);
    CHECK(html.find("Falta registrar") != std::string::npos);
    CHECK(html.find("Gerado pelo Fasor " + appVersion()) != std::string::npos);

    auto odd = service.find(a)->config;
    odd.name = "A <b>&\"";
    CHECK(service.save(a, odd, errors) == a);
    CHECK(service.writeReport(a, {2025, 11}, file).empty());
    html = read(file);
    CHECK(count(html, "<section") == 1);
    CHECK(html.find("<h1>A &lt;b&gt;&amp;&quot;</h1>") != std::string::npos);

    CHECK(!service.eraseClosing(a, {2025, 10}).size());
    CHECK(service.summary({2025, 11}).first == 1);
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
