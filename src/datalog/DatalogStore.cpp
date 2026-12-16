// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "datalog/DatalogStore.h"

#include <cmath>
#include <stdexcept>

namespace fasor {

namespace {

constexpr int kVersion = 1; // ao mudar as tabelas, acrescentar um passo, como em dados/Store.cpp

// Instantes em segundos desde 01/01/1970, no horário local: datetime(inicio, 'unixepoch') mostra a hora certa.
// desvio é o populacional, para dois resumos poderem ser juntados.
constexpr const char* kVersion1 = R"(
CREATE TABLE sessoes (
    id INTEGER PRIMARY KEY,
    nome TEXT NOT NULL,
    janela_s INTEGER NOT NULL,
    leitura_s INTEGER NOT NULL,
    inicio INTEGER NOT NULL,
    fim_previsto INTEGER,
    fim INTEGER
) STRICT;
CREATE TABLE medidores (
    id INTEGER PRIMARY KEY,
    sessao INTEGER NOT NULL REFERENCES sessoes(id) ON DELETE CASCADE,
    medidor INTEGER NOT NULL,
    nome TEXT NOT NULL
) STRICT;
CREATE INDEX medidores_sessao ON medidores (sessao);
CREATE TABLE series (
    id INTEGER PRIMARY KEY,
    medidor INTEGER NOT NULL REFERENCES medidores(id) ON DELETE CASCADE,
    parametro TEXT NOT NULL,
    nome TEXT NOT NULL,
    grupo TEXT NOT NULL,
    unidade TEXT NOT NULL,
    casas INTEGER NOT NULL,
    acumulador INTEGER NOT NULL
) STRICT;
CREATE INDEX series_medidor ON series (medidor);
CREATE TABLE resumos (
    serie INTEGER NOT NULL REFERENCES series(id) ON DELETE CASCADE,
    inicio INTEGER NOT NULL,
    leituras INTEGER NOT NULL,
    media REAL NOT NULL,
    desvio REAL NOT NULL,
    minima REAL NOT NULL,
    maxima REAL NOT NULL,
    PRIMARY KEY (serie, inicio)
) STRICT, WITHOUT ROWID;
CREATE TABLE energias (
    serie INTEGER NOT NULL REFERENCES series(id) ON DELETE CASCADE,
    inicio INTEGER NOT NULL,
    leituras INTEGER NOT NULL,
    inicial REAL NOT NULL,
    final REAL NOT NULL,
    PRIMARY KEY (serie, inicio)
) STRICT, WITHOUT ROWID;
)";

int64_t toSeconds(LocalTime at) { return at.time_since_epoch().count(); }
LocalTime fromSeconds(int64_t s) { return LocalTime(std::chrono::seconds(s)); }
std::optional<LocalTime> optionalTime(double s) {
    if (std::isnan(s)) return std::nullopt;
    return fromSeconds(static_cast<int64_t>(s));
}

const char* selectWindows(bool counter) {
    return counter ? "SELECT inicio, leituras, inicial, final FROM energias WHERE serie = ?" : "SELECT inicio, leituras, media, desvio, minima, maxima FROM resumos WHERE serie = ?";
}

Window readWindow(Statement& s, bool counter) {
    Window w;
    w.start = fromSeconds(s.integer());
    auto& stats = w.stats;
    stats.count = s.integer();
    if (counter) {
        stats.first = s.number();
        stats.last = s.number();
    } else {
        stats.mean = s.number();
        const double deviation = s.number();
        stats.squares = deviation * deviation * static_cast<double>(stats.count);
        stats.minimum = s.number();
        stats.maximum = s.number();
    }
    return w;
}

} // namespace

const DatalogSeries* DatalogMeter::find(const std::string& parameter) const {
    for (const auto& s : series) if (s.parameter == parameter) return &s;
    return nullptr;
}

DatalogStore::DatalogStore(const std::filesystem::path& file) : m_db(file) {
    const auto version = [&] {
        Statement s(m_db, "PRAGMA user_version");
        return s.step() ? static_cast<int>(s.integer()) : 0;
    }();
    if (version > kVersion) throw std::runtime_error("O datalog.db é de uma versão mais nova do Fasor. Atualize o programa");
    if (version == 0) m_db.run("PRAGMA auto_vacuum = FULL"); // ao excluir uma sessão, o arquivo diminui. Só vale antes das tabelas
    m_db.run("PRAGMA foreign_keys = ON");
    if (version == kVersion) return;
    Transaction t(m_db);
    m_db.run(kVersion1);
    m_db.run("PRAGMA user_version = " + std::to_string(kVersion));
    t.commit();
}

void DatalogStore::insert(DatalogSession& session) {
    std::lock_guard lock(m_mutex);
    Transaction t(m_db);
    Statement s(m_db, "INSERT INTO sessoes (nome, janela_s, leitura_s, inicio, fim_previsto) VALUES (?, ?, ?, ?, ?)");
    s.bind(session.name).bind(static_cast<int64_t>(session.window.count())).bind(static_cast<int64_t>(session.reading.count())).bind(toSeconds(session.start));
    if (session.plannedEnd) s.bind(toSeconds(*session.plannedEnd));
    s.run();
    session.id = static_cast<int>(m_db.lastId());
    for (auto& meter : session.meters) {
        Statement m(m_db, "INSERT INTO medidores (sessao, medidor, nome) VALUES (?, ?, ?)");
        m.bind(session.id).bind(meter.meter).bind(meter.name).run();
        meter.id = static_cast<int>(m_db.lastId());
        for (auto& series : meter.series) {
            Statement p(m_db, "INSERT INTO series (medidor, parametro, nome, grupo, unidade, casas, acumulador) VALUES (?, ?, ?, ?, ?, ?, ?)");
            p.bind(meter.id).bind(series.parameter).bind(series.name).bind(series.group).bind(series.unit).bind(series.decimals).bind(series.counter ? 1 : 0).run();
            series.id = static_cast<int>(m_db.lastId());
        }
    }
    t.commit();
}

std::vector<DatalogSession> DatalogStore::sessions() {
    std::lock_guard lock(m_mutex);
    std::vector<DatalogSession> found;
    Statement s(m_db, "SELECT id, nome, janela_s, leitura_s, inicio, fim_previsto, fim FROM sessoes ORDER BY id DESC");
    while (s.step()) {
        DatalogSession session;
        session.id = static_cast<int>(s.integer());
        session.name = s.text();
        session.window = std::chrono::seconds(s.integer());
        session.reading = std::chrono::seconds(s.integer());
        session.start = fromSeconds(s.integer());
        session.plannedEnd = optionalTime(s.number());
        session.end = optionalTime(s.number());
        Statement m(m_db, "SELECT id, medidor, nome FROM medidores WHERE sessao = ? ORDER BY id");
        m.bind(session.id);
        while (m.step()) {
            DatalogMeter meter;
            meter.id = static_cast<int>(m.integer());
            meter.meter = static_cast<int>(m.integer());
            meter.name = m.text();
            Statement p(m_db, "SELECT id, parametro, nome, grupo, unidade, casas, acumulador FROM series WHERE medidor = ? ORDER BY id");
            p.bind(meter.id);
            while (p.step()) {
                DatalogSeries series;
                series.id = static_cast<int>(p.integer());
                series.parameter = p.text();
                series.name = p.text();
                series.group = p.text();
                series.unit = p.text();
                series.decimals = static_cast<int>(p.integer());
                series.counter = p.integer() != 0;
                meter.series.push_back(std::move(series));
            }
            session.meters.push_back(std::move(meter));
        }
        found.push_back(std::move(session));
    }
    return found;
}

void DatalogStore::finish(int session, LocalTime end) {
    std::lock_guard lock(m_mutex);
    Statement(m_db, "UPDATE sessoes SET fim = ? WHERE id = ?").bind(toSeconds(end)).bind(session).run();
}

void DatalogStore::erase(int session) {
    std::lock_guard lock(m_mutex);
    Transaction t(m_db);
    Statement(m_db, "DELETE FROM sessoes WHERE id = ?").bind(session).run();
    t.commit();
}

void DatalogStore::put(const std::vector<SeriesWindow>& windows) {
    std::lock_guard lock(m_mutex);
    Transaction t(m_db);
    for (const auto& w : windows) {
        auto stats = w.window.stats;
        if (!stats.count) continue;
        {
            Statement s(m_db, std::string(selectWindows(w.counter)) + " AND inicio = ?");
            s.bind(w.series).bind(toSeconds(w.window.start));
            if (s.step()) {
                stats = readWindow(s, w.counter).stats;
                stats.merge(w.window.stats);
            }
        }
        Statement s(m_db, w.counter ? "INSERT OR REPLACE INTO energias (serie, inicio, leituras, inicial, final) VALUES (?, ?, ?, ?, ?)"
                                    : "INSERT OR REPLACE INTO resumos (serie, inicio, leituras, media, desvio, minima, maxima) VALUES (?, ?, ?, ?, ?, ?, ?)");
        s.bind(w.series).bind(toSeconds(w.window.start)).bind(stats.count);
        if (w.counter) s.bind(stats.first).bind(stats.last);
        else s.bind(stats.mean).bind(stats.deviation()).bind(stats.minimum).bind(stats.maximum);
        s.run();
    }
    t.commit();
}

std::vector<Window> DatalogStore::windows(const DatalogSeries& series) {
    std::lock_guard lock(m_mutex);
    Statement s(m_db, std::string(selectWindows(series.counter)) + " ORDER BY inicio");
    s.bind(series.id);
    std::vector<Window> found;
    while (s.step()) found.push_back(readWindow(s, series.counter));
    return found;
}

} // namespace fasor
