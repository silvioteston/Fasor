#pragma once

#include "cck/CckClient.h"
#include "cck/MassMemory.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

namespace fasor {

// Baixa a memória de massa de um medidor CCK em sua própria thread. Enquanto isso, não ler o mesmo medidor por
// Modbus: ele se confunde, e responde com erro ou fora do formato.
class MemoryDownload {
public:
    // Do começo do dia de from, no relógio do medidor, até agora.
    MemoryDownload(std::string host, uint16_t port, uint8_t address, LocalTime from);

    struct Status {
        bool running = true;
        int done = 0, total = 0; // dias
        std::string message;     // andamento; se terminou sem result, o motivo
        std::optional<MassMemory> result;
    };
    Status status() const;

    // Como no MeterWorker: pedir a parada e só destruir depois de finished(), para não travar a interface.
    void stop() { m_thread.request_stop(); }
    bool finished() const { return m_finished; }

private:
    void run(std::stop_token stop, LocalTime from);
    // Repete o pedido, reconectando: o medidor às vezes derruba a conexão, e recusa outra por uns 10 s.
    template <class Request> bool ask(std::stop_token stop, Request request);
    bool readNow(std::stop_token stop, MassMemory& memory);
    void fail(std::string message);
    void progress(int done, int total, std::string message);

    std::string m_host;
    uint16_t m_port;
    CckClient m_client;
    mutable std::mutex m_mutex;
    std::condition_variable_any m_wake;
    Status m_status;
    std::atomic<bool> m_finished = false;
    std::jthread m_thread; // por último: para antes de os outros membros serem destruídos
};

} // namespace fasor
