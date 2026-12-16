// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

// Aba "Gráficos" do medidor: as leituras da última hora, ao vivo

#include "app/Format.h"
#include "ui/App.h"
#include "ui/Quantities.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace fasor::ui {

void App::drawLiveChart(const Meter& meter, const MeterSnapshot& snapshot) {
    m_service->watch(meter.id);
    auto& v = m_chart;
    if (v.meterId != meter.id) v = {meter.id, v.quantity, -1, v.minutes, true}; // outro medidor: mantém a grandeza

    auto series = seriesOf(*meter.map);
    std::erase_if(series, [](const DatalogSeries& s) { return s.counter; }); // um acumulador só sobe: o consumo está no Histórico e no datalog
    const auto quantities = quantitiesOf(series);
    if (quantities.empty()) return;
    auto quantity = std::find_if(quantities.begin(), quantities.end(), [&](const Quantity& q) { return q.name == v.quantity; });
    if (quantity == quantities.end()) quantity = quantities.begin();
    v.quantity = quantity->name;

    if (ImGui::BeginCombo("##grandeza", v.quantity.c_str(), ImGuiComboFlags_WidthFitPreview | ImGuiComboFlags_HeightLarge)) {
        for (const auto& q : quantities)
            if (ImGui::Selectable(q.name.c_str(), q.name == v.quantity)) {
                v.quantity = q.name;
                v.phase = -1;
                quantity = std::find_if(quantities.begin(), quantities.end(), [&](const Quantity& x) { return x.name == q.name; });
            }
        ImGui::EndCombo();
    }
    auto items = quantity->items;
    if (items.size() > 1) {
        ImGui::SameLine();
        if (v.phase >= static_cast<int>(items.size())) v.phase = -1;
        const auto label = [&](int i) { return i < 0 ? std::string("Todas as fases") : items[static_cast<size_t>(i)].label; };
        if (ImGui::BeginCombo("##fase", label(v.phase).c_str(), ImGuiComboFlags_WidthFitPreview)) {
            for (int i = -1; i < static_cast<int>(items.size()); ++i)
                if (ImGui::Selectable(label(i).c_str(), i == v.phase)) v.phase = i;
            ImGui::EndCombo();
        }
        if (v.phase >= 0) items = {items[static_cast<size_t>(v.phase)]};
    }
    for (const int minutes : {1, 5, 15, 60}) {
        ImGui::SameLine(0, minutes == 1 ? px(24) : px(12));
        if (ImGui::RadioButton(minutes == 60 ? "1 h" : (std::to_string(minutes) + " min").c_str(), v.minutes == minutes)) {
            v.minutes = minutes;
            v.fit = true;
        }
    }

    const auto& first = *items[0].series;
    TimePlotData plot;
    plot.to = toLocal(std::chrono::system_clock::now());
    plot.from = plot.to - std::chrono::minutes(v.minutes);
    plot.step = std::chrono::seconds(1);
    plot.unit = first.unit;
    plot.decimals = first.decimals;
    plot.fromZero = startsAtZero(first);
    std::vector<size_t> indexes;
    for (const auto& item : items) indexes.push_back(static_cast<size_t>(meter.map->indexOf(item.series->parameter)));
    // Antes de abrir a aba, as leituras vêm no intervalo do cadastro: só um espaço bem maior é uma falha.
    auto columns = meter.recent->since(plot.from, indexes, std::max(std::chrono::seconds(5), std::chrono::seconds(meter.config.intervalS) * 5 / 2));

    double largest = 0, low = std::numeric_limits<double>::infinity(), high = -low;
    for (const auto& c : columns.values) for (const double x : c) if (!std::isnan(x)) low = std::min(low, x), high = std::max(high, x);
    if (low <= high) largest = std::max(std::fabs(low), std::fabs(high));
    if (low < 0) plot.fromZero = false;
    const double factor = scaleFor(largest, plot.unit, plot.decimals);
    const auto number = [&](double x) { return formatNumber(x * factor, plot.decimals) + (plot.unit.empty() || std::isnan(x) ? "" : " " + plot.unit); };

    // Valores de agora, ao lado da cor de cada fase
    const bool online = snapshot.state == MeterState::Online;
    ImGui::AlignTextToFramePadding();
    mutedText(online ? "Agora" : "Última leitura");
    for (size_t i = 0; i < items.size(); ++i) {
        ImGui::SameLine(0, px(18));
        if (items.size() > 1) {
            mutedText(items[i].label.c_str());
            ImGui::SameLine(0, px(6));
        }
        if (!online) ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
        ImGui::TextUnformatted(number(snapshot.last ? snapshot.last->values[indexes[i]] : std::numeric_limits<double>::quiet_NaN()).c_str());
        if (!online) ImGui::PopStyleColor();
    }
    if (low <= high) {
        ImGui::SameLine(0, px(30));
        mutedText(("No período: de " + number(low) + " a " + number(high)).c_str());
    }

    plot.times = std::move(columns.times);
    for (size_t i = 0; i < items.size(); ++i) {
        for (double& x : columns.values[i]) x *= factor;
        plot.series.push_back({items[i].label, std::move(columns.values[i]), items[i].ink});
    }
    const float hint = ImGui::GetTextLineHeightWithSpacing() + px(4);
    if (!plot.unit.empty()) {
        ImGui::AlignTextToFramePadding();
        mutedText(plot.unit.c_str());
        limitsToggle(plot, limitsOf(meter.config, items));
    }
    drawTimePlot("##aovivo", plot, std::max(px(200), ImGui::GetContentRegionAvail().y - hint), std::exchange(v.fit, false));
    mutedText("Com esta aba aberta, o medidor é lido a cada segundo. Guarda só a última hora; para gravar, use o Datalog.");
}

} // namespace fasor::ui
