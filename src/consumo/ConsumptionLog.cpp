// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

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

// Preenche os campos calculados de c em relação a previous.
void compute(Closing& c, const Closing* previous) {
    c.consumption = c.unbilled = kNoValues;
    c.days = 0;
    c.months = 0;
    c.minimum = c.factorChanged = false;
    if (!previous) return;
    if (c.kind == ReadingKind::Opening) {
        for (size_t k = 0; k < kEnergies.size(); ++k) // se diminuiu, foi zerado ou trocado na pausa: não há como saber
            if (const double difference = c.raw[k] - previous->raw[k]; difference >= 0) c.unbilled[k] = difference * c.factor;
        return;
    }
    c.days = std::chrono::duration<double, std::ratio<86400>>(c.at - previous->at).count();
    c.months = std::max(1, c.month.since(previous->month) + (previous->kind == ReadingKind::Opening ? 1 : 0));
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
        errors.push_back("A data deve ser posterior à da leitura anterior, " + formatDateTime(previous.at));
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
                errors.push_back(name + ": a leitura final antes do reset é menor que a anterior, de " + formatDate(previous.at));
            if (c.raw[k] < (std::isnan(c.firstNew[k]) ? 0.0 : c.firstNew[k]) - kTolerance)
                errors.push_back(name + ": a leitura atual é menor que a inicial depois do reset");
        }
    }
    if (!lower.empty())
        errors.push_back(lower + ": leitura menor que a anterior, de " + formatDate(previous.at) +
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

} // namespace

const char* factorSourceName(FactorSource source) {
    return source == FactorSource::Device ? "medidor" : source == FactorSource::Typed ? "digitado" : source == FactorSource::Included ? "incluso" : "cadastro";
}

FactorSource factorSourceFrom(const std::string& name) {
    for (const auto source : {FactorSource::Device, FactorSource::Typed, FactorSource::Included})
        if (name == factorSourceName(source)) return source;
    return FactorSource::Registry;
}

const char* readingKindName(ReadingKind kind) {
    return kind == ReadingKind::Opening ? "abertura" : kind == ReadingKind::Pause ? "pausa" : "leitura";
}

ReadingKind readingKindFrom(const std::string& name) {
    return name == "abertura" ? ReadingKind::Opening : name == "pausa" ? ReadingKind::Pause : ReadingKind::Normal;
}

const char* readingOriginName(ReadingOrigin origin) {
    return origin == ReadingOrigin::Typed ? "manual" : origin == ReadingOrigin::Memory ? "memoria" : "modbus";
}

ReadingOrigin readingOriginFrom(const std::string& name) {
    return name == "manual" ? ReadingOrigin::Typed : name == "memoria" ? ReadingOrigin::Memory : ReadingOrigin::Modbus;
}

std::string ClosingEdit::text() const {
    std::string out;
    for (const auto& c : changes) out += (out.empty() ? "" : "; ") + c.text;
    return out;
}

std::string ClosingEdit::text(const std::vector<size_t>& energies) const {
    ClosingEdit filtered;
    for (const auto& c : changes)
        if (!c.energy || std::find(energies.begin(), energies.end(), *c.energy) != energies.end()) filtered.changes.push_back(c);
    return filtered.text();
}

std::string Closing::status() const {
    if (kind == ReadingKind::Opening) return "Abertura";
    if (std::isnan(consumption[kActiveEnergy])) return "Leitura inconsistente";
    std::string text = restarted ? (minimum ? "Reset ou troca, consumo mínimo" : "Reset ou troca") : "Normal";
    if (months > 1) text = (restarted ? text + ", " : std::string()) + "Acumula " + std::to_string(months) + " meses";
    if (kind == ReadingKind::Pause) text = text == "Normal" ? "Fechamento com pausa" : text + ", com pausa";
    return text;
}

const Closing* ConsumptionLog::find(int id) const {
    for (const auto& c : m_closings) if (c.id == id) return &c;
    return nullptr;
}

const Closing* ConsumptionLog::previous(const Closing& closing) const {
    if (closing.kind == ReadingKind::Opening) return nullptr;
    const Closing* found = nullptr;
    for (const auto& c : m_closings) if (c.at < closing.at && c.id != closing.id) found = &c;
    return found;
}

MonthTotal ConsumptionLog::total(const Month& month) const {
    MonthTotal t;
    for (const auto& c : m_closings) {
        if (c.month != month || c.kind == ReadingKind::Opening) continue;
        t.closings.push_back(&c);
        t.unsure |= c.minimum || c.months > 1;
        for (size_t k = 0; k < kEnergies.size(); ++k)
            if (!std::isnan(c.consumption[k])) t.consumption[k] = (std::isnan(t.consumption[k]) ? 0 : t.consumption[k]) + c.consumption[k];
    }
    return t;
}

bool ConsumptionLog::pending(const Month& month) const {
    if (m_closings.empty()) return true;
    const auto& last = m_closings.back();
    if (last.kind == ReadingKind::Pause) return false;
    return last.kind == ReadingKind::Opening ? last.month <= month : last.month < month;
}

Closing ConsumptionLog::draft(LocalTime now) const {
    Closing c;
    c.at = now;
    if (m_closings.empty() || paused()) {
        c.kind = ReadingKind::Opening;
        c.month = openingMonth(now);
        return c;
    }
    c.month = std::max(closingMonth(now), m_closings.back().month);
    if (!pending(c.month) && c.month < monthOf(now)) c.month = c.month.plus(1); // já fechado: o seguinte
    return c;
}

ClosingCheck ConsumptionLog::check(const Closing& closing) const {
    ClosingCheck r;
    r.computed = closing;
    const bool opening = closing.kind == ReadingKind::Opening;
    std::optional<Closing> next;
    bool other = false;
    for (const auto& c : m_closings) {
        if (c.id == closing.id && closing.id) continue;
        other = true;
        if (c.at == closing.at) r.errors.push_back("Já existe uma leitura nessa data e hora");
        else if (c.at < closing.at) r.previous = c;
        else if (!next) next = c;
    }

    if (closing.month.year < 2000 || closing.month.year > 2100 || closing.month.month < 1 || closing.month.month > 12)
        r.errors.push_back("Mês de referência inválido");
    if (closing.at > toLocal(std::chrono::system_clock::now()) + std::chrono::minutes(5))
        r.errors.push_back("A data da leitura está no futuro");
    // A leitura fecha o mês de referência perto da virada; longe disso, é engano de mês ou de data.
    const int distance = monthOf(closing.at).since(closing.month);
    if (opening && (distance < -1 || distance > 0))
        r.errors.push_back("O primeiro mês a faturar deve ser o da abertura ou o seguinte");
    if (!opening && (distance < 0 || distance > 1))
        r.errors.push_back("A data da leitura deve cair no mês de referência ou no seguinte");
    if (!(closing.factor > 0)) r.errors.push_back("Fator inválido");
    if (std::isnan(closing.raw[kActiveEnergy])) r.errors.push_back("Informe a leitura de energia ativa consumida");
    for (size_t k = 0; k < kEnergies.size(); ++k)
        if (closing.raw[k] < 0 || closing.lastOld[k] < 0 || closing.firstNew[k] < 0)
            r.errors.push_back(std::string(kEnergies[k].name) + ": a leitura não pode ser negativa");

    if (!r.previous && !opening)
        r.errors.push_back(other ? "A data deve ser posterior à da abertura, " + formatDateTime(next->at) + ". Para abrir em uma data anterior, clique na abertura e corrija" : "A primeira leitura é sempre uma abertura");
    if (opening && closing.restarted) r.errors.push_back("Reset ou troca não se aplica a uma abertura");
    if (r.previous) {
        const bool paused = r.previous->kind == ReadingKind::Pause;
        if (opening && !paused) r.errors.push_back("O ciclo anterior está aberto. Para uma nova abertura, antes feche com pausa");
        if (!opening && paused) r.errors.push_back("O medidor está pausado desde " + formatDate(r.previous->at) + ". Registre uma abertura");
        if (closing.month < r.previous->month) r.errors.push_back("O mês deve ser " + formatMonth(r.previous->month) + " ou posterior, por causa da leitura anterior");
        if (!opening) for (auto& e : conflicts(closing, *r.previous)) r.errors.push_back(std::move(e));
    }
    compute(r.computed, r.previous ? &*r.previous : nullptr);

    if (next) {
        const std::string which = "a leitura seguinte, de " + formatDate(next->at);
        const bool reopens = next->kind == ReadingKind::Opening;
        if (reopens && closing.kind != ReadingKind::Pause)
            r.errors.push_back("Incompatível com " + which + ", que é uma abertura");
        else if (!reopens && closing.kind == ReadingKind::Pause)
            r.errors.push_back("Só dá para pausar na última leitura, e " + which + ", continua o ciclo");
        else if (next->month < closing.month || (!reopens && !conflicts(*next, closing).empty()))
            r.errors.push_back("Incompatível com " + which + " (" + formatMonth(next->month) + ", " + formatNumber(next->raw[kActiveEnergy], 3) + " kWh)");
        else if (!reopens)
            r.warnings.push_back("O consumo de " + formatMonth(next->month) + " será recalculado");
    }
    if (!r.previous) return r;

    const auto& c = r.computed;
    if (opening) return r;
    if (!closing.id && r.previous->kind == ReadingKind::Normal && r.previous->month == closing.month)
        r.warnings.push_back("O mês " + formatMonth(closing.month) + " já tem um fechamento, em " + formatDate(r.previous->at) +
                             ". Este será outro ciclo do mesmo mês");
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
        if (it->at >= closing.at || it->id == closing.id || it->minimum || !(it->dailyAverage() > 0)) continue;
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

ConsumptionLog::ConsumptionLog(std::vector<Closing> closings) : m_closings(std::move(closings)) { computeAll(m_closings); }

void ConsumptionLog::put(const Closing& closing) {
    if (const auto result = check(closing); !result.errors.empty()) throw std::runtime_error(result.errors.front());
    Closing added = closing;
    if (!added.id) {
        for (const auto& c : m_closings) added.id = std::max(added.id, c.id);
        ++added.id;
    }
    std::erase_if(m_closings, [&](const Closing& c) { return c.id == added.id; });
    m_closings.push_back(added);
    std::sort(m_closings.begin(), m_closings.end(), [](const Closing& a, const Closing& b) { return a.at < b.at; });
    computeAll(m_closings);
}

void ConsumptionLog::erase(int id) {
    auto closings = m_closings;
    const auto it = std::find_if(closings.begin(), closings.end(), [&](const Closing& c) { return c.id == id; });
    if (it == closings.end()) return;
    const bool last = it + 1 == closings.end();
    if (const auto next = closings.erase(it); !last) {
        const std::string which = "a leitura seguinte, de " + formatDate(next->at);
        if (next == closings.begin()) {
            // A seguinte passa a ser a abertura. O reset marcado nela era em relação à excluída.
            if (next->kind == ReadingKind::Pause) throw std::runtime_error("Antes, exclua " + which);
            if (next->kind == ReadingKind::Normal) {
                next->kind = ReadingKind::Opening;
                next->month = next->month.plus(1);
            }
            next->restarted = false;
            next->lastOld = next->firstNew = kNoValues;
        } else {
            const auto& previous = *(next - 1);
            if ((next->kind == ReadingKind::Opening) != (previous.kind == ReadingKind::Pause))
                throw std::runtime_error("Antes, exclua " + which);
            if (next->kind != ReadingKind::Opening)
                if (const auto errors = conflicts(*next, previous); !errors.empty())
                    throw std::runtime_error("Sem esta leitura, " + which + ", ficaria inconsistente. " + errors.front());
        }
    }
    computeAll(closings);
    m_closings = std::move(closings);
}

ConsumptionLog ConsumptionLog::fromCsv(const std::filesystem::path& file) {
    std::vector<Closing> closings;
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("não foi possível abrir " + toUtf8(file.filename()));
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (text.rfind(kBom, 0) == 0) text.erase(0, 3);
    if (!isUtf8(text)) text = fromLatin1(text);

    size_t at = 0;
    std::map<std::string, size_t> columns;
    const auto header = splitLine(text, at, ';');
    for (size_t i = 0; i < header.size(); ++i) columns[trimmed(header[i])] = i;

    for (int line = 2; at < text.size(); ++line) {
        const auto fields = splitLine(text, at, ';');
        if (std::all_of(fields.begin(), fields.end(), [](const auto& f) { return trimmed(f).empty(); })) continue;

        const auto fail = [&](const std::string& column) {
            throw std::runtime_error(toUtf8(file.filename()) + ", linha " + std::to_string(line) + ": valor inválido em '" + column + "'");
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
        c.origin = readingOriginFrom(value("origem", false));
        c.factor = number("fator", true);
        if (!(c.factor > 0)) fail("fator");
        c.factorSource = factorSourceFrom(value("fator_origem", false));
        c.restarted = value("reset", false) == "sim";
        c.note = value("observacao", false);
        for (size_t k = 0; k < kEnergies.size(); ++k) {
            const std::string prefix = kEnergies[k].column;
            c.raw[k] = number(prefix + "_leitura", k == kActiveEnergy);
            c.lastOld[k] = number(prefix + "_final_antes", false);
            c.firstNew[k] = number(prefix + "_inicial_depois", false);
        }
        if (!closings.empty() && c.month <= closings.back().month) fail("mes"); // repetido ou fora de ordem
        c.id = static_cast<int>(closings.size()) + 1;
        closings.push_back(std::move(c));
    }
    if (!closings.empty()) { // a primeira leitura daquelas versões é a abertura
        closings.front().kind = ReadingKind::Opening;
        closings.front().month = closings.front().month.plus(1);
        closings.front().restarted = false;
    }
    return ConsumptionLog(std::move(closings));
}

std::string ConsumptionLog::toCsv() const {
    std::string out = std::string(kBom) + "ano;mes;tipo;data_leitura;origem;situacao;dias;fator;fator_origem";
    for (const auto& e : kEnergies) out += std::string(";") + e.column + "_leitura;" + e.column + "_consumo";
    out += ";ativa_na_pausa;media_diaria;reset";
    for (const auto& e : kEnergies) out += std::string(";") + e.column + "_final_antes;" + e.column + "_inicial_depois";
    out += ";observacao;edicao\r\n";
    for (const auto& c : m_closings) {
        out += std::to_string(c.month.year) + ';' + std::to_string(c.month.month) + ';' + readingKindName(c.kind) + ';' + formatDateTime(c.at) + ';' +
               readingOriginName(c.origin) + ';' + quoted(c.status()) + ';' +
               (c.months ? plainNumber(c.days, 1) : "") + ';' + plainNumber(c.factor, 9) + ';' + factorSourceName(c.factorSource);
        for (size_t k = 0; k < kEnergies.size(); ++k)
            out += ';' + plainNumber(c.raw[k]) + ';' + plainNumber(c.consumption[k], 3);
        out += ';' + plainNumber(c.unbilled[kActiveEnergy], 3) + ';' + plainNumber(c.dailyAverage(), 3) + ';' + (c.restarted ? "sim" : "nao");
        for (size_t k = 0; k < kEnergies.size(); ++k) out += ';' + plainNumber(c.lastOld[k]) + ';' + plainNumber(c.firstNew[k]);
        out += ';' + quoted(c.note) + ';' + quoted(c.edit ? "Editada em " + formatDateTime(c.edit->at).substr(0, 16) + ": " + c.edit->text() : "") + "\r\n";
    }
    return out;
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
