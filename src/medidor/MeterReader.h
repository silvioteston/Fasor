// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "medidor/RegisterMap.h"
#include "medidor/TransformerRatio.h"
#include "modbus/ModbusClient.h"

#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace fasor {

struct MeterConnection {
    std::string host;
    uint16_t port = 502;
    uint8_t unit = 1;
    int timeoutMs = 1000;
    double rtc = 1.0; // do cadastro: usadas só se o medidor não tiver as suas
    double rtp = 1.0;
};

struct Reading {
    std::chrono::system_clock::time_point time;
    std::vector<double> values; // na ordem de RegisterMap::parameters
    TransformerRatio rtc, rtp;  // as aplicadas a values
    int responseMs = 0;
};

// Lê um medidor, reconectando quando necessário.
class MeterReader {
public:
    MeterReader(std::shared_ptr<const RegisterMap> map, MeterConnection connection);

    NetStatus read(Reading& reading);
    const std::string& lastError() const { return m_client.lastError(); }
    const RegisterMap& map() const { return *m_map; }

private:
    NetStatus ensureConnected();
    void refreshRatios();

    std::shared_ptr<const RegisterMap> m_map;
    MeterConnection m_connection;
    ModbusClient m_client;
    TransformerRatio m_rtc, m_rtp;
    bool m_ratiosKnown = false; // o medidor já informou as dele
    int m_ratioFailures = 0;
    std::chrono::steady_clock::time_point m_nextRatios{};
};

} // namespace fasor
