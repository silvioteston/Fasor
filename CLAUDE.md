# Fasor: contexto para o Claude

Memória técnica do projeto, versionada no repositório. Ao decidir algo ou concluir uma etapa, atualize-a. **O repositório é público:** não
grave aqui, no código, nos testes nem nas mensagens de commit nada que identifique quem usa o Fasor (instituição, pessoas, IPs, nomes de
medidores, rede, credenciais ou pastas pessoais). Não inclua links de sessão nos commits.

Converse em português. O escopo e as decisões estão em [PLANO.md](PLANO.md); o uso, em [docs/MANUAL.md](docs/MANUAL.md); a compilação,
em [docs/COMPILAR.md](docs/COMPILAR.md).

## Estado

As etapas 1 a 9 do plano estão prontas. Na 10, os pacotes funcionam nos dois sistemas; falta fechar um mês com medidor real.

Pendências:
- CCK7550 (firmware 3.5) e CCK7200 lidos em medidores reais, com o mesmo mapa: valores coerentes e tensões confirmadas. Falta comparar
  corrente e energia com o visor.
- Kron Konect: um medidor real lido em 16/12/2026, com carga pequena em uma fase só. Tensões, potências, fator de potência e subida do kWh
  coerentes entre si. A DHT não veio, como se espera do Konect RW. Falta conferir com carga nas três fases e comparar com o visor; depois,
  tirar o "NÃO CONFERIDO" do mapa.
- Kron Mult-K e Embrasul: mapas feitos pelos manuais, sem teste. No Embrasul, conferir se os valores já incluem TP e TC: o manual não diz,
  e o mapa supõe que sim e ensina a trocar as escalas.
- A energia do CCK sai como RTP x RTC x registrador, a fórmula do manual do CCK7550S (26/10/2016, p. 37: os valores Modbus são de secundário).
- Ponta e fora de ponta: o CCK mede, e o 7550S mostra no visor, mas os manuais (7550S de 2017 e 7200S de 2018) não trazem registradores
  Modbus por posto, só o total.
- Protocolo próprio da CCK (porta TCP 5003), interpretado pela observação do tráfego entre o software do fabricante e os medidores: formato
  e comandos em `tools/cck_protocolo.py`, só leitura. Contadores de ponta, fora de ponta e reservado só foram achados no 7550. No 7550, o
  total bate com o Modbus, e o histórico de 3 h difere 0,2% do que o total subiu. O histórico pode ter intervalos zerados, o relógio do
  medidor erra alguns minutos, e o medidor às vezes derruba a conexão (repetir). Em aberto: o horário de ponta programado, campos a mais do
  7200 e os listados no próprio arquivo. Capturas ficam em `tools/capturas/`, ignorada pelo git: nunca versionar.
- Reativas do CCK, rótulo a conferir: 1104 é "IndQ4" no manual do 7550S e "IndQ1" no do 7200S; 1108 é "CapQ1" e "CapQ4". No medidor real
  quase tudo acumula em 1108. Não afeta o kWh.
- Histórico, datalog longo (minimizado e sem suspender) e ocorrências de tensão: pouco testados fora do simulador.
- Conferir se a ANEEL revisou as tabelas do Anexo 8.A. O site bloqueia acesso automático (403).
- Testar em PC sem GPU ou por área de trabalho remota, onde pode faltar OpenGL 3.0.
- Fora dos mapas: Embrasul GDE4000 (controlador de demanda, só RTU sobre UDP) e os CT/CP/CA/CD40 da Kron (6 canais genéricos, sem energia).

## Decisões

- App portátil: abre e usa, sem instalador, com configuração e mapas na mesma pasta.
- Windows e Linux são requisito; mais de 90% do uso será Windows. Testar cada etapa nos dois.
- Só Modbus TCP, sem RTU. Nunca gravar no medidor: "configurar o dispositivo" é cadastrá-lo no app.
- Vários medidores, com datalog e gráficos independentes. Ambos entram na versão 1.
- Tensão normalmente fase-neutro, com opção fase-fase no cadastro.
- **Uso principal: registrar o consumo mensal de cada medidor.** Guarda a leitura e
  calcula a diferença, tratando reset e leitura menor, e gráfico mês a mês por ano.
- **Sem rateio entre os medidores** (15/12/2026): o percentual, o total e a opção no cadastro foram retirados.
- Intervalo de leitura: padrão 10 s, de 1 s a 1 h (15/12/2026). Telas que mostram ou registram a leitura chamam
  `Meter::keepFresh`, que a mantém com no máximo 30 s, para o fechamento não usar um valor velho.
- Relatório mensal para impressão em HTML (15/12/2026), com a versão do app no rodapé (`src/app/Report.cpp`). O IP do medidor
  fica de fora de propósito, porque a folha pode ir para o "inquilino".
- O app entrega só o kWh. Quem cobra multiplica por um valor em R$/kWh e cobra do "inquilino", fora do app: não
  acrescentar tarifa nem R$. Como o kWh vira cobrança, um consumo incerto precisa aparecer marcado.
- RTC e RTP: valem as programadas no medidor. As do cadastro são reserva, só se não houver nada programado, com aviso.
- Janela "Sobre" com versão, commit, créditos (com o e-mail do autor, de propósito) e licença.
- **Licença GPL-3.0-only** (16/12/2026), titular Silvio Teston. Todo arquivo de código, script e mapa começa com as duas linhas de
  copyright e `SPDX-License-Identifier`.
- **Releases pelo GitHub Actions** (`.github/workflows/release.yml`), com uma tag `v` igual à versão do commit.
- **Tudo no banco SQLite** (`fasor.db`, 15/12/2026), no lugar do `fasor.yaml` e dos CSVs. CSV só como exportação, com `;` e
  vírgula decimal. Mapas continuam em YAML.
- **Datalog por sessão** (15/12/2026): é para analisar uma instalação por algum tempo, não para monitorar tudo. Grava só
  resumos de 1 min a 1 h (média, mínima, máxima, desvio), com leitura de 1 s até o tamanho da janela. Detalhes no PLANO.md.
- **Sem tela de fechamento mensal** (15/12/2026): a lista de medidores é a única tela principal, sem abas. Tudo do consumo fica
  no medidor, e o datalog tem tela própria, aberta por botão; saíram o relatório geral e o CSV com todos os medidores.
- **Ciclos e pausa** (15/12/2026): leitura normal, "fechar e pausar" e abertura (`ReadingKind`). Pode haver mais de um ciclo por mês.
  O consumo da pausa aparece só no app. A observação de uma leitura editada sai na nota de rodapé do relatório.
- **Memória de massa** (15/12/2026): só uma fonte de leituras, que o usuário escolhe usar; as registradas são as oficiais.
- **Potência negativa** (15/12/2026): aviso de possível TC invertido, ponderado pelo campo "Geração própria" do cadastro (não há;
  solar, avisa só à noite; outra, não avisa).
- **Monitoramento por medidor** (16/12/2026): caixas na lista e "Monitorar todos", que muda todos os medidores e não guarda a
  seleção anterior. Desativado é diferente de pausado, que é da cobrança.
- **Demanda do Histórico em janelas de 15 min** (16/12/2026), no lugar da de 5 min: é a da fatura. Janela sem os três intervalos
  fica vazia (`demandWindows`).
- **Git** (16/12/2026): alterar sempre na `main`. Só criar branch se for pedido.

## Código

- `src/rede`: conexão TCP com prazo. `src/modbus`: cliente Modbus somente leitura. `src/cck`: memória de massa dos CCK. `src/medidor`: mapa YAML, decodificação e leitura com reconexão.
  `MeterWorker` lê em thread própria, uma por medidor. `src/app`: cadastro, relatório e formatação. `src/ui`: telas.
  `src/consumo`: histórico mensal (`ConsumptionLog`), independente da interface.
  `src/cli`: leitor de linha de comando. Identificadores em inglês; textos, comentários e YAML em português.
- A biblioteca `fasor_nucleo` não depende de interface. A interface deve usá-la, sem duplicar lógica.
- Monitoramento desativado: `MeterConfig::monitored` falso, e o `Meter` fica sem `worker` (`MeterState::Disabled`). Não usar o
  `MeterWorker::setPaused` para isso: ele mantém a conexão aberta, e o CCK só aceita uma.
  A conexão só fecha quando o leitor encerrado é descartado de `m_retired`, em `MeterService::update`.
- Alertas: `VoltageLimits` tem as tabelas, `VoltageWatch` abre e fecha as ocorrências na thread do leitor, e `MeterService::update`
  as grava, porque o `Store` é de uma thread só. Os limites saem de `limitsOf(config, parametro)`.
- Pacotes: alvo `pacote` (`cmake/Pacote.cmake`), que recusa código fora do commit. `FASOR_PACOTE_TESTE=1` no ambiente libera, com
  "-teste" no nome. O que é para o usuário final fica em `recursos/LEIA-ME.txt`: atualizar junto com o README.
- Opções da interface ficam na tabela `preferencias` do `fasor.db`.
- `src/dados`: `Database` (SQLite) e `Store` (tabelas, importação da 0.3, cópia diária, histórico de correções). Só o `Store`
  escreve SQL. Para mudar as tabelas: subir `kVersion` e acrescentar o passo de atualização; nunca alterar os de uma
  versão já usada (`kVersion1` a `kVersion4`).
- Só a leitura é gravada; consumo, dias, média e situação são recalculados por `ConsumptionLog` a partir dela.
- Memória de massa: `MemoryDownload` baixa em thread própria; a conta está em `MassMemory` e em `MeterService::memoryReading`. A
  referência é o começo do intervalo de 15 min em curso, porque o tempo real (4D 01) traz o consumo desde ele.
  `CckClient` só monta os pedidos observados na captura: não acrescentar outros por tentativa.
- Histórico: `MemoryDownload` com `Purpose::History` entrega dia a dia, em ordem crescente, e `MeterService::update` grava. A
  retomada conta com essa ordem (`MemoryRange::lastComplete`). `memoria_massa` guarda o secundário; `MeterService::memory`
  converte para o primário e troca intervalo sem registro por NaN. `ui/TimePlot` (ImPlot) é o gráfico a reaproveitar no datalog.
- Datalog: `src/datalog`. O `MeterWorker` entrega cada leitura ao `Datalog`, que junta em janelas (`WindowBuilder`) e grava em thread
  própria: com a janela minimizada não há quadros, então nada da gravação pode depender da interface. `WindowStats::merge` junta
  resumos sem perda, e `DatalogStore::put` junta com o que já houver na mesma janela. A média do fator de potência é calculada ao
  ler, pelas potências. O `m_datalog` vem antes dos medidores no `MeterService`, porque os leitores o chamam até parar.
- Gráficos ao vivo: `RecentReadings` guarda a última hora de cada medidor em memória. `MeterService::watch`, chamado a cada
  quadro pela aba, baixa a leitura para 1 s. `ui/Quantities` agrupa as fases de uma grandeza, aqui e no datalog.
- Esc nas telas e diálogos: usar `escapePressed()`, e não `ImGui::IsKeyPressed`. Senão, fechar uma lista também fecha a tela.
- Excluir um medidor só o marca no banco; cadastrar de novo com o mesmo nome traz o histórico.
- **Versão automática:** `cmake/Versao.cmake` roda a cada compilação e gera `Versao.h` com `0.<etapa>.<nº de commits>`,
  hash e data. Ao começar uma etapa, mudar só a base em `project(Fasor VERSION 0.x)`. Clone raso (`--depth`) erra o número.
- `recursos/` (menos o `fasor.rc`) sai de `tools/gerar_icone.py` (requer Pillow). Para mudar o ícone, editar o script.
- `tools/ui_roteiro.cpp` (`fasor-roteiro`) opera a interface por comandos e tira capturas: é como conferir as telas.
  No WSL, rodar com `xvfb-run` para não abrir janelas na área de trabalho do usuário.
- `tools/simulador_cck.py` e `simulador_outros.py` (Kron e Embrasul) têm o layout escrito à mão **de propósito**, sem ler o YAML, para que um erro
  no mapa apareça nos testes. Não "simplificar" isso.

## Armadilhas

- Kron Konect: unit **255**, função 04, floats `DCBA`, mas a DHT é `uint16` em ordem normal e em centésimos de %. EA- e
  ER- chegam negativas. Só 2 conexões simultâneas, e o medidor derruba a ociosa em cerca de 1 min.
- Konect RW: descarta a primeira requisição se ela chega a menos de 50 ms da conexão. Sem `espera_ms`, o Fasor
  reconectaria a cada falha e nunca leria. Não tem DHT (bloco `opcional`) nem os endereços 28 a 33.
- Mult-K só tem RS-485: exige conversor Modbus TCP para RTU.
- Embrasul: porta 1001, floats `CDAB`, energia em Wh. O manual só descreve RTU sobre UDP; o MD30 VF1.45 responde também
  em Modbus TCP e o TR4020 VF6.23 não. Escrever no endereço 2 zera o consumo.
- Se nenhum parâmetro do mapa usa `rtc` ou `rtp`, o medidor já informa o primário: o cadastro não pede as relações e o
  fechamento usa fator 1 (`FactorSource::Included`). A leitura registrada é sempre em kWh, mesmo se o medidor conta em Wh.
- CCK usa ordem de bytes `CDAB`, conferida em medidor real (firmware 3.5 = `00 00 40 60`). Programas que montam o float
  numa union little-endian chamam essa mesma ordem de `BADC`: o rótulo está trocado, não copiar.
- TC e TP do CCK ficam em 1144 a 1151, e no firmware 3.5 o TC vem **invertido** em relação ao manual do
  7550S (1148 = secundário, 1150 = primário), como está no manual do 7200S. Por isso `ratioFromDevice` divide o maior pelo menor. 1/1 é o de fábrica: não programado.
- Uma falha ao reler as relações mantém as já conhecidas: voltar ao cadastro no meio mudaria o consumo.
- A resposta de exceção Modbus é mais curta que a normal. Ler o cabeçalho primeiro, senão ela vira timeout.
- No Windows, `connect()` recusado só aparece no conjunto de exceções do `select()`, e depois de cerca de 2 s.
- Energia: somar o par de floats em `double`. Em `float32` a parte fracionária se perde.
- Faixas do PRODIST são assimétricas e tabeladas. Usar ±5% e ±10% está errado.
- Em rede com latência, a leitura leva de 60 a 110 ms com a conexão aberta, mas às vezes a primeira depois de conectar demora
  (2,7 s) ou não vem. Causa não apurada. Manter a conexão aberta e tentar de novo antes de marcar como offline.
- O `VACUUM INTO` da cópia diária falha se houver outro comando aberto na mesma conexão.
- Ano e mês ficam em colunas separadas no CSV: o Excel transforma "2026-11" em data.
- O CCK7550 aceita uma conexão Modbus por vez: com o Fasor aberto, o `fasor-cli` e outros programas não leem, e vice-versa. Ler
  a porta 5003 e o Modbus ao mesmo tempo dá "falha interna" (erro 4) ou resposta fora do formato: o app pausa o `MeterWorker`
  enquanto baixa a memória, e a conexão da 5003 é fechada logo no fim. Para uma leitura, 34 dias levam uns 8 s; com as 15
  grandezas, cerca de 2,5 s por dia.
- Perder a rede com a conexão aberta deixou um 7550 recusando conexões nas duas portas por uns 6 min. Por isso o `MeterWorker` espaça as
  tentativas até 1 min.
- No 7550, a "reativa 1" do protocolo da CCK é a capacitiva (1108) e a "reativa 2", a indutiva (1104).
- Por redirecionamento de portas, cada CCK precisa de dois (502 e 5003), e a porta local do segundo vai em "Porta da memória".
- Memória de massa: sem TC, o simulador estoura o `uint16` do protocolo. Usar `--rtc 40`. Com `--curva`, a carga varia com a hora.
- O relógio do WSL pode andar uns 13% mais devagar que o tempo real: janelas do datalog de 1 min aparecem com 66 leituras de 1 s. Ele também
  volta no tempo de vez em quando: nada pode supor que a hora só aumenta.
- No WSLg, o GLFW prefere o Wayland mesmo dentro do `xvfb-run`, e lá não se pode mover o ponteiro. O `fasor-roteiro`
  pede X11 por isso; não tirar.
