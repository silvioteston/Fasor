// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

// Janela "Sobre"

#include "app/Paths.h"
#include "app/Version.h"
#include "ui/App.h"
#include "ui/Theme.h"

#include "Icone64.h"

#include <GLFW/glfw3.h>

#include <utility>
#include <vector>

namespace fasor::ui {

namespace {

constexpr const char* kPopup = "##sobre";

ImTextureID iconTexture() {
    static const GLuint texture = [] {
        GLuint id = 0;
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, kIcone64);
        return id;
    }();
    return static_cast<ImTextureID>(texture);
}

std::string systemName() {
#ifdef _WIN32
    std::string name = "Windows";
#else
    std::string name = "Linux";
#endif
    const auto* gl = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    return name + ", OpenGL " + (gl ? gl : "?");
}

} // namespace

void App::drawAbout() {
    if (m_openAbout) {
        ImGui::OpenPopup(kPopup);
        m_openAbout = false;
        m_aboutCopied = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({px(600), 0});
    if (!ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) return;

    ImGui::Image(iconTexture(), {px(64), px(64)});
    ImGui::SameLine(0, px(16));
    ImGui::BeginGroup();
    title("Fasor");
    mutedText("Leitor de multimedidores de energia via Modbus TCP");
    ImGui::EndGroup();
    ImGui::Dummy({0, px(6)});

    const std::vector<std::pair<const char*, std::string>> rows{
        {"Versão", appVersion()},
        {"Commit", appCommit()},
        {"Sistema", systemName()},
        {"Pasta", toUtf8(m_dir)},
        {"Desenvolvimento", "Silvio Teston (silvioteston@gmail.com)"},
        {"Coautoria", "Claude Opus 5.5 (Anthropic)"},
        {"Licença", "GNU GPL versão 3. Software livre, sem nenhuma garantia. Código-fonte: github.com/silvioteston/Fasor"},
        {"Bibliotecas", "Dear ImGui, ImPlot, GLFW, SQLite, yaml-cpp e fonte Roboto"},
    };
    if (ImGui::BeginTable("dados", 2)) {
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, px(130));
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch);
        for (const auto& [label, value] : rows) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            mutedText(label);
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", value.c_str());
        }
        ImGui::EndTable();
    }
    ImGui::Dummy({0, px(6)});

    if (button("Fechar", ButtonKind::Primary) || escapePressed()) ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    if (button(m_aboutCopied ? "Copiado" : "Copiar dados")) {
        std::string text = "Fasor\n";
        for (const auto& [label, value] : rows) text += std::string(label) + ": " + value + "\n";
        ImGui::SetClipboardText(text.c_str());
        m_aboutCopied = true;
    }
    ImGui::EndPopup();
}

} // namespace fasor::ui
