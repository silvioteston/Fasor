// Auxiliar do test_simulador.py: imprime as mudanças de estado de um MeterWorker.
//   fasor-monitor MAPA PORTA INTERVALO_MS DURACAO_S [IDADE_MAXIMA_MS]

#include "medidor/MeterWorker.h"

#include <cstdio>
#include <cstdlib>

using namespace fasor;

int main(int argc, char** argv) {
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
