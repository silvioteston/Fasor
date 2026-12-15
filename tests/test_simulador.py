#!/usr/bin/env python3
"""Testa o fasor-cli contra o simulador: python tests/test_simulador.py CAMINHO_DO_FASOR_CLI"""
import math
import re
import socket
import subprocess
import sys
import time
import unittest
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
CLI = None


class Simulador:
    def __init__(self, *args):
        self.proc = subprocess.Popen(
            [sys.executable, str(RAIZ / "tools" / "simulador_cck.py"), "--porta", "0", "--fixo", *args],
            stdout=subprocess.PIPE, text=True)
        self.porta = re.search(r":(\d+) ", self.proc.stdout.readline()).group(1)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.proc.kill()
        self.proc.wait()
        self.proc.stdout.close()


def ler(porta, *args):
    r = subprocess.run(
        [CLI, "--mapa", str(RAIZ / "mapas" / "cck.yaml"), "--host", "127.0.0.1", "--porta", str(porta), "--csv", *args],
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
            codigo, valores, _ = ler(sim.porta, "--rtc", "40", "--rtp", "2")
        self.assertEqual(codigo, 0)
        self.conferir(valores)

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
        self.assertLess(duracao, 0.9)  # o timeout do mapa é 1 s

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


if __name__ == "__main__":
    CLI = sys.argv.pop(1)
    unittest.main(verbosity=2)
