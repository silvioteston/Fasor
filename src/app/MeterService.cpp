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

std::string Meter::polarityWarning(const MeterSnapshot& s) const {
    if (s.reversedPhases.empty()) return {};
    return (s.reversedPhases.size() == 1 ? "Potência negativa na fase " : "Potência negativa nas fases ") + s.reversedPhases + ": possível TC invertido, ou geração não informada no cadastro";
}

std::string Meter::suppliedWarning(const Closing& c) const {
    if (config.generation != Generation::None) return {};
    // Na primeira leitura ainda não há consumo: valem os acumulados.
    const auto& energy = c.months ? c.consumption : c.raw;
    const double in = std::isnan(energy[kActiveEnergy]) ? 0 : energy[kActiveEnergy], out = energy[kSuppliedEnergy];
    if (!(out > 0.01 * (in + out))) return {};
    return "O medidor contou " + formatNumber(c.months ? out : out * c.factor, 2) + " kWh como energia fornecida, e o cadastro diz que não há "
           "geração. Com TC invertido, o consumo fica menor que o real";
}

MeterService::MeterService(std::filesystem::path dir) : m_dir(std::move(dir)), m_store(m_dir) {
    loadMaps();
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
    meter.worker = std::make_unique<MeterWorker>(meter.map, connection, std::chrono::seconds(c.intervalS), c.generation);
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
    try {
        m_store.removeMeter(id);
    } catch (const std::exception& e) {
        return e.what();
    }
    for (auto& m : m_meters) if (m.id == id) retire(m);
    std::erase_if(m_meters, [&](const Meter& m) { return m.id == id; });
    return {};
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

std::string MeterService::eraseClosing(int id, const Month& month) {
    Meter* meter = mutableFind(id);
    if (!meter) return "Medidor não encontrado";
    try {
        meter->log = m_store.eraseClosing(id, month);
        return {};
    } catch (const std::exception& e) {
        return e.what();
    }
}

std::vector<ClosingChange> MeterService::closingChanges(int id, const Month& month) { return m_store.closingChanges(id, month); }

ClosingCheck MeterService::check(const Meter& meter, const Closing& closing) const {
    auto result = meter.log.check(closing);
    if (auto warning = meter.suppliedWarning(result.computed); !warning.empty()) result.warnings.push_back(std::move(warning));
    if (!closing.manual)
        if (auto warning = meter.polarityWarning(meter.snapshot()); !warning.empty()) result.warnings.push_back(std::move(warning));
    return result;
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
        if (m.log.find(month)) continue;
        const auto closing = m.liveClosing(month);
        if (!closing) {
            result.offline.push_back(m.config.name);
            continue;
        }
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
    return meter ? write(exportDir(), fileNameFor(meter->config.name) + ".csv", meter->log.toCsv(), file) : "Medidor não encontrado";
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
    return write(exportDir(), name, out, file);
}

std::string MeterService::writeReport(int id, const Month& month, std::filesystem::path& file) const {
    std::vector<const Meter*> meters;
    for (const auto& m : m_meters) if (!id || m.id == id) meters.push_back(&m);
    if (meters.empty()) return "Medidor não encontrado";
    char name[32];
    std::snprintf(name, sizeof(name), "%04d-%02d", month.year, month.month);
    return write(m_dir / "relatorios", name + (id ? " " + fileNameFor(meters.front()->config.name) : std::string()) + ".html",
                 monthlyReport(meters, month, !id, toLocal(std::chrono::system_clock::now())), file);
}

} // namespace fasor
