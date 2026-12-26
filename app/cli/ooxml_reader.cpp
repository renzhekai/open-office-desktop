#include "cli.h"
#include "assistant/chinese_guard.h"
#include <QtCore/private/qzipreader_p.h>
#include <QDir>
#include <QXmlStreamReader>
#include <QRegularExpression>

namespace openoffice::cli {
namespace {
using Xml = QXmlStreamReader;
QString attr(const Xml& x, const QString& name)
{
    for (const auto& a : x.attributes())
        if (a.name() == name && (name != "id" || !a.prefix().isEmpty())) return a.value().toString();
    return {};
}

class Reader {
    QZipReader zip;
    QHash<QString,qint64> sizes;
    qint64 budget = 128 * 1024 * 1024;
    int left;
    bool check, inspect;
    QString plain;
    QJsonArray issues;
public:
    explicit Reader(const Options& o) : zip(o.args.first()), left(o.number("max-chars", 100000000)),
        check(o.command == "check"), inspect(o.command == "inspect")
    {
        for (const auto& f : zip.fileInfoList()) sizes.insert(f.filePath, f.size);
    }

    template<class Visit>
    void parse(const QString& part, Visit visit)
    {
        const auto size = sizes.value(part, -1);
        if (size <= 0 || size > budget) throw Error{3, "文档部件缺失或超过读取上限 " + part};
        budget -= size;
        const auto data = zip.fileData(part);
        if (data.size() != size) throw Error{3, "解压失败 " + part};
        Xml x(data);
        while (!x.atEnd()) {
            x.readNext();
            if (x.isDTD()) throw Error{3,"不支持 DTD"};
            if (x.isStartElement() || x.isEndElement()) visit(x);
        }
        if (x.hasError()) throw Error{3, "XML 解析失败 " + part + " " + x.errorString()};
    }

    QString record(const QString& value, QJsonObject location)
    {
        if (check) {
            for (const auto& h : chineseGuard(value)) {
                auto item = location;
                item["offset"] = h.offset;
                item["original"] = h.fix.original;
                item["suggestion"] = h.fix.corrected;
                item["reason"] = h.fix.reason;
                item["snippet"] = value.mid(qMax(0, h.offset-12), h.fix.original.size()+24);
                issues.append(item);
            }
            return {};
        }
        if (inspect || left <= 0) return {};
        if (!plain.isEmpty()) { plain += '\n'; --left; }
        QString part = value.left(left);
        if (!part.isEmpty() && part.back().isHighSurrogate()) part.chop(1);
        left -= int(part.size());
        plain += part;
        return part;
    }

    QJsonObject word()
    {
        int count = 0, depth = 0, table = 0;
        QJsonArray paragraphs, outline, tables, rows, cells;
        QString p, style, cell;
        QHash<QString,QString> styleNames;
        if (sizes.contains("word/styles.xml")) {
            QString id;
            parse("word/styles.xml",[&](Xml& x) {
                if (!x.isStartElement()) return;
                if (x.name()==u"style") id=attr(x,"styleId");
                if (x.name()==u"name" && !id.isEmpty()) styleNames[id]=attr(x,"val");
            });
        }
        parse("word/document.xml", [&](Xml& x) {
            const auto n = x.name();
            if (x.isStartElement()) {
                if (n == u"tbl" && ++depth == 1) { rows = {}; ++table; }
                if (n == u"tr" && depth == 1) cells = {};
                if (n == u"tc" && depth == 1) cell.clear();
                if (n == u"p") { p.clear(); style.clear(); }
                if (n == u"pStyle") style = styleNames.value(attr(x,"val"),attr(x,"val"));
                if (n == u"outlineLvl") style = "Heading" + QString::number(attr(x,"val").toInt()+1);
                if (n == u"tab") p += '\t';
                if (n == u"br") p += '\n';
                if (n == u"t") p += x.readElementText();
            } else if (n == u"p") {
                if (depth) { if (!cell.isEmpty()) cell += '\n'; cell += p; return; }
                ++count;
                const auto part = record(p, {{"paragraph",count}});
                if (!inspect && !check) paragraphs.append(part);
                static const QRegularExpression heading("^(?:heading|标题|title)\\s*([1-9]?)$",QRegularExpression::CaseInsensitiveOption);
                auto m = heading.match(style);
                if (m.hasMatch()) outline.append(QJsonObject{{"paragraph",count},{"level",qMax(1,m.captured(1).toInt())},{"text",inspect ? p : part}});
            } else if (n == u"tc" && depth == 1)
                cells.append(record(cell, {{"table",table},{"row",rows.size()+1},{"column",cells.size()+1}}));
            else if (n == u"tr" && depth == 1) rows.append(cells);
            else if (n == u"tbl" && --depth == 0) tables.append(rows);
        });
        QJsonObject result{{"kind","text"},{"paragraphCount",count},{"tableCount",table},{"outline",outline}};
        if (!inspect) { result["paragraphs"] = paragraphs; result["tables"] = tables; }
        return result;
    }

    QStringList parts(const QString& base, const QString& file, const QString& tag, QStringList& names)
    {
        QHash<QString,QString> targets;
        parse(base + "_rels/" + file + ".rels",[&](Xml& x) {
            if (x.isStartElement() && x.name()==u"Relationship" && attr(x,"TargetMode")!="External") {
                const auto target = attr(x,"Target");
                targets[attr(x,"Id")] = QDir::cleanPath(target.startsWith('/') ? target.mid(1) : base+target);
            }
        });
        QStringList paths;
        parse(base+file,[&](Xml& x) {
            if (x.isStartElement() && x.name()==tag) {
                paths << targets.value(attr(x,"id"));
                names << attr(x,"name");
            }
        });
        return paths;
    }

    QJsonObject workbook(const QString& sheet)
    {
        QStringList names, strings;
        auto paths = parts("xl/","workbook.xml","sheet",names);
        QJsonObject result{{"kind","spreadsheet"},{"sheetNames",QJsonArray::fromStringList(names)}};
        if (inspect) return result;
        if (sizes.contains("xl/sharedStrings.xml"))
            parse("xl/sharedStrings.xml",[&](Xml& x) {
                if (!x.isStartElement()) return;
                if (x.name()==u"si") strings.append(QString());
                if (x.name()==u"t" && !strings.isEmpty()) strings.last() += x.readElementText();
            });
        QJsonArray sheets;
        for (int i = 0; i < paths.size(); ++i) {
            if (!sheet.isEmpty() && (names.contains(sheet) ? names[i]!=sheet : sheet.toInt()!=i+1)) continue;
            QJsonObject cells;
            QString addr, type, value;
            parse(paths[i],[&](Xml& x) {
                if (x.isStartElement()) {
                    if (x.name()==u"c") { addr = attr(x,"r"); type = attr(x,"t"); value.clear(); }
                    else if (x.name()==u"v" || x.name()==u"t") value += x.readElementText();
                } else if (x.name()==u"c") {
                    if (type=="s") {
                        bool ok;
                        int index = value.toInt(&ok);
                        if (!ok || index<0 || index>=strings.size()) throw Error{3,"共享字符串索引无效"};
                        value = strings[index];
                    }
                    if (!addr.isEmpty()) cells[addr] = record(value,{{"sheet",names[i]},{"cell",addr}});
                }
            });
            sheets.append(QJsonObject{{"name",names[i]},{"cells",cells}});
        }
        if (sheets.isEmpty() && !sheet.isEmpty()) throw Error{3,"找不到工作表"};
        result["sheets"] = sheets;
        return result;
    }

    QJsonObject slides(int page)
    {
        QStringList names;
        auto paths = parts("ppt/","presentation.xml","sldId",names);
        if (page > paths.size()) throw Error{3,"幻灯片页码越界"};
        QJsonArray slides;
        for (int i = 0; i < paths.size(); ++i) {
            if (page && page != i+1) continue;
            QString title, p;
            QStringList lines;
            bool heading = false;
            parse(paths[i],[&](Xml& x) {
                if (x.isStartElement()) {
                    if (x.name()==u"sp") heading = false;
                    if (x.name()==u"cNvPr") {
                        static const QRegularExpression titleName("^(?:title|标题)(?:\\s*\\d+)?$",QRegularExpression::CaseInsensitiveOption);
                        heading = titleName.match(attr(x,"name")).hasMatch();
                    }
                    if (x.name()==u"ph") heading = QStringList{"title","ctrTitle"}.contains(attr(x,"type"));
                    if (x.name()==u"p") p.clear();
                    if (x.name()==u"t") p += x.readElementText();
                } else if (x.name()==u"p" && !p.isEmpty()) {
                    auto part = record(p,{{"slide",i+1}});
                    if (heading && title.isEmpty()) title = inspect ? p : part;
                    else lines << part;
                }
            });
            QJsonObject slide{{"slide",i+1},{"title",title}};
            if (!inspect) slide["text"] = lines.join('\n');
            slides.append(slide);
        }
        return {{"kind","presentation"},{"slideCount",paths.size()},{"slides",slides}};
    }

    QJsonObject read(const Options& o)
    {
        const auto ext = QFileInfo(o.args.first()).suffix().toLower();
        if ((o.has("slide") && ext!="pptx") || (o.has("sheet") && ext!="xlsx")) throw Error{2,"筛选参数与文档类型不符"};
        QJsonObject data;
        if (ext=="docx") data = word();
        else if (ext=="xlsx") data = workbook(o.get("sheet"));
        else if (ext=="pptx") data = slides(o.number("slide",0));
        else throw Error{3,"仅支持 DOCX、XLSX、PPTX"};
        if (check) return {{"count",issues.size()},{"issues",issues}};
        if (!inspect) data["text"] = plain;
        return data;
    }
};
}
QJsonObject readOffice(const Options& o)
{
    if (!QFileInfo(o.args.first()).isFile()) throw Error{3, "找不到文件 " + o.args.first()};
    return Reader(o).read(o);
}
}
