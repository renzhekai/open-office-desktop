#include "task_helpers.h"

namespace openoffice {

QStringList missingDraftFields(const QString& request)
{
    QStringList fields;
    static const QRegularExpression required(QStringLiteral("必须|要求|包含|包括|标注|写明|写清|注明|附上|加上|预留|留空|署名|必填|填写"));
    static const QRegularExpression field(QStringLiteral("班级|姓名|学号|署名|日期|联系人|联系电话|联系方式|主办单位|负责人|学校|院系|专业|指导老师|作者|地址|时间|地点"));
    static const QRegularExpression negateAll(QStringLiteral("不要|无需|不必|不含|去掉|删掉"));
    static const QRegularExpression pureFieldList(QStringLiteral(
        "^(?:(?:以及|还有|包括|附上|并)?\\s*(?:班级|姓名|学号|署名|日期|联系人|联系电话|联系方式|主办单位|负责人|学校|院系|专业|指导老师|作者|地址|时间|地点)\\s*(?:[和与及、或/]|以及|\\s)*)+$"));
    const auto collect = [&](const QString& text) {
        for (auto it = field.globalMatch(text); it.hasNext();) {
            const auto match = it.next();
            const QString name = match.captured();
            const qsizetype prefixStart = std::max<qsizetype>(0, match.capturedStart() - 8);
            const QString prefix = text.mid(prefixStart, match.capturedStart() - prefixStart);
            if (negateAll.match(prefix).hasMatch()) continue;
            const QRegularExpression value(QRegularExpression::escape(name) + QStringLiteral("\\s*(?:[：:=]|是|为)\\s*(?!留空|待填|必填)[\\p{L}0-9]"));
            if (!value.match(request).hasMatch() && !fields.contains(name)) fields << name;
        }
    };
    for (const auto& sentence : request.split(QRegularExpression(QStringLiteral("[。；;！!？?\\n]")), Qt::SkipEmptyParts)) {
        const QStringList clauses = sentence.split(QRegularExpression(QStringLiteral("[，,]")), Qt::SkipEmptyParts);
        for (int i = 0; i < clauses.size(); ++i) {
            const QString clause = clauses[i].trimmed();
            if (!required.match(clause).hasMatch()) continue;
            if (negateAll.match(clause).hasMatch() && !clause.contains(QRegularExpression("但|不过|而是|改为|改用"))) {
                // Only skip the whole clause if the negation isn't paired with an explicit positive clause.
                const bool hasFieldAfterNeg = field.match(clause).hasMatch();
                if (!hasFieldAfterNeg) continue;
            }
            const bool hadOwnFields = field.match(clause).hasMatch();
            collect(clause);
            if (hadOwnFields) {
                for (int j = i + 1; j < clauses.size(); ++j) {
                    const QString next = clauses[j].trimmed();
                    if (!pureFieldList.match(next).hasMatch()) break;
                    collect(next);
                }
            } else {
                for (int j = i - 1; j >= 0; --j) {
                    const QString prev = clauses[j].trimmed();
                    if (!pureFieldList.match(prev).hasMatch()) break;
                    collect(prev);
                }
            }
        }
    }
    return fields;
}

bool styleCue(const QString& text, const QString& word)
{
    static const QString strongCue = QStringLiteral(
        "风格|风(?=$|[，。！？、\\s的]|PPT|ppt|幻灯|演示|文档|表格|排版|版式)|样式|配色|色调|质感|美学|暖纸|极简|投行|麦肯锡");
    static const QString weakCue = QStringLiteral("(?:主题|设计|排版|模板|出版)(?:风格|风|样式)");
    static const QString cue = strongCue + QStringLiteral("|") + weakCue;
    static const QString mid = QStringLiteral("(?:的|(?:那种|那样|一样的|式的|般的)[\\p{Han}A-Za-z0-9]{0,6})?");
    return QRegularExpression(
               QStringLiteral("^(?:%1)$|(?:%1)\\s*%3(?:%2)|(?:风格|样式|配色|色调|质感)\\s*(?:为|是|用|像|的|：|:)?\\s*(?:%1)|像\\s*(?:%1)[^，。]{0,6}(?:一样|那样|那种)")
                   .arg(word, cue, mid),
               QRegularExpression::CaseInsensitiveOption)
        .match(text.trimmed())
        .hasMatch();
}

QString planColor(const QString& value, bool fill)
{
    static const QRegularExpression hex(QStringLiteral("#?\\b([0-9A-Fa-f]{6})\\b"));
    const QRegularExpressionMatch match = hex.match(value);
    if (match.hasMatch()) return QLatin1Char('#') + match.captured(1).toUpper();
    const QString name = value.toLower();
    struct Named {
        QStringList words;
        const char* light;
        const char* strong;
    };
    static const QList<Named> colors{
        {{QStringLiteral("灰"), QStringLiteral("gray"), QStringLiteral("grey")}, "#D9D9D9", "#7F7F7F"},
        {{QStringLiteral("蓝"), QStringLiteral("blue")}, "#DDEBF7", "#0070C0"},
        {{QStringLiteral("绿"), QStringLiteral("green")}, "#E2EFDA", "#00B050"},
        {{QStringLiteral("黄"), QStringLiteral("yellow")}, "#FFF2CC", "#BF8F00"},
        {{QStringLiteral("橙"), QStringLiteral("orange")}, "#FCE4D6", "#ED7D31"},
        {{QStringLiteral("粉"), QStringLiteral("pink")}, "#FCE4EC", "#E91E63"},
        {{QStringLiteral("紫"), QStringLiteral("purple")}, "#E4DFEC", "#7030A0"},
        {{QStringLiteral("红"), QStringLiteral("red")}, "#F8CBAD", "#C00000"},
        {{QStringLiteral("黑"), QStringLiteral("black")}, "#BFBFBF", "#000000"},
        {{QStringLiteral("白"), QStringLiteral("white")}, "#FFFFFF", "#FFFFFF"},
    };
    for (const Named& color : colors)
        for (const QString& word : color.words)
            if (name.contains(word)) return QString::fromLatin1(fill ? color.light : color.strong);
    return {};
}

double planFontSize(const QString& value)
{
    static const QList<QPair<QString, double>> names{
        {QStringLiteral("小初"), 36}, {QStringLiteral("初号"), 42}, {QStringLiteral("小一"), 24}, {QStringLiteral("一号"), 26},
        {QStringLiteral("小二"), 18}, {QStringLiteral("二号"), 22}, {QStringLiteral("小三"), 15}, {QStringLiteral("三号"), 16},
        {QStringLiteral("小四"), 12}, {QStringLiteral("四号"), 14}, {QStringLiteral("小五"), 9}, {QStringLiteral("五号"), 10.5},
        {QStringLiteral("六号"), 7.5}};
    for (const auto& name : names)
        if (value.contains(name.first)) return name.second;
    static const QRegularExpression number(QStringLiteral("(\\d+(?:\\.\\d+)?)"));
    const QRegularExpressionMatch match = number.match(value);
    return match.hasMatch() ? match.captured(1).toDouble() : 0;
}

QRegularExpression phrase(const char* pattern)
{
    return QRegularExpression(QString::fromUtf8(pattern), QRegularExpression::CaseInsensitiveOption);
}

int ordinal(const QString& text)
{
    static const QString digits = QStringLiteral("一二三四五六七八九");
    if (text == QStringLiteral("十")) return 10;
    if (text.size() == 2 && text.startsWith(QStringLiteral("十")) && digits.contains(text[1])) return 10 + digits.indexOf(text[1]) + 1;
    if (text.size() == 1 && digits.contains(text)) return digits.indexOf(text) + 1;
    return text.toInt();
}

QString headerCore(const QString& header)
{
    QString core = header.simplified();
    core.remove(QRegularExpression(QStringLiteral("[（(][^）)]*[）)]")));
    return core.trimmed();
}

QString numbersText(const QList<int>& numbers, const QString& unit)
{
    if (numbers.size() > 1 && numbers.last() - numbers.first() == numbers.size() - 1)
        return QStringLiteral("第 %1–%2 %3").arg(numbers.first()).arg(numbers.last()).arg(unit);
    QStringList parts;
    for (int number : numbers) parts << QString::number(number);
    return QStringLiteral("第 %1 %2").arg(parts.join(QStringLiteral("、")), unit);
}

} // namespace openoffice
