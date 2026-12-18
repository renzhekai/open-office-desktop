#include "main_window.h"
#include "assistant/chinese_guard.h"
#include "assistant/publish_file.h"
#include "ui/mcp_server.h"
#include <QCheckBox>
#include <QSignalBlocker>

#include "assistant/local_assistant.h"

#include <algorithm>
#include <memory>
#include "assistant/markdown_html.h"
#include "assistant/style_profile.h"
#include "engine/office_engine.h"
#include "ui/ai_settings_dialog.h"
#include "ui/assistant_art.h"
#include "ui/assistant_ball.h"
#include "ui/brand_icon.h"
#include "ui/home_widgets.h"
#include "toolbox/tools.h"
#include <QLineEdit>
#include <QMap>
#include <QInputDialog>
#include "ui/theme_tokens.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QParallelAnimationGroup>
#include <QPropertyAnimation>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QCryptographicHash>
#include <QProcess>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QKeySequence>
#include <QLabel>
#include <QAbstractButton>
#include <QGuiApplication>
#include <QMenu>
#include <QTextBrowser>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPolygonF>
#include <QPrintDialog>
#include <QPrinter>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStorageInfo>
#include <QStyle>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>
#include <QStyleHints>
#include <QtMath>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <windowsx.h>
#endif

namespace openoffice {
namespace {
class SpringSidebarFrame final : public QFrame {
public:
    explicit SpringSidebarFrame(QWidget* parent) : QFrame(parent)
    {
        connect(&slide, &Spring2DAnimator::onUpdate, this, [this](double y, double, double vy) {
            top = y;
            squeeze = qMin(2.5, qAbs(vy) * 0.0015);
            update();
        });
    }
    void select(QWidget* button)
    {
        if (active == button) return;
        if (active && !slide.isRunning()) slide.setImmediate(active->y(), 0);
        active = button;
        if (isVisible()) slide.animateTo(button->y(), 0);
        update();
    }
    QColor capsule;
protected:
    void paintEvent(QPaintEvent* e) override
    {
        QFrame::paintEvent(e);
        if (!active) return;
        QRectF box = active->geometry();
        if (slide.isRunning()) box.moveTop(top);
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen); p.setBrush(capsule); p.drawRoundedRect(box.adjusted(0, squeeze, 0, -squeeze), 8, 8);
    }
private:
    QWidget* active = nullptr;
    Spring2DAnimator slide{kSpringSlide};
    double top = 0, squeeze = 0;
};


#ifdef Q_OS_WIN
constexpr int integratedTitleHeight = 42;

// These controls share the header's QWidget backing store, not QPA's layered HWND.
class CaptionButton final : public QAbstractButton {
public:
    enum Role { Minimize, Maximize, Close };
    CaptionButton(Role role, MainWindow* owner, QWidget* parent)
        : QAbstractButton(parent), m_role(role), m_owner(owner)
    {
        setFixedSize(46, integratedTitleHeight);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
    }

    void setNativeHover(bool hot)
    {
        if (m_nativeHover != hot) { m_nativeHover = hot; update(); }
    }

    bool nativeDown() const { return m_nativeDown; }
    void setNativeDown(bool down)
    {
        if (m_nativeDown != down) { m_nativeDown = down; update(); }
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        const ThemeTokens& colors = themeTokens(m_owner->darkTheme());
        const bool down = isDown() || m_nativeDown;
        const bool hot = down || (m_role == Maximize ? m_nativeHover : underMouse());
        QPainter p(this);
        if (hot) p.fillRect(rect(), m_role == Close ? QColor(0xc4, 0x2b, 0x1c) : colors.surface3);
        if (down) p.fillRect(rect(), colors.hairlineStrong);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(hot && m_role == Close ? Qt::white : colors.inkPrimary, 1));
        p.translate(width() / 2.0, height() / 2.0);
        if (m_role == Minimize) p.drawLine(QLineF(-5, 0, 5, 0));
        else if (m_role == Close) {
            p.drawLine(QLineF(-4.5, -4.5, 4.5, 4.5));
            p.drawLine(QLineF(-4.5, 4.5, 4.5, -4.5));
        } else if (m_owner->isMaximized()) {
            p.drawPolyline(QPolygonF{{-2.5, -2.5}, {-2.5, -4.5}, {4.5, -4.5}, {4.5, 2.5}, {2.5, 2.5}});
            p.drawRect(QRectF(-4.5, -2.5, 7, 7));
        } else p.drawRect(QRectF(-4.5, -4.5, 9, 9));
    }

private:
    Role m_role;
    MainWindow* m_owner;
    bool m_nativeHover = false;
    bool m_nativeDown = false;
};
#endif

enum class Glyph { Home, Folder, Document, Grid, Slides, Save, Theme, Arrow, Spark, Collapse, Expand, Undo, Redo, Gear, Moon };

QIcon lineIcon(Glyph glyph, const QColor& color = QColor("#5377D4"), int size = 22)
{
    QPixmap image(size * 2, size * 2);
    image.setDevicePixelRatio(2);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(size / 24.0, size / 24.0);
    painter.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    switch (glyph) {
    case Glyph::Home:
        painter.drawPolyline(QPolygonF{{3, 11}, {12, 3}, {21, 11}});
        painter.drawPolyline(QPolygonF{{5, 10}, {5, 21}, {10, 21}, {10, 14}, {14, 14}, {14, 21}, {19, 21}, {19, 10}});
        break;
    case Glyph::Folder:
        painter.drawPolyline(QPolygonF{{3, 8}, {3, 5}, {9, 5}, {11, 8}, {21, 8}, {21, 20}, {3, 20}, {3, 8}});
        painter.drawLine(QPointF(3, 10), QPointF(21, 10));
        break;
    case Glyph::Document:
        painter.drawPolyline(QPolygonF{{6, 2}, {14, 2}, {19, 7}, {19, 22}, {5, 22}, {5, 2}, {6, 2}});
        painter.drawPolyline(QPolygonF{{14, 2}, {14, 8}, {19, 8}});
        painter.drawLine(QPointF(8, 12), QPointF(16, 12));
        painter.drawLine(QPointF(8, 16), QPointF(16, 16));
        break;
    case Glyph::Grid:
        painter.drawRoundedRect(QRectF(3, 3, 18, 18), 2, 2);
        painter.drawLine(QPointF(3, 9), QPointF(21, 9));
        painter.drawLine(QPointF(3, 15), QPointF(21, 15));
        painter.drawLine(QPointF(10, 3), QPointF(10, 21));
        break;
    case Glyph::Slides:
        painter.drawRoundedRect(QRectF(2, 3, 20, 14), 2, 2);
        painter.drawLine(QPointF(12, 17), QPointF(12, 21));
        painter.drawLine(QPointF(8, 22), QPointF(16, 22));
        painter.drawLine(QPointF(6, 8), QPointF(17, 8));
        painter.drawLine(QPointF(6, 12), QPointF(13, 12));
        break;
    case Glyph::Save:
        painter.drawPolyline(QPolygonF{{4, 3}, {17, 3}, {21, 7}, {21, 21}, {3, 21}, {3, 3}, {4, 3}});
        painter.drawRect(QRectF(7, 3, 9, 6));
        painter.drawRect(QRectF(7, 14, 10, 7));
        break;
    case Glyph::Theme:
        painter.drawEllipse(QRectF(6, 6, 12, 12));
        for (int angle = 0; angle < 360; angle += 45) {
            painter.save();
            painter.translate(12, 12);
            painter.rotate(angle);
            painter.drawLine(QPointF(0, -9), QPointF(0, -11));
            painter.restore();
        }
        break;
    case Glyph::Arrow:
        painter.drawLine(QPointF(4, 12), QPointF(20, 12));
        painter.drawPolyline(QPolygonF{{14, 6}, {20, 12}, {14, 18}});
        break;
    case Glyph::Spark: // the assistant and its settings: a four-pointed star
        painter.drawPolygon(QPolygonF{{12, 3}, {14, 10}, {21, 12}, {14, 14}, {12, 21}, {10, 14}, {3, 12}, {10, 10}});
        break;
    case Glyph::Collapse:
        painter.drawRoundedRect(QRectF(3, 4, 18, 16), 3, 3);
        painter.drawLine(QPointF(9, 4), QPointF(9, 20));
        painter.drawPolyline(QPolygonF{{16, 9}, {13, 12}, {16, 15}});
        break;
    case Glyph::Expand:
        painter.drawRoundedRect(QRectF(3, 4, 18, 16), 3, 3);
        painter.drawLine(QPointF(9, 4), QPointF(9, 20));
        painter.drawPolyline(QPolygonF{{13, 9}, {16, 12}, {13, 15}});
        break;
    case Glyph::Undo:
        painter.drawPolyline(QPolygonF{{9, 14}, {4, 9}, {9, 4}});
        painter.drawArc(QRectF(8.5, 9, 11, 11), 90 * 16, -180 * 16);
        painter.drawLine(QPointF(4, 9), QPointF(14, 9));
        painter.drawLine(QPointF(14, 20), QPointF(11, 20));
        break;
    case Glyph::Redo:
        painter.drawPolyline(QPolygonF{{15, 14}, {20, 9}, {15, 4}});
        painter.drawArc(QRectF(4.5, 9, 11, 11), 90 * 16, 180 * 16);
        painter.drawLine(QPointF(20, 9), QPointF(10, 9));
        painter.drawLine(QPointF(10, 20), QPointF(13, 20));
        break;
    case Glyph::Gear:
        painter.drawEllipse(QRectF(9, 9, 6, 6));
        for (int angle = 0; angle < 360; angle += 60) {
            painter.save();
            painter.translate(12, 12);
            painter.rotate(angle);
            painter.drawLine(QPointF(0, -6.5), QPointF(0, -9.5));
            painter.restore();
        }
        painter.drawEllipse(QRectF(5.5, 5.5, 13, 13));
        break;
    case Glyph::Moon:
        painter.drawArc(QRectF(4, 4, 16, 16), 60 * 16, 270 * 16);
        painter.drawArc(QRectF(9, 2, 13, 13), 200 * 16, 100 * 16);
        break;
    }
    return QIcon(image);
}

QLabel* textLabel(const QString& text, const char* objectName, QWidget* parent = nullptr)
{
    auto* label = new QLabel(text, parent);
    label->setObjectName(QString::fromLatin1(objectName));
    label->setTextFormat(Qt::PlainText);
    return label;
}

QString kindName(DocumentKind kind)
{
    switch (kind) {
    case DocumentKind::Text: return QStringLiteral("DOCX 文档");
    case DocumentKind::Spreadsheet: return QStringLiteral("XLSX 表格");
    case DocumentKind::Presentation: return QStringLiteral("PPTX 演示");
    case DocumentKind::Pdf: return QStringLiteral("PDF 文档");
    default: return QStringLiteral("未知格式");
    }
}

QString extensionFor(DocumentKind kind)
{
    switch (kind) {
    case DocumentKind::Spreadsheet: return QStringLiteral("xlsx");
    case DocumentKind::Presentation: return QStringLiteral("pptx");
    case DocumentKind::Pdf: return QStringLiteral("pdf");
    default: return QStringLiteral("docx");
    }
}

// Word-style names for new documents: 文档1.docx, 工作簿1.xlsx, 演示文稿1.pptx.
QString untitledStem(DocumentKind kind)
{
    switch (kind) {
    case DocumentKind::Spreadsheet: return QStringLiteral("工作簿");
    case DocumentKind::Presentation: return QStringLiteral("演示文稿");
    default: return QStringLiteral("文档");
    }
}

// Standard Save/Discard/Cancel buttons with Chinese labels: no Qt translation
// catalog is shipped, so QMessageBox would otherwise show English text.
// The local files a document link may open (after asking): documents, pictures and
// media that open in a viewer. Everything else is refused: programs, scripts,
// installers, shortcuts, add-ins, disk images (they mount) and macro documents.
bool opensAsDocument(const QString& suffix)
{
    static const QStringList documents{
        QStringLiteral("docx"), QStringLiteral("doc"), QStringLiteral("odt"), QStringLiteral("rtf"),
        QStringLiteral("txt"), QStringLiteral("md"), QStringLiteral("pdf"), QStringLiteral("xlsx"),
        QStringLiteral("xls"), QStringLiteral("ods"), QStringLiteral("csv"), QStringLiteral("pptx"),
        QStringLiteral("ppt"), QStringLiteral("odp"), QStringLiteral("png"), QStringLiteral("jpg"),
        QStringLiteral("jpeg"), QStringLiteral("gif"), QStringLiteral("bmp"), QStringLiteral("webp"),
        QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("mp3"), QStringLiteral("wav"),
        QStringLiteral("m4a"), QStringLiteral("mp4"), QStringLiteral("mov"), QStringLiteral("wmv")};
    return documents.contains(suffix.toLower());
}

QMessageBox::StandardButton askToSaveChanges(QWidget* parent, const QString& text)
{
    QMessageBox box(QMessageBox::Warning, QStringLiteral("保存修改"), text,
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, parent);
    box.setDefaultButton(QMessageBox::Cancel);
    box.button(QMessageBox::Save)->setText(QStringLiteral("保存"));
    box.button(QMessageBox::Discard)->setText(QStringLiteral("不保存"));
    box.button(QMessageBox::Cancel)->setText(QStringLiteral("取消"));
    return static_cast<QMessageBox::StandardButton>(box.exec());
}

bool sameFile(const QString& first, const QString& second)
{
    if (first.isEmpty() || second.isEmpty()) return false;
    const QString a = QFileInfo(first).canonicalFilePath();
    return !a.isEmpty() && a.compare(QFileInfo(second).canonicalFilePath(), Qt::CaseInsensitive) == 0;
}

QString fileSize(qint64 bytes)
{
    if (bytes < 1024) return QString::number(bytes) + QStringLiteral(" B");
    if (bytes < 1024 * 1024) return QString::number(bytes / 1024.0, 'f', 1) + QStringLiteral(" KB");
    return QString::number(bytes / (1024.0 * 1024.0), 'f', 1) + QStringLiteral(" MB");
}

QPushButton* actionButton(QAction* action, const char* name, QWidget* parent)
{
    auto* button = new QPushButton(action->icon(), action->text(), parent);
    button->setObjectName(QString::fromLatin1(name));
    button->setCursor(Qt::PointingHandCursor);
    button->setEnabled(action->isEnabled());
    button->setToolTip(action->toolTip());
    QObject::connect(button, &QPushButton::clicked, action, &QAction::trigger);
    QObject::connect(action, &QAction::changed, button, [button, action] {
        button->setEnabled(action->isEnabled());
        button->setText(action->text());
        button->setToolTip(action->toolTip());
    });
    return button;
}

} // namespace

MainWindow::MainWindow(OfficeEngine* engine, QWidget* parent)
    : QMainWindow(parent), m_engine(engine), m_openedKind(DocumentKind::Unknown),
      m_pendingOperation(EngineOperation::Open)
{
    setObjectName(QStringLiteral("openOfficeMainWindow"));
    setWindowTitle(QStringLiteral("Open Office"));
#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    // The top bar is the title bar (Qt 6.9+): content reaches up under the caption buttons.
    // OPEN_OFFICE_CLASSIC_TITLE keeps the system's own title bar (and is what tests use: the
    // offscreen platform has no title bar).
    m_integratedTitle = !qEnvironmentVariableIsSet("OPEN_OFFICE_CLASSIC_TITLE")
        && QGuiApplication::platformName() == QStringLiteral("windows");
    if (m_integratedTitle) {
        // Keep the CEF subtree native, but the header and all its buttons alien.
        QCoreApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
        // Expanded client area keeps the native resize frame. With Customize and no
        // caption hints QPA paints neither text nor glyphs on its transparent layer.
        setWindowFlags((windowFlags() & ~(Qt::WindowTitleHint | Qt::WindowSystemMenuHint
            | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint))
            | Qt::CustomizeWindowHint | Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint);
        setAttribute(Qt::WA_LayoutOnEntireRect, true);
    }
#endif
    setWindowIcon(brandIcon());
    setMinimumSize(960, 640);
    resize(1280, 800);
    buildActions();
    buildInterface();
    m_closeAfterSaveTimer = new QTimer(this);
    m_closeAfterSaveTimer->setSingleShot(true);
    m_closeAfterSaveTimer->setInterval(5000);
    connect(m_closeAfterSaveTimer, &QTimer::timeout, this, [this] {
        if (!m_waitingForSavedState) return;
        const bool closing = m_closeAfterSave;
        resetCloseAfterSave();
        refreshCapabilities();
        showFeedback(closing
            ? QStringLiteral("保存回执已收到，但未及时确认文档状态。已恢复编辑，请重试关闭。")
            : QStringLiteral("保存回执已收到，但未及时确认文档状态。已恢复编辑，请重试打开或新建。"), true);
    });
    if (m_engine) {
        m_documentModified = m_engine->documentModified();
        connect(m_engine, &OfficeEngine::operationFinished, this,
                &MainWindow::handleOperationFinished, Qt::QueuedConnection);
        connect(m_engine, &OfficeEngine::capabilitiesChanged, this,
                &MainWindow::refreshCapabilities, Qt::QueuedConnection);
        connect(m_engine, &OfficeEngine::modifiedChanged, this, [this](bool modified) {
            m_documentModified = modified;
            updateDocumentTitle();
            if (m_waitingForSavedState && (m_closeAfterSave || m_replaceAfterSave) && !modified
                && !m_engine->documentModified()) {
                // The renderer, not a successful disk-write callback, confirms
                // that its current document state is clean.
                m_closeAfterSaveTimer->stop();
                m_waitingForSavedState = false;
                if (!m_closeAfterSave) {
                    runReplaceAfterSave();
                    return;
                }
                m_closeAfterSave = false;
                refreshCapabilities();
                close();
                return;
            }
            refreshCapabilities();
        }, Qt::QueuedConnection);
        connect(m_engine, &OfficeEngine::saveDestinationRequested, this,
                &MainWindow::answerSaveDestination, Qt::QueuedConnection);
        connect(m_engine, &OfficeEngine::editorCommandFinished, this,
                &MainWindow::handleEditorCommandFinished, Qt::QueuedConnection);
        connect(m_engine, &OfficeEngine::openFilesRequested, this, &MainWindow::answerOpenFiles, Qt::QueuedConnection);
        connect(m_engine, &OfficeEngine::exportDestinationRequested, this,
                &MainWindow::answerExportDestination, Qt::QueuedConnection);
        connect(m_engine, &OfficeEngine::exportFinished, this, &MainWindow::handleExportFinished, Qt::QueuedConnection);
        connect(m_engine, &OfficeEngine::printRequested, this, &MainWindow::answerPrint, Qt::QueuedConnection);
        connect(m_engine, &OfficeEngine::printFinished, this, &MainWindow::handlePrintFinished, Qt::QueuedConnection);
        connect(m_engine, &OfficeEngine::slideshowChanged, this, &MainWindow::setSlideshow, Qt::QueuedConnection);
        connect(m_engine, &OfficeEngine::linkActivated, this, &MainWindow::openLink, Qt::QueuedConnection);
        connect(m_engine, &OfficeEngine::toolboxActionRequested, this, &MainWindow::openToolbox, Qt::QueuedConnection);
        connect(m_engine, &OfficeEngine::assistantRequested, this, &MainWindow::openAssistantFromEditor,
                Qt::QueuedConnection);
    }
    refreshCapabilities();
    applyTheme();
    applyWritingFeel();
    refreshRecentDocuments();
    if (m_aiStatusPill) m_aiStatusPill->setText(QStringLiteral("本地 AI：打开助手时检测"));
    if (aiSettings().value(QStringLiteral("ui/assistantDocked")).toBool()) {
        m_assistantBall->setArea(m_dockSpace);
        m_assistantBall->setDocked(true);
    }
}

void MainWindow::buildActions()
{
    m_homeAction = new QAction(lineIcon(Glyph::Home), QStringLiteral("开始"), this);
    m_homeAction->setObjectName(QStringLiteral("homeAction"));
    connect(m_homeAction, &QAction::triggered, this, &MainWindow::returnHome);

    m_selectFileAction = new QAction(lineIcon(Glyph::Folder), QStringLiteral("打开本地文件"), this);
    m_selectFileAction->setObjectName(QStringLiteral("selectFileAction"));
    m_selectFileAction->setShortcut(QKeySequence::Open);
    m_selectFileAction->setToolTip(QStringLiteral("选择一个文件并打开（Ctrl+O）"));
    connect(m_selectFileAction, &QAction::triggered, this, &MainWindow::chooseDocument);

    m_openDocumentAction = new QAction(lineIcon(Glyph::Arrow), QStringLiteral("打开所选文件"), this);
    m_openDocumentAction->setObjectName(QStringLiteral("openDocumentAction"));
    connect(m_openDocumentAction, &QAction::triggered, this, &MainWindow::openSelectedDocument);

    m_saveDocumentAction = new QAction(lineIcon(Glyph::Save), QStringLiteral("保存"), this);
    m_saveDocumentAction->setObjectName(QStringLiteral("saveDocumentAction"));
    m_saveDocumentAction->setShortcut(QKeySequence::Save);
    connect(m_saveDocumentAction, &QAction::triggered, this, &MainWindow::saveDocument);

    m_saveAsAction = new QAction(QStringLiteral("另存为…"), this);
    m_saveAsAction->setObjectName(QStringLiteral("saveAsDocumentAction"));
    m_saveAsAction->setShortcuts({QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S), QKeySequence(Qt::Key_F12)});
    connect(m_saveAsAction, &QAction::triggered, this, &MainWindow::saveDocumentAs);

    m_printAction = new QAction(QStringLiteral("打印…"), this);
    m_printAction->setObjectName(QStringLiteral("printAction"));
    m_printAction->setShortcut(QKeySequence::Print);
    m_printAction->setToolTip(QStringLiteral("打印（Ctrl+P）：先在编辑器里预览和选页"));
    connect(m_printAction, &QAction::triggered, this, [this] { runEditorAction(EditorAction::Print); });
    m_exportPdfAction = new QAction(QStringLiteral("导出为 PDF…"), this);
    m_exportPdfAction->setObjectName(QStringLiteral("exportPdfAction"));
    m_exportPdfAction->setToolTip(QStringLiteral("把当前文档另存一份 PDF，正在编辑的文档不变"));
    connect(m_exportPdfAction, &QAction::triggered, this, [this] { runEditorAction(EditorAction::ExportPdf); });

    m_editorPageAction = new QAction(lineIcon(Glyph::Document), QStringLiteral("编辑器"), this);
    m_editorPageAction->setObjectName(QStringLiteral("editorPageAction"));
    connect(m_editorPageAction, &QAction::triggered, this, [this] {
        if (m_documentOpened || m_pendingRequestId) m_workspace->setCurrentWidget(m_editorPage);
    });

    m_createTextAction = new QAction(QStringLiteral("新建文档"), this);
    m_createTextAction->setObjectName(QStringLiteral("createTextAction"));
    connect(m_createTextAction, &QAction::triggered, this, [this] { createDocument(DocumentKind::Text); });
    m_createSpreadsheetAction = new QAction(QStringLiteral("新建表格"), this);
    m_createSpreadsheetAction->setObjectName(QStringLiteral("createSpreadsheetAction"));
    connect(m_createSpreadsheetAction, &QAction::triggered, this, [this] { createDocument(DocumentKind::Spreadsheet); });
    m_createPresentationAction = new QAction(QStringLiteral("新建演示"), this);
    m_createPresentationAction->setObjectName(QStringLiteral("createPresentationAction"));
    connect(m_createPresentationAction, &QAction::triggered, this, [this] { createDocument(DocumentKind::Presentation); });

    m_assistantAction = new QAction(art::assistantIcon(18), QStringLiteral("助手"), this);
    m_assistantAction->setObjectName(QStringLiteral("assistantAction"));
    m_assistantAction->setCheckable(true);
    m_assistantAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A));
    m_assistantAction->setToolTip(QStringLiteral("显示或隐藏助手悬浮球（Ctrl+Shift+A）：本地指令，尚未接入模型"));
    m_assistantAction->setChecked(true); // the ball is part of the window by default
    connect(m_assistantAction, &QAction::toggled, this, [this] { updateAssistantVisibility(); });

    m_themeAction = new QAction(QStringLiteral("深色外观"), this);
    m_themeAction->setObjectName(QStringLiteral("themeAction"));
    m_themeAction->setCheckable(true);
    connect(m_themeAction, &QAction::toggled, this, [this](bool checked) {
        m_darkTheme = checked;
        m_themeAction->setText(checked ? QStringLiteral("浅色外观") : QStringLiteral("深色外观"));
        applyTheme();
    });

    // Undo and redo of the document (the editor's own, as its toolbar buttons do).
    m_undoAction = new QAction(lineIcon(Glyph::Undo, QColor("#586274"), 18), QStringLiteral("撤销"), this);
    m_undoAction->setObjectName(QStringLiteral("undoAction"));
    m_undoAction->setToolTip(QStringLiteral("撤销（Ctrl+Z）"));
    connect(m_undoAction, &QAction::triggered, this, [this] {
        runAssistantCommand({QStringLiteral("edit.undo"), {}, CommandSource::User}, {}, true);
    });
    m_redoAction = new QAction(lineIcon(Glyph::Redo, QColor("#586274"), 18), QStringLiteral("重做"), this);
    m_redoAction->setObjectName(QStringLiteral("redoAction"));
    m_redoAction->setToolTip(QStringLiteral("重做（Ctrl+Y）"));
    connect(m_redoAction, &QAction::triggered, this, [this] {
        runAssistantCommand({QStringLiteral("edit.redo"), {}, CommandSource::User}, {}, true);
    });
    m_settingsAction = new QAction(QStringLiteral("AI 与设置…"), this);
    m_settingsAction->setObjectName(QStringLiteral("settingsAction"));
    m_settingsAction->setToolTip(QStringLiteral("AI 模型与外观设置"));
    connect(m_settingsAction, &QAction::triggered, this, [this] { openAiSettings(); });
    auto* aboutAction = new QAction(QStringLiteral("关于 Open Office"), this);
    aboutAction->setObjectName(QStringLiteral("aboutAction"));
    connect(aboutAction, &QAction::triggered, this, &MainWindow::showAbout);
    auto* quitAction = new QAction(QStringLiteral("退出"), this);
    quitAction->setShortcut(QKeySequence::Quit);
    connect(quitAction, &QAction::triggered, this, &QWidget::close);
    auto* railAction = new QAction(QStringLiteral("展开 / 收起侧栏"), this);
    connect(railAction, &QAction::triggered, this, [this] {
        m_railChosen = true;
        setRailCollapsed(!m_railCollapsed, true);
    });
    // Shortcuts work without a menu bar: the actions belong to the window.
    addActions({m_selectFileAction, m_openDocumentAction, m_saveDocumentAction, m_saveAsAction, m_printAction,
                m_assistantAction, quitAction});

    // The program's menu, under its name at the left of the top bar.
    auto* shortcutHelp = new QAction("快捷键速查表", this);
    shortcutHelp->setObjectName("shortcutHelpAction");
    shortcutHelp->setShortcut(QKeySequence(Qt::Key_F1));addAction(shortcutHelp);
    connect(shortcutHelp,&QAction::triggered,this,[this]{openToolbox("shortcuts");});
    auto* toolboxShortcut = new QAction("免费工具箱",this);
    toolboxShortcut->setShortcut(QKeySequence(Qt::ALT | Qt::Key_T));addAction(toolboxShortcut);
    connect(toolboxShortcut,&QAction::triggered,this,[this]{openToolbox("convert");});
    auto* imageShortcut = new QAction("导出高清图片",this);
    imageShortcut->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E));addAction(imageShortcut);
    connect(imageShortcut,&QAction::triggered,this,[this]{openToolbox("long");});
    auto* appMenu = new QMenu(this);
    appMenu->setObjectName(QStringLiteral("appMenu"));
    appMenu->addSection(QStringLiteral("文件"));
    appMenu->addActions({m_createTextAction, m_createSpreadsheetAction, m_createPresentationAction});
    appMenu->addSeparator();
    appMenu->addActions({m_selectFileAction, m_saveDocumentAction, m_saveAsAction});
    appMenu->addSeparator();
    appMenu->addActions({m_exportPdfAction, m_printAction});
    appMenu->addSection(QStringLiteral("视图与设置"));
    appMenu->addActions({railAction, m_assistantAction, m_themeAction, m_settingsAction, aboutAction});
    appMenu->addSeparator();
    appMenu->addAction(shortcutHelp);
    appMenu->addAction(toolboxShortcut);
    appMenu->addAction(quitAction);
    auto* toolbar = new QToolBar(QStringLiteral("常用操作"), this);
    m_topBar = toolbar;
#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    if (m_integratedTitle) {
        // Keep the caption controls outside the toolbar's overflow layout.
        auto* header = new QWidget(this);
        header->setObjectName(QStringLiteral("integratedTitleBar"));
        header->setFixedHeight(integratedTitleHeight);
        toolbar->setFixedHeight(integratedTitleHeight);
        auto* row = new QHBoxLayout(header);
        row->setContentsMargins(8, 0, 0, 0);
        row->setSpacing(0);
        row->addWidget(toolbar, 1);
        m_captionSpace = new QWidget(header);
        auto* buttons = new QHBoxLayout(m_captionSpace);
        buttons->setContentsMargins(6, 0, 0, 0);
        buttons->setSpacing(0);
        auto* minimize = new CaptionButton(CaptionButton::Minimize, this, m_captionSpace);
        auto* maximize = new CaptionButton(CaptionButton::Maximize, this, m_captionSpace);
        auto* close = new CaptionButton(CaptionButton::Close, this, m_captionSpace);
        minimize->setAccessibleName(QStringLiteral("最小化"));
        close->setAccessibleName(QStringLiteral("关闭"));
        m_maximizeButton = maximize;
        for (auto* button : {minimize, maximize, close}) buttons->addWidget(button);
        connect(minimize, &QAbstractButton::clicked, this, &QWidget::showMinimized);
        connect(maximize, &QAbstractButton::clicked, this, [this] { isMaximized() ? showNormal() : showMaximized(); });
        connect(close, &QAbstractButton::clicked, this, &QWidget::close);
        row->addWidget(m_captionSpace);
        setMenuWidget(header);
        for (QWidget* part : {static_cast<QWidget*>(this), header, static_cast<QWidget*>(toolbar)}) {
            part->setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea, false);
            part->setAttribute(Qt::WA_LayoutOnEntireRect);
        }
    } else
#endif
    {
        menuBar()->hide();
        addToolBar(toolbar);
    }
    toolbar->setObjectName(QStringLiteral("mainToolBar"));
    toolbar->setMovable(false);
    toolbar->setFloatable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolbar->setIconSize(QSize(18, 18));
    m_brandButton = new QToolButton(toolbar);
    m_brandButton->setObjectName(QStringLiteral("brandButton"));
    m_brandButton->setIcon(brandIcon());
    m_brandButton->setIconSize(QSize(20, 20));
    m_brandButton->setText(QStringLiteral("Open Office"));
    m_brandButton->setToolTip(QStringLiteral("主菜单（新建、打开、保存、设置）"));
    m_brandButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_brandButton->setPopupMode(QToolButton::InstantPopup);
    m_brandButton->setMenu(appMenu);
    toolbar->addWidget(m_brandButton);
    toolbar->addSeparator();
    m_homeAction->setText(QStringLiteral("首页"));
    toolbar->addAction(m_homeAction);
    toolbar->addAction(m_editorPageAction);
    // The document's own buttons, beside its name.
    m_documentBarActions << toolbar->addSeparator();
    for (QAction* action : {m_undoAction, m_redoAction}) {
        auto* button = new QToolButton(toolbar);
        button->setDefaultAction(action);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        m_documentBarActions << toolbar->addWidget(button);
    }
    for (QAction* action : {m_saveDocumentAction, m_saveAsAction}) {
        auto* button = new QToolButton(toolbar);
        button->setDefaultAction(action);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        m_documentBarActions << toolbar->addWidget(button);
    }
    auto* spacer = new QWidget(toolbar);
    spacer->setAttribute(Qt::WA_TransparentForMouseEvents);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    toolbar->addWidget(spacer);
    auto* themeButton = new QToolButton(toolbar);
    themeButton->setDefaultAction(m_themeAction);
    themeButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
    toolbar->addWidget(themeButton);
    toolbar->addAction(m_assistantAction);
    auto* settingsButton = new QToolButton(toolbar);
    settingsButton->setDefaultAction(m_settingsAction);
    settingsButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
    toolbar->addWidget(settingsButton);
    for (QToolButton* button : toolbar->findChildren<QToolButton*>())
        button->setFocusPolicy(Qt::NoFocus);
    m_assistantAction->setText(QStringLiteral("AI 助手"));
    m_openDocumentAction->setVisible(true); // still the window's action (selection, then open)
}

void MainWindow::applyTitleBar()
{
#ifdef Q_OS_WIN
    if (!m_integratedTitle || !windowHandle()) return;
    const auto window = reinterpret_cast<HWND>(winId());
    // Retain the system menu, resize frame, animations and Snap eligibility at the
    // Win32 level, without requesting a second set of caption glyphs from Qt.
    constexpr LONG_PTR chrome = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME;
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    if ((style & chrome) != chrome) {
        SetWindowLongPtrW(window, GWL_STYLE, style | chrome);
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (m_frameHandle != winId() || m_frameDark != m_darkTheme) {
        m_frameHandle = winId();
        m_frameDark = m_darkTheme;
        const BOOL dark = m_darkTheme; // the window's thin frame follows the theme
        DwmSetWindowAttribute(window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    }
    updateCaptionSpace();
#endif
}

void MainWindow::updateCaptionSpace()
{
#ifdef Q_OS_WIN
    if (!m_captionSpace || !internalWinId()) return;
    const auto hwnd = reinterpret_cast<HWND>(internalWinId());
    int overhang = 0;
    if (IsZoomed(hwnd)) {
        // A maximized client can extend past the monitor work area by a resize border.
        RECT client{};
        MONITORINFO monitor{sizeof(MONITORINFO)};
        if (GetClientRect(hwnd, &client) && GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
            POINT right{client.right, 0};
            if (ClientToScreen(hwnd, &right)) overhang = qMax(0L, right.x - monitor.rcWork.right);
        }
    }
    m_captionSpace->layout()->setContentsMargins(6, 0, qCeil(overhang / devicePixelRatioF()), 0);
    m_captionSpace->setVisible(!isFullScreen());
    m_maximizeButton->setAccessibleName(isMaximized() ? QStringLiteral("还原") : QStringLiteral("最大化"));
    m_maximizeButton->update();
#endif
}

#ifdef Q_OS_WIN
bool MainWindow::nativeEvent(const QByteArray& type, void* message, qintptr* result)
{
    const auto* msg = static_cast<MSG*>(message);
    if (auto* maximize = static_cast<CaptionButton*>(m_maximizeButton)) {
        // Leave NC hover to Windows for Snap Layouts; own the click so DefWindowProc
        // never paints a second caption button or issues a second window command.
        switch (msg->message) {
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (msg->wParam == HTMAXBUTTON) {
                maximize->setNativeDown(true);
                *result = 0;
                return true;
            }
            break;
        case WM_NCLBUTTONUP:
            if (msg->wParam == HTMAXBUTTON) {
                const bool clicked = maximize->nativeDown();
                maximize->setNativeDown(false);
                if (clicked) maximize->click();
                *result = 0;
                return true;
            }
            break;
        case WM_NCMOUSEMOVE:
            if (msg->wParam == HTMAXBUTTON) {
                maximize->setNativeHover(true);
                TRACKMOUSEEVENT track{sizeof(TRACKMOUSEEVENT), TME_NONCLIENT | TME_LEAVE, msg->hwnd, 0};
                TrackMouseEvent(&track);
                break;
            }
            [[fallthrough]];
        case WM_NCMOUSELEAVE:
        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
        case WM_ACTIVATE:
            if (msg->message != WM_ACTIVATE || LOWORD(msg->wParam) == WA_INACTIVE) {
                maximize->setNativeDown(false);
                maximize->setNativeHover(false);
            }
            break;
        }
    }
    if (m_integratedTitle && m_topBar && msg->message == WM_NCHITTEST && !isFullScreen()) {
        POINT point{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
        RECT client{};
        GetClientRect(msg->hwnd, &client);
        ScreenToClient(msg->hwnd, &point);
        if (PtInRect(&client, point)) {
            const qreal scale = devicePixelRatioF();
            const QPoint pos(qFloor(point.x / scale), qFloor(point.y / scale));
            if (pos.y() < m_topBar->height()) {
                const int edge = IsZoomed(msg->hwnd) ? 0 : qCeil(5 * scale);
                const bool left = point.x < edge, right = point.x >= client.right - edge;
                if (point.y < edge) *result = left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
                else if (left || right) *result = left ? HTLEFT : HTRIGHT;
                else {
                    *result = HTCAPTION;
                    for (QWidget* child = childAt(pos); child && child != m_topBar && child != this; child = child->parentWidget()) {
                        if (qobject_cast<QAbstractButton*>(child)) {
                            *result = child == m_maximizeButton ? HTMAXBUTTON : HTCLIENT;
                            break;
                        }
                    }
                }
                return true;
            }
        }
    }
    return QMainWindow::nativeEvent(type, message, result);
}
#endif

bool MainWindow::event(QEvent* e)
{
    const bool handled = QMainWindow::event(e);
    if (e->type() == QEvent::WindowStateChange && m_slideshow && !m_slideshowKeepsPlace && !isFullScreen())
        endSlideshow(); // Left full screen some other way (Win+Down, another program).
#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    if (m_integratedTitle && (e->type() == QEvent::DevicePixelRatioChange || e->type() == QEvent::WindowStateChange
                             || e->type() == QEvent::ScreenChangeInternal))
        updateCaptionSpace();
#endif
    return handled;
}

void MainWindow::updateTopBar()
{
    // Undo, redo, save and save as belong to a document: only while one is open.
    const bool document = m_documentOpened && m_workspace && m_workspace->currentWidget() == m_editorPage;
    for (QAction* action : m_documentBarActions) action->setVisible(document);
    m_editorPageAction->setVisible(m_documentOpened || m_pendingRequestId); // the document's pill
    m_undoAction->setEnabled(m_documentOpened && !m_pendingRequestId);
    m_redoAction->setEnabled(m_documentOpened && !m_pendingRequestId);
    const auto& ink = themeTokens(m_darkTheme).inkSecondary;
    m_themeAction->setIcon(lineIcon(m_darkTheme ? Glyph::Moon : Glyph::Theme, ink, 18));
    m_settingsAction->setIcon(lineIcon(Glyph::Gear, ink, 18));
}

void MainWindow::buildInterface()
{
    auto* central = new QWidget(this);
    central->setObjectName(QStringLiteral("applicationSurface"));
    auto* horizontal = new QHBoxLayout(central);
    horizontal->setContentsMargins(0, 0, 0, 0);
    horizontal->setSpacing(0);

    auto* sidebar = new SpringSidebarFrame(central);
    m_sidebar = sidebar;
    sidebar->setObjectName(QStringLiteral("sidebar"));
    sidebar->setFixedWidth(200);
    auto* sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(10, 14, 10, 14);
    sideLayout->setSpacing(4);
    const auto railButton = [this, sidebar](QAction* action, const QString& text, Glyph glyph, const char* name) {
        auto* button = new QPushButton(lineIcon(glyph, QColor("#7D8696"), 18), text, sidebar);
        button->setObjectName(QString::fromLatin1(name));
        button->setProperty("fullText", text);
        button->setIconSize(QSize(18, 18));
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip(text);
        button->setEnabled(!action || action->isEnabled());
        if (action) {
            connect(button, &QPushButton::clicked, action, &QAction::trigger);
            connect(action, &QAction::changed, button, [button, action] { button->setEnabled(action->isEnabled()); });
        }
        m_railButtons << button;
        return button;
    };
    sideLayout->addWidget(railButton(m_homeAction, QStringLiteral("开始"), Glyph::Home, "homeNavButton"));
    sidebar->select(m_railButtons.last());
    m_railButtons.last()->setProperty("navActive", true); // the home page shows first
    sideLayout->addWidget(railButton(m_selectFileAction, QStringLiteral("打开文件"), Glyph::Folder, "localFilesNavButton"));
    sideLayout->addWidget(railButton(m_editorPageAction, QStringLiteral("编辑器"), Glyph::Document, "editorNavButton"));
    auto* toolsButton = railButton(nullptr, "免费工具箱", Glyph::Grid, "toolboxNavButton");
    auto* templatesButton = railButton(nullptr, "免费模板", Glyph::Slides, "templatesNavButton");
    sideLayout->addWidget(toolsButton);
    sideLayout->addWidget(templatesButton);
    connect(toolsButton, &QPushButton::clicked, this, [this] { openToolbox("convert"); });
    connect(templatesButton, &QPushButton::clicked, this, [this] { openToolbox("templates"); });
    auto* section = textLabel(QStringLiteral("扩展与偏好"), "railSectionLabel", sidebar);
    section->setContentsMargins(10, 10, 0, 2);
    sideLayout->addWidget(section);
    m_railWideOnly << section;
    auto* settingsButton = railButton(nullptr, QStringLiteral("AI 与设置"), Glyph::Spark, "aiSettingsNavButton");
    connect(settingsButton, &QPushButton::clicked, this, [this] { openAiSettings(); });
    sideLayout->addWidget(settingsButton);
    sideLayout->addStretch();
    m_railToggle = railButton(nullptr, QStringLiteral("收起侧栏"), Glyph::Collapse, "railToggleButton");
    connect(m_railToggle, &QPushButton::clicked, this, [this] {
        m_railChosen = true;
        setRailCollapsed(!m_railCollapsed, true);
    });
    sideLayout->addWidget(m_railToggle);
    auto* localNote = textLabel(QStringLiteral("基于 ONLYOFFICE"), "sidebarFootnote", sidebar);
    localNote->setContentsMargins(10, 4, 0, 0);
    sideLayout->addWidget(localNote);
    m_railWideOnly << localNote;
    horizontal->addWidget(sidebar);

    m_workspace = new QStackedWidget(central);
    m_workspace->setObjectName(QStringLiteral("workspaceStack"));
    m_homePage = new QWidget(m_workspace);
    auto* pageLayout = new QVBoxLayout(m_homePage);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new QScrollArea(m_homePage);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* content = new QWidget(scroll);
    content->setObjectName(QStringLiteral("homeContent"));
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(40, 32, 40, 24);
    layout->setSpacing(22);

    auto* hero = new QHBoxLayout;
    hero->setSpacing(10);
    auto* heading = textLabel(QStringLiteral("从一份文档开始"), "pageHeading", content);
    hero->addWidget(heading, 1, Qt::AlignBottom);
    auto* templates = new QPushButton("免费模板中心", content);
    templates->setObjectName("homeTemplatesButton");
    auto* toolbox = new QPushButton("离线工具箱", content);
    toolbox->setObjectName("homeToolboxButton");
    connect(templates, &QPushButton::clicked, this, [this] { openToolbox("templates"); });
    connect(toolbox, &QPushButton::clicked, this, [this] { openToolbox("convert"); });
    hero->addWidget(templates, 0, Qt::AlignBottom);
    hero->addWidget(toolbox, 0, Qt::AlignBottom);
    auto* selectButton = actionButton(m_selectFileAction, "selectFileButton", content);
    selectButton->setProperty("primary", true);
    selectButton->setIcon(lineIcon(Glyph::Folder, QColor("#FFFFFF"), 18));
    hero->addWidget(selectButton, 0, Qt::AlignBottom);
    layout->addLayout(hero);

    auto* engineBanner = new QFrame(content);
    m_engineBanner = engineBanner;
    engineBanner->setObjectName(QStringLiteral("engineBanner"));
    auto* bannerLayout = new QVBoxLayout(engineBanner);
    bannerLayout->setContentsMargins(18, 12, 18, 12);
    bannerLayout->setSpacing(7);
    m_engineStatusLabel = textLabel(QString(), "engineStatusLabel", engineBanner);
    m_engineStatusLabel->setWordWrap(true);
    m_engineDescriptionLabel = textLabel(QString(), "engineDescriptionLabel", engineBanner);
    m_engineDescriptionLabel->setWordWrap(true);
    bannerLayout->addWidget(m_engineStatusLabel);
    bannerLayout->addWidget(m_engineDescriptionLabel);
    layout->addWidget(engineBanner);

    m_recoveryBanner = new QFrame(content);
    m_recoveryBanner->setObjectName("recoveryBanner");
    auto* recovery = new QHBoxLayout(m_recoveryBanner);
    recovery->setContentsMargins(18, 12, 12, 12);
    m_recoveryLabel = textLabel({}, "recoveryLabel", m_recoveryBanner);
    m_recoveryLabel->setWordWrap(true);
    recovery->addWidget(m_recoveryLabel, 1);
    auto* restore = new QPushButton("恢复未保存文档", m_recoveryBanner);
    restore->setObjectName("recoveryRestoreButton");
    restore->setProperty("primary", true);
    auto* dismiss = new QPushButton("忽略", m_recoveryBanner);
    dismiss->setObjectName("recoveryDismissButton");
    recovery->addWidget(restore);
    recovery->addWidget(dismiss);
    connect(restore, &QPushButton::clicked, this, &MainWindow::restoreLatestDraft);
    connect(dismiss, &QPushButton::clicked, m_recoveryBanner, &QWidget::hide);
    layout->addWidget(m_recoveryBanner);
    m_recoveryBanner->hide();

    auto* cardsLayout = new QHBoxLayout;
    cardsLayout->setSpacing(10);
    const auto addCard = [&](CreateCard::Kind kind, const QString& title, const QString& details, QAction* action, const char* name) {
        auto* card = new CreateCard(kind, title, details, content);
        card->setObjectName(QString::fromLatin1(name));
        card->setEnabled(action->isEnabled());
        connect(card, &QAbstractButton::clicked, action, &QAction::trigger);
        connect(action, &QAction::changed, card, [card, action] { card->setEnabled(action->isEnabled()); });
        cardsLayout->addWidget(card, 1);
        m_createCards << card;
    };
    addCard(CreateCard::Kind::Text, QStringLiteral("新建文档"), QStringLiteral("文字、长文排版与样式"), m_createTextAction, "createTextButton");
    addCard(CreateCard::Kind::Spreadsheet, QStringLiteral("新建表格"), QStringLiteral("公式计算、排序筛选与图表"),
            m_createSpreadsheetAction, "createSpreadsheetButton");
    addCard(CreateCard::Kind::Presentation, QStringLiteral("新建演示"), QStringLiteral("清晰的结构与表达"),
            m_createPresentationAction, "createPresentationButton");
    layout->addLayout(cardsLayout);

    // The file picked but not opened (when it cannot be opened here yet).
    auto* selectionCard = new QFrame(content);
    m_selectionCard = selectionCard;
    selectionCard->setObjectName(QStringLiteral("selectionCard"));
    auto* selectionLayout = new QVBoxLayout(selectionCard);
    selectionLayout->setContentsMargins(20, 16, 20, 16);
    selectionLayout->setSpacing(8);
    m_selectedNameLabel = textLabel(QStringLiteral("还没有选择文件"), "selectedFileNameLabel", selectionCard);
    m_selectedNameLabel->setWordWrap(true);
    m_selectedPathLabel = textLabel(QStringLiteral("选择一个 DOCX、XLSX、PPTX 或 PDF 文件。"), "selectedFilePathLabel", selectionCard);
    m_selectedPathLabel->setWordWrap(true);
    m_selectedPathLabel->setMinimumWidth(0);
    m_selectedPathLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_selectedPathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_selectedInfoLabel = textLabel(QStringLiteral("选择操作只读取基本信息，不会改动文件。"), "selectedFileInfoLabel", selectionCard);
    m_selectedInfoLabel->setWordWrap(true);
    auto* selectionTitle = new QHBoxLayout;
    selectionTitle->addWidget(m_selectedNameLabel, 1);
    m_selectionStateLabel = textLabel(QStringLiteral("等待选择"), "selectionStateLabel", selectionCard);
    selectionTitle->addWidget(m_selectionStateLabel);
    selectionLayout->addLayout(selectionTitle);
    selectionLayout->addWidget(m_selectedPathLabel);
    auto* selectionBottom = new QHBoxLayout;
    selectionBottom->addWidget(m_selectedInfoLabel, 1);
    selectionBottom->addStretch();
    m_openButton = actionButton(m_openDocumentAction, "openDocumentButton", selectionCard);
    selectionBottom->addWidget(m_openButton);
    selectionLayout->addLayout(selectionBottom);
    layout->addWidget(selectionCard);
    selectionCard->hide();

    // 最近使用: the documents opened or saved here; empty until there is one. A document can be
    // dropped anywhere on the window.
    auto* recentHeader = new QHBoxLayout;
    recentHeader->addWidget(textLabel("最近使用", "sectionHeading", content), 1);
    m_recentSearch = new QLineEdit(content);
    m_recentSearch->setObjectName("recentSearchEdit");
    m_recentSearch->setPlaceholderText("搜索最近文档...");
    m_recentSearch->setClearButtonEnabled(true);
    m_recentSearch->setMaximumWidth(260);
    recentHeader->addWidget(m_recentSearch);
    layout->addLayout(recentHeader);
    connect(m_recentSearch, &QLineEdit::textChanged, this, &MainWindow::refreshRecentDocuments);
    m_recentBox = new QFrame(content);
    m_recentBox->setObjectName(QStringLiteral("recentCard"));
    m_recentLayout = new QVBoxLayout(m_recentBox);
    m_recentLayout->setContentsMargins(12, 12, 12, 12);
    m_recentLayout->setSpacing(0);
    layout->addWidget(m_recentBox);
    setAcceptDrops(true);

    m_feedbackLabel = textLabel(m_engine && m_engine->capabilities().available
        ? QString() : QStringLiteral("文件编辑能力接入后，将在此窗口内打开文档。"), "activityStatusLabel", content);
    m_feedbackLabel->setWordWrap(true);
    layout->addWidget(m_feedbackLabel);
    layout->addStretch(1);
    // What the local AI is doing, at the foot of the page; a click opens its settings.
    m_aiStatusPill = new QPushButton(content);
    m_aiStatusPill->setObjectName(QStringLiteral("aiStatusPill"));
    m_aiStatusPill->setCursor(Qt::PointingHandCursor);
    m_aiStatusPill->setIcon(lineIcon(Glyph::Spark, QColor("#7D8696"), 16));
    connect(m_aiStatusPill, &QPushButton::clicked, this, [this] { openAiSettings(); });
    auto* footer = new QHBoxLayout;
    footer->addWidget(m_aiStatusPill);
    footer->addStretch();
    layout->addLayout(footer);
    scroll->setWidget(content);
    pageLayout->addWidget(scroll);
    m_workspace->addWidget(m_homePage);

    m_editorPage = new QWidget(m_workspace);
    // Keep the embedded editor's native HWND subtree below the shared title bar.
    if (m_integratedTitle) m_editorPage->setAttribute(Qt::WA_DontCreateNativeAncestors);
    m_editorPage->setObjectName(QStringLiteral("editorHostPage"));
    m_editorLayout = new QVBoxLayout(m_editorPage);
    m_editorLayout->setContentsMargins(0, 0, 0, 0);
    m_editorLayout->setSpacing(0);
    m_editorTitleLabel = textLabel(QString(), "editorDocumentTitleLabel", m_editorPage);
    m_editorTitleLabel->hide(); // the name is in the top bar
    m_editorLayout->addWidget(m_editorTitleLabel);
    m_editorFeedbackLabel = textLabel(QString(), "editorActivityStatusLabel", this); // in the status bar
    m_workspace->addWidget(m_editorPage);
    horizontal->addWidget(m_workspace, 1);
    // Room for the docked assistant: the editor narrows instead of being covered.
    m_dockSpace = new QWidget(central);
    m_dockSpace->setObjectName(QStringLiteral("assistantDockSpace"));
    m_dockSpace->setFixedWidth(400);
    m_dockWidth = new QVariantAnimation(this);
    m_dockWidth->setDuration(210);
    m_dockWidth->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_dockWidth, &QVariantAnimation::valueChanged, this, [this](QVariant value) {
        m_dockSpace->setFixedWidth(value.toInt());
        m_dockSpace->parentWidget()->layout()->activate();
        m_assistantBall->followAnchor();
    });
    connect(m_dockWidth, &QVariantAnimation::finished, this, [this] {
        updateAssistantVisibility();
        m_assistantBall->followAnchor();
    });
    m_dockSpace->hide();
    horizontal->addWidget(m_dockSpace);
    setCentralWidget(central);
    // A floating window owned by this one, so it stays above the embedded editor.
    m_assistantBall = new AssistantBall(this);
    m_assistantBall->setArea(m_editorPage); // it belongs to the document page
    connect(m_assistantBall, &AssistantBall::commandSubmitted, this,
            [this](const AssistantCommand& command) { runAssistantCommand(command); });
    connect(m_assistantBall, &AssistantBall::dockRequested, this, &MainWindow::setAssistantDocked);
    connect(m_workspace, &QStackedWidget::currentChanged, this, [this] {
        updateAssistantVisibility();
        const bool editing = m_workspace->currentWidget() == m_editorPage;
        for (QPushButton* button : m_railButtons) {
            const QString name = button->objectName();
            button->setProperty("navActive", (name == QStringLiteral("homeNavButton") && !editing)
                                                 || (name == QStringLiteral("editorNavButton") && editing));
            if (button->property("navActive").toBool()) static_cast<SpringSidebarFrame*>(m_sidebar)->select(button);
            button->style()->unpolish(button);
            button->style()->polish(button);
        }
        if (!m_railChosen) setRailCollapsed(editing, true);
        if (!editing) { refreshRecentDocuments(); animateHomeCards(); }
        updateTopBar();
    });

    // The local AI is detected lazily: only when the person opens the ball.
    m_localAi = new LocalAssistant(this);
    connect(m_assistantBall, &AssistantBall::freeTextSubmitted, this, &MainWindow::askLocalAi);
    connect(m_assistantBall, &AssistantBall::setupRequested, this, [this] { openAiSettings(); });
    connect(m_assistantBall, &AssistantBall::opened, this, [this] {
        if (m_localAi->state() == LocalAiState::Unknown) m_localAi->refresh();
        else m_localAi->warmUp(); // the first answer should not wait for the model to load
        refreshQuickActions();
    });
    connect(m_assistantBall, &AssistantBall::quickActionTriggered, this, &MainWindow::runQuickAction);
    connect(m_assistantBall, &AssistantBall::draftSubmitted, this, [this](const QString& id, const QString& text) {
        const TaskSpec* spec = findTask(id);
        if (!spec) return;
        showQuickActionsFor({});
        whenLocalAiReady([this, spec, text] { startTask(*spec, {QString(), text, currentDocumentName()}); });
    });
    connect(m_assistantBall, &AssistantBall::correctionRequested, this, [this](int index) {
        applyCorrection(index, [this, index](bool ok) { m_assistantBall->markCorrection(index, ok); });
    });
    connect(m_assistantBall, &AssistantBall::allCorrectionsRequested, this, [this] { applyRemainingCorrections(0); });
    connect(m_assistantBall, &AssistantBall::stopRequested, this, [this] { m_localAi->cancel(); });
    showQuickActionsFor(QString());
    // Conversations: what the ball shows is kept; a new one begins with each start and each other document.
    m_conversation = ConversationStore::create(QString(), QString());
    connect(m_assistantBall, &AssistantBall::messageRecorded, this, &MainWindow::recordConversationMessage);
    connect(m_assistantBall, &AssistantBall::newConversationRequested, this, [this] {
        startConversation();
        refreshQuickActions();
    });
    connect(m_assistantBall, &AssistantBall::conversationListRequested, this, &MainWindow::showConversations);
    connect(m_assistantBall, &AssistantBall::conversationOpenRequested, this, &MainWindow::openConversation);
    connect(m_assistantBall, &AssistantBall::conversationRenameRequested, this, &MainWindow::renameConversation);
    connect(m_assistantBall, &AssistantBall::conversationDeleteRequested, this, &MainWindow::deleteConversation);
    connect(m_assistantBall, &AssistantBall::otherConversationsDeleteRequested, this, [this] {
        m_conversations.removeAllExcept(m_conversation.id);
        showConversations();
    });
    connect(m_assistantBall, &AssistantBall::modelChosen, this, &MainWindow::switchModel);
    connect(m_localAi, &LocalAssistant::modelsChanged, this, &MainWindow::updateModelList);
    connect(m_localAi, &LocalAssistant::stateChanged, this, [this] {
        const LocalAiState state = m_localAi->state();
        updateModelList();
        m_assistantBall->setReplyName(m_localAi->replyName());
        m_assistantBall->setStatus(m_localAi->statusText(), state == LocalAiState::Ready || state == LocalAiState::Thinking);
        if (m_aiStatusPill) m_aiStatusPill->setText(m_localAi->statusText().section(QLatin1Char('\n'), 0, 0).left(40));
        updateAssistantWorking();
        if (state == LocalAiState::Checking || state == LocalAiState::Thinking) return;
        if (state == LocalAiState::Downloading) return;
        if (m_downloadShown) {
            m_downloadShown = false;
            m_assistantBall->endReply(m_localAi->downloadStatus(), state == LocalAiState::Ready);
            m_cardOnNextState = true;
        }
        if (m_whenReady) {
            const std::function<void()> action = std::move(m_whenReady);
            m_whenReady = {};
            if (state == LocalAiState::Ready || m_allowRules) {
                action();
                return;
            }
            m_cardOnNextState = true; // explain what is missing instead
        }
        if (state == LocalAiState::Ready && m_assistantBall->expanded()) {
            m_localAi->warmUp();
            refreshQuickActions();
        }
        if (m_cardOnNextState) {
            m_cardOnNextState = false;
            showLocalAiCard();
        }
    });
    connect(m_localAi, &LocalAssistant::replyStarted, this, [this] {
        m_assistantBall->setWaitHint(waitHint());
        m_assistantBall->beginReply(m_localAi->replyName(), true);
    });
    connect(m_localAi, &LocalAssistant::replyDelta, m_assistantBall, &AssistantBall::appendReply);
    connect(m_localAi, &LocalAssistant::replyFinished, this, [this] {
        saveConversation();
    });
    connect(m_localAi, &LocalAssistant::replyFinished, this, [this](const QString& text, bool ok) {
        QList<AssistantBall::ReplyAction> actions;
        if (ok && m_documentOpened && m_openedKind == DocumentKind::Text && text.size() >= 300
            && m_localAi->state() == LocalAiState::Ready && text.size() <= 20000) {
            const auto key = documentKey();
            actions.append({QStringLiteral("插入文档"), [this, key, text] { placeDraft(key, text, false); }});
            actions.append({QStringLiteral("替换全文"), [this, key, text] { placeDraft(key, text, true); }});
        }
        m_assistantBall->endReply(text, ok, actions);
        if (m_designing && m_localAi->state() != LocalAiState::Thinking) {
            m_designing = false;
            if (ok && !m_styleTargets.isEmpty())
                showPlan(QStringLiteral("修改格式"), {}, m_styleTargets, QStringLiteral("已按大纲定位，请确认修改。"));
            m_styleTargets.clear();
        }
        updateAssistantWorking();
        adviseIfSlow();
    });
    connect(m_localAi, &LocalAssistant::commandProposed, this, &MainWindow::handleProposedCommand);
    connect(m_localAi, &LocalAssistant::taskStarted, this, [this](const QString& id) {
        const TaskSpec* spec = findTask(id);
        m_assistantBall->setWaitHint(waitHint());
        m_assistantBall->beginReply(spec && !m_localAi->cloud() ? spec->title : m_localAi->replyName(),
                                    spec && spec->output == TaskOutput::Markdown);
        updateAssistantWorking();
    });
    connect(m_localAi, &LocalAssistant::writingProgress, m_assistantBall, &AssistantBall::showWritingProgress);
    connect(m_localAi, &LocalAssistant::taskDelta, this, [this](const QString& text) {
        const TaskSpec* spec = findTask(m_localAi->runningTask());
        if (spec && (spec->output == TaskOutput::Corrections || spec->output == TaskOutput::TablePlan
                     || spec->output == TaskOutput::Choice || spec->output == TaskOutput::SlideDeck))
            return; // raw JSON is not for reading
        m_assistantBall->appendReply(text);
    });
    connect(m_localAi, &LocalAssistant::taskFinished, this, &MainWindow::finishTask);
    connect(m_localAi, &LocalAssistant::downloadProgress, this, [this](const QString& text) {
        if (!m_downloadShown) {
            m_downloadShown = true;
            m_assistantBall->beginReply(QStringLiteral("下载本地模型"));
        }
        m_assistantBall->replaceReply(text);
    });

    statusBar()->setSizeGripEnabled(true);
    m_buildStatusLabel = textLabel(QString(), "statusPrototypeLabel", this);
    m_attributionLabel = textLabel(QString(), "attributionStatusLabel", this);
    // 最大化时客户区可能延伸到屏幕外，给两端的文字留出边框空间。
    m_buildStatusLabel->setContentsMargins(14, 0, 0, 0);
    m_attributionLabel->setContentsMargins(0, 0, 14, 0);
    statusBar()->addWidget(m_buildStatusLabel);
    statusBar()->addWidget(m_editorFeedbackLabel, 1);
    statusBar()->addPermanentWidget(m_attributionLabel);
}

void MainWindow::chooseDocument()
{
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("选择本地办公文件"), QString(),
        QStringLiteral("办公文件 (*.docx *.xlsx *.pptx *.pdf);;Word 文档 (*.docx);;Excel 表格 (*.xlsx);;PowerPoint 演示 (*.pptx);;PDF 文档 (*.pdf)"));
    if (path.isEmpty()) return;
    selectDocument(path);
    const auto capabilities = m_engine ? m_engine->capabilities() : EngineCapabilities{};
    if (sameFile(m_selectedPath, path) && capabilities.available && capabilities.open && m_openDocumentAction->isEnabled())
        openSelectedDocument();
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    const QList<QUrl> urls = event->mimeData()->urls();
    if (urls.size() == 1 && urls.first().isLocalFile() && classifyDocument(urls.first().toLocalFile()) != DocumentKind::Unknown)
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event)
{
    const QList<QUrl> urls = event->mimeData()->urls();
    if (urls.size() != 1 || !urls.first().isLocalFile()) return;
    event->acceptProposedAction();
    const QString path = urls.first().toLocalFile();
    selectDocument(path);
    if (sameFile(m_selectedPath, path) && m_openDocumentAction->isEnabled()) openSelectedDocument();
}

void MainWindow::refreshRecentDocuments()
{
    if (!m_recentLayout) return;
    while (QLayoutItem* item = m_recentLayout->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    const auto keyword = QDir::fromNativeSeparators(m_recentSearch->text().trimmed());
    auto documents = recentDocuments();
    documents.removeIf([&](const auto& doc) {
        return !QDir::fromNativeSeparators(doc.path).contains(keyword, Qt::CaseInsensitive);
    });
    if (documents.isEmpty()) {
        auto* empty = new QWidget(m_recentBox);
        auto* column = new QVBoxLayout(empty);
        column->setContentsMargins(16, 22, 16, 22);
        column->setSpacing(6);
        auto* title = textLabel(keyword.isEmpty() ? QString("暂无最近打开的文件")
            : QString("没有匹配“%1”的文档").arg(m_recentSearch->text().trimmed()), "emptyTitle", empty);
        title->setTextFormat(Qt::PlainText);
        title->setWordWrap(true);
        title->setAlignment(Qt::AlignCenter);
        auto* hint = textLabel(QStringLiteral("拖入 DOCX、XLSX、PPTX 或 PDF 文件，或点击上方新建。"), "mutedLabel", empty);
        hint->setAlignment(Qt::AlignCenter);
        column->addWidget(title);
        column->addWidget(hint);
        m_recentLayout->addWidget(empty);
        return;
    }
    for (const RecentDocument& document : std::as_const(documents)) {
        auto* row = new RecentRow(document, m_recentBox);
        row->setDark(m_darkTheme);
        connect(row->pinButton(), &QAbstractButton::clicked, this, [this, path = document.path] {
            togglePinnedDocument(path);
            refreshRecentDocuments();
        });
        connect(row, &QAbstractButton::clicked, this, [this, path = document.path] {
            selectDocument(path);
            if (sameFile(m_selectedPath, path) && m_openDocumentAction->isEnabled()) openSelectedDocument();
        });
        m_recentLayout->addWidget(row);
    }
}

void MainWindow::setRailCollapsed(bool collapsed, bool animate)
{
    if (!m_sidebar) return;
    m_railCollapsed = collapsed;
    const int target = collapsed ? 52 : 200;
    for (QWidget* widget : m_railWideOnly) widget->setVisible(!collapsed);
    for (QPushButton* button : m_railButtons) {
        button->setText(collapsed ? QString() : button->property("fullText").toString());
        button->setProperty("railCollapsed", collapsed);
        button->style()->unpolish(button);
        button->style()->polish(button);
    }
    if (m_railToggle) {
        m_railToggle->setProperty("fullText", collapsed ? QStringLiteral("展开侧栏") : QStringLiteral("收起侧栏"));
        m_railToggle->setToolTip(m_railToggle->property("fullText").toString());
        if (!collapsed) m_railToggle->setText(m_railToggle->property("fullText").toString());
        m_railToggle->setIcon(lineIcon(collapsed ? Glyph::Expand : Glyph::Collapse, QColor("#7D8696"), 18));
    }
    if (!animate || motionDisabled() || !isVisible()) {
        m_sidebar->setFixedWidth(target);
        return;
    }
    // 170 ms, a smooth stop: the editor beside it widens with it.
    auto* group = new QParallelAnimationGroup(m_sidebar);
    for (const QByteArray& property : {QByteArray("minimumWidth"), QByteArray("maximumWidth")}) {
        auto* animation = new QPropertyAnimation(m_sidebar, property, group);
        animation->setDuration(170);
        animation->setEasingCurve(QEasingCurve::OutCubic);
        animation->setStartValue(m_sidebar->width());
        animation->setEndValue(target);
        group->addAnimation(animation);
    }
    group->start(QAbstractAnimation::DeleteWhenStopped);
}

void MainWindow::selectDocument(const QString& path)
{
    if (m_pendingRequestId || m_waitingForSavedState) {
        showFeedback(QStringLiteral("请等待当前文档操作结束后再选择其他文件。"), true);
        return;
    }
    const auto capabilities = m_engine ? m_engine->capabilities() : EngineCapabilities{};
    if (capabilities.available && !capabilities.open) {
        showFeedback(m_documentOpened
            ? QStringLiteral("当前窗口已打开一份文档。请在新实例中打开其他文件。")
            : QStringLiteral("当前引擎暂不可打开文档，未更改文件选择。"), true);
        return;
    }
    const QFileInfo info(path);
    const DocumentKind kind = classifyDocument(path);
    if (kind == DocumentKind::Unknown) {
        showFeedback(QStringLiteral("无法选择该文件：请使用存在且可读取的 DOCX、XLSX、PPTX 或 PDF 文件。"), true);
        return;
    }
    m_selectedPath = info.absoluteFilePath();
    m_selectedNameLabel->setText(info.fileName());
    m_selectedPathLabel->setText(m_selectedPath);
    m_selectedInfoLabel->setText(kindName(kind) + QStringLiteral("  ·  ") + fileSize(info.size())
        + QStringLiteral("  ·  修改于 ") + info.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
    m_selectionStateLabel->setText(QStringLiteral("文件已选择 · 尚未打开"));
    if (m_selectionCard) m_selectionCard->show();
    // A pending replacement (including its save prompt) still belongs to the current editor.
    if (!m_documentOpened || !m_engine->needsCloseHandshake()) m_workspace->setCurrentWidget(m_homePage);
    refreshCapabilities();
    showFeedback(QStringLiteral("已读取文件基本信息，尚未调用编辑引擎。"));
}

void MainWindow::returnHome()
{
    if (!m_engine || !m_engine->needsCloseHandshake()) {
        m_workspace->setCurrentWidget(m_homePage);
        return;
    }
    bool discard = false;
    if (documentBusy() || !prepareReplacement([this] { returnHome(); }, discard)) return;
    m_returningHome = true;
    const auto id = beginRequest(EngineOperation::Close);
    handleRequestAccepted(m_engine->requestClose(id, discard));
}

void MainWindow::openSelectedDocument()
{
    if (m_pendingRequestId || m_waitingForSavedState) return;
    const auto capabilities = m_engine ? m_engine->capabilities() : EngineCapabilities{};
    if (!capabilities.available) {
        showFeedback(QStringLiteral("ONLYOFFICE 引擎尚未接入，文件未打开。"), true);
        return;
    }
    if (!capabilities.open) {
        showFeedback(m_documentOpened
            ? QStringLiteral("当前窗口已打开一份文档。请在新实例中打开其他文件。")
            : QStringLiteral("当前引擎暂不可打开文档。"), true);
        return;
    }
    if (classifyDocument(m_selectedPath) == DocumentKind::Unknown) {
        showFeedback(QStringLiteral("所选文件已不可读取，请重新选择。"), true);
        return;
    }
    if (m_documentOpened && sameFile(m_selectedPath, m_openedPath)) {
        m_workspace->setCurrentWidget(m_editorPage);
        showFeedback(QStringLiteral("该文档已在编辑器中打开。"));
        return;
    }
    bool discardChanges = false;
    if (!prepareReplacement([this] { openSelectedDocument(); }, discardChanges)) return;
    if (!attachEditorView()) return;
    const auto requestId = beginRequest(EngineOperation::Open);
    handleRequestAccepted(m_engine->requestOpen(requestId, m_selectedPath, discardChanges));
}

bool MainWindow::attachEditorView()
{
    // One editor container per session. The backend swaps document views inside
    // it; CEF view destruction belongs to the backend's lifecycle, and replacing
    // QWidget children is not a safe way to close CEF.
    if (m_editorView) return true;
    QWidget* editor = m_engine->createEditorWidget(m_editorPage);
    if (!editor) {
        showFeedback(QStringLiteral("引擎没有提供编辑视图，未进入编辑状态。"), true);
        return false;
    }
    m_editorView = editor;
    m_editorLayout->addWidget(editor, 1);
    return true;
}

void MainWindow::createDocument(DocumentKind kind)
{
    if (m_pendingRequestId || m_waitingForSavedState) return;
    const auto capabilities = m_engine ? m_engine->capabilities() : EngineCapabilities{};
    if (!capabilities.available || !m_engine->canCreate(kind)) {
        showFeedback(capabilities.available
            ? QStringLiteral("当前版本暂不支持新建此类文档。")
            : QStringLiteral("ONLYOFFICE 引擎尚未接入，无法创建文档。"), true);
        return;
    }
    bool discardChanges = false;
    if (!prepareReplacement([this, kind] { createDocument(kind); }, discardChanges)) return;
    if (!attachEditorView()) return;
    m_pendingTitle = untitledStem(kind) + QString::number(m_untitledCounts.value(static_cast<int>(kind)) + 1)
        + QLatin1Char('.') + extensionFor(kind);
    const auto requestId = beginRequest(EngineOperation::Create);
    handleRequestAccepted(m_engine->requestCreate(requestId, kind, m_pendingTitle, discardChanges));
}

void MainWindow::saveDocument()
{
    const auto capabilities = m_engine ? m_engine->capabilities() : EngineCapabilities{};
    if (m_pendingRequestId || m_waitingForSavedState || !m_documentOpened || !capabilities.available || !capabilities.save) {
        resetCloseAfterSave();
        showFeedback(QStringLiteral("当前没有可保存的编辑文档。"), true);
        return;
    }
    QString destination = m_openedPath;
    if (destination.isEmpty()) {
        // A new document has no path yet: its first save chooses one.
        destination = chooseSaveDestination(m_untitledTitle, m_openedKind, QStringLiteral("保存文档"));
        if (destination.isEmpty()) {
            resetCloseAfterSave();
            showFeedback(QStringLiteral("已取消保存。"));
            return;
        }
    }
    const auto requestId = beginRequest(EngineOperation::Save);
    handleRequestAccepted(m_engine->requestSave(requestId, destination));
}

void MainWindow::saveDocumentAs()
{
    const auto capabilities = m_engine ? m_engine->capabilities() : EngineCapabilities{};
    if (m_pendingRequestId || m_waitingForSavedState || !m_documentOpened || !capabilities.available
        || !capabilities.saveAs) {
        showFeedback(QStringLiteral("当前没有可另存的编辑文档。"), true);
        return;
    }
    const QString destination = chooseSaveDestination(m_openedPath.isEmpty() ? m_untitledTitle : m_openedPath,
                                                      m_openedKind, QStringLiteral("另存为"));
    if (destination.isEmpty()) return;
    // The session continues with the new file only after the engine confirms it.
    const auto requestId = beginRequest(EngineOperation::Save);
    handleRequestAccepted(m_engine->requestSave(requestId, destination));
}

void MainWindow::answerSaveDestination(const QString& suggestedPath, DocumentKind kind)
{
    // The embedded editor waits for this answer (its own Save As command, or
    // saving a new document from inside the editor).
    if (m_pendingRequestId || m_waitingForSavedState || !m_documentOpened) {
        m_engine->cancelSaveDestination();
        return;
    }
    const QString suggestion = QFileInfo(suggestedPath).fileName().isEmpty() ? m_untitledTitle : suggestedPath;
    const QString destination = chooseSaveDestination(suggestion, kind, QStringLiteral("保存文档"));
    if (destination.isEmpty()) {
        m_engine->cancelSaveDestination();
        showFeedback(QStringLiteral("已取消保存。"));
        return;
    }
    const auto requestId = beginRequest(EngineOperation::Save);
    handleRequestAccepted(m_engine->requestSave(requestId, destination));
}

QString MainWindow::chooseSaveDestination(const QString& suggestedPath, DocumentKind kind, const QString& caption)
{
    if (m_saveDestinationChooser) return m_saveDestinationChooser(suggestedPath, kind);
    QString start = suggestedPath.isEmpty() ? untitledStem(kind) + QStringLiteral("1.") + extensionFor(kind)
                                            : QDir::fromNativeSeparators(suggestedPath);
    if (QFileInfo(start).isRelative())
        start = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(start);
    const QString extension = extensionFor(kind);
    QFileDialog dialog(this, caption, start, kindName(kind) + QStringLiteral(" (*.") + extension + QLatin1Char(')'));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(extension); // Overwrite confirmation stays on.
    dialog.selectFile(start);
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) return {};
    return dialog.selectedFiles().constFirst();
}

static QByteArray sheetDigest(const QString& path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) return {};
    return hash.result();
}

// 在原编辑会话里直接回放新增条件格式会使 PDF 漏掉命中的颜色。
// 只转换刚保存并核对过的副本，不重新打开编辑器，不破坏用户的撤销栈。
bool MainWindow::exportSavedConditionalSheet()
{
    const auto cli = QCoreApplication::applicationDirPath() + "/openoffice-cli.exe";
    if (m_savedSheetHash.isEmpty() || m_documentModified || m_engine->documentModified()
        || !QFileInfo::exists(cli)) return false;
    const bool menu = !m_pdfTemp;
    auto temp = menu ? std::make_unique<QTemporaryDir>() : nullptr;
    auto* dir = menu ? temp.get() : m_pdfTemp.get();
    if (!dir->isValid()) return false;
    const auto input = dir->filePath("sheet.xlsx"), output = dir->filePath("export.pdf");
    if (!QFile::copy(m_openedPath, input) || sheetDigest(input) != m_savedSheetHash) return false;
    if (menu) {
        const QFileInfo info(m_openedPath);
        const auto start = info.dir().filePath(info.completeBaseName() + ".pdf");
        QString target;
        if (m_exportDestinationChooser) target = m_exportDestinationChooser(start, "pdf");
        else {
            QFileDialog dialog(this, "导出为 PDF", start, "PDF 文件 (*.pdf)");
            dialog.setAcceptMode(QFileDialog::AcceptSave);
            dialog.setDefaultSuffix("pdf");
            dialog.selectFile(start);
            if (dialog.exec() == QDialog::Accepted) target = dialog.selectedFiles().value(0);
        }
        logEditorRequest({{"event","export.destination"},{"format","pdf"},{"chosen",!target.isEmpty()}});
        if (target.isEmpty()) { showFeedback("已取消导出。"); return true; }
        if (sameFile(target, m_openedPath) || !target.endsWith(".pdf", Qt::CaseInsensitive)) {
            showFeedback("请选择另一个 PDF 文件。", true);
            return true;
        }
        m_pdfTarget = target;
        m_pdfOverwrite = QFileInfo::exists(target);
        m_pdfTemp = std::move(temp);
    }
    showFeedback("正在导出 PDF…");
    auto* process = new QProcess(this);
    const auto finish = [this, process, output](bool ok) {
        process->deleteLater();
        handleExportFinished({ok, ok ? "sheet_pdf" : "export_failed", {}}, output);
    };
    connect(process, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus status) {
        finish(code == 0 && status == QProcess::NormalExit);
    });
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false);
    });
    process->start(cli, {"convert", input, output});
    return true;
}

void MainWindow::runEditorAction(EditorAction action)
{
    const bool print = action == EditorAction::Print;
    if (!m_documentOpened || documentBusy() || !m_engine || !m_engine->supportsEditorAction(action)) {
        showFeedback(print ? QStringLiteral("当前没有可打印的文档。") : QStringLiteral("当前没有可导出的文档。"), true);
        return;
    }
    m_workspace->setCurrentWidget(m_editorPage);
    logEditorRequest({{QStringLiteral("event"), print ? QStringLiteral("print.menu") : QStringLiteral("export.menu")}});
    if (m_pdfTemp) { showFeedback("正在导出 PDF，请稍后再试。"); return; }
    if (action == EditorAction::ExportPdf && exportSavedConditionalSheet()) return;
    if (!m_engine->triggerEditorAction(action))
        showFeedback(QStringLiteral("编辑器正忙（正在保存、导出或打印），请稍后再试。"), true);
}

void MainWindow::answerOpenFiles(const QString& filter, bool multiple)
{
    // The editor waits for this answer (插入图片, and other files it asks for).
    QStringList files;
    if (m_documentOpened && m_openFilesChooser) {
        files = m_openFilesChooser(filter, multiple);
    } else if (m_documentOpened) {
        // The formats the editor reads (upstream desktop-apps cfiledialog.cpp).
        const bool images = filter == QStringLiteral("image") || filter == QStringLiteral("images");
        QString filters = QStringLiteral("所有文件 (*)");
        if (images) {
            filters = QStringLiteral("图片 (*.png *.jpg *.jpeg *.jpe *.jfif *.jif *.gif *.bmp *.tif *.tiff *.svg *.webp "
                                     "*.heic *.heif *.avif);;") + filters;
        } else if (filter == QStringLiteral("word")) {
            filters = QStringLiteral("文档 (*.docx *.doc *.odt *.rtf *.txt);;") + filters;
        } else if (filter == QStringLiteral("cell")) {
            filters = QStringLiteral("表格 (*.xlsx *.xls *.ods *.csv);;") + filters;
        } else if (filter == QStringLiteral("slide")) {
            filters = QStringLiteral("演示文稿 (*.pptx *.ppt *.odp);;") + filters;
        } else if (filter == QStringLiteral("csv/txt")) {
            filters = QStringLiteral("文本 (*.txt *.csv);;") + filters;
        } else if (filter == QStringLiteral("video")) {
            filters = QStringLiteral("视频 (*.mp4 *.mov *.avi *.wmv *.mkv *.webm);;") + filters;
        } else if (filter == QStringLiteral("audio")) {
            filters = QStringLiteral("音频 (*.mp3 *.wav *.m4a *.wma *.ogg *.flac);;") + filters;
        } else if (filter.contains(QStringLiteral("xml"))) {
            filters = QStringLiteral("XML (*.xml);;") + filters;
        }
        const QString start = !m_lastInsertFolder.isEmpty() ? m_lastInsertFolder
            : QStandardPaths::writableLocation(images ? QStandardPaths::PicturesLocation : QStandardPaths::DocumentsLocation);
        const QString caption = images ? QStringLiteral("插入图片") : QStringLiteral("选择文件");
        if (multiple) {
            files = QFileDialog::getOpenFileNames(this, caption, start, filters);
        } else if (const QString file = QFileDialog::getOpenFileName(this, caption, start, filters); !file.isEmpty()) {
            files << file;
        }
        if (!files.isEmpty()) m_lastInsertFolder = QFileInfo(files.constFirst()).absolutePath();
    }
    logEditorRequest({{QStringLiteral("event"), QStringLiteral("openFiles")}, {QStringLiteral("filter"), filter},
                      {QStringLiteral("multiple"), multiple}, {QStringLiteral("files"), int(files.size())}});
    m_engine->answerOpenFiles(files);
}

void MainWindow::answerExportDestination(const QString& suggestedPath, const QString& format)
{
    // The editor waits for this answer (导出为 PDF, or its own 下载为).
    QString destination;
    if (m_pdfTemp) {
        if (format.compare("pdf", Qt::CaseInsensitive)==0) destination = m_pdfTemp->filePath("export.pdf");
    } else if (m_documentOpened && m_exportDestinationChooser) {
        destination = m_exportDestinationChooser(suggestedPath, format);
    } else if (m_documentOpened) {
        QString start = QDir::fromNativeSeparators(suggestedPath);
        if (QFileInfo(start).isRelative())
            start = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(start);
        const QString name = format.toUpper();
        QFileDialog dialog(this, QStringLiteral("导出为 %1").arg(name), start,
                           QStringLiteral("%1 文件 (*.%2)").arg(name, format));
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix(format); // Overwrite confirmation stays on.
        dialog.selectFile(start);
        if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty())
            destination = dialog.selectedFiles().constFirst();
    }
    logEditorRequest({{QStringLiteral("event"), QStringLiteral("export.destination")}, {QStringLiteral("format"), format},
                      {QStringLiteral("chosen"), !destination.isEmpty()}});
    if (destination.isEmpty()) showFeedback(QStringLiteral("已取消导出。"));
    else showFeedback(QStringLiteral("正在导出 %1…").arg(QFileInfo(destination).fileName()));
    m_engine->answerExportDestination(destination);
}

void MainWindow::handleExportFinished(const EngineResult& result, const QString& path)
{
    logEditorRequest({{QStringLiteral("event"), QStringLiteral("export.finished")}, {QStringLiteral("ok"), result.ok},
                      {QStringLiteral("code"), result.code}, {QStringLiteral("path"), path}});
    if (m_pdfTemp) {
        auto temp = std::move(m_pdfTemp);
        const auto file = temp->filePath("export.pdf");
        QFile pdf(file);
        bool written = result.ok && sameFile(path,file) && pdf.open(QIODevice::ReadOnly)
            && pdf.read(5) == "%PDF-" && pdf.seek(qMax<qint64>(0,pdf.size()-1024)) && pdf.readAll().contains("%%EOF");
        pdf.close();
        written = written && publishFile(file,m_pdfTarget,m_pdfOverwrite);
        auto done = std::move(m_pdfDone);
        m_pdfDone = {};
        showFeedback(written ? "已导出 "+m_pdfTarget : "PDF 导出失败", !written);
        if (done) done({written, written ? "exported" : "export_failed", written ? "已导出 PDF" : "PDF 导出失败",
                        {{"path",m_pdfTarget}}});
        return;
    }
    showFeedback(result.ok ? QStringLiteral("已导出：%1").arg(QDir::toNativeSeparators(path))
                           : QStringLiteral("导出失败：%1").arg(result.message), !result.ok);
}

void MainWindow::answerPrint(QPrinter* printer, int pageCount, int currentPage, bool systemDialog)
{
    // The editor has laid the pages out with the choices made in its print panel; the
    // system dialog opens only when asked for there.
    bool accepted = false;
    if (m_documentOpened && printer && m_printSetup) {
        accepted = m_printSetup(printer, pageCount, currentPage);
    } else if (m_documentOpened && printer && !systemDialog) {
        accepted = true;
    } else if (m_documentOpened && printer) {
        QPrintDialog dialog(printer, this);
        dialog.setWindowTitle(QStringLiteral("打印"));
        dialog.setMinMax(1, pageCount);
        dialog.setOption(QAbstractPrintDialog::PrintPageRange, true);
        dialog.setOption(QAbstractPrintDialog::PrintToFile, true);
        dialog.setOption(QAbstractPrintDialog::PrintCurrentPage, currentPage > 0);
        accepted = dialog.exec() == QDialog::Accepted;
    }
    logEditorRequest({{QStringLiteral("event"), QStringLiteral("print.setup")}, {QStringLiteral("pages"), pageCount},
                      {QStringLiteral("systemDialog"), systemDialog}, {QStringLiteral("accepted"), accepted}});
    if (accepted) showFeedback(QStringLiteral("正在打印…"));
    m_engine->answerPrint(accepted);
}

void MainWindow::handlePrintFinished(const EngineResult& result)
{
    logEditorRequest({{QStringLiteral("event"), QStringLiteral("print.finished")}, {QStringLiteral("ok"), result.ok},
                      {QStringLiteral("code"), result.code}, {QStringLiteral("message"), result.message}});
    if (result.code == QStringLiteral("print_cancelled")) showFeedback(result.message);
    else showFeedback(result.ok ? result.message : QStringLiteral("没有打印：%1").arg(result.message), !result.ok);
}

void MainWindow::setSlideshow(bool active)
{
    // The editor's slideshow: only the slides, full screen; everything comes back after.
    if (active == m_slideshow) return;
    if (active && !m_documentOpened) {
        m_engine->stopSlideshow();
        return;
    }
    m_slideshow = active;
    logEditorRequest({{QStringLiteral("event"), active ? QStringLiteral("slideshow.start") : QStringLiteral("slideshow.end")}});
    if (active) {
        m_slideshowWasMaximized = isMaximized();
        m_workspace->setCurrentWidget(m_editorPage);
        m_topBar->hide();
        m_sidebar->hide();
        statusBar()->hide();
        updateAssistantVisibility();
        if (!m_slideshowKeepsPlace) showFullScreen();
        return;
    }
    m_topBar->show();
    m_sidebar->show();
    statusBar()->show();
    if (!m_slideshowKeepsPlace && isFullScreen()) {
        if (m_slideshowWasMaximized) showMaximized();
        else showNormal();
    }
    updateAssistantVisibility();
}

void MainWindow::endSlideshow()
{
    if (!m_slideshow) return;
    m_engine->stopSlideshow();
    setSlideshow(false);
}

LinkDecision linkDecision(const QUrl& url)
{
    if (!url.isValid() || url.isRelative()) return LinkDecision::Refuse;
    const QString scheme = url.scheme().toLower();
    if (scheme == QStringLiteral("http") || scheme == QStringLiteral("https"))
        return url.host().isEmpty() ? LinkDecision::Refuse : LinkDecision::Open;
    if (scheme == QStringLiteral("mailto"))
        return url.path().isEmpty() ? LinkDecision::Refuse : LinkDecision::Open;
    if (scheme == QStringLiteral("file")) {
        // Only this computer's files. A share on another computer (\\server) is refused before
        // the file system is touched: even looking a file up there sends the Windows login.
        const QString local = url.toLocalFile();
        if (!url.host().isEmpty() || local.isEmpty() || local.startsWith(QStringLiteral("//"))
            || local.startsWith(QStringLiteral("\\\\")))
            return LinkDecision::Refuse;
        const QFileInfo file(local);
        if (file.isDir() || (file.isFile() && opensAsDocument(file.suffix()))) return LinkDecision::Ask;
        return LinkDecision::Refuse;
    }
    return LinkDecision::Refuse;
}

void MainWindow::openLink(const QString& text)
{
    if (!m_documentOpened) return;
    const QUrl url(text.trimmed(), QUrl::TolerantMode);
    const LinkDecision decision = linkDecision(url);
    // A burst of links (a macro) opens nothing after the first.
    const bool burst = m_lastLink.isValid() && m_lastLink.elapsed() < 500;
    logEditorRequest({{QStringLiteral("event"), QStringLiteral("link")}, {QStringLiteral("url"), url.toString()},
                      {QStringLiteral("decision"), burst ? QStringLiteral("dropped")
                                                   : decision == LinkDecision::Open ? QStringLiteral("open")
                                                   : decision == LinkDecision::Ask ? QStringLiteral("ask")
                                                                                   : QStringLiteral("refuse")}});
    if (burst) return;
    m_lastLink.start();
    if (decision == LinkDecision::Refuse) {
        showFeedback(QStringLiteral("没有打开这个链接：只打开网页、邮件地址和本机的文档、图片，不打开程序、脚本和安装包。"), true);
        return;
    }
    if (m_linkOpener) {
        m_linkOpener(url, decision == LinkDecision::Ask);
        return;
    }
    if (decision == LinkDecision::Ask) {
        QMessageBox box(QMessageBox::Question, QStringLiteral("打开本机文件"),
                        QStringLiteral("文档里的链接要用系统程序打开：\n%1\n\n只在你信任这份文档时打开。要打开吗？")
                            .arg(QDir::toNativeSeparators(url.toLocalFile())),
                        QMessageBox::Open | QMessageBox::Cancel, this);
        box.setDefaultButton(QMessageBox::Cancel);
        if (box.exec() != QMessageBox::Open) return;
    }
    if (!QDesktopServices::openUrl(url)) showFeedback(QStringLiteral("系统里没有能打开这个链接的程序。"), true);
}

void MainWindow::logEditorRequest(QJsonObject entry)
{
    entry.insert(QStringLiteral("at"), QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
    m_editorRequestLog.append(entry);
    while (m_editorRequestLog.size() > 50) m_editorRequestLog.removeFirst();
}

WritingFeel MainWindow::writingFeel() const
{
    QSettings settings = aiSettings();
    WritingFeel feel;
    feel.typing = settings.value(QStringLiteral("ui/writingFeel/typing"), true).toBool();
    feel.toolbar = settings.value(QStringLiteral("ui/writingFeel/toolbar"), true).toBool();
    feel.markdown = settings.value(QStringLiteral("ui/writingFeel/markdown"), true).toBool();
    feel.focus = settings.value(QStringLiteral("ui/writingFeel/focus"), false).toBool();
    feel.typewriter = settings.value(QStringLiteral("ui/writingFeel/typewriter"), false).toBool();
    feel.motion = settings.value(QStringLiteral("ui/writingFeel/motion"), true).toBool();
    feel.reducedMotion = art::prefersReducedMotion();
    return feel;
}

void MainWindow::applyWritingFeel()
{
    if (m_engine) m_engine->setWritingFeel(writingFeel());
}

// The selection stays in the document: the assistant opens with the actions for it.
static void styleToolInput(QInputDialog& input, bool dark)
{
    const auto& t = themeTokens(dark);
    input.setOkButtonText("确定");
    input.setCancelButtonText("取消");
    input.setStyleSheet(QString(
        "QInputDialog {background:%1;} QLabel {color:%2;background:transparent;}"
        "QLineEdit,QComboBox,QPushButton,QAbstractItemView {background:%3;color:%2;"
        "border:1px solid %4;border-radius:6px;padding:8px 12px;selection-background-color:%6;selection-color:%2;}"
        "QPushButton:hover {background:%6;} QPushButton:focus,QComboBox:focus,QLineEdit:focus {border-color:%5;}")
        .arg(t.surface0.name(), t.inkPrimary.name(), t.surface2.name(), cssColor(t.hairlineStrong),
             t.accent.name(), cssColor(t.accentSoft)));
#ifdef Q_OS_WIN
    const BOOL immersive = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(reinterpret_cast<HWND>(input.winId()), 20, &immersive, sizeof(immersive));
#endif
}

void MainWindow::openToolbox(QString action)
{
    if (action == "toggleAssistant") {
        m_assistantAction->trigger();
        return;
    }
    if (action == "shortcuts") {
        QDialog dialog(this);dialog.setObjectName("shortcutHelpDialog");dialog.setWindowTitle("快捷键速查表");dialog.resize(680,620);
        const auto theme=themeTokens(m_darkTheme);
#ifdef Q_OS_WIN
        const BOOL immersiveDark=m_darkTheme?TRUE:FALSE;
        DwmSetWindowAttribute(reinterpret_cast<HWND>(dialog.winId()),20,&immersiveDark,sizeof(immersiveDark));
#endif
        dialog.setStyleSheet(QString("QDialog#shortcutHelpDialog{background:%1;color:%2;font-family:'Microsoft YaHei UI';} QLineEdit,QTextBrowser{background:%3;color:%2;border:1px solid %4;border-radius:6px;padding:8px;selection-background-color:%6;} QPushButton{background:%3;color:%2;border:1px solid %4;border-radius:6px;padding:8px 18px;} QPushButton:focus,QLineEdit:focus{border:2px solid %5;outline:none;}").arg(theme.surface0.name(),theme.inkPrimary.name(),theme.surface2.name(),cssColor(theme.hairlineStrong),theme.accent.name(),cssColor(theme.accentSoft)));
        auto* layout = new QVBoxLayout(&dialog);
        auto* search = new QLineEdit(&dialog);search->setObjectName("shortcutSearch");search->setPlaceholderText("搜索快捷键或功能");search->setClearButtonEnabled(true);layout->addWidget(search);
        auto* text = new QTextBrowser(&dialog);text->setObjectName("shortcutContent");
        text->setHtml(QString::fromUtf8(R"HTML(<h2>快捷键速查表</h2>
<h3>通用与工具</h3><p>Ctrl+O　打开　　Ctrl+S　保存　　F12 / Ctrl+Shift+S　另存为<br>Ctrl+Z　撤销　　Ctrl+Y　重做　　Ctrl+P　打印<br>Ctrl+Shift+A　AI 助手　　Alt+T　工具箱　　Ctrl+Shift+E　导出高清图片　　F1　本表</p>
<h3>文字文档</h3><p>Ctrl+D　字体高级设置<br>Ctrl+1 / 2 / 5　单倍 / 双倍 / 1.5 倍行距　　Ctrl+Alt+1 / 2 / 3　标题级别<br>Ctrl+[ / ]　缩小 / 放大字号　　Ctrl+Shift+N　正文　　Ctrl+Shift+L　项目符号<br>Ctrl+Enter　分页　　Ctrl+K　超链接　　Ctrl+G　定位</p>
<h3>电子表格</h3><p>Ctrl+D　向下填充　　Ctrl+R　向右填充<br>Ctrl+;　当前日期　　Ctrl+Shift+;　当前时间<br>Ctrl+Shift+1　千分位　　Ctrl+Shift+4　货币　　Ctrl+Shift+5　百分比　　Ctrl+G　定位</p>
<h3>演示文稿</h3><p>Ctrl+D　复制对象或幻灯片　　Ctrl+M　新建幻灯片<br>Ctrl+G　组合　　Ctrl+Shift+G　取消组合<br>F5　从头放映　　Shift+F5　从当前页放映</p>)HTML"));
        layout->addWidget(text);
        const QString shortcutHtml=text->toHtml();
        connect(search,&QLineEdit::textChanged,&dialog,[text,shortcutHtml](const QString& query){
            text->setHtml(shortcutHtml);
            if(query.trimmed().isEmpty())return;
            QTextCursor cursor(text->document());
            QList<QTextEdit::ExtraSelection> matches;
            while(!(cursor=text->document()->find(query,cursor)).isNull()){
                QTextEdit::ExtraSelection selection;selection.cursor=cursor;
                selection.format.setBackground(QColor(0xF4,0xC9,0x72));selection.format.setForeground(QColor(0x18,0x1A,0x20));
                matches.append(selection);
            }
            text->setExtraSelections(matches);
        });
        auto* close=new QPushButton("关闭",&dialog);layout->addWidget(close);connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);dialog.exec();return;
    }
    if (documentBusy()) return;
    if (action == "templates") {
        const auto path = tools::templateCenter(this, m_darkTheme,
            m_mcpTest ? QFileInfo(m_endpoint).absolutePath() : QString());
        if (!path.isEmpty()) {
            selectDocument(path);
            if (selectedDocumentPath() == path) openSelectedDocument();
        }
        return;
    }
    if (action == "wordStats") {
        if (!m_documentOpened || m_openedKind != DocumentKind::Text) return;
        const auto key = documentKey();
        runAssistantCommand({"document.rawParagraphs", {}, CommandSource::User}, [this, key](const CommandOutcome& result) {
            if (!m_documentOpened || key != documentKey()) return;
            tools::WordStats stats;
            if (result.ok && result.value["lines"].isArray()) {
                QStringList lines;
                for (const auto& item : result.value["lines"].toArray()) lines.append(item.toString());
                stats = tools::analyzeDocxText(lines);
            } else if (!m_documentModified && !m_engine->documentModified()
                       && m_openedPath.endsWith(".docx", Qt::CaseInsensitive)) {
                try {
                    stats = tools::wordStatsFromFile(m_openedPath);
                } catch (const QString& error) {
                    showFeedback(error, true);
                    return;
                }
            } else {
                showFeedback("未能读取当前正文，请稍后重试。", true);
                return;
            }
            tools::showWordStats(this, currentDocumentName(), stats, m_darkTheme);
        }, true);
        return;
    }
    bool ok = false;
    const auto choose = [this, &ok](const QString& title, const QString& prompt,
                                    const QStringList& choices = {}, bool editable = false) {
        QInputDialog input(this);
        input.setWindowTitle(title);
        input.setLabelText(prompt);
        if (!choices.isEmpty()) {
            input.setComboBoxItems(choices);
            input.setComboBoxEditable(editable);
        }
        styleToolInput(input, m_darkTheme);
        ok = input.exec() == QDialog::Accepted;
        return input.textValue().trimmed();
    };
    QString command;
    QJsonObject args;
    if (action == "dataClean") {
        if (!m_documentOpened || m_openedKind != DocumentKind::Spreadsheet) return;
        if (!tools::chooseDataClean(this, m_darkTheme, args)) return;
        command = "cells.cleanData";
    } else if (action == "chinese") {
        const auto direction = choose("简繁互转", "转换选中文本或全文（常用字表，一步撤销）", {"简体→繁体", "繁体→简体"});
        if (!ok) return;
        command = "document.convertChinese";
        args["direction"] = direction.startsWith("简体") ? "traditional" : "simplified";
    } else if (action == "font") {
        const auto font = choose("统一字体", "整套演示文稿的字体", {"微软雅黑", "等线", "黑体", "宋体", "楷体"}, true);
        if (!ok || font.isEmpty()) return;
        command = "slides.theme";
        args["fontFamily"] = font;
    } else if (action == "watermark") {
        QInputDialog input(this);
        input.setWindowTitle("文档水印");
        input.setLabelText("水印文字");
        styleToolInput(input, m_darkTheme);
        input.setOkButtonText("设置水印");
        input.setCancelButtonText("取消");
        auto* clear = new QPushButton("一键去除水印", &input);
        input.layout()->addWidget(clear);
        bool remove = false;
        connect(clear, &QPushButton::clicked, &input, [&] { remove = true; input.accept(); });
        if (!input.exec() || (!remove && input.textValue().trimmed().isEmpty())) return;
        command = "page.setup";
        args["watermark"] = remove ? QString("none") : input.textValue();
    } else if (action == "cleanup") {
        const auto choice = choose("智能整理", "清理正文多余空行与段首尾空格",
                                   {"同时转换全角字母和数字", "仅清理空行和空格"});
        if (!ok) return;
        command = "document.cleanup";
        args["halfWidth"] = choice.startsWith("同时");
    } else if (action == "combine") {
        command = "sheet.combine";
    } else if (action == "duplicate") {
        auto range = choose("标出重复值", "输入区域（如 A2:A100），留空使用当前数据区").toUpper();
        if (!ok) return;
        command = "cells.highlightDuplicates";
        if (!range.isEmpty()) args["range"] = range;
    } else {
        const bool unsaved = m_documentModified || (m_engine && m_engine->documentModified());
        if ((action == "pages" || action == "slim") && m_openedKind == DocumentKind::Presentation
            && (unsaved || !QFileInfo(m_openedPath).isFile())) {
            showFeedback("请先保存当前演示文稿，再执行此操作", true);
            return;
        }
        if ((action == "long" || action == "pages") && (unsaved || !QFileInfo(m_openedPath).isFile())) {
            showFeedback("请先保存当前文档，再导出图片。", true);
            return;
        }
        tools::showTools(this, action, unsaved ? QString() : m_openedPath, m_darkTheme);
        return;
    }
    runAssistantCommand({command, args, CommandSource::User}, [this](const CommandOutcome& result) {
        showFeedback(result.message, !result.ok);
    }, true);
}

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

bool MainWindow::prepareReplacement(const std::function<void()>& retry, bool& discardChanges)
{
    discardChanges = false;
    if (m_pendingRequestId || m_waitingForSavedState) return false;
    if (!m_documentOpened || !(m_documentModified || m_engine->documentModified())) return true;
    const auto choice = askToSaveChanges(this,
        QStringLiteral("当前文档有未保存的修改。继续前是否保存？"));
    if (choice == QMessageBox::Discard) {
        discardChanges = true;
        return true;
    }
    if (choice == QMessageBox::Save) {
        // Resume the open/create only after the save is confirmed and the
        // editor reports a clean document.
        m_replaceAfterSave = retry;
        saveDocument();
    }
    return false;
}

void MainWindow::runAssistantCommand(const AssistantCommand& command)
{
    runAssistantCommand(command, {}, false);
}

void MainWindow::readForAssistant(const QString& name, CommandDone done, const QJsonObject& arguments)
{
    runAssistantCommand({name, arguments, CommandSource::Assistant}, std::move(done), true);
}

void MainWindow::runAssistantCommand(const AssistantCommand& command, CommandDone done, bool quiet, const QJsonObject& bodyFormat, bool replaceAll)
{
    const auto finishNow = [this, &command, &done, quiet](const CommandOutcome& outcome) {
        finishAssistantCommand(command, outcome, done, quiet);
    };
    if (m_assistantEditorRequest || m_assistantHostRequest) {
        // Reads made for the AI take a moment; they and whatever meets them
        // wait their turn. Two of the person's own commands still never overlap.
        if (quiet || (m_assistantEditorRequest && m_assistantQuiet)) {
            m_assistantQueue.append([this, command, done, quiet, bodyFormat, replaceAll] { runAssistantCommand(command, done, quiet, bodyFormat, replaceAll); });
            return;
        }
        finishNow({false, QStringLiteral("assistant_busy"), QStringLiteral("上一条命令还在执行。"), {}});
        return;
    }
    const CommandOutcome valid = validateCommand(command);
    if (!valid.ok) {
        finishNow(valid);
        return;
    }
    const CommandSpec* spec = command.source == CommandSource::External ? externalCommand(command.name) : findCommand(command.name);
    if (m_pdfTemp) return finishNow({false,"busy","正在导出 PDF",{}});
    if (spec->needsDocument && !m_documentOpened) {
        finishNow({false, QStringLiteral("no_document"), QStringLiteral("请先打开或新建文档。"), {}});
        return;
    }
    if (spec->target == CommandTarget::Editor) {
        if (m_pendingRequestId || m_waitingForSavedState) {
            finishNow({false, QStringLiteral("engine_busy"), QStringLiteral("文档操作进行中，请稍后再试。"), {}});
            return;
        }
        if (!m_engine || !m_engine->supportsEditorCommand(command.name)) {
            finishNow({false, QStringLiteral("unsupported_command"), QStringLiteral("当前编辑引擎不支持这个命令。"), {}});
            return;
        }
        const auto submit = [this, command, done, quiet, replaceAll](const QJsonObject& args) {
            const quint64 requestId = ++m_nextRequestId;
            const EngineResult accepted = m_engine->requestEditorCommand(requestId, command.name, args);
            if (!accepted.ok) {
                finishAssistantCommand(command, {false, accepted.code, accepted.message, {}}, done, quiet);
                return;
            }
            m_replacingDocument = replaceAll;
            m_assistantEditorRequest = requestId;
            m_assistantCommand = command;
            m_assistantDone = done;
            m_assistantQuiet = quiet;
            m_assistantBall->setWorking(true);
        };
        // 所有来源共用这一处确认。按钮只绑定已展示的命令，外部参数无法指定已确认。
        if (command.name == "editor.runApi") {
            const auto key = documentKey();
            const auto conversation = m_conversation.id;
            const QDeadlineTimer deadline(command.source == CommandSource::External ? 120000 : -1);
            const auto decline = [this, command, done, quiet](const QString& reason) {
                finishAssistantCommand(command, {false, "declined", reason, {}}, done, quiet);
            };
            m_assistantAction->setChecked(true);
            updateAssistantVisibility();
            m_assistantBall->showCard(spec->title, (m_localAi->apiCorrections() && command.source == CommandSource::Assistant ? QString("已自动修正 API 写法，请确认执行\n") : QString()) + describeCommand(command), {
                {"确认执行", [this, command, key, conversation, deadline, submit, decline] {
                    if (!m_documentOpened || key != documentKey() || conversation != m_conversation.id
                        || deadline.hasExpired() || m_pendingRequestId || m_waitingForSavedState || m_pdfTemp
                        || m_assistantEditorRequest || m_assistantHostRequest || !m_engine
                        || !m_engine->supportsEditorCommand(command.name))
                        return decline("文档状态已变化或确认已过期，请重新发起。");
                    auto args = command.arguments;
                    QString script, error;
                    if (!prepareRunApiScript(args["code"].toString(), &script, &error)) return decline(error);
                    args["instrumented"] = script;
                    submit(args);
                }},
                {"取消", [decline] { decline("已取消执行高级文档脚本。"); }}
            }, true);
            return;
        }
        QJsonObject engineArguments = command.arguments;
        // Markdown becomes real formatting: the editor pastes the converted HTML.
        // A model that wrote Markdown without saying so gets formatting too, not "###" in the text.
        const QString insertText = command.arguments.value(QStringLiteral("text")).toString();
        const QString format = command.arguments.value(QStringLiteral("format")).toString();
        if (command.name == QStringLiteral("text.insert")
            && (format == QStringLiteral("markdown")
                || (format.isEmpty() && command.source == CommandSource::Assistant && looksLikeMarkdown(insertText))))
            engineArguments.insert(QStringLiteral("html"), markdownToHtml(insertText, MarkdownTarget::Document, currentDocumentStyle(), bodyFormat));
        // 仅由用户点击“替换全文”进入。公开命令和模型参数中不提供该位置。
        if (replaceAll) engineArguments.insert("position", "replaceDocument");
        for (auto it = bodyFormat.begin(); it != bodyFormat.end(); ++it) engineArguments.insert(it.key(), it.value());
        submit(engineArguments);
        return;
    }
    if (command.name == "document.open" || command.name == "document.close" || command.name == "document.exportPdf") {
        if (!m_engine || documentBusy()) return finishNow({false,"busy","文档正忙",{}});
        const auto flag = [&](const QString& key) {
            const auto v = command.arguments.value(key);
            return v.toBool() || v.toString()=="true";
        };
        const QString path = command.arguments.value("path").toString();
        if (command.name != "document.close" && !QFileInfo(path).isAbsolute())
            return finishNow({false,"invalid_path","请使用完整路径",{}});
        if (command.name == "document.exportPdf") {
            if (QFileInfo(path).suffix().compare("pdf",Qt::CaseInsensitive)!=0 || sameFile(path,m_openedPath))
                return finishNow({false,"invalid_path","请选择另一个 PDF 文件",{}});
            if (QFileInfo::exists(path) && !flag("overwrite"))
                return finishNow({false,"exists","目标已存在",{}});
            m_pdfTarget = path;
            m_pdfOverwrite = flag("overwrite");
            m_pdfTemp = std::make_unique<QTemporaryDir>();
            m_pdfDone = done;
            if (!m_pdfTemp->isValid() || !m_engine->supportsEditorAction(EditorAction::ExportPdf)
                || (!exportSavedConditionalSheet() && !m_engine->triggerEditorAction(EditorAction::ExportPdf))) {
                m_pdfTemp.reset();
                m_pdfDone = {};
                finishNow({false,"export_failed","无法启动导出",{}});
            }
            return;
        }
        const bool discard = flag("discardChanges");
        if (!discard && m_documentOpened && (m_documentModified || m_engine->documentModified()))
            return finishNow({false,"unsaved_changes","当前文档有未保存的修改，请先保存。",{}});
        if (command.name == "document.close") {
            startHostCommand(command, EngineOperation::Close, [this, discard] {
                m_returningHome = true;
                handleRequestAccepted(m_engine->requestClose(beginRequest(EngineOperation::Close),discard));
            }, std::move(done), quiet);
            return;
        }
        if (classifyDocument(path)==DocumentKind::Unknown || !m_engine->capabilities().open)
            return finishNow({false,"cannot_open","无法打开该文件",{}});
        if (m_documentOpened && sameFile(path,m_openedPath)) return finishNow({true,"opened","已打开",{}});
        selectDocument(path);
        startHostCommand(command, EngineOperation::Open, [this, path, discard] {
            if (attachEditorView()) handleRequestAccepted(m_engine->requestOpen(beginRequest(EngineOperation::Open),path,discard));
        }, std::move(done), quiet);
        return;
    }
    if (command.name == QStringLiteral("assistant.listCommands")) {
        finishNow({true, QStringLiteral("listed"), QStringLiteral("共 %1 条命令：").arg(commandCatalog().size()),
                   {{QStringLiteral("commands"), commandCatalogJson()}}});
    } else if (command.name == QStringLiteral("document.status")) {
        QJsonObject value{{QStringLiteral("opened"), m_documentOpened}};
        QString message = QStringLiteral("当前没有打开的文档。");
        if (m_documentOpened) {
            const bool modified = m_documentModified || (m_engine && m_engine->documentModified());
            const QString name = !m_openedPath.isEmpty() ? QFileInfo(m_openedPath).fileName()
                : !m_untitledTitle.isEmpty() ? m_untitledTitle : QStringLiteral("未命名.") + extensionFor(m_openedKind);
            value.insert(QStringLiteral("name"), name); // the file name only, never the folder
            value.insert(QStringLiteral("kind"), kindName(m_openedKind));
            value.insert(QStringLiteral("saved_to_disk"), !m_openedPath.isEmpty());
            value.insert(QStringLiteral("modified"), modified);
            message = name + QStringLiteral(" · ") + kindName(m_openedKind)
                + (modified ? QStringLiteral(" · 有未保存的修改") : QStringLiteral(" · 没有未保存的修改"));
        }
        finishNow({true, QStringLiteral("status"), message, value});
    } else if (command.name == QStringLiteral("document.create")) {
        const QString word = command.arguments.value(QStringLiteral("kind")).toString();
        const DocumentKind kind = word == QStringLiteral("spreadsheet") ? DocumentKind::Spreadsheet
            : word == QStringLiteral("presentation") ? DocumentKind::Presentation : DocumentKind::Text;
        if (!m_engine || !m_engine->canCreate(kind)) {
            finishNow({false, QStringLiteral("create_unsupported"), QStringLiteral("这个版本不能新建这类文档。"), {}});
            return;
        }
        startHostCommand(command, EngineOperation::Create, [this, kind] { createDocument(kind); }, std::move(done), quiet);
    } else if (command.name == QStringLiteral("document.save")) {
        startHostCommand(command, EngineOperation::Save, [this] { saveDocument(); }, std::move(done), quiet);
    }
}

void MainWindow::startHostCommand(const AssistantCommand& command, EngineOperation expected,
                                  const std::function<void()>& action, CommandDone done, bool quiet)
{
    // Host commands go through the same UI paths as the toolbar, so prompts,
    // dialogs and dirty-state protection stay with the person.
    const quint64 before = m_nextRequestId;
    action();
    if (m_pendingRequestId > before && m_pendingOperation == expected) {
        m_assistantHostRequest = m_pendingRequestId;
        m_assistantCommand = command;
        // Whoever asked (the MCP server, a reply card) hears when it is really done.
        m_assistantDone = std::move(done);
        m_assistantQuiet = quiet;
        m_assistantBall->setWorking(true);
        return;
    }
    if (m_pendingRequestId > before) {
        finishAssistantCommand(command, {false, QStringLiteral("deferred"),
            QStringLiteral("已先开始保存当前文档；保存完成后会继续，结果见窗口状态。"), {}}, done, quiet);
        return;
    }
    finishAssistantCommand(command, {false, QStringLiteral("not_started"),
        QStringLiteral("没有开始：") + m_feedbackLabel->text(), {}}, done, quiet);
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
    // A command the local AI asked for: its outcome goes back to the model.
    else if (command.source == CommandSource::Assistant) m_localAi->commandFinished(command, outcome);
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
    m_assistantBall->setWorking(m_assistantEditorRequest || m_assistantHostRequest || thinking);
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

QString MainWindow::assistantContext(const QString& documentText, const QString& selection) const
{
    constexpr int kDocumentLimit = 8000;
    QString context = QStringLiteral("当前文档：") + documentContext();
    if (!documentText.trimmed().isEmpty()) {
        context += QStringLiteral("\n文档内容（共 ") + QString::number(documentText.size()) + QStringLiteral(" 字")
            + (documentText.size() > kDocumentLimit ? QStringLiteral("，这里只给出前 8000 字") : QString())
            + QStringLiteral("）：\n<<<\n") + documentText.left(kDocumentLimit) + QStringLiteral("\n>>>");
    } else if (m_documentOpened) {
        context += QStringLiteral("\n文档目前是空的。");
    }
    context += selection.trimmed().isEmpty()
        ? QStringLiteral("\n用户没有选中文字。")
        : QStringLiteral("\n用户选中的文字：\n<<<\n") + selection.left(4000) + QStringLiteral("\n>>>");
    return context;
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
        askLocalAi(prompt);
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

void MainWindow::askLocalAi(const QString& text)
{
    // The model answers about the real document: its text and the selection go along.
    if (!m_documentOpened) {
        whenLocalAiReady([this, text] {
            if (!m_localAi->ask(text, assistantContext(QString(), QString()))) showLocalAiCard();
            updateAssistantWorking();
        });
        return;
    }
    if (m_localAi->state() == LocalAiState::Thinking) {
        m_assistantBall->showCard(QStringLiteral("请稍等"), QStringLiteral("助手还在处理上一个请求。"), {}, false);
        return;
    }
    // 明确的身份与写作偏好只需确认，不让模型把自我介绍扩写成未经用户提供的背景材料。
    static const QRegularExpression introduction(
        "^(?:我是|我的身份是)[^，。！？,;；\\n]{1,32}[，,；;](?:文风|语气|写作风格)[^，。！？,;；\\n]{1,25}[。]?$");
    if (introduction.match(text.trimmed()).hasMatch() && m_localAi->focus().pendingDraft.isEmpty()
        && !text.contains(QRegularExpression("帮我|写一|起草|生成|修改|请写|怎么|如何"))) {
        const QString reply = "已记住你在本次对话中的身份和写作偏好。";
        m_localAi->recordExchange(text, reply);
        m_assistantBall->beginReply("会话偏好");
        m_assistantBall->endReply(reply, true);
        updateAssistantWorking();
        return;
    }
    if (m_openedKind == DocumentKind::Presentation) {
        const auto key = documentKey();
        const auto prompt = m_slidePromptKey == key ? m_slidePrompt : QString();
        m_slidePrompt.clear();
        const bool edit = !isQuestion(text) && !text.contains(QRegularExpression("别|不要|如何|怎么|取消|不用|第.+页|当前页"))
            && (text.contains(QRegularExpression("美化|好看点|太丑|统一.*风格|统一.*样式"))
                || (text.contains(QRegularExpression("换成|改成|套用|应用")) && !namedSlideStyle(text).isEmpty()));
        if (edit && !m_localAi->wantsSlideDeck(text)) {
            readForAssistant("slides.read", [this, key, text](const CommandOutcome& read) {
                if (key == documentKey() && m_documentOpened) offerPresentationStyle(read.ok ? read.value : QJsonObject(), text);
            });
            return;
        }
        const bool followup = !prompt.isEmpty() && !isQuestion(text)
            && !text.contains(QRegularExpression("取消|不要|加一页|第.+页|怎么|如何"));
        if (m_localAi->wantsSlideDeck(text) || followup) {
            const auto request = followup ? prompt + (prompt == "生成演示" ? QString() : QString("\n")) + text : text;
            readForAssistant("slides.read", [this, request, key](const CommandOutcome& read) {
                if (key != documentKey() || !m_documentOpened) return;
                if (!read.ok) {
                    m_assistantBall->showCard("生成演示", "未能读取演示文稿，请稍后重试。", {}, false);
                    updateAssistantWorking();
                    return;
                }
                const bool blank = blankPresentation(read.value);
                static const QRegularExpression broad(R"(^(?:请|帮我|给我|做|写|生成|一份|一个|个|份|一套|起草|制作|整|准备|\s)*(?:工作汇报|工作总结|汇报|报告|演示文稿|演示|PPT|幻灯片)(?:PPT|演示文稿)?[。！!]?$)", QRegularExpression::CaseInsensitiveOption);
                if (blank && broad.match(QString(request).remove(QRegularExpression("^生成演示(?=工作|汇报|报告)")).trimmed()).hasMatch()) {
                    m_slidePromptKey = key;
                    m_slidePrompt = request;
                    m_assistantBall->showCard("生成演示", "这次汇报给谁看，最想说明哪项工作成果？", {
                        {"按专业框架直接生成（缺项用【】留空）", [this, key, request] {
                            if (key != documentKey() || !m_documentOpened) return;
                            m_slidePrompt.clear();
                            const QString outline = R"({"slides":[
                                {"layout":"cover","title":"工作汇报","subtitle":"【待填：汇报主题】"},
                                {"layout":"agenda","title":"汇报目录","points":["目标与进展","成果与差距","下一步行动"]},
                                {"layout":"bullets","title":"目标与进展","points":["【待填：工作目标】","【待填：当前进展】","【待填：核心指标】"]},
                                {"layout":"compare","title":"成果与差距","leftTitle":"成果","leftPoints":["【待填：工作成果】"],"rightTitle":"差距","rightPoints":["【待填：问题与原因】"]},
                                {"layout":"timeline","title":"下一步行动","steps":[{"title":"【待填：近期行动】"},{"title":"【待填：关键节点】"},{"title":"【待填：验收安排】"}]},
                                {"layout":"ending","title":"谢谢聆听","subtitle":"【待填：需要支持的事项】"}]})";
                            previewPresentation(parseSlideDeckPlan(outline, "fluent-light", request, true), "fluent-light");
                        }}
                    });
                    updateAssistantWorking();
                    return;
                }
                TaskInput input{blank ? QString() : slidesContext(read.value), request, currentDocumentName()};
                input.replaceBlank = blank;
                whenLocalAiReady([this, input, key] {
                    if (key == documentKey()) startTask(*findTask("slideDeck"), input);
                });
            });
            return;
        }
    }
    // A spreadsheet or presentation is read with its own command, and everything typed is a
    // conversation with the commands written for it ("写一页…" adds a slide, not a draft).
    if (m_openedKind != DocumentKind::Text) {
        const bool sheet = m_openedKind == DocumentKind::Spreadsheet;
        if (!sheet) {
            if (auto direct = directSlideCommand(text)) {
                if (direct->name == "slide.add" && m_documentStyles.contains(documentKey()))
                    direct->arguments["style"] = m_documentStyles.value(documentKey());
                const auto check = validateCommand(*direct);
                if (!check.ok) m_assistantBall->showCard("演示文稿参数", describeCommand(*direct) + " " + check.message,
                    {{"不要", [this] { m_assistantBall->showCard("已取消", "演示文稿未改动。", {}); }}}, true);
                else {
                    const auto key = documentKey();
                    m_assistantBall->showCard(findCommand(direct->name)->title, describeCommand(*direct), {
                        {"执行", [this, key, command = *direct] {
                            if (key != documentKey() || !m_documentOpened) {
                                m_assistantBall->showCard("演示文稿提示", "文档已切换，请重新确认。", {}, false); return;
                            }
                            runAssistantCommand(command);
                        }},
                        {"不要", [this] { m_assistantBall->showCard("已取消", "演示文稿未改动。", {}); }}
                    }, true);
                }
                updateAssistantWorking();
                return;
            }
        }
        if (sheet) {
            const bool composite = text.contains(QRegularExpression("美化|排版|风格|网格线|表头|图表|状图|形图|折线图|饼图|合计|汇总|平均|，|；|再在|并且"));
            if (const auto direct = directSheetCommand(text); direct && !composite) {
                const auto check = validateCommand(*direct);
                if (!check.ok) m_assistantBall->showCard("表格参数", check.message, {}, false);
                else {
                    const auto key = documentKey();
                    m_assistantBall->showCard(findCommand(direct->name)->title, describeCommand(*direct), {
                        {"执行", [this, key, command = *direct] {
                            if (key != documentKey() || !m_documentOpened) {
                                m_assistantBall->showCard("表格提示", "文档已切换，请重新确认。", {}, false); return;
                            }
                            runAssistantCommand(command);
                        }},
                        {"不要", [this] { m_assistantBall->showCard("已取消", "表格未改动。", {}); }}
                    }, true);
                }
                updateAssistantWorking();
                return;
            }
        }
        readForAssistant(sheet ? QStringLiteral("sheet.read") : QStringLiteral("slides.read"), [this, text, sheet](const CommandOutcome& read) {
            const QString content = read.ok ? (sheet ? sheetContext(read.value) : slidesContext(read.value)) : QString();
            const auto ask = [this, text](const QString& context) {
                whenLocalAiReady([this, text, context] {
                    if (!m_localAi->ask(text, assistantContext(context, QString()))) showLocalAiCard();
                    updateAssistantWorking();
                });
            };
            m_slideMaterial = sheet ? QString() : content;
            m_sheetRead = sheet && read.ok ? read.value : QJsonObject();
            if (sheet && read.ok && sheetsNamedIn(text, read.value).isEmpty() && offerSheetStyle(read.value, text)) return;
            if (sheet && !read.ok && (text.contains(QRegularExpression("美化|一键汇总|生成图表")) || planBlankSheetWish(text))) {
                m_assistantBall->showCard("表格提示", "未能读取工作表，请稍后重试。", {}, false);
                updateAssistantWorking();
                return;
            }
            // Another worksheet named in the request ("名单工作表里…") is read too and goes along.
            const QStringList others = sheet && read.ok ? sheetsNamedIn(text, read.value) : QStringList();
            if (others.isEmpty()) {
                ask(content);
                return;
            }
            readForAssistant(QStringLiteral("sheet.read"), [ask, content](const CommandOutcome& other) {
                ask(other.ok ? content + QStringLiteral("\n\n") + sheetContext(other.value) : content);
            }, {{QStringLiteral("sheet"), others.first()}});
        });
        return;
    }
    if (classifyRequest(text, false) == RequestKind::UsePrevious) {
        const auto draft = previousDraft();
        if (draft.isEmpty()) {
            m_assistantBall->showCard(QStringLiteral("使用上文"), QStringLiteral("当前对话还没有可用的成稿，请先起草。"), {}, false);
        } else {
            const auto key = documentKey();
            const bool replace = text.contains("替换") || text.contains("覆盖");
            m_assistantBall->showRichReply(QStringLiteral("使用上文"),
                markdownToHtml(draft, MarkdownTarget::Bubble),
                {{replace ? QStringLiteral("替换全文") : QStringLiteral("插入文档"),
                  [this, key, draft, replace] { placeDraft(key, draft, replace); }}});
        }
        updateAssistantWorking();
        return;
    }
    if (!isQuestion(text) && unsupportedDocumentLayout(text) && classifyRequest(text, false) != RequestKind::Write) {
        m_assistantBall->showCard(QStringLiteral("排版提示"), layoutGuidance(text), {});
        updateAssistantWorking();
        return;
    }
    const bool layout = !isQuestion(text) && classifyRequest(text, false) != RequestKind::Write;
    if (layout) {
        if (const auto direct = directWordLayoutCommand(text)) {
            const auto check = validateCommand(*direct);
            if (!check.ok) {
                m_assistantBall->showCard("排版参数", check.message, {}, false);
            } else {
                const auto key = documentKey();
                auto preview = describeCommand(*direct);
                if (direct->name == "document.headerFooter" && text.contains("页眉") && !direct->arguments.contains("headerText"))
                    preview += "。未提供页眉文字，保留现有页眉。";
                m_assistantBall->showCard(findCommand(direct->name)->title, preview, {
                    {"执行", [this, key, command = *direct] {
                        if (key != documentKey() || !m_documentOpened) {
                            m_assistantBall->showCard("排版提示", "文档已切换，请重新确认。", {}, false);
                            return;
                        }
                        runAssistantCommand(command);
                    }},
                    {"不要", [this] { m_assistantBall->showCard("已取消", "文档未改动。", {}); }}
                }, true);
            }
            updateAssistantWorking();
            return;
        }
        if (text.contains("分栏") && text.contains("页边距") && !text.contains(QRegularExpression("[0-9一二两三双]"))) {
            m_assistantBall->showCard("页面设置", "请指定栏数和页边距（厘米）。", {});
            updateAssistantWorking();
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
                        m_assistantBall->showCard("文档修改计划", document.ok ? "文档还是空的，先写点内容吧。" : "未能读取正文，请稍后重试。", {}, false);
                    updateAssistantWorking();
                    return;
                }
                readForAssistant("document.outline", [this, key, text, documentText, truncated = document.value["truncated"].toBool()](const CommandOutcome& outline) {
                    if (key != documentKey() || !m_documentOpened) {
                        updateAssistantWorking();
                        return;
                    }
                    const auto plan = outline.ok ? planWordWish(text, documentText, outline.value, truncated) : std::nullopt;
                    if (!plan) {
                        m_assistantBall->showCard("文档修改计划", "未能核对文档结构，请稍后重试。", {}, false);
                        updateAssistantWorking();
                        return;
                    }
                    const auto notes = plan->notes.join("。");
                    showPlan("文档修改计划", notes, plan->edits,
                             QString("共 %1 项，确认后可按顺序全部改正。").arg(plan->edits.size()) + notes);
                });
                return;
            }
            if (!document.ok && (vagueEdit(text) || !draftGenre(text).isEmpty())) {
                m_assistantBall->showCard("读取文档", "未能读取正文，请稍后重试。", {}, false);
                updateAssistantWorking();
                return;
            }
            if (document.ok && documentText.trimmed().isEmpty()) {
                const auto genre = draftGenre(text);
                if (!genre.isEmpty()) {
                    confirmDraft(text, genre);
                    return;
                }
                auto& focus = m_localAi->focus();
                if (!focus.pendingDraft.isEmpty() && focus.documentKey == documentKey()) {
                    const auto request = focus.pendingDraft;
                    focus.pendingDraft.clear();
                    if (!isQuestion(text) && !vagueEdit(text) && classifyRequest(text, false) == RequestKind::Chat
                        && !text.contains("取消")) {
                        whenLocalAiReady([this, request, text] {
                            startTask(*findTask("write"), {{}, request + "\n用户补充：" + text, currentDocumentName()});
                        });
                        return;
                    }
                }
            }
            if (!documentText.trimmed().isEmpty() && (text=="全文校对" || text=="校对全文" || text=="帮我校对全文")) {
                whenLocalAiReady([this,documentText] {
                    startTask(*findTask("proofread"), {documentText,{},currentDocumentName()});
                },true);
                return;
            }
            readForAssistant(QStringLiteral("selection.getText"), [this, text, documentText, document](const CommandOutcome& read) {
                const QString selection = read.ok ? read.value.value(QStringLiteral("text")).toString() : QString();
                if (wordLayoutRequest(text) && classifyRequest(text, false) == RequestKind::DocumentLayout) {
                    whenLocalAiReady([this, text, documentText, selection] {
                        if (!m_localAi->ask(text, assistantContext(documentText, selection))) showLocalAiCard();
                        updateAssistantWorking();
                    });
                    return;
                }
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
                        TaskInput input{focus.lastDraftText, text, currentDocumentName()};
                        input.draftRevision = true;
                        whenLocalAiReady([this, input] { startTask(*findTask("rework"), input); });
                        return;
                    }
                    if (!resumeParagraph && !documentText.trimmed().isEmpty() && vagueEdit(text)
                        && (selection.trimmed().isEmpty() || text.contains("全文") || text.contains("把把关") || text.contains("问题"))) {
                        offerDiagnosis(text, documentText, outline.ok ? outline.value : QJsonObject(), document.value["truncated"].toBool());
                        return;
                    }
                    const auto* namedPack = namedStylePack(text);
                    if (same && !namedPack && !focus.lastStyleId.isEmpty() && followupStyle(text)) {
                        if (focus.lastActionKind == "draft" && !focus.lastDraftText.isEmpty()) {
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
                            return;
                        }
                        if (outline.ok) {
                            offerDocumentStyle(outline.value, text);
                            return;
                        }
                    }
                    const bool generic = wholeDocumentStyleRequest(text);
                    if (outline.ok && !writing && (namedPack || (generic && !m_localAi->cloud()))) {
                        offerDocumentStyle(outline.value, text);
                        return;
                    }
                    const bool scoped = documentFormatTarget(text);
                    const bool selected = !selection.trimmed().isEmpty() && !scoped;
                    bool understood = false;
                    const auto formats = requestedDocumentFormats(text, outlineParagraphs(outline.value["blocks"].toArray()),
                                                                 selected, &understood);
                    const bool specific = scoped && namesAFormat(text)
                        && !text.contains(QStringLiteral("表格")) && !text.contains(QStringLiteral("表头"))
                        && !text.contains(QStringLiteral("单元格"));
                    if (!writing && !isQuestion(text) && (generic || customStyleRequest(text)
                        || (specific && (m_localAi->state() == LocalAiState::Ready || !understood)))) {
                        QString context = assistantContext(documentText, scoped || generic ? QString() : selection);
                        context += QStringLiteral("\n根据文档内容自由设计排版和配色。只调整用户要求的样式，保留文字。"
                            "用 document_outline 读取层级，再依次调用 format_paragraphs、format_text 或 format_cells。"
                            "每次调用一个工具，收到结果后继续直至完成。文档级要求忽略残留选区。");
                        const auto targets = understood && specific && !customStyleRequest(text) ? formats : QList<PlannedEdit>{};
                        for (const auto& item : targets)
                            context += QStringLiteral("\n大纲已定位，直接调用 %1，参数 %2")
                                .arg(QString(item.command.name).replace('.', '_'),
                                     QString::fromUtf8(QJsonDocument(item.command.arguments).toJson(QJsonDocument::Compact)));
                        whenLocalAiReady([this, text, context, targets] {
                            m_styleTargets = targets;
                            m_designing = true;
                            if (!m_localAi->ask(text, context)) showLocalAiCard();
                            updateAssistantWorking();
                        });
                        return;
                    }
                    if (outline.ok && vagueStyleRequest(text) && !namesAFormat(text) && !isQuestion(text) && !writing) {
                        const int number = tableNumberIn(text);
                        offerDefaultStyle(outline.value, number ? number : inTable ? cursor.value("table").toInt() : 0,
                                          !number && !inTable);
                        return;
                    }
                    // 全文表格操作不能缩小为光标所在的单张表。
                    static const QRegularExpression allTables("(?:所有|全部|每一?)(?:张|个)?表格|每一?张表");
                    if (outline.ok && tables > 1 && m_localAi->cloud() && !writing && !isQuestion(text)
                        && text.contains(allTables) && tableRequest(text, inTable)) {
                        whenLocalAiReady([this, text, documentText, selection] {
                            if (!m_localAi->ask(text, assistantContext(documentText, selection))) showLocalAiCard();
                            updateAssistantWorking();
                        });
                        return;
                    }
                    // Naming a column ("总分有没有算错") points at its table too.
                    const int named = tableMentionedIn(text, outline.value.value(QStringLiteral("blocks")).toArray());
                    if (outline.ok && tables > 0 && tableRequest(text, inTable || named)
                        && (!selected || inTable || multiCell) && !writing) {
                        int table = tableNumberIn(text);
                        if (!table) table = inTable ? cursor.value(QStringLiteral("table")).toInt() : named ? named : tables == 1 ? 1 : 0;
                        if (table < 1 || table > tables) {
                            m_assistantBall->showCard(QStringLiteral("修改表格"),
                                QStringLiteral("文档里有 %1 张表格。请先把光标点进要改的那张表格再说一次，或者说“第 2 张表格……”。").arg(tables),
                                {}, true);
                            updateAssistantWorking();
                            return;
                        }
                        whenLocalAiReady([this, text, table] { planTableChanges(text, table); }, checkRequest(text));
                        return;
                    }
                    // A format request the program can read itself ("把标题加粗居中", "文中所有“截止日期”
                    // 标红", or "加粗" with text selected) needs no model: the changes are listed at once.
                    if (outline.ok && !isQuestion(text) && !writing) {
                        if (understood) {
                            showPlan(QStringLiteral("修改格式"), QStringLiteral("这些地方已经是这个格式了，不用改。"), formats,
                                     QStringLiteral("要改 %1 处。可以逐条改，也可以全部改正；改完都能撤销。").arg(formats.size()));
                            return;
                        }
                    }
                    if (!selected && outline.ok && classifyRequest(text, false) != RequestKind::Write) {
                        const int number = resumeParagraph ? focus.lastParagraph : rewriteParagraph(text, outlineParagraphs(outline.value.value("blocks").toArray()));
                        if (number < 0 || (number && outline.value.value("truncated").toBool())) {
                            m_assistantBall->showCard(QStringLiteral("改写段落"), QStringLiteral("无法确定目标段落，请选中原文后再试。"), {});
                            updateAssistantWorking();
                            return;
                        }
                        if (number > 0) {
                            readForAssistant(QStringLiteral("selection.getText"), [this, text, number](const CommandOutcome& result) {
                                const QString original = result.value.value("text").toString();
                                if (!result.ok || original.trimmed().isEmpty() || original.size() > kTaskTextLimit || result.value.value("truncated").toBool()) {
                                    m_assistantBall->showCard(QStringLiteral("改写段落"), QStringLiteral("无法读取完整段落，请选中较短的原文再试。"), {}, false);
                                    updateAssistantWorking();
                                    return;
                                }
                                TaskInput input{original, text, currentDocumentName()};
                                input.paragraph = number;
                                whenLocalAiReady([this, input] { startTask(*findTask(QStringLiteral("rework")), input); });
                            }, {{"paragraph", number}});
                            return;
                        }
                    }
                    const auto excerpt = writing ? draftContext(documentText + document.value["tail"].toString(), outline.value) : QString();
                    whenLocalAiReady([this, text, documentText, selection, excerpt] { routeTypedRequest(text, documentText, selection, excerpt); });
                });
            });
        });
    }
}

QString MainWindow::previousDraft() const
{
    if (!m_localAi->focus().lastDraftText.isEmpty()) return m_localAi->focus().lastDraftText;
    // 只找当前对话里的正文，跳过执行回执、短寒暄、错误和排版预览。
    for (auto it = m_conversation.messages.crbegin(); it != m_conversation.messages.crend(); ++it) {
        if (it->role != "assistant" || !it->ok || !it->markdown) continue;
        const auto text = it->text.trimmed();
        if (text.size() >= 300 || (text.startsWith("# ") && text.contains('\n'))) return text;
    }
    return {};
}

void MainWindow::placeDraft(const QString& key, const QString& text, bool replace, const QJsonObject& layout)
{
    if (!m_documentOpened || m_openedKind != DocumentKind::Text || key != documentKey()) {
        m_assistantBall->showCard(QStringLiteral("使用成稿"), QStringLiteral("当前文档已切换，请重新确认要写入的文档。"), {}, false);
        return;
    }
    runAssistantCommand({"text.insert", {{"text", text}, {"format", "markdown"}, {"position", "after"}},
                         CommandSource::Assistant}, {}, false, layout, replace);
}

void MainWindow::routeTypedRequest(const QString& text, const QString& documentText, const QString& selection, const QString& excerpt)
{
    // Instructions for the selection and requests to write something are one-step
    // tasks whose result is shown first; everything else is a conversation.
    switch (classifyRequest(text, !selection.trimmed().isEmpty())) {
    case RequestKind::UsePrevious: // 已在读取选区之前处理
        return;
    case RequestKind::DocumentLayout:
        m_assistantBall->showCard(QStringLiteral("修改格式"), unsupportedDocumentLayout(text)
            ? layoutGuidance(text)
            : QStringLiteral("没有定位到要修改的段落。请重新选中文字后再试。"), {}, false);
        updateAssistantWorking();
        return;
    case RequestKind::ReworkSelection:
        startTask(*findTask(QStringLiteral("rework")), {selection, text, currentDocumentName()});
        return;
    case RequestKind::Write: {
        QString source;
        if (expandsDraft(text)) {
            source = previousDraft();
            if (source.isEmpty()) source = documentText;
            if (source.trimmed().isEmpty()) {
                m_assistantBall->showCard(QStringLiteral("扩写"), QStringLiteral("请先提供原稿或想写的主题。"), {});
                updateAssistantWorking();
                return;
            }
        }
        TaskInput input{source, text, currentDocumentName()};
        input.documentExcerpt = excerpt;
        startTask(*findTask("write"), input);
        return;
    }
    case RequestKind::Chat:
        break;
    }
    if (!m_localAi->ask(text, assistantContext(documentText, selection))) showLocalAiCard();
    updateAssistantWorking();
}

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

void MainWindow::runQuickAction(const QString& id)
{
    if (id == "setup") {
        if (m_localAi->state() == LocalAiState::Unknown) m_localAi->refresh();
        openAiSettings();
        return;
    }
    if (id == "beautify") {
        m_assistantBall->addRequest("美化排版");
        readForAssistant("document.outline", [this, key = documentKey()](const CommandOutcome& outline) {
            if (key != documentKey()) return;
            const auto paragraphs = outlineParagraphs(outline.value["blocks"].toArray());
            if (!outline.ok) m_assistantBall->showCard("美化排版", outline.message, {}, false);
            else if (!outline.value["tables"].toInt() && std::none_of(
                // 只检查有实际文字的段落，空白文档也可能带有空段。
                paragraphs.cbegin(), paragraphs.cend(), [](const auto& p) { return !p.text.trimmed().isEmpty(); }))
                m_assistantBall->showCard("美化排版", "文档还是空的，先写点内容吧。", {});
            else offerDocumentStyle(outline.value, "排版美化");
        });
        return;
    }
    if (id == "sheetBeautify" || id == "sheetSummary" || id == "slideBeautify") {
        m_assistantBall->submitText(id == "sheetBeautify" ? "美化一下这个表格" :
            id == "sheetSummary" ? "一键汇总" : "帮我美化这套演示文稿，保留原有内容");
        return;
    }
    if (id == "sheetChart" || id == "slideDeckPrompt" || id == "slideAddPrompt") {
        if (id == "sheetChart") m_assistantBall->submitText("生成图表");
        else if (id == "slideDeckPrompt") {
            m_slidePromptKey = documentKey();
            m_slidePrompt = "生成演示";
            m_assistantBall->showCard("生成演示", "请告诉我演示主题、页数和喜欢的风格。", {});
        }
        else {
            m_slidePrompt.clear();
            m_assistantBall->showCard("加一页", "可以说“在最后加一页时间轴”“加一页双栏对比”或“加一页总结”，也可以写上标题和要点。", {});
        }
        return;
    }
    if (id == "draft") {
        m_assistantBall->setDraftMode("write", "自由起草", "输入主题和要求，按回车起草");
        m_assistantBall->setQuickActions({}, {{"notice", "通知"}, {"templates", "更多模板"}, {"back", "‹ 返回"}});
        return;
    }
    if (id == "templates") {
        auto* menu = new QMenu(m_assistantBall);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        for (const auto* task : tasksFor(TaskScope::Writing))
            menu->addAction(task->title, this, [this, task] { runQuickAction(task->id); });
        menu->popup(QCursor::pos());
        return;
    }
    if (id == QStringLiteral("back")) {
        m_assistantBall->setDraftMode(QString(), QString(), QString());
        refreshQuickActions();
        return;
    }
    const TaskSpec* spec = findTask(id == "fix" ? QString("correct") : id);
    if (!spec) return;
    if (spec->scope == TaskScope::Writing) {
        m_assistantBall->setDraftMode(spec->id, spec->title, spec->placeholder);
        return;
    }
    const auto beginTask = [this, spec] {
        if (spec->scope == TaskScope::Selection) {
            // Read the selection now: it may have changed since the bar was set.
            readForAssistant(QStringLiteral("selection.getText"), [this, spec](const CommandOutcome& outcome) {
                const QString text = outcome.ok ? outcome.value.value(QStringLiteral("text")).toString() : QString();
                if (text.trimmed().isEmpty()) {
                    m_assistantBall->showCard(spec->title,
                        QStringLiteral("请先在文档里选中要处理的文字，再点“") + spec->title + QStringLiteral("”。"), {}, false);
                    showQuickActionsFor(QString());
                    return;
                }
                m_assistantBall->addRequest(spec->title + QStringLiteral("选中的文字（") + QString::number(text.trimmed().size())
                                            + QStringLiteral(" 字）"));
                startTask(*spec, {text, QString(), currentDocumentName()});
            });
            return;
        }
        readForAssistant(QStringLiteral("document.getText"), [this, spec](const CommandOutcome& outcome) {
            const QString text = outcome.ok ? outcome.value.value(QStringLiteral("text")).toString() : QString();
            if (!outcome.ok || text.trimmed().isEmpty()) {
                m_assistantBall->showCard(spec->title, outcome.ok ? QStringLiteral("文档还是空的，先写点内容吧。") : outcome.message,
                                          {}, false);
                return;
            }
            m_assistantBall->addRequest(spec->title);
            startTask(*spec, {text, QString(), currentDocumentName()});
        });
    };
    whenLocalAiReady(beginTask, spec->output == TaskOutput::Corrections);
}

QString MainWindow::documentKey() const
{
    return !m_openedPath.isEmpty() ? QDir::cleanPath(m_openedPath) : QStringLiteral("untitled:") + m_untitledTitle;
}

const DocumentStyle* MainWindow::currentDocumentStyle()
{
    const StylePack* pack = findStylePack(m_documentStyles.value(documentKey()));
    if (!pack) return nullptr;
    m_currentStyle = documentStyle(*pack);
    return &m_currentStyle;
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
    const QString description = bodyFormat.isEmpty() ? pack->description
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
                if (key == documentKey()) m_assistantBall->submitText("建个" + title);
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

void MainWindow::showPlan(const QString& title, const QString& nothingToDo, const QList<PlannedEdit>& plan, const QString& intro)
{
    m_edits.clear();
    m_editsTitle = title;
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
            if (!ok && m_editsTitle == QStringLiteral("起草演示文稿")) return;
            applyRemainingCorrections(fixed + (ok ? 1 : 0));
        });
        return;
    }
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

void MainWindow::restoreLatestDraft()
{
    if (m_recoveryDrafts.isEmpty() || !m_engine || documentBusy()) return;
    if (m_documentOpened) {
        showFeedback("请先关闭当前文档，再恢复草稿。", true);
        return;
    }
    if (!attachEditorView()) return;
    handleRequestAccepted(m_engine->requestRecovery(beginRequest(EngineOperation::Open), m_recoveryDrafts.first()));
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
        const QDir recover(QDir(profile).filePath("data/recover"));
        QMap<QDateTime, QStringList> drafts;
        for (const auto& dir : recover.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
            const QFileInfo changes(dir.filePath() + "/changes/changes0.json");
            if (changes.isFile() && QFileInfo(dir.filePath() + "/Editor.bin").isFile())
                drafts[changes.lastModified()].append(dir.filePath());
        }
        for (const auto& paths : std::as_const(drafts)) m_recoveryDrafts = paths + m_recoveryDrafts;
        if (!drafts.isEmpty()) {
            m_recoveryLabel->setText(QString("检测到 %1 份未保存的异常恢复草稿\n最近修改于 %2")
                .arg(m_recoveryDrafts.size()).arg(drafts.lastKey().toString("yyyy-MM-dd HH:mm")));
            m_recoveryBanner->show();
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

void MainWindow::relocateApplication()
{
    QWidget* parent = m_aiSettings ? static_cast<QWidget*>(m_aiSettings) : this;
    const QString title = QStringLiteral("迁移 Open Office");
    if (m_localAi->downloader()->active()) {
        QMessageBox::information(parent, title, QStringLiteral("正在下载模型。请先暂停下载，再迁移。"));
        return;
    }
    if (m_pendingRequestId || m_waitingForSavedState) {
        QMessageBox::information(parent, title, QStringLiteral("请等当前的文档操作结束后再迁移。"));
        return;
    }
    if (m_documentOpened && (m_documentModified || (m_engine && m_engine->documentModified()))) {
        QMessageBox::information(parent, title, QStringLiteral("当前文档还有没保存的修改。请先保存，再迁移。"));
        return;
    }
    const QString source = QCoreApplication::applicationDirPath();
    const QString start = QFileInfo(source).absolutePath();
    const QString name = QFileInfo(source).fileName();
    const QString chosen = m_relocationFolderChooser
        ? m_relocationFolderChooser(start)
        : QFileDialog::getExistingDirectory(parent, QStringLiteral("选择新位置（会在里面放一个 %1 文件夹）").arg(name), start);
    if (chosen.isEmpty()) return;
    QString error;
    const RelocationPlan plan = planRelocation(source, chosen, &error);
    if (!plan.valid()) {
        QMessageBox::warning(parent, title, error);
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const qint64 bytes = folderBytes(source);
    QApplication::restoreOverrideCursor();
    const auto gigabytes = [](qint64 value) { return QString::number(value / double(1LL << 30), 'f', 1); };
    if (!plan.sameVolume) {
        const qint64 free = QStorageInfo(chosen).bytesAvailable();
        if (free >= 0 && free < bytes + (512LL << 20)) {
            QMessageBox::warning(parent, title, QStringLiteral("软件连同模型约 %1 GB，%2 只剩 %3 GB。请换个位置，或先清理出空间。")
                                                    .arg(gigabytes(bytes), QDir::toNativeSeparators(chosen), gigabytes(free)));
            return;
        }
    }
    QMessageBox box(QMessageBox::Question, title,
                    QStringLiteral("把 Open Office（约 %1 GB，含下载的模型）从\n%2\n搬到\n%3\n\n"
                                   "Open Office 会先关闭，搬好后自动重新打开，桌面和开始菜单的快捷方式会跟着改。%4搬的时候请不要关电脑。")
                        .arg(gigabytes(bytes), QDir::toNativeSeparators(source), QDir::toNativeSeparators(plan.target),
                             plan.sameVolume ? QStringLiteral("在同一个盘里搬，几秒就好。")
                                             : QStringLiteral("要复制到另一个盘，可能要几分钟。")),
                    QMessageBox::NoButton, parent);
    box.setObjectName(QStringLiteral("relocationConfirm"));
    QPushButton* go = box.addButton(QStringLiteral("迁移并重新打开"), QMessageBox::AcceptRole);
    box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() != go) return;
    m_relocation = plan;
    if (m_aiSettings) m_aiSettings->close();
    showFeedback(QStringLiteral("正在关闭，关闭后迁移到 %1…").arg(QDir::toNativeSeparators(plan.target)));
    QTimer::singleShot(0, this, [this] { close(); });
}

void MainWindow::dropRelocation()
{
    if (!m_relocation.valid()) return;
    m_relocation = {};
    QTimer::singleShot(0, this, [this] { showFeedback(QStringLiteral("没有关闭成功，迁移已取消。"), true); });
}

void MainWindow::startConversation()
{
    m_conversation = ConversationStore::create(m_openedPath, m_documentOpened ? currentDocumentName() : QString());
    m_localAi->setConversation({}); // the AI forgets the old one; it stays in 历史
    m_assistantBall->clearConversation();
}

void MainWindow::recordConversationMessage(const ConversationMessage& message)
{
    if (m_conversation.messages.isEmpty() && m_conversation.documentName.isEmpty() && m_documentOpened) {
        m_conversation.documentPath = m_openedPath;
        m_conversation.documentName = currentDocumentName();
    }
    if (message.role == "user") m_localAi->rememberConstraints(message.text);
    m_conversation.messages.append(message);
    if (!m_conversation.titleChosen && m_conversation.title.isEmpty())
        m_conversation.title = ConversationStore::titleFrom(message.role == QStringLiteral("user") ? message.text : message.title);
    saveConversation();
}

void MainWindow::saveConversation()
{
    if (m_conversation.messages.isEmpty()) return; // an empty conversation is not kept
    m_conversation.updated = QDateTime::currentDateTime();
    m_conversation.modelHistory = m_localAi->conversation();
    m_conversation.sessionConstraints = m_localAi->sessionConstraints();
    m_conversation.sessionFocus = m_localAi->focus();
    if (!m_conversations.save(m_conversation))
        showFeedback(QStringLiteral("对话没能保存到 %1。").arg(QDir::toNativeSeparators(m_conversations.folder())), true);
}

void MainWindow::showConversations()
{
    const QDate today = QDate::currentDate();
    const auto when = [today](const QDateTime& time) {
        const QDateTime local = time.toLocalTime();
        const QString clock = local.toString(QStringLiteral("HH:mm"));
        if (local.date() == today) return QStringLiteral("今天 ") + clock;
        if (local.date() == today.addDays(-1)) return QStringLiteral("昨天 ") + clock;
        if (local.date().year() == today.year()) return local.toString(QStringLiteral("M月d日 ")) + clock;
        return local.toString(QStringLiteral("yyyy年M月d日"));
    };
    QList<AssistantBall::ConversationEntry> entries;
    for (const Conversation& saved : m_conversations.list())
        entries.append({saved.id, saved.title, saved.documentName, when(saved.updated), int(saved.messages.size()),
                        saved.id == m_conversation.id});
    m_assistantBall->showConversationList(entries);
}

void MainWindow::openConversation(const QString& id)
{
    if (m_assistantBall->working()) return; // the buttons are off then; an answer must finish first
    const auto loaded = m_conversations.load(id);
    if (!loaded) {
        showConversations(); // deleted meanwhile
        return;
    }
    m_conversation = *loaded;
    if (m_conversation.modelHistory.isEmpty()) {
        for (const auto& turn : m_conversation.messages)
            if (turn.ok && !turn.text.trimmed().isEmpty()) m_conversation.modelHistory.append(QJsonObject{
                {QStringLiteral("role"), turn.role}, {QStringLiteral("content"), turn.text}});
    }
    m_localAi->setConversation(m_conversation.modelHistory, m_conversation.sessionConstraints, m_conversation.sessionFocus);
    m_assistantBall->restoreConversation(m_conversation.messages);
    if (m_assistantBall->docked() && isVisible() && !isMinimized()) updateAssistantVisibility();
    // Say which file it was about when that is not the open document.
    if (sameFile(m_conversation.documentPath, m_openedPath)
        || (m_conversation.documentPath.isEmpty() && m_conversation.sessionFocus.documentKey == documentKey())) return;
    const QString name = m_conversation.documentName.isEmpty() ? QStringLiteral("一份未保存的新文档") : m_conversation.documentName;
    QList<AssistantBall::CardAction> actions;
    const QString path = m_conversation.documentPath;
    if (!path.isEmpty() && QFileInfo::exists(path))
        actions.append({QStringLiteral("打开 ") + QFileInfo(path).fileName(), [this, path] {
                            selectDocument(path);
                            openSelectedDocument();
                        }});
    m_assistantBall->showCard(QStringLiteral("工作文件"),
                              QStringLiteral("这个对话是关于 %1 的，现在打开的是 %2。")
                                  .arg(name, m_documentOpened ? currentDocumentName() : QStringLiteral("首页")),
                              actions);
}

void MainWindow::renameConversation(const QString& id, const QString& title)
{
    if (id == m_conversation.id) {
        m_conversation.title = title;
        m_conversation.titleChosen = true;
        saveConversation();
    } else {
        m_conversations.rename(id, title);
    }
    showConversations();
}

void MainWindow::deleteConversation(const QString& id)
{
    m_conversations.remove(id);
    if (id == m_conversation.id) startConversation(); // its bubbles go too
    showConversations();
}

void MainWindow::followDocumentWithConversation(EngineOperation operation, const QString& previousPath)
{
    const QString name = currentDocumentName();
    if (operation == EngineOperation::Save) {
        // 另存为 renames the document the conversation is about; it stays the same conversation.
        if (m_conversation.documentPath.isEmpty() || sameFile(m_conversation.documentPath, previousPath)) {
            m_conversation.documentPath = m_openedPath;
            m_localAi->focus().documentKey = documentKey();
            m_conversation.documentName = name;
            saveConversation();
        }
        return;
    }
    if (operation != EngineOperation::Open && operation != EngineOperation::Create) return;
    // Another document begins its own conversation (the old one is in 历史), unless this
    // conversation is about the document just opened.
    if (!m_conversation.messages.isEmpty() && !sameFile(m_openedPath, m_conversation.documentPath)) {
        startConversation();
        return;
    }
    m_conversation.documentPath = m_openedPath;
    m_conversation.documentName = name;
    saveConversation();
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

void MainWindow::handleProposedCommand(const AssistantCommand& proposed)
{
    // "放在文末": the end of the document, whatever position the model chose.
    AssistantCommand command = proposed;
    if (command.name == "editor.runApi") {
        runAssistantCommand(command, {}, !validateCommand(command).ok);
        return;
    }
    if (m_designing) {
        if (!m_styleTargets.isEmpty() && command.name.startsWith("format.")) {
            // 以大纲核准明确指令的范围，尤其防止小模型把全部小标题缩成选区。
            command = m_styleTargets.takeFirst().command;
        } else if (command.name != "document.outline" && command.name != "table.read"
                   && command.name != "format.paragraphs" && command.name != "format.text"
                   && command.name != "format.cells" && command.name != "table.style"
                   && command.name != "page.setup" && command.name != "document.headerFooter"
                   && !(command.name == "format.selection" && !documentFormatTarget(m_localAi->lastRequest())
                        && !wholeDocumentStyleRequest(m_localAi->lastRequest()))) {
            m_localAi->commandFinished(command, {false, "style_only", QStringLiteral("请按大纲使用段落、文字或表格格式命令。"), {}});
            return;
        }
    }
    static const QRegularExpression atTheEnd(QStringLiteral("文末|末尾|结尾|最后面|文档最后|全文最后|\\bat the end\\b"),
                                             QRegularExpression::CaseInsensitiveOption);
    if (command.name == QStringLiteral("text.insert") && atTheEnd.match(m_localAi->lastRequest()).hasMatch())
        command.arguments.insert(QStringLiteral("position"), QStringLiteral("end"));
    // The column a sort or filter is for, and the columns of a chart, as the person named them
    // (small models miscount columns); only on the sheet that was read.
    if (command.name == "slide.add")
        command.arguments = groundedSlide(command.arguments, m_localAi->lastRequest() + "\n" + m_slideMaterial);
    const QString onSheet = command.arguments.value(QStringLiteral("sheet")).toString();
    if (!m_sheetRead.isEmpty() && (onSheet.isEmpty() || onSheet == m_sheetRead.value(QStringLiteral("sheet")).toString())) {
        const QString request = m_localAi->lastRequest();
        const char* key = command.name == QStringLiteral("cells.sort") && !command.arguments.contains(QStringLiteral("keys"))
            ? "by" : command.name == QStringLiteral("cells.filter") ? "column" : nullptr;
        if (key) {
            const QStringList values = filterValues(command.arguments);
            const QString chosen = command.arguments.value(QLatin1String(key)).toString();
            const QString meant = sheetColumnFor(request, m_sheetRead, chosen, values);
            if (meant != chosen) command.arguments.insert(QLatin1String(key), meant);
        }
        if (command.name == QStringLiteral("chart.add")) {
            const QString chosen = command.arguments.value(QStringLiteral("range")).toString();
            const QString meant = chartRangeFor(request, m_sheetRead, chosen);
            if (meant != chosen) command.arguments.insert(QStringLiteral("range"), meant);
        }
    }
    if (command.name == QStringLiteral("cells.set")) {
        // A header and its formulas one row off (small models do): put where they refer to.
        QString start = command.arguments.value(QStringLiteral("start")).toString();
        QJsonArray rows = command.arguments.value(QStringLiteral("rows")).toArray();
        normalizeCellsSet(start, rows);
        command.arguments.insert(QStringLiteral("start"), start);
        command.arguments.insert(QStringLiteral("rows"), rows);
    }
    if (command.name == QStringLiteral("text.insert")) {
        // A table written as HTML (small models do), or as Markdown marked "plain": the program
        // makes it a Markdown table, so it goes in as a table and is checked after inserting,
        // instead of "<td>" or "|" landing in the text.
        const QString text = command.arguments.value(QStringLiteral("text")).toString();
        QString asMarkdown = htmlAsMarkdown(text);
        // The columns the person named are the header, also when the model left it out.
        const QStringList columns = requestedColumns(m_localAi->lastRequest());
        if (!columns.isEmpty()) asMarkdown = withTableHeader(asMarkdown, columns);
        if (asMarkdown != text || !markdownTables(text).isEmpty()) {
            command.arguments.insert(QStringLiteral("text"), asMarkdown);
            command.arguments.insert(QStringLiteral("format"), QStringLiteral("markdown"));
        }
    }
    // Reading is immediate; anything that changes or saves the document waits
    // for the person's "执行" (the change stays undoable either way).
    // An unknown or malformed call is refused by validation and reported back to the model.
    const CommandSpec* spec = findCommand(command.name);
    // A command that cannot run (wrong or missing arguments) is never put to the person:
    // the model hears what is wrong and may try again.
    if (!spec || !validateCommand(command).ok) {
        runAssistantCommand(command, {}, true);
        return;
    }
    const bool confirm = spec->changesDocument || command.name == QStringLiteral("document.save")
        || command.name == QStringLiteral("document.create");
    if (!confirm) {
        runAssistantCommand(command);
        return;
    }
    QString preview;
    const QString text = command.arguments.value(QStringLiteral("text")).toString();
    const QString shown = text.size() > 300 ? text.left(300) + QStringLiteral("…") : text;
    const QString format = command.arguments.value(QStringLiteral("format")).toString();
    if (command.name == QStringLiteral("text.insert")
        && (format == QStringLiteral("markdown") || (format.isEmpty() && looksLikeMarkdown(text)))) {
        // What goes in, as it will look: a table as a table, not "|---|".
        const QString position = command.arguments.value(QStringLiteral("position")).toString();
        const QString where = position == QStringLiteral("end") ? QStringLiteral("在文档最后插入：")
            : position == QStringLiteral("after") ? QStringLiteral("在当前段落后面插入：") : QStringLiteral("在光标处插入：");
        const QString html = QStringLiteral("<p>") + where.toHtmlEscaped() + QStringLiteral("</p>")
            + markdownToHtml(text.size() > 3000 ? text.left(3000) : text, MarkdownTarget::Bubble, currentDocumentStyle());
        using Action = AssistantBall::CardAction;
        m_assistantBall->showRichCard(QStringLiteral("助手想要") + spec->title, html,
            {Action{QStringLiteral("执行"), [this, command] { runAssistantCommand(command); }},
             Action{QStringLiteral("不要"), [this, command] { m_localAi->commandDeclined(command); }}}, true);
        return;
    }
    if (command.name == QStringLiteral("cells.set") || command.name == QStringLiteral("slide.add")) {
        // What goes in, as it will look: the cells as a table, the slide as a title and its points.
        QString html = QStringLiteral("<p>") + describeCommand(command).toHtmlEscaped() + QStringLiteral("</p>");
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
            if ((command.arguments.contains("layout") || command.arguments.contains("style")) && !slideSummary.isEmpty())
                html += QStringLiteral("<p>") + slideSummary.toHtmlEscaped() + QStringLiteral("</p>");
            const QJsonArray points = command.arguments.value(QStringLiteral("points")).toArray();
            if (!points.isEmpty()) {
                html += QStringLiteral("<ul>");
                for (const QJsonValue& point : points) html += QStringLiteral("<li>") + point.toVariant().toString().toHtmlEscaped() + QStringLiteral("</li>");
                html += QStringLiteral("</ul>");
            }
        }
        using Action = AssistantBall::CardAction;
        m_assistantBall->showRichCard(QStringLiteral("助手想要") + spec->title, html,
            {Action{QStringLiteral("执行"), [this, command] { runAssistantCommand(command); }},
             Action{QStringLiteral("不要"), [this, command] { m_localAi->commandDeclined(command); }}}, true);
        return;
    }
    if (command.name == QStringLiteral("text.insert")) {
        preview = (command.arguments.value(QStringLiteral("position")).toString() == QStringLiteral("after")
                       ? QStringLiteral("在当前段落后面插入：\n") : QStringLiteral("在光标处插入：\n")) + shown;
    } else if (command.name == QStringLiteral("selection.replace")) {
        preview = QStringLiteral("把选中的文字改为：\n") + shown;
    } else if (command.name == QStringLiteral("document.replaceText")) {
        preview = QStringLiteral("把文档中所有“") + command.arguments.value(QStringLiteral("find")).toString()
            + QStringLiteral("”改为“") + command.arguments.value(QStringLiteral("replace")).toString() + QStringLiteral("”。");
    } else {
        // What exactly changes, not what the command can do in general.
        preview = describeCommand(command);
        if (preview.isEmpty()) preview = spec->description;
    }
    using Action = AssistantBall::CardAction;
    m_assistantBall->showCard(QStringLiteral("助手想要") + spec->title, preview,
        {Action{QStringLiteral("执行"), [this, command] { runAssistantCommand(command); }},
         Action{QStringLiteral("不要"), [this, command] { m_localAi->commandDeclined(command); }}}, true);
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

void MainWindow::runReplaceAfterSave()
{
    auto retry = std::move(m_replaceAfterSave);
    m_replaceAfterSave = nullptr;
    resetCloseAfterSave(); // Re-enables an editor paused while waiting.
    refreshCapabilities();
    if (retry) QTimer::singleShot(0, this, retry);
}

quint64 MainWindow::beginRequest(EngineOperation operation)
{
    m_pendingOperation = operation;
    m_pendingRequestId = ++m_nextRequestId;
    refreshCapabilities();
    showFeedback(operation == EngineOperation::Close
        ? QStringLiteral("正在关闭文档…")
        : operation == EngineOperation::Save
            ? QStringLiteral("正在保存，等待编辑引擎确认完成……")
            : operation == EngineOperation::Create
                ? QStringLiteral("正在新建文档，等待编辑引擎确认就绪……")
                : QStringLiteral("正在加载，等待编辑引擎确认文档就绪……"));
    return m_pendingRequestId;
}

void MainWindow::handleRequestAccepted(const EngineResult& result)
{
    if (!result.ok) {
        if (m_pendingOperation == EngineOperation::Close) { m_returningHome = false; dropRelocation(); }
        m_pendingRequestId = 0;
        resetCloseAfterSave();
        refreshCapabilities();
        showFeedback(result.message, true);
    } else if (m_pendingOperation == EngineOperation::Open || m_pendingOperation == EngineOperation::Create) {
        // The native CEF host must be visible while its document loads. This
        // does not update document readiness or session state before completion.
        m_workspace->setCurrentWidget(m_editorPage);
    }
    // Acceptance is not completion. State and success messages are updated only
    // by a matching completion event from the backend.
}

void MainWindow::handleOperationFinished(quint64 requestId, EngineOperation operation,
                                       const EngineResult& result, const QString& path, DocumentKind kind)
{
    if (!m_pendingRequestId || requestId != m_pendingRequestId || operation != m_pendingOperation)
        return;
    m_pendingRequestId = 0;
    if (m_assistantHostRequest && requestId == m_assistantHostRequest) {
        // The assistant reports the engine's confirmed result, not the request.
        m_assistantHostRequest = 0;
        CommandOutcome outcome{result.ok, result.code, result.message, {}};
        if (result.ok && !path.isEmpty()) outcome.value.insert(QStringLiteral("file"), QFileInfo(path).fileName());
        const AssistantCommand command = m_assistantCommand;
        const CommandDone done = std::move(m_assistantDone);
        m_assistantDone = {};
        const bool quiet = m_assistantQuiet;
        m_assistantQuiet = false;
        QTimer::singleShot(0, this, [this, command, outcome, done, quiet] { finishAssistantCommand(command, outcome, done, quiet); });
    }
    if (operation == EngineOperation::Close) {
        const bool home = m_returningHome;
        m_returningHome = false;
        resetCloseAfterSave();
        if (!result.ok) {
            dropRelocation();
            refreshCapabilities();
            showFeedback(result.message, true);
            return;
        }
        // Close has no document result and must bypass open/save path guards.
        // Keep the editor host alive until this acknowledgement is received.
        if (home) {
            if (m_editorView) m_editorView->deleteLater();
            m_editorView = nullptr;
            m_documentOpened = m_documentModified = false;
            m_openedPath.clear();
            m_untitledTitle.clear();
            m_openedKind = DocumentKind::Unknown;
            m_localAi->setDocumentKind({});
            m_editorTitleLabel->clear();
            setWindowModified(false);
            m_workspace->setCurrentWidget(m_homePage);
            refreshCapabilities();
            showFeedback(QStringLiteral("文档已关闭。"));
            return;
        }
        m_closeHandshakeCompleted = true;
        close();
        return;
    }
    if (!result.ok) {
        resetCloseAfterSave();
        refreshCapabilities();
        showFeedback(result.message, true);
        return;
    }
    // An open/save completion must identify the actual file, not merely echo a
    // queued destination. This guard does not replace real round-trip testing.
    if ((operation != EngineOperation::Create && path.isEmpty()) || kind == DocumentKind::Unknown) {
        resetCloseAfterSave();
        refreshCapabilities();
        showFeedback(QStringLiteral("编辑引擎返回的完成信息不完整，未标记操作成功。"), true);
        return;
    }
    const QString previousPath = m_openedPath;
    if (operation != EngineOperation::Save) m_sheetRulesChanged = false;
    m_savedSheetHash = m_sheetRulesChanged && kind == DocumentKind::Spreadsheet
        && path.endsWith(".xlsx", Qt::CaseInsensitive) && result.code != "unchanged" ? sheetDigest(path) : QByteArray();
    m_openedPath = path;
    m_openedKind = kind;
    if (!path.isEmpty() && operation != EngineOperation::Create) rememberDocument(path);
    m_localAi->setDocumentKind(kind == DocumentKind::Text ? QStringLiteral("text")
                               : kind == DocumentKind::Spreadsheet ? QStringLiteral("spreadsheet")
                               : kind == DocumentKind::Presentation ? QStringLiteral("presentation") : QString());
    if (operation == EngineOperation::Create) {
        m_untitledTitle = m_pendingTitle;
        ++m_untitledCounts[static_cast<int>(kind)];
    }
    m_documentOpened = true;
    m_documentModified = m_engine->documentModified();
    updateDocumentTitle();
    refreshCapabilities();
    followDocumentWithConversation(operation, previousPath);
    if (operation == EngineOperation::Save) {
        if ((m_closeAfterSave || m_replaceAfterSave) && m_documentModified) {
            awaitSavedState();
            return;
        }
        showFeedback(m_documentModified
            ? QStringLiteral("保存已完成，但仍有后续修改尚未保存。")
            : result.code == QStringLiteral("unchanged") ? result.message
            : QStringLiteral("编辑引擎已确认文档保存完成。"));
        const bool mayClose = m_closeAfterSave && !m_documentModified;
        m_closeAfterSave = false;
        if (mayClose) close();
        else if (m_replaceAfterSave && !m_documentModified) runReplaceAfterSave();
    } else {
        if (!m_selectedPath.isEmpty())
            m_selectionStateLabel->setText(sameFile(m_selectedPath, path)
                ? QStringLiteral("文档已由编辑引擎加载") : QStringLiteral("文件已选择 · 尚未打开"));
        if (m_selectionCard && sameFile(m_selectedPath, path)) m_selectionCard->hide();
        m_workspace->setCurrentWidget(m_editorPage);
        updateAssistantVisibility();
        // An open assistant follows the document: what it offers depends on the kind.
        if (m_assistantBall->expanded()) refreshQuickActions();
        else showQuickActionsFor({});
        showFeedback(operation == EngineOperation::Create
            ? QStringLiteral("已新建文档，编辑引擎已确认就绪。")
            : QStringLiteral("文档已就绪"));
    }
}

void MainWindow::resetCloseAfterSave()
{
    m_closeAfterSave = false;
    m_replaceAfterSave = nullptr;
    m_waitingForSavedState = false;
    if (m_closeAfterSaveTimer) m_closeAfterSaveTimer->stop();
    if (m_editorPausedForClose && m_editorView)
        m_editorView->setEnabled(m_editorWasEnabledBeforeClose);
    m_editorPausedForClose = false;
}

void MainWindow::awaitSavedState()
{
    m_waitingForSavedState = true;
    if (m_editorView && !m_editorPausedForClose) {
        m_editorWasEnabledBeforeClose = m_editorView->isEnabled();
        m_editorPausedForClose = true;
        m_editorView->setEnabled(false);
    }
    m_closeAfterSaveTimer->start();
    refreshCapabilities();
    showFeedback(m_closeAfterSave
        ? QStringLiteral("保存已完成，正在等待编辑器确认文档状态后关闭…")
        : QStringLiteral("保存已完成，正在等待编辑器确认文档状态…"));
}

void MainWindow::updateDocumentTitle()
{
    if (!m_documentOpened) return;
    const auto name = !m_openedPath.isEmpty() ? QFileInfo(m_openedPath).fileName()
        : !m_untitledTitle.isEmpty() ? m_untitledTitle
        : QStringLiteral("未命名.") + extensionFor(m_openedKind);
    m_editorTitleLabel->setText(name + (m_documentModified ? QStringLiteral(" · 未保存") : QString()));
    m_editorPageAction->setText(name + (m_documentModified ? QStringLiteral(" ●") : QString()));
    m_editorPageAction->setIcon(lineIcon(m_openedKind == DocumentKind::Spreadsheet ? Glyph::Grid
                                         : m_openedKind == DocumentKind::Presentation ? Glyph::Slides : Glyph::Document,
                                         QColor(m_openedKind == DocumentKind::Spreadsheet ? "#0F9D73"
                                                : m_openedKind == DocumentKind::Presentation ? "#D97226" : "#2F6BFF"), 18));
    m_editorPageAction->setToolTip(m_documentModified ? name + QStringLiteral("（有未保存的修改）") : name);
    setWindowTitle(name + QStringLiteral("[*] - Open Office"));
    setWindowModified(m_documentModified);
}

void MainWindow::animateHomeCards()
{
    for (int i = 0; i < m_createCards.size(); ++i) m_createCards[i]->playEntrance(i * 40);
}

void MainWindow::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);
    if (!m_homeShown && m_workspace->currentWidget() == m_homePage) { m_homeShown = true; animateHomeCards(); }
    applyTitleBar();
    // After the first layout pass, so the ball docks to the final geometry.
    QTimer::singleShot(0, this, [this] { updateAssistantVisibility(); });
}

void MainWindow::hideEvent(QHideEvent* event)
{
    m_assistantBall->setBallVisible(false);
    QMainWindow::hideEvent(event);
}

void MainWindow::moveEvent(QMoveEvent* event)
{
    QMainWindow::moveEvent(event);
    m_assistantBall->followAnchor();
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    m_assistantBall->followAnchor();
    if (m_assistantBall->docked()) QTimer::singleShot(0, this, [this] { m_assistantBall->followAnchor(); });
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (m_closeHandshakeCompleted) {
        m_closeHandshakeCompleted = false;
        event->accept();
        return;
    }
    if (m_waitingForSavedState) {
        showFeedback(QStringLiteral("保存已完成，正在等待编辑器确认文档状态后关闭…"));
        event->ignore();
        return;
    }
    if (m_pendingRequestId) {
        if (m_pendingOperation == EngineOperation::Close) m_returningHome = false;
        showFeedback(m_pendingOperation == EngineOperation::Close
            ? QStringLiteral("正在关闭文档…")
            : QStringLiteral("请等待当前文档操作结束后再关闭窗口。"),
            m_pendingOperation != EngineOperation::Close);
        event->ignore();
        return;
    }
    bool discardChanges = false;
    if (m_documentOpened && (m_documentModified || (m_engine && m_engine->documentModified()))) {
        const auto choice = askToSaveChanges(this, QStringLiteral("当前文档有未保存的修改。关闭前是否保存？"));
        if (choice != QMessageBox::Discard) {
            event->ignore();
            if (choice != QMessageBox::Save) dropRelocation();
            if (choice == QMessageBox::Save) {
                m_closeAfterSave = true;
                saveDocument();
            }
            return;
        }
        discardChanges = true;
    }
    if (m_engine && m_engine->needsCloseHandshake()) {
        event->ignore();
        const auto requestId = beginRequest(EngineOperation::Close);
        handleRequestAccepted(m_engine->requestClose(requestId, discardChanges));
        return;
    }
    resetCloseAfterSave();
    event->accept();
}

void MainWindow::refreshCapabilities()
{
    const auto capabilities = m_engine ? m_engine->capabilities() : EngineCapabilities{};
    const bool ready = capabilities.available;
    if (!m_documentOpened)
        setWindowTitle(QStringLiteral("Open Office[*]"));
    const bool idle = m_pendingRequestId == 0 && !m_waitingForSavedState;
    const bool sessionOpenLocked = ready && !capabilities.open && m_documentOpened;
    const QString openUnavailable = sessionOpenLocked
        ? QStringLiteral("当前窗口已打开一份文档。请在新实例中打开其他文件。")
        : QStringLiteral("当前引擎暂不可打开文档。");
    m_selectFileAction->setEnabled(idle && (!ready || capabilities.open));
    m_openDocumentAction->setEnabled(ready && idle && capabilities.open && !m_selectedPath.isEmpty());
    m_saveDocumentAction->setEnabled(ready && idle && capabilities.save && m_documentOpened);
    m_saveAsAction->setEnabled(ready && idle && capabilities.saveAs && m_documentOpened);
    m_printAction->setEnabled(ready && idle && m_documentOpened && m_engine->supportsEditorAction(EditorAction::Print));
    m_exportPdfAction->setEnabled(ready && idle && m_documentOpened
                                  && m_engine->supportsEditorAction(EditorAction::ExportPdf));
    m_editorPageAction->setEnabled(m_documentOpened || m_pendingRequestId);
    if (!m_documentOpened) m_editorPageAction->setText(QStringLiteral("编辑器"));
    updateTopBar();
    const auto creatable = [this](DocumentKind kind) { return m_engine && m_engine->canCreate(kind); };
    m_createTextAction->setEnabled(ready && idle && creatable(DocumentKind::Text));
    m_createSpreadsheetAction->setEnabled(ready && idle && creatable(DocumentKind::Spreadsheet));
    m_createPresentationAction->setEnabled(ready && idle && creatable(DocumentKind::Presentation));
    const QString unavailable = QStringLiteral("ONLYOFFICE 引擎尚未接入，此功能暂不可用。");
    for (auto* action : {m_openDocumentAction, m_saveDocumentAction, m_saveAsAction, m_createTextAction,
                         m_createSpreadsheetAction, m_createPresentationAction}) {
        action->setToolTip(ready ? action->text() : unavailable);
    }
    m_editorPageAction->setToolTip(QStringLiteral("返回当前文档"));
    if (ready) {
        if (!creatable(DocumentKind::Spreadsheet))
            m_createSpreadsheetAction->setToolTip(QStringLiteral("当前版本暂不支持新建表格。"));
        if (!creatable(DocumentKind::Presentation))
            m_createPresentationAction->setToolTip(QStringLiteral("当前版本暂不支持新建演示。"));
    }
    m_selectFileAction->setToolTip(ready && !capabilities.open ? openUnavailable : m_selectFileAction->text());
    if (ready && !capabilities.open) m_openDocumentAction->setToolTip(openUnavailable);
    m_buildStatusLabel->setText(ready ? QStringLiteral("就绪") : QStringLiteral("准备中"));
    m_attributionLabel->setText(ready
        ? QStringLiteral("基于 ONLYOFFICE · 原开发者 Ascensio System SIA")
        : QStringLiteral("ONLYOFFICE 接入准备中 · 未包含上游引擎"));
    m_engineStatusLabel->setText(ready ? QStringLiteral("ONLYOFFICE 引擎可用")
                                       : QStringLiteral("正在准备编辑引擎"));
    if (m_engineBanner) m_engineBanner->setVisible(!ready || sessionOpenLocked);
    m_engineDescriptionLabel->setText(!ready
        ? QStringLiteral("当前可选择本地文件；编辑、新建和保存暂不可用。")
        : sessionOpenLocked ? openUnavailable
        : QStringLiteral("文档操作通过当前引擎执行，加载与保存结果以引擎确认为准。"));
}

void MainWindow::showFeedback(const QString& message, bool error)
{
    m_feedbackLabel->setText(message);
    m_editorFeedbackLabel->setText(message);
    m_feedbackLabel->setProperty("error", error);
    m_feedbackLabel->style()->unpolish(m_feedbackLabel);
    m_feedbackLabel->style()->polish(m_feedbackLabel);
}

void MainWindow::showAbout()
{
    QMessageBox dialog(this);
    dialog.setWindowTitle(QStringLiteral("关于 Open Office"));
    dialog.setTextFormat(Qt::PlainText);
    const bool ready = m_engine && m_engine->capabilities().available;
    dialog.setText(QStringLiteral("Open Office\nWindows 桌面办公软件"));
    const QString engineInfo = ready ? QStringLiteral(
        "本程序已接入 ONLYOFFICE 编辑引擎，当前可用操作由引擎能力决定。文档加载与保存结果以引擎确认为准。\n\n"
        "ONLYOFFICE 开源组件原开发者：Ascensio System SIA。保留原开发者署名及适用的许可信息。\n\n") : QStringLiteral(
        "这是本项目自己的原生程序入口。当前未包含 ONLYOFFICE 编辑引擎，不能编辑或保存办公文件。\n\n"
        "计划基于 ONLYOFFICE 开源组件接入文档、表格与演示能力，并保留原开发者署名及适用的许可信息。\n\n");
    dialog.setInformativeText(engineInfo + QStringLiteral(
        "ONLYOFFICE is a trademark of Ascensio System SIA.\n"
        "本项目不是 ONLYOFFICE 或 Apache OpenOffice 的官方发行版本。\n\n"
        "本程序使用 Qt；第三方许可信息见项目 THIRD_PARTY_NOTICES.md。"));
    dialog.setStandardButtons(QMessageBox::Ok);
    dialog.exec();
}

void MainWindow::applyTheme()
{
    // The design tokens (theme_tokens.h): surfaces a step apart instead of borders, one accent,
    // never pure black; dark text a little lighter in weight.
    const ThemeTokens& t = themeTokens(m_darkTheme);
    const auto c = [](const QColor& colour) { return cssColor(colour); };
    QString sheet = QStringLiteral(R"(
        QMainWindow, QWidget#applicationSurface, QWidget#homeContent, QWidget#editorHostPage { background: @surface0; color: @ink; }
        QWidget { font-family: "Microsoft YaHei UI", "Segoe UI"; font-size: 13px; color: @ink; }
        QFrame#sidebar { background: @surface1; border: none; }
        QScrollArea { background: @surface0; border: none; }
        QLabel { background: transparent; }
        QLabel#brandLabel { font-size: 15px; font-weight: @semibold; color: @ink; }
        QLabel#railSectionLabel { color: @muted; font-size: 11px; font-weight: @semibold; }
        QLabel#pageHeading { font-size: 28px; font-weight: @semibold; color: @ink; }
        QLabel#eyebrowLabel { color: @secondary; font-size: 12px; }
        QLabel#mutedLabel, QLabel#selectedFilePathLabel, QLabel#selectedFileInfoLabel, QLabel#activityStatusLabel { color: @secondary; }
        QLabel#sidebarFootnote { color: @muted; font-size: 11px; }
        QLabel#sectionHeading, QLabel#selectedFileNameLabel { font-size: 14px; font-weight: @semibold; color: @ink; }
        QLabel#emptyTitle { font-size: 14px; font-weight: @medium; color: @ink; }
        QLabel#cardHeading { font-size: 16px; font-weight: @semibold; }
        QFrame#documentCard, QFrame#selectionCard, QFrame#recentCard { background: @surface2; border: none; border-radius: 16px; }
        QFrame#engineBanner, QFrame#recoveryBanner { background: @accentSoft; border: none; border-radius: 12px; }
        QLineEdit#recentSearchEdit { background: @surface2; color: @ink; border: 1px solid @surface3; border-radius: 8px; padding: 7px 12px; }
        QLineEdit#recentSearchEdit:focus { border-color: @accent; }
        QLabel#engineStatusLabel { color: @accent; font-weight: @semibold; }
        QLabel#engineDescriptionLabel { color: @secondary; font-size: 12px; }
        QLabel#selectionStateLabel { color: @secondary; font-size: 12px; }
        QLabel#activityStatusLabel[error="true"] { color: @danger; }
        QPushButton { background: @surface2; color: @ink; border: none; border-radius: 8px; padding: 8px 15px; min-height: 20px; font-weight: @medium; }
        QPushButton:hover { background: @surface3; }
        QPushButton:pressed { background: @accentSoft; }
        QPushButton:focus { border: 1.5px solid @focus; padding: 6px 13px; }
        QPushButton:disabled { color: @muted; background: @surface1; }
        QPushButton[primary="true"] { background: @accent; color: #FFFFFF; }
        QPushButton[primary="true"]:hover { background: @accentHover; }
        QPushButton[primary="true"]:disabled { background: @surface3; color: @muted; }
        QPushButton#toolboxNavButton, QPushButton#templatesNavButton, QPushButton#homeNavButton, QPushButton#localFilesNavButton, QPushButton#editorNavButton,
        QPushButton#aiSettingsNavButton, QPushButton#railToggleButton {
            text-align: left; padding: 8px 10px; min-height: 20px; border: none; background: transparent; color: @secondary; border-radius: 8px; }
        QPushButton[railCollapsed="true"] { text-align: center; padding: 8px 0px; }
        QPushButton#toolboxNavButton:hover, QPushButton#templatesNavButton:hover, QPushButton#homeNavButton:hover, QPushButton#localFilesNavButton:hover, QPushButton#editorNavButton:hover,
        QPushButton#aiSettingsNavButton:hover, QPushButton#railToggleButton:hover { background: @surface3; color: @ink; }
        QPushButton#homeNavButton[navActive="true"], QPushButton#editorNavButton[navActive="true"] { background: transparent; color: @ink; }
        QPushButton#editorNavButton:disabled { color: @muted; background: transparent; }
        QPushButton#aiStatusPill { background: @surface2; color: @secondary; border-radius: 14px; padding: 6px 14px; font-size: 12px; font-weight: @regular; }
        QPushButton#aiStatusPill:hover { background: @surface3; color: @ink; }
        QWidget#assistantDockSpace { background: @surface2; }
        QMenuBar, QToolBar, QStatusBar { background: @surface1; color: @ink; border: none; }
        QMenuBar { padding: 2px 8px; }
        QMenuBar::item { padding: 6px 12px; background: transparent; border-radius: 6px; }
        QMenuBar::item:selected { background: @surface3; }
        QMenu { background: @surface2; border: 1px solid @hairlineStrong; border-radius: 10px; padding: 6px; }
        QMenu::item { padding: 7px 30px 7px 22px; border-radius: 6px; }
        QMenu::item:selected { background: @accentSoft; color: @ink; }
        QMenu::item:disabled { color: @muted; }
        QMenu::separator { height: 1px; background: @hairline; margin: 5px 8px; }
        QToolBar#mainToolBar { padding: 4px 10px; spacing: 4px; background: @surface1; }
        QWidget#integratedTitleBar { background: @surface1; }
        QWidget#integratedTitleBar QToolBar#mainToolBar { padding: 0; }
        QToolButton#brandButton { font-weight: @semibold; padding: 5px 10px; }
        QToolButton#brandButton::menu-indicator { image: none; }
        QToolBar::separator { background: @hairlineStrong; width: 1px; margin: 6px 7px; }
        QToolButton { border: none; border-radius: 6px; padding: 6px 9px; background: transparent; color: @ink; }
        QToolButton:hover { background: @surface3; }
        QToolButton:pressed { background: @accentSoft; }
        QToolButton:checked { background: @accentSoft; }
        QToolButton:focus { border: 1.5px solid @focus; }
        QToolButton:disabled { color: @muted; }
        QStatusBar { padding: 3px 12px; }
        QStatusBar::item { border: none; }
        QStatusBar QLabel { color: @muted; font-size: 11px; }
        QScrollBar:vertical { width: 8px; background: transparent; margin: 2px; }
        QScrollBar::handle:vertical { min-height: 28px; background: rgba(120, 134, 158, 0.30); border-radius: 4px; }
        QScrollBar::handle:vertical:hover { background: rgba(120, 134, 158, 0.48); }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }
        QToolTip { background: @surface2; color: @ink; border: 1px solid @hairlineStrong; border-radius: 6px; padding: 5px 8px; }
        QMessageBox { background: @surface2; }
    )");
    const QList<QPair<QString, QString>> values{
        {QStringLiteral("@surface0"), c(t.surface0)}, {QStringLiteral("@surface1"), c(t.surface1)},
        {QStringLiteral("@surface2"), c(t.surface2)}, {QStringLiteral("@surface3"), c(t.surface3)},
        {QStringLiteral("@secondary"), c(t.inkSecondary)}, {QStringLiteral("@muted"), c(t.inkMuted)},
        {QStringLiteral("@ink"), c(t.inkPrimary)},
        {QStringLiteral("@hairlineStrong"), c(t.hairlineStrong)}, {QStringLiteral("@hairline"), c(t.hairline)},
        {QStringLiteral("@accentSoft"), c(t.accentSoft)}, {QStringLiteral("@accentHover"), c(t.accentHover)},
        {QStringLiteral("@accent"), c(t.accent)}, {QStringLiteral("@danger"), c(t.danger)},
        {QStringLiteral("@focus"), c(t.focusInner)},
        {QStringLiteral("@regular"), QString::number(t.weightRegular)}, {QStringLiteral("@medium"), QString::number(t.weightMedium)},
        {QStringLiteral("@semibold"), QString::number(t.weightSemibold)}};
    for (const auto& [name, value] : values) sheet.replace(name, value);
    setStyleSheet(sheet);
    static_cast<SpringSidebarFrame*>(m_sidebar)->capsule = t.surface2;
    m_sidebar->update();
    for (CreateCard* card : m_createCards) card->setDark(m_darkTheme);
    if (m_recentBox)
        for (QAbstractButton* button : m_recentBox->findChildren<QAbstractButton*>())
            if (auto* row = dynamic_cast<RecentRow*>(button)) row->setDark(m_darkTheme);
    if (m_assistantBall) m_assistantBall->setDarkTheme(m_darkTheme);
    if (m_aiSettings) m_aiSettings->setDark(m_darkTheme);
    // Keep Fusion controls in sync as well as the token-painted header.
#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    if (m_integratedTitle)
        QGuiApplication::styleHints()->setColorScheme(m_darkTheme ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
#endif
    if (m_captionSpace) m_captionSpace->update();
    applyTitleBar();
    if (m_engine) m_engine->setEditorAppearance(m_darkTheme);
    if (m_assistantAction) m_assistantAction->setIcon(art::assistantIcon(18, m_darkTheme));
    updateTopBar();
}

} // namespace openoffice
