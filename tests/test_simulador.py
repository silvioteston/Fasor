#!/usr/bin/env python3
# Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
# SPDX-License-Identifier: GPL-3.0-only

"""Testa o fasor-cli contra o simulador: python tests/test_simulador.py FASOR_CLI FASOR_MONITOR"""
import datetime
import math
import re
import socket
import subprocess
import sys
import time
import unittest
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
MAPA = RAIZ / "mapas" / "cck.yaml"
CLI = MONITOR = None


class Simulador:
    def __init__(self, *args, porta=0, programa="simulador_cck.py"):
        fixo = ["--fixo"] if programa == "simulador_cck.py" else []
        self.proc = subprocess.Popen(
            [sys.executable, str(RAIZ / "tools" / programa), "--porta", str(porta), *fixo, *args],
            stdout=subprocess.PIPE, text=True)
        linha = self.proc.stdout.readline()
        self.porta = re.search(r":(\d+) ", linha).group(1)
        memoria = re.search(r"massa na porta (\d+)", linha)
        self.memoria = memoria and memoria.group(1)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.proc.kill()
        self.proc.wait()
        self.proc.stdout.close()


def ler(porta, *args, mapa=MAPA):
    r = subprocess.run(
        [CLI, "--mapa", str(mapa), "--host", "127.0.0.1", "--porta", str(porta), "--csv", *args],
        capture_output=True, text=True, encoding="utf-8", timeout=30)
    valores = [(k, float(v)) for k, v in (linha.split(";") for linha in r.stdout.splitlines())]
    return r.returncode, valores, r.stderr


class TesteSimulador(unittest.TestCase):
    def conferir(self, valores):
        v = dict(valores)
        self.assertEqual(len(v), 34)
        s = [220 * 100, 217.8 * 90, 222.2 * 110]
        p = [s[0] * 0.92, s[1] * 0.95, s[2] * 0.90]
        q = [math.sqrt(a * a - b * b) for a, b in zip(s, p)]
        esperado = {
            "fw_ver": 4.5, "freq": 60,
            "v_a": 220, "v_b": 217.8, "v_c": 222.2, "i_a": 100, "i_b": 90, "i_c": 110,
            "p_a": p[0], "p_b": p[1], "p_c": p[2], "p_3f": sum(p),
            "q_a": q[0], "q_b": q[1], "q_c": q[2], "q_3f": sum(q),
            "s_a": s[0], "s_b": s[1], "s_c": s[2], "s_3f": sum(s),
            "fp_a": 0.92, "fp_b": 0.95, "fp_c": 0.90, "fp_3f": sum(p) / sum(s),
            "thd_v_a": 2.1, "thd_v_b": 2.2, "thd_v_c": 2.3, "thd_i_a": 8.1, "thd_i_b": 8.2, "thd_i_c": 8.3,
        }
        for nome, valor in esperado.items():
            self.assertAlmostEqual(v[nome] / valor, 1, places=5, msg=nome)
        return v

    def test_leitura(self):
        with Simulador() as sim:
            codigo, valores, erro = ler(sim.porta)
        self.assertEqual((codigo, erro), (0, ""))
        v = self.conferir(valores)
        self.assertAlmostEqual(v["kwh_pos"], 12345.6789, places=4)
        self.assertAlmostEqual(v["kvarh_ind"], 2345.6789, places=4)
        self.assertEqual((v["kwh_neg"], v["kvarh_cap"]), (0, 0))

    def test_relacoes_de_transformacao(self):
        with Simulador("--rtc", "40", "--rtp", "2") as sim:
            # A programada no medidor vale mais que a informada
            codigo, valores, erro = ler(sim.porta, "--rtc", "7", "--rtp", "3")
        self.assertEqual((codigo, erro), (0, ""))
        v = self.conferir(valores)
        self.assertAlmostEqual(v["kwh_pos"], 12345.6789, places=3)

    def conferir_reserva(self, aviso, *args):
        with Simulador("--rtc", "40", "--rtp", "2", *args) as sim:
            codigo, valores, erro = ler(sim.porta, "--rtc", "40", "--rtp", "2", "--timeout", "500")
        self.assertEqual(codigo, 0)
        self.conferir(valores)
        self.assertIn(aviso, erro)
        self.assertIn("40", erro)

    def test_sem_relacao_programada_usa_a_informada_e_avisa(self):
        self.conferir_reserva("RTC não programada", "--sem-programacao")

    def test_firmware_sem_registradores_de_tc(self):
        self.conferir_reserva("não informou a RTC", "--modo", "antigo")

    def test_medidor_que_nao_responde_aos_registradores_de_tc(self):
        self.conferir_reserva("não informou a RTC", "--modo", "mudo-tc")

    def test_resposta_fragmentada(self):
        with Simulador("--modo", "picado") as sim:
            codigo, valores, _ = ler(sim.porta)
        self.assertEqual(codigo, 0)
        self.conferir(valores)

    def test_excecao_e_informada_sem_esperar_timeout(self):
        with Simulador("--modo", "excecao") as sim:
            inicio = time.monotonic()
            codigo, _, erro = ler(sim.porta)
            duracao = time.monotonic() - inicio
        self.assertEqual(codigo, 2)
        self.assertIn("Erro Modbus 6: medidor ocupado", erro)
        self.assertLess(duracao, 2)  # o timeout do mapa é 3 s

    def test_medidor_mudo(self):
        with Simulador("--modo", "mudo") as sim:
            codigo, _, erro = ler(sim.porta)
        self.assertEqual(codigo, 2)
        self.assertIn("não respondeu no prazo", erro)

    def test_reconecta_depois_de_queda(self):
        with Simulador("--modo", "cai") as sim:
            _, valores, erro = ler(sim.porta, "--leituras", "4", "--intervalo", "0.1")
        self.assertIn("conexão", erro.lower())
        self.assertGreaterEqual(len(valores), 2 * 34)

    def test_porta_fechada(self):
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            porta = s.getsockname()[1]
        codigo, _, erro = ler(porta)
        self.assertEqual(codigo, 2)
        # O Windows insiste por cerca de 2 s antes de informar a recusa, e o timeout vence antes.
        self.assertRegex(erro, "recusada|Sem resposta")

    def monitorar(self, porta, intervalo_ms, duracao_s, *extra):
        return subprocess.Popen([MONITOR, str(MAPA), str(porta), str(intervalo_ms), str(duracao_s), *extra],
                                stdout=subprocess.PIPE, text=True)

    def test_monitor_mantem_o_ritmo(self):
        with Simulador() as sim:
            saida = self.monitorar(sim.porta, 100, 3).communicate(timeout=20)[0].split("\n")
        self.assertEqual(saida[:2], ["conectando", "online"])
        self.assertAlmostEqual(int(saida[2].split()[1]), 30, delta=3)

    def test_monitor_adianta_a_leitura_quando_a_tela_pede(self):
        with Simulador() as sim:
            sem = self.monitorar(sim.porta, 3600_000, 2).communicate(timeout=20)[0].split("\n")
            com = self.monitorar(sim.porta, 3600_000, 2, "200").communicate(timeout=20)[0].split("\n")
        self.assertEqual(sem[2], "leituras 1")
        self.assertAlmostEqual(int(com[2].split()[1]), 10, delta=3)

    def test_monitor_percebe_queda_e_volta(self):
        with Simulador() as sim:
            porta = sim.porta
            monitor = self.monitorar(porta, 100, 12)
            self.assertEqual(monitor.stdout.readline().strip(), "conectando")
            self.assertEqual(monitor.stdout.readline().strip(), "online")
        self.assertEqual(monitor.stdout.readline().strip(), "offline")
        with Simulador(porta=porta):
            self.assertEqual(monitor.stdout.readline().strip(), "online")
            monitor.communicate(timeout=20)

    def test_monitor_tolera_uma_falha_isolada(self):
        # O simulador encerra a conexão a cada resposta: toda segunda leitura falha e é refeita.
        with Simulador("--modo", "cai") as sim:
            saida = self.monitorar(sim.porta, 100, 3).communicate(timeout=20)[0].split("\n")
        self.assertEqual(saida[:2], ["conectando", "online"])
        self.assertTrue(saida[2].startswith("leituras"), saida)

    def test_monitor_informa_erro_modbus(self):
        with Simulador("--modo", "excecao") as sim:
            saida = self.monitorar(sim.porta, 100, 1).communicate(timeout=20)[0].split("\n")
        self.assertEqual(saida[:2], ["conectando", "erro"])


class TesteMemoriaDeMassa(unittest.TestCase):
    """O acumulador em um instante passado: o de agora, por Modbus, menos o consumo guardado desde então."""
    W = 22000 * 0.92 + 217.8 * 90 * 0.95 + 222.2 * 110 * 0.90

    def consultar(self, instante, *args):
        with Simulador("--rtc", "40", "--porta-memoria", "0", *args) as sim:
            r = subprocess.run(
                [CLI, "--mapa", str(MAPA), "--host", "127.0.0.1", "--porta", sim.porta, "--porta-memoria", sim.memoria,
                 "--memoria", instante.strftime("%d/%m/%Y %H:%M")], capture_output=True, text=True, encoding="utf-8", timeout=60)
        achado = re.search(r"consumida em .*: (-?[\d.]+) kWh", r.stdout)
        return r, achado and float(achado.group(1))

    def conferir(self, instante, *args, relogio=0, descontar_h=0):
        r, valor = self.consultar(instante, *args)
        agora = datetime.datetime.now() + datetime.timedelta(minutes=relogio)
        self.assertEqual(r.returncode, 0, r.stderr)
        horas = (agora - instante).total_seconds() / 3600 - descontar_h
        self.assertAlmostEqual(valor, 12345.6789 - self.W * horas / 1000, delta=0.3 + 0.6 * horas / 24)  # segundos de carga e o arredondamento de cada intervalo
        return r

    @staticmethod
    def atras(**tempo):
        t = datetime.datetime.now() - datetime.timedelta(**tempo)
        return t.replace(minute=t.minute // 5 * 5, second=0, microsecond=0)

    def test_hoje_e_dias_atras(self):
        self.conferir(self.atras(minutes=20))
        self.conferir(self.atras(days=2, hours=3))

    def test_vale_o_relogio_do_medidor(self):
        r = self.conferir(self.atras(hours=5), "--relogio", "7", relogio=7)
        self.assertRegex(r.stdout, r"\+4[12]\d s em rela")

    def test_avisa_dos_intervalos_sem_registro(self):
        falha = self.atras(days=1).replace(hour=0, minute=40)
        fim = falha + datetime.timedelta(minutes=45)
        r = self.conferir(self.atras(days=3), "--falha", falha.isoformat(), fim.isoformat(), descontar_h=0.75)
        self.assertIn(f"Intervalos sem registro: 9, em {falha:%d/%m/%Y} das 00:40 às 01:25", r.stdout)

    def test_insiste_quando_o_medidor_derruba_a_conexao(self):
        self.conferir(self.atras(hours=1), "--quedas", "1")

    def test_insiste_na_rtc_quando_o_medidor_esta_ocupado(self):
        r = self.conferir(self.atras(hours=1), "--ocupado", "1")
        self.assertNotIn("Aviso", r.stderr)

    def historico(self, dias, *args):
        with Simulador("--rtc", "40", "--porta-memoria", "0", *args) as sim:
            r = subprocess.run([MONITOR, "historico", sim.memoria, str(dias)], capture_output=True, text=True, encoding="utf-8", timeout=60)
        self.assertEqual(r.returncode, 0, r.stdout)
        total = list(map(int, re.search(r"intervalos (\d+), sem registro (\d+), saltos (\d+)", r.stdout).groups()))
        return total, dict(re.findall(r"^(\w+) ([\d.]+)$", r.stdout, re.M))

    def test_historico_com_todas_as_grandezas(self):
        falha = self.atras(days=1).replace(hour=0, minute=40)
        fim = falha + datetime.timedelta(minutes=45)
        agora = datetime.datetime.now()
        (intervalos, sem_registro, saltos), valores = self.historico(2, "--falha", falha.isoformat(), fim.isoformat())
        self.assertAlmostEqual(intervalos, 2 * 288 + (agora.hour * 60 + agora.minute) // 5, delta=3)
        self.assertEqual((sem_registro, saltos), (9, 0))
        self.assertAlmostEqual(float(valores.pop("energia_wh")), self.W / 40 / 12, delta=0.1)
        self.assertEqual({k: float(v) for k, v in valores.items()}, {
            "tensao_a": 220, "tensao_b": 217.8, "tensao_c": 222.2, "corrente_a": 2.5, "corrente_b": 2.25, "corrente_c": 2.75,
            "dht_tensao_a": 2.1, "dht_tensao_b": 2.2, "dht_tensao_c": 2.3, "dht_corrente_a": 8.1, "dht_corrente_b": 8.2, "dht_corrente_c": 8.3,
            "reativa_1_varh": 0, "reativa_2_varh": 50.7})

    def test_historico_comeca_no_primeiro_dia_do_medidor(self):
        (intervalos, _, saltos), _ = self.historico(60, "--quedas", "1")
        self.assertGreaterEqual(intervalos, 34 * 288)
        self.assertEqual(saltos, 0)

    def test_recusa_o_que_o_medidor_nao_tem(self):
        r, _ = self.consultar(self.atras(days=40))
        self.assertEqual(r.returncode, 2)
        self.assertIn("A memória do medidor começa em", r.stderr)
        r, _ = self.consultar(self.atras(minutes=0))
        self.assertEqual(r.returncode, 0 if datetime.datetime.now().minute % 15 < 5 else 2)


class TesteOutrosMedidores(unittest.TestCase):
    """Kron e Embrasul: layout dos manuais, escrito no simulador, contra os mapas distribuídos."""
    ESPERADO = {
        "v_a": 219.1, "v_b": 220.2, "v_c": 221.3, "i_a": 101.5, "i_b": 92.5, "i_c": 113.5,
        "p_a": 20100, "p_b": 19200, "p_c": 22300, "p_3f": 61600,
        "q_a": 8100, "q_b": 8200, "q_c": 8300, "q_3f": 24600,
        "s_a": 21700, "s_b": 20900, "s_c": 23800, "s_3f": 66400,
        "fp_a": 0.921, "fp_b": 0.932, "fp_c": 0.943, "fp_3f": 0.934, "freq": 59.98,
        "thd_v_a": 2.1, "thd_v_b": 2.2, "thd_v_c": 2.3, "thd_i_a": 8.1, "thd_i_b": 8.2, "thd_i_c": 8.3,
        "kwh_pos": 12345.5, "kwh_neg": 12.5, "kvarh_ind": 2345.25, "kvarh_cap": 345.75,
    }
    LINHA = {"v_ab": 380.4, "v_bc": 381.5, "v_ca": 382.6}

    def conferir(self, modelo, mapa, extras, sem=()):
        with Simulador("--modelo", modelo, programa="simulador_outros.py") as sim:
            # Sem --unit: vale o do mapa. A RTC informada não pode mudar nada.
            codigo, valores, erro = ler(sim.porta, "--rtc", "40", mapa=RAIZ / "mapas" / mapa)
        self.assertEqual((codigo, erro), (0, ""))
        lidos, esperado = dict(valores), self.ESPERADO | extras
        self.assertEqual(lidos.keys(), esperado.keys())
        for nome, valor in esperado.items():
            if nome in sem:
                self.assertTrue(math.isnan(lidos[nome]), nome)
            else:
                self.assertAlmostEqual(lidos[nome] / valor, 1, places=5, msg=nome)

    def test_konect(self):
        self.conferir("konect", "kron_konect.yaml", self.LINHA)

    def test_konect_rw_sem_harmonicas_e_com_descarte_da_primeira_leitura(self):
        self.conferir("konect-rw", "kron_konect.yaml", self.LINHA, sem=[n for n in self.ESPERADO if n.startswith("thd")])

    def test_mult_k(self):
        self.conferir("mult-k", "kron_mult-k.yaml", self.LINHA)

    def test_embrasul(self):
        self.conferir("embrasul", "embrasul.yaml", {"tp_prog": 1, "tc_prog": 40})


if __name__ == "__main__":
    CLI, MONITOR = sys.argv.pop(1), sys.argv.pop(1)
    unittest.main(verbosity=2)
