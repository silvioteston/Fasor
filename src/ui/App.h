// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "app/MeterService.h"
#include "ui/TimePlot.h"

#include <array>
#include <chrono>
#include <map>
#include <memory>
#include <string>
#include <utility>

namespace fasor::ui {

// Telas do Fasor. Desenha um quadro por chamada de frame().
class App {
public:
    explicit App(const std::filesystem::path& dir);

    void frame();
    void background(); // no lugar de frame(), com a janela minimizada
    bool wantsExit() const { return m_exit; }
    bool takeAttention() { return std::exchange(m_attention, false); } // há um alerta novo: chamar a atenção na barra de tarefas
    void requestExit(); // pergunta antes, se houver um datalog gravando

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

    // Aba Histórico: o período e os dados dele, relidos do banco quando algo muda
    struct History {
        int meterId = 0;
        int revision = -1;
        int days = 1;              // 1, 7 ou 30
        std::chrono::local_days last{}; // último dia mostrado
        int quantity = 0;
        std::vector<MemoryInterval> intervals;
        MemoryRange range;
        std::string error;
        bool loaded = false;
        bool fit = true;           // volta o gráfico ao período inteiro
    };

    // Tela Datalog: a lista de sessões, ou uma delas com o gráfico
    struct DatalogView {
        bool visible = false;
        int revision = -1;
        std::vector<DatalogSession> sessions;
        std::string error;
        int session = 0; // 0 = lista
        size_t meter = 0;
        std::string quantity; // nome do conjunto: vale para todos os medidores
        int phase = -1;       // -1 = todas
        std::chrono::seconds step{0}; // 0 = automático
        // Calculado quando algo acima muda
        bool loaded = false, fit = true;
        std::chrono::seconds shownStep{0};
        TimePlotData plot;
        std::string summary, gaps;
    };

    struct DatalogForm {
        bool opening = false;
        std::string name;
        std::map<int, bool> meters;
        int window = 60, reading = 1, duration = 0; // segundos; duration 0 = até parar
        std::string error;
    };

    // Aba Gráficos: a última hora, ao vivo
    struct LiveChart {
        int meterId = 0;
        std::string quantity;
        int phase = -1; // -1 = todas
        int minutes = 5;
        bool fit = true;
    };

    // Tela Alertas
    struct AlertsView {
        bool visible = false;
        int revision = -1;
        std::vector<StoredVoltageEvent> events;
        std::string error;
    };

    void drawHeader();
    void drawList();
    void drawPending();
    void drawDetail(const Meter& meter);
    void drawLive(const Meter& meter, const MeterSnapshot& snapshot);
    void drawLiveChart(const Meter& meter, const MeterSnapshot& snapshot);
    void drawConsumption(const Meter& meter);
    void drawHistory(const Meter& meter);
    void drawForm();
    void drawRemoval(const Meter& meter);
    void drawClosingForm();
    void refreshDatalog();
    void drawDatalog();
    void drawDatalogList();
    void drawDatalogSession(const DatalogSession& session);
    void loadDatalog(const DatalogSession& session);
    void drawDatalogForm();
    void drawAlerts();
    void checkAlarm();
    // A opção de mostrar as faixas do PRODIST, ao lado da unidade do gráfico. limits vazio = não é uma tensão.
    void limitsToggle(TimePlotData& plot, const std::optional<VoltageLimits>& limits);
    void drawExit();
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
    History m_history;
    LiveChart m_chart;
    DatalogView m_datalog;
    DatalogForm m_datalogForm;
    AlertsView m_alerts;
    std::optional<bool> m_showLimits; // vazio até ser lida do banco
    bool m_attention = false;
    bool m_askExit = false;
    ClosingForm m_closing;
    std::string m_removalError;
    int m_year = 0;    // ano do gráfico de consumo
    std::string m_reportError;
    int m_energy = 0;  // índice em kEnergies
    // "Registrar pendentes" espera, até esta hora, a leitura nova de quem tem intervalo longo
    std::optional<std::chrono::steady_clock::time_point> m_batchUntil;
    std::string m_batchMessage;
    bool m_batchFailed = false;
    std::string m_monitorError; // ao ativar ou desativar medidores
    bool m_exit = false;
};

} // namespace fasor::ui
