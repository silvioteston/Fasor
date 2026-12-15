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

const std::string kYaml = "versao: 1\nmedidores: [ { nome: Bloco A/B, host: h, mapa: cck, modelo: X }, { nome: C, host: h, mapa: cck, modelo: X } ]";
const std::string kCsv = "ano;mes;data_leitura;fator;ativa_leitura\n2025;10;31/10/2025;40;100\n2025;11;30/11/2025;40;150\n";

} // namespace

TEST_CASE("cadastro e leituras voltam iguais ao reabrir") {
    Folder dir;
    int id = 0;
    {
        Store store(dir.path);
        id = store.insertMeter(meter("Ática"));
        store.putClosing(id, reading({2025, 10}, "31/10/2025 18:00:01", 7085.65791));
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
    store.putClosing(id, reading({2025, 10}, "31/10/2025", 1));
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
    const Month month{2025, 10};
    store.putClosing(id, reading(month, "31/10/2025", 100));
    store.putClosing(id, reading(month, "31/10/2025", 100)); // nada mudou
    CHECK(store.closingChanges(id, month).empty());
    store.putClosing(id, reading(month, "31/10/2025", 120));
    store.eraseClosing(id, month);
    const auto changes = store.closingChanges(id, month);
    REQUIRE(changes.size() == 2);
    CHECK(changes[0].erased);
    CHECK(changes[0].before.raw[0] == 120);
    CHECK(!changes[1].erased);
    CHECK(changes[1].before.raw[0] == 100);
    CHECK(store.log(id).closings().empty());
}

TEST_CASE("marca de edição manual") {
    Folder dir;
    const Month month{2025, 10};
    int id = 0;
    const auto edit = [&](Store& store) { return store.log(id).find(month)->edit; };
    {
        Store store(dir.path);
        id = store.insertMeter(meter("A"));
        auto c = reading(month, "31/10/2025", 100);
        CHECK(!store.putClosing(id, c).find(month)->edit);
        c.note = "só a observação";
        CHECK(!store.putClosing(id, c).find(month)->edit);
        c.raw[0] = 120;
        c.manual = true;
        const auto log = store.putClosing(id, c);
        REQUIRE(log.find(month)->edit);
        CHECK(log.find(month)->edit->text() == "energia ativa consumida de 100,000 para 120,000");
        c.raw[0] = 130; // compara com a do medidor, e não com a edição anterior
        c.factor = 80;
        CHECK(store.putClosing(id, c).find(month)->edit->text() == "energia ativa consumida de 100,000 para 130,000; fator de 40 para 80");
        CHECK(store.putClosing(id, reading({2025, 11}, "30/11/2025", 150)).find(month)->edit); // outro mês não apaga a marca
        CHECK(!store.log(id).find({2025, 11})->edit);
        CHECK(store.log(id).toCsv().find(": energia ativa consumida de 100,000 para 130,000; fator de 40 para 80\"") != std::string::npos);
    }
    Store store(dir.path);
    CHECK(edit(store));

    auto back = reading(month, "31/10/2025", 100);
    back.manual = true;
    store.putClosing(id, back);
    CHECK(!edit(store)); // voltou ao que o medidor informou
    store.eraseClosing(id, month); // excluir e digitar outra não escapa da marca
    back.raw[0] = 90;
    store.putClosing(id, back);
    CHECK(edit(store));
    store.putClosing(id, reading(month, "01/11/2025 08:00:00", 101));
    CHECK(!edit(store)); // lida de novo do medidor
}

TEST_CASE("alteração recusada não muda o banco") {
    Folder dir;
    Store store(dir.path);
    const int id = store.insertMeter(meter("A"));
    store.putClosing(id, reading({2025, 10}, "31/10/2025", 100));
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
