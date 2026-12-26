// What the editor asks the window for: files, export, print, slideshow and links.
#include "main_window.h"
#include "main_window_helpers.h"

#include "assistant/markdown_html.h"
#include "assistant/model_catalog.h"
#include "engine/office_engine.h"
#include "ui/ai_settings_dialog.h"
#include "ui/assistant_art.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QMessageBox>
#include <QPrintDialog>
#include <QPrinter>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QToolBar>
#include <QUrl>

namespace openoffice {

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

} // namespace openoffice
