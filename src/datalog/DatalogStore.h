// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "dados/Database.h"
#include "datalog/WindowStats.h"

#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace fasor {

// Uma grandeza de um medidor em uma sessão. Os nomes são os do mapa quando a sessão começou.
struct DatalogSeries {
    int id = 0;
    std::string parameter, name, group, unit;
    int decimals = 2;
    bool counter = false; // acumulador de energia: guarda o primeiro e o último valor, e não a média
};

struct DatalogMeter {
    int id = 0; // neste banco
    int meter = 0; // em fasor.db
    std::string name;
    std::vector<DatalogSeries> series;

    const DatalogSeries* find(const std::string& parameter) const;
};

struct DatalogSession {
    int id = 0;
    std::string name;
    std::chrono::seconds window{60}, reading{1};
    LocalTime start{};
    std::optional<LocalTime> plannedEnd, end; // sem end, está gravando
    std::vector<DatalogMeter> meters;
};

struct SeriesWindow {
    int series = 0;
    bool counter = false;
    Window window;
};

// Sessões do datalog, em datalog.db. Fica fora do fasor.db por causa do tamanho: são dezenas de MB por mês, e o
// fasor.db é copiado todo dia. Os métodos lançam std::runtime_error e podem ser chamados de qualquer thread.
class DatalogStore {
public:
    explicit DatalogStore(const std::filesystem::path& file);

    void insert(DatalogSession& session); // preenche os ids
    std::vector<DatalogSession> sessions(); // da mais nova para a mais antiga
    void finish(int session, LocalTime end);
    void erase(int session);

    // Uma janela que já existe é juntada à nova: o app pode ter sido reaberto no meio dela.
    void put(const std::vector<SeriesWindow>& windows);
    std::vector<Window> windows(const DatalogSeries& series);

private:
    std::mutex m_mutex;
    Database m_db;
};

} // namespace fasor
