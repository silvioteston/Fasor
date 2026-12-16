// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "ui/App.h"
#include "ui/Theme.h"

#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cstdio>

namespace fasor::ui {

namespace {

constexpr const char* kPopup = "##cadastro";

// Linha "rótulo | campo", com ajuda ou erro embaixo.
class Fields {
public:
    explicit Fields(const std::map<std::string, std::string>& errors) : m_errors(errors) {}

    void begin(const char* label) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-FLT_MIN);
    }

    void end(const char* key, const char* help = nullptr) {
        if (const auto it = m_errors.find(key); it != m_errors.end()) {
            ImGui::PushStyleColor(ImGuiCol_Text, color::bad);
            ImGui::TextWrapped("%s", it->second.c_str());
            ImGui::PopStyleColor();
        } else if (help) {
            mutedText(help);
        }
    }

    void text(const char* label, const char* key, std::string& value, const char* help = nullptr) {
        begin(label);
        ImGui::InputText(id(key), &value);
        end(key, help);
    }

    // Texto livre, com uma lista de sugestões na seta ao lado.
    void textWithOptions(const char* label, const char* key, std::string& value, const std::vector<std::string>& options) {
        begin(label);
        const float width = ImGui::GetContentRegionAvail().x, arrow = ImGui::GetFrameHeight();
        ImGui::SetNextItemWidth(width - arrow);
        ImGui::InputText(id(key), &value);
        ImGui::SameLine(0, 0);
        ImGui::BeginDisabled(options.empty());
        ImGui::SetNextWindowSizeConstraints({width, 0}, {width, ImGui::GetTextLineHeightWithSpacing() * 10});
        if (ImGui::BeginCombo((std::string(id(key)) + "_opcoes").c_str(), "", ImGuiComboFlags_NoPreview | ImGuiComboFlags_PopupAlignLeft)) {
            for (const auto& option : options)
                if (ImGui::Selectable(option.c_str(), option == value)) value = option;
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        end(key);
    }

    void integer(const char* label, const char* key, int& value, const char* help = nullptr) {
        begin(label);
        ImGui::InputInt(id(key), &value, 0);
        end(key, help);
    }

    const char* id(const char* key) {
        m_id = std::string("##") + key;
        return m_id.c_str();
    }

private:
    const std::map<std::string, std::string>& m_errors;
    std::string m_id;
};

bool section(const char* name) {
    ImGui::Spacing();
    mutedText(name);
    if (!ImGui::BeginTable(name, 2)) return false;
    ImGui::TableSetupColumn("rotulo", ImGuiTableColumnFlags_WidthFixed, px(125));
    ImGui::TableSetupColumn("campo", ImGuiTableColumnFlags_WidthStretch);
    return true;
}

} // namespace

void App::drawForm() {
    if (m_form.opening) ImGui::OpenPopup(kPopup);
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({px(860), std::min(px(650), viewport->WorkSize.y - px(24))});
    if (!ImGui::BeginPopupModal(kPopup, nullptr,
                                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
        return;

    auto& c = m_form.config;
    const bool first = m_form.opening;
    m_form.opening = false;
    title(m_form.id ? "Editar medidor" : "Novo medidor");

    const float footer = ImGui::GetFrameHeightWithSpacing() + px(10);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, {0, 0, 0, 0});
    ImGui::BeginChild("campos", {0, -footer});
    ImGui::PopStyleColor();
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {px(4), px(4)});
    Fields f(m_form.errors);
    const auto currentMap = [&]() -> const RegisterMap* {
        for (const auto& entry : m_service->maps()) if (entry.key == c.map) return entry.map.get();
        return nullptr;
    };

    // Esquerda: o que é e como mede. Direita: como se comunica.
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {px(14), 0});
    const bool columns = ImGui::BeginTable("colunas", 2, ImGuiTableFlags_SizingStretchSame);
    ImGui::PopStyleVar();
    if (columns) ImGui::TableNextColumn();

    if (section("Identificação")) {
        if (first) ImGui::SetKeyboardFocusHere();
        f.text("Nome", "nome", c.name);
        std::vector<std::string> campuses; // os já cadastrados: a lista de medidores vem em ordem de campus
        for (const auto& m : m_service->meters())
            if (!m.config.campus.empty() && (campuses.empty() || campuses.back() != m.config.campus)) campuses.push_back(m.config.campus);
        f.textWithOptions("Campus", "campus", c.campus, campuses);
        f.text("Local", "local", c.location);
        ImGui::EndTable();
    }
    if (section("Medição")) {
        const RegisterMap* map = currentMap();
        if (map && !map->usesRatios()) {
            f.begin("RTC e RTP");
            ImGui::AlignTextToFramePadding();
            ImGui::TextWrapped("Programadas no medidor");
            f.end("rtc", "Este modelo já informa os valores finais");
        } else {
            const bool fallback = map && map->ratios;
            f.text("RTC (TC)", "rtc", c.rtc, fallback ? "Só se o medidor não tiver" : "Ex.: 200/5 ou 40. Sem TC externo, 1");
            f.text("RTP (TP)", "rtp", c.rtp, fallback ? "Só se o medidor não tiver" : "Ex.: 13800/115 ou 120. Sem TP, 1");
        }
        f.begin("Tensão nominal");
        const bool medium = c.system == kMediumVoltage;
        if (ImGui::BeginCombo("##sistema", medium ? "Média tensão" : (c.system + " V").c_str())) {
            for (const char* system : kLowVoltageSystems)
                if (ImGui::Selectable((std::string(system) + " V").c_str(), c.system == system)) c.system = system;
            if (ImGui::Selectable("Média tensão", medium)) c.system = kMediumVoltage;
            ImGui::EndCombo();
        }
        f.end("sistema");
        if (c.system == kMediumVoltage) {
            f.begin("Contratada (V)");
            ImGui::InputDouble(f.id("tensao_referencia"), &c.referenceV, 0, 0, "%.0f");
            f.end("tensao_referencia", "Fase-fase, por exemplo 13800");
        }
        f.begin("Tensões lidas");
        int kind = c.voltageKind == VoltageKind::PhasePhase ? 1 : 0;
        if (ImGui::Combo("##tensao_lida", &kind, "Fase-neutro\0Fase-fase\0"))
            c.voltageKind = kind ? VoltageKind::PhasePhase : VoltageKind::PhaseNeutral;
        f.end("tensao_lida");
        f.begin("Alerta de tensão");
        ImGui::Checkbox("Avisar fora da faixa do PRODIST", &c.voltageAlerts);
        f.end("alerta_tensao");
        f.begin("Geração própria");
        int generation = static_cast<int>(c.generation);
        if (ImGui::Combo("##geracao", &generation, "Não há\0Solar\0Outra (gerador, bateria)\0")) c.generation = static_cast<Generation>(generation);
        f.end("geracao", "Sem ela, potência negativa gera aviso");
        ImGui::EndTable();
    }
    if (columns) ImGui::TableNextColumn();
    if (section("Comunicação")) {
        f.begin("Modelo");
        if (ImGui::BeginCombo("##modelo", c.model.c_str(), ImGuiComboFlags_HeightLarge)) {
            for (const auto& entry : m_service->maps())
                for (const auto& model : entry.map->models) {
                    const bool selected = entry.key == c.map && model == c.model;
                    if (ImGui::Selectable((model + " (" + entry.map->brand + ")##" + entry.key).c_str(), selected)) {
                        // Porta e unit acompanham o modelo, a não ser que o usuário os tenha mudado.
                        const RegisterMap* before = currentMap();
                        if (!before || c.port == before->port) c.port = entry.map->port;
                        if (entry.map->memoryPort && (!before || !before->memoryPort || c.memoryPort == before->memoryPort)) c.memoryPort = entry.map->memoryPort;
                        if (!before || c.unit == before->unit) c.unit = entry.map->unit;
                        if (!entry.map->usesRatios()) c.rtc = c.rtp = "1"; // os campos deixam de aparecer
                        c.map = entry.key;
                        c.model = model;
                    }
                }
            ImGui::EndCombo();
        }
        f.end("modelo");
        f.text("IP", "host", c.host);
        f.integer("Porta", "porta", c.port);
        f.integer("Unit ID", "unit", c.unit);
        if (const auto* map = currentMap(); map && map->memoryPort) f.integer("Porta da memória", "porta_memoria", c.memoryPort, "Da memória de massa do medidor");
        f.integer("Intervalo (s)", "intervalo_s", c.intervalS, "De 1 a 3600 (1 hora)");
        ImGui::EndTable();
    }
    if (columns) ImGui::EndTable();
    ImGui::PopStyleVar();
    ImGui::EndChild();

    bool done = false;
    if (button("Salvar", ButtonKind::Primary)) {
        const int id = m_service->save(m_form.id, c, m_form.errors);
        if (id) {
            m_selected = id; // abre o detalhe, onde aparece o resultado da comunicação
            done = true;
        }
    }
    ImGui::SameLine();
    if (button("Cancelar") || escapePressed())
        done = true;
    if (!m_form.errors.empty()) {
        ImGui::SameLine();
        const auto general = m_form.errors.find("geral");
        ImGui::PushStyleColor(ImGuiCol_Text, color::bad);
        ImGui::AlignTextToFramePadding();
        ImGui::TextWrapped("%s", general != m_form.errors.end() ? general->second.c_str() : "Revise os campos marcados");
        ImGui::PopStyleColor();
    }
    if (done) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

} // namespace fasor::ui
