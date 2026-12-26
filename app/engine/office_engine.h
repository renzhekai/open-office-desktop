#pragma once

#include <QJsonObject>
#include <QList>
#include <QMetaType>
#include <QObject>
#include <QPair>
#include <QPrinter>
#include <QString>
#include <QStringList>

class QWidget;

namespace openoffice {

enum class DocumentKind {
    Text,
    Spreadsheet,
    Presentation,
    Pdf,
    Unknown
};

enum class EngineOperation {
    Open,
    Save,
    Create,
    Close
};

// Features of the embedded editor the window also offers from its own menu.
enum class EditorAction {
    Print,     // the editor's print panel; the print itself comes back as printRequested
    ExportPdf  // a PDF copy; its destination comes back as exportDestinationRequested
};

struct EngineCapabilities {
    bool available = false;
    bool open = false;
    bool edit = false;
    bool save = false;
    bool create = false;
    // Save to a path other than the current one, including the first save of a
    // new document that has no path yet.
    bool saveAs = false;
};

// 创作手感 of the editors. Text documents — typing: new characters emerge, deleted
// ones fade, the caret glides and the selection follows the mouse smoothly; toolbar:
// a small bar over selected text (bold, italic, underline, headings, 问 AI);
// markdown: "# ", "## ", "### " and "> " typed at the start of an empty paragraph
// turn it into a heading or quote (one undo step); focus: everything but the current
// paragraph is dimmed; typewriter: while typing, the line stays near the middle.
// motion: the spreadsheet selection frame springs to its cells and presentations
// bring a slide in with a short fade and slide. reducedMotion turns all motion off.
struct WritingFeel {
    bool typing = true;
    bool toolbar = true;
    bool markdown = true;
    bool focus = false;
    bool typewriter = false;
    bool motion = true;
    bool reducedMotion = false;
};
inline bool operator==(const WritingFeel& a, const WritingFeel& b)
{
    return a.typing == b.typing && a.toolbar == b.toolbar && a.markdown == b.markdown && a.focus == b.focus
        && a.typewriter == b.typewriter && a.motion == b.motion && a.reducedMotion == b.reducedMotion;
}
inline bool operator!=(const WritingFeel& a, const WritingFeel& b) { return !(a == b); }

struct EngineResult {
    // For request* return values, ok means accepted for asynchronous execution,
    // not completed. In operationFinished, ok means the operation completed.
    bool ok = false;
    QString code;
    QString message;
};

// Classifies an existing, readable regular file by extension only. This does
// not parse the file, establish format validity, or imply engine support.
DocumentKind classifyDocument(const QString& path);
// Classifies a file name by extension only; the file need not exist (for
// example a save destination chosen by the user).
DocumentKind classifyFileName(const QString& path);
// Page ranges such as "1-3, 5" (1-based, inclusive), clipped to pageCount. Empty when
// the text names no page inside the document or is malformed.
QList<QPair<int, int>> parsePageRanges(const QString& text, int pageCount);
// Where the editor keeps unsaved work for a profile. Normally <profile>/data/recover; for a
// profile deep in the file system a short folder of this Windows user, because the converter
// writes damaged charts once its paths pass 260 characters (B-141-5).
QString recoveryFolder(const QString& profile);

// A session owned by the application, not a launcher for another office app.
// An implementation must advertise only operations it can actually perform.
class OfficeEngine : public QObject {
    Q_OBJECT

public:
    explicit OfficeEngine(QObject* parent = nullptr);
    ~OfficeEngine() override = default;

    virtual EngineCapabilities capabilities() const noexcept = 0;
    virtual bool documentModified() const noexcept { return false; }
    virtual bool needsCloseHandshake() const noexcept { return false; }
    // Kinds requestCreate can actually produce. The default keeps the meaning
    // of capabilities().create for engines that create every kind.
    virtual bool canCreate(DocumentKind kind) const noexcept
    {
        return capabilities().create && kind != DocumentKind::Unknown;
    }

    // The caller supplies a unique request ID before calling. Rejected requests
    // produce no completion event. For each accepted request the backend must
    // post exactly one operationFinished event after the call has returned.
    // Native worker/CEF events must be marshalled to the QObject's thread.
    // A failed operation must preserve the current path and modified state.
    // An Open that completes with "opened_read_only" or "opened_in_use" is a real document, but it
    // cannot be saved over its own file for now; the message says so.
    // Open/Create replace the current document only after the new one is
    // confirmed; discardCurrentChanges states that the user chose to drop
    // unsaved changes of the document being replaced. A Create title is the
    // display name of the new document until it is saved, not a file path.
    // requestSave to a different path is Save As; the session then continues
    // with the saved file.
    virtual EngineResult requestOpen(quint64 requestId, const QString& path,
                                     bool discardCurrentChanges) = 0;
    virtual EngineResult requestSave(quint64 requestId, const QString& path) = 0;
    virtual EngineResult requestCreate(quint64 requestId, DocumentKind kind, const QString& title,
                                       bool discardCurrentChanges) = 0;
    // Writes the unsaved changes to the recovery folder; the document itself stays as it is.
    virtual void flushRecovery() {}
    // Opens a draft an earlier session left behind (a folder in recoveryFolder()). It completes as
    // an Open with the code "recovered" and no path: the first save asks where to put the document.
    virtual EngineResult requestRecovery(quint64, const QString&) { return {false,"unsupported","恢复不可用"}; }
    // Answers saveDestinationRequested without saving. Engines without
    // editor-initiated save dialogs ignore it.
    virtual void cancelSaveDestination() {}
    // Follows the window's light/dark appearance inside the embedded editor
    // (its interface theme and, when dark, a dimmed document page). Display
    // only: the document file is never changed. Engines without one ignore it.
    virtual void setEditorAppearance(bool dark) { Q_UNUSED(dark); }
    // Applies to every text document loaded now or later. Engines without an
    // embedded text editor ignore it.
    virtual void setWritingFeel(const WritingFeel& feel) { Q_UNUSED(feel); }
    // Editor-level commands of the assistant interface (assistant_commands.h),
    // e.g. text.insert. The caller validates arguments first. The same
    // accepted/completed contract applies, but completion is reported by
    // editorCommandFinished, never by operationFinished. The default engine
    // supports none.
    virtual bool supportsEditorCommand(const QString& name) const noexcept
    {
        Q_UNUSED(name);
        return false;
    }
    virtual EngineResult requestEditorCommand(quint64 requestId, const QString& name,
                                              const QJsonObject& arguments);
    // Native backends may need to finish closing CEF before the window and its
    // editor host are destroyed. The same accepted/completed contract applies;
    // Close completions need not identify a document path or kind.
    virtual EngineResult requestClose(quint64 requestId, bool discardChanges);

    // The window's own 打印 and 导出为 PDF menu items. The editor then asks through
    // printRequested / exportDestinationRequested, as when its own menu is used.
    virtual bool supportsEditorAction(EditorAction action) const noexcept
    {
        Q_UNUSED(action);
        return false;
    }
    virtual bool triggerEditorAction(EditorAction action)
    {
        Q_UNUSED(action);
        return false;
    }
    // Answer openFilesRequested with the chosen files; an empty list cancels.
    virtual void answerOpenFiles(const QStringList& paths) { Q_UNUSED(paths); }
    // Answer exportDestinationRequested with the chosen file; an empty path cancels.
    virtual void answerExportDestination(const QString& path) { Q_UNUSED(path); }
    // Answer printRequested once its printer is set up (printer, pages, copies);
    // false cancels.
    virtual void answerPrint(bool accepted) { Q_UNUSED(accepted); }
    // Ends the editor's slideshow when the window leaves full screen some other way.
    virtual void stopSlideshow() {}

    // Returns an actual embedded editor, owned by parent, or nullptr when no
    // editor is available. An unavailable engine must not return a mock editor.
    // Create the host before requesting a document. The backend owns its CEF
    // readiness sequencing; a QWidget alone does not prove that a file opened.
    virtual QWidget* createEditorWidget(QWidget* parent) = 0;
    // Why there is no editor widget, in words for the person; empty when nothing is wrong.
    virtual QString loadError() const { return {}; }

signals:
    // path and kind identify the actual successfully opened/created/saved
    // document. On failure callers must not adopt these as new session state.
    void operationFinished(quint64 requestId,
                           openoffice::EngineOperation operation,
                           openoffice::EngineResult result,
                           QString path,
                           openoffice::DocumentKind kind);
    void modifiedChanged(bool modified);
    void capabilitiesChanged();
    // A save the person made inside the editor did not reach the document's file. The document
    // counts as modified again; reason says why and what to do.
    void documentNotStored(QString reason);
    // The embedded editor itself asks where to save (its own Save As command,
    // or saving a new document). The editor waits until the UI answers with
    // requestSave(id, chosenPath) or cancelSaveDestination(). suggestedPath may
    // be a bare file name.
    void saveDestinationRequested(QString suggestedPath, openoffice::DocumentKind kind);
    // value carries the command's result (for example selected text) on success.
    void editorCommandFinished(quint64 requestId, openoffice::EngineResult result, QJsonObject value);
    // The editor asks for files to insert, for example pictures (插入图片). filter is
    // "image" or "images" for pictures, "any" or empty for any file (upstream names).
    // The editor waits until the UI answers with answerOpenFiles.
    void openFilesRequested(QString filter, bool multiple);
    // The editor asks where to export a copy in another format (导出为 PDF): format is
    // the extension, e.g. "pdf". The current document keeps its own path. The editor
    // waits until the UI answers with answerExportDestination; exportFinished follows
    // an accepted destination.
    void exportDestinationRequested(QString suggestedPath, QString format);
    void exportFinished(openoffice::EngineResult result, QString path);
    // The editor has pageCount pages ready to print; currentPage is 1-based, 0 when
    // unknown. The printer belongs to the engine, is set up from the editor's print
    // panel (printer, range, copies, paper, sides) and stays valid until answerPrint.
    // systemDialog: the person asked for the system print dialog in that panel (or no
    // printer is usable without it); otherwise the panel's choice is final.
    // printFinished follows the answer.
    void printRequested(QPrinter* printer, int pageCount, int currentPage, bool systemDialog);
    void printFinished(openoffice::EngineResult result);
    // The editor's slideshow started or ended: the window shows only the editor, full screen.
    void slideshowChanged(bool active);
    // The user opened a link in the document. The window decides whether to open it.
    void linkActivated(QString url);
    // The person asked for the assistant from inside the editor (问 AI on the
    // selection toolbar). The selection stays as it was.
    void assistantRequested();
    void toolboxActionRequested(QString action);
};

} // namespace openoffice

Q_DECLARE_METATYPE(openoffice::DocumentKind)
Q_DECLARE_METATYPE(openoffice::EngineOperation)
Q_DECLARE_METATYPE(openoffice::EngineResult)
Q_DECLARE_METATYPE(openoffice::EditorAction)
