#include "ui/TimePlot.h"

#include "app/Format.h"
#include "ui/Theme.h"

#include <implot.h>

#include <algorithm>
#include <cmath>
#include <map>

namespace fasor::ui {

namespace {

constexpr ImVec4 kPartial{0.200f, 0.549f, 0.929f, 0.45f};

// O que fica de um quadro para o outro, por gráfico
struct View {
    double left = 0, right = 1; // trecho visível, em fração do período
    bool restore = false;
};
std::map<ImGuiID, View> g_views;

double seconds(LocalTime at) { return static_cast<double>(at.time_since_epoch().count()); }
LocalTime instant(double x) { return LocalTime(std::chrono::seconds(std::llround(x))); }
std::string clock(LocalTime at) { return formatDateTime(at).substr(11, 5); }
std::string dayMonth(LocalTime at) { return formatDate(at).substr(0, 5); }

// Marcas em horários redondos, com o espaçamento que couber. À meia-noite, a data.
void timeTicks(double from, double to, float width, std::vector<double>& at, std::vector<std::string>& labels) {
    using namespace std::chrono_literals;
    constexpr std::chrono::seconds kSteps[]{5min, 10min, 15min, 30min, 1h, 2h, 3h, 6h, 12h, 24h, 48h, 120h, 240h};
    const double slots = std::max(2.0f, width / px(70));
    double step = static_cast<double>(std::chrono::seconds(kSteps[std::size(kSteps) - 1]).count());
    for (const auto s : kSteps)
        if ((to - from) / static_cast<double>(s.count()) <= slots) {
            step = static_cast<double>(s.count());
            break;
        }
    // Passos de vários dias contam do começo do período, para a primeira data aparecer.
    const double origin = step > 86400 ? std::floor(from / 86400) * 86400 : 0;
    for (double x = origin + std::ceil((from - origin) / step) * step; x <= to; x += step) {
        at.push_back(x);
        const auto t = instant(x);
        labels.push_back(std::fmod(x, 86400) == 0 ? dayMonth(t) : clock(t));
    }
}

int formatTick(double value, char* buffer, int size, void* decimals) {
    return std::snprintf(buffer, static_cast<size_t>(size), "%s", formatNumber(value, *static_cast<const int*>(decimals)).c_str());
}

void tooltip(const TimePlotData& data, size_t i) {
    const auto start = data.times[i];
    const bool bars = data.barStep.count() > 0;
    ImGui::BeginTooltip();
    mutedText((bars && data.barStep >= std::chrono::hours(24) ? formatDate(start)
                                                              : formatDate(start) + ", " + clock(start) + " às " +
                                                                    clock(start + (bars ? data.barStep : std::chrono::seconds(300)))).c_str());
    for (const auto& s : data.series) {
        if (data.series.size() > 1) {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float size = px(11), line = ImGui::GetTextLineHeight();
            ImGui::GetWindowDrawList()->AddRectFilled({at.x, at.y + (line - size) / 2}, {at.x + size, at.y + (line + size) / 2}, ImGui::GetColorU32(s.ink), px(2));
            ImGui::Dummy({size, line});
            ImGui::SameLine(0, px(6));
            mutedText(s.name.c_str());
            ImGui::SameLine(0, px(12));
        }
        ImGui::TextUnformatted(std::isnan(s.values[i]) ? "sem registro" : (formatNumber(s.values[i], data.decimals) + " " + data.unit).c_str());
    }
    if (i < data.details.size() && !data.details[i].empty()) mutedText(data.details[i].c_str());
    ImGui::EndTooltip();
}

} // namespace

void drawTimePlot(const char* id, const TimePlotData& data, float height, bool reset) {
    const bool bars = data.barStep.count() > 0;
    const double from = seconds(data.from), to = seconds(data.to);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImPlot::PushStyleColor(ImPlotCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImPlot::PushStyleColor(ImPlotCol_PlotBg, ImVec4(0, 0, 0, 0));
    ImPlot::PushStyleColor(ImPlotCol_PlotBorder, ImVec4(0, 0, 0, 0));
    ImPlot::PushStyleColor(ImPlotCol_LegendBg, ImVec4(0, 0, 0, 0));
    ImPlot::PushStyleColor(ImPlotCol_LegendBorder, ImVec4(0, 0, 0, 0));
    ImPlot::PushStyleColor(ImPlotCol_AxisGrid, ImGui::GetStyleColorVec4(ImGuiCol_Border));
    ImPlot::PushStyleColor(ImPlotCol_AxisText, color::muted);
    ImPlot::PushStyleVar(ImPlotStyleVar_PlotPadding, ImVec2(px(20), px(8)));

    const auto flags = ImPlotFlags_NoMenus | ImPlotFlags_NoBoxSelect | ImPlotFlags_NoMouseText | (data.series.size() > 1 ? 0 : ImPlotFlags_NoLegend);
    if (ImPlot::BeginPlot(id, {-1, height}, flags)) {
        auto& view = g_views[ImGui::GetID("trecho")];
        reset = reset || view.restore;
        if (reset) view = {};
        ImPlot::SetupAxes(nullptr, nullptr, ImPlotAxisFlags_NoHighlight, ImPlotAxisFlags_NoHighlight | ImPlotAxisFlags_Lock);
        ImPlot::SetupAxisLimits(ImAxis_X1, from, to, reset ? ImPlotCond_Always : ImPlotCond_Once);
        ImPlot::SetupAxisLimitsConstraints(ImAxis_X1, from, to);
        ImPlot::SetupAxisZoomConstraints(ImAxis_X1, std::min(to - from, 1800.0 + 6 * static_cast<double>(data.barStep.count())), to - from);
        ImPlot::SetupLegend(ImPlotLocation_NorthEast, ImPlotLegendFlags_NoButtons | ImPlotLegendFlags_Horizontal | ImPlotLegendFlags_Outside);

        // A escala vertical acompanha o trecho visível.
        const double shownFrom = from + (to - from) * view.left, shownTo = from + (to - from) * view.right;
        double low = std::numeric_limits<double>::infinity(), high = -low;
        for (size_t i = 0; i < data.times.size(); ++i) {
            const double x = seconds(data.times[i]);
            if (x + static_cast<double>(data.barStep.count()) < shownFrom || x > shownTo) continue;
            for (const auto& s : data.series)
                if (!std::isnan(s.values[i])) low = std::min(low, s.values[i]), high = std::max(high, s.values[i]);
        }
        if (low > high) low = 0, high = 1;
        if (data.fromZero) low = 0;
        const double margin = std::max((high - low) * 0.08, high > 0 ? high * 0.002 : 0.01);
        ImPlot::SetupAxisLimits(ImAxis_Y1, data.fromZero ? 0 : low - margin, high + margin, ImPlotCond_Always);

        const double span = high + margin - (data.fromZero ? 0 : low - margin);
        int decimals = span >= 8 ? 0 : span >= 0.8 ? 1 : 2; // as mesmas em todas as marcas
        ImPlot::SetupAxisFormat(ImAxis_Y1, formatTick, &decimals);

        std::vector<double> ticks;
        std::vector<std::string> labels;
        timeTicks(shownFrom, shownTo, ImGui::GetContentRegionAvail().x, ticks, labels);
        std::vector<const char*> names;
        for (const auto& label : labels) names.push_back(label.c_str());
        if (!ticks.empty()) ImPlot::SetupAxisTicks(ImAxis_X1, ticks.data(), static_cast<int>(ticks.size()), names.data());
        ImPlot::SetupFinish();

        // O duplo clique do ImPlot ajusta aos dados. Aqui volta ao período inteiro, no quadro seguinte.
        view.restore = ImPlot::IsPlotHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        const auto limits = ImPlot::GetPlotLimits();
        view.left = (limits.X.Min - from) / (to - from);
        view.right = (limits.X.Max - from) / (to - from);

        auto* draw = ImPlot::GetPlotDrawList();
        int hovered = -1;
        if (ImPlot::IsPlotHovered() && !data.times.empty()) {
            const double x = ImPlot::GetPlotMousePos().x;
            const auto after = std::upper_bound(data.times.begin(), data.times.end(), instant(std::floor(x)));
            if (after != data.times.begin()) {
                const auto i = static_cast<size_t>(after - data.times.begin()) - 1;
                if (x < seconds(data.times[i]) + std::max(300.0, static_cast<double>(data.barStep.count()))) hovered = static_cast<int>(i);
            }
        }
        std::vector<double> x;
        x.reserve(data.times.size());
        for (const auto at : data.times) x.push_back(seconds(at));
        if (bars) {
            ImPlot::PushPlotClipRect();
            for (const auto& s : data.series)
                for (size_t i = 0; i < x.size(); ++i) {
                    if (!(s.values[i] > 0)) continue;
                    const ImVec2 a = ImPlot::PlotToPixels(x[i], s.values[i]);
                    const ImVec2 b = ImPlot::PlotToPixels(x[i] + static_cast<double>(data.barStep.count()), 0);
                    const float width = std::min(b.x - a.x - px(2), px(36)), center = (a.x + b.x) / 2;
                    const bool partial = i < data.details.size() && !data.details[i].empty();
                    ImVec4 ink = partial ? kPartial : s.ink;
                    if (static_cast<int>(i) == hovered) ink.x += 0.1f, ink.y += 0.1f, ink.z += 0.07f;
                    draw->AddRectFilled({center - width / 2, std::min(a.y, b.y - 1)}, {center + width / 2, b.y}, ImGui::GetColorU32(ink),
                                        std::min(px(4), b.y - a.y), ImDrawFlags_RoundCornersTop);
                }
            ImPlot::PopPlotClipRect();
        } else {
            for (const auto& s : data.series) {
                ImPlotSpec line;
                line.LineColor = s.ink;
                line.LineWeight = px(2);
                ImPlot::PlotLine(s.name.c_str(), x.data(), s.values.data(), static_cast<int>(x.size()), line);
            }
            if (hovered >= 0) {
                const auto i = static_cast<size_t>(hovered);
                ImPlot::PushPlotClipRect();
                const ImVec2 top = ImPlot::PlotToPixels(x[i], limits.Y.Max), bottom = ImPlot::PlotToPixels(x[i], limits.Y.Min);
                draw->AddLine(top, bottom, ImGui::GetColorU32(color::muted), 1.0f);
                for (const auto& s : data.series)
                    if (!std::isnan(s.values[i])) draw->AddCircleFilled(ImPlot::PlotToPixels(x[i], s.values[i]), px(4), ImGui::GetColorU32(s.ink));
                ImPlot::PopPlotClipRect();
            }
        }
        if (hovered >= 0) tooltip(data, static_cast<size_t>(hovered));
        ImPlot::EndPlot();
    }
    ImPlot::PopStyleVar();
    ImGui::PopStyleVar();
    ImPlot::PopStyleColor(7);
}

} // namespace fasor::ui
