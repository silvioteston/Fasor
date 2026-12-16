// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "ui/Theme.h"

#include "RobotoMedium.h"

#include <imgui_internal.h>

#include <algorithm>

namespace fasor::ui {

namespace {
float g_scale = 1.0f;
int g_popups = 0; // abertos no fim do quadro anterior
constexpr float kFontSize = 17.0f;
}

float px(float value) { return value * g_scale; }

void applyTheme(float scale) {
    g_scale = scale;
    ImFontConfig font;
    font.FontDataOwnedByAtlas = false;
    ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kRobotoMedium),
                                               static_cast<int>(sizeof(kRobotoMedium)), 0.0f, &font);

    auto& s = ImGui::GetStyle();
    s.FontSizeBase = kFontSize;
    s.WindowPadding = {20, 16};
    s.FramePadding = {10, 7};
    s.CellPadding = {10, 7};
    s.ItemSpacing = {10, 8};
    s.ItemInnerSpacing = {8, 6};
    s.ScrollbarSize = 13;
    s.WindowBorderSize = 0;
    s.ChildBorderSize = 1;
    s.PopupBorderSize = 1;
    s.FrameBorderSize = 1;
    s.ChildRounding = 8;
    s.PopupRounding = 8;
    s.WindowRounding = 8;
    s.FrameRounding = 5;
    s.ScrollbarRounding = 6;

    auto* c = s.Colors;
    const ImVec4 background{0.075f, 0.086f, 0.102f, 1.0f}, panel{0.110f, 0.125f, 0.145f, 1.0f};
    const ImVec4 field{0.145f, 0.165f, 0.190f, 1.0f}, hover{0.190f, 0.215f, 0.250f, 1.0f};
    const ImVec4 line{0.215f, 0.240f, 0.275f, 1.0f};
    c[ImGuiCol_Text] = color::text;
    c[ImGuiCol_TextDisabled] = color::muted;
    c[ImGuiCol_WindowBg] = background;
    c[ImGuiCol_ChildBg] = panel;
    c[ImGuiCol_PopupBg] = panel;
    c[ImGuiCol_Border] = line;
    c[ImGuiCol_FrameBg] = field;
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_FrameBgActive] = hover;
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = panel;
    c[ImGuiCol_ScrollbarBg] = {0, 0, 0, 0};
    c[ImGuiCol_ScrollbarGrab] = line;
    c[ImGuiCol_Button] = field;
    c[ImGuiCol_ButtonHovered] = hover;
    c[ImGuiCol_ButtonActive] = line;
    c[ImGuiCol_Header] = hover;
    c[ImGuiCol_HeaderHovered] = {0.160f, 0.185f, 0.220f, 1.0f};
    c[ImGuiCol_HeaderActive] = hover;
    c[ImGuiCol_Separator] = line;
    c[ImGuiCol_CheckMark] = color::text;
    c[ImGuiCol_Tab] = {0, 0, 0, 0};
    c[ImGuiCol_TabHovered] = hover;
    c[ImGuiCol_TabSelected] = field;
    c[ImGuiCol_TabSelectedOverline] = color::accent;
    c[ImGuiCol_TableHeaderBg] = panel;
    c[ImGuiCol_TableBorderLight] = c[ImGuiCol_TableBorderStrong] = line;
    c[ImGuiCol_NavCursor] = color::accent;
    c[ImGuiCol_PlotHistogram] = color::accent; // barra de progresso
    c[ImGuiCol_ModalWindowDimBg] = {0, 0, 0, 0.55f};

    s.ScaleAllSizes(scale);
    s.FontScaleDpi = scale;
}

bool button(const char* label, ButtonKind kind) {
    int colors = 0;
    if (kind == ButtonKind::Primary) {
        ImGui::PushStyleColor(ImGuiCol_Button, color::accent);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0.26f, 0.55f, 0.93f, 1.0f});
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, {0.16f, 0.42f, 0.78f, 1.0f});
        ImGui::PushStyleColor(ImGuiCol_Text, {1, 1, 1, 1});
        colors = 4;
    } else if (kind == ButtonKind::Danger) {
        ImGui::PushStyleColor(ImGuiCol_Button, {0.70f, 0.22f, 0.21f, 1.0f});
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0.79f, 0.27f, 0.26f, 1.0f});
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, {0.60f, 0.18f, 0.17f, 1.0f});
        ImGui::PushStyleColor(ImGuiCol_Text, {1, 1, 1, 1});
        colors = 4;
    }
    const bool pressed = ImGui::Button(label);
    ImGui::PopStyleColor(colors);
    return pressed;
}

float buttonWidth(const char* label) {
    return ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2;
}

// O ImGui fecha a lista no começo do quadro: sem o estado anterior, pareceria que não havia nada aberto.
bool escapePressed() {
    const auto& c = *ImGui::GetCurrentContext();
    return ImGui::IsKeyPressed(ImGuiKey_Escape) && !c.ActiveIdPreviousFrame && std::max(g_popups, c.OpenPopupStack.Size) <= c.BeginPopupStack.Size;
}
void rememberPopups() { g_popups = ImGui::GetCurrentContext()->OpenPopupStack.Size; }

void title(const char* text) {
    ImGui::PushFont(nullptr, kFontSize * 1.4f);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
}

void mutedText(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

const char* stateName(MeterState state) {
    switch (state) {
        case MeterState::Connecting:  return "Conectando";
        case MeterState::Online:      return "Online";
        case MeterState::Offline:     return "Sem resposta";
        case MeterState::ModbusError: return "Erro Modbus";
        case MeterState::Disabled:    return "Desativado";
    }
    return "";
}

ImVec4 stateColor(MeterState state) {
    switch (state) {
        case MeterState::Connecting:  return color::muted;
        case MeterState::Online:      return color::good;
        case MeterState::Offline:     return color::bad;
        case MeterState::ModbusError: return color::warning;
        case MeterState::Disabled:    return color::muted;
    }
    return color::muted;
}

ImVec4 bandColor(VoltageBand band) {
    return band == VoltageBand::Critical ? color::bad : band == VoltageBand::Precarious ? color::warning : color::text;
}

void stateLabel(MeterState state) {
    const float size = ImGui::GetTextLineHeight();
    const float radius = px(4.5f);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddCircleFilled({at.x + radius, at.y + size * 0.5f + px(0.5f)}, radius,
                                                ImGui::GetColorU32(stateColor(state)));
    ImGui::Dummy({radius * 2, size});
    ImGui::SameLine(0, px(7));
    ImGui::TextUnformatted(stateName(state));
}

void rightText(const char* text) {
    const float free = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(text).x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, free));
    ImGui::TextUnformatted(text);
}

} // namespace fasor::ui
