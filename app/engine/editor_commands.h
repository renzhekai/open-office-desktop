#pragma once

#include "office_engine.h"

#include <QJsonObject>
#include <QString>

// What the editor page is asked to run for each editor command, and how its answers read.
// Nothing here needs the ONLYOFFICE SDK: the scripts are the .js files in app/engine/scripts,
// so commands can be checked without starting an editor.
namespace openoffice::editor_commands {

// The commands that fit the open document: those written for its editor, and undo/redo.
bool fitsKind(const QString& name, DocumentKind kind);

// The complete script of one command. Empty when the arguments name a style that does not exist.
QString script(quint64 id, const QString& name, const QJsonObject& arguments);

// The sentence shown for an answer from the editor.
QString message(const QString& code, const QJsonObject& value, const QString& detail);

// The editor's light or dark look (display only).
QString appearanceScript(bool dark);

// 创作手感 (writing_feel.js). install: the whole file, which sets itself up once per view;
// otherwise only the switches, for a view that already has it.
QString writingFeelScript(const WritingFeel& feel, bool dark, bool install);

// One file of app/engine/scripts without its leading comment, for example "sheet/read".
QString scriptFile(const QString& name);

} // namespace openoffice::editor_commands
