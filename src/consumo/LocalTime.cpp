// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "consumo/LocalTime.h"

#include <cstdio>
#include <ctime>

namespace fasor {

using namespace std::chrono;

namespace {

LocalTime make(int y, int mo, int d, int h, int mi, int s) {
    return local_days{year{y} / month{static_cast<unsigned>(mo)} / day{static_cast<unsigned>(d)}} + hours{h} + minutes{mi} + seconds{s};
}

struct Parts {
    int year, month, day, hour, minute, second;
};

Parts split(LocalTime time) {
    const auto midnight = floor<days>(time);
    const year_month_day date{midnight};
    const hh_mm_ss clock{time - midnight};
    return {static_cast<int>(date.year()), static_cast<int>(static_cast<unsigned>(date.month())),
            static_cast<int>(static_cast<unsigned>(date.day())), static_cast<int>(clock.hours().count()),
            static_cast<int>(clock.minutes().count()), static_cast<int>(clock.seconds().count())};
}

} // namespace

LocalTime toLocal(system_clock::time_point time) {
    const std::time_t t = system_clock::to_time_t(time);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return make(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
}

Month monthOf(LocalTime time) {
    const auto p = split(time);
    return {p.year, p.month};
}

Month closingMonth(LocalTime time) {
    const auto p = split(time);
    return Month{p.year, p.month}.plus(p.day <= 15 ? -1 : 0);
}

Month openingMonth(LocalTime time) {
    const auto p = split(time);
    return Month{p.year, p.month}.plus(p.day > 25 ? 1 : 0);
}

std::string formatDateTime(LocalTime time) {
    const auto p = split(time);
    char text[80];
    std::snprintf(text, sizeof(text), "%02d/%02d/%04d %02d:%02d:%02d", p.day, p.month, p.year, p.hour, p.minute, p.second);
    return text;
}

std::string formatDate(LocalTime time) { return formatDateTime(time).substr(0, 10); }

std::string formatMonth(const Month& m) {
    char text[40];
    std::snprintf(text, sizeof(text), "%02d/%04d", m.month, m.year);
    return text;
}

const char* monthName(int month) {
    static constexpr const char* names[] = {"janeiro", "fevereiro", "março",    "abril",   "maio",     "junho",
                                            "julho",   "agosto",    "setembro", "outubro", "novembro", "dezembro"};
    return month >= 1 && month <= 12 ? names[month - 1] : "";
}

std::optional<LocalTime> parseDateTime(const std::string& text) {
    int d = 0, mo = 0, y = 0, h = 0, mi = 0, s = 0, used = 0;
    const int size = static_cast<int>(text.size());
    const bool ok =
        (std::sscanf(text.c_str(), "%2d/%2d/%4d %2d:%2d:%2d%n", &d, &mo, &y, &h, &mi, &s, &used) == 6 && used == size) ||
        (s = 0, std::sscanf(text.c_str(), "%2d/%2d/%4d %2d:%2d%n", &d, &mo, &y, &h, &mi, &used) == 5 && used == size) ||
        (h = mi = 0, std::sscanf(text.c_str(), "%2d/%2d/%4d%n", &d, &mo, &y, &used) == 3 && used == size);
    if (!ok || y < 2000 || y > 2100 || mo < 1 || d < 1 || h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 || s > 59) return std::nullopt;
    const year_month_day date{year{y}, month{static_cast<unsigned>(mo)}, day{static_cast<unsigned>(d)}};
    if (!date.ok()) return std::nullopt;
    return make(y, mo, d, h, mi, s);
}

} // namespace fasor
