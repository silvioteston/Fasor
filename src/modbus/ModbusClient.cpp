#include "modbus/ModbusClient.h"

#include <algorithm>
#include <array>

#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
#else
    #include <cerrno>
    #include <fcntl.h>
    #include <netdb.h>
    #include <netinet/in.h>
    #include <netinet/tcp.h>
    #include <poll.h>
    #include <sys/socket.h>
    #include <unistd.h>
#endif

namespace fasor {

namespace {

#ifdef _WIN32
using NativeSocket = SOCKET;
constexpr int kSendFlags = 0;

struct WinsockSession {
    WinsockSession() { WSADATA data; WSAStartup(MAKEWORD(2, 2), &data); }
    ~WinsockSession() { WSACleanup(); }
};

void closeNative(NativeSocket s) { closesocket(s); }
bool setNonBlocking(NativeSocket s) { u_long on = 1; return ioctlsocket(s, FIONBIO, &on) == 0; }
bool connectInProgress() { return WSAGetLastError() == WSAEWOULDBLOCK; }
bool wouldBlock() { return WSAGetLastError() == WSAEWOULDBLOCK; }
#else
using NativeSocket = int;
constexpr int kSendFlags = MSG_NOSIGNAL; // queda da conexão vira erro, não SIGPIPE

void closeNative(NativeSocket s) { ::close(s); }
bool setNonBlocking(NativeSocket s) {
    const int flags = fcntl(s, F_GETFL, 0);
    return flags >= 0 && fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
}
bool connectInProgress() { return errno == EINPROGRESS; }
bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
#endif

NativeSocket native(std::intptr_t s) { return static_cast<NativeSocket>(s); }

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

ModbusClient::ModbusClient() {
#ifdef _WIN32
    static WinsockSession session;
#endif
}

ModbusClient::~ModbusClient() { disconnect(); }

void ModbusClient::disconnect() {
    if (m_socket != kInvalid) {
        closeNative(native(m_socket));
        m_socket = kInvalid;
    }
}

ModbusStatus ModbusClient::fail(ModbusStatus status, std::string message) {
    // Sem isso, uma resposta atrasada seria lida como se fosse a da próxima requisição.
    if (status != ModbusStatus::Exception) disconnect();
    m_error = std::move(message);
    return status;
}

ModbusClient::Wait ModbusClient::wait(bool forWrite, Clock::time_point deadline) {
    for (;;) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
        const long ms = static_cast<long>(std::max<long long>(0, remaining.count()));
#ifdef _WIN32
        // No Windows, a falha de connect() só é sinalizada no conjunto de exceções.
        fd_set ready, failed;
        FD_ZERO(&ready);
        FD_ZERO(&failed);
        FD_SET(native(m_socket), &ready);
        FD_SET(native(m_socket), &failed);
        timeval tv{ms / 1000, (ms % 1000) * 1000};
        const int n = select(0, forWrite ? nullptr : &ready, forWrite ? &ready : nullptr, &failed, &tv);
        if (n == 0) return Wait::Timeout;
        if (n < 0 || FD_ISSET(native(m_socket), &failed)) return Wait::Failed;
        return Wait::Ready;
#else
        pollfd p{native(m_socket), static_cast<short>(forWrite ? POLLOUT : POLLIN), 0};
        const int n = poll(&p, 1, static_cast<int>(ms));
        if (n == 0) return Wait::Timeout;
        if (n < 0) {
            if (errno == EINTR) continue;
            return Wait::Failed;
        }
        return Wait::Ready; // erros do socket aparecem no SO_ERROR, send ou recv
#endif
    }
}

ModbusStatus ModbusClient::connect(const std::string& host, uint16_t port, int timeoutMs) {
    disconnect();
    m_timeoutMs = timeoutMs;
    const std::string target = host + ":" + std::to_string(port);

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* address = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &address) != 0 || !address)
        return fail(ModbusStatus::ConnectFailed, "Endereço não encontrado: " + host);

    const NativeSocket s = ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
    m_socket = static_cast<std::intptr_t>(s);
    if (m_socket == kInvalid || !setNonBlocking(s)) {
        freeaddrinfo(address);
        return fail(ModbusStatus::ConnectFailed, "Não foi possível abrir o socket");
    }
    const int noDelay = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof(noDelay));

    const int rc = ::connect(s, address->ai_addr, static_cast<socklen_t>(address->ai_addrlen));
    const bool pending = rc != 0 && connectInProgress();
    freeaddrinfo(address);
    if (rc == 0) return ModbusStatus::Ok;
    if (!pending) return fail(ModbusStatus::ConnectFailed, "Não foi possível conectar a " + target);

    switch (wait(true, Clock::now() + std::chrono::milliseconds(timeoutMs))) {
        case Wait::Timeout: return fail(ModbusStatus::Timeout, "Sem resposta de " + target);
        case Wait::Failed:  return fail(ModbusStatus::ConnectFailed, "Conexão recusada por " + target);
        case Wait::Ready:   break;
    }
    int socketError = 0;
    socklen_t length = sizeof(socketError);
    getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&socketError), &length);
    if (socketError != 0) return fail(ModbusStatus::ConnectFailed, "Conexão recusada por " + target);
    return ModbusStatus::Ok;
}

ModbusStatus ModbusClient::sendAll(const uint8_t* data, size_t size, Clock::time_point deadline) {
    size_t done = 0;
    while (done < size) {
        const auto n = ::send(native(m_socket), reinterpret_cast<const char*>(data + done),
                              static_cast<int>(size - done), kSendFlags);
        if (n > 0) {
            done += static_cast<size_t>(n);
            continue;
        }
        if (n == 0 || !wouldBlock()) return fail(ModbusStatus::ConnectionLost, "Conexão perdida ao enviar");
        const Wait w = wait(true, deadline);
        if (w == Wait::Timeout) return fail(ModbusStatus::Timeout, "Tempo esgotado ao enviar");
        if (w == Wait::Failed) return fail(ModbusStatus::ConnectionLost, "Conexão perdida ao enviar");
    }
    return ModbusStatus::Ok;
}

ModbusStatus ModbusClient::receiveAll(uint8_t* data, size_t size, Clock::time_point deadline) {
    size_t done = 0;
    while (done < size) {
        const Wait w = wait(false, deadline);
        if (w == Wait::Timeout) return fail(ModbusStatus::Timeout, "O medidor não respondeu no prazo");
        if (w == Wait::Failed) return fail(ModbusStatus::ConnectionLost, "Conexão perdida");
        const auto n = ::recv(native(m_socket), reinterpret_cast<char*>(data + done),
                              static_cast<int>(size - done), 0);
        if (n > 0) {
            done += static_cast<size_t>(n);
            continue;
        }
        if (n == 0) return fail(ModbusStatus::ConnectionLost, "O medidor encerrou a conexão");
        if (!wouldBlock()) return fail(ModbusStatus::ConnectionLost, "Conexão perdida");
    }
    return ModbusStatus::Ok;
}

ModbusStatus ModbusClient::readRegisters(uint8_t function, uint8_t unit, uint16_t start,
                                         uint16_t count, std::vector<uint8_t>& data) {
    if (!isConnected()) return fail(ModbusStatus::ConnectionLost, "Não conectado");

    const auto deadline = Clock::now() + std::chrono::milliseconds(m_timeoutMs);
    const uint16_t id = ++m_transaction;
    const auto hi = [](uint16_t v) { return static_cast<uint8_t>(v >> 8); };
    const auto lo = [](uint16_t v) { return static_cast<uint8_t>(v & 0xFF); };
    const std::array<uint8_t, 12> request{
        hi(id), lo(id), 0, 0, 0, 6, unit, function, hi(start), lo(start), hi(count), lo(count)};
    if (auto st = sendAll(request.data(), request.size(), deadline); st != ModbusStatus::Ok) return st;

    // Lê o cabeçalho primeiro e usa o tamanho informado nele: a resposta de exceção
    // é mais curta que a normal, e esperar pelo tamanho normal viraria timeout.
    std::array<uint8_t, 7> header{};
    if (auto st = receiveAll(header.data(), header.size(), deadline); st != ModbusStatus::Ok) return st;
    const auto word = [&](size_t i) { return static_cast<uint16_t>((header[i] << 8) | header[i + 1]); };
    const size_t length = word(4); // unit ID + PDU
    if (word(2) != 0 || length < 3 || length > 254)
        return fail(ModbusStatus::ProtocolError, "Resposta não é Modbus TCP");
    if (word(0) != id)
        return fail(ModbusStatus::ProtocolError, "Resposta fora de sequência");

    std::vector<uint8_t> pdu(length - 1);
    if (auto st = receiveAll(pdu.data(), pdu.size(), deadline); st != ModbusStatus::Ok) return st;

    if (pdu[0] == (function | 0x80)) return fail(ModbusStatus::Exception, exceptionMessage(pdu[1]));
    const size_t bytes = static_cast<size_t>(count) * 2;
    if (pdu[0] != function || pdu[1] != bytes || pdu.size() != bytes + 2)
        return fail(ModbusStatus::ProtocolError, "Resposta Modbus inesperada");

    data.assign(pdu.begin() + 2, pdu.end());
    m_error.clear();
    return ModbusStatus::Ok;
}

} // namespace fasor
