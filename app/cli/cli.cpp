#include "cli.h"
#include <QDir>

namespace openoffice::cli {
int Options::number(const QString& key, int fallback, int maximum) const
{
    if (!has(key)) return fallback;
    bool ok;
    int n = get(key).toInt(&ok);
    if (!ok || n<1 || n>maximum) throw Error{2,"--"+key+" 应为 1 到 "+QString::number(maximum)+" 的整数"};
    return n;
}

QJsonValue run(QStringList args, const QString& root)
{
    struct Usage { int count; QString help; };
    const QMap<QString,Usage> commands{
        {"new",{1,"<输出> [--kind text|spreadsheet|presentation] [--overwrite] 创建空文档"}},
        {"convert",{2,"<输入> <输出> [--format 格式] [--overwrite] 转换文档"}},
        {"batch-convert",{1,"<目录> --to 格式 --out 目录 [--recursive] [--jobs N] [--overwrite] 批量转换"}},
        {"inspect",{1,"<文件> 查看文档结构"}},
        {"read",{1,"<文件> [--sheet 名或序号] [--slide 页码] [--max-chars N] 提取正文，序号从 1 开始"}},
        {"check",{1,"<文件> 检查常见中文错字和标点"}},
        {"tools",{0,"[--kind text|spreadsheet|presentation] 查看可用命令"}},
        {"tool-help",{1,"<命令名> 查看参数和示例"}},
        {"call",{1,"<命令名> [--arg key=value ...] [--args-json JSON] [--args-file 文件] [--endpoint 文件] [--profile 目录] [--timeout 秒] 调用本机编辑器"}},
        {"launch",{0,"[--open 文件] [--mcp] [--background] [--profile 目录] [--wait-seconds N] 启动编辑器"}}
    };
    const QString note = "\n可在任意命令加 --json。转换格式 pdf|docx|xlsx|pptx|txt|csv|odt|ods|odp|rtf。退出码 0 成功，2 用法，3 文件，4 在线错误。";
    QString help = "openoffice-cli <命令> [参数]";
    for (auto it=commands.cbegin(); it!=commands.cend(); ++it) help += "\n  "+it.key()+" "+it->help;
    if (args.isEmpty()) throw Error{2,help+note};
    Options o;
    o.command=args.takeFirst();
    o.root=QDir::fromNativeSeparators(root);
    if (o.command=="--help" || o.command=="-h") return help+note;
    if (!commands.contains(o.command)) throw Error{2,"未知命令 "+o.command};
    const auto usage = commands.value(o.command);
    const QString line = "openoffice-cli "+o.command+" "+usage.help;
    while (!args.isEmpty()) {
        auto a = args.takeFirst();
        if (a=="--help" || a=="-h") return line+note;
        if (!a.startsWith("--")) { o.args << a; continue; }
        QString key = a.mid(2);
        if (key.isEmpty() || (!usage.help.contains(a+" ") && !usage.help.contains(a+"]")))
            throw Error{2,"未知参数 "+a};
        if (o.has(key)) throw Error{2,"重复参数 "+a};
        if (QStringList{"mcp","background","overwrite","recursive"}.contains(key)) o.flags[key]="true";
        else {
            if (args.isEmpty() || args.first().startsWith("--") || args.first().isEmpty()) throw Error{2,"参数缺少值 "+a};
            if (key=="arg") o.pairs << args.takeFirst();
            else o.flags[key]=args.takeFirst();
        }
    }
    if (o.args.size()!=usage.count || o.args.contains(QString())) throw Error{2,line};
    if (o.has("kind") && !QStringList{"text","spreadsheet","presentation"}.contains(o.get("kind"))) throw Error{2,line};
    if (o.command=="inspect" || o.command=="read" || o.command=="check") return readOffice(o);
    if (o.command=="new" || o.command.endsWith("convert")) return convert(o);
    return online(o);
}
}
