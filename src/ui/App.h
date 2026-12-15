#pragma once

#include "app/MeterService.h"

#include <array>
#include <map>
#include <memory>
#include <string>

namespace fasor::ui {

// Telas do Fasor. Desenha um quadro por chamada de frame().
class App {
public:
    explicit App(const std::filesystem::path& dir);

    void frame();
    bool wantsExit() const { return m_exit; }

private:
    struct Form {
        int id = 0; // 0 = novo
        MeterConfig config;
        std::map<std::string, std::string> errors;
        bool opening = false;
    };

    // Registro ou correção de uma leitura
    struct ClosingForm {
        int meterId = 0;
        int readingId = 0; // 0 = leitura nova
        ReadingKind kind = ReadingKind::Normal;
        int year = 0, month = 0;
        ReadingOrigin origin = ReadingOrigin::Modbus;
        std::string date;
        std::string memoryDate; // instante pedido à memória de massa
        std::string factor;
        std::string knownFactor; // o sugerido; se for mudado, vira digitado
        FactorSource factorSource = FactorSource::Registry;
        std::array<std::string, kEnergies.size()> raw, lastOld, firstNew;
        bool restarted = false;
        std::string note;
        std::string error;
        bool confirmErase = false;
        std::vector<ClosingChange> changes; // versões anteriores desta leitura
        bool opening = false;
    };

    void drawHeader();
    void drawList();
    void drawPending();
    void drawDetail(const Meter& meter);
    void drawLive(const Meter& meter, const MeterSnapshot& snapshot);
    void drawConsumption(const Meter& meter);
    void drawForm();
    void drawRemoval(const Meter& meter);
    void drawClosingForm();
    void drawFatal();
    void drawAbout();

    void openForm(const Meter* meter);
    void openClosing(const Meter& meter, const Closing* existing); // nulo = leitura nova

    std::unique_ptr<MeterService> m_service; // nulo se o banco não abriu
    std::string m_fatal;
    std::filesystem::path m_dir;
    bool m_openAbout = false;
    bool m_aboutCopied = false;
    int m_selected = 0;     // medidor em detalhe; 0 = lista
    bool m_showConsumption = false; // abre o detalhe já na aba Consumo
    Form m_form;
    ClosingForm m_closing;
    std::string m_removalError;
    int m_year = 0;    // ano do gráfico de consumo
    std::string m_reportError;
    int m_energy = 0;  // índice em kEnergies
    // "Registrar pendentes" espera, até esta hora, a leitura nova de quem tem intervalo longo
    std::optional<std::chrono::steady_clock::time_point> m_batchUntil;
    std::string m_batchMessage;
    bool m_batchFailed = false;
    bool m_exit = false;
};

} // namespace fasor::ui
