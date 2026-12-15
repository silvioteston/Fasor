#include "ui/App.h"

#include "ui/Theme.h"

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
        const Meter* selected = m_service->find(m_selected);
        if (selected) drawDetail(*selected);
        else {
            drawHeader();
            drawList();
        }
        drawForm();
        drawClosingForm();
        drawAbout();
    }
    ImGui::End();
}

void App::drawHeader() {
    title("Medidores");
    const char* add = "Novo medidor";
    const char* about = "Sobre";
    const float aboutX = ImGui::GetContentRegionMax().x - buttonWidth(about);
    ImGui::SameLine(aboutX - ImGui::GetStyle().ItemSpacing.x - buttonWidth(add));
    ImGui::BeginDisabled(m_service->maps().empty());
    if (button(add, ButtonKind::Primary)) openForm(nullptr);
    ImGui::EndDisabled();
    ImGui::SameLine(aboutX);
    if (button(about)) m_openAbout = true;
    ImGui::Spacing();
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
