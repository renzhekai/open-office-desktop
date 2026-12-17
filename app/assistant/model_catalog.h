#pragma once

#include "assistant/chat_client.h"

#include <QList>
#include <QSettings>
#include <QString>

namespace openoffice {

// The built-in engine supports official downloads and offline Open Office GGUFs.
struct CatalogModel {
    QString id;         // "qwen3-4b"
    QString title;      // "Qwen3 4B"
    QString repo;       // ModelScope repository, empty for offline models
    QString file;       // "Qwen3-4B-Q4_K_M.gguf"
    double gigabytes;   // download size, for people
    QString note;       // what it is good for, in a few words
};

const QList<CatalogModel>& supportedModels();
// Converts legacy built-in IDs to the current Open Office tuned IDs. A
// "builtin:" prefix is preserved when present.
QString canonicalBuiltinModelId(const QString& id);
const CatalogModel* findCatalogModel(const QString& id);
// The catalog model a computer like this one should use (see recommendDownload).
const CatalogModel& recommendedCatalogModel(qint64 memoryBytes, qint64 videoBytes);
// As a model the assistant can choose: Qwen3 calls tools and can reason.
LocalModel asLocalModel(const CatalogModel& model);

// Where models live: the "models" folder next to the program (fixed; the
// whole program can be moved instead). OPEN_OFFICE_MODEL_DIR overrides it for
// development builds and tests.
QString modelFolder();
QString modelFilePath(const CatalogModel& model);
bool modelInstalled(const CatalogModel& model);
QList<CatalogModel> installedModels();

// The program's settings (the person's account); OPEN_OFFICE_SETTINGS_FILE puts them in
// an INI file instead, for tests.
QSettings aiSettings();

// Which model answers, from the model list: "builtin:openoffice-qwen3-4b", "ollama:qwen3:8b" or
// "cloud:<provider id>/<model>". Tests may set OPEN_OFFICE_AI_ACTIVE (or the older
// OPEN_OFFICE_AI_BACKEND=builtin|ollama).
QString activeModelKey();
void setActiveModelKey(const QString& key);

// The model the person chose to use; empty: the best installed one.
QString chosenBuiltinModel();
void setChosenBuiltinModel(const QString& id);
// Ollama is optional: used only when chosen in the AI settings
// (OPEN_OFFICE_AI_BACKEND=ollama|builtin overrides, for tests).
bool useOllama();
void setUseOllama(bool use);

} // namespace openoffice
