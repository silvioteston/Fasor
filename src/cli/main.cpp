// Lê um medidor pela linha de comando, para testar comunicação e mapas sem a interface.

#include "medidor/MeterReader.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <thread>

#ifdef _WIN32
    #include <windows.h>
#endif

using namespace fasor;

namespace {

constexpr const char* kUsage =
    "Uso: fasor-cli --mapa ARQUIVO --host IP [opções]\n"
    "  --porta N       porta TCP (padrão: a do mapa)\n"
    "  --unit N        unit ID (padrão: o do mapa)\n"
    "  --rtc X         relação do TC, se o medidor não tiver uma programada (padrão: 1)\n"
    "  --rtp X         relação do TP, idem (padrão: 1)\n"
    "  --timeout N     prazo de resposta em ms (padrão: o do mapa)\n"
    "  --leituras N    quantidade de leituras; 0 = sem fim (padrão: 1)\n"
    "  --intervalo X   segundos entre leituras (padrão: 1)\n"
    "  --csv           saída id;valor, para scripts\n"
    "Retorno: 0 = ok, 1 = uso ou mapa inválido, 2 = falha de comunicação\n";

double number(const std::string& option, const char* text, double min, double max) {
    double value = 0;
    const char* end = text + std::strlen(text);
    const auto [ptr, ec] = std::from_chars(text, end, value);
    if (ec != std::errc() || ptr != end || !(value >= min && value <= max))
        throw std::runtime_error("Valor inválido para " + option + ": " + text);
    return value;
}

int integer(const std::string& option, const char* text, int min, int max) {
    const double value = number(option, text, min, max);
    if (value != std::floor(value)) throw std::runtime_error("Valor inválido para " + option + ": " + text);
    return static_cast<int>(value);
}

// printf alinha por bytes; aqui a largura conta caracteres UTF-8.
std::string padded(const std::string& text, size_t width) {
    size_t chars = 0;
    for (const unsigned char c : text) chars += (c & 0xC0) != 0x80;
    return text + std::string(chars < width ? width - chars : 0, ' ');
}

void print(const RegisterMap& map, const Reading& reading, bool csv) {
    if (csv) {
        for (size_t i = 0; i < map.parameters.size(); ++i)
            std::printf("%s;%.9g\n", map.parameters[i].id.c_str(), reading.values[i]);
        return;
    }
    std::string group;
    for (size_t i = 0; i < map.parameters.size(); ++i) {
        const auto& p = map.parameters[i];
        if (p.group != group) std::printf("\n%s\n", p.group.c_str());
        group = p.group;
        if (std::isnan(reading.values[i])) std::printf("  %s %14s\n", padded(p.name, 28).c_str(), "--");
        else std::printf("  %s %14.*f %s\n", padded(p.name, 28).c_str(), p.decimals, reading.values[i], p.unit.c_str());
    }
    if (!map.usesRatios()) {
        std::printf("\nResposta em %d ms\n", reading.responseMs);
        return;
    }
    const auto origin = [](const TransformerRatio& r) { return r.fromDevice() ? "medidor" : "informada"; };
    std::printf("\nRTC %s (%s), RTP %s (%s)", reading.rtc.text.c_str(), origin(reading.rtc), reading.rtp.text.c_str(), origin(reading.rtp));
    std::printf("\nResposta em %d ms\n", reading.responseMs);
}

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    try {
        std::string mapFile;
        MeterConnection connection;
        int port = 0, unit = -1, timeoutMs = 0, readings = 1;
        double interval = 1.0;
        bool csv = false;
        for (int i = 1; i < argc; ++i) {
            const std::string option = argv[i];
            if (option == "--csv") { csv = true; continue; }
            if (option == "--ajuda" || option == "--help") { std::fputs(kUsage, stdout); return 0; }
            if (i + 1 >= argc) throw std::runtime_error("Falta o valor de " + option);
            const char* value = argv[++i];
            if (option == "--mapa") mapFile = value;
            else if (option == "--host") connection.host = value;
            else if (option == "--porta") port = integer(option, value, 1, 65535);
            else if (option == "--unit") unit = integer(option, value, 0, 255);
            else if (option == "--timeout") timeoutMs = integer(option, value, 50, 60000);
            else if (option == "--rtc") connection.rtc = number(option, value, 1e-6, 1e6);
            else if (option == "--rtp") connection.rtp = number(option, value, 1e-6, 1e6);
            else if (option == "--leituras") readings = integer(option, value, 0, 1000000000);
            else if (option == "--intervalo") interval = number(option, value, 0, 86400);
            else throw std::runtime_error("Opção desconhecida: " + option);
        }
        if (mapFile.empty() || connection.host.empty()) {
            std::fputs(kUsage, stderr);
            return 1;
        }

        const auto map = std::make_shared<const RegisterMap>(RegisterMap::load(mapFile));
        connection.port = port ? static_cast<uint16_t>(port) : map->port;
        connection.unit = static_cast<uint8_t>(unit >= 0 ? unit : map->unit);
        connection.timeoutMs = timeoutMs ? timeoutMs : map->timeoutMs;
        MeterReader reader(map, connection);

        bool failed = false;
        std::string lastWarning;
        for (int n = 0; readings == 0 || n < readings; ++n) {
            if (n > 0) std::this_thread::sleep_for(std::chrono::duration<double>(interval));
            Reading reading;
            if (reader.read(reading) == ModbusStatus::Ok) {
                print(*map, reading, csv);
                if (const auto warning = ratioWarning(reading.rtc, reading.rtp); !warning.empty() && warning != lastWarning)
                    std::fprintf(stderr, "Aviso: %s\n", (lastWarning = warning).c_str());
            } else {
                failed = true;
                std::fprintf(stderr, "%s\n", reader.lastError().c_str());
            }
            std::fflush(stdout);
        }
        return failed ? 2 : 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
