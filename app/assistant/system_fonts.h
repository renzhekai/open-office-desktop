#pragma once

#include <QStringList>

namespace openoffice {

struct FontResolution {
    bool installed = false;
    QString canonicalFamily;
    QString displayName;
    QStringList suggestions;
};

FontResolution resolveSystemFont(const QString& requested);

} // namespace openoffice
