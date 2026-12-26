#include "cli.h"
#include "core/file_io.h"
#include <QDirIterator>
#include <QElapsedTimer>
#include <QProcess>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QXmlStreamWriter>
#include <vector>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace openoffice::cli {
namespace {
const QMap<QString,int> formats{{"docx",65},{"odt",67},{"rtf",68},{"txt",69},{"pptx",129},
                                {"odp",131},{"xlsx",257},{"ods",259},{"csv",260},{"pdf",513}};
int execute(const QString& program, const QStringList& args)
{
    QProcess p;
    p.setWorkingDirectory(QFileInfo(program).absolutePath());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(program,args);
    if (!p.waitForStarted()) throw Error{3,"无法启动 " + program};
    if (!p.waitForFinished(180000)) {
        p.kill();
        p.waitForFinished();
        throw Error{3,"转换超时"};
    }
    if (p.exitStatus()!=QProcess::NormalExit) throw Error{3,QFileInfo(program).fileName()+" 异常退出"};
    return p.exitCode();
}

bool hasWriter(const QString& path)
{
#ifdef Q_OS_WIN
    // 不请求写权限。禁止共享写的只读探测可识别现有的写入句柄。
    const auto handle = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_SHARING_VIOLATION;
    CloseHandle(handle);
#else
    Q_UNUSED(path);
#endif
    return false;
}
void one(const Options& o, const QString& from, const QString& to, const QString& format)
{
    if (!QFileInfo(from).isFile()) throw Error{3,"找不到源文件 " + from};
    if (QFileInfo(to)==QFileInfo(from)) throw Error{3,"输入和输出不能是同一文件"};
    if (QFileInfo::exists(to) && !o.has("overwrite")) throw Error{3,"输出文件已存在 " + to};
    if (!QDir().mkpath(QFileInfo(to).absolutePath())) throw Error{3,"无法创建输出目录"};
    QTemporaryDir temp(QDir::tempPath()+"/openoffice-XXXXXX");
    if (!temp.isValid()) throw Error{3,temp.errorString()};
    QString result = from;
    if (o.command!="new") {
        result = temp.filePath("result."+format);
        const auto converter = o.root+"/converter/";
        QString fonts = o.root+"/editors/sdkjs/common/AllFonts.js";
        if (!QFileInfo::exists(fonts) || !QFileInfo::exists(QFileInfo(fonts).absolutePath()+"/font_selection.bin")) {
            fonts = temp.filePath("AllFonts.js");
            const bool system = QDir(qEnvironmentVariable("WINDIR")+"/Fonts").exists();
            const int code = execute(converter+"allfontsgen.exe",{system ? "--use-system=1" : "--use-system=0",
                "--input="+o.root+"/fonts","--allfonts="+fonts,"--selection="+temp.filePath("font_selection.bin")});
            if (code) throw Error{3,"allfontsgen.exe 失败，返回码 "+QString::number(code)};
        }
        if (!QFileInfo::exists(fonts)) throw Error{3,"字体清单生成失败"};
        const auto convertFile = [&](const QString& input) {
            QFile params(temp.filePath("params.xml"));
            if (!params.open(QIODevice::WriteOnly)) throw Error{3,params.errorString()};
            QXmlStreamWriter xml(&params);
            xml.writeStartElement("TaskQueueDataConvert");
            xml.writeTextElement("m_sFileFrom",QDir::toNativeSeparators(input));
            xml.writeTextElement("m_sFileTo",QDir::toNativeSeparators(result));
            xml.writeTextElement("m_nFormatTo",QString::number(formats.value(format)));
            xml.writeTextElement("m_sFontDir",QDir::toNativeSeparators(QFileInfo(fonts).absolutePath()));
            xml.writeTextElement("m_sAllFontsPath",QDir::toNativeSeparators(fonts));
            xml.writeTextElement("m_nCsvTxtEncoding","46");
            xml.writeTextElement("m_nCsvDelimiter","4");
            xml.writeEndElement();
            params.close();
            return execute(converter+"x2t.exe",{params.fileName()});
        };
        const bool occupied = hasWriter(from);
        int code = occupied ? 0 : convertFile(from);
        if (occupied || code) {
            const auto snapshot = temp.filePath("input."+QFileInfo(from).suffix());
            const auto busyMessage = [](int exitCode) {
                return QString("文件可能正被编辑器打开或占用，请先保存并关闭后再转换")
                    + (exitCode ? QString("（x2t 返回码 %1）。").arg(exitCode) : QString("。"));
            };
            if (!QFile::copy(from,snapshot)) {
                if (occupied || code == 88 || hasWriter(from)) throw Error{3,busyMessage(code)};
                throw Error{3,QString("无法复制输入文件，x2t 返回码 %1。").arg(code)};
            }
            result = temp.filePath("retry."+format);
            code = convertFile(snapshot);
            if (code == 88) throw Error{3,busyMessage(code)};
            if (code) throw Error{3,"x2t.exe 失败，返回码 "+QString::number(code)};
        }
        if (!QFileInfo(result).isFile() || (!QFileInfo(result).size() && format!="txt" && format!="csv"))
            throw Error{3,"转换未生成文件"};
    }
    if (!publishFile(result,to,o.has("overwrite"))) throw Error{3,"写入失败 " + to};
}
}

QJsonObject convert(const Options& o)
{
    const auto abs = [](const QString& s){ return QFileInfo(s).absoluteFilePath(); };
    if (o.command!="batch-convert") {
        const QString to = abs(o.args.last());
        QString fmt = o.get("format",QFileInfo(to).suffix()).toLower();
        QString from = abs(o.args.first());
        if (o.command=="new") {
            const QMap<QString,QString> kinds{{"text","docx"},{"spreadsheet","xlsx"},{"presentation","pptx"}};
            if (o.has("kind")) fmt = kinds.value(o.get("kind"));
            if (!kinds.values().contains(fmt)) throw Error{2,"请指定文档类型或使用 docx、xlsx、pptx 扩展名"};
            from = o.root+"/converter/empty/zh-CN/new."+fmt;
        }
        if (!formats.contains(fmt)) throw Error{2,"不支持的格式"};
        one(o,from,to,fmt);
        return {{"path",to},{"format",fmt},{"bytes",QFileInfo(to).size()}};
    }
    const QString fmt = o.get("to").toLower();
    if (!formats.contains(fmt) || !o.has("out")) throw Error{2,"请指定 --to 和 --out"};
    const QDir src(abs(o.args.first())), out(abs(o.get("out")));
    if (!src.exists()) throw Error{3,"输入目录不存在"};
    if (src==out) throw Error{2,"请使用独立输出目录"};
    QElapsedTimer clock;
    clock.start();
    QThreadPool pool;
    pool.setMaxThreadCount(o.number("jobs",qBound(1,QThread::idealThreadCount(),4),64));
    QDirIterator files(src.path(),QDir::Files | QDir::NoSymLinks,
                       o.has("recursive") ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
    QList<QPair<QString,QString>> work;
    QHash<QString,int> counts;
    const QStringList inputs{"docx","xlsx","pptx","doc","xls","ppt","odt","ods","odp","rtf","csv","txt","docm","xlsm","pptm"};
    while (files.hasNext()) {
        const auto path = files.next();
        const auto f = files.fileInfo();
        if (!inputs.contains(f.suffix().toLower()) || f.fileName().startsWith("~$")
            || path.startsWith(out.path()+"/",Qt::CaseInsensitive)) continue;
        const auto to = out.filePath(src.relativeFilePath(f.path()+"/"+f.completeBaseName()+"."+fmt));
        work.append({path,to});
        ++counts[to.toCaseFolded()];
    }
    std::vector<QJsonObject> results(work.size());
    for (int i=0; i<work.size(); ++i) {
        const auto [from,to] = work.at(i);
        const bool conflict = counts.value(to.toCaseFolded())>1;
        pool.start([&, i, source=from, target=to, conflict] {
            QJsonObject item{{"input",source},{"output",target}};
            try {
                if (conflict) throw Error{3,"多个源文件对应同一目标"};
                one(o,source,target,fmt);
                item["ok"]=true;
            } catch (const Error& e) { item["ok"]=false; item["message"]=e.message; }
            results[i]=item;
        });
    }
    pool.waitForDone();
    int success=0;
    QJsonArray items;
    for (const auto& item : results) { items.append(item); success+=item["ok"].toBool(); }
    QJsonObject data{{"total",items.size()},{"succeeded",success},{"failed",items.size()-success},
                     {"seconds",clock.elapsed()/1000.0},{"items",items}};
    if (success!=items.size()) {
        QStringList failed;
        for (const auto& item : results)
            if (!item["ok"].toBool()) failed << QFileInfo(item["input"].toString()).fileName()+"（"+item["message"].toString()+"）";
        const auto more = failed.size()-5;
        throw Error{3,"部分转换失败："+failed.mid(0,5).join("；")+(more>0 ? QString("；另有 %1 个").arg(more) : QString()),data};
    }
    return data;
}
}
