// Aba "Consumo" do medidor e janela de registro da leitura mensal

#include "app/Format.h"
#include "app/Paths.h"
#include "ui/App.h"
#include "ui/MonthlyChart.h"
#include "ui/Theme.h"

#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cmath>

namespace fasor::ui {

namespace {

constexpr const char* kPopup = "##fechamento";

LocalTime localNow() { return toLocal(std::chrono::system_clock::now()); }

// Última leitura do mês ou meses cobertos, somando o ano todo
struct YearTotal {
    double sum = 0;
    int readings = 0;
    bool unsure = false;
};

MonthlyBars barsOf(const ConsumptionLog& log, int year, size_t energy, YearTotal& total) {
    MonthlyBars bars;
    for (const auto& c : log.closings()) {
        if (c.month.year != year || std::isnan(c.consumption[energy])) continue;
        auto& bar = bars[static_cast<size_t>(c.month.month - 1)];
        bar.value = c.consumption[energy];
        bar.unsure = c.minimum || c.months > 1;
        bar.detail = c.status() == "Normal" ? "" : c.status();
        total.sum += bar.value;
        total.unsure |= bar.unsure;
        ++total.readings;
    }
    return bars;
}

void coloredWrapped(const ImVec4& ink, const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ink);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

} // namespace

void App::drawConsumption(const Meter& meter) {
    const int thisYear = monthOf(localNow()).year;
    if (!m_year) m_year = closingMonth(localNow()).year;
    const auto energy = static_cast<size_t>(m_energy);
    const auto& kind = kEnergies[energy];

    if (button("Registrar leitura", ButtonKind::Primary)) {
        // O mês a fechar; se já foi fechado, o seguinte
        const auto suggested = closingMonth(localNow());
        openClosing(meter, meter.log.find(suggested) && suggested < monthOf(localNow()) ? suggested.plus(1) : suggested);
    }
    ImGui::SameLine(0, px(24));
    if (ImGui::ArrowButton("ano-", ImGuiDir_Left)) m_year = std::max(2000, m_year - 1);
    ImGui::SameLine(0, px(8));
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%d", m_year);
    ImGui::SameLine(0, px(8));
    ImGui::BeginDisabled(m_year >= thisYear);
    if (ImGui::ArrowButton("ano+", ImGuiDir_Right)) ++m_year;
    ImGui::EndDisabled();
    ImGui::SameLine(0, px(24));
    ImGui::SetNextItemWidth(px(260));
    if (ImGui::BeginCombo("##energia", kind.name)) {
        for (int i = 0; i < static_cast<int>(kEnergies.size()); ++i)
            if (ImGui::Selectable(kEnergies[static_cast<size_t>(i)].name, i == m_energy)) m_energy = i;
        ImGui::EndCombo();
    }
    const char* exportLabel = "Exportar CSV";
    ImGui::SameLine(ImGui::GetContentRegionMax().x - buttonWidth(exportLabel));
    ImGui::BeginDisabled(meter.log.closings().empty());
    if (button(exportLabel)) {
        std::filesystem::path file;
        m_reportError = m_service->exportLog(meter.id, file);
        if (m_reportError.empty()) openFolder(file.parent_path());
    }
    ImGui::EndDisabled();

    if (meter.log.closings().empty()) {
        ImGui::Spacing();
        ImGui::TextUnformatted("Nenhuma leitura registrada.");
        mutedText("A primeira leitura é o ponto de partida. O consumo aparece a partir da segunda.");
        return;
    }

    YearTotal total, before;
    const auto current = barsOf(meter.log, m_year, energy, total);
    const auto previous = barsOf(meter.log, m_year - 1, energy, before);
    if (total.readings) {
        std::string text = "Total de " + std::to_string(m_year) + ": " + formatNumber(total.sum, 2) + " " + kind.unit + " em " +
                           std::to_string(total.readings) + (total.readings == 1 ? " leitura" : " leituras");
        if (before.readings)
            text += ". Em " + std::to_string(m_year - 1) + ": " + formatNumber(before.sum, 2) + " " + kind.unit + " em " +
                    std::to_string(before.readings);
        ImGui::TextUnformatted((text + ".").c_str());
        if (total.unsure) mutedText("! = reset ou meses acumulados. Veja a situação na tabela.");
    } else {
        mutedText(("Sem consumo calculado em " + std::to_string(m_year) + ".").c_str());
    }

    ImGui::BeginChild("consumo", {0, 0}, ImGuiChildFlags_None);
    if (total.readings || before.readings) drawMonthlyChart("grafico", m_year, current, previous, kind.unit, px(210));
    ImGui::Spacing();

    std::optional<Month> clicked; // abre depois do laço, porque abrir relê o histórico
    if (ImGui::BeginTable("leituras", 9, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_PadOuterX)) {
        ImGui::TableSetupColumn("Mês", ImGuiTableColumnFlags_WidthFixed, px(90));
        ImGui::TableSetupColumn("Data da leitura", ImGuiTableColumnFlags_WidthFixed, px(140));
        const char* numeric[] = {"Leitura do medidor", "Fator", "Consumo", "Dias", "Média por dia"};
        const float widths[] = {135, 55, 125, 45, 100};
        for (int i = 0; i < 5; ++i) ImGui::TableSetupColumn(numeric[i], ImGuiTableColumnFlags_WidthFixed, px(widths[i]));
        ImGui::TableSetupColumn("Situação", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("##relatorio", ImGuiTableColumnFlags_WidthFixed, px(75));
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
        for (int i = 0; i < 8; ++i) {
            ImGui::TableSetColumnIndex(i);
            ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
            if (i < 2 || i == 7) ImGui::TextUnformatted(ImGui::TableGetColumnName(i));
            else rightText(ImGui::TableGetColumnName(i));
            ImGui::PopStyleColor();
        }
        for (const auto& c : meter.log.closings()) {
            if (c.month.year != m_year) continue;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::PushID(c.month.month);
            if (ImGui::Selectable("##linha", false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) clicked = c.month;
            if (ImGui::IsItemHovered() && !c.note.empty()) ImGui::SetTooltip("%s", c.note.c_str());
            ImGui::PopID();
            ImGui::SameLine(0, 0);
            ImGui::TextUnformatted(monthName(c.month.month));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(formatDateTime(c.at).substr(0, 16).c_str());
            ImGui::TableNextColumn();
            rightText(formatNumber(c.raw[energy], 3).c_str());
            ImGui::TableNextColumn();
            rightText(plainNumber(c.factor, 4).c_str());
            ImGui::TableNextColumn();
            rightText(formatNumber(c.consumption[energy], 2).c_str());
            ImGui::TableNextColumn();
            rightText(c.months ? formatNumber(c.days, 0).c_str() : "--");
            ImGui::TableNextColumn();
            rightText(c.months ? formatNumber(c.consumption[energy] / c.days, 2).c_str() : "--");
            ImGui::TableNextColumn();
            std::string status = c.status();
            if (c.edit) status += ", editada";
            else if (c.manual) status += ", digitada";
            if (c.factorSource == FactorSource::Typed || c.factorSource == FactorSource::Registry) status += std::string(", fator ") + (c.factorSource == FactorSource::Typed ? "digitado" : "do cadastro");
            const auto supplied = meter.suppliedWarning(c);
            if (!supplied.empty()) status = "Possível TC invertido. " + supplied;
            ImGui::PushStyleColor(ImGuiCol_Text, c.minimum || c.months > 1 || !supplied.empty() ? color::warning : color::muted);
            ImGui::TextUnformatted(status.c_str());
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", (c.edit ? status + "\nEditada em " + formatDateTime(c.edit->at).substr(0, 16) + ": " + c.edit->text() : status).c_str());
            ImGui::TableNextColumn();
            ImGui::PushID(c.month.month);
            if (ImGui::SmallButton("Relatório")) {
                std::filesystem::path file;
                m_reportError = m_service->writeReport(meter.id, c.month, file);
                if (m_reportError.empty()) openWithSystem(file);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (!m_reportError.empty()) coloredWrapped(color::bad, m_reportError + ".");
    mutedText("Clique em uma leitura para corrigir ou excluir. Relatório abre no navegador, para imprimir ou salvar em PDF.");
    ImGui::EndChild();
    if (clicked) openClosing(meter, *clicked);
}

void App::openClosing(const Meter& meter, const Month& month) {
    const Closing* existing = meter.log.find(month);
    ClosingForm f;
    f.opening = true;
    f.meterId = meter.id;
    f.year = month.year;
    f.month = month.month;
    f.date = formatDateTime(localNow()).substr(0, 16);
    // Sugere o fator do medidor; sem contato com ele, o do último fechamento; por fim, o do cadastro.
    const auto snapshot = meter.snapshot();
    if (meter.map && !meter.map->usesRatios()) {
        f.factor = plainNumber(meter.energyFactor(1, 1), 9);
        f.factorSource = FactorSource::Included;
    } else if (snapshot.last) {
        f.factor = plainNumber(meter.energyFactor(snapshot.last->rtc.value, snapshot.last->rtp.value), 9);
        f.factorSource = meter.factorSource(*snapshot.last);
    } else if (!meter.log.closings().empty()) {
        f.factor = plainNumber(meter.log.closings().back().factor, 9);
        f.factorSource = meter.log.closings().back().factorSource;
    } else {
        f.factor = plainNumber(meter.energyFactor(parseRatio(meter.config.rtc).value(), parseRatio(meter.config.rtp).value()), 9);
    }
    if (existing) {
        f.existing = f.manual = true;
        try {
            f.changes = m_service->closingChanges(meter.id, month);
        } catch (const std::exception& e) {
            f.error = e.what();
        }
        f.date = formatDateTime(existing->at);
        f.factor = plainNumber(existing->factor, 9);
        f.factorSource = existing->factorSource;
        f.restarted = existing->restarted;
        f.note = existing->note;
        for (size_t k = 0; k < kEnergies.size(); ++k) {
            f.raw[k] = plainNumber(existing->raw[k]);
            f.lastOld[k] = plainNumber(existing->lastOld[k]);
            f.firstNew[k] = plainNumber(existing->firstNew[k]);
        }
    } else if (!meter.liveClosing(month)) {
        f.manual = true;
    }
    f.knownFactor = f.factor;
    m_closing = std::move(f);
}

void App::drawClosingForm() {
    if (m_closing.opening) ImGui::OpenPopup(kPopup);
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({px(870), std::min(px(660), viewport->WorkSize.y - px(24))});
    if (!ImGui::BeginPopupModal(kPopup, nullptr,
                                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
        return;
    auto& f = m_closing;
    f.opening = false;
    const Meter* meter = m_service->find(f.meterId);
    if (!meter) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    title(f.existing ? "Corrigir leitura" : "Registrar leitura");
    mutedText(meter->config.name.c_str());

    ImGui::PushStyleColor(ImGuiCol_ChildBg, {0, 0, 0, 0});
    ImGui::BeginChild("conteudo", {0, -(ImGui::GetFrameHeightWithSpacing() + px(10))});
    ImGui::PopStyleColor();

    // Mês e origem
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Consumo de");
    ImGui::SameLine();
    ImGui::BeginDisabled(f.existing);
    ImGui::SetNextItemWidth(px(130));
    if (ImGui::BeginCombo("##mes", monthName(f.month))) {
        for (int i = 1; i <= 12; ++i) if (ImGui::Selectable(monthName(i), i == f.month)) f.month = i;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(px(70));
    ImGui::InputInt("##ano", &f.year, 0);
    ImGui::EndDisabled();
    const Month month{f.year, f.month};
    auto live = f.existing ? std::nullopt : meter->liveClosing(month);
    if (!f.existing) {
        ImGui::SameLine(0, px(24));
        ImGui::BeginDisabled(!live && f.manual);
        if (ImGui::RadioButton("Ler do medidor", !f.manual)) f.manual = false;
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::RadioButton("Digitar", f.manual)) {
            f.manual = true;
            if (live && f.raw[kActiveEnergy].empty()) // parte do valor lido
                for (size_t k = 0; k < kEnergies.size(); ++k) f.raw[k] = plainNumber(live->raw[k]);
        }
    }

    // Leitura
    std::vector<std::string> problems;
    const auto number = [&](const std::string& text, const char* what) {
        if (trimmed(text).empty()) return kNoValue;
        const auto value = parseBrazilianNumber(text);
        if (!value) problems.push_back(std::string(what) + ": número inválido. Use vírgula decimal e sem ponto, como 7085,65");
        return value.value_or(kNoValue);
    };
    Closing c;
    c.month = month;
    c.manual = f.manual;
    c.note = trimmed(f.note);
    if (f.manual) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Data e hora");
        ImGui::SameLine(0, px(12));
        ImGui::SetNextItemWidth(px(180));
        ImGui::InputText("##data", &f.date);
        ImGui::SameLine(0, px(24));
        ImGui::TextUnformatted(meter->map && !meter->map->usesRatios() ? "Fator" : "Fator (RTC x RTP)");
        ImGui::SameLine(0, px(12));
        ImGui::SetNextItemWidth(px(90));
        ImGui::InputText("##fator", &f.factor);
        if (const auto at = parseDateTime(trimmed(f.date))) c.at = *at;
        else problems.push_back("Data inválida. Use dd/mm/aaaa hh:mm");
        c.factor = number(f.factor, "Fator");
        c.factorSource = trimmed(f.factor) == f.knownFactor ? f.factorSource : FactorSource::Typed;
        mutedText(meter->map && !meter->map->usesRatios()
                      ? "Digite os valores em kWh e kVArh. Este modelo já inclui a RTC e a RTP: o fator é 1."
                      : "Digite os valores como o medidor os guarda, antes de multiplicar pela RTC e RTP.");
    } else if (live) {
        c = *live;
        c.note = trimmed(f.note);
        std::string origin = "Lido em " + formatDateTime(c.at);
        if (c.factorSource == FactorSource::Included) origin += ", com a RTC e a RTP já inclusas pelo medidor";
        else origin += ", fator " + plainNumber(c.factor, 9) + (c.factorSource == FactorSource::Device ? ", programado no medidor" : ", do cadastro");
        mutedText(origin.c_str());
        const auto snapshot = meter->snapshot();
        if (const auto warning = ratioWarning(snapshot.last->rtc, snapshot.last->rtp); !warning.empty())
            coloredWrapped(color::warning, warning + ". Confira antes de registrar.");
    } else {
        problems.push_back("O medidor não está respondendo. Aguarde, ou escolha Digitar");
    }

    const auto* previousShown = [&]() -> const Closing* {
        const Closing* found = nullptr;
        for (const auto& other : meter->log.closings()) if (other.month < month) found = &other;
        return found;
    }();
    if (f.manual)
        for (size_t k = 0; k < kEnergies.size(); ++k) c.raw[k] = number(f.raw[k], kEnergies[k].name);
    if (const auto* stored = f.existing ? meter->log.find(month) : nullptr; stored && !stored->manual) {
        // Corrigir só a observação ou o reset não transforma a leitura do medidor em digitada.
        bool same = c.at == stored->at;
        for (size_t k = 0; k < kEnergies.size(); ++k) same &= plainNumber(c.raw[k]) == plainNumber(stored->raw[k]);
        if (same) c.manual = false;
    }
    c.restarted = f.restarted;
    if (f.restarted)
        for (size_t k = 0; k < kEnergies.size(); ++k) {
            c.lastOld[k] = number(f.lastOld[k], "Leitura final");
            c.firstNew[k] = number(f.firstNew[k], "Leitura inicial");
        }
    const auto check = m_service->check(*meter, c);

    ImGui::Spacing();
    if (ImGui::BeginTable("valores", f.restarted ? 6 : 4, ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("Energia", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(previousShown ? ("Anterior (" + formatMonth(previousShown->month) + ")").c_str() : "Anterior",
                                ImGuiTableColumnFlags_WidthFixed, px(120));
        if (f.restarted) {
            ImGui::TableSetupColumn("Final antes", ImGuiTableColumnFlags_WidthFixed, px(95));
            ImGui::TableSetupColumn("Inicial depois", ImGuiTableColumnFlags_WidthFixed, px(95));
        }
        ImGui::TableSetupColumn("Leitura atual", ImGuiTableColumnFlags_WidthFixed, px(115));
        ImGui::TableSetupColumn("Consumo", ImGuiTableColumnFlags_WidthFixed, px(120));
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
        for (int i = 0; i < ImGui::TableGetColumnCount(); ++i) {
            ImGui::TableSetColumnIndex(i);
            ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
            if (i) rightText(ImGui::TableGetColumnName(i));
            else ImGui::TextUnformatted(ImGui::TableGetColumnName(i));
            ImGui::PopStyleColor();
        }
        const auto input = [&](const char* id, std::string& text) {
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputText(id, &text);
        };
        for (size_t k = 0; k < kEnergies.size(); ++k) {
            ImGui::PushID(static_cast<int>(k));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(kEnergies[k].name);
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            rightText(previousShown ? formatNumber(previousShown->raw[k], 3).c_str() : "--");
            if (f.restarted) {
                input("##final", f.lastOld[k]);
                input("##inicial", f.firstNew[k]);
            }
            if (f.manual) {
                input("##leitura", f.raw[k]);
            } else {
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                rightText(formatNumber(c.raw[k], 3).c_str());
            }
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            const double consumption = check.computed.consumption[k];
            rightText(std::isnan(consumption) ? "--" : (formatNumber(consumption, 2) + " " + kEnergies[k].unit).c_str());
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    if (previousShown) {
        ImGui::Checkbox("O medidor foi zerado ou trocado desde a leitura anterior", &f.restarted);
        if (f.restarted)
            mutedText("Final antes: última leitura antes do reset, se souber. Inicial depois: em branco, vale zero.");
        if (!std::isnan(check.computed.dailyAverage()))
            mutedText((formatNumber(check.computed.days, 1) + " dias, média de " + formatNumber(check.computed.dailyAverage(), 2) +
                       " kWh por dia").c_str());
    } else {
        mutedText("Primeira leitura: serve de ponto de partida, sem consumo calculado.");
    }

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Observação");
    ImGui::SameLine(0, px(12));
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##observacao", &f.note);

    if (problems.empty()) problems = check.errors;
    for (const auto& text : problems) coloredWrapped(color::bad, text + ".");
    if (problems.empty()) {
        if (check.replaces && !f.existing)
            coloredWrapped(color::warning, "Já existe uma leitura para " + formatMonth(month) +
                                               ". Registrar substitui a atual, que fica guardada no histórico de alterações.");
        for (const auto& text : check.warnings) coloredWrapped(color::warning, text + ".");
    }
    if (!f.error.empty()) coloredWrapped(color::bad, f.error);
    for (const auto& change : f.changes)
        mutedText(((change.erased ? "Excluída em " : "Corrigida em ") + formatDateTime(change.at).substr(0, 16) + ". Antes: " +
                   formatNumber(change.before.raw[kActiveEnergy], 3) + " kWh, fator " + plainNumber(change.before.factor, 4) + ", lida em " +
                   formatDateTime(change.before.at).substr(0, 16) + (change.before.manual ? ", digitada" : "") + ".").c_str());
    ImGui::EndChild();

    bool done = false;
    ImGui::BeginDisabled(!problems.empty());
    if (button(f.existing ? "Salvar correção" : "Registrar", ButtonKind::Primary)) {
        f.error = m_service->putClosing(f.meterId, c);
        if (f.error.empty()) {
            m_year = month.year;
            done = true;
        }
    }
    ImGui::EndDisabled();
    if (!problems.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", problems.front().c_str());
    ImGui::SameLine();
    if (button("Cancelar") || (ImGui::IsKeyPressed(ImGuiKey_Escape) && !ImGui::IsAnyItemActive() &&
                               !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)))
        done = true;
    if (f.existing) {
        const char* erase = f.confirmErase ? "Confirmar exclusão" : "Excluir leitura";
        ImGui::SameLine(ImGui::GetContentRegionMax().x - buttonWidth(erase));
        if (button(erase, f.confirmErase ? ButtonKind::Danger : ButtonKind::Normal)) {
            if (f.confirmErase) {
                f.error = m_service->eraseClosing(f.meterId, month);
                done = f.error.empty();
                f.confirmErase = false;
            } else {
                f.confirmErase = true;
            }
        }
    }
    if (done) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

} // namespace fasor::ui
