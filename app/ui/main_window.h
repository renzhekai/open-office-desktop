#pragma once

#include "assistant/assistant_commands.h"
#include "assistant/assistant_tasks.h"
#include "assistant/conversation_store.h"
#include "assistant/document_style.h"
#include "ui/relocation.h"

#include <QPointer>
#include <QTemporaryDir>
#include <memory>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QMainWindow>
#include <QString>
#include <QStringList>

#include <functional>

class QAction;
class QCloseEvent;
class QVariantAnimation;
class QDragEnterEvent;
class QDropEvent;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QTimer;
class QToolBar;
class QToolButton;
class QAbstractButton;
class QPrinter;
class QUrl;
class QVBoxLayout;

namespace openoffice {

class AssistantBall;
class CreateCard;
class AiSettingsDialog;
class McpServer;
class LocalAssistant;
class OfficeEngine;
enum class DocumentKind;
enum class EditorAction;
enum class EngineOperation;
struct EngineResult;
struct WritingFeel;

// Links clicked in a document: web and mail links open; a document, picture or
// folder on this computer opens only after asking; anything else is refused
// (programs, scripts, installers, network shares, other schemes).
enum class LinkDecision { Open, Ask, Refuse };
LinkDecision linkDecision(const QUrl& url);

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(OfficeEngine* engine, QWidget* parent = nullptr);

    // Selection reads file metadata only. Opening is a separate engine operation.
    void selectDocument(const QString& path);
    QString selectedDocumentPath() const { return m_selectedPath; }
    bool documentOpened() const { return m_documentOpened; }
    bool darkTheme() const { return m_darkTheme; }
    // Test seam: replaces the save file dialog. Returns the chosen path or an
    // empty string for cancel.
    using SaveDestinationChooser = std::function<QString(const QString& suggestedPath, DocumentKind kind)>;
    void setSaveDestinationChooser(SaveDestinationChooser chooser) { m_saveDestinationChooser = std::move(chooser); }
    // Test seams for what the editor asks the window (no system dialog opens): files
    // to insert (an empty list cancels), an export destination (empty cancels), the
    // printer set-up (false cancels), and a link that may be opened (in place of the
    // question for a local file and of opening it; askFirst: a local file).
    using OpenFilesChooser = std::function<QStringList(const QString& filter, bool multiple)>;
    void setOpenFilesChooser(OpenFilesChooser chooser) { m_openFilesChooser = std::move(chooser); }
    using ExportDestinationChooser = std::function<QString(const QString& suggestedPath, const QString& format)>;
    void setExportDestinationChooser(ExportDestinationChooser chooser) { m_exportDestinationChooser = std::move(chooser); }
    using PrintSetup = std::function<bool(QPrinter* printer, int pageCount, int currentPage)>;
    void setPrintSetup(PrintSetup setup) { m_printSetup = std::move(setup); }
    using LinkOpener = std::function<void(const QUrl& url, bool askFirst)>;
    void setLinkOpener(LinkOpener opener) { m_linkOpener = std::move(opener); }
    // Development: a test window placed off the screens stays there in a slideshow
    // (only the window's own bars hide) instead of going full screen on a monitor.
    void setSlideshowKeepsWindowPlace(bool keep) { m_slideshowKeepsPlace = keep; }
    bool slideshowActive() const { return m_slideshow; }
    // Ends the editor's slideshow from the window (it left full screen another way).
    void endSlideshow();
    // What the editor asked and how it ended (insert files, export, print, slideshow,
    // links), newest last, for the MCP test tools. Paths and links stay in memory only.
    QJsonArray editorRequestLog() const { return m_editorRequestLog; }
    // The 写作手感 switches of 常规与外观 (each on unless turned off) and reduced
    // motion, as the editor gets them; applyWritingFeel reads them again and passes
    // them on (the settings switches and the MCP test tool call it).
    WritingFeel writingFeel() const;
    void applyWritingFeel();
    // Assistant interface: runs one schema-checked command (from the panel, or
    // later a model/MCP client). The outcome is shown in the panel and logged.
    void runAssistantCommand(const AssistantCommand& command);
    // Metadata-only JSON lines (time, source, command, result code); never the
    // inserted or selected text. Empty disables the file log.
    void setAssistantJournalPath(const QString& path) { m_assistantJournalPath = path; }
    // "本地 AI 设置": engine, program location (迁移), models (download, use, delete), Ollama option.
    void configureMcp(const QString& profile, int port = -1, bool test = false);
    AiSettingsDialog* openAiSettings();
    // 迁移: asks where to, checks it, then closes normally; main() starts the move
    // once the program has exited (relocationPlan()). The chooser is a test seam.
    using FolderChooser = std::function<QString(const QString& start)>;
    void setRelocationFolderChooser(FolderChooser chooser) { m_relocationFolderChooser = std::move(chooser); }
    void relocateApplication();
    RelocationPlan relocationPlan() const { return m_relocation; }
    // Conversations with the assistant are kept in this folder (the profile's
    // "conversations"); without one they live only while the window is open.
    // Each start of the program, and each other document, begins a new one.
    void setConversationFolder(const QString& folder) { m_conversations = ConversationStore(folder); }
    const Conversation& conversation() const { return m_conversation; } // test seam
    // For the MCP server (app/ui/mcp_server.*): commands from another program, and what
    // its test tools need to drive and watch the assistant like a person would.
    void runExternalCommand(const AssistantCommand& command, std::function<void(const CommandOutcome&)> done)
    {
        runAssistantCommand(command, std::move(done), true);
    }
    AssistantBall* assistantBall() const { return m_assistantBall; }
    LocalAssistant* localAssistant() const { return m_localAi; }
    bool documentBusy() const { return m_pendingRequestId != 0 || m_waitingForSavedState; }
    // Anything the assistant has started and not finished: a command, a queued read,
    // a request waiting for the local AI to be detected or started, or an answer.
    bool assistantBusy() const;
    QString lastTaskAnswer() const { return m_lastTaskAnswer; } // the model's raw answer, for tests
    // The style pack this document's drafts went in with (empty: none yet).
    QString documentStyleId() const { return m_documentStyles.value(documentKey()); }
    // Test seam: the style pack this document's drafts and sheet plans go in with, as if the
    // person had chosen it (an id that is not a pack: none). False for an unknown id.
    bool setDocumentStyleId(const QString& id)
    {
        if (!findStylePack(id)) {
            m_documentStyles.remove(documentKey());
            return false;
        }
        m_documentStyles.insert(documentKey(), id);
        return true;
    }
    QString openedDocumentPath() const { return m_openedPath; }

protected:
    void closeEvent(QCloseEvent* event) override;
    // A document dropped on the window (outside the editor) opens.
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    // The assistant ball is a separate floating window: keep it with this one.
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void moveEvent(QMoveEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void buildActions();
    void buildInterface();
    void chooseDocument();
    void openSelectedDocument();
    void createDocument(DocumentKind kind);
    void saveDocument();
    void saveDocumentAs();
    void answerSaveDestination(const QString& suggestedPath, DocumentKind kind);
    // The editor's other requests (插入图片, 导出, 打印, 放映, 链接) and the window's own
    // 打印 / 导出为 PDF menu items.
    void runEditorAction(EditorAction action);
    void answerOpenFiles(const QString& filter, bool multiple);
    void answerExportDestination(const QString& suggestedPath, const QString& format);
    void handleExportFinished(const EngineResult& result, const QString& path);
    bool exportSavedConditionalSheet();
    bool m_sheetRulesChanged = false;
    QByteArray m_savedSheetHash;
    void answerPrint(QPrinter* printer, int pageCount, int currentPage, bool systemDialog);
    void handlePrintFinished(const EngineResult& result);
    void setSlideshow(bool active);
    void openLink(const QString& text);
    void logEditorRequest(QJsonObject entry);
    void openToolbox(QString action);
    void openAssistantFromEditor(); // 问 AI on the editor's selection toolbar
    QString chooseSaveDestination(const QString& suggestedPath, DocumentKind kind, const QString& caption);
    bool attachEditorView();
    void returnHome();
    bool prepareReplacement(const std::function<void()>& retry, bool& discardChanges);
    void runReplaceAfterSave();
    void updateAssistantVisibility(); // the ball shows with an open document page
    void updateAssistantWorking();
    void askLocalAi(const QString& text);
    void showLocalAiCard();
    void handleProposedCommand(const AssistantCommand& command);
    QString documentContext() const;
    QString currentDocumentName() const;
    // What a free question is asked with: the document's text and the selection.
    QString assistantContext(const QString& documentText, const QString& selection) const;
    using CommandDone = std::function<void(const CommandOutcome&)>;
    // done receives the outcome instead of the model; quiet commands show no bubble.
    void runAssistantCommand(const AssistantCommand& command, CommandDone done, bool quiet, const QJsonObject& bodyFormat = {}, bool replaceAll = false);
    void readForAssistant(const QString& name, CommandDone done, const QJsonObject& arguments = {}); // a quiet read for the AI
    void whenLocalAiReady(std::function<void()> action, bool allowRules = false);
    void refreshQuickActions(); // reads the selection, then offers the matching actions
    void showQuickActionsFor(const QString& selection);
    void runQuickAction(const QString& id);
    QString previousDraft() const;
    void placeDraft(const QString& key, const QString& text, bool replace, const QJsonObject& layout = {});
    void startTask(const TaskSpec& spec, const TaskInput& input);
    void finishTask(const QString& id, const QString& text, bool ok, const QString& error);
    void applyCorrection(int index, std::function<void(bool)> done);
    void applyRemainingCorrections(int fixed);
    void startHostCommand(const AssistantCommand& command, EngineOperation expected,
                          const std::function<void()>& action, CommandDone done, bool quiet);
    void finishAssistantCommand(const AssistantCommand& command, const CommandOutcome& outcome,
                                const CommandDone& done = {}, bool quiet = false);
    void handleEditorCommandFinished(quint64 requestId, const EngineResult& result, const QJsonObject& value);
    quint64 beginRequest(EngineOperation operation);
    void handleRequestAccepted(const EngineResult& result);
    void handleOperationFinished(quint64 requestId, EngineOperation operation,
                                 const EngineResult& result, const QString& path, DocumentKind kind);
    void resetCloseAfterSave();
    void awaitSavedState();
    void updateDocumentTitle();
    void refreshCapabilities();
    void applyTheme();
    void showFeedback(const QString& message, bool error = false);
    void showAbout();
    void refreshRecentDocuments(); // the home page's 最近使用: real documents only
    void setRailCollapsed(bool collapsed, bool animate);
    QFrame* m_sidebar = nullptr;
    QList<QPushButton*> m_railButtons; // text when wide, icon only when narrow
    QList<QWidget*> m_railWideOnly;    // brand, section label, footnote
    QPushButton* m_railToggle = nullptr;
    bool m_railCollapsed = false;
    bool m_railChosen = false; // the person collapsed or widened it: no more automatic changes
    QList<CreateCard*> m_createCards;
    QLineEdit* m_recentSearch = nullptr;
    QFrame* m_recoveryBanner = nullptr;
    QLabel* m_recoveryLabel = nullptr;
    QStringList m_recoveryDrafts;
    void restoreLatestDraft();
    QWidget* m_recentBox = nullptr;
    QVBoxLayout* m_recentLayout = nullptr;
    QFrame* m_selectionCard = nullptr;
    QFrame* m_engineBanner = nullptr;
    QPushButton* m_aiStatusPill = nullptr;
    QVariantAnimation* m_dockWidth = nullptr;
    bool m_homeShown = false;
    void animateHomeCards();
    QWidget* m_dockSpace = nullptr; // the strip on the right the docked assistant covers
    void setAssistantDocked(bool docked);
    // The top bar: the document's own buttons show only while there is a document.
    QList<QAction*> m_documentBarActions;
    QAction* m_undoAction = nullptr;
    QAction* m_redoAction = nullptr;
    QAction* m_settingsAction = nullptr;
    QToolButton* m_brandButton = nullptr;
    void updateTopBar();
    bool m_integratedTitle = false;
    QWidget* m_captionSpace = nullptr;
    QToolBar* m_topBar = nullptr;
    void applyTitleBar();
    void updateCaptionSpace();
    bool event(QEvent* event) override;
#ifdef Q_OS_WIN
    WId m_frameHandle = 0;
    bool m_frameDark = false;
    QAbstractButton* m_maximizeButton = nullptr;
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override;
#endif

    OfficeEngine* m_engine;
    QAction* m_selectFileAction = nullptr;
    QAction* m_openDocumentAction = nullptr;
    QAction* m_saveDocumentAction = nullptr;
    QAction* m_saveAsAction = nullptr;
    QAction* m_printAction = nullptr;
    QAction* m_exportPdfAction = nullptr;
    QAction* m_editorPageAction = nullptr;
    QAction* m_assistantAction = nullptr;
    AssistantBall* m_assistantBall = nullptr;
    LocalAssistant* m_localAi = nullptr;
    bool m_allowRules = false;
    std::function<void()> m_whenReady; // asked while the local AI was still being detected
    bool m_cardOnNextState = false; // show the local AI card once detection settles
    bool m_downloadShown = false;
    AssistantCommand m_assistantCommand;       // the command now running
    quint64 m_assistantEditorRequest = 0;      // editor command awaiting completion
    quint64 m_assistantHostRequest = 0;        // host open/save/create awaiting completion
    QString m_assistantJournalPath;
    CommandDone m_assistantDone;      // receives the running editor or host command's outcome, if set
    bool m_assistantQuiet = false;    // the running editor or host command shows no bubble
    QList<std::function<void()>> m_assistantQueue; // waits behind a quiet read (or a quiet read waits)
    QString m_lastTaskId;             // the latest office task and what it worked on
    TaskInput m_lastTaskInput;
    // The latest list of one-by-one edits (proofreading fixes or a table plan): each
    // is one command, applied alone or in order by "全部改正", each its own undo step.
    QList<AssistantCommand> m_edits;
    QString m_editsTitle;
    QList<int> m_correctionState;     // 0 not applied, 1 applied, 2 failed
    // The table a "修改表格" plan is for, as it was read.
    TableGrid m_planGrid;
    int m_planTable = 0;
    QString m_lastTaskAnswer;
    QString m_planRequest;              // what the person asked for that table
    QList<TableFormula> m_planFormulas; // its arithmetic, as the program found it
    void planTableChanges(const QString& request, int table);
    void showTablePlan(const QList<PlannedEdit>& plan); // the checked plan, change by change
    // Any list of one-by-one changes (a table plan, a format plan): 改 each, or 全部改正.
    void showPlan(const QString& title, const QString& nothingToDo, const QList<PlannedEdit>& plan, const QString& intro = QString());
    // "帮我优化一下样式": the program's default style for one table, every table or the document.
    void offerDocumentStyle(const QJsonObject& outline, const QString& request, int choice = 0);
    void applyDocumentStyle(QList<PlannedEdit> edits, const QString& packId, const QString& key, int done = 0);
    void offerDefaultStyle(const QJsonObject& outline, int table, bool allTables);
    // "美化表格" in a spreadsheet: the program's plan in the style the weights choose.
    void offerPresentationStyle(const QJsonObject& read, const QString& text, const QString& selected = {});
    void previewPresentation(QList<PlannedEdit> plan, const QString& style);
    QString m_slideMaterial;
    QString m_slidePromptKey;
    QString m_slidePrompt;
    bool offerSheetStyle(const QJsonObject& read, const QString& text, const QString& selected = {});
    void applySheetPlan(const SheetWishPlan& plan, const QString& key, const QString& sheet, int index = 0);
    // The model list: kept up to date; a pick switches (cloud services: asked once first).
    void updateModelList();
    void switchModel(const QString& key);
    void applyModelSwitch(const QString& key);
    QList<PlannedEdit> m_pendingPlan; // the plan while the table's words are proofread
    // A draft's look: the style packs scored for it (weights: prior, scene, preference,
    // exploration), the model's pick among the best, and the pack a document keeps once a
    // draft went in (later inserts there use it too).
    QList<PlannedEdit> m_styleTargets;
    bool m_designing = false;
    QString m_draftText;
    QString m_draftTask;
    TaskInput m_draftInput;              // what the draft was written from (for 重写)
    QMap<QString, double> m_draftScenes; // what the draft is for (the style profile files signals under it)
    QList<ScoredStyle> m_draftScores;    // every pack the person did not set to 不用, scored for this draft
    QList<ScoredStyle> m_styleCandidates; // the ones the model chooses from
    QStringList m_draftShown;            // packs shown for this draft: 换个风格 moves on
    QHash<QString, QString> m_documentStyles; // document -> style pack id
    DocumentStyle m_currentStyle;        // what currentDocumentStyle() points to
    void offerDraftStyle();
    void showDraftStyle(const StylePack* pack, const QString& why);
    const DocumentStyle* currentDocumentStyle(); // nullptr: no draft went into this document yet
    QString documentKey() const;
    void routeTypedRequest(const QString& text, const QString& documentText, const QString& selection, const QString& excerpt);
    void offerDiagnosis(const QString& request, const QString& text, const QJsonObject& outline, bool truncated);
    void confirmDraft(const QString& request, const QString& genre);
    void rememberPreview(const QString& kind, const QString& fact);
    void rememberEdit(const AssistantCommand& command, bool replaceAll, const QJsonObject& value = {});
    bool m_replacingDocument = false;
    bool m_speedAdviceShown = false;  // the "slow model" card appears once per session
    bool setMcpEnabled(bool enabled);
    McpServer* m_mcp = nullptr;
    QString m_endpoint;
    int m_mcpPort = -1;
    bool m_mcpTest = false;
    std::unique_ptr<QTemporaryDir> m_pdfTemp;
    QString m_pdfTarget;
    bool m_pdfOverwrite = false;
    CommandDone m_pdfDone;
    QPointer<AiSettingsDialog> m_aiSettings;
    QString waitHint() const;
    void adviseIfSlow();
    QAction* m_createTextAction = nullptr;
    QAction* m_createSpreadsheetAction = nullptr;
    QAction* m_createPresentationAction = nullptr;
    QAction* m_themeAction = nullptr;
    QAction* m_homeAction = nullptr;

    QStackedWidget* m_workspace = nullptr;
    QWidget* m_homePage = nullptr;
    QWidget* m_editorPage = nullptr;
    QVBoxLayout* m_editorLayout = nullptr;
    QWidget* m_editorView = nullptr;
    QLabel* m_engineStatusLabel = nullptr;
    QLabel* m_engineDescriptionLabel = nullptr;
    QLabel* m_buildStatusLabel = nullptr;
    QLabel* m_attributionLabel = nullptr;
    QLabel* m_selectedNameLabel = nullptr;
    QLabel* m_selectedPathLabel = nullptr;
    QLabel* m_selectedInfoLabel = nullptr;
    QLabel* m_selectionStateLabel = nullptr;
    QLabel* m_feedbackLabel = nullptr;
    QLabel* m_editorTitleLabel = nullptr;
    QLabel* m_editorFeedbackLabel = nullptr;
    QPushButton* m_openButton = nullptr;
    QTimer* m_closeAfterSaveTimer = nullptr;

    QString m_selectedPath;
    QString m_openedPath;
    QString m_untitledTitle;  // Display name of a created document until its first save.
    QString m_pendingTitle;
    QHash<int, int> m_untitledCounts; // Per DocumentKind, like Word's 文档1/文档2.
    DocumentKind m_openedKind;
    QJsonObject m_sheetRead; // the sheet as last read for the model (to check the columns it chooses)
    SaveDestinationChooser m_saveDestinationChooser;
    OpenFilesChooser m_openFilesChooser;
    ExportDestinationChooser m_exportDestinationChooser;
    PrintSetup m_printSetup;
    LinkOpener m_linkOpener;
    QString m_lastInsertFolder; // where the last inserted picture came from
    QJsonArray m_editorRequestLog;
    QElapsedTimer m_lastLink;   // links opened in a burst (a macro) are dropped
    bool m_slideshow = false;
    bool m_slideshowKeepsPlace = false;
    bool m_slideshowWasMaximized = false;
    FolderChooser m_relocationFolderChooser;
    RelocationPlan m_relocation; // set once the person confirmed; cleared if closing fails
    void dropRelocation();
    ConversationStore m_conversations;
    Conversation m_conversation;
    void startConversation(); // empty, about the current document; the old one stays in 历史
    void recordConversationMessage(const ConversationMessage& message);
    void saveConversation();
    void showConversations();
    void openConversation(const QString& id);
    void renameConversation(const QString& id, const QString& title);
    void deleteConversation(const QString& id);
    void followDocumentWithConversation(EngineOperation operation, const QString& previousPath);
    std::function<void()> m_replaceAfterSave; // Open/Create to resume after a confirmed save.
    bool m_documentOpened = false;
    bool m_documentModified = false;
    bool m_closeAfterSave = false;
    bool m_waitingForSavedState = false;
    bool m_editorPausedForClose = false;
    bool m_editorWasEnabledBeforeClose = true;
    bool m_returningHome = false;
    bool m_closeHandshakeCompleted = false;
    quint64 m_nextRequestId = 0;
    quint64 m_pendingRequestId = 0;
    EngineOperation m_pendingOperation;
    bool m_darkTheme = false;
};

} // namespace openoffice
