#include "cck/MemoryDownload.h"

namespace fasor {

using namespace std::chrono_literals;

namespace {

constexpr int kTimeoutMs = 8000, kAttempts = 3;
constexpr auto kRetryWait = 12s;

} // namespace

MemoryDownload::MemoryDownload(std::string host, uint16_t port, uint8_t address, LocalTime from)
    : m_host(std::move(host)), m_port(port), m_client(address), m_thread([this, from](std::stop_token stop) {
          run(stop, from);
          std::lock_guard lock(m_mutex);
          m_status.running = false;
          m_finished = true;
      }) {}

MemoryDownload::Status MemoryDownload::status() const {
    std::lock_guard lock(m_mutex);
    return m_status;
}

void MemoryDownload::fail(std::string message) {
    std::lock_guard lock(m_mutex);
    m_status.message = std::move(message);
}

void MemoryDownload::progress(int done, int total, std::string message) {
    std::lock_guard lock(m_mutex);
    m_status.done = done;
    m_status.total = total;
    m_status.message = std::move(message);
}

template <class Request> bool MemoryDownload::ask(std::stop_token stop, Request request) {
    for (int attempt = 1; !stop.stop_requested(); ++attempt) {
        if ((m_client.isConnected() || m_client.connect(m_host, m_port, kTimeoutMs) == NetStatus::Ok) && request() == NetStatus::Ok) return true;
        fail(m_client.lastError());
        if (attempt == kAttempts) return false;
        std::unique_lock lock(m_mutex);
        m_status.message += ". Tentando de novo";
        m_wake.wait_for(lock, stop, kRetryWait, [] { return false; });
    }
    return false;
}

void MemoryDownload::run(std::stop_token stop, LocalTime from) {
    using std::chrono::days;
    progress(0, 0, "Conectando");
    // O tempo real vem primeiro: assim, os intervalos até o de 15 minutos em curso já estão fechados.
    MassMemory memory;
    CckClient::Now now;
    if (!ask(stop, [&] { return m_client.readNow(now); })) return;
    {
        std::lock_guard lock(m_mutex);
        m_status.readAt = std::chrono::steady_clock::now();
    }
    memory.computer = toLocal(std::chrono::system_clock::now());
    memory.clock = now.clock;
    memory.until = quarterOf(now.clock);
    memory.pending = now.energy;

    std::chrono::local_days first;
    if (!ask(stop, [&] { return m_client.readFirstDay(first); })) return;
    const auto start = std::chrono::floor<days>(from);
    if (start < first) return fail("A memória do medidor começa em " + formatDate(first));
    if (from > memory.until) return fail("Escolha um horário até " + formatDateTime(memory.until).substr(0, 16) + ", no relógio do medidor");

    const auto today = std::chrono::floor<days>(memory.until);
    const int total = static_cast<int>((today - start).count()) + 1;
    for (auto day = start; day <= today; day += days(1)) {
        const auto needed = static_cast<size_t>((day < today ? std::chrono::seconds(days(1)) : memory.until - today) / MassMemory::kStep);
        if (!needed) break; // logo depois da meia-noite
        progress(static_cast<int>((day - start).count()), total, "Lendo " + formatDate(day));
        std::vector<uint16_t> energy, voltage;
        if (!ask(stop, [&] { return m_client.readDay(day, CckClient::Quantity::ActiveEnergy, energy); })) return;
        if (!ask(stop, [&] { return m_client.readDay(day, CckClient::Quantity::VoltageA, voltage); })) return;
        if (energy.size() < needed || voltage.size() < needed)
            return fail("O medidor informou só " + std::to_string(std::min(energy.size(), voltage.size())) + " dos " + std::to_string(needed) +
                        " intervalos de " + formatDate(day) + ". Tente de novo em um minuto");
        for (size_t i = 0; i < needed; ++i)
            memory.intervals.push_back({day + i * MassMemory::kStep, energy[i] * 0.1, voltage[i] * 0.01});
    }
    std::lock_guard lock(m_mutex);
    m_status.done = m_status.total = total;
    m_status.message.clear();
    m_status.result = std::move(memory);
}

} // namespace fasor
