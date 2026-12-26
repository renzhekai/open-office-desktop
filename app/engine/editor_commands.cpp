#include "editor_commands.h"

#include "assistant/document_style.h"
#include "assistant/markdown_html.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

namespace openoffice::editor_commands {
namespace {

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

QString jsValue(const QJsonObject& arguments, const char* name)
{
    const QJsonValue value = arguments.value(QLatin1String(name));
    return value.isString() ? jsString(value.toString()) : QStringLiteral("null");
}

// Puts the values in the places a script marks as __name__. One pass over the script: a value
// that happens to contain such a mark (text the person typed) is never looked at again.
QString filled(const QString& source, const QHash<QString, QString>& values)
{
    static const QRegularExpression mark(QStringLiteral("__([a-z]+)__"));
    QString result;
    qsizetype from = 0;
    for (auto it = mark.globalMatch(source); it.hasNext();) {
        const auto match = it.next();
        const auto value = values.constFind(match.captured(1));
        if (value == values.constEnd()) continue;
        result += source.mid(from, match.capturedStart() - from) + *value;
        from = match.capturedEnd();
    }
    return result + source.mid(from);
}

// Which helper functions a script builds on, besides those every edit has (helpers/edit).
// The structure and style commands use the editor's document builder API (AscBuilder: the API
// of its macros and plugins). Changes run the way the editor runs a plugin command:
// runBuilderScript opens one undoable action, _afterEvalCommand recalculates and redraws,
// onEndBuilderScript closes it.
enum class Helpers { None, Document, Sheet, Slide };

QString withArguments(const QString& script, const QJsonObject& arguments, Helpers helpers)
{
    return QStringLiteral("var args=") + QString::fromUtf8(QJsonDocument(arguments).toJson(QJsonDocument::Compact))
        + QLatin1Char(';') + scriptFile(QStringLiteral("helpers/edit"))
        + (helpers == Helpers::Document ? scriptFile(QStringLiteral("helpers/document"))
           : helpers == Helpers::Sheet ? scriptFile(QStringLiteral("helpers/sheet"))
           : helpers == Helpers::Slide ? scriptFile(QStringLiteral("helpers/slide")) : QString())
        + script;
}

struct ScriptOf {
    const char* file;
    Helpers helpers;
};

// Commands whose script takes the arguments as they are, or after prepared() below.
const QHash<QString, ScriptOf>& scriptTable()
{
    static const QHash<QString, ScriptOf> table{
        {"document.convertChinese", {"document/convert_chinese", Helpers::Document}},
        {"document.insertFootnote", {"document/note", Helpers::Document}},
        {"document.insertEndnote", {"document/note", Helpers::Document}},
        {"document.addChart", {"document/chart", Helpers::Document}},
        {"document.insertImage", {"shared/insert_image", Helpers::None}},
        {"document.outline", {"document/outline", Helpers::Document}},
        {"document.cleanup", {"document/cleanup", Helpers::Document}},
        {"document.headerFooter", {"document/header_footer", Helpers::Document}},
        {"document.insertBreak", {"document/break_or_rule", Helpers::Document}},
        {"document.insertRule", {"document/break_or_rule", Helpers::Document}},
        {"document.insertToc", {"document/toc", Helpers::Document}},
        {"document.applyStyle", {"document/apply_style", Helpers::Document}},
        {"page.setup", {"document/page_setup", Helpers::Document}},
        {"table.read", {"document/table_read", Helpers::Document}},
        {"table.setCell", {"document/table_set_cell", Helpers::Document}},
        {"table.style", {"document/table_style", Helpers::Document}},
        {"format.cells", {"document/table_format_cells", Helpers::Document}},
        {"format.paragraphs", {"document/format_paragraphs", Helpers::Document}},
        {"format.text", {"document/format_text", Helpers::Document}},
        {"format.read", {"document/format_read", Helpers::Document}},
        {"format.selection", {"document/format_selection", Helpers::Document}},
        {"selection.select", {"document/select", Helpers::Document}},
        {"sheet.read", {"sheet/read", Helpers::Sheet}},
        {"sheet.add", {"sheet/add", Helpers::Sheet}},
        {"sheet.rename", {"sheet/rename", Helpers::Sheet}},
        {"sheet.combine", {"sheet/combine", Helpers::Sheet}},
        {"sheet.view", {"sheet/view", Helpers::Sheet}},
        {"sheet.freeze", {"sheet/freeze", Helpers::Sheet}},
        {"sheet.printFit", {"sheet/print_fit", Helpers::Sheet}},
        {"sheet.pivotSummary", {"sheet/pivot_summary", Helpers::Sheet}},
        {"cells.set", {"sheet/set_cells", Helpers::Sheet}},
        {"cells.format", {"sheet/format_cells", Helpers::Sheet}},
        {"cells.fit", {"sheet/fit", Helpers::Sheet}},
        {"cells.sort", {"sheet/sort", Helpers::Sheet}},
        {"cells.filter", {"sheet/filter", Helpers::Sheet}},
        {"cells.clearFilter", {"sheet/clear_filter", Helpers::Sheet}},
        {"cells.removeDuplicates", {"sheet/remove_duplicates", Helpers::Sheet}},
        {"cells.validate", {"sheet/validate", Helpers::Sheet}},
        {"cells.conditionalFormat", {"sheet/conditional_format", Helpers::Sheet}},
        {"cells.cleanData", {"sheet/clean_data", Helpers::Sheet}},
        {"cells.highlightDuplicates", {"sheet/highlight_duplicates", Helpers::Sheet}},
        {"chart.add", {"sheet/chart", Helpers::Sheet}},
        {"slides.read", {"slide/read", Helpers::Slide}},
        {"slides.theme", {"slide/edit", Helpers::Slide}},
        {"slide.insertImage", {"shared/insert_image", Helpers::None}},
        {"slide.insertTable", {"slide/edit", Helpers::Slide}},
        {"slide.insertShape", {"slide/edit", Helpers::Slide}},
        {"slide.styleElement", {"slide/edit", Helpers::Slide}},
        {"slide.setText", {"slide/set_text", Helpers::Slide}},
        {"editor.runApi", {"shared/run_api", Helpers::None}}};
    return table;
}

QJsonArray chartColorsOf(const StylePack& pack)
{
    return QJsonArray::fromStringList(wordStyleFor(documentStyle(pack)).chartColors);
}

// What the script needs beyond the command's own arguments, mostly the colours of a style.
QJsonObject prepared(const QString& name, QJsonObject arguments)
{
    if (name == "document.insertFootnote" || name == "document.insertEndnote") {
        arguments["endnote"] = name == "document.insertEndnote";
    } else if (name == "document.insertImage" || name == "slide.insertImage") {
        arguments["presentation"] = name == "slide.insertImage";
    } else if (name == "document.addChart") {
        const auto* pack = findStylePack(arguments.value("style").toString("keynote-swiss"));
        if (pack && !arguments.contains("colors"))
            arguments[arguments.contains("style") ? "colors" : "defaultColors"] = chartColorsOf(*pack);
    } else if (name == "chart.add") {
        const auto* pack = findStylePack(arguments.value("style").toString("keynote-swiss"));
        if (pack) arguments[arguments.contains("style") ? "styleColors" : "defaultColors"] = chartColorsOf(*pack);
    } else if (name == "sheet.view") {
        if (const auto* pack = findStylePack(arguments.value("style").toString()))
            arguments["chartColors"] = chartColorsOf(*pack);
    } else if (name == "slides.theme" || name == "slide.insertTable" || name == "slide.insertShape"
               || name == "slide.styleElement") {
        arguments["operation"] = name;
        const auto palette = arguments.value("palette").toString();
        if (name == "slides.theme" && !slideStyleName(palette).isEmpty())
            arguments["visual"] = slideStyleFor(palette).toJson();
    }
    return arguments;
}

QJsonObject wordStyleArguments(const StylePack& pack, const QString& font)
{
    const auto word = wordStyleFor(documentStyle(pack));
    const auto& palette = word.palette;
    return {
        {"headingFont", font.isEmpty() ? pack.headingFont : font}, {"bodyFont", font.isEmpty() ? pack.bodyFont : font},
        {"titleSize", pack.titleSize}, {"headingSize", pack.headingSize}, {"subheadingSize", pack.subheadingSize},
        {"bodySize", pack.bodySize}, {"titleAlign", pack.titleAlign}, {"headingRule", pack.headingRule},
        {"lineHeight", pack.lineHeight}, {"indent", pack.firstLineIndent ? 2 : 0}, {"spaceAfter", pack.spaceAfter},
        {"header", pack.tableHeader}, {"banded", pack.banded}, {"background", word.pageBackground},
        {"primary", palette.primary}, {"ink", palette.ink}, {"text", palette.text}, {"rule", palette.rule},
        {"tint", palette.tint}, {"tintStrong", palette.tintStrong}};
}

QString insertTextBody(const QJsonObject& arguments)
{
    QJsonObject layout = arguments;
    for (const char* key : {"text", "html", "position", "format"}) layout.remove(QLatin1String(key));
    const QString html = arguments["html"].toString();
    // 只读取转换器在首个元素上写入的内置风格 ID，正文片段也能沿用配色。
    static const QRegularExpression draftStyle(R"re(^<[^>]+ data-oo-style="([a-z0-9-]+)">)re");
    // 分级字体由 HTML 各段和表头承载，不能再用正文的 font 覆盖整段。
    if (layout.contains("headingFont")) layout.remove("font");
    const auto* pack = findStylePack(arguments["style"].toString(draftStyle.match(html).captured(1)));
    if (pack || hasWordDesign(arguments)) {
        const auto base = pack ? documentStyle(*pack) : DocumentStyle{};
        const auto word = wordDesign(wordBase(pack ? &base : nullptr, arguments), arguments);
        layout["chartColors"] = QJsonArray::fromStringList(word.chartColors);
        if (!word.pageBackground.isEmpty() && !layout.contains("pageBackground"))
            layout["pageBackground"] = word.pageBackground;
    }
    if (html.contains("break-inside:avoid")) layout["keepRows"] = true;
    const QString body = filled(scriptFile("document/insert_text"),
        {{"text", jsValue(arguments, "text")}, {"html", jsValue(arguments, "html")},
         {"position", jsValue(arguments, "position")},
         {"paste", layout.isEmpty() ? QStringLiteral("pasteHtml(h,{},done)") : scriptFile("document/insert_layout")}});
    return layout.isEmpty() ? body : withArguments(body, layout, Helpers::Document);
}

QString replaceSelectionBody(const QJsonObject& arguments)
{
    const bool wholeParagraph = arguments.contains("paragraph");
    const QString body = filled(scriptFile("document/replace_selection"),
        {{"text", jsValue(arguments, "text")}, {"expected", jsValue(arguments, "expected")},
         // 只有定位整段时才收起程序临时建立的选区。
         {"collapse", wholeParagraph ? QStringLiteral("if(logic.IsSelectionUse())logic.MoveCursorRight(false,false)") : QString()}});
    // 预览后可能移动了光标或修改了文档。只在原位置与全文完全匹配时才选中并复用原生智能替换。
    return wholeParagraph ? withArguments(scriptFile("document/verify_paragraph"), arguments, Helpers::Document) + body : body;
}

QString commandBody(const QString& name, const QJsonObject& arguments)
{
    if (name == "text.insert") return insertTextBody(arguments);
    if (name == "selection.replace") return replaceSelectionBody(arguments);
    if (name == "selection.getText")
        return arguments.contains("paragraph")
            ? withArguments(scriptFile("document/paragraph_text"), arguments, Helpers::Document)
            : scriptFile("document/selection_text");
    if (name == "document.rawParagraphs") return scriptFile("document/raw_paragraphs");
    if (name == "document.getText") return scriptFile("document/get_text");
    if (name == "document.replaceText")
        return filled(scriptFile("document/replace_text"),
                      {{"find", jsValue(arguments, "find")}, {"replace", jsValue(arguments, "replace")}});
    if (name == "edit.undo") return scriptFile("shared/undo");
    if (name == "edit.redo") return scriptFile("shared/redo");
    if (name == "document.applyStyle") {
        const auto* pack = findStylePack(arguments["style"].toString());
        return pack ? withArguments(scriptFile("document/apply_style"),
                                    wordStyleArguments(*pack, arguments["font"].toString()), Helpers::Document)
                    : QString();
    }
    if (name == "slide.add") {
        if (!usesStyledSlide(arguments)) return withArguments(scriptFile("slide/add"), arguments, Helpers::Slide);
        QJsonObject styled = arguments;
        if (arguments.contains("style") && !slideStyleIds().contains(arguments["style"].toString())) return {};
        if (!styled.contains("layout") && styled.contains("subtitle") && !styled.contains("points")) styled["layout"] = "cover";
        styled.insert("visual", slideDesign(arguments).toJson());
        return withArguments(scriptFile("slide/add_styled"), styled, Helpers::Slide);
    }
    const auto entry = scriptTable().constFind(name);
    return entry == scriptTable().constEnd() ? QString()
        : withArguments(scriptFile(QLatin1String(entry->file)), prepared(name, arguments), entry->helpers);
}

} // namespace

QString scriptFile(const QString& name)
{
    static QHash<QString, QString> loaded; // The editor's scripts are asked for on the UI thread only.
    if (const auto found = loaded.constFind(name); found != loaded.constEnd()) return *found;
    QFile file(QStringLiteral(":/editor-scripts/") + name + QStringLiteral(".js"));
    if (!file.open(QIODevice::ReadOnly)) {
        qCritical("editor script is missing: %s", qPrintable(name));
        return {};
    }
    // The comment at the top is for the reader of the file; the editor does not need it.
    QByteArray source = file.readAll();
    while (source.startsWith("//")) source.remove(0, source.indexOf('\n') + 1);
    return loaded[name] = QLatin1Char('\n') + QString::fromUtf8(source);
}

bool fitsKind(const QString& name, DocumentKind kind)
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

QString script(quint64 id, const QString& name, const QJsonObject& arguments)
{
    const QString body = commandBody(name, arguments);
    if (body.isEmpty()) return {};
    return filled(scriptFile("shared/frame"), {{"id", jsString(QString::number(id))}, {"body", body}});
}

QString appearanceScript(bool dark)
{
    return scriptFile(dark ? "shared/appearance_dark" : "shared/appearance_light");
}

// Every non-ASCII code unit is written as \uXXXX (same meaning in JavaScript strings, comments and
// identifiers) because the script crosses std::string and CEF string conversions.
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

QString message(const QString& code, const QJsonObject& value, const QString& detail)
{
    if (code == "run_api") return "高级文档脚本执行完成。" + value["summary"].toString();
    if (code == "note_inserted") return "已插入注释。";
    if (code == "image_inserted") return "已插入图片。";
    if (code == "converted") return "已完成简繁转换。";
    if (code == QStringLiteral("empty_document")) return QStringLiteral("文档还是空的，请先写入内容后再操作。");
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
    if (code == "no_headings") return "文档中尚无标题样式段落，无法生成有效目录，请先将小标题设为标题样式。";
    if (code == "toc_inserted") {
        const int promoted = value["autoPromoted"].toInt();
        return promoted > 0
            ? QString("已自动识别 %1 个小标题并插入自动目录，可以撤销。").arg(promoted)
            : QStringLiteral("已插入自动目录，可以撤销。");
    }
    if (code == "width_mismatch") return QString("第 %1 行有 %2 列，与指定的列宽数量不符。").arg(value["row"].toInt()).arg(value["columns"].toInt());
    if (code == QStringLiteral("formatted")) {
        if (value.contains(QStringLiteral("cells")))
            return QStringLiteral("已设置 %1 个单元格的格式，可以撤销。").arg(value.value(QStringLiteral("cells")).toInt());
        const int skipped = value.value(QStringLiteral("skippedHeadings")).toInt();
        const QString skipNote = skipped > 0 ? QStringLiteral("（已自动跳过 %1 个小标题）").arg(skipped) : QString();
        if (value.contains("paragraphs") && value["tables"].toInt() > 0) {
            const auto paragraphs = value["paragraphs"].toInt();
            const auto prefix = paragraphs ? QString("%1 段和 ").arg(paragraphs) : QString();
            return QString("已设置 %1%2 张表格的格式%3，可以撤销。").arg(prefix).arg(value["tables"].toInt()).arg(skipNote);
        }
        if (value.contains(QStringLiteral("paragraphs")))
            return QStringLiteral("已设置 %1 段的格式%2，可以撤销。").arg(value.value(QStringLiteral("paragraphs")).toInt()).arg(skipNote);
        if (value.contains(QStringLiteral("selection"))) return QStringLiteral("已设置选中文字的格式，可以撤销。");
        return QStringLiteral("已设置 %1 处文字的格式，可以撤销。").arg(value.value(QStringLiteral("count")).toInt());
    }
    if (code == QStringLiteral("selected")) return QStringLiteral("已选中。");
    if (code == QStringLiteral("sheet"))
        return QStringLiteral("已读取工作表“%1”（%2）。").arg(value.value(QStringLiteral("sheet")).toString(),
                                                         value.value(QStringLiteral("range")).toString());
    if (code == QStringLiteral("formula_error")) {
        return QStringLiteral("写入的 %1 个公式中有 %2 个计算报错（首处 %3：%4 结果为 %5），请改用正确的单元格地址或公式后重试。")
            .arg(value.value(QStringLiteral("formulas")).toInt())
            .arg(value.value(QStringLiteral("errorCount")).toInt())
            .arg(value.value(QStringLiteral("firstCell")).toString(),
                 value.value(QStringLiteral("firstFormula")).toString(),
                 value.value(QStringLiteral("firstError")).toString());
    }
    if (code == QStringLiteral("cells_set")) {
        const int formulas = value.value(QStringLiteral("formulas")).toInt();
        const int div0 = value.value(QStringLiteral("div0Count")).toInt();
        const QString div0Note = div0 > 0
            ? QStringLiteral("（提示：%1 个公式当前显示 #DIV/0!，如 %2，填入除数后会自动恢复）")
                .arg(div0).arg(value.value(QStringLiteral("firstDiv0")).toString())
            : QString();
        const int texts = value.value(QStringLiteral("texts")).toInt();
        const int dates = value.value(QStringLiteral("dates")).toInt();
        const QJsonObject date = value.value(QStringLiteral("firstDate")).toObject();
        const QString kept = (texts ? QStringLiteral("（其中 %1 格是长号码或以 0 开头的编号，已按文字保存，不会丢位数）").arg(texts) : QString())
            + (dates ? QStringLiteral("（%1 的“%2”等 %3 格被识别成日期；要保留原样请在前面加英文单引号）")
                           .arg(date.value(QStringLiteral("cell")).toString(), date.value(QStringLiteral("text")).toString()).arg(dates)
                     : QString());
        return QStringLiteral("已写入 %1–%2 的 %3 格%4%5，可以撤销。").arg(value.value(QStringLiteral("start")).toString(),
                                                                    value.value(QStringLiteral("end")).toString())
            .arg(value.value(QStringLiteral("cells")).toInt())
            .arg(formulas ? QStringLiteral("（含 %1 个公式）").arg(formulas) : QString(), div0Note + kept);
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
            : why == QStringLiteral("name")
                ? QStringLiteral("公式里的“%1”不是单元格地址，请改用单元格地址，例如 =B2*0.42").arg(value.value(QStringLiteral("name")).toString())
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
    if (code == QStringLiteral("chart_no_data"))
        return QStringLiteral("图表数据区域 %1 中没有有效数值（可能为空或全是公式错误），未插入图表。").arg(value.value(QStringLiteral("range")).toString());
    if (code == "chart_space") return "无法确认图表有足够的空白空间，请调整工作表布局。";
    if (code == QStringLiteral("no_chart")) return QStringLiteral("没能插入图表（数据可能不合适）。");
    if (code == QStringLiteral("not_added")) return QStringLiteral("没能新建工作表。");
    if (code == QStringLiteral("not_renamed")) return QStringLiteral("没能给工作表改名。");
    if (code == QStringLiteral("bad_address")) return QStringLiteral("单元格地址写得不对，或超出了工作表的范围（最后一格是 XFD1048576）。");
    if (code == QStringLiteral("outside_sheet")) return QStringLiteral("内容放不下：会超出工作表的范围（最后一格是 XFD1048576），没有写入。");
    if (code == QStringLiteral("pivot_failed")) return QStringLiteral("没能生成透视表，请检查数据区第一行是不是都有列名。");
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

} // namespace openoffice::editor_commands
