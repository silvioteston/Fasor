// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "rede/TcpClient.h"

#include <vector>

namespace fasor {

// Cliente Modbus TCP somente leitura. Não é thread-safe: use um por medidor.
class ModbusClient : public TcpClient {
public:
    // function: 3 (holding registers) ou 4 (input registers).
    // Em caso de sucesso, data recebe count * 2 bytes na ordem em que vieram.
    // Uma exceção Modbus mantém a conexão; qualquer outro erro a encerra.
    NetStatus readRegisters(uint8_t function, uint8_t unit, uint16_t start,
                            uint16_t count, std::vector<uint8_t>& data);

    // Código da última exceção Modbus: de 1 a 3, o medidor não atende a esse pedido; os demais podem ser passageiros.
    uint8_t lastException() const { return m_exception; }

private:
    uint8_t m_exception = 0;
    uint16_t m_transaction = 0;
};

} // namespace fasor
