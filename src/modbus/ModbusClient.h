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

private:
    uint16_t m_transaction = 0;
};

} // namespace fasor
