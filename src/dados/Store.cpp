// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "dados/Store.h"

#include "app/Format.h"
#include "app/Paths.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fasor {

namespace fs = std::filesystem;

namespace {

constexpr int kVersion = 5; // ao mudar as tabelas, acrescentar um passo em Store::Store
constexpr size_t kBackups = 10;

// Versão 1: não mudar, porque há bancos criados com ela. As colunas de energia seguem kEnergies. STRICT impede gravar texto em coluna de número.
constexpr const char* kVersion1 = R"(
CREATE TABLE medidores (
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

// Versão 2: as leituras passam a ter tipo e deixam de ser uma por mês. A primeira de cada medidor vira a
// abertura. No histórico, leitura é o id em leituras; negativo se ela tinha sido excluída antes da mudança.
// memoria_massa: intervalos de 5 minutos, no relógio do medidor e no secundário, sem a RTC e a RTP.
constexpr const char* kVersion2 = R"(
ALTER TABLE leituras RENAME TO leituras_por_mes;
CREATE TABLE leituras (
    id INTEGER PRIMARY KEY,
    medidor INTEGER NOT NULL REFERENCES medidores(id),
    tipo TEXT NOT NULL,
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
INSERT INTO leituras SELECT NULL, medidor, 'leitura', ano, mes, lida_em, origem, fator, fator_origem, reset, observacao,
    ativa_leitura, ativa_final_antes, ativa_inicial_depois, fornecida_leitura, fornecida_final_antes, fornecida_inicial_depois,
    indutiva_leitura, indutiva_final_antes, indutiva_inicial_depois, capacitiva_leitura, capacitiva_final_antes, capacitiva_inicial_depois
    FROM leituras_por_mes ORDER BY medidor, ano, mes;
DROP TABLE leituras_por_mes;
CREATE INDEX leituras_medidor ON leituras (medidor);

ALTER TABLE leituras_anteriores ADD COLUMN leitura INTEGER NOT NULL DEFAULT 0;
ALTER TABLE leituras_anteriores ADD COLUMN tipo TEXT NOT NULL DEFAULT 'leitura';
UPDATE leituras_anteriores AS a SET leitura = coalesce(
    (SELECT id FROM leituras l WHERE l.medidor = a.medidor AND l.ano = a.ano AND l.mes = a.mes),
    (SELECT -min(id) FROM leituras_anteriores b WHERE b.medidor = a.medidor AND b.ano = a.ano AND b.mes = a.mes));
DROP INDEX leituras_anteriores_mes;
CREATE INDEX leituras_anteriores_leitura ON leituras_anteriores (leitura);

ALTER TABLE medidores ADD COLUMN porta_memoria INTEGER NOT NULL DEFAULT 5003;
CREATE TABLE memoria_massa (
    medidor INTEGER NOT NULL REFERENCES medidores(id),
    inicio TEXT NOT NULL,
    energia_wh REAL NOT NULL,
    tensao_a REAL NOT NULL,
    PRIMARY KEY (medidor, inicio)
) STRICT, WITHOUT ROWID;

UPDATE leituras SET tipo = 'abertura', reset = 0, ano = ano + (mes = 12), mes = mes % 12 + 1
    WHERE id IN (SELECT min(id) FROM leituras GROUP BY medidor);
)";

// Versão 3: as demais grandezas da memória de massa, vazias se só se baixou o necessário para uma leitura, e as
// relações que valiam ao baixar.
constexpr const char* kVersion3 = R"(
ALTER TABLE memoria_massa ADD COLUMN rtc REAL;
ALTER TABLE memoria_massa ADD COLUMN rtp REAL;
ALTER TABLE memoria_massa ADD COLUMN tensao_b REAL;
ALTER TABLE memoria_massa ADD COLUMN tensao_c REAL;
ALTER TABLE memoria_massa ADD COLUMN corrente_a REAL;
ALTER TABLE memoria_massa ADD COLUMN corrente_b REAL;
ALTER TABLE memoria_massa ADD COLUMN corrente_c REAL;
ALTER TABLE memoria_massa ADD COLUMN dht_tensao_a REAL;
ALTER TABLE memoria_massa ADD COLUMN dht_tensao_b REAL;
ALTER TABLE memoria_massa ADD COLUMN dht_tensao_c REAL;
ALTER TABLE memoria_massa ADD COLUMN dht_corrente_a REAL;
ALTER TABLE memoria_massa ADD COLUMN dht_corrente_b REAL;
ALTER TABLE memoria_massa ADD COLUMN dht_corrente_c REAL;
ALTER TABLE memoria_massa ADD COLUMN reativa_1_varh REAL;
ALTER TABLE memoria_massa ADD COLUMN reativa_2_varh REAL;
)";

// Versão 4: alertas de tensão. Com aberta = 1, fim é a última leitura fora da faixa.
constexpr const char* kVersion4 = R"(
ALTER TABLE medidores ADD COLUMN alerta_tensao INTEGER NOT NULL DEFAULT 1;
CREATE TABLE ocorrencias_tensao (
    medidor INTEGER NOT NULL REFERENCES medidores(id),
    inicio TEXT NOT NULL,
    fase INTEGER NOT NULL,
    acima INTEGER NOT NULL,
    faixa TEXT NOT NULL,
    extremo REAL NOT NULL,
    fim TEXT NOT NULL,
    aberta INTEGER NOT NULL,
    PRIMARY KEY (medidor, inicio, fase)
) STRICT, WITHOUT ROWID;
CREATE INDEX ocorrencias_tensao_inicio ON ocorrencias_tensao (inicio);
CREATE TABLE preferencias (chave TEXT PRIMARY KEY, valor TEXT NOT NULL) STRICT, WITHOUT ROWID;
)";

// Versão 5: medidores com o monitoramento desativado.
constexpr const char* kVersion5 = "ALTER TABLE medidores ADD COLUMN monitorado INTEGER NOT NULL DEFAULT 1";

constexpr const char* kMeterColumns = "nome, campus, local, mapa, modelo, host, porta, unit, rtc, rtp, sistema, tensao_referencia, tensao_lida, intervalo_s, geracao, porta_memoria, alerta_tensao, monitorado";

std::string closingColumns() {
    std::string text = "tipo, ano, mes, lida_em, origem, fator, fator_origem, reset, observacao";
    for (const auto& e : kEnergies)
        for (const char* part : {"_leitura", "_final_antes", "_inicial_depois"}) text += std::string(", ") + e.column + part;
    return text;
}

std::string memoryColumns() {
    std::string text;
    for (const auto& v : kMemoryValues) text += std::string(text.empty() ? "" : ", ") + v.column;
    return text;
}

std::string placeholders(const std::string& columns) {
    std::string text = "?";
    for (const char c : columns) if (c == ',') text += ", ?";
    return text;
}

// "2026-12-15 14:30:00": ordena como texto e é o formato que o SQLite entende.
std::string isoDateTime(LocalTime at) {
    const auto t = formatDateTime(at); // dd/mm/aaaa hh:mm:ss
    return t.substr(6, 4) + "-" + t.substr(3, 2) + "-" + t.substr(0, 2) + t.substr(10);
}

LocalTime fromIso(const std::string& t) {
    const auto at = t.size() == 19 ? parseDateTime(t.substr(8, 2) + "/" + t.substr(5, 2) + "/" + t.substr(0, 4) + t.substr(10)) : std::nullopt;
    if (!at) throw std::runtime_error("Data inválida no banco de dados: '" + t + "'");
    return *at;
}

std::string now() { return isoDateTime(toLocal(std::chrono::system_clock::now())); }

void bindMeter(Statement& s, const MeterConfig& m) {
    s.bind(m.name).bind(m.campus).bind(m.location).bind(m.map).bind(m.model).bind(m.host).bind(m.port).bind(m.unit).bind(m.rtc).bind(m.rtp)
        .bind(m.system).bind(m.referenceV).bind(voltageKindName(m.voltageKind)).bind(m.intervalS).bind(generationName(m.generation)).bind(m.memoryPort).bind(m.voltageAlerts ? 1 : 0)
        .bind(m.monitored ? 1 : 0);
}

MeterConfig readMeter(Statement& s) {
    MeterConfig m;
    m.name = s.text();
    m.campus = s.text();
    m.location = s.text();
    m.map = s.text();
    m.model = s.text();
    m.host = s.text();
    m.port = static_cast<int>(s.integer());
    m.unit = static_cast<int>(s.integer());
    m.rtc = s.text();
    m.rtp = s.text();
    m.system = s.text();
    m.referenceV = s.number();
    m.voltageKind = voltageKindFrom(s.text());
    m.intervalS = static_cast<int>(s.integer());
    m.generation = generationFrom(s.text());
    m.memoryPort = static_cast<int>(s.integer());
    m.voltageAlerts = s.integer() != 0;
    m.monitored = s.integer() != 0;
    if (const auto errors = validate(m); !errors.empty())
        throw std::runtime_error("Cadastro inválido do medidor '" + m.name + "': " + errors.begin()->second);
    return m;
}

void bindClosing(Statement& s, const Closing& c) {
    s.bind(readingKindName(c.kind)).bind(c.month.year).bind(c.month.month).bind(isoDateTime(c.at)).bind(readingOriginName(c.origin)).bind(c.factor)
        .bind(factorSourceName(c.factorSource)).bind(c.restarted ? 1 : 0).bind(c.note);
    for (size_t k = 0; k < kEnergies.size(); ++k) s.bind(c.raw[k]).bind(c.lastOld[k]).bind(c.firstNew[k]);
}

// As colunas são o id e closingColumns().
Closing readClosing(Statement& s) {
    Closing c;
    c.id = static_cast<int>(s.integer());
    c.kind = readingKindFrom(s.text());
    c.month.year = static_cast<int>(s.integer());
    c.month.month = static_cast<int>(s.integer());
    c.at = fromIso(s.text());
    c.origin = readingOriginFrom(s.text());
    c.factor = s.number();
    c.factorSource = factorSourceFrom(s.text());
    c.restarted = s.integer() != 0;
    c.note = s.text();
    for (size_t k = 0; k < kEnergies.size(); ++k) {
        c.raw[k] = s.number();
        c.lastOld[k] = s.number();
        c.firstNew[k] = s.number();
    }
    return c;
}

// Compara só o que é gravado. NaN é igual a NaN.
bool sameReading(const Closing& a, const Closing& b) {
    const auto same = [](double x, double y) { return x == y || (std::isnan(x) && std::isnan(y)); };
    for (size_t k = 0; k < kEnergies.size(); ++k)
        if (!same(a.raw[k], b.raw[k]) || !same(a.lastOld[k], b.lastOld[k]) || !same(a.firstNew[k], b.firstNew[k])) return false;
    return a.kind == b.kind && a.month == b.month && a.at == b.at && a.origin == b.origin && a.factor == b.factor && a.factorSource == b.factorSource &&
           a.restarted == b.restarted && a.note == b.note;
}

// O que mudou nos números de uma leitura. A observação e o tipo não contam.
std::vector<ClosingEdit::Change> differences(const Closing& a, const Closing& b) {
    std::vector<ClosingEdit::Change> changes;
    for (size_t k = 0; k < kEnergies.size(); ++k) {
        std::string name = kEnergies[k].name;
        name[0] = 'e'; // no meio da frase
        if (plainNumber(a.raw[k]) != plainNumber(b.raw[k]))
            changes.push_back({k, name + " de " + formatNumber(a.raw[k], 3) + " para " + formatNumber(b.raw[k], 3)});
        if (a.restarted && b.restarted &&
            (plainNumber(a.lastOld[k]) != plainNumber(b.lastOld[k]) || plainNumber(a.firstNew[k]) != plainNumber(b.firstNew[k])))
            changes.push_back({k, "leituras do reset ou da troca de " + name});
    }
    if (plainNumber(a.factor, 9) != plainNumber(b.factor, 9))
        changes.push_back({{}, "fator de " + plainNumber(a.factor, 9) + " para " + plainNumber(b.factor, 9)});
    if (a.at != b.at) changes.push_back({{}, "data da leitura de " + formatDateTime(a.at) + " para " + formatDateTime(b.at)});
    if (a.restarted != b.restarted) changes.push_back({{}, b.restarted ? "reset ou troca informado" : "reset ou troca desmarcado"});
    return changes;
}

// changes vem da mais nova para a mais antiga. A referência é o que o medidor informou; se tudo foi digitado, o primeiro registro.
std::optional<ClosingEdit> editOf(const Closing& current, const std::vector<ClosingChange>& changes) {
    if (changes.empty()) return std::nullopt;
    const Closing* original = &changes.back().before;
    for (const auto& c : changes)
        if (!c.before.typed()) {
            original = &c.before;
            break;
        }
    if (!current.typed() && current.at != original->at) return std::nullopt; // foi lida de novo do medidor
    ClosingEdit edit;
    edit.changes = differences(*original, current);
    if (edit.changes.empty()) return std::nullopt;
    const Closing* after = &current;
    for (const auto& c : changes) {
        edit.at = c.at;
        if (!differences(c.before, *after).empty()) break;
        after = &c.before;
    }
    return edit;
}

} // namespace

Store::Store(const fs::path& dir) : m_dir(dir), m_db(dir / "fasor.db") {
    const auto version = [&] {
        Statement s(m_db, "PRAGMA user_version");
        return s.step() ? static_cast<int>(s.integer()) : 0;
    }();
    if (version > kVersion) throw std::runtime_error("O banco de dados é de uma versão mais nova do Fasor. Atualize o programa");
    m_db.run("PRAGMA foreign_keys = ON");
    if (version > 0) backUp();
    if (version == kVersion) {
        // O programa fechou sem encerrar: o fim é a última leitura gravada.
        m_db.run("UPDATE ocorrencias_tensao SET aberta = 0 WHERE aberta = 1");
        return;
    }
    if (version > 0) {
        const auto copy = m_dir / "copias" / ("antes-da-versao-" + std::to_string(kVersion) + ".db");
        try {
            copyTo(copy);
        } catch (const std::exception& e) {
            throw std::runtime_error(std::string("Não foi possível guardar uma cópia antes de atualizar o banco de dados: ") + e.what());
        }
    }
    Transaction t(m_db); // tudo ou nada: se falhar, a próxima abertura tenta de novo
    if (version < 1) m_db.run(kVersion1);
    if (version < 2) m_db.run(kVersion2);
    if (version < 3) m_db.run(kVersion3);
    if (version < 4) m_db.run(kVersion4);
    if (version < 5) m_db.run(kVersion5);
    if (version == 0) importLegacy();
    m_db.run("PRAGMA user_version = " + std::to_string(kVersion));
    t.commit();
}

void Store::importLegacy() {
    std::error_code ec;
    if (!fs::exists(m_dir / "fasor.yaml", ec)) return;
    std::vector<MeterConfig> configs;
    try {
        configs = loadConfig(m_dir / "fasor.yaml");
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("Não foi possível importar o fasor.yaml: ") + e.what());
    }
    size_t readings = 0;
    for (const auto& config : configs) {
        const int id = insertMeter(config);
        const auto csv = m_dir / "consumo" / fromUtf8(fileNameFor(config.name) + ".csv");
        if (!fs::exists(csv, ec)) continue;
        try {
            auto closings = ConsumptionLog::fromCsv(csv).closings();
            for (auto& c : closings) c.id += static_cast<int>(readings); // no arquivo, os ids vão de 1 em diante
            readings += closings.size();
            writeLog(id, {}, ConsumptionLog(std::move(closings)));
        } catch (const std::exception& e) {
            throw std::runtime_error(std::string("Não foi possível importar o consumo: ") + e.what());
        }
    }
    m_notices.push_back("Dados da versão anterior importados para o fasor.db: " + std::to_string(configs.size()) +
                        (configs.size() == 1 ? " medidor e " : " medidores e ") + std::to_string(readings) +
                        (readings == 1 ? " leitura mensal." : " leituras mensais.") +
                        " O fasor.yaml e a pasta consumo ficaram como estavam e não são mais usados.");
}

void Store::copyTo(const fs::path& file) {
    std::error_code ec;
    {
        // Uma cópia de um banco danificado expulsaria as boas.
        Statement check(m_db, "PRAGMA quick_check(1)");
        if (!check.step() || check.text() != "ok") throw std::runtime_error("O arquivo do banco de dados está danificado");
    } // o VACUUM exige que não haja outro comando aberto
    fs::create_directories(file.parent_path(), ec);
    auto temporary = file;
    temporary += ".tmp";
    fs::remove(temporary, ec);
    Statement(m_db, "VACUUM INTO ?").bind(toUtf8(temporary)).run();
    fs::rename(temporary, file);
}

// Uma cópia por dia, na primeira abertura, guardando as últimas.
void Store::backUp() {
    const auto folder = m_dir / "copias";
    const auto copy = folder / ("fasor-" + now().substr(0, 10) + ".db");
    std::error_code ec;
    if (fs::exists(copy, ec)) return;
    try {
        copyTo(copy);
    } catch (const std::exception& e) {
        m_notices.push_back(std::string("Não foi possível fazer a cópia de segurança de hoje: ") + e.what() + ".");
        return;
    }
    std::vector<fs::path> copies;
    for (const auto& item : fs::directory_iterator(folder, ec)) {
        const auto name = toUtf8(item.path().filename());
        if (name.size() == 19 && name.rfind("fasor-", 0) == 0 && name.substr(16) == ".db") copies.push_back(item.path());
    }
    std::sort(copies.begin(), copies.end());
    for (size_t i = 0; i + kBackups < copies.size(); ++i) fs::remove(copies[i], ec);
}

std::vector<StoredMeter> Store::meters() {
    std::vector<StoredMeter> found;
    {
        Statement s(m_db, std::string("SELECT id, ") + kMeterColumns + " FROM medidores WHERE excluido_em IS NULL ORDER BY id");
        while (s.step()) {
            StoredMeter m;
            m.id = static_cast<int>(s.integer());
            m.config = readMeter(s);
            found.push_back(std::move(m));
        }
    }
    for (auto& m : found) m.log = log(m.id);
    return found;
}

int Store::insertMeter(const MeterConfig& config) {
    {
        // sameName, e não o SQL: o NOCASE do SQLite ignora só maiúsculas sem acento.
        Statement s(m_db, "SELECT id, nome FROM medidores WHERE excluido_em IS NOT NULL ORDER BY excluido_em DESC, id DESC");
        while (s.step()) {
            const int id = static_cast<int>(s.integer());
            if (!sameName(s.text(), config.name)) continue;
            updateMeter(id, config);
            return id;
        }
    }
    Statement s(m_db, std::string("INSERT INTO medidores (") + kMeterColumns + ") VALUES (" + placeholders(kMeterColumns) + ")");
    bindMeter(s, config);
    s.run();
    return static_cast<int>(m_db.lastId());
}

void Store::updateMeter(int id, const MeterConfig& config) {
    Statement s(m_db, std::string("UPDATE medidores SET (") + kMeterColumns + ") = (" + placeholders(kMeterColumns) + "), excluido_em = NULL WHERE id = ?");
    bindMeter(s, config);
    s.bind(id).run();
}

void Store::removeMeter(int id) { Statement(m_db, "UPDATE medidores SET excluido_em = ? WHERE id = ?").bind(now()).bind(id).run(); }

ConsumptionLog Store::log(int id) {
    Statement s(m_db, "SELECT id, " + closingColumns() + " FROM leituras WHERE medidor = ? ORDER BY lida_em");
    s.bind(id);
    std::vector<Closing> closings;
    while (s.step()) closings.push_back(readClosing(s));
    Statement altered(m_db, "SELECT DISTINCT leitura FROM leituras_anteriores WHERE medidor = ?");
    altered.bind(id);
    while (altered.step()) {
        const int readingId = static_cast<int>(altered.integer());
        for (auto& c : closings) if (c.id == readingId) c.edit = editOf(c, closingChanges(readingId));
    }
    return ConsumptionLog(std::move(closings));
}

void Store::writeLog(int id, const ConsumptionLog& before, const ConsumptionLog& after) {
    const auto columns = closingColumns();
    for (const auto& old : before.closings()) {
        const Closing* current = after.find(old.id);
        if (current && sameReading(old, *current)) continue;
        Statement s(m_db, "INSERT INTO leituras_anteriores (alterada_em, acao, medidor, leitura, " + columns + ") VALUES (?, ?, ?, ?, " + placeholders(columns) + ")");
        s.bind(now()).bind(current ? "corrigida" : "excluida").bind(id).bind(old.id);
        bindClosing(s, old);
        s.run();
        if (!current) Statement(m_db, "DELETE FROM leituras WHERE id = ?").bind(old.id).run();
    }
    for (const auto& c : after.closings()) {
        const Closing* old = before.find(c.id);
        if (old && sameReading(*old, c)) continue;
        Statement s(m_db, "INSERT OR REPLACE INTO leituras (id, medidor, " + columns + ") VALUES (?, ?, " + placeholders(columns) + ")");
        s.bind(c.id).bind(id);
        bindClosing(s, c);
        s.run();
    }
}

// Quem exclui e registra de novo no mesmo mês continua com o histórico da leitura excluída: senão, seria um
// jeito de editar sem deixar marca.
int Store::readingIdFor(int id, const Closing& closing) {
    Statement erased(m_db, "SELECT leitura FROM leituras_anteriores WHERE medidor = ? AND ano = ? AND mes = ? AND acao = 'excluida' "
                           "AND (tipo = 'abertura') = ? AND leitura NOT IN (SELECT id FROM leituras) ORDER BY id DESC LIMIT 1");
    erased.bind(id).bind(closing.month.year).bind(closing.month.month).bind(closing.kind == ReadingKind::Opening ? 1 : 0);
    if (erased.step()) return static_cast<int>(erased.integer());
    Statement last(m_db, "SELECT 1 + max(0, (SELECT coalesce(max(id), 0) FROM leituras), (SELECT coalesce(max(leitura), 0) FROM leituras_anteriores))");
    last.step();
    return static_cast<int>(last.integer());
}

ConsumptionLog Store::putClosing(int id, const Closing& closing) {
    Transaction t(m_db);
    const auto before = log(id); // do banco, e não da tela: pode haver outro Fasor aberto
    auto added = closing;
    if (!added.id) added.id = readingIdFor(id, closing);
    else if (!before.find(added.id)) throw std::runtime_error("Esta leitura não existe mais");
    auto after = before;
    after.put(added);
    writeLog(id, before, after);
    after = log(id); // com a marca de edição
    t.commit();
    return after;
}

ConsumptionLog Store::eraseClosing(int id, int readingId) {
    Transaction t(m_db);
    const auto before = log(id);
    auto after = before;
    after.erase(readingId);
    writeLog(id, before, after);
    after = log(id); // com a marca de edição
    t.commit();
    return after;
}

void Store::putMemory(int id, const std::vector<MemoryInterval>& intervals, double rtc, double rtp) {
    const auto columns = "medidor, inicio, rtc, rtp, " + memoryColumns();
    std::string update = "rtc = coalesce(excluded.rtc, rtc), rtp = coalesce(excluded.rtp, rtp)"; // sem apagar o que já há e não veio desta vez
    for (const auto& v : kMemoryValues) update += std::string(", ") + v.column + " = coalesce(excluded." + v.column + ", " + v.column + ")";
    const auto sql = "INSERT INTO memoria_massa (" + columns + ") VALUES (" + placeholders(columns) + ") ON CONFLICT DO UPDATE SET " + update;
    Transaction t(m_db);
    for (const auto& i : intervals) {
        Statement s(m_db, sql);
        s.bind(id).bind(isoDateTime(i.start)).bind(rtc).bind(rtp);
        for (const double value : i.values) s.bind(value);
        s.run();
    }
    t.commit();
}

std::vector<StoredInterval> Store::memory(int id, LocalTime from, LocalTime to) {
    Statement s(m_db, "SELECT inicio, rtc, rtp, " + memoryColumns() + " FROM memoria_massa WHERE medidor = ? AND inicio >= ? AND inicio < ? ORDER BY inicio");
    s.bind(id).bind(isoDateTime(from)).bind(isoDateTime(to));
    std::vector<StoredInterval> found;
    while (s.step()) {
        StoredInterval i;
        i.interval.start = fromIso(s.text());
        i.rtc = s.number();
        i.rtp = s.number();
        for (double& value : i.interval.values) value = s.number();
        found.push_back(i);
    }
    return found;
}

MemoryRange Store::memoryRange(int id) {
    Statement s(m_db, "SELECT count(*), min(inicio), max(inicio), count(tensao_b), max(CASE WHEN tensao_b IS NOT NULL THEN inicio END) FROM memoria_massa WHERE medidor = ?");
    s.bind(id);
    MemoryRange range;
    if (!s.step() || s.integer() == 0) return range;
    range.first = fromIso(s.text());
    range.last = fromIso(s.text());
    if (s.integer() > 0) range.lastComplete = fromIso(s.text());
    return range;
}

void Store::putVoltageEvents(int id, const std::vector<VoltageEvent>& events) {
    Transaction t(m_db);
    for (const auto& e : events)
        Statement(m_db, "INSERT OR REPLACE INTO ocorrencias_tensao (medidor, inicio, fase, acima, faixa, extremo, fim, aberta) VALUES (?, ?, ?, ?, ?, ?, ?, ?)")
            .bind(id).bind(isoDateTime(e.start)).bind(e.phase).bind(e.high ? 1 : 0).bind(e.worst == VoltageBand::Critical ? "critica" : "precaria")
            .bind(e.extreme).bind(isoDateTime(e.last)).bind(e.open ? 1 : 0).run();
    t.commit();
}

std::vector<StoredVoltageEvent> Store::voltageEvents(int limit) {
    Statement s(m_db, "SELECT o.medidor, m.nome, m.campus, m.local, inicio, fase, acima, faixa, extremo, fim, aberta "
                      "FROM ocorrencias_tensao o JOIN medidores m ON m.id = o.medidor ORDER BY inicio DESC, o.medidor, fase LIMIT ?");
    s.bind(limit);
    std::vector<StoredVoltageEvent> found;
    while (s.step()) {
        StoredVoltageEvent o;
        o.meter = static_cast<int>(s.integer());
        o.name = s.text();
        o.campus = s.text();
        o.location = s.text();
        o.event.start = fromIso(s.text());
        o.event.phase = static_cast<int>(s.integer());
        o.event.high = s.integer() != 0;
        o.event.worst = s.text() == "critica" ? VoltageBand::Critical : VoltageBand::Precarious;
        o.event.extreme = s.number();
        o.event.last = fromIso(s.text());
        o.event.open = s.integer() != 0;
        found.push_back(std::move(o));
    }
    return found;
}

std::string Store::preference(const std::string& key) {
    Statement s(m_db, "SELECT valor FROM preferencias WHERE chave = ?");
    s.bind(key);
    return s.step() ? s.text() : "";
}

void Store::setPreference(const std::string& key, const std::string& value) {
    Statement(m_db, "INSERT OR REPLACE INTO preferencias (chave, valor) VALUES (?, ?)").bind(key).bind(value).run();
}

std::vector<ClosingChange> Store::closingChanges(int readingId) {
    Statement s(m_db, "SELECT alterada_em, acao, leitura, " + closingColumns() + " FROM leituras_anteriores WHERE leitura = ? ORDER BY id DESC");
    s.bind(readingId);
    std::vector<ClosingChange> changes;
    while (s.step()) {
        ClosingChange c;
        c.at = fromIso(s.text());
        c.erased = s.text() == "excluida";
        c.before = readClosing(s);
        changes.push_back(std::move(c));
    }
    return changes;
}

} // namespace fasor
