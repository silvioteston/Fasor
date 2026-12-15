# Fasor: plano da versão 1

Aplicativo portátil para Windows e Linux que lê multimedidores de energia via Modbus TCP.
Sem instalador: o usuário extrai a pasta, abre o executável e usa.

O uso principal é registrar o consumo mensal de cada medidor. Não há rateio entre eles.

```
fasor/
├── fasor.exe         (no Linux: fasor)
├── fasor.yaml        medidores cadastrados e preferências
├── mapas/
│   └── *.yaml        um mapa de registradores por marca/modelo
├── consumo/
│   ├── <medidor>.csv          consumo mensal, um arquivo por medidor
│   ├── copias/                cópia automática antes de cada alteração
│   ├── fechamentos/2026-11.csv   todos os medidores de um mês, quando exportado
│   └── relatorios/2026-11.html   relatório para imprimir
└── dados/
    └── <medidor>/2026-12-15.csv
```

## Decisões

- **Só leitura.** O Fasor nunca grava nada no medidor. "Configurar" é cadastrar o medidor no app.
- **Só Modbus TCP.** RTU (RS-485) está fora.
- **Modelos:** CCK7550 e CCK7200, com o mesmo mapa. Kron e Embrasul têm mapas feitos pelos manuais, ainda sem
  teste em medidor real.
- **Mapa em YAML, tela montada a partir dele.** Um modelo novo com tipos já suportados não exige recompilar.
- **Windows e Linux, com o mesmo código.** Windows é o uso principal (mais de 90%); as etapas são testadas nos dois.
- **C++20, Dear ImGui e ImPlot, sobre GLFW e OpenGL.** Executável único; no Windows, com runtime estático.

## Escopo da versão 1

### Cadastro
- Nome, campus, local, modelo, IP ou nome do host, porta, unit ID, RTC, RTP, tensão nominal
  e intervalo de leitura (1 s a 1 h; padrão: 10 s).
- RTC e RTP são lidas do medidor. As do cadastro só valem se ele não tiver nada programado, com aviso.
- Tipo de tensão lida: fase-neutro (padrão) ou fase-fase.
- Ao salvar, tenta comunicar e mostra o resultado: online, sem resposta ou erro Modbus.
- Vários medidores, independentes entre si. A queda de um não afeta os outros, e a reconexão é automática.

### Telas
- **Lista:** medidores por campus, com status, tensões, potência e alertas.
- **Detalhe:** todas as leituras do medidor.
- **Gráficos:** independentes por medidor, ao vivo ou a partir do datalog, com as faixas do PRODIST ao fundo.

### Consumo mensal
- Um CSV por medidor, com uma linha por mês: leitura do medidor, consumo calculado, dias, fator e situação, para
  energia ativa consumida e fornecida e reativa indutiva e capacitiva.
- Consumo = (leitura atual - anterior) x RTC x RTP. A leitura é guardada como está no medidor, sem o fator, e é dela
  que tudo é recalculado: corrigir um mês acerta o seguinte.
- Leitura menor que a anterior não é aceita sem informar reset ou troca. Nesse caso:
  consumo = (final antes - anterior) + (atual - inicial depois). Sem a final, o consumo é marcado como mínimo.
- Avisos: meses acumulados, fator alterado, consumo zero ou muito fora da média diária dos meses anteriores.
- A leitura pode ser do medidor ou digitada, e pode ser corrigida ou excluída.
- Mês de referência: até o dia 15, sugere o mês anterior; depois, o corrente. O usuário pode mudar.
- Gráfico por mês, com o ano anterior ao lado.
- Fechamento mensal: todos os medidores, com registro em lote e exportação. O que gera aviso fica fora do lote,
  para ser conferido.
- Relatório mensal em HTML, aberto no navegador para imprimir ou salvar em PDF: resumo e uma folha A4 por medidor.

### Datalog
- Liga e desliga por medidor, com intervalo próprio (padrão: 10 s).
- Um CSV por dia e por medidor, com `;` e vírgula decimal (Excel em português).
- Média do intervalo, mínima e máxima das tensões e último valor das energias.
- Só grava com o app aberto. Com datalog ativo, o app impede o computador de suspender.

### Alertas de tensão (PRODIST Módulo 8, Anexo 8.A)
- Cada fase é classificada como adequada, precária ou crítica, com aviso visual, som opcional e histórico em arquivo.
- O alerta exige que a condição persista por alguns segundos.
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
**Pendente:** conferir no site da ANEEL se houve revisão das tabelas.

## Etapas

1. Leitura do CCK, simulador de medidor e testes
2. Cadastro, lista e detalhe
3. Consumo mensal
4. Alertas PRODIST
5. Datalog
6. Gráficos ao vivo e do datalog
7. Teste com medidor real e pacotes prontos para uso (`.zip` e `.tar.gz`)

## Depois da versão 1

- Embrasul que só responde em Modbus RTU sobre UDP, como o TR4020 com firmware VF6.23
- Cálculo de DRP e DRC a partir do datalog
