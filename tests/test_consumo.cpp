// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "consumo/ConsumptionLog.h"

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
    fs::path path = fs::temp_directory_path() / fs::path(u8"fasor consumo é " + fs::path(std::to_string(std::random_device{}())).u8string());
    Folder() { fs::create_directories(path); }
    ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
    fs::path csv() const { return path / u8"Subestação.csv"; }
    void write(const std::string& text) const { std::ofstream(csv(), std::ios::binary) << text; }
};

Closing reading(Month month, const std::string& at, double active, double factor = 1) {
    Closing c;
    c.month = month;
    c.at = parseDateTime(at).value();
    c.raw = {active, 0, active / 10, kNoValue};
    c.factor = factor;
    return c;
}

Closing opening(Month month, const std::string& at, double active, double factor = 1) {
    auto c = reading(month, at, active, factor);
    c.kind = ReadingKind::Opening;
    return c;
}

Closing pause(Month month, const std::string& at, double active, double factor = 1) {
    auto c = reading(month, at, active, factor);
    c.kind = ReadingKind::Pause;
    return c;
}

const Closing& in(const ConsumptionLog& log, Month month) { return *log.total(month).closings.back(); }

bool mentions(const std::vector<std::string>& list, const std::string& text) {
    for (const auto& s : list) if (s.find(text) != std::string::npos) return true;
    return false;
}

} // namespace

TEST_CASE("datas e meses") {
    CHECK(formatDateTime(*parseDateTime("01/12/2025 08:30")) == "01/12/2025 08:30:00");
    CHECK(formatDateTime(*parseDateTime("29/02/2024")) == "29/02/2024 00:00:00");
    for (const char* bad : {"", "29/02/2025", "31/04/2025", "01/13/2025", "2025-12-01", "01/12/2025 25:00", "01/12/2025 x", "01/12/25"})
        CHECK_MESSAGE(!parseDateTime(bad), bad);
    CHECK(closingMonth(*parseDateTime("01/01/2026")) == Month{2025, 12});
    CHECK(closingMonth(*parseDateTime("15/03/2026")) == Month{2026, 2});
    CHECK(closingMonth(*parseDateTime("16/03/2026")) == Month{2026, 3});
    CHECK(closingMonth(*parseDateTime("31/12/2025 23:59:59")) == Month{2025, 12});
    CHECK(openingMonth(*parseDateTime("31/12/2025")) == Month{2026, 1});
    CHECK(openingMonth(*parseDateTime("20/04/2026")) == Month{2026, 4});
    CHECK(Month{2026, 1}.plus(-1) == Month{2025, 12});
    CHECK(Month{2026, 2}.since({2025, 11}) == 3);
}

TEST_CASE("números em português") {
    CHECK(parseBrazilianNumber("7085,65791") == 7085.65791);
    CHECK(parseBrazilianNumber("1.234.567,5") == 1234567.5);
    CHECK(parseBrazilianNumber("7085") == 7085.0);
    CHECK(parseBrazilianNumber("7085.65") == 7085.65);
    for (const char* bad : {"", "abc", "7.085", "1.234.567", "1,2,3", "12.34,5", "1,5 kWh", "nan"})
        CHECK_MESSAGE(!parseBrazilianNumber(bad), bad);
    CHECK(plainNumber(7085.65791) == "7085,65791");
    CHECK(plainNumber(1234567) == "1234567");
    CHECK(plainNumber(100) == "100");
    CHECK(plainNumber(0.5, 1) == "0,5");
    CHECK(plainNumber(kNoValue) == "");
}

TEST_CASE("nome de arquivo") {
    CHECK(fileNameFor("Bloco A/B: \"1\"") == "Bloco A-B- -1-");
    CHECK(fileNameFor("Subestação 1. ") == "Subestação 1");
    CHECK(fileNameFor("CON") == "_CON");
    CHECK(fileNameFor("com1.x") == "_com1.x");
    CHECK(fileNameFor("comando") == "comando");
    CHECK(fileNameFor("...") == "_");
}

TEST_CASE("consumo é a diferença multiplicada pelo fator") {
    ConsumptionLog log;
    CHECK(log.closings().empty());
    log.put(opening({2025, 11}, "31/10/2025 18:00:00", 1000, 40));
    log.put(reading({2025, 11}, "30/11/2025 18:00:00", 1100.5, 40));
    REQUIRE(log.closings().size() == 2);
    const auto& first = log.closings()[0];
    CHECK(std::isnan(first.consumption[0]));
    CHECK(first.status() == "Abertura");
    const auto& second = log.closings()[1];
    CHECK(second.consumption[0] == doctest::Approx(4020));
    CHECK(second.consumption[1] == 0);
    CHECK(second.consumption[2] == doctest::Approx(402));
    CHECK(std::isnan(second.consumption[3]));
    CHECK(second.days == 30);
    CHECK(second.dailyAverage() == doctest::Approx(134));
    CHECK(second.status() == "Normal");
}

TEST_CASE("leitura menor exige informar reset ou troca") {
    ConsumptionLog log;
    log.put(opening({2025, 11}, "31/10/2025", 1000, 2));
    auto c = reading({2025, 11}, "30/11/2025", 50, 2);
    auto check = log.check(c);
    CHECK(mentions(check.errors, "zerado ou trocado"));
    CHECK_THROWS_AS(log.put(c), std::runtime_error);
    CHECK(log.closings().size() == 1);

    SUBCASE("reset sem leitura final: consumo mínimo") {
        c.restarted = true;
        check = log.check(c);
        CHECK(check.errors.empty());
        CHECK(check.computed.minimum);
        CHECK(mentions(check.warnings, "mínimo"));
        log.put(c);
        CHECK(log.closings()[1].consumption[0] == 100); // só o que veio depois do reset
        CHECK(log.closings()[1].status() == "Reset ou troca, consumo mínimo");
    }
    SUBCASE("troca com leituras final e inicial") {
        c.restarted = true;
        c.lastOld[0] = 1080;
        c.firstNew[0] = 20;
        log.put(c);
        CHECK(log.closings()[1].consumption[0] == 220); // (80 + 30) x 2
        CHECK(!log.closings()[1].minimum);
        CHECK(log.closings()[1].lastOld[0] == 1080);
    }
    SUBCASE("leituras de reset incoerentes") {
        c.restarted = true;
        c.lastOld[0] = 900;
        CHECK(mentions(log.check(c).errors, "final antes do reset"));
        c.lastOld[0] = 1080;
        c.firstNew[0] = 60;
        CHECK(mentions(log.check(c).errors, "inicial depois do reset"));
    }
}

TEST_CASE("troca por medidor com leitura maior também é aceita") {
    ConsumptionLog log;
    log.put(opening({2025, 11}, "31/10/2025", 1000));
    auto c = reading({2025, 11}, "30/11/2025", 5030);
    c.restarted = true;
    c.lastOld[0] = 1070;
    CHECK(mentions(log.check(c).errors, "Informe a inicial")); // senão contaria os 5030 inteiros
    c.firstNew[0] = 5000;
    c.raw[2] = kNoValue;
    log.put(c);
    CHECK(log.closings()[1].consumption[0] == 100);
}

TEST_CASE("mês pulado, fator alterado e consumo fora do padrão geram avisos") {
    ConsumptionLog log;
    log.put(opening({2025, 7}, "30/06/2025", 1000));
    log.put(reading({2025, 7}, "31/07/2025", 1310));
    log.put(reading({2025, 8}, "31/08/2025", 1620));
    const auto skipped = log.check(reading({2025, 10}, "31/10/2025", 2230));
    CHECK(skipped.errors.empty());
    CHECK(mentions(skipped.warnings, "2 meses"));
    CHECK(skipped.computed.status() == "Acumula 2 meses");
    CHECK(mentions(log.check(reading({2025, 9}, "30/09/2025", 1920, 40)).warnings, "fator"));
    CHECK(mentions(log.check(reading({2025, 9}, "30/09/2025", 9999)).warnings, "Média diária"));
    CHECK(mentions(log.check(reading({2025, 9}, "30/09/2025", 1620)).warnings, "zero"));
    CHECK(log.check(reading({2025, 9}, "30/09/2025", 1920)).warnings.empty());
}

TEST_CASE("datas incoerentes são recusadas") {
    ConsumptionLog log;
    log.put(opening({2025, 9}, "01/09/2025 08:00", 1000));
    CHECK(mentions(log.check(reading({2025, 9}, "01/09/2025 07:00", 1100)).errors, "posterior"));
    CHECK(mentions(log.check(reading({2025, 9}, "01/12/2025", 1100)).errors, "mês de referência"));
    CHECK(mentions(log.check(reading({2025, 9}, "31/08/2025", 1100)).errors, "mês de referência"));
    CHECK(mentions(log.check(reading({2099, 1}, "31/01/2099", 1100)).errors, "futuro"));
    auto empty = reading({2025, 9}, "30/09/2025", kNoValue);
    CHECK(mentions(log.check(empty).errors, "Informe a leitura"));
}

TEST_CASE("inserir, substituir e excluir recalculam o mês seguinte") {
    ConsumptionLog log;
    log.put(opening({2025, 9}, "31/08/2025", 1000));
    log.put(reading({2025, 10}, "31/10/2025", 1300));
    CHECK(log.closings()[1].months == 2);
    log.put(reading({2025, 9}, "30/09/2025", 1100));
    CHECK(in(log, {2025, 9}).consumption[0] == 100);
    CHECK(in(log, {2025, 10}).consumption[0] == 200);

    auto replacement = reading({2025, 9}, "30/09/2025", 1120);
    CHECK(mentions(log.check(replacement).errors, "Já existe uma leitura"));
    replacement.id = in(log, {2025, 9}).id;
    log.put(replacement);
    CHECK(log.closings().size() == 3);
    CHECK(in(log, {2025, 10}).consumption[0] == 180);
    replacement.raw[0] = 1400;
    CHECK(mentions(log.check(replacement).errors, "leitura seguinte"));

    log.erase(replacement.id);
    CHECK(in(log, {2025, 10}).consumption[0] == 300);
    log.erase(log.closings()[0].id); // a seguinte vira a abertura
    CHECK(log.closings()[0].status() == "Abertura");
    CHECK(log.closings()[0].month == Month{2025, 11});
}

TEST_CASE("excluir a leitura antes de um reset é recusado se a conta não fechar") {
    ConsumptionLog log;
    log.put(opening({2025, 9}, "31/08/2025", 1000));
    auto c = reading({2025, 9}, "30/09/2025", 10);
    c.restarted = true;
    log.put(c);
    log.put(reading({2025, 10}, "31/10/2025", 60));
    CHECK_THROWS_AS(log.erase(in(log, {2025, 9}).id), std::runtime_error); // 60 < 1000 sem reset
    CHECK(log.closings().size() == 3);
}

TEST_CASE("pausa: o consumo até a nova abertura não é faturado") {
    ConsumptionLog log;
    CHECK(mentions(log.check(reading({2026, 2}, "28/02/2026", 1000)).errors, "sempre uma abertura"));
    CHECK(log.pending({2026, 1}));
    log.put(opening({2026, 3}, "28/02/2026", 1000, 2));
    CHECK(!log.pending({2026, 2}));
    CHECK(log.pending({2026, 3}));
    CHECK(mentions(log.check(opening({2026, 3}, "05/03/2026", 1010)).errors, "está aberto"));

    log.put(pause({2026, 3}, "10/03/2026 18:00", 1050, 2));
    CHECK(log.paused());
    CHECK(!log.pending({2026, 3}));
    CHECK(!log.pending({2026, 4}));
    CHECK(in(log, {2026, 3}).consumption[0] == 100);
    CHECK(in(log, {2026, 3}).status() == "Fechamento com pausa");
    CHECK(mentions(log.check(reading({2026, 3}, "31/03/2026", 1060)).errors, "pausado desde 10/03/2026"));
    CHECK(log.draft(*parseDateTime("20/04/2026")).kind == ReadingKind::Opening);

    log.put(opening({2026, 4}, "20/04/2026", 1080, 2));
    CHECK(log.closings().back().unbilled[0] == 60);
    CHECK(std::isnan(log.closings().back().consumption[0]));
    CHECK(log.previous(log.closings().back()) == nullptr);
    CHECK(log.pending({2026, 4}));
    log.put(reading({2026, 4}, "30/04/2026", 1100, 2));
    const auto& april = in(log, {2026, 4});
    CHECK(april.consumption[0] == 40);
    CHECK(april.days == 10);
    CHECK(april.months == 1);
    CHECK(log.previous(april)->at == *parseDateTime("20/04/2026"));
    CHECK(std::isnan(log.total({2026, 5}).consumption[0]));

    // A pausa e a reabertura formam um par: não dá para tirar só uma.
    const int paused = log.closings()[1].id, reopened = log.closings()[2].id;
    CHECK_THROWS_AS(log.erase(paused), std::runtime_error);
    CHECK_THROWS_AS(log.erase(reopened), std::runtime_error);
    auto undo = log.closings()[1];
    undo.kind = ReadingKind::Normal;
    CHECK(mentions(log.check(undo).errors, "é uma abertura"));
    log.erase(april.id);
    log.erase(reopened);
    log.put(undo); // agora sim
    CHECK(!log.paused());
    log.put(reading({2026, 3}, "31/03/2026", 1060, 2));
    auto middle = log.closings()[1];
    middle.kind = ReadingKind::Pause;
    CHECK(mentions(log.check(middle).errors, "na última leitura"));
}

TEST_CASE("medidor trocado durante a pausa não impede a abertura") {
    ConsumptionLog log;
    log.put(opening({2026, 3}, "28/02/2026", 1000));
    log.put(pause({2026, 3}, "10/03/2026", 1050));
    log.put(opening({2026, 4}, "20/04/2026", 3));
    CHECK(std::isnan(log.closings().back().unbilled[0]));
}

TEST_CASE("dois ciclos no mesmo mês são somados") {
    ConsumptionLog log;
    log.put(opening({2026, 3}, "28/02/2026", 1000));
    log.put(pause({2026, 3}, "10/03/2026", 1050));
    log.put(opening({2026, 3}, "20/03/2026", 1060));
    CHECK(log.pending({2026, 3}));
    const auto last = reading({2026, 3}, "31/03/2026", 1090);
    CHECK(log.check(last).warnings.empty()); // houve pausa: é o esperado
    log.put(last);
    const auto total = log.total({2026, 3});
    CHECK(total.closings.size() == 2);
    CHECK(total.consumption[0] == 80);
    CHECK(!total.unsure);
    CHECK(mentions(log.check(reading({2026, 3}, "01/04/2026", 1095)).warnings, "outro ciclo do mesmo mês"));
    CHECK(mentions(log.check(reading({2026, 2}, "01/04/2026", 1095)).errors, "03/2026 ou posterior"));
}

TEST_CASE("mês sugerido para a próxima leitura") {
    ConsumptionLog log;
    const auto month = [&](const char* at) { return log.draft(*parseDateTime(at)).month; };
    log.put(opening({2026, 1}, "31/12/2025", 1000));
    CHECK(month("03/02/2026") == Month{2026, 1});
    CHECK(month("31/01/2026") == Month{2026, 1});
    CHECK(month("10/01/2026") == Month{2026, 1}); // antes do dia 15, mas o ciclo só começou agora
    log.put(reading({2026, 1}, "31/01/2026", 1100));
    CHECK(month("03/02/2026") == Month{2026, 2});
    CHECK(month("28/02/2026") == Month{2026, 2});
}

TEST_CASE("CSV exportado") {
    ConsumptionLog log;
    auto c = opening({2025, 11}, "31/10/2025 18:00:00", 7085.65791, 40);
    c.note = "Lido por João; \"visor\" ok\nfim";
    c.origin = ReadingOrigin::Typed;
    c.factorSource = FactorSource::Device;
    log.put(c);
    log.put(pause({2025, 11}, "30/11/2025", 7086));
    const auto text = log.toCsv();
    CHECK(text.rfind("\xEF\xBB\xBF" "ano;mes;tipo;data_leitura;", 0) == 0);
    CHECK(text.find("2025;11;abertura;31/10/2025 18:00:00;manual;Abertura;;40;medidor;7085,65791;") != std::string::npos);
    CHECK(text.find("\"Lido por João; \"\"visor\"\" ok fim\"") != std::string::npos);
    CHECK(text.find("2025;11;pausa;30/11/2025") != std::string::npos);
}

TEST_CASE("CSV salvo pelo Excel") {
    Folder dir;
    // Sem BOM, em Windows-1252, sem segundos, com milhar e colunas em outra ordem
    dir.write("mes;ano;data_leitura;fator;ativa_leitura;ativa_consumo;observacao\r\n"
              "10;2025;31/10/2025 18:00;1;1.000,5;;Dep\xF3sito\r\n"
              "11;2025;30/11/2025 18:00;1;1100,5;100;\r\n"
              "12;2025;31/12/2025 18:00;1;1200,5;999;\r\n;;;;;;\r\n");
    const auto log = ConsumptionLog::fromCsv(dir.csv());
    REQUIRE(log.closings().size() == 3);
    CHECK(log.closings()[0].raw[0] == 1000.5);
    CHECK(log.closings()[0].kind == ReadingKind::Opening);
    CHECK(log.closings()[0].month == Month{2025, 11});
    CHECK(log.closings()[1].months == 1);
    CHECK(log.closings()[0].note == "Depósito");
    CHECK(log.closings()[2].consumption[0] == 100); // recalculado: o 999 não confere com as leituras
}

TEST_CASE("CSV inválido é recusado") {
    Folder dir;
    const std::string header = "ano;mes;data_leitura;fator;ativa_leitura\n";
    for (const std::string bad : {"2025;13;31/10/2025;1;5\n", "2025;10;nov/25;1;5\n", "2025;10;31/10/2025;0;5\n", "2025;10;31/10/2025;1;\n",
                                  "2025;10;31/10/2025;1;7.085\n", "2025;10;31/10/2025;1;5\n2025;10;31/10/2025;1;5\n"}) {
        dir.write(header + bad);
        CHECK_THROWS_AS_MESSAGE(ConsumptionLog::fromCsv(dir.csv()), std::runtime_error, bad);
    }
}
