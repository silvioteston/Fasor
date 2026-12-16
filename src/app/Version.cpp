// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "app/Version.h"

#include "Versao.h"

namespace fasor {

std::string appVersion() { return FASOR_VERSAO; }

std::string appCommit() {
    const std::string commit = FASOR_COMMIT;
    if (commit.empty()) return "não identificado";
    return commit + ", de " FASOR_COMMIT_DATA + (FASOR_ALTERADO ? ", com alterações locais" : "");
}

} // namespace fasor
