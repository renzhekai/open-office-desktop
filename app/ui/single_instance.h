#pragma once

#include <QLocalServer>
#include <QStringList>
#include <memory>

class QLockFile;

namespace openoffice {
class SingleInstance final : public QObject {
    Q_OBJECT
public:
    SingleInstance();
    ~SingleInstance() override;
    enum Result { Primary, Forwarded, Failed };
    static bool eligible(const QStringList& options);
    static QString channel(const QString& directory);
    Result start(const QString& name, const QString& path);

signals:
    void requested(QString path);

private:
    std::unique_ptr<QLockFile> lock_;
    QLocalServer server_;
    void acceptRequests();
};
} // namespace openoffice
