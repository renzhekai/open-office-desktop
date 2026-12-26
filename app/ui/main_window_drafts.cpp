// Writing tasks: starting them, what to do with their answers, and the look of a draft.
#include "main_window.h"
#include "main_window_helpers.h"

#include "assistant/chinese_guard.h"
#include "assistant/local_assistant.h"
#include "assistant/assistant_coordinator.h"
#include "assistant/markdown_html.h"
#include "assistant/style_profile.h"
#include "engine/office_engine.h"
#include "ui/assistant_ball.h"

#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QMenu>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTimer>
#include <algorithm>

namespace openoffice {

void MainWindow::confirmDraft(const QString& request, const QString& genre)
{
    auto& focus = m_localAi->focus();
    focus.pendingDraft = request;
    focus.lastActionKind = "clarify";
    focus.documentKey = documentKey();
    const QString question = "这份" + genre + "要写给谁，围绕什么主题，最想突出哪些要点？";
    m_localAi->recordExchange(request, question);
    recordConversationMessage({"assistant", "起草前确认", question});
    m_assistantBall->showCard("起草前确认", question, {
        {"按通用框架起草（缺项用【】留空）", [this, genre, key = documentKey(), request] {
            auto& focus = m_localAi->focus();
            if (key != documentKey() || focus.pendingDraft != request) return;
            const auto draft = blankFramework(genre);
            focus.pendingDraft.clear();
            focus.lastDraftText = draft;
            focus.lastParagraph = 0;
            focus.lastActionKind = "draft";
            m_localAi->recordExchange("按通用框架起草", draft);
            m_assistantBall->beginReply("留空框架", true);
            m_assistantBall->endReply(draft, true, {
                {"插入文档", [this, key, draft] { placeDraft(key, draft, false); }},
                {"替换全文", [this, key, draft] { placeDraft(key, draft, true); }}});
        }}
    });
    updateAssistantWorking();
}

void MainWindow::offerDiagnosis(const QString& request, const QString& text, const QJsonObject& outline, bool truncated)
{
    const auto report = diagnoseDocument(text, outline, truncated);
    const auto key = documentKey();
    m_localAi->focus().lastActionKind = "diagnosis";
    m_localAi->recordExchange(request, report.description);
    recordConversationMessage({"assistant", "文档诊断与可执行方案", report.description});
    QList<AssistantBall::CardAction> actions;
    if (report.safeCount) {
        actions.append({QString("修正查出的 %1 处").arg(report.safeCount), [this, key, text, report] {
            readForAssistant("document.getText", [this, key, text, report](const CommandOutcome& now) {
                if (!now.ok || key != documentKey() || now.value["text"] != text || now.value["truncated"].toBool()) {
                    m_assistantBall->showCard("文档诊断", "无法核对原文，请重新诊断。", {}, false);
                    updateAssistantWorking();
                    return;
                }
                m_edits.clear();
                m_editsTitle = "修正错字和标点";
                for (auto it = report.replacements.cbegin(); it != report.replacements.cend(); ++it)
                    m_edits.append({"document.replaceText", {{"find", it.key()}, {"replace", it.value()}}, CommandSource::Assistant});
                m_correctionState = QList<int>(m_edits.size(), 0);
                applyRemainingCorrections(0);
            });
        }});
    }
    const auto submit = [this, key](const QString& prompt) {
        if (key != documentKey()) return;
        m_assistantBall->addRequest(prompt);
        m_coordinator->askLocalAi(prompt);
    };
    actions.append({truncated || text.size() > 8000 ? "审阅已读部分" : "全文深度审阅", [submit] {
        submit("请深度审阅文档，逐条引用原文短句，给出问题和可直接替换的改法，只给建议。");
    }});
    actions.append({"一键排版美化", [this, key] {
        readForAssistant("document.outline", [this, key](const CommandOutcome& now) {
            if (now.ok && key == documentKey()) offerDocumentStyle(now.value, "排版美化");
            else m_assistantBall->showCard("排版美化", "无法读取当前文档大纲。", {}, false);
            updateAssistantWorking();
        });
    }});
    if (!truncated && text.size() <= kTaskTextLimit) actions.append({"润色语言更通顺", [this, key, text] {
        readForAssistant("document.getText", [this, key, text](const CommandOutcome& now) {
            if (!now.ok || key != documentKey() || now.value["text"] != text) {
                m_assistantBall->showCard("全文润色", "文档已变化，请重新诊断。", {}, false);
                updateAssistantWorking();
                return;
            }
            m_assistantBall->addRequest("润色全文");
            TaskInput input{text, "润色全文", currentDocumentName()};
            input.draftRevision = true;
            whenLocalAiReady([this, input] { startTask(*findTask("polish"), input); });
        });
    }});
    m_assistantBall->showCard("文档诊断与可执行方案", report.description, actions);
    updateAssistantWorking();
}

void MainWindow::changeDraftStyle(const QString& text)
{
    const auto& focus = m_localAi->focus();
    m_draftText = focus.lastDraftText;
    m_draftInput = {{}, text, currentDocumentName()};
    m_draftTask = "write";
    m_draftScenes = detectScenes("write", text);
    const auto profile = loadStyleProfile();
    m_draftScores = scoreStylePacks(builtinStylePacks(), m_draftScenes, stylePreferences(profile, m_draftScenes), [] { return 0.0; });
    m_draftScores.removeIf([&](const auto& item) { return profile.manual.value(item.pack->id) < 0; });
    m_draftShown = {focus.lastStyleId};
    const StylePack* next = nullptr;
    for (const auto& item : m_draftScores) {
        if (item.pack->id == focus.lastStyleId) continue;
        if (!next || item.pack->id == "steady-blue" || (item.pack->id == "slate-minimal" && next->id != "steady-blue"))
            next = item.pack;
    }
    if (next) showDraftStyle(next, {});
    else m_assistantBall->showCard("更换风格", "没有其他已启用的风格。", {});
    updateAssistantWorking();
}

QString MainWindow::previousDraft() const
{
    if (!m_localAi->focus().lastDraftText.isEmpty()) return m_localAi->focus().lastDraftText;
    // 只找当前对话里的正文，跳过执行回执、短寒暄、错误和排版预览。
    for (auto it = m_conversation.messages.crbegin(); it != m_conversation.messages.crend(); ++it) {
        if (it->role != "assistant" || !it->ok || !it->markdown) continue;
        const auto text = it->text.trimmed();
        if (const auto draft = usableDraft(text); !draft.isEmpty()) return draft;
    }
    return {};
}

void MainWindow::placeDraft(const QString& key, const QString& text, bool replace, const QJsonObject& layout, const QString& extraMaterial)
{
    if (!m_documentOpened || m_openedKind != DocumentKind::Text || key != documentKey()) {
        m_assistantBall->showCard(QStringLiteral("使用成稿"), QStringLiteral("当前文档已切换，请重新确认要写入的文档。"), {}, false);
        return;
    }
    const auto draft = sanitizeInsertedText(text.section(draftWarningPrefix, 0, 0));
    const auto insert = [this, key, chat = m_conversation.id, draft, replace, layout](const QString& material) {
        if (key != documentKey() || chat != m_conversation.id) return;
        const auto warning = draftWarning(draft, material);
        if (!warning.isEmpty())
            m_assistantBall->showCard("数字核对", warning.mid(4).replace("插入前请核对", "请核对"), {});
        runAssistantCommand({"text.insert", {{"text", draft}, {"format", "markdown"}, {"position", "after"}},
                             CommandSource::Assistant}, {}, false, layout, replace);
    };
    const auto checkAndInsert = [this, key, chat = m_conversation.id, draft, replace, insert](const QString& material, int currentLen) {
        if (key != documentKey() || chat != m_conversation.id) return;
        // B-134-1 二道保险：替换全文时新稿字数不足原文一半，先弹非阻塞确认卡防止误清空整篇文档。
        if (replace && currentLen >= 40 && draft.size() * 2 < currentLen) {
            m_assistantBall->showCard(QStringLiteral("确认替换全文"),
                QStringLiteral("原文共 %1 字，将替换为 %2 字。确定要覆盖整篇文档吗？").arg(currentLen).arg(draft.size()),
                {{QStringLiteral("确认替换"), [insert, material] { insert(material); }},
                 {QStringLiteral("取消"), [] {}}}, true);
            return;
        }
        insert(material);
    };
    // 替换全文或可能含新数字时读取最新正文，兼做长度保护与数字核对。
    if (!replace && unverifiedDraftNumbers(draft, {}).isEmpty()) return insert({});
    QStringList supplied;
    if (!extraMaterial.trimmed().isEmpty()) supplied << extraMaterial;
    for (const auto& message : m_conversation.messages)
        if (message.role == "user") supplied << message.text;
    readForAssistant("document.getText", [checkAndInsert, supplied](const CommandOutcome& current) {
        const QString docText = current.value["text"].toString();
        checkAndInsert(supplied.join('\n') + "\n" + docText, docText.trimmed().size());
    });
}

void MainWindow::showDraftMenu(const QString& id)
{
    if (id == "draft") {
        m_assistantBall->setDraftMode("write", "自由起草", "输入主题和要求，按回车起草");
        m_assistantBall->setQuickActions({}, {{"notice", "通知"}, {"templates", "更多模板"}, {"back", "‹ 返回"}});
        return;
    }
    if (id == "templates") {
        auto* menu = new QMenu(m_assistantBall);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        for (const auto* task : tasksFor(TaskScope::Writing))
            menu->addAction(task->title, this, [this, task] { m_coordinator->runQuickAction(task->id); });
        menu->popup(QCursor::pos());
        return;
    }
    if (id == QStringLiteral("back")) {
        m_assistantBall->setDraftMode(QString(), QString(), QString());
        refreshQuickActions();
        return;
    }
    if (const auto* spec = findTask(id))
        m_assistantBall->setDraftMode(spec->id, spec->title, spec->placeholder);
}

QString MainWindow::documentKey() const
{
    return !m_openedPath.isEmpty() ? QDir::cleanPath(m_openedPath) : QStringLiteral("untitled:") + m_untitledTitle;
}

void MainWindow::offerDraftStyle()
{
    const auto random = [] { return QRandomGenerator::global()->generateDouble(); };
    // What it is for: the kind of draft, the request and the draft's own title.
    QString title;
    for (const QString& line : m_draftText.split(QLatin1Char('\n')))
        if (!line.trimmed().isEmpty()) {
            title = line.trimmed();
            break;
        }
    // The person's preferences (learned, or set in the 风格档案) are part of the score; a pack
    // set to 不用 is left out, one set to 常用 is always among the candidates.
    const StyleProfile profile = loadStyleProfile();
    m_draftScenes = detectScenes(m_draftTask, m_draftInput.detail + QLatin1Char('\n') + title);
    const QList<ScoredStyle> scored = scoreStylePacks(builtinStylePacks(), m_draftScenes,
                                                      stylePreferences(profile, m_draftScenes), random);
    m_draftScores.clear();
    for (const ScoredStyle& item : scored)
        if (profile.manual.value(item.pack->id) >= 0) m_draftScores.append(item);
    if (m_draftScores.isEmpty()) m_draftScores = scored;
    m_draftShown.clear();
    if (const auto* named = namedStylePack(m_draftInput.detail); named && profile.manual.value(named->id) >= 0) {
        showDraftStyle(named, "（按要求选用）");
        return;
    }
    // A document that has a drafted look keeps it (换个风格 still offers others).
    if (const StylePack* kept = findStylePack(m_documentStyles.value(documentKey())); kept && profile.manual.value(kept->id) >= 0) {
        showDraftStyle(kept, QStringLiteral("（沿用这份文档之前的排版）"));
        return;
    }
    m_styleCandidates = styleCandidates(m_draftScores, 4, random);
    for (const ScoredStyle& item : m_draftScores) {
        const bool listed = std::any_of(m_styleCandidates.begin(), m_styleCandidates.end(),
                                        [&item](const ScoredStyle& candidate) { return candidate.pack == item.pack; });
        if (profile.manual.value(item.pack->id) > 0 && !listed && m_styleCandidates.size() < 8) m_styleCandidates.append(item);
    }
    if (m_styleCandidates.isEmpty()) {
        showDraftStyle(nullptr, QString());
        return;
    }
    if (m_localAi->state() != LocalAiState::Ready) {
        showDraftStyle(drawStyle(m_styleCandidates, {}, random), QStringLiteral("（按场景和权重挑的）"));
        return;
    }
    TaskInput input{m_draftText, m_draftInput.detail.isEmpty() ? title : m_draftInput.detail, currentDocumentName()};
    for (const ScoredStyle& candidate : m_styleCandidates) input.options.append(candidate.pack->id);
    startTask(*findTask(QStringLiteral("styleChoice")), input);
}

void MainWindow::showDraftStyle(const StylePack* pack, const QString& why)
{
    using Action = AssistantBall::ReplyAction;
    const QString text = m_draftText;
    const QString packId = pack ? pack->id : QString();
    auto& focus = m_localAi->focus();
    focus.lastDraftText = text;
    focus.lastParagraph = 0;
    focus.lastStyleId = packId;
    focus.lastActionKind = "draft";
    focus.documentKey = documentKey();
    if (pack) m_localAi->recordExchange("预览排版", pack->name);
    saveConversation();
    auto bodyFormat = explicitBodyFormat(m_draftInput.detail);
    if (pack) bodyFormat["style"] = pack->id;
    const auto constraints = m_localAi->sessionConstraints();
    for (auto it = constraints.crbegin(); it != constraints.crend(); ++it) {
        const auto format = explicitBodyFormat(*it);
        for (auto field = format.begin(); field != format.end(); ++field)
            if (!bodyFormat.contains(field.key())) bodyFormat.insert(field.key(), field.value());
    }
    const bool append = m_draftInput.detail.contains(QRegularExpression("在最后|文末|末尾|补一段|接着写|续写"));
    if (pack) m_draftShown.append(pack->id);
    QList<Action> actions{
        Action{QStringLiteral("插入文档"), [this, text, packId, bodyFormat, append, key = documentKey()] {
            if (key != documentKey()) return;
            if (!packId.isEmpty()) {
                m_documentStyles.insert(documentKey(), packId);
                // Kept as first shown counts a little; chosen after switching counts a lot.
                StyleProfile profile = loadStyleProfile();
                const bool switched = m_draftShown.size() > 1 && m_draftShown.last() == packId;
                recordStyleSignal(&profile, packId, mainScene(m_draftScenes), documentKey(),
                                  switched ? QStringLiteral("chosen") : QStringLiteral("kept"));
                saveStyleProfile(profile);
            }
            runAssistantCommand({QStringLiteral("text.insert"),
                                 {{QStringLiteral("text"), text.left(20000)}, {QStringLiteral("format"), QStringLiteral("markdown")},
                                  {QStringLiteral("position"), append ? QStringLiteral("end") : QStringLiteral("after")}},
                                 CommandSource::Assistant}, {}, false, bodyFormat);
        }}};
    if (pack && m_draftScores.size() > 1)
        actions.append(Action{QStringLiteral("换个风格"), [this, packId] {
            StyleProfile profile = loadStyleProfile(); // switched away from: counts against it
            recordStyleSignal(&profile, packId, mainScene(m_draftScenes), documentKey(), QStringLiteral("rejected"));
            saveStyleProfile(profile);
            if (m_draftShown.size() >= m_draftScores.size()) m_draftShown = {m_draftShown.last()};
            m_assistantBall->addRequest(QStringLiteral("换个风格"));
            showDraftStyle(drawStyle(m_draftScores, m_draftShown, [] { return QRandomGenerator::global()->generateDouble(); }),
                           QStringLiteral("（按场景和权重换的）"));
        }});
    if (m_documentOpened && m_openedKind == DocumentKind::Text)
        actions.append(Action{QStringLiteral("替换全文"), [this, text, packId, bodyFormat, key = documentKey()] {
            if (!packId.isEmpty() && key == documentKey()) m_documentStyles.insert(key, packId);
            placeDraft(key, text, true, bodyFormat);
        }});
    actions.append(Action{QStringLiteral("重写"), [this] {
        const TaskSpec* spec = findTask(m_draftTask);
        if (!spec) return;
        m_assistantBall->addRequest(QStringLiteral("再来一次"));
        const TaskInput input = m_draftInput;
        whenLocalAiReady([this, spec, input] { startTask(*spec, input); });
    }});
    actions.append(Action{QStringLiteral("复制"), [text] { QGuiApplication::clipboard()->setText(text); }, false});
    const DraftLength length = draftLength(m_draftInput.detail);
    const int chars = countDraftBodyChars(text);
    QString lengthNote = length.minimum ? QStringLiteral("<p>当前正文约 %1 字（要求%2）</p>").arg(chars).arg(length.label.toHtmlEscaped()) : QString();
    if (length.maximum && chars > length.maximum)
        lengthNote += QStringLiteral("<p>超出上限 %1 字，可点“重写”调整。</p>").arg(chars - length.maximum);
    if (chars < length.minimum) actions.append(Action{QStringLiteral("再扩写"), [this, text] {
        TaskInput next = m_draftInput;
        next.text = text;
        next.insist = true;
        if (const TaskSpec* spec = findTask(m_draftTask)) startTask(*spec, next);
    }});
    if (!pack) { // no style packs: the plain look
        m_assistantBall->showRichReply(QStringLiteral("排版"), lengthNote + markdownToHtml(text, MarkdownTarget::Bubble, nullptr, bodyFormat), actions);
        return;
    }
    // The beginning of the draft in this look (a table that starts there is shown whole).
    QStringList preview;
    int lines = 0, previewChars = 0;
    const QStringList all = text.split(QLatin1Char('\n'));
    for (const QString& line : all) {
        if (((lines >= 8 || previewChars >= 340) && !line.trimmed().startsWith(QLatin1Char('|'))) || preview.size() >= 40) break;
        preview.append(line);
        previewChars += int(line.size());
        if (!line.trimmed().isEmpty()) ++lines;
    }
    if (preview.size() < all.size()) preview.append(QStringLiteral("……"));
    const DocumentStyle style = documentStyle(*pack);
    if (chars >= length.minimum && preview.size() < all.size()) {
        actions.append(Action{QStringLiteral("查看全文"), [this, text, style, bodyFormat, lengthNote, actions] {
            m_assistantBall->showRichReply(QStringLiteral("全文预览"), lengthNote
                + markdownToHtml(text, MarkdownTarget::Bubble, &style, bodyFormat), actions);
        }});
    }
    const QString description = bodyFormat.size() == (bodyFormat.contains("style") ? 1 : 0) ? pack->description
        : QStringLiteral("正文优先使用你指定的格式，其他部分按“%1”排版。").arg(pack->name);
    const QString html = lengthNote + QStringLiteral("<p>%1%2</p>").arg(description.toHtmlEscaped(), why.toHtmlEscaped())
        + markdownToHtml(preview.join(QLatin1Char('\n')), MarkdownTarget::Bubble, &style, bodyFormat);
    m_assistantBall->showRichReply(QStringLiteral("排版：") + pack->name, html, actions);
}

void MainWindow::startTask(const TaskSpec& spec, const TaskInput& input)
{
    m_lastTaskId = spec.id;
    m_lastTaskInput = input;
    if (!m_localAi->runTask(spec, input)) {
        if (spec.output == TaskOutput::Corrections || (spec.output == TaskOutput::TablePlan && checkRequest(input.detail))) {
            m_assistantBall->beginReply(spec.title);
            finishTask(spec.id, {}, false, {});
        } else showLocalAiCard();
    }
    updateAssistantWorking();
}

void MainWindow::finishTask(const QString& id, const QString& text, bool ok, const QString& error)
{
    updateAssistantWorking();
    m_lastTaskAnswer = text;
    QTimer::singleShot(0, this, [this] { adviseIfSlow(); }); // after the result, never before it
    const TaskSpec* spec = findTask(id);
    if (!spec) return;
    using Action = AssistantBall::ReplyAction;
    const auto retry = [this, spec, input = m_lastTaskInput] {
        m_assistantBall->addRequest(QStringLiteral("再来一次"));
        whenLocalAiReady([this, spec, input] { startTask(*spec, input); });
    };
    if (id == QStringLiteral("styleChoice")) {
        // The model's pick among the candidates; anything else (no answer, an id that was not
        // offered) falls back to a draw by the program's weights.
        m_assistantBall->endReply(QString(), true); // the "thinking" bubble goes
        const QString chosen = ok ? QJsonDocument::fromJson(stripThinking(text).trimmed().toUtf8()).object()
                                        .value(QStringLiteral("style")).toString()
                                  : QString();
        const StylePack* pack = nullptr;
        for (const ScoredStyle& candidate : m_styleCandidates)
            if (candidate.pack->id == chosen) pack = candidate.pack;
        if (pack) {
            showDraftStyle(pack, QStringLiteral("（模型从 %1 个候选里挑的）").arg(m_styleCandidates.size()));
        } else {
            showDraftStyle(drawStyle(m_styleCandidates, {}, [] { return QRandomGenerator::global()->generateDouble(); }),
                           QStringLiteral("（按场景和权重挑的）"));
        }
        return;
    }
    const bool rulesOnly = !ok && (spec->output == TaskOutput::Corrections
        || (spec->output == TaskOutput::TablePlan && checkRequest(m_planRequest)));
    if (!ok && !rulesOnly) {
        m_assistantBall->endReply(error, false, {Action{QStringLiteral("重试"), retry}});
        return;
    }
    if (spec->output == TaskOutput::SlideDeck) {
        auto style = namedSlideStyle(m_lastTaskInput.detail);
        if (style.isEmpty()) style = m_documentStyles.value(documentKey(), "fluent-light");
        const auto plan = parseSlideDeckPlan(text, style, m_lastTaskInput.detail + '\n' + m_lastTaskInput.text,
                                             m_lastTaskInput.replaceBlank);
        m_assistantBall->endReply(QString(), true);
        previewPresentation(plan, style);
        return;
    }
    if (spec->output == TaskOutput::Rewrite) {
        const QString result = cleanChinese(cleanRewrite(text));
        if (result.isEmpty()) {
            m_assistantBall->endReply(QStringLiteral("模型没有给出结果。"), false, {Action{QStringLiteral("重试"), retry}});
            return;
        }
        const QString original = m_lastTaskInput.text;
        // A small model sometimes hands the original back. Then there is nothing to replace:
        // try once more, told plainly; after that say so instead of offering a no-op.
        const QString preset = spec->id == QStringLiteral("rework") ? presetForInstruction(m_lastTaskInput.detail) : spec->id;
        if (rewriteUnchanged(original, result, preset)) {
            if (preset == QStringLiteral("correct")) {
                m_assistantBall->endReply(QStringLiteral("没有发现需要改的地方。"), true);
                return;
            }
            if (!m_lastTaskInput.insist) {
                m_assistantBall->endReply(QStringLiteral("这次的结果和原文几乎一样，换个说法再改一次…"), true);
                TaskInput again = m_lastTaskInput;
                again.insist = true;
                whenLocalAiReady([this, spec, again] { startTask(*spec, again); });
                return;
            }
            m_assistantBall->endReply(
                (m_localAi->cloud() ? QStringLiteral("云端模型") : QStringLiteral("本机模型")) + QStringLiteral("返回的文字与原文相同，原文已保留。请指出希望调整的句子或表达方式。"),
                false, {Action{QStringLiteral("重试"), retry}});
            return;
        }
        const int number = m_lastTaskInput.paragraph;
        auto& focus = m_localAi->focus();
        focus.lastParagraph = number;
        focus.documentKey = documentKey();
        focus.lastActionKind = number ? "paragraph" : "selection";
        m_localAi->recordExchange(m_lastTaskInput.detail.isEmpty() ? spec->title : m_lastTaskInput.detail,
            (number ? QString("[第 %1 段改写预览] ").arg(number) : "[" + spec->title + "] ") + result);
        if (m_lastTaskInput.draftRevision) {
            m_draftText = result;
            m_draftTask = id;
            m_draftInput = m_lastTaskInput;
            focus.lastDraftText = result;
            focus.lastActionKind = "draft";
            m_assistantBall->endReply(result, true);
            offerDraftStyle();
            return;
        }
        QList<Action> actions{
            Action{QStringLiteral("替换原文"), [this, result, original, number] {
                QJsonObject arguments{{QStringLiteral("text"), result}, {QStringLiteral("expected"), original}};
                if (number) arguments.insert(QStringLiteral("paragraph"), number);
                runAssistantCommand({QStringLiteral("selection.replace"), arguments, CommandSource::Assistant}, {}, false);
            }},
            Action{QStringLiteral("插到后面"), [this, result] {
                runAssistantCommand({QStringLiteral("text.insert"),
                                     {{QStringLiteral("text"), result}, {QStringLiteral("position"), QStringLiteral("after")}},
                                     CommandSource::Assistant}, {}, false);
            }},
            Action{QStringLiteral("复制"), [result] { QGuiApplication::clipboard()->setText(result); }, false},
            Action{QStringLiteral("重写"), retry}};
        if (number) actions.removeAt(1); // 光标并不在目标段落，不能提供“插到后面”。
        m_assistantBall->endReply(result, true, actions);
        return;
    }
    if (spec->output == TaskOutput::Markdown) {
        QString result = cleanChinese(stripThinking(text).trimmed());
        if (spec->scope == TaskScope::Writing) {
            result = cleanDraft(result, m_lastTaskInput.detail);
            const auto material = m_lastTaskInput.detail + "\n" + m_lastTaskInput.documentExcerpt + "\n"
                + m_localAi->sessionConstraints().join('\n');
            if (material.contains(QRegularExpression("实习|实训|心得|个人总结|未来规划")))
                result = groundedDraft(result, material);
            if (m_lastTaskInput.documentExcerpt.isEmpty() && m_lastTaskInput.detail.contains("心得")
                && (m_lastTaskInput.text.isEmpty() || m_lastTaskInput.insist))
                result = fitReflection(result, draftLength(m_lastTaskInput.detail));
        }
        if (result.isEmpty()) {
            m_assistantBall->endReply(QStringLiteral("模型没有给出结果。"), false, {Action{QStringLiteral("重试"), retry}});
            return;
        }
        if (spec->scope == TaskScope::Writing && m_openedKind != DocumentKind::Text && m_documentOpened) {
            // Not into a spreadsheet or presentation yet: to copy, or written again.
            m_assistantBall->endReply(result, true, {
                Action{QStringLiteral("复制"), [result] { QGuiApplication::clipboard()->setText(result); }, false},
                Action{QStringLiteral("重写"), retry}});
            return;
        }
        if (spec->scope == TaskScope::Writing) {
            // A draft gets a look before it goes in: the program scores the style packs, the
            // model picks among the best, and the card shows the draft in that look.
            if (repeatsDocument(m_lastTaskInput, result)) {
                if (m_lastTaskInput.insist) {
                    m_assistantBall->endReply("生成内容已在正文中，未重复插入。请补充希望展开的要点。", false);
                    return;
                }
                TaskInput next = m_lastTaskInput;
                next.text.clear();
                next.insist = true;
                m_assistantBall->endReply("本次生成与原文重复，正在重新起草。", true);
                startTask(*spec, next);
                return;
            }
            const DraftLength length = draftLength(m_lastTaskInput.detail);
            if (needsDraftExpansion(result, length, m_lastTaskInput.insist)) {
                TaskInput next = m_lastTaskInput;
                next.text = result;
                next.insist = true;
                m_assistantBall->endReply(QStringLiteral("初稿偏短，正在按字数要求补写。"), true);
                startTask(*spec, next);
                return;
            }
            m_localAi->recordExchange(m_lastTaskInput.detail, "[草稿] " + result);
            m_localAi->focus().lastDraftText = draftMarkdown(result);
            m_localAi->focus().lastActionKind = "draft";
            m_localAi->focus().lastParagraph = 0;
            m_localAi->focus().documentKey = documentKey();
            m_assistantBall->endReply(result, true);
            m_draftText = draftMarkdown(result); // the title and section levels set by the program
            m_draftTask = spec->id;
            m_draftInput = m_lastTaskInput;
            offerDraftStyle();
            return;
        }
        m_localAi->recordExchange(spec->title, result);
        QList<Action> actions{
            Action{QStringLiteral("插入文档"), [this, result] {
                runAssistantCommand({QStringLiteral("text.insert"),
                                     {{QStringLiteral("text"), result.left(20000)}, {QStringLiteral("format"), QStringLiteral("markdown")},
                                      {QStringLiteral("position"), QStringLiteral("after")}},
                                     CommandSource::Assistant}, {}, false);
            }},
            Action{QStringLiteral("复制"), [result] { QGuiApplication::clipboard()->setText(result); }, false}};
        if (spec->scope == TaskScope::Writing) actions.append(Action{QStringLiteral("重写"), retry});
        m_assistantBall->endReply(result, true, actions);
        return;
    }
    // Corrections: only fixes that can really be found in the document are offered.
    m_assistantBall->endReply(rulesOnly ? QStringLiteral("本次使用本机规则检查。") : QString(), true);
    if (spec->output == TaskOutput::TablePlan) {
        // A table plan: checked against the table as it was read, then offered change by change.
        // What the program can do itself, it does: the arithmetic (held to, and completed
        // when the person asked for a check), dates in the style asked for, a column clean-up
        // the model began, and the rows, columns and formats the request names.
        const bool check = checkRequest(m_planRequest);
        QList<PlannedEdit> plan = withFormulaFixes(parseTablePlan(text, m_planGrid, m_planTable, m_planRequest), m_planGrid, m_planTable,
                                                   m_planFormulas, check);
        plan = withSameCleanup(plan, m_planGrid, m_planTable, m_planRequest);
        plan = withDateStyle(plan, m_planGrid, m_planTable, m_planRequest);
        plan = withRequestedFormats(plan, m_planGrid, m_planTable, m_planRequest); // formats the program reads itself
        // Only formats asked for: the model's text changes are not what the person wanted.
        if (namesAFormat(m_planRequest) && !asksForTextChanges(m_planRequest))
            plan.erase(std::remove_if(plan.begin(), plan.end(), [](const PlannedEdit& edit) {
                return edit.command.name == QStringLiteral("table.setCell");
            }), plan.end());
        // And only text when no format was named: "检查一下" or "手机号统一写成 11 位" is no
        // reason to make a cell bold (the 1.7B planned that as a "problem").
        if (!namesAFormat(m_planRequest) && asksForTextChanges(m_planRequest) && !vagueStyleRequest(m_planRequest))
            plan.erase(std::remove_if(plan.begin(), plan.end(), [](const PlannedEdit& edit) {
                return edit.command.name.startsWith(QStringLiteral("format."));
            }), plan.end());
        plan = withRequestedScope(plan, m_planGrid, m_planTable, m_planRequest);
        // A check also looks for typos: the cells' words are proofread, the way that works for documents.
        const QString words = check ? tableTexts(m_planGrid) : QString();
        if (!words.isEmpty()) {
            m_pendingPlan = plan;
            startTask(*findTask(QStringLiteral("tableProofread")), {words, QString(), currentDocumentName()});
            return;
        }
        showTablePlan(plan);
        return;
    }
    const auto model = parseCorrections(ok ? text : QString(), m_lastTaskInput.text);
    if (id == QStringLiteral("tableProofread")) {
        showTablePlan(guardTable(m_pendingPlan, model, m_planGrid, m_planTable));
        return;
    }
    const QList<Correction> corrections = mergedCorrections(m_lastTaskInput.text, model);
    m_edits.clear();
    m_editsTitle = spec->title;
    rememberPreview(spec->title, QString("校对得到 %1 项可核对建议").arg(corrections.size()));
    for (const Correction& correction : corrections)
        m_edits.append({QStringLiteral("document.replaceText"),
                        {{QStringLiteral("find"), correction.original}, {QStringLiteral("replace"), correction.corrected}},
                        CommandSource::Assistant});
    m_correctionState = QList<int>(m_edits.size(), 0);
    if (m_edits.isEmpty()) {
        m_assistantBall->showCard(spec->title, rulesOnly ? QStringLiteral("本机规则未发现明显错字或标点问题。") : QStringLiteral("没有发现明显的错别字、标点错误或语病。"), {}, true);
        return;
    }
    QList<AssistantBall::CorrectionItem> items;
    for (const Correction& correction : corrections)
        items.append({correction.original, correction.corrected, correction.reason});
    m_assistantBall->showCorrections(spec->title, items);
}

} // namespace openoffice
