#include "medidor/MeterWorker.h"

#include <algorithm>

namespace fasor {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

MeterWorker::MeterWorker(std::shared_ptr<const RegisterMap> map, MeterConnection connection,
                         std::chrono::milliseconds interval, Generation generation)
    : m_reader(std::move(map), std::move(connection)), m_polarity(generation),
      m_thread([this, interval](std::stop_token stop) { run(stop, interval); }) {}

MeterSnapshot MeterWorker::snapshot() const {
    std::lock_guard lock(m_mutex);
    return m_snapshot;
}

void MeterWorker::keepFresh(std::chrono::milliseconds maxAge) {
    {
        std::lock_guard lock(m_mutex);
        if (m_refresh || m_snapshot.state != MeterState::Online || Clock::now() - m_snapshot.lastAt <= maxAge) return;
        m_refresh = true;
    }
    m_wake.notify_one();
}

void MeterWorker::setPaused(bool paused) {
    {
        std::lock_guard lock(m_mutex);
        m_paused = paused;
    }
    m_wake.notify_one();
}

void MeterWorker::run(std::stop_token stop, std::chrono::milliseconds interval) {
    // Com o medidor fora, espaça as tentativas até 1 min: o CCK segura por minutos uma conexão que caiu sem
    // ser encerrada, e nesse tempo recusa as novas.
    const std::chrono::milliseconds retry = std::clamp<std::chrono::milliseconds>(interval, 5s, 30s);
    int failures = 0;
    auto next = Clock::now();

    while (!stop.stop_requested()) {
        Reading reading;
        const auto status = m_reader.read(reading);
        const auto now = Clock::now();

        std::unique_lock lock(m_mutex);
        if (status == NetStatus::Ok) {
            failures = 0;
            m_polarity.add(m_reader.map(), reading, now);
            m_snapshot = {MeterState::Online, {}, std::move(reading), now, m_polarity.phases()};
            next = std::max(next + interval, now);
        } else if (status == NetStatus::Exception) {
            failures = 0;
            m_snapshot.state = MeterState::ModbusError;
            m_snapshot.message = m_reader.lastError();
            next = now + std::min<std::chrono::milliseconds>(interval, 5s); // pode ser passageiro: o CCK ocupado responde "falha interna"
        } else if (++failures == 1) {
            // A primeira leitura depois de conectar às vezes se perde: tenta de novo antes de avisar.
            next = now;
            continue;
        } else {
            m_snapshot.state = MeterState::Offline;
            m_snapshot.message = m_reader.lastError();
            if (status == NetStatus::ConnectionLost && failures > 3)
                m_snapshot.message += ". Outro programa pode estar usando o medidor, ou uma conexão anterior ainda não foi liberada: aguarde alguns minutos";
            next = now + std::min<std::chrono::milliseconds>(retry * (1 << std::min(failures - 2, 4)), 1min);
        }
        if (m_wake.wait_until(lock, stop, next, [this] { return m_refresh; })) next = Clock::now();
        if (m_paused) {
            m_wake.wait(lock, stop, [this] { return !m_paused; });
            next = Clock::now();
        }
        m_refresh = false;
    }
    m_finished = true;
}

} // namespace fasor
