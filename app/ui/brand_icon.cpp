#include "ui/brand_icon.h"

namespace openoffice {
QIcon brandIcon()
{
    QIcon icon;
    for (int size : {32, 64, 128, 256})
        icon.addFile(QStringLiteral(":/brand/openoffice-brand-%1.png").arg(size), QSize(size, size));
    return icon;
}
}
