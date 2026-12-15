#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace fasor {

enum class ModbusStatus {
    Ok,
    ConnectFailed, // host inválido, recusado ou inalcançável
    Timeout,       // conectou (ou tentou) e não houve resposta no prazo
    ConnectionLost,
    Exception,     // o medidor respondeu com um código de erro Modbus
    ProtocolError, // resposta que não é Modbus TCP válido
};

// Cliente Modbus TCP somente leitura. Não é thread-safe: use um por medidor.
class ModbusClient {
public:
    ModbusClient();
    ~ModbusClient();
    ModbusClient(const ModbusClient&) = delete;
    ModbusClient& operator=(const ModbusClient&) = delete;

    ModbusStatus connect(const std::string& host, uint16_t port, int timeoutMs);
    void disconnect();
    bool isConnected() const { return m_socket != kInvalid; }

    // function: 3 (holding registers) ou 4 (input registers).
    // Em caso de sucesso, data recebe count * 2 bytes na ordem em que vieram.
    // Uma exceção Modbus mantém a conexão; qualquer outro erro a encerra.
    ModbusStatus readRegisters(uint8_t function, uint8_t unit, uint16_t start,
                               uint16_t count, std::vector<uint8_t>& data);

    const std::string& lastError() const { return m_error; }

private:
    using Clock = std::chrono::steady_clock;
    static constexpr std::intptr_t kInvalid = -1;

    enum class Wait { Ready, Timeout, Failed };
    Wait wait(bool forWrite, Clock::time_point deadline);
    ModbusStatus sendAll(const uint8_t* data, size_t size, Clock::time_point deadline);
    ModbusStatus receiveAll(uint8_t* data, size_t size, Clock::time_point deadline);
    ModbusStatus fail(ModbusStatus status, std::string message);

    std::intptr_t m_socket = kInvalid;
    int m_timeoutMs = 1000;
    uint16_t m_transaction = 0;
    std::string m_error;
};

} // namespace fasor
