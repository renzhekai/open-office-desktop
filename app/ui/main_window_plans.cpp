// Change-by-change plans (tables, sheets, slides, whole documents) and applying them.
#include "main_window.h"
#include "main_window_helpers.h"

#include "assistant/local_assistant.h"
#include "assistant/assistant_coordinator.h"
#include "assistant/style_profile.h"
#include "ui/assistant_ball.h"
#include "ui/theme_tokens.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <algorithm>
#include <memory>

namespace openoffice {

void MainWindow::planTableChanges(const QString& request, int table)
{
    readForAssistant(QStringLiteral("table.read"), [this, request, table](const CommandOutcome& read) {
        if (!read.ok) {
            m_assistantBall->showCard(QStringLiteral("修改表格"), read.message, {}, false);
            updateAssistantWorking();
            return;
        }
        m_planGrid = tableGridFrom(read.value);
        m_planTable = table;
        m_localAi->focus().lastTable = table;
        m_localAi->focus().lastActionKind = "table";
        m_localAi->focus().documentKey = documentKey();
        m_planRequest = request;
        // The program checks the arithmetic; the model gets the results as facts.
        m_planFormulas = tableFormulas(m_planGrid);
        QString prompt = tableForPrompt(m_planGrid, table);
        if (checkRequest(request) && !m_planFormulas.isEmpty())
            prompt += QStringLiteral("\n\n") + formulaFacts(m_planGrid, m_planFormulas);
        startTask(*findTask(QStringLiteral("table")), {prompt, request, currentDocumentName()});
    }, {{QStringLiteral("table"), table}});
}

void MainWindow::showTablePlan(const QList<PlannedEdit>& plan)
{
    showPlan(QStringLiteral("修改表格"), QStringLiteral("按这个要求，第 %1 张表格没有需要修改的地方。").arg(m_planTable), plan);
}

void MainWindow::offerDocumentStyle(const QJsonObject& outline, const QString& request, int choice)
{
    const auto paragraphs = outlineParagraphs(outline.value("blocks").toArray());
    const auto scenes = detectScenes(QString(), request + (paragraphs.isEmpty() ? QString() : paragraphs.first().text));
    const auto profile = loadStyleProfile();
    auto packs = scoreStylePacks(builtinStylePacks(), scenes, stylePreferences(profile, scenes), [] { return 0.0; });
    packs.removeIf([&](const ScoredStyle& item) { return profile.manual.value(item.pack->id) < 0; });
    std::stable_sort(packs.begin(), packs.end(), [](const auto& l, const auto& r) { return l.score > r.score; });
    if (packs.isEmpty()) {
        m_assistantBall->showCard(QStringLiteral("样式美化"), QStringLiteral("请先在排版偏好中启用一种风格。"), {});
        updateAssistantWorking();
        return;
    }
    if (const auto* named = namedStylePack(request)) {
        const auto it = std::find_if(packs.begin(), packs.end(), [named](const auto& item) { return item.pack == named; });
        if (it != packs.end()) std::rotate(packs.begin(), it, packs.end());
    }
    if (followupStyle(request) && !namedStylePack(request)) {
        const auto previous = m_localAi->focus().lastStyleId;
        packs.removeIf([&](const auto& item) { return item.pack->id == previous; });
        if (packs.isEmpty()) {
            m_assistantBall->showCard("更换风格", "没有其他已启用的风格。", {});
            updateAssistantWorking();
            return;
        }
        const auto preferred = previous == "steady-blue" ? "slate-minimal" : "steady-blue";
        const auto it = std::find_if(packs.begin(), packs.end(), [preferred](const auto& item) { return item.pack->id == preferred; });
        if (it != packs.end()) std::rotate(packs.begin(), it, packs.end());
    }
    const StylePack& pack = *packs[choice % packs.size()].pack;
    const auto plan = documentStylePlan(paragraphs, documentStyle(pack));
    if (plan.isEmpty()) {
        offerDefaultStyle(outline, 0, true);
        return;
    }
    QStringList lines{QStringLiteral("推荐“%1”。保留正文字体、字号、首行缩进和行距，只调整下列项目。").arg(pack.name)};
    if (outline.value("truncated").toBool()) lines << QStringLiteral("仅处理大纲可见的前 400 个内容块。");
    for (const auto& item : plan) lines << item.place + QStringLiteral("：") + item.after;
    const QString key = documentKey();
    QList<AssistantBall::CardAction> actions{
        {QStringLiteral("套用风格"), [this, key, plan, id = pack.id, outline] {
            readForAssistant(QStringLiteral("document.outline"), [this, key, plan, id, outline](const CommandOutcome& current) {
                if (!current.ok || key != documentKey() || current.value.value("blocks") != outline.value("blocks")) {
                    m_assistantBall->showCard(QStringLiteral("样式美化"), QStringLiteral("文档已变化，请重新生成美化计划。"), {});
                    updateAssistantWorking();
                    return;
                }
                applyDocumentStyle(plan, id, key);
            });
        }}};
    if (packs.size() > 1) actions.append({QStringLiteral("换个风格"), [this, outline, request, choice] {
        offerDocumentStyle(outline, request, choice + 1);
    }});
    auto& focus = m_localAi->focus();
    focus.lastStyleId = pack.id;
    focus.lastActionKind = "stylePreview";
    focus.documentKey = documentKey();
    rememberPreview("样式美化计划", pack.name);
    m_assistantBall->showCard(QStringLiteral("样式美化计划"), lines.join(QLatin1Char('\n')), actions);
    updateAssistantWorking();
}

void MainWindow::applyDocumentStyle(QList<PlannedEdit> edits, const QString& packId, const QString& key, int done)
{
    if (key != documentKey()) return;
    if (done == edits.size()) {
        m_documentStyles.insert(key, packId);
        m_localAi->focus().lastStyleId = packId;
        m_localAi->focus().lastActionKind = "style";
        m_localAi->recordAction("套用风格", "已套用风格 " + findStylePack(packId)->name);
        saveConversation();
        m_assistantBall->showSuccess(QStringLiteral("样式美化"), QStringLiteral("已套用“%1”，共调整 %2 组格式，均可撤销。")
            .arg(findStylePack(packId)->name).arg(done));
        return;
    }
    runAssistantCommand(edits[done].command, [this, edits, packId, key, done](const CommandOutcome& outcome) {
        if (outcome.ok) applyDocumentStyle(edits, packId, key, done + 1);
        else m_assistantBall->showCard(QStringLiteral("美化未完成"), QStringLiteral("已调整 %1 组。").arg(done) + outcome.message, {}, false);
    }, true);
}

void MainWindow::offerDefaultStyle(const QJsonObject& outline, int table, bool allTables)
{
    // One table (the one named or with the cursor), every table (the request is about
    // tables), or the document: paragraphs, then each table's header and numbers.
    const QList<OutlineParagraph> paragraphs = outlineParagraphs(outline.value(QStringLiteral("blocks")).toArray());
    const int tables = qMin(outline.value(QStringLiteral("tables")).toInt(), 10);
    auto plan = std::make_shared<QList<PlannedEdit>>(table || allTables ? QList<PlannedEdit>() : defaultDocumentStyle(paragraphs));
    auto queue = std::make_shared<QList<int>>();
    if (table) queue->append(table);
    else for (int t = 1; t <= tables; ++t) queue->append(t);
    // One table read after another; the step is kept alive only by the read in flight.
    auto next = std::make_shared<std::function<void()>>();
    const std::weak_ptr<std::function<void()>> step = next;
    *next = [this, plan, queue, step] {
        if (queue->isEmpty()) {
            showPlan(QStringLiteral("优化样式"), QStringLiteral("看起来已经很整齐了，没有需要改的地方。"), *plan,
                     QStringLiteral("按常用的样式，建议改 %1 处。可以逐条改，也可以全部改正；改完都能撤销。").arg(plan->size()));
            return;
        }
        const int number = queue->takeFirst();
        readForAssistant(QStringLiteral("table.read"), [this, plan, self = step.lock(), number](const CommandOutcome& read) {
            if (read.ok) plan->append(defaultTableStyle(tableGridFrom(read.value), number));
            if (self) (*self)();
        }, {{QStringLiteral("table"), number}});
    };
    (*next)();
}

static QString nextSlideStyle(const QString& style)
{
    auto ids = slideStyleIds();
    const auto profile = loadStyleProfile();
    ids.removeIf([&](const QString& id) { return profile.manual.value(id) < 0; });
    return ids.isEmpty() ? style : ids.value((ids.indexOf(style) + 1) % ids.size());
}

void MainWindow::previewPresentation(QList<PlannedEdit> plan, const QString& style)
{
    for (auto& edit : plan) edit.command.arguments["style"] = style;
    const bool replace = !plan.isEmpty() && plan.first().command.arguments.value("replaceBlank").toBool();
    const auto intro = QString("使用“%1”，%2 %3 页。%4可逐页执行或全部执行，每页都可撤销。")
        .arg(slideStyleName(style), replace ? "生成" : "追加").arg(plan.size())
        .arg(replace ? "仅替换仍为空白的默认首页。" : "");
    showPlan("起草演示文稿", "没有得到可用的演示大纲，请重试。", plan, intro);
}

void MainWindow::offerPresentationStyle(const QJsonObject& read, const QString& text, const QString& selected)
{
    const auto key = documentKey();
    const auto count = read["count"].toInt(-1);
    if (count < 0 || count != read["slides"].toArray().size() || read["truncated"].toBool()) {
        m_assistantBall->showCard("美化风格", "没有读到完整演示，请稍后重试。", {}, false);
    } else if (!count || blankPresentation(read)) {
        m_assistantBall->showCard("美化风格", "演示文稿为空，请先生成演示或加一页内容。", {});
    } else {
        QString style = selected.isEmpty() ? namedSlideStyle(text) : selected;
        if (style.isEmpty()) {
            const auto content = slidesContext(read);
            style = content.contains("发布会") ? "dark-keynote"
                  : content.contains(QRegularExpression("复盘|经营|董事会|战略")) ? "mckinsey-exec" : "fluent-light";
        }
        const auto intro = QString("已读取 %1 页。使用“%2”统一背景、字体和标题层级，保留原有内容，可撤销。")
            .arg(count).arg(slideStyleName(style));
        rememberPreview("美化风格", intro);
        m_assistantBall->showCard("美化风格", intro, {
            {"应用美化", [this, key, style] {
                if (key != documentKey() || !m_documentOpened) return;
                runAssistantCommand({"slides.theme", {{"palette", slidePaletteId(style)}}, CommandSource::User},
                    [this, key, style](const CommandOutcome& result) {
                        if (result.ok) m_documentStyles.insert(key, style);
                    }, false);
            }},
            {"换个风格", [this, key, read, text, style] {
                if (key == documentKey() && m_documentOpened) offerPresentationStyle(read, text, nextSlideStyle(style));
            }},
            {"不要", [this] { m_assistantBall->showCard("已取消", "演示文稿未改动。", {}); }}
        });
    }
    updateAssistantWorking();
}

bool MainWindow::offerSheetStyle(const QJsonObject& read, const QString& text, const QString& selected)
{
    if (isQuestion(text)) return false;
    const QString key = documentKey();
    const auto profile = loadStyleProfile();
    QString words = read["sheet"].toString();
    const auto rows = read["rows"].toArray();
    for (const auto& cell : rows.isEmpty() ? QJsonArray() : rows.first().toArray()) words += " " + cell.toVariant().toString();
    const auto scenes = detectScenes({}, words);
    auto packs = scoreStylePacks(builtinStylePacks(), scenes, stylePreferences(profile, scenes), [] { return 0.0; });
    packs.removeIf([&](const ScoredStyle& item) { return profile.manual.value(item.pack->id) < 0; });
    std::stable_sort(packs.begin(), packs.end(), [](const auto& a, const auto& b) { return a.score > b.score; });
    const auto* named = namedSheetStyle(text);
    const auto preferred = !selected.isEmpty() ? selected : named ? named->id : m_documentStyles.value(key);
    const auto it = std::find_if(packs.begin(), packs.end(), [&](const auto& item) { return item.pack->id == preferred; });
    if (it != packs.end()) std::rotate(packs.begin(), it, packs.end());
    if (packs.isEmpty()) return false;
    const auto* pack = packs.at(selected.isEmpty() && followupStyle(text) && packs.size() > 1 ? 1 : 0).pack;
    auto plan = planSheetWish(text, read, *pack);
    if (!plan) return false;
    if (plan->recommendTemplates) {
        QList<AssistantBall::CardAction> choices;
        for (const QString& title : QStringList{"预算执行表", "项目进度追踪表", "财务利润表", "销售明细汇总表"})
            choices.append({title, [this, key, title] {
                if (key != documentKey()) return;
                const auto request = "建个" + title;
                m_assistantBall->addRequest(request);
                m_coordinator->runAssistantRules(request);
            }});
        m_assistantBall->showCard("选择空白模板", "工作表为空。选择要建的表，业务数据留空，公式自动计算。", choices);
        updateAssistantWorking();
        return true;
    }
    if (!plan->styleId.isEmpty() && plan->styleId != pack->id
        && (!selected.isEmpty() || profile.manual.value(plan->styleId) < 0)) {
        if (auto replacement = planBlankSheetWish(text, pack)) plan = replacement;
    }
    QStringList lines = plan->notes;
    if (const auto* style = findStylePack(plan->styleId))
        lines.prepend(QString("按“%1”风格，建议改 %2 处。").arg(style->name).arg(plan->edits.size()));
    int number = 0;
    for (const auto& step : plan->edits) {
        const auto check = validateCommand(step.command);
        if (!check.ok) {
            m_assistantBall->showCard("表格参数", check.message, {}, false);
            updateAssistantWorking();
            return true;
        }
        lines << QString("%1. %2 · %3").arg(++number).arg(step.place, step.after);
    }
    QList<AssistantBall::CardAction> actions;
    if (!plan->edits.isEmpty()) {
        lines << "执行后可逐步撤销。";
        actions.append({plan->edits.size() == 1 ? "执行" : "全部改正", [this, key, read, wish = *plan] {
            readForAssistant("sheet.read", [this, key, read, wish](const CommandOutcome& current) {
                bool same = current.ok && key == documentKey() && m_documentOpened;
                for (const auto* field : {"sheet", "used", "range", "rows", "formulas", "truncated"})
                    same = same && current.value[field] == read[field];
                if (!same) {
                    m_assistantBall->showCard("表格提示", "工作表已变化或无法读取，请重新生成计划。", {}, false);
                    updateAssistantWorking();
                    return;
                }
                applySheetPlan(wish, key, read["sheet"].toString());
            });
        }});
        if (!plan->styleId.isEmpty() && packs.size() > 1) {
            const auto current = std::find_if(packs.begin(), packs.end(), [&](const auto& item) { return item.pack->id == plan->styleId; });
            const QString next = current == packs.end() || current + 1 == packs.end() ? packs.first().pack->id : (current + 1)->pack->id;
            actions.append({"换个风格", [this, key, read, text, next] {
                if (key == documentKey()) offerSheetStyle(read, text, next);
            }});
        }
        actions.append({"不要", [this] { m_assistantBall->showCard("已取消", "表格未改动。", {}); }});
    }
    const auto description = lines.join('\n');
    rememberPreview(plan->title, description);
    m_assistantBall->showCard(plan->title, description, actions);
    updateAssistantWorking();
    return true;
}

void MainWindow::applySheetPlan(const SheetWishPlan& plan, const QString& key, const QString& sheet, int index)
{
    if (!m_documentOpened || key != documentKey()) return;
    if (index == plan.edits.size()) {
        if (!plan.styleId.isEmpty()) m_documentStyles.insert(key, plan.styleId);
        const auto message = QString("已完成 %1 项，可逐步撤销。").arg(index);
        m_localAi->recordAction(plan.title, message);
        saveConversation();
        m_assistantBall->showSuccess(plan.title, message);
        updateAssistantWorking();
        return;
    }
    auto command = plan.edits.at(index).command;
    if (!sheet.isEmpty()) command.arguments["sheet"] = sheet;
    runAssistantCommand(command, [this, key, sheet, plan, index](const CommandOutcome& result) {
        if (key != documentKey()) return;
        if (result.ok) applySheetPlan(plan, key, sheet, index + 1);
        else {
            m_assistantBall->showCard("表格计划已停止", QString("已完成 %1 项。%2").arg(index).arg(result.message), {}, false);
            updateAssistantWorking();
        }
    }, true);
}

void MainWindow::showPlan(const QString& title, const QString& nothingToDo, const QList<PlannedEdit>& plan, const QString& intro)
{
    m_edits.clear();
    m_editsTitle = title;
    m_applyingAllCorrections = false;
    rememberPreview(title, plan.isEmpty() ? nothingToDo : QString("预览 %1 项，首项 %2 %3").arg(plan.size()).arg(plan.first().place, plan.first().after));
    QList<AssistantBall::CorrectionItem> items;
    for (const PlannedEdit& edit : plan) {
        m_edits.append(edit.command);
        const QString before = edit.before.size() > 40 ? edit.before.left(40) + QStringLiteral("…") : edit.before;
        items.append({edit.before.isEmpty() ? edit.place : edit.place + QStringLiteral("：") + before, edit.after, edit.reason});
    }
    m_correctionState = QList<int>(m_edits.size(), 0);
    if (m_edits.isEmpty()) {
        m_assistantBall->showCard(m_editsTitle, nothingToDo, {}, true);
        updateAssistantWorking();
        return;
    }
    const bool slides = plan.first().command.name == "slide.add";
    std::function<void()> changeStyle;
    if (slides) changeStyle = [this, plan, key = documentKey()] {
        if (m_documentOpened && key == documentKey())
            previewPresentation(plan, nextSlideStyle(plan.first().command.arguments["style"].toString()));
    };
    m_assistantBall->showCorrections(m_editsTitle, items, intro, slides, changeStyle);
    updateAssistantWorking();
}

void MainWindow::applyCorrection(int index, std::function<void(bool)> done)
{
    if (index < 0 || index >= m_edits.size()) return;
    if (m_correctionState[index] == 1) {
        done(true);
        return;
    }
    runAssistantCommand(m_edits[index],
                        [this, index, done](const CommandOutcome& outcome) {
                            if (outcome.ok && index < m_edits.size() && m_edits[index].name == "slide.add")
                                m_documentStyles.insert(documentKey(), m_edits[index].arguments["style"].toString());
                            if (index < m_correctionState.size())
                                m_correctionState[index] = outcome.ok ? 1 : (m_editsTitle == QStringLiteral("起草演示文稿") ? 0 : 2);
                            done(outcome.ok);
                        }, true);
}

void MainWindow::applyRemainingCorrections(int fixed)
{
    for (int i = 0; i < m_edits.size(); ++i) {
        if (m_correctionState[i] != 0) continue;
        applyCorrection(i, [this, i, fixed](bool ok) {
            m_assistantBall->markCorrection(i, ok);
            if (!ok && m_editsTitle == QStringLiteral("起草演示文稿")) {
                m_applyingAllCorrections = false;
                return;
            }
            applyRemainingCorrections(fixed + (ok ? 1 : 0));
        });
        return;
    }
    m_applyingAllCorrections = false;
    m_assistantBall->finishAllCorrections();
    if (fixed > 0) {
        m_localAi->recordAction("全部改正", m_editsTitle + QString(" 成功 %1 项，失败 %2 项").arg(fixed).arg(m_correctionState.count(2)));
        saveConversation();
    }
    if (m_correctionState.contains(2)) {
        m_assistantBall->showCard(m_editsTitle, QStringLiteral("已改好 %1 处，另有 %2 处修改失败。").arg(fixed).arg(m_correctionState.count(2)), {}, false);
        return;
    }
    m_assistantBall->showSuccess(m_editsTitle.isEmpty() ? QStringLiteral("全文校对") : m_editsTitle,
        (m_editsTitle == QStringLiteral("起草演示文稿")
             ? QStringLiteral("已执行 ") + QString::number(fixed) + QStringLiteral(" 页，每页都可以用撤销恢复。")
             : QStringLiteral("已改好 ") + QString::number(fixed) + QStringLiteral(" 处，每处都可以用撤销恢复。")));
}

} // namespace openoffice
