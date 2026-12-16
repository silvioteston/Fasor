// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "app/Format.h"
#include "ui/App.h"
#include "ui/Theme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace fasor::ui {

namespace {

double valueOf(const Meter& meter, const MeterSnapshot& s, const char* id) {
    const int i = meter.map ? meter.map->indexOf(id) : -1;
    return i >= 0 && s.last ? s.last->values[static_cast<size_t>(i)] : std::numeric_limits<double>::quiet_NaN();
}

std::string summary(const std::vector<MeterSnapshot>& snapshots) {
    int online = 0, problems = 0, disabled = 0;
    for (const auto& s : snapshots) {
        online += s.state == MeterState::Online;
        problems += s.state == MeterState::Offline || s.state == MeterState::ModbusError;
        disabled += s.state == MeterState::Disabled;
    }
    std::string text = std::to_string(snapshots.size()) + (snapshots.size() == 1 ? " cadastrado, " : " cadastrados, ") +
                       std::to_string(online) + " online";
    if (problems) text += ", " + std::to_string(problems) + " com falha";
    if (disabled) text += ", " + std::to_string(disabled) + (disabled == 1 ? " desativado" : " desativados");
    return text;
}

std::string joined(const std::vector<std::string>& items, const char* separator) {
    std::string text;
    for (const auto& item : items) text += (text.empty() ? "" : separator) + item;
    return text;
}

LocalTime localNow() { return toLocal(std::chrono::system_clock::now()); }

// O último mês completo: o corrente ainda não tem consumo para mostrar.
Month lastMonth() { return monthOf(localNow()).plus(-1); }

} // namespace

// Leituras que faltam do último mês. Só até o dia 15: depois, uma leitura de agora não serve mais para ele.
void App::drawPending() {
    const auto month = lastMonth();
    std::vector<const Meter*> pending;
    for (const auto& m : m_service->meters()) if (m.log.pending(month)) pending.push_back(&m);

    if (pending.empty() || closingMonth(localNow()) != month) {
        m_batchUntil.reset();
    } else {
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, color::warning);
        ImGui::TextUnformatted(("Consumo de " + std::string(monthName(month.month)) + " de " + std::to_string(month.year) + ": " +
                                (pending.size() == 1 ? "falta 1 leitura" : "faltam " + std::to_string(pending.size()) + " leituras") + " de " +
                                std::to_string(m_service->meters().size()) + ".").c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::BeginDisabled(m_batchUntil.has_value());
        const auto now = std::chrono::steady_clock::now();
        if (button(m_batchUntil ? "Lendo..." : "Registrar pendentes")) {
            m_batchUntil = now + std::chrono::seconds(10);
            m_batchMessage.clear();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Lê e registra os medidores online. O que tiver alguma suspeita fica para você conferir");
        ImGui::EndDisabled();
    }

    if (m_batchUntil) {
        const auto now = std::chrono::steady_clock::now();
        const bool waiting = std::any_of(pending.begin(), pending.end(), [&](const Meter* m) {
            m->keepFresh();
            const auto s = m->snapshot();
            return s.state == MeterState::Connecting || (s.state == MeterState::Online && now - s.lastAt > kFreshAge);
        });
        if (!waiting || now >= *m_batchUntil) {
            m_batchUntil.reset();
            const auto r = m_service->registerAll(month);
            m_batchFailed = !r.review.empty() || !r.offline.empty() || !r.disabled.empty() || !r.fallback.empty();
            m_batchMessage = r.registered == 1 ? "1 leitura registrada." : std::to_string(r.registered) + " leituras registradas.";
            if (!r.fallback.empty()) m_batchMessage += "\nRegistrados com a RTC do cadastro, por não haver uma no medidor: " + joined(r.fallback, ", ") + ".";
            if (!r.offline.empty()) m_batchMessage += "\nSem resposta: " + joined(r.offline, ", ") + ".";
            if (!r.disabled.empty()) m_batchMessage += "\nCom o monitoramento desativado: " + joined(r.disabled, ", ") + ".";
            if (!r.review.empty()) m_batchMessage += "\nClique no medidor para conferir e registrar:\n  " + joined(r.review, "\n  ");
        }
    }
    if (!m_batchMessage.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, m_batchFailed ? color::warning : color::good);
        ImGui::TextWrapped("%s", m_batchMessage.c_str());
        ImGui::PopStyleColor();
    }
}

void App::drawList() {
    const auto& meters = m_service->meters();
    std::vector<MeterSnapshot> snapshots;
    for (const auto& m : meters) snapshots.push_back(m.snapshot());

    if (!meters.empty()) {
        // Marcada com todos ativos e com um traço se só parte está: clicar ativa os que faltam.
        const auto active = std::count_if(meters.begin(), meters.end(), [](const Meter& m) { return m.config.monitored; });
        int all = active == std::ssize(meters) ? 3 : active ? 1 : 0;
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0, 0}); // do tamanho das caixas da tabela
        if (ImGui::CheckboxFlags("Monitorar todos", &all, 3)) m_monitorError = m_service->setAllMonitored(all == 3);
        ImGui::PopStyleVar();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", active == std::ssize(meters) ? "Desativar todos: o Fasor fecha as conexões e para de ler" : "Ativar a leitura de todos os medidores");
        ImGui::SameLine(0, px(20));
        mutedText(summary(snapshots).c_str());
        size_t outside = 0;
        for (size_t i = 0; i < meters.size(); ++i) outside += !meters[i].voltageEvents(snapshots[i]).empty();
        if (outside) {
            ImGui::SameLine(0, px(20));
            ImGui::PushStyleColor(ImGuiCol_Text, color::warning);
            ImGui::TextUnformatted((std::to_string(outside) + " com tensão fora da faixa").c_str());
            ImGui::PopStyleColor();
        }
        if (auto* log = m_service->datalog(); log && log->recording()) {
            std::vector<std::string> names;
            for (const auto& session : m_datalog.sessions) if (!session.end) names.push_back(session.name);
            ImGui::SameLine(0, px(20));
            ImGui::PushStyleColor(ImGuiCol_Text, color::good);
            ImGui::TextUnformatted(("Datalog gravando: " + joined(names, ", ")).c_str());
            ImGui::PopStyleColor();
        }
        if (!m_monitorError.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, color::warning);
            ImGui::TextWrapped("%s.", m_monitorError.c_str());
            ImGui::PopStyleColor();
        }
        drawPending();
    }

    for (const auto* list : {&m_service->mapErrors(), &m_service->notices()})
        for (const auto& text : *list) {
            ImGui::PushStyleColor(ImGuiCol_Text, color::warning);
            ImGui::TextWrapped("%s", text.c_str());
            ImGui::PopStyleColor();
        }
    ImGui::Spacing();

    if (meters.empty()) {
        ImGui::TextUnformatted("Nenhum medidor cadastrado.");
        mutedText("Use \"Novo medidor\" para informar o IP e o modelo. A leitura começa assim que você salvar.");
        return;
    }

    const auto month = lastMonth();
    const std::string monthLabel = std::string(monthName(month.month)) + " de " + std::to_string(month.year);
    const std::string consumptionHeader = "Consumo " + std::string(monthName(month.month)).substr(0, 3) + ".";
    constexpr int kColumns = 11;
    // Na janela estreita, o nome do medidor tem preferência sobre as colunas secundárias.
    const float width = ImGui::GetContentRegionAvail().x;
    const auto from = [&](float minimum) { return width < px(minimum) ? ImGuiTableColumnFlags_Disabled : ImGuiTableColumnFlags_None; };
    if (!ImGui::BeginTable("medidores", kColumns,
                           ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY | ImGuiTableFlags_PadOuterX))
        return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("##monitorar", ImGuiTableColumnFlags_WidthFixed, ImGui::GetTextLineHeight());
    ImGui::TableSetupColumn("Medidor", ImGuiTableColumnFlags_WidthStretch, 1.2f);
    ImGui::TableSetupColumn("Local", ImGuiTableColumnFlags_WidthStretch | from(1120), 1.0f);
    ImGui::TableSetupColumn("Situação", ImGuiTableColumnFlags_WidthFixed, px(120));
    const char* numeric[] = {"Tensão A", "Tensão B", "Tensão C", "Potência", "FP", "Leitura", consumptionHeader.c_str()};
    const float widths[] = {80, 80, 80, 96, 44, 72, 112};
    for (int i = 0; i < 7; ++i)
        ImGui::TableSetupColumn(numeric[i], ImGuiTableColumnFlags_WidthFixed | (i == 4 || i == 5 ? from(1000) : 0), px(widths[i]));

    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    for (int i = 1; i < kColumns; ++i) {
        ImGui::TableSetColumnIndex(i);
        ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
        if (i < 4) ImGui::TextUnformatted(ImGui::TableGetColumnName(i));
        else rightText(ImGui::TableGetColumnName(i));
        ImGui::PopStyleColor();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Consumo de %s, em kWh", monthLabel.c_str());

    const std::string* campus = nullptr;
    const auto now = std::chrono::steady_clock::now();
    const Meter* toggled = nullptr;
    for (size_t i = 0; i < meters.size(); ++i) {
        const auto& m = meters[i];
        const auto& s = snapshots[i];
        const bool pending = m.log.pending(month);
        if (!campus || *campus != m.config.campus) {
            campus = &m.config.campus;
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(1);
            ImGui::Dummy({0, px(6)});
            ImGui::TextUnformatted(campus->empty() ? "Sem campus" : campus->c_str());
        }

        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::PushID(m.id);
        // Antes da linha clicável, para ficar com o clique. Sem margem, para não aumentar a altura da linha.
        bool monitored = m.config.monitored;
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0, 0});
        if (ImGui::Checkbox("##monitorado", &monitored)) toggled = &m;
        ImGui::PopStyleVar();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", monitored ? "Desativar o monitoramento: o Fasor fecha a conexão e para de ler este medidor" : "Ativar o monitoramento");
        ImGui::TableNextColumn();
        if (ImGui::Selectable("##abrir", false, ImGuiSelectableFlags_SpanAllColumns)) {
            m_selected = m.id;
            m_showConsumption = pending; // pendente: já vai para onde se registra
            m_batchMessage.clear();
        }
        ImGui::PopID();
        const auto polarity = m.polarityWarning(s);
        const auto voltage = m.voltageEvents(s);
        if (ImGui::IsItemHovered()) {
            auto text = !s.message.empty() ? s.message : m.voltageWarning(voltage, s);
            if (!polarity.empty() && s.message.empty()) text += (text.empty() ? "" : "\n") + polarity;
            if (!text.empty()) ImGui::SetTooltip("%s", text.c_str());
        }
        ImGui::SameLine(0, 0);
        ImGui::TextUnformatted(m.config.name.c_str());
        ImGui::TableNextColumn();
        mutedText(m.config.location.c_str());
        ImGui::TableNextColumn();
        stateLabel(s.state);

        // Valor de um medidor que caiu continua visível, apagado: é o último conhecido, não o atual.
        const bool stale = s.state != MeterState::Online;
        if (stale) ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
        for (int k = 0; k < 3; ++k) {
            ImGui::TableNextColumn();
            const double v = valueOf(m, s, std::array{"v_a", "v_b", "v_c"}[static_cast<size_t>(k)]);
            const auto event = std::find_if(voltage.begin(), voltage.end(), [&](const VoltageEvent& e) { return e.phase == k && e.now != VoltageBand::Adequate; });
            const bool out = event != voltage.end();
            if (out) ImGui::PushStyleColor(ImGuiCol_Text, bandColor(event->now));
            rightText(std::isnan(v) ? "--" : ((out ? "! " : "") + formatNumber(v, 1) + " V").c_str());
            if (out) ImGui::PopStyleColor();
        }
        ImGui::TableNextColumn();
        const double p = valueOf(m, s, "p_3f");
        if (!polarity.empty()) ImGui::PushStyleColor(ImGuiCol_Text, color::warning);
        rightText(std::isnan(p) ? "--" : ((polarity.empty() ? "" : "! ") + formatNumber(p / 1000, 2) + " kW").c_str());
        if (!polarity.empty()) ImGui::PopStyleColor();
        ImGui::TableNextColumn();
        rightText(formatNumber(valueOf(m, s, "fp_3f"), 3).c_str());
        ImGui::TableNextColumn();
        rightText(s.last ? formatAge(now - s.lastAt).c_str() : "--");
        if (stale) ImGui::PopStyleColor();

        ImGui::TableNextColumn();
        const auto total = m.log.total(month);
        const double consumption = total.consumption[kActiveEnergy];
        std::string supplied, detail;
        for (const auto* c : total.closings) {
            if (supplied.empty()) supplied = m.suppliedWarning(*c);
            detail += (detail.empty() ? "" : "\n") + formatDate(c->at) + ": " + c->status() + (c->edit ? ", editada" : "");
        }
        const bool attention = pending || total.unsure || !supplied.empty();
        ImGui::PushStyleColor(ImGuiCol_Text, attention ? color::warning : std::isnan(consumption) ? color::muted : color::text);
        rightText(pending ? "Falta registrar" : !std::isnan(consumption) ? (formatNumber(consumption, 2) + " kWh").c_str() : m.log.paused() ? "Pausado" : "Abertura");
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
            if (m.log.paused()) detail += (detail.empty() ? "" : "\n") + ("Pausado desde " + formatDate(m.log.closings().back().at));
            if (!supplied.empty()) detail = supplied;
            if (!detail.empty()) ImGui::SetTooltip("%s", detail.c_str());
        }
    }
    ImGui::EndTable();
    if (toggled) m_monitorError = m_service->setMonitored(toggled->id, !toggled->config.monitored);
}

} // namespace fasor::ui
