#include "engine/editor_command_contract.h"
#include "engine/editor_commands.h"
#include "core/child_processes.h"
#include "core/file_io.h"
#include "core/xlsx_package.h"
#include <QJsonDocument>
#include <limits>
#include "assistant/document_style.h"
#include "assistant/assistant_commands.h"
#include <QProcess>
#include "engine/office_engine.h"
#include "engine/onlyoffice_engine_adapter.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>
#include <QtTest>
#include <QWidget>

#include <memory>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

using namespace openoffice;

class EngineContractTest final : public QObject {
    Q_OBJECT

private slots:
    void init()
    {
        const QDir workingDirectory = QDir::current();
        temporaryDirectory_ = std::make_unique<QTemporaryDir>(
            workingDirectory.absoluteFilePath(QStringLiteral("engine-contract-XXXXXX")));
        // Cleanup may only remove the fresh directory created for this test.
        temporaryDirectory_->setAutoRemove(false);
        QVERIFY(temporaryDirectory_->isValid());
        QCOMPARE(QFileInfo(temporaryDirectory_->path()).absolutePath(),
                 workingDirectory.absolutePath());
        temporaryDirectory_->setAutoRemove(true);
    }

    void cleanup()
    {
        temporaryDirectory_.reset();
    }

    void slideDesign_data()
    {
        QTest::addColumn<QString>("background");
        QTest::addColumn<bool>("dark");
        QTest::newRow("dark") << QString("#080C12") << true;
        QTest::newRow("light") << QString("#FDFEFC") << false;
        QTest::newRow("mid") << QString("#777777") << false;
    }

    void slideDesign()
    {
        QFETCH(QString, background);
        QFETCH(bool, dark);
        const QJsonObject atoms{{"backgroundColor", background}, {"primaryColor", "#416371"}, {"accentColor", "#AD7654"},
                                {"surfaceColor", "#FAF0E6"}, {"textColor", background}, {"headingFont", "微软雅黑"}, {"bodyFont", "宋体"}};
        QJsonObject args{{"title", "排版说明"}};
        QVERIFY(!usesStyledSlide(args));
        for (auto it = atoms.begin(); it != atoms.end(); ++it) {
            QVERIFY(usesStyledSlide({{it.key(), it.value()}}));
            args[it.key()] = it.value();
        }
        QVERIFY(validateCommand({"slide.add", args}).ok);
        const auto v = openoffice::slideDesign(args);
        QCOMPARE(v.canvas, background);
        QCOMPARE(v.dark, dark);
        QCOMPARE(v.primary, "#416371");
        QCOMPARE(v.accent, "#AD7654");
        QCOMPARE(v.cardBg, "#FAF0E6");
        QCOMPARE(v.headingFont, "Microsoft YaHei");
        QCOMPARE(v.bodyFont, "SimSun");
        for (const auto& ink : {v.ink, v.bodyInk, v.muted, v.highlight}) QVERIFY(contrastRatio(ink, background) >= 4.5);
        for (const auto& ink : {v.onPrimary, v.onPrimaryMuted}) QVERIFY(contrastRatio(ink, v.primary) >= 4.5);
        QVERIFY(contrastRatio(v.pillText, v.pillBg) >= 4.5);
        QVERIFY(!v.cardHeader.isEmpty() && !v.border.isEmpty());
        args["style"] = "keynote-swiss";
        args["textColor"] = dark ? "#FFEECC" : "#000000";
        QCOMPARE(openoffice::slideDesign(args).bodyInk, args["textColor"].toString());
        QVERIFY(usesStyledSlide({{"layout", "cover"}}));
        QVERIFY(usesStyledSlide({{"style", "keynote-swiss"}}));
    }

    void adapterSchemaContract()
    {
        using namespace editor_contract;
        QHash<QString, QJsonObject> schemas;
        for (const auto& value : commandCatalogJson(true)) {
            const auto tool = value.toObject();
            schemas.insert(tool["name"].toString(), tool["inputSchema"].toObject());
        }
        for (const auto& name : editorCommandNames()) QVERIFY2(findCommand(name), qPrintable(name));
        for (const auto& spec : commandCatalog()) {
            if (!editorCommandNames().contains(spec.name)) continue;
            const auto schema = schemas.value(spec.name);
            const auto properties = schema["properties"].toObject();
            QCOMPARE(properties.size(), spec.arguments.size());
            const auto& tables = editorCommandArguments();
            const auto row = tables.constFind(spec.name);
            if (row != tables.cend()) QCOMPARE(row->size(), properties.size());
            for (const auto& arg : spec.arguments) {
                const auto field = properties[arg.name].toObject();
                const auto label = spec.name + "." + arg.name;
                QVERIFY2(!field.isEmpty(), qPrintable(label));
                QCOMPARE(schema["required"].toArray().contains(arg.name), arg.required);
                if (arg.name == "fontSize") QCOMPARE(field["multipleOf"].toDouble(), 0.5);
                if (row == tables.cend()) continue; // 该命令直接复核共享契约，无独立参数表
                const auto it = std::find_if(row->cbegin(), row->cend(), [&](const auto& item) {
                    return QLatin1String(item.name) == arg.name;
                });
                QVERIFY2(it != row->cend(), qPrintable(label));
                QCOMPARE(it->required, arg.required);
                if (it->kind == 'p') {
                    QCOMPARE(field["oneOf"].toArray().size(), 2);
                    QCOMPARE(field["oneOf"].toArray().first().toObject()["maxItems"].toInt(), it->maximum);
                    continue;
                }
                const QString expected = it->kind == 'd' ? "number" : it->kind == 'i' ? "integer" :
                    it->kind == 'b' ? "boolean" : it->kind == 'g' || it->kind == 'l' ? "array" : "string";
                QVERIFY2(field["type"] == expected, qPrintable(label));
                if (expected == "number" || expected == "integer") {
                    QVERIFY2(field["minimum"].toDouble() == it->minimum && field["maximum"].toInt() == it->maximum,
                             qPrintable(label));
                }
                if (expected == "array") QCOMPARE(field["maxItems"].toInt(), it->maximum);
                if (expected == "string" && it->maxLength) QVERIFY2(field["maxLength"].toInt() == it->maxLength, qPrintable(label));
                if (!it->choices.isEmpty()) QCOMPARE(field["enum"].toArray(), QJsonArray::fromStringList(it->choices));
            }
        }
    }

    void adapterFormattingBoundaries()
    {
        using namespace editor_contract;
        const auto check = [](const QString& name, QJsonObject args, bool ok, const QString& parameter) {
            const auto shared = validateCommand({name, args});
            const auto error = validateEditorArguments(name, args);
            QVERIFY2(shared.ok == ok, qPrintable(name + shared.message));
            QVERIFY2(error.isEmpty() == ok, qPrintable(name + error));
            if (!ok) {
                QVERIFY2(shared.message.contains(parameter), qPrintable(shared.message));
                QVERIFY2(error.contains(parameter), qPrintable(error));
            }
        };
        const QMap<QString,QJsonObject> commands{
            {"format.paragraphs", {{"paragraphs","1"}}}, {"format.selection", {}},
            {"text.insert", {{"text","插入时直接给固定行距 28 磅和五号字。\n第二行。"}}},
            {"format.text", {{"find","第二段，测五号字。"}}}, {"format.cells", {{"table",1}}}, {"cells.format", {{"range","A1"}}}};
        for (auto it = commands.cbegin(); it != commands.cend(); ++it) {
            auto args = it.value();
            for (double pt : {6.,7.5,10.5,72.,10.3,72.5,std::numeric_limits<double>::quiet_NaN()}) {
                args["fontSize"] = pt;
                check(it.key(), args, pt == 6 || pt == 7.5 || pt == 10.5 || pt == 72, "fontSize");
            }
            if (it.key() != "format.paragraphs" && it.key() != "format.selection" && it.key() != "text.insert") continue;
            args = it.value();
            for (int pt : {6,28,240,300}) {
                args["lineSpacingPt"] = pt;
                check(it.key(), args, pt <= 240, "lineSpacingPt");
            }
            args["lineSpacingPt"] = 28;
            args["fontSize"] = 10.5;
            check(it.key(), args, true, {});
            args["lineHeight"] = 1.5;
            check(it.key(), args, false, "lineHeight");
            QVERIFY(validateEditorArguments(it.key(), args).contains("lineSpacingPt"));
        }
        check("format.paragraphs", {{"fontSize",10.5}}, false, "paragraphs");
        check("format.text", {{"find","第二段，测五号字。"},{"lineSpacingPt",28}}, false, "lineSpacingPt");
        QVERIFY(!engineValueValid(fontSize(), 10.3));
        QVERIFY(!engineValueValid(fontSize(), std::numeric_limits<double>::quiet_NaN()));
    }

    void executeNativeScripts_data()
    {
        QTest::addColumn<QString>("scenario");
        for (const auto* key : {"word", "tableEnd", "pageLabels", "darkTech", "darkKeynote", "businessBlue",
                                "warmEditorial", "emeraldClean", "custom"})
            QTest::newRow(key) << QString::fromLatin1(key);
    }

    void executeNativeScripts()
    {
        QFETCH(QString, scenario);
        QProcess node;
        node.start("node", {PROJECT_SOURCE_DIR "/tests/native/adapter_regression.js", scenario});
        QVERIFY(node.waitForStarted());
        node.write(QJsonDocument(QJsonObject{{"steady",slideStyleFor("steady-blue").toJson()},
                                             {"dark",slideStyleFor("darkKeynote").toJson()}}).toJson());
        node.closeWriteChannel();
        QVERIFY(node.waitForFinished(15000));
        const auto error = node.readAllStandardError();
        QVERIFY2(node.exitStatus() == QProcess::NormalExit && node.exitCode() == 0, error.constData());
    }

    void nativeDesignScripts()
    {
        QByteArray source;
        for (const char* name : {"document/page_setup", "helpers/edit", "helpers/document", "helpers/sheet", "helpers/slide",
                                 "slide/add_styled", "sheet/chart"})
            source += editor_commands::scriptFile(QLatin1String(name)).toUtf8() + ")JS\"";
        const auto section = [&](const QByteArray& start, const QByteArray& end) {
            const auto begin = source.indexOf(start);
            const auto stop = source.indexOf(end, begin + start.size());
            return begin < 0 || stop < 0 ? QByteArray() : source.mid(begin, stop - begin);
        };
        // 直接执行编辑器脚本，记录对编辑器接口的调用。
        const auto page = section("var a=args,doc=B.GetDocument(),sections=", ")JS\"");
        QVERIFY(page.contains("pageColor(a.pageBackground)"));
        QByteArray js = "const assert=require('node:assert/strict');\n";
        js += section("var rgb=function(hex)", "\n") + "\n";
        js += section("function pageColor(hex)", ")JS\"") + "\n";
        js += section("function luminance(hex)", "function shape(role") + "\n";
        js += R"JS(
const painted=[], doc={GetFinalSection:()=>({}),SetPageColor:c=>painted.push(c)};
const B={GetDocument:()=>doc,CreateRGBColor:(...c)=>c};
let redraws=0;
const logic={setBackgroundColor:(...c)=>painted.push(c),Redraw:()=>++redraws};
const has=v=>v!=null,edit=f=>f();
function setup(args){
)JS";
        js += page;
        js += R"JS(
}
setup({pageBackground:'#F9FAFB'});setup({pageBackground:'none'});
assert.deepEqual(painted,[[249,250,251],[null,null]]);
assert.equal(redraws,2);
assert.equal(readable('#000000','#000000'),'#FFFFFF');
assert.equal(readable('#FFFFFF','#FFFFFF'),'#000000');
assert.equal(readable('#123456','#FFFFFF'),'#123456');
const args={colors:['#173859','#DDEEFF'],styleColors:['#FFFFFF']};
)JS";
        js += section("var palette=args.colors||", "\n") + "\n";
        js += R"JS(
const fills=[],sectors=[],C={CreateRGBColor:(...c)=>c,CreateSolidFill:c=>c};
const chart={SetSeriesFill:(c,i)=>fills[i]=c,SetDataPointFill:(c,s,k)=>sectors[k]=c};
const round=true,series=2,inRows=false,all={r1:0,r2:3};
)JS";
        js += section("if(typeof C.CreateSolidFill==='function'&&typeof C.CreateRGBColor==='function'){", "// No title given:");
        js += "\nassert.deepEqual(fills,[[23,56,89],[221,238,255]]);assert.deepEqual(sectors,[fills[0],fills[1],fills[0]]);";
        QProcess node;
        node.start("node", {"-"});
        QVERIFY(node.waitForStarted());
        node.write(js);
        node.closeWriteChannel();
        QVERIFY(node.waitForFinished(15000));
        QVERIFY2(node.exitCode() == 0, node.readAllStandardError().constData());
    }

    void unavailableEngineAdvertisesNoCapabilities()
    {
        OnlyOfficeEngineAdapter engine;
        const auto capabilities = engine.capabilities();
        QVERIFY(!capabilities.available);
        QVERIFY(!capabilities.open);
        QVERIFY(!capabilities.edit);
        QVERIFY(!capabilities.save);
        QVERIFY(!capabilities.create);
        QVERIFY(!capabilities.saveAs);
        QVERIFY(!engine.canCreate(DocumentKind::Text));
        QVERIFY(!engine.documentModified());
    }

    void openRefusesWithoutChangingAnExistingDocument()
    {
        const QString source = temporaryDirectory_->filePath(QStringLiteral("original.docx"));
        QByteArray original("opaque fixture bytes");
        original.append('\0');
        original.append("with a binary byte");
        writeFixture(source, original);

        OnlyOfficeEngineAdapter engine;
        const EngineResult result = engine.requestOpen(1, source, false);

        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("engine_unavailable"));
        QVERIFY(!result.message.isEmpty());
        QCOMPARE(readFixture(source), original);
        QVERIFY(!engine.capabilities().available);
    }

    void openRefusesMissingAndEmptyPaths()
    {
        OnlyOfficeEngineAdapter engine;
        quint64 requestId = 1;
        for (const auto& path : {QString(), temporaryDirectory_->filePath(QStringLiteral("missing.xlsx"))}) {
            const auto result = engine.requestOpen(requestId++, path, true);
            QVERIFY(!result.ok);
            QCOMPARE(result.code, QStringLiteral("engine_unavailable"));
        }
        QVERIFY(QDir(temporaryDirectory_->path()).entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
    }

    void saveDoesNotCreateAnyFileOrDirectory()
    {
        OnlyOfficeEngineAdapter engine;
        const QString target = temporaryDirectory_->filePath(QStringLiteral("new-folder/output.docx"));
        const auto result = engine.requestSave(1, target);

        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("engine_unavailable"));
        QVERIFY(!QFileInfo::exists(target));
        QVERIFY(!QFileInfo::exists(QFileInfo(target).absolutePath()));
    }

    void saveDoesNotOverwriteExistingDocument()
    {
        const QString target = temporaryDirectory_->filePath(QStringLiteral("existing.pptx"));
        const QByteArray original("keep the existing document exactly");
        writeFixture(target, original);

        OnlyOfficeEngineAdapter engine;
        const auto result = engine.requestSave(1, target);

        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("engine_unavailable"));
        QCOMPARE(readFixture(target), original);
    }

    void createRejectsEveryKind_data()
    {
        QTest::addColumn<int>("kind");
        QTest::newRow("text") << static_cast<int>(DocumentKind::Text);
        QTest::newRow("spreadsheet") << static_cast<int>(DocumentKind::Spreadsheet);
        QTest::newRow("presentation") << static_cast<int>(DocumentKind::Presentation);
        QTest::newRow("pdf") << static_cast<int>(DocumentKind::Pdf);
        QTest::newRow("unknown") << static_cast<int>(DocumentKind::Unknown);
    }

    void createRejectsEveryKind()
    {
        QFETCH(int, kind);
        OnlyOfficeEngineAdapter engine;
        const auto result = engine.requestCreate(1, static_cast<DocumentKind>(kind), QStringLiteral("文档1.docx"), false);

        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("engine_unavailable"));
        QVERIFY(!engine.capabilities().create);
        QVERIFY(QDir(temporaryDirectory_->path()).entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
    }

    void unavailableEngineDoesNotCreateAFakeEditor()
    {
        OnlyOfficeEngineAdapter engine;
        QWidget parent;
        const auto childrenBefore = parent.children();

        QVERIFY(engine.createEditorWidget(&parent) == nullptr);
        QVERIFY(engine.createEditorWidget(nullptr) == nullptr);
        QCOMPARE(parent.children(), childrenBefore);
    }

    void rejectedRequestsEmitNoCompletionOrStateChanges()
    {
        OnlyOfficeEngineAdapter engine;
        QSignalSpy completions(&engine, &OfficeEngine::operationFinished);
        QSignalSpy modifications(&engine, &OfficeEngine::modifiedChanged);
        QSignalSpy capabilities(&engine, &OfficeEngine::capabilitiesChanged);
        QVERIFY(completions.isValid());
        QVERIFY(modifications.isValid());
        QVERIFY(capabilities.isValid());

        const QString path = temporaryDirectory_->filePath(QStringLiteral("unavailable.docx"));
        QVERIFY(!engine.requestOpen(41, path, false).ok);
        QVERIFY(!engine.requestSave(42, path).ok);
        QVERIFY(!engine.requestCreate(43, DocumentKind::Text, QStringLiteral("文档1.docx"), true).ok);
        engine.cancelSaveDestination(); // No editor is waiting: must be a no-op.
        QVERIFY(!engine.supportsEditorCommand(QStringLiteral("text.insert")));
        const auto command = engine.requestEditorCommand(44, QStringLiteral("text.insert"),
                                                         {{QStringLiteral("text"), QStringLiteral("x")}});
        QVERIFY(!command.ok);
        QCOMPARE(command.code, QStringLiteral("engine_unavailable"));

        QCOMPARE(completions.count(), 0);
        // Give queued callbacks an event-loop turn: refusal must not schedule a
        // later success/failure completion or mutate a nonexistent session.
        QVERIFY(!completions.wait(20));
        QCOMPARE(completions.count(), 0);
        QCOMPARE(modifications.count(), 0);
        QCOMPARE(capabilities.count(), 0);
        QVERIFY(!engine.documentModified());
        QVERIFY(!QFileInfo::exists(path));
    }

    void classifyExistingFilesByCaseInsensitiveExtension_data()
    {
        QTest::addColumn<QString>("filename");
        QTest::addColumn<int>("kind");
        QTest::newRow("docx") << QStringLiteral("中文.DOCX") << static_cast<int>(DocumentKind::Text);
        QTest::newRow("xlsx") << QStringLiteral("values.Xlsx") << static_cast<int>(DocumentKind::Spreadsheet);
        QTest::newRow("pptx") << QStringLiteral("slides.pptx") << static_cast<int>(DocumentKind::Presentation);
        QTest::newRow("pdf") << QStringLiteral("read.pdf") << static_cast<int>(DocumentKind::Pdf);
        QTest::newRow("unknown") << QStringLiteral("other.bin") << static_cast<int>(DocumentKind::Unknown);
    }

    void classifyExistingFilesByCaseInsensitiveExtension()
    {
        QFETCH(QString, filename);
        QFETCH(int, kind);
        const QString path = temporaryDirectory_->filePath(filename);
        // This intentionally is not valid Office content: the helper promises
        // only extension classification, never package validity or editor support.
        writeFixture(path, QByteArray("extension classification only"));

        QCOMPARE(static_cast<int>(classifyDocument(path)), kind);
    }

    void fileNameClassificationNeedsNoExistingFile()
    {
        // Save destinations are classified before they exist.
        const QString missing = temporaryDirectory_->filePath(QStringLiteral("新文档.DOCX"));
        QCOMPARE(static_cast<int>(classifyFileName(missing)), static_cast<int>(DocumentKind::Text));
        QCOMPARE(static_cast<int>(classifyFileName(QStringLiteral("book.xlsx"))), static_cast<int>(DocumentKind::Spreadsheet));
        QCOMPARE(static_cast<int>(classifyFileName(QStringLiteral("notes.txt"))), static_cast<int>(DocumentKind::Unknown));
        QVERIFY(!QFileInfo::exists(missing));
    }

    void classificationRejectsMissingPathsAndDirectories()
    {
        const QString directory = temporaryDirectory_->filePath(QStringLiteral("folder.docx"));
        QVERIFY(QDir().mkdir(directory));

        QVERIFY(classifyDocument(directory) == DocumentKind::Unknown);
        QVERIFY(classifyDocument(temporaryDirectory_->filePath(QStringLiteral("missing.docx"))) == DocumentKind::Unknown);
        QVERIFY(classifyDocument(QString()) == DocumentKind::Unknown);
    }

    void unavailableEngineOffersNoEditorActions()
    {
        OnlyOfficeEngineAdapter engine;
        QVERIFY(!engine.supportsEditorAction(EditorAction::Print));
        QVERIFY(!engine.supportsEditorAction(EditorAction::ExportPdf));
        QVERIFY(!engine.triggerEditorAction(EditorAction::Print));
        QSignalSpy exports(&engine, &OfficeEngine::exportFinished);
        QSignalSpy prints(&engine, &OfficeEngine::printFinished);
        engine.answerOpenFiles({QStringLiteral("C:/a.png")});
        engine.answerExportDestination(QStringLiteral("C:/a.pdf"));
        engine.answerPrint(true);
        engine.stopSlideshow();
        QCOMPARE(exports.count(), 0);
        QCOMPARE(prints.count(), 0);
    }

    void writingFeelIsHarmlessWithoutAnEditor()
    {
        OnlyOfficeEngineAdapter engine;
        QSignalSpy assistant(&engine, &OfficeEngine::assistantRequested);
        WritingFeel feel;
        QVERIFY(feel.typing && feel.toolbar && feel.markdown && feel.motion && !feel.reducedMotion);
        QVERIFY(!feel.focus && !feel.typewriter);
        engine.setWritingFeel(feel);
        feel.typing = false;
        feel.reducedMotion = true;
        QVERIFY(feel != WritingFeel{});
        engine.setWritingFeel(feel);
        for (bool WritingFeel::*field : {&WritingFeel::focus, &WritingFeel::typewriter, &WritingFeel::motion}) {
            WritingFeel other;
            other.*field = !(other.*field);
            QVERIFY(other != WritingFeel{});
        }
        QCOMPARE(assistant.count(), 0);
        // The script the editors run is built into the program, with a part for each kind.
        QFile script(QStringLiteral(":/writing_feel.js"));
        QVERIFY(script.open(QIODevice::ReadOnly));
        const QByteArray body = script.readAll();
        QVERIFY(body.contains("window.__openOfficeFeel") && body.contains("configure"));
        QVERIFY(body.contains("openoffice:feel"));
        for (const char* part : {"function word()", "function cell()", "function slide()", "typewriter", "focus", "motion"})
            QVERIFY2(body.contains(part), part);
    }

    void printPageRangesAreReadLikeTheEditorWritesThem()
    {
        using Ranges = QList<QPair<int, int>>;
        QCOMPARE(parsePageRanges(QStringLiteral("1-3, 5"), 9), (Ranges{{1, 3}, {5, 5}}));
        QCOMPARE(parsePageRanges(QStringLiteral(" 4 - 2 "), 9), (Ranges{{2, 4}}));
        QCOMPARE(parsePageRanges(QStringLiteral("7-20"), 9), (Ranges{{7, 9}}));   // clipped to the document
        QCOMPARE(parsePageRanges(QStringLiteral("0-2"), 9), (Ranges{{1, 2}}));
        QCOMPARE(parsePageRanges(QStringLiteral("12"), 9), Ranges{});             // past the end
        QCOMPARE(parsePageRanges(QStringLiteral("1,a"), 9), Ranges{});            // anything unreadable: nothing
        QCOMPARE(parsePageRanges(QStringLiteral("1-2-3"), 9), Ranges{});
        QCOMPARE(parsePageRanges(QString(), 9), Ranges{});
    }

    void partBContrastAndCommandContract()
    {
        // WCAG >= 4.5:1 calibration including light shape fill under dark theme.
        QVERIFY(contrastRatio("#CBD5E1", "#F1F5F9") < 2.0);
        const QString fixedOnLightShape = readableInk("#CBD5E1", "#F1F5F9");
        QVERIFY2(contrastRatio(fixedOnLightShape, "#F1F5F9") >= 4.5, qPrintable(fixedOnLightShape));
        const QString fixedOnDarkSlide = readableInk("#1E293B", "#0F172A");
        QVERIFY2(contrastRatio(fixedOnDarkSlide, "#0F172A") >= 4.5, qPrintable(fixedOnDarkSlide));

        // Half-point fontSize and exact lineSpacingPt accepted across Word commands.
        QVERIFY(validateCommand({"format.paragraphs", {{"paragraphs", "all"}, {"fontSize", 10.5}, {"lineSpacingPt", 28}}}).ok);
        QVERIFY(validateCommand({"format.selection", {{"fontSize", 10.5}, {"lineSpacingPt", 28}}}).ok);
        QVERIFY(validateCommand({"text.insert", {{"text", "正文"}, {"fontSize", 10.5}, {"lineSpacingPt", 28}}}).ok);
        QVERIFY(validateCommand({"document.applyStyle", {{"style", "official-classic"}}}).ok);
        QVERIFY(validateCommand({"document.convertChinese", {{"direction", "traditional"}}}).ok);
    }

    void xlsxReservedFillsGuard()
    {
        const QString path = temporaryDirectory_->filePath(QStringLiteral("missing-gray125.xlsx"));
        const QByteArray brokenStyles =
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
            "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
            "<fills count=\"2\">"
            "<fill><patternFill patternType=\"none\"/></fill>"
            "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FF1E3A8A\"/></patternFill></fill>"
            "</fills>"
            "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
            "<cellXfs count=\"2\">"
            "<xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/>"
            "<xf numFmtId=\"0\" fontId=\"0\" fillId=\"1\" borderId=\"0\" applyFill=\"1\"/>"
            "</cellXfs></styleSheet>";
        {
            QZipWriter writer(path);
            writer.addFile(QStringLiteral("xl/styles.xml"), brokenStyles);
            writer.addFile(QStringLiteral("xl/workbook.xml"), QByteArray("<workbook/>"));
            writer.close();
        }
        QCOMPARE(ensureXlsxReservedFills(path), FillRepair::Repaired);
        QZipReader reader(path);
        const QString fixed = QString::fromUtf8(reader.fileData(QStringLiteral("xl/styles.xml")));
        reader.close();
        QVERIFY2(fixed.contains(QStringLiteral("<fills count=\"3\">")), qPrintable(fixed));
        const qsizetype iNone = fixed.indexOf(QStringLiteral("patternType=\"none\""));
        const qsizetype iGray = fixed.indexOf(QStringLiteral("patternType=\"gray125\""));
        const qsizetype iSolid = fixed.indexOf(QStringLiteral("patternType=\"solid\""));
        QVERIFY2(iNone >= 0 && iGray > iNone && iSolid > iGray, qPrintable(fixed));
        QVERIFY2(fixed.contains(QStringLiteral("fillId=\"2\"")) && !fixed.contains(QStringLiteral("fillId=\"1\"")), qPrintable(fixed));
        // Second call must be an idempotent no-op!
        QCOMPARE(ensureXlsxReservedFills(path), FillRepair::NotNeeded);

        // stageXlsxWithReservedFills: compliant workbook returns empty (no staging overhead);
        // styles-less workbook stages a compliant copy without mutating the original!
        const QString stageDir = temporaryDirectory_->filePath(QStringLiteral("staged"));
        QVERIFY(stageXlsxWithReservedFills(path, stageDir).isEmpty());

        const QString noStyles = temporaryDirectory_->filePath(QStringLiteral("no-styles.xlsx"));
        {
            QZipWriter w(noStyles);
            w.addFile(QStringLiteral("[Content_Types].xml"),
                      "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"></Types>");
            w.addFile(QStringLiteral("xl/_rels/workbook.xml.rels"),
                      "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"></Relationships>");
            w.addFile(QStringLiteral("xl/workbook.xml"), "<workbook/>");
            w.close();
        }
        const QString staged = stageXlsxWithReservedFills(noStyles, stageDir);
        QVERIFY2(!staged.isEmpty() && QFileInfo::exists(staged), qPrintable(staged));
        QZipReader origReader(noStyles);
        QVERIFY(origReader.fileData(QStringLiteral("xl/styles.xml")).isEmpty()); // 原文件未被改动
        origReader.close();
        QZipReader stagedReader(staged);
        const QString stagedStyles = QString::fromUtf8(stagedReader.fileData(QStringLiteral("xl/styles.xml")));
        const QString stagedCt = QString::fromUtf8(stagedReader.fileData(QStringLiteral("[Content_Types].xml")));
        const QString stagedRels = QString::fromUtf8(stagedReader.fileData(QStringLiteral("xl/_rels/workbook.xml.rels")));
        stagedReader.close();
        QVERIFY2(stagedStyles.contains(QStringLiteral("patternType=\"none\""))
                     && stagedStyles.contains(QStringLiteral("patternType=\"gray125\"")), qPrintable(stagedStyles));
        QVERIFY2(stagedCt.contains(QStringLiteral("/xl/styles.xml")), qPrintable(stagedCt));
        QVERIFY2(stagedRels.contains(QStringLiteral("relationships/styles")), qPrintable(stagedRels));
    }

    // openpyxl 和 pandas 写的首个填充是 <patternFill/>，按 ECMA-376 默认就是 none，不该另存副本（B-141-1）。
    void patternWithoutTypeCountsAsNone()
    {
        const QString path = temporaryDirectory_->filePath(QStringLiteral("openpyxl.xlsx"));
        writeWorkbook(path, "<fills count=\"3\"><fill><patternFill/></fill><fill><patternFill patternType=\"gray125\"/></fill>"
                            "<fill><patternFill patternType=\"solid\"/></fill></fills>");
        QCOMPARE(ensureXlsxReservedFills(path), FillRepair::NotNeeded);
        QVERIFY(stageXlsxWithReservedFills(path, temporaryDirectory_->filePath("staged")).isEmpty());
        writeWorkbook(path, "<fills count=\"2\"><fill/><fill><gradientFill/></fill></fills>");
        QCOMPARE(ensureXlsxReservedFills(path), FillRepair::Repaired);
        QCOMPARE(ensureXlsxReservedFills(path), FillRepair::NotNeeded);
        writeWorkbook(path, "<fills count=\"1\"><fill><gradientFill/></fill></fills>");
        QCOMPARE(ensureXlsxReservedFills(path), FillRepair::Repaired); // a gradient is a real fill: both go in front
    }

#ifdef Q_OS_WIN
    // 目标被占用或只读时，补齐样式表和写回都必须失败，而且原文件一个字节都不变（B-141-1、AR-01）。
    void occupiedFilesStayAsTheyAre()
    {
        const QString path = temporaryDirectory_->filePath(QStringLiteral("占用.xlsx"));
        writeWorkbook(path, "<fills count=\"1\"><fill><patternFill patternType=\"solid\"/></fill></fills>");
        const QString other = temporaryDirectory_->filePath(QStringLiteral("new.xlsx"));
        writeFixture(other, "new content");
        const QByteArray before = readFixture(path);
        QVERIFY(!fileInUse(path));
        const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
        // The way Excel holds an open workbook: others may read it, nobody may write it.
        const HANDLE holder = CreateFileW(native.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(holder != INVALID_HANDLE_VALUE);
        QVERIFY(fileInUse(path));
        QCOMPARE(ensureXlsxReservedFills(path), FillRepair::Failed);
        QVERIFY(!publishFile(other, path, true));
        CloseHandle(holder);
        QCOMPARE(readFixture(path), before);
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner));
        QVERIFY(!fileInUse(path)); // read-only is a different matter
        QVERIFY(!publishFile(other, path, true));
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner));
        QCOMPARE(readFixture(path), before);
        QVERIFY(publishFile(other, path, true));
        QCOMPARE(readFixture(path), QByteArray("new content"));
        QCOMPARE(QDir(temporaryDirectory_->path()).entryList(QDir::Files | QDir::Hidden).size(), 2); // no temporary files left
    }

    // AR-02：主程序没了，它启动的后台程序也必须结束。
    void helpersEndWithTheProgram()
    {
        QProcess child;
        child.start(QStringLiteral("cmd"), {QStringLiteral("/c"), QStringLiteral("pause")});
        QVERIFY(child.waitForStarted());
        QVERIFY(endWithThisProcess(child.processId()));
        QCOMPARE(endChildrenWithThisProcess(QStringLiteral("CMD.EXE")), 1); // found by name, already added
        QVERIFY(!endWithThisProcess(0));
        child.write("\n");
        child.closeWriteChannel();
        QVERIFY(child.waitForFinished(5000));
    }
#endif

    void logsRotate()
    {
        const QString path = temporaryDirectory_->filePath(QStringLiteral("a.log"));
        for (int round = 1; round <= 4; ++round) {
            writeFixture(path, QByteArray(20, char('0' + round)));
            rotateLog(path, 100);
            QVERIFY(QFileInfo::exists(path)); // small enough
            rotateLog(path, 10);
            QVERIFY(!QFileInfo::exists(path));
        }
        QCOMPARE(readFixture(path + ".1"), QByteArray(20, '4'));
        QCOMPARE(readFixture(path + ".2"), QByteArray(20, '3'));
        QVERIFY(!QFileInfo::exists(path + ".3"));
    }

    // B-141-5：配置目录太深时，草稿目录换到短路径，否则图表会存坏。
    void deepProfilesUseAShortRecoveryFolder()
    {
        const QString usual = QStringLiteral("C:/Program Files/Open Office/openoffice-profile");
        QCOMPARE(recoveryFolder(usual), usual + "/data/recover");
        const QString deep = QStringLiteral("C:/") + QString(120, QLatin1Char('d')) + QStringLiteral("/openoffice-profile");
        const QString folder = recoveryFolder(deep);
        QVERIFY2(!folder.startsWith(deep) && folder.size() < 110, qPrintable(folder));
        QCOMPARE(recoveryFolder(deep.toUpper()), folder); // the same folder in Windows
        QVERIFY(recoveryFolder(deep + "2") != folder);
    }

    // 命令名、适用类型、脚本文件三者必须对得上：漏登记的命令会在这里失败，不会等到用户用的时候超时。
    void everyEditorCommandHasAScript()
    {
        using namespace openoffice::editor_commands;
        for (const QString& name : editor_contract::editorCommandNames()) {
            const QJsonObject arguments = name == "document.applyStyle" ? QJsonObject{{"style", "keynote-swiss"}} : QJsonObject{};
            const QString text = script(7, name, arguments);
            QVERIFY2(text.contains("var id=\"7\"") && !text.contains("__body__"), qPrintable(name));
            QVERIFY2(!text.contains(QRegularExpression("__[a-z]+__")), qPrintable(name));
            QVERIFY2(fitsKind(name, DocumentKind::Text) || fitsKind(name, DocumentKind::Spreadsheet)
                         || fitsKind(name, DocumentKind::Presentation), qPrintable(name));
        }
        QVERIFY(script(7, "no.such", {}).isEmpty());
        QVERIFY(script(7, "document.applyStyle", {{"style", "no-such-style"}}).isEmpty());
        // Text the person typed is data, whatever it looks like.
        const QString typed = script(7, "text.insert", {{"text", "__html__ \"引号\" %1 __paste__"}});
        QVERIFY(typed.contains("var t=\"__html__ \\\"\\u5f15\\u53f7\\\" %1 __paste__\""));
    }

    // B-141-4、B-141-10：长号码按文字写入，超出工作表的地址拒绝。
    void sheetValuesAndAddressesAreChecked()
    {
        QProcess node;
        node.start("node", {"-"});
        QVERIFY(node.waitForStarted());
        QByteArray js = "const assert=require('node:assert/strict');const window={AscBuilder:{Cell:{Api:{}}}},AscBuilder=window.AscBuilder,"
                        "api={wbModel:{}},has=v=>v!==undefined&&v!==null&&v!=='',bool=v=>v===true;function reply(){assert.fail()}\n(function(){\n";
        js += editor_commands::scriptFile("helpers/sheet").toUtf8();
        js += R"JS(
for(const v of ['110101199001011234','6222021234567890123','202612240001234567','00123','+8613800000000'])assert.equal(keepText(v),'\x27'+v);
for(const v of ['0','0.5','123456789012345','=A1','-5','abc','2026-12-24','1-2','+5','','007A'])assert.equal(keepText(v),v);
assert.deepEqual(cellAt('XFD1048576'),{r:1048575,c:16383});
for(const v of ['XFE1','A1048577','A0','ZZZ1','A','1',''])assert.equal(cellAt(v),null,v);
assert.equal(area('A1:XFE2'),null);assert.equal(columnOf('XFE'),-1);assert.equal(columnOf('XFD'),16383);
assert.equal(inSheet(0,16384),false);assert.equal(inSheet(1048575,16383),true);
})();
)JS";
        node.write(js);
        node.closeWriteChannel();
        QVERIFY(node.waitForFinished(15000));
        QVERIFY2(node.exitCode() == 0, node.readAllStandardError().constData());
    }

private:
    static void writeWorkbook(const QString& path, const QByteArray& fills)
    {
        QFile::remove(path);
        QZipWriter writer(path);
        writer.addFile(QStringLiteral("xl/styles.xml"), "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
            + fills + "<cellXfs count=\"1\"><xf fillId=\"0\"/></cellXfs></styleSheet>");
        writer.addFile(QStringLiteral("xl/workbook.xml"), QByteArray("<workbook/>"));
        writer.close();
    }
    static void writeFixture(const QString& path, const QByteArray& contents)
    {
        QFile file(path);
        QVERIFY2(file.open(QIODevice::WriteOnly | QIODevice::NewOnly), qPrintable(file.errorString()));
        QCOMPARE(file.write(contents), static_cast<qint64>(contents.size()));
        file.close();
    }

    static QByteArray readFixture(const QString& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        return file.readAll();
    }

    std::unique_ptr<QTemporaryDir> temporaryDirectory_;
};

QTEST_MAIN(EngineContractTest)
#include "engine_contract_test.moc"
