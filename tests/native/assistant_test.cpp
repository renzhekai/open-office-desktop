#include "assistant/conversation_store.h"
#include "assistant/chinese_guard.h"
#include "assistant/document_style.h"
#include "assistant/style_profile.h"
#include "assistant/assistant_commands.h"
#include "assistant/cloud_models.h"
#include "assistant/assistant_tasks.h"
#include "assistant/engine_client.h"
#include "assistant/local_assistant.h"
#include "assistant/local_engine.h"
#include "assistant/markdown_html.h"
#include "assistant/model_catalog.h"
#include "assistant/model_downloader.h"
#include "assistant/ollama_client.h"
#include "fake_ollama.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QProcess>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QtTest>

#include <algorithm>

using namespace openoffice;

class AssistantTest final : public QObject {
    Q_OBJECT

private slots:
    void stage7CommandsAndReference()
    {
        const auto reference=cloudEditorInstructions();
        for(auto key:{"ONLYOFFICE v10.0.0","SetEvenAndOddHdrFtr","GetAllTables","CreateTable(rows,cols)","先行后列"})QVERIFY(reference.contains(key));
        for(auto name:{"document.insertFootnote","document.insertEndnote","document.insertImage","slide.insertImage","sheet.pivotSummary"}){QVERIFY(findCommand(name));QVERIFY(externalCommand(name));}
        QVERIFY(validateCommand({"format.paragraphs",{{"paragraphs","1"},{"listType","multilevel"},{"listLevel",3}}}).ok);
        QVERIFY(!validateCommand({"format.paragraphs",{{"paragraphs","1"},{"listLevel",4}}}).ok);
        QVERIFY(validateCommand({"document.insertFootnote",{{"text","真实来源"},{"paragraph",1}}}).ok);
        QVERIFY(!validateCommand({"document.insertFootnote",{{"text",""}}}).ok);
        QVERIFY(validateCommand({"sheet.pivotSummary",{{"groupBy","分类"},{"valueColumn","金额"},{"mode","pivot"}}}).ok);
        QVERIFY(!validateCommand({"sheet.pivotSummary",{{"groupBy","分类"},{"valueColumn","金额"},{"agg","median"}}}).ok);
        for(auto path:{"https://example.org/a.png","//server/share/a.png","\\\\server\\share\\a.png","relative.png","C:/a.svg"})
            QVERIFY(!validateCommand({"document.insertImage",{{"path",path}}}).ok);
        for(auto word:{"插入脚注：真实来源","添加尾注：补充说明"}){auto c=directWordLayoutCommand(word);QVERIFY(c);QVERIFY(validateCommand(*c).ok);}
    }

    void slideCommands3a()
    {
        const QList<AssistantCommand> commands{
            {"slides.theme", {{"palette", "darkTech"}, {"slides", "1-3"}}},
            {"slide.insertShape", {{"shapeType", "roundRect"}}},
            {"slide.insertTable", {{"headers", QJsonArray{"字段", "内容"}}, {"rows", QJsonArray{"名称|说明"}}}},
            {"slide.styleElement", {{"target", "title"}, {"fontSizePt", 32}, {"bold", true}}}
        };
        for (const auto& c : commands) {
            QVERIFY(validateCommand(c).ok);
            QVERIFY(externalCommand(c.name));
            QVERIFY(commandFitsDocument(*findCommand(c.name), "presentation"));
            QVERIFY(!commandFitsDocument(*findCommand(c.name), "spreadsheet"));
            QVERIFY(describeCommand(c).contains("可撤销"));
        }
        QVERIFY(!validateCommand({"slides.theme", {{"palette", "unknown"}}}).ok);
        QVERIFY(!validateCommand({"slides.theme", {{"slides", "3-1"}}}).ok);
        QVERIFY(!validateCommand({"slides.theme", {{"backgroundColor", "white"}}}).ok);
        QVERIFY(!validateCommand({"slide.insertShape", {{"shapeType", "triangle"}}}).ok);
        QVERIFY(!validateCommand({"slide.insertShape", {{"shapeType", "rect"}, {"slide", 0}}}).ok);
        QVERIFY(!validateCommand({"slide.insertTable", {{"rows", QJsonArray{""}}}}).ok);
        QVERIFY(!validateCommand({"slide.insertTable", {{"rows", QJsonArray{"名称|说明", "名称"}}}}).ok);
        QVERIFY(!validateCommand({"slide.styleElement", {{"fontSizePt", 145}}}).ok);
        QVERIFY(!validateCommand({"slide.styleElement", {}}).ok);
        for (const auto& text : {"把整套 PPT 换成深色科技风", "换成商务蓝配色", "换成暖米杂志风", "换成翡翠极简风", "在第 1 页插入一个圆角矩形", "在第 1 页插入一个箭头", "在第 1 页插入一个圆形", "把第 1 页标题改成 32 号加粗白色", "把第 1 页标题改成居中"}) {
            const auto c = directSlideCommand(text);
            QVERIFY2(c.has_value(), text);
            QVERIFY(validateCommand(*c).ok);
        }
        const auto table = directSlideCommand("在第 2 页插入表格");
        QVERIFY(table && table->name == "slide.insertTable");
        QVERIFY(!validateCommand(*table).ok); // 缺真实数据时不生成占位内容
        QVERIFY(!directSlideCommand("不要换成商务蓝配色"));
        QVERIFY(!directSlideCommand("怎么插入圆形？"));
    }
    void sheetCommands3a()
    {
        const AssistantCommand format{"cells.conditionalFormat", {{"range", "B2:B20"}, {"rule", "greaterThan"}, {"value", "100"}}};
        QVERIFY(validateCommand(format).ok);
        QVERIFY(!validateCommand({"cells.conditionalFormat", {{"range", "B2:B20"}, {"rule", "between"}, {"value", "1"}}}).ok);
        QVERIFY(!validateCommand({"cells.sort", {}}).ok);
        QVERIFY(validateCommand({"cells.sort", {{"keys", "A:asc,C:desc"}}}).ok);
        QVERIFY(!validateCommand({"cells.sort", {{"keys", "A:wrong"}}}).ok);
        for (const auto& text : {"冻结首行", "冻结前 2 行 1 列", "取消冻结", "把 B2:B20 大于 100 的标红", "给 C2:C10 加上色阶", "给 D2:D15 加数据条", "先按 A 列升序再按 C 列降序排序"}) {
            const auto command = directSheetCommand(text);
            QVERIFY2(command && validateCommand(*command).ok, text);
        }
    }
    void wordLayoutCommands()
    {
        const QList<QPair<AssistantCommand, QString>> cases{
            {{"page.setup", {{"paperSize", "B5"}, {"orientation", "landscape"}, {"marginTopCm", 0.5},
                             {"marginBottomCm", 10}, {"marginLeftCm", 2}, {"marginRightCm", 2}, {"columns", 3},
                             {"columnSpacingCm", 0.2}, {"watermark", "none"}}}, "清除水印"},
            {{"document.headerFooter", {{"headerText", "年度报告"}, {"footerText", "报告"}, {"pageNumbers", true},
                                         {"differentFirstPage", false}, {"alignment", "center"}}}, "添加自动页码"},
            {{"document.insertBreak", {{"kind", "section"}, {"position", "afterParagraph"}, {"paragraph", 1}}}, "第 1 段后插入分节符"},
            {{"document.insertToc", {}}, "文档开头插入 3 级自动目录"},
            {{"document.insertToc", {{"levels", 6}, {"position", "cursor"}, {"title", "目录"}}}, "光标处插入 6 级"},
            {{"document.insertRule", {}}, "1 磅，#CBD5E1"},
            {{"document.insertRule", {{"color", "#010203"}, {"widthPt", 0.5}, {"position", "end"}}}, "文末插入水平分割线"},
            {{"format.paragraphs", {{"paragraphs", "1-2"}, {"shading", "#AABBCC"}, {"borderTop", true}, {"borderBottom", false},
                                    {"borderLeft", false}, {"borderRight", true}, {"borderWidthPt", 0.75}, {"borderColor", "#001122"},
                                    {"leftIndentChars", 1}, {"rightIndentChars", 20}, {"hangingIndentChars", 2},
                                    {"letterSpacingPt", -2}, {"listType", "numbered"}, {"lineHeight", 1.5}}}, "悬挂缩进 2 字符"},
            {{"format.paragraphs", {{"paragraphs", "all"}, {"borderBottom", false}}}, "去掉下边框"},
            {{"format.paragraphs", {{"paragraphs", "2"}, {"listType", "none"}}}, "取消列表"},
            {{"table.style", {{"preset", "threeLine"}, {"columnWidths", "20,30,50"}}}, "第 1 张表格：学术三线表"},
            {{"table.style", {{"preset", "zebra"}, {"table", 2}, {"headerFill", "none"}, {"stripeFill", "#C0C0C0"},
                              {"columnWidths", QJsonArray{"20","30","50"}}}}, "20%、30%、50%"}
        };
        for (const auto& [cmd, preview] : cases) {
            const auto* spec = externalCommand(cmd.name);
            QVERIFY(spec && spec->target == CommandTarget::Editor && spec->changesDocument && spec->needsDocument);
            QVERIFY(commandFitsDocument(*spec, "text"));
            QVERIFY(!commandFitsDocument(*spec, "spreadsheet") && !commandFitsDocument(*spec, "presentation"));
            const auto check = validateCommand({cmd.name, cmd.arguments, CommandSource::External});
            QVERIFY2(check.ok, qPrintable(check.message));
            QVERIFY2(describeCommand(cmd).contains(preview), qPrintable(describeCommand(cmd)));
            auto bad = cmd;
            bad.arguments["unknown"] = true;
            QVERIFY(!validateCommand(bad).ok);
        }
        const QList<AssistantCommand> invalid{
            {"page.setup", {}}, {"page.setup", {{"paperSize", "A5"}}}, {"page.setup", {{"orientation", "vertical"}}},
            {"page.setup", {{"columns", 4}}}, {"page.setup", {{"marginLeftCm", 0.49}}}, {"page.setup", {{"columnSpacingCm", 5.1}}},
            {"document.headerFooter", {{"pageNumbers", 1}}}, {"document.headerFooter", {{"alignment", "justify"}}},
            {"document.insertBreak", {}}, {"document.insertBreak", {{"kind", "page"}, {"position", "afterParagraph"}}},
            {"document.insertToc", {{"levels", 7}}}, {"document.insertToc", {{"position", "end"}}},
            {"document.insertRule", {{"widthPt", 0.49}}}, {"document.insertRule", {{"color", "none"}}},
            {"document.insertRule", {{"position", "afterParagraph"}, {"paragraph", 0}}},
            {"format.paragraphs", {{"paragraphs", "1"}, {"borderTop", "thin"}}},
            {"format.paragraphs", {{"paragraphs", "1"}, {"letterSpacingPt", -2.1}}},
            {"format.paragraphs", {{"paragraphs", "1"}, {"listType", "decimal"}}},
            {"format.paragraphs", {{"paragraphs", "1"}, {"hangingIndentChars", 21}}},
            {"table.style", {{"table", 0}, {"preset", "grid"}}}, {"table.style", {{"preset", "unknown"}}},
            {"table.style", {{"columnWidths", "20,30,49"}}}, {"table.style", {{"columnWidths", "0,100"}}},
            {"table.style", {{"columnWidths", QJsonArray{"40","60",""}}}}, {"table.style", {{"columnWidths", "100,NaN"}}}
        };
        for (const auto& cmd : invalid) QVERIFY2(!validateCommand(cmd).ok, qPrintable(cmd.name));
    }

    void compoundWordWishPlansOnlyVerifiedTargets()
    {
        const QString request = "帮我把这篇文档弄好看点，加目录、页眉写‘年度报告’、加页码，再把表格做成三线表";
        const QString text = "年度报告";
        QJsonObject outline{{"blocks", QJsonArray{QJsonObject{{"id", "P1"}, {"text", text}}}}, {"tables", 1}};
        QVERIFY(compoundWordWish(request));
        const auto plan = planWordWish(request, text, outline);
        QVERIFY(plan);
        QStringList commands;
        for (const auto& edit : plan->edits) {
            QVERIFY2(validateCommand(edit.command).ok, qPrintable(edit.command.name));
            commands << edit.command.name;
        }
        QCOMPARE(commands, (QStringList{"format.paragraphs", "document.headerFooter", "table.style", "document.insertToc"}));
        QCOMPARE(plan->edits[0].command.arguments["paragraphs"].toString(), "1");
        QCOMPARE(plan->edits[1].command.arguments["headerText"].toString(), text);
        QVERIFY(plan->edits[1].command.arguments["pageNumbers"].toBool());
        QCOMPARE(plan->edits[2].command.arguments["table"].toInt(), 1);
        QCOMPARE(plan->edits[2].command.arguments["preset"].toString(), "threeLine");
        QCOMPARE(plan->edits[3].command.arguments["position"].toString(), "start");

        outline["tables"] = 0;
        const auto empty = planWordWish(request, text, outline);
        QVERIFY(empty);
        QVERIFY(empty->notes.contains("当前文档无表格，已跳过三线表"));
        QCOMPARE(empty->edits.size(), 3);
        for (const auto& edit : empty->edits) QVERIFY(edit.command.name != "table.style");
        outline["truncated"] = true;
        const auto partial = planWordWish(request, text, outline);
        QVERIFY(partial);
        QVERIFY(partial->notes.contains("未能确认目标表格，已跳过三线表"));
        QVERIFY(!partial->notes.join(' ').contains("无表格"));
        for (const auto& edit : partial->edits) QVERIFY(edit.command.name != "table.style");
        QVERIFY(!planWordWish(request, {}, outline));
        for (const QString& other : QStringList{"帮我起草一份带目录和页码的年度报告", "怎么给文档加目录和页码？",
                                                "目录和页码有什么区别？", "不要加目录和页码", "加目录"}) {
            QVERIFY2(!compoundWordWish(other), qPrintable(other));
            QVERIFY(!planWordWish(other, text, outline));
        }
    }

    void directWordLayout()
    {
        for (const auto& word : {"分成两栏", "双栏", "三栏", "横向 A4", "页边距 2 厘米", "加机密水印", "去掉水印",
                                  "加上页眉‘年度报告’和自动页码", "插入目录", "插入分节符", "插入分页符", "插入分栏符",
                                  "插入分割线", "把表格做成斑马纹", "把第一张表格改成学术三线表", "第一段加项目符号",
                                  "全文设为编号列表", "第一段去掉底纹", "全文加段落边框"}) {
            QVERIFY2(!unsupportedDocumentLayout(word), word);
            auto cmd = directWordLayoutCommand(word);
            QVERIFY2(cmd && validateCommand(*cmd).ok, word);
        }
        QVERIFY(!directWordLayoutCommand("怎么插入目录？"));
        QVERIFY(!directWordLayoutCommand("不要分成两栏"));
        QVERIFY(!directWordLayoutCommand("写一篇关于水印的文章"));
        QVERIFY(layoutGuidance("在双栏页面插入尾注").isEmpty());
        QVERIFY(!layoutGuidance("在双栏页面插入尾注").contains("布局"));
    }

    void freezeCommandSchema()
    {
        const auto* spec = findCommand(QStringLiteral("sheet.freeze"));
        QVERIFY(spec);
        QVERIFY(commandFitsDocument(*spec, QStringLiteral("spreadsheet")));
        QVERIFY(!commandFitsDocument(*spec, QStringLiteral("text")));
        const AssistantCommand valid{QStringLiteral("sheet.freeze"), {{"rows", 1}, {"columns", 2}}};
        QVERIFY(validateCommand(valid).ok);
        QVERIFY(describeCommand(valid).contains(QStringLiteral("前 1 行")));
        QVERIFY(!validateCommand({QStringLiteral("sheet.freeze"), {{"rows", -1}}}).ok);
        QVERIFY(!validateCommand({QStringLiteral("sheet.freeze"), {{"columns", 16384}}}).ok);
        QVERIFY(validateCommand({QStringLiteral("sheet.freeze"), {{"unfreeze", true}}}).ok);
        const AssistantCommand stringCounts{QStringLiteral("sheet.freeze"), {{"rows", "2"}, {"columns", "3"}}};
        QVERIFY(validateCommand(stringCounts).ok);
        QVERIFY(describeCommand(stringCounts).contains(QStringLiteral("前 2 行、前 3 列")));
        QCOMPARE(describeCommand({QStringLiteral("sheet.freeze"), {}}), QStringLiteral("取消冻结窗格。"));
    }
    void nativeSheetControls()
    {
        const AssistantCommand freeze{"sheet.freeze", {{"sheet", "明细"}, {"rows", 3}, {"cols", 1}}};
        QVERIFY(validateCommand(freeze).ok);
        QVERIFY(describeCommand(freeze).contains("前 3 行、前 1 列"));
        QVERIFY(validateCommand({"sheet.freeze", {{"cols", 0}}}).ok);
        QVERIFY(!validateCommand({"sheet.freeze", {{"cols", 16384}}}).ok);
        QVERIFY(!validateCommand({"sheet.freeze", {{"cols", 2}, {"columns", 1}}}).ok);
        const auto* spec = findCommand("cells.validate");
        QVERIFY(spec && spec->changesDocument && commandFitsDocument(*spec, "spreadsheet"));
        QVERIFY(!commandFitsDocument(*spec, "text"));
        QJsonObject options{{"sheet", "明细"}, {"range", "G4:G15"}, {"list", QJsonArray{"已上线", "开发中", "排期中"}}};
        QVERIFY(validateCommand({"cells.validate", options}).ok);
        QVERIFY(describeCommand({"cells.validate", options}).contains("开发中"));
        for (const auto& area : {"G0", "XFE1", "A1048577", "G4:G15,H2"}) {
            options["range"] = area;
            QVERIFY(!validateCommand({"cells.validate", options}).ok);
        }
        options["range"] = "G4:G15";
        for (const auto& list : {QJsonArray{}, QJsonArray{" "}, QJsonArray{false}, QJsonArray{1}, QJsonArray{"=A1"},
                                 QJsonArray{"已上线,开发中"}, QJsonArray{"已上线\n开发中"}, QJsonArray{QString(255, 'a'), "b"}}) {
            options["list"] = list;
            QVERIFY(!validateCommand({"cells.validate", options}).ok);
        }
        QVERIFY(validateCommand({"cells.filter", {{"range", "A3:G15"}}}).ok);
        QVERIFY(!validateCommand({"cells.filter", {{"range", "A3:G15"}, {"top", 1}}}).ok);
        QVERIFY(validateCommand({"cells.format", {{"range", "A1"}, {"gridlines", false}}}).ok);
        QVERIFY(validateCommand({"chart.add", {{"range", "A1:B8"}, {"style", "linear-stripe"}}}).ok);
        QVERIFY(!validateCommand({"chart.add", {{"range", "A1:B8"}, {"style", "unknown"}}}).ok);
        const auto& pack = *findStylePack("linear-stripe");
        QVERIFY(!planSheetWish("创建三表联动看板，含销售明细表和柱状图", {}, pack));
        const auto tracker = planBlankSheetWish("建个项目进度追踪表");
        QVERIFY(tracker);
        QMap<QString, QString> controls;
        for (const auto& step : tracker->edits)
            controls[step.command.name] = step.command.arguments["range"].toString();
        QCOMPARE(controls["cells.filter"], "A5:H13");
        QCOMPARE(controls["cells.validate"], "G6:G13");
    }

    void sheetPositionAndBudgetWarnings()
    {
        const QJsonObject read{{"used", "A1:B4"}, {"rows", QJsonArray{
            QJsonArray{"经营定位", "预算状态"}, QJsonArray{"核心利润款", "预警需排查"},
            QJsonArray{"补货预警", "预警需纠偏"}, QJsonArray{"区域经销", "预警需排查、预警需纠偏"}}}};
        QHash<QString, QJsonObject> formats;
        for (const auto& step : defaultSheetStyle(read, documentStyle(*findStylePack("exec-consulting")))) {
            const auto& args = step.command.arguments;
            if (step.command.name == "cells.format") formats.insert(args["range"].toString(), args);
        }
        QCOMPARE(formats["A2"]["fill"].toString(), "#E6F4EA");
        QCOMPARE(formats["A2"]["color"].toString(), "#137333");
        for (const auto* cell : {"A3", "B2", "B3"}) {
            QCOMPARE(formats[cell]["fill"].toString(), "#FCE8E6");
            QCOMPARE(formats[cell]["color"].toString(), "#B84A39");
            QVERIFY(formats[cell]["bold"].toBool());
            QCOMPARE(formats[cell]["align"].toString(), "center");
        }
        QVERIFY(!formats.contains("A4") && !formats.contains("B4"));
    }

    void sheetStatusAndHorizontalRules()
    {
        const QJsonObject read{{"used", "A1:E7"}, {"rows", QJsonArray{
            QJsonArray{"经营总览"}, QJsonArray{"单位：元"}, QJsonArray{"名称", "当前状态", "动态评级", "评估结论", "金额"},
            QJsonArray{"", "已上线", "核心利润款", "超额达成"}, QJsonArray{"", "开发中", "补货预警", "基本达标"},
            QJsonArray{"已上线", "排期中", "补货预警", "未达预期"}, QJsonArray{"合计", "已完成"}}}};
        for (const auto& pack : builtinStylePacks()) {
            const auto plan = defaultSheetStyle(read, documentStyle(pack));
            QHash<QString, QJsonObject> formats;
            bool hidden = false, landscape = false;
            for (const auto& step : plan) {
                const auto& a = step.command.arguments;
                QVERIFY2(validateCommand(step.command).ok, qPrintable(step.place));
                if (step.command.name == "sheet.view") hidden = !a["gridlines"].toBool(true);
                if (step.command.name == "sheet.printFit") landscape = a["landscape"].toBool() && a["pagesWide"].toInt() == 1;
                if (step.command.name != "cells.format") continue;
                QVERIFY(!a["borders"].toBool() && !a.contains("borderInsideV") && !a.contains("borderLeft") && !a.contains("borderRight"));
                formats.insert(a["range"].toString(), a);
            }
            QVERIFY(hidden && landscape);
            QCOMPARE(formats["A3:E7"]["font"].toString(), "Microsoft YaHei");
            QCOMPARE(formats["A3:E7"]["borderInsideH"].toString(), "thin");
            QCOMPARE(formats["A3:E3"]["borderTop"].toString(), "medium");
            QCOMPARE(formats["A3:E3"]["borderBottom"].toString(), "thin");
            QCOMPARE(formats["A7:E7"]["borderTop"].toString(), "thin");
            if (pack.id == "exec-consulting") QCOMPARE(formats["A7:E7"]["borderBottom"].toString(), "double");
            if (pack.id == "keynote-swiss" || pack.id == "exec-consulting")
                QCOMPARE(formats["A1:E1"]["borderBottom"].toString(), "thin");
            else QCOMPARE(formats["A1:E1"]["color"].toString(), "#FFFFFF");
            QCOMPARE(formats["A2:E2"]["fill"].toString(), "#F1F5F9");
            QCOMPARE(formats["B4"]["fill"].toString(), "#E6F4EA");
            QCOMPARE(formats["D4"]["color"].toString(), "#137333");
            QCOMPARE(formats["B5"]["fill"].toString(), "#FEF7E0");
            QCOMPARE(formats["D5"]["color"].toString(), "#9A6700");
            QCOMPARE(formats["C5:C6"]["fill"].toString(), "#FCE8E6");
            QCOMPARE(formats["D6"]["color"].toString(), "#B84A39");
            QCOMPARE(formats["B6"]["fill"].toString(), "#E8F0FE");
            QCOMPARE(formats["B6"]["color"].toString(), "#1967D2");
            QVERIFY(formats["B6"]["bold"].toBool() && !formats.contains("B7") && !formats.contains("A6"));
        }
    }

    void sessionMemoryAndTaskContext()
    {
        LocalAssistant ai;
        ai.rememberConstraints("我是汽修专业中职生，文风务实简洁，全文宋体小四、首行缩进2字符，不要口语，受众是老师");
        for (int i = 0; i < 20; ++i) ai.recordExchange(QString("轮次%1").arg(i), "确认");
        ai.recordAction("套用风格", "学院酒红");
        QVERIFY(ai.conversation().size() <= 16);
        const auto context = ai.taskContext();
        QVERIFY(!context.contains("轮次12") && context.contains("轮次15"));
        for (const auto id : {"write","rework","polish","expand","shorten","formal","summary","todos","table","slideDeck"}) {
            const auto prompt = taskMessages(*findTask(id), {}, context).first().toObject()["content"].toString();
            for (auto word : {"汽修","务实简洁","首行缩进","不要口语","受众是老师","学院酒红"}) QVERIFY2(prompt.contains(word), id);
        }
        for (const auto id : {"proofread","tableProofread","styleChoice"})
            QCOMPARE(taskMessages(*findTask(id), {}, context), taskMessages(*findTask(id), {}));
        QTemporaryDir dir;
        ConversationStore store(dir.path());
        auto c = ConversationStore::create({}, {});
        c.modelHistory = ai.conversation();
        c.sessionConstraints = ai.sessionConstraints();
        c.sessionFocus = {5, "正文", "steady-blue", 2, "paragraph", "key", {}};
        QVERIFY(store.save(c));
        const auto loaded = store.load(c.id);
        QVERIFY(loaded);
        ai.setConversation({});
        QVERIFY(ai.sessionConstraints().isEmpty() && !ai.focus().lastParagraph);
        ai.setConversation(loaded->modelHistory, loaded->sessionConstraints, loaded->sessionFocus);
        QCOMPARE(ai.taskContext(), context);
        QCOMPARE(ai.focus().lastParagraph, 5);
        QCOMPARE(ai.focus().lastDraftText, "正文");
        QCOMPARE(ai.focus().lastStyleId, "steady-blue");
        QCOMPARE(ai.focus().lastTable, 2);
        QCOMPARE(ai.focus().lastActionKind, "paragraph");
    }

    void followupsDiagnosticsAndReviewScope()
    {
        for (auto request : {"还是太啰嗦，再短一点但保留实训内容","再正式一点","保留刚才的例子再改","换一种写法"})
            QVERIFY(followupRewrite(request));
        QVERIFY(!followupRewrite("润色第二段"));
        for (auto request : {"换个稳重点的风格","这个风格太艳了，换一个"}) QVERIFY(followupStyle(request));
        for (auto request : {"在最后补一段未来规划结尾","接着写第三部分","加个引言"})
            QCOMPARE(classifyRequest(request, false), RequestKind::Write);
        for (auto request : {"写个总结","写个报告","帮我做个方案","写篇发言稿","写个工作总结"})
            QVERIFY(!draftGenre(request).isEmpty() && blankFramework(draftGenre(request)).contains("【】"));
        QVERIFY(draftGenre("写个汽修实习报告").isEmpty());
        for (auto request : {"帮我改改","优化一下","感觉不太行，弄好一点","帮我看看有什么问题","帮我把把关"})
            QVERIFY(vagueEdit(request));
        QVERIFY(!vagueEdit("优化样式"));
        const QJsonObject outline{{"blocks", QJsonArray{
            QJsonObject{{"id","P1"},{"text","实训记录"},{"style","Heading 1"},{"font","宋体"},{"spacing",QJsonArray{0,0}}},
            QJsonObject{{"id","P2"},{"text","再接再励"},{"length",301},{"font","黑体"},{"spacing",QJsonArray{0,0}}}}}};
        const auto report = diagnoseDocument("再接再励,再接再励", outline, false);
        QCOMPARE(report.safeCount, 3);
        QVERIFY(report.description.contains("固定错字 2 处，标点 1 处"));
        QVERIFY(report.description.contains("间距统一，字体不统一"));
        QVERIFY(report.description.contains("300 字符的段落 1 个"));
        QCOMPARE(diagnoseDocument("再接再励", {}, true).safeCount, 0);
        QCOMPARE(diagnoseDocument("再接再励 和 https://再接再励", {}, false).safeCount, 0);
        const auto excerpt = draftContext("开头" + QString("文").repeated(3000) + "结尾", outline);
        QVERIFY(excerpt.contains("实训记录") && excerpt.contains("开头") && excerpt.contains("结尾") && excerpt.size() < 1800);
        TaskInput continuation{{}, "在最后补一段未来规划结尾", {}};
        continuation.documentExcerpt = "前面内容。\n未来我会继续学习汽车检测技术。";
        QVERIFY(repeatsDocument(continuation, "未来我会继续学习汽车检测技术。"));
        QVERIFY(!repeatsDocument(continuation, "下一步计划把检测的记录进行分类。"));
        continuation.insist = true;
        QVERIFY(taskMessages(*findTask("write"), continuation).last().toObject()["content"].toString().contains("重新组织措辞"));
        QVERIFY(reviewAssistantReply("整体不错，建议丰富论据。", "实训记录"));
        QVERIFY(!reviewAssistantReply("第1段整体不错。", "实训记录"));
        QVERIFY(!reviewAssistantReply("“实训记录”整体不错。", "实训记录"));
        QVERIFY(!reviewAssistantReply("是的。", "实训记录"));
        QVERIFY(!reviewAssistantReply("整体不错。", {}));
        QVERIFY(!reviewRequest("文档字数是多少？"));
    }

    void reviewRetriesOnlyOnceWithoutPollutingHistory()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model("fake-qwen3:test", 1.2, "qwen3", {"completion","tools"})});
        fake.chats = {FakeOllama::chat({"整体不错。"}), FakeOllama::chat({"建议丰富论据。"}), FakeOllama::chat({"整体不错。"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        LocalAssistant ai;
        ai.refresh();
        QTRY_COMPARE(ai.state(), LocalAiState::Ready);
        QSignalSpy reply(&ai, &LocalAssistant::replyFinished);
        QVERIFY(ai.ask("请审阅", "<<<\n实训记录\n>>>"));
        QTRY_COMPARE(reply.size(), 1);
        QCOMPARE(fake.chatRequests().size(), 2);
        QVERIFY(fake.chatRequests().last()["messages"].toArray().first().toObject()["content"].toString().contains("重新审阅"));
        QVERIFY(!reply.first().last().toBool());
        QVERIFY(!ai.taskContext().contains("丰富论据"));
        QVERIFY(ai.ask("文档中有什么词？", "<<<\n实训记录\n>>>"));
        QTRY_COMPARE(reply.size(), 2);
        QCOMPARE(fake.chatRequests().size(), 3);
        QVERIFY(reply.last().last().toBool());
    }

    void guardAndSampling()
    {
        const QString wrong = "请再接再励,一如继往支持按装。";
        QElapsedTimer timer;
        timer.start();
        QCOMPARE(chineseGuard(wrong).size(),4);
        qInfo() << "guard cold ns" << timer.nsecsElapsed();
        timer.restart();
        for (int i=0;i<1000;++i) chineseGuard(wrong);
        qInfo() << "guard mean ns" << timer.nsecsElapsed()/1000;
        QCOMPARE(cleanChinese(wrong),"请再接再厉，一如既往支持安装。");
        QCOMPARE(mergedCorrections(wrong, {{"再接再励","再接再厉",""},{"支持按装","支持安装",""},{"再励","再厉",""}}).size(),4);
        for (QString word : QString("按装 再接再励 一如继往 迫不急待 办公用平 报消 部暑 因该 以经 园满 确任 完膳 准却 磨擦 安徘 进行的了 设配 支特 宣专").split(' '))
            QVERIFY2(cleanChinese(word)!=word,qPrintable(word));
        QCOMPARE(chineseGuard("提交了了材料和新的的文件").size(),2);
        for (auto s : {"张三、李四和王小明。姓名：李园满","AB-按装-3 Qwen3-4B-Q4_K_M",
            "https://example.com/再接再励?a=中,文  按装@example.cn","请核对截止日期、截至今日的进度。做得好。",
            "明确任务，以经济发展为目标。因该公司未完成建设配套工作，按装订顺序调整。",
            "为了了解任务目的的变化，听了说明。不了了之。","程序代码 `按装`"})
            QVERIFY2(chineseGuard(QString::fromUtf8(s)).isEmpty(),s);
    }

    void fineTunedQwenTaskSampling()
    {
        ChatOptions options;
        tuneTask(options, TaskOutput::Corrections, AiBackend::Builtin, QStringLiteral("openoffice-qwen3-1.7b"));
        QCOMPARE(options.think, QStringLiteral("false"));
        for (const QString& model : {QStringLiteral("openoffice-qwen3-1.7b"),
                                     QStringLiteral("openoffice-qwen3-4b"),
                                     QStringLiteral("openoffice-qwen3-8b")}) {
            options = {};
            tuneTask(options, TaskOutput::Corrections, AiBackend::Builtin, model);
            QCOMPARE(options.think, QStringLiteral("false"));
            QCOMPARE(options.temperature, 0.0);
        }

        for (const QString& model : {QStringLiteral("openoffice-qwen3-1.7b")}) {
            for (const TaskOutput output : {TaskOutput::Rewrite, TaskOutput::Markdown}) {
                options = {};
                tuneTask(options, output, AiBackend::Builtin, model);
                QCOMPARE(options.temperature, 0.20);
                QCOMPARE(options.repeatPenalty, 1.06);
            }
        }

        options = {};
        tuneTask(options, TaskOutput::Rewrite, AiBackend::Builtin, QStringLiteral("openoffice-qwen3-4b"));
        QCOMPARE(options.temperature, 0.25);
        const auto cloud = EngineClient::cloudRequestBody("qwen", {}, options);
        QVERIFY(!cloud.contains("repeat_penalty") && !cloud.contains("chat_template_kwargs"));
    }

    void flagshipPacksAndPalettes()
    {
        const QStringList ids{"keynote-swiss", "linear-stripe", "exec-consulting", "oriental-paper"};
        QCOMPARE(slideStyleIds().mid(0, 4), ids);
        const QStringList covers{"keynote", "linear", "split", "frame"};
        const QStringList backgrounds{"#0B1322", "#0D1017", "#FFFFFF", "#F6F2EA"};
        const QStringList headers{"tint", "solid", "line", "tint"};
        const QList<double> hues{221, 239, 220, 155}, chromas{.65, .62, .35, .25};
        for (int i = 0; i < 4; ++i) {
            const auto& pack = builtinStylePacks().at(i);
            QCOMPARE(pack.id, ids[i]);
            QCOMPARE(pack.hue, hues[i]);
            QCOMPARE(pack.chroma, chromas[i]);
            QCOMPARE(pack.headingRule, i != 1);
            QCOMPARE(pack.banded, i == 3);
            QCOMPARE(pack.tableHeader, headers[i]);
            QCOMPARE(pack.titleAlign, "left");
            QCOMPARE(pack.headingFont, i == 3 ? "STZhongsong" : "Microsoft YaHei");
            const auto v = slideStyleFor(pack);
            QCOMPARE(v.canvas, backgrounds[i]);
            QCOMPARE(v.dark, i < 2);
            QCOMPARE(v.coverStyle, covers[i]);
            QCOMPARE(v.toJson(), slideStyleFor(slidePaletteId(pack.id)).toJson());
            for (const auto key : {"pillBg", "pillText", "bodyInk", "highlight"})
                QCOMPARE(v.toJson()[key].toString().size(), 7);
            QVERIFY(contrastRatio(v.pillText, v.pillBg) >= 4.5);
            QVERIFY(contrastRatio(v.bodyInk, v.cardBg) >= 4.5);
        }
        QCOMPARE(slideStyleFor("dark-keynote").toJson(), slideStyleFor(ids[0]).toJson());
        QCOMPARE(slideStyleFor("mckinsey-exec").toJson(), slideStyleFor(ids[2]).toJson());
    }

    void flagshipKeywordRouting()
    {
        for (auto key : {"深海蓝", "深邃", "暗色", "发布会", "KEYNOTE"}) QCOMPARE(namedSlideStyle(key), "keynote-swiss");
        for (auto key : {"Linear", "vercel", "Stripe", "极客", "开发者发布会"}) QCOMPARE(namedSlideStyle(key), "linear-stripe");
        QVERIFY(namedSlideStyle("不要暗色").isEmpty());
        QCOMPARE(namedSlideStyle("不要用 Linear，换成宋韵"), "oriental-paper");
        for (auto key : {"投行", "咨询", "麦肯锡", "高管", "董事会", "白底极简"}) QCOMPARE(namedSlideStyle(key), "exec-consulting");
        for (auto key : {"东方", "宋韵", "宣纸", "暖纸", "国风", "策展", "美术馆", "书院"}) QCOMPARE(namedSlideStyle(key), "oriental-paper");
        for (const auto& id : slideStyleIds()) QCOMPARE(namedSlideStyle(id), id);
    }

    void slidesPreserveGroundedMetricsAndTechnicalContent()
    {
        const auto page = QJsonObject{{"layout", "bullets"}, {"title", "核心总结"}, {"points", QJsonArray{"按流量逐步上线"}}};
        QCOMPARE(groundedSlide(page, "做一套技术分享 PPT，讲上线总结和核心总结")["points"], page["points"]);
        QVERIFY(groundedSlide(page, "做一套年度总结 PPT")["points"] != page["points"]);
        const auto plan = parseSlideDeckPlan(R"({"slides":[{"layout":"metrics","title":"经营指标","cards":[
            {"value":"￥860万"},{"value":"+11 %"},{"value":"6.5%"},{"value":"61.2%"}]}]})",
            "linear-stripe", "860 万、11%、6.5%、61.2%");
        QCOMPARE(plan.size(), 3);
        const auto a = plan[1].command.arguments;
        QCOMPARE(a["layout"].toString(), "metrics");
        const auto cards = a["cards"].toArray();
        QCOMPARE(cards.size(), 4);
        QCOMPARE(cards[0].toObject()["value"].toString(), "￥860万");
        QCOMPARE(cards[1].toObject()["value"].toString(), "+11 %");
        QCOMPARE(cards[2].toObject()["value"].toString(), "6.5%");
        QCOMPARE(cards[3].toObject()["value"].toString(), "61.2%");
        const auto signedPlan = parseSlideDeckPlan(R"({"slides":[{"layout":"metrics","title":"金额","cards":[
            {"value":"-¥860.50万"},{"value":"11%","label":"核验"}]}]})", "keynote-swiss", "金额 -￥860.50 万，111%");
        QCOMPARE(signedPlan.size(), 3);
        const auto values = signedPlan[1].command.arguments["cards"].toArray();
        QCOMPARE(values.size(), 2);
        QCOMPARE(values.first().toObject()["value"].toString(), "-¥860.50万");
        QVERIFY(!values.last().toObject().contains("value"));
        const auto negative = groundedSlide({{"layout", "metrics"}, {"cards", QJsonArray{QJsonObject{{"value", "6.5%"}}}}}, "-6.5 %");
        QCOMPARE(negative["cards"].toArray().first().toObject()["value"].toString(), "-6.5%");
    }

    void slidesRecoverSubtitleAndClosingPoints()
    {
        const QString line = "先核对原始资料，再核对统计口径，确认引用范围之后重新计算并核验最终结论。";
        QVERIFY(line.size() * 3 > 100 && line.size() <= 44);
        const auto plan = parseSlideDeckPlan(QString(R"({"slides":[
            {"layout":"agenda","title":"目录","subtitle":"输入；计算。结论。"},
            {"layout":"bullets","title":"计算","points":[],"subtitle":"核对数据;复查公式。"},
            {"layout":"summary","title":"结论","points":["%1","%1","%1"]}]})").arg(line),
            "exec-consulting", "做技术分享 PPT，核心总结");
        QCOMPARE(plan.size(), 4);
        QCOMPARE(plan[1].command.arguments["points"].toArray(), (QJsonArray{"输入", "计算", "结论"}));
        QVERIFY(!plan[1].command.arguments.contains("subtitle"));
        QCOMPARE(plan[2].command.arguments["points"].toArray(), (QJsonArray{"核对数据", "复查公式"}));
        QCOMPARE(plan.last().command.arguments["points"].toArray(), (QJsonArray{line, line, line}));
    }

    void flagshipLayoutContracts()
    {
        QJsonObject card{{"title", "阶段"}, {"tag", "选品"}, {"detail", QString(48, QChar(0x8336))}};
        QJsonObject page{{"layout", "bento"}, {"title", "策展"}, {"subtitle", "宋韵茶器"}, {"cards", QJsonArray{card, card, card, card}}};
        QVERIFY(validateCommand({"slide.add", page}).ok);
        page["layout"] = "metrics";
        QVERIFY(!validateCommand({"slide.add", page}).ok);
        page["layout"] = "bento";
        card["tag"] = "超过八个字的胶囊标签";
        page["cards"] = QJsonArray{card, card};
        QVERIFY(!validateCommand({"slide.add", page}).ok);
        page.remove("cards");
        page["points"] = QJsonArray{"器物", "空间"};
        QVERIFY(validateCommand({"slide.add", page}).ok);
        page["layout"] = "summary";
        QVERIFY(validateCommand({"slide.add", page}).ok);
        page["layout"] = "diagram";
        QVERIFY(!validateCommand({"slide.add", page}).ok);
        card.remove("tag");
        page["steps"] = QJsonArray{card, card, card};
        QVERIFY(validateCommand({"slide.add", page}).ok);
    }

    void flagshipDeckRoundTrip()
    {
        const auto plan = parseSlideDeckPlan(R"({"slides":[
          {"layout":"bento","title":"空间动线","subtitle":"走进展厅","cards":[
           {"title":"序厅","tag":"入静","detail":"以半透亚麻垂幔与浅水石庭过滤外界喧嚣，引导访客放缓步速并完成净手净心仪式。"},
           {"label":"正厅"},{"title":"茶席"},{"title":"尾厅","tag":"99%"}]},
          {"layout":"diagram","title":"策展流程","points":["器物：观器"],"steps":[{"title":"入静"},{"title":"观器"},{"title":"品茗"}]},
          {"layout":"summary","title":"结论","points":["器物：回归使用","空间：留白"]}]})",
          "oriental-paper", "制作宋韵茶器策展演示", true);
        QCOMPARE(plan.size(), 4);
        const auto grid = plan.at(1).command.arguments;
        QCOMPARE(grid["subtitle"].toString(), "走进展厅");
        QCOMPARE(grid["cards"].toArray().size(), 4);
        QVERIFY(grid["cards"].toArray().first().toObject()["detail"].toString().endsWith("仪式。"));
        QVERIFY(!QJsonDocument(grid).toJson().contains("99%"));
        QCOMPARE(plan.at(2).command.arguments["steps"].toArray().size(), 3);
        QCOMPARE(plan.at(2).command.arguments["points"].toArray().size(), 1);
        QCOMPARE(plan.last().command.arguments["layout"].toString(), "summary");
        QCOMPARE(plan.last().command.arguments["points"].toArray().size(), 2);
    }

    void slideLayoutFallbackKeepsGrounding()
    {
        const auto plan = parseSlideDeckPlan(R"({"slides":[
          {"layout":"diagram","title":"器物","points":["光影呼吸：引入北向漫射天光"],"steps":[{"title":"入静"}]},
          {"layout":"metrics","title":"展品","cards":[{"label":"选品","value":"99%"}]},
          {"layout":"summary","title":"结论","points":["器物克制：呈现胎釉肌理","光影呼吸：引入北向漫射天光"]}]})",
          "linear-stripe", "制作一份宋韵茶器科普演示");
        QCOMPARE(plan.size(), 4);
        QCOMPARE(plan[1].command.arguments["layout"].toString(), "bullets");
        QCOMPARE(plan[1].command.arguments["points"].toArray().first().toString(), "光影呼吸：引入北向漫射天光");
        QVERIFY(plan[2].command.arguments["layout"] != "metrics");
        QVERIFY(!QJsonDocument(plan[2].command.arguments).toJson().contains("99%"));
        QCOMPARE(plan.last().command.arguments["layout"].toString(), "summary");
    }

    void alternatingPresentationLayouts()
    {
        const auto plan = parseSlideDeckPlan(R"({"slides":[
          {"layout":"bullets","title":"空间","points":["观器","品茗"]},
          {"layout":"bullets","title":"展厅","points":["序厅","正厅"]},
          {"layout":"timeline","title":"选品","steps":[{"title":"入静"},{"title":"观器"},{"title":"品茗"}]},
          {"layout":"timeline","title":"导览","steps":[{"title":"入静"},{"title":"观器"},{"title":"品茗"}]},
          {"layout":"ending","title":"回顾","points":["观器","品茗"]}]})",
          "keynote-swiss", "制作茶器展览演示");
        QCOMPARE(plan.size(), 6);
        QCOMPARE(plan[2].command.arguments["layout"].toString(), "bento");
        QCOMPARE(plan[4].command.arguments["layout"].toString(), "diagram");
        QCOMPARE(plan[5].command.arguments["points"].toArray().size(), 2);
        for (int i = 1; i < plan.size(); ++i)
            QVERIFY(plan.at(i-1).command.arguments["layout"] != plan.at(i).command.arguments["layout"]);
    }

    void presentationMastersAndLayouts()
    {
        QCOMPARE(slideStyleIds().size(), 21);
        const auto dark = slideStyleFor("dark-keynote");
        QVERIFY(dark.dark);
        QCOMPARE(dark.canvas, "#0B1322");
        QCOMPARE(dark.cardBg, "#161E2E");
        QCOMPARE(dark.cardElevated, "#1F2A3E");
        QCOMPARE(dark.chartGrid, "#233045");
        QCOMPARE(dark.coverStyle, "keynote");
        QVERIFY(!QJsonDocument(dark.toJson()).toJson().contains("#000000"));
        QCOMPARE(slideStyleFor("fluent-light").canvas, "#F7F9FC");
        QCOMPARE(slideStyleFor("mckinsey-exec").coverStyle, "split");
        QCOMPARE(slideStyleFor("mckinsey-exec").primary, "#141B2D");
        for (const auto& id : slideStyleIds()) {
            QVERIFY(validateCommand({"slides.theme", {{"palette", slidePaletteId(id)}}}).ok);
            const auto v = slideStyleFor(id);
            QVERIFY(!v.accent2.isEmpty() && !v.accent3.isEmpty() && !v.chartGrid.isEmpty());
        }
        for (auto text : {"深色科技风", "发布会风", "暗黑风"}) QCOMPARE(namedSlideStyle(text), "keynote-swiss");
        for (auto text : {"麦肯锡", "咨询风", "高管复盘"}) QCOMPARE(namedSlideStyle(text), "exec-consulting");
        for (auto text : {"浅色科技风", "简约商务", "Fluent"}) QCOMPARE(namedSlideStyle(text), "fluent-light");
        for (auto text : {"帮我做个季度经营复盘，6 页，深色科技风", "整一份产品发布汇报", "写个年终总结，8 页"}) {
            QVERIFY(slideDeckRequest(text, true));
            QVERIFY(!slideDeckRequest(text));
        }
        for (auto text : {"把第 2 页改一下", "加一页总结", "如何制作PPT？", "写个总结需要注意什么？", "重写第 2 页汇报"})
            QVERIFY(!slideDeckRequest(text, true));
        for (const auto& request : {QStringLiteral("帮我做一份6页的《零基础家庭阳台种植指南》，不要编造数字或百分比"),
                                    QStringLiteral("做一套PPT，不要太花哨，不要用深色，不用放表格，不需要图表")})
            QVERIFY(slideDeckRequest(request, true));
        QVERIFY(!slideDeckRequest(QStringLiteral("不要生成PPT")));
        QVERIFY(!slideDeckRequest(QStringLiteral("不用做演示文稿")));
        for (auto text : {"换成深色发布会风", "把全套换成咨询风", "换成浅色科技风"}) {
            const auto cmd = directSlideCommand(text);
            QVERIFY(cmd && cmd->name == "slides.theme" && validateCommand(*cmd).ok);
        }
        const QString json = R"({"slides":[
            {"layout":"cover","title":"复盘"},
            {"layout":"agenda","title":"目录","points":["目标","进展","后续"]},
            {"layout":"section","title":"目标"},
            {"layout":"bullets","title":"进展","points":["【待填：进展】"]},
            {"layout":"compare","title":"对比","leftPoints":["现状"],"rightPoints":["目标"]},
            {"layout":"metrics","title":"指标","cards":[{"value":"18"},{"value":"8","label":"缺项"}]},
            {"layout":"timeline","title":"路线图","steps":[{"title":"开始"},{"title":"实施"},{"title":"结束"}]},
            {"layout":"table","title":"摘要","headers":["指标","值"],"rows":[["数量","18"]]},
            {"layout":"chart","title":"洞察","chartType":"bar","categories":["数量"],"series":[{"name":"数量","values":[18]}]},
            {"layout":"ending","title":"结束"}]})";
        const auto plan = parseSlideDeckPlan(json, "dark-keynote", "数量 18，8 页", true);
        QCOMPARE(plan.size(), 10);
        QSet<QString> layouts;
        for (int i = 0; i < plan.size(); ++i) {
            const auto& cmd = plan.at(i).command;
            const auto& a = cmd.arguments;
            QVERIFY(validateCommand(cmd).ok);
            QCOMPARE(a["replaceBlank"].toBool(), i == 0);
            QVERIFY(describeCommand(cmd).contains(a["title"].toString()));
            layouts.insert(a["layout"].toString());
        }
        QCOMPARE(layouts.size(), 10);
        QCOMPARE(plan[1].command.arguments["pageLabel"].toString(), "02 / 10");
        QVERIFY(!plan[5].command.arguments["cards"].toArray()[1].toObject().contains("value"));
        auto chart = plan[8].command.arguments;
        for (const auto& values : {QJsonArray{}, QJsonArray{"18"}, QJsonArray{false}, QJsonArray{18, 18}}) {
            chart["series"] = QJsonArray{QJsonObject{{"name", "数量"}, {"values", values}}};
            QVERIFY(!validateCommand({"slide.add", chart}).ok);
        }
        QVERIFY(!validateCommand({"slide.add", {{"title", "封面"}, {"replaceBlank", "true"}}}).ok);
        QVERIFY(!validateCommand({"slide.add", {{"title", "表"}, {"layout", "table"}, {"headers", QJsonArray{"列"}}, {"rows", QJsonArray{QJsonValue(QJsonArray{})}}}}).ok);
        const auto empty = parseSlideDeckPlan(json, "fluent-light", "做 18 页，数量 118");
        QCOMPARE(empty.size(), 10);
        for (int i : {5, 8}) {
            const auto a = empty[i].command.arguments;
            QCOMPARE(a["layout"].toString(), "bullets");
            QVERIFY(!a.contains("series") && !a.contains("cards") && !a.contains("replaceBlank"));
            QVERIFY(slidePreview(a).contains("待填"));
        }
        auto page = groundedSlide({{"title", "增长99%"}, {"footer", "汇报人：张三"}, {"subtitle", "某某有限公司"}}, {});
        QVERIFY(!page["title"].toString().contains("99"));
        QVERIFY(!page["footer"].toString().contains("张三"));
        QVERIFY(!page["subtitle"].toString().contains("有限公司"));
        auto guide = groundedSlide({{"layout", "bullets"}, {"title", "适合阳台的蔬菜"},
                                    {"points", QJsonArray{"南阳台适合喜光蔬菜，北阳台适合耐阴品种", "按光照选种并观察土壤湿度"}}},
                                   QStringLiteral("帮我做一份6页的《零基础家庭阳台种植指南》，严禁编造数字或百分比"));
        QCOMPARE(guide["title"].toString(), QStringLiteral("适合阳台的蔬菜"));
        QVERIFY(guide["points"].toArray().first().toString().contains(QStringLiteral("耐阴品种")));
        auto report = groundedSlide({{"layout", "bullets"}, {"title", "季度业绩复盘"},
                                     {"points", QJsonArray{"营收增长12%", "负责人：张三"}}},
                                    QStringLiteral("做一份季度业绩复盘PPT"));
        QVERIFY(report["points"].toArray().first().toString().contains(QStringLiteral("待填")));
        QVERIFY(!report["points"].toArray().first().toString().contains(QStringLiteral("12%")));
        QVERIFY(!report["points"].toArray()[1].toString().contains(QStringLiteral("张三")));
        QVERIFY(!blankPresentation({{"count", 1}, {"slides", QJsonArray{QJsonObject{{"blank", false}}}}}));
    }

    void slideDeckPlanning()
    {
        QVERIFY(slideDeckRequest(QStringLiteral("帮我做一份季度复盘PPT")));
        QVERIFY(slideDeckRequest(QStringLiteral("生成一份关于演示设计的演示文稿")));
        QVERIFY(!slideDeckRequest(QStringLiteral("加一页两栏对比页")));
        QVERIFY(!slideDeckRequest(QStringLiteral("如何制作PPT？")));
        const QString json = QStringLiteral(R"({"slides":[
          {"layout":"cover","title":"设计"},
          {"layout":"bullets","title":"一","points":["甲","乙","丙","丁","戊","己"]},
          {"layout":"bullets","title":"二","points":["甲","乙"]},
          {"layout":"bullets","title":"三","points":["甲","乙"]},
          {"layout":"metrics","title":"四","cards":[{"value":"99%","label":"指标"},{"value":"18","label":"字号"}]},
          {"layout":"ending","title":"谢谢"}]})");
        const auto plan = parseSlideDeckPlan(json, QStringLiteral("steady-blue"), QStringLiteral("字号为18"));
        QCOMPARE(plan.size(), 6);
        QCOMPARE(plan.first().command.arguments.value("layout").toString(), QStringLiteral("cover"));
        QCOMPARE(plan.last().command.arguments.value("layout").toString(), QStringLiteral("ending"));
        QCOMPARE(plan[1].command.arguments.value("points").toArray().size(), 5);
        QVERIFY(plan[3].command.arguments.value("layout") != QStringLiteral("bullets"));
        const auto cards = plan[4].command.arguments.value("cards").toArray();
        QCOMPARE(cards[0].toObject().value("value").toString(), QString());
        QCOMPARE(cards[1].toObject().value("value").toString(), QStringLiteral("18"));
        for (const auto& item : plan) QVERIFY(validateCommand(item.command).ok);
        const QString longJson = QStringLiteral(R"({"slides":[
          {"layout":"cover","title":"零基础家庭阳台种植指南封面"},
          {"layout":"timeline","title":"养护安排","steps":[{"title":"第1周","label":"选盆配土播种"},{"title":"第2周","label":"观察生长并适度浇水"},{"label":"第3周","title":"检查幼苗长势"}]},
          {"layout":"ending","title":"阳台种菜从选对品种开始","subtitle":"按光照选种、按生长阶段养护，坚持浇水、施肥"}]})");
        const QString guideSource = QStringLiteral("制作《零基础家庭阳台种植指南》PPT，第1周选盆配土播种，第2周观察生长并适度浇水，第3周检查幼苗长势");
        const auto longPlan = parseSlideDeckPlan(longJson, QStringLiteral("steady-blue"), guideSource);
        QCOMPARE(longPlan.size(), 3);
        QCOMPARE(longPlan.first().command.arguments["title"].toString(), QStringLiteral("零基础家庭阳台种植指南封面"));
        const auto correctedSteps = longPlan[1].command.arguments["steps"].toArray();
        QCOMPARE(correctedSteps.size(), 3);
        QCOMPARE(correctedSteps[0].toObject()["label"].toString(), QStringLiteral("第1周"));
        QCOMPARE(correctedSteps[0].toObject()["title"].toString(), QStringLiteral("选盆配土播种"));
        QCOMPARE(correctedSteps[2].toObject()["label"].toString(), QStringLiteral("第3周"));
        QCOMPARE(correctedSteps[2].toObject()["title"].toString(), QStringLiteral("检查幼苗长势"));
        QVERIFY(longPlan.last().command.arguments["title"].toString().contains(QStringLiteral("开始")));
        QVERIFY(longPlan.last().command.arguments["subtitle"].toString().endsWith(QStringLiteral("施肥")));
        const auto clipped = parseSlideDeckPlan(QStringLiteral(R"({"slides":[
          {"layout":"cover","title":"南阳台适合种植喜光蔬菜， 北阳台可以选择耐阴的品种"},
          {"layout":"ending","title":"按光照选择种植品种。根据长势适量浇水"}]})"), QStringLiteral("steady-blue"), guideSource);
        QCOMPARE(clipped.size(), 2);
        QCOMPARE(clipped.first().command.arguments["title"].toString(), QStringLiteral("南阳台适合种植喜光蔬菜"));
        QCOMPARE(clipped.last().command.arguments["title"].toString(), QStringLiteral("按光照选择种植品种。"));
        QVERIFY(parseSlideDeckPlan(QStringLiteral("无效"), QStringLiteral("steady-blue"), {}).isEmpty());
        const auto fallback = parseSlideDeckPlan(QStringLiteral(R"({"slides":[{"title":"内容","points":["要点"]}]})"),
                                                 QStringLiteral("steady-blue"), {});
        QCOMPARE(fallback.size(), 3);
        QCOMPARE(fallback[1].command.arguments.value("layout").toString(), QStringLiteral("bullets"));
        QCOMPARE(builtinStylePacks().size(), 18);
        for (const auto& pack : builtinStylePacks()) {
            const auto v = slideStyleFor(pack);
            QVERIFY(v.coverSize >= 38 && v.coverSize <= (pack.id == "keynote-swiss" ? 44 : 42));
            QVERIFY(v.titleSize >= 26 && v.titleSize <= 28);
            QVERIFY(v.bodySize >= 18 && v.bodySize <= 20);
            QVERIFY(v.numberSize >= 38 && v.numberSize <= 44);
            QVERIFY(v.captionSize >= 13 && v.captionSize <= 14);
            for (const auto layout : {"cover", "section", "bullets", "compare", "metrics", "ending"}) {
                const AssistantCommand command{QStringLiteral("slide.add"), {{"title", QStringLiteral("标题")}, {"layout", layout}, {"style", pack.id}}};
                QVERIFY(validateCommand(command).ok);
                QVERIFY(describeCommand(command).contains(QStringLiteral("标题")));
            }
        }
        QVERIFY(validateCommand({QStringLiteral("slide.add"), {{"title", "旧参数"}, {"points", QJsonArray{"内容"}}}}).ok);
        QVERIFY(!validateCommand({QStringLiteral("slide.add"), {{"title", "标题"}, {"layout", "invalid"}}}).ok);
        QVERIFY(!validateCommand({QStringLiteral("slide.add"), {{"title", "标题"}, {"cards", QJsonArray{1}}}}).ok);
        QVERIFY(!validateCommand({QStringLiteral("slide.add"), {{"title", "标题"}, {"cards", QJsonArray{QJsonObject{{"value", "12345678"}}}}}}).ok);
    }

    void countsOnlyStreamedInsertText()
    {
        InsertTextStream stream;
        QCOMPARE(stream.consume(QStringLiteral(R"({"position":"end","te)")), QString());
        QCOMPARE(stream.consume(QStringLiteral(R"(xt":"中\u65)")), QStringLiteral("中"));
        QCOMPARE(stream.consume(QStringLiteral(R"(87\n字","format":"markdown"})")), QStringLiteral("文 字"));
    }

    void paperBriefAndSelection()
    {
        using namespace openoffice;
        const QString brief = QStringLiteral("一、题目角度(三选一)1.用普遍联系的观点，谈谈中职专业学习与未来职业发展的关系;2.用发展的观点，谈谈中职学习路上的挫折与自我成长;3.用矛盾的观点，说说中职生活中“压力与进步”的辩证关系。\n二、内容要求1、运用《哲学与人生》相关知识，紧扣学习生活，围绕专业实训、课堂学习、技能考证、同学相处、成长困惑、升学就业等方面展开。2.文章内容必须包含标题、班级、姓名、学号，宋体小四，首行缩进2字符，字数600-800字");
        QCOMPARE(classifyRequest(brief, false), RequestKind::Write);
        QCOMPARE(classifyRequest(QStringLiteral("现在多少字？"), false), RequestKind::Chat);
        QCOMPARE(classifyRequest(QStringLiteral("帮我首行缩进2字符"), true), RequestKind::DocumentLayout);
        QCOMPARE(classifyRequest(QStringLiteral("调整页边距"), true), RequestKind::DocumentLayout);
        QCOMPARE(draftLength(brief).minimum, 600);
        QCOMPARE(draftLength(brief).maximum, 800);
        QCOMPARE(draftLength(QStringLiteral("600～800字")).minimum, 600);
        QCOMPARE(draftLength(QStringLiteral("至少500字")).minimum, 500);
        QCOMPARE(draftLength(QStringLiteral("不少于800字")).minimum, 800);
        QCOMPARE(draftLength(QStringLiteral("约1000字")).minimum, 1000);
        QCOMPARE(draftLength("写一篇300字实习心得").minimum, 300);
        QCOMPARE(draftLength("写一篇300字以内的文章").minimum, 0);
        QCOMPARE(groundedDraft("认真学习。实习200小时。记录实训内容。", "实习心得"), "认真学习。记录实训内容。");
        QCOMPARE(groundedDraft("实习200小时。", "实习200小时"), "实习200小时。");
        QCOMPARE(groundedDraft("我曾参与了装配。需要细心。", "实习心得"), "需要细心。");
        QCOMPARE(fitReflection("实训需要细心。工作时还需要耐心。也要重视记录。", {12, "12字", 13}),
                 "实训需要细心。也要重视记录。");
        QCOMPARE(countDraftBodyChars(QStringLiteral("# 标题\n姓名：【】\n**正文** A1。")), 4);
        const auto format = explicitBodyFormat(brief + QStringLiteral("，1.5倍行距，段后6磅"));
        QCOMPARE(format.value(QStringLiteral("font")).toString(), QStringLiteral("宋体"));
        QCOMPARE(format.value(QStringLiteral("fontSize")).toInt(), 12);
        QCOMPARE(format.value(QStringLiteral("firstLineIndentChars")).toInt(), 2);
        QCOMPARE(format.value(QStringLiteral("lineHeight")).toDouble(), 1.5);
        QCOMPARE(format.value(QStringLiteral("spaceAfter")).toInt(), 6);
        QVERIFY(validateCommand({QStringLiteral("format.selection"), format}).ok);
        QVERIFY(!validateCommand({QStringLiteral("format.selection"), {{QStringLiteral("lineHeight"), -1}}}).ok);
        bool understood = false;
        const auto plan = requestedDocumentFormats(QStringLiteral("帮我首行缩进两字符"), {}, true, &understood);
        QVERIFY(understood);
        QCOMPARE(plan.size(), 1);
        QCOMPARE(plan.first().command.arguments.value(QStringLiteral("firstLineIndentChars")).toInt(), 2);
    }

    void conversationalSpacingAndLayoutHints()
    {
        const QList<OutlineParagraph> paragraphs{{1, QStringLiteral("标题")}, {2, QStringLiteral("正文")}};
        for (const auto& request : {QStringLiteral("行距调成1.5倍"), QStringLiteral("行距改成1.5倍"), QStringLiteral("行距设为1.5"),
                                    QStringLiteral("1.5倍行距"), QStringLiteral("双倍行距"), QStringLiteral("单倍行距")}) {
            const double spacing = request.startsWith(QStringLiteral("双")) ? 2 : request.startsWith(QStringLiteral("单")) ? 1 : 1.5;
            for (bool selected : {true, false}) {
                bool understood = false;
                const auto edits = requestedDocumentFormats(request, paragraphs, selected, &understood);
                QVERIFY(understood);
                QCOMPARE(edits.size(), 1);
                QCOMPARE(edits.first().command.name, selected ? QStringLiteral("format.selection") : QStringLiteral("format.paragraphs"));
                QCOMPARE(edits.first().command.arguments.value("lineHeight").toDouble(), spacing);
                QVERIFY(validateCommand(edits.first().command).ok);
            }
        }
        bool understood = false;
        const auto combined = requestedDocumentFormats(QStringLiteral("帮我把这段首行缩进2字符，行距调成1.5倍"), {}, true, &understood);
        QVERIFY(understood);
        QCOMPARE(combined.size(), 1);
        QCOMPARE(combined.first().command.arguments.value("lineHeight").toDouble(), 1.5);
        QCOMPARE(combined.first().command.arguments.value("firstLineIndentChars").toInt(), 2);
        QVERIFY(layoutGuidance("分成两栏").isEmpty());
        for (auto word : QStringLiteral("分栏 双栏 多栏 页眉 页脚 目录 水印 脚注 尾注 批注").split(' ')) {
            QCOMPARE(classifyRequest(word, false), RequestKind::DocumentLayout);
            QCOMPARE(classifyRequest(word, true), RequestKind::DocumentLayout);
        }
    }

    void rewritePositionAndStylePacks()
    {
        const QList<OutlineParagraph> paragraphs{{1, QStringLiteral("论文"), QStringLiteral("Heading 1")},
            {2, QStringLiteral("引言")}, {3, QStringLiteral("中职学习与职业发展。")}, {4, QStringLiteral("结论")},
            {5, QStringLiteral("中职专业学习与未来职业发展是普遍联系的。")}, {6, {}}};
        for (auto word : QStringLiteral("开头段 第一段 第1段 引言").split(' '))
            QCOMPARE(rewriteParagraph(QStringLiteral("润色") + word, paragraphs), 3);
        for (auto word : QStringLiteral("最后一段 结尾段 第2段 结论").split(' '))
            QCOMPARE(rewriteParagraph(QStringLiteral("把") + word + QStringLiteral("改得更有力量一点"), paragraphs), 5);
        QCOMPARE(rewriteParagraph(QStringLiteral("精简第 3 段"), paragraphs), -1);
        QCOMPARE(rewriteParagraph(QStringLiteral("最后一段右对齐"), paragraphs), 0);
        for (auto word : QStringLiteral("帮我把这篇论文整体美化一下样式 美化一下样式 统一排版美化 换个好看的风格").split(' '))
            QVERIFY(wholeDocumentStyleRequest(word));
        for (const auto& pack : builtinStylePacks()) {
            const auto plan = documentStylePlan(paragraphs, documentStyle(pack));
            QCOMPARE(plan.size(), 3);
            for (const auto& edit : plan) QVERIFY(validateCommand(edit.command).ok);
            QVERIFY(!plan.last().command.arguments.contains("font"));
            QVERIFY(!plan.last().command.arguments.contains("lineHeight"));
        }
    }

    void strictDraftLowerBound()
    {
        const auto range = draftLength(QStringLiteral("600–800字"));
        for (int count : {568, 599, 600, 800}) {
            const QString text = QStringLiteral("# 标题\n**姓名：【】**\n") + QString(count, QChar(0x6587));
            QCOMPARE(countDraftBodyChars(text), count);
            QCOMPARE(needsDraftExpansion(text, range, false), count < 600);
            QVERIFY(!needsDraftExpansion(text, range, true));
        }
    }

    void initTestCase()
    {
        // The Ollama tests below talk to a fake Ollama; the built-in engine tests switch back themselves.
        qputenv("OPEN_OFFICE_AI_BACKEND", "ollama");
        // Settings go to a file of the tests' own, never the person's.
        QVERIFY(m_settings.isValid());
        qputenv("OPEN_OFFICE_SETTINGS_FILE", QFile::encodeName(m_settings.filePath(QStringLiteral("settings.ini"))));
    }

    void cloudProvidersKeepTheirKeysSealed()
    {
        aiSettings().clear();
        QVERIFY(checkCloudBaseUrl(QStringLiteral("https://api.deepseek.com/v1")).isEmpty());
        QVERIFY(checkCloudBaseUrl(QStringLiteral("http://127.0.0.1:8000/v1")).isEmpty()); // a server on this computer
        QVERIFY(!checkCloudBaseUrl(QStringLiteral("http://api.example.com/v1")).isEmpty()); // a key must not travel in clear
        QVERIFY(!checkCloudBaseUrl(QString()).isEmpty());
        QVERIFY(!checkCloudBaseUrl(QStringLiteral("ftp://example.com")).isEmpty());
        QCOMPARE(splitModelNames(QStringLiteral("deepseek-chat, deepseek-reasoner，deepseek-chat\nqwen-plus")),
                 (QStringList{QStringLiteral("deepseek-chat"), QStringLiteral("deepseek-reasoner"), QStringLiteral("qwen-plus")}));
        QCOMPARE(newCloudProviderId(QStringLiteral("DeepSeek")), QStringLiteral("deepseek"));
        QCOMPARE(newCloudProviderId(QStringLiteral("通义千问")), QStringLiteral("cloud"));

        // The key is sealed with Windows data protection: never in the settings as written.
        const QString secret = QStringLiteral("sk-test-1234567890");
        const QString sealed = protectSecret(secret);
        QVERIFY(sealed.startsWith(QStringLiteral("dpapi:")) && !sealed.contains(secret));
        QCOMPARE(unprotectSecret(sealed), secret);
        QVERIFY(unprotectSecret(sealed.left(sealed.size() - 4) + QStringLiteral("AAAA")).isEmpty()); // tampered
        QVERIFY(unprotectSecret(secret).isEmpty()); // plain text is never taken as a key

        CloudProvider provider{QStringLiteral("deepseek"), QStringLiteral("DeepSeek"), QStringLiteral("https://api.deepseek.com/v1"),
                               {QStringLiteral("deepseek-chat")}};
        QString error;
        QVERIFY(saveCloudProvider(provider, secret, &error));
        QCOMPARE(newCloudProviderId(QStringLiteral("DeepSeek")), QStringLiteral("deepseek-2"));
        QCOMPARE(cloudProviders().size(), 1);
        QCOMPARE(cloudApiKey(QStringLiteral("deepseek")), secret);
        QFile written(QString::fromLocal8Bit(qgetenv("OPEN_OFFICE_SETTINGS_FILE")));
        QVERIFY(written.open(QIODevice::ReadOnly));
        QVERIFY(!written.readAll().contains(secret.toUtf8()));
        written.close();
        // Changing it without a key keeps the key.
        provider.models << QStringLiteral("deepseek-reasoner");
        QVERIFY(saveCloudProvider(provider, QString(), &error));
        QCOMPARE(cloudApiKey(QStringLiteral("deepseek")), secret);
        QCOMPARE(findCloudProvider(QStringLiteral("deepseek"))->models.size(), 2);
        // What is missing is said.
        CloudProvider broken = provider;
        broken.models.clear();
        QVERIFY(!saveCloudProvider(broken, QString(), &error) && error.contains(QStringLiteral("模型")));
        broken = provider;
        broken.baseUrl = QStringLiteral("http://api.deepseek.com");
        QVERIFY(!saveCloudProvider(broken, QString(), &error) && error.contains(QStringLiteral("https")));
        // Removing it removes the key and the consent too.
        setCloudConfirmed(QStringLiteral("deepseek"));
        QVERIFY(cloudConfirmed(QStringLiteral("deepseek")));
        removeCloudProvider(QStringLiteral("deepseek"));
        QVERIFY(cloudProviders().isEmpty());
        QVERIFY(cloudApiKey(QStringLiteral("deepseek")).isEmpty() && !hasCloudApiKey(QStringLiteral("deepseek")));
        QVERIFY(!cloudConfirmed(QStringLiteral("deepseek")));
    }

    void cloudRequestsAreOpenAiShaped()
    {
        ChatOptions options;
        options.think = QStringLiteral("false");
        options.format = QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}};
        options.tools = QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("function")}}};
        const QJsonArray messages{QJsonObject{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), QStringLiteral("hi")}}};
        const QJsonObject body = EngineClient::cloudRequestBody(QStringLiteral("deepseek-chat"), messages, options);
        QCOMPARE(body.value(QStringLiteral("model")).toString(), QStringLiteral("deepseek-chat"));
        QVERIFY(body.value(QStringLiteral("stream")).toBool());
        QVERIFY(body.contains(QStringLiteral("tools")));
        // The engine's own options are left out: services differ in what they accept.
        QVERIFY(!body.contains(QStringLiteral("response_format")));
        QVERIFY(!body.contains(QStringLiteral("chat_template_kwargs")));
        QVERIFY(!body.contains(QStringLiteral("reasoning_effort")));
        QCOMPARE(EngineClient::serviceUrl(QUrl(QStringLiteral("https://api.example.com/v1/")), QStringLiteral("chat/completions")).toString(),
                 QStringLiteral("https://api.example.com/v1/chat/completions"));
        QCOMPARE(EngineClient::serviceUrl(QUrl(QStringLiteral("http://127.0.0.1:9000/compatible-mode/v1")), QStringLiteral("models")).toString(),
                 QStringLiteral("http://127.0.0.1:9000/compatible-mode/v1/models"));
    }

    void aCloudModelAnswersThroughItsService()
    {
        aiSettings().clear();
        ScopedEnvironment backend("OPEN_OFFICE_AI_BACKEND", QByteArray()); // the model list decides
        ScopedEnvironment noOllama("OPEN_OFFICE_OLLAMA_URL", closedOllamaUrl());
        FakeOllama fake; // as an OpenAI-compatible service
        fake.chats = {FakeOllama::sse({QStringLiteral("云端"), QStringLiteral("的回答")})};
        QString error;
        QVERIFY(saveCloudProvider({QStringLiteral("fake"), QStringLiteral("Fake Cloud"), QString::fromLatin1(fake.url() + "/v1"),
                                   {QStringLiteral("fake-model"), QStringLiteral("fake-large")}},
                                  QStringLiteral("test-key"), &error));
        LocalAssistant assistant;
        assistant.refresh();
        QVERIFY(!assistant.cloud());
        // The list: built-in models (none installed here), the service's models; no Ollama group with the option off.
        QList<ModelChoice> choices = assistant.modelChoices();
        const auto has = [&choices](const QString& key, const QString& group) {
            return std::any_of(choices.begin(), choices.end(), [&](const ModelChoice& choice) { return choice.key == key && choice.group == group; });
        };
        QVERIFY(has(QStringLiteral("cloud:fake/fake-model"), QStringLiteral("云端模型")));
        QVERIFY(has(QStringLiteral("cloud:fake/fake-large"), QStringLiteral("云端模型")));
        QVERIFY(std::none_of(choices.begin(), choices.end(), [](const ModelChoice& choice) { return choice.group == QStringLiteral("Ollama 模型"); }));

        QVERIFY(assistant.chooseModel(QStringLiteral("cloud:fake/fake-model")));
        QVERIFY(assistant.cloud());
        QCOMPARE(assistant.state(), LocalAiState::Ready);
        QCOMPARE(assistant.currentModelKey(), QStringLiteral("cloud:fake/fake-model"));
        QVERIFY(assistant.statusText().contains(QStringLiteral("Fake Cloud")) && assistant.statusText().contains(QStringLiteral("发给")));
        QCOMPARE(activeModelKey(), QStringLiteral("cloud:fake/fake-model")); // remembered
        choices = assistant.modelChoices();
        QVERIFY(std::any_of(choices.begin(), choices.end(), [](const ModelChoice& choice) {
            return choice.key == QStringLiteral("cloud:fake/fake-model") && choice.current;
        }));

        QSignalSpy finished(&assistant, &LocalAssistant::replyFinished);
        QVERIFY(assistant.ask(QStringLiteral("你好"), QString()));
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished.first().at(0).toString(), QStringLiteral("云端的回答"));
        QVERIFY(finished.first().at(1).toBool());
        // Sent as the service expects: its path, the key, the model by name; the system prompt says it is a cloud service.
        QCOMPARE(fake.requests.last().first, QStringLiteral("/v1/chat/completions"));
        QCOMPARE(fake.requestHeaders.last().value("authorization"), QByteArray("Bearer test-key"));
        const QJsonObject sent = fake.chatRequests().last();
        QVERIFY(sent["messages"].toArray().first().toObject()["content"].toString().contains("ONLYOFFICE v10.0.0 API 速查"));
        QVERIFY(QJsonDocument(sent["tools"].toArray()).toJson().contains("editor_runApi"));
        QVERIFY(sent["messages"].toArray().first().toObject()["content"].toString().contains("第一层标准命令"));
        QCOMPARE(sent.value(QStringLiteral("model")).toString(), QStringLiteral("fake-model"));
        QVERIFY(sent.value(QStringLiteral("messages")).toArray().first().toObject().value(QStringLiteral("content")).toString()
                    .contains(QStringLiteral("云端服务")));

        // A wrong key: the reason in words people can act on.
        fake.handler = [](const QString& path, const QMap<QByteArray, QByteArray>&, FakeOllama::Response* response) {
            if (path != QStringLiteral("/v1/chat/completions")) return false;
            response->status = 401;
            response->body = R"({"error":{"message":"Invalid API key"}})";
            return true;
        };
        QVERIFY(assistant.ask(QStringLiteral("再说一次"), QString()));
        QTRY_COMPARE(finished.size(), 2);
        QVERIFY(!finished.last().at(1).toBool());
        QVERIFY2(finished.last().at(0).toString().contains(QStringLiteral("API Key")), qPrintable(finished.last().at(0).toString()));

        // A service as strict as DeepSeek: the model asks for two tools at once; the person writes
        // again instead of answering 执行/不要. The next request still has an answer for its call.
        fake.handler = [&fake](const QString& path, const QMap<QByteArray, QByteArray>&, FakeOllama::Response* response) {
            if (path != QStringLiteral("/v1/chat/completions")) return false;
            const QJsonArray sent = fake.requests.last().second.value(QStringLiteral("messages")).toArray();
            QStringList waiting;
            for (const QJsonValue& value : sent) {
                const QJsonObject message = value.toObject();
                const QString role = message.value(QStringLiteral("role")).toString();
                if (role == QStringLiteral("tool")) waiting.removeOne(message.value(QStringLiteral("tool_call_id")).toString());
                else if (!waiting.isEmpty()) break; // a message while calls wait: refused below
                for (const QJsonValue& call : message.value(QStringLiteral("tool_calls")).toArray())
                    waiting << call.toObject().value(QStringLiteral("id")).toString();
            }
            if (!waiting.isEmpty()) {
                response->status = 400;
                response->body = R"({"error":{"message":"An assistant message with 'tool_calls' must be followed by tool messages"}})";
                return true;
            }
            return false; // the canned answers
        };
        // DeepSeek may ask for two tools in one answer; one runs (the window confirms it), and the
        // next request must not leave the other unanswered.
        const auto chunk = [](const QJsonObject& delta, const QString& finish = QString()) {
            QJsonObject choice{{QStringLiteral("index"), 0}, {QStringLiteral("delta"), delta}};
            if (!finish.isEmpty()) choice.insert(QStringLiteral("finish_reason"), finish);
            return "data: " + QJsonDocument(QJsonObject{{QStringLiteral("choices"), QJsonArray{choice}}}).toJson(QJsonDocument::Compact) + "\n\n";
        };
        const auto toolCall = [](int index, const char* id, const char* name, const char* arguments) {
            return QJsonObject{{QStringLiteral("index"), index}, {QStringLiteral("id"), QString::fromLatin1(id)},
                               {QStringLiteral("type"), QStringLiteral("function")},
                               {QStringLiteral("function"), QJsonObject{{QStringLiteral("name"), QString::fromLatin1(name)},
                                                                        {QStringLiteral("arguments"), QString::fromLatin1(arguments)}}}};
        };
        const QByteArray twoCalls = chunk({{QStringLiteral("tool_calls"), QJsonArray{toolCall(0, "call_a", "text_insert", R"({"text":"x"})"),
                                                                                     toolCall(1, "call_b", "edit_undo", "{}")}}})
            + chunk({}, QStringLiteral("tool_calls")) + "data: [DONE]\n\n";
        fake.chats = {twoCalls, FakeOllama::sse({QStringLiteral("好的，已经插入。")})};
        QSignalSpy proposed(&assistant, &LocalAssistant::commandProposed);
        QVERIFY(assistant.ask(QStringLiteral("做个表格"), QString()));
        QTRY_COMPARE(proposed.size(), 1); // one at a time
        const AssistantCommand first = proposed.first().first().value<AssistantCommand>();
        QCOMPARE(first.name, QStringLiteral("text.insert"));
        assistant.commandFinished(first, {true, QStringLiteral("inserted"), QStringLiteral("已插入。"), {}});
        QTRY_COMPARE(finished.size(), 4);
        QVERIFY2(finished.last().at(1).toBool(), qPrintable(finished.last().at(0).toString()));
        QCOMPARE(finished.last().at(0).toString(), QStringLiteral("好的，已经插入。"));
        fake.handler = nullptr;

        // Back to the built-in engine; the Ollama option shows its group even when Ollama is not running.
        QVERIFY(assistant.chooseModel(QStringLiteral("builtin:qwen3-4b")));
        QVERIFY(!assistant.cloud());
        assistant.setOllamaEnabled(true);
        choices = assistant.modelChoices();
        QTRY_VERIFY(std::any_of(choices.begin(), choices.end(), [](const ModelChoice& choice) { return choice.group == QStringLiteral("Ollama 模型"); }));
        assistant.setOllamaEnabled(false);
        aiSettings().clear();
    }

    void badCommandsAreCaughtAndChangesDescribed()
    {
        // The user's screenshot: a format command with no format failed only after "执行".
        const auto command = [](const char* name, const QJsonObject& arguments) {
            return AssistantCommand{QString::fromLatin1(name), arguments, CommandSource::Assistant};
        };
        QCOMPARE(validateCommand(command("format.cells", {{QStringLiteral("table"), 1}})).code, QStringLiteral("missing_argument"));
        QCOMPARE(validateCommand(command("format.cells", {{QStringLiteral("table"), 1}, {QStringLiteral("rows"), QStringLiteral("first")},
                                                          {QStringLiteral("bold"), true}})).code, QStringLiteral("invalid_argument"));
        QCOMPARE(validateCommand(command("selection.select", {{QStringLiteral("find"), QStringLiteral("a")}, {QStringLiteral("paragraph"), 2}})).code,
                 QStringLiteral("invalid_argument"));
        QVERIFY(validateCommand(command("format.read", {{QStringLiteral("find"), QStringLiteral("a")}})).ok);
        const AssistantCommand header = command("format.cells", {{QStringLiteral("table"), 1}, {QStringLiteral("rows"), QStringLiteral("1")},
                                                                {QStringLiteral("columns"), QStringLiteral("1-4")}, {QStringLiteral("bold"), true},
                                                                {QStringLiteral("align"), QStringLiteral("center")},
                                                                {QStringLiteral("fill"), QStringLiteral("#D9E2F3")}});
        QVERIFY(validateCommand(header).ok);
        QCOMPARE(describeCommand(header), QStringLiteral("第 1 张表格第 1 行、第 1–4 列：加粗、底色 #D9E2F3、居中"));
        QCOMPARE(describeCommand(command("format.paragraphs", {{QStringLiteral("paragraphs"), QStringLiteral("2,5")},
                                                               {QStringLiteral("style"), QStringLiteral("heading2")}})),
                 QStringLiteral("第 2、5 段：二级标题"));
        QCOMPARE(describeCommand(command("format.text", {{QStringLiteral("find"), QStringLiteral("截止日期")}, {QStringLiteral("color"), QStringLiteral("#C00000")}})),
                 QStringLiteral("文中所有“截止日期”：文字颜色 #C00000"));
        QCOMPARE(describeCommand(command("table.setCell", {{QStringLiteral("table"), 2}, {QStringLiteral("row"), 3},
                                                           {QStringLiteral("column"), 1}, {QStringLiteral("text"), QStringLiteral("已完成")}})),
                 QStringLiteral("把第 2 张表格第 3 行第 1 列改为：已完成"));
    }

    void vagueStyleRequestsGetTheProgramsDefaults()
    {
        QVERIFY(vagueStyleRequest(QStringLiteral("帮我优化一下样式")));
        QVERIFY(vagueStyleRequest(QStringLiteral("美化一下这个表格的格式")));
        QVERIFY(vagueStyleRequest(QStringLiteral("排版好看点")));
        QVERIFY(vagueStyleRequest(QStringLiteral("Make it look more professional")));
        QVERIFY(!vagueStyleRequest(QStringLiteral("把日期统一写成 2026-11-16")));
        QVERIFY(namesAFormat(QStringLiteral("优化一下表头，加粗")));
        QVERIFY(!namesAFormat(QStringLiteral("帮我优化一下样式")));
        // Formats only: the model's text changes are dropped; asked-for wording changes stay.
        QVERIFY(!asksForTextChanges(QStringLiteral("把状态是已完成的那几行加上浅绿色底色")));
        QVERIFY(!asksForTextChanges(QStringLiteral("Make the header row bold")));
        QVERIFY(asksForTextChanges(QStringLiteral("表头加粗，日期统一写成 11月3日")));
        QVERIFY(asksForTextChanges(QStringLiteral("空着的格子填上未到，并标成红色")));
        QVERIFY(asksForTextChanges(QStringLiteral("检查一下表格，有错改正后标黄")));
        // A plain table: header and the number column; nothing for the text columns.
        const auto grid = [](const QList<QStringList>& rows) {
            QJsonArray array;
            for (const QStringList& row : rows) {
                QJsonArray cells;
                for (const QString& text : row) cells.append(QJsonObject{{QStringLiteral("text"), text}});
                array.append(cells);
            }
            return tableGridFrom({{QStringLiteral("rows"), array}});
        };
        const TableGrid plain = grid({{QStringLiteral("部门"), QStringLiteral("负责人"), QStringLiteral("人数")},
                                      {QStringLiteral("市场部"), QStringLiteral("周岚"), QStringLiteral("12")},
                                      {QStringLiteral("技术部"), QStringLiteral("吴迪"), QStringLiteral("30")}});
        QList<PlannedEdit> edits = defaultTableStyle(plain, 2);
        QCOMPARE(edits.size(), 2);
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("rows")).toString(), QStringLiteral("1"));
        QVERIFY(edits[0].command.arguments.value(QStringLiteral("bold")).toBool());
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("table")).toInt(), 2);
        QCOMPARE(edits[1].command.arguments.value(QStringLiteral("columns")).toString(), QStringLiteral("3"));
        QCOMPARE(edits[1].command.arguments.value(QStringLiteral("align")).toString(), QStringLiteral("right"));
        for (const PlannedEdit& edit : edits) QVERIFY(validateCommand(edit.command).ok);
        // Already like that: nothing.
        QJsonArray styled;
        for (int r = 0; r < 3; ++r) {
            QJsonArray cells;
            for (int c = 0; c < 3; ++c) {
                QJsonObject cell{{QStringLiteral("text"), plain[r][c].text}};
                if (r == 0) {
                    cell.insert(QStringLiteral("bold"), true);
                    cell.insert(QStringLiteral("align"), QStringLiteral("center"));
                    cell.insert(QStringLiteral("fill"), QStringLiteral("#EEEEEE"));
                } else if (c == 2) {
                    cell.insert(QStringLiteral("align"), QStringLiteral("right"));
                }
                cells.append(cell);
            }
            styled.append(cells);
        }
        QVERIFY(defaultTableStyle(tableGridFrom({{QStringLiteral("rows"), styled}}), 1).isEmpty());
        // A document: title, numbered subheadings, the closing lines.
        const auto block = [](int number, const QString& text, const QJsonObject& extra = {}) {
            QJsonObject object{{QStringLiteral("id"), QStringLiteral("P%1").arg(number)}, {QStringLiteral("text"), text}};
            for (auto it = extra.begin(); it != extra.end(); ++it) object.insert(it.key(), it.value());
            return object;
        };
        const QList<OutlineParagraph> letter = outlineParagraphs(QJsonArray{
            block(1, QStringLiteral("关于调整午休时间的说明")),
            block(2, QStringLiteral("各位同事：")),
            block(3, QStringLiteral("一、调整原因")),
            block(4, QStringLiteral("夏季天气炎热，为了大家休息得更好，决定调整午休时间。")),
            block(5, QStringLiteral("二、新的时间")),
            block(6, QStringLiteral("12:00 至 13:30。")),
            block(7, QStringLiteral("综合管理部")),
            block(8, QStringLiteral("2026年6月1日"))});
        edits = defaultDocumentStyle(letter);
        QCOMPARE(edits.size(), 3);
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("paragraphs")).toString(), QStringLiteral("1"));
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("align")).toString(), QStringLiteral("center"));
        QCOMPARE(edits[1].command.arguments.value(QStringLiteral("paragraphs")).toString(), QStringLiteral("3,5"));
        QCOMPARE(edits[2].command.arguments.value(QStringLiteral("paragraphs")).toString(), QStringLiteral("7,8"));
        QCOMPARE(edits[2].command.arguments.value(QStringLiteral("align")).toString(), QStringLiteral("right"));
        for (const PlannedEdit& edit : edits) QVERIFY(validateCommand(edit.command).ok);
        // A title that is already set is left alone.
        const QList<OutlineParagraph> done = outlineParagraphs(QJsonArray{
            block(1, QStringLiteral("会议通知"), {{QStringLiteral("bold"), true}, {QStringLiteral("align"), QStringLiteral("center")},
                                                {QStringLiteral("size"), 18}}),
            block(2, QStringLiteral("明天下午开会。"))});
        QVERIFY(defaultDocumentStyle(done).isEmpty());
    }

    void sheetViewAndChartCommands()
    {
        const AssistantCommand hide{"sheet.view", {{"gridlines", false}}, CommandSource::External};
        QVERIFY(validateCommand(hide).ok);
        QVERIFY(describeCommand(hide).contains("隐藏默认网格线"));
        QVERIFY(describeCommand({"sheet.view", {{"gridlines", true}, {"sheet", "明细"}}}).contains("显示默认网格线"));
        QVERIFY(!validateCommand({"sheet.view", {}}).ok);
        QVERIFY(!validateCommand({"sheet.view", {{"gridlines", 1}}}).ok);
        QVERIFY(!commandFitsDocument(*findCommand("sheet.view"), "text"));
        QVERIFY(validateCommand({"cells.format", {{"range", "A1:B1"}, {"borderBottom", "double"}, {"fontSize", 9.5}}}).ok);
        QVERIFY(describeCommand({"cells.format", {{"range", "A1:B1"}, {"borderBottom", "double"}}}).contains("双线"));
        for (auto side : {"below", "right"})
            QVERIFY(validateCommand({"chart.add", {{"range", "A1:B3"}, {"placement", side}, {"colors", QJsonArray{"#AABBCC", "#112233"}}}}).ok);
        QVERIFY(!validateCommand({"chart.add", {{"range", "A1:B3"}, {"placement", "top"}}}).ok);
        QVERIFY(!validateCommand({"chart.add", {{"range", "A1:B3"}, {"colors", QJsonArray{"#AABBCC", "112233"}}}}).ok);
        QVERIFY(!validateCommand({"chart.add", {{"range", "A1:B3"}, {"colors", QJsonArray{}}}}).ok);
    }

    void blankSheetWishesOnlyWriteStructureAndFormulas()
    {
        const auto& pack = *findStylePack("steady-blue");
        const QStringList requests{"帮我做个部门预算执行表", "建个项目进度追踪表", "做个月度财务利润表", "建个销售明细汇总表"};
        for (int i = 0; i < requests.size(); ++i) {
            const auto plan = planSheetWish(requests[i], {{"used", "A1:A1"}, {"rows", QJsonArray{QJsonValue(QJsonArray{""})}}}, pack);
            QVERIFY(plan && !plan->edits.isEmpty());
            const auto first = plan->edits.first().command;
            QCOMPARE(first.name, "cells.set");
            QCOMPARE(first.arguments["start"].toString(), "A1");
            const auto rows = first.arguments["rows"].toArray();
            const auto cell = [&](int row, int col) { return rows.at(row - 1).toArray().at(col - 1).toString(); };
            QCOMPARE(cell(1, 1), plan->title);
            QVERIFY(cell(2, 1).contains("【待填】"));
            const int header = i == 1 ? 5 : 4;
            const int end = i == 0 ? 10 : i == 1 ? 13 : 12;
            QCOMPARE(rows.size(), end + int(i == 0 || i == 3));
            const QStringList accounts{"营业收入", "营业成本", "营业毛利", "期间费用", "营业利润", "营业外收支净额", "所得税费用", "净利润"};
            for (int r = header + 1; r <= end; ++r) {
                for (int c = 1; c <= (i == 1 ? 8 : 7); ++c) {
                    const auto v = cell(r, c);
                    if (i == 2 && c == 1) { QCOMPARE(v, accounts.at(r - 5)); continue; }
                    const bool calculated = (i == 0 && (c == 5 || c == 6)) || (i == 3 && c == 6)
                        || (i == 2 && (c >= 6 || r == 7 || r == 9 || r == 12));
                    if (calculated) QVERIFY(v.startsWith('='));
                    else QVERIFY(v.isEmpty());
                    if (v.contains('/')) QVERIFY(v.startsWith("=IF("));
                }
            }
            if (i == 0) {
                QCOMPARE(cell(5, 5), "=IF(C5=\"\",\"\",C5-D5)");
                QCOMPARE(cell(10, 6), "=IF(C10>0,D10/C10,\"\")");
                QCOMPARE(cell(11, 3), "=SUM(C5:C10)");
            } else if (i == 1) {
                QCOMPARE(cell(3, 2), "=COUNTIF(G6:G13,\"已完成\")&\" / \"&COUNTA(B6:B13)");
                QCOMPARE(cell(3, 6), "=IF(COUNT(F6:F13),AVERAGE(F6:F13),\"\")");
                QCOMPARE(plan->styleId, "slate-minimal");
            } else if (i == 2) {
                QCOMPARE(cell(7, 2), "=B5-B6");
                QCOMPARE(cell(12, 5), "=E9+E10-E11");
                QCOMPARE(cell(12, 6), "=SUM(B12:E12)");
                QCOMPARE(plan->styleId, "finance-pine");
            } else {
                QCOMPARE(cell(5, 6), "=IF(OR(D5=\"\",E5=\"\"),\"\",D5*E5)");
                QCOMPARE(cell(13, 6), "=SUM(F5:F12)");
            }
            bool hidden = false, frozen = false, accounting = false;
            for (const auto& step : plan->edits) {
                const auto cmd = step.command;
                QVERIFY2(validateCommand(cmd).ok, qPrintable(step.place + validateCommand(cmd).message));
                if (cmd.name == "sheet.view") hidden = !cmd.arguments["gridlines"].toBool(true);
                if (cmd.name == "sheet.freeze") frozen = cmd.arguments["rows"].toInt() == header;
                if (cmd.arguments["borderBottom"] == "double") accounting = true;
            }
            QVERIFY(hidden && frozen);
            if (i == 2) QVERIFY(accounting);
            QCOMPARE(plan->edits.last().command.arguments["pagesWide"].toInt(), 1);
            QVERIFY(plan->edits.last().command.arguments["landscape"].toBool());
        }
        for (const auto& read : QList<QJsonObject>{
                 {{"used", "A1:A1"}, {"formulas", QJsonObject{{"A1", "=IFERROR(A2,\"\")"}}}},
                 {{"used", "A1:A1"}, {"rows", QJsonArray{QJsonValue(QJsonArray{"部门"})}}},
                 {{"truncated", true}}}) {
            const auto blocked = planSheetWish(requests.first(), read, pack);
            QVERIFY(blocked && blocked->edits.isEmpty() && !blocked->notes.isEmpty());
        }
    }

    void sheetWishTotalsOnlyAdditiveColumns()
    {
        const auto& pack = *findStylePack("steady-blue");
        const QJsonObject read{{"used", "A1:E3"}, {"rows", QJsonArray{
            QJsonArray{"编号", "单价(元)", "采购数量(kg)", "毛利率", "金额(元)"},
            QJsonArray{"101", "12", "3", "0.2", "36"},
            QJsonArray{"102", "15", "2", "0.3", "30"}}}};
        QVERIFY(!planSheetWish("在F列加一列“小计(元)”，用公式计算单价乘以采购数量，并在第8行最下面加一行合计", read, pack));
        for (const auto& request : {"一键汇总", "加一行合计"}) {
            const auto plan = planSheetWish(request, read, pack);
            QVERIFY(plan);
            QJsonArray totals;
            for (const auto& edit : plan->edits) {
                if (edit.command.name != "cells.set") continue;
                const auto args = edit.command.arguments;
                QCOMPARE(args["start"].toString(), "A4");
                QVERIFY(totals.isEmpty());
                totals = args["rows"].toArray();
            }
            QCOMPARE(totals, QJsonArray{QJsonValue(QJsonArray{"合计", "", "=SUM(C2:C3)", "", "=SUM(E2:E3)"})});
        }
    }

    void sheetWishTotalsSkipUnitPrices()
    {
        const auto& pack = *findStylePack("steady-blue");
        for (const auto* price : {"进价(元)", "售价", "成本价", "定价", "标价", "报价", "批发价", "零售价"}) {
            const QJsonObject read{{"used", "A1:H3"}, {"rows", QJsonArray{
                QJsonArray{"编号", price, "进货册数", "总价", "总金额", "金额", "小计", "数量"},
                QJsonArray{"101", "12", "3", "36", "36", "36", "36", "3"},
                QJsonArray{"102", "15", "2", "30", "30", "30", "30", "2"}}}};
            const auto plan = planSheetWish("加一行合计", read, pack);
            QVERIFY2(plan && !plan->edits.isEmpty(), price);
            const auto& command = plan->edits.first().command;
            QCOMPARE(command.name, "cells.set");
            QCOMPARE(command.arguments["rows"].toArray(), QJsonArray{QJsonValue(QJsonArray{
                "合计", "", "=SUM(C2:C3)", "=SUM(D2:D3)", "=SUM(E2:E3)", "=SUM(F2:F3)", "=SUM(G2:G3)", "=SUM(H2:H3)"})});
        }
    }

    void sheetWishColumnsAndOrder()
    {
        const auto& pack = *findStylePack("steady-blue");
        QJsonArray rows{QJsonArray{"执行表"}, QJsonArray{"单位：万元"}, QJsonArray{"部门", "销售额", "预算金额", "完成率", "当前状态"},
            QJsonArray{"部门", "1.25", "2", "0.5", "已完成"}, QJsonArray{"", "2", "3", "0.6", "审核中"},
            QJsonArray{"", "3", "4", "0.7", "延期"}, QJsonArray{"", "4", "5", "0.8", "暂停"}, QJsonArray{"合计"}};
        QJsonObject read{{"used", "A1:E8"}, {"rows", rows}};
        for (const auto id : {"academic-three-line", "finance-pine"}) {
            QHash<QString, QJsonObject> byRange;
            for (const auto& step : defaultSheetStyle(read, documentStyle(*findStylePack(id)))) {
                const auto args = step.command.arguments;
                if (step.command.name == "cells.format") byRange.insert(args["range"].toString(), args);
            }
            QCOMPARE(byRange["A2:E2"]["fontSize"].toDouble(), 9.5);
            QCOMPARE(byRange["A2:E2"]["rowHeight"].toInt(), 20);
            QCOMPARE(byRange["B4:C8"]["numberFormat"].toString(), "#,##0.00");
            QCOMPARE(byRange["A8:E8"]["borderTop"].toString(), "thin");
            QCOMPARE(byRange["A8:E8"]["borderBottom"].toString(), "double");
            QCOMPARE(byRange["E4"]["fill"].toString(), "#E6F4EA");
            QCOMPARE(byRange["E5"]["color"].toString(), "#9A6700");
            QCOMPARE(byRange["E6"]["fill"].toString(), "#FCE8E6");
            QCOMPARE(byRange["E7"]["color"].toString(), "#1967D2");
        }
        const auto argsFor = [&](const QString& request, const QString& command) {
            const auto plan = planSheetWish(request, read, pack);
            if (plan) for (const auto& step : plan->edits) if (step.command.name == command) return step.command.arguments;
            return QJsonObject();
        };
        const auto red = argsFor("把金额大于 10 万的标红", "cells.conditionalFormat");
        QCOMPARE(red["range"].toString(), "C4:C7");
        QCOMPARE(red["value"].toString(), "100000");
        QCOMPARE(argsFor("给完成率加上数据条", "cells.conditionalFormat")["range"].toString(), "D4:D7");
        QCOMPARE(argsFor("把预算低于60的标绿", "cells.conditionalFormat")["rule"].toString(), "lessThan");
        QCOMPARE(argsFor("按部门升序、销售额降序排", "cells.sort")["keys"].toArray(), (QJsonArray{"A:asc", "B:desc"}));
        QCOMPARE(argsFor("按金额从高到低排", "cells.sort")["range"].toString(), "A3:E7");
        QCOMPARE(argsFor("画个折线图", "chart.add")["type"].toString(), "line");
        QCOMPARE(argsFor("画个饼图", "chart.add")["type"].toString(), "pie");
        QCOMPARE(argsFor("冻结表头", "sheet.freeze")["rows"].toInt(), 3);
        QCOMPARE(argsFor("冻结前 2 行 1 列", "sheet.freeze")["columns"].toInt(), 1);
        QVERIFY(argsFor("取消冻结", "sheet.freeze")["unfreeze"].toBool());
        const auto duplicate = planSheetWish("一键汇总", read, pack);
        QVERIFY(duplicate && duplicate->edits.isEmpty() && !duplicate->notes.isEmpty());
        const auto compound = planSheetWish("帮我美化一下，冻结首行，把高于 80 的标红，再在下面加个柱状图", read, pack);
        QVERIFY(compound);
        QStringList steps;
        for (const auto& edit : compound->edits) {
            QVERIFY2(validateCommand(edit.command).ok, qPrintable(edit.place));
            steps << edit.command.name;
            if (edit.command.name == "sheet.freeze") QCOMPARE(edit.command.arguments["rows"].toInt(), 1);
            if (edit.command.name == "chart.add") {
                QCOMPARE(edit.command.arguments["placement"].toString(), "below");
                QCOMPARE(edit.command.arguments["colors"].toArray().first().toString(), wordStyleFor(documentStyle(pack)).chartColors.first());
                QCOMPARE(edit.command.arguments["range"].toString(), "A3:A7,B3:B7");
            }
        }
        QCOMPARE(steps.count("sheet.freeze"), 1);
        QCOMPARE(steps.last(6), (QStringList{"sheet.view", "sheet.freeze", "cells.conditionalFormat", "chart.add", "cells.fit", "sheet.printFit"}));
        rows.removeLast();
        read["rows"] = rows;
        read["used"] = "A1:E7";
        const auto total = argsFor("在最下面加一行合计", "cells.set");
        QCOMPARE(total["start"].toString(), "A8");
        auto padded = read;
        padded["used"] = "A1:F8";
        padded["charts"] = QJsonArray{QJsonObject{}};
        auto paddedRows = rows;
        paddedRows.append(QJsonArray{});
        padded["rows"] = paddedRows;
        const auto paddedPlan = planSheetWish("在最下面加一行合计", padded, pack);
        QVERIFY(paddedPlan && !paddedPlan->edits.isEmpty());
        QCOMPARE(paddedPlan->edits.first().command.arguments["start"].toString(), "A8");
        QCOMPARE(total["rows"].toArray().first().toArray().at(1).toString(), "=SUM(B4:B7)");
        QVERIFY(argsFor("在底部加一行平均", "cells.set")["rows"].toArray().first().toArray().at(2).toString().contains("AVERAGE(C4:C7)"));
    }

    void catalogNamesAreUniqueAndDescribed()
    {
        QSet<QString> names;
        for (const CommandSpec& spec : commandCatalog()) {
            QVERIFY2(!names.contains(spec.name), qPrintable(spec.name));
            names.insert(spec.name);
            QVERIFY(!spec.title.isEmpty());
            QVERIFY(!spec.description.isEmpty());
            QVERIFY(findCommand(spec.name) == &spec);
        }
        QVERIFY(findCommand(QStringLiteral("file.delete")) == nullptr);
        // Content changes run in the editor; only the editor can undo them.
        QVERIFY(findCommand(QStringLiteral("text.insert"))->target == CommandTarget::Editor);
        QVERIFY(findCommand(QStringLiteral("text.insert"))->changesDocument);
        QVERIFY(!findCommand(QStringLiteral("selection.getText"))->changesDocument);
    }

    void catalogJsonIsAStrictToolSchema()
    {
        const QJsonArray tools = commandCatalogJson();
        QCOMPARE(tools.size(), commandCatalog().size());
        QJsonObject insert;
        for (const QJsonValue& tool : tools)
            if (tool.toObject().value(QStringLiteral("name")).toString() == QStringLiteral("text.insert"))
                insert = tool.toObject();
        const QJsonObject schema = insert.value(QStringLiteral("inputSchema")).toObject();
        QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
        QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(true), false);
        QCOMPARE(schema.value(QStringLiteral("required")).toArray(), QJsonArray{QStringLiteral("text")});
        const QJsonObject text = schema.value(QStringLiteral("properties")).toObject().value(QStringLiteral("text")).toObject();
        QCOMPARE(text.value(QStringLiteral("maxLength")).toInt(), 20000);
        QCOMPARE(insert.value(QStringLiteral("annotations")).toObject().value(QStringLiteral("readOnlyHint")).toBool(true), false);
    }

    void validationRejectsAnythingOffSchema_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QJsonObject>("arguments");
        QTest::addColumn<QString>("code");
        QTest::newRow("unknown command") << "file.delete" << QJsonObject{} << "unknown_command";
        QTest::newRow("missing text") << "text.insert" << QJsonObject{} << "missing_argument";
        QTest::newRow("empty text") << "text.insert" << QJsonObject{{"text", ""}} << "invalid_argument";
        QTest::newRow("number text") << "text.insert" << QJsonObject{{"text", 5}} << "invalid_argument";
        QTest::newRow("too long") << "text.insert" << QJsonObject{{"text", QString(20001, QLatin1Char('a'))}}
                                  << "argument_too_long";
        QTest::newRow("extra argument") << "edit.undo" << QJsonObject{{"steps", "2"}} << "unknown_argument";
        QTest::newRow("bad kind") << "document.create" << QJsonObject{{"kind", "pdf"}} << "invalid_argument";
    }

    void validationRejectsAnythingOffSchema()
    {
        QFETCH(QString, name);
        QFETCH(QJsonObject, arguments);
        QFETCH(QString, code);
        const CommandOutcome outcome = validateCommand({name, arguments, CommandSource::Assistant});
        QVERIFY(!outcome.ok);
        QCOMPARE(outcome.code, code);
        QVERIFY(!outcome.message.isEmpty());
    }

    void validationAcceptsWellFormedCommands()
    {
        QVERIFY(validateCommand({QStringLiteral("text.insert"), {{QStringLiteral("text"), QString(20000, QLatin1Char('x'))}},
                                 CommandSource::User}).ok);
        QVERIFY(validateCommand({QStringLiteral("document.create"), {{QStringLiteral("kind"), QStringLiteral("text")}},
                                 CommandSource::External}).ok);
        QVERIFY(validateCommand({QStringLiteral("edit.redo"), {}, CommandSource::Unknown}).ok);
    }

    void slashCommandsParseChineseEnglishAndFullWidth()
    {
        QString error;
        auto insert = parseSlashCommand(QStringLiteral("  /插入 你好  世界\n第二行 "), &error);
        QVERIFY(insert.has_value());
        QCOMPARE(insert->name, QStringLiteral("text.insert"));
        QCOMPARE(insert->arguments.value(QStringLiteral("text")).toString(), QStringLiteral("你好  世界\n第二行"));
        QVERIFY(insert->source == CommandSource::User);
        QVERIFY(error.isEmpty());

        QCOMPARE(parseSlashCommand(QStringLiteral("/UNDO"), &error)->name, QStringLiteral("edit.undo"));
        QCOMPARE(parseSlashCommand(QStringLiteral("／重做"), &error)->name, QStringLiteral("edit.redo"));
        const auto create = parseSlashCommand(QStringLiteral("/新建"), &error);
        QCOMPARE(create->arguments.value(QStringLiteral("kind")).toString(), QStringLiteral("text"));
        QCOMPARE(parseSlashCommand(QStringLiteral("/new 表格"), &error)->arguments.value(QStringLiteral("kind")).toString(),
                 QStringLiteral("spreadsheet"));
        for (const auto& command : {parseSlashCommand(QStringLiteral("/命令"), &error), parseSlashCommand(QStringLiteral("/状态"), &error),
                                    parseSlashCommand(QStringLiteral("/保存"), &error), parseSlashCommand(QStringLiteral("/选中"), &error)})
            QVERIFY(command.has_value() && validateCommand(*command).ok);
    }

    void slashErrorsAndPlainTextAreDistinguished()
    {
        QString error;
        QVERIFY(!parseSlashCommand(QStringLiteral("帮我写一段总结"), &error).has_value());
        QVERIFY(error.isEmpty()); // plain text: not a command, not an error
        QVERIFY(!parseSlashCommand(QStringLiteral("/删除"), &error).has_value());
        QVERIFY(error.contains(QStringLiteral("/删除")));
        QVERIFY(!parseSlashCommand(QStringLiteral("/插入"), &error).has_value());
        QVERIFY(!error.isEmpty());
        QVERIFY(!parseSlashCommand(QStringLiteral("/撤销 3"), &error).has_value());
        QVERIFY(!error.isEmpty());
        QVERIFY(!parseSlashCommand(QStringLiteral("/新建 图片"), &error).has_value());
        QVERIFY(!error.isEmpty());
    }

    void sourcesAreNeverGuessed()
    {
        QCOMPARE(sourceName(CommandSource::User), QStringLiteral("user"));
        QCOMPARE(sourceName(CommandSource::Assistant), QStringLiteral("assistant"));
        QCOMPARE(sourceName(CommandSource::External), QStringLiteral("external"));
        QCOMPARE(sourceName(CommandSource::Unknown), QStringLiteral("unknown"));
        QVERIFY(AssistantCommand{}.source == CommandSource::Unknown);
    }

    // --- local AI (Ollama) ---

    void ollamaAddressStaysOnThisComputer()
    {
        ScopedEnvironment own("OPEN_OFFICE_OLLAMA_URL", QByteArray());
        ScopedEnvironment host("OLLAMA_HOST", QByteArray());
        QCOMPARE(OllamaClient::defaultBaseUrl(), QUrl(QStringLiteral("http://127.0.0.1:11434")));
        qputenv("OLLAMA_HOST", "0.0.0.0"); // Ollama's "listen everywhere" is reached locally
        QCOMPARE(OllamaClient::defaultBaseUrl(), QUrl(QStringLiteral("http://127.0.0.1:11434")));
        qputenv("OLLAMA_HOST", "0.0.0.0:8080");
        QCOMPARE(OllamaClient::defaultBaseUrl(), QUrl(QStringLiteral("http://127.0.0.1:8080")));
        qputenv("OLLAMA_HOST", "192.168.1.20:11434"); // another computer: never
        QCOMPARE(OllamaClient::defaultBaseUrl(), QUrl(QStringLiteral("http://127.0.0.1:11434")));
        qputenv("OPEN_OFFICE_OLLAMA_URL", "http://example.com:11434");
        QCOMPARE(OllamaClient::defaultBaseUrl(), QUrl(QStringLiteral("http://127.0.0.1:11434")));
        qputenv("OPEN_OFFICE_OLLAMA_URL", "localhost:12000");
        QCOMPARE(OllamaClient::defaultBaseUrl(), QUrl(QStringLiteral("http://localhost:12000")));
    }

    void modelChoiceFitsThisComputer()
    {
        const qint64 gb = 1LL << 30;
        const auto model = [](const QString& name, double gigabytes, const QString& family, bool tools) {
            LocalModel result;
            result.name = name;
            result.bytes = static_cast<qint64>(gigabytes * (1LL << 30));
            result.family = family;
            result.tools = tools;
            return result;
        };
        const QList<LocalModel> installed{model(QStringLiteral("granite4.1:3b"), 2.1, QStringLiteral("granite"), true),
                                          model(QStringLiteral("gpt-oss:20b"), 13.8, QStringLiteral("gptoss"), true),
                                          model(QStringLiteral("llama3:8b"), 4.7, QStringLiteral("llama"), false),
                                          model(QStringLiteral("nomic-embed-text:latest"), 0.3, QStringLiteral("nomic-bert"), false)};
        const LocalModel qwen8 = model(QStringLiteral("qwen3:8b"), 5.2, QStringLiteral("qwen3"), true);
        const LocalModel qwen4 = model(QStringLiteral("qwen3:4b"), 2.5, QStringLiteral("qwen3"), true);
        // This computer: 32 GB memory, a 12 GB graphics card. gpt-oss does not fit
        // the card and runs mostly on the processor (measured under 1 token/s).
        QCOMPARE(pickInstalledModel(installed, 32 * gb, 12 * gb), QStringLiteral("granite4.1:3b"));
        QCOMPARE(pickInstalledModel(installed + QList<LocalModel>{qwen8}, 32 * gb, 12 * gb), QStringLiteral("qwen3:8b"));
        // A 24 GB card holds gpt-oss: then its size wins over the small model.
        QCOMPARE(pickInstalledModel(installed, 64 * gb, 24 * gb), QStringLiteral("gpt-oss:20b"));
        // No graphics card: small models are the fast ones.
        QCOMPARE(pickInstalledModel(installed + QList<LocalModel>{qwen8, qwen4}, 32 * gb, 0), QStringLiteral("qwen3:4b"));
        QCOMPARE(pickInstalledModel(installed, 16 * gb), QStringLiteral("granite4.1:3b")); // 13.8 GB would not fit
        QCOMPARE(pickInstalledModel({installed[2], installed[3]}, 16 * gb), QStringLiteral("llama3:8b")); // chat only
        QCOMPARE(pickInstalledModel({installed[3]}, 16 * gb), QString()); // embeddings cannot chat
        QCOMPARE(pickInstalledModel({}, 16 * gb), QString());

        QVERIFY(runsSlowly(installed[1], 12 * gb));
        QVERIFY(!runsSlowly(qwen8, 12 * gb));
        QVERIFY(runsSlowly(qwen8, 0)); // on the processor
        QVERIFY(!runsSlowly(qwen4, 0));

        QCOMPARE(recommendDownload(32 * gb, 12 * gb).name, QStringLiteral("qwen3:4b")); // this computer: 4B is the recommendation
        QCOMPARE(recommendDownload(16 * gb, 6 * gb).name, QStringLiteral("qwen3:4b"));
        QCOMPARE(recommendDownload(static_cast<qint64>(15.8 * gb), 0).name, QStringLiteral("qwen3:4b")); // no card
        QCOMPARE(recommendDownload(static_cast<qint64>(7.8 * gb)).name, QStringLiteral("qwen3:4b")); // an "8 GB" laptop
        QCOMPARE(recommendDownload(4 * gb).name, QStringLiteral("qwen3:1.7b"));
        QCOMPARE(recommendDownload(64 * gb).name, QStringLiteral("qwen3:4b"));
        for (const qint64 memory : {4 * gb, 8 * gb, 16 * gb, 32 * gb}) {
            for (const qint64 video : {0LL, 6 * gb, 12 * gb}) {
                // Every recommendation fits and runs quickly, so it is then also picked.
                const ModelRecommendation recommended = recommendDownload(memory, video);
                QVERIFY(recommended.approximateGigabytes * gb < memory * 0.55);
                LocalModel downloaded = model(recommended.name, recommended.approximateGigabytes, QStringLiteral("qwen3"), true);
                QVERIFY2(!runsSlowly(downloaded, video), qPrintable(recommended.name));
                QCOMPARE(pickInstalledModel(installed + QList<LocalModel>{downloaded}, memory, video), recommended.name);
            }
        }
    }

    void failedDownloadsAreExplained()
    {
        const QString fakeIp = QStringLiteral(
            "max retries exceeded: Get \"https://x.r2.cloudflarestorage.com/ollama/...\": redirect target not allowed: "
            "x.r2.cloudflarestorage.com resolves to non-public 198.18.1.56");
        QVERIFY(explainPullError(fakeIp).contains(QStringLiteral("Fake-IP")));
        QVERIFY(explainPullError(fakeIp).contains(QStringLiteral("+.r2.cloudflarestorage.com")));
        QVERIFY(explainPullError(QStringLiteral("write /models/blobs: no space left on device")).contains(QStringLiteral("磁盘")));
        QVERIFY(explainPullError(QStringLiteral("pull model manifest: file does not exist")).contains(QStringLiteral("找不到")));
        QVERIFY(explainPullError(QStringLiteral("dial tcp: i/o timeout")).contains(QStringLiteral("网络")));
        QCOMPARE(explainPullError(QStringLiteral("something else")), QStringLiteral("something else"));
    }

    void stoppingAndReasoningModels()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("gpt-oss:test"), 1.0, QStringLiteral("gptoss"),
                                        {QStringLiteral("completion"), QStringLiteral("tools"), QStringLiteral("thinking")})});
        fake.chats = {FakeOllama::chat({QStringLiteral("{\"corrections\":[]}")}), FakeOllama::chat({QStringLiteral("晚到的回答")})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        LocalAssistant assistant;
        assistant.refresh();
        QTRY_VERIFY(assistant.state() == LocalAiState::Ready);
        QList<QStringList> finished;
        connect(&assistant, &LocalAssistant::taskFinished, this,
                [&finished](const QString& id, const QString& text, bool ok, const QString& error) {
            finished.append({id, text, ok ? QStringLiteral("ok") : QStringLiteral("failed"), error});
        });
        // gpt-oss cannot stop reasoning; a schema-constrained answer stalls it, so none is asked for.
        QVERIFY(assistant.runTask(*findTask(QStringLiteral("proofread")), {QStringLiteral("文档内容"), {}, {}}));
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!fake.chatRequests().first().contains(QStringLiteral("format")));
        QCOMPARE(fake.chatRequests().first().value(QStringLiteral("think")).toString(), QStringLiteral("low"));

        // Stop: the task ends at once, as stopped, and the assistant is ready again.
        QVERIFY(assistant.runTask(*findTask(QStringLiteral("polish")), {QStringLiteral("原文"), {}, {}}));
        assistant.cancel();
        QTRY_COMPARE(finished.size(), 2);
        QCOMPARE(finished[1].at(2), QStringLiteral("failed"));
        QCOMPARE(finished[1].at(3), QStringLiteral("已停止。"));
        QVERIFY(assistant.state() == LocalAiState::Ready);
    }

    void runApiGuards()
    {
        QString error, script;
        const QStringList unsafe{
            "fetch('x')", "window", "document.cookie", "eval('x')", "Function('')",
            "({}).constructor.constructor", "x.__proto__", "x[\"constructor\"]", "x['eval']",
            "AscDesktopEditor", "Asc.editor", "XMLHttpRequest", "WebSocket", "localStorage",
            "\\u0065val", "x['\\x65val']", "setTimeout()", "`${eval(1)}`",
            "while(true) x++;", "for(;;);", "do x++; while(true)", "while (true) {",
            "var s='", "/*", "(]", "  ", "__step()", "arguments", "try {} catch(e) {}",
            "x['con'+'structor']", "x[ /* 注释 */ 'fetch']", "x['__proto__']", "x['window']",
            "x['\\u0065val']", "const { [key]: value } = doc;", "({ 'constructor': 1 })",
            QString(8193, 'x')
        };
        for (const auto& code : unsafe) {
            QVERIFY2(!prepareRunApiScript(code, &script, &error), qPrintable(code.left(80)));
            QVERIFY(!error.isEmpty());
            QVERIFY(!validateCommand({"editor.runApi", {{"summary","修改首段"}, {"code", code}}, CommandSource::External}).ok);
        }
        for (const QString& summary : QStringList{"", "  ", QString(301, QChar(0x5b57))})
            QVERIFY(!validateCommand({"editor.runApi", {{"summary", summary}, {"code","doc.GetElement(0);"}}}).ok);
        const QString text = "doc.GetElement(0).AddText(\"Windows 11 兼容性报告\");"
                             "/* for (;;) { fetch */ // eval\nvar s='while (true) {}'; var t=`window`;";
        QVERIFY2(prepareRunApiScript(text, &script, &error), qPrintable(error));
        QCOMPARE(script, text);
        const QString loops = "while (true) { x++; } for (var i=0;i<10;i++) { doc.GetElement(i); }";
        QVERIFY(prepareRunApiScript(loops, &script, &error));
        QCOMPARE(script, "while (true) {__step(); x++; } for (var i=0;i<10;i++) {__step(); doc.GetElement(i); }");
        QVERIFY(prepareRunApiScript("do {function f(x){return x;} [1].map(x=>{return x;});} while(false);", &script, &error));
        QCOMPARE(script, "do {__step();function f(x){__step();return x;} [1].map(x=>{__step();return x;});} while(false);");
        QVERIFY(prepareRunApiScript("var list = [1, 2]; return list[i];", &script, &error));
        QCOMPARE(script, "var list = [1, 2]; return list[__step.index(i)];");
        QVERIFY(prepareRunApiScript("for (;;) {}", &script, &error));
        QCOMPARE(script, "for (;;) {__step();}");
        QVERIFY(prepareRunApiScript(QString(8192, 'x'), nullptr, &error));
        const AssistantCommand cmd{"editor.runApi", {{"summary","修改首段"}, {"code",text}}, CommandSource::External};
        QVERIFY(validateCommand(cmd).ok);
        QVERIFY(describeCommand(cmd).startsWith("修改首段\n"));
        for (const auto* kind : {"text", "spreadsheet", "presentation"})
            QVERIFY(commandFitsDocument(*externalCommand(cmd.name), kind));
    }

    void runApiExcludedFromLocalModel()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model("qwen3:4b", 2.5, "qwen3", {"completion", "tools"})});
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        LocalAssistant assistant;
        assistant.refresh();
        QTRY_COMPARE(assistant.model(), QString("qwen3:4b"));
        QVERIFY(!assistant.tools().isEmpty());
        QVERIFY(!QJsonDocument(assistant.tools()).toJson().contains("editor_runApi"));
    }

    void nativeWordChartCommand()
    {
        const QJsonArray categories{"engine_contract", "native_ui", "assistant", "cli_test"};
        // 取自 v25-batch-a-1/ctest.log，单位为秒。
        const QJsonObject series{{"name", "耗时"}, {"values", QJsonArray{0.06, 43.82, 18.21, 12.13}}};
        QJsonObject args{{"type", "barHorizontal"}, {"title", "批次 A 测试时间"}, {"categories", categories},
                         {"series", QJsonArray{series}}, {"position", "end"}, {"style", "linear-stripe"},
                         {"colors", QJsonArray{"#4F46E5"}}};
        const auto good = [](const QJsonObject& a) { return validateCommand({"document.addChart", a}).ok; };
        for (const auto* type : {"bar", "barHorizontal", "line", "pie", "doughnut"}) {
            auto a = args;
            a["type"] = type;
            QVERIFY(good(a));
            const QString summary = describeCommand({"document.addChart", a});
            QVERIFY(summary.contains("批次 A 测试时间") && summary.contains("文末") && summary.contains("4 个分类"));
        }
        QVERIFY(describeCommand({"document.addChart", args}).contains("横向条形图"));
        for (const auto* key : {"type", "title", "series", "categories"}) {
            auto a = args;
            a.remove(key);
            QVERIFY(!good(a));
        }
        const auto invalid = [&](const QString& key, const QJsonValue& value) {
            auto a = args;
            a[key] = value;
            return !good(a);
        };
        QVERIFY(invalid("type", "lineNormal") && invalid("position", "cursor") && invalid("title", "  "));
        QVERIFY(invalid("colors", QJsonArray{"red"}) && invalid("style", "unknown") && invalid("unknown", true));
        QVERIFY(invalid("categories", QJsonArray{"engine_contract", " ", "assistant", "cli_test"}));
        QVERIFY(invalid("categories", QJsonArray{"engine_contract", true, "assistant", "cli_test"}));
        QVERIFY(invalid("categories", QJsonArray{"engine_contract"}) && invalid("series", QJsonArray{}));
        auto bad = series;
        bad["name"] = " ";
        QVERIFY(invalid("series", QJsonArray{bad}));
        bad = series;
        bad["values"] = QJsonArray{0.06, 43.82, "18.21", 12.13};
        QVERIFY(invalid("series", QJsonArray{bad}));
        args["type"] = "pie";
        QVERIFY(invalid("series", QJsonArray{series, series}));
        bad["values"] = QJsonArray{0, 0, 0, 0};
        QVERIFY(invalid("series", QJsonArray{bad}));
        bad["values"] = QJsonArray{-1, 0, 0, 0};
        QVERIFY(invalid("series", QJsonArray{bad}));
        for (const auto* key : {"colors", "style", "position"}) args.remove(key);
        QVERIFY(good(args));
        QVERIFY(describeCommand({"document.addChart", args}).contains("当前段落后"));
        QVERIFY(validateCommand({"page.setup", {{"pageBackground", "#FAF7F0"}}}).ok);
        QVERIFY(validateCommand({"text.insert", {{"text", "正文"}, {"pageBackground", "#FAF7F0"}}}).ok);
        QVERIFY(!validateCommand({"page.setup", {{"pageBackground", "invalid"}}}).ok);
    }

    void toolsMirrorTheCommandCatalog()
    {
        LocalAssistant assistant;
        const QJsonArray tools = assistant.tools();
        int forText = 0;
        for (const CommandSpec& spec : commandCatalog()) forText += commandFitsDocument(spec, QStringLiteral("text")) ? 1 : 0;
        QCOMPARE(tools.size(), forText - 2); // 本地模型排除命令列表和高级脚本
        // Each kind of document gets the commands written for it, and the ones for any document.
        const auto names = [&assistant] {
            QStringList list;
            for (const QJsonValue& value : assistant.tools())
                list << value.toObject().value(QStringLiteral("function")).toObject().value(QStringLiteral("name")).toString();
            return list;
        };
        for (auto name : {"page_setup", "document_addChart", "document_headerFooter", "document_insertToc", "document_insertRule",
                          "document_insertBreak", "format_paragraphs", "table_style"}) QVERIFY2(names().contains(name), name);
        QVERIFY(names().contains(QStringLiteral("text_insert")) && !names().contains(QStringLiteral("cells_set")));
        assistant.setDocumentKind(QStringLiteral("spreadsheet"));
        QVERIFY(!names().contains("document_addChart"));
        QVERIFY(names().contains(QStringLiteral("cells_set")) && names().contains(QStringLiteral("sheet_read"))
                && names().contains(QStringLiteral("cells_format")) && names().contains(QStringLiteral("edit_undo"))
                && names().contains(QStringLiteral("document_save")));
        for (const char* name : {"cells_sort", "cells_filter", "cells_clearFilter", "cells_removeDuplicates", "chart_add", "sheet_add", "sheet_rename",
                                 "cells_fit", "sheet_printFit"})
            QVERIFY2(names().contains(QLatin1String(name)), name);
        QVERIFY(!names().contains(QStringLiteral("text_insert")) && !names().contains(QStringLiteral("slide_add")));
        assistant.setDocumentKind(QStringLiteral("presentation"));
        QVERIFY(!names().contains("document_addChart"));
        QVERIFY(names().contains(QStringLiteral("slide_add")) && names().contains(QStringLiteral("slides_read"))
                && !names().contains(QStringLiteral("cells_set")) && !names().contains(QStringLiteral("table_setCell")));
        for (const QJsonValue& value : tools) {
            const QJsonObject function = value.toObject().value(QStringLiteral("function")).toObject();
            QCOMPARE(value.toObject().value(QStringLiteral("type")).toString(), QStringLiteral("function"));
            const QString name = function.value(QStringLiteral("name")).toString();
            QVERIFY2(!name.contains(QLatin1Char('.')), qPrintable(name));
            QVERIFY2(findCommand(LocalAssistant::commandName(name)), qPrintable(name));
            QCOMPARE(function.value(QStringLiteral("parameters")).toObject().value(QStringLiteral("type")).toString(),
                     QStringLiteral("object"));
        }
        QCOMPARE(LocalAssistant::commandName(QStringLiteral("text_insert")), QStringLiteral("text.insert"));
        QCOMPARE(LocalAssistant::commandName(QStringLiteral("file_delete")), QStringLiteral("file_delete")); // refused later
    }

    void spreadsheetAndSlideCommandsAreChecked()
    {
        const auto valid = [](const char* name, const QJsonObject& arguments) {
            return validateCommand({QString::fromLatin1(name), arguments, CommandSource::Assistant}).ok;
        };
        const QJsonArray rows{QJsonArray{QStringLiteral("乘积")}, QJsonArray{QStringLiteral("=A2*B2"), 3}};
        QVERIFY(valid("cells.set", {{QStringLiteral("start"), QStringLiteral("D1")}, {QStringLiteral("rows"), rows}}));
        QVERIFY(!valid("cells.set", {{QStringLiteral("start"), QStringLiteral("第四列")}, {QStringLiteral("rows"), rows}}));
        QVERIFY(!valid("cells.set", {{QStringLiteral("start"), QStringLiteral("D1")}, {QStringLiteral("rows"), QStringLiteral("乘积")}}));
        QVERIFY(!valid("cells.set", {{QStringLiteral("start"), QStringLiteral("D1")}, {QStringLiteral("rows"), QJsonArray{QStringLiteral("不是一行")}}}));
        QJsonArray tooMany;
        for (int i = 0; i < 201; ++i) tooMany.append(QJsonArray{QStringLiteral("x")});
        QVERIFY(!valid("cells.set", {{QStringLiteral("start"), QStringLiteral("A1")}, {QStringLiteral("rows"), tooMany}}));
        QVERIFY(valid("cells.format", {{QStringLiteral("range"), QStringLiteral("A1:D1")}, {QStringLiteral("bold"), true},
                                       {QStringLiteral("fill"), QStringLiteral("#D9E2F3")}, {QStringLiteral("numberFormat"), QStringLiteral("0.00")}}));
        QVERIFY(!valid("cells.format", {{QStringLiteral("range"), QStringLiteral("A1:D1")}})); // which format?
        QVERIFY(!valid("cells.format", {{QStringLiteral("range"), QStringLiteral("A1-D1")}, {QStringLiteral("bold"), true}}));
        QVERIFY(valid("sheet.read", {}) && valid("sheet.read", {{QStringLiteral("range"), QStringLiteral("$A$1:F20")}}));
        QVERIFY(valid("sheet.read", {{QStringLiteral("sheet"), QStringLiteral("名单")}}));
        QVERIFY(valid("cells.set", {{QStringLiteral("start"), QStringLiteral("A1")}, {QStringLiteral("rows"), rows}, {QStringLiteral("sheet"), QStringLiteral("汇总")}}));
        QVERIFY(!valid("cells.set", {{QStringLiteral("start"), QStringLiteral("A1")}, {QStringLiteral("rows"), rows}, {QStringLiteral("sheet"), QStringLiteral("a:b")}}));
        // Sorting, filtering, repeated rows, charts, worksheets.
        QVERIFY(valid("cells.sort", {{QStringLiteral("by"), QStringLiteral("C")}, {QStringLiteral("order"), QStringLiteral("desc")}}));
        QVERIFY(valid("cells.sort", {{QStringLiteral("by"), QStringLiteral("c1")}, {QStringLiteral("range"), QStringLiteral("A1:D9")}, {QStringLiteral("header"), true}}));
        QVERIFY(valid("cells.sort", {{QStringLiteral("by"), QStringLiteral("销售额")}})); // a header is a column too
        QVERIFY(!valid("cells.sort", {{QStringLiteral("by"), QStringLiteral(" ")}}));
        QVERIFY(!valid("cells.sort", {{QStringLiteral("by"), QStringLiteral("C")}, {QStringLiteral("order"), QStringLiteral("down")}}));
        QVERIFY(valid("cells.filter", {{QStringLiteral("column"), QStringLiteral("A")}, {QStringLiteral("values"), QJsonArray{QStringLiteral("华东")}}}));
        QVERIFY(valid("cells.filter", {{QStringLiteral("column"), QStringLiteral("C")}, {QStringLiteral("condition"), QStringLiteral(">= 1000")}}));
        QVERIFY(valid("cells.filter", {{QStringLiteral("column"), QStringLiteral("C")}, {QStringLiteral("top"), 3}}));
        QVERIFY(!valid("cells.filter", {{QStringLiteral("column"), QStringLiteral("A")}}));                       // which rows?
        QVERIFY(!valid("cells.filter", {{QStringLiteral("column"), QStringLiteral("C")}, {QStringLiteral("condition"), QStringLiteral("大于1000")}}));
        QVERIFY(!valid("cells.filter", {{QStringLiteral("column"), QStringLiteral("C")}, {QStringLiteral("top"), 3},
                                        {QStringLiteral("condition"), QStringLiteral(">1")}}));                     // one way only
        QVERIFY(valid("cells.clearFilter", {}));
        QVERIFY(valid("cells.removeDuplicates", {{QStringLiteral("columns"), QJsonArray{QStringLiteral("A"), QStringLiteral("B")}}}));
        QVERIFY(valid("cells.removeDuplicates", {{QStringLiteral("columns"), QJsonArray{QStringLiteral("姓名")}}}));
        QVERIFY(valid("chart.add", {{QStringLiteral("range"), QStringLiteral("A1:A9, C1:C9")}, {QStringLiteral("type"), QStringLiteral("pie")}}));
        QVERIFY(!valid("chart.add", {{QStringLiteral("range"), QStringLiteral("A1:A9;C1:C9")}}));
        QVERIFY(!valid("chart.add", {{QStringLiteral("range"), QStringLiteral("A1:C9")}, {QStringLiteral("type"), QStringLiteral("radar")}}));
        QVERIFY(valid("sheet.add", {{QStringLiteral("name"), QStringLiteral("汇总")}}));
        QVERIFY(!valid("sheet.add", {{QStringLiteral("name"), QStringLiteral("a/b")}}));
        QVERIFY(!valid("sheet.add", {{QStringLiteral("name"), QString(32, QLatin1Char('x'))}}));
        QVERIFY(valid("sheet.rename", {{QStringLiteral("name"), QStringLiteral("明细")}, {QStringLiteral("sheet"), QStringLiteral("销售明细")}}));
        QVERIFY(!commandFitsDocument(*findCommand(QStringLiteral("chart.add")), QStringLiteral("text")));
        QVERIFY(valid("slide.add", {{QStringLiteral("title"), QStringLiteral("项目进度")},
                                    {QStringLiteral("points"), QJsonArray{QStringLiteral("需求已完成"), QStringLiteral("开发进行中")}}}));
        QVERIFY(!valid("slide.add", {{QStringLiteral("points"), QJsonArray{QStringLiteral("没有标题")}}}));
        QVERIFY(valid("slide.setText", {{QStringLiteral("slide"), 2}, {QStringLiteral("part"), QStringLiteral("title")}, {QStringLiteral("text"), QStringLiteral("新标题")}}));
        QVERIFY(!valid("slide.setText", {{QStringLiteral("slide"), 2}, {QStringLiteral("part"), QStringLiteral("title")}})); // text or points
        QVERIFY(!valid("slide.setText", {{QStringLiteral("slide"), 2}, {QStringLiteral("part"), QStringLiteral("body")}, {QStringLiteral("text"), QStringLiteral("a")},
                                         {QStringLiteral("points"), QJsonArray{QStringLiteral("b")}}}));
        // Which documents they are for.
        QVERIFY(commandFitsDocument(*findCommand(QStringLiteral("cells.set")), QStringLiteral("spreadsheet")));
        QVERIFY(!commandFitsDocument(*findCommand(QStringLiteral("cells.set")), QStringLiteral("text")));
        QVERIFY(!commandFitsDocument(*findCommand(QStringLiteral("text.insert")), QStringLiteral("presentation")));
        QVERIFY(commandFitsDocument(*findCommand(QStringLiteral("edit.undo")), QStringLiteral("presentation")));
        QVERIFY(commandFitsDocument(*findCommand(QStringLiteral("document.save")), QStringLiteral("spreadsheet")));
        QVERIFY(commandFitsDocument(*findCommand(QStringLiteral("text.insert")), QString())); // no document yet: as text
        // What the person reads before 执行.
        QCOMPARE(describeCommand({QStringLiteral("cells.set"), {{QStringLiteral("start"), QStringLiteral("d1")}, {QStringLiteral("rows"), rows}},
                                  CommandSource::Assistant}),
                 QStringLiteral("从 D1 开始写入 2 行 × 2 列（含 1 个公式）："));
        QCOMPARE(describeCommand({QStringLiteral("cells.format"), {{QStringLiteral("range"), QStringLiteral("a1:d1")}, {QStringLiteral("bold"), true},
                                                                 {QStringLiteral("borders"), true}}, CommandSource::Assistant}),
                 QStringLiteral("A1:D1：加粗、加细边框"));
        const auto said = [](const char* name, const QJsonObject& arguments) {
            return describeCommand({QString::fromLatin1(name), arguments, CommandSource::Assistant});
        };
        QCOMPARE(said("cells.sort", {{QStringLiteral("by"), QStringLiteral("c")}, {QStringLiteral("order"), QStringLiteral("desc")}}),
                 QStringLiteral("整张表按 C 列从大到小排序（表头不动）"));
        QCOMPARE(said("cells.sort", {{QStringLiteral("by"), QStringLiteral("$C1")}, {QStringLiteral("range"), QStringLiteral("a1:d9")},
                                     {QStringLiteral("sheet"), QStringLiteral("名单")}}),
                 QStringLiteral("工作表“名单”：A1:D9 按 C 列从小到大排序（表头不动）"));
        QCOMPARE(said("cells.sort", {{QStringLiteral("by"), QStringLiteral("销售额")}, {QStringLiteral("order"), QStringLiteral("desc")}}),
                 QStringLiteral("整张表按“销售额”列从大到小排序（表头不动）"));
        QCOMPARE(said("cells.filter", {{QStringLiteral("column"), QStringLiteral("A")},
                                       {QStringLiteral("values"), QJsonArray{QStringLiteral("华东"), QStringLiteral("华南")}}}),
                 QStringLiteral("筛选：只显示 A 列是“华东”“华南”的行（其余的隐藏，不删除）"));
        QCOMPARE(said("cells.filter", {{QStringLiteral("column"), QStringLiteral("C")}, {QStringLiteral("condition"), QStringLiteral(">1000")}}),
                 QStringLiteral("筛选：只显示 C 列 >1000 的行（其余的隐藏，不删除）"));
        QCOMPARE(said("cells.filter", {{QStringLiteral("column"), QStringLiteral("区域")}, {QStringLiteral("condition"), QStringLiteral("=华东")}}),
                 QStringLiteral("筛选：只显示“区域”列是“华东”的行（其余的隐藏，不删除）"));
        QCOMPARE(said("cells.filter", {{QStringLiteral("column"), QStringLiteral("A")}, {QStringLiteral("condition"), QStringLiteral("<>华北")}}),
                 QStringLiteral("筛选：只显示 A 列不是“华北”的行（其余的隐藏，不删除）"));
        QCOMPARE(said("cells.filter", {{QStringLiteral("column"), QStringLiteral("C")}, {QStringLiteral("top"), 3}}),
                 QStringLiteral("筛选：只显示 C 列最大的 3 行（其余的隐藏，不删除）"));
        QCOMPARE(said("cells.removeDuplicates", {{QStringLiteral("columns"), QJsonArray{QStringLiteral("a"), QStringLiteral("B")}}}),
                 QStringLiteral("删除整张表里重复的行，只比较 A 列、B 列（每组留第一行，表头不动）"));
        QCOMPARE(said("chart.add", {{QStringLiteral("range"), QStringLiteral("a1:a9, c1:c9")}, {QStringLiteral("title"), QStringLiteral("各区域销售额")}}),
                 QStringLiteral("用 A1:A9、C1:C9 的数据插一张柱形图，标题“各区域销售额”"));
        QCOMPARE(said("sheet.add", {{QStringLiteral("name"), QStringLiteral("汇总")}}), QStringLiteral("新建工作表“汇总”"));
        QCOMPARE(said("sheet.rename", {{QStringLiteral("name"), QStringLiteral("明细")}, {QStringLiteral("sheet"), QStringLiteral("销售明细")}}),
                 QStringLiteral("把工作表“销售明细”改名为“明细”"));
        QCOMPARE(said("cells.clearFilter", {}), QStringLiteral("取消筛选，显示所有行"));
        // Widths that fit, wrapping, banded rows, borders in a colour (2026-12-01 screenshot).
        QVERIFY(valid("cells.fit", {}) && valid("cells.fit", {{QStringLiteral("range"), QStringLiteral("A1:B8")}}));
        QVERIFY(valid("cells.format", {{QStringLiteral("range"), QStringLiteral("A1:B8")}, {QStringLiteral("wrap"), true}}));
        QVERIFY(valid("cells.format", {{QStringLiteral("range"), QStringLiteral("A2:B8")}, {QStringLiteral("bandFill"), QStringLiteral("#EEF3FA")}}));
        QVERIFY(!valid("cells.format", {{QStringLiteral("range"), QStringLiteral("A1:B8")}, {QStringLiteral("borderColor"), QStringLiteral("#BFBFBF")}})); // a colour of what?
        QCOMPARE(said("cells.fit", {}), QStringLiteral("把整张表的列宽调整到能放下内容"));
        QCOMPARE(said("cells.fit", {{QStringLiteral("range"), QStringLiteral("a1:b8")}}), QStringLiteral("把 A1:B8 的列宽调整到能放下内容"));
        QCOMPARE(said("cells.format", {{QStringLiteral("range"), QStringLiteral("a1:b8")}, {QStringLiteral("borders"), true},
                                       {QStringLiteral("borderColor"), QStringLiteral("#BFBFBF")}, {QStringLiteral("wrap"), true}}),
                 QStringLiteral("A1:B8：加细边框（#BFBFBF）、自动换行"));
        QCOMPARE(said("cells.format", {{QStringLiteral("range"), QStringLiteral("a2:b8")}, {QStringLiteral("bandFill"), QStringLiteral("#EEF3FA")}}),
                 QStringLiteral("A2:B8：隔行底色 #EEF3FA"));
        // Tier A (2026-12-06): row heights, vertical alignment, fonts, merging, single sides, printing.
        QVERIFY(valid("cells.format", {{QStringLiteral("range"), QStringLiteral("A1:G1")}, {QStringLiteral("merge"), true}}));
        QVERIFY(valid("cells.format", {{QStringLiteral("range"), QStringLiteral("A2:G7")}, {QStringLiteral("rowHeight"), 22},
                                       {QStringLiteral("verticalAlign"), QStringLiteral("center")}, {QStringLiteral("font"), QStringLiteral("SimHei")}}));
        QVERIFY(valid("cells.format", {{QStringLiteral("range"), QStringLiteral("A2:G2")}, {QStringLiteral("borderTop"), QStringLiteral("medium")}}));
        QVERIFY(!valid("cells.format", {{QStringLiteral("range"), QStringLiteral("A2:G2")}, {QStringLiteral("borderTop"), QStringLiteral("dotted")}}));
        QVERIFY(!valid("cells.format", {{QStringLiteral("range"), QStringLiteral("A2:G2")}, {QStringLiteral("rowHeight"), 500}}));
        QVERIFY(!valid("cells.format", {{QStringLiteral("range"), QStringLiteral("A2:G2")}, {QStringLiteral("verticalAlign"), QStringLiteral("middle")}}));
        QVERIFY(valid("sheet.printFit", {}) && valid("sheet.printFit", {{QStringLiteral("pagesWide"), 0}}));
        QVERIFY(!valid("sheet.printFit", {{QStringLiteral("pagesWide"), 11}}));
        QCOMPARE(said("cells.format", {{QStringLiteral("range"), QStringLiteral("a1:g1")}, {QStringLiteral("merge"), true}, {QStringLiteral("font"), QStringLiteral("SimHei")},
                                       {QStringLiteral("rowHeight"), 30}, {QStringLiteral("verticalAlign"), QStringLiteral("center")}}),
                 QStringLiteral("A1:G1：字体 SimHei、垂直居中、行高 30 磅、合并成一格"));
        QCOMPARE(said("cells.format", {{QStringLiteral("range"), QStringLiteral("a2:g7")}, {QStringLiteral("borders"), false},
                                       {QStringLiteral("borderTop"), QStringLiteral("medium")}, {QStringLiteral("borderBottom"), QStringLiteral("thin")},
                                       {QStringLiteral("borderInsideH"), QStringLiteral("thin")}, {QStringLiteral("borderColor"), QStringLiteral("#262626")}}),
                 QStringLiteral("A2:G7：去掉边框、上边中线、下边细线、内部横线细线（#262626）"));
        QCOMPARE(said("sheet.printFit", {}), QStringLiteral("打印时把所有列缩到 1 页宽"));
        QCOMPARE(said("sheet.printFit", {{QStringLiteral("pagesWide"), 0}}), QStringLiteral("取消打印缩放（按 100% 打印）"));
        // "美化表格": the program's plan in the look the weights chose.
        QJsonArray bookRows{QJsonValue(QJsonArray{QStringLiteral("名称"), QStringLiteral("内容")})};
        for (int i = 0; i < 7; ++i) bookRows.append(QJsonArray{QStringLiteral("《书%1》").arg(i), QStringLiteral("说明")});
        const QJsonObject books{{QStringLiteral("sheet"), QStringLiteral("书目")}, {QStringLiteral("range"), QStringLiteral("A1:B8")},
                                {QStringLiteral("used"), QStringLiteral("A1:B8")}, {QStringLiteral("rows"), bookRows}};
        const DocumentStyle blue = documentStyle(*findStylePack(QStringLiteral("steady-blue"))); // solid header, banded
        const QList<PlannedEdit> look = defaultSheetStyle(books, blue);
        QCOMPARE(look.size(), 9);
        QCOMPARE(look[0].command.arguments.value(QStringLiteral("range")).toString(), QStringLiteral("A1:B8"));
        QVERIFY(!look[0].command.arguments.value(QStringLiteral("borders")).toBool(true));
        QCOMPARE(look[0].command.arguments.value(QStringLiteral("borderColor")).toString(), blue.palette.border);
        QCOMPARE(look[0].command.arguments.value(QStringLiteral("fontSize")).toInt(), 10);
        // Tier A (2026-12-06): the pack's body font, rows with room, text centred top to bottom.
        QCOMPARE(look[0].command.arguments.value(QStringLiteral("font")).toString(), QStringLiteral("Microsoft YaHei"));
        QCOMPARE(look[0].command.arguments.value(QStringLiteral("rowHeight")).toInt(), 22);
        QCOMPARE(look[0].command.arguments.value(QStringLiteral("verticalAlign")).toString(), QStringLiteral("center"));
        QCOMPARE(look[1].command.arguments.value(QStringLiteral("range")).toString(), QStringLiteral("A1:B1"));
        QCOMPARE(look[1].command.arguments.value(QStringLiteral("fill")).toString(), blue.palette.primary);
        QCOMPARE(look[1].command.arguments.value(QStringLiteral("color")).toString(), QStringLiteral("#FFFFFF"));
        QCOMPARE(look[1].command.arguments.value(QStringLiteral("font")).toString(), blue.pack.headingFont);
        QCOMPARE(look[1].command.arguments.value(QStringLiteral("rowHeight")).toInt(), 26);
        QCOMPARE(look[1].command.arguments.value(QStringLiteral("borderColor")).toString(), blue.palette.primary); // one dark band
        QCOMPARE(look[2].command.arguments.value(QStringLiteral("bandFill")).toString(), blue.palette.tint);
        QCOMPARE(look[2].command.arguments.value(QStringLiteral("range")).toString(), QStringLiteral("A2:B8"));
        QCOMPARE(look[3].command.arguments.value(QStringLiteral("range")).toString(), QStringLiteral("B2:B8")); // short labels: centred
        QCOMPARE(look[3].command.arguments.value(QStringLiteral("align")).toString(), QStringLiteral("center"));
        QCOMPARE(look[4].command.arguments.value(QStringLiteral("range")).toString(), QStringLiteral("A2:A8")); // the first column: left
        QCOMPARE(look[4].command.arguments.value(QStringLiteral("align")).toString(), QStringLiteral("left"));
        QCOMPARE(look[5].command.name, "sheet.view");
        QCOMPARE(look[5].command.arguments["gridlines"].toBool(true), false);
        QCOMPARE(look[6].command.name, "sheet.freeze");
        QCOMPARE(look[6].command.arguments["rows"].toInt(), 1);
        QCOMPARE(look[7].command.name, QStringLiteral("cells.fit"));
        QCOMPARE(look[8].command.name, QStringLiteral("sheet.printFit"));
        QCOMPARE(look[8].command.arguments.value(QStringLiteral("pagesWide")).toInt(), 1);
        for (const PlannedEdit& edit : look) QVERIFY2(validateCommand(edit.command).ok, qPrintable(edit.place));
        const DocumentStyle academicLook = documentStyle(*findStylePack(QStringLiteral("academic-three-line")));
        const QList<PlannedEdit> lines = defaultSheetStyle(books, academicLook);
        QCOMPARE(lines.size(), 8); // no banding
        // 旧三线风格也保留极细水平行分隔。
        QVERIFY(!lines[0].command.arguments.value(QStringLiteral("borders")).toBool() && lines[0].command.arguments.contains(QStringLiteral("borders")));
        QCOMPARE(lines[0].command.arguments.value(QStringLiteral("borderBottom")).toString(), QStringLiteral("medium"));
        QVERIFY(!lines[0].command.arguments.contains(QStringLiteral("borderInsideV")) && lines[0].command.arguments.value("borderInsideH") == "thin");
        QVERIFY(lines[1].command.arguments.value(QStringLiteral("bold")).toBool());
        QCOMPARE(lines[1].command.arguments.value(QStringLiteral("fill")).toString(), QStringLiteral("none"));
        QCOMPARE(lines[1].command.arguments.value(QStringLiteral("borderTop")).toString(), QStringLiteral("medium"));
        QCOMPARE(lines[1].command.arguments.value(QStringLiteral("borderBottom")).toString(), QStringLiteral("thin"));
        QCOMPARE(lines[1].command.arguments.value(QStringLiteral("color")).toString(), academicLook.palette.ink);
        for (const PlannedEdit& edit : lines) QVERIFY2(validateCommand(edit.command).ok, qPrintable(edit.place));
        // A light header: horizontal lines only, and a rule under the last row.
        const DocumentStyle slateLook = documentStyle(*findStylePack(QStringLiteral("slate-minimal")));
        const QList<PlannedEdit> light = defaultSheetStyle(books, slateLook);
        QCOMPARE(light[0].command.arguments.value(QStringLiteral("borderInsideH")).toString(), QStringLiteral("thin"));
        QVERIFY(!light[0].command.arguments.value(QStringLiteral("borders")).toBool());
        bool ruled = false;
        for (const PlannedEdit& edit : light)
            ruled = ruled || (edit.command.arguments.value(QStringLiteral("range")).toString() == QStringLiteral("A8:B8")
                              && edit.command.arguments.value(QStringLiteral("borderBottom")).toString() == QStringLiteral("medium")
                              && edit.command.arguments.value(QStringLiteral("borderColor")).toString() == slateLook.palette.primary);
        QVERIFY(ruled);
        QVERIFY(defaultSheetStyle({{QStringLiteral("used"), QStringLiteral("A1:A1")}, {QStringLiteral("rows"), QJsonArray{QJsonArray{QString()}}}},
                                  blue).isEmpty()); // an empty sheet
        // A title above the table, a total row, dates, rates and amounts (the round-2 sample,
        // as sheet.read gives it: raw values, dates as serials, formulas aside).
        const QJsonObject costs{
            {QStringLiteral("range"), QStringLiteral("A1:G7")}, {QStringLiteral("used"), QStringLiteral("A1:G7")},
            {QStringLiteral("rows"), QJsonArray{
                QJsonArray{QStringLiteral("2026 年第三季度各部门费用统计"), QString(), QString(), QString(), QString(), QString(), QString()},
                QJsonArray{QStringLiteral("部门"), QStringLiteral("负责人"), QStringLiteral("预算（元）"), QStringLiteral("实际支出（元）"),
                           QStringLiteral("执行率"), QStringLiteral("截止日期"), QStringLiteral("备注")},
                QJsonArray{QStringLiteral("市场部"), QStringLiteral("王敏"), QStringLiteral("1310000"), QStringLiteral("1286000"),
                           QStringLiteral("0.981679389312977"), QStringLiteral("46295"), QStringLiteral("线上投放超支")},
                QJsonArray{QStringLiteral("销售部"), QStringLiteral("李强"), QStringLiteral("860000"), QStringLiteral("812500.5"),
                           QStringLiteral("0.944768023255814"), QStringLiteral("46295"), QString()},
                QJsonArray{QStringLiteral("研发部"), QStringLiteral("张伟"), QStringLiteral("2450000"), QStringLiteral("2398760"),
                           QStringLiteral("0.9790857142857143"), QStringLiteral("46293"), QStringLiteral("部分合同顺延到第四季度")},
                QJsonArray{QStringLiteral("人事部"), QStringLiteral("刘洋"), QStringLiteral("320000"), QStringLiteral("301200"),
                           QStringLiteral("0.94125"), QStringLiteral("46290"), QString()},
                QJsonArray{QStringLiteral("合计"), QString(), QStringLiteral("4940000"), QStringLiteral("4798460.5"), QStringLiteral("0.97134"),
                           QString(), QString()}}},
            {QStringLiteral("formulas"), QJsonObject{{QStringLiteral("E3"), QStringLiteral("=D3/C3")}, {QStringLiteral("E4"), QStringLiteral("=D4/C4")},
                                                     {QStringLiteral("E5"), QStringLiteral("=D5/C5")}, {QStringLiteral("E6"), QStringLiteral("=D6/C6")},
                                                     {QStringLiteral("C7"), QStringLiteral("=SUM(C3:C6)")}, {QStringLiteral("D7"), QStringLiteral("=SUM(D3:D6)")},
                                                     {QStringLiteral("E7"), QStringLiteral("=D7/C7")}}}};
        const QList<PlannedEdit> costLook = defaultSheetStyle(costs, blue);
        const auto at = [&](const QString& range) {
            for (const PlannedEdit& edit : costLook)
                if (edit.command.arguments.value(QStringLiteral("range")).toString() == range) return edit.command.arguments;
            return QJsonObject();
        };
        QCOMPARE(costLook.size(), 15);
        QCOMPARE(costLook.first().command.arguments.value(QStringLiteral("range")).toString(), QStringLiteral("A1:G1")); // the title
        QCOMPARE(at(QStringLiteral("A1:G1")).value(QStringLiteral("fontSize")).toInt(), 14);
        QVERIFY(at(QStringLiteral("A1:G1")).value(QStringLiteral("merge")).toBool()); // across the table, placed as the pack's titles
        QCOMPARE(at(QStringLiteral("A1:G1")).value(QStringLiteral("align")).toString(), blue.pack.titleAlign);
        QCOMPARE(at(QStringLiteral("A1:G1")).value(QStringLiteral("rowHeight")).toInt(), 30);
        QVERIFY(at(QStringLiteral("A1:G1")).value("fill") == blue.palette.primary && !at(QStringLiteral("A1:G1")).value(QStringLiteral("borders")).toBool());
        QVERIFY(!at(QStringLiteral("A2:G7")).value(QStringLiteral("borders")).toBool(true)); // lines from the header down
        QCOMPARE(at(QStringLiteral("A2:G2")).value(QStringLiteral("fill")).toString(), blue.palette.primary); // the real header
        QCOMPARE(at(QStringLiteral("A3:G6")).value(QStringLiteral("bandFill")).toString(), blue.palette.tint); // bands stop above the total
        QCOMPARE(at(QStringLiteral("F3:F7")).value(QStringLiteral("numberFormat")).toString(), QStringLiteral("yyyy-mm-dd"));
        QCOMPARE(at(QStringLiteral("E3:E7")).value(QStringLiteral("numberFormat")).toString(), QStringLiteral("0.0%"));
        QCOMPARE(at(QStringLiteral("C3:D7")).value(QStringLiteral("numberFormat")).toString(), QStringLiteral("#,##0.00"));
        QCOMPARE(at(QStringLiteral("B3:B7")).value(QStringLiteral("align")).toString(), QStringLiteral("center"));
        QCOMPARE(at(QStringLiteral("A3:A7")).value(QStringLiteral("align")).toString(), QStringLiteral("left"));
        QCOMPARE(at(QStringLiteral("G3:G7")).value(QStringLiteral("align")).toString(), QStringLiteral("left"));
        QVERIFY(at(QStringLiteral("A7:G7")).value(QStringLiteral("bold")).toBool()); // the total row
        QCOMPARE(at(QStringLiteral("A7:G7")).value(QStringLiteral("fill")).toString(), blue.palette.tintStrong);
        QCOMPARE(at(QStringLiteral("A7:G7")).value(QStringLiteral("rowHeight")).toInt(), 26);
        QCOMPARE(at(QStringLiteral("A7:G7")).value(QStringLiteral("borderTop")).toString(), QStringLiteral("thin"));
        QCOMPARE(costLook[costLook.size() - 2].command.name, QStringLiteral("cells.fit"));
        QCOMPARE(costLook[costLook.size() - 2].command.arguments.value(QStringLiteral("range")).toString(), QStringLiteral("A2:G7")); // the title left out
        QCOMPARE(costLook.last().command.name, QStringLiteral("sheet.printFit"));
        // A title wider than the table is not merged (a merged cell cuts it off).
        QJsonObject narrow = costs;
        QJsonArray narrowRows = costs.value(QStringLiteral("rows")).toArray();
        QJsonArray titleCells = narrowRows[0].toArray();
        titleCells[0] = QStringLiteral("这是一个非常非常长的总标题，比下面整张表格的宽度还要长出很多很多很多很多很多很多很多很多很多很多很多");
        narrowRows[0] = titleCells;
        narrow.insert(QStringLiteral("rows"), narrowRows);
        const QList<PlannedEdit> narrowLook = defaultSheetStyle(narrow, blue);
        QVERIFY(!narrowLook.first().command.arguments.contains(QStringLiteral("merge")));
        QCOMPARE(narrowLook.first().command.arguments.value(QStringLiteral("align")).toString(), QStringLiteral("left"));
        for (const PlannedEdit& edit : costLook) QVERIFY2(validateCommand(edit.command).ok, qPrintable(edit.place));
        // A year or a code is no amount; a lone first cell over a narrow table is no title.
        QJsonObject years = costs;
        QJsonArray yearRows = costs.value(QStringLiteral("rows")).toArray();
        QJsonArray names = yearRows[1].toArray();
        names[2] = QStringLiteral("年份");
        yearRows[1] = names;
        years.insert(QStringLiteral("rows"), yearRows);
        QVERIFY(at(QStringLiteral("C3:D7")).contains(QStringLiteral("numberFormat")));
        bool yearFormatted = false;
        for (const PlannedEdit& edit : defaultSheetStyle(years, blue))
            yearFormatted = yearFormatted || (edit.command.arguments.value(QStringLiteral("range")).toString().startsWith(QStringLiteral("C3"))
                                              && edit.command.arguments.contains(QStringLiteral("numberFormat")));
        QVERIFY(!yearFormatted);
        // After a change: a sentence or two, never the table again.
        QCOMPARE(briefRemark(QStringLiteral("已加边框和深灰色字体。\n\n| 名称 | 内容 |\n|---|---|\n| 《史记》 | 司马迁著 |\n\n（表格更清晰了。）")),
                 QStringLiteral("已加边框和深灰色字体。\n（表格更清晰了。）"));
        QCOMPARE(briefRemark(QStringLiteral("| a |\n|---|")), QStringLiteral("改好了，可以撤销。"));
        QCOMPARE(filterValues({{QStringLiteral("condition"), QStringLiteral("=华东")}}), QStringList{QStringLiteral("华东")});
        QCOMPARE(filterValues({{QStringLiteral("condition"), QStringLiteral("<> 华北")}}), QStringList{QStringLiteral("华北")});
        QVERIFY(filterValues({{QStringLiteral("condition"), QStringLiteral(">1300")}}).isEmpty()
                && filterValues({{QStringLiteral("condition"), QStringLiteral("=1200")}}).isEmpty());
        QCOMPARE(filterValues({{QStringLiteral("values"), QJsonArray{QStringLiteral("华东"), QStringLiteral("华南")}}}),
                 (QStringList{QStringLiteral("华东"), QStringLiteral("华南")}));
        QVERIFY(lookRequest(QStringLiteral("美化一下这个表格")) && lookRequest(QStringLiteral("帮我把表格弄好看点"))
                && lookRequest(QStringLiteral("优化一下样式")) && !lookRequest(QStringLiteral("按销售额排序")));
        QCOMPARE(describeCommand({QStringLiteral("slide.add"), {{QStringLiteral("title"), QStringLiteral("项目进度")},
                                                               {QStringLiteral("points"), QJsonArray{QStringLiteral("a"), QStringLiteral("b")}}},
                                  CommandSource::Assistant}),
                 QStringLiteral("在当前页后面加一页幻灯片：标题“项目进度”，2 个要点"));
        QCOMPARE(describeCommand({QStringLiteral("slide.setText"), {{QStringLiteral("slide"), 3}, {QStringLiteral("part"), QStringLiteral("body")},
                                                                   {QStringLiteral("points"), QJsonArray{QStringLiteral("甲"), QStringLiteral("乙")}}},
                                  CommandSource::Assistant}),
                 QStringLiteral("把第 3 页的正文改为：甲 / 乙"));
        // A header and its formulas one row too low go where the formulas refer to.
        const auto rowsOf = [](std::initializer_list<const char*> cells) {
            QJsonArray rows;
            for (const char* cell : cells) rows.append(QJsonArray{QString::fromUtf8(cell)});
            return rows;
        };
        QCOMPARE(alignedFormulaStart(QStringLiteral("D2"), rowsOf({"乘积", "=A2*B2", "=A3*B3"})), QStringLiteral("D1"));
        QCOMPARE(alignedFormulaStart(QStringLiteral("D1"), rowsOf({"乘积", "=A2*B2", "=A3*B3"})), QStringLiteral("D1"));
        QCOMPARE(alignedFormulaStart(QStringLiteral("d1"), rowsOf({"=A2*B2", "=A3*B3"})), QStringLiteral("D2")); // one too high
        QCOMPARE(alignedFormulaStart(QStringLiteral("D2"), rowsOf({"乘积", "=A2*B2", "=SUM(D2:D3)"})), QStringLiteral("D1"));
        QCOMPARE(alignedFormulaStart(QStringLiteral("D3"), rowsOf({"=D2+B3", "=D3+B4"})), QStringLiteral("D3")); // running sums stay
        QCOMPARE(alignedFormulaStart(QStringLiteral("E5"), rowsOf({"=$B$2*C5"})), QStringLiteral("E5"));       // two rows: no say
        QCOMPARE(alignedFormulaStart(QStringLiteral("D2"), rowsOf({"=LOG10(A1)"})), QStringLiteral("D1"));   // LOG10 is no cell
        QCOMPARE(alignedFormulaStart(QStringLiteral("A1"), rowsOf({"=A0"})), QStringLiteral("A1"));
        QCOMPARE(alignedFormulaStart(QStringLiteral("D2"), rowsOf({"总计", "说明"})), QStringLiteral("D2"));
        // The columns the person named win over the ones a model miscounted.
        const QJsonObject sales{{QStringLiteral("sheet"), QStringLiteral("销售明细")},
                                {QStringLiteral("sheets"), QJsonArray{QStringLiteral("销售明细"), QStringLiteral("名单")}},
                                {QStringLiteral("range"), QStringLiteral("A1:D3")},
                                {QStringLiteral("rows"), QJsonArray{
                                    QJsonArray{QStringLiteral("区域"), QStringLiteral("月份"), QStringLiteral("销售额"), QStringLiteral("成本")},
                                    QJsonArray{QStringLiteral("华东"), QStringLiteral("1月"), QStringLiteral("1200"), QStringLiteral("800")},
                                    QJsonArray{QStringLiteral("华北"), QStringLiteral("1月"), QStringLiteral("950"), QStringLiteral("600")}}}};
        QCOMPARE(sheetColumnFor(QStringLiteral("按销售额从高到低排序"), sales, QStringLiteral("D")), QStringLiteral("C"));
        QCOMPARE(sheetColumnFor(QStringLiteral("按销售额从高到低排序"), sales, QStringLiteral("C")), QStringLiteral("C"));
        QCOMPARE(sheetColumnFor(QStringLiteral("按销售额从高到低排序"), sales, QStringLiteral("销售额")), QStringLiteral("销售额"));
        QCOMPARE(sheetColumnFor(QStringLiteral("按销售额和成本排序"), sales, QStringLiteral("D")), QStringLiteral("D")); // two named: no say
        QCOMPARE(sheetColumnFor(QStringLiteral("按月排序"), sales, QStringLiteral("B")), QStringLiteral("B"));
        QCOMPARE(sheetColumnFor(QStringLiteral("只显示华东的数据"), sales, QStringLiteral("B"), {QStringLiteral("华东")}), QStringLiteral("A"));
        QCOMPARE(sheetColumnFor(QStringLiteral("只显示华东的数据"), sales, QStringLiteral("A"), {QStringLiteral("华东")}), QStringLiteral("A"));
        QCOMPARE(sheetColumnFor(QStringLiteral("只看西南"), sales, QStringLiteral("A"), {QStringLiteral("西南")}), QStringLiteral("A")); // nowhere
        // The values decide, not a header also named: 华东 is in 区域, whatever "销售额" says.
        QCOMPARE(sheetColumnFor(QStringLiteral("只看华东的销售额"), sales, QStringLiteral("A"), {QStringLiteral("华东")}), QStringLiteral("A"));
        QCOMPARE(sheetColumnFor(QStringLiteral("只看华东的销售额"), sales, QStringLiteral("区域"), {QStringLiteral("华东")}), QStringLiteral("区域"));
        QCOMPARE(sheetColumnFor(QStringLiteral("只看华东的销售额"), sales, QStringLiteral("C"), {QStringLiteral("华东")}), QStringLiteral("A"));
        QCOMPARE(chartRangeFor(QStringLiteral("用区域和销售额做柱形图"), sales, QStringLiteral("A1:A3,D1:D3")), QStringLiteral("A1:A3,C1:C3"));
        QCOMPARE(chartRangeFor(QStringLiteral("用区域和销售额做柱形图"), sales, QStringLiteral("A1:C3")), QStringLiteral("A1:A3,C1:C3"));
        QCOMPARE(chartRangeFor(QStringLiteral("用区域和销售额做柱形图"), sales, QStringLiteral("$A$1:$A$3, C1:C3")), QStringLiteral("$A$1:$A$3, C1:C3"));
        QCOMPARE(chartRangeFor(QStringLiteral("把销售额做成图"), sales, QStringLiteral("A1:D3")), QStringLiteral("A1:D3")); // one named: no say
        QCOMPARE(sheetsNamedIn(QStringLiteral("把名单工作表里重复的行删掉"), sales), QStringList{QStringLiteral("名单")});
        QVERIFY(sheetsNamedIn(QStringLiteral("把销售明细按销售额排序"), sales).isEmpty()); // the one already read
        // The sheet and the slides written out for the model.
        const QString sheet = sheetContext({{QStringLiteral("sheet"), QStringLiteral("销售")}, {QStringLiteral("range"), QStringLiteral("B2:C3")},
                                            {QStringLiteral("rows"), QJsonArray{QJsonArray{QStringLiteral("单价"), QStringLiteral("数量")},
                                                                                QJsonArray{QStringLiteral("2"), QStringLiteral("6")}}},
                                            {QStringLiteral("formulas"), QJsonObject{{QStringLiteral("C3"), QStringLiteral("=B3*3")}}},
                                            {QStringLiteral("styles"), QJsonObject{{QStringLiteral("B2"), QJsonObject{{QStringLiteral("bold"), true}}}}},
                                            {QStringLiteral("selection"), QStringLiteral("D3")}});
        QCOMPARE(sheet, QStringLiteral("工作表“销售”（读到的范围 B2:C3；选中 D3）：\n列 | B | C |\n2 | 单价 | 数量 |\n3 | 2 | 6（公式 =B3*3） |\n加粗的格：B2"));
        // More sheets, a filter that hides a row, a chart: all said.
        const QString filtered = sheetContext({{QStringLiteral("sheet"), QStringLiteral("明细")}, {QStringLiteral("active"), QStringLiteral("明细")},
                                               {QStringLiteral("sheets"), QJsonArray{QStringLiteral("明细"), QStringLiteral("名单")}},
                                               {QStringLiteral("range"), QStringLiteral("A1:A3")},
                                               {QStringLiteral("rows"), QJsonArray{QJsonArray{QStringLiteral("区域")}, QJsonArray{QStringLiteral("华东")},
                                                                                   QJsonArray{QStringLiteral("华北")}}},
                                               {QStringLiteral("hiddenRows"), QJsonArray{3}},
                                               {QStringLiteral("filter"), QJsonObject{{QStringLiteral("range"), QStringLiteral("A1:A3")},
                                                                                      {QStringLiteral("hiddenRows"), 1}}},
                                               {QStringLiteral("charts"), QJsonArray{QJsonObject{{QStringLiteral("title"), QStringLiteral("销量")}}}}});
        QCOMPARE(filtered, QStringLiteral("这个文件有 2 个工作表：明细、名单；现在显示的是“明细”。\n工作表“明细”（读到的范围 A1:A3）：\n列 | A |\n"
                                          "1 | 区域 |\n2 | 华东 |\n3（隐藏） | 华北 |\n筛选：A1:A3，隐藏了 1 行\n图表 1 张：“销量”"));
        const QString slides = slidesContext({{QStringLiteral("count"), 2}, {QStringLiteral("current"), 1},
                                              {QStringLiteral("slides"), QJsonArray{
                                                  QJsonObject{{QStringLiteral("slide"), 1}, {QStringLiteral("title"), QStringLiteral("年会")},
                                                              {QStringLiteral("subtitle"), QStringLiteral("2026")}},
                                                  QJsonObject{{QStringLiteral("slide"), 2}, {QStringLiteral("title"), QStringLiteral("议程")},
                                                              {QStringLiteral("body"), QJsonArray{QStringLiteral("致辞"), QStringLiteral("抽奖")}}}}}});
        QCOMPARE(slides, QStringLiteral("演示文稿共 2 页，现在在第 1 页：\n第 1 页：标题“年会”；副标题“2026”\n第 2 页：标题“议程”；正文：致辞 / 抽奖"));
    }

    void unreachableOllamaLeadsToSetup()
    {
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", closedOllamaUrl());
        LocalAssistant assistant;
        assistant.refresh();
        QVERIFY(assistant.state() == LocalAiState::Checking);
        QTRY_VERIFY_WITH_TIMEOUT(assistant.state() != LocalAiState::Checking, 8000);
        // Whether the setup card says "install" or "start" depends on this computer.
        QVERIFY(assistant.state() == (LocalAssistant::ollamaAppPath().isEmpty() ? LocalAiState::NotInstalled
                                                                                 : LocalAiState::NotRunning));
        QVERIFY(!assistant.statusText().isEmpty());
        QVERIFY(!assistant.ask(QStringLiteral("你好"), QString())); // nothing is sent anywhere
    }

    void sheetContextSummarizesOnlyVisibleCompleteData()
    {
        QJsonObject read{{"range", "B3:C6"}, {"hiddenRows", QJsonArray{5}},
                         {"rows", QJsonArray{QJsonArray{"品名", "单价(元)"}, QJsonArray{"黑巧克力", "92"},
                                             QJsonArray{"隐藏项", "300"}, QJsonArray{"抹茶粉", "185"}}}};
        const auto text = sheetContext(read);
        QVERIFY2(text.contains("单价(元)（C列）：最高 185（第6行 抹茶粉），最低 92（第4行 黑巧克力），合计 277"), qPrintable(text));
        read["truncated"] = true;
        const auto partial = sheetContext(read);
        QVERIFY(partial.contains("抹茶粉"));
        QVERIFY(!partial.contains("数值列统计") && !partial.contains("最高") && !partial.contains("最低") && !partial.contains("合计"));
    }

    void normalizeMisplacedFormulaColumn()
    {
        QString start = "F2";
        QJsonArray rows;
        for (int r = 2; r <= 7; ++r)
            rows.append(QJsonArray{r == 2 ? "小计(元)" : "", QString("=B%1*C%1").arg(r)});
        normalizeCellsSet(start, rows);
        QCOMPARE(start, "F1");
        QCOMPARE(rows.size(), 7);
        QCOMPARE(rows.first().toArray(), QJsonArray{"小计(元)"});
        for (int r = 2; r <= 7; ++r)
            QCOMPARE(rows.at(r - 1).toArray(), QJsonArray{QString("=B%1*C%1").arg(r)});

        start = "F2";
        const QJsonArray original{QJsonArray{"甲", "=B2*C2"}, QJsonArray{"乙", "=B3*C3"}};
        rows = original;
        normalizeCellsSet(start, rows);
        QCOMPARE(start, "F2");
        QCOMPARE(rows, original);
    }

    void conversationFiltersToolsForEachRequest()
    {
        FakeOllama fake;
        QVERIFY(fake.server.isListening());
        fake.running({FakeOllama::model("fake-qwen3:test", 1.2, "qwen3", {"completion", "tools"})});
        fake.chats = {FakeOllama::chat({"收到。"}), FakeOllama::chat({"收到。"}), FakeOllama::chat({"收到。"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        LocalAssistant assistant;
        assistant.setDocumentKind("spreadsheet");
        assistant.refresh();
        QTRY_COMPARE(assistant.state(), LocalAiState::Ready);

        const auto commands = [](const QJsonArray& tools) {
            QSet<QString> names;
            for (const auto& tool : tools)
                names.insert(LocalAssistant::commandName(tool.toObject()["function"].toObject()["name"].toString()));
            return names;
        };
        const auto all = commands(assistant.tools());
        QVERIFY(all.contains("document.create") && all.contains("cells.set"));
        QVERIFY(all.contains("sheet.freeze") && all.contains("cells.validate"));
        const auto sent = [&] { return commands(fake.chatRequests().last()["tools"].toArray()); };
        QVERIFY(assistant.ask("哪种原料的单价最高？", "采购表.xlsx"));
        QTRY_COMPARE(assistant.state(), LocalAiState::Ready);
        QCOMPARE(fake.chatRequests().size(), 1);
        QCOMPARE(sent(), (QSet<QString>{"document.status", "sheet.read"}));

        QVERIFY(assistant.ask("把单价最高的标红", "采购表.xlsx"));
        QTRY_COMPARE(assistant.state(), LocalAiState::Ready);
        QCOMPARE(fake.chatRequests().size(), 2);
        QCOMPARE(sent(), all - QSet<QString>{"document.create"});
        const auto prompt = fake.chatRequests().last()["messages"].toArray().first().toObject()["content"].toString();
        for (const auto key : {"总览仪表盘", "明细台账", "sheet_freeze", "cells_validate", "cells_filter", "COUNTIFS", "SUMPRODUCT",
                               "原始数值", "跨表二级", "未缓存", "J11*12", "######"})
            QVERIFY2(prompt.contains(key), key);

        QVERIFY(assistant.ask("新建一份表格", "采购表.xlsx"));
        QTRY_COMPARE(assistant.state(), LocalAiState::Ready);
        QCOMPARE(fake.chatRequests().size(), 3);
        QCOMPARE(sent(), all);
        QCOMPARE(commands(assistant.tools()), all);
        assistant.setDocumentKind("text");
        fake.chats.append(FakeOllama::chat({"收到。"}));
        QVERIFY(assistant.ask("这张图表说明什么？", "测试记录.docx"));
        QTRY_COMPARE(assistant.state(), LocalAiState::Ready);
        QVERIFY(sent().contains("document.outline") && !sent().contains("document.addChart") && !sent().contains("text.insert"));
        fake.chats.append(FakeOllama::chat({"收到。"}));
        QVERIFY(assistant.ask("用文档里的测试耗时插入横向条形图", "测试记录.docx"));
        QTRY_COMPARE(assistant.state(), LocalAiState::Ready);
        QVERIFY(sent().contains("document.addChart"));
    }

    void conversationProposesCommandsAndHearsTheOutcome()
    {
        FakeOllama fake;
        QVERIFY(fake.server.isListening());
        fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                        {QStringLiteral("completion"), QStringLiteral("tools"), QStringLiteral("thinking")}),
                      FakeOllama::model(QStringLiteral("fake-chat:test"), 0.8, QStringLiteral("llama"), {QStringLiteral("completion")}),
                      FakeOllama::model(QStringLiteral("fake-embed:test"), 0.3, QStringLiteral("nomic-bert"), {QStringLiteral("embedding")}),
                      // Forwarded to a cloud service by Ollama: must never be offered.
                      QJsonObject{{QStringLiteral("name"), QStringLiteral("deepseek-v4-pro:cloud")},
                                  {QStringLiteral("remote_host"), QStringLiteral("https://ollama.com:443")},
                                  {QStringLiteral("size"), 300},
                                  {QStringLiteral("capabilities"), QJsonArray{QStringLiteral("tools")}}}});
        fake.chats = {FakeOllama::chat({}, QStringLiteral("text_insert"), {{QStringLiteral("text"), QStringLiteral("你好，世界")}}),
                      FakeOllama::chat({QStringLiteral("已经"), QStringLiteral("插入了。")})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());

        LocalAssistant assistant;
        QCOMPARE(assistant.client()->baseUrl().port(), int(fake.server.serverPort()));
        assistant.refresh();
        QTRY_VERIFY(assistant.state() == LocalAiState::Ready);
        QCOMPARE(assistant.model(), QStringLiteral("fake-qwen3:test"));
        QCOMPARE(assistant.models().size(), 3);
        for (const LocalModel& model : assistant.models()) QVERIFY(!model.name.endsWith(QStringLiteral(":cloud")));

        QList<AssistantCommand> proposed;
        QStringList deltas;
        QList<QPair<QString, bool>> replies;
        connect(&assistant, &LocalAssistant::commandProposed, this, [&proposed](const AssistantCommand& command) { proposed.append(command); });
        connect(&assistant, &LocalAssistant::replyDelta, this, [&deltas](const QString& text) { deltas.append(text); });
        connect(&assistant, &LocalAssistant::replyFinished, this,
                [&replies](const QString& text, bool ok) { replies.append({text, ok}); });

        QVERIFY(assistant.ask(QStringLiteral("在文档里写一句你好，世界"), QStringLiteral("文档1.docx（文字文档）")));
        QVERIFY(assistant.state() == LocalAiState::Thinking);
        QVERIFY(!assistant.ask(QStringLiteral("再问一句"), QString())); // one question at a time
        QTRY_COMPARE(proposed.size(), 1);
        QCOMPARE(proposed[0].name, QStringLiteral("text.insert"));
        QCOMPARE(proposed[0].arguments.value(QStringLiteral("text")).toString(), QStringLiteral("你好，世界"));
        QVERIFY(proposed[0].source == CommandSource::Assistant);
        QVERIFY(validateCommand(proposed[0]).ok);
        QVERIFY(assistant.state() == LocalAiState::Thinking); // waiting for the window, not done

        // What reached the model: the document context, the tools, reasoning off.
        QCOMPARE(fake.chatRequests().size(), 1);
        const QJsonObject first = fake.chatRequests().first();
        QCOMPARE(first.value(QStringLiteral("model")).toString(), QStringLiteral("fake-qwen3:test"));
        QVERIFY(first.value(QStringLiteral("think")).isBool() && !first.value(QStringLiteral("think")).toBool());
        const QJsonArray messages = first.value(QStringLiteral("messages")).toArray();
        QCOMPARE(messages.first().toObject().value(QStringLiteral("role")).toString(), QStringLiteral("system"));
        QVERIFY(messages.first().toObject().value(QStringLiteral("content")).toString().contains(QStringLiteral("文档1.docx")));
        QCOMPARE(messages.last().toObject().value(QStringLiteral("content")).toString(), QStringLiteral("在文档里写一句你好，世界"));
        QStringList toolNames;
        for (const QJsonValue& tool : first.value(QStringLiteral("tools")).toArray())
            toolNames.append(tool.toObject().value(QStringLiteral("function")).toObject().value(QStringLiteral("name")).toString());
        QVERIFY(toolNames.contains(QStringLiteral("text_insert")));
        QVERIFY(!toolNames.contains(QStringLiteral("assistant_listCommands")));

        assistant.commandFinished(proposed[0], {true, QStringLiteral("inserted"), QStringLiteral("已插入 5 个字符。"), {}});
        QTRY_VERIFY(assistant.state() == LocalAiState::Ready);
        QCOMPARE(deltas.join(QString()), QStringLiteral("已经插入了。"));
        QCOMPARE(replies.last().first, QStringLiteral("已经插入了。"));
        QVERIFY(replies.last().second);
        const QJsonArray history = fake.chatRequests().last().value(QStringLiteral("messages")).toArray();
        const QJsonObject toolResult = history.last().toObject();
        QCOMPARE(toolResult.value(QStringLiteral("role")).toString(), QStringLiteral("tool"));
        QCOMPARE(toolResult.value(QStringLiteral("tool_name")).toString(), QStringLiteral("text_insert"));
        QVERIFY(toolResult.value(QStringLiteral("content")).toString().contains(QStringLiteral("inserted")));
        QVERIFY(history.at(history.size() - 2).toObject().contains(QStringLiteral("tool_calls")));
        for (const auto& request : fake.requests) QVERIFY(request.first.startsWith(QStringLiteral("/api/")));
    }

    void declinedCommandsAreToldToTheModel()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("gpt-oss:test"), 1.0, QStringLiteral("gptoss"),
                                        {QStringLiteral("completion"), QStringLiteral("tools"), QStringLiteral("thinking")})});
        fake.chats = {FakeOllama::chat({QStringLiteral("好的。")}, QStringLiteral("edit_undo")),
                      FakeOllama::chat({QStringLiteral("好的，不撤销。")})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        LocalAssistant assistant;
        assistant.refresh();
        QTRY_VERIFY(assistant.state() == LocalAiState::Ready);
        QList<AssistantCommand> proposed;
        connect(&assistant, &LocalAssistant::commandProposed, this, [&proposed](const AssistantCommand& command) { proposed.append(command); });
        QVERIFY(assistant.ask(QStringLiteral("撤销一下"), QString()));
        QTRY_COMPARE(proposed.size(), 1);
        QCOMPARE(fake.chatRequests().first().value(QStringLiteral("think")).toString(), QStringLiteral("low")); // gpt-oss reasons briefly
        assistant.commandDeclined(proposed[0]);
        QTRY_VERIFY(assistant.state() == LocalAiState::Ready);
        const QJsonObject toolResult = fake.chatRequests().last().value(QStringLiteral("messages")).toArray().last().toObject();
        QCOMPARE(toolResult.value(QStringLiteral("tool_name")).toString(), QStringLiteral("edit_undo"));
        QVERIFY(toolResult.value(QStringLiteral("content")).toString().contains(QStringLiteral("declined")));
    }

    void ollamaWithoutModelsAsksForADownload()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("nomic-embed-text:latest"), 0.3, QStringLiteral("nomic-bert"),
                                        {QStringLiteral("embedding")})});
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        LocalAssistant assistant;
        assistant.refresh();
        QTRY_VERIFY(assistant.state() == LocalAiState::NoModel);
        QVERIFY(!assistant.ask(QStringLiteral("你好"), QString()));
        QVERIFY(assistant.recommendation().name.startsWith(QStringLiteral("qwen3:")));
        for (const auto& request : fake.requests) QVERIFY(request.first != QStringLiteral("/api/pull")); // never on its own
    }

    // --- the look of drafts ---

    void stylePacksAreCheckedAndPaletteKeepsContrast()
    {
        // The packs that come with the program are all valid, and there are enough to choose from.
        QFile file(QStringLiteral(":/style_packs.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QStringList errors;
        const QList<StylePack> packs = parseStylePacks(file.readAll(), &errors);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
        QVERIFY(packs.size() >= 8);
        QCOMPARE(builtinStylePacks().size(), packs.size());
        QVERIFY(findStylePack(QStringLiteral("festive-red")) != nullptr);
        // A pack that breaks a rule is left out, and said: a font that could break out of the
        // style attribute, a hue out of range, a scene nobody knows, an id twice.
        const QByteArray good = QJsonDocument(QJsonDocument::fromJson(R"({"id":"a","name":"甲","description":"说明","prior":0.5,
            "scenes":{"general":0.5},"palette":{"hue":10,"chroma":0.5},"fonts":{"heading":"SimHei","body":"SimSun"},
            "sizes":{"title":20,"heading":16,"subheading":14,"body":12},"title":{"align":"center"},"headings":{"rule":true},
            "body":{"lineHeight":1.5,"firstLineIndent":true,"spaceAfter":6},"emphasis":"accent","table":{"header":"solid","banded":true}})")
            .object()).toJson();
        const auto variant = [&good](const QString& from, const QString& to) { return QString::fromUtf8(good).replace(from, to); };
        const QString broken = QStringLiteral(R"({"format":"open-office-style-packs","version":1,"packs":[%1,%2,%3,%4,%5]})")
            .arg(QString::fromUtf8(good), variant(QStringLiteral("\"SimHei\""), QStringLiteral("\"x;color:red\"")).replace(QStringLiteral("\"a\""), QStringLiteral("\"b\"")),
                 variant(QStringLiteral("\"hue\": 10"), QStringLiteral("\"hue\": 400")).replace(QStringLiteral("\"a\""), QStringLiteral("\"c\"")),
                 variant(QStringLiteral("\"general\""), QStringLiteral("\"party\"")).replace(QStringLiteral("\"a\""), QStringLiteral("\"d\"")),
                 QString::fromUtf8(good));
        errors.clear();
        const QList<StylePack> some = parseStylePacks(broken.toUtf8(), &errors);
        QCOMPARE(some.size(), 1);
        QCOMPARE(errors.size(), 4);
        QVERIFY(errors.join(QLatin1Char(' ')).contains(QStringLiteral("id 重复")));
        QVERIFY(parseStylePacks(QByteArray("{\"packs\":[]}"), &errors).isEmpty());

        // Colours are made, not listed, and every one is held to its contrast, for any hue.
        for (int hue = 0; hue < 360; hue += 15)
            for (const double chroma : {0.0, 0.25, 0.5, 0.8, 1.0}) {
                const StylePalette palette = paletteFor(hue, chroma);
                const QString where = QStringLiteral("hue %1 chroma %2").arg(hue).arg(chroma);
                const bool vividWarm = hue >= 15 && hue <= 45 && chroma >= 0.6; // stays orange at 5:1 instead of brown
                QVERIFY2(contrastRatio(palette.primary, QStringLiteral("#FFFFFF")) >= (vividWarm ? 5.0 : 7.0), qPrintable(where));
                QVERIFY2(contrastRatio(palette.accent, QStringLiteral("#FFFFFF")) >= 4.5, qPrintable(where));
                QVERIFY2(contrastRatio(palette.text, palette.tint) >= 12.0, qPrintable(where));
                QVERIFY2(contrastRatio(palette.text, palette.tintStrong) >= 7.0, qPrintable(where));
                QVERIFY2(contrastRatio(palette.primary, palette.tintStrong) >= 4.5, qPrintable(where));
            }
        QCOMPARE(paletteFor(0, 0).primary.mid(1, 2), paletteFor(0, 0).primary.mid(3, 2)); // no colour: grey
        QVERIFY(contrastRatio(QStringLiteral("#000000"), QStringLiteral("#FFFFFF")) > 20.9);
    }

    void styleWeightsChooseTheLook()
    {
        // The scene: from the kind of draft and the words.
        QCOMPARE(detectScenes(QStringLiteral("plan"), QStringLiteral("中秋节游园活动")).value(QStringLiteral("event")), 1.0);
        QCOMPARE(detectScenes(QStringLiteral("plan"), QStringLiteral("中秋节游园活动")).value(QStringLiteral("festive")), 0.8);
        QVERIFY(detectScenes(QStringLiteral("write"), QStringLiteral("写一篇关于学习的文章")).contains(QStringLiteral("education")));
        QVERIFY(detectScenes(QStringLiteral("write"), QStringLiteral("随便写点什么")).isEmpty());

        const QList<StylePack>& packs = builtinStylePacks();
        const auto none = [] { return 0.0; };
        const auto best = [](const QList<ScoredStyle>& scored) {
            const ScoredStyle* top = &scored.first();
            for (const ScoredStyle& item : scored) if (item.score > top->score) top = &item;
            return top->pack->id;
        };
        // A rarely used pack wins where it fits: 喜庆红 has a low prior but suits a festival.
        QCOMPARE(best(scoreStylePacks(packs, {{QStringLiteral("festive"), 1.0}}, {}, none)), QStringLiteral("festive-red"));
        QCOMPARE(best(scoreStylePacks(packs, {{QStringLiteral("official"), 1.0}}, {}, none)), QStringLiteral("official-classic"));
        QCOMPARE(best(scoreStylePacks(packs, {{QStringLiteral("tech"), 1.0}}, {}, none)), QStringLiteral("tech-teal"));
        // The person's preference counts too.
        const QList<ScoredStyle> general = scoreStylePacks(packs, {}, {}, none);
        const QList<ScoredStyle> liked = scoreStylePacks(packs, {}, {{QStringLiteral("fresh-green"), 1.0}}, none);
        for (int i = 0; i < packs.size(); ++i)
            if (packs[i].id == QStringLiteral("fresh-green")) QVERIFY(qAbs(liked[i].score - general[i].score - 0.15) < 1e-9);
        // Exploration adds at most 0.12; nothing scores below the floor.
        const QList<ScoredStyle> explored = scoreStylePacks(packs, {}, {}, [] { return 1.0; });
        for (int i = 0; i < packs.size(); ++i) QVERIFY(qAbs(explored[i].score - general[i].score - 0.12) < 1e-9);
        StylePack odd = packs.first();
        odd.prior = 0;
        odd.scenes = {{QStringLiteral("tech"), 1.0}};
        QCOMPARE(scoreStylePacks({odd}, {{QStringLiteral("festive"), 1.0}}, {{odd.id, -1.0}}, none).first().score, 0.05);

        // Candidates: the four best and one more from the rest.
        const QList<ScoredStyle> candidates = styleCandidates(general, 4, none);
        QCOMPARE(candidates.size(), 5);
        for (int i = 1; i < 4; ++i) QVERIFY(candidates[i - 1].score >= candidates[i].score);
        QStringList ids;
        for (const ScoredStyle& item : candidates) ids << item.pack->id;
        QCOMPARE(QSet<QString>(ids.begin(), ids.end()).size(), 5);
        // Every pack can be drawn, even the least likely; skipped ones never are.
        QSet<QString> drawn;
        for (int step = 0; step < 1000; ++step) {
            const double point = step / 1000.0;
            const StylePack* pack = drawStyle(general, {QStringLiteral("slate-minimal")}, [point] { return point; });
            QVERIFY(pack && pack->id != QStringLiteral("slate-minimal"));
            drawn.insert(pack->id);
        }
        QCOMPARE(drawn.size(), int(packs.size()) - 1);

        // The model chooses only among the candidates it is given.
        TaskInput input{QStringLiteral("# 中秋游园活动方案"), QStringLiteral("写个中秋活动方案"), QString()};
        input.options = {QStringLiteral("festive-red"), QStringLiteral("vivid-orange")};
        const TaskSpec* choice = findTask(QStringLiteral("styleChoice"));
        QVERIFY(choice && !choice->offered);
        const QJsonObject format = taskFormat(*choice, input);
        QCOMPARE(format.value(QStringLiteral("properties")).toObject().value(QStringLiteral("style")).toObject()
                     .value(QStringLiteral("enum")).toArray(),
                 QJsonArray({QStringLiteral("festive-red"), QStringLiteral("vivid-orange")}));
        const QString asked = taskMessages(*choice, input).last().toObject().value(QStringLiteral("content")).toString();
        QVERIFY(asked.contains(QStringLiteral("喜庆红")) && asked.contains(QStringLiteral("活力橙")) && asked.contains(QStringLiteral("中秋游园")));
    }

    void styleProfileLearnsSlowlyAndCanBeSet()
    {
        saveStyleProfile({});
        const qint64 now = 2000000000;
        const QMap<QString, double> festive{{QStringLiteral("festive"), 1.0}};
        StyleProfile profile;
        const auto add = [&profile](const char* pack, const char* scene, const char* document, const char* action, qint64 time) {
            recordStyleSignal(&profile, QString::fromLatin1(pack), QString::fromLatin1(scene), QString::fromLatin1(document),
                              QString::fromLatin1(action), time);
        };
        // Two signals are no tendency yet; three in one document neither.
        add("festive-red", "festive", "D:/a.docx", "chosen", now);
        add("festive-red", "festive", "D:/a.docx", "chosen", now);
        QVERIFY(stylePreferences(profile, festive, now).isEmpty());
        add("festive-red", "festive", "D:/a.docx", "chosen", now);
        QVERIFY(stylePreferences(profile, festive, now).isEmpty());
        QVERIFY(!styleStanding(profile, QStringLiteral("festive-red"), now).settled);
        // In a second document it counts.
        add("festive-red", "festive", "D:/b.docx", "kept", now);
        QVERIFY(styleStanding(profile, QStringLiteral("festive-red"), now).settled);
        QCOMPARE(styleStanding(profile, QStringLiteral("festive-red"), now).documents, 2);
        QVERIFY(stylePreferences(profile, festive, now).value(QStringLiteral("festive-red")) > 0.6);
        // Per scene: switched away from in technical writing, it is liked less there than for festivals.
        add("festive-red", "tech", "D:/c.docx", "rejected", now);
        add("festive-red", "tech", "D:/c.docx", "rejected", now);
        const double forFestival = stylePreferences(profile, festive, now).value(QStringLiteral("festive-red"));
        const double forTech = stylePreferences(profile, {{QStringLiteral("tech"), 1.0}}, now).value(QStringLiteral("festive-red"));
        QVERIFY2(forFestival > forTech + 0.3, qPrintable(QStringLiteral("%1 %2").arg(forFestival).arg(forTech)));
        // Older signals fade: 120 days on, a quarter of their weight.
        StyleProfile old;
        for (const char* document : {"D:/a.docx", "D:/a.docx", "D:/a.docx", "D:/b.docx"})
            recordStyleSignal(&old, QStringLiteral("festive-red"), QStringLiteral("festive"), QString::fromLatin1(document),
                              QStringLiteral("chosen"), now - 120 * 86400);
        QVERIFY(stylePreferences(old, festive, now).value(QStringLiteral("festive-red")) < 0.4);
        // Set by hand: before anything learned, with or without signals.
        profile.manual.insert(QStringLiteral("festive-red"), -1);
        profile.manual.insert(QStringLiteral("tech-teal"), 1);
        QCOMPARE(stylePreferences(profile, festive, now).value(QStringLiteral("festive-red")), -1.0);
        QCOMPARE(stylePreferences(profile, festive, now).value(QStringLiteral("tech-teal")), 1.0);
        // Paused: nothing new is learned.
        profile.paused = true;
        const qsizetype before = profile.entries.size();
        add("slate-minimal", "general", "D:/d.docx", "chosen", now);
        QCOMPARE(profile.entries.size(), before);
        // Kept between runs; the document only as a hash, never its path.
        saveStyleProfile(profile);
        const StyleProfile back = loadStyleProfile();
        QCOMPARE(back.entries.size(), profile.entries.size());
        QCOMPARE(back.manual, profile.manual);
        QVERIFY(back.paused);
        QCOMPARE(back.entries.first().document, documentHash(QStringLiteral("D:/a.docx")));
        QCOMPARE(back.entries.first().time, now);
        QVERIFY(!aiSettings().value(QStringLiteral("style/profile")).toString().contains(QStringLiteral("a.docx")));
        // The latest 300 are kept.
        StyleProfile many;
        for (int i = 0; i < 350; ++i)
            recordStyleSignal(&many, QStringLiteral("p%1").arg(i), QStringLiteral("general"), QStringLiteral("d"), QStringLiteral("kept"), now);
        QCOMPARE(many.entries.size(), 300);
        QCOMPARE(many.entries.first().pack, QStringLiteral("p50"));
        QCOMPARE(mainScene({}), QStringLiteral("general"));
        QCOMPARE(mainScene({{QStringLiteral("event"), 1.0}, {QStringLiteral("festive"), 0.8}}), QStringLiteral("event"));
        saveStyleProfile({});
    }

    void draftsGoInWithTheirLook()
    {
        const QString draft = QStringLiteral(
            "# 中秋游园活动方案\n\n## 一、活动时间\n\n活动定在**9月15日**下午。\n\n### 1. 分工\n\n- 布置会场\n- 准备奖品\n\n"
            "| 项目 | 预算 |\n|---|---|\n| 场地 | 2000 |\n| 奖品 | 1500元 |\n| 茶点 | 800 |\n\n【主办部门】\n2026年9月10日");
        const DocumentStyle blue = documentStyle(*findStylePack(QStringLiteral("steady-blue")));
        const QString html = markdownToHtml(draft, MarkdownTarget::Document, &blue);
        const QString primary = blue.palette.primary;
        // The title: centred, the heading font, the title size, the pack's colour.
        QVERIFY(html.contains(QStringLiteral("<h1 style=\"text-align:center;color:%1;font-family:'Microsoft YaHei';font-size:22pt;font-weight:bold")
                                  .arg(primary)));
        // Sections with a rule under them, sub-sections smaller.
        QVERIFY(html.contains(QStringLiteral("<h2 style=\"color:%1;font-family:'Microsoft YaHei';font-size:16pt;font-weight:bold;"
                                             "margin-top:16pt;margin-bottom:10pt;border-bottom:1pt solid %2").arg(primary, blue.palette.accent)));
        QVERIFY(html.contains(QStringLiteral("font-size:14pt")) && html.contains(QStringLiteral(">1. 分工</h3>")));
        // Body: font, size, line height, space after, a two-character indent; emphasis in the accent colour.
        QVERIFY(html.contains(QStringLiteral("<p style=\"font-family:'SimSun';font-size:12pt;color:#262626;line-height:1.35;"
                                             "margin-top:0pt;margin-bottom:6pt;text-indent:2em\">活动定在<b style=\"color:%1\">9月15日</b>下午。</p>")
                                  .arg(blue.palette.accent)));
        QVERIFY(html.contains(QStringLiteral("<li style=\"font-family:'SimSun'")));
        // The table: filled header with white text, banded rows, numbers on the right.
        QVERIFY(html.contains(QStringLiteral("background-color:%1;border:1px solid %1;").arg(primary))); // one dark band, no light lines across it
        QVERIFY(html.contains(QStringLiteral("color:#FFFFFF")));
        QVERIFY(html.contains(QStringLiteral("background-color:%1;text-align:right\">1500元</td>").arg(blue.palette.tint)));
        QVERIFY(html.contains(QStringLiteral("text-align:right\">2000</td>")));
        QVERIFY(!html.contains(QStringLiteral("text-align:right\">场地</td>")));
        // The sender and the date close it on the right.
        QVERIFY(html.contains(QStringLiteral("margin-bottom:0pt;text-align:right\">【主办部门】</p>")));
        QVERIFY(html.contains(QStringLiteral("margin-bottom:0pt;text-align:right\">2026年9月10日</p>")));
        // A three-line table: no frame, rules above and below the header and under the last row.
        const DocumentStyle academic = documentStyle(*findStylePack(QStringLiteral("academic-three-line")));
        const QString three = markdownToHtml(draft, MarkdownTarget::Document, &academic);
        QVERIFY(three.contains(QStringLiteral("style=\"border-collapse:collapse;width:100%;border:none;margin-top:6pt;margin-bottom:10pt\"")));
        QVERIFY(three.contains(QStringLiteral("border-top:1.5pt solid #262626;border-bottom:0.75pt solid #262626")));
        QVERIFY(three.contains(QStringLiteral("border:none;border-bottom:1.5pt solid #262626;text-align:right\">800</td>")));
        QVERIFY(three.contains(QStringLiteral("<b>9月15日</b>"))); // this pack emphasises with bold only
        // Round 2 of the aesthetic review (2026-12-05): list items close together, the last one
        // spaced like a paragraph; a total row stands apart; widths by what is in the columns.
        QVERIFY(html.contains(QStringLiteral("margin-bottom:3pt;text-indent:0\">布置会场</li>")));
        QVERIFY(html.contains(QStringLiteral("margin-bottom:6pt;text-indent:0\">准备奖品</li>")));
        const QString totals = QStringLiteral("| 项目 | 说明 | 金额 |\n|---|---|---|\n| 场地 | 市民广场东侧草坪 | 2000 |\n| 奖品 | 定制礼盒 | 1500 |\n| 合计 | | 3500 |");
        const QString summed = markdownToHtml(totals, MarkdownTarget::Document, &blue);
        QVERIFY(summed.contains(QStringLiteral("color:%1;border:1px solid %2;border-top:1.25pt solid %1;font-weight:bold;background-color:%3;text-align:right\">3500</td>")
                                    .arg(primary, blue.palette.border, blue.palette.tintStrong)));
        QVERIFY(summed.contains(QStringLiteral("width:21%")) && summed.contains(QStringLiteral("width:58%")));
        QVERIFY(summed.contains(QStringLiteral("font-family:'Microsoft YaHei';font-size:11pt;background-color:%1").arg(primary))); // header: heading font
        QVERIFY(summed.contains(QStringLiteral("text-align:left\">项目</th>")) && summed.contains(QStringLiteral("text-align:right\">金额</th>")));
        // A light header: rules above and below it, horizontal lines only.
        const DocumentStyle slate = documentStyle(*findStylePack(QStringLiteral("slate-minimal")));
        const QString light = markdownToHtml(totals, MarkdownTarget::Document, &slate);
        // 着色单元格同样不绘制竖线。
        QVERIFY(light.contains(QStringLiteral("background-color:%1;border-top:1.25pt solid %2;border-bottom:1pt solid %2;border-left:none;border-right:none")
                                   .arg(slate.palette.tintStrong, slate.palette.primary)));
        QVERIFY(light.contains(QStringLiteral("border-left:none;border-right:none;border-top:0.75pt solid %2;border-bottom:1.5pt solid %2;font-weight:bold;background-color:%1")
                                   .arg(slate.palette.tint, slate.palette.primary)));
        QVERIFY(light.contains(QStringLiteral("border-left:none;border-right:none;border-top:none;border-bottom:0.5pt solid %1").arg(slate.palette.border)));
        QVERIFY(!light.contains(QStringLiteral("border=\"1\"")));
        // Grey packs write headings near black; official papers' sub-sections in 楷体.
        const DocumentStyle mono = documentStyle(*findStylePack(QStringLiteral("mono-editorial")));
        QVERIFY(markdownToHtml(draft, MarkdownTarget::Document, &mono).contains(QStringLiteral("<h1 style=\"text-align:left;color:#1A1A1A")));
        const DocumentStyle official = documentStyle(*findStylePack(QStringLiteral("official-classic")));
        QVERIFY(markdownToHtml(draft, MarkdownTarget::Document, &official).contains(QStringLiteral("font-family:'KaiTi';font-size:16pt")));
        // An insert that starts with a section is no title.
        QVERIFY(markdownToHtml(QStringLiteral("## 补充\n内容"), MarkdownTarget::Document, &blue).startsWith(QStringLiteral("<h2 ")));
        // The preview in the bubble has the colours, not the sizes.
        const QString bubble = markdownToHtml(draft, MarkdownTarget::Bubble, &blue);
        QVERIFY(bubble.contains(QStringLiteral("<p><b style=\"color:%1\">中秋游园活动方案</b></p>").arg(primary)));
        QVERIFY(bubble.contains(QStringLiteral("<th style=\"background-color:%1;color:#FFFFFF\">").arg(primary)));
        QVERIFY(!bubble.contains(QStringLiteral("font-size")));
        // A draft's levels are set by the program: the 1.7B once wrote "## 标题" and "### 一、…".
        QCOMPARE(draftMarkdown(QStringLiteral("## 中秋节游园活动方案\n\n### 一、背景\n内容\n#### 1. 细节\n### 二、流程")),
                 QStringLiteral("# 中秋节游园活动方案\n\n## 一、背景\n内容\n### 1. 细节\n## 二、流程"));
        QCOMPARE(draftMarkdown(QStringLiteral("关于召开安全会议的通知\n\n各部门：\n请准时参加。")),
                 QStringLiteral("# 关于召开安全会议的通知\n\n各部门：\n请准时参加。"));
        QCOMPARE(draftMarkdown(QStringLiteral("# 甲\n# 乙\n## 丙")), QStringLiteral("# 甲\n## 乙\n### 丙"));
        // Sections written as plain lines (the 1.7B did, 2026-11-27): "一、…" become sections, "（一）…" under them.
        QCOMPARE(draftMarkdown(QStringLiteral("# 中秋节游园活动方案\n一、活动背景\n为弘扬传统文化。\n二、活动内容\n（一）猜灯谜\n现场设灯谜。")),
                 QStringLiteral("# 中秋节游园活动方案\n## 一、活动背景\n为弘扬传统文化。\n## 二、活动内容\n### （一）猜灯谜\n现场设灯谜。"));
        QCOMPARE(draftMarkdown(QStringLiteral("# 通知\n一、请于周五前提交材料，逾期不候。\n谢谢。")), // one, and a sentence: kept
                 QStringLiteral("# 通知\n一、请于周五前提交材料，逾期不候。\n谢谢。"));
        for (const QString& kept : {QStringLiteral("# 标题\n## 一\n### 二"), QStringLiteral("尊敬的客户：\n感谢支持。"),
                                    QStringLiteral("- 第一条\n- 第二条"), QStringLiteral("1. 第一步\n2. 第二步"),
                                    QStringLiteral("只有一行")})
            QCOMPARE(draftMarkdown(kept), kept);
        const QString fixed = markdownToHtml(draftMarkdown(QStringLiteral("## 方案\n### 一、背景\n内容")), MarkdownTarget::Document, &blue);
        QVERIFY(fixed.startsWith(QStringLiteral("<h1 style=\"text-align:center")) && fixed.contains(QStringLiteral(">一、背景</h2>")));
        // Without a style nothing changes.
        QVERIFY(markdownToHtml(draft).contains(QStringLiteral("<h1>中秋游园活动方案</h1>")));
        QVERIFY(markdownToHtml(draft).contains(QStringLiteral("<p>【主办部门】</p>")));
    }

    // --- office tasks ---

    void wordMagazineBlocks()
    {
        const QString source = "# 测试记录\n\n测试套件的实际运行时间\n\n> **来源**\n> ctest.log & <日志>\n"
                               "## 测试\n### 核对\n姓名：【】";
        const auto format = explicitBodyFormat("正文宋体小四，首行缩进2字符，1.5倍行距");
        for (const auto* id : {"keynote-swiss", "linear-stripe", "exec-consulting", "oriental-paper"}) {
            const auto style = documentStyle(*findStylePack(id));
            const auto word = wordStyleFor(style);
            const auto html = markdownToHtml(source, MarkdownTarget::Document, &style, format);
            QVERIFY(html.startsWith("<table") && html.indexOf("</table>") < html.indexOf("<h1 "));
            QCOMPARE(html.count("<table"), 2);
            QCOMPARE(html.count("<td "), 3);
            QVERIFY(html.contains(word.eyebrow) && html.contains(word.label));
            QVERIFY(html.contains("background-color:" + word.palette.primary + ";color:#FFFFFF"));
            QVERIFY(html.contains("background-color:" + word.palette.accent + ";color:#FFFFFF"));
            QVERIFY(html.contains("background-color:" + word.palette.tint));
            QVERIFY(html.contains("border-left:3pt solid " + word.palette.accent));
            QVERIFY(html.contains("border-bottom:0.75pt solid") && html.contains("break-inside:avoid"));
            QVERIFY(html.contains("来源</b>") && html.contains("ctest.log &amp; &lt;日志&gt;"));
            QVERIFY(html.contains("姓名：【】") && !html.contains("<img"));
            QVERIFY(html.contains("font-family:'宋体';font-size:12pt;text-indent:2em;line-height:1.5"));
            QCOMPARE(word.pageBackground, QString(id) == "oriental-paper" ? QString("#FAF7F0") : QString());
            QVERIFY(!markdownToHtml(source, MarkdownTarget::Bubble, &style).contains("<table"));
            QVERIFY(!markdownToHtml("正文\n# 章节", MarkdownTarget::Document, &style).contains("<table"));
        }
        for (const auto* id : {"official-classic", "academic-three-line"}) {
            const auto style = documentStyle(*findStylePack(id));
            const auto html = markdownToHtml(source, MarkdownTarget::Document, &style, format);
            QVERIFY(html.startsWith("<h1 style=\"text-align:center"));
            QVERIFY(!html.contains("<table") && !html.contains("border-left:3pt"));
            QVERIFY(html.contains("font-family:'宋体';font-size:12pt;text-indent:2em;line-height:1.5"));
        }
        const QString code = "```sh\n# 构建\n  ctest && echo '<>'\n```";
        QCOMPARE(draftMarkdown(code), code);
        QVERIFY(markdownTables("```\n|测试|核对|\n|---|---|\n|assistant|☐|\n```").isEmpty());
        QCOMPARE(draftMarkdown("# 验证\n" + code), "# 验证\n" + code);
        for (const auto* id : {"linear-stripe", "keynote-swiss", "tech-teal"}) {
            const auto style = documentStyle(*findStylePack(id));
            const auto html = markdownToHtml(code, MarkdownTarget::Document, &style);
            QCOMPARE(html.count("<td "), 1);
            QVERIFY(html.contains("#0F1420") && html.contains("#E2E8F0") && html.contains("Cascadia Mono"));
            QVERIFY(html.contains("  ctest &amp;&amp; echo '&lt;&gt;'") && !html.contains("<img"));
        }
        QVERIFY(!markdownToHtml(code).contains("<table"));
    }

    void wordPanelBeforeDataTable()
    {
        const auto style = documentStyle(*findStylePack("linear-stripe"));
        const QString table = "|状态|结论|\n|---|---|\n|已完成|达标|";
        const QString spacer = "</table><p style=\"font-size:4pt;line-height:4pt;margin:0\">&nbsp;</p><table";
        for (const QString& panel : {QString("> 提示"), QString("```\nctest\n```")}) {
            const auto html = markdownToHtml(panel + "\n\n" + table, MarkdownTarget::Document, &style);
            QVERIFY2(html.contains(spacer), qPrintable(html));
            QVERIFY(!markdownToHtml(panel + "\n正文\n" + table, MarkdownTarget::Document, &style).contains("font-size:4pt"));
        }
        QVERIFY(!markdownToHtml(table + "\n\n" + table, MarkdownTarget::Document, &style).contains("font-size:4pt"));
    }

    void wordMagazineTables()
    {
        const QString table = "|测试|核对|秒|\n|---|---|---|\n|engine_contract|☐|0.06|\n|native_ui|☑|43.82|\n"
                              "|assistant|[ ]|18.21|\n|合计||62.09|";
        for (const auto* id : {"keynote-swiss", "linear-stripe", "exec-consulting", "oriental-paper", "slate-minimal", "academic-three-line"}) {
            const auto style = documentStyle(*findStylePack(id));
            const auto html = markdownToHtml(table, MarkdownTarget::Document, &style);
            QVERIFY(html.contains("<thead><tr style=\"page-break-after:avoid;break-after:avoid"));
            QVERIFY(html.contains("</thead><tbody>") && html.contains("</tbody></table>"));
            QCOMPARE(html.count("border-left:none;border-right:none"), 15);
            QCOMPARE(html.count("page-break-inside:avoid"), 4);
            for (const auto* mark : {"☐", "☑", "[ ]"}) QVERIFY(html.contains(QString("text-align:center\">") + mark + "</td>"));
            QVERIFY(html.contains("text-align:right\">43.82</td>"));
            QVERIFY(html.contains("border-top:0.75pt solid") && html.contains("border-bottom:1.5pt solid"));
            QVERIFY(!html.contains("border=\"1\""));
        }
        const auto style = documentStyle(*findStylePack("linear-stripe"));
        const QString cards = "|01 / 编译|02 · 测试|03 / 验收|\n|---|---|---|\n|构建日志|测试日志|检查结果|";
        const auto html = markdownToHtml(cards, MarkdownTarget::Document, &style);
        QCOMPARE(html.count("padding:6pt 8pt"), 6);
        QCOMPARE(html.count("border-top:1.5pt solid"), 3);
        QVERIFY(!markdownToHtml(table, MarkdownTarget::Document, &style).contains("padding:6pt 8pt"));
    }

    void markdownHeadingsStayWithFollowingParagraph()
    {
        const QString source = "# 年度报告\n\n## 目录\n\n### 备注\n\n正文";
        const auto style = documentStyle(*findStylePack("steady-blue"));
        for (const auto& html : {markdownToHtml(source), markdownToHtml(source, MarkdownTarget::Document, &style)}) {
            for (const auto& tag : QStringList{"h2", "h3"}) {
                const auto opening = QRegularExpression("<" + tag + "\\b[^>]*>").match(html).captured();
                const auto styles = opening.section('"', 1, 1).split(';');
                QVERIFY2(styles.contains("break-after:avoid"), qPrintable(opening));
            }
        }
    }

    void markdownBecomesDocumentFormatting()
    {
        const QString html = markdownToHtml(QStringLiteral(
            "<think>先想想</think># 会议通知\n正文**加粗**和*倾斜*\n- 一\n- 二\n1. 甲\n2) 乙\n"
            "| 项目 | 数量 |\n|---|---:|\n| 纸 | 3 |\n<script>alert(1)</script>\n---\n> 引用"));
        QVERIFY(!html.contains(QStringLiteral("先想想")));
        QVERIFY(html.contains(QStringLiteral("<h1>会议通知</h1>")));
        QVERIFY(html.contains(QStringLiteral("<p>正文<b>加粗</b>和<i>倾斜</i></p>")));
        QVERIFY(html.contains(QStringLiteral("<ul><li>一</li><li>二</li></ul>")));
        QVERIFY(html.contains(QStringLiteral("<ol><li>甲</li><li>乙</li></ol>")));
        QVERIFY(html.contains(QStringLiteral(">项目</th>")));
        QVERIFY(html.contains(QStringLiteral("<td>3</td>")));
        // Page-wide with a shaded header: without a width the editor squeezes every column.
        QVERIFY(html.contains(QStringLiteral("width:100%")));
        QVERIFY(html.contains(QStringLiteral("background-color:#D9E2F3")));

        // The user's screenshot: a "|" line before the separator, the header after it.
        const QString broken = QStringLiteral("|\n|------|------|------|\n| 项目 | 数值 | 单位 |\n| 温度 | 25 | °C |\n| 湿度 | 60 | % |\n| **压力** | 101 | kPa |");
        const QList<QList<QStringList>> tables = markdownTables(broken);
        QCOMPARE(tables.size(), 1);
        QCOMPARE(tables.first().size(), 4);
        QCOMPARE(tables.first().first(), (QStringList{QStringLiteral("项目"), QStringLiteral("数值"), QStringLiteral("单位")}));
        const QString fixedHtml = markdownToHtml(broken);
        QCOMPARE(fixedHtml.count(QStringLiteral("<tr>")), 4);
        QCOMPARE(fixedHtml.count(QStringLiteral("</th>")), 3);
        QVERIFY(!fixedHtml.contains(QStringLiteral("\"></th>"))); // no empty header cell
        // Uneven rows are evened out; a lone "a | b" line in a sentence is no table.
        QCOMPARE(markdownTables(QStringLiteral("| 姓名 | 电话 | 备注 |\n|---|---|---|\n| 张三 | 138 |\n| 李四 | 139 | 新 | 多出 |")).first(),
                 (QList<QStringList>{{QStringLiteral("姓名"), QStringLiteral("电话"), QStringLiteral("备注")},
                                     {QStringLiteral("张三"), QStringLiteral("138"), QString()},
                                     {QStringLiteral("李四"), QStringLiteral("139"), QStringLiteral("新 | 多出")}}));
        QVERIFY(markdownTables(QStringLiteral("选 A | 选 B 都可以。")).isEmpty());
        // What the 1.7B wrote for "两列：姓名、电话": an HTML table. The program reads it as a table.
        const QString htmlTable = QStringLiteral(
            "<p>联系人如下：</p>\n<table border=\"1\">\n<thead>\n<tr>\n<th>姓名</th>\n<th>电话</th>\n</tr>\n</thead>\n<tbody>\n"
            "<tr>\n<td>张三</td>\n<td>13800000001</td>\n</tr>\n<tr><td><b>李四</b></td><td>138&nbsp;0000&#48;002</td></tr>\n"
            "<tr><td>王五 | 小王<td>13800000003</tr>\n</tbody>\n</table>\n<h2>备注</h2><ul><li>甲 &amp; 乙</li><li>丙</li></ul>");
        const QString converted = htmlAsMarkdown(htmlTable);
        QCOMPARE(markdownTables(converted).size(), 1);
        QCOMPARE(markdownTables(converted).first(),
                 (QList<QStringList>{{QStringLiteral("姓名"), QStringLiteral("电话")},
                                     {QStringLiteral("张三"), QStringLiteral("13800000001")},
                                     {QStringLiteral("李四"), QStringLiteral("138 00000002")},
                                     {QStringLiteral("王五 ｜ 小王"), QStringLiteral("13800000003")}}));
        QVERIFY(converted.startsWith(QStringLiteral("联系人如下：\n\n| 姓名 | 电话 |")));
        QVERIFY(converted.endsWith(QStringLiteral("## 备注\n- 甲 & 乙\n- 丙")));
        QVERIFY(!converted.contains(QLatin1Char('<')));
        QVERIFY(markdownToHtml(converted).contains(QRegularExpression("<h2\\b[^>]*>备注</h2>")));
        // The columns the person named; the header the model left out is put back.
        QCOMPARE(requestedColumns(QStringLiteral("在文档最后加一个表格，两列：姓名、电话。张三 13800000001")),
                 (QStringList{QStringLiteral("姓名"), QStringLiteral("电话")}));
        QCOMPARE(requestedColumns(QStringLiteral("帮我在文末做一个表格，列出温度25℃、湿度60%、压力101kPa，列为项目、数值、单位")),
                 (QStringList{QStringLiteral("项目"), QStringLiteral("数值"), QStringLiteral("单位")}));
        QCOMPARE(requestedColumns(QStringLiteral("做个表，三列，分别是名称、数量、单价")),
                 (QStringList{QStringLiteral("名称"), QStringLiteral("数量"), QStringLiteral("单价")}));
        QCOMPARE(requestedColumns(QStringLiteral("表头是日期/事项")), (QStringList{QStringLiteral("日期"), QStringLiteral("事项")}));
        QVERIFY(requestedColumns(QStringLiteral("在文末加一个表格")).isEmpty());
        const QStringList contacts{QStringLiteral("姓名"), QStringLiteral("电话")};
        const QString noHeader = QStringLiteral("联系人：\n| 张三 | 13800000001 |\n|---|---|\n| 李四 | 13800000002 |\n| 王五 | 13800000003 |\n完");
        const QString headed = withTableHeader(noHeader, contacts);
        QVERIFY(headed.startsWith(QStringLiteral("联系人：\n| 姓名 | 电话 |")) && headed.endsWith(QStringLiteral("\n完")));
        QCOMPARE(markdownTables(headed).first().size(), 4);
        QCOMPARE(markdownTables(headed).first().at(1), (QStringList{QStringLiteral("张三"), QStringLiteral("13800000001")}));
        // The 4B's "| - | |" before the rows is no header: dropped, and the names put in its place.
        const QString dashes = QStringLiteral("| - | |\n|---|---|\n| 11月20日 | 交周报 |\n| 11月21日 | 开例会 |");
        QCOMPARE(markdownTables(dashes).first(), (QList<QStringList>{{QStringLiteral("11月20日"), QStringLiteral("交周报")},
                                                                    {QStringLiteral("11月21日"), QStringLiteral("开例会")}}));
        QCOMPARE(markdownTables(withTableHeader(dashes, {QStringLiteral("日期"), QStringLiteral("事项")})).first().first(),
                 (QStringList{QStringLiteral("日期"), QStringLiteral("事项")}));
        // A header in other words, a table that has it, or rows of words only: left as they are.
        for (const QString& kept : {QStringLiteral("| 名字 | 手机号 |\n|---|---|\n| 李四 | 13800000002 |"),
                                    QStringLiteral("| 姓名 | 电话 |\n|---|---|\n| 李四 | 13800000002 |"),
                                    QStringLiteral("| 张三 | 销售部 |\n|---|---|\n| 李四 | 市场部 |"),
                                    QStringLiteral("| 张三 | 138 | 备注 |\n|---|---|---|\n| 李四 | 139 | 无 |")})
            QCOMPARE(withTableHeader(kept, contacts), kept);
        // Text without HTML stays exactly as it is, "<" and all.
        for (const QString& kept : {QStringLiteral("a < b，且 b > c。"), QStringLiteral("## 标题\n| 甲 | 乙 |\n|---|---|\n| 1 | 2 |"),
                                    QStringLiteral("<自定义>不是网页标记")})
            QCOMPARE(htmlAsMarkdown(kept), kept);
        // After inserting: found as meant, wider than half the page; or what is wrong, in words.
        const auto block = [](int rows, int columns, const QStringList& first, int width) {
            return QJsonObject{{QStringLiteral("id"), QStringLiteral("T1")}, {QStringLiteral("rows"), rows}, {QStringLiteral("columns"), columns},
                               {QStringLiteral("firstRow"), QJsonArray::fromStringList(first)}, {QStringLiteral("width"), width}};
        };
        const QStringList header{QStringLiteral("项目"), QStringLiteral("数值"), QStringLiteral("单位")};
        QVERIFY(insertedTableProblems(tables, QJsonArray{block(4, 3, header, 100)}).isEmpty());
        QVERIFY(insertedTableProblems(tables, QJsonArray{block(5, 3, {QString()}, 30)}).contains(QStringLiteral("没有找到")));
        QVERIFY(insertedTableProblems(tables, QJsonArray{block(4, 3, header, 30)}).contains(QStringLiteral("太窄")));
        QVERIFY(html.contains(QStringLiteral("&lt;script&gt;"))); // text, never markup
        QVERIFY(!html.contains(QStringLiteral("<script>")));
        QVERIFY(html.contains(QStringLiteral("<p>引用</p>")));
        // In a reply bubble a heading is a bold line, not a giant title.
        QCOMPARE(markdownToHtml(QStringLiteral("## 要点"), MarkdownTarget::Bubble), QStringLiteral("<p><b>要点</b></p>"));
        // Office text: each line is its own paragraph.
        QCOMPARE(markdownToHtml(QStringLiteral("尊敬的各位：\n您好")), QStringLiteral("<p>尊敬的各位：</p><p>您好</p>"));
    }

    void rewritesComeBackClean()
    {
        QCOMPARE(cleanRewrite(QStringLiteral("以下是润色后的文字：\n\n“今天**天气**很好。”")), QStringLiteral("今天天气很好。"));
        QCOMPARE(cleanRewrite(QStringLiteral("第一段。\n\n第二段。")), QStringLiteral("第一段。\n\n第二段。"));
        QCOMPARE(cleanRewrite(QStringLiteral("```\n## 标题\n```")), QStringLiteral("标题"));
        // Quotes inside the text are kept.
        QCOMPARE(cleanRewrite(QStringLiteral("他说“好”，我说“行”。")), QStringLiteral("他说“好”，我说“行”。"));
        QCOMPARE(cleanRewrite(QStringLiteral("<think>嗯</think>结果")), QStringLiteral("结果"));
        // A note about the answer at its end is dropped (seen with the 1.7B model).
        QCOMPARE(cleanRewrite(QStringLiteral("第一段。\n\n第二段。\n\n（注：以上内容基于现有信息进行合理扩展。）")),
                 QStringLiteral("第一段。\n\n第二段。"));
        QCOMPARE(cleanRewrite(QStringLiteral("注意安全。")), QStringLiteral("注意安全。")); // a sentence, not a note
        // Markdown's two-space line breaks must not reach the document (seen in a real session).
        QCOMPARE(cleanRewrite(QStringLiteral("关于开展安全培训的通知  \n各部门：  \n请准时参加。\t\n行政部")),
                 QStringLiteral("关于开展安全培训的通知\n各部门：\n请准时参加。\n行政部"));
    }

    void conversationsAreKeptOnePerFile()
    {
        QTemporaryDir folder;
        ConversationStore store(folder.path());
        Conversation first = ConversationStore::create(QStringLiteral("D:/文档/通知.docx"), QStringLiteral("通知.docx"));
        first.title = ConversationStore::titleFrom(QStringLiteral("/插入 一段很长很长的文字，用来看看标题会不会被截短到二十四个字以内"));
        QCOMPARE(first.title, QStringLiteral("插入 一段很长很长的文字，用来看看标题会不会被截…"));
        first.messages = {{QStringLiteral("user"), QString(), QStringLiteral("你好"), true, false},
                          {QStringLiteral("assistant"), QStringLiteral("本地 AI"), QStringLiteral("**你好**"), true, true}};
        first.modelHistory = QJsonArray{QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                                                    {QStringLiteral("content"), QStringLiteral("你好")}}};
        QVERIFY(store.save(first));
        Conversation second = ConversationStore::create(QString(), QStringLiteral("未命名文档 1"));
        second.updated = first.updated.addSecs(60);
        second.messages = {{QStringLiteral("user"), QString(), QStringLiteral("再见"), true, false}};
        QVERIFY(store.save(second));

        const QList<Conversation> listed = ConversationStore(folder.path()).list(); // read back from the files
        QCOMPARE(listed.size(), 2);
        QCOMPARE(listed[0].id, second.id); // newest first
        const Conversation& back = listed[1];
        QCOMPARE(back.documentPath, QStringLiteral("D:/文档/通知.docx"));
        QCOMPARE(back.messages.size(), 2);
        QVERIFY(back.messages[1].markdown);
        QCOMPARE(back.modelHistory, first.modelHistory);

        QVERIFY(store.rename(first.id, QStringLiteral("  我起的名字 ")));
        QCOMPARE(store.load(first.id)->title, QStringLiteral("我起的名字"));
        QVERIFY(store.load(first.id)->titleChosen);
        QVERIFY(!store.load(QStringLiteral("../evil")));  // ids are never paths
        QVERIFY(!store.remove(QStringLiteral("..\\x")));
        QCOMPARE(store.removeAllExcept(second.id), 1);
        QCOMPARE(store.list().size(), 1);
        QVERIFY(store.remove(second.id));
        QVERIFY(store.list().isEmpty());

        ConversationStore memory; // no folder: kept while the program runs
        QVERIFY(memory.save(first));
        QCOMPARE(memory.list().size(), 1);
    }

    void structureAndStyleCommandsTakeTypedArguments()
    {
        const auto check = [](const QString& name, const QJsonObject& arguments) {
            return validateCommand({name, arguments, CommandSource::Assistant});
        };
        QVERIFY(check(QStringLiteral("table.setCell"), {{QStringLiteral("table"), 1}, {QStringLiteral("row"), 2},
                                                         {QStringLiteral("column"), 3}, {QStringLiteral("text"), QStringLiteral("1200")}}).ok);
        // Small models often quote numbers; that is accepted.
        QVERIFY(check(QStringLiteral("table.setCell"), {{QStringLiteral("table"), QStringLiteral("1")}, {QStringLiteral("row"), QStringLiteral("2")},
                                                         {QStringLiteral("column"), QStringLiteral("3")}, {QStringLiteral("text"), QStringLiteral("x")}}).ok);
        QCOMPARE(check(QStringLiteral("table.setCell"), {{QStringLiteral("table"), 0}, {QStringLiteral("row"), 2},
                                                          {QStringLiteral("column"), 3}, {QStringLiteral("text"), QStringLiteral("x")}}).code,
                 QStringLiteral("invalid_argument"));
        QCOMPARE(check(QStringLiteral("table.setCell"), {{QStringLiteral("table"), 1.5}, {QStringLiteral("row"), 2},
                                                          {QStringLiteral("column"), 3}, {QStringLiteral("text"), QStringLiteral("x")}}).code,
                 QStringLiteral("invalid_argument"));
        QVERIFY(check(QStringLiteral("format.cells"), {{QStringLiteral("table"), 1}, {QStringLiteral("rows"), QStringLiteral("1")},
                                                        {QStringLiteral("bold"), true}, {QStringLiteral("fill"), QStringLiteral("#D9E2F3")},
                                                        {QStringLiteral("align"), QStringLiteral("center")}}).ok);
        QVERIFY(check(QStringLiteral("format.cells"), {{QStringLiteral("table"), 1}, {QStringLiteral("fill"), QStringLiteral("none")}}).ok);
        QCOMPARE(check(QStringLiteral("format.cells"), {{QStringLiteral("table"), 1}, {QStringLiteral("color"), QStringLiteral("none")}}).code,
                 QStringLiteral("invalid_argument")); // text color cannot be "none"
        QCOMPARE(check(QStringLiteral("format.cells"), {{QStringLiteral("table"), 1}, {QStringLiteral("bold"), QStringLiteral("yes")}}).code,
                 QStringLiteral("invalid_argument"));
        QCOMPARE(check(QStringLiteral("format.cells"), {{QStringLiteral("table"), 1}, {QStringLiteral("color"), QStringLiteral("red")}}).code,
                 QStringLiteral("invalid_argument"));
        QVERIFY(check(QStringLiteral("format.paragraphs"), {{QStringLiteral("paragraphs"), QStringLiteral("2-3")},
                                                            {QStringLiteral("style"), QStringLiteral("heading2")}}).ok);
        QCOMPARE(check(QStringLiteral("format.text"), {{QStringLiteral("find"), QStringLiteral("重要")}, {QStringLiteral("fontSize"), 100}}).code,
                 QStringLiteral("invalid_argument"));

        // As tools: real JSON types, so a model or MCP client sends numbers and booleans.
        QHash<QString, QJsonObject> tools;
        for (const QJsonValue& tool : commandCatalogJson()) tools.insert(tool.toObject().value(QStringLiteral("name")).toString(), tool.toObject());
        const auto property = [&tools](const QString& tool, const QString& name) {
            return tools.value(tool).value(QStringLiteral("inputSchema")).toObject().value(QStringLiteral("properties")).toObject()
                .value(name).toObject();
        };
        QCOMPARE(property(QStringLiteral("table.setCell"), QStringLiteral("row")).value(QStringLiteral("type")).toString(), QStringLiteral("integer"));
        QCOMPARE(property(QStringLiteral("table.setCell"), QStringLiteral("row")).value(QStringLiteral("minimum")).toInt(), 1);
        QCOMPARE(property(QStringLiteral("format.cells"), QStringLiteral("bold")).value(QStringLiteral("type")).toString(), QStringLiteral("boolean"));
        QVERIFY(property(QStringLiteral("format.cells"), QStringLiteral("fill")).value(QStringLiteral("pattern")).toString().contains(QStringLiteral("none")));
        const auto readOnly = [&tools](const QString& tool) {
            return tools.value(tool).value(QStringLiteral("annotations")).toObject().value(QStringLiteral("readOnlyHint")).toBool();
        };
        QVERIFY(readOnly(QStringLiteral("document.outline")) && readOnly(QStringLiteral("table.read")) && readOnly(QStringLiteral("selection.select")));
        QVERIFY(!readOnly(QStringLiteral("table.setCell")) && !readOnly(QStringLiteral("format.cells")) && !readOnly(QStringLiteral("format.text")));
    }

    void tablePlansAreCheckedAgainstTheTable()
    {
        const auto cell = [](const QString& text, bool bold = false) {
            QJsonObject object{{QStringLiteral("text"), text}};
            if (bold) object.insert(QStringLiteral("bold"), true);
            return object;
        };
        const TableGrid grid = tableGridFrom({{QStringLiteral("rows"), QJsonArray{
            QJsonArray{cell(QStringLiteral("品名")), cell(QStringLiteral("单价")), cell(QStringLiteral("数量")), cell(QStringLiteral("金额"))},
            QJsonArray{cell(QStringLiteral("笔计本")), cell(QStringLiteral("12")), cell(QStringLiteral("10")), cell(QStringLiteral("120"))},
            QJsonArray{cell(QStringLiteral("签字笔")), cell(QStringLiteral("3")), cell(QStringLiteral("20")), cell(QString())}}}});
        const QString prompt = tableForPrompt(grid, 1);
        QVERIFY(prompt.contains(QStringLiteral("表格 T1，3 行 4 列")));
        QVERIFY(prompt.contains(QStringLiteral("R2C1：笔计本")));
        QVERIFY(prompt.contains(QStringLiteral("R3C4：（空）")));
        QCOMPARE(tablePlace(1, 1, 1, 4), QStringLiteral("第 1 行第 1–4 列"));
        QCOMPARE(tablePlace(2, 3, 5, 3), QStringLiteral("第 2–5 行第 3 列"));

        const QString answer = QStringLiteral(R"({"plan":[
            {"cells":"R2C1","change":"text","reason":"错别字","value":"笔记本"},
            {"cells":"R3C4","change":"text","reason":"3×20=60","value":"60"},
            {"cells":"R1C1-R1C4","change":"bold","reason":"表头加粗","value":"true"},
            {"cells":"R1","change":"align","reason":"表头居中","value":"居中"},
            {"cells":"C2","change":"align","reason":"数字右对齐","value":"right"},
            {"cells":"R2C2","change":"text","reason":"没变","value":"12"},
            {"cells":"R9C9","change":"text","reason":"没有这格","value":"x"},
            {"cells":"R2C1-R2C2","change":"text","reason":"文字只能一格一格改","value":"x"},
            {"cells":"r1c1","change":"fill","reason":"底色","value":"#d9e2f3"},
            {"cells":"R1C1","change":"fill","reason":"不是颜色","value":"好看一点"},
            {"cells":"R2C4","change":"fontSize","reason":"太大","value":"100"},
            {"cells":"R1C1-R1C4","change":"bold","reason":"重复","value":true},
            {"cells":"R2C3","change":"underline","reason":"不支持","value":"true"}]})");
        const QList<PlannedEdit> plan = parseTablePlan(answer, grid, 1);
        QCOMPARE(plan.size(), 6);
        QCOMPARE(plan[0].command.name, QStringLiteral("table.setCell"));
        QCOMPARE(plan[0].command.arguments.value(QStringLiteral("row")).toInt(), 2);
        QCOMPARE(plan[0].command.arguments.value(QStringLiteral("text")).toString(), QStringLiteral("笔记本"));
        QCOMPARE(plan[0].place, QStringLiteral("第 2 行第 1 列"));
        QCOMPARE(plan[0].before, QStringLiteral("笔计本"));
        QCOMPARE(plan[1].command.arguments.value(QStringLiteral("column")).toInt(), 4);
        QCOMPARE(plan[2].command.name, QStringLiteral("format.cells"));
        QCOMPARE(plan[2].command.arguments.value(QStringLiteral("rows")).toString(), QStringLiteral("1"));
        QCOMPARE(plan[2].command.arguments.value(QStringLiteral("columns")).toString(), QStringLiteral("1-4"));
        QVERIFY(plan[2].command.arguments.value(QStringLiteral("bold")).toBool());
        QCOMPARE(plan[3].command.arguments.value(QStringLiteral("align")).toString(), QStringLiteral("center"));
        QCOMPARE(plan[4].command.arguments.value(QStringLiteral("rows")).toString(), QStringLiteral("1-3"));
        QCOMPARE(plan[4].command.arguments.value(QStringLiteral("columns")).toString(), QStringLiteral("2"));
        QCOMPARE(plan[5].command.arguments.value(QStringLiteral("fill")).toString(), QStringLiteral("#D9E2F3"));
        for (const PlannedEdit& edit : plan) QVERIFY(validateCommand(edit.command).ok);

        // Nothing that is already so: a bold header stays as it is.
        const TableGrid boldHeader = tableGridFrom({{QStringLiteral("rows"), QJsonArray{
            QJsonArray{cell(QStringLiteral("姓名"), true), cell(QStringLiteral("电话"), true)}}}});
        QVERIFY(parseTablePlan(QStringLiteral(R"({"plan":[{"cells":"R1","change":"bold","reason":"r","value":"true"}]})"), boldHeader, 2).isEmpty());
        QVERIFY(parseTablePlan(QStringLiteral("不是 JSON"), grid, 1).isEmpty());

        // The ways a small model really words a plan (Qwen3 1.7B on the built-in engine):
        // "bold: true", "align: center", color names, cell lists, Chinese font sizes.
        const QList<PlannedEdit> worded = parseTablePlan(QStringLiteral(R"({"plan":[
            {"cells":"R1C1-R1C4","change":"bold","reason":"r","value":"bold: true"},
            {"cells":"R1C1 - R1C4","change":"align","reason":"r","value":"align: center"},
            {"cells":"R1","change":"fill","reason":"r","value":"浅蓝色"},
            {"cells":"R2C4，R3C4","change":"text","reason":"r","value":"text: 0"},
            {"cells":"R2C2、R3C2","change":"对齐","reason":"r","value":"右对齐"},
            {"cells":"R2C1","change":"fontSize","reason":"r","value":"小四"},
            {"cells":"R3C1","change":"color","reason":"r","value":"red"},
            {"cells":"R1C1-R1C4","change":"bold","reason":"r","value":"取消加粗"}]})"), grid, 1);
        QCOMPARE(worded.size(), 9);
        QVERIFY(worded[0].command.arguments.value(QStringLiteral("bold")).toBool());
        QCOMPARE(worded[1].command.arguments.value(QStringLiteral("align")).toString(), QStringLiteral("center"));
        QCOMPARE(worded[1].command.arguments.value(QStringLiteral("columns")).toString(), QStringLiteral("1-4"));
        QCOMPARE(worded[2].command.arguments.value(QStringLiteral("fill")).toString(), QStringLiteral("#DDEBF7")); // light, for a fill
        QCOMPARE(worded[3].command.arguments.value(QStringLiteral("row")).toInt(), 2); // a list: one change per cell
        QCOMPARE(worded[3].command.arguments.value(QStringLiteral("text")).toString(), QStringLiteral("0"));
        QCOMPARE(worded[4].command.arguments.value(QStringLiteral("row")).toInt(), 3);
        QCOMPARE(worded[5].command.arguments.value(QStringLiteral("align")).toString(), QStringLiteral("right"));
        QCOMPARE(worded[6].command.arguments.value(QStringLiteral("rows")).toString(), QStringLiteral("3"));
        QCOMPARE(worded[7].command.arguments.value(QStringLiteral("fontSize")).toInt(), 12);
        QCOMPARE(worded[8].command.arguments.value(QStringLiteral("color")).toString(), QStringLiteral("#C00000")); // strong, for text
        // "取消加粗" on a header that is not bold: nothing to do, so it is not listed.
        for (const PlannedEdit& edit : worded) QVERIFY(validateCommand(edit.command).ok);

        // When a typed request is about a table.
        QVERIFY(tableRequest(QStringLiteral("帮我检查一下表格"), false));
        QVERIFY(tableRequest(QStringLiteral("把表头加粗居中"), false));
        QVERIFY(tableRequest(QStringLiteral("看看平均分有没有算错"), true));
        QVERIFY(tableRequest(QStringLiteral("帮我改改"), true));
        QVERIFY(!tableRequest(QStringLiteral("帮我改改"), false));
        QVERIFY(!tableRequest(QStringLiteral("这张表是什么意思？"), true));
        QVERIFY(!tableRequest(QStringLiteral("做一个表格"), false));
        // A new table, wherever the words are, even with the cursor in a table.
        for (const char* request : {"帮我在文末做一个表格，列出温度、湿度", "在文档最后加一个表格，两列：姓名、电话",
                                    "插入表格", "把下面的数据整理成表格", "在后面再加一张新表格", "列一个表格比较三种方案"})
            QVERIFY2(!tableRequest(QString::fromUtf8(request), true), request);
        // Changes to the table that is there stay table requests.
        for (const char* request : {"增加表格的行高", "表格加一个表头", "给表格增加一列", "在表格里插入一行合计",
                                    "把表格做成三列", "表格的字体加粗"})
            QVERIFY2(tableRequest(QString::fromUtf8(request), false), request);
        QVERIFY(!tableRequest(QStringLiteral("/保存"), true));
        QCOMPARE(tableNumberIn(QStringLiteral("把第二张表格的表头加粗")), 2);
        QCOMPARE(tableNumberIn(QStringLiteral("表3里的数字右对齐")), 3);
        QCOMPARE(tableNumberIn(QStringLiteral("检查 T2")), 2);
        QCOMPARE(tableNumberIn(QStringLiteral("把表头加粗")), 0);

        const TaskSpec* task = findTask(QStringLiteral("table"));
        QVERIFY(task && !task->offered && task->output == TaskOutput::TablePlan);
        const QJsonArray messages = taskMessages(*task, {prompt, QStringLiteral("帮我检查一下表格"), QString()});
        const QString user = messages.last().toObject().value(QStringLiteral("content")).toString();
        QVERIFY(user.contains(QStringLiteral("帮我检查一下表格")) && user.contains(QStringLiteral("R2C1：笔计本"))
                && user.contains(QStringLiteral("不要把整张表重写")));
        const QJsonObject schema = taskFormat(*task);
        QVERIFY(schema.value(QStringLiteral("properties")).toObject().contains(QStringLiteral("plan")));
    }

    void tableArithmeticIsTheProgramsJob()
    {
        // Tables unlike the live-test samples: money with signs and decimals, thousands separators.
        const auto grid = [](const QList<QStringList>& rows) {
            QJsonArray array;
            for (const QStringList& row : rows) {
                QJsonArray cells;
                for (const QString& text : row) cells.append(QJsonObject{{QStringLiteral("text"), text}});
                array.append(cells);
            }
            return tableGridFrom({{QStringLiteral("rows"), array}});
        };
        double value = 0;
        QVERIFY(cellNumber(QStringLiteral("¥8.50"), &value) && value == 8.5);
        QVERIFY(cellNumber(QStringLiteral("1,200"), &value) && value == 1200);
        QVERIFY(cellNumber(QStringLiteral("85 g"), &value) && value == 85);
        QVERIFY(cellNumber(QStringLiteral("120元"), &value) && value == 120);
        for (const char* text : {"2026-11-04", "09:00-11:30", "11月3日", "AA x1", "138 0013 8000", "", "M350 Pro"})
            QVERIFY2(!cellNumber(QString::fromUtf8(text), &value), text);

        const TableGrid expenses = grid({{QStringLiteral("项目"), QStringLiteral("单价"), QStringLiteral("数量"), QStringLiteral("小计")},
                                         {QStringLiteral("打印纸"), QStringLiteral("¥25.00"), QStringLiteral("4"), QStringLiteral("¥100.00")},
                                         {QStringLiteral("墨盒"), QStringLiteral("¥180.00"), QStringLiteral("2"), QStringLiteral("¥360.00")},
                                         {QStringLiteral("快递"), QStringLiteral("¥12.50"), QStringLiteral("3"), QStringLiteral("¥36.50")},
                                         {QStringLiteral("胶带"), QStringLiteral("¥4.00"), QStringLiteral("6"), QStringLiteral("¥24.00")}});
        QList<TableFormula> formulas = tableFormulas(expenses);
        QCOMPARE(formulas.size(), 1);
        QCOMPARE(formulas[0].column, 4);
        QVERIFY(formulas[0].product);
        QCOMPARE(formulas[0].from, (QList<int>{2, 3}));
        QCOMPARE(formulas[0].wrong.size(), 1);
        QCOMPARE(formulas[0].wrong[0].row, 4);
        QCOMPARE(formulas[0].wrong[0].after, QStringLiteral("¥37.50")); // written the way the column is
        const QString facts = formulaFacts(expenses, formulas);
        QVERIFY2(facts.contains(QStringLiteral("第 4 列（小计） = 第 2 列 × 第 3 列（单价 × 数量）")), qPrintable(facts));
        QVERIFY2(facts.contains(QStringLiteral("R4C4 应为 ¥37.50（表里写的是 ¥36.50）")), qPrintable(facts));

        // The model's plan is held to it: a miscalculation and a change to a number that
        // adds up are dropped; a right answer is kept in the column's own format.
        const QString answer = QStringLiteral(R"({"plan":[
            {"cells":"R4C4","change":"text","reason":"算错","value":"¥38.00"},
            {"cells":"R2C4","change":"text","reason":"看着不对","value":"¥90.00"},
            {"cells":"R3C1","change":"text","reason":"写全","value":"墨盒（黑色）"},
            {"cells":"R1","change":"bold","reason":"表头","value":"true"}]})");
        QList<PlannedEdit> plan = withFormulaFixes(parseTablePlan(answer, expenses, 1), expenses, 1, formulas, true);
        QCOMPARE(plan.size(), 3);
        QCOMPARE(plan[0].command.arguments.value(QStringLiteral("text")).toString(), QStringLiteral("¥37.50"));
        QCOMPARE(plan[0].command.arguments.value(QStringLiteral("row")).toInt(), 4);
        QVERIFY(plan[0].reason.contains(QStringLiteral("单价 × 数量")));
        QCOMPARE(plan[1].after, QStringLiteral("墨盒（黑色）"));
        QCOMPARE(plan[2].command.name, QStringLiteral("format.cells"));
        // Not asked to check: nothing is added, the wrong numbers still go.
        plan = withFormulaFixes(parseTablePlan(answer, expenses, 1), expenses, 1, formulas, false);
        QCOMPARE(plan.size(), 2);
        // The model got it right: one change, not two, with the column's sign kept.
        plan = withFormulaFixes(parseTablePlan(QStringLiteral(R"({"plan":[{"cells":"R4C4","change":"text","reason":"r","value":"37.5"}]})"),
                                               expenses, 1), expenses, 1, formulas, true);
        QCOMPARE(plan.size(), 1);
        QCOMPARE(plan[0].command.arguments.value(QStringLiteral("text")).toString(), QStringLiteral("¥37.50"));
        for (const PlannedEdit& edit : plan) QVERIFY(validateCommand(edit.command).ok);

        // A sum of the columns before it, with thousands separators.
        const TableGrid sales = grid({{QStringLiteral("门店"), QStringLiteral("一月"), QStringLiteral("二月"), QStringLiteral("三月"), QStringLiteral("季度合计")},
                                      {QStringLiteral("东区"), QStringLiteral("1,200"), QStringLiteral("1,350"), QStringLiteral("1,100"), QStringLiteral("3,650")},
                                      {QStringLiteral("西区"), QStringLiteral("980"), QStringLiteral("1,020"), QStringLiteral("1,005"), QStringLiteral("3,005")},
                                      {QStringLiteral("南区"), QStringLiteral("1,500"), QStringLiteral("1,480"), QStringLiteral("1,620"), QStringLiteral("4,500")}});
        formulas = tableFormulas(sales);
        QCOMPARE(formulas.size(), 1);
        QVERIFY(!formulas[0].product);
        QCOMPARE(formulas[0].from, (QList<int>{2, 3, 4}));
        QCOMPARE(formulas[0].wrong.size(), 1);
        QCOMPARE(formulas[0].wrong[0].after, QStringLiteral("4,600"));
        QVERIFY(formulaFacts(sales, formulas).contains(QStringLiteral("第 2–4 列之和")));

        // A balance: last month + income − spending (one row wrong: 500 + 300 − 420 is 380).
        const TableGrid balance = grid({{QStringLiteral("账户"), QStringLiteral("上月"), QStringLiteral("收入"), QStringLiteral("支出"), QStringLiteral("余额")},
                                        {QStringLiteral("现金"), QStringLiteral("1200"), QStringLiteral("800"), QStringLiteral("650"), QStringLiteral("1350")},
                                        {QStringLiteral("备用金"), QStringLiteral("500"), QStringLiteral("300"), QStringLiteral("420"), QStringLiteral("280")},
                                        {QStringLiteral("活动经费"), QStringLiteral("2000"), QStringLiteral("0"), QStringLiteral("760"), QStringLiteral("1240")},
                                        {QStringLiteral("零用"), QStringLiteral("90"), QStringLiteral("60"), QStringLiteral("35"), QStringLiteral("115")}});
        formulas = tableFormulas(balance);
        QCOMPARE(formulas.size(), 1);
        QCOMPARE(formulas[0].column, 5);
        QCOMPARE(formulas[0].signs, (QList<int>{1, 1, -1}));
        QCOMPARE(formulas[0].wrong.size(), 1);
        QCOMPARE(formulas[0].wrong[0].row, 3);
        QCOMPARE(formulas[0].wrong[0].after, QStringLiteral("380"));
        QVERIFY2(formulaFacts(balance, formulas).contains(QStringLiteral("第 2 列 + 第 3 列 − 第 4 列（上月 + 收入 − 支出）")),
                 qPrintable(formulaFacts(balance, formulas)));
        plan = withFormulaFixes({}, balance, 1, formulas, true);
        QCOMPARE(plan.size(), 1);
        QVERIFY(plan[0].reason.contains(QStringLiteral("上月 + 收入 − 支出")));

        // Too little evidence (two rows), or no relation at all: nothing is claimed.
        QVERIFY(tableFormulas(grid({{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")},
                                    {QStringLiteral("2"), QStringLiteral("3"), QStringLiteral("6")},
                                    {QStringLiteral("4"), QStringLiteral("5"), QStringLiteral("20")}})).isEmpty());
        QVERIFY(tableFormulas(grid({{QStringLiteral("姓名"), QStringLiteral("年龄"), QStringLiteral("工号")},
                                    {QStringLiteral("甲"), QStringLiteral("31"), QStringLiteral("1024")},
                                    {QStringLiteral("乙"), QStringLiteral("27"), QStringLiteral("1187")},
                                    {QStringLiteral("丙"), QStringLiteral("45"), QStringLiteral("1302")}})).isEmpty());

        QVERIFY(checkRequest(QStringLiteral("帮我检查一下这个表格")));
        QVERIFY(checkRequest(QStringLiteral("看看总分有没有算错")));
        QVERIFY(checkRequest(QStringLiteral("Please check the totals")));
        QVERIFY(!checkRequest(QStringLiteral("把表头加粗居中")));
        QVERIFY(!checkRequest(QStringLiteral("In the table, make the header row bold")));

        // Naming a column points at its table; a request to write something is not about one.
        const QJsonArray blocks{QJsonObject{{QStringLiteral("id"), QStringLiteral("P1")}},
                                QJsonObject{{QStringLiteral("id"), QStringLiteral("T1")},
                                            {QStringLiteral("firstRow"), QJsonArray{QStringLiteral("姓名"), QStringLiteral("1"), QStringLiteral("总分")}}},
                                QJsonObject{{QStringLiteral("id"), QStringLiteral("T2")},
                                            {QStringLiteral("firstRow"), QJsonArray{QStringLiteral("事项"), QStringLiteral("负责人")}}}};
        QCOMPARE(tableMentionedIn(QStringLiteral("看看总分有没有算错"), blocks), 1);
        QCOMPARE(tableMentionedIn(QStringLiteral("负责人都写全名"), blocks), 2);
        QCOMPARE(tableMentionedIn(QStringLiteral("第1条要改"), blocks), 0); // a number is not a name
        QVERIFY(!tableRequest(QStringLiteral("帮我写一段关于总分的说明"), true));
    }

    void aCleanUpTheModelBeganIsFinished()
    {
        const auto grid = [](const QList<QStringList>& rows) {
            QJsonArray array;
            for (const QStringList& row : rows) {
                QJsonArray cells;
                for (const QString& text : row) cells.append(QJsonObject{{QStringLiteral("text"), text}});
                array.append(cells);
            }
            return tableGridFrom({{QStringLiteral("rows"), array}});
        };
        const TableGrid phones = grid({{QStringLiteral("单位"), QStringLiteral("座机"), QStringLiteral("邮箱")},
                                       {QStringLiteral("总部"), QStringLiteral("010-6552-1234"), QStringLiteral("hq@example.cn")},
                                       {QStringLiteral("上海"), QStringLiteral("021 5478 9900"), QStringLiteral("sh@example,cn")},
                                       {QStringLiteral("深圳"), QStringLiteral("0755-8833-112"), QStringLiteral("sz@example.cn")},
                                       {QStringLiteral("成都"), QStringLiteral("已停用"), QStringLiteral("cd@example.cn")},
                                       {QStringLiteral("杭州"), QStringLiteral("0571 8800 99"), QStringLiteral("hz@example,cn")}});
        const QString answer = QStringLiteral(R"({"plan":[
            {"cells":"R2C2","change":"text","reason":"去掉横线","value":"01065521234"},
            {"cells":"R3C2","change":"text","reason":"去掉空格","value":"02154789900"},
            {"cells":"R3C3","change":"text","reason":"逗号改点","value":"sh@example.cn"}]})");
        const QList<PlannedEdit> model = parseTablePlan(answer, phones, 1);
        QCOMPARE(model.size(), 3);
        const QList<PlannedEdit> plan = withSameCleanup(model, phones, 1, QStringLiteral("座机号码统一写成纯数字"));
        // Row 4 becomes 11 digits like the others; row 6 would be 10 digits, so it is left
        // to the person; "已停用" has nothing to take out; the e-mail column was not a clean-up.
        QCOMPARE(plan.size(), 4);
        QCOMPARE(plan[3].command.arguments.value(QStringLiteral("row")).toInt(), 4);
        QCOMPARE(plan[3].command.arguments.value(QStringLiteral("column")).toInt(), 2);
        QCOMPARE(plan[3].after, QStringLiteral("07558833112"));
        QVERIFY(validateCommand(plan[3].command).ok);
        // Not asked to make anything uniform: the plan stays the model's.
        QCOMPARE(withSameCleanup(model, phones, 1, QStringLiteral("把上海的座机改对")).size(), 3);
    }

    void theRequestDecidesWhereAndHow()
    {
        const auto grid = [](const QList<QStringList>& rows) {
            QJsonArray array;
            for (const QStringList& row : rows) {
                QJsonArray cells;
                for (const QString& text : row) cells.append(QJsonObject{{QStringLiteral("text"), text}});
                array.append(cells);
            }
            return tableGridFrom({{QStringLiteral("rows"), array}});
        };
        const TableGrid orders = grid({{QStringLiteral("订单号"), QStringLiteral("客户"), QStringLiteral("发货日期"), QStringLiteral("状态"), QStringLiteral("金额")},
                                       {QStringLiteral("A-01"), QStringLiteral("华东"), QStringLiteral("2026/3/7"), QStringLiteral("已发货"), QStringLiteral("300")},
                                       {QStringLiteral("A-02"), QStringLiteral("华南"), QStringLiteral("3月9日"), QStringLiteral("待发货"), QStringLiteral("120")},
                                       {QStringLiteral("A-03"), QStringLiteral("华北"), QStringLiteral("2026.03.12"), QStringLiteral("已发货"), QStringLiteral("80")}});
        // A confused item ("bold" with a value that is neither yes/no nor the cell's text) is dropped;
        // the cell's own text, or "bold: true; fill: …", counts.
        QList<PlannedEdit> plan = parseTablePlan(QStringLiteral(R"({"plan":[
            {"cells":"R2C5","change":"bold","reason":"r","value":"单价"},
            {"cells":"R1C1","change":"bold","reason":"r","value":"订单号"},
            {"cells":"R1C2-R1C5","change":"bold","reason":"r","value":"客户|发货日期|状态|金额"},
            {"cells":"R3C1","change":"bold","reason":"r","value":"italic: true; fill: #EEEEEE"}]})"), orders, 1);
        QCOMPARE(plan.size(), 4);
        QCOMPARE(plan[0].command.arguments.value(QStringLiteral("columns")).toString(), QStringLiteral("1"));
        QCOMPARE(plan[1].command.arguments.value(QStringLiteral("columns")).toString(), QStringLiteral("2-5"));
        QVERIFY(plan[2].command.arguments.value(QStringLiteral("italic")).toBool());
        QCOMPARE(plan[3].command.arguments.value(QStringLiteral("fill")).toString(), QStringLiteral("#EEEEEE"));

        // "已发货的行": the cell the model marked goes to its whole row; "金额那一列": the header goes to the column.
        plan = parseTablePlan(QStringLiteral(R"({"plan":[
            {"cells":"R2C4","change":"fill","reason":"r","value":"#E2EFDA"},
            {"cells":"R4C4","change":"fill","reason":"r","value":"#E2EFDA"}]})"), orders, 1);
        plan = withRequestedScope(plan, orders, 1, QStringLiteral("已发货的行都标成浅绿色"));
        QCOMPARE(plan.size(), 2);
        QCOMPARE(plan[0].command.arguments.value(QStringLiteral("columns")).toString(), QStringLiteral("1-5"));
        QCOMPARE(plan[0].place, QStringLiteral("第 2 行第 1–5 列"));
        plan = parseTablePlan(QStringLiteral(R"({"plan":[{"cells":"R1C5","change":"align","reason":"r","value":"right"}]})"), orders, 1);
        plan = withRequestedScope(plan, orders, 1, QStringLiteral("金额那一列右对齐"));
        QCOMPARE(plan[0].command.arguments.value(QStringLiteral("rows")).toString(), QStringLiteral("1-4"));
        // Formats the request names but the plan left out, added on the plan's place.
        plan = parseTablePlan(QStringLiteral(R"({"plan":[{"cells":"R1C1-R1C5","change":"fill","reason":"r","value":"#FFF2CC"}]})"), orders, 1);
        plan = withRequestedScope(plan, orders, 1, QStringLiteral("表头加粗、居中，底色用浅黄色"));
        QCOMPARE(plan.size(), 3);
        QVERIFY(plan[1].command.arguments.value(QStringLiteral("bold")).toBool());
        QCOMPARE(plan[1].command.arguments.value(QStringLiteral("columns")).toString(), QStringLiteral("1-5"));
        QCOMPARE(plan[2].command.arguments.value(QStringLiteral("align")).toString(), QStringLiteral("center"));
        for (const PlannedEdit& edit : plan) QVERIFY(validateCommand(edit.command).ok);
        // A request about rows or columns of its own is not completed by guesswork.
        QCOMPARE(withRequestedScope(parseTablePlan(QStringLiteral(R"({"plan":[{"cells":"R1","change":"bold","reason":"r","value":"true"}]})"), orders, 1),
                                    orders, 1, QStringLiteral("表头加粗，金额列右对齐")).size(), 1);

        // Dates are rewritten by the program, in the style the request shows.
        CellDate date;
        QVERIFY(cellDate(QStringLiteral("2026/3/7"), &date) && date.year == 2026 && date.month == 3 && date.day == 7);
        QVERIFY(cellDate(QStringLiteral("3月9日"), &date) && date.year == 0 && date.day == 9);
        QVERIFY(!cellDate(QStringLiteral("2026/13/40"), &date));
        QVERIFY(!cellDate(QStringLiteral("09:00-11:30"), &date));
        const QList<PlannedEdit> model = parseTablePlan(QStringLiteral(R"({"plan":[
            {"cells":"R2C3","change":"text","reason":"抄了例子","value":"2026-03-01"},
            {"cells":"R2C2","change":"text","reason":"写全","value":"华东区"}]})"), orders, 1);
        plan = withDateStyle(model, orders, 1, QStringLiteral("发货日期统一写成 2026-03-01 这样"));
        QCOMPARE(plan.size(), 4);
        QCOMPARE(plan[0].after, QStringLiteral("2026-03-07"));
        QCOMPARE(plan[1].after, QStringLiteral("2026-03-09")); // the column's year
        QCOMPARE(plan[2].after, QStringLiteral("2026-03-12"));
        QCOMPARE(plan[3].after, QStringLiteral("华东区"));
        plan = withDateStyle({}, orders, 1, QStringLiteral("日期都改成“3月1日”的写法"));
        QCOMPARE(plan.size(), 2);
        QCOMPARE(plan[0].after, QStringLiteral("3月7日"));
        QCOMPARE(plan[1].after, QStringLiteral("3月12日"));
        QVERIFY(withDateStyle(model, orders, 1, QStringLiteral("把客户写全")).size() == 2); // no date style asked for

        // Typos found by proofreading the cells' words become cell edits.
        const TableGrid items = grid({{QStringLiteral("名称"), QStringLiteral("备注")},
                                      {QStringLiteral("按装费"), QStringLiteral("含上门按装")},
                                      {QStringLiteral("运费"), QStringLiteral("12")}});
        const QString words = tableTexts(items);
        QVERIFY(words.contains(QStringLiteral("按装费")) && !words.contains(QStringLiteral("12")));
        const QList<Correction> typos = parseCorrections(
            QStringLiteral(R"({"corrections":[{"error":"按装","fix":"安装","reason":"错别字"}]})"), words);
        plan = withTypoFixes({}, typos, items, 1);
        QCOMPARE(plan.size(), 2);
        QCOMPARE(plan[0].after, QStringLiteral("安装费"));
        QCOMPARE(plan[1].after, QStringLiteral("含上门安装"));
        QVERIFY(words.contains(QStringLiteral("备注：含上门按装"))); // each cell with its column's name
        // The model quoting the column's name, or "fixing" a word into itself.
        plan = withTypoFixes({}, {Correction{QStringLiteral("名称：按装费"), QStringLiteral("名称：安装费"), QString()},
                                  Correction{QStringLiteral("运费"), QStringLiteral("运费"), QString()}}, items, 1);
        QCOMPARE(plan.size(), 1);
        QCOMPARE(plan[0].after, QStringLiteral("安装费"));
        const TaskSpec* proofread = findTask(QStringLiteral("tableProofread"));
        QVERIFY(proofread && !proofread->offered && proofread->output == TaskOutput::Corrections);
    }

    void theProgramReadsDocumentFormatRequestsItself()
    {
        // An outline as document.outline reports it: P numbers count empty paragraphs too.
        const auto block = [](int number, const QString& text, const QJsonObject& extra = {}) {
            QJsonObject object{{QStringLiteral("id"), QStringLiteral("P%1").arg(number)}, {QStringLiteral("text"), text},
                               {QStringLiteral("style"), QString()}};
            for (auto it = extra.begin(); it != extra.end(); ++it) object.insert(it.key(), it.value());
            return object;
        };
        const QList<OutlineParagraph> paragraphs = outlineParagraphs(QJsonArray{
            block(1, QStringLiteral("年终表彰大会议程"), {{QStringLiteral("bold"), true}}),
            block(2, QString()),
            block(3, QStringLiteral("第一部分 领导致辞")),
            block(4, QStringLiteral("请各位于下午两点前入场，入场时出示工牌。")),
            QJsonObject{{QStringLiteral("id"), QStringLiteral("T1")}},
            block(5, QStringLiteral("第二部分 颁奖")),
            block(6, QStringLiteral("颁奖顺序以名单为准，获奖者请提前到后台候场。")),
            block(7, QStringLiteral("办公室"), {{QStringLiteral("align"), QStringLiteral("right")}})});
        QCOMPARE(paragraphs.size(), 7);
        QCOMPARE(paragraphs[6].number, 7);
        bool understood = false;
        // The title: the first paragraph with text; bold already, so only the rest is planned.
        QList<PlannedEdit> edits = requestedDocumentFormats(QStringLiteral("标题加粗、居中，字号改成三号"), paragraphs, false, &understood);
        QVERIFY(understood);
        QCOMPARE(edits.size(), 1);
        QCOMPARE(edits[0].command.name, QStringLiteral("format.paragraphs"));
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("paragraphs")).toString(), QStringLiteral("1"));
        QVERIFY(!edits[0].command.arguments.contains(QStringLiteral("bold")));
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("align")).toString(), QStringLiteral("center"));
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("fontSize")).toInt(), 16);
        QVERIFY(edits[0].place.startsWith(QStringLiteral("第 1 段（年终表彰")));
        // Paragraphs counted as people count them: the empty one does not count.
        edits = requestedDocumentFormats(QStringLiteral("第二段和第四段改成二级标题"), paragraphs, false, &understood);
        QVERIFY(understood);
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("paragraphs")).toString(), QStringLiteral("3,5"));
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("style")).toString(), QStringLiteral("heading2"));
        QCOMPARE(edits[0].place, QStringLiteral("第 2、4 段"));
        // "…开头的", quoted or not; "含有…的段落"; "最后一段" already right-aligned.
        edits = requestedDocumentFormats(QStringLiteral("“第一部分”“第二部分”开头的段落加粗"), paragraphs, false, &understood);
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("paragraphs")).toString(), QStringLiteral("3,5"));
        edits = requestedDocumentFormats(QStringLiteral("把含有“工牌”的段落改成斜体"), paragraphs, false, &understood);
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("paragraphs")).toString(), QStringLiteral("4"));
        QVERIFY(edits[0].command.arguments.value(QStringLiteral("italic")).toBool());
        edits = requestedDocumentFormats(QStringLiteral("最后一段右对齐"), paragraphs, false, &understood);
        QVERIFY(understood && edits.isEmpty());
        // Words: every one found; a color is the text's; highlight on words is fine.
        edits = requestedDocumentFormats(QStringLiteral("把文中的“候场”标成蓝色，“工牌”加黄色突出显示"), paragraphs, false, &understood);
        QVERIFY(understood);
        QCOMPARE(edits.size(), 2);
        QCOMPARE(edits[0].command.name, QStringLiteral("format.text"));
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("find")).toString(), QStringLiteral("候场"));
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("color")).toString(), QStringLiteral("#0070C0"));
        QCOMPARE(edits[1].command.arguments.value(QStringLiteral("highlight")).toString(), QStringLiteral("yellow"));
        // Nothing named: the selection, if there is one; otherwise the model decides.
        edits = requestedDocumentFormats(QStringLiteral("加粗，改成红色"), paragraphs, true, &understood);
        QVERIFY(understood);
        QCOMPARE(edits.size(), 1);
        QCOMPARE(edits[0].command.name, QStringLiteral("format.selection"));
        QVERIFY(edits[0].command.arguments.value(QStringLiteral("bold")).toBool());
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("color")).toString(), QStringLiteral("#C00000"));
        requestedDocumentFormats(QStringLiteral("加粗"), paragraphs, false, &understood);
        QVERIFY(!understood);
        // Not a format request, or a format the program cannot put there.
        requestedDocumentFormats(QStringLiteral("帮我总结一下这份文档"), paragraphs, false, &understood);
        QVERIFY(!understood);
        requestedDocumentFormats(QStringLiteral("第三段加下划线"), paragraphs, false, &understood);
        QVERIFY(!understood); // whole paragraphs have no underline command: the model's turn
        // English.
        edits = requestedDocumentFormats(QStringLiteral("Make the title Heading 1, and make every \"badge\" italic."), paragraphs, false, &understood);
        QVERIFY(understood);
        QCOMPARE(edits.size(), 2);
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("style")).toString(), QStringLiteral("heading1"));
        QCOMPARE(edits[1].command.arguments.value(QStringLiteral("find")).toString(), QStringLiteral("badge"));
        for (const PlannedEdit& edit : edits) QVERIFY(validateCommand(edit.command).ok);
    }

    void theProgramReadsFormatRequestsItself()
    {
        const auto grid = [](const QList<QStringList>& rows) {
            QJsonArray array;
            for (const QStringList& row : rows) {
                QJsonArray cells;
                for (const QString& text : row) cells.append(QJsonObject{{QStringLiteral("text"), text}});
                array.append(cells);
            }
            return tableGridFrom({{QStringLiteral("rows"), array}});
        };
        const TableGrid tasks = grid({{QStringLiteral("任务"), QStringLiteral("负责人"), QStringLiteral("进度（%）"), QStringLiteral("状态")},
                                      {QStringLiteral("采购"), QStringLiteral("钱多多"), QStringLiteral("100"), QStringLiteral("已结束")},
                                      {QStringLiteral("布展"), QStringLiteral("孙小美"), QStringLiteral("40"), QStringLiteral("进行中")},
                                      {QStringLiteral("宣传"), QStringLiteral("阿土伯"), QStringLiteral("100"), QStringLiteral("已结束")},
                                      {QStringLiteral("复盘"), QStringLiteral("钱多多"), QStringLiteral("0"), QStringLiteral("未开始")}});
        bool understood = false;
        // A clause without a place goes on the one before it.
        QList<PlannedEdit> edits = requestedFormats(QStringLiteral("表头加粗、居中，然后加个浅紫色背景"), tasks, 3, &understood);
        QVERIFY(understood);
        QCOMPARE(edits.size(), 2);
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("rows")).toString(), QStringLiteral("1"));
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("columns")).toString(), QStringLiteral("1-4"));
        QVERIFY(edits[0].command.arguments.value(QStringLiteral("bold")).toBool());
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("align")).toString(), QStringLiteral("center"));
        QCOMPARE(edits[1].command.arguments.value(QStringLiteral("fill")).toString(), QStringLiteral("#E4DFEC"));
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("table")).toInt(), 3);
        // A column by its header (the unit in brackets aside), rows by what a cell says.
        edits = requestedFormats(QStringLiteral("进度那一列右对齐；已结束的任务整行标成浅灰色"), tasks, 1, &understood);
        QVERIFY(understood);
        QCOMPARE(edits.size(), 2);
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("columns")).toString(), QStringLiteral("3"));
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("rows")).toString(), QStringLiteral("1-5"));
        QCOMPARE(edits[0].place, QStringLiteral("第 3 列"));
        QCOMPARE(edits[1].command.arguments.value(QStringLiteral("rows")).toString(), QStringLiteral("2,4"));
        QCOMPARE(edits[1].place, QStringLiteral("第 2、4 行"));
        QCOMPARE(edits[1].command.arguments.value(QStringLiteral("fill")).toString(), QStringLiteral("#D9D9D9"));
        // Numbered rows and columns, text color, size; English.
        edits = requestedFormats(QStringLiteral("第2到3行的字标红，第四列字号改成小四"), tasks, 1, &understood);
        QCOMPARE(edits.size(), 2);
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("rows")).toString(), QStringLiteral("2-3"));
        QCOMPARE(edits[0].command.arguments.value(QStringLiteral("color")).toString(), QStringLiteral("#C00000"));
        QCOMPARE(edits[1].command.arguments.value(QStringLiteral("columns")).toString(), QStringLiteral("4"));
        QCOMPARE(edits[1].command.arguments.value(QStringLiteral("fontSize")).toInt(), 12);
        const TableGrid people = grid({{QStringLiteral("Name"), QStringLiteral("Team"), QStringLiteral("Status")},
                                       {QStringLiteral("Ann"), QStringLiteral("A"), QStringLiteral("Open")},
                                       {QStringLiteral("Bo"), QStringLiteral("B"), QStringLiteral("Closed")}});
        edits = requestedFormats(QStringLiteral("Make the header row italic, and center the Status column."), people, 1, &understood);
        QVERIFY(understood);
        QCOMPARE(edits.size(), 2);
        QVERIFY(edits[0].command.arguments.value(QStringLiteral("italic")).toBool());
        QCOMPARE(edits[1].command.arguments.value(QStringLiteral("columns")).toString(), QStringLiteral("3"));
        QCOMPARE(edits[1].command.arguments.value(QStringLiteral("align")).toString(), QStringLiteral("center"));
        for (const PlannedEdit& edit : edits) QVERIFY(validateCommand(edit.command).ok);
        // A format with no place, or a fill with no color, is not understood: the model's plan stays.
        edits = requestedFormats(QStringLiteral("加个底色"), tasks, 1, &understood);
        QVERIFY(!understood && edits.isEmpty());
        // No format asked for (a check, filling in text): nothing from the program.
        QVERIFY(requestedFormats(QStringLiteral("空着的状态格都填上待定"), tasks, 1, &understood).isEmpty());
        QVERIFY(requestedFormats(QStringLiteral("帮我检查一下表格"), tasks, 1, &understood).isEmpty());

        // The program's formats replace the model's confused ones; the model's text changes stay.
        const QList<PlannedEdit> model = parseTablePlan(QStringLiteral(R"({"plan":[
            {"cells":"R2C4","change":"fill","reason":"r","value":"已结束"},
            {"cells":"R3C2","change":"text","reason":"r","value":"孙小梅"},
            {"cells":"R1C4","change":"text","reason":"r","value":"text:'状态';bold:True"}]})"),
            tasks, 1, QStringLiteral("已结束的行标成浅灰色，孙小美的名字改成孙小梅"));
        QCOMPARE(model.size(), 2); // the serialized "text" is dropped
        QCOMPARE(model[0].command.arguments.value(QStringLiteral("fill")).toString(), QStringLiteral("#D9D9D9")); // the request's color
        const QList<PlannedEdit> plan = withRequestedFormats(model, tasks, 1, QStringLiteral("已结束的行标成浅灰色，孙小美的名字改成孙小梅"));
        QCOMPARE(plan.size(), 2);
        QCOMPARE(plan[0].command.arguments.value(QStringLiteral("rows")).toString(), QStringLiteral("2,4"));
        QCOMPARE(plan[1].after, QStringLiteral("孙小梅"));
        // "fill" with a word in a request with no color at all: 填 as in write in.
        const QList<PlannedEdit> written = parseTablePlan(QStringLiteral(R"({"plan":[{"cells":"R5C3","change":"fill","reason":"r","value":"待定"}]})"),
                                                          tasks, 1, QStringLiteral("没开始的进度填上待定"));
        QCOMPARE(written.size(), 1);
        QCOMPARE(written[0].command.name, QStringLiteral("table.setCell"));
        QCOMPARE(written[0].after, QStringLiteral("待定"));
    }

    void typedRequestsGoWhereThePersonMeant()
    {
        QCOMPARE(classifyRequest(QStringLiteral("详细点"), true), RequestKind::ReworkSelection);
        QCOMPARE(classifyRequest(QStringLiteral("改得正式一些"), true), RequestKind::ReworkSelection);
        QCOMPARE(classifyRequest(QStringLiteral("翻译成英文"), true), RequestKind::ReworkSelection);
        QCOMPARE(classifyRequest(QStringLiteral("写一篇文章"), true), RequestKind::ReworkSelection); // the selection wins
        QCOMPARE(classifyRequest(QStringLiteral("这段末尾加一句总结"), true), RequestKind::ReworkSelection);
        QCOMPARE(classifyRequest(QStringLiteral("在文末再加一个表格，两列：日期、事项"), true), RequestKind::Chat); // another place
        QCOMPARE(classifyRequest(QStringLiteral("在文档最后加一段说明"), true), RequestKind::Chat);
        QCOMPARE(classifyRequest(QStringLiteral("这段话是什么意思"), true), RequestKind::Chat);
        QCOMPARE(classifyRequest(QStringLiteral("有错别字吗"), true), RequestKind::Chat);
        QCOMPARE(classifyRequest(QStringLiteral("这样写可以？"), true), RequestKind::Chat);
        QCOMPARE(classifyRequest(QStringLiteral("谢谢！"), true), RequestKind::Chat);
        QCOMPARE(classifyRequest(QStringLiteral("好的"), true), RequestKind::Chat);
        QCOMPARE(classifyRequest(QString(61, QChar(0x5B57)), true), RequestKind::Chat); // long: content, not an instruction
        QCOMPARE(classifyRequest(QStringLiteral("/插入 你好"), true), RequestKind::Chat);
        QCOMPARE(classifyRequest(QStringLiteral("详细点"), false), RequestKind::Chat);
        QCOMPARE(classifyRequest(QStringLiteral("写一篇文章"), false), RequestKind::Write);
        QCOMPARE(classifyRequest(QStringLiteral("帮我写一封感谢信给王老师"), false), RequestKind::Write);
        QCOMPARE(classifyRequest(QStringLiteral("请起草一份周报"), false), RequestKind::Write);
        QCOMPARE(classifyRequest(QStringLiteral("写什么好呢"), false), RequestKind::Chat);
        QCOMPARE(classifyRequest(QStringLiteral("今天天气怎么样"), false), RequestKind::Chat);

        // Their tasks are not quick actions; the instruction goes to the model with the text.
        const TaskSpec* rework = findTask(QStringLiteral("rework"));
        const TaskSpec* write = findTask(QStringLiteral("write"));
        QVERIFY(rework && !rework->offered && write && !write->offered);
        QVERIFY(!tasksFor(TaskScope::Selection).contains(rework));
        QVERIFY(!tasksFor(TaskScope::Writing).contains(write));
        const QJsonArray reworkMessages = taskMessages(*rework, {QStringLiteral("原来的句子。"), QStringLiteral("详细点"), QString()});
        const QString reworkUser = reworkMessages.last().toObject().value(QStringLiteral("content")).toString();
        QVERIFY(reworkUser.contains(QStringLiteral("扩写到")) && reworkUser.contains(QStringLiteral("原来的句子。")));
        QVERIFY(reworkMessages.first().toObject().value(QStringLiteral("content")).toString().contains(QStringLiteral("不要使用 Markdown")));
        const QString writeUser = taskMessages(*write, {QString(), QStringLiteral("写一篇关于学习的文章"), QString()})
                                      .last().toObject().value(QStringLiteral("content")).toString();
        QVERIFY(writeUser.contains(QStringLiteral("写一篇关于学习的文章")));
    }

    void reworkInstructionsAreMadePlainAndCheckedForChange()
    {
        QCOMPARE(presetForInstruction(QStringLiteral("详细一定啊")), QStringLiteral("expand")); // as typed in a real session
        QCOMPARE(presetForInstruction(QStringLiteral("再具体些")), QStringLiteral("expand"));
        QCOMPARE(presetForInstruction(QStringLiteral("短一点")), QStringLiteral("shorten"));
        QCOMPARE(presetForInstruction(QStringLiteral("改得正式点")), QStringLiteral("formal"));
        QCOMPARE(presetForInstruction(QStringLiteral("翻译成英文")), QStringLiteral("translate"));
        QCOMPARE(presetForInstruction(QStringLiteral("用中文写得详细点")), QStringLiteral("expand"));
        QCOMPARE(presetForInstruction(QStringLiteral("改一下错别字")), QStringLiteral("correct"));
        QCOMPARE(presetForInstruction(QStringLiteral("换个说法")), QString());

        const QString original = QStringLiteral("6. 结语\n·\t人工智能需以开放心态拥抱变革，同时坚守伦理底线\n"
                                                "·\t未来依赖技术与社会制度协同，方能成为推动人类文明进步的引擎");
        TaskInput input{original, QStringLiteral("详细一定啊"), QString()};
        const auto user = [](const TaskInput& in) {
            return taskMessages(*findTask(QStringLiteral("rework")), in).last().toObject().value(QStringLiteral("content")).toString();
        };
        // 扩写's instruction with a number of characters (the original has 58), and the person's words.
        QVERIFY(user(input).contains(QStringLiteral("不要加入原文没有的具体数字")));
        QVERIFY2(user(input).contains(QStringLiteral("原文约 58 字，扩写到 116 字左右，最多不超过 174 字")), qPrintable(user(input)));
        QVERIFY(!user(input).contains(QStringLiteral("详细一定啊"))); // just 扩写: the words would only mislead
        QVERIFY(user(input).contains(QStringLiteral("【原文开始】\n6. 结语")));
        QVERIFY(!user(input).contains(QStringLiteral("明显不同")));
        input.detail = QStringLiteral("详细一点，再加上具体的例子");
        QVERIFY(user(input).contains(QStringLiteral("不是要修改的文字）：详细一点，再加上具体的例子")));
        input.detail = QStringLiteral("详细一定啊");
        input.insist = true;
        QVERIFY(user(input).contains(QStringLiteral("明显不同")));
        input.detail = QStringLiteral("短一点");
        QVERIFY(user(input).contains(QStringLiteral("精简到 29 字左右")));

        // What the 1.7B model gave back in that session: the same words without the list marks.
        QVERIFY(rewriteUnchanged(original, QStringLiteral("6. 结语\n人工智能需以开放心态拥抱变革，同时坚守伦理底线\n"
                                                          "未来依赖技术与社会制度协同，方能成为推动人类文明进步的引擎"),
                                 QStringLiteral("expand")));
        QVERIFY(rewriteUnchanged(QStringLiteral("今天开会。"), QStringLiteral("今天开会！"), QStringLiteral("polish")));
        QVERIFY(rewriteUnchanged(QStringLiteral("大家要带好笔记本。"), QStringLiteral("大家都要带好笔记本。"), QStringLiteral("expand")));
        QVERIFY(!rewriteUnchanged(QStringLiteral("大家要带好笔记本。"),
                                  QStringLiteral("请各位参会人员携带笔记本，认真听讲并做好记录，会后整理要点。"), QStringLiteral("expand")));
        QVERIFY(!rewriteUnchanged(QStringLiteral("请大家准时参加。"), QStringLiteral("请各位准时出席。"), QStringLiteral("formal")));
    }

    void modelMarkdownAndEchoesAreTidied()
    {
        QVERIFY(looksLikeMarkdown(QStringLiteral("## 标题\n正文")));
        QVERIFY(looksLikeMarkdown(QStringLiteral("- 一\n- 二")));
        QVERIFY(looksLikeMarkdown(QStringLiteral("这是**重点**。")));
        QVERIFY(!looksLikeMarkdown(QStringLiteral("普通的一段话。\n第二段。")));
        QVERIFY(!looksLikeMarkdown(QStringLiteral("- 只有一项")));
        // Seen in a real session: the whole insert repeated after "内容如下：".
        const QString written = QStringLiteral("### 一、科学规划\n- 每周制定学习计划：建议使用甘特图或日历工具\n- 分配每日学习时间：采用番茄工作法");
        QCOMPARE(withoutEchoedText(QStringLiteral("您的文章已插入，内容如下：\n\n# 高效学习法\n\n## 一、科学规划\n"
                                                  "- **每周制定学习计划**：建议使用甘特图或日历工具   \n- **分配每日学习时间**：采用番茄工作法"),
                                   {written}),
                 QStringLiteral("已经写进文档了，可以在文档里查看。需要调整的话告诉我。"));
        QCOMPARE(withoutEchoedText(QStringLiteral("已插入到文档末尾。\n\n## 一、科学规划\n- 每周制定学习计划：建议使用甘特图或日历工具\n"
                                                  "- 分配每日学习时间：采用番茄工作法"), {written}),
                 QStringLiteral("已插入到文档末尾。"));
        QCOMPARE(withoutEchoedText(QStringLiteral("已经插入。"), {written}), QStringLiteral("已经插入。"));
        QCOMPARE(withoutEchoedText(QStringLiteral("还需要我补充什么吗？"), {}), QStringLiteral("还需要我补充什么吗？"));
    }

    void tasksAreReadyMadeForOfficeWork()
    {
        QCOMPARE(tasksFor(TaskScope::Selection).size(), 6);
        QCOMPARE(tasksFor(TaskScope::Document).size(), 3);
        QCOMPARE(tasksFor(TaskScope::Writing).size(), 6);
        for (const TaskSpec* spec : tasksFor(TaskScope::Writing)) QVERIFY(!spec->placeholder.isEmpty());

        const TaskSpec* translate = findTask(QStringLiteral("translate"));
        const QString toEnglish = taskMessages(*translate, {QStringLiteral("今天开会"), {}, {}}).last().toObject()
                                      .value(QStringLiteral("content")).toString();
        QVERIFY(toEnglish.contains(QStringLiteral("英文")));
        const QString toChinese = taskMessages(*translate, {QStringLiteral("We meet today."), {}, {}}).last().toObject()
                                      .value(QStringLiteral("content")).toString();
        QVERIFY(toChinese.contains(QStringLiteral("简体中文")));

        const QJsonArray polish = taskMessages(*findTask(QStringLiteral("polish")), {QStringLiteral("原文内容"), {}, {}});
        QVERIFY(polish.first().toObject().value(QStringLiteral("content")).toString().contains(QStringLiteral("不要使用 Markdown")));
        QVERIFY(polish.last().toObject().value(QStringLiteral("content")).toString().contains(QStringLiteral("原文内容")));

        const QJsonArray draft = taskMessages(*findTask(QStringLiteral("notice")), {{}, QStringLiteral("周五开会"), {}});
        QVERIFY(draft.first().toObject().value(QStringLiteral("content")).toString().contains(QStringLiteral("不要生成填空模板")));
        QVERIFY(draft.last().toObject().value(QStringLiteral("content")).toString().contains(QStringLiteral("周五开会")));

        // Long documents are cut, and the model is told so.
        const QString longText(kTaskTextLimit + 500, QChar(0x5B57));
        const QString summary = taskMessages(*findTask(QStringLiteral("summary")), {longText, {}, QStringLiteral("报告.docx")})
                                    .last().toObject().value(QStringLiteral("content")).toString();
        QVERIFY(summary.contains(QStringLiteral("《报告.docx》")));
        QVERIFY(summary.contains(QStringLiteral("只提供了前")));
        QVERIFY(summary.size() < kTaskTextLimit + 400);

        QVERIFY(taskFormat(*findTask(QStringLiteral("proofread"))).value(QStringLiteral("properties")).toObject()
                    .contains(QStringLiteral("corrections")));
        QVERIFY(taskFormat(*findTask(QStringLiteral("polish"))).isEmpty());
        // The engine writes fields in schema order (QJsonObject sorts keys): the wrong text must come first.
        const QJsonObject item = taskFormat(*findTask(QStringLiteral("proofread"))).value(QStringLiteral("properties")).toObject()
                                     .value(QStringLiteral("corrections")).toObject().value(QStringLiteral("items")).toObject();
        QCOMPARE(item.value(QStringLiteral("properties")).toObject().keys(),
                 (QStringList{QStringLiteral("error"), QStringLiteral("fix"), QStringLiteral("reason")}));
        QCOMPARE(contextLengthFor(QJsonArray{QJsonObject{{QStringLiteral("content"), QStringLiteral("短")}}}, false), 4096);
        QCOMPARE(contextLengthFor(QJsonArray{QJsonObject{{QStringLiteral("content"), QString(10000, QLatin1Char('a'))}}}, false), 16384);
        QCOMPARE(contextLengthFor(QJsonArray{QJsonObject{{QStringLiteral("content"), QString(90000, QLatin1Char('a'))}}}, true), 32768);
    }

    void onlyApplicableCorrectionsAreOffered()
    {
        const QString document = QStringLiteral("请按排好时间，带好笔计本。这是我们的的目标。");
        const QString answer = QStringLiteral(
            "```json\n{\"corrections\":["
            "{\"original\":\"按排\",\"corrected\":\"安排\",\"reason\":\"错别字\"},"
            "{\"original\":\"笔计本\",\"corrected\":\"笔记本\",\"reason\":\"错别字\"},"
            "{\"original\":\"按排\",\"corrected\":\"安排\",\"reason\":\"重复\"},"
            "{\"original\":\"好时间\",\"corrected\":\"好时间\",\"reason\":\"没改\"},"
            "{\"original\":\"不存在\",\"corrected\":\"x\",\"reason\":\"编的\"},"
            "{\"original\":\"\",\"corrected\":\"x\",\"reason\":\"空\"},"
            "{\"original\":\"按排好时间\",\"corrected\":\"按排\",\"reason\":\"只删字\"},"
            "{\"original\":\"的的\",\"corrected\":\"的\",\"reason\":\"重复\"}]}\n```");
        const QList<Correction> fixes = parseCorrections(answer, document);
        QCOMPARE(fixes.size(), 3);
        QCOMPARE(fixes[0].original, QStringLiteral("按排"));
        QCOMPARE(fixes[1].corrected, QStringLiteral("笔记本"));
        QCOMPARE(fixes[2].corrected, QStringLiteral("的")); // removing a doubled word is a real fix
        // "按排好时间 -> 按排" only drops words and keeps the typo: never offered.
        QVERIFY(parseCorrections(QStringLiteral("没有错误"), document).isEmpty());
    }

    void newCommandsCheckTheirChoices()
    {
        const auto check = [](const QString& name, const QJsonObject& arguments) {
            return validateCommand({name, arguments, CommandSource::Assistant}).code;
        };
        QCOMPARE(check(QStringLiteral("text.insert"), {{"text", "x"}, {"format", "markdown"}, {"position", "after"}}),
                 QStringLiteral("valid"));
        QCOMPARE(check(QStringLiteral("text.insert"), {{"text", "x"}, {"format", "html"}}), QStringLiteral("invalid_argument"));
        QCOMPARE(check(QStringLiteral("text.insert"), {{"text", "x"}, {"position", "start"}}), QStringLiteral("invalid_argument"));
        QCOMPARE(check(QStringLiteral("selection.replace"), {{"expected", "x"}}), QStringLiteral("missing_argument"));
        QCOMPARE(check(QStringLiteral("selection.replace"), {{"text", "新"}, {"expected", "旧"}}), QStringLiteral("valid"));
        QCOMPARE(check(QStringLiteral("document.replaceText"), {{"find", "按排"}, {"replace", "安排"}}), QStringLiteral("valid"));
        QCOMPARE(check(QStringLiteral("document.replaceText"), {{"find", QString(201, QLatin1Char('a'))}, {"replace", "b"}}),
                 QStringLiteral("argument_too_long"));
        QCOMPARE(check(QStringLiteral("document.getText"), {}), QStringLiteral("valid"));
        QVERIFY(!findCommand(QStringLiteral("document.getText"))->changesDocument);
        QVERIFY(findCommand(QStringLiteral("selection.replace"))->changesDocument);
        QString error;
        QCOMPARE(parseSlashCommand(QStringLiteral("/全文"), &error)->name, QStringLiteral("document.getText"));
        // The tool schema lists the allowed values.
        for (const QJsonValue& tool : commandCatalogJson()) {
            if (tool.toObject().value(QStringLiteral("name")).toString() != QStringLiteral("text.insert")) continue;
            const QJsonObject format = tool.toObject().value(QStringLiteral("inputSchema")).toObject()
                                           .value(QStringLiteral("properties")).toObject().value(QStringLiteral("format")).toObject();
            QCOMPARE(format.value(QStringLiteral("enum")).toArray(), (QJsonArray{QStringLiteral("plain"), QStringLiteral("markdown")}));
        }
    }

    void tasksAnswerInOneStepAndTheModelIsWarmedUp()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                        {QStringLiteral("completion"), QStringLiteral("tools"), QStringLiteral("thinking")})});
        fake.chats = {FakeOllama::chat({QStringLiteral("请大家"), QStringLiteral("准时参会。")}),
                      FakeOllama::chat({QStringLiteral("{\"corrections\":[]}")})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        LocalAssistant assistant;
        assistant.refresh();
        QTRY_VERIFY(assistant.state() == LocalAiState::Ready);

        assistant.warmUp();
        assistant.warmUp(); // loaded already: no second request
        QTRY_VERIFY(std::any_of(fake.requests.begin(), fake.requests.end(),
                                [](const auto& request) { return request.first == QStringLiteral("/api/generate"); }));
        int warmUps = 0;
        for (const auto& request : fake.requests) {
            if (request.first != QStringLiteral("/api/generate")) continue;
            ++warmUps;
            QCOMPARE(request.second.value(QStringLiteral("model")).toString(), QStringLiteral("fake-qwen3:test"));
            QCOMPARE(request.second.value(QStringLiteral("keep_alive")).toString(), QStringLiteral("30m"));
        }
        QCOMPARE(warmUps, 1);

        QStringList deltas;
        QList<QStringList> finished;
        connect(&assistant, &LocalAssistant::taskDelta, this, [&deltas](const QString& text) { deltas.append(text); });
        connect(&assistant, &LocalAssistant::taskFinished, this,
                [&finished](const QString& id, const QString& text, bool ok, const QString& error) {
            finished.append({id, text, ok ? QStringLiteral("ok") : QStringLiteral("failed"), error});
        });
        QVERIFY(assistant.runTask(*findTask(QStringLiteral("polish")), {QStringLiteral("大家要准时来开会"), {}, {}}));
        QCOMPARE(assistant.runningTask(), QStringLiteral("polish"));
        QVERIFY(!assistant.runTask(*findTask(QStringLiteral("polish")), {QStringLiteral("再来"), {}, {}})); // one at a time
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished[0], (QStringList{QStringLiteral("polish"), QStringLiteral("请大家准时参会。"), QStringLiteral("ok"), QString()}));
        QCOMPARE(deltas.join(QString()), QStringLiteral("请大家准时参会。"));
        QVERIFY(assistant.state() == LocalAiState::Ready);
        const QJsonObject request = fake.chatRequests().first();
        QVERIFY(!request.contains(QStringLiteral("tools")));
        QVERIFY(!request.contains(QStringLiteral("format")));
        QCOMPARE(request.value(QStringLiteral("keep_alive")).toString(), QStringLiteral("30m"));
        QCOMPARE(request.value(QStringLiteral("options")).toObject().value(QStringLiteral("num_ctx")).toInt(), 4096);
        QVERIFY(request.value(QStringLiteral("think")).isBool());

        QVERIFY(assistant.runTask(*findTask(QStringLiteral("proofread")), {QStringLiteral("文档内容"), {}, {}}));
        QTRY_COMPARE(finished.size(), 2);
        QVERIFY(fake.chatRequests().last().value(QStringLiteral("format")).toObject().contains(QStringLiteral("properties")));
        QCOMPARE(fake.chatRequests().last().value(QStringLiteral("options")).toObject().value(QStringLiteral("temperature")).toDouble(), 0.0);
    }

    // --- built-in engine (llama.cpp server) ---

    void engineMessagesUseTheOpenAiShape()
    {
        const QJsonArray messages{
            QJsonObject{{"role", "user"}, {"content", "插入你好"}},
            QJsonObject{{"role", "assistant"}, {"content", ""},
                        {"tool_calls", QJsonArray{QJsonObject{{"function", QJsonObject{{"name", "text_insert"},
                                                                                         {"arguments", QJsonObject{{"text", "你好"}}}}}}}}},
            QJsonObject{{"role", "tool"}, {"tool_name", "text_insert"}, {"content", "{\"ok\":true}"}}};
        const QJsonArray converted = EngineClient::toOpenAiMessages(messages);
        const QJsonObject call = converted.at(1).toObject().value("tool_calls").toArray().first().toObject();
        QCOMPARE(call.value("type").toString(), QStringLiteral("function"));
        QVERIFY(!call.value("id").toString().isEmpty());
        QCOMPARE(call.value("function").toObject().value("arguments").toString(), QStringLiteral("{\"text\":\"你好\"}"));
        const QJsonObject result = converted.at(2).toObject();
        QCOMPARE(result.value("tool_call_id").toString(), call.value("id").toString()); // the answer matches its call
        QVERIFY(!result.contains("tool_name"));

        // The user's DeepSeek error ("An assistant message with 'tool_calls' must be followed by tool
        // messages responding to each 'tool_call_id'"): every call is answered before the next message,
        // and an answer to no call is left out.
        const auto call2 = [](const char* id, const char* name) {
            return QJsonObject{{"id", id}, {"function", QJsonObject{{"name", name}, {"arguments", QJsonObject{}}}}};
        };
        const QJsonArray unanswered{
            QJsonObject{{"role", "user"}, {"content", "做个表格"}},
            QJsonObject{{"role", "assistant"}, {"content", ""}, {"tool_calls", QJsonArray{call2("a", "text_insert"), call2("b", "edit_undo")}}},
            QJsonObject{{"role", "tool"}, {"content", "{\"ok\":true}"}},             // answers a only
            QJsonObject{{"role", "user"}, {"content", "重做表格"}},                    // b never answered
            QJsonObject{{"role", "tool"}, {"content", "{\"ok\":true}"}},             // an answer to nothing
            QJsonObject{{"role", "assistant"}, {"content", ""}, {"tool_calls", QJsonArray{call2("c", "text_insert")}}}};
        const QJsonArray fixed = EngineClient::toOpenAiMessages(unanswered);
        QStringList shape;
        for (const QJsonValue& value : fixed)
            shape << value.toObject().value("role").toString() + QLatin1Char(':') + value.toObject().value("tool_call_id").toString();
        QCOMPARE(shape, (QStringList{"user:", "assistant:", "tool:a", "tool:b", "user:", "assistant:", "tool:c"}));
        QVERIFY(fixed.at(3).toObject().value("content").toString().contains(QStringLiteral("没有执行")));

        ChatOptions options;
        options.think = QStringLiteral("false");
        options.format = taskFormat(*findTask(QStringLiteral("proofread")));
        const QJsonObject body = EngineClient::requestBody(messages, options);
        QVERIFY(body.value("stream").toBool());
        QCOMPARE(body.value("chat_template_kwargs").toObject().value("enable_thinking").toBool(true), false);
        QCOMPARE(body.value("response_format").toObject().value("type").toString(), QStringLiteral("json_schema"));
        QVERIFY(body.value("response_format").toObject().value("json_schema").toObject().value("schema").isObject());
        QVERIFY(!body.contains("tools"));
    }

    void cloudTransportRetryAndNonStream()
    {
        FakeOllama server;
        EngineClient client;
        client.setCloud("Mock");
        client.setEndpoint(QUrl(QString::fromLatin1(server.url()) + "/v1"), {});
        QSignalSpy finished(&client, &ChatClient::chatFinished);
        QSignalSpy reasoning(&client, &ChatClient::reasoningReceived);
        QSignalSpy models(&client, &EngineClient::modelsFetched);
        auto* network = client.findChild<QNetworkAccessManager*>();
        QVERIFY(network);
        int replies = 0;
        connect(network, &QNetworkAccessManager::finished, this, [&](QNetworkReply* reply) {
            ++replies;
            QCOMPARE(reply->request().attribute(QNetworkRequest::Http2AllowedAttribute, true).toBool(), false);
        });
        server.replies["/v1/models"] = R"({"data":[{"id":"model"}]})";
        client.fetchModels();
        QTRY_COMPARE(models.size(), 1);
        QCOMPARE(models.first().first().toStringList(), QStringList{"model"});
        const QByteArray complete = R"({"choices":[{"message":{"reasoning_content":" a\nb ","content":"ok"}}]})";
        server.chats = {": heartbeat\n", complete};
        QElapsedTimer timer;
        timer.start();
        const auto id = client.chat("model", {}, {});
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(timer.elapsed() >= 270);
        QCOMPARE(finished.first()[0].toULongLong(), id);
        QVERIFY(finished.first()[1].toBool());
        QCOMPARE(finished.first()[2].toString(), QStringLiteral("ok"));
        QCOMPARE(reasoning.first()[1].toString(), QStringLiteral(" a\nb "));
        QCOMPARE(server.chatRequests().size(), 2);
        QCOMPARE(server.chatRequests().first(), server.chatRequests().last());
        QCOMPARE(replies, 3);
        server.chats = {": heartbeat\n", ": heartbeat\n"};
        client.chat("model", {}, {});
        QTRY_COMPARE(finished.size(), 2);
        QVERIFY(!finished.last()[1].toBool());
        QCOMPARE(server.chatRequests().size(), 4);
        server.chats = {": heartbeat\n", complete};
        client.chat("model", {}, {});
        QTRY_COMPARE(replies, 6);
        client.cancelChat();
        QTRY_COMPARE(finished.size(), 3);
        QVERIFY(!finished.last()[1].toBool());
        QTest::qWait(360);
        QCOMPARE(server.chatRequests().size(), 5);
        server.chats.clear(); // 404
        client.chat("model", {}, {});
        QTRY_COMPARE(finished.size(), 4);
        QVERIFY(!finished.last()[1].toBool());
        QCOMPARE(server.chatRequests().size(), 6);
        const QJsonArray messages{QJsonObject{{"role","assistant"},{"tool_calls",QJsonArray{}},{"reasoning_content"," a\nb "}}};
        QCOMPARE(EngineClient::cloudRequestBody("model",messages,{})["messages"].toArray().first().toObject()["reasoning_content"].toString(),
                 QStringLiteral(" a\nb "));
        QVERIFY(!EngineClient::requestBody(messages,{})["messages"].toArray().first().toObject().contains("reasoning_content"));
    }

    void flagshipWritingRequests_data()
    {
        QTest::addColumn<QString>("request");
        QTest::addColumn<QString>("packId");
        QTest::newRow("W1") << QStringLiteral(
            "帮我起草一份设计规范白皮书《企业级桌面端深色模式视觉标准》，使用苹果瑞士极简风格，全文 900 到 1200 字。"
            "要求结构清晰，包含核心设计原则提示框、一张新旧方案对比三线表，以及三阶段落地计划，不要编造虚假百分比。")
            << QStringLiteral("keynote-swiss");
        QTest::newRow("W2") << QStringLiteral(
            "帮我写一份技术方案评审文档（RFC-031）：《桌面应用增量热更新差分算法与安全验签方案》，Linear 现代产品风格。"
            "要求包含负责团队/版本（未给的信息用【】留空）、架构步骤、一段 JSON 验签清单代码示例，以及一张 Windows 兼容性核对表。")
            << QStringLiteral("linear-stripe");
        QTest::newRow("W3") << QStringLiteral(
            "请把下面信息整理成一份高管备忘录（TO 董事会 / FROM 供应链中心），投行咨询风格：今年 Q3 跨境海运运费环比上涨 18%，"
            "导致欧洲仓履约成本超支 42 万元；华南工厂自动化改造提前完工，单件制造成本下降 7.5%。"
            "请给出核心摘要提示框、问题拆解表，以及 Q4 申请 28 万元海外前置仓扩租的审批建议。不要杜撰未给的客户或门店名称。")
            << QStringLiteral("exec-consulting");
        QTest::newRow("W4") << QStringLiteral(
            "我要办一场《秋日桂香古琴茶会》小型文化雅集，人数限 40 位，地点在杭州某书院（具体地址先留空）。"
            "请帮我写一份现代东方暖纸出版物风格的执行方案，文字典雅克制，包含策展序言提示框、活动流程表、器物茶品清单表以及雨天备选预案。")
            << QStringLiteral("oriental-paper");
    }

    void flagshipWritingRequests()
    {
        QFETCH(QString, request);
        QFETCH(QString, packId);
        QCOMPARE(classifyRequest(request, false), RequestKind::Write);
        QVERIFY(findStylePack(packId));
        QCOMPARE(namedStylePack(request), findStylePack(packId));
    }

    void writingAndStyleExclusions()
    {
        for (const auto* request : {"请整理一下这篇文档", "总结这篇", "排版这篇", "修改方案", "怎么写一份备忘录？"})
            QVERIFY(classifyRequest(request, false) != RequestKind::Write);
        QVERIFY(classifyRequest("请把下面信息整理成一份高管备忘录", true) != RequestKind::Write);
        QVERIFY(!namedStylePack("不要换风格，只改错别字"));
        QVERIFY(!namedStylePack("不要换风格，只改错别字，保留咨询风"));
        QCOMPARE(namedStylePack("咨询风"), findStylePack("slate-minimal"));
        QCOMPARE(namedStylePack("极简灰蓝"), findStylePack("slate-minimal"));
        QCOMPARE(namedStylePack("投行咨询风格"), findStylePack("exec-consulting"));
        QCOMPARE(namedStylePack("东方暖纸出版物风格，不要土气边框"), findStylePack("oriental-paper"));
    }

    void conversationalDraftPreservesRequestedBlanks()
    {
        const QString request = QStringLiteral("下周社区图书馆要交一份《2026年暑期少儿阅读营活动方案》，要求650到800字，主办单位和联系电话留空");
        QCOMPARE(classifyRequest(request, false), RequestKind::Write);
        for (const auto& review : {"帮我看看这份活动方案", "总结一下这篇报告", "帮我看看这份要交的活动方案"})
            QVERIFY(classifyRequest(review, false) != RequestKind::Write);

        const QString draft = QStringLiteral("# 活动方案\n正文\n主办单位：【填写单位名称】\n联系电话：【】");
        QCOMPARE(cleanDraft(draft, request), draft);
        QCOMPARE(cleanDraft("# 活动方案\n正文\n主办单位：【填写单位名称】", request),
                 QStringLiteral("# 活动方案\n联系电话：【】\n正文\n主办单位：【填写单位名称】"));
        QCOMPARE(cleanDraft("# 活动方案\n【年份】【行业】正文\n联系电话：", request),
                 QStringLiteral("# 活动方案\n主办单位：【】\n联系电话：【】\n正文"));
    }

    void draftFieldsIgnoreSchoolInSubject()
    {
        const QString request = QStringLiteral("周五学校创客社团准备提交一份《校园旧电脑义诊服务通知》，文末写明联系人与联系电话，没给的信息留空。");
        QCOMPARE(cleanDraft("正文", request), QStringLiteral("联系人：【】\n联系电话：【】\n正文"));
        QCOMPARE(cleanDraft("正文", "学校创客社团,文末写清联系人"), QStringLiteral("联系人：【】\n正文"));
    }

    void draftIntentAndFields()
    {
        const QString random = QStringLiteral("帮我写一篇随机主题的论文");
        const QString raw = QStringLiteral("# 论文\n班级：【】\n姓名：【】\n学号：【】\n【年份】【行业名称】【机构名称】【百分比】【数字】正文");
        QVERIFY(!cleanDraft(raw, random).contains("【"));
        const QString brief = QStringLiteral("作业必须包含班级、姓名、学号");
        QVERIFY(cleanDraft(raw, brief).contains(QStringLiteral("班级：【】\n姓名：【】\n学号：【】")));
        QVERIFY(!cleanDraft(raw, brief + "。姓名：李华").contains("姓名：【】"));
        QVERIFY(!taskMessages(*findTask("write"), {{},random,{}}).first().toObject()["content"].toString().contains("班级"));
        for (const auto& request : QStringList{"多写一点，至少2000字","写长一点，2000字以上","扩写到2000字","重写成2000字左右","至少 2000 字"}) {
            QCOMPARE(classifyRequest(request, true), RequestKind::Write);
            QCOMPARE(draftLength(request).minimum, 2000);
        }
        for (const auto& request : QStringList{"将上面的 2000 字论文替换","把上面那篇替换进文档","把刚才生成的插入文档","把这段替换进文档"})
            QCOMPARE(classifyRequest(request, true), RequestKind::UsePrevious);
        QCOMPARE(classifyRequest("扩写这段", true), RequestKind::ReworkSelection);
    }

    void explicitRangeBeatsSelection()
    {
        const QList<OutlineParagraph> paragraphs{{1,"主题","Heading 1"},{2,"概述","Heading 2"},{3,"内容","Normal"},{4,"实例","Heading 3"}};
        bool ok = false;
        for (const auto& request : QStringList{"这些小标题","所有小标题","全部小标题","各级标题","标题","二级标题","三级标题","每一段","第 3 段"}) {
            const auto edits = requestedDocumentFormats("帮我把" + request + "都改为绿色", paragraphs, true, &ok);
            QVERIFY2(ok, qPrintable(request));
            QCOMPARE(edits.size(), 1);
            const auto cmd = edits.first().command;
            QCOMPARE(cmd.name, "format.paragraphs");
            QCOMPARE(cmd.arguments["color"].toString(), "#00B050");
            QVERIFY(!cmd.arguments.contains("style"));
            if (request.contains("小标题")) QCOMPARE(cmd.arguments["paragraphs"].toString(), "2,4");
            if (request == "二级标题") QCOMPARE(cmd.arguments["paragraphs"].toString(), "2");
            if (request == "三级标题") QCOMPARE(cmd.arguments["paragraphs"].toString(), "4");
        }
        QVERIFY(requestedDocumentFormats("小标题改绿色", {}, true, &ok).isEmpty());
        QCOMPARE(requestedDocumentFormats("加粗", paragraphs, true, &ok).first().command.name,"format.selection");
        for (const auto& request : QStringList{"优化样式","优化一下样式","排版美化"}) QVERIFY(wholeDocumentStyleRequest(request));
        for (const auto& request : QStringList{"科技感深蓝配色","标题大一点、段距紧凑点","改成学术严谨风但不换字体"}) {
            QVERIFY(customStyleRequest(request));
            QVERIFY(!wholeDocumentStyleRequest(request));
        }
        QCOMPARE(namedStylePack("套用" + builtinStylePacks().first().name), &builtinStylePacks().first());
    }

    void engineStreamsAnswersAndToolCalls()
    {
        FakeOllama fake;
        fake.chats = {FakeOllama::sse({QStringLiteral("你"), QStringLiteral("好")}, {}, {}, 37.5),
                      FakeOllama::sse({}, QStringLiteral("text_insert"), {{"text", "你好世界"}})};
        EngineClient client;
        client.setEndpoint(QUrl(QString::fromLatin1(fake.url())), QStringLiteral("secret"));
        QStringList deltas;
        QList<QJsonArray> calls;
        QStringList contents;
        connect(&client, &ChatClient::chatDelta, this, [&deltas](quint64, const QString& text) { deltas.append(text); });
        connect(&client, &ChatClient::chatFinished, this,
                [&calls, &contents](quint64, bool ok, const QString& content, const QJsonArray& toolCalls, const QString&) {
            QVERIFY(ok);
            contents.append(content);
            calls.append(toolCalls);
        });
        client.chat(QString(), QJsonArray{QJsonObject{{"role", "user"}, {"content", "你好"}}}, {});
        QTRY_COMPARE(contents.size(), 1);
        QCOMPARE(deltas.join(QString()), QStringLiteral("你好"));
        QCOMPARE(client.lastTokensPerSecond(), 37.5);
        QCOMPARE(fake.requestHeaders.first().value("authorization"), QByteArray("Bearer secret"));
        client.chat(QString(), QJsonArray{QJsonObject{{"role", "user"}, {"content", "插入"}}}, {});
        QTRY_COMPARE(contents.size(), 2);
        const QJsonObject function = calls.at(1).first().toObject().value("function").toObject();
        QCOMPARE(function.value("name").toString(), QStringLiteral("text_insert"));
        QCOMPARE(function.value("arguments").toObject().value("text").toString(), QStringLiteral("你好世界")); // pieces joined
        QCOMPARE(calls.at(1).first().toObject().value("id").toString(), QStringLiteral("call_7"));
    }

    void engineSharedLayoutAndChildPath()
    {
        const QString release = QFINDTESTDATA("../../dependencies/llama.cpp-b12202");
        if (release.isEmpty()) QSKIP("Local llama.cpp release is not installed");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QDir root(temp.filePath(QStringLiteral("测试 安装/ai-engine")));
        QVERIFY(root.mkpath(QStringLiteral("cpu")));
        QVERIFY(root.mkpath(QStringLiteral("vulkan")));
        const QString server = QStringLiteral("/llama-server.exe");
        const QString impl = QStringLiteral("/llama-server-impl.dll");
        const QString cpu = root.filePath(QStringLiteral("cpu"));
        const QString vk = root.filePath(QStringLiteral("vulkan"));
        const QString original = QProcessEnvironment::systemEnvironment().value(QStringLiteral("PATH"));
        {
            ScopedEnvironment engine("OPEN_OFFICE_AI_ENGINE", QFile::encodeName(release));
            const QString oldCpu = LocalEngine::serverProgram(QStringLiteral("cpu"));
            const QString oldVk = LocalEngine::serverProgram(QStringLiteral("vulkan"));
            QVERIFY(oldCpu.endsWith(QStringLiteral("win-cpu-x64") + server));
            QVERIFY(oldVk.endsWith(QStringLiteral("win-vulkan-x64") + server));
            QProcess old;
            LocalEngine::configureServer(old, oldVk);
            QCOMPARE(old.workingDirectory(), QFileInfo(oldVk).absolutePath());
            QCOMPARE(old.processEnvironment().value(QStringLiteral("PATH")), original);
            QVERIFY(QFile::copy(oldCpu, cpu + server));
            QVERIFY(QFile::copy(oldVk, vk + server));
            QVERIFY(QFile::copy(QFileInfo(oldCpu).absolutePath() + impl, cpu + impl));
        }
        QProcess gpu;
        LocalEngine::configureServer(gpu, vk + server);
        QCOMPARE(gpu.workingDirectory(), cpu);
        QCOMPARE(gpu.processEnvironment().value(QStringLiteral("PATH")),
                 QDir::toNativeSeparators(cpu) + QDir::listSeparator() + original);
        QProcess processor;
        LocalEngine::configureServer(processor, cpu + server);
        QCOMPARE(processor.workingDirectory(), cpu);
        QCOMPARE(processor.processEnvironment().value(QStringLiteral("PATH")), original);
        QVERIFY(!processor.processEnvironment().contains(QStringLiteral("GGML_BACKEND_PATH")));
        QVERIFY(QFile::copy(cpu + impl, vk + impl));
        QProcess legacy;
        LocalEngine::configureServer(legacy, vk + server);
        QCOMPARE(legacy.workingDirectory(), vk);
        QCOMPARE(legacy.processEnvironment().value(QStringLiteral("PATH")), original);
        QCOMPARE(QProcessEnvironment::systemEnvironment().value(QStringLiteral("PATH")), original);
    }

    void engineUsesTheGraphicsCardNotIntegratedGraphics()
    {
        const QString list = QStringLiteral(
            "Available devices:\n"
            "  Vulkan0: Intel(R) Graphics (18366 MiB, 17598 MiB free)\n"
            "  Vulkan1: NVIDIA GeForce RTX 5070 Ti Laptop GPU (11944 MiB, 11176 MiB free)\n");
        QCOMPARE(LocalEngine::pickDevice(list, QStringLiteral("NVIDIA GeForce RTX 5070 Ti Laptop GPU")), QStringLiteral("Vulkan1"));
        QCOMPARE(LocalEngine::pickDevice(list, QString()), QStringLiteral("Vulkan1")); // never the integrated one
        QCOMPARE(LocalEngine::pickDevice(QStringLiteral("  Vulkan0: Intel(R) Graphics (18366 MiB, 1 MiB free)\n"), QString()),
                 QString());
    }

    void catalogFitsTheComputerAndItsDisks()
    {
        QTemporaryDir settingsRoot;
        ScopedEnvironment settingsFile("OPEN_OFFICE_SETTINGS_FILE", QFile::encodeName(settingsRoot.filePath("settings.ini")));
        ScopedEnvironment activeEnvironment("OPEN_OFFICE_AI_ACTIVE", QByteArray());
        ScopedEnvironment backendEnvironment("OPEN_OFFICE_AI_BACKEND", QByteArray());
        aiSettings().clear();
        const qint64 gb = 1LL << 30;
        QCOMPARE(supportedModels().size(), 3);
        const QStringList ids{QStringLiteral("openoffice-qwen3-1.7b"), QStringLiteral("openoffice-qwen3-4b"),
                              QStringLiteral("openoffice-qwen3-8b")};
        const QStringList files{QStringLiteral("OpenOffice-Qwen3-1.7B-Q8_0.gguf"),
                                QStringLiteral("OpenOffice-Qwen3-4B-Q4_K_M.gguf"),
                                QStringLiteral("OpenOffice-Qwen3-8B-Q4_K_M.gguf")};
        const QList<double> sizes{1.7, 2.3, 4.7};
        for (int i = 0; i < ids.size(); ++i) {
            const auto* model = findCatalogModel(ids.at(i));
            QVERIFY(model && model->repo.isEmpty());
            QCOMPARE(model->file, files.at(i));
            QCOMPARE(model->gigabytes, sizes.at(i));
            const auto local = asLocalModel(*model);
            QCOMPARE(local.family, QStringLiteral("qwen3"));
            QVERIFY(local.tools && local.thinking);
        }
        QCOMPARE(recommendedCatalogModel(32 * gb, 12 * gb).id, QStringLiteral("openoffice-qwen3-4b"));
        QCOMPARE(recommendedCatalogModel(16 * gb, 0).id, QStringLiteral("openoffice-qwen3-4b"));
        QCOMPARE(recommendedCatalogModel(4 * gb, 0).id, QStringLiteral("openoffice-qwen3-1.7b"));
        QCOMPARE(canonicalBuiltinModelId(QStringLiteral("qwen3-1.7b")), QStringLiteral("openoffice-qwen3-1.7b"));
        QCOMPARE(canonicalBuiltinModelId(QStringLiteral("builtin:qwen3-4b")), QStringLiteral("builtin:openoffice-qwen3-4b"));
        QCOMPARE(canonicalBuiltinModelId(QStringLiteral("qwen3-8b")), QStringLiteral("openoffice-qwen3-8b"));
        QVERIFY(findCatalogModel(QStringLiteral("qwen3-4b")));
        QCOMPARE(findCatalogModel(QStringLiteral("builtin:qwen3-4b"))->id, QStringLiteral("openoffice-qwen3-4b"));
        {
            ScopedEnvironment legacyModel("OPEN_OFFICE_AI_MODEL", "builtin:qwen3-4b");
            QCOMPARE(chosenBuiltinModel(), QStringLiteral("openoffice-qwen3-4b"));
        }
        setChosenBuiltinModel(QStringLiteral("builtin:qwen3-8b"));
        QCOMPARE(chosenBuiltinModel(), QStringLiteral("openoffice-qwen3-8b"));
        setActiveModelKey(QStringLiteral("builtin:qwen3-1.7b"));
        QCOMPARE(activeModelKey(), QStringLiteral("builtin:openoffice-qwen3-1.7b"));
        {
            ScopedEnvironment unset("OPEN_OFFICE_MODEL_DIR", QByteArray());
            QCOMPARE(modelFolder(), QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("models")));
        }

        QTemporaryDir folder;
        ScopedEnvironment directory("OPEN_OFFICE_MODEL_DIR", QFile::encodeName(folder.path()));
        QCOMPARE(modelFolder(), QDir::cleanPath(folder.path()));
        QVERIFY(installedModels().isEmpty());
        QFile part(folder.filePath(QStringLiteral("OpenOffice-Qwen3-4B-Q4_K_M.gguf.part")));
        QVERIFY(part.open(QIODevice::WriteOnly));
        part.close();
        QVERIFY(installedModels().isEmpty());
        QFile model(folder.filePath(QStringLiteral("OpenOffice-Qwen3-4B-Q4_K_M.gguf")));
        QVERIFY(model.open(QIODevice::WriteOnly));
        model.close();
        QCOMPARE(installedModels().size(), 1);
        QCOMPARE(installedModels().first().id, QStringLiteral("openoffice-qwen3-4b"));
    }

    void offlineCatalogDiscoveryAndSelection()
    {
        QTemporaryDir root;
        const QString base = root.filePath("download");
        ScopedEnvironment directory("OPEN_OFFICE_MODEL_DIR", QFile::encodeName(base));
        ScopedEnvironment settingsFile("OPEN_OFFICE_SETTINGS_FILE", QFile::encodeName(root.filePath("settings.ini")));
        ScopedEnvironment backend("OPEN_OFFICE_AI_BACKEND", QByteArray());
        ScopedEnvironment engineUrl("OPEN_OFFICE_AI_ENGINE_URL", closedOllamaUrl());
        aiSettings().clear();
        const auto& tuned = *findCatalogModel("openoffice-qwen3-1.7b");
        QVERIFY(tuned.repo.isEmpty());
        for (const QString& dir : {root.filePath("finetuned"), base + "/finetuned", base}) {
            QVERIFY(QDir().mkpath(dir));
            QFile file(QDir(dir).filePath(tuned.file));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.close();
            QCOMPARE(modelFilePath(tuned), QDir(dir).filePath(tuned.file));
            QVERIFY(modelInstalled(tuned));
        }
        const auto& tuned4b = *findCatalogModel("openoffice-qwen3-4b");
        QFile tuned4bFile(QDir(base).filePath(tuned4b.file));
        QVERIFY(tuned4bFile.open(QIODevice::WriteOnly));
        tuned4bFile.close();
        LocalAssistant ai;
        ai.refresh();
        QCOMPARE(ai.model(), tuned4b.id);
        QVERIFY(ai.chooseModel("builtin:qwen3-4b"));
        QCOMPARE(ai.model(), QStringLiteral("openoffice-qwen3-4b"));
        QCOMPARE(ai.currentModelKey(), QStringLiteral("builtin:openoffice-qwen3-4b"));
        {
            ScopedEnvironment active("OPEN_OFFICE_AI_ACTIVE", "builtin:qwen3-1.7b");
            ai.refresh();
            QCOMPARE(ai.currentModelKey(), QStringLiteral("builtin:openoffice-qwen3-1.7b"));
        }
        {
            ScopedEnvironment active("OPEN_OFFICE_AI_ACTIVE", "qwen3-4b");
            QCOMPARE(activeModelKey(), QStringLiteral("builtin:openoffice-qwen3-4b"));
        }
        {
            ScopedEnvironment pick("OPEN_OFFICE_AI_MODEL", "qwen3-8b");
            ai.refresh();
            QCOMPARE(chosenBuiltinModel(), QStringLiteral("openoffice-qwen3-8b"));
        }
        FakeOllama server;
        ScopedEnvironment source("OPEN_OFFICE_MODEL_SOURCE", server.url());
        ai.downloadModel(tuned.id);
        QVERIFY(!ai.downloader()->active());
        QVERIFY(ai.downloadStatus().contains(tuned.file));
        ai.downloader()->start(tuned, base);
        QVERIFY(!ai.downloader()->active());
        QCoreApplication::processEvents();
        QVERIFY(server.requestHeaders.isEmpty());
    }

    void offlineModelChoiceOffersImportAction()
    {
        QTemporaryDir root;
        ScopedEnvironment directory("OPEN_OFFICE_MODEL_DIR", QFile::encodeName(root.path()));
        ScopedEnvironment settingsFile("OPEN_OFFICE_SETTINGS_FILE", QFile::encodeName(root.filePath("settings.ini")));
        ScopedEnvironment backend("OPEN_OFFICE_AI_BACKEND", "builtin");
        ScopedEnvironment engineUrl("OPEN_OFFICE_AI_ENGINE_URL", closedOllamaUrl());
        aiSettings().clear();
        LocalAssistant ai;
        ai.refresh();
        QCOMPARE(ai.state(), LocalAiState::NoModel);
        const auto choices = ai.modelChoices();
        const auto setup = std::find_if(choices.cbegin(), choices.cend(), [](const ModelChoice& choice) {
            return choice.key == QStringLiteral("setup") && choice.group == QStringLiteral("本机模型");
        });
        QVERIFY(setup != choices.cend());
        QCOMPARE(setup->label, QStringLiteral("导入本机模型…"));
        QVERIFY(std::none_of(choices.cbegin(), choices.cend(), [](const ModelChoice& choice) {
            return choice.label == QStringLiteral("下载本机模型…");
        }));
    }

    void builtinEngineStartsOnFirstUseAndAnswers()
    {
        FakeOllama fake;
        fake.replies.insert(QStringLiteral("/health"), R"({"status":"ok"})");
        fake.chats = {FakeOllama::sse({QStringLiteral("请大家"), QStringLiteral("准时参会。")})};
        QTemporaryDir folder;
        QFile model(folder.filePath(QStringLiteral("OpenOffice-Qwen3-4B-Q4_K_M.gguf")));
        QVERIFY(model.open(QIODevice::WriteOnly));
        model.close();
        ScopedEnvironment backend("OPEN_OFFICE_AI_BACKEND", "builtin");
        ScopedEnvironment engineUrl("OPEN_OFFICE_AI_ENGINE_URL", fake.url());
        ScopedEnvironment directory("OPEN_OFFICE_MODEL_DIR", QFile::encodeName(folder.path()));
        LocalAssistant assistant;
        QVERIFY(assistant.builtin());
        assistant.refresh();
        QVERIFY(assistant.state() == LocalAiState::Ready);
        QCOMPARE(assistant.model(), QStringLiteral("openoffice-qwen3-4b"));
        QVERIFY(assistant.statusText().contains(QStringLiteral("openoffice-qwen3-4b")));
        QList<QStringList> finished;
        connect(&assistant, &LocalAssistant::taskFinished, this,
                [&finished](const QString& id, const QString& text, bool ok, const QString& error) {
            finished.append({id, text, ok ? QStringLiteral("ok") : QStringLiteral("failed"), error});
        });
        QVERIFY(assistant.runTask(*findTask(QStringLiteral("polish")), {QStringLiteral("大家要准时来开会"), {}, {}}));
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished[0].at(1), QStringLiteral("请大家准时参会。"));
        QCOMPARE(finished[0].at(2), QStringLiteral("ok"));
        QVERIFY(assistant.engine()->isReady());
        const QJsonObject request = fake.chatRequests().first();
        // A small model reasons briefly where the engine is fast (a graphics card); otherwise it answers directly.
        QCOMPARE(request.value("chat_template_kwargs").toObject().value("enable_thinking").toBool(true), false);
        QVERIFY(request.contains("response_format") == false); // polish answers in plain text
        QCOMPARE(assistant.lastSpeed(), 42.0);
    }

    void modelDownloadsResumeAndAreVerified()
    {
        const QByteArray payload = QByteArray(300000, 'x') + "end";
        QString sha = QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex());
        FakeOllama fake;
        fake.handler = [&payload, &sha](const QString& path, const QMap<QByteArray, QByteArray>& headers, FakeOllama::Response* response) {
            if (path == QStringLiteral("/api/v1/models/Qwen/Qwen3-1.7B-GGUF/repo/files")) {
                response->body = QJsonDocument(QJsonObject{{"Data", QJsonObject{{"Files", QJsonArray{QJsonObject{
                    {"Name", "OpenOffice-Qwen3-1.7B-Q8_0.gguf"}, {"Size", double(payload.size())}, {"Sha256", sha}}}}}}})
                                     .toJson(QJsonDocument::Compact);
                return true;
            }
            if (path == QStringLiteral("/models/Qwen/Qwen3-1.7B-GGUF/resolve/master/OpenOffice-Qwen3-1.7B-Q8_0.gguf")) {
                const QByteArray range = headers.value("range");
                const qint64 from = range.startsWith("bytes=") ? range.mid(6).split('-').first().toLongLong() : 0;
                response->status = from > 0 ? 206 : 200;
                response->body = payload.mid(from);
                return true;
            }
            return false;
        };
        QTemporaryDir folder;
        ScopedEnvironment source("OPEN_OFFICE_MODEL_SOURCE", fake.url());
        CatalogModel model = *findCatalogModel(QStringLiteral("openoffice-qwen3-1.7b"));
        model.repo = QStringLiteral("Qwen/Qwen3-1.7B-GGUF");
        QFile part(QDir(folder.path()).filePath(model.file + QStringLiteral(".part")));
        QVERIFY(part.open(QIODevice::WriteOnly));
        part.write(payload.left(1000)); // an earlier, interrupted download
        part.close();

        ModelDownloader downloader;
        QList<QStringList> results;
        connect(&downloader, &ModelDownloader::finished, this, [&results](const QString& id, bool ok, const QString& message) {
            results.append({id, ok ? QStringLiteral("ok") : QStringLiteral("failed"), message});
        });
        downloader.start(model, folder.path());
        QVERIFY(downloader.active());
        QTRY_COMPARE(results.size(), 1);
        QCOMPARE(results[0].at(1), QStringLiteral("ok"));
        QFile done(QDir(folder.path()).filePath(model.file));
        QVERIFY(done.open(QIODevice::ReadOnly));
        QCOMPARE(done.readAll(), payload);
        done.close();
        QVERIFY(!QFile::exists(part.fileName()));
        bool resumed = false;
        for (const auto& headers : fake.requestHeaders) resumed = resumed || headers.value("range") == "bytes=1000-";
        QVERIFY(resumed); // continued, not started over

        // A file that does not match the published SHA256 is thrown away, never used.
        QVERIFY(QFile::remove(done.fileName()));
        sha = QStringLiteral("00");
        downloader.start(model, folder.path());
        QTRY_COMPARE(results.size(), 2);
        QCOMPARE(results[1].at(1), QStringLiteral("failed"));
        QVERIFY(results[1].at(2).contains(QStringLiteral("核对没通过")));
        QVERIFY(!QFile::exists(done.fileName()));
        QVERIFY(!QFile::exists(part.fileName()));
    }

private:
    QTemporaryDir m_settings; // its settings.ini: a file QSettings may replace (a QTemporaryFile may not be)
};

QTEST_GUILESS_MAIN(AssistantTest)
#include "assistant_test.moc"
