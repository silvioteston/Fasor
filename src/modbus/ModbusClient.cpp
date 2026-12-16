// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "modbus/ModbusClient.h"

#include <array>

namespace fasor {

namespace {

std::string exceptionMessage(uint8_t code) {
    const char* text = "código desconhecido";
    switch (code) {
        case 0x01: text = "função não suportada"; break;
        case 0x02: text = "endereço de registrador inválido"; break;
        case 0x03: text = "quantidade ou valor inválido"; break;
        case 0x04: text = "falha interna do medidor"; break;
        case 0x05: text = "requisição aceita, ainda em processamento"; break;
        case 0x06: text = "medidor ocupado"; break;
        case 0x08: text = "erro de paridade na memória"; break;
        case 0x0A: text = "gateway sem rota para o medidor"; break;
        case 0x0B: text = "o medidor não respondeu ao gateway"; break;
    }
    return "Erro Modbus " + std::to_string(code) + ": " + text;
}

} // namespace

NetStatus ModbusClient::readRegisters(uint8_t function, uint8_t unit, uint16_t start,
                                      uint16_t count, std::vector<uint8_t>& data) {
    if (!isConnected()) return fail(NetStatus::ConnectionLost, "Não conectado");

    const auto deadline = this->deadline();
    const uint16_t id = ++m_transaction;
    const auto hi = [](uint16_t v) { return static_cast<uint8_t>(v >> 8); };
    const auto lo = [](uint16_t v) { return static_cast<uint8_t>(v & 0xFF); };
    const std::array<uint8_t, 12> request{
        hi(id), lo(id), 0, 0, 0, 6, unit, function, hi(start), lo(start), hi(count), lo(count)};
    if (auto st = sendAll(request.data(), request.size(), deadline); st != NetStatus::Ok) return st;

    // Lê o cabeçalho primeiro e usa o tamanho informado nele: a resposta de exceção
    // é mais curta que a normal, e esperar pelo tamanho normal viraria timeout.
    std::array<uint8_t, 7> header{};
    if (auto st = receiveAll(header.data(), header.size(), deadline); st != NetStatus::Ok) return st;
    const auto word = [&](size_t i) { return static_cast<uint16_t>((header[i] << 8) | header[i + 1]); };
    const size_t length = word(4); // unit ID + PDU
    if (word(2) != 0 || length < 3 || length > 254)
        return fail(NetStatus::ProtocolError, "Resposta não é Modbus TCP");
    if (word(0) != id)
        return fail(NetStatus::ProtocolError, "Resposta fora de sequência");

    std::vector<uint8_t> pdu(length - 1);
    if (auto st = receiveAll(pdu.data(), pdu.size(), deadline); st != NetStatus::Ok) return st;

    if (pdu[0] == (function | 0x80)) m_exception = pdu[1];
    if (pdu[0] == (function | 0x80)) return fail(NetStatus::Exception, exceptionMessage(pdu[1]));
    const size_t bytes = static_cast<size_t>(count) * 2;
    if (pdu[0] != function || pdu[1] != bytes || pdu.size() != bytes + 2)
        return fail(NetStatus::ProtocolError, "Resposta Modbus inesperada");

    data.assign(pdu.begin() + 2, pdu.end());
    clearError();
    return NetStatus::Ok;
}

} // namespace fasor
