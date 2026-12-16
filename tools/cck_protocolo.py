#!/usr/bin/env python3
# Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
# SPDX-License-Identifier: GPL-3.0-only

"""Leitor de teste do protocolo próprio da CCK (o que o SW CCK PC 6000 usa), porta TCP 5003.

Interpretado pela observação do tráfego de rede, para interoperar com os medidores. Não é um documento do
fabricante nem tem vínculo com ele.

SOMENTE LEITURA: só monta os quatro pedidos observados numa captura do software. Não acrescente
comandos por tentativa: algum pode zerar ou reprogramar o medidor.

    python cck_protocolo.py IP identificar
    python cck_protocolo.py IP energia
    python cck_protocolo.py IP periodo
    python cck_protocolo.py IP dia 2026-11-12 [--csv dia.csv]

Pedido:   00 00 07 00 00 00 00 07 01 | p | n (2 bytes) | 00 | 10 02 | corpo | 10 03 | CRC
          p    AA em energia e identificar, 01 em periodo e dia (significado desconhecido)
          n    quantidade de bytes depois dele
          corpo  endereço do medidor (01), comando (2 bytes) e dados; todo 10 é enviado em dobro
          CRC  polinômio 8005, inicial FFFF, sem reflexão, do 10 02 ao 10 03, byte alto primeiro
Resposta: tamanho (4 bytes, alto primeiro) + corpo, que repete o início do pedido. Sem CRC.
          Números do corpo: byte baixo primeiro.

Comandos: 52 08  identificação, em texto
          4D 01  tempo real: data e hora, float32 das medições e 18 contadores uint32 de energia
          4D 04  período da memória de massa: primeiro dia, último dia, quantidade de dias
          4D 05  memória de massa: dia mês ano, início (2), quantidade (2), grandeza (1)
                 resposta: um uint16 por intervalo de 5 minutos, 288 por dia. No dia corrente vêm só os
                 intervalos já fechados, com a quantidade real no lugar da pedida. O primeiro é 00:00-00:05

Resposta de 4D 01, posições a partir do byte seguinte à data e hora:
    0 V a, b, c    16 I a, b, c    32 P a, b, c    44 S a, b, c    56 Q a, b, c    68 FP a, b, c
   80 P, S, Q e FP totais    96 frequência    118 DHT de V a, b, c e de I a, b, c    (float32)
   12 e 28 sempre zero na captura (neutro?)
  100 segundos do intervalo de 15 min na leitura anterior; 102 e 106 energia ativa e reativa do
      intervalo atual, em 0,1 Wh e 0,1 VArh; 104 sempre zero    (uint16)
  108 a 117 DESCONHECIDO: um uint16 que vai de 0 a 63 ao longo do intervalo e 8 bytes constantes
  142 só no CCK7550: contadores em Wh e VArh: ponta, fora de ponta e reservado da ativa, da reativa que soma quando
      Q é negativa e da outra reativa; os 9 seguintes são zero, sem confirmação do que são    (uint32)
      no CCK7200 (resposta maior) vêm outros campos, e os contadores de ponta NÃO aparecem

Os valores são do secundário: multiplique pela RTC e pela RTP.
"""
import argparse
import csv
import datetime
import socket
import struct
import time

# Grandezas da memória de massa que o software pede: (nome, escala).
# As de energia são o consumo de cada intervalo, em 0,1 Wh: a soma bate com o acumulador do intervalo de
# 15 minutos do tempo real. As de código 9 a 11 o software não pede.
GRANDEZAS = {
    0x00: ("v_a", 0.01), 0x01: ("v_b", 0.01), 0x02: ("v_c", 0.01),
    0x03: ("i_a", 0.01), 0x04: ("i_b", 0.01), 0x05: ("i_c", 0.01),
    0x06: ("wh", 0.1), 0x07: ("varh_1", 0.1), 0x08: ("varh_2", 0.1),
    0x0C: ("thd_v_a", 0.01), 0x0D: ("thd_v_b", 0.01), 0x0E: ("thd_v_c", 0.01),
    0x0F: ("thd_i_a", 0.01), 0x10: ("thd_i_b", 0.01), 0x11: ("thd_i_c", 0.01),
}
INTERVALOS = 288
TAMANHO_7550 = 220  # resposta de tempo real sem o eco; só este formato traz os contadores conhecidos
TENTATIVAS = 3  # repetir é seguro, porque só há leitura
ESPERA_S = 12  # um CCK7200 recusou conexões novas por uns 10 s depois de fechar a anterior
PAUSA_S = 0.2

IDENTIFICAR, TEMPO_REAL = bytes.fromhex("5208"), bytes.fromhex("4d01")
PERIODO, MEMORIA = bytes.fromhex("4d04"), bytes.fromhex("4d05")


def crc16(dados):
    crc = 0xFFFF
    for byte in dados:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x8005) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def montar(comando, dados=b"", endereco=1):
    if comando not in (IDENTIFICAR, TEMPO_REAL, PERIODO, MEMORIA):
        raise ValueError("comando fora da lista de leitura")
    corpo = bytes([endereco]) + comando + dados
    quadro = b"\x10\x02" + corpo.replace(b"\x10", b"\x10\x10") + b"\x10\x03"
    quadro = b"\x00" + quadro + struct.pack(">H", crc16(quadro))
    p = 0xAA if comando in (IDENTIFICAR, TEMPO_REAL) else 0x01
    return bytes.fromhex("000007000000000701") + bytes([p]) + struct.pack(">H", len(quadro)) + quadro


def receber(conexao, quantidade):
    dados = b""
    while len(dados) < quantidade:
        parte = conexao.recv(quantidade - len(dados))
        if not parte:
            raise OSError("o medidor fechou a conexão no meio da resposta")
        dados += parte
    return dados


def trocar(args, pedido):
    """O software abre uma conexão por pedido, mas o medidor aceita vários na mesma, e assim não recusa nenhum."""
    if not args.conexao:
        args.conexao = socket.create_connection((args.ip, args.porta), timeout=8)
    args.conexao.sendall(pedido)
    tamanho = struct.unpack(">I", receber(args.conexao, 4))[0]
    if not 3 <= tamanho <= 4096:
        raise OSError(f"tamanho de resposta inesperado: {tamanho}")
    return receber(args.conexao, tamanho)


def pedir(args, comando, dados=b"", eco=None):
    """Envia um pedido e devolve a resposta sem o eco: endereço, comando e os `eco` primeiros dados (padrão: todos)."""
    pedido = montar(comando, dados, args.endereco)
    for tentativa in range(1, TENTATIVAS + 1):
        try:
            corpo = trocar(args, pedido)
            break
        except OSError:
            if args.conexao:
                args.conexao.close()
                args.conexao = None
            if tentativa == TENTATIVAS:
                raise
            time.sleep(ESPERA_S)
    inicio = bytes([args.endereco]) + comando + dados[:eco]
    if not corpo.startswith(inicio):
        raise OSError(f"resposta inesperada: {corpo[:24].hex(' ')}")
    return corpo[len(inicio):]


def energia(args):
    r = pedir(args, TEMPO_REAL)
    dia, mes, ano, hora, minuto, segundo = r[:6]
    medicoes = r[6:]
    p, _, q = struct.unpack_from("<3f", medicoes, 80)
    print(f"Relógio do medidor: {dia:02}/{mes:02}/20{ano:02} {hora:02}:{minuto:02}:{segundo:02}")
    print(f"Potência: {p:.1f} W, {q:.1f} VAr (secundário)")
    if len(r) != TAMANHO_7550:
        print("Este modelo não informa os contadores de ponta e fora de ponta aqui.")
        return
    c = struct.unpack_from("<18I", medicoes, 142)
    print("Contadores no secundário (multiplique pela RTC e RTP):")
    for nome, i in (("Ativa, kWh", 0), ("Reativa 1, kVArh", 3), ("Reativa 2, kVArh", 6)):
        ponta, fora, reservado = (valor / 1000 for valor in c[i:i + 3])
        print(f"  {nome:17} ponta {ponta:.3f}  fora de ponta {fora:.3f}  reservado {reservado:.3f}"
              f"  total {ponta + fora + reservado:.3f}")
    print("  Outros contadores:", *c[9:])


def periodo(args):
    r = pedir(args, PERIODO)
    print(f"Memória de massa: de {r[0]:02}/{r[1]:02}/20{r[2]:02} a {r[3]:02}/{r[4]:02}/20{r[5]:02}, {r[6]} dias")


def dia(args):
    d = args.data
    colunas = {}
    for codigo, (nome, escala) in GRANDEZAS.items():
        dados = bytes([d.day, d.month, d.year % 100]) + struct.pack("<HHB", 0, INTERVALOS, codigo)
        # A quantidade na resposta pode ser menor que a pedida, então o eco conferido é só até o início.
        r = pedir(args, MEMORIA, dados, eco=5)
        quantidade = struct.unpack_from("<H", r)[0]
        if r[2] != codigo or len(r) != 3 + 2 * quantidade:
            raise OSError(f"{nome}: resposta inesperada: {r[:8].hex(' ')}")
        colunas[nome] = [round(v * escala, 2) for v in struct.unpack_from(f"<{quantidade}H", r, 3)]
        time.sleep(PAUSA_S)
    linhas = list(zip(*colunas.values()))
    arquivo = args.csv or f"cck_{d.isoformat()}.csv"
    with open(arquivo, "w", newline="", encoding="utf-8-sig") as saida:
        tabela = csv.writer(saida, delimiter=";")
        tabela.writerow(["hora", *colunas])
        for i, linha in enumerate(linhas):
            tabela.writerow([f"{i // 12:02}:{i % 12 * 5:02}", *(str(v).replace(".", ",") for v in linha)])
    print(f"{len(linhas)} intervalos gravados em {arquivo}")
    print(f"Consumo: {sum(colunas['wh']) / 1000:.3f} kWh no secundário (multiplique pela RTC e RTP)")


def main():
    parser = argparse.ArgumentParser(description="Leitor de teste do protocolo próprio da CCK (somente leitura)")
    parser.add_argument("ip")
    parser.add_argument("--porta", type=int, default=5003)
    parser.add_argument("--endereco", type=int, default=1, help="endereço de comunicação do medidor (padrão: 1)")
    acoes = parser.add_subparsers(dest="acao", required=True)
    acoes.add_parser("identificar")
    acoes.add_parser("energia")
    acoes.add_parser("periodo")
    p = acoes.add_parser("dia")
    p.add_argument("data", type=datetime.date.fromisoformat, help="AAAA-MM-DD")
    p.add_argument("--csv")
    args = parser.parse_args()
    args.conexao = None
    try:
        if args.acao == "identificar":
            print(pedir(args, IDENTIFICAR).decode("ascii", "replace"))
        else:
            {"energia": energia, "periodo": periodo, "dia": dia}[args.acao](args)
    except OSError as erro:
        raise SystemExit(f"Falha: {erro}")
    finally:
        if args.conexao:
            args.conexao.close()


if __name__ == "__main__":
    main()
