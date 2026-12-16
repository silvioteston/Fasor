#pragma once

#include "app/Config.h"
#include "cck/MemoryDownload.h"
#include "cck/MemoryStats.h"
#include "dados/Store.h"
#include "datalog/Datalog.h"
#include "medidor/MeterWorker.h"
#include "medidor/RecentReadings.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace fasor {

struct MapEntry {
    std::string key; // nome do arquivo, sem extensão
    std::shared_ptr<const RegisterMap> map;
};

// Idade máxima da leitura com o medidor em detalhe ou ao registrar os pendentes, mesmo com intervalo maior
inline constexpr std::chrono::seconds kFreshAge{30};

struct Meter {
    int id = 0; // o do banco de dados
    MeterConfig config;
    std::shared_ptr<const RegisterMap> map; // nulo se o mapa não existe mais
    std::unique_ptr<MeterWorker> worker;    // nulo se não há mapa ou o monitoramento está desativado
    MeterSnapshot beforeDisabled;           // a última situação, para as telas manterem os valores
    ConsumptionLog log;                     // histórico mensal de consumo
    std::shared_ptr<RecentReadings> recent; // nulo se não há mapa
    std::shared_ptr<VoltageWatch> voltage;  // nulo se não há mapa, ou o alerta ou o monitoramento está desativado

    MeterSnapshot snapshot() const;
    // Chamar a cada quadro nas telas que mostram ou registram a leitura atual.
    void keepFresh() const;
    // Leitura atual dos acumuladores, com o tipo e o mês sugeridos. Vazio se o medidor não está online.
    std::optional<Closing> liveClosing() const;
    // Parte da RTC e da RTP que ainda falta aplicar à energia do medidor: 1 se ela já vem no primário.
    double energyFactor(double rtc, double rtp) const;
    FactorSource factorSource(const Reading& reading) const;
    // Suspeita de TC invertido, ou vazio: pela potência das fases agora e pela energia fornecida no mês.
    std::string polarityWarning(const MeterSnapshot& snapshot) const;
    std::string suppliedWarning(const Closing& closing) const;
    // Tensões fora da faixa do PRODIST agora, uma por fase. Vazio se o medidor não está online.
    std::vector<VoltageEvent> voltageEvents(const MeterSnapshot& snapshot) const;
    std::string voltageWarning(const std::vector<VoltageEvent>& events, const MeterSnapshot& snapshot) const;
};

struct BatchResult {
    int registered = 0;
    std::vector<std::string> review;  // "nome: motivo", para registrar um a um
    std::vector<std::string> offline; // nomes
    std::vector<std::string> disabled; // nomes: sem monitoramento, não há leitura para registrar
    std::vector<std::string> fallback; // registrados com a RTC ou RTP do cadastro
};

// Andamento e resultado da busca na memória de massa
struct MemoryReading {
    bool started = false, running = false;
    float progress = 0;
    std::string message;             // andamento, ou o motivo de não haver valor
    LocalTime from{}, until{};       // instantes disponíveis, no relógio do medidor; from = until = {} se não há
    std::optional<Closing> closing;  // o instante pedido, se disponível
    std::vector<std::string> warnings;
    std::string gaps;                // falhas no período, para constar na observação
};

inline constexpr double kIntervalsPerHour = std::chrono::hours(1) / MassMemory::kStep; // de energia para potência média

// Download do histórico de um medidor
struct HistoryStatus {
    bool running = false;
    bool busy = false; // está baixando o de outro medidor
    float progress = 0;
    std::string message, error;
};

// Medidores cadastrados, seus leitores e o histórico deles. Usar só na thread da interface.
class MeterService {
public:
    // dir contém fasor.db e mapas/. Lança std::runtime_error se o banco não puder ser aberto.
    explicit MeterService(std::filesystem::path dir);
    ~MeterService();

    const std::vector<MapEntry>& maps() const { return m_maps; }
    const std::vector<std::string>& mapErrors() const { return m_mapErrors; }
    const std::vector<std::string>& notices() const { return m_store.notices(); }
    const std::vector<Meter>& meters() const { return m_meters; } // por campus e nome
    const Meter* find(int id) const;

    // id = 0 cadastra; senão altera. Em sucesso, errors fica vazio e retorna o id.
    // A chave "geral" de errors traz falha de gravação; nesse caso nada muda.
    int save(int id, MeterConfig config, std::map<std::string, std::string>& errors);
    // Retorna a mensagem de erro, ou vazio.
    std::string remove(int id);
    // Desativar encerra a leitura e a conexão, o que libera o medidor para outros programas. Fica gravado. Um medidor
    // em datalog não pode ser desativado. Retornam a mensagem de erro, ou vazio.
    std::string setMonitored(int id, bool on);
    std::string setAllMonitored(bool on); // os que estão em datalog continuam, e a mensagem diz quais

    // Consumo mensal. As que retornam texto devolvem a mensagem de erro, ou vazio.
    std::string putClosing(int id, const Closing& closing);
    std::string eraseClosing(int id, int readingId);
    std::vector<ClosingChange> closingChanges(int readingId);
    // Erros e avisos de uma leitura antes de registrar, inclusive a suspeita de TC invertido.
    ClosingCheck check(const Meter& meter, const Closing& closing) const;
    // Memória de massa, um medidor por vez. startMemory baixa do dia de from até agora; depois, memoryReading
    // dá a leitura em qualquer instante desse período, a cada 5 minutos. Chamar a cada quadro.
    std::string startMemory(int id, LocalTime from);
    void stopMemory();
    MemoryReading memoryReading(LocalTime at);
    // Histórico: baixa todas as grandezas, do último dia que está no banco até agora, e guarda dia a dia. Segue
    // mesmo fora da tela. Chamar update a cada quadro, ou de tempos em tempos com a janela minimizada.
    void update();
    std::string startHistory(int id);
    void stopHistory(); // o que já veio fica guardado
    HistoryStatus historyStatus(int id) const;
    int historyRevision() const { return m_historyRevision; } // muda quando o banco recebe dados
    // O que está no banco, no primário: kWh, kVArh, V e A. Sem registro = NaN. Lançam std::runtime_error.
    std::vector<MemoryInterval> memory(const Meter& meter, LocalTime from, LocalTime to);
    MemoryRange memoryRange(int id);
    std::string exportMemory(int id, LocalTime from, LocalTime to, std::filesystem::path& file);
    // Chamar a cada quadro com o gráfico ao vivo na tela: o medidor é lido a cada segundo enquanto isso.
    void watch(int id);
    // Alertas de tensão. update() grava as ocorrências e, se uma começou ou piorou, takeAlarm() devolve true uma vez.
    bool takeAlarm() { return std::exchange(m_alarm, false); }
    int voltageRevision() const { return m_voltageRevision; } // muda quando uma ocorrência é gravada
    const std::string& voltageError() const { return m_voltageError; }
    std::vector<StoredVoltageEvent> voltageEvents(int limit) { return m_store.voltageEvents(limit); }
    std::string exportVoltageEvents(std::filesystem::path& file);
    // Opções da interface guardadas no banco. Uma falha ao gravar só faz a opção não ser lembrada.
    bool preference(const std::string& key, bool otherwise);
    void setPreference(const std::string& key, bool value);
    // Datalog: nulo se o datalog.db não abriu, e datalogError diz por quê. O resto do programa funciona sem ele.
    Datalog* datalog() { return m_datalog.get(); }
    const std::string& datalogError() const { return m_datalogError; }
    // Começa uma sessão com os medidores pedidos. Retorna a mensagem de erro, ou vazio e o id em session.
    std::string startDatalog(const std::string& name, const std::vector<int>& meters, std::chrono::seconds window,
                             std::chrono::seconds reading, std::chrono::seconds duration, int& session);
    // Um medidor da sessão em CSV, com as janelas juntadas em outras de step.
    std::string exportDatalog(const DatalogSession& session, const DatalogMeter& meter, std::chrono::seconds step, std::filesystem::path& file);
    // Registra os medidores online com o mês pendente. O que gera qualquer
    // aviso ou erro fica de fora, para ser conferido individualmente.
    BatchResult registerAll(const Month& month);
    // Grava todos os meses do medidor na pasta exportados.
    std::string exportLog(int id, std::filesystem::path& file) const;
    // Grava o relatório para impressão na pasta relatorios.
    std::string writeReport(int id, int readingId, std::filesystem::path& file) const;

private:
    struct MemorySession {
        int meterId = 0;
        std::unique_ptr<MemoryDownload> download;
        std::optional<Closing> counter; // acumulador lido junto com o relógio do medidor
        bool resumed = false;
        std::string error, storeError, ratioWarning;
    };

    struct HistorySession {
        int meterId = 0;
        std::unique_ptr<MemoryDownload> download; // nulo depois de terminar
        float progress = 0;
        std::string message, error, storeError;
    };

    std::string storeMemory(const Meter& meter, const std::vector<MemoryInterval>& intervals);
    std::string write(const std::filesystem::path& folder, const std::string& name, const std::string& text, std::filesystem::path& file) const;
    void loadMaps();
    void start(Meter& meter);
    void retire(Meter& meter);
    void collectVoltage(const Meter& meter);
    void storeVoltage();
    void sort();
    Meter* mutableFind(int id);

    std::filesystem::path m_dir;
    Store m_store;
    std::unique_ptr<Datalog> m_datalog; // antes dos medidores: os leitores deles o chamam até o fim
    std::string m_datalogError;
    std::vector<MapEntry> m_maps;
    std::vector<std::string> m_mapErrors;
    std::vector<Meter> m_meters;
    std::vector<std::unique_ptr<MeterWorker>> m_retired;
    MemorySession m_memory;
    HistorySession m_history;
    int m_historyRevision = 0;
    std::vector<std::pair<int, VoltageEvent>> m_voltageEvents; // por gravar
    std::chrono::steady_clock::time_point m_voltageRetry;
    std::string m_voltageError;
    int m_voltageRevision = 0;
    bool m_alarm = false;
    int m_watched = 0;
    std::chrono::steady_clock::time_point m_watchedAt;
    std::vector<std::unique_ptr<MemoryDownload>> m_stoppedDownloads;
};

} // namespace fasor
