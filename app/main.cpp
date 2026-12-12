#include "engine/onlyoffice_engine_adapter.h"
#include "ui/brand_icon.h"
#include "ui/single_instance.h"
#include <QQueue>
#include "ui/main_window.h"
#include "ui/mcp_server.h"
#include "ui/relocation.h"

#include <QAction>
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QDebug>
#include <QPixmap>
#include <QStyleFactory>
#include <QTimer>

namespace {
bool writeNewJson(const QString& path, const QJsonObject& object)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return false;
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    return file.write(bytes) == bytes.size();
}

bool actionEnabled(QObject& object, const char* name)
{
    const auto* action = object.findChild<QAction*>(QString::fromLatin1(name));
    return action && action->isEnabled();
}
}

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
#ifdef OPEN_OFFICE_WITH_ONLYOFFICE
    // Chromium arguments are not host options. Dispatch before parser.process().
    for (const auto& argument : app.arguments()) {
        if (!argument.startsWith(QStringLiteral("--type="))) continue;
        openoffice::OnlyOfficeEngineAdapter subprocess;
        const auto root = QCoreApplication::applicationDirPath();
        const auto init = subprocess.initializeNative(root, QDir(root).filePath(QStringLiteral("openoffice-profile")), argc, argv);
        if (!init.ok) return 4;
        bool used = false;
        const int result = subprocess.runNativeEventLoop(used);
        return used ? result : 4;
    }
#endif
    QApplication::setApplicationName(QStringLiteral("Open Office"));
    QApplication::setApplicationVersion(QStringLiteral(OPEN_OFFICE_VERSION));
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Open Office development build."));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({QStringLiteral("disable-gpu"), QStringLiteral("Disable GPU acceleration in the native editor.")});
    parser.addOption({QStringLiteral("select"), QStringLiteral("Select a local file for metadata only."), QStringLiteral("path")});
    parser.addOption({QStringLiteral("open"), QStringLiteral("Open a local document with the native engine."), QStringLiteral("path")});
    parser.addOption({QStringLiteral("onlyoffice-runtime"), QStringLiteral("Verified native runtime beside this executable."), QStringLiteral("path")});
    parser.addOption({QStringLiteral("engine-profile"), QStringLiteral("Separate local profile for this development build."), QStringLiteral("path")});
    parser.addOption({QStringLiteral("smoke-report"), QStringLiteral("Write a new JSON launch report; never overwrite."), QStringLiteral("path")});
    parser.addOption({QStringLiteral("snapshot"), QStringLiteral("Write a new PNG of this application's rendered window."), QStringLiteral("path")});
    parser.addOption({QStringLiteral("exit-after-ms"), QStringLiteral("Exit after rendering, for local smoke tests."), QStringLiteral("milliseconds")});
    parser.addOption({QStringLiteral("mcp-port"), QStringLiteral("Serve the assistant's commands over MCP on 127.0.0.1 (0: any free port); "
                                                                 "the URL and token go to mcp-endpoint.json in the profile."), QStringLiteral("port")});
    parser.addOption({QStringLiteral("mcp-test"), QStringLiteral("With --mcp-port: also the test tools that drive the assistant like a person.")});
    parser.addOption({QStringLiteral("background-window"), QStringLiteral("Development: put the window off the screens and never "
                                                                       "activate it, for automated checks.")});
    parser.addOption({QStringLiteral("relocation-log"), QStringLiteral("Report how moving the program went (started by the move helper)."), QStringLiteral("path")});
    parser.process(app);
    if (parser.isSet(QStringLiteral("select")) && parser.isSet(QStringLiteral("open")))
        parser.showHelp(2);

    openoffice::SingleInstance instance;
    if (openoffice::SingleInstance::eligible(parser.optionNames())) {
        const auto role = instance.start(openoffice::SingleInstance::channel(QCoreApplication::applicationDirPath()),
                                         parser.value(QStringLiteral("open")));
        if (role == openoffice::SingleInstance::Forwarded) return 0;
        if (role == openoffice::SingleInstance::Failed) {
            QMessageBox::warning(nullptr, QStringLiteral("Open Office"), QStringLiteral("无法联系已有窗口，请稍后再试。"));
            return 5;
        }
    }
    QApplication::setWindowIcon(openoffice::brandIcon());
    QApplication::setOrganizationName(QStringLiteral("Open Office Project"));
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QApplication::setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 10));

    openoffice::OnlyOfficeEngineAdapter engine;
#ifdef OPEN_OFFICE_WITH_ONLYOFFICE
    const QString runtimeRoot = parser.isSet(QStringLiteral("onlyoffice-runtime"))
        ? parser.value(QStringLiteral("onlyoffice-runtime")) : QCoreApplication::applicationDirPath();
    const QString profileRoot = parser.isSet(QStringLiteral("engine-profile"))
        ? parser.value(QStringLiteral("engine-profile"))
        : QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("openoffice-profile"));
    const auto initialization = engine.initializeNative(runtimeRoot, profileRoot, argc, argv);
    if (!initialization.ok) {
        qCritical().noquote() << initialization.code << initialization.message;
        if (parser.isSet(QStringLiteral("smoke-report"))) {
            writeNewJson(parser.value(QStringLiteral("smoke-report")),
                {{QStringLiteral("application"), QApplication::applicationName()},
                 {QStringLiteral("engine_connected"), false},
                 {QStringLiteral("initialization_error"), initialization.code},
                 {QStringLiteral("message"), initialization.message}});
        } else {
            QMessageBox::critical(nullptr, QStringLiteral("Open Office 启动失败"), initialization.message);
        }
        return 4;
    }
#endif
    openoffice::MainWindow window(&engine);
    window.resize(1240, 800);
    QQueue<QString> requests;
    QTimer dispatch;
    dispatch.setInterval(50);
    QObject::connect(&dispatch, &QTimer::timeout, &window, [&] {
        if (window.documentBusy() || QApplication::activeModalWidget()) return;
        dispatch.stop();
        const auto path = requests.dequeue();
        window.selectDocument(path);
        if (QFileInfo(window.selectedDocumentPath()) == QFileInfo(path))
            window.findChild<QAction*>(QStringLiteral("openDocumentAction"))->trigger();
        if (!requests.isEmpty()) dispatch.start();
    });
    QObject::connect(&instance, &openoffice::SingleInstance::requested, &window, [&](const QString& path) {
        if (window.isMinimized()) window.setWindowState(window.windowState() & ~Qt::WindowMinimized);
        window.raise();
        window.activateWindow();
        if (!path.isEmpty()) {
            requests.enqueue(path);
            dispatch.start();
        }
    }, Qt::QueuedConnection);
#ifdef OPEN_OFFICE_WITH_ONLYOFFICE
    window.setAssistantJournalPath(QDir(profileRoot).filePath(QStringLiteral("assistant-commands.jsonl")));
    window.setConversationFolder(QDir(profileRoot).filePath(QStringLiteral("conversations")));
    if (parser.isSet(QStringLiteral("mcp-port"))) {
        auto* mcp = new openoffice::McpServer(&window, parser.isSet(QStringLiteral("mcp-test")), &window);
        QString error;
        const QString endpoint = QDir(profileRoot).filePath(QStringLiteral("mcp-endpoint.json"));
        if (!mcp->listen(static_cast<quint16>(parser.value(QStringLiteral("mcp-port")).toUInt()), &error)
            || !mcp->writeEndpoint(endpoint, &error))
            qWarning().noquote() << "MCP server not started:" << error;
    }
#endif
    if (parser.isSet(QStringLiteral("select")))
        window.selectDocument(parser.value(QStringLiteral("select")));
    if (parser.isSet(QStringLiteral("open")))
        window.selectDocument(parser.value(QStringLiteral("open")));
    if (parser.isSet(QStringLiteral("background-window"))) {
        // Automated checks run beside the person's work: nothing covers their screens
        // or takes the keyboard, and a slideshow stays inside the window.
        window.setAttribute(Qt::WA_ShowWithoutActivating);
        window.setSlideshowKeepsWindowPlace(true);
        window.move(-30000, -30000);
    }
    window.show();
    if (parser.isSet(QStringLiteral("relocation-log"))) {
        const auto outcome = openoffice::readRelocationLog(parser.value(QStringLiteral("relocation-log")));
        QTimer::singleShot(300, &window, [&window, outcome] {
            const QString text = openoffice::relocationMessage(outcome);
            if (outcome.moved) QMessageBox::information(&window, QStringLiteral("迁移完成"), text);
            else QMessageBox::warning(&window, QStringLiteral("没有迁移"), text);
        });
    }
    if (parser.isSet(QStringLiteral("open"))) {
        QTimer::singleShot(0, &window, [&window] {
            if (auto* action = window.findChild<QAction*>(QStringLiteral("openDocumentAction")))
                action->trigger();
        });
    }

    const bool hasArtifacts = parser.isSet(QStringLiteral("smoke-report")) || parser.isSet(QStringLiteral("snapshot"));
    bool artifactFailure = false;
    if (hasArtifacts) {
        QTimer::singleShot(450, &window, [&]() {
            bool artifactsOk = true;
            bool screenshotSaved = false;
            if (parser.isSet(QStringLiteral("snapshot"))) {
                QFile imageFile(parser.value(QStringLiteral("snapshot")));
                screenshotSaved = imageFile.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                    && window.grab().save(&imageFile, "PNG");
                artifactsOk = screenshotSaved;
            }
            if (parser.isSet(QStringLiteral("smoke-report"))) {
                const auto capabilities = engine.capabilities();
                const QJsonObject report{
                    {QStringLiteral("application"), QApplication::applicationName()},
                    {QStringLiteral("version"), QApplication::applicationVersion()},
                    {QStringLiteral("qt_version"), QString::fromLatin1(qVersion())},
                    {QStringLiteral("platform_plugin"), QApplication::platformName()},
                    {QStringLiteral("prototype"), true},
                    {QStringLiteral("window_rendered"), window.isVisible()},
                    {QStringLiteral("disable_gpu_requested"), parser.isSet(QStringLiteral("disable-gpu"))},
                    {QStringLiteral("engine_connected"), capabilities.available},
                    {QStringLiteral("engine_lazy_loaded"), engine.property("runtime_check_us").isValid()},
                    {QStringLiteral("runtime_check_us"), engine.property("runtime_check_us").toLongLong()},
                    {QStringLiteral("engine_load_policy"), QStringLiteral("on_demand")},
                    {QStringLiteral("cef_initialized"), engine.property("cef_initialized").toBool()},
                    {QStringLiteral("default_profile_created"), QDir(QCoreApplication::applicationDirPath())
                        .exists(QStringLiteral("openoffice-profile"))},
                    {QStringLiteral("office_open_edit_save"), capabilities.available
                        ? QStringLiteral("runtime_checked_roundtrip_not_verified_by_smoke")
                        : QStringLiteral("not_connected")},
                    {QStringLiteral("engine_save_enabled"), actionEnabled(window, "saveDocumentAction")},
                    {QStringLiteral("select_file_enabled"), actionEnabled(window, "selectFileAction")},
                    {QStringLiteral("snapshot_saved"), screenshotSaved},
                    {QStringLiteral("snapshot_kind"), QStringLiteral("application QWidget render; native CEF child content requires desktop capture")},
                    {QStringLiteral("width"), window.width()},
                    {QStringLiteral("height"), window.height()}
                };
                artifactsOk = writeNewJson(parser.value(QStringLiteral("smoke-report")), report) && artifactsOk;
            }
            if (!artifactsOk) {
                artifactFailure = true;
                qWarning() << "Could not write the requested new smoke artifacts.";
                window.close();
            }
        });
    }
    if (parser.isSet(QStringLiteral("exit-after-ms"))) {
        bool ok = false;
        const int delay = parser.value(QStringLiteral("exit-after-ms")).toInt(&ok);
        if (!ok || delay < 600 || delay > 60000)
            return 2;
        // Closing the real host must use the same save/CEF handshake as its UI.
        QTimer::singleShot(delay, &window, &QWidget::close);
    }
    const int result = app.exec();
#ifdef OPEN_OFFICE_WITH_ONLYOFFICE
    engine.shutdownNative();
#endif
    // 迁移: the program folder can only move once nothing runs from it; the helper waits for that.
    const openoffice::RelocationPlan relocation = window.relocationPlan();
    if (relocation.valid()) {
        QString error;
        if (!openoffice::startRelocation(relocation, &error))
            QMessageBox::warning(nullptr, QStringLiteral("没有迁移"),
                                 QStringLiteral("没能启动迁移程序（%1）。Open Office 还在原来的位置。").arg(error));
    }
    return result == 0 && artifactFailure ? 3 : result;
}
