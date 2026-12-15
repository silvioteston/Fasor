#include "app/MeterService.h"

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

MeterSnapshot Meter::snapshot() const {
    if (worker) return worker->snapshot();
    MeterSnapshot s;
    s.state = MeterState::Offline;
    s.message = "Mapa de registradores '" + config.map + "' não encontrado na pasta mapas";
    return s;
}

void Meter::keepFresh() const {
    if (worker) worker->keepFresh(kFreshAge);
}

std::optional<Closing> Meter::liveClosing(const Month& month) const {
    const auto s = snapshot();
    // O dobro do que as telas mantêm com keepFresh: dá tempo de a leitura adiantada chegar.
    if (s.state != MeterState::Online || !s.last || std::chrono::steady_clock::now() - s.lastAt > 2 * kFreshAge) return std::nullopt;
    if (map->indexOf(kEnergies[kActiveEnergy].id) < 0) return std::nullopt;

    Closing c;
    c.month = month;
    c.at = toLocal(s.last->time);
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

MeterService::MeterService(std::filesystem::path dir) : m_dir(std::move(dir)) {
    loadMaps();
    for (auto& config : loadConfig(m_dir / "fasor.yaml")) {
        Meter meter;
        meter.id = m_nextId++;
        meter.config = std::move(config);
        start(meter);
        m_meters.push_back(std::move(meter));
        reloadLog(m_meters.back().id);
    }
    sort();
}

MeterService::~MeterService() {
    // Pede a parada de todos antes de esperar por cada um.
    for (auto& m : m_meters) if (m.worker) m.worker->stop();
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
    MeterConnection connection;
    connection.host = c.host;
    connection.port = static_cast<uint16_t>(c.port);
    connection.unit = static_cast<uint8_t>(c.unit);
    connection.timeoutMs = meter.map->timeoutMs;
    connection.rtc = parseRatio(c.rtc).value();
    connection.rtp = parseRatio(c.rtp).value();
    meter.worker = std::make_unique<MeterWorker>(meter.map, connection, std::chrono::seconds(c.intervalS));
}

void MeterService::retire(Meter& meter) {
    std::erase_if(m_retired, [](const auto& w) { return w->finished(); });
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

std::filesystem::path MeterService::logFile(const std::string& meterName) const {
    return consumptionDir() / fromUtf8(fileNameFor(meterName) + ".csv");
}

int MeterService::save(int id, MeterConfig config, std::map<std::string, std::string>& errors) {
    for (auto* text : {&config.name, &config.campus, &config.location, &config.host, &config.rtc, &config.rtp})
        *text = trimmed(*text);
    errors = validate(config);
    for (const auto& m : m_meters)
        if (m.id != id && sameName(fileNameFor(m.config.name), fileNameFor(config.name)))
            errors["nome"] = "Já existe um medidor com esse nome"; // dividiriam o mesmo CSV
    if (!errors.empty()) return 0;

    std::vector<MeterConfig> all;
    for (const auto& m : m_meters) all.push_back(m.id == id ? config : m.config);
    if (id == 0) all.push_back(config);

    // O histórico de consumo acompanha a mudança de nome do medidor.
    namespace fs = std::filesystem;
    const auto it = std::find_if(m_meters.begin(), m_meters.end(), [&](const Meter& m) { return m.id == id; });
    const fs::path newLog = logFile(config.name);
    const fs::path oldLog = it == m_meters.end() ? newLog : logFile(it->config.name);
    const bool moveLog = oldLog != newLog && fs::exists(oldLog);
    if (moveLog) {
        std::error_code ec;
        const bool sameFile = fs::exists(newLog) && fs::equivalent(oldLog, newLog, ec); // só mudou maiúscula
        if (fs::exists(newLog) && !sameFile) {
            errors["nome"] = "Já há um histórico de consumo com esse nome na pasta consumo";
            return 0;
        }
        fs::rename(oldLog, newLog, ec);
        if (ec) {
            errors["geral"] = "Não foi possível renomear o CSV de consumo. Feche-o no Excel e tente de novo";
            return 0;
        }
    }
    try {
        saveConfig(m_dir / "fasor.yaml", all);
    } catch (const std::exception& e) {
        std::error_code ignored;
        if (moveLog) fs::rename(newLog, oldLog, ignored);
        errors["geral"] = std::string("Não foi possível salvar: ") + e.what();
        return 0;
    }

    Meter updated;
    updated.id = id ? id : m_nextId++;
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
    reloadLog(savedId);
    return savedId;
}

std::string MeterService::remove(int id) {
    std::vector<MeterConfig> all;
    for (const auto& m : m_meters) if (m.id != id) all.push_back(m.config);
    try {
        saveConfig(m_dir / "fasor.yaml", all);
    } catch (const std::exception& e) {
        return std::string("Não foi possível excluir: ") + e.what();
    }
    for (auto& m : m_meters) if (m.id == id) retire(m);
    std::erase_if(m_meters, [&](const Meter& m) { return m.id == id; });
    return {};
}

void MeterService::reloadLog(int id) {
    Meter* meter = mutableFind(id);
    if (!meter) return;
    meter->log = ConsumptionLog(logFile(meter->config.name));
    meter->logError.clear();
    try {
        meter->log.load();
    } catch (const std::exception& e) {
        meter->logError = e.what();
    }
}

std::string MeterService::putClosing(int id, const Closing& closing) {
    Meter* meter = mutableFind(id);
    if (!meter) return "Medidor não encontrado";
    try {
        meter->log.put(closing);
        meter->logError.clear();
        return {};
    } catch (const std::exception& e) {
        return e.what();
    }
}

std::string MeterService::eraseClosing(int id, const Month& month) {
    Meter* meter = mutableFind(id);
    if (!meter) return "Medidor não encontrado";
    try {
        meter->log.erase(month);
        return {};
    } catch (const std::exception& e) {
        return e.what();
    }
}

MonthlySummary MeterService::summary(const Month& month) const {
    MonthlySummary s;
    s.month = month;
    for (const auto& m : m_meters) {
        const Closing* c = m.log.find(month);
        s.rows.push_back({&m, c});
        s.missing += !c;
        if (c && std::isnan(c->consumption[kActiveEnergy])) ++s.first;
        else if (c) s.unsure += c->minimum || c->months > 1;
    }
    return s;
}

BatchResult MeterService::registerAll(const Month& month) {
    BatchResult result;
    for (auto& m : m_meters) {
        reloadLog(m.id);
        if (m.log.find(month)) continue;
        if (!m.logError.empty()) {
            result.review.push_back(m.config.name + ": " + m.logError);
            continue;
        }
        const auto closing = m.liveClosing(month);
        if (!closing) {
            result.offline.push_back(m.config.name);
            continue;
        }
        const auto check = m.log.check(*closing);
        std::string problem = !check.errors.empty() ? check.errors.front() : !check.warnings.empty() ? check.warnings.front() : "";
        if (problem.empty()) problem = putClosing(m.id, *closing);
        if (problem.empty()) {
            ++result.registered;
            if (!ratioWarning(m.snapshot().last->rtc, m.snapshot().last->rtp).empty()) result.fallback.push_back(m.config.name);
        } else result.review.push_back(m.config.name + ": " + problem);
    }
    return result;
}

std::string MeterService::exportMonth(const Month& month, std::filesystem::path& file) const {
    const auto quoted = [](const std::string& text) {
        std::string out = "\"";
        for (const char c : text) {
            if (c == '"') out += '"';
            out += c;
        }
        return out + '"';
    };
    const auto s = summary(month);
    std::string out = "\xEF\xBB\xBF" "ano;mes;campus;medidor;local;modelo;data_anterior;leitura_anterior;data_leitura;leitura;"
                      "dias;fator;fator_origem;consumo_kwh;media_diaria_kwh;origem;situacao;observacao\r\n";
    for (const auto& row : s.rows) {
        const auto& config = row.meter->config;
        const Closing* c = row.closing;
        const Closing* previous = nullptr;
        for (const auto& other : row.meter->log.closings()) if (other.month < month) previous = &other;
        out += std::to_string(month.year) + ';' + std::to_string(month.month) + ';' + quoted(config.campus) + ';' +
               quoted(config.name) + ';' + quoted(config.location) + ';' + quoted(config.model) + ';' +
               (previous ? formatDateTime(previous->at) + ';' + plainNumber(previous->raw[kActiveEnergy]) : ";") + ';' +
               (c ? formatDateTime(c->at) + ';' + plainNumber(c->raw[kActiveEnergy]) : ";") + ';' +
               (c && c->months ? plainNumber(c->days, 1) : "") + ';' + (c ? plainNumber(c->factor, 9) + ';' + factorSourceName(c->factorSource) : ";") + ';' +
               (c ? plainNumber(c->consumption[kActiveEnergy], 3) + ';' + plainNumber(c->dailyAverage(), 3) : ";") + ';' +
               (c ? (c->manual ? "manual" : "modbus") : "") + ';' + quoted(c ? c->status() : "Falta registrar") + ';' +
               quoted(c ? c->note : "") + "\r\n";
    }
    char name[32];
    std::snprintf(name, sizeof(name), "%04d-%02d.csv", month.year, month.month);
    const auto folder = consumptionDir() / "fechamentos";
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    file = folder / name;
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream << out;
    stream.flush();
    return stream ? "" : "Não foi possível gravar " + toUtf8(file.filename()) + ". Se está aberto no Excel, feche e tente de novo";
}

std::string MeterService::writeReport(int id, const Month& month, std::filesystem::path& file) const {
    std::vector<const Meter*> meters;
    for (const auto& m : m_meters) if (!id || m.id == id) meters.push_back(&m);
    if (meters.empty()) return "Medidor não encontrado";
    char name[32];
    std::snprintf(name, sizeof(name), "%04d-%02d", month.year, month.month);
    const auto folder = consumptionDir() / "relatorios";
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    file = folder / fromUtf8(name + (id ? " " + fileNameFor(meters.front()->config.name) : std::string()) + ".html");
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream << monthlyReport(meters, month, !id, toLocal(std::chrono::system_clock::now()));
    stream.flush();
    return stream ? "" : "Não foi possível gravar o relatório em consumo/relatorios";
}

} // namespace fasor
