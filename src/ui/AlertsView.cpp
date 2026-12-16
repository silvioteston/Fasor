// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

// Tela Alertas: as ocorrências de tensão fora das faixas do PRODIST, de todos os medidores

#include "app/Alarm.h"
#include "app/Format.h"
#include "app/Paths.h"
#include "ui/App.h"
#include "ui/Theme.h"

#include <algorithm>

namespace fasor::ui {

namespace {

constexpr int kShown = 500;
constexpr const char* kSound = "som_alerta";
constexpr const char* kLimits = "faixas_prodist";

std::string lasting(std::chrono::seconds s) {
    const auto n = s.count();
    if (n < 60) return std::to_string(n) + " s";
    if (n < 3600) return std::to_string(n / 60) + " min";
    if (n < 86400) return std::to_string(n / 3600) + " h " + std::to_string(n / 60 % 60) + " min";
    return std::to_string(n / 86400) + " d " + std::to_string(n / 3600 % 24) + " h";
}

std::string volts(double v) { return formatNumber(v, 0); }

} // namespace

void App::checkAlarm() {
    if (!m_service->takeAlarm()) return;
    m_attention = true;
    if (m_service->preference(kSound, false)) playAlarm();
}

void App::limitsToggle(TimePlotData& plot, const std::optional<VoltageLimits>& limits) {
    plot.limits.reset();
    if (!limits) return;
    if (!m_showLimits) m_showLimits = m_service->preference(kLimits, true);
    ImGui::SameLine(0, px(20));
    if (ImGui::Checkbox("Faixas do PRODIST", &*m_showLimits)) m_service->setPreference(kLimits, *m_showLimits);
    if (!*m_showLimits) return;
    plot.limits = limits;
    ImGui::SameLine(0, px(16));
    const auto& l = *limits;
    std::string text = "Adequada: " + volts(l.adequateLow) + " a " + volts(l.adequateHigh) + " V. Precária (amarelo): até " + volts(l.criticalLow) + " V";
    if (l.criticalHigh > l.adequateHigh) text += " ou " + volts(l.criticalHigh) + " V";
    mutedText((text + ". Crítica (vermelho): além disso.").c_str());
}

void App::drawAlerts() {
    auto& v = m_alerts;
    if (v.revision != m_service->voltageRevision()) {
        v.revision = m_service->voltageRevision();
        try {
            v.events = m_service->voltageEvents(kShown);
            v.error.clear();
        } catch (const std::exception& e) {
            v.error = e.what();
        }
    }

    bool back = button("Voltar");
    const char* exportLabel = "Exportar CSV";
    ImGui::SameLine(ImGui::GetContentRegionMax().x - buttonWidth(exportLabel));
    ImGui::BeginDisabled(v.events.empty());
    if (button(exportLabel)) {
        std::filesystem::path file;
        v.error = m_service->exportVoltageEvents(file);
        if (v.error.empty()) openFolder(file.parent_path());
    }
    ImGui::EndDisabled();
    if (escapePressed()) back = true;

    ImGui::Spacing();
    title("Alertas de tensão");
    ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
    ImGui::TextWrapped("Tensões fora da faixa adequada do PRODIST por 5 segundos ou mais, com o Fasor aberto. É um aviso, e não um laudo: os "
                       "indicadores da norma usam 1.008 médias de 10 minutos.");
    ImGui::PopStyleColor();
    ImGui::Spacing();
    bool sound = m_service->preference(kSound, false);
    if (ImGui::Checkbox("Tocar um som quando surgir um alerta", &sound)) {
        m_service->setPreference(kSound, sound);
        if (sound) playAlarm(); // para conhecer o som
    }
    for (const auto& error : {v.error, m_service->voltageError()})
        if (!error.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, color::bad);
            ImGui::TextWrapped("%s.", error.c_str());
            ImGui::PopStyleColor();
        }
    ImGui::Spacing();

    if (v.events.empty()) {
        ImGui::TextUnformatted("Nenhuma ocorrência registrada.");
    } else if (ImGui::BeginTable("alertas", 7, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY | ImGuiTableFlags_PadOuterX)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Medidor", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("Local", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Tensão", ImGuiTableColumnFlags_WidthFixed, px(60));
        ImGui::TableSetupColumn("Faixa", ImGuiTableColumnFlags_WidthFixed, px(130));
        ImGui::TableSetupColumn("Chegou a", ImGuiTableColumnFlags_WidthFixed, px(90));
        ImGui::TableSetupColumn("Início", ImGuiTableColumnFlags_WidthFixed, px(150));
        ImGui::TableSetupColumn("Duração", ImGuiTableColumnFlags_WidthFixed, px(190));
        ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
        for (int i = 0; i < 7; ++i) {
            ImGui::TableSetColumnIndex(i);
            ImGui::TextUnformatted(ImGui::TableGetColumnName(i));
        }
        ImGui::PopStyleColor();

        const auto now = toLocal(std::chrono::system_clock::now());
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(v.events.size()));
        while (clipper.Step())
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                const auto& o = v.events[static_cast<size_t>(i)];
                const Meter* meter = m_service->find(o.meter);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushID(i);
                if (ImGui::Selectable("##abrir", false, ImGuiSelectableFlags_SpanAllColumns) && meter) {
                    m_selected = o.meter;
                    v.visible = false;
                }
                ImGui::PopID();
                ImGui::SameLine(0, 0);
                ImGui::TextUnformatted(o.name.c_str());
                ImGui::TableNextColumn();
                mutedText((o.campus + (o.campus.empty() || o.location.empty() ? "" : ", ") + o.location).c_str());
                ImGui::TableNextColumn();
                const char phase[] = {static_cast<char>('A' + o.event.phase), 0};
                ImGui::TextUnformatted(phase);
                ImGui::TableNextColumn();
                ImGui::PushStyleColor(ImGuiCol_Text, bandColor(o.event.worst));
                ImGui::TextUnformatted((std::string(o.event.worst == VoltageBand::Critical ? "Crítica" : "Precária") + (o.event.high ? ", acima" : ", abaixo")).c_str());
                ImGui::PopStyleColor();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted((formatNumber(o.event.extreme, 1) + " V").c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(formatDateTime(o.event.start).substr(0, 16).c_str());
                ImGui::TableNextColumn();
                const auto duration = lasting(o.event.last - o.event.start);
                if (!o.event.open) {
                    ImGui::TextUnformatted(duration.c_str());
                } else if (meter && meter->snapshot().state == MeterState::Online) {
                    ImGui::TextUnformatted(("Em andamento há " + lasting(std::max(now - o.event.start, std::chrono::seconds(0)))).c_str());
                } else {
                    ImGui::TextUnformatted((duration + ", e sem leitura").c_str());
                }
            }
        ImGui::EndTable();
    }
    if (back) v.visible = false;
}

} // namespace fasor::ui
