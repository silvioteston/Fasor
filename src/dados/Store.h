// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "app/Config.h"
#include "cck/MassMemory.h"
#include "consumo/ConsumptionLog.h"
#include "dados/Database.h"
#include "medidor/VoltageWatch.h"

#include <vector>

namespace fasor {

struct StoredMeter {
    int id = 0;
    MeterConfig config;
    ConsumptionLog log;
};

struct StoredInterval {
    MemoryInterval interval;  // do secundário
    double rtc = 0, rtp = 0;  // NaN nos baixados antes da versão 3 do banco
};

// Inícios do primeiro e do último intervalo guardados. Vazio se não há nenhum.
struct MemoryRange {
    std::optional<LocalTime> first, last;
    std::optional<LocalTime> lastComplete; // com todas as grandezas
};

// Como uma leitura estava antes de ser corrigida ou excluída
struct ClosingChange {
    LocalTime at{};
    bool erased = false;
    Closing before; // sem os campos calculados
};

struct StoredVoltageEvent {
    int meter = 0;
    std::string name, campus, location; // do medidor, mesmo excluído
    VoltageEvent event;
};

// Tudo o que o Fasor guarda, em fasor.db. Cada alteração é uma transação: ou vale inteira, ou nada muda.
// Os métodos lançam std::runtime_error. Usar em uma thread só.
class Store {
public:
    // dir é a pasta do programa. Se o banco ainda não existe, importa o fasor.yaml e os CSVs de
    // consumo/ das versões até a 0.3, sem alterá-los.
    explicit Store(const std::filesystem::path& dir);

    std::vector<StoredMeter> meters(); // sem os excluídos
    // Um medidor excluído com o mesmo nome volta, com o histórico dele.
    int insertMeter(const MeterConfig& config);
    void updateMeter(int id, const MeterConfig& config);
    void removeMeter(int id); // só marca: o histórico fica guardado

    ConsumptionLog log(int id);
    // Devolvem o histórico já alterado. A versão anterior de cada leitura vai para closingChanges.
    ConsumptionLog putClosing(int id, const Closing& closing);
    ConsumptionLog eraseClosing(int id, int readingId);
    std::vector<ClosingChange> closingChanges(int readingId); // da mais nova para a mais antiga

    // Guarda o que foi baixado da memória de massa, no lugar do que já houver dos mesmos intervalos. rtc e rtp são
    // as do medidor ao baixar.
    void putMemory(int id, const std::vector<MemoryInterval>& intervals, double rtc, double rtp);
    std::vector<StoredInterval> memory(int id, LocalTime from, LocalTime to); // sem to
    MemoryRange memoryRange(int id);

    // Uma ocorrência é identificada por medidor, fase e começo: gravar de novo atualiza.
    void putVoltageEvents(int id, const std::vector<VoltageEvent>& events);
    std::vector<StoredVoltageEvent> voltageEvents(int limit); // da mais nova para a mais antiga; limit < 0 = todas

    std::string preference(const std::string& key); // vazio se nunca foi gravada
    void setPreference(const std::string& key, const std::string& value);

    // O que o usuário precisa saber sobre a abertura: importação, falha na cópia de segurança
    const std::vector<std::string>& notices() const { return m_notices; }

private:
    void importLegacy();
    void backUp();
    void copyTo(const std::filesystem::path& file);
    int readingIdFor(int id, const Closing& closing);
    void writeLog(int id, const ConsumptionLog& before, const ConsumptionLog& after);

    std::filesystem::path m_dir;
    Database m_db;
    std::vector<std::string> m_notices;
};

} // namespace fasor
