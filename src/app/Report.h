// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "app/MeterService.h"

namespace fasor {

// Relatório de um ciclo em HTML, sem arquivos externos: uma folha A4 pronta para imprimir.
// closing é a leitura que fechou o ciclo, em meter.log.
std::string monthlyReport(const Meter& meter, const Closing& closing, LocalTime now);

} // namespace fasor
