#pragma once
#include <QFileInfo>
#include <QTemporaryFile>
#include <QSaveFile>

namespace openoffice {
// 先在目标目录写完，避免跨卷移动和“检查后被抢先创建”的覆盖风险。
inline bool publishFile(const QString& source, const QString& target, bool overwrite)
{
    QFile input(source);
    if (!input.open(QIODevice::ReadOnly)) return false;
    QTemporaryFile fresh(QFileInfo(target).absolutePath() + "/.openoffice-XXXXXX");
    QSaveFile replace(target);
    if (overwrite ? !replace.open(QIODevice::WriteOnly) : !fresh.open()) return false;
    QFileDevice& output = overwrite ? static_cast<QFileDevice&>(replace) : static_cast<QFileDevice&>(fresh);
    QByteArray block(1024*1024, Qt::Uninitialized);
    for (;;) {
        auto n = input.read(block.data(), block.size());
        if (n == 0) break;
        if (n < 0 || output.write(block.constData(),n) != n) return false;
    }
    if (overwrite) return replace.commit();
    if (!fresh.flush() || !fresh.rename(target)) return false;
    fresh.setAutoRemove(false);
    return true;
}
}
