// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "datalog/DatalogStore.h"
#include "medidor/MeterReader.h"

#include <condition_variable>
#include <thread>

namespace fasor {

// Junta as leituras de um medidor em janelas alinhadas ao relógio
class WindowBuilder {
public:
    WindowBuilder(std::chrono::seconds window, DatalogMeter meter) : m_window(window), m_meter(std::move(meter)), m_stats(m_meter.series.size()) {}

    // Uma leitura de outra janela entrega antes a que estava aberta, em out.
    void add(const RegisterMap& map, const std::vector<double>& values, LocalTime at, std::vector<SeriesWindow>& out);
    void close(std::vector<SeriesWindow>& out);
    // Fecha a janela que já acabou há uns segundos, mesmo sem leitura nova.
    void closeEnded(LocalTime now, std::vector<SeriesWindow>& out);
    const DatalogMeter& meter() const { return m_meter; }

private:
    std::chrono::seconds m_window;
    DatalogMeter m_meter;
    std::optional<LocalTime> m_start;
    std::vector<WindowStats> m_stats; // na ordem de m_meter.series
};

// O que se grava de um medidor: tudo, menos os dados do equipamento. Sem ids.
std::vector<DatalogSeries> seriesOf(const RegisterMap& map);

struct DatalogPlan {
    std::string name;
    std::chrono::seconds window{60}, reading{1};
    std::chrono::seconds duration{0}; // 0 = até parar
    struct Target {
        int meter = 0;
        std::string name;
        std::shared_ptr<const RegisterMap> map;
    };
    std::vector<Target> targets;
};

// Grava as sessões em uma thread própria, mesmo com a janela minimizada. As que estavam gravando quando o programa
// fechou continuam ao abrir. Os métodos podem ser chamados de qualquer thread; os que leem ou gravam lançam
// std::runtime_error.
class Datalog {
public:
    explicit Datalog(const std::filesystem::path& file);
    ~Datalog();

    void add(int meter, const RegisterMap& map, const Reading& reading);

    int start(const DatalogPlan& plan);
    void stop(int session);
    void erase(int session);
    std::vector<DatalogSession> sessions() { return m_store.sessions(); }

    bool recording() const;
    bool recording(int meter) const;
    // O menor intervalo de leitura pedido pelas sessões deste medidor
    std::optional<std::chrono::seconds> interval(int meter) const;
    int revision() const; // muda quando algo é gravado
    std::string error() const; // falha ao gravar; tenta de novo sozinho

    // As janelas de uma grandeza, juntadas em outras de step. No fator de potência, a média é a das potências, e não
    // a média dos fatores.
    std::vector<Window> windows(const DatalogMeter& meter, const DatalogSeries& series, std::chrono::seconds step);

private:
    struct Channel {
        int session = 0;
        std::optional<LocalTime> end;
        std::chrono::seconds reading;
        WindowBuilder builder;
    };
    void open(const DatalogSession& session);
    void finish(int session, LocalTime end); // com m_mutex
    void run(std::stop_token stop);
    void write();

    DatalogStore m_store;
    mutable std::mutex m_mutex; // nunca fica preso durante uma gravação
    std::mutex m_writing;
    std::condition_variable_any m_wake;
    std::vector<Channel> m_channels;
    std::vector<SeriesWindow> m_pending;
    std::vector<std::pair<int, LocalTime>> m_finished;
    std::string m_error;
    int m_revision = 0;
    std::jthread m_thread; // por último
};

} // namespace fasor
