// The assistant in the window: running its commands, the connection of its signals, models and MCP.
#include "main_window.h"
#include "main_window_helpers.h"

#include "core/file_io.h"
#include "ui/mcp_server.h"
#include "assistant/local_assistant.h"
#include "assistant/assistant_coordinator.h"
#include "assistant/markdown_html.h"
#include "assistant/model_catalog.h"
#include "assistant/style_profile.h"
#include "engine/office_engine.h"
#include "ui/ai_settings_dialog.h"
#include "ui/assistant_ball.h"
#include "ui/home_widgets.h"
#include "ui/theme_tokens.h"

#include <QAction>
#include <QCheckBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QLayout>
#include <QMap>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTimer>
#include <QUrl>
#include <QVariantAnimation>

namespace openoffice {

void MainWindow::openAssistantFromEditor()
{
    logEditorRequest({{QStringLiteral("event"), QStringLiteral("assistant.fromEditor")}});
    if (!m_documentOpened || !m_assistantBall || m_slideshow) return;
    m_assistantAction->setChecked(true); // a hidden ball comes back (toggled)
    updateAssistantVisibility();
    const bool wasOpen = m_assistantBall->expanded() || m_assistantBall->docked();
    m_assistantBall->expand(); // a closed floating ball reports opened, which refreshes its actions
    if (wasOpen) {
        if (m_localAi->state() == LocalAiState::Unknown) m_localAi->refresh();
        refreshQuickActions();
    }
}

void MainWindow::readForAssistant(const QString& name, CommandDone done, const QJsonObject& arguments)
{
    runAssistantCommand({name, arguments, CommandSource::Assistant}, std::move(done), true);
}

void MainWindow::handleEditorCommandFinished(quint64 requestId, const EngineResult& result, const QJsonObject& value)
{
    if (!m_assistantEditorRequest || requestId != m_assistantEditorRequest) return;
    m_assistantEditorRequest = 0;
    const CommandDone done = std::move(m_assistantDone);
    m_assistantDone = {};
    const bool quiet = m_assistantQuiet;
    m_assistantQuiet = false;
    const AssistantCommand command = m_assistantCommand;
    CommandOutcome outcome{result.ok, result.code, result.message, value};
    if (result.ok && command.name == "editor.runApi")
        outcome.value["summary"] = command.arguments["summary"];
    const bool replaced = m_replacingDocument;
    m_replacingDocument = false;
    // A table written into the document is read back and compared with what was meant, so a
    // broken one is reported (to the person and the model) instead of "written".
    const QString text = command.arguments.value(QStringLiteral("text")).toString();
    const QString format = command.arguments.value(QStringLiteral("format")).toString();
    const bool markdown = format == QStringLiteral("markdown") || (format.isEmpty() && command.source == CommandSource::Assistant && looksLikeMarkdown(text));
    const QList<QList<QStringList>> tables = command.name == QStringLiteral("text.insert") && result.ok && markdown
        ? markdownTables(text) : QList<QList<QStringList>>();
    if (!tables.isEmpty()) {
        readForAssistant(QStringLiteral("document.outline"), [this, command, outcome, done, quiet, tables, replaced](const CommandOutcome& outline) {
            CommandOutcome checked = outcome;
            const QString problems = outline.ok ? insertedTableProblems(tables, outline.value.value(QStringLiteral("blocks")).toArray())
                                                : QString();
            if (!problems.isEmpty()) {
                checked.ok = false;
                checked.code = QStringLiteral("table_mismatch");
                checked.message += QStringLiteral(" 但插入后核对发现：%1。可以撤销后再试。").arg(problems);
            } else if (outline.ok) {
                checked.message += QStringLiteral(" 插入后核对：表格的行数、列数和表头都对。");
            }
            if (checked.ok) rememberEdit(command, replaced);
            finishAssistantCommand(command, checked, done, quiet);
        });
        return;
    }
    if (outcome.ok && command.name == "document.applyStyle")
        m_documentStyles.insert(documentKey(), command.arguments["style"].toString());
    if (outcome.ok) rememberEdit(command, replaced, outcome.value);
    finishAssistantCommand(command, outcome, done, quiet);
}

void MainWindow::rememberEdit(const AssistantCommand& command, bool replaceAll, const QJsonObject& value)
{
    if (command.name == "cells.conditionalFormat") m_sheetRulesChanged = true;
    const auto* spec = findCommand(command.name);
    if (!spec || !spec->changesDocument || m_conversation.messages.isEmpty()
        || (command.source == CommandSource::External && command.name != "edit.undo" && command.name != "editor.runApi")) return;
    auto& focus = m_localAi->focus();
    focus.documentKey = documentKey();
    focus.lastActionKind = command.name;
    const auto text = command.arguments["text"].toString();
    QString fact = describeCommand(command);
    if (command.name == "editor.runApi") {
        fact = QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact));
    } else if (command.name == "text.insert") {
        focus.lastParagraph = 0;
        focus.lastDraftText = text;
        focus.lastActionKind = replaceAll ? "replaceDocument" : "insert";
        fact = (replaceAll ? "替换全文：" : "插入文档：") + text;
    } else if (command.name == "selection.replace") {
        focus.lastParagraph = command.arguments["paragraph"].toInt();
        focus.lastActionKind = focus.lastParagraph ? "paragraph" : "selection";
        fact = (focus.lastParagraph ? QString("将第 %1 段替换为：").arg(focus.lastParagraph) : QString("替换选区：")) + text;
    } else if (command.name == "edit.undo") fact = "已撤销上一步";
    if (command.arguments.contains("table")) focus.lastTable = command.arguments["table"].toInt();
    m_localAi->recordAction(replaceAll ? QString("替换全文") : spec->title, fact);
    saveConversation();
}

void MainWindow::rememberPreview(const QString& kind, const QString& fact)
{
    QString request = kind;
    for (auto it = m_conversation.messages.crbegin(); it != m_conversation.messages.crend(); ++it)
        if (it->role == "user") { request = it->text; break; }
    m_localAi->recordExchange(request, "[" + kind + "] " + fact);
    saveConversation();
}

void MainWindow::setAssistantJournalPath(const QString& path)
{
    m_assistantJournalPath = path;
    rotateLog(path);
}

void MainWindow::finishAssistantCommand(const AssistantCommand& command, const CommandOutcome& outcome,
                                        const CommandDone& done, bool quiet)
{
    // A refused overlapping command must not end the one still running.
    updateAssistantWorking();
    if (!m_assistantJournalPath.isEmpty()) {
        QFile journal(m_assistantJournalPath);
        if (journal.open(QIODevice::WriteOnly | QIODevice::Append)) {
            const QJsonObject entry{
                {QStringLiteral("time"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
                {QStringLiteral("source"), sourceName(command.source)},
                {QStringLiteral("command"), command.name},
                {QStringLiteral("ok"), outcome.ok},
                {QStringLiteral("code"), outcome.code},
            };
            journal.write(QJsonDocument(entry).toJson(QJsonDocument::Compact) + '\n');
        }
    }
    if (!quiet) m_assistantBall->showOutcome(command, outcome);
    if (done) done(outcome);
    if (!m_assistantQueue.isEmpty() && !m_assistantEditorRequest && !m_assistantHostRequest)
        QTimer::singleShot(0, this, m_assistantQueue.takeFirst());
}

QString MainWindow::waitHint() const
{
    if (m_localAi->slowModel())
        return m_localAi->model() + QStringLiteral(" 在这台电脑上比较慢。等不及可以点右下角的 ■ 停止；"
                                                   "点“本地 AI”可以看看怎么换成更快的模型。");
    return QStringLiteral("第一次使用要先把模型读进内存，可能要等十几秒到一分钟。等不及可以点 ■ 停止。");
}

void MainWindow::adviseIfSlow()
{
    // Once per session, after an answer: say plainly why it was slow and what helps.
    if (m_speedAdviceShown || !m_localAi->slowModel()) return;
    const QString advice = m_localAi->speedAdvice();
    if (advice.isEmpty()) return;
    m_speedAdviceShown = true;
    QList<AssistantBall::CardAction> actions;
    const CatalogModel* recommended = m_localAi->builtin() ? findCatalogModel(m_localAi->recommendedName()) : nullptr;
    const bool canDownloadRecommendation = !m_localAi->builtin() || !recommended || !recommended->repo.isEmpty();
    if (!m_localAi->recommendationInstalled() && m_localAi->recommendedName() != m_localAi->model()
        && canDownloadRecommendation) {
        actions.append({QStringLiteral("下载 ") + m_localAi->recommendedName(), [this] { m_localAi->downloadRecommended(); }});
    } else if (m_localAi->recommendationInstalled()) {
        const QString better = m_localAi->recommendedName();
        actions.append({QStringLiteral("改用 ") + better, [this, better] {
            m_localAi->setModel(better);
            showLocalAiCard();
        }});
    }
    m_assistantBall->showCard(QStringLiteral("回答有点慢？"), advice, actions, false);
}

bool MainWindow::assistantBusy() const
{
    if (m_assistantEditorRequest || m_assistantHostRequest || !m_assistantQueue.isEmpty() || m_whenReady) return true;
    if (!m_localAi) return false;
    const LocalAiState state = m_localAi->state();
    return state == LocalAiState::Checking || state == LocalAiState::Thinking;
}

void MainWindow::updateAssistantWorking()
{
    const bool thinking = m_localAi && m_localAi->state() == LocalAiState::Thinking;
    m_assistantBall->setWorking(m_assistantEditorRequest || m_assistantHostRequest || (thinking && !m_localAi->awaitingTools()));
    m_assistantBall->setStoppable(thinking);
}

QString MainWindow::documentContext() const
{
    if (!m_documentOpened) return QStringLiteral("没有打开的文档");
    const bool modified = m_documentModified || (m_engine && m_engine->documentModified());
    const QString name = !m_openedPath.isEmpty() ? QFileInfo(m_openedPath).fileName()
        : !m_untitledTitle.isEmpty() ? m_untitledTitle : QStringLiteral("未命名.") + extensionFor(m_openedKind);
    return name + QStringLiteral("（") + kindName(m_openedKind)
        + (modified ? QStringLiteral("，有未保存的修改）") : QStringLiteral("）"));
}

QString MainWindow::currentDocumentName() const
{
    if (!m_documentOpened) return {};
    return !m_openedPath.isEmpty() ? QFileInfo(m_openedPath).fileName()
        : !m_untitledTitle.isEmpty() ? m_untitledTitle : QStringLiteral("未命名.") + extensionFor(m_openedKind);
}

void MainWindow::whenLocalAiReady(std::function<void()> action, bool allowRules)
{
    switch (m_localAi->state()) {
    case LocalAiState::Ready:
        action();
        return;
    case LocalAiState::Unknown:
    case LocalAiState::Checking:
        m_allowRules = allowRules;
        m_whenReady = std::move(action); // done as soon as detection finishes
        if (m_localAi->state() == LocalAiState::Unknown) m_localAi->refresh();
        return;
    case LocalAiState::Thinking:
        m_assistantBall->showCard(QStringLiteral("请稍等"), m_localAi->replyName() + QStringLiteral(" 还在处理上一个请求。"), {}, false);
        return;
    default:
        if (allowRules) action();
        else showLocalAiCard();
    }
}

void MainWindow::refreshQuickActions()
{
    if (!m_documentOpened || m_openedKind != DocumentKind::Text || m_localAi->state() != LocalAiState::Ready
        || m_assistantEditorRequest || m_assistantHostRequest) {
        showQuickActionsFor({});
        return;
    }
    readForAssistant(QStringLiteral("selection.getText"), [this](const CommandOutcome& outcome) {
        showQuickActionsFor(outcome.ok ? outcome.value.value(QStringLiteral("text")).toString() : QString());
    });
}

void MainWindow::showQuickActionsFor(const QString& selection)
{
    if (!m_documentOpened) {
        m_assistantBall->setWelcomeExamples({"帮我起草一份工作总结", "新建一个电子表格", "新建一份演示文稿"});
        m_assistantBall->setQuickActions({}, {{"draft", "起草"}});
    } else if (m_openedKind == DocumentKind::Spreadsheet) {
        m_assistantBall->setWelcomeExamples({"帮我建个部门预算执行表，带自动汇总",
            "把这个表美化一下，高管看板风，再加个柱状图", "把金额高于 10 万的标红，冻结首行并降序排"});
        m_assistantBall->setQuickActions({}, {{"sheetBeautify", "美化表格"}, {"sheetSummary", "一键汇总"}, {"sheetChart", "生成图表"}});
    } else if (m_openedKind == DocumentKind::Presentation) {
        m_assistantBall->setWelcomeExamples({"帮我做个 6 页产品发布汇报，深色科技风",
            "这套 PPT 太素了，帮我一键美化成咨询风", "在最后加一页四阶段推进路线图"});
        m_assistantBall->setQuickActions({}, {{"slideDeckPrompt", "生成演示"}, {"slideBeautify", "美化风格"}, {"slideAddPrompt", "加一页"}});
    } else {
        m_assistantBall->setWelcomeExamples({"帮我写一份季度复盘报告，专业稳重一点",
            "把这篇文档排得像正式公文，加目录和页码", "把表格做成学术三线表，全文查一下错字"});
        const QString trimmed = selection.trimmed();
        if (trimmed.isEmpty())
            m_assistantBall->setQuickActions({}, {{"draft", "起草"}, {"beautify", "美化排版"}, {"proofread", "全文校对"}});
        else
            m_assistantBall->setQuickActions(QString("已选 %1 字").arg(trimmed.size()),
                {{"polish", "润色"}, {"fix", "纠错"}, {"translate", "翻译"}});
    }
}

void MainWindow::updateModelList()
{
    QString label = m_localAi->model();
    if (m_localAi->builtin())
        if (const CatalogModel* model = findCatalogModel(label)) label = model->title;
    m_assistantBall->setModelChoices(m_localAi->modelChoices(), label,
                                     m_localAi->cloud() ? QStringLiteral("云端模型，来自 ") + m_localAi->cloudServiceName() : QStringLiteral("本机模型"));
}

void MainWindow::switchModel(const QString& key)
{
    using Action = AssistantBall::CardAction;
    if (key == m_localAi->currentModelKey()) return;
    // Only an answer in progress stands in the way (a quick read of the selection does not).
    if (m_localAi->state() == LocalAiState::Thinking) {
        m_assistantBall->showCard(QStringLiteral("请稍等"), QStringLiteral("助手还在处理上一个请求，做完再换模型。"), {}, false);
        return;
    }
    if (key.startsWith(QStringLiteral("cloud:"))) {
        const QString id = key.mid(6).section(QLatin1Char('/'), 0, 0);
        const std::optional<CloudProvider> provider = findCloudProvider(id);
        if (!provider) return;
        if (!cloudConfirmed(id)) {
            // Once per service: what goes where, before anything is sent.
            m_assistantBall->showCard(QStringLiteral("切换到云端模型？"),
                QStringLiteral("切换到 %1（%2）以后，你的提问、选中的文字和相关的文档内容会通过网络发给 %2 处理。"
                               "要只在这台电脑上处理，就继续用本机模型。").arg(key.section(QLatin1Char('/'), 1), provider->name),
                {Action{QStringLiteral("切换"), [this, key, id] {
                     setCloudConfirmed(id);
                     applyModelSwitch(key);
                 }},
                 Action{QStringLiteral("取消"), [] {}}}, true);
            return;
        }
    }
    applyModelSwitch(key);
}

void MainWindow::applyModelSwitch(const QString& key)
{
    if (!m_localAi->chooseModel(key)) {
        m_assistantBall->showCard(QStringLiteral("没有切换"), QStringLiteral("现在不能换模型，请稍后再试。"), {}, false);
        return;
    }
    QString text = m_localAi->cloud()
        ? QStringLiteral("现在用 %1（云端，%2）。提问和相关的文档内容会发给 %2。").arg(m_localAi->model(), m_localAi->cloudServiceName())
        : QStringLiteral("现在用 %1（%2）。").arg(m_localAi->model(), m_localAi->builtin() ? QStringLiteral("本机") : QStringLiteral("本机 Ollama"));
    m_assistantBall->showCard(QStringLiteral("已切换模型"), text, {}, true);
}

void MainWindow::configureMcp(const QString& profile, int port, bool test)
{
    if(!test && QGuiApplication::platformName()!="offscreen" && !qEnvironmentVariableIsSet("OPEN_OFFICE_DISABLE_RECOVERY")) {
        auto* recoveryTimer=new QTimer(this);recoveryTimer->setObjectName("recoveryTimer");recoveryTimer->setInterval(120000);
        connect(recoveryTimer,&QTimer::timeout,this,[this]{if(m_documentOpened&&!documentBusy()&&m_engine&&(m_documentModified||m_engine->documentModified()))m_engine->flushRecovery();});recoveryTimer->start();
    }
    m_recoveryBanner->hide();
    m_recoveryDrafts.clear();
    if (!qEnvironmentVariableIsSet("OPEN_OFFICE_DISABLE_RECOVERY")
        && (test ? qgetenv("OPEN_OFFICE_TEST_SHOW_RECOVERY") == "1" : QGuiApplication::platformName() != "offscreen")) {
        const QDir recover(recoveryFolder(profile));
        QMap<QDateTime, QStringList> drafts;
        for (const auto& dir : recover.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
            const QFileInfo changes(dir.filePath() + "/changes/changes0.json");
            if (changes.isFile() && QFileInfo(dir.filePath() + "/Editor.bin").isFile()
                && QFileInfo(dir.filePath() + "/asc_name.info").isFile())
                drafts[changes.lastModified()].append(dir.filePath());
        }
        for (const auto& paths : std::as_const(drafts)) m_recoveryDrafts = paths + m_recoveryDrafts;
        if (!drafts.isEmpty()) {
            updateRecoveryBanner();
            if (!test) QTimer::singleShot(0, this, [this] {
                m_assistantAction->setChecked(true);
                updateAssistantVisibility();
                m_assistantBall->showCard("发现未正常关闭的草稿", "检测到本机恢复记录，可恢复上次未保存的内容。",
                    {{"恢复草稿", [this] { restoreLatestDraft(); }}, {"稍后处理", [] {}}}, true);
            });
        }
    }
    m_endpoint = QDir(profile).filePath("mcp-endpoint.json");
    m_mcpPort = port;
    m_mcpTest = test && port >= 0;
    setMcpEnabled(port >= 0 || aiSettings().value("external/localCliMcpEnabled",false).toBool());
}

bool MainWindow::setMcpEnabled(bool enabled)
{
    if (!enabled && m_mcpPort < 0) {
        delete m_mcp;
        m_mcp = nullptr;
    } else if (!m_mcp && !m_endpoint.isEmpty()) {
        auto* server = new McpServer(this,m_mcpTest,this);
        QString error;
        if (!server->listen(quint16(qMax(0,m_mcpPort)),&error) || !server->writeEndpoint(m_endpoint,&error)) {
            delete server;
            showFeedback("无法开启本机连接 "+error,true);
            return false;
        }
        m_mcp = server;
    }
    return true;
}

AiSettingsDialog* MainWindow::openAiSettings()
{
    if (!m_aiSettings) {
        m_aiSettings = new AiSettingsDialog(m_localAi, this);
        m_aiSettings->setAttribute(Qt::WA_DeleteOnClose);
        connect(m_aiSettings, &AiSettingsDialog::localConnectionChanged, this, [this](bool enabled) {
            if (setMcpEnabled(enabled)) aiSettings().setValue("external/localCliMcpEnabled", enabled);
            else {
                auto* box = m_aiSettings->findChild<QCheckBox*>("settingsLocalCli");
                const QSignalBlocker blocker(box);
                box->setChecked(false);
            }
        });
        connect(m_aiSettings, &AiSettingsDialog::relocateRequested, this, &MainWindow::relocateApplication);
        connect(m_aiSettings, &AiSettingsDialog::reducedMotionChanged, m_assistantBall, &AssistantBall::refreshMotion);
        connect(m_aiSettings, &AiSettingsDialog::reducedMotionChanged, this, &MainWindow::applyWritingFeel);
        connect(m_aiSettings, &AiSettingsDialog::writingFeelChanged, this, &MainWindow::applyWritingFeel);
        connect(m_aiSettings, &AiSettingsDialog::darkRequested, this, [this](bool dark) {
            if (m_themeAction->isChecked() != dark) m_themeAction->trigger();
        });
    }
    m_aiSettings->setDark(m_darkTheme);
    m_aiSettings->show();
    m_aiSettings->raise();
    m_aiSettings->activateWindow();
    return m_aiSettings;
}

void MainWindow::showLocalAiCard()
{
    using Action = AssistantBall::CardAction;
    const auto recheck = Action{QStringLiteral("重新检测"), [this] {
        m_cardOnNextState = true;
        m_localAi->refresh();
    }};
    const auto settings = Action{QStringLiteral("打开设置"), [this] { openAiSettings(); }};
    if (m_localAi->cloud()) {
        if (m_localAi->state() == LocalAiState::Thinking) {
            m_assistantBall->showCard(QStringLiteral("请稍等"), QStringLiteral("云端模型还在处理上一个请求。"), {}, true);
            return;
        }
        if (m_localAi->state() != LocalAiState::Ready) {
            m_assistantBall->showCard(m_localAi->replyName(),
                QStringLiteral("这个云端模型的设置不完整或已被删除。可以在设置里修改，或在模型列表里换一个模型。"), {settings}, false);
            return;
        }
        m_assistantBall->showCard(m_localAi->replyName(),
            QStringLiteral("正在使用 %1（%2）。你的提问、选中的文字和相关的文档内容会发给 %2。要只在本机处理，在模型列表里换成本机模型。")
                .arg(m_localAi->model(), m_localAi->cloudServiceName()), {settings}, true);
        return;
    }
    if (m_localAi->builtin()) {
        switch (m_localAi->state()) {
        case LocalAiState::NotInstalled:
            m_assistantBall->showCard(QStringLiteral("找不到内置 AI 引擎"),
                QStringLiteral("程序目录里没有 ai-engine 文件夹，可能安装不完整。可以重新安装 Open Office；"
                               "也可以在设置的“高级”里改用本机的 Ollama。"), {settings}, false);
            return;
        case LocalAiState::NoModel: {
            const CatalogModel& model = recommendedCatalogModel(m_localAi->memory(), m_localAi->videoMemory());
            const QString memory = QString::number(m_localAi->memory() / double(1LL << 30), 'f', 0);
            const QString hardware = m_localAi->videoMemory() > 0
                ? QStringLiteral("显卡（%1 GB 显存）和内存（%2 GB）")
                      .arg(QString::number(m_localAi->videoMemory() / double(1LL << 30), 'f', 0), memory)
                : QStringLiteral("内存（%1 GB，没有可用的独立显卡）").arg(memory);
            if (model.repo.isEmpty()) {
                m_assistantBall->showCard(QStringLiteral("导入一个本地模型"),
                    QStringLiteral("本地 AI 需要一个模型文件。请将 %1 放入模型文件夹 %2，软件会自动识别。")
                        .arg(model.file, QDir::toNativeSeparators(modelFolder())),
                    {settings}, false);
            } else {
                m_assistantBall->showCard(QStringLiteral("下载一个本地模型"),
                    QStringLiteral("本地 AI 需要一个模型文件，只下载一次，之后不联网也能用。按这台电脑的%1，推荐 %2（约 %3 GB，"
                                   "来自魔搭 ModelScope），会放在软件文件夹里（%4）。也可以在设置里选别的模型，或把整个软件迁移到别的盘。")
                        .arg(hardware, model.title, QString::number(model.gigabytes, 'f', 1),
                             QDir::toNativeSeparators(modelFolder())),
                    {Action{QStringLiteral("下载 ") + model.title, [this] { m_localAi->downloadRecommended(); }}, settings}, false);
            }
            return;
        }
        case LocalAiState::Ready: {
            QString text = QStringLiteral("正在使用 %1（内置引擎，%2）。对话和文档内容只在这台电脑上处理。")
                               .arg(m_localAi->model(), m_localAi->engineText());
            QList<Action> actions{settings};
            const QString advice = m_localAi->speedAdvice();
            if (!advice.isEmpty()) {
                text += QLatin1Char('\n') + advice;
                const CatalogModel* recommended = findCatalogModel(m_localAi->recommendedName());
                if (!m_localAi->recommendationInstalled() && m_localAi->recommendedName() != m_localAi->model()
                    && (!recommended || !recommended->repo.isEmpty()))
                    actions.prepend(Action{QStringLiteral("下载 ") + m_localAi->recommendedName(),
                                           [this] { m_localAi->downloadRecommended(); }});
            }
            m_assistantBall->showCard(QStringLiteral("本地 AI 已就绪"), text, actions, advice.isEmpty());
            return;
        }
        case LocalAiState::Downloading:
            m_assistantBall->showCard(QStringLiteral("正在下载模型"), m_localAi->statusText(), {settings}, true);
            return;
        case LocalAiState::Thinking:
            m_assistantBall->showCard(QStringLiteral("请稍等"), m_localAi->replyName() + QStringLiteral(" 还在处理上一个请求。"), {}, true);
            return;
        default:
            m_cardOnNextState = true;
            m_localAi->refresh();
            return;
        }
    }
    switch (m_localAi->state()) {
    case LocalAiState::NotInstalled:
        m_assistantBall->showCard(QStringLiteral("安装本地 AI 引擎"),
            QStringLiteral("AI 助手使用免费软件 Ollama 在这台电脑上运行，对话和文档内容不会离开这台电脑。\n"
                           "1. 点“打开下载页”，下载并安装 Ollama。\n2. 装好后回到这里，点“重新检测”。"),
            {Action{QStringLiteral("打开下载页"), [] {
                 QDesktopServices::openUrl(QUrl(QStringLiteral("https://ollama.com/download/windows")));
             }}, recheck}, false);
        return;
    case LocalAiState::NotRunning:
        m_assistantBall->showCard(QStringLiteral("启动本地 AI 引擎"),
            QStringLiteral("Ollama 已经装好，但现在没有运行。点“启动 Ollama”，稍等几秒就能用。"),
            {Action{QStringLiteral("启动 Ollama"), [this] {
                 if (!m_localAi->launchOllama()) {
                     m_assistantBall->showCard(QStringLiteral("没能启动 Ollama"),
                         QStringLiteral("请从开始菜单打开 Ollama，然后点“重新检测”。"), {}, false);
                     return;
                 }
                 m_cardOnNextState = true;
                 QTimer::singleShot(4000, m_localAi, [this] { m_localAi->refresh(); });
             }}, recheck}, false);
        return;
    case LocalAiState::NoModel: {
        const ModelRecommendation model = m_localAi->recommendation(); // Ollama's own model names
        const QString memory = QString::number(m_localAi->memory() / double(1LL << 30), 'f', 0);
        const QString hardware = m_localAi->videoMemory() > 0
            ? QStringLiteral("显卡（%1 GB 显存）和内存（%2 GB）")
                  .arg(QString::number(m_localAi->videoMemory() / double(1LL << 30), 'f', 0), memory)
            : QStringLiteral("内存（%1 GB，没有可用的独立显卡）").arg(memory);
        m_assistantBall->showCard(QStringLiteral("下载一个本地模型"),
            QStringLiteral("还需要一个本地模型，只需下载一次，之后不联网也能用。按这台电脑的%1，推荐 %2，"
                           "大约 %3 GB，来自 Ollama 官方模型库。")
                .arg(hardware, model.name, QString::number(model.approximateGigabytes, 'f', 1)),
            {Action{QStringLiteral("下载 ") + model.name, [this] { m_localAi->downloadRecommended(); }}, recheck}, false);
        return;
    }
    case LocalAiState::Ready: {
        QString text = QStringLiteral("正在使用 %1。对话和文档内容只在这台电脑上处理。").arg(m_localAi->model());
        QList<Action> actions;
        for (const LocalModel& model : m_localAi->models()) {
            if (model.name == m_localAi->model()) {
                if (!model.tools) text += QStringLiteral("\n注意：这个模型不能操作文档，只能聊天。");
                continue;
            }
            if (actions.size() < 3) {
                const QString name = model.name;
                actions.append(Action{QStringLiteral("改用 ") + name, [this, name] {
                    m_localAi->setModel(name);
                    showLocalAiCard();
                }});
            }
        }
        if (!actions.isEmpty()) text += QStringLiteral("\n也可以改用本机已有的其他模型：");
        const QString advice = m_localAi->speedAdvice();
        if (!advice.isEmpty()) {
            text += QLatin1Char('\n') + advice;
            if (!m_localAi->recommendationInstalled() && m_localAi->recommendedName() != m_localAi->model())
                actions.prepend(Action{QStringLiteral("下载 ") + m_localAi->recommendedName(),
                                       [this] { m_localAi->downloadRecommended(); }});
        }
        m_assistantBall->showCard(QStringLiteral("本地 AI 已就绪"), text, actions, advice.isEmpty());
        return;
    }
    case LocalAiState::Downloading:
        m_assistantBall->showCard(QStringLiteral("正在下载模型"), m_localAi->statusText(), {}, true);
        return;
    case LocalAiState::Thinking:
        m_assistantBall->showCard(QStringLiteral("请稍等"), m_localAi->replyName() + QStringLiteral(" 还在回答上一个问题。"), {}, true);
        return;
    default:
        m_cardOnNextState = true;
        m_localAi->refresh();
    }
}

void MainWindow::connectAssistant()
{
    AssistantHost host;
    host.documentKey = [this] { return documentKey(); };
    host.conversationId = [this] { return m_conversation.id; };
    host.documentContext = [this] { return documentContext(); };
    host.documentName = [this] { return currentDocumentName(); };
    host.styleId = [this] { return documentStyleId(); };
    host.previousDraft = [this] { return previousDraft(); };
    host.execute = [this](const AssistantCommand& cmd, CommandDone done, bool quiet) {
        runAssistantCommand(cmd, std::move(done), quiet);
    };
    host.whenReady = [this](std::function<void()> action, bool rules) { whenLocalAiReady(std::move(action), rules); };
    host.card = [this](const QString& title, const QString& body, const AssistantHost::Actions& actions, bool ok, bool rich) {
        if (rich) m_assistantBall->showRichCard(title, body, actions, ok);
        else m_assistantBall->showCard(title, body, actions, ok);
    };
    host.addRequest = [this](const QString& text) { m_assistantBall->addRequest(text); };
    host.reply = [this](const QString& title, const QString& text) {
        m_assistantBall->beginReply(title);
        m_assistantBall->endReply(text, true);
    };
    host.draftMenu = [this](const QString& id) { showDraftMenu(id); };
    host.changeDraftStyle = [this](const QString& text) { changeDraftStyle(text); };
    host.settings = [this] { openAiSettings(); };
    host.showModel = [this] { showLocalAiCard(); };
    host.updateWorking = [this] { updateAssistantWorking(); };
    host.resetActions = [this] { showQuickActionsFor({}); };
    host.startTask = [this](const auto& spec, const auto& input) { startTask(spec, input); };
    host.placeDraft = [this](const auto& key, const auto& text, bool replace) { placeDraft(key, text, replace); };
    host.diagnosis = [this](const auto& request, const auto& text, const auto& outline, bool truncated) {
        offerDiagnosis(request, text, outline, truncated);
    };
    host.confirmDraft = [this](const auto& text, const auto& genre) { confirmDraft(text, genre); };
    host.documentStyle = [this](const auto& read, const auto& text) { offerDocumentStyle(read, text); };
    host.presentationStyle = [this](const auto& read, const auto& text) { offerPresentationStyle(read, text); };
    host.sheetStyle = [this](const auto& read, const auto& text) { return offerSheetStyle(read, text); };
    host.defaultStyle = [this](const auto& outline, int table, bool all) { offerDefaultStyle(outline, table, all); };
    host.previewPresentation = [this](const auto& plan, const auto& style) { previewPresentation(plan, style); };
    host.plan = [this](const auto& title, const auto& empty, const auto& plan, const auto& intro) {
        showPlan(title, empty, plan, intro);
    };
    host.planTable = [this](const auto& text, int table) { planTableChanges(text, table); };
    m_coordinator = new AssistantCoordinator(m_localAi, std::move(host), this);
    connect(m_assistantBall, &AssistantBall::freeTextSubmitted, this, [this](const QString& text) { m_coordinator->askLocalAi(text); });
    connect(m_assistantBall, &AssistantBall::quickActionTriggered, this, [this](const QString& id) { m_coordinator->runQuickAction(id); });
}

void MainWindow::updateAssistantVisibility()
{
    if (!m_assistantBall) return;
    const bool show = isVisible() && !isMinimized() && m_assistantAction->isChecked() && m_documentOpened
        && m_workspace->currentWidget() == m_editorPage && !m_slideshow;
    if (m_dockWidth->state() != QAbstractAnimation::Running || !show) {
        if (!show) m_dockWidth->stop();
        m_dockSpace->setFixedWidth(m_assistantBall->docked() ? 400 : 0);
        m_dockSpace->setVisible(show && m_assistantBall->docked());
    }
    if (show != m_assistantBall->isVisible()) {
        // Docked, it covers the strip only once the layout has made room for it.
        if (show && m_assistantBall->docked()) QTimer::singleShot(0, this, [this] { m_assistantBall->setBallVisible(true); });
        else m_assistantBall->setBallVisible(show);
    }
}

void MainWindow::setAssistantDocked(bool docked)
{
    aiSettings().setValue(QStringLiteral("ui/assistantDocked"), docked);
    m_dockWidth->stop();
    const bool show = m_assistantBall->isVisible();
    const int start = m_dockSpace->isVisible() ? m_dockSpace->width() : 0;
    const int target = docked ? 400 : 0;
    m_assistantBall->setArea(docked ? m_dockSpace : m_editorPage);
    m_assistantBall->setDocked(docked);
    if (show && !motionDisabled() && start != target) {
        m_dockSpace->setFixedWidth(start);
        m_dockSpace->show();
        m_dockWidth->setStartValue(start);
        m_dockWidth->setEndValue(target);
        m_dockWidth->start();
    } else {
        m_dockSpace->setFixedWidth(target);
        m_dockSpace->setVisible(docked && show);
        m_dockSpace->parentWidget()->layout()->activate();
        m_assistantBall->followAnchor();
    }
    if (docked && show) m_assistantBall->expand();
}

} // namespace openoffice
