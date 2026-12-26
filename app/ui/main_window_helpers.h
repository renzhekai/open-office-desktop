#pragma once

// Shared by the main_window*.cpp files only.

#include "engine/office_engine.h"

#include <QString>

namespace openoffice {

extern const QString draftWarningPrefix;
QString kindName(DocumentKind kind);
QString extensionFor(DocumentKind kind);
bool sameFile(const QString& first, const QString& second);
QString draftWarning(const QString& draft, const QString& material);
QString usableDraft(const QString& text);

} // namespace openoffice
