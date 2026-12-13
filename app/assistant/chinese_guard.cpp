#include "chinese_guard.h"
#include <QRegularExpression>
#include <QSet>
#include <QMap>

namespace openoffice {
QList<GuardHit> chineseGuard(const QString& text)
{
    static const QMap<QString, QString> words{
        {"按装","安装"},{"再接再励","再接再厉"},{"一如继往","一如既往"},{"迫不急待","迫不及待"},
        {"办公用平","办公用品"},{"报消","报销"},{"部暑","部署"},{"因该","应该"},{"以经","已经"},
        {"园满","圆满"},{"确任","确认"},{"完膳","完善"},{"准却","准确"},{"磨擦","摩擦"},
        {"安徘","安排"},{"进行的了","进行了"},{"设配","设备"},{"支特","支持"},{"宣专","宣传"}
    };
    // 先消费不可改写的区段。逗号只匹配一个字符，连续分句可以共享相邻汉字。
    static const QRegularExpression scan(
        QStringLiteral(R"((?:~~~[\s\S]*?~~~|\x60{3}[\s\S]*?\x60{3}|\x60[^\x60\n]*\x60|(?i:https?://|ftp://|www\.)[^\s<>，。；！？]+|(?<![\p{L}\d._+-])[\p{L}\d._+-]+@[\p{L}\d.-]+|(?<![A-Za-z0-9_])[A-Za-z0-9_][\w./:+#-]*[-_][\w\x{4e00}-\x{9fff}./-]+|(?:姓名|联系人|负责人|型号|签名)[：:]\s*[\p{L}\d_-]+)|()(?:(?<=[\x{4e00}-\x{9fff}]),(?=[\x{4e00}-\x{9fff}])|的的|了了|%1))")
        .arg(words.keys().join('|')));
    QList<GuardHit> hits;
    auto matches = scan.globalMatch(text);
    while (matches.hasNext()) {
        const auto match = matches.next();
        if (!match.hasCaptured(1)) continue;
        const int i = int(match.capturedStart()), end = int(match.capturedEnd());
        const QString before = text.mid(qMax(0, i-3), qMin(i,3)), after = text.mid(end, 3);
        const QString key = match.captured();
        const auto code = [](QChar c) { return c.unicode() < 128 && (c.isLetterOrNumber() || c == '_'); };
        if ((!before.isEmpty() && code(before.back())) || (!after.isEmpty() && code(after.front()))) continue;
        if (key == ",") {
            hits.append({i, {key, "，", "中文逗号"}});
            continue;
        }
        // 排除跨词边界、常用词组及姓名，重复助词只提示，不自动改写正文。
        if (key == "的的" || key == "了了") {
            if ((key == "的的" && (before.endsWith("目") || after.startsWith("确") || after.startsWith("士")))
                || (key == "了了" && (before.endsWith("不") || before.endsWith("一") || before.endsWith("甚")
                    || after.startsWith("解") || after.startsWith("结") || after.startsWith("却")
                    || after.startsWith("无几") || after.startsWith("分明")))) continue;
            hits.append({i, {key, key.left(1), "疑似重复助词"}});
            continue;
        }
        if ((key == "准却" && (before.endsWith("标") || before.endsWith("批") || before.endsWith("精")))
            || (key == "因该" && (before.endsWith("原") || (!after.isEmpty() && after.front().isLetter() && !after.startsWith("要")
             && !after.startsWith("做") && !after.startsWith("是") && !after.startsWith("按")
             && !after.startsWith("及") && !after.startsWith("完") && !after.startsWith("提")
             && !before.endsWith("们") && !before.endsWith("我"))))
            || (key == "以经" && (after.startsWith("济") || after.startsWith("验") || after.startsWith("理")
                || after.startsWith("营") || after.startsWith("费") || after.startsWith("过")))
            || (key == "部暑" && (after.startsWith("期") || after.startsWith("假")))
            || (key == "按装" && (after.startsWith("订") || after.startsWith("箱") || after.startsWith("备")))
            || (key == "园满" && (before.endsWith("公") || before.endsWith("花") || before.endsWith("校")))
            || (key == "报消" && (after.startsWith("息") || after.startsWith("防") || before.endsWith("警")))
            || (key == "确任" && (before.endsWith("明") || before.endsWith("正")))
            || (key == "设配" && (before.endsWith("建") || before.endsWith("预") || after.startsWith("套")))
            || (key == "支特" && (before.endsWith("一") || after.startsWith("别") || after.startsWith("殊")))
            || (key == "宣专" && before.endsWith("宣"))) continue;
        hits.append({i, {key, words.value(key), "固定词误写"}});
    }
    return hits;
}

QString cleanChinese(QString text, bool particles)
{
    const auto hits = chineseGuard(text);
    for (auto it = hits.crbegin(); it != hits.crend(); ++it)
        if (particles || it->fix.original.size() != 2 || it->fix.corrected.size() != 1)
            text.replace(it->offset, it->fix.original.size(), it->fix.corrected);
    return text;
}

QList<Correction> mergedCorrections(const QString& text, const QList<Correction>& model)
{
    QList<Correction> result;
    QSet<QString> seen;
    for (const auto& hit : chineseGuard(text)) {
        Correction fix = hit.fix;
        // 全文替换必须带上逗号两侧的汉字，不能把英文和数字里的逗号一起改掉。
        if (fix.original == ",") {
            fix.original = text.mid(hit.offset-1, 3);
            fix.corrected = QString(fix.original).replace(',', QChar(0xff0c));
        }
        if (!seen.contains(fix.original)) result.append(fix);
        seen.insert(fix.original);
    }
    const auto rules = result;
    for (const auto& fix : model) {
        if (seen.contains(fix.original) || cleanChinese(fix.original, true) == fix.corrected) continue;
        bool duplicate = false;
        for (const auto& rule : rules) {
            if (rule.original.contains(fix.original) && QString(rule.original).replace(fix.original,fix.corrected)==rule.corrected) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;
        result.append(fix);
        seen.insert(fix.original);
    }
    return result;
}
}
