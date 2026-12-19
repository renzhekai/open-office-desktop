#include "hardware_limits.h"
#include "native_backend.h"
#include <qexternalmessageloop.h>
#include <QPixmapCache>
#include <functional>
#include "assistant/assistant_commands.h"
#include "assistant/document_style.h"

#include <qascapplicationmanager.h>
#include <qascprinter.h>
#include <qcefview.h>
#include <OfficeFileFormats.h>

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QBuffer>
#include <QXmlStreamReader>
#include <QGuiApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QPageSize>
#include <QPointer>
#include <QPrinterInfo>
#include <QSet>
#include <QStackedLayout>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>
#include <mutex>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#include <winspool.h>
#endif

// Native declarations/flows are from desktop-sdk ae6cf2a039355183c512fc314f7a9bd1a05a6a11.
// Upstream ONLYOFFICE/Ascensio notices and engine resources remain their own.
// This host does not implement document conversion or substitute file copying.
namespace openoffice {
namespace {
using namespace NSEditorApi;

EngineResult refused(const char* code, const QString& message)
{
    return {false, QString::fromLatin1(code), message};
}

EngineResult unavailable()
{
    return refused("engine_unavailable", QStringLiteral("ONLYOFFICE 原生引擎尚未就绪，本次操作未执行。"));
}

QString canonicalFile(const QString& path)
{
    const QFileInfo file(path);
    const QString canonical = file.canonicalFilePath();
    return canonical.isEmpty() ? QString() : QDir::cleanPath(canonical);
}

bool samePath(const QString& first, const QString& second)
{
    return !first.isEmpty() && !second.isEmpty()
        && QDir::cleanPath(first).compare(QDir::cleanPath(second), Qt::CaseInsensitive) == 0;
}

// A save destination may not exist yet: resolve its folder, never create it.
QString saveTarget(const QString& path)
{
    if (path.isEmpty() || !QDir::isAbsolutePath(path)) return {};
    const QFileInfo file(QDir::cleanPath(path));
    if (file.exists()) return file.isFile() ? canonicalFile(file.filePath()) : QString();
    const QString folder = QFileInfo(file.absolutePath()).canonicalFilePath();
    if (folder.isEmpty() || file.fileName().isEmpty()) return {};
    return QDir::cleanPath(QDir(folder).filePath(file.fileName()));
}

// The editable OOXML format the native converter writes for a kind; 0 when
// this host does not save that kind.
int editableFormat(DocumentKind kind)
{
    switch (kind) {
    case DocumentKind::Text: return AVS_OFFICESTUDIO_FILE_DOCUMENT_DOCX;
    case DocumentKind::Spreadsheet: return AVS_OFFICESTUDIO_FILE_SPREADSHEET_XLSX;
    case DocumentKind::Presentation: return AVS_OFFICESTUDIO_FILE_PRESENTATION_PPTX;
    default: return 0;
    }
}

// Formats the editor can export a copy to (its 导出 / 下载为 commands), as the extension
// the destination gets; empty for formats this host does not export.
QString exportExtension(int format)
{
    switch (format) {
    case AVS_OFFICESTUDIO_FILE_CROSSPLATFORM_PDF:
    case AVS_OFFICESTUDIO_FILE_CROSSPLATFORM_PDFA: return QStringLiteral("pdf");
    case AVS_OFFICESTUDIO_FILE_DOCUMENT_ODT: return QStringLiteral("odt");
    case AVS_OFFICESTUDIO_FILE_DOCUMENT_RTF: return QStringLiteral("rtf");
    case AVS_OFFICESTUDIO_FILE_DOCUMENT_TXT: return QStringLiteral("txt");
    case AVS_OFFICESTUDIO_FILE_SPREADSHEET_ODS: return QStringLiteral("ods");
    case AVS_OFFICESTUDIO_FILE_SPREADSHEET_CSV: return QStringLiteral("csv");
    case AVS_OFFICESTUDIO_FILE_PRESENTATION_ODP: return QStringLiteral("odp");
    default: return {};
    }
}

// Sets up the printer from the editor's print options (its print panel: pages,
// copies, paper, sides), as upstream desktop-apps cprintdata.cpp reads them.
void setUpPrinter(QPrinter& printer, const QString& optionsJson, int pageCount, int currentPage,
                  const QString& documentName)
{
    printer.setDocName(documentName);
    printer.setFromTo(1, pageCount);
    printer.setOutputFileName(QString()); // a printer, unless the window picks a file
    printer.setPrintRange(QPrinter::AllPages);
    const QJsonObject native = QJsonDocument::fromJson(optionsJson.toUtf8()).object()
        .value(QStringLiteral("nativeOptions")).toObject();
    if (native.value(QStringLiteral("quickPrint")).toBool()) return; // the printer's own defaults
    printer.setFullPage(true);
    const QString printerName = native.value(QStringLiteral("printer")).toString();
    if (!printerName.isEmpty() && !QPrinterInfo::printerInfo(printerName).isNull())
        printer.setPrinterName(printerName);
    printer.setColorMode(native.value(QStringLiteral("colorMode")).toBool(true) ? QPrinter::Color : QPrinter::GrayScale);
    const QString pages = native.value(QStringLiteral("pages")).toString();
    if (pages == QStringLiteral("current") && currentPage > 0) {
        printer.setPrintRange(QPrinter::CurrentPage);
    } else if (!pages.isEmpty() && pages != QStringLiteral("all")) {
        const QList<QPair<int, int>> ranges = parsePageRanges(pages, pageCount);
        if (!ranges.isEmpty()) {
            QPageRanges chosen;
            for (const auto& range : ranges) chosen.addRange(range.first, range.second);
            printer.setPrintRange(QPrinter::PageRange);
            printer.setPageRanges(chosen);
        }
    }
    const bool landscape = native.value(QStringLiteral("paperOrientation")).toString() == QStringLiteral("landscape");
    const QJsonObject paper = native.value(QStringLiteral("paperSize")).toObject();
    const double width = std::ceil(paper.value(QStringLiteral("w")).toDouble()); // millimetres
    const double height = std::ceil(paper.value(QStringLiteral("h")).toDouble());
    if (width > 0 && height > 0)
        printer.setPageSize(QPageSize(QSizeF(qMin(width, height), qMax(width, height)), QPageSize::Millimeter,
                                      QString(), QPageSize::FuzzyMatch));
    printer.setPageOrientation(landscape ? QPageLayout::Landscape : QPageLayout::Portrait);
    const int copies = native.value(QStringLiteral("copies")).toInt(1);
    if (copies > 1 && copies <= 999) printer.setCopyCount(copies);
    const QString sides = native.value(QStringLiteral("sides")).toString();
    if (sides == QStringLiteral("both-long")) printer.setDuplex(QPrinter::DuplexLongSide);
    else if (sides == QStringLiteral("both-short")) printer.setDuplex(QPrinter::DuplexShortSide);
    else if (sides == QStringLiteral("one")) printer.setDuplex(QPrinter::DuplexNone);
}

// Whether the person pressed the print panel's 系统对话框 button (not for quick print).
bool wantsSystemDialog(const QString& optionsJson)
{
    const QJsonObject native = QJsonDocument::fromJson(optionsJson.toUtf8()).object()
        .value(QStringLiteral("nativeOptions")).toObject();
    return native.value(QStringLiteral("usesystemdialog")).toBool() && !native.value(QStringLiteral("quickPrint")).toBool();
}

// The printers for the editor's print panel, as upstream desktop-apps cprintdata.cpp
// lists them: name, sides, colour and paper sizes in millimetres. Runs off the UI
// thread: a network printer can take seconds to answer.
QByteArray printersJson()
{
    QJsonArray printers;
    QString current;
#ifdef Q_OS_WIN
    DWORD needed = 0;
    DWORD returned = 0;
    EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, nullptr, 4, nullptr, 0, &needed, &returned);
    std::vector<BYTE> buffer(needed);
    if (needed && EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, nullptr, 4, buffer.data(), needed,
                                &needed, &returned)) {
        const auto* info = reinterpret_cast<const PRINTER_INFO_4W*>(buffer.data());
        constexpr int kPaperName = 64; // DC_PAPERNAMES: 64 characters a name
        for (DWORD i = 0; i < returned; ++i) {
            const wchar_t* name = info[i].pPrinterName;
            QJsonObject printer{
                {QStringLiteral("name"), QString::fromWCharArray(name)},
                {QStringLiteral("duplex_supported"), DeviceCapabilitiesW(name, nullptr, DC_DUPLEX, nullptr, nullptr) == 1},
                {QStringLiteral("color_supported"), DeviceCapabilitiesW(name, nullptr, DC_COLORDEVICE, nullptr, nullptr) == 1}};
            const int names = DeviceCapabilitiesW(name, nullptr, DC_PAPERNAMES, nullptr, nullptr);
            const int sizes = DeviceCapabilitiesW(name, nullptr, DC_PAPERSIZE, nullptr, nullptr);
            if (names > 0 && names == sizes && names <= 1024) {
                std::vector<wchar_t> paperNames(size_t(names) * kPaperName, L'\0');
                std::vector<POINT> paperSizes(static_cast<size_t>(sizes));
                if (DeviceCapabilitiesW(name, nullptr, DC_PAPERNAMES, paperNames.data(), nullptr) == names
                    && DeviceCapabilitiesW(name, nullptr, DC_PAPERSIZE, reinterpret_cast<LPWSTR>(paperSizes.data()), nullptr) == sizes) {
                    QJsonArray papers;
                    for (int j = 0; j < names; ++j) {
                        if (paperSizes[size_t(j)].x <= 0 || paperSizes[size_t(j)].y <= 0) continue;
                        const wchar_t* paper = paperNames.data() + size_t(j) * kPaperName;
                        papers.append(QJsonObject{{QStringLiteral("name"), QString::fromWCharArray(paper, int(wcsnlen(paper, kPaperName)))},
                                                  {QStringLiteral("width"), paperSizes[size_t(j)].x / 10.0},
                                                  {QStringLiteral("height"), paperSizes[size_t(j)].y / 10.0}});
                    }
                    printer.insert(QStringLiteral("paper_supported"), papers);
                }
            }
            printers.append(printer);
        }
    }
    DWORD length = 0;
    GetDefaultPrinterW(nullptr, &length);
    if (length > 0) {
        std::vector<wchar_t> name(length, L'\0');
        if (GetDefaultPrinterW(name.data(), &length)) current = QString::fromWCharArray(name.data());
    }
#endif
    if (current.isEmpty() && !printers.isEmpty())
        current = printers.first().toObject().value(QStringLiteral("name")).toString();
    return QJsonDocument(QJsonObject{{QStringLiteral("current_printer"), current}, {QStringLiteral("printers"), printers}})
        .toJson(QJsonDocument::Compact);
}

// The pages to print once the printer is set up (1-based, inclusive, inside the document).
QList<QPair<int, int>> pagesToPrint(const QPrinter& printer, int pageCount, int currentPage)
{
    switch (printer.printRange()) {
    case QPrinter::CurrentPage:
        if (currentPage > 0 && currentPage <= pageCount) return {{currentPage, currentPage}};
        return {};
    case QPrinter::PageRange: {
        QList<QPair<int, int>> ranges;
        for (const QPageRanges::Range& range : printer.pageRanges().toRangeList()) {
            const int from = qMax(range.from, 1), to = qMin(range.to, pageCount);
            if (from <= to) ranges.append({from, to});
        }
        return ranges;
    }
    default:
        return {{1, pageCount}};
    }
}

// The native editor for a kind, and the blank seed CreateLocalFile starts it from
// (converter/empty/<lang>/new.<ext>, chosen by the lang editor parameter).
AscEditorType editorType(DocumentKind kind)
{
    switch (kind) {
    case DocumentKind::Spreadsheet: return AscEditorType::etSpreadsheet;
    case DocumentKind::Presentation: return AscEditorType::etPresentation;
    default: return AscEditorType::etDocument;
    }
}

// The title becomes the new document's name in the native recovery folder and
// the editor header, so it must be a plain file name.
bool validTitle(const QString& title, DocumentKind kind)
{
    if (title.isEmpty() || title.size() > 120 || title.trimmed() != title) return false;
    for (const QChar character : title)
        if (character.unicode() < 0x20 || QStringLiteral("\\/:*?\"<>|").contains(character)) return false;
    return classifyFileName(title) == kind;
}

// Pure-ASCII JavaScript string literal: the script crosses std::string and CEF
// string conversions, so every non-ASCII code unit is written as \uXXXX.
QString jsString(const QString& text)
{
    QString literal(QLatin1Char('"'));
    for (const QChar character : text) {
        const ushort unit = character.unicode();
        if (unit == '"' || unit == '\\') {
            literal += QLatin1Char('\\');
            literal += character;
        } else if (unit >= 0x20 && unit < 0x7F) {
            literal += character;
        } else {
            literal += QStringLiteral("\\u%1").arg(unit, 4, 16, QLatin1Char('0'));
        }
    }
    return literal + QLatin1Char('"');
}

const QStringList& editorCommandNames()
{
    static const QStringList names{"document.convertChinese","document.insertFootnote", "document.insertEndnote", "document.insertImage", "slide.insertImage", "sheet.pivotSummary",QStringLiteral("text.insert"), QStringLiteral("selection.getText"),
                                   QStringLiteral("selection.replace"), QStringLiteral("document.getText"), "document.rawParagraphs",
                                   QStringLiteral("document.replaceText"), QStringLiteral("edit.undo"), "editor.runApi",
                                   QStringLiteral("edit.redo"), QStringLiteral("document.outline"),
                                   QStringLiteral("table.read"), QStringLiteral("table.setCell"),
                                   "document.cleanup", "document.addChart", "page.setup", "document.headerFooter", "document.insertBreak",
                                   "document.insertToc", "document.insertRule", "table.style",
                                   QStringLiteral("format.cells"), QStringLiteral("format.paragraphs"),
                                   QStringLiteral("format.text"), QStringLiteral("selection.select"),
                                   QStringLiteral("format.read"), QStringLiteral("format.selection"),
                                   "cells.cleanData", "sheet.combine", "cells.highlightDuplicates", QStringLiteral("sheet.read"), QStringLiteral("cells.set"), QStringLiteral("cells.format"),
                                   "cells.validate", QStringLiteral("cells.conditionalFormat"), QStringLiteral("cells.sort"), QStringLiteral("cells.filter"), QStringLiteral("cells.clearFilter"),
                                   QStringLiteral("cells.removeDuplicates"), QStringLiteral("chart.add"), QStringLiteral("sheet.add"),
                                   QStringLiteral("sheet.rename"), QStringLiteral("cells.fit"), QStringLiteral("sheet.printFit"), QStringLiteral("sheet.view"), QStringLiteral("sheet.freeze"),
                                   QStringLiteral("slides.read"), QStringLiteral("slide.add"), QStringLiteral("slide.setText"), "slides.theme", "slide.insertTable", "slide.insertShape", "slide.styleElement"};
    return names;
}

// The commands that fit the open document: those written for its editor, and undo/redo.
bool commandFitsKind(const QString& name, DocumentKind kind)
{
    if (name == "editor.runApi")
        return kind == DocumentKind::Text || kind == DocumentKind::Spreadsheet || kind == DocumentKind::Presentation;
    if (name == QStringLiteral("edit.undo") || name == QStringLiteral("edit.redo")) return true;
    if (name == "page.setup" || name == "document.headerFooter" || name.startsWith("document.insert")
        || name == "table.style" || name == "format.paragraphs") return kind == DocumentKind::Text;
    static const QStringList sheet{"sheet.pivotSummary","cells.cleanData", "sheet.combine", "cells.highlightDuplicates", QStringLiteral("sheet.read"), QStringLiteral("cells.set"), QStringLiteral("cells.format"),
                                   "cells.validate", QStringLiteral("cells.conditionalFormat"), QStringLiteral("cells.sort"), QStringLiteral("cells.filter"), QStringLiteral("cells.clearFilter"),
                                   QStringLiteral("cells.removeDuplicates"), QStringLiteral("chart.add"), QStringLiteral("sheet.add"),
                                   QStringLiteral("sheet.rename"), QStringLiteral("cells.fit"), QStringLiteral("sheet.printFit"), QStringLiteral("sheet.view"), QStringLiteral("sheet.freeze")};
    static const QStringList slides{"slide.insertImage",QStringLiteral("slides.read"), QStringLiteral("slide.add"), QStringLiteral("slide.setText"), "slides.theme", "slide.insertTable", "slide.insertShape", "slide.styleElement"};
    if (kind == DocumentKind::Spreadsheet) return sheet.contains(name);
    if (kind == DocumentKind::Presentation) return slides.contains(name);
    return kind == DocumentKind::Text && !sheet.contains(name) && !slides.contains(name);
}

// What the engine itself accepts for each editor command, checked again here
// whatever the caller validated. "html" is not a catalog argument: the window
// adds it when it converts Markdown for text.insert.
struct EngineArgument {
    const char* name;
    bool required;
    int maxLength;
    QStringList choices;
    char kind = 's'; // s text, i integer (minimum..maximum), b true/false, c color #RRGGBB, n color or "none",
                     // a cell address (A1 or A1:C3), g rows of texts (maximum rows), l lines (maximum lines),
                     // k a column (C, or a cell of it), A up to 4 addresses split by commas, w a worksheet name
    double minimum = 0;
    int maximum = 0;
};

EngineArgument table(bool required) { return {"table", required, 0, {}, 'i', 1, 200}; }
EngineArgument flag(const char* name) { return {name, false, 0, {}, 'b'}; }
EngineArgument sheet() { return {"sheet", false, 31, {}, 'w'}; }
EngineArgument fontSize() { return {"fontSize", false, 0, {}, 'i', 6, 72}; }
EngineArgument edge(const char* name)
{
    return {name, false, 0, {QStringLiteral("thin"), QStringLiteral("medium"), QStringLiteral("thick"), QStringLiteral("double")}};
}
EngineArgument align()
{
    return {"align", false, 0, {QStringLiteral("left"), QStringLiteral("center"), QStringLiteral("right"), QStringLiteral("justify")}};
}

bool engineValueValid(const EngineArgument& argument, const QJsonValue& value)
{
    static const QRegularExpression hex(QStringLiteral("^#?[0-9A-Fa-f]{6}$"));
    switch (argument.kind) {
    case 'p': return value.isString() || value.isArray(); // 百分比、总和及列数由共享命令校验器复核
    case 'd': return value.isDouble() && value.toDouble() >= argument.minimum && value.toDouble() <= argument.maximum;
    case 'i': {
        bool ok = value.isDouble();
        double number = value.toDouble();
        if (value.isString()) number = value.toString().trimmed().toInt(&ok);
        return ok && number == static_cast<double>(static_cast<qint64>(number)) && number >= argument.minimum
            && (argument.maximum <= 0 || number <= argument.maximum);
    }
    case 'b':
        return value.isBool() || value.toString() == QStringLiteral("true") || value.toString() == QStringLiteral("false");
    case 'c':
    case 'n':
        return value.isString() && (hex.match(value.toString()).hasMatch() || (argument.kind == 'n' && value.toString() == QStringLiteral("none")));
    case 'a': {
        static const QRegularExpression address(QStringLiteral("^\\$?[A-Za-z]{1,3}\\$?[0-9]{1,7}(:\\$?[A-Za-z]{1,3}\\$?[0-9]{1,7})?$"));
        return value.isString() && address.match(value.toString()).hasMatch();
    }
    case 'A': {
        static const QRegularExpression addresses(QStringLiteral(
            "^\\$?[A-Za-z]{1,3}\\$?[0-9]{1,7}(:\\$?[A-Za-z]{1,3}\\$?[0-9]{1,7})?"
            "(\\s*,\\s*\\$?[A-Za-z]{1,3}\\$?[0-9]{1,7}(:\\$?[A-Za-z]{1,3}\\$?[0-9]{1,7})?){0,3}$"));
        return value.isString() && addresses.match(value.toString()).hasMatch();
    }
    case 'k': { // a column letter or a header text
        const QString text = value.toString().trimmed();
        return value.isString() && !text.isEmpty() && text.size() <= argument.maxLength && !text.contains(QLatin1Char('\n'));
    }
    case 'w': {
        static const QRegularExpression forbidden(QStringLiteral("[\\[\\]:*?/\\\\]"));
        const QString text = value.toString().trimmed();
        return value.isString() && !text.isEmpty() && text.size() <= 31 && !forbidden.match(text).hasMatch()
            && !text.startsWith(QLatin1Char('\'')) && !text.endsWith(QLatin1Char('\''));
    }
    case 'g':
    case 'l': {
        const QJsonArray outer = value.toArray();
        if (!value.isArray() || outer.isEmpty() || outer.size() > argument.maximum) return false;
        for (const QJsonValue& item : outer) {
            const QJsonArray cells = argument.kind == 'g' ? item.toArray() : QJsonArray{item};
            if (argument.kind == 'g' && (!item.isArray() || cells.size() > 50)) return false;
            for (const QJsonValue& cell : cells)
                if ((!cell.isString() && !cell.isDouble() && !cell.isBool()) || cell.toVariant().toString().size() > argument.maxLength)
                    return false;
        }
        return true;
    }
    default: {
        if (!value.isString()) return false;
        const QString text = value.toString();
        if (argument.maxLength > 0 && text.size() > argument.maxLength) return false;
        return argument.choices.isEmpty() || argument.choices.contains(text);
    }
    }
}

const QHash<QString, QList<EngineArgument>>& editorCommandArguments()
{
    static const QHash<QString, QList<EngineArgument>> arguments{
        {"editor.runApi", {{"summary", true, 300, {}}, {"code", true, 8192, {}}}},
        {QStringLiteral("text.insert"),
         {{"text", true, 20000, {}},
          {"pageBackground", false, 0, {}, 'c'},
          {"format", false, 0, {QStringLiteral("plain"), QStringLiteral("markdown")}},
          {"position", false, 0, {QStringLiteral("cursor"), QStringLiteral("after"), QStringLiteral("end"), QStringLiteral("replaceDocument")}},
          {"html", false, 400000, {}}, fontSize(), {"font", false, 80, {}}, {"firstLineIndentChars", false, 0, {}, 'd', 0, 20}, {"lineHeight", false, 0, {}, 'd', 1, 10}, {"spaceBefore", false, 0, {}, 'd', 0, 720}, {"spaceAfter", false, 0, {}, 'd', 0, 720}}},
        {QStringLiteral("selection.getText"), {{"paragraph", false, 0, {}, 'i', 1, 100000}}},
        {QStringLiteral("selection.replace"), {{"text", true, 20000, {}}, {"expected", false, 20000, {}}, {"paragraph", false, 0, {}, 'i', 1, 100000}}},
        {QStringLiteral("document.replaceText"), {{"find", true, 200, {}}, {"replace", true, 200, {}}}},
        {QStringLiteral("table.read"), {table(true)}},
        {QStringLiteral("table.setCell"), {table(true), {"row", true, 0, {}, 'i', 1, 500}, {"column", true, 0, {}, 'i', 1, 100},
                                           {"text", true, 2000, {}}}},
        {QStringLiteral("format.cells"), {table(true), {"rows", false, 40, {}}, {"columns", false, 40, {}}, flag("bold"),
                                          flag("italic"), fontSize(), {"color", false, 0, {}, 'c'}, {"fill", false, 0, {}, 'n'},
                                          align()}},
        {"document.cleanup", {flag("halfWidth")}},
        {"sheet.combine", {}},
        {"document.rawParagraphs", {}},
        {"cells.cleanData", {{"range", false, 20, {}, 'a'}, flag("trim"), flag("removeEmptyRows"), flag("numbers"),
                             {"delimiter", false, 16, {}}}},
        {"cells.highlightDuplicates", {{"range", false, 20, {}, 'a'}}},
        {"page.setup", {{"paperSize", false, 0, {"A4", "A3", "B5", "Letter"}},
                        {"pageBackground", false, 0, {}, 'c'},
                        {"orientation", false, 0, {"portrait", "landscape"}},
                        {"marginTopCm", false, 0, {}, 'd', 0.5, 10}, {"marginBottomCm", false, 0, {}, 'd', 0.5, 10},
                        {"marginLeftCm", false, 0, {}, 'd', 0.5, 10}, {"marginRightCm", false, 0, {}, 'd', 0.5, 10},
                        {"columns", false, 0, {}, 'i', 1, 3}, {"columnSpacingCm", false, 0, {}, 'd', 0.2, 5},
                        {"watermark", false, 256, {}}}},
        {"document.headerFooter", {{"headerText", false, 2000, {}}, {"footerText", false, 2000, {}},
                                   flag("pageNumbers"), flag("differentFirstPage"), {"alignment", false, 0, {"left", "center", "right"}}}},
        {"document.insertBreak", {{"kind", true, 0, {"page", "section", "column"}},
                                  {"position", false, 0, {"cursor", "end", "afterParagraph"}},
                                  {"paragraph", false, 0, {}, 'i', 1, 2147483647}}},
        {"document.insertToc", {{"position", false, 0, {"start", "cursor"}}, {"title", false, 256, {}},
                                {"levels", false, 0, {}, 'i', 1, 6}}},
        {"document.insertRule", {{"color", false, 0, {}, 'c'}, {"widthPt", false, 0, {}, 'd', 0.5, 6},
                                 {"position", false, 0, {"cursor", "end", "afterParagraph"}},
                                 {"paragraph", false, 0, {}, 'i', 1, 2147483647}}},
        {"table.style", {{"table", false, 0, {}, 'i', 1, 2147483647}, {"preset", false, 0, {"threeLine", "zebra", "grid", "minimal"}},
                         {"headerFill", false, 0, {}, 'n'}, {"stripeFill", false, 0, {}, 'n'}, {"borderColor", false, 0, {}, 'c'},
                         {"columnWidths", false, 20, {}, 'p', 0, 100}}},
        {QStringLiteral("format.paragraphs"), {{"paragraphs", true, 40, {}}, flag("bold"), flag("italic"), fontSize(), {"font", false, 80, {}}, {"firstLineIndentChars", false, 0, {}, 'd', 0, 20}, {"lineHeight", false, 0, {}, 'd', 1, 10}, {"spaceBefore", false, 0, {}, 'd', 0, 720}, {"spaceAfter", false, 0, {}, 'd', 0, 720},
                                               {"shading", false, 0, {}, 'n'}, flag("borderTop"), flag("borderBottom"), flag("borderLeft"), flag("borderRight"),
                                               {"borderColor", false, 0, {}, 'c'}, {"borderWidthPt", false, 0, {}, 'd', 0.5, 6},
                                               {"leftIndentChars", false, 0, {}, 'd', 0, 20}, {"rightIndentChars", false, 0, {}, 'd', 0, 20},
                                               {"hangingIndentChars", false, 0, {}, 'd', 0, 20}, {"letterSpacingPt", false, 0, {}, 'd', -2, 10},
                                               {"listLevel", false, 0, {}, 'i', 0, 3},
                                               {"listType", false, 0, {"none", "bullet", "numbered", "multilevel"}},
                                               {"color", false, 0, {}, 'c'}, align(),
                                               {"style", false, 0, {QStringLiteral("heading1"), QStringLiteral("heading2"),
                                                                    QStringLiteral("heading3"), QStringLiteral("normal")}}}},
        {QStringLiteral("format.text"), {{"find", true, 200, {}}, flag("bold"), flag("italic"), flag("underline"), fontSize(),
                                         {"color", false, 0, {}, 'c'},
                                         {"highlight", false, 0, {QStringLiteral("yellow"), QStringLiteral("green"),
                                                                  QStringLiteral("cyan"), QStringLiteral("magenta"),
                                                                  QStringLiteral("red"), QStringLiteral("blue"),
                                                                  QStringLiteral("lightGray"), QStringLiteral("none")}}}},
        {QStringLiteral("format.read"), {{"find", true, 200, {}}}},
        {QStringLiteral("format.selection"), {flag("bold"), flag("italic"), flag("underline"), fontSize(), {"font", false, 80, {}}, {"firstLineIndentChars", false, 0, {}, 'd', 0, 20}, {"lineHeight", false, 0, {}, 'd', 1, 10}, {"spaceBefore", false, 0, {}, 'd', 0, 720}, {"spaceAfter", false, 0, {}, 'd', 0, 720},
                                              {"color", false, 0, {}, 'c'}, align(),
                                              {"highlight", false, 0, {QStringLiteral("yellow"), QStringLiteral("green"),
                                                                     QStringLiteral("cyan"), QStringLiteral("magenta"),
                                                                     QStringLiteral("red"), QStringLiteral("blue"),
                                                                     QStringLiteral("lightGray"), QStringLiteral("none")}},
                                              {"style", false, 0, {QStringLiteral("heading1"), QStringLiteral("heading2"),
                                                                 QStringLiteral("heading3"), QStringLiteral("normal")}}}},
        {QStringLiteral("sheet.read"), {{"range", false, 20, {}, 'a'}, sheet()}},
        {QStringLiteral("cells.set"), {{"start", true, 20, {}, 'a'}, {"rows", true, 1000, {}, 'g', 0, 200}, sheet()}},
        {QStringLiteral("cells.format"), {{"range", true, 20, {}, 'a'}, flag("bold"), flag("italic"), {"fontSize", false, 0, {}, 'd', 6, 72},
                                          {"color", false, 0, {}, 'c'}, {"fill", false, 0, {}, 'n'},
                                          {"align", false, 0, {QStringLiteral("left"), QStringLiteral("center"), QStringLiteral("right")}},
                                          {"numberFormat", false, 40, {}}, flag("borders"), {"borderColor", false, 0, {}, 'c'},
                                          flag("wrap"), {"bandFill", false, 0, {}, 'c'}, {"rowHeight", false, 0, {}, 'i', 6, 400},
                                          {"verticalAlign", false, 0, {QStringLiteral("top"), QStringLiteral("center"), QStringLiteral("bottom")}},
                                          {"font", false, 60, {}}, flag("merge"), edge("borderTop"), edge("borderBottom"), edge("borderLeft"),
                                          edge("borderRight"), edge("borderInsideH"), edge("borderInsideV"), flag("gridlines"), sheet()}},
        {QStringLiteral("cells.fit"), {{"range", false, 20, {}, 'a'}, sheet()}},
        {QStringLiteral("sheet.printFit"), {{"pagesWide", false, 0, {}, 'i', 0, 10}, flag("landscape"), sheet()}},
        {QStringLiteral("cells.sort"), {{"by", false, 40, {}, 'k'}, {"keys", false, 40, {}, 'l', 0, 5}, {"order", false, 0, {QStringLiteral("asc"), QStringLiteral("desc")}},
                                        {"range", false, 20, {}, 'a'}, flag("header"), flag("hasHeader"), sheet()}},
        {QStringLiteral("cells.conditionalFormat"), {{"range", true, 20, {}, 'a'}, {"rule", true, 0, {"greaterThan", "lessThan", "between", "equal", "notEqual", "greaterOrEqual", "lessOrEqual", "textContains", "top10", "colorScale", "dataBar"}}, {"value", false, 100, {}}, {"value2", false, 100, {}}, {"fillColor", false, 0, {}, 'c'}, {"textColor", false, 0, {}, 'c'}, flag("bold"), sheet()}},
        {QStringLiteral("cells.clearFilter"), {sheet()}},
        {QStringLiteral("cells.removeDuplicates"), {{"range", false, 20, {}, 'a'}, {"columns", false, 40, {}, 'l', 0, 10},
                                                    flag("header"), sheet()}},
        {QStringLiteral("sheet.add"), {{"name", true, 31, {}, 'w'}}},
        {QStringLiteral("sheet.rename"), {{"name", true, 31, {}, 'w'}, sheet()}},
        {QStringLiteral("slide.setText"), {{"slide", true, 0, {}, 'i', 1, 500},
                                           {"part", true, 0, {QStringLiteral("title"), QStringLiteral("subtitle"), QStringLiteral("body")}},
                                           {"text", false, 2000, {}}, {"points", false, 300, {}, 'l', 0, 12}}},
        {QStringLiteral("selection.select"), {{"find", false, 200, {}}, {"paragraph", false, 0, {}, 'i', 1, 100000},
                                              table(false), {"row", false, 0, {}, 'i', 1, 500},
                                              {"column", false, 0, {}, 'i', 1, 100}}},
    };
    return arguments;
}

// Formatting commands must say what to change; selection.select needs exactly one target.
bool editorArgumentsComplete(const QString& name, const QJsonObject& arguments)
{
    if (name == "editor.runApi") return !arguments["summary"].toString().trimmed().isEmpty();
    // 复用命令层的跨字段约束，例如 afterParagraph、列宽总和及互斥缩进。
    if (name == "page.setup" || name == "document.headerFooter" || name.startsWith("document.insert")
        || name == "table.style" || name == "format.paragraphs") return validateCommand({name, arguments}).ok;
    static const QStringList formats{QStringLiteral("bold"), QStringLiteral("italic"), QStringLiteral("underline"),
                                     QStringLiteral("fontSize"), QStringLiteral("color"), QStringLiteral("fill"),
                                     QStringLiteral("font"), QStringLiteral("firstLineIndentChars"), QStringLiteral("lineHeight"), QStringLiteral("spaceBefore"), QStringLiteral("spaceAfter"),
                                     QStringLiteral("align"), QStringLiteral("highlight"), QStringLiteral("style")};
    if (name.startsWith(QStringLiteral("format.")) && name != QStringLiteral("format.read"))
        return std::any_of(formats.begin(), formats.end(), [&arguments](const QString& key) { return arguments.contains(key); });
    if (name == QStringLiteral("cells.format")) {
        static const QStringList cellFormats{QStringLiteral("gridlines"), QStringLiteral("bold"), QStringLiteral("italic"), QStringLiteral("fontSize"),
                                             QStringLiteral("color"), QStringLiteral("fill"), QStringLiteral("align"),
                                             QStringLiteral("numberFormat"), QStringLiteral("borders"), QStringLiteral("wrap"),
                                             QStringLiteral("bandFill"), QStringLiteral("rowHeight"), QStringLiteral("verticalAlign"),
                                             QStringLiteral("font"), QStringLiteral("merge"), QStringLiteral("borderTop"),
                                             QStringLiteral("borderBottom"), QStringLiteral("borderLeft"), QStringLiteral("borderRight"),
                                             QStringLiteral("borderInsideH"), QStringLiteral("borderInsideV")};
        return std::any_of(cellFormats.begin(), cellFormats.end(), [&arguments](const QString& key) { return arguments.contains(key); });
    }
    if (name == QStringLiteral("slide.setText"))
        return arguments.contains(QStringLiteral("text")) != arguments.contains(QStringLiteral("points"));
    if (name == QStringLiteral("selection.select")) {
        const int ways = (arguments.contains(QStringLiteral("find")) ? 1 : 0)
            + (arguments.contains(QStringLiteral("paragraph")) ? 1 : 0) + (arguments.contains(QStringLiteral("table")) ? 1 : 0);
        return ways == 1;
    }
    return true;
}

bool editorArgumentsValid(const QString& name, const QJsonObject& arguments)
{
    if (name == "document.convertChinese" || name == "document.insertFootnote" || name == "document.insertEndnote" || name == "document.insertImage" || name == "slide.insertImage" || name == "sheet.pivotSummary") return validateCommand({name, arguments}).ok;
    if (name == "sheet.view" || name == "sheet.freeze" || name == "cells.validate" || name == "cells.filter"
        || name == "cells.sort" || name == "cells.conditionalFormat" || name == "chart.add" || name == "document.addChart")
        return validateCommand({name, arguments}).ok;
    if (name == QStringLiteral("slide.add") || name == "slides.theme" || name == "slide.insertTable" || name == "slide.insertShape" || name == "slide.styleElement") return validateCommand({name, arguments}).ok;
    const QList<EngineArgument> allowed = editorCommandArguments().value(name);
    for (auto it = arguments.begin(); it != arguments.end(); ++it) {
        const auto known = std::find_if(allowed.begin(), allowed.end(),
                                        [&it](const EngineArgument& argument) { return it.key() == QLatin1String(argument.name); });
        if (known == allowed.end() || !engineValueValid(*known, it.value())) return false;
    }
    for (const EngineArgument& argument : allowed) {
        const QJsonValue value = arguments.value(QLatin1String(argument.name));
        if (argument.required && (value.isUndefined() || (value.isString() && value.toString().isEmpty()))) return false;
    }
    if (!editorArgumentsComplete(name, arguments)) return false;
    if (name == QStringLiteral("text.insert") && arguments.value(QStringLiteral("format")).toString() == QStringLiteral("markdown")
        && arguments.value(QStringLiteral("html")).toString().isEmpty())
        return false; // Markdown is converted by the host before it reaches the editor
    return true;
}

QString jsValue(const QJsonObject& arguments, const char* name)
{
    const QJsonValue value = arguments.value(QLatin1String(name));
    return value.isString() ? jsString(value.toString()) : QStringLiteral("null");
}

// Helpers for the structure and style commands. Built on the editor's document
// builder API (AscBuilder: the API of its macros and plugins). Changes run the way
// the editor runs a plugin command: runBuilderScript opens one undoable action,
// _afterEvalCommand recalculates and redraws, onEndBuilderScript closes it.
const char* const kStructureHelpers = R"JS(
var blocks=function(){var d=B.GetDocument(),n=d.GetElementsCount(),out=[];for(var i=0;i<n;i++)out.push(d.GetElement(i));return out;};
var kinds=function(kind){var all=blocks(),out=[];for(var i=0;i<all.length;i++)if(all[i].GetClassType()===kind)out.push(all[i]);return out;};
var span=function(spec,count){var s=String(spec===undefined||spec===null?'all':spec).replace(/\s+/g,'');
  var out=[];if(s===''||s==='all'){for(var i=0;i<count;i++)out.push(i);return out;}
  var parts=s.split(',');for(var j=0;j<parts.length;j++){var m=/^(\d+)(?:-(\d+))?$/.exec(parts[j]);if(!m)return null;
    var a=+m[1],b=m[2]?+m[2]:a;if(a<1||b<a||b>count)return null;for(var k=a;k<=b;k++)if(out.indexOf(k-1)<0)out.push(k-1);}
  return out;};
var cellText=function(cell){return String(cell.GetContent().GetText({})||'').replace(/\r\n?/g,'\n').replace(/[\t\n]+$/,'');};
var hexOf=function(c){var x=function(v){v=(v|0).toString(16).toUpperCase();return v.length<2?'0'+v:v;};return '#'+x(c.r)+x(c.g)+x(c.b);};
var looks=function(range){var o={};if(!range)return o;try{var t=range.private_GetTextPr();
  if(t.Bold)o.bold=true;if(t.Italic)o.italic=true;if(t.Underline)o.underline=true;if(t.FontSize!==undefined)o.size=t.FontSize;
  if(t.Color&&!t.Color.Auto){var h=hexOf(t.Color);if(h!=='#000000')o.color=h;}if(t.HighLight&&t.HighLight!==-1)o.highlight=true;}catch(x){}return o;};
var fontName=function(name){var aliases={'\u5b8b\u4f53':'SimSun','\u9ed1\u4f53':'SimHei','\u4eff\u5b8b':'FangSong','\u6977\u4f53':'KaiTi','\u5fae\u8f6f\u96c5\u9ed1':'Microsoft YaHei','\u7b49\u7ebf':'DengXian'};return aliases[name]||name;};
var paraLayout=function(p,a){var pr=p.GetParaPr();
  if(has(a.firstLineIndentChars)){var pt=a.fontSize||(looks(p.GetRange()).size||11);
    pr.SetIndFirstLine(Math.round(20*pt*a.firstLineIndentChars));}
  if(has(a.lineHeight))pr.SetSpacingLine(Math.round(240*a.lineHeight),'auto');
  if(has(a.spaceBefore))pr.SetSpacingBefore(Math.round(20*a.spaceBefore),false);
  if(has(a.spaceAfter))pr.SetSpacingAfter(Math.round(20*a.spaceAfter),false);};
var textFormat=function(range,a){if(!range)return 0;var n=0;
  if(has(a.font)){range.SetFontFamily(fontName(a.font));n++;}
  if(has(a.bold)){range.SetBold(bool(a.bold));n++;}
  if(has(a.italic)){range.SetItalic(bool(a.italic));n++;}
  if(has(a.underline)){range.SetUnderline(bool(a.underline));n++;}
  if(has(a.fontSize)){range.SetFontSize(2*(+a.fontSize));n++;}
  if(has(a.color)){var c=rgb(a.color);range.SetColor(c[0],c[1],c[2]);n++;}
  if(has(a.highlight)){range.SetHighlight(a.highlight);n++;}
  return n;};
var alignOf=function(v){return v==='justify'?'both':v;};
if(!B){reply(false,'editor_not_ready',null);return;}
// 与本机 asc_putPageColor 使用同一文档模型，沿用当前粘贴/页面设置的撤销记录。
function pageColor(hex){
  if(!hex)return;
  try{
    var doc=B.GetDocument(),c=rgb(hex);
    if(logic.IsSelectionLocked&&logic.IsSelectionLocked(AscCommon.changestype_Document_Settings))return;
    if(typeof doc.SetPageColor==='function')doc.SetPageColor(B.CreateRGBColor(c[0],c[1],c[2]));
    else if(logic.setBackgroundColor&&window.AscCommonWord&&AscCommonWord.CDocumentColor)
      logic.setBackgroundColor(new AscCommonWord.CDocumentColor(c[0],c[1],c[2],false),null);
    else return;
    if(logic.Redraw)logic.Redraw();
  }catch(ignored){}
}
)JS";

const char* const kOutlineScript = R"JS(
var all=blocks(),out=[],tp=0,tt=0,cursor=null,curPara=null,curCell=null;
try{if(logic){var cp=logic.GetCurrentParagraph();var ap=cp&&B.GetByInternalId(cp.GetId());
  if(ap){var cc=ap.GetParentTableCell&&ap.GetParentTableCell();if(cc)curCell=cc;else curPara=ap.GetInternalId();}}}catch(x){}
for(var i=0;i<all.length;i++){var e=all[i],k=e.GetClassType();
  if(k==='paragraph'){tp++;if(out.length<400){var st=e.GetStyle(),t=String(e.GetText({Numbering:true})||'').replace(/[\r\n]+$/,'');
      var o={id:'P'+tp,style:st?st.GetName():'',text:t.slice(0,160),length:t.length},lk=t.length?looks(e.GetRange()):{};
      for(var k in lk)o[k]=lk[k];try{var jc=e.GetJc();if(jc&&jc!=='left')o.align=jc==='both'?'justify':jc;}catch(x){}
      try{var prop=e.Paragraph.Get_CompiledPr2(false).ParaPr.Spacing;
        if(typeof prop.Before==='number'&&typeof prop.After==='number')o.spacing=[prop.Before,prop.After];}catch(x){}
      try{var txt=e.GetRange().private_GetTextPr(),fonts=txt.RFonts;
        var font=fonts&&(/[\u3400-\u9fff]/.test(t)?fonts.EastAsia:fonts.Ascii);
        if(font&&font.Name)o.font=font.Name;}catch(x){}
      out.push(o);}
    if(curPara&&e.GetInternalId()===curPara)cursor={paragraph:tp};}
  else if(k==='table'){tt++;var rows=e.GetRowsCount(),cols=0,first=[];for(var r=0;r<rows;r++)cols=Math.max(cols,e.GetRow(r).GetCellsCount());
    var r0=e.GetRow(0);for(var c=0;c<r0.GetCellsCount();c++)first.push(cellText(r0.GetCell(c)).replace(/\n/g,' ').slice(0,40));
    var to={id:'T'+tt,rows:rows,columns:cols,firstRow:first};
    try{var s=B.GetDocument().GetFinalSection().Section,textMm=s.PageSize.W-s.PageMargins.Left-s.PageMargins.Right,
      grid=e.Table.TableGrid||[],sum=0;for(var g=0;g<grid.length;g++)sum+=+grid[g]||0;
      var tw=e.Table.Pr&&e.Table.Pr.TableW;
      if(sum>0&&textMm>0)to.width=Math.round(100*sum/textMm);else if(tw&&tw.Type===3)to.width=Math.round(tw.W);}catch(x){}
    if(out.length<400)out.push(to);
    if(curCell){var pt=curCell.GetParentTable();if(pt&&pt.GetInternalId()===e.GetInternalId())
      cursor={table:tt,row:curCell.GetRowIndex()+1,column:curCell.GetIndex()+1};}}}
reply(true,'outline',{blocks:out,paragraphs:tp,tables:tt,cursor:cursor,truncated:out.length>=400});
)JS";

const char* const kTableReadScript = R"JS(
var tables=kinds('table'),e=tables[+args.table-1];
if(!e){reply(false,'no_table',{table:+args.table,tables:tables.length});return;}
var rows=[],cells=0,columns=0;
for(var r=0;r<e.GetRowsCount();r++){var row=e.GetRow(r),list=[];columns=Math.max(columns,row.GetCellsCount());
  for(var c=0;c<row.GetCellsCount();c++){var cell=row.GetCell(c),p=cell.GetContent().GetElement(0),info={text:cellText(cell).slice(0,300)};
    if(++cells>2000){info.text='';}
    try{var run=p&&p.GetElement(0),cp=run&&run.Run&&run.Run.Get_CompiledPr&&run.Run.Get_CompiledPr(false);
      if(cp){if(cp.Bold)info.bold=true;if(cp.Italic)info.italic=true;}
      else if(run&&run.GetTextPr){var tp=run.GetTextPr();if(tp.GetBold())info.bold=true;if(tp.GetItalic())info.italic=true;}}catch(x){}
    try{var jc=p&&p.GetJc&&p.GetJc();if(jc&&jc!=='left')info.align=jc==='both'?'justify':jc;}catch(x){}
    try{var sh=cell.Cell&&cell.Cell.Get_Shd&&cell.Cell.Get_Shd();
      if(sh&&sh.Value===Asc.c_oAscShdClear&&sh.Color&&!sh.Color.Auto){var f=hexOf(sh.Color);if(f!=='#FFFFFF')info.fill=f;}}catch(x){}
    list.push(info);}
  rows.push(list);}
reply(true,'table',{table:+args.table,rowsCount:rows.length,columns:columns,rows:rows,truncated:cells>2000});
)JS";

const char* const kSetCellScript = R"JS(
var t=+args.table,r=+args.row,c=+args.column,text=String(args.text);
edit(function(){var tables=kinds('table'),e=tables[t-1];
  if(!e)return{refused:'no_table',table:t,tables:tables.length};
  if(r>e.GetRowsCount()||c>e.GetRow(r-1).GetCellsCount())return{refused:'no_cell',table:t,row:r,column:c};
  var cell=e.GetRow(r-1).GetCell(c-1),content=cell.GetContent(),first=content.GetElement(0),before=cellText(cell);
  if(before===text.replace(/\r\n?/g,'\n'))return{code:'unchanged',table:t,row:r,column:c};
  var pr=null;try{var run=first.GetElement(0);if(run&&run.GetTextPr)pr=run.GetTextPr();}catch(x){}
  while(content.GetElementsCount()>1)content.RemoveElement(1);
  first.RemoveAllElements();
  var put=function(p,line){var run=B.CreateRun();run.AddText(line);if(pr)run.SetTextPr(pr);p.AddElement(run);};
  var lines=text.replace(/\r\n?/g,'\n').split('\n');put(first,lines[0]);
  for(var i=1;i<lines.length;i++){var np=B.CreateParagraph();put(np,lines[i]);content.Push(np);}
  return{table:t,row:r,column:c,before:before.slice(0,200)};},'cell_set');
)JS";

const char* const kFormatCellsScript = R"JS(
var a=args,t=+a.table,tables=kinds('table'),e=tables[t-1];
if(!e){reply(false,'no_table',{table:t,tables:tables.length});return;}
var rows=span(a.rows,e.GetRowsCount());if(!rows||!rows.length){reply(false,'bad_range',{what:'rows'});return;}
var targets=[];for(var i=0;i<rows.length;i++){var row=e.GetRow(rows[i]),cols=span(a.columns,row.GetCellsCount());
  if(!cols){reply(false,'bad_range',{what:'columns'});return;}for(var j=0;j<cols.length;j++)targets.push(row.GetCell(cols[j]));}
if(!targets.length){reply(false,'bad_range',{what:'columns'});return;}
edit(function(){for(var i=0;i<targets.length;i++){var cell=targets[i],content=cell.GetContent();
    textFormat(content.GetRange(),a);
    if(has(a.align))for(var q=0;q<content.GetElementsCount();q++){var el=content.GetElement(q);if(el.GetClassType()==='paragraph')el.SetJc(alignOf(a.align));}
    if(has(a.fill)){if(a.fill==='none')cell.SetShd('nil',255,255,255,true);else{var f=rgb(a.fill);cell.SetShd('clear',f[0],f[1],f[2],false);}}}
  return{table:t,cells:targets.length};},'formatted');
)JS";

const char* const kPageSetupScript = R"JS(
var a=args,doc=B.GetDocument(),sections=doc.GetAllSections&&doc.GetAllSections();
if(!sections||!sections.length)sections=[doc.GetFinalSection()];
var paper={A4:[11906,16838],A3:[16838,23811],B5:[10319,14570],Letter:[12240,15840]};
var sides=['Left','Top','Right','Bottom'],cm=function(n){return Math.round(n*567);};
var margins=sides.some(function(s){return has(a['margin'+s+'Cm']);});
edit(function(){
  for(var i=0;i<sections.length;i++){
    var sec=sections[i],raw=sec.Section||{};
    if(a.paperSize||a.orientation){
      var page=raw.PageSize||{},w=sec.GetPageWidth?sec.GetPageWidth():Math.round(page.W*1440/25.4);
      var h=sec.GetPageHeight?sec.GetPageHeight():Math.round(page.H*1440/25.4);
      var dims=paper[a.paperSize]||(w&&h?[Math.min(w,h),Math.max(w,h)]:paper.A4);
      var portrait=a.orientation?a.orientation==='portrait':!(w>h);
      sec.SetPageSize(dims[portrait?0:1],dims[portrait?1:0],portrait);
    }
    if(margins){
      var old=sec.GetPageMargins&&sec.GetPageMargins();
      var values=sides.map(function(side,index){
        var v=a['margin'+side+'Cm'],getter='GetPageMargin'+side;
        if(has(v))return cm(v);
        if(sec[getter])return sec[getter]();
        if(old){
          if(has(old[side]))return old[side];
          if(has(old[side.toLowerCase()]))return old[side.toLowerCase()];
          if(has(old[index]))return old[index];
        }
        return raw.PageMargins&&has(raw.PageMargins[side])?Math.round(raw.PageMargins[side]*1440/25.4):1440;
      });
      sec.SetPageMargins(values[0],values[1],values[2],values[3]);
    }
    if(has(a.columns)||has(a.columnSpacingCm)){
      var count=+a.columns||(sec.GetColumnsCount&&sec.GetColumnsCount())||(raw.Columns&&raw.Columns.Num)||1;
      sec.SetEqualColumns(count,has(a.columnSpacingCm)?cm(a.columnSpacingCm):720);
    }
  }
  if(a.watermark==='none')doc.RemoveWatermark();else if(a.watermark)doc.InsertWatermark(a.watermark,true);
  pageColor(a.pageBackground);
  return {sections:sections.length};
},'page_setup');
)JS";

const char* const kHeaderFooterScript = R"JS(
var a=args,doc=B.GetDocument(),sec=doc.GetFinalSection();
edit(function(){
  if(has(a.differentFirstPage))sec.SetTitlePage(bool(a.differentFirstPage));
  var update=function(content,text,number){
    if(!content)return;
    if(text!==undefined)content.RemoveAllElements();
    var p=content.GetElement(0);
    if(!p||p.GetClassType()!=='paragraph'){p=B.CreateParagraph();content.Push(p);}
    if(a.alignment)p.SetJc(a.alignment);
    if(text)p.AddText(text+(bool(number)?'  ':''));
    if(has(number)){
      // 仅切换页码时保留页脚的文字、段落及其他域。
      for(var j=0;j<content.GetElementsCount();j++){
        var para=content.GetElement(j);
        if(para.GetClassType()!=='paragraph')continue;
        for(var n=para.GetElementsCount()-1;n>=0;n--){
          var item=para.GetElement(n),type=item&&item.GetClassType();
          if(type==='pageNumber'||type==='pageNum'||(type==='field'&&item.GetFieldCode&&/^\s*PAGE\b/i.test(item.GetFieldCode())))
            para.RemoveElement(n);
        }
      }
      if(bool(number))p.AddPageNumber();
    }
  };
  var header=a.headerText!==undefined,footer=a.footerText!==undefined||has(a.pageNumbers);
  // 水印锚定在页眉段落，替换页眉文字后恢复原有水印。
  var mark=header?doc.GetWatermarkSettings():null;
  if(header||(a.alignment&&!footer))update(sec.GetHeader('default',header),a.headerText);
  if(mark&&mark.GetType()!=='none')doc.SetWatermarkSettings(mark);
  if(footer||(a.alignment&&!header))update(sec.GetFooter('default',footer),a.footerText,a.pageNumbers);
  return {};
},'header_footer');
)JS";

// 段落编号与 document.outline 一致，只计算正文的顶层段落。
const char* const kBreakOrRuleScript = R"JS(
var a=args,doc=B.GetDocument(),target=null;
if(a.position==='afterParagraph'){
  target=kinds('paragraph')[+a.paragraph-1];
  if(!target){reply(false,'no_paragraph',null);return;}
}
edit(function(){
  if(a.position==='end'){logic.RemoveSelection();logic.MoveCursorToEndPos(false);}
  if(target){target.Select();logic.MoveCursorRight(false,false);}
  if(!a.kind){
    var line=B.CreateParagraph(),c=rgb(a.color||'#CBD5E1');
    line.GetParaPr().SetBottomBorder('single',Math.round((a.widthPt||1)*8),4,c[0],c[1],c[2]);
    if(a.position==='end')doc.Push(line);
    else if(target)doc.AddElement(target.GetPosInParent()+1,line);
    else doc.InsertContent([line],true);
    return {code:'rule_inserted'};
  }
  var cp=logic.GetCurrentParagraph(),p=target||(cp&&B.GetByInternalId(cp.GetId()));
  if(!p)return {refused:'no_position'};
  if(a.kind==='section')doc.CreateSection(p);
  else if(!target&&a.position!=='end'){
    var split=B.CreateParagraph();
    if(a.kind==='column')split.AddColumnBreak();else split.AddPageBreak();
    doc.InsertContent([split],false);
  }else if(a.kind==='column')p.AddColumnBreak();else p.AddPageBreak();
  if(logic.GetTableOfContents())doc.UpdateAllTOC(true);
  return {kind:a.kind};
},'break_inserted');
)JS";

const char* const kTocScript = R"JS(
var doc=B.GetDocument(),levels=+args.levels||3;
edit(function(){
  logic.RemoveSelection();
  if(args.position!=='cursor')logic.MoveCursorToStartPos(false);
  // 此版本的 Builder 未提供 GetTablesOfContents，改用编辑器的原生目录操作。
  var options=new Asc.CTableOfContentsPr();
  options.put_OutlineRange(1,levels);
  logic.AddTableOfContents(args.title||'',options);
  if(!logic.GetTableOfContents())throw new Error('未能插入目录');
  return {levels:levels};
},'toc_inserted');
)JS";

const char* const kWordChartScript = R"JS(
var doc=B.GetDocument(),at=doc.GetElementsCount();
if(args.position!=='end'){
  var p=logic.GetCurrentParagraph();
  if(logic.IsSelectionUse()){
    var range=doc.GetRangeBySelect(),ps=range&&range.GetAllParagraphs();
    if(ps&&ps.length)p=ps[ps.length-1].Paragraph;
  }
  // 单元格内光标取其所在的顶层表，避免把单元格内的段号当作正文段号。
  var path=p&&p.GetDocumentPositionFromObject(),root=path&&path[0];
  if(!root||root.Class!==logic||root.Position<0||root.Position>=at){reply(false,'no_position',null);return;}
  at=root.Position+1;
}
edit(function(){
  var type=args.type==='barHorizontal'?'horizontalBar':args.type==='line'?'lineNormal':args.type;
  var round=type==='pie'||type==='doughnut',column=logic.GetColumnSize&&logic.GetColumnSize();
  var width=Math.round(Math.min(165,column&&column.W>0?column.W:160)*36000),height=Math.round(width*0.55);
  var values=args.series.map(function(s){return s.values;}),names=args.series.map(function(s){return s.name;});
  var chart=B.CreateChart(type,values,names,args.categories,width,height,2);
  if(!chart)throw new Error('当前引擎无法创建此图表');
  var colors=args.colors||logic.openOfficeChartColors||args.defaultColors;
  function fill(hex){var c=rgb(hex);return B.CreateSolidFill(B.CreateRGBColor(c[0],c[1],c[2]));}
  var none=B.CreateStroke(0,B.CreateNoFill());
  chart.SetTitle(args.title,24,true);
  chart.SetLegendPos(round||names.length>1?'bottom':'none');
  chart.SetFill(B.CreateNoFill());
  chart.SetOutLine(none);
  chart.SetPlotAreaFill(B.CreateNoFill());
  chart.SetPlotAreaOutLine(none);
  if(!round){
    chart.SetMajorVerticalGridlines(none);
    chart.SetMajorHorizontalGridlines(B.CreateStroke(4763,fill('#E2E8F0')));
  }
  for(var i=0;i<names.length;i++){
    var tone=fill(colors[i%colors.length]);
    if(type!=='lineNormal')chart.SetSeriesFill(tone,i,false);
    chart.SetSeriesOutLine(type==='lineNormal'?B.CreateStroke(25400,tone):none,i,false);
    if(round)for(var k=0;k<args.categories.length;k++)
      chart.SetDataPointFill(fill(colors[k%colors.length]),i,k,false);
  }
  var paragraph=B.CreateParagraph();
  paragraph.SetJc('center');
  if(!paragraph.AddDrawing(chart)||!doc.AddElement(at,paragraph))throw new Error('无法插入图表段落');
  logic.RemoveSelection();
  paragraph.Paragraph.SetThisElementCurrent();
  paragraph.Paragraph.MoveCursorToEndPos(false);
  return {title:args.title,type:args.type,series:names.length,categories:args.categories.length};
},'word_chart_added');
)JS";

const char* const kTableStyleScript = R"JS(
var a=args,t=+a.table||1,tables=B.GetDocument().GetAllTables(),tbl=tables[t-1];
if(!tbl){reply(false,'no_table',{table:t,tables:tables.length});return;}
var widths=a.columnWidths;
if(typeof widths==='string')widths=widths.split(',');
var rows=tbl.GetRowsCount(),cells=0;
for(var r=0;r<rows;r++){
  var count=tbl.GetRow(r).GetCellsCount();
  if(widths&&widths.length!==count){reply(false,'width_mismatch',{row:r+1,columns:count});return;}
  cells+=count;
}
edit(function(){
  var preset=a.preset,three=preset==='threeLine',grid=preset==='grid'||(!preset&&a.borderColor);
  var color=rgb(a.borderColor||'#334155'),tpr=tbl;
  if(preset||a.borderColor){
    ['Top','Bottom','Left','Right','InsideH','InsideV'].forEach(function(side){
      var on=grid||(three&&(side==='Top'||side==='Bottom'));
      tpr['SetTableBorder'+side](on?'single':'none',on?(three?12:4):0,0,color[0],color[1],color[2]);
    });
  }
  if(widths){tbl.SetTableLayout('fixed');tbl.SetWidth('percent',100);}
  var header=a.headerFill||(preset==='zebra'||grid?'#E2E8F0':'none');
  var stripe=a.stripeFill||(preset==='zebra'?'#F1F5F9':'none');
  for(var i=0;i<rows;i++){
    var row=tbl.GetRow(i);
    for(var j=0;j<row.GetCellsCount();j++){
      var cell=row.GetCell(j);
      if(widths)cell.SetWidth('percent',+widths[j]);
      if(preset||(i===0?a.headerFill:a.stripeFill)){
        var fill=i===0?header:(i%2===0?stripe:'none');
        if(fill==='none')cell.SetShd('nil',0,0,0);
        else{var c=rgb(fill);cell.SetShd('clear',c[0],c[1],c[2]);}
      }
      // HTML 粘贴的单元格有独立网格线，会覆盖表级边框。
      if(preset){
        ['Top','Bottom','Left','Right'].forEach(function(side){
          var outer=three&&((side==='Top'&&i===0)||(side==='Bottom'&&i===rows-1));
          var rule=(three||preset==='minimal')&&i===0&&side==='Bottom';
          var size=outer?12:rule?6:grid?4:0;
          cell['SetCellBorder'+side](size?'single':'none',size,0,color[0],color[1],color[2]);
        });
      }
      if(i===0&&preset){
        var content=cell.GetContent();
        for(var k=0;k<content.GetElementsCount();k++){
          var p=content.GetElement(k);
          if(p.GetClassType()==='paragraph'){p.SetBold(true);p.SetJc('center');}
        }
      }
    }
  }
  return {table:t,cells:cells};
},'formatted');
)JS";

const char* const kFormatParagraphsScript = R"JS(
var a=args,ps=kinds('paragraph'),idx=span(a.paragraphs,ps.length);
if(!idx||!idx.length){reply(false,'bad_range',{what:'paragraphs',paragraphs:ps.length});return;}
var style=null;if(has(a.style)){style=B.GetDocument().GetStyle({heading1:'Heading 1',heading2:'Heading 2',heading3:'Heading 3',normal:'Normal'}[a.style]);
  if(!style){reply(false,'no_style',{style:a.style});return;}}
edit(function(){
  var lvl=null;
  if(a.listType&&a.listType!=='none')lvl=B.GetDocument().CreateNumbering(a.listType==='multilevel'?'numbered':a.listType).GetLevel(a.listLevel||0);
  var sides=['Top','Bottom','Left','Right'],allBorders=(has(a.borderColor)||has(a.borderWidthPt))&&
    !sides.some(function(side){return has(a['border'+side]);});
  var color=rgb(a.borderColor||'#000000'),size=Math.round((a.borderWidthPt||1)*8);
  for(var i=0;i<idx.length;i++){
    var p=ps[idx[i]];
    if(style)p.SetStyle(style);
    if(a.listType)p.SetNumbering(lvl);
    if(has(a.align))p.SetJc(alignOf(a.align));
    textFormat(p.GetRange(),a);paraLayout(p,a);
    var pr=p.GetParaPr();
    if(a.shading==='none')pr.SetShd('nil',0,0,0);
    else if(a.shading){var sh=rgb(a.shading);pr.SetShd('clear',sh[0],sh[1],sh[2]);}
    sides.forEach(function(side){
      var enabled=a['border'+side],set='Set'+side+'Border';
      if(allBorders||bool(enabled))pr[set]('single',size,4,color[0],color[1],color[2]);
      else if(has(enabled))pr[set]('none',0,0,0,0,0);
    });
    if(has(a.leftIndentChars)||has(a.rightIndentChars)||has(a.hangingIndentChars)){
      var unit=20*(a.fontSize||looks(p.GetRange()).size||11),hanging=Math.round(unit*(a.hangingIndentChars||0));
      if(has(a.leftIndentChars)||has(a.hangingIndentChars))pr.SetIndLeft(Math.round(unit*(a.leftIndentChars||0))+hanging);
      if(has(a.rightIndentChars))pr.SetIndRight(Math.round(unit*a.rightIndentChars));
      if(has(a.hangingIndentChars))pr.SetIndFirstLine(-hanging);
    }
    if(has(a.letterSpacingPt))p.SetSpacing(Math.round(a.letterSpacingPt*20));
  }
  return{paragraphs:idx.length};},'formatted');
)JS";

const char* const kFormatReadScript = R"JS(
var found=B.GetDocument().Search(String(args.find),true)||[],list=[];
for(var i=0;i<found.length&&i<20;i++)list.push(looks(found[i]));
reply(found.length>0,found.length?'format_read':'not_found',{find:args.find,count:found.length,occurrences:list});
)JS";

const char* const kFormatTextScript = R"JS(
var a=args,found=B.GetDocument().Search(String(a.find),true)||[];
if(!found.length){reply(false,'not_found',{find:a.find});return;}
edit(function(){var n=Math.min(found.length,100);for(var i=0;i<n;i++)textFormat(found[i],a);return{count:n,total:found.length};},'formatted');
)JS";

const char* const kFormatSelectionScript = R"JS(
var a=args,r=B.GetDocument().GetRangeBySelect();
if(!r||!String(r.GetText()||'').replace(/\s+/g,'')){reply(false,'no_selection',null);return;}
var style=null;if(has(a.style)){style=B.GetDocument().GetStyle({heading1:'Heading 1',heading2:'Heading 2',heading3:'Heading 3',normal:'Normal'}[a.style]);
  if(!style){reply(false,'no_style',{style:a.style});return;}}
edit(function(){textFormat(r,a);var ps=(style||has(a.align)||has(a.firstLineIndentChars)||has(a.lineHeight)||has(a.spaceBefore)||has(a.spaceAfter))?(r.GetAllParagraphs()||[]):[];
  for(var i=0;i<ps.length;i++){if(style)ps[i].SetStyle(style);if(has(a.align))ps[i].SetJc(alignOf(a.align));paraLayout(ps[i],a);}
  return{selection:true};},'formatted');
)JS";

const char* const kSelectScript = R"JS(
var a=args;
if(has(a.find)){var f=B.GetDocument().Search(String(a.find),true);if(!f||!f.length){reply(false,'not_found',{find:a.find});return;}
  f[0].Select();reply(true,'selected',{what:'text'});return;}
if(has(a.paragraph)){var ps=kinds('paragraph'),p=ps[+a.paragraph-1];if(!p){reply(false,'no_paragraph',{paragraph:+a.paragraph,paragraphs:ps.length});return;}
  p.Select();reply(true,'selected',{what:'paragraph',paragraph:+a.paragraph});return;}
var tables=kinds('table'),e=tables[+a.table-1];if(!e){reply(false,'no_table',{table:+a.table,tables:tables.length});return;}
var r=+(a.row||1),c=+(a.column||1);
if(r>e.GetRowsCount()||c>e.GetRow(r-1).GetCellsCount()){reply(false,'no_cell',{table:+a.table,row:r,column:c});return;}
var range=e.GetRow(r-1).GetCell(c-1).GetContent().GetRange();if(range)range.Select();
reply(true,'selected',{what:'cell',table:+a.table,row:r,column:c});
)JS";

// The one undoable step every change runs in (the way the editor runs a plugin command:
// runBuilderScript opens it, _afterEvalCommand recalculates and redraws, onEndBuilderScript
// closes it). Shared by the text, spreadsheet and presentation commands.
const char* const kEditHelpers = R"JS(
var rgb=function(hex){var h=String(hex).replace('#','');return [parseInt(h.slice(0,2),16),parseInt(h.slice(2,4),16),parseInt(h.slice(4,6),16)];};
var bool=function(v){return v===true||v==='true';};
var has=function(v){return v!==undefined&&v!==null&&v!=='';};
var edit=function(change,code){var settled=false,finish=function(ok,c,v){if(settled)return;settled=true;reply(ok,c,v);};
  var guard=setTimeout(function(){finish(false,'editor_locked',null);},10000);
  api.runBuilderScript(function(){var value=null,error=null,details=null;api._beforeEvalCommand();
    try{value=change();}catch(e){details=e&&e.apiDetails;
      error='脚本执行失败';
      try{error=String((e&&e.message)||e).slice(0,200)||error;}catch(ignored){}
    }
    var end=function(){api.onEndBuilderScript(function(){clearTimeout(guard);
      if(error)finish(false,'edit_failed',details?Object.assign({error:error},details):error);
      else if(value&&value.refused)finish(false,value.refused,value);
      else finish(true,value&&value.code?value.code:code,value);});};
    if(!AscCommon.History.Is_LastPointEmpty())api._afterEvalCommand(end);else end();},'');};
)JS";

// Spreadsheets, through the editor's spreadsheet builder API (AscBuilder.Cell.Api) and,
// for reading, its workbook model. Addresses are A1 notation.
const char* const kSheetHelpers = R"JS(
var C=window.AscBuilder&&AscBuilder.Cell&&AscBuilder.Cell.Api;
if(!C||!api.wbModel){reply(false,'editor_not_ready',null);return;}
var colOf=function(letters){var n=0;letters=letters.toUpperCase();for(var i=0;i<letters.length;i++)n=n*26+(letters.charCodeAt(i)-64);return n-1;};
var letterOf=function(c){var s='';c++;while(c>0){var m=(c-1)%26;s=String.fromCharCode(65+m)+s;c=Math.floor((c-1)/26);}return s;};
var cellAt=function(text){var m=/^\$?([A-Za-z]{1,3})\$?([0-9]{1,7})$/.exec(String(text||''));return m?{r:+m[2]-1,c:colOf(m[1])}:null;};
var area=function(text){var parts=String(text||'').split(':'),a=cellAt(parts[0]),b=parts.length>1?cellAt(parts[1]):a;
  if(!a||!b)return null;return {r1:Math.min(a.r,b.r),c1:Math.min(a.c,b.c),r2:Math.max(a.r,b.r),c2:Math.max(a.c,b.c)};};
var name=function(r,c){return letterOf(c)+(r+1);};
var hexOfRgb=function(v){var h=(v&0xFFFFFF).toString(16).toUpperCase();while(h.length<6)h='0'+h;return '#'+h;};
// The sheet a command is for: the one named (made active by the change, so the person sees it), or the active one.
var sheetOf=function(text){if(!has(text))return C.GetActiveSheet();return C.GetSheet(String(text))||null;};
var usedOf=function(ws){return {r1:0,c1:0,r2:Math.max(ws.getRowsCount()-1,0),c2:Math.max(ws.getColsCount()-1,0)};};
var boxName=function(b){return name(b.r1,b.c1)+':'+name(b.r2,b.c2);};
var columnOf=function(text){var m=/^\$?([A-Za-z]{1,3})(\$?[0-9]{1,7})?$/.exec(String(text||'').trim());return m?colOf(m[1]):-1;};
var valueAt=function(ws,r,c){return String(ws.getCell3(r,c).getValue());};
var numeric=function(v){return v!==''&&!isNaN(Number(v));};
// A header row when it is not said: every cell of the first row is a text that is not a number.
var headerOf=function(ws,box,given){if(has(given))return bool(given);
  for(var c=box.c1;c<=box.c2;c++){var v=valueAt(ws,box.r1,c);if(v===''||numeric(v))return false;}return box.r2>box.r1;};
// A column named by its letter (C, C1) or by its header in the first row of the range ("销售额").
var columnIn=function(ws,box,text){var t=String(text||'').trim();if(!t)return -1;
  for(var c=box.c1;c<=box.c2;c++)if(valueAt(ws,box.r1,c).trim()===t)return c;return columnOf(t);};
// The range a sort, filter or clean-up works on: the one given, or what the sheet uses; one row
// is never meant (small models write "A1:Z1"), so that is taken as not given.
var rangeOf=function(ws,text){if(!has(text))return usedOf(ws);var b=area(text);if(b&&b.r1===b.r2)return usedOf(ws);return b;};
var sheetName=function(t){return t.length>0&&t.length<=31&&!/[\[\]:*?\/\\]/.test(t)&&t.charAt(0)!=="'"&&t.charAt(t.length-1)!=="'";};
)JS";

const char* const kSheetReadScript = R"JS(
var ws=has(args.sheet)?api.wbModel.getWorksheetByName(String(args.sheet)):api.wbModel.getActiveWs(),sheets=[];
if(!ws){reply(false,'no_sheet',{sheet:args.sheet});return;}
for(var i=0;i<api.wbModel.getWorksheetCount();i++)sheets.push(api.wbModel.getWorksheet(i).getName());
var used=usedOf(ws);
var box=has(args.range)?area(args.range):used;if(!box){reply(false,'bad_address',{range:args.range});return;}
var r2=Math.min(box.r2,box.r1+59),c2=Math.min(box.c2,box.c1+25),rows=[],formulas={},styles={};
for(var r=box.r1;r<=r2;r++){var row=[];for(var c=box.c1;c<=c2;c++){var cell=ws.getCell3(r,c),v=cell.getValue(),f=cell.getFormula();
    row.push(v);if(f)formulas[name(r,c)]='='+f;
    try{var g=ws.getRange3(r,c,r,c),font=g.getFont(),fill=g.getFill(),o={};
      if(font&&font.getBold&&font.getBold())o.bold=true;var bg=fill&&fill.bg?fill.bg():null;if(bg&&bg.rgb!==undefined&&(bg.rgb&0xFFFFFF)!==0xFFFFFF)o.fill=hexOfRgb(bg.rgb);
      var bd=g.getBorderFull(),side=function(s){return !!(s&&s.isEmpty&&!s.isEmpty());};if(bd&&side(bd.l)&&side(bd.r)&&side(bd.t)&&side(bd.b))o.border=true;
      if(o.bold||o.fill||o.border)styles[name(r,c)]=o;}catch(x){}}
  rows.push(row);}
var sel=null;try{var last=ws.selectionRange.getLast();sel=name(last.r1,last.c1)+(last.r2!==last.r1||last.c2!==last.c1?':'+name(last.r2,last.c2):'');}catch(x){}
var hidden=[];for(var h=box.r1;h<=r2;h++)if(ws.getRowHidden(h))hidden.push(h+1);
var widths={};for(var wc=box.c1;wc<=c2;wc++){var cw=ws.getColWidth(wc);if(cw>0)widths[letterOf(wc)]=Math.round(cw*10)/10;}
var charts=[];try{var all=C.GetSheet(ws.getName()).GetAllCharts();for(var k=0;k<all.length&&k<20;k++){var t=null;try{t=all[k].GetTitle();}catch(x){}
  charts.push({title:t?String(t).trim().slice(0,100):'',type:String(all[k].GetChartType?all[k].GetChartType():'')});}}catch(x){}
var filter=null;if(ws.AutoFilter&&ws.AutoFilter.Ref){var fr=ws.AutoFilter.Ref,off=0;for(var q=fr.r1+1;q<=fr.r2;q++)if(ws.getRowHidden(q))off++;
  filter={range:boxName(fr),hiddenRows:off};}
reply(true,'sheet',{sheet:ws.getName(),active:api.wbModel.getActiveWs().getName(),sheets:sheets,range:name(box.r1,box.c1)+':'+name(r2,c2),
  used:name(used.r1,used.c1)+':'+name(used.r2,used.c2),rows:rows,formulas:formulas,styles:styles,selection:sel,hiddenRows:hidden,
  charts:charts,filter:filter,widths:widths,truncated:r2<box.r2||c2<box.c2});
)JS";

const char* const kCellsSetScript = R"JS(
var start=cellAt(args.start);if(!start){reply(false,'bad_address',{start:args.start});return;}
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var why={'-309':'reference','-300':'parentheses','-308':'parentheses','-301':'operator','-307':'operand','-302':'arguments','-303':'arguments'};
for(var fr=0;fr<args.rows.length;fr++){var cellsOf=args.rows[fr]||[];for(var fc=0;fc<cellsOf.length;fc++){var text=cellsOf[fc];
  if(typeof text!=='string'||text.charAt(0)!=='='||text.length<2)continue;
  var at=name(start.r+fr,start.c+fc),parsed=null,result=null;
  try{parsed=new AscCommonExcel.parserFormula(text.slice(1),null,sh.worksheet);result=new AscCommonExcel.ParseResult([]);}catch(x){parsed=null;}
  if(!parsed)continue;
  if(!parsed.parse(false,null,result)){reply(false,'bad_formula',{cell:at,formula:text.slice(0,200),why:why[String(result.error)]||'syntax'});return;}
  var unknown=(parsed.outStack||[]).filter(function(e){return e instanceof AscCommonExcel.cUnknownFunction;});
  if(unknown.length){reply(false,'bad_formula',{cell:at,formula:text.slice(0,200),why:'function',function:String(unknown[0].name)});return;}}}
edit(function(){if(has(args.sheet))sh.SetActive();var n=0,f=0,width=0;
  for(var r=0;r<args.rows.length;r++){var row=args.rows[r]||[];width=Math.max(width,row.length);
    for(var c=0;c<row.length;c++){var v=row[c];if(v===null||v===undefined)continue;v=String(v);
      sh.GetRangeByNumber(start.r+r,start.c+c).SetValue(v);n++;if(v.charAt(0)==='=')f++;}}
  return {sheet:sh.GetName(),cells:n,formulas:f,start:name(start.r,start.c),end:name(start.r+args.rows.length-1,start.c+Math.max(width,1)-1)};},'cells_set');
)JS";

// Borders: ApiRange.SetBorders only adds lines (a "None" side is skipped when it is merged into
// the cell's own), so borders:false clears every line of the range the way 无边框 does
// (Range.setBorder(null)), and the sides given are drawn after it: borders:false with
// borderTop, borderBottom and borderInsideH leaves horizontal lines only. Merging keeps one
// value, so a range with more than its first cell filled is not merged (nothing is lost);
// merging what is already merged as asked changes nothing.
const char* const kCellsFormatScript = R"JS(
var box=area(args.range);if(!box){reply(false,'bad_address',{range:args.range});return;}
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
if(bool(args.merge)){var filled=[];for(var mr=box.r1;mr<=box.r2;mr++)for(var mc=box.c1;mc<=box.c2;mc++)
    if((mr!==box.r1||mc!==box.c1)&&valueAt(sh.worksheet,mr,mc)!=='')filled.push(name(mr,mc));
  if(filled.length){reply(false,'merge_would_lose',{range:boxName(box),filled:filled.slice(0,10)});return;}}
edit(function(){if(has(args.sheet))sh.SetActive();var g=sh.GetRange(boxName(box)),ws=sh.worksheet;
  if(has(args.gridlines))sh.SetDisplayGridlines(bool(args.gridlines));
  if(has(args.merge)){var done=ws.getMergedByCell(box.r1,box.c1);
    if(bool(args.merge)){if(!done||done.r1!==box.r1||done.c1!==box.c1||done.r2!==box.r2||done.c2!==box.c2)g.Merge(false);}
    else g.UnMerge();}
  if(has(args.bold))g.SetBold(bool(args.bold));
  if(has(args.italic))g.SetItalic(bool(args.italic));
  if(has(args.font))g.SetFontName(String(args.font));
  if(has(args.fontSize))g.SetFontSize(+args.fontSize);
  if(has(args.fill)){if(args.fill==='none')g.SetFillColor('No Fill');else{var b=rgb(args.fill);g.SetFillColor(C.CreateColorFromRGB(b[0],b[1],b[2]));}}
  if(has(args.align))g.SetAlignHorizontal(args.align);
  if(has(args.verticalAlign))g.SetAlignVertical(String(args.verticalAlign));
  if(has(args.numberFormat))g.SetNumberFormat(String(args.numberFormat));
  var line=has(args.borderColor)?rgb(args.borderColor):[0,0,0],ink=function(){return C.CreateColorFromRGB(line[0],line[1],line[2]);};
  if(has(args.borders)){if(bool(args.borders))g.SetBorders('All','Thin',ink());else g.range.setBorder(null);}
  var sides={borderTop:'Top',borderBottom:'Bottom',borderLeft:'Left',borderRight:'Right',borderInsideH:'InsideHorizontal',borderInsideV:'InsideVertical'},
    weights={thin:'Thin',medium:'Medium',thick:'Thick',double:'Double'};
  for(var key in sides)if(has(args[key])&&weights[args[key]])g.SetBorders(sides[key],weights[args[key]],ink());
  if(has(args.wrap))g.SetWrap(bool(args.wrap));
  // Every other row (the 2nd, 4th... of the range) lightly filled, the rest left as they are.
  if(has(args.bandFill)){var t=rgb(args.bandFill);for(var br=box.r1+1;br<=box.r2;br+=2)
    sh.GetRange(name(br,box.c1)+':'+name(br,box.c2)).SetFillColor(C.CreateColorFromRGB(t[0],t[1],t[2]));}
  if(has(args.color)){var c=rgb(args.color);g.SetFontColor(C.CreateColorFromRGB(c[0],c[1],c[2]));}
  if(has(args.rowHeight))g.SetRowHeight(+args.rowHeight);
  return {cells:(box.r2-box.r1+1)*(box.c2-box.c1+1),range:name(box.r1,box.c1)+':'+name(box.r2,box.c2)};},'formatted');
)JS";

// Column widths to fit what is in the range's rows only (ApiRange.AutoFit measures whole
// columns, so a title above a table widened its first column: the worksheet view's own fit
// takes the rows), then a character and a half more: a width the view finds just enough
// printed dates as ######## (measured 2026-12-05), and numbers ran into the right line (the
// aesthetic acceptance report asked for 1.3-1.5, 2026-12-06). A column that would grow wider
// than about 50 characters stays at 50 and wraps its text instead, and a row whose long text
// wraps there goes back to the automatic height (a row height set by cells.format would cut
// the second line off). A column the fit left at the sheet's default has no width of its own
// (-1), so it is read from the view rather than set to 0. The view's fit opens no undo step
// of its own inside edit()'s transaction.
const char* const kCellsFitScript = R"JS(
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,box=has(args.range)?area(args.range):usedOf(ws);if(!box){reply(false,'bad_address',{range:args.range});return;}
edit(function(){if(has(args.sheet))sh.SetActive();
  var view=ws.workbook&&ws.workbook.oApi&&ws.workbook.oApi.wb&&ws.workbook.oApi.wb.getWorksheet(ws.getIndex());
  if(view&&typeof view._autoFitColumnsWidth==='function'&&window.Asc&&Asc.Range)view._autoFitColumnsWidth([new Asc.Range(box.c1,box.r1,box.c2,box.r2)]);
  else sh.GetRange(boxName(box)).AutoFit(false,true);
  var capped=[],tall={};
  for(var c=box.c1;c<=box.c2;c++){var w=ws.getColWidth(c);
    if(!(w>0)&&view&&typeof ws.charCountToModelColWidth==='function')w=ws.charCountToModelColWidth(view.getColumnWidthInSymbols(c));
    if(!(w>0))continue;
    var label=valueAt(ws,box.r1,c);
    // 给千分位、货币符号和公式重算后的大数留出空间，不依赖当前缓存值的宽度。
    var amount=/金额|单价|营收|销售额|利润|毛利|成本|预算|收入|费用|余额|MRR|ARR|KPI|[¥￥]/i.test(label);
    var width=Math.max(w+(amount||w>=12?3:1.5),amount?18:0);
    if(width>50){sh.SetColumnWidth(c,50);
    sh.GetRange(name(box.r1,c)+':'+name(box.r2,c)).SetWrap(true);capped.push(letterOf(c));
      for(var r=box.r1;r<=box.r2;r++){var text=valueAt(ws,r,c),shown=0;for(var k=0;k<text.length;k++)shown+=text.charCodeAt(k)>=0x2E80?2:1;
        if(shown>48&&ws.getRowCustomHeight(r))tall[r]=true;}}else sh.SetColumnWidth(c,width);}
  var grown=[];for(var tr in tall){ws.setRowBestFit(true,AscCommonExcel.oDefaultMetrics.RowHeight,+tr,+tr);grown.push(+tr+1);}
  return {range:boxName(box),columns:box.c2-box.c1+1,capped:capped,rowsAuto:grown};},'fitted');
)JS";

// Printing scaled so all the columns fit `pagesWide` pages across (1 by default), as many pages
// down as it takes; 0 back to 100%. Through the worksheet view, the way 页面设置 > 缩放 does
// (setPrintScale; fitToHeight is 1 unless set, which would squeeze a long table onto one page).
const char* const kSheetPrintFitScript = R"JS(
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,pages=has(args.pagesWide)?+args.pagesWide:1;
var view=ws.workbook&&ws.workbook.oApi&&ws.workbook.oApi.wb&&ws.workbook.oApi.wb.getWorksheet(ws.getIndex());
if(!view||typeof view.setPrintScale!=='function'){reply(false,'editor_not_ready',null);return;}
edit(function(){if(has(args.sheet))sh.SetActive();
  if(has(args.landscape))sh.SetPageOrientation(bool(args.landscape)?'xlLandscape':'xlPortrait');
  view.setPrintScale(pages,0,100);
  var setup=ws.PagePrintOptions.pageSetup;
  return {sheet:sh.GetName(),pagesWide:setup.asc_getFitToWidth(),pagesTall:setup.asc_getFitToHeight(),scale:setup.asc_getScale()};},'print_fit');
)JS";

// Sorting rows by one column (ApiRange.SetSort, the way 数据 > 排序 does); a header row stays on top.
const char* const kCellsSortScript = R"JS(
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,box=rangeOf(ws,args.range);if(!box){reply(false,'bad_address',{range:args.range});return;}
if(has(args.keys)){
 var items=Array.isArray(args.keys)?args.keys:String(args.keys).split(','), cols=[];
 for(var j=0;j<items.length;j++){var p=String(items[j]).trim().split(':'),c=columnIn(ws,box,p[0]);if(c<box.c1||c>box.c2){reply(false,'no_column',{column:p[0]});return;}cols.push({c:c,order:p[1]==='desc'?'xlDescending':'xlAscending'});}
 var head=headerOf(ws,box,has(args.hasHeader)?args.hasHeader:args.header);
 edit(function(){if(has(args.sheet))sh.SetActive();var range=sh.GetRange(boxName(box));function sort(part){var a=[];part.forEach(function(k){a.push(name(box.r1,k.c),k.order);});while(a.length<6)a.push(null);a.push(head?'xlYes':'xlNo','xlSortColumns');range.SetSort.apply(range,a);}
 if(cols.length>3)sort(cols.slice(3));sort(cols.slice(0,3));return {sheet:ws.getName(),range:boxName(box),keys:items.join(', '),rows:box.r2-box.r1+(head?0:1)};},'sorted');return;
}
var kc=columnIn(ws,box,args.by);if(kc<0){reply(false,'no_column',{by:args.by});return;}
if(kc<box.c1||kc>box.c2){reply(false,'outside_range',{by:args.by,range:boxName(box)});return;}
var header=headerOf(ws,box,has(args.hasHeader)?args.hasHeader:args.header),top=box.r1+(header?1:0),desc=args.order==='desc';
if(box.r2-top<1){reply(false,'too_few_rows',{range:boxName(box)});return;}
edit(function(){if(has(args.sheet))sh.SetActive();
  sh.GetRange(boxName(box)).SetSort(name(box.r1,kc),desc?'xlDescending':'xlAscending',null,null,null,null,header?'xlYes':'xlNo');
  var keys=[];for(var r=top;r<=box.r2;r++)keys.push(valueAt(ws,r,kc));
  if(keys.every(numeric))for(var i=1;i<keys.length;i++)if(desc?Number(keys[i])>Number(keys[i-1]):Number(keys[i])<Number(keys[i-1]))return {refused:'not_sorted',range:boxName(box)};
  return {sheet:ws.getName(),range:boxName(box),by:letterOf(kc),order:desc?'desc':'asc',header:header,rows:box.r2-top+1,first:keys.slice(0,5)};},'sorted');
)JS";

// Filtering (ApiRange.SetAutoFilter): the rows that do not fit are hidden, not deleted.
const char* const kCellsFilterScript = R"JS(
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,ref=ws.AutoFilter&&ws.AutoFilter.Ref,box=ref?{r1:ref.r1,c1:ref.c1,r2:ref.r2,c2:ref.c2}:rangeOf(ws,args.range);
if(!box){reply(false,'bad_address',{range:args.range});return;}
if(!has(args.column)){
  var target=area(args.range);
  if(!target||target.r2<=target.r1){reply(false,'too_few_rows',{range:args.range});return;}
  // SetAutoFilter 无参数是开关。重复执行不能撤销已有筛选，或清空用户的条件。
  var existing=ref,parts=ws.TableParts||[];
  for(var p=0;p<parts.length;p++){
    var part=parts[p].Ref;
    if(part&&!(target.c2<part.c1||target.c1>part.c2||target.r2<part.r1||target.r1>part.r2)){
      if(!parts[p].AutoFilter){reply(false,'filter_conflict',null);return;}
      existing=part;break;
    }
  }
  if(existing){var same=boxName(existing)===boxName(target);
    reply(same,same?'filter_enabled':'filter_conflict',{range:boxName(existing)});return;}
  edit(function(){if(has(args.sheet))sh.SetActive();
    var range=sh.GetRange(boxName(target));
    // 当前 SDK 的无参数 SetAutoFilter 在新建后还会按未定义的列号清条件。
    if(ws.autoFilters&&typeof ws.autoFilters.addAutoFilter==='function'&&range.range&&typeof range._checkProtection==='function'){
      if(!range._checkProtection())return {refused:'not_filtered'};
      ws.autoFilters.addAutoFilter(null,range.range.bbox);
    }else range.SetAutoFilter();
    var current=ws.AutoFilter&&ws.AutoFilter.Ref;
    return current?{range:boxName(current)}:{refused:'not_filtered'};},'filter_enabled');
  return;
}
var kc=columnIn(ws,box,args.column);if(kc<0){reply(false,'no_column',{column:args.column});return;}
if(kc<box.c1||kc>box.c2){reply(false,'outside_range',{column:args.column,range:boxName(box)});return;}
if(box.r2<=box.r1){reply(false,'too_few_rows',{range:boxName(box)});return;}
var field=kc-box.c1+1,values=args.values||[];
edit(function(){if(has(args.sheet))sh.SetActive();var g=sh.GetRange(boxName(box));
  if(values.length)g.SetAutoFilter(field,values.map(String),'xlFilterValues');
  else if(has(args.top))g.SetAutoFilter(field,String(args.top),'xlTop10Items');
  else if(has(args.bottom))g.SetAutoFilter(field,String(args.bottom),'xlBottom10Items');
  else g.SetAutoFilter(field,String(args.condition).trim());
  var now=ws.AutoFilter&&ws.AutoFilter.Ref,hidden=0,rows=0;if(!now)return {refused:'not_filtered'};
  for(var r=now.r1+1;r<=now.r2;r++){rows++;if(ws.getRowHidden(r))hidden++;}
  return {sheet:ws.getName(),range:boxName(now),column:letterOf(kc),rows:rows,shown:rows-hidden,hidden:hidden};},'filtered');
)JS";

const char* const kCellsClearFilterScript = R"JS(
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,ref=ws.AutoFilter&&ws.AutoFilter.Ref;if(!ref){reply(false,'no_filter',{sheet:ws.getName()});return;}
var box={r1:ref.r1,c1:ref.c1,r2:ref.r2,c2:ref.c2};
edit(function(){if(has(args.sheet))sh.SetActive();sh.GetRange(boxName(box)).SetAutoFilter();
  var hidden=0;for(var r=box.r1+1;r<=box.r2;r++)if(ws.getRowHidden(r))hidden++;
  return {sheet:ws.getName(),range:boxName(box),hidden:hidden};},'unfiltered');
)JS";

// Removing repeated rows (ApiRange.RemoveDuplicates, as 数据 > 删除重复项 does): the first stays.
const char* const kCellsRemoveDuplicatesScript = R"JS(
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,box=rangeOf(ws,args.range);if(!box){reply(false,'bad_address',{range:args.range});return;}
if(box.r2<=box.r1){reply(false,'too_few_rows',{range:boxName(box)});return;}
var columns=null;if(args.columns&&args.columns.length){columns=[];for(var i=0;i<args.columns.length;i++){var c=columnIn(ws,box,args.columns[i]);
  if(c<box.c1||c>box.c2){reply(false,'outside_range',{column:args.columns[i],range:boxName(box)});return;}columns.push(c-box.c1+1);}}
var header=headerOf(ws,box,args.header);
edit(function(){if(has(args.sheet))sh.SetActive();var removed=sh.GetRange(boxName(box)).RemoveDuplicates(columns||undefined,header?'xlYes':'xlNo');
  if(removed===null||removed===undefined)return {refused:'cannot_dedupe',range:boxName(box)};
  if(removed===0)return {code:'no_duplicates',range:boxName(box)};
  return {sheet:ws.getName(),range:boxName(box),removed:removed,header:header};},'deduped');
)JS";

// 默认在已用区域下方左对齐，右置时沿用原来的起点。后续图表避开已有图形。
// A single series needs no legend; a pie's legend names its slices.
const char* const kChartAddScript = R"JS(
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,areas=String(args.range||'').split(',').map(function(t){return area(t.trim());});
if(!areas.length||areas.some(function(b){return !b;})){reply(false,'bad_address',{range:args.range});return;}
var types={column:'ColumnClustered',bar:'BarClustered',line:'LineMarkers',pie:'Pie',doughnut:'Doughnut',area:'Area',scatter:'XYScatter'};
var kind=has(args.type)?args.type:'column',type=types[kind];if(!type){reply(false,'bad_chart_type',{type:args.type});return;}
var all={r1:1e9,c1:1e9,r2:-1,c2:-1};areas.forEach(function(b){all.r1=Math.min(all.r1,b.r1);all.c1=Math.min(all.c1,b.c1);all.r2=Math.max(all.r2,b.r2);all.c2=Math.max(all.c2,b.c2);});
if(all.r2===all.r1&&all.c2===all.c1){reply(false,'too_few_cells',{range:args.range});return;}
var quote="'"+ws.getName().replace(/'/g,"''")+"'!",abs=function(b){return '$'+letterOf(b.c1)+'$'+(b.r1+1)+':$'+letterOf(b.c2)+'$'+(b.r2+1);};
var ref=areas.map(function(b){return quote+abs(b);}).join(',');
var inRows=areas.length===1&&(all.c2-all.c1)>(all.r2-all.r1);
// 以真实单元格宽度（毫米）计算并排所需空间。单锚点图形在调列宽后 to 可能过时。
var used=usedOf(ws),right=args.placement==='right',metrics=AscCommonExcel.oDefaultMetrics;
var colWidth=function(c){
  if(ws.getColHidden(c))return 0;
  var width=ws.getColWidth(c);
  return ws.modelColWidthToColWidth(width>0?width:metrics.ColWidthChars)*AscCommon.g_dKoef_pix_to_mm;
};
var nextVisible=function(index,count,max,hidden){
  while(index<max&&(count||hidden(index))){if(!hidden(index))count--;index++;}
  return index;
};
var afterCol=function(c){return nextVisible(c+1,1,16384,function(i){return ws.getColHidden(i);});};
var afterRow=function(r){return nextVisible(r+1,2,1048576,function(i){return ws.getRowHidden(i);});};
var lastCol=Math.max(used.c2,all.c2),lastRow=Math.max(used.r2,all.r2);
var col=right?afterCol(lastCol):0,row=right?all.r1:afterRow(lastRow);
var drawings=ws.Drawings||[],bounds=[],tableWidth=0;
for(var i=0;i<=lastCol&&i<16384;i++)tableWidth+=colWidth(i);
for(var i=0;i<drawings.length;i++){
  var d=drawings[i],to=d&&d.to;
  if(!d||!d.from||!to){reply(false,'chart_space',null);return;}
  var actual=d.ext&&d.ext.cx>0&&d.ext.cy>0&&typeof d.calculateModelTo==='function'?d.calculateModelTo():to;
  var edge={c:Math.max(to.col,actual.col),r:Math.max(to.row,actual.row)};
  if(!isFinite(edge.c)||!isFinite(edge.r)||edge.c<d.from.col||edge.r<d.from.row){reply(false,'chart_space',null);return;}
  bounds.push(edge);
}
// 右置一律在数据右侧。下置优先在表宽内排两张，放不下时移到所有相交图形下方。
var widthMM=Math.min(178,Math.max(120,tableWidth)),pairWidth=0;
if(!right&&tableWidth>=210){
  var before=0;
  for(var c=0;c<=lastCol;c++){
    var gap=colWidth(c);
    if(gap>0)pairWidth=Math.max(pairWidth,Math.min(before,tableWidth-before-gap));
    before+=gap;
    if(before>=tableWidth/2)break;
  }
  if(pairWidth>=105)widthMM=Math.min(150,pairWidth-1);
}
var endColumn=function(start){
  var left=widthMM;
  for(var c=start;c<16384;c++){left-=colWidth(c);if(left<=0)return c;}
  return 16384;
};
bounds.sort(function(a,b){return a.r-b.r;});
for(var i=0;i<bounds.length;i++){
  var edge=bounds[i];
  if(edge.c<col-1&&!ws.getColHidden(col-1))continue;
  var next=afterCol(edge.c);
  if(col>=next)continue;
  var below=afterRow(edge.r);
  if(row>=below)continue;
  if(!right&&endColumn(next)<=lastCol)col=next;
  else {row=below;if(!right)col=0;}
}
var compact=!right&&row<=14&&(kind==='column'||kind==='line'),heightEMU=compact?2380000:3200000;
var remainingMM=heightEMU/36000;
for(var r=row;r<1048576&&remainingMM>0;r++){
  if(ws.getRowHidden(r))continue;
  var height=ws.getRowHeight(r);
  remainingMM-=AscCommonExcel.convertPtToPx(height>0?height:metrics.RowHeight)*AscCommon.g_dKoef_pix_to_mm;
}
if(!(remainingMM<=0)||endColumn(col)>=16384){reply(false,'chart_space',null);return;}
var palette=args.colors||args.styleColors||ws.openOfficeChartColors||args.defaultColors;
edit(function(){if(has(args.sheet))sh.SetActive();
  var chart=sh.AddChart(ref,inRows,type,2,Math.round(widthMM*36000),heightEMU,col,0,row,0);
  if(!chart)return {refused:'no_chart'};
  if(args.styleColors)ws.openOfficeChartColors=args.styleColors;
  var series=chart.GetAllSeries?chart.GetAllSeries().length:0,round=kind==='pie'||kind==='doughnut';
  if(typeof C.CreateNoFill==='function'){
    if(typeof chart.SetFill==='function')chart.SetFill(C.CreateNoFill());
    if(typeof chart.SetPlotAreaFill==='function')chart.SetPlotAreaFill(C.CreateNoFill());
    if(typeof C.CreateStroke==='function'){
      if(typeof chart.SetOutLine==='function')chart.SetOutLine(C.CreateStroke(0,C.CreateNoFill()));
      if(typeof chart.SetPlotAreaOutLine==='function')chart.SetPlotAreaOutLine(C.CreateStroke(0,C.CreateNoFill()));
    }
  }
  if(typeof C.CreateSolidFill==='function'&&typeof C.CreateRGBColor==='function'){
    if(!round&&typeof chart.SetMajorHorizontalGridlines==='function'&&typeof C.CreateStroke==='function')
      chart.SetMajorHorizontalGridlines(C.CreateStroke(6350,C.CreateSolidFill(C.CreateRGBColor(226,232,240))));
    var seriesFill=function(index){var tone=rgb(palette[index%palette.length]);
      return C.CreateSolidFill(C.CreateRGBColor(tone[0],tone[1],tone[2]));};
    for(var j=0;j<series;j++){
      if(typeof chart.SetSeriesFill==='function')chart.SetSeriesFill(seriesFill(j),j,false);
      if(typeof chart.SetSeriesOutLine==='function'&&typeof C.CreateStroke==='function'&&typeof C.CreateNoFill==='function')
        chart.SetSeriesOutLine(kind==='line'?C.CreateStroke(25400,seriesFill(j)):C.CreateStroke(0,C.CreateNoFill()),j,false);
    }
    if(round&&series&&typeof chart.SetDataPointFill==='function'){
      var count=inRows?all.c2-all.c1:all.r2-all.r1;
      for(var k=0;k<Math.min(count,500);k++)chart.SetDataPointFill(seriesFill(k),0,k,false);
    }
  }
  // No title given: one series is named by its header ("销售额"), the way a person would title it.
  var title=has(args.title)?String(args.title):'';
  if(!title&&series===1&&!inRows){var last=areas[areas.length-1],head=valueAt(ws,last.r1,last.c2).trim();if(head&&!numeric(head))title=head;}
  if(title)chart.SetTitle(title,title.length>24?20:24,true);
  chart.SetLegendPos(round?'right':series<=1?'none':'bottom');
  if((round||series>1)&&chart.SetLegendFontSize)chart.SetLegendFontSize(18);
  if(!round&&chart.SetHorAxisLabelsFontSize)chart.SetHorAxisLabelsFontSize(18);
  if(!round&&chart.SetVertAxisLabelsFontSize)chart.SetVertAxisLabelsFontSize(18);
  return {sheet:ws.getName(),type:kind,range:areas.map(boxName).join(','),at:name(row,col),series:series,title:title,charts:sh.GetAllCharts().length};},'chart_added');
)JS";

const char* const kSheetAddScript = R"JS(
var title=String(args.name||'').trim();
if(!sheetName(title)){reply(false,'bad_sheet_name',{name:args.name});return;}
if(C.GetSheet(title)){reply(false,'sheet_exists',{name:title});return;}
edit(function(){var list=C.GetSheets();if(list.length)list[list.length-1].SetActive(); // a new sheet goes last
  C.AddSheet(title);var made=C.GetSheet(title);if(!made)return {refused:'not_added',name:title};
  made.SetActive();return {name:title,sheets:C.GetSheets().map(function(s){return s.GetName();})};},'sheet_added');
)JS";

const char* const kSheetRenameScript = R"JS(
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var title=String(args.name||'').trim(),before=sh.GetName();
if(!sheetName(title)){reply(false,'bad_sheet_name',{name:args.name});return;}
if(title===before){reply(false,'unchanged_name',{name:title});return;}
if(C.GetSheet(title)){reply(false,'sheet_exists',{name:title});return;}
edit(function(){sh.SetName(title);if(sh.GetName()!==title)return {refused:'not_renamed',name:title};return {before:before,name:title};},'sheet_renamed');
)JS";

// Presentations, through the editor's presentation builder API (AscBuilder.Slide.Api).
const char* const kSlideHelpers = R"JS(
var S=window.AscBuilder&&AscBuilder.Slide&&AscBuilder.Slide.Api;
if(!S){reply(false,'editor_not_ready',null);return;}
var kindOf=function(shape){try{var ph=shape.GetPlaceholder&&shape.GetPlaceholder();return ph?String(ph.GetType()):'';}catch(x){return '';}};
var isTitle=function(k){return k==='title'||k==='ctrTitle';};
var isBody=function(k){return k==='body'||k==='unknown'||k==='object';};
var linesOf=function(shape){var dc=shape.GetDocContent&&shape.GetDocContent();if(!dc)return [];var out=[];
  for(var i=0;i<dc.GetElementsCount();i++){var e=dc.GetElement(i);if(e&&e.GetText){
    var t=String(e.GetText({Numbering:false})).replace(/[\r\n]+$/,'').replace(/^[\u2022\u00B7\u25AA\u25E6\u25CF\u25A0\u2013\u2014]\s*/,'');
    if(t.trim()!=='')out.push(t);}}return out;};
// 只允许替换空占位符页，无法确认内容时保留原页。
var blankSlide=function(sl){
  try{
    var shapes=sl.GetAllShapes(),notes=sl.GetNotesPage();
    if(notes&&String(notes.GetBodyShapeText()||'').trim())return false;
    if(sl.GetAllDrawings().length!==shapes.length||sl.GetAllTables().length||sl.GetAllCharts().length||
       sl.GetAllImages().length||sl.GetAllOleObjects().length)return false;
    var raw=sl.Slide;
    if(raw&&(raw.cSld.spTree.length!==shapes.length||raw.cSld.Bg||
        (raw.slideComments&&raw.slideComments.comments&&raw.slideComments.comments.length)))return false;
    return shapes.every(function(sh){
      var k=kindOf(sh);
      return (isTitle(k)||k==='subTitle'||isBody(k))&&!linesOf(sh).length;
    });
  }catch(e){return false;}
};
function paintChart(ch,v,count,type,categories){
  function solid(hex){var n=parseInt(hex.slice(1),16);return S.CreateSolidFill(S.CreateRGBColor(n>>16,(n>>8)&255,n&255));}
  var none=S.CreateStroke(0,S.CreateNoFill()),colors=[v.accent,v.accent2,v.accent3];
  if(typeof ch.SetShadow==='function')ch.SetShadow(null);
  if(typeof ch.SetFill==='function')ch.SetFill(S.CreateNoFill());
  if(typeof ch.SetOutLine==='function')ch.SetOutLine(none);
  if(typeof ch.SetPlotAreaFill==='function')ch.SetPlotAreaFill(S.CreateNoFill());
  if(typeof ch.SetPlotAreaOutLine==='function')ch.SetPlotAreaOutLine(none);
  if(typeof ch.SetMajorHorizontalGridlines==='function'&&type!=='pie')
    ch.SetMajorHorizontalGridlines(S.CreateStroke(4763,solid(v.chartGrid)));
  if(type!=='pie'&&ch.SetMajorVerticalGridlines)ch.SetMajorVerticalGridlines(none);
  // 原生图表默认使用浅色主题的深灰轴标签，在深底上不可读。
  if(type!=='pie'&&ch.Chart&&ch.Chart.chart&&ch.Chart.chart.plotArea){
    var plot=ch.Chart.chart.plotArea;
    ch.SetHorAxisLabelsFontSize(26);
    ch.SetVertAxisLabelsFontSize(24);
    [plot.getHorizontalAxis(),plot.getVerticalAxis()].forEach(function(axis){
      if(!axis||!axis.txPr||!axis.txPr.content)return;
      var p=axis.txPr.content.Content[0],pr=p.Pr.Copy();
      if(pr.DefaultRunPr){pr.DefaultRunPr.Unifill=solid(v.muted).UniFill;p.Set_Pr(pr);}
    });
  }
  for(var i=0;i<count;i++){
    if(typeof ch.SetSeriesFill==='function')ch.SetSeriesFill(solid(colors[i%3]),i,false);
    if(ch.SetSeriesOutLine)ch.SetSeriesOutLine(type==='lineNormal'?S.CreateStroke(25400,solid(colors[i%3])):none,i,false);
  }
  var pie=type==='pie';
  if((pie||type==='bar'&&count===1)&&ch.SetDataPointFill){
    if(!categories&&ch.Chart&&ch.Chart.getAllSeries){
      var series=ch.Chart.getAllSeries()[0];categories=series&&series.getNumPts?series.getNumPts().length:0;
    }
    var tones=pie?colors.concat([v.muted,v.dark?v.bodyInk:v.primary]):[v.muted,v.accent,v.accent3,v.accent2];
    for(var k=0;k<categories;k++)ch.SetDataPointFill(solid(tones[k%tones.length]),0,k,false);
  }
  if(ch.SetLegendPos)ch.SetLegendPos(count>1||pie?'bottom':'none');
  if((count>1||pie)&&ch.SetLegendFontSize){
    ch.SetLegendFontSize(22);
    var legend=ch.Chart&&ch.Chart.chart&&ch.Chart.chart.legend;
    if(legend&&legend.txPr&&legend.txPr.content){
      var para=legend.txPr.content.Content[0],pr=para.Pr.Copy();
      if(pr.DefaultRunPr){pr.DefaultRunPr.Unifill=solid(v.bodyInk).UniFill;para.Set_Pr(pr);}
    }
  }
}
function tableHeading(v){return v.coverStyle==='frame'?v.onPrimary:v.dark?v.accent:v.primary;}
function paintCell(cell,r,rows,v,fill){
  var line=v.dark?v.muted:v.primary,head=v.coverStyle==='frame'?v.primary:v.dark?v.cardElevated:v.cardBg;
  cell.SetShd(fill(r===0?head:r%2?v.canvas:v.cardBg));
  // 表格宽度以毫米计，形状描边则以 EMU 计。
  cell.SetCellBorderLeft('none',0,S.CreateNoFill());
  cell.SetCellBorderRight('none',0,S.CreateNoFill());
  cell.SetCellBorderTop(r?'none':'single',r?0:.55,r?S.CreateNoFill():fill(line));
  cell.SetCellBorderBottom('single',r===rows-1 ? .55:r===0 ? .32:.12,fill(!r||r===rows-1?line:v.border));
}
var setLines=function(shape,lines){var dc=shape.GetDocContent();dc.RemoveAllElements();
  var first=dc.GetElementsCount()>0?dc.GetElement(0):null;
  for(var i=0;i<lines.length;i++){if(i===0&&first){first.AddText(String(lines[0]));continue;}var p=S.CreateParagraph();p.AddText(String(lines[i]));dc.Push(p);}};
var current=function(){try{return api.WordControl.m_oLogicDocument.CurPage;}catch(x){return 0;}};
// A slide's parts: its placeholders; on a slide made of plain text boxes (no title placeholder),
// the first box with text is the title and the second the body, the way people read them.
var partsOf=function(slide){var shapes=slide.GetAllShapes(),parts={title:null,subtitle:null,body:null,others:[]},boxes=[];
  shapes.forEach(function(shape){var k=kindOf(shape);var dc=shape.GetDocContent&&shape.GetDocContent();if(!dc)return;
    if(isTitle(k)&&!parts.title)parts.title=shape;else if(k==='subTitle'&&!parts.subtitle)parts.subtitle=shape;
    else if(isBody(k)&&!parts.body)parts.body=shape;else if(!k&&linesOf(shape).length)boxes.push(shape);else parts.others.push(shape);});
  boxes=boxes.filter(function(sh){
    var m=/^oo:[^:]+:(title|splitTitle|subtitle|point):/.exec(sh.GetName());
    if(!m)return true;
    var key=m[1]==='point'?'body':m[1]==='splitTitle'?'title':m[1];
    if(parts[key])return true;
    parts[key]=sh;return false;
  });
  if(!parts.title&&!parts.subtitle&&!parts.body){parts.title=boxes.shift()||null;parts.body=boxes.shift()||null;}
  parts.others=parts.others.concat(boxes);return parts;};
)JS";

const char* const kSlideEditScript = R"JS(
var fillOf=function(hex){var n=parseInt(String(hex).replace('#',''),16);return S.CreateSolidFill(S.CreateRGBColor(n>>16,(n>>8)&255,n&255));};
var styleShape=function(sh,a){
  if(a.fillColor){if(typeof sh.SetFill==='function')sh.SetFill(fillOf(a.fillColor));else if(typeof sh.Fill==='function')sh.Fill(fillOf(a.fillColor));}
  var dc=sh.GetDocContent?sh.GetDocContent():sh.GetContent&&sh.GetContent();if(!dc)return;
  for(var j=0;j<dc.GetElementsCount();j++){var para=dc.GetElement(j);if(!para)continue;
    if(a.alignment&&typeof para.SetJc==='function')para.SetJc(a.alignment);
    for(var k=0;typeof para.GetElementsCount==='function'&&k<para.GetElementsCount();k++){
      var run=para.GetElement(k);if(!run)continue;
      if(a.fontFamily&&typeof run.SetFontFamily==='function')run.SetFontFamily(a.fontFamily);
      if(a.fontSizePt&&typeof run.SetFontSize==='function')run.SetFontSize(a.fontSizePt*2);
      if(a.textColor&&typeof run.SetFill==='function')run.SetFill(fillOf(a.textColor));
      if(typeof a.bold==='boolean'&&typeof run.SetBold==='function')run.SetBold(a.bold);
    }
  }
};
var titleShape=function(sh,parts){var name=sh.GetName?sh.GetName():'';return !!(parts.title&&sh.GetInternalId()===parts.title.GetInternalId())||/^oo:[^:]+:(title|leftTitle|rightTitle)(:|$)/.test(name);};
var p=S.GetPresentation(),count=p.GetSlidesCount(),page=(args.slide||1)-1,pages=[],selected=[];
if(args.operation!=='slides.theme'&&(page<0||page>=count)){reply(false,'slide_not_found',null);return;}
if(args.operation==='slides.theme'){
  var range=args.slides||'all';
  if(range==='all'){for(var i=0;i<count;i++)pages.push(i);}
  else {var bad=false;range.split(',').forEach(function(part){var ends=part.split('-'),lo=+ends[0],hi=+(ends[1]||ends[0]);if(hi>count)bad=true;for(var n=lo;n<=hi;n++)if(pages.indexOf(n-1)<0)pages.push(n-1);});if(bad){reply(false,'slide_not_found',null);return;}}
}
if(args.operation==='slide.styleElement'){
  var slide=p.GetSlideByIndex(page),parts=partsOf(slide),target=args.target||'all';
  selected=slide.GetAllShapes().filter(function(sh){var title=titleShape(sh,parts);return target==='all'||(target==='title'?title:!title&&!!(sh.GetDocContent&&sh.GetDocContent()));});
  if(args.index){if(args.index>selected.length){reply(false,'element_not_found',null);return;}selected=[selected[args.index-1]];}
  if(!selected.length){reply(false,'element_not_found',null);return;}
}
edit(function(){
  if(args.operation==='slides.theme'){
    var palettes={businessBlue:['#F8FAFC','#0F2942','#334155','#1D4ED8'],darkTech:['#0F172A','#F8FAFC','#CBD5E1','#38BDF8'],warmEditorial:['#FAF7F2','#292524','#57534E','#B45309'],emeraldClean:['#F4FAF7','#064E3B','#334155','#059669']};
    var colors=palettes[args.palette||'businessBlue']||palettes.businessBlue;
    var v=args.visual;
    var fontOnly=args.fontFamily&&!args.palette&&!args.backgroundColor&&!args.titleColor&&!args.bodyColor&&!args.accentColor;
    if(fontOnly){
      pages.forEach(function(i){
        var sl=p.GetSlideByIndex(i);
        sl.GetAllShapes().forEach(function(sh){styleShape(sh,{fontFamily:args.fontFamily});});
        sl.GetAllTables().forEach(function(t){
          for(var r=0;r<t.GetRowsCount();r++)for(var c=0;c<t.GetRow(r).GetCellsCount();c++)
            t.GetRow(r).GetCell(c).GetContent().GetRange().SetFontFamily(args.fontFamily);
        });
      });
      return {slides:pages.length,fontFamily:args.fontFamily};
    }
    pages.forEach(function(i){
      var sl=p.GetSlideByIndex(i),parts=partsOf(sl),cover=i===0;
      var inverseEnd=v&&v.coverStyle==='split'&&sl.GetAllShapes().some(function(sh){return /^oo:(ending|summary):/.test(sh.GetName());});
      sl.SetBackground(fillOf(args.backgroundColor||(inverseEnd?v.primary:v?v.canvas:colors[0])));
      sl.GetAllShapes().forEach(function(sh){
        if(typeof sh.SetShadow==='function')sh.SetShadow(null);
        var title=titleShape(sh,parts),role=(sh.GetName()||'').split(':')[2]||'',hasText=linesOf(sh).length;
        var a={fontFamily:args.fontFamily,textColor:title?(args.titleColor||colors[1]):(args.bodyColor||colors[2])};
        if(v){
          var hero=title&&cover,muted=/^(footer|subtitle|pageLabel|note|detail|card\d+detail)$/.test(role);
          a.fontFamily=args.fontFamily||(title?v.headingFont:v.bodyFont);
          a.textColor=title?(args.titleColor||(v.dark?v.ink:v.primary)):(args.bodyColor||(muted?v.muted:v.ink));
          if(hasText){
            if(role==='splitTitle'||role==='overview'||role==='splitTag'||role==='inverse')a.textColor=v.onPrimary;
            if(role==='badgeText')a.textColor=v.ink;
            if(role==='seal')a.textColor='#FFFFFF';
            if(/tag$|^step\dlabel$/.test(role))a.textColor=/^oo:diagram:/.test(sh.GetName())?v.bodyInk:v.pillText;
            if(role==='connector')a.textColor=v.accent;
            if(role==='note'&&/^oo:metrics:/.test(sh.GetName()))a.textColor=v.highlight;
            if(role==='pointLead')a.textColor=v.ink;
            if(/value$|^eyebrow$|^number$/.test(role))a.textColor=v.accent;
            if(/^oo:cover:eyebrow:/.test(sh.GetName())&&v.coverStyle==='keynote')a.textColor=v.accent2;
            if(role==='number')a.textColor=/^oo:(summary|ending|agenda|bullets):/.test(sh.GetName())?(v.dark?v.canvas:'#FFFFFF'):v.ink;
            if(inverseEnd)a.textColor=role==='number'?v.primary:muted?v.onPrimaryMuted:v.onPrimary;
            if(!/^oo:/.test(sh.GetName())){
              a.fontSizePt=hero?36:title?26:cover?20:18;
              a.bold=title;
              if(!kindOf(sh)&&typeof sh.SetFill==='function')sh.SetFill(S.CreateNoFill());
            }
          }else if(!kindOf(sh)){
            a.fillColor=({card:v.cardBg,tint:v.cardElevated,rule:v.border,ring:v.cardElevated,pill:v.pillBg,node:v.cardElevated,coreNode:v.cardElevated,
                          panel:v.primary,green:v.accent2,orange:v.accent3})[role]||args.accentColor||v.accent;
            if(role==='ring'&&typeof sh.SetOutLine==='function')sh.SetOutLine(S.CreateStroke(9525,fillOf(v.border)));
            if(role==='card'&&sh.SetOutLine)sh.SetOutLine(S.CreateStroke(0,S.CreateNoFill()));
            if((role==='node'||role==='coreNode')&&sh.SetOutLine)
              sh.SetOutLine(S.CreateStroke(19050,fillOf(role==='coreNode'?v.accent2:v.accent)));
            if(inverseEnd&&role==='card')a.fillColor='#1B263C';
            if(inverseEnd&&role==='accent')a.fillColor='#96BBD8';
            if(role==='orbit'||role==='frame'){
              delete a.fillColor;sh.SetFill(S.CreateNoFill());sh.SetOutLine(S.CreateStroke(role==='orbit'?5715:9525,fillOf(v.border)));
            }
          }
        }else if(!kindOf(sh)&&!hasText)a.fillColor=args.accentColor||colors[3];
        styleShape(sh,a);
      });
      if(!v)return;
      sl.GetAllDrawings().forEach(function(obj){
        if(typeof obj.SetShadow==='function'&&!(obj.GetDocContent))obj.SetShadow(null);
      });
      sl.GetAllTables().forEach(function(tbl){
        if(typeof tbl.SetShadow==='function')tbl.SetShadow(null);
        for(var r=0;r<tbl.GetRowsCount();r++)for(var c=0;c<tbl.GetColumnsCount();c++){
          var cell=tbl.GetRow(r).GetCell(c);if(!cell)continue;
          paintCell(cell,r,tbl.GetRowsCount(),v,fillOf);
          styleShape(cell,{fontFamily:args.fontFamily||v.bodyFont,textColor:r?v.bodyInk:tableHeading(v),bold:r===0});
        }
      });
      sl.GetAllCharts().forEach(function(ch){
        paintChart(ch,v,typeof ch.GetAllSeries==='function'?ch.GetAllSeries().length:1,
                      typeof ch.GetChartType==='function'?ch.GetChartType():'');
      });
    });
    return {slides:pages.length};
  }
  var sl=p.GetSlideByIndex(page),emu=function(key,fallback){return Math.round((has(args[key])?args[key]:fallback)*360000);};
  if(args.operation==='slide.styleElement'){selected.forEach(function(sh){styleShape(sh,args);});return {slide:page+1,elements:selected.length};}
  if(args.operation==='slide.insertShape'){
    var sh=S.CreateShape(args.shapeType==='arrowRight'?'rightArrow':args.shapeType,emu('widthCm',8),emu('heightCm',3),args.fillColor?fillOf(args.fillColor):S.CreateNoFill(),S.CreateStroke(args.strokeColor?12700:0,args.strokeColor?fillOf(args.strokeColor):S.CreateNoFill()));
    sh.SetPosition(emu('xCm',3),emu('yCm',5));
    if(has(args.text)){var para=sh.GetDocContent().GetElement(0),run=S.CreateRun();run.AddText(args.text);run.SetFontSize(40);if(args.textColor)run.SetFill(fillOf(args.textColor));para.AddElement(run);}
    sl.AddObject(sh);sh.SetShadow(null);return {slide:page+1,shapeType:args.shapeType};
  }
  var data=args.rows.map(function(row){return String(row).split(/[|,，]/);}),headers=args.headers||[];
  if(headers.length)data.unshift(headers);
  var tbl=S.CreateTable(data.length,data[0].length);
  if(!sl.AddObject(tbl))throw new Error('无法插入幻灯片表格');
  if(typeof tbl.SetShadow==='function')tbl.SetShadow(null);
  for(var r=0;r<data.length;r++)for(var c=0;c<data[r].length;c++){
    var cell=tbl.GetRow(r).GetCell(c),dc=cell.GetContent(),para=dc.GetElement(0),run=S.CreateRun();run.AddText(String(data[r][c]));run.SetFontSize(32);
    if(headers.length&&r===0){run.SetBold(true);if(typeof cell.SetShd==='function')cell.SetShd(fillOf(args.headerFill||'#DBEAFE'));}
    para.AddElement(run);
  }
  // 先挂到目标页，再按实际内容设置行列尺寸和位置，避免 resize 重置变换。
  for(var j=0;j<data[0].length;j++)tbl.SetColumnWidth(j,Math.round(emu('widthCm',27)/data[0].length));
  for(var i=0;i<data.length;i++)tbl.GetRow(i).SetHeight(Math.round(emu('heightCm',9)/data.length));
  tbl.SetSize(emu('widthCm',27),emu('heightCm',9));
  tbl.SetPosition(emu('xCm',3),emu('yCm',5));
  return {slide:page+1,rows:data.length,columns:data[0].length};
},'slide_updated');
)JS";

const char* const kSlidesReadScript = R"JS(
var p=S.GetPresentation(),n=p.GetSlidesCount(),out=[];
for(var i=0;i<n;i++){var sl=p.GetSlideByIndex(i),parts=partsOf(sl),o={slide:i+1,title:'',body:[]},other=[];
  if(n===1)o.blank=blankSlide(sl);
  var semantic=false,pendingLead='';
  p.GetSlideByIndex(i).GetAllShapes().forEach(function(s){
    var m=/^oo:(cover|agenda|section|bullets|compare|metrics|bento|diagram|timeline|table|chart|summary|ending):([a-zA-Z0-9]+)(?::.+)?$/.exec(s.GetName());if(!m)return;
    semantic=true;o.layout=m[1];var key=m[2],lines=linesOf(s),value=lines.join(' ');if(!value)return;
    if(key==='seal'||key==='badgeText'||key==='number'||key==='overview'||key==='connector')return;
    if(key==='inverse'){if(o.layout!=='cover')return;key='footer';}
    if(key==='pointLead'){pendingLead=value;return;}
    if(key==='point'&&pendingLead){lines[0]=pendingLead+lines[0];pendingLead='';}
    if(key==='splitTitle')key='title';
    if(key==='splitTag')key='eyebrow';
    var step=/^step([0-3])(label|title|detail)$/.exec(key);
    if(step){if(!o.steps)o.steps=[];var t=+step[1];o.steps[t]=o.steps[t]||{};o.steps[t][step[2]]=value;
      if(step[2]!=='label')o.body.push(value);return;}
    if(key==='point'){o.points=(o.points||[]).concat(lines);o.body=o.body.concat(lines);return;}
    if(key==='leftPoint'||key==='rightPoint'){var list=key+'s';o[list]=(o[list]||[]).concat(lines);o.body=o.body.concat(lines);return;}
    var card=/^card([0-3])(value|label|title|tag|detail)$/.exec(key);
    if(card){if(!o.cards)o.cards=[];var j=+card[1];o.cards[j]=o.cards[j]||{};o.cards[j][card[2]]=value;o.body.push(value);return;}
    if(key!=='rule')o[key]=value;
  });
  sl.GetAllTables().forEach(function(tbl){
    var rows=[];
    for(var r=0;r<tbl.GetRowsCount();r++){
      var row=[];
      for(var c=0;c<tbl.GetColumnsCount();c++){
        var cell=tbl.GetRow(r).GetCell(c);
        row.push(cell?String(cell.GetContent().GetText()||'').trim():'');
      }
      rows.push(row);other.push(row.join(' / '));
    }
    if(rows.length){o.headers=rows.shift();o.rows=rows;}
  });
  sl.GetAllCharts().forEach(function(ch){
    if(typeof ch.GetChartType==='function')o.chartType=ch.GetChartType();
    // 读取可编辑图表的当前缓存，避免把创建时的旧值作为新材料。
    if(!ch.Chart||typeof ch.Chart.getAllSeries!=='function')return;
    o.series=[];o.categories=[];
    ch.Chart.getAllSeries().forEach(function(ser){
      if(!ser.getNumPts)return;
      var name=ser.getSeriesName?ser.getSeriesName():'',values=[];
      ser.getNumPts().forEach(function(pt,k){
        if(pt.val==null||pt.val===''||!isFinite(+pt.val))return;
        values.push(+pt.val);
        if(!o.series.length&&ser.getCatName)o.categories.push(ser.getCatName(pt.idx==null?k:pt.idx));
      });
      if(values.length){o.series.push({name:name,values:values});other.push(name+' '+values.join(' / '));}
    });
    if(o.categories.length)other.push(o.categories.join(' / '));
  });
  if(semantic){
    sl.GetAllShapes().forEach(function(sh){if(!/^oo:/.test(sh.GetName()))other=other.concat(linesOf(sh));});
    if(other.length)o.other=other;out.push(o);continue;
  }
  if(parts.title)o.title=linesOf(parts.title).join(' ');
  if(parts.subtitle){var st=linesOf(parts.subtitle);if(st.length)o.subtitle=st.join(' ');}
  if(parts.body)o.body=linesOf(parts.body).slice(0,20);
  parts.others.forEach(function(shape){other=other.concat(linesOf(shape));});
  if(other.length)o.other=other.slice(0,20);out.push(o);}
reply(true,'slides',{count:n,current:current()+1,slides:out,truncated:false});
)JS";

const char* const kSlideAddScript = R"JS(
edit(function(){var p=S.GetPresentation(),m=p.GetMaster(0),points=args.points||[],want=points.length?'content':has(args.subtitle)?'cover':'title';
  var layout=null,layoutName='';
  for(var i=0;m&&i<m.GetLayoutsCount()&&!layout;i++){var l=m.GetLayout(i),kinds=l.GetAllShapes().map(kindOf);
    var titles=kinds.filter(isTitle).length,bodies=kinds.filter(isBody).length,subs=kinds.filter(function(k){return k==='subTitle';}).length,pics=kinds.filter(function(k){return k==='picture';}).length;
    if((want==='content'&&kinds.indexOf('title')>=0&&bodies===1&&!pics)||(want==='cover'&&kinds.indexOf('ctrTitle')>=0&&subs===1)
       ||(want==='title'&&kinds.indexOf('title')>=0&&!bodies&&!subs&&!pics)){layout=l;layoutName=l.GetName?l.GetName():'';}}
  var slide=S.CreateSlide();p.AddSlide(slide);if(layout)slide.ApplyLayout(layout);
  var index=p.GetSlidesCount()-1;
  if(args.position!=='end'){var at=Math.min(current()+1,index);if(at<index&&slide.MoveTo)slide.MoveTo(at);index=at;}
  var shapes=slide.GetAllShapes(),title=null,body=null,sub=null;
  shapes.forEach(function(shape){var k=kindOf(shape);if(isTitle(k)&&!title)title=shape;else if(isBody(k)&&!body)body=shape;else if(k==='subTitle'&&!sub)sub=shape;});
  var W=p.GetWidth(),H=p.GetHeight();
  var box=function(lines,y,h,size,bold){var s=S.CreateShape('rect',W-W/6,h,S.CreateNoFill(),S.CreateStroke(0,S.CreateNoFill()));
    s.SetPosition(W/12,y);var dc=s.GetDocContent();dc.RemoveAllElements();var first=dc.GetElementsCount()>0?dc.GetElement(0):null;
    for(var i=0;i<lines.length;i++){var run=S.CreateRun();run.AddText(String(lines[i]));run.SetFontSize(size*2);if(bold)run.SetBold(true);
      if(i===0&&first){first.AddElement(run);continue;}var para=S.CreateParagraph();para.AddElement(run);dc.Push(para);}
    slide.AddObject(s);return s;};
  if(title)setLines(title,[args.title]);else box([args.title],H/12,H/6,32,true);
  if(points.length){if(body)setLines(body,points);else box(points,H/4,H*2/3,20,false);}
  if(has(args.subtitle)){if(sub)setLines(sub,[args.subtitle]);else if(body&&!points.length)setLines(body,[args.subtitle]);else box([args.subtitle],H/2,H/6,20,false);}
  return {slide:index+1,layout:layoutName,points:points.length,count:p.GetSlidesCount()};},'slide_added');
)JS";

// Builder 尺寸为 EMU，字体为半磅。角色名保存在 PPTX，可读回实际编辑后的文字。
const char* const kStyledSlideScript = R"JS(
edit(function(){
  var p=S.GetPresentation(), W=p.GetWidth(), H=p.GetHeight(), v=args.visual, layout=args.layout||'bullets';
  var index=p.GetSlidesCount(), at=args.position==='end'?index:Math.min(current()+1,index);
  var replace=args.replaceBlank===true&&index===1&&blankSlide(p.GetSlideByIndex(0));
  var slide=S.CreateSlide(), master=p.GetMaster(0);
  if(replace)at=1;
  p.AddSlide(slide,at);
  for(var i=0;master&&i<master.GetLayoutsCount();i++){
    var l=master.GetLayout(i);if(l.GetLayoutType()==='blank'){slide.ApplyLayout(l);break;}
  }
  slide.RemoveAllObjects();
  var serial=0,suffix=Date.now().toString(36),points=args.points||[],cards=args.cards||[],steps=args.steps||[];
  var split=v.coverStyle==='split',paper=v.coverStyle==='frame',linear=v.coverStyle==='linear',night=v.coverStyle==='keynote';
  var closing=layout==='ending'||layout==='summary',ink=v.ink,body=v.bodyInk||ink,muted=v.muted;
  var hero=v.dark?ink:v.primary,accent=v.accent,bg=v.canvas,surface=v.cardBg;
  if(closing&&split){
    bg=v.primary;surface='#1B263C';ink=v.onPrimary;body=v.onPrimaryMuted;muted='#A5B6CE';accent='#96BBD8';
  }
  function color(hex){var n=parseInt(hex.slice(1),16);return S.CreateRGBColor(n>>16,(n>>8)&255,n&255);}
  function fill(hex){return hex?S.CreateSolidFill(color(hex)):S.CreateNoFill();}
  function X(x){return Math.round(x*W);}
  function Y(y){return Math.round(y*H);}
  function pad(n){return n<10?'0'+n:String(n);}
  function name(obj,role){obj.SetName('oo:'+layout+':'+role+':'+suffix+'-'+(++serial));}
  function shape(role,x,y,w,h,tone,kind,edge,pt){
    var s=S.CreateShape(kind||'rect',X(w),Y(h),fill(tone),S.CreateStroke(edge?Math.round(12700*pt):0,fill(edge)));
    s.SetPosition(X(x),Y(y));slide.AddObject(s);s.SetShadow(null);name(s,role);
    if(kind==='roundRect'&&s.GetGeometry){
      var geometry=s.GetGeometry();
      if(geometry&&geometry.SetAdjValue)geometry.SetAdjValue('adj',role==='pill'?50000:Math.min(17000,Math.round(12000000000/Math.min(X(w),Y(h)))));
    }
    return s;
  }
  function card(x,y,w,h){shape('card',x,y,w,h,surface,'roundRect');}
  function rule(x,y,w,c){shape('rule',x,y,w,12700/H,c);}
  function units(value){
    return String(value).split('').reduce(function(n,c){return n+(c.charCodeAt(0)<128 ? .57:1);},0);
  }
  function run(para,str,size,tone,bold){
    var r=S.CreateRun();r.AddText(String(str));r.SetFontFamily(bold?v.headingFont:v.bodyFont);
    r.SetFontSize(Math.round(size*2));r.SetBold(!!bold);r.SetColor(color(tone));para.AddElement(r);
  }
  function lead(value){
    var line=String(value),cut=line.indexOf('：');
    return cut>0&&cut<line.length-1&&line.indexOf('【待填')!==0?[line.slice(0,cut+1),line.slice(cut+1).trim()]:[line,''];
  }
  // 文字以半磅设置。只在实际宽高不足时收缩，普通正文不继承母版的粗体。
  function text(role,value,x,y,w,h,size,tone,bold,center,rich){
    if(value==null||!String(value).trim())return;
    var s=shape(role,x,y,w,h);s.SetPaddings(0,0,0,0);s.SetVerticalTextAlign('center');
    var para=s.GetDocContent().GetElement(0),length=units(value);
    para.SetJc(center?'center':'left');
    while(size>9&&Math.ceil(length*size*13000/X(w))*size*15900>Y(h))size-=.5;
    var pair=rich&&lead(value);
    if(pair&&pair[1]){
      run(para,pair[0],size,ink,true);run(para,pair[1],size,body,false);
    }else run(para,value,size,tone,bold);
    return s;
  }
  function disc(value,x,y,d,solid){
    var w=d*H/W;
    shape(solid?'accent':'tint',x,y,w,d,solid?accent:v.cardElevated,'ellipse');
    text('number',value,x,y,w,d,solid?17:12,solid?(v.dark||closing&&split?bg:'#FFFFFF'):hero,true,true);
  }
  function pill(role,value,x,y,w){
    if(!value)return;
    shape('pill',x,y,w,.052,v.pillBg,'roundRect');
    text(role,value,x+.005,y,w-.01,.052,11,v.pillText,true,true);
  }
  function seal(x,y){
    var d=.08,w=d*H/W;
    shape('accent',x,y,w,d,accent);
    text('seal','雅',x,y,w,d,19,'#FFFFFF',true,true);
  }
  function foot(x,y,w,center){
    text('footer',[args.note,args.footer].filter(Boolean).join('   ·   '),x,y,w,.068,11,muted,false,center);
  }
  function background(){
    var gradient=(layout==='cover'||closing&&!points.length)&&(linear||night||paper);
    if(gradient&&S.CreateLinearGradientFill&&S.CreateGradientStop){
      var stops=linear?['#10222B',bg,'#26244D']:night?['#08101E',bg,'#102253']:[bg,bg,'#DFDFD5'];
      slide.SetBackground(S.CreateLinearGradientFill(stops.map(function(c,i){return S.CreateGradientStop(color(c),i*50000);}),linear?18900000:paper?5400000:0));
    }else slide.SetBackground(fill(bg));
    if(night&&layout==='cover'){
      // 极细交错轨道保留为独立可编辑椭圆。
      [-27,18,39].forEach(function(angle,j){
        var orbit=shape('orbit',.365-j*.008,.317+j*.018,.46-j*.032,.35,null,'ellipse','#162D4A',.45);
        orbit.SetRotation(angle);
      });
      [[.42,.349],[.685,.696],[.754,.389]].forEach(function(dot){
        shape('star',dot[0],dot[1],.009*H/W,.009,'#316184','ellipse');
      });
    }
    if(paper&&(layout==='cover'||closing&&!points.length))
      shape('frame',.039,.065,.922,.87,null,'rect',v.border,.75);
  }
  function cover(){
    if(split){
      shape('panel',0,0,.32,1,v.primary);rule(.05,.116,.04,accent);
      text('splitTag',args.eyebrow||'EXECUTIVE BRIEF',.05,.135,.24,.06,11,v.onPrimaryMuted,true);
      text('inverse',args.footer,.05,.71,.225,.16,12,v.onPrimaryMuted);
      text('title',args.title,.37,.2,.56,.235,v.coverSize,ink,true);
      text('subtitle',args.subtitle,.37,.45,.56,.14,16,muted);
      rule(.37,.625,.56,v.border);text('note',args.note,.37,.65,.56,.15,15,hero,true);
    }else if(linear){
      var items=cards.length?cards:points.slice(0,4).map(function(line){var p=lead(line);return {title:p[0],detail:p[1]};});
      var width=items.length ? .51:.81;
      pill('eyebrow',args.eyebrow||'PRODUCT BRIEF',.06,.185,.275);
      var titleWidth=width;
      if(units(args.title)*v.coverSize*12700>X(width))
        titleWidth=Math.min(width,Math.max(.355,units(args.title)*v.coverSize*7600/W));
      text('title',args.title,.06,.26,titleWidth,.25,v.coverSize,ink,true);
      text('subtitle',args.subtitle,.06,.52,width,.14,16,muted);
      if(items.length){
        card(.615,.185,.33,.64);
        text('badgeText',cards.length?'METRICS':'HIGHLIGHTS',.64,.21,.28,.055,10,v.accent2,true);
        items.forEach(function(item,j){
          var h=.51/items.length,y=.28+j*h,role='card'+j,offset=(h-.1)/2;
          shape('tint',.638,y,.284,h-.014,v.cardElevated,'roundRect');
          text(role+(item.value?'value':'title'),item.value||item.title||item.label,.654,y+offset,.25,.048,16,j%2?accent:v.accent2,true);
          text(role+'detail',[item.value&&(item.title||item.label),item.detail,item.tag].filter(Boolean).join(' · '),.654,y+offset+.046,.25,.042,11,muted);
        });
      }
      foot(.06,.85,.86);
    }else if(paper){
      seal(.086,.193);text('eyebrow',args.eyebrow,.147,.195,.72,.075,11,muted);
      text('title',args.title,.086,.315,.81,.248,v.coverSize,ink,true);
      text('subtitle',args.subtitle,.086,.564,.8,.107,16,body);foot(.086,.807,.81);
    }else{
      var gold=night?v.accent2:accent;
      text('eyebrow',args.eyebrow||'PRESENTATION',.12,.285,.76,.06,11,gold,true,true);
      rule(.455,.355,.09,gold);
      text('title',args.title,.057,.375,.886,.174,v.coverSize,ink,true,true);
      text('subtitle',args.subtitle,.11,.551,.78,.088,18,muted,false,true);foot(.1,.858,.8,true);
    }
  }
  function header(){
    var heads={agenda:'AGENDA',bullets:'KEY POINTS',compare:'COMPARISON',metrics:'METRICS',bento:'OVERVIEW',
               diagram:'PROCESS',timeline:'ROADMAP',table:'DATA',chart:'INSIGHTS'};
    text('eyebrow',args.eyebrow||heads[layout],.055,.049,.89,.05,11,accent,true);
    text('title',args.title,.055,.095,.89,.08,v.titleSize,ink,true);
    text('subtitle',args.subtitle,.055,.17,.89,.056,12.5,muted);
  }
  function metrics(){
    var step=.908/Math.max(1,cards.length),w=step-.018;
    cards.forEach(function(item,j){
      var x=.055+j*step,role='card'+j;
      card(x,.265,w,.51);disc(pad(j+1),x+.024,.31,.074,false);
      var numberSize=Math.min(v.numberSize,Math.floor(X(w-.048)/(13000*Math.max(1,units(item.value||'')))));
      text(role+'value',item.value,x+.024,.418,w-.048,.119,numberSize,hero,true);
      text(role+'label',item.label||item.title,x+.024,.529,w-.048,.071,16,ink,true);
      text(role+'detail',item.detail,x+.024,.595,w-.048,.151,13,muted);
    });
    text('note',args.note,.055,.81,.89,.085,14,v.highlight,true);
  }
  function bento(){
    var items=cards.length?cards:points.map(function(line){
      var p=lead(line);return {title:p[1]?p[0].slice(0,-1):p[0],detail:p[1]};
    });
    items.forEach(function(item,j){
      var x=.055+(j%2)*.457,y=.265+Math.floor(j/2)*.326,w=items.length===3&&j===2 ? .89:.433;
      var h=items.length===2 ? .49:.295,role='card'+j,tag=item.tag||item.value,tw=tag?Math.max(.078,units(tag)*.012+.026):0;
      card(x,y,w,h);disc(pad(j+1),x+.024,y+.04,.072,false);
      text(role+(item.title?'title':'label'),item.title||item.label,x+.079,y+.024,w-.112-tw,.106,17,ink,true);
      pill(role+(item.tag?'tag':'value'),tag,x+w-.022-tw,y+.05,tw);
      text(role+'detail',item.detail,x+.024,y+.131,w-.048,h-.158,14,body);
    });
  }
  function insights(lines,x,y,w,h,role){
    var pitch=h/Math.max(2,lines.length);
    lines.forEach(function(line,j){
      var top=y+j*pitch;
      text('badgeText','▸',x,top,.015,pitch-.008,13,accent,true,true);
      text(role,line,x+.023,top,w-.023,pitch-.008,14,body,false,false,true);
    });
  }
  function diagram(){
    var left=points.length||args.note,x=left ? .47:.18,w=left ? .475:.64;
    insights(points,.055,.255,.38,args.note ? .445:.61,'point');
    if(args.note){
      card(.055,.75,.38,.136);text('note',args.note,.073,.755,.344,.126,12,body);
    }
    card(x,.265,w,.625);
    var gap=.054,h=(.555-gap*(steps.length-1))/steps.length;
    steps.forEach(function(step,j){
      var y=.3+j*(h+gap),core=j===Math.floor(steps.length/2),tone=core?v.accent2:j===steps.length-1?v.accent3:accent;
      var role='step'+j,dx=x+.05,dw=w-.1;
      shape(core?'coreNode':'node',dx,y,dw,h,v.cardElevated,'roundRect',tone,1.5);
      var label=step.label ? .075:0,th=step.detail?h*.45:h;
      text(role+'label',step.label,dx+.008,y,label,th,10,body,true,true);
      text(role+'title',step.title,dx+.01+label,y,dw-.02-label,th,15,core?tone:ink,true,true);
      if(step.detail)text(role+'detail',step.detail,dx+.01,y+th,dw-.02,h-th,11,body,false,true);
      if(j<steps.length-1)text('connector','↓',x,y+h,w,gap,18,core?v.accent2:accent,true,true);
    });
  }
)JS"
R"JS(
  function compare(){
    ['left','right'].forEach(function(side,j){
      var x=.055+j*.457,w=.433;
      card(x,.265,w,.62);
      text(side+'Title',args[side+'Title']||(j?'方案':'现状'),x+.026,.307,w-.052,.085,21,j?accent:hero,true);
      insights(args[side+'Points']||[],x+.022,.405,w-.044,.44,side+'Point');
    });
  }
  function timeline(){
    var pitch=.914/steps.length,w=pitch-.024;
    steps.forEach(function(step,j){
      var x=.055+j*pitch,role='step'+j;
      card(x,.27,w,.596);
      text('badgeText','STEP '+pad(j+1),x+.017,.303,w-.034,.046,11,j===steps.length-1?v.accent2:accent,true);
      text(role+'title',step.title,x+.017,.35,w-.034,.119,16,ink,true);
      text(role+'detail',step.detail,x+.017,.48,w-.034,.256,14,body);
      pill(role+'label',step.label,x+.017,.767,Math.min(w-.034,Math.max(.101,units(step.label||'')*.012+.025)));
      if(j<steps.length-1)text('connector','→',x+w,.513,.024,.076,16,muted,true,true);
    });
    if(points.length)text('point',points.join(' · '),.055,.868,.89,.055,12,body);
  }
  function table(){
    var data=[args.headers].concat(args.rows),cols=args.headers.length,rows=data.length;
    var tbl=S.CreateTable(rows,cols),width=X(.89),height=Y(Math.min(.56,.103*rows));
    if(!slide.AddObject(tbl))throw new Error('无法插入摘要表');
    name(tbl,'table');if(tbl.SetShadow)tbl.SetShadow(null);
    var numeric=[],weights=[],total=0;
    args.headers.forEach(function(head,c){
      var values=args.rows.map(function(row){return String(row[c]).trim();}).filter(Boolean);
      numeric[c]=values.length>0&&values.every(function(s){return /^[￥¥$€(（+\-−]*\s*\d[\d,.]*(?:%|％|万|亿|元|万元|亿元|倍|pp|x|×)?[)）]?$/.test(s);});
      var max=values.reduce(function(n,val){return Math.max(n,units(val));},units(head));
      weights[c]=Math.min(17,Math.max(7,max+2));total+=weights[c];
    });
    weights.forEach(function(weight,c){tbl.SetColumnWidth(c,Math.round(width*weight/total));});
    data.forEach(function(row,r){
      row.forEach(function(value,c){
        var cell=tbl.GetRow(r).GetCell(c),para=cell.GetContent().GetElement(0);
        paintCell(cell,r,rows,v,fill);
        para.SetJc(numeric[c]?'right':'left');
        if(numeric[c]&&cell.SetCellMarginRight)cell.SetCellMarginRight(245);
        if(cell.SetVerticalAlign)cell.SetVerticalAlign('center');
        run(para,value,rows>6?12:14,r?body:tableHeading(v),!r);
      });
      tbl.GetRow(r).SetHeight(Math.round(height/rows));
    });
    tbl.SetSize(width,height);tbl.SetPosition(X(.055),Y(.275));
    text('note',args.note,.055,.85,.89,.054,11,muted);
  }
  function chart(){
    var type=args.chartType||'bar',series=args.series,side=points.length||args.note;
    var ch=S.CreateChart(type,series.map(function(s){return s.values;}),series.map(function(s){return s.name;}),
                         args.categories,X(side ? .50:.89),Y(.64),2);
    ch.SetPosition(X(.055),Y(.265));slide.AddObject(ch);name(ch,'chart');paintChart(ch,v,series.length,type,args.categories.length);
    // 自动缩轴会夸大柱高差异。只对全非负的新柱图设置零基线，换主题不动用户的轴范围。
    if(type==='bar'&&ch.Chart&&ch.Chart.chart&&series.every(function(s){return s.values.every(function(n){return n>=0;});})){
      var axis=ch.Chart.chart.plotArea.getVerticalAxis();
      if(axis&&axis.scaling&&axis.scaling.setMin)axis.scaling.setMin(0);
    }
    text('note',args.note,.59,.266,.355,.094,15,hero,true);
    insights(points,.59,args.note ? .37:.26,.355,args.note ? .5:.62,'point');
  }
  function list(summary){
    var n=points.length,columns=!summary&&n>=2&&n<=3;
    var start=summary ? .348:.267,pitch=(.895-start)/Math.max(n,summary?3:2);
    points.forEach(function(line,j){
      var pair=lead(line);
      if(columns){
        var w=.912/n-.022,x=.055+j*(w+.022),h=pair[1] ? .49:.32;
        card(x,.29,w,h);disc(pad(j+1),x+.024,.34,.073,false);
        text(pair[1]?'pointLead':'point',pair[0],x+.024,.426,w-.048,pair[1] ? .105:.165,19,ink,true);
        text('point',pair[1],x+.024,.533,w-.048,.206,15,body);
      }else{
        var y=start+j*pitch,bh=pitch*.88,d=Math.min(.079,bh*.62),lx=summary ? .094:.055,rw=1-2*lx;
        card(lx,y,rw,bh);disc(j+1,lx+.023,y+(bh-d)/2,d,true);
        if(summary&&pair[1]){
          text('pointLead',pair[0],lx+.087,y+bh*.1,rw-.11,bh*.38,16,ink,true);
          text('point',pair[1],lx+.087,y+bh*.47,rw-.11,bh*.42,13,body);
        }else text('point',line,lx+.087,y,rw-.11,bh,summary?16:15,summary?ink:body,summary,false,true);
      }
    });
  }
  function ending(){
    if(points.length>=2||layout==='summary'&&points.length){
      text('eyebrow',args.eyebrow||'SUMMARY',.12,.083,.76,.059,11,accent,true,true);
      text('title',args.title,.07,.146,.86,.107,33,ink,true,true);
      text('subtitle',args.subtitle,.11,.246,.78,.063,14,muted,false,true);
      list(true);foot(.1,.891,.75,true);
    }else{
      text('eyebrow',args.eyebrow,.15,.226,.7,.056,12,accent,true,true);
      text('title',args.title,.065,.304,.87,.171,40,ink,true,true);
      text('subtitle',args.subtitle||points[0],.12,.482,.76,.088,17,muted,false,true);
      if(paper)seal(.5-.04*H/W,.615);else rule(.456,.622,.088,accent);
      foot(.12,.76,.76,true);
    }
  }
  background();
  if(layout==='cover')cover();
  else if(closing)ending();
  else if(layout==='section'){
    text('eyebrow',args.eyebrow,.105,.24,.78,.082,19,accent,true);
    text('title',args.title,.105,.33,.79,.19,36,ink,true);
    text('subtitle',args.subtitle,.105,.536,.79,.135,20,muted);
  }else{
    header();
    if(layout==='metrics')metrics();
    else if(layout==='bento')bento();
    else if(layout==='diagram')diagram();
    else if(layout==='compare')compare();
    else if(layout==='timeline')timeline();
    else if(layout==='table')table();
    else if(layout==='chart')chart();
    else list(false);
  }
  var removeFirst=replace&&p.GetSlidesCount()===2&&blankSlide(p.GetSlideByIndex(0));
  if(layout!=='cover')text('pageLabel',args.pageLabel||(removeFirst?'01 / 01':pad(at+1)+' / '+pad(p.GetSlidesCount())),.855,.928,.09,.043,9,muted,false,true);
  if(removeFirst){p.RemoveSlides(0,1);at=0;}
  return {slide:at+1,layout:layout,count:p.GetSlidesCount()};},'slide_added');
)JS";

const char* const kSlideSetTextScript = R"JS(
edit(function(){var p=S.GetPresentation(),slide=p.GetSlideByIndex(+args.slide-1);if(!slide)return {refused:'no_slide',slide:+args.slide};
  var tagged=slide.GetAllShapes().filter(function(s){return /^oo:/.test(s.GetName());});
  var target=tagged.length?tagged.filter(function(s){
    var key=s.GetName().split(':')[2];return key===args.part||(args.part==='title'&&key==='splitTitle');
  })[0]:partsOf(slide)[args.part];
  if(!target&&args.part==='body'){
    target=tagged.find(function(s){return /^oo:[^:]+:(point|leftPoint|rightPoint|card\d+detail|step\d+detail):/.test(s.GetName());})
      ||tagged.find(function(s){return /^oo:[^:]+:(card\d+(title|label|value)|step\d+title):/.test(s.GetName());});
  }
  if(!target)return {refused:'no_placeholder',slide:+args.slide,part:args.part};
  var lines=args.points?args.points:String(args.text).replace(/\r\n?/g,'\n').split('\n');
  // 在现有文字段上改字，保留字号、颜色、对齐和导语层次。
  function replaceText(sh,line){
    var dc=sh.GetDocContent(),para=dc.GetElement(0),runs=[];
    for(var i=0;para&&i<para.GetElementsCount();i++){
      var run=para.GetElement(i);
      if(run&&run.SetText&&run.GetText&&run.GetText())runs.push(run);
    }
    if(!runs.length||dc.GetElementsCount()!==1){setLines(sh,[line]);return;}
    var cut=runs.length>1?line.indexOf('：'):-1;
    runs[0].SetText(cut>0?line.slice(0,cut+1):line);
    for(var j=1;j<runs.length;j++)runs[j].SetText(j===1&&cut>0?line.slice(cut+1):'');
  }
  function replaceField(sh,line){
    var preceding=tagged[tagged.indexOf(sh)-1],cut=line.indexOf('：');
    if(preceding&&preceding.GetName().split(':')[2]==='pointLead'&&cut>0){
      replaceText(preceding,line.slice(0,cut+1));line=line.slice(cut+1);
    }
    replaceText(sh,line);
  }
  if(tagged.length&&lines.length===1)replaceField(target,String(lines[0]));
  else if(tagged.length&&args.part==='body'&&args.points&&lines.length>1){
    var fields=tagged.filter(function(s){return /^oo:[^:]+:(point|leftPoint|rightPoint|card\d+detail):/.test(s.GetName());});
    if(fields.length===lines.length)fields.forEach(function(s,j){replaceField(s,String(lines[j]));});
    else setLines(target,lines);
  }else setLines(target,lines);
  return {slide:+args.slide,part:args.part,lines:lines.length};},'slide_text_set');
)JS";

// 仅宿主编译脚本，源码以转义字符串传递。外层拒绝解析未授权的全局名称，
// 内层严格模式函数只接收四个实参。Builder 对象只开放公开方法，不透传内部字段。
const char* const kRunApiScript = R"JS(
var builder=window.AscBuilder && window.AscBuilder[args.family];
if(!builder || !builder.Api){reply(false,'editor_not_ready',null);return;}
edit(function(){
  var __steps=0, __t0=Date.now();
  function __step(){
    if(++__steps>5000 || (Date.now()-__t0)>3000)
      throw new Error('脚本步数或耗时超过安全上限，已中止执行');
  }
  __step.index=function(index){
    if(!Number.isSafeInteger(index))throw new Error('脚本下标必须是整数');
    return index;
  };
  var raw=new WeakMap(), views=new WeakMap(), missing=null;
  function distance(a,b){var row=[];for(var j=0;j<=b.length;j++)row[j]=j;for(var i=1;i<=a.length;i++){var prev=row[0];row[0]=i;for(var j=1;j<=b.length;j++){var old=row[j];row[j]=Math.min(row[j]+1,row[j-1]+1,prev+(a[i-1]===b[j-1]?0:1));prev=old;}}return row[b.length];}
  function candidates(v,k){var names=[],seen=Object.create(null);for(var p=v;p;p=Object.getPrototypeOf(p)){Object.getOwnPropertyNames(p).forEach(function(n){var d=Object.getOwnPropertyDescriptor(p,n);if(/^[A-Z][A-Za-z0-9_]*$/.test(n)&&d&&typeof d.value==='function'&&!seen[n]){seen[n]=true;names.push(n);}});}var key=k.toLowerCase();function score(n){var a=n.toLowerCase();return distance(a,key)-(a.indexOf(key)>=0||key.indexOf(a)>=0?8:0);}return names.sort(function(a,b){return score(a)-score(b)||a.localeCompare(b);}).slice(0,8);}
  function unwrap(v){
    if(typeof v==='function')throw new Error('不支持向编辑器传递回调');
    if(!v || typeof v!=='object')return v;
    if(raw.has(v))return raw.get(v);
    var copy=Array.isArray(v)?[]:Object.create(null);
    Object.keys(v).forEach(function(k){copy[k]=unwrap(v[k]);});
    return copy;
  }
  function expose(v){
    if(typeof v==='function')return undefined;
    if(!v || typeof v!=='object')return v;
    if(Array.isArray(v))return v.map(expose);
    if(views.has(v))return views.get(v);
    var view=new Proxy(Object.create(null),{
      get:function(_,k){
        if(typeof k!=='string'||!/^[A-Z][A-Za-z0-9_]*$/.test(k))return undefined;
        if(typeof v[k]!=='function'){missing={missingMethod:k,candidates:candidates(v,k)};return undefined;}
        return function(){return expose(v[k].apply(v,Array.prototype.map.call(arguments,unwrap)));};
      },
      set:function(){return false;}
    });
    raw.set(view,v); views.set(v,view);
    return view;
  }
  var scope=new Proxy(Object.create(null),{
    has:function(){return true;},
    set:function(){return false;}
  });
  var source='"use strict";\n'+args.script+'\n';
  var params='Api,doc,kind,__step,'+args.shadow;
  // 先独立校验函数体语法，确保用户代码不能改变外层词法作用域。
  Function(params,source);
  var run=Function('scope','with(scope){return function('+params+'){'+source+'};}')(scope);
  var Api=builder.Api;
  var doc=args.kind==='text'?Api.GetDocument():args.kind==='spreadsheet'?Api.GetActiveSheet():Api.GetPresentation();
  if(!doc)throw new Error('当前文档尚未就绪');
  var result;
  try{result=run(expose(Api),expose(doc),args.kind,__step);}catch(e){
    if(e instanceof TypeError){e.apiDetails=Object.assign({errorType:'TypeError'},missing);if(missing)e.message+=' 方法 '+missing.missingMethod+' 不存在，可用相近方法 '+missing.candidates.join(', ');}
    throw e;
  }
  if(Date.now()-__t0>3000)throw new Error('脚本步数或耗时超过安全上限，已中止执行');
  var value={summary:args.summary};
  if(typeof result==='string')value.result=result.slice(0,4096);
  else if(result && typeof result==='object' && !raw.has(result)){
    var count=0;
    var json=JSON.stringify(result,function(k,v){
      if(++count>256 || raw.has(v))throw new Error('请仅返回简短文本或简单对象');
      return typeof v==='string'?v.slice(0,4096):v;
    });
    if(json && json.length<=8192)value.result=JSON.parse(json);
  }
  return value;
},'run_api');
)JS";

QString officeScript(const char* helpers, const char* script, const QJsonObject& arguments)
{
    return QStringLiteral("var args=") + QString::fromUtf8(QJsonDocument(arguments).toJson(QJsonDocument::Compact))
        + QLatin1Char(';') + QString::fromUtf8(kEditHelpers) + QString::fromUtf8(helpers) + QString::fromUtf8(script);
}

QString structureScript(const char* script, const QJsonObject& arguments)
{
    return officeScript(kStructureHelpers, script, arguments);
}

// The editor answers through AscDesktopEditor.execCommand("openoffice:command"),
// which reaches the host as an EXECUTE_COMMAND event of the same view. The body
// uses the editor's own exported API (paste, selected text, undo/redo).
QString editorCommandScript(quint64 id, const QString& name, const QJsonObject& arguments)
{
    QString body;
    if (name == "document.convertChinese") {
        body = structureScript(R"JS(
var simple='万与丑专业丛东丝丢两严丧个丰临为丽举么义乌乐乔习乡书买乱争于亏云亚产亩亲亿仅从仑仓仪们价众优会伞伟传伤伦体余儿兑党兰关兴养兽内冈册写军农冬冲决况冻净凉几凤凯击划刘则刚创删别制剂剑剧劝办务动励劲劳势勋区医华协单卖卢卫却厂厅历厉压厌厕县参双发变叙叶号叹吓吕吗吨听启吴员呕响哑哗唤啸喷嘱团园围国图圆圣场坏块坚坛坝坟坠垄垒垦垫堑墙壮声壳处备复够头夹夺奋奖奥妇妈妆姗娱婴孙学宁宝实审宪宫宽宾寝对寻导寿将尔尘尝层届属岁岂岗岛岭岳峡币帅师帐帘帜带帮庄庆庐库应庙庞废广归当录彦彻征径忆忧怀态怂怜总恋恶恼悦悬惊惧惨惩惯愤愿戏战户扩扫扬扰抚抛抢护报担拟拢拣拥拦拨择挂挚挛挝挞挟挠挡挣挤挥捞损换据掳掷掸掺揽搀搁搂搅携摄摆摇摊撑敌敛数斋斓斗斩断无旧时旷昂昼显晓晕暂术机杀杂权条来杨极构枪柜标栈栋栏树样桥桦桩梦检楼横欢欧歼殁残殒殓毕毙气汉汤沟没沣沤沥沦沧沪泪泼泽洁洒浅浆浇浊测济浑浓涂涛涝涟涡涣涤润涨涩渊渐渔渗温湾湿溃溅滚滞满滤滥滨滩潜潇澜灭灯灵灾灿炉炖炜炫点炼炽烁烂烛烟烦烧烨烩烫热焕爱爷牵牺犊状犹独狭狮狱猎猪猫献环现玺电画畅畴疗疟疡疮疯痈痉痒痪痫瘪瘫皑盖盘着睁睐瞒瞩矿码砖砚硕确碍礼祷祸禀离秃积称秽稳穷窃窍窑窜窝窥竞笃笋笔笺笼筛筝筹签简箩篮篱类粮紧纠红纤约级纪纯纱纲纳纵纷纸纹纺纽线练组细织终绍经绑绒结绕绘给络绝统绣继绩绪续绳维绵综绿缀缆缕编缘缚缝缩缠缴网罗罚罢翘耸聋职联聪肃肠肤肾肿胀胁胆胜胶脉脏脑脚脸腊腻腾舰舱艺节芜芦苇苍苏苹范茎荆荐荚荡荣荤荧药莱莲获莹萝萤营萧萨葱蒋蓝蓟蔷蕴虏虑虚虫虽虾蚀蚁蚂蚕蛮蛰蝉衅补表衬袄袜袭装裤褛见观规觅视览觉觊触誉计订认讨让训议讯记讲讳讶讷许讹论讼讽设访诀证诂评诅识诈诉诊词诏译试诗诘诚诛话诞诠询诣诤该详诧诨诩语误诱诲诵请诸诺读诽课谁调谅谆谈谊谋谍谎谐谒谓谚谜谢谣谤谦谨谩谱谬谭谰讲谷贝贞负财贡贫货贩贪贯责贤败账货质贬购贮贵贷费贴贻贸贺贿赁赂赃资赈赊赋赌赎赏赐赔赖赚赛赞赠赢赵赶趋跃践跷跸踪踌蹑蹒蹿车轧轨轩转轮软轰轱轴轲轻载轿较辅辆辈辉辊辋辍辎辐辑输辕辖辗辘辙辞辩辫边辽达迁过迈运还这进远违连迟迩迪迹适选逊递逻遗遥邓郑酝酱酿释里鉴针钉钓钙钝钟钢钥钦钧钩钮钱钳钻铁铃铅铜铝铡铭铲银链销锁锅锈锋锐错锚锡锣锤锦键锯锰锹锻镀镇镊镍镜长门闪闭问闯闲间闷闸闹闻阀阁阅阔队阳阴阵阶际陆陈险随隐难雏雾静韦页顶顷项顺须顽顾顿颁颂预颅领颇颈频颗题颜额风飘飞饥饭饮饰饱饲饼饿馀馆馈馋馍馏馒马驭驮驯驰驱驳驴驶驹驻驼驾驿骂骄骆骇验骏骑骗骚骤鱼鲁鲜鲤鲸鸟鸡鸣鸭鸽鹅鹊鹏鹤鹰麦黄齐齿龄龙龟';
var traditional='萬與醜專業叢東絲丟兩嚴喪個豐臨為麗舉麼義烏樂喬習鄉書買亂爭於虧雲亞產畝親億僅從侖倉儀們價眾優會傘偉傳傷倫體餘兒兌黨蘭關興養獸內岡冊寫軍農冬衝決況凍淨涼幾鳳凱擊劃劉則剛創刪別製劑劍劇勸辦務動勵勁勞勢勳區醫華協單賣盧衛卻廠廳歷厲壓厭廁縣參雙發變敘葉號嘆嚇呂嗎噸聽啟吳員嘔響啞嘩喚嘯噴囑團園圍國圖圓聖場壞塊堅壇壩墳墜壟壘墾墊塹牆壯聲殼處備復夠頭夾奪奮獎奧婦媽妝姍娛嬰孫學寧寶實審憲宮寬賓寢對尋導壽將爾塵嘗層屆屬歲豈崗島嶺嶽峽幣帥師帳簾幟帶幫莊慶廬庫應廟龐廢廣歸當錄彥徹徵徑憶憂懷態慫憐總戀惡惱悅懸驚懼慘懲慣憤願戲戰戶擴掃揚擾撫拋搶護報擔擬攏揀擁攔撥擇掛摯攣撾撻挾撓擋掙擠揮撈損換據擄擲撣摻攬攙擱摟攪攜攝擺搖攤撐敵斂數齋斕鬥斬斷無舊時曠昂晝顯曉暈暫術機殺雜權條來楊極構槍櫃標棧棟欄樹樣橋樺樁夢檢樓橫歡歐殲歿殘殞殮畢斃氣漢湯溝沒灃漚瀝淪滄滬淚潑澤潔灑淺漿澆濁測濟渾濃塗濤澇漣渦渙滌潤漲澀淵漸漁滲溫灣濕潰濺滾滯滿濾濫濱灘潛瀟瀾滅燈靈災燦爐燉煒炫點煉熾爍爛燭煙煩燒燁燴燙熱煥愛爺牽犧犢狀猶獨狹獅獄獵豬貓獻環現璽電畫暢疇療瘧瘍瘡瘋癰痙癢瘓癇癟癱皚蓋盤著睜睞瞞矚礦碼磚硯碩確礙禮禱禍稟離禿積稱穢穩窮竊竅窯竄窩窺競篤筍筆箋籠篩箏籌簽簡籮籃籬類糧緊糾紅纖約級紀純紗綱納縱紛紙紋紡紐線練組細織終紹經綁絨結繞繪給絡絕統繡繼績緒續繩維綿綜綠綴纜縷編緣縛縫縮纏繳網羅罰罷翹聳聾職聯聰肅腸膚腎腫脹脅膽勝膠脈臟腦腳臉臘膩騰艦艙藝節蕪蘆葦蒼蘇蘋範莖荊薦莢蕩榮葷熒藥萊蓮獲瑩蘿螢營蕭薩蔥蔣藍薊薔蘊虜慮虛蟲雖蝦蝕蟻螞蠶蠻蟄蟬釁補錶襯襖襪襲裝褲褸見觀規覓視覽覺覬觸譽計訂認討讓訓議訊記講諱訝訥許訛論訟諷設訪訣證詁評詛識詐訴診詞詔譯試詩詰誠誅話誕詮詢詣諍該詳詫諢詡語誤誘誨誦請諸諾讀誹課誰調諒諄談誼謀諜謊諧謁謂諺謎謝謠謗謙謹謾譜謬譚讕講穀貝貞負財貢貧貨販貪貫責賢敗賬貨質貶購貯貴貸費貼貽貿賀賄賃賂贓資賑賒賦賭贖賞賜賠賴賺賽贊贈贏趙趕趨躍踐蹺蹕蹤躊躡蹣躥車軋軌軒轉輪軟轟軲軸軻輕載轎較輔輛輩輝輥輞輟輜輻輯輸轅轄輾轆轍辭辯辮邊遼達遷過邁運還這進遠違連遲邇迪跡適選遜遞邏遺遙鄧鄭醞醬釀釋裏鑒針釘釣鈣鈍鐘鋼鑰欽鈞鉤鈕錢鉗鑽鐵鈴鉛銅鋁鍘銘鏟銀鏈銷鎖鍋鏽鋒銳錯錨錫鑼錘錦鍵鋸錳鍬鍛鍍鎮鑷鎳鏡長門閃閉問闖閒間悶閘鬧聞閥閣閱闊隊陽陰陣階際陸陳險隨隱難雛霧靜韋頁頂頃項順須頑顧頓頒頌預顱領頗頸頻顆題顏額風飄飛飢飯飲飾飽飼餅餓餘館饋饞饃餾饅馬馭馱馴馳驅駁驢駛駒駐駝駕驛罵驕駱駭驗駿騎騙騷驟魚魯鮮鯉鯨鳥雞鳴鴨鴿鵝鵲鵬鶴鷹麥黃齊齒齡龍龜';
simple+='档';traditional+='檔';
if(simple.length!==traditional.length)throw new Error('离线字表长度不一致');
var from=args.direction==='traditional'?simple:traditional,to=args.direction==='traditional'?traditional:simple;
var map=Object.create(null);for(var i=0;i<from.length;i++)if(!map[from[i]])map[from[i]]=to[i];
var convert=function(s){return s.replace(/[\s\S]/g,function(c){return map[c]||c;});};
var d=B.GetDocument(),selected=logic.IsSelectionUse(),range=selected?d.GetRangeBySelect():d.GetRange();
edit(function(){var ps=range.GetAllParagraphs();for(var i=0;i<ps.length;i++){var runs=ps[i].GetElementsCount();for(var j=0;j<runs;j++){var el=ps[i].GetElement(j);if(el&&el.GetClassType()==='run'){var text=el.GetText();var next=convert(text);if(next!==text){el.ClearContent();el.AddText(next);}}}}return {};},'converted');
)JS",arguments);
    } else if (name == "document.insertFootnote" || name == "document.insertEndnote") {
        auto a = arguments; a["endnote"] = name == "document.insertEndnote";
        body = structureScript(R"JS(
var target=args.paragraph?kinds('paragraph')[args.paragraph-1]:null;
if(args.paragraph&&!target){reply(false,'no_paragraph',null);return;}
edit(function(){var d=B.GetDocument();
// 整段选区包含段落标记，折叠后引用会落在下一段。直接定位到正文段末。
if(target){logic.RemoveSelection();target.Paragraph.SetThisElementCurrent();target.Paragraph.MoveCursorToEndPos(false);}
var note=args.endnote?d.AddEndnote():d.AddFootnote();note.GetElement(0).AddText(args.text);return {};},'note_inserted');
)JS", a);
    } else if (name == "document.addChart") {
        auto a = arguments;
        const auto* pack = findStylePack(a.value("style").toString("keynote-swiss"));
        if (pack && !a.contains("colors"))
            a[a.contains("style") ? "colors" : "defaultColors"] = QJsonArray::fromStringList(wordStyleFor(documentStyle(*pack)).chartColors);
        body = structureScript(kWordChartScript, a);
    } else if (name == "document.insertImage" || name == "slide.insertImage") {
        auto a = arguments; a["presentation"] = name == "slide.insertImage";
        body = officeScript("", R"JS(
edit(function(){var A=AscBuilder[args.presentation?'Slide':'Word'].Api;
var img=A.CreateImage(args.dataUrl,args.imageWidth,args.imageHeight);
if(args.presentation){var slide=A.GetPresentation().GetSlideByIndex((args.slide||1)-1);if(!slide)throw new Error('幻灯片不存在');img.SetPosition((args.xCm||0)*360000,(args.yCm||0)*360000);slide.AddObject(img);}
else{var p=A.CreateParagraph();if(args.align)p.SetJc(args.align);p.AddDrawing(img);A.GetDocument().InsertContent([p]);}return {};},'image_inserted');
)JS", a);
    } else if (name == "sheet.pivotSummary") {
        body = officeScript(kSheetHelpers, R"JS(
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',null);return;}
var ws=sh.worksheet,box=usedOf(ws),g=columnIn(ws,box,args.groupBy),v=columnIn(ws,box,args.valueColumn);
if(g<box.c1||g>box.c2||v<box.c1||v>box.c2||box.r2<1){reply(false,'invalid_source',null);return;}
var target=args.targetSheet||'分组汇总';if(!sheetName(target)||C.GetSheet(target)){reply(false,'invalid_target',null);return;}
var groups=[],seen=Object.create(null);for(var r=1;r<=box.r2;r++){var key=valueAt(ws,r,g);if(key!==''&&!seen[key]){seen[key]=true;groups.push(key);}}
if(!groups.length){reply(false,'empty_source',null);return;}
edit(function(){var ref="'"+sh.GetName().replace(/'/g,"''")+"'!";
if(args.mode==='pivot'){C.InsertPivotNewWorksheet(ref+boxName(box),target);return {sheet:target};}
C.AddSheet(target);var out=C.GetSheet(target);out.GetRange('A1').SetValue(args.groupBy);out.GetRange('B1').SetValue(args.valueColumn);
var gr=ref+letterOf(g)+'2:'+letterOf(g)+(box.r2+1),vr=ref+letterOf(v)+'2:'+letterOf(v)+(box.r2+1);
for(var i=0;i<groups.length;i++){var n=i+2;out.GetRange('A'+n).SetValue(groups[i]);out.GetRange('B'+n).SetValue('='+ (args.agg==='count'?'COUNTIF':args.agg==='average'?'AVERAGEIF':'SUMIF')+'('+gr+',A'+n+(args.agg==='count'?'':','+vr)+')');}
var h=out.GetRange('A1:B1');h.SetBold(true);h.SetFillColor(C.CreateColorFromRGB(40,57,78));h.SetFontColor(C.CreateColorFromRGB(255,255,255));out.SetColumnWidth(0,24);out.SetColumnWidth(1,24);out.SetActive();return {sheet:target,groups:groups.length};},'summary_created');
)JS", arguments);
    } else if (name == "editor.runApi") {
        body = officeScript("", kRunApiScript, arguments);
    } else if (name == QStringLiteral("text.insert")) {
        // Plain text at the cursor uses the editor's text paste. HTML (converted
        // Markdown) and "after" use the editor's HTML paste; "after" moves to the
        // end of the current paragraph (or of the selection's last paragraph)
        // and starts a new one, unless the cursor already sits in an empty one.
        QJsonObject layout = arguments;
        for (const char* key : {"text", "html", "position", "format"}) layout.remove(QLatin1String(key));
        const QString html = arguments["html"].toString();
        // 只读取转换器在首个元素上写入的内置风格 ID，正文片段也能沿用配色。
        static const QRegularExpression draftStyle(R"re(^<[^>]+ data-oo-style="([a-z0-9-]+)">)re");
        if (const auto* pack = findStylePack(draftStyle.match(html).captured(1))) {
            const auto word = wordStyleFor(documentStyle(*pack));
            layout["chartColors"] = QJsonArray::fromStringList(word.chartColors);
            if (!word.pageBackground.isEmpty() && !layout.contains("pageBackground"))
                layout["pageBackground"] = word.pageBackground;
        }
        if (html.contains("break-inside:avoid")) layout["keepRows"] = true;
        const QString paste = layout.isEmpty() ? QStringLiteral("pasteHtml(h,{},done)") : QStringLiteral(R"JS(
                var before=paraIds(), initial=logic.GetCurrentParagraph();
                var container=document.createElement('div');container.innerHTML=h;
                var bodyTexts=new Set(Array.from(container.children).filter(function(e){return e.tagName==='P';}).map(function(e){return e.textContent.trim();}));
                var tables=args.keepRows?B.GetDocument().GetAllTables():[];
                var existing=new Set(tables.map(function(t){return t.GetInternalId();}));
                var sourceTables=Array.from(container.querySelectorAll('table'));
                pasteHtml(h,{},function(){try{
                  if(args.chartColors)logic.openOfficeChartColors=args.chartColors;
                  pageColor(args.pageBackground);
                  if(args.keepRows){
                    var added=B.GetDocument().GetAllTables().filter(function(t){return !existing.has(t.GetInternalId());});
                    // HTML 导入会识别 thead，但不会把 CSS 的 avoid 写成 Word 的 cantSplit/keepNext。
                    if(added.length===sourceTables.length)added.forEach(function(t,index){
                      var src=sourceTables[index];
                      if(!src.rows.length||src.rows.length!==t.GetRowsCount())return;
                      for(var i=0;i<src.rows.length;i++){
                        var row=t.GetRow(i),css=src.rows[i].style;
                        // 导入器直接设置 Pr.TableHeader，桌面保存重放历史时需要一条对应的变更。
                        if(i===0&&src.tHead&&row.Row){
                          var Header=AscDFH.changesFactory[AscDFH.historyitem_TableRow_TableHeader];
                          if(row.Row.Pr.TableHeader&&Header)
                            AscCommon.History.Add(new Header(row.Row,undefined,true));
                          else if(row.Row.SetHeader)row.Row.SetHeader(true);
                        }
                        if((css.breakInside==='avoid'||src.style.breakInside==='avoid')&&row.Row&&row.Row.SetCanSplit)
                          row.Row.SetCanSplit(false);
                        if(i===0&&css.breakAfter==='avoid')for(var c=0;c<row.GetCellsCount();c++)
                          row.GetCell(c).GetContent().GetAllParagraphs().forEach(function(p){p.GetParaPr().SetKeepNext(true);});
                      }
                    });
                  }
                  if(has(args.font)||has(args.fontSize)||has(args.firstLineIndentChars)||has(args.lineHeight)||has(args.spaceBefore)||has(args.spaceAfter)){
                    logic.GetAllParagraphs({All:true}).forEach(function(p){
                      if(before[p.GetId()]&&p!==initial)return;
                      var para=B.GetByInternalId(p.GetId());if(!para||!bodyTexts.has(String(para.GetText()).trim()))return;
                      textFormat(para.GetRange(),args);paraLayout(para,args);
                    });
                  }
                  done();
                }catch(e){reply(false,'edit_failed',String(e));}})
            )JS");
        body = QStringLiteral("var t=%1,h=%2,pos=%3;"
            "var done=function(){if(!h&&typeof args!=='undefined'&&args.pageBackground)pageColor(args.pageBackground);"
            "reply(true,'inserted',{length:t.length});};"
            "if(pos==='replaceDocument'){if(!logic||!h){reply(false,'editor_not_ready',null);return;}"
            "logic.SelectAll();if(!logic.IsSelectionUse()){reply(false,'selection_changed',null);return;}}"
            "if(pos==='end'){if(!logic){reply(false,'editor_not_ready',null);return;}"
            "logic.RemoveSelection();logic.MoveCursorToEndPos(false);pos='after';}"
            "if(pos==='after'){if(!logic||!B){reply(false,'editor_not_ready',null);return;}"
            "var empty=false;if(!logic.IsSelectionUse()){var cp=logic.GetCurrentParagraph();var ap=cp&&B.GetByInternalId(cp.GetId());"
            "empty=!!ap&&ap.GetText().replace(/[\\r\\n]/g,'')==='';}"
            "if(!h)h=paras(t);if(!empty){if(!afterParagraph()){reply(false,'no_position',null);return;}h='<p></p>'+h;}}"
            "if(h){%4;return;}"
            "api.asc_PasteData(1,t,undefined,undefined,undefined,done,undefined,"
            "function(){reply(false,'selection_locked',null);});")
                   .arg(jsValue(arguments, "text"), jsValue(arguments, "html"), jsValue(arguments, "position"), paste);
        if (!layout.isEmpty()) body = officeScript(kStructureHelpers, body.toUtf8().constData(), layout);
    } else if (name == QStringLiteral("selection.getText")) {
        if (arguments.contains(QStringLiteral("paragraph"))) {
            body = structureScript(R"JS(
var p=kinds('paragraph')[args.paragraph-1];
if(!p){reply(false,'no_paragraph',null);return;}
var s=String(p.GetText({Numbering:false})||'').replace(/[\r\n]+$/,'');
reply(true,'ok',{text:s.slice(0,20000),length:s.length,truncated:s.length>20000,paragraphs:1});
)JS", arguments);
        } else body = QStringLiteral("var s=api.asc_GetSelectedText(false,{Numbering:true});"
                              "s=(s===undefined||s===null)?'':String(s);var n=0;"
                              "try{if(s&&logic&&B&&logic.IsSelectionUse()){var r=B.GetDocument().GetRangeBySelect();"
                              "var ps=r&&r.GetAllParagraphs();n=ps?ps.length:0;}}catch(e){}"
                              "reply(true,'ok',{text:s.slice(0,20000),length:s.length,truncated:s.length>20000,paragraphs:n});");
    } else if (name == QStringLiteral("selection.replace")) {
        // The editor's own "smart" replacement keeps each paragraph's and run's
        // formatting; it needs at least as many new paragraphs as are selected,
        // otherwise the HTML paste (merged into the last paragraph) is used.
        body = QStringLiteral("var t=%1,expected=%2;if(!logic||!B){reply(false,'editor_not_ready',null);return;}"
            "if(!logic.IsSelectionUse()){reply(false,'no_selection',null);return;}"
            "var norm=function(x){return String(x||'').replace(/\\s+/g,'');};"
            "if(expected!==null&&norm(api.asc_GetSelectedText(false,{}))!==norm(expected)){reply(false,'selection_changed',null);return;}"
            "var r=B.GetDocument().GetRangeBySelect();var ps=r&&r.GetAllParagraphs();var n=ps&&ps.length?ps.length:1;"
            "var parts=t.replace(/\\r\\n?/g,'\\n').split('\\n').filter(function(l){return l.trim()!=='';});"
            "if(!parts.length){reply(false,'invalid_argument',null);return;}"
            "var ok=function(){%3reply(true,'replaced_selection',{length:t.length,paragraphs:parts.length});};"
            "var plugins=window.g_asc_plugins;"
            "if(parts.length<n||!plugins||!api.pluginMethod_ReplaceTextSmart){pasteHtml(paras(parts.join('\\n')),{MergeLast:true},ok);return;}"
            "var old=plugins.onPluginMethodReturn,finished=false;"
            "var finish=function(good){if(finished)return;finished=true;plugins.onPluginMethodReturn=old;"
            "if(good)ok();else reply(false,'replace_timeout',null);};"
            "plugins.onPluginMethodReturn=function(){finish(true);};"
            "setTimeout(function(){finish(false);},12000);"
            "api.pluginMethod_ReplaceTextSmart(parts,'\\t','\\r\\n');")
                   .arg(jsValue(arguments, "text"), jsValue(arguments, "expected"),
                        // 只有定位整段时才收起程序临时建立的选区。
                        arguments.contains("paragraph") ? QStringLiteral("if(logic.IsSelectionUse())logic.MoveCursorRight(false,false);") : QString());
        if (arguments.contains(QStringLiteral("paragraph"))) {
            // 预览后可能移动了光标或修改了文档。只在原位置与全文完全匹配时才选中并复用原生智能替换。
            body.prepend(structureScript(R"JS(
var target=kinds('paragraph')[args.paragraph-1];
if(!target || !args.expected || String(target.GetText({Numbering:false})||'').replace(/[\r\n]+$/,'')!==args.expected){
  reply(false,'selection_changed',null);return;}
target.Select();
)JS", arguments));
        }
    } else if (name == "document.rawParagraphs") {
        body = QStringLiteral(R"JS(
if(!B || !wordDoc()){reply(false,'editor_not_ready',null);return;}
var lines=B.GetDocument().GetAllParagraphs().map(function(p){
  // 只计入正文中的制表符与换行，不让引擎在段尾或表格单元格间补字符。
  return String(p.Paragraph.GetText({Numbering:false,ParaSeparator:'',TableCellSeparator:'',
    TableRowSeparator:'',TabSymbol:'\t',NewLineSeparator:'\n'})||'');
});
reply(true,'raw_paragraphs',{lines:lines});
)JS");
    } else if (name == QStringLiteral("document.getText")) {
        // Top-level paragraphs and tables, without touching the selection:
        // headings keep a Markdown marker, list numbers stay, table rows become
        // "| a | b |" lines.
        body = QStringLiteral("if(!B){reply(false,'editor_not_ready',null);return;}"
            "var d=B.GetDocument(),out=[],n=d.GetElementsCount();"
            "for(var i=0;i<n;i++){var e=d.GetElement(i),k=e.GetClassType();"
            "if(k==='paragraph'){var st=e.GetStyle(),nm=st?st.GetName():'';var m=/^(?:heading|\\u6807\\u9898)\\s*(\\d)/i.exec(nm);"
            "var x=e.GetText({Numbering:true}).replace(/[\\r\\n]+$/,'');out.push((m?new Array(+m[1]+1).join('#')+' ':'')+x);}"
            "else if(k==='table'){for(var r=0;r<e.GetRowsCount();r++){var row=e.GetRow(r),cells=[];"
            "for(var c=0;c<row.GetCellsCount();c++)cells.push(row.GetCell(c).GetContent().GetText({}).replace(/[\\r\\n]+/g,' ').trim());"
            "out.push('| '+cells.join(' | ')+' |');}}"
            "else{try{out.push(e.GetContent().GetText({}).replace(/[\\r\\n]+$/,''));}catch(x){}}}"
            "var text=out.join('\\n');"
            "reply(true,'read',{text:text.slice(0,40000),tail:text.length>40000?text.slice(-950):undefined,length:text.length,truncated:text.length>40000,blocks:n});");
    } else if (name == QStringLiteral("document.replaceText")) {
        body = QStringLiteral("var f=%1,rp=%2;if(!logic){reply(false,'editor_not_ready',null);return;}"
            "var clear=function(){try{if(logic.ClearSearch)logic.ClearSearch();}catch(e){}};"
            "var props=new AscCommon.CSearchSettings();props.SetText(f);props.SetMatchCase(true);"
            "var engine=logic.Search(props);var n=engine?engine.Count:0;"
            "if(!n){clear();reply(false,'not_found',{find:f});return;}"
            "logic.ReplaceSearchElement(rp,true,null,false);clear();reply(true,'replaced',{count:n});")
                   .arg(jsValue(arguments, "find"), jsValue(arguments, "replace"));
    } else if (name == QStringLiteral("document.outline")) {
        body = structureScript(kOutlineScript, arguments);
    } else if (name == QStringLiteral("sheet.read")) {
        body = officeScript(kSheetHelpers, kSheetReadScript, arguments);
    } else if (name == QStringLiteral("cells.set")) {
        body = officeScript(kSheetHelpers, kCellsSetScript, arguments);
    } else if (name == QStringLiteral("cells.format")) {
        body = officeScript(kSheetHelpers, kCellsFormatScript, arguments);
    } else if (name == QStringLiteral("cells.fit")) {
        body = officeScript(kSheetHelpers, kCellsFitScript, arguments);
    } else if (name == QStringLiteral("sheet.printFit")) {
        body = officeScript(kSheetHelpers, kSheetPrintFitScript, arguments);
    } else if (name == "sheet.view") {
        auto a = arguments;
        if (const auto* pack = findStylePack(a.value("style").toString()))
            a["chartColors"] = QJsonArray::fromStringList(wordStyleFor(documentStyle(*pack)).chartColors);
        body = officeScript(kSheetHelpers, R"JS(
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
edit(function(){
  if(has(args.sheet))sh.SetActive();
  sh.SetDisplayGridlines(bool(args.gridlines));
  if(args.chartColors)sh.worksheet.openOfficeChartColors=args.chartColors;
  return {gridlines:bool(args.gridlines)};
},'sheet_view');
)JS", a);
    } else if (name == QStringLiteral("sheet.freeze")) {
        body = officeScript(kSheetHelpers, R"JS(
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
edit(function(){
  if(has(args.sheet))sh.SetActive();
  var rows=+args.rows||0,cols=+(has(args.cols)?args.cols:args.columns)||0;
  if(bool(args.unfreeze))rows=cols=0;
  var panes=typeof sh.GetFreezePanes==='function'?sh.GetFreezePanes():null;
  var method=!rows&&!cols?'Unfreeze':!cols?'FreezeRows':!rows?'FreezeColumns':'FreezeAt';
  if(!panes||typeof panes[method]!=='function')return {refused:'freeze_unavailable'};
  if(!rows&&!cols)panes.Unfreeze();
  else if(!cols)panes.FreezeRows(rows);
  else if(!rows)panes.FreezeColumns(cols);
  // FreezeAt 冻结直到传入范围的右下角（含该格）。
  else panes.FreezeAt(sh.GetRange(name(rows-1,cols-1)));
  return {sheet:sh.GetName(),rows:rows,cols:cols,columns:cols};
},'frozen');
)JS", arguments);
    } else if (name == "cells.validate") {
        body = officeScript(kSheetHelpers, R"JS(
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
edit(function(){
  if(has(args.sheet))sh.SetActive();
  var g=sh.GetRange(args.range);
  if(g&&typeof g._checkProtection==='function'&&!g._checkProtection())return {refused:'validation_failed'};
  if(!g||typeof g.GetValidation!=='function')return {refused:'validation_unavailable'};
  var validation=g.GetValidation();
  if(!validation||typeof validation.Add!=='function')return {refused:'validation_unavailable'};
  // 不删除已设置的验证规则。Builder 接受列表数组并自行引用、转义与记录历史。
  if(Array.isArray(validation.validations)&&validation.validations.some(function(v){return v.ranges&&v.ranges.length;}))
    return {refused:'validation_exists'};
  var added=validation.Add('xlValidateList',undefined,undefined,args.list);
  if(!added||(typeof validation.GetType==='function'&&validation.GetType()!=='xlValidateList'))
    return {refused:'validation_failed'};
  return {sheet:sh.GetName(),range:args.range,items:args.list.length};
},'validated');
)JS", arguments);
    } else if (name == QStringLiteral("cells.conditionalFormat")) {
        body = officeScript(kSheetHelpers, R"JS(
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
edit(function(){if(has(args.sheet))sh.SetActive();var fc=sh.GetRange(args.range).GetFormatConditions(),cond=null;
 var ops={greaterThan:'xlGreater',lessThan:'xlLess',between:'xlBetween',equal:'xlEqual',notEqual:'xlNotEqual',greaterOrEqual:'xlGreaterEqual',lessOrEqual:'xlLessEqual'};
 if(ops[args.rule])cond=fc.Add('xlCellValue',ops[args.rule],args.value,args.value2);
 else if(args.rule==='textContains')cond=fc.Add('xlTextString',undefined,args.value);
 else if(args.rule==='top10'){cond=fc.AddTop10();if(has(args.value)&&cond&&typeof cond.SetRank==='function')cond.SetRank(+args.value);}
 else if(args.rule==='colorScale')fc.AddColorScale(args.value==='2'?2:3);else {var bar=fc.AddDatabar();if(bar&&args.fillColor)bar.SetBarColor(color(args.fillColor));}
 function color(v){var x=rgb(v);return C.CreateColorFromRGB(x[0],x[1],x[2]);}
 if(cond&&has(args.fillColor)&&typeof cond.SetFillColor==='function')cond.SetFillColor(color(args.fillColor));
 var f=cond&&typeof cond.GetFont==='function'?cond.GetFont():null;if(f&&has(args.textColor))f.SetColor(color(args.textColor));if(f&&has(args.bold))f.SetBold(bool(args.bold));
 return {sheet:sh.GetName(),range:args.range};},'conditional_format');
)JS", arguments);
    } else if (name == QStringLiteral("cells.sort")) {
        body = officeScript(kSheetHelpers, kCellsSortScript, arguments);
    } else if (name == QStringLiteral("cells.filter")) {
        body = officeScript(kSheetHelpers, kCellsFilterScript, arguments);
    } else if (name == QStringLiteral("cells.clearFilter")) {
        body = officeScript(kSheetHelpers, kCellsClearFilterScript, arguments);
    } else if (name == QStringLiteral("cells.removeDuplicates")) {
        body = officeScript(kSheetHelpers, kCellsRemoveDuplicatesScript, arguments);
    } else if (name == QStringLiteral("chart.add")) {
        auto a = arguments;
        const auto* pack = findStylePack(a.value("style").toString("keynote-swiss"));
        if (pack) a[a.contains("style") ? "styleColors" : "defaultColors"] =
            QJsonArray::fromStringList(wordStyleFor(documentStyle(*pack)).chartColors);
        body = officeScript(kSheetHelpers, kChartAddScript, a);
    } else if (name == QStringLiteral("sheet.add")) {
        body = officeScript(kSheetHelpers, kSheetAddScript, arguments);
    } else if (name == QStringLiteral("sheet.rename")) {
        body = officeScript(kSheetHelpers, kSheetRenameScript, arguments);
    } else if (name == QStringLiteral("slides.read")) {
        body = officeScript(kSlideHelpers, kSlidesReadScript, arguments);
    } else if (name == QStringLiteral("slide.add")) {
        if (arguments.contains("layout") || arguments.contains("style") || arguments.contains("replaceBlank") || arguments.contains("pageLabel")) {
            QJsonObject styled = arguments;
            const auto style = arguments.value("style").toString("fluent-light");
            if (!slideStyleIds().contains(style)) return {};
            if (!styled.contains("layout") && styled.contains("subtitle") && !styled.contains("points")) styled["layout"] = "cover";
            styled.insert("visual", slideStyleFor(style).toJson());
            body = officeScript(kSlideHelpers, kStyledSlideScript, styled);
        } else {
            body = officeScript(kSlideHelpers, kSlideAddScript, arguments);
        }
    } else if (name == "slides.theme" || name == "slide.insertTable" || name == "slide.insertShape" || name == "slide.styleElement") {
        auto slideArguments = arguments; slideArguments["operation"] = name;
        const auto palette = arguments.value("palette").toString();
        if (name == "slides.theme" && !slideStyleName(palette).isEmpty())
            slideArguments["visual"] = slideStyleFor(palette).toJson();
        body = officeScript(kSlideHelpers, kSlideEditScript, slideArguments);
    } else if (name == QStringLiteral("slide.setText")) {
        body = officeScript(kSlideHelpers, kSlideSetTextScript, arguments);
    } else if (name == QStringLiteral("table.read")) {
        body = structureScript(kTableReadScript, arguments);
    } else if (name == QStringLiteral("table.setCell")) {
        body = structureScript(kSetCellScript, arguments);
    } else if (name == QStringLiteral("format.cells")) {
        body = structureScript(kFormatCellsScript, arguments);
    } else if (name == "document.cleanup") {
        body = structureScript(R"JS(
edit(function(){
  var doc=B.GetDocument(),empty=false,removed=0,spaces=0,converted=0,drop=[];
  blocks().forEach(function(p,index){
    if(p.GetClassType()!=='paragraph'||p.Paragraph.SectPr||p.Paragraph.GetNumPr()){
      empty=false;return;
    }
    var runs=[],text='';
    for(var i=0;i<p.GetElementsCount();i++){
      var r=p.GetElement(i);
      if(!r||r.GetClassType()!=='run'||!r.Run.Content.every(function(e){return e.IsText()||e.IsSpace();})){
        empty=false;return;
      }
      var s=r.GetText();runs.push({r:r,start:text.length,s:s});text+=s;
    }
    var first=text.search(/[^ 　]/),last=text.replace(/[ 　]+$/,'').length;
    if(first<0&&empty){drop.push(index);return;}
    empty=first<0;
    runs.forEach(function(a){
      var s=a.s.slice(Math.max(0,first-a.start),Math.max(0,last-a.start));
      spaces+=a.s.length-s.length;
      if(bool(args.halfWidth))s=s.replace(/[Ａ-Ｚａ-ｚ０-９]/g,function(c){converted++;return String.fromCharCode(c.charCodeAt(0)-65248);});
      if(s!==a.s){a.r.ClearContent();if(s)a.r.AddText(s);}
    });
  });
  drop.reverse().forEach(function(i){if(doc.RemoveElement(i))removed++;});
  return {removed:removed,spaces:spaces,converted:converted};
},'cleaned');
)JS", arguments);
    } else if (name == "cells.cleanData") {
        body = officeScript(kSheetHelpers, R"JS(
var ws=api.wbModel.getActiveWs(),sh=C.GetActiveSheet(),used=usedOf(ws);
var box=has(args.range)?area(args.range):used;
if(!box||box.r1<0||box.c1<0||box.r2>=1048576||box.c2>=16384){reply(false,'bad_address',null);return;}
var endRow=Math.min(used.r2,box.r2),endCol=Math.min(used.c2,box.c2);
var drop=bool(args.removeEmptyRows),trim=bool(args.trim),numbers=bool(args.numbers),sep=args.delimiter;
if((endRow-box.r1+1)*(drop?used.c2+1:Math.max(0,endCol-box.c1+1))>500000){
  reply(false,'clean_large',null);return;
}
var writes=[],remove=[],converted=0,split=0;
var occupied=function(cell){return cell.getFormula()||String(cell.getValueWithoutFormat()).trim()!=='';};
// 撤销和样式会扩大工作表的物理范围。仅删除数据边界以内的空行。
if(drop){
  var hasContent=function(row){
    for(var col=0;col<=used.c2;col++){
      var x=ws.getCell3(row,col);
      if(x.getFormula()||String(x.getValueWithoutFormat())!=='')return true;
    }
    return false;
  };
  while(endRow>=box.r1&&!hasContent(endRow))endRow--;
  if(!has(args.range))while(box.r1<=endRow&&!hasContent(box.r1))box.r1++;
}
for(var r=box.r1;r<=endRow;r++){
  var empty=drop,first=writes.length;
  for(var c=drop?0:box.c1;c<=(drop?used.c2:endCol);c++){
    var cell=ws.getCell3(r,c);
    if(occupied(cell))empty=false;
    if(c<box.c1||c>endCol||cell.getFormula()||cell.getType()!==AscCommon.CellValueType.String)continue;
    var raw=String(cell.getValueWithoutFormat()),parts=sep&&c===box.c1?raw.split(sep):[raw];
    if(parts.length>1)split++;
    for(var k=0;k<parts.length;k++){
      if(k){
        if(c+k>=16384){reply(false,'bad_address',null);return;}
        var target=ws.getCell3(r,c+k);
        if(target.getFormula()||String(target.getValueWithoutFormat())!==''||ws.getMergedByCell(r,c+k)){
          reply(false,'clean_occupied',{cell:name(r,c+k)});return;
        }
      }
      var text=trim?parts[k].trim():parts[k];
      var asNumber=numbers&&/^[+-]?(?:0|[1-9]\d*)(?:\.\d+)?$/.test(text)
          &&text.replace(/^[+-]?0*\.?0*/,'').replace('.','').length<=15&&isFinite(Number(text));
      if(!asNumber&&parts.length===1&&text===raw)continue;
      if(ws.getMergedByCell(r,c)){reply(false,'clean_merged',{cell:name(r,c)});return;}
      writes.push({r:r,c:c+k,text:text,num:asNumber});
      if(asNumber)converted++;
    }
  }
  if(empty){remove.push(r);writes.length=first;}
}
var counts={cells:writes.length,removed:remove.length,converted:converted,split:split};
if(!writes.length&&!remove.length){reply(true,'clean_data',counts);return;}
edit(function(){
  writes.forEach(function(w){
    var dst=sh.GetRangeByNumber(w.r,w.c);
    if(w.num){dst.SetNumberFormat('General');dst.SetValue(Number(w.text));}
    else if(w.text==='')dst.ClearContents();
    else dst.SetValue("'"+w.text);
  });
  for(var j=remove.length-1;j>=0;j--){
    var last=remove[j];
    while(j>0&&remove[j-1]===remove[j]-1)j--;
    sh.GetRange('A'+(remove[j]+1)+':A'+(last+1)).GetEntireRow().Delete('up');
  }
  return counts;
},'clean_data');
)JS", arguments);
    } else if (name == "cells.highlightDuplicates") {
        body = officeScript(kSheetHelpers, R"JS(
var box=rangeOf(api.wbModel.getActiveWs(),args.range);
if(has(args.range))box=area(args.range);
if(!box){reply(false,'bad_address',null);return;}
edit(function(){
 var range=boxName(box),rule=C.GetActiveSheet().GetRange(range).GetFormatConditions().AddUniqueValues();
 rule.SetDupeUnique('xlDuplicate');rule.SetFillColor(C.CreateColorFromRGB(255,209,204));
 return {range:range};
},'conditional_format');
)JS", arguments);
    } else if (name == "sheet.combine") {
        body = officeScript(kSheetHelpers, R"JS(
var title='合并汇总',data=[],header='',count=0,budget=500000;
if(C.GetSheet(title)){reply(false,'sheet_exists',{name:title});return;}
for(var i=0;i<api.wbModel.getWorksheetCount();++i){
 var ws=api.wbModel.getWorksheet(i),box=usedOf(ws),rows=[],width=0;
 budget-=(1+box.r2)*(1+box.c2);
 if(budget<0){reply(false,'too_many_cells',null);return;}
 for(var r=0;r<=box.r2;r++){
   var row=[];
   for(var c=0;c<=box.c2;c++){
     var v=ws.getCell3(r,c).getValue();
     row.push(typeof v==='string'&&v.charAt(0)==='='?"'"+v:v);
   }
   while(row.length&&String(row[row.length-1])==='')row.pop();
   if(row.length){width=Math.max(width,row.length);rows.push(row);}
 }
 if(!rows.length)continue;
 var key=JSON.stringify(rows[0]);
 if(width!==rows[0].length||(count&&header!==key)){reply(false,'incompatible',null);return;}
 if(count++)rows.shift();header=key;
 rows.forEach(function(row){while(row.length<width)row.push('');data.push(row);});
}
if(count<2){reply(false,'incompatible',null);return;}
edit(function(){
 C.AddSheet(title);var made=C.GetSheet(title);made.SetActive();
 made.GetRange('A1:'+name(data.length-1,data[0].length-1)).SetValue(data);
 return {sheets:count,rows:data.length};
},'combined');
)JS", arguments);
    } else if (name == "page.setup") {
        body = structureScript(kPageSetupScript, arguments);
    } else if (name == "document.headerFooter") {
        body = structureScript(kHeaderFooterScript, arguments);
    } else if (name == "document.insertBreak" || name == "document.insertRule") {
        body = structureScript(kBreakOrRuleScript, arguments);
    } else if (name == "document.insertToc") {
        body = structureScript(kTocScript, arguments);
    } else if (name == "table.style") {
        body = structureScript(kTableStyleScript, arguments);
    } else if (name == QStringLiteral("format.paragraphs")) {
        body = structureScript(kFormatParagraphsScript, arguments);
    } else if (name == QStringLiteral("format.text")) {
        body = structureScript(kFormatTextScript, arguments);
    } else if (name == QStringLiteral("format.read")) {
        body = structureScript(kFormatReadScript, arguments);
    } else if (name == QStringLiteral("format.selection")) {
        body = structureScript(kFormatSelectionScript, arguments);
    } else if (name == QStringLiteral("selection.select")) {
        body = structureScript(kSelectScript, arguments);
    } else if (name == QStringLiteral("edit.undo")) {
        body = QStringLiteral("if(api.asc_getCanUndo&&!api.asc_getCanUndo()){reply(false,'nothing_to_undo',null);return;}"
                              "api.Undo();reply(true,'undone',null);");
    } else if (name == QStringLiteral("edit.redo")) {
        body = QStringLiteral("if(api.asc_getCanRedo&&!api.asc_getCanRedo()){reply(false,'nothing_to_redo',null);return;}"
                              "api.Redo();reply(true,'redone',null);");
    }
    // pasteHtml: the editor's HTML paste gives each new paragraph's mark (the look its list
    // number or bullet takes) the HTML's font and size without a change record, and the desktop
    // save and PDF export replay the change records over the file, so the marks were lost there:
    // list numbers came out in 11pt 等线 beside 16pt 仿宋 text (seen 2026-12-06). keepMarks records
    // each new paragraph's mark as it already is, inside the paste's own undo step (an undo shows
    // nothing different); only if that step was already handed to the save does it get its own.
    return QStringLiteral("(function(){var id=%1;"
        "function reply(ok,code,value){try{window.AscDesktopEditor.execCommand('openoffice:command',"
        "JSON.stringify({id:id,ok:ok,code:code,value:value}));}catch(e){}}"
        "try{var api=(window.Asc&&window.Asc.editor)||window.editor;"
        "if(!api){reply(false,'editor_not_ready',null);return;}"
        "var B=window.AscBuilder&&AscBuilder.Word&&AscBuilder.Word.Api;"
        "var logic=api.WordControl&&api.WordControl.m_oLogicDocument;"
        "var esc=function(x){return x.replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;');};"
        "var paras=function(x){return x.replace(/\\r\\n?/g,'\\n').split('\\n').filter(function(l){return l.trim()!=='';})"
        ".map(function(l){return '<p>'+esc(l)+'</p>';}).join('');};"
        "var wordDoc=function(){return !!(logic&&logic.GetAllParagraphs&&logic.IsDocumentEditor&&logic.IsDocumentEditor());};"
        "var paraIds=function(){var s={};if(wordDoc())logic.GetAllParagraphs({All:true}).forEach(function(p){s[p.GetId()]=1;});return s;};"
        "var keepMarks=function(before){try{var H=AscCommon.History,"
        "C=AscDFH.changesFactory&&AscDFH.changesFactory[AscDFH.historyitem_TextPr_Value];"
        "if(!C||!wordDoc()||!H.CanAddChanges())return;"
        "var fresh=logic.GetAllParagraphs({All:true}).filter(function(p){"
        "return !before[p.GetId()]&&p.TextPr&&p.TextPr.Value&&!p.TextPr.Value.Is_Empty();});"
        "if(!fresh.length)return;if(H.SavedIndex!==null&&H.SavedIndex>=H.Index)H.Create_NewPoint(0);"
        "fresh.forEach(function(p){var v=p.TextPr.Value;H.Add(new C(p.TextPr,v.Copy(),v));});}catch(e){}};"
        "var pasteHtml=function(h,o,cb){var before=paraIds();"
        "api._pluginMethod_PasteHtml(h,function(){keepMarks(before);if(cb)cb();},o);};"
        "var afterParagraph=function(){var p=null;"
        "if(logic.IsSelectionUse()){var r=B.GetDocument().GetRangeBySelect();var ps=r&&r.GetAllParagraphs();if(ps&&ps.length)p=ps[ps.length-1];}"
        "else{var c=logic.GetCurrentParagraph();if(c)p=B.GetByInternalId(c.GetId());}"
        "if(!p)return false;p.Select();logic.MoveCursorRight(false,false);return true;};"
        "%2"
        "}catch(e){reply(false,'script_error',String((e&&e.message)||e).slice(0,300));}})();")
        .arg(jsString(QString::number(id)), body);
}

// The editor's own theme machinery (web-apps Common.UI.Themes): going dark
// remembers the light theme in use and picks its dark partner (the modern
// "White" theme pairs with "Night", the others with "Dark"), then turns on the
// editor's dark document mode; going light restores the remembered theme.
// Display only; the document file is unaffected.
QString appearanceScript(bool dark)
{
    if (dark)
        return QStringLiteral("(function(){try{var t=window.Common&&Common.UI&&Common.UI.Themes;if(!t)return;"
            "var current=t.currentThemeId();if(!t.isDarkTheme(current))window.__openOfficeLightTheme=current;"
            "var light=window.__openOfficeLightTheme||current;"
            "t.setTheme(/white/.test(light)?'theme-night':'theme-dark','native');"
            "t.setContentTheme('dark',true);}catch(e){}})();");
    return QStringLiteral("(function(){try{var t=window.Common&&Common.UI&&Common.UI.Themes;if(!t)return;"
        "if(t.isDarkTheme(t.currentThemeId()))t.setTheme(window.__openOfficeLightTheme||'theme-light','native');"
        "}catch(e){}})();");
}

// 创作手感 (writing_feel.js, a resource). install: the whole file, which sets
// itself up once per view and only in the text editor; otherwise only the
// switches, for a view that already has it. Every non-ASCII code unit is written
// as \uXXXX (same meaning in JavaScript strings, comments and identifiers) because
// the script crosses std::string and CEF string conversions.
QString writingFeelScript(const WritingFeel& feel, bool dark, bool install)
{
    static const QString body = [] {
        QFile file(QStringLiteral(":/writing_feel.js"));
        if (!file.open(QIODevice::ReadOnly)) return QString();
        QFile ribbon(QStringLiteral(":/ribbon_launchers.js"));
        if (!ribbon.open(QIODevice::ReadOnly)) return QString();
        const QString source = QString::fromUtf8(file.readAll()) + QStringLiteral("\n;") + QString::fromUtf8(ribbon.readAll());
        QString ascii;
        ascii.reserve(source.size() + 64);
        for (const QChar character : source) {
            const ushort unit = character.unicode();
            if (unit < 0x80) ascii += character;
            else ascii += QStringLiteral("\\u%1").arg(unit, 4, 16, QLatin1Char('0'));
        }
        return ascii;
    }();
    if (install && body.isEmpty()) return {};
    const auto flag = [](bool on) { return on ? QStringLiteral("true") : QStringLiteral("false"); };
    const QString configure = QStringLiteral(
        "\n;(function(){try{var f=window.__openOfficeFeel;if(f)f.configure({typing:%1,toolbar:%2,markdown:%3,"
        "focus:%4,typewriter:%5,motion:%6,reduced:%7,dark:%8});}catch(e){}})();")
        .arg(flag(feel.typing), flag(feel.toolbar), flag(feel.markdown), flag(feel.focus), flag(feel.typewriter),
             flag(feel.motion), flag(feel.reducedMotion), flag(dark));
    return install ? body + configure : configure;
}

QString commandMessage(const QString& code, const QJsonObject& value, const QString& detail)
{
    if (code == "run_api") return "高级文档脚本执行完成。" + value["summary"].toString();
    if (code == "note_inserted") return "已插入注释。";
    if (code == "image_inserted") return "已插入图片。";
    if (code == "converted") return "已完成简繁转换。";
    if (code == "summary_created") return QString("已创建汇总工作表“%1”。").arg(value["sheet"].toString());
    if (code == QStringLiteral("inserted"))
        return QStringLiteral("已插入 %1 个字符。").arg(value.value(QStringLiteral("length")).toInt());
    if (code == QStringLiteral("ok")) {
        const int length = value.value(QStringLiteral("length")).toInt();
        return length ? QStringLiteral("已读取选中文字（%1 个字符）。").arg(length)
                      : QStringLiteral("当前没有选中文字。");
    }
    if (code == QStringLiteral("undone")) return QStringLiteral("已撤销上一步。");
    if (code == QStringLiteral("redone")) return QStringLiteral("已重做上一步。");
    if (code == QStringLiteral("nothing_to_undo")) return QStringLiteral("没有可撤销的操作。");
    if (code == QStringLiteral("nothing_to_redo")) return QStringLiteral("没有可重做的操作。");
    if (code == QStringLiteral("selection_locked")) return QStringLiteral("当前位置不能插入文字。");
    if (code == QStringLiteral("read")) {
        const int length = value.value(QStringLiteral("length")).toInt();
        return value.value(QStringLiteral("truncated")).toBool()
            ? QStringLiteral("已读取全文（共 %1 个字符，只取了前 40000 个）。").arg(length)
            : QStringLiteral("已读取全文（%1 个字符）。").arg(length);
    }
    if (code == QStringLiteral("replaced_selection")) return QStringLiteral("已替换选中的文字，可以撤销。");
    if (code == QStringLiteral("replaced"))
        return QStringLiteral("已替换 %1 处，可以撤销。").arg(value.value(QStringLiteral("count")).toInt());
    if (code == QStringLiteral("not_found")) return QStringLiteral("文档里没有找到这段文字，可能已经改过了。");
    if (code == QStringLiteral("no_selection")) return QStringLiteral("请先在文档里选中要修改的文字。");
    if (code == QStringLiteral("selection_changed"))
        return QStringLiteral("选中的内容和原来不一样了。请重新选中原文再试，或用“插到后面”。");
    if (code == QStringLiteral("replace_timeout")) return QStringLiteral("编辑器没有及时完成替换，请检查文档后再试。");
    if (code == QStringLiteral("no_position")) return QStringLiteral("找不到可以插入的位置。");
    if (code == QStringLiteral("invalid_argument")) return QStringLiteral("命令参数无效。");
    if (code == QStringLiteral("format_read"))
        return QStringLiteral("找到 %1 处，已读取格式。").arg(value.value(QStringLiteral("count")).toInt());
    if (code == QStringLiteral("outline"))
        return QStringLiteral("已读取文档结构：%1 段、%2 张表格。")
            .arg(value.value(QStringLiteral("paragraphs")).toInt()).arg(value.value(QStringLiteral("tables")).toInt());
    if (code == QStringLiteral("table"))
        return QStringLiteral("已读取第 %1 张表格（%2 行 %3 列）。").arg(value.value(QStringLiteral("table")).toInt())
            .arg(value.value(QStringLiteral("rowsCount")).toInt()).arg(value.value(QStringLiteral("columns")).toInt());
    if (code == QStringLiteral("cell_set"))
        return QStringLiteral("已修改第 %1 张表格第 %2 行第 %3 列，可以撤销。").arg(value.value(QStringLiteral("table")).toInt())
            .arg(value.value(QStringLiteral("row")).toInt()).arg(value.value(QStringLiteral("column")).toInt());
    if (code == QStringLiteral("unchanged")) return QStringLiteral("这一格本来就是这些文字，没有改动。");
    if (code == "cleaned") return QString("已移除 %1 个多余空段，清理 %2 个空格，转换 %3 个全角字符。").arg(value["removed"].toInt()).arg(value["spaces"].toInt()).arg(value["converted"].toInt());
    if (code == "combined") return QString("已合并 %1 张表，共 %2 行。").arg(value["sheets"].toInt()).arg(value["rows"].toInt());
    if (code == "incompatible") return "至少需要两张表头相同的非空工作表，请检查表头。";
    if (code == "page_setup") return "已更新页面设置，可以撤销。";
    if (code == "freeze_unavailable") return "当前表格引擎不支持冻结窗格。";
    if (code == "validation_unavailable") return "当前表格引擎不支持原生下拉列表。";
    if (code == "validation_exists") return "该区域已有数据验证，已保留原规则。";
    if (code == "validation_failed") return "无法添加下拉列表，请检查区域和选项。";
    if (code == "validated") return QString("已为 %1 设置 %2 个下拉选项。").arg(value["range"].toString()).arg(value["items"].toInt());
    if (code == "filter_conflict") return "已有表格或筛选区域与目标冲突，已保留原设置。";
    if (code == "filter_enabled") return QString("已启用 %1 的筛选按钮。").arg(value["range"].toString());
    if (code == "sheet_view") return value["gridlines"].toBool() ? "已显示默认网格线。" : "已隐藏默认网格线。";
    if (code == "frozen") return value["rows"].toInt() || value["columns"].toInt()
        ? QString("已冻结前 %1 行、前 %2 列。").arg(value["rows"].toInt()).arg(value["columns"].toInt()) : QString("已取消冻结窗格。");
    if (code == "raw_paragraphs") return "已读取正文段落。";
    if (code == "clean_large") return "数据区较大，请缩小处理区域后重试。";
    if (code == "clean_occupied") return QString("分列目标 %1 已占用或已合并，未更改数据。").arg(value["cell"].toString());
    if (code == "clean_merged") return QString("区域含合并单元格 %1，未更改数据。").arg(value["cell"].toString());
    if (code == "clean_data")
        return QString("已清洗 %1 个单元格、删除 %2 个空行、转换 %3 个数字、分列 %4 行。")
            .arg(value["cells"].toInt()).arg(value["removed"].toInt())
            .arg(value["converted"].toInt()).arg(value["split"].toInt());
    if (code == "conditional_format") return QString("已为 %1 设置条件格式。").arg(value["range"].toString());
    if (code == "slide_updated") return "已更新演示文稿，可以撤销。";
    if (code == "element_not_found") return "未找到指定的幻灯片元素。";
    if (code == "sorted" && value.contains("keys"))
        return QString("已对 %1 按 %2 排序（%3 行）。").arg(value["range"].toString(), value["keys"].toString()).arg(value["rows"].toInt());
    if (code == "header_footer") return "已更新页眉页脚设置，可以撤销。";
    if (code == "rule_inserted") return "已插入水平分割线，可以撤销。";
    if (code == "break_inserted") return "已插入分隔符，可以撤销。";
    if (code == "toc_inserted") return "已插入自动目录，可以撤销。";
    if (code == "width_mismatch") return QString("第 %1 行有 %2 列，与指定的列宽数量不符。").arg(value["row"].toInt()).arg(value["columns"].toInt());
    if (code == QStringLiteral("formatted")) {
        if (value.contains(QStringLiteral("cells")))
            return QStringLiteral("已设置 %1 个单元格的格式，可以撤销。").arg(value.value(QStringLiteral("cells")).toInt());
        if (value.contains(QStringLiteral("paragraphs")))
            return QStringLiteral("已设置 %1 段的格式，可以撤销。").arg(value.value(QStringLiteral("paragraphs")).toInt());
        if (value.contains(QStringLiteral("selection"))) return QStringLiteral("已设置选中文字的格式，可以撤销。");
        return QStringLiteral("已设置 %1 处文字的格式，可以撤销。").arg(value.value(QStringLiteral("count")).toInt());
    }
    if (code == QStringLiteral("selected")) return QStringLiteral("已选中。");
    if (code == QStringLiteral("sheet"))
        return QStringLiteral("已读取工作表“%1”（%2）。").arg(value.value(QStringLiteral("sheet")).toString(),
                                                         value.value(QStringLiteral("range")).toString());
    if (code == QStringLiteral("cells_set")) {
        const int formulas = value.value(QStringLiteral("formulas")).toInt();
        return QStringLiteral("已写入 %1–%2 的 %3 格%4，可以撤销。").arg(value.value(QStringLiteral("start")).toString(),
                                                                    value.value(QStringLiteral("end")).toString())
            .arg(value.value(QStringLiteral("cells")).toInt())
            .arg(formulas ? QStringLiteral("（含 %1 个公式）").arg(formulas) : QString());
    }
    if (code == QStringLiteral("slides"))
        return QStringLiteral("已读取 %1 页幻灯片（现在在第 %2 页）。").arg(value.value(QStringLiteral("count")).toInt())
            .arg(value.value(QStringLiteral("current")).toInt());
    if (code == QStringLiteral("slide_added"))
        return QStringLiteral("已加了一页幻灯片（第 %1 页%2），可以撤销。").arg(value.value(QStringLiteral("slide")).toInt())
            .arg(value.value(QStringLiteral("layout")).toString().isEmpty() ? QString()
                 : QStringLiteral("，版式“%1”").arg(value.value(QStringLiteral("layout")).toString()));
    if (code == QStringLiteral("slide_text_set"))
        return QStringLiteral("已改第 %1 页的文字，可以撤销。").arg(value.value(QStringLiteral("slide")).toInt());
    if (code == QStringLiteral("sorted"))
        return QStringLiteral("已把 %1 按 %2 列%3排好（%4 行），可以撤销。").arg(value.value(QStringLiteral("range")).toString(),
                                                                      value.value(QStringLiteral("by")).toString(),
                                                                      value.value(QStringLiteral("order")).toString() == QStringLiteral("desc")
                                                                          ? QStringLiteral("从大到小") : QStringLiteral("从小到大"))
            .arg(value.value(QStringLiteral("rows")).toInt());
    if (code == QStringLiteral("filtered")) {
        if (value.value(QStringLiteral("shown")).toInt() == 0)
            return QStringLiteral("已筛选，但一行都不符合，全部隐藏了（%1 行，没有删除）：可能选错了列，可以撤销。")
                .arg(value.value(QStringLiteral("hidden")).toInt());
        return QStringLiteral("已筛选：显示 %1 行，隐藏 %2 行（没有删除），可以撤销。").arg(value.value(QStringLiteral("shown")).toInt())
            .arg(value.value(QStringLiteral("hidden")).toInt());
    }
    if (code == QStringLiteral("unfiltered")) return QStringLiteral("已取消筛选，所有行都显示出来了，可以撤销。");
    if (code == QStringLiteral("no_filter")) return QStringLiteral("这个工作表没有筛选。");
    if (code == QStringLiteral("fitted")) {
        const QJsonArray capped = value.value(QStringLiteral("capped")).toArray();
        QStringList letters;
        for (const QJsonValue& letter : capped) letters << letter.toString();
        return QStringLiteral("已把 %1 的列宽调整到能放下内容%2，可以撤销。").arg(value.value(QStringLiteral("range")).toString(),
            letters.isEmpty() ? QString() : QStringLiteral("（%1 列太长，限宽后自动换行）").arg(letters.join(QStringLiteral("、"))));
    }
    if (code == QStringLiteral("print_fit")) {
        const int pages = value.value(QStringLiteral("pagesWide")).toInt();
        return pages > 0 ? QStringLiteral("打印时所有列会缩到 %1 页宽（行多时照常往下分页），可以撤销。").arg(pages)
                         : QStringLiteral("已取消打印缩放，按 100% 打印，可以撤销。");
    }
    if (code == QStringLiteral("merge_would_lose")) {
        QStringList filled;
        for (const QJsonValue& cell : value.value(QStringLiteral("filled")).toArray()) filled << cell.toString();
        return QStringLiteral("没有合并：%1 里除了左上角一格，%2 也有内容，合并会把它们丢掉。请先清空或移走这些格。")
            .arg(value.value(QStringLiteral("range")).toString(),
                 filled.isEmpty() ? QStringLiteral("别的格") : filled.join(QStringLiteral("、")));
    }
    if (code == QStringLiteral("deduped"))
        return QStringLiteral("已删除 %1 行重复的（每组留第一行），可以撤销。").arg(value.value(QStringLiteral("removed")).toInt());
    if (code == QStringLiteral("no_duplicates")) return QStringLiteral("没有重复的行，没有改动。");
    if (code == "word_chart_added") return QString("已插入可编辑图表《%1》，可以撤销。").arg(value["title"].toString());
    if (code == QStringLiteral("chart_added")) {
        static const QHash<QString, QString> kinds{{QStringLiteral("column"), QStringLiteral("柱形图")}, {QStringLiteral("bar"), QStringLiteral("条形图")},
                                                   {QStringLiteral("line"), QStringLiteral("折线图")}, {QStringLiteral("pie"), QStringLiteral("饼图")},
                                                   {QStringLiteral("doughnut"), QStringLiteral("圆环图")}, {QStringLiteral("area"), QStringLiteral("面积图")},
                                                   {QStringLiteral("scatter"), QStringLiteral("散点图")}};
        return QStringLiteral("已在 %1 插入一张%2，可以撤销。").arg(value.value(QStringLiteral("at")).toString(),
                                                              kinds.value(value.value(QStringLiteral("type")).toString(), QStringLiteral("图表")));
    }
    if (code == QStringLiteral("sheet_added"))
        return QStringLiteral("已新建工作表“%1”，可以撤销。").arg(value.value(QStringLiteral("name")).toString());
    if (code == QStringLiteral("sheet_renamed"))
        return QStringLiteral("已把工作表“%1”改名为“%2”，可以撤销。").arg(value.value(QStringLiteral("before")).toString(),
                                                                    value.value(QStringLiteral("name")).toString());
    if (code == QStringLiteral("bad_formula")) {
        static const QHash<QString, QString> reasons{
            {QStringLiteral("reference"), QStringLiteral("引用了不存在的工作表或单元格")},
            {QStringLiteral("parentheses"), QStringLiteral("括号不配对")},
            {QStringLiteral("operator"), QStringLiteral("运算符写错了")},
            {QStringLiteral("operand"), QStringLiteral("运算符后面缺少数或单元格")},
            {QStringLiteral("arguments"), QStringLiteral("函数的参数个数不对")}};
        const QString why = value.value(QStringLiteral("why")).toString();
        const QString reason = why == QStringLiteral("function")
            ? QStringLiteral("没有“%1”这个函数，函数名要用英文，例如 SUM、AVERAGE").arg(value.value(QStringLiteral("function")).toString())
            : reasons.value(why, QStringLiteral("写法不对"));
        return QStringLiteral("公式写得不对，一格也没有写：%1 的 %2（%3）。").arg(value.value(QStringLiteral("cell")).toString(),
                                                                         value.value(QStringLiteral("formula")).toString(), reason);
    }
    if (code == QStringLiteral("no_sheet")) return QStringLiteral("没有这个工作表。");
    if (code == QStringLiteral("bad_sheet_name"))
        return QStringLiteral("工作表名称要有 1 到 31 个字，不能有 [ ] : * ? / \\ 这些符号。");
    if (code == QStringLiteral("sheet_exists")) return QStringLiteral("已经有这个名称的工作表了。");
    if (code == QStringLiteral("unchanged_name")) return QStringLiteral("工作表本来就叫这个名称，没有改动。");
    if (code == QStringLiteral("outside_range")) return QStringLiteral("这一列不在要处理的范围里。");
    if (code == QStringLiteral("no_column")) return QStringLiteral("表头里没有这一列，请写列字母（例如 C）或表头上的名字。");
    if (code == QStringLiteral("too_few_rows")) return QStringLiteral("范围里的行太少，没法这样做。");
    if (code == QStringLiteral("not_sorted")) return QStringLiteral("没能排序（范围里可能有合并的单元格）。");
    if (code == QStringLiteral("not_filtered")) return QStringLiteral("没能筛选。");
    if (code == QStringLiteral("cannot_dedupe")) return QStringLiteral("没能删除重复的行（范围里可能有合并的单元格或表格）。");
    if (code == QStringLiteral("bad_chart_type")) return QStringLiteral("不认识这种图表。");
    if (code == QStringLiteral("too_few_cells")) return QStringLiteral("做图表至少要两格以上的数据。");
    if (code == "chart_space") return "无法确认图表有足够的空白空间，请调整工作表布局。";
    if (code == QStringLiteral("no_chart")) return QStringLiteral("没能插入图表（数据可能不合适）。");
    if (code == QStringLiteral("not_added")) return QStringLiteral("没能新建工作表。");
    if (code == QStringLiteral("not_renamed")) return QStringLiteral("没能给工作表改名。");
    if (code == QStringLiteral("bad_address")) return QStringLiteral("单元格地址写得不对。");
    if (code == QStringLiteral("no_slide")) return QStringLiteral("没有这一页幻灯片。");
    if (code == QStringLiteral("no_placeholder")) return QStringLiteral("这一页没有这个位置（标题、副标题或正文）。");
    if (code == QStringLiteral("no_table")) return QStringLiteral("文档里没有这张表格。");
    if (code == QStringLiteral("no_cell")) return QStringLiteral("表格里没有这一格。");
    if (code == QStringLiteral("no_paragraph")) return QStringLiteral("文档里没有这一段。");
    if (code == QStringLiteral("bad_range")) return QStringLiteral("行、列或段落的范围写得不对。");
    if (code == QStringLiteral("no_style")) return QStringLiteral("文档里没有这个样式。");
    if (code == QStringLiteral("editor_locked")) return QStringLiteral("文档现在不能修改（可能正被锁定），请稍后再试。");
    if (code == QStringLiteral("edit_failed")) return QStringLiteral("编辑器修改时出错：") + (value.contains("error") ? value["error"].toString() : detail).left(2000);
    if (code == QStringLiteral("editor_not_ready")) return QStringLiteral("编辑器尚未就绪。");
    return QStringLiteral("编辑器执行命令时出错：") + detail.left(300);
}

// QCefView does not clear its protected native pointer in _closedSlot().
// Detach on the Qt thread; OnRelease/_closed happens before browser destruction.
class EditorHost final : public QCefView {
public:
    explicit EditorHost(QWidget* parent) : QCefView(parent)
    {
        ribbonTimer.setSingleShot(true);
        ribbonTimer.setInterval(80);
        QObject::connect(&ribbonTimer, &QTimer::timeout, this, [this] {
            if (!ribbonReady || !m_pCefView || !isVisible() || docked == assistantDocked()) return;
            docked = !docked;
            static_cast<CCefViewEditor*>(GetCefView())->ExecuteEditorScript(dockScript() +
                "window.dispatchEvent(new Event('resize'));");
        });
        QObject::connect(this, &QCefView::_closed, this,
                         [this] { detachNativePointer(); }, Qt::QueuedConnection);
        QObject::connect(this, &QCefView::_loaded, this,
                         [this] { UpdateSize(); }, Qt::QueuedConnection);
    }
    std::string installRibbonState()
    {
        ribbonReady = true;
        docked = assistantDocked();
        return dockScript();
    }
    void detachNativePointer()
    {
        m_pCefView = nullptr;
        setAcceptDrops(false);
        setEnabled(false);
    }
    void hideNativeBrowser()
    {
#ifdef Q_OS_WIN
        // Upstream DoClose() reparents the browser window to the desktop before
        // closing it. Hide it first so a retired document cannot flash on top.
        if (!cef_handle) return;
        if (const HWND child = ::GetWindow(reinterpret_cast<HWND>(cef_handle), GW_CHILD))
            ::ShowWindow(child, SW_HIDE);
#endif
    }
    void UpdateSize() override
    {
#ifdef Q_OS_WIN
        if (!m_pCefView || !cef_handle) return;
        const HWND parent = reinterpret_cast<HWND>(cef_handle);
        RECT client = {};
        if (!::GetClientRect(parent, &client)) return;
        // Qt6 widget sizes are logical pixels. The upstream Windows wrapper
        // passes them straight to SetWindowPos, making the CEF child 2/3 size
        // at 150% scaling. Use the native parent's client pixels directly;
        // do not multiply an already scaled native size by Qt's DPR again.
        cef_width = static_cast<unsigned int>(client.right - client.left);
        cef_height = static_cast<unsigned int>(client.bottom - client.top);
        if (const HWND child = ::GetWindow(parent, GW_CHILD))
            ::SetWindowPos(child, nullptr, 0, 0, static_cast<int>(cef_width),
                           static_cast<int>(cef_height), SWP_NOZORDER | SWP_NOACTIVATE);
#else
        QCefView::UpdateSize();
#endif
    }
protected:
    bool event(QEvent* event) override
    {
        const bool handled = QCefView::event(event);
        if (ribbonReady && (event->type() == QEvent::Resize || event->type() == QEvent::Show))
            ribbonTimer.start();
#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        if (event->type() == QEvent::DevicePixelRatioChange) UpdateSize();
#endif
        return handled;
    }
    void dragEnterEvent(QDragEnterEvent* event) override
    {
        if (!m_pCefView) { event->ignore(); return; }
        QCefView::dragEnterEvent(event);
    }
    void dropEvent(QDropEvent* event) override
    {
        if (!m_pCefView) { event->ignore(); return; }
        QCefView::dropEvent(event);
    }
private:
    bool assistantDocked() const
    {
        const auto* dock = window()->findChild<QWidget*>(QStringLiteral("assistantDockSpace"));
        return dock && dock->isVisible() && dock->width() > 0;
    }
    std::string dockScript() const
    {
        return docked ? "window.__openOfficeDocked=true;" : "window.__openOfficeDocked=false;";
    }
    QTimer ribbonTimer;
    bool ribbonReady = false;
    bool docked = false;
};

// OnDestroyWindow calls ExitMessageLoop when the last browser goes away.
// Qt owns the outer loop. Keep the queued pump and timer alive for reopening.
class EditorPump final : public QExternalMessageLoop {
public:
    using QExternalMessageLoop::QExternalMessageLoop;
    void Exit() override {}
};

class ApplicationManager final : public QAscApplicationManager {
public:
    IExternalMessageLoop* GetExternalMessageLoop() override { return new EditorPump(this); }
    bool externalLoopInitialized = false;
    bool IsExternalEventLoop() override
    {
        // Upstream's method creates/binds the pump; it is NOT a read-only
        // getter. Record the one call made by Init_CEF instead of calling it
        // again after initialization and accidentally replacing the pump.
        externalLoopInitialized = QAscApplicationManager::IsExternalEventLoop();
        return externalLoopInitialized;
    }
};

struct EventSnapshot {
    int type = -1;
    int viewId = -1;
    bool flag = false;
    QString command;
    QString detail;
    QString path;
    int messageType = 0;
    std::vector<std::wstring> arguments;
    std::vector<int> formats;
    int pageCount = 0;    // ONBEFORE_PRINT_END
    int currentPage = -1; // ONBEFORE_PRINT_END, 0-based
};

// Used only if teardown is requested while a browser is still alive. It has
// process lifetime and cannot call back into a destroyed adapter.
CAscCefMenuEventListener& droppedEventSink()
{
    static CAscCefMenuEventListener sink;
    return sink;
}
} // namespace

class NativeAdapter final : public NativeBackend {
public:
    explicit NativeAdapter(QObject* parent = nullptr);
    ~NativeAdapter() override;

    EngineResult initializeNative(const QString& runtimeRoot, const QString& profileRoot,
                                  int argc, char** argv) override;
    int subprocessResult(bool& used) const override;
    void shutdownNative() override;

    EngineCapabilities capabilities() const noexcept override;
    bool documentModified() const noexcept override;
    bool needsCloseHandshake() const noexcept override;
    bool canCreate(DocumentKind kind) const noexcept override;
    EngineResult requestOpen(quint64 requestId, const QString& path, bool discardCurrentChanges) override;
    EngineResult requestSave(quint64 requestId, const QString& path) override;
    EngineResult requestCreate(quint64 requestId, DocumentKind kind, const QString& title,
                               bool discardCurrentChanges) override;
    EngineResult requestClose(quint64 requestId, bool discardChanges) override;
    void flushRecovery() override;
    EngineResult requestRecovery(quint64 id,const QString& path) override;
    void cancelSaveDestination() override;
    void setEditorAppearance(bool dark) override;
    void setWritingFeel(const WritingFeel& feel) override;
    bool supportsEditorCommand(const QString& name) const noexcept override;
    EngineResult requestEditorCommand(quint64 requestId, const QString& name,
                                      const QJsonObject& arguments) override;
    bool supportsEditorAction(EditorAction action) const noexcept override;
    bool triggerEditorAction(EditorAction action) override;
    void answerOpenFiles(const QStringList& paths) override;
    void answerExportDestination(const QString& path) override;
    void answerPrint(bool accepted) override;
    void stopSlideshow() override;
    QWidget* createEditorWidget(QWidget* parent) override;

private:
    struct Native;
    std::unique_ptr<Native> native_;
};

extern "C" Q_DECL_EXPORT NativeBackend* openOfficeCreateEngineV1()
{
    return new NativeAdapter;
}

struct NativeAdapter::Native final : CAscCefMenuEventListener {
    explicit Native(NativeAdapter* adapter) : owner(adapter)
    {
        commandTimer = new QTimer(owner);
        commandTimer->setSingleShot(true);
        QObject::connect(commandTimer, &QTimer::timeout, owner, [this] {
            // Not a session fault: commands are tagged, a late reply is ignored.
            finishCommand(refused("editor_command_timeout",
                QStringLiteral("编辑器没有在 15 秒内回报结果，无法确认命令是否已执行。")));
        });
        exportTimer = new QTimer(owner);
        exportTimer->setSingleShot(true);
        QObject::connect(exportTimer, &QTimer::timeout, owner, [this] {
            finishExport("export_timeout", QStringLiteral("导出超过 3 分钟没有完成，未确认导出的文件。"));
        });
        timer = new QTimer(owner);
        timer->setSingleShot(true);
        QObject::connect(timer, &QTimer::timeout, owner, [this] {
            log("operation_timeout");
            if (pending.active && incomingViewId >= 0) {
                // The replacement view is closed by its own ID; late events
                // from it are ignored and the current document stays usable.
                abandonIncoming(refused("native_timeout", QStringLiteral("文档加载超时；已保留当前文档。")));
                return;
            }
            faulted = true; // Late untagged native callbacks cannot service a new request.
            finish(refused("native_timeout", QStringLiteral("引擎操作超时；会话已停止接受新的打开和保存请求。")));
            emit owner->capabilitiesChanged();
        });
    }

    NativeAdapter* owner;
    std::mutex callbackMutex;
    bool acceptsCallbacks = true;
    std::unique_ptr<ApplicationManager> manager;
    std::unique_ptr<CApplicationCEF> application;
    // The UI receives one container. Each document has its own CEF view: a
    // replacement loads beside the current view, and the old view is destroyed
    // only after the new document is confirmed. Returning home destroys both
    // the current browser and its widget, keeping just the shared context.
    QPointer<QWidget> container;
    QStackedLayout* stack = nullptr; // Owned by container.
    QPointer<EditorHost> host;       // Current document view.
    int viewId = -1;
    QPointer<EditorHost> incomingHost; // Replacement view while Open/Create loads.
    int incomingViewId = -1;
    bool incomingModified = false;
    QHash<int, QPointer<EditorHost>> retiring; // Destroyed views awaiting DESTROYWINDOW.
    QTimer* timer = nullptr;
    QFile eventLog;
    std::vector<QByteArray> argumentStorage;
    std::vector<char*> arguments;
    QSet<quint64> acceptedIds;
    bool initialized = false;
    bool subprocess = false;
    int subprocessExitCode = 0;
    bool faulted = false;
    bool ready = false;
    bool modified = false;
    bool loadRequested = false; // The current view was asked to load a document.
    bool destroyRequested = false;
    QString currentPath; // Empty for a new document that was never saved.
    DocumentKind currentKind = DocumentKind::Unknown;
    QString lastNativeError;
    int dialogViewId = -1; // Editor-initiated save dialog waiting for the UI.
    // Other editor requests the UI answers: files to insert, an export destination,
    // the printer. One of each at a time; never left unanswered while the view lives.
    struct OpenFilesDialog {
        int viewId = -1;
        int type = 0; // the request's event type: the answer goes back as the same type
    } openDialog;
    struct ExportJob {
        int viewId = -1;   // set from the request until the export is confirmed or fails
        int format = 0;
        QString path;      // empty while the UI chooses the destination
        bool existed = false;
        QDateTime previousModified;
    } exportJob;
    QTimer* exportTimer = nullptr;
    struct PrintJob {
        int viewId = -1;
        int pageCount = 0;
        int currentPage = 0; // 1-based, 0 when unknown
        QAscPrinterContext* context = nullptr; // one reference, released once answered
    } printJob;
    QString printerConfig; // printer:config for the print panel, empty until listed
    bool printersQueried = false;
    bool slideshow = false; // the editor's slideshow is running in the current view
    bool darkAppearance = false;  // the window's appearance, applied to each loaded view
    bool appearanceChanged = false; // light views need a script only after a dark phase
    WritingFeel writingFeel; // 创作手感 switches, applied to each loaded document view
    struct CommandPending {
        bool active = false;
        quint64 id = 0;
        QString name;
    } command; // One editor command at a time, separate from document operations.
    QTimer* commandTimer = nullptr;
    struct Pending {
        bool active = false;
        quint64 id = 0;
        EngineOperation operation = EngineOperation::Open;
        QString path;
        QString confirmedSavePath;
        bool discard = false;
        DocumentKind kind = DocumentKind::Unknown;
    } pending;

    bool onOwnerThread() const { return QThread::currentThread() == owner->thread(); }
    void stopCallbacks()
    {
        // Synchronize with an already-entered callback before QObject teardown.
        std::lock_guard<std::mutex> lock(callbackMutex);
        acceptsCallbacks = false;
    }
    static CCefViewEditor* editorOf(EditorHost* view)
    {
        return view && view->GetCefView()
            ? static_cast<CCefViewEditor*>(view->GetCefView()) : nullptr;
    }
    CCefViewEditor* editor() const { return editorOf(host); }
    bool currentModified() const { return modified || (editor() && editor()->GetModified()); }

    void log(const char* action, int eventType = -1, int eventView = -1)
    {
        if (!eventLog.isOpen()) return;
        // Event metadata only: no document text, renderer parameters or file paths.
        const QByteArray line = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toUtf8()
            + " action=" + action + " event=" + QByteArray::number(eventType)
            + " view=" + QByteArray::number(eventView)
            + " request=" + QByteArray::number(pending.active ? pending.id : 0) + '\n';
        eventLog.write(line);
        eventLog.flush();
    }

    void logCommand(const char* action, quint64 id)
    {
        if (!eventLog.isOpen()) return;
        // Command name and id only: never the inserted or selected text.
        eventLog.write(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toUtf8()
            + " action=" + action + " command=" + command.name.toLatin1()
            + " command_request=" + QByteArray::number(id) + '\n');
        eventLog.flush();
    }

    void finishCommand(EngineResult result, QJsonObject value = {})
    {
        if (!command.active) return;
        commandTimer->stop();
        const CommandPending completed = command;
        logCommand(result.ok ? "editor_command_completed" : "editor_command_failed", completed.id);
        command = {};
        emit owner->editorCommandFinished(completed.id, std::move(result), std::move(value));
    }

    void handleCommandReply(const QString& detail)
    {
        const QJsonObject reply = QJsonDocument::fromJson(detail.toUtf8()).object();
        if (!command.active || reply.value(QStringLiteral("id")).toString() != QString::number(command.id)) {
            log("stale_editor_command_reply");
            return;
        }
        const QString code = reply.value(QStringLiteral("code")).toString();
        const QJsonObject value = reply.value(QStringLiteral("value")).toObject();
        const QString message = commandMessage(code, value, reply.value(QStringLiteral("value")).toString());
        if (reply.value(QStringLiteral("ok")).toBool()) finishCommand({true, code, message}, value);
        else finishCommand({false, code.isEmpty() ? QStringLiteral("editor_command_failed") : code, message},
                           command.name == "editor.runApi" && code == "edit_failed" ? value : QJsonObject{});
    }

    EngineResult admissible(quint64 id) const
    {
        if (!onOwnerThread()) return refused("wrong_thread", QStringLiteral("必须在界面线程请求引擎操作。"));
        if (!id || acceptedIds.contains(id)) return refused("invalid_request_id", QStringLiteral("请求编号无效或已使用。"));
        if (pending.active) return refused("engine_busy", QStringLiteral("上一个引擎操作尚未结束。"));
        if (uiBusy()) return refused("engine_busy", QStringLiteral("编辑器正在等待插入文件、导出或打印完成。"));
        return {true, {}, {}};
    }
    bool uiBusy() const { return openDialog.viewId >= 0 || exportJob.viewId >= 0 || printJob.viewId >= 0; }

    EngineResult begin(quint64 id, EngineOperation operation, const QString& path = {}, bool discard = false,
                       DocumentKind kind = DocumentKind::Unknown)
    {
        const EngineResult allowed = admissible(id);
        if (!allowed.ok) return allowed;
        acceptedIds.insert(id);
        pending = {true, id, operation, path, {}, discard, kind};
        timer->start(operation == EngineOperation::Close ? 30000 : 180000);
        log("request_accepted");
        return {true, QStringLiteral("accepted"), QStringLiteral("请求已交给原生引擎，等待完成事件。")};
    }

    void finish(EngineResult result, const QString& actualPath = {})
    {
        if (!pending.active) return;
        timer->stop();
        const Pending completed = pending;
        log(result.ok ? "operation_completed" : "operation_failed");
        pending = {};
        emit owner->operationFinished(completed.id, completed.operation, std::move(result), actualPath,
            completed.operation == EngineOperation::Close ? DocumentKind::Unknown : completed.kind);
    }

    void replySavePath(int id, const QString& path, int fileType)
    {
        auto* response = new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_SAVE_PATH);
        auto* data = new CAscLocalSaveFileDialog;
        data->put_Id(id);
        data->put_Path(path.toStdWString());
        data->put_FileType(fileType ? fileType : AVS_OFFICESTUDIO_FILE_DOCUMENT_DOCX);
        response->m_pData = data;
        manager->Apply(response); // Ownership is transferred; manager/view release it.
    }

    void cancelDialog()
    {
        if (dialogViewId < 0) return;
        const int view = dialogViewId;
        dialogViewId = -1;
        replySavePath(view, QString(), editableFormat(currentKind)); // Empty path = cancelled.
        log("save_destination_cancelled", -1, view);
    }

    // Files to insert (pictures and other files the editor asks for): the same event
    // type comes back with the chosen files; none means cancelled.
    void replyOpenFiles(int id, int type, const QStringList& paths)
    {
        auto* response = new CAscMenuEvent(type);
        auto* data = new CAscLocalOpenFileDialog;
        data->put_Id(id);
        data->put_IsMultiselect(true); // the answer is the file list, as upstream sends it
        for (const QString& path : paths) data->get_Files().push_back(path.toStdWString());
        response->m_pData = data;
        manager->Apply(response); // Routed by the data's view id; the manager releases it.
    }

    void handleOpenFiles(const EventSnapshot& event)
    {
        const bool current = event.viewId == viewId && viewId >= 0 && ready && !faulted;
        if (!current || pending.active || dialogViewId >= 0 || uiBusy()) {
            replyOpenFiles(event.viewId, event.type, {}); // Never leave the editor waiting.
            return;
        }
        openDialog = {event.viewId, event.type};
        log("open_files_requested", event.type, event.viewId);
        emit owner->openFilesRequested(event.type == ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_ADDIMAGE
                                           ? QStringLiteral("image") : event.detail, event.flag);
    }

    void answerOpenFiles(const QStringList& paths)
    {
        if (openDialog.viewId < 0) return;
        const OpenFilesDialog dialog = std::exchange(openDialog, {});
        QStringList files;
        for (const QString& path : paths) {
            const QString file = canonicalFile(path);
            if (!file.isEmpty() && QFileInfo(file).isFile()) files << file;
        }
        log(files.isEmpty() ? "open_files_cancelled" : "open_files_answered", dialog.type, dialog.viewId);
        replyOpenFiles(dialog.viewId, dialog.type, files);
    }

    // An export to another format (导出为 PDF): the UI picks the destination.
    bool beginExport(const EventSnapshot& event)
    {
        int format = 0;
        for (const int offered : event.formats)
            if (!exportExtension(offered).isEmpty()) { format = offered; break; }
        if (!format) return false;
        exportJob = {event.viewId, format, {}, false, {}};
        QString base = QFileInfo(currentPath.isEmpty() ? event.path : currentPath).completeBaseName();
        if (base.isEmpty()) base = QStringLiteral("导出");
        const QString folder = currentPath.isEmpty() ? QString() : QFileInfo(currentPath).absolutePath();
        const QString suggested = (folder.isEmpty() ? base : QDir(folder).filePath(base))
            + QLatin1Char('.') + exportExtension(format);
        log("export_destination_requested", event.type, event.viewId);
        emit owner->exportDestinationRequested(suggested, exportExtension(format));
        return true;
    }

    void answerExportDestination(const QString& path)
    {
        if (exportJob.viewId < 0 || !exportJob.path.isEmpty()) return;
        const auto stop = [this](const char* code, const QString& message) {
            const ExportJob job = std::exchange(exportJob, {});
            replySavePath(job.viewId, QString(), job.format); // the editor stops waiting
            if (code) emit owner->exportFinished(refused(code, message), QString());
        };
        if (path.isEmpty()) { stop(nullptr, {}); log("export_cancelled"); return; }
        if (exportJob.viewId != viewId || !manager->GetViewById(exportJob.viewId)) {
            stop("native_view_closed", QStringLiteral("文档已关闭，没有导出。"));
            return;
        }
        const QString target = saveTarget(path);
        const QString extension = exportExtension(exportJob.format);
        if (target.isEmpty() || QFileInfo(target).suffix().compare(extension, Qt::CaseInsensitive) != 0) {
            stop("invalid_export_path", QStringLiteral("请选择已有文件夹中的 .%1 文件。").arg(extension));
            return;
        }
        if (samePath(target, currentPath)) {
            stop("invalid_export_path", QStringLiteral("导出的文件不能覆盖正在编辑的文档。"));
            return;
        }
        const QFileInfo existing(target);
        if (existing.exists() && !existing.isWritable()) {
            stop("document_read_only", QStringLiteral("所选文件不可写。"));
            return;
        }
        exportJob.path = target;
        exportJob.existed = existing.exists();
        exportJob.previousModified = existing.exists() ? existing.lastModified() : QDateTime();
        exportTimer->start(180000);
        log("export_accepted", -1, exportJob.viewId);
        replySavePath(exportJob.viewId, target, exportJob.format);
    }

    void finishExport(const char* failure = nullptr, const QString& message = {})
    {
        if (exportJob.viewId < 0 || exportJob.path.isEmpty()) return;
        exportTimer->stop();
        const ExportJob job = std::exchange(exportJob, {});
        // The editor reports an export as a cancelled save (the document itself stays
        // as it is), so the written file is the only proof the export happened.
        const QFileInfo file(job.path);
        const bool written = !failure && file.isFile() && file.size() > 0
            && (!job.existed || file.lastModified() != job.previousModified);
        log(written ? "export_finished" : "export_failed", -1, job.viewId);
        emit owner->exportFinished(written
            ? EngineResult{true, QStringLiteral("exported"), QStringLiteral("已导出。")}
            : refused(failure ? failure : "export_unconfirmed",
                      failure ? message : QStringLiteral("编辑器没有写出导出的文件（可能转换失败）。")), job.path);
    }

    // The printers for the print panel: read once a session, off the UI thread, then
    // sent to every editor that becomes ready (upstream sends printer:config the same way).
    void queryPrinters()
    {
        if (printersQueried) return;
        printersQueried = true;
        auto result = std::make_shared<QByteArray>();
        QThread* thread = QThread::create([result] { *result = printersJson(); });
        // owner is the receiver: if the engine is gone first, the answer is dropped.
        QObject::connect(thread, &QThread::finished, owner, [this, result] {
            printerConfig = QString::fromUtf8(*result);
            log("printers_listed", -1, viewId);
            sendPrinterConfig();
        });
        QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start(QThread::LowPriority);
    }

    void sendPrinterConfig()
    {
        if (printerConfig.isEmpty() || !ready || faulted) return;
        if (CCefViewEditor* view = editor()) sendEditorCommand(view, L"printer:config", printerConfig.toStdWString());
    }

    // Printing (upstream desktop-apps ceditortools.cpp): the editor has laid out the
    // pages; the UI sets up the printer, then each page is drawn into it here.
    void endPrint(int id)
    {
        if (CCefView* view = manager->GetViewById(id))
            view->Apply(new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_PRINT_END)); // The view releases it.
    }

    void handlePrint(const EventSnapshot& event)
    {
        const bool current = event.viewId == viewId && viewId >= 0 && ready && !faulted;
        if (!current || pending.active || dialogViewId >= 0 || uiBusy() || event.pageCount < 1) {
            endPrint(event.viewId);
            if (current)
                emit owner->printFinished(event.pageCount < 1
                    ? refused("print_no_pages", QStringLiteral("文档里没有可打印的页。"))
                    : refused("engine_busy", QStringLiteral("编辑器正忙，没有打印。")));
            return;
        }
        auto* context = new QAscPrinterContext(QPrinterInfo::defaultPrinter());
        const int page = event.currentPage < 0 ? 0 : event.currentPage + 1;
        QString name = QFileInfo(currentPath).completeBaseName();
        if (name.isEmpty()) name = QStringLiteral("Open Office");
        setUpPrinter(*context->getPrinter(), event.detail, event.pageCount, page, name);
        printJob = {event.viewId, event.pageCount, page, context};
        // As upstream: the panel's choice is final unless the person asked for the system
        // dialog; without a usable printer (none installed) the dialog is the only way.
        const bool systemDialog = wantsSystemDialog(event.detail) || !context->getPrinter()->isValid();
        log(systemDialog ? "print_requested_dialog" : "print_requested", event.type, event.viewId);
        emit owner->printRequested(context->getPrinter(), event.pageCount, page, systemDialog);
    }

    EngineResult drawPages(const PrintJob& job)
    {
        CCefView* view = manager->GetViewById(job.viewId);
        if (!view || job.viewId != viewId) return refused("native_view_closed", QStringLiteral("文档已关闭，没有打印。"));
        const QList<QPair<int, int>> ranges = pagesToPrint(*job.context->getPrinter(), job.pageCount, job.currentPage);
        int total = 0;
        for (const auto& range : ranges) total += range.second - range.first + 1;
        if (!total) return refused("print_no_pages", QStringLiteral("所选范围里没有可打印的页。"));
        if (!job.context->BeginPaint())
            return refused("print_failed", QStringLiteral("打印机没有开始打印（可能离线，或输出文件不可写）。"));
        QGuiApplication::setOverrideCursor(Qt::WaitCursor);
        int printed = 0;
        for (const auto& range : ranges) {
            job.context->SetPageOrientation(view->GetPrintPageOrientation(range.first - 1));
            for (int page = range.first; page <= range.second; ++page) {
                job.context->AddRef(); // The page event releases one reference.
                auto* data = new CAscPrintPage;
                data->put_Context(job.context);
                data->put_Page(page - 1);
                auto* event = new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_PRINT_PAGE);
                event->m_pData = data;
                view->Apply(event); // Draws the page now; the view releases the event.
                if (++printed < total) {
                    job.context->SetPageOrientation(view->GetPrintPageOrientation(page));
                    job.context->getPrinter()->newPage();
                }
            }
        }
        job.context->EndPaint();
        QGuiApplication::restoreOverrideCursor();
        return {true, QStringLiteral("printed"), QStringLiteral("已打印 %1 页。").arg(total)};
    }

    void answerPrint(bool accepted)
    {
        if (printJob.viewId < 0) return;
        const PrintJob job = std::exchange(printJob, {});
        const EngineResult result = accepted ? drawPages(job)
                                             : refused("print_cancelled", QStringLiteral("已取消打印。"));
        job.context->Release();
        endPrint(job.viewId);
        log(result.ok ? "print_finished" : "print_not_done", -1, job.viewId);
        emit owner->printFinished(result);
    }

    void setSlideshow(bool active)
    {
        if (slideshow == active) return; // the editor reports the start twice
        slideshow = active;
        log(active ? "slideshow_started" : "slideshow_ended", -1, viewId);
        emit owner->slideshowChanged(active);
    }

    void answerSaveQuestion(int id)
    {
        // Renderer actions such as some encryption operations ask the host for
        // permission to save. This host does not support those actions:
        // return an explicit negative response.
        if (CCefView* view = manager->GetViewById(id)) {
            auto* response = new CAscMenuEvent(ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_SAVE_YES_NO);
            auto* data = new CAscEditorSaveQuestion;
            data->put_Id(id);
            data->put_Value(false);
            response->m_pData = data;
            view->Apply(response);
        }
    }

    // The same route the upstream desktop app uses for its menu commands:
    // web-apps' Desktop controller maps file:saveas to the editor's Save As.
    static void sendEditorCommand(CCefViewEditor* view, const std::wstring& command, const std::wstring& param = {})
    {
        auto* data = new CAscExecCommandJS;
        data->put_Command(command);
        if (!param.empty()) data->put_Param(param);
        data->put_FrameName(L"frameEditor");
        auto* event = new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_EXECUTE_COMMAND_JS);
        event->m_pData = data;
        view->Apply(event);
    }

    // The upstream AllFonts.js wait is conditional on NO_CACHE_WEB_CLOUD_SCRIPTS.
    // Gate the converter too, without sleeping or spinning a nested UI loop.
    void whenFontsReady(quint64 id, std::function<void()> load)
    {
        if (!pending.active || pending.id != id || !manager) return;
        if (manager->IsInitFonts()) {
            log("fonts_ready");
            load();
            return;
        }
        QTimer::singleShot(10, owner, [this, id, load = std::move(load)]() mutable {
            whenFontsReady(id, std::move(load));
        });
    }

    EditorHost* createHost()
    {
        auto* view = new EditorHost(container);
        stack->addWidget(view);
        view->Create(manager.get(), cvwtEditor);
        if (!view->GetCefView()) {
            delete view;
            return nullptr;
        }
        log("host_created", -1, view->GetCefView()->GetId());
        return view;
    }

    void show(EditorHost* view)
    {
        if (!view || !stack || !container) return;
        stack->setCurrentWidget(view);
        view->setGeometry(container->contentsRect());
        view->UpdateSize(); // Supply native client pixels before browser creation.
    }

    void retire(EditorHost* view, int id)
    {
        if (id < 0) return;
        retiring.insert(id, view);
        if (view) view->hideNativeBrowser();
        log("view_retired", -1, id);
        manager->DestroyCefView(id, true);
        // DESTROY_SAFE has released the widget link; never touch the view again.
        if (view) view->detachNativePointer();
    }

    void abandonIncoming(EngineResult result)
    {
        EditorHost* view = incomingHost;
        const int id = incomingViewId;
        incomingHost = nullptr;
        incomingViewId = -1;
        incomingModified = false;
        retire(view, id);
        show(host);
        finish(std::move(result));
        emit owner->capabilitiesChanged();
    }

    void fault(EngineResult result)
    {
        faulted = true;
        ready = false;
        if (incomingViewId >= 0) {
            EditorHost* view = incomingHost;
            const int id = incomingViewId;
            incomingHost = nullptr;
            incomingViewId = -1;
            retire(view, id);
            show(host);
        }
        if (pending.active) finish(std::move(result));
        finishCommand(refused("native_session_faulted", QStringLiteral("编辑器会话已停止，无法确认命令是否已执行。")));
        emit owner->capabilitiesChanged();
    }

    void applyAppearance()
    {
        if (!ready || !editor() || (!darkAppearance && !appearanceChanged)) return;
        editor()->ExecuteEditorScript(appearanceScript(darkAppearance).toStdString());
        log(darkAppearance ? "editor_appearance_dark" : "editor_appearance_light", -1, viewId);
    }

    // install: a freshly loaded view; otherwise new switches or appearance for the
    // current one. Text documents, spreadsheets and presentations each have their part.
    void applyWritingFeel(bool install)
    {
        if (!ready || !editor()) return;
        if (currentKind != DocumentKind::Text && currentKind != DocumentKind::Spreadsheet
            && currentKind != DocumentKind::Presentation)
            return;
        const QString script = writingFeelScript(writingFeel, darkAppearance, install);
        if (script.isEmpty()) {
            log("writing_feel_missing", -1, viewId);
            return;
        }
        const auto prefix = install ? host->installRibbonState() : std::string();
        editor()->ExecuteEditorScript(prefix + script.toStdString());
        if (install) log("writing_feel_installed", -1, viewId);
    }

    void completeLoad(bool replacing)
    {
        CCefViewEditor* loaded = editorOf(replacing ? incomingHost : host);
        QString actual;
        if (pending.operation == EngineOperation::Open) {
            actual = loaded ? canonicalFile(QString::fromStdWString(loaded->GetLocalFilePath())) : QString();
            if (!samePath(actual, pending.path)) {
                const EngineResult failed = refused("open_path_unconfirmed", QStringLiteral("引擎就绪事件未确认请求的文档路径。"));
                if (replacing) abandonIncoming(failed);
                else fault(failed);
                return;
            }
        }
        const bool wasModified = modified;
        if (replacing) {
            EditorHost* previous = host;
            const int previousId = viewId;
            host = incomingHost;
            viewId = incomingViewId;
            incomingHost = nullptr;
            incomingViewId = -1;
            modified = incomingModified;
            incomingModified = false;
            show(host);
            setSlideshow(false); // the slideshow belonged to the retired view
            retire(previous, previousId); // Only now: the new document is confirmed.
            loadRequested = true;
        }
        currentPath = actual;
        currentKind = pending.kind;
        ready = true;
        applyAppearance(); // a fresh view starts in the editor's default theme
        applyWritingFeel(true);
        queryPrinters();
        sendPrinterConfig(); // a fresh view needs the printers too
        if (wasModified != modified) emit owner->modifiedChanged(modified);
        if (pending.operation == EngineOperation::Open)
            finish({true, QStringLiteral("opened"), QStringLiteral("文档已由 ONLYOFFICE 打开。")}, currentPath);
        else
            finish({true, QStringLiteral("created"), QStringLiteral("新文档已由 ONLYOFFICE 创建。")});
        emit owner->capabilitiesChanged();
    }

    void OnEvent(CAscCefMenuEvent* event) override
    {
        if (!event) return;
        std::lock_guard<std::mutex> lock(callbackMutex);
        if (!acceptsCallbacks) { event->Release(); return; }
        EventSnapshot snapshot;
        snapshot.type = event->m_nType;
        snapshot.viewId = event->get_SenderId();
        if (event->m_pData) {
            switch (snapshot.type) {
            case ASC_MENU_EVENT_TYPE_CEF_EXECUTE_COMMAND: {
                auto* data = static_cast<CAscExecCommand*>(event->m_pData);
                snapshot.command = QString::fromStdWString(data->get_Command());
                if (snapshot.command == QStringLiteral("error:page")
                    || snapshot.command == QStringLiteral("openoffice:command")
                    || snapshot.command == QStringLiteral("openoffice:toolbox")
                    || snapshot.command == QStringLiteral("openoffice:feel"))
                    snapshot.detail = QString::fromStdWString(data->get_Param());
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_DOCUMENT_NAME: {
                auto* data = static_cast<CAscDocumentName*>(event->m_pData);
                snapshot.viewId = data->get_Id();
                snapshot.path = QString::fromStdWString(data->get_Path());
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_MODIFY_CHANGED: {
                auto* data = static_cast<CAscDocumentModifyChanged*>(event->m_pData);
                snapshot.viewId = data->get_Id(); snapshot.flag = data->get_Changed();
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_ONSAVE: {
                auto* data = static_cast<CAscDocumentOnSaveData*>(event->m_pData);
                snapshot.viewId = data->get_Id(); snapshot.flag = data->get_IsCancel();
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_SAVE: {
                auto* data = static_cast<CAscLocalSaveFileDialog*>(event->m_pData);
                snapshot.viewId = data->get_Id();
                snapshot.path = QString::fromStdWString(data->get_Path());
                snapshot.formats = data->get_SupportFormats();
                break;
            }
            case ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_SAVE_YES_NO:
                snapshot.viewId = static_cast<CAscEditorSaveQuestion*>(event->m_pData)->get_Id();
                break;
            case ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_OPENFILENAME_DIALOG:
            case ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_ADDIMAGE: {
                auto* data = static_cast<CAscLocalOpenFileDialog*>(event->m_pData);
                snapshot.viewId = data->get_Id();
                snapshot.detail = QString::fromStdWString(data->get_Filter());
                snapshot.flag = data->get_IsMultiselect();
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_ONBEFORE_PRINT_END: {
                auto* data = static_cast<CAscPrintEnd*>(event->m_pData);
                snapshot.viewId = data->get_Id();
                snapshot.pageCount = data->get_PagesCount();
                snapshot.currentPage = data->get_CurrentPage();
                snapshot.detail = QString::fromStdWString(data->get_Options());
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_ONOPENLINK:
                snapshot.detail = QString::fromStdWString(static_cast<CAscOnOpenExternalLink*>(event->m_pData)->get_Url());
                break;
            case ASC_MENU_EVENT_TYPE_UI_THREAD_MESSAGE: {
                auto* data = static_cast<CAscUIThreadMessage*>(event->m_pData);
                snapshot.messageType = data->get_Type();
                snapshot.arguments = data->GetArgs();
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_ONCLOSE:
            case ASC_MENU_EVENT_TYPE_CEF_ONBEFORECLOSE:
                snapshot.viewId = static_cast<CAscTypeId*>(event->m_pData)->get_Id();
                break;
            default: break;
            }
        }
        event->Release(); // Exactly one release; queued work owns only value copies.
        QMetaObject::invokeMethod(owner, [this, snapshot] { handle(snapshot); }, Qt::QueuedConnection);
    }

    void handleRetiring(const EventSnapshot& event)
    {
        switch (event.type) {
        case ASC_MENU_EVENT_TYPE_CEF_DESTROYWINDOW:
            if (QPointer<EditorHost> view = retiring.take(event.viewId)) view->deleteLater();
            log("retired_view_destroyed", event.type, event.viewId);
            break;
        case ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_SAVE:
            replySavePath(event.viewId, QString(), 0); // Never leave a closing view waiting.
            break;
        case ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_OPENFILENAME_DIALOG:
        case ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_ADDIMAGE:
            replyOpenFiles(event.viewId, event.type, {});
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONBEFORE_PRINT_END:
            endPrint(event.viewId);
            break;
        case ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_SAVE_YES_NO:
            answerSaveQuestion(event.viewId);
            break;
        default: break;
        }
    }

    void handleIncoming(const EventSnapshot& event)
    {
        const bool loading = pending.active
            && (pending.operation == EngineOperation::Open || pending.operation == EngineOperation::Create);
        switch (event.type) {
        case ASC_MENU_EVENT_TYPE_CEF_MODIFY_CHANGED:
            incomingModified = event.flag;
            break;
        case ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_SAVE:
            replySavePath(event.viewId, QString(), 0); // A loading document cannot be saved yet.
            break;
        case ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_OPENFILENAME_DIALOG:
        case ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_ADDIMAGE:
            replyOpenFiles(event.viewId, event.type, {});
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONBEFORE_PRINT_END:
            endPrint(event.viewId);
            break;
        case ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_SAVE_YES_NO:
            answerSaveQuestion(event.viewId);
            break;
        case ASC_MENU_EVENT_TYPE_CEF_EXECUTE_COMMAND:
            if (event.command == QStringLiteral("error:page")) {
                lastNativeError = event.detail;
                abandonIncoming(refused("native_page_error", QStringLiteral("编辑器加载失败：")
                    + event.detail.left(2048) + QStringLiteral("；已保留当前文档。")));
            } else if (event.command.contains(QStringLiteral("doc:onready")) && loading) {
                completeLoad(true);
            }
            break;
        case ASC_MENU_EVENT_TYPE_CEF_DESTROYWINDOW:
            if (incomingHost) {
                incomingHost->detachNativePointer();
                incomingHost->deleteLater();
            }
            incomingHost = nullptr;
            incomingViewId = -1;
            incomingModified = false;
            show(host);
            finish(refused("native_view_closed", QStringLiteral("新文档视图在加载完成前关闭；已保留当前文档。")));
            emit owner->capabilitiesChanged();
            break;
        case ASC_MENU_EVENT_TYPE_PAGE_CRASH:
            abandonIncoming(refused("native_renderer_crashed", QStringLiteral("新文档的编辑器进程已停止；已保留当前文档。")));
            break;
        default: break;
        }
    }

    void handleSaveDialog(const EventSnapshot& event)
    {
        const int format = editableFormat(currentKind);
        const bool editable = format && (event.formats.empty()
            || std::find(event.formats.begin(), event.formats.end(), format) != event.formats.end());
        const bool current = event.viewId == viewId && viewId >= 0 && !faulted;
        if (current && pending.active && pending.operation == EngineOperation::Save) {
            // Host-requested first save or Save As: hand over the destination
            // the user chose; the native side converts and reports back.
            replySavePath(event.viewId, editable ? pending.path : QString(), format);
            if (!editable)
                finish(refused("save_format_unsupported", QStringLiteral("编辑器没有提供与文档相同的保存格式，已取消保存。")));
            return;
        }
        if (current && !pending.active && ready && editable && dialogViewId < 0 && !uiBusy()) {
            // The editor's own Save As command, or saving a new document from
            // inside the editor. The UI answers through requestSave/cancel.
            dialogViewId = event.viewId;
            log("save_destination_requested", event.type, event.viewId);
            emit owner->saveDestinationRequested(event.path, currentKind);
            return;
        }
        // A copy in another format (导出为 PDF and the editor's 下载为).
        if (current && !pending.active && ready && !editable && dialogViewId < 0 && !uiBusy()
            && beginExport(event))
            return;
        // Other formats and requests during other work: never leave the native dialog waiting.
        replySavePath(event.viewId, QString(), format);
    }

    void handle(const EventSnapshot& event)
    {
        if (!manager) return;
        if (event.type == ASC_MENU_EVENT_TYPE_CEF_CHECK_KEYBOARD) {
            // Keep the native polling work, but do not write/flush a log line
            // every 100 ms. Document, error and lifecycle events remain logged.
            manager->CheckKeyboard();
            return;
        }
        log("native_event", event.type, event.viewId);
        if (event.type == ASC_MENU_EVENT_TYPE_UI_THREAD_MESSAGE) {
            // Preserve the upstream host's UI-thread routing without carrying
            // a borrowed event/payload pointer across the thread boundary.
            auto* routed = new CAscCefMenuEvent(ASC_MENU_EVENT_TYPE_UI_THREAD_MESSAGE);
            routed->put_SenderId(event.viewId);
            auto* data = new CAscUIThreadMessage;
            data->put_Type(event.messageType);
            data->GetArgs() = event.arguments;
            routed->m_pData = data;
            manager->Apply(routed);
            return;
        }
        if (retiring.contains(event.viewId)) { handleRetiring(event); return; }
        if (incomingViewId >= 0 && event.viewId == incomingViewId) { handleIncoming(event); return; }
        if (event.type == ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_SAVE) { handleSaveDialog(event); return; }
        if (event.type == ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_OPENFILENAME_DIALOG
            || event.type == ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_ADDIMAGE) { handleOpenFiles(event); return; }
        if (event.type == ASC_MENU_EVENT_TYPE_CEF_ONBEFORE_PRINT_END) { handlePrint(event); return; }
        if (event.type == ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_SAVE_YES_NO) {
            answerSaveQuestion(event.viewId);
            if (event.viewId == viewId && pending.active && pending.operation == EngineOperation::Save)
                finish(refused("save_confirmation_unsupported", QStringLiteral("此操作需要额外的保存确认，当前原生阶段已取消该操作。")));
            return;
        }
        if (event.viewId != viewId || viewId < 0) return;
        switch (event.type) {
        case ASC_MENU_EVENT_TYPE_CEF_MODIFY_CHANGED:
            if (modified != event.flag) {
                modified = event.flag;
                emit owner->modifiedChanged(modified);
            }
            break;
        case ASC_MENU_EVENT_TYPE_CEF_EXECUTE_COMMAND:
            if (event.command == QStringLiteral("openoffice:command")) {
                handleCommandReply(event.detail);
            } else if (event.command == QStringLiteral("openoffice:toolbox")) {
                const auto action = QJsonDocument::fromJson(event.detail.left(256).toUtf8()).object()["action"].toString();
                if (ready && !action.isEmpty()) emit owner->toolboxActionRequested(action);
            } else if (event.command == QStringLiteral("openoffice:feel")) {
                // Only the one known request; anything else from the page is ignored.
                const QJsonObject request = QJsonDocument::fromJson(event.detail.left(256).toUtf8()).object();
                if (ready && request.value(QStringLiteral("action")).toString() == QStringLiteral("askAi")) {
                    log("writing_feel_ask_ai", -1, viewId);
                    emit owner->assistantRequested();
                }
            } else if (event.command == QStringLiteral("error:page")) {
                lastNativeError = event.detail;
                fault(refused("native_page_error", QStringLiteral("编辑器加载失败：") + event.detail.left(2048)));
            } else if (event.command.contains(QStringLiteral("doc:onready")) && pending.active && !faulted
                && (pending.operation == EngineOperation::Open || pending.operation == EngineOperation::Create)) {
                completeLoad(false);
            }
            break;
        case ASC_MENU_EVENT_TYPE_CEF_DOCUMENT_NAME:
            if (pending.active && pending.operation == EngineOperation::Save && !faulted)
                pending.confirmedSavePath = canonicalFile(event.path);
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONSAVE:
            if (!exportJob.path.isEmpty() && exportJob.viewId == event.viewId) {
                finishExport();
                break;
            }
            if (pending.active && pending.operation == EngineOperation::Save && !faulted) {
                const QString actual = pending.confirmedSavePath;
                if (event.flag) {
                    finish(refused("native_save_cancelled_or_failed", QStringLiteral("引擎未确认保存；可能已取消或转换失败。")));
                } else if (!samePath(actual, canonicalFile(pending.path)) || !QFileInfo(actual).isFile()) {
                    fault(refused("save_path_unconfirmed", QStringLiteral("引擎未确认保存到所选路径，会话已停止新的保存请求。")));
                } else {
                    currentPath = actual;
                    finish({true, QStringLiteral("saved"), QStringLiteral("引擎已确认保存。")}, actual);
                    emit owner->capabilitiesChanged();
                }
            }
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONCLOSE:
        case ASC_MENU_EVENT_TYPE_CEF_ONBEFORECLOSE:
            if (pending.active && pending.operation == EngineOperation::Close && !destroyRequested) {
                if (event.type == ASC_MENU_EVENT_TYPE_CEF_ONBEFORECLOSE && !pending.discard) {
                    finish(refused("unsaved_changes", QStringLiteral("引擎仍有未保存修改，已保留当前文档。")));
                } else {
                    destroyRequested = true;
                    manager->DestroyCefView(viewId, true);
                }
            }
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONFULLSCREENENTER:
            setSlideshow(true);
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONFULLSCREENLEAVE:
            setSlideshow(false);
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONOPENLINK:
            if (!event.detail.isEmpty()) emit owner->linkActivated(event.detail);
            break;
        case ASC_MENU_EVENT_TYPE_CEF_DESTROYWINDOW:
            if (host) host->detachNativePointer();
            setSlideshow(false);
            finishExport("native_view_closed", QStringLiteral("编辑器在导出完成前关闭。"));
            if (host) host->deleteLater();
            host = nullptr;
            container = nullptr;
            stack = nullptr;
            modified = loadRequested = destroyRequested = false;
            currentPath.clear();
            currentKind = DocumentKind::Unknown;
            lastNativeError.clear();
            log("view_destroyed", event.type, event.viewId);
            ready = false;
            viewId = -1;
            dialogViewId = -1;
            if (pending.active && pending.operation == EngineOperation::Close) faulted = false;
            finishCommand(refused("native_view_closed", QStringLiteral("编辑器已关闭，无法确认命令是否已执行。")));
            if (pending.active && pending.operation == EngineOperation::Close)
                finish({true, QStringLiteral("closed"), QStringLiteral("原生编辑器已关闭。")});
            else if (pending.active)
                finish(refused("native_view_closed", QStringLiteral("编辑器在操作完成前关闭。")));
            emit owner->capabilitiesChanged();
            break;
        case ASC_MENU_EVENT_TYPE_PAGE_CRASH:
            fault(refused("native_renderer_crashed", QStringLiteral("编辑器进程已停止；未确认操作成功。")));
            break;
        default: break;
        }
    }
};

NativeAdapter::NativeAdapter(QObject* parent) : NativeBackend(parent) {}

NativeAdapter::~NativeAdapter()
{
    if (native_) native_->stopCallbacks();
    shutdownNative();
    if (native_ && native_->viewId >= 0) {
        // A caller violated the close handshake. Avoid destroying a manager or
        // host that CEF can still reference; retain native state until process
        // exit, detach the QObject and widget, and explicitly log the failure.
        native_->log("unsafe_teardown_retained_until_process_exit");
        // Keep this listener itself alive: a native callback may already hold
        // its raw address. stopCallbacks() prevents any further QObject use.
        if (native_->editor()) native_->editor()->OnDestroyWidgetImpl();
        if (native_->host) native_->host->detachNativePointer();
        native_.release();
    }
}

EngineResult NativeAdapter::initializeNative(const QString& runtimeRoot,
    const QString& profileRoot, int argc, char** argv)
{
    if (QThread::currentThread() != thread() || !qobject_cast<QApplication*>(QCoreApplication::instance()))
        return refused("wrong_thread", QStringLiteral("原生编辑器必须在 QApplication 的界面线程初始化。"));
    if (native_) return refused("already_initialized", QStringLiteral("原生初始化已尝试；请重新启动程序。"));
    const QDir directory(runtimeRoot);
    native_ = std::make_unique<Native>(this);
    Native& state = *native_;
    const QString profile = QFileInfo(profileRoot).canonicalFilePath();
    state.eventLog.setFileName(QDir(profile).filePath(QStringLiteral("native-events.log")));
    if (!state.eventLog.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        return refused("profile_unwritable", QStringLiteral("无法写入引擎开发日志。"));
    for (const QString& relative : {QStringLiteral("data/fonts"), QStringLiteral("data/cache"),
             QStringLiteral("data/recover"), QStringLiteral("templates"), QStringLiteral("disabled-plugins")})
        if (!QDir(profile).mkpath(relative))
            return refused("profile_unwritable", QStringLiteral("无法创建引擎缓存目录。"));

    state.manager = std::make_unique<ApplicationManager>();
    state.manager->SetEventListener(&state);
    auto& settings = state.manager->m_oSettings;
    settings.SetUserDataPath(profile.toStdWString());
    settings.user_templates_path = QDir(profile).filePath(QStringLiteral("templates")).toStdWString();
    settings.spell_dictionaries_path = directory.filePath(QStringLiteral("dictionaries")).toStdWString();
    settings.file_converter_path = directory.filePath(QStringLiteral("converter")).toStdWString();
    settings.local_editors_path = directory.filePath(QStringLiteral("editors/web-apps/apps/api/documents/index.html")).toStdWString();
    // Preserve the upstream gallery location; converter/empty is a distinct
    // native resource used for blank documents, not a substitute gallery.
    settings.system_templates_path = directory.filePath(QStringLiteral("converter/templates")).toStdWString();
    settings.connection_error_path = directory.filePath(QStringLiteral("editors/webext/noconnect.html")).toStdWString();
    settings.additional_fonts_folder.push_back(directory.filePath(QStringLiteral("fonts")).toStdWString());
    settings.system_plugins_path = QDir(profile).filePath(QStringLiteral("disabled-plugins")).toStdWString();
    settings.macroses_support = false;
    settings.plugins_support = false;
    settings.country = "CN";
    // Editor URL parameters for every view, as the upstream host sets them.
    // CreateLocalFile uses them for the UI language and the zh-CN blank seed;
    // the bundled editor maps zh-CN to its Simplified Chinese "zh" locale.
    std::wstring editorParameters = L"lang=zh-CN";
    state.manager->InitAdditionalEditorParams(editorParameters);

    const bool constrained = constrainedMemory();
    if (constrained) {
        QPixmapCache::setCacheLimit(std::min(QPixmapCache::cacheLimit(), 4096));
        state.log("constrained_memory");
    }
    for (int i = 0; i < argc; ++i) {
        const QByteArray argument = argv && argv[i] ? QByteArray(argv[i]) : QByteArray();
        if (!argument.startsWith("--external-message-loop")) state.argumentStorage.push_back(argument);
    }
    if (state.argumentStorage.empty()) state.argumentStorage.push_back(QFile::encodeName(QCoreApplication::applicationFilePath()));
    // CEF also parses GetCommandLineW. ASC settings independently use explicit 1/0.
    state.argumentStorage.push_back(constrained ? "--disable-gpu-canvas2d=1" : "--disable-gpu-canvas2d=default");
    state.argumentStorage.push_back(QByteArray("--external-message-loop=1"));
    for (auto& argument : state.argumentStorage) state.arguments.push_back(argument.data());
    state.arguments.push_back(nullptr);
    const int nativeArgc = static_cast<int>(state.arguments.size()) - 1;
    CApplicationCEF::Prepare(nativeArgc, state.arguments.data());
    state.application = std::make_unique<CApplicationCEF>();
    const int result = state.application->Init_CEF(state.manager.get(), nativeArgc, state.arguments.data());
    if (state.application->IsChromiumSubprocess()) {
        state.subprocess = true;
        state.subprocessExitCode = result;
        state.log("subprocess_completed");
        return {true, QStringLiteral("cef_subprocess_completed"), QStringLiteral("CEF 子进程已结束。")};
    }
    if (result != 0 || !state.manager->externalLoopInitialized) {
        state.faulted = true;
        state.log("initialization_failed");
        return refused("native_initialization_failed", QStringLiteral("原生引擎初始化或 Qt 事件循环配置失败。"));
    }
    state.manager->CheckFonts(true);
    state.log("font_scan_started");
    state.manager->StartSpellChecker();
    state.log("spell_checker_started");
    state.manager->StartKeyboardChecker();
    state.initialized = true;
    state.log("initialized_not_roundtrip_verified");
    emit capabilitiesChanged();
    return {true, QStringLiteral("initialized"), QStringLiteral("原生引擎已初始化，可以打开或新建 DOCX、XLSX、PPTX。")};
}

EngineCapabilities NativeAdapter::capabilities() const noexcept
{
    if (!native_ || !native_->initialized || native_->faulted) return {};
    return {true, true, native_->ready, native_->ready, true, native_->ready};
}

bool NativeAdapter::canCreate(DocumentKind kind) const noexcept
{
    // Text, spreadsheets and presentations, each from its blank seed in the runtime.
    if (!capabilities().create || !editableFormat(kind)) return false;
    const QString seed = blankSeed(kind);
    return !seed.isEmpty() && QFileInfo(QDir(QCoreApplication::applicationDirPath()).filePath(seed)).isFile();
}

bool NativeAdapter::documentModified() const noexcept
{
    return native_ && native_->modified;
}

bool NativeAdapter::needsCloseHandshake() const noexcept
{
    return native_ && native_->viewId >= 0;
}

QWidget* NativeAdapter::createEditorWidget(QWidget* parent)
{
    if (!capabilities().available || !native_->onOwnerThread()) return nullptr;
    Native& state = *native_;
    if (state.container) return state.container;
    auto* box = new QWidget(parent);
    box->setObjectName(QStringLiteral("nativeEditorContainer"));
    auto* stack = new QStackedLayout(box);
    stack->setContentsMargins(0, 0, 0, 0);
    state.container = box;
    state.stack = stack;
    EditorHost* view = state.createHost();
    if (!view) {
        state.faulted = true;
        state.container = nullptr;
        state.stack = nullptr;
        delete box;
        emit capabilitiesChanged();
        return nullptr;
    }
    state.host = view;
    state.viewId = view->GetCefView()->GetId();
    view->UpdateSize(); // Supply native client pixels before browser creation.
    return box;
}

EngineResult NativeAdapter::requestOpen(quint64 requestId, const QString& path,
                                                  bool discardCurrentChanges)
{
    if (!capabilities().available) return unavailable();
    Native& state = *native_;
    const EngineResult allowed = state.admissible(requestId);
    if (!allowed.ok) return allowed;
    if (!state.editor()) return refused("editor_host_missing", QStringLiteral("请先创建原生编辑视图。"));
    if (state.dialogViewId >= 0) return refused("engine_busy", QStringLiteral("编辑器正在等待选择保存位置。"));
    const bool replacing = state.loadRequested;
    if (replacing && !discardCurrentChanges && state.currentModified())
        return refused("unsaved_changes", QStringLiteral("当前文档仍有未保存修改。"));
    const DocumentKind kind = classifyDocument(path);
    if (!editableFormat(kind))
        return refused("unsupported_document", QStringLiteral("只能打开已有、可读的 DOCX、XLSX、PPTX 文件。"));
    const QString canonical = canonicalFile(path);
    const int format = CCefViewEditor::GetFileFormat(canonical.toStdWString());
    if (format != editableFormat(kind))
        return refused("unsupported_document", QStringLiteral("文件内容和扩展名对不上（引擎没有把它识别为 .%1）。")
                                                   .arg(QFileInfo(canonical).suffix().toLower()));
    if (replacing && samePath(canonical, state.currentPath))
        return refused("already_open", QStringLiteral("该文档已在当前窗口打开。"));
    EditorHost* target = state.host;
    if (replacing) {
        // OpenLocalFile mutates the native source/recovery paths of its view:
        // load into a fresh view so a failed open cannot damage the current one.
        target = state.createHost();
        if (!target) return refused("editor_host_failed", QStringLiteral("无法为新文档创建编辑视图；已保留当前文档。"));
        state.incomingHost = target;
        state.incomingViewId = target->GetCefView()->GetId();
        state.incomingModified = false;
    }
    EngineResult accepted = state.begin(requestId, EngineOperation::Open, canonical, discardCurrentChanges, kind);
    if (!accepted.ok) return accepted; // admissible() above makes this unreachable.
    if (!replacing) {
        state.ready = false;
        state.loadRequested = true;
    }
    state.show(target); // CEF needs a visible, sized parent while the document loads.
    state.whenFontsReady(requestId, [view = QPointer<EditorHost>(target), canonical, format] {
        if (auto* editor = Native::editorOf(view)) editor->OpenLocalFile(canonical.toStdWString(), format, L"lang=zh-CN");
    });
    emit capabilitiesChanged();
    return accepted;
}

EngineResult NativeAdapter::requestSave(quint64 requestId, const QString& path)
{
    if (!native_) return unavailable();
    if (!native_->onOwnerThread())
        return refused("wrong_thread", QStringLiteral("必须在界面线程请求引擎操作。"));
    Native& state = *native_;
    const bool answeringDialog = state.dialogViewId >= 0;
    const auto refuse = [&state](EngineResult result) {
        state.cancelDialog(); // The editor must not keep waiting for an answer.
        return result;
    };
    if (!capabilities().save || !state.editor()) return refuse(unavailable());
    const EngineResult allowed = state.admissible(requestId);
    if (!allowed.ok) return refuse(allowed);
    if (!answeringDialog && (state.editor()->IsBuilding() || state.editor()->IsSaveLocked()))
        return refused("engine_busy", QStringLiteral("引擎仍在转换或保存文档。"));
    const QString target = saveTarget(path);
    const int format = editableFormat(state.currentKind);
    if (target.isEmpty())
        return refuse(refused("invalid_save_path", QStringLiteral("请选择已有文件夹中的有效保存位置。")));
    if (!format || classifyFileName(target) != state.currentKind)
        return refuse(refused("save_format_unsupported", QStringLiteral("当前只支持保存为与文档相同的格式。")));
    const QFileInfo targetInfo(target);
    if (targetInfo.exists() && !targetInfo.isWritable())
        return refuse(refused("document_read_only", QStringLiteral("所选文件不可写。")));
    const bool sameFile = samePath(target, state.currentPath);
    if (answeringDialog) {
        EngineResult accepted = state.begin(requestId, EngineOperation::Save, target, false, state.currentKind);
        if (!accepted.ok) return refuse(accepted);
        const int view = state.dialogViewId;
        state.dialogViewId = -1;
        state.replySavePath(view, target, format);
        return accepted;
    }
    EngineResult accepted = state.begin(requestId, EngineOperation::Save, target, false, state.currentKind);
    if (!accepted.ok) return accepted;
    if (sameFile && !state.currentModified()) {
        // The renderer ignores a save request without changes and reports
        // nothing; the file on disk already is this document.
        QMetaObject::invokeMethod(this, [this, requestId] {
            if (native_ && native_->pending.active && native_->pending.id == requestId)
                native_->finish({true, QStringLiteral("unchanged"), QStringLiteral("文档没有新的修改，无需再次写入。")},
                                native_->currentPath);
        }, Qt::QueuedConnection);
    } else if (sameFile) {
        state.editor()->Apply(new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_SAVE));
    } else {
        // First save of a new document, or Save As: the editor's own Save As
        // route also works without changes; it asks for the destination with
        // LOCALFILE_SAVE, answered in handleSaveDialog().
        Native::sendEditorCommand(state.editor(), L"file:saveas");
    }
    return accepted;
}

void NativeAdapter::flushRecovery()
{
    if(!native_ || !native_->onOwnerThread() || !native_->editor() || !native_->ready
        || native_->pending.active || native_->command.active || native_->uiBusy())return;
    // asc_Save(true) persists native change records. It keeps the source path and unsaved state.
    native_->editor()->ExecuteEditorScript("var a=(window.Asc&&window.Asc.editor)||window.editor;if(a&&a.asc_Save)a.asc_Save(true);");
}

EngineResult NativeAdapter::requestRecovery(quint64 id,const QString& path)
{
    if(!native_||!native_->onOwnerThread()||!native_->editor()||native_->pending.active)
        return refused("engine_busy","当前无法恢复草稿。");
    Native& state=*native_;
    const QString root=QString::fromStdWString(state.manager->m_oSettings.recover_path);
    const auto dirs=QDir(root).entryInfoList(QDir::Dirs|QDir::NoDotAndDotDot,QDir::NoSort);
    int recoveryId=0,matched=-1;
    DocumentKind recoveredKind=DocumentKind::Unknown;
    for(const auto& dir:dirs){
        QDir folder(dir.absoluteFilePath());
        QFile editorFile(folder.filePath("Editor.bin"));
        if(!folder.exists("changes/changes0.json")||!folder.exists("asc_name.info")||!editorFile.open(QIODevice::ReadOnly))continue;
        const QByteArray magic=editorFile.read(4);editorFile.close();
        const DocumentKind kind=magic=="DOCY"?DocumentKind::Text:magic=="XLSY"?DocumentKind::Spreadsheet:magic=="PPTY"?DocumentKind::Presentation:DocumentKind::Unknown;
        if(kind==DocumentKind::Unknown)continue;
        QFile metadata(folder.filePath("asc_name.info"));if(!metadata.open(QIODevice::ReadOnly))continue;
        QXmlStreamReader xml(&metadata);while(!xml.atEnd())xml.readNext();metadata.close();if(xml.hasError())continue;
        if(samePath(dir.canonicalFilePath(),QFileInfo(path).canonicalFilePath())){matched=recoveryId;recoveredKind=kind;break;}
        ++recoveryId;
    }
    if(matched<0)return refused("no_recovery","恢复记录不存在或已失效。");
    const auto accepted=state.begin(id,EngineOperation::Open,path,false,recoveredKind);if(!accepted.ok)return accepted;
    state.ready=false;state.loadRequested=true;state.show(state.host);
    state.whenFontsReady(id,[view=QPointer<EditorHost>(state.host),matched]{if(auto* editor=Native::editorOf(view))editor->OpenRecoverFile(matched);});
    return accepted;
}

void NativeAdapter::cancelSaveDestination()
{
    if (native_ && native_->onOwnerThread()) native_->cancelDialog();
}

void NativeAdapter::setEditorAppearance(bool dark)
{
    if (!native_ || !native_->onOwnerThread()) return;
    if (native_->darkAppearance == dark && !native_->appearanceChanged) {
        if (!dark) return; // nothing to undo in a view that never went dark
    }
    native_->appearanceChanged = native_->appearanceChanged || dark != native_->darkAppearance;
    native_->darkAppearance = dark;
    native_->applyAppearance();
    native_->applyWritingFeel(false); // the toolbar follows the appearance
}

void NativeAdapter::setWritingFeel(const WritingFeel& feel)
{
    if (!native_ || !native_->onOwnerThread() || native_->writingFeel == feel) return;
    native_->writingFeel = feel;
    native_->applyWritingFeel(false);
}

bool NativeAdapter::supportsEditorAction(EditorAction action) const noexcept
{
    Q_UNUSED(action); // print and PDF export work in all three editors
    return capabilities().edit && editableFormat(native_->currentKind);
}

bool NativeAdapter::triggerEditorAction(EditorAction action)
{
    if (!supportsEditorAction(action) || !native_->onOwnerThread() || !native_->editor()) return false;
    Native& state = *native_;
    if (state.pending.active || state.incomingViewId >= 0 || state.dialogViewId >= 0 || state.uiBusy())
        return false;
    switch (action) {
    case EditorAction::Print:
        // The editor's own print panel (preview, pages, paper); its Print button comes
        // back as ONBEFORE_PRINT_END, like upstream's menu command.
        Native::sendEditorCommand(state.editor(), L"file:print");
        return true;
    case EditorAction::ExportPdf:
        // The editor's download as PDF: its destination comes back as LOCALFILE_SAVE.
        state.editor()->ExecuteEditorScript(
            "(function(){try{var api=(window.Asc&&window.Asc.editor)||window.editor;"
            "if(api)api.asc_DownloadAs(new Asc.asc_CDownloadOptions(Asc.c_oAscFileType.PDF));}catch(e){}})();");
        return true;
    }
    return false;
}

void NativeAdapter::answerOpenFiles(const QStringList& paths)
{
    if (native_ && native_->onOwnerThread()) native_->answerOpenFiles(paths);
}

void NativeAdapter::answerExportDestination(const QString& path)
{
    if (native_ && native_->onOwnerThread()) native_->answerExportDestination(path);
}

void NativeAdapter::answerPrint(bool accepted)
{
    if (native_ && native_->onOwnerThread()) native_->answerPrint(accepted);
}

void NativeAdapter::stopSlideshow()
{
    if (!native_ || !native_->onOwnerThread() || !native_->slideshow) return;
    // Upstream's way out of a slideshow the host ends (ceditorwindow_p.h onFullScreen).
    if (CCefView* view = native_->manager ? native_->manager->GetViewById(native_->viewId) : nullptr) {
        auto* command = new CAscExecCommandJS;
        command->put_Command(L"editor:stopDemonstration");
        auto* event = new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_EDITOR_EXECUTE_COMMAND);
        event->m_pData = command;
        view->Apply(event); // The view releases it.
    }
}

bool NativeAdapter::supportsEditorCommand(const QString& name) const noexcept
{
    return capabilities().edit && editorCommandNames().contains(name) && commandFitsKind(name, native_->currentKind);
}

EngineResult NativeAdapter::requestEditorCommand(quint64 requestId, const QString& name,
                                                           const QJsonObject& arguments)
{
    if (!capabilities().edit || !native_->editor()) return unavailable();
    Native& state = *native_;
    if (!state.onOwnerThread()) return refused("wrong_thread", QStringLiteral("必须在界面线程请求引擎操作。"));
    if (!supportsEditorCommand(name)) return refused("unsupported_command", QStringLiteral("编辑器不支持这个命令。"));
    if (!requestId || state.acceptedIds.contains(requestId))
        return refused("invalid_request_id", QStringLiteral("请求编号无效或已使用。"));
    if (state.pending.active || state.incomingViewId >= 0 || state.dialogViewId >= 0 || state.uiBusy())
        return refused("engine_busy", QStringLiteral("文档操作进行中，请稍后再执行命令。"));
    if (state.command.active) return refused("engine_busy", QStringLiteral("上一条编辑器命令尚未完成。"));
    if (state.editor()->IsBuilding() || state.editor()->IsSaveLocked())
        return refused("engine_busy", QStringLiteral("引擎仍在转换或保存文档。"));
    // The engine re-checks what it executes; it does not rely on the caller.
    auto checked = arguments;
    const auto preview = name == "editor.runApi" ? checked.take("instrumented") : QJsonValue(QJsonValue::Undefined);
    if (!editorArgumentsValid(name, checked))
        return refused("invalid_argument", QStringLiteral("命令参数无效。"));
    if (name == "editor.runApi") {
        QString script, error;
        if (!prepareRunApiScript(checked.take("code").toString(), &script, &error))
            return refused("invalid_argument", error);
        if (!preview.isUndefined() && preview != script)
            return refused("invalid_argument", "脚本与确认内容不一致。");
        const auto kind = state.currentKind;
        checked["family"] = kind == DocumentKind::Text ? "Word" : kind == DocumentKind::Spreadsheet ? "Cell" : "Slide";
        checked["kind"] = kind == DocumentKind::Text ? "text" : kind == DocumentKind::Spreadsheet ? "spreadsheet" : "presentation";
        checked["script"] = script;
        checked["shadow"] = runApiShadowNames().join(',');
    }
    if (name == "document.insertImage" || name == "slide.insertImage") {
        const QString path = checked["path"].toString();
        const QFileInfo file(path);
        const QString canonical = file.canonicalFilePath();
        if (path.startsWith("\\\\") || path.startsWith("//") || path.contains("://") || !file.isAbsolute()
            || !file.isFile() || canonical.startsWith("//") || canonical.startsWith("\\\\")
            || !QStringList{"png","jpg","jpeg","bmp","webp"}.contains(file.suffix().toLower()) || file.size() > 32*1024*1024)
            return refused("invalid_image_path", "仅允许存在的本机图片，拒绝 URL 和网络共享路径。");
        QImageReader reader(canonical);
        const QSize size = reader.size();
        if (!size.isValid() || qint64(size.width()) * size.height() > 40000000)
            return refused("invalid_image", "图片尺寸无效或过大。");
        const QImage image = reader.read();
        QByteArray png; QBuffer buffer(&png); buffer.open(QIODevice::WriteOnly);
        if (image.isNull() || !image.save(&buffer,"PNG")) return refused("invalid_image", "无法解码图片。");
        const double width = checked["widthCm"].toDouble(12);
        checked["dataUrl"] = "data:image/png;base64," + QString::fromLatin1(png.toBase64());
        checked["imageWidth"] = width * 360000;
        const double height = checked["heightCm"].toDouble(width * image.height()/image.width());
        if(height<=0||height>100)return refused("invalid_image","图片宽高超出允许范围。");
        checked["imageHeight"] = height * 360000;
    }
    state.acceptedIds.insert(requestId);
    state.command = {true, requestId, name};
    state.commandTimer->start(15000);
    state.logCommand("editor_command_accepted", requestId);
    state.editor()->ExecuteEditorScript(editorCommandScript(requestId, name, checked).toStdString());
    return {true, QStringLiteral("accepted"), QStringLiteral("命令已交给编辑器，等待它回报结果。")};
}

EngineResult NativeAdapter::requestCreate(quint64 requestId, DocumentKind kind, const QString& title,
                                                    bool discardCurrentChanges)
{
    if (!capabilities().available) return unavailable();
    Native& state = *native_;
    const EngineResult allowed = state.admissible(requestId);
    if (!allowed.ok) return allowed;
    if (!canCreate(kind))
        return refused("create_unsupported", QStringLiteral("这个版本不能新建这类文档。"));
    if (!validTitle(title, kind))
        return refused("invalid_title", QStringLiteral("新文档名称无效。"));
    if (!state.editor()) return refused("editor_host_missing", QStringLiteral("请先创建原生编辑视图。"));
    if (state.dialogViewId >= 0) return refused("engine_busy", QStringLiteral("编辑器正在等待选择保存位置。"));
    const bool replacing = state.loadRequested;
    if (replacing && !discardCurrentChanges && state.currentModified())
        return refused("unsaved_changes", QStringLiteral("当前文档仍有未保存修改。"));
    EditorHost* target = state.host;
    if (replacing) {
        target = state.createHost();
        if (!target) return refused("editor_host_failed", QStringLiteral("无法为新文档创建编辑视图；已保留当前文档。"));
        state.incomingHost = target;
        state.incomingViewId = target->GetCefView()->GetId();
        state.incomingModified = false;
    }
    EngineResult accepted = state.begin(requestId, EngineOperation::Create, {}, discardCurrentChanges, kind);
    if (!accepted.ok) return accepted;
    if (!replacing) {
        state.ready = false;
        state.loadRequested = true;
    }
    state.show(target);
    // Blank seed: converter/empty/zh-CN/new.<ext> (selected by the lang editor
    // parameter). The title names the document until its first save.
    state.whenFontsReady(requestId, [view = QPointer<EditorHost>(target), kind, title] {
        if (auto* editor = Native::editorOf(view)) editor->CreateLocalFile(editorType(kind), title.toStdWString());
    });
    emit capabilitiesChanged();
    return accepted;
}

EngineResult NativeAdapter::requestClose(quint64 requestId, bool discardChanges)
{
    if (!native_ || !native_->initialized) return unavailable();
    Native& state = *native_;
    if (!state.onOwnerThread()) return refused("wrong_thread", QStringLiteral("必须在界面线程请求引擎操作。"));
    if (!needsCloseHandshake()) return refused("no_native_view", QStringLiteral("当前没有待关闭的原生视图。"));
    if (state.dialogViewId >= 0) return refused("engine_busy", QStringLiteral("编辑器正在等待选择保存位置。"));
    if (state.currentModified() && !discardChanges)
        return refused("unsaved_changes", QStringLiteral("当前文档仍有未保存修改。"));
    const EngineResult accepted = state.begin(requestId, EngineOperation::Close, {}, discardChanges);
    if (!accepted.ok) return accepted;
    if (!state.loadRequested) {
        state.destroyRequested = true;
        state.manager->DestroyCefView(state.viewId, true);
    } else if (state.editor()) {
        state.editor()->Apply(new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_CLOSE));
    } else {
        // Destruction may already be in progress after a timeout. Wait for the
        // authoritative DESTROYWINDOW callback; never synthesize success.
        state.log("awaiting_native_destruction");
    }
    return accepted;
}

int NativeAdapter::subprocessResult(bool& used) const
{
    used = native_ && native_->subprocess;
    return used ? native_->subprocessExitCode : 0;
}

void NativeAdapter::shutdownNative()
{
    if (!native_) return;
    Native& state = *native_;
    if (!state.onOwnerThread()) return;
    if (!state.manager) return;
    if (needsCloseHandshake()) {
        state.log("shutdown_waits_for_close_handshake");
        return;
    }
    state.timer->stop();
    state.stopCallbacks();
    // RunMessageLoop was never entered. CloseApplication stops workers and
    // calls Close with m_bIsMessageLoopRunned=false, while the pump still exists.
    if (!state.subprocess) state.manager->CloseApplication();
    state.application.reset();
    if (state.manager) state.manager->SetEventListener(&droppedEventSink());
    state.manager.reset();
    state.initialized = false;
    state.log("shutdown_completed");
    emit capabilitiesChanged();
}
} // namespace openoffice
