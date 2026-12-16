#!/usr/bin/env python3
# Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
# SPDX-License-Identifier: GPL-3.0-only

"""Simula medidores Kron e Embrasul via Modbus TCP, com valores constantes.

Os endereços estão escritos aqui a partir dos manuais, sem ler mapas/*.yaml: assim um erro no mapa
aparece nos testes.

  python tools/simulador_outros.py --modelo konect --porta 5021
"""
import argparse
import struct
import time

from simulador_cck import Conexao, Servidor

# Valores no primário, comuns a todos: tensões, correntes, potências e fator de potência por fase.
V, VL, I = (219.1, 220.2, 221.3), (380.4, 381.5, 382.6), (101.5, 92.5, 113.5)
P, Q, S, FP = (20100.0, 19200.0, 22300.0), (8100.0, 8200.0, 8300.0), (21700.0, 20900.0, 23800.0), (0.921, 0.932, 0.943)
P3, Q3, S3, FP3, HZ = 61600.0, 24600.0, 66400.0, 0.934, 59.98
THD = (2.1, 2.2, 2.3, 8.1, 8.2, 8.3)
EA, ER, EA_NEG, ER_NEG = 12345.5, 2345.25, 12.5, 345.75  # kWh e kVArh


def float_kron(x):
    return struct.pack("<f", x)  # F2, F1, F0, EXP


def float_embrasul(x):
    a, b, c, d = struct.pack(">f", x)
    return bytes((c, d, a, b))  # manual: 38 88 43 16 é 43163888


def floats(codifica, pares):
    saida = {}
    for endereco, valores in pares:
        for k, valor in enumerate(valores):
            b = codifica(valor)
            saida[endereco + 2 * k], saida[endereco + 2 * k + 1] = b[:2], b[2:]
    return saida


def konect():
    r = {e: bytes(2) for e in (*range(0, 82), *range(200, 216))}
    r |= floats(float_kron, [
        (2, [381.5]), (4, VL), (10, V), (16, [102.5, 3.5]), (20, I), (26, [HZ, 50.1, 50.2, 50.3]),
        (34, [P3, *P]), (42, [Q3, *Q]), (50, [S3, *S]), (58, [FP3, *FP]),
        (200, [EA, ER, -EA_NEG, -ER_NEG, 70, 60, 80, 65])])
    return r | {3000 + k: struct.pack(">H", round(x * 100)) for k, x in enumerate(THD)}


def konect_rw():
    return {e: b for e, b in konect().items() if e < 3000 and not 28 <= e <= 33}


def mult_k():
    r = {e: bytes(2) for e in range(102)}
    r |= floats(float_kron, [
        (2, [381.5, 102.5, FP3, S3, Q3, P3, HZ]), (16, V), (22, I), (28, P), (34, Q), (40, S), (46, FP),
        (52, [EA, ER, EA_NEG, ER_NEG]), (84, VL)])
    return r | {200 + k: struct.pack(">H", round(x * 10)) for k, x in enumerate(THD)}


def embrasul():
    r = {e: bytes(2) for e in range(640)}
    def wh(total):
        return [total * 250, total * 350, total * 400, total * 1000]  # fases A, B e C e o total
    return r | floats(float_embrasul, [
        (62, [1, 40]), (66, [HZ]), (68, V), (74, I), (80, [*P, P3]), (88, [*Q, Q3]), (96, [*S, S3]), (104, [*FP, FP3]),
        (112, THD), (124, wh(EA_NEG)), (132, wh(EA)), (140, wh(ER)), (148, wh(ER_NEG))])


# registradores, unit, função, máximo por leitura, tempo em que descarta requisições após conectar
MODELOS = {
    "konect": (konect, 255, 4, 100, 0),
    "konect-rw": (konect_rw, 255, 4, 66, 0.05),
    "mult-k": (mult_k, 1, 4, 94, 0),
    "embrasul": (embrasul, 1, 3, 125, 0),
}


class Outro(Conexao):
    def setup(self):
        self.pronto = time.monotonic() + self.server.descarte

    def handle(self):
        try:
            while True:
                transacao, _, tamanho, unidade = struct.unpack(">HHHB", self.receber(7))
                pdu = self.receber(tamanho - 1)
                if time.monotonic() < self.pronto or unidade != self.server.unit:
                    continue
                resposta = self.responder(pdu)
                self.request.sendall(struct.pack(">HHHB", transacao, 0, len(resposta) + 1, unidade) + resposta)
        except OSError:
            pass

    def responder(self, pdu):
        funcao, inicio, quantidade = struct.unpack(">BHH", pdu)
        if funcao != self.server.funcao:
            return bytes((funcao | 0x80, 1))
        if not 1 <= quantidade <= self.server.maximo:
            return bytes((funcao | 0x80, 3))
        dados = [self.server.registradores.get(e) for e in range(inicio, inicio + quantidade)]
        if None in dados:
            return bytes((funcao | 0x80, 2))
        return bytes((funcao, 2 * quantidade)) + b"".join(dados)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--modelo", choices=MODELOS, required=True)
    a.add_argument("--host", default="127.0.0.1")
    a.add_argument("--porta", type=int, default=5021, help="0 = escolhe uma livre")
    args = a.parse_args()
    with Servidor((args.host, args.porta), Outro) as s:
        registradores, s.unit, s.funcao, s.maximo, s.descarte = MODELOS[args.modelo]
        s.registradores = registradores()
        print(f"Simulador {args.modelo} em {args.host}:{s.server_address[1]} (unit {s.unit})", flush=True)
        try:
            s.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
