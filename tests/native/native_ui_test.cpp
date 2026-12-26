#include "ui/single_instance.h"
void toolboxChecks();
#include "engine/onlyoffice_engine_adapter.h"
#include <QThread>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif
#include "engine/onlyoffice_engine_adapter.h"
#include "fake_ollama.h"
#include "ui/assistant_art.h"
#include "ui/ai_settings_dialog.h"
#include "ui/assistant_ball.h"
#include "ui/home_widgets.h"
#include "toolbox/tools.h"
#include <QFrame>
#include <QVBoxLayout>
#include <QSettings>
#include "ui/main_window.h"
#include "ui/mcp_server.h"
#include "ui/relocation.h"
#include "ui/style_profile_dialog.h"

#include "assistant/model_catalog.h"
#include "assistant/style_profile.h"

#include "ui/spring_physics.h"
#include <QCheckBox>
#include <QAction>
#include <QAbstractButton>
#include <QMenu>
#include <QTemporaryFile>
#include <QCloseEvent>
#include <QFileInfo>
#include <QJsonDocument>
#include <QPainter>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPrinter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QSettings>
#include <QStorageInfo>
#include <QUuid>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QWindow>
#include <QtTest>

// Test-only event driver. It exercises UI lifecycle rules, never opens an
// Office document, and is not built into the application or engine adapter.
class ControlledEngine final : public openoffice::OfficeEngine {
public:
    openoffice::EngineCapabilities capabilities() const noexcept override { return currentCapabilities; }
    bool documentModified() const noexcept override { return modified; }
    bool needsCloseHandshake() const noexcept override { return closeHandshake; }
    bool canCreate(openoffice::DocumentKind kind) const noexcept override
    {
        return textOnlyCreation ? currentCapabilities.create && kind == openoffice::DocumentKind::Text
                                : OfficeEngine::canCreate(kind);
    }
    openoffice::EngineResult requestOpen(quint64 id, const QString& path, bool discard) override
    {
        ++openCalls;
        viewExistedBeforeOpen = viewCreated;
        lastId = id;
        lastPath = path;
        lastReplaceDiscard = discard;
        return {acceptRequests, QStringLiteral("test"), QStringLiteral("test request")};
    }
    openoffice::EngineResult requestSave(quint64 id, const QString& path) override
    {
        ++saveCalls;
        lastId = id;
        lastPath = path;
        return {acceptRequests, QStringLiteral("test"), QStringLiteral("test request")};
    }
    openoffice::EngineResult requestCreate(quint64 id, openoffice::DocumentKind kind, const QString& title,
                                           bool discard) override
    {
        ++createCalls;
        lastId = id;
        lastKind = kind;
        lastTitle = title;
        lastReplaceDiscard = discard;
        return {acceptRequests, QStringLiteral("test"), QStringLiteral("test request")};
    }
    void cancelSaveDestination() override { ++cancelDestinationCalls; }
    void setEditorAppearance(bool dark) override { appearance << dark; }
    void setWritingFeel(const openoffice::WritingFeel& feel) override { writingFeels << feel; }
    void askAssistant() { emit assistantRequested(); } // 问 AI on the editor's selection toolbar
    QList<openoffice::WritingFeel> writingFeels;
    bool supportsEditorCommand(const QString& name) const noexcept override { return editorCommands.contains(name); }
    openoffice::EngineResult requestEditorCommand(quint64 id, const QString& name, const QJsonObject& arguments) override
    {
        if (answerReads && (name == QStringLiteral("document.getText") || name == QStringLiteral("selection.getText"))) {
            // Reads the window makes for the AI: answered like the editor would, a moment later.
            ++readCalls;
            const QString text = name == QStringLiteral("document.getText") ? documentText
                : arguments.contains("paragraph") ? paragraphText : selectionText;
            QTimer::singleShot(0, this, [this, id, text] {
                emit editorCommandFinished(id, {true, QStringLiteral("read"), QStringLiteral("read")},
                                           {{QStringLiteral("text"), text}, {QStringLiteral("length"), text.size()}});
            });
            return {true, QStringLiteral("test"), QStringLiteral("test read")};
        }
        if (answerReads && (name == QStringLiteral("sheet.read") || name == QStringLiteral("slides.read"))) {
            ++readCalls;
            const QJsonObject value = name == QStringLiteral("sheet.read") ? sheetValue : slidesValue;
            QTimer::singleShot(0, this, [this, id, name, value] {
                emit editorCommandFinished(id, {true, name == QStringLiteral("sheet.read") ? QStringLiteral("sheet") : QStringLiteral("slides"),
                                                QStringLiteral("read")}, value);
            });
            return {true, QStringLiteral("test"), QStringLiteral("test read")};
        }
        if (answerReads && (name == QStringLiteral("document.outline") || name == QStringLiteral("table.read"))) {
            // The structure reads too: by default a document without tables.
            ++readCalls;
            const QJsonObject value = name == QStringLiteral("document.outline") ? outlineValue : tableValue;
            QTimer::singleShot(0, this, [this, id, name, value] {
                emit editorCommandFinished(id, {true, name == QStringLiteral("table.read") ? QStringLiteral("table") : QStringLiteral("outline"),
                                                QStringLiteral("read")}, value);
            });
            lastReadArguments = arguments;
            return {true, QStringLiteral("test"), QStringLiteral("test read")};
        }
        ++editorCommandCalls;
        lastCommandId = id;
        lastCommandName = name;
        lastCommandArguments = arguments;
        return {acceptRequests, QStringLiteral("test"), QStringLiteral("test command request")};
    }
    void completeCommand(quint64 id, bool ok, const QString& message, const QJsonObject& value = {}, const QString& code = {})
    {
        emit editorCommandFinished(id, {ok, code.isEmpty() ? (ok ? QStringLiteral("done") : QStringLiteral("failed")) : code, message}, value);
    }
    openoffice::EngineResult requestClose(quint64 id, bool discardChanges) override
    {
        ++closeCalls;
        lastId = id;
        lastDiscardChanges = discardChanges;
        return {acceptRequests, QStringLiteral("test"), QStringLiteral("test close request")};
    }
    QWidget* createEditorWidget(QWidget* parent) override
    {
        viewCreated = true;
        view = new QWidget(parent);
        return view;
    }
    openoffice::EngineResult requestRecovery(quint64 id, const QString& path) override
    {
        lastId = id;
        lastPath = path;
        return {true, QStringLiteral("test"), QStringLiteral("test recovery")};
    }
    void finishAs(quint64 id, openoffice::EngineOperation operation, const openoffice::EngineResult& result,
                  const QString& path, openoffice::DocumentKind kind)
    {
        emit operationFinished(id, operation, result, path, kind);
    }
    void loseEditorSave(const QString& reason) { changeModified(true); emit documentNotStored(reason); }
    void complete(quint64 id, openoffice::EngineOperation operation, bool ok, const QString& path,
                  openoffice::DocumentKind kind = openoffice::DocumentKind::Text)
    {
        emit operationFinished(id, operation, {ok, QStringLiteral("test"), ok ? QStringLiteral("test complete") : QStringLiteral("test failed")},
                               path, kind);
    }
    void changeModified(bool value) { modified = value; emit modifiedChanged(value); }
    void changeCapabilities(openoffice::EngineCapabilities value) { currentCapabilities = value; emit capabilitiesChanged(); }
    void askDestination(const QString& suggested) { emit saveDestinationRequested(suggested, openoffice::DocumentKind::Text); }
    // The editor's other requests: files to insert, an export, a print, a slideshow, a link.
    bool supportsEditorAction(openoffice::EditorAction) const noexcept override { return editorActions; }
    bool triggerEditorAction(openoffice::EditorAction action) override
    {
        triggeredActions << action;
        return acceptRequests;
    }
    void answerOpenFiles(const QStringList& paths) override { openFilesAnswers << paths; }
    void answerExportDestination(const QString& path) override { exportAnswers << path; }
    void answerPrint(bool accepted) override { printAnswers << accepted; }
    void stopSlideshow() override { ++stopSlideshowCalls; }
    void askOpenFiles(const QString& filter, bool multiple) { emit openFilesRequested(filter, multiple); }
    void askExport(const QString& suggested, const QString& format) { emit exportDestinationRequested(suggested, format); }
    void finishExport(bool ok, const QString& path, const QString& message)
    {
        emit exportFinished({ok, ok ? QStringLiteral("exported") : QStringLiteral("export_failed"), message}, path);
    }
    void askPrint(QPrinter* printer, int pages, int current, bool systemDialog = false)
    {
        emit printRequested(printer, pages, current, systemDialog);
    }
    void finishPrint(bool ok, const QString& code, const QString& message) { emit printFinished({ok, code, message}); }
    void changeSlideshow(bool active) { emit slideshowChanged(active); }
    void clickLink(const QString& url) { emit linkActivated(url); }
    bool editorActions = true;
    QList<openoffice::EditorAction> triggeredActions;
    QList<QStringList> openFilesAnswers;
    QStringList exportAnswers;
    QList<bool> printAnswers;
    int stopSlideshowCalls = 0;
    openoffice::EngineCapabilities currentCapabilities{true, true, true, true, true, true};
    bool textOnlyCreation = false;
    QStringList editorCommands{"document.applyStyle", "format.selection", QStringLiteral("text.insert"), QStringLiteral("selection.getText"),
                               QStringLiteral("selection.replace"), QStringLiteral("document.getText"),
                               QStringLiteral("document.replaceText"), QStringLiteral("edit.undo"),
                               QStringLiteral("edit.redo"), QStringLiteral("document.outline"),
                               QStringLiteral("table.read"), QStringLiteral("table.setCell"),
                               QStringLiteral("format.cells"), QStringLiteral("format.paragraphs"),
                               "page.setup", "document.headerFooter", "document.insertToc", "document.insertRule",
                               "document.insertBreak", "table.style",
                               QStringLiteral("format.text"), QStringLiteral("selection.select"),
                               QStringLiteral("sheet.read"), QStringLiteral("cells.set"), QStringLiteral("cells.format"),
                               QStringLiteral("cells.sort"), QStringLiteral("cells.filter"), QStringLiteral("cells.clearFilter"),
                               QStringLiteral("cells.removeDuplicates"), QStringLiteral("chart.add"), QStringLiteral("sheet.add"),
                               QStringLiteral("sheet.rename"), QStringLiteral("cells.fit"), QStringLiteral("sheet.printFit"), "sheet.view", "sheet.freeze", "cells.conditionalFormat",
                               QStringLiteral("slides.read"), QStringLiteral("slide.add"), QStringLiteral("slide.setText")};
    int editorCommandCalls = 0;
    bool answerReads = false; // answer document/selection reads automatically, outside editorCommandCalls
    QJsonObject outlineValue{{QStringLiteral("paragraphs"), 1}, {QStringLiteral("tables"), 0}, {QStringLiteral("blocks"), QJsonArray()}};
    QJsonObject tableValue;
    QJsonObject sheetValue;  // what sheet.read answers
    QJsonObject slidesValue; // what slides.read answers
    QJsonObject lastReadArguments;
    QString documentText;
    QString paragraphText;
    QString selectionText;
    int readCalls = 0;
    QList<bool> appearance;
    quint64 lastCommandId = 0;
    QString lastCommandName;
    QJsonObject lastCommandArguments;
    bool lastReplaceDiscard = false;
    int createCalls = 0;
    int cancelDestinationCalls = 0;
    openoffice::DocumentKind lastKind = openoffice::DocumentKind::Unknown;
    QString lastTitle;
    bool acceptRequests = true;
    bool modified = false;
    bool closeHandshake = false;
    bool lastDiscardChanges = false;
    bool viewCreated = false;
    bool viewExistedBeforeOpen = false;
    int openCalls = 0;
    int saveCalls = 0;
    int closeCalls = 0;
    quint64 lastId = 0;
    QString lastPath;
    QPointer<QWidget> view;
};

class NativeUiTest : public QObject
{
    Q_OBJECT
private:
    static QAction* action(openoffice::MainWindow& window, const char* name)
    {
        return window.findChild<QAction*>(QString::fromLatin1(name));
    }

    static void openFixture(openoffice::MainWindow& window, ControlledEngine& engine, const char* file)
    {
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/") + QString::fromLatin1(file));
        action(window, "openDocumentAction")->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath);
        QTRY_VERIFY(window.documentOpened());
    }

    static void answerRelocation(const QString& buttonText)
    {
        QTimer::singleShot(0, [buttonText] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            for (QAbstractButton* button : box->buttons())
                if (button->text() == buttonText) button->click();
        });
    }

    static QString powershell(const QString& script)
    {
        QProcess process;
        process.start(QStringLiteral("powershell.exe"),
                      {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-Command"),
                       QStringLiteral("[Console]::OutputEncoding = [Text.Encoding]::UTF8; ") + script});
        process.waitForFinished(60000);
        return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
    }

    static QString psQuoted(const QString& text)
    {
        QString escaped = QDir::toNativeSeparators(text);
        escaped.replace(QLatin1Char('\''), QStringLiteral("''"));
        return QLatin1Char('\'') + escaped + QLatin1Char('\'');
    }

    // Moves a small fake program folder from a temporary folder into `destinationRoot`
    // with the real helper, and checks the folder, a shortcut and an uninstall entry.
    static void runRelocationHelper(const QString& destinationRoot)
    {
        QTemporaryDir root;
        QTemporaryDir destinationParent(QDir(destinationRoot).filePath(QStringLiteral("relocation-test-XXXXXX")));
        QVERIFY(root.isValid() && destinationParent.isValid());
        const QString source = root.filePath(QStringLiteral("Open Office 程序"));
        QVERIFY(QDir().mkpath(source + QStringLiteral("/models")));
        QVERIFY(QDir().mkpath(source + QStringLiteral("/empty-folder")));
        const auto write = [](const QString& path, const QByteArray& bytes) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
        };
        QVERIFY(write(source + QStringLiteral("/OpenOffice.exe"), QByteArray(4096, 'x')));
        QVERIFY(write(source + QStringLiteral("/models/Qwen3-1.7B-Q8_0.gguf"), QByteArray(1 << 20, 'm')));
        QVERIFY(write(source + QStringLiteral("/unins000.exe"), "u"));
        const QString links = root.filePath(QStringLiteral("links"));
        QVERIFY(QDir().mkpath(links + QStringLiteral("/Open Office")));
        const QString link = links + QStringLiteral("/Open Office/Open Office.lnk");
        const QString key = QStringLiteral("Software\\Open Office Project Tests\\Uninstall-%1")
                                .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
        const QString app = QDir::toNativeSeparators(source);
        powershell(QStringLiteral("$s = (New-Object -ComObject WScript.Shell).CreateShortcut(%1); $s.TargetPath = %2; "
                                  "$s.WorkingDirectory = %3; $s.IconLocation = %4; $s.Save()")
                       .arg(psQuoted(link), psQuoted(app + QStringLiteral("\\OpenOffice.exe")), psQuoted(app),
                            psQuoted(app + QStringLiteral("\\OpenOffice.exe,0"))));
        QVERIFY(QFileInfo::exists(link));
        {
            QSettings entry(QStringLiteral("HKEY_CURRENT_USER\\") + key + QStringLiteral("\\App_is1"), QSettings::NativeFormat);
            entry.setValue(QStringLiteral("Inno Setup: App Path"), app);
            entry.setValue(QStringLiteral("InstallLocation"), app + QLatin1Char('\\'));
            entry.setValue(QStringLiteral("UninstallString"), QLatin1Char('"') + app + QStringLiteral("\\unins000.exe\""));
            entry.setValue(QStringLiteral("DisplayIcon"), app + QStringLiteral("\\OpenOffice.exe"));
            QSettings other(QStringLiteral("HKEY_CURRENT_USER\\") + key + QStringLiteral("\\Other"), QSettings::NativeFormat);
            other.setValue(QStringLiteral("InstallLocation"), QStringLiteral("C:\\Somewhere\\Else"));
        }

        QString error;
        const openoffice::RelocationPlan plan = openoffice::planRelocation(source, destinationParent.path(), &error);
        QVERIFY2(plan.valid(), qPrintable(error));
        QProcess finished; // the "program" has already exited
        finished.start(QStringLiteral("cmd.exe"), {QStringLiteral("/c"), QStringLiteral("exit")});
        QVERIFY(finished.waitForStarted());
        const qint64 pid = finished.processId();
        QVERIFY(finished.waitForFinished());
        openoffice::RelocationOptions options;
        options.shortcutFolders = {links};
        options.uninstallKey = QStringLiteral("HKCU:\\") + key;
        options.launch = false;
        const QString log = root.filePath(QStringLiteral("relocation.log"));
        QStringList command = openoffice::relocationCommand(plan, pid, log, options);
        QProcess helper;
        helper.start(command.takeFirst(), command);
        QVERIFY(helper.waitForFinished(120000));
        QCOMPARE(helper.exitCode(), 0);

        const openoffice::RelocationOutcome outcome = openoffice::readRelocationLog(log);
        QFile logFile(log);
        QVERIFY(logFile.open(QIODevice::ReadOnly));
        const QByteArray logText = logFile.readAll();
        QVERIFY2(outcome.moved && outcome.code == QStringLiteral("moved"), logText.constData());
        QCOMPARE(QDir::fromNativeSeparators(outcome.target), plan.target);
        QVERIFY(openoffice::relocationMessage(outcome).contains(QDir::toNativeSeparators(plan.target)));
        QVERIFY(!QFileInfo::exists(source));
        QCOMPARE(QFileInfo(plan.target + QStringLiteral("/models/Qwen3-1.7B-Q8_0.gguf")).size(), qint64(1 << 20));
        QCOMPARE(QFileInfo(plan.target + QStringLiteral("/OpenOffice.exe")).size(), qint64(4096));
        QVERIFY(QFileInfo(plan.target + QStringLiteral("/empty-folder")).isDir());
        const QString moved = QDir::toNativeSeparators(plan.target);
        QCOMPARE(powershell(QStringLiteral("$s = (New-Object -ComObject WScript.Shell).CreateShortcut(%1); "
                                           "$s.TargetPath + '|' + $s.WorkingDirectory + '|' + $s.IconLocation").arg(psQuoted(link))),
                 moved + QStringLiteral("\\OpenOffice.exe|") + moved + QLatin1Char('|') + moved + QStringLiteral("\\OpenOffice.exe,0"));
        {
            QSettings entry(QStringLiteral("HKEY_CURRENT_USER\\") + key + QStringLiteral("\\App_is1"), QSettings::NativeFormat);
            QCOMPARE(entry.value(QStringLiteral("Inno Setup: App Path")).toString(), moved);
            QCOMPARE(entry.value(QStringLiteral("InstallLocation")).toString(), moved + QLatin1Char('\\'));
            QCOMPARE(entry.value(QStringLiteral("UninstallString")).toString(),
                     QLatin1Char('"') + moved + QStringLiteral("\\unins000.exe\""));
            QCOMPARE(entry.value(QStringLiteral("DisplayIcon")).toString(), moved + QStringLiteral("\\OpenOffice.exe"));
            QSettings other(QStringLiteral("HKEY_CURRENT_USER\\") + key + QStringLiteral("\\Other"), QSettings::NativeFormat);
            QCOMPARE(other.value(QStringLiteral("InstallLocation")).toString(), QStringLiteral("C:\\Somewhere\\Else"));
        }
        QSettings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Open Office Project Tests"), QSettings::NativeFormat).remove(QString());
    }

    static void answerClosePrompt(QMessageBox::StandardButton choice)
    {
        QTimer::singleShot(0, [choice] {
            auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (dialog && dialog->button(choice)) dialog->button(choice)->click();
        });
    }

private slots:
    void stage7ShortcutHelp()
    {
        ControlledEngine engine;openoffice::MainWindow window(&engine);
        auto* action=window.findChild<QAction*>("shortcutHelpAction");QVERIFY(action);QCOMPARE(action->shortcut(),QKeySequence(Qt::Key_F1));
        bool shown=false;
        QTimer::singleShot(0,&window,[&]{auto* d=window.findChild<QDialog*>("shortcutHelpDialog");shown=d&&d->isVisible();if(d)d->accept();});
        action->trigger();QVERIFY(shown);
        auto* save=window.findChild<QAction*>("saveAsDocumentAction");QVERIFY(save);QVERIFY(save->shortcuts().contains(QKeySequence(Qt::Key_F12)));
        QFile file(":/ribbon_launchers.js");QVERIFY(file.open(QIODevice::ReadOnly));const auto js=file.readAll();
        for(auto key:{"e.code === 'KeyD'","paragraph(true)","toggleEye()","toggleSpotlight()","简繁互转","pointer-events:none"})QVERIFY(js.contains(key));
    }

    void toolbox() { toolboxChecks(); }
    void ribbonLaunchersHaveNativeAnchorsAndFineBottomCornerControls()
    {
        QFile file(QStringLiteral(":/ribbon_launchers.js"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        QVERIFY(!bytes.contains('\0'));
        const QString source = QString::fromUtf8(bytes);
        QCOMPARE(source.toUtf8(), bytes);
        for (const auto* fragment : {"viewBox=\"0 0 10 10\"", "stroke-width=\"1.05\"",
                 "right:1px; bottom:1px", "width:14px; height:14px", "padding-bottom:18px",
                 "bar.classList.contains('folded')", "layout.doLayout()", "const expandedHeight = bar.offsetHeight",
                 "var(--toolbar-height-controls,66px) + 18px", "sizeObserver.observe(bar)",
                 "window.dispatchEvent(new Event('resize'))", "__openOfficeDocked", "e.defaultPrevented",
                 "toolbar.onCustomNumberFormat()", "id-cell-settings", "right.onRightMenuOpen(Number(cell))",
                 "holder.advancedParagraphClick", "app.Views.ParagraphSettingsAdvanced",
                 "holder.onShapeAdvanced()", "Asc.c_oAscTypeSelectElement.Shape", "toolbar.onSlideSize(null, {value: 'advanced'})",
                 "toolbar.onPreview(0, false, false)", "toolbar.onPreview(toolbar.api.getCurrentPage(), false, true)",
                 "toolbar.onPageMarginsSelect(null, {value: 'advanced'})", "toolbar.onReplace()",
                 "left.onShortcut('search')", "e.key !== 'F5'", "e.code === 'Equal'",
                 "slot-btn-formula", "slot-btn-condformat", "slot-btn-table-tpl", "slot-btn-cell-ins",
                 "slot-btn-cell-del", "slot-btn-cell-format", "slot-btn-clear", "slot-btn-select-all",
                 "slot-btn-clearstyle", "slot-btn-arrange-shape", "slot-field-styles"}) {
            QVERIFY2(source.contains(QString::fromUtf8(fragment)), fragment);
        }
        QVERIFY(source.contains(QStringLiteral("tab.textContent = '页面布局'")));
        QVERIFY(source.contains(QStringLiteral("tab.textContent = '审阅'")));
        QVERIFY(!source.contains(QStringLiteral("setAttribute('data-tab'")));
        QVERIFY(!source.contains(QStringLiteral("stroke-width=\"1.5\"")));
        QVERIFY(!source.contains(QStringLiteral("e.code === 'Digit1'")));
        // Exercise the same UTF-16-to-ASCII transport used by the CEF adapter.
        QString ascii;
        for (const QChar unit : source) {
            if (unit.unicode() < 128) ascii += unit;
            else ascii += QStringLiteral("\\u%1").arg(static_cast<ushort>(unit.unicode()), 4, 16, QLatin1Char('0'));
        }
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto script = directory.filePath(QStringLiteral("ribbon.js"));
        QFile transported(script);
        QVERIFY(transported.open(QIODevice::WriteOnly));
        transported.write(ascii.toUtf8());
        transported.close();
        QProcess node;
        node.start(QStringLiteral("node"), {QStringLiteral("--check"), script});
        QVERIFY2(node.waitForStarted(), qPrintable(node.errorString()));
        QVERIFY(node.waitForFinished(10000));
        QCOMPARE(node.exitStatus(), QProcess::NormalExit);
        QVERIFY2(node.exitCode() == 0, node.readAllStandardError().constData());
    }

    void initTestCase()
    {
        // Deterministic panel: no spring or fade animations under test.
        qputenv("OPEN_OFFICE_REDUCED_MOTION", "1");
        // No real local AI under test: nothing listens at this address. The
        // assistant tests below drive the Ollama path; one test switches to the built-in engine.
        qputenv("OPEN_OFFICE_OLLAMA_URL", closedOllamaUrl());
        qputenv("OPEN_OFFICE_AI_BACKEND", "ollama");
        // Settings go to a file of the tests' own, never the person's.
        QVERIFY(m_settings.isValid());
        qputenv("OPEN_OFFICE_SETTINGS_FILE", QFile::encodeName(m_settings.filePath(QStringLiteral("settings.ini"))));
    }

    void wordStatsExact()
    {
        using namespace openoffice::tools;
        const auto stats = analyzeDocxText({"中文 Hello World 123！", "", "甲\u00a0B2", " "});
        QCOMPARE(stats.cjkChars, 3);
        QCOMPARE(stats.latinWords, 3);
        QCOMPARE(stats.digits, 4);
        QCOMPARE(stats.punctuation, 1);
        QCOMPARE(stats.charsWithSpaces, 24);
        QCOMPARE(stats.charsNoSpaces, 19);
        QCOMPARE(stats.paragraphs, 4);
        QCOMPARE(stats.nonEmptyParagraphs, 2);
        QCOMPARE(stats.estPages, 1);
        QCOMPARE(analyzeDocxText({}).estPages, 0);
        QCOMPARE(analyzeDocxText({QString(801, QChar(u'字'))}).estPages, 2);
        const auto file = wordStatsFromFile(QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx"));
        QVERIFY(file.nonEmptyParagraphs > 0);
        QVERIFY(file.charsNoSpaces > 0);
    }

    void recentSearchAndPin()
    {
        using namespace openoffice;
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto first = folder.filePath("Monthly.docx");
        const auto second = folder.filePath("Budget.xlsx");
        QVERIFY(QFile::copy(QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx"), first));
        QVERIFY(QFile::copy(QStringLiteral(PROJECT_FIXTURES_DIR "/values-formula.xlsx"), second));
        rememberDocument(first);
        rememberDocument(second);
        QCOMPARE(recentDocuments().first().path, QDir::toNativeSeparators(second));
        ControlledEngine engine;
        MainWindow window(&engine);
        window.show();
        QVERIFY(window.findChild<QPushButton*>("homeTemplatesButton")->isVisible());
        QVERIFY(window.findChild<QPushButton*>("homeToolboxButton")->isVisible());
        auto* search = window.findChild<QLineEdit*>("recentSearchEdit");
        QVERIFY(search && search->isVisible() && search->isClearButtonEnabled());
        auto* rows = window.findChild<QFrame*>("recentCard")->layout();
        auto rowAt = [&](int index) { return dynamic_cast<RecentRow*>(rows->itemAt(index)->widget()); };
        QCOMPARE(rows->count(), 2);
        rowAt(1)->pinButton()->click();
        QVERIFY(isPinnedDocument(first));
        QCOMPARE(rowAt(0)->path(), QDir::toNativeSeparators(first));
        QCOMPARE(rowAt(0)->pinButton()->toolTip(), QString("取消置顶"));
        search->setText("bUdGeT");
        QCOMPARE(rows->count(), 1);
        QCOMPARE(rowAt(0)->path(), QDir::toNativeSeparators(second));
        search->setText(folder.path().toUpper());
        QCOMPARE(rows->count(), 2);
        search->setText("missing");
        QVERIFY(!rowAt(0));
        QCOMPARE(rows->itemAt(0)->widget()->findChild<QLabel*>("emptyTitle")->text(), QString("没有匹配“missing”的文档"));
        search->clear();
        rowAt(0)->pinButton()->click();
        QVERIFY(!isPinnedDocument(first));
        QVERIFY(QFile::remove(first));
        QCOMPARE(recentDocuments().size(), 1);
        forgetDocument(first);
        forgetDocument(second);
    }

    void recoveryVisibleOnlyWhenEnabled()
    {
        QTemporaryDir profile;
        const QString root = profile.filePath("data/recover/doc/");
        QVERIFY(QDir().mkpath(root + "changes"));
        for (const auto& file : {"Editor.bin", "asc_name.info", "changes/changes0.json"}) {
            QFile marker(root + file);
            QVERIFY(marker.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        }
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        window.show();
        auto* banner = window.findChild<QFrame*>("recoveryBanner");
        QVERIFY(banner && !banner->isVisible());
        const auto oldShow = qgetenv("OPEN_OFFICE_TEST_SHOW_RECOVERY");
        const auto oldOff = qgetenv("OPEN_OFFICE_DISABLE_RECOVERY");
        auto restore = qScopeGuard([&] {
            if (oldShow.isNull()) qunsetenv("OPEN_OFFICE_TEST_SHOW_RECOVERY");
            else qputenv("OPEN_OFFICE_TEST_SHOW_RECOVERY", oldShow);
            if (oldOff.isNull()) qunsetenv("OPEN_OFFICE_DISABLE_RECOVERY");
            else qputenv("OPEN_OFFICE_DISABLE_RECOVERY", oldOff);
        });
        qunsetenv("OPEN_OFFICE_DISABLE_RECOVERY");
        qunsetenv("OPEN_OFFICE_TEST_SHOW_RECOVERY");
        window.configureMcp(profile.path(), -1, true);
        QVERIFY(!banner->isVisible());
        qputenv("OPEN_OFFICE_TEST_SHOW_RECOVERY", "1");
        window.configureMcp(profile.path(), -1, true);
        QVERIFY(banner->isVisible());
        QVERIFY(banner->findChild<QLabel*>("recoveryLabel")->text().contains("检测到 1 份未保存的异常恢复草稿"));
        QVERIFY(banner->findChild<QPushButton*>("recoveryRestoreButton")->isVisible());
        banner->findChild<QPushButton*>("recoveryDismissButton")->click();
        QVERIFY(!banner->isVisible());
        qputenv("OPEN_OFFICE_DISABLE_RECOVERY", "1");
        window.configureMcp(profile.path(), -1, true);
        QVERIFY(!banner->isVisible());
    }

    // B-141-2：恢复草稿后，文档没有路径、仍算未保存，名称沿用原来的，横幅里少一份。
    void restoredDraftIsAnUnsavedDocument()
    {
        QTemporaryDir profile;
        for (const char* name : {"first", "second"}) {
            const QString root = profile.filePath(QStringLiteral("data/recover/") + QLatin1String(name));
            QVERIFY(QDir().mkpath(root + "/changes"));
            for (const auto& file : {"/Editor.bin", "/asc_name.info", "/changes/changes0.json"}) {
                QFile marker(root + file);
                QVERIFY(marker.open(QIODevice::WriteOnly | QIODevice::NewOnly));
                if (qstrcmp(file, "/asc_name.info") == 0)
                    marker.write("<?xml version=\"1.0\" encoding=\"utf-8\"?><info type=\"65\" name=\"季度报告.docx\" />");
            }
        }
        ControlledEngine engine;
        engine.currentCapabilities = {true, true, false, false, true, false};
        openoffice::MainWindow window(&engine);
        window.show();
        qputenv("OPEN_OFFICE_TEST_SHOW_RECOVERY", "1");
        const auto reset = qScopeGuard([] { qunsetenv("OPEN_OFFICE_TEST_SHOW_RECOVERY"); });
        window.configureMcp(profile.path(), -1, true);
        auto* label = window.findChild<QLabel*>("recoveryLabel");
        QVERIFY2(label->text().contains("检测到 2 份") && label->text().contains("季度报告.docx"), qPrintable(label->text()));
        window.findChild<QPushButton*>("recoveryRestoreButton")->click();
        QVERIFY(engine.lastPath.contains("data/recover/"));
        engine.modified = true;
        engine.currentCapabilities = {true, true, true, true, true, true};
        engine.finishAs(engine.lastId, openoffice::EngineOperation::Open, {true, "recovered", "已恢复未保存的内容"}, {},
                        openoffice::DocumentKind::Text);
        QTRY_VERIFY(window.findChild<QLabel*>("editorDocumentTitleLabel")->text().startsWith("季度报告.docx"));
        QVERIFY(window.findChild<QLabel*>("editorDocumentTitleLabel")->text().contains("未保存"));
        QVERIFY(label->text().contains("检测到 1 份"));
        int asked = 0;
        window.setSaveDestinationChooser([&](const QString& suggested, openoffice::DocumentKind) {
            ++asked;
            return suggested == "季度报告.docx" ? profile.filePath("季度报告.docx") : QString();
        });
        window.findChild<QAction*>("saveDocumentAction")->trigger();
        QCOMPARE(asked, 1); // no file yet: the first save asks for one
        QCOMPARE(engine.saveCalls, 1);
        // 编辑器内的保存没写进文件：重新算未保存，并弹窗说明原因（B-141-1）。
        engine.complete(engine.lastId, openoffice::EngineOperation::Save, true, profile.filePath("季度报告.docx"));
        engine.loseEditorSave("没有保存：这个文件正被其他程序使用。");
        QTRY_VERIFY(window.findChild<QMessageBox*>("notStoredBox"));
        QVERIFY(window.findChild<QMessageBox*>("notStoredBox")->text().contains("正被其他程序使用"));
        QVERIFY(window.findChild<QLabel*>("editorDocumentTitleLabel")->text().contains("未保存"));
        window.findChild<QMessageBox*>("notStoredBox")->close();
    }

    // B-141-3：第一份文档打不开时回到首页，还能接着打开别的。
    void failedFirstOpenReturnsHome()
    {
        QTemporaryDir folder;
        const QString path = folder.filePath("a.docx");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("x");
        file.close();
        ControlledEngine engine;
        engine.currentCapabilities = {true, true, false, false, true, false};
        openoffice::MainWindow window(&engine);
        window.show();
        auto* pages = window.findChild<QStackedWidget*>("workspaceStack");
        QVERIFY(pages);
        QWidget* home = pages->currentWidget();
        window.selectDocument(path);
        auto* open = window.findChild<QAction*>("openDocumentAction");
        open->trigger();
        QVERIFY(pages->currentWidget() != home);
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, false, {});
        QTRY_COMPARE(pages->currentWidget(), home);
        QVERIFY(open->isEnabled());
        open->trigger();
        QCOMPARE(engine.openCalls, 2);
        engine.finishAs(engine.lastId, openoffice::EngineOperation::Open, {true, "opened_in_use", "请另存为"}, path,
                        openoffice::DocumentKind::Text);
        QTRY_VERIFY(window.findChild<QLabel*>("editorDocumentTitleLabel")->text().startsWith("a.docx"));
        QVERIFY(pages->currentWidget() != home);
        QCOMPARE(window.findChild<QLabel*>("activityStatusLabel")->text(), QStringLiteral("请另存为"));
        // 不支持的格式要说清楚怎么办。
        const QString old = folder.filePath("旧.doc");
        QVERIFY(QFile::copy(path, old));
        window.selectDocument(old);
        const QString said = window.findChild<QLabel*>("activityStatusLabel")->text();
        QVERIFY2(said.contains(QStringLiteral("批量格式转换")) && said.contains(".docx"), qPrintable(said));
    }

    void singleInstanceForwardsAbsoluteUnicodePath()
    {
        using openoffice::SingleInstance;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto channel = SingleInstance::channel(dir.path());
        SingleInstance server;
        QCOMPARE(server.start(channel, {}), SingleInstance::Primary);
        QSignalSpy requests(&server, &SingleInstance::requested);
        const auto path = dir.filePath(QStringLiteral("中文 路径.docx"));
        auto result = SingleInstance::Failed;
        std::unique_ptr<QThread> client(QThread::create([&] {
            SingleInstance second;
            result = second.start(channel, path);
        }));
        client->start();
        QTRY_VERIFY_WITH_TIMEOUT(client->isFinished(), 8000);
        QVERIFY(client->wait());
        QCOMPARE(result, SingleInstance::Forwarded);
        QCOMPARE(requests.count(), 1);
        QCOMPARE(requests.first().first().toString(), path);
    }

    void singleInstanceIsolatesInstallationsAndAutomation()
    {
        using openoffice::SingleInstance;
        QTemporaryDir first, second;
        QVERIFY(first.isValid() && second.isValid());
        QVERIFY(SingleInstance::channel(first.path()) != SingleInstance::channel(second.path()));
        QCOMPARE(SingleInstance::channel(first.path()), SingleInstance::channel(first.filePath(".")));
        QVERIFY(SingleInstance::eligible({}));
        QVERIFY(SingleInstance::eligible({"open"}));
        for (const auto* option : {"engine-profile", "smoke-report", "background-window", "mcp-port", "exit-after-ms"})
            QVERIFY(!SingleInstance::eligible({"open", QString::fromLatin1(option)}));
    }

#ifdef OPEN_OFFICE_WITH_ONLYOFFICE
    void homeAndFailedPreflightNeverLoadNativeEngine()
    {
        openoffice::OnlyOfficeEngineAdapter engine;
        openoffice::MainWindow window(&engine);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QCOMPARE(engine.initializeNative(dir.path(), dir.filePath("profile"), 0, nullptr).code,
                 QStringLiteral("runtime_location_mismatch"));
        QVERIFY(!engine.capabilities().available);
        QVERIFY(!engine.needsCloseHandshake());
        for (const auto* name : {L"openoffice_native_engine.dll", L"ascdocumentscore.dll",
                                 L"openoffice_qt6_documentscore.dll", L"libcef.dll"})
            QVERIFY(!GetModuleHandleW(name));
    }
#endif

    void homeWaitsForCloseAndAllowsReopening()
    {
        ControlledEngine engine;
        engine.closeHandshake = true;
        openoffice::MainWindow window(&engine);
        window.show();
        openFixture(window, engine, "text-table.docx");
        QTRY_VERIFY(window.documentOpened());
        engine.changeModified(true);
        QTRY_VERIFY(window.isWindowModified());
        answerClosePrompt(QMessageBox::Cancel);
        action(window, "homeAction")->trigger();
        QCOMPARE(engine.closeCalls, 0);
        answerClosePrompt(QMessageBox::Discard);
        action(window, "homeAction")->trigger();
        QCOMPARE(engine.closeCalls, 1);
        QVERIFY(engine.lastDiscardChanges);
        QVERIFY(window.documentOpened() && engine.view);
        QVERIFY(window.windowTitle().contains(QStringLiteral("text-table.docx")));
        engine.changeModified(false);
        engine.complete(engine.lastId, openoffice::EngineOperation::Close, true, {});
        QTRY_VERIFY(!window.documentOpened() && !engine.view);
        QVERIFY(window.isVisible());
        QVERIFY(!action(window, "saveDocumentAction")->isEnabled());
        openFixture(window, engine, "text-table.docx");
        QTRY_VERIFY(window.documentOpened() && engine.view);
    }

    void windowAndTitleBarUseFluentSheetAtEverySize()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        auto* button = window.findChild<QToolButton*>(QStringLiteral("brandButton"));
        QVERIFY(button);
        QCOMPARE(button->iconSize(), QSize(20, 20));
        for (const QIcon& icon : {window.windowIcon(), button->icon()}) {
            QVERIFY(!icon.isNull());
            for (int size : {32, 64, 128, 256}) {
                const QSize pixels(size, size);
                QVERIFY(icon.availableSizes().contains(pixels));
                const QImage actual = icon.pixmap(pixels, 1.0).toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
                const QImage master(QStringLiteral(":/brand/openoffice-brand-%1.png").arg(size));
                QCOMPARE(actual.size(), pixels);
                QCOMPARE(actual, master.convertToFormat(QImage::Format_ARGB32_Premultiplied));
            }
            const QImage mark = icon.pixmap(button->iconSize(), 1.0).toImage();
            int royalBlue = 0;
            for (int y = 0; y < mark.height(); ++y) {
                for (int x = 0; x < mark.width(); ++x) {
                    const QColor pixel = mark.pixelColor(x, y);
                    if (pixel.alpha() > 240 && pixel.blue() > 100 && pixel.blue() > pixel.green() + 50
                        && pixel.green() > pixel.red()) ++royalBlue;
                }
            }
            QVERIFY(royalBlue > 10);
        }
    }

    void theModelListSwitchesAndAsksOnceBeforeCloud()
    {
        openoffice::aiSettings().clear();
        QTemporaryDir folder;
        QFile model(folder.filePath(QStringLiteral("OpenOffice-Qwen3-4B-Q4_K_M.gguf")));
        QVERIFY(model.open(QIODevice::WriteOnly));
        model.close();
        ScopedEnvironment backend("OPEN_OFFICE_AI_BACKEND", QByteArray()); // the model list decides
        ScopedEnvironment engineUrl("OPEN_OFFICE_AI_ENGINE_URL", closedOllamaUrl()); // an engine is "there", never started
        ScopedEnvironment directory("OPEN_OFFICE_MODEL_DIR", QFile::encodeName(folder.path()));
        FakeOllama cloud; // an OpenAI-compatible service
        cloud.chats = {FakeOllama::sse({QStringLiteral("云端的回答")})};
        QString error;
        QVERIFY(openoffice::saveCloudProvider({QStringLiteral("fake"), QStringLiteral("Fake Cloud"), QString::fromLatin1(cloud.url() + "/v1"),
                                               {QStringLiteral("fake-model")}}, QStringLiteral("test-key"), &error));
        ControlledEngine engine;
        engine.answerReads = true;
        engine.documentText = QStringLiteral("正文。");
        engine.outlineValue = {{QStringLiteral("tables"), 0}, {QStringLiteral("paragraphs"), 1}};
        openoffice::MainWindow window(&engine);
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        openFixture(window, engine, "text-table.docx");
        const auto button = [panel](const QString& text) -> QPushButton* {
            QPushButton* found = nullptr;
            for (QPushButton* candidate : panel->findChildren<QPushButton*>())
                if (candidate->text() == text && candidate->isEnabled()) found = candidate;
            return found;
        };
        panel->expand();
        QTRY_VERIFY(panel->modelButtonText().startsWith("专精"));
        // The list: grouped, the model in use ticked, a way to manage models.
        QWidget* menu = panel->showModelMenu();
        QVERIFY(menu && menu->isVisible());
        const QStringList lines = panel->modelMenuLines();
        QVERIFY2(lines.contains(QStringLiteral("本机模型")) && lines.contains(QStringLiteral("云端模型")), qPrintable(lines.join(QLatin1Char('|'))));
        // In the ball's own style, not the system menu: no QMenu, rounded card, the current model marked.
        QVERIFY(!qobject_cast<QMenu*>(menu));
        QVERIFY(menu->findChild<QFrame*>(QStringLiteral("modelCard")));
        QVERIFY(std::any_of(lines.begin(), lines.end(), [](const QString& line) { return line.startsWith(QStringLiteral("Open Office 专精 4B")) && line.endsWith(QStringLiteral(" ✓")); }));
        QVERIFY(std::any_of(lines.begin(), lines.end(), [](const QString& line) { return line.startsWith(QStringLiteral("fake-model")); }));
        auto* manage = menu->findChild<QPushButton*>("modelManage");
        QVERIFY(manage && manage->isVisible() && manage->text().contains("本地 AI") && manage->text().contains("模型管理"));
        QVERIFY(!lines.contains(QStringLiteral("Ollama 模型"))); // the Ollama option is off
        menu->close();

        // A cloud service is asked about once, saying what goes where.
        panel->chooseModel(QStringLiteral("cloud:fake/fake-model"));
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("Fake Cloud")) && panel->lastMessageText().contains(QStringLiteral("发给")));
        QVERIFY(!window.localAssistant()->cloud()); // nothing switched before the person agrees
        button(QStringLiteral("切换"))->click();
        QTRY_VERIFY(window.localAssistant()->cloud());
        QTRY_VERIFY(panel->modelButtonText().startsWith("fake"));
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("云端")));
        // It answers from the service.
        QTRY_VERIFY(!panel->working());
        panel->submitText(QStringLiteral("你好"));
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("云端的回答")));
        QCOMPARE(cloud.requestHeaders.last().value("authorization"), QByteArray("Bearer test-key"));
        QTRY_VERIFY(!panel->working());
        // Back to the local model, and to the cloud again: no second question.
        panel->chooseModel(QStringLiteral("builtin:qwen3-4b"));
        QTRY_VERIFY(window.localAssistant()->builtin());
        panel->chooseModel(QStringLiteral("cloud:fake/fake-model"));
        QTRY_VERIFY(window.localAssistant()->cloud());
        openoffice::aiSettings().clear();
    }

    void cloudServicesAreAddedInTheSettings()
    {
        openoffice::aiSettings().clear();
        FakeOllama cloud;
        cloud.replies.insert(QStringLiteral("/v1/models"), R"({"data":[{"id":"fake-model"},{"id":"fake-large"}]})");
        openoffice::CloudProviderDialog dialog({}, nullptr);
        dialog.fill(QStringLiteral("Fake Cloud"), QStringLiteral("http://api.example.com/v1"), QStringLiteral("k"), QStringLiteral("m"));
        QVERIFY(!dialog.save());
        QVERIFY(dialog.statusText().contains(QStringLiteral("https")));
        dialog.fill(QStringLiteral("Fake Cloud"), QString::fromLatin1(cloud.url() + "/v1"), QStringLiteral("test-key"), QString());
        QVERIFY(!dialog.save());
        QVERIFY(dialog.statusText().contains(QStringLiteral("模型")));
        dialog.fetchModels();
        QTRY_VERIFY(dialog.modelsText().contains(QStringLiteral("fake-large")));
        QCOMPARE(cloud.requests.last().first, QStringLiteral("/v1/models"));
        QCOMPARE(cloud.requestHeaders.last().value("authorization"), QByteArray("Bearer test-key"));
        QVERIFY(dialog.save());
        QCOMPARE(openoffice::cloudProviders().size(), 1);
        QCOMPARE(openoffice::cloudProviders().first().models.size(), 2);
        QCOMPARE(openoffice::cloudApiKey(dialog.provider().id), QStringLiteral("test-key"));
        // The settings page lists it, never the key itself.
        ScopedEnvironment backend("OPEN_OFFICE_AI_BACKEND", "builtin");
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        auto* settings = window.openAiSettings();
        const QStringList rows = settings->cloudRowTexts();
        QCOMPARE(rows.size(), 1);
        QVERIFY(rows.first().contains(QStringLiteral("Fake Cloud")) && rows.first().contains(QStringLiteral("已加密保存")));
        QVERIFY(!rows.first().contains(QStringLiteral("test-key")));
        settings->close();
        openoffice::aiSettings().clear();
    }

    void badCommandsNeverReachThePersonAndChangesAreDescribed()
    {
        // The user's screenshot: "设置单元格格式" with no format, which failed only after "执行".
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                        {QStringLiteral("completion"), QStringLiteral("tools")})});
        fake.chats = {FakeOllama::chat({}, QStringLiteral("format_cells"), {{QStringLiteral("table"), 1}}),
                      FakeOllama::chat({}, QStringLiteral("format_paragraphs"),
                                       {{QStringLiteral("paragraphs"), QStringLiteral("1")}, {QStringLiteral("bold"), true}}),
                      FakeOllama::chat({QStringLiteral("好的，不改了。")})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.documentText = QStringLiteral("标题\n正文。");
        engine.outlineValue = {{QStringLiteral("tables"), 0}, {QStringLiteral("paragraphs"), 2}};
        openoffice::MainWindow window(&engine);
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        openFixture(window, engine, "text-table.docx");
        const auto buttons = [panel](const QString& text) {
            int count = 0;
            for (QPushButton* candidate : panel->findChildren<QPushButton*>())
                if (candidate->text() == text && candidate->isVisible()) ++count;
            return count;
        };
        panel->expand();
        panel->submitText(QStringLiteral("处理一下这个文档"));
        // The bad command went back to the model; the person sees only the good one, described.
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("第 1 段：加粗")));
        QTRY_COMPARE(buttons(QStringLiteral("执行")), 1);
        QVERIFY(QString::fromUtf8(QJsonDocument(fake.chatRequests().at(1)).toJson()).contains(QStringLiteral("请指定要调整的格式")));
        QCOMPARE(engine.editorCommandCalls, 0);
    }

    void vagueStyleRequestsGetDefaultsWithoutAModel()
    {
        // No local AI at all (nothing listens): the program's own style still works.
        ControlledEngine engine;
        engine.answerReads = true;
        const auto block = [](int number, const QString& text) {
            return QJsonObject{{QStringLiteral("id"), QStringLiteral("P%1").arg(number)}, {QStringLiteral("text"), text}};
        };
        engine.outlineValue = {{QStringLiteral("tables"), 0}, {QStringLiteral("paragraphs"), 4},
                               {QStringLiteral("blocks"), QJsonArray{block(1, QStringLiteral("周例会安排")), block(2, QStringLiteral("一、时间")),
                                                                     block(3, QStringLiteral("每周一上午九点。")), block(4, QStringLiteral("行政部"))}}};
        openoffice::MainWindow window(&engine);
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        openFixture(window, engine, "text-table.docx");
        panel->expand();
        panel->submitText(QStringLiteral("帮我优化一下样式"));
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("保留正文字体")));
        QVERIFY(window.localAssistant()->state() != openoffice::LocalAiState::Thinking); // no model was asked
    }

    void unavailableEngineDisablesOfficeActions()
    {
        openoffice::OnlyOfficeEngineAdapter engine;
        openoffice::MainWindow window(&engine);
        for (const char* name : {"openDocumentAction", "saveDocumentAction", "saveAsDocumentAction", "createTextAction",
                                 "createSpreadsheetAction", "createPresentationAction", "editorPageAction"}) {
            const auto* action = window.findChild<QAction*>(QString::fromLatin1(name));
            QVERIFY2(action, name);
            QVERIFY2(!action->isEnabled(), name);
        }
        const auto* choose = window.findChild<QAction*>(QStringLiteral("selectFileAction"));
        QVERIFY(choose && choose->isEnabled());
        QCOMPARE(window.findChild<QLabel*>(QStringLiteral("statusPrototypeLabel"))->text(), QStringLiteral("准备中"));
        QVERIFY(window.findChild<QLabel*>(QStringLiteral("attributionStatusLabel"))->text().contains(QStringLiteral("未包含上游引擎")));
    }

    void availableEngineShowsConnectedAttribution()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        const auto* attribution = window.findChild<QLabel*>(QStringLiteral("attributionStatusLabel"));
        QCOMPARE(window.findChild<QLabel*>(QStringLiteral("statusPrototypeLabel"))->text(), QStringLiteral("就绪"));
        QVERIFY(attribution->text().contains(QStringLiteral("Ascensio System SIA")));
        QVERIFY(!attribution->text().contains(QStringLiteral("未包含")));
        engine.changeCapabilities({});
        QTRY_VERIFY(attribution->text().contains(QStringLiteral("未包含上游引擎")));
        QVERIFY(window.findChild<QAction*>(QStringLiteral("selectFileAction"))->isEnabled());
    }

    void engineCanLockFurtherOpensWithoutLosingCurrentDocument()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx"));
        window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath);
        QTRY_VERIFY(window.documentOpened());
        const QString selected = window.selectedDocumentPath();
        engine.changeCapabilities({true, false, true, true, false});
        QTRY_VERIFY(!window.findChild<QAction*>(QStringLiteral("selectFileAction"))->isEnabled());
        QVERIFY(!window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->isEnabled());
        QVERIFY(window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->isEnabled());
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/values-formula.xlsx"));
        QCOMPARE(window.selectedDocumentPath(), selected);
        QCOMPARE(engine.openCalls, 1);
        QVERIFY(window.findChild<QLabel*>(QStringLiteral("activityStatusLabel"))->text().contains(QStringLiteral("新实例")));
        engine.changeCapabilities({true, true, true, true, true});
        QTRY_VERIFY(window.findChild<QAction*>(QStringLiteral("selectFileAction"))->isEnabled());
        QVERIFY(window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->isEnabled());
    }

    void selectFixtureShowsMetadataWithoutEnablingSave()
    {
        openoffice::OnlyOfficeEngineAdapter engine;
        openoffice::MainWindow window(&engine);
        const QString file = QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx");
        QVERIFY(QFileInfo::exists(file));
        window.selectDocument(file);
        const auto* label = window.findChild<QLabel*>(QStringLiteral("selectedFileNameLabel"));
        QVERIFY(label);
        QVERIFY(label->text().contains(QStringLiteral("text-table.docx")));
        QVERIFY(!window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->isEnabled());
    }

    void themeSwitchFollowsIntoTheEditor()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        engine.appearance.clear();
        action(window, "themeAction")->trigger();
        QCOMPARE(engine.appearance, QList<bool>{true});
        action(window, "themeAction")->trigger();
        QCOMPARE(engine.appearance, (QList<bool>{true, false}));
    }

    void themeSwitchDoesNotGrantEditorCapabilities()
    {
        openoffice::OnlyOfficeEngineAdapter engine;
        openoffice::MainWindow window(&engine);
        auto* theme = window.findChild<QAction*>(QStringLiteral("themeAction"));
        QVERIFY(theme);
        const auto before = window.styleSheet();
        theme->trigger();
        QVERIFY(window.styleSheet() != before);
        QVERIFY(!window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->isEnabled());
        QVERIFY(!engine.capabilities().available);
    }

    void acceptedOpenWaitsForMatchingCompletionAndProtectsPendingClose()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx"));
        window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->trigger();
        QVERIFY(engine.viewExistedBeforeOpen);
        auto* stack = window.findChild<QStackedWidget*>(QStringLiteral("workspaceStack"));
        QVERIFY(stack);
        QCOMPARE(stack->currentWidget()->objectName(), QStringLiteral("editorHostPage"));
        QVERIFY(!window.documentOpened());
        QVERIFY(!window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->isEnabled());
        QCloseEvent closeEvent;
        QCoreApplication::sendEvent(&window, &closeEvent);
        QVERIFY(!closeEvent.isAccepted());
        engine.complete(engine.lastId + 1, openoffice::EngineOperation::Open, true, engine.lastPath);
        QCoreApplication::processEvents();
        QVERIFY(!window.documentOpened());
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath);
        QTRY_VERIFY(window.documentOpened());
        QVERIFY(window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->isEnabled());
    }

    void failedSaveKeepsUnsavedChangesAndRejectsLateSuccess()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx"));
        window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath);
        QTRY_VERIFY(window.documentOpened());
        engine.changeModified(true);
        auto* title = window.findChild<QLabel*>(QStringLiteral("editorDocumentTitleLabel"));
        QTRY_VERIFY(title->text().contains(QStringLiteral("未保存")));
        window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->trigger();
        QVERIFY(!window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->isEnabled());
        const auto saveId = engine.lastId;
        engine.complete(saveId, openoffice::EngineOperation::Save, false, QString());
        auto* feedback = window.findChild<QLabel*>(QStringLiteral("activityStatusLabel"));
        QTRY_COMPARE(feedback->text(), QStringLiteral("test failed"));
        QVERIFY(title->text().contains(QStringLiteral("未保存")));
        engine.complete(saveId, openoffice::EngineOperation::Save, true, QStringLiteral("wrong.docx"));
        QCoreApplication::processEvents();
        QVERIFY(title->text().contains(QStringLiteral("text-table.docx")));
        QCOMPARE(feedback->text(), QStringLiteral("test failed"));
        window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->trigger();
        QCOMPARE(engine.openCalls, 1);
    }

    void saveSuccessRequiresCompletionAndKeepsLaterEditsDirty()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx"));
        window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath);
        QTRY_VERIFY(window.documentOpened());
        engine.changeModified(true);
        window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->trigger();
        auto* feedback = window.findChild<QLabel*>(QStringLiteral("activityStatusLabel"));
        QVERIFY(feedback->text().contains(QStringLiteral("等待编辑引擎确认")));
        engine.complete(engine.lastId, openoffice::EngineOperation::Save, true, engine.lastPath);
        QTRY_VERIFY(feedback->text().contains(QStringLiteral("后续修改尚未保存")));
        engine.changeModified(false);
        window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Save, true, engine.lastPath);
        QTRY_COMPARE(feedback->text(), QStringLiteral("编辑引擎已确认文档保存完成。"));
    }

    void rejectedRequestDoesNotOpenOrLockTheWindow()
    {
        ControlledEngine engine;
        engine.acceptRequests = false;
        openoffice::MainWindow window(&engine);
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx"));
        window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->trigger();
        QVERIFY(!window.documentOpened());
        QVERIFY(window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->isEnabled());
        QCloseEvent closeEvent;
        QCoreApplication::sendEvent(&window, &closeEvent);
        QVERIFY(closeEvent.isAccepted());
    }

    void nativeCloseWaitsForMatchingAcknowledgementAndKeepsEditorAlive()
    {
        ControlledEngine engine;
        engine.closeHandshake = true;
        openoffice::MainWindow window(&engine);
        window.show();
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx"));
        window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath);
        QTRY_VERIFY(window.documentOpened());

        QVERIFY(!window.close());
        QCOMPARE(engine.closeCalls, 1);
        QVERIFY(!engine.lastDiscardChanges);
        QVERIFY(window.isVisible());
        QVERIFY(!engine.view.isNull());
        QCOMPARE(window.findChild<QLabel*>(QStringLiteral("activityStatusLabel"))->text(),
                 QStringLiteral("正在关闭文档…"));
        QVERIFY(!window.close());
        QCOMPARE(engine.closeCalls, 1);

        engine.complete(engine.lastId + 1, openoffice::EngineOperation::Close, true, QString(),
                        openoffice::DocumentKind::Unknown);
        QCoreApplication::processEvents();
        QVERIFY(window.isVisible());
        QVERIFY(!engine.view.isNull());
        engine.complete(engine.lastId, openoffice::EngineOperation::Close, true, QString(),
                        openoffice::DocumentKind::Unknown);
        QTRY_VERIFY(!window.isVisible());
        QCOMPARE(engine.closeCalls, 1);
    }

    void failedDiscardClosePreservesWindowAndUnsavedChanges()
    {
        ControlledEngine engine;
        engine.closeHandshake = true;
        openoffice::MainWindow window(&engine);
        window.show();
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx"));
        window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath);
        QTRY_VERIFY(window.documentOpened());
        engine.changeModified(true);
        auto* title = window.findChild<QLabel*>(QStringLiteral("editorDocumentTitleLabel"));
        QTRY_VERIFY(title->text().contains(QStringLiteral("未保存")));

        answerClosePrompt(QMessageBox::Discard);
        QVERIFY(!window.close());
        QCOMPARE(engine.closeCalls, 1);
        QVERIFY(engine.lastDiscardChanges);
        QVERIFY(window.isVisible());
        engine.complete(engine.lastId, openoffice::EngineOperation::Close, false, QString(),
                        openoffice::DocumentKind::Unknown);
        QTRY_COMPARE(window.findChild<QLabel*>(QStringLiteral("activityStatusLabel"))->text(),
                     QStringLiteral("test failed"));
        QVERIFY(window.isVisible());
        QVERIFY(!engine.view.isNull());
        QVERIFY(window.documentOpened());
        QVERIFY(title->text().contains(QStringLiteral("未保存")));
        QVERIFY(engine.documentModified());
        QVERIFY(window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->isEnabled());

        answerClosePrompt(QMessageBox::Cancel);
        QVERIFY(!window.close());
        QCOMPARE(engine.closeCalls, 1);
        QVERIFY(window.isVisible());
    }

    void saveBeforeCloseWaitsForSaveThenNativeClose()
    {
        ControlledEngine engine;
        engine.closeHandshake = true;
        openoffice::MainWindow window(&engine);
        window.show();
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx"));
        window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath);
        QTRY_VERIFY(window.documentOpened());
        engine.changeModified(true);
        QTRY_VERIFY(window.findChild<QLabel*>(QStringLiteral("editorDocumentTitleLabel"))->text()
                    .contains(QStringLiteral("未保存")));

        answerClosePrompt(QMessageBox::Save);
        QVERIFY(!window.close());
        QCOMPARE(engine.saveCalls, 1);
        QCOMPARE(engine.closeCalls, 0);
        QVERIFY(window.isVisible());
        QVERIFY(!engine.view.isNull());
        engine.changeModified(false);
        engine.complete(engine.lastId, openoffice::EngineOperation::Save, true, engine.lastPath);
        QTRY_COMPARE(engine.closeCalls, 1);
        QVERIFY(!engine.lastDiscardChanges);
        QVERIFY(window.isVisible());
        QVERIFY(!engine.view.isNull());
        QVERIFY(window.documentOpened());
        engine.complete(engine.lastId, openoffice::EngineOperation::Close, true, QString(),
                        openoffice::DocumentKind::Unknown);
        QTRY_VERIFY(!window.isVisible());
        QCOMPARE(engine.closeCalls, 1);
    }

    void delayedCleanNotificationClosesOnceAndCloseFailureRestoresEditor()
    {
        ControlledEngine engine;
        engine.closeHandshake = true;
        openoffice::MainWindow window(&engine);
        window.show();
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx"));
        window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath);
        QTRY_VERIFY(window.documentOpened());
        engine.changeModified(true);
        auto* title = window.findChild<QLabel*>(QStringLiteral("editorDocumentTitleLabel"));
        QTRY_VERIFY(title->text().contains(QStringLiteral("未保存")));

        answerClosePrompt(QMessageBox::Save);
        QVERIFY(!window.close());
        engine.complete(engine.lastId, openoffice::EngineOperation::Save, true, engine.lastPath);
        QTRY_VERIFY(!engine.view->isEnabled());
        QVERIFY(window.isVisible());
        QVERIFY(title->text().contains(QStringLiteral("未保存")));
        QCOMPARE(engine.closeCalls, 0);
        QVERIFY(!window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->isEnabled());
        QVERIFY(!window.close()); // No second prompt or duplicate request while waiting.
        QCOMPARE(engine.saveCalls, 1);
        QCOMPARE(engine.closeCalls, 0);

        engine.changeModified(false);
        QTRY_COMPARE(engine.closeCalls, 1);
        QVERIFY(!engine.lastDiscardChanges);
        QVERIFY(!engine.view->isEnabled());
        engine.changeModified(false);
        QCoreApplication::processEvents();
        QCOMPARE(engine.closeCalls, 1);
        engine.complete(engine.lastId, openoffice::EngineOperation::Close, false, QString(),
                        openoffice::DocumentKind::Unknown);
        QTRY_VERIFY(engine.view->isEnabled());
        QVERIFY(window.isVisible());
        QVERIFY(window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->isEnabled());
        QCOMPARE(window.findChild<QLabel*>(QStringLiteral("activityStatusLabel"))->text(),
                 QStringLiteral("test failed"));
    }

    void missingCleanNotificationTimesOutWithoutInventingSavedState()
    {
        ControlledEngine engine;
        engine.closeHandshake = true;
        openoffice::MainWindow window(&engine);
        window.show();
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx"));
        window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath);
        QTRY_VERIFY(window.documentOpened());
        engine.changeModified(true);
        auto* title = window.findChild<QLabel*>(QStringLiteral("editorDocumentTitleLabel"));
        QTRY_VERIFY(title->text().contains(QStringLiteral("未保存")));

        answerClosePrompt(QMessageBox::Save);
        QVERIFY(!window.close());
        engine.complete(engine.lastId, openoffice::EngineOperation::Save, true, engine.lastPath);
        QTRY_VERIFY(!engine.view->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(engine.view->isEnabled(), 6500);
        QVERIFY(window.isVisible());
        QVERIFY(engine.documentModified());
        QVERIFY(title->text().contains(QStringLiteral("未保存")));
        QVERIFY(window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->isEnabled());
        QVERIFY(window.findChild<QLabel*>(QStringLiteral("activityStatusLabel"))->text()
                    .contains(QStringLiteral("已恢复编辑")));
        QCOMPARE(engine.closeCalls, 0);
        engine.changeModified(false); // Late state must not revive a cancelled close intent.
        QCoreApplication::processEvents();
        QCOMPARE(engine.closeCalls, 0);
        QVERIFY(window.isVisible());
    }

    void createShowsEditorAndFirstSaveChoosesDestination()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        QString suggestion;
        window.setSaveDestinationChooser([&suggestion](const QString& suggested, openoffice::DocumentKind) {
            suggestion = suggested;
            return QStringLiteral("C:/chosen/新报告.docx");
        });
        action(window, "createTextAction")->trigger();
        QCOMPARE(engine.createCalls, 1);
        QCOMPARE(engine.lastTitle, QStringLiteral("文档1.docx"));
        QVERIFY(engine.lastKind == openoffice::DocumentKind::Text);
        QVERIFY(!engine.lastReplaceDiscard);
        QCOMPARE(window.findChild<QStackedWidget*>(QStringLiteral("workspaceStack"))->currentWidget()->objectName(),
                 QStringLiteral("editorHostPage"));
        QVERIFY(!window.documentOpened());
        engine.complete(engine.lastId, openoffice::EngineOperation::Create, true, QString());
        QTRY_VERIFY(window.documentOpened());
        auto* title = window.findChild<QLabel*>(QStringLiteral("editorDocumentTitleLabel"));
        QVERIFY(title->text().contains(QStringLiteral("文档1.docx")));

        action(window, "saveDocumentAction")->trigger();
        QCOMPARE(suggestion, QStringLiteral("文档1.docx"));
        QCOMPARE(engine.saveCalls, 1);
        QCOMPARE(engine.lastPath, QStringLiteral("C:/chosen/新报告.docx"));
        engine.complete(engine.lastId, openoffice::EngineOperation::Save, true, engine.lastPath);
        QTRY_VERIFY(title->text().contains(QStringLiteral("新报告.docx")));

        action(window, "createTextAction")->trigger(); // Clean document: replaced without a prompt.
        QCOMPARE(engine.createCalls, 2);
        QCOMPARE(engine.lastTitle, QStringLiteral("文档2.docx"));
    }

    void cancelledFirstSaveSendsNothing()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        window.setSaveDestinationChooser([](const QString&, openoffice::DocumentKind) { return QString(); });
        action(window, "createTextAction")->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Create, true, QString());
        QTRY_VERIFY(window.documentOpened());
        action(window, "saveDocumentAction")->trigger();
        QCOMPARE(engine.saveCalls, 0);
        QVERIFY(action(window, "saveDocumentAction")->isEnabled());
    }

    void saveAsAdoptsNewPathOnlyAfterConfirmation()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        QString chosen = QStringLiteral("C:/other/copy.docx");
        window.setSaveDestinationChooser([&chosen](const QString&, openoffice::DocumentKind) { return chosen; });
        openFixture(window, engine, "text-table.docx");
        auto* title = window.findChild<QLabel*>(QStringLiteral("editorDocumentTitleLabel"));
        QVERIFY(action(window, "saveAsDocumentAction")->isEnabled());

        action(window, "saveAsDocumentAction")->trigger();
        QCOMPARE(engine.saveCalls, 1);
        QCOMPARE(engine.lastPath, chosen);
        QVERIFY(!action(window, "saveAsDocumentAction")->isEnabled());
        engine.complete(engine.lastId, openoffice::EngineOperation::Save, false, QString());
        QTRY_COMPARE(window.findChild<QLabel*>(QStringLiteral("activityStatusLabel"))->text(), QStringLiteral("test failed"));
        QVERIFY(title->text().contains(QStringLiteral("text-table.docx")));

        action(window, "saveAsDocumentAction")->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Save, true, chosen);
        QTRY_VERIFY(title->text().contains(QStringLiteral("copy.docx")));

        chosen.clear(); // Cancelled dialog: no request.
        action(window, "saveAsDocumentAction")->trigger();
        QCOMPARE(engine.saveCalls, 2);
    }

    void replacingModifiedDocumentAsksAndKeepsItOnFailure()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        openFixture(window, engine, "text-table.docx");
        engine.changeModified(true);
        auto* title = window.findChild<QLabel*>(QStringLiteral("editorDocumentTitleLabel"));
        QTRY_VERIFY(title->text().contains(QStringLiteral("未保存")));
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/values-formula.xlsx"));

        QString promptButtons;
        QTimer::singleShot(0, [&promptButtons] {
            auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!dialog) return;
            for (auto choice : {QMessageBox::Save, QMessageBox::Discard, QMessageBox::Cancel})
                promptButtons += dialog->button(choice)->text() + QLatin1Char('|');
            dialog->button(QMessageBox::Cancel)->click();
        });
        action(window, "openDocumentAction")->trigger();
        QCOMPARE(engine.openCalls, 1);
        QCOMPARE(promptButtons, QStringLiteral("保存|不保存|取消|"));

        answerClosePrompt(QMessageBox::Discard);
        action(window, "openDocumentAction")->trigger();
        QCOMPARE(engine.openCalls, 2);
        QVERIFY(engine.lastReplaceDiscard);
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, false, QString());
        QTRY_COMPARE(window.findChild<QLabel*>(QStringLiteral("activityStatusLabel"))->text(), QStringLiteral("test failed"));
        QVERIFY(window.documentOpened());
        QVERIFY(title->text().contains(QStringLiteral("text-table.docx")));
        QVERIFY(title->text().contains(QStringLiteral("未保存")));
        QVERIFY(action(window, "saveDocumentAction")->isEnabled());
    }

    void saveBeforeReplaceResumesOnlyAfterCleanState()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        openFixture(window, engine, "text-table.docx");
        engine.changeModified(true);
        QTRY_VERIFY(window.findChild<QLabel*>(QStringLiteral("editorDocumentTitleLabel"))->text()
                    .contains(QStringLiteral("未保存")));
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/values-formula.xlsx"));

        answerClosePrompt(QMessageBox::Save);
        action(window, "openDocumentAction")->trigger();
        QCOMPARE(engine.saveCalls, 1);
        QCOMPARE(engine.openCalls, 1);
        engine.complete(engine.lastId, openoffice::EngineOperation::Save, true, engine.lastPath);
        QTRY_VERIFY(!engine.view->isEnabled()); // Waiting for the editor's clean state.
        QCOMPARE(engine.openCalls, 1);
        engine.changeModified(false);
        QTRY_COMPARE(engine.openCalls, 2);
        QVERIFY(!engine.lastReplaceDiscard);
        QVERIFY(engine.view->isEnabled());
        QVERIFY(engine.lastPath.endsWith(QStringLiteral("values-formula.xlsx")));
    }

    void editorInitiatedSaveIsAnsweredOrCancelled()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        QString chosen = QStringLiteral("C:/chosen/a.docx");
        window.setSaveDestinationChooser([&chosen](const QString&, openoffice::DocumentKind) { return chosen; });
        action(window, "createTextAction")->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Create, true, QString());
        QTRY_VERIFY(window.documentOpened());

        engine.askDestination(QStringLiteral("文档1.docx"));
        QTRY_COMPARE(engine.saveCalls, 1);
        QCOMPARE(engine.lastPath, chosen);
        engine.askDestination(QStringLiteral("文档1.docx")); // Busy: never leave the editor waiting.
        QTRY_COMPARE(engine.cancelDestinationCalls, 1);
        engine.complete(engine.lastId, openoffice::EngineOperation::Save, true, chosen);
        QTRY_VERIFY(action(window, "saveDocumentAction")->isEnabled());

        chosen.clear();
        engine.askDestination(QStringLiteral("C:/chosen/a.docx"));
        QTRY_COMPARE(engine.cancelDestinationCalls, 2);
        QCOMPARE(engine.saveCalls, 1);
    }

    void unsupportedKindsStayDisabled()
    {
        ControlledEngine engine;
        engine.textOnlyCreation = true;
        openoffice::MainWindow window(&engine);
        QVERIFY(action(window, "createTextAction")->isEnabled());
        QVERIFY(!action(window, "createSpreadsheetAction")->isEnabled());
        QVERIFY(!action(window, "createPresentationAction")->isEnabled());
        QVERIFY(!action(window, "editorPageAction")->isEnabled());
        action(window, "createTextAction")->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Create, true, QString());
        QTRY_VERIFY(window.documentOpened());
        // Nothing was selected: the selection card must not claim a selected file.
        QCOMPARE(window.findChild<QLabel*>(QStringLiteral("selectionStateLabel"))->text(), QStringLiteral("等待选择"));
        openFixture(window, engine, "text-table.docx");
        QTRY_VERIFY(action(window, "editorPageAction")->isEnabled());
        action(window, "homeAction")->trigger();
        auto* stack = window.findChild<QStackedWidget*>(QStringLiteral("workspaceStack"));
        QVERIFY(stack->currentWidget()->objectName() != QStringLiteral("editorHostPage"));
        action(window, "editorPageAction")->trigger();
        QCOMPARE(stack->currentWidget()->objectName(), QStringLiteral("editorHostPage"));
    }

    void editorRequestsAreAnsweredAndNeverLeftWaiting()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        const auto feedback = [&window] {
            return window.findChild<QLabel*>(QStringLiteral("editorActivityStatusLabel"))->text();
        };
        // No document yet: nothing to print or export, and a request is still answered.
        QVERIFY(!action(window, "printAction")->isEnabled());
        QVERIFY(!action(window, "exportPdfAction")->isEnabled());
        engine.askOpenFiles(QStringLiteral("image"), true);
        QTRY_COMPARE(engine.openFilesAnswers.size(), 1);
        QVERIFY(engine.openFilesAnswers.last().isEmpty());

        openFixture(window, engine, "text-table.docx");
        QVERIFY(action(window, "printAction")->isEnabled());
        QVERIFY(action(window, "exportPdfAction")->isEnabled());
        QCOMPARE(action(window, "printAction")->shortcut(), QKeySequence(QKeySequence::Print));
        engine.editorActions = false; // a document the editor only shows
        engine.changeCapabilities(engine.currentCapabilities);
        QTRY_VERIFY(!action(window, "printAction")->isEnabled());
        engine.editorActions = true;
        engine.changeCapabilities(engine.currentCapabilities);
        QTRY_VERIFY(action(window, "printAction")->isEnabled());

        // 插入图片: the chosen files go back; cancelling answers an empty list.
        QString askedFilter;
        bool askedMultiple = false;
        QStringList chosen{QStringLiteral("C:/pictures/a.png"), QStringLiteral("C:/pictures/b.jpg")};
        window.setOpenFilesChooser([&](const QString& filter, bool multiple) {
            askedFilter = filter;
            askedMultiple = multiple;
            return chosen;
        });
        engine.askOpenFiles(QStringLiteral("image"), true);
        QTRY_COMPARE(engine.openFilesAnswers.size(), 2);
        QCOMPARE(engine.openFilesAnswers.last(), chosen);
        QCOMPARE(askedFilter, QStringLiteral("image"));
        QVERIFY(askedMultiple);
        chosen.clear();
        engine.askOpenFiles(QStringLiteral("image"), false);
        QTRY_COMPARE(engine.openFilesAnswers.size(), 3);
        QVERIFY(engine.openFilesAnswers.last().isEmpty());

        // The window's menu items go to the editor, which asks back.
        action(window, "printAction")->trigger();
        action(window, "exportPdfAction")->trigger();
        QCOMPARE(engine.triggeredActions, (QList<openoffice::EditorAction>{openoffice::EditorAction::Print,
                                                                            openoffice::EditorAction::ExportPdf}));

        // 导出为 PDF: the place goes back, and the outcome is shown once the engine confirms it.
        QString exportTo = QStringLiteral("C:/out/a.pdf");
        QString suggested;
        QString format;
        window.setExportDestinationChooser([&](const QString& path, const QString& type) {
            suggested = path;
            format = type;
            return exportTo;
        });
        engine.askExport(QStringLiteral("C:/docs/a.pdf"), QStringLiteral("pdf"));
        QTRY_COMPARE(engine.exportAnswers.size(), 1);
        QCOMPARE(engine.exportAnswers.last(), exportTo);
        QCOMPARE(suggested, QStringLiteral("C:/docs/a.pdf"));
        QCOMPARE(format, QStringLiteral("pdf"));
        engine.finishExport(true, exportTo, QStringLiteral("ok"));
        QTRY_VERIFY(feedback().startsWith(QStringLiteral("已导出")));
        engine.finishExport(false, exportTo, QStringLiteral("文件没有写出来。"));
        QTRY_COMPARE(feedback(), QStringLiteral("导出失败：文件没有写出来。"));
        exportTo.clear();
        engine.askExport(QStringLiteral("C:/docs/a.pdf"), QStringLiteral("pdf"));
        QTRY_COMPARE(engine.exportAnswers.size(), 2);
        QVERIFY(engine.exportAnswers.last().isEmpty());
        QCOMPARE(feedback(), QStringLiteral("已取消导出。"));

        // 打印: the editor's pages come back with a printer to set up; cancelling still answers.
        QPrinter printer;
        printer.setOutputFormat(QPrinter::PdfFormat);
        QPrinter* setUp = nullptr;
        int pages = 0;
        int current = 0;
        bool accept = true;
        window.setPrintSetup([&](QPrinter* given, int pageCount, int currentPage) {
            setUp = given;
            pages = pageCount;
            current = currentPage;
            return accept;
        });
        engine.askPrint(&printer, 7, 3);
        QTRY_COMPARE(engine.printAnswers, QList<bool>{true});
        QCOMPARE(setUp, &printer);
        QCOMPARE(pages, 7);
        QCOMPARE(current, 3);
        engine.finishPrint(true, QStringLiteral("printed"), QStringLiteral("已打印 7 页。"));
        QTRY_COMPARE(feedback(), QStringLiteral("已打印 7 页。"));
        accept = false;
        engine.askPrint(&printer, 7, 3);
        QTRY_COMPARE(engine.printAnswers.size(), 2);
        QVERIFY(!engine.printAnswers.last());
        engine.finishPrint(false, QStringLiteral("print_cancelled"), QStringLiteral("已取消打印。"));
        QTRY_COMPARE(feedback(), QStringLiteral("已取消打印。"));
        // Without the test seam: the choices made in the print panel are final (no second dialog).
        window.setPrintSetup({});
        engine.askPrint(&printer, 7, 3, false);
        QTRY_COMPARE(engine.printAnswers.size(), 3);
        QVERIFY(engine.printAnswers.last());

        // Every request and how it ended is kept for the test tools.
        const QJsonArray log = window.editorRequestLog();
        QVERIFY(log.size() >= 10);
        QCOMPARE(log.last().toObject().value(QStringLiteral("event")).toString(), QStringLiteral("print.setup"));
        QVERIFY(!log.last().toObject().value(QStringLiteral("systemDialog")).toBool());
    }

    void slideshowShowsOnlyTheSlidesAndLinksAreChecked()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        window.show();
        openFixture(window, engine, "text-shape.pptx");
        auto* topBar = window.findChild<QToolBar*>(QStringLiteral("mainToolBar"));
        auto* sidebar = window.findChild<QWidget*>(QStringLiteral("sidebar"));
        QVERIFY(topBar && sidebar);
        QVERIFY(topBar->isVisible() && sidebar->isVisible() && window.statusBar()->isVisible());

        engine.changeSlideshow(true);
        QTRY_VERIFY(window.slideshowActive());
        QVERIFY(window.isFullScreen());
        QVERIFY(!topBar->isVisible() && !sidebar->isVisible() && !window.statusBar()->isVisible());
        engine.changeSlideshow(false);
        QTRY_VERIFY(!window.slideshowActive());
        QVERIFY(!window.isFullScreen());
        QVERIFY(topBar->isVisible() && sidebar->isVisible() && window.statusBar()->isVisible());
        // Leaving full screen another way ends the slideshow in the editor too.
        engine.changeSlideshow(true);
        QTRY_VERIFY(window.isFullScreen());
        window.showNormal();
        QTRY_VERIFY(!window.slideshowActive());
        QCOMPARE(engine.stopSlideshowCalls, 1);
        QVERIFY(topBar->isVisible());
        window.endSlideshow(); // nothing running: nothing to stop
        QCOMPARE(engine.stopSlideshowCalls, 1);

        // Links: web and mail open; a file on this computer asks first; programs and the rest are refused.
        using openoffice::LinkDecision;
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const QString document = folder.filePath(QStringLiteral("说明.docx"));
        const QString program = folder.filePath(QStringLiteral("setup.exe"));
        for (const QString& path : {document, program}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("x");
        }
        QCOMPARE(openoffice::linkDecision(QUrl(QStringLiteral("https://example.com/a?b=1"))), LinkDecision::Open);
        QCOMPARE(openoffice::linkDecision(QUrl(QStringLiteral("mailto:someone@example.com"))), LinkDecision::Open);
        QCOMPARE(openoffice::linkDecision(QUrl(QStringLiteral("http://"))), LinkDecision::Refuse);
        QCOMPARE(openoffice::linkDecision(QUrl::fromLocalFile(document)), LinkDecision::Ask);
        QCOMPARE(openoffice::linkDecision(QUrl::fromLocalFile(program)), LinkDecision::Refuse);
        QCOMPARE(openoffice::linkDecision(QUrl::fromLocalFile(folder.filePath(QStringLiteral("没有.docx")))), LinkDecision::Refuse);
        QCOMPARE(openoffice::linkDecision(QUrl(QStringLiteral("file://server/share/a.docx"))), LinkDecision::Refuse);
        QCOMPARE(openoffice::linkDecision(QUrl(QStringLiteral("file:////server/share/a.docx"))), LinkDecision::Refuse);
        QCOMPARE(openoffice::linkDecision(QUrl::fromLocalFile(folder.path())), LinkDecision::Ask);
        for (const char* risky : {"setup.msix", "app.appinstaller", "fix.diagcab", "disk.iso", "dark.theme", "addin.xll",
                                  "macro.docm", "run.lnk"}) {
            const QString path = folder.filePath(QString::fromLatin1(risky));
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("x");
            file.close();
            QVERIFY2(openoffice::linkDecision(QUrl::fromLocalFile(path)) == LinkDecision::Refuse, risky);
        }
        QCOMPARE(openoffice::linkDecision(QUrl(QStringLiteral("javascript:alert(1)"))), LinkDecision::Refuse);
        QCOMPARE(openoffice::linkDecision(QUrl(QStringLiteral("ms-settings:privacy"))), LinkDecision::Refuse);
        QCOMPARE(openoffice::linkDecision(QUrl(QStringLiteral("docs/a.docx"))), LinkDecision::Refuse);

        QList<QPair<QUrl, bool>> opened;
        window.setLinkOpener([&opened](const QUrl& url, bool askFirst) { opened.append({url, askFirst}); });
        engine.clickLink(QStringLiteral("https://example.com/a"));
        QTRY_COMPARE(opened.size(), 1);
        QVERIFY(!opened.last().second);
        engine.clickLink(QStringLiteral("https://example.com/b")); // the same burst: dropped
        QTest::qWait(600);
        QCOMPARE(opened.size(), 1);
        engine.clickLink(QUrl::fromLocalFile(document).toString());
        QTRY_COMPARE(opened.size(), 2);
        QVERIFY(opened.last().second);
        QTest::qWait(600);
        engine.clickLink(QUrl::fromLocalFile(program).toString());
        QTRY_VERIFY(window.findChild<QLabel*>(QStringLiteral("editorActivityStatusLabel"))->text().startsWith(QStringLiteral("没有打开这个链接")));
        QCOMPARE(opened.size(), 2);
    }

    void mcpEditorToolAnswersTheEditorsQuestions()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        openFixture(window, engine, "text-table.docx");
        openoffice::McpServer server(&window, true);
        QString error;
        QVERIFY2(server.listen(0, &error), qPrintable(error));
        QTemporaryDir folder;
        const QString pdf = folder.filePath(QStringLiteral("导出.pdf"));
        const QString picture = folder.filePath(QStringLiteral("a.png"));
        const QJsonObject set = mcpCall(server, 1, QStringLiteral("test.editor"),
                                        {{QStringLiteral("exportTo"), pdf},
                                         {QStringLiteral("insertFiles"), QJsonArray{picture}},
                                         {QStringLiteral("printTo"), folder.filePath(QStringLiteral("打印.pdf"))},
                                         {QStringLiteral("printPages"), QStringLiteral("2-3")},
                                         {QStringLiteral("captureLinks"), true},
                                         {QStringLiteral("action"), QStringLiteral("exportPdf")}})
                                    .value(QStringLiteral("structuredContent")).toObject();
        QVERIFY2(set.contains(QStringLiteral("editorRequests")), QJsonDocument(set).toJson().constData());
        QCOMPARE(engine.triggeredActions, QList<openoffice::EditorAction>{openoffice::EditorAction::ExportPdf});
        engine.askExport(QStringLiteral("a.pdf"), QStringLiteral("pdf"));
        QTRY_COMPARE(engine.exportAnswers, QStringList{QFileInfo(pdf).absoluteFilePath()});
        engine.askOpenFiles(QStringLiteral("image"), true);
        QTRY_COMPARE(engine.openFilesAnswers.size(), 1);
        QCOMPARE(engine.openFilesAnswers.last(), QStringList{QFileInfo(picture).absoluteFilePath()});
        QPrinter printer;
        engine.askPrint(&printer, 5, 1);
        QTRY_COMPARE(engine.printAnswers, QList<bool>{true});
        QCOMPARE(printer.outputFormat(), QPrinter::PdfFormat);
        QCOMPARE(printer.printRange(), QPrinter::PageRange);
        QCOMPARE(printer.pageRanges().firstPage(), 2);
        QCOMPARE(printer.pageRanges().lastPage(), 3);

        const QJsonObject reset = mcpCall(server, 2, QStringLiteral("test.editor"), {{QStringLiteral("reset"), true}})
                                      .value(QStringLiteral("structuredContent")).toObject();
        QVERIFY(!reset.value(QStringLiteral("slideshow")).toBool());
        QCOMPARE(mcpCall(server, 3, QStringLiteral("test.editor"), {{QStringLiteral("action"), QStringLiteral("format")}})
                     .value(QStringLiteral("structuredContent")).toObject().value(QStringLiteral("code")).toString(),
                 QStringLiteral("invalid_action"));

        // A style pack for the document, as if chosen: what drafts and sheet plans go in with.
        const QJsonObject styled = mcpCall(server, 4, QStringLiteral("test.style"), {{QStringLiteral("id"), QStringLiteral("tech-teal")}})
                                       .value(QStringLiteral("structuredContent")).toObject();
        QCOMPARE(styled.value(QStringLiteral("documentStyle")).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("tech-teal"));
        QCOMPARE(window.documentStyleId(), QStringLiteral("tech-teal"));
        QCOMPARE(mcpCall(server, 5, QStringLiteral("test.style"), {{QStringLiteral("id"), QStringLiteral("no-such-pack")}})
                     .value(QStringLiteral("structuredContent")).toObject().value(QStringLiteral("code")).toString(),
                 QStringLiteral("unknown_style"));
        QVERIFY(window.documentStyleId().isEmpty());
    }

    void continuousCornersStayInsideTheirRect()
    {
        const QRectF box(10, 20, 220, 96);
        const QPainterPath shape = openoffice::art::continuousRoundedRect(box, 24);
        QVERIFY(qAbs(shape.boundingRect().left() - box.left()) < 0.6);
        QVERIFY(qAbs(shape.boundingRect().right() - box.right()) < 0.6);
        QVERIFY(qAbs(shape.boundingRect().top() - box.top()) < 0.6);
        QVERIFY(qAbs(shape.boundingRect().bottom() - box.bottom()) < 0.6);
        QVERIFY(shape.contains(box.center()));
        QVERIFY(shape.contains(QPointF(box.center().x(), box.top() + 0.8)));    // straight edges remain
        for (const QPointF corner : {box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight()})
            QVERIFY(!shape.contains(corner + (box.center() - corner) * 0.02)); // corners are cut
        // Preview for visual review: shapes on a white page with blurred shadows.
        QImage image(520, 260, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        const QPainterPath card = openoffice::art::continuousRoundedRect(QRectF(30, 30, 260, 180), 24);
        openoffice::art::paintSoftShadow(painter, card, 18, QPointF(0, 8), QColor(0, 0, 0, 34));
        painter.setPen(QPen(QColor(0, 0, 0, 24), 1));
        painter.setBrush(QColor(242, 242, 247));
        painter.drawPath(card);
        const QPainterPath capsule = openoffice::art::continuousRoundedRect(QRectF(320, 160, 170, 46), 23);
        openoffice::art::paintSoftShadow(painter, capsule, 14, QPointF(0, 6), QColor(0, 0, 0, 40));
        painter.setBrush(Qt::white);
        painter.drawPath(capsule);
        painter.end();
        QVERIFY(image.save(QStringLiteral("assistant-shapes-preview.png")));
    }

    void springPhysicsOverdampedAndUnderdampedBehavior()
    {
        using namespace openoffice;
        for (const auto config : {kSpringDrag, kSpringPop, kSpringSlide}) {
            Spring2DState state{config};
            state.tx = config.stiffness == kSpringPop.stiffness ? 1 : 100;
            state.ty = -state.tx;
            double peak = 0;
            bool settled = false;
            for (int frame = 0; frame < 80 && !settled; ++frame) {
                settled = state.step(0.016);
                peak = qMax(peak, state.x);
                QCOMPARE(state.y, -state.x);
                if (config.stiffness == kSpringDrag.stiffness) QVERIFY(state.x <= 100.01);
            }
            QVERIFY(settled);
            QCOMPARE(state.x, state.tx);
            QCOMPARE(state.vx, 0.0);
            if (config.stiffness == kSpringPop.stiffness) QVERIFY(peak > 1.05);
        }
        QCOMPARE(kSpringSlide.precision, 0.35);
    }

    void narrowCardsUseOverflowAndFollowOnlyAtBottom()
    {
        for (bool dark : {false, true}) {
            QWidget anchor;
            anchor.resize(dark ? 320 : 360, 620);
            anchor.show();
            openoffice::AssistantBall ball(&anchor);
            ball.setDarkTheme(dark);
            ball.setDocked(true);
            ball.show();
            QStringList invoked;
            QList<openoffice::AssistantBall::ReplyAction> actions;
            for (const auto& title : QStringLiteral("插入文档 换个风格 重写 复制 再扩写").split(' '))
                actions.append({title, [&, title] { invoked << title; }, title != "复制"});
            ball.showRichReply(QStringLiteral("排版"), QStringLiteral("中职专业学习与未来职业发展。").repeated(100), actions);
            auto* scroll = ball.findChild<QScrollArea*>(QStringLiteral("assistantScroll"));
            auto* bar = scroll->verticalScrollBar();
            auto* area = ball.findChild<QWidget*>(QStringLiteral("assistantActions"));
            QVERIFY(area);
            QTRY_VERIFY(area->isVisible() && bar->maximum() > 0);
            QTest::qWait(480);
            QTRY_COMPARE(bar->value(), bar->maximum());
            const auto buttons = area->findChildren<QPushButton*>();
            QCOMPARE(buttons.size(), 3);
            QCOMPARE(buttons[0]->text(), "插入文档");
            QCOMPARE(buttons[1]->text(), "换个风格");
            QCOMPARE(buttons[2]->text(), "···");
            for (auto* button : buttons) {
                QVERIFY(button->isVisible());
                QCOMPARE(button->geometry().center().y(), buttons.first()->geometry().center().y());
                QVERIFY(button->width() >= button->fontMetrics().horizontalAdvance(button->text()) + (button == buttons[2] ? 18 : 28));
                QVERIFY(area->rect().contains(button->geometry()));
                QVERIFY(scroll->viewport()->rect().contains(QRect(button->mapTo(scroll->viewport(), QPoint()), button->size())));
            }
            QCOMPARE(ball.overflowActionLabels(), (QStringList{"重写", "复制", "再扩写"}));
            auto* menu = buttons[2]->findChild<QMenu*>("assistantCardMenu");
            QVERIFY(menu);
            buttons[2]->click();
            QTRY_VERIFY(menu->isVisible());
            const auto items = menu->actions();
            QCOMPARE(items.size(), 3);
            QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(items[1]).center());
            QTRY_COMPARE(invoked, QStringList{"复制"});
            QVERIFY(ball.clickCardAction("再扩写"));
            QCOMPARE(invoked, (QStringList{"复制", "再扩写"}));
            QVERIFY(!buttons[0]->isEnabled() && !buttons[1]->isEnabled());
            QVERIFY(!ball.clickCardAction("重写"));
            QCOMPARE(ball.overflowActionLabels(), QStringList{"复制"});
            ball.beginReply(QStringLiteral("按要求改写"));
            ball.endReply(QStringLiteral("改写后的段落。").repeated(120), true, {{QStringLiteral("替换原文"), {}}});
            QTest::qWait(520);
            QTRY_COMPARE(bar->value(), bar->maximum());
            bar->triggerAction(QAbstractSlider::SliderToMinimum);
            ball.showCard(QStringLiteral("排版提示"), openoffice::layoutGuidance(QStringLiteral("插入脚注")), {});
            QTest::qWait(480);
            QCOMPARE(bar->value(), 0);
            auto marks = ball.findChildren<QWidget*>(QStringLiteral("assistantStatusMark"));
            QCOMPARE(marks.last()->accessibleName(), QStringLiteral("提示"));
            ball.beginReply(QStringLiteral("改写"));
            ball.endReply(QStringLiteral("没有完成"), false);
            QCOMPARE(ball.findChildren<QWidget*>(QStringLiteral("assistantStatusMark")).last()->accessibleName(), QStringLiteral("失败"));
            ball.showSuccess(QStringLiteral("修改格式"), QStringLiteral("已改好"));
            QCOMPARE(ball.findChildren<QWidget*>(QStringLiteral("assistantStatusMark")).last()->accessibleName(), QStringLiteral("成功"));
        }
    }

    void runApiRequiresExplicitConfirmation()
    {
        FakeOllama server;
        QString error;
        QVERIFY(openoffice::saveCloudProvider({"script", "模拟云端", QString::fromLatin1(server.url()+"/v1"), {"model"}}, "mock", &error));
        ScopedEnvironment active("OPEN_OFFICE_AI_ACTIVE", "cloud:script/model");
        const QJsonObject args{{"summary","将首段居中"}, {"code","for(var i=0;i<1;i++){doc.GetElement(i).SetJc('center');}"}};
        server.chats = {FakeOllama::sse({}, "editor_runApi", args), FakeOllama::sse({"操作完成"})};
        ControlledEngine engine;
        engine.editorCommands << "editor.runApi";
        engine.answerReads = true;
        openoffice::MainWindow window(&engine);
        auto* panel = window.assistantBall();
        openFixture(window, engine, "text-table.docx");
        panel->expand();
        QTRY_VERIFY(window.localAssistant()->cloud());
        QTRY_VERIFY(engine.readCalls > 0);
        QTRY_VERIFY(!panel->working());
        auto button = [panel](const QString& label) -> QPushButton* {
            for (auto* b : panel->findChildren<QPushButton*>())
                if (b->isEnabled() && b->text() == label) return b;
            return nullptr;
        };
        QSignalSpy cards(panel, &openoffice::AssistantBall::cardShown);
        panel->submitText("优化样式");
        QTRY_VERIFY(button("确认执行"));
        QVERIFY(button("取消"));
        QCOMPARE(cards.last().first().toString(), QString("执行高级文档脚本"));
        QVERIFY(panel->lastMessageText().contains("将首段居中"));
        QVERIFY(panel->lastMessageText().contains("将在隔离沙盒内执行，支持一步撤销"));
        QCOMPARE(engine.editorCommandCalls, 0);
        button("确认执行")->click();
        QCOMPARE(engine.editorCommandCalls, 1);
        QCOMPARE(engine.lastCommandName, QString("editor.runApi"));
        QCOMPARE(engine.lastCommandArguments["instrumented"].toString(),
                 QString("for(var i=0;i<1;i++){__step();doc.GetElement(i).SetJc('center');}"));
        engine.completeCommand(engine.lastCommandId, true, "已完成", {{"result","首段已处理"}});
        QTRY_COMPARE(panel->lastMessageText(), QString("操作完成"));
        const auto history = QJsonDocument(window.conversation().modelHistory).toJson();
        QVERIFY(history.contains("首段已处理") && history.contains("将首段居中"));
        bool declined = false;
        window.runExternalCommand({"editor.runApi", args, openoffice::CommandSource::External},
                                  [&](const openoffice::CommandOutcome& result) { declined = result.code == "declined"; });
        // 模型回复后可能还在异步刷新选区。等待排队的外部命令实际展示卡片。
        QTRY_VERIFY(button("确认执行") && button("取消"));
        QCOMPARE(engine.editorCommandCalls, 1);
        button("取消")->click();
        QVERIFY(declined);
        QCOMPARE(engine.editorCommandCalls, 1);
    }

    void runApiCorrectsMissingMethodWithSecondConfirmation()
    {
        FakeOllama server;QString error;
        QVERIFY(openoffice::saveCloudProvider({"script-fix","模拟云端",QString::fromLatin1(server.url()+"/v1"),{"model"}},"mock",&error));
        ScopedEnvironment active("OPEN_OFFICE_AI_ACTIVE","cloud:script-fix/model");
        const QJsonObject first{{"summary","读取表格"},{"code","doc.GetTables();"}};
        const QJsonObject corrected{{"summary","读取表格"},{"code","doc.GetAllTables();"}};
        server.chats={FakeOllama::sse({},"editor_runApi",first),FakeOllama::sse({},"editor_runApi",corrected),FakeOllama::sse({"已完成"})};
        ControlledEngine engine;engine.editorCommands<<"editor.runApi";engine.answerReads=true;openoffice::MainWindow window(&engine);
        auto* panel=window.assistantBall();openFixture(window,engine,"text-table.docx");panel->expand();
        QTRY_VERIFY(window.localAssistant()->cloud());QTRY_VERIFY(engine.readCalls>0);QTRY_VERIFY(!panel->working());panel->submitText("读取表格");
        auto confirm=[panel]()->QPushButton*{for(auto*b:panel->findChildren<QPushButton*>())if(b->isEnabled()&&b->text()=="确认执行")return b;return nullptr;};
        QTRY_VERIFY(confirm());confirm()->click();QCOMPARE(engine.editorCommandCalls,1);
        engine.completeCommand(engine.lastCommandId,false,"API GetTables is not a function",{{"error","API GetTables is not a function"},{"missingMethod","GetTables"},{"candidates",QJsonArray{"GetAllTables"}}},"edit_failed");
        QTRY_COMPARE(window.localAssistant()->apiCorrections(),1);QTRY_VERIFY(confirm());
        QVERIFY(panel->lastMessageText().contains("已自动修正 API 写法，请确认执行"));QCOMPARE(engine.editorCommandCalls,1);
        confirm()->click();QCOMPARE(engine.editorCommandCalls,2);QCOMPARE(engine.lastCommandArguments["code"].toString(),"doc.GetAllTables();");
        engine.completeCommand(engine.lastCommandId,true,"corrected",{{"summary","read tables"}},"run_api");QTRY_VERIFY(!panel->working());
    }

    void cloudStyleToolsAndTitles()
    {
        FakeOllama server;
        QString error;
        QVERIFY(openoffice::saveCloudProvider({"loopback", "模拟云端", QString::fromLatin1(server.url()+"/v1"), {"model"}}, "mock", &error));
        ScopedEnvironment active("OPEN_OFFICE_AI_ACTIVE", "cloud:loopback/model");
        const QByteArray reason = "data: {\"choices\":[{\"delta\":{\"reasoning_content\":\" a\"}}]}\n\n"
                                  "data: {\"choices\":[{\"delta\":{\"reasoning_content\":\"b\\n\"}}]}\n\n";
        server.chats = {reason + FakeOllama::sse({}, "document_outline"),
                        QByteArray(R"({"choices":[{"message":{"reasoning_content":" second ","tool_calls":[{"id":"two","function":{"name":"document_outline","arguments":"{}"}}]}}]})"),
                        FakeOllama::sse({"已读大纲"})};
        ControlledEngine engine;
        engine.answerReads = true;
        engine.documentText = "标题\n正文";
        openoffice::MainWindow window(&engine);
        auto* panel = window.assistantBall();
        openFixture(window, engine, "text-table.docx");
        panel->expand();
        QTRY_VERIFY(window.localAssistant()->cloud());
        QTRY_VERIFY(engine.readCalls > 0);
        QTRY_VERIFY(!panel->working());
        panel->submitText("优化样式");
        QTRY_VERIFY2(panel->lastMessageText() == QStringLiteral("已读大纲"),
                     qPrintable(QStringLiteral("requests=%1 reads=%2 commands=%3 state=%4 last=%5")
                         .arg(server.chatRequests().size()).arg(engine.readCalls).arg(engine.editorCommandCalls)
                         .arg(int(window.localAssistant()->state())).arg(panel->lastMessageText())));
        QCOMPARE(server.chatRequests().size(), 3);
        const auto messages = server.chatRequests().last()["messages"].toArray();
        QCOMPARE(messages.at(2).toObject()["reasoning_content"].toString(), QStringLiteral(" ab\n"));
        QCOMPARE(messages.at(4).toObject()["reasoning_content"].toString(), QStringLiteral(" second "));
        QCOMPARE(messages.at(5).toObject()["tool_call_id"].toString(), QStringLiteral("two"));
        QVERIFY(!QJsonDocument(window.conversation().modelHistory).toJson().contains("reasoning_content"));
        QCOMPARE(window.conversation().messages.last().title, QStringLiteral("模拟云端"));
        QTRY_VERIFY(!panel->working());
        panel->submitText("你好");
        QTRY_COMPARE(server.chatRequests().size(), 4);
        QTRY_VERIFY(!panel->working());
        QVERIFY(!window.conversation().messages.last().ok);
        QCOMPARE(window.conversation().messages.last().title, QStringLiteral("模拟云端"));
        QVERIFY(!QJsonDocument(server.chatRequests().last()).toJson().contains("reasoning_content"));
        openoffice::removeCloudProvider("loopback");
    }

    void expandAndReusePreviousDraft()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model("fake-qwen3:test",1.2,"qwen3",{"completion","tools"})});
        const QString draft = QStringLiteral("# 新稿\n\n") + QStringLiteral("扩写正文。").repeated(510);
        fake.chats = {FakeOllama::chat({draft}), FakeOllama::chat({}, "text_insert",
            {{"text",draft},{"position","replaceDocument"},{"format","markdown"}}), FakeOllama::chat({"已替换"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.documentText = engine.selectionText = QStringLiteral("旧稿原文。");
        openoffice::MainWindow window(&engine);
        auto* panel = window.assistantBall();
        openFixture(window, engine, "text-table.docx");
        panel->submitText("多写一点，至少 2000 字");
        QTRY_VERIFY(!panel->working() && fake.chatRequests().size()==1);
        const auto messages = fake.chatRequests().first()["messages"].toArray();
        QCOMPARE(messages.last().toObject()["content"].toString(), "多写一点，至少 2000 字");
        QVERIFY(messages.first().toObject()["content"].toString().contains(engine.documentText));
        panel->submitText("将上面的 2000 字论文替换");
        QTRY_VERIFY(panel->lastMessageText().contains("覆盖现有内容"));
        QCOMPARE(engine.editorCommandCalls,0);
        QVERIFY(panel->clickCardAction("执行"));
        QTRY_COMPARE(engine.lastCommandName, "text.insert");
        QCOMPARE(engine.lastCommandArguments["position"].toString(), "replaceDocument");
        QCOMPARE(engine.lastCommandArguments["text"].toString(), draft);
        engine.completeCommand(engine.lastCommandId,true,"已替换");
        QTRY_COMPARE(panel->lastMessageText(),"已替换");
        QCOMPARE(fake.chatRequests().size(),3);
    }

    void diagnoseAndConfirmWithoutModel()
    {
        ControlledEngine engine;
        engine.answerReads = true;
        engine.documentText = "再接再励。";
        openoffice::MainWindow window(&engine);
        openFixture(window, engine, "text-table.docx");
        auto* panel = window.assistantBall();
        const auto button = [panel](const QString& label) -> QPushButton* {
            for (auto* b : panel->findChildren<QPushButton*>())
                if (b->text().contains(label) && b->isEnabled() && !b->isHidden()) return b;
            return nullptr;
        };
        panel->submitText("帮我把把关");
        QTRY_VERIFY(panel->lastMessageText().contains("固定错字 1 处"));
        QVERIFY(button("全文深度审阅"));
        QVERIFY(panel->overflowActionLabels().contains("一键排版美化"));
        QVERIFY(panel->overflowActionLabels().contains("润色语言更通顺"));
        QVERIFY(button("修正查出"));
        button("修正查出")->click();
        QTRY_COMPARE(engine.lastCommandName, "document.replaceText");
        QCOMPARE(engine.lastCommandArguments["replace"].toString(), "再接再厉");
        engine.completeCommand(engine.lastCommandId, true, "已改好");
        QTRY_VERIFY(window.localAssistant()->taskContext().contains("全部改正"));
        engine.documentText.clear();
        panel->submitText("写个工作总结");
        QTRY_VERIFY(button("按通用框架"));
        button("按通用框架")->click();
        QTRY_VERIFY(window.conversation().sessionFocus.lastDraftText.contains("【】"));
        QVERIFY(button("插入文档"));
        button("插入文档")->click();
        QTRY_COMPARE(engine.lastCommandName, "text.insert");
        engine.completeCommand(engine.lastCommandId, true, "已插入");
        QTRY_COMPARE(window.conversation().sessionFocus.lastActionKind, "insert");
        QVERIFY(window.localAssistant()->taskContext().contains("插入文档"));
    }

    void paragraphFollowupRereadsTheDocument()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model("fake-qwen3:test", 1.2, "qwen3", {"completion","tools"})});
        fake.chats = {FakeOllama::chat({}, "selection_replace", {{"paragraph",1},{"expected","我在实训里学到了不少检查设备和做好记录的方法。"},
                      {"text","实训时先检查设备，再逐项登记结果。"}}), FakeOllama::chat({"已替换"}), FakeOllama::chat({"实训先检查，再登记。"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.documentText = engine.paragraphText = "我在实训里学到了不少检查设备和做好记录的方法。";
        engine.outlineValue = {{"blocks", QJsonArray{QJsonObject{{"id","P1"},{"text",engine.documentText}}}}};
        openoffice::MainWindow window(&engine);
        openFixture(window, engine, "text-table.docx");
        auto* panel = window.assistantBall();
        panel->submitText("改写第一段");
        QTRY_VERIFY(panel->lastMessageText().contains("实训时先检查设备"));
        QCOMPARE(engine.editorCommandCalls,0);
        QVERIFY(panel->clickCardAction("执行"));
        QTRY_COMPARE(engine.lastCommandName, "selection.replace");
        QCOMPARE(engine.lastCommandArguments["paragraph"].toInt(), 1);
        engine.completeCommand(engine.lastCommandId, true, "替换成功");
        QTRY_VERIFY(!panel->working());
        QTRY_COMPARE(window.conversation().sessionFocus.lastParagraph, 1);
        engine.documentText = engine.paragraphText = "实训时先逐项检查设备，然后及时登记检查结果。";
        panel->submitText("还是太啰嗦，再短一点但保留实训内容");
        QTRY_COMPARE(panel->lastMessageText(), "实训先检查，再登记。");
        QCOMPARE(fake.chatRequests().size(), 3);
        const auto messages = fake.chatRequests().last()["messages"].toArray();
        QVERIFY(messages.first().toObject()["content"].toString().contains(engine.paragraphText));
        QCOMPARE(messages.last().toObject()["content"].toString(),"还是太啰嗦，再短一点但保留实训内容");
    }

    void clarifiedDraftRestoresAndRevises()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model("fake-qwen3:test",1.2,"qwen3",{"completion","tools"})});
        fake.chats = {FakeOllama::chat({"主题是什么？"}), FakeOllama::chat({"实训中学习了检查和记录。"}),
                      FakeOllama::chat({"本次实训以检查和记录为主。"}),
                      FakeOllama::chat({},"document_applyStyle",{{"style","official-classic"},{"font","华文琥珀"}}),
                      FakeOllama::chat({"已套用风格"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL",fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        openoffice::MainWindow window(&engine);
        openFixture(window,engine,"text-table.docx");
        auto* panel=window.assistantBall();
        panel->submitText("写个总结");
        QTRY_COMPARE(panel->lastMessageText(),"主题是什么？");
        QTRY_VERIFY(!panel->working());
        panel->submitText("我是汽修专业中职生，文风务实简洁，主题是实训");
        QTRY_COMPARE(panel->lastMessageText(),"实训中学习了检查和记录。");
        QTRY_VERIFY(!panel->working());
        const auto old = window.conversation();
        panel->submitText("/新对话");
        QVERIFY(window.localAssistant()->sessionConstraints().isEmpty());
        QTRY_VERIFY(!panel->working());
        panel->conversationOpenRequested(old.id);
        QCOMPARE(window.conversation().modelHistory,old.modelHistory);
        QCOMPARE(window.localAssistant()->sessionConstraints(),old.sessionConstraints);
        QTRY_VERIFY(!panel->working());
        panel->submitText("再正式一点");
        QTRY_COMPARE(panel->lastMessageText(),"本次实训以检查和记录为主。");
        QVERIFY(QString::fromUtf8(QJsonDocument(fake.chatRequests().last()["messages"].toArray()).toJson()).contains("汽修"));
        QTRY_VERIFY(!panel->working());
        engine.documentText="本次实训以检查和记录为主。";
        panel->submitText("换个稳重点的风格，全文华文琥珀");
        QTRY_VERIFY(panel->lastMessageText().contains("STHupo"));
        QCOMPARE(engine.editorCommandCalls,0);
        QVERIFY(panel->clickCardAction("执行"));
        QTRY_COMPARE(engine.lastCommandName,"document.applyStyle");
        QCOMPARE(engine.lastCommandArguments["font"].toString(),"STHupo");
        engine.completeCommand(engine.lastCommandId,true,"已套用");
        QTRY_COMPARE(panel->lastMessageText(),"已套用风格");
        QCOMPARE(window.documentStyleId(),"official-classic");
    }

    void presentationWishAndRestyle()
    {
        ControlledEngine engine;
        engine.editorCommands << "slides.theme";
        engine.answerReads = true;
        engine.slidesValue = {{"count", 1}, {"slides", QJsonArray{QJsonObject{{"slide", 1}, {"title", ""}, {"body", QJsonArray{}}}}}};
        openoffice::MainWindow window(&engine);
        window.show();
        auto* panel = window.assistantBall();
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-shape.pptx"));
        action(window, "openDocumentAction")->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath, openoffice::DocumentKind::Presentation);
        QTRY_COMPARE(window.localAssistant()->documentKind(), QStringLiteral("presentation"));
        panel->expand();
        QTRY_COMPARE(panel->quickActionIds(), (QStringList{"slideDeckPrompt", "slideBeautify", "slideAddPrompt"}));
        panel->triggerQuickAction("slideDeckPrompt");
        QTRY_VERIFY(panel->lastMessageText().contains("主题"));
        panel->triggerQuickAction("slideAddPrompt");
        QTRY_VERIFY(panel->lastMessageText().contains("时间轴"));
        panel->triggerQuickAction("slideBeautify");
        QTRY_VERIFY(panel->lastMessageText().contains("演示文稿为空"));
        engine.slidesValue["slides"] = QJsonArray{QJsonObject{{"title", "工作汇报"}}};
        panel->triggerQuickAction("slideBeautify");
        QTRY_VERIFY(panel->lastMessageText().contains("浅色科技风"));
        QVERIFY(panel->clickCardAction("换个风格"));
        QTRY_VERIFY(panel->lastMessageText().contains("咨询高管风"));
        QCOMPARE(engine.editorCommandCalls, 0);
        QVERIFY(panel->clickCardAction("应用美化"));
        QTRY_COMPARE(engine.lastCommandName, QString("slides.theme"));
        QCOMPARE(engine.lastCommandArguments["palette"].toString(), "mckinseyExec");
        engine.completeCommand(engine.lastCommandId, true, "完成");
        QTRY_VERIFY(!panel->working());
        panel->submitText("换成深色发布会风");
        QTRY_VERIFY(panel->lastMessageText().contains("极夜瑞士极简") && panel->lastMessageText().contains("已读取"));
        QVERIFY(panel->clickCardAction("不要"));
        const QList<QPair<QString,QString>> cases{{"在最后加一页时间轴", "timeline"}, {"加一页双栏对比", "compare"}, {"加一页总结", "ending"}};
        for (const auto& item : cases) {
            panel->submitText(item.first);
            QTRY_VERIFY(panel->lastMessageText().contains("新增幻灯片"));
            QVERIFY(panel->clickCardAction("执行"));
            QTRY_COMPARE(engine.lastCommandArguments["layout"].toString(), item.second);
            QCOMPARE(engine.lastCommandName, "slide.add");
            engine.completeCommand(engine.lastCommandId, true, "完成");
            QTRY_VERIFY(!panel->working());
        }
        engine.slidesValue["slides"] = QJsonArray{QJsonObject{{"title", ""}, {"body", QJsonArray{}}}};
        panel->submitText("帮我做个工作汇报");
        QTRY_VERIFY(panel->lastMessageText().contains("汇报给谁看"));
        QVERIFY(panel->clickCardAction("按专业框架直接生成（缺项用【】留空）"));
        QTRY_VERIFY(panel->lastMessageText().contains("浅色科技风"));
        QVERIFY(panel->clickCardAction("换个风格"));
        QTRY_VERIFY(panel->lastMessageText().contains("咨询高管风"));
        QVERIFY(panel->clickCardAction("执行"));
        QTRY_COMPARE(engine.lastCommandArguments["layout"].toString(), QString("cover"));
        QVERIFY(engine.lastCommandArguments["replaceBlank"].toBool());
        QCOMPARE(engine.lastCommandArguments["style"].toString(), "mckinsey-exec");
        QVERIFY(engine.lastCommandArguments["subtitle"].toString().contains("待填"));
        engine.completeCommand(engine.lastCommandId, true, "完成");
        QTRY_VERIFY(!panel->working());
    }

    void slideConfirmationCards()
    {
        ControlledEngine engine;
        engine.editorCommands << "slides.theme" << "slide.insertShape" << "slide.insertTable" << "slide.styleElement";
        engine.answerReads = true;
        openoffice::MainWindow window(&engine);
        auto* panel = window.assistantBall();
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-shape.pptx"));
        action(window, "openDocumentAction")->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath, openoffice::DocumentKind::Presentation);
        QTRY_COMPARE(window.localAssistant()->documentKind(), QStringLiteral("presentation"));
        panel->expand();
        const QList<QPair<QString, QString>> cases{{"换成商务蓝配色", "slides.theme"}, {"在第 1 页插入一个圆角矩形", "slide.insertShape"}, {"把第 1 页标题改成 32 号加粗白色", "slide.styleElement"}};
        int calls = 0;
        for (const auto& item : cases) {
            panel->submitText(item.first);
            QTRY_VERIFY2(panel->lastMessageText().contains("可撤销"), qPrintable(item.first + " " + panel->lastMessageText()));
            QCOMPARE(engine.editorCommandCalls, calls);
            QPushButton* execute = nullptr;
            for (auto* b : panel->findChildren<QPushButton*>()) if (b->isEnabled() && b->text() == "执行") execute = b;
            QVERIFY(execute);
            execute->click();
            QCOMPARE(engine.lastCommandName, item.second);
            QCOMPARE(engine.editorCommandCalls, ++calls);
            engine.completeCommand(engine.lastCommandId, true, "已完成");
            QTRY_VERIFY(!panel->working());
        }
        panel->submitText("在第 2 页插入表格");
        QTRY_VERIFY(panel->lastMessageText().contains("rows"));
        QCOMPARE(engine.editorCommandCalls, calls);
        QCOMPARE(engine.readCalls, 0);
    }

    void compoundWordWishShowsOnePlanBeforeEditing_data()
    {
        QTest::addColumn<int>("tables");
        QTest::newRow("with-table") << 1;
        QTest::newRow("without-table") << 0;
    }

    void compoundWordWishShowsOnePlanBeforeEditing()
    {
        QFETCH(int, tables);
        ControlledEngine engine;
        engine.answerReads = true;
        engine.documentText = "年度报告";
        engine.outlineValue = {{"tables", tables}, {"blocks", QJsonArray{QJsonObject{{"id", "P1"}, {"text", engine.documentText}}}}};
        openoffice::MainWindow window(&engine);
        openFixture(window, engine, "text-table.docx");
        auto* panel = window.assistantBall();
        const auto before = panel->messageCount();
        panel->submitText("帮我把这篇文档弄好看点，加目录、页眉写‘年度报告’、加页码，再把表格做成三线表");
        QStringList expected{"format.paragraphs", "document.headerFooter"};
        if (tables) expected << "table.style";
        expected << "document.insertToc";
        QTRY_COMPARE(panel->correctionCount(), expected.size());
        QCOMPARE(panel->messageCount(), before + 2); // 一条用户消息和一张计划卡
        QCOMPARE(panel->lastMessageText().contains("当前文档无表格，已跳过三线表"), tables == 0);
        QCOMPARE(engine.editorCommandCalls, 0);
        QVERIFY(panel->clickCardAction("全部改正"));
        int calls = 0;
        for (const auto& command : expected) {
            ++calls;
            QTRY_COMPARE(engine.editorCommandCalls, calls);
            QCOMPARE(engine.lastCommandName, command);
            engine.completeCommand(engine.lastCommandId, true, "已完成");
        }
        QTRY_VERIFY(!panel->working());
        QCOMPARE(engine.editorCommandCalls, calls);
    }

    void wordLayoutConfirmationAndEngineArguments()
    {
        ControlledEngine engine;
        engine.answerReads = true;
        openoffice::MainWindow window(&engine);
        auto* panel = window.assistantBall();
        openFixture(window, engine, "text-table.docx");
        panel->expand();
        struct Case { QString request, name, preview; QJsonObject args; };
        const QJsonObject margins{{"orientation", "landscape"}, {"paperSize", "A4"}, {"marginTopCm", 2},
                                  {"marginBottomCm", 2}, {"marginLeftCm", 2}, {"marginRightCm", 2}};
        const QList<Case> cases{
            {"把文档分成两栏", "page.setup", "2 栏", {{"columns", 2}}},
            {"设成横向 A4，页边距上下左右 2 厘米", "page.setup", "右边距 2 厘米", margins},
            {"横向 A4 页边距 2 厘米", "page.setup", "横向", margins},
            {"加机密水印", "page.setup", "机密", {{"watermark", "机密"}}},
            {"去掉水印", "page.setup", "清除水印", {{"watermark", "none"}}},
            {"加上页眉‘年度报告’和自动页码", "document.headerFooter", "年度报告", {{"headerText", "年度报告"}, {"pageNumbers", true}}},
            {"加页眉和页码", "document.headerFooter", "自动页码", {{"pageNumbers", true}}},
            {"把第一张表格改成学术三线表", "table.style", "三线表", {{"table", 1}, {"preset", "threeLine"}}},
            {"表格改成三线表", "table.style", "三线表", {{"table", 1}, {"preset", "threeLine"}}},
            {"把第二张表格做成斑马纹", "table.style", "斑马纹", {{"table", 2}, {"preset", "zebra"}}},
            {"在开头插入目录", "document.insertToc", "自动目录", {{"position", "start"}}},
            {"插入分页符", "document.insertBreak", "分页符", {{"kind", "page"}}},
            {"在第二段后插入分割线", "document.insertRule", "分割线", {{"position", "afterParagraph"}, {"paragraph", 2}}},
            {"第一段加项目符号", "format.paragraphs", "项目符号", {{"paragraphs", "1"}, {"listType", "bullet"}}}
        };
        int calls = 0;
        for (const auto& item : cases) {
            panel->submitText(item.request);
            QTRY_VERIFY2(panel->lastMessageText().contains(item.preview), qPrintable(item.request + panel->lastMessageText()));
            QVERIFY(!panel->lastMessageText().contains("目前还不支持"));
            QCOMPARE(engine.editorCommandCalls, calls);
            QPushButton* execute = nullptr;
            for (auto* button : panel->findChildren<QPushButton*>())
                if (button->isEnabled() && button->text() == "执行") execute = button;
            QVERIFY(execute);
            execute->click();
            ++calls;
            QCOMPARE(engine.editorCommandCalls, calls);
            QCOMPARE(engine.lastCommandName, item.name);
            QCOMPARE(engine.lastCommandArguments, item.args);
            engine.completeCommand(engine.lastCommandId, true, "已完成");
            QTRY_VERIFY(!panel->working());
        }
        panel->submitText("插入脚注");
        QTRY_VERIFY(panel->lastMessageText().contains("请提供脚注或尾注的文字"));
        QCOMPARE(engine.editorCommandCalls, calls);
        QCOMPARE(engine.readCalls, 0);
    }

    void localLayoutAndStyleCardsWithoutModel()
    {
        ControlledEngine engine;
        engine.answerReads = true;
        engine.outlineValue = {{"blocks", QJsonArray{QJsonObject{{"id", "P1"}, {"text", QStringLiteral("中职专业学习与未来职业发展。")}}}}};
        openoffice::MainWindow window(&engine);
        auto* panel = window.findChild<openoffice::AssistantBall*>();
        openFixture(window, engine, "text-table.docx");
        panel->expand();
        panel->submitText(QStringLiteral("分成两栏"));
        QTRY_VERIFY(panel->lastMessageText().contains("分为 2 栏"));
        panel->submitText(QStringLiteral("优化样式"));
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("保留正文字体")));
        QVERIFY(window.localAssistant()->state() != openoffice::LocalAiState::Thinking);
    }

    void copyFeedbackButtonHolds2500msAndFadesOut()
    {
        QWidget anchor;
        openoffice::AssistantBall ball(&anchor);
        ball.showOutcome({QStringLiteral("selection.getText")},
            {true, {}, {}, {{QStringLiteral("text"), QCoreApplication::applicationName()}}});
        auto* copy = ball.findChild<QPushButton*>(QStringLiteral("assistantCopy"));
        QVERIFY(copy);
        const auto state = [&] { return copy->property("copyFeedbackState").toString(); };
        const QSize resting = copy->sizeHint();
        copy->click();
        QCOMPARE(state(), QStringLiteral("copied"));
        QTest::qWait(2010);
        QCOMPARE(state(), QStringLiteral("copied"));
        QTRY_COMPARE_WITH_TIMEOUT(state(), QStringLiteral("fading"), 760);
        QTRY_COMPARE_WITH_TIMEOUT(state(), QStringLiteral("idle"), 520);
        QCOMPARE(copy->sizeHint(), resting);
    }

    void reducedMotionSettingPersistsAndControlsHelper()
    {
        ScopedEnvironment env("OPEN_OFFICE_REDUCED_MOTION", "0");
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        auto* check = window.openAiSettings()->findChild<QCheckBox*>(QStringLiteral("settingsReducedMotion"));
        QVERIFY(check);
        for (bool reduced : {true, false}) {
            check->setChecked(reduced);
            QCOMPARE(openoffice::aiSettings().value(QStringLiteral("ui/reducedMotion")).toBool(), reduced);
            QCOMPARE(openoffice::art::prefersReducedMotion(), reduced);
        }
        openoffice::aiSettings().remove(QStringLiteral("ui/reducedMotion"));
    }

    void writingFeelSwitchesReachTheEditorAndAskAiOpensTheAssistant()
    {
        ScopedEnvironment env("OPEN_OFFICE_REDUCED_MOTION", "0");
        openoffice::aiSettings().remove(QStringLiteral("ui/writingFeel"));
        openoffice::aiSettings().remove(QStringLiteral("ui/reducedMotion"));
        openoffice::art::setReducedMotionPreference(false);
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        // The editor has the switches before any document opens: focus and typewriter
        // wait to be switched on, the rest is on.
        QVERIFY(!engine.writingFeels.isEmpty());
        QVERIFY(engine.writingFeels.last().typing && engine.writingFeels.last().toolbar
                && engine.writingFeels.last().markdown && engine.writingFeels.last().motion
                && !engine.writingFeels.last().reducedMotion);
        QVERIFY(!engine.writingFeels.last().focus && !engine.writingFeels.last().typewriter);

        openoffice::AiSettingsDialog* dialog = window.openAiSettings();
        const struct {
            const char* name;
            const char* key;
            bool openoffice::WritingFeel::*field;
            bool byDefault;
        } switches[] = {{"settingsWritingTyping", "ui/writingFeel/typing", &openoffice::WritingFeel::typing, true},
                        {"settingsWritingToolbar", "ui/writingFeel/toolbar", &openoffice::WritingFeel::toolbar, true},
                        {"settingsWritingMarkdown", "ui/writingFeel/markdown", &openoffice::WritingFeel::markdown, true},
                        {"settingsWritingFocus", "ui/writingFeel/focus", &openoffice::WritingFeel::focus, false},
                        {"settingsWritingTypewriter", "ui/writingFeel/typewriter", &openoffice::WritingFeel::typewriter, false},
                        {"settingsWritingMotion", "ui/writingFeel/motion", &openoffice::WritingFeel::motion, true}};
        for (const auto& item : switches) {
            auto* box = dialog->findChild<QCheckBox*>(QLatin1String(item.name));
            QVERIFY2(box, item.name);
            QCOMPARE(box->isChecked(), item.byDefault);
            box->setChecked(!item.byDefault);
            QCOMPARE(openoffice::aiSettings().value(QLatin1String(item.key)).toBool(), !item.byDefault);
            QCOMPARE(engine.writingFeels.last().*item.field, !item.byDefault);
            QCOMPARE(window.writingFeel().*item.field, !item.byDefault);
            box->setChecked(item.byDefault);
            QCOMPARE(engine.writingFeels.last().*item.field, item.byDefault);
        }
        // Reduced motion turns the editor's motion off too.
        auto* reduced = dialog->findChild<QCheckBox*>(QStringLiteral("settingsReducedMotion"));
        QVERIFY(reduced);
        reduced->setChecked(true);
        QVERIFY(engine.writingFeels.last().reducedMotion);
        reduced->setChecked(false);
        QVERIFY(!engine.writingFeels.last().reducedMotion);
        dialog->close();
        openoffice::aiSettings().remove(QStringLiteral("ui/writingFeel"));
        openoffice::aiSettings().remove(QStringLiteral("ui/reducedMotion"));

        // 问 AI: nothing to open without a document; with one the assistant comes back and opens.
        auto* ball = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        QVERIFY(ball);
        window.show();
        engine.askAssistant();
        QTest::qWait(30);
        QVERIFY(!ball->isVisible());
        openFixture(window, engine, "text-table.docx");
        QTRY_VERIFY(ball->isVisible());
        action(window, "assistantAction")->trigger(); // the person hid the ball
        QTRY_VERIFY(!ball->isVisible());
        engine.askAssistant();
        QTRY_VERIFY(ball->isVisible());
        QTRY_VERIFY(ball->expanded());
        QVERIFY(action(window, "assistantAction")->isChecked());
        const QJsonArray log = window.editorRequestLog();
        QVERIFY(std::any_of(log.begin(), log.end(), [](const QJsonValue& entry) {
            return entry.toObject().value(QStringLiteral("event")).toString() == QStringLiteral("assistant.fromEditor");
        }));
    }

    void createCardHoverFollowsMouseMovesWithoutEnter()
    {
        // The "+" plate fills with the accent while the card is under the mouse. A move over the
        // card must be enough even when Qt never delivered the enter (12-04: the third card
        // often stayed flat, and the pointer stayed an arrow), and a leave must still put it back.
        ScopedEnvironment env("OPEN_OFFICE_REDUCED_MOTION", "1");
        QWidget page; // the card sits in the window like on the home page, not as a window itself
        auto* card = new openoffice::CreateCard(openoffice::CreateCard::Kind::Presentation, QStringLiteral("新建演示"),
                                                QStringLiteral("清晰的结构与表达"), &page);
        card->resize(card->sizeHint());
        page.resize(card->size() + QSize(40, 40));
        card->move(20, 20);
        page.show();
        QWindow* handle = page.windowHandle();
        QVERIFY(handle);
        handle->setCursor(Qt::ArrowCursor); // what Qt leaves up when it skips the enter
        const QPoint plate(229, 144); // inside the "+" plate both resting and lifted, off the cross
        const auto plateColour = [&] { return card->grab().toImage().pixelColor(plate); };
        const QColor resting = plateColour();
        const QPointF inside(card->width() / 2.0, card->height() / 2.0);
        QMouseEvent move(QEvent::MouseMove, inside, card->mapToGlobal(inside), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(card, &move);
        const QColor hovered = plateColour();
        QVERIFY2(hovered != resting, qPrintable(hovered.name() + QStringLiteral(" == ") + resting.name()));
        QCOMPARE(handle->cursor().shape(), Qt::PointingHandCursor);
        QMouseEvent again(QEvent::MouseMove, inside, card->mapToGlobal(inside), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(card, &again);
        QCOMPARE(plateColour(), hovered);
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(card, &leave);
        QCOMPARE(plateColour(), resting);
    }

    void streamingReplyPreservesTextAndSettlesCleanly()
    {
        for (const QByteArray setting : {QByteArray("0"), QByteArray("1")}) {
            ScopedEnvironment env("OPEN_OFFICE_REDUCED_MOTION", setting);
            QWidget anchor;
            openoffice::AssistantBall ball(&anchor);
            ball.beginReply(QStringLiteral("本地 AI"));
            const QString prefix = QCoreApplication::applicationName();
            ball.appendReply(prefix);
            auto* body = ball.findChild<QLabel*>(QStringLiteral("assistantBody"));
            QVERIFY(body);
            QCOMPARE(body->text(), prefix);
            ball.appendReply(QStringLiteral("。"));
            const QString result = prefix + QStringLiteral("。");
            QCOMPARE(body->text(), result);
            QCOMPARE(ball.lastMessageText(), result);
            ball.endReply({}, true);
            QTest::qWait(160);
            auto* timer = body->findChild<QTimer*>(QStringLiteral("streamingRevealTimer"));
            QVERIFY(timer && !timer->isActive());
            QCOMPARE(body->text(), result);
            QCOMPARE(ball.lastMessageText(), result);
        }
    }

    void assistantBallArtRendersBothThemes()
    {
        // A preview of the real renderer for design review: large and toolbar
        // sizes on light and dark surfaces, idle and working.
        QImage image(760, 420, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        // Light tile uses a white page, the surface the ball floats over most.
        const QColor page = Qt::white;
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        const QColor surfaces[] = {page, QColor("#1C1C1E")};
        for (int dark = 0; dark < 2; ++dark) {
            const QRectF tile(20 + dark * 370, 20, 350, 380);
            painter.setPen(Qt::NoPen);
            painter.setBrush(surfaces[dark]);
            painter.drawPath(openoffice::art::continuousRoundedRect(tile, 28));
            const QRectF big(tile.center().x() - 90, tile.top() + 36, 180, 180);
            QPainterPath footprint;
            footprint.addEllipse(big.center(), 80, 80);
            openoffice::art::paintSoftShadow(painter, footprint, 22, QPointF(0, 16), QColor(0, 0, 0, dark ? 150 : 60));
            openoffice::art::paintBall(painter, big, 1.2, 0.0, dark);
            const QRectF ball(tile.left() + 70, tile.top() + 270, 58, 58);
            openoffice::art::paintBallPresence(painter, ball.center(), 29, 0.0, dark);
            openoffice::art::paintBall(painter, ball, 1.2, 0.0, dark);
            const QRectF working(tile.left() + 170, tile.top() + 270, 58, 58);
            openoffice::art::paintBallPresence(painter, working.center(), 29, 1.0, dark);
            openoffice::art::paintActivityArc(painter, working.center(), 35, 0.9, 1.0, dark);
            openoffice::art::paintBall(painter, working, 2.0, 1.0, dark);
            openoffice::art::paintBall(painter, QRectF(tile.left() + 270, tile.top() + 290, 18, 18), 1.2, 0.0, dark);
        }
        painter.end();
        // The light ball's core is bright and its petals are coloured.
        QVERIFY(qGray(image.pixel(195, 146)) > 200);
        QVERIFY(image.save(QStringLiteral("assistant-ball-preview.png")));
        QVERIFY(!openoffice::art::assistantIcon(18).pixmap(18, 18).isNull());
    }

    void assistantBallFollowsTheDocumentPageAndStaysWhereDropped()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        auto* ball = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        QVERIFY(ball);
        QVERIFY(ball->isWindow()); // floats above the embedded editor
        window.show();
        QTest::qWait(30);
        QVERIFY(!ball->isVisible()); // the home page has no document
        QVERIFY(action(window, "assistantAction")->isChecked());
        openFixture(window, engine, "text-table.docx");
        QTRY_VERIFY(ball->isVisible());
        auto* page = window.findChild<QWidget*>(QStringLiteral("editorHostPage"));
        const QRect area(page->mapToGlobal(QPoint(0, 0)), page->size());
        QVERIFY(area.contains(ball->geometry().center()));
        action(window, "homeAction")->trigger();
        QTRY_VERIFY(!ball->isVisible());
        action(window, "editorPageAction")->trigger();
        QTRY_VERIFY(ball->isVisible());

        // Free placement: dropped in the middle of the page, it stays there.
        const QPoint grip = ball->rect().center();
        const QPoint target = area.center();
        QTest::mouseMove(ball, grip);
        QTest::mousePress(ball, Qt::LeftButton, {}, grip);
        QTest::mouseMove(ball, grip + (target - ball->geometry().center()));
        QTest::mouseRelease(ball, Qt::LeftButton, {}, grip);
        QTRY_VERIFY((ball->geometry().center() - target).manhattanLength() <= 4);
        QVERIFY(!ball->expanded());

        // Dropped outside the page, it springs back inside its edge.
        QTest::mousePress(ball, Qt::LeftButton, {}, grip);
        QTest::mouseMove(ball, grip + QPoint(-3000, -3000));
        QTest::mouseRelease(ball, Qt::LeftButton, {}, grip);
        QTRY_VERIFY(area.contains(ball->geometry().center()));
        QVERIFY(ball->geometry().center().y() < area.center().y()); // stays near where it was let go
        // Near the top there is no room above: it opens downward, inside the page.
        ball->expand();
        QVERIFY(ball->expanded());
        QVERIFY(ball->geometry().top() >= area.top() - 60);
        ball->collapse();
        QTRY_VERIFY(!ball->expanded());

        action(window, "assistantAction")->trigger();
        QTRY_VERIFY(!ball->isVisible());
        action(window, "assistantAction")->trigger();
        QTRY_VERIFY(ball->isVisible());
        window.hide();
        QTRY_VERIFY(!ball->isVisible());
    }

    void assistantEditorCommandWaitsForEngineReport()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        QTemporaryDir journalFolder;
        QVERIFY(journalFolder.isValid());
        const QString journal = journalFolder.filePath(QStringLiteral("assistant-commands.jsonl"));
        window.setAssistantJournalPath(journal);
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));

        panel->submitText(QStringLiteral("/插入 你好 世界"));
        QCOMPARE(engine.editorCommandCalls, 0); // nothing is open yet
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("请先打开或新建文档")));

        openFixture(window, engine, "text-table.docx");
        panel->submitText(QStringLiteral("/插入 你好 世界"));
        QCOMPARE(engine.editorCommandCalls, 1);
        QCOMPARE(engine.lastCommandName, QStringLiteral("text.insert"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("text")).toString(), QStringLiteral("你好 世界"));
        QVERIFY(panel->working());
        const int before = panel->messageCount();
        engine.completeCommand(engine.lastCommandId + 1, true, QStringLiteral("stale")); // not ours
        QCoreApplication::processEvents();
        QVERIFY(panel->working());
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已插入 5 个字符。"));
        QTRY_VERIFY(!panel->working());
        QCOMPARE(panel->messageCount(), before + 1);
        QCOMPARE(panel->lastMessageText(), QStringLiteral("已插入 5 个字符。"));

        QFile log(journal);
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QList<QByteArray> lines = log.readAll().trimmed().split('\n');
        QCOMPARE(lines.size(), 2);
        const QJsonObject entry = QJsonDocument::fromJson(lines.last()).object();
        QCOMPARE(entry.value(QStringLiteral("command")).toString(), QStringLiteral("text.insert"));
        QCOMPARE(entry.value(QStringLiteral("source")).toString(), QStringLiteral("user"));
        QVERIFY(entry.value(QStringLiteral("ok")).toBool());
        QVERIFY(!lines.last().contains("你好")); // metadata only, never the text
    }

    void assistantRefusesOverlapAndReportsEngineRefusal()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        openFixture(window, engine, "text-table.docx");
        window.runAssistantCommand({QStringLiteral("edit.undo"), {}, openoffice::CommandSource::External});
        QCOMPARE(engine.editorCommandCalls, 1);
        window.runAssistantCommand({QStringLiteral("edit.redo"), {}, openoffice::CommandSource::External});
        QCOMPARE(engine.editorCommandCalls, 1);
        QCOMPARE(panel->lastMessageText(), QStringLiteral("上一条命令还在执行。"));
        engine.completeCommand(engine.lastCommandId, false, QStringLiteral("没有可撤销的操作。"));
        QTRY_VERIFY(!panel->working());
        QCOMPARE(panel->lastMessageText(), QStringLiteral("没有可撤销的操作。"));

        engine.acceptRequests = false;
        window.runAssistantCommand({QStringLiteral("selection.getText"), {}, openoffice::CommandSource::User});
        QCOMPARE(panel->lastMessageText(), QStringLiteral("test command request"));
        QVERIFY(!panel->working());
        window.runAssistantCommand({QStringLiteral("text.insert"), {}, openoffice::CommandSource::Assistant});
        QCOMPARE(engine.editorCommandCalls, 2); // schema failure never reaches the engine
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("text")));
    }

    void wordFormattingScriptsCoverTablesInOneEdit()
    {
        const auto script = [](const QByteArray& name) {
            QFile file(QStringLiteral(PROJECT_SOURCE_DIR "/app/engine/scripts/") + QString::fromLatin1(name) + QStringLiteral(".js"));
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        const auto helpers = script("helpers/edit")+script("helpers/document");
        QByteArray js = R"JS(
const assert = require('node:assert/strict');
function run(command, args, whole, expected, tableOnly=false, partial=false) {
  let edits=0,ends=0,replyCount=0;
  const touched=new Set(),layouts=new Set();
  const range=id=>({SetFontFamily(name){assert.equal(name,'STHupo');touched.add(id)},
    SetFontSize(){},SetBold(){},SetColor(){}});
  const para=id=>({GetClassType:()=> 'paragraph',GetRange:()=>range(id),GetText:()=>id,GetStyle:()=>null,
    GetParaPr:()=>({SetSpacingLine(){layouts.add(id)},SetSpacingAfter(){},SetIndFirstLine(){}}),SetJc(){}});
  const table=id=>({GetClassType:()=> 'table',GetRowsCount:()=>2,GetRow:i=>({GetCellsCount:()=>2,
    GetCell:j=>({SetShd(){},GetContent:()=>({GetRange:()=>range(id+i+j),GetAllParagraphs:()=>[para(id+i+j)]})})})});
  const blocks=tableOnly?[table('T')]:[table('M'),para('P1'),table('T'),para('P2'),table('C')];
  if(partial)blocks[2].Table={Selection:{Use:true,Data:[{Row:0,Cell:1},{Row:1,Cell:1}]}};
  const doc={GetElementsCount:()=>blocks.length,GetElement:i=>blocks[i],
    GetRangeBySelect:()=>({...range('selection'),GetText:()=> '选区',GetAllParagraphs:()=>whole?[para('P1'),para('P2')]:partial?[]:[para('P1')]})};
  const B={GetDocument:()=>doc},logic={IsSelectedAll:()=>whole,Selection:{StartPos:partial?2:1,EndPos:partial?2:1}};
  const api={runBuilderScript(fn){edits++;fn()},_beforeEvalCommand(){},_afterEvalCommand(fn){fn()},onEndBuilderScript(fn){ends++;fn()}};
  const AscCommon={History:{Is_LastPointEmpty:()=>false}};
  command(B,logic,api,AscCommon,{font:'STHupo',lineHeight:1.5,...args},(ok,code,v)=>{assert.ok(ok,code+JSON.stringify(v));replyCount++});
  assert.deepEqual([edits,ends,replyCount],[1,1,1]);
  let ids=expected.flatMap(id=>['M','T','C'].includes(id)?['00','01','10','11'].map(s=>id+s):[id]);
  assert.deepEqual(touched,new Set(ids));
  assert.deepEqual(layouts,new Set(ids.filter(id=>id!=='selection')));
}
)JS";
        for (const auto& entry : QList<QPair<QByteArray,QByteArray>>{{"paragraphs","document/format_paragraphs"},
                {"selection","document/format_selection"},{"theme","document/apply_style"}}) {
            const auto body=script(entry.second);
            QVERIFY(!body.isEmpty());
            js += "function "+entry.first+"(B,logic,api,AscCommon,args,reply){\n"+helpers+body+"\n}\n";
        }
        js += R"JS(
const all=['M','P1','T','P2','C'];
run(paragraphs,{paragraphs:'all'},false,all);
run(paragraphs,{paragraphs:'all',includeTables:false},false,['P1','P2']);
run(paragraphs,{paragraphs:'1'},false,['P1']);
run(paragraphs,{paragraphs:'1',includeTables:true},false,['P1','M','T','C']);
run(paragraphs,{paragraphs:'all'},false,['T'],true);
run(selection,{},true,['selection',...all]);
run(selection,{},false,['selection','P1']);
run(selection,{},false,['selection','T01','T11'],false,true);
run(theme,{headingFont:'STHupo',bodyFont:'STHupo',bodySize:12,titleSize:20,ink:'#111111',text:'#222222'},false,all);
)JS";
        QProcess node;
        node.start("node",{"-"});
        QVERIFY(node.waitForStarted());
        node.write(js);
        node.closeWriteChannel();
        QVERIFY(node.waitForFinished(15000));
        QCOMPARE(node.exitStatus(),QProcess::NormalExit);
        QVERIFY2(node.exitCode()==0,node.readAllStandardError().constData());
    }

    void wordDesignBatchConfirmation()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model("fake-qwen3:test", 1.2, "qwen3", {"completion", "tools"})});
        const auto batch = FakeOllama::batch({{"format_paragraphs", {{"paragraphs", "all"}, {"font", "宋体"}}},
                                              {"page_setup", {{"pageBackground", "#FAF7F0"}}}});
        fake.chats = {batch, FakeOllama::chat({"已完成"}), batch, batch, FakeOllama::chat({"已停止修改"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.documentText = "排版说明";
        engine.outlineValue = {{"blocks", QJsonArray{QJsonObject{{"id", "P1"}, {"text", engine.documentText}}}}};
        openoffice::MainWindow window(&engine);
        auto* panel = window.assistantBall();
        openFixture(window, engine, "text-table.docx");
        panel->expand();
        QTRY_COMPARE(window.localAssistant()->state(), openoffice::LocalAiState::Ready);
        QTRY_VERIFY(!panel->working());
        panel->triggerQuickAction("beautify");
        QTRY_VERIFY(panel->lastMessageText().contains("1. ") && panel->lastMessageText().contains("2. "));
        QCOMPARE(fake.chatRequests().size(), 1);
        QVERIFY(panel->clickCardAction("全部执行"));
        QTRY_COMPARE(engine.lastCommandName, "format.paragraphs");
        QCOMPARE(engine.lastCommandArguments["font"].toString(), "SimSun");
        engine.completeCommand(engine.lastCommandId, true, "已设置字体");
        QTRY_COMPARE(engine.lastCommandName, "page.setup");
        QCOMPARE(engine.lastCommandArguments["pageBackground"].toString(), "#FAF7F0");
        QCOMPARE(fake.chatRequests().size(), 1);
        engine.completeCommand(engine.lastCommandId, true, "已设置底色");
        QTRY_COMPARE(fake.chatRequests().size(), 2);
        QTRY_VERIFY(!window.assistantBusy());
        panel->triggerQuickAction("beautify");
        QTRY_VERIFY(window.localAssistant()->awaitingTools());
        panel->requestStop();
        QTRY_VERIFY(!window.assistantBusy());
        QVERIFY(window.localAssistant()->conversation().last().toObject()["content"].toString().contains("not_run"));
        panel->triggerQuickAction("beautify");
        QTRY_VERIFY(window.localAssistant()->awaitingTools());
        panel->submitText("先停止修改");
        QTRY_COMPARE(fake.chatRequests().size(), 5);
        QTRY_VERIFY(!window.assistantBusy());
        const auto messages = fake.chatRequests().last()["messages"].toArray();
        QCOMPARE(messages.last().toObject()["content"].toString(), "先停止修改");
        for (int i = 2; i <= 3; ++i)
            QVERIFY(messages.at(messages.size() - i).toObject()["content"].toString().contains("not_run"));
    }

    void agentFirstWordFontAndTableCursor()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model("fake-qwen3:test",1.2,"qwen3",{"completion","tools"})});
        fake.chats = {FakeOllama::chat({},"format_paragraphs",{{"paragraphs","all"},{"font","华文琥珀"}}),
                      FakeOllama::chat({"已修改全文"}),FakeOllama::chat({},"format_selection",{{"font","华文琥珀"}}),
                      FakeOllama::chat({"已修改选区"}),FakeOllama::chat({},"text_insert",
                        {{"text","# 番茄炒蛋工作报告\n\n准备番茄和鸡蛋。"},{"format","markdown"},{"style","none"},
                         {"font","华文琥珀"},{"fontSize",10.5},{"firstLineIndentChars",2},{"lineHeight",1.5},{"position","after"}}),
                      FakeOllama::chat({"已插入报告"}),
                      FakeOllama::chat({},"document_applyStyle",{{"style","fresh-green"},{"font","华文琥珀"}}),
                      FakeOllama::chat({"已套用风格"}),
                      FakeOllama::chat({},"text_insert",{{"text","替换后的正文"},{"format","plain"},{"style","none"},
                                                       {"font","华文琥珀"},{"position","replaceDocument"}}),
                      FakeOllama::chat({"已替换全文"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL",fake.url());
        ControlledEngine engine;
        engine.answerReads=true;
        engine.documentText=engine.selectionText=QString("选区正文。").repeated(184).left(918);
        engine.outlineValue={{"tables",1},{"paragraphs",1},{"cursor",QJsonObject{{"table",1},{"row",1},{"column",1}}},
                             {"blocks",QJsonArray{QJsonObject{{"id","T1"}},QJsonObject{{"id","P1"}}}}};
        openoffice::MainWindow window(&engine);
        auto* panel=window.assistantBall();
        openFixture(window,engine,"text-table.docx");
        panel->expand();
        QTRY_COMPARE(window.localAssistant()->state(),openoffice::LocalAiState::Ready);
        QTRY_VERIFY(!panel->working());
        const QStringList requests{"字体都改为华文琥珀","把选中的字体改成华文琥珀","做一份关于番茄炒蛋的工作报告，全文华文琥珀",
                                   "全文用清新绿风格，保留华文琥珀","用“替换后的正文”替换全文，华文琥珀，不套风格"};
        const QStringList commands{"format.paragraphs","format.selection","text.insert","document.applyStyle","text.insert"};
        QSignalSpy cards(panel,&openoffice::AssistantBall::cardShown);
        for (int i=0;i<requests.size();++i) {
            cards.clear();
            panel->submitText(requests[i]);
            QTRY_VERIFY(!cards.isEmpty() && panel->lastMessageText().contains("STHupo"));
            QCOMPARE(fake.chatRequests().size(),2*i+1);
            const auto messages=fake.chatRequests().last()["messages"].toArray();
            QCOMPARE(messages.last().toObject()["content"].toString(),requests[i]);
            const auto context=messages.first().toObject()["content"].toString();
            QVERIFY(context.contains("918") && context.contains(engine.selectionText));
            QVERIFY(context.contains("P1") && context.contains("T1") && context.contains("\"table\":1"));
            for (const auto& card : cards) QVERIFY(!card.first().toString().contains("修改表格"));
            QCOMPARE(engine.editorCommandCalls,i);
            const auto preview=panel->lastMessageText();
            QVERIFY(panel->clickCardAction("执行"));
            QTRY_COMPARE(engine.editorCommandCalls,i+1);
            QCOMPARE(engine.lastCommandName,commands[i]);
            const auto args=engine.lastCommandArguments;
            QCOMPARE(args["font"].toString(),"STHupo");
            if (!i) QCOMPARE(args["paragraphs"].toString(),"all");
            if (i==2) {
                const auto html=args["html"].toString();
                QVERIFY(html.contains("STHupo") && html.contains("10.5pt") && html.contains("line-height:1.5"));
                QVERIFY(!html.contains("data-oo-style") && !html.contains("<table") && preview.endsWith(html));
                QCOMPARE(args["position"].toString(),"after");
            } else if (i==3) {
                QCOMPARE(args["style"].toString(),"fresh-green");
            } else if (i==4) {
                QCOMPARE(args["position"].toString(),"replaceDocument");
                const auto html=args["html"].toString();
                QVERIFY(preview.contains("将覆盖现有内容") && preview.endsWith(html));
                QVERIFY(html.contains("STHupo") && !html.contains("data-oo-style"));
            }
            engine.completeCommand(engine.lastCommandId,true,"完成");
            QTRY_VERIFY(!panel->working());
        }
    }

    void externalCreateProtectsUnsavedDocument()
    {
        using namespace openoffice;
        ControlledEngine engine;
        MainWindow window(&engine);
        openFixture(window,engine,"text-table.docx");
        engine.documentText = "这是一段测试正文。";
        engine.changeModified(true);
        const auto previous = window.openedDocumentPath();
        CommandOutcome result;
        AssistantCommand create{"document.create",{{"kind","text"}},CommandSource::External};
        window.runExternalCommand(create,[&](const auto& reply){result=reply;});
        QCOMPARE(result.code,"unsaved_changes");
        QVERIFY(!result.ok && result.message.contains("discardChanges") && !result.message.contains("已新建"));
        QCOMPARE(engine.createCalls,0);
        QCOMPARE(window.openedDocumentPath(),previous);
        QVERIFY(engine.documentModified());
        QCOMPARE(engine.documentText,"这是一段测试正文。");
        create.arguments["discardChanges"] = true;
        QVERIFY(!validateCommand({create.name,create.arguments,CommandSource::Assistant}).ok);
        window.runExternalCommand(create,[&](const auto& reply){result=reply;});
        QCOMPARE(engine.createCalls,1);
        QVERIFY(engine.lastReplaceDiscard);
        engine.changeModified(false);
        engine.complete(engine.lastId,EngineOperation::Create,true,{});
        QTRY_VERIFY(result.ok);
    }

    void homeDraftContinuesOnCreatedDocument()
    {
        using namespace openoffice;
        FakeOllama fake;
        fake.running({FakeOllama::model("fake-qwen3:test",1.2,"qwen3",{"completion","tools"})});
        const QString request="新建一个 Word 文档，写一份第三季度销售部复盘报告";
        fake.chats={FakeOllama::chat({"好的，先新建文字文档。"},"document_create",{{"kind","text"}}),
                    // 续发轮次若模型再调 document_create，程序必须直接回执 already_created 阻止第二份空白文档。
                    FakeOllama::chat({},"document_create",{{"kind","text"}}),
                    FakeOllama::chat({},"text_insert",{{"text","# 季度复盘报告\n\n【待填：当前进展】"},{"format","markdown"}}),
                    FakeOllama::chat({"已写入季度复盘报告初稿。"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL",fake.url());
        ControlledEngine engine;
        engine.answerReads=true;
        MainWindow window(&engine);
        window.show();
        auto* panel=window.assistantBall();
        panel->expand();
        QTRY_COMPARE(window.localAssistant()->state(),LocalAiState::Ready);
        QTRY_VERIFY(!panel->working());
        panel->submitText(request);
        QTRY_VERIFY(panel->lastMessageText().contains("新建文档"));
        QVERIFY(panel->clickCardAction("执行"));
        QTRY_COMPARE(engine.createCalls,1);
        QCOMPARE(fake.chatRequests().size(),1);
        engine.complete(engine.lastId,EngineOperation::Create,true,{});
        QTRY_COMPARE(fake.chatRequests().size(),3);
        QTRY_VERIFY(panel->lastMessageText().contains("【待填：当前进展】"));
        QVERIFY(window.documentOpened());
        QCOMPARE(engine.createCalls,1);
        QVERIFY(panel->clickCardAction("执行"));
        QTRY_COMPARE(engine.lastCommandName,QString("text.insert"));
        engine.completeCommand(engine.lastCommandId,true,"已插入");
        QTRY_VERIFY(!panel->working());
        QCOMPARE(engine.createCalls,1);
    }

    void homeScreenDraftOffersCreateAndInsert()
    {
        using namespace openoffice;
        FakeOllama fake;
        fake.running({FakeOllama::model("fake-qwen3:test",1.2,"qwen3",{"completion","tools"})});
        const QString draft="# 季度复盘报告\n\n一、核心成果\n本季度按计划推进关键项目落地。\n\n二、下阶段计划\n【待填：重点事项】";
        fake.chats={
            FakeOllama::chat({"请先告诉我以下信息：\n这份报告面向哪些读者？\n需要包含哪些数据指标？\n有字数要求吗？"}),
            FakeOllama::chat({draft})
        };
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL",fake.url());
        ControlledEngine engine;
        engine.answerReads=true;
        MainWindow window(&engine);
        window.show();
        auto* panel=window.assistantBall();
        panel->expand();
        QTRY_COMPARE(window.localAssistant()->state(),LocalAiState::Ready);
        QTRY_VERIFY(!panel->working());
        // 1. 首页反问时不给“新建文档并写入”按钮。
        panel->submitText("帮我写一份季度复盘报告");
        QTRY_VERIFY(panel->lastMessageText().contains("有字数要求吗"));
        QTRY_VERIFY(!panel->working());
        QVERIFY(!panel->clickCardAction("新建文档并写入"));
        // 2. 首页直接成稿时给出“新建文档并写入”按钮，点击后新建 1 份文档并自动写入成稿。
        panel->submitText("帮我写一份季度复盘报告，专业稳重一点");
        QTRY_VERIFY(panel->lastMessageText().contains("【待填：重点事项】"));
        QTRY_VERIFY(!panel->working());
        QVERIFY(panel->clickCardAction("新建文档并写入"));
        QTRY_COMPARE(engine.createCalls,1);
        engine.complete(engine.lastId,EngineOperation::Create,true,{});
        QTRY_COMPARE(engine.lastCommandName,QString("text.insert"));
        QVERIFY(engine.lastCommandArguments["text"].toString().contains("核心成果"));
        engine.completeCommand(engine.lastCommandId,true,"已插入");
        QTRY_VERIFY(!panel->working());
    }

    void beautifyLimitsParagraphSpacingBeforeConfirmation()
    {
        using namespace openoffice;
        FakeOllama fake;
        fake.running({FakeOllama::model("fake-qwen3:test",1.2,"qwen3",{"completion","tools"})});
        fake.chats={FakeOllama::chat({},"format_paragraphs",{{"paragraphs","all"},{"font","SimSun"},{"style","normal"},
                        {"includeTables",true},{"lineHeight",2.6},{"spaceBefore",24}}),
                    FakeOllama::chat({"已将全文调整为 2.6 倍行距、段前 24 磅。"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL",fake.url());
        ControlledEngine engine;
        engine.answerReads=true;
        engine.documentText="季度复盘报告\n这是一段测试正文。";
        MainWindow window(&engine);
        openFixture(window,engine,"text-table.docx");
        auto* panel=window.assistantBall();
        panel->expand();
        QTRY_COMPARE(window.localAssistant()->state(),LocalAiState::Ready);
        QTRY_VERIFY(!panel->working());
        panel->triggerQuickAction("beautify");
        QTRY_VERIFY(panel->lastMessageText().contains("2"));
        QVERIFY(!panel->lastMessageText().contains("2.6"));
        QVERIFY(panel->clickCardAction("执行"));
        QTRY_COMPARE(engine.lastCommandName,QString("format.paragraphs"));
        QCOMPARE(engine.lastCommandArguments["lineHeight"].toDouble(),2.0);
        QCOMPARE(engine.lastCommandArguments["spaceBefore"].toInt(),12);
        engine.completeCommand(engine.lastCommandId,true,"已调整。");
        QTRY_VERIFY(!panel->working());
        // 模型若仍按未夹紧的 2.6 回复，程序自动补齐实际执行参数，确保回复与存盘一致。
        QTRY_VERIFY(panel->lastMessageText().contains("实际执行：行距 2.0 倍，段前距 12 磅"));
    }

    void beautifyOutlineDegradationOffersUndo()
    {
        using namespace openoffice;
        FakeOllama fake;
        fake.running({FakeOllama::model("fake-qwen3:test",1.2,"qwen3",{"completion","tools"})});
        fake.chats={FakeOllama::chat({},"format_paragraphs",{{"paragraphs","all"},{"font","SimSun"},{"lineHeight",1.5}}),
                    FakeOllama::chat({"已美化排版。"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL",fake.url());
        ControlledEngine engine;
        engine.answerReads=true;
        engine.documentText="标题一\n正文段落\n标题二\n更多正文";
        engine.outlineValue=QJsonObject{
            {"blocks",QJsonArray{
                QJsonObject{{"id","P1"},{"style","Heading 1"},{"text","标题一"}},
                QJsonObject{{"id","P2"},{"style","Normal"},{"text","正文段落"}},
                QJsonObject{{"id","P3"},{"style","Heading 2"},{"text","标题二"}}
            }},
            {"paragraphs",3},{"tables",0},{"pages",3},{"truncated",false}
        };
        MainWindow window(&engine);
        window.show();
        openFixture(window,engine,"text-table.docx");
        auto* panel=window.assistantBall();
        panel->expand();
        QTRY_COMPARE(window.localAssistant()->state(),LocalAiState::Ready);
        QTRY_VERIFY(!panel->working());
        // 放宽触发条件：用户自己输入“帮我美化一下排版”也能触发美化保护与执行前后大纲核对。
        panel->submitText("帮我美化一下排版");
        QTRY_VERIFY2(panel->lastMessageText().contains("1.5"), qPrintable("reqs=" + QString::number(fake.chatRequests().size()) + " msg=" + panel->lastMessageText()));
        QVERIFY(panel->clickCardAction("执行"));
        QTRY_COMPARE(engine.lastCommandName,QString("format.paragraphs"));
        // 模拟美化后标题全部退化为 Normal 且页数膨胀到 6 页。
        engine.outlineValue=QJsonObject{
            {"blocks",QJsonArray{
                QJsonObject{{"id","P1"},{"style","Normal"},{"text","标题一"}},
                QJsonObject{{"id","P2"},{"style","Normal"},{"text","正文段落"}},
                QJsonObject{{"id","P3"},{"style","Normal"},{"text","标题二"}}
            }},
            {"paragraphs",3},{"tables",0},{"pages",6},{"truncated",false}
        };
        engine.completeCommand(engine.lastCommandId,true,"已设置 3 段的格式。");
        QTRY_VERIFY(panel->lastMessageText().contains("标题数量从 2 个变为 0 个"));
        QVERIFY(panel->lastMessageText().contains("页数从 3 页增加到 6 页"));
        QVERIFY(panel->clickCardAction("撤销"));
        QTRY_COMPARE(engine.lastCommandName,QString("edit.undo"));
        engine.completeCommand(engine.lastCommandId,true,"已撤销");
    }

    void shortChatDraftAndNumbers()
    {
        using namespace openoffice;
        FakeOllama fake;
        fake.running({FakeOllama::model("fake-qwen3:test",1.2,"qwen3",{"completion","tools"})});
        const QString leave="请假条\n\n尊敬的老师：\n\n因【待填：请假原因】，现申请自【待填：开始时间】至【待填：结束时间】请假。请假期间的学习安排将另行确认，恳请批准。\n\n申请人：\n日期：";
        const QString memo="# 备忘录\n\n28.5 元/单、去年同期 24.6 元/单";
        fake.chats={FakeOllama::chat({leave}),FakeOllama::chat({memo}),
                    FakeOllama::chat({"请先告诉我以下信息：\n这份总结面向哪些读者？\n您最希望突出哪几项工作成果？\n是否有字数和格式要求？"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL",fake.url());
        ControlledEngine engine;
        engine.answerReads=true;
        engine.documentText="这是一段测试正文。";
        MainWindow window(&engine);
        window.show();
        openFixture(window,engine,"text-table.docx");
        auto* panel=window.assistantBall();
        panel->expand();
        QTRY_COMPARE(window.localAssistant()->state(),LocalAiState::Ready);
        QTRY_VERIFY(!panel->working());
        panel->submitText("请假条");
        QTRY_COMPARE(panel->lastMessageText(),leave);
        QTRY_VERIFY(!panel->working());
        QPushButton* first=nullptr;
        for (auto* b:panel->findChildren<QPushButton*>()) if (b->text()=="插入文档") first=b;
        QVERIFY(first && first->isEnabled());
        panel->submitText("备忘录");
        QVERIFY(!first->isEnabled());
        QTRY_VERIFY(panel->lastMessageText().contains("原文未提供的新数字"));
        QVERIFY(panel->lastMessageText().contains("28.5 元"));
        engine.documentText="去年同期 24.6 元/单";
        QVERIFY(panel->clickCardAction("插入文档"));
        QTRY_COMPARE(engine.lastCommandName,QString("text.insert"));
        QCOMPARE(engine.lastCommandArguments["text"].toString(),memo);
        QVERIFY(panel->lastMessageText().contains("28.5 元") && !panel->lastMessageText().contains("24.6 元"));
        engine.completeCommand(engine.lastCommandId,true,"已插入");
        QTRY_VERIFY(!panel->working());
        panel->submitText("帮我写一份季度复盘报告，专业稳重一点");
        QTRY_VERIFY(panel->lastMessageText().contains("是否有字数和格式要求"));
        QVERIFY(!panel->clickCardAction("插入文档"));
        QVERIFY(!panel->clickCardAction("替换全文"));
        QCOMPARE(engine.editorCommandCalls,1);
    }

    void localAiChangesTheDocumentOnlyAfterConfirmation()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                        {QStringLiteral("completion"), QStringLiteral("tools")})});
        fake.chats = {FakeOllama::chat({QStringLiteral("好的。")}, QStringLiteral("text_insert"),
                                       {{QStringLiteral("text"), QStringLiteral("会议纪要")}}),
                      FakeOllama::chat({QStringLiteral("已经插入。")}),
                      FakeOllama::chat({}, QStringLiteral("text_insert"), {{QStringLiteral("text"), QStringLiteral("不要的")}}),
                      FakeOllama::chat({QStringLiteral("好的，没有插入。")})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.documentText = QStringLiteral("本周五在三楼开会。");
        openoffice::MainWindow window(&engine);
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        openFixture(window, engine, "text-table.docx");
        const auto button = [panel](const QString& text) -> QPushButton* {
            QPushButton* found = nullptr; // the newest card's button with this text
            for (QPushButton* candidate : panel->findChildren<QPushButton*>())
                if (candidate->text() == text && candidate->isEnabled()) found = candidate;
            return found;
        };

        panel->submitText(QStringLiteral("插入会议纪要四个字"));
        QTRY_VERIFY(button(QStringLiteral("执行")) != nullptr);
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("会议纪要")));
        QCOMPARE(engine.editorCommandCalls, 0); // proposed, not done
        const QString system = fake.chatRequests().first().value(QStringLiteral("messages")).toArray().first().toObject()
                                   .value(QStringLiteral("content")).toString();
        QVERIFY(system.contains(QStringLiteral("text-table.docx")));
        QVERIFY(system.contains(QStringLiteral("本周五在三楼开会。"))); // the model sees the real document
        QVERIFY(engine.readCalls >= 2);
        button(QStringLiteral("执行"))->click();
        QCOMPARE(engine.editorCommandCalls, 1);
        QCOMPARE(engine.lastCommandName, QStringLiteral("text.insert"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("text")).toString(), QStringLiteral("会议纪要"));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已插入 4 个字符。"));
        QTRY_COMPARE(panel->lastMessageText(), QStringLiteral("已经插入。"));
        QTRY_VERIFY(!panel->working());

        panel->submitText(QStringLiteral("再插入点别的"));
        QTRY_VERIFY(button(QStringLiteral("不要")) != nullptr);
        button(QStringLiteral("不要"))->click();
        QTRY_COMPARE(panel->lastMessageText(), QStringLiteral("好的，已取消该操作，文档没有改动。"));
        QCOMPARE(engine.editorCommandCalls, 1); // declined: the engine never saw it
        QTRY_VERIFY(!panel->working());
        QCOMPARE(fake.chatRequests().size(), 3);
        QCOMPARE(fake.chats.size(), 1); // “不要”不再把拒绝交给模型解释
    }

    void quickActionsReworkSelectionProofreadAndDraft()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                        {QStringLiteral("completion"), QStringLiteral("tools")})});
        const QJsonObject corrections{{QStringLiteral("corrections"), QJsonArray{
            QJsonObject{{QStringLiteral("original"), QStringLiteral("按排")}, {QStringLiteral("corrected"), QStringLiteral("安排")},
                        {QStringLiteral("reason"), QStringLiteral("错别字")}},
            QJsonObject{{QStringLiteral("original"), QStringLiteral("不在文中")}, {QStringLiteral("corrected"), QStringLiteral("x")},
                        {QStringLiteral("reason"), QStringLiteral("模型编的")}}}}};
        fake.chats = {FakeOllama::chat({QStringLiteral("以下是润色后的文字：\n"), QStringLiteral("请大家准时参加会议。")}),
                      FakeOllama::chat({QString::fromUtf8(QJsonDocument(corrections).toJson(QJsonDocument::Compact))}),
                      FakeOllama::chat({QStringLiteral("# 通知\n\n请于【时间】到三楼参加安全会。")}),
                      FakeOllama::chat({QStringLiteral(R"({"style":"official-classic"})")})};
        openoffice::saveStyleProfile({}); // what the style profile learns here starts from nothing
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.selectionText = QStringLiteral("大家要准时来开会");
        engine.documentText = QStringLiteral("请按排好时间。\n大家要准时来开会");
        openoffice::MainWindow window(&engine);
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        openFixture(window, engine, "text-table.docx");
        const auto button = [panel](const QString& text) -> QPushButton* {
            QPushButton* found = nullptr;
            for (QPushButton* candidate : panel->findChildren<QPushButton*>())
                if (candidate->text() == text && candidate->isEnabled()) found = candidate;
            return found;
        };

        // Opening the ball finds the local AI, reads the selection and offers rework.
        panel->expand();
        QTRY_VERIFY(panel->quickActionIds().contains(QStringLiteral("polish")));
        QCOMPARE(panel->quickContext(), QString("已选 %1 字").arg(engine.selectionText.size()));
        panel->triggerQuickAction(QStringLiteral("polish"));
        QTRY_VERIFY(button(QStringLiteral("替换原文")) != nullptr);
        QCOMPARE(panel->lastMessageText(), QStringLiteral("请大家准时参加会议。")); // the intro line is gone
        const QJsonObject polish = fake.chatRequests().first();
        QVERIFY(!polish.contains(QStringLiteral("tools"))); // one answer, no tool round trip
        QVERIFY(polish.value(QStringLiteral("messages")).toArray().last().toObject().value(QStringLiteral("content"))
                    .toString().contains(QStringLiteral("大家要准时来开会")));
        QCOMPARE(engine.editorCommandCalls, 0); // nothing changes before the person chooses
        button(QStringLiteral("替换原文"))->click();
        // A quiet read of the selection may still be running; the replacement waits its turn.
        QTRY_COMPARE(engine.editorCommandCalls, 1);
        QCOMPARE(engine.lastCommandName, QStringLiteral("selection.replace"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("text")).toString(), QStringLiteral("请大家准时参加会议。"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("expected")).toString(), QStringLiteral("大家要准时来开会"));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已替换选中的文字，可以撤销。"));
        QTRY_VERIFY(!panel->working());

        // Proofreading offers only fixes that exist in the document.
        engine.selectionText.clear();
        panel->triggerQuickAction(QStringLiteral("proofread"));
        QTRY_COMPARE(panel->correctionCount(), 1);
        QVERIFY(fake.chatRequests().at(1).value(QStringLiteral("format")).isObject()); // structured answer
        button(QStringLiteral("改"))->click();
        QTRY_COMPARE(engine.editorCommandCalls, 2); // after a quiet read that may still be running
        QCOMPARE(engine.lastCommandName, QStringLiteral("document.replaceText"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("find")).toString(), QStringLiteral("按排"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("replace")).toString(), QStringLiteral("安排"));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已替换 1 处，可以撤销。"));
        const auto marked = [panel] {
            for (QPushButton* candidate : panel->findChildren<QPushButton*>())
                if (candidate->text() == QStringLiteral("✓ 已改") && !candidate->isEnabled()) return true;
            return false;
        };
        QTRY_VERIFY(marked()); // the fix is marked done and cannot be applied twice

        // Drafting: pick the kind, type a few words, insert with real formatting.
        panel->triggerQuickAction(QStringLiteral("draft"));
        QVERIFY(panel->quickActionIds().contains(QStringLiteral("notice")));
        panel->triggerQuickAction(QStringLiteral("notice"));
        QCOMPARE(panel->draftMode(), QStringLiteral("notice"));
        panel->submitText(QStringLiteral("周五下午三点三楼安全会"));
        QCOMPARE(panel->draftMode(), QString());
        // The draft gets a look: the program scores the style packs, the model picks one of the best.
        QTRY_VERIFY(button(QStringLiteral("换个风格")) != nullptr);
        QVERIFY(fake.chatRequests().at(2).value(QStringLiteral("messages")).toArray().last().toObject()
                    .value(QStringLiteral("content")).toString().contains(QStringLiteral("周五下午三点三楼安全会")));
        const QJsonObject styleAsk = fake.chatRequests().at(3);
        QVERIFY(!styleAsk.contains(QStringLiteral("tools")));
        const QJsonArray offered = styleAsk.value(QStringLiteral("format")).toObject().value(QStringLiteral("properties")).toObject()
                                       .value(QStringLiteral("style")).toObject().value(QStringLiteral("enum")).toArray();
        QCOMPARE(offered.size(), 5);
        QVERIFY(offered.contains(QStringLiteral("official-classic"))); // a notice: the official look scores best
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("黑体标题、仿宋正文")));
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("模型从 5 个候选里挑的")));
        QCOMPARE(engine.editorCommandCalls, 2); // nothing goes in before the person chooses
        // 换个风格: another pack by the weights, shown at once (no model call).
        QTRY_VERIFY(!panel->working());
        button(QStringLiteral("换个风格"))->click();
        QTRY_VERIFY(!panel->lastMessageText().contains(QStringLiteral("黑体标题、仿宋正文")) && button(QStringLiteral("插入文档")) != nullptr);
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("按场景和权重换的")));
        button(QStringLiteral("插入文档"))->click();
        QTRY_COMPARE(engine.editorCommandCalls, 3);
        QCOMPARE(engine.lastCommandName, QStringLiteral("text.insert"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("format")).toString(), QStringLiteral("markdown"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("position")).toString(), QStringLiteral("after"));
        const QString noticeHtml = engine.lastCommandArguments.value(QStringLiteral("html")).toString();
        QVERIFY(noticeHtml.contains(QStringLiteral("通知</h1>")) && noticeHtml.contains(QStringLiteral("<h1 style=")));
        // 两个包都用仿宋，按实际选中的风格核对标题和正文。
        const auto* selected = openoffice::findStylePack(window.documentStyleId());
        QVERIFY(selected && selected->id != "official-classic");
        QVERIFY(noticeHtml.contains(selected->headingFont) && noticeHtml.contains(selected->bodyFont));
        // The style profile learned: the first look was switched away from, the second chosen.
        const openoffice::StyleProfile learned = openoffice::loadStyleProfile();
        QCOMPARE(learned.entries.size(), 2);
        QCOMPARE(learned.entries[0].pack, QStringLiteral("official-classic"));
        QCOMPARE(learned.entries[0].action, QStringLiteral("rejected"));
        QCOMPARE(learned.entries[0].scene, QStringLiteral("official"));
        QCOMPARE(learned.entries[1].action, QStringLiteral("chosen"));
        QVERIFY(learned.entries[1].pack != QStringLiteral("official-classic"));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已插入 20 个字符。"));
        QTRY_VERIFY(!panel->working());
        QCOMPARE(fake.chatRequests().size(), 4);
    }

    void styleProfileShowsWhatWasLearnedAndCanBeSet()
    {
        using namespace openoffice;
        StyleProfile profile;
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        for (const char* document : {"D:/a.docx", "D:/b.docx"})
            for (int i = 0; i < 2; ++i)
                recordStyleSignal(&profile, QStringLiteral("tech-teal"), QStringLiteral("tech"), QString::fromLatin1(document),
                                  QStringLiteral("chosen"), now);
        recordStyleSignal(&profile, QStringLiteral("festive-red"), QStringLiteral("event"), QStringLiteral("D:/c.docx"),
                          QStringLiteral("rejected"), now);
        saveStyleProfile(profile);
        StyleProfileDialog dialog;
        QVERIFY(dialog.summaryText().contains(QStringLiteral("已记录 5 次选择")));
        const auto row = [&dialog](const QString& pack) {
            for (const QString& text : dialog.rowTexts())
                if (text.startsWith(pack + QLatin1Char(' '))) return text;
            return QString();
        };
        QCOMPARE(dialog.rowTexts().size(), builtinStylePacks().size());
        QVERIFY(row(QStringLiteral("tech-teal")).contains(QStringLiteral("你常选它（4 次，2 份文档）")));
        QVERIFY(row(QStringLiteral("tech-teal")).endsWith(QStringLiteral("[自动]")));
        QVERIFY(row(QStringLiteral("festive-red")).contains(QStringLiteral("还在观察（1 次，1 份文档）")));
        QVERIFY(row(QStringLiteral("slate-minimal")).contains(QStringLiteral("还没有记录")));
        // A picture of it, only when asked for (development: to look at the window).
        if (const QString folder = qEnvironmentVariable("OPEN_OFFICE_TEST_SNAPSHOTS"); !folder.isEmpty()) {
            dialog.resize(640, 680);
            dialog.show();
            QApplication::processEvents();
            QVERIFY(dialog.grab().save(QDir(folder).filePath(QStringLiteral("style-profile.png"))));
        }
        // Set by hand, paused, cleared: each kept at once.
        dialog.setManual(QStringLiteral("festive-red"), -1);
        QVERIFY(row(QStringLiteral("festive-red")).contains(QStringLiteral("你设为不用")) && row(QStringLiteral("festive-red")).endsWith(QStringLiteral("[不用]")));
        QCOMPARE(loadStyleProfile().manual.value(QStringLiteral("festive-red")), -1);
        dialog.setPaused(true);
        QVERIFY(dialog.summaryText().contains(QStringLiteral("学习已暂停")) && loadStyleProfile().paused);
        dialog.clearLearned();
        QVERIFY(dialog.summaryText().contains(QStringLiteral("已记录 0 次选择")));
        QCOMPARE(loadStyleProfile().manual.value(QStringLiteral("festive-red")), -1); // what was set by hand stays
        QCOMPARE(dialog.rowTexts().size(), builtinStylePacks().size());
        saveStyleProfile({});
    }

    void spreadsheetsAndPresentationsGetTheirOwnCommands()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                        {QStringLiteral("completion"), QStringLiteral("tools")})});
        fake.chats = {FakeOllama::chat({},"sheet_freeze",{{"rows",1}}),
                      FakeOllama::chat({},"cells_conditionalFormat",{{"range","B2:B20"},{"rule","greaterThan"},{"value","100"},{"textColor","#FF0000"}}),
                      FakeOllama::chat({},"cells_sort",{{"keys",QJsonArray{"A:asc","C:desc"}}}),
                      FakeOllama::chat({QStringLiteral("合计已经用公式 =SUM(A2:B2) 算好了。")}),
                      FakeOllama::chat({}, QStringLiteral("cells_set"),
                                       {{QStringLiteral("start"), QStringLiteral("D1")},
                                        {QStringLiteral("rows"), QJsonArray{QJsonArray{QStringLiteral("乘积")}, QJsonArray{QStringLiteral("=A2*B2")}}}}),
                      FakeOllama::chat({QStringLiteral("已在 D 列写好乘积公式。")}),
                      FakeOllama::chat({}, QStringLiteral("cells_sort"),
                                       {{QStringLiteral("by"), QStringLiteral("C")}, {QStringLiteral("order"), QStringLiteral("desc")}}),
                      FakeOllama::chat({QStringLiteral("排好了。")}),
                      FakeOllama::chat({}, QStringLiteral("chart_add"),
                                       {{QStringLiteral("range"), QStringLiteral("A1:C2")}, {QStringLiteral("type"), QStringLiteral("pie")},
                                        {QStringLiteral("title"), QStringLiteral("数量")}}),
                      FakeOllama::chat({QStringLiteral("图表插好了。")}),
                      FakeOllama::chat({},"cells_format",{{"range","A1:C1"},{"fill","#166534"}}),
                      FakeOllama::chat({}, QStringLiteral("slide_add"),
                                       {{QStringLiteral("title"), QStringLiteral("项目进度")},
                                        {QStringLiteral("points"), QJsonArray{QStringLiteral("需求已完成"), QStringLiteral("开发进行中")}}}),
                      FakeOllama::chat({QStringLiteral("加好了。")}),
                      FakeOllama::chat({},"slide_add",{{"layout","cover"},{"title","季度复盘"}}),
                      FakeOllama::chat({},"slide_add",{{"layout","bullets"},{"title","工作回顾"},{"points",QJsonArray{"销售增长"}}}),
                      FakeOllama::chat({},"slide_add",{{"layout","ending"},{"title","谢谢"}}),
                      FakeOllama::chat({"已添加三页"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.sheetValue = {{QStringLiteral("sheet"), QStringLiteral("兼容性")}, {QStringLiteral("range"), QStringLiteral("A1:C2")},
                             {QStringLiteral("rows"), QJsonArray{QJsonArray{QStringLiteral("数量 A"), QStringLiteral("数量 B"), QStringLiteral("总计")},
                                                                 QJsonArray{QStringLiteral("2"), QStringLiteral("3"), QStringLiteral("5")}}},
                             {QStringLiteral("formulas"), QJsonObject{{QStringLiteral("C2"), QStringLiteral("=SUM(A2:B2)")}}},
                             {QStringLiteral("selection"), QStringLiteral("D2")},
                             {QStringLiteral("sheets"), QJsonArray{QStringLiteral("兼容性"), QStringLiteral("说明")}},
                             {QStringLiteral("charts"), QJsonArray{QJsonObject{{QStringLiteral("title"), QStringLiteral("销量")}}}}};
        engine.slidesValue = {{QStringLiteral("count"), 1}, {QStringLiteral("current"), 1},
                              {QStringLiteral("slides"), QJsonArray{QJsonObject{{QStringLiteral("slide"), 1},
                                                                               {QStringLiteral("title"), QStringLiteral("季度汇报")},
                                                                               {QStringLiteral("body"), QJsonArray{QStringLiteral("销售增长")}}}}}};
        openoffice::MainWindow window(&engine);
        window.show(); // the ball shows (and stays open) only with the window
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        const auto button = [panel](const QString& text) -> QPushButton* {
            QPushButton* found = nullptr;
            for (QPushButton* candidate : panel->findChildren<QPushButton*>())
                if (candidate->text() == text && candidate->isEnabled()) found = candidate;
            return found;
        };
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/values-formula.xlsx"));
        action(window, "openDocumentAction")->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath, openoffice::DocumentKind::Spreadsheet);
        QTRY_VERIFY(window.documentOpened());
        QCOMPARE(window.localAssistant()->documentKind(), QStringLiteral("spreadsheet"));

        for (const auto& request : {QStringLiteral("冻结首行"), QStringLiteral("把 B2:B20 大于 100 的标红"),
                                    QStringLiteral("先按 A 列升序再按 C 列降序排序")}) {
            const int calls = engine.editorCommandCalls;
            panel->submitText(request);
            QTRY_VERIFY(button(QStringLiteral("执行")) != nullptr);
            QCOMPARE(engine.editorCommandCalls, calls);
            QVERIFY(button(QStringLiteral("不要")) != nullptr);
            QCOMPARE(fake.chatRequests().last()["messages"].toArray().last().toObject()["content"].toString(),request);
            button(QStringLiteral("不要"))->click();
            QTRY_VERIFY(!panel->working());
        }

        // It says what it can do here.
        panel->expand();
        QTRY_COMPARE(panel->quickActionIds(), (QStringList{"sheetBeautify", "sheetSummary", "sheetChart"}));
        // A question: the sheet is read first and goes along; the model gets the sheet commands only.
        panel->submitText(QStringLiteral("合计怎么算的？"));
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("SUM")));
        const QJsonObject asked = fake.chatRequests().last();
        const QString system = asked.value(QStringLiteral("messages")).toArray().first().toObject().value(QStringLiteral("content")).toString();
        QVERIFY(system.contains(QStringLiteral("现在打开的是表格")) && system.contains(QStringLiteral("5（公式 =SUM(A2:B2)）")));
        QVERIFY(system.contains(QStringLiteral("这个文件有 2 个工作表：兼容性、说明")) && system.contains(QStringLiteral("图表 1 张：“销量”")));
        QStringList tools;
        for (const QJsonValue& tool : asked.value(QStringLiteral("tools")).toArray())
            tools << tool.toObject().value(QStringLiteral("function")).toObject().value(QStringLiteral("name")).toString();
        QVERIFY(tools.contains("sheet_read") && !tools.contains("cells_set") && !tools.contains("text_insert"));
        QTRY_VERIFY(!panel->working());
        // A change: shown as a table first, then written with the sheet command.
        panel->submitText(QStringLiteral("在 D 列算出 A 乘 B"));
        QTRY_VERIFY(button(QStringLiteral("执行")) != nullptr);
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("从 D1 开始写入 2 行 × 1 列（含 1 个公式）")));
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("<td>=A2*B2</td>")));
        QCOMPARE(engine.editorCommandCalls, 0); // nothing before 执行
        button(QStringLiteral("执行"))->click();
        QCOMPARE(engine.lastCommandName, QStringLiteral("cells.set"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("start")).toString(), QStringLiteral("D1"));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已写入 D1–D2 的 2 格（含 1 个公式），可以撤销。"));
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("乘积公式")));
        QTRY_VERIFY(!panel->working());
        // Sorting and a chart: each said in words first, run on 执行.
        panel->submitText(QStringLiteral("按总计从大到小排序"));
        QTRY_VERIFY(button(QStringLiteral("执行")) != nullptr);
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("整张表按 C 列从大到小排序（表头不动）")));
        button(QStringLiteral("执行"))->click();
        QCOMPARE(engine.lastCommandName, QStringLiteral("cells.sort"));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已把 A1:C2 按 C 列从大到小排好（1 行），可以撤销。"));
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("排好了")));
        QTRY_VERIFY(!panel->working());
        panel->submitText(QStringLiteral("做个饼图"));
        QTRY_VERIFY(button(QStringLiteral("执行")) != nullptr);
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("用 A1:C2 的数据插一张饼图，标题“数量”")));
        button(QStringLiteral("执行"))->click();
        QCOMPARE(engine.lastCommandName, QStringLiteral("chart.add"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("type")).toString(), QStringLiteral("pie"));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已在 E1 插入一张饼图，可以撤销。"));
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("图表插好了")));
        QTRY_VERIFY(!panel->working());
        // 明确切换至零模型环境，继续验证本地方案及执行前的工作表复核。
        QTemporaryDir emptyModels;
        QVERIFY(emptyModels.isValid());
        ScopedEnvironment directory("OPEN_OFFICE_MODEL_DIR", QFile::encodeName(emptyModels.path()));
        ScopedEnvironment activeModel("OPEN_OFFICE_AI_ACTIVE", "ollama:");
        const auto models = fake.replies["/api/tags"];
        const auto offline = [&] { fake.running({}); window.localAssistant()->refresh(); };
        const auto online = [&] { fake.replies["/api/tags"] = models; window.localAssistant()->refresh(); };
        offline();
        QTRY_COMPARE(window.localAssistant()->state(), openoffice::LocalAiState::NoModel);
        const qsizetype modelCalls = fake.chatRequests().size();
        engine.sheetValue.insert(QStringLiteral("used"), QStringLiteral("A1:C2"));
        panel->triggerQuickAction("sheetBeautify");
        QTRY_VERIFY(button(QStringLiteral("全部改正")) != nullptr);
        QVERIFY2(panel->lastMessageText().contains(QStringLiteral("风格，建议改 8 处")), qPrintable(panel->lastMessageText()));
        QCOMPARE(fake.chatRequests().size(), modelCalls);
        const int before = engine.editorCommandCalls;
        button(QStringLiteral("全部改正"))->click();
        const QStringList expected{QStringLiteral("cells.format"), QStringLiteral("cells.format"), QStringLiteral("cells.format"), // lines, header, the rule under the
                                    QStringLiteral("cells.format"), // last row (a light-header pack), the numbers
                                    "sheet.view", "sheet.freeze", QStringLiteral("cells.fit"), QStringLiteral("sheet.printFit")};
        for (int i = 0; i < expected.size(); ++i) {
            QTRY_COMPARE(engine.editorCommandCalls, before + i + 1);
            QCOMPARE(engine.lastCommandName, expected[i]);
            engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已设置。"));
        }
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("pagesWide")).toInt(), 1);
        QTRY_VERIFY(!panel->working());

        online();
        QTRY_COMPARE(window.localAssistant()->state(), openoffice::LocalAiState::Ready);
        panel->submitText("换成财税松绿");
        QTRY_VERIFY(button("执行"));
        QCOMPARE(fake.chatRequests().last()["messages"].toArray().last().toObject()["content"].toString(),"换成财税松绿");
        QVERIFY(panel->clickCardAction("不要"));
        QTRY_VERIFY(!panel->working());
        offline();
        QTRY_COMPARE(window.localAssistant()->state(), openoffice::LocalAiState::NoModel);
        panel->triggerQuickAction("sheetSummary");
        QTRY_VERIFY(panel->lastMessageText().contains("SUM"));
        QVERIFY(panel->clickCardAction("执行"));
        QTRY_COMPARE(engine.lastCommandName, QString("cells.set"));
        QCOMPARE(engine.lastCommandArguments["start"].toString(), "A3");
        QCOMPARE(engine.lastCommandArguments["rows"].toArray().first().toArray().first().toString(), "=SUM(A2:A2)");
        engine.completeCommand(engine.lastCommandId, true, "已汇总");
        QTRY_VERIFY(!panel->working());
        engine.sheetValue = {{"used", "A1:B3"}, {"rows", QJsonArray{QJsonArray{"状态", "数量"},
            QJsonArray{"完成", "2"}, QJsonArray{"合计", "2"}}}};
        panel->triggerQuickAction("sheetChart");
        QTRY_VERIFY(panel->lastMessageText().contains("柱状图"));
        QVERIFY(panel->clickCardAction("执行"));
        QTRY_COMPARE(engine.lastCommandName, QString("chart.add"));
        QCOMPARE(engine.lastCommandArguments["range"].toString(), "A1:A2,B1:B2");
        QCOMPARE(engine.lastCommandArguments["placement"].toString(), "below");
        QCOMPARE(engine.lastCommandArguments["colors"].toArray().size(), 3);
        engine.completeCommand(engine.lastCommandId, true, "已插入");
        QTRY_VERIFY(!panel->working());
        engine.sheetValue = {{"used", "A1:A1"}, {"rows", QJsonArray{QJsonValue(QJsonArray{""})}}};
        panel->triggerQuickAction("sheetBeautify");
        QTRY_VERIFY(panel->lastMessageText().contains("工作表为空") && button("预算执行表"));
        QVERIFY(panel->clickCardAction("预算执行表"));
        QTRY_VERIFY(panel->lastMessageText().contains("空白预算"));
        const int writes = engine.editorCommandCalls;
        engine.sheetValue["rows"] = QJsonArray{QJsonValue(QJsonArray{"已填"})};
        QVERIFY(panel->clickCardAction("全部改正"));
        QTRY_VERIFY(panel->lastMessageText().contains("工作表已变化"));
        QCOMPARE(engine.editorCommandCalls, writes);
        QCOMPARE(fake.chatRequests().size(), modelCalls+1);

        online();
        QTRY_COMPARE(window.localAssistant()->state(), openoffice::LocalAiState::Ready);
        // A presentation: its own commands; "加一页…" becomes a slide.
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-shape.pptx"));
        action(window, "openDocumentAction")->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath, openoffice::DocumentKind::Presentation);
        QTRY_COMPARE(window.localAssistant()->documentKind(), QStringLiteral("presentation"));
        panel->expand(); // another document collapses the ball; opened again it offers what fits
        QTRY_COMPARE(panel->quickActionIds(), (QStringList{"slideDeckPrompt", "slideBeautify", "slideAddPrompt"}));
        panel->submitText(QStringLiteral("加一页项目进度：需求已完成、开发进行中"));
        QTRY_VERIFY2(button(QStringLiteral("执行")) != nullptr, qPrintable(panel->lastMessageText()));
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("<b>项目进度</b>")) && panel->lastMessageText().contains(QStringLiteral("<li>开发进行中</li>")));
        const QString slideSystem = fake.chatRequests().last().value(QStringLiteral("messages")).toArray().first().toObject()
                                        .value(QStringLiteral("content")).toString();
        QVERIFY(slideSystem.contains(QStringLiteral("第 1 页：标题“季度汇报”；正文：销售增长")));
        button(QStringLiteral("执行"))->click();
        QCOMPARE(engine.lastCommandName, QStringLiteral("slide.add"));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已加了一页幻灯片（第 2 页），可以撤销。"));
        QTRY_VERIFY(!panel->working());

        panel->submitText(QStringLiteral("帮我做一份季度复盘PPT"));
        for (const auto* layout : {"cover","bullets","ending"}) {
            const int calls=engine.editorCommandCalls;
            QTRY_VERIFY(button("执行"));
            QCOMPARE(engine.editorCommandCalls,calls);
            button("执行")->click();
            QTRY_COMPARE(engine.editorCommandCalls,calls+1);
            QCOMPARE(engine.lastCommandName,"slide.add");
            QCOMPARE(engine.lastCommandArguments["layout"].toString(),QString(layout));
            engine.completeCommand(engine.lastCommandId,true,"已添加");
        }
        QTRY_VERIFY(!panel->working());

        // A text document again has everything.
        openFixture(window, engine, "text-table.docx");
        QTRY_COMPARE(window.localAssistant()->documentKind(), QStringLiteral("text"));
        panel->expand();
        QTRY_VERIFY(panel->quickActionIds().contains(QStringLiteral("proofread")));
    }

    void quickActionsAndWelcomeExamples_data()
    {
        using openoffice::DocumentKind;
        QTest::addColumn<QString>("file");
        QTest::addColumn<DocumentKind>("kind");
        QTest::addColumn<QString>("selection");
        QTest::addColumn<QStringList>("chips");
        QTest::addColumn<QStringList>("topics");
        const QStringList word{"季度复盘报告", "正式公文", "三线表"};
        QTest::newRow("word") << QString("text-table.docx") << DocumentKind::Text << QString()
            << QStringList{"起草", "美化排版", "全文校对"} << word;
        QTest::newRow("word-selection") << QString("text-table.docx") << DocumentKind::Text << QString("年度报告")
            << QStringList{"润色", "纠错", "翻译"} << word;
        QTest::newRow("excel") << QString("values-formula.xlsx") << DocumentKind::Spreadsheet << QString()
            << QStringList{"美化表格", "一键汇总", "生成图表"} << QStringList{"预算执行表", "柱状图", "冻结首行"};
        QTest::newRow("ppt") << QString("text-shape.pptx") << DocumentKind::Presentation << QString()
            << QStringList{"生成演示", "美化风格", "加一页"} << QStringList{"产品发布汇报", "PPT", "路线图"};
    }

    void quickActionsAndWelcomeExamples()
    {
        using openoffice::DocumentKind;
        QFETCH(QString, file);
        QFETCH(DocumentKind, kind);
        QFETCH(QString, selection);
        QFETCH(QStringList, chips);
        QFETCH(QStringList, topics);
        FakeOllama fake;
        fake.running({FakeOllama::model("fake-qwen3:test", 1.2, "qwen3", {"completion", "tools"})});
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.selectionText = selection;
        openoffice::MainWindow window(&engine);
        window.show();
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/") + file);
        action(window, "openDocumentAction")->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath, kind);
        QTRY_VERIFY(window.documentOpened());
        auto* panel = window.assistantBall();
        panel->expand();
        const auto visibleChips = [panel] {
            QStringList result;
            for (auto* chip : panel->findChildren<QPushButton*>("assistantChip"))
                if (chip->isVisible()) result << chip->text();
            return result;
        };
        QTRY_COMPARE(visibleChips(), chips);
        QVERIFY(visibleChips().size() <= 3);
        for (auto* button : panel->findChildren<QPushButton*>())
            QVERIFY(!button->isVisible() || button->text() != "本地 AI");

        // 只检查点击后提交的原文，不让示例调用模型或修改文档。
        QVERIFY(QObject::disconnect(panel, &openoffice::AssistantBall::freeTextSubmitted, &window, nullptr));
        QSignalSpy sent(panel, &openoffice::AssistantBall::freeTextSubmitted);
        auto* welcome = panel->findChild<QWidget*>("assistantWelcome");
        QVERIFY(welcome);
        const auto examples = welcome->findChildren<QPushButton*>("assistantExample");
        QCOMPARE(examples.size(), 3);
        for (int i = 0; i < examples.size(); ++i) {
            QTRY_VERIFY(welcome->isVisible() && !panel->working());
            for (auto* example : examples) QVERIFY(example->isVisible() && example->isEnabled());
            const auto prompt = examples[i]->text();
            QVERIFY(prompt.contains(topics[i]));
            examples[i]->click();
            QCOMPARE(sent.size(), i + 1);
            QCOMPARE(sent.last().first().toString(), prompt);
            QVERIFY(!welcome->isVisible());
            for (auto* example : examples) QVERIFY(!example->isVisible());
            panel->clearConversation();
        }
    }

    void quickActionBarFitsChipsThatArriveWhileOpen()
    {
        // The selection is read after the ball opens, so its chips arrive while it is open. They used to be
        // measured before the style sheet reached them; the bar kept that short height and squashed them.
        QTemporaryDir folder;
        ScopedEnvironment backend("OPEN_OFFICE_AI_BACKEND", "builtin");
        ScopedEnvironment engineUrl("OPEN_OFFICE_AI_ENGINE_URL", closedOllamaUrl());
        ScopedEnvironment directory("OPEN_OFFICE_MODEL_DIR", QFile::encodeName(folder.path()));
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        auto* ball = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        window.show();
        openFixture(window, engine, "text-table.docx");
        QTRY_VERIFY(ball->isVisible());
        ball->expand();
        auto* bar = ball->findChild<QWidget*>(QStringLiteral("assistantActionBar"));
        auto* context = ball->findChild<QLabel*>(QStringLiteral("assistantContext"));
        QVERIFY(bar && context);
        const auto squashed = [bar, context] {
            QStringList found;
            if (!bar->isVisible()) found << QStringLiteral("bar hidden");
            if (context->height() < context->sizeHint().height())
                found << QStringLiteral("context %1 < %2").arg(context->height()).arg(context->sizeHint().height());
            int chips = 0;
            for (QPushButton* chip : bar->findChildren<QPushButton*>(QStringLiteral("assistantChip"))) {
                ++chips;
                if (chip->height() < chip->sizeHint().height() || !bar->rect().contains(chip->geometry()))
                    found << QStringLiteral("%1 %2 < %3").arg(chip->text()).arg(chip->height()).arg(chip->sizeHint().height());
            }
            if (!chips) found << QStringLiteral("no chips");
            return found.join(QStringLiteral("; "));
        };
        QTRY_COMPARE(squashed(), QString()); // the chips present when it opened

        const QList<openoffice::AssistantBall::QuickAction> selection{
            {QStringLiteral("polish"), QStringLiteral("润色")}, {QStringLiteral("proofread"), QStringLiteral("纠错")},
            {QStringLiteral("shorten"), QStringLiteral("精简")}, {QStringLiteral("expand"), QStringLiteral("扩写")},
            {QStringLiteral("formal"), QStringLiteral("改正式")}, {QStringLiteral("translate"), QStringLiteral("翻译")}};
        ball->setQuickActions(QStringLiteral("已选中 114 字：关于开展安全培训的通知各部门：为了提高大家的安全意识，公司决定…"),
                              selection);
        QTest::qWait(300); // the new chips are shown and styled on the next turns of the event loop
        QCOMPARE(squashed(), QString());
        QCOMPARE(ball->quickActionIds(), (QStringList{"polish", "proofread", "shorten"}));
        ball->setQuickActions(QStringLiteral("处理整篇文档"), {{QStringLiteral("draft"), QStringLiteral("起草…")}});
        QTest::qWait(300);
        QCOMPARE(squashed(), QString());
        ball->setQuickActions(QStringLiteral("已选中 4 字：大家要来"), selection);
        QTest::qWait(300);
        QCOMPARE(squashed(), QString());
    }

    void aiSettingsListModelsAndMarkTheOneForThisComputer()
    {
        openoffice::aiSettings().clear();
        QTemporaryDir folder;
        QFile recommendedFile(folder.filePath(QStringLiteral("OpenOffice-Qwen3-4B-Q4_K_M.gguf")));
        QVERIFY(recommendedFile.open(QIODevice::WriteOnly));
        recommendedFile.close();
        ScopedEnvironment backend("OPEN_OFFICE_AI_BACKEND", "builtin");
        ScopedEnvironment engineUrl("OPEN_OFFICE_AI_ENGINE_URL", closedOllamaUrl()); // an engine is "there", never started
        ScopedEnvironment directory("OPEN_OFFICE_MODEL_DIR", QFile::encodeName(folder.path()));
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        auto* dialog = window.openAiSettings();
        QVERIFY(dialog->isVisible());
        QVERIFY(dialog->styleSummaryText().contains(QStringLiteral("起草时按你选过的排版风格调整推荐")));
        dialog->openStyleProfile();
        auto* styles = dialog->findChild<openoffice::StyleProfileDialog*>();
        QVERIFY(styles && styles->isVisible());
        styles->close();
        // Shows where the program is (models go with it); no folder of their own to pick.
        QCOMPARE(dialog->folderText(), QDir::toNativeSeparators(QCoreApplication::applicationDirPath()));
        QVERIFY(!dialog->findChild<QPushButton*>(QStringLiteral("aiSettingsChangeFolder")));
        QVERIFY(dialog->findChild<QPushButton*>(QStringLiteral("aiSettingsRelocate")));
        QVERIFY(dialog->findChild<QLabel*>(QStringLiteral("aiSettingsFolderNote"))->text()
                    .contains(QDir::toNativeSeparators(QDir::cleanPath(folder.path())))); // the development override is said
        const QStringList rows = dialog->rowTexts();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(dialog->findChildren<QFrame*>("aiSettingsModel").size(), 2);
        QFrame* uninstalledEightB = nullptr;
        int installedCount = 0;
        for (auto* row : dialog->findChildren<QFrame*>("aiSettingsModel")) {
            const QString id = row->property("modelId").toString();
            QVERIFY(id.startsWith("openoffice-qwen3-"));
            QVERIFY(!row->findChild<QPushButton*>("aiSettingsDownload"));
            if (id == QStringLiteral("openoffice-qwen3-8b")) {
                uninstalledEightB = row;
                QVERIFY(!row->findChild<QPushButton*>("aiSettingsUse"));
            } else {
                ++installedCount;
            }
        }
        QCOMPARE(installedCount, 1);
        QVERIFY(uninstalledEightB);
        QVERIFY(uninstalledEightB->findChild<QLabel*>("aiSettingsBadge"));
        QVERIFY(uninstalledEightB->findChild<QLabel*>("aiSettingsState")->text().contains("未安装"));
        QVERIFY(std::none_of(rows.cbegin(), rows.cend(), [](const QString& row) { return row.contains(QStringLiteral("1.7B")); }));
        QVERIFY(std::any_of(rows.cbegin(), rows.cend(), [](const QString& row) { return row.contains(QStringLiteral("4B")); }));
        QVERIFY(std::any_of(rows.cbegin(), rows.cend(), [](const QString& row) { return row.contains(QStringLiteral("8B")); }));
        int marked = 0;
        for (const QString& row : rows) marked += row.contains(QStringLiteral("推荐")) ? 1 : 0;
        QCOMPARE(marked, 1);
        QVERIFY(std::any_of(rows.cbegin(), rows.cend(), [](const QString& row) {
            return row.contains(QStringLiteral("4B")) && row.contains(QStringLiteral("推荐"));
        })); // 4B is the recommendation
        QVERIFY(std::any_of(rows.cbegin(), rows.cend(), [](const QString& row) { return row.contains(QStringLiteral("已就绪")); }));
        QVERIFY(dialog->engineText().contains(QStringLiteral("内置引擎")));
        QCOMPARE(window.openAiSettings(), dialog); // one settings window
        dialog->close();
    }

    void offlineModelSwitchesInSettingsAndPanel()
    {
        openoffice::aiSettings().clear();
        QTemporaryDir root;
        ScopedEnvironment backend("OPEN_OFFICE_AI_BACKEND", "builtin");
        ScopedEnvironment settingsFile("OPEN_OFFICE_SETTINGS_FILE", QFile::encodeName(root.filePath("settings.ini")));
        ScopedEnvironment directory("OPEN_OFFICE_MODEL_DIR", QFile::encodeName(root.path()));
        ScopedEnvironment engineUrl("OPEN_OFFICE_AI_ENGINE_URL", closedOllamaUrl());
        for (const auto& id : {"openoffice-qwen3-4b", "openoffice-qwen3-8b"}) {
            QFile file(root.filePath(openoffice::findCatalogModel(id)->file));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        auto* ai = window.localAssistant();
        auto* dialog = window.openAiSettings();
        QVERIFY(ai->model() == QStringLiteral("openoffice-qwen3-4b") || ai->model() == QStringLiteral("openoffice-qwen3-8b"));
        const QString initialTag = ai->model() == QStringLiteral("openoffice-qwen3-8b") ? QStringLiteral("8B") : QStringLiteral("4B");
        const auto rowTexts = dialog->rowTexts();
        const auto rowIt = std::find_if(rowTexts.cbegin(), rowTexts.cend(), [&initialTag](const QString& value) {
            return value.contains(initialTag);
        });
        QVERIFY(rowIt != rowTexts.cend());
        const auto row = *rowIt;
        QVERIFY(row.contains("专精微调") && row.contains("已就绪 · 正在使用") && row.contains("[删除]"));
        auto* panel = window.assistantBall();
        QVERIFY(panel->modelButtonText().contains(QStringLiteral("专精 ") + initialTag));
        for (const auto& pair : {std::pair<const char*, const char*>{"builtin:qwen3-1.7b", "builtin:openoffice-qwen3-4b"},
                                 std::pair<const char*, const char*>{"builtin:openoffice-qwen3-1.7b", "builtin:openoffice-qwen3-4b"},
                                 std::pair<const char*, const char*>{"builtin:qwen3-8b", "builtin:openoffice-qwen3-8b"},
                                 std::pair<const char*, const char*>{"builtin:qwen3-4b", "builtin:openoffice-qwen3-4b"}}) {
            QVERIFY(ai->chooseModel(QString::fromLatin1(pair.first)));
            QCOMPARE(ai->currentModelKey(), QString::fromLatin1(pair.second));
        }
        QFrame* tuned = nullptr;
        for (QFrame* candidate : dialog->findChildren<QFrame*>("aiSettingsModel"))
            if (candidate->property("modelId").toString() == QStringLiteral("openoffice-qwen3-8b")) tuned = candidate;
        QVERIFY(tuned);
        auto* use = tuned->findChild<QPushButton*>("aiSettingsUse");
        QVERIFY(use && use->isEnabled());
        use->click();
        QCOMPARE(ai->model(), QStringLiteral("openoffice-qwen3-8b"));
    }

    void typedRequestsUseToolsAndModelInsertsAreTidy()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                        {QStringLiteral("completion"), QStringLiteral("tools")})});
        fake.chats = {FakeOllama::chat({}, "selection_replace", {{"expected","原来的句子。"},{"text","扩写以后更加详细的句子。"}}),
                      FakeOllama::chat({"已替换"}),
                      FakeOllama::chat({}, "text_insert", {{"text","# 学习方法\n\n- 制定计划\n- 坚持复习"},{"style","fresh-green"}}),
                      FakeOllama::chat({"已插入"}),
                      FakeOllama::chat({}, QStringLiteral("text_insert"),
                                       {{QStringLiteral("text"), QStringLiteral("## 小标题\n- 第一条要点内容\n- 第二条要点内容")}}),
                      FakeOllama::chat({QStringLiteral("已插入，内容如下：\n\n## 小标题\n- 第一条要点内容\n- 第二条要点内容")})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.selectionText = QStringLiteral("原来的句子。");
        engine.documentText = QStringLiteral("原来的句子。");
        openoffice::MainWindow window(&engine);
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        openFixture(window, engine, "text-table.docx");
        const auto button = [panel](const QString& text) -> QPushButton* {
            QPushButton* found = nullptr;
            for (QPushButton* candidate : panel->findChildren<QPushButton*>())
                if (candidate->text() == text && candidate->isEnabled()) found = candidate;
            return found;
        };

        panel->submitText("详细点");
        QTRY_VERIFY(button("执行"));
        const auto rework = fake.chatRequests().first();
        QVERIFY(rework.contains("tools"));
        const auto messages = rework["messages"].toArray();
        QCOMPARE(messages.last().toObject()["content"].toString(),"详细点");
        QVERIFY(messages.first().toObject()["content"].toString().contains(engine.selectionText));
        QCOMPARE(engine.editorCommandCalls,0);
        button("执行")->click();
        QCOMPARE(engine.lastCommandName, QStringLiteral("selection.replace"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("text")).toString(), QStringLiteral("扩写以后更加详细的句子。"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("expected")).toString(), QStringLiteral("原来的句子。"));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已替换选中的文字，可以撤销。"));
        QTRY_VERIFY(!panel->working());

        // "写一篇…": drafted and shown, then inserted with real formatting in one piece.
        engine.selectionText.clear();
        panel->submitText(QStringLiteral("写一篇关于学习的文章"));
        QTRY_VERIFY(button("执行"));
        QVERIFY(fake.chatRequests().at(2).contains("tools"));
        QVERIFY(panel->lastMessageText().contains("学习方法"));
        button("执行")->click();
        QCOMPARE(engine.lastCommandName, QStringLiteral("text.insert"));
        const QString green = openoffice::documentStyle(*openoffice::findStylePack(QStringLiteral("fresh-green"))).palette.ink;
        const QString draftHtml = engine.lastCommandArguments.value(QStringLiteral("html")).toString();
        QVERIFY(draftHtml.contains(QStringLiteral("<h1 style=\"text-align:center;color:%1").arg(green)) && draftHtml.contains(QStringLiteral("学习方法</h1>")));
        QVERIFY(draftHtml.contains(QStringLiteral("<li style=\"font-family:'DengXian'")));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已插入 12 个字符。"));
        QTRY_VERIFY(!panel->working());

        // Anything else is a conversation; Markdown the model did not mark is formatted, and
        // its answer does not repeat what it wrote.
        panel->submitText(QStringLiteral("在后面加两条要点"));
        QTRY_VERIFY(button(QStringLiteral("执行")) != nullptr);
        QVERIFY(fake.chatRequests().at(4).contains(QStringLiteral("tools")));
        button(QStringLiteral("执行"))->click(); // the answer waits for this, so the ball stays busy
        QCOMPARE(engine.lastCommandName, QStringLiteral("text.insert"));
        const auto pointsHtml = engine.lastCommandArguments["html"].toString();
        QVERIFY(pointsHtml.contains("<h2 ") && pointsHtml.contains(">小标题</h2>"));
        QVERIFY(!pointsHtml.contains(green) && !pointsHtml.contains("data-oo-style"));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已插入 20 个字符。"));
        QTRY_COMPARE(panel->lastMessageText(), QStringLiteral("已经写进文档了，可以在文档里查看。需要调整的话告诉我。"));
        QTRY_VERIFY(!panel->working());

        // A table the model wrote as HTML (the 1.7B does): previewed and inserted as a real,
        // page-wide table at the end as asked, and read back after inserting.
        fake.chats.append(FakeOllama::chat({}, QStringLiteral("text_insert"),
            {{QStringLiteral("text"), QStringLiteral("<table border=\"1\"><thead><tr><th>姓名</th><th>电话</th></tr></thead><tbody>"
                                                     "<tr><td>张三</td><td>13800000001</td></tr><tr><td>李四</td><td>13800000002</td></tr>"
                                                     "</tbody></table>")}, {"position","end"},
             {QStringLiteral("format"), QStringLiteral("markdown")}}));
        fake.chats.append(FakeOllama::chat({QStringLiteral("表格加在文档最后了。")}));
        panel->submitText(QStringLiteral("在文末加一个表格，两列：姓名、电话"));
        QTRY_VERIFY(button(QStringLiteral("执行")) != nullptr);
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("在文档最后插入")));
        QVERIFY(!panel->lastMessageText().contains(QStringLiteral("&lt;td")));
        engine.outlineValue = {{QStringLiteral("tables"), 1}, {QStringLiteral("paragraphs"), 1},
                               {QStringLiteral("blocks"), QJsonArray{QJsonObject{
                                   {QStringLiteral("id"), QStringLiteral("T1")}, {QStringLiteral("rows"), 3}, {QStringLiteral("columns"), 2},
                                   {QStringLiteral("firstRow"), QJsonArray{QStringLiteral("姓名"), QStringLiteral("电话")}},
                                   {QStringLiteral("width"), 100}}}}};
        button(QStringLiteral("执行"))->click();
        QCOMPARE(engine.lastCommandName, QStringLiteral("text.insert"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("position")).toString(), QStringLiteral("end"));
        const QString tableHtml = engine.lastCommandArguments.value(QStringLiteral("html")).toString();
        QVERIFY(tableHtml.contains(QStringLiteral("width:100%")) && tableHtml.contains(QStringLiteral(">姓名</th>"))
                && tableHtml.contains(QStringLiteral("13800000002</td>")));
        QVERIFY(!tableHtml.contains(QStringLiteral("&lt;")));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已插入 30 个字符。"));
        QTRY_VERIFY(!panel->working());
        const QJsonArray sent = fake.chatRequests().last().value(QStringLiteral("messages")).toArray();
        QVERIFY(sent.last().toObject().value(QStringLiteral("content")).toString().contains(QStringLiteral("插入后核对")));
    }

    void tableRequestsArePlannedAndAppliedOneByOne()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                        {QStringLiteral("completion"), QStringLiteral("tools")})});
        fake.chats = {FakeOllama::chat({},"table_read",{{"table",1}}),
                      FakeOllama::chat({},"table_setCell",{{"table",1},{"row",2},{"column",1},{"text","笔记本"}}),
                      FakeOllama::chat({"已改好 1 处"}), FakeOllama::chat({"请指定表格编号"}),
                      FakeOllama::chat({},"table_read",{{"table",2}}),FakeOllama::chat({"没有需要修改的地方"}),
                      FakeOllama::chat({},"table_read",{{"table",2}}),
                      FakeOllama::chat({},"format_cells",{{"table",2},{"rows","1"},{"bold",true}}),
                      FakeOllama::chat({"已改好 1 处"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.outlineValue = {{QStringLiteral("tables"), 1}, {QStringLiteral("paragraphs"), 2},
                               {QStringLiteral("cursor"), QJsonObject{{QStringLiteral("table"), 1}, {QStringLiteral("row"), 2},
                                                                      {QStringLiteral("column"), 1}}}};
        const auto cell = [](const QString& text) { return QJsonObject{{QStringLiteral("text"), text}}; };
        engine.tableValue = {{QStringLiteral("table"), 1}, {QStringLiteral("rows"), QJsonArray{
            QJsonArray{cell(QStringLiteral("品名")), cell(QStringLiteral("数量")), cell(QStringLiteral("单价"))},
            QJsonArray{cell(QStringLiteral("笔计本")), cell(QStringLiteral("10")), cell(QStringLiteral("12"))}}}};
        openoffice::MainWindow window(&engine);
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        openFixture(window, engine, "text-table.docx");
        panel->submitText("帮我检查一下这个表格");
        QTRY_VERIFY(panel->lastMessageText().contains("笔记本"));
        QCOMPARE(engine.editorCommandCalls,0);
        QCOMPARE(fake.chatRequests().size(),2);
        const auto read=fake.chatRequests().last()["messages"].toArray().last().toObject();
        QCOMPARE(read["tool_name"].toString(),"table_read");
        QVERIFY(read["content"].toString().contains("笔计本"));
        QVERIFY(panel->clickCardAction("执行"));
        QTRY_COMPARE(engine.lastCommandName, QStringLiteral("table.setCell"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("text")).toString(), QStringLiteral("笔记本"));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已修改第 1 张表格第 2 行第 1 列，可以撤销。"));
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("已改好 1 处")));
        QCOMPARE(engine.lastCommandName, QStringLiteral("table.setCell")); // no format.cells
        QTRY_VERIFY(!panel->working());

        // Two tables and the cursor in neither: ask which one; "第 2 张表格" says it.
        engine.outlineValue = {{QStringLiteral("tables"), 2}, {QStringLiteral("paragraphs"), 3}};
        panel->submitText(QStringLiteral("把表格的表头加粗"));
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("请指定表格编号")));
        QTRY_VERIFY(!panel->working());
        // 模型读取表头后可以选择不做修改。
        const auto boldCell = [](const QString& text) { return QJsonObject{{QStringLiteral("text"), text}, {QStringLiteral("bold"), true}}; };
        engine.tableValue = {{QStringLiteral("table"), 2}, {QStringLiteral("rows"), QJsonArray{
            QJsonArray{boldCell(QStringLiteral("事项")), boldCell(QStringLiteral("负责人"))},
            QJsonArray{cell(QStringLiteral("布置")), cell(QStringLiteral("孙悦"))}}}};
        panel->submitText(QStringLiteral("把第 2 张表格的表头加粗"));
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("没有需要修改的地方")));
        QCOMPARE(engine.lastReadArguments.value(QStringLiteral("table")).toInt(), 2);
        QTRY_VERIFY(!panel->working());
        // 下一次调用先读再写，等待确认。
        engine.tableValue = {{QStringLiteral("table"), 2}, {QStringLiteral("rows"), QJsonArray{
            QJsonArray{cell(QStringLiteral("事项")), cell(QStringLiteral("负责人"))},
            QJsonArray{cell(QStringLiteral("布置")), cell(QStringLiteral("孙悦"))}}}};
        panel->submitText(QStringLiteral("把第 2 张表格的表头加粗"));
        QTRY_COMPARE(fake.chatRequests().size(), 8);
        QTRY_VERIFY(panel->lastMessageText().contains("第 2 张表格") && panel->lastMessageText().contains("加粗"));
        QCOMPARE(engine.editorCommandCalls, 1);
        QVERIFY(panel->clickCardAction("执行"));
        QTRY_COMPARE(engine.lastCommandName, QStringLiteral("format.cells"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("table")).toInt(), 2);
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("rows")).toString(), QStringLiteral("1"));
        QVERIFY(engine.lastCommandArguments.value(QStringLiteral("bold")).toBool());
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已设置 2 个单元格的格式，可以撤销。"));
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("已改好 1 处")));
    }

    void paperRequestPassesOriginalConstraintsToModel()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"), {QStringLiteral("completion"), QStringLiteral("tools")})});
        const QString draft = QStringLiteral("# 压力与进步\n班级：【】\n姓名：【】\n学号：【】\n用矛盾的观点，说说中职生活中压力与进步的辩证关系。");
        fake.chats = {FakeOllama::chat({}, "text_insert",{{"text",draft},{"font","宋体"},{"fontSize",12},
            {"firstLineIndentChars",2},{"format","markdown"}})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        openoffice::MainWindow window(&engine);
        auto* panel = window.assistantBall();
        openFixture(window, engine, "text-table.docx");
        panel->submitText(QStringLiteral("作业要求：必须包含班级、姓名、学号，围绕压力与进步，600～800字，宋体小四，首行缩进2字符。"));
        QTRY_VERIFY(panel->lastMessageText().contains("SimSun"));
        QCOMPARE(fake.chatRequests().size(),1);
        const auto message=fake.chatRequests().first()["messages"].toArray().last().toObject()["content"].toString();
        QVERIFY(message.contains("600～800字") && message.contains("宋体小四，首行缩进2字符"));
        QVERIFY(panel->lastMessageText().contains("text-indent:2em") && panel->lastMessageText().contains("班级：【】"));
        QCOMPARE(engine.editorCommandCalls, 0);
    }

    void selectedPaperLayoutUsesNoModel()
    {
        FakeOllama fake;
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.selectionText = QStringLiteral("中职专业学习与未来职业发展的关系");
        openoffice::MainWindow window(&engine);
        auto* panel = window.assistantBall();
        openFixture(window, engine, "text-table.docx");
        panel->submitText(QStringLiteral("帮我首行缩进2字符"));
        QTRY_VERIFY(panel->correctionCount() == 1);
        QTRY_VERIFY(!panel->working());
        panel->submitText(QStringLiteral("分栏并调整页边距"));
        QTRY_VERIFY(panel->lastMessageText().contains("请指定栏数和页边距"));
        QCOMPARE(fake.chatRequests().size(), 0);
        QCOMPARE(engine.editorCommandCalls, 0);
    }

    void reworkThatChangesNothingIsTriedAgainThenExplained()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                        {QStringLiteral("completion"), QStringLiteral("tools")})});
        fake.chats = {FakeOllama::chat({QStringLiteral("原来的句子。")}),
                      FakeOllama::chat({QStringLiteral("扩写以后更加详细、具体而充实的句子。")}),
                      FakeOllama::chat({QStringLiteral("原来的句子。")}),
                      FakeOllama::chat({QStringLiteral("原来的句子！")})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.selectionText = QStringLiteral("原来的句子。");
        engine.documentText = QStringLiteral("原来的句子。");
        openoffice::MainWindow window(&engine);
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        openFixture(window, engine, "text-table.docx");
        const auto replaceButtons = [panel] {
            int count = 0;
            for (QPushButton* candidate : panel->findChildren<QPushButton*>())
                count += candidate->text() == QStringLiteral("替换原文") ? 1 : 0;
            return count;
        };
        const auto userText = [&fake](int request) {
            return fake.chatRequests().at(request).value(QStringLiteral("messages")).toArray().last().toObject()
                .value(QStringLiteral("content")).toString();
        };

        // The original came back: tried once more, told plainly, and only that result is offered.
        panel->triggerQuickAction("polish");
        QTRY_COMPARE(replaceButtons(), 1);
        QCOMPARE(fake.chatRequests().size(), 2);
        QVERIFY(userText(0).contains(QStringLiteral("原文：\n原来的句子。")));
        QVERIFY(userText(1).contains(QStringLiteral("明显不同")));
        QCOMPARE(panel->lastMessageText(), QStringLiteral("扩写以后更加详细、具体而充实的句子。"));
        QTRY_VERIFY(!panel->working());

        // Twice the original: said so, with 重试, and nothing new to replace.
        panel->triggerQuickAction("polish");
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("原文已保留")));
        QCOMPARE(fake.chatRequests().size(), 4);
        QCOMPARE(replaceButtons(), 1);
        QTRY_VERIFY(!panel->working());
        QCOMPARE(engine.editorCommandCalls, 0);
    }

    void conversationsStartOverKeepHistoryAndFollowTheDocument()
    {
        QTemporaryDir folder;
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                        {QStringLiteral("completion"), QStringLiteral("tools")})});
        fake.chats = {FakeOllama::chat({QStringLiteral("第一次的回答。")}),
                      FakeOllama::chat({QStringLiteral("第二次的回答。")}),
                      FakeOllama::chat({QStringLiteral("接着第一次聊。")})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.documentText = QStringLiteral("正文。");
        openoffice::MainWindow window(&engine);
        window.setConversationFolder(folder.path());
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        openFixture(window, engine, "text-table.docx");
        const auto said = [&fake](int request) {
            QString text;
            for (const QJsonValue& message : fake.chatRequests().at(request).value(QStringLiteral("messages")).toArray())
                if (message.toObject().value(QStringLiteral("role")).toString() != QStringLiteral("system"))
                    text += message.toObject().value(QStringLiteral("content")).toString() + QLatin1Char('\n');
            return text;
        };
        const auto cardButton = [panel](const QString& id, const QString& text) -> QPushButton* {
            for (QWidget* card : panel->findChildren<QWidget*>(QStringLiteral("assistantConversation"))) {
                if (card->isHidden() || card->property("conversationId").toString() != id) continue;
                for (QPushButton* button : card->findChildren<QPushButton*>())
                    if (button->text() == text) return button;
            }
            return nullptr;
        };

        const QString firstId = window.conversation().id;
        panel->submitText(QStringLiteral("第一个问题"));
        QTRY_COMPARE(panel->lastMessageText(), QStringLiteral("第一次的回答。"));
        QTRY_VERIFY(!panel->working());
        QCOMPARE(window.conversation().messages.size(), 2);
        QCOMPARE(window.conversation().title, QStringLiteral("第一个问题"));
        QCOMPARE(window.conversation().documentName, QStringLiteral("text-table.docx"));
        QVERIFY(QFileInfo::exists(QDir(folder.path()).filePath(firstId + QStringLiteral(".json"))));

        // /新对话: the bubbles and what the AI remembers start over; the old one is kept.
        panel->submitText(QStringLiteral("/新对话"));
        QTRY_VERIFY(!panel->working()); // the quick actions read the selection again
        const QString secondId = window.conversation().id;
        QVERIFY(secondId != firstId);
        QVERIFY(window.conversation().messages.isEmpty());
        QVERIFY(panel->lastMessageText().isEmpty());
        panel->submitText(QStringLiteral("第二个问题"));
        QTRY_COMPARE(panel->lastMessageText(), QStringLiteral("第二次的回答。"));
        QTRY_VERIFY(!panel->working());
        QVERIFY(said(1).contains(QStringLiteral("第二个问题")));
        QVERIFY(!said(1).contains(QStringLiteral("第一个问题")));

        // 历史: newest first, with the work file; the current one is marked.
        panel->submitText(QStringLiteral("/历史"));
        QVERIFY(panel->conversationListShown());
        QStringList rows = panel->conversationListTexts();
        QCOMPARE(rows.size(), 2);
        QVERIFY2(rows[0].contains(QStringLiteral("第二个问题")) && rows[0].contains(QStringLiteral("当前对话"))
                     && rows[0].contains(QStringLiteral("工作文件：text-table.docx")), qPrintable(rows[0]));
        QVERIFY(rows[1].contains(QStringLiteral("第一个问题")) && !rows[1].contains(QStringLiteral("当前对话")));
        QVERIFY(!cardButton(secondId, QStringLiteral("打开"))); // already open

        // Opening the first brings its bubbles back, and the AI continues it.
        cardButton(firstId, QStringLiteral("打开"))->click();
        QCOMPARE(window.conversation().id, firstId);
        QVERIFY(!panel->conversationListShown());
        QCOMPARE(panel->lastMessageText(), QStringLiteral("第一次的回答。")); // same document: no work-file note
        QTRY_VERIFY(!panel->working());
        panel->submitText(QStringLiteral("接着问"));
        QTRY_COMPARE(panel->lastMessageText(), QStringLiteral("接着第一次聊。"));
        QTRY_VERIFY(!panel->working());
        QVERIFY(said(2).contains(QStringLiteral("第一个问题")) && said(2).contains(QStringLiteral("第一次的回答。")));
        QVERIFY(!said(2).contains(QStringLiteral("第二个问题")));
        QCOMPARE(window.conversation().messages.size(), 4);

        // Rename in place, then delete with two clicks.
        panel->submitText(QStringLiteral("/历史"));
        cardButton(secondId, QStringLiteral("重命名"))->click();
        auto* editor = panel->findChild<QLineEdit*>(QStringLiteral("assistantRename"));
        QVERIFY(editor);
        editor->setText(QStringLiteral("改过的名字"));
        QTest::keyClick(editor, Qt::Key_Return);
        QTRY_VERIFY(panel->conversationListTexts().join(QLatin1Char('\n')).contains(QStringLiteral("改过的名字")));
        cardButton(secondId, QStringLiteral("删除"))->click();
        QCOMPARE(panel->conversationListTexts().size(), 2); // the first click only asks
        cardButton(secondId, QStringLiteral("确认删除"))->click();
        QTRY_COMPARE(panel->conversationListTexts().size(), 1);
        QVERIFY(!QFileInfo::exists(QDir(folder.path()).filePath(secondId + QStringLiteral(".json"))));

        // Another document begins its own conversation; 另存为 does not.
        panel->hideConversationList();
        const int opened = engine.openCalls;
        openFixture(window, engine, "values-formula.xlsx");
        QCOMPARE(engine.openCalls, opened + 1);
        QTRY_VERIFY(window.conversation().id != firstId); // the completion arrives a moment later
        QVERIFY(window.conversation().messages.isEmpty());
        QCOMPARE(window.conversation().documentName, QStringLiteral("values-formula.xlsx"));
        QVERIFY(panel->lastMessageText().isEmpty());

        // A new start of the program begins a new conversation; the old ones are still there.
        ControlledEngine engineAgain;
        openoffice::MainWindow again(&engineAgain);
        again.setConversationFolder(folder.path());
        QVERIFY(again.conversation().messages.isEmpty());
        QVERIFY(again.conversation().id != firstId);
        openoffice::ConversationStore store(folder.path());
        QCOMPARE(store.list().size(), 1);
        QCOMPARE(store.list().first().id, firstId);
        QCOMPARE(store.list().first().messages.size(), 4);
    }

    void slashListOffersCommandsAndCompletesThem()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        window.show();
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        openFixture(window, engine, "text-table.docx");
        QTRY_VERIFY(panel->isVisible());
        panel->expand();
        auto* input = panel->findChild<QLineEdit*>(QStringLiteral("assistantInput"));
        QVERIFY(input);
        QTest::keyClicks(input, QStringLiteral("/"));
        const QStringList offered = panel->slashSuggestions();
        QVERIFY2(offered.size() >= 10, qPrintable(offered.join(QLatin1Char(','))));
        QCOMPARE(offered.mid(0, 2), (QStringList{QStringLiteral("新对话"), QStringLiteral("历史")}));
        QVERIFY(offered.contains(QStringLiteral("保存")) && offered.contains(QStringLiteral("插入")));
        input->insert(QStringLiteral("插")); // typed text that is not ASCII
        QCOMPARE(panel->slashSuggestions(), QStringList{QStringLiteral("插入")});
        QTest::keyClick(input, Qt::Key_Return); // a command that takes text: completed, not run
        QCOMPARE(input->text(), QStringLiteral("/插入 "));
        QVERIFY(panel->slashSuggestions().isEmpty());

        input->clear();
        QTest::keyClicks(input, QStringLiteral("/"));
        QTest::keyClick(input, Qt::Key_Down); // 历史
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(panel->conversationListShown()); // run at once
        QVERIFY(input->text().isEmpty());

        QTest::keyClicks(input, QStringLiteral("/"));
        QTest::keyClick(input, Qt::Key_Escape); // closes the list, not the capsule
        QVERIFY(panel->slashSuggestions().isEmpty());
        QVERIFY(panel->expanded());
        input->clear();
        QTest::keyClicks(input, QStringLiteral("/zz"));
        QVERIFY(panel->slashSuggestions().isEmpty());
        input->clear();
        input->setText(QStringLiteral("你好 /"));
        QVERIFY(panel->slashSuggestions().isEmpty()); // only at the start
    }

    // A JSON-RPC request to the MCP server; returns the HTTP status and the body.
    static QPair<int, QJsonObject> mcpPost(openoffice::McpServer& server, const QJsonObject& message, const QByteArray& token,
                                           const QList<QPair<QByteArray, QByteArray>>& headers = {})
    {
        QNetworkAccessManager network;
        QNetworkRequest request(QUrl(QStringLiteral("http://127.0.0.1:%1/mcp").arg(server.port())));
        request.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json"));
        if (!token.isEmpty()) request.setRawHeader("Authorization", "Bearer " + token);
        for (const auto& header : headers) request.setRawHeader(header.first, header.second);
        QNetworkReply* reply = network.post(request, QJsonDocument(message).toJson(QJsonDocument::Compact));
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QTimer::singleShot(300000, &loop, &QEventLoop::quit);
        loop.exec();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonObject body = QJsonDocument::fromJson(reply->readAll()).object();
        reply->deleteLater();
        return {status, body};
    }

    static QJsonObject rpc(int id, const QString& method, const QJsonObject& params = {})
    {
        return {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("id"), id},
                {QStringLiteral("method"), method}, {QStringLiteral("params"), params}};
    }

    static QJsonObject mcpCall(openoffice::McpServer& server, int id, const QString& tool, const QJsonObject& arguments = {})
    {
        return mcpPost(server, rpc(id, QStringLiteral("tools/call"), {{QStringLiteral("name"), tool}, {QStringLiteral("arguments"), arguments}}),
                       server.token().toLatin1()).second.value(QStringLiteral("result")).toObject();
    }

    void localCliLifecycle()
    {
        openoffice::aiSettings().remove("external/localCliMcpEnabled");
        QTemporaryDir dir;
        const auto file = dir.filePath("mcp-endpoint.json");
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        window.configureMcp(dir.path());
        auto* box = window.openAiSettings()->findChild<QCheckBox*>("settingsLocalCli");
        QVERIFY(box && !box->isChecked() && !QFileInfo::exists(file));
        box->click();
        QVERIFY(QFileInfo::exists(file) && openoffice::aiSettings().value("external/localCliMcpEnabled").toBool());
        box->click();
        QVERIFY(!QFileInfo::exists(file));
        openoffice::McpServer other(&window,false);
        QString error;
        QVERIFY(other.listen(0,&error));
        box->click();
        QVERIFY(other.writeEndpoint(file,&error));
        box->click();
        QVERIFY(QFileInfo::exists(file));
        openFixture(window,engine,"text-table.docx");
        engine.changeModified(true);
        for (QString tool : {"document.close","document.open"}) {
            QJsonObject args;
            if (tool=="document.open") args["path"]=window.openedDocumentPath();
            const auto result=mcpCall(other,1,tool,args);
            QCOMPARE(result["structuredContent"].toObject()["code"].toString(),"unsaved_changes");
            QVERIFY(window.documentOpened());
        }
    }

    void mcpServerServesTheCommandsOnlyToThisComputer()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        openFixture(window, engine, "text-table.docx");
        openoffice::McpServer server(&window, false);
        QString error;
        QVERIFY2(server.listen(0, &error), qPrintable(error));
        const QByteArray token = server.token().toLatin1();
        QCOMPARE(token.size(), 64);

        // Refused: no token, a wrong one, a web page's origin. A local origin is fine.
        QCOMPARE(mcpPost(server, rpc(1, QStringLiteral("ping")), {}).first, 401);
        QCOMPARE(mcpPost(server, rpc(1, QStringLiteral("ping")), QByteArray(64, 'a')).first, 401);
        QCOMPARE(mcpPost(server, rpc(1, QStringLiteral("ping")), token, {{"Origin", "http://evil.example"}}).first, 403);
        QCOMPARE(mcpPost(server, rpc(1, QStringLiteral("ping")), token,
                         {{"Origin", "http://127.0.0.1:" + QByteArray::number(server.port())}}).first, 200);

        const auto initialize = mcpPost(server, rpc(1, QStringLiteral("initialize"), {{QStringLiteral("protocolVersion"), QStringLiteral("2025-06-18")}}), token);
        QCOMPARE(initialize.first, 200);
        const QJsonObject info = initialize.second.value(QStringLiteral("result")).toObject();
        QCOMPARE(info.value(QStringLiteral("protocolVersion")).toString(), QStringLiteral("2025-06-18"));
        QCOMPARE(info.value(QStringLiteral("serverInfo")).toObject().value(QStringLiteral("name")).toString(), QStringLiteral("open-office"));
        QVERIFY(info.value(QStringLiteral("capabilities")).toObject().contains(QStringLiteral("tools")));
        QCOMPARE(mcpPost(server, {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("method"), QStringLiteral("notifications/initialized")}},
                         token).first, 202);

        QStringList names;
        for (const QJsonValue& tool : mcpPost(server, rpc(2, QStringLiteral("tools/list")), token).second.value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("tools")).toArray())
            names << tool.toObject().value(QStringLiteral("name")).toString();
        QVERIFY(names.contains(QStringLiteral("table.setCell")) && names.contains(QStringLiteral("format.cells"))
                && names.contains(QStringLiteral("document.outline")));
        QVERIFY(names.contains("document.open") && names.contains("document.close") && names.contains("document.exportPdf"));
        QVERIFY(!names.contains(QStringLiteral("test.ask"))); // test tools only when asked for

        // A host command, then an editor command the editor answers a moment later.
        const QJsonObject status = mcpCall(server, 3, QStringLiteral("document.status"));
        QVERIFY(!status.value(QStringLiteral("isError")).toBool());
        QVERIFY(status.value(QStringLiteral("structuredContent")).toObject().value(QStringLiteral("ok")).toBool());
        QTimer::singleShot(300, &window, [&engine] {
            engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已读取第 1 张表格（2 行 2 列）。"),
                                   {{QStringLiteral("rowsCount"), 2}});
        });
        const QJsonObject table = mcpCall(server, 4, QStringLiteral("table.read"), {{QStringLiteral("table"), 1}});
        QCOMPARE(engine.lastCommandName, QStringLiteral("table.read"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("table")).toInt(), 1);
        QVERIFY(!table.value(QStringLiteral("isError")).toBool());
        QCOMPARE(table.value(QStringLiteral("structuredContent")).toObject().value(QStringLiteral("value")).toObject()
                     .value(QStringLiteral("rowsCount")).toInt(), 2);
        QVERIFY(table.value(QStringLiteral("content")).toArray().first().toObject().value(QStringLiteral("text")).toString()
                    .contains(QStringLiteral("rowsCount")));

        // Mistakes come back as tool errors; unknown methods as JSON-RPC errors.
        const QJsonObject wrong = mcpCall(server, 5, QStringLiteral("table.setCell"), {{QStringLiteral("table"), 0}});
        QVERIFY(wrong.value(QStringLiteral("isError")).toBool());
        QCOMPARE(mcpCall(server, 6, QStringLiteral("test.ask"), {{QStringLiteral("text"), QStringLiteral("x")}})
                     .value(QStringLiteral("structuredContent")).toObject().value(QStringLiteral("code")).toString(),
                 QStringLiteral("unknown_tool"));
        QCOMPARE(mcpPost(server, rpc(7, QStringLiteral("resources/list")), token).second.value(QStringLiteral("error")).toObject()
                     .value(QStringLiteral("code")).toInt(), -32601);
    }

    void mcpTestToolsDriveTheAssistantLikeAPerson()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                        {QStringLiteral("completion"), QStringLiteral("tools")})});
        fake.chats = {FakeOllama::chat({}, "selection_replace", {{"text","更加详细具体的一句话，包含原来的意思。"},{"expected","原来的句子。"}}),
                      FakeOllama::chat({"已替换"})};
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.selectionText = QStringLiteral("原来的句子。");
        engine.documentText = QStringLiteral("原来的句子。");
        openoffice::MainWindow window(&engine);
        openFixture(window, engine, "text-table.docx");
        openoffice::McpServer server(&window, true);
        QString error;
        QVERIFY2(server.listen(0, &error), qPrintable(error));

        const QJsonObject asked = mcpCall(server, 1, QStringLiteral("test.ask"), {{QStringLiteral("text"), QStringLiteral("详细点")}})
                                      .value(QStringLiteral("structuredContent")).toObject();
        QVERIFY2(asked.value(QStringLiteral("ok")).toBool(), QJsonDocument(asked).toJson().constData());
        QVERIFY(asked.value(QStringLiteral("buttons")).toArray().contains(QStringLiteral("执行")));
        const QJsonArray said = asked.value(QStringLiteral("said")).toArray();
        QCOMPARE(said.first().toObject().value(QStringLiteral("text")).toString(), QStringLiteral("详细点"));
        QVERIFY(said.last().toObject().value(QStringLiteral("text")).toString().contains("更加详细具体的一句话，包含原来的意思。"));

        // Pressing a reply button runs its command; the editor answers a moment later.
        QTimer::singleShot(500, &window, [&engine] {
            engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已替换选中的文字，可以撤销。"));
        });
        const QJsonObject pressed = mcpCall(server, 2, QStringLiteral("test.press"), {{QStringLiteral("button"), QStringLiteral("执行")}})
                                        .value(QStringLiteral("structuredContent")).toObject();
        QVERIFY2(pressed.value(QStringLiteral("ok")).toBool(), QJsonDocument(pressed).toJson().constData());
        QCOMPARE(engine.lastCommandName, QStringLiteral("selection.replace"));
        QCOMPARE(engine.lastCommandArguments.value(QStringLiteral("text")).toString(), QStringLiteral("更加详细具体的一句话，包含原来的意思。"));

        const QJsonObject state = mcpCall(server, 3, QStringLiteral("test.state")).value(QStringLiteral("structuredContent")).toObject();
        QVERIFY(state.value(QStringLiteral("documentOpened")).toBool());
        QCOMPARE(state.value(QStringLiteral("ai")).toObject().value(QStringLiteral("state")).toString(), QStringLiteral("ready"));
        QCOMPARE(mcpCall(server, 4, QStringLiteral("test.quick"), {{QStringLiteral("id"), QStringLiteral("no-such")}})
                     .value(QStringLiteral("structuredContent")).toObject().value(QStringLiteral("code")).toString(),
                 QStringLiteral("no_quick_action"));
        QCOMPARE(mcpCall(server, 5, QStringLiteral("test.press"), {{QStringLiteral("button"), QStringLiteral("不存在的按钮")}})
                     .value(QStringLiteral("structuredContent")).toObject().value(QStringLiteral("code")).toString(),
                 QStringLiteral("no_button"));
    }

    void relocationPlanChecksTheChosenFolder()
    {
        QTemporaryDir root;
        QVERIFY(QDir(root.path()).mkpath(QStringLiteral("apps/OpenOffice/models")));
        QVERIFY(QDir(root.path()).mkpath(QStringLiteral("other/OpenOffice")));
        QVERIFY(QDir(root.path()).mkpath(QStringLiteral("empty")));
        const QString source = root.filePath(QStringLiteral("apps/OpenOffice"));
        QString error;
        const openoffice::RelocationPlan plan = openoffice::planRelocation(source, root.filePath(QStringLiteral("empty")), &error);
        QVERIFY2(plan.valid(), qPrintable(error));
        QCOMPARE(plan.target, QDir::cleanPath(root.filePath(QStringLiteral("empty/OpenOffice"))));
        QVERIFY(plan.sameVolume);
        QVERIFY(QDir(root.filePath(QStringLiteral("empty"))).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden));
        const auto refused = [&](const QString& chosen, const QString& reason) {
            QString why;
            return !openoffice::planRelocation(source, chosen, &why).valid() && why.contains(reason);
        };
        QVERIFY(refused(root.filePath(QStringLiteral("apps")), QStringLiteral("已经在这个位置")));
        QVERIFY(refused(root.filePath(QStringLiteral("apps/OpenOffice/models")), QStringLiteral("自己的文件夹里面")));
        QVERIFY(refused(source, QStringLiteral("自己的文件夹里面")));
        QVERIFY(refused(root.filePath(QStringLiteral("other")), QStringLiteral("已经存在")));
        QVERIFY(refused(root.filePath(QStringLiteral("missing")), QStringLiteral("不是一个文件夹")));
    }

    void relocationHelperMovesTheFolderShortcutsAndUninstallEntry()
    {
        // Same drive (a rename) here; another drive (a verified copy) when the build folder is on one.
        runRelocationHelper(QDir::tempPath());
        if (QTest::currentTestFailed()) return;
        if (QStorageInfo(QDir::tempPath()).rootPath().compare(QStorageInfo(QDir::currentPath()).rootPath(), Qt::CaseInsensitive) != 0)
            runRelocationHelper(QDir::currentPath());
    }

    void relocateAsksConfirmsAndClosesWithThePlan()
    {
        QTemporaryDir destination;
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        window.show();
        QString offered;
        window.setRelocationFolderChooser([&](const QString& start) {
            offered = start;
            return QString();
        });
        window.relocateApplication(); // cancelled in the folder dialog
        QCOMPARE(offered, QFileInfo(QCoreApplication::applicationDirPath()).absolutePath());
        QVERIFY(!window.relocationPlan().valid());

        window.setRelocationFolderChooser([&](const QString&) { return destination.path(); });
        answerRelocation(QStringLiteral("取消"));
        window.relocateApplication();
        QVERIFY(!window.relocationPlan().valid());
        QVERIFY(window.isVisible());

        answerRelocation(QStringLiteral("迁移并重新打开"));
        window.relocateApplication();
        QVERIFY(window.relocationPlan().valid());
        QCOMPARE(window.relocationPlan().target,
                 QDir(destination.path()).filePath(QFileInfo(QCoreApplication::applicationDirPath()).fileName()));
        QTRY_VERIFY(!window.isVisible()); // it closes; main() starts the helper after the program exits
        QVERIFY(!QFileInfo::exists(window.relocationPlan().target)); // nothing moved yet
    }

    void assistantHostCommandsUseTheWindowsOwnFlows()
    {
        ControlledEngine engine;
        openoffice::MainWindow window(&engine);
        auto* panel = window.findChild<openoffice::AssistantBall*>(QStringLiteral("assistantBall"));
        panel->submitText(QStringLiteral("/状态"));
        QCOMPARE(panel->lastMessageText(), QStringLiteral("当前没有打开的文档。"));
        panel->submitText(QStringLiteral("/新建"));
        QCOMPARE(engine.createCalls, 1);
        QCOMPARE(engine.lastTitle, QStringLiteral("文档1.docx"));
        QVERIFY(panel->working());
        engine.complete(engine.lastId, openoffice::EngineOperation::Create, true, QString());
        QTRY_VERIFY(!panel->working());
        QCOMPARE(panel->lastMessageText(), QStringLiteral("test complete"));
        panel->submitText(QStringLiteral("/状态"));
        QVERIFY(panel->lastMessageText().startsWith(QStringLiteral("文档1.docx")));

        window.setSaveDestinationChooser([](const QString&, openoffice::DocumentKind) { return QString(); });
        panel->submitText(QStringLiteral("/保存"));
        QCOMPARE(engine.saveCalls, 0); // the person cancelled the save dialog
        QVERIFY(panel->lastMessageText().startsWith(QStringLiteral("没有开始")));
        QVERIFY(!panel->working());

        // The document is read first (an editor answers reads), then the missing AI is explained.
        engine.answerReads = true;
        const int before = panel->messageCount();
        panel->submitText(QStringLiteral("帮我写一段安全培训总结"));
        // No local AI here: the answer is a setup card, never a made-up reply.
        QTRY_VERIFY_WITH_TIMEOUT(panel->messageCount() == before + 2, 8000);
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("Ollama")));
        QVERIFY(!panel->working());
        QCOMPARE(engine.editorCommandCalls, 0);
        panel->submitText(QStringLiteral("/命令"));
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("/插入 文字")));
    }

    void failedSaveBeforeCloseRestoresUsableEditorAndCancelsCloseIntent()
    {
        ControlledEngine engine;
        engine.closeHandshake = true;
        openoffice::MainWindow window(&engine);
        window.show();
        window.selectDocument(QStringLiteral(PROJECT_FIXTURES_DIR "/text-table.docx"));
        window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->trigger();
        engine.complete(engine.lastId, openoffice::EngineOperation::Open, true, engine.lastPath);
        QTRY_VERIFY(window.documentOpened());
        engine.changeModified(true);
        auto* title = window.findChild<QLabel*>(QStringLiteral("editorDocumentTitleLabel"));
        QTRY_VERIFY(title->text().contains(QStringLiteral("未保存")));

        answerClosePrompt(QMessageBox::Save);
        QVERIFY(!window.close());
        engine.complete(engine.lastId, openoffice::EngineOperation::Save, false, QString());
        QTRY_COMPARE(window.findChild<QLabel*>(QStringLiteral("activityStatusLabel"))->text(),
                     QStringLiteral("test failed"));
        QVERIFY(engine.view->isEnabled());
        QVERIFY(window.isVisible());
        QVERIFY(engine.documentModified());
        QVERIFY(title->text().contains(QStringLiteral("未保存")));
        QVERIFY(window.findChild<QAction*>(QStringLiteral("saveDocumentAction"))->isEnabled());
        engine.changeModified(false);
        QCoreApplication::processEvents();
        QCOMPARE(engine.closeCalls, 0);
        QVERIFY(window.isVisible());
    }

    void runAllDisablesSingleStepButtonsAndPreventsDuplicateClicks()
    {
        QWidget anchor;
        anchor.resize(900, 640);
        openoffice::AssistantBall ball(&anchor);
        ball.expand();
        int singleClicks = 0, allClicks = 0;
        connect(&ball, &openoffice::AssistantBall::correctionRequested, this, [&singleClicks](int) { ++singleClicks; });
        connect(&ball, &openoffice::AssistantBall::allCorrectionsRequested, this, [&allClicks] { ++allClicks; });
        ball.showCorrections(QStringLiteral("起草演示文稿"), {
            {QStringLiteral("第 1 页"), QStringLiteral("封面"), QStringLiteral("封面页")},
            {QStringLiteral("第 2 页"), QStringLiteral("目录"), QStringLiteral("议程页")},
            {QStringLiteral("第 3 页"), QStringLiteral("总结"), QStringLiteral("收尾页")}
        }, QStringLiteral("共 3 页"), true, [] {});

        QList<QPushButton*> stepButtons;
        for (auto* btn : ball.findChildren<QPushButton*>())
            if (btn->text() == QStringLiteral("执行")) stepButtons << btn;
        QCOMPARE(stepButtons.size(), 3);
        QVERIFY(stepButtons[0]->isEnabled());
        QVERIFY(!stepButtons[1]->isEnabled());

        QVERIFY(ball.clickCardAction(QStringLiteral("全部执行")));
        QCOMPARE(allClicks, 1);
        for (auto* btn : stepButtons) QVERIFY(!btn->isEnabled());

        // Mid-batch completion of step 0 must NOT re-enable step 1 while Run-All is active!
        ball.markCorrection(0, true);
        QCOMPARE(stepButtons[0]->text(), QStringLiteral("已执行"));
        for (auto* btn : stepButtons) QVERIFY(!btn->isEnabled());
        stepButtons[1]->click();
        QCOMPARE(singleClicks, 0);

        ball.markCorrection(1, true);
        ball.markCorrection(2, true);
        ball.finishAllCorrections();
        for (auto* btn : stepButtons) {
            QCOMPARE(btn->text(), QStringLiteral("已执行"));
            QVERIFY(!btn->isEnabled());
        }
    }

    void clarifyingReplyHidesInsertAndPreviewWarnsUnverifiedNumbers()
    {
        FakeOllama fake;
        fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                        {QStringLiteral("completion"), QStringLiteral("tools")})});
        const QString longClarifying = QStringLiteral(
            "为了帮您写出更贴合需求、更有针对性的年度工作汇报，请先告诉我以下几个关键问题，方便我为您量身定制内容与版式：\n"
            "1. 这份工作汇报主要面向哪位领导、管理层还是业务部门团队？\n"
            "2. 您最希望在汇报中重点突出哪几项阶段性工作成果和关键里程碑事件？\n"
            "3. 目前是否已经有需要呈现的真实业务数据、客户反馈或财务指标可以提供给我？\n"
            "4. 这份汇报的预计字数范围、整体语气风格以及排版格式有哪些具体要求？\n"
            "5. 是否需要在文末预留汇报人、部门、日期或其他必填栏目并用【】留空？\n"
            "6. 这次汇报是否还有需要管理层协调解决的具体风险点、资源需求或后续推进节点？\n"
            "7. 您是否希望在文末补充下一阶段的重点工作计划、责任分工和对应的时间安排表？");
        QVERIFY(longClarifying.size() >= 300);
        const QString dirtyInsert = QStringLiteral(
            "好的，我来为您起草以下简报：\n\n"
            "# 新品简报\n\n产品售价 199 元，预计首月销量增长 45%。<tool_response>{\"ok\":true}</tool_response>\"}}");
        fake.chats = {
            FakeOllama::chat({longClarifying}),
            FakeOllama::chat({}, QStringLiteral("text_insert"), {{QStringLiteral("text"), dirtyInsert}, {QStringLiteral("format"), QStringLiteral("markdown")}}),
            FakeOllama::chat({QStringLiteral("已写入文档。")})
        };
        ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
        ControlledEngine engine;
        engine.answerReads = true;
        engine.documentText = QStringLiteral("新品定价 199 元。");
        openoffice::MainWindow window(&engine);
        auto* panel = window.assistantBall();
        openFixture(window, engine, "text-table.docx");
        panel->expand();
        QTRY_COMPARE(window.localAssistant()->state(), openoffice::LocalAiState::Ready);

        // P5: clarifying question list >= 300 chars must NOT show "插入文档" or "替换全文".
        panel->submitText(QStringLiteral("帮我写一份汇报"));
        QTRY_VERIFY(!panel->working() && fake.chatRequests().size() == 1);
        for (auto* btn : panel->findChildren<QPushButton*>()) {
            if (!btn->isVisible()) continue;
            QVERIFY(btn->text() != QStringLiteral("插入文档"));
            QVERIFY(btn->text() != QStringLiteral("替换全文"));
        }

        // P2 + P3: text.insert sanitizes protocol fragments/filler AND warns about unverified "45%".
        panel->submitText(QStringLiteral("写一份新品简报"));
        QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("草稿含原文未提供的新数字")));
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("45%")));
        QVERIFY(!panel->lastMessageText().contains(QStringLiteral("<tool_response>")));
        QVERIFY(panel->lastMessageText().contains(QStringLiteral("已去掉开头的说明")));
        QVERIFY(panel->clickCardAction(QStringLiteral("执行")));
        QTRY_COMPARE(engine.lastCommandName, QStringLiteral("text.insert"));
        const QString sentText = engine.lastCommandArguments["text"].toString();
        QVERIFY(!sentText.contains(QStringLiteral("<tool_response>")));
        QVERIFY(!sentText.contains(QStringLiteral("好的，我来为您起草")));
        QVERIFY(!sentText.endsWith(QStringLiteral("\"}}")));
        engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已插入 28 个字符。"));
        QTRY_COMPARE(fake.chatRequests().size(), 3);
    }

    void roundThreeUiFixes()
    {
        // 1. B-117-7 (no open document): on home screen, model calls text_insert directly ->
        //    card title is "新建文档并写入"; clicking "执行" once creates 1 doc, keeps conversation alive, and writes draft!
        {
            FakeOllama fake;
            fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                            {QStringLiteral("completion"), QStringLiteral("tools")})});
            fake.chats = {
                FakeOllama::chat({}, QStringLiteral("text_insert"),
                    {{QStringLiteral("text"), QStringLiteral("# 请假条\n\n因明天上午去医院复查，申请请半天假。")},
                     {QStringLiteral("format"), QStringLiteral("markdown")}}),
                FakeOllama::chat({QStringLiteral("已为您新建文档并写入请假条。")})
            };
            ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
            ControlledEngine engine;
            engine.answerReads = true;
            openoffice::MainWindow window(&engine);
            auto* panel = window.assistantBall();
            panel->expand();
            QTRY_COMPARE(window.localAssistant()->state(), openoffice::LocalAiState::Ready);

            panel->submitText(QStringLiteral("帮我写一份请假条，明天上午去医院复查，请半天假"));
            QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("请假条")));
            QVERIFY(panel->clickCardAction(QStringLiteral("执行")));
            // Engine receives Create(Text) first, then text.insert automatically on the newly opened doc!
            QTRY_COMPARE(engine.createCalls, 1);
            engine.complete(engine.lastId, openoffice::EngineOperation::Create, true, {});
            QTRY_COMPARE(engine.lastCommandName, QStringLiteral("text.insert"));
            QVERIFY(engine.lastCommandArguments["text"].toString().contains(QStringLiteral("复查")));
            engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已插入 24 个字符。"));
            QTRY_COMPARE(fake.chatRequests().size(), 2);
            QCOMPARE(engine.createCalls, 1); // strictly 1 document created!
        }

        // 2. B-134-1 (already wrote this turn): long confirmation reply after format.paragraphs must NOT show "插入文档"/"替换全文";
        //    and clicking "替换全文" on a short draft over a long document triggers "确认替换全文" confirmation card.
        {
            FakeOllama fake;
            fake.running({FakeOllama::model(QStringLiteral("fake-qwen3:test"), 1.2, QStringLiteral("qwen3"),
                                            {QStringLiteral("completion"), QStringLiteral("tools")})});
            const QString longConfirm = QStringLiteral(
                "已按段落层级分别完成全部排版设置：第一段标题设为黑体二号并居中对齐，第二段、第四段与第六段小标题设为黑体三号加粗，"
                "其余正文段落统一设为仿宋三号、首行缩进两字符以及固定值二十八磅行距，整篇结构清晰整齐。");
            QVERIFY(longConfirm.size() >= 80);
            const QString shortDraft = QStringLiteral(
                "# 简短通知\n\n明天上午九点在三楼会议室召开项目周会，请各组负责人准时参加并提前准备好本周进展汇报材料，谢谢配合。");
            fake.chats = {
                FakeOllama::chat({}, QStringLiteral("format_paragraphs"), {{QStringLiteral("paragraphs"), QStringLiteral("1")}, {QStringLiteral("bold"), true}}),
                FakeOllama::chat({longConfirm}),
                FakeOllama::chat({shortDraft})
            };
            ScopedEnvironment url("OPEN_OFFICE_OLLAMA_URL", fake.url());
            ControlledEngine engine;
            engine.answerReads = true;
            engine.documentText = QStringLiteral("这是一篇很长的既有项目文档正文内容，用于验证替换全文的字数保护机制是否正常工作。").repeated(8);
            openoffice::MainWindow window(&engine);
            auto* panel = window.assistantBall();
            openFixture(window, engine, "text-table.docx");
            panel->expand();
            QTRY_COMPARE(window.localAssistant()->state(), openoffice::LocalAiState::Ready);
            QTRY_VERIFY(!panel->working());

            // 2a. Turn that wrote to the document must NEVER show "插入文档" or "替换全文" on its final reply.
            panel->submitText(QStringLiteral("把第一段加粗"));
            QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("第 1 段")));
            QVERIFY(panel->clickCardAction(QStringLiteral("执行")));
            QTRY_COMPARE(engine.lastCommandName, QStringLiteral("format.paragraphs"));
            engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已设置 1 段的格式，可以撤销。"));
            QTRY_COMPARE(fake.chatRequests().size(), 2);
            QTRY_VERIFY(!panel->working());
            QVERIFY(!panel->clickCardAction(QStringLiteral("插入文档")));
            QVERIFY(!panel->clickCardAction(QStringLiteral("替换全文")));

            // 2b. Pure chat draft (<50% of existing doc length) shows "替换全文", and clicking it asks "确认替换全文" first!
            panel->submitText(QStringLiteral("帮我草拟一则简短会议通知"));
            QTRY_COMPARE(fake.chatRequests().size(), 3);
            QTRY_VERIFY(!panel->working());
            const quint64 lastCmdBefore = engine.lastCommandId;
            QVERIFY(panel->clickCardAction(QStringLiteral("替换全文")));
            QTRY_VERIFY(panel->lastMessageText().contains(QStringLiteral("确定要覆盖整篇文档吗")));
            QCOMPARE(engine.lastCommandId, lastCmdBefore); // NOT overwritten before second confirmation!
            QVERIFY(panel->clickCardAction(QStringLiteral("确认替换")));
            QTRY_COMPARE(engine.lastCommandName, QStringLiteral("text.insert"));
            engine.completeCommand(engine.lastCommandId, true, QStringLiteral("已插入 56 个字符。"));
        }
    }

private:
    QTemporaryDir m_settings; // its settings.ini: a file QSettings may replace (a QTemporaryFile may not be)
};

QTEST_MAIN(NativeUiTest)
#include "native_ui_test.moc"
