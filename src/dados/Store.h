#pragma once

#include "app/Config.h"
#include "cck/MassMemory.h"
#include "consumo/ConsumptionLog.h"
#include "dados/Database.h"

#include <vector>

namespace fasor {

struct StoredMeter {
    int id = 0;
    MeterConfig config;
    ConsumptionLog log;
};

// Como uma leitura estava antes de ser corrigida ou excluída
struct ClosingChange {
    LocalTime at{};
    bool erased = false;
    Closing before; // sem os campos calculados
};

// Tudo o que o Fasor guarda, em fasor.db. Cada alteração é uma transação: ou vale inteira, ou nada muda.
// Os métodos lançam std::runtime_error. Usar em uma thread só.
class Store {
public:
    // dir é a pasta do programa. Se o banco ainda não existe, importa o fasor.yaml e os CSVs de
    // consumo/ das versões até a 0.3, sem alterá-los.
    explicit Store(const std::filesystem::path& dir);

    std::vector<StoredMeter> meters(); // sem os excluídos
    // Um medidor excluído com o mesmo nome volta, com o histórico dele.
    int insertMeter(const MeterConfig& config);
    void updateMeter(int id, const MeterConfig& config);
    void removeMeter(int id); // só marca: o histórico fica guardado

    ConsumptionLog log(int id);
    // Devolvem o histórico já alterado. A versão anterior de cada leitura vai para closingChanges.
    ConsumptionLog putClosing(int id, const Closing& closing);
    ConsumptionLog eraseClosing(int id, int readingId);
    std::vector<ClosingChange> closingChanges(int readingId); // da mais nova para a mais antiga

    // Guarda o que foi baixado da memória de massa, no lugar do que já houver dos mesmos intervalos.
    void putMemory(int id, const std::vector<MemoryInterval>& intervals);

    // O que o usuário precisa saber sobre a abertura: importação, falha na cópia de segurança
    const std::vector<std::string>& notices() const { return m_notices; }

private:
    void importLegacy();
    void backUp();
    void copyTo(const std::filesystem::path& file);
    int readingIdFor(int id, const Closing& closing);
    void writeLog(int id, const ConsumptionLog& before, const ConsumptionLog& after);

    std::filesystem::path m_dir;
    Database m_db;
    std::vector<std::string> m_notices;
};

} // namespace fasor
