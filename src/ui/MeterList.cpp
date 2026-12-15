#include "app/Format.h"
#include "ui/App.h"
#include "ui/Theme.h"

#include <cmath>
#include <limits>

namespace fasor::ui {

namespace {

double valueOf(const Meter& meter, const MeterSnapshot& s, const char* id) {
    const int i = meter.map ? meter.map->indexOf(id) : -1;
    return i >= 0 && s.last ? s.last->values[static_cast<size_t>(i)] : std::numeric_limits<double>::quiet_NaN();
}

std::string summary(const std::vector<MeterSnapshot>& snapshots) {
    int online = 0, problems = 0;
    for (const auto& s : snapshots) {
        online += s.state == MeterState::Online;
        problems += s.state == MeterState::Offline || s.state == MeterState::ModbusError;
    }
    std::string text = std::to_string(snapshots.size()) + (snapshots.size() == 1 ? " cadastrado, " : " cadastrados, ") +
                       std::to_string(online) + " online";
    if (problems) text += ", " + std::to_string(problems) + " com falha";
    return text;
}

} // namespace

void App::drawList() {
    const auto& meters = m_service->meters();
    std::vector<MeterSnapshot> snapshots;
    for (const auto& m : meters) snapshots.push_back(m.snapshot());

    if (!meters.empty()) {
        mutedText(summary(snapshots).c_str());
        drawReminder();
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

    constexpr int kColumns = 9;
    const bool narrow = ImGui::GetContentRegionAvail().x < px(1000);
    if (!ImGui::BeginTable("medidores", kColumns,
                           ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY | ImGuiTableFlags_PadOuterX))
        return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Medidor", ImGuiTableColumnFlags_WidthStretch, 1.2f);
    ImGui::TableSetupColumn("Local", ImGuiTableColumnFlags_WidthStretch | (narrow ? ImGuiTableColumnFlags_Disabled : 0), 1.0f);
    ImGui::TableSetupColumn("Situação", ImGuiTableColumnFlags_WidthFixed, px(120));
    const char* numeric[] = {"Tensão A", "Tensão B", "Tensão C", "Potência", "FP", "Leitura"};
    const float widths[] = {78, 78, 78, 100, 46, 78};
    for (int i = 0; i < 6; ++i) ImGui::TableSetupColumn(numeric[i], ImGuiTableColumnFlags_WidthFixed, px(widths[i]));

    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    for (int i = 0; i < kColumns; ++i) {
        ImGui::TableSetColumnIndex(i);
        ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
        if (i < 3) ImGui::TextUnformatted(ImGui::TableGetColumnName(i));
        else rightText(ImGui::TableGetColumnName(i));
        ImGui::PopStyleColor();
    }

    const std::string* campus = nullptr;
    const auto now = std::chrono::steady_clock::now();
    for (size_t i = 0; i < meters.size(); ++i) {
        const auto& m = meters[i];
        const auto& s = snapshots[i];
        if (!campus || *campus != m.config.campus) {
            campus = &m.config.campus;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Dummy({0, px(6)});
            ImGui::TextUnformatted(campus->empty() ? "Sem campus" : campus->c_str());
        }

        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::PushID(m.id);
        if (ImGui::Selectable("##abrir", false, ImGuiSelectableFlags_SpanAllColumns)) {
            m_selected = m.id;
            m_showConsumption = false;
        }
        ImGui::PopID();
        const auto polarity = m.polarityWarning(s);
        if (ImGui::IsItemHovered()) {
            if (!s.message.empty()) ImGui::SetTooltip("%s", s.message.c_str());
            else if (!polarity.empty()) ImGui::SetTooltip("%s", polarity.c_str());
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
        for (const char* id : {"v_a", "v_b", "v_c"}) {
            ImGui::TableNextColumn();
            const double v = valueOf(m, s, id);
            rightText(std::isnan(v) ? "--" : (formatNumber(v, 1) + " V").c_str());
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
    }
    ImGui::EndTable();
}

} // namespace fasor::ui
