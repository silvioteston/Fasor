#!/usr/bin/env python3
# Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
# SPDX-License-Identifier: GPL-3.0-only

"""Simula um multimedidor CCK via Modbus TCP, para usar o Fasor sem equipamento.

Só usa a biblioteca padrão. O layout dos registradores está escrito aqui de
propósito, sem ler mapas/cck.yaml: assim um erro no mapa aparece nos testes.

  python tools/simulador_cck.py --porta 5020
  python tools/simulador_cck.py --tensao 235        tensão crítica em 380/220
  python tools/simulador_cck.py --modo mudo         aceita a conexão e não responde
  python tools/simulador_cck.py --curva --rtc 20 --porta-memoria 5003   carga que varia com a hora, para ver os gráficos
  python tools/simulador_cck.py --porta-memoria 5003   responde também à memória de massa, com carga constante.
                                                       Use também --rtc: sem ela, a energia não cabe no protocolo
"""
import argparse
import datetime
import math
import random
import socketserver
import struct
import threading
import time

INICIO = 1024
FLOATS = 64  # 128 registradores; o firmware antigo só tem os 61 primeiros


class Medidor:
    def __init__(self, tensao, corrente, rtc, rtp, fixo, programado, invertido, kwh=12345.678901, relogio=0, falha=None, curva=False):
        self.programado = programado
        self.tensao, self.corrente = tensao, corrente
        self.rtc, self.rtp, self.fixo = rtc, rtp, fixo
        self.kwh = kwh
        self.relogio = datetime.timedelta(minutes=relogio)
        self.falha = falha  # (início, fim) do trecho sem registro
        self.curva = curva  # a memória de massa segue um dia de trabalho, em vez de carga constante
        self.invertido = invertido
        self.fornecida = 54321.0 if self.invertido else 0.0
        self.kvarh = 2345.678901
        self.ultimo = time.monotonic()
        self.trava = threading.Lock()

    def floats(self):
        """Valores na posição em que o CCK os publica, no lado secundário (sem RTC/RTP)."""
        with self.trava:
            agora = time.monotonic()
            horas, self.ultimo = (agora - self.ultimo) / 3600, agora

            def ruido(x):
                return 0.0 if self.fixo else random.gauss(0, x)

            onda = 1.0 if self.fixo else 1 + 0.3 * math.sin(agora / 20)
            v = [self.tensao * k * (1 + ruido(0.002)) / self.rtp for k in (1.0, 0.99, 1.01)]
            i = [self.corrente * k * onda * (1 + ruido(0.01)) / self.rtc for k in (1.0, 0.9, 1.1)]
            fp = [0.92, 0.95, 0.90]
            s = [a * b for a, b in zip(v, i)]
            p = [a * b for a, b in zip(s, fp)]
            q = [math.sqrt(a * a - b * b) for a, b in zip(s, p)]
            if self.invertido:  # TC das fases B e C ao contrário
                p = [p[0], -p[1], -p[2]]

            f = [0.0] * FLOATS
            f[0] = 4.5
            f[1:4] = v
            f[9:12] = i
            f[13:17] = p + [sum(p)]
            f[17:21] = q + [sum(q)]
            f[21:25] = s + [sum(s)]
            f[25:29] = fp + [sum(p) / sum(s) if sum(s) else 1.0]
            f[29] = 60.0 + ruido(0.01)
            if not self.fixo:
                if sum(p) >= 0:
                    self.kwh += sum(p) * horas / 1000
                else:
                    self.fornecida -= sum(p) * horas / 1000
                self.kvarh += sum(q) * horas / 1000
            for posicao, energia in ((36, self.kwh), (38, self.fornecida), (40, self.kvarh), (42, 0.0)):
                energia /= self.rtc * self.rtp
                inteiro = math.floor(energia)
                f[posicao] = inteiro
                f[posicao + 1] = (energia - inteiro) * 1e6
            f[54:57] = [2.1, 2.2, 2.3]
            f[57:60] = [8.1, 8.2, 8.3]
            # Como no firmware 3.5 real: no TC, o secundário vem antes do primário.
            f[60:64] = [380 * self.rtp, 380, 5, 5 * self.rtc] if self.programado else [1, 1, 1, 1]
            return f

    def agora(self):
        return datetime.datetime.now() + self.relogio

    def consumo(self, segundos):
        """Consumo médio no secundário, em 0,1 Wh, que é a unidade da memória de massa."""
        w = self.tensao * self.corrente * (0.92 + 0.99 * 0.9 * 0.95 + 1.01 * 1.1 * 0.90) / (self.rtc * self.rtp)
        return round(w * segundos / 360)

    def carga(self, instante):
        """Fração da corrente nominal no instante, sempre a mesma para o mesmo instante."""
        if not self.curva:
            return 1.0
        hora = instante.hour + instante.minute / 60
        util = instante.weekday() < 5
        dia = math.exp(-((hora - 10.5) / 2.2) ** 2) + 0.9 * math.exp(-((hora - 15.5) / 2.6) ** 2)
        return (0.15 + (0.8 if util else 0.15) * dia) * random.Random(instante.isoformat()).uniform(0.9, 1.1)

    def intervalo(self, grandeza, instante):
        """Valor bruto de uma grandeza da memória de massa no intervalo de 5 minutos."""
        carga = self.carga(instante)
        sorte = random.Random(f"{grandeza} {instante.isoformat()}").uniform(-1, 1) if self.curva else 0
        if grandeza == 0x06:
            return round(self.consumo(300) * carga)
        if grandeza in (0x07, 0x08):
            return round(self.consumo(300) * carga * 0.4) if grandeza == 0x08 else 0
        if grandeza <= 0x02:
            queda = 5 * carga if self.curva else 0
            return round((self.tensao * (1.0, 0.99, 1.01)[grandeza] - queda + sorte) * 100 / self.rtp)
        if grandeza <= 0x05:
            return round(self.corrente * (1.0, 0.9, 1.1)[grandeza - 3] * carga * (1 + 0.03 * sorte) * 100 / self.rtc)
        if grandeza <= 0x0E:
            return round((2.1 + 0.1 * (grandeza - 0x0C) + 0.2 * sorte) * 100)
        return round((8.1 + 0.1 * (grandeza - 0x0F) + 0.8 * sorte) * 100)

    def bytes(self):
        saida = bytearray()
        for valor in self.floats():
            a, b, c, d = struct.pack(">f", valor)
            saida += bytes((c, d, a, b))  # CDAB, como no medidor real
        return bytes(saida)


class Conexao(socketserver.BaseRequestHandler):
    def receber(self, n):
        dados = b""
        while len(dados) < n:
            parte = self.request.recv(n - len(dados))
            if not parte:
                raise ConnectionError
            dados += parte
        return dados

    def handle(self):
        servidor = self.server
        try:
            while True:
                transacao, _, tamanho, unidade = struct.unpack(">HHHB", self.receber(7))
                pdu = self.receber(tamanho - 1)
                if servidor.modo == "mudo":
                    continue
                resposta = self.responder(pdu)
                if resposta is None:
                    continue
                quadro = struct.pack(">HHHB", transacao, 0, len(resposta) + 1, unidade) + resposta
                if servidor.modo == "picado":  # resposta fragmentada em vários pacotes
                    for k in range(0, len(quadro), 50):
                        self.request.sendall(quadro[k:k + 50])
                        time.sleep(0.01)
                else:
                    self.request.sendall(quadro)
                if servidor.modo == "cai":  # encerra a conexão depois de cada resposta
                    return
        except OSError:
            pass

    def responder(self, pdu):
        funcao = pdu[0]
        if self.server.modo == "excecao":
            return bytes((funcao | 0x80, 6))
        if funcao != 3 or len(pdu) != 5:
            return bytes((funcao | 0x80, 1))
        inicio, quantidade = struct.unpack(">HH", pdu[1:])
        if not 1 <= quantidade <= 125:
            return bytes((funcao | 0x80, 3))
        if inicio >= INICIO + 120 and self.server.modo == "mudo-tc":
            return None
        if inicio >= INICIO + 120 and self.server.ocupado > 0:
            self.server.ocupado -= 1
            return bytes((funcao | 0x80, 4))
        fim = INICIO + (122 if self.server.modo == "antigo" else FLOATS * 2)
        if inicio < INICIO or inicio + quantidade > fim:
            return bytes((funcao | 0x80, 2))
        desloc = (inicio - INICIO) * 2
        dados = self.server.medidor.bytes()[desloc:desloc + quantidade * 2]
        return bytes((funcao, len(dados))) + dados


class ConexaoMemoria(Conexao):
    """Protocolo próprio da CCK. Escrito aqui de propósito, sem usar tools/cck_protocolo.py nem o código do app."""

    def handle(self):
        medidor = self.server.medidor
        try:
            while True:
                tamanho = struct.unpack(">H", self.receber(12)[10:])[0]
                corpo = self.receber(tamanho)[3:-4].replace(b"\x10\x10", b"\x10")
                if self.server.quedas > 0:
                    self.server.quedas -= 1
                    return
                agora = medidor.agora()
                eco, dados = corpo[:3], corpo[3:]
                if corpo[1:3] == b"\x4d\x01":
                    resposta = bytearray(220)
                    resposta[:6] = agora.day, agora.month, agora.year % 100, agora.hour, agora.minute, agora.second
                    segundos = agora.minute % 15 * 60 + agora.second
                    struct.pack_into("<H", resposta, 108, medidor.consumo(segundos))
                elif corpo[1:3] == b"\x4d\x04":
                    inicio = agora - datetime.timedelta(days=34)
                    resposta = bytes((inicio.day, inicio.month, inicio.year % 100, agora.day, agora.month, agora.year % 100, 35))
                elif corpo[1:3] == b"\x4d\x05":
                    dia = datetime.datetime(2000 + dados[2], dados[1], dados[0])
                    quantidade = min(288, max(0, int((agora - dia).total_seconds() // 300)))
                    valores = []
                    for i in range(quantidade):
                        inicio = dia + datetime.timedelta(minutes=5 * i)
                        falhou = medidor.falha and medidor.falha[0] <= inicio < medidor.falha[1]
                        valores.append(0 if falhou else medidor.intervalo(dados[7], inicio))
                    resposta = dados[:5] + struct.pack("<H", quantidade) + dados[7:8] + struct.pack(f"<{quantidade}H", *valores)
                else:
                    return
                self.request.sendall(struct.pack(">I", len(eco) + len(resposta)) + eco + resposta)
        except OSError:
            pass


class Servidor(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--host", default="127.0.0.1", help="endereço de escuta (0.0.0.0 = toda a rede)")
    a.add_argument("--porta", type=int, default=5020, help="0 = escolhe uma livre")
    a.add_argument("--tensao", type=float, default=220.0, help="tensão fase-neutro, no primário (V)")
    a.add_argument("--corrente", type=float, default=100.0, help="corrente, no primário (A)")
    a.add_argument("--rtc", type=float, default=1.0)
    a.add_argument("--rtp", type=float, default=1.0)
    a.add_argument("--fixo", action="store_true", help="valores constantes")
    a.add_argument("--modo", choices=("normal", "mudo", "excecao", "picado", "cai", "antigo", "mudo-tc"), default="normal",
                   help="antigo: sem registradores de TC e TP; mudo-tc: não responde a eles")
    a.add_argument("--tc-invertido", action="store_true", help="potência negativa nas fases B e C")
    a.add_argument("--sem-programacao", action="store_true", help="TC e TP em 1/1, como de fábrica")
    a.add_argument("--kwh", type=float, default=12345.678901, help="energia acumulada no início, no primário")
    a.add_argument("--porta-memoria", type=int, help="porta da memória de massa; 0 = escolhe uma livre")
    a.add_argument("--relogio", type=float, default=0, help="minutos que o relógio do medidor está adiantado")
    a.add_argument("--curva", action="store_true", help="na memória de massa, carga que varia com a hora e o dia da semana")
    a.add_argument("--falha", nargs=2, type=datetime.datetime.fromisoformat, metavar=("INICIO", "FIM"),
                   help="trecho sem registro na memória de massa, como 2026-12-14T08:00")
    a.add_argument("--quedas", type=int, default=0, help="quantas vezes a memória de massa derruba a conexão antes de responder")
    a.add_argument("--ocupado", type=int, default=0, help="quantas vezes responde erro 4 ao pedido de TC e TP, como o medidor real")
    args = a.parse_args()

    with Servidor((args.host, args.porta), Conexao) as servidor:
        servidor.medidor = Medidor(args.tensao, args.corrente, args.rtc, args.rtp, args.fixo, not args.sem_programacao,
                                   args.tc_invertido, args.kwh, args.relogio, args.falha, args.curva)
        servidor.modo, servidor.ocupado = args.modo, args.ocupado
        print(f"Simulador CCK em {args.host}:{servidor.server_address[1]} (modo {args.modo})", end="", flush=True)
        if args.porta_memoria is not None:
            memoria = Servidor((args.host, args.porta_memoria), ConexaoMemoria)
            memoria.medidor, memoria.quedas = servidor.medidor, args.quedas
            threading.Thread(target=memoria.serve_forever, daemon=True).start()
            print(f", memória de massa na porta {memoria.server_address[1]}", end="")
        print(flush=True)
        try:
            servidor.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
