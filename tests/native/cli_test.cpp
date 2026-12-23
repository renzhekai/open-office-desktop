#include "cli/cli.h"
#include "assistant/assistant_commands.h"
#include "assistant/document_style.h"
#include "assistant/chinese_guard.h"
#include <QtTest>
#include <QTcpServer>
#include <QTcpSocket>
#include <QNetworkProxy>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

using namespace openoffice;
using namespace openoffice::cli;
class CliTest final : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    QJsonObject invoke(QStringList a) { return run(a,RUNTIME).toObject(); }
    int status(QStringList a) {
        try { run(a,RUNTIME); return 0; } catch (const Error& e) { return e.status; }
    }
private slots:
    void stage7Tools()
    {
        for(auto name:{"document.insertFootnote","document.insertEndnote","document.insertImage","slide.insertImage","sheet.pivotSummary"}) {
            const auto help=invoke({"tool-help",name});QVERIFY(help["inputSchema"].isObject());QVERIFY(validateCommand({name,help["example"].toObject()}).ok);
        }
    }

    void slideTools()
    {
        QSet<QString> names;
        for (const auto& tool : run({"tools", "--kind", "presentation"}, RUNTIME).toArray()) names.insert(tool.toObject()["name"].toString());
        for (auto name : {"slides.theme", "slide.insertTable", "slide.insertShape", "slide.styleElement"}) {
            QVERIFY(names.contains(name));
            const auto help = invoke({"tool-help", name});
            QVERIFY(help["inputSchema"].isObject());
            QVERIFY(validateCommand({name, help["example"].toObject()}).ok);
        }
        const auto add = invoke({"tool-help", "slide.add"});
        const auto fields = add["inputSchema"].toObject()["properties"].toObject();
        QCOMPARE(fields["style"].toObject()["enum"].toArray().size(), 21);
        const auto layouts = fields["layout"].toObject()["enum"].toArray();
        QCOMPARE(layouts.size(), 13);
        const auto cards = fields["cards"].toObject();
        QCOMPARE(cards["maxItems"].toInt(), 4);
        const auto card = cards["items"].toObject()["properties"].toObject();
        QCOMPARE(card["title"].toObject()["maxLength"].toInt(), 16);
        QCOMPARE(card["tag"].toObject()["maxLength"].toInt(), 8);
        QCOMPARE(card["detail"].toObject()["maxLength"].toInt(), 48);
        for (auto layout : {"cover", "agenda", "section", "bullets", "compare", "metrics", "timeline", "table", "chart", "ending", "bento", "diagram", "summary"})
            QVERIFY(layouts.contains(layout));
        QCOMPARE(fields["replaceBlank"].toObject()["type"].toString(), "boolean");
        for (auto field : {"steps", "headers", "rows", "categories", "series"})
            QCOMPARE(fields[field].toObject()["type"].toString(), "array");
        QCOMPARE(fields["series"].toObject()["items"].toObject()["properties"].toObject()["values"].toObject()["items"].toObject()["type"].toString(), "number");
        QCOMPARE(invoke({"tool-help", "slides.theme"})["example"].toObject()["palette"].toString(), "darkTech");
        QCOMPARE(status({"call", "slide.insertShape", "--arg", "shapeType=invalid"}), 2);
    }
    void usage()
    {
        QCOMPARE(status({"read"}),2);
        QCOMPARE(status({"new","x.docx","--jobs","3"}),2);
        QCOMPARE(status({"call","table.read","--arg","table=0"}),2);
        QCOMPARE(status({"read","missing.docx"}),3);
        QCOMPARE(status({"tools","--help"}),0);
        QCOMPARE(chineseGuard("再接再励,一如继往").size(),3);
    }
    void files()
    {
        for (QString ext : {"docx","xlsx","pptx"}) {
            auto path=temp.filePath("新 文档."+ext);
            QCOMPARE(status({"new",path}),0);
            QCOMPARE(status({"new",path}),3);
            QCOMPARE(invoke({"check",path})["count"].toInt(-1),0);
        }
        for (QString name : {"text-table.docx","values-formula.xlsx","text-shape.pptx"}) {
            const QString path=QString(FIXTURES)+"/"+name;
            QVERIFY(!invoke({"inspect",path})["kind"].toString().isEmpty());
            const auto doc=invoke({"read",path});
            QVERIFY(!doc["text"].toString().isEmpty());
            if (name.endsWith("docx")) QCOMPARE(doc["tables"].toArray().first().toArray().last().toArray().first().toString(),"办公套件");
            if (name.endsWith("xlsx")) QCOMPARE(doc["sheets"].toArray().first().toObject()["cells"].toObject()["C2"].toString(),"5");
            if (name.endsWith("pptx")) QCOMPARE(doc["slides"].toArray().first().toObject()["title"].toString(),"Open Office 演示样本");
            QVERIFY(invoke({"read",path,"--max-chars","4"})["text"].toString().size()<=4);
        }
    }
    void convertOpenPresentation()
    {
        const auto src = temp.filePath("经营概览.pptx");
        const auto dest = temp.filePath("经营概览.pdf");
        QVERIFY(QFile::copy(QString(FIXTURES)+"/text-shape.pptx",src));
#ifdef Q_OS_WIN
        const auto writer = CreateFileW(reinterpret_cast<LPCWSTR>(src.utf16()), GENERIC_READ | GENERIC_WRITE,
                                        FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(writer != INVALID_HANDLE_VALUE);
        const auto release = qScopeGuard([&] { CloseHandle(writer); });
#endif
        QCOMPARE(status({"convert",src,dest}),0);
        QFile pdf(dest);
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        QCOMPARE(pdf.read(5), QByteArray("%PDF-"));
    }

#ifdef Q_OS_WIN
    void lockedPresentationReportsOccupancy()
    {
        const auto src = temp.filePath("重点工作.pptx");
        QVERIFY(QFile::copy(QString(FIXTURES)+"/text-shape.pptx",src));
        const auto writer = CreateFileW(reinterpret_cast<LPCWSTR>(src.utf16()), GENERIC_WRITE,
                                        0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(writer != INVALID_HANDLE_VALUE);
        const auto release = qScopeGuard([&] { CloseHandle(writer); });
        const auto dest = temp.filePath("重点工作.pdf");
        try {
            invoke({"convert",src,dest});
            QFAIL("被独占的文件不应转换成功");
        } catch (const Error& e) {
            QCOMPARE(e.status,3);
            QVERIFY2(e.message.contains("占用") && e.message.contains("保存并关闭"),qPrintable(e.message));
        }
        QVERIFY(!QFileInfo::exists(dest));
    }
#endif

    void x2t()
    {
        const QString source=QString(FIXTURES)+"/text-table.docx";
        const QString pdf=temp.filePath("文档 转换.pdf");
        QCOMPARE(status({"convert",source,pdf}),0);
        QFile f(pdf);
        QVERIFY(f.open(QIODevice::ReadOnly) && f.read(5)=="%PDF-");
        QCOMPARE(status({"convert",source,pdf}),3);
        auto in=temp.filePath("批量");
        QVERIFY(QDir().mkpath(in));
        QVERIFY(QFile::copy(source,in+"/输入.docx"));
        QVERIFY(QFile::copy(QString(FIXTURES)+"/values-formula.xlsx",in+"/表格.xlsx"));
        auto result=invoke({"batch-convert",in,"--out",temp.filePath("输出"),"--to","pdf","--jobs","2"});
        QCOMPARE(result["succeeded"].toInt(),2);
    }
    void wordTools()
    {
        QSet<QString> names;
        for (const auto& tool : run({"tools"}, RUNTIME).toArray()) names.insert(tool.toObject()["name"].toString());
        for (auto name : {"page.setup", "document.addChart", "document.headerFooter", "document.insertBreak", "document.insertToc",
                          "document.insertRule", "format.paragraphs", "table.style"}) QVERIFY2(names.contains(name), name);
        const auto help = invoke({"tool-help", "page.setup"});
        const auto props = help["inputSchema"].toObject()["properties"].toObject();
        QCOMPARE(props["columns"].toObject()["maximum"].toInt(), 3);
        QCOMPARE(props["marginTopCm"].toObject()["minimum"].toDouble(), 0.5);
        QCOMPARE(props["columnSpacingCm"].toObject()["minimum"].toDouble(), 0.2);
        QCOMPARE(help["example"].toObject()["columns"].toInt(), 2);
        QCOMPARE(status({"call", "page.setup", "--arg", "columns=4"}), 2);
        const auto chart = invoke({"tool-help", "document.addChart"});
        const auto schema = chart["inputSchema"].toObject();
        QCOMPARE(schema["required"].toArray(), (QJsonArray{"type", "title", "categories", "series"}));
        const auto fields = schema["properties"].toObject();
        QCOMPARE(fields["categories"].toObject()["items"].toObject()["type"].toString(), "string");
        QCOMPARE(fields["series"].toObject()["items"].toObject()["properties"].toObject()["values"].toObject()["items"].toObject()["type"].toString(), "number");
        QVERIFY(!schema["examples"].toArray().isEmpty());
        auto invalid = schema["examples"].toArray().first().toObject();
        invalid["categories"] = "正文";
        invalid["series"] = "正文";
        QCOMPARE(status({"call", "document.addChart", "--args-json", QString::fromUtf8(QJsonDocument(invalid).toJson(QJsonDocument::Compact))}), 2);
    }
    void sheetTools()
    {
        QSet<QString> names;
        for (const auto& tool : run({"tools", "--kind", "spreadsheet"}, RUNTIME).toArray()) names.insert(tool.toObject()["name"].toString());
        QVERIFY(names.contains("sheet.view"));
        const auto view = invoke({"tool-help", "sheet.view"});
        const auto schema = view["inputSchema"].toObject();
        QCOMPARE(schema["required"].toArray(), QJsonArray{"gridlines"});
        QCOMPARE(schema["properties"].toObject()["gridlines"].toObject()["type"].toString(), "boolean");
        QCOMPARE(view["example"].toObject()["gridlines"].toBool(true), false);
        const auto chart = invoke({"tool-help", "chart.add"})["inputSchema"].toObject()["properties"].toObject();
        QVERIFY(chart["placement"].toObject()["enum"].toArray().contains("below"));
        QCOMPARE(chart["colors"].toObject()["items"].toObject()["pattern"].toString(), "^#[0-9A-Fa-f]{6}$");
        QVERIFY(names.contains("cells.conditionalFormat"));
        QVERIFY(invoke({"tool-help", "cells.conditionalFormat"})["inputSchema"].isObject());
    }
    void runApiTool()
    {
        for (const auto* kind : {"text", "spreadsheet", "presentation"}) {
            bool found = false;
            for (const auto& item : run({"tools", "--kind", kind}, RUNTIME).toArray())
                if (item.toObject()["name"] == "editor.runApi") found = true;
            QVERIFY(found);
        }
        const auto help = invoke({"tool-help", "editor.runApi"});
        QCOMPARE(help["title"].toString(), QString("执行高级文档脚本"));
        const auto example = help["example"].toObject();
        QVERIFY(example["code"].toString().contains("doc.GetElement"));
        QVERIFY(validateCommand({"editor.runApi", example, CommandSource::External}).ok);
    }
    void designToolSchemas()
    {
        const auto properties = [this](const QString& name) {
            return invoke({"tool-help", name})["inputSchema"].toObject()["properties"].toObject();
        };
        const auto word = properties("text.insert"), slide = properties("slide.add");
        for (const auto& schema : {word, slide}) {
            QCOMPARE(schema["headingFont"].toObject()["maxLength"].toInt(), 80);
            for (const auto* key : {"primaryColor", "accentColor", "textColor"})
                QCOMPARE(schema[QLatin1String(key)].toObject()["pattern"].toString(), "^#[0-9A-Fa-f]{6}$");
        }
        QCOMPARE(word["masthead"].toObject()["type"].toString(), "boolean");
        QCOMPARE(word["mastheadLabel"].toObject()["maxLength"].toInt(), 48);
        QCOMPARE(word["tableStyle"].toObject()["enum"].toArray(), (QJsonArray{"solid", "tint", "line", "clean"}));
        QVERIFY(word.contains("tintColor") && word.contains("calloutColor") && word.contains("pageBackground"));
        QCOMPARE(slide["bodyFont"].toObject()["maxLength"].toInt(), 80);
        QVERIFY(slide.contains("backgroundColor") && slide.contains("surfaceColor"));
        QVERIFY(properties("page.setup")["pageBackground"].toObject()["pattern"].toString().contains("none"));
        const auto colors = properties("chart.add")["colors"].toObject();
        QCOMPARE(colors["maxItems"].toInt(), 12);
        QCOMPARE(colors["items"].toObject()["pattern"].toString(), "^#[0-9A-Fa-f]{6}$");
    }

    void wordToolSchema()
    {
        const auto properties = [this](QString name) {
            return invoke({"tool-help",name})["inputSchema"].toObject()["properties"].toObject();
        };
        const auto insert = properties("text.insert");
        const auto styles = properties("document.applyStyle")["style"].toObject()["enum"].toArray();
        QCOMPARE(styles.size(),builtinStylePacks().size());
        for (const auto& pack : builtinStylePacks()) QVERIFY(styles.contains(pack.id));
        auto options = styles;
        options.prepend("none");
        QCOMPARE(insert["style"].toObject()["enum"].toArray(),options);
        QCOMPARE(insert["font"].toObject()["maxLength"].toInt(),80);
        QCOMPARE(insert["fontSize"].toObject()["type"].toString(),"number");
        QCOMPARE(insert["lineSpacingPt"].toObject()["type"].toString(),"number");
        QVERIFY(insert["position"].toObject()["enum"].toArray().contains("replaceDocument"));
        const auto para = properties("format.paragraphs");
        QCOMPARE(para["includeTables"].toObject()["type"].toString(),"boolean");
        QCOMPARE(para["fontSize"].toObject()["type"].toString(),"number");
        QCOMPARE(para["lineSpacingPt"].toObject()["type"].toString(),"number");
        const auto sel = properties("format.selection");
        QCOMPARE(sel["fontSize"].toObject()["type"].toString(),"number");
        QCOMPARE(sel["lineSpacingPt"].toObject()["type"].toString(),"number");
    }
    void catalog()
    {
        const auto tools=run({"tools"},RUNTIME).toArray();
        QCOMPARE(tools.size(),commandCatalog().size()+3);
        for (const auto& t : tools) {
            auto name=t.toObject()["name"].toString();
            auto help=invoke({"tool-help",name});
            QVERIFY(help["inputSchema"].isObject());
            // B-129-1: 校验外部命令的只读与破坏性注解，防止会丢数据或写盘的工具被标成只读。
            const auto props = help["inputSchema"].toObject()["properties"].toObject();
            const auto ann = help["annotations"].toObject();
            if (props.contains("discardChanges") || props.contains("overwrite")) {
                QVERIFY2(!ann["readOnlyHint"].toBool(true), qPrintable(name + " must not be readOnly"));
                QVERIFY2(ann["destructiveHint"].toBool(false), qPrintable(name + " must be destructive"));
            }
            if (name == "document.save")
                QVERIFY2(!ann["readOnlyHint"].toBool(true), "document.save must not be readOnly");
            if (name == "document.status" || name == "document.getText" || name == "document.outline") {
                QVERIFY2(ann["readOnlyHint"].toBool(false), qPrintable(name + " must be readOnly"));
                QVERIFY2(!ann["destructiveHint"].toBool(true), qPrintable(name + " must not be destructive"));
            }
            // tool-help 返回的 example 必须 100% 通过 validateCommand()。
            const auto primaryValid = validateCommand({name, help["example"].toObject(), CommandSource::External});
            QVERIFY2(primaryValid.ok, qPrintable("example " + name + " " + primaryValid.message));
            // 具有必填嵌套数组的命令同时核验 JSON Schema 提供的全部 examples。
            const auto examples=help["inputSchema"].toObject()["examples"].toArray();
            for (const auto& example : examples) {
                auto valid=validateCommand({name,example.toObject(),CommandSource::External});
                QVERIFY2(valid.ok,qPrintable(name+" "+valid.message));
            }
        }
    }
    void loopback()
    {
        QTcpServer server;
        server.setProxy(QNetworkProxy::NoProxy);
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const QString token=QUuid::createUuid().toString(QUuid::WithoutBraces);
        QFile endpoint(temp.filePath("endpoint.json"));
        QVERIFY(endpoint.open(QIODevice::WriteOnly));
        endpoint.write(QJsonDocument(QJsonObject{{"pid",QCoreApplication::applicationPid()},{"token",token},
            {"url",QString("http://127.0.0.1:%1/mcp").arg(server.serverPort())}}).toJson());
        endpoint.close();
        QByteArray request;
        connect(&server,&QTcpServer::newConnection,this,[&] {
            auto* socket=server.nextPendingConnection();
            connect(socket,&QTcpSocket::readyRead,socket,[&,socket] {
                request+=socket->readAll();
                if (!request.endsWith('}')) return;
                const QByteArray body=R"({"jsonrpc":"2.0","id":1,"result":{"isError":false,"structuredContent":{"ok":true}}})";
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: "+QByteArray::number(body.size())+"\r\n\r\n"+body);
                socket->disconnectFromHost();
            });
        });
        QCOMPARE(status({"call","document.status","--endpoint",endpoint.fileName(),"--timeout","3"}),0);
        QVERIFY(request.contains("Bearer "+token.toUtf8()) && request.contains("tools/call"));
    }
};
QTEST_GUILESS_MAIN(CliTest)
#include "cli_test.moc"
