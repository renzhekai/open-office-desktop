#pragma once

#include "assistant/local_assistant.h"

#include <functional>

namespace openoffice {

// 宿主只提供文档身份、异步执行和展示能力。编排层不依赖窗口或编辑器。
struct AssistantHost {
    using Done = std::function<void(const CommandOutcome&)>;
    using Actions = QList<QPair<QString, std::function<void()>>>;
    std::function<QString()> documentKey, conversationId, documentContext, documentName, styleId, previousDraft;
    std::function<void(const AssistantCommand&, Done, bool)> execute;
    std::function<void(std::function<void()>, bool)> whenReady;
    std::function<void(const QString&, const QString&, const Actions&, bool, bool)> card;
    std::function<void(const QString&)> addRequest, draftMenu, changeDraftStyle;
    std::function<void()> settings, showModel, updateWorking, resetActions;
    std::function<void(const QString&, const QString&)> reply, confirmDraft;
    std::function<void(const TaskSpec&, const TaskInput&)> startTask;
    std::function<void(const QString&, const QString&, bool)> placeDraft;
    std::function<void(const QString&, const QString&, const QJsonObject&, bool)> diagnosis;
    std::function<void(const QJsonObject&, const QString&)> documentStyle, presentationStyle;
    std::function<bool(const QJsonObject&, const QString&)> sheetStyle;
    std::function<void(const QJsonObject&, int, bool)> defaultStyle;
    std::function<void(const QList<PlannedEdit>&, const QString&)> previewPresentation;
    std::function<void(const QString&, const QString&, const QList<PlannedEdit>&, const QString&)> plan;
    std::function<void(const QString&, int)> planTable;
};

class AssistantCoordinator final : public QObject {
public:
    AssistantCoordinator(LocalAssistant* assistant, AssistantHost host, QObject* parent = nullptr);
    bool hasAiModel() const;
    QString groundMaterial() const;
    void askLocalAi(const QString& text, bool justCreatedDocument = false);
    void runQuickAction(const QString& id);
    void runAssistantRules(const QString& text);
    void handleProposedCommand(const AssistantCommand& command);
    void handleProposedCommands(const QList<AssistantCommand>& commands);
    void rebindDocument();

private:
    using Actions = AssistantHost::Actions;
    using Done = AssistantHost::Done;
    QString documentKey() const { return m_host.documentKey(); }
    void readForAssistant(const QString& name, Done done, const QJsonObject& args = {});
    void showCard(const QString& title, const QString& text, const Actions& actions, bool ok = true);
    void showConfirmation(const AssistantCommand& command, const Actions& actions);
    void askWithContext(const QString& text, bool requireContent, bool justCreatedDocument = false);
    void requestDesign(const QString& id);
    void advance();
    void executeNext();
    void report(const CommandOutcome& result);
    void cancelRemaining(const QString& code, const QString& message);
    void checkBeautifyResult(const QString& key, const QString& conversation, int appliedWrites,
                             int beforeHeadings, const QStringList& beforeHeadingIds, int beforePages);
    void undoSteps(const QString& key, int remaining);
    bool active() const;
    bool sameDocument() const;
    std::function<void()> choice(std::function<void()> action);

    LocalAssistant* m_localAi;
    AssistantHost m_host;
    QString m_slideMaterial, m_documentMaterial, m_slidePromptKey, m_slidePrompt;
    QString m_document, m_conversation;
    enum class Mode { Preview, All, Step };
    struct Step {
        AssistantCommand command;
        CommandOutcome validation;
        bool write = false;
        QString adjustmentNote;
        QJsonArray clampedParams;
        bool autoReceipt = false;
        QString strippedNotice;
    };
    QList<Step> m_steps;
    Mode m_mode = Mode::Preview;
    quint64 m_batch = 0, m_choice = 0;
    bool m_bound = false;
    bool m_justCreatedDocument = false;
    bool m_beautifyTurn = false;
    int m_beautifyHeadingsBefore = -1;
    int m_beautifyPagesBefore = 0;
    int m_beautifyAppliedWrites = 0;
    QStringList m_beautifyHeadingIdsBefore;
};

} // namespace openoffice
