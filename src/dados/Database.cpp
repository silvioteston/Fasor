// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "dados/Database.h"

#include "app/Paths.h"

#include <sqlite3.h>

#include <limits>
#include <stdexcept>

namespace fasor {

Database::Database(const std::filesystem::path& file) {
    if (sqlite3_open_v2(toUtf8(file).c_str(), &m_handle, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
        try {
            fail();
        } catch (...) {
            sqlite3_close(m_handle);
            throw;
        }
    }
    sqlite3_busy_timeout(m_handle, 3000);
}

Database::~Database() { sqlite3_close(m_handle); }

void Database::fail() const {
    const std::string detail = m_handle ? sqlite3_errmsg(m_handle) : "sem memória";
    switch (m_handle ? sqlite3_errcode(m_handle) & 0xFF : SQLITE_NOMEM) {
        case SQLITE_BUSY:
        case SQLITE_LOCKED: throw std::runtime_error("O banco de dados está em uso por outro programa. Tente de novo");
        case SQLITE_READONLY:
        case SQLITE_PERM:
        case SQLITE_CANTOPEN: throw std::runtime_error("Sem permissão para gravar na pasta do Fasor");
        case SQLITE_FULL: throw std::runtime_error("O disco está cheio");
        case SQLITE_CORRUPT:
        case SQLITE_NOTADB: throw std::runtime_error("O arquivo do banco de dados está danificado");
        default: throw std::runtime_error("Falha no banco de dados: " + detail);
    }
}

void Database::run(const std::string& sql) {
    if (sqlite3_exec(m_handle, sql.c_str(), nullptr, nullptr, nullptr) != SQLITE_OK) fail();
}

int64_t Database::lastId() const { return sqlite3_last_insert_rowid(m_handle); }

Statement::Statement(Database& db, const std::string& sql) : m_db(db) {
    if (sqlite3_prepare_v2(db.handle(), sql.c_str(), -1, &m_statement, nullptr) != SQLITE_OK) db.fail();
}

Statement::~Statement() { sqlite3_finalize(m_statement); }

Statement& Statement::bind(int64_t value) {
    if (sqlite3_bind_int64(m_statement, ++m_parameter, value) != SQLITE_OK) m_db.fail();
    return *this;
}

Statement& Statement::bind(double value) {
    if (sqlite3_bind_double(m_statement, ++m_parameter, value) != SQLITE_OK) m_db.fail();
    return *this;
}

Statement& Statement::bind(const std::string& value) {
    if (sqlite3_bind_text(m_statement, ++m_parameter, value.c_str(), static_cast<int>(value.size()), SQLITE_TRANSIENT) != SQLITE_OK) m_db.fail();
    return *this;
}

bool Statement::step() {
    m_column = 0;
    const int result = sqlite3_step(m_statement);
    if (result != SQLITE_ROW && result != SQLITE_DONE) m_db.fail();
    return result == SQLITE_ROW;
}

int64_t Statement::integer() { return sqlite3_column_int64(m_statement, m_column++); }

double Statement::number() {
    const int i = m_column++;
    return sqlite3_column_type(m_statement, i) == SQLITE_NULL ? std::numeric_limits<double>::quiet_NaN() : sqlite3_column_double(m_statement, i);
}

std::string Statement::text() {
    const int i = m_column++;
    const auto* value = reinterpret_cast<const char*>(sqlite3_column_text(m_statement, i));
    return value ? std::string(value, static_cast<size_t>(sqlite3_column_bytes(m_statement, i))) : std::string();
}

Transaction::~Transaction() {
    if (m_open) sqlite3_exec(m_db.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
}

void Transaction::commit() {
    m_db.run("COMMIT");
    m_open = false;
}

} // namespace fasor
