// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "app/MeterService.h"

#include "app/Format.h"
#include "app/Paths.h"
#include "app/Report.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace fasor {

namespace {

// Entre o tempo real e o acumulador passa pouco: o consumo desse tempo não é descontado.
constexpr std::chrono::seconds kMemoryWait{40};

constexpr const char* kDisabled = "Monitoramento desativado. Para voltar a ler este medidor, marque-o na lista";

} // namespace

MeterSnapshot Meter::snapshot() const {
    if (worker) return worker->snapshot();
    MeterSnapshot s;
    if (!config.monitored) {
        s.state = MeterState::Disabled;
        s.message = kDisabled;
        s.last = beforeDisabled.last;
        s.lastAt = beforeDisabled.lastAt;
        return s;
    }
    s.state = MeterState::Offline;
    s.message = "Mapa de registradores '" + config.map + "' não encontrado na pasta mapas";
    return s;
}

void Meter::keepFresh() const {
    if (worker) worker->keepFresh(kFreshAge);
}

std::optional<Closing> Meter::liveClosing() const {
    const auto s = snapshot();
    // O dobro do que as telas mantêm com keepFresh: dá tempo de a leitura adiantada chegar.
    if (s.state != MeterState::Online || !s.last || std::chrono::steady_clock::now() - s.lastAt > 2 * kFreshAge) return std::nullopt;
    if (map->indexOf(kEnergies[kActiveEnergy].id) < 0) return std::nullopt;

    auto c = log.draft(toLocal(s.last->time));
    c.factor = energyFactor(s.last->rtc.value, s.last->rtp.value);
    c.factorSource = factorSource(*s.last);
    for (size_t k = 0; k < kEnergies.size(); ++k)
        if (const int i = map->indexOf(kEnergies[k].id); i >= 0)
            c.raw[k] = std::round(s.last->values[static_cast<size_t>(i)] / c.factor * 1e6) / 1e6;
    return c;
}

double Meter::energyFactor(double rtc, double rtp) const {
    const int active = map ? map->indexOf(kEnergies[kActiveEnergy].id) : -1;
    if (active < 0) return rtc * rtp;
    const auto& scale = map->parameters[static_cast<size_t>(active)].scale;
    return (scale.rtc ? rtc : 1.0) * (scale.rtp ? rtp : 1.0);
}

FactorSource Meter::factorSource(const Reading& reading) const {
    if (map && !map->usesRatios()) return FactorSource::Included;
    return reading.rtc.fromDevice() && ratioWarning(reading.rtc, reading.rtp).empty() ? FactorSource::Device : FactorSource::Registry;
}

std::string Meter::polarityWarning(const MeterSnapshot& s) const {
    if (s.reversedPhases.empty()) return {};
    return (s.reversedPhases.size() == 1 ? "Potência negativa na fase " : "Potência negativa nas fases ") + s.reversedPhases + ": possível TC invertido, ou geração não informada no cadastro";
}

std::string Meter::suppliedWarning(const Closing& c) const {
    if (config.generation != Generation::None) return {};
    // Na abertura ainda não há consumo: valem os acumulados, ou o que passou durante a pausa.
    const bool totals = c.kind == ReadingKind::Opening && std::isnan(c.unbilled[kSuppliedEnergy]);
    const auto& energy = c.kind != ReadingKind::Opening ? c.consumption : totals ? c.raw : c.unbilled;
    const double in = std::isnan(energy[kActiveEnergy]) ? 0 : energy[kActiveEnergy], out = energy[kSuppliedEnergy];
    if (!(out > 0.01 * (in + out))) return {};
    return "O medidor contou " + formatNumber(totals ? out * c.factor : out, 2) + " kWh como energia fornecida, e o cadastro diz que não há "
           "geração. Com TC invertido, o consumo fica menor que o real";
}

std::vector<VoltageEvent> Meter::voltageEvents(const MeterSnapshot& s) const {
    return voltage && s.state == MeterState::Online ? voltage->active() : std::vector<VoltageEvent>{};
}

std::string Meter::voltageWarning(const std::vector<VoltageEvent>& events, const MeterSnapshot& s) const {
    if (events.empty()) return {};
    const auto limits = limitsOf(config, "v_a").value();
    std::string text;
    for (const auto& e : events)
        text += (text.empty() ? "" : "\n") + std::string("Tensão ") + static_cast<char>('A' + e.phase) + " " + voltageBandName(e.worst) + " desde " +
                formatDateTime(e.start).substr(0, 5) + " às " + formatDateTime(e.start).substr(11, 5) + ": chegou a " + formatNumber(e.extreme, 1) +
                " V, e a faixa adequada vai de " + formatNumber(limits.adequateLow, 0) + " a " + formatNumber(limits.adequateHigh, 0) + " V";
    if (events.size() < 3 || !s.last) return text;
    // Todas fora da faixa, e adequadas em outro sistema: o provável é o cadastro estar errado.
    for (const auto kind : {config.voltageKind, config.voltageKind == VoltageKind::PhasePhase ? VoltageKind::PhaseNeutral : VoltageKind::PhasePhase})
        for (const char* system : kLowVoltageSystems) {
            const auto other = voltageLimits(system, 0, kind).value();
            bool fits = true;
            for (const char* parameter : {"v_a", "v_b", "v_c"}) {
                const double v = s.last->values[static_cast<size_t>(map->indexOf(parameter))];
                fits = fits && !std::isnan(v) && other.classify(v) == VoltageBand::Adequate;
            }
            if (fits) return text + "\nAs três estariam adequadas em " + system + " V, " + (kind == VoltageKind::PhasePhase ? "fase-fase" : "fase-neutro") +
                             ". Confira a tensão nominal e as tensões lidas no cadastro";
        }
    return text;
}

MeterService::MeterService(std::filesystem::path dir) : m_dir(std::move(dir)), m_store(m_dir) {
    loadMaps();
    try {
        m_datalog = std::make_unique<Datalog>(m_dir / "datalog.db");
    } catch (const std::exception& e) {
        m_datalogError = std::string("O datalog não está disponível. ") + e.what();
    }
    for (auto& stored : m_store.meters()) {
        Meter meter;
        meter.id = stored.id;
        meter.config = std::move(stored.config);
        meter.log = std::move(stored.log);
        start(meter);
        m_meters.push_back(std::move(meter));
    }
    sort();
}

MeterService::~MeterService() {
    // Pede a parada de todos antes de esperar por cada um.
    for (auto& m : m_meters) if (m.worker) m.worker->stop();
    stopMemory();
    stopHistory();
    for (auto& m : m_meters) {
        if (m.voltage) m.voltage->finish();
        collectVoltage(m);
    }
    storeVoltage();
}

void MeterService::collectVoltage(const Meter& meter) {
    if (!meter.voltage) return;
    for (const auto& e : meter.voltage->take()) m_voltageEvents.emplace_back(meter.id, e);
    m_alarm = meter.voltage->takeAlarm() || m_alarm;
}

void MeterService::storeVoltage() {
    if (m_voltageEvents.empty()) return;
    try {
        for (const auto& [id, event] : m_voltageEvents) m_store.putVoltageEvents(id, {event}); // na ordem: a última versão é a que fica
        m_voltageEvents.clear();
        m_voltageError.clear();
        ++m_voltageRevision;
    } catch (const std::exception& e) {
        m_voltageError = std::string("As ocorrências de tensão não foram gravadas: ") + e.what();
    }
}

std::string MeterService::exportVoltageEvents(std::filesystem::path& file) {
    std::string text = "\xEF\xBB\xBF" "Medidor;Campus;Local;Tensão;Faixa;Sentido;Valor extremo (V);Início;Fim;Situação\r\n";
    const auto cell = [](std::string value) { // um texto com ; ou aspas vai entre aspas
        if (value.find_first_of(";\"\r\n") == std::string::npos) return value;
        for (size_t i = 0; (i = value.find('"', i)) != std::string::npos; i += 2) value.insert(i, 1, '"');
        return '"' + value + '"';
    };
    try {
        for (const auto& o : m_store.voltageEvents(-1))
            text += cell(o.name) + ";" + cell(o.campus) + ";" + cell(o.location) + ";" + static_cast<char>('A' + o.event.phase) + ";" + voltageBandName(o.event.worst) + ";" +
                    (o.event.high ? "acima" : "abaixo") + ";" + plainNumber(o.event.extreme, 1) + ";" + formatDateTime(o.event.start) + ";" +
                    formatDateTime(o.event.last) + ";" + (o.event.open ? "em andamento" : "encerrada") + "\r\n";
    } catch (const std::exception& e) {
        return e.what();
    }
    return write(m_dir / "exportados", "alertas de tensao.csv", text, file);
}

bool MeterService::preference(const std::string& key, bool otherwise) {
    try {
        const auto value = m_store.preference(key);
        return value.empty() ? otherwise : value == "1";
    } catch (const std::exception&) {
        return otherwise;
    }
}

void MeterService::setPreference(const std::string& key, bool value) {
    try {
        m_store.setPreference(key, value ? "1" : "0");
    } catch (const std::exception&) {
    }
}

void MeterService::loadMaps() {
    std::error_code ec;
    std::vector<std::filesystem::path> files;
    for (const auto& item : std::filesystem::directory_iterator(m_dir / "mapas", ec))
        if (item.path().extension() == ".yaml") files.push_back(item.path());
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
        try {
            m_maps.push_back({toUtf8(file.stem()), std::make_shared<const RegisterMap>(RegisterMap::load(file))});
        } catch (const std::exception& e) {
            m_mapErrors.emplace_back(e.what());
        }
    }
    if (files.empty()) m_mapErrors.emplace_back("Nenhum mapa de registradores na pasta mapas, ao lado do programa");
}

void MeterService::start(Meter& meter) {
    const auto& c = meter.config;
    for (const auto& entry : m_maps)
        if (entry.key == c.map) meter.map = entry.map;
    if (!meter.map) return;
    if (!meter.recent) meter.recent = std::make_shared<RecentReadings>(); // ao reativar, o gráfico da última hora continua
    if (!c.monitored) return;
    MeterConnection connection;
    connection.host = c.host;
    connection.port = static_cast<uint16_t>(c.port);
    connection.unit = static_cast<uint8_t>(c.unit);
    connection.timeoutMs = meter.map->timeoutMs;
    connection.rtc = parseRatio(c.rtc).value();
    connection.rtp = parseRatio(c.rtp).value();
    if (const auto limits = limitsOf(c, "v_a"); limits && c.voltageAlerts) meter.voltage = std::make_shared<VoltageWatch>(*limits, std::chrono::seconds(c.intervalS));
    meter.worker = std::make_unique<MeterWorker>(meter.map, connection, std::chrono::seconds(c.intervalS), c.generation,
                                                 [log = m_datalog.get(), id = meter.id, map = meter.map, recent = meter.recent,
                                                  voltage = meter.voltage](const Reading& reading) {
                                                     if (voltage) voltage->add(*map, reading.values, toLocal(reading.time), std::chrono::steady_clock::now());
                                                     recent->add(toLocal(reading.time), reading.values);
                                                     if (log) log->add(id, *map, reading);
                                                 });
}

std::string MeterService::startMemory(int id, LocalTime from) {
    stopMemory();
    const Meter* meter = find(id);
    if (!meter || !meter->map || !meter->map->memoryPort) return "O Fasor não lê a memória de massa deste modelo";
    if (!meter->config.monitored) return kDisabled;
    if (m_history.meterId == id && m_history.download) return "Aguarde: o histórico deste medidor está sendo baixado";
    if (meter->worker) meter->worker->setPaused(true);
    m_memory.meterId = id;
    m_memory.download = std::make_unique<MemoryDownload>(meter->config.host, static_cast<uint16_t>(meter->config.memoryPort),
                                                         static_cast<uint8_t>(meter->config.unit), from);
    return {};
}

void MeterService::stopMemory() {
    std::erase_if(m_stoppedDownloads, [](const auto& d) { return d->finished(); });
    if (m_memory.download) {
        if (const Meter* meter = find(m_memory.meterId); meter && meter->worker) meter->worker->setPaused(false);
        m_memory.download->stop();
        m_stoppedDownloads.push_back(std::move(m_memory.download));
    }
    m_memory = {};
}

MemoryReading MeterService::memoryReading(LocalTime at) {
    MemoryReading out;
    auto& s = m_memory;
    const Meter* meter = find(s.meterId);
    if (!s.download || !meter) return out;
    const auto status = s.download->status();
    out.started = true;
    out.running = status.running;
    out.message = status.message;
    if (status.total) out.progress = static_cast<float>(status.done) / static_cast<float>(status.total);

    if (status.running) return out;
    if (!s.resumed && meter->worker) meter->worker->setPaused(false);
    s.resumed = true;
    if (!status.result) return out; // message traz o motivo
    // O acumulador vem por Modbus, logo depois do tempo real: é dele que se desconta o consumo guardado.
    if (!s.counter && s.error.empty()) {
        const auto snapshot = meter->snapshot();
        const auto delay = snapshot.lastAt - status.result->readAt;
        if (snapshot.state == MeterState::Online && delay >= delay.zero() && delay < kMemoryWait) {
            s.counter = meter->liveClosing();
            s.ratioWarning = ratioWarning(snapshot.last->rtc, snapshot.last->rtp);
            s.storeError = storeMemory(*meter, status.result->intervals);
        } else if (std::chrono::steady_clock::now() - status.result->readAt > kMemoryWait) {
            s.error = "O medidor não respondeu por Modbus a tempo. Tente de novo";
        }
    }
    out.message = s.error;
    if (!s.error.empty()) return out;
    if (!s.counter) {
        out.running = true;
        out.message = "Lendo o acumulador por Modbus";
        return out;
    }

    const auto& memory = *status.result;
    out.from = memory.from();
    out.until = memory.until;
    if (!memory.covers(at)) return out;
    auto c = *s.counter;
    c.at = at;
    c.origin = ReadingOrigin::Memory;
    const double energy = memory.energySince(at);
    for (size_t k = 0; k < kEnergies.size(); ++k) // das outras energias, só se sabe que o que hoje é zero sempre foi
        if (k != kActiveEnergy && c.raw[k] != 0) c.raw[k] = kNoValue;
    c.raw[kActiveEnergy] = std::round((c.raw[kActiveEnergy] - energy) * 1e6) / 1e6;
    if (c.raw[kActiveEnergy] < 0) {
        out.message = "O medidor acumula menos do que consumiu desde essa data: ele foi zerado ou trocado no período, e o valor não pode ser calculado";
        return out;
    }
    out.closing = c;

    if (!s.ratioWarning.empty()) out.warnings.push_back(s.ratioWarning + ". Confira antes de registrar");
    if (!s.storeError.empty()) out.warnings.push_back(s.storeError);
    if (const auto error = memory.clockError(); std::chrono::abs(error) >= std::chrono::minutes(2))
        out.warnings.push_back("O relógio do medidor está " + std::to_string(std::lround(std::chrono::abs(error).count() / 60.0)) + " minutos " +
                               (error.count() > 0 ? "adiantado" : "atrasado") + ", e é por ele que vale a data escolhida");
    if (const int missing = memory.missingSince(at)) {
        out.gaps = std::to_string(missing * MassMemory::kStep.count()) + " minutos sem registro na memória do medidor: " + memory.missingText(at);
        out.warnings.push_back(out.gaps + ". Se houve consumo nesse tempo, a leitura calculada fica maior que a real");
    }
    if (meter->config.generation != Generation::None)
        out.warnings.push_back("A memória do medidor não guarda a energia fornecida, que fica sem valor nesta leitura");
    return out;
}

std::string MeterService::storeMemory(const Meter& meter, const std::vector<MemoryInterval>& intervals) {
    // Só guarda as relações que o próprio medidor informou. As do cadastro podem ser corrigidas depois.
    const auto last = meter.snapshot().last;
    const auto known = [](const TransformerRatio& r) { return r.fromDevice() ? r.value : kNoValue; };
    try {
        m_store.putMemory(meter.id, intervals, last ? known(last->rtc) : kNoValue, last ? known(last->rtp) : kNoValue);
        ++m_historyRevision;
        return {};
    } catch (const std::exception& e) {
        return std::string("O que veio da memória do medidor não ficou guardado: ") + e.what();
    }
}

std::string MeterService::startHistory(int id) {
    const Meter* meter = find(id);
    if (!meter || !meter->map || !meter->map->memoryPort) return "O Fasor não lê a memória de massa deste modelo";
    if (!meter->config.monitored) return kDisabled;
    if (m_history.download) return "Já há um histórico sendo baixado";
    if (!meter->snapshot().last) return "O medidor ainda não respondeu";
    LocalTime from{}; // o que o medidor não tem mais é pulado
    try {
        if (const auto range = m_store.memoryRange(id); range.lastComplete) from = *range.lastComplete;
    } catch (const std::exception& e) {
        return e.what();
    }
    if (meter->worker) meter->worker->setPaused(true);
    m_history = {};
    m_history.meterId = id;
    m_history.download = std::make_unique<MemoryDownload>(meter->config.host, static_cast<uint16_t>(meter->config.memoryPort),
                                                          static_cast<uint8_t>(meter->config.unit), from, MemoryDownload::Purpose::History);
    return {};
}

void MeterService::stopHistory() {
    if (!m_history.download) return;
    update(); // guarda os dias que já chegaram
    if (!m_history.download) return;
    if (const Meter* meter = find(m_history.meterId); meter && meter->worker) meter->worker->setPaused(false);
    m_history.download->stop();
    m_stoppedDownloads.push_back(std::move(m_history.download));
    m_history = {};
}

void MeterService::update() {
    std::erase_if(m_retired, [](const auto& w) { return w->finished(); }); // é o que fecha a conexão com o medidor
    std::erase_if(m_stoppedDownloads, [](const auto& d) { return d->finished(); });
    // Durante um datalog ou com o gráfico ao vivo aberto, o medidor é lido no menor dos intervalos.
    const bool watching = std::chrono::steady_clock::now() - m_watchedAt < std::chrono::seconds(2);
    for (const auto& m : m_meters) {
        if (!m.worker) continue;
        const std::chrono::seconds own(m.config.intervalS);
        const auto logged = m_datalog ? m_datalog->interval(m.id).value_or(own) : own;
        m.worker->setInterval(watching && m.id == m_watched ? std::chrono::seconds(1) : std::min(own, logged));
    }
    for (const auto& m : m_meters) collectVoltage(m);
    if (const auto now = std::chrono::steady_clock::now(); m_voltageError.empty() || now >= m_voltageRetry) {
        m_voltageRetry = now + std::chrono::seconds(10);
        storeVoltage();
    }
    auto& h = m_history;
    if (!h.download) return;
    const Meter* meter = find(h.meterId);
    const auto status = h.download->status(); // antes de takeDays: se já terminou, não falta nenhum dia
    h.message = status.message;
    if (status.total) h.progress = static_cast<float>(status.done) / static_cast<float>(status.total);
    if (const auto days = h.download->takeDays(); meter && !days.empty())
        if (auto error = storeMemory(*meter, days); !error.empty()) h.storeError = std::move(error);
    if (status.running) return;
    h.error = !h.storeError.empty() ? h.storeError : status.failed ? status.message : "";
    h.message.clear();
    if (meter && meter->worker) meter->worker->setPaused(false);
    h.download.reset(); // já terminou: não espera
}

HistoryStatus MeterService::historyStatus(int id) const {
    if (m_history.meterId != id) return {false, m_history.download != nullptr, 0, {}, {}};
    return {m_history.download != nullptr, false, m_history.progress, m_history.message, m_history.error};
}

MemoryRange MeterService::memoryRange(int id) { return m_store.memoryRange(id); }

std::vector<MemoryInterval> MeterService::memory(const Meter& meter, LocalTime from, LocalTime to) {
    const auto last = meter.snapshot().last;
    const double rtc = last ? last->rtc.value : parseRatio(meter.config.rtc).value_or(1);
    const double rtp = last ? last->rtp.value : parseRatio(meter.config.rtp).value_or(1);
    std::vector<MemoryInterval> out;
    for (auto& stored : m_store.memory(meter.id, from, to)) {
        const double i = std::isnan(stored.rtc) ? rtc : stored.rtc, v = std::isnan(stored.rtp) ? rtp : stored.rtp;
        auto& interval = stored.interval;
        if (interval.missing()) { // vazio no gráfico, e não zero
            interval.values.fill(kNoValue);
        } else {
            for (const auto value : {MemoryValue::Energy, MemoryValue::Reactive1, MemoryValue::Reactive2}) interval[value] *= i * v / 1000;
            for (const auto value : {MemoryValue::VoltageA, MemoryValue::VoltageB, MemoryValue::VoltageC}) interval[value] *= v;
            for (const auto value : {MemoryValue::CurrentA, MemoryValue::CurrentB, MemoryValue::CurrentC}) interval[value] *= i;
        }
        out.push_back(interval);
    }
    return out;
}

void MeterService::retire(Meter& meter) {
    if (m_history.meterId == meter.id) stopHistory();
    if (meter.voltage) {
        meter.voltage->finish();
        collectVoltage(meter);
        storeVoltage();
    }
    if (!meter.worker) return;
    meter.worker->stop();
    m_retired.push_back(std::move(meter.worker));
}

void MeterService::sort() {
    std::stable_sort(m_meters.begin(), m_meters.end(), [](const Meter& a, const Meter& b) {
        // Medidores sem campus ficam no fim.
        return std::tuple(a.config.campus.empty(), a.config.campus, a.config.name) <
               std::tuple(b.config.campus.empty(), b.config.campus, b.config.name);
    });
}

const Meter* MeterService::find(int id) const {
    for (const auto& m : m_meters) if (m.id == id) return &m;
    return nullptr;
}

Meter* MeterService::mutableFind(int id) { return const_cast<Meter*>(std::as_const(*this).find(id)); }

int MeterService::save(int id, MeterConfig config, std::map<std::string, std::string>& errors) {
    for (auto* text : {&config.name, &config.campus, &config.location, &config.host, &config.rtc, &config.rtp})
        *text = trimmed(*text);
    errors = validate(config);
    for (const auto& m : m_meters)
        if (m.id != id && sameName(fileNameFor(m.config.name), fileNameFor(config.name)))
            errors["nome"] = "Já existe um medidor com esse nome"; // dividiriam os arquivos exportados
    if (!errors.empty()) return 0;

    const auto it = std::find_if(m_meters.begin(), m_meters.end(), [&](const Meter& m) { return m.id == id; });
    Meter updated;
    try {
        if (id) m_store.updateMeter(id, config);
        updated.id = id ? id : m_store.insertMeter(config);
        updated.log = m_store.log(updated.id);
    } catch (const std::exception& e) {
        errors["geral"] = e.what();
        return 0;
    }
    updated.config = std::move(config);
    start(updated);
    const int savedId = updated.id;
    if (it == m_meters.end()) {
        m_meters.push_back(std::move(updated));
    } else {
        retire(*it);
        *it = std::move(updated);
    }
    sort();
    return savedId;
}

std::string MeterService::remove(int id) {
    if (m_datalog && m_datalog->recording(id)) return "Este medidor está em um datalog. Pare o datalog antes de excluir";
    try {
        m_store.removeMeter(id);
    } catch (const std::exception& e) {
        return e.what();
    }
    for (auto& m : m_meters) if (m.id == id) retire(m);
    std::erase_if(m_meters, [&](const Meter& m) { return m.id == id; });
    return {};
}

std::string MeterService::setMonitored(int id, bool on) {
    Meter* meter = mutableFind(id);
    if (!meter) return "Medidor não encontrado";
    if (meter->config.monitored == on) return {};
    if (!on && m_datalog && m_datalog->recording(id)) return meter->config.name + " está em um datalog. Pare o datalog antes de desativar";
    auto config = meter->config;
    config.monitored = on;
    try {
        m_store.updateMeter(id, config);
    } catch (const std::exception& e) {
        return e.what();
    }
    if (on) {
        meter->config = std::move(config);
        start(*meter);
        return {};
    }
    if (m_memory.meterId == id) stopMemory();
    meter->beforeDisabled = meter->snapshot();
    retire(*meter);
    meter->voltage.reset();
    meter->config = std::move(config);
    return {};
}

std::string MeterService::setAllMonitored(bool on) {
    std::string recording;
    for (const auto& m : m_meters) {
        if (!on && m_datalog && m_datalog->recording(m.id)) {
            recording += (recording.empty() ? "" : ", ") + m.config.name;
            continue;
        }
        if (auto error = setMonitored(m.id, on); !error.empty()) return error;
    }
    return recording.empty() ? "" : "Continuam ativos, por estarem em um datalog: " + recording;
}

std::string MeterService::putClosing(int id, const Closing& closing) {
    Meter* meter = mutableFind(id);
    if (!meter) return "Medidor não encontrado";
    try {
        meter->log = m_store.putClosing(id, closing);
        return {};
    } catch (const std::exception& e) {
        return e.what();
    }
}

std::string MeterService::eraseClosing(int id, int readingId) {
    Meter* meter = mutableFind(id);
    if (!meter) return "Medidor não encontrado";
    try {
        meter->log = m_store.eraseClosing(id, readingId);
        return {};
    } catch (const std::exception& e) {
        return e.what();
    }
}

std::vector<ClosingChange> MeterService::closingChanges(int readingId) { return m_store.closingChanges(readingId); }

ClosingCheck MeterService::check(const Meter& meter, const Closing& closing) const {
    auto result = meter.log.check(closing);
    if (auto warning = meter.suppliedWarning(result.computed); !warning.empty()) result.warnings.push_back(std::move(warning));
    if (!closing.typed())
        if (auto warning = meter.polarityWarning(meter.snapshot()); !warning.empty()) result.warnings.push_back(std::move(warning));
    return result;
}

BatchResult MeterService::registerAll(const Month& month) {
    BatchResult result;
    for (auto& m : m_meters) {
        if (!m.log.pending(month)) continue;
        if (!m.config.monitored) {
            result.disabled.push_back(m.config.name);
            continue;
        }
        auto closing = m.liveClosing();
        if (!closing) {
            result.offline.push_back(m.config.name);
            continue;
        }
        if (closing->kind != ReadingKind::Opening) closing->month = month;
        const auto check = this->check(m, *closing);
        std::string problem = !check.errors.empty() ? check.errors.front() : !check.warnings.empty() ? check.warnings.front() : "";
        if (problem.empty()) problem = putClosing(m.id, *closing);
        if (problem.empty()) {
            ++result.registered;
            if (!ratioWarning(m.snapshot().last->rtc, m.snapshot().last->rtp).empty()) result.fallback.push_back(m.config.name);
        } else result.review.push_back(m.config.name + ": " + problem);
    }
    return result;
}

std::string MeterService::write(const std::filesystem::path& folder, const std::string& name, const std::string& text, std::filesystem::path& file) const {
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    file = folder / fromUtf8(name);
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream << text;
    stream.flush();
    return stream ? "" : "Não foi possível gravar " + name + ". Se está aberto em outro programa, feche e tente de novo";
}

std::string MeterService::exportLog(int id, std::filesystem::path& file) const {
    const Meter* meter = find(id);
    return meter ? write(m_dir / "exportados", fileNameFor(meter->config.name) + ".csv", meter->log.toCsv(), file) : "Medidor não encontrado";
}

std::string MeterService::exportMemory(int id, LocalTime from, LocalTime to, std::filesystem::path& file) {
    const Meter* meter = find(id);
    if (!meter) return "Medidor não encontrado";
    std::string text = "\xEF\xBB\xBF" "data_hora;energia_kwh;demanda_15min_kw";
    for (size_t v = 1; v < kMemoryValues.size(); ++v) {
        const std::string column = kMemoryValues[v].column;
        text += ";" + (v < static_cast<size_t>(MemoryValue::Reactive1) ? column : column.substr(0, 9) + "_kvarh");
    }
    text += "\r\n";
    try {
        const auto intervals = memory(*meter, from, to);
        const auto demand = demandWindows(intervals);
        size_t window = 0;
        for (const auto& i : intervals) {
            while (demand[window].start != quarterOf(i.start)) ++window; // a mesma demanda nas três linhas da janela
            text += formatDateTime(i.start) + ";" + plainNumber(i[MemoryValue::Energy], 4) + ";" + plainNumber(demand[window][MemoryValue::Energy], 3);
            for (size_t v = 1; v < kMemoryValues.size(); ++v) text += ";" + plainNumber(i.values[v], 4);
            text += "\r\n";
        }
    } catch (const std::exception& e) {
        return e.what();
    }
    const auto day = [](LocalTime at) { // para ordenar na pasta
        const auto t = formatDate(at);
        return t.substr(6, 4) + "-" + t.substr(3, 2) + "-" + t.substr(0, 2);
    };
    return write(m_dir / "exportados", fileNameFor(meter->config.name) + " " + day(from) + " a " + day(to - std::chrono::days(1)) + ".csv", text, file);
}

void MeterService::watch(int id) {
    m_watched = id;
    m_watchedAt = std::chrono::steady_clock::now();
}

std::string MeterService::startDatalog(const std::string& name, const std::vector<int>& meters, std::chrono::seconds window,
                                       std::chrono::seconds reading, std::chrono::seconds duration, int& session) {
    if (!m_datalog) return m_datalogError;
    DatalogPlan plan{trimmed(name), window, reading, duration, {}};
    if (plan.name.empty()) return "Dê um nome ao datalog";
    for (const int id : meters)
        if (const Meter* m = find(id); m && !m->config.monitored) return "O monitoramento de " + m->config.name + " está desativado";
        else if (m && m->map) plan.targets.push_back({id, m->config.name, m->map});
    if (plan.targets.empty()) return "Escolha pelo menos um medidor";
    if (reading.count() < 1 || reading > window) return "O intervalo de leitura não pode ser maior que o do resumo";
    try {
        session = m_datalog->start(plan);
        return {};
    } catch (const std::exception& e) {
        return e.what();
    }
}

std::string MeterService::exportDatalog(const DatalogSession& session, const DatalogMeter& meter, std::chrono::seconds step, std::filesystem::path& file) {
    std::string header = "\xEF\xBB\xBF" "Início;Leituras";
    std::map<LocalTime, std::vector<std::string>> rows; // as colunas de cada grandeza
    std::map<LocalTime, int64_t> counts;
    size_t columns = 0;
    try {
        for (const auto& s : meter.series) {
            const auto unit = s.unit.empty() ? "" : " (" + s.unit + ")";
            const auto titles = s.counter ? std::vector<std::string>{"inicial", "final"} : std::vector<std::string>{"média", "mínima", "máxima", "desvio padrão"};
            for (const auto& t : titles) header += ";" + s.name + ", " + t + unit;
            for (const auto& w : m_datalog->windows(meter, s, step)) {
                auto& row = rows[w.start];
                row.resize(columns);
                const auto& v = w.stats;
                for (const double value : s.counter ? std::vector<double>{v.first, v.last} : std::vector<double>{v.mean, v.minimum, v.maximum, v.deviation()})
                    row.push_back(plainNumber(value, s.decimals + 2));
                counts[w.start] = std::max(counts[w.start], v.count);
            }
            columns += titles.size();
        }
    } catch (const std::exception& e) {
        return e.what();
    }
    std::string text = header + "\r\n";
    for (auto& [start, row] : rows) {
        row.resize(columns);
        text += formatDateTime(start) + ";" + std::to_string(counts[start]);
        for (const auto& cell : row) text += ";" + cell;
        text += "\r\n";
    }
    return write(m_dir / "exportados", "datalog " + fileNameFor(session.name) + " " + fileNameFor(meter.name) + ".csv", text, file);
}

std::string MeterService::writeReport(int id, int readingId, std::filesystem::path& file) const {
    const Meter* meter = find(id);
    const Closing* closing = meter ? meter->log.find(readingId) : nullptr;
    if (!closing) return "Leitura não encontrada";
    char name[32];
    std::snprintf(name, sizeof(name), "%04d-%02d ", closing->month.year, closing->month.month);
    const auto cycles = meter->log.total(closing->month).closings;
    const auto at = std::find(cycles.begin(), cycles.end(), closing) - cycles.begin() + 1;
    return write(m_dir / "relatorios", name + fileNameFor(meter->config.name) + (cycles.size() > 1 ? " ciclo " + std::to_string(at) : "") + ".html",
                 monthlyReport(*meter, *closing, toLocal(std::chrono::system_clock::now())), file);
}

} // namespace fasor
