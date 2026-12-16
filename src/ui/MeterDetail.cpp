// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "app/Format.h"
#include "ui/App.h"
#include "ui/Theme.h"

#include <algorithm>

namespace fasor::ui {

namespace {

struct Group {
    const char* name;
    std::vector<size_t> parameters;
};

std::vector<Group> groupsOf(const RegisterMap& map) {
    std::vector<Group> groups;
    for (size_t i = 0; i < map.parameters.size(); ++i) {
        const auto& name = map.parameters[i].group;
        auto it = std::find_if(groups.begin(), groups.end(), [&](const Group& g) { return name == g.name; });
        if (it == groups.end()) it = groups.insert(groups.end(), {name.c_str(), {}});
        it->parameters.push_back(i);
    }
    return groups;
}

void drawCard(const RegisterMap& map, const Group& group, const std::optional<Reading>& reading, bool stale) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {px(14), px(10)});
    ImGui::BeginChild(group.name, {0, 0}, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::PopStyleVar();
    mutedText(group.name);
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {0, px(3)});
    if (ImGui::BeginTable("valores", 2)) {
        ImGui::TableSetupColumn("nome", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("valor", ImGuiTableColumnFlags_WidthFixed, px(150));
        for (const size_t i : group.parameters) {
            const auto& p = map.parameters[i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(p.name.c_str());
            ImGui::TableNextColumn();
            std::string text = reading ? formatNumber(reading->values[i], p.decimals) : "--";
            if (text != "--" && !p.unit.empty()) text += " " + p.unit;
            if (stale) ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
            rightText(text.c_str());
            if (stale) ImGui::PopStyleColor();
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
    ImGui::EndChild();
}

std::string systemText(const MeterConfig& c) {
    if (c.system == kMediumVoltage) return formatNumber(c.referenceV, 0) + " V (média tensão)";
    return c.system + " V";
}

std::string ratioText(const char* name, const TransformerRatio* ratio, const std::string& configured) {
    const std::string prefix = std::string(name) + " ";
    return ratio && ratio->fromDevice() ? prefix + ratio->text + " (medidor)" : prefix + configured + " (cadastro)";
}

} // namespace

void App::drawDetail(const Meter& meter) {
    meter.keepFresh();
    const auto& c = meter.config;
    const auto s = meter.snapshot();
    const float right = ImGui::GetContentRegionMax().x;
    const float gap = ImGui::GetStyle().ItemSpacing.x;

    bool back = button("Voltar");
    ImGui::SameLine(right - buttonWidth("Editar") - gap - buttonWidth("Excluir"));
    if (button("Editar")) openForm(&meter);
    ImGui::SameLine();
    if (button("Excluir")) {
        m_removalError.clear();
        ImGui::OpenPopup("Excluir medidor");
    }
    if (escapePressed()) back = true;

    ImGui::Spacing();
    title(c.name.c_str());
    std::string place = c.campus;
    if (!c.location.empty()) place += (place.empty() ? "" : ", ") + c.location;
    if (!place.empty()) mutedText(place.c_str());
    std::string setup = c.model + "  |  " + c.host + ":" + std::to_string(c.port) + "  |  unit " + std::to_string(c.unit);
    if (!meter.map || meter.map->usesRatios())
        setup += "  |  " + ratioText("RTC", s.last ? &s.last->rtc : nullptr, c.rtc) +
                 "  |  " + ratioText("RTP", s.last ? &s.last->rtp : nullptr, c.rtp);
    mutedText((setup + "  |  " + systemText(c)).c_str());
    ImGui::Spacing();

    stateLabel(s.state);
    if (s.last) {
        ImGui::SameLine(0, px(16));
        const auto age = formatAge(std::chrono::steady_clock::now() - s.lastAt);
        mutedText(s.state == MeterState::Online
                      ? ("Leitura " + age + ", resposta em " + std::to_string(s.last->responseMs) + " ms").c_str()
                      : ("Valores da última leitura, " + age).c_str());
    }
    if (const auto h = m_service->historyStatus(meter.id); h.running) {
        ImGui::SameLine(0, px(16));
        mutedText("Leituras ao vivo suspensas enquanto o histórico é baixado");
    }
    if (!s.message.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, stateColor(s.state));
        ImGui::TextWrapped("%s", s.message.c_str());
        ImGui::PopStyleColor();
    }
    if (s.last) {
        if (const auto warning = ratioWarning(s.last->rtc, s.last->rtp); !warning.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, color::warning);
            ImGui::TextWrapped("%s.", warning.c_str());
            ImGui::PopStyleColor();
        }
    }
    if (const auto warning = meter.polarityWarning(s); !warning.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, color::warning);
        ImGui::TextWrapped("%s.", warning.c_str());
        ImGui::PopStyleColor();
    }
    if (const auto events = meter.voltageEvents(s); !events.empty()) {
        const bool critical = std::any_of(events.begin(), events.end(), [](const VoltageEvent& e) { return e.worst == VoltageBand::Critical; });
        ImGui::PushStyleColor(ImGuiCol_Text, bandColor(critical ? VoltageBand::Critical : VoltageBand::Precarious));
        ImGui::TextWrapped("%s.", meter.voltageWarning(events, s).c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();

    if (ImGui::BeginTabBar("abas")) {
        if (ImGui::BeginTabItem("Ao vivo")) {
            drawLive(meter, s);
            ImGui::EndTabItem();
        }
        if (meter.map && ImGui::BeginTabItem("Gráficos")) {
            drawLiveChart(meter, s);
            ImGui::EndTabItem();
        }
        const auto flags = m_showConsumption ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
        m_showConsumption = false;
        if (ImGui::BeginTabItem("Consumo", nullptr, flags)) {
            drawConsumption(meter);
            ImGui::EndTabItem();
        }
        if (meter.map && meter.map->memoryPort && ImGui::BeginTabItem("Histórico")) {
            drawHistory(meter);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    if (back) m_selected = 0;
    drawRemoval(meter); // por último: pode excluir meter
}

void App::drawLive(const Meter& meter, const MeterSnapshot& s) {
    if (meter.map) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, {0, 0, 0, 0});
        ImGui::BeginChild("leituras");
        ImGui::PopStyleColor();
        // Distribui os grupos, na ordem do mapa, sempre na coluna mais curta.
        const auto groups = groupsOf(*meter.map);
        const int columns = std::clamp(static_cast<int>(ImGui::GetContentRegionAvail().x / px(350)), 1, 4);
        std::vector<std::vector<const Group*>> layout(static_cast<size_t>(columns));
        std::vector<size_t> heights(layout.size(), 0);
        for (const auto& g : groups) {
            const auto shortest = static_cast<size_t>(std::min_element(heights.begin(), heights.end()) - heights.begin());
            layout[shortest].push_back(&g);
            heights[shortest] += g.parameters.size() + 2; // título e margens
        }
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {px(6), 0});
        if (ImGui::BeginTable("cartoes", columns, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX)) {
            for (const auto& column : layout) {
                ImGui::TableNextColumn();
                for (const auto* g : column) drawCard(*meter.map, *g, s.last, s.state != MeterState::Online);
            }
            ImGui::EndTable();
        }
        ImGui::PopStyleVar();
        ImGui::EndChild();
    }
}

void App::drawRemoval(const Meter& meter) {
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({px(440), 0});
    if (!ImGui::BeginPopupModal("Excluir medidor", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) return;
    ImGui::TextWrapped("Excluir \"%s\" do cadastro?", meter.config.name.c_str());
    mutedText("Nada muda no medidor em si. O histórico de consumo fica guardado, e volta se você cadastrar de novo com o mesmo nome.");
    if (!m_removalError.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, color::bad);
        ImGui::TextWrapped("%s", m_removalError.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    bool removed = false;
    if (button("Excluir", ButtonKind::Danger)) {
        m_removalError = m_service->remove(meter.id); // meter deixa de ser válido se deu certo
        removed = m_removalError.empty();
    }
    ImGui::SameLine();
    if (button("Cancelar") || escapePressed() || removed) ImGui::CloseCurrentPopup();
    if (removed) m_selected = 0;
    ImGui::EndPopup();
}

} // namespace fasor::ui
