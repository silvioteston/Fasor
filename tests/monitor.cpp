// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

// Auxiliar do test_simulador.py: imprime as mudanças de estado de um MeterWorker.
//   fasor-monitor MAPA PORTA INTERVALO_MS DURACAO_S [IDADE_MAXIMA_MS]

//   fasor-monitor historico PORTA DIAS: baixa o histórico da memória de massa e imprime um resumo.

#include "cck/MemoryDownload.h"
#include "medidor/MeterWorker.h"

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace fasor;

static int history(uint16_t port, int days) {
    const auto now = std::chrono::floor<std::chrono::seconds>(toLocal(std::chrono::system_clock::now()));
    MemoryDownload download("127.0.0.1", port, 1, now - std::chrono::days(days), MemoryDownload::Purpose::History);
    std::vector<MemoryInterval> all;
    for (bool running = true; running; std::this_thread::sleep_for(std::chrono::milliseconds(20))) {
        running = download.status().running;
        const auto ready = download.takeDays();
        all.insert(all.end(), ready.begin(), ready.end());
    }
    if (download.status().failed) std::printf("falha: %s\n", download.status().message.c_str());
    int missing = 0, broken = 0;
    for (size_t i = 0; i < all.size(); ++i) {
        missing += all[i].missing();
        broken += i && all[i].start - all[i - 1].start != MassMemory::kStep;
    }
    std::printf("intervalos %zu, sem registro %d, saltos %d\n", all.size(), missing, broken);
    if (!all.empty())
        for (size_t v = 0; v < kMemoryValues.size(); ++v) std::printf("%s %.2f\n", kMemoryValues[v].column, all.front().values[v]);
    return download.status().failed ? 2 : 0;
}

int main(int argc, char** argv) {
    if (argc == 4 && std::string(argv[1]) == "historico") return history(static_cast<uint16_t>(std::atoi(argv[2])), std::atoi(argv[3]));
    if (argc != 5 && argc != 6) return 1;
    const auto map = std::make_shared<const RegisterMap>(RegisterMap::load(argv[1]));
    MeterConnection connection;
    connection.host = "127.0.0.1";
    connection.port = static_cast<uint16_t>(std::atoi(argv[2]));
    connection.timeoutMs = 300;
    MeterWorker worker(map, connection, std::chrono::milliseconds(std::atoi(argv[3])));

    const char* names[] = {"conectando", "online", "offline", "erro"};
    int previous = -1, readings = 0;
    std::chrono::steady_clock::time_point last;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(std::atoi(argv[4]));
    while (std::chrono::steady_clock::now() < end) {
        if (argc == 6) worker.keepFresh(std::chrono::milliseconds(std::atoi(argv[5])));
        const auto s = worker.snapshot();
        if (static_cast<int>(s.state) != previous) {
            previous = static_cast<int>(s.state);
            std::printf("%s\n", names[previous]);
            std::fflush(stdout);
        }
        if (s.last && s.lastAt != last) { last = s.lastAt; ++readings; }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::printf("leituras %d\n", readings);
}
