#include "dados/Store.h"

#include "app/Format.h"
#include "app/Paths.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fasor {

namespace fs = std::filesystem;

namespace {

constexpr int kVersion = 1; // ao mudar as tabelas, acrescentar um passo em Store::Store
constexpr size_t kBackups = 10;

// As colunas de energia seguem kEnergies. STRICT impede gravar texto em coluna de número.
constexpr const char* kTables = R"(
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

constexpr const char* kMeterColumns = "nome, campus, local, mapa, modelo, host, porta, unit, rtc, rtp, sistema, tensao_referencia, tensao_lida, intervalo_s, geracao";

std::string closingColumns() {
    std::string text = "ano, mes, lida_em, origem, fator, fator_origem, reset, observacao";
    for (const auto& e : kEnergies)
        for (const char* part : {"_leitura", "_final_antes", "_inicial_depois"}) text += std::string(", ") + e.column + part;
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
        .bind(m.system).bind(m.referenceV).bind(voltageKindName(m.voltageKind)).bind(m.intervalS).bind(generationName(m.generation));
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
    if (const auto errors = validate(m); !errors.empty())
        throw std::runtime_error("Cadastro inválido do medidor '" + m.name + "': " + errors.begin()->second);
    return m;
}

void bindClosing(Statement& s, const Closing& c) {
    s.bind(c.month.year).bind(c.month.month).bind(isoDateTime(c.at)).bind(c.manual ? "manual" : "modbus").bind(c.factor)
        .bind(factorSourceName(c.factorSource)).bind(c.restarted ? 1 : 0).bind(c.note);
    for (size_t k = 0; k < kEnergies.size(); ++k) s.bind(c.raw[k]).bind(c.lastOld[k]).bind(c.firstNew[k]);
}

Closing readClosing(Statement& s) {
    Closing c;
    c.month.year = static_cast<int>(s.integer());
    c.month.month = static_cast<int>(s.integer());
    c.at = fromIso(s.text());
    c.manual = s.text() == "manual";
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
    return a.at == b.at && a.manual == b.manual && a.factor == b.factor && a.factorSource == b.factorSource &&
           a.restarted == b.restarted && a.note == b.note;
}

// O que mudou nos números de uma leitura. A observação não conta.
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
        if (!c.before.manual) {
            original = &c.before;
            break;
        }
    if (!current.manual && current.at != original->at) return std::nullopt; // foi lida de novo do medidor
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
    if (version == 0) {
        Transaction t(m_db); // criar e importar é uma coisa só: se falhar, a próxima abertura tenta de novo
        createTables();
        importLegacy();
        m_db.run("PRAGMA user_version = " + std::to_string(kVersion));
        t.commit();
    } else {
        backUp();
    }
}

void Store::createTables() { m_db.run(kTables); }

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
            const auto log = ConsumptionLog::fromCsv(csv);
            writeLog(id, {}, log);
            readings += log.closings().size();
        } catch (const std::exception& e) {
            throw std::runtime_error(std::string("Não foi possível importar o consumo: ") + e.what());
        }
    }
    m_notices.push_back("Dados da versão anterior importados para o fasor.db: " + std::to_string(configs.size()) +
                        (configs.size() == 1 ? " medidor e " : " medidores e ") + std::to_string(readings) +
                        (readings == 1 ? " leitura mensal." : " leituras mensais.") +
                        " O fasor.yaml e a pasta consumo ficaram como estavam e não são mais usados.");
}

// Uma cópia por dia, na primeira abertura, guardando as últimas.
void Store::backUp() {
    const auto folder = m_dir / "copias";
    const auto copy = folder / ("fasor-" + now().substr(0, 10) + ".db");
    std::error_code ec;
    if (fs::exists(copy, ec)) return;
    try {
        // Uma cópia de um banco danificado expulsaria as boas.
        {
            Statement check(m_db, "PRAGMA quick_check(1)");
            if (!check.step() || check.text() != "ok") throw std::runtime_error("O arquivo do banco de dados está danificado");
        } // o VACUUM exige que não haja outro comando aberto
        fs::create_directories(folder, ec);
        auto temporary = copy;
        temporary += ".tmp";
        fs::remove(temporary, ec);
        Statement(m_db, "VACUUM INTO ?").bind(toUtf8(temporary)).run();
        fs::rename(temporary, copy);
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
    Statement s(m_db, "SELECT " + closingColumns() + " FROM leituras WHERE medidor = ? ORDER BY ano, mes");
    s.bind(id);
    std::vector<Closing> closings;
    while (s.step()) closings.push_back(readClosing(s));
    Statement altered(m_db, "SELECT DISTINCT ano, mes FROM leituras_anteriores WHERE medidor = ?");
    altered.bind(id);
    while (altered.step()) {
        Month month;
        month.year = static_cast<int>(altered.integer());
        month.month = static_cast<int>(altered.integer());
        for (auto& c : closings) if (c.month == month) c.edit = editOf(c, closingChanges(id, month));
    }
    return ConsumptionLog(std::move(closings));
}

void Store::writeLog(int id, const ConsumptionLog& before, const ConsumptionLog& after) {
    const auto columns = closingColumns();
    for (const auto& old : before.closings()) {
        const Closing* current = after.find(old.month);
        if (current && sameReading(old, *current)) continue;
        Statement s(m_db, "INSERT INTO leituras_anteriores (alterada_em, acao, medidor, " + columns + ") VALUES (?, ?, ?, " + placeholders(columns) + ")");
        s.bind(now()).bind(current ? "corrigida" : "excluida").bind(id);
        bindClosing(s, old);
        s.run();
        if (!current) Statement(m_db, "DELETE FROM leituras WHERE medidor = ? AND ano = ? AND mes = ?").bind(id).bind(old.month.year).bind(old.month.month).run();
    }
    for (const auto& c : after.closings()) {
        const Closing* old = before.find(c.month);
        if (old && sameReading(*old, c)) continue;
        Statement s(m_db, "INSERT OR REPLACE INTO leituras (medidor, " + columns + ") VALUES (?, " + placeholders(columns) + ")");
        s.bind(id);
        bindClosing(s, c);
        s.run();
    }
}

ConsumptionLog Store::putClosing(int id, const Closing& closing) {
    Transaction t(m_db);
    const auto before = log(id); // do banco, e não da tela: pode haver outro Fasor aberto
    auto after = before;
    after.put(closing);
    writeLog(id, before, after);
    after = log(id); // com a marca de edição
    t.commit();
    return after;
}

ConsumptionLog Store::eraseClosing(int id, const Month& month) {
    Transaction t(m_db);
    const auto before = log(id);
    auto after = before;
    after.erase(month);
    writeLog(id, before, after);
    after = log(id); // com a marca de edição
    t.commit();
    return after;
}

std::vector<ClosingChange> Store::closingChanges(int id, const Month& month) {
    Statement s(m_db, "SELECT alterada_em, acao, " + closingColumns() + " FROM leituras_anteriores WHERE medidor = ? AND ano = ? AND mes = ? ORDER BY id DESC");
    s.bind(id).bind(month.year).bind(month.month);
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
