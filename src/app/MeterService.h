#pragma once

#include "app/Config.h"
#include "dados/Store.h"
#include "medidor/MeterWorker.h"

#include <memory>
#include <string>
#include <vector>

namespace fasor {

struct MapEntry {
    std::string key; // nome do arquivo, sem extensão
    std::shared_ptr<const RegisterMap> map;
};

// Idade máxima da leitura enquanto o medidor está em detalhe ou no fechamento, mesmo com intervalo maior
inline constexpr std::chrono::seconds kFreshAge{30};

struct Meter {
    int id = 0; // o do banco de dados
    MeterConfig config;
    std::shared_ptr<const RegisterMap> map; // nulo se o mapa não existe mais
    std::unique_ptr<MeterWorker> worker;    // nulo se não há mapa
    ConsumptionLog log;                     // histórico mensal de consumo

    MeterSnapshot snapshot() const;
    // Chamar a cada quadro nas telas que mostram ou registram a leitura atual.
    void keepFresh() const;
    // Leitura atual dos acumuladores, pronta para fechar o mês. Vazio se o medidor não está online.
    std::optional<Closing> liveClosing(const Month& month) const;
    // Parte da RTC e da RTP que ainda falta aplicar à energia do medidor: 1 se ela já vem no primário.
    double energyFactor(double rtc, double rtp) const;
    FactorSource factorSource(const Reading& reading) const;
    // Suspeita de TC invertido, ou vazio: pela potência das fases agora e pela energia fornecida no mês.
    std::string polarityWarning(const MeterSnapshot& snapshot) const;
    std::string suppliedWarning(const Closing& closing) const;
};

// Situação de um medidor no fechamento de um mês
struct MonthlyRow {
    const Meter* meter = nullptr;
    const Closing* closing = nullptr; // nulo se falta registrar
};

struct MonthlySummary {
    Month month;
    std::vector<MonthlyRow> rows; // na ordem dos medidores
    int missing = 0;              // sem leitura no mês
    int first = 0;                // com leitura, mas sem consumo: é a primeira
    int unsure = 0;               // com consumo mínimo ou de vários meses
};

struct BatchResult {
    int registered = 0;
    std::vector<std::string> review;  // "nome: motivo", para registrar um a um
    std::vector<std::string> offline; // nomes
    std::vector<std::string> fallback; // registrados com a RTC ou RTP do cadastro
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

    // Consumo mensal. As que retornam texto devolvem a mensagem de erro, ou vazio.
    std::string putClosing(int id, const Closing& closing);
    std::string eraseClosing(int id, const Month& month);
    std::vector<ClosingChange> closingChanges(int id, const Month& month);
    // Erros e avisos de uma leitura antes de registrar, inclusive a suspeita de TC invertido.
    ClosingCheck check(const Meter& meter, const Closing& closing) const;
    MonthlySummary summary(const Month& month) const;
    // Registra os medidores online que ainda não têm leitura no mês. O que gera qualquer
    // aviso ou erro fica de fora, para ser conferido individualmente.
    BatchResult registerAll(const Month& month);
    // Gravam na pasta exportados: AAAA-MM.csv, com todos os medidores, e <medidor>.csv, com todos os meses.
    std::filesystem::path exportDir() const { return m_dir / "exportados"; }
    std::string exportMonth(const Month& month, std::filesystem::path& file) const;
    std::string exportLog(int id, std::filesystem::path& file) const;
    // Grava o relatório para impressão na pasta relatorios. id = 0: todos os medidores, com a folha de resumo.
    std::string writeReport(int id, const Month& month, std::filesystem::path& file) const;

private:
    std::string write(const std::filesystem::path& folder, const std::string& name, const std::string& text, std::filesystem::path& file) const;
    void loadMaps();
    void start(Meter& meter);
    void retire(Meter& meter);
    void sort();
    Meter* mutableFind(int id);

    std::filesystem::path m_dir;
    Store m_store;
    std::vector<MapEntry> m_maps;
    std::vector<std::string> m_mapErrors;
    std::vector<Meter> m_meters;
    std::vector<std::unique_ptr<MeterWorker>> m_retired;
};

} // namespace fasor
