#pragma once

#include <QString>

// Safe file handling every module shares. Depends on Qt Core only.
namespace openoffice {

// 先在目标目录写完，再一步换上：中途失败时原文件保持原样，也避免跨卷移动和
// “检查后被抢先创建”的覆盖风险。overwrite 为 false 时，目标已存在就失败。
bool publishFile(const QString& source, const QString& target, bool overwrite);
bool publishBytes(const QByteArray& bytes, const QString& target);

// Another program (Word, Excel, a sync client…) holds the file so that it cannot be written now.
// A read-only file is not "in use".
bool fileInUse(const QString& path);

// Keeps a log from growing without end: past the limit it becomes <name>.1, the one before <name>.2.
void rotateLog(const QString& path, qint64 limit = 5 * 1024 * 1024);

} // namespace openoffice
