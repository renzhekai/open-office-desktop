#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QStringList>
#include <QMap>

namespace openoffice::cli {
struct Error {
    int status;
    QString message;
    QJsonValue data = QJsonValue::Null;
};
struct Options {
    QString command, root;
    QStringList args, pairs;
    QMap<QString, QString> flags;
    bool has(const QString& key) const { return flags.contains(key); }
    QString get(const QString& key, const QString& fallback = {}) const { return flags.value(key, fallback); }
    int number(const QString& key, int fallback, int maximum = 100000000) const;
};
QJsonValue run(QStringList args, const QString& root);
QJsonObject readOffice(const Options& o);
QJsonObject convert(const Options& o);
QJsonValue online(const Options& o);
}
