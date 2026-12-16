// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "cck/MemoryDownload.h"

#include <algorithm>
#include <utility>

namespace fasor {

using namespace std::chrono_literals;

namespace {

constexpr int kTimeoutMs = 8000, kAttempts = 3;
constexpr std::chrono::seconds kRetryWait[]{3s, 12s};

} // namespace

MemoryDownload::MemoryDownload(std::string host, uint16_t port, uint8_t address, LocalTime from, Purpose purpose)
    : m_host(std::move(host)), m_port(port), m_client(address), m_purpose(purpose), m_thread([this, from](std::stop_token stop) {
          run(stop, from);
          m_client.disconnect(); // com ela aberta, o medidor derruba o Modbus
          std::lock_guard lock(m_mutex);
          m_status.running = false;
          m_finished = true;
      }) {}

MemoryDownload::Status MemoryDownload::status() const {
    std::lock_guard lock(m_mutex);
    return m_status;
}

std::vector<MemoryInterval> MemoryDownload::takeDays() {
    std::lock_guard lock(m_mutex);
    return std::exchange(m_days, {});
}

void MemoryDownload::fail(std::string message) {
    std::lock_guard lock(m_mutex);
    m_status.failed = true;
    m_status.message = std::move(message);
}

void MemoryDownload::progress(int done, int total, std::string message) {
    std::lock_guard lock(m_mutex);
    m_status.failed = false;
    m_status.done = done;
    m_status.total = total;
    m_status.message = std::move(message);
}

template <class Request> bool MemoryDownload::ask(std::stop_token stop, Request request) {
    for (int attempt = 1; !stop.stop_requested(); ++attempt) {
        const bool connected = m_client.isConnected() || m_client.connect(m_host, m_port, kTimeoutMs) == NetStatus::Ok;
        if (connected && request() == NetStatus::Ok) {
            std::lock_guard lock(m_mutex);
            m_status.failed = false;
            return true;
        }
        fail(m_client.lastError() + (connected ? "" : ". Confira a porta da memória no cadastro"));
        if (attempt == kAttempts) return false;
        std::unique_lock lock(m_mutex);
        m_status.message += ". Tentando de novo";
        m_wake.wait_for(lock, stop, kRetryWait[attempt - 1], [] { return false; });
    }
    return false;
}

bool MemoryDownload::readNow(std::stop_token stop, MassMemory& memory) {
    CckClient::Now now;
    if (!ask(stop, [&] { return m_client.readNow(now); })) return false;
    memory.readAt = std::chrono::steady_clock::now();
    memory.computer = toLocal(std::chrono::system_clock::now());
    memory.clock = now.clock;
    memory.until = quarterOf(now.clock);
    memory.pending = now.energy;
    return true;
}

bool MemoryDownload::readDay(std::stop_token stop, LocalTime from, LocalTime until, size_t count, std::vector<MemoryInterval>& intervals) {
    const auto day = std::chrono::floor<std::chrono::days>(from);
    const auto needed = static_cast<size_t>(std::min<std::chrono::seconds>(until - day, std::chrono::days(1)) / MassMemory::kStep);
    const auto skipped = static_cast<size_t>((from - day) / MassMemory::kStep);
    if (needed <= skipped) return true; // logo depois da meia-noite
    std::vector<MemoryInterval> read(needed);
    std::vector<uint16_t> raw;
    for (size_t v = 0; v < count; ++v) {
        if (!ask(stop, [&] { return m_client.readDay(day, kMemoryValues[v].code, raw); })) return false;
        if (raw.size() < needed) {
            fail("O medidor informou só " + std::to_string(raw.size()) + " dos " + std::to_string(needed) + " intervalos de " + formatDate(day) +
                 ". Tente de novo em um minuto");
            return false;
        }
        for (size_t i = 0; i < needed; ++i) read[i].values[v] = raw[i] * kMemoryValues[v].scale;
    }
    for (size_t i = 0; i < needed; ++i) read[i].start = day + i * MassMemory::kStep;
    intervals.insert(intervals.end(), read.begin() + static_cast<std::ptrdiff_t>(skipped), read.end());
    return true;
}

void MemoryDownload::run(std::stop_token stop, LocalTime from) {
    using std::chrono::days;
    const bool history = m_purpose == Purpose::History;
    progress(0, 0, "Conectando");
    MassMemory memory;
    std::chrono::local_days first;
    if (!readNow(stop, memory) || !ask(stop, [&] { return m_client.readFirstDay(first); })) return;
    auto start = std::chrono::floor<days>(from);
    if (history) start = std::max(start, first);
    if (start < first) return fail("A memória do medidor começa em " + formatDate(first));
    if (!history && from > memory.until) return fail("Escolha um horário até " + formatDateTime(memory.until).substr(0, 16) + ", no relógio do medidor");

    // O tempo real é lido de novo no fim, colado à leitura do acumulador. Se nesse meio-tempo começou outro
    // intervalo de 15 minutos, faltam os que acabaram de fechar.
    int total = 0;
    for (LocalTime next = start; next < memory.until;) {
        const auto today = std::chrono::floor<days>(memory.until);
        total = static_cast<int>((today - start).count()) + 1;
        for (auto day = std::chrono::floor<days>(next); day <= today; day += days(1)) {
            progress(static_cast<int>((day - start).count()), total, "Lendo " + formatDate(day));
            std::vector<MemoryInterval> read;
            if (!readDay(stop, std::max<LocalTime>(next, day), memory.until, history ? kMemoryValues.size() : kReadingValues, read)) return;
            std::lock_guard lock(m_mutex);
            auto& target = history ? m_days : memory.intervals;
            target.insert(target.end(), read.begin(), read.end());
        }
        if (history) break;
        next = memory.until;
        if (!readNow(stop, memory)) return;
        if (memory.until < next) return fail("O relógio do medidor voltou no tempo durante a leitura. Tente de novo");
    }
    std::lock_guard lock(m_mutex);
    m_status.done = m_status.total = total;
    m_status.message.clear();
    if (!history) m_status.result = std::move(memory);
}

} // namespace fasor
