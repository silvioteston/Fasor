#pragma once

namespace fasor {

// Toca o som de aviso do sistema, sem esperar. No Linux depende do canberra-gtk-play; sem ele, não há som.
void playAlarm();

} // namespace fasor
