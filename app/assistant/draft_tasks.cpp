// Writing: length, cleaning up and checking drafts.
#include "task_helpers.h"
#include "document_style.h"
#include "markdown_html.h"
#include "system_fonts.h"

#include <QDate>
#include <QRegularExpression>
#include <QSet>

namespace openoffice {

bool expandsDraft(const QString& request)
{
    static const QRegularExpression expansion(QStringLiteral(
        "多写一?[点些]|写长一?[点些]|(?:扩写|重写)(?:至|到|成)?\\s*\\d+\\s*字|^(?:请|要求)?\\s*(?:至少|不少于)\\s*\\d+\\s*字"));
    static const QRegularExpression part(QStringLiteral("选中|选区|这[一句段]|第.{1,3}段|末段|最后一段"));
    return expansion.match(request).hasMatch() && !part.match(request).hasMatch();
}

QString cleanDraft(const QString& text, const QString& request)
{
    const auto fields = missingDraftFields(request);
    QStringList lines = text.trimmed().split('\n');
    QSet<QString> fieldsAlreadyBlank;
    const QRegularExpression explicitBlank(QStringLiteral("(%1)\\s*[：:]\\s*(?:【[^】]*】|_+|[（(](?:待填|填写)[^）)]*[）)])")
        .arg(fields.join('|')));
    static const QRegularExpression personal(QStringLiteral(
        "^(?:\\*\\*)?(?:班级|姓名|学号|署名|联系人|联系电话|联系方式|主办单位|负责人|日期|作者)\\s*[：:]\\s*(?:\\*\\*)?(?:【[^】]*】|_+|待填)?(?:\\*\\*)?\\s*$"));
    static const QRegularExpression blank(QStringLiteral("【(?:年份|年代|行业名称|行业|机构名称|机构|百分比|数字|数据|具体数据|公司名称|班级|姓名|学号|日期|时间|地点|联系人|署名|作者)?】"));
    for (QString& line : lines) {
        if (!fields.isEmpty()) {
            auto matches = explicitBlank.globalMatch(line);
            if (matches.hasNext()) {
                while (matches.hasNext()) fieldsAlreadyBlank.insert(matches.next().captured(1));
                continue;
            }
        }
        if (personal.match(line.trimmed()).hasMatch()) line.clear();
        line.remove(blank);
    }
    QStringList labels;
    for (const auto& field : fields)
        if (!fieldsAlreadyBlank.contains(field)) labels << field + QStringLiteral("：【】");
    if (!labels.isEmpty()) lines.insert(lines.first().startsWith('#') ? 1 : 0, labels.join('\n'));
    return lines.join('\n').trimmed();
}

// 个人陈述里，模型自己给出的工时、成绩、金额等不能当成用户提供的事实。
QString groundedDraft(const QString& text, const QString& material)
{
    static const QRegularExpression quantity(R"(\d+(?:\.\d+)?\s*(?:小时|学时|个月|万元|元|台|辆|天|周|年|次|%|％|分(?:钟)?))");
    static const QRegularExpression sentence(R"([^。！？\n]+[。！？]?)");
    static const QRegularExpression anecdote("有一次|记得那|我曾|参与了|亲手|亲自|掌握了|完成了|我负责了|成功[地]?解决|师傅[说教带]|跟随师傅|最终确认");
    auto sentences = sentence.globalMatch(text);
    QString result;
    qsizetype pos = 0;
    while (sentences.hasNext()) {
        const auto span = sentences.next();
        auto numbers = quantity.globalMatch(span.captured());
        const auto event = anecdote.match(span.captured());
        bool keep = !event.hasMatch() || material.contains(event.captured());
        while (numbers.hasNext()) if (!material.contains(numbers.next().captured())) { keep = false; break; }
        result += text.mid(pos, span.capturedStart() - pos);
        if (keep) result += span.captured();
        pos = span.capturedEnd();
    }
    return (result + text.mid(pos)).trimmed();
}

// 只对新生成的短篇心得收拢篇幅。保留首尾、每段首句和完整句子，无法满足时沿用字数提示。
QString fitReflection(const QString& text, const DraftLength& length)
{
    if (!length.maximum || length.maximum > 1000 || text.size() > 3000) return text;
    static const QRegularExpression extra(R"((?<=[。！？])[^。！？\n]{6,}[。！？](?!\s*$))");
    QString draft = text;
    int count = countDraftBodyChars(draft);
    while (count > length.maximum) {
        auto matches = extra.globalMatch(draft);
        QString best;
        int bestCount = count;
        while (matches.hasNext()) {
            const auto match = matches.next();
            auto candidate = draft;
            candidate.remove(match.capturedStart(), match.capturedLength());
            const int n = countDraftBodyChars(candidate);
            if (n >= length.minimum && n < bestCount) {
                bestCount = n;
                best = candidate;
            }
        }
        if (best.isEmpty()) break;
        draft = best;
        count = bestCount;
    }
    return draft;
}

QString draftGenre(const QString& request)
{
    static const QRegularExpression generic(QStringLiteral(
        "^(?:请你?|麻烦你?)?(?:帮我|给我|替我)?(?:写|做|起草|拟|生成|撰写)(?:一?[份个篇段])?"
        "((?:工作|年度|个人)?总结|(?:工作)?报告|(?:活动)?方案|发言稿)[吧。！!]*$"));
    return generic.match(request.simplified().remove(' ')).captured(1);
}

QString blankFramework(const QString& genre)
{
    QStringList fields;
    if (genre.endsWith("方案")) fields = {"目标与对象", "时间和地点", "实施步骤", "分工与资源", "验收方式"};
    else if (genre == "发言稿") fields = {"称呼", "发言主题", "主要观点", "事例", "结束语"};
    else fields = {"主题与范围", "主要工作", "成果与依据", "问题与原因", "下一步计划"};
    return "# " + genre + "\n\n" + fields.join("：【】\n\n") + "：【】";
}

QString draftContext(const QString& text, const QJsonObject& outline)
{
    if (text.trimmed().isEmpty()) return {};
    QStringList headings;
    for (const auto& p : outlineParagraphs(outline["blocks"].toArray())) {
        if (p.style.startsWith("Heading", Qt::CaseInsensitive) || p.style.startsWith("标题") || p.style == "Title")
            headings << QString("P%1 %2").arg(p.number).arg(p.text.left(60));
        if (headings.size() == 12) break;
    }
    return "当前文档大纲（已读取的标题）：" + headings.join(" / ") + "\n正文节选：\n"
        + (text.size() <= 1600 ? text : text.left(650) + "\n…\n" + text.right(950));
}

DraftLength draftLength(const QString& request)
{
    static const QRegularExpression range(QStringLiteral("(\\d{1,7})\\s*[-–—~～至到]\\s*(\\d{1,7})\\s*字"));
    static const QRegularExpression lower(QStringLiteral("(?:不少于|至少)\\s*(\\d{1,7})\\s*字"));
    static const QRegularExpression approx(QStringLiteral("约\\s*(\\d{1,7})\\s*字"));
    auto m = range.match(request);
    if (m.hasMatch() && m.captured(2).toInt() >= m.captured(1).toInt()) return {m.captured(1).toInt(), m.captured(), m.captured(2).toInt()};
    m = lower.match(request);
    if (!m.hasMatch()) m = approx.match(request);
    static const QRegularExpression extended(QStringLiteral("(?:扩写|重写)(?:至|到|成)?\\s*(\\d{1,7})\\s*字|(?=\\d+\\s*字(?:以上|左右))(\\d{1,7})\\s*字(?:以上|左右)"));
    if (!m.hasMatch()) {
        m = extended.match(request);
        if (m.hasMatch()) return {m.captured(1).toInt() + m.captured(2).toInt(), m.captured()};
        static const QRegularExpression target(R"((?<![\d超限多于])(\d{2,6})\s*字(?!符|以内|以下|之内))");
        m = target.match(request);
        if (m.hasMatch()) {
            const int n = m.captured(1).toInt();
            return {n, m.captured(), n + n / 10};
        }
    }
    return m.hasMatch() ? DraftLength{m.captured(1).toInt(), m.captured()} : DraftLength{};
}

int countDraftBodyChars(const QString& markdown)
{
    QString body = draftMarkdown(markdown);
    body.remove(QRegularExpression(QStringLiteral("^\\s*(?:#{1,6}\\s+[^\\n]+|(?:\\*{1,2})?(?:班级|姓名|学号)[：:].*)$"), QRegularExpression::MultilineOption));
    body.replace(QRegularExpression(QStringLiteral("\\[([^\\]]+)\\]\\([^)]*\\)")), QStringLiteral("\\1"));
    int count = 0;
    for (const auto point : body.toUcs4()) if (QChar::isLetterOrNumber(point)) ++count;
    return count;
}

bool needsDraftExpansion(const QString& markdown, const DraftLength& length, bool retried)
{
    return !retried && length.minimum > 0 && countDraftBodyChars(markdown) < length.minimum;
}

QStringList unverifiedDraftNumbers(const QString& draft, const QString& source)
{
    static const QRegularExpression numToken(QStringLiteral("\\d+(?:,\\d{3})*(?:\\.\\d+)?"));
    QSet<QString> sourceNumbers;
    for (auto it = numToken.globalMatch(source); it.hasNext();) {
        QString n = it.next().captured();
        n.remove(QLatin1Char(','));
        sourceNumbers.insert(n);
    }
    QString body = draft;
    static const QRegularExpression fencedCode(QStringLiteral("```[\\s\\S]*?```"));
    body.remove(fencedCode);
    static const QRegularExpression formatUnit(QStringLiteral(
        "\\d+(?:\\.\\d+)?\\s*(?:磅|pt|px|cm|厘米|mm|毫米|号字|字符|倍行距)"),
        QRegularExpression::CaseInsensitiveOption);
    body.remove(formatUnit);
    static const QRegularExpression metric(QStringLiteral(
        "(?:[¥￥$]\\s*)\\d+(?:,\\d{3})*(?:\\.\\d+)?(?:\\s*(?:亿元|万元|千元|元|万|亿))?"
        "|\\d+(?:,\\d{3})*(?:\\.\\d+)?\\s*(?:余|多)?(?:[万亿千百]?(?:元|台|套|件|辆|吨|人|名|家|次|份|册|本|篇|条|项"
        "|岁|周岁|场|位|户|所|座|栋|间|棵|株|只|头|斤|两|克|度|届|期|批|轮|节|课时|学时|门|种|款|笔|单|张|箱|瓶)|台次|家次"
        "|美元|人民币|[%％]|个百分点|倍(?!行距)|人次|公斤|千克|km|公里|米|平方米|㎡|小时|分钟|天|周|个月|年|页|GB|MB|TB|ms|秒)"),
        QRegularExpression::CaseInsensitiveOption);
    const int currentYear = QDate::currentDate().year();
    QStringList missing;
    QSet<QString> seen;
    for (auto it = metric.globalMatch(body); it.hasNext();) {
        const auto m = it.next();
        const QString literal = m.captured().simplified();
        const auto coreMatch = numToken.match(literal);
        if (!coreMatch.hasMatch()) continue;
        QString core = coreMatch.captured();
        core.remove(QLatin1Char(','));
        if (sourceNumbers.contains(core)) continue;
        // Skip current calendar year +/- 1 (e.g. 2025年/2026年/2027年) and natural ordinals ("第1天", "第2项").
        if (literal.endsWith(QStringLiteral("年")) && core.size() == 4) {
            const int yr = core.toInt();
            if (yr >= currentYear - 1 && yr <= currentYear + 1) continue;
        }
        const bool isCurrencyOrPct = literal.contains(QRegularExpression(QStringLiteral("[¥￥$%％]|元|百分点")));
        qsizetype prev = m.capturedStart() - 1;
        while (prev >= 0 && body.at(prev).isSpace()) --prev;
        if (!isCurrencyOrPct && prev >= 0 && body.at(prev) == QChar(0x7B2C))
            continue;
        if (!seen.contains(literal)) {
            seen.insert(literal);
            missing << literal;
        }
    }
    return missing;
}
} // namespace openoffice
