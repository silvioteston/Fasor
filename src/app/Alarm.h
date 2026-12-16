// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

namespace fasor {

// Toca o som de aviso do sistema, sem esperar. No Linux depende do canberra-gtk-play; sem ele, não há som.
void playAlarm();

} // namespace fasor
