#pragma once

#include "app/MeterService.h"

namespace fasor {

// Relatório mensal de um medidor em HTML, sem arquivos externos: uma folha A4 pronta para imprimir.
// Sem leitura no mês, sai sem a folha.
std::string monthlyReport(const Meter& meter, const Month& month, LocalTime now);

} // namespace fasor
