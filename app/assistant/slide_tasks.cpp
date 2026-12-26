// PowerPoint: decks from the model's answer, and single slides.
#include "task_helpers.h"
#include "document_style.h"
#include "markdown_html.h"
#include "system_fonts.h"

#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace openoffice {

QString namedSlideStyle(const QString& text)
{
    QString choice = text;
    choice.remove(QRegularExpression("(?:不要|不用|不需要|避免|别用)(?:用|选|采用)?\\s*(?:深色发布会|深色|暗色|暗黑|深邃|发布会|Keynote|Linear|Stripe|Vercel|咨询|投行|东方|暖纸)(?:风格|风)?", QRegularExpression::CaseInsensitiveOption));
    for (const auto& id : slideStyleIds())
        if (choice.contains(id, Qt::CaseInsensitive)) return id;
    // 品牌和主题线索优先于泛指的发布会、暗色；经用户确认，“董事会/高管/策展”不再自动套风格。
    const auto matches = [&](const QString& pattern) {
        return choice.contains(QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption));
    };
    if (styleCue(choice, "Linear|Stripe|开发者|极客") || matches("Vercel|开发者发布会")) return "linear-stripe";
    if (styleCue(choice, "东方") || matches("宋韵|宣纸|暖纸|国风")) return "oriental-paper";
    if (styleCue(choice, "咨询") || matches("投行|麦肯锡|白底极简")) return "exec-consulting";
    if (matches("Fluent|浅色科技|简约商务")) return "fluent-light";
    if (matches("深海蓝|深邃|暗色|发布会|Keynote|深色科技|深色发布|暗黑风|深色风|极夜|瑞士极简")) return "keynote-swiss";
    for (const auto& id : slideStyleIds())
        if (choice.contains(slideStyleName(id))) return id;
    if (const auto* pack = namedStylePack(choice)) return pack->id;
    return {};
}

bool blankPresentation(const QJsonObject& read)
{
    const auto pages = read["slides"].toArray();
    if (read["count"].toInt() != 1 || pages.size() != 1 || !pages.first().isObject()) return false;
    auto page = pages.first().toObject();
    if (page.contains("blank") && !page.take("blank").toBool()) return false;
    page.remove("slide");
    for (const auto& field : std::as_const(page)) {
        if (field.isArray() && field.toArray().isEmpty()) continue;
        if (!field.isString() || !field.toString().trimmed().isEmpty()) return false;
    }
    return true;
}

bool slideDeckRequest(const QString& request, bool inPresentation)
{
    static const QRegularExpression deck("pptx?|演示文稿|幻灯片|演示稿|一套演示", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression draft("生成|做|起草|写|创建|新建|准备|设计|整理成|整一份|整一套|出一份|出一套");
    static const QRegularExpression topic(R"(复盘|汇报|总结|报告|路演|演讲|介绍|发布会|方案|培训|演示|[2-9二三四五六七八九十]\s*页|[1-9]\d+\s*页)");
    static const QRegularExpression exclude(R"(如何|怎么|(?:不要|不用|不需要|别|无需|无须)(?:帮我|给我|再)?(?:生成|做(?!成)|制作|起草|创建|新建|写|改|修改|调整|动|弄)[^，,。；;！!？?\n]{0,8}(?:pptx?|演示文稿|幻灯片|演示稿|演示|一套)|(?:pptx?|演示文稿|幻灯片|演示稿)\s*(?:暂时|暂|先)?\s*(?:不要|不用|不需要|别|无需|不)\s*(?:做|改|动|生成|制作|弄|要)|第\s*[\d一二三四五六七八九十]+\s*页|(?:加|插入|补|写|做|生成|制作)\s*(?:一|1|这|该)?\s*页|(?:^|[^\d])(?:一|1)\s*页(?:的|版)?\s*(?:PPT|幻灯片|演示)|本页|当前页|这一页|改写|重写标题|写个标题)", QRegularExpression::CaseInsensitiveOption);
    return (deck.match(request).hasMatch() || (inPresentation && topic.match(request).hasMatch()))
        && draft.match(request).hasMatch() && !exclude.match(request).hasMatch() && !isQuestion(request);
}

// 对照材料中的完整数值，页数、编号和格式指令不能充当数据来源。
QJsonObject groundedSlide(QJsonObject page, QString source)
{
    static const QRegularExpression metadata(R"(演示文稿共 \d+ 页，现在在第 \d+ 页：|第?\s*\d+\s*页|\d+\s*/\s*\d+\s*页|(?:PHASE|STEP)\s*\d+|\d+\s*(?:张幻灯片|张PPT|页码|号字))");
    static const QRegularExpression quantity(R"((?:[¥￥+-]\s*){0,2}\d+(?:,\d{3})*(?:\.\d+)?(?:\s*(?:[%％]|亿元|万元|元|亿|万|人|年|月|日|倍))?|百分之[零一二三四五六七八九十百千万点]+|[零一二三四五六七八九十百千万点]+(?:亿元|万元|元|倍))");
    static const QRegularExpression identity(R"((?:公司|集团|企业名称|汇报人|负责人|主讲人|演讲人|姓名|署名|联系人|作者|团队成员|先生|女士|总经理|股份有限|有限公司|Inc\.|Corp\.))");
    source.replace(metadata, " ");
    const auto normalized = [](QString value) {
        static const QRegularExpression spaces(R"(\s+)");
        static const QRegularExpression prefix(R"(^[¥￥+-]+)");
        return value.remove(spaces).remove(prefix).replace("％", "%");
    };
    QSet<QString> numbers;
    auto matches = quantity.globalMatch(source);
    QSet<QString> negatives, nonNegatives;
    while (matches.hasNext()) {
        const auto literal = matches.next().captured();
        const auto key = normalized(literal);
        numbers.insert(key);
        (literal.contains('-') ? negatives : nonNegatives).insert(key);
    }
    // 空白许愿只接受原话、通用栏目与规范留空项，不让模型自由填写署名或虚构业绩。
    static const QRegularExpression report(R"(工作汇报|述职|经营复盘|业绩|财务|营收|利润|销售|预算|季度汇报|季度复盘|年度总结|工作总结|工作报告|项目进展|商业计划|个人履历)", QRegularExpression::CaseInsensitiveOption);
    const bool framework = numbers.isEmpty() && !source.contains("已有演示材料") && !source.contains("现在在第")
        && (source.trimmed().isEmpty() || (!source.contains("标题“") && slideDeckRequest(source, true) && report.match(source).hasMatch()));
    static const QRegularExpression headings(
        R"(^(?:【待填：)?(?:工作|年度|季度|经营|项目|产品|发布|汇报|总结|复盘|目录|议程|核心|主要|关键|阶段|概览|概述|介绍|市场|分析|现状|背景|目标|计划|方案|问题|原因|成果|成效|差距|进展|数据|指标|数量|对比|洞察|结论|行动|建议|风险|挑战|亮点|机会|展望|下一步|后续|安排|时间轴|里程碑|路线图|近期|节点|验收|支持|需要|事项|资源|责任人|负责人|时间|日期|主题|姓名|公司名称|联系方式|内容|资料|准备|启动|执行|实施|落地|评估|优化|回顾|重点|致谢|感谢|谢谢|聆听|与|和|的|及|、| / |：)+(?:】)?$)");
    static const QRegularExpression placeholder(R"(^【待填：[^【】\n]+】$)");
    const auto supported = [&](const QString& text) {
        if (source.contains(text)) {
            if (!quantity.match(text).hasMatch()) return true;
        } else if (framework && !headings.match(text).hasMatch()
                   && !placeholder.match(text).hasMatch()) return false;
        auto parts = quantity.globalMatch(text);
        while (parts.hasNext()) if (!numbers.contains(normalized(parts.next().captured()))) return false;
        return !identity.match(text).hasMatch() || source.contains(text) || text.startsWith("【待填：");
    };
    const auto sanitize = [&](auto&& self, QJsonValue v) -> QJsonValue {
        if (v.isArray()) {
            QJsonArray out;
            for (const auto& item : v.toArray()) out.append(self(self, item));
            return out;
        }
        if (v.isObject()) {
            auto obj = v.toObject();
            for (auto it = obj.begin(); it != obj.end(); ++it) it.value() = self(self, it.value());
            return obj;
        }
        if (v.isDouble() || v.isString()) {
            const auto text = v.toVariant().toString();
            if (!supported(text)) return "【待填：资料】";
        }
        return v;
    };
    QJsonObject clean;
    for (const auto key : {"layout", "style", "position", "chartType"})
        if (page.contains(key)) clean[key] = page.take(key);
    static const QRegularExpression hexColor("^#(?:[0-9A-Fa-f]{3}|[0-9A-Fa-f]{6})$");
    for (const auto key : {"backgroundColor", "primaryColor", "accentColor", "surfaceColor", "textColor"}) {
        auto color = page.take(key).toString().trimmed();
        if (!hexColor.match(color).hasMatch()) continue;
        if (color.size() == 4) color = QString("#%1%1%2%2%3%3").arg(color.mid(1,1), color.mid(2,1), color.mid(3,1));
        clean[key] = color;
    }
    for (const auto key : {"headingFont", "bodyFont"}) {
        const auto name = page.take(key).toString().trimmed();
        if (!name.isEmpty() && name.size() <= 80 && resolveSystemFont(name).installed) clean[key] = name;
    }
    for (auto it = page.begin(); it != page.end(); ++it) clean[it.key()] = sanitize(sanitize, it.value());
    if (framework && clean.value("title") == "【待填：资料】") {
        static const QMap<QString, QString> titles{{"agenda","汇报目录"}, {"section","章节概览"}, {"bullets","工作进展"},
            {"compare","现状与方案"}, {"timeline","下一步行动"}, {"ending","谢谢聆听"}, {"table","数据摘要"}};
        clean["title"] = titles.value(clean.value("layout").toString(), "【待填：主题】");
    }
    clean.remove("replaceBlank");
    clean.remove("pageLabel");
    QJsonArray cards;
    bool hasValue = false;
    for (const auto& value : clean["cards"].toArray()) {
        auto card = value.toObject();
        auto metric = card.value("value").toVariant().toString().trimmed();
        const auto key = normalized(metric);
        // 允许模型省略符号，但不能把唯一的负数展示成正数，反之亦然。
        if (negatives.contains(key) && !nonNegatives.contains(key) && !metric.contains('-'))
            metric = "-" + metric.remove('+');
        if (nonNegatives.contains(key) && !negatives.contains(key)) metric.remove('-');
        if (metric.size() <= 10 && numbers.contains(key)) {
            card["value"] = metric;
            hasValue = true;
        } else card.remove("value");
        if (!card.isEmpty()) cards.append(card);
    }
    if (!cards.isEmpty()) clean["cards"] = cards;
    else clean.remove("cards");
    const auto chart = QJsonObject{{"layout", "chart"}, {"title", "图表"}, {"categories", clean.value("categories")},
                                   {"series", clean.value("series")}, {"chartType", clean.value("chartType").toString("bar")}};
    const bool invalidChart = clean.value("layout") == "chart" && (!validateCommand({"slide.add", chart}).ok
        || clean["categories"] != page["categories"] || clean["series"] != page["series"]);
    if (invalidChart || (clean.value("layout") == "metrics" && !hasValue)) {
        clean["layout"] = "bullets";
        clean.remove("cards");
        if (clean["points"].toArray().isEmpty()) clean["points"] = QJsonArray{"【待填：核心指标】", "【待填：分析结论】"};
    }
    if (clean.value("layout") != "chart") {
        for (const auto key : {"series", "categories", "chartType"}) clean.remove(key);
    }
    return clean;
}

QString slidePreview(const QJsonObject& a)
{
    QStringList lines;
    for (const auto key : {"eyebrow", "subtitle", "points", "leftTitle", "leftPoints", "rightTitle", "rightPoints",
                           "cards", "steps", "headers", "rows", "categories", "series", "note", "footer"}) {
        const auto value = a.value(key);
        if (value.isString()) lines << value.toString();
        for (const auto& item : value.toArray()) {
            if (item.isArray()) {
                for (const auto& cell : item.toArray()) lines << cell.toVariant().toString();
            } else if (item.isObject() && item.toObject().contains("values")) {
                lines << item.toObject()["name"].toString();
                for (const auto& n : item.toObject()["values"].toArray()) lines << n.toVariant().toString();
            } else if (!item.isObject()) lines << item.toVariant().toString();
            else for (const auto field : {"value", "label", "title", "tag", "detail"})
                lines << item.toObject().value(field).toString();
        }
    }
    lines.removeAll(QString());
    return lines.join(" · ");
}

QList<PlannedEdit> parseSlideDeckPlan(const QString& answer, const QString& style, const QString& source, bool replaceBlank)
{
    const QString json = stripThinking(answer).trimmed();
    const auto start = json.indexOf('{'), end = json.lastIndexOf('}');
    if (start < 0 || end <= start || !slideStyleIds().contains(style)) return {};
    const auto slides = QJsonDocument::fromJson(json.mid(start, end - start + 1).toUtf8()).object().value("slides").toArray();
    QList<QJsonObject> pages;
    for (const auto& item : slides) {
        const auto page = groundedSlide(item.toObject(), source);
        if (!page.value("title").toString().trimmed().isEmpty() || !slidePreview(page).trimmed().isEmpty())
            pages.append(page);
    }
    if (pages.isEmpty() || pages.size() > 50) return {};
    // 保留缺少首尾的大纲中的正文页，避免把用户的要点当作封面丢掉。
    if (pages.first().value("layout") != "cover")
        pages.prepend({{"layout", "cover"}, {"title", pages.first().value("title")}});
    if (pages.last().value("layout") != "ending" && pages.last().value("layout") != "summary")
        pages.append({{"layout", "ending"}});
    if (pages.size() > 50) return {};

    QList<PlannedEdit> plan;
    QString previous;
    int section = 0;
    for (int i = 0; i < pages.size(); ++i) {
        const auto& page = pages.at(i);
        QString layout = page.value("layout").toString();
        const bool first = i == 0, last = i == pages.size() - 1;
        const auto clean = [](const QJsonValue& value, int limit) {
            QString s = value.toString().simplified();
            if (s.size() <= limit) return s;
            static const QRegularExpression punctuation(QStringLiteral("(?<!\\d),|,(?!\\d)|[，。；、：！？·｜|— ]"));
            int cut = -1;
            for (auto it = punctuation.globalMatch(s.left(limit)); it.hasNext();) {
                const auto match = it.next();
                if (match.capturedStart() + 1 >= limit * 0.55) cut = match.capturedEnd();
            }
            if (cut >= 0) {
                s = s.left(cut);
                while (!s.isEmpty() && QStringLiteral(",，、：·｜|— ").contains(s.back())) s.chop(1);
                if (!s.isEmpty() && s.back().isHighSurrogate()) s.chop(1);
            } else {
                QString head = s.left(limit - 1);
                if (!head.isEmpty() && head.back().isHighSurrogate()) head.chop(1);
                s = head + QChar(0x2026);
            }
            return s;
        };
        const auto lines = [&](const QString& key, int limit, int length) {
            QStringList result;
            for (const auto& item : page.value(key).toArray()) {
                const QString text = clean(item, length);
                if (!text.isEmpty()) result << text;
                if (result.size() == limit) break;
            }
            return result;
        };
        QStringList points = lines("points", 5, 44);
        QStringList left = lines("leftPoints", 4, 48), right = lines("rightPoints", 4, 48);
        QJsonArray cards;
        for (const auto& item : page.value("cards").toArray()) {
            QJsonObject card;
            for (const auto key : {"value", "label", "title", "tag", "detail"}) {
                const QString text = item.toObject().value(key).toString().simplified();
                if (text.isEmpty()) continue;
                // groundedSlide 已按原始材料校验过数值，不能再按字面子串过滤货币符号或空格。
                if (QString(key) == "value" && text.size() > 10) continue;
                card.insert(key, clean(text, QString(key) == "detail" ? 48 : QString(key) == "tag" ? 8 : QString(key) == "value" ? 10 : 16));
            }
            if (!card.isEmpty()) cards.append(card);
            if (cards.size() == 4) break;
        }
        QString subtitle = clean(page.value("subtitle"), first || last ? 36 : 48);
        if ((layout == "bullets" || layout == "agenda") && points.isEmpty()) {
            static const QRegularExpression separator(R"([；;。]+|(?<!\d)\.(?=\s|$))");
            QStringList parts;
            for (const auto& part : page.value("subtitle").toString().split(separator, Qt::SkipEmptyParts))
                if (!part.trimmed().isEmpty()) parts << part.trimmed();
            if (parts.size() >= 2) {
                points = parts.mid(0, 5);
                subtitle.clear();
            }
        }
        QJsonArray steps;
        static const QRegularExpression stage(QStringLiteral("^(?:第\\s*[\\d一二三四五六七八九十]+\\s*(?:周|天|月|步|阶段|季)|(?:PHASE|STEP|Q|W)\\s*\\d+|阶段\\s*[一二三四五]|[\\d一二三四五]+月)$"), QRegularExpression::CaseInsensitiveOption);
        for (const auto& value : page.value("steps").toArray()) {
            QJsonObject step = value.toObject();
            const QString stepTitle = step.value("title").toString();
            const QString label = step.value("label").toString();
            if (stage.match(stepTitle).hasMatch() && !stage.match(label).hasMatch() && label.size() > stepTitle.size()) {
                step["title"] = label;
                step["label"] = stepTitle;
            }
            for (const auto key : {"label", "title", "detail"})
                if (step.contains(key)) step[key] = clean(step[key], QString(key) == "detail" ? 48 : QString(key) == "label" ? 12 : 16);
            steps.append(step);
        }
        const auto hasCardTitles = [&] {
            return cards.size() >= 2 && std::all_of(cards.cbegin(), cards.cend(), [](const QJsonValue& item) {
                const auto card = item.toObject();
                return card.contains("title") || card.contains("label");
            });
        };
        const auto pointList = [&] {
            if (!points.isEmpty()) return;
            points = left + right;
            for (const auto& card : cards)
                points << slidePreview({{"cards", QJsonArray{card}}});
        };
        if (!first && !last) {
            if (layout == "ending" || layout == "cover") layout = "section";
            if (layout != "agenda" && layout != "timeline" && layout != "table" && layout != "chart"
                && layout != "compare" && layout != "section" && layout != "metrics" && layout != "bullets"
                && layout != "diagram" && layout != "bento" && layout != "summary") {
                if (!steps.isEmpty()) layout = "diagram";
                else if (!cards.isEmpty()) layout = cards.first().toObject().contains("value") ? "metrics" : "bento";
                else layout = !left.isEmpty() || !right.isEmpty() ? "compare" : "bullets";
            }
            if (layout == "table" || layout == "timeline" || layout == "diagram") {
                QJsonObject candidate{{"title", "内容"}, {"layout", layout}};
                if (layout == "table") {
                    candidate["headers"] = page.value("headers");
                    candidate["rows"] = page.value("rows");
                } else candidate["steps"] = steps;
                if (!validateCommand({"slide.add", candidate}).ok) {
                    layout = "bullets";
                    if (points.isEmpty())
                        for (const auto& step : steps) {
                            const auto line = slidePreview({{"steps", QJsonArray{step}}});
                            if (!line.isEmpty()) points << line;
                        }
                }
            }
            if (layout == "metrics") {
                if (cards.isEmpty()) layout = "bullets";
                else if (cards.size() == 4) {
                    for (qsizetype j = 0; j < cards.size(); ++j) {
                        if (cards.at(j).toObject().contains("value")) continue;
                        cards.removeAt(j);
                        break;
                    }
                }
            }
            if (layout == "bento" && !hasCardTitles()) {
                pointList();
                cards = {};
                if (points.size() < 2 || points.size() > 4) layout = "bullets";
            }
            if (layout == "compare" && left.isEmpty() && right.isEmpty() && points.size() < 2) layout = "bullets";
            if (layout == "bullets") pointList();

            // 仅改排已有材料。阶段可互换，连续的表或图转成逐行可编辑的文字。
            if (layout == "bullets" && previous == "bento" && points.size() >= 2 && points.size() <= 3)
                layout = i == pages.size() - 2 && pages.last().value("layout") == "ending" ? "summary" : "compare";
            if (layout == previous && layout != "metrics") {
                if (layout == "timeline") layout = "diagram";
                else if (layout == "diagram") layout = "timeline";
                else if (layout == "bullets") {
                    if (points.size() >= 2 && points.size() <= 4) layout = "bento";
                    else layout = points.size() > 4 ? "agenda" : "section";
                } else {
                    if (layout == "table") {
                        points << slidePreview({{"rows", QJsonArray{page["headers"]}}});
                        for (const auto& row : page["rows"].toArray())
                            points << slidePreview({{"rows", QJsonArray{row}}});
                    } else if (layout == "chart") {
                        points << slidePreview({{"categories", page["categories"]}});
                        for (const auto& series : page["series"].toArray())
                            points << slidePreview({{"series", QJsonArray{series}}});
                    }
                    pointList();
                    layout = "bullets";
                }
            }
            if (layout == "compare" && left.isEmpty() && right.isEmpty()) {
                const auto half = (points.size() + 1) / 2;
                for (int j = 0; j < points.size(); ++j)
                    (j < half ? left : right) << points.at(j);
            }
        }
        int remaining = 240;
        for (qsizetype j = 0; j < points.size(); ++j) {
            if (!remaining) { points = points.mid(0, j); break; }
            points[j] = clean(points.at(j), std::min(44, remaining));
            remaining -= int(points.at(j).size());
        }
        if (layout == "summary" && layout == previous) layout = "ending";
        previous = layout;
        QString title = clean(page.value("title"), first ? 20 : last ? 16 : layout == "section" ? 16 : 22);
        if (title.isEmpty()) title = first ? "演示文稿" : last ? "谢谢聆听" : QStringLiteral("第 %1 页").arg(i + 1);
        QJsonObject a{{"layout", layout}, {"style", style}, {"title", title}, {"position", "end"}};
        a["pageLabel"] = QString("%1 / %2").arg(i + 1, 2, 10, QChar('0')).arg(pages.size(), 2, 10, QChar('0'));
        if (first && replaceBlank) a["replaceBlank"] = true;
        const auto put = [&](const QString& key, const QString& text) {
            if (!text.isEmpty()) a.insert(key, text);
        };
        put("footer", clean(page.value("footer"), 30));
        if (layout != "section") put("eyebrow", clean(page.value("eyebrow"), 48));
        put("note", clean(page.value("note"), 64));
        put("subtitle", subtitle);
        if (first || layout == "section") {
            if (layout == "section") a.insert("eyebrow", QString::number(++section).rightJustified(2, '0'));
            if (first && slideStyleFor(style).coverStyle == "linear") {
                if (!cards.isEmpty()) a["cards"] = cards;
                else if (!points.isEmpty()) a["points"] = QJsonArray::fromStringList(points.mid(0, 4));
            } else if (subtitle.isEmpty()) put("subtitle", points.value(0));
        } else if (layout == "timeline" || layout == "diagram") {
            a["steps"] = steps;
            if (!points.isEmpty()) a["points"] = QJsonArray::fromStringList(points);
        } else if (layout == "table") {
            a["headers"] = page["headers"];
            a["rows"] = page["rows"];
        } else if (layout == "metrics" || (layout == "bento" && !cards.isEmpty())) {
            a.insert("cards", cards);
        } else if (layout == "compare") {
            put("leftTitle", clean(page.value("leftTitle"), 10));
            put("rightTitle", clean(page.value("rightTitle"), 10));
            if (!left.isEmpty()) a.insert("leftPoints", QJsonArray::fromStringList(left));
            if (!right.isEmpty()) a.insert("rightPoints", QJsonArray::fromStringList(right));
        } else {
            if (layout == "chart") {
                a["chartType"] = page["chartType"].toString("bar");
                a["categories"] = page["categories"];
                a["series"] = page["series"];
                points = points.mid(0, 4);
            }
            if (!points.isEmpty()) a["points"] = QJsonArray::fromStringList(points);
        }
        const AssistantCommand command{"slide.add", a};
        if (!validateCommand(command).ok) return {};
        plan.append({QStringLiteral("第 %1 页").arg(i + 1), {}, describeCommand(command), slidePreview(a), command});
    }
    return plan;
}

QString slidesContext(const QJsonObject& read)
{
    QString text = QStringLiteral("演示文稿共 %1 页，现在在第 %2 页：").arg(read.value(QStringLiteral("count")).toInt())
                       .arg(read.value(QStringLiteral("current")).toInt());
    for (const QJsonValue& value : read.value(QStringLiteral("slides")).toArray()) {
        const QJsonObject slide = value.toObject();
        QStringList parts;
        parts << QStringLiteral("标题“%1”").arg(slide.value(QStringLiteral("title")).toString());
        if (slide.contains(QStringLiteral("subtitle")))
            parts << QStringLiteral("副标题“%1”").arg(slide.value(QStringLiteral("subtitle")).toString());
        for (const auto key : {"leftTitle", "rightTitle", "note", "footer"})
            if (slide.contains(key)) parts << slide.value(key).toString();
        QStringList body;
        for (const QJsonValue& line : slide.value(QStringLiteral("body")).toArray()) body << line.toString();
        if (!body.isEmpty()) parts << QStringLiteral("正文：") + body.join(QStringLiteral(" / "));
        QStringList other;
        for (const QJsonValue& line : slide.value(QStringLiteral("other")).toArray()) other << line.toString();
        if (!other.isEmpty()) parts << QStringLiteral("其他文字：") + other.join(QStringLiteral(" / "));
        text += QStringLiteral("\n第 %1 页：").arg(slide.value(QStringLiteral("slide")).toInt()) + parts.join(QStringLiteral("；"));
    }
    return text;
}

std::optional<AssistantCommand> directSlideCommand(const QString& text)
{
    if (isQuestion(text) || text.contains(phrase("不要|别|取消"))) return {};
    const auto cmd = [](const QString& name, const QJsonObject& args) { return AssistantCommand{name, args, CommandSource::User}; };
    const auto single = phrase(R"((?:加|插入|补)\s*(?:一|1)\s*页\s*(时间轴|路线图|双栏对比|两栏对比|总结|结束页|结尾页)[。！!]?$)").match(text);
    if (single.hasMatch()) {
        const auto title = single.captured(1);
        QJsonObject a{{"title", title}, {"style", "fluent-light"}, {"position", "end"}};
        if (title == "时间轴" || title == "路线图") {
            a["layout"] = "timeline";
            QJsonArray steps;
            for (int i = 0; i < 3; ++i) steps.append(QJsonObject{{"title", "【待填：阶段】"}, {"detail", "【待填：里程碑】"}});
            a["steps"] = steps;
        } else if (title.contains("对比")) {
            a["layout"] = "compare";
            a["leftTitle"] = "现状";
            a["rightTitle"] = "方案";
            a["leftPoints"] = QJsonArray{"【待填：现状】"};
            a["rightPoints"] = QJsonArray{"【待填：方案】"};
        } else {
            a["layout"] = "ending";
            a["title"] = title == "总结" ? "总结" : "谢谢聆听";
            a["subtitle"] = "【待填：总结】";
        }
        return cmd("slide.add", a);
    }
    if (!text.contains(phrase(R"(第\s*[一二三四五六七八九十0-9]+\s*页)")) && (text.contains("换成") || text.contains("改成"))) {
        if (const auto id = namedSlideStyle(text); !id.isEmpty()) return cmd("slides.theme", {{"palette", slidePaletteId(id)}});
        if (text.contains("商务蓝")) return cmd("slides.theme", {{"palette", "businessBlue"}});
        if (text.contains("暖米")) return cmd("slides.theme", {{"palette", "warmEditorial"}});
        if (text.contains("翡翠")) return cmd("slides.theme", {{"palette", "emeraldClean"}});
    }
    const auto page = phrase(R"(第\s*([一二三四五六七八九十0-9]+)\s*页)").match(text);
    if (!page.hasMatch()) return {};
    const int slide = ordinal(page.captured(1));
    if (text.contains("插入") && text.contains("表格")) return cmd("slide.insertTable", {{"slide", slide}});
    if (text.contains("插入")) {
        QString shape;
        if (text.contains("圆角矩形")) shape = "roundRect";
        else if (text.contains("箭头")) shape = "arrowRight";
        else if (text.contains("圆形")) shape = "ellipse";
        if (!shape.isEmpty()) return cmd("slide.insertShape", {{"slide", slide}, {"shapeType", shape}});
    }
    if (text.contains("标题") && (text.contains("改成") || text.contains("设为"))) {
        QJsonObject a{{"slide", slide}, {"target", "title"}};
        const auto size = phrase(R"(([0-9]+)\s*号)").match(text);
        if (size.hasMatch()) a["fontSizePt"] = size.captured(1).toInt();
        if (text.contains("加粗")) a["bold"] = true;
        if (text.contains("白色")) a["textColor"] = "#FFFFFF";
        if (text.contains("居中")) a["alignment"] = "center";
        if (a.size() > 2) return cmd("slide.styleElement", a);
    }
    return {};
}
} // namespace openoffice
