#include "onlyoffice_engine_adapter.h"
#include "native_backend.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLibrary>
#include <QThread>
#include <vector>

namespace openoffice {
namespace {
EngineResult unavailable()
{
    return {false, QStringLiteral("engine_unavailable"), QStringLiteral("原生编辑器尚未就绪。")};
}
}

struct OnlyOfficeEngineAdapter::Native {
    QString runtime;
    QString profile;
    std::vector<QByteArray> arguments;
    QLibrary library;
    std::unique_ptr<NativeBackend> engine;
    EngineResult status;
    bool attempted = false;
    bool dark = false;
    WritingFeel feel;
};

OnlyOfficeEngineAdapter::OnlyOfficeEngineAdapter(QObject* parent) : OfficeEngine(parent) {}
OnlyOfficeEngineAdapter::~OnlyOfficeEngineAdapter() = default;

EngineResult OnlyOfficeEngineAdapter::initializeNative(const QString& runtimeRoot,
    const QString& profileRoot, int argc, char** argv)
{
    if (!qobject_cast<QApplication*>(QCoreApplication::instance())
        || QThread::currentThread() != qApp->thread() || thread() != qApp->thread())
        return {false, QStringLiteral("wrong_thread"), QStringLiteral("请在界面线程初始化。")};
    if (native_) return {false, QStringLiteral("already_initialized"), QStringLiteral("已初始化。")};
    QElapsedTimer timer;
    timer.start();
    const QString runtime = QFileInfo(runtimeRoot).canonicalFilePath();
    if (runtime.isEmpty() || runtime.compare(QFileInfo(QCoreApplication::applicationDirPath()).canonicalFilePath(),
                                              Qt::CaseInsensitive) != 0)
        return {false, QStringLiteral("runtime_location_mismatch"), QStringLiteral("运行依赖必须与程序入口位于同一目录。")};
    const QDir directory(runtime);
    for (const auto* name : {"openoffice_native_engine.dll", "openoffice_qt6_documentscore.dll",
            "ascdocumentscore.dll", "libcef.dll", "editors_helper.exe", "Qt6PrintSupport.dll",
            "converter/x2t.exe", "converter/empty/zh-CN/new.docx", "editors/web-apps/apps/api/documents/index.html"}) {
        const QFileInfo file(directory.filePath(QString::fromLatin1(name)));
        if (!file.isFile() || !file.isReadable())
            return {false, QStringLiteral("runtime_incomplete"), QStringLiteral("缺少运行依赖：") + file.fileName()};
    }
    if (!QFileInfo(directory.filePath(QStringLiteral("dictionaries"))).isDir())
        return {false, QStringLiteral("runtime_incomplete"), QStringLiteral("缺少字典目录。")};
    setProperty("runtime_check_us", timer.nsecsElapsed() / 1000);
    if (profileRoot.isEmpty() || !QDir::isAbsolutePath(profileRoot)
        || QFileInfo(QDir::cleanPath(profileRoot)) == QFileInfo(runtime))
        return {false, QStringLiteral("invalid_profile"), QStringLiteral("请提供独立的绝对路径作为引擎用户目录。")};
    if (!QDir().mkpath(profileRoot))
        return {false, QStringLiteral("profile_unwritable"), QStringLiteral("无法创建引擎用户目录。")};
    native_ = std::make_unique<Native>();
    native_->runtime = runtime;
    native_->profile = profileRoot;
    bool subprocess = false;
    for (int i = 0; argv && i < argc; ++i) {
        native_->arguments.emplace_back(argv[i]);
        subprocess |= native_->arguments.back().startsWith("--type=");
    }
    native_->status = {true, QStringLiteral("runtime_ready"), {}};
    return subprocess ? ensureLoaded() : native_->status;
}

EngineResult OnlyOfficeEngineAdapter::ensureLoaded()
{
    if (!native_) return unavailable();
    if (QThread::currentThread() != thread())
        return {false, QStringLiteral("wrong_thread"), QStringLiteral("请在界面线程加载编辑器。")};
    auto& n = *native_;
    if (n.attempted) return n.status;
    n.attempted = true;
    n.status = unavailable();
    n.library.setFileName(QDir(n.runtime).filePath(QStringLiteral("openoffice_native_engine.dll")));
    // Widgets, queued callbacks and Qt resources may outlive the last document.
    n.library.setLoadHints(QLibrary::PreventUnloadHint);
    auto create = reinterpret_cast<CreateNativeBackend>(n.library.resolve("openOfficeCreateEngineV1"));
    const auto version = reinterpret_cast<NativeBackendInterface>(n.library.resolve("openOfficeEngineInterface"));
    if (create && (!version || qstrcmp(version(), OPEN_OFFICE_ENGINE_INTERFACE) != 0)) {
        n.status = {false, QStringLiteral("plugin_version_mismatch"),
                    QStringLiteral("程序文件的版本不一致（openoffice_native_engine.dll 来自另一个版本），请重新安装 Open Office。")};
        qCritical().noquote() << n.status.message;
        emit capabilitiesChanged();
        return n.status;
    }
    if (create) n.engine.reset(create());
    if (!n.engine) {
        n.status = {false, QStringLiteral("plugin_load_failed"),
                    QStringLiteral("编辑引擎没有加载成功，请重新安装 Open Office。（%1）").arg(n.library.errorString())};
        qCritical().noquote() << n.status.message;
        emit capabilitiesChanged();
        return n.status;
    }
    auto* backend = n.engine.get();
    connect(backend, &OfficeEngine::operationFinished, this, &OfficeEngine::operationFinished);
    connect(backend, &OfficeEngine::modifiedChanged, this, &OfficeEngine::modifiedChanged);
    connect(backend, &OfficeEngine::capabilitiesChanged, this, &OfficeEngine::capabilitiesChanged);
    connect(backend, &OfficeEngine::documentNotStored, this, &OfficeEngine::documentNotStored);
    connect(backend, &OfficeEngine::saveDestinationRequested, this, &OfficeEngine::saveDestinationRequested);
    connect(backend, &OfficeEngine::editorCommandFinished, this, &OfficeEngine::editorCommandFinished);
    connect(backend, &OfficeEngine::openFilesRequested, this, &OfficeEngine::openFilesRequested);
    connect(backend, &OfficeEngine::exportDestinationRequested, this, &OfficeEngine::exportDestinationRequested);
    connect(backend, &OfficeEngine::exportFinished, this, &OfficeEngine::exportFinished);
    connect(backend, &OfficeEngine::printRequested, this, &OfficeEngine::printRequested);
    connect(backend, &OfficeEngine::printFinished, this, &OfficeEngine::printFinished);
    connect(backend, &OfficeEngine::slideshowChanged, this, &OfficeEngine::slideshowChanged);
    connect(backend, &OfficeEngine::linkActivated, this, &OfficeEngine::linkActivated);
    connect(backend, &OfficeEngine::toolboxActionRequested, this, &OfficeEngine::toolboxActionRequested);
    connect(backend, &OfficeEngine::assistantRequested, this, &OfficeEngine::assistantRequested);
    std::vector<char*> argv;
    for (auto& arg : n.arguments) argv.push_back(arg.data());
    n.status = backend->initializeNative(n.runtime, n.profile, static_cast<int>(argv.size()), argv.data());
    bool subprocess = false;
    backend->subprocessResult(subprocess);
    if (n.status.ok && !subprocess) {
        setProperty("cef_initialized", true);
        backend->setEditorAppearance(n.dark);
        backend->setWritingFeel(n.feel);
    }
    emit capabilitiesChanged();
    return n.status;
}

int OnlyOfficeEngineAdapter::runNativeEventLoop(bool& used)
{
    used = false;
    return native_ && native_->engine ? native_->engine->subprocessResult(used) : 0;
}

void OnlyOfficeEngineAdapter::shutdownNative()
{
    if (!native_ || QThread::currentThread() != thread() || needsCloseHandshake()) return;
    if (native_->engine) native_->engine->shutdownNative();
    native_->attempted = true;
    native_->status = unavailable();
    setProperty("cef_initialized", false);
}

EngineCapabilities OnlyOfficeEngineAdapter::capabilities() const noexcept
{
    if (!native_ || !native_->status.ok) return {};
    if (native_->engine) return native_->engine->capabilities();
    return {true, true, false, false, true, false};
}

bool OnlyOfficeEngineAdapter::canCreate(DocumentKind kind) const noexcept
{
    if (!capabilities().create) return false;
    const auto seed = blankSeed(kind);
    return !seed.isEmpty() && QFileInfo(QDir(native_->runtime).filePath(seed)).isFile();
}

bool OnlyOfficeEngineAdapter::documentModified() const noexcept
{
    return native_ && native_->engine && native_->engine->documentModified();
}

bool OnlyOfficeEngineAdapter::needsCloseHandshake() const noexcept
{
    return native_ && native_->engine && native_->engine->needsCloseHandshake();
}

EngineResult OnlyOfficeEngineAdapter::requestOpen(quint64 requestId, const QString& path, bool discardCurrentChanges)
{
    const auto result = ensureLoaded();
    if (!result.ok) return result;
    return native_->engine->requestOpen(requestId, path, discardCurrentChanges);
}

EngineResult OnlyOfficeEngineAdapter::requestSave(quint64 requestId, const QString& path)
{
    return native_ && native_->engine ? native_->engine->requestSave(requestId, path) : unavailable();
}

EngineResult OnlyOfficeEngineAdapter::requestCreate(quint64 requestId, DocumentKind kind, const QString& title, bool discardCurrentChanges)
{
    const auto result = ensureLoaded();
    if (!result.ok) return result;
    return native_->engine->requestCreate(requestId, kind, title, discardCurrentChanges);
}

EngineResult OnlyOfficeEngineAdapter::requestClose(quint64 requestId, bool discardChanges)
{
    return native_ && native_->engine ? native_->engine->requestClose(requestId, discardChanges) : unavailable();
}

void OnlyOfficeEngineAdapter::cancelSaveDestination()
{
    if (native_ && native_->engine) native_->engine->cancelSaveDestination();
}

void OnlyOfficeEngineAdapter::setEditorAppearance(bool dark)
{
    if (QThread::currentThread() != thread()) return;
    if (native_) native_->dark = dark;
    if (native_ && native_->engine) native_->engine->setEditorAppearance(dark);
}

void OnlyOfficeEngineAdapter::setWritingFeel(const WritingFeel& feel)
{
    if (QThread::currentThread() != thread()) return;
    if (native_) native_->feel = feel;
    if (native_ && native_->engine) native_->engine->setWritingFeel(feel);
}

bool OnlyOfficeEngineAdapter::supportsEditorCommand(const QString& name) const noexcept
{
    return native_ && native_->engine && native_->engine->supportsEditorCommand(name);
}

EngineResult OnlyOfficeEngineAdapter::requestEditorCommand(quint64 requestId, const QString& name, const QJsonObject& arguments)
{
    return native_ && native_->engine ? native_->engine->requestEditorCommand(requestId, name, arguments) : unavailable();
}

bool OnlyOfficeEngineAdapter::supportsEditorAction(EditorAction action) const noexcept
{
    return native_ && native_->engine && native_->engine->supportsEditorAction(action);
}

bool OnlyOfficeEngineAdapter::triggerEditorAction(EditorAction action)
{
    return native_ && native_->engine && native_->engine->triggerEditorAction(action);
}

void OnlyOfficeEngineAdapter::answerOpenFiles(const QStringList& paths)
{
    if (native_ && native_->engine) native_->engine->answerOpenFiles(paths);
}

void OnlyOfficeEngineAdapter::answerExportDestination(const QString& path)
{
    if (native_ && native_->engine) native_->engine->answerExportDestination(path);
}

void OnlyOfficeEngineAdapter::answerPrint(bool accepted)
{
    if (native_ && native_->engine) native_->engine->answerPrint(accepted);
}

void OnlyOfficeEngineAdapter::stopSlideshow()
{
    if (native_ && native_->engine) native_->engine->stopSlideshow();
}

QWidget* OnlyOfficeEngineAdapter::createEditorWidget(QWidget* parent)
{
    return ensureLoaded().ok ? native_->engine->createEditorWidget(parent) : nullptr;
}

QString OnlyOfficeEngineAdapter::loadError() const
{
    return native_ && native_->attempted && !native_->status.ok ? native_->status.message : QString();
}

} // namespace openoffice

namespace openoffice {
void OnlyOfficeEngineAdapter::flushRecovery() { if(native_ && native_->engine)native_->engine->flushRecovery(); }
EngineResult OnlyOfficeEngineAdapter::requestRecovery(quint64 id,const QString& path) {
    const auto result=ensureLoaded();if(!result.ok)return result;return native_->engine->requestRecovery(id,path);
}
}
