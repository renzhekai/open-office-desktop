#include "office_engine.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

namespace openoffice {

OfficeEngine::OfficeEngine(QObject* parent)
    : QObject(parent)
{
    qRegisterMetaType<openoffice::DocumentKind>("openoffice::DocumentKind");
    qRegisterMetaType<openoffice::EngineOperation>("openoffice::EngineOperation");
    qRegisterMetaType<openoffice::EngineResult>("openoffice::EngineResult");
    qRegisterMetaType<openoffice::EditorAction>("openoffice::EditorAction");
}

EngineResult OfficeEngine::requestClose(quint64 requestId, bool discardChanges)
{
    Q_UNUSED(requestId);
    Q_UNUSED(discardChanges);
    return {false, QStringLiteral("unsupported"), QStringLiteral("当前编辑引擎不支持异步关闭。")};
}

EngineResult OfficeEngine::requestEditorCommand(quint64 requestId, const QString& name,
                                               const QJsonObject& arguments)
{
    Q_UNUSED(requestId);
    Q_UNUSED(name);
    Q_UNUSED(arguments);
    return {false, QStringLiteral("unsupported"), QStringLiteral("当前编辑引擎不支持编辑器命令。")};
}

DocumentKind classifyDocument(const QString& path)
{
    const QFileInfo file(path);
    if (!file.exists() || !file.isFile() || !file.isReadable()) {
        return DocumentKind::Unknown;
    }
    return classifyFileName(path);
}

DocumentKind classifyFileName(const QString& path)
{
    const QString extension = QFileInfo(path).suffix().toLower();
    if (extension == QStringLiteral("docx")) {
        return DocumentKind::Text;
    }
    if (extension == QStringLiteral("xlsx")) {
        return DocumentKind::Spreadsheet;
    }
    if (extension == QStringLiteral("pptx")) {
        return DocumentKind::Presentation;
    }
    if (extension == QStringLiteral("pdf")) {
        return DocumentKind::Pdf;
    }
    return DocumentKind::Unknown;
}

QString recoveryFolder(const QString& profile)
{
    constexpr int longest = 100; // Charts were intact up to 110 characters, damaged from 116.
    const QString usual = QDir(profile).filePath(QStringLiteral("data/recover"));
    if (QDir::toNativeSeparators(profile).size() <= longest) return usual;
    const QString local = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QByteArray key = QCryptographicHash::hash(QDir::cleanPath(profile).toLower().toUtf8(), QCryptographicHash::Sha1);
    // The editor also keeps files next to this folder (recents.xml), so each profile gets its own parent.
    const QString folder = QDir(local).filePath(QStringLiteral("OpenOffice/r/%1/d").arg(QString::fromLatin1(key.toHex().left(8))));
    return folder.size() < usual.size() ? folder : usual;
}

QList<QPair<int, int>> parsePageRanges(const QString& text, int pageCount)
{
    QList<QPair<int, int>> ranges;
    static const QRegularExpression part(QStringLiteral(R"(^\s*(\d{1,6})\s*(?:-\s*(\d{1,6})\s*)?$)"));
    for (const QString& item : text.split(QLatin1Char(','))) {
        const QRegularExpressionMatch match = part.match(item);
        if (!match.hasMatch()) return {};
        int from = match.captured(1).toInt();
        int to = match.captured(2).isEmpty() ? from : match.captured(2).toInt();
        if (to < from) std::swap(from, to);
        from = qMax(from, 1);
        to = qMin(to, pageCount);
        if (from <= to) ranges.append({from, to});
    }
    return ranges;
}

} // namespace openoffice
