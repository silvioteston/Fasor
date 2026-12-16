// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "datalog/Datalog.h"

#include "app/KeepAwake.h"
#include "consumo/ConsumptionLog.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace fasor {

using namespace std::chrono_literals;

namespace {

constexpr auto kGrace = 2s;               // uma leitura feita no fim da janela ainda pode estar chegando
constexpr size_t kMaxPending = 500'000;   // com o disco cheio por muito tempo, descarta as mais antigas

LocalTime localNow() { return toLocal(std::chrono::system_clock::now()); }

bool isCounter(const std::string& id) {
    return std::any_of(kEnergies.begin(), kEnergies.end(), [&](const EnergyKind& e) { return id == e.id; });
}

} // namespace

std::vector<DatalogSeries> seriesOf(const RegisterMap& map) {
    std::vector<DatalogSeries> series;
    for (const auto& p : map.parameters)
        if (p.group != "Equipamento") series.push_back({0, p.id, p.name, p.group, p.unit, p.decimals, isCounter(p.id)});
    return series;
}

void WindowBuilder::add(const RegisterMap& map, const std::vector<double>& values, LocalTime at, std::vector<SeriesWindow>& out) {
    const auto midnight = std::chrono::floor<std::chrono::days>(at);
    const LocalTime start = midnight + (at - midnight) / m_window * m_window;
    if (m_start && *m_start != start) close(out);
    m_start = start;
    for (size_t i = 0; i < m_stats.size(); ++i) // o mapa pode ter mudado desde o começo da sessão
        if (const int p = map.indexOf(m_meter.series[i].parameter); p >= 0) m_stats[i].add(values[static_cast<size_t>(p)]);
}

void WindowBuilder::close(std::vector<SeriesWindow>& out) {
    if (!m_start) return;
    for (size_t i = 0; i < m_stats.size(); ++i)
        if (m_stats[i].count) out.push_back({m_meter.series[i].id, m_meter.series[i].counter, {*m_start, std::exchange(m_stats[i], {})}});
    m_start.reset();
}

void WindowBuilder::closeEnded(LocalTime now, std::vector<SeriesWindow>& out) {
    if (m_start && now >= *m_start + m_window + kGrace) close(out);
}

Datalog::Datalog(const std::filesystem::path& file) : m_store(file) {
    const auto now = localNow();
    for (const auto& session : m_store.sessions()) {
        if (session.end) continue;
        if (session.plannedEnd && *session.plannedEnd <= now) m_store.finish(session.id, *session.plannedEnd);
        else open(session);
    }
    m_thread = std::jthread([this](std::stop_token stop) { run(stop); });
}

Datalog::~Datalog() {
    m_thread.request_stop();
    m_thread.join();
    // A janela aberta vai para o banco incompleta e é completada se o programa reabrir a tempo.
    for (auto& c : m_channels) c.builder.close(m_pending);
    write();
}

void Datalog::open(const DatalogSession& session) {
    for (const auto& meter : session.meters) m_channels.push_back({session.id, session.plannedEnd, session.reading, {session.window, meter}});
}

void Datalog::add(int meter, const RegisterMap& map, const Reading& reading) {
    const auto at = toLocal(reading.time);
    std::lock_guard lock(m_mutex);
    for (auto& c : m_channels)
        if (c.builder.meter().meter == meter && (!c.end || at < *c.end)) c.builder.add(map, reading.values, at, m_pending);
}

int Datalog::start(const DatalogPlan& plan) {
    DatalogSession session;
    session.name = plan.name;
    session.window = plan.window;
    session.reading = plan.reading;
    session.start = localNow();
    if (plan.duration.count() > 0) session.plannedEnd = session.start + plan.duration;
    for (const auto& target : plan.targets) {
        DatalogMeter meter;
        meter.meter = target.meter;
        meter.name = target.name;
        meter.series = seriesOf(*target.map);
        session.meters.push_back(std::move(meter));
    }
    m_store.insert(session);
    {
        std::lock_guard lock(m_mutex);
        open(session);
        ++m_revision;
    }
    return session.id;
}

void Datalog::finish(int session, LocalTime end) {
    for (auto& c : m_channels) if (c.session == session) c.builder.close(m_pending);
    std::erase_if(m_channels, [&](const Channel& c) { return c.session == session; });
    m_finished.emplace_back(session, end);
}

void Datalog::stop(int session) {
    {
        std::lock_guard lock(m_mutex);
        if (std::none_of(m_channels.begin(), m_channels.end(), [&](const Channel& c) { return c.session == session; })) return;
        finish(session, localNow());
    }
    write();
}

void Datalog::erase(int session) {
    stop(session);
    std::scoped_lock lock(m_writing); // nada dela pode estar a caminho do banco
    {
        std::lock_guard inner(m_mutex);
        if (std::any_of(m_finished.begin(), m_finished.end(), [&](const auto& f) { return f.first == session; }))
            throw std::runtime_error(m_error.empty() ? "A sessão ainda está sendo gravada. Tente de novo" : m_error);
    }
    m_store.erase(session);
    std::lock_guard inner(m_mutex);
    ++m_revision;
}

bool Datalog::recording() const {
    std::lock_guard lock(m_mutex);
    return !m_channels.empty();
}

bool Datalog::recording(int meter) const { return interval(meter).has_value(); }

std::optional<std::chrono::seconds> Datalog::interval(int meter) const {
    std::lock_guard lock(m_mutex);
    std::optional<std::chrono::seconds> shortest;
    for (const auto& c : m_channels)
        if (c.builder.meter().meter == meter && (!shortest || c.reading < *shortest)) shortest = c.reading;
    return shortest;
}

int Datalog::revision() const {
    std::lock_guard lock(m_mutex);
    return m_revision;
}

std::string Datalog::error() const {
    std::lock_guard lock(m_mutex);
    return m_error;
}

void Datalog::run(std::stop_token stop) {
    KeepAwake awake;
    while (!stop.stop_requested()) {
        {
            std::unique_lock lock(m_mutex);
            const auto now = localNow();
            std::vector<std::pair<int, LocalTime>> ended;
            for (auto& c : m_channels) {
                c.builder.closeEnded(now, m_pending);
                if (c.end && now >= *c.end + kGrace && (ended.empty() || ended.back().first != c.session)) ended.emplace_back(c.session, *c.end);
            }
            for (const auto& [session, end] : ended) finish(session, end);
            awake.set(!m_channels.empty());
        }
        write();
        std::unique_lock lock(m_mutex);
        m_wake.wait_for(lock, stop, 1s, [] { return false; });
    }
}

void Datalog::write() {
    std::lock_guard writing(m_writing);
    std::vector<SeriesWindow> windows;
    std::vector<std::pair<int, LocalTime>> finished;
    {
        std::lock_guard lock(m_mutex);
        windows.swap(m_pending);
        finished = m_finished;
    }
    if (windows.empty() && finished.empty()) return;
    std::string error;
    try {
        m_store.put(windows);
        windows.clear();
        for (const auto& [session, end] : finished) m_store.finish(session, end);
    } catch (const std::exception& e) {
        error = e.what();
    }
    std::lock_guard lock(m_mutex);
    m_error = error;
    if (error.empty()) {
        m_finished.erase(m_finished.begin(), m_finished.begin() + static_cast<std::ptrdiff_t>(finished.size()));
        ++m_revision;
        return;
    }
    windows.insert(windows.end(), std::make_move_iterator(m_pending.begin()), std::make_move_iterator(m_pending.end()));
    if (windows.size() > kMaxPending) windows.erase(windows.begin(), windows.end() - kMaxPending);
    m_pending = std::move(windows);
}

std::vector<Window> Datalog::windows(const DatalogMeter& meter, const DatalogSeries& series, std::chrono::seconds step) {
    auto out = rollUp(m_store.windows(series), step);
    if (!series.parameter.starts_with("fp_")) return out;
    const auto suffix = series.parameter.substr(3);
    const auto *active = meter.find("p_" + suffix), *apparent = meter.find("s_" + suffix);
    if (!active || !apparent) return out;
    const auto p = rollUp(m_store.windows(*active), step), s = rollUp(m_store.windows(*apparent), step);
    size_t i = 0, k = 0;
    for (auto& w : out) {
        while (i < p.size() && p[i].start < w.start) ++i;
        while (k < s.size() && s[k].start < w.start) ++k;
        if (i == p.size() || k == s.size() || p[i].start != w.start || s[k].start != w.start || !(s[k].stats.mean > 0)) continue;
        const double factor = p[i].stats.mean / s[k].stats.mean;
        w.stats.mean = w.stats.minimum >= 0 ? std::fabs(factor) : factor; // há medidor que informa o fator sem sinal
    }
    return out;
}

} // namespace fasor
