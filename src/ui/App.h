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

    // Registro da leitura mensal de um medidor
    struct ClosingForm {
        int meterId = 0;
        int year = 0, month = 0;
        bool manual = false;
        bool existing = false; // aberto a partir de uma leitura já registrada
        std::string date;
        std::string factor;
        std::string knownFactor; // o sugerido; se for mudado, vira digitado
        FactorSource factorSource = FactorSource::Registry;
        std::array<std::string, kEnergies.size()> raw, lastOld, firstNew;
        bool restarted = false;
        std::string note;
        std::string error;
        bool confirmErase = false;
        bool opening = false;
    };

    void drawNavigation();
    void drawList();
    void drawReminder();
    void drawMonthly();
    void drawDetail(const Meter& meter);
    void drawLive(const Meter& meter, const MeterSnapshot& snapshot);
    void drawConsumption(const Meter& meter);
    void drawForm();
    void drawRemoval(const Meter& meter);
    void drawClosingForm();
    void drawFatal();
    void drawAbout();

    void openForm(const Meter* meter);
    // Relê o CSV do medidor: ponteiros e referências para as leituras dele deixam de valer.
    void openClosing(const Meter& meter, const Month& month);

    std::unique_ptr<MeterService> m_service; // nulo se o fasor.yaml é inválido
    std::string m_fatal;
    std::filesystem::path m_dir;
    bool m_openAbout = false;
    bool m_aboutCopied = false;
    bool m_monthly = false; // tela de fechamento mensal, em vez da lista
    int m_selected = 0;     // medidor em detalhe; 0 = lista ou fechamento
    bool m_showConsumption = false; // abre o detalhe já na aba Consumo
    Form m_form;
    ClosingForm m_closing;
    std::string m_removalError;
    int m_year = 0;    // ano do gráfico de consumo
    std::string m_reportError;
    int m_energy = 0;  // índice em kEnergies
    Month m_month;     // mês da tela de fechamento
    std::string m_monthlyMessage;
    bool m_monthlyFailed = false;
    bool m_exit = false;
};

} // namespace fasor::ui
