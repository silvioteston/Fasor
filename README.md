<p align="center"><img src="recursos/fasor.png" width="96" alt=""></p>

<h1 align="center">Fasor</h1>

<p align="center">Leitor portátil de multimedidores de energia via Modbus TCP, para Windows e Linux.</p>

![Lista de medidores, com tensões, potência, fator de potência e consumo do mês](docs/imagens/lista.png)

O Fasor lê medidores de energia pela rede, registra o consumo mensal de cada um e ajuda a analisar a instalação. É uma pasta com
um executável: sem instalador, sem servidor e sem nuvem. Os dados ficam em um arquivo SQLite, ao lado do programa.

**Ele só lê.** O Fasor nunca grava nada no medidor.

> **Em desenvolvimento.** O Fasor já lê medidores reais, mas ainda falta fechar um mês inteiro com eles. Antes de usar
> o consumo para cobrança, compare os valores com o visor do seu medidor.

## O que ele faz

- **Leitura ao vivo** de vários medidores: tensões, correntes, potências, fator de potência, frequência, distorção harmônica e energia.
- **Consumo mensal**, com relatório para imprimir, gráfico por ano e tratamento de medidor zerado ou trocado.
- **Alertas de tensão** pelas faixas do PRODIST (Módulo 8), com histórico das ocorrências.
- **Datalog** de média, mínima, máxima e desvio padrão, com leitura a partir de 1 segundo.
- **Histórico dos CCK**: baixa os 35 dias guardados no medidor e mostra consumo, demanda de 15 minutos, tensões, correntes e harmônicas.
- **Aviso de TC invertido**, pela potência negativa em uma fase.
- **Exportação em CSV** que abre direto no Excel em português.

![Histórico de um CCK, com a demanda de 15 minutos ao longo de um dia](docs/imagens/historico.png)

## Baixar e usar

1. Baixe o pacote do seu sistema em [Releases](https://github.com/silvioteston/Fasor/releases).
2. Extraia a pasta inteira para um disco local e abra o `fasor.exe` (no Linux, `./fasor`).
3. Clique em **Novo medidor** e informe o nome, o modelo e o IP. A leitura começa ao salvar.

Requer OpenGL 3.0 e Windows 10 ou 11, ou um Linux com glibc 2.38 ou mais nova (Ubuntu 24.04, Debian 13). O executável não tem assinatura
digital: se o Windows avisar, clique em **Mais informações** e em **Executar assim mesmo**.

O [manual](docs/MANUAL.md) explica o fechamento do mês, a pausa da cobrança, os alertas, o datalog e o histórico.

## Medidores

| Medidor | Situação |
| --- | --- |
| CCK7550 e CCK7200 | Lidos em medidores reais |
| Kron Konect e Konect RW | Um medidor lido, com carga em uma fase só. Falta comparar com o visor |
| Kron Mult-K | Mapa feito pelo manual, sem teste. Só tem RS-485: precisa de um conversor de Modbus TCP para RTU |
| Embrasul MD30, MD50, MD4040, MD4060, CM4040 e TR4020 | Mapa feito pelo manual, sem teste. Alguns firmwares só respondem em RTU sobre UDP e não funcionam direto |

**Para acrescentar um modelo**, não é preciso programar: cada família é um arquivo YAML na pasta `mapas`, e a tela é montada a partir dele.
O formato está explicado em [mapas/cck.yaml](mapas/cck.yaml). Se testar um modelo da lista ou fizer um mapa novo, abra uma
[issue](https://github.com/silvioteston/Fasor/issues) contando o resultado.

## Compilar

Requer CMake 3.21+, Git e um compilador C++20. O CMake baixa as bibliotecas. No Ubuntu ou Debian:

```
sudo apt install pkg-config libgl-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libwayland-dev libxkbcommon-dev
cmake -S . -B build-linux
cmake --build build-linux -j$(nproc)
```

Para Windows, testes, pacotes, linha de comando e simulador de medidores, veja [docs/COMPILAR.md](docs/COMPILAR.md). O escopo e as
decisões do projeto estão no [plano](PLANO.md).

## Licença

Copyright (C) 2026 Silvio Teston (silvioteston@gmail.com)

O Fasor é software livre, sob a [GNU General Public License, versão 3](LICENSE). Você pode usar, estudar, modificar e redistribuir. Se
distribuir uma versão modificada, ela precisa continuar sob a mesma licença e com o código-fonte disponível. O programa é fornecido
**sem nenhuma garantia**.

Usa [Dear ImGui](https://github.com/ocornut/imgui), [ImPlot](https://github.com/epezent/implot), [GLFW](https://www.glfw.org),
[SQLite](https://www.sqlite.org), [yaml-cpp](https://github.com/jbeder/yaml-cpp) e a fonte Roboto, cada um com a sua licença.

Projeto independente, sem vínculo com a CCK, a Kron ou a Embrasul, nem aprovação delas. As marcas pertencem aos seus donos.
