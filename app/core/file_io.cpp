#include "core/file_io.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QThread>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace openoffice {

bool publishFile(const QString& source, const QString& target, bool overwrite)
{
    QFile input(source);
    if (!input.open(QIODevice::ReadOnly)) return false;
    QTemporaryFile fresh(QFileInfo(target).absolutePath() + "/.openoffice-XXXXXX");
    QSaveFile replace(target);
    if (overwrite ? !replace.open(QIODevice::WriteOnly) : !fresh.open()) return false;
    QFileDevice& output = overwrite ? static_cast<QFileDevice&>(replace) : static_cast<QFileDevice&>(fresh);
    QByteArray block(1024 * 1024, Qt::Uninitialized);
    for (;;) {
        const auto n = input.read(block.data(), block.size());
        if (n == 0) break;
        if (n < 0 || output.write(block.constData(), n) != n) return false;
    }
    if (overwrite) return replace.commit();
    if (!fresh.flush() || !fresh.rename(target)) return false;
    fresh.setAutoRemove(false);
    return true;
}

bool publishBytes(const QByteArray& bytes, const QString& target)
{
    QSaveFile file(target);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

bool fileInUse(const QString& path)
{
#ifdef Q_OS_WIN
    const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
    // A virus scanner or the indexer lets go within moments; a program with the file open does not.
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (attempt) QThread::msleep(80);
        const HANDLE file = CreateFileW(native.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file);
            return false;
        }
        const DWORD error = GetLastError();
        if (error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION) return false;
    }
    return true;
#else
    Q_UNUSED(path);
    return false;
#endif
}

void rotateLog(const QString& path, qint64 limit)
{
    if (QFileInfo(path).size() <= limit) return;
    QFile::remove(path + QStringLiteral(".2"));
    QFile::rename(path + QStringLiteral(".1"), path + QStringLiteral(".2"));
    QFile::rename(path, path + QStringLiteral(".1"));
}

} // namespace openoffice
