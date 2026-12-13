#include "cli.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <cstdio>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

int main(int argc, char** argv)
{
#ifdef Q_OS_WIN
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    QCoreApplication app(argc,argv);
    auto args = app.arguments().mid(1);
    const bool json = args.removeAll("--json")>0;
    int status = 0;
    QString message = "完成";
    QJsonValue data;
    try { data = openoffice::cli::run(args,app.applicationDirPath()); }
    catch (const openoffice::cli::Error& e) { status=e.status; message=e.message; data=e.data; }
    const QStringList codes{"ok","","usage","file_error","online_error"};
    QByteArray output;
    if (json) output = QJsonDocument(QJsonObject{{"ok",!status},{"code",codes[status]},
                         {"message",message},{"data",data}}).toJson(QJsonDocument::Compact);
    else if (status) output = message.toUtf8();
    else if (data.isString()) output = data.toString().toUtf8();
    else if (args.first()=="read") output = data.toObject()["text"].toString().toUtf8();
    else if (args.first()=="tools") {
        for (const auto item : data.toArray()) {
            const auto t=item.toObject();
            output += (t["name"].toString()+"  "+t["title"].toString()+"  "+t["kind"].toString()+"\n").toUtf8();
        }
    } else output = (data.isArray() ? QJsonDocument(data.toArray()) : QJsonDocument(data.toObject())).toJson();
    if (!output.endsWith('\n')) output += '\n';
    fwrite(output.constData(),1,output.size(),!json && status ? stderr : stdout);
    return status;
}
