#include "native_backend.h"
#include "editor_command_contract.h"
#include "editor_commands.h"
#include <qexternalmessageloop.h>
#include <QPixmapCache>
#include <functional>
#include "assistant/assistant_commands.h"
#include "assistant/markdown_html.h"
#include "core/child_processes.h"
#include "core/file_io.h"
#include "core/hardware_limits.h"
#include "core/xlsx_package.h"

#include <qascapplicationmanager.h>
#include <qascprinter.h>
#include <qcefview.h>
#include <OfficeFileFormats.h>

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QBuffer>
#include <QXmlStreamReader>
#include <QGuiApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QPageSize>
#include <QPointer>
#include <QPrinterInfo>
#include <QSet>
#include <QStackedLayout>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>
#include <mutex>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#include <winspool.h>
#endif

// Native declarations/flows are from desktop-sdk ae6cf2a039355183c512fc314f7a9bd1a05a6a11.
// Upstream ONLYOFFICE/Ascensio notices and engine resources remain their own.
// This host does not implement document conversion or substitute file copying.
namespace openoffice {
namespace {
using namespace NSEditorApi;

EngineResult refused(const char* code, const QString& message)
{
    return {false, QString::fromLatin1(code), message};
}

EngineResult unavailable()
{
    return refused("engine_unavailable", QStringLiteral("ONLYOFFICE 原生引擎尚未就绪，本次操作未执行。"));
}

QString canonicalFile(const QString& path)
{
    const QFileInfo file(path);
    const QString canonical = file.canonicalFilePath();
    return canonical.isEmpty() ? QString() : QDir::cleanPath(canonical);
}

bool samePath(const QString& first, const QString& second)
{
    return !first.isEmpty() && !second.isEmpty()
        && QDir::cleanPath(first).compare(QDir::cleanPath(second), Qt::CaseInsensitive) == 0;
}

// A save destination may not exist yet: resolve its folder, never create it.
QString saveTarget(const QString& path)
{
    if (path.isEmpty() || !QDir::isAbsolutePath(path)) return {};
    const QFileInfo file(QDir::cleanPath(path));
    if (file.exists()) return file.isFile() ? canonicalFile(file.filePath()) : QString();
    const QString folder = QFileInfo(file.absolutePath()).canonicalFilePath();
    if (folder.isEmpty() || file.fileName().isEmpty()) return {};
    return QDir::cleanPath(QDir(folder).filePath(file.fileName()));
}

// The editable OOXML format the native converter writes for a kind; 0 when
// this host does not save that kind.
int editableFormat(DocumentKind kind)
{
    switch (kind) {
    case DocumentKind::Text: return AVS_OFFICESTUDIO_FILE_DOCUMENT_DOCX;
    case DocumentKind::Spreadsheet: return AVS_OFFICESTUDIO_FILE_SPREADSHEET_XLSX;
    case DocumentKind::Presentation: return AVS_OFFICESTUDIO_FILE_PRESENTATION_PPTX;
    default: return 0;
    }
}

// Formats the editor can export a copy to (its 导出 / 下载为 commands), as the extension
// the destination gets; empty for formats this host does not export.
QString exportExtension(int format)
{
    switch (format) {
    case AVS_OFFICESTUDIO_FILE_CROSSPLATFORM_PDF:
    case AVS_OFFICESTUDIO_FILE_CROSSPLATFORM_PDFA: return QStringLiteral("pdf");
    case AVS_OFFICESTUDIO_FILE_DOCUMENT_ODT: return QStringLiteral("odt");
    case AVS_OFFICESTUDIO_FILE_DOCUMENT_RTF: return QStringLiteral("rtf");
    case AVS_OFFICESTUDIO_FILE_DOCUMENT_TXT: return QStringLiteral("txt");
    case AVS_OFFICESTUDIO_FILE_SPREADSHEET_ODS: return QStringLiteral("ods");
    case AVS_OFFICESTUDIO_FILE_SPREADSHEET_CSV: return QStringLiteral("csv");
    case AVS_OFFICESTUDIO_FILE_PRESENTATION_ODP: return QStringLiteral("odp");
    default: return {};
    }
}

// Sets up the printer from the editor's print options (its print panel: pages,
// copies, paper, sides), as upstream desktop-apps cprintdata.cpp reads them.
void setUpPrinter(QPrinter& printer, const QString& optionsJson, int pageCount, int currentPage,
                  const QString& documentName)
{
    printer.setDocName(documentName);
    printer.setFromTo(1, pageCount);
    printer.setOutputFileName(QString()); // a printer, unless the window picks a file
    printer.setPrintRange(QPrinter::AllPages);
    const QJsonObject native = QJsonDocument::fromJson(optionsJson.toUtf8()).object()
        .value(QStringLiteral("nativeOptions")).toObject();
    if (native.value(QStringLiteral("quickPrint")).toBool()) return; // the printer's own defaults
    printer.setFullPage(true);
    const QString printerName = native.value(QStringLiteral("printer")).toString();
    if (!printerName.isEmpty() && !QPrinterInfo::printerInfo(printerName).isNull())
        printer.setPrinterName(printerName);
    printer.setColorMode(native.value(QStringLiteral("colorMode")).toBool(true) ? QPrinter::Color : QPrinter::GrayScale);
    const QString pages = native.value(QStringLiteral("pages")).toString();
    if (pages == QStringLiteral("current") && currentPage > 0) {
        printer.setPrintRange(QPrinter::CurrentPage);
    } else if (!pages.isEmpty() && pages != QStringLiteral("all")) {
        const QList<QPair<int, int>> ranges = parsePageRanges(pages, pageCount);
        if (!ranges.isEmpty()) {
            QPageRanges chosen;
            for (const auto& range : ranges) chosen.addRange(range.first, range.second);
            printer.setPrintRange(QPrinter::PageRange);
            printer.setPageRanges(chosen);
        }
    }
    const bool landscape = native.value(QStringLiteral("paperOrientation")).toString() == QStringLiteral("landscape");
    const QJsonObject paper = native.value(QStringLiteral("paperSize")).toObject();
    const double width = std::ceil(paper.value(QStringLiteral("w")).toDouble()); // millimetres
    const double height = std::ceil(paper.value(QStringLiteral("h")).toDouble());
    if (width > 0 && height > 0)
        printer.setPageSize(QPageSize(QSizeF(qMin(width, height), qMax(width, height)), QPageSize::Millimeter,
                                      QString(), QPageSize::FuzzyMatch));
    printer.setPageOrientation(landscape ? QPageLayout::Landscape : QPageLayout::Portrait);
    const int copies = native.value(QStringLiteral("copies")).toInt(1);
    if (copies > 1 && copies <= 999) printer.setCopyCount(copies);
    const QString sides = native.value(QStringLiteral("sides")).toString();
    if (sides == QStringLiteral("both-long")) printer.setDuplex(QPrinter::DuplexLongSide);
    else if (sides == QStringLiteral("both-short")) printer.setDuplex(QPrinter::DuplexShortSide);
    else if (sides == QStringLiteral("one")) printer.setDuplex(QPrinter::DuplexNone);
}

// Whether the person pressed the print panel's 系统对话框 button (not for quick print).
bool wantsSystemDialog(const QString& optionsJson)
{
    const QJsonObject native = QJsonDocument::fromJson(optionsJson.toUtf8()).object()
        .value(QStringLiteral("nativeOptions")).toObject();
    return native.value(QStringLiteral("usesystemdialog")).toBool() && !native.value(QStringLiteral("quickPrint")).toBool();
}

// The printers for the editor's print panel, as upstream desktop-apps cprintdata.cpp
// lists them: name, sides, colour and paper sizes in millimetres. Runs off the UI
// thread: a network printer can take seconds to answer.
QByteArray printersJson()
{
    QJsonArray printers;
    QString current;
#ifdef Q_OS_WIN
    DWORD needed = 0;
    DWORD returned = 0;
    EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, nullptr, 4, nullptr, 0, &needed, &returned);
    std::vector<BYTE> buffer(needed);
    if (needed && EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, nullptr, 4, buffer.data(), needed,
                                &needed, &returned)) {
        const auto* info = reinterpret_cast<const PRINTER_INFO_4W*>(buffer.data());
        constexpr int kPaperName = 64; // DC_PAPERNAMES: 64 characters a name
        for (DWORD i = 0; i < returned; ++i) {
            const wchar_t* name = info[i].pPrinterName;
            QJsonObject printer{
                {QStringLiteral("name"), QString::fromWCharArray(name)},
                {QStringLiteral("duplex_supported"), DeviceCapabilitiesW(name, nullptr, DC_DUPLEX, nullptr, nullptr) == 1},
                {QStringLiteral("color_supported"), DeviceCapabilitiesW(name, nullptr, DC_COLORDEVICE, nullptr, nullptr) == 1}};
            const int names = DeviceCapabilitiesW(name, nullptr, DC_PAPERNAMES, nullptr, nullptr);
            const int sizes = DeviceCapabilitiesW(name, nullptr, DC_PAPERSIZE, nullptr, nullptr);
            if (names > 0 && names == sizes && names <= 1024) {
                std::vector<wchar_t> paperNames(size_t(names) * kPaperName, L'\0');
                std::vector<POINT> paperSizes(static_cast<size_t>(sizes));
                if (DeviceCapabilitiesW(name, nullptr, DC_PAPERNAMES, paperNames.data(), nullptr) == names
                    && DeviceCapabilitiesW(name, nullptr, DC_PAPERSIZE, reinterpret_cast<LPWSTR>(paperSizes.data()), nullptr) == sizes) {
                    QJsonArray papers;
                    for (int j = 0; j < names; ++j) {
                        if (paperSizes[size_t(j)].x <= 0 || paperSizes[size_t(j)].y <= 0) continue;
                        const wchar_t* paper = paperNames.data() + size_t(j) * kPaperName;
                        papers.append(QJsonObject{{QStringLiteral("name"), QString::fromWCharArray(paper, int(wcsnlen(paper, kPaperName)))},
                                                  {QStringLiteral("width"), paperSizes[size_t(j)].x / 10.0},
                                                  {QStringLiteral("height"), paperSizes[size_t(j)].y / 10.0}});
                    }
                    printer.insert(QStringLiteral("paper_supported"), papers);
                }
            }
            printers.append(printer);
        }
    }
    DWORD length = 0;
    GetDefaultPrinterW(nullptr, &length);
    if (length > 0) {
        std::vector<wchar_t> name(length, L'\0');
        if (GetDefaultPrinterW(name.data(), &length)) current = QString::fromWCharArray(name.data());
    }
#endif
    if (current.isEmpty() && !printers.isEmpty())
        current = printers.first().toObject().value(QStringLiteral("name")).toString();
    return QJsonDocument(QJsonObject{{QStringLiteral("current_printer"), current}, {QStringLiteral("printers"), printers}})
        .toJson(QJsonDocument::Compact);
}

// The pages to print once the printer is set up (1-based, inclusive, inside the document).
QList<QPair<int, int>> pagesToPrint(const QPrinter& printer, int pageCount, int currentPage)
{
    switch (printer.printRange()) {
    case QPrinter::CurrentPage:
        if (currentPage > 0 && currentPage <= pageCount) return {{currentPage, currentPage}};
        return {};
    case QPrinter::PageRange: {
        QList<QPair<int, int>> ranges;
        for (const QPageRanges::Range& range : printer.pageRanges().toRangeList()) {
            const int from = qMax(range.from, 1), to = qMin(range.to, pageCount);
            if (from <= to) ranges.append({from, to});
        }
        return ranges;
    }
    default:
        return {{1, pageCount}};
    }
}

// The native editor for a kind, and the blank seed CreateLocalFile starts it from
// (converter/empty/<lang>/new.<ext>, chosen by the lang editor parameter).
AscEditorType editorType(DocumentKind kind)
{
    switch (kind) {
    case DocumentKind::Spreadsheet: return AscEditorType::etSpreadsheet;
    case DocumentKind::Presentation: return AscEditorType::etPresentation;
    default: return AscEditorType::etDocument;
    }
}

// Corrected copies an earlier session could not remove (it ended abruptly). They are kept for a
// month: one may hold the only copy of an edit that could not be written back.
void clearOldStagedCopies(const QString& folder)
{
    const QDateTime oldest = QDateTime::currentDateTime().addDays(-30);
    for (const auto& file : QDir(folder).entryInfoList({QStringLiteral("*.xlsx")}, QDir::Files))
        if (file.lastModified() < oldest) QFile::remove(file.filePath());
}

// What a recovery folder holds, from the first bytes of the editor's own copy.
DocumentKind draftKind(const QString& folder)
{
    QFile file(QDir(folder).filePath(QStringLiteral("Editor.bin")));
    if (folder.isEmpty() || !file.open(QIODevice::ReadOnly)) return DocumentKind::Unknown;
    const QByteArray magic = file.read(4);
    return magic == "DOCY" ? DocumentKind::Text : magic == "XLSY" ? DocumentKind::Spreadsheet
        : magic == "PPTY" ? DocumentKind::Presentation : DocumentKind::Unknown;
}

// The drafts in the order of the editor's own list (upstream Recovers_Load): OpenRecoverFile takes
// a position in it. The editor reads the folder once, while it starts, and so does this.
QStringList recoverableDrafts(const QString& root)
{
    QStringList drafts;
    for (const auto& entry : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::NoSort)) {
        const QDir folder(entry.absoluteFilePath());
        QFile name(folder.filePath(QStringLiteral("asc_name.info")));
        if (!folder.exists(QStringLiteral("changes/changes0.json")) || !name.open(QIODevice::ReadOnly)) continue;
        QXmlStreamReader xml(&name);
        while (!xml.atEnd()) xml.readNext();
        if (!xml.hasError()) drafts << entry.canonicalFilePath();
    }
    return drafts;
}

// The title becomes the new document's name in the native recovery folder and
// the editor header, so it must be a plain file name.
bool validTitle(const QString& title, DocumentKind kind)
{
    if (title.isEmpty() || title.size() > 120 || title.trimmed() != title) return false;
    for (const QChar character : title)
        if (character.unicode() < 0x20 || QStringLiteral("\\/:*?\"<>|").contains(character)) return false;
    return classifyFileName(title) == kind;
}

// QCefView does not clear its protected native pointer in _closedSlot().
// Detach on the Qt thread; OnRelease/_closed happens before browser destruction.
class EditorHost final : public QCefView {
public:
    explicit EditorHost(QWidget* parent) : QCefView(parent)
    {
        ribbonTimer.setSingleShot(true);
        ribbonTimer.setInterval(80);
        QObject::connect(&ribbonTimer, &QTimer::timeout, this, [this] {
            if (!ribbonReady || !m_pCefView || !isVisible() || docked == assistantDocked()) return;
            docked = !docked;
            static_cast<CCefViewEditor*>(GetCefView())->ExecuteEditorScript(dockScript() +
                "window.dispatchEvent(new Event('resize'));");
        });
        QObject::connect(this, &QCefView::_closed, this,
                         [this] { detachNativePointer(); }, Qt::QueuedConnection);
        QObject::connect(this, &QCefView::_loaded, this,
                         [this] { UpdateSize(); }, Qt::QueuedConnection);
    }
    std::string installRibbonState()
    {
        ribbonReady = true;
        docked = assistantDocked();
        return dockScript();
    }
    void detachNativePointer()
    {
        m_pCefView = nullptr;
        setAcceptDrops(false);
        setEnabled(false);
    }
    void hideNativeBrowser()
    {
#ifdef Q_OS_WIN
        // Upstream DoClose() reparents the browser window to the desktop before
        // closing it. Hide it first so a retired document cannot flash on top.
        if (!cef_handle) return;
        if (const HWND child = ::GetWindow(reinterpret_cast<HWND>(cef_handle), GW_CHILD))
            ::ShowWindow(child, SW_HIDE);
#endif
    }
    void UpdateSize() override
    {
#ifdef Q_OS_WIN
        if (!m_pCefView || !cef_handle) return;
        const HWND parent = reinterpret_cast<HWND>(cef_handle);
        RECT client = {};
        if (!::GetClientRect(parent, &client)) return;
        // Qt6 widget sizes are logical pixels. The upstream Windows wrapper
        // passes them straight to SetWindowPos, making the CEF child 2/3 size
        // at 150% scaling. Use the native parent's client pixels directly;
        // do not multiply an already scaled native size by Qt's DPR again.
        cef_width = static_cast<unsigned int>(client.right - client.left);
        cef_height = static_cast<unsigned int>(client.bottom - client.top);
        if (const HWND child = ::GetWindow(parent, GW_CHILD))
            ::SetWindowPos(child, nullptr, 0, 0, static_cast<int>(cef_width),
                           static_cast<int>(cef_height), SWP_NOZORDER | SWP_NOACTIVATE);
#else
        QCefView::UpdateSize();
#endif
    }
protected:
    bool event(QEvent* event) override
    {
        const bool handled = QCefView::event(event);
        if (ribbonReady && (event->type() == QEvent::Resize || event->type() == QEvent::Show))
            ribbonTimer.start();
#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        if (event->type() == QEvent::DevicePixelRatioChange) UpdateSize();
#endif
        return handled;
    }
    void dragEnterEvent(QDragEnterEvent* event) override
    {
        if (!m_pCefView) { event->ignore(); return; }
        QCefView::dragEnterEvent(event);
    }
    void dropEvent(QDropEvent* event) override
    {
        if (!m_pCefView) { event->ignore(); return; }
        QCefView::dropEvent(event);
    }
private:
    bool assistantDocked() const
    {
        const auto* dock = window()->findChild<QWidget*>(QStringLiteral("assistantDockSpace"));
        return dock && dock->isVisible() && dock->width() > 0;
    }
    std::string dockScript() const
    {
        return docked ? "window.__openOfficeDocked=true;" : "window.__openOfficeDocked=false;";
    }
    QTimer ribbonTimer;
    bool ribbonReady = false;
    bool docked = false;
};

// OnDestroyWindow calls ExitMessageLoop when the last browser goes away.
// Qt owns the outer loop. Keep the queued pump and timer alive for reopening.
class EditorPump final : public QExternalMessageLoop {
public:
    using QExternalMessageLoop::QExternalMessageLoop;
    void Exit() override {}
};

class ApplicationManager final : public QAscApplicationManager {
public:
    IExternalMessageLoop* GetExternalMessageLoop() override { return new EditorPump(this); }
    bool externalLoopInitialized = false;
    bool IsExternalEventLoop() override
    {
        // Upstream's method creates/binds the pump; it is NOT a read-only
        // getter. Record the one call made by Init_CEF instead of calling it
        // again after initialization and accidentally replacing the pump.
        externalLoopInitialized = QAscApplicationManager::IsExternalEventLoop();
        return externalLoopInitialized;
    }
};

struct EventSnapshot {
    int type = -1;
    int viewId = -1;
    bool flag = false;
    QString command;
    QString detail;
    QString path;
    int messageType = 0;
    std::vector<std::wstring> arguments;
    std::vector<int> formats;
    int pageCount = 0;    // ONBEFORE_PRINT_END
    int currentPage = -1; // ONBEFORE_PRINT_END, 0-based
};

// Used only if teardown is requested while a browser is still alive. It has
// process lifetime and cannot call back into a destroyed adapter.
CAscCefMenuEventListener& droppedEventSink()
{
    static CAscCefMenuEventListener sink;
    return sink;
}
} // namespace

class NativeAdapter final : public NativeBackend {
public:
    explicit NativeAdapter(QObject* parent = nullptr);
    ~NativeAdapter() override;

    EngineResult initializeNative(const QString& runtimeRoot, const QString& profileRoot,
                                  int argc, char** argv) override;
    int subprocessResult(bool& used) const override;
    void shutdownNative() override;

    EngineCapabilities capabilities() const noexcept override;
    bool documentModified() const noexcept override;
    bool needsCloseHandshake() const noexcept override;
    bool canCreate(DocumentKind kind) const noexcept override;
    EngineResult requestOpen(quint64 requestId, const QString& path, bool discardCurrentChanges) override;
    EngineResult requestSave(quint64 requestId, const QString& path) override;
    EngineResult requestCreate(quint64 requestId, DocumentKind kind, const QString& title,
                               bool discardCurrentChanges) override;
    EngineResult requestClose(quint64 requestId, bool discardChanges) override;
    void flushRecovery() override;
    EngineResult requestRecovery(quint64 id,const QString& path) override;
    void cancelSaveDestination() override;
    void setEditorAppearance(bool dark) override;
    void setWritingFeel(const WritingFeel& feel) override;
    bool supportsEditorCommand(const QString& name) const noexcept override;
    EngineResult requestEditorCommand(quint64 requestId, const QString& name,
                                      const QJsonObject& arguments) override;
    bool supportsEditorAction(EditorAction action) const noexcept override;
    bool triggerEditorAction(EditorAction action) override;
    void answerOpenFiles(const QStringList& paths) override;
    void answerExportDestination(const QString& path) override;
    void answerPrint(bool accepted) override;
    void stopSlideshow() override;
    QWidget* createEditorWidget(QWidget* parent) override;

private:
    struct Native;
    std::unique_ptr<Native> native_;
};

extern "C" Q_DECL_EXPORT NativeBackend* openOfficeCreateEngineV1()
{
    return new NativeAdapter;
}

extern "C" Q_DECL_EXPORT const char* openOfficeEngineInterface()
{
    return OPEN_OFFICE_ENGINE_INTERFACE;
}

struct NativeAdapter::Native final : CAscCefMenuEventListener {
    explicit Native(NativeAdapter* adapter) : owner(adapter)
    {
        commandTimer = new QTimer(owner);
        commandTimer->setSingleShot(true);
        QObject::connect(commandTimer, &QTimer::timeout, owner, [this] {
            // Not a session fault: commands are tagged, a late reply is ignored.
            finishCommand(refused("editor_command_timeout",
                QStringLiteral("编辑器没有在 15 秒内回报结果，无法确认命令是否已执行。")));
        });
        exportTimer = new QTimer(owner);
        exportTimer->setSingleShot(true);
        QObject::connect(exportTimer, &QTimer::timeout, owner, [this] {
            finishExport("export_timeout", QStringLiteral("导出超过 3 分钟没有完成，未确认导出的文件。"));
        });
        timer = new QTimer(owner);
        timer->setSingleShot(true);
        QObject::connect(timer, &QTimer::timeout, owner, [this] {
            log("operation_timeout");
            if (pending.active && incomingViewId >= 0) {
                // The replacement view is closed by its own ID; late events
                // from it are ignored and the current document stays usable.
                abandonIncoming(refused("native_timeout", QStringLiteral("文档加载超时；已保留当前文档。")));
                return;
            }
            if (pending.active && !ready && pending.operation != EngineOperation::Close) {
                failFirstLoad(refused("native_timeout", QStringLiteral("文档加载超时，没有打开。")));
                return;
            }
            faulted = true; // Late untagged native callbacks cannot service a new request.
            finish(refused("native_timeout", QStringLiteral("引擎操作超时；会话已停止接受新的打开和保存请求。")));
            emit owner->capabilitiesChanged();
        });
    }

    NativeAdapter* owner;
    std::mutex callbackMutex;
    bool acceptsCallbacks = true;
    std::unique_ptr<ApplicationManager> manager;
    std::unique_ptr<CApplicationCEF> application;
    // The UI receives one container. Each document has its own CEF view: a
    // replacement loads beside the current view, and the old view is destroyed
    // only after the new document is confirmed. Returning home destroys both
    // the current browser and its widget, keeping just the shared context.
    QPointer<QWidget> container;
    QStackedLayout* stack = nullptr; // Owned by container.
    QPointer<EditorHost> host;       // Current document view.
    int viewId = -1;
    QPointer<EditorHost> incomingHost; // Replacement view while Open/Create loads.
    int incomingViewId = -1;
    bool incomingModified = false;
    QHash<int, QPointer<EditorHost>> retiring; // Destroyed views awaiting DESTROYWINDOW.
    struct StagedXlsx { QString tempPath; QString targetPath; };
    QHash<int, StagedXlsx> stagedXlsx; // B-134-8: temp xlsx with reserved fills per viewId
    QStringList stagedCleanup;
    // The editor holds changes that no file has: its own save could not be written back to the
    // original, or the document came from the recovery folder. The editor itself counts such a
    // document as saved, so this is kept until a save reaches a real file.
    bool notStored = false;
    QStringList drafts; // Recovery folders in the order of the editor's own list (OpenRecoverFile).
    void releaseStagedForView(int id)
    {
        if (stagedXlsx.contains(id)) stagedCleanup << stagedXlsx.take(id).tempPath;
        QStringList remaining;
        for (const QString& f : std::as_const(stagedCleanup)) {
            if (QFile::exists(f) && !QFile::remove(f)) remaining << f;
        }
        stagedCleanup = remaining;
    }
    QTimer* timer = nullptr;
    QFile eventLog;
    std::vector<QByteArray> argumentStorage;
    std::vector<char*> arguments;
    QSet<quint64> acceptedIds;
    bool initialized = false;
    bool subprocess = false;
    int subprocessExitCode = 0;
    bool faulted = false;
    bool ready = false;
    bool modified = false;
    bool loadRequested = false; // The current view was asked to load a document.
    bool destroyRequested = false;
    QString currentPath; // Empty for a new document that was never saved.
    DocumentKind currentKind = DocumentKind::Unknown;
    QString lastNativeError;
    int dialogViewId = -1; // Editor-initiated save dialog waiting for the UI.
    // Other editor requests the UI answers: files to insert, an export destination,
    // the printer. One of each at a time; never left unanswered while the view lives.
    struct OpenFilesDialog {
        int viewId = -1;
        int type = 0; // the request's event type: the answer goes back as the same type
    } openDialog;
    struct ExportJob {
        int viewId = -1;   // set from the request until the export is confirmed or fails
        int format = 0;
        QString path;      // empty while the UI chooses the destination
        bool existed = false;
        QDateTime previousModified;
    } exportJob;
    QTimer* exportTimer = nullptr;
    struct PrintJob {
        int viewId = -1;
        int pageCount = 0;
        int currentPage = 0; // 1-based, 0 when unknown
        QAscPrinterContext* context = nullptr; // one reference, released once answered
    } printJob;
    QString printerConfig; // printer:config for the print panel, empty until listed
    bool printersQueried = false;
    bool slideshow = false; // the editor's slideshow is running in the current view
    bool darkAppearance = false;  // the window's appearance, applied to each loaded view
    bool appearanceChanged = false; // light views need a script only after a dark phase
    WritingFeel writingFeel; // 创作手感 switches, applied to each loaded document view
    struct CommandPending {
        bool active = false;
        quint64 id = 0;
        QString name;
    } command; // One editor command at a time, separate from document operations.
    QTimer* commandTimer = nullptr;
    struct Pending {
        bool active = false;
        quint64 id = 0;
        EngineOperation operation = EngineOperation::Open;
        QString path;
        QString confirmedSavePath;
        bool discard = false;
        DocumentKind kind = DocumentKind::Unknown;
        bool recovery = false; // path is a draft folder, not a document
    } pending;

    bool onOwnerThread() const { return QThread::currentThread() == owner->thread(); }
    void stopCallbacks()
    {
        // Synchronize with an already-entered callback before QObject teardown.
        std::lock_guard<std::mutex> lock(callbackMutex);
        acceptsCallbacks = false;
    }
    static CCefViewEditor* editorOf(EditorHost* view)
    {
        return view && view->GetCefView()
            ? static_cast<CCefViewEditor*>(view->GetCefView()) : nullptr;
    }
    CCefViewEditor* editor() const { return editorOf(host); }
    bool currentModified() const { return modified || (editor() && editor()->GetModified()); }
    void setModified(bool changed)
    {
        const bool next = changed || notStored;
        if (modified == next) return;
        modified = next;
        emit owner->modifiedChanged(modified);
    }

    void log(const char* action, int eventType = -1, int eventView = -1)
    {
        if (!eventLog.isOpen()) return;
        // Event metadata only: no document text, renderer parameters or file paths.
        const QByteArray line = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toUtf8()
            + " action=" + action + " event=" + QByteArray::number(eventType)
            + " view=" + QByteArray::number(eventView)
            + " request=" + QByteArray::number(pending.active ? pending.id : 0) + '\n';
        eventLog.write(line);
        eventLog.flush();
    }

    void logCommand(const char* action, quint64 id)
    {
        if (!eventLog.isOpen()) return;
        // Command name and id only: never the inserted or selected text.
        eventLog.write(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toUtf8()
            + " action=" + action + " command=" + command.name.toLatin1()
            + " command_request=" + QByteArray::number(id) + '\n');
        eventLog.flush();
    }

    void finishCommand(EngineResult result, QJsonObject value = {})
    {
        if (!command.active) return;
        commandTimer->stop();
        const CommandPending completed = command;
        logCommand(result.ok ? "editor_command_completed" : "editor_command_failed", completed.id);
        command = {};
        emit owner->editorCommandFinished(completed.id, std::move(result), std::move(value));
    }

    void handleCommandReply(const QString& detail)
    {
        const QJsonObject reply = QJsonDocument::fromJson(detail.toUtf8()).object();
        if (!command.active || reply.value(QStringLiteral("id")).toString() != QString::number(command.id)) {
            log("stale_editor_command_reply");
            return;
        }
        const QString code = reply.value(QStringLiteral("code")).toString();
        const QJsonObject value = reply.value(QStringLiteral("value")).toObject();
        const QString message = editor_commands::message(code, value, reply.value(QStringLiteral("value")).toString());
        if (reply.value(QStringLiteral("ok")).toBool()) finishCommand({true, code, message}, value);
        else finishCommand({false, code.isEmpty() ? QStringLiteral("editor_command_failed") : code, message},
                           command.name == "editor.runApi" && code == "edit_failed" ? value : QJsonObject{});
    }

    bool loadingFirst() const
    {
        return pending.active && !ready && incomingViewId < 0
            && (pending.operation == EngineOperation::Open || pending.operation == EngineOperation::Create);
    }

    EngineResult admissible(quint64 id) const
    {
        if (!onOwnerThread()) return refused("wrong_thread", QStringLiteral("必须在界面线程请求引擎操作。"));
        if (!id || acceptedIds.contains(id)) return refused("invalid_request_id", QStringLiteral("请求编号无效或已使用。"));
        if (pending.active) return refused("engine_busy", QStringLiteral("上一个引擎操作尚未结束。"));
        if (uiBusy()) return refused("engine_busy", QStringLiteral("编辑器正在等待插入文件、导出或打印完成。"));
        return {true, {}, {}};
    }
    bool uiBusy() const { return openDialog.viewId >= 0 || exportJob.viewId >= 0 || printJob.viewId >= 0; }

    EngineResult begin(quint64 id, EngineOperation operation, const QString& path = {}, bool discard = false,
                       DocumentKind kind = DocumentKind::Unknown)
    {
        const EngineResult allowed = admissible(id);
        if (!allowed.ok) return allowed;
        acceptedIds.insert(id);
        pending = {true, id, operation, path, {}, discard, kind, false};
        timer->start(operation == EngineOperation::Close ? 30000 : 180000);
        log("request_accepted");
        return {true, QStringLiteral("accepted"), QStringLiteral("请求已交给原生引擎，等待完成事件。")};
    }

    void finish(EngineResult result, const QString& actualPath = {})
    {
        if (!pending.active) return;
        timer->stop();
        const Pending completed = pending;
        if (result.ok && completed.operation == EngineOperation::Save && completed.kind == DocumentKind::Spreadsheet
            && result.code != QStringLiteral("unchanged") && !actualPath.isEmpty()) {
            // B-134-8：若原文件缺少 styles.xml 导致首条用户底色落入保留位 1，自动补齐 gray125 并顺移 fillId。
            if (ensureXlsxReservedFills(actualPath) == FillRepair::Failed) {
                log("reserved_fills_not_repaired");
                result.message += QStringLiteral("表格的样式表没能补齐，第一种底色在 Excel 里可能显示成灰色网点。");
            }
        }
        log(result.ok ? "operation_completed" : "operation_failed");
        pending = {};
        emit owner->operationFinished(completed.id, completed.operation, std::move(result), actualPath,
            completed.operation == EngineOperation::Close ? DocumentKind::Unknown : completed.kind);
    }

    void replySavePath(int id, const QString& path, int fileType)
    {
        auto* response = new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_SAVE_PATH);
        auto* data = new CAscLocalSaveFileDialog;
        data->put_Id(id);
        data->put_Path(path.toStdWString());
        data->put_FileType(fileType ? fileType : AVS_OFFICESTUDIO_FILE_DOCUMENT_DOCX);
        response->m_pData = data;
        manager->Apply(response); // Ownership is transferred; manager/view release it.
    }

    void cancelDialog()
    {
        if (dialogViewId < 0) return;
        const int view = dialogViewId;
        dialogViewId = -1;
        replySavePath(view, QString(), editableFormat(currentKind)); // Empty path = cancelled.
        log("save_destination_cancelled", -1, view);
    }

    // Files to insert (pictures and other files the editor asks for): the same event
    // type comes back with the chosen files; none means cancelled.
    void replyOpenFiles(int id, int type, const QStringList& paths)
    {
        auto* response = new CAscMenuEvent(type);
        auto* data = new CAscLocalOpenFileDialog;
        data->put_Id(id);
        data->put_IsMultiselect(true); // the answer is the file list, as upstream sends it
        for (const QString& path : paths) data->get_Files().push_back(path.toStdWString());
        response->m_pData = data;
        manager->Apply(response); // Routed by the data's view id; the manager releases it.
    }

    void handleOpenFiles(const EventSnapshot& event)
    {
        const bool current = event.viewId == viewId && viewId >= 0 && ready && !faulted;
        if (!current || pending.active || dialogViewId >= 0 || uiBusy()) {
            replyOpenFiles(event.viewId, event.type, {}); // Never leave the editor waiting.
            return;
        }
        openDialog = {event.viewId, event.type};
        log("open_files_requested", event.type, event.viewId);
        emit owner->openFilesRequested(event.type == ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_ADDIMAGE
                                           ? QStringLiteral("image") : event.detail, event.flag);
    }

    void answerOpenFiles(const QStringList& paths)
    {
        if (openDialog.viewId < 0) return;
        const OpenFilesDialog dialog = std::exchange(openDialog, {});
        QStringList files;
        for (const QString& path : paths) {
            const QString file = canonicalFile(path);
            if (!file.isEmpty() && QFileInfo(file).isFile()) files << file;
        }
        log(files.isEmpty() ? "open_files_cancelled" : "open_files_answered", dialog.type, dialog.viewId);
        replyOpenFiles(dialog.viewId, dialog.type, files);
    }

    // An export to another format (导出为 PDF): the UI picks the destination.
    bool beginExport(const EventSnapshot& event)
    {
        int format = 0;
        for (const int offered : event.formats)
            if (!exportExtension(offered).isEmpty()) { format = offered; break; }
        if (!format) return false;
        exportJob = {event.viewId, format, {}, false, {}};
        QString base = QFileInfo(currentPath.isEmpty() ? event.path : currentPath).completeBaseName();
        if (base.isEmpty()) base = QStringLiteral("导出");
        const QString folder = currentPath.isEmpty() ? QString() : QFileInfo(currentPath).absolutePath();
        const QString suggested = (folder.isEmpty() ? base : QDir(folder).filePath(base))
            + QLatin1Char('.') + exportExtension(format);
        log("export_destination_requested", event.type, event.viewId);
        emit owner->exportDestinationRequested(suggested, exportExtension(format));
        return true;
    }

    void answerExportDestination(const QString& path)
    {
        if (exportJob.viewId < 0 || !exportJob.path.isEmpty()) return;
        const auto stop = [this](const char* code, const QString& message) {
            const ExportJob job = std::exchange(exportJob, {});
            replySavePath(job.viewId, QString(), job.format); // the editor stops waiting
            if (code) emit owner->exportFinished(refused(code, message), QString());
        };
        if (path.isEmpty()) { stop(nullptr, {}); log("export_cancelled"); return; }
        if (exportJob.viewId != viewId || !manager->GetViewById(exportJob.viewId)) {
            stop("native_view_closed", QStringLiteral("文档已关闭，没有导出。"));
            return;
        }
        const QString target = saveTarget(path);
        const QString extension = exportExtension(exportJob.format);
        if (target.isEmpty() || QFileInfo(target).suffix().compare(extension, Qt::CaseInsensitive) != 0) {
            stop("invalid_export_path", QStringLiteral("请选择已有文件夹中的 .%1 文件。").arg(extension));
            return;
        }
        if (samePath(target, currentPath)) {
            stop("invalid_export_path", QStringLiteral("导出的文件不能覆盖正在编辑的文档。"));
            return;
        }
        const QFileInfo existing(target);
        if (existing.exists() && !existing.isWritable()) {
            stop("document_read_only", QStringLiteral("所选文件不可写。"));
            return;
        }
        exportJob.path = target;
        exportJob.existed = existing.exists();
        exportJob.previousModified = existing.exists() ? existing.lastModified() : QDateTime();
        exportTimer->start(180000);
        log("export_accepted", -1, exportJob.viewId);
        replySavePath(exportJob.viewId, target, exportJob.format);
    }

    void finishExport(const char* failure = nullptr, const QString& message = {})
    {
        if (exportJob.viewId < 0 || exportJob.path.isEmpty()) return;
        exportTimer->stop();
        const ExportJob job = std::exchange(exportJob, {});
        // The editor reports an export as a cancelled save (the document itself stays
        // as it is), so the written file is the only proof the export happened.
        const QFileInfo file(job.path);
        const bool written = !failure && file.isFile() && file.size() > 0
            && (!job.existed || file.lastModified() != job.previousModified);
        log(written ? "export_finished" : "export_failed", -1, job.viewId);
        emit owner->exportFinished(written
            ? EngineResult{true, QStringLiteral("exported"), QStringLiteral("已导出。")}
            : refused(failure ? failure : "export_unconfirmed",
                      failure ? message : QStringLiteral("编辑器没有写出导出的文件（可能转换失败）。")), job.path);
    }

    // The printers for the print panel: read once a session, off the UI thread, then
    // sent to every editor that becomes ready (upstream sends printer:config the same way).
    void queryPrinters()
    {
        if (printersQueried) return;
        printersQueried = true;
        auto result = std::make_shared<QByteArray>();
        QThread* thread = QThread::create([result] { *result = printersJson(); });
        // owner is the receiver: if the engine is gone first, the answer is dropped.
        QObject::connect(thread, &QThread::finished, owner, [this, result] {
            printerConfig = QString::fromUtf8(*result);
            log("printers_listed", -1, viewId);
            sendPrinterConfig();
        });
        QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start(QThread::LowPriority);
    }

    void sendPrinterConfig()
    {
        if (printerConfig.isEmpty() || !ready || faulted) return;
        if (CCefViewEditor* view = editor()) sendEditorCommand(view, L"printer:config", printerConfig.toStdWString());
    }

    // Printing (upstream desktop-apps ceditortools.cpp): the editor has laid out the
    // pages; the UI sets up the printer, then each page is drawn into it here.
    void endPrint(int id)
    {
        if (CCefView* view = manager->GetViewById(id))
            view->Apply(new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_PRINT_END)); // The view releases it.
    }

    void handlePrint(const EventSnapshot& event)
    {
        const bool current = event.viewId == viewId && viewId >= 0 && ready && !faulted;
        if (!current || pending.active || dialogViewId >= 0 || uiBusy() || event.pageCount < 1) {
            endPrint(event.viewId);
            if (current)
                emit owner->printFinished(event.pageCount < 1
                    ? refused("print_no_pages", QStringLiteral("文档里没有可打印的页。"))
                    : refused("engine_busy", QStringLiteral("编辑器正忙，没有打印。")));
            return;
        }
        auto* context = new QAscPrinterContext(QPrinterInfo::defaultPrinter());
        const int page = event.currentPage < 0 ? 0 : event.currentPage + 1;
        QString name = QFileInfo(currentPath).completeBaseName();
        if (name.isEmpty()) name = QStringLiteral("Open Office");
        setUpPrinter(*context->getPrinter(), event.detail, event.pageCount, page, name);
        printJob = {event.viewId, event.pageCount, page, context};
        // As upstream: the panel's choice is final unless the person asked for the system
        // dialog; without a usable printer (none installed) the dialog is the only way.
        const bool systemDialog = wantsSystemDialog(event.detail) || !context->getPrinter()->isValid();
        log(systemDialog ? "print_requested_dialog" : "print_requested", event.type, event.viewId);
        emit owner->printRequested(context->getPrinter(), event.pageCount, page, systemDialog);
    }

    EngineResult drawPages(const PrintJob& job)
    {
        CCefView* view = manager->GetViewById(job.viewId);
        if (!view || job.viewId != viewId) return refused("native_view_closed", QStringLiteral("文档已关闭，没有打印。"));
        const QList<QPair<int, int>> ranges = pagesToPrint(*job.context->getPrinter(), job.pageCount, job.currentPage);
        int total = 0;
        for (const auto& range : ranges) total += range.second - range.first + 1;
        if (!total) return refused("print_no_pages", QStringLiteral("所选范围里没有可打印的页。"));
        if (!job.context->BeginPaint())
            return refused("print_failed", QStringLiteral("打印机没有开始打印（可能离线，或输出文件不可写）。"));
        QGuiApplication::setOverrideCursor(Qt::WaitCursor);
        int printed = 0;
        for (const auto& range : ranges) {
            job.context->SetPageOrientation(view->GetPrintPageOrientation(range.first - 1));
            for (int page = range.first; page <= range.second; ++page) {
                job.context->AddRef(); // The page event releases one reference.
                auto* data = new CAscPrintPage;
                data->put_Context(job.context);
                data->put_Page(page - 1);
                auto* event = new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_PRINT_PAGE);
                event->m_pData = data;
                view->Apply(event); // Draws the page now; the view releases the event.
                if (++printed < total) {
                    job.context->SetPageOrientation(view->GetPrintPageOrientation(page));
                    job.context->getPrinter()->newPage();
                }
            }
        }
        job.context->EndPaint();
        QGuiApplication::restoreOverrideCursor();
        return {true, QStringLiteral("printed"), QStringLiteral("已打印 %1 页。").arg(total)};
    }

    void answerPrint(bool accepted)
    {
        if (printJob.viewId < 0) return;
        const PrintJob job = std::exchange(printJob, {});
        const EngineResult result = accepted ? drawPages(job)
                                             : refused("print_cancelled", QStringLiteral("已取消打印。"));
        job.context->Release();
        endPrint(job.viewId);
        log(result.ok ? "print_finished" : "print_not_done", -1, job.viewId);
        emit owner->printFinished(result);
    }

    void setSlideshow(bool active)
    {
        if (slideshow == active) return; // the editor reports the start twice
        slideshow = active;
        log(active ? "slideshow_started" : "slideshow_ended", -1, viewId);
        emit owner->slideshowChanged(active);
    }

    void answerSaveQuestion(int id)
    {
        // Renderer actions such as some encryption operations ask the host for
        // permission to save. This host does not support those actions:
        // return an explicit negative response.
        if (CCefView* view = manager->GetViewById(id)) {
            auto* response = new CAscMenuEvent(ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_SAVE_YES_NO);
            auto* data = new CAscEditorSaveQuestion;
            data->put_Id(id);
            data->put_Value(false);
            response->m_pData = data;
            view->Apply(response);
        }
    }

    // The same route the upstream desktop app uses for its menu commands:
    // web-apps' Desktop controller maps file:saveas to the editor's Save As.
    static void sendEditorCommand(CCefViewEditor* view, const std::wstring& command, const std::wstring& param = {})
    {
        auto* data = new CAscExecCommandJS;
        data->put_Command(command);
        if (!param.empty()) data->put_Param(param);
        data->put_FrameName(L"frameEditor");
        auto* event = new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_EXECUTE_COMMAND_JS);
        event->m_pData = data;
        view->Apply(event);
    }

    // The upstream AllFonts.js wait is conditional on NO_CACHE_WEB_CLOUD_SCRIPTS.
    // Gate the converter too, without sleeping or spinning a nested UI loop.
    void whenFontsReady(quint64 id, std::function<void()> load)
    {
        if (!pending.active || pending.id != id || !manager) return;
        if (manager->IsInitFonts()) {
            log("fonts_ready");
            load();
            return;
        }
        QTimer::singleShot(10, owner, [this, id, load = std::move(load)]() mutable {
            whenFontsReady(id, std::move(load));
        });
    }

    EditorHost* createHost()
    {
        auto* view = new EditorHost(container);
        stack->addWidget(view);
        view->Create(manager.get(), cvwtEditor);
        if (!view->GetCefView()) {
            delete view;
            return nullptr;
        }
        log("host_created", -1, view->GetCefView()->GetId());
        return view;
    }

    void show(EditorHost* view)
    {
        if (!view || !stack || !container) return;
        stack->setCurrentWidget(view);
        view->setGeometry(container->contentsRect());
        view->UpdateSize(); // Supply native client pixels before browser creation.
    }

    void retire(EditorHost* view, int id)
    {
        if (id < 0) return;
        retiring.insert(id, view);
        if (view) view->hideNativeBrowser();
        log("view_retired", -1, id);
        manager->DestroyCefView(id, true);
        // DESTROY_SAFE has released the widget link; never touch the view again.
        if (view) view->detachNativePointer();
    }

    void abandonIncoming(EngineResult result)
    {
        EditorHost* view = incomingHost;
        const int id = incomingViewId;
        incomingHost = nullptr;
        incomingViewId = -1;
        incomingModified = false;
        retire(view, id);
        show(host);
        finish(std::move(result));
        emit owner->capabilitiesChanged();
    }

    // The first document of the window did not load. Its view may hold half a document, so a fresh
    // one takes its place; the session itself is sound and accepts the next request.
    void failFirstLoad(EngineResult result)
    {
        EditorHost* fresh = container ? createHost() : nullptr;
        if (!fresh) {
            fault(std::move(result));
            return;
        }
        EditorHost* failed = host;
        const int failedId = viewId;
        host = fresh;
        viewId = fresh->GetCefView()->GetId();
        ready = loadRequested = destroyRequested = modified = notStored = false;
        dialogViewId = -1;
        currentPath.clear();
        currentKind = DocumentKind::Unknown;
        show(fresh);
        retire(failed, failedId);
        log("first_load_failed", -1, failedId);
        finish(std::move(result));
        emit owner->capabilitiesChanged();
    }

    // The document shown now cannot be used any more (its page ended or a save got lost).
    void fault(EngineResult result)
    {
        faulted = true;
        ready = false;
        if (incomingViewId >= 0) {
            EditorHost* view = incomingHost;
            const int id = incomingViewId;
            incomingHost = nullptr;
            incomingViewId = -1;
            retire(view, id);
            show(host);
        }
        if (pending.active) finish(std::move(result));
        finishCommand(refused("native_session_faulted", QStringLiteral("编辑器会话已停止，无法确认命令是否已执行。")));
        emit owner->capabilitiesChanged();
    }

    void applyAppearance()
    {
        if (!ready || !editor() || (!darkAppearance && !appearanceChanged)) return;
        editor()->ExecuteEditorScript(editor_commands::appearanceScript(darkAppearance).toStdString());
        log(darkAppearance ? "editor_appearance_dark" : "editor_appearance_light", -1, viewId);
    }

    // install: a freshly loaded view; otherwise new switches or appearance for the
    // current one. Text documents, spreadsheets and presentations each have their part.
    void applyWritingFeel(bool install)
    {
        if (!ready || !editor()) return;
        if (currentKind != DocumentKind::Text && currentKind != DocumentKind::Spreadsheet
            && currentKind != DocumentKind::Presentation)
            return;
        const QString script = editor_commands::writingFeelScript(writingFeel, darkAppearance, install);
        if (script.isEmpty()) {
            log("writing_feel_missing", -1, viewId);
            return;
        }
        const auto prefix = install ? host->installRibbonState() : std::string();
        editor()->ExecuteEditorScript(prefix + script.toStdString());
        if (install) log("writing_feel_installed", -1, viewId);
    }

    void completeLoad(bool replacing)
    {
        CCefViewEditor* loaded = editorOf(replacing ? incomingHost : host);
        EngineResult opened{true, QStringLiteral("opened"), QStringLiteral("文档已由 ONLYOFFICE 打开。")};
        QString actual;
        if (pending.operation == EngineOperation::Open && pending.recovery) {
            opened = {true, QStringLiteral("recovered"), QStringLiteral("已恢复未保存的内容，请尽快保存到一个文件。")};
        } else if (pending.operation == EngineOperation::Open) {
            const QString reported = loaded ? QString::fromStdWString(loaded->GetLocalFilePath()) : QString();
            const auto staged = stagedXlsx.constFind(loaded ? loaded->GetId() : -1);
            const bool isStaged = staged != stagedXlsx.constEnd();
            // The editor names no path for a file it cannot write to (read-only, or open in another
            // program): it then treats the document as a copy that has to be saved elsewhere.
            const bool copyOnly = loaded && reported.isEmpty();
            actual = copyOnly ? pending.path : canonicalFile(reported);
            if (!copyOnly && isStaged && samePath(actual, canonicalFile(staged->tempPath))) actual = staged->targetPath;
            if (!samePath(actual, pending.path)) {
                const EngineResult failed = refused("open_path_unconfirmed", QStringLiteral("没有打开：编辑器载入的不是所选的文件。"));
                if (replacing) abandonIncoming(failed);
                else failFirstLoad(failed);
                return;
            }
            if (!QFileInfo(actual).isWritable())
                opened = {true, QStringLiteral("opened_read_only"), QStringLiteral("文档已打开。这个文件是只读的，修改后请用“另存为”保存到别处。")};
            else if ((copyOnly || isStaged) && fileInUse(actual))
                opened = {true, QStringLiteral("opened_in_use"), QStringLiteral("文档已打开。这个文件正被其他程序（如 Word、Excel、WPS）使用，修改后请用“另存为”保存到别处，或者先关闭那个程序。")};
            else if (copyOnly)
                opened = {true, QStringLiteral("opened_read_only"), QStringLiteral("文档已打开。这个文件现在不能写入（可能没有权限，或者别人正在编辑），修改后请用“另存为”保存到别处。")};
        }
        notStored = pending.recovery;
        const bool wasModified = modified;
        if (replacing) {
            EditorHost* previous = host;
            const int previousId = viewId;
            host = incomingHost;
            viewId = incomingViewId;
            incomingHost = nullptr;
            incomingViewId = -1;
            modified = incomingModified;
            incomingModified = false;
            show(host);
            setSlideshow(false); // the slideshow belonged to the retired view
            retire(previous, previousId); // Only now: the new document is confirmed.
            loadRequested = true;
        }
        modified = modified || notStored;
        currentPath = actual;
        currentKind = pending.kind;
        ready = true;
        applyAppearance(); // a fresh view starts in the editor's default theme
        applyWritingFeel(true);
        queryPrinters();
        sendPrinterConfig(); // a fresh view needs the printers too
        if (wasModified != modified) emit owner->modifiedChanged(modified);
        if (pending.operation == EngineOperation::Open)
            finish(std::move(opened), currentPath);
        else
            finish({true, QStringLiteral("created"), QStringLiteral("新文档已由 ONLYOFFICE 创建。")});
        emit owner->capabilitiesChanged();
    }

    void OnEvent(CAscCefMenuEvent* event) override
    {
        if (!event) return;
        std::lock_guard<std::mutex> lock(callbackMutex);
        if (!acceptsCallbacks) { event->Release(); return; }
        EventSnapshot snapshot;
        snapshot.type = event->m_nType;
        snapshot.viewId = event->get_SenderId();
        if (event->m_pData) {
            switch (snapshot.type) {
            case ASC_MENU_EVENT_TYPE_CEF_EXECUTE_COMMAND: {
                auto* data = static_cast<CAscExecCommand*>(event->m_pData);
                snapshot.command = QString::fromStdWString(data->get_Command());
                if (snapshot.command == QStringLiteral("error:page")
                    || snapshot.command == QStringLiteral("openoffice:command")
                    || snapshot.command == QStringLiteral("openoffice:toolbox")
                    || snapshot.command == QStringLiteral("openoffice:feel"))
                    snapshot.detail = QString::fromStdWString(data->get_Param());
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_DOCUMENT_NAME: {
                auto* data = static_cast<CAscDocumentName*>(event->m_pData);
                snapshot.viewId = data->get_Id();
                snapshot.path = QString::fromStdWString(data->get_Path());
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_MODIFY_CHANGED: {
                auto* data = static_cast<CAscDocumentModifyChanged*>(event->m_pData);
                snapshot.viewId = data->get_Id(); snapshot.flag = data->get_Changed();
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_ONSAVE: {
                auto* data = static_cast<CAscDocumentOnSaveData*>(event->m_pData);
                snapshot.viewId = data->get_Id(); snapshot.flag = data->get_IsCancel();
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_SAVE: {
                auto* data = static_cast<CAscLocalSaveFileDialog*>(event->m_pData);
                snapshot.viewId = data->get_Id();
                snapshot.path = QString::fromStdWString(data->get_Path());
                snapshot.formats = data->get_SupportFormats();
                break;
            }
            case ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_SAVE_YES_NO:
                snapshot.viewId = static_cast<CAscEditorSaveQuestion*>(event->m_pData)->get_Id();
                break;
            case ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_OPENFILENAME_DIALOG:
            case ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_ADDIMAGE: {
                auto* data = static_cast<CAscLocalOpenFileDialog*>(event->m_pData);
                snapshot.viewId = data->get_Id();
                snapshot.detail = QString::fromStdWString(data->get_Filter());
                snapshot.flag = data->get_IsMultiselect();
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_ONBEFORE_PRINT_END: {
                auto* data = static_cast<CAscPrintEnd*>(event->m_pData);
                snapshot.viewId = data->get_Id();
                snapshot.pageCount = data->get_PagesCount();
                snapshot.currentPage = data->get_CurrentPage();
                snapshot.detail = QString::fromStdWString(data->get_Options());
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_ONOPENLINK:
                snapshot.detail = QString::fromStdWString(static_cast<CAscOnOpenExternalLink*>(event->m_pData)->get_Url());
                break;
            case ASC_MENU_EVENT_TYPE_UI_THREAD_MESSAGE: {
                auto* data = static_cast<CAscUIThreadMessage*>(event->m_pData);
                snapshot.messageType = data->get_Type();
                snapshot.arguments = data->GetArgs();
                break;
            }
            case ASC_MENU_EVENT_TYPE_CEF_ONCLOSE:
            case ASC_MENU_EVENT_TYPE_CEF_ONBEFORECLOSE:
                snapshot.viewId = static_cast<CAscTypeId*>(event->m_pData)->get_Id();
                break;
            default: break;
            }
        }
        event->Release(); // Exactly one release; queued work owns only value copies.
        QMetaObject::invokeMethod(owner, [this, snapshot] { handle(snapshot); }, Qt::QueuedConnection);
    }

    void handleRetiring(const EventSnapshot& event)
    {
        switch (event.type) {
        case ASC_MENU_EVENT_TYPE_CEF_DESTROYWINDOW:
            if (QPointer<EditorHost> view = retiring.take(event.viewId)) view->deleteLater();
            releaseStagedForView(event.viewId);
            log("retired_view_destroyed", event.type, event.viewId);
            break;
        case ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_SAVE:
            replySavePath(event.viewId, QString(), 0); // Never leave a closing view waiting.
            break;
        case ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_OPENFILENAME_DIALOG:
        case ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_ADDIMAGE:
            replyOpenFiles(event.viewId, event.type, {});
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONBEFORE_PRINT_END:
            endPrint(event.viewId);
            break;
        case ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_SAVE_YES_NO:
            answerSaveQuestion(event.viewId);
            break;
        default: break;
        }
    }

    void handleIncoming(const EventSnapshot& event)
    {
        const bool loading = pending.active
            && (pending.operation == EngineOperation::Open || pending.operation == EngineOperation::Create);
        switch (event.type) {
        case ASC_MENU_EVENT_TYPE_CEF_MODIFY_CHANGED:
            incomingModified = event.flag;
            break;
        case ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_SAVE:
            replySavePath(event.viewId, QString(), 0); // A loading document cannot be saved yet.
            break;
        case ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_OPENFILENAME_DIALOG:
        case ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_ADDIMAGE:
            replyOpenFiles(event.viewId, event.type, {});
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONBEFORE_PRINT_END:
            endPrint(event.viewId);
            break;
        case ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_SAVE_YES_NO:
            answerSaveQuestion(event.viewId);
            break;
        case ASC_MENU_EVENT_TYPE_CEF_EXECUTE_COMMAND:
            if (event.command == QStringLiteral("error:page")) {
                lastNativeError = event.detail;
                abandonIncoming(refused("native_page_error", QStringLiteral("编辑器加载失败：")
                    + event.detail.left(2048) + QStringLiteral("；已保留当前文档。")));
            } else if (event.command.contains(QStringLiteral("doc:onready")) && loading) {
                completeLoad(true);
            }
            break;
        case ASC_MENU_EVENT_TYPE_CEF_DESTROYWINDOW:
            if (incomingHost) {
                incomingHost->detachNativePointer();
                incomingHost->deleteLater();
            }
            releaseStagedForView(event.viewId);
            incomingHost = nullptr;
            incomingViewId = -1;
            incomingModified = false;
            show(host);
            finish(refused("native_view_closed", QStringLiteral("新文档视图在加载完成前关闭；已保留当前文档。")));
            emit owner->capabilitiesChanged();
            break;
        case ASC_MENU_EVENT_TYPE_PAGE_CRASH:
            abandonIncoming(refused("native_renderer_crashed", QStringLiteral("新文档的编辑器进程已停止；已保留当前文档。")));
            break;
        default: break;
        }
    }

    void handleSaveDialog(const EventSnapshot& event)
    {
        const int format = editableFormat(currentKind);
        const bool editable = format && (event.formats.empty()
            || std::find(event.formats.begin(), event.formats.end(), format) != event.formats.end());
        const bool current = event.viewId == viewId && viewId >= 0 && !faulted;
        if (current && pending.active && pending.operation == EngineOperation::Save) {
            // Host-requested first save or Save As: hand over the destination
            // the user chose; the native side converts and reports back.
            replySavePath(event.viewId, editable ? pending.path : QString(), format);
            if (!editable)
                finish(refused("save_format_unsupported", QStringLiteral("编辑器没有提供与文档相同的保存格式，已取消保存。")));
            return;
        }
        if (current && !pending.active && ready && editable && dialogViewId < 0 && !uiBusy()) {
            // The editor's own Save As command, or saving a new document from
            // inside the editor. The UI answers through requestSave/cancel.
            dialogViewId = event.viewId;
            log("save_destination_requested", event.type, event.viewId);
            emit owner->saveDestinationRequested(event.path, currentKind);
            return;
        }
        // A copy in another format (导出为 PDF and the editor's 下载为).
        if (current && !pending.active && ready && !editable && dialogViewId < 0 && !uiBusy()
            && beginExport(event))
            return;
        // Other formats and requests during other work: never leave the native dialog waiting.
        replySavePath(event.viewId, QString(), format);
    }

    void handle(const EventSnapshot& event)
    {
        if (!manager) return;
        if (event.type == ASC_MENU_EVENT_TYPE_CEF_CHECK_KEYBOARD) {
            // Keep the native polling work, but do not write/flush a log line
            // every 100 ms. Document, error and lifecycle events remain logged.
            manager->CheckKeyboard();
            return;
        }
        log("native_event", event.type, event.viewId);
        // The page runs in a helper process of its own; after a crash the editor starts another one.
        if (event.type == ASC_MENU_EVENT_TYPE_PAGE_LOAD_END)
            endChildrenWithThisProcess(QStringLiteral("editors_helper.exe"));
        if (event.type == ASC_MENU_EVENT_TYPE_UI_THREAD_MESSAGE) {
            // Preserve the upstream host's UI-thread routing without carrying
            // a borrowed event/payload pointer across the thread boundary.
            auto* routed = new CAscCefMenuEvent(ASC_MENU_EVENT_TYPE_UI_THREAD_MESSAGE);
            routed->put_SenderId(event.viewId);
            auto* data = new CAscUIThreadMessage;
            data->put_Type(event.messageType);
            data->GetArgs() = event.arguments;
            routed->m_pData = data;
            manager->Apply(routed);
            return;
        }
        if (retiring.contains(event.viewId)) { handleRetiring(event); return; }
        if (incomingViewId >= 0 && event.viewId == incomingViewId) { handleIncoming(event); return; }
        if (event.type == ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_SAVE) { handleSaveDialog(event); return; }
        if (event.type == ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_OPENFILENAME_DIALOG
            || event.type == ASC_MENU_EVENT_TYPE_CEF_LOCALFILE_ADDIMAGE) { handleOpenFiles(event); return; }
        if (event.type == ASC_MENU_EVENT_TYPE_CEF_ONBEFORE_PRINT_END) { handlePrint(event); return; }
        if (event.type == ASC_MENU_EVENT_TYPE_DOCUMENTEDITORS_SAVE_YES_NO) {
            answerSaveQuestion(event.viewId);
            if (event.viewId == viewId && pending.active && pending.operation == EngineOperation::Save)
                finish(refused("save_confirmation_unsupported", QStringLiteral("此操作需要额外的保存确认，当前原生阶段已取消该操作。")));
            return;
        }
        if (event.viewId != viewId || viewId < 0) return;
        switch (event.type) {
        case ASC_MENU_EVENT_TYPE_CEF_MODIFY_CHANGED:
            setModified(event.flag);
            break;
        case ASC_MENU_EVENT_TYPE_CEF_EXECUTE_COMMAND:
            if (event.command == QStringLiteral("openoffice:command")) {
                handleCommandReply(event.detail);
            } else if (event.command == QStringLiteral("openoffice:toolbox")) {
                const auto action = QJsonDocument::fromJson(event.detail.left(256).toUtf8()).object()["action"].toString();
                if (ready && !action.isEmpty()) emit owner->toolboxActionRequested(action);
            } else if (event.command == QStringLiteral("openoffice:feel")) {
                // Only the one known request; anything else from the page is ignored.
                const QJsonObject request = QJsonDocument::fromJson(event.detail.left(256).toUtf8()).object();
                if (ready && request.value(QStringLiteral("action")).toString() == QStringLiteral("askAi")) {
                    log("writing_feel_ask_ai", -1, viewId);
                    emit owner->assistantRequested();
                }
            } else if (event.command == QStringLiteral("error:page")) {
                lastNativeError = event.detail;
                const auto failed = refused("native_page_error", QStringLiteral("编辑器加载失败：") + event.detail.left(2048));
                if (loadingFirst()) failFirstLoad(failed);
                else fault(failed);
            } else if (event.command.contains(QStringLiteral("doc:onready")) && pending.active && !faulted
                && (pending.operation == EngineOperation::Open || pending.operation == EngineOperation::Create)) {
                completeLoad(false);
            }
            break;
        case ASC_MENU_EVENT_TYPE_CEF_DOCUMENT_NAME:
            if (pending.active && pending.operation == EngineOperation::Save && !faulted)
                pending.confirmedSavePath = canonicalFile(event.path);
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONSAVE:
            if (!exportJob.path.isEmpty() && exportJob.viewId == event.viewId) {
                finishExport();
                break;
            }
            if (pending.active && pending.operation == EngineOperation::Save && !faulted) {
                const QString actual = pending.confirmedSavePath;
                if (event.flag) {
                    finish(refused("native_save_cancelled_or_failed", QStringLiteral("引擎未确认保存；可能已取消或转换失败。")));
                } else if (!samePath(actual, canonicalFile(pending.path)) || !QFileInfo(actual).isFile()) {
                    fault(refused("save_path_unconfirmed", QStringLiteral("引擎未确认保存到所选路径，会话已停止新的保存请求。")));
                } else {
                    currentPath = actual;
                    // 保存已直接写入用户真实路径，旧临时副本可待视图释放时清理。
                    releaseStagedForView(event.viewId);
                    notStored = false;
                    setModified(editor() && editor()->GetModified());
                    finish({true, QStringLiteral("saved"), QStringLiteral("引擎已确认保存。")}, actual);
                    emit owner->capabilitiesChanged();
                }
            } else if (!pending.active && !event.flag && stagedXlsx.contains(event.viewId)) {
                // 用户在编辑器内直接按 Ctrl+S 保存了临时副本：把已补齐样式表的新文件内容写回原路径。
                // 写不回去时原文件保持原样，临时副本继续保留，文档重新算作未保存。
                const StagedXlsx& s = *stagedXlsx.constFind(event.viewId);
                notStored = !publishFile(s.tempPath, s.targetPath, true);
                log(notStored ? "staged_save_not_stored" : "staged_save_stored", event.type, event.viewId);
                setModified(editor() && editor()->GetModified());
                if (notStored)
                    emit owner->documentNotStored(QFileInfo(s.targetPath).isWritable()
                        ? QStringLiteral("没有保存：这个文件正被其他程序（如 Excel、WPS）使用。请先关闭那个程序再保存，或者用“另存为”保存到别处。")
                        : QStringLiteral("没有保存：这个文件是只读的。请用“另存为”保存到别处。"));
            }
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONCLOSE:
        case ASC_MENU_EVENT_TYPE_CEF_ONBEFORECLOSE:
            if (pending.active && pending.operation == EngineOperation::Close && !destroyRequested) {
                if (event.type == ASC_MENU_EVENT_TYPE_CEF_ONBEFORECLOSE && !pending.discard) {
                    finish(refused("unsaved_changes", QStringLiteral("引擎仍有未保存修改，已保留当前文档。")));
                } else {
                    destroyRequested = true;
                    manager->DestroyCefView(viewId, true);
                }
            }
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONFULLSCREENENTER:
            setSlideshow(true);
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONFULLSCREENLEAVE:
            setSlideshow(false);
            break;
        case ASC_MENU_EVENT_TYPE_CEF_ONOPENLINK:
            if (!event.detail.isEmpty()) emit owner->linkActivated(event.detail);
            break;
        case ASC_MENU_EVENT_TYPE_CEF_DESTROYWINDOW:
            if (host) host->detachNativePointer();
            releaseStagedForView(event.viewId);
            setSlideshow(false);
            finishExport("native_view_closed", QStringLiteral("编辑器在导出完成前关闭。"));
            if (host) host->deleteLater();
            host = nullptr;
            container = nullptr;
            stack = nullptr;
            modified = loadRequested = destroyRequested = notStored = false;
            currentPath.clear();
            currentKind = DocumentKind::Unknown;
            lastNativeError.clear();
            log("view_destroyed", event.type, event.viewId);
            ready = false;
            viewId = -1;
            dialogViewId = -1;
            if (pending.active && pending.operation == EngineOperation::Close) faulted = false;
            finishCommand(refused("native_view_closed", QStringLiteral("编辑器已关闭，无法确认命令是否已执行。")));
            if (pending.active && pending.operation == EngineOperation::Close)
                finish({true, QStringLiteral("closed"), QStringLiteral("原生编辑器已关闭。")});
            else if (pending.active)
                finish(refused("native_view_closed", QStringLiteral("编辑器在操作完成前关闭。")));
            emit owner->capabilitiesChanged();
            break;
        case ASC_MENU_EVENT_TYPE_PAGE_CRASH:
            if (loadingFirst()) failFirstLoad(refused("native_renderer_crashed", QStringLiteral("编辑器打不开这个文件，没有打开。")));
            else fault(refused("native_renderer_crashed", QStringLiteral("编辑器进程已停止；未确认操作成功。")));
            break;
        default: break;
        }
    }
};

NativeAdapter::NativeAdapter(QObject* parent) : NativeBackend(parent) {}

NativeAdapter::~NativeAdapter()
{
    if (native_) native_->stopCallbacks();
    shutdownNative();
    if (native_ && native_->viewId >= 0) {
        // A caller violated the close handshake. Avoid destroying a manager or
        // host that CEF can still reference; retain native state until process
        // exit, detach the QObject and widget, and explicitly log the failure.
        native_->log("unsafe_teardown_retained_until_process_exit");
        // Keep this listener itself alive: a native callback may already hold
        // its raw address. stopCallbacks() prevents any further QObject use.
        if (native_->editor()) native_->editor()->OnDestroyWidgetImpl();
        if (native_->host) native_->host->detachNativePointer();
        native_.release();
    }
}

EngineResult NativeAdapter::initializeNative(const QString& runtimeRoot,
    const QString& profileRoot, int argc, char** argv)
{
    if (QThread::currentThread() != thread() || !qobject_cast<QApplication*>(QCoreApplication::instance()))
        return refused("wrong_thread", QStringLiteral("原生编辑器必须在 QApplication 的界面线程初始化。"));
    if (native_) return refused("already_initialized", QStringLiteral("原生初始化已尝试；请重新启动程序。"));
    const QDir directory(runtimeRoot);
    native_ = std::make_unique<Native>(this);
    Native& state = *native_;
    const QString profile = QFileInfo(profileRoot).canonicalFilePath();
    const QString recovery = recoveryFolder(profile);
    state.eventLog.setFileName(QDir(profile).filePath(QStringLiteral("native-events.log")));
    rotateLog(state.eventLog.fileName());
    if (!state.eventLog.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        return refused("profile_unwritable", QStringLiteral("无法写入引擎开发日志。"));
    for (const QString& relative : {QStringLiteral("data/fonts"), QStringLiteral("data/cache"),
             QStringLiteral("data/recover"), QStringLiteral("templates"), QStringLiteral("disabled-plugins")})
        if (!QDir(profile).mkpath(relative) || !QDir().mkpath(recovery))
            return refused("profile_unwritable", QStringLiteral("无法创建引擎缓存目录。"));

    state.manager = std::make_unique<ApplicationManager>();
    state.manager->SetEventListener(&state);
    auto& settings = state.manager->m_oSettings;
    settings.SetUserDataPath(profile.toStdWString());
    settings.recover_path = recovery.toStdWString();
    state.drafts = recoverableDrafts(recovery);
    clearOldStagedCopies(QDir(profile).filePath(QStringLiteral("staged-xlsx")));
    settings.user_templates_path = QDir(profile).filePath(QStringLiteral("templates")).toStdWString();
    settings.spell_dictionaries_path = directory.filePath(QStringLiteral("dictionaries")).toStdWString();
    settings.file_converter_path = directory.filePath(QStringLiteral("converter")).toStdWString();
    settings.local_editors_path = directory.filePath(QStringLiteral("editors/web-apps/apps/api/documents/index.html")).toStdWString();
    // Preserve the upstream gallery location; converter/empty is a distinct
    // native resource used for blank documents, not a substitute gallery.
    settings.system_templates_path = directory.filePath(QStringLiteral("converter/templates")).toStdWString();
    settings.connection_error_path = directory.filePath(QStringLiteral("editors/webext/noconnect.html")).toStdWString();
    settings.additional_fonts_folder.push_back(directory.filePath(QStringLiteral("fonts")).toStdWString());
    settings.system_plugins_path = QDir(profile).filePath(QStringLiteral("disabled-plugins")).toStdWString();
    settings.macroses_support = false;
    settings.plugins_support = false;
    settings.country = "CN";
    // Editor URL parameters for every view, as the upstream host sets them.
    // CreateLocalFile uses them for the UI language and the zh-CN blank seed;
    // the bundled editor maps zh-CN to its Simplified Chinese "zh" locale.
    std::wstring editorParameters = L"lang=zh-CN";
    state.manager->InitAdditionalEditorParams(editorParameters);

    const bool constrained = constrainedMemory();
    if (constrained) {
        QPixmapCache::setCacheLimit(std::min(QPixmapCache::cacheLimit(), 4096));
        state.log("constrained_memory");
    }
    for (int i = 0; i < argc; ++i) {
        const QByteArray argument = argv && argv[i] ? QByteArray(argv[i]) : QByteArray();
        if (!argument.startsWith("--external-message-loop")) state.argumentStorage.push_back(argument);
    }
    if (state.argumentStorage.empty()) state.argumentStorage.push_back(QFile::encodeName(QCoreApplication::applicationFilePath()));
    // CEF also parses GetCommandLineW. ASC settings independently use explicit 1/0.
    state.argumentStorage.push_back(constrained ? "--disable-gpu-canvas2d=1" : "--disable-gpu-canvas2d=default");
    state.argumentStorage.push_back(QByteArray("--external-message-loop=1"));
    for (auto& argument : state.argumentStorage) state.arguments.push_back(argument.data());
    state.arguments.push_back(nullptr);
    const int nativeArgc = static_cast<int>(state.arguments.size()) - 1;
    CApplicationCEF::Prepare(nativeArgc, state.arguments.data());
    state.application = std::make_unique<CApplicationCEF>();
    const int result = state.application->Init_CEF(state.manager.get(), nativeArgc, state.arguments.data());
    if (state.application->IsChromiumSubprocess()) {
        state.subprocess = true;
        state.subprocessExitCode = result;
        state.log("subprocess_completed");
        return {true, QStringLiteral("cef_subprocess_completed"), QStringLiteral("CEF 子进程已结束。")};
    }
    if (result != 0 || !state.manager->externalLoopInitialized) {
        state.faulted = true;
        state.log("initialization_failed");
        return refused("native_initialization_failed", QStringLiteral("原生引擎初始化或 Qt 事件循环配置失败。"));
    }
    state.manager->CheckFonts(true);
    state.log("font_scan_started");
    state.manager->StartSpellChecker();
    state.log("spell_checker_started");
    state.manager->StartKeyboardChecker();
    state.initialized = true;
    state.log("initialized_not_roundtrip_verified");
    emit capabilitiesChanged();
    return {true, QStringLiteral("initialized"), QStringLiteral("原生引擎已初始化，可以打开或新建 DOCX、XLSX、PPTX。")};
}

EngineCapabilities NativeAdapter::capabilities() const noexcept
{
    if (!native_ || !native_->initialized || native_->faulted) return {};
    return {true, true, native_->ready, native_->ready, true, native_->ready};
}

bool NativeAdapter::canCreate(DocumentKind kind) const noexcept
{
    // Text, spreadsheets and presentations, each from its blank seed in the runtime.
    if (!capabilities().create || !editableFormat(kind)) return false;
    const QString seed = blankSeed(kind);
    return !seed.isEmpty() && QFileInfo(QDir(QCoreApplication::applicationDirPath()).filePath(seed)).isFile();
}

bool NativeAdapter::documentModified() const noexcept
{
    return native_ && native_->modified;
}

bool NativeAdapter::needsCloseHandshake() const noexcept
{
    return native_ && native_->viewId >= 0;
}

QWidget* NativeAdapter::createEditorWidget(QWidget* parent)
{
    if (!capabilities().available || !native_->onOwnerThread()) return nullptr;
    Native& state = *native_;
    if (state.container) return state.container;
    auto* box = new QWidget(parent);
    box->setObjectName(QStringLiteral("nativeEditorContainer"));
    auto* stack = new QStackedLayout(box);
    stack->setContentsMargins(0, 0, 0, 0);
    state.container = box;
    state.stack = stack;
    EditorHost* view = state.createHost();
    if (!view) {
        state.faulted = true;
        state.container = nullptr;
        state.stack = nullptr;
        delete box;
        emit capabilitiesChanged();
        return nullptr;
    }
    state.host = view;
    state.viewId = view->GetCefView()->GetId();
    view->UpdateSize(); // Supply native client pixels before browser creation.
    return box;
}

EngineResult NativeAdapter::requestOpen(quint64 requestId, const QString& path,
                                                  bool discardCurrentChanges)
{
    if (!capabilities().available) return unavailable();
    Native& state = *native_;
    const EngineResult allowed = state.admissible(requestId);
    if (!allowed.ok) return allowed;
    if (!state.editor()) return refused("editor_host_missing", QStringLiteral("请先创建原生编辑视图。"));
    if (state.dialogViewId >= 0) return refused("engine_busy", QStringLiteral("编辑器正在等待选择保存位置。"));
    const bool replacing = state.loadRequested;
    if (replacing && !discardCurrentChanges && state.currentModified())
        return refused("unsaved_changes", QStringLiteral("当前文档仍有未保存修改。"));
    const DocumentKind kind = classifyDocument(path);
    if (!editableFormat(kind))
        return refused("unsupported_document", QStringLiteral("只能打开已有、可读的 DOCX、XLSX、PPTX 文件。"));
    const QString canonical = canonicalFile(path);
    const int format = CCefViewEditor::GetFileFormat(canonical.toStdWString());
    if (format != editableFormat(kind))
        return refused("unsupported_document", QStringLiteral("文件内容和扩展名对不上（引擎没有把它识别为 .%1）。")
                                                   .arg(QFileInfo(canonical).suffix().toLower()));
    if (replacing && samePath(canonical, state.currentPath))
        return refused("already_open", QStringLiteral("该文档已在当前窗口打开。"));
    EditorHost* target = state.host;
    if (replacing) {
        // OpenLocalFile mutates the native source/recovery paths of its view:
        // load into a fresh view so a failed open cannot damage the current one.
        target = state.createHost();
        if (!target) return refused("editor_host_failed", QStringLiteral("无法为新文档创建编辑视图；已保留当前文档。"));
        state.incomingHost = target;
        state.incomingViewId = target->GetCefView()->GetId();
        state.incomingModified = false;
    }
    EngineResult accepted = state.begin(requestId, EngineOperation::Open, canonical, discardCurrentChanges, kind);
    if (!accepted.ok) return accepted; // admissible() above makes this unreachable.
    if (!replacing) {
        state.ready = false;
        state.loadRequested = true;
    }
    state.show(target); // CEF needs a visible, sized parent while the document loads.
    QString openPath = canonical;
    if (kind == DocumentKind::Spreadsheet) {
        const QString baseDir = state.eventLog.fileName().isEmpty()
            ? QDir::tempPath() : QFileInfo(state.eventLog.fileName()).absolutePath();
        const QString staged = stageXlsxWithReservedFills(canonical, QDir(baseDir).filePath(QStringLiteral("staged-xlsx")));
        if (!staged.isEmpty()) {
            openPath = staged;
            state.stagedXlsx.insert(target->GetCefView()->GetId(), {staged, canonical});
        }
    }
    state.whenFontsReady(requestId, [view = QPointer<EditorHost>(target), openPath, format] {
        if (auto* editor = Native::editorOf(view)) editor->OpenLocalFile(openPath.toStdWString(), format, L"lang=zh-CN");
    });
    emit capabilitiesChanged();
    return accepted;
}

EngineResult NativeAdapter::requestSave(quint64 requestId, const QString& path)
{
    if (!native_) return unavailable();
    if (!native_->onOwnerThread())
        return refused("wrong_thread", QStringLiteral("必须在界面线程请求引擎操作。"));
    Native& state = *native_;
    const bool answeringDialog = state.dialogViewId >= 0;
    const auto refuse = [&state](EngineResult result) {
        state.cancelDialog(); // The editor must not keep waiting for an answer.
        return result;
    };
    if (!capabilities().save || !state.editor()) return refuse(unavailable());
    const EngineResult allowed = state.admissible(requestId);
    if (!allowed.ok) return refuse(allowed);
    if (!answeringDialog && (state.editor()->IsBuilding() || state.editor()->IsSaveLocked()))
        return refused("engine_busy", QStringLiteral("引擎仍在转换或保存文档。"));
    const QString target = saveTarget(path);
    const int format = editableFormat(state.currentKind);
    if (target.isEmpty())
        return refuse(refused("invalid_save_path", QStringLiteral("请选择已有文件夹中的有效保存位置。")));
    if (!format || classifyFileName(target) != state.currentKind)
        return refuse(refused("save_format_unsupported", QStringLiteral("当前只支持保存为与文档相同的格式。")));
    const QFileInfo targetInfo(target);
    if (targetInfo.exists() && !targetInfo.isWritable())
        return refuse(refused("document_read_only", QStringLiteral("没有保存：这个文件是只读的。请用“另存为”保存到别处。")));
    // The editor itself holds the file it has open; any other holder would make the save fail.
    if (targetInfo.exists() && !samePath(target, canonicalFile(QString::fromStdWString(state.editor()->GetLocalFilePath())))
        && fileInUse(target))
        return refuse(refused("document_in_use", QStringLiteral("没有保存：这个文件正被其他程序（如 Word、Excel、WPS）使用。请先关闭那个程序再保存，或者用“另存为”保存到别处。")));
    const bool sameFile = samePath(target, state.currentPath);
    if (answeringDialog) {
        EngineResult accepted = state.begin(requestId, EngineOperation::Save, target, false, state.currentKind);
        if (!accepted.ok) return refuse(accepted);
        const int view = state.dialogViewId;
        state.dialogViewId = -1;
        state.replySavePath(view, target, format);
        return accepted;
    }
    EngineResult accepted = state.begin(requestId, EngineOperation::Save, target, false, state.currentKind);
    if (!accepted.ok) return accepted;
    const bool stagedSameFile = sameFile && state.stagedXlsx.contains(state.viewId);
    if (sameFile && !state.currentModified()) {
        // The renderer ignores a save request without changes and reports
        // nothing; the file on disk already is this document.
        QMetaObject::invokeMethod(this, [this, requestId] {
            if (native_ && native_->pending.active && native_->pending.id == requestId)
                native_->finish({true, QStringLiteral("unchanged"), QStringLiteral("文档没有新的修改，无需再次写入。")},
                                native_->currentPath);
        }, Qt::QueuedConnection);
    } else if (sameFile && !stagedSameFile) {
        state.editor()->Apply(new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_SAVE));
    } else {
        // First save of a new document, Save As, or first save of a staged styles-less .xlsx:
        // routes through LOCALFILE_SAVE -> handleSaveDialog() so the editor writes directly to target.
        Native::sendEditorCommand(state.editor(), L"file:saveas");
    }
    return accepted;
}

void NativeAdapter::flushRecovery()
{
    if(!native_ || !native_->onOwnerThread() || !native_->editor() || !native_->ready
        || native_->pending.active || native_->command.active || native_->uiBusy())return;
    // asc_Save(true) persists native change records. It keeps the source path and unsaved state.
    native_->editor()->ExecuteEditorScript("var a=(window.Asc&&window.Asc.editor)||window.editor;if(a&&a.asc_Save)a.asc_Save(true);");
}

EngineResult NativeAdapter::requestRecovery(quint64 id, const QString& path)
{
    if (!capabilities().available || !native_->editor()) return unavailable();
    Native& state = *native_;
    const EngineResult allowed = state.admissible(id);
    if (!allowed.ok) return allowed;
    if (state.loadRequested) return refused("unsaved_changes", QStringLiteral("请先关闭当前文档，再恢复草稿。"));
    const QString folder = QFileInfo(path).canonicalFilePath();
    const int index = folder.isEmpty() ? -1 : int(state.drafts.indexOf(folder));
    const DocumentKind kind = draftKind(folder);
    if (index < 0 || kind == DocumentKind::Unknown)
        return refused("no_recovery", QStringLiteral("恢复记录不存在或已失效。"));
    const EngineResult accepted = state.begin(id, EngineOperation::Open, folder, false, kind);
    if (!accepted.ok) return accepted;
    state.pending.recovery = true;
    state.ready = false;
    state.loadRequested = true;
    state.show(state.host);
    state.whenFontsReady(id, [&state, view = QPointer<EditorHost>(state.host), index] {
        auto* editor = Native::editorOf(view);
        if (editor && editor->OpenRecoverFile(index)) state.drafts.removeAt(index); // As in the editor's list.
        else state.failFirstLoad(refused("no_recovery", QStringLiteral("编辑器没有找到这份恢复记录。")));
    });
    emit capabilitiesChanged();
    return accepted;
}

void NativeAdapter::cancelSaveDestination()
{
    if (native_ && native_->onOwnerThread()) native_->cancelDialog();
}

void NativeAdapter::setEditorAppearance(bool dark)
{
    if (!native_ || !native_->onOwnerThread()) return;
    if (native_->darkAppearance == dark && !native_->appearanceChanged) {
        if (!dark) return; // nothing to undo in a view that never went dark
    }
    native_->appearanceChanged = native_->appearanceChanged || dark != native_->darkAppearance;
    native_->darkAppearance = dark;
    native_->applyAppearance();
    native_->applyWritingFeel(false); // the toolbar follows the appearance
}

void NativeAdapter::setWritingFeel(const WritingFeel& feel)
{
    if (!native_ || !native_->onOwnerThread() || native_->writingFeel == feel) return;
    native_->writingFeel = feel;
    native_->applyWritingFeel(false);
}

bool NativeAdapter::supportsEditorAction(EditorAction action) const noexcept
{
    Q_UNUSED(action); // print and PDF export work in all three editors
    return capabilities().edit && editableFormat(native_->currentKind);
}

bool NativeAdapter::triggerEditorAction(EditorAction action)
{
    if (!supportsEditorAction(action) || !native_->onOwnerThread() || !native_->editor()) return false;
    Native& state = *native_;
    if (state.pending.active || state.incomingViewId >= 0 || state.dialogViewId >= 0 || state.uiBusy())
        return false;
    switch (action) {
    case EditorAction::Print:
        // The editor's own print panel (preview, pages, paper); its Print button comes
        // back as ONBEFORE_PRINT_END, like upstream's menu command.
        Native::sendEditorCommand(state.editor(), L"file:print");
        return true;
    case EditorAction::ExportPdf:
        // The editor's download as PDF: its destination comes back as LOCALFILE_SAVE.
        state.editor()->ExecuteEditorScript(
            "(function(){try{var api=(window.Asc&&window.Asc.editor)||window.editor;"
            "if(api)api.asc_DownloadAs(new Asc.asc_CDownloadOptions(Asc.c_oAscFileType.PDF));}catch(e){}})();");
        return true;
    }
    return false;
}

void NativeAdapter::answerOpenFiles(const QStringList& paths)
{
    if (native_ && native_->onOwnerThread()) native_->answerOpenFiles(paths);
}

void NativeAdapter::answerExportDestination(const QString& path)
{
    if (native_ && native_->onOwnerThread()) native_->answerExportDestination(path);
}

void NativeAdapter::answerPrint(bool accepted)
{
    if (native_ && native_->onOwnerThread()) native_->answerPrint(accepted);
}

void NativeAdapter::stopSlideshow()
{
    if (!native_ || !native_->onOwnerThread() || !native_->slideshow) return;
    // Upstream's way out of a slideshow the host ends (ceditorwindow_p.h onFullScreen).
    if (CCefView* view = native_->manager ? native_->manager->GetViewById(native_->viewId) : nullptr) {
        auto* command = new CAscExecCommandJS;
        command->put_Command(L"editor:stopDemonstration");
        auto* event = new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_EDITOR_EXECUTE_COMMAND);
        event->m_pData = command;
        view->Apply(event); // The view releases it.
    }
}

bool NativeAdapter::supportsEditorCommand(const QString& name) const noexcept
{
    return capabilities().edit && editor_contract::editorCommandNames().contains(name) && editor_commands::fitsKind(name, native_->currentKind);
}

EngineResult NativeAdapter::requestEditorCommand(quint64 requestId, const QString& name,
                                                           const QJsonObject& arguments)
{
    if (!capabilities().edit || !native_->editor()) return unavailable();
    Native& state = *native_;
    if (!state.onOwnerThread()) return refused("wrong_thread", QStringLiteral("必须在界面线程请求引擎操作。"));
    if (!supportsEditorCommand(name)) return refused("unsupported_command", QStringLiteral("编辑器不支持这个命令。"));
    if (!requestId || state.acceptedIds.contains(requestId))
        return refused("invalid_request_id", QStringLiteral("请求编号无效或已使用。"));
    if (state.pending.active || state.incomingViewId >= 0 || state.dialogViewId >= 0 || state.uiBusy())
        return refused("engine_busy", QStringLiteral("文档操作进行中，请稍后再执行命令。"));
    if (state.command.active) return refused("engine_busy", QStringLiteral("上一条编辑器命令尚未完成。"));
    if (state.editor()->IsBuilding() || state.editor()->IsSaveLocked())
        return refused("engine_busy", QStringLiteral("引擎仍在转换或保存文档。"));
    // The engine re-checks what it executes; it does not rely on the caller.
    auto checked = arguments;
    const auto preview = name == "editor.runApi" ? checked.take("instrumented") : QJsonValue(QJsonValue::Undefined);
    const auto errorMessage = editor_contract::validateEditorArguments(name, checked);
    if (!errorMessage.isEmpty()) return refused("invalid_argument", errorMessage);
    normalizeFonts(checked);
    if (name == "text.insert" && !checked.contains("html")) {
        const auto html = insertionHtml({name, checked});
        if (!html.isEmpty()) checked["html"] = html;
    }
    if (name == "editor.runApi") {
        QString script, error;
        if (!prepareRunApiScript(checked.take("code").toString(), &script, &error))
            return refused("invalid_argument", error);
        if (!preview.isUndefined() && preview != script)
            return refused("invalid_argument", "脚本与确认内容不一致。");
        const auto kind = state.currentKind;
        checked["family"] = kind == DocumentKind::Text ? "Word" : kind == DocumentKind::Spreadsheet ? "Cell" : "Slide";
        checked["kind"] = kind == DocumentKind::Text ? "text" : kind == DocumentKind::Spreadsheet ? "spreadsheet" : "presentation";
        checked["script"] = script;
        checked["shadow"] = runApiShadowNames().join(',');
    }
    if (name == "document.insertImage" || name == "slide.insertImage") {
        const QString path = checked["path"].toString();
        const QFileInfo file(path);
        const QString canonical = file.canonicalFilePath();
        if (path.startsWith("\\\\") || path.startsWith("//") || path.contains("://") || !file.isAbsolute()
            || !file.isFile() || canonical.startsWith("//") || canonical.startsWith("\\\\")
            || !QStringList{"png","jpg","jpeg","bmp","webp"}.contains(file.suffix().toLower()) || file.size() > 32*1024*1024)
            return refused("invalid_image_path", "仅允许存在的本机图片，拒绝 URL 和网络共享路径。");
        QImageReader reader(canonical);
        const QSize size = reader.size();
        if (!size.isValid() || qint64(size.width()) * size.height() > 40000000)
            return refused("invalid_image", "图片尺寸无效或过大。");
        const QImage image = reader.read();
        QByteArray png; QBuffer buffer(&png); buffer.open(QIODevice::WriteOnly);
        if (image.isNull() || !image.save(&buffer,"PNG")) return refused("invalid_image", "无法解码图片。");
        const double width = checked["widthCm"].toDouble(12);
        checked["dataUrl"] = "data:image/png;base64," + QString::fromLatin1(png.toBase64());
        checked["imageWidth"] = width * 360000;
        const double height = checked["heightCm"].toDouble(width * image.height()/image.width());
        if(height<=0||height>100)return refused("invalid_image","图片宽高超出允许范围。");
        checked["imageHeight"] = height * 360000;
    }
    const std::string script = editor_commands::script(requestId, name, checked).toStdString();
    if (script.empty()) return refused("invalid_argument", QStringLiteral("没有这个样式，命令没有执行。"));
    state.acceptedIds.insert(requestId);
    state.command = {true, requestId, name};
    state.commandTimer->start(15000);
    state.logCommand("editor_command_accepted", requestId);
    state.editor()->ExecuteEditorScript(script);
    return {true, QStringLiteral("accepted"), QStringLiteral("命令已交给编辑器，等待它回报结果。")};
}

EngineResult NativeAdapter::requestCreate(quint64 requestId, DocumentKind kind, const QString& title,
                                                    bool discardCurrentChanges)
{
    if (!capabilities().available) return unavailable();
    Native& state = *native_;
    const EngineResult allowed = state.admissible(requestId);
    if (!allowed.ok) return allowed;
    if (!canCreate(kind))
        return refused("create_unsupported", QStringLiteral("这个版本不能新建这类文档。"));
    if (!validTitle(title, kind))
        return refused("invalid_title", QStringLiteral("新文档名称无效。"));
    if (!state.editor()) return refused("editor_host_missing", QStringLiteral("请先创建原生编辑视图。"));
    if (state.dialogViewId >= 0) return refused("engine_busy", QStringLiteral("编辑器正在等待选择保存位置。"));
    const bool replacing = state.loadRequested;
    if (replacing && !discardCurrentChanges && state.currentModified())
        return refused("unsaved_changes", QStringLiteral("当前文档仍有未保存修改。"));
    EditorHost* target = state.host;
    if (replacing) {
        target = state.createHost();
        if (!target) return refused("editor_host_failed", QStringLiteral("无法为新文档创建编辑视图；已保留当前文档。"));
        state.incomingHost = target;
        state.incomingViewId = target->GetCefView()->GetId();
        state.incomingModified = false;
    }
    EngineResult accepted = state.begin(requestId, EngineOperation::Create, {}, discardCurrentChanges, kind);
    if (!accepted.ok) return accepted;
    if (!replacing) {
        state.ready = false;
        state.loadRequested = true;
    }
    state.show(target);
    // Blank seed: converter/empty/zh-CN/new.<ext> (selected by the lang editor
    // parameter). The title names the document until its first save.
    state.whenFontsReady(requestId, [view = QPointer<EditorHost>(target), kind, title] {
        if (auto* editor = Native::editorOf(view)) editor->CreateLocalFile(editorType(kind), title.toStdWString());
    });
    emit capabilitiesChanged();
    return accepted;
}

EngineResult NativeAdapter::requestClose(quint64 requestId, bool discardChanges)
{
    if (!native_ || !native_->initialized) return unavailable();
    Native& state = *native_;
    if (!state.onOwnerThread()) return refused("wrong_thread", QStringLiteral("必须在界面线程请求引擎操作。"));
    if (!needsCloseHandshake()) return refused("no_native_view", QStringLiteral("当前没有待关闭的原生视图。"));
    if (state.dialogViewId >= 0) return refused("engine_busy", QStringLiteral("编辑器正在等待选择保存位置。"));
    if (state.currentModified() && !discardChanges)
        return refused("unsaved_changes", QStringLiteral("当前文档仍有未保存修改。"));
    const EngineResult accepted = state.begin(requestId, EngineOperation::Close, {}, discardChanges);
    if (!accepted.ok) return accepted;
    if (!state.loadRequested) {
        state.destroyRequested = true;
        state.manager->DestroyCefView(state.viewId, true);
    } else if (state.editor()) {
        state.editor()->Apply(new CAscMenuEvent(ASC_MENU_EVENT_TYPE_CEF_CLOSE));
    } else {
        // Destruction may already be in progress after a timeout. Wait for the
        // authoritative DESTROYWINDOW callback; never synthesize success.
        state.log("awaiting_native_destruction");
    }
    return accepted;
}

int NativeAdapter::subprocessResult(bool& used) const
{
    used = native_ && native_->subprocess;
    return used ? native_->subprocessExitCode : 0;
}

void NativeAdapter::shutdownNative()
{
    if (!native_) return;
    Native& state = *native_;
    if (!state.onOwnerThread()) return;
    if (!state.manager) return;
    if (needsCloseHandshake()) {
        state.log("shutdown_waits_for_close_handshake");
        return;
    }
    state.timer->stop();
    state.stopCallbacks();
    // RunMessageLoop was never entered. CloseApplication stops workers and
    // calls Close with m_bIsMessageLoopRunned=false, while the pump still exists.
    if (!state.subprocess) state.manager->CloseApplication();
    state.application.reset();
    if (state.manager) state.manager->SetEventListener(&droppedEventSink());
    state.manager.reset();
    for (const auto& s : std::as_const(state.stagedXlsx)) state.stagedCleanup << s.tempPath;
    state.stagedXlsx.clear();
    state.releaseStagedForView(-1);
    state.initialized = false;
    state.log("shutdown_completed");
    emit capabilitiesChanged();
}
} // namespace openoffice
