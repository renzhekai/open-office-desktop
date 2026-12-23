#pragma once

#include "assistant/assistant_commands.h"
#include <QHash>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

// 与原生适配器共用同一份执行前检查，契约测试无需加载 CEF。
namespace openoffice::editor_contract {

inline const QStringList& editorCommandNames()
{
    static const QStringList names{"document.applyStyle", "document.convertChinese","document.insertFootnote", "document.insertEndnote", "document.insertImage", "slide.insertImage", "sheet.pivotSummary",QStringLiteral("text.insert"), QStringLiteral("selection.getText"),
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

inline EngineArgument table(bool required) { return {"table", required, 0, {}, 'i', 1, 200}; }
inline EngineArgument flag(const char* name) { return {name, false, 0, {}, 'b'}; }
inline EngineArgument sheet() { return {"sheet", false, 31, {}, 'w'}; }
inline EngineArgument fontSize() { return {"fontSize", false, 0, {}, 'd', 6, 72}; }
inline EngineArgument edge(const char* name)
{
    return {name, false, 0, {QStringLiteral("thin"), QStringLiteral("medium"), QStringLiteral("thick"), QStringLiteral("double")}};
}
inline EngineArgument align()
{
    return {"align", false, 0, {QStringLiteral("left"), QStringLiteral("center"), QStringLiteral("right"), QStringLiteral("justify")}};
}

inline bool engineValueValid(const EngineArgument& argument, const QJsonValue& value)
{
    static const QRegularExpression hex(QStringLiteral("^#?[0-9A-Fa-f]{6}$"));
    switch (argument.kind) {
    case 'p': return value.isString() || value.isArray(); // 百分比、总和及列数由共享命令校验器复核
    case 'd': {
        const double v = value.toDouble();
        return value.isDouble() && std::isfinite(v) && v >= argument.minimum && v <= argument.maximum
            && (QLatin1String(argument.name) != "fontSize" || std::abs(v * 2.0 - std::round(v * 2.0)) < 1e-6);
    }
    case 'i': {
        bool ok = value.isDouble();
        double number = value.toDouble();
        if (value.isString()) number = value.toString().trimmed().toInt(&ok);
        return ok && std::isfinite(number) && number == std::floor(number) && number >= argument.minimum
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

inline const QHash<QString, QList<EngineArgument>>& editorCommandArguments()
{
    static const QHash<QString, QList<EngineArgument>> arguments{
        {"editor.runApi", {{"summary", true, 300, {}}, {"code", true, 8192, {}}}},
        {QStringLiteral("selection.getText"), {{"paragraph", false, 0, {}, 'i', 1, 100000}}},
        {QStringLiteral("selection.replace"), {{"text", true, 20000, {}}, {"expected", false, 20000, {}}, {"paragraph", false, 0, {}, 'i', 1, 100000}}},
        {QStringLiteral("document.replaceText"), {{"find", true, 200, {}}, {"replace", true, 200, {}}}},
        {QStringLiteral("table.read"), {table(true)}},
        {QStringLiteral("table.setCell"), {table(true), {"row", true, 0, {}, 'i', 1, 500}, {"column", true, 0, {}, 'i', 1, 100},
                                           {"text", true, 2000, {}}}},
        {QStringLiteral("format.cells"), {table(true), {"font", false, 80, {}}, {"rows", false, 40, {}}, {"columns", false, 40, {}}, flag("bold"),
                                          flag("italic"), fontSize(), {"color", false, 0, {}, 'c'}, {"fill", false, 0, {}, 'n'},
                                          align()}},
        {"document.cleanup", {flag("halfWidth")}},
        {"sheet.combine", {}},
        {"document.rawParagraphs", {}},
        {"cells.cleanData", {{"range", false, 20, {}, 'a'}, flag("trim"), flag("removeEmptyRows"), flag("numbers"),
                             {"delimiter", false, 16, {}}}},
        {"cells.highlightDuplicates", {{"range", false, 20, {}, 'a'}}},
        {"page.setup", {{"paperSize", false, 0, {"A4", "A3", "B5", "Letter"}},
                        {"pageBackground", false, 0, {}, 'n'},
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
        {QStringLiteral("format.paragraphs"), {flag("includeTables"), {"paragraphs", true, 40, {}}, flag("bold"), flag("italic"), fontSize(), {"font", false, 80, {}}, {"firstLineIndentChars", false, 0, {}, 'd', 0, 20}, {"lineHeight", false, 0, {}, 'd', 1, 10}, {"lineSpacingPt", false, 0, {}, 'd', 6, 240}, {"spaceBefore", false, 0, {}, 'd', 0, 720}, {"spaceAfter", false, 0, {}, 'd', 0, 720},
                                               {"shading", false, 0, {}, 'n'}, flag("borderTop"), flag("borderBottom"), flag("borderLeft"), flag("borderRight"),
                                               {"borderColor", false, 0, {}, 'c'}, {"borderWidthPt", false, 0, {}, 'd', 0.5, 6},
                                               {"leftIndentChars", false, 0, {}, 'd', 0, 20}, {"rightIndentChars", false, 0, {}, 'd', 0, 20},
                                               {"hangingIndentChars", false, 0, {}, 'd', 0, 20}, {"letterSpacingPt", false, 0, {}, 'd', -2, 10},
                                               {"listLevel", false, 0, {}, 'i', 0, 3},
                                               {"listType", false, 0, {"none", "bullet", "numbered", "multilevel"}},
                                               {"color", false, 0, {}, 'c'}, align(),
                                               {"style", false, 0, {QStringLiteral("heading1"), QStringLiteral("heading2"),
                                                                    QStringLiteral("heading3"), QStringLiteral("normal")}}}},
        {QStringLiteral("format.text"), {{"font", false, 80, {}}, {"find", true, 200, {}}, flag("bold"), flag("italic"), flag("underline"), fontSize(),
                                         {"color", false, 0, {}, 'c'},
                                         {"highlight", false, 0, {QStringLiteral("yellow"), QStringLiteral("green"),
                                                                  QStringLiteral("cyan"), QStringLiteral("magenta"),
                                                                  QStringLiteral("red"), QStringLiteral("blue"),
                                                                  QStringLiteral("lightGray"), QStringLiteral("none")}}}},
        {QStringLiteral("format.read"), {{"find", true, 200, {}}}},
        {QStringLiteral("format.selection"), {flag("bold"), flag("italic"), flag("underline"), fontSize(), {"font", false, 80, {}}, {"firstLineIndentChars", false, 0, {}, 'd', 0, 20}, {"lineHeight", false, 0, {}, 'd', 1, 10}, {"lineSpacingPt", false, 0, {}, 'd', 6, 240}, {"spaceBefore", false, 0, {}, 'd', 0, 720}, {"spaceAfter", false, 0, {}, 'd', 0, 720},
                                              {"color", false, 0, {}, 'c'}, align(),
                                              {"highlight", false, 0, {QStringLiteral("yellow"), QStringLiteral("green"),
                                                                     QStringLiteral("cyan"), QStringLiteral("magenta"),
                                                                     QStringLiteral("red"), QStringLiteral("blue"),
                                                                     QStringLiteral("lightGray"), QStringLiteral("none")}},
                                              {"style", false, 0, {QStringLiteral("heading1"), QStringLiteral("heading2"),
                                                                 QStringLiteral("heading3"), QStringLiteral("normal")}}}},
        {QStringLiteral("sheet.read"), {{"range", false, 20, {}, 'a'}, sheet()}},
        {QStringLiteral("cells.set"), {{"start", true, 20, {}, 'a'}, {"rows", true, 1000, {}, 'g', 0, 200}, sheet()}},
        {QStringLiteral("cells.format"), {{"range", true, 20, {}, 'a'}, flag("bold"), flag("italic"), fontSize(),
                                          {"color", false, 0, {}, 'c'}, {"fill", false, 0, {}, 'n'},
                                          {"align", false, 0, {QStringLiteral("left"), QStringLiteral("center"), QStringLiteral("right")}},
                                          {"numberFormat", false, 40, {}}, flag("borders"), {"borderColor", false, 0, {}, 'c'},
                                          flag("wrap"), {"bandFill", false, 0, {}, 'c'}, {"rowHeight", false, 0, {}, 'i', 6, 400},
                                          {"verticalAlign", false, 0, {QStringLiteral("top"), QStringLiteral("center"), QStringLiteral("bottom")}},
                                          {"font", false, 80, {}}, flag("merge"), edge("borderTop"), edge("borderBottom"), edge("borderLeft"),
                                          edge("borderRight"), edge("borderInsideH"), edge("borderInsideV"), flag("gridlines"), sheet()}},
        {QStringLiteral("cells.fit"), {{"range", false, 20, {}, 'a'}, sheet()}},
        {QStringLiteral("sheet.printFit"), {{"pagesWide", false, 0, {}, 'i', 0, 10}, flag("landscape"), sheet()}},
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

// 公共字段一律复核共享契约（含互斥与必填约束），再检查有独立限制的引擎参数表。
inline QString validateEditorArguments(const QString& name, QJsonObject args)
{
    if (!editorCommandNames().contains(name)) return QString("编辑器不支持命令 %1。").arg(name);
    if (name == "text.insert") {
        // 仅允许宿主在转换富文本时附加的内部字段。
        for (const EngineArgument& internal : QList<EngineArgument>{{"html", false, 400000, {}},
                 {"spaceBefore", false, 0, {}, 'd', 0, 720}, {"spaceAfter", false, 0, {}, 'd', 0, 720}}) {
            const auto key = QLatin1String(internal.name);
            const auto value = args.take(key);
            if (!value.isUndefined() && !engineValueValid(internal, value))
                return QString("参数 %1 %2。").arg(key, key == "html" ? "必须是 400000 字符以内的文本" : "需为 0 到 720 之间的数字");
        }
    }
    const auto check = validateCommand({name, args});
    if (!check.ok) return check.message;
    const auto& table = editorCommandArguments();
    const auto row = table.constFind(name);
    if (row == table.cend()) return {};
    for (auto it = args.begin(); it != args.end(); ++it) {
        const auto known = std::find_if(row->cbegin(), row->cend(),
            [&it](const EngineArgument& argument) { return it.key() == QLatin1String(argument.name); });
        if (known == row->cend()) return QString("编辑器不支持参数 %1。").arg(it.key());
        if (!engineValueValid(*known, it.value()))
            return QString("参数 %1 不符合编辑器要求的类型或取值范围。").arg(it.key());
    }
    for (const auto& argument : *row)
        if (argument.required && !args.contains(QLatin1String(argument.name)))
            return QString("缺少参数 %1。").arg(QLatin1String(argument.name));
    return {};
}

} // namespace openoffice::editor_contract
