// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

// Aba "Histórico" do medidor: a memória de massa já baixada, em gráficos

#include "app/Format.h"
#include "app/Paths.h"
#include "ui/App.h"
#include "ui/Theme.h"
#include "ui/TimePlot.h"

#include <cmath>
#include <utility>

namespace fasor::ui {

namespace {

using std::chrono::days;

struct Choice {
    const char* name;
    std::vector<MemoryValue> values;
    const char* unit;
    int decimals;
    bool fromZero;
    std::chrono::minutes step = MassMemory::kStep;
};

const std::vector<Choice>& choices() {
    using V = MemoryValue;
    static const std::vector<Choice> all{
        {"Consumo", {V::Energy}, "kWh", 2, true},
        {"Demanda de 15 min", {V::Energy}, "kW", 2, true, kDemandWindow},
        {"Tensões", {V::VoltageA, V::VoltageB, V::VoltageC}, "V", 1, false},
        {"Correntes", {V::CurrentA, V::CurrentB, V::CurrentC}, "A", 2, true},
        {"DHT de tensão", {V::ThdVoltageA, V::ThdVoltageB, V::ThdVoltageC}, "%", 2, true},
        {"DHT de corrente", {V::ThdCurrentA, V::ThdCurrentB, V::ThdCurrentC}, "%", 2, true},
    };
    return all;
}

constexpr const char* kPhases[] = {"Fase A", "Fase B", "Fase C"};

void wrapped(const ImVec4& ink, const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ink);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

std::string when(LocalTime at) { return formatDate(at).substr(0, 5) + " às " + formatDateTime(at).substr(11, 5); }

std::string duration(size_t minutes) {
    const auto hours = minutes / 60, rest = minutes % 60;
    return hours ? std::to_string(hours) + " h" + (rest ? " " + std::to_string(rest) + " min" : "") : std::to_string(rest) + " min";
}

} // namespace

void App::drawHistory(const Meter& meter) {
    auto& h = m_history;
    if (h.meterId != meter.id) {
        h = {};
        h.meterId = meter.id;
    }
    const auto status = m_service->historyStatus(meter.id);
    if (h.revision != m_service->historyRevision()) {
        const bool following = !h.range.last || h.last == std::chrono::floor<days>(*h.range.last); // no fim: segue o que chega
        h.revision = m_service->historyRevision();
        h.loaded = false;
        try {
            h.range = m_service->memoryRange(meter.id);
            h.error.clear();
        } catch (const std::exception& e) {
            h.error = e.what();
        }
        if (h.range.last && following) {
            h.last = std::chrono::floor<days>(*h.range.last);
            h.fit = true;
        }
    }

    // Baixar
    if (status.running) {
        if (button("Parar")) m_service->stopHistory();
        ImGui::SameLine();
        ImGui::ProgressBar(status.progress, {px(160), 0}, "");
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        mutedText(status.message.c_str());
    } else {
        const bool online = meter.snapshot().state == MeterState::Online;
        ImGui::BeginDisabled(!online || status.busy);
        if (button(h.range.lastComplete ? "Atualizar do medidor" : "Baixar do medidor", ButtonKind::Primary)) h.error = m_service->startHistory(meter.id);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        if (auto* log = m_service->datalog(); log && log->recording(meter.id)) mutedText("Este medidor está em um datalog: baixar deixa um vazio nele");
        else if (status.busy) mutedText("Aguarde: o histórico de outro medidor está sendo baixado");
        else if (!online) mutedText("O medidor precisa estar online para baixar");
        else if (h.range.first) mutedText(("No banco: de " + formatDate(*h.range.first) + " a " + formatDateTime(*h.range.last).substr(0, 16)).c_str());
    }
    if (!status.error.empty()) wrapped(color::bad, status.error + ".");
    if (!h.error.empty()) wrapped(color::bad, h.error + ".");
    if (!h.range.last) {
        ImGui::Spacing();
        ImGui::TextUnformatted("Nenhum histórico guardado.");
        mutedText("O medidor guarda os últimos 35 dias, de 5 em 5 minutos. Baixar tudo leva uns 2 minutos; depois, vem só o que faltar.");
        mutedText("O que está no banco continua disponível mesmo depois de o medidor apagar.");
        return;
    }

    // Período e grandeza
    const auto oldest = std::chrono::floor<days>(*h.range.first), newest = std::chrono::floor<days>(*h.range.last);
    const auto show = [&](std::chrono::local_days last, int length) {
        h.last = std::clamp(last, oldest, newest);
        h.days = length;
        h.loaded = false;
        h.fit = true;
    };
    if (ImGui::BeginCombo("##grandeza", choices()[static_cast<size_t>(h.quantity)].name, ImGuiComboFlags_WidthFitPreview)) {
        for (size_t i = 0; i < choices().size(); ++i)
            if (ImGui::Selectable(choices()[i].name, static_cast<int>(i) == h.quantity)) h.quantity = static_cast<int>(i);
        ImGui::EndCombo();
    }
    for (const auto& [label, length] : {std::pair("1 dia", 1), std::pair("7 dias", 7), std::pair("30 dias", 30)}) {
        ImGui::SameLine(0, length == 1 ? px(24) : px(12));
        if (ImGui::RadioButton(label, h.days == length)) show(h.last, length);
    }
    ImGui::SameLine(0, px(24));
    ImGui::BeginDisabled(h.last - days(h.days - 1) <= oldest);
    if (ImGui::ArrowButton("antes", ImGuiDir_Left)) show(h.last - days(h.days), h.days);
    ImGui::EndDisabled();
    ImGui::SameLine(0, px(8));
    ImGui::AlignTextToFramePadding();
    const auto first = h.last - days(h.days - 1);
    ImGui::TextUnformatted((h.days == 1 ? formatDate(h.last) : formatDate(first) + " a " + formatDate(h.last)).c_str());
    ImGui::SameLine(0, px(8));
    ImGui::BeginDisabled(h.last >= newest);
    if (ImGui::ArrowButton("depois", ImGuiDir_Right)) show(h.last + days(h.days), h.days);
    ImGui::EndDisabled();
    const LocalTime from = h.last - days(h.days - 1), to = h.last + days(1);
    const char* exportLabel = "Exportar CSV";
    ImGui::SameLine(ImGui::GetContentRegionMax().x - buttonWidth(exportLabel));
    if (button(exportLabel)) {
        std::filesystem::path file;
        h.error = m_service->exportMemory(meter.id, from, to, file);
        if (h.error.empty()) openFolder(file.parent_path());
    }

    if (!h.loaded) {
        h.loaded = true;
        try {
            h.intervals = m_service->memory(meter, from, to);
        } catch (const std::exception& e) {
            h.intervals.clear();
            h.error = e.what();
        }
    }

    // Resumo
    const auto& choice = choices()[static_cast<size_t>(h.quantity)];
    const bool demand = choice.step == kDemandWindow;
    const auto values = demand ? demandWindows(h.intervals) : h.intervals;
    const auto range = extremes(values, choice.values);
    const auto number = [&](double value) { return formatNumber(value, choice.decimals) + " " + choice.unit; };
    if (!range) {
        ImGui::Spacing();
        mutedText(status.running ? "Este período ainda não chegou do medidor." : h.intervals.empty() ? "Sem dados neste período." : "Esta grandeza ainda não foi baixada neste período. Clique em Atualizar do medidor.");
        return;
    }
    TimePlotData plot;
    plot.from = from;
    plot.to = to;
    plot.unit = choice.unit;
    plot.decimals = choice.decimals;
    plot.fromZero = choice.fromZero;
    plot.step = choice.step;
    std::string summary;
    if (h.quantity == 0) {
        plot.barStep = h.days == 1 ? std::chrono::seconds(std::chrono::hours(1)) : std::chrono::seconds(days(1));
        plot.series = {{"Consumo", {}, color::series[0]}};
        double total = 0;
        const EnergyBar* highest = nullptr;
        const auto bars = energyBars(h.intervals, from, to, plot.barStep);
        for (const auto& bar : bars) {
            plot.times.push_back(bar.start);
            plot.series[0].values.push_back(bar.energy);
            plot.details.push_back(bar.partial ? "Parcial: " + duration(static_cast<size_t>(bar.intervals) * 5) + " com registro" : "");
            total += bar.energy;
            if (!highest || bar.energy > highest->energy) highest = &bar;
        }
        summary = "Total: " + number(total) + ". " + (h.days == 1 ? "Maior hora: " + formatDateTime(highest->start).substr(11, 5) : "Maior dia: " + formatDate(highest->start).substr(0, 5)) +
                  ", com " + number(highest->energy) + ".";
    } else {
        const bool phases = choice.values.size() > 1;
        // Um trecho que não foi baixado também interrompe a linha.
        std::vector<MemoryInterval> points;
        for (const auto& i : values) {
            if (!points.empty() && i.start - points.back().start > choice.step) {
                MemoryInterval empty;
                empty.start = points.back().start + choice.step;
                points.push_back(empty);
            }
            points.push_back(i);
        }
        for (const auto& i : points) plot.times.push_back(i.start);
        for (size_t s = 0; s < choice.values.size(); ++s) {
            TimeSeries series{phases ? kPhases[s] : choice.name, {}, color::series[s]};
            for (const auto& i : points) series.values.push_back(i[choice.values[s]]);
            plot.series.push_back(std::move(series));
        }
        const auto point = [&](const Extremes::Point& p) { return number(p.value) + (phases ? std::string(", ") + kPhases[p.series] : "") + ", " +
                   (demand ? formatDate(p.at).substr(0, 5) + " das " + formatDateTime(p.at).substr(11, 5) + " às " + formatDateTime(p.at + choice.step).substr(11, 5) : when(p.at)); };
        summary = "Máxima: " + point(range->highest) + ".  Mínima: " + point(range->lowest) + ".  Média: " + number(range->mean) + ".";
    }
    ImGui::TextUnformatted(summary.c_str());

    size_t missing = 0;
    for (const auto& i : h.intervals) missing += std::isnan(i[MemoryValue::Energy]);
    if (missing) wrapped(color::warning, duration(missing * 5) + " sem registro no medidor neste período: sem alimentação, ou falha da memória.");

    const float hint = ImGui::GetTextLineHeightWithSpacing() + px(4);
    ImGui::AlignTextToFramePadding();
    mutedText((std::string(choice.unit) + (h.quantity ? "" : h.days == 1 ? " por hora" : " por dia")).c_str());
    limitsToggle(plot, choice.values.front() == MemoryValue::VoltageA ? limitsOf(meter.config, "v_a") : std::nullopt);
    drawTimePlot("##historico", plot, std::max(px(200), ImGui::GetContentRegionAvail().y - hint), std::exchange(h.fit, false));
    mutedText("Hora do relógio do medidor. Role para aproximar, arraste para mover e clique duas vezes para ver tudo.");
}

} // namespace fasor::ui
