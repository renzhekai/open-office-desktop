#include "assistant/assistant_coordinator.h"
#include "assistant/document_style.h"
#include "assistant/markdown_html.h"

#include <QJsonDocument>
#include <QRegularExpression>
#include <algorithm>
#include <utility>

namespace openoffice {

AssistantCoordinator::AssistantCoordinator(LocalAssistant* assistant, AssistantHost host, QObject* parent)
    : QObject(parent), m_localAi(assistant), m_host(std::move(host))
{
    connect(assistant, &LocalAssistant::commandProposed, this, &AssistantCoordinator::handleProposedCommand);
    connect(assistant, &LocalAssistant::commandsProposed, this, &AssistantCoordinator::handleProposedCommands);
    connect(assistant, &LocalAssistant::stateChanged, this, [this] {
        if (m_localAi->state() != LocalAiState::Thinking) {
            const bool shouldCheck = m_beautifyTurn && m_beautifyAppliedWrites > 0
                && m_beautifyHeadingsBefore >= 0 && m_localAi->documentKind() == QStringLiteral("text");
            const int appliedWrites = m_beautifyAppliedWrites;
            const QString key = m_document;
            const QString conv = m_conversation;
            const int beforeHeadings = m_beautifyHeadingsBefore;
            const QStringList beforeIds = m_beautifyHeadingIdsBefore;
            const int beforePages = m_beautifyPagesBefore;
            m_bound = false;
            m_justCreatedDocument = false;
            m_beautifyTurn = false;
            m_beautifyAppliedWrites = 0;
            m_beautifyHeadingsBefore = -1;
            m_beautifyPagesBefore = 0;
            m_beautifyHeadingIdsBefore.clear();
            m_steps.clear();
            ++m_choice;
            if (shouldCheck)
                checkBeautifyResult(key, conv, appliedWrites, beforeHeadings, beforeIds, beforePages);
        }
    });
}

void AssistantCoordinator::readForAssistant(const QString& name, Done done, const QJsonObject& args)
{
    m_host.execute({name, args, CommandSource::Assistant},
        [this, key = documentKey(), id = m_host.conversationId(), done = std::move(done)](const CommandOutcome& result) {
            if (documentKey() == key && m_host.conversationId() == id) done(result);
        }, true);
}

void AssistantCoordinator::showCard(const QString& title, const QString& text, const Actions& actions, bool ok)
{
    m_host.card(title, text, actions, ok, false);
}

bool AssistantCoordinator::hasAiModel() const
{
    const auto state = m_localAi->state();
    if (m_localAi->cloud() || state == LocalAiState::Ready || state == LocalAiState::Unknown
        || state == LocalAiState::Checking || state == LocalAiState::Thinking) return true;
    if (!m_localAi->model().isEmpty() || !m_localAi->models().isEmpty() || !installedModels().isEmpty()) return true;
    const auto active = activeModelKey();
    if ((active.startsWith("ollama:") || active.startsWith("builtin:")) && !active.section(':', 1).isEmpty()) return true;
    for (const auto& choice : m_localAi->modelChoices())
        if (choice.key.startsWith("ollama:") && choice.key.size() > 7) return true;
    return false;
}

void AssistantCoordinator::askLocalAi(const QString& text, bool justCreatedDocument)
{
    askWithContext(text, false, justCreatedDocument);
}

static QStringList outlineHeadingIds(const QJsonArray& blocks)
{
    QStringList ids;
    for (const QJsonValue& item : blocks) {
        const QJsonObject obj = item.toObject();
        const QString id = obj.value(QStringLiteral("id")).toString();
        const QString style = obj.value(QStringLiteral("style")).toString();
        if (id.startsWith(QLatin1Char('P'))
            && (style.startsWith(QStringLiteral("Heading"), Qt::CaseInsensitive)
                || style.startsWith(QStringLiteral("标题"))
                || style.compare(QStringLiteral("Title"), Qt::CaseInsensitive) == 0)) {
            ids << id;
        }
    }
    return ids;
}

void AssistantCoordinator::askWithContext(const QString& text, bool requireContent, bool justCreatedDocument)
{
    if (m_localAi->awaitingTools()) m_localAi->cancel();
    // 检测期间暂存原话，只有确认本机没有模型时才走离线规则。
    const auto key = documentKey();
    const auto conversation = m_host.conversationId();
    const auto current = [this, key, conversation] {
        return key == documentKey() && conversation == m_host.conversationId();
    };
    if (!hasAiModel()) return runAssistantRules(text);
    if (m_localAi->state() != LocalAiState::Ready) {
        m_host.whenReady([this, text, current, requireContent, justCreatedDocument] {
            if (!current()) return;
            if (!hasAiModel()) return runAssistantRules(text);
            if (m_localAi->state() == LocalAiState::Ready) askWithContext(text, requireContent, justCreatedDocument);
            else m_host.showModel();
        }, true);
        return;
    }
    const bool beautifyTurn = requireContent || wholeDocumentStyleRequest(text);
    const auto ask = [this, text, current, justCreatedDocument, beautifyTurn](const QString& context) {
        if (!current()) return;
        m_host.whenReady([this, text, current, context, justCreatedDocument, beautifyTurn] {
            if (!current()) return;
            m_document = documentKey();
            m_conversation = m_host.conversationId();
            m_bound = true;
            m_justCreatedDocument = justCreatedDocument;
            m_beautifyTurn = beautifyTurn;
            m_beautifyAppliedWrites = 0;
            if (!m_localAi->ask(text, context)) {
                m_bound = false;
                m_justCreatedDocument = false;
                m_beautifyTurn = false;
                m_host.showModel();
            }
            m_host.updateWorking();
        }, false);
    };
    m_slideMaterial.clear();
    m_documentMaterial.clear();
    m_beautifyHeadingsBefore = -1;
    m_beautifyPagesBefore = 0;
    m_beautifyHeadingIdsBefore.clear();
    const QString base = "当前文档：" + m_host.documentContext();
    if (m_localAi->documentKind().isEmpty()) return ask(base);
    if (m_localAi->documentKind() == "spreadsheet") {
        readForAssistant("sheet.read", [this, current, ask, base, text](const CommandOutcome& read) {
            if (!current()) return;
            if (!read.ok) return ask(base + "\n未能读取工作表。");
            const auto context = base + "\n" + sheetContext(read.value);
            m_documentMaterial = context;
            const auto others = sheetsNamedIn(text, read.value);
            if (others.isEmpty()) return ask(context);
            readForAssistant("sheet.read", [ask, context](const CommandOutcome& other) {
                ask(context + "\n" + (other.ok ? sheetContext(other.value) : QString("未能读取指定工作表。")));
            }, {{"sheet", others.first()}});
        });
        return;
    }
    if (m_localAi->documentKind() == "presentation") {
        const auto action = m_slidePromptKey == key ? m_slidePrompt : QString();
        m_slidePrompt.clear();
        readForAssistant("slides.read", [this, current, ask, base, action](const CommandOutcome& read) {
            if (!current()) return;
            if (read.ok) m_slideMaterial = slidesContext(read.value);
            m_documentMaterial = m_slideMaterial;
            ask(base + (action.isEmpty() ? QString() : "\n用户刚选择了：" + action)
                + "\n" + (read.ok ? m_slideMaterial : QString("未能读取幻灯片。")));
        });
        return;
    }
    readForAssistant("document.getText", [this, current, ask, base, requireContent, beautifyTurn](const CommandOutcome& doc) {
        if (!current()) return;
        readForAssistant("selection.getText", [this, current, ask, base, doc, requireContent, beautifyTurn](const CommandOutcome& selection) {
            if (!current()) return;
            readForAssistant("document.outline", [this, current, ask, base, doc, selection, requireContent, beautifyTurn](const CommandOutcome& outline) {
                if (!current()) return;
                const auto body = doc.value["text"].toString();
                if (requireContent && body.trimmed().isEmpty()) {
                    if (!outline.ok) return showCard("美化排版", outline.message, {}, false);
                    const auto paragraphs = outlineParagraphs(outline.value["blocks"].toArray());
                    if (!outline.value["tables"].toInt() && !outline.value["truncated"].toBool()
                        && std::none_of(paragraphs.cbegin(), paragraphs.cend(), [](const auto& p) { return !p.text.trimmed().isEmpty(); }))
                        return showCard("美化排版", "文档还是空的，先写点内容吧。", {});
                }
                const auto selected = selection.value["text"].toString();
                QString context = base;
                const auto append = [&context](const QString& label, const CommandOutcome& read, const QString& value, int limit) {
                    if (!read.ok) {
                        context += "\n未能读取" + label + "。";
                        return;
                    }
                    context += "\n" + label + "（" + QString::number(read.value["length"].toInteger(value.size())) + " 字";
                    if (read.value["truncated"].toBool() || value.size() > limit) context += "，已截断";
                    context += "）：\n<<<\n" + value.left(limit) + "\n>>>";
                };
                append("文档内容", doc, body, 8000);
                append("用户选中的文字", selection, selected, 4000);
                m_documentMaterial = body + "\n" + selected;
                if (outline.ok) {
                    if (beautifyTurn) {
                        m_beautifyHeadingIdsBefore = outlineHeadingIds(outline.value[QStringLiteral("blocks")].toArray());
                        m_beautifyHeadingsBefore = m_beautifyHeadingIdsBefore.size();
                        m_beautifyPagesBefore = outline.value[QStringLiteral("pages")].toInt();
                    }
                    auto summary = outline.value;
                    QJsonArray blocks;
                    int remaining = 6000;
                    for (const auto& block : summary["blocks"].toArray()) {
                        const auto item = block.toObject();
                        remaining -= int(QJsonDocument(item).toJson(QJsonDocument::Compact).size());
                        if (remaining < 0) { summary["truncated"] = true; break; }
                        blocks.append(item);
                    }
                    summary["blocks"] = blocks;
                    context += "\n文档大纲（P 为段落，T 为表格，cursor 为光标位置）："
                        + QString::fromUtf8(QJsonDocument(summary).toJson(QJsonDocument::Compact));
                } else context += "\n未能读取大纲和光标位置。";
                ask(context);
            });
        });
    });
}

void AssistantCoordinator::runAssistantRules(const QString& text)
{
    if (hasAiModel()) return askLocalAi(text);
    if (m_localAi->documentKind().isEmpty()) return m_host.showModel();
    // 明确的身份与写作偏好只需确认，不让模型把自我介绍扩写成未经用户提供的背景材料。
    static const QRegularExpression introduction(
        "^(?:我是|我的身份是)[^，。！？,;；\\n]{1,32}[，,；;](?:文风|语气|写作风格)[^，。！？,;；\\n]{1,25}[。]?$");
    if (introduction.match(text.trimmed()).hasMatch() && m_localAi->focus().pendingDraft.isEmpty()
        && !text.contains(QRegularExpression("帮我|写一|起草|生成|修改|请写|怎么|如何"))) {
        const QString reply = "已记住你在本次对话中的身份和写作偏好。";
        m_localAi->recordExchange(text, reply);
        m_host.reply("会话偏好", reply);
        m_host.updateWorking();
        return;
    }
    if (m_localAi->documentKind() == "presentation") {
        const auto key = documentKey();
        const auto prompt = m_slidePromptKey == key && m_slidePrompt != "加一页" ? m_slidePrompt : QString();
        m_slidePrompt.clear();
        const bool edit = !isQuestion(text) && !text.contains(QRegularExpression("别|不要|如何|怎么|取消|不用|第.+页|当前页"))
            && (text.contains(QRegularExpression("美化|好看点|太丑|统一.*风格|统一.*样式"))
                || (text.contains(QRegularExpression("换成|改成|套用|应用")) && !namedSlideStyle(text).isEmpty()));
        if (edit && !m_localAi->wantsSlideDeck(text)) {
            readForAssistant("slides.read", [this, key, text](const CommandOutcome& read) {
                if (key == documentKey() && !m_localAi->documentKind().isEmpty()) m_host.presentationStyle(read.ok ? read.value : QJsonObject(), text);
            });
            return;
        }
        const bool followup = !prompt.isEmpty() && !isQuestion(text)
            && !text.contains(QRegularExpression("取消|不要|加一页|第.+页|怎么|如何"));
        if (m_localAi->wantsSlideDeck(text) || followup) {
            const auto request = followup ? prompt + (prompt == "生成演示" ? QString() : QString("\n")) + text : text;
            readForAssistant("slides.read", [this, request, key](const CommandOutcome& read) {
                if (key != documentKey() || m_localAi->documentKind().isEmpty()) return;
                if (!read.ok) {
                    showCard("生成演示", "未能读取演示文稿，请稍后重试。", {}, false);
                    m_host.updateWorking();
                    return;
                }
                const bool blank = blankPresentation(read.value);
                static const QRegularExpression broad(R"(^(?:请|帮我|给我|做|写|生成|一份|一个|个|份|一套|起草|制作|整|准备|\s)*(?:工作汇报|工作总结|汇报|报告|演示文稿|演示|PPT|幻灯片)(?:PPT|演示文稿)?[。！!]?$)", QRegularExpression::CaseInsensitiveOption);
                if (blank && broad.match(QString(request).remove(QRegularExpression("^生成演示(?=工作|汇报|报告)")).trimmed()).hasMatch()) {
                    m_slidePromptKey = key;
                    m_slidePrompt = request;
                    showCard("生成演示", "这次汇报给谁看，最想说明哪项工作成果？", {
                        {"按专业框架直接生成（缺项用【】留空）", [this, key, request] {
                            if (key != documentKey() || m_localAi->documentKind().isEmpty()) return;
                            m_slidePrompt.clear();
                            const QString outline = R"({"slides":[
                                {"layout":"cover","title":"工作汇报","subtitle":"【待填：汇报主题】"},
                                {"layout":"agenda","title":"汇报目录","points":["目标与进展","成果与差距","下一步行动"]},
                                {"layout":"bullets","title":"目标与进展","points":["【待填：工作目标】","【待填：当前进展】","【待填：核心指标】"]},
                                {"layout":"compare","title":"成果与差距","leftTitle":"成果","leftPoints":["【待填：工作成果】"],"rightTitle":"差距","rightPoints":["【待填：问题与原因】"]},
                                {"layout":"timeline","title":"下一步行动","steps":[{"title":"【待填：近期行动】"},{"title":"【待填：关键节点】"},{"title":"【待填：验收安排】"}]},
                                {"layout":"ending","title":"谢谢聆听","subtitle":"【待填：需要支持的事项】"}]})";
                            m_host.previewPresentation(parseSlideDeckPlan(outline, "fluent-light", request, true), "fluent-light");
                        }}
                    });
                    m_host.updateWorking();
                    return;
                }
                m_host.showModel();
            });
            return;
        }
    }
    // A spreadsheet or presentation is read with its own command, and everything typed is a
    // conversation with the commands written for it ("写一页…" adds a slide, not a draft).
    if (m_localAi->documentKind() != "text") {
        const bool sheet = m_localAi->documentKind() == "spreadsheet";
        if (!sheet) {
            if (auto direct = directSlideCommand(text)) {
                if (direct->name == "slide.add" && !m_host.styleId().isEmpty())
                    direct->arguments["style"] = m_host.styleId();
                const auto check = validateCommand(*direct);
                if (!check.ok) showCard("演示文稿参数", describeCommand(*direct) + " " + check.message,
                    {{"不要", [this] { showCard("已取消", "演示文稿未改动。", {}); }}}, true);
                else {
                    const auto key = documentKey();
                    showCard(findCommand(direct->name)->title, describeCommand(*direct), {
                        {"执行", [this, key, command = *direct] {
                            if (key != documentKey() || m_localAi->documentKind().isEmpty()) {
                                showCard("演示文稿提示", "文档已切换，请重新确认。", {}, false); return;
                            }
                            m_host.execute(command, {}, false);
                        }},
                        {"不要", [this] { showCard("已取消", "演示文稿未改动。", {}); }}
                    }, true);
                }
                m_host.updateWorking();
                return;
            }
        }
        if (sheet) {
            const bool composite = text.contains(QRegularExpression("美化|排版|风格|网格线|表头|图表|状图|形图|折线图|饼图|合计|汇总|平均|，|；|再在|并且"));
            if (const auto direct = directSheetCommand(text); direct && !composite) {
                const auto check = validateCommand(*direct);
                if (!check.ok) showCard("表格参数", check.message, {}, false);
                else {
                    const auto key = documentKey();
                    showCard(findCommand(direct->name)->title, describeCommand(*direct), {
                        {"执行", [this, key, command = *direct] {
                            if (key != documentKey() || m_localAi->documentKind().isEmpty()) {
                                showCard("表格提示", "文档已切换，请重新确认。", {}, false); return;
                            }
                            m_host.execute(command, {}, false);
                        }},
                        {"不要", [this] { showCard("已取消", "表格未改动。", {}); }}
                    }, true);
                }
                m_host.updateWorking();
                return;
            }
        }
        readForAssistant(sheet ? QStringLiteral("sheet.read") : QStringLiteral("slides.read"), [this, text, sheet](const CommandOutcome& read) {
            if (sheet && read.ok && sheetsNamedIn(text, read.value).isEmpty() && m_host.sheetStyle(read.value, text)) return;
            if (sheet && !read.ok && (text.contains(QRegularExpression("美化|一键汇总|生成图表")) || planBlankSheetWish(text))) {
                showCard("表格提示", "未能读取工作表，请稍后重试。", {}, false);
                m_host.updateWorking();
                return;
            }
            m_host.showModel();
        });
        return;
    }
    if (classifyRequest(text, false) == RequestKind::UsePrevious) {
        const auto draft = m_host.previousDraft();
        if (draft.isEmpty()) {
            showCard(QStringLiteral("使用上文"), QStringLiteral("当前对话还没有可用的成稿，请先起草。"), {}, false);
        } else {
            const auto key = documentKey();
            const bool replace = text.contains("替换") || text.contains("覆盖");
            m_host.card(QStringLiteral("使用上文"),
                markdownToHtml(draft, MarkdownTarget::Bubble),
                {{replace ? QStringLiteral("替换全文") : QStringLiteral("插入文档"),
                  [this, key, draft, replace] { m_host.placeDraft(key, draft, replace); }}}, true, true);
        }
        m_host.updateWorking();
        return;
    }
    if (!isQuestion(text) && unsupportedDocumentLayout(text) && classifyRequest(text, false) != RequestKind::Write) {
        showCard(QStringLiteral("排版提示"), layoutGuidance(text), {});
        m_host.updateWorking();
        return;
    }
    const bool layout = !isQuestion(text) && classifyRequest(text, false) != RequestKind::Write;
    if (layout) {
        if (const auto direct = directWordLayoutCommand(text)) {
            const auto check = validateCommand(*direct);
            if (!check.ok) {
                showCard("排版参数", check.message, {}, false);
            } else {
                const auto key = documentKey();
                auto preview = describeCommand(*direct);
                if (direct->name == "document.headerFooter" && text.contains("页眉") && !direct->arguments.contains("headerText"))
                    preview += "。未提供页眉文字，保留现有页眉。";
                showCard(findCommand(direct->name)->title, preview, {
                    {"执行", [this, key, command = *direct] {
                        if (key != documentKey() || m_localAi->documentKind().isEmpty()) {
                            showCard("排版提示", "文档已切换，请重新确认。", {}, false);
                            return;
                        }
                        m_host.execute(command, {}, false);
                    }},
                    {"不要", [this] { showCard("已取消", "文档未改动。", {}); }}
                }, true);
            }
            m_host.updateWorking();
            return;
        }
        if (text.contains("分栏") && text.contains("页边距") && !text.contains(QRegularExpression("[0-9一二两三双]"))) {
            showCard("页面设置", "请指定栏数和页边距（厘米）。", {});
            m_host.updateWorking();
            return;
        }
    }
    // The document is read first: what the program can do itself (formats, the default
    // style) needs no model at all, so it works before any model is downloaded.
    {
        readForAssistant(QStringLiteral("document.getText"), [this, text, key = documentKey()](const CommandOutcome& document) {
            const QString documentText = document.ok ? document.value.value(QStringLiteral("text")).toString() : QString();
            if (compoundWordWish(text)) {
                if (key != documentKey() || !document.ok || documentText.trimmed().isEmpty()) {
                    if (key == documentKey())
                        showCard("文档修改计划", document.ok ? "文档还是空的，先写点内容吧。" : "未能读取正文，请稍后重试。", {}, false);
                    m_host.updateWorking();
                    return;
                }
                readForAssistant("document.outline", [this, key, text, documentText, truncated = document.value["truncated"].toBool()](const CommandOutcome& outline) {
                    if (key != documentKey() || m_localAi->documentKind().isEmpty()) {
                        m_host.updateWorking();
                        return;
                    }
                    const auto plan = outline.ok ? planWordWish(text, documentText, outline.value, truncated) : std::nullopt;
                    if (!plan) {
                        showCard("文档修改计划", "未能核对文档结构，请稍后重试。", {}, false);
                        m_host.updateWorking();
                        return;
                    }
                    const auto notes = plan->notes.join("。");
                    m_host.plan("文档修改计划", notes, plan->edits,
                             QString("共 %1 项，确认后可按顺序全部改正。").arg(plan->edits.size()) + notes);
                });
                return;
            }
            if (!document.ok && (vagueEdit(text) || !draftGenre(text).isEmpty())) {
                showCard("读取文档", "未能读取正文，请稍后重试。", {}, false);
                m_host.updateWorking();
                return;
            }
            if (document.ok && documentText.trimmed().isEmpty()) {
                const auto genre = draftGenre(text);
                if (!genre.isEmpty()) {
                    m_host.confirmDraft(text, genre);
                    return;
                }
                auto& focus = m_localAi->focus();
                if (!focus.pendingDraft.isEmpty() && focus.documentKey == documentKey()) {
                    focus.pendingDraft.clear();
                    if (!isQuestion(text) && !vagueEdit(text) && classifyRequest(text, false) == RequestKind::Chat
                        && !text.contains("取消")) {
                        m_host.showModel();
                        return;
                    }
                }
            }
            if (!documentText.trimmed().isEmpty() && (text=="全文校对" || text=="校对全文" || text=="帮我校对全文")) {
                m_host.whenReady([this,documentText] {
                    m_host.startTask(*findTask("proofread"), {documentText,{},m_host.documentName()});
                },true);
                return;
            }
            readForAssistant(QStringLiteral("selection.getText"), [this, text, documentText, document](const CommandOutcome& read) {
                const QString selection = read.ok ? read.value.value(QStringLiteral("text")).toString() : QString();
                // A request about a table is planned on the table itself (it needs the
                // document's structure: is the cursor in a table, how many are there).
                readForAssistant(QStringLiteral("document.outline"), [this, text, documentText, selection, document, hasSelectionRead = read.ok](const CommandOutcome& outline) {
                    const QJsonObject cursor = outline.value.value(QStringLiteral("cursor")).toObject();
                    const int tables = outline.value.value(QStringLiteral("tables")).toInt();
                    const bool inTable = cursor.contains(QStringLiteral("table"));
                    const bool multiCell = selection.contains(QLatin1Char('\t'));
                    const bool writing = classifyRequest(text, false) == RequestKind::Write;
                    const auto& focus = m_localAi->focus();
                    const bool same = focus.documentKey == documentKey();
                    const bool resume = same && hasSelectionRead && selection.trimmed().isEmpty() && followupRewrite(text);
                    const bool resumeParagraph = resume && focus.lastParagraph > 0
                        && (focus.lastActionKind == "paragraph" || focus.lastActionKind == "edit.undo");
                    if (resume && !focus.lastDraftText.isEmpty()
                        && (focus.lastActionKind == "draft" || focus.lastActionKind == "insert" || focus.lastActionKind == "replaceDocument")) {
                        m_host.showModel();
                        return;
                    }
                    if (!resumeParagraph && !documentText.trimmed().isEmpty() && vagueEdit(text)
                        && (selection.trimmed().isEmpty() || text.contains("全文") || text.contains("把把关") || text.contains("问题"))) {
                        m_host.diagnosis(text, documentText, outline.ok ? outline.value : QJsonObject(), document.value["truncated"].toBool());
                        return;
                    }
                    const auto* namedPack = namedStylePack(text);
                    if (same && !namedPack && !focus.lastStyleId.isEmpty() && followupStyle(text)) {
                        if (focus.lastActionKind == "draft" && !focus.lastDraftText.isEmpty()) {
                            m_host.changeDraftStyle(text);
                            return;
                        }
                        if (outline.ok) {
                            m_host.documentStyle(outline.value, text);
                            return;
                        }
                    }
                    const bool generic = wholeDocumentStyleRequest(text);
                    if (outline.ok && !writing && (namedPack || generic)) {
                        m_host.documentStyle(outline.value, text);
                        return;
                    }
                    const bool scoped = documentFormatTarget(text);
                    const bool selected = !selection.trimmed().isEmpty() && !scoped;
                    bool understood = false;
                    const auto formats = requestedDocumentFormats(text, outlineParagraphs(outline.value["blocks"].toArray()),
                                                                 selected, &understood);
                    if (outline.ok && vagueStyleRequest(text) && !namesAFormat(text) && !isQuestion(text) && !writing) {
                        const int number = tableNumberIn(text);
                        m_host.defaultStyle(outline.value, number ? number : inTable ? cursor.value("table").toInt() : 0,
                                          !number && !inTable);
                        return;
                    }
                    // Naming a column ("总分有没有算错") points at its table too.
                    const int named = tableMentionedIn(text, outline.value.value(QStringLiteral("blocks")).toArray());
                    if (outline.ok && tables > 0 && tableRequest(text, inTable || named)
                        && (!selected || inTable || multiCell) && !writing) {
                        int table = tableNumberIn(text);
                        if (!table) table = inTable ? cursor.value(QStringLiteral("table")).toInt() : named ? named : tables == 1 ? 1 : 0;
                        if (table < 1 || table > tables) {
                            showCard(QStringLiteral("修改表格"),
                                QStringLiteral("文档里有 %1 张表格。请先把光标点进要改的那张表格再说一次，或者说“第 2 张表格……”。").arg(tables),
                                {}, true);
                            m_host.updateWorking();
                            return;
                        }
                        m_host.whenReady([this, text, table] { m_host.planTable(text, table); }, checkRequest(text));
                        return;
                    }
                    // A format request the program can read itself ("把标题加粗居中", "文中所有“截止日期”
                    // 标红", or "加粗" with text selected) needs no model: the changes are listed at once.
                    if (outline.ok && !isQuestion(text) && !writing) {
                        if (understood) {
                            m_host.plan(QStringLiteral("修改格式"), QStringLiteral("这些地方已经是这个格式了，不用改。"), formats,
                                     QStringLiteral("要改 %1 处。可以逐条改，也可以全部改正；改完都能撤销。").arg(formats.size()));
                            return;
                        }
                    }
                    if (!selected && outline.ok && classifyRequest(text, false) != RequestKind::Write) {
                        const int number = resumeParagraph ? focus.lastParagraph : rewriteParagraph(text, outlineParagraphs(outline.value.value("blocks").toArray()));
                        if (number < 0 || (number && outline.value.value("truncated").toBool())) {
                            showCard(QStringLiteral("改写段落"), QStringLiteral("无法确定目标段落，请选中原文后再试。"), {});
                            m_host.updateWorking();
                            return;
                        }
                        if (number > 0) {
                            readForAssistant(QStringLiteral("selection.getText"), [this](const CommandOutcome& result) {
                                const QString original = result.value.value("text").toString();
                                if (!result.ok || original.trimmed().isEmpty() || original.size() > kTaskTextLimit || result.value.value("truncated").toBool()) {
                                    showCard(QStringLiteral("改写段落"), QStringLiteral("无法读取完整段落，请选中较短的原文再试。"), {}, false);
                                    m_host.updateWorking();
                                    return;
                                }
                                m_host.showModel();
                            }, {{"paragraph", number}});
                            return;
                        }
                    }
                    m_host.showModel();
                });
            });
        });
    }
}

void AssistantCoordinator::requestDesign(const QString& id)
{
    const auto state = m_localAi->state();
    if (state == LocalAiState::Checking || state == LocalAiState::Unknown) {
        m_host.whenReady([this, id, key = documentKey(), chat = m_host.conversationId()] {
            if (key == documentKey() && chat == m_host.conversationId()) requestDesign(id);
        }, true);
        return;
    }
    if (id == "beautify") {
        if (hasAiModel())
            return askWithContext("美化排版。结合当前文档主题、段落与表格内容，自主选择和谐的字体层级、低饱和配色、段落间距和表格样式。"
                                  "用原子工具美化整篇文档，保留全部原文，禁止编造内容或加刊头。", true);
        readForAssistant("document.outline", [this](const CommandOutcome& outline) {
            const auto paragraphs = outlineParagraphs(outline.value["blocks"].toArray());
            if (!outline.ok) return showCard("美化排版", outline.message, {}, false);
            if (!outline.value["tables"].toInt() && !outline.value["truncated"].toBool()
                && std::none_of(paragraphs.cbegin(), paragraphs.cend(), [](const auto& p) { return !p.text.trimmed().isEmpty(); }))
                return showCard("美化排版", "文档还是空的，先写点内容吧。", {});
            m_host.documentStyle(outline.value, "排版美化");
        });
        return;
    }
    if (!hasAiModel()) {
        runAssistantRules(id == "sheetBeautify" ? "美化一下这个表格" : id == "sheetSummary" ? "一键汇总"
            : id == "sheetChart" ? "生成图表" : "帮我美化这套演示文稿，保留原有内容");
        return;
    }
    if (id == "slideBeautify")
        return askLocalAi("美化风格。结合 slides.read 的真实内容，用原子工具自主统一各页视觉风格、配色、字体层级与版式，保留全部原文，禁止编造。");
    const QString intent = id == "sheetBeautify" ? "美化表格，自主组合字体、配色、格式、冻结和条件格式"
        : id == "sheetSummary" ? "一键汇总，选择有意义的指标和空白区域，用公式汇总并设置清晰的格式"
        : "生成图表，自主选择有意义的类别、系列、范围、图表类型与配色，避免遮挡数据";
    askLocalAi(intent + "。请结合 sheet.read 的真实结构与数据调用原子工具，保留原数据和公式，缺数据留空，禁止编造。");
}

void AssistantCoordinator::runQuickAction(const QString& id)
{
    if (m_localAi->awaitingTools()) m_localAi->cancel();
    if (id == "setup") {
        if (m_localAi->state() == LocalAiState::Unknown) m_localAi->refresh();
        return m_host.settings();
    }
    static const QMap<QString, QString> titles{{"beautify", "美化排版"}, {"sheetBeautify", "美化表格"},
        {"sheetSummary", "一键汇总"}, {"sheetChart", "生成图表"}, {"slideBeautify", "美化风格"}};
    if (titles.contains(id)) {
        m_host.addRequest(titles.value(id));
        return requestDesign(id);
    }
    if (id == "slideDeckPrompt" || id == "slideAddPrompt") {
        if (id == "slideDeckPrompt") {
            m_slidePromptKey = documentKey();
            m_slidePrompt = "生成演示";
            showCard("生成演示", "请告诉我演示主题、页数和喜欢的风格。", {});
        }
        else {
            m_slidePromptKey = documentKey();
            m_slidePrompt = "加一页";
            showCard("加一页", "可以说“在最后加一页时间轴”“加一页双栏对比”或“加一页总结”，也可以写上标题和要点。", {});
        }
        return;
    }
    if (id == "draft" || id == "templates" || id == "back") return m_host.draftMenu(id);
    const TaskSpec* spec = findTask(id == "fix" ? QString("correct") : id);
    if (!spec) return;
    if (spec->scope == TaskScope::Writing) return m_host.draftMenu(spec->id);
    const auto beginTask = [this, spec] {
        if (spec->scope == TaskScope::Selection) {
            // Read the selection now: it may have changed since the bar was set.
            readForAssistant(QStringLiteral("selection.getText"), [this, spec](const CommandOutcome& outcome) {
                const QString text = outcome.ok ? outcome.value.value(QStringLiteral("text")).toString() : QString();
                if (text.trimmed().isEmpty()) {
                    showCard(spec->title,
                        QStringLiteral("请先在文档里选中要处理的文字，再点“") + spec->title + QStringLiteral("”。"), {}, false);
                    m_host.resetActions();
                    return;
                }
                m_host.addRequest(spec->title + QStringLiteral("选中的文字（") + QString::number(text.trimmed().size())
                                            + QStringLiteral(" 字）"));
                m_host.startTask(*spec, {text, QString(), m_host.documentName()});
            });
            return;
        }
        readForAssistant(QStringLiteral("document.getText"), [this, spec](const CommandOutcome& outcome) {
            const QString text = outcome.ok ? outcome.value.value(QStringLiteral("text")).toString() : QString();
            if (!outcome.ok || text.trimmed().isEmpty()) {
                showCard(spec->title, outcome.ok ? QStringLiteral("文档还是空的，先写点内容吧。") : outcome.message,
                                          {}, false);
                return;
            }
            m_host.addRequest(spec->title);
            m_host.startTask(*spec, {text, QString(), m_host.documentName()});
        });
    };
    m_host.whenReady(beginTask, spec->output == TaskOutput::Corrections);
}

static AssistantCommand prepareProposal(const AssistantCommand& proposed, const QString& material, QString* strippedNotice = nullptr)
{
    if (strippedNotice) strippedNotice->clear();
    AssistantCommand command = proposed;
    if (command.name == "slide.add")
        command.arguments = groundedSlide(command.arguments, material);
    if (command.name == QStringLiteral("cells.set")) {
        // A header and its formulas one row off (small models do): put where they refer to.
        QString start = command.arguments.value(QStringLiteral("start")).toString();
        QJsonArray rows = command.arguments.value(QStringLiteral("rows")).toArray();
        normalizeCellsSet(start, rows);
        command.arguments.insert(QStringLiteral("start"), start);
        command.arguments.insert(QStringLiteral("rows"), rows);
    }
    if (command.name == QStringLiteral("selection.replace")) {
        const QString cleaned = sanitizeInsertedText(command.arguments.value(QStringLiteral("text")).toString(), strippedNotice);
        if (!cleaned.isEmpty()) command.arguments.insert(QStringLiteral("text"), cleaned);
    }
    if (command.name == QStringLiteral("text.insert")) {
        // Clean leaked model protocol fragments & conversational filler before converting/inserting.
        const QString text = sanitizeInsertedText(command.arguments.value(QStringLiteral("text")).toString(), strippedNotice);
        command.arguments.insert(QStringLiteral("text"), text);
        // A table written as HTML (small models do), or as Markdown marked "plain": the program
        // makes it a Markdown table, so it goes in as a table and is checked after inserting,
        // instead of "<td>" or "|" landing in the text.
        QString asMarkdown = htmlAsMarkdown(text);
        if (asMarkdown != text || !markdownTables(text).isEmpty()) {
            command.arguments.insert(QStringLiteral("text"), asMarkdown);
            command.arguments.insert(QStringLiteral("format"), QStringLiteral("markdown"));
        }
    }
    return command;
}

static QString insertionTarget(const QJsonObject& args)
{
    const auto position = args["position"].toString();
    if (position == "replaceDocument") return "替换全文（将覆盖现有内容）";
    if (position == "end") return "在文档最后插入";
    if (position == "after") return "在当前段落后面插入";
    return "在光标处插入";
}

static QString planDescription(const AssistantCommand& command)
{
    const auto& args = command.arguments;
    if (command.name == "text.insert" || command.name == "selection.replace") {
        const auto text = args["text"].toString().simplified();
        const auto target = command.name == "text.insert" ? insertionTarget(args)
            : args.contains("paragraph") ? QString("替换第 %1 段").arg(args["paragraph"].toVariant().toInt()) : QString("替换选中文字");
        return target + "“" + text.left(72) + (text.size() > 72 ? "…" : "") + "”";
    }
    const auto description = describeCommand(command).simplified();
    return description.isEmpty() ? findCommand(command.name)->title : description;
}

QString AssistantCoordinator::groundMaterial() const
{
    QStringList parts;
    if (sameDocument() && !m_documentMaterial.isEmpty()) parts << m_documentMaterial;
    for (const auto& entry : m_localAi->conversation()) {
        const auto obj = entry.toObject();
        const QString role = obj.value(QStringLiteral("role")).toString();
        if (role == QStringLiteral("user"))
            parts << obj.value(QStringLiteral("content")).toString();
    }
    return parts.join(QLatin1Char('\n'));
}

void AssistantCoordinator::showConfirmation(const AssistantCommand& command, const Actions& actions)
{
    const auto* spec = findCommand(command.name);
    const bool noDoc = m_localAi->documentKind().isEmpty();
    const QString strippedNote = !m_steps.isEmpty() ? m_steps.first().strippedNotice : QString();
    const QStringList missingFmt = LocalAssistant::missingFormatHints(m_localAi->lastRequest(), {command});
    QString preview;
    const QString text = command.arguments.value(QStringLiteral("text")).toString();
    const QString shown = text.size() > 300 ? text.left(300) + QStringLiteral("…") : text;
    if (command.name == "text.insert") {
        const auto position = command.arguments.value("position").toString();
        const auto where = noDoc ? QStringLiteral("将新建空白文字文档并写入以下内容") : insertionTarget(command.arguments);
        const auto rendered = insertionHtml(command);
        QString warning;
        if (!strippedNote.isEmpty())
            warning += QStringLiteral("<p style=\"color:#64748B;font-size:12px\">%1</p>").arg(strippedNote.toHtmlEscaped());
        const QStringList freshNumbers = unverifiedDraftNumbers(text, groundMaterial());
        if (!freshNumbers.isEmpty()) {
            QStringList listed = freshNumbers.mid(0, 6);
            if (freshNumbers.size() > 6) listed << QStringLiteral("等 %1 项").arg(freshNumbers.size());
            warning += QStringLiteral("<p style=\"color:#B45309;font-size:12px\">提示：草稿含原文未提供的新数字（%1），请核对后再确认写入。</p>")
                .arg(listed.join(QStringLiteral("、")).toHtmlEscaped());
        }
        QString html = "<p>" + where + "</p>" + warning + (rendered.isEmpty() ? plainTextToHtml(text, {}) : rendered);
        const QString cardTitle = noDoc ? QStringLiteral("新建文档并写入")
            : position == "replaceDocument" ? QStringLiteral("助手想要替换全文") : QStringLiteral("助手想要") + spec->title;
        m_host.card(cardTitle, html, actions, true, true);
        return;
    }
    if (command.name == QStringLiteral("cells.set") || command.name == QStringLiteral("slide.add")) {
        // What goes in, as it will look: the cells as a table, the slide as a title and its points.
        const QString lead = noDoc
            ? (command.name == QStringLiteral("cells.set") ? QStringLiteral("将新建电子表格并写入：") : QStringLiteral("将新建演示文稿并添加："))
            : QString();
        QString html = QStringLiteral("<p>") + lead + describeCommand(command).toHtmlEscaped() + QStringLiteral("</p>");
        if (command.name == QStringLiteral("cells.set")) {
            html += QStringLiteral("<table border=\"1\" cellspacing=\"0\" cellpadding=\"3\">");
            const QJsonArray rows = command.arguments.value(QStringLiteral("rows")).toArray();
            for (int r = 0; r < rows.size() && r < 20; ++r) {
                html += QStringLiteral("<tr>");
                const QJsonArray cells = rows[r].toArray();
                for (int c = 0; c < cells.size() && c < 10; ++c)
                    html += QStringLiteral("<td>") + cells[c].toVariant().toString().toHtmlEscaped() + QStringLiteral("</td>");
                html += QStringLiteral("</tr>");
            }
            html += QStringLiteral("</table>");
            if (rows.size() > 20) html += QStringLiteral("<p>……共 %1 行</p>").arg(rows.size());
        } else {
            html += QStringLiteral("<p><b>") + command.arguments.value(QStringLiteral("title")).toString().toHtmlEscaped() + QStringLiteral("</b></p>");
            if (command.arguments.contains(QStringLiteral("subtitle")))
                html += QStringLiteral("<p>") + command.arguments.value(QStringLiteral("subtitle")).toString().toHtmlEscaped() + QStringLiteral("</p>");
            const QString slideSummary = slidePreview(command.arguments);
            if (usesStyledSlide(command.arguments) && !slideSummary.isEmpty())
                html += QStringLiteral("<p>") + slideSummary.toHtmlEscaped() + QStringLiteral("</p>");
            const QJsonArray points = command.arguments.value(QStringLiteral("points")).toArray();
            if (!points.isEmpty()) {
                html += QStringLiteral("<ul>");
                for (const QJsonValue& point : points) html += QStringLiteral("<li>") + point.toVariant().toString().toHtmlEscaped() + QStringLiteral("</li>");
                html += QStringLiteral("</ul>");
            }
        }
        const QString cardTitle = noDoc
            ? (command.name == QStringLiteral("cells.set") ? QStringLiteral("新建表格并写入") : QStringLiteral("新建演示并写入"))
            : QStringLiteral("助手想要") + spec->title;
        m_host.card(cardTitle, html, actions, true, true);
        return;
    }
    if (command.name == QStringLiteral("selection.replace")) {
        preview = command.arguments.contains("paragraph")
            ? QString("把第 %1 段改为：\n").arg(command.arguments.value("paragraph").toInt()) + shown
            : QStringLiteral("把选中的文字改为：\n") + shown;
        if (!strippedNote.isEmpty()) preview = strippedNote + QStringLiteral("\n") + preview;
    } else if (command.name == QStringLiteral("document.replaceText")) {
        preview = QStringLiteral("把文档中所有“") + command.arguments.value(QStringLiteral("find")).toString()
            + QStringLiteral("”改为“") + command.arguments.value(QStringLiteral("replace")).toString() + QStringLiteral("”。");
    } else {
        // What exactly changes, not what the command can do in general.
        preview = describeCommand(command);
        if (preview.isEmpty()) preview = spec->description;
    }
    if (!missingFmt.isEmpty())
        preview += QStringLiteral("\n提示：您还要求了 %1，这一步没有包含。").arg(missingFmt.join(QStringLiteral("、")));
    showCard(QStringLiteral("助手想要") + spec->title, preview, actions);
}


void AssistantCoordinator::handleProposedCommand(const AssistantCommand& command)
{
    handleProposedCommands({command});
}

void AssistantCoordinator::rebindDocument()
{
    m_document = documentKey();
    m_conversation = m_host.conversationId();
    m_bound = true;
}

static QSet<int> parsedParagraphRange(const QString& spec)
{
    QSet<int> result;
    const QString trimmed = spec.trimmed();
    if (trimmed.isEmpty() || trimmed == QStringLiteral("all")) return result;
    for (const QString& part : trimmed.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const auto bounds = part.trimmed().split(QLatin1Char('-'));
        if (bounds.size() == 1) {
            bool ok = false;
            const int n = bounds[0].trimmed().toInt(&ok);
            if (ok && n > 0) result.insert(n);
        } else if (bounds.size() == 2) {
            bool ok1 = false, ok2 = false;
            const int a = bounds[0].trimmed().toInt(&ok1);
            const int b = bounds[1].trimmed().toInt(&ok2);
            if (ok1 && ok2 && a > 0 && b >= a && b - a <= 500)
                for (int i = a; i <= b; ++i) result.insert(i);
        }
    }
    return result;
}

void AssistantCoordinator::handleProposedCommands(const QList<AssistantCommand>& commands)
{
    ++m_choice;
    m_steps.clear();
    m_mode = Mode::Preview;
    m_batch = m_localAi->batchId();
    if (!m_bound) {
        m_document = documentKey();
        m_conversation = m_host.conversationId();
        m_bound = true;
    }
    const auto material = m_localAi->lastRequest() + "\n" + m_slideMaterial;
    const bool beautify = m_beautifyTurn || m_localAi->lastRequest().startsWith(QStringLiteral("美化排版"))
        || wholeDocumentStyleRequest(m_localAi->lastRequest());
    // B-134-7：同一批计划里先插目录后设标题会导致目录为空，程序把 document.insertToc 挪到所有排版/正文写入之后再执行。
    QList<AssistantCommand> ordered = commands;
    QList<AssistantCommand> deferredTocs;
    bool hasLaterContentOrStyle = false;
    for (int i = 0; i < ordered.size(); ++i) {
        if (ordered.at(i).name == QStringLiteral("document.insertToc")) {
            for (int j = i + 1; j < ordered.size(); ++j) {
                const QString& later = ordered.at(j).name;
                if (later == QStringLiteral("format.paragraphs") || later == QStringLiteral("document.applyStyle")
                    || later == QStringLiteral("text.insert") || later == QStringLiteral("selection.replace")) {
                    hasLaterContentOrStyle = true;
                    break;
                }
            }
        }
    }
    if (hasLaterContentOrStyle) {
        QList<AssistantCommand> front;
        for (const auto& cmd : ordered) {
            if (cmd.name == QStringLiteral("document.insertToc")) deferredTocs.append(cmd);
            else front.append(cmd);
        }
        ordered = front + deferredTocs;
    }
    for (const auto& proposal : ordered) {
        QString strippedNotice;
        auto command = prepareProposal(proposal, material, &strippedNotice);
        if (m_justCreatedDocument && command.name == QStringLiteral("document.create")) {
            const QString reqKind = command.arguments.value(QStringLiteral("kind")).toString();
            const QString curKind = m_localAi->documentKind();
            if (curKind == reqKind || (curKind == QStringLiteral("text") && reqKind.isEmpty())) {
                m_justCreatedDocument = false;
                CommandOutcome already{true, QStringLiteral("already_created"),
                    QStringLiteral("空白文档已经新建并打开，请直接将内容写入当前文档，不要重复新建。"), {}};
                m_steps.append({command, already, false, {}, {}, true, {}});
                continue;
            }
        }
        QStringList adjustNotes;
        QJsonArray clampedParams;
        if (command.name == QStringLiteral("format.paragraphs") && beautify) {
            auto& args = command.arguments;
            if (args.contains(QStringLiteral("lineHeight")) && args.value(QStringLiteral("lineHeight")).toDouble() > 2.0) {
                const QString raw = QString::number(args.value(QStringLiteral("lineHeight")).toDouble(), 'g', 4);
                args[QStringLiteral("lineHeight")] = 2.0;
                adjustNotes << QStringLiteral("行距 %1 → 2.0 倍").arg(raw);
                clampedParams.append(QJsonObject{{QStringLiteral("raw"), raw}, {QStringLiteral("actual"), QStringLiteral("行距 2.0 倍")}});
            }
            for (const auto& pair : QList<QPair<QString, QString>>{{QStringLiteral("spaceBefore"), QStringLiteral("段前距")},
                                                                   {QStringLiteral("spaceAfter"), QStringLiteral("段后距")}}) {
                if (args.contains(pair.first) && args.value(pair.first).toDouble() > 12.0) {
                    const QString raw = QString::number(args.value(pair.first).toDouble(), 'g', 4);
                    args[pair.first] = 12.0;
                    adjustNotes << QStringLiteral("%1 %2 → 12 磅").arg(pair.second, raw);
                    clampedParams.append(QJsonObject{{QStringLiteral("raw"), raw}, {QStringLiteral("actual"), QStringLiteral("%1 12 磅").arg(pair.second)}});
                }
            }
            if (args.value(QStringLiteral("paragraphs")) != QStringLiteral("all")
                && args.value(QStringLiteral("style")) == QStringLiteral("normal")) {
                args.remove(QStringLiteral("style"));
                adjustNotes << QStringLiteral("保留原有段落样式");
            }
        }
        const auto check = validateCommand(command);
        const auto* spec = findCommand(command.name);
        if (check.ok) normalizeFonts(command.arguments);
        const bool write = check.ok && spec && !spec->readOnly;
        m_steps.append({command, check, write, adjustNotes.join(QStringLiteral("，")), clampedParams, false, strippedNotice});
    }
    advance();
}

bool AssistantCoordinator::active() const
{
    return !m_steps.isEmpty() && m_batch == m_localAi->batchId() && m_localAi->awaitingTools();
}

bool AssistantCoordinator::sameDocument() const
{
    return m_document == documentKey() && m_conversation == m_host.conversationId();
}

std::function<void()> AssistantCoordinator::choice(std::function<void()> action)
{
    return [this, token = m_choice, action = std::move(action)] {
        if (token != m_choice || !active()) return;
        ++m_choice;
        if (!sameDocument()) return cancelRemaining("cancelled", "文档或会话已切换，已取消剩余操作。");
        action();
    };
}

void AssistantCoordinator::advance()
{
    if (!active()) return;
    if (!sameDocument()) return cancelRemaining("cancelled", "文档或会话已切换，已取消剩余操作。");
    const auto step = m_steps.first();
    if (step.autoReceipt || !step.validation.ok) return report(step.validation);
    if (!step.write || m_mode == Mode::All) return executeNext();
    const auto decline = [this] { cancelRemaining("user_declined", "用户拒绝了剩余操作。"); };
    if (m_mode == Mode::Preview) {
        QStringList plan;
        QList<AssistantCommand> writeCmds;
        QList<QPair<int, QSet<int>>> paraRanges;
        for (const auto& item : std::as_const(m_steps)) {
            if (!item.write) continue;
            const int idx = plan.size() + 1;
            QString line = QString("%1. %2").arg(idx).arg(planDescription(item.command));
            if (!item.strippedNotice.isEmpty()) line += QStringLiteral("（%1）").arg(item.strippedNotice);
            plan << line;
            writeCmds << item.command;
            if (item.command.name == QStringLiteral("format.paragraphs")) {
                const auto set = parsedParagraphRange(item.command.arguments.value(QStringLiteral("paragraphs")).toString());
                if (!set.isEmpty()) paraRanges.append({idx, set});
            }
        }
        if (plan.size() >= 2) {
            // B-134-6：同一批里两步覆盖同一段时在计划卡上标出。
            QStringList notes;
            for (int i = 0; i < paraRanges.size(); ++i) {
                for (int j = i + 1; j < paraRanges.size(); ++j) {
                    QList<int> overlap;
                    for (int p : paraRanges.at(i).second)
                        if (paraRanges.at(j).second.contains(p)) overlap << p;
                    if (!overlap.isEmpty()) {
                        std::sort(overlap.begin(), overlap.end());
                        QStringList nums;
                        for (int k = 0; k < overlap.size() && k < 5; ++k) nums << QString::number(overlap.at(k));
                        notes << QStringLiteral("提示：第 %1 步与第 %2 步均涉及第 %3 段，后一步将覆盖前一步的部分格式。")
                            .arg(paraRanges.at(i).first).arg(paraRanges.at(j).first)
                            .arg(nums.join(QStringLiteral("、")) + (overlap.size() > 5 ? QStringLiteral(" 等") : QString()));
                    }
                }
            }
            const QStringList missingFmt = LocalAssistant::missingFormatHints(m_localAi->lastRequest(), writeCmds);
            if (!missingFmt.isEmpty())
                notes << QStringLiteral("提示：您还要求了 %1，当前计划尚未包含。").arg(missingFmt.join(QStringLiteral("、")));
            if (!notes.isEmpty()) plan << notes;
            showCard("修改计划", plan.join('\n'), {
                {"全部执行", choice([this] { m_mode = Mode::All; advance(); })},
                {"逐条执行", choice([this] { m_mode = Mode::Step; advance(); })},
                {"不要", choice(decline)}
            });
            return;
        }
        // 高级脚本始终由宿主展示完整代码并单独确认。
        if (step.command.name == "editor.runApi") return executeNext();
        showConfirmation(step.command, {{"执行", choice([this] { executeNext(); })}, {"不要", choice(decline)}});
        return;
    }
    showConfirmation(step.command, {
        {"执行", choice([this] { executeNext(); })},
        {"跳过", choice([this] { report({false, "skipped", "用户跳过了这一步。", {}}); })},
        {"取消剩余", choice(decline)}
    });
}

void AssistantCoordinator::executeNext()
{
    if (!active()) return;
    if (!sameDocument()) return cancelRemaining("cancelled", "文档或会话已切换，已取消剩余操作。");
    const auto step = m_steps.first();
    m_host.execute(step.command, [this, token = ++m_choice](const CommandOutcome& result) {
        if (token != m_choice || !active()) return;
        ++m_choice;
        report(result);
    }, !step.write);
}

void AssistantCoordinator::report(const CommandOutcome& result)
{
    const auto step = m_steps.takeFirst();
    CommandOutcome reported = result;
    if (reported.ok && !step.adjustmentNote.isEmpty()) {
        const QString note = QStringLiteral("（已按安全上限自动调整：%1，请按实际参数回复）").arg(step.adjustmentNote);
        reported.message = reported.message.isEmpty() ? note : (reported.message + note);
        if (!step.clampedParams.isEmpty()) reported.value.insert(QStringLiteral("clampedParams"), step.clampedParams);
    }
    if (reported.ok && step.write
        && (step.command.name == QStringLiteral("format.paragraphs") || step.command.name == QStringLiteral("document.applyStyle"))) {
        ++m_beautifyAppliedWrites;
    }
    m_localAi->commandFinished(step.command, reported);
    advance();
}

void AssistantCoordinator::checkBeautifyResult(const QString& key, const QString& conversation, int appliedWrites,
                                               int beforeHeadings, const QStringList& beforeHeadingIds, int beforePages)
{
    readForAssistant(QStringLiteral("document.outline"), [this, key, conversation, appliedWrites, beforeHeadings, beforeHeadingIds, beforePages](const CommandOutcome& after) {
        if (!after.ok || key != documentKey() || conversation != m_host.conversationId()) return;
        const QStringList afterHeadingIds = outlineHeadingIds(after.value[QStringLiteral("blocks")].toArray());
        const int afterHeadings = afterHeadingIds.size();
        int demoted = 0;
        for (const QString& id : beforeHeadingIds)
            if (!afterHeadingIds.contains(id)) ++demoted;
        const int afterPages = after.value[QStringLiteral("pages")].toInt();
        const bool headingDrop = (afterHeadings < beforeHeadings) || demoted > 0;
        const bool pageBloat = beforePages > 0 && afterPages > 0
            && afterPages > beforePages * 1.5 && afterPages >= beforePages + 2;
        if (!headingDrop && !pageBloat) return;
        QStringList reasons;
        if (headingDrop)
            reasons << QStringLiteral("标题数量从 %1 个变为 %2 个").arg(beforeHeadings).arg(afterHeadings);
        if (pageBloat)
            reasons << QStringLiteral("页数从 %1 页增加到 %2 页").arg(beforePages).arg(afterPages);
        showCard(QStringLiteral("排版安全检查"),
            QStringLiteral("美化后检测到%1，要撤回本次美化吗？").arg(reasons.join(QStringLiteral("、"))),
            {{QStringLiteral("撤销"), [this, key, appliedWrites] { undoSteps(key, appliedWrites); }}}, true);
    });
}

void AssistantCoordinator::undoSteps(const QString& key, int remaining)
{
    if (remaining <= 0 || key != documentKey()) return;
    m_host.execute({QStringLiteral("edit.undo"), {}, CommandSource::User}, [this, key, remaining](const CommandOutcome& r) {
        if (!r.ok || key != documentKey()) return;
        if (remaining > 1) undoSteps(key, remaining - 1);
    }, false);
}

void AssistantCoordinator::cancelRemaining(const QString& code, const QString& message)
{
    ++m_choice;
    while (active()) {
        const auto step = m_steps.takeFirst();
        m_localAi->commandFinished(step.command, {false, code, message, {}}, code == "user_declined");
    }
}

} // namespace openoffice
