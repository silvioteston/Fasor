// Tela "Datalog": as sessões gravadas e o gráfico de uma delas

#include "app/Format.h"
#include "app/Paths.h"
#include "ui/App.h"
#include "ui/Theme.h"

#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace fasor::ui {

namespace {

using std::chrono::seconds;

constexpr const char* kFormPopup = "##datalog";
constexpr int kSteps[] = {60, 300, 600, 900, 1800, 3600, 86400};
constexpr double kNone = std::numeric_limits<double>::quiet_NaN();

std::string spanText(int s) {
    if (s >= 86400 && s % 86400 == 0) return std::to_string(s / 86400) + (s == 86400 ? " dia" : " dias");
    if (s >= 3600 && s % 3600 == 0) return std::to_string(s / 3600) + " h";
    if (s >= 60 && s % 60 == 0) return std::to_string(s / 60) + " min";
    return std::to_string(s) + " s";
}
std::string spanText(seconds s) { return spanText(static_cast<int>(s.count())); }

// Duração aproximada: "2 dias e 3 h", "5 h 10 min", "12 min"
std::string longSpan(seconds s) {
    const auto minutes = s.count() / 60, hours = minutes / 60, days = hours / 24;
    if (days) return std::to_string(days) + (days == 1 ? " dia" : " dias") + (hours % 24 ? " e " + std::to_string(hours % 24) + " h" : "");
    if (hours) return std::to_string(hours) + " h" + (minutes % 60 ? " " + std::to_string(minutes % 60) + " min" : "");
    return std::to_string(minutes) + " min";
}

std::string minuteText(LocalTime at) { return formatDateTime(at).substr(0, 16); }

void colored(const ImVec4& ink, const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ink);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

// Grandezas que dividem um gráfico: as fases e o total, as tensões entre fases, ou uma sozinha
struct Quantity {
    std::string name;
    struct Item {
        const DatalogSeries* series;
        std::string label;
        ImVec4 ink;
    };
    std::vector<Item> items;
};

std::vector<Quantity> quantitiesOf(const DatalogMeter& meter) {
    constexpr std::pair<const char*, int> kSuffixes[] = {{"a", 0}, {"b", 1}, {"c", 2}, {"3f", 3}, {"ab", 4}, {"bc", 5}, {"ca", 6}};
    std::vector<Quantity> found;
    for (const auto& s : meter.series) {
        const auto cut = s.parameter.rfind('_');
        const auto suffix = cut == std::string::npos ? "" : s.parameter.substr(cut + 1);
        const auto it = std::find_if(std::begin(kSuffixes), std::end(kSuffixes), [&](const auto& k) { return suffix == k.first; });
        if (s.counter || it == std::end(kSuffixes)) {
            found.push_back({s.name, {{&s, s.name, color::series[0]}}});
            continue;
        }
        const int kind = it->second;
        const bool line = kind >= 4;
        const auto name = s.name.substr(0, s.name.rfind(' ')) + (line ? " entre fases" : ""); // "Tensão A" -> "Tensão"
        auto q = std::find_if(found.begin(), found.end(), [&](const Quantity& x) { return x.name == name; });
        if (q == found.end()) q = found.insert(found.end(), {name, {}});
        static constexpr const char* kLabels[] = {"Fase A", "Fase B", "Fase C", "Total", "AB", "BC", "CA"};
        q->items.push_back({&s, kLabels[kind], kind == 3 ? color::total : color::series[line ? kind - 4 : kind]});
    }
    return found;
}

// As opções que o resumo da sessão permite, com a menor que não passa de limit pontos
std::vector<int> stepsFor(const DatalogSession& session) {
    const int window = static_cast<int>(session.window.count());
    std::vector<int> steps;
    for (const int s : kSteps) if (s >= window && s % window == 0) steps.push_back(s);
    return steps;
}

LocalTime aligned(LocalTime at, seconds step) {
    const auto midnight = std::chrono::floor<std::chrono::days>(at);
    return midnight + (at - midnight) / step * step;
}

bool combo(const char* id, int& value, const std::vector<int>& options, const std::string& zero = {}) {
    bool changed = false;
    const auto label = [&](int v) { return v || zero.empty() ? spanText(v) : zero; };
    if (ImGui::BeginCombo(id, label(value).c_str(), ImGuiComboFlags_WidthFitPreview)) {
        for (const int v : options)
            if (ImGui::Selectable(label(v).c_str(), v == value)) {
                value = v;
                changed = true;
            }
        ImGui::EndCombo();
    }
    return changed;
}

} // namespace

void App::refreshDatalog() {
    auto* log = m_service->datalog();
    if (!log || log->revision() == m_datalog.revision) return;
    m_datalog.revision = log->revision();
    m_datalog.loaded = false;
    try {
        m_datalog.sessions = log->sessions();
    } catch (const std::exception& e) {
        m_datalog.error = e.what();
    }
}

void App::drawDatalog() {
    auto& v = m_datalog;
    const auto it = std::find_if(v.sessions.begin(), v.sessions.end(), [&](const DatalogSession& s) { return s.id == v.session; });
    if (it == v.sessions.end()) {
        v.session = 0;
        drawDatalogList();
    } else {
        drawDatalogSession(*it);
    }
}

void App::drawDatalogList() {
    auto& v = m_datalog;
    auto* log = m_service->datalog();
    const char* add = "Novo datalog";
    bool back = button("Voltar");
    ImGui::SameLine(ImGui::GetContentRegionMax().x - buttonWidth(add));
    ImGui::BeginDisabled(!log || m_service->meters().empty());
    if (button(add, ButtonKind::Primary)) {
        m_datalogForm = {};
        m_datalogForm.opening = true;
        m_datalogForm.name = "Datalog de " + formatDate(toLocal(std::chrono::system_clock::now()));
        if (m_service->meters().size() == 1) m_datalogForm.meters[m_service->meters()[0].id] = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsKeyPressed(ImGuiKey_Escape) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) back = true;
    ImGui::Spacing();
    title("Datalog");
    mutedText("Grava as grandezas de um ou mais medidores por algum tempo, para analisar uma instalação.");
    ImGui::Spacing();
    if (!log) colored(color::bad, m_service->datalogError() + ".");
    if (!v.error.empty()) colored(color::bad, v.error + ".");
    if (log) if (const auto error = log->error(); !error.empty()) colored(color::bad, "Não foi possível gravar: " + error + ". O Fasor continua tentando.");

    if (log && v.sessions.empty()) {
        ImGui::TextUnformatted("Nenhum datalog gravado.");
    } else if (log && ImGui::BeginTable("sessoes", 5, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY | ImGuiTableFlags_PadOuterX)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Nome", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("Medidores", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Resumo", ImGuiTableColumnFlags_WidthFixed, px(80));
        ImGui::TableSetupColumn("Início", ImGuiTableColumnFlags_WidthFixed, px(140));
        ImGui::TableSetupColumn("Situação", ImGuiTableColumnFlags_WidthFixed, px(230));
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
        for (int i = 0; i < 5; ++i) {
            ImGui::TableSetColumnIndex(i);
            mutedText(ImGui::TableGetColumnName(i));
        }
        const auto now = toLocal(std::chrono::system_clock::now());
        for (const auto& s : v.sessions) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::PushID(s.id);
            if (ImGui::Selectable("##abrir", false, ImGuiSelectableFlags_SpanAllColumns)) {
                v.session = s.id;
                v.meter = 0;
                v.phase = -1;
                v.step = seconds(0);
                v.loaded = false;
                v.fit = true;
            }
            ImGui::PopID();
            ImGui::SameLine(0, 0);
            ImGui::TextUnformatted(s.name.c_str());
            ImGui::TableNextColumn();
            std::string names;
            for (const auto& m : s.meters) names += (names.empty() ? "" : ", ") + m.name;
            mutedText(names.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(spanText(s.window).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(minuteText(s.start).c_str());
            ImGui::TableNextColumn();
            if (s.end) {
                mutedText(("Concluído, " + longSpan(*s.end - s.start)).c_str());
            } else {
                ImGui::PushStyleColor(ImGuiCol_Text, color::good);
                ImGui::TextUnformatted((s.plannedEnd ? "Gravando, faltam " + longSpan(std::max(seconds(0), *s.plannedEnd - now))
                                                     : "Gravando há " + longSpan(std::max(seconds(0), now - s.start))).c_str());
                ImGui::PopStyleColor();
            }
        }
        ImGui::EndTable();
    }
    if (back) v.visible = false;
}

// Prepara o gráfico da grandeza, do medidor e do detalhe escolhidos.
void App::loadDatalog(const DatalogSession& session) {
    auto& v = m_datalog;
    auto* log = m_service->datalog();
    v.loaded = true;
    v.plot = {};
    v.summary.clear();
    v.gaps.clear();
    v.error.clear();
    const auto& meter = session.meters[v.meter];
    const auto quantities = quantitiesOf(meter);
    if (quantities.empty()) return;
    auto quantity = std::find_if(quantities.begin(), quantities.end(), [&](const Quantity& q) { return q.name == v.quantity; });
    if (quantity == quantities.end()) quantity = quantities.begin();
    v.quantity = quantity->name;
    auto items = quantity->items;
    if (v.phase >= static_cast<int>(items.size())) v.phase = -1;
    if (v.phase >= 0) items = {items[static_cast<size_t>(v.phase)]};
    const auto& first = *items[0].series;

    const auto now = toLocal(std::chrono::system_clock::now());
    const auto end = session.end.value_or(now);
    v.shownStep = v.step;
    if (!v.step.count()) { // a melhor definição que ainda cabe na tela
        const auto limit = first.counter ? 200 : 1500;
        for (const int s : stepsFor(session)) {
            v.shownStep = seconds(s);
            if ((end - session.start).count() / s <= limit) break;
        }
    }
    const auto step = v.shownStep;
    auto& plot = v.plot;
    plot.unit = first.unit;
    plot.decimals = first.decimals;
    plot.step = step;
    plot.from = aligned(session.start, step);
    plot.to = std::max(aligned(end - seconds(1), step) + step, plot.from + 6 * step);

    const auto number = [&](double value) { return formatNumber(value, plot.decimals) + (plot.unit.empty() ? "" : " " + plot.unit); };
    const auto when = [](LocalTime at) { return formatDate(at).substr(0, 5) + " às " + formatDateTime(at).substr(11, 5); };
    try {
        size_t recorded = 0;
        if (first.counter) {
            const auto windows = log->windows(meter, first, session.window);
            recorded = windows.size();
            plot.barStep = step;
            plot.fromZero = true;
            plot.series = {{items[0].label, {}, items[0].ink, {}, {}, {}}};
            for (const auto& bar : consumptionBars(windows, session.window, step)) {
                plot.times.push_back(bar.start);
                plot.series[0].values.push_back(bar.energy);
                plot.details.push_back(bar.partial ? "Incompleto" : "");
            }
            if (!windows.empty()) v.summary = "Total no período: " + number(totalConsumption(windows)) + ".";
        } else {
            std::vector<std::vector<Window>> all;
            for (const auto& item : items) all.push_back(log->windows(meter, *item.series, step));
            double largest = 0;
            for (const auto& w : all) for (const auto& x : w) largest = std::max({largest, std::fabs(x.stats.minimum), std::fabs(x.stats.maximum)});
            const bool kilo = largest >= 10000 && (plot.unit == "W" || plot.unit == "VA" || plot.unit == "VAr");
            if (kilo) {
                plot.unit = "k" + plot.unit;
                plot.decimals = 2;
                for (auto& w : all) for (auto& x : w) x.stats.scale(0.001);
            }
            recorded = log->windows(meter, first, session.window).size();
            // Uma linha de tempo comum às séries, com um vazio onde faltam janelas.
            std::vector<LocalTime> times;
            for (const auto& w : all) for (const auto& x : w) times.push_back(x.start);
            std::sort(times.begin(), times.end());
            times.erase(std::unique(times.begin(), times.end()), times.end());
            for (const auto t : times) {
                if (!plot.times.empty() && t - plot.times.back() > step) plot.times.push_back(plot.times.back() + step);
                plot.times.push_back(t);
            }
            plot.fromZero = !(first.group == "Tensões" || first.group == "Frequência" || first.group == "Fator de potência");
            double highest = -std::numeric_limits<double>::infinity(), lowest = -highest;
            std::string high, low;
            WindowStats total;
            for (size_t i = 0; i < items.size(); ++i) {
                TimeSeries s{items[i].label, {}, items[i].ink, {}, {}, {}};
                const std::string phase = items.size() > 1 ? ", " + items[i].label : "";
                size_t k = 0;
                for (const auto t : plot.times) {
                    const bool has = k < all[i].size() && all[i][k].start == t;
                    const auto stats = has ? all[i][k++].stats : WindowStats{};
                    s.values.push_back(has ? stats.mean : kNone);
                    s.minimum.push_back(stats.minimum);
                    s.maximum.push_back(stats.maximum);
                    s.deviation.push_back(stats.deviation());
                    if (!has) continue;
                    total.merge(stats);
                    if (stats.minimum < 0) plot.fromZero = false;
                    if (stats.maximum > highest) highest = stats.maximum, high = number(highest) + phase + ", " + when(t);
                    if (stats.minimum < lowest) lowest = stats.minimum, low = number(lowest) + phase + ", " + when(t);
                }
                plot.series.push_back(std::move(s));
            }
            if (total.count) {
                v.summary = "Máxima: " + high + ".  Mínima: " + low + ".";
                if (items.size() == 1) v.summary += "  Média: " + number(total.mean) + ".  Desvio padrão: " + formatNumber(total.deviation(), plot.decimals + 1) + (plot.unit.empty() ? "" : " " + plot.unit) + ".";
            }
        }
        // A janela em curso e a do começo não contam como falta.
        const auto expected = (aligned(end, session.window) - aligned(session.start, session.window)) / session.window;
        if (const auto missing = static_cast<long long>(expected) - static_cast<long long>(recorded); missing > (session.end ? 0 : 1))
            v.gaps = longSpan(missing * session.window) + " sem leitura: medidor sem resposta, ou Fasor fechado.";
    } catch (const std::exception& e) {
        v.error = e.what();
    }
}

void App::drawDatalogSession(const DatalogSession& session) {
    auto& v = m_datalog;
    auto* log = m_service->datalog();
    const bool active = !session.end;
    const char* action = active ? "Parar" : "Excluir";
    bool back = button("Voltar");
    ImGui::SameLine(ImGui::GetContentRegionMax().x - buttonWidth(action));
    if (button(action)) ImGui::OpenPopup(active ? "Parar o datalog" : "Excluir o datalog");
    if (ImGui::IsKeyPressed(ImGuiKey_Escape) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) back = true;

    ImGui::Spacing();
    title(session.name.c_str());
    mutedText(("Resumo a cada " + spanText(session.window) + ", com leitura a cada " + spanText(session.reading) + "  |  " + minuteText(session.start) +
               (session.end ? " a " + minuteText(*session.end) : session.plannedEnd ? ", até " + minuteText(*session.plannedEnd) : "")).c_str());
    ImGui::Spacing();
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Text, color::good);
        ImGui::TextUnformatted("Gravando");
        ImGui::PopStyleColor();
        for (const auto& target : session.meters) {
            const Meter* m = m_service->find(target.meter);
            const auto state = m ? m->snapshot().state : MeterState::Offline;
            if (state == MeterState::Online) continue;
            ImGui::SameLine(0, px(16));
            ImGui::PushStyleColor(ImGuiCol_Text, color::warning);
            ImGui::TextUnformatted((target.name + ": " + (state == MeterState::Connecting ? "conectando" : "sem resposta")).c_str());
            ImGui::PopStyleColor();
        }
    } else {
        mutedText("Concluído");
    }
    if (const auto error = log->error(); !error.empty()) colored(color::bad, "Não foi possível gravar: " + error + ". O Fasor continua tentando.");
    ImGui::Spacing();

    if (v.meter >= session.meters.size()) v.meter = 0;
    if (!v.loaded) loadDatalog(session);

    const auto& meter = session.meters[v.meter];
    const auto quantities = quantitiesOf(meter);
    const auto choose = [&](const char* id, const std::string& shown, size_t count, const auto& name, const auto& select) {
        if (!ImGui::BeginCombo(id, shown.c_str(), ImGuiComboFlags_WidthFitPreview | ImGuiComboFlags_HeightLarge)) return;
        for (size_t i = 0; i < count; ++i)
            if (ImGui::Selectable(name(i).c_str(), name(i) == shown)) {
                select(i);
                v.loaded = false;
            }
        ImGui::EndCombo();
    };
    if (session.meters.size() > 1) {
        choose("##medidor", meter.name, session.meters.size(), [&](size_t i) { return session.meters[i].name; }, [&](size_t i) { v.meter = i; });
        ImGui::SameLine();
    }
    choose("##grandeza", v.quantity, quantities.size(), [&](size_t i) { return quantities[i].name; }, [&](size_t i) {
        v.quantity = quantities[i].name;
        v.phase = -1;
    });
    const auto quantity = std::find_if(quantities.begin(), quantities.end(), [&](const Quantity& q) { return q.name == v.quantity; });
    if (quantity != quantities.end() && quantity->items.size() > 1) {
        ImGui::SameLine();
        const auto phase = [&](size_t i) { return i ? quantity->items[i - 1].label : std::string("Todas as fases"); };
        choose("##fase", phase(static_cast<size_t>(v.phase + 1)), quantity->items.size() + 1, phase, [&](size_t i) { v.phase = static_cast<int>(i) - 1; });
    }
    ImGui::SameLine(0, px(20));
    ImGui::AlignTextToFramePadding();
    mutedText("Detalhe");
    ImGui::SameLine();
    auto steps = stepsFor(session);
    steps.insert(steps.begin(), 0);
    int step = static_cast<int>(v.step.count());
    if (combo("##detalhe", step, steps, "Automático (" + spanText(v.shownStep) + ")")) {
        v.step = seconds(step);
        v.loaded = false;
    }
    const char* exportLabel = "Exportar CSV";
    ImGui::SameLine(ImGui::GetContentRegionMax().x - buttonWidth(exportLabel));
    if (button(exportLabel)) {
        std::filesystem::path file;
        v.error = m_service->exportDatalog(session, meter, v.shownStep, file);
        if (v.error.empty()) openFolder(file.parent_path());
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Todas as grandezas de %s, a cada %s", meter.name.c_str(), spanText(v.shownStep).c_str());
    if (!v.error.empty()) colored(color::bad, v.error + ".");

    if (v.plot.times.empty()) {
        ImGui::Spacing();
        mutedText(active ? ("O primeiro resumo aparece em até " + spanText(session.window) + ".").c_str() : "Nada foi gravado desta grandeza.");
    } else {
        ImGui::TextUnformatted(v.summary.c_str());
        if (!v.gaps.empty()) colored(color::warning, v.gaps);
        const bool bands = !v.plot.barStep.count() && v.plot.series.size() == 1;
        const float hint = ImGui::GetTextLineHeightWithSpacing() + px(4);
        if (v.plot.barStep.count()) mutedText((v.plot.unit + " a cada " + spanText(v.shownStep)).c_str());
        else if (!v.plot.unit.empty()) mutedText(v.plot.unit.c_str());
        drawTimePlot("##datalog", v.plot, std::max(px(200), ImGui::GetContentRegionAvail().y - hint), std::exchange(v.fit, false));
        mutedText(bands ? "Linha: média. Faixa escura: média mais ou menos um desvio padrão. Faixa clara: da mínima à máxima."
                        : "Role para aproximar, arraste para mover e clique duas vezes para ver tudo.");
    }

    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({px(440), 0});
    const auto flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
    const bool stopping = ImGui::BeginPopupModal("Parar o datalog", nullptr, flags);
    if (!stopping) ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f}), ImGui::SetNextWindowSize({px(440), 0});
    if (stopping || ImGui::BeginPopupModal("Excluir o datalog", nullptr, flags)) {
        ImGui::TextWrapped(stopping ? "Parar a gravação de \"%s\"? O que já foi gravado fica guardado, mas ela não pode ser retomada."
                                    : "Excluir \"%s\" e tudo o que ele gravou? Não dá para desfazer.", session.name.c_str());
        ImGui::Spacing();
        if (button(stopping ? "Parar" : "Excluir", ButtonKind::Danger)) {
            try {
                if (stopping) log->stop(session.id);
                else log->erase(session.id);
            } catch (const std::exception& e) {
                v.error = e.what();
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (button("Cancelar") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (back) v.session = 0;
}

void App::drawDatalogForm() {
    auto& f = m_datalogForm;
    if (f.opening) ImGui::OpenPopup(kFormPopup);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({px(600), 0});
    if (!ImGui::BeginPopupModal(kFormPopup, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) return;
    title("Novo datalog");
    ImGui::Spacing();
    const auto label = [](const char* text) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(text);
        ImGui::TableNextColumn();
    };
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {px(4), px(4)});
    if (ImGui::BeginTable("campos", 2)) {
        ImGui::TableSetupColumn("rotulo", ImGuiTableColumnFlags_WidthFixed, px(130));
        ImGui::TableSetupColumn("campo", ImGuiTableColumnFlags_WidthStretch);
        label("Nome");
        if (std::exchange(f.opening, false)) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputText("##nome", &f.name);

        label("Medidores");
        const auto& meters = m_service->meters();
        const float line = ImGui::GetFrameHeightWithSpacing();
        ImGui::PushStyleColor(ImGuiCol_ChildBg, {0, 0, 0, 0});
        ImGui::BeginChild("medidores", {0, line * static_cast<float>(std::min<size_t>(meters.size(), 6))});
        ImGui::PopStyleColor();
        for (const auto& m : meters) {
            ImGui::PushID(m.id);
            ImGui::BeginDisabled(!m.map);
            ImGui::Checkbox(m.config.name.c_str(), &f.meters[m.id]);
            ImGui::EndDisabled();
            if (!m.config.campus.empty()) {
                ImGui::SameLine();
                mutedText(m.config.campus.c_str());
            }
            ImGui::PopID();
        }
        ImGui::EndChild();

        label("Resumo a cada");
        if (combo("##resumo", f.window, {60, 300, 600, 900, 1800, 3600})) f.reading = f.window <= 60 ? 1 : f.window <= 300 ? 5 : 10;
        label("Leitura a cada");
        std::vector<int> readings;
        for (const int r : {1, 2, 5, 10, 30, 60, 300, 600, 900, 1800, 3600}) if (r <= f.window) readings.push_back(r);
        combo("##leitura", f.reading, readings);
        const int samples = f.window / f.reading;
        mutedText(samples == 1 ? "Um valor por resumo, sem mínima nem máxima" : (std::to_string(samples) + " leituras por resumo: média, mínima, máxima e desvio padrão").c_str());
        label("Duração");
        combo("##duracao", f.duration, {0, 3600, 8 * 3600, 86400, 7 * 86400, 30 * 86400}, "Até eu parar");
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
    ImGui::TextWrapped("O Fasor precisa ficar aberto, e pode ficar minimizado. Enquanto grava, o computador não suspende sozinho.");
    ImGui::PopStyleColor();
    if (!f.error.empty()) colored(color::bad, f.error + ".");
    ImGui::Spacing();
    if (button("Começar", ButtonKind::Primary)) {
        std::vector<int> chosen;
        for (const auto& [id, on] : f.meters) if (on) chosen.push_back(id);
        int session = 0;
        f.error = m_service->startDatalog(f.name, chosen, seconds(f.window), seconds(f.reading), seconds(f.duration), session);
        if (f.error.empty()) {
            auto& v = m_datalog;
            v.session = session;
            v.meter = 0;
            v.phase = -1;
            v.step = seconds(0);
            v.loaded = false;
            v.fit = true;
            refreshDatalog();
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::SameLine();
    if (button("Cancelar") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

} // namespace fasor::ui
