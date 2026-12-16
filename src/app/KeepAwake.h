// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

namespace fasor {

// Enquanto ligado, o computador não suspende por inatividade (a tela pode apagar). Usar sempre na mesma thread:
// no Windows, o pedido é da thread. No Linux depende do systemd-inhibit; sem ele, não tem efeito.
class KeepAwake {
public:
    ~KeepAwake() { set(false); }
    void set(bool on);

private:
    bool m_on = false;
    int m_child = 0;
};

} // namespace fasor
