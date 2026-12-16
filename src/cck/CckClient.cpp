// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "cck/CckClient.h"

#include <algorithm>
#include <array>

namespace fasor {

namespace {

// Segundo byte do comando; o primeiro é sempre 4D.
constexpr uint8_t kNow = 0x01, kPeriod = 0x04, kMemory = 0x05;
constexpr uint8_t kFamily = 0x4D, kEscape = 0x10;
constexpr size_t kMaxAnswer = 4096; // a maior resposta conhecida tem 587 bytes

uint16_t crc16(std::span<const uint8_t> data) { // polinômio 8005, inicial FFFF, sem reflexão
    uint16_t crc = 0xFFFF;
    for (const uint8_t byte : data) {
        crc = static_cast<uint16_t>(crc ^ (byte << 8));
        for (int i = 0; i < 8; ++i) crc = static_cast<uint16_t>(crc & 0x8000 ? (crc << 1) ^ 0x8005 : crc << 1);
    }
    return crc;
}

uint16_t word(const std::vector<uint8_t>& data, size_t at) { return static_cast<uint16_t>(data[at] | (data[at + 1] << 8)); }

// Dia, mês e ano com dois algarismos
std::chrono::year_month_day dateFrom(const std::vector<uint8_t>& data, size_t at) {
    return {std::chrono::year(2000 + data[at + 2]), std::chrono::month(data[at + 1]), std::chrono::day(data[at])};
}

} // namespace

std::vector<uint8_t> CckClient::frame(uint8_t address, uint8_t command, std::span<const uint8_t> data) {
    std::vector<uint8_t> body{address, kFamily, command};
    body.insert(body.end(), data.begin(), data.end());
    std::vector<uint8_t> framed{kEscape, 0x02};
    for (const uint8_t byte : body) {
        framed.push_back(byte);
        if (byte == kEscape) framed.push_back(byte);
    }
    framed.insert(framed.end(), {kEscape, 0x03});
    const uint16_t crc = crc16(framed);
    const size_t size = framed.size() + 3; // com o zero inicial e o CRC
    std::vector<uint8_t> out{0, 0, 7, 0, 0, 0, 0, 7, 1, static_cast<uint8_t>(command == kNow ? 0xAA : 0x01),
                             static_cast<uint8_t>(size >> 8), static_cast<uint8_t>(size & 0xFF), 0};
    out.insert(out.end(), framed.begin(), framed.end());
    out.insert(out.end(), {static_cast<uint8_t>(crc >> 8), static_cast<uint8_t>(crc & 0xFF)});
    return out;
}

NetStatus CckClient::ask(uint8_t command, std::span<const uint8_t> data, std::vector<uint8_t>& answer) {
    if (!isConnected()) return fail(NetStatus::ConnectionLost, "Não conectado");
    const auto deadline = this->deadline();
    const auto request = frame(m_address, command, data);
    if (const auto st = sendAll(request.data(), request.size(), deadline); st != NetStatus::Ok) return st;
    std::array<uint8_t, 4> header{};
    if (const auto st = receiveAll(header.data(), header.size(), deadline); st != NetStatus::Ok) return st;
    const size_t size = (size_t{header[0]} << 24) | (size_t{header[1]} << 16) | (size_t{header[2]} << 8) | header[3];
    if (size < 3 || size > kMaxAnswer) return fail(NetStatus::ProtocolError, "O medidor deu uma resposta inesperada na porta da memória de massa");
    std::vector<uint8_t> body(size);
    if (const auto st = receiveAll(body.data(), body.size(), deadline); st != NetStatus::Ok) return st;
    if (body[0] != m_address || body[1] != kFamily || body[2] != command) return fail(NetStatus::ProtocolError, "O medidor respondeu a outro pedido");
    answer.assign(body.begin() + 3, body.end());
    clearError();
    return NetStatus::Ok;
}

NetStatus CckClient::readNow(Now& now) {
    std::vector<uint8_t> a;
    if (const auto st = ask(kNow, {}, a); st != NetStatus::Ok) return st;
    constexpr size_t kEnergy = 6 + 102; // depois da data e hora
    if (a.size() < kEnergy + 2) return fail(NetStatus::ProtocolError, "Resposta de tempo real incompleta");
    const auto date = dateFrom(a, 0);
    if (!date.ok() || a[3] > 23 || a[4] > 59 || a[5] > 59) return fail(NetStatus::ProtocolError, "O relógio do medidor tem uma data inválida");
    now.clock = std::chrono::local_days(date) + std::chrono::hours(a[3]) + std::chrono::minutes(a[4]) + std::chrono::seconds(a[5]);
    now.energy = word(a, kEnergy) * 0.1;
    return NetStatus::Ok;
}

NetStatus CckClient::readFirstDay(std::chrono::local_days& first) {
    std::vector<uint8_t> a;
    if (const auto st = ask(kPeriod, {}, a); st != NetStatus::Ok) return st;
    if (a.size() < 7 || !dateFrom(a, 0).ok()) return fail(NetStatus::ProtocolError, "Período da memória de massa inválido");
    first = std::chrono::local_days(dateFrom(a, 0));
    return NetStatus::Ok;
}

NetStatus CckClient::readDay(std::chrono::local_days day, uint8_t code, std::vector<uint16_t>& values) {
    const std::chrono::year_month_day date(day);
    const std::array<uint8_t, 8> request{static_cast<uint8_t>(static_cast<unsigned>(date.day())), static_cast<uint8_t>(static_cast<unsigned>(date.month())),
                                         static_cast<uint8_t>(static_cast<int>(date.year()) % 100), 0, 0, // início
                                         kIntervalsPerDay & 0xFF, kIntervalsPerDay >> 8, code};
    std::vector<uint8_t> a;
    if (const auto st = ask(kMemory, request, a); st != NetStatus::Ok) return st;
    // Repete o pedido, com a quantidade que ele tem no lugar da pedida.
    const size_t count = a.size() >= 8 ? word(a, 5) : 0;
    if (a.size() != 8 + 2 * count || count > kIntervalsPerDay || !std::equal(request.begin(), request.begin() + 5, a.begin()) || a[7] != request[7])
        return fail(NetStatus::ProtocolError, "Resposta inesperada da memória de massa");
    values.resize(count);
    for (size_t i = 0; i < count; ++i) values[i] = word(a, 8 + 2 * i);
    return NetStatus::Ok;
}

} // namespace fasor
