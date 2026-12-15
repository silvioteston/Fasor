#pragma once

#include "app/MeterService.h"

namespace fasor {

// Relatório mensal em HTML, sem arquivos externos, com folhas A4 prontas para imprimir.
// Uma folha por medidor com leitura no mês. Com overview, a primeira folha lista todos.
std::string monthlyReport(const std::vector<const Meter*>& meters, const Month& month, bool overview, LocalTime now);

} // namespace fasor
