# Fasor

Leitor portátil de multimedidores de energia via Modbus TCP, para Windows e Linux. Sem instalador.

**Em desenvolvimento.** Já dá para cadastrar medidores CCK, Kron e Embrasul, ver as leituras ao vivo e
registrar o consumo mensal. Nos CCK, também baixa o histórico do medidor e mostra em gráficos. O datalog grava as grandezas por
algum tempo, para analisar uma instalação. O Fasor avisa quando uma tensão sai das faixas do PRODIST: veja o [plano](PLANO.md).

## Usar

Abra o `fasor.exe` (no Linux, `fasor`) e clique em **Novo medidor**. Os cadastros e as leituras
ficam no `fasor.db`, ao lado do executável, junto com a pasta `mapas`. Para levar tudo a outro computador, feche o Fasor
e copie a pasta inteira.

Use a pasta em um disco local: em pasta de rede ou sincronizada (OneDrive), o banco de dados aberto pode se corromper. A
pasta `copias` recebe uma cópia do banco por dia de uso e guarda as dez últimas. Para restaurar uma, feche o Fasor e
ponha-a no lugar do `fasor.db`, com esse nome.

Quem usava a versão 0.3 não precisa fazer nada: na primeira abertura, o Fasor importa o `fasor.yaml` e os CSVs da pasta
`consumo`, sem alterá-los. Depois disso, eles não são mais usados.

O Fasor só lê: nunca grava no medidor. Requer OpenGL 3.0.

A RTC e a RTP são as programadas no próprio medidor. As do cadastro só valem se ele não tiver nada programado, e nesse
caso o app avisa.

O intervalo entre leituras vai de 1 segundo a 1 hora, e o padrão é 10 segundos. Com um medidor aberto em detalhe, o
Fasor lê no mínimo a cada 30 segundos.

Se uma fase fica com potência negativa por mais de dois minutos, o Fasor avisa que o TC pode estar invertido. Se a
instalação tem geração, informe no cadastro: com solar, o aviso só vale à noite; com gerador ou bateria, não há aviso.

### Ativar e desativar o monitoramento

Na tela principal, a caixa ao lado de cada medidor liga e desliga a leitura dele, e **Monitorar todos** faz isso com a lista inteira.
Com o monitoramento desativado, o Fasor fecha a conexão com o medidor, o que o libera para outro programa. A escolha vale também
depois de fechar e abrir o Fasor.

Um medidor desativado não gera alertas, e a leitura do mês dele continua pendente: ative-o para registrar, ou digite o valor do visor.
Quem está em um datalog só pode ser desativado depois de parar a gravação. Isso não muda a cobrança: para parar de faturar, veja
[Pausar a cobrança](#pausar-a-cobrança).

### Medidores

| Medidor | Situação |
| --- | --- |
| CCK7550 | Lido em medidor real |
| CCK7200 | Lido em medidor real |
| Kron Konect e Konect RW | Mapa feito pelo manual, ainda não testado |
| Kron Mult-K | Idem. Só tem RS-485: precisa de um conversor de Modbus TCP para RTU |
| Embrasul MD30, MD50, MD4040, MD4060, CM4040, TR4020 | Idem. Alguns firmwares só respondem em RTU sobre UDP e não funcionam direto |

Antes de usar o consumo de um modelo não testado, compare as tensões, as correntes e a energia com o visor do medidor.

### Consumo mensal

1. Nos primeiros dias do mês, clique em **Registrar pendentes**, na tela principal. O botão aparece até o dia 15, enquanto
   faltar alguma leitura do mês anterior. A primeira leitura de cada medidor é a **abertura**, o ponto de partida; o consumo
   aparece a partir da segunda.
2. Quem não respondeu, ou teve algo fora do normal, continua como **Falta registrar** na última coluna da lista. Clique
   no medidor para conferir ou digitar a leitura, na aba **Consumo**.
3. Na mesma aba, o **Relatório** de cada mês abre no navegador uma folha A4 com as leituras, o consumo, o gráfico dos
   últimos 12 meses e a versão do Fasor. Só traz a energia ativa consumida, usada para faturar, e a fornecida, se o
   cadastro informar geração própria. Dali dá para imprimir ou salvar em PDF. Os arquivos ficam na pasta `relatorios`.
4. **Exportar CSV** grava todos os meses do medidor na pasta `exportados`. O arquivo abre no Excel.

A leitura pode vir de três lugares, e o relatório informa qual:

- **Ler agora:** o acumulador do medidor neste momento.
- **Memória de massa** (só CCK): o acumulador em uma data passada, até 35 dias, de 5 em 5 minutos. Serve para fechar ou abrir o
  ciclo exatamente na virada do mês, mesmo dias depois. Escolha a data, clique em **Buscar** e confira os avisos antes de
  registrar: o Fasor informa se o relógio do medidor está errado e se há períodos sem registro.
- **Digitar:** o valor anotado do visor.

Alguns medidores, como o CCK7550, aceitam uma conexão Modbus por vez. Não leia o mesmo medidor em dois programas, e feche o Fasor
antes de se desconectar da rede dele: senão, o medidor pode recusar conexões por alguns minutos.

A memória de massa usa a porta 5003 do medidor. Se o acesso passa por um redirecionamento, informe a porta no cadastro.

#### Pausar a cobrança

Cada leitura fecha um ciclo e abre o seguinte. Para parar, por exemplo porque a sala ficou vaga, marque **Pausar depois desta
leitura** ao registrar o fechamento. O medidor continua sendo lido, mas não fica pendente. Para voltar a faturar,
clique em **Registrar abertura**. O que foi consumido durante a pausa aparece no app como não faturado e fica fora do relatório.

Um mês pode ter mais de um ciclo, como na troca de inquilino: cada um tem o seu relatório, e o gráfico soma todos.

#### Correções

Clique em uma leitura para corrigir ou excluir. Nos CCK, a correção também pode vir da memória de massa: é como mudar a
abertura para uma data anterior. A leitura anterior fica guardada e aparece quando você abre essa leitura.

Uma leitura alterada depois do registro fica marcada como **editada**. No relatório, os valores que dependem dela levam um
asterisco, e o rodapé informa a data da edição, o que mudou e a observação. Mudar só a observação não conta como edição.

Se o medidor foi zerado ou trocado, marque essa opção ao registrar. Com a última leitura antes do reset, o consumo
fica exato; sem ela, é o mínimo.

### Gráficos ao vivo

A aba **Gráficos** do medidor mostra tensões, correntes, potências e as demais grandezas no último minuto, ou em até 1 hora. Com ela
aberta, o medidor é lido a cada segundo; fora dela, no intervalo do cadastro. Nada disso é gravado: ao fechar o Fasor, o gráfico
recomeça. Para gravar, use o Datalog.

### Alertas de tensão

O Fasor compara as tensões de cada medidor com as faixas do PRODIST (Módulo 8), conforme a **Tensão nominal** e as **Tensões lidas** do
cadastro: confira os dois campos. Quando uma fase fica fora da faixa adequada por 5 segundos ou mais, em leituras seguidas:

- a tensão aparece com `!` na lista, em amarelo (precária) ou vermelho (crítica), e o detalhe diz a que valor ela chegou;
- o Fasor é destacado na barra de tarefas e, se você marcar a opção em **Alertas**, toca um som;
- a ocorrência fica guardada em **Alertas**, com início, duração e valor extremo, e pode ser exportada em CSV.

Uma ocorrência termina quando a tensão fica 1 minuto de volta na faixa. O Fasor só vê o que lê: um afundamento entre duas leituras não
aparece. Para desligar o aviso em um medidor, desmarque **Alerta de tensão** no cadastro dele. Nos gráficos de tensão, a opção
**Faixas do PRODIST** mostra os limites ao fundo.

É um aviso, e não um laudo: os indicadores da norma (DRP e DRC) usam 1.008 médias de 10 minutos.

### Histórico (CCK)

O CCK guarda os últimos 35 dias, de 5 em 5 minutos. Na aba **Histórico** do medidor, **Baixar do medidor** copia tudo para o banco
do Fasor, o que leva uns 2 minutos. Das outras vezes, **Atualizar do medidor** traz só o que falta. O que já foi baixado continua
no Fasor depois de o medidor apagar: para ter um histórico sem buracos, atualize pelo menos uma vez por mês.

Os gráficos mostram 1, 7 ou 30 dias de consumo (por hora ou por dia), demanda de 15 minutos, tensões, correntes e distorção
harmônica. Passe o mouse para ver os valores, role para aproximar e arraste para mover. Períodos sem registro aparecem
vazios, e as barras mais claras estão incompletas. **Exportar CSV** grava o período mostrado, na pasta `exportados`.

A demanda é a potência ativa média, calculada pela energia consumida em cada 15 minutos (00, 15, 30 e 45), no relógio do medidor. Se faltar registro em parte deles, ela
fica vazia. No CSV, as linhas são de 5 minutos, e as três de uma mesma janela trazem a mesma demanda.

Enquanto baixa, a leitura ao vivo desse medidor fica suspensa: ele não atende as duas coisas ao mesmo tempo. O histórico serve
para análise e não muda as leituras registradas.

### Datalog

Para analisar uma instalação por algumas horas ou dias, clique em **Datalog** e em **Novo datalog**. Escolha os medidores, de quanto
em quanto tempo resumir (1 minuto a 1 hora), o intervalo de leitura (a partir de 1 segundo) e a duração.

- Cada resumo guarda média, mínima, máxima e desvio padrão de todas as grandezas. Das energias, o primeiro e o último valor.
- O gráfico de uma fase mostra a média como linha, a faixa de um desvio padrão e a faixa da mínima à máxima. Em **Detalhe**, junte os
  resumos em outros maiores, até 1 dia.
- O Fasor precisa ficar aberto, e pode ficar minimizado. Enquanto grava, o computador não suspende sozinho (no Linux, se
  houver `systemd-inhibit`). Ao fechar e abrir de novo, a gravação continua, com um vazio no meio.
- Um afundamento mais curto que o intervalo entre duas leituras pode não aparecer, nem na mínima.
- **Exportar CSV** grava todas as grandezas do medidor, no detalhe escolhido, na pasta `exportados`.

As sessões ficam no `datalog.db`, ao lado do `fasor.db`: com resumos de 1 minuto, uns 2,5 MB por dia e por medidor. Ele não entra na
cópia diária da pasta `copias`.

## Compilar

Requer CMake 3.21+, um compilador C++20 e Git. As bibliotecas são baixadas pelo CMake.
Python 3 é usado só no simulador e nos testes.

No Linux, instale também o `pkg-config` e os cabeçalhos gráficos (Debian e Ubuntu):

```
sudo apt install pkg-config libgl-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libwayland-dev libxkbcommon-dev
```

Windows, no "Developer PowerShell" do Visual Studio 2022:

```
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64
cmake --build build-win --config Release
ctest --test-dir build-win -C Release --output-on-failure
```

Linux:

```
cmake -S . -B build-linux
cmake --build build-linux -j$(nproc)
ctest --test-dir build-linux --output-on-failure
```

A versão (`0.3.12`) é montada sozinha a cada compilação: o último número é o de commits. Ela aparece em **Sobre**, com
o commit usado. "Com alterações locais" indica que havia mudanças fora do commit: para distribuir, compile sem elas.

O `fasor.exe` sai em `build-win\Release`, com a pasta `mapas` ao lado.

### Pacote para distribuir

Com tudo no commit, monte em uma pasta só para isso. O resultado sai em `build-pacote\pacotes`: um `.zip` com o programa, os mapas, o
`LEIA-ME.txt` e as licenças das bibliotecas, sem nenhum dado de uso.

```
cmake -S . -B build-pacote -G "Visual Studio 17 2022" -A x64 -DFASOR_TESTES=OFF
cmake --build build-pacote --config Release --target pacote
```

No Linux, sem o `-G` e o `-A`, sai um `.tar.gz`. Ele só abre em sistemas com a glibc igual ou mais nova que a 2.38 (Ubuntu 24.04,
Debian 13), se compilado no Ubuntu 24.04.

## Ler um medidor pela linha de comando

```
build-win\Release\fasor-cli.exe --mapa mapas\cck.yaml --host 192.168.0.10 --unit 1
```

`--leituras 0 --intervalo 5` lê continuamente, a cada 5 s.

Sem equipamento, use o simulador em outro terminal:

```
python tools/simulador_cck.py --porta 5020
build-win\Release\fasor-cli.exe --mapa mapas\cck.yaml --host 127.0.0.1 --porta 5020
```

Para calcular a leitura em uma data passada, pela memória de massa de um CCK, acrescente `--memoria "01/12/2026 00:00"`. No
simulador, ela é ligada com `--porta-memoria 5003 --rtc 40`.

## Outros medidores

Para simular um Kron ou Embrasul, use `tools/simulador_outros.py --modelo konect` (ou `konect-rw`, `mult-k`, `embrasul`).

Cada família tem um arquivo em `mapas/`. O formato está explicado em [mapas/cck.yaml](mapas/cck.yaml).
