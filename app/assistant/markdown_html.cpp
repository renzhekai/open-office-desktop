#include "markdown_html.h"

#include "document_style.h"
#include "assistant_commands.h"
#include "system_fonts.h"

#include <QSet>

#include <QList>
#include <QPair>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace openoffice {
namespace {

QString inlineHtml(const QString& text)
{
    QString html = text.toHtmlEscaped();
    static const QRegularExpression code(QStringLiteral("`([^`]+)`"));
    static const QRegularExpression link(QStringLiteral("\\[([^\\]]+)\\]\\(([^)\\s]+)\\)"));
    static const QRegularExpression bold(QStringLiteral("\\*\\*(.+?)\\*\\*|__(.+?)__"));
    static const QRegularExpression italic(QStringLiteral("(?<![*\\w])\\*(?![\\s*])(.+?)(?<![\\s*])\\*(?![*\\w])"));
    static const QRegularExpression strike(QStringLiteral("~~(.+?)~~"));
    html.replace(code, QStringLiteral("<span style=\"font-family:Consolas\">\\1</span>"));
    html.replace(link, QStringLiteral("\\1"));
    html.replace(bold, QStringLiteral("<b>\\1\\2</b>"));
    html.replace(italic, QStringLiteral("<i>\\1</i>"));
    html.replace(strike, QStringLiteral("<s>\\1</s>"));
    return html;
}

bool isTableSeparator(const QString& line)
{
    static const QRegularExpression separator(QStringLiteral("^\\s*\\|?\\s*:?-{2,}:?\\s*(\\|\\s*:?-{2,}:?\\s*)*\\|?\\s*$"));
    return separator.match(line).hasMatch();
}

QStringList tableCells(QString line)
{
    line = line.trimmed();
    if (line.startsWith(QLatin1Char('|'))) line.remove(0, 1);
    if (line.endsWith(QLatin1Char('|'))) line.chop(1);
    QStringList cells = line.split(QLatin1Char('|'));
    for (QString& cell : cells) cell = cell.trimmed();
    return cells;
}

bool tableLine(const QString& line)
{
    const QString trimmed = line.trimmed();
    return !trimmed.isEmpty() && (trimmed.startsWith(QLatin1Char('|')) || isTableSeparator(trimmed)
                                  || (trimmed.count(QLatin1Char('|')) >= 1 && !trimmed.startsWith(QLatin1Char('#'))));
}

// From line `start`, the lines of one table and the table made regular; false when they are not one.
bool readTable(const QStringList& lines, int start, int* end, QList<QStringList>* rows)
{
    int i = start;
    bool separator = false;
    bool piped = true; // every line starts with "|"
    QList<QStringList> found;
    for (; i < lines.size() && tableLine(lines[i]); ++i) {
        const QString trimmed = lines[i].trimmed();
        piped = piped && (trimmed.startsWith(QLatin1Char('|')) || isTableSeparator(trimmed));
        if (isTableSeparator(trimmed)) {
            separator = true;
            continue;
        }
        QStringList cells = tableCells(trimmed);
        // A line of nothing but pipes and dashes ("|", "| | |", "| - | |") is no row: small
        // models write one before the header.
        static const QRegularExpression blank(QStringLiteral("^[\\s:\\-\u2013\u2014_]*$"));
        if (std::all_of(cells.begin(), cells.end(), [](const QString& cell) { return blank.match(cell).hasMatch(); })) continue;
        found.append(cells);
    }
    // A table has a separator line, or (without one) at least two rows written with pipes.
    if (found.isEmpty() || (!separator && (!piped || found.size() < 2))) return false;
    // As many columns as the header has (a row with a stray "|" does not widen the table);
    // a header of one cell takes the widest row's.
    int columns = int(found.first().size());
    if (columns < 2)
        for (const QStringList& row : found) columns = qMax(columns, int(row.size()));
    if (columns < 2 && found.size() < 2) return false;
    columns = qMin(columns, 20);
    for (QStringList& row : found) {
        while (row.size() < columns) row.append(QString());
        while (row.size() > columns) {
            // Extra cells (a "|" inside a cell) go back into the last one.
            const QString extra = row.takeLast();
            if (!extra.isEmpty()) row.last() += QStringLiteral(" | ") + extra;
        }
    }
    *end = i;
    *rows = found;
    return true;
}

constexpr auto kHtmlOptions = QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption;

QString withoutEntities(QString text)
{
    static const QRegularExpression number(QStringLiteral("&#(x?)([0-9a-fA-F]{1,6});"));
    QString result;
    int last = 0;
    for (auto it = number.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        result += text.mid(last, match.capturedStart() - last);
        bool ok = false;
        const uint code = match.captured(2).toUInt(&ok, match.captured(1).isEmpty() ? 10 : 16);
        if (ok && code > 0 && code <= 0x10FFFF) {
            const char32_t character = code;
            result += QString::fromUcs4(&character, 1);
        }
        last = match.capturedEnd();
    }
    result += text.mid(last);
    result.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    result.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    result.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    result.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    result.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    result.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return result;
}

// A cell's text: no tags, entities read, one line, and no "|" that would split it.
QString htmlCellText(QString cell)
{
    static const QRegularExpression br(QStringLiteral("<br\\s*/?>"), kHtmlOptions);
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    cell.replace(br, QStringLiteral(" "));
    cell.remove(tag);
    cell = withoutEntities(cell);
    cell.replace(QLatin1Char('|'), QChar(0xFF5C));
    return cell.simplified();
}

// HTML outside tables as Markdown lines: headings, bold, list items and paragraphs.
QString htmlBlocksAsMarkdown(QString html)
{
    static const QRegularExpression heading(QStringLiteral("<h([1-6])\\b[^>]*>(.*?)</h\\1\\s*>"), kHtmlOptions);
    static const QRegularExpression strong(QStringLiteral("<(b|strong)\\b[^>]*>(.*?)</\\1\\s*>"), kHtmlOptions);
    static const QRegularExpression item(QStringLiteral("<li\\b[^>]*>"), kHtmlOptions);
    static const QRegularExpression lineEnd(QStringLiteral("<br\\s*/?>|</(p|div|li|h[1-6])\\s*>"), kHtmlOptions);
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    QString text;
    int last = 0;
    for (auto it = heading.globalMatch(html); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        text += html.mid(last, match.capturedStart() - last);
        text += QStringLiteral("\n") + QString(match.captured(1).toInt(), QLatin1Char('#')) + QLatin1Char(' ')
              + match.captured(2) + QLatin1Char('\n');
        last = match.capturedEnd();
    }
    text += html.mid(last);
    text.replace(strong, QStringLiteral("**\\2**"));
    text.replace(item, QStringLiteral("\n- "));
    text.replace(lineEnd, QStringLiteral("\n"));
    text.remove(tag);
    text = withoutEntities(text);
    QStringList lines;
    for (const QString& line : text.split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty()) lines.append(trimmed);
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace

QList<QList<QStringList>> markdownTables(const QString& markdown)
{
    QString source = stripThinking(markdown);
    source.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    const QStringList lines = source.split(QLatin1Char('\n'));
    QList<QList<QStringList>> tables;
    for (int i = 0; i < lines.size(); ++i) {
        if (lines[i].trimmed().startsWith("```")) {
            while (++i < lines.size() && !lines[i].trimmed().startsWith("```")) {}
            continue;
        }
        int end = i;
        QList<QStringList> rows;
        if (tableLine(lines[i]) && readTable(lines, i, &end, &rows)) {
            tables.append(rows);
            i = end - 1;
        }
    }
    return tables;
}

QString htmlAsMarkdown(const QString& text)
{
    static const QRegularExpression html(QStringLiteral("<(table|tr|td|th|p|br|h[1-6]|li|ul|ol|div|strong|b)\\b[^>]*>"),
                                         QRegularExpression::CaseInsensitiveOption);
    if (!html.match(text).hasMatch()) return text;
    // A <tr> or cell may be left open (the next one starts it again); the table may end with the text.
    static const QRegularExpression table(QStringLiteral("<table\\b[^>]*>(.*?)(?:</table\\s*>|$)"), kHtmlOptions);
    static const QRegularExpression row(QStringLiteral("<tr\\b[^>]*>(.*?)(?=<tr\\b|</table|$)"), kHtmlOptions);
    static const QRegularExpression cell(QStringLiteral("<t[hd]\\b[^>]*>(.*?)(?=<t[hd]\\b|</tr|$)"), kHtmlOptions);
    const auto line = [](const QStringList& cells) {
        return QStringLiteral("| ") + cells.join(QStringLiteral(" | ")) + QStringLiteral(" |");
    };
    QStringList parts;
    int last = 0;
    for (auto it = table.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        QList<QStringList> rows;
        for (auto r = row.globalMatch(match.captured(1)); r.hasNext();) {
            const QString rowHtml = r.next().captured(1);
            QStringList cells;
            for (auto c = cell.globalMatch(rowHtml); c.hasNext();) cells.append(htmlCellText(c.next().captured(1)));
            if (!cells.isEmpty()) rows.append(cells);
        }
        if (rows.isEmpty()) continue; // no rows: left as it is
        parts.append(htmlBlocksAsMarkdown(text.mid(last, match.capturedStart() - last)));
        QStringList lines{line(rows.first()), line(QStringList(rows.first().size(), QStringLiteral("---")))};
        for (int i = 1; i < rows.size(); ++i) lines.append(line(rows[i]));
        parts.append(lines.join(QLatin1Char('\n')));
        last = match.capturedEnd();
    }
    parts.append(htmlBlocksAsMarkdown(text.mid(last)));
    parts.removeAll(QString());
    return parts.join(QStringLiteral("\n\n"));
}

QString withTableHeader(const QString& markdown, const QStringList& header)
{
    if (header.size() < 2) return markdown;
    QString source = markdown;
    source.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    QStringList lines = source.split(QLatin1Char('\n'));
    static const QRegularExpression digit(QStringLiteral("\\d"));
    const auto line = [](const QStringList& cells) {
        return QStringLiteral("| ") + cells.join(QStringLiteral(" | ")) + QStringLiteral(" |");
    };
    for (int i = 0; i < lines.size(); ++i) {
        int end = i;
        QList<QStringList> rows;
        if (!tableLine(lines[i]) || !readTable(lines, i, &end, &rows)) continue;
        // The first table only, as wide as the names, with a first row that is data: none of
        // the names in it, and a column with numbers in it and in the next row (张三 | 138…).
        if (rows.size() < 2 || rows.first().size() != header.size()) return markdown;
        for (const QString& cell : rows.first())
            if (header.contains(plainCellText(cell))) return markdown;
        bool data = false;
        for (int c = 0; c < header.size(); ++c)
            data = data || (rows[0][c].contains(digit) && rows[1][c].contains(digit));
        if (!data) return markdown;
        QStringList table{line(header), line(QStringList(header.size(), QStringLiteral("---")))};
        for (const QStringList& row : rows) table.append(line(row));
        lines.remove(i, end - i);
        for (int k = 0; k < table.size(); ++k) lines.insert(i + k, table[k]);
        return lines.join(QLatin1Char('\n'));
    }
    return markdown;
}

QString draftMarkdown(const QString& markdown)
{
    QString source = stripThinking(markdown);
    source.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    QStringList lines = source.split(QLatin1Char('\n'));
    static const QRegularExpression heading(QStringLiteral("^(#{1,6})\\s+(.*?)\\s*#*\\s*$"));
    int first = -1;
    for (int i = 0; i < lines.size() && first < 0; ++i)
        if (!lines[i].trimmed().isEmpty()) first = i;
    if (first < 0) return source;
    const QString top = lines[first].trimmed();
    static const QRegularExpression ends(QStringLiteral("[。，；：:,;！？!?、]$"));
    // 起草会重排章节层级，不能把围栏内的注释当成标题。
    QSet<int> fenced;
    bool inCode = false;
    for (int i = first; i < lines.size(); ++i) {
        const bool fence = lines[i].trimmed().startsWith("```");
        if (inCode || fence) fenced.insert(i);
        if (fence) inCode = !inCode;
    }
    if (fenced.contains(first)) return source;
    bool titled = false;
    if (const QRegularExpressionMatch match = heading.match(top); match.hasMatch()) {
        lines[first] = QStringLiteral("# ") + match.captured(2);
        titled = true;
    } else {
        // A short line on its own before the rest ("关于召开安全会议的通知"): the title.
        static const QRegularExpression block(QStringLiteral("^([#|>*+•·-]|\\d{1,3}[.)．、]\\s)"));
        bool more = false;
        for (int i = first + 1; i < lines.size() && !more; ++i) more = !lines[i].trimmed().isEmpty();
        if (more && top.size() >= 2 && top.size() <= 30 && !block.match(top).hasMatch() && !ends.match(top).hasMatch()
            && !top.contains(QLatin1Char('|'))) {
            lines[first] = QStringLiteral("# ") + top;
            titled = true;
        }
    }
    if (!titled) return source;
    // The sections below it: the highest of them becomes "##", the rest keep their depth under it.
    int least = 7;
    for (int i = first + 1; i < lines.size(); ++i) {
        if (fenced.contains(i)) continue;
        if (const QRegularExpressionMatch match = heading.match(lines[i].trimmed()); match.hasMatch())
            least = std::min(least, int(match.captured(1).size()));
    }
    // No Markdown sections, but Chinese ones written as plain lines (the 1.7B does: "一、活动背景"
    // alone on its line): two or more of them are the sections, "（一）…" under them.
    if (least == 7) {
        static const QRegularExpression chapter(QStringLiteral("^[一二三四五六七八九十]{1,3}[、．.]\\s*\\S.{0,24}$"));
        static const QRegularExpression part(QStringLiteral("^[（(][一二三四五六七八九十]{1,3}[）)]\\s*\\S.{0,24}$"));
        QList<int> chapters;
        QList<int> parts;
        for (int i = first + 1; i < lines.size(); ++i) {
            if (fenced.contains(i)) continue;
            const QString text = lines[i].trimmed();
            if (ends.match(text).hasMatch()) continue;
            if (chapter.match(text).hasMatch()) chapters << i;
            else if (part.match(text).hasMatch()) parts << i;
        }
        if (chapters.size() >= 2) {
            for (int i : chapters) lines[i] = QStringLiteral("## ") + lines[i].trimmed();
            for (int i : parts) lines[i] = QStringLiteral("### ") + lines[i].trimmed();
        }
        return lines.join(QLatin1Char('\n'));
    }
    if (least <= 6 && least != 2) {
        for (int i = first + 1; i < lines.size(); ++i) {
            if (fenced.contains(i)) continue;
            if (const QRegularExpressionMatch match = heading.match(lines[i].trimmed()); match.hasMatch()) {
                const int level = std::clamp(int(match.captured(1).size()) - least + 2, 2, 6);
                lines[i] = QString(level, QLatin1Char('#')) + QLatin1Char(' ') + match.captured(2);
            }
        }
    }
    return lines.join(QLatin1Char('\n'));
}

QString plainCellText(const QString& cell)
{
    QString text = cell;
    static const QRegularExpression marks(QStringLiteral("\\*\\*|__|`|~~"));
    text.remove(marks);
    return text.simplified();
}

QString stripThinking(const QString& text)
{
    static const QRegularExpression think(QStringLiteral("<think>.*?</think>"),
                                          QRegularExpression::DotMatchesEverythingOption);
    QString result = text;
    result.remove(think);
    // An unfinished block (the stream stopped mid-thought) is not an answer either.
    const int open = result.indexOf(QStringLiteral("<think>"));
    if (open >= 0) result.truncate(open);
    return result;
}

namespace {

QString points(double value)
{
    return QString::number(value, 'g', 4) + QStringLiteral("pt");
}

// The last short lines of a notice or letter: who sends it and the date, put on the right.
bool closingLine(const QString& line)
{
    static const QRegularExpression date(QStringLiteral(
        "^(?:[0-9０-９〇零一二三四五六七八九十【】\\s]{2,10}年[0-9０-９一二三四五六七八九十【】\\s]{1,5}月"
        "(?:[0-9０-９一二三四五六七八九十【】\\s]{1,5}日)?|\\d{4}[-/.]\\d{1,2}[-/.]\\d{1,2}|【[^】]{0,8}(?:日期|时间)[^】]{0,8}】)$"));
    static const QRegularExpression sender(QStringLiteral(
        "^(?:【[^】]{1,12}】|(?:申请人|请假人|报告人|发件人|落款)[:：]\\s*\\S{1,16}|[^，。；：:！？!?\\s]{2,24}"
        "(?:部|处|室|科|办|办公室|公司|中心|委员会|学校|学院|小组|协会|工会|局|厅|委|组|团队|集团|部门|班|年级|医院|银行|商会|联合会))$"));
    const QString text = line.trimmed();
    return text.size() <= 26 && (date.match(text).hasMatch() || sender.match(text).hasMatch());
}

bool numericCell(const QString& cell)
{
    static const QRegularExpression number(QStringLiteral(
        "^[-+]?[¥￥$€]?\\s*[\\d,]+(?:\\.\\d+)?\\s*(?:%|％|元|万元|万|亿|个|件|人|次|天|小时|分|kg|g|km|m|kPa|℃|°C)?$"));
    return number.match(plainCellText(cell)).hasMatch();
}

QString masthead(const WordVisualStyle& word)
{
    return QStringLiteral(
        "<table cellpadding=\"6\" style=\"border-collapse:collapse;width:100%;border:none;break-inside:avoid\">"
        "<tr style=\"page-break-after:avoid;break-after:avoid\">"
        "<td style=\"width:72%;border:none;background-color:%1;color:%5;font-family:Consolas;font-size:9pt;font-weight:bold\">%2</td>"
        "<td style=\"width:28%;border:none;background-color:%3;color:%6;font-family:'Microsoft YaHei';font-size:9pt;"
        "font-weight:bold;text-align:right\">%4</td></tr></table>")
        .arg(word.palette.primary, word.eyebrow.toHtmlEscaped(), word.palette.accent, word.label.toHtmlEscaped(),
             readableInk("#FFFFFF", word.palette.primary), readableInk("#FFFFFF", word.palette.accent));
}

QString panel(const QString& content, const QString& fill, const QString& accent)
{
    return QStringLiteral(
        "<table cellpadding=\"9\" style=\"border-collapse:collapse;width:100%;border:none;break-inside:avoid\">"
        "<tr style=\"page-break-inside:avoid;break-inside:avoid\"><td style=\"width:100%;padding:7pt 10pt;background-color:%1;"
        "border-top:none;border-right:none;border-bottom:none;border-left:3pt solid %2\">%3</td></tr></table>")
        .arg(fill, accent, content);
}

bool principleCards(const QList<QStringList>& rows)
{
    if (rows.size() != 2 || rows.first().size() != 3) return false;
    static const QRegularExpression label(R"(^0([123])\s*[/·]\s*\S)");
    for (int i = 0; i < 3; ++i)
        if (label.match(plainCellText(rows.first()[i])).captured(1).toInt() != i + 1) return false;
    return true;
}

// How wide a cell's text is: a Chinese or full-width character counts 2, the rest 1.
int displayWidth(const QString& text)
{
    int width = 0;
    for (const QChar c : text) width += c.unicode() >= 0x2E80 ? 2 : 1;
    return width;
}

// A row that sums up the table: its first filled cell says so (合计, 总计...).
bool totalRow(const QStringList& row)
{
    static const QRegularExpression total(QStringLiteral("^(合计|总计|小计|汇总|总额|Total|Subtotal)$"),
                                          QRegularExpression::CaseInsensitiveOption);
    for (const QString& cell : row) {
        QString text = plainCellText(cell);
        text.remove(QRegularExpression(QStringLiteral("\\s")));
        if (!text.isEmpty()) return total.match(text).hasMatch();
    }
    return false;
}

// Column widths in percent, by what is in them (three columns or more; fewer: equal):
// each column's width is its header or its 90th-percentile cell, 6 to 36 wide, no column
// under 8% (six columns or more) or 12%, rounded to a total of 100 with the widest taking
// the rest (round 2 of the aesthetic review, 2026-12-05).
QList<int> columnPercents(const QList<QStringList>& rows, int columns)
{
    QList<int> equal(columns, 100 / std::max(columns, 1));
    const double least = columns >= 6 ? 8 : 12;
    if (columns < 3 || columns * least >= 100) return equal;
    QList<double> want(columns);
    for (int c = 0; c < columns; ++c) {
        QList<int> widths;
        for (int r = 1; r < rows.size(); ++r) widths << displayWidth(plainCellText(rows[r].value(c)));
        std::sort(widths.begin(), widths.end());
        const int p90 = widths.isEmpty() ? 0 : widths[std::max(0, int(std::ceil(0.9 * widths.size())) - 1)];
        want[c] = std::clamp(std::max(displayWidth(plainCellText(rows.first().value(c))), p90), 6, 36);
    }
    QList<double> share(columns, 0);
    QList<bool> pinned(columns, false);
    for (int pass = 0; pass < columns; ++pass) {
        double sum = 0;
        int floored = 0;
        for (int c = 0; c < columns; ++c) {
            if (pinned[c])
                ++floored;
            else
                sum += want[c];
        }
        const double room = 100 - floored * least;
        bool changed = false;
        for (int c = 0; c < columns; ++c) {
            if (pinned[c]) continue;
            share[c] = want[c] / sum * room;
            if (share[c] < least) pinned[c] = changed = true;
        }
        if (!changed) break;
    }
    QList<int> percents(columns);
    int total = 0, widest = 0;
    for (int c = 0; c < columns; ++c) {
        if (pinned[c]) share[c] = least;
        percents[c] = int(std::lround(share[c]));
        total += percents[c];
        if (share[c] > share[widest]) widest = c;
    }
    percents[widest] += 100 - total;
    return percents;
}

} // namespace

// 只处理渲染器生成的起始标签。正文已经转义，不能注入标签或样式。
static QString applyOverrides(const QString& html, const QJsonObject& format)
{
    QStringList rules;
    const auto fontRule = [](const QString& name) -> QString {
        if (name.isEmpty()) return {};
        auto family = resolveSystemFont(name).canonicalFamily;
        if (family.isEmpty()) return {};
        family.replace("\\", "\\\\").replace("'", "\\'");
        return "font-family:'" + family.toHtmlEscaped() + "'";
    };
    const auto body = fontRule(format["font"].toString());
    const auto heading = format.contains("headingFont") ? fontRule(format["headingFont"].toString()) : body;
    const auto add = [&](const QString& key, const QString& css, const QString& unit = {}) {
        if (format[key].isDouble()) rules << css + ':' + QString::number(format[key].toDouble()) + unit;
    };
    add("fontSize", "font-size", "pt");
    add("firstLineIndentChars", "text-indent", "em");
    if (format["lineSpacingPt"].isDouble()) {
        rules << QStringLiteral("line-height:%1pt").arg(format["lineSpacingPt"].toDouble());
        rules << QStringLiteral("mso-line-height-rule:exactly");
    } else {
        add("lineHeight", "line-height");
    }
    add("spaceBefore", "margin-top", "pt");
    add("spaceAfter", "margin-bottom", "pt");
    if (rules.isEmpty() && body.isEmpty() && heading.isEmpty()) return html;
    static const QRegularExpression tag(R"tag(<(h[1-6]|p|li|blockquote|th|td|span)(?: style="([^"]*)")?>)tag");
    QString result;
    qsizetype pos = 0;
    qsizetype headingEnd = -1;
    auto matches = tag.globalMatch(html);
    while (matches.hasNext()) {
        const auto match = matches.next();
        result += QStringView(html).mid(pos, match.capturedStart() - pos);
        auto css = match.captured(2).split(';', Qt::SkipEmptyParts);
        if (match.captured(1).startsWith('h') || match.captured(1) == "th")
            headingEnd = html.indexOf("</" + match.captured(1) + ">", match.capturedEnd());
        const auto& family = match.capturedStart() < headingEnd ? heading : body;
        if (!family.isEmpty()) {
            css.removeIf([](const QString& part) { return part.trimmed().startsWith("font-family:"); });
            css << family;
        }
        for (const auto& rule : rules) {
            const auto prefix = rule.left(rule.indexOf(':') + 1);
            if (match.capturedView(1) == u"span" && prefix != "font-family:" && prefix != "font-size:") continue;
            css.removeIf([&](const QString& part) { return part.trimmed().startsWith(prefix); });
            css << rule;
        }
        result += "<" + match.captured(1) + " style=\"" + css.join(';') + "\">";
        pos = match.capturedEnd();
    }
    return result + QStringView(html).mid(pos).toString();
}

// 确认卡与写入使用完全相同的 HTML，不读取上次起草的风格。
QString insertionHtml(const AssistantCommand& command, QJsonObject layout)
{
    const auto& args = command.arguments;
    for (const auto* field : {"font", "fontSize", "lineHeight", "lineSpacingPt", "firstLineIndentChars", "headingFont", "primaryColor", "accentColor",
                              "tintColor", "textColor", "masthead", "mastheadLabel", "calloutColor", "tableStyle", "pageBackground"}) {
        const QLatin1String key(field);
        if (args.contains(key)) layout[key] = args[key];
    }
    const auto text = args["text"].toString();
    const auto format = args["format"].toString();
    const auto* pack = findStylePack(args["style"].toString());
    const bool markdown = format == "markdown" || (format.isEmpty() && command.source == CommandSource::Assistant && looksLikeMarkdown(text));
    if (!markdown && !pack && layout.isEmpty() && args["position"] != "replaceDocument") return {};
    const auto style = pack ? documentStyle(*pack) : DocumentStyle{};
    if (!markdown) return plainTextToHtml(text, layout, pack ? &style : nullptr);
    return markdownToHtml(text, MarkdownTarget::Document, pack ? &style : nullptr, layout);
}

QString plainTextToHtml(QString text, const QJsonObject& format, const DocumentStyle* style)
{
    text.replace("\r\n", "\n").replace('\r', '\n');
    QString html;
    for (const auto& line : text.split('\n'))
        html += "<p style=\"white-space:pre-wrap\">" + (line.isEmpty() ? QString("<br>") : line.toHtmlEscaped()) + "</p>";
    if (!style && !hasWordDesign(format)) return applyOverrides(html, format);
    const auto design = wordBase(style, format);
    const auto word = wordDesign(design, format);
    const auto& pack = design.pack;
    html.replace("white-space:pre-wrap", "white-space:pre-wrap;color:" + word.palette.text);
    if (format["masthead"].toBool()) html.prepend(masthead(word));
    QJsonObject defaults{{"font", pack.bodyFont}, {"fontSize", pack.bodySize}, {"lineHeight", pack.lineHeight},
                         {"firstLineIndentChars", pack.firstLineIndent ? 2 : 0}, {"spaceAfter", pack.spaceAfter}};
    for (auto it = format.begin(); it != format.end(); ++it) defaults[it.key()] = it.value();
    if (defaults.contains("lineSpacingPt")) defaults.remove("lineHeight");
    html = applyOverrides(html, defaults);
    if (!pack.id.isEmpty()) html.insert(html.indexOf('>'), " data-oo-style=\"" + pack.id.toHtmlEscaped() + "\"");
    return html;
}

QString markdownToHtml(const QString& markdown, MarkdownTarget target, const DocumentStyle* style, const QJsonObject& bodyFormat)
{
    QString source = stripThinking(markdown);
    source.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const QStringList lines = source.split(QLatin1Char('\n'));
    static const QRegularExpression heading(QStringLiteral("^(#{1,6})\\s+(.*?)\\s*#*\\s*$"));
    static const QRegularExpression rule(QStringLiteral("^([-*_])(\\s*\\1){2,}$"));
    static const QRegularExpression bullet(QStringLiteral("^\\s*[-*+•·]\\s+(.*)$"));
    static const QRegularExpression numbered(QStringLiteral("^\\s*\\d{1,3}[.)．、]\\s*(.+)$"));
    static const QRegularExpression quote(QStringLiteral("^>\\s?(.*)$"));
    const bool document = target == MarkdownTarget::Document;
    const auto design = wordBase(style, bodyFormat);
    const bool custom = document && hasWordDesign(bodyFormat);
    if (custom) style = &design;
    const StylePack* pack = style ? &style->pack : nullptr;
    const WordVisualStyle word = document && style ? wordDesign(*style, bodyFormat) : WordVisualStyle{};
    const StylePalette* colors = !style ? nullptr : document ? &word.palette : &style->palette;
    const auto page = word.pageBackground.isEmpty() ? QString("#FFFFFF") : word.pageBackground;
    const bool modernCode = document && pack && (custom || pack->id == "linear-stripe" || pack->id == "keynote-swiss" || pack->id == "tech-teal");

    // With a style: the parts of the look, as inline styles the editor's paste keeps
    // (measured: colours, fonts, sizes, alignment, line height, indent, rules, cell fills).
    QString titleCss, headingCss, subheadingCss, paragraphCss, closingCss, itemCss, strongOpen = QStringLiteral("<b>");
    QString itemGap, listEndGap;
    if (pack) {
        const QString headingFont = QStringLiteral("font-family:'%1';").arg(pack->headingFont);
        const QString bodyFont = QStringLiteral("font-family:'%1';").arg(pack->bodyFont);
        const QString body = bodyFont + QStringLiteral("font-size:%1;color:%2;line-height:%3;")
            .arg(points(pack->bodySize), colors->text, QString::number(pack->lineHeight));
        // Headings in the ink colour (near black in a grey pack). A section heading stands 16pt
        // off what is above it, and 10pt off what follows when it has a rule, so the rule does
        // not run into a table header right under it (round 2 of the aesthetic review).
        titleCss = QStringLiteral("text-align:%1;color:%2;%3font-size:%4;font-weight:bold;margin-top:0pt;margin-bottom:12pt")
            .arg(pack->titleAlign, colors->ink, headingFont, points(pack->titleSize));
        headingCss = QStringLiteral("color:%1;%2font-size:%3;font-weight:bold;margin-top:16pt;margin-bottom:%4")
            .arg(colors->ink, headingFont, points(pack->headingSize), points(pack->headingRule ? 10 : 6));
        if (pack->headingRule) headingCss += QStringLiteral(";border-bottom:1pt solid %1;padding-bottom:2pt").arg(colors->rule);
        // Official papers (GB/T 9704): sections in 黑体, sub-sections in 楷体 at the same size,
        // or the two levels cannot be told apart.
        const bool officialLevels = pack->subheadingSize == pack->headingSize && pack->headingFont == QStringLiteral("SimHei")
            && pack->bodyFont == QStringLiteral("FangSong");
        subheadingCss = QStringLiteral("color:%1;%2font-size:%3;font-weight:bold;margin-top:8pt;margin-bottom:4pt")
            .arg(colors->ink, officialLevels ? QStringLiteral("font-family:'KaiTi';") : headingFont, points(pack->subheadingSize));
        headingCss += ";page-break-after:avoid;break-after:avoid";
        subheadingCss += ";page-break-after:avoid;break-after:avoid";
        paragraphCss = body + QStringLiteral("margin-top:0pt;margin-bottom:%1").arg(points(pack->spaceAfter));
        if (pack->firstLineIndent) paragraphCss += QStringLiteral(";text-indent:2em");
        closingCss = body + QStringLiteral("margin-top:0pt;margin-bottom:0pt;text-align:right");
        // List items close together, the list as a whole spaced like a paragraph (the last
        // item carries the space after; without it each item took the document's 10pt).
        itemCss = body + QStringLiteral("margin-top:0pt;margin-bottom:%1;text-indent:0").arg(points(std::min(pack->spaceAfter, 3.0)));
        listEndGap = points(std::max(pack->spaceAfter, 6.0));
        itemGap = points(std::min(pack->spaceAfter, 3.0));
        if (pack->emphasis == QStringLiteral("accent")) strongOpen = QStringLiteral("<b style=\"color:%1\">").arg(readableInk(colors->accent, page));
    }
    const auto inlineStyled = [&](const QString& text) {
        QString html = inlineHtml(text);
        if (pack) html.replace(QStringLiteral("<b>"), strongOpen);
        return html;
    };
    const auto styled = [](const QString& tag, const QString& css) {
        return css.isEmpty() ? QLatin1Char('<') + tag + QLatin1Char('>') : QStringLiteral("<%1 style=\"%2\">").arg(tag, css);
    };

    // Which lines close the text (sender, date): the last one or two plain lines.
    QSet<int> closing;
    int firstLine = -1;
    for (int i = 0; i < lines.size(); ++i)
        if (!lines[i].trimmed().isEmpty()) {
            firstLine = i;
            break;
        }
    if (pack && document) {
        for (int i = lines.size() - 1, found = 0; i >= 0 && found < 2; --i) {
            const QString trimmed = lines[i].trimmed();
            if (trimmed.isEmpty()) continue;
            if (!closingLine(trimmed) || i == firstLine) break;
            closing.insert(i);
            ++found;
        }
    }

    QString html;
    if (document && word.magazine() && firstLine >= 0
        && (bodyFormat["masthead"].toBool() || lines[firstLine].trimmed().startsWith("# ")))
        html = masthead(word);
    QString openList;
    qsizetype lastItem = -1; // where the open list's last item starts in html
    const auto closeList = [&] {
        if (openList.isEmpty()) return;
        if (document && pack && lastItem >= 0) {
            // The last item carries the list's space after.
            const QString gap = QStringLiteral("margin-bottom:") + itemGap;
            const qsizetype at = html.indexOf(gap, lastItem);
            if (at >= 0) html.replace(at, gap.size(), QStringLiteral("margin-bottom:") + listEndGap);
        }
        html += QStringLiteral("</") + openList + QLatin1Char('>');
        openList.clear();
        lastItem = -1;
    };
    const auto listItem = [&](const QString& tag, const QString& text) {
        if (openList != tag) {
            closeList();
            html += QLatin1Char('<') + tag + QLatin1Char('>');
            openList = tag;
        }
        lastItem = html.size();
        html += (document ? styled(QStringLiteral("li"), itemCss) : QStringLiteral("<li>")) + inlineStyled(text.trimmed())
            + QStringLiteral("</li>");
    };

    qsizetype panelEnd = -1;
    int lead = -1;
    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines[i];
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QStringLiteral("```"))) {
            closeList();
            QString code;
            for (++i; i < lines.size() && !lines[i].trimmed().startsWith(QStringLiteral("```")); ++i) {
                const QString escaped = lines[i].toHtmlEscaped();
                if (modernCode)
                    code += QStringLiteral("<p style=\"margin:0pt;line-height:1.2;white-space:pre-wrap;font-family:'Cascadia Mono',Consolas;"
                                           "font-size:9pt;color:#E2E8F0\">") + escaped + "</p>";
                else
                    code += QStringLiteral("<p><span style=\"font-family:Consolas\">") + escaped + QStringLiteral("</span></p>");
            }
            if (!code.isEmpty()) {
                html += modernCode ? panel(code, "#0F1420", "#4F46E5") : code;
                if (modernCode) panelEnd = html.size();
            }
            continue;
        }
        if (document && pack && (custom || (pack->id != "official-classic" && pack->id != "academic-three-line")) && trimmed.startsWith("> ")) {
            closeList();
            QString content;
            do {
                const QString part = lines[i].trimmed().mid(2).trimmed();
                content += styled("p", itemCss) + inlineStyled(part) + "</p>";
                ++i;
            } while (i < lines.size() && lines[i].trimmed().startsWith("> "));
            --i;
            if (custom) {
                content.replace("color:" + colors->text, "color:" + readableInk(colors->text, colors->tint));
                content.replace(strongOpen, "<b>");
            }
            html += panel(content, colors->tint, bodyFormat["calloutColor"].toString(colors->accent));
            panelEnd = html.size();
            continue;
        }
        if (trimmed.isEmpty()) {
            closeList();
            continue;
        }
        if (const auto match = heading.match(trimmed); match.hasMatch()) {
            closeList();
            const int level = match.captured(1).size();
            const QString text = inlineStyled(match.captured(2));
            if (document && pack) {
                // A "# " first line is the title; then sections (# and ##) and sub-sections.
                const bool title = i == firstLine && level == 1;
                const int tag = custom ? level : title ? 1 : level <= 2 ? 2 : 3;
                QString css = title ? titleCss : level <= 2 ? headingCss : subheadingCss;
                if (title && word.magazine()) {
                    css += ";margin-top:12pt;page-break-after:avoid;break-after:avoid";
                    int next = i + 1;
                    while (next < lines.size() && lines[next].trimmed().isEmpty()) ++next;
                    const QString intro = lines.value(next).trimmed();
                    if (!intro.isEmpty() && intro.size() <= 72 && !closing.contains(next) && !intro.contains("【】")
                        && !intro.startsWith('#') && !intro.startsWith('>') && !intro.startsWith("```")
                        && !tableLine(intro) && !rule.match(intro).hasMatch() && !bullet.match(intro).hasMatch()
                        && !numbered.match(intro).hasMatch())
                        lead = next;
                    else css += ";border-bottom:0.75pt solid " + colors->rule + ";padding-bottom:6pt";
                }
                html += QStringLiteral("<h%1 style=\"%2\">%3</h%1>").arg(tag).arg(css, text);
            } else if (document) {
                const QString keep = (level == 2 || level == 3) ? QStringLiteral(" style=\"page-break-after:avoid;break-after:avoid\"") : QString();
                html += QStringLiteral("<h%1%2>%3</h%1>").arg(level).arg(keep, text);
            } else if (pack) {
                html += QStringLiteral("<p><b style=\"color:%1\">%2</b></p>").arg(colors->ink, text);
            } else {
                html += QStringLiteral("<p><b>%1</b></p>").arg(text);
            }
            continue;
        }
        if (rule.match(trimmed).hasMatch()) {
            closeList();
            continue;
        }
        int tableEnd = i;
        QList<QStringList> rows;
        if (tableLine(line) && readTable(lines, i, &tableEnd, &rows)) {
            if (html.size() == panelEnd)
                html += QStringLiteral("<p style=\"font-size:4pt;line-height:4pt;margin:0\">&nbsp;</p>");
            // Made regular first (a stray "|" line, the header after the separator, uneven rows),
            // then written as a page-wide table with a shaded header: without a width the
            // editor squeezes every column to its narrowest (measured in the real editor).
            closeList();
            const int columns = int(rows.first().size());
            const bool cards = word.magazine() && !bodyFormat.contains("tableStyle") && principleCards(rows);
            QList<bool> numeric(columns, rows.size() > 1);
            QList<bool> checks(columns, document && pack);
            for (int c = 0; c < columns; ++c) {
                bool any = false;
                for (int r = 1; r < rows.size() && (numeric[c] || checks[c]); ++r) {
                    const QString cell = plainCellText(rows[r].value(c));
                    if (cell.isEmpty()) continue;
                    any = true;
                    numeric[c] = numeric[c] && numericCell(cell);
                    checks[c] = checks[c] && (cell == "☐" || cell == "☑" || cell == "[ ]");
                }
                numeric[c] = numeric[c] && any;
                checks[c] = checks[c] && any;
            }
            // Round 2 of the aesthetic review (2026-12-05): the header in the heading font, each
            // column's header aligned like its cells; light-header tables with horizontal rules
            // only; a total row (合计...) bold in the ink colour over a rule and a fill; widths
            // by what is in the columns. Cells stay single-spaced (measured: the paste gives
            // table paragraphs line 240 whatever the body has).
            const bool lineTable = pack && pack->tableHeader == QStringLiteral("line");
            const bool tintTable = pack && pack->tableHeader == QStringLiteral("tint");
            const bool solidTable = pack && pack->tableHeader == QStringLiteral("solid");
            const bool clean = pack && pack->tableHeader == "clean";
            const bool horizontal = document && (clean || word.magazine() || lineTable || tintTable);
            const QString fill = solidTable ? colors->primary : tintTable ? colors->tintStrong : QString();
            const QString headText = !pack ? QString() : solidTable ? readableInk("#FFFFFF", fill)
                : tintTable ? readableInk(colors->ink, fill) : colors->ink;
            const QString cellSize = pack ? points(std::min(pack->bodySize, 11.0)) : QString();
            const QString cellFont = pack ? QStringLiteral("font-family:'%1';font-size:%2;").arg(pack->bodyFont, cellSize) : QString();
            const QString headFont = pack ? QStringLiteral("font-family:'%1';font-size:%2;").arg(pack->headingFont, cellSize) : QString();
            const QList<int> widths = cards ? QList<int>{33, 34, 33} : columnPercents(rows, columns);
            if (document && pack) {
                html += solidTable && !horizontal
                    ? QStringLiteral("<table border=\"1\" cellpadding=\"6\" style=\"border-collapse:collapse;width:100%;border:1px solid %1;"
                                     "margin-top:6pt;margin-bottom:10pt\">").arg(colors->border)
                    : QStringLiteral("<table cellpadding=\"6\" style=\"border-collapse:collapse;width:100%;border:none;margin-top:6pt;margin-bottom:10pt\">");
            } else if (document) {
                html += QStringLiteral("<table border=\"1\" cellpadding=\"5\" style=\"border-collapse:collapse;width:100%\">");
            } else {
                html += QStringLiteral("<table border=\"1\" cellspacing=\"0\" cellpadding=\"3\">");
            }
            int banding = 0; // body rows so far, totals not counted
            for (int r = 0; r < rows.size(); ++r) {
                if (horizontal && r == 0)
                    html += QStringLiteral("<thead><tr style=\"page-break-after:avoid;break-after:avoid;break-inside:avoid\">");
                else if (horizontal)
                    html += QStringLiteral("<tr style=\"page-break-inside:avoid;break-inside:avoid\">");
                else html += QStringLiteral("<tr>");
                const bool last = r == rows.size() - 1;
                const bool total = r > 0 && totalRow(rows[r]);
                if (r > 0 && !total) ++banding;
                for (int c = 0; c < columns; ++c) {
                    const QString cell = custom ? inlineHtml(rows[r].value(c)) : inlineStyled(rows[r].value(c));
                    const QString align = checks[c] ? QStringLiteral("center") : numeric[c] ? QStringLiteral("right") : QStringLiteral("left");
                    if (cards) {
                        const QString tag = r ? "td" : "th";
                        const QString ink = readableInk(r ? colors->text : c == 1 ? colors->ink : colors->accent, colors->tint);
                        QString css = (r ? cellFont : headFont) + QStringLiteral(
                            "width:%1%;color:%2;background-color:%3;padding:6pt 8pt;text-align:left;vertical-align:top;"
                            "border-left:none;border-right:none;").arg(widths[c]).arg(ink, colors->tint);
                        css += r ? "border-top:none;border-bottom:0.75pt solid " + colors->primary
                                 : "font-weight:bold;border-top:1.5pt solid " + colors->rule + ";border-bottom:none";
                        html += styled(tag, css) + cell + "</" + tag + ">";
                        continue;
                    }
                    if (r == 0) {
                        QString css;
                        if (document && pack) {
                            css = QStringLiteral("font-weight:bold;width:%1%;color:%2;").arg(widths[c]).arg(headText) + headFont;
                            if (clean) css += "border:none";
                            else if (lineTable)
                                css += QStringLiteral("border-top:1.5pt solid %1;border-bottom:0.75pt solid %1;border-left:none;border-right:none").arg(colors->text);
                            else if (horizontal)
                                css += QStringLiteral("background-color:%1;border-top:1.25pt solid %2;border-bottom:1pt solid %2;"
                                                      "border-left:none;border-right:none")
                                           .arg(fill, colors->primary);
                            else // lines in the fill's own colour: one dark band, no light lines across it
                                css += QStringLiteral("background-color:%1;border:1px solid %1").arg(fill);
                            css += QStringLiteral(";text-align:") + align;
                        } else if (document) {
                            css = QStringLiteral("background-color:#D9E2F3;font-weight:bold;width:%1%").arg(100 / qMax(1, columns));
                        } else if (pack && !fill.isEmpty()) {
                            css = QStringLiteral("background-color:%1;color:%2").arg(fill, headText);
                        }
                        html += styled(QStringLiteral("th"), css) + cell + QStringLiteral("</th>");
                        continue;
                    }
                    QString css;
                    const bool band = pack && pack->banded && !total && banding % 2 == 0;
                    if (document && pack) {
                        css = cellFont + QStringLiteral("width:%1%;color:%2;").arg(widths[c]).arg(total ? colors->ink : colors->text);
                        const QString background = total ? ((lineTable || clean) ? QString() : pack->banded ? colors->tintStrong : colors->tint)
                                                 : band  ? colors->tint
                                                         : QString();
                        if (custom && !background.isEmpty()) {
                            const auto ink = total ? colors->ink : colors->text;
                            css.replace("color:" + ink, "color:" + readableInk(ink, background));
                        }
                        if (horizontal) css += "border-left:none;border-right:none;";
                        if (clean) css += "border:none";
                        else if (lineTable) {
                            css += QStringLiteral("border:none")
                                + (total ? QStringLiteral(";border-top:0.75pt solid %1;border-bottom:1.5pt solid %1").arg(colors->text)
                                   : last ? QStringLiteral(";border-bottom:1.5pt solid %1").arg(colors->text)
                                          : QString());
                        } else if (horizontal) {
                            css += QStringLiteral("border-top:%1;border-bottom:%2")
                                       .arg(total ? QStringLiteral("0.75pt solid %1").arg(colors->primary) : QStringLiteral("none"),
                                            last || total ? QStringLiteral("1.5pt solid %1").arg(colors->primary)
                                                 : QStringLiteral("0.5pt solid %1").arg(colors->border));
                        } else {
                            css += QStringLiteral("border:1px solid %1").arg(colors->border);
                            if (total) css += QStringLiteral(";border-top:1.25pt solid %1").arg(colors->primary);
                        }
                        if (total) css += QStringLiteral(";font-weight:bold");
                        if (!background.isEmpty()) css += QStringLiteral(";background-color:") + background;
                        css += QStringLiteral(";text-align:") + align;
                    } else if (band) {
                        css = QStringLiteral("background-color:%1").arg(colors->tint);
                    }
                    html += styled(QStringLiteral("td"), css) + cell + QStringLiteral("</td>");
                }
                html += QStringLiteral("</tr>");
                if (horizontal && r == 0) html += "</thead><tbody>";
            }
            if (horizontal) html += "</tbody>";
            html += QStringLiteral("</table>");
            i = tableEnd - 1;
            continue;
        }
        if (const auto match = bullet.match(line); match.hasMatch()) {
            listItem(QStringLiteral("ul"), match.captured(1));
            continue;
        }
        if (const auto match = numbered.match(line); match.hasMatch()) {
            listItem(QStringLiteral("ol"), match.captured(1));
            continue;
        }
        closeList();
        const QString text = quote.match(trimmed).hasMatch() ? quote.match(trimmed).captured(1) : trimmed;
        QString css = !(document && pack) ? QString() : closing.contains(i) ? closingCss : paragraphCss;
        if (i == lead && !custom)
            css += ";color:" + readableInk(word.pageBackground.isEmpty() ? QString("#637188") : colors->accent, page)
                + ";border-bottom:0.75pt solid " + colors->rule + ";padding-bottom:6pt;margin-bottom:12pt";
        const QString tag = !pack && quote.match(trimmed).hasMatch() ? "blockquote" : "p";
        html += styled(tag, css) + inlineStyled(text) + "</" + tag + ">";
    }
    closeList();
    html = applyOverrides(html, bodyFormat);
    if (document && pack && !pack->id.isEmpty() && !html.isEmpty())
        html.insert(html.indexOf('>'), QStringLiteral(" data-oo-style=\"%1\"").arg(pack->id.toHtmlEscaped()));
    return html;
}

QString sanitizeInsertedText(const QString& text, QString* strippedNotice)
{
    if (strippedNotice) strippedNotice->clear();
    QString result = stripThinking(text);
    result.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    static const QRegularExpression toolBlocks(
        QStringLiteral("<(tool_response|tool_call)>[\\s\\S]*?</\\1>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression strayTags(
        QStringLiteral("</?(?:tool_response|tool_call|think)>|<\\|(?:im_end|im_start|endoftext)\\|>"),
        QRegularExpression::CaseInsensitiveOption);
    result.remove(toolBlocks);
    result.remove(strayTags);
    // Strip leaked JSON tool-argument tail like `"}}` or `"}` when not inside a code block.
    if (!result.trimmed().endsWith(QStringLiteral("```"))) {
        static const QRegularExpression strayJsonTail(QStringLiteral("(?:\\s*\"\\s*\\}{1,3}\\s*)+$"));
        if (strayJsonTail.match(result).hasMatch() && !result.trimmed().startsWith(QLatin1Char('{')))
            result.remove(strayJsonTail);
    }
    const QString cleanBase = result.trimmed();
    result = cleanBase;

    // B-P2（第 138 条）：拿不准就保留用户正文。
    // 1) 开头句分两种：有“好的/当然”应答时放宽；无应答时必须命中“您/你+写作动词+冒号”或明确交付固定句式，不再删“这里是/为您/给您”正文开头。
    static const QRegularExpression end(R"([。！？：!?:\n])");
    static const QRegularExpression ack(QStringLiteral("^(?:好的|好呀|好啦|好哒|当然(?:可以)?|没问题|行|收到|明白)[。！!：:]?$"));
    static const QRegularExpression affirmOpener(QStringLiteral("^(?:好的|好呀|好啦|好哒|当然(?:可以)?|没问题|收到|明白)[，,！!]\\s*"));
    static const QRegularExpression afterAck(QStringLiteral(
        "^(?:我来|我(?:为|给|帮|替)|(?:这(?:份|篇|封|个|首|段|则).{0,12})?(?:已)?(?:根据|按照?)(?:了)?[您你]|(?:这|这里|以下|下面)(?:是|为).{1,30}[：:]$|"
        "(?:下面|接下来)?(?:为|给|帮).{1,10}(?:写|撰|起草|草拟|拟定|编|创作|准备|整理|生成|润色|改写|修改|讲|做|克服|完成)|"
        "(?:这|以下|下面)是.{0,10}(?:为|给)[您你])"));
    static const QList<QRegularExpression> bareOpeners{
        QRegularExpression(QStringLiteral("^(?:以下|下面|这|这里)(?:就)?(?:是|为).{0,16}(?:为|给|帮)[您你].{0,16}(?:写|撰|起草|草拟|拟定|编|创作|准备|整理|生成|润色|改写|修改|讲|做|克服|完成).{0,20}[：:]$")),
        QRegularExpression(QStringLiteral("^我(?:来|已|已经)?(?:为|给|帮|替)[您你].{0,20}(?:写|撰|起草|草拟|拟定|编|创作|准备|整理|生成|润色|改写|修改|讲|做|克服|完成).{0,24}[：:]$")),
        QRegularExpression(QStringLiteral("^这是[您你](?:想)?(?:要|需要)的.{1,16}[：:]$")),
        QRegularExpression(QStringLiteral("^(?:以下|下面|这)是(?:一|这)(?:份|篇|封|个|首|段|则).{0,30}供(?:[您你])?参考.{0,4}[：:。]$")),
        QRegularExpression(QStringLiteral("^(?:已)?(?:根据|按照?)[您你](?:提供)?的.{0,10}[，,].{0,8}(?:写|撰|起草|草拟|拟定|编|创作|准备|整理|生成|润色|改写|修改|讲|做|克服|完成).{0,20}[：:。]$")),
        QRegularExpression(QStringLiteral("^(?:以下|下面)(?:是|为)(?:正文|全文|草稿|初稿)(?:内容)?[：:]$")),
        QRegularExpression(QStringLiteral("^(?:草稿|正文|内容|修改后的内容|润色后的内容)如下[：:]$")),
    };
    const auto matchesBare = [](const QString& sentence) {
        for (const auto& rx : bareOpeners)
            if (rx.match(sentence).hasMatch()) return true;
        return false;
    };
    static const QRegularExpression quoteOrHeading(QStringLiteral("^[“「『\"'#]"));
    static const QRegularExpression stubIntro(QStringLiteral("(?:故事|这篇|这份|这封|全文|本文|内容|风格|语气|字数|篇幅)"));
    static const QRegularExpression keepStub(QStringLiteral("^(?:#|[-*+]\\s|\\d+[.、)）]|尊敬的|各位|亲爱的|[“「『\"'])"));
    static const QRegularExpression leadingRule(QStringLiteral("^[-*_]{3,}\\s*\\n+"));

    QStringList strippedOpeners;
    bool acked = false;
    bool strippedOpener = false;
    for (int i = 0; i < 3; ++i) {
        if (quoteOrHeading.match(result).hasMatch()) break;
        const auto m = end.match(result);
        if (!m.hasMatch() || m.capturedStart() >= 65) break;
        const QString first = result.left(m.capturedEnd()).trimmed();
        const QString rest = result.mid(m.capturedEnd());
        const QString restTrimmed = rest.trimmed();
        if (restTrimmed.isEmpty()) break;
        const auto am = affirmOpener.match(first);
        const QString body = am.hasMatch() ? first.mid(am.capturedEnd()) : first;
        bool hit = false;
        if (ack.match(first).hasMatch()) {
            hit = true;
            acked = true;
        } else if (am.hasMatch() || acked) {
            hit = afterAck.match(body).hasMatch() || matchesBare(body);
        } else {
            hit = matchesBare(first);
        }
        if (!hit) break;
        if (am.hasMatch()) acked = true;
        strippedOpener = true;
        strippedOpeners << first;
        if (m.captured() != QStringLiteral("\n")) {
            const auto paraBreak = rest.indexOf(QStringLiteral("\n\n"));
            if (paraBreak > 0) {
                const QString stub = rest.left(paraBreak).trimmed();
                const QString afterStub = rest.mid(paraBreak + 2).trimmed();
                if (!stub.isEmpty() && stub.size() <= 65 && stubIntro.match(stub).hasMatch()
                    && !keepStub.match(stub).hasMatch() && !afterStub.isEmpty()) {
                    strippedOpeners << stub;
                    result = afterStub;
                    continue;
                }
            }
        }
        result = restTrimmed;
    }
    if (ack.match(result).hasMatch()) {
        if (strippedNotice) strippedNotice->clear();
        return cleanBase;
    }
    if (strippedOpener) {
        while (leadingRule.match(result).hasMatch()) {
            const QString afterRule = QString(result).remove(leadingRule).trimmed();
            if (afterRule.isEmpty()) break;
            result = afterRule;
        }
    }

    // 2) 文末附注清洗：不再把“温馨提示/特别提醒/注/备注/提示”及正文里的“如需请假请告知班主任”当附注删掉。
    static const QRegularExpression ruleLine(QStringLiteral("^[-*_]{3,}$"));
    static const QRegularExpression metaNote(QStringLiteral(
        "^(?:[（(]\\s*)?(?:\\*\\*)?(?:发言时长|演讲时长|预计时长|朗读时长|字数统计|总字数|全文约|写作说明|修改说明|改写说明|使用建议)(?:\\*\\*)?\\s*[：:]?"));
    static const QRegularExpression assistantVoice(QStringLiteral(
        "^(?:[（(]\\s*)?(?:以上(?:是|内容|为)|如需|如果(?:您|需要|有)|如有|若需|需要我|希望(?:这|本)(?:份|篇|封|个|首)|您可以|您也可以)"
        "(?=.{0,110}(?:告诉我|跟我说|我(?:可以|会|能|再)?(?:为|帮|给)[您你]|需要我|对[您你]有(?:所)?帮助))"
        "(?=.*(?:修改|调整|补充|润色|完善|优化|改动|语气|字数|风格|措辞|版本|内容|稿|帮助))"));
    static const QRegularExpression afterRuleNote(QStringLiteral(
        "(?:告诉我|我(?:可以|会|能)?(?:为|帮|给)[您你]|[您你]可以.{0,16}(?:补充|修改|调整|替换)|供[您你]?参考|稍作调整)"));
    static const QRegularExpression closingAsk(QStringLiteral(
        "^(?:还)?需要我.{0,24}(?:修改|调整|补充|润色|完善|优化|改动|语气|字数|风格|措辞|版本|内容|稿).{0,16}(?:吗)?[？?]$"));
    static const QRegularExpression storySignOff(QStringLiteral("^(?:这个)?故事讲完(?:了|啦).{0,45}$"));

    QStringList paras = result.split(QRegularExpression(QStringLiteral("\\n\\s*\\n")), Qt::SkipEmptyParts);
    const QString beforeTrailing = paras.join(QStringLiteral("\n\n")).trimmed();
    QStringList strippedTrailers;
    int lastRule = -1;
    for (int i = 0; i < paras.size(); ++i)
        if (ruleLine.match(paras.at(i).trimmed()).hasMatch()) lastRule = i;
    if (lastRule > 0 && lastRule < paras.size() - 1) {
        QStringList tail;
        for (int i = lastRule + 1; i < paras.size(); ++i) tail << paras.at(i).trimmed();
        const bool allNotes = tail.size() <= 4 && std::all_of(tail.cbegin(), tail.cend(), [](const QString& p) {
            return p.size() <= 200 && (metaNote.match(p).hasMatch() || afterRuleNote.match(p).hasMatch());
        });
        if (allNotes) {
            strippedTrailers << tail;
            paras = paras.mid(0, lastRule);
        }
    }
    while (paras.size() > 1) {
        const QString tail = paras.last().trimmed();
        if (metaNote.match(tail).hasMatch() || (tail.size() <= 120 && assistantVoice.match(tail).hasMatch())
            || closingAsk.match(tail).hasMatch() || storySignOff.match(tail).hasMatch()) {
            strippedTrailers.prepend(tail);
            paras.removeLast();
            while (paras.size() > 1 && ruleLine.match(paras.last().trimmed()).hasMatch())
                paras.removeLast();
            continue;
        }
        break;
    }
    QString finalText = paras.join(QStringLiteral("\n\n")).trimmed();
    if (finalText.isEmpty()) {
        finalText = beforeTrailing;
        strippedTrailers.clear();
    }
    if (strippedNotice) {
        QStringList notes;
        if (!strippedOpeners.isEmpty()) {
            const QString s = strippedOpeners.join(QStringLiteral(" ")).simplified();
            notes << QStringLiteral("已去掉开头的说明：%1").arg(s.size() > 50 ? s.left(50) + QStringLiteral("…") : s);
        }
        if (!strippedTrailers.isEmpty()) {
            const QString s = strippedTrailers.join(QStringLiteral(" ")).simplified();
            notes << QStringLiteral("已去掉文末附注：%1").arg(s.size() > 50 ? s.left(50) + QStringLiteral("…") : s);
        }
        *strippedNotice = notes.join(QStringLiteral("；"));
    }
    return finalText;
}

QString cleanRewrite(const QString& text)
{
    QString result = stripThinking(text);
    result.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    QStringList lines = result.split(QLatin1Char('\n'));
    for (int i = lines.size() - 1; i >= 0; --i)
        if (lines[i].trimmed().startsWith(QStringLiteral("```"))) lines.removeAt(i);
    while (!lines.isEmpty() && lines.first().trimmed().isEmpty()) lines.removeFirst();
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty()) lines.removeLast();
    // "以下是润色后的文字：" and the like, when more text follows.
    static const QRegularExpression intro(QStringLiteral(
        "^.{0,30}(以下|如下|润色|改写|修改|纠正|改正|翻译|精简|扩写|结果|版本|译文|Here)[^\\n]{0,30}[：:]\\s*$"));
    if (lines.size() > 1 && intro.match(lines.first().trimmed()).hasMatch()) {
        lines.removeFirst();
        while (!lines.isEmpty() && lines.first().trimmed().isEmpty()) lines.removeFirst();
    }
    static const QRegularExpression headingMark(QStringLiteral("^\\s*#{1,6}\\s+"));
    static const QRegularExpression emphasis(QStringLiteral("\\*\\*(.+?)\\*\\*|__(.+?)__"));
    // Markdown ends lines with two spaces to force a break; in the document they are stray spaces.
    static const QRegularExpression trailingSpace(QStringLiteral("[ \\t\\x{00A0}]+$"));
    for (QString& line : lines) {
        line.remove(headingMark);
        line.replace(emphasis, QStringLiteral("\\1\\2"));
        line.remove(trailingSpace);
    }
    // A closing note about the answer ("（注：以上内容……）") is not part of the text.
    static const QRegularExpression note(QStringLiteral("^[（(]?\\s*(注|备注|说明|提示)\\s*[：:]"));
    while (lines.size() > 1 && (lines.last().trimmed().isEmpty() || note.match(lines.last().trimmed()).hasMatch()))
        lines.removeLast();
    result = lines.join(QLatin1Char('\n')).trimmed();
    // Quotes around the whole answer, when the answer itself contains no others.
    const QList<QPair<QChar, QChar>> quotes{{QChar(0x201C), QChar(0x201D)}, {QLatin1Char('"'), QLatin1Char('"')},
                                            {QChar(0x300C), QChar(0x300D)}};
    for (const auto& pair : quotes) {
        if (result.size() > 2 && result.startsWith(pair.first) && result.endsWith(pair.second)
            && result.count(pair.first) == (pair.first == pair.second ? 2 : 1)) {
            result = result.mid(1, result.size() - 2).trimmed();
            break;
        }
    }
    return result;
}

namespace {

// A line without Markdown marks, list numbers or leading symbols, for comparing.
QString plainLine(const QString& line)
{
    static const QRegularExpression marks(QStringLiteral("^[\\s#>*+\\-]*(\\d+[.、)）]\\s*)?"));
    QString text = line;
    text.remove(marks);
    text.remove(QStringLiteral("**"));
    text.remove(QStringLiteral("__"));
    while (!text.isEmpty() && (text.front().isPunct() || text.front().isSymbol() || text.front().isSpace()))
        text.remove(0, 1);
    return text.simplified();
}

bool markdownBlockLine(const QString& line)
{
    static const QRegularExpression block(QStringLiteral("^\\s*(#{1,6}\\s|[-*+]\\s|\\d+[.、)]\\s|\\|)"));
    return block.match(line).hasMatch();
}

} // namespace

bool looksLikeMarkdown(const QString& text)
{
    static const QRegularExpression heading(QStringLiteral("(^|\\n)\\s*#{1,6}\\s+\\S"));
    static const QRegularExpression list(QStringLiteral("(^|\\n)\\s*([-*+]|\\d+[.、)])\\s+\\S"));
    static const QRegularExpression strong(QStringLiteral("\\*\\*[^*\\n]+\\*\\*"));
    static const QRegularExpression table(QStringLiteral("(^|\\n)\\s*\\|?\\s*:?-{3,}"));
    if (heading.match(text).hasMatch() || strong.match(text).hasMatch() || table.match(text).hasMatch()) return true;
    int items = 0;
    for (auto it = list.globalMatch(text); it.hasNext(); it.next()) ++items;
    return items >= 2;
}

QString withoutEchoedText(const QString& reply, const QStringList& written)
{
    QSet<QString> writtenLines;
    for (const QString& text : written)
        for (const QString& line : text.split(QLatin1Char('\n')))
            if (const QString plain = plainLine(line); plain.size() >= 6) writtenLines.insert(plain);
    if (writtenLines.isEmpty()) return reply;
    const QStringList lines = reply.split(QLatin1Char('\n'));
    int firstEcho = -1;
    int echoed = 0;
    for (int i = 0; i < lines.size(); ++i) {
        const QString plain = plainLine(lines[i]);
        if (plain.size() < 6 || !writtenLines.contains(plain)) continue;
        ++echoed;
        if (firstEcho < 0) firstEcho = i;
    }
    if (echoed < 2 && !(echoed == 1 && writtenLines.size() == 1)) return reply;
    // Keep what comes before the repeated text and before any heading or list leading into it.
    QStringList kept;
    for (int i = 0; i < firstEcho && !markdownBlockLine(lines[i]); ++i) kept << lines[i];
    while (!kept.isEmpty() && kept.last().trimmed().isEmpty()) kept.removeLast();
    if (!kept.isEmpty() && (kept.last().trimmed().endsWith(QChar(0xFF1A)) || kept.last().trimmed().endsWith(QLatin1Char(':'))))
        kept.removeLast(); // "内容如下：" announced the part that is gone
    const QString head = kept.join(QLatin1Char('\n')).trimmed();
    return head.isEmpty() ? QStringLiteral("已经写进文档了，可以在文档里查看。需要调整的话告诉我。") : head;
}

} // namespace openoffice
