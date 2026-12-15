// Fechamento mensal: todos os medidores de um mês

#include "app/Format.h"
#include "app/Paths.h"
#include "ui/App.h"
#include "ui/Theme.h"

#include <cmath>

namespace fasor::ui {

namespace {

std::string joined(const std::vector<std::string>& items, const char* separator) {
    std::string text;
    for (const auto& item : items) text += (text.empty() ? "" : separator) + item;
    return text;
}

} // namespace

void App::drawReminder() {
    const auto month = closingMonth(toLocal(std::chrono::system_clock::now()));
    const auto& meters = m_service->meters();
    int missing = 0;
    for (const auto& m : meters) missing += !m.log.find(month);
    if (!missing) return;
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, color::warning);
    ImGui::TextUnformatted(("Fechamento de " + std::string(monthName(month.month)) + " de " + std::to_string(month.year) + ": " +
                            (missing == 1 ? "falta 1 leitura" : "faltam " + std::to_string(missing) + " leituras") + " de " +
                            std::to_string(meters.size()) + ".").c_str());
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (button("Abrir fechamento")) {
        m_month = month;
        m_monthly = true;
    }
}

void App::drawMonthly() {
    for (const auto& m : m_service->meters()) m.keepFresh();
    const auto now = toLocal(std::chrono::system_clock::now());
    if (!m_month.year) m_month = closingMonth(now);
    const Month latest = monthOf(now);

    const auto move = [&](int months) {
        m_month = m_month.plus(months);
        m_monthlyMessage.clear();
    };
    if (ImGui::ArrowButton("mes-", ImGuiDir_Left)) move(-1);
    ImGui::SameLine(0, px(10));
    ImGui::AlignTextToFramePadding();
    const float start = ImGui::GetCursorPosX();
    ImGui::TextUnformatted((std::string(monthName(m_month.month)) + " de " + std::to_string(m_month.year)).c_str());
    ImGui::SameLine(start + px(160));
    ImGui::BeginDisabled(m_month >= latest);
    if (ImGui::ArrowButton("mes+", ImGuiDir_Right)) move(1);
    ImGui::EndDisabled();

    // Uma leitura ao vivo só fecha o mês corrente ou o anterior.
    const bool canRead = latest.since(m_month) <= 1;
    ImGui::SameLine(0, px(24));
    ImGui::BeginDisabled(!canRead);
    if (button("Registrar todos online", ButtonKind::Primary)) {
        const auto r = m_service->registerAll(m_month);
        m_monthlyFailed = !r.review.empty() || !r.offline.empty() || !r.fallback.empty();
        m_monthlyMessage = r.registered == 1 ? "1 leitura registrada." : std::to_string(r.registered) + " leituras registradas.";
        if (!r.fallback.empty()) m_monthlyMessage += "\nRegistrados com a RTC do cadastro, por não haver uma no medidor: " + joined(r.fallback, ", ") + ".";
        if (!r.offline.empty()) m_monthlyMessage += "\nSem resposta: " + joined(r.offline, ", ") + ".";
        if (!r.review.empty()) m_monthlyMessage += "\nConfira e registre um a um:\n  " + joined(r.review, "\n  ");
    }
    ImGui::EndDisabled();
    if (!canRead && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Para meses passados, clique no medidor e digite a leitura");
    ImGui::SameLine();
    if (button("Relatório")) {
        std::filesystem::path file;
        m_monthlyMessage = m_service->writeReport(0, m_month, file);
        m_monthlyFailed = !m_monthlyMessage.empty();
        if (!m_monthlyFailed) {
            openWithSystem(file);
            m_monthlyMessage = "Aberto no navegador e gravado em consumo/relatorios/" + toUtf8(file.filename()) + ".";
        }
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Resumo e uma folha por medidor, para imprimir ou salvar em PDF");
    ImGui::SameLine();
    if (button("Exportar CSV")) {
        std::filesystem::path file;
        m_monthlyMessage = m_service->exportMonth(m_month, file);
        m_monthlyFailed = !m_monthlyMessage.empty();
        if (!m_monthlyFailed) m_monthlyMessage = "Gravado em consumo/fechamentos/" + toUtf8(file.filename()) + ".";
    }
    ImGui::SameLine();
    if (button("Abrir pasta")) openFolder(m_service->consumptionDir());

    if (!m_monthlyMessage.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, m_monthlyFailed ? color::warning : color::good);
        ImGui::TextWrapped("%s", m_monthlyMessage.c_str());
        ImGui::PopStyleColor();
    }

    const auto s = m_service->summary(m_month);
    ImGui::Spacing();
    const auto count = [](int n, const char* one, const char* many) { return std::to_string(n) + (n == 1 ? one : many); };
    std::vector<std::string> notes;
    if (s.missing) notes.push_back(count(s.missing, " medidor sem leitura", " medidores sem leitura"));
    if (s.first) notes.push_back(count(s.first, " na primeira leitura, sem consumo", " na primeira leitura, sem consumo"));
    if (s.unsure) notes.push_back(count(s.unsure, " com reset ou meses acumulados", " com reset ou meses acumulados"));
    ImGui::PushStyleColor(ImGuiCol_Text, s.missing || s.unsure ? color::warning : color::muted);
    ImGui::TextUnformatted((notes.empty() ? "Todos os medidores têm leitura neste mês." : joined(notes, "; ") + ".").c_str());
    ImGui::PopStyleColor();

    if (!ImGui::BeginTable("fechamento", 6, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY | ImGuiTableFlags_PadOuterX)) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Medidor", ImGuiTableColumnFlags_WidthStretch, 1.2f);
    const char* numeric[] = {"Anterior", "Leitura", "Dias", "Consumo"};
    const float widths[] = {105, 105, 45, 120};
    for (int i = 0; i < 4; ++i) ImGui::TableSetupColumn(numeric[i], ImGuiTableColumnFlags_WidthFixed, px(widths[i]));
    ImGui::TableSetupColumn("Situação", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    for (int i = 0; i < 6; ++i) {
        ImGui::TableSetColumnIndex(i);
        ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
        if (i == 0 || i == 5) ImGui::TextUnformatted(ImGui::TableGetColumnName(i));
        else rightText(ImGui::TableGetColumnName(i));
        ImGui::PopStyleColor();
    }
    const Meter* clicked = nullptr; // abre depois do laço, porque abrir relê o histórico
    const std::string* campus = nullptr;
    for (const auto& row : s.rows) {
        const auto& m = *row.meter;
        const Closing* c = row.closing;
        if (!campus || *campus != m.config.campus) {
            campus = &m.config.campus;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Dummy({0, px(6)});
            ImGui::TextUnformatted(campus->empty() ? "Sem campus" : campus->c_str());
        }
        const Closing* previous = nullptr;
        for (const auto& other : m.log.closings()) if (other.month < m_month) previous = &other;

        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::PushID(m.id);
        if (ImGui::Selectable("##linha", false, ImGuiSelectableFlags_SpanAllColumns)) {
            if (m.logError.empty()) {
                clicked = &m;
            } else { // a aba Consumo explica o problema do arquivo
                m_selected = m.id;
                m_showConsumption = true;
            }
        }
        ImGui::PopID();
        ImGui::SameLine(0, 0);
        ImGui::TextUnformatted(m.config.name.c_str());
        ImGui::TableNextColumn();
        rightText(previous ? formatNumber(previous->raw[kActiveEnergy], 2).c_str() : "--");
        if (previous && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", formatDateTime(previous->at).c_str());
        ImGui::TableNextColumn();
        rightText(c ? formatNumber(c->raw[kActiveEnergy], 2).c_str() : "--");
        if (c && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", formatDateTime(c->at).c_str());
        ImGui::TableNextColumn();
        rightText(c && c->months ? formatNumber(c->days, 0).c_str() : "--");
        ImGui::TableNextColumn();
        const double consumption = c ? c->consumption[kActiveEnergy] : kNoValue;
        rightText(std::isnan(consumption) ? "--" : (formatNumber(consumption, 2) + " kWh").c_str());
        ImGui::TableNextColumn();
        const bool attention = !c || !m.logError.empty() || c->minimum || c->months > 1 || c->editedOutside;
        const std::string status = !m.logError.empty() ? "Erro no CSV" : !c ? "Falta registrar" : c->editedOutside ? "CSV alterado: recalculado" : c->status();
        ImGui::PushStyleColor(ImGuiCol_Text, attention ? color::warning : color::muted);
        ImGui::TextUnformatted(status.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::EndTable();
    if (clicked) openClosing(*clicked, m_month);
}

} // namespace fasor::ui
