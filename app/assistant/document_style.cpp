#include "document_style.h"
#include "system_fonts.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace openoffice {
namespace {

constexpr double kPriorWeight = 0.30;
constexpr double kSceneWeight = 0.55;
constexpr double kPreferenceWeight = 0.15;
constexpr double kExploration = 0.12;
constexpr double kFloor = 0.05;

const QStringList& knownScenes()
{
    static const QStringList scenes{QStringLiteral("official"), QStringLiteral("meeting"), QStringLiteral("report"),
                                    QStringLiteral("event"), QStringLiteral("festive"), QStringLiteral("finance"),
                                    QStringLiteral("education"), QStringLiteral("tech"), QStringLiteral("personal"),
                                    QStringLiteral("letter"), QStringLiteral("general")};
    return scenes;
}

// A colour as 0-255 channels rounded to whole values, as it is written ("#RRGGBB").
struct Rgb {
    int red = 0;
    int green = 0;
    int blue = 0;
};

Rgb fromHex(const QString& text)
{
    const QString digits = text.startsWith(QLatin1Char('#')) ? text.mid(1) : text;
    bool ok = false;
    const uint value = digits.toUInt(&ok, 16);
    if (!ok || digits.size() != 6) return {};
    return {int((value >> 16) & 0xFF), int((value >> 8) & 0xFF), int(value & 0xFF)};
}

QString hex(const Rgb& color)
{
    return QStringLiteral("#%1%2%3").arg(color.red, 2, 16, QLatin1Char('0')).arg(color.green, 2, 16, QLatin1Char('0'))
        .arg(color.blue, 2, 16, QLatin1Char('0')).toUpper();
}

double luminance(const Rgb& color)
{
    const auto channel = [](int value) {
        const double v = value / 255.0;
        return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(color.red) + 0.7152 * channel(color.green) + 0.0722 * channel(color.blue);
}

double contrast(const Rgb& first, const Rgb& second)
{
    const double a = luminance(first);
    const double b = luminance(second);
    return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

Rgb hsl(double hue, double saturation, double lightness)
{
    const double h = std::fmod(std::fmod(hue, 360.0) + 360.0, 360.0) / 360.0;
    const double s = std::clamp(saturation, 0.0, 1.0);
    const double l = std::clamp(lightness, 0.0, 1.0);
    const double q = l < 0.5 ? l * (1 + s) : l + s - l * s;
    const double p = 2 * l - q;
    const auto channel = [p, q](double t) {
        if (t < 0) t += 1;
        if (t > 1) t -= 1;
        if (t < 1.0 / 6) return p + (q - p) * 6 * t;
        if (t < 0.5) return q;
        if (t < 2.0 / 3) return p + (q - p) * (2.0 / 3 - t) * 6;
        return p;
    };
    const auto byte = [](double v) { return int(std::lround(std::clamp(v, 0.0, 1.0) * 255)); };
    return {byte(channel(h + 1.0 / 3)), byte(channel(h)), byte(channel(h - 1.0 / 3))};
}

// Darker until it stands `ratio` against `against`.
Rgb darkUntil(double hue, double saturation, double lightness, const Rgb& against, double ratio)
{
    Rgb color = hsl(hue, saturation, lightness);
    while (contrast(color, against) < ratio && lightness > 0.02) {
        lightness -= 0.01;
        color = hsl(hue, saturation, lightness);
    }
    return color;
}

// Lighter until `on` stands `ratio` against it.
Rgb lightUntil(double hue, double saturation, double lightness, const Rgb& on, double ratio)
{
    Rgb color = hsl(hue, saturation, lightness);
    while (contrast(on, color) < ratio && lightness < 0.995) {
        lightness += 0.005;
        color = hsl(hue, saturation, lightness);
    }
    return color;
}

bool number(const QJsonValue& value, double low, double high, double* out)
{
    if (!value.isDouble()) return false;
    const double v = value.toDouble();
    if (v < low || v > high) return false;
    *out = v;
    return true;
}

bool oneOf(const QJsonValue& value, const QStringList& choices, QString* out)
{
    if (!value.isString() || !choices.contains(value.toString())) return false;
    *out = value.toString();
    return true;
}

bool boolean(const QJsonValue& value, bool* out)
{
    if (!value.isBool()) return false;
    *out = value.toBool();
    return true;
}

// A font name goes into a style attribute: letters, digits, spaces and hyphens only.
bool fontName(const QJsonValue& value, QString* out)
{
    static const QRegularExpression name(QStringLiteral("^[\\p{L}\\p{N} \\-]{1,40}$"));
    if (!value.isString() || !name.match(value.toString()).hasMatch()) return false;
    *out = value.toString().trimmed();
    return !out->isEmpty();
}

QString readPack(const QJsonObject& object, StylePack* pack)
{
    static const QRegularExpression idPattern(QStringLiteral("^[a-z0-9][a-z0-9-]{0,39}$"));
    pack->id = object.value(QStringLiteral("id")).toString();
    if (!idPattern.match(pack->id).hasMatch()) return QStringLiteral("id 只能用小写字母、数字和连字符");
    pack->name = object.value(QStringLiteral("name")).toString().trimmed();
    if (pack->name.isEmpty() || pack->name.size() > 12) return QStringLiteral("name 要有，最多 12 个字");
    pack->description = object.value(QStringLiteral("description")).toString().trimmed();
    if (pack->description.isEmpty() || pack->description.size() > 60) return QStringLiteral("description 要有，最多 60 个字");
    if (!number(object.value(QStringLiteral("prior")), 0, 1, &pack->prior)) return QStringLiteral("prior 要是 0 到 1 的数");
    const QJsonObject scenes = object.value(QStringLiteral("scenes")).toObject();
    if (scenes.isEmpty()) return QStringLiteral("scenes 要有");
    for (auto it = scenes.begin(); it != scenes.end(); ++it) {
        double weight = 0;
        if (!knownScenes().contains(it.key())) return QStringLiteral("不认识的场景 ") + it.key();
        if (!number(it.value(), 0, 1, &weight)) return QStringLiteral("场景 ") + it.key() + QStringLiteral(" 的权重要是 0 到 1 的数");
        pack->scenes.insert(it.key(), weight);
    }
    const QJsonObject palette = object.value(QStringLiteral("palette")).toObject();
    if (!number(palette.value(QStringLiteral("hue")), 0, 360, &pack->hue)) return QStringLiteral("palette.hue 要是 0 到 360 的数");
    if (!number(palette.value(QStringLiteral("chroma")), 0, 1, &pack->chroma)) return QStringLiteral("palette.chroma 要是 0 到 1 的数");
    const QJsonObject fonts = object.value(QStringLiteral("fonts")).toObject();
    if (!fontName(fonts.value(QStringLiteral("heading")), &pack->headingFont) || !fontName(fonts.value(QStringLiteral("body")), &pack->bodyFont))
        return QStringLiteral("fonts.heading 和 fonts.body 要是字体名（字母、数字、空格）");
    const QJsonObject sizes = object.value(QStringLiteral("sizes")).toObject();
    if (!number(sizes.value(QStringLiteral("title")), 8, 48, &pack->titleSize)
        || !number(sizes.value(QStringLiteral("heading")), 8, 48, &pack->headingSize)
        || !number(sizes.value(QStringLiteral("subheading")), 8, 48, &pack->subheadingSize)
        || !number(sizes.value(QStringLiteral("body")), 8, 48, &pack->bodySize))
        return QStringLiteral("sizes 的 title、heading、subheading、body 要是 8 到 48 的磅值");
    if (!oneOf(object.value(QStringLiteral("title")).toObject().value(QStringLiteral("align")),
               {QStringLiteral("left"), QStringLiteral("center")}, &pack->titleAlign))
        return QStringLiteral("title.align 要是 left 或 center");
    if (!boolean(object.value(QStringLiteral("headings")).toObject().value(QStringLiteral("rule")), &pack->headingRule))
        return QStringLiteral("headings.rule 要是 true 或 false");
    const QJsonObject body = object.value(QStringLiteral("body")).toObject();
    if (!number(body.value(QStringLiteral("lineHeight")), 1, 3, &pack->lineHeight)
        || !boolean(body.value(QStringLiteral("firstLineIndent")), &pack->firstLineIndent)
        || !number(body.value(QStringLiteral("spaceAfter")), 0, 24, &pack->spaceAfter))
        return QStringLiteral("body 要有 lineHeight（1 到 3）、firstLineIndent（true/false）、spaceAfter（0 到 24 磅）");
    if (!oneOf(object.value(QStringLiteral("emphasis")), {QStringLiteral("accent"), QStringLiteral("bold")}, &pack->emphasis))
        return QStringLiteral("emphasis 要是 accent 或 bold");
    const QJsonObject table = object.value(QStringLiteral("table")).toObject();
    if (!oneOf(table.value(QStringLiteral("header")), {QStringLiteral("solid"), QStringLiteral("tint"), QStringLiteral("line")},
               &pack->tableHeader)
        || !boolean(table.value(QStringLiteral("banded")), &pack->banded))
        return QStringLiteral("table.header 要是 solid、tint 或 line，table.banded 要是 true 或 false");
    return {};
}

} // namespace

QList<StylePack> parseStylePacks(const QByteArray& json, QStringList* errors)
{
    QList<StylePack> packs;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (!document.isObject()) {
        if (errors) errors->append(QStringLiteral("不是 JSON 对象：") + parseError.errorString());
        return packs;
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString() != QStringLiteral("open-office-style-packs")
        || root.value(QStringLiteral("version")).toInt() != 1) {
        if (errors) errors->append(QStringLiteral("format 要是 open-office-style-packs，version 要是 1"));
        return packs;
    }
    QSet<QString> ids;
    const QJsonArray list = root.value(QStringLiteral("packs")).toArray();
    for (int i = 0; i < list.size(); ++i) {
        StylePack pack;
        QString problem = list[i].isObject() ? readPack(list[i].toObject(), &pack) : QStringLiteral("不是对象");
        if (problem.isEmpty() && ids.contains(pack.id)) problem = QStringLiteral("id 重复");
        if (!problem.isEmpty()) {
            if (errors) errors->append(QStringLiteral("第 %1 个风格包（%2）：%3").arg(i + 1).arg(pack.id, problem));
            continue;
        }
        ids.insert(pack.id);
        packs.append(pack);
    }
    return packs;
}

const QList<StylePack>& builtinStylePacks()
{
    static const QList<StylePack> packs = [] {
        QFile file(QStringLiteral(":/style_packs.json"));
        if (!file.open(QIODevice::ReadOnly)) return QList<StylePack>();
        return parseStylePacks(file.readAll(), nullptr);
    }();
    return packs;
}

const StylePack* findStylePack(const QString& id)
{
    // 许愿使用的名称与既有风格档案共享同一份配置和权重。
    if (id == "academic-paper") return findStylePack("academic-three-line");
    for (const StylePack& pack : builtinStylePacks())
        if (pack.id == id) return &pack;
    return nullptr;
}

double contrastRatio(const QString& first, const QString& second)
{
    return contrast(fromHex(first), fromHex(second));
}

StylePalette paletteFor(double hue, double chroma)
{
    const Rgb white{255, 255, 255};
    const Rgb text{0x26, 0x26, 0x26};
    const bool grey = chroma <= 0.001;
    const auto saturation = [grey, chroma](double base, double scale) { return grey ? 0.0 : std::clamp(base + scale * chroma, 0.0, 1.0); };
    StylePalette palette;
    // A vivid warm hue darkened from 32% lightness to 7:1 turns brown (#874617 at hue 25, chroma
    // 0.8); from 50% to 5:1 it stays orange (#AA581D), and white text on it still passes AA
    // (the aesthetic acceptance report, tier A, 2026-12-06). Other hues keep 7:1.
    const bool vividWarm = !grey && hue >= 15 && hue <= 45 && chroma >= 0.6;
    const Rgb primary = vividWarm ? darkUntil(hue, saturation(0.15, 0.7), 0.5, white, 5.0)
                                  : darkUntil(hue, saturation(0.15, 0.7), 0.32, white, 7.0);
    palette.primary = hex(primary);
    palette.accent = hex(darkUntil(hue, saturation(0.2, 0.75), 0.45, white, 4.5));
    palette.tint = hex(lightUntil(hue, saturation(0.25, 0.5), 0.95, text, 12.0));
    Rgb strong = hsl(hue, saturation(0.3, 0.5), 0.86);
    double lightness = 0.86;
    while ((contrast(primary, strong) < 4.5 || contrast(text, strong) < 7.0) && lightness < 0.995) {
        lightness += 0.005;
        strong = hsl(hue, saturation(0.3, 0.5), lightness);
    }
    palette.tintStrong = hex(strong);
    palette.border = hex(hsl(hue, saturation(0.2, 0.4), grey ? 0.65 : 0.72));
    palette.text = hex(text);
    palette.ink = grey ? QStringLiteral("#1A1A1A") : palette.primary;
    palette.rule = grey ? QStringLiteral("#404040") : palette.accent;
    return palette;
}

QMap<QString, double> detectScenes(const QString& taskId, const QString& text)
{
    QMap<QString, double> scenes;
    static const QMap<QString, QString> byTask{
        {QStringLiteral("notice"), QStringLiteral("official")}, {QStringLiteral("minutes"), QStringLiteral("meeting")},
        {QStringLiteral("report"), QStringLiteral("report")},   {QStringLiteral("email"), QStringLiteral("letter")},
        {QStringLiteral("leave"), QStringLiteral("letter")},    {QStringLiteral("plan"), QStringLiteral("event")}};
    if (byTask.contains(taskId)) scenes.insert(byTask.value(taskId), 1.0);
    static const QList<QPair<QString, QRegularExpression>> words{
        {QStringLiteral("official"), QRegularExpression(QStringLiteral("通知|公告|通报|请示|批复|规定|办法|制度|决定|公文|红头"))},
        {QStringLiteral("meeting"), QRegularExpression(QStringLiteral("会议|纪要|例会|座谈|研讨会"))},
        {QStringLiteral("report"), QRegularExpression(QStringLiteral("总结|汇报|报告|述职|周报|月报|年报|季报|复盘|工作计划"))},
        {QStringLiteral("event"), QRegularExpression(QStringLiteral("活动|策划|晚会|联欢|庆典|团建|运动会|比赛|大赛|开幕|发布会|展会|年会|聚会|生日|游园"))},
        {QStringLiteral("festive"), QRegularExpression(QStringLiteral("春节|新年|元旦|中秋|国庆|端午|元宵|重阳|七夕|婚礼|婚宴|喜报|贺信|贺词|庆祝|周年庆|年会|新春"))},
        {QStringLiteral("finance"), QRegularExpression(QStringLiteral("财务|预算|决算|报销|费用|成本|收入|营收|利润|报价|采购|账目|资金"))},
        {QStringLiteral("education"), QRegularExpression(QStringLiteral("教学|课程|教案|学习|培训|学生|班级|考试|作业|讲座|论文|研究|课题|读书"))},
        {QStringLiteral("tech"), QRegularExpression(QStringLiteral("技术|产品|需求|系统|软件|开发|数据|架构|测试|上线|版本|接口|算法"))},
        {QStringLiteral("personal"), QRegularExpression(QStringLiteral("简历|求职|自我介绍|自荐|履历|应聘|个人陈述"))},
        {QStringLiteral("letter"), QRegularExpression(QStringLiteral("邮件|书信|感谢信|邀请函|请假|申请书|倡议书|慰问|家长信"))}};
    for (const auto& [scene, pattern] : words)
        if (pattern.match(text).hasMatch()) scenes.insert(scene, std::max(scenes.value(scene, 0.0), 0.8));
    return scenes;
}

QList<ScoredStyle> scoreStylePacks(const QList<StylePack>& packs, const QMap<QString, double>& scenes,
                                   const QMap<QString, double>& preferences, const std::function<double()>& random)
{
    QList<ScoredStyle> scored;
    for (const StylePack& pack : packs) {
        double match = 0;
        if (scenes.isEmpty()) {
            match = pack.scenes.value(QStringLiteral("general"), 0.5);
        } else {
            for (auto it = scenes.begin(); it != scenes.end(); ++it)
                match = std::max(match, it.value() * pack.scenes.value(it.key(), 0.0));
        }
        const double preference = std::clamp(preferences.value(pack.id, 0.0), -1.0, 1.0);
        const double explore = random ? std::clamp(random(), 0.0, 1.0) * kExploration : 0.0;
        const double score = kPriorWeight * pack.prior + kSceneWeight * match + kPreferenceWeight * preference + explore;
        scored.append({&pack, std::max(score, kFloor)});
    }
    return scored;
}

QList<ScoredStyle> styleCandidates(QList<ScoredStyle> scored, int best, const std::function<double()>& random)
{
    std::stable_sort(scored.begin(), scored.end(), [](const ScoredStyle& a, const ScoredStyle& b) { return a.score > b.score; });
    QList<ScoredStyle> chosen = scored.mid(0, best);
    const QList<ScoredStyle> rest = scored.mid(best);
    QStringList skip;
    for (const ScoredStyle& item : chosen) skip.append(item.pack->id);
    if (!rest.isEmpty()) {
        if (const StylePack* extra = drawStyle(rest, skip, random))
            for (const ScoredStyle& item : rest)
                if (item.pack == extra) chosen.append(item);
    }
    return chosen;
}

const StylePack* drawStyle(const QList<ScoredStyle>& scored, const QStringList& skip, const std::function<double()>& random)
{
    QList<ScoredStyle> open;
    for (const ScoredStyle& item : scored)
        if (!skip.contains(item.pack->id)) open.append(item);
    if (open.isEmpty()) open = scored;
    if (open.isEmpty()) return nullptr;
    double total = 0;
    for (const ScoredStyle& item : open) total += item.score;
    double point = (random ? std::clamp(random(), 0.0, 0.999999) : 0.0) * total;
    for (const ScoredStyle& item : open) {
        if (point < item.score) return item.pack;
        point -= item.score;
    }
    return open.last().pack;
}

namespace {
struct SlideMaster {
    QString id, palette, name;
};
const QList<SlideMaster> slideMasters{
    {"keynote-swiss", "keynoteSwiss", "极夜瑞士极简"},
    {"linear-stripe", "linearStripe", "Linear 产品风"},
    {"exec-consulting", "execConsulting", "投行咨询极简"},
    {"oriental-paper", "orientalPaper", "东方暖纸出版"},
    {"fluent-light", "fluentLight", "浅色科技风"},
    {"mckinsey-exec", "mckinseyExec", "咨询高管风"},
    {"dark-keynote", "darkKeynote", "深色发布会风"}
};
}

QStringList slideStyleIds()
{
    QStringList ids;
    for (const auto& m : slideMasters) ids << m.id;
    for (const auto& pack : builtinStylePacks()) if (!ids.contains(pack.id)) ids << pack.id;
    return ids;
}

QString slideStyleName(const QString& id)
{
    for (const auto& m : slideMasters)
        if (m.id == id || m.palette == id) return m.name;
    if (const auto* pack = findStylePack(id)) return pack->name;
    return {};
}

QString slidePaletteId(const QString& id)
{
    for (const auto& m : slideMasters)
        if (m.id == id) return m.palette;
    return id;
}

SlideVisualStyle slideStyleFor(const StylePack& pack)
{
    // 同一风格包的文档色板和幻灯片母版分别解析，避免把深色背景带入 Word。
    for (const auto& master : slideMasters)
        if (master.id == pack.id) return slideStyleFor(master.palette);
    const StylePalette p = paletteFor(pack.hue, pack.chroma);
    const QString pale = contrastRatio(p.primary, "#E2EAF3") >= 4.5 ? "#E2EAF3" : "#F8FAFC";
    return {p.primary, p.accent, "#FFFFFF", p.tint, p.tintStrong, p.border, "#1A2233", "#5A667A",
            "#FFFFFF", pale, pack.headingFont, pack.bodyFont, "light", "fluent", p.tintStrong,
            paletteFor(std::fmod(pack.hue + 290, 360), pack.chroma).accent,
            paletteFor(std::fmod(pack.hue + 170, 360), pack.chroma).accent, p.border};
}

SlideVisualStyle slideStyleFor(const QString& id)
{
    const auto palette = slidePaletteId(id);
    const QString font = "Microsoft YaHei";
    if (palette == "keynoteSwiss" || palette == "darkKeynote")
        return {"#0F1A2E", "#22D3EE", "#0B1322", "#161E2E", "#1F2A3E", "#2B364C", "#FFFFFF", "#8B9BB4",
                "#FFFFFF", "#CBD5E1", font, font, "dark", "keynote", "#1F2A3E", "#FACC15", "#34D399", "#233045",
                true, 44, 26, 18, 40, 14, "#CBD5E1", "#F5EFE0", "#182132", "#FACC15"};
    if (palette == "linearStripe")
        return {"#151A25", "#818CF8", "#0D1017", "#151A25", "#1B2233", "#293247", "#F8FAFC", "#8B95A8",
                "#F8FAFC", "#CBD5E1", font, font, "dark", "linear", "#1B2233", "#10B981", "#38BDF8", "#202634",
                true, 42, 26, 18, 40, 14, "#CBD5E1", "#1D253A", "#A5B4FC", "#FACC15"};
    if (palette == "execConsulting" || palette == "mckinseyExec")
        return {"#141B2D", "#2B5B84", "#FFFFFF", "#F5F7FA", "#EDF1F7", "#DDE3EC", "#141B2D", "#64748B",
                "#FFFFFF", "#CBD5E1", font, font, "light", "split", "#EDF1F7", "#1D6F5A", "#B84A39", "#EDF1F7",
                false, 38, 26, 18, 40, 14, "#334155", "#EDF1F7", "#141B2D", "#141B2D"};
    if (palette == "orientalPaper")
        return {"#2E4C40", "#9E3B2B", "#F6F2EA", "#EBE4D6", "#E3DAC9", "#D4CBB8", "#1F1D1A", "#625A50",
                "#FFFFFF", "#E3DAC9", "STZhongsong", font, "light", "frame", "#E3DAC9", "#2E4C40", "#8A5A2B", "#E3DAC9",
                false, 40, 26, 18, 40, 14, "#4A443C", "#E6D5CE", "#9E3B2B", "#2E4C40"};
    if (const auto* pack = findStylePack(id)) return slideStyleFor(*pack);
    return {"#1B437E", "#2563EB", "#F7F9FC", "#FFFFFF", "#EBF2FF", "#E2E8F0", "#161E2E", "#5A667A",
            "#FFFFFF", "#DBEAFE", font, font, "light", "fluent", "#EBF2FF", "#0F9D73", "#E07024", "#E2E8F0"};
}

static QString blend(const QString& base, const QString& shade, double weight)
{
    const auto a = fromHex(base), b = fromHex(shade);
    const auto channel = [weight](int x, int y) { return qRound(x + (y - x) * weight); };
    return hex({channel(a.red, b.red), channel(a.green, b.green), channel(a.blue, b.blue)});
}

static bool darkBackground(const QString& bg)
{
    return contrastRatio("#FFFFFF", bg) > contrastRatio("#000000", bg);
}

QString readableInk(const QString& ink, const QString& background)
{
    if (!ink.isEmpty() && contrastRatio(ink, background) >= 4.65) return ink;
    const QString target = darkBackground(background) ? "#FFFFFF" : "#000000";
    for (int step = 1; step < 20; ++step) {
        const auto candidate = blend(ink, target, step / 20.0);
        if (contrastRatio(candidate, background) >= 4.65) return candidate;
    }
    return target;
}

static QString installedFamily(const QString& name, const QString& fallback)
{
    if (name.isEmpty()) return fallback;
    const auto font = resolveSystemFont(name);
    return font.installed ? font.canonicalFamily : fallback;
}

static bool slideAtoms(const QJsonObject& args)
{
    for (const auto* key : {"backgroundColor", "primaryColor", "accentColor", "surfaceColor", "textColor", "headingFont", "bodyFont"})
        if (args.contains(QLatin1String(key))) return true;
    return false;
}

bool usesStyledSlide(const QJsonObject& args)
{
    return args.contains("layout") || args.contains("style") || args.contains("replaceBlank")
        || args.contains("pageLabel") || slideAtoms(args);
}

SlideVisualStyle slideDesign(const QJsonObject& args)
{
    const auto id = args["style"].toString();
    const auto canvas = args["backgroundColor"].toString("#FFFFFF");
    auto v = slideStyleFor(id.isEmpty() ? (darkBackground(canvas) ? "keynote-swiss" : "fluent-light") : id);
    if (!id.isEmpty() && !slideAtoms(args)) return v;
    if (id.isEmpty()) {
        v.canvas = canvas;
        v.coverStyle = "fluent";
        v.primary = darkBackground(canvas) ? "#B5C8E1" : "#243852";
        v.accent = darkBackground(canvas) ? "#91C9CE" : "#326869";
    }
    v.canvas = args["backgroundColor"].toString(v.canvas);
    v.dark = darkBackground(v.canvas);
    v.themeMode = v.dark ? "dark" : "light";
    v.primary = args["primaryColor"].toString(v.primary);
    v.accent = args["accentColor"].toString(v.accent);
    v.headingFont = installedFamily(args["headingFont"].toString(), v.headingFont);
    v.bodyFont = installedFamily(args["bodyFont"].toString(), v.bodyFont);
    v.ink = readableInk(args["textColor"].toString(v.ink), v.canvas);
    v.bodyInk = readableInk(args["textColor"].toString(v.bodyInk.isEmpty() ? v.ink : v.bodyInk), v.canvas);
    v.muted = readableInk(blend(v.canvas, v.bodyInk, .68), v.canvas);
    v.cardBg = args["surfaceColor"].toString(args.contains("backgroundColor") || id.isEmpty()
        ? blend(v.canvas, v.ink, .06) : v.cardBg);
    v.border = blend(v.canvas, v.ink, .23);
    v.cardHeader = blend(v.cardBg, v.primary, .13);
    v.cardElevated = v.cardHeader;
    v.chartGrid = v.border;
    v.pillBg = blend(v.cardBg, v.accent, .16);
    v.pillText = readableInk(v.accent, v.pillBg);
    v.highlight = readableInk(v.primary, v.canvas);
    v.onPrimary = darkBackground(v.primary) ? "#FFFFFF" : "#000000";
    v.onPrimaryMuted = readableInk(blend(v.primary, v.onPrimary, .79), v.primary);
    return v;
}

bool hasWordDesign(const QJsonObject& args)
{
    for (const auto* key : {"headingFont", "primaryColor", "accentColor", "tintColor", "textColor",
                            "masthead", "calloutColor", "tableStyle", "pageBackground"})
        if (args.contains(QLatin1String(key))) return true;
    return false;
}

DocumentStyle wordBase(const DocumentStyle* style, const QJsonObject& args)
{
    DocumentStyle result = style ? *style : DocumentStyle{};
    auto& pack = result.pack;
    if (!style) {
        pack.hue = 215;
        pack.chroma = .28;
        result.palette = paletteFor(pack.hue, pack.chroma);
        pack.bodyFont = pack.headingFont = "Microsoft YaHei";
        pack.spaceAfter = 6;
        pack.headingRule = true;
        pack.emphasis = "accent";
        pack.banded = true;
    }
    pack.tableHeader = args["tableStyle"].toString(pack.tableHeader);
    if (pack.tableHeader == "clean" || args["tableStyle"] == "line") pack.banded = false;
    return result;
}

WordVisualStyle wordDesign(const DocumentStyle& style, const QJsonObject& args)
{
    auto word = wordStyleFor(style);
    if (!hasWordDesign(args)) return word;
    if (args.contains("masthead")) {
        if (args["masthead"].toBool()) {
            if (word.eyebrow.isEmpty()) word.eyebrow = "专刊";
            word.label = args["mastheadLabel"].toString(word.label);
        } else word.eyebrow.clear();
    }
    if (!style.pack.id.isEmpty() && !args.contains("primaryColor") && !args.contains("accentColor")
        && !args.contains("textColor") && !args.contains("tintColor") && !args.contains("pageBackground")) return word;
    auto& p = word.palette;
    word.pageBackground = args["pageBackground"].toString(word.pageBackground);
    const auto bg = word.pageBackground.isEmpty() ? QString("#FFFFFF") : hex(fromHex(word.pageBackground));
    p.primary = args["primaryColor"].toString(p.primary);
    p.accent = args["accentColor"].toString(args.contains("primaryColor") ? blend(p.primary, bg, .18) : p.accent);
    p.text = readableInk(args["textColor"].toString(p.text), bg);
    p.ink = readableInk(p.primary, bg);
    p.rule = args.contains("accentColor") ? p.accent : blend(p.ink, bg, .23);
    p.tint = args["tintColor"].toString(blend(bg, p.primary, .07));
    p.tintStrong = blend(p.tint, p.primary, .09);
    p.border = blend(bg, p.ink, .30);
    word.chartColors = {p.accent, p.primary, p.ink};
    return word;
}

QJsonObject SlideVisualStyle::toJson() const
{
    return {{"themeMode", themeMode}, {"dark", dark}, {"coverStyle", coverStyle},
            {"cardElevated", cardElevated}, {"accent2", accent2}, {"accent3", accent3}, {"chartGrid", chartGrid},
            {"bodyInk", bodyInk.isEmpty() ? ink : bodyInk}, {"pillBg", pillBg.isEmpty() ? cardElevated : pillBg},
            {"pillText", pillText.isEmpty() ? primary : pillText}, {"highlight", highlight.isEmpty() ? primary : highlight},
            {"primary", primary},
            {"accent", accent},
            {"canvas", canvas},
            {"cardBg", cardBg},
            {"cardHeader", cardHeader},
            {"border", border},
            {"ink", ink},
            {"muted", muted},
            {"onPrimary", onPrimary},
            {"onPrimaryMuted", onPrimaryMuted},
            {"headingFont", headingFont},
            {"bodyFont", bodyFont},
            {"coverSize", coverSize},
            {"titleSize", titleSize},
            {"bodySize", bodySize},
            {"numberSize", numberSize},
            {"captionSize", captionSize}};
}

DocumentStyle documentStyle(const StylePack& pack)
{
    return {pack, paletteFor(pack.hue, pack.chroma)};
}

WordVisualStyle wordStyleFor(const DocumentStyle& style)
{
    WordVisualStyle word;
    auto& p = word.palette;
    p = style.palette;
    const auto& id = style.pack.id;
    // 刊头只标明版式，不推测期号、日期、审批状态或所属机构。
    if (id == "keynote-swiss") {
        word.eyebrow = "SWISS EDITION";
        word.label = "瑞士极简";
        p.primary = "#111827"; p.accent = "#1D4ED8"; p.tint = "#F3F5F8";
        word.chartColors = {p.accent, p.primary, "#3B82F6", "#15803D"};
    } else if (id == "linear-stripe") {
        word.eyebrow = "PRODUCT NOTES";
        word.label = "产品专刊";
        p.primary = "#0F172A"; p.accent = "#4F46E5"; p.tint = "#F4F5FB";
        word.chartColors = {p.accent, "#0F9473", p.primary, "#818CF8"};
    } else if (id == "exec-consulting") {
        word.eyebrow = "EXECUTIVE BRIEF";
        word.label = "决策简报";
        p.primary = "#141B2D"; p.accent = "#295982"; p.tint = "#F4F6F8";
        word.chartColors = {p.accent, "#18745D", "#B94A36", p.primary};
    } else if (id == "oriental-paper") {
        word.eyebrow = "ORIENTAL EDITION";
        word.label = "东方专刊";
        word.pageBackground = "#FAF7F0";
        p.primary = "#2E4D40"; p.accent = "#A75836"; p.tint = "#F1EBDF";
        p.tintStrong = "#E9E1D2"; p.border = "#DCD2C1"; p.text = "#473F36";
        word.chartColors = {p.primary, p.accent, "#8B8174", "#698570"};
    } else {
        word.chartColors = {p.accent, p.primary, p.text};
        return word;
    }
    p.ink = p.primary;
    p.rule = (id == "exec-consulting" || id == "oriental-paper") ? p.primary : p.accent;
    return word;
}

} // namespace openoffice
