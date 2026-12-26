#include "main_window.h"
#include "main_window_helpers.h"

#include "core/file_io.h"
#include "assistant/local_assistant.h"
#include "assistant/assistant_coordinator.h"
#include "assistant/markdown_html.h"
#include "assistant/model_catalog.h"
#include "engine/office_engine.h"
#include "ui/ai_settings_dialog.h"
#include "ui/assistant_art.h"
#include "ui/assistant_ball.h"
#include "ui/brand_icon.h"
#include "ui/home_widgets.h"
#include "toolbox/tools.h"
#include "ui/theme_tokens.h"

#include <QAbstractButton>
#include <QAction>
#include <QCloseEvent>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QParallelAnimationGroup>
#include <QPixmap>
#include <QPolygonF>
#include <QProcess>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QStyleHints>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QXmlStreamReader>
#include <QtMath>
#include <memory>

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
        connect(m_engine, &OfficeEngine::documentNotStored, this, [this](const QString& reason) {
            showFeedback(reason, true);
            auto* box = new QMessageBox(QMessageBox::Warning, QStringLiteral("没有保存"), reason, QMessageBox::Ok, this);
            box->setObjectName(QStringLiteral("notStoredBox"));
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->open(); // Not exec(): the engine's events keep arriving meanwhile.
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
    connectAssistant();
    connect(m_assistantBall, &AssistantBall::setupRequested, this, [this] { openAiSettings(); });
    connect(m_assistantBall, &AssistantBall::opened, this, [this] {
        if (m_localAi->state() == LocalAiState::Unknown) m_localAi->refresh();
        else m_localAi->warmUp(); // the first answer should not wait for the model to load
        refreshQuickActions();
    });
    connect(m_assistantBall, &AssistantBall::draftSubmitted, this, [this](const QString& id, const QString& text) {
        const TaskSpec* spec = findTask(id);
        if (!spec) return;
        showQuickActionsFor({});
        whenLocalAiReady([this, spec, text] { startTask(*spec, {QString(), text, currentDocumentName()}); });
    });
    connect(m_assistantBall, &AssistantBall::correctionRequested, this, [this](int index) {
        applyCorrection(index, [this, index](bool ok) { m_assistantBall->markCorrection(index, ok); });
    });
    connect(m_assistantBall, &AssistantBall::allCorrectionsRequested, this, [this] {
        if (m_applyingAllCorrections) return;
        m_applyingAllCorrections = true;
        applyRemainingCorrections(0);
    });
    connect(m_assistantBall, &AssistantBall::stopRequested, this, [this] {
        m_localAi->cancel();
        saveConversation();
    });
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
        updateAssistantWorking();
        m_assistantBall->setWaitHint(waitHint());
        m_assistantBall->beginReply(m_localAi->replyName(), true);
    });
    connect(m_localAi, &LocalAssistant::replyDelta, m_assistantBall, &AssistantBall::appendReply);
    connect(m_localAi, &LocalAssistant::replyFinished, this, [this] {
        saveConversation();
    });
    connect(m_localAi, &LocalAssistant::replyFinished, this, [this](const QString& text, bool ok) {
        QList<AssistantBall::ReplyAction> actions;
        QString display = text;
        // B-134-1：本轮已经成功写过文档时，不再在确认语下方展示“插入文档/替换全文”，防止误点清空全文。
        if (ok && (!m_documentOpened || m_openedKind == DocumentKind::Text) && text.size() <= 20000
            && m_localAi->state() == LocalAiState::Ready && !m_localAi->turnWroteDocument()) {
            const auto draft = usableDraft(text);
            if (!draft.isEmpty()) {
                QString material = m_coordinator->groundMaterial();
                if (!m_documentOpened) {
                    QStringList userTexts;
                    for (const auto& message : m_conversation.messages)
                        if (message.role == QStringLiteral("user")) userTexts << message.text;
                    material = userTexts.join(QLatin1Char('\n')) + QLatin1Char('\n') + material;
                }
                display += draftWarning(draft, material);
                if (m_documentOpened) {
                    const auto key = documentKey();
                    actions.append({QStringLiteral("插入文档"), [this, key, draft] { placeDraft(key, draft, false); }});
                    actions.append({QStringLiteral("替换全文"), [this, key, draft] { placeDraft(key, draft, true); }});
                } else {
                    actions.append({QStringLiteral("新建文档并写入"), [this, draft, material] {
                        m_pendingPlaceDraft = draft;
                        m_pendingPlaceMaterial = material;
                        createDocument(DocumentKind::Text);
                        if (!m_pendingRequestId) {
                            m_pendingPlaceDraft.clear();
                            m_pendingPlaceMaterial.clear();
                            m_assistantBall->showCard(QStringLiteral("新建文档并写入"),
                                QStringLiteral("无法新建文字文档，请检查编辑引擎状态。"), {}, false);
                        }
                    }});
                }
            }
        }
        m_assistantBall->endReply(display, ok, actions);
        updateAssistantWorking();
        adviseIfSlow();
    });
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

static QString whyNotOpened(const QString& path)
{
    const QFileInfo file(path);
    if (!file.isFile()) return QStringLiteral("找不到这个文件：") + file.fileName();
    if (!file.isReadable()) return QStringLiteral("没有权限读取这个文件：") + file.fileName();
    const QString suffix = file.suffix().toLower();
    static const QHash<QString, QString> newer{
        {"doc", "docx"}, {"docm", "docx"}, {"odt", "docx"}, {"rtf", "docx"}, {"txt", "docx"},
        {"xls", "xlsx"}, {"xlsm", "xlsx"}, {"ods", "xlsx"}, {"csv", "xlsx"},
        {"ppt", "pptx"}, {"pptm", "pptx"}, {"odp", "pptx"}};
    const QString target = newer.value(suffix);
    return target.isEmpty()
        ? QStringLiteral("不能打开 .%1 文件，可以打开的是 DOCX、XLSX 和 PPTX。").arg(suffix)
        : QStringLiteral("不能直接打开 .%1 文件。请先用工具箱里的“批量格式转换”转成 .%2，再打开转换后的文件。").arg(suffix, target);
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
        showFeedback(whyNotOpened(path), true);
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
        const QString reason = m_engine->loadError();
        showFeedback(reason.isEmpty() ? QStringLiteral("引擎没有提供编辑视图，未进入编辑状态。") : reason, true);
        return false;
    }
    m_editorView = editor;
    m_editorLayout->addWidget(editor, 1);
    return true;
}

void MainWindow::createDocument(DocumentKind kind, bool discardChanges)
{
    if (m_pendingRequestId || m_waitingForSavedState) return;
    const auto capabilities = m_engine ? m_engine->capabilities() : EngineCapabilities{};
    if (!capabilities.available || !m_engine->canCreate(kind)) {
        showFeedback(capabilities.available
            ? QStringLiteral("当前版本暂不支持新建此类文档。")
            : QStringLiteral("ONLYOFFICE 引擎尚未接入，无法创建文档。"), true);
        return;
    }
    if (!discardChanges && !prepareReplacement([this, kind] { createDocument(kind); }, discardChanges)) return;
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

void MainWindow::runAssistantCommand(const AssistantCommand& input, CommandDone done, bool quiet, const QJsonObject& bodyFormat, bool replaceAll)
{
    auto command = input;
    if (command.name == "text.insert") {
        if (replaceAll) command.arguments["position"] = "replaceDocument";
        replaceAll = command.arguments.value("position") == "replaceDocument";
        for (const auto* field : {"font", "fontSize", "lineHeight", "lineSpacingPt", "firstLineIndentChars", "style"}) {
            const QLatin1String key(field);
            if (bodyFormat.contains(key) && !command.arguments.contains(key)) command.arguments[key] = bodyFormat[key];
        }
    }
    const auto finishNow = [this, &command, &done, quiet](const CommandOutcome& outcome) {
        finishAssistantCommand(command, outcome, done, quiet);
    };
    if (m_assistantEditorRequest || m_assistantHostRequest) {
        // Reads made for the AI take a moment; they and whatever meets them
        // wait their turn. Two of the person's own commands still never overlap.
        if (quiet || (m_assistantEditorRequest && m_assistantQuiet)) {
            const bool pending = command.source == CommandSource::Assistant && m_localAi->awaitingTools();
            m_assistantQueue.append([this, command, done, quiet, bodyFormat, replaceAll, pending,
                                     key = documentKey(), chat = m_conversation.id, batch = m_localAi->batchId()] {
                if (command.source == CommandSource::Assistant && (key != documentKey() || chat != m_conversation.id
                    || (pending && (batch != m_localAi->batchId() || !m_localAi->awaitingTools())))) {
                    finishAssistantCommand(command, {false, "cancelled", "文档、会话或操作已变更。", {}}, done, true);
                    return;
                }
                runAssistantCommand(command, done, quiet, bodyFormat, replaceAll);
            });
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
        // B-117-7：首页未打开文档时，若助手发起写入命令（text.insert / cells.set / slide.add），自动新建对应文档后紧接执行，点一次即写入。
        if (command.source == CommandSource::Assistant && !m_pendingRequestId && !m_waitingForSavedState
            && !m_pendingHomeCommand.active
            && (command.name == QStringLiteral("text.insert") || command.name == QStringLiteral("cells.set")
                || command.name == QStringLiteral("slide.add"))) {
            const DocumentKind targetKind = command.name == QStringLiteral("cells.set") ? DocumentKind::Spreadsheet
                : command.name == QStringLiteral("slide.add") ? DocumentKind::Presentation : DocumentKind::Text;
            m_pendingHomeCommand = {true, command, done, quiet, bodyFormat, replaceAll};
            createDocument(targetKind);
            if (!m_pendingRequestId) {
                PendingHomeCommand failed = std::move(m_pendingHomeCommand);
                m_pendingHomeCommand = {};
                finishNow({false, QStringLiteral("create_failed"), QStringLiteral("无法新建文档，请检查编辑引擎状态。"), {}});
                if (failed.command.name == QStringLiteral("text.insert")) {
                    const QString draft = failed.command.arguments.value(QStringLiteral("text")).toString();
                    if (!draft.trimmed().isEmpty()) {
                        m_assistantBall->showCard(QStringLiteral("新建文档并写入"),
                            QStringLiteral("自动新建文档失败，稿件已保留，可稍后重试。"),
                            {{QStringLiteral("新建文档并写入"), [this, draft] {
                                m_pendingPlaceDraft = draft;
                                m_pendingPlaceMaterial = m_coordinator->groundMaterial();
                                createDocument(DocumentKind::Text);
                            }}}, false);
                    }
                }
            }
            return;
        }
        finishNow({false, QStringLiteral("no_document"), QStringLiteral("请先打开或新建文档。"), {}});
        return;
    }
    normalizeFonts(command.arguments);
    const bool applyStyle = command.name == "document.applyStyle";
    if (applyStyle && m_openedKind != DocumentKind::Text)
        return finishNow({false, "wrong_document", "文档风格仅适用于文字文档。", {}});
    if (spec->target == CommandTarget::Editor || applyStyle) {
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
            const auto batch = m_localAi->batchId();
            const QDeadlineTimer deadline(command.source == CommandSource::External ? 120000 : -1);
            const auto decline = [this, command, done, quiet](const QString& reason) {
                finishAssistantCommand(command, {false, "declined", reason, {}}, done, quiet);
            };
            m_assistantAction->setChecked(true);
            updateAssistantVisibility();
            m_assistantBall->showCard(spec->title, (m_localAi->apiCorrections() && command.source == CommandSource::Assistant ? QString("已自动修正 API 写法，请确认执行\n") : QString()) + describeCommand(command), {
                {"确认执行", [this, command, key, conversation, deadline, submit, decline, batch] {
                    if (command.source == CommandSource::Assistant && batch != m_localAi->batchId()) return;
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
        if (command.name == "text.insert") {
            for (const auto* field : {"spaceBefore", "spaceAfter"}) {
                const QLatin1String key(field);
                if (bodyFormat.contains(key)) engineArguments[key] = bodyFormat[key];
            }
            const auto html = insertionHtml(command, bodyFormat);
            if (!html.isEmpty()) engineArguments["html"] = html;
            else if (replaceAll) return finishNow({false, "empty_content", "替换内容为空，未改动文档。", {}});
            engineArguments.remove("style"); // 风格已经转换为 HTML
        }
        submit(engineArguments);
        return;
    }
    const auto flag = [&](const QString& key) {
        const auto v = command.arguments.value(key);
        return v.toBool() || v.toString()=="true";
    };
    if (command.name == "document.open" || command.name == "document.close" || command.name == "document.exportPdf") {
        if (!m_engine || documentBusy()) return finishNow({false,"busy","文档正忙",{}});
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
            return finishNow({false,"cannot_open",whyNotOpened(path),{}});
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
        const bool automated = command.source == CommandSource::External || quiet
            || m_mcpTest;
        const bool discard = command.source == CommandSource::External && flag("discardChanges");
        if (automated && !discard && m_documentOpened && (m_documentModified || (m_engine && m_engine->documentModified())))
            return finishNow({false, "unsaved_changes", "当前文档有未保存的修改，请先保存，或传入 discardChanges: true 放弃修改后再新建。", {}});
        const QString word = command.arguments.value(QStringLiteral("kind")).toString();
        const DocumentKind kind = word == QStringLiteral("spreadsheet") ? DocumentKind::Spreadsheet
            : word == QStringLiteral("presentation") ? DocumentKind::Presentation : DocumentKind::Text;
        if (!m_engine || !m_engine->canCreate(kind)) {
            finishNow({false, QStringLiteral("create_unsupported"), QStringLiteral("这个版本不能新建这类文档。"), {}});
            return;
        }
        const bool homeDraft = !m_documentOpened && kind == DocumentKind::Text
            && command.source == CommandSource::Assistant && m_localAi->awaitingTools();
        const auto request = homeDraft ? m_localAi->lastRequest() : QString();
        startHostCommand(command, EngineOperation::Create, [this, kind, discard] { createDocument(kind, discard); }, std::move(done), quiet);
        if (m_assistantHostRequest && request.contains(QRegularExpression("写|起草|拟定|草拟|撰|生成|编制|做一份")))
            m_pendingDraftAfterCreate = request;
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
    const auto previousFeedback = m_feedbackLabel->text();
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
        previousFeedback == m_feedbackLabel->text() ? QStringLiteral("操作未启动，当前文档没有切换。")
            : QStringLiteral("没有开始：") + m_feedbackLabel->text(), {}}, done, quiet);
}

// The name the document had when the draft was written (the editor's asc_name.info).
static QString draftTitle(const QString& folder)
{
    QFile file(QDir(folder).filePath(QStringLiteral("asc_name.info")));
    if (file.open(QIODevice::ReadOnly)) {
        QXmlStreamReader xml(&file);
        if (xml.readNextStartElement()) {
            const QString name = QFileInfo(xml.attributes().value(QStringLiteral("name")).toString()).fileName();
            if (!name.isEmpty()) return name;
        }
    }
    return QStringLiteral("未命名");
}

void MainWindow::restoreLatestDraft()
{
    if (m_recoveryDrafts.isEmpty() || !m_engine || documentBusy()) return;
    if (m_documentOpened) {
        showFeedback("请先关闭当前文档，再恢复草稿。", true);
        return;
    }
    if (!attachEditorView()) return;
    m_pendingTitle = draftTitle(m_recoveryDrafts.first());
    handleRequestAccepted(m_engine->requestRecovery(beginRequest(EngineOperation::Open), m_recoveryDrafts.first()));
}

void MainWindow::updateRecoveryBanner()
{
    m_recoveryBanner->setVisible(!m_recoveryDrafts.isEmpty());
    if (m_recoveryDrafts.isEmpty()) return;
    const QFileInfo changes(m_recoveryDrafts.first() + QStringLiteral("/changes/changes0.json"));
    m_recoveryLabel->setText(QStringLiteral("检测到 %1 份未保存的异常恢复草稿\n最近一份：%2，修改于 %3")
        .arg(m_recoveryDrafts.size()).arg(draftTitle(m_recoveryDrafts.first()),
                                         changes.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm"))));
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
    QString resumeDraft;
    QString placeAfterCreate;
    QString placeAfterMaterial;
    PendingHomeCommand homeCmd;
    if (operation == EngineOperation::Create) {
        placeAfterCreate.swap(m_pendingPlaceDraft);
        placeAfterMaterial.swap(m_pendingPlaceMaterial);
        if (m_pendingHomeCommand.active) {
            homeCmd = std::move(m_pendingHomeCommand);
            m_pendingHomeCommand = {};
        }
    }
    if (m_assistantHostRequest && requestId == m_assistantHostRequest) {
        if (operation == EngineOperation::Create) resumeDraft.swap(m_pendingDraftAfterCreate);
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
        if (!placeAfterCreate.isEmpty())
            m_assistantBall->showCard(QStringLiteral("新建文档并写入"),
                result.message.isEmpty() ? QStringLiteral("新建文档失败，未能写入成稿。") : result.message, {}, false);
        if (homeCmd.active) {
            const QString errMsg = result.message.isEmpty() ? QStringLiteral("新建文档失败，未能写入内容。") : result.message;
            finishAssistantCommand(homeCmd.command, {false, result.code, errMsg, {}}, homeCmd.done, homeCmd.quiet);
            if (homeCmd.command.name == QStringLiteral("text.insert")) {
                const QString draft = homeCmd.command.arguments.value(QStringLiteral("text")).toString();
                if (!draft.trimmed().isEmpty()) {
                    m_assistantBall->showCard(QStringLiteral("新建文档并写入"), errMsg,
                        {{QStringLiteral("新建文档并写入"), [this, draft] {
                            m_pendingPlaceDraft = draft;
                            m_pendingPlaceMaterial = m_coordinator->groundMaterial();
                            createDocument(DocumentKind::Text);
                        }}}, false);
                }
            }
        }
        resetCloseAfterSave();
        // Nothing was opened: an empty editor page would leave the person nowhere to go.
        if (!m_documentOpened && operation != EngineOperation::Save) m_workspace->setCurrentWidget(m_homePage);
        refreshCapabilities();
        showFeedback(result.message, true);
        return;
    }
    // An open/save completion must identify the actual file, not merely echo a
    // queued destination. This guard does not replace real round-trip testing.
    // A recovered draft has no file yet.
    const bool recovered = operation == EngineOperation::Open && result.code == QStringLiteral("recovered");
    if ((operation != EngineOperation::Create && !recovered && path.isEmpty()) || kind == DocumentKind::Unknown) {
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
    if (recovered) {
        m_untitledTitle = m_pendingTitle;
        if (!m_recoveryDrafts.isEmpty()) m_recoveryDrafts.removeFirst();
        updateRecoveryBanner();
    }
    m_documentOpened = true;
    m_documentModified = m_engine->documentModified();
    updateDocumentTitle();
    refreshCapabilities();
    if (homeCmd.active) {
        // B-117-7：首页直接写入时保留当前对话与活跃工具批次，把会话绑定到新建文档并续执行插入命令。
        m_conversation.documentPath = m_openedPath;
        m_conversation.documentName = currentDocumentName();
        m_localAi->focus().documentKey = documentKey();
        saveConversation();
        m_coordinator->rebindDocument();
        QTimer::singleShot(0, this, [this, pending = std::move(homeCmd)]() mutable {
            if (!m_documentOpened || m_pendingRequestId) {
                finishAssistantCommand(pending.command, {false, QStringLiteral("cancelled"), QStringLiteral("文档状态已变化，未能写入。"), {}},
                                       pending.done, pending.quiet);
                return;
            }
            runAssistantCommand(pending.command, pending.done, pending.quiet, pending.bodyFormat, pending.replaceAll);
        });
    } else {
        followDocumentWithConversation(operation, previousPath);
    }
    if (!resumeDraft.isEmpty() && kind == DocumentKind::Text) {
        // 原会话已结束，等新建回执处理完再在新文档会话发送一次原话；并标记本轮已刚新建，防止模型再次新建空白文档。
        QTimer::singleShot(0, this, [this, resumeDraft, chat = m_conversation.id, key = documentKey()] {
            if (chat != m_conversation.id || key != documentKey() || m_pendingRequestId) return;
            m_assistantBall->addRequest(resumeDraft);
            m_coordinator->askLocalAi(resumeDraft, true);
        });
    } else if (!placeAfterCreate.isEmpty() && kind == DocumentKind::Text) {
        QTimer::singleShot(0, this, [this, placeAfterCreate, placeAfterMaterial, chat = m_conversation.id, key = documentKey()] {
            if (chat != m_conversation.id || key != documentKey() || m_pendingRequestId) return;
            placeDraft(key, placeAfterCreate, false, {}, placeAfterMaterial);
        });
    }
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
            : recovered || result.code.startsWith(QStringLiteral("opened_")) ? result.message // what to mind when saving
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
