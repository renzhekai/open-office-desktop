#include "core/xlsx_package.h"

#include "core/file_io.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>
#include <QUuid>
#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>

#include <optional>

namespace openoffice {
namespace {

const QString kStyles = QStringLiteral("xl/styles.xml");
using Entries = QList<QPair<QString, QByteArray>>;

struct Fills {
    qsizetype start = 0;
    qsizetype length = 0;
    QStringList items;
};

std::optional<Fills> fillsOf(const QString& styles)
{
    static const QRegularExpression block(QStringLiteral("<fills\\b[^>]*>([\\s\\S]*?)</fills>"));
    static const QRegularExpression item(QStringLiteral("<fill\\b[^>]*/>|<fill\\b[^>]*>[\\s\\S]*?</fill>"));
    const auto match = block.match(styles);
    if (!match.hasMatch()) return std::nullopt;
    Fills fills{match.capturedStart(), match.capturedLength(), {}};
    for (auto it = item.globalMatch(match.captured(1)); it.hasNext();) fills.items << it.next().captured(0);
    if (fills.items.isEmpty()) return std::nullopt;
    return fills;
}

// The pattern of a fill; a patternFill that names none has the pattern "none" (the default in
// ECMA-376, and what openpyxl and pandas write). Empty for gradients.
QString patternOf(const QString& fill)
{
    static const QRegularExpression type(QStringLiteral("patternType\\s*=\\s*[\"']([^\"']*)"));
    if (fill.contains(QStringLiteral("gradientFill"))) return {};
    const auto match = type.match(fill);
    return match.hasMatch() ? match.captured(1).toLower() : QStringLiteral("none");
}

bool reserved(const Fills& fills)
{
    return fills.items.size() >= 2 && patternOf(fills.items[0]) == QLatin1String("none")
        && patternOf(fills.items[1]) == QLatin1String("gray125");
}

// The style sheet with both reserved fills in front, and every fillId moved along.
QString withReservedFills(QString xml, Fills fills)
{
    const QString gray = QStringLiteral("<fill><patternFill patternType=\"gray125\"/></fill>");
    int shiftFrom = 1, shiftBy = 1;
    if (patternOf(fills.items[0]) != QLatin1String("none")) {
        fills.items.prepend(gray);
        fills.items.prepend(QStringLiteral("<fill><patternFill patternType=\"none\"/></fill>"));
        shiftFrom = 0;
        shiftBy = 2;
    } else if (fills.items.size() == 1) {
        fills.items.append(gray);
        shiftBy = 0;
    } else {
        fills.items.insert(1, gray);
    }
    xml.replace(fills.start, fills.length,
                QStringLiteral("<fills count=\"%1\">%2</fills>").arg(fills.items.size()).arg(fills.items.join(QString())));
    if (!shiftBy) return xml;
    for (const QString& section : {QStringLiteral("cellXfs"), QStringLiteral("cellStyleXfs")}) {
        const QRegularExpression block(QStringLiteral("<%1\\b[^>]*>[\\s\\S]*?</%1>").arg(section));
        const auto found = block.match(xml);
        if (!found.hasMatch()) continue;
        static const QRegularExpression fillId(QStringLiteral("fillId=\"(\\d+)\""));
        const QString old = found.captured(0);
        QString updated;
        qsizetype from = 0;
        for (auto it = fillId.globalMatch(old); it.hasNext();) {
            const auto match = it.next();
            const int id = match.captured(1).toInt();
            updated += old.mid(from, match.capturedStart() - from)
                + QStringLiteral("fillId=\"%1\"").arg(id >= shiftFrom ? id + shiftBy : id);
            from = match.capturedEnd();
        }
        xml.replace(found.capturedStart(), found.capturedLength(), updated + old.mid(from));
    }
    return xml;
}

// Every file of the package; nothing when one of them cannot be read back completely.
std::optional<Entries> readEntries(QZipReader& reader)
{
    Entries entries;
    for (const auto& info : reader.fileInfoList()) {
        if (info.isDir) continue;
        const QByteArray data = reader.fileData(info.filePath);
        if (data.size() != info.size) return std::nullopt;
        entries.append({info.filePath, data});
    }
    return entries;
}

bool writePackage(const Entries& entries, const QString& path)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    QZipWriter writer(&buffer);
    writer.setCompressionPolicy(QZipWriter::AutoCompress);
    for (const auto& entry : entries) writer.addFile(entry.first, entry.second);
    writer.close();
    return writer.status() == QZipWriter::NoError && publishBytes(bytes, path);
}

bool isWorkbook(const QString& path)
{
    return path.endsWith(QStringLiteral(".xlsx"), Qt::CaseInsensitive) && QFileInfo::exists(path);
}

// 缺少 xl/styles.xml（常见于脚本生成的简化表格）：补写最小合规样式表及关系项。
void addStyleSheet(Entries& entries)
{
    const QString relations = QStringLiteral("xl/_rels/workbook.xml.rels");
    const QByteArray relationType = "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" "
                                    "Target=\"styles.xml\"/>";
    const QByteArray head = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>";
    const auto insertBefore = [](QByteArray& data, const char* end, const QByteArray& text) {
        const qsizetype position = data.lastIndexOf(end);
        if (position >= 0) data.insert(position, text);
    };
    bool hasRelations = false;
    for (auto& [name, data] : entries) {
        if (name == QStringLiteral("[Content_Types].xml") && !data.contains("/xl/styles.xml")) {
            insertBefore(data, "</Types>", "<Override PartName=\"/xl/styles.xml\" "
                "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>");
        } else if (name == relations) {
            hasRelations = true;
            if (data.contains("relationships/styles")) continue;
            QByteArray id = "rIdOpenOfficeStyles";
            for (int suffix = 1; data.contains(id); ++suffix) id = "rIdOpenOfficeStyles" + QByteArray::number(suffix);
            insertBefore(data, "</Relationships>", "<Relationship Id=\"" + id + "\" " + relationType);
        }
    }
    if (!hasRelations)
        entries.append({relations, head + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
            "<Relationship Id=\"rIdOpenOfficeStyles\" " + relationType + "</Relationships>"});
    entries.append({kStyles, head + "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
        "<fonts count=\"1\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts>"
        "<fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill>"
        "<fill><patternFill patternType=\"gray125\"/></fill></fills>"
        "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
        "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
        "<cellXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/></cellXfs>"
        "</styleSheet>"});
}

} // namespace

FillRepair ensureXlsxReservedFills(const QString& path)
{
    if (!isWorkbook(path)) return FillRepair::NotNeeded;
    std::optional<Entries> entries;
    QString styles;
    std::optional<Fills> fills;
    {
        QZipReader reader(path); // Closed before the file is replaced.
        if (!reader.isReadable()) return FillRepair::NotNeeded;
        styles = QString::fromUtf8(reader.fileData(kStyles));
        fills = fillsOf(styles);
        if (!fills || reserved(*fills)) return FillRepair::NotNeeded;
        entries = readEntries(reader);
    }
    if (!entries) return FillRepair::Failed;
    for (auto& [name, data] : *entries)
        if (name == kStyles) data = withReservedFills(styles, *fills).toUtf8();
    return writePackage(*entries, path) ? FillRepair::Repaired : FillRepair::Failed;
}

QString stageXlsxWithReservedFills(const QString& sourcePath, const QString& stagingDir)
{
    if (!isWorkbook(sourcePath) || stagingDir.isEmpty()) return {};
    std::optional<Entries> entries;
    {
        QZipReader reader(sourcePath);
        if (!reader.isReadable()) return {};
        const QByteArray raw = reader.fileData(kStyles);
        const QString styles = QString::fromUtf8(raw);
        const auto fills = fillsOf(styles);
        if (!raw.isEmpty() && (!fills || reserved(*fills))) return {}; // 已合规或无从判断，直接打开原文件
        entries = readEntries(reader);
        if (!entries) return {};
        if (raw.isEmpty()) addStyleSheet(*entries);
        else
            for (auto& [name, data] : *entries)
                if (name == kStyles) data = withReservedFills(styles, *fills).toUtf8();
    }
    const QDir folder(stagingDir);
    if (!folder.mkpath(QStringLiteral("."))) return {};
    const QString staged = folder.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + QLatin1Char('-')
                                           + QFileInfo(sourcePath).fileName());
    return writePackage(*entries, staged) ? staged : QString();
}

} // namespace openoffice
