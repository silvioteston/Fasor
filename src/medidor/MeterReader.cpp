// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "medidor/MeterReader.h"

#include <algorithm>
#include <thread>

namespace fasor {

using namespace std::chrono_literals;

MeterReader::MeterReader(std::shared_ptr<const RegisterMap> map, MeterConnection connection)
    : m_map(std::move(map)), m_connection(std::move(connection)) {
    const auto source = m_map->ratios ? TransformerRatio::Source::Unavailable : TransformerRatio::Source::NotOffered;
    m_rtc = configuredRatio(m_connection.rtc, source);
    m_rtp = configuredRatio(m_connection.rtp, source);
}

NetStatus MeterReader::ensureConnected() {
    if (m_client.isConnected()) return NetStatus::Ok;
    const auto st = m_client.connect(m_connection.host, m_connection.port, m_connection.timeoutMs);
    if (st == NetStatus::Ok) std::this_thread::sleep_for(std::chrono::milliseconds(m_map->settleMs));
    return st;
}

// Atualiza a RTC e a RTP a partir do medidor, uma vez por minuto. Uma falha aqui não derruba a
// leitura, e relações já conhecidas continuam valendo: trocar pelo cadastro no meio do caminho
// mudaria o consumo sem motivo.
void MeterReader::refreshRatios() {
    const auto now = std::chrono::steady_clock::now();
    if (!m_map->ratios || now < m_nextRatios) return;
    const auto& r = *m_map->ratios;
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (ensureConnected() != NetStatus::Ok) continue;
        std::vector<uint8_t> data;
        const auto st = m_client.readRegisters(m_map->function, m_connection.unit, r.block.start, r.block.count, data);
        if (st == NetStatus::Ok) {
            m_rtc = ratioFromDevice(m_map->decodeRatio(data, r.tc[0]), m_map->decodeRatio(data, r.tc[1]), m_connection.rtc);
            m_rtp = ratioFromDevice(m_map->decodeRatio(data, r.tp[0]), m_map->decodeRatio(data, r.tp[1]), m_connection.rtp);
            m_ratiosKnown = true;
            m_ratioFailures = 0;
            m_nextRatios = now + 1min;
            return;
        }
        if (st != NetStatus::Exception) continue;
        if (m_client.lastException() > 3) { // ocupado, como o CCK quando lê a memória de massa
            m_nextRatios = now + 3s;
            return;
        }
        break; // respondeu que não tem: insistir não adianta
    }
    // Um medidor que não responde a estes endereços custa um timeout por tentativa: espaça até 10 min.
    if (!m_ratiosKnown) m_ratioFailures = std::min(m_ratioFailures + 1, 10);
    m_nextRatios = now + std::max(m_ratioFailures, 1) * 1min;
}

NetStatus MeterReader::read(Reading& reading) {
    if (const auto st = ensureConnected(); st != NetStatus::Ok) return st;

    const auto begin = std::chrono::steady_clock::now();
    std::vector<std::vector<uint8_t>> data(m_map->blocks.size());
    for (size_t i = 0; i < data.size(); ++i) {
        const auto& block = m_map->blocks[i];
        const auto st = m_client.readRegisters(m_map->function, m_connection.unit, block.start, block.count, data[i]);
        if (st == NetStatus::Exception && block.optional) continue; // os parâmetros dele ficam sem valor
        if (st != NetStatus::Ok) return st;
    }
    reading.responseMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - begin).count());
    reading.time = std::chrono::system_clock::now();
    refreshRatios(); // só depois de o medidor responder
    reading.rtc = m_rtc;
    reading.rtp = m_rtp;
    reading.values = m_map->decode(data, m_rtc.value, m_rtp.value);
    return NetStatus::Ok;
}

} // namespace fasor
