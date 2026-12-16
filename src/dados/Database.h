// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

struct sqlite3;
struct sqlite3_stmt;

namespace fasor {

// Conexão com um arquivo SQLite. Toda falha vira std::runtime_error com texto em português.
class Database {
public:
    explicit Database(const std::filesystem::path& file); // cria o arquivo se não existir
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    void run(const std::string& sql); // um ou mais comandos, sem resultado
    int64_t lastId() const;
    [[noreturn]] void fail() const;
    sqlite3* handle() const { return m_handle; }

private:
    sqlite3* m_handle = nullptr;
};

// Comando preparado. NaN e NULL são equivalentes nos números.
class Statement {
public:
    Statement(Database& db, const std::string& sql);
    ~Statement();
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    Statement& bind(int64_t value);
    Statement& bind(int value) { return bind(static_cast<int64_t>(value)); }
    Statement& bind(double value);
    Statement& bind(const std::string& value);
    Statement& bind(const char* value) { return bind(std::string(value)); }

    bool step();  // true enquanto houver linha
    void run() { step(); }

    // Leem a próxima coluna da linha atual.
    int64_t integer();
    double number();
    std::string text();

private:
    Database& m_db;
    sqlite3_stmt* m_statement = nullptr;
    int m_parameter = 0, m_column = 0;
};

// Desfaz tudo ao sair do escopo sem commit().
class Transaction {
public:
    explicit Transaction(Database& db) : m_db(db) { m_db.run("BEGIN IMMEDIATE"); }
    ~Transaction();
    void commit();

private:
    Database& m_db;
    bool m_open = true;
};

} // namespace fasor
