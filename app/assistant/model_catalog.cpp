#include "model_catalog.h"

#include "ollama_client.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>

namespace openoffice {
namespace {

QSettings settings()
{
    return aiSettings();
}

} // namespace

QSettings aiSettings()
{
    // Tests keep their settings in a file of their own, never the person's.
    const QString file = qEnvironmentVariable("OPEN_OFFICE_SETTINGS_FILE");
    if (!file.isEmpty()) return QSettings(file, QSettings::IniFormat);
    return QSettings(QSettings::UserScope, QStringLiteral("Open Office Project"), QStringLiteral("Open Office"));
}

QString activeModelKey()
{
    const QString given = qEnvironmentVariable("OPEN_OFFICE_AI_ACTIVE");
    if (!given.isEmpty()) {
        if (given.startsWith(QStringLiteral("builtin:"))) return canonicalBuiltinModelId(given);
        if (findCatalogModel(given)) return QStringLiteral("builtin:") + canonicalBuiltinModelId(given);
        return given;
    }
    const QString backend = qEnvironmentVariable("OPEN_OFFICE_AI_BACKEND");
    if (backend == QStringLiteral("ollama")) return QStringLiteral("ollama:") + settings().value(QStringLiteral("ai/model")).toString();
    if (backend == QStringLiteral("builtin") || !qEnvironmentVariableIsEmpty("OPEN_OFFICE_AI_MODEL"))
        return QStringLiteral("builtin:") + chosenBuiltinModel();
    const QString saved = settings().value(QStringLiteral("ai/activeModel")).toString();
    if (!saved.isEmpty()) return saved.startsWith(QStringLiteral("builtin:")) ? canonicalBuiltinModelId(saved) : saved;
    // Before the model list: "use Ollama" meant answering with Ollama.
    return useOllama() ? QStringLiteral("ollama:") + settings().value(QStringLiteral("ai/model")).toString()
                       : QStringLiteral("builtin:") + chosenBuiltinModel();
}

void setActiveModelKey(const QString& key)
{
    settings().setValue(QStringLiteral("ai/activeModel"), key.startsWith(QStringLiteral("builtin:"))
        ? canonicalBuiltinModelId(key) : key);
}

const QList<CatalogModel>& supportedModels()
{
    static const QList<CatalogModel> models{
        {QStringLiteral("openoffice-qwen3-1.7b"), QStringLiteral("Open Office 专精 1.7B"), QStringLiteral(""),
         QStringLiteral("OpenOffice-Qwen3-1.7B-Q8_0.gguf"), 1.7, QStringLiteral("办公专精微调版：校对、排版与工具调用大幅强化，轻快省显存")},
        {QStringLiteral("openoffice-qwen3-4b"), QStringLiteral("Open Office 专精 4B"), QStringLiteral(""),
         QStringLiteral("OpenOffice-Qwen3-4B-Q4_K_M.gguf"), 2.3, QStringLiteral("办公专精微调版：长文写作、表格公式与演示规划全面均衡")},
        {QStringLiteral("openoffice-qwen3-8b"), QStringLiteral("Open Office 专精 8B"), QStringLiteral(""),
         QStringLiteral("OpenOffice-Qwen3-8B-Q4_K_M.gguf"), 4.7, QStringLiteral("办公专精微调版：复杂排版脚本、多轮审阅与深度创作旗舰")},
    };
    return models;
}

QString canonicalBuiltinModelId(const QString& id)
{
    const bool prefixed = id.startsWith(QStringLiteral("builtin:"));
    const QString bare = prefixed ? id.mid(8) : id;
    QString canonical = bare;
    if (bare == QStringLiteral("qwen3-1.7b")) canonical = QStringLiteral("openoffice-qwen3-1.7b");
    else if (bare == QStringLiteral("qwen3-4b")) canonical = QStringLiteral("openoffice-qwen3-4b");
    else if (bare == QStringLiteral("qwen3-8b")) canonical = QStringLiteral("openoffice-qwen3-8b");
    return prefixed ? QStringLiteral("builtin:") + canonical : canonical;
}

const CatalogModel* findCatalogModel(const QString& id)
{
    QString canonical = canonicalBuiltinModelId(id);
    if (canonical.startsWith(QStringLiteral("builtin:"))) canonical.remove(0, 8);
    for (const CatalogModel& model : supportedModels())
        if (model.id == canonical) return &model;
    return nullptr;
}

const CatalogModel& recommendedCatalogModel(qint64 memoryBytes, qint64 videoBytes)
{
    // Keep the existing hardware decision. The built-in catalog uses tuned IDs.
    const QString id = canonicalBuiltinModelId(
        recommendDownload(memoryBytes, videoBytes).name.replace(QLatin1Char(':'), QLatin1Char('-')));
    const CatalogModel* model = findCatalogModel(id);
    return model ? *model : supportedModels().at(1);
}

LocalModel asLocalModel(const CatalogModel& model)
{
    LocalModel local;
    local.name = model.id;
    local.bytes = static_cast<qint64>(model.gigabytes * (1LL << 30));
    local.family = QStringLiteral("qwen3");
    local.tools = true;
    local.thinking = true;
    return local;
}

QString modelFolder()
{
    // Development builds share one copy of the models instead of one per runtime folder.
    const QString configured = qEnvironmentVariable("OPEN_OFFICE_MODEL_DIR");
    if (!configured.isEmpty()) return QDir::cleanPath(configured);
    // Models live with the program, so moving the program (设置 → 迁移) moves them too.
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("models"));
}

QString modelFilePath(const CatalogModel& model)
{
    const QDir folder(modelFolder());
    const QString direct = folder.filePath(model.file);
    if (!model.repo.isEmpty() || QFileInfo(direct).isFile()) return direct;
    for (const auto& prefix : {QStringLiteral("finetuned/"), QStringLiteral("../finetuned/")}) {
        const QString path = QDir::cleanPath(folder.filePath(prefix + model.file));
        if (QFileInfo(path).isFile()) return path;
    }
    return direct;
}

bool modelInstalled(const CatalogModel& model)
{
    return QFileInfo(modelFilePath(model)).isFile(); // downloads finish under another name, then are renamed
}

QList<CatalogModel> installedModels()
{
    QList<CatalogModel> result;
    for (const CatalogModel& model : supportedModels())
        if (modelInstalled(model)) result.append(model);
    return result;
}

QString chosenBuiltinModel()
{
    // Tests pick the model without touching the person's settings.
    const QString configured = qEnvironmentVariable("OPEN_OFFICE_AI_MODEL");
    QString canonical = canonicalBuiltinModelId(
        configured.isEmpty() ? settings().value(QStringLiteral("ai/builtinModel")).toString() : configured);
    if (canonical.startsWith(QStringLiteral("builtin:"))) canonical.remove(0, 8);
    return canonical;
}

void setChosenBuiltinModel(const QString& id)
{
    QString canonical = canonicalBuiltinModelId(id);
    if (canonical.startsWith(QStringLiteral("builtin:"))) canonical.remove(0, 8);
    settings().setValue(QStringLiteral("ai/builtinModel"), canonical);
}

bool useOllama()
{
    if (qEnvironmentVariable("OPEN_OFFICE_AI_ACTIVE").startsWith(QStringLiteral("ollama:"))) return true;
    const QString backend = qEnvironmentVariable("OPEN_OFFICE_AI_BACKEND");
    if (backend == QStringLiteral("ollama")) return true;
    if (backend == QStringLiteral("builtin")) return false;
    return settings().value(QStringLiteral("ai/useOllama"), false).toBool();
}

void setUseOllama(bool use)
{
    settings().setValue(QStringLiteral("ai/useOllama"), use);
}

} // namespace openoffice
