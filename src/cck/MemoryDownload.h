// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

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
    enum class Purpose {
        Reading, // só o necessário para calcular uma leitura; termina com result
        History, // todas as grandezas, entregues por dia em takeDays, a partir do primeiro que o medidor tiver
    };
    // Do começo do dia de from, no relógio do medidor, até agora.
    MemoryDownload(std::string host, uint16_t port, uint8_t address, LocalTime from, Purpose purpose = Purpose::Reading);

    struct Status {
        bool running = true;
        int done = 0, total = 0; // dias
        bool failed = false;
        std::string message;     // andamento, ou o motivo da falha
        std::optional<MassMemory> result;
    };
    Status status() const;
    std::vector<MemoryInterval> takeDays(); // os dias prontos desde a última chamada

    // Como no MeterWorker: pedir a parada e só destruir depois de finished(), para não travar a interface.
    void stop() { m_thread.request_stop(); }
    bool finished() const { return m_finished; }

private:
    void run(std::stop_token stop, LocalTime from);
    // Acrescenta os intervalos do dia de from até until, com as primeiras count grandezas.
    bool readDay(std::stop_token stop, LocalTime from, LocalTime until, size_t count, std::vector<MemoryInterval>& intervals);
    // Repete o pedido, reconectando: o medidor às vezes derruba a conexão, e recusa outra por uns 10 s.
    template <class Request> bool ask(std::stop_token stop, Request request);
    bool readNow(std::stop_token stop, MassMemory& memory);
    void fail(std::string message);
    void progress(int done, int total, std::string message);

    std::string m_host;
    uint16_t m_port;
    CckClient m_client;
    Purpose m_purpose;
    mutable std::mutex m_mutex;
    std::condition_variable_any m_wake;
    Status m_status;
    std::vector<MemoryInterval> m_days;
    std::atomic<bool> m_finished = false;
    std::jthread m_thread; // por último: para antes de os outros membros serem destruídos
};

} // namespace fasor
