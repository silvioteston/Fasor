#include "medidor/MeterReader.h"

namespace fasor {

MeterReader::MeterReader(std::shared_ptr<const RegisterMap> map, MeterConnection connection)
    : m_map(std::move(map)), m_connection(std::move(connection)) {}

ModbusStatus MeterReader::read(Reading& reading) {
    if (!m_client.isConnected()) {
        const auto st = m_client.connect(m_connection.host, m_connection.port, m_connection.timeoutMs);
        if (st != ModbusStatus::Ok) return st;
    }

    const auto begin = std::chrono::steady_clock::now();
    std::vector<std::vector<uint8_t>> data(m_map->blocks.size());
    for (size_t i = 0; i < data.size(); ++i) {
        const auto& block = m_map->blocks[i];
        const auto st = m_client.readRegisters(m_map->function, m_connection.unit, block.start, block.count, data[i]);
        if (st != ModbusStatus::Ok) return st;
    }
    reading.responseMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - begin).count());
    reading.time = std::chrono::system_clock::now();
    reading.values = m_map->decode(data, m_connection.rtc, m_connection.rtp);
    return ModbusStatus::Ok;
}

} // namespace fasor
