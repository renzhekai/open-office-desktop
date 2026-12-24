#include "office_engine.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUuid>
#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>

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

bool ensureXlsxReservedFills(const QString& path)
{
    if (!path.endsWith(QStringLiteral(".xlsx"), Qt::CaseInsensitive) || !QFileInfo::exists(path))
        return false;
    QZipReader reader(path);
    if (!reader.isReadable()) return false;
    const QString stylesEntry = QStringLiteral("xl/styles.xml");
    const QByteArray stylesRaw = reader.fileData(stylesEntry);
    if (stylesRaw.isEmpty()) return false;

    QString xml = QString::fromUtf8(stylesRaw);
    static const QRegularExpression fillsBlockRx(QStringLiteral("<fills\\b[^>]*>([\\s\\S]*?)</fills>"));
    const auto blockMatch = fillsBlockRx.match(xml);
    if (!blockMatch.hasMatch()) return false;

    static const QRegularExpression fillItemRx(QStringLiteral("<fill\\b[^>]*>[\\s\\S]*?</fill>"));
    QStringList fills;
    for (auto it = fillItemRx.globalMatch(blockMatch.captured(1)); it.hasNext();)
        fills << it.next().captured(0);
    if (fills.isEmpty()) return false;

    const bool firstIsNone = fills.at(0).contains(QStringLiteral("patternType=\"none\""), Qt::CaseInsensitive)
        || fills.at(0).contains(QStringLiteral("patternType='none'"), Qt::CaseInsensitive);
    const bool secondIsGray = fills.size() >= 2
        && (fills.at(1).contains(QStringLiteral("patternType=\"gray125\""), Qt::CaseInsensitive)
            || fills.at(1).contains(QStringLiteral("patternType='gray125'"), Qt::CaseInsensitive));
    if (firstIsNone && secondIsGray) return false; // 已符合 ECMA-376 保留填充规范

    const QString noneFill = QStringLiteral("<fill><patternFill patternType=\"none\"/></fill>");
    const QString grayFill = QStringLiteral("<fill><patternFill patternType=\"gray125\"/></fill>");
    int shiftFrom = 1;
    int shiftBy = 0;
    if (!firstIsNone) {
        fills.prepend(grayFill);
        fills.prepend(noneFill);
        shiftFrom = 0;
        shiftBy = 2;
    } else if (fills.size() == 1) {
        fills.append(grayFill);
        shiftBy = 0;
    } else {
        fills.insert(1, grayFill);
        shiftFrom = 1;
        shiftBy = 1;
    }

    const QString rebuiltFills = QStringLiteral("<fills count=\"%1\">%2</fills>").arg(fills.size()).arg(fills.join(QString()));
    xml.replace(blockMatch.capturedStart(), blockMatch.capturedLength(), rebuiltFills);

    if (shiftBy > 0) {
        const auto shiftSection = [&](const QRegularExpression& sectionRx) {
            const auto sm = sectionRx.match(xml);
            if (!sm.hasMatch()) return;
            QString sec = sm.captured(0);
            static const QRegularExpression fillIdRx(QStringLiteral("fillId=\"(\\d+)\""));
            QString updated;
            qsizetype pos = 0;
            for (auto it = fillIdRx.globalMatch(sec); it.hasNext();) {
                const auto m = it.next();
                updated += sec.mid(pos, m.capturedStart() - pos);
                const int id = m.captured(1).toInt();
                const int nextId = id >= shiftFrom ? id + shiftBy : id;
                updated += QStringLiteral("fillId=\"%1\"").arg(nextId);
                pos = m.capturedEnd();
            }
            updated += sec.mid(pos);
            xml.replace(sm.capturedStart(), sm.capturedLength(), updated);
        };
        shiftSection(QRegularExpression(QStringLiteral("<cellXfs\\b[^>]*>[\\s\\S]*?</cellXfs>")));
        shiftSection(QRegularExpression(QStringLiteral("<cellStyleXfs\\b[^>]*>[\\s\\S]*?</cellStyleXfs>")));
    }

    const QList<QZipReader::FileInfo> entries = reader.fileInfoList();
    QList<QPair<QString, QByteArray>> contents;
    contents.reserve(entries.size());
    for (const auto& info : entries) {
        if (info.isDir) continue;
        contents.append({info.filePath, info.filePath == stylesEntry ? xml.toUtf8() : reader.fileData(info.filePath)});
    }
    reader.close();

    const QString tempPath = path + QStringLiteral(".fills.tmp");
    QFile::remove(tempPath);
    {
        QZipWriter writer(tempPath);
        if (writer.status() != QZipWriter::NoError) {
            QFile::remove(tempPath);
            return false;
        }
        writer.setCompressionPolicy(QZipWriter::AutoCompress);
        for (const auto& entry : contents)
            writer.addFile(entry.first, entry.second);
        writer.close();
        if (writer.status() != QZipWriter::NoError) {
            QFile::remove(tempPath);
            return false;
        }
    }
    QFile target(path);
    if (target.exists() && !target.remove()) {
        QFile::remove(tempPath);
        return false;
    }
    if (!QFile::rename(tempPath, path)) {
        QFile::remove(tempPath);
        return false;
    }
    return true;
}

QString stageXlsxWithReservedFills(const QString& sourcePath, const QString& stagingDir)
{
    if (!sourcePath.endsWith(QStringLiteral(".xlsx"), Qt::CaseInsensitive) || !QFileInfo::exists(sourcePath)
        || stagingDir.isEmpty())
        return {};
    QZipReader reader(sourcePath);
    if (!reader.isReadable()) return {};
    const QString stylesEntry = QStringLiteral("xl/styles.xml");
    const QByteArray stylesRaw = reader.fileData(stylesEntry);
    if (!stylesRaw.isEmpty()) {
        const QString xml = QString::fromUtf8(stylesRaw);
        static const QRegularExpression fillsBlockRx(QStringLiteral("<fills\\b[^>]*>([\\s\\S]*?)</fills>"));
        const auto blockMatch = fillsBlockRx.match(xml);
        if (blockMatch.hasMatch()) {
            static const QRegularExpression fillItemRx(QStringLiteral("<fill\\b[^>]*>[\\s\\S]*?</fill>"));
            QStringList fills;
            for (auto it = fillItemRx.globalMatch(blockMatch.captured(1)); it.hasNext() && fills.size() < 2;)
                fills << it.next().captured(0);
            const bool firstNone = !fills.isEmpty()
                && (fills.at(0).contains(QStringLiteral("patternType=\"none\""), Qt::CaseInsensitive)
                    || fills.at(0).contains(QStringLiteral("patternType='none'"), Qt::CaseInsensitive));
            const bool secondGray = fills.size() >= 2
                && (fills.at(1).contains(QStringLiteral("patternType=\"gray125\""), Qt::CaseInsensitive)
                    || fills.at(1).contains(QStringLiteral("patternType='gray125'"), Qt::CaseInsensitive));
            if (firstNone && secondGray) return {}; // 已合规，直接打开原文件
        }
    }

    QDir dir(stagingDir);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) return {};
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString stagedPath = dir.filePath(id + QLatin1Char('-') + QFileInfo(sourcePath).fileName());
    QFile::remove(stagedPath);

    if (!stylesRaw.isEmpty()) {
        reader.close();
        if (!QFile::copy(sourcePath, stagedPath)) return {};
        if (!ensureXlsxReservedFills(stagedPath)) {
            QFile::remove(stagedPath);
            return {};
        }
        return stagedPath;
    }

    // 原文件缺少 xl/styles.xml（常见于脚本生成的简化表格）：补写最小合规样式表及关系项。
    const QList<QZipReader::FileInfo> entries = reader.fileInfoList();
    QList<QPair<QString, QByteArray>> contents;
    contents.reserve(entries.size() + 1);
    bool hasRels = false;
    for (const auto& info : entries) {
        if (info.isDir) continue;
        QByteArray data = reader.fileData(info.filePath);
        if (info.filePath == QStringLiteral("[Content_Types].xml")) {
            if (!data.contains("/xl/styles.xml")) {
                const QByteArray overrideTag =
                    "<Override PartName=\"/xl/styles.xml\" "
                    "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>";
                const qsizetype pos = data.lastIndexOf("</Types>");
                if (pos >= 0) data.insert(pos, overrideTag);
            }
        } else if (info.filePath == QStringLiteral("xl/_rels/workbook.xml.rels")) {
            hasRels = true;
            if (!data.contains("relationships/styles")) {
                QByteArray relId = "rIdOpenOfficeStyles";
                int suffix = 1;
                while (data.contains(relId)) relId = "rIdOpenOfficeStyles" + QByteArray::number(suffix++);
                const QByteArray relTag =
                    "<Relationship Id=\"" + relId
                    + "\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" "
                      "Target=\"styles.xml\"/>";
                const qsizetype pos = data.lastIndexOf("</Relationships>");
                if (pos >= 0) data.insert(pos, relTag);
            }
        }
        contents.append({info.filePath, data});
    }
    reader.close();

    if (!hasRels) {
        contents.append({QStringLiteral("xl/_rels/workbook.xml.rels"),
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
            "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
            "<Relationship Id=\"rIdOpenOfficeStyles\" "
            "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" "
            "Target=\"styles.xml\"/>"
            "</Relationships>"});
    }
    contents.append({stylesEntry,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
        "<fonts count=\"1\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts>"
        "<fills count=\"2\">"
        "<fill><patternFill patternType=\"none\"/></fill>"
        "<fill><patternFill patternType=\"gray125\"/></fill>"
        "</fills>"
        "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
        "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
        "<cellXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/></cellXfs>"
        "</styleSheet>"});

    {
        QZipWriter writer(stagedPath);
        if (writer.status() != QZipWriter::NoError) {
            QFile::remove(stagedPath);
            return {};
        }
        writer.setCompressionPolicy(QZipWriter::AutoCompress);
        for (const auto& entry : contents)
            writer.addFile(entry.first, entry.second);
        writer.close();
        if (writer.status() != QZipWriter::NoError) {
            QFile::remove(stagedPath);
            return {};
        }
    }
    return stagedPath;
}

} // namespace openoffice
