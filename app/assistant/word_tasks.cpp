// Word documents: formats asked for in plain words, page layout and whole-document styles.
#include "task_helpers.h"
#include "chinese_guard.h"
#include "document_style.h"
#include "system_fonts.h"

#include <QHash>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace openoffice {

Diagnosis diagnoseDocument(const QString& text, const QJsonObject& outline, bool truncated)
{
    Diagnosis result;
    int chars = 0, longCount = 0, paragraphs = 0, fontCount = 0, spacingCount = 0;
    for (const auto ch : text) if (ch.isLetterOrNumber()) ++chars;
    QSet<QString> headings, fonts;
    QSet<QByteArray> spacings;
    static const QRegularExpression heading(R"(^(?:Heading|标题)\s*(\d+))", QRegularExpression::CaseInsensitiveOption);
    for (const auto& item : outline["blocks"].toArray()) {
        const auto block = item.toObject();
        if (!block["id"].toString().startsWith('P') || block["text"].toString().trimmed().isEmpty()) continue;
        const auto level = heading.match(block["style"].toString());
        if (level.hasMatch()) headings.insert(level.captured(1));
        if (block["length"].toInt() > 300) ++longCount;
        ++paragraphs;
        if (!block["font"].toString().isEmpty()) { ++fontCount; fonts.insert(block["font"].toString()); }
        if (block["spacing"].isArray()) {
            ++spacingCount;
            spacings.insert(QJsonDocument(block["spacing"].toArray()).toJson(QJsonDocument::Compact));
        }
    }
    QStringList report;
    if (truncated || outline["truncated"].toBool()) report << "读取范围有限，以下仅统计已读内容。";
    report << QString("正文 %1 字（汉字、字母和数字）").arg(chars);
    if (!outline.contains("blocks")) report << "未读取到段落结构和格式。";
    else {
        const auto uniform = [paragraphs](int known, qsizetype types) -> QString {
            if (types > 1) return "不统一";
            return known && known == paragraphs ? "统一" : "信息不足";
        };
        report << QString("%1 个非空段落，%2，超过 300 字符的段落 %3 个。").arg(paragraphs)
            .arg(headings.isEmpty() ? QString("未检出分级标题") : QString("检出 %1 种标题层级").arg(headings.size())).arg(longCount);
        report << "段前后间距" + uniform(spacingCount, spacings.size()) + "，字体" + uniform(fontCount, fonts.size()) + "。";
    }
    int typos = 0, commas = 0, repeats = 0;
    QMap<QString, int> counts;
    for (const auto& hit : chineseGuard(text)) {
        auto fix = hit.fix;
        if (fix.reason == "疑似重复助词") { ++repeats; continue; }
        if (fix.original == ",") {
            ++commas;
            fix.original = text.mid(hit.offset - 1, 3);
            fix.corrected = QString(fix.original).replace(',', QChar(0xff0c));
        } else ++typos;
        ++counts[fix.original];
        result.replacements.insert(fix.original, fix.corrected);
    }
    // 编辑器按词全文替换。存在同词受保护位置或截断时不自动处理。
    for (const auto& key : counts.keys()) {
        if (truncated || text.count(key) != counts[key]) result.replacements.remove(key);
        else result.safeCount += counts[key];
    }
    report << QString("规则实查：固定错字 %1 处，标点 %2 处。").arg(typos).arg(commas);
    if (repeats) report << QString("另有疑似重复助词 %1 处，需人工核对。").arg(repeats);
    result.description = report.join('\n');
    return result;
}

QList<OutlineParagraph> outlineParagraphs(const QJsonArray& blocks)
{
    QList<OutlineParagraph> paragraphs;
    for (const QJsonValue& value : blocks) {
        const QJsonObject block = value.toObject();
        const QString id = block.value(QStringLiteral("id")).toString();
        if (!id.startsWith(QLatin1Char('P'))) continue;
        paragraphs.append({id.mid(1).toInt(), block.value(QStringLiteral("text")).toString(), block.value(QStringLiteral("style")).toString(),
                           block.value(QStringLiteral("bold")).toBool(), block.value(QStringLiteral("italic")).toBool(),
                           block.value(QStringLiteral("align")).toString(), block.value(QStringLiteral("size")).toDouble(),
                           block.value(QStringLiteral("color")).toString()});
    }
    return paragraphs;
}

namespace {

// The formats a clause about a document asks for. A color is the text's, unless the
// clause says background or highlight (paragraphs have no fill: that is a highlight).
QList<ClauseFormat> documentClauseFormats(const QString& clause, bool* unclear)
{
    QList<ClauseFormat> formats;
    if (phrase("取消加粗|去掉加粗|不要加粗|不加粗|\\bunbold|\\bnot bold").match(clause).hasMatch())
        formats.append({QStringLiteral("bold"), false, QStringLiteral("取消加粗")});
    else if (phrase("加粗|粗体|\\bbold").match(clause).hasMatch())
        formats.append({QStringLiteral("bold"), true, QStringLiteral("加粗")});
    if (phrase("取消斜体|去掉斜体").match(clause).hasMatch())
        formats.append({QStringLiteral("italic"), false, QStringLiteral("取消斜体")});
    else if (phrase("斜体|倾斜|\\bitalics?\\b").match(clause).hasMatch())
        formats.append({QStringLiteral("italic"), true, QStringLiteral("斜体")});
    if (phrase("取消下划线|去掉下划线").match(clause).hasMatch())
        formats.append({QStringLiteral("underline"), false, QStringLiteral("去掉下划线")});
    else if (phrase("下划线|\\bunderline").match(clause).hasMatch())
        formats.append({QStringLiteral("underline"), true, QStringLiteral("下划线")});
    if (phrase("居中|中间对齐|\\bcent(er|re)(ed)?\\b").match(clause).hasMatch())
        formats.append({QStringLiteral("align"), QStringLiteral("center"), QStringLiteral("居中")});
    else if (phrase("右对齐|靠右|right[- ]align|align(ed)? (to the )?right").match(clause).hasMatch())
        formats.append({QStringLiteral("align"), QStringLiteral("right"), QStringLiteral("右对齐")});
    else if (phrase("左对齐|靠左|left[- ]align|align(ed)? (to the )?left").match(clause).hasMatch())
        formats.append({QStringLiteral("align"), QStringLiteral("left"), QStringLiteral("左对齐")});
    else if (phrase("两端对齐|\\bjustif").match(clause).hasMatch())
        formats.append({QStringLiteral("align"), QStringLiteral("justify"), QStringLiteral("两端对齐")});
    struct Style {
        const char* pattern;
        const char* value;
        const char* words;
    };
    static const Style styles[] = {{"(一|1)\\s*级标题|标题\\s*1|\\bheading\\s*1", "heading1", "一级标题"},
                                   {"(二|2)\\s*级标题|标题\\s*2|\\bheading\\s*2", "heading2", "二级标题"},
                                   {"(三|3)\\s*级标题|标题\\s*3|\\bheading\\s*3", "heading3", "三级标题"},
                                   {"正文样式|改成正文|改为正文|恢复成?正文|\\bnormal style", "normal", "正文样式"}};
    for (const Style& style : styles)
        if (phrase(style.pattern).match(clause).hasMatch()
            && (!QString::fromLatin1(style.value).startsWith("heading")
                || phrase("(改成|改为|设为|设置成|设置为)\\s*([一二三123]级标题|标题[123])|\\bheading").match(clause).hasMatch())) {
            formats.append({QStringLiteral("style"), QString::fromLatin1(style.value), QString::fromUtf8(style.words)});
            break;
        }
    if (phrase("去掉(突出显示|高亮|底色|背景)|取消(突出显示|高亮)").match(clause).hasMatch()) {
        formats.append({QStringLiteral("highlight"), QStringLiteral("none"), QStringLiteral("去掉突出显示")});
    } else if (phrase("突出显示|高亮|底色|背景|标黄|标绿|涂黄|\\bhighlight|\\bbackground").match(clause).hasMatch()) {
        const QString name = clause.toLower();
        QString color = QStringLiteral("yellow");
        if (name.contains(QStringLiteral("绿")) || name.contains(QStringLiteral("green"))) color = QStringLiteral("green");
        else if (name.contains(QStringLiteral("蓝")) || name.contains(QStringLiteral("青")) || name.contains(QStringLiteral("blue")) || name.contains(QStringLiteral("cyan"))) color = QStringLiteral("cyan");
        else if (name.contains(QStringLiteral("灰")) || name.contains(QStringLiteral("gray")) || name.contains(QStringLiteral("grey"))) color = QStringLiteral("lightGray");
        else if (name.contains(QStringLiteral("粉")) || name.contains(QStringLiteral("紫")) || name.contains(QStringLiteral("pink"))) color = QStringLiteral("magenta");
        else if (name.contains(QStringLiteral("红")) || name.contains(QStringLiteral("red"))) color = QStringLiteral("red");
        formats.append({QStringLiteral("highlight"), color, QStringLiteral("突出显示")});
    } else if (phrase("[红蓝绿黄橙紫灰黑]色|标红|红字|\\b(red|blue|green|orange|purple|gr[ae]y|black)\\b").match(clause).hasMatch()) {
        const QString color = planColor(clause, false);
        if (color.isEmpty()) *unclear = true;
        else formats.append({QStringLiteral("color"), color, QStringLiteral("文字颜色 ") + color});
    }
    static const QRegularExpression size(QStringLiteral(
        "字号.{0,4}?(\\d+(?:\\.\\d+)?|小?[初一二三四五六]号?)|(\\d+(?:\\.\\d+)?)\\s*(?:pt|磅|号字)|font size (?:of |to )?(\\d+)|"
        "(?:改成|改为|设为|用)(小?[初一二三四五六]号)"),
        QRegularExpression::CaseInsensitiveOption);
    QString sizeClause = clause;
    sizeClause.remove(QRegularExpression(QStringLiteral("段[前后]\\s*\\d+(?:\\.\\d+)?\\s*磅")));
    sizeClause.remove(QRegularExpression(QStringLiteral("行距[^\\d\\n]{0,8}\\d+(?:\\.\\d+)?\\s*(?:磅|pt)"), QRegularExpression::CaseInsensitiveOption));
    const QJsonObject extra = explicitBodyFormat(clause);
    for (auto it = extra.begin(); it != extra.end(); ++it)
        formats.append({it.key(), it.value(), describeCommand({QStringLiteral("format.selection"), {{it.key(), it.value()}}, CommandSource::Assistant}).section(QChar(0xff1a), -1)});
    const QRegularExpressionMatch sized = size.match(sizeClause);
    if (sized.hasMatch() && !extra.contains(QStringLiteral("fontSize"))) {
        const double points = planFontSize(sized.captured(0).mid(sized.captured(0).startsWith(QStringLiteral("字号")) ? 2 : 0));
        if (points >= 6 && points <= 72) formats.append({QStringLiteral("fontSize"), points, QStringLiteral("字号 %1").arg(points)});
        else *unclear = true;
    }
    return formats;
}

struct DocumentTarget {
    QList<int> paragraphs; // P numbers
    QStringList texts;     // words to find
    bool found = false;
};

DocumentTarget documentClauseTarget(const QString& clause, const QList<OutlineParagraph>& paragraphs)
{
    DocumentTarget target;
    QList<const OutlineParagraph*> written; // as people count paragraphs: those with text
    for (const OutlineParagraph& paragraph : paragraphs)
        if (!paragraph.text.trimmed().isEmpty()) written.append(&paragraph);
    const int count = written.size();
    // “二级标题改色”定位已有标题，“改成二级标题”设置样式。
    static const QRegularExpression level(QStringLiteral("([一二三123])\\s*级标题|标题\\s*([123])"));
    const auto heading = level.match(clause);
    const bool setLevel = phrase("(改成|改为|设为|设置成|设置为)\\s*([一二三123]级标题|标题[123])").match(clause).hasMatch();
    const bool subtitles = phrase("小标题|子标题|副标题").match(clause).hasMatch();
    if (subtitles || phrase("各级标题|所有标题|全部标题|每个标题").match(clause).hasMatch()
        || (heading.hasMatch() && !setLevel)) {
        const int wanted = setLevel ? 0 : ordinal(heading.captured(1) + heading.captured(2));
        for (const auto* p : written) {
            const auto parsed = phrase("^(?:heading|标题)\\s*([1-9])").match(p->style);
            const int actual = parsed.captured(1).toInt();
            if (wanted ? actual == wanted
                       : (actual || p->style == "Title" || (p->text.size() <= 60 && (p->bold || p->size >= 15)))) {
                if (!subtitles || (actual >= 2 || (p != written.first() && p->style != "Title")))
                    target.paragraphs.append(p->number);
            }
        }
        target.found = !target.paragraphs.isEmpty();
        return target;
    }
    // Style words name a format, not a place: "改成二级标题" is not about "the title".
    QString place = clause;
    place.remove(phrase("(一|二|三|1|2|3)\\s*级标题|标题\\s*[123]|\\bheading\\s*[123]|标题样式|正文样式"));
    QStringList quoted;
    static const QRegularExpression quote(QStringLiteral("[“\"「『‘']([^”\"」』’']{1,30})[”\"」』’']"));
    for (auto it = quote.globalMatch(place); it.hasNext();) quoted << it.next().captured(1).trimmed();
    QSet<int> chosen;
    const auto add = [&chosen](const OutlineParagraph* paragraph) { chosen.insert(paragraph->number); };
    static const QRegularExpression starts(QStringLiteral("开头|打头|\\bstart(s|ing)? with|\\bbegin(s|ning)? with"),
                                           QRegularExpression::CaseInsensitiveOption);
    if (starts.match(place).hasMatch()) {
        QStringList beginnings = quoted;
        static const QRegularExpression marker(QStringLiteral("（[一二三四五六七八九十\\d]+）|\\([一二三四五六七八九十\\d]+\\)|[一二三四五六七八九十]+、|\\d+[.、]"));
        if (beginnings.isEmpty())
            for (auto it = marker.globalMatch(place); it.hasNext();) beginnings << it.next().captured(0);
        for (const OutlineParagraph* paragraph : written)
            for (const QString& beginning : beginnings)
                if (!beginning.isEmpty() && paragraph->text.trimmed().startsWith(beginning)) add(paragraph);
    } else if (!quoted.isEmpty() && phrase("(含有|包含|带有|有).{0,8}(段|行|paragraph)|\\bparagraphs? (that )?contain").match(place).hasMatch()) {
        for (const OutlineParagraph* paragraph : written)
            for (const QString& word : quoted)
                if (paragraph->text.contains(word)) add(paragraph);
    } else if (!quoted.isEmpty()) {
        target.texts = quoted;
        target.found = true;
        return target;
    }
    static const QRegularExpression containing(QStringLiteral("(?:含有|包含|带有)([^的，,。“”\"]{1,12})的(?:段落|段|那几段|这几段|行)"));
    const QRegularExpressionMatch contains = containing.match(place);
    if (chosen.isEmpty() && contains.hasMatch())
        for (const OutlineParagraph* paragraph : written)
            if (paragraph->text.contains(contains.captured(1).trimmed())) add(paragraph);
    // Numbered: 第 3 段, 第三段到第四段, 最后两段, 倒数第二段.
    static const QRegularExpression numbered(QStringLiteral(
        "第\\s*([0-9一二三四五六七八九十]+)\\s*(?:段|行)?\\s*(?:[到至~—–-]\\s*第?\\s*([0-9一二三四五六七八九十]+)\\s*)?(?:段|行)"));
    for (auto it = numbered.globalMatch(place); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        const int first = ordinal(match.captured(1));
        const int last = match.captured(2).isEmpty() ? first : ordinal(match.captured(2));
        for (int n = first; n >= 1 && n <= last && n <= count; ++n) add(written[n - 1]);
    }
    static const QRegularExpression fromEnd(QStringLiteral("倒数第\\s*([0-9一二三四五六七八九十两]+)\\s*(?:段|行)"));
    const QRegularExpressionMatch back = fromEnd.match(place);
    if (back.hasMatch()) {
        const int n = back.captured(1) == QStringLiteral("两") ? 2 : ordinal(back.captured(1));
        if (n >= 1 && n <= count) add(written[count - n]);
    } else {
        static const QRegularExpression last(QStringLiteral("最后\\s*([0-9一二三四五六七八九十两]*)\\s*(?:段|行)|末段|\\bthe last paragraph"),
                                             QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch tail = last.match(place);
        if (tail.hasMatch()) {
            const QString words = tail.captured(1);
            const int n = words.isEmpty() ? 1 : words == QStringLiteral("两") ? 2 : ordinal(words);
            for (int i = qMax(0, count - n); i < count; ++i) add(written[i]);
        }
    }
    static const QRegularExpression english(QStringLiteral("\\b(first|second|third|fourth|fifth) paragraph|\\bparagraph (\\d+)"),
                                            QRegularExpression::CaseInsensitiveOption);
    for (auto it = english.globalMatch(place); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        static const QStringList words{QStringLiteral("first"), QStringLiteral("second"), QStringLiteral("third"),
                                       QStringLiteral("fourth"), QStringLiteral("fifth")};
        const int n = match.captured(2).isEmpty() ? int(words.indexOf(match.captured(1).toLower())) + 1 : match.captured(2).toInt();
        if (n >= 1 && n <= count) add(written[n - 1]);
    }
    // The title: the first paragraph with text ("小标题", "所有标题" are not it).
    if (phrase("(?<![小副各级所有每个子])标题|大标题|题目|\\bthe title\\b|\\btitle\\b").match(place).hasMatch() && count)
        add(written.first());
    if (phrase("全文|全部段落|所有段落|每一?段|整篇|整个文档|全部文字|所有文字|\\bwhole document|\\ball (the )?(text|paragraphs)|\\bevery paragraph")
            .match(place).hasMatch())
        for (const OutlineParagraph* paragraph : written) add(paragraph);
    if (chosen.isEmpty() && place.contains(QStringLiteral("正文")) && !phrase("正文样式|(?:改成|改为|恢复成?)正文").match(place).hasMatch())
        for (const OutlineParagraph* p : written)
            if (!p->style.startsWith(QStringLiteral("Heading"), Qt::CaseInsensitive) && !p->style.contains(QStringLiteral("标题")) && p->style != QStringLiteral("Title")) add(p);
    if (chosen.isEmpty()) return target;
    target.paragraphs = QList<int>(chosen.begin(), chosen.end());
    std::sort(target.paragraphs.begin(), target.paragraphs.end());
    target.found = true;
    return target;
}

} // namespace

QJsonObject explicitBodyFormat(const QString& text)
{
    QJsonObject out;
    static const QRegularExpression font(QStringLiteral("仿宋|宋体|黑体|楷体|微软雅黑|等线|Times New Roman|Arial"), QRegularExpression::CaseInsensitiveOption);
    const auto family = font.match(text);
    if (family.hasMatch()) out.insert(QStringLiteral("font"), family.captured());
    static const QRegularExpression size(QStringLiteral("小[初一二三四五]|(?<!第)[初一二三四五六]号(?!线|楼|门)"));
    const auto sized = size.match(text);
    if (sized.hasMatch()) out.insert(QStringLiteral("fontSize"), planFontSize(sized.captured()));
    static const QRegularExpression indent(QStringLiteral("首行缩进\\s*([0-9]+(?:\\.[0-9]+)?|两|二)\\s*(?:个)?字符"));
    const auto ind = indent.match(text);
    if (text.contains(QStringLiteral("取消首行缩进"))) out.insert(QStringLiteral("firstLineIndentChars"), 0);
    else if (ind.hasMatch()) {
        bool ok = false;
        const double n = ind.captured(1).toDouble(&ok);
        out.insert(QStringLiteral("firstLineIndentChars"), ok ? n : 2);
    }
    static const QRegularExpression exactSpacing(QStringLiteral(
        "(?:固定(?:值)?\\s*行距|行距\\s*(?:调整|设置|改|调|设|变)?[成为到是：:]?\\s*(?:固定(?:值)?\\s*)?)([0-9]+(?:\\.[0-9]+)?)\\s*(?:磅|pt)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto exactLine = exactSpacing.match(text);
    if (exactLine.hasMatch()) {
        const double pt = exactLine.captured(1).toDouble();
        if (pt >= 6 && pt <= 240) out.insert(QStringLiteral("lineSpacingPt"), pt);
    } else {
        static const QRegularExpression spacing(QStringLiteral(
            "([0-9]+(?:\\.[0-9]+)?|单|双)\\s*倍\\s*行距|"
            "行距\\s*(?:调整|设置|改|调|设|变)?[成为到是：:]?\\s*([0-9]+(?:\\.[0-9]+)?|单|双)(?![0-9.]|\\s*(?:磅|pt|厘米))\\s*倍?"));
        const auto line = spacing.match(text);
        if (line.hasMatch()) {
            const QString n = line.captured(1).isEmpty() ? line.captured(2) : line.captured(1);
            const double value = n == QStringLiteral("单") ? 1 : n == QStringLiteral("双") ? 2 : n.toDouble();
            if (value >= 1 && value <= 10) out.insert(QStringLiteral("lineHeight"), value);
        }
    }
    static const QRegularExpression gap(QStringLiteral("段(前|后)\\s*([0-9]+(?:\\.[0-9]+)?)\\s*磅"));
    for (auto it = gap.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        out.insert(m.captured(1) == QStringLiteral("前") ? QStringLiteral("spaceBefore") : QStringLiteral("spaceAfter"), m.captured(2).toDouble());
    }
    return out;
}

bool wordLayoutRequest(const QString& text)
{
    static const auto supported = phrase(
        R"(脚注|尾注|分栏|多栏|[单一两二双三123]\s*栏|页眉|页脚|页码|首页不同|目录|水印|页边距|纸张|页面方向|横向\s*(?:A[34]|B5|Letter)|纵向\s*(?:A[34]|B5|Letter)|分页符|分节符|分割线|三线表|斑马纹|字[符]?间距|底纹|段落边框|项目符号|编号列表|悬挂缩进|[左右]缩进)");
    return supported.match(text).hasMatch();
}

// 只在目标和参数明确时直通。未识别的修饰语交给带工具的对话，避免丢掉部分要求。
static QJsonObject pageSettings(QString& s)
{
    s.remove(phrase(R"(\s+)"));
    QJsonObject a;
    const auto paper = phrase("A4|A3|B5|Letter");
    const auto size = paper.match(s).captured();
    if (!size.isEmpty()) a["paperSize"] = size.size() == 2 ? size.toUpper() : QString("Letter");
    if (s.contains("横向")) a["orientation"] = "landscape";
    else if (s.contains("纵向")) a["orientation"] = "portrait";
    const auto columns = phrase("([单一两二双三123])栏(?!符)");
    const auto count = columns.match(s).captured(1);
    if (!count.isEmpty()) a["columns"] = QString("单一1").contains(count) ? 1 : QString("三3").contains(count) ? 3 : 2;
    const auto margin = phrase(R"((?:页边距)?(上下左右|左右上下|上下|左右|上|下|左|右)?(?:页?边距)?(?:设为|为|统一为|都是|各)?([0-9]+(?:\.[0-9]+)?)(?:厘米|cm))");
    if (s.contains("边距")) {
        for (auto it = margin.globalMatch(s); it.hasNext();) {
            const auto part = it.next();
            const auto sides = part.captured(1).isEmpty() ? QString("上下左右") : part.captured(1);
            const double value = part.captured(2).toDouble();
            if (sides.contains("上")) a["marginTopCm"] = value;
            if (sides.contains("下")) a["marginBottomCm"] = value;
            if (sides.contains("左")) a["marginLeftCm"] = value;
            if (sides.contains("右")) a["marginRightCm"] = value;
        }
        s.remove(margin);
    }
    s.remove(paper).remove(columns).remove(phrase(
        "纸张大小|纸张方向|页面方向|纸张|页面|文档|全文|整篇|分成|分为|改成|改为|设成|设为|设置为?|调整为|横向|纵向|[的把将给和并，,、]"));
    return a;
}

std::optional<AssistantCommand> directWordLayoutCommand(const QString& text)
{
    if (isQuestion(text) || text.contains(phrase("如何|怎么|不要|别改|示例|举例|解释"))) return {};
    QString s = text.trimmed();
    s.remove(phrase(R"(^(?:请你?|麻烦你?)?(?:帮我|给我|替我)?)")).remove(phrase("[。！!]+$"));
    const auto command = [](const QString& name, const QJsonObject& args) {
        return AssistantCommand{name, args, CommandSource::User};
    };
    auto note = phrase(R"(^(?:在第\s*([0-9]+)\s*段)?(?:插入|添加)(脚注|尾注)[：:\s]*(.+)$)").match(s);
    if (note.hasMatch()) {
        QJsonObject a{{"text",note.captured(3)}};if(!note.captured(1).isEmpty())a["paragraph"]=note.captured(1).toInt();
        return command(note.captured(2)=="脚注"?"document.insertFootnote":"document.insertEndnote",a);
    }
    auto match = phrase(R"(^(?:把|将|给)?(?:第\s*([一二三四五六七八九十0-9]+)\s*[张个]?)?(?:表格?|这张表格?)?(?:做成|改成|改为|设为|设置为|变成|套用|应用|加上)?(?:学术)?(三线表|斑马纹|网格表|极简表)(?:样式|风格)?$)").match(s);
    if (match.hasMatch()) {
        static const QHash<QString, QString> presets{{"三线表", "threeLine"}, {"斑马纹", "zebra"}, {"网格表", "grid"}, {"极简表", "minimal"}};
        const int table = match.captured(1).isEmpty() ? 1 : ordinal(match.captured(1));
        return command("table.style", {{"table", table}, {"preset", presets.value(match.captured(2))}});
    }
    match = phrase(R"(^(?:在)?(?:文档)?(开头|文首|光标处?)?(?:插入|添加|加上?|生成)?(?:一?个)?([一二两三四五六1-6])?级?(?:自动)?目录$)").match(s);
    if (match.hasMatch()) {
        QJsonObject a{{"position", match.captured(1).startsWith("光标") ? "cursor" : "start"}};
        if (!match.captured(2).isEmpty()) a["levels"] = match.captured(2) == "两" ? 2 : ordinal(match.captured(2));
        return command("document.insertToc", a);
    }
    match = phrase(R"(^(?:在)?(?:文档)?(?:(文末|末尾|最后|光标处?)|第\s*([一二三四五六七八九十0-9]+)\s*段(?:之)?后)?(?:插入|加上|添加|加)?(?:一[个条])?(分页符|分节符|分栏符|水平分割线|分割线)$)").match(s);
    if (match.hasMatch()) {
        QJsonObject a;
        if (!match.captured(2).isEmpty()) {
            a["position"] = "afterParagraph";
            a["paragraph"] = ordinal(match.captured(2));
        } else if (!match.captured(1).isEmpty() && !match.captured(1).startsWith("光标")) a["position"] = "end";
        if (match.captured(3).endsWith("线")) return command("document.insertRule", a);
        a["kind"] = match.captured(3) == "分页符" ? "page" : match.captured(3) == "分节符" ? "section" : "column";
        return command("document.insertBreak", a);
    }
    match = phrase(R"(^(?:给文档)?(?:添加|加上|加|插入|设置)?[‘“'「]?([^‘’“”'「」。，、]{1,40}?)[’”'」]?水印$)").match(s);
    if (match.hasMatch()) {
        const auto mark = match.captured(1).trimmed();
        if (mark == "去掉" || mark == "删除" || mark == "清除" || mark == "移除" || mark == "取消")
            return command("page.setup", {{"watermark", "none"}});
        if (!mark.contains(phrase("^(?:加上?|添加|插入|设置)$|页眉|页脚|页码|并|和|分栏|边距")))
            return command("page.setup", {{"watermark", mark}});
    }
    if (s.contains(phrase("页眉|页脚|页码|首页不同"))) {
        QJsonObject a;
        auto rest = s;
        const auto field = phrase(R"re((页眉|页脚)\s*(?:写上?|设置为|设为|为|是|[:：])?\s*[‘“'"「]([^’”'"」]+)[’”'"」])re");
        for (auto it = field.globalMatch(s); it.hasNext();) {
            const auto part = it.next();
            a[part.captured(1) == "页眉" ? "headerText" : "footerText"] = part.captured(2);
        }
        rest.remove(field);
        const auto toggle = phrase("(去掉|删除|清除|取消|移除)?(自动页码|页码|首页不同)");
        for (auto it = toggle.globalMatch(rest); it.hasNext();) {
            const auto part = it.next();
            a[part.captured(2) == "首页不同" ? "differentFirstPage" : "pageNumbers"] = part.captured(1).isEmpty();
        }
        rest.remove(toggle);
        if (rest.contains("居中")) a["alignment"] = "center";
        else if (rest.contains("左对齐")) a["alignment"] = "left";
        else if (rest.contains("右对齐")) a["alignment"] = "right";
        rest.remove(phrase(R"(给文档|添加|加上?|插入|设置|并且|以及|和|并|居中|左对齐|右对齐|[，,、\s])"));
        if (rest == "页眉" && a.contains("pageNumbers")) rest.clear(); // 未给页眉文字时只确认页码
        if (rest.isEmpty() && !a.isEmpty()) return command("document.headerFooter", a);
        return {};
    }
    match = phrase(R"(^(?:把|将|给)?(?:全文|所有段落|全部段落|第\s*([一二三四五六七八九十0-9]+)\s*段)(?:加上|添加|加|改成|设为|设置为?|改为|变成|去掉|取消|清除)?(?:段落)?(底纹|边框|项目符号|编号列表)\s*(?:设为|为|改成)?\s*(#[0-9a-f]{6})?$)").match(s);
    if (match.hasMatch()) {
        QJsonObject a{{"paragraphs", match.captured(1).isEmpty() ? QString("all") : QString::number(ordinal(match.captured(1)))}};
        const auto item = match.captured(2), color = match.captured(3);
        const bool clear = s.contains(phrase("去掉|取消|清除"));
        if (item == "边框") {
            for (auto side : {"borderTop", "borderBottom", "borderLeft", "borderRight"}) a[side] = !clear;
            if (!color.isEmpty()) a["borderColor"] = color;
        } else if (item == "底纹") {
            if (!clear && color.isEmpty()) return {};
            a["shading"] = clear ? "none" : color;
        } else a["listType"] = clear ? "none" : item == "项目符号" ? "bullet" : "numbered";
        return command("format.paragraphs", a);
    }
    const auto a = pageSettings(s);
    if (!a.isEmpty() && s.isEmpty()) return command("page.setup", a);
    return {};
}

QString layoutGuidance(const QString& text)
{
    if (phrase("^(?:插入|添加)?(?:脚注|尾注)$").match(text.trimmed()).hasMatch()) return QStringLiteral("请提供脚注或尾注的文字，例如“插入脚注：来源说明”。");
    static const QList<QPair<QRegularExpression, QString>> paths{
        {phrase("[四五六七八九4-9]栏"), QStringLiteral("布局 → 列 → 自定义列")},
        {phrase("批注"), QStringLiteral("插入 → 批注")}
    };
    QStringList menus;
    for (const auto& path : paths)
        if (path.first.match(text).hasMatch()) menus << path.second;
    if (menus.isEmpty()) return {};
    return QStringLiteral("目前还不支持自动设置这项排版，文档未改动。请在上方“%1”中设置。").arg(menus.join(QStringLiteral("”、“")));
}

bool unsupportedDocumentLayout(const QString& text)
{
    return !layoutGuidance(text).isEmpty();
}

bool documentFormatTarget(const QString& request)
{
    QString target = request;
    target.remove(phrase("(改成|改为|设为|设置成|设置为)\\s*([一二三123]级标题|标题[123]|标题样式|正文样式)"));
    return phrase("标题|全文|整篇|整份|整个文档|正文|所有段落|全部段落|每一?段|第\\s*[一二三四五六七八九十0-9]+\\s*段|表格|单元格|表头")
        .match(target).hasMatch();
}

const StylePack* namedStylePack(const QString& text)
{
    if (isQuestion(text) || text.contains(phrase(
        "怎么|如何|不要(?:改|换|套用|使用|调整|统一)?(?:风格|样式|排版|格式|版式|字体)|别改(?:风格|样式|排版|格式|版式|字体)?"))) return nullptr;
    static const QString windEnd = QStringLiteral("风(?=$|[，。！？、\\s的格]|PPT|ppt|幻灯|演示|文档|表格|排版|版式)");
    static const QList<QPair<QRegularExpression, QString>> names{
        {QRegularExpression(QStringLiteral("苹果极简|苹果瑞士|瑞士极简|极夜瑞士|瑞士%1|keynote-swiss").arg(windEnd)), "keynote-swiss"},
        {QRegularExpression(QStringLiteral("(?i:Vercel)|现代产品%1|产品专刊|linear-stripe").arg(windEnd)), "linear-stripe"},
        {QRegularExpression(QStringLiteral("投行咨询|投行%1|咨询极简|麦肯锡|exec-consulting").arg(windEnd)), "exec-consulting"},
        {phrase("东方暖纸|东方雅致|现代东方|东方出版|暖纸出版|宣纸|oriental-paper"), "oriental-paper"},
        {QRegularExpression(QStringLiteral("正式公文|红头公文|公文%1|像公文").arg(windEnd)), "official-classic"},
        {QRegularExpression(QStringLiteral("学术论文|论文%1|期刊%1|三线表%1|academic-paper").arg(windEnd)), "academic-paper"},
        {QRegularExpression(QStringLiteral("商务报告|高管%1|专业稳重|稳重蓝").arg(windEnd)), "steady-blue"},
        {QRegularExpression(QStringLiteral("咨询%1|极简灰蓝|白皮书%1").arg(windEnd)), "slate-minimal"},
        {QRegularExpression(QStringLiteral("科技%1|科技青").arg(windEnd)), "tech-teal"},
        {QRegularExpression(QStringLiteral("暖棕|信笺%1").arg(windEnd)), "warm-letter"},
        {phrase("活力橙|明快"), "vivid-orange"},
        {QRegularExpression(QStringLiteral("财税松绿|财务%1").arg(windEnd)), "finance-pine"}
    };
    for (const auto& [pattern, id] : names)
        if (pattern.match(text).hasMatch()) return findStylePack(id);
    if (styleCue(text, "Linear|Stripe|开发者|极客")) return findStylePack("linear-stripe");
    if (styleCue(text, "东方")) return findStylePack("oriental-paper");
    if (styleCue(text, "咨询")) return findStylePack("exec-consulting");
    for (const auto& pack : builtinStylePacks()) {
        QString rest = text.trimmed();
        if (!rest.contains(pack.name) && !rest.contains(pack.id)) continue;
        if (rest.contains(phrase("套用|风格|排版|美化|换成|改成|排得像"))) return &pack;
        rest.remove(pack.name).remove(pack.id);
        rest.remove(phrase("请|帮我|把|这篇|全文|文档|改成|改为|换成|使用|套用|应用|用|设置为|排版|风格包?|样式|[“”《》。，！\\s]"));
        if (rest.isEmpty()) return &pack;
    }
    return nullptr;
}

bool wholeDocumentStyleRequest(const QString& text)
{
    if (isQuestion(text)) return false;
    QString rest = text.trimmed();
    rest.remove(phrase("请|帮我|一下|下吧|这篇|这份|这个|把|给|的|整体|整篇|整份|全文|文档|论文|文章|统一|[。！\\s]"));
    return phrase("^((优化|美化|调整|整理|改善|规范)(样式|排版|版式|格式|版面)?|排版美化|排版|换个(好看)?风格)$").match(rest).hasMatch()
        && phrase("样式|排版|版式|格式|版面|美化|风格").match(text).hasMatch();
}

bool customStyleRequest(const QString& text)
{
    if (isQuestion(text) || wholeDocumentStyleRequest(text)) return false;
    return phrase("配色|科技感|学术.{0,4}风|风格|不换字体|不改字体|紧凑|疏朗|留白|色调|段距|字号.{0,3}[大小]|标题.{0,6}[大小]一?点").match(text).hasMatch()
        || (vagueStyleRequest(text) && !phrase("表格|单元格|表头").match(text).hasMatch());
}

static bool headingParagraph(const OutlineParagraph& p)
{
    return phrase("^(?:Heading|Title|标题)").match(p.style).hasMatch()
        || (p.text.size() <= 40 && (p.bold || p.size >= 15 || p.align == QStringLiteral("center")))
        || phrase("^(?:[一二三四五六七八九十]+、|\\d+[.、]\\s*)?（?(引言|结论|结语|前言)）?$").match(p.text.trimmed()).hasMatch();
}

int rewriteParagraph(const QString& request, const QList<OutlineParagraph>& paragraphs)
{
    if (isQuestion(request) || !phrase("改写|重写|润色|扩写|精简|缩写|改得|改成|改为|优化|修改|加强|生动|有力量").match(request).hasMatch())
        return 0;
    static const QRegularExpression position(QStringLiteral("最后\\s*[一1]?\\s*段|结尾段|末段|开头段|首段|第\\s*([0-9一二三四五六七八九十]+)\\s*段|引言|结论"));
    auto matches = position.globalMatch(request);
    if (!matches.hasNext()) return 0;
    const auto m = matches.next();
    if (matches.hasNext() || request.contains(QStringLiteral("倒数"))) return -1;
    const QString where = m.captured();
    const bool section = where == QStringLiteral("引言") || where == QStringLiteral("结论");
    QList<int> body;
    bool inSection = false;
    for (const auto& p : paragraphs) {
        const QString text = p.text.trimmed();
        if (text.isEmpty() || phrase("^(班级|姓名|学号)[：:]").match(text).hasMatch()) continue;
        if (section && text.contains(where) && headingParagraph(p)) { inSection = true; continue; }
        if (headingParagraph(p)) {
            if (inSection) return -1;
            continue;
        }
        if (inSection || (section && text.startsWith(where))) return p.number;
        body << p.number;
    }
    if (body.isEmpty()) return -1;
    if (where.startsWith(QStringLiteral("最后")) || where == QStringLiteral("末段") || where == QStringLiteral("结尾段")
        || where == QStringLiteral("结论")) return body.last();
    const int index = m.captured(1).isEmpty() ? 1 : ordinal(m.captured(1));
    return body.value(index - 1, -1);
}

QList<PlannedEdit> requestedDocumentFormats(const QString& request, const QList<OutlineParagraph>& paragraphs,
                                            bool hasSelection, bool* understood)
{
    *understood = false;
    if (documentFormatTarget(request)) hasSelection = false;
    static const QRegularExpression separators(QStringLiteral("[，,；;。！!？?\\n]|\\band\\b|然后|并且|同时|另外|再"),
                                               QRegularExpression::CaseInsensitiveOption);
    QHash<int, int> shown; // P number -> its place as people count
    for (const OutlineParagraph& paragraph : paragraphs)
        if (!paragraph.text.trimmed().isEmpty()) shown.insert(paragraph.number, int(shown.size()) + 1);
    QHash<int, const OutlineParagraph*> byNumber;
    for (const OutlineParagraph& paragraph : paragraphs) byNumber.insert(paragraph.number, &paragraph);
    QList<PlannedEdit> edits;
    DocumentTarget current;
    bool clear = true;
    bool anyFormat = false;
    // A request with quotes keeps its separators inside them: split outside quotes only.
    QString masked = request;
    bool inQuote = false;
    for (QChar& character : masked) {
        if (character == QChar(0x201C) || character == QChar(0x300C)) inQuote = true;
        else if (character == QChar(0x201D) || character == QChar(0x300D)) inQuote = false;
        else if (inQuote && QStringLiteral("，,；;。").contains(character)) character = QChar(0x2063);
    }
    for (QString clause : masked.split(separators, Qt::SkipEmptyParts)) {
        clause.replace(QChar(0x2063), QStringLiteral("，"));
        clause = clause.trimmed();
        if (clause.isEmpty()) continue;
        bool unclear = false;
        const QList<ClauseFormat> formats = documentClauseFormats(clause, &unclear);
        if (unclear) clear = false;
        const DocumentTarget target = documentClauseTarget(clause, paragraphs);
        if (target.found) current = target;
        if (formats.isEmpty()) continue;
        anyFormat = true;
        if (!current.found && !hasSelection && !shown.isEmpty()
            && explicitBodyFormat(clause).contains(QStringLiteral("lineHeight"))
            && !phrase("第|选中|这段|那段|最后|开头|结尾|标题|正文|当前|段落").match(clause).hasMatch()) {
            current.found = true;
            current.paragraphs = shown.keys();
            std::sort(current.paragraphs.begin(), current.paragraphs.end());
        }
        if (!current.found) {
            if (!hasSelection) {
                clear = false;
                continue;
            }
            // Nothing named: the selection.
            QJsonObject arguments;
            QStringList done;
            for (const ClauseFormat& format : formats) {
                arguments.insert(format.key, format.value);
                done << format.words;
            }
            edits.append({QStringLiteral("选中的文字"), QString(), done.join(QStringLiteral("、")),
                          QStringLiteral("按你的要求：%1").arg(clause.left(40)),
                          {QStringLiteral("format.selection"), arguments, CommandSource::Assistant}});
            continue;
        }
        if (!current.texts.isEmpty()) {
            static const QStringList extraParagraphKeys{QStringLiteral("font"), QStringLiteral("firstLineIndentChars"), QStringLiteral("lineHeight"), QStringLiteral("spaceBefore"), QStringLiteral("spaceAfter")};
            // Words: text formats only (no alignment or paragraph style for a few words).
            QJsonObject arguments;
            QStringList done;
            for (const ClauseFormat& format : formats) {
                if (format.key == QStringLiteral("align") || format.key == QStringLiteral("style") || extraParagraphKeys.contains(format.key)) {
                    clear = false;
                    continue;
                }
                arguments.insert(format.key, format.value);
                done << format.words;
            }
            if (done.isEmpty()) continue;
            for (const QString& text : current.texts) {
                QJsonObject withFind = arguments;
                withFind.insert(QStringLiteral("find"), text);
                edits.append({QStringLiteral("文中所有“%1”").arg(text), QString(), done.join(QStringLiteral("、")),
                              QStringLiteral("按你的要求：%1").arg(clause.left(40)),
                              {QStringLiteral("format.text"), withFind, CommandSource::Assistant}});
            }
            continue;
        }
        // Paragraphs: no underline or highlight for whole paragraphs (the model may do those).
        QJsonObject arguments;
        QStringList done;
        for (const ClauseFormat& format : formats) {
            if (format.key == QStringLiteral("underline") || format.key == QStringLiteral("highlight")) {
                clear = false;
                continue;
            }
            bool already = true;
            for (int number : current.paragraphs) {
                const OutlineParagraph* paragraph = byNumber.value(number);
                if (!paragraph) continue;
                if (format.key == QStringLiteral("bold")) already = already && paragraph->bold == format.value.toBool();
                else if (format.key == QStringLiteral("italic")) already = already && paragraph->italic == format.value.toBool();
                else if (format.key == QStringLiteral("align"))
                    already = already && (paragraph->align.isEmpty() ? QStringLiteral("left") : paragraph->align) == format.value.toString();
                else if (format.key == QStringLiteral("fontSize")) already = already && qFuzzyCompare(paragraph->size, format.value.toDouble());
                else if (format.key == QStringLiteral("style")) {
                    const QString wanted = format.value.toString();
                    const QString name = wanted == QStringLiteral("normal") ? QStringLiteral("Normal")
                        : QStringLiteral("Heading ") + wanted.right(1);
                    already = already && (paragraph->style == name || (wanted == QStringLiteral("normal") && paragraph->style.isEmpty()));
                } else already = false;
            }
            if (already) continue;
            arguments.insert(format.key, format.value);
            done << format.words;
        }
        if (done.isEmpty()) continue;
        QList<int> people;
        for (int number : current.paragraphs) people << shown.value(number);
        QStringList numbers;
        for (int number : current.paragraphs) numbers << QString::number(number);
        arguments.insert(QStringLiteral("paragraphs"), current.paragraphs.size() == shown.size() && numbers.size() > 1
            ? QStringLiteral("all") : numbers.join(QLatin1Char(',')));
        QString place = numbersText(people, QStringLiteral("段"));
        if (current.paragraphs.size() == 1 && byNumber.value(current.paragraphs.first())) {
            QString text = byNumber.value(current.paragraphs.first())->text.simplified();
            place += QStringLiteral("（%1）").arg(text.size() > 12 ? text.left(12) + QStringLiteral("…") : text);
        }
        edits.append({place, QString(), done.join(QStringLiteral("、")), QStringLiteral("按你的要求：%1").arg(clause.left(40)),
                      {QStringLiteral("format.paragraphs"), arguments, CommandSource::Assistant}});
    }
    *understood = anyFormat && clear;
    // One item per place: "标题加粗、居中，字号改成三号" is one change of the title.
    QList<PlannedEdit> merged;
    for (const PlannedEdit& edit : edits) {
        const auto where = [](const AssistantCommand& command) {
            return command.name + QLatin1Char('|') + command.arguments.value(QStringLiteral("paragraphs")).toString()
                + QLatin1Char('|') + command.arguments.value(QStringLiteral("find")).toString();
        };
        PlannedEdit* same = nullptr;
        for (PlannedEdit& earlier : merged)
            if (where(earlier.command) == where(edit.command)) same = &earlier;
        if (!same) {
            merged.append(edit);
            continue;
        }
        for (auto it = edit.command.arguments.begin(); it != edit.command.arguments.end(); ++it)
            same->command.arguments.insert(it.key(), it.value());
        same->after += QStringLiteral("、") + edit.after;
    }
    return merged;
}

bool vagueStyleRequest(const QString& request)
{
    static const QRegularExpression vague(QStringLiteral(
        "(优化|美化|调整|整理|改善|规范|设计|弄)[^，。,.!！?？]{0,10}(样式|格式|排版|版式|版面)|排一?下版|排版|好看(一)?(点|些)|美观|更专业|"
        "\\b(make (it|this|the \\w+) (look )?(nicer|better|prettier|more professional)|tidy up|beautify|"
        "improve the (format|formatting|layout|style))"),
        QRegularExpression::CaseInsensitiveOption);
    return vague.match(request).hasMatch();
}

QList<PlannedEdit> documentStylePlan(const QList<OutlineParagraph>& paragraphs, const DocumentStyle& style)
{
    const auto& pack = style.pack;
    QList<int> titles, headings, bodies;
    bool first = true;
    for (const auto& p : paragraphs) {
        const auto text = p.text.trimmed();
        if (text.isEmpty()) continue;
        if (first && text.size() <= 48 && !phrase("[。！？，；]$").match(text).hasMatch()) titles << p.number;
        else if (headingParagraph(p) && !phrase("^(班级|姓名|学号)[：:]").match(text).hasMatch()) headings << p.number;
        else bodies << p.number;
        first = false;
    }
    QList<PlannedEdit> result;
    const auto add = [&result](const QList<int>& numbers, const QString& label, QJsonObject format) {
        // 命令协议中段落范围最多 40 个字符，长文按组拆分。
        QStringList group;
        for (int number : numbers) {
            group << QString::number(number);
            if (group.join(QLatin1Char(',')).size() < 35 && number != numbers.last()) continue;
            format.insert(QStringLiteral("paragraphs"), group.join(QLatin1Char(',')));
            AssistantCommand command{QStringLiteral("format.paragraphs"), format, CommandSource::Assistant};
            result.append({label, {}, describeCommand(command).section(QChar(0xff1a), -1), {}, command});
            group.clear();
        }
    };
    const auto heading = [&](bool title) {
        return QJsonObject{{"bold", true}, {"color", style.palette.ink}, {"font", pack.headingFont},
                           {"fontSize", qRound(title ? pack.titleSize : pack.headingSize)},
                           {"align", title ? pack.titleAlign : QStringLiteral("left")}, {"firstLineIndentChars", 0},
                           {"spaceBefore", title ? 0 : 8}, {"spaceAfter", title ? 10 : 4}};
    };
    add(titles, QStringLiteral("主标题"), heading(true));
    add(headings, QStringLiteral("小标题"), heading(false));
    add(bodies, QStringLiteral("正文"), {{"color", style.palette.text}, {"spaceBefore", 0},
        {"spaceAfter", pack.spaceAfter}, {"align", QStringLiteral("justify")}});
    return result;
}

namespace {

struct WordIntents {
    const StylePack* named = nullptr;
    bool style = false;
    bool check = false;
    QJsonObject format, page, header;
    QString table;
    QList<AssistantCommand> inserts;
};

std::optional<WordIntents> wordIntents(QString s)
{
    if (isQuestion(s) || s.contains(phrase("怎么|如何|不要|别改|不用|示例|举例|解释|无需|不加|不想|不需要|删除|移除|去掉|取消"))
        || unsupportedDocumentLayout(s) || s.trimmed().startsWith('/') || s.trimmed().startsWith(QChar(0xff0f))) return {};
    const auto kind = classifyRequest(s, false);
    if (kind == RequestKind::Write || kind == RequestKind::UsePrevious) return {};
    WordIntents w;
    // 先摘出用户指定的原文，页眉或水印里的“目录”“横向”等不参与意图识别。
    const auto field = phrase(R"re((页眉|页脚|水印)\s*(?:(?:写上?|设置为|设为|改为|为|是|[:：])\s*)?(?:[‘“'"「]([^’”'"」]+)[’”'"」]|(?<=写|为|是|:|：)([^，、,。；;]+?)(?=并|再加|和(?:页|自动)|[，、,。；;]|$)))re");
    for (auto it = field.globalMatch(s); it.hasNext();) {
        const auto m = it.next();
        const QString value = m.hasCaptured(2) ? m.captured(2) : m.captured(3).trimmed();
        if (m.captured(1) == "水印") w.page["watermark"] = value;
        else w.header[m.captured(1) == "页眉" ? "headerText" : "footerText"] = value;
    }
    s.remove(field);
    const auto mark = phrase(R"re((?:加上?|添加|插入|设置)?(?:一?个)?\s*(?:[‘“'"「]([^’”'"」]+)[’”'"」]|(?:加上?|添加|插入|设置)(?:一?个)?([^，、,。；;]{1,40}?))\s*水印)re");
    const auto watermark = mark.match(s);
    if (watermark.hasMatch()) {
        w.page["watermark"] = watermark.hasCaptured(1) ? watermark.captured(1) : watermark.captured(2).trimmed();
        s.remove(mark);
    }
    if (s.contains("页码")) w.header["pageNumbers"] = true;
    if (s.contains("首页不同")) w.header["differentFirstPage"] = true;
    if (!w.header.isEmpty()) {
        if (s.contains("居中")) w.header["alignment"] = "center";
        else if (s.contains("左对齐")) w.header["alignment"] = "left";
        else if (s.contains("右对齐")) w.header["alignment"] = "right";
    }
    QString pageText = s;
    const auto settings = pageSettings(pageText);
    for (auto it = settings.begin(); it != settings.end(); ++it) w.page[it.key()] = it.value();
    w.table = phrase("三线表(?!风)|斑马纹|网格表|极简表").match(s).captured();
    w.check = s.contains(phrase("校对|查(?:一?下)?错(?:别)?字|检查.{0,6}错(?:别)?字|纠错"));
    w.named = namedStylePack(s);
    w.style = w.named || s.contains(phrase("弄好看|美化|排版|排得像|排成|好看点|换个风格"));
    w.format = explicitBodyFormat(s);
    const auto insert = phrase(R"((?:文末|末尾|最后|光标处?|第\s*[一二三四五六七八九十0-9]+\s*段(?:之)?后)?(?:插入|添加|加上?)?(?:一?[个条])?(?:[一二两三四五六1-6]级)?(?:自动)?(?:目录|分页符|分节符|分栏符|水平分割线|分割线))");
    for (auto it = insert.globalMatch(s); it.hasNext();) {
        const auto match = it.next().captured();
        if (const auto cmd = directWordLayoutCommand(match)) w.inserts << *cmd;
    }
    const auto count = int(w.style) + int(!w.format.isEmpty()) + int(!w.page.isEmpty()) + int(!w.header.isEmpty())
        + int(!w.table.isEmpty()) + int(w.check) + w.inserts.size();
    if (count < 2) return {};
    return w;
}

} // namespace

bool compoundWordWish(const QString& request)
{
    return wordIntents(request).has_value();
}

std::optional<WordWishPlan> planWordWish(const QString& request, const QString& text, const QJsonObject& outline,
                                        bool truncated, const StylePack* choice)
{
    if (text.trimmed().isEmpty()) return {};
    const auto parsed = wordIntents(request);
    if (!parsed) return {};
    const auto& w = *parsed;
    WordWishPlan plan;
    const auto add = [&](const AssistantCommand& command) {
        const auto valid = validateCommand(command);
        if (!valid.ok) {
            plan.notes << "已跳过" + findCommand(command.name)->title + "，" + valid.message;
            return;
        }
        plan.edits.append({findCommand(command.name)->title, {}, describeCommand(command), {}, command});
    };
    if (w.style) {
        const auto* pack = choice ? choice : w.named ? w.named : findStylePack("steady-blue");
        if (pack) {
            const auto paragraphs = outlineParagraphs(outline["blocks"].toArray());
            plan.edits = documentStylePlan(paragraphs, documentStyle(*pack));
            if (plan.edits.isEmpty()) plan.notes << "未读到可排版的段落，已跳过美化";
            else {
                plan.styleId = pack->id;
                plan.notes << "排版风格为“" + pack->name + "”";
                if (outline["truncated"].toBool()) plan.notes << "仅调整大纲已读段落";
            }
        }
    }
    if (!w.format.isEmpty()) {
        bool applied = false;
        for (auto& edit : plan.edits) {
            if (edit.place != "正文") continue;
            for (auto it = w.format.begin(); it != w.format.end(); ++it) edit.command.arguments[it.key()] = it.value();
            edit.after = describeCommand(edit.command);
            applied = true;
        }
        if (!applied) {
            auto args = w.format;
            args["paragraphs"] = "all";
            add({"format.paragraphs", args, CommandSource::User});
        }
    }
    if (!w.page.isEmpty()) add({"page.setup", w.page, CommandSource::User});
    if (!w.header.isEmpty()) add({"document.headerFooter", w.header, CommandSource::User});
    if (!w.table.isEmpty()) {
        const int tables = outline["tables"].toInt(-1);
        const int specified = tableNumberIn(request);
        const int cursor = outline["cursor"].toObject()["table"].toInt();
        const int table = specified > 0 ? specified : qMax(1, cursor);
        if (tables == 0 && !outline["truncated"].toBool()) plan.notes << "当前文档无表格，已跳过" + w.table;
        else if (table > tables) plan.notes << "未能确认目标表格，已跳过" + w.table;
        else if (auto cmd = directWordLayoutCommand(w.table)) {
            const bool all = request.contains(phrase("全部表格|所有表格|每张表"));
            for (int i = all ? 1 : table; i <= (all ? tables : table); ++i) {
                cmd->arguments["table"] = i;
                add(*cmd);
            }
        }
    }
    if (w.check) {
        QMap<QString, int> counts;
        QMap<QString, QString> fixes;
        int total = 0;
        for (const auto& hit : chineseGuard(text)) {
            if (hit.fix.reason != "固定词误写") continue;
            ++total;
            ++counts[hit.fix.original];
            fixes[hit.fix.original] = hit.fix.corrected;
        }
        plan.notes << (truncated ? QString("已读部分") : QString()) + QString("规则实查 %1 处固定错字").arg(total);
        for (auto it = fixes.cbegin(); it != fixes.cend(); ++it) {
            // 全文替换会同时命中受保护的同形词，无法核对全篇时也只提示。
            if (truncated || text.count(it.key()) != counts[it.key()]) {
                plan.notes << "请人工核对“" + it.key() + "”，已跳过全文替换";
                continue;
            }
            add({"document.replaceText", {{"find", it.key()}, {"replace", it.value()}}, CommandSource::User});
        }
    }
    // 插入可能改变段落编号，目录最后生成，以免影响按原大纲定位的操作。
    for (const auto& command : w.inserts) if (command.name != "document.insertToc") add(command);
    for (const auto& command : w.inserts) if (command.name == "document.insertToc") add(command);
    return plan;
}

QList<PlannedEdit> defaultDocumentStyle(const QList<OutlineParagraph>& paragraphs)
{
    QList<PlannedEdit> edits;
    QList<const OutlineParagraph*> written;
    for (const OutlineParagraph& paragraph : paragraphs)
        if (!paragraph.text.trimmed().isEmpty()) written.append(&paragraph);
    if (written.isEmpty()) return edits;
    const auto shortText = [](const OutlineParagraph* paragraph, int limit) { return paragraph->text.trimmed().size() <= limit; };
    static const QRegularExpression marker(QStringLiteral(
        "^(第[一二三四五六七八九十\\d]+[章节部分条]|[一二三四五六七八九十]+、|（[一二三四五六七八九十\\d]+）|\\(\\d+\\)|\\d+[.、．])"));
    static const QRegularExpression sentenceEnd(QStringLiteral("[。！？；：.!?;:，,]$"));
    static const QRegularExpression closing(QStringLiteral(
        "^\\d{4}\\s*年\\s*\\d{1,2}\\s*月\\s*\\d{1,2}\\s*日$|^\\d{4}[-/.]\\d{1,2}[-/.]\\d{1,2}$|"
        "(部|处|室|科|中心|公司|办公室|委员会|小组|团队|集团|学校|学院|医院|局|厅|协会)$"));
    const OutlineParagraph* title = written.first();
    const bool hasTitle = written.size() >= 2 && shortText(title, 40) && !sentenceEnd.match(title->text.trimmed()).hasMatch()
        && !marker.match(title->text.trimmed()).hasMatch();
    if (hasTitle) {
        QJsonObject arguments{{QStringLiteral("paragraphs"), QString::number(title->number)}};
        if (title->align != QStringLiteral("center")) arguments.insert(QStringLiteral("align"), QStringLiteral("center"));
        if (!title->bold) arguments.insert(QStringLiteral("bold"), true);
        if (title->size < 16) arguments.insert(QStringLiteral("fontSize"), 18);
        if (arguments.size() > 1)
            edits.append({QStringLiteral("标题（%1）").arg(title->text.simplified().left(12)), QString(), formatWords(arguments),
                          QStringLiteral("标题居中、醒目"), {QStringLiteral("format.paragraphs"), arguments, CommandSource::Assistant}});
    }
    QStringList headings;
    QList<int> shown;
    for (int i = hasTitle ? 1 : 0; i < written.size(); ++i) {
        const OutlineParagraph* paragraph = written[i];
        if (shortText(paragraph, 30) && marker.match(paragraph->text.trimmed()).hasMatch() && !paragraph->bold
            && !sentenceEnd.match(paragraph->text.trimmed()).hasMatch()) {
            headings << QString::number(paragraph->number);
            shown << i + 1;
        }
    }
    if (!headings.isEmpty()) {
        QStringList people;
        for (int number : shown) people << QString::number(number);
        const QJsonObject arguments{{QStringLiteral("paragraphs"), headings.join(QLatin1Char(','))}, {QStringLiteral("bold"), true}};
        edits.append({QStringLiteral("小标题（第 %1 段）").arg(people.join(QStringLiteral("、"))), QString(), QStringLiteral("加粗"),
                      QStringLiteral("分出层次"), {QStringLiteral("format.paragraphs"), arguments, CommandSource::Assistant}});
    }
    QStringList closings;
    for (int i = qMax(hasTitle ? 1 : 0, int(written.size()) - 2); i < written.size(); ++i) {
        const OutlineParagraph* paragraph = written[i];
        if (shortText(paragraph, 20) && closing.match(paragraph->text.trimmed()).hasMatch() && paragraph->align != QStringLiteral("right"))
            closings << QString::number(paragraph->number);
    }
    if (!closings.isEmpty()) {
        const QJsonObject arguments{{QStringLiteral("paragraphs"), closings.join(QLatin1Char(','))}, {QStringLiteral("align"), QStringLiteral("right")}};
        edits.append({QStringLiteral("落款"), QString(), QStringLiteral("右对齐"), QStringLiteral("落款（单位、日期）靠右"),
                      {QStringLiteral("format.paragraphs"), arguments, CommandSource::Assistant}});
    }
    return edits;
}
} // namespace openoffice
