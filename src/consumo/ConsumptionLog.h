// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "consumo/LocalTime.h"

#include <array>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace fasor {

// Energias acumuladas registradas no fechamento. id é o do mapa de registradores.
struct EnergyKind {
    const char* id;
    const char* column; // prefixo das colunas no CSV
    const char* name;
    const char* unit;
};
inline constexpr std::array<EnergyKind, 4> kEnergies{{
    {"kwh_pos", "ativa", "Energia ativa consumida", "kWh"},
    {"kwh_neg", "fornecida", "Energia ativa fornecida", "kWh"},
    {"kvarh_ind", "indutiva", "Energia reativa indutiva", "kVArh"},
    {"kvarh_cap", "capacitiva", "Energia reativa capacitiva", "kVArh"},
}};
inline constexpr size_t kActiveEnergy = 0;
inline constexpr size_t kSuppliedEnergy = 1;
inline constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();
using EnergyValues = std::array<double, kEnergies.size()>; // NaN = não informado
inline constexpr EnergyValues kNoValues{kNoValue, kNoValue, kNoValue, kNoValue};

// Programado no medidor, do cadastro, digitado ou já incluso no valor que o medidor informa
enum class FactorSource { Device, Registry, Typed, Included };
const char* factorSourceName(FactorSource source);   // "medidor", "cadastro", "digitado", "incluso"
FactorSource factorSourceFrom(const std::string& name); // cadastro, se não reconhecer

// Alteração manual de uma leitura já registrada
struct ClosingEdit {
    LocalTime at{};
    struct Change {
        std::optional<size_t> energy; // índice em kEnergies; vazio se vale para todas, como o fator
        std::string text;
    };
    std::vector<Change> changes;

    // "energia ativa consumida de 100,000 para 120,000; fator de 1 para 40". Com energies, só o que as afeta.
    std::string text() const;
    std::string text(const std::vector<size_t>& energies) const;
};

// Um ciclo vai de uma leitura à seguinte. A normal fecha um ciclo e abre outro; a pausa só fecha; a
// abertura só abre. A primeira leitura é sempre uma abertura, e depois de uma pausa vem outra.
enum class ReadingKind { Normal, Pause, Opening };
const char* readingKindName(ReadingKind kind); // "leitura", "pausa", "abertura"
ReadingKind readingKindFrom(const std::string& name);

// Modbus: o acumulador no momento da leitura. Memória de massa: calculado para um instante passado.
enum class ReadingOrigin { Modbus, Memory, Typed };
const char* readingOriginName(ReadingOrigin origin); // "modbus", "memoria", "manual"
ReadingOrigin readingOriginFrom(const std::string& name);

// Uma leitura do medidor. Os registradores são acumulados e não passam pela RTC.
struct Closing {
    int id = 0;                // 0 = ainda não registrada
    ReadingKind kind = ReadingKind::Normal;
    Month month;               // mês em que o consumo é faturado; na abertura, o primeiro a faturar
    LocalTime at{};
    ReadingOrigin origin = ReadingOrigin::Modbus;
    double factor = 1.0;       // RTC x RTP no momento da leitura
    FactorSource factorSource = FactorSource::Registry;
    EnergyValues raw = kNoValues;
    bool restarted = false;    // o medidor foi zerado ou trocado desde a leitura anterior
    EnergyValues lastOld = kNoValues;  // última leitura antes do reset ou da troca; NaN = desconhecida
    EnergyValues firstNew = kNoValues; // primeira depois; NaN = zero
    std::string note;

    std::optional<ClosingEdit> edit; // preenchido pelo Store, a partir do histórico de alterações

    // Calculados a partir da leitura anterior, por ConsumptionLog:
    EnergyValues consumption = kNoValues; // já multiplicado pelo fator; NaN na abertura
    EnergyValues unbilled = kNoValues;    // na abertura, o que o medidor contou durante a pausa
    double days = 0;
    int months = 0;            // meses cobertos, mais de 1 quando faltou registrar algum; 0 na abertura
    bool minimum = false;      // reset sem a leitura final: o consumo real pode ser maior
    bool factorChanged = false;

    bool typed() const { return origin == ReadingOrigin::Typed; }
    double dailyAverage() const { return days > 0 ? consumption[kActiveEnergy] / days : kNoValue; }
    std::string status() const; // "Normal", "Abertura", "Reset ou troca"...
};

// Resultado da conferência de uma leitura antes de registrar
struct ClosingCheck {
    Closing computed;
    std::optional<Closing> previous;
    std::vector<std::string> errors;   // impedem o registro
    std::vector<std::string> warnings; // pedem atenção, mas não impedem
};

// Consumo faturado em um mês, que pode ter mais de um ciclo
struct MonthTotal {
    std::vector<const Closing*> closings;
    EnergyValues consumption = kNoValues;
    bool unsure = false; // algum ciclo com consumo mínimo ou de vários meses
};

// Leituras de um medidor, com o consumo calculado a partir delas. Fica só na memória: quem
// guarda é o Store.
class ConsumptionLog {
public:
    ConsumptionLog() = default;
    explicit ConsumptionLog(std::vector<Closing> closings); // em ordem de data

    // CSV das versões até a 0.3, com uma leitura por mês, para importar. O consumo é recalculado.
    // Lança std::runtime_error, com a linha, se não puder ser interpretado.
    static ConsumptionLog fromCsv(const std::filesystem::path& file);
    std::string toCsv() const;

    const std::vector<Closing>& closings() const { return m_closings; } // em ordem de data
    const Closing* find(int id) const;
    const Closing* previous(const Closing& closing) const; // a que abriu o ciclo; nulo na abertura
    MonthTotal total(const Month& month) const;
    bool paused() const { return !m_closings.empty() && m_closings.back().kind == ReadingKind::Pause; }
    // Falta o fechamento do mês, ou a primeira abertura. Medidor pausado não tem pendência.
    bool pending(const Month& month) const;
    // Tipo e mês que cabem a uma leitura nova feita agora
    Closing draft(LocalTime now) const;

    ClosingCheck check(const Closing& closing) const;
    // Lançam std::runtime_error e não mudam nada se o histórico ficaria incoerente.
    void put(const Closing& closing); // id = 0 acrescenta; senão, substitui
    void erase(int id);

private:
    std::vector<Closing> m_closings;
};

// Nome de arquivo válido no Windows e no Linux a partir do nome do medidor, em UTF-8 e sem extensão.
std::string fileNameFor(const std::string& meterName);

// Número digitado ou vindo do Excel: "7085,6579", "7.085,6579" ou "7085". Ponto sem vírgula é
// recusado quando pode ser separador de milhar ("7.085").
std::optional<double> parseBrazilianNumber(const std::string& text);
// Sem separador de milhar e sem zeros à direita: "7085,65791". NaN vira vazio.
std::string plainNumber(double value, int maxDecimals = 6);

} // namespace fasor
