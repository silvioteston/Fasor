// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "medidor/MeterWorker.h"
#include "medidor/VoltageLimits.h"

#include <imgui.h>

namespace fasor::ui {

namespace color {
inline constexpr ImVec4 text{0.91f, 0.92f, 0.94f, 1.0f};
inline constexpr ImVec4 muted{0.62f, 0.66f, 0.71f, 1.0f};
inline constexpr ImVec4 accent{0.20f, 0.49f, 0.87f, 1.0f};
inline constexpr ImVec4 good{0.30f, 0.76f, 0.52f, 1.0f};
inline constexpr ImVec4 warning{0.93f, 0.69f, 0.28f, 1.0f};
inline constexpr ImVec4 bad{0.96f, 0.45f, 0.42f, 1.0f};
} // namespace color

void applyTheme(float scale);

// Medida em pixels de projeto, convertida para a escala do monitor.
float px(float value);

enum class ButtonKind { Normal, Primary, Danger };
bool button(const char* label, ButtonKind kind = ButtonKind::Normal);
float buttonWidth(const char* label);

// Esc nesta janela ou diálogo. Falso se a tecla só fechou o que estava aberto por cima, ou só saiu de um campo.
bool escapePressed();
void rememberPopups(); // no fim de cada quadro, para escapePressed

void title(const char* text);
void mutedText(const char* text);

const char* stateName(MeterState state);
ImVec4 stateColor(MeterState state);
ImVec4 bandColor(VoltageBand band);
// Ponto colorido seguido do nome do estado: a cor nunca é a única indicação.
void stateLabel(MeterState state);

// Escreve à direita da célula ou coluna atual.
void rightText(const char* text);

} // namespace fasor::ui
