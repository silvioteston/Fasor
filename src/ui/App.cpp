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
        const Meter* selected = m_service->find(m_selected);
        if (selected) drawDetail(*selected);
        else {
            drawNavigation();
            if (m_monthly) drawMonthly();
            else drawList();
        }
        drawForm();
        drawClosingForm();
        drawAbout();
    }
    ImGui::End();
}

void App::drawNavigation() {
    const auto tab = [&](const char* label, bool active) {
        ImGui::PushStyleColor(ImGuiCol_Text, active ? color::text : color::muted);
        ImGui::PushStyleColor(ImGuiCol_Button, {0, 0, 0, 0});
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
        const bool pressed = ImGui::Button(label);
        ImGui::PopFont();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
        if (active) {
            const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRectFilled({a.x + px(8), b.y - px(2)}, {b.x - px(8), b.y}, ImGui::GetColorU32(color::accent));
        }
        return pressed;
    };
    if (tab("Medidores", !m_monthly)) m_monthly = false;
    ImGui::SameLine();
    ImGui::BeginDisabled(m_service->meters().empty());
    if (tab("Fechamento mensal", m_monthly)) m_monthly = true;
    ImGui::EndDisabled();
    if (m_service->meters().empty()) m_monthly = false;
    const char* about = "Sobre";
    const float aboutX = ImGui::GetContentRegionMax().x - buttonWidth(about);
    if (!m_monthly) {
        const char* add = "Novo medidor";
        ImGui::SameLine(aboutX - ImGui::GetStyle().ItemSpacing.x - buttonWidth(add));
        ImGui::BeginDisabled(m_service->maps().empty());
        if (button(add, ButtonKind::Primary)) openForm(nullptr);
        ImGui::EndDisabled();
    }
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
