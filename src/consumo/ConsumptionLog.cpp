#include "consumo/ConsumptionLog.h"

#include "app/Config.h"
#include "app/Format.h"
#include "app/Paths.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>

namespace fasor {

namespace {

constexpr double kTolerance = 1e-4; // arredondamento do registrador, em kWh
constexpr const char* kBom = "\xEF\xBB\xBF";

std::string describe(const Month& m) { return formatMonth(m); }

// Preenche os campos calculados de c em relação a previous.
void compute(Closing& c, const Closing* previous) {
    c.consumption = kNoValues;
    c.days = 0;
    c.months = 0;
    c.minimum = c.factorChanged = false;
    if (!previous) return;
    c.days = std::chrono::duration<double, std::ratio<86400>>(c.at - previous->at).count();
    c.months = c.month.since(previous->month);
    c.factorChanged = std::fabs(c.factor - previous->factor) > 1e-9 * previous->factor;
    for (size_t k = 0; k < kEnergies.size(); ++k) {
        double difference = c.raw[k] - previous->raw[k];
        if (c.restarted) {
            const bool known = !std::isnan(c.lastOld[k]);
            if (k == kActiveEnergy) c.minimum = !known;
            difference = (known ? c.lastOld[k] - previous->raw[k] : 0.0) +
                         (c.raw[k] - (std::isnan(c.firstNew[k]) ? 0.0 : c.firstNew[k]));
            if (std::isnan(previous->raw[k])) difference = kNoValue;
        }
        if (difference < 0 && difference > -kTolerance) difference = 0;
        if (difference >= 0) c.consumption[k] = difference * c.factor;
    }
}

void computeAll(std::vector<Closing>& closings) {
    for (size_t i = 0; i < closings.size(); ++i) compute(closings[i], i ? &closings[i - 1] : nullptr);
}

// O que torna c incoerente com a leitura anterior.
std::vector<std::string> conflicts(const Closing& c, const Closing& previous) {
    std::vector<std::string> errors;
    if (c.at <= previous.at)
        errors.push_back("A data deve ser posterior à da leitura de " + describe(previous.month) + " (" +
                         formatDateTime(previous.at) + ")");
    std::string lower;
    for (size_t k = 0; k < kEnergies.size(); ++k) {
        const std::string name = kEnergies[k].name;
        if (!c.restarted) {
            if (c.raw[k] < previous.raw[k] - kTolerance) lower += (lower.empty() ? "" : ", ") + name;
        } else {
            // Com a leitura maior que a anterior, supor início em zero contaria o registrador inteiro.
            if (std::isnan(c.firstNew[k]) && previous.raw[k] > kTolerance && c.raw[k] >= previous.raw[k])
                errors.push_back(name + ": a leitura não diminuiu. Informe a inicial depois do reset ou da troca (0 se foi zerado)");
            if (c.lastOld[k] < previous.raw[k] - kTolerance)
                errors.push_back(name + ": a leitura final antes do reset é menor que a de " + describe(previous.month));
            if (c.raw[k] < (std::isnan(c.firstNew[k]) ? 0.0 : c.firstNew[k]) - kTolerance)
                errors.push_back(name + ": a leitura atual é menor que a inicial depois do reset");
        }
    }
    if (!lower.empty())
        errors.push_back(lower + ": leitura menor que a de " + describe(previous.month) +
                         ". Se o medidor foi zerado ou trocado, marque essa opção");
    return errors;
}

std::vector<std::string> splitLine(const std::string& text, size_t& at, char separator) {
    std::vector<std::string> fields(1);
    bool quoted = false;
    for (; at < text.size(); ++at) {
        const char c = text[at];
        if (quoted) {
            if (c != '"') fields.back() += c;
            else if (at + 1 < text.size() && text[at + 1] == '"') fields.back() += text[++at];
            else quoted = false;
        } else if (c == '"' && fields.back().empty()) {
            quoted = true;
        } else if (c == separator) {
            fields.emplace_back();
        } else if (c == '\n') {
            ++at;
            break;
        } else if (c != '\r') {
            fields.back() += c;
        }
    }
    return fields;
}

bool isUtf8(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const size_t extra = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : 9;
        if (extra == 9 || i + extra >= s.size() + (extra == 0)) return false;
        for (size_t j = 1; j <= extra; ++j)
            if ((static_cast<unsigned char>(s[i + j]) & 0xC0) != 0x80) return false;
        i += extra + 1;
    }
    return true;
}

// O Excel grava "CSV" na codificação do Windows, e não em UTF-8.
std::string fromLatin1(const std::string& s) {
    std::string out;
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x80) {
            out += c;
        } else {
            out += static_cast<char>(0xC0 | (u >> 6));
            out += static_cast<char>(0x80 | (u & 0x3F));
        }
    }
    return out;
}

std::string quoted(const std::string& text) {
    if (text.find_first_of(";\"\r\n") == std::string::npos) return text;
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"') out += '"';
        out += c == '\r' || c == '\n' ? ' ' : c;
    }
    return out + '"';
}

std::string stamp() {
    auto text = formatDateTime(toLocal(std::chrono::system_clock::now())); // dd/mm/aaaa hh:mm:ss
    return text.substr(6, 4) + text.substr(3, 2) + text.substr(0, 2) + "-" + text.substr(11, 2) + text.substr(14, 2) +
           text.substr(17, 2);
}

} // namespace

const char* factorSourceName(FactorSource source) {
    return source == FactorSource::Device ? "medidor" : source == FactorSource::Typed ? "digitado" : source == FactorSource::Included ? "incluso" : "cadastro";
}

std::string Closing::status() const {
    if (months == 0) return "Primeira leitura";
    if (std::isnan(consumption[kActiveEnergy])) return "Leitura inconsistente";
    std::string text = restarted ? (minimum ? "Reset ou troca, consumo mínimo" : "Reset ou troca") : "Normal";
    if (months > 1) text = (restarted ? text + ", " : std::string()) + "Acumula " + std::to_string(months) + " meses";
    return text;
}

const Closing* ConsumptionLog::find(const Month& month) const {
    for (const auto& c : m_closings) if (c.month == month) return &c;
    return nullptr;
}

ClosingCheck ConsumptionLog::check(const Closing& closing) const {
    ClosingCheck r;
    r.computed = closing;
    const Closing* next = nullptr;
    for (const auto& c : m_closings) {
        if (c.month < closing.month) r.previous = c;
        else if (c.month == closing.month) r.replaces = true;
        else if (!next) next = &c;
    }

    if (closing.month.year < 2000 || closing.month.year > 2100 || closing.month.month < 1 || closing.month.month > 12)
        r.errors.push_back("Mês de referência inválido");
    if (closing.at > toLocal(std::chrono::system_clock::now()) + std::chrono::minutes(5))
        r.errors.push_back("A data da leitura está no futuro");
    // A leitura fecha o mês de referência perto da virada; longe disso, é engano de mês ou de data.
    const int distance = monthOf(closing.at).since(closing.month);
    if (distance < 0 || distance > 1)
        r.errors.push_back("A data da leitura deve cair no mês de referência ou no seguinte");
    if (!(closing.factor > 0)) r.errors.push_back("Fator inválido");
    if (std::isnan(closing.raw[kActiveEnergy])) r.errors.push_back("Informe a leitura de energia ativa consumida");
    for (size_t k = 0; k < kEnergies.size(); ++k)
        if (closing.raw[k] < 0 || closing.lastOld[k] < 0 || closing.firstNew[k] < 0)
            r.errors.push_back(std::string(kEnergies[k].name) + ": a leitura não pode ser negativa");

    if (r.previous) {
        for (auto& e : conflicts(closing, *r.previous)) r.errors.push_back(std::move(e));
    } else if (closing.restarted) {
        r.errors.push_back("Não há leitura anterior: reset ou troca não se aplica à primeira leitura");
    }
    compute(r.computed, r.previous ? &*r.previous : nullptr);

    if (next) {
        if (!conflicts(*next, closing).empty())
            r.errors.push_back("Incompatível com a leitura seguinte, de " + describe(next->month) + " (" +
                               formatDate(next->at) + ", " + formatNumber(next->raw[kActiveEnergy], 3) + " kWh)");
        else
            r.warnings.push_back("O consumo de " + describe(next->month) + " será recalculado");
    }
    if (!r.previous) return r;

    const auto& c = r.computed;
    if (c.minimum)
        r.warnings.push_back("Sem a leitura final antes do reset, o consumo calculado é o mínimo: falta o que foi "
                             "consumido entre a leitura anterior e o reset");
    if (c.months > 1)
        r.warnings.push_back("Esta leitura acumula o consumo de " + std::to_string(c.months) + " meses, desde " +
                             formatDate(r.previous->at));
    if (c.factorChanged)
        r.warnings.push_back("O fator RTC x RTP mudou de " + plainNumber(r.previous->factor) + " para " +
                             plainNumber(c.factor) + ". O novo vale para todo o período");

    const double average = c.dailyAverage();
    if (average == 0) r.warnings.push_back("O consumo do período é zero");
    double sum = 0;
    int count = 0;
    for (auto it = m_closings.rbegin(); it != m_closings.rend() && count < 6; ++it) {
        if (it->month >= closing.month || it->minimum || !(it->dailyAverage() > 0)) continue;
        sum += it->dailyAverage();
        ++count;
    }
    if (count >= 2 && average > 0) {
        const double ratio = average / (sum / count);
        if (ratio > 3 || ratio < 1.0 / 3)
            r.warnings.push_back("Média diária de " + formatNumber(average, 1) + " kWh, contra " +
                                 formatNumber(sum / count, 1) + " kWh nos meses anteriores. Confira se houve reset, "
                                 "troca de medidor ou mudança de RTC");
    }
    return r;
}

void ConsumptionLog::put(const Closing& closing) {
    ConsumptionLog current(m_file);
    current.load(); // o arquivo pode ter sido editado fora do programa
    if (const auto check = current.check(closing); !check.errors.empty()) throw std::runtime_error(check.errors.front());
    auto closings = current.m_closings;
    std::erase_if(closings, [&](const Closing& c) { return c.month == closing.month; });
    closings.push_back(closing);
    std::sort(closings.begin(), closings.end(), [](const Closing& a, const Closing& b) { return a.month < b.month; });
    computeAll(closings);
    write(closings);
    load();
}

void ConsumptionLog::erase(const Month& month) {
    ConsumptionLog current(m_file);
    current.load();
    auto closings = current.m_closings;
    std::erase_if(closings, [&](const Closing& c) { return c.month == month; });
    // Um reset marcado na leitura seguinte foi informado em relação à que está sendo excluída.
    for (size_t i = 0; i < closings.size(); ++i) {
        if (closings[i].month < month) continue;
        if (i == 0) {
            closings[i].restarted = false;
            closings[i].lastOld = closings[i].firstNew = kNoValues;
        } else if (const auto errors = conflicts(closings[i], closings[i - 1]); !errors.empty()) {
            throw std::runtime_error("A leitura de " + describe(closings[i].month) + " ficaria inconsistente. " + errors.front());
        }
        break;
    }
    computeAll(closings);
    write(closings);
    load();
}

void ConsumptionLog::load() {
    std::vector<Closing> closings;
    if (!std::filesystem::exists(m_file)) {
        m_closings.clear();
        return;
    }
    std::ifstream in(m_file, std::ios::binary);
    if (!in) throw std::runtime_error("não foi possível abrir " + toUtf8(m_file.filename()));
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (text.rfind(kBom, 0) == 0) text.erase(0, 3);
    if (!isUtf8(text)) text = fromLatin1(text);

    size_t at = 0;
    std::map<std::string, size_t> columns;
    const auto header = splitLine(text, at, ';');
    for (size_t i = 0; i < header.size(); ++i) columns[trimmed(header[i])] = i;

    std::vector<EnergyValues> stored;
    for (int line = 2; at < text.size(); ++line) {
        const auto fields = splitLine(text, at, ';');
        if (std::all_of(fields.begin(), fields.end(), [](const auto& f) { return trimmed(f).empty(); })) continue;

        const auto fail = [&](const std::string& column) {
            throw std::runtime_error(toUtf8(m_file.filename()) + ", linha " + std::to_string(line) + ": valor inválido em '" + column + "'");
        };
        const auto value = [&](const std::string& column, bool needed) -> std::string {
            const auto it = columns.find(column);
            const auto found = it != columns.end() && it->second < fields.size() ? trimmed(fields[it->second]) : "";
            if (needed && found.empty()) fail(column);
            return found;
        };
        const auto number = [&](const std::string& column, bool needed) {
            const auto found = value(column, needed);
            if (found.empty()) return kNoValue;
            const auto parsed = parseBrazilianNumber(found);
            if (!parsed) fail(column);
            return parsed.value_or(kNoValue);
        };

        Closing c;
        const double year = number("ano", true), month = number("mes", true);
        if (year != std::floor(year) || year < 2000 || year > 2100) fail("ano");
        if (month != std::floor(month) || month < 1 || month > 12) fail("mes");
        c.month = {static_cast<int>(year), static_cast<int>(month)};
        const auto when = parseDateTime(value("data_leitura", true));
        if (!when) fail("data_leitura");
        c.at = *when;
        c.manual = value("origem", false) == "manual";
        c.factor = number("fator", true);
        if (!(c.factor > 0)) fail("fator");
        const auto source = value("fator_origem", false);
        c.factorSource = source == "medidor" ? FactorSource::Device : source == "digitado" ? FactorSource::Typed : source == "incluso" ? FactorSource::Included : FactorSource::Registry;
        c.restarted = value("reset", false) == "sim";
        c.note = value("observacao", false);
        EnergyValues written = kNoValues;
        for (size_t k = 0; k < kEnergies.size(); ++k) {
            const std::string prefix = kEnergies[k].column;
            c.raw[k] = number(prefix + "_leitura", k == kActiveEnergy);
            written[k] = number(prefix + "_consumo", false);
            c.lastOld[k] = number(prefix + "_final_antes", false);
            c.firstNew[k] = number(prefix + "_inicial_depois", false);
        }
        if (!closings.empty() && c.month <= closings.back().month) fail("mes"); // repetido ou fora de ordem
        closings.push_back(std::move(c));
        stored.push_back(written);
    }
    computeAll(closings);
    for (size_t i = 0; i < closings.size(); ++i)
        for (size_t k = 0; k < kEnergies.size(); ++k) {
            const double a = stored[i][k], b = closings[i].consumption[k];
            if (!std::isnan(a) && !(std::fabs(a - b) <= 0.01)) closings[i].editedOutside = true;
        }
    m_closings = std::move(closings);
}

void ConsumptionLog::write(const std::vector<Closing>& closings) const {
    std::string out = std::string(kBom) + "ano;mes;data_leitura;origem;situacao;dias;fator;fator_origem";
    for (const auto& e : kEnergies) out += std::string(";") + e.column + "_leitura;" + e.column + "_consumo";
    out += ";media_diaria;reset";
    for (const auto& e : kEnergies) out += std::string(";") + e.column + "_final_antes;" + e.column + "_inicial_depois";
    out += ";observacao\r\n";
    for (const auto& c : closings) {
        out += std::to_string(c.month.year) + ';' + std::to_string(c.month.month) + ';' + formatDateTime(c.at) + ';' +
               (c.manual ? "manual" : "modbus") + ';' + quoted(c.status()) + ';' +
               (c.months ? plainNumber(c.days, 1) : "") + ';' + plainNumber(c.factor, 9) + ';' + factorSourceName(c.factorSource);
        for (size_t k = 0; k < kEnergies.size(); ++k)
            out += ';' + plainNumber(c.raw[k]) + ';' + plainNumber(c.consumption[k], 3);
        out += ';' + plainNumber(c.dailyAverage(), 3) + ';' + (c.restarted ? "sim" : "nao");
        for (size_t k = 0; k < kEnergies.size(); ++k) out += ';' + plainNumber(c.lastOld[k]) + ';' + plainNumber(c.firstNew[k]);
        out += ';' + quoted(c.note) + "\r\n";
    }

    namespace fs = std::filesystem;
    const std::string name = toUtf8(m_file.filename());
    std::error_code ec;
    fs::create_directories(m_file.parent_path(), ec);
    if (fs::exists(m_file)) {
        const auto copies = m_file.parent_path() / "copias";
        fs::create_directories(copies, ec);
        auto copy = m_file.stem();
        copy += "-" + stamp() + ".csv";
        fs::copy_file(m_file, copies / copy, fs::copy_options::overwrite_existing, ec);
        if (ec) throw std::runtime_error("Não foi possível guardar a cópia de segurança de " + name + ". Nada foi alterado");
    }
    auto temporary = m_file;
    temporary += ".tmp";
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        stream << out;
        stream.flush();
        if (!stream) throw std::runtime_error("Não foi possível gravar na pasta consumo. Nada foi alterado");
    }
    fs::rename(temporary, m_file, ec);
    if (ec) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        throw std::runtime_error("Não foi possível gravar " + name + ". Se ele está aberto no Excel, feche e tente de novo");
    }
}

std::string fileNameFor(const std::string& meterName) {
    std::string name;
    for (const char c : trimmed(meterName)) {
        const bool bad = static_cast<unsigned char>(c) < 0x20 || std::string("<>:\"/\\|?*").find(c) != std::string::npos;
        name += bad ? '-' : c;
    }
    while (!name.empty() && (name.back() == '.' || name.back() == ' ')) name.pop_back();
    // Nomes de dispositivo do Windows, proibidos mesmo com extensão
    for (const char* device : {"con", "prn", "aux", "nul"})
        if (sameName(name.substr(0, name.find('.')), device)) return "_" + name;
    for (const char* prefix : {"com", "lpt"})
        if (name.size() >= 4 && sameName(name.substr(0, 3), prefix) && name[3] >= '0' && name[3] <= '9' &&
            (name.size() == 4 || name[4] == '.'))
            return "_" + name;
    return name.empty() ? "_" : name;
}

std::optional<double> parseBrazilianNumber(const std::string& input) {
    std::string text = trimmed(input);
    const auto comma = text.find(',');
    const auto digits = [](const std::string& s) { return !s.empty() && s.find_first_not_of("0123456789") == std::string::npos; };
    if (comma != std::string::npos) {
        // Pontos só como separador de milhar, em grupos de três
        std::string integer = text.substr(0, comma), clean;
        if (text.find_first_of(".,", comma + 1) != std::string::npos) return std::nullopt;
        for (size_t start = 0;;) {
            const auto dot = integer.find('.', start);
            const auto group = integer.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
            if (start != 0 && (group.size() != 3 || !digits(group))) return std::nullopt;
            clean += group;
            if (dot == std::string::npos) break;
            start = dot + 1;
        }
        text = clean + '.' + text.substr(comma + 1);
    } else if (const auto dot = text.find('.'); dot != std::string::npos) {
        // "7.085" pode ser 7085 ou 7,085. Como vira cobrança, é melhor perguntar do que adivinhar.
        if (text.size() - dot - 1 == 3 || text.find('.', dot + 1) != std::string::npos) return std::nullopt;
    }
    double value = 0;
    const char* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc() || ptr != end || !std::isfinite(value)) return std::nullopt;
    return value;
}

std::string plainNumber(double value, int maxDecimals) {
    if (!std::isfinite(value)) return {};
    char buffer[400];
    std::snprintf(buffer, sizeof(buffer), "%.*f", maxDecimals, value);
    std::string text = buffer;
    if (text.find('.') != std::string::npos) {
        text.erase(text.find_last_not_of('0') + 1);
        if (text.back() == '.') text.pop_back();
    }
    std::replace(text.begin(), text.end(), '.', ',');
    return text == "-0" ? "0" : text;
}

} // namespace fasor
