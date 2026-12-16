// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "ui/MonthlyChart.h"

#include "app/Format.h"
#include "consumo/LocalTime.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>

namespace fasor::ui {

namespace {

constexpr ImVec4 kCurrent{0.224f, 0.529f, 0.898f, 1.0f};  // #3987e5
constexpr ImVec4 kPrevious{0.400f, 0.430f, 0.470f, 1.0f}; // cinza: contexto, não outra categoria
constexpr const char* kShortNames[] = {"jan", "fev", "mar", "abr", "mai", "jun", "jul", "ago", "set", "out", "nov", "dez"};

// Passo "redondo" (1, 2 ou 5 x 10^n) que divide o máximo em até 4 partes
double niceStep(double maximum) {
    if (!(maximum > 0)) return 1;
    const double raw = maximum / 4;
    const double base = std::pow(10.0, std::floor(std::log10(raw)));
    for (const double m : {1.0, 2.0, 5.0}) if (raw <= m * base) return m * base;
    return 10 * base;
}

void legendEntry(const char* text, const ImVec4& fill) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float size = px(11), line = ImGui::GetTextLineHeight();
    ImGui::GetWindowDrawList()->AddRectFilled({at.x, at.y + (line - size) / 2}, {at.x + size, at.y + (line + size) / 2},
                                              ImGui::GetColorU32(fill), px(2));
    ImGui::Dummy({size, line});
    ImGui::SameLine(0, px(6));
    mutedText(text);
}

} // namespace

void drawMonthlyChart(const char* id, int year, const MonthlyBars& current, const MonthlyBars& previous,
                      const char* unit, float height) {
    double maximum = 0;
    bool hasPrevious = false;
    int highest = -1;
    for (int i = 0; i < 12; ++i) {
        const auto& c = current[static_cast<size_t>(i)];
        const auto& p = previous[static_cast<size_t>(i)];
        if (c.value > 0 && (highest < 0 || c.value > current[static_cast<size_t>(highest)].value)) highest = i;
        if (!std::isnan(c.value)) maximum = std::max(maximum, c.value);
        if (!std::isnan(p.value)) {
            maximum = std::max(maximum, p.value);
            hasPrevious = true;
        }
    }

    mutedText((std::string(unit) + " por mês").c_str());
    if (hasPrevious) {
        ImGui::SameLine(0, px(20));
        legendEntry(std::to_string(year).c_str(), kCurrent);
        ImGui::SameLine(0, px(14));
        legendEntry(std::to_string(year - 1).c_str(), kPrevious);
    }

    const double step = niceStep(maximum);
    const double top = maximum > 0 ? std::ceil(maximum / step) * step : 1;
    const int decimals = step < 1 ? static_cast<int>(std::ceil(-std::log10(step) - 1e-9)) : 0;

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 size{ImGui::GetContentRegionAvail().x, height};
    ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    auto* draw = ImGui::GetWindowDrawList();
    const float line = ImGui::GetTextLineHeight();
    const ImU32 ink = ImGui::GetColorU32(color::text), mutedInk = ImGui::GetColorU32(color::muted);
    const ImU32 grid = ImGui::GetColorU32(ImGuiCol_Border);

    const float left = origin.x + ImGui::CalcTextSize(formatNumber(top, decimals).c_str()).x + px(10);
    const float right = origin.x + size.x;
    const float high = origin.y + line + px(6); // espaço do rótulo sobre a maior coluna
    const float base = origin.y + size.y - line - px(8);
    const auto yOf = [&](double value) { return base - static_cast<float>(value / top) * (base - high); };

    for (double tick = 0; tick <= top * 1.0001; tick += step) {
        const float y = std::round(yOf(tick)) + 0.5f;
        draw->AddLine({left, y}, {right, y}, grid, 1.0f);
        const auto text = formatNumber(tick, decimals);
        draw->AddText({left - px(10) - ImGui::CalcTextSize(text.c_str()).x, y - line / 2}, mutedInk, text.c_str());
    }

    const float slot = (right - left) / 12;
    const float gap = px(2);
    const float width = std::floor(std::min(px(24), (slot * 0.72f - gap) / (hasPrevious ? 2 : 1)));
    const int hover = hovered ? static_cast<int>((ImGui::GetIO().MousePos.x - left) / slot) : -1;

    const auto bar = [&](float x, double value, ImU32 fill) {
        if (!(value > 0)) return;
        const float y = std::min(yOf(value), base - 1); // um valor minúsculo ainda aparece
        draw->AddRectFilled({x, y}, {x + width, base}, fill, std::min(px(4), (base - y)), ImDrawFlags_RoundCornersTop);
    };
    for (int i = 0; i < 12; ++i) {
        const auto& c = current[static_cast<size_t>(i)];
        const auto& p = previous[static_cast<size_t>(i)];
        const float center = left + slot * (static_cast<float>(i) + 0.5f);
        if (i == hover) draw->AddRectFilled({center - slot / 2, high}, {center + slot / 2, base}, IM_COL32(255, 255, 255, 12), px(4));

        const float start = hasPrevious ? center - width - gap / 2 : center - width / 2;
        const float x = hasPrevious ? start + width + gap : start;
        if (hasPrevious) bar(start, p.value, ImGui::GetColorU32(kPrevious));
        bar(x, c.value, ImGui::GetColorU32(kCurrent));
        if (!std::isnan(c.value)) {
            std::string label = i == highest ? formatNumber(c.value, decimals) : "";
            if (c.unsure) label += label.empty() ? "!" : " !";
            const float w = ImGui::CalcTextSize(label.c_str()).x;
            // Com dois anos, começa na própria coluna para não cair sobre a do ano anterior.
            const float at = std::clamp(hasPrevious && i == highest ? x : x + width / 2 - w / 2, left, right - w);
            draw->AddText({at, yOf(std::max(0.0, c.value)) - line - px(3)}, ink, label.c_str());
        }
        const char* name = kShortNames[i];
        draw->AddText({center - ImGui::CalcTextSize(name).x / 2, base + px(6)}, i == hover ? ink : mutedInk, name);
    }

    if (hover >= 0 && hover < 12 && ImGui::GetIO().MousePos.x >= left) {
        const auto& c = current[static_cast<size_t>(hover)];
        const auto& p = previous[static_cast<size_t>(hover)];
        if (!std::isnan(c.value) || !std::isnan(p.value)) {
            ImGui::BeginTooltip();
            mutedText(monthName(hover + 1));
            const auto row = [&](int y, const MonthlyBar& b, const ImVec4& fill) {
                legendEntry(std::to_string(y).c_str(), fill);
                ImGui::SameLine(0, px(12));
                ImGui::TextUnformatted(std::isnan(b.value) ? "sem dado" : (formatNumber(b.value, 2) + " " + unit).c_str());
            };
            row(year, c, kCurrent);
            if (hasPrevious) row(year - 1, p, kPrevious);
            if (!std::isnan(c.value) && p.value > 0) {
                const double change = (c.value / p.value - 1) * 100;
                ImGui::Text("%s%s %% em relação a %d", change > 0 ? "+" : "", formatNumber(change, 1).c_str(), year - 1);
            }
            if (!c.detail.empty()) ImGui::TextUnformatted(c.detail.c_str());
            ImGui::EndTooltip();
        }
    }
}

} // namespace fasor::ui
