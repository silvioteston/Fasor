// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "ui/App.h"

#include "ui/Theme.h"

#include <utility>

namespace fasor::ui {

App::App(const std::filesystem::path& dir) : m_dir(dir) {
    try {
        m_service = std::make_unique<MeterService>(dir);
    } catch (const std::exception& e) {
        m_fatal = e.what();
    }
}

void App::frame() {
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::Begin("Fasor", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar();

    if (!m_service) {
        drawFatal();
    } else {
        m_service->update();
        checkAlarm();
        const Meter* selected = m_service->find(m_selected);
        refreshDatalog();
        if (m_datalog.visible) drawDatalog();
        else if (m_alerts.visible) drawAlerts();
        else if (selected) drawDetail(*selected);
        else {
            drawHeader();
            drawList();
        }
        drawForm();
        drawClosingForm();
        drawDatalogForm();
        drawAbout();
        drawExit();
    }
    rememberPopups();
    ImGui::End();
}

void App::background() {
    if (!m_service) return;
    m_service->update();
    checkAlarm();
}

void App::drawHeader() {
    title("Medidores");
    const char* add = "Novo medidor";
    const char* about = "Sobre";
    const float aboutX = ImGui::GetContentRegionMax().x - buttonWidth(about);
    const char* log = "Datalog";
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const char* alerts = "Alertas";
    ImGui::SameLine(aboutX - 3 * gap - buttonWidth(add) - buttonWidth(log) - buttonWidth(alerts));
    if (button(alerts)) m_alerts.visible = true;
    ImGui::SameLine(aboutX - 2 * gap - buttonWidth(add) - buttonWidth(log));
    if (button(log)) m_datalog.visible = true;
    ImGui::SameLine(aboutX - gap - buttonWidth(add));
    ImGui::BeginDisabled(m_service->maps().empty());
    if (button(add, ButtonKind::Primary)) openForm(nullptr);
    ImGui::EndDisabled();
    ImGui::SameLine(aboutX);
    if (button(about)) m_openAbout = true;
    ImGui::Spacing();
}

void App::requestExit() {
    if (m_service && m_service->datalog() && m_service->datalog()->recording()) m_askExit = true;
    else m_exit = true;
}

void App::drawExit() {
    if (std::exchange(m_askExit, false)) ImGui::OpenPopup("Fechar o Fasor");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({px(460), 0});
    if (!ImGui::BeginPopupModal("Fechar o Fasor", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) return;
    ImGui::TextWrapped("Há um datalog gravando, e ele só grava com o Fasor aberto.");
    ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
    ImGui::TextWrapped("Se fechar, ele continua quando você abrir de novo, com um vazio no meio. Para só tirar da frente, minimize a janela.");
    ImGui::PopStyleColor();
    ImGui::Spacing();
    if (button("Fechar mesmo assim", ButtonKind::Danger)) m_exit = true;
    ImGui::SameLine();
    if (button("Cancelar") || escapePressed()) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void App::drawFatal() {
    title("Não foi possível abrir os dados");
    ImGui::Spacing();
    ImGui::PushTextWrapPos(px(640));
    ImGui::TextWrapped("%s.", m_fatal.c_str());
    ImGui::Spacing();
    ImGui::TextWrapped("Nada foi alterado. Os dados ficam no arquivo fasor.db, ao lado do programa. Se ele estiver danificado, feche o "
                       "Fasor, troque-o pela cópia mais recente da pasta copias, com o nome fasor.db, e abra de novo.");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    if (button("Fechar", ButtonKind::Primary)) m_exit = true;
}

void App::openForm(const Meter* meter) {
    m_form = {};
    m_form.opening = true;
    if (meter) {
        m_form.id = meter->id;
        m_form.config = meter->config;
    } else if (!m_service->maps().empty()) {
        const auto& first = m_service->maps().front();
        m_form.config.map = first.key;
        m_form.config.model = first.map->models.front();
        m_form.config.port = first.map->port;
        m_form.config.unit = first.map->unit;
    }
}

} // namespace fasor::ui
