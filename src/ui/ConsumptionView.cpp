// Aba "Consumo" do medidor e janela de registro das leituras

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
    for (int month = 1; month <= 12; ++month) {
        const auto t = log.total({year, month});
        if (std::isnan(t.consumption[energy])) continue;
        auto& bar = bars[static_cast<size_t>(month - 1)];
        bar.value = t.consumption[energy];
        bar.unsure = t.unsure;
        bar.detail = t.closings.size() > 1 ? std::to_string(t.closings.size()) + " ciclos" : t.closings.front()->status() == "Normal" ? "" : t.closings.front()->status();
        total.sum += bar.value;
        total.unsure |= bar.unsure;
        total.readings += static_cast<int>(t.closings.size());
    }
    return bars;
}

// Instante sugerido para buscar na memória de massa: a virada do mês que a leitura fecha ou abre, se já passou.
LocalTime memoryStart(const Closing& draft, LocalTime now) {
    const auto month = draft.kind == ReadingKind::Opening ? draft.month : draft.month.plus(1);
    const LocalTime turn = std::chrono::local_days(std::chrono::year(month.year) / month.month / 1);
    return turn <= now ? turn : LocalTime(std::chrono::floor<std::chrono::days>(now));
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

    const bool opens = meter.log.draft(localNow()).kind == ReadingKind::Opening;
    if (button(opens ? "Registrar abertura" : "Registrar leitura", ButtonKind::Primary)) openClosing(meter, nullptr);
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
        mutedText("A abertura é o ponto de partida. O consumo aparece a partir da leitura seguinte.");
        return;
    }

    if (meter.log.paused()) {
        std::string text = "Pausado desde " + formatDateTime(meter.log.closings().back().at).substr(0, 16) + ". O consumo só volta a ser faturado a partir de uma nova abertura.";
        if (const auto live = meter.liveClosing())
            if (const double idle = meter.log.check(*live).computed.unbilled[kActiveEnergy]; !std::isnan(idle))
                text += " Não faturado até agora: " + formatNumber(idle, 2) + " kWh.";
        coloredWrapped(color::warning, text);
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

    const Closing* clicked = nullptr;
    if (ImGui::BeginTable("leituras", 9, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_PadOuterX)) {
        ImGui::TableSetupColumn("Faturado em", ImGuiTableColumnFlags_WidthFixed, px(90));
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
            const bool opening = c.kind == ReadingKind::Opening;
            if ((opening ? monthOf(c.at).year : c.month.year) != m_year) continue;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::PushID(c.id);
            if (ImGui::Selectable("##linha", false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) clicked = &c;
            if (ImGui::IsItemHovered() && !c.note.empty()) ImGui::SetTooltip("%s", c.note.c_str());
            ImGui::PopID();
            ImGui::SameLine(0, 0);
            if (opening) mutedText("(abertura)");
            else ImGui::TextUnformatted(monthName(c.month.month));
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
            if (!std::isnan(c.unbilled[energy])) status += ", " + formatNumber(c.unbilled[energy], 2) + " " + kind.unit + " na pausa";
            if (c.edit) status += ", editada";
            else if (c.typed()) status += ", digitada";
            else if (c.origin == ReadingOrigin::Memory) status += ", pela memória";
            if (c.factorSource == FactorSource::Typed || c.factorSource == FactorSource::Registry) status += std::string(", fator ") + (c.factorSource == FactorSource::Typed ? "digitado" : "do cadastro");
            const auto supplied = meter.suppliedWarning(c);
            if (!supplied.empty()) status = "Possível TC invertido. " + supplied;
            ImGui::PushStyleColor(ImGuiCol_Text, c.minimum || c.months > 1 || !supplied.empty() ? color::warning : color::muted);
            ImGui::TextUnformatted(status.c_str());
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", (c.edit ? status + "\nEditada em " + formatDateTime(c.edit->at).substr(0, 16) + ": " + c.edit->text() : status).c_str());
            ImGui::TableNextColumn();
            ImGui::PushID(c.id);
            if (!opening && ImGui::SmallButton("Relatório")) {
                std::filesystem::path file;
                m_reportError = m_service->writeReport(meter.id, c.id, file);
                if (m_reportError.empty()) openWithSystem(file);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (!m_reportError.empty()) coloredWrapped(color::bad, m_reportError + ".");
    mutedText("Clique em uma leitura para corrigir ou excluir. Relatório abre no navegador, para imprimir ou salvar em PDF.");
    ImGui::EndChild();
    if (clicked) openClosing(meter, clicked);
}

void App::openClosing(const Meter& meter, const Closing* existing) {
    const auto draft = existing ? *existing : meter.log.draft(localNow());
    ClosingForm f;
    f.opening = true;
    f.meterId = meter.id;
    f.readingId = draft.id;
    f.kind = draft.kind;
    f.year = draft.month.year;
    f.month = draft.month.month;
    f.date = formatDateTime(localNow()).substr(0, 16);
    f.memoryDate = formatDateTime(memoryStart(draft, localNow())).substr(0, 16);
    m_service->stopMemory();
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
        f.origin = ReadingOrigin::Typed;
        try {
            f.changes = m_service->closingChanges(existing->id);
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
    } else if (!meter.liveClosing()) {
        f.origin = ReadingOrigin::Typed;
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

    const bool existing = f.readingId != 0, opening = f.kind == ReadingKind::Opening;
    title(((existing ? "Corrigir " : "Registrar ") + std::string(opening ? "abertura" : "leitura")).c_str());
    mutedText(meter->config.name.c_str());

    ImGui::PushStyleColor(ImGuiCol_ChildBg, {0, 0, 0, 0});
    ImGui::BeginChild("conteudo", {0, -(ImGui::GetFrameHeightWithSpacing() + px(10))});
    ImGui::PopStyleColor();

    // Mês e origem
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(opening ? "Faturar a partir de" : "Consumo de");
    ImGui::SameLine();
    ImGui::BeginDisabled(existing);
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
    const auto live = meter->liveClosing();
    const bool hasMemory = meter->map && meter->map->memoryPort;
    if (!existing || hasMemory) {
        ImGui::SameLine(0, px(24));
        const auto choice = [&](const char* label, ReadingOrigin origin) {
            const bool clicked = ImGui::RadioButton(label, f.origin == origin);
            if (clicked) f.origin = origin;
            return clicked;
        };
        if (!existing) {
            ImGui::BeginDisabled(!live && f.origin != ReadingOrigin::Modbus);
            choice("Ler agora", ReadingOrigin::Modbus);
            ImGui::EndDisabled();
            ImGui::SameLine();
        }
        if (hasMemory) {
            choice("Memória de massa", ReadingOrigin::Memory);
            ImGui::SameLine();
        }
        if (choice("Digitar", ReadingOrigin::Typed)) {
            f.origin = ReadingOrigin::Typed;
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
    MemoryReading memory;
    const bool typed = f.origin == ReadingOrigin::Typed;
    if (live && f.origin == ReadingOrigin::Modbus) c = *live;
    c.origin = f.origin;
    if (f.origin == ReadingOrigin::Memory) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Data e hora");
        ImGui::SameLine(0, px(12));
        ImGui::SetNextItemWidth(px(180));
        ImGui::InputText("##instante", &f.memoryDate);
        const auto at = parseDateTime(trimmed(f.memoryDate));
        const bool aligned = at && at->time_since_epoch() % MassMemory::kStep == std::chrono::seconds(0);
        memory = m_service->memoryReading(at.value_or(LocalTime{}));
        ImGui::SameLine();
        ImGui::BeginDisabled(!aligned || memory.running || !live);
        if (button(memory.running ? "Buscando" : "Buscar")) f.error = m_service->startMemory(meter->id, *at);
        ImGui::EndDisabled();
        if (memory.running) {
            ImGui::SameLine(0, px(16));
            ImGui::ProgressBar(memory.progress, {px(160), 0}, "");
        }
        if (!at) problems.push_back("Data inválida. Use dd/mm/aaaa hh:mm");
        else if (!aligned) problems.push_back("O medidor guarda um valor a cada 5 minutos. Use minutos terminados em 0 ou 5");
        else if (memory.running) problems.push_back("Aguarde a leitura da memória de massa");
        else if (memory.closing) c = *memory.closing;
        else if (!memory.message.empty()) problems.push_back(memory.message);
        else if (memory.started && *at > memory.until) problems.push_back("Escolha um horário até " + formatDateTime(memory.until).substr(0, 16));
        else if (!live) problems.push_back("O medidor não está respondendo. Aguarde, ou escolha Digitar");
        if (memory.closing)
            coloredWrapped(color::muted, "Acumulado de agora menos o consumo desde essa data, fator " + plainNumber(c.factor, 9) +
                                             ". Pode mudar a data, até " + formatDateTime(memory.until).substr(0, 16) + ".");
        else mutedText(memory.running ? (memory.message + "...").c_str() : "O medidor guarda 35 dias. Escolha a data e clique em Buscar; leva de segundos a poucos minutos.");
    } else if (typed) {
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

    c.id = f.readingId;
    c.kind = f.kind;
    c.month = month;
    c.note = trimmed(f.note);
    if (typed)
        for (size_t k = 0; k < kEnergies.size(); ++k) c.raw[k] = number(f.raw[k], kEnergies[k].name);
    if (const auto* stored = meter->log.find(f.readingId); stored && !stored->typed()) {
        // Corrigir só a observação ou o reset não transforma a leitura do medidor em digitada.
        bool same = c.at == stored->at;
        for (size_t k = 0; k < kEnergies.size(); ++k) same &= plainNumber(c.raw[k]) == plainNumber(stored->raw[k]);
        if (same) c.origin = stored->origin;
    }
    c.restarted = f.restarted && !opening;
    if (c.restarted)
        for (size_t k = 0; k < kEnergies.size(); ++k) {
            c.lastOld[k] = number(f.lastOld[k], "Leitura final");
            c.firstNew[k] = number(f.firstNew[k], "Leitura inicial");
        }
    const bool waiting = f.origin == ReadingOrigin::Memory && !memory.closing; // ainda não há o que conferir
    const auto check = m_service->check(*meter, c);
    const auto& previousShown = check.previous;

    ImGui::Spacing();
    if (ImGui::BeginTable("valores", c.restarted ? 6 : 4, ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("Energia", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(previousShown ? ((previousShown->kind == ReadingKind::Opening ? "Abertura " : opening ? "Pausa " : "Anterior ") + formatDate(previousShown->at)).c_str() : "Anterior",
                                ImGuiTableColumnFlags_WidthFixed, px(150));
        if (c.restarted) {
            ImGui::TableSetupColumn("Final antes", ImGuiTableColumnFlags_WidthFixed, px(95));
            ImGui::TableSetupColumn("Inicial depois", ImGuiTableColumnFlags_WidthFixed, px(95));
        }
        ImGui::TableSetupColumn("Leitura atual", ImGuiTableColumnFlags_WidthFixed, px(115));
        ImGui::TableSetupColumn(opening ? "Não faturado" : "Consumo", ImGuiTableColumnFlags_WidthFixed, px(120));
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
            if (f.origin == ReadingOrigin::Memory && k != kActiveEnergy) continue; // a memória só tem a consumida
            ImGui::PushID(static_cast<int>(k));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(kEnergies[k].name);
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            rightText(previousShown ? formatNumber(previousShown->raw[k], 3).c_str() : "--");
            if (c.restarted) {
                input("##final", f.lastOld[k]);
                input("##inicial", f.firstNew[k]);
            }
            if (typed) {
                input("##leitura", f.raw[k]);
            } else {
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                rightText(formatNumber(c.raw[k], 3).c_str());
            }
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            const double consumption = opening ? check.computed.unbilled[k] : check.computed.consumption[k];
            rightText(std::isnan(consumption) ? "--" : (formatNumber(consumption, 2) + " " + kEnergies[k].unit).c_str());
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    if (!opening) {
        bool pause = f.kind == ReadingKind::Pause;
        if (ImGui::Checkbox("Pausar depois desta leitura: o consumo só volta a ser faturado com uma nova abertura", &pause))
            f.kind = pause ? ReadingKind::Pause : ReadingKind::Normal;
        ImGui::Checkbox("O medidor foi zerado ou trocado desde a leitura anterior", &f.restarted);
        if (f.restarted)
            mutedText("Final antes: última leitura antes do reset, se souber. Inicial depois: em branco, vale zero.");
        if (!std::isnan(check.computed.dailyAverage()))
            mutedText((formatNumber(check.computed.days, 1) + " dias, média de " + formatNumber(check.computed.dailyAverage(), 2) +
                       " kWh por dia").c_str());
    } else {
        mutedText(previousShown ? "Abre um novo ciclo. O que o medidor contou durante a pausa não é faturado." : "Serve de ponto de partida, sem consumo calculado.");
    }

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Observação");
    ImGui::SameLine(0, px(12));
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##observacao", &f.note);

    const bool untouched = waiting && problems.empty();
    if (problems.empty() && !waiting) problems = check.errors;
    if (!memory.running) // o andamento já aparece junto da data
        for (const auto& text : problems) coloredWrapped(color::bad, text + ".");
    if (problems.empty() && !waiting) {
        for (const auto& text : memory.warnings) coloredWrapped(color::warning, text + ".");
        if (!memory.gaps.empty()) mutedText("O tempo sem registro vai constar na observação.");
        for (const auto& text : check.warnings) coloredWrapped(color::warning, text + ".");
    }
    if (!f.error.empty()) coloredWrapped(color::bad, f.error);
    for (const auto& change : f.changes)
        mutedText(((change.erased ? "Excluída em " : "Corrigida em ") + formatDateTime(change.at).substr(0, 16) + ". Antes: " +
                   formatNumber(change.before.raw[kActiveEnergy], 3) + " kWh, fator " + plainNumber(change.before.factor, 4) + ", lida em " +
                   formatDateTime(change.before.at).substr(0, 16) + (change.before.typed() ? ", digitada" : change.before.origin == ReadingOrigin::Memory ? ", da memória de massa" : "") + ".").c_str());
    ImGui::EndChild();

    bool done = false;
    if (untouched) problems.push_back("Clique em Buscar para ler a memória de massa");
    ImGui::BeginDisabled(!problems.empty());
    if (button(existing ? "Salvar correção" : "Registrar", ButtonKind::Primary)) {
        if (!memory.gaps.empty()) c.note += (c.note.empty() ? "" : ". ") + memory.gaps;
        f.error = m_service->putClosing(f.meterId, c);
        if (f.error.empty()) {
            m_year = opening ? monthOf(c.at).year : month.year;
            done = true;
        }
    }
    ImGui::EndDisabled();
    if (!problems.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", problems.front().c_str());
    ImGui::SameLine();
    if (button("Cancelar") || (ImGui::IsKeyPressed(ImGuiKey_Escape) && !ImGui::IsAnyItemActive() &&
                               !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)))
        done = true;
    if (existing) {
        const char* erase = f.confirmErase ? "Confirmar exclusão" : "Excluir leitura";
        ImGui::SameLine(ImGui::GetContentRegionMax().x - buttonWidth(erase));
        if (button(erase, f.confirmErase ? ButtonKind::Danger : ButtonKind::Normal)) {
            if (f.confirmErase) {
                f.error = m_service->eraseClosing(f.meterId, f.readingId);
                done = f.error.empty();
                f.confirmErase = false;
            } else {
                f.confirmErase = true;
            }
        }
    }
    if (done) {
        m_service->stopMemory();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace fasor::ui
