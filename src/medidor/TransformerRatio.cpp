// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "medidor/TransformerRatio.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace fasor {

namespace {

constexpr double kLargestSide = 1e6; // acima disso, em volts ou ampères, é lixo

std::string shortNumber(double value) {
    char text[40];
    std::snprintf(text, sizeof(text), "%.7g", value);
    std::string result = text;
    std::replace(result.begin(), result.end(), '.', ',');
    return result;
}

} // namespace

TransformerRatio configuredRatio(double configured, TransformerRatio::Source source) {
    return {configured, shortNumber(configured), source};
}

TransformerRatio ratioFromDevice(double a, double b, double configured) {
    const auto valid = [](double x) { return std::isfinite(x) && x > 0 && x <= kLargestSide; };
    if (!valid(a) || !valid(b) || (a == 1 && b == 1)) // 1/1 é o valor de fábrica
        return configuredRatio(configured, TransformerRatio::Source::NotProgrammed);
    const double primary = std::max(a, b), secondary = std::min(a, b);
    return {primary / secondary, shortNumber(primary) + "/" + shortNumber(secondary), TransformerRatio::Source::Device};
}

std::string ratioWarning(const TransformerRatio& rtc, const TransformerRatio& rtp) {
    using Source = TransformerRatio::Source;
    if (rtc.source == Source::Unavailable)
        return "O medidor não informou a RTC e a RTP. Usando as do cadastro: RTC " + rtc.text + " e RTP " + rtp.text;
    std::string text;
    if (rtc.source == Source::NotProgrammed) text = "RTC não programada no medidor. Usando a do cadastro: " + rtc.text;
    // Sem TP é o normal em baixa tensão: só avisa se o cadastro diz outra coisa.
    if (rtp.source == Source::NotProgrammed && rtp.value != 1)
        text += (text.empty() ? "" : ". ") + std::string("RTP não programada no medidor. Usando a do cadastro: ") + rtp.text;
    return text;
}

} // namespace fasor
