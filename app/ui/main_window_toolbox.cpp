// The toolbox, and moving the program to another folder.
#include "main_window.h"
#include "main_window_helpers.h"

#include "assistant/local_assistant.h"
#include "assistant/system_fonts.h"
#include "engine/office_engine.h"
#include "ui/ai_settings_dialog.h"
#include "toolbox/tools.h"
#include "ui/theme_tokens.h"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QStorageInfo>
#include <QTextBrowser>
#include <QTimer>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

namespace openoffice {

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

} // namespace openoffice
