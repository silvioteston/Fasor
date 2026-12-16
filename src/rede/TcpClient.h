// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <chrono>
#include <cstdint>
#include <string>

namespace fasor {

enum class NetStatus {
    Ok,
    ConnectFailed, // host inválido, recusado ou inalcançável
    Timeout,       // conectou (ou tentou) e não houve resposta no prazo
    ConnectionLost,
    Exception,     // o medidor respondeu com um código de erro (Modbus)
    ProtocolError, // resposta fora do protocolo
};

// Conexão TCP com prazo em cada operação, base dos protocolos dos medidores. Não é thread-safe.
class TcpClient {
public:
    ~TcpClient();
    TcpClient(const TcpClient&) = delete;
    TcpClient& operator=(const TcpClient&) = delete;

    NetStatus connect(const std::string& host, uint16_t port, int timeoutMs);
    void disconnect();
    bool isConnected() const { return m_socket != kInvalid; }
    const std::string& lastError() const { return m_error; }

protected:
    using Clock = std::chrono::steady_clock;
    TcpClient();

    Clock::time_point deadline() const { return Clock::now() + std::chrono::milliseconds(m_timeoutMs); }
    NetStatus sendAll(const uint8_t* data, size_t size, Clock::time_point deadline);
    NetStatus receiveAll(uint8_t* data, size_t size, Clock::time_point deadline);
    // Guarda a mensagem e, a não ser em Exception, encerra a conexão.
    NetStatus fail(NetStatus status, std::string message);
    void clearError() { m_error.clear(); }

private:
    static constexpr std::intptr_t kInvalid = -1;
    enum class Wait { Ready, Timeout, Failed };
    Wait wait(bool forWrite, Clock::time_point deadline);

    std::intptr_t m_socket = kInvalid;
    int m_timeoutMs = 1000;
    std::string m_error;
};

} // namespace fasor
