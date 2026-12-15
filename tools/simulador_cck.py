#!/usr/bin/env python3
"""Simula um multimedidor CCK via Modbus TCP, para usar o Fasor sem equipamento.

Só usa a biblioteca padrão. O layout dos registradores está escrito aqui de
propósito, sem ler mapas/cck.yaml: assim um erro no mapa aparece nos testes.

  python tools/simulador_cck.py --porta 5020
  python tools/simulador_cck.py --tensao 235        tensão crítica em 380/220
  python tools/simulador_cck.py --modo mudo         aceita a conexão e não responde
"""
import argparse
import math
import random
import socketserver
import struct
import threading
import time

INICIO = 1024
FLOATS = 61  # 122 registradores


class Medidor:
    def __init__(self, tensao, corrente, rtc, rtp, fixo):
        self.tensao, self.corrente = tensao, corrente
        self.rtc, self.rtp, self.fixo = rtc, rtp, fixo
        self.kwh = 12345.678901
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
                self.kwh += sum(p) * horas / 1000
                self.kvarh += sum(q) * horas / 1000
            for posicao, energia in ((36, self.kwh), (38, 0.0), (40, self.kvarh), (42, 0.0)):
                inteiro = math.floor(energia)
                f[posicao] = inteiro
                f[posicao + 1] = (energia - inteiro) * 1e6
            f[54:57] = [2.1, 2.2, 2.3]
            f[57:60] = [8.1, 8.2, 8.3]
            return f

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
        if inicio < INICIO or inicio + quantidade > INICIO + FLOATS * 2:
            return bytes((funcao | 0x80, 2))
        desloc = (inicio - INICIO) * 2
        dados = self.server.medidor.bytes()[desloc:desloc + quantidade * 2]
        return bytes((funcao, len(dados))) + dados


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
    a.add_argument("--modo", choices=("normal", "mudo", "excecao", "picado", "cai"), default="normal")
    args = a.parse_args()

    with Servidor((args.host, args.porta), Conexao) as servidor:
        servidor.medidor = Medidor(args.tensao, args.corrente, args.rtc, args.rtp, args.fixo)
        servidor.modo = args.modo
        print(f"Simulador CCK em {args.host}:{servidor.server_address[1]} (modo {args.modo})", flush=True)
        try:
            servidor.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
