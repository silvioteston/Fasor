// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "consumo/LocalTime.h"
#include "rede/TcpClient.h"

#include <span>
#include <vector>

namespace fasor {

// Protocolo próprio da CCK (porta 5003), decifrado de capturas do software do fabricante. O formato está em
// tools/cck_protocolo.py. SÓ LEITURA: monta apenas os pedidos observados. Não acrescentar comandos por
// tentativa, porque algum pode zerar ou reprogramar o medidor.
class CckClient : public TcpClient {
public:
    struct Now {
        LocalTime clock{};  // relógio do medidor
        double energy = 0;  // Wh no secundário desde o início do intervalo de 15 minutos em curso
    };
    static constexpr int kIntervalsPerDay = 288; // de 5 minutos

    explicit CckClient(uint8_t address) : m_address(address) {}

    NetStatus readNow(Now& now);
    // Primeiro dia guardado na memória de massa, que inclui o dia de hoje.
    NetStatus readFirstDay(std::chrono::local_days& first);
    // Um valor bruto por intervalo, a partir de 00:00. code é um dos de kMemoryValues. No dia corrente, só os intervalos já fechados.
    NetStatus readDay(std::chrono::local_days day, uint8_t code, std::vector<uint16_t>& values);

    // Quadro completo de um pedido. Público para os testes.
    static std::vector<uint8_t> frame(uint8_t address, uint8_t command, std::span<const uint8_t> data);

private:
    // answer recebe o que vem depois do endereço e do comando.
    NetStatus ask(uint8_t command, std::span<const uint8_t> data, std::vector<uint8_t>& answer);

    uint8_t m_address;
};

} // namespace fasor
