# Fasor: plano da versão 1

Aplicativo portátil para Windows e Linux que lê multimedidores de energia via Modbus TCP.
Sem instalador: o usuário extrai a pasta, abre o executável e usa.

O uso principal é registrar o consumo mensal de cada medidor. Não há rateio entre eles.

```
fasor/
├── fasor.exe         (no Linux: fasor)
├── fasor.db          cadastros, leituras mensais e suas correções, memória de massa (SQLite)
├── datalog.db        sessões do datalog (SQLite)
├── mapas/
│   └── *.yaml        um mapa de registradores por marca/modelo
├── copias/           uma cópia do banco por dia de uso, as dez últimas
├── exportados/       CSVs, quando o usuário exporta
└── relatorios/       relatórios em HTML, para imprimir
```

## Decisões

- **Só leitura.** O Fasor nunca grava nada no medidor. "Configurar" é cadastrar o medidor no app.
- **Só Modbus TCP.** RTU (RS-485) está fora.
- **Modelos:** CCK7550 e CCK7200, com o mesmo mapa. Kron e Embrasul têm mapas feitos pelos manuais, ainda sem
  teste em medidor real.
- **Mapa em YAML, tela montada a partir dele.** Um modelo novo com tipos já suportados não exige recompilar.
- **Um banco SQLite, em vez de CSVs espalhados.** O CSV fica só como exportação. Os mapas continuam em YAML.
- **Windows e Linux, com o mesmo código.** Windows é o uso principal (mais de 90%); as etapas são testadas nos dois.
- **C++20, Dear ImGui e ImPlot, sobre GLFW e OpenGL.** Executável único; no Windows, com runtime estático.

## Escopo da versão 1

### Cadastro
- Nome, campus (texto livre, com os já cadastrados como sugestão), local, modelo, IP ou nome do host, porta, unit ID, RTC, RTP, tensão nominal
  e intervalo de leitura (1 s a 1 h; padrão: 10 s).
- RTC e RTP são lidas do medidor. As do cadastro só valem se ele não tiver nada programado, com aviso.
- Tipo de tensão lida: fase-neutro (padrão) ou fase-fase.
- Ao salvar, tenta comunicar e mostra o resultado: online, sem resposta ou erro Modbus.
- Vários medidores, independentes entre si. A queda de um não afeta os outros, e a reconexão é automática.

### Telas
- **Lista:** medidores por campus, com status, tensões, potência e alertas.
- **Monitoramento:** uma caixa por medidor, na lista, e uma geral. Desativar fecha a conexão e fica gravado. Não vale para quem está
  em datalog, e não muda a cobrança: a leitura do mês continua pendente.
- **Detalhe:** todas as leituras do medidor.
- **Gráficos:** independentes por medidor, ao vivo (última hora, em memória, com leitura de 1 s enquanto a aba está aberta) ou a
  partir do datalog. Os de tensão mostram as faixas do PRODIST ao fundo, e o usuário pode escondê-las.

### Consumo mensal
- Cada leitura guarda o valor do medidor, o fator e o mês em que é faturada, para energia ativa consumida e fornecida e
  reativa indutiva e capacitiva. Consumo, dias e situação são calculados.
- **Ciclos:** a leitura normal fecha um ciclo e abre o seguinte. A pausa só fecha; a abertura só abre, e é sempre a primeira
  leitura e a que vem depois de uma pausa. Medidor pausado não fica pendente, e o consumo da pausa aparece como não faturado,
  fora do relatório. Um mês pode ter vários ciclos, cada um com o seu relatório; o gráfico soma todos.
- Consumo = (leitura atual - anterior) x RTC x RTP. A leitura é guardada como está no medidor, sem o fator, e é dela
  que tudo é recalculado: corrigir um mês acerta o seguinte.
- Leitura menor que a anterior não é aceita sem informar reset ou troca. Nesse caso:
  consumo = (final antes - anterior) + (atual - inicial depois). Sem a final, o consumo é marcado como mínimo.
- Avisos: meses acumulados, fator alterado, consumo zero ou muito fora da média diária dos meses anteriores.
- A leitura pode ser do momento, da memória de massa ou digitada, e pode ser corrigida ou excluída. A versão anterior fica guardada.
- Leitura alterada depois do registro é marcada como editada, com asterisco e nota de rodapé no relatório. A comparação é
  com o que o medidor informou; ler de novo do medidor, ou voltar ao valor dele, tira a marca.
- Suspeita de TC invertido: fase com potência negativa persistente, ou energia fornecida sem geração no cadastro.
- Mês de referência: até o dia 15, sugere o mês anterior; depois, o corrente. O usuário pode mudar.
- Gráfico por mês, com o ano anterior ao lado.
- A lista de medidores mostra o consumo do último mês completo, ou que falta registrar.
- Registro em lote dos pendentes, do dia 1º ao 15. O que gera aviso fica fora do lote, para ser conferido.
- Relatório mensal por medidor, em HTML, aberto no navegador para imprimir ou salvar em PDF: uma folha A4. Só a energia
  ativa consumida, e a fornecida se houver geração própria. As reativas ficam no app e no CSV.

### Datalog
O uso é analisar uma instalação por algum tempo, e não monitorar tudo o tempo todo.

- **Sessão:** nome, medidores, janela, intervalo de leitura e duração (até parar, ou um tempo definido).
- **Grava só resumos por janela**, de 1 min a 1 h, alinhadas ao relógio: média, mínima, máxima, desvio padrão e
  quantidade de amostras. A leitura vai de 1 s até o tamanho da janela, caso em que o resumo tem uma amostra só.
- Combinações sugeridas: janela de 1 min com leitura de 1 s (60 amostras); de 10 min ou 1 h, com leitura de 10 s.
- O resumo maior sai dos menores, sem perda: de janelas de 1 min dá para ver 10 min, 1 h ou 1 dia.
- Energia não tem média: guarda o valor inicial e o final. O fator de potência médio sai das potências.
- Janela sem leitura é um vazio no gráfico, sem ligar os pontos.
- O gráfico mostra a média como linha, a faixa de ± 1 desvio padrão e a faixa da mínima à máxima.
- Fica em banco próprio, `datalog.db`: cresce uns 2,5 MB por dia e por medidor (resumo de 1 min), e o `fasor.db` é copiado todo dia.
- Uma sessão aberta quando o app fecha continua ao abrir. A janela em que isso aconteceu é completada.
- Durante a sessão, o medidor é lido no menor intervalo entre o dela e o do cadastro.
- Só grava com o app aberto. Com uma sessão ativa, o app impede o computador de suspender.
- O Fasor vê o valor de cada leitura: um afundamento entre duas leituras não aparece nem na mínima.

### Memória de massa (CCK)
- Pelo protocolo próprio, porta 5003, só leitura: 35 dias, de 5 em 5 minutos (`tools/cck_protocolo.py`).
- É uma fonte de leituras, e nunca muda uma leitura registrada: o usuário escolhe o instante e usa o valor para fechar ou abrir
  um ciclo.
- O medidor guarda o consumo de cada intervalo, e não o acumulador. Valor no instante = acumulador de agora, por Modbus, menos o
  consumo desde então.
- Só a energia ativa consumida pode ser calculada. As outras ficam sem valor, a não ser que o acumulador seja zero.
- A data vale pelo relógio do medidor. Avisa se ele estiver errado em 2 minutos ou mais e se houver intervalos sem registro, que
  vão para a observação da leitura. O usuário decide.
- **Histórico:** baixa as 15 grandezas, dia a dia, a partir do último dia completo no banco. Se for interrompido, o que chegou fica.
  Gráficos de 1, 7 ou 30 dias: consumo por hora ou dia, demanda média de 15 min (como na fatura), tensões, correntes e DHT. Falhas aparecem vazias.
- No banco ficam os valores do secundário e as relações informadas pelo medidor ao baixar. Uma leitura baixa só energia e tensão A.

### Alertas de tensão (PRODIST Módulo 8, Anexo 8.A)
- Cada fase é classificada como adequada, precária ou crítica, com aviso visual, som opcional e histórico no `fasor.db`.
- Uma ocorrência começa com 5 s fora da faixa adequada, em pelo menos 2 leituras, e termina com 1 min de volta: perto do limite, a
  tensão entra e sai a toda hora. Guarda a pior faixa, o valor extremo, o início e o fim.
- Sem leituras por mais de 5 min (ou 3 intervalos), ou ao fechar o app, termina na última leitura.
- Se as três fases estão fora, mas seriam adequadas em outro sistema, o aviso pede para conferir o cadastro.
- Pode ser desligado por medidor.
- É um alerta instantâneo, não um laudo: DRP e DRC exigem 1.008 leituras de 10 minutos.

| Sistema | Adequada | Precária | Crítica |
|---|---|---|---|
| 380/220, F-N | 202 a 231 V | 191 a <202 ou >231 a 233 V | <191 ou >233 V |
| 380/220, F-F | 350 a 399 V | 331 a <350 ou >399 a 403 V | <331 ou >403 V |
| 220/127, F-N | 117 a 133 V | 110 a <117 ou >133 a 135 V | <110 ou >135 V |
| 220/127, F-F | 202 a 231 V | 191 a <202 ou >231 a 233 V | <191 ou >233 V |
| 2,3 kV a <69 kV | 0,93 a 1,05 TR | 0,90 a <0,93 TR | <0,90 ou >1,05 TR |

TR é a tensão de referência (contratada). As demais tabelas de baixa tensão (254/127, 440/220,
208/120, 230/115, 240/120 e 220/110) também entram.

Fonte: cópia de 2022 do Anexo VIII da REN ANEEL 956/2021
(<https://jensys.com.br/wp-content/uploads/2024/02/Prodist-Modulo-8-2022.pdf>).
Conferidas as 8 tabelas de baixa tensão e a de média nessa cópia. **Pendente:** conferir no site da ANEEL se houve revisão depois
dela (em 15/12/2026, o servidor de documentos da ANEEL recusou o download automático).

## Etapas

1. Leitura do CCK, simulador de medidor e testes
2. Cadastro, lista e detalhe
3. Consumo mensal
4. Banco de dados e aviso de TC invertido
5. Ciclos com pausa e memória de massa dos CCK
6. Histórico da memória de massa, com gráficos
7. Datalog, com gráficos
8. Gráficos ao vivo
9. Alertas PRODIST
10. Teste com medidor real e pacotes prontos para uso (`.zip` e `.tar.gz`)

## Depois da versão 1

- Embrasul que só responde em Modbus RTU sobre UDP, como o TR4020 com firmware VF6.23
- Cálculo de DRP e DRC a partir do datalog
