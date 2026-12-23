#pragma once

#include "assistant/assistant_commands.h"
#include "assistant/conversation_store.h"
#include "assistant/local_assistant.h"

#include <QElapsedTimer>
#include <QPair>
#include <QPointer>
#include <QWidget>

#include <functional>

class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QPushButton;
class QScrollArea;
class QTimer;
class QVBoxLayout;
class QVariantAnimation;

namespace openoffice {

class SendButton;
class Spring2DAnimator;

// The assistant is a floating ball: a small translucent window owned by the
// main window, so it floats above the embedded editor. Drag it anywhere on the
// document page; it stays where it is dropped (dropped outside, it springs back
// to the page edge) and keeps that relative spot as the window resizes. Click
// it to open a capsule for
// typing; replies appear as bubbles above the capsule. Between them sits a bar
// of quick actions the window chooses for the moment (rework the selection,
// read the whole document, draft something). Slash commands become commands
// of the assistant interface; other text goes to the local AI (see
// LocalAssistant) through freeTextSubmitted. Execution belongs to the window.
class AssistantBall final : public QWidget {
    Q_OBJECT

public:
    explicit AssistantBall(QWidget* anchor);

    void setBallVisible(bool visible); // the toolbar toggle
    // Docked: the same assistant as a panel down the right side of the window (the window
    // keeps that strip free for it and sets it as the area), always open. Floating: the ball.
    void setDocked(bool docked);
    bool docked() const { return m_docked; }
    // The region the ball lives in (the document page); default: the window's central widget.
    void setArea(QWidget* area) { m_area = area; }
    void followAnchor();               // keep the relative position as the window moves
    void expand();
    void collapse();
    bool expanded() const { return m_expanded; }
    void setDarkTheme(bool dark);
    void refreshMotion();
    void setWorking(bool working);
    bool working() const { return m_working; }
    // While the local AI works, the send button becomes a stop button.
    void setStoppable(bool stoppable);
    bool stoppable() const { return m_stoppable; }
    void requestStop(); // test/automation seam: like clicking the stop button
    // Shown under "正在思考…" when an answer is slow to start.
    void showWritingProgress(int chars);
    void setWaitHint(const QString& hint) { m_waitHint = hint; }
    void showOutcome(const AssistantCommand& command, const CommandOutcome& outcome);
    // Test/automation seam: exactly like typing the text and pressing Enter.
    void submitText(const QString& text);
    int messageCount() const { return m_messageCount; }
    QString lastMessageText() const { return m_lastMessageText; }

    // A reply card with buttons (setup steps, "run this?" confirmations).
    // Each button works once; afterwards the card's buttons are disabled.
    using CardAction = QPair<QString, std::function<void()>>;
    void showSuccess(const QString& title, const QString& text);
    void showCard(const QString& title, const QString& text, const QList<CardAction>& actions, bool ok = true);
    // A card whose body is formatted (a preview of what goes into the document: tables,
    // headings, lists), given as the HTML markdownToHtml writes for bubbles.
    void showRichCard(const QString& title, const QString& html, const QList<CardAction>& actions, bool ok = true);
    // A streamed reply from the local AI; markdown replies are shown formatted.
    void beginReply(const QString& title, bool markdown = false);
    void appendReply(const QString& text);
    void replaceReply(const QString& text); // e.g. a progress line that updates in place
    void endReply(const QString& text, bool ok);
    // Ends the reply with buttons. "once" buttons exclude each other: after one
    // is used they are all disabled; the others (such as 复制) stay.
    struct ReplyAction {
        QString title;
        std::function<void()> run;
        bool once = true;
    };
    void endReply(const QString& text, bool ok, const QList<ReplyAction>& actions);
    // A formatted card (HTML as markdownToHtml writes for bubbles) with reply buttons.
    void showRichReply(const QString& title, const QString& html, const QList<ReplyAction>& actions);
    // One line about the local AI in the welcome block, plus the input hint.
    void setReplyName(const QString& name) { m_replyName = name; }
    void setStatus(const QString& text, bool ready);

    // The quick-action bar: a line saying what the actions work on, and chips.
    struct QuickAction {
        QString id;
        QString title;
    };
    void setWelcomeExamples(const QStringList& examples);
    bool clickCardAction(const QString& title);
    QStringList overflowActionLabels() const;
    void setQuickActions(const QString& context, const QList<QuickAction>& actions);
    QStringList quickActionIds() const;
    QString quickContext() const;
    void triggerQuickAction(const QString& id); // test/automation seam: like clicking the chip
    // Drafting: the next text the person sends is the brief for this template.
    void setDraftMode(const QString& id, const QString& title, const QString& placeholder);
    QString draftMode() const { return m_draftId; }
    // A bubble for what the person asked by clicking a quick action.
    void addRequest(const QString& text);

    // Proofreading results: each fix has its own button, plus "全部改正".
    struct CorrectionItem {
        QString original;
        QString corrected;
        QString reason;
    };
    // intro: the line above the list; empty: "找到 N 处可能的问题…" (for fixes).
    void showCorrections(const QString& title, const QList<CorrectionItem>& items, const QString& intro = QString(), bool slidePlan = false,
                         std::function<void()> changeStyle = {});
    // The model list (the button left of 新对话): its groups, and the label of the model in use.
    void setModelChoices(const QList<ModelChoice>& choices, const QString& currentLabel, const QString& where = QString());
    QList<ModelChoice> modelChoices() const { return m_modelChoices; }
    QString modelButtonText() const;
    // What picking a line in the list does (test seam): modelChosen, or setupRequested for "setup".
    void chooseModel(const QString& key);
    // Opens the model list, a card in the ball's own style next to the button; returns it.
    QWidget* showModelMenu();
    // The open list's lines as shown (test seam): group headings, then "名称 · 说明" with a
    // trailing " ✓" for the model in use and " (不可用)" for lines that cannot be picked.
    QStringList modelMenuLines() const;
    void markCorrection(int index, bool ok);
    void finishAllCorrections();
    int correctionCount() const { return m_correctionButtons.size(); }

    // Conversations. Each bubble worth keeping is reported through
    // messageRecorded; the window keeps it with the conversation.
    void clearConversation(); // a new conversation: only the welcome remains
    void restoreConversation(const QList<ConversationMessage>& messages); // shown again, not reported again
    // The saved conversations, shown in place of the bubbles until one is opened or 返回.
    struct ConversationEntry {
        QString id;
        QString title;
        QString document; // the work file's name
        QString when;     // "今天 14:30"
        int messages = 0;
        bool current = false;
    };
    void showConversationList(const QList<ConversationEntry>& entries);
    void hideConversationList();
    bool conversationListShown() const { return m_listShown; }
    QStringList conversationListTexts() const; // test seam: each row's title and details
    // The "/" list above the capsule for what has been typed so far.
    QStringList slashSuggestions() const; // test seam: the words offered, in order

signals:
    void commandSubmitted(openoffice::AssistantCommand command);
    void freeTextSubmitted(QString text);
    void setupRequested();
    void opened();
    void quickActionTriggered(QString id);
    void stopRequested();
    void draftSubmitted(QString id, QString text);
    void correctionRequested(int index);
    void allCorrectionsRequested();
    void messageRecorded(openoffice::ConversationMessage message);
    // A card (status, result or question) was shown; cards are not kept with the conversation.
    void cardShown(QString title, QString text, bool ok);
    void newConversationRequested();
    void modelChosen(QString key);
    void conversationListRequested();
    void conversationOpenRequested(QString id);
    void conversationRenameRequested(QString id, QString title);
    void conversationDeleteRequested(QString id);
    void otherConversationsDeleteRequested();
    // The person asked for the panel at the right (true) or the floating ball (false).
    void dockRequested(bool docked);

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void changeEvent(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    QRect anchorArea() const;
    QPoint restingCentre() const;
    QPoint clampToArea(const QPoint& centre) const;
    QRectF ballBox() const;
    QRectF capsuleRect() const;
    QRectF historyRect() const;
    void placeAround(const QPoint& ballCentre);
    void layoutContent();
    void tick();
    void ensureTimer();
    void animateScale(qreal target);
    void submit();
    void addUserMessage(const QString& text);
    void addAssistantMessage(const QString& title, const QString& text, bool ok, const QString& quote = {}, bool rich = false, bool completed = false);
    bool m_richCard = false; // the next card's body is HTML
    QVBoxLayout* lastBubbleLayout(QWidget** bubble) const;
    void addButtons(const QList<ReplyAction>& actions);
    void rebuildQuickActions();
    void appendMessage(QWidget* row);
    void setMessageFlow(bool upward);
    void applyStyle();
    void updateSendState();
    void record(const QString& role, const QString& title, const QString& text, bool ok, bool markdown = false);
    void updateSlashList();
    void placeSlashList();
    void acceptSlash(bool run);

    QPointer<QWidget> m_anchor;
    QPointer<QWidget> m_area;
    QWidget* m_content = nullptr; // capsule input and messages; fades with expansion
    void followBottom();
    bool m_followBottom = true;
    QVariantAnimation* m_scrollAnimation = nullptr;
    QScrollArea* m_scroll = nullptr;
    QVBoxLayout* m_messages = nullptr;
    QWidget* m_welcome = nullptr;
    QWidget* m_actionBar = nullptr;
    QLabel* m_actionContext = nullptr;
    QVBoxLayout* m_actionRows = nullptr;
    QString m_quickContext;
    QList<QuickAction> m_quickActions;
    QString m_draftId;
    QString m_draftTitle;
    QString m_idlePlaceholder;
    bool m_replyMarkdown = false;
    bool m_stoppable = false;
    QString m_waitHint;
    QTimer* m_waitTimer = nullptr;
    QElapsedTimer m_replyClock;
    void updateWaitText();
    QPointer<QWidget> m_thinking; // the hopping dots while an answer has not started
    void endThinking();
    QList<QPointer<QPushButton>> m_correctionButtons;
    QPointer<QWidget> m_slideActions;
    QPointer<QPushButton> m_correctionAll;
    bool m_slidePlan = false;
    bool m_runningAllCorrections = false;
    QLineEdit* m_input = nullptr;
    SendButton* m_send = nullptr;
    bool m_restoring = false;     // bubbles shown again from a saved conversation are not reported
    QWidget* m_messagesPage = nullptr; // the bubbles, kept while the conversation list is shown
    QWidget* m_listPage = nullptr;
    QVBoxLayout* m_listRows = nullptr;
    bool m_listShown = false;
    QPushButton* m_newConversation = nullptr;
    QPushButton* m_history = nullptr;
    QPushButton* m_modelButton = nullptr;
    void fitContext(); // the context line, elided to what its row leaves
    QList<ModelChoice> m_modelChoices;
    QPointer<QWidget> m_modelMenu;
    QListWidget* m_slashList = nullptr;
    QTimer* m_timer = nullptr;
    QElapsedTimer m_clock;
    QVariantAnimation* m_expandAnimation = nullptr;
    Spring2DAnimator* m_scaleAnimation = nullptr;
    Spring2DAnimator* m_snapAnimation = nullptr;
    QMetaObject::Connection m_expandFinished;

    bool m_docked = false;
    QPushButton* m_dockButton = nullptr;  // 停靠 (on the floating panel)
    QWidget* m_dockHeader = nullptr;      // title and 浮出 (on the docked panel)
    bool m_dockRight = true; // capsule grows toward the page centre: left when the ball is on the right
    bool m_openUp = true;    // capsule below the replies; false near the top: replies below
    QPointF m_position{0.94, 0.86}; // ball centre as a fraction of the area's width and height
    bool m_expanded = false;
    qreal m_progress = 0;    // 0 collapsed .. 1 fully open (spring may overshoot)
    bool m_dark = false;
    bool m_working = false;
    bool m_hover = false;
    bool m_pressed = false;
    bool m_dragging = false;
    QPoint m_pressGlobal;
    QPoint m_pressOffset;
    Spring2DAnimator* m_jelly = nullptr;
    QPoint m_dragSample;
    QElapsedTimer m_dragClock;
    qreal m_dragAngle = 0, m_stretch = 1, m_squash = 1;
    qreal m_scale = 1.0;
    qreal m_time = 2.4;
    qreal m_energy = 0;
    qreal m_ring = 0;
    int m_messageCount = 0;
    QString m_lastMessageText;
    QLabel* m_caption = nullptr;
    QPointer<QWidget> m_replyRow;
    QPointer<QLabel> m_replyBody;
    QString m_replyName = QStringLiteral("助手");
    QString m_replyHeading;
    QPointer<QLabel> m_replyTitle;
    QString m_replyText;
};

} // namespace openoffice
