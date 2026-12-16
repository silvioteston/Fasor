#!/usr/bin/env python3
# Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
# SPDX-License-Identifier: GPL-3.0-only

"""Gera recursos/fasor.ico, fasor.png e icone64.rgba. Requer Pillow. Só é preciso rodar para mudar o desenho.

O desenho é um diagrama fasorial: três fases a 120 graus."""
import math
from pathlib import Path

from PIL import Image, ImageDraw

SAIDA = Path(__file__).resolve().parent.parent / "recursos"
FUNDO, BORDA = (24, 29, 36, 255), (62, 72, 86, 255)
FASES = ((90, (74, 151, 240, 255)), (210, (245, 183, 78, 255)), (330, (84, 201, 139, 255)))


def desenhar(lado):
    n = lado * 8  # desenha grande e reduz, para suavizar
    im = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    pequeno = lado <= 24
    d.rounded_rectangle((0, 0, n - 1, n - 1), radius=n * 0.2, fill=FUNDO)
    cx, cy = n / 2, n * 0.56
    raio = n * 0.42
    if not pequeno:  # nos tamanhos pequenos o círculo vira borrão
        r = n * 0.36
        d.ellipse((cx - r, n / 2 - r + n * 0.06, cx + r, n / 2 + r + n * 0.06), outline=BORDA, width=max(1, int(n * 0.018)))
    largura = n * (0.13 if pequeno else 0.085)
    ponta = n * (0.17 if pequeno else 0.13)
    for angulo, cor in FASES:
        a = math.radians(angulo)
        ux, uy = math.cos(a), -math.sin(a)
        px, py = -uy, ux
        fim = raio - ponta * 1.3
        d.polygon([(cx + px * largura / 2, cy + py * largura / 2), (cx - px * largura / 2, cy - py * largura / 2),
                   (cx + ux * fim - px * largura / 2, cy + uy * fim - py * largura / 2),
                   (cx + ux * fim + px * largura / 2, cy + uy * fim + py * largura / 2)], fill=cor)
        bx, by = cx + ux * (fim - 1), cy + uy * (fim - 1)
        d.polygon([(cx + ux * raio, cy + uy * raio), (bx + px * ponta, by + py * ponta), (bx - px * ponta, by - py * ponta)], fill=cor)
    r = largura * 0.72
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(235, 238, 242, 255))
    return im.resize((lado, lado), Image.LANCZOS)


if __name__ == "__main__":
    lados = (16, 20, 24, 32, 40, 48, 64, 128, 256)
    imagens = [desenhar(l) for l in lados]
    imagens[-1].save(SAIDA / "fasor.ico", sizes=[(l, l) for l in lados], append_images=imagens[:-1])
    imagens[-1].save(SAIDA / "fasor.png")
    (SAIDA / "icone64.rgba").write_bytes(desenhar(64).tobytes())
