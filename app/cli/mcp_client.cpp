#include "cli.h"
#include "assistant/assistant_commands.h"
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QProcess>
#include <QThread>
#include <QTimer>
#include <QRegularExpression>
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <signal.h>
#endif

namespace openoffice::cli {
namespace {
bool alive(qint64 pid)
{
    if (pid<=0 || pid>0x7fffffff) return false;
#ifdef Q_OS_WIN
    HANDLE process = OpenProcess(SYNCHRONIZE,FALSE,DWORD(pid));
    if (!process) return false;
    const bool running = WaitForSingleObject(process,0)==WAIT_TIMEOUT;
    CloseHandle(process);
    return running;
#else
    return kill(pid,0)==0;
#endif
}

QJsonObject endpoint(const QString& file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const auto e=QJsonDocument::fromJson(f.read(65536)).object();
    static const QRegularExpression local(R"(^http://127\.0\.0\.1:[0-9]{1,5}/mcp/?$)");
    static const QRegularExpression token(R"(^[A-Za-z0-9._~+/=-]+$)");
    const QString url=e["url"].toString();
    if (!local.match(url).hasMatch() || QUrl(url).port()<=0 || !token.match(e["token"].toString()).hasMatch()
        || !alive(e["pid"].toInteger())) return {};
    return e;
}

QJsonObject example(const CommandSpec& s)
{
    QJsonObject values;
    for (const auto& a : s.arguments) {
        if (!a.required) continue;
        QJsonValue v("正文");
        if (!a.choices.isEmpty()) v=a.choices.first();
        if (a.type==ArgumentType::DocumentKind) v="text";
        if (a.type==ArgumentType::Integer || a.type==ArgumentType::Number) v=qMax(1.0,a.minimum);
        if (a.type==ArgumentType::Address || a.type==ArgumentType::Areas) v="A1:B2";
        if (a.type==ArgumentType::Column) v="A";
        if (a.type==ArgumentType::Lines) v=QJsonArray{"项目一", "项目二"};
        if (a.type==ArgumentType::Grid) v=QJsonArray{QJsonValue(QJsonArray{"标题"})};
        if (a.name=="path") v=s.name=="document.open" ? "C:/文档/报告.docx" : "C:/文档/报告.pdf";
        if ((a.name=="paragraphs" || a.name=="columns" || a.name=="rows") && a.type==ArgumentType::String) v="1";
        values[a.name]=v;
    }
    if (s.name=="editor.runApi") {
        values["summary"]="将文字文档的首段居中";
        values["code"]="if (kind === 'text') { doc.GetElement(0).SetJc('center'); }";
    }
    if (s.name=="page.setup") values["columns"]=2;
    if (s.name=="document.headerFooter") values["pageNumbers"]=true;
    if (s.name=="table.style") values["preset"]="threeLine";
    if (s.name=="selection.select") values["paragraph"]=1;
    if (s.name=="cells.filter") { values["column"]="A"; values["top"]=1; }
    if (s.name=="cells.validate") { values["range"]="G4:G15"; values["list"]=QJsonArray{"待开始", "进行中", "已完成"}; }
    if (s.name=="document.addChart") {
        values["type"]="bar";
        values["title"]="季度销售";
        values["categories"]=QJsonArray{"Q1", "Q2"};
        values["series"]=QJsonArray{QJsonObject{{"name", "营收"}, {"values", QJsonArray{120, 150}}}};
    }
    if (s.name=="sheet.view") values["gridlines"]=false;
    if (s.name=="cells.conditionalFormat") { values["value"]="100"; values["fillColor"]="#FCE8E6"; }
    if (s.name=="cells.sort") values["by"]="A";
    if (s.name=="format.paragraphs") { values["paragraphs"]="1"; values["lineHeight"]=1.5; }
    else if ((s.name.startsWith("format.") && s.name!="format.read") || s.name=="cells.format") values["bold"]=true;
    if (s.name=="slide.setText") values["text"]="正文";
    if (s.name=="slides.theme") values["palette"]="darkTech";
    if (s.name=="slide.insertTable") { values["headers"]=QJsonArray{"项目", "说明"}; values["rows"]=QJsonArray{"项目名称|项目说明"}; }
    if (s.name=="slide.insertShape") values["shapeType"]="roundRect";
    if (s.name=="slide.styleElement") { values["target"]="title"; values["fontSizePt"]=32; values["bold"]=true; }
    if (s.name=="document.insertFootnote" || s.name=="document.insertEndnote") values["text"]="注释内容";
    if (s.name=="document.insertImage" || s.name=="slide.insertImage") {values["path"]="C:/Users/Public/Pictures/image.png";values["widthCm"]=12;}
    if (s.name=="slide.insertImage") values["slide"]=1;
    if (s.name=="sheet.pivotSummary") {values["groupBy"]="分类";values["valueColumn"]="金额";values["mode"]="formula";values["agg"]="sum";}
    return values;
}

QJsonValue catalog(const Options& o)
{
    QJsonArray list;
    for (const auto& entry : commandCatalogJson(true)) {
        auto obj=entry.toObject();
        const auto name=obj["name"].toString();
        const auto& s=*externalCommand(name);
        if (o.command=="tool-help") {
            if (name!=o.args.first()) continue;
            obj["example"]=example(s);
            return obj;
        }
        if (!o.has("kind") || commandFitsDocument(s,o.get("kind")))
            list.append(QJsonObject{{"name",name},{"title",s.title},{"kind",s.target==CommandTarget::Host && s.name!="document.applyStyle" ? "any" : s.documents}});
    }
    if (o.command=="tool-help") throw Error{2,"没有这个命令"};
    return list;
}

QJsonObject arguments(const Options& o)
{
    const auto name=o.args.first();
    const auto* spec=externalCommand(name);
    QJsonObject args;
    auto merge=[&](const QByteArray& input) {
        const auto doc=QJsonDocument::fromJson(input);
        if (!doc.isObject()) throw Error{2,"参数必须为 JSON 对象"};
        const auto object=doc.object();
        for (auto it=object.begin();it!=object.end();++it) args[it.key()]=it.value();
    };
    if (o.has("args-file")) {
        QFile file(o.get("args-file"));
        if (!file.open(QIODevice::ReadOnly)) throw Error{3,file.errorString()};
        merge(file.readAll());
    }
    if (o.has("args-json")) merge(o.get("args-json").toUtf8());
    for (const auto& pair : o.pairs) {
        int pos=int(pair.indexOf('='));
        if (pos<=0) throw Error{2,"请使用 --arg 参数名=值"};
        auto key=pair.left(pos), value=pair.mid(pos+1);
        args[key]=value;
        if (spec) for (const auto& a : spec->arguments) {
            if (a.name!=key) continue;
            if (a.type==ArgumentType::Integer || a.type==ArgumentType::Number || a.type==ArgumentType::Boolean
                || a.type==ArgumentType::Lines || a.type==ArgumentType::Grid || a.type==ArgumentType::Cards
                || a.type==ArgumentType::Steps || a.type==ArgumentType::Series) {
                const auto parsed=QJsonDocument::fromJson("["+value.toUtf8()+"]").array();
                if (parsed.size()!=1) throw Error{2,"参数类型错误 "+key};
                args[key]=parsed.first();
            }
        }
    }
    if (spec) {
        auto valid=validateCommand({name,args,CommandSource::External});
        if (!valid.ok) throw Error{2,valid.message};
        if (args.contains("path")) args["path"]=QFileInfo(args["path"].toString()).absoluteFilePath();
    }
    return args;
}
}

QJsonValue online(const Options& o)
{
    if (o.command=="tools" || o.command=="tool-help") return catalog(o);
    const QString profile=QDir(o.get("profile",o.root+"/openoffice-profile")).absolutePath();
    const QString file=profile+"/mcp-endpoint.json";
    if (o.command=="launch") {
        const int limit=o.number("wait-seconds",30,3600)*1000;
        QStringList flags;
        if (o.has("profile")) flags << "--engine-profile" << profile;
        if (o.has("open")) {
            QFileInfo input(o.get("open"));
            if (!input.isFile()) throw Error{3,"文件不存在"};
            flags << "--open" << input.absoluteFilePath();
        }
        if (o.has("background")) flags << "--background-window";
        if (o.has("mcp")) flags << "--mcp-port" << "0";
        qint64 pid=0;
        QProcess host;
        host.setProgram(o.root+"/OpenOffice.exe");
        host.setArguments(flags);
        host.setWorkingDirectory(o.root);
        // 不能让后台窗口持有调用方读取 JSON 的管道。
        host.setStandardInputFile(QProcess::nullDevice());
        host.setStandardOutputFile(QProcess::nullDevice());
        host.setStandardErrorFile(QProcess::nullDevice());
#ifdef Q_OS_WIN
        host.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a) {
            a->inheritHandles = false;
            a->startupInfo->dwFlags &= ~STARTF_USESTDHANDLES;
        });
#endif
        if (!host.startDetached(&pid)) throw Error{4,"启动失败"};
        QJsonObject result{{"pid",pid},{"profile",profile}};
        if (!o.has("mcp")) return result;
        QElapsedTimer t;
        t.start();
        while (t.elapsed()<limit && alive(pid)) {
            const auto record=endpoint(file);
            if (record["pid"].toInteger()==pid) {
                result["url"]=record["url"];
                result["endpoint"]=file;
                return result;
            }
            QThread::msleep(80);
        }
        throw Error{4,"未等到新进程的本机连接",result};
    }
    const auto args=arguments(o);
    const int timeout=o.number("timeout",125,3600)*1000;
    const QString env=qEnvironmentVariable("OPEN_OFFICE_MCP_ENDPOINT");
    const auto record=endpoint(o.get("endpoint",env.isEmpty() ? file : env));
    if (record.isEmpty()) throw Error{4,"本机连接不可用，请开启设置或使用 launch --mcp"};
    QNetworkAccessManager manager;
    manager.setProxy(QNetworkProxy::NoProxy);
    QNetworkRequest req(QUrl(record["url"].toString()));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    req.setRawHeader("Authorization","Bearer "+record["token"].toString().toUtf8());
    req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    const QJsonObject rpc{{"jsonrpc","2.0"},{"id",1},{"method","tools/call"},
                          {"params",QJsonObject{{"name",o.args.first()},{"arguments",args}}}};
    auto* reply=manager.post(req,QJsonDocument(rpc).toJson(QJsonDocument::Compact));
    QEventLoop loop;
    QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
    QTimer::singleShot(timeout,&loop,&QEventLoop::quit);
    if (!reply->isFinished()) loop.exec();
    if (!reply->isFinished()) { reply->abort(); throw Error{4,"命令超时"}; }
    if (reply->error()!=QNetworkReply::NoError) throw Error{4,reply->errorString()};
    const auto response=QJsonDocument::fromJson(reply->readAll()).object();
    if (response["jsonrpc"]!="2.0" || response["id"]!=1) throw Error{4,"响应格式不正确"};
    if (response.contains("error")) throw Error{4,response["error"].toObject()["message"].toString()};
    const auto result=response["result"].toObject();
    const auto data=result["structuredContent"].toObject();
    if (result["isError"].toBool() || data.isEmpty() || !data["ok"].toBool(true))
        throw Error{4,data["message"].toString("编辑器执行失败"),data};
    return data;
}
}
