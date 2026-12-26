#include "local_engine.h"

#include "core/child_processes.h"

#include "ollama_client.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTcpServer>
#include <QThread>
#include <QTimer>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace openoffice {
namespace {

constexpr int kStartTimeoutMs = 240000; // a large model can take minutes to load the first time

QString randomKey()
{
    QString key;
    for (int i = 0; i < 4; ++i) key += QString::number(QRandomGenerator::system()->generate64(), 16);
    return key;
}

int freePort()
{
    QTcpServer probe;
    probe.listen(QHostAddress::LocalHost, 0);
    const int port = probe.serverPort();
    probe.close();
    return port;
}

void hideConsole(QProcess* process)
{
#ifdef Q_OS_WIN
    process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* arguments) {
        arguments->flags |= CREATE_NO_WINDOW;
    });
#else
    Q_UNUSED(process);
#endif
}

} // namespace

LocalEngine::LocalEngine(QObject* parent) : QObject(parent)
{
    m_network = new QNetworkAccessManager(this);
    m_network->setProxy(QNetworkProxy::NoProxy);
    m_poll = new QTimer(this);
    m_poll->setInterval(500);
    connect(m_poll, &QTimer::timeout, this, &LocalEngine::poll);
}

LocalEngine::~LocalEngine()
{
    stop();
}

QString LocalEngine::engineRoot()
{
    const QString configured = qEnvironmentVariable("OPEN_OFFICE_AI_ENGINE");
    if (!configured.isEmpty()) return QDir::cleanPath(configured);
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ai-engine"));
}

QString LocalEngine::serverProgram(const QString& build)
{
    // The program layout ("vulkan", "cpu") and the downloaded release layout.
    const QDir root(engineRoot());
    const QStringList folders = build == QStringLiteral("vulkan")
        ? QStringList{QStringLiteral("vulkan"), QStringLiteral("win-vulkan-x64")}
        : QStringList{QStringLiteral("cpu"), QStringLiteral("win-cpu-x64")};
    for (const QString& folder : folders) {
        const QString program = root.filePath(folder + QStringLiteral("/llama-server.exe"));
        if (QFileInfo(program).isFile()) return program;
    }
    return {};
}

void LocalEngine::configureServer(QProcess& process, const QString& program)
{
    hideConsole(&process);
    const QDir bin = QFileInfo(program).absoluteDir();
    QDir working = bin;
    auto env = QProcessEnvironment::systemEnvironment();
    // b12202 scans the executable directory and current directory for backends.
    // PATH alone resolves imports but leaves Vulkan without a CPU backend.
    const QString impl = QStringLiteral("llama-server-impl.dll");
    const QDir cpu(bin.absoluteFilePath(QStringLiteral("../cpu")));
    const bool shared = bin.dirName().compare(QStringLiteral("vulkan"), Qt::CaseInsensitive) == 0
        && !bin.exists(impl) && cpu.exists(impl);
    QStringList paths;
    if (shared) {
        working = QDir(QDir::cleanPath(cpu.absolutePath()));
        paths << QDir::toNativeSeparators(working.absolutePath());
    }
    // Keep the installed app-local CRT available on machines without VC Redist.
    QDir app = bin;
    if (app.cdUp() && app.dirName() == QStringLiteral("ai-engine") && app.cdUp()
        && app.exists(QStringLiteral("msvcp140.dll")))
        paths << QDir::toNativeSeparators(app.absolutePath());
    if (!paths.isEmpty()) {
        const QString inherited = env.value(QStringLiteral("PATH"));
        if (!inherited.isEmpty()) paths << inherited;
        env.insert(QStringLiteral("PATH"), paths.join(QDir::listSeparator()));
    }
    // An inherited ggml override must not inject a GPU backend into CPU mode.
    env.remove(QStringLiteral("GGML_BACKEND_PATH"));
    process.setProcessEnvironment(env);
    process.setWorkingDirectory(working.absolutePath());
}

bool LocalEngine::available() const
{
    if (!qEnvironmentVariable("OPEN_OFFICE_AI_ENGINE_URL").isEmpty()) return true; // tests: an engine already running
    return !serverProgram(QStringLiteral("vulkan")).isEmpty() || !serverProgram(QStringLiteral("cpu")).isEmpty();
}

QString LocalEngine::pickDevice(const QString& deviceList, const QString& cardName)
{
    static const QRegularExpression line(QStringLiteral("^\\s*(\\w+\\d+):\\s*(.+?)\\s*\\((\\d+) MiB"));
    QString byName;
    QString byMemory;
    qint64 most = -1;
    for (const QString& text : deviceList.split(QLatin1Char('\n'))) {
        const QRegularExpressionMatch match = line.match(text);
        if (!match.hasMatch()) continue;
        const QString device = match.captured(1);
        const QString name = match.captured(2);
        if (!cardName.isEmpty() && byName.isEmpty()
            && (name.contains(cardName, Qt::CaseInsensitive) || cardName.contains(name, Qt::CaseInsensitive)))
            byName = device;
        // Integrated graphics report shared memory as their own; never prefer them.
        const bool integrated = name.contains(QStringLiteral("Intel(R) Graphics"), Qt::CaseInsensitive)
            || name.contains(QStringLiteral("UHD"), Qt::CaseInsensitive) || name.contains(QStringLiteral("Iris"), Qt::CaseInsensitive)
            || name.contains(QStringLiteral("Radeon(TM) Graphics"), Qt::CaseInsensitive);
        const qint64 memory = match.captured(3).toLongLong();
        if (!integrated && memory > most) {
            most = memory;
            byMemory = device;
        }
    }
    return !byName.isEmpty() ? byName : byMemory;
}

void LocalEngine::start(const QString& modelPath)
{
    if ((m_ready || m_starting) && m_modelPath == modelPath) return;
    stop();
    m_modelPath = modelPath;
    m_log.clear();
    m_starting = true;
    m_tryCpuOnFailure = false;
    m_clock.start();

    const QString given = qEnvironmentVariable("OPEN_OFFICE_AI_ENGINE_URL");
    if (!given.isEmpty()) { // tests and development: talk to an engine that is already running
        m_url = QUrl(given);
        m_key = qEnvironmentVariable("OPEN_OFFICE_AI_ENGINE_KEY");
        m_deviceText = QStringLiteral("外部引擎");
        m_poll->start();
        return;
    }
    if (!QFileInfo(modelPath).isFile()) {
        fail(QStringLiteral("找不到模型文件：") + QDir::toNativeSeparators(modelPath));
        return;
    }
    launch(true);
}

void LocalEngine::launch(bool tryGpu)
{
    const GpuInfo card = tryGpu ? largestGpu() : GpuInfo{};
    QString program = card.bytes > 0 ? serverProgram(QStringLiteral("vulkan")) : QString();
    QStringList arguments;
    if (!program.isEmpty()) {
        // Ask the engine which devices it sees, then use the card only.
        QProcess list;
        configureServer(list, program);
        list.start(program, {QStringLiteral("--list-devices")});
        QString device;
        if (list.waitForFinished(20000) && list.exitStatus() == QProcess::NormalExit && list.exitCode() == 0)
            device = pickDevice(QString::fromLocal8Bit(list.readAllStandardOutput() + list.readAllStandardError()), card.name);
        else if (list.state() != QProcess::NotRunning) {
            list.kill();
            list.waitForFinished(3000);
        }
        if (device.isEmpty()) {
            program.clear(); // no usable card after all
        } else {
            m_tryCpuOnFailure = !serverProgram(QStringLiteral("cpu")).isEmpty();
            // 不再硬写 -ngl 99，交给 --fit on 与 --fit-ctx 16384：12GB+ 仍全载显卡与大上下文，4GB/6GB 自动溢出到内存且保底 16384。
            arguments << QStringLiteral("--device") << device << QStringLiteral("--fit-ctx") << QStringLiteral("16384");
            m_deviceText = QStringLiteral("显卡 ") + card.name;
        }
    }
    if (program.isEmpty()) {
        program = serverProgram(QStringLiteral("cpu"));
        if (program.isEmpty()) {
            fail(QStringLiteral("没有找到内置 AI 引擎。"));
            return;
        }
        const int threads = qMax(2, QThread::idealThreadCount() / 2); // leave room for the office suite
        // Word 空白文档工具定义即超 10,354 token，CPU 模式须至少 16384 上下文。
        arguments << QStringLiteral("-ngl") << QStringLiteral("0") << QStringLiteral("-c") << QStringLiteral("16384")
                  << QStringLiteral("-t") << QString::number(threads);
        m_deviceText = QStringLiteral("处理器");
    }
    const int port = freePort();
    m_key = randomKey();
    m_url = QUrl(QStringLiteral("http://127.0.0.1:%1").arg(port));
    arguments << QStringLiteral("-m") << QDir::toNativeSeparators(m_modelPath) << QStringLiteral("--host") << QStringLiteral("127.0.0.1")
              << QStringLiteral("--port") << QString::number(port) << QStringLiteral("--api-key") << m_key
              << QStringLiteral("--offline") << QStringLiteral("-np") << QStringLiteral("1")
              << QStringLiteral("--cache-ram") << QStringLiteral("512") // 限制跨对话缓存内存上限，避免多对话涨至十余 GB
              << QStringLiteral("--reasoning-budget") << QStringLiteral("1024") // a reasoning phase stays short
              << QStringLiteral("--fit") << QStringLiteral("on");

    m_process = new QProcess(this);
    configureServer(*m_process, program);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyRead, this, [this] {
        m_log += m_process->readAll();
        if (m_log.size() > 16000) m_log = m_log.right(12000);
    });
    connect(m_process, &QProcess::finished, this, [this] {
        if (m_starting) fail(explainExit());
        else if (m_ready) {
            m_ready = false;
            emit failed(QStringLiteral("内置引擎意外停止了。") + explainExit());
        }
    });
    m_process->start(program, arguments);
    if (!m_process->waitForStarted(10000)) {
        fail(QStringLiteral("内置引擎无法启动：") + m_process->errorString());
        return;
    }
    // It holds the whole model in memory (up to 10 GB): it must not stay behind after a crash.
    endWithThisProcess(m_process->processId());
    m_poll->start();
}

void LocalEngine::poll()
{
    if (!m_starting) {
        m_poll->stop();
        return;
    }
    if (m_clock.elapsed() > kStartTimeoutMs) {
        fail(QStringLiteral("内置引擎在 4 分钟内没有准备好。"));
        return;
    }
    QUrl health = m_url;
    health.setPath(QStringLiteral("/health"));
    QNetworkRequest request(health);
    request.setTransferTimeout(3000);
    QNetworkReply* reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, key = m_key] {
        reply->deleteLater();
        if (!m_starting || key != m_key) return;
        const QJsonObject status = QJsonDocument::fromJson(reply->readAll()).object();
        if (reply->error() == QNetworkReply::NoError && status.value(QStringLiteral("status")).toString() == QStringLiteral("ok")) {
            m_starting = false;
            m_ready = true;
            m_poll->stop();
            emit ready();
        }
    });
}

void LocalEngine::fail(const QString& message)
{
    const bool wasStarting = m_starting;
    m_starting = false;
    m_ready = false;
    m_poll->stop();
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(3000);
        m_process->deleteLater();
        m_process = nullptr;
    }
    if (wasStarting && m_tryCpuOnFailure) {
        // A driver can enumerate devices successfully and still fail on model load.
        m_tryCpuOnFailure = false;
        m_starting = true;
        m_log.clear();
        m_clock.restart();
        launch(false);
    } else if (wasStarting) {
        emit failed(message);
    }
}

QString LocalEngine::explainExit() const
{
    const QString log = QString::fromUtf8(m_log);
    if (log.contains(QStringLiteral("failed to load model")) || log.contains(QStringLiteral("unknown model architecture")))
        return QStringLiteral("模型文件读不出来，可能没下载完整，或者不是这个引擎支持的格式。");
    if (log.contains(QStringLiteral("out of memory"), Qt::CaseInsensitive)
        || log.contains(QStringLiteral("failed to allocate"), Qt::CaseInsensitive))
        return QStringLiteral("内存或显存不够。请关掉一些程序，或在设置里换一个小一点的模型。");
    const QStringList lines = log.trimmed().split(QLatin1Char('\n'));
    return QStringLiteral("内置引擎退出了：") + (lines.isEmpty() ? QString() : lines.last().trimmed().left(200));
}

void LocalEngine::stop()
{
    m_poll->stop();
    m_starting = false;
    m_ready = false;
    if (!m_process) return;
    m_process->disconnect(this);
    m_process->kill(); // a console program with no window: ending it is the only way
    m_process->waitForFinished(3000);
    delete m_process;
    m_process = nullptr;
}

} // namespace openoffice
