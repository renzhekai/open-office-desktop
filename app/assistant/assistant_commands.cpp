#include <cmath>
#include "assistant_commands.h"
#include "document_style.h"
#include "system_fonts.h"

#include <QHash>
#include <QFileInfo>
#include <QMap>
#include <QSet>
#include <QJsonDocument>
#include <QRegularExpression>

#include <algorithm>

namespace openoffice {
namespace {

const QMap<QString, int> cardLimits{{"value", 10}, {"label", 16}, {"title", 16}, {"tag", 8}, {"detail", 48}};
constexpr int wordChartCategories = 64;
constexpr int wordChartSeries = 8;
constexpr int wordChartLabel = 64;
const QMap<QString, QString> wordChartTypes{{"bar", "柱形图"}, {"barHorizontal", "横向条形图"},
    {"line", "折线图"}, {"pie", "饼图"}, {"doughnut", "圆环图"}};

CommandOutcome failure(const char* code, const QString& message)
{
    return {false, QString::fromLatin1(code), message, {}};
}

const QStringList& documentKinds()
{
    static const QStringList kinds{QStringLiteral("text"), QStringLiteral("spreadsheet"),
                                   QStringLiteral("presentation")};
    return kinds;
}

CommandArgument tableArgument()
{
    return {QStringLiteral("table"), ArgumentType::Integer, true, 0,
            QStringLiteral("表格编号，从 1 开始（document.outline 里的 T 后面的数字）。"), {}, 1, 200};
}

CommandArgument rangeArgument(const QString& name, const QString& what)
{
    return {name, ArgumentType::String, false, 40, QStringLiteral("哪些%1：1、2-4、1,3 或 all（默认 all）。").arg(what)};
}

CommandArgument boolArgument(const QString& name, const QString& what)
{
    const QString desc = what.startsWith(QStringLiteral("取消"))
        ? QStringLiteral("true %1，false 保持当前状态。").arg(what)
        : what.startsWith(QStringLiteral("是否"))
            ? what
            : QStringLiteral("true 设为%1，false 取消%1。").arg(what);
    return {name, ArgumentType::Boolean, false, 0, desc};
}

CommandArgument fontSizeArgument()
{
    return {QStringLiteral("fontSize"), ArgumentType::Number, false, 0,
            QStringLiteral("字号（磅），6 到 72，按 0.5 磅递增（如五号 10.5）。"), {}, 6, 72};
}

CommandArgument lineSpacingPtArgument()
{
    return {QStringLiteral("lineSpacingPt"), ArgumentType::Number, false, 0,
            QStringLiteral("固定行距（磅），6 到 240，如 28 磅；与倍数行距 lineHeight 二选一。"), {}, 6, 240};
}

CommandArgument colorArgument(const QString& name, const QString& what, bool allowNone)
{
    CommandArgument argument{name, ArgumentType::Color, false, 0,
                             QStringLiteral("%1，写成 #RRGGBB，例如 #C00000%2。").arg(what, allowNone ? QStringLiteral("；none 为去掉") : QString())};
    argument.allowNone = allowNone;
    return argument;
}

// One side of a range's lines, drawn in borderColor (black when not given).
CommandArgument edgeArgument(const QString& name, const QString& what)
{
    return {name, ArgumentType::Choice, false, 0, QStringLiteral("%1：thin（细）、medium（中）、thick（粗）或 double（双线）。").arg(what),
            {QStringLiteral("thin"), QStringLiteral("medium"), QStringLiteral("thick"), QStringLiteral("double")}};
}

CommandArgument alignArgument()
{
    return {QStringLiteral("align"), ArgumentType::Choice, false, 0, QStringLiteral("对齐：left、center、right 或 justify。"),
            {QStringLiteral("left"), QStringLiteral("center"), QStringLiteral("right"), QStringLiteral("justify")}};
}

CommandArgument addressArgument(const QString& name, bool required, const QString& description)
{
    return {name, ArgumentType::Address, required, 20, description};
}

CommandArgument sheetArgument()
{
    return {QStringLiteral("sheet"), ArgumentType::String, false, 31, QStringLiteral("哪个工作表（名称）；不给就是当前的工作表。")};
}

CommandArgument headerArgument()
{
    return {QStringLiteral("header"), ArgumentType::Boolean, false, 0,
            QStringLiteral("第一行是不是表头（表头不动）；不给由程序判断。")};
}

// Worksheet names: 1 to 31 characters, none of [ ] : * ? / \, not starting or ending with '.
bool sheetNameValid(const QString& text)
{
    static const QRegularExpression forbidden(QStringLiteral("[\\[\\]:*?/\\\\]"));
    const QString name = text.trimmed();
    return !name.isEmpty() && name.size() <= 31 && !forbidden.match(name).hasMatch()
        && !name.startsWith(QLatin1Char('\'')) && !name.endsWith(QLatin1Char('\''));
}

const QRegularExpression& columnPattern()
{
    static const QRegularExpression pattern(QStringLiteral("^\\$?[A-Za-z]{1,3}(\\$?[0-9]{1,7})?$"));
    return pattern;
}

// A column named by a person or a model: its letter (" C 列", spaced from the Chinese before it)
// or its header ("“销售额”列").
QString columnWords(const QString& given)
{
    QString text = given.trimmed();
    if (!columnPattern().match(text).hasMatch()) return QStringLiteral("“%1”列").arg(text);
    text = text.toUpper().remove(QLatin1Char('$'));
    return QLatin1Char(' ') + text.remove(QRegularExpression(QStringLiteral("[0-9]+$"))) + QStringLiteral(" 列");
}

const QRegularExpression& areasPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "^\\$?[A-Za-z]{1,3}\\$?[0-9]{1,7}(:\\$?[A-Za-z]{1,3}\\$?[0-9]{1,7})?"
        "(\\s*,\\s*\\$?[A-Za-z]{1,3}\\$?[0-9]{1,7}(:\\$?[A-Za-z]{1,3}\\$?[0-9]{1,7})?){0,3}$"));
    return pattern;
}

QList<CommandSpec> buildCatalog()
{
    const CommandArgument position{"position", ArgumentType::Choice, false, 0, "默认在光标处，afterParagraph 需指定段落编号。",
                                   {"cursor", "end", "afterParagraph"}};
    const CommandArgument paragraph{"paragraph", ArgumentType::Integer, false, 0, "插入位置前的段落编号，从 1 开始。", {}, 1, 2147483647};
    using A = CommandArgument;
    const auto packs = slideStyleIds();
    QStringList wordPacks;
    for (const auto& pack : builtinStylePacks()) wordPacks << pack.id;
    const A font{"font", ArgumentType::String, false, 80, "本机安装的字体，支持中文或英文名称。"};
    const A headingFont{"headingFont", ArgumentType::String, false, 80, "本机标题字体，支持中文或英文名称。"};
    const A pageBackground{"pageBackground", ArgumentType::Color, false, 0, "全文页面底色 #RRGGBB"};
    QStringList palettes{"businessBlue", "darkTech", "warmEditorial", "emeraldClean", "custom"};
    for (const auto& id : packs) palettes << slidePaletteId(id);
    QList<CommandSpec> catalog{
        {QStringLiteral("assistant.listCommands"), QStringLiteral("全部命令"),
         QStringLiteral("列出助手可以执行的全部命令及其参数。"), {}, CommandTarget::Host, false, false},
        {QStringLiteral("document.status"), QStringLiteral("文档状态"),
         QStringLiteral("返回当前文档的名称、类型和是否有未保存修改；不返回正文。"), {}, CommandTarget::Host, false, false},
        {QStringLiteral("document.create"), QStringLiteral("新建文档"),
         QStringLiteral("新建一份空白文档。当前文档有未保存修改时，由用户在提示里决定保存、不保存或取消。"),
         {A{QStringLiteral("kind"), ArgumentType::DocumentKind, true, 0,
            QStringLiteral("文档类型：text（文字）、spreadsheet（表格）或 presentation（演示文稿）。")}},
         CommandTarget::Host, false, false},
        {QStringLiteral("document.save"), QStringLiteral("保存"),
         QStringLiteral("保存当前文档；新文档第一次保存时由用户选择位置。"), {}, CommandTarget::Host, true, false},
        {"document.applyStyle", "套用文档风格", "按要求统一现有标题、正文和表格样式，保留文字，可一步撤销。",
         {A{"style", ArgumentType::Choice, true, 0, "内置风格包 ID", wordPacks}, font}, CommandTarget::Host, true, true, "text"},
        {QStringLiteral("text.insert"), QStringLiteral("插入文字"),
         QStringLiteral("把文字插入文档；换行会成为新段落。format 为 markdown 时，# 标题、列表、表格、加粗会变成真正的格式。"
                        "position 为 after 时插在光标所在段落（或选中内容）之后的新段落里，光标在空段落时就插在这里。可用撤销恢复。"),
         {A{QStringLiteral("text"), ArgumentType::String, true, 20000, QStringLiteral("要插入的文字，1 到 20000 个字符。")},
          A{QStringLiteral("format"), ArgumentType::Choice, false, 0,
            QStringLiteral("plain（默认，纯文本）或 markdown（带格式）。"), {QStringLiteral("plain"), QStringLiteral("markdown")}},
          headingFont, colorArgument("primaryColor", "主色", false), colorArgument("accentColor", "强调色", false),
          colorArgument("tintColor", "浅底色", false), colorArgument("textColor", "正文色", false),
          boolArgument("masthead", "是否显示刊头，显式设置优先于风格包。"),
          A{"mastheadLabel", ArgumentType::String, false, 48, "仅开启刊头时使用的右侧标签。"},
          colorArgument("calloutColor", "引用框左侧竖线颜色", false),
          A{"tableStyle", ArgumentType::Choice, false, 0, "表格样式", {"solid", "tint", "line", "clean"}},
          font, fontSizeArgument(),
          A{"lineHeight", ArgumentType::Number, false, 0, "行距倍数", {}, 1, 10}, lineSpacingPtArgument(),
          A{"firstLineIndentChars", ArgumentType::Number, false, 0, "首行缩进字符数", {}, 0, 10},
          A{"style", ArgumentType::Choice, false, 0, "默认 none，不套风格。指定字体优先。", QStringList{"none"} + wordPacks},
          A{"position", ArgumentType::Choice, false, 0, "默认 cursor 光标处，after 段后，end 文末，replaceDocument 替换全文。",
            {"cursor", "after", "end", "replaceDocument"}}, pageBackground},
         CommandTarget::Editor, true, true},
        {"document.addChart", "插入 Word 图表", "根据用户提供的真实数字插入可编辑图表，可一步撤销。缺少数据时不要调用。",
         {A{"type", ArgumentType::Choice, true, 0, "柱形、横条、折线、饼图或圆环图", wordChartTypes.keys()},
          A{"title", ArgumentType::String, true, 200, "图表标题"},
          A{"categories", ArgumentType::Lines, true, wordChartLabel, "非空分类名称数组", {}, 1, wordChartCategories},
          A{"series", ArgumentType::Series, true, 0, "每项含 name 和与分类一一对应的数值数组 values，饼图仅一个系列"},
          A{"style", ArgumentType::Choice, false, 0, "Word 风格包，默认沿用当前稿件", wordPacks},
          A{"colors", ArgumentType::Lines, false, 7, "系列或扇区色，优先于风格包", {}, 1, wordChartCategories},
          A{"position", ArgumentType::Choice, false, 0, "当前段落之后（默认）或文末", {"after", "end"}}},
         CommandTarget::Editor, true, true, "text"},
        {QStringLiteral("selection.getText"), QStringLiteral("读取选中文字"),
         QStringLiteral("返回编辑器中当前选中的文字（最多 20000 个字符）和选中的段落数。"), {A{QStringLiteral("paragraph"), ArgumentType::Integer, false, 0, QStringLiteral("指定顶层段落编号，省略时使用选区。"), {}, 1, 100000}}, CommandTarget::Editor, true, false},
        {QStringLiteral("selection.replace"), QStringLiteral("替换选中文字"),
         QStringLiteral("用新文字替换当前选中的文字，尽量保留原来的字体和段落格式；换行会成为新段落。"
                        "给出 expected（原来选中的文字）时，选区变了就不替换。可用撤销恢复。"),
         {A{QStringLiteral("text"), ArgumentType::String, true, 20000, QStringLiteral("新文字，1 到 20000 个字符。")},
          A{QStringLiteral("expected"), ArgumentType::String, false, 20000, QStringLiteral("原来选中的文字，用来确认选区没有变。")},
          A{QStringLiteral("paragraph"), ArgumentType::Integer, false, 0, QStringLiteral("指定顶层段落编号，省略时使用选区。"), {}, 1, 100000}},
         CommandTarget::Editor, true, true},
        {QStringLiteral("document.getText"), QStringLiteral("读取全文"),
         QStringLiteral("返回整篇文档的文字（最多 40000 个字符）：标题前加 #，表格每行写成 | 单元格 |。不改变选区。"),
         {}, CommandTarget::Editor, true, false},
        {"document.rawParagraphs", "读取正文段落", "逐段读取当前正文，不添加编号或格式标记。",
         {}, CommandTarget::Editor, true, false, "text"},
        {QStringLiteral("document.replaceText"), QStringLiteral("查找替换"),
         QStringLiteral("把文档中所有与 find 完全相同（区分大小写）的文字替换为 replace，返回替换的处数。可用撤销恢复。"),
         {A{QStringLiteral("find"), ArgumentType::String, true, 200, QStringLiteral("要查找的文字，1 到 200 个字符。")},
          A{QStringLiteral("replace"), ArgumentType::String, true, 200, QStringLiteral("替换成的文字，1 到 200 个字符。")}},
         CommandTarget::Editor, true, true},
        {QStringLiteral("document.outline"), QStringLiteral("读取文档结构"),
         QStringLiteral("按顺序列出文档的段落（P1、P2…，带样式名和开头文字）和表格（T1、T2…，行数、列数和第一行），"
                        "并说明光标在哪一段或哪个单元格。修改格式或表格前，先用它找到位置。"),
         {}, CommandTarget::Editor, true, false},
        {QStringLiteral("table.read"), QStringLiteral("读取表格"),
         QStringLiteral("读取第 table 张表格的每个单元格：文字（按 R行C列 编号），以及是否加粗、对齐方式和底色。"),
         {tableArgument()}, CommandTarget::Editor, true, false},
        {QStringLiteral("table.setCell"), QStringLiteral("修改单元格"),
         QStringLiteral("把第 table 张表格第 row 行第 column 列单元格的文字换成 text，保留原来的字体格式。只改这一格，可用撤销恢复。"),
         {tableArgument(), A{QStringLiteral("row"), ArgumentType::Integer, true, 0, QStringLiteral("行号，从 1 开始。"), {}, 1, 500},
          A{QStringLiteral("column"), ArgumentType::Integer, true, 0, QStringLiteral("列号，从 1 开始。"), {}, 1, 100},
          A{QStringLiteral("text"), ArgumentType::String, true, 2000, QStringLiteral("单元格的新文字，1 到 2000 个字符。")}},
         CommandTarget::Editor, true, true},
        {QStringLiteral("format.cells"), QStringLiteral("设置单元格格式"),
         QStringLiteral("给第 table 张表格里 rows 行与 columns 列交叉处的单元格设置格式（加粗、斜体、字号、文字颜色、底色、对齐）。"
                        "rows、columns 写成 1、2-4、1,3 或 all（默认 all）。只给出要改的那几项格式。可用撤销恢复。"),
         {tableArgument(), rangeArgument(QStringLiteral("rows"), QStringLiteral("行")),
          rangeArgument(QStringLiteral("columns"), QStringLiteral("列")), boolArgument(QStringLiteral("bold"), QStringLiteral("加粗")),
          boolArgument(QStringLiteral("italic"), QStringLiteral("斜体")), font, fontSizeArgument(),
          colorArgument(QStringLiteral("color"), QStringLiteral("文字颜色"), false),
          colorArgument(QStringLiteral("fill"), QStringLiteral("单元格底色"), true), alignArgument()},
         CommandTarget::Editor, true, true},
        {"document.cleanup", "智能整理", "清理正文多余空行与段首尾空格。",
         {boolArgument("halfWidth", "全角英文字母与数字转半角")}, CommandTarget::Editor, true, true, "text"},
        {"sheet.combine", "合并工作表", "将表头一致的工作表汇总至新表。", {}, CommandTarget::Editor, true, true, "spreadsheet"},
        {"cells.cleanData", "数据清洗", "清洗当前工作表指定区域或已用区域，可一步撤销。",
         {{"range", ArgumentType::Address, false, 20, "单元格区域"},
          boolArgument("trim", "去除首尾空白"), boolArgument("removeEmptyRows", "删除整行空白的行"),
          boolArgument("numbers", "将文本数字转为数值"),
          {"delimiter", ArgumentType::String, false, 16, "首列分隔符，省略时不分列"}},
         CommandTarget::Editor, true, true, "spreadsheet"},
        {"cells.highlightDuplicates", "标出重复值", "在指定区域或当前数据区标记重复值。",
         {{"range", ArgumentType::Address, false, 20, "单元格区域"}}, CommandTarget::Editor, true, true, "spreadsheet"},
        {"page.setup", "设置页面", "设置各节纸张、方向、页边距、分栏或文档水印，只提供需要修改的项目。",
         {{"paperSize", ArgumentType::Choice, false, 0, "纸张大小", {"A4", "A3", "B5", "Letter"}},
          {"orientation", ArgumentType::Choice, false, 0, "纵向或横向", {"portrait", "landscape"}},
          {"marginTopCm", ArgumentType::Number, false, 0, "上边距（厘米）", {}, 0.5, 10},
          {"marginBottomCm", ArgumentType::Number, false, 0, "下边距（厘米）", {}, 0.5, 10},
          {"marginLeftCm", ArgumentType::Number, false, 0, "左边距（厘米）", {}, 0.5, 10},
          {"marginRightCm", ArgumentType::Number, false, 0, "右边距（厘米）", {}, 0.5, 10},
          {"columns", ArgumentType::Integer, false, 0, "等宽栏数", {}, 1, 3},
          {"columnSpacingCm", ArgumentType::Number, false, 0, "栏间距（厘米），默认约 1.27", {}, 0.2, 5},
          {"watermark", ArgumentType::String, false, 256, "斜向水印文字，none 清除水印。"}, colorArgument("pageBackground", "页面底色，none 清除底色", true)},
         CommandTarget::Editor, true, true},
        {"document.headerFooter", "设置页眉页脚", "设置页眉、页脚、自动页码及首页不同。空字符串清空对应文字。",
         {{"headerText", ArgumentType::String, false, 2000, "页眉文字"},
          {"footerText", ArgumentType::String, false, 2000, "页脚文字"},
          boolArgument("pageNumbers", "页脚自动页码"), boolArgument("differentFirstPage", "首页不同"),
          {"alignment", ArgumentType::Choice, false, 0, "对齐方式", {"left", "center", "right"}}},
         CommandTarget::Editor, true, true},
        {"document.insertBreak", "插入分隔符", "插入分页符、分节符或分栏符。",
         {{"kind", ArgumentType::Choice, true, 0, "分隔符类型", {"page", "section", "column"}}, position, paragraph},
         CommandTarget::Editor, true, true},
        {"document.insertToc", "插入自动目录", "按标题大纲级别生成带链接和页码的自动目录。",
         {{"title", ArgumentType::String, false, 256, "可选目录标题"},
          {"position", ArgumentType::Choice, false, 0, "默认在文档开头", {"start", "cursor"}},
          {"levels", ArgumentType::Integer, false, 0, "包含的标题级数，默认 3", {}, 1, 6}},
         CommandTarget::Editor, true, true},
        {"document.insertRule", "插入水平分割线", "用空段落的下边框插入分割线。",
         {colorArgument("color", "线条颜色，默认 #CBD5E1", false),
          {"widthPt", ArgumentType::Number, false, 0, "线宽（磅），默认 1", {}, 0.5, 6}, position, paragraph},
         CommandTarget::Editor, true, true},
        {"table.style", "设置表格样式", "将文字文档中的表格设为学术三线表、斑马纹、网格或极简样式，也可单独设置底色和列宽。",
         {{"table", ArgumentType::Integer, false, 0, "表格编号，默认 1", {}, 1, 2147483647},
          {"preset", ArgumentType::Choice, false, 0, "样式预设", {"threeLine", "zebra", "grid", "minimal"}},
          colorArgument("headerFill", "表头底色", true), colorArgument("stripeFill", "隔行底色", true),
          colorArgument("borderColor", "边框颜色", false),
          {"columnWidths", ArgumentType::Lines, false, 20, "各列宽度百分比，合计 100。可用字符串数组或逗号分隔。", {}, 0, 100}},
         CommandTarget::Editor, true, true},
        {QStringLiteral("format.paragraphs"), QStringLiteral("设置段落格式"),
         QStringLiteral("给 paragraphs 指定的段落（按 document.outline 的 P 编号，写成 3、2-5 或 1,4）设置格式：加粗、斜体、字号、"
                        "文字颜色、对齐、底纹、边框、缩进、字间距、列表或标题/正文样式。只给出要改的那几项。可用撤销恢复。"),
         {A{QStringLiteral("paragraphs"), ArgumentType::String, true, 40, QStringLiteral("段落编号：all（全文含表格）、3、2-5 或 1,4。")},
          boolArgument("includeTables", "是否同时处理全部表格，all 默认是，指定段落默认否。"),
          boolArgument(QStringLiteral("bold"), QStringLiteral("加粗")), boolArgument(QStringLiteral("italic"), QStringLiteral("斜体")),
          fontSizeArgument(), font,
          A{QStringLiteral("firstLineIndentChars"), ArgumentType::Number, false, 0, QStringLiteral("首行缩进字符数"), {}, 0, 20},
          A{QStringLiteral("lineHeight"), ArgumentType::Number, false, 0, QStringLiteral("行距倍数"), {}, 1, 10},
          lineSpacingPtArgument(),
          A{QStringLiteral("spaceBefore"), ArgumentType::Number, false, 0, QStringLiteral("段前间距（磅）"), {}, 0, 720},
          A{QStringLiteral("spaceAfter"), ArgumentType::Number, false, 0, QStringLiteral("段后间距（磅）"), {}, 0, 720}, colorArgument(QStringLiteral("color"), QStringLiteral("文字颜色"), false), alignArgument(),
          colorArgument("shading", "段落底纹", true), colorArgument("borderColor", "段落边框颜色", false),
          boolArgument("borderTop", "上边框"), boolArgument("borderBottom", "下边框"),
          boolArgument("borderLeft", "左边框"), boolArgument("borderRight", "右边框"),
          {"borderWidthPt", ArgumentType::Number, false, 0, "边框宽度（磅）", {}, 0.5, 6},
          {"leftIndentChars", ArgumentType::Number, false, 0, "左缩进（字符）", {}, 0, 20},
          {"rightIndentChars", ArgumentType::Number, false, 0, "右缩进（字符）", {}, 0, 20},
          {"hangingIndentChars", ArgumentType::Number, false, 0, "悬挂缩进（字符）", {}, 0, 20},
          {"letterSpacingPt", ArgumentType::Number, false, 0, "字间距（磅）", {}, -2, 10},
          {"listLevel", ArgumentType::Integer, false, 0, "列表级别 0 到 3", {}, 0, 3},
          {"listType", ArgumentType::Choice, false, 0, "取消列表、项目符号或编号列表", {"none", "bullet", "numbered", "multilevel"}},
          A{QStringLiteral("style"), ArgumentType::Choice, false, 0, QStringLiteral("段落样式：heading1、heading2、heading3 或 normal（正文）。"),
            {QStringLiteral("heading1"), QStringLiteral("heading2"), QStringLiteral("heading3"), QStringLiteral("normal")}}},
         CommandTarget::Editor, true, true},
        {QStringLiteral("format.text"), QStringLiteral("设置文字格式"),
         QStringLiteral("找到文档里所有与 find 完全相同的文字（最多 100 处），设置加粗、斜体、下划线、字号、颜色或突出显示。可用撤销恢复。"),
         {A{QStringLiteral("find"), ArgumentType::String, true, 200, QStringLiteral("要设置格式的文字，1 到 200 个字符。")},
          boolArgument(QStringLiteral("bold"), QStringLiteral("加粗")), boolArgument(QStringLiteral("italic"), QStringLiteral("斜体")),
          boolArgument(QStringLiteral("underline"), QStringLiteral("下划线")), font, fontSizeArgument(),
          colorArgument(QStringLiteral("color"), QStringLiteral("文字颜色"), false),
          A{QStringLiteral("highlight"), ArgumentType::Choice, false, 0, QStringLiteral("突出显示的颜色，none 为去掉。"),
            {QStringLiteral("yellow"), QStringLiteral("green"), QStringLiteral("cyan"), QStringLiteral("magenta"),
             QStringLiteral("red"), QStringLiteral("blue"), QStringLiteral("lightGray"), QStringLiteral("none")}}},
         CommandTarget::Editor, true, true},
        {QStringLiteral("format.selection"), QStringLiteral("设置选中内容的格式"),
         QStringLiteral("给用户选中的文字设置加粗、斜体、下划线、字号、颜色或突出显示；对齐和样式（标题/正文）用于选中内容所在的段落。可用撤销恢复。"),
         {boolArgument(QStringLiteral("bold"), QStringLiteral("加粗")), boolArgument(QStringLiteral("italic"), QStringLiteral("斜体")),
          boolArgument(QStringLiteral("underline"), QStringLiteral("下划线")), fontSizeArgument(), font,
          A{QStringLiteral("firstLineIndentChars"), ArgumentType::Number, false, 0, QStringLiteral("首行缩进字符数"), {}, 0, 20},
          A{QStringLiteral("lineHeight"), ArgumentType::Number, false, 0, QStringLiteral("行距倍数"), {}, 1, 10},
          lineSpacingPtArgument(),
          A{QStringLiteral("spaceBefore"), ArgumentType::Number, false, 0, QStringLiteral("段前间距（磅）"), {}, 0, 720},
          A{QStringLiteral("spaceAfter"), ArgumentType::Number, false, 0, QStringLiteral("段后间距（磅）"), {}, 0, 720},
          colorArgument(QStringLiteral("color"), QStringLiteral("文字颜色"), false), alignArgument(),
          A{QStringLiteral("highlight"), ArgumentType::Choice, false, 0, QStringLiteral("突出显示的颜色，none 为去掉。"),
            {QStringLiteral("yellow"), QStringLiteral("green"), QStringLiteral("cyan"), QStringLiteral("magenta"),
             QStringLiteral("red"), QStringLiteral("blue"), QStringLiteral("lightGray"), QStringLiteral("none")}},
          A{QStringLiteral("style"), ArgumentType::Choice, false, 0, QStringLiteral("段落样式：heading1、heading2、heading3 或 normal（正文）。"),
            {QStringLiteral("heading1"), QStringLiteral("heading2"), QStringLiteral("heading3"), QStringLiteral("normal")}}},
         CommandTarget::Editor, true, true},
        {QStringLiteral("format.read"), QStringLiteral("读取文字格式"),
         QStringLiteral("找到文档里所有与 find 完全相同的文字，读出前 20 处的格式（加粗、斜体、下划线、字号、颜色、突出显示）。"),
         {A{QStringLiteral("find"), ArgumentType::String, true, 200, QStringLiteral("要读取格式的文字，1 到 200 个字符。")}},
         CommandTarget::Editor, true, false},
        {QStringLiteral("selection.select"), QStringLiteral("选中"),
         QStringLiteral("在编辑器里选中一处内容：find 为第一处相同的文字；paragraph 为第几段；table、row、column 为某个单元格。只给出其中一种。"),
         {A{QStringLiteral("find"), ArgumentType::String, false, 200, QStringLiteral("要选中的文字。")},
          A{QStringLiteral("paragraph"), ArgumentType::Integer, false, 0, QStringLiteral("段落编号（P 后面的数字）。"), {}, 1, 100000},
          A{QStringLiteral("table"), ArgumentType::Integer, false, 0, QStringLiteral("表格编号（T 后面的数字）。"), {}, 1, 200},
          A{QStringLiteral("row"), ArgumentType::Integer, false, 0, QStringLiteral("行号。"), {}, 1, 500},
          A{QStringLiteral("column"), ArgumentType::Integer, false, 0, QStringLiteral("列号。"), {}, 1, 100}},
         CommandTarget::Editor, true, false},
        {"editor.runApi", "执行高级文档脚本",
         "仅在标准命令无法实现复杂版式或元素时，确认后在隔离沙盒内执行 ONLYOFFICE Document Builder 脚本，支持一步撤销。",
         {A{"summary", ArgumentType::String, true, 300, "用通俗简体中文说明会改动什么。"},
          A{"code", ArgumentType::String, true, 8192, "仅使用 Api 和 doc 的同步脚本，循环必须带大括号。"}},
         CommandTarget::Editor, true, true, "any"},
        {QStringLiteral("edit.undo"), QStringLiteral("撤销"),
         QStringLiteral("撤销编辑器中的上一步操作。"), {}, CommandTarget::Editor, true, true, QStringLiteral("any")},
        {QStringLiteral("edit.redo"), QStringLiteral("重做"),
         QStringLiteral("重做上一步被撤销的操作。"), {}, CommandTarget::Editor, true, true, QStringLiteral("any")},
        // Spreadsheets.
        {QStringLiteral("sheet.read"), QStringLiteral("读取工作表"),
         QStringLiteral("读取工作表（sheet 不给就是当前的）：已用范围里每一格的值（公式格同时给出公式），加粗和底色，选中的单元格，"
                        "还有所有工作表的名称、这张表上的图表和筛选。最多 60 行 × 26 列；range 可以只读一部分，例如 A1:F20。改表格前先用它看清楚。"),
         {addressArgument(QStringLiteral("range"), false, QStringLiteral("只读这一部分，例如 A1:F20；不给就读已用范围。")), sheetArgument()},
         CommandTarget::Editor, true, false, QStringLiteral("spreadsheet")},
        {QStringLiteral("cells.set"), QStringLiteral("写入单元格"),
         QStringLiteral("从 start 这一格开始，按行写入 rows：rows 的每一项是一行，每行是这一行从左到右各格的内容。"
                        "以 = 开头的是公式（例如 \"=B2*C2\"、\"=SUM(D2:D9)\"），会自动计算；空字符串表示清空这一格。可用撤销恢复。"),
         {addressArgument(QStringLiteral("start"), true, QStringLiteral("从哪一格开始写，例如 D2。")),
          A{QStringLiteral("rows"), ArgumentType::Grid, true, 1000,
            QStringLiteral("要写的内容，例如 [[\"乘积\"],[\"=A2*B2\"],[\"=A3*B3\"]]；最多 200 行，每格最多 1000 个字符。"), {}, 0, 200},
          sheetArgument()},
         CommandTarget::Editor, true, true, QStringLiteral("spreadsheet")},
        {QStringLiteral("cells.format"), QStringLiteral("设置单元格格式"),
         QStringLiteral("给 range 里的单元格设置格式：加粗、斜体、字体、字号、文字颜色、底色、水平和垂直对齐、数字格式、边框、行高、合并。"
                        "只给出要改的那几项。边框：borders 为 true 每一格四周细线，false 去掉范围里所有的线；"
                        "borderTop 等单独画某一边，和 borders:false 一起给就是先去掉再画，例如只留横线。可用撤销恢复。"),
         {addressArgument(QStringLiteral("range"), true, QStringLiteral("要设置的单元格，例如 A1:D1 或 B2。")),
          boolArgument(QStringLiteral("bold"), QStringLiteral("加粗")), boolArgument(QStringLiteral("italic"), QStringLiteral("斜体")),
          fontSizeArgument(), colorArgument(QStringLiteral("color"), QStringLiteral("文字颜色"), false),
          colorArgument(QStringLiteral("fill"), QStringLiteral("单元格底色"), true),
          A{QStringLiteral("align"), ArgumentType::Choice, false, 0, QStringLiteral("水平对齐：left、center 或 right。"),
            {QStringLiteral("left"), QStringLiteral("center"), QStringLiteral("right")}},
          A{QStringLiteral("numberFormat"), ArgumentType::String, false, 40,
            QStringLiteral("数字格式，例如 0.00（两位小数）、#,##0（千分位）、0%（百分比）、yyyy-mm-dd（日期）。")},
          boolArgument("gridlines", "显示工作表默认网格线"),
          boolArgument(QStringLiteral("borders"), QStringLiteral("细边框（每一格四周）")),
          colorArgument(QStringLiteral("borderColor"), QStringLiteral("边框颜色（和 borders 一起用，默认黑色）"), false),
          boolArgument(QStringLiteral("wrap"), QStringLiteral("自动换行")),
          colorArgument(QStringLiteral("bandFill"), QStringLiteral("隔行底色（范围里第 2、4、6…行填这个颜色）"), false),
          font,
          A{QStringLiteral("verticalAlign"), ArgumentType::Choice, false, 0, QStringLiteral("垂直对齐：top、center 或 bottom。"),
            {QStringLiteral("top"), QStringLiteral("center"), QStringLiteral("bottom")}},
          A{QStringLiteral("rowHeight"), ArgumentType::Integer, false, 0, QStringLiteral("范围里每一行的行高（磅），6 到 400。"), {}, 6, 400},
          A{QStringLiteral("merge"), ArgumentType::Boolean, false, 0,
            QStringLiteral("true 把整个范围合并成一格（除第一格外还有内容时不合并，免得丢内容），false 取消合并。")},
          edgeArgument(QStringLiteral("borderTop"), QStringLiteral("范围上边的线")),
          edgeArgument(QStringLiteral("borderBottom"), QStringLiteral("范围下边的线")),
          edgeArgument(QStringLiteral("borderLeft"), QStringLiteral("范围左边的线")),
          edgeArgument(QStringLiteral("borderRight"), QStringLiteral("范围右边的线")),
          edgeArgument(QStringLiteral("borderInsideH"), QStringLiteral("范围里行与行之间的横线")),
          edgeArgument(QStringLiteral("borderInsideV"), QStringLiteral("范围里列与列之间的竖线")),
          sheetArgument()},
         CommandTarget::Editor, true, true, QStringLiteral("spreadsheet")},
        {QStringLiteral("cells.fit"), QStringLiteral("调整列宽"),
         QStringLiteral("把 range（不给就是已用范围）各列的宽度调整到能放下内容；特别长的列限宽并自动换行。可用撤销恢复。"),
         {addressArgument(QStringLiteral("range"), false, QStringLiteral("哪些列，例如 A1:D20；不给就是已用范围。")), sheetArgument()},
         CommandTarget::Editor, true, true, QStringLiteral("spreadsheet")},
        {QStringLiteral("sheet.printFit"), QStringLiteral("打印缩放"),
         QStringLiteral("打印时把工作表缩小到所有列都排进 pagesWide 页宽（默认 1），往下需要几页就几页；0 为取消缩放（100%）。可用撤销恢复。"),
         {A{QStringLiteral("pagesWide"), ArgumentType::Integer, false, 0, QStringLiteral("横向排成几页宽，1 到 10；0 为取消缩放。不给就是 1。"), {}, 0, 10},
          A{"landscape", ArgumentType::Boolean, false, 0, "横向打印，省略则保留原方向。"},
          sheetArgument()},
         CommandTarget::Editor, true, true, QStringLiteral("spreadsheet")},
        {QStringLiteral("cells.conditionalFormat"), QStringLiteral("条件格式"), QStringLiteral("为单元格区域添加条件格式。"),
         {addressArgument("range", true, "单元格区域"),
          A{"rule", ArgumentType::Choice, true, 0, "条件规则", {"greaterThan", "lessThan", "between", "equal", "notEqual", "greaterOrEqual", "lessOrEqual", "textContains", "top10", "colorScale", "dataBar"}},
          A{"value", ArgumentType::String, false, 100, "条件值"}, A{"value2", ArgumentType::String, false, 100, "第二个条件值"},
          colorArgument("fillColor", "填充颜色", false), colorArgument("textColor", "文字颜色", false), boolArgument("bold", "加粗"),
          boolArgument("wholeRow", "满足条件时整行标色"), A{"column", ArgumentType::Column, false, 40, "整行标色时按哪一列判断，例如 D"},
          sheetArgument()},
         CommandTarget::Editor, true, true, QStringLiteral("spreadsheet")},
        {QStringLiteral("cells.sort"), QStringLiteral("排序"),
         QStringLiteral("把 range（不给就是整张表的已用范围）的行按 by 这一列排序：order 为 asc 从小到大（默认），desc 从大到小。"
                        "表头那一行不动。可用撤销恢复。"),
         {A{QStringLiteral("by"), ArgumentType::Column, false, 40, QStringLiteral("按哪一列排序：列字母或表头名称。")},
          A{"keys", ArgumentType::Lines, false, 40, "排序列和方向，最多五项，例如 [\"C:desc\",\"A:asc\"]。", {}, 0, 5}, boolArgument("hasHeader", "首行为表头"),
          A{QStringLiteral("order"), ArgumentType::Choice, false, 0, QStringLiteral("asc（从小到大，默认）或 desc（从大到小）。"),
            {QStringLiteral("asc"), QStringLiteral("desc")}},
          addressArgument(QStringLiteral("range"), false, QStringLiteral("要排序的范围，例如 A1:D9；不给就是已用范围。")),
          headerArgument(), sheetArgument()},
         CommandTarget::Editor, true, true, QStringLiteral("spreadsheet")},
        {"cells.validate", "设置下拉列表", "在指定范围添加原生数据验证列表，保留已有内容。列表总长含分隔符最多 255 字符。",
         {addressArgument("range", true, "明细范围，例如 G4:G15"),
          A{"list", ArgumentType::Lines, true, 255, "可选项的非空字符串数组，不能包含英文逗号、双引号或换行。", {}, 1, 128},
          sheetArgument()}, CommandTarget::Editor, true, true, "spreadsheet"},
        {QStringLiteral("cells.filter"), QStringLiteral("筛选"),
         QStringLiteral("只给 range 时启用表头筛选按钮。指定 column 时只显示这一列符合要求的行，其余的行隐藏（不删除）。values 是要显示的值；condition 是比较条件，"
                        "例如 >1000、<=60、<>完成；top / bottom 是最大 / 最小的几行。四种只给一种。已有筛选时会叠加在上面。可用撤销恢复。"),
         {A{QStringLiteral("column"), ArgumentType::Column, false, 40, QStringLiteral("按哪一列筛选：列字母（例如 A）或表头上的名字（例如 区域）。")},
          A{QStringLiteral("values"), ArgumentType::Lines, false, 100, QStringLiteral("要显示的值，例如 [\"华东\",\"华南\"]；最多 20 个。"), {}, 0, 20},
          A{QStringLiteral("condition"), ArgumentType::String, false, 60,
            QStringLiteral("比较条件：>、>=、<、<=、=、<> 后面跟数或文字，例如 >1000。")},
          A{QStringLiteral("top"), ArgumentType::Integer, false, 0, QStringLiteral("只显示这一列最大的几行。"), {}, 1, 500},
          A{QStringLiteral("bottom"), ArgumentType::Integer, false, 0, QStringLiteral("只显示这一列最小的几行。"), {}, 1, 500},
          addressArgument(QStringLiteral("range"), false, QStringLiteral("要筛选的范围（含表头），例如 A1:D9；不给就是已用范围。")),
          sheetArgument()},
         CommandTarget::Editor, true, true, QStringLiteral("spreadsheet")},
        {QStringLiteral("cells.clearFilter"), QStringLiteral("取消筛选"),
         QStringLiteral("去掉工作表上的筛选，所有行都显示出来。可用撤销恢复。"),
         {sheetArgument()}, CommandTarget::Editor, true, true, QStringLiteral("spreadsheet")},
        {QStringLiteral("cells.removeDuplicates"), QStringLiteral("删除重复的行"),
         QStringLiteral("删除 range（不给就是已用范围）里重复的行，每组只留第一行；columns 给出时只比较这几列（列字母）。"
                        "表头那一行不动。可用撤销恢复。"),
         {addressArgument(QStringLiteral("range"), false, QStringLiteral("范围，例如 A1:C20；不给就是已用范围。")),
          A{QStringLiteral("columns"), ArgumentType::Lines, false, 40,
            QStringLiteral("只比较这几列（列字母或表头上的名字），例如 [\"A\",\"B\"]；不给就比较整行。"), {}, 0, 10},
          headerArgument(), sheetArgument()},
         CommandTarget::Editor, true, true, QStringLiteral("spreadsheet")},
        {QStringLiteral("chart.add"), QStringLiteral("插入图表"),
         QStringLiteral("用 range 里的数据插一张图表，默认放在数据下方。range 要包括表头那一行和类别那一列，例如 A1:C9；"
                        "不相邻的列用逗号分开，例如 A1:A9,C1:C9。type：column 柱形图（默认）、bar 条形图、line 折线图、pie 饼图、"
                        "doughnut 圆环图、area 面积图、scatter 散点图。可用撤销恢复。"),
         {A{QStringLiteral("range"), ArgumentType::Areas, true, 100, QStringLiteral("数据所在的范围，例如 A1:C9 或 A1:A9,C1:C9。")},
          A{QStringLiteral("type"), ArgumentType::Choice, false, 0, QStringLiteral("图表类型，默认 column。"),
            {QStringLiteral("column"), QStringLiteral("bar"), QStringLiteral("line"), QStringLiteral("pie"), QStringLiteral("doughnut"),
             QStringLiteral("area"), QStringLiteral("scatter")}},
          A{"placement", ArgumentType::Choice, false, 0, "below 放在表格下方（默认），right 放在右侧。", {"below", "right"}},
          A{"style", ArgumentType::Choice, false, 0, "沿用工作表风格，可指定风格包 ID，显式 colors 优先。", wordPacks},
          A{"colors", ArgumentType::Lines, false, 7, "系列或扇区颜色，最多 12 项 #RRGGBB。", {}, 1, 12},
          A{QStringLiteral("title"), ArgumentType::String, false, 100, QStringLiteral("图表标题，最多 100 个字符。")}, sheetArgument()},
         CommandTarget::Editor, true, true, QStringLiteral("spreadsheet")},
        {QStringLiteral("sheet.add"), QStringLiteral("新建工作表"),
         QStringLiteral("新建一个名为 name 的工作表，并切换过去。可用撤销恢复。"),
         {A{QStringLiteral("name"), ArgumentType::String, true, 31, QStringLiteral("新工作表的名称，1 到 31 个字，不能有 [ ] : * ? / \\。")}},
         CommandTarget::Editor, true, true, QStringLiteral("spreadsheet")},
        {QStringLiteral("sheet.rename"), QStringLiteral("工作表改名"),
         QStringLiteral("把工作表 sheet（不给就是当前的）改名为 name。可用撤销恢复。"),
         {A{QStringLiteral("name"), ArgumentType::String, true, 31, QStringLiteral("新名称，1 到 31 个字，不能有 [ ] : * ? / \\。")},
          sheetArgument()},
         CommandTarget::Editor, true, true, QStringLiteral("spreadsheet")},
        {"slides.theme", "演示文稿主题", "切换演示文稿配色，默认商务蓝，可撤销。",
         {A{"palette", ArgumentType::Choice, false, 0, "配色方案。", palettes},
          colorArgument("backgroundColor", "背景色", false), colorArgument("titleColor", "标题色", false),
          colorArgument("bodyColor", "正文色", false), colorArgument("accentColor", "强调色", false),
          A{"fontFamily", ArgumentType::String, false, 80, "字体名称。"}, rangeArgument("slides", "页")}, CommandTarget::Editor, true, true, "presentation"},
        {"slide.insertTable", "幻灯片插入表格", "插入真实表格，每行以竖线或逗号分列，可撤销。",
         {A{"slide", ArgumentType::Integer, false, 0, "页码，默认 1。", {}, 1, 500},
          A{"headers", ArgumentType::Lines, false, 1000, "表头，每项一列。", {}, 0, 50},
          A{"rows", ArgumentType::Lines, true, 4000, "真实数据行，以竖线或逗号分列。", {}, 1, 100},
          A{"xCm", ArgumentType::Number, false, 0, "横坐标，默认 3cm。", {}, 0, 100},
          A{"yCm", ArgumentType::Number, false, 0, "纵坐标，默认 5cm。", {}, 0, 100},
          A{"widthCm", ArgumentType::Number, false, 0, "宽度，默认 27cm。", {}, 0.1, 100},
          A{"heightCm", ArgumentType::Number, false, 0, "高度，默认 9cm。", {}, 0.1, 100}, colorArgument("headerFill", "表头色", false)}, CommandTarget::Editor, true, true, "presentation"},
        {"slide.insertShape", "幻灯片插入形状", "插入可编辑矢量形状，可撤销。",
         {A{"slide", ArgumentType::Integer, false, 0, "页码，默认 1。", {}, 1, 500},
          A{"shapeType", ArgumentType::Choice, true, 0, "形状类型。", {"rect", "roundRect", "ellipse", "arrowRight", "line"}},
          A{"text", ArgumentType::String, false, 2000, "形状内文字。"}, colorArgument("fillColor", "填充色", false),
          colorArgument("strokeColor", "描边色", false), colorArgument("textColor", "文字色", false),
          A{"xCm", ArgumentType::Number, false, 0, "横坐标，默认 3cm。", {}, 0, 100},
          A{"yCm", ArgumentType::Number, false, 0, "纵坐标，默认 5cm。", {}, 0, 100},
          A{"widthCm", ArgumentType::Number, false, 0, "宽度，默认 8cm。", {}, 0.1, 100},
          A{"heightCm", ArgumentType::Number, false, 0, "高度，默认 3cm。", {}, 0.1, 100}}, CommandTarget::Editor, true, true, "presentation"},
        {"slide.styleElement", "幻灯片元素样式", "修改指定页文本或形状，index 为目标中的序号，可撤销。",
         {A{"slide", ArgumentType::Integer, false, 0, "页码，默认 1。", {}, 1, 500},
          A{"target", ArgumentType::Choice, false, 0, "默认 all。", {"title", "body", "all"}},
          A{"index", ArgumentType::Integer, false, 0, "目标中的序号。", {}, 1, 10000},
          A{"fontFamily", ArgumentType::String, false, 80, "字体名称。"},
          A{"fontSizePt", ArgumentType::Number, false, 0, "字号，单位磅。", {}, 6, 144},
          colorArgument("textColor", "文字色", false), colorArgument("fillColor", "填充色", false), boolArgument("bold", "加粗"),
          A{"alignment", ArgumentType::Choice, false, 0, "段落对齐。", {"left", "center", "right"}}}, CommandTarget::Editor, true, true, "presentation"},
        // Presentations.
        {QStringLiteral("slides.read"), QStringLiteral("读取幻灯片"),
         QStringLiteral("按顺序列出每一页幻灯片的标题、副标题和正文各行，以及现在在第几页。"),
         {}, CommandTarget::Editor, true, false, QStringLiteral("presentation")},
        {QStringLiteral("slide.add"), QStringLiteral("加一页幻灯片"),
         QStringLiteral("加一页幻灯片：有 points 时用“标题和内容”版式，标题写 title、正文每个要点一行；只有 subtitle 时用标题页版式。"
                        "默认加在当前页后面，position 为 end 时加在最后。可用撤销恢复。"),
         {A{QStringLiteral("title"), ArgumentType::String, true, 200, QStringLiteral("这一页的标题，1 到 200 个字符。")},
          A{"layout", ArgumentType::Choice, false, 0, "演示版式", {"cover", "agenda", "section", "bullets", "compare", "metrics", "bento", "diagram", "timeline", "table", "chart", "summary", "ending"}},
          A{"style", ArgumentType::Choice, false, 0, "风格包 ID", packs},
          headingFont, A{"bodyFont", ArgumentType::String, false, 80, "本机正文字体。"},
          colorArgument("backgroundColor", "页面背景色", false), colorArgument("primaryColor", "主色", false),
          colorArgument("accentColor", "强调色", false), colorArgument("surfaceColor", "卡片底色", false),
          colorArgument("textColor", "文字颜色", false),
          boolArgument("replaceBlank", "仅替换唯一的空白默认首页"),
          A{"pageLabel", ArgumentType::String, false, 16, "页码与总页数"},
          A{"steps", ArgumentType::Steps, false, 0, "三至四个阶段，含 label、title、detail"},
          A{"headers", ArgumentType::Lines, false, 16, "摘要表列名", {}, 1, 6},
          A{"rows", ArgumentType::Grid, false, 32, "摘要表二维数组，列数与表头一致", {}, 1, 7},
          A{"chartType", ArgumentType::Choice, false, 0, "图表类型", {"bar", "lineNormal", "pie"}},
          A{"categories", ArgumentType::Lines, false, 16, "图表分类标签", {}, 1, 12},
          A{"series", ArgumentType::Series, false, 0, "真实数据系列，含 name 与数值数组 values"},
          A{"eyebrow", ArgumentType::String, false, 48, "眉标或编号"},
          A{"footer", ArgumentType::String, false, 30, "页脚"},
          A{"note", ArgumentType::String, false, 64, "总结、元信息或来源"},
          A{"leftTitle", ArgumentType::String, false, 10, "左栏标题"},
          A{"rightTitle", ArgumentType::String, false, 10, "右栏标题"},
          A{"leftPoints", ArgumentType::Lines, false, 48, "左栏要点", {}, 0, 4},
          A{"rightPoints", ArgumentType::Lines, false, 48, "右栏要点", {}, 0, 4},
          A{"cards", ArgumentType::Cards, false, 0, "最多四张有值的指标卡，或二至四张 bento 卡（title 或 label、tag、detail），无数据留空"},
          A{QStringLiteral("points"), ArgumentType::Lines, false, 300, QStringLiteral("正文的要点，每项一行，最多 12 行。"), {}, 0, 12},
          A{QStringLiteral("subtitle"), ArgumentType::String, false, 300, QStringLiteral("封面或正文页副标题，最多 300 个字符。")},
          A{QStringLiteral("position"), ArgumentType::Choice, false, 0, QStringLiteral("after（默认，当前页后面）或 end（最后）。"),
            {QStringLiteral("after"), QStringLiteral("end")}}},
         CommandTarget::Editor, true, true, QStringLiteral("presentation")},
        {QStringLiteral("slide.setText"), QStringLiteral("修改幻灯片文字"),
         QStringLiteral("把第 slide 页的标题（part 为 title）、副标题（subtitle）或正文（body）换成 text（一段）或 points（每项一行）。只给 text 或 points 其中一个。可用撤销恢复。"),
         {A{QStringLiteral("slide"), ArgumentType::Integer, true, 0, QStringLiteral("第几页，从 1 开始。"), {}, 1, 500},
          A{QStringLiteral("part"), ArgumentType::Choice, true, 0, QStringLiteral("title、subtitle 或 body。"),
            {QStringLiteral("title"), QStringLiteral("subtitle"), QStringLiteral("body")}},
          A{QStringLiteral("text"), ArgumentType::String, false, 2000, QStringLiteral("新的文字（一段）。")},
          A{QStringLiteral("points"), ArgumentType::Lines, false, 300, QStringLiteral("新的各行文字，最多 12 行。"), {}, 0, 12}},
         CommandTarget::Editor, true, true, QStringLiteral("presentation")},
        {"sheet.view", "工作表网格线", "显示或隐藏工作表默认网格线。",
         {A{"gridlines", ArgumentType::Boolean, true, 0, "true 显示网格线，false 隐藏网格线。"},
          A{"style", ArgumentType::Choice, false, 0, "当前工作表的图表风格包", wordPacks}, sheetArgument()},
         CommandTarget::Editor, true, true, "spreadsheet"},
        {QStringLiteral("sheet.freeze"), QStringLiteral("冻结窗格"),
         QStringLiteral("冻结前 rows 行和 cols 列，默认均为 0。全为 0 或 unfreeze 为 true 时取消冻结。"),
         {{QStringLiteral("rows"), ArgumentType::Integer, false, 0, QStringLiteral("冻结前 N 行，0 表示不冻结行。"), {}, 0, 1048575},
          {"cols", ArgumentType::Integer, false, 0, "冻结前 N 列，默认 0。", {}, 0, 16383},
          {QStringLiteral("columns"), ArgumentType::Integer, false, 0, QStringLiteral("兼容旧参数，同 cols。"), {}, 0, 16383},
          sheetArgument(), boolArgument(QStringLiteral("unfreeze"), QStringLiteral("取消冻结"))},
         CommandTarget::Editor, true, true, QStringLiteral("spreadsheet")},
    };
    catalog.append({"document.convertChinese","简繁互转","转换选区或全文，一步撤销",{{"direction",ArgumentType::Choice,true,0,"转换方向",{"traditional","simplified"}}},CommandTarget::Editor,true,true,"text"});
    const A imagePath{"path", ArgumentType::String, true, 32767, "本机图片完整路径，仅支持 PNG/JPEG/BMP/WebP，拒绝 URL 和网络共享"};
    const A width{"widthCm", ArgumentType::Number, false, 0, "图片宽度厘米，默认 12", {}, 0.1, 100};
    catalog.append({"document.insertFootnote", "插入脚注", "在光标或指定段落插入脚注，一步撤销", {{"text",ArgumentType::String,true,20000,"脚注内容"},paragraph},CommandTarget::Editor,true,true,"text"});
    catalog.append({"document.insertEndnote", "插入尾注", "在光标或指定段落插入尾注，一步撤销", {{"text",ArgumentType::String,true,20000,"尾注内容"},paragraph},CommandTarget::Editor,true,true,"text"});
    catalog.append({"document.insertImage", "插入本地图片", "按真实宽高比插入本地图片，一步撤销", {imagePath,width,alignArgument()},CommandTarget::Editor,true,true,"text"});
    catalog.append({"slide.insertImage", "幻灯片插入本地图片", "在指定幻灯片插入本地图片，一步撤销", {imagePath,width,{"slide",ArgumentType::Integer,false,0,"幻灯片编号默认 1",{},1,10000},{"xCm",ArgumentType::Number,false,0,"横坐标厘米",{},0,100},{"yCm",ArgumentType::Number,false,0,"纵坐标厘米",{},0,100},{"heightCm",ArgumentType::Number,false,0,"高度厘米，默认保持宽高比",{},0.1,100}},CommandTarget::Editor,true,true,"presentation"});
    catalog.append({"sheet.pivotSummary", "透视与分组汇总", "只按真实分类生成动态公式或透视表，一步撤销", {{"groupBy",ArgumentType::String,true,200,"分组列名"},{"valueColumn",ArgumentType::String,true,200,"数值列名"},{"agg",ArgumentType::Choice,false,0,"汇总方式默认 sum",{"sum","average","count"}},{"mode",ArgumentType::Choice,false,0,"默认 formula",{"formula","pivot"}},sheetArgument(),{"targetSheet",ArgumentType::String,false,31,"输出工作表名"}},CommandTarget::Editor,true,true,"spreadsheet"});
    for (auto& spec : catalog) {
        spec.readOnly = !spec.changesDocument;
        spec.destructive = false;
        if (spec.name == QStringLiteral("document.create") || spec.name == QStringLiteral("editor.runApi")) {
            spec.readOnly = false;
            spec.destructive = true;
        } else if (spec.name == QStringLiteral("document.save")) {
            spec.readOnly = false;
        }
    }
    return catalog;
}

struct SlashAlias {
    QString command;
    bool takesRest; // the remainder of the line is the command's single argument
};

const QHash<QString, SlashAlias>& slashAliases()
{
    static const QHash<QString, SlashAlias> aliases{
        {QStringLiteral("命令"), {QStringLiteral("assistant.listCommands"), false}},
        {QStringLiteral("帮助"), {QStringLiteral("assistant.listCommands"), false}},
        {QStringLiteral("help"), {QStringLiteral("assistant.listCommands"), false}},
        {QStringLiteral("状态"), {QStringLiteral("document.status"), false}},
        {QStringLiteral("status"), {QStringLiteral("document.status"), false}},
        {QStringLiteral("新建"), {QStringLiteral("document.create"), true}},
        {QStringLiteral("new"), {QStringLiteral("document.create"), true}},
        {QStringLiteral("保存"), {QStringLiteral("document.save"), false}},
        {QStringLiteral("save"), {QStringLiteral("document.save"), false}},
        {QStringLiteral("插入"), {QStringLiteral("text.insert"), true}},
        {QStringLiteral("insert"), {QStringLiteral("text.insert"), true}},
        {QStringLiteral("选中"), {QStringLiteral("selection.getText"), false}},
        {QStringLiteral("全文"), {QStringLiteral("document.getText"), false}},
        {QStringLiteral("read"), {QStringLiteral("document.getText"), false}},
        {QStringLiteral("selection"), {QStringLiteral("selection.getText"), false}},
        {QStringLiteral("撤销"), {QStringLiteral("edit.undo"), false}},
        {QStringLiteral("undo"), {QStringLiteral("edit.undo"), false}},
        {QStringLiteral("重做"), {QStringLiteral("edit.redo"), false}},
        {QStringLiteral("redo"), {QStringLiteral("edit.redo"), false}},
    };
    return aliases;
}

QString kindFromWord(const QString& word)
{
    static const QHash<QString, QString> words{
        {QString(), QStringLiteral("text")},
        {QStringLiteral("文档"), QStringLiteral("text")}, {QStringLiteral("text"), QStringLiteral("text")},
        {QStringLiteral("表格"), QStringLiteral("spreadsheet")}, {QStringLiteral("spreadsheet"), QStringLiteral("spreadsheet")},
        {QStringLiteral("演示"), QStringLiteral("presentation")}, {QStringLiteral("presentation"), QStringLiteral("presentation")},
    };
    return words.value(word.toLower());
}

} // namespace

QList<SlashHint> slashHints()
{
    static const QList<QPair<QString, QString>> usages{
        {QStringLiteral("assistant.listCommands"), QStringLiteral("/命令")},
        {QStringLiteral("document.status"), QStringLiteral("/状态")},
        {QStringLiteral("document.create"), QStringLiteral("/新建 文档")},
        {QStringLiteral("document.save"), QStringLiteral("/保存")},
        {QStringLiteral("text.insert"), QStringLiteral("/插入 文字")},
        {QStringLiteral("selection.getText"), QStringLiteral("/选中")},
        {QStringLiteral("document.getText"), QStringLiteral("/全文")},
        {QStringLiteral("edit.undo"), QStringLiteral("/撤销")},
        {QStringLiteral("edit.redo"), QStringLiteral("/重做")},
    };
    QList<SlashHint> hints;
    for (const auto& [name, usage] : usages) {
        const CommandSpec* spec = findCommand(name);
        if (!spec) continue;
        hints.append({usage.mid(1).section(QLatin1Char(' '), 0, 0), name, usage, spec->description,
                      usage.contains(QLatin1Char(' '))});
    }
    return hints;
}

const QList<CommandSpec>& commandCatalog()
{
    static const QList<CommandSpec> catalog = buildCatalog();
    return catalog;
}

// 只对带凭据的本机客户端开放，不把任意路径读写能力交给模型。
static const QList<CommandSpec>& externalCatalog()
{
    static const auto catalog = [] {
        auto all = commandCatalog();
        const CommandArgument path{"path",ArgumentType::String,true,32767,"本机文件的完整路径"};
        const CommandArgument discard{"discardChanges",ArgumentType::Boolean,false,0,"允许放弃未保存修改，默认 false"};
        for (auto& spec : all) {
            if (spec.name == "document.create") {
                spec.arguments.append(discard);
                spec.description = "新建文档。当前文档未保存时请先保存，或明确指定 discardChanges 放弃修改。";
            }
        }
        all.append({"document.open","打开文档","打开本机文件并等待编辑器就绪",{path,discard},CommandTarget::Host,false,false,"any",false,true});
        all.append({"document.exportPdf","导出 PDF","将当前文档导出到本机 PDF 文件",
                    {path,{"overwrite",ArgumentType::Boolean,false,0,"允许覆盖，默认 false"}},CommandTarget::Host,true,false,"any",false,true});
        all.append({"document.close","关闭文档","关闭当前文档，返回首页",{discard},CommandTarget::Host,true,false,"any",false,true});
        return all;
    }();
    return catalog;
}

const CommandSpec* externalCommand(const QString& name)
{
    for (const auto& spec : externalCatalog()) if (spec.name == name) return &spec;
    return nullptr;
}

const CommandSpec* findCommand(const QString& name)
{
    for (const CommandSpec& spec : commandCatalog())
        if (spec.name == name) return &spec;
    return nullptr;
}

QString sourceName(CommandSource source)
{
    switch (source) {
    case CommandSource::User: return QStringLiteral("user");
    case CommandSource::Assistant: return QStringLiteral("assistant");
    case CommandSource::External: return QStringLiteral("external");
    default: return QStringLiteral("unknown");
    }
}

bool integerArgument(const QJsonValue& value, double minimum, int maximum)
{
    double number = 0;
    if (value.isDouble()) {
        number = value.toDouble();
    } else if (value.isString()) { // small models often quote numbers
        bool ok = false;
        number = value.toString().trimmed().toInt(&ok);
        if (!ok) return false;
    } else {
        return false;
    }
    return number == static_cast<double>(static_cast<qint64>(number)) && number >= minimum && (maximum <= 0 || number <= maximum);
}

bool commandFitsDocument(const CommandSpec& spec, const QString& kind)
{
    if ((spec.target == CommandTarget::Host && spec.name != "document.applyStyle") || spec.documents == QStringLiteral("any")) return true;
    return spec.documents == (kind.isEmpty() ? QStringLiteral("text") : kind);
}

// 严格模式不能把 eval、arguments 和保留字用作形参，另在词法层拒绝。
const QStringList& runApiShadowNames()
{
    static const auto names = QStringLiteral(
        "window document globalThis self top parent frames fetch XMLHttpRequest WebSocket EventSource "
        "navigator location localStorage sessionStorage indexedDB cookie open importScripts Worker SharedWorker "
        "ServiceWorker AscDesktopEditor Asc AscCommon AscCommonWord AscCommonExcel AscCommonSlide AscFormat "
        "chrome process require module exports qt cef postMessage alert confirm prompt ActiveXObject WScript "
        "Function AsyncFunction GeneratorFunction constructor __proto__ prototype setPrototypeOf getPrototypeOf "
        "Reflect Proxy setTimeout setInterval requestAnimationFrame callee __steps __t0 "
        "AscBuilder editor api reply edit Promise queueMicrotask MutationObserver WebAssembly RegExp "
        "Object getOwnPropertyDescriptor getOwnPropertyDescriptors defineProperty defineProperties "
        "__defineGetter__ __defineSetter__ __lookupGetter__ __lookupSetter__").split(' ');
    return names;
}

bool prepareRunApiScript(const QString& code, QString* instrumented, QString* error)
{
    if (error) error->clear();
    const auto reject = [&](const QString& reason) {
        if (error) *error = reason;
        return false;
    };
    if (code.size() > 8192) return reject("脚本不能超过 8192 个字符。");
    static const auto forbidden = [] {
        const auto& names = runApiShadowNames();
        QSet<QString> words(names.begin(), names.end());
        // 禁止用户吞掉守卫异常、异步延后写入，或在事务结束后恢复执行。
        for (const auto* word : {"eval", "arguments", "import", "with", "debugger", "__step",
                                 "try", "catch", "finally", "async", "await", "yield", "this", "class"})
            words.insert(word);
        return words;
    }();
    struct Token {
        QString text;
        qsizetype start;
        qsizetype pair = -1;
        bool literal = false;
    };
    QList<Token> tokens;
    QList<qsizetype> stack;
    const QString opening = "([{", closing = ")]}";
    const auto newline = [](QChar c) {
        return c == '\n' || c == '\r' || c == QChar(0x2028) || c == QChar(0x2029);
    };
    const auto wordChar = [](QChar c) { return c.isLetterOrNumber() || c == '_' || c == '$'; };
    for (qsizetype i = 0; i < code.size();) {
        const qsizetype start = i;
        const auto c = code.at(i++);
        const auto next = i < code.size() ? code.at(i) : QChar();
        if (c.isSpace() || c == QChar(0xfeff)) continue;
        if (c == '/' && next == '/') {
            while (i < code.size() && !newline(code.at(i))) ++i;
            continue;
        }
        if (c == '/' && next == '*') {
            const auto end = code.indexOf("*/", i + 1);
            if (end < 0) return reject("脚本块注释未闭合。");
            i = end + 2;
            continue;
        }
        if (c == '\'' || c == '"' || c == QChar(0x60)) {
            bool closed = false;
            while (i < code.size()) {
                const auto ch = code.at(i++);
                if (ch == c) { closed = true; break; }
                if (c == QChar(0x60) && ch == '$' && i < code.size() && code.at(i) == '{')
                    return reject("不支持模板字符串插值，请使用普通文本。");
                if (ch == '\\' && i < code.size()) {
                    if (code.at(i++) == '\r' && i < code.size() && code.at(i) == '\n') ++i;
                } else if (c != QChar(0x60) && (ch == '\n' || ch == '\r')) break;
            }
            if (!closed) return reject("脚本字符串未闭合。");
            tokens.append({code.mid(start, i - start), start, -1, true});
            continue;
        }
        if (c == '\\') return reject("标识符中不能使用转义字符。");
        if ((c == '<' && QStringView(code).mid(start, 4) == u"<!--")
            || (c == '-' && QStringView(code).mid(start, 3) == u"-->"))
            return reject("脚本不支持 HTML 注释。");
        if (wordChar(c)) {
            while (i < code.size() && wordChar(code.at(i))) ++i;
        } else if (c == '=' && next == '>') {
            ++i;
        } else if (c == '/') {
            // 只接受确定是除法的斜杠，不能把正则内容当作代码或注释。
            static const QStringList prefix{"return", "throw", "case", "void", "typeof", "delete",
                                             "in", "of", "instanceof", "else", "do", "new", "default", "break", "continue"};
            if (tokens.isEmpty() || !wordChar(tokens.last().text.front()) || prefix.contains(tokens.last().text))
                return reject("不支持正则字面量或有歧义的斜杠，请将被除数赋给变量。");
        } else if (c.unicode() > 127 || c.isNull()) {
            return reject("脚本含不支持的代码字符。");
        }
        const QString word = code.mid(start, i - start);
        if (forbidden.contains(word)) return reject(QString("脚本不能使用 %1。").arg(word));
        const auto pos = tokens.size();
        tokens.append({word, start});
        if (opening.contains(c)) stack.append(pos);
        if (closing.contains(c)) {
            if (stack.isEmpty()) return reject("脚本括号不匹配。");
            const auto left = stack.takeLast();
            if (tokens[left].text.front() != opening.at(closing.indexOf(c))) return reject("脚本括号不匹配。");
            tokens[pos].pair = left;
            tokens[left].pair = pos;
        }
    }
    if (!stack.isEmpty()) return reject("脚本括号未闭合。");
    if (tokens.isEmpty()) return reject("脚本不能为空。");

    const auto at = [&](qsizetype i) -> QString {
        return i >= 0 && i < tokens.size() ? tokens.at(i).text : QString();
    };
    QSet<qsizetype> tails;
    QMap<qsizetype, QString> insertions;
    for (qsizetype i = 0; i < tokens.size(); ++i) {
        const auto& token = tokens.at(i);
        const auto& word = token.text;
        if (token.literal && at(i + 1) == ":"
            && (at(i - 1) == "{" || at(i - 1) == ",")) {
            const auto name = word.mid(1, word.size() - 2);
            if (name.contains('\\') || forbidden.contains(name)) return reject("脚本不能使用该属性名。");
        }
        if (word == "[") {
            const auto prev = at(i - 1);
            if ((prev == "{" || prev == ",") && at(token.pair + 1) == ":")
                return reject("不支持计算属性名。");
            const bool access = !prev.isEmpty() && prev != "return" && prev != "throw" && prev != "case"
                && (wordChar(prev.front()) || tokens.at(i - 1).literal || prev == ")" || prev == "]"
                    || prev == "}" || prev == ".");
            const auto& key = tokens.at(i + 1);
            if (key.literal) {
                const auto name = key.text.mid(1, key.text.size() - 2);
                if (forbidden.contains(name) || name.contains("\\u") || name.contains("\\x")
                    || (access && name.contains('\\'))) return reject("脚本不能访问该属性或使用转义属性名。");
            }
            if (access) {
                if (token.pair != i + 2) return reject("下标只支持固定属性或单个数字索引。");
                if (!key.literal) {
                    if (!wordChar(key.text.front())) return reject("请使用数字索引。");
                    if (!key.text.front().isDigit()) {
                        insertions[key.start] = "__step.index(";
                        insertions[tokens.at(token.pair).start] = ")";
                    }
                }
            }
        }
        qsizetype body = -1;
        if (word == "do") {
            body = i + 1;
            if (at(body) == "{") {
                const auto tail = tokens.at(body).pair + 1;
                if (at(tail) != "while" || at(tail + 1) != "(") return reject("do 循环缺少 while 条件。");
                tails.insert(tail);
            }
        } else if (word == "for" || word == "while") {
            if (tails.contains(i)) continue;
            if (at(i + 1) != "(") return reject("循环条件必须使用圆括号。");
            body = tokens.at(i + 1).pair + 1;
        } else if (word == "function") {
            const auto args = i + (at(i + 1) == "(" ? 1 : 2);
            if (at(i + 1) == "*" || at(args) != "(") return reject("请使用普通同步函数。");
            body = tokens.at(args).pair + 1;
            if (at(body) != "{") return reject("函数必须使用大括号 { }。");
        } else if (word == "=>" && at(i + 1) == "{") {
            body = i + 1;
        }
        if (body < 0) continue;
        if (at(body) != "{") return reject("循环必须使用大括号 { }。");
        insertions[tokens.at(body).start + 1] = "__step();";
    }
    if (instrumented) {
        QString output;
        qsizetype start = 0;
        for (auto it = insertions.cbegin(); it != insertions.cend(); ++it) {
            output += QStringView(code).mid(start, it.key() - start);
            output += it.value();
            start = it.key();
        }
        output += QStringView(code).mid(start);
        *instrumented = output;
    }
    return true;
}

static bool strictColor(const QString& command, const QString& field)
{
    return command == "slide.add" || (command == "text.insert" && field != "pageBackground");
}

void normalizeFonts(QJsonObject& args)
{
    for (const auto* field : {"font", "fontFamily", "headingFont", "bodyFont"}) {
        const QLatin1String key(field);
        if (!args.contains(key)) continue;
        const auto font = resolveSystemFont(args.value(key).toString());
        if (font.installed) args[key] = font.canonicalFamily;
    }
}

CommandOutcome validateCommand(const AssistantCommand& command)
{
    const CommandSpec* spec = command.source == CommandSource::External ? externalCommand(command.name) : findCommand(command.name);
    if (!spec) return failure("unknown_command", QStringLiteral("没有名为 %1 的命令。").arg(command.name));
    for (auto it = command.arguments.begin(); it != command.arguments.end(); ++it) {
        const bool known = std::any_of(spec->arguments.begin(), spec->arguments.end(),
                                       [&it](const CommandArgument& argument) { return argument.name == it.key(); });
        if (!known) return failure("unknown_argument", QStringLiteral("命令 %1 没有参数 %2。").arg(spec->name, it.key()));
    }
    for (const CommandArgument& argument : spec->arguments) {
        const QJsonValue value = command.arguments.value(argument.name);
        if (value.isUndefined()) {
            if (argument.required)
                return failure("missing_argument", QStringLiteral("缺少参数 %1。").arg(argument.name));
            continue;
        }
        if (argument.type == ArgumentType::Number) {
            const double v = value.toDouble();
            if (argument.name == "fontSize" && (!value.isDouble() || !qIsFinite(v) || v < 6 || v > 72
                || std::abs(v * 2.0 - std::round(v * 2.0)) >= 1e-6))
                return failure("invalid_argument", "参数 fontSize 需为 6 到 72 之间的数字，按 0.5 磅递增。");
            if (!value.isDouble() || !qIsFinite(value.toDouble())
                || !(value.toDouble() >= argument.minimum && value.toDouble() <= argument.maximum))
                return failure("invalid_argument", QStringLiteral("参数 %1 需为 %2 到 %3 之间的数字。").arg(argument.name).arg(argument.minimum).arg(argument.maximum));
            continue;
        }
        if (argument.type == ArgumentType::Integer) {
            if (!integerArgument(value, argument.minimum, argument.maximum))
                return failure("invalid_argument", QStringLiteral("参数 %1 必须是 %2 到 %3 之间的整数。")
                                                      .arg(argument.name).arg(argument.minimum).arg(argument.maximum));
            continue;
        }
        if (argument.type == ArgumentType::Boolean) {
            if (!value.isBool() && value.toString() != QStringLiteral("true") && value.toString() != QStringLiteral("false"))
                return failure("invalid_argument", QStringLiteral("参数 %1 只能是 true 或 false。").arg(argument.name));
            continue;
        }
        if (argument.type == ArgumentType::Steps || argument.type == ArgumentType::Series) {
            const bool steps = argument.type == ArgumentType::Steps;
            const bool wordChart = command.name == "document.addChart";
            const auto items = value.toArray();
            if (wordChart && (items.isEmpty() || items.size() > wordChartSeries))
                return failure("invalid_argument", QString("Word 图表需要 1 到 %1 个系列。").arg(wordChartSeries));
            if (!wordChart && (items.size() < (steps ? 3 : 1) || items.size() > (steps ? 4 : 3)))
                return failure("invalid_argument", "时间轴需要三到四个阶段，图表需要一到三个系列。");
            for (const auto& item : items) {
                const auto obj = item.toObject();
                if (obj[steps ? "title" : "name"].toString().trimmed().isEmpty())
                    return failure("invalid_argument", "阶段或系列缺少名称。");
                for (auto it = obj.begin(); it != obj.end(); ++it) {
                    if (!steps && it.key() == "values") continue;
                    const int limit = steps ? (it.key() == "label" ? 12 : it.key() == "title" ? 16 : it.key() == "detail" ? 48 : 0)
                                            : (it.key() == "name" ? (wordChart ? wordChartLabel : 16) : 0);
                    if (!limit || !it.value().isString() || it.value().toString().size() > limit)
                        return failure("invalid_argument", "阶段或系列字段无效。");
                }
                if (steps) continue;
                const auto values = obj["values"].toArray();
                if (values.isEmpty() || values.size() != command.arguments["categories"].toArray().size())
                    return failure("invalid_argument", "系列数据必须与分类逐项对应。");
                for (const auto& number : values)
                    if (!number.isDouble() || !qIsFinite(number.toDouble()))
                        return failure("invalid_argument", "图表只接受有效数值。");
            }
            continue;
        }
        if (argument.type == ArgumentType::Cards) {
            const auto layout = command.arguments["layout"].toString();
            const auto cards = value.toArray();
            const bool fourMetrics = layout == "metrics" && cards.size() == 4
                && std::all_of(cards.begin(), cards.end(), [](const QJsonValue& card) {
                    return !card.toObject()["value"].toString().trimmed().isEmpty();
                });
            const int maximum = layout == "bento" || layout == "cover" || fourMetrics ? 4 : 3;
            if (!value.isArray() || value.toArray().size() > maximum)
                return failure("invalid_argument", "卡片数量超出版式限制。");
            for (const auto& item : value.toArray()) {
                const auto card = item.toObject();
                if (!item.isObject()) return failure("invalid_argument", "指标卡必须是对象。");
                for (auto it = card.begin(); it != card.end(); ++it) {
                    const int limit = cardLimits.value(it.key());
                    if (!limit || !it.value().isString() || it.value().toString().size() > limit)
                        return failure("invalid_argument", "指标卡字段或文字长度不符合要求。");
                }
            }
            continue;
        }
        if (argument.name == "columnWidths") {
            const QJsonArray widths = value.isString() ? QJsonArray::fromStringList(value.toString().split(',')) : value.toArray();
            if (widths.isEmpty() || widths.size() > argument.maximum)
                return failure("invalid_argument", "请按列填写宽度百分比。");
            static const QRegularExpression percent(R"(^[0-9]+(?:\.[0-9]+)?$)");
            double total = 0;
            for (const auto& width : widths) {
                const QString part = width.toString().trimmed();
                const double n = part.toDouble();
                if (width.toString().size() > argument.maxLength || !percent.match(part).hasMatch() || !(n > 0 && n <= 100))
                    return failure("invalid_argument", "每列宽度应为大于 0 且不超过 100 的百分比。");
                total += n;
            }
            if (qAbs(total - 100) > 0.010001) return failure("invalid_argument", "各列宽度百分比之和应为 100。");
            continue;
        }
        if (argument.name == "keys" && value.isString()) continue;
        if (argument.type == ArgumentType::Grid || argument.type == ArgumentType::Lines) {
            // Rows of cells, or lines: arrays of texts (numbers are taken as their text).
            const bool grid = argument.type == ArgumentType::Grid;
            const QJsonArray outer = value.toArray();
            if (!value.isArray() || outer.isEmpty() || (argument.maximum > 0 && outer.size() > argument.maximum))
                return failure("invalid_argument", QStringLiteral("参数 %1 要是 1 到 %2 项的数组。").arg(argument.name).arg(argument.maximum));
            for (const QJsonValue& item : outer) {
                const QJsonArray cells = grid ? item.toArray() : QJsonArray{item};
                if ((grid && (!item.isArray() || cells.size() > 50)))
                    return failure("invalid_argument", QStringLiteral("参数 %1 的每一行要是最多 50 格的数组。").arg(argument.name));
                for (const QJsonValue& cell : cells) {
                    if (!cell.isString() && !cell.isDouble() && !cell.isBool())
                        return failure("invalid_argument", QStringLiteral("参数 %1 里的每一项要是文字或数字。").arg(argument.name) + argument.description);
                    if (argument.maxLength > 0 && cell.toVariant().toString().size() > argument.maxLength)
                        return failure("argument_too_long", QStringLiteral("参数 %1 里有一项超过 %2 个字符。").arg(argument.name).arg(argument.maxLength));
                }
            }
            continue;
        }
        if (!value.isString())
            return failure("invalid_argument", QStringLiteral("参数 %1 必须是文字。").arg(argument.name));
        const QString text = value.toString();
        if (argument.type == ArgumentType::Color) {
            static const QRegularExpression hex(QStringLiteral("^#?[0-9A-Fa-f]{6}$"));
            if ((strictColor(command.name, argument.name) && !text.startsWith('#') && text != "none")
                || (!hex.match(text).hasMatch() && !(argument.allowNone && text == QStringLiteral("none"))))
                return failure("invalid_argument", QStringLiteral("参数 %1 要写成 #RRGGBB 形式的颜色%2。")
                                                      .arg(argument.name, argument.allowNone ? QStringLiteral("或 none") : QString()));
            continue;
        }
        if (argument.required && text.isEmpty())
            return failure("invalid_argument", QStringLiteral("参数 %1 不能为空。").arg(argument.name));
        if (argument.maxLength > 0 && text.size() > argument.maxLength)
            return failure("argument_too_long", QStringLiteral("参数 %1 超过 %2 个字符。").arg(argument.name).arg(argument.maxLength));
        static const QRegularExpression address(QStringLiteral("^\\$?[A-Za-z]{1,3}\\$?[0-9]{1,7}(:\\$?[A-Za-z]{1,3}\\$?[0-9]{1,7})?$"));
        if (argument.type == ArgumentType::Address && !address.match(text).hasMatch())
            return failure("invalid_argument", QStringLiteral("参数 %1 要写成单元格地址，例如 D2 或 A1:C10。").arg(argument.name));
        if (argument.type == ArgumentType::Column && (text.trimmed().isEmpty() || text.contains(QLatin1Char('\n'))))
            return failure("invalid_argument", QStringLiteral("参数 %1 要写成列字母（例如 C）或表头上的名字。").arg(argument.name));
        if (argument.type == ArgumentType::Areas && !areasPattern().match(text).hasMatch())
            return failure("invalid_argument", QStringLiteral("参数 %1 要写成单元格范围，例如 A1:C9，不相邻的用逗号分开：A1:A9,C1:C9。").arg(argument.name));
        if ((argument.name == QStringLiteral("sheet") || (argument.name == QStringLiteral("name") && command.name.startsWith(QStringLiteral("sheet."))))
            && !sheetNameValid(text))
            return failure("invalid_argument", QStringLiteral("工作表名称要有 1 到 31 个字，不能有 [ ] : * ? / \\ 这些符号。"));
        if (argument.type == ArgumentType::DocumentKind && !documentKinds().contains(text))
            return failure("invalid_argument", QStringLiteral("文档类型只能是 text、spreadsheet 或 presentation。"));
        if (argument.type == ArgumentType::Choice && !argument.choices.contains(text))
            return failure("invalid_argument", QStringLiteral("参数 %1 只能是 %2。").arg(argument.name, argument.choices.join(QStringLiteral("、"))));
    }
    const auto& args = command.arguments;
    for (const auto* key : {"font", "fontFamily", "headingFont", "bodyFont"}) {
        const auto name = args.value(QLatin1String(key)).toString();
        if (!args.contains(QLatin1String(key))) continue;
        const auto resolved = resolveSystemFont(name);
        if (!resolved.installed) {
            QString message = QString("本机未安装字体“%1”，无法应用。").arg(name);
            if (!resolved.suggestions.isEmpty()) message += "可选相近字体：" + resolved.suggestions.join("、");
            return failure("font_not_installed", message);
        }
    }
    if (command.name == "text.insert" && args.contains("masthead") && !args["masthead"].isBool())
        return failure("invalid_argument", "masthead 必须是布尔值。");
    if (command.name == "slide.add") {
        if (args.contains("replaceBlank") && !args["replaceBlank"].isBool())
            return failure("invalid_argument", "replaceBlank 必须是布尔值。");
        for (const auto key : {"headers", "categories"})
            for (const auto& label : args[key].toArray())
                if (label.toString().trimmed().isEmpty()) return failure("invalid_argument", "分类和列名不能为空。");
        if (args["layout"] == "chart" || args.contains("categories") || args.contains("chartType")) {
            if (args["series"].toArray().isEmpty() || (args["chartType"] == "pie" && args["series"].toArray().size() != 1))
                return failure("invalid_argument", "图表缺少系列，饼图只接受一个系列。");
        }
        if (args["layout"] == "table" || args.contains("headers") || args.contains("rows")) {
            const auto columns = args["headers"].toArray().size();
            if (!columns || args["rows"].toArray().isEmpty()) return failure("invalid_argument", "摘要表需要表头与数据行。");
            for (const auto& row : args["rows"].toArray())
                if (row.toArray().size() != columns) return failure("invalid_argument", "数据行与表头列数不一致。");
        }
        if ((args["layout"] == "timeline" || args["layout"] == "diagram") && !args.contains("steps"))
            return failure("invalid_argument", "时间轴或机理图缺少阶段。");
        if (args["layout"] == "bento") {
            const auto cards = args["cards"].toArray();
            const auto count = cards.isEmpty() ? args["points"].toArray().size() : cards.size();
            if (count < 2 || count > 4) return failure("invalid_argument", "网格需要二至四张卡片或要点。");
            for (const auto& entry : cards) {
                const auto card = entry.toObject();
                if (card["title"].toString().trimmed().isEmpty() && card["label"].toString().trimmed().isEmpty())
                    return failure("invalid_argument", "网格卡片缺少标题。");
            }
        }
    }
    if (command.name == "editor.runApi") {
        if (args["summary"].toString().trimmed().isEmpty()) return failure("invalid_argument", "请填写改动摘要。");
        QString error;
        if (!prepareRunApiScript(args["code"].toString(), nullptr, &error)) return failure("invalid_argument", error);
    }
    if (command.name == "slides.theme" && args.contains("slides")) {
        static const QRegularExpression pages("^(?:all|[1-9][0-9]*(?:-[1-9][0-9]*)?(?:,[1-9][0-9]*(?:-[1-9][0-9]*)?)*)$");
        const auto range = args["slides"].toString();
        if (!pages.match(range).hasMatch()) return failure("invalid_argument", "页码范围无效。");
        if (range != "all") for (const auto& part : range.split(',')) {
            const auto ends = part.split('-');
            if (ends.first().toLongLong() > 500 || ends.last().toLongLong() > 500 || ends.first().toLongLong() > ends.last().toLongLong())
                return failure("invalid_argument", "页码范围应递增且不超过 500。");
        }
    }
    if (command.name == "slide.styleElement") {
        bool any = false;
        for (auto key : {"fontFamily", "fontSizePt", "textColor", "fillColor", "bold", "alignment"}) any = any || args.contains(key);
        if (!any) return failure("missing_argument", "请提供至少一项样式。");
    }
    if (command.name == "slide.insertTable") {
        int columns = 0;
        for (const auto& row : args["rows"].toArray()) {
            const auto text = row.toVariant().toString();
            const int count = int(text.split(QRegularExpression("[|,，]")).size());
            if (text.trimmed().isEmpty() || count > 50 || (columns && count != columns))
                return failure("invalid_argument", "表格须有内容，各行列数须一致且最多 50 列。");
            columns = count;
        }
        if (args.contains("headers") && args["headers"].toArray().size() != columns)
            return failure("invalid_argument", "表头列数须与数据一致。");
    }
    if (command.name == "document.addChart") {
        if (args["title"].toString().trimmed().isEmpty()) return failure("invalid_argument", "图表标题不能为空。");
        for (const auto& label : args["categories"].toArray())
            if (label.toString().trimmed().isEmpty()) return failure("invalid_argument", "分类必须是非空文字。");
        const auto series = args["series"].toArray();
        if (args["type"] == "pie" && series.size() != 1) return failure("invalid_argument", "饼图只接受一个系列。");
        if (args["type"] == "pie" || args["type"] == "doughnut") {
            for (const auto& item : series) {
                bool positive = false;
                for (const auto& v : item.toObject()["values"].toArray()) {
                    if (v.toDouble() < 0) return failure("invalid_argument", "扇区数值不能为负。");
                    positive |= v.toDouble() > 0;
                }
                if (!positive) return failure("invalid_argument", "每组扇区至少需要一个正数。");
            }
        }
    }
    if (command.name == "sheet.freeze" && args.contains("cols") && args.contains("columns")
        && args["cols"].toVariant().toInt() != args["columns"].toVariant().toInt())
        return failure("invalid_argument", "cols 和 columns 指定的列数不一致。");
    if (command.name == "cells.validate") {
        for (QString cell : args["range"].toString().toUpper().remove('$').split(':')) {
            int column = 0, pos = 0;
            while (pos < cell.size() && cell.at(pos).isLetter())
                column = column * 26 + cell.at(pos++).unicode() - 'A' + 1;
            const int row = cell.mid(pos).toInt();
            if (column > 16384 || row < 1 || row > 1048576)
                return failure("invalid_argument", "下拉区域超出工作表范围。");
        }
        static const QRegularExpression unsafe(R"re([,"\x00-\x1f]|^\s*=)re");
        QStringList options;
        for (const auto& item : args["list"].toArray()) {
            const QString option = item.toString();
            if (option.trimmed().isEmpty() || unsafe.match(option).hasMatch())
                return failure("invalid_argument", "下拉选项须为非空文本，不能以等号开头或含英文逗号、双引号或控制字符。");
            options << option;
        }
        if (options.join(',').size() > 255) return failure("argument_too_long", "下拉列表含分隔符最多 255 字符。");
    }
    if (command.name == "chart.add" || command.name == "document.addChart") {
        static const QRegularExpression rgb("^#[0-9A-Fa-f]{6}$");
        for (const auto& color : args["colors"].toArray())
            if (!rgb.match(color.toString()).hasMatch()) return failure("invalid_argument", "图表颜色须为 #RRGGBB。");
    }
    if (command.name == "cells.conditionalFormat") {
        const QString rule = args.value("rule").toString();
        if (rule != "top10" && rule != "colorScale" && rule != "dataBar" && args.value("value").toString().trimmed().isEmpty())
            return failure("missing_argument", "请提供条件值。");
        if (rule == "between" && args.value("value2").toString().trimmed().isEmpty())
            return failure("missing_argument", "请提供第二个条件值。");
        // B-134-3：除色阶和数据条外，必须至少指定 fillColor、textColor 或 bold 之一，避免写入无颜色的空条件格式。
        if (rule != "colorScale" && rule != "dataBar"
            && !args.contains("fillColor") && !args.contains("textColor")
            && !(args.value("bold").toBool() || args.value("bold").toString() == QStringLiteral("true"))) {
            return failure("missing_argument", "请指定要标成什么颜色（fillColor 或 textColor）或加粗（bold）。");
        }
    }
    if (command.name == "cells.sort") {
        if (!args.contains("by") && !args.contains("keys")) return failure("missing_argument", "请指定排序列。 ");
        if (args.contains("keys")) {
            const auto v = args.value("keys");
            const auto list = v.isString() ? v.toString().split(',') : v.toVariant().toStringList();
            static const QRegularExpression keyPattern("^[A-Za-z]{1,3}(?::(?:asc|desc))?$");
            if (list.isEmpty() || list.size() > 5) return failure("invalid_argument", "排序键须为一至五项。 ");
            for (const auto& key : list) if (!keyPattern.match(key.trimmed()).hasMatch()) return failure("invalid_argument", "排序键格式无效，请写成列字母，可以加方向，例如 C:desc,A:asc。");
        }
    }
    if ((command.name == "page.setup" || command.name == "document.headerFooter" || command.name == "table.style")
        && args.size() == int(args.contains("table")))
        return failure("missing_argument", "请指定至少一项要修改的设置。");
    if (command.name == "page.setup" && args.contains("watermark") && args["watermark"].toString().trimmed().isEmpty())
        return failure("invalid_argument", "请提供水印文字，清除水印请使用 none。");
    if ((command.name == "document.insertBreak" || command.name == "document.insertRule")
        && (args["position"] == "afterParagraph") != args.contains("paragraph"))
        return failure("invalid_argument", "afterParagraph 与段落编号必须一起使用。");
    if (command.name == "document.insertImage" || command.name == "slide.insertImage") {
        const QString path=args["path"].toString();
        if(path.startsWith("\\\\")||path.startsWith("//")||path.contains("://")||!QFileInfo(path).isAbsolute()
            || !QStringList{"png","jpg","jpeg","bmp","webp"}.contains(QFileInfo(path).suffix().toLower()))
            return failure("invalid_image_path","请提供本机图片完整路径，拒绝 URL 和网络共享。");
    }
    if ((command.name == "format.paragraphs" || command.name == "format.selection" || command.name == "text.insert")
        && args.contains("lineHeight") && args.contains("lineSpacingPt"))
        return failure("invalid_argument", "倍数行距（lineHeight）与固定行距（lineSpacingPt）不能同时指定，请二选一。");
    if (command.name == "format.paragraphs" && args.contains("firstLineIndentChars") && args.contains("hangingIndentChars"))
        return failure("invalid_argument", "首行缩进与悬挂缩进不能同时指定。");
    // A format command must say which format; selection.select which place (one of them).
    static const QStringList formats{QStringLiteral("bold"), QStringLiteral("italic"), QStringLiteral("underline"),
                                     QStringLiteral("fontSize"), QStringLiteral("color"), QStringLiteral("fill"),
                                     QStringLiteral("font"), QStringLiteral("firstLineIndentChars"), QStringLiteral("lineHeight"),
                                     QStringLiteral("lineSpacingPt"), QStringLiteral("spaceBefore"), QStringLiteral("spaceAfter"),
                                     QStringLiteral("align"), QStringLiteral("highlight"), QStringLiteral("style")};
    if (command.name == "format.paragraphs" && args.size() == 1 + args.contains("includeTables"))
        return failure("missing_argument", "请指定要调整的段落格式。");
    if (command.name.startsWith(QStringLiteral("format.")) && command.name != "format.paragraphs" && command.name != QStringLiteral("format.read")
        && std::none_of(formats.begin(), formats.end(), [&command](const QString& key) { return command.arguments.contains(key); }))
        return failure("missing_argument", QStringLiteral("请指定要调整的格式，例如字体、字号或对齐方式。"));
    static const QStringList cellFormats{QStringLiteral("gridlines"), QStringLiteral("bold"), QStringLiteral("italic"), QStringLiteral("fontSize"),
                                         QStringLiteral("color"), QStringLiteral("fill"), QStringLiteral("align"),
                                         QStringLiteral("numberFormat"), QStringLiteral("borders"), QStringLiteral("wrap"),
                                         QStringLiteral("bandFill"), QStringLiteral("font"), QStringLiteral("verticalAlign"),
                                         QStringLiteral("rowHeight"), QStringLiteral("merge"), QStringLiteral("borderTop"),
                                         QStringLiteral("borderBottom"), QStringLiteral("borderLeft"), QStringLiteral("borderRight"),
                                         QStringLiteral("borderInsideH"), QStringLiteral("borderInsideV")};
    if (command.name == QStringLiteral("cells.format")
        && std::none_of(cellFormats.begin(), cellFormats.end(), [&command](const QString& key) { return command.arguments.contains(key); }))
        return failure("missing_argument", QStringLiteral("没有说要设置哪种格式：至少给出 bold、fill、align、numberFormat、borderTop、rowHeight 等其中一项。"));
    if (command.name == QStringLiteral("slide.setText")
        && command.arguments.contains(QStringLiteral("text")) == command.arguments.contains(QStringLiteral("points")))
        return failure("invalid_argument", QStringLiteral("text 和 points 要给出且只给出其中一个。"));
    if (command.name == QStringLiteral("cells.filter")) {
        const int ways = int(command.arguments.contains(QStringLiteral("values"))) + int(command.arguments.contains(QStringLiteral("condition")))
            + int(command.arguments.contains(QStringLiteral("top"))) + int(command.arguments.contains(QStringLiteral("bottom")));
        const bool buttons = !args.contains("column") && !ways && args.contains("range");
        if (!buttons && (!args.contains("column") || ways != 1)) return failure("invalid_argument", "仅启用筛选请只给 range，否则请给 column 和一种筛选条件。");
        static const QRegularExpression comparison(QStringLiteral("^(>=|<=|<>|>|<|=)\\s*\\S.*$"));
        if (command.arguments.contains(QStringLiteral("condition"))
            && !comparison.match(command.arguments.value(QStringLiteral("condition")).toString().trimmed()).hasMatch())
            return failure("invalid_argument", QStringLiteral("condition 要以 >、>=、<、<=、=、<> 开头，例如 >1000。"));
    }
    if (command.name == QStringLiteral("selection.replace") && command.arguments.contains(QStringLiteral("paragraph"))
        && command.arguments.value(QStringLiteral("expected")).toString().trimmed().isEmpty())
        return {false, QStringLiteral("invalid_argument"), QStringLiteral("替换指定段落需要提供原文。"), {}};
    if (command.name == QStringLiteral("selection.select")) {
        const int ways = int(command.arguments.contains(QStringLiteral("find"))) + int(command.arguments.contains(QStringLiteral("paragraph")))
            + int(command.arguments.contains(QStringLiteral("table")));
        if (ways != 1) return failure("invalid_argument", QStringLiteral("find、paragraph、table 要给出且只给出其中一种。"));
    }
    // Ranges like "2-4", "1,3" or "all".
    static const QRegularExpression span(QStringLiteral("^(all|\\d+(-\\d+)?(,\\d+(-\\d+)?)*)$"));
    for (const char* name : {"rows", "columns", "paragraphs"}) {
        // (cells.set has "rows" too: an array of cells, checked above.)
        const QJsonValue given = command.arguments.value(QLatin1String(name));
        const QString value = given.toString().remove(QLatin1Char(' '));
        if (given.isString() && !span.match(value).hasMatch())
            return failure("invalid_argument", QStringLiteral("参数 %1 要写成 1、2-4、1,3 或 all。").arg(QLatin1String(name)));
    }
    return {true, QStringLiteral("valid"), QString(), {}};
}

QString formatWords(const QJsonObject& arguments)
{
    QStringList words;
    const auto flag = [&arguments, &words](const char* key, const QString& on, const QString& off) {
        const QJsonValue value = arguments.value(QLatin1String(key));
        if (value.isUndefined()) return;
        words << (value.toBool() || value.toString() == QStringLiteral("true") ? on : off);
    };
    flag("bold", QStringLiteral("加粗"), QStringLiteral("取消加粗"));
    flag("italic", QStringLiteral("斜体"), QStringLiteral("取消斜体"));
    flag("underline", QStringLiteral("下划线"), QStringLiteral("去掉下划线"));
    if (arguments.contains(QStringLiteral("font"))) words << QStringLiteral("字体 ") + arguments.value(QStringLiteral("font")).toString().trimmed();
    if (arguments.contains(QStringLiteral("firstLineIndentChars"))) words << QStringLiteral("首行缩进 %1 字符").arg(arguments.value(QStringLiteral("firstLineIndentChars")).toDouble());
    if (arguments.contains(QStringLiteral("lineHeight"))) words << QStringLiteral("%1 倍行距").arg(arguments.value(QStringLiteral("lineHeight")).toDouble());
    if (arguments.contains(QStringLiteral("lineSpacingPt"))) words << QStringLiteral("固定行距 %1 磅").arg(arguments.value(QStringLiteral("lineSpacingPt")).toDouble());
    if (arguments.contains(QStringLiteral("spaceBefore"))) words << QStringLiteral("段前 %1 磅").arg(arguments.value(QStringLiteral("spaceBefore")).toDouble());
    if (arguments.contains(QStringLiteral("spaceAfter"))) words << QStringLiteral("段后 %1 磅").arg(arguments.value(QStringLiteral("spaceAfter")).toDouble());
    if (arguments.contains(QStringLiteral("fontSize")))
        words << QStringLiteral("字号 %1").arg(arguments.value(QStringLiteral("fontSize")).toVariant().toString());
    if (arguments.contains(QStringLiteral("color"))) words << QStringLiteral("文字颜色 ") + arguments.value(QStringLiteral("color")).toString();
    if (arguments.contains(QStringLiteral("fill"))) {
        const QString fill = arguments.value(QStringLiteral("fill")).toString();
        words << (fill == QStringLiteral("none") ? QStringLiteral("去掉底色") : QStringLiteral("底色 ") + fill);
    }
    static const QHash<QString, QString> aligns{{QStringLiteral("left"), QStringLiteral("左对齐")}, {QStringLiteral("center"), QStringLiteral("居中")},
                                                {QStringLiteral("right"), QStringLiteral("右对齐")}, {QStringLiteral("justify"), QStringLiteral("两端对齐")}};
    if (arguments.contains(QStringLiteral("align"))) words << aligns.value(arguments.value(QStringLiteral("align")).toString());
    if (arguments.contains(QStringLiteral("highlight"))) {
        const QString color = arguments.value(QStringLiteral("highlight")).toString();
        words << (color == QStringLiteral("none") ? QStringLiteral("去掉突出显示") : QStringLiteral("突出显示"));
    }
    static const QHash<QString, QString> styles{{QStringLiteral("heading1"), QStringLiteral("一级标题")}, {QStringLiteral("heading2"), QStringLiteral("二级标题")},
                                                {QStringLiteral("heading3"), QStringLiteral("三级标题")}, {QStringLiteral("normal"), QStringLiteral("正文样式")}};
    if (arguments.contains(QStringLiteral("style"))) words << styles.value(arguments.value(QStringLiteral("style")).toString());
    if (arguments.contains(QStringLiteral("numberFormat")))
        words << QStringLiteral("数字格式 ") + arguments.value(QStringLiteral("numberFormat")).toString();
    flag("gridlines", "显示默认网格线", "隐藏默认网格线");
    flag("borders", QStringLiteral("加细边框"), QStringLiteral("去掉边框"));
    static const QList<QPair<QString, QString>> edges{
        {QStringLiteral("borderTop"), QStringLiteral("上边")}, {QStringLiteral("borderBottom"), QStringLiteral("下边")},
        {QStringLiteral("borderLeft"), QStringLiteral("左边")}, {QStringLiteral("borderRight"), QStringLiteral("右边")},
        {QStringLiteral("borderInsideH"), QStringLiteral("内部横线")}, {QStringLiteral("borderInsideV"), QStringLiteral("内部竖线")}};
    static const QHash<QString, QString> weights{{QStringLiteral("thin"), QStringLiteral("细")}, {QStringLiteral("medium"), QStringLiteral("中")},
                                                 {"thick", "粗"}, {"double", "双"}};
    QStringList sides;
    for (const auto& [key, side] : edges) {
        if (!arguments.contains(key)) continue;
        const auto value = arguments.value(key);
        if (weights.contains(value.toString())) sides << side + weights.value(value.toString()) + "线";
        else sides << (value.toVariant().toBool() ? QString() : QString("去掉")) + side + "框";
    }
    if (arguments.contains("paragraphs") && sides.isEmpty()
        && (arguments.contains("borderColor") || arguments.contains("borderWidthPt"))) sides << "四边框";
    if (!sides.isEmpty()) words << sides.join(QStringLiteral("、"));
    if (arguments.contains(QStringLiteral("borderColor")) && !words.isEmpty()
        && (words.last() == QStringLiteral("加细边框") || !sides.isEmpty()))
        words.last() += QStringLiteral("（") + arguments.value(QStringLiteral("borderColor")).toString() + QStringLiteral("）");
    if (arguments.contains("shading"))
        words << (arguments["shading"] == "none" ? QString("清除底纹") : "段落底纹 " + arguments["shading"].toString());
    if (arguments.contains("borderWidthPt")) words << QString("边框宽度 %1 磅").arg(arguments["borderWidthPt"].toDouble());
    if (arguments.contains("leftIndentChars")) words << QString("左缩进 %1 字符").arg(arguments["leftIndentChars"].toDouble());
    if (arguments.contains("rightIndentChars")) words << QString("右缩进 %1 字符").arg(arguments["rightIndentChars"].toDouble());
    if (arguments.contains("hangingIndentChars")) words << QString("悬挂缩进 %1 字符").arg(arguments["hangingIndentChars"].toDouble());
    if (arguments.contains("letterSpacingPt")) words << QString("字间距 %1 磅").arg(arguments["letterSpacingPt"].toDouble());
    if (arguments.contains("listType")) {
        static const QHash<QString, QString> lists{{"bullet", "项目符号"}, {"numbered", "编号列表"}, {"none", "取消列表"}};
        words << lists.value(arguments["listType"].toString());
    }
    flag("wrap", QStringLiteral("自动换行"), QStringLiteral("取消自动换行"));
    if (arguments.contains(QStringLiteral("bandFill")))
        words << QStringLiteral("隔行底色 ") + arguments.value(QStringLiteral("bandFill")).toString();
    static const QHash<QString, QString> vertical{{QStringLiteral("top"), QStringLiteral("靠上")}, {QStringLiteral("center"), QStringLiteral("垂直居中")},
                                                  {QStringLiteral("bottom"), QStringLiteral("靠下")}};
    if (arguments.contains(QStringLiteral("verticalAlign"))) words << vertical.value(arguments.value(QStringLiteral("verticalAlign")).toString());
    if (arguments.contains(QStringLiteral("rowHeight")))
        words << QStringLiteral("行高 %1 磅").arg(arguments.value(QStringLiteral("rowHeight")).toVariant().toString());
    flag("merge", QStringLiteral("合并成一格"), QStringLiteral("取消合并"));
    return words.join(QStringLiteral("、"));
}

QString describeCommand(const AssistantCommand& command)
{
    if (command.name == "document.applyStyle") {
        const auto* pack = findStylePack(command.arguments["style"].toString());
        return QString("统一全文标题、正文和表格风格为“%1”").arg(pack ? pack->name : command.arguments["style"].toString())
            + (command.arguments.contains("font") ? "，字体 " + command.arguments["font"].toString() : QString());
    }
    if (command.name == "document.replaceText")
        return QStringLiteral("将“%1”改为“%2”").arg(command.arguments["find"].toString(), command.arguments["replace"].toString());
    if (command.name == "editor.runApi")
        return command.arguments["summary"].toString() + "\n（将在隔离沙盒内执行，支持一步撤销）";
    if (command.name == QStringLiteral("sheet.freeze")) {
        const auto a = command.arguments;
        const auto unfreeze = a.value(QStringLiteral("unfreeze"));
        if (unfreeze.toBool() || unfreeze.toString() == QStringLiteral("true"))
            return QStringLiteral("取消冻结窗格。");
        const int rows = a.value(QStringLiteral("rows")).toVariant().toInt();
        const int columns = a.value(a.contains("cols") ? "cols" : "columns").toVariant().toInt();
        if (!rows && !columns) return QStringLiteral("取消冻结窗格。");
        return QStringLiteral("冻结前 %1 行、前 %2 列。").arg(rows).arg(columns);
    }


    const QJsonObject& a = command.arguments;
    const auto number = [&a](const char* key) { return a.value(QLatin1String(key)).toVariant().toString(); };
    if (command.name == "document.addChart")
        return QString("在%1插入可编辑%2《%3》（%4 个分类，%5 个系列），可一步撤销。")
            .arg(a["position"] == "end" ? "文末" : "当前段落后", wordChartTypes.value(number("type")), number("title"),
                 QString::number(a["categories"].toArray().size()), QString::number(a["series"].toArray().size()));
    const auto span = [&a](const char* key, const QString& unit) {
        const QString value = a.value(QLatin1String(key)).toString();
        if (value.isEmpty() || value == QStringLiteral("all")) return QStringLiteral("所有") + unit;
        QString shown = value;
        shown.replace(QLatin1Char(','), QStringLiteral("、")).replace(QLatin1Char('-'), QStringLiteral("–"));
        return QStringLiteral("第 %1 %2").arg(shown, unit);
    };
    if (command.name == "page.setup") {
        QStringList changes;
        if (a.contains("paperSize")) changes << number("paperSize");
        if (a.contains("pageBackground")) changes << "页面底色 " + number("pageBackground");
        if (a.contains("orientation")) changes << (a["orientation"] == "landscape" ? "横向" : "纵向");
        if (a.contains("columns")) changes << QString("分为 %1 栏").arg(number("columns"));
        if (a.contains("columnSpacingCm")) changes << "栏间距 " + number("columnSpacingCm") + " 厘米";
        for (const auto& [key, label] : QList<QPair<QString, QString>>{
                 {"marginTopCm", "上"}, {"marginBottomCm", "下"}, {"marginLeftCm", "左"}, {"marginRightCm", "右"}})
            if (a.contains(key)) changes << QString("%1边距 %2 厘米").arg(label).arg(a[key].toDouble());
        if (a.contains("watermark")) changes << (a["watermark"] == "none" ? QString("清除水印") : "斜向水印“" + number("watermark") + "”");
        return "全文页面设置：" + changes.join("、");
    }
    if (command.name == "document.headerFooter") {
        QStringList changes;
        for (const auto& [key, label] : QList<QPair<QString, QString>>{{"headerText", "页眉"}, {"footerText", "页脚"}})
            if (a.contains(key)) changes << (a[key].toString().isEmpty() ? "清空" + label : label + "“" + a[key].toString() + "”");
        if (a.contains("pageNumbers")) changes << (a["pageNumbers"].toVariant().toBool() ? "添加自动页码" : "移除自动页码");
        if (a.contains("differentFirstPage")) changes << (a["differentFirstPage"].toVariant().toBool() ? "首页不同" : "取消首页不同");
        if (a.contains("alignment")) {
            static const QHash<QString, QString> alignments{{"left", "左对齐"}, {"center", "居中"}, {"right", "右对齐"}};
            changes << alignments.value(number("alignment"));
        }
        return changes.join("、");
    }
    if (command.name == "document.insertToc")
        return QString("在%1插入 %2 级自动目录%3").arg(a["position"] == "cursor" ? "光标处" : "文档开头",
            a.contains("levels") ? number("levels") : "3", a["title"].toString().isEmpty() ? QString() : "“" + number("title") + "”");
    if (command.name == "document.insertBreak" || command.name == "document.insertRule") {
        const QString where = a["position"] == "end" ? QString("文末") : a["position"] == "afterParagraph"
            ? QString("第 %1 段后").arg(number("paragraph")) : QString("光标处");
        static const QHash<QString, QString> breaks{{"page", "分页符"}, {"section", "分节符"}, {"column", "分栏符"}};
        if (command.name == "document.insertBreak") return "在" + where + "插入" + breaks.value(number("kind"));
        return QString("在%1插入水平分割线，%2 磅，%3").arg(where).arg(a["widthPt"].toDouble(1)).arg(a["color"].toString("#CBD5E1"));
    }
    if (command.name == "table.style") {
        static const QHash<QString, QString> presets{{"threeLine", "学术三线表"}, {"grid", "网格"}, {"minimal", "极简"}, {"zebra", "斑马纹"}};
        QStringList changes;
        if (a.contains("preset")) changes << presets.value(number("preset"));
        if (a.contains("headerFill")) changes << (a["headerFill"] == "none" ? QString("清除表头底色") : "表头底色 " + number("headerFill"));
        if (a.contains("stripeFill")) changes << (a["stripeFill"] == "none" ? QString("清除隔行底色") : "隔行底色 " + number("stripeFill"));
        if (a.contains("borderColor")) changes << "边框颜色 " + number("borderColor");
        if (a.contains("columnWidths")) {
            const auto widths = a["columnWidths"];
            const auto parts = widths.isArray() ? widths.toVariant().toStringList() : widths.toString().split(',');
            changes << "列宽 " + parts.join("%、") + "%";
        }
        return QString("第 %1 张表格：%2").arg(a.contains("table") ? number("table") : "1", changes.join("、"));
    }
    const QString formats = formatWords(a);
    if (command.name == QStringLiteral("table.setCell")) {
        const QString text = a.value(QStringLiteral("text")).toString();
        return QStringLiteral("把第 %1 张表格第 %2 行第 %3 列改为：%4").arg(number("table"), number("row"), number("column"),
                                                                     text.size() > 200 ? text.left(200) + QStringLiteral("…") : text);
    }
    if (command.name == QStringLiteral("format.cells"))
        return QStringLiteral("第 %1 张表格%2、%3：%4").arg(number("table"), span("rows", QStringLiteral("行")), span("columns", QStringLiteral("列")), formats);
    if (command.name == QStringLiteral("format.paragraphs")) {
        const bool tables = a.contains("includeTables") ? a["includeTables"].toVariant().toBool()
            : a["paragraphs"].toString().trimmed() == "all";
        return QStringLiteral("%1%2：%3").arg(span("paragraphs", QStringLiteral("段")), tables ? "及全部表格" : a.contains("includeTables") ? "（不含表格）" : "", formats);
    }
    if (command.name == QStringLiteral("format.text"))
        return QStringLiteral("文中所有“%1”：%2").arg(a.value(QStringLiteral("find")).toString(), formats);
    if (command.name == QStringLiteral("format.selection")) return QStringLiteral("选中的文字：") + formats;
    // The sheet, when the command is for one other than the one shown.
    const QString onSheet = a.value(QStringLiteral("sheet")).toString().trimmed().isEmpty()
        ? QString() : QStringLiteral("工作表“%1”：").arg(a.value(QStringLiteral("sheet")).toString().trimmed());
    const auto column = [&a](const char* key) { return columnWords(a.value(QLatin1String(key)).toString()); };
    const auto whole = [&a]() {
        const QString range = a.value(QStringLiteral("range")).toString().trimmed().toUpper();
        return range.isEmpty() ? QStringLiteral("整张表") : range + QLatin1Char(' ');
    };
    if (command.name == "cells.validate")
        return onSheet + whole() + "添加下拉选项 " + a["list"].toVariant().toStringList().join("、");
    if (command.name == "sheet.view")
        return onSheet + (a["gridlines"].toVariant().toBool() ? "显示默认网格线。" : "隐藏默认网格线。");
    if (command.name == "cells.conditionalFormat") {
        static const QHash<QString, QString> ruleNames{
            {"greaterThan", "大于"}, {"lessThan", "小于"}, {"between", "介于"}, {"equal", "等于"},
            {"notEqual", "不等于"}, {"greaterOrEqual", "大于等于"}, {"lessOrEqual", "小于等于"},
            {"textContains", "包含文本"}, {"top10", "前 10 项"}, {"colorScale", "色阶"}, {"dataBar", "数据条"}};
        const QString rule = a["rule"].toString();
        const QString ruleLabel = ruleNames.value(rule, rule);
        QString condition = ruleLabel;
        if (rule == "between")
            condition = QStringLiteral("介于 %1 与 %2 之间").arg(a["value"].toString(), a["value2"].toString());
        else if (rule == "top10" && !a["value"].toString().isEmpty())
            condition = QStringLiteral("前 %1 项").arg(a["value"].toString());
        else if (rule != "top10" && rule != "colorScale" && rule != "dataBar" && !a["value"].toString().isEmpty())
            condition = QStringLiteral("%1 %2").arg(ruleLabel, a["value"].toString());
        const auto colorName = [](const QString& hex, bool fill) -> QString {
            const QString h = hex.trimmed().toUpper();
            if (h.size() != 7 || !h.startsWith(QLatin1Char('#'))) return hex;
            bool ok1 = false, ok2 = false, ok3 = false;
            const int r = h.mid(1, 2).toInt(&ok1, 16), g = h.mid(3, 2).toInt(&ok2, 16), b = h.mid(5, 2).toInt(&ok3, 16);
            if (!ok1 || !ok2 || !ok3) return hex;
            const bool light = (r + g + b) > 540;
            const int d = light ? 12 : 40;
            const QString suffix = fill ? QStringLiteral("底") : QStringLiteral("字");
            if (r >= g + d && r >= b + d) return (light ? QStringLiteral("浅红") : QStringLiteral("深红")) + suffix + QStringLiteral(" ") + h;
            if (g >= r + d && g >= b + (light ? 8 : 20)) return (light ? QStringLiteral("浅绿") : QStringLiteral("深绿")) + suffix + QStringLiteral(" ") + h;
            if (b >= r + d && b >= g + (light ? 8 : 15)) return (light ? QStringLiteral("浅蓝") : QStringLiteral("深蓝")) + suffix + QStringLiteral(" ") + h;
            if (r > 180 && g > 140 && b < 120) return (light ? QStringLiteral("浅黄") : QStringLiteral("橙")) + suffix + QStringLiteral(" ") + h;
            return (fill ? QStringLiteral("底色 ") : QStringLiteral("文字色 ")) + h;
        };
        QStringList styleParts;
        if (a.contains("fillColor")) styleParts << colorName(a["fillColor"].toString(), true);
        if (a.contains("textColor")) styleParts << colorName(a["textColor"].toString(), false);
        if (a.value("bold").toBool() || a.value("bold").toString() == QStringLiteral("true")) styleParts << QStringLiteral("加粗");
        if (a.value("wholeRow").toBool() || a.value("wholeRow").toString() == QStringLiteral("true")) {
            const QString col = a.value("column").toString().trimmed();
            styleParts << (col.isEmpty() ? QStringLiteral("整行标色") : QStringLiteral("按 %1 列整行标色").arg(col.toUpper()));
        }
        return onSheet + QStringLiteral("给 %1 添加条件格式：%2%3")
            .arg(a["range"].toString().toUpper(), condition,
                 styleParts.isEmpty() ? QString() : QStringLiteral("（%1）").arg(styleParts.join(QStringLiteral("、"))));
    }
    if (command.name == "cells.sort" && a.contains("keys")) {
        const auto v = a.value("keys");
        const QStringList keys = v.isString() ? v.toString().split(',') : v.toVariant().toStringList();
        QStringList parts;
        for (const QString& key : keys) {
            const auto p = key.trimmed().split(':');
            parts << QStringLiteral("按%1%2").arg(columnWords(p.value(0)), p.value(1) == "desc" ? "降序" : "升序");
        }
        return onSheet + whole() + parts.join("，再") + "排序";
    }
    if (command.name == QStringLiteral("cells.sort"))
        return onSheet + QStringLiteral("%1按%2%3排序（表头不动）").arg(whole(), column("by"),
            a.value(QStringLiteral("order")).toString() == QStringLiteral("desc") ? QStringLiteral("从大到小") : QStringLiteral("从小到大"));
    if (command.name == QStringLiteral("cells.filter")) {
        if (!a.contains("column")) return onSheet + whole() + "启用表头筛选按钮";
        QString which;
        if (a.contains(QStringLiteral("values"))) {
            QStringList values;
            for (const QJsonValue& value : a.value(QStringLiteral("values")).toArray())
                values << QStringLiteral("“%1”").arg(value.toVariant().toString());
            which = QStringLiteral("%1是%2的行").arg(column("column"), values.join(QString()));
        } else if (a.contains(QStringLiteral("top"))) {
            which = QStringLiteral("%1最大的 %2 行").arg(column("column"), number("top"));
        } else if (a.contains(QStringLiteral("bottom"))) {
            which = QStringLiteral("%1最小的 %2 行").arg(column("column"), number("bottom"));
        } else {
            // "=华东" reads as 是“华东”, "<>华东" as 不是“华东”; comparisons with numbers stay as written.
            const QString condition = a.value(QStringLiteral("condition")).toString().trimmed();
            static const QRegularExpression text(QStringLiteral("^(=|<>)\\s*(.+)$"));
            const QRegularExpressionMatch match = text.match(condition);
            bool isNumericFilter = false;
            if (match.hasMatch()) match.captured(2).trimmed().toDouble(&isNumericFilter);
            which = match.hasMatch() && !isNumericFilter
                ? QStringLiteral("%1%2“%3”的行").arg(column("column"), match.captured(1) == QStringLiteral("=") ? QStringLiteral("是") : QStringLiteral("不是"),
                                                     match.captured(2).trimmed())
                : QStringLiteral("%1 %2 的行").arg(column("column"), condition);
        }
        return onSheet + QStringLiteral("筛选：只显示%1（其余的隐藏，不删除）").arg(which);
    }
    if (command.name == QStringLiteral("cells.clearFilter")) return onSheet + QStringLiteral("取消筛选，显示所有行");
    if (command.name == QStringLiteral("cells.removeDuplicates")) {
        QStringList columns;
        for (const QJsonValue& value : a.value(QStringLiteral("columns")).toArray()) columns << columnWords(value.toVariant().toString());
        return onSheet + QStringLiteral("删除%1里重复的行%2（每组留第一行，表头不动）").arg(
            a.value(QStringLiteral("range")).toString().isEmpty() ? QStringLiteral("整张表") : QLatin1Char(' ') + a.value(QStringLiteral("range")).toString().toUpper() + QLatin1Char(' '),
            columns.isEmpty() ? QString() : QStringLiteral("，只比较%1").arg(columns.join(QStringLiteral("、")).replace(QStringLiteral("、 "), QStringLiteral("、"))));
    }
    if (command.name == QStringLiteral("chart.add")) {
        static const QHash<QString, QString> kinds{{QStringLiteral("column"), QStringLiteral("柱形图")}, {QStringLiteral("bar"), QStringLiteral("条形图")},
                                                   {QStringLiteral("line"), QStringLiteral("折线图")}, {QStringLiteral("pie"), QStringLiteral("饼图")},
                                                   {QStringLiteral("doughnut"), QStringLiteral("圆环图")}, {QStringLiteral("area"), QStringLiteral("面积图")},
                                                   {QStringLiteral("scatter"), QStringLiteral("散点图")}};
        QString range = a.value(QStringLiteral("range")).toString().toUpper();
        range.replace(QRegularExpression(QStringLiteral("\\s*,\\s*")), QStringLiteral("、"));
        const QString title = a.value(QStringLiteral("title")).toString().trimmed();
        return onSheet + QStringLiteral("用 %1 的数据插一张%2%3").arg(range, kinds.value(a.value(QStringLiteral("type")).toString(), QStringLiteral("柱形图")),
                                                                  title.isEmpty() ? QString() : QStringLiteral("，标题“%1”").arg(title));
    }
    if (command.name == QStringLiteral("cells.fit")) {
        const QString range = a.value(QStringLiteral("range")).toString().trimmed().toUpper();
        return onSheet + QStringLiteral("把%1的列宽调整到能放下内容").arg(range.isEmpty() ? QStringLiteral("整张表") : QLatin1Char(' ') + range + QLatin1Char(' '));
    }
    if (command.name == QStringLiteral("sheet.printFit")) {
        const int pages = a.contains(QStringLiteral("pagesWide")) ? a.value(QStringLiteral("pagesWide")).toVariant().toInt() : 1;
        return onSheet + (pages == 0 ? QStringLiteral("取消打印缩放（按 100% 打印）")
                                     : QStringLiteral("打印时把所有列缩到 %1 页宽").arg(pages));
    }
    if (command.name == QStringLiteral("sheet.add"))
        return QStringLiteral("新建工作表“%1”").arg(a.value(QStringLiteral("name")).toString().trimmed());
    if (command.name == QStringLiteral("sheet.rename")) {
        const QString from = a.value(QStringLiteral("sheet")).toString().trimmed();
        return QStringLiteral("把%1改名为“%2”").arg(from.isEmpty() ? QStringLiteral("当前工作表") : QStringLiteral("工作表“%1”").arg(from),
                                                    a.value(QStringLiteral("name")).toString().trimmed());
    }
    if (command.name == QStringLiteral("cells.set")) {
        const QJsonArray rows = a.value(QStringLiteral("rows")).toArray();
        int columns = 0;
        int formulas = 0;
        for (const QJsonValue& row : rows) {
            columns = std::max(columns, int(row.toArray().size()));
            for (const QJsonValue& cell : row.toArray()) formulas += cell.toVariant().toString().startsWith(QLatin1Char('=')) ? 1 : 0;
        }
        return onSheet + QStringLiteral("从 %1 开始写入 %2 行 × %3 列%4：").arg(a.value(QStringLiteral("start")).toString().toUpper())
            .arg(rows.size()).arg(columns).arg(formulas ? QStringLiteral("（含 %1 个公式）").arg(formulas) : QString());
    }
    if (command.name == QStringLiteral("cells.format"))
        return onSheet + QStringLiteral("%1：%2").arg(a.value(QStringLiteral("range")).toString().toUpper(), formats);
    if (command.name == QStringLiteral("slide.add")) {
        static const QMap<QString, QString> layouts{{"cover", "封面"}, {"agenda", "汇报目录"}, {"bento", "胶囊网格"}, {"diagram", "机理流程图"}, {"summary", "结论收尾"}, {"timeline", "时间轴"}, {"table", "数据摘要表"}, {"chart", "图表与洞察"}, {"section", "章节过渡"}, {"bullets", "结论要点"}, {"compare", "两栏对比"}, {"metrics", "核心数据三卡"}, {"ending", "收尾页"}};
        if (a.contains("layout") || a.contains("style"))
            return QStringLiteral("新增幻灯片（%1）：%2").arg(layouts.value(a.value("layout").toString("bullets")), a.value("title").toString());
        const int points = int(a.value(QStringLiteral("points")).toArray().size());
        return QStringLiteral("%1加一页幻灯片：标题“%2”%3").arg(
            a.value(QStringLiteral("position")).toString() == QStringLiteral("end") ? QStringLiteral("在最后") : QStringLiteral("在当前页后面"),
            a.value(QStringLiteral("title")).toString(),
            points ? QStringLiteral("，%1 个要点").arg(points) : QString());
    }
    if (command.name == "slides.theme") {
        static const QMap<QString, QString> names{{"businessBlue", "商务蓝"}, {"darkTech", "深色科技风"}, {"warmEditorial", "暖米杂志风"}, {"emeraldClean", "翡翠极简风"}, {"custom", "自定义"}};
        const QString rawRange = a["slides"].toString().trimmed();
        QString scope = QStringLiteral("全部幻灯片");
        if (!rawRange.isEmpty() && rawRange != QStringLiteral("all")) {
            QString shown = rawRange;
            shown.replace(QLatin1Char(','), QStringLiteral("、")).replace(QLatin1Char('-'), QStringLiteral("–"));
            scope = QStringLiteral("第 %1 页").arg(shown);
        }
        QStringList details;
        if (a.contains("palette")) {
            const QString pal = a["palette"].toString();
            const QString label = names.value(pal, slideStyleName(pal));
            details << QStringLiteral("风格 %1").arg(label.isEmpty() ? pal : label);
        }
        if (a.contains("backgroundColor")) details << QStringLiteral("背景色 ") + a["backgroundColor"].toString();
        if (a.contains("titleColor")) details << QStringLiteral("标题色 ") + a["titleColor"].toString();
        if (a.contains("bodyColor")) details << QStringLiteral("正文色 ") + a["bodyColor"].toString();
        if (a.contains("accentColor")) details << QStringLiteral("强调色 ") + a["accentColor"].toString();
        if (a.contains("fontFamily")) details << QStringLiteral("字体 ") + a["fontFamily"].toString();
        if (details.isEmpty()) details << QStringLiteral("风格 商务蓝");
        return QStringLiteral("将%1主题改为%2（可撤销）").arg(scope, details.join(QStringLiteral("、")));
    }
    if (command.name == "slide.insertTable") {
        const int rows = a["rows"].toArray().size() + (a["headers"].toArray().isEmpty() ? 0 : 1);
        return QStringLiteral("在第 %1 页插入 %2 行表格（可撤销）").arg(a["slide"].toInt(1)).arg(rows);
    }
    if (command.name == "slide.insertShape") {
        static const QHash<QString, QString> shapes{{"rect", "矩形"}, {"roundRect", "圆角矩形"}, {"ellipse", "椭圆"}, {"arrowRight", "右箭头"}, {"line", "线条"}};
        const QString label = shapes.value(a["shapeType"].toString(), a["shapeType"].toString());
        const QString text = a["text"].toString().trimmed();
        return QStringLiteral("在第 %1 页插入%2%3（可撤销）")
            .arg(a["slide"].toInt(1))
            .arg(label, text.isEmpty() ? QString() : QStringLiteral("“%1”").arg(text.left(24)));
    }
    if (command.name == "slide.styleElement") {
        static const QHash<QString, QString> targets{{"title", "标题"}, {"body", "正文"}, {"all", "全部元素"}};
        static const QHash<QString, QString> aligns{{"left", "左对齐"}, {"center", "居中"}, {"right", "右对齐"}};
        QStringList details;
        if (a.contains("fontFamily")) details << QStringLiteral("字体 ") + a["fontFamily"].toString();
        if (a.contains("fontSizePt")) details << QStringLiteral("字号 %1 磅").arg(a["fontSizePt"].toDouble());
        if (a.contains("textColor")) details << QStringLiteral("文字色 ") + a["textColor"].toString();
        if (a.contains("fillColor")) details << QStringLiteral("填充色 ") + a["fillColor"].toString();
        if (a.contains("bold")) details << (a["bold"].toVariant().toBool() ? QStringLiteral("加粗") : QStringLiteral("取消加粗"));
        if (a.contains("alignment")) details << aligns.value(a["alignment"].toString());
        return QStringLiteral("调整第 %1 页%2样式：%3（可撤销）")
            .arg(a["slide"].toInt(1))
            .arg(targets.value(a["target"].toString("all"), QStringLiteral("全部元素")),
                 details.join(QStringLiteral("、")));
    }
    if (command.name == QStringLiteral("slide.setText")) {
        static const QHash<QString, QString> parts{{QStringLiteral("title"), QStringLiteral("标题")},
                                                   {QStringLiteral("subtitle"), QStringLiteral("副标题")},
                                                   {QStringLiteral("body"), QStringLiteral("正文")}};
        QString text = a.value(QStringLiteral("text")).toString();
        if (a.contains(QStringLiteral("points"))) {
            QStringList lines;
            for (const QJsonValue& line : a.value(QStringLiteral("points")).toArray()) lines << line.toVariant().toString();
            text = lines.join(QStringLiteral(" / "));
        }
        return QStringLiteral("把第 %1 页的%2改为：%3").arg(number("slide"), parts.value(a.value(QStringLiteral("part")).toString()),
                                                       text.size() > 200 ? text.left(200) + QStringLiteral("…") : text);
    }
    if (command.name == QStringLiteral("edit.undo")) return QStringLiteral("撤销上一步修改。");
    if (command.name == QStringLiteral("edit.redo")) return QStringLiteral("重做刚才撤销的修改。");
    if (command.name == QStringLiteral("document.create")) {
        const QString kind = a.value(QStringLiteral("kind")).toString();
        const QString label = kind == QStringLiteral("spreadsheet") ? QStringLiteral("电子表格")
            : kind == QStringLiteral("presentation") ? QStringLiteral("演示文稿")
            : QStringLiteral("文字文档");
        return QStringLiteral("新建文档（空白%1）。").arg(label);
    }
    if (command.name == QStringLiteral("document.save")) return QStringLiteral("保存当前文档。");
    return {};
}

QJsonArray commandCatalogJson(bool external)
{
    QJsonArray tools;
    for (const CommandSpec& spec : external ? externalCatalog() : commandCatalog()) {
        QJsonObject properties;
        QJsonArray required;
        for (const CommandArgument& argument : spec.arguments) {
            QJsonObject property{{QStringLiteral("type"), QStringLiteral("string")},
                                 {QStringLiteral("description"), argument.description}};
            if (argument.type == ArgumentType::Integer || argument.type == ArgumentType::Number) {
                property.insert(QStringLiteral("type"), argument.type == ArgumentType::Number ? QStringLiteral("number") : QStringLiteral("integer"));
                property.insert(QStringLiteral("minimum"), argument.minimum);
                if (argument.name == "fontSize") property["multipleOf"] = 0.5;
                if (argument.maximum > 0) property.insert(QStringLiteral("maximum"), argument.maximum);
            }
            if (argument.type == ArgumentType::Boolean) property.insert(QStringLiteral("type"), QStringLiteral("boolean"));
            if (argument.type == ArgumentType::Steps || argument.type == ArgumentType::Series) {
                const bool steps = argument.type == ArgumentType::Steps;
                const bool wordChart = spec.name == "document.addChart";
                const auto line = [](int length) { return QJsonObject{{"type", "string"}, {"maxLength", length}}; };
                const QJsonObject values{{"type", "array"}, {"minItems", 1}, {"maxItems", wordChart ? wordChartCategories : 12},
                                         {"items", QJsonObject{{"type", "number"}}}};
                const QJsonObject fields = steps ? QJsonObject{{"title", line(16)}, {"label", line(12)}, {"detail", line(48)}}
                                                 : QJsonObject{{"name", line(wordChart ? wordChartLabel : 16)}, {"values", values}};
                property["type"] = "array";
                property["minItems"] = steps ? 3 : 1;
                property["maxItems"] = steps ? 4 : wordChart ? wordChartSeries : 3;
                property["items"] = QJsonObject{{"type", "object"}, {"properties", fields}, {"additionalProperties", false},
                    {"required", steps ? QJsonArray{"title"} : QJsonArray{"name", "values"}}};
            }
            if (argument.type == ArgumentType::Cards) {
                QJsonObject fields;
                for (auto it = cardLimits.cbegin(); it != cardLimits.cend(); ++it)
                    fields.insert(it.key(), QJsonObject{{"type", "string"}, {"maxLength", it.value()}});
                property.insert("type", "array");
                property.insert("maxItems", 4);
                property.insert("items", QJsonObject{{"type", "object"}, {"properties", fields}, {"additionalProperties", false}});
            }
            if (argument.type == ArgumentType::Grid) {
                property.insert(QStringLiteral("type"), QStringLiteral("array"));
                property.insert(QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                                                     {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}}});
                property.insert(QStringLiteral("maxItems"), argument.maximum);
            }
            if (argument.type == ArgumentType::Lines) {
                if (spec.name == "document.addChart" || spec.name == "cells.validate") property["minItems"] = 1;
                property.insert(QStringLiteral("type"), QStringLiteral("array"));
                property.insert(QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                                                     {QStringLiteral("maxLength"), argument.maxLength}});
                property.insert(QStringLiteral("maxItems"), argument.maximum);
            }
            if (argument.name == "colors") {
                property["minItems"] = 1;
                property["items"] = QJsonObject{{"type", "string"}, {"pattern", "^#[0-9A-Fa-f]{6}$"}};
            }
            if (argument.name == "columnWidths") {
                const QJsonObject arraySchema = property;
                property = {{"description", argument.description}, {"oneOf", QJsonArray{arraySchema, QJsonObject{{"type", "string"}}}}};
            }
            if (argument.type == ArgumentType::Areas) property.insert(QStringLiteral("pattern"), areasPattern().pattern());
            if (argument.type == ArgumentType::Color)
                property.insert(QStringLiteral("pattern"), strictColor(spec.name, argument.name) ? QStringLiteral("^#[0-9A-Fa-f]{6}$") : argument.allowNone ? QStringLiteral("^(#?[0-9A-Fa-f]{6}|none)$")
                                                                              : QStringLiteral("^#?[0-9A-Fa-f]{6}$"));
            if (argument.type == ArgumentType::DocumentKind)
                property.insert(QStringLiteral("enum"), QJsonArray::fromStringList(documentKinds()));
            if (argument.type == ArgumentType::Choice)
                property.insert(QStringLiteral("enum"), QJsonArray::fromStringList(argument.choices));
            if (argument.maxLength > 0 && argument.type != ArgumentType::Grid && argument.type != ArgumentType::Lines)
                property.insert(QStringLiteral("maxLength"), argument.maxLength);
            if (argument.required) {
                if (argument.type == ArgumentType::String) property.insert(QStringLiteral("minLength"), 1);
                required.append(argument.name);
            }
            properties.insert(argument.name, property);
        }
        QJsonObject schema{{"type", "object"}, {"properties", properties}, {"required", required}, {"additionalProperties", false}};
        if (external && spec.name == "cells.validate")
            schema["examples"] = QJsonArray{QJsonObject{{"range", "G4:G15"}, {"list", QJsonArray{"已上线", "开发中", "排期中"}}}};
        if (external && spec.name == "cells.filter")
            schema["examples"] = QJsonArray{QJsonObject{{"range", "A3:G15"}}};
        if (external && spec.name == "document.addChart") {
            // CLI 的通用 example 只能填标量。给外部调用者提供可以直接执行的结构化示例，
            // 分类和计数取自当前内置风格包，不把业务数据样例注入模型上下文。
            QMap<QString, int> headers;
            for (const auto& pack : builtinStylePacks()) ++headers[pack.tableHeader];
            QJsonArray categories, counts;
            for (auto it = headers.cbegin(); it != headers.cend(); ++it) {
                categories.append(it.key());
                counts.append(it.value());
            }
            if (!categories.isEmpty())
                schema["examples"] = QJsonArray{QJsonObject{
                    {"type", "bar"}, {"title", "内置 Word 风格包的表头样式分布"}, {"categories", categories},
                    {"series", QJsonArray{QJsonObject{{"name", "风格包数量"}, {"values", counts}}}}}};
        }
        tools.append(QJsonObject{
            {QStringLiteral("name"), spec.name},
            {QStringLiteral("title"), spec.title},
            {QStringLiteral("description"), spec.description},
            {QStringLiteral("inputSchema"), schema},
            {QStringLiteral("annotations"), QJsonObject{
                {QStringLiteral("readOnlyHint"), spec.readOnly},
                {QStringLiteral("destructiveHint"), spec.destructive},
            }},
        });
    }
    return tools;
}

std::optional<AssistantCommand> parseSlashCommand(const QString& text, QString* error)
{
    if (error) error->clear();
    const QString trimmed = text.trimmed();
    if (!trimmed.startsWith(QLatin1Char('/')) && !trimmed.startsWith(QChar(0xFF0F))) // also full-width ／
        return std::nullopt;
    const QString body = trimmed.mid(1);
    const int split = body.indexOf(QRegularExpression(QStringLiteral("\\s")));
    const QString word = (split < 0 ? body : body.left(split)).toLower();
    // The argument keeps its inner spacing and line breaks; only the separator goes.
    const QString rest = split < 0 ? QString() : body.mid(split + 1).trimmed();
    const auto alias = slashAliases().constFind(word);
    if (alias == slashAliases().constEnd()) {
        if (error) *error = QStringLiteral("不认识指令 /%1。输入 /命令 查看全部指令。").arg(word);
        return std::nullopt;
    }
    AssistantCommand command{alias->command, {}, CommandSource::User};
    if (alias->command == QStringLiteral("document.create")) {
        const QString kind = kindFromWord(rest);
        if (kind.isEmpty()) {
            if (error) *error = QStringLiteral("只能新建 文档、表格 或 演示。");
            return std::nullopt;
        }
        command.arguments.insert(QStringLiteral("kind"), kind);
    } else if (alias->takesRest) {
        if (rest.isEmpty()) {
            if (error) *error = QStringLiteral("请在 /%1 后面写上要插入的文字。").arg(word);
            return std::nullopt;
        }
        command.arguments.insert(QStringLiteral("text"), rest);
    } else if (!rest.isEmpty()) {
        if (error) *error = QStringLiteral("/%1 不需要参数。").arg(word);
        return std::nullopt;
    }
    return command;
}

} // namespace openoffice
