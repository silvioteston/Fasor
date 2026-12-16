// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "app/Report.h"

#include "app/Format.h"
#include "app/Version.h"

#include <algorithm>
#include <cmath>

namespace fasor {

namespace {

constexpr const char* kStyle = R"(
:root { --ink: #16202b; --muted: #5b6875; --line: #d7dde3; --accent: #1f5fa8; --warning: #8a4b00; }
* { box-sizing: border-box; }
body { margin: 0; background: #e9edf1; color: var(--ink); font: 10pt/1.4 "Segoe UI", Roboto, "Noto Sans", Arial, sans-serif; }
.bar { position: sticky; top: 0; display: flex; gap: 16px; align-items: center; padding: 10px 24px; background: var(--ink); color: #fff; }
.bar button { font: inherit; font-weight: 600; padding: 7px 18px; border: 0; border-radius: 5px; background: #fff; color: var(--ink); cursor: pointer; }
.sheet { display: flex; flex-direction: column; width: 210mm; min-height: 297mm; margin: 20px auto; padding: 16mm 17mm 12mm; background: #fff; box-shadow: 0 1px 6px #0003; }
header { display: flex; justify-content: space-between; align-items: baseline; padding-bottom: 8px; border-bottom: 2px solid var(--accent); }
header b { font-size: 12pt; }
header span, .muted, footer, dt, th { color: var(--muted); }
h1 { margin: 12px 0 0; font-size: 20pt; line-height: 1.2; overflow-wrap: anywhere; }
h2 { margin: 15px 0 4px; font-size: 11pt; }
p { margin: 4px 0; }
.total { display: flex; flex-wrap: wrap; gap: 6px 44px; align-items: flex-end; margin-top: 14px; padding: 10px 16px; border: 1px solid var(--line); border-radius: 6px; }
.total div span { display: block; color: var(--muted); font-size: 9.5pt; }
.total div b { font-size: 13pt; font-weight: 600; }
.total div:first-child { flex-basis: 100%; }
.total div:first-child b { font-size: 24pt; line-height: 1.15; }
table { width: 100%; border-collapse: collapse; font-variant-numeric: tabular-nums; }
th { font-size: 9pt; font-weight: 600; text-align: left; vertical-align: bottom; }
th, td { padding: 4px 8px; border-bottom: 1px solid var(--line); }
th:first-child, td:first-child { padding-left: 0; }
td { vertical-align: top; overflow-wrap: anywhere; }
.n { text-align: right; white-space: nowrap; }
tr { break-inside: avoid; }
dl { display: grid; grid-template-columns: max-content 1fr max-content 1fr; gap: 2px 16px; margin: 0; }
.wide { grid-column: 2 / -1; }
dd { margin: 0; overflow-wrap: anywhere; }
.notice { margin-top: 14px; padding: 8px 12px; border-left: 3px solid var(--warning); color: var(--warning); }
svg { display: block; width: 100%; height: auto; }
svg text { font-size: 11px; fill: var(--ink); text-anchor: middle; }
svg .axis { fill: var(--muted); }
footer { margin-top: auto; padding-top: 8px; border-top: 1px solid var(--line); font-size: 8.5pt; }
.footnotes { margin-top: auto; padding-top: 10px; font-size: 8.5pt; }
.footnotes p { margin: 1px 0; }
.footnotes + footer { margin-top: 8px; }
.space { height: 14px; }
@page { size: A4; margin: 14mm 15mm 12mm; }
@media print {
  body { background: none; }
  .bar { display: none; }
  .sheet { width: auto; min-height: 268mm; margin: 0; padding: 0; box-shadow: none; }
}
)";

std::string escaped(const std::string& text) {
    std::string out;
    for (const char c : text) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else out += c;
    }
    return out;
}

std::string monthTitle(const Month& m) { return std::string(monthName(m.month)) + " de " + std::to_string(m.year); }
std::string shortDateTime(LocalTime at) { return formatDateTime(at).substr(0, 16); }
std::string reading(double value) { return formatNumber(value, 3); }

std::string consumption(const Closing& c, size_t energy) {
    if (std::isnan(c.consumption[energy])) return "--";
    return formatNumber(c.consumption[energy], 2) + " " + kEnergies[energy].unit;
}

// O faturamento usa só a energia ativa consumida. A fornecida interessa a quem tem geração própria.
std::vector<size_t> shownEnergies(const Meter& m) {
    if (m.config.generation == Generation::None) return {kActiveEnergy};
    return {kActiveEnergy, kSuppliedEnergy};
}

const char* originText(ReadingOrigin origin) {
    switch (origin) {
        case ReadingOrigin::Typed: return "Digitada";
        case ReadingOrigin::Memory: return "Memória de massa do medidor: total acumulado menos o consumo desde essa data";
        case ReadingOrigin::Modbus: break;
    }
    return "Lida do medidor por Modbus TCP";
}

std::string editText(const Closing* c, const std::vector<size_t>& energies) { return c && c->edit ? c->edit->text(energies) : std::string(); }
const char* mark(bool edited) { return edited ? "*" : ""; }

// O consumo sai de duas leituras: a edição de qualquer uma o altera.
bool usesEdited(const Meter& m, const Closing& c, const std::vector<size_t>& energies) {
    return !editText(&c, energies).empty() || !editText(m.log.previous(c), energies).empty();
}

std::string footnotes(const Meter& m, const Closing& c) {
    const auto energies = shownEnergies(m);
    const Closing* previous = m.log.previous(c);
    std::string details, others;
    for (const Closing* shown : {previous, &c})
        if (const auto text = editText(shown, energies); !text.empty())
            details += "<p>" + std::string(shown->kind == ReadingKind::Opening ? "Abertura" : "Leitura") + " de " + formatDate(shown->at) + ", editada em " +
                       shortDateTime(shown->edit->at) + ": " + escaped(text) + "." +
                       (shown == previous && !shown->note.empty() ? " Observação: " + escaped(shown->note) : "") + "</p>\n";
    for (const auto& other : m.log.closings()) // as demais que entram no gráfico
        if (&other != previous && other.at < c.at && c.month.since(other.month) <= 12 && !editText(&other, {kActiveEnergy}).empty())
            others += (others.empty() ? "" : ", ") + formatDate(other.at);
    if (!others.empty()) details += "<p>No gráfico, também foram editadas as leituras de " + others + ".</p>\n";
    return details.empty() ? "" : "<div class=\"footnotes\"><p><b>* Houve edição manual.</b> Os valores com asterisco usam leitura alterada depois do registro.</p>\n" + details + "</div>\n";
}

std::string header(const std::string& right) {
    return "<header><b>Relatório de consumo de energia</b><span>" + right + "</span></header>\n";
}

std::string footer(LocalTime now) {
    return "<div class=\"space\"></div><footer>Gerado pelo Fasor " + escaped(appVersion()) + " (" + escaped(appCommit()) + ") em " +
           shortDateTime(now) + ".</footer>\n";
}

// Consumo dos 12 meses que terminam no do relatório. Todas as barras levam o valor: no papel não há dica ao passar o mouse.
std::string chart(const Meter& m, const Month& month) {
    constexpr double kWidth = 680, kTop = 22, kBase = 122, kSlot = kWidth / 12, kBar = 24;
    double maximum = 0;
    int bars = 0;
    for (int i = 0; i < 12; ++i) {
        const double value = m.log.total(month.plus(-i)).consumption[kActiveEnergy];
        if (std::isnan(value)) continue;
        maximum = std::max(maximum, value);
        ++bars;
    }
    if (bars < 2 || maximum <= 0) return {};

    const auto number = [](double v) {
        std::string text = formatNumber(v, 1);
        std::replace(text.begin(), text.end(), ',', '.');
        return text;
    };
    std::string out = "<h2>Consumo nos últimos 12 meses, em kWh</h2>\n<svg viewBox=\"0 0 680 156\" role=\"img\" aria-label=\"Consumo mensal em kWh\">\n"
                      "<line x1=\"0\" x2=\"680\" y1=\"122.5\" y2=\"122.5\" stroke=\"#d7dde3\"/>\n";
    bool marked = false;
    for (int i = 0; i < 12; ++i) {
        const Month at = month.plus(i - 11);
        const double center = (i + 0.5) * kSlot;
        out += "<text class=\"axis\" x=\"" + number(center) + "\" y=\"137\">" + std::string(monthName(at.month)).substr(0, 3) + "</text>\n";
        if (i == 0 || at.month == 1) out += "<text class=\"axis\" x=\"" + number(center) + "\" y=\"151\">" + std::to_string(at.year) + "</text>\n";
        const auto total = m.log.total(at);
        const double value = total.consumption[kActiveEnergy];
        if (std::isnan(value)) continue;
        const bool unsure = total.unsure;
        const bool edited = std::any_of(total.closings.begin(), total.closings.end(), [&](const Closing* c) { return usesEdited(m, *c, {kActiveEnergy}); });
        marked |= unsure;
        const double height = std::max(0.0, value / maximum * (kBase - kTop));
        const double radius = std::min(4.0, height), left = center - kBar / 2, top = kBase - height;
        if (height > 0)
            out += "<path fill=\"" + std::string(at == month ? "#1f5fa8" : "#9dbce0") + "\" d=\"M" + number(left) + " " + number(kBase) + "V" +
                   number(top + radius) + "q0 -" + number(radius) + " " + number(radius) + " -" + number(radius) + "h" + number(kBar - 2 * radius) +
                   "q" + number(radius) + " 0 " + number(radius) + " " + number(radius) + "V" + number(kBase) + "z\"/>\n";
        out += "<text x=\"" + number(center) + "\" y=\"" + number(top - 6) + "\"" + (at == month ? " font-weight=\"700\"" : "") + ">" +
               formatNumber(value, value < 100 ? 1 : 0) + (unsure ? "!" : "") + mark(edited) + "</text>\n";
    }
    out += "</svg>\n";
    if (marked) out += "<p class=\"muted\">! Houve reset ou acúmulo de meses: o valor não é o consumo exato daquele mês.</p>\n";
    return out;
}

std::string row(const char* label, const std::string& value, bool wide = false) {
    return value.empty() ? "" : "<dt>" + std::string(label) + "</dt><dd" + (wide ? " class=\"wide\"" : "") + ">" + escaped(value) + "</dd>\n";
}

std::string meterSheet(const Meter& m, const Closing& c, LocalTime now) {
    const auto& config = m.config;
    const Closing* previous = m.log.previous(c);
    const auto cycles = m.log.total(c.month).closings;
    std::string heading = monthTitle(c.month);
    if (cycles.size() > 1)
        heading += ", ciclo " + std::to_string(std::find(cycles.begin(), cycles.end(), &c) - cycles.begin() + 1) + " de " + std::to_string(cycles.size());
    std::string out = "<section class=\"sheet\">\n" + header(heading) + "<h1>" + escaped(config.name) + "</h1>\n";
    std::string place = config.campus;
    if (!config.location.empty()) place += (place.empty() ? "" : ", ") + config.location;
    if (!place.empty()) out += "<p class=\"muted\">" + escaped(place) + "</p>\n";

    out += "<div class=\"total\"><div><span>Consumo de " + monthTitle(c.month) + "</span><b>" + consumption(c, kActiveEnergy) + mark(usesEdited(m, c, {kActiveEnergy})) + "</b></div>";
    if (previous) {
        out += "<div><span>Período</span><b>" + formatDate(previous->at) + " a " + formatDate(c.at) + "</b></div>";
        out += "<div><span>Duração</span><b>" + formatNumber(c.days, 0) + (std::lround(c.days) == 1 ? " dia" : " dias") + "</b></div>";
        out += "<div><span>Média por dia</span><b>" + formatNumber(c.dailyAverage(), 2) + (std::isnan(c.dailyAverage()) ? "" : " kWh") + "</b></div>";
    }
    out += "</div>\n";
    const auto notice = [&](const std::string& text) { out += "<p class=\"notice\">" + text + "</p>\n"; };
    if (c.minimum) notice("O medidor foi zerado ou trocado sem a leitura final: o consumo mostrado é o mínimo, e o real pode ser maior.");
    if (c.months > 1) notice("Esta leitura acumula o consumo de " + std::to_string(c.months) + " meses.");
    if (c.factorChanged) notice("O fator mudou em relação à leitura anterior. O novo vale para todo o período.");
    if (const auto warning = m.suppliedWarning(c); !warning.empty()) notice(escaped(warning) + ".");

    const auto energies = shownEnergies(m);
    out += std::string("<h2>Leituras do medidor</h2>\n<table><thead><tr><th>Energia</th><th class=\"n\">") + (previous && previous->kind == ReadingKind::Opening ? "Abertura" : "Anterior") + std::string(mark(!editText(previous, energies).empty())) +
           (previous ? "<br>" + shortDateTime(previous->at) : std::string()) + "</th><th class=\"n\">Atual" + mark(!editText(&c, energies).empty()) + "<br>" + shortDateTime(c.at) +
           "</th><th class=\"n\">Fator</th><th class=\"n\">Consumo" + mark(usesEdited(m, c, energies)) + "</th></tr></thead><tbody>\n";
    for (const size_t k : energies) {
        if (std::isnan(c.raw[k])) continue;
        out += "<tr><td>" + std::string(kEnergies[k].name) + "</td><td class=\"n\">" + (previous ? reading(previous->raw[k]) : "--") +
               "</td><td class=\"n\">" + reading(c.raw[k]) + "</td><td class=\"n\">" + plainNumber(c.factor, 4) + "</td><td class=\"n\">" +
               consumption(c, k) + "</td></tr>\n";
    }
    out += "</tbody></table>\n";
    if (c.restarted) {
        const double last = c.lastOld[kActiveEnergy], first = c.firstNew[kActiveEnergy];
        out += "<p class=\"muted\">Medidor zerado ou trocado no período. Energia ativa consumida: leitura final antes, " +
               (std::isnan(last) ? "desconhecida" : reading(last)) + "; leitura inicial depois, " + reading(std::isnan(first) ? 0 : first) +
               (std::isnan(last) ? ". Consumo mínimo = (atual − inicial depois) × fator.</p>\n"
                                 : ". Consumo = (final antes − anterior + atual − inicial depois) × fator.</p>\n");
    } else if (previous) {
        out += "<p class=\"muted\">Consumo = (leitura atual − leitura anterior) × fator.</p>\n";
    }
    out += chart(m, c.month);

    std::string factor = plainNumber(c.factor, 9);
    switch (c.factorSource) {
        case FactorSource::Device: factor += " (RTC x RTP programadas no medidor)"; break;
        case FactorSource::Registry: factor += " (RTC x RTP do cadastro)"; break;
        case FactorSource::Typed: factor += " (digitado)"; break;
        case FactorSource::Included: factor += " (RTC e RTP já incluídas pelo medidor)"; break;
    }
    std::string model = config.model;
    if (m.map && model.find(m.map->brand) == std::string::npos) model = m.map->brand + " " + model;
    out += "<h2>Medidor e leitura</h2>\n<dl>\n" + row("Modelo", model) + row("Situação", c.status()) + row("Fator", factor, true) +
           row("Origem da leitura", std::string(originText(c.origin)) + (editText(&c, energies).empty() ? "" : ", editada depois do registro"), true) +
           row("Observação", c.note, true) +
           (previous && previous->origin == ReadingOrigin::Memory // calculada, e com as falhas do período na observação
                ? row(previous->kind == ReadingKind::Opening ? "Abertura" : "Anterior", "Da memória de massa do medidor" + (previous->note.empty() ? "" : ". " + previous->note), true)
                : "") + "</dl>\n";
    return out + footnotes(m, c) + footer(now) + "</section>\n";
}

} // namespace

std::string monthlyReport(const Meter& meter, const Closing& closing, LocalTime now) {
    const std::string title = "Consumo de " + monthTitle(closing.month) + ", " + meter.config.name;
    std::string out = "<!DOCTYPE html>\n<html lang=\"pt-BR\">\n<head>\n<meta charset=\"utf-8\">\n<title>" + escaped(title) + "</title>\n<style>" +
                      kStyle + "</style>\n</head>\n<body>\n<div class=\"bar\"><button onclick=\"print()\">Imprimir</button>"
                      "<span>Para salvar em PDF, escolha \"Salvar como PDF\" na impressora.</span></div>\n";
    out += meterSheet(meter, closing, now);
    return out + "</body>\n</html>\n";
}

} // namespace fasor
