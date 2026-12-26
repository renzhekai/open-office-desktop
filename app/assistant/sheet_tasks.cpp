// Excel: what the model is shown of a sheet, formulas, and plans for its look.
#include "task_helpers.h"
#include "document_style.h"
#include "system_fonts.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace openoffice {

QString sheetContext(const QJsonObject& read)
{
    static const QRegularExpression start(QStringLiteral("^([A-Za-z]+)([0-9]+)"));
    const QRegularExpressionMatch at = start.match(read.value(QStringLiteral("range")).toString());
    int column = 0;
    for (const QChar letter : at.captured(1).toUpper()) column = column * 26 + (letter.unicode() - 'A' + 1);
    column = std::max(column - 1, 0);
    const int firstRow = at.hasMatch() ? at.captured(2).toInt() : 1;
    const auto letters = [](int c) {
        QString text;
        for (++c; c > 0; c = (c - 1) / 26) text.prepend(QChar('A' + (c - 1) % 26));
        return text;
    };
    const QJsonArray rows = read.value(QStringLiteral("rows")).toArray();
    const QJsonObject formulas = read.value(QStringLiteral("formulas")).toObject();
    int width = 0;
    for (const QJsonValue& row : rows) width = std::max(width, int(row.toArray().size()));
    QString text;
    const QJsonArray sheets = read.value(QStringLiteral("sheets")).toArray();
    if (sheets.size() > 1) {
        QStringList names;
        for (const QJsonValue& sheet : sheets) names << sheet.toString();
        text += QStringLiteral("这个文件有 %1 个工作表：%2；现在显示的是“%3”。\n").arg(sheets.size())
                    .arg(names.join(QStringLiteral("、")),
                         read.value(QStringLiteral("active")).toString(read.value(QStringLiteral("sheet")).toString()));
    }
    text += QStringLiteral("工作表“%1”（读到的范围 %2").arg(read.value(QStringLiteral("sheet")).toString(),
                                                         read.value(QStringLiteral("range")).toString());
    if (!read.value(QStringLiteral("selection")).toString().isEmpty())
        text += QStringLiteral("；选中 ") + read.value(QStringLiteral("selection")).toString();
    text += QStringLiteral("）：\n列 |");
    for (int c = 0; c < width; ++c) text += QLatin1Char(' ') + letters(column + c) + QStringLiteral(" |");
    QSet<int> hidden;
    for (const QJsonValue& row : read.value(QStringLiteral("hiddenRows")).toArray()) hidden.insert(row.toInt());
    for (int r = 0; r < rows.size(); ++r) {
        text += QStringLiteral("\n%1%2 |").arg(firstRow + r).arg(hidden.contains(firstRow + r) ? QStringLiteral("（隐藏）") : QString());
        const QJsonArray cells = rows[r].toArray();
        for (int c = 0; c < width; ++c) {
            const QString name = letters(column + c) + QString::number(firstRow + r);
            QString value = cells.at(c).toVariant().toString();
            if (formulas.contains(name)) value += QStringLiteral("（公式 %1）").arg(formulas.value(name).toString());
            text += QLatin1Char(' ') + value + QStringLiteral(" |");
        }
    }
    if (!read.value(QStringLiteral("truncated")).toBool() && rows.size() >= 3 && width >= 2) {
        struct NumericSummary { int column = 0, highRow = 0, lowRow = 0; double high = 0, low = 0, sum = 0; int count = 0; QString highLabel, lowLabel; };
        QList<NumericSummary> summaries;
        static const QRegularExpression summaryRowLabel(
            QStringLiteral("^(?:合计|总计|小计|汇总|总和|平均|均值|平均[值数]?|total|subtotal|grand\\s*total|average|avg|sum)(?:[:：\\s（(].*)?$"),
            QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression summaryFormula(
            QStringLiteral("^\\s*=\\s*(?:SUM|AVERAGE|SUBTOTAL|AGGREGATE)\\s*\\("),
            QRegularExpression::CaseInsensitiveOption);
        for (int c = 0; c < width && summaries.size() < 10; ++c) {
            NumericSummary summary;
            summary.column = c;
            for (int r = 1; r < rows.size(); ++r) {
                const int rowNumber = firstRow + r;
                if (hidden.contains(rowNumber)) continue;
                const auto cells = rows.at(r).toArray();
                if (c >= cells.size()) continue;
                const QString label = cells.isEmpty() ? QString() : cells.first().toVariant().toString().trimmed();
                if (summaryRowLabel.match(label).hasMatch()) continue;
                if (label.isEmpty() && c > 1 && cells.size() > 1
                    && summaryRowLabel.match(cells.at(1).toVariant().toString().trimmed()).hasMatch())
                    continue;
                const QString cellName = letters(column + c) + QString::number(rowNumber);
                if (formulas.contains(cellName) && summaryFormula.match(formulas.value(cellName).toString()).hasMatch())
                    continue;
                bool ok = false;
                const double value = cells.at(c).toVariant().toString().trimmed().toDouble(&ok);
                if (!ok) continue;
                if (!summary.count || value > summary.high) { summary.high = value; summary.highRow = rowNumber; summary.highLabel = label; }
                if (!summary.count || value < summary.low) { summary.low = value; summary.lowRow = rowNumber; summary.lowLabel = label; }
                summary.sum += value;
                ++summary.count;
            }
            if (summary.count >= 2) summaries << summary;
        }
        if (!summaries.isEmpty()) {
            text += QStringLiteral("\n数值列统计（供核对，以表格原值为准）");
            const auto format = [](double value) { return QString::number(value, 'g', 15); };
            for (const auto& summary : summaries) {
                const auto header = rows.first().toArray();
                const QString title = summary.column < header.size() ? header.at(summary.column).toVariant().toString().trimmed() : QString();
                const QString highLabel = summary.highLabel.isEmpty() ? QString() : QStringLiteral(" ") + summary.highLabel;
                const QString lowLabel = summary.lowLabel.isEmpty() ? QString() : QStringLiteral(" ") + summary.lowLabel;
                text += QStringLiteral("\n%1（%2列）：最高 %3（第%4行%5），最低 %6（第%7行%8），合计 %9")
                    .arg(title.isEmpty() ? letters(column + summary.column) : title, letters(column + summary.column),
                         format(summary.high), QString::number(summary.highRow), highLabel,
                         format(summary.low), QString::number(summary.lowRow), lowLabel, format(summary.sum));
            }
        }
    }
    const QJsonObject styles = read.value(QStringLiteral("styles")).toObject();
    QStringList bold, fills;
    for (auto it = styles.begin(); it != styles.end(); ++it) {
        const QJsonObject style = it.value().toObject();
        if (style.value(QStringLiteral("bold")).toBool()) bold << it.key();
        if (style.contains(QStringLiteral("fill"))) fills << it.key() + QLatin1Char(' ') + style.value(QStringLiteral("fill")).toString();
    }
    if (!bold.isEmpty()) text += QStringLiteral("\n加粗的格：") + bold.mid(0, 40).join(QStringLiteral("、"));
    if (!fills.isEmpty()) text += QStringLiteral("\n有底色的格：") + fills.mid(0, 40).join(QStringLiteral("、"));
    const QJsonObject filter = read.value(QStringLiteral("filter")).toObject();
    if (!filter.isEmpty())
        text += QStringLiteral("\n筛选：%1，隐藏了 %2 行").arg(filter.value(QStringLiteral("range")).toString())
                    .arg(filter.value(QStringLiteral("hiddenRows")).toInt());
    const QJsonArray charts = read.value(QStringLiteral("charts")).toArray();
    if (!charts.isEmpty()) {
        QStringList titles;
        for (const QJsonValue& chart : charts) {
            const QString title = chart.toObject().value(QStringLiteral("title")).toString();
            titles << (title.isEmpty() ? QStringLiteral("（无标题）") : QStringLiteral("“%1”").arg(title));
        }
        text += QStringLiteral("\n图表 %1 张：%2").arg(charts.size()).arg(titles.join(QStringLiteral("、")));
    }
    if (read.value(QStringLiteral("truncated")).toBool()) text += QStringLiteral("\n（表格更大，只读了前 60 行 × 26 列。）");
    return text;
}

QString alignedFormulaStart(const QString& start, const QJsonArray& rows)
{
    static const QRegularExpression cell(QStringLiteral("^\\$?([A-Za-z]{1,3})\\$?([0-9]{1,7})$"));
    static const QRegularExpression reference(QStringLiteral("(?<![A-Za-z0-9_.])\\$?[A-Za-z]{1,3}\\$?([0-9]{1,7})(?![0-9(A-Za-z_])"));
    const QRegularExpressionMatch at = cell.match(start.trimmed());
    if (!at.hasMatch()) return start;
    const int top = at.captured(2).toInt();
    int shift = 0;
    bool seen = false;
    for (int r = 0; r < rows.size(); ++r) {
        for (const QJsonValue& value : rows[r].toArray()) {
            const QString text = value.toVariant().toString();
            if (!text.startsWith(QLatin1Char('='))) continue;
            QSet<int> referenced;
            for (auto it = reference.globalMatch(text.mid(1)); it.hasNext();) referenced.insert(it.next().captured(1).toInt());
            if (referenced.size() != 1) continue; // a total over many rows says nothing about the row it is on
            const int delta = *referenced.begin() - (top + r);
            if (seen && delta != shift) return start; // they disagree: leave it
            shift = delta;
            seen = true;
        }
    }
    if (!seen || (shift != -1 && shift != 1) || top + shift < 1) return start;
    return at.captured(1).toUpper() + QString::number(top + shift);
}

void normalizeCellsSet(QString& start, QJsonArray& rows)
{
    const QString aligned = alignedFormulaStart(start, rows);
    if (aligned != start) start = aligned;
    static const QRegularExpression cell(QStringLiteral("^\\$?([A-Za-z]{1,3})\\$?([0-9]{1,7})$"));
    const auto match = cell.match(start.trimmed());
    if (!match.hasMatch() || match.captured(2).toInt() < 2 || rows.size() < 2) return;
    for (const auto& value : rows) if (!value.isArray() || value.toArray().size() != 2) return;
    const auto first = rows.first().toArray();
    const QString header = first.at(0).toString();
    if (header.trimmed().isEmpty() || header.startsWith('=')) return;
    for (int r = 0; r < rows.size(); ++r) {
        const auto row=rows.at(r).toArray();
        if (r && !row.at(0).toString().trimmed().isEmpty()) return;
        const QString formula=row.at(1).toString();
        if (!formula.startsWith('=')) return;
        static const QRegularExpression refs(R"((?<![A-Za-z0-9_.])\$?[A-Za-z]{1,3}\$?([0-9]{1,7})(?![0-9A-Za-z_]))");
        QSet<int> refsInFormula;
        for(auto it=refs.globalMatch(formula.mid(1));it.hasNext();) refsInFormula.insert(it.next().captured(1).toInt());
        if (refsInFormula.size()!=1 || *refsInFormula.begin()!=match.captured(2).toInt()+r) return;
    }
    start = match.captured(1).toUpper() + QString::number(match.captured(2).toInt() - 1);
    QJsonArray normalized;
    normalized.append(QJsonArray{header});
    for (int r = 0; r < rows.size(); ++r) normalized.append(QJsonArray{rows.at(r).toArray().at(1)});
    rows=normalized;
}

namespace {

struct SheetHeader {
    int firstColumn = 0; // of the range read
    int firstRow = 1;
    int lastRow = 1;
    QStringList headers; // the first row's texts, one per column
    QList<QStringList> columns; // each column's other cells
};

QString columnLetters(int column)
{
    QString text;
    for (++column; column > 0; column = (column - 1) / 26) text.prepend(QChar('A' + (column - 1) % 26));
    return text;
}

int columnIndex(const QString& letters)
{
    int column = 0;
    for (const QChar letter : letters.toUpper()) column = column * 26 + (letter.unicode() - 'A' + 1);
    return column - 1;
}

SheetHeader sheetHeader(const QJsonObject& read)
{
    static const QRegularExpression start(QStringLiteral("^([A-Za-z]+)([0-9]+)"));
    SheetHeader header;
    const QRegularExpressionMatch at = start.match(read.value(QStringLiteral("range")).toString());
    if (at.hasMatch()) {
        header.firstColumn = columnIndex(at.captured(1));
        header.firstRow = at.captured(2).toInt();
    }
    const QJsonArray rows = read.value(QStringLiteral("rows")).toArray();
    header.lastRow = header.firstRow + std::max(int(rows.size()) - 1, 0);
    const QJsonArray first = rows.isEmpty() ? QJsonArray() : rows.first().toArray();
    for (const QJsonValue& cell : first) header.headers << cell.toVariant().toString().trimmed();
    header.columns.resize(header.headers.size());
    for (int r = 1; r < rows.size(); ++r) {
        const QJsonArray cells = rows[r].toArray();
        for (int c = 0; c < header.headers.size() && c < cells.size(); ++c) header.columns[c] << cells[c].toVariant().toString().trimmed();
    }
    return header;
}

// The headers the request names: each header (not a number) found in it, the longest when one
// contains another ("销售额" over "销售").
QList<int> namedHeaders(const QString& request, const SheetHeader& header)
{
    QList<int> named;
    for (int c = 0; c < header.headers.size(); ++c) {
        const QString text = header.headers[c];
        bool number = false;
        text.toDouble(&number);
        if (text.isEmpty() || number || !request.contains(text, Qt::CaseInsensitive)) continue;
        named << c;
    }
    QList<int> longest;
    for (int c : named) {
        const bool inside = std::any_of(named.begin(), named.end(), [&](int other) {
            return other != c && header.headers[other].size() > header.headers[c].size()
                && header.headers[other].contains(header.headers[c], Qt::CaseInsensitive);
        });
        if (!inside) longest << c;
    }
    return longest;
}

// Which column (0-based, in the range read) a model's column means: a header text or a letter.
int chosenColumn(const QString& chosen, const SheetHeader& header)
{
    const QString text = chosen.trimmed();
    const int byHeader = header.headers.indexOf(text);
    if (byHeader >= 0) return byHeader;
    static const QRegularExpression letters(QStringLiteral("^\\$?([A-Za-z]{1,3})(\\$?[0-9]{1,7})?$"));
    const QRegularExpressionMatch match = letters.match(text);
    return match.hasMatch() ? columnIndex(match.captured(1)) - header.firstColumn : -1;
}

} // namespace

QString sheetColumnFor(const QString& request, const QJsonObject& read, const QString& chosen, const QStringList& values)
{
    if (chosen.isEmpty()) return chosen; // 仅启用表头筛选按钮时不推断列。
    const SheetHeader header = sheetHeader(read);
    if (header.headers.isEmpty()) return chosen;
    const int current = chosenColumn(chosen, header);
    // Values to keep say which column they are in ("只看华东的销售额" keeps 华东 rows of 区域,
    // whatever header the request also names); the request's header only counts without them.
    if (!values.isEmpty()) {
        const auto holds = [&header, &values](int c) {
            const QStringList& cells = header.columns[c];
            return std::all_of(values.begin(), values.end(), [&cells](const QString& value) { return cells.contains(value.trimmed()); });
        };
        if (current >= 0 && current < header.columns.size() && holds(current)) return chosen;
        QList<int> holding;
        for (int c = 0; c < header.columns.size(); ++c)
            if (holds(c)) holding << c;
        return holding.size() == 1 ? columnLetters(header.firstColumn + holding.first()) : chosen;
    }
    const QList<int> named = namedHeaders(request, header);
    if (named.size() == 1)
        return named.first() == current ? chosen : columnLetters(header.firstColumn + named.first());
    return chosen;
}

QString chartRangeFor(const QString& request, const QJsonObject& read, const QString& chosen)
{
    const SheetHeader header = sheetHeader(read);
    const QList<int> named = namedHeaders(request, header);
    if (named.size() < 2 || header.lastRow <= header.firstRow) return chosen;
    // The columns the model's range covers.
    static const QRegularExpression area(QStringLiteral("\\$?([A-Za-z]{1,3})\\$?[0-9]{1,7}(?::\\$?([A-Za-z]{1,3})\\$?[0-9]{1,7})?"));
    QSet<int> covered;
    for (auto it = area.globalMatch(chosen); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        const int from = columnIndex(match.captured(1)) - header.firstColumn;
        const int to = match.captured(2).isEmpty() ? from : columnIndex(match.captured(2)) - header.firstColumn;
        for (int c = std::min(from, to); c <= std::max(from, to); ++c) covered.insert(c);
    }
    QList<int> sorted = named;
    std::sort(sorted.begin(), sorted.end());
    if (covered == QSet<int>(sorted.begin(), sorted.end())) return chosen;
    QStringList areas;
    for (int c : sorted) {
        const QString letters = columnLetters(header.firstColumn + c);
        areas << QStringLiteral("%1%2:%1%3").arg(letters).arg(header.firstRow).arg(header.lastRow);
    }
    return areas.join(QLatin1Char(','));
}

namespace {

// One cell of what sheet.read gave, by sheet row (1-based) and column (0-based).
struct SheetCells {
    QJsonArray rows;
    QJsonObject formulas;
    int originRow = 1;
    int originColumn = 0;
    QString text(int row, int column) const
    {
        const int r = row - originRow, c = column - originColumn;
        if (r < 0 || r >= rows.size() || c < 0) return {};
        const auto values = rows.at(r).toArray();
        return c < values.size() ? values.at(c).toVariant().toString().trimmed() : QString();
    }
    QString formula(int row, int column) const
    {
        return formulas.value(columnLetters(column) + QString::number(row)).toString();
    }
    bool number(int row, int column, double* value = nullptr) const
    {
        bool ok = false;
        const double v = text(row, column).toDouble(&ok);
        if (value) *value = v;
        return ok;
    }
};

bool wholeNumber(double value)
{
    return std::abs(value - std::round(value)) < 1e-9;
}

bool blankSheet(const QJsonObject& read)
{
    if (read["truncated"].toBool() || !read["formulas"].toObject().isEmpty()) return false;
    for (const auto& row : read["rows"].toArray()) {
        if (!row.isArray() && !row.toVariant().toString().trimmed().isEmpty()) return false;
        for (const auto& cell : row.toArray())
            if (!cell.toVariant().toString().trimmed().isEmpty()) return false;
    }
    return true;
}

struct SheetLayout {
    SheetCells cells;
    int left, right, bottom, title, subtitle, header, total;
    bool hasHeader;
};

// 美化、汇总、排序和图表共用同一组表头与明细边界。
std::optional<SheetLayout> sheetLayout(const QJsonObject& read)
{
    static const QRegularExpression used(QStringLiteral("^([A-Z]{1,3})([0-9]+):([A-Z]{1,3})([0-9]+)$"));
    const QRegularExpressionMatch range = used.match(read.value(QStringLiteral("used")).toString());
    if (!range.hasMatch()) return {};
    if (blankSheet(read)) return {};
    const int left = columnIndex(range.captured(1));
    int right = columnIndex(range.captured(3));
    const int top = range.captured(2).toInt();
    int bottom = range.captured(4).toInt();
    SheetCells cells{read.value(QStringLiteral("rows")).toArray(), read.value(QStringLiteral("formulas")).toObject(), top, left};
    static const QRegularExpression origin(QStringLiteral("^([A-Za-z]{1,3})([0-9]+)"));
    if (const QRegularExpressionMatch at = origin.match(read.value(QStringLiteral("range")).toString()); at.hasMatch()) {
        cells.originColumn = columnIndex(at.captured(1));
        cells.originRow = at.captured(2).toInt();
    }
    // 引擎的使用范围可能包含图表锚点或读取时生成的空单元格。只裁掉完整读回的空边。
    if (!read["charts"].toArray().isEmpty() && !read["truncated"].toBool()
        && top == cells.originRow && left == cells.originColumn && bottom - top < cells.rows.size()
        && right - left < 26 && top > 0 && left >= 0 && bottom >= top && right >= left) {
        int lastRow = top, lastCol = left;
        for (int r = top; r <= bottom; ++r)
            for (int c = left; c <= right; ++c)
                if (!cells.text(r, c).isEmpty() || !cells.formula(r, c).isEmpty()) {
                    lastRow = qMax(lastRow, r);
                    lastCol = qMax(lastCol, c);
                }
        bottom = lastRow;
        right = lastCol;
    }
    const int width = right - left + 1;
    if (width <= 0 || right >= 16384 || top <= 0 || top > bottom || bottom > 1048576) return {};
    const auto plainText = [&](int row, int column) {
        const QString text = cells.text(row, column);
        return !text.isEmpty() && cells.formula(row, column).isEmpty() && !cells.number(row, column);
    };

    const auto namesIn = [&](int row) {
        int count = 0;
        for (int c = left; c <= right; ++c) if (plainText(row, c)) ++count;
        return count;
    };
    const auto occupied = [&](int row) {
        int count = 0;
        for (int c = left; c <= right; ++c)
            if (!cells.text(row, c).isEmpty() || !cells.formula(row, c).isEmpty()) ++count;
        return count;
    };
    const int minimum = std::min(width, std::max(2, int(std::ceil(width * 0.6))));
    int titleRow = 0, subtitle = 0, headerRow = top;
    if (width >= 2 && plainText(top, left) && occupied(top) == 1) {
        for (int r = top + 1; r <= std::min(top + 4, bottom); ++r) {
            if (!occupied(r)) continue;
            if (namesIn(r) >= minimum) {
                titleRow = top;
                headerRow = r;
                break;
            }
            if (r == top + 1 && occupied(r) == 1 && plainText(r, left)) subtitle = r;
            else if (cells.text(r, left) != "已完成 / 总任务") break;
        }
    }
    const int dataStart = headerRow + 1;
    // 4 (condition). The total row: the last row's first text says so, or it has two SUM
    //    (SUBTOTAL, AVERAGE) formulas and the row above has none.
    static const QRegularExpression totalWord(QStringLiteral("^(合计|总计|小计|汇总|总额|平均值?|净利润|全年合计|Total|Subtotal|Average)$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression sums(QStringLiteral("^=\\s*(SUM|SUBTOTAL|AVERAGE)\\("), QRegularExpression::CaseInsensitiveOption);
    const auto sumsIn = [&](int row) {
        int n = 0;
        for (int c = left; c <= right; ++c) n += sums.match(cells.formula(row, c)).hasMatch() ? 1 : 0;
        return n;
    };
    int totalRow = 0;
    if (bottom >= dataStart) {
        QString first;
        for (int c = left; c <= right && first.isEmpty(); ++c)
            if (plainText(bottom, c)) first = cells.text(bottom, c).remove(QRegularExpression(QStringLiteral("\\s")));
        static const QRegularExpression vertical(R"(^=\s*(?:SUM|SUBTOTAL|AVERAGE|IF\(COUNT)\([^)]*?([A-Z]+)\$?\d+:\$?\1\$?\d+)", QRegularExpression::CaseInsensitiveOption);
        bool aggregate = false;
        for (int c = left; c <= right; ++c) aggregate |= vertical.match(cells.formula(bottom, c)).hasMatch();
        if (totalWord.match(first).hasMatch() || (first.isEmpty() && aggregate)
            || (sumsIn(bottom) >= 2 && sumsIn(bottom - 1) == 0)) totalRow = bottom;
    }
    return SheetLayout{cells, left, right, bottom, titleRow, titleRow ? subtitle : 0, headerRow, totalRow, namesIn(headerRow) >= minimum};
}

bool moneyHeader(const QString& name)
{
    static const QRegularExpression money("金额|销售额|营收|预算|支出|收入|费用|成本|利润|价格|单价|总价|余额|节余|超支|元|季度|全年合计|毛利|净利|应收|应付");
    return money.match(name).hasMatch() && !name.contains(QRegularExpression("率|比重|占比|编号|日期"));
}

PlannedEdit sheetStep(const QString& place, const AssistantCommand& command, const QString& description = {})
{
    return {place, {}, description.isEmpty() ? describeCommand(command) : description, {},
            {command.name, command.arguments, CommandSource::Assistant}};
}

} // namespace

QList<PlannedEdit> defaultSheetStyle(const QJsonObject& read, const DocumentStyle& style)
{
    const auto layout = sheetLayout(read);
    if (!layout) return {};
    const auto& [cells, left, right, bottom, titleRow, subtitle, headerRow, totalRow, hasHeader] = *layout;
    const int dataStart = headerRow + 1, dataEnd = totalRow ? bottom - 1 : bottom;
    const auto letters = [](int column) { return columnLetters(column); };
    const auto area = [&](int c1, int r1, int c2, int r2) {
        return QStringLiteral("%1%2:%3%4").arg(letters(c1)).arg(r1).arg(letters(c2)).arg(r2);
    };


    const auto format = [](const QJsonObject& arguments) {
        return AssistantCommand{QStringLiteral("cells.format"), arguments, CommandSource::Assistant};
    };
    const auto visual = wordStyleFor(style);
    const StylePalette& colours = visual.palette;
    const QString bodyFont = "Microsoft YaHei";
    const bool masthead = style.pack.id == "keynote-swiss" || style.pack.id == "exec-consulting";
    const QString header = style.pack.tableHeader;
    const bool solid = header == QStringLiteral("solid");
    const bool line = header == QStringLiteral("line");
    const QString ruleColour = colours.primary;
    QList<PlannedEdit> plan;
    const auto shown = [](const QString& text) {
        int width = 0;
        for (const QChar ch : text) width += ch.unicode() >= 0x2E80 ? 2 : 1;
        return width;
    };
    if (titleRow) {
        QJsonObject title{{"range", area(left, titleRow, right, titleRow)}, {"bold", true}, {"fontSize", 14},
                          {"font", style.pack.headingFont}, {"align", "left"}, {"verticalAlign", "center"},
                          {"rowHeight", 30}, {"wrap", false}, {"borders", false},
                          {"fill", masthead ? QStringLiteral("none") : colours.primary},
                          {"color", masthead ? colours.ink : QStringLiteral("#FFFFFF")}};
        if (masthead) {
            title["borderBottom"] = "thin";
            title["borderColor"] = colours.primary;
        }
        plan.append(sheetStep("总标题 " + title["range"].toString(), format(title)));
    }
    if (subtitle)
        plan.append(sheetStep("副标题", format({{"range", area(left, subtitle, right, subtitle)}, {"fontSize", 9.5},
            {"font", bodyFont}, {"color", "#64748B"}, {"fill", "#F1F5F9"}, {"rowHeight", 20}, {"borders", false},
            {"align", "left"}, {"verticalAlign", "center"}, {"merge", true}, {"bold", false}})));
    const QString table = area(left, headerRow, right, bottom);
    QJsonObject tableLook{{"range", table}, {"fontSize", 10}, {"font", bodyFont}, {"color", colours.text},
                          {"verticalAlign", "center"}, {"rowHeight", 22}, {"borders", false},
                          {"borderInsideH", "thin"}, {"borderColor", colours.border},
                          {"fill", visual.pageBackground.isEmpty() ? QStringLiteral("none") : visual.pageBackground}};
    if (line && !totalRow) tableLook["borderBottom"] = "medium";
    plan.append(sheetStep("表格 " + table, format(tableLook), "正文 10 磅，行高 22 磅，垂直居中，只留浅色横线"));
    if (dataStart <= bottom) {
        // 3. The header: bold, 11pt in the heading font, centred, filled by the pack (none in a
        //    three-line table, which has its rules now), 26pt.
        const QString head = area(left, headerRow, right, headerRow);
        QJsonObject headLook{{QStringLiteral("range"), head}, {QStringLiteral("bold"), true}, {QStringLiteral("fontSize"), 11},
                             {QStringLiteral("font"), style.pack.headingFont}, {QStringLiteral("align"), QStringLiteral("center")},
                             {QStringLiteral("fill"), solid ? colours.primary : line ? QStringLiteral("none") : colours.tintStrong},
                             {QStringLiteral("color"), solid ? QStringLiteral("#FFFFFF") : colours.ink}, {QStringLiteral("rowHeight"), 26}};
        headLook["borderTop"] = "medium";
        headLook["borderBottom"] = "thin";
        headLook["borderColor"] = ruleColour;
        plan.append({QStringLiteral("表头 ") + head, QString(),
                     solid  ? QStringLiteral("加粗居中 11 号，深色底白字，行高 26")
                     : line ? QStringLiteral("加粗居中 11 号，上粗线下细线，行高 26")
                            : QStringLiteral("加粗居中 11 号，浅色底，上下主色线，行高 26"),
                     QStringLiteral("一眼分出表头和数据"), format(headLook)});
        // 4. Banded data rows, the total row left out.
        if (style.pack.banded && dataEnd - dataStart + 1 >= 4)
            plan.append({QStringLiteral("数据 ") + area(left, dataStart, right, dataEnd), QString(), QStringLiteral("隔行浅色底"),
                         QStringLiteral("行多时不容易看串行"),
                         format({{QStringLiteral("range"), area(left, dataStart, right, dataEnd)}, {QStringLiteral("bandFill"), colours.tint}})});
        // The end of a light-header table without a total row: a rule in the primary colour.
        if (!solid && !line && !totalRow)
            plan.append({QStringLiteral("底线 ") + area(left, bottom, right, bottom), QString(), QStringLiteral("最下面一条主色粗线"),
                         QStringLiteral("表格到这里结束，一眼看得出"),
                         format({{QStringLiteral("range"), area(left, bottom, right, bottom)}, {QStringLiteral("borderBottom"), QStringLiteral("medium")},
                                 {QStringLiteral("borderColor"), colours.primary}})});

        // 5-9. Each column by what is in it: dates, rates, amounts, short labels, text.
        static const QRegularExpression dateName(QStringLiteral("(日期|时间|截止|开始|结束|创建|更新|出生|入职|到期|交付|签收|年月|date)"),
                                                 QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression notDate(QStringLiteral("(周期|天数|时长|工期|工龄|小时|分钟)"));
        static const QRegularExpression rateName(QStringLiteral("(率|占比|比例|百分比|增长|同比|环比|完成度|份额|比重|%|％)"));
        static const QRegularExpression codeName(QStringLiteral("(编号|代码|编码|序号|工号|学号|邮编|手机|电话|身份证|年份|年度|月份|(?<![A-Za-z])(ID|No\\.?)(?![A-Za-z]))"),
                                                 QRegularExpression::CaseInsensitiveOption);
        struct Look {
            int kind = 0; // 5 date, 6 rate, 7 number, 8 short label, 9 text
            QJsonObject arguments;
        };
        QList<Look> looks;
        // About how wide each column will print, in characters (a CJK character two), for the
        // title: kept on the low side, as a merged title that is wider than the table is cut.
        const int visibleEnd = std::min(bottom, cells.originRow + int(cells.rows.size()) - 1);
        static const QRegularExpression metric("^(行数|字节|大小|指标)(数|值|\\s*[(（]?[KMG]i?B[)）]?)?$", QRegularExpression::CaseInsensitiveOption);
        bool mixedMetrics = false;
        for (int c = left; c <= right && !mixedMetrics; ++c) {
            if (!metric.match(cells.text(headerRow, c)).hasMatch()) continue;
            for (int r = headerRow + 1; r <= dataEnd; ++r) {
                double value = 0;
                if (cells.number(r, c, &value) && !wholeNumber(value)) { mixedMetrics = true; break; }
            }
        }
        bool cents = false;
        for (int c = left; c <= right && !cents; ++c) {
            if (!moneyHeader(cells.text(headerRow, c))) continue;
            for (int r = dataStart; r <= visibleEnd; ++r) {
                double value = 0;
                if (cells.number(r, c, &value) && !wholeNumber(value)) { cents = true; break; }
            }
        }
        int tableWidth = 0;
        for (int c = left; c <= right; ++c) {
            const QString name = cells.text(headerRow, c);
            int filledCells = 0, divided = 0, widest = 0;
            bool numbers = true, whole = true;
            double largest = 0, least = 1e300, most = -1e300;
            for (int r = dataStart; r <= std::min(dataEnd, visibleEnd); ++r) {
                const QString text = cells.text(r, c);
                if (text.isEmpty()) continue;
                ++filledCells;
                int displayWidth = 0;
                for (const QChar ch : text) displayWidth += ch.unicode() >= 0x2E80 ? 2 : 1;
                widest = std::max(widest, displayWidth);
                double v = 0;
                if (!cells.number(r, c, &v)) {
                    numbers = false;
                    continue;
                }
                whole = whole && wholeNumber(v);
                largest = std::max(largest, std::abs(v));
                least = std::min(least, v);
                most = std::max(most, v);
                if (cells.formula(r, c).contains(QLatin1Char('/'))) ++divided;
            }
            numbers = numbers && filledCells > 0;
            Look look;
            if (!filledCells && (name == "日期" || name == "计划开始" || name == "计划完成")) {
                look = {5, {{"numberFormat", "yyyy-mm-dd"}, {"align", "center"}}};
            } else if (!filledCells && rateName.match(name).hasMatch() && !name.contains("汇率")) {
                look = {6, {{"numberFormat", "0.0%"}, {"align", "right"}}};
            } else if (!filledCells && (moneyHeader(name) || name == "数量")) {
                look = {7, {{"numberFormat", name == "数量" ? "#,##0" : "#,##0.00"}, {"align", "right"}}};
            } else if (numbers && dateName.match(name).hasMatch() && !notDate.match(name).hasMatch() && least >= 25569 && most <= 65000) {
                look = {5, {{QStringLiteral("numberFormat"), whole ? QStringLiteral("yyyy-mm-dd") : QStringLiteral("yyyy-mm-dd hh:mm")},
                            {QStringLiteral("align"), QStringLiteral("center")}}};
            } else if (numbers && rateName.match(name).hasMatch() && !name.contains(QStringLiteral("汇率")) && largest <= 5
                       && (!whole || divided * 2 >= filledCells)) {
                look = {6, {{QStringLiteral("numberFormat"), QStringLiteral("0.0%")}, {QStringLiteral("align"), QStringLiteral("right")}}};
            } else if (numbers && !codeName.match(name).hasMatch()) {
                bool allWhole = whole && !(cents && moneyHeader(name)) && !(mixedMetrics && metric.match(name).hasMatch());
                for (int r = dataEnd + 1; r <= bottom; ++r) { // the total row too
                    double v = 0;
                    if (cells.number(r, c, &v)) allWhole = allWhole && wholeNumber(v);
                }
                look = {7, {{QStringLiteral("numberFormat"), allWhole ? QStringLiteral("#,##0") : QStringLiteral("#,##0.00")},
                            {QStringLiteral("align"), QStringLiteral("right")}}};
            } else if (c != left && widest <= 8) {
                look = {8, {{QStringLiteral("align"), QStringLiteral("center")}}};
            } else {
                look = {9, {{QStringLiteral("align"), QStringLiteral("left")}}};
                if (widest > 30) look.arguments.insert(QStringLiteral("wrap"), true);
            }
            looks << look;
            int needed = shown(name) + 1; // the header, bold
            if (look.kind == 5) needed = std::max(needed, whole ? 10 : 16);
            else if (look.kind == 6) needed = std::max(needed, 6);
            else if (look.kind == 7) {
                const int digits = int(std::floor(std::log10(std::max(largest, 1.0)))) + 1;
                needed = std::max(needed, digits + (digits - 1) / 3 + (look.arguments.value(QStringLiteral("numberFormat")).toString().endsWith(QStringLiteral(".00")) ? 3 : 0));
            } else needed = std::max(needed, std::min(widest, 48));
            tableWidth += needed + 1;
        }
        // The title merged across the table and placed as the pack places a document's title,
        // when it fits in the table's width (14pt is about 1.4 times the 10pt text).
        if (titleRow && shown(cells.text(titleRow, left)) * 1.4 + 2 <= tableWidth) {
            QJsonObject& title = plan.first().command.arguments;
            title.insert(QStringLiteral("merge"), true);
            title.insert(QStringLiteral("align"), style.pack.titleAlign);
            plan.first().after = describeCommand(plan.first().command);
        }
        static const QHash<int, QPair<QString, QString>> said{
            {5, {QStringLiteral("日期"), QStringLiteral("去掉多余的 0:00:00，列也窄了")}},
            {6, {QStringLiteral("比率"), QStringLiteral("长小数变成百分比，一眼看懂")}},
            {7, {QStringLiteral("数字"), QStringLiteral("大数好读，小数点对齐")}},
            {8, {QStringLiteral("短文字"), QStringLiteral("短的名字、编号排得整齐")}},
            {9, {QStringLiteral("文字"), QStringLiteral("文字列靠左对齐，太长的自动换行")}}};
        const auto described = [](const QJsonObject& arguments) {
            QStringList words;
            const QString number = arguments.value(QStringLiteral("numberFormat")).toString();
            if (number == QStringLiteral("yyyy-mm-dd")) words << QStringLiteral("只显示日期（2026-09-30）");
            else if (number == QStringLiteral("yyyy-mm-dd hh:mm")) words << QStringLiteral("日期和时间（2026-09-30 08:30）");
            else if (number == QStringLiteral("0.0%")) words << QStringLiteral("百分比，一位小数");
            else if (!number.isEmpty()) words << QStringLiteral("千分位（%1）").arg(number);
            const QString align = arguments.value(QStringLiteral("align")).toString();
            words << (align == QStringLiteral("center") ? QStringLiteral("居中") : align == QStringLiteral("right") ? QStringLiteral("靠右") : QStringLiteral("靠左"));
            if (arguments.value(QStringLiteral("wrap")).toBool()) words << QStringLiteral("自动换行");
            return words.join(QStringLiteral("，"));
        };
        // In the order of the steps; neighbouring columns with the same look in one change.
        for (int kind = 5; kind <= 9; ++kind) {
            for (int c = 0; c < looks.size(); ++c) {
                if (looks[c].kind != kind) continue;
                int last = c;
                while (last + 1 < looks.size() && looks[last + 1].kind == kind && looks[last + 1].arguments == looks[c].arguments) ++last;
                QJsonObject arguments = looks[c].arguments;
                arguments.insert(QStringLiteral("range"), area(left + c, dataStart, left + last, bottom));
                const QString columns = last == c ? QStringLiteral("%1 列").arg(letters(left + c))
                                                  : QStringLiteral("%1–%2 列").arg(letters(left + c), letters(left + last));
                plan.append({said.value(kind).first + QLatin1Char(' ') + columns, QString(), described(looks[c].arguments), said.value(kind).second,
                             format(arguments)});
                c = last;
            }
        }
        static const QRegularExpression statusName("状态|进度|阶段|风险|结果|评级|结论|等级|健康度|热度|预警|达成情况|定位");
        static const QRegularExpression warning("预警|告警|需排查|需纠偏|超支|滞后|延期|阻塞|失败|未达预期");
        struct Status { QStringList labels; QString fill, ink; };
        static const Status red{{"预警", "超支", "滞后", "待复现", "补货预警", "续约预警", "未达预期", "需排查", "异常", "风险", "风险关注", "延期", "警告"}, "#FCE8E6", "#B84A39"};
        static const QList<Status> groups{
            {{"已完成", "已上线", "已修复", "已读完", "超额达成", "达标", "优秀", "费控节降", "高增扩张", "核心利润款", "满座热销",
              "正常", "通过", "节余"}, "#E6F4EA", "#137333"},
            {{"进行中", "开发中", "修复中", "阅读中", "基本达标", "稳健", "预约稳健", "稳健主力款", "跟进中", "审核中"}, "#FEF7E0", "#9A6700"},
            red,
            {{"排期中", "想读", "想看", "待开始", "待启动", "未开始", "挂起", "暂停"}, "#E8F0FE", "#1967D2"}
        };
        for (int c = left; c <= right; ++c) {
            if (!statusName.match(cells.text(headerRow, c)).hasMatch()) continue;
            const int end = std::min(dataEnd, visibleEnd);
            for (int r = dataStart; r <= end; ++r) {
                const auto label = cells.text(r, c).trimmed();
                const auto match = std::find_if(groups.cbegin(), groups.cend(), [&](const Status& group) {
                    return group.labels.contains(label);
                });
                if (match == groups.cend() && (label.size() > 8 || !warning.match(label).hasMatch())) continue;
                const auto& group = match == groups.cend() ? red : *match;
                const int first = r;
                while (r < end && cells.text(r + 1, c).trimmed() == label) ++r;
                const auto address = first == r ? letters(c) + QString::number(r) : area(c, first, c, r);
                plan.append(sheetStep("状态 " + address, format({{"range", address}, {"fill", group.fill},
                    {"color", group.ink}, {"align", "center"}, {"bold", true}}), label));
            }
        }
        // 合计与净利润单独收尾。
        if (totalRow) {
            QJsonObject totalLook{{QStringLiteral("range"), area(left, totalRow, right, totalRow)}, {QStringLiteral("bold"), true},
                                  {QStringLiteral("color"), colours.ink}, {QStringLiteral("rowHeight"), 26},
                                  {"borderTop", "thin"},
                                  {QStringLiteral("borderColor"), ruleColour}};
            if (!line) totalLook.insert(QStringLiteral("fill"), style.pack.banded ? colours.tintStrong : colours.tint);
            const bool accounting = line || style.pack.id == "finance-pine" || style.pack.id == "exec-consulting";
            totalLook["borderBottom"] = accounting ? "double" : "medium";
            plan.append({QStringLiteral("合计 ") + area(left, totalRow, right, totalRow), QString(),
                         accounting ? QStringLiteral("加粗、上细线下双线，行高 26") : QStringLiteral("加粗、主色字、浅色底、上面一条主色线，行高 26"),
                         QStringLiteral("合计和明细分得开"), format(totalLook)});
        }
    }
    plan.append(sheetStep("视图", {"sheet.view", {{"gridlines", false}, {"style", style.pack.id}}}));
    if (hasHeader && dataStart <= dataEnd)
        plan.append(sheetStep("表头", {"sheet.freeze", {{"rows", headerRow}, {"cols", 0}}}));
    // 11. Widths last, after the sizes and formats, the title left out.
    plan.append({QStringLiteral("列宽 %1–%2 列").arg(letters(left), letters(right)), QString(),
                 titleRow ? QStringLiteral("调整到能放下内容（不算总标题）") : QStringLiteral("调整到能放下内容"), QStringLiteral("文字不再被挡住"),
                 AssistantCommand{QStringLiteral("cells.fit"), {{QStringLiteral("range"), table}}, CommandSource::Assistant}});
    // 12. Printed one page wide whatever the widths came to (100% when it fits already).
    plan.append({QStringLiteral("打印"), QString(), QStringLiteral("横向打印，所有列缩到 1 页宽"), QStringLiteral("打印出来不会有几列跑到第 2 页"),
                 AssistantCommand{QStringLiteral("sheet.printFit"), {{"pagesWide", 1}, {"landscape", true}}, CommandSource::Assistant}});
    return plan;
}

QStringList filterValues(const QJsonObject& arguments)
{
    QStringList values;
    for (const QJsonValue& value : arguments.value(QStringLiteral("values")).toArray()) values << value.toVariant().toString();
    static const QRegularExpression compared(QStringLiteral("^(=|<>)\\s*(.+)$"));
    const QRegularExpressionMatch match = compared.match(arguments.value(QStringLiteral("condition")).toString().trimmed());
    bool number = false;
    if (match.hasMatch()) match.captured(2).trimmed().toDouble(&number);
    if (match.hasMatch() && !number) values << match.captured(2).trimmed();
    return values;
}

QStringList sheetsNamedIn(const QString& request, const QJsonObject& read)
{
    QStringList named;
    const QString current = read.value(QStringLiteral("sheet")).toString();
    for (const QJsonValue& sheet : read.value(QStringLiteral("sheets")).toArray()) {
        const QString name = sheet.toString();
        if (!name.isEmpty() && name != current && request.contains(name, Qt::CaseInsensitive) && named.size() < 2) named << name;
    }
    return named;
}

std::optional<AssistantCommand> directSheetCommand(const QString& text)
{
    if (isQuestion(text)) return {};
    QString s = text.trimmed();
    auto cmd = [](const QString& n, const QJsonObject& a) { return AssistantCommand{n, a, CommandSource::User}; };
    if (phrase("取消冻结").match(s).hasMatch()) return cmd("sheet.freeze", {{"unfreeze", true}});
    auto m = phrase(R"(冻结(?:首行|第一行|前\s*([0-9一二三四五六七八九十]+)\s*行)(?:\s*前?\s*([0-9一二三四五六七八九十]+)\s*列)?)").match(s);
    if (m.hasMatch() && s.contains("冻结")) {
        int rows = s.contains("首行") || s.contains("第一行") ? 1 : m.captured(1).isEmpty() ? 0 : ordinal(m.captured(1));
        int cols = m.captured(2).isEmpty() ? 0 : ordinal(m.captured(2));
        return cmd("sheet.freeze", {{"rows", rows}, {"columns", cols}});
    }
    m = phrase(R"((?:把|将)?\s*([A-Z]{1,3}[0-9]+:[A-Z]{1,3}[0-9]+)\s*(?:大于|超过)\s*([0-9.]+)\s*(?:的)?标红)").match(s);
    if (m.hasMatch()) return cmd("cells.conditionalFormat", {{"range", m.captured(1)}, {"rule", "greaterThan"}, {"value", m.captured(2)}, {"fillColor", "#FF0000"}});
    m = phrase(R"(给\s*([A-Z]{1,3}[0-9]+:[A-Z]{1,3}[0-9]+)\s*加上色阶)").match(s);
    if (m.hasMatch()) return cmd("cells.conditionalFormat", {{"range", m.captured(1)}, {"rule", "colorScale"}});
    m = phrase(R"(给\s*([A-Z]{1,3}[0-9]+:[A-Z]{1,3}[0-9]+)\s*加数据条)").match(s);
    if (m.hasMatch()) return cmd("cells.conditionalFormat", {{"range", m.captured(1)}, {"rule", "dataBar"}});
    m = phrase(R"(先按\s*([A-Z]{1,3})\s*列?升序再按\s*([A-Z]{1,3})\s*列?降序排序)").match(s);
    if (m.hasMatch()) return cmd("cells.sort", {{"keys", QJsonArray{m.captured(1) + ":asc", m.captured(2) + ":desc"}}});
    return {};
}

const StylePack* namedSheetStyle(const QString& text)
{
    if (text.contains(phrase("苹果极简|苹果瑞士|瑞士风|keynote-swiss"))) return findStylePack("keynote-swiss");
    if (styleCue(text, "Linear|Stripe|开发者|极客") || text.contains("现代产品风")) return findStylePack("linear-stripe");
    if (text.contains(phrase("投行|exec-consulting"))) return findStylePack("exec-consulting");
    if (text.contains(phrase("东方雅致|东方暖纸|oriental-paper"))) return findStylePack("oriental-paper");
    if (text.contains("三线表")) return findStylePack("academic-three-line");
    if (text.contains("高管看板")) return findStylePack("steady-blue");
    return namedStylePack(text);
}

std::optional<SheetWishPlan> planBlankSheetWish(const QString& text, const StylePack* choice)
{
    if (isQuestion(text) || !text.contains(phrase("做|建|制作|生成|创建|给我|来个|设计|模板"))) return {};
    // 用户提供了具体业务数值数据时，不能硬套空白模板丢弃数据。
    static const QRegularExpression concreteData(QStringLiteral(
        "(?:[¥￥$]\\s*)?\\d+(?:,\\d{3})*(?:\\.\\d+)?\\s*(?:亿元|万元|千元|元|万|亿|%|％|台|套|件|辆|吨|公斤|千克|人|家|次)"));
    int dataMatches = 0;
    for (auto it = concreteData.globalMatch(text); it.hasNext(); it.next()) ++dataMatches;
    if (dataMatches >= 2) return {};
    static const QRegularExpression otherTableKind(QStringLiteral(
        "考勤|薪资|工资|薪酬|人事|员工|库存|进销存|盘点|采购|客户|CRM|线索|合同|发票|报销|资产负债|现金流|排班|课表|成绩|订单|物流|仓库|设备|巡检|缺陷|Bug|需求|阅读|电影|习惯|健身|账单|记账"),
        QRegularExpression::CaseInsensitiveOption);
    if (otherTableKind.match(text).hasMatch()) return {};
    const bool hasProfit = text.contains(phrase("利润表|损益表"));
    const bool hasBudget = text.contains("预算");
    if (hasProfit && hasBudget) return {};
    const bool profit = hasProfit;
    const bool budget = !profit && hasBudget && text.contains(phrase("预算表|预算执行|部门预算|费用预算|项目预算|预算模板"));
    const bool progress = !budget && !profit && text.contains(phrase("项目进度|进度追踪|进度跟踪|里程碑|进度表"));
    if (!budget && !progress && !profit && !text.contains(phrase("销售.*表|明细表|明细汇总|汇总表"))) return {};
    if (!choice) choice = namedSheetStyle(text);
    if (!choice) choice = findStylePack(profit ? "finance-pine" : progress ? "slate-minimal" : "steady-blue");
    if (!choice) return {};

    SheetWishPlan plan;
    plan.title = budget ? "部门预算执行表" : progress ? "项目进度追踪表" : profit ? "财务利润表"
        : text.contains("销售") ? "销售明细汇总表" : "明细汇总表";
    plan.styleId = choice->id;
    const int width = progress ? 8 : 7;
    const int bottom = budget ? 11 : profit ? 12 : 13;
    QJsonArray rows;
    QJsonArray empty;
    for (int c = 0; c < width; ++c) empty.append("");
    for (int r = 1; r <= bottom; ++r) rows.append(empty);
    rows[0] = QJsonArray{plan.title};
    rows[1] = QJsonArray{progress ? "统计周期：【待填】  |  项目名称：【待填】" : "统计周期：【待填】  |  货币单位：元"};
    if (budget) {
        rows[3] = QJsonArray{"部门/项目", "负责人", "预算金额", "实际支出", "节余/超支", "执行率", "备注"};
        for (int r = 5; r <= 10; ++r)
            rows[r - 1] = QJsonArray{"", "", "", "", QString("=IF(C%1=\"\",\"\",C%1-D%1)").arg(r),
                                    QString("=IF(C%1>0,D%1/C%1,\"\")").arg(r), ""};
        rows[10] = QJsonArray{"合计", "", "=SUM(C5:C10)", "=SUM(D5:D10)", "=SUM(E5:E10)", "=IF(C11>0,D11/C11,\"\")", ""};
    } else if (progress) {
        rows[2] = QJsonArray{"已完成 / 总任务", "=COUNTIF(G6:G13,\"已完成\")&\" / \"&COUNTA(B6:B13)", "", "",
                             "平均完成度", "=IF(COUNT(F6:F13),AVERAGE(F6:F13),\"\")"};
        rows[4] = QJsonArray{"编号", "里程碑任务", "负责人", "计划开始", "计划完成", "完成度", "当前状态", "交付物与备注"};
    } else if (profit) {
        rows[3] = QJsonArray{"利润表项目", "第一季度", "第二季度", "第三季度", "第四季度", "全年合计", "占营收比重"};
        const QStringList accounts{"营业收入", "营业成本", "营业毛利", "期间费用", "营业利润", "营业外收支净额", "所得税费用", "净利润"};
        for (int r = 5; r <= bottom; ++r) {
            QJsonArray row{accounts.at(r - 5)};
            for (int c = 1; c <= 4; ++c) {
                const auto col = columnLetters(c);
                if (r == 7) row.append("=" + col + "5-" + col + "6");
                else if (r == 9) row.append("=" + col + "7-" + col + "8");
                else if (r == 12) row.append("=" + col + "9+" + col + "10-" + col + "11");
                else row.append("");
            }
            row.append(QString("=SUM(B%1:E%1)").arg(r));
            row.append(QString("=IF($F$5<>0,F%1/$F$5,\"\")").arg(r));
            rows[r - 1] = row;
        }
    } else {
        rows[3] = QJsonArray{"日期", "类别/部门", "品名/项目", "数量", "单价", "金额", "备注"};
        for (int r = 5; r <= 12; ++r)
            rows[r - 1] = QJsonArray{"", "", "", "", "", QString("=IF(OR(D%1=\"\",E%1=\"\"),\"\",D%1*E%1)").arg(r), ""};
        rows[12] = QJsonArray{"合计", "", "", "=SUM(D5:D12)", "", "=SUM(F5:F12)", ""};
    }
    const QString range = "A1:" + columnLetters(width - 1) + QString::number(bottom);
    plan.edits.append(sheetStep("创建 " + range, {"cells.set", {{"start", "A1"}, {"rows", rows}}},
        progress ? "8 行空白任务，自动统计完成数和平均进度" : profit ? "按季度录入，自动计算毛利、营业利润、净利润和占比"
        : budget ? "6 行空白预算，自动计算节余、执行率和合计" : "8 行空白明细，自动计算金额和合计"));
    // 预览时只使用结构文字，未求值的公式不能当作业务数据或文本标签。
    QJsonObject formulas;
    for (int r = 0; r < rows.size(); ++r) {
        auto row = rows.at(r).toArray();
        for (int c = 0; c < row.size(); ++c) {
            if (!row.at(c).toString().startsWith('=')) continue;
            formulas[columnLetters(c) + QString::number(r + 1)] = row.at(c);
            row[c] = "";
        }
        rows[r] = row;
    }
    const auto style = documentStyle(*choice);
    plan.edits.append(defaultSheetStyle({{"used", range}, {"rows", rows}, {"formulas", formulas}}, style));
    if (!profit) {
        const QString detail = progress ? "A5:H13" : budget ? "A4:G10" : "A4:G12";
        plan.edits.insert(1, sheetStep("启用筛选", {"cells.filter", {{"range", detail}}}));
    }
    if (progress) {
        plan.edits.insert(2, sheetStep("状态下拉", {"cells.validate", {{"range", "G6:G13"},
            {"list", QJsonArray{"待开始", "进行中", "已完成", "延期", "暂停"}}}}));
        plan.edits.insert(1, sheetStep("状态统计", {"cells.format", {{"range", "A3:H3"}, {"fill", style.palette.tint},
            {"color", style.palette.ink}, {"bold", true}, {"rowHeight", 26}, {"verticalAlign", "center"}}}, "突出完成数与平均进度"));
        plan.edits.insert(2, sheetStep("完成度", {"cells.format", {{"range", "F3"}, {"numberFormat", "0.0%"}}}, "按百分比显示"));
    }
    return plan;
}

namespace {

struct WishColumns {
    const SheetLayout& table;
    QList<int> numbers, labels, all;
    int first, last;

    explicit WishColumns(const SheetLayout& layout)
        : table(layout), first(layout.header + int(layout.hasHeader)), last(layout.bottom - int(layout.total != 0))
    {
        static const auto excluded = phrase("编号|号码|代码|编码|序号|工号|学号|邮编|手机|电话|身份证|年份|年度|月份|日期|时间|计划开始|计划完成|^ID$");
        const auto& cells = table.cells;
        for (int c = table.left; c <= table.right; ++c) {
            all << c;
            bool numeric = false, other = false;
            const int visibleEnd = std::min(last, cells.originRow + int(cells.rows.size()) - 1);
            for (int r = first; r <= visibleEnd; ++r) {
                if (cells.text(r, c).isEmpty()) continue;
                if (cells.number(r, c)) numeric = true;
                else other = true;
            }
            if (numeric && !other && !excluded.match(name(c)).hasMatch()) numbers << c;
            else if (numeric || other) labels << c;
        }
    }

    QString name(int c) const { return table.hasHeader ? headerCore(table.cells.text(table.header, c)) : QString(); }

    // 完整列名优先。简称至少两个字，方向词前最近的同分列名优先。
    int pick(const QString& words, const QList<int>& candidates, bool fallback = true) const
    {
        int best = -1, score = -1;
        for (int c : candidates) {
            const QString title = name(c);
            const int pos = int(words.lastIndexOf(title, -1, Qt::CaseInsensitive));
            int rank = !title.isEmpty() && pos >= 0 ? 10000 + 100 * int(title.size()) + pos : 0;
            if (!rank) {
                for (int i = 0; i + 1 < title.size(); ++i)
                    if (words.contains(title.mid(i, 2))) rank = 100;
                if (words.contains("不及格") && title.contains(phrase("分数|成绩|得分"))) rank = 200;
                if (words.contains("完成率") && title.contains("完成度")) rank = 200;
                if (words.contains("金额") && title.contains("销售额")) rank = 50;
            }
            if (!rank && !fallback) continue;
            if (title.contains(phrase("销售额|金额|营收|收入|分数|成绩|部门|类别|分类|地区|项目|名称"))) rank += 4;
            else if (moneyHeader(title)) rank += 2;
            if (rank > score) { best = c; score = rank; }
        }
        return best;
    }

    QString range(int c, bool header = false) const
    {
        const auto letter = columnLetters(c);
        return letter + QString::number(header ? table.header : first) + ":" + letter + QString::number(last);
    }
};

QString wishClause(const QString& text, qsizetype end)
{
    return text.left(end).section(phrase("，|,|、|；|;|再按|然后|接着"), -1);
}

} // namespace

std::optional<SheetWishPlan> planSheetWish(const QString& text, const QJsonObject& read, const StylePack& pack)
{
    if (isQuestion(text) || text.contains(phrase("怎么|如何|不要|别改|不用|别给"))) return {};
    // 交给多表工具规划，避免被单张预算表、图表或空白模板建议抢先截走。
    if (text.contains(phrase("多表|跨表|三表|多工作表|仪表盘|看板|(?<!进度)追踪表|(?<!进度)跟踪表"))
        && text.contains(phrase("做|建|制作|生成|创建|设计|联动|汇总|追踪"))) return {};
    static const QRegularExpression customFormula(QStringLiteral("加一列|新增一列|添一列|补一列|多加一列|增加一列|乘以|除以|相乘|相除|公式计算|用公式|列.{0,8}(?:公式|计算|乘|除)"));
    if (customFormula.match(text).hasMatch()) return {};
    const bool style = lookRequest(text) || namedSheetStyle(text) || followupStyle(text);
    const bool creating = text.contains(phrase("做|建|制作|生成|创建|给我|来个|设计|模板"))
        && text.contains(phrase("预算.*表|进度.*表|利润表|损益表|销售.*表|明细表|汇总表"));
    const bool grid = text.contains(phrase("(显示|隐藏|去掉|关闭|打开)(默认)?网格线"));
    const bool freeze = text.contains("冻结");
    const bool summary = text.contains(phrase("一键汇总|^(合计|平均|汇总)$|(?:下面|底部|末尾|最后|加|插入|添加|追加|做).{0,8}(?:合计|汇总|平均)(?!表)"));
    const bool average = text.contains("平均");
    const auto chart = phrase("柱状图|柱形图|折线图|饼图|对比图|生成图表|画个图表|条形图").match(text);
    const auto condition = phrase(R"((大于等于|小于等于|大于|超过|高于|低于|小于|不足|>=|<=|>|<)\s*(-?\d+(?:\.\d+)?)\s*(万|千|亿|%|％)?|不及格|数据条|色阶)").match(text);
    const bool highlight = condition.hasMatch() && text.contains(phrase("标红|标绿|高亮|红色|绿色|数据条|色阶|不及格"));
    const auto direction = phrase("升序|降序|从高到低|从低到高|从大到小|从小到大");
    const bool sort = direction.match(text).hasMatch();
    SheetWishPlan plan;
    plan.title = "表格计划";
    if (blankSheet(read)) {
        if (auto created = planBlankSheetWish(text)) return created;
        if (creating) {
            plan.notes << "当前为空白工作表，这句话里的数据暂无法离线自动排表，请明确列出表头和行列或开启本地模型协助建表。";
            return plan;
        }
        if (style) {
            plan.recommendTemplates = true;
            return plan;
        }
    }
    if (creating && !chart.hasMatch() && !style) {
        plan.notes << "当前工作表已有内容或未完整读取。请在空白工作表中创建模板，原数据会保留。";
        return plan;
    }
    if (!style && !grid && !freeze && !summary && !chart.hasMatch() && !highlight && !sort) return {};
    const auto layout = sheetLayout(read);
    if (!layout && !blankSheet(read) && !read["truncated"].toBool()) return {};
    if (read["truncated"].toBool() && (summary || sort || chart.hasMatch() || highlight)) {
        plan.notes << "本次只读到部分行列，无法确认明细与合计的边界。请指定操作范围。";
        return plan;
    }
    if (!layout) {
        if (grid) plan.edits.append(sheetStep("视图", {"sheet.view", {{"gridlines", text.contains(phrase("显示|打开"))}}}));
        else plan.notes << "当前工作表为空，请先填写表头和数据。";
        return plan;
    }
    const auto& t = *layout;
    const WishColumns cols(t);
    const auto left = columnLetters(t.left), right = columnLetters(t.right);
    const auto tableStart = left + QString::number(t.header) + ":" + right;
    QJsonObject styledRead = read;
    int finalRow = t.bottom;
    if (summary) {
        QList<int> sumColumns = cols.numbers;
        if (!average) {
            static const QRegularExpression additiveAmount(QStringLiteral("金额|价款|总额|合计|总价|收入|成本$|支出|费用|利润|毛利|净额|余额|款项"));
            static const QRegularExpression rateOrUnit(QStringLiteral("率$|比例|占比|百分比|单价|均价"));
            static const QRegularExpression notAdditive(QStringLiteral("单价|均价|价格|进价|售价|成本价|定价|标价|报价|批发价|零售价|费率|税率|折扣|比例|占比|百分比|增长率|完成率|达成率|毛利率|净利率|编号|序号|学号|工号|电话|手机|邮编|年份|年龄|排名|名次|权重|系数"));
            sumColumns.erase(std::remove_if(sumColumns.begin(), sumColumns.end(), [&](int c) {
                const QString col = cols.name(c);
                if (additiveAmount.match(col).hasMatch() && !rateOrUnit.match(col).hasMatch()) return false;
                return notAdditive.match(col).hasMatch();
            }), sumColumns.end());
        }
        if (t.total) plan.notes << "底部已有合计或汇总行，已跳过重复添加。";
        else if (sumColumns.isEmpty()) plan.notes << "未找到可以汇总的数值列。";
        else if (t.bottom == 1048576 || t.right - t.left >= 50) plan.notes << "汇总行超出可写范围。";
        else {
            QJsonArray row;
            QStringList fields;
            bool labelled = false;
            for (int c = t.left; c <= t.right; ++c) {
                if (sumColumns.contains(c)) {
                    const auto range = cols.range(c);
                    row.append(average ? QString("=IF(COUNT(%1),AVERAGE(%1),\"\")").arg(range) : "=SUM(" + range + ")");
                    fields << (cols.name(c).isEmpty() ? columnLetters(c) : cols.name(c));
                } else {
                    row.append(labelled ? "" : average ? "平均" : "合计");
                    labelled = true;
                }
            }
            const auto start = left + QString::number(t.bottom + 1);
            plan.edits.append(sheetStep(average ? "平均" : "合计", {"cells.set", {{"start", start}, {"rows", QJsonArray{QJsonValue(row)}}}},
                QString("从 %1 写入 %2 公式，汇总%3").arg(start, average ? "AVERAGE" : "SUM", fields.join("、"))));
            auto rows = read["rows"].toArray();
            auto formulas = read["formulas"].toObject();
            for (int i = 0; i < row.size(); ++i) {
                if (!row.at(i).toString().startsWith('=')) continue;
                formulas[columnLetters(t.left + i) + QString::number(t.bottom + 1)] = row.at(i);
                row[i] = "";
            }
            rows.append(row);
            styledRead["rows"] = rows;
            styledRead["formulas"] = formulas;
            ++finalRow;
            styledRead["used"] = read["used"].toString().section(':', 0, 0) + ":" + right + QString::number(finalRow);
        }
    }

    if (sort) {
        QJsonArray keys;
        for (auto it = direction.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            const auto clause = wishClause(text, m.capturedStart());
            int c = cols.pick(clause, cols.all, false);
            if (c < 0 && clause.trimmed().isEmpty()) c = cols.pick({}, cols.numbers);
            if (c < 0) { keys = {}; break; }
            const bool desc = m.captured().contains(phrase("降|从高|从大"));
            keys.append(columnLetters(c) + (desc ? ":desc" : ":asc"));
        }
        if (keys.isEmpty() || keys.size() > 5 || cols.last <= cols.first) plan.notes << "排序需要明确的列名和至少两行明细，最多五列。";
        else plan.edits.append(sheetStep("排序", {"cells.sort", {{"range", tableStart + QString::number(cols.last)},
            {"keys", keys}, {"hasHeader", t.hasHeader}}}));
    }
    QList<PlannedEdit> finish;
    if (style) {
        if (read["truncated"].toBool()) plan.notes << "按已读取的表头和样本设置整表格式，状态着色仅限已读单元格。";
        plan.styleId = pack.id;
        for (auto step : defaultSheetStyle(styledRead, documentStyle(pack))) {
            const auto name = step.command.name;
            if (name == "cells.fit" || name == "sheet.printFit") { finish << step; continue; }
            if ((name == "sheet.freeze" && freeze) || (name == "sheet.view" && grid)) continue;
            // 排序后地址会变化，按真实出现过的标签做精确条件匹配。
            if (sort && step.place.startsWith("状态 ")) {
                const auto a = step.command.arguments;
                const int c = columnIndex(a["range"].toString().section(':', 0, 0).remove(phrase("[0-9]")));
                const auto range = cols.range(c);
                const auto label = step.after;
                if (std::any_of(plan.edits.cbegin(), plan.edits.cend(), [&](const auto& e) {
                        return e.after == label && e.command.arguments["range"] == range;
                    })) continue;
                step = sheetStep("状态 " + range, {"cells.conditionalFormat", {{"range", range}, {"rule", "equal"},
                    {"value", "=\"" + label + "\""}, {"fillColor", a["fill"]}, {"textColor", a["color"]}, {"bold", true}}}, label);
            }
            plan.edits << step;
        }
    }
    if (grid) {
        QJsonObject view{{"gridlines", text.contains(phrase("(显示|打开)(默认)?网格线"))}};
        if (style) view["style"] = pack.id;
        plan.edits.append(sheetStep("视图", {"sheet.view", view}));
    }
    if (freeze) {
        if (auto cmd = directSheetCommand(text); cmd && cmd->name == "sheet.freeze") plan.edits.append(sheetStep("窗格", *cmd));
        else if (t.hasHeader) plan.edits.append(sheetStep("冻结表头", {"sheet.freeze", {{"rows", t.header}, {"columns", 0}}}));
        else plan.notes << "没有识别到明确表头。";
    }
    if (highlight) {
        const auto word = condition.captured();
        const int c = cols.pick(wishClause(text, condition.capturedEnd()), cols.numbers);
        if (c < 0) plan.notes << "未找到可以高亮的数值列。";
        else {
            const bool green = text.contains(phrase("标绿|绿色"));
            QJsonObject args{{"range", cols.range(c)}};
            if (word == "数据条" || word == "色阶") {
                args["rule"] = word == "数据条" ? "dataBar" : "colorScale";
                if (word == "数据条") args["fillColor"] = documentStyle(pack).palette.accent;
            } else {
                const auto op = condition.captured(1), unit = condition.captured(3);
                const double factor = unit == "万" ? 1e4 : unit == "亿" ? 1e8 : unit == "千" ? 1e3 : unit.isEmpty() ? 1.0 : 0.01;
                args["rule"] = op == ">=" || op == "大于等于" ? "greaterOrEqual" : op == "<=" || op == "小于等于" ? "lessOrEqual"
                    : op.contains(phrase("大于|超过|高于|>")) ? "greaterThan" : "lessThan";
                args["value"] = word == "不及格" ? "60" : QString::number(condition.captured(2).toDouble() * factor, 'g', 15);
                args["fillColor"] = green ? "#E6F6F0" : "#FEE2E2";
                args["textColor"] = green ? "#0F7655" : "#B91C1C";
            }
            plan.edits.append(sheetStep("条件格式 " + cols.name(c), {"cells.conditionalFormat", args},
                cols.range(c) + " " + word + (args.contains("value") ? (green ? "标绿" : "标红") : "")));
        }
    }
    if (chart.hasMatch()) {
        const auto words = wishClause(text, chart.capturedStart());
        const int label = cols.pick(words, cols.labels), value = cols.pick(words, cols.numbers);
        if (value < 0) plan.notes << "未找到可以绘图的数值列。";
        else {
            const auto visual = wordStyleFor(documentStyle(pack));
            const auto kind = chart.captured();
            const QString type = kind == "饼图" ? "pie" : kind == "折线图" ? "line" : kind == "条形图" ? "bar" : "column";
            const auto range = (label >= 0 ? cols.range(label, true) + "," : QString()) + cols.range(value, true);
            plan.styleId = pack.id;
            plan.edits.append(sheetStep("图表", {"chart.add", {{"range", range}, {"type", type}, {"placement", "below"},
                {"style", pack.id}, {"colors", QJsonArray::fromStringList(visual.chartColors)}}},
                QString("在表格下方插入%1，使用 %2（%3）").arg(type == "column" ? "柱状图" : kind, range,
                    (label >= 0 ? cols.name(label) + "、" : QString()) + cols.name(value))));
        }
    }
    const int wishes = int(style) + int(summary) + int(sort) + int(grid) + int(freeze) + int(highlight) + int(chart.hasMatch());
    if (finish.isEmpty() && !plan.edits.isEmpty() && wishes > 1) {
        finish.append(sheetStep("列宽", {"cells.fit", {{"range", tableStart + QString::number(finalRow)}}}));
        finish.append(sheetStep("打印", {"sheet.printFit", {{"pagesWide", 1}}}));
    }
    plan.edits.append(finish);
    if (style && !summary && !sort && !highlight && !chart.hasMatch() && !freeze) plan.title = "美化表格";
    return plan;
}
} // namespace openoffice
