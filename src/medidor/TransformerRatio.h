// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <string>

namespace fasor {

// Relação de um transformador (RTC ou RTP) e de onde ela veio. A programada no medidor tem
// preferência; a do cadastro é a reserva.
struct TransformerRatio {
    enum class Source {
        Device,        // programada no medidor
        NotProgrammed, // o medidor está em 1/1 ou 0: vale o cadastro
        Unavailable,   // o medidor não informou: vale o cadastro
        NotOffered,    // o mapa deste modelo não prevê a leitura: vale o cadastro
    };
    double value = 1.0;
    std::string text = "1"; // "400/5"
    Source source = Source::NotOffered;

    bool fromDevice() const { return source == Source::Device; }
};

TransformerRatio configuredRatio(double configured, TransformerRatio::Source source);

// a e b são o primário e o secundário programados, em qualquer ordem: o firmware 3.5 do CCK7550
// os traz na ordem inversa à do manual dele. Como o primário nunca é o menor, divide-se o maior pelo menor.
TransformerRatio ratioFromDevice(double a, double b, double configured);

// Aviso quando a reserva está em uso, ou vazio.
std::string ratioWarning(const TransformerRatio& rtc, const TransformerRatio& rtp);

} // namespace fasor
