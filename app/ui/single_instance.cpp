#include "single_instance.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QLockFile>
#include <QThread>
#include <QTimer>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <unistd.h>
#endif

namespace openoffice {
SingleInstance::SingleInstance()
{
    server_.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&server_, &QLocalServer::newConnection, this, &SingleInstance::acceptRequests);
}

SingleInstance::~SingleInstance() = default;

bool SingleInstance::eligible(const QStringList& options)
{
    for (const auto& name : options)
        if (name != QStringLiteral("open") && name != QStringLiteral("disable-gpu")) return false;
    return true;
}

QString SingleInstance::channel(const QString& directory)
{
    QString root = QFileInfo(directory).canonicalFilePath();
    if (root.isEmpty()) return {};
#ifdef Q_OS_WIN
    root = root.toCaseFolded();
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    QByteArray data(size, Qt::Uninitialized);
    const bool ok = GetTokenInformation(token, TokenUser, data.data(), size, &size);
    CloseHandle(token);
    if (!ok) return {};
    const PSID sid = reinterpret_cast<TOKEN_USER*>(data.data())->User.Sid;
    const QByteArray user(static_cast<const char*>(sid), GetLengthSid(sid));
#else
    const QByteArray user = QByteArray::number(geteuid());
#endif
    const auto digest = QCryptographicHash::hash(root.toUtf8() + '\0' + user, QCryptographicHash::Sha256);
    return QStringLiteral("OpenOffice-") + QString::fromLatin1(digest.toHex());
}

SingleInstance::Result SingleInstance::start(const QString& name, const QString& path)
{
    if (name.isEmpty()) return Failed;
    // Windows allows multiple listeners for a pipe. Elect one owner even on simultaneous launches.
    lock_ = std::make_unique<QLockFile>(QDir::temp().filePath(name + QStringLiteral(".lock")));
    lock_->setStaleLockTime(0);
    for (int attempt = 0; attempt < 100; ++attempt) {
        QLocalSocket client;
        client.connectToServer(name);
        if (client.waitForConnected(100)) {
#ifdef Q_OS_WIN
            ULONG pid = 0;
            if (GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(client.socketDescriptor()), &pid))
                AllowSetForegroundWindow(pid);
#endif
            const QString absolute = path.isEmpty() ? QString() : QFileInfo(path).absoluteFilePath();
            const QByteArray message = QJsonDocument(QJsonObject{{QStringLiteral("open"), absolute}})
                                           .toJson(QJsonDocument::Compact) + '\n';
            if (client.write(message) != message.size() || !client.waitForReadyRead(5000)) return Failed;
            return client.read(1) == "1" ? Forwarded : Failed;
        }
        if (lock_->isLocked() || lock_->tryLock()) {
            // Probe again under the election lock before clearing a stale Unix socket.
            if (client.error() != QLocalSocket::ServerNotFoundError
                && client.error() != QLocalSocket::ConnectionRefusedError) return Failed;
            if (!attempt) continue;
#ifndef Q_OS_WIN
            QLocalServer::removeServer(name);
#endif
            return server_.listen(name) ? Primary : Failed;
        }
        QThread::msleep(15);
    }
    return Failed;
}

void SingleInstance::acceptRequests()
{
    while (auto* socket = server_.nextPendingConnection()) {
        socket->setReadBufferSize(256 * 1024);
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        QTimer::singleShot(5000, socket, &QObject::deleteLater);
        const auto receive = [this, socket] {
            if (!socket->canReadLine() || socket->property("received").toBool()) return;
            socket->setProperty("received", true);
            const auto value = QJsonDocument::fromJson(socket->readLine()).object().value(QStringLiteral("open"));
            if (value.isString() && (value.toString().isEmpty() || QDir::isAbsolutePath(value.toString()))) {
                socket->write("1");
                socket->flush();
                emit requested(value.toString());
            }
            socket->disconnectFromServer();
        };
        connect(socket, &QLocalSocket::readyRead, this, receive);
        receive();
    }
}
} // namespace openoffice
