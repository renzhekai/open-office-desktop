#include "toolbox/tools.h"
#include "toolbox/pdf_api.h"
#include "cli/cli.h"
#include "assistant/assistant_commands.h"
#include <QtTest>
#include <QImage>
#include <QPainter>
#include <QPdfWriter>
#include <QLibrary>
#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>

using namespace openoffice;
using namespace openoffice::tools;
void toolboxChecks(){
 try{
 QTemporaryDir tmp;QVERIFY(tmp.isValid());
 const auto dir=tmp.path();
 // Generated fixtures contain only explicit test labels and measured images.
 const auto source=tmp.filePath("source.pdf");
 {QPdfWriter writer(source);writer.setResolution(72);QPainter painter(&writer);
 painter.fillRect(QRect(100,100,150,160),QColor("#245ab9"));painter.drawText(100,90,"PDF engine verification");
 writer.newPage();painter.fillRect(QRect(50,70,200,300),QColor("#098469"));}
 QLibrary lib(QCoreApplication::applicationDirPath()+"/openoffice_pdf_tools");
 auto fn=reinterpret_cast<const PdfApi*(*)()>(lib.resolve("openoffice_pdf_v1"));QVERIFY2(fn,qPrintable(lib.errorString()));
 auto& api=*fn();
 auto pages=[&](QString path,QString password=QString()){
 auto* p=api.open(path.toStdWString().c_str(),password.toStdWString().c_str());
 if(!p)return -1;int n=api.pages(p);api.close(p);return n;};
 QCOMPARE(pages(source),2);
 Job j;j.root=TOOLBOX_ROOT;j.dir=dir;j.inputs={source};j.action="merge";j.inputs<<source;
 auto output=run(j).first();QCOMPARE(pages(output),4);
 j.inputs={output};j.action="extract";j.range="1-2, 4";QCOMPARE(pages(run(j).first()),3);
 j.action="split";QCOMPARE(run(j).size(),4);
 j.action="delete";j.range="2,4";QCOMPARE(pages(run(j).first()),2);
 j.action="rotate";j.range="1-4";j.angle=90;
 auto rotated=run(j).first();auto* p=api.open(rotated.toStdWString().c_str(),L"");QVERIFY(p);
 for(int i=0;i<4;++i)QCOMPARE(api.angle(p,i),90);
 api.close(p);
 j.action="encrypt";j.password="native-test-password";auto locked=run(j).first();
 QCOMPARE(pages(locked),-1);QCOMPARE(pages(locked,j.password),4);
 j.inputs={locked};j.action="decrypt";auto clear=run(j).first();QCOMPARE(pages(clear),4);
 j.inputs={source};j.action="pages";j.dpi=150;
 auto images=run(j);QCOMPARE(images.size(),2);
 for(auto path:images){
 QImage im(path);QVERIFY(!im.isNull());QVERIFY(im.width()>1000&&im.height()>1500);
 int colored=0;for(int y=0;y<im.height();y+=8)for(int x=0;x<im.width();x+=8)colored+=im.pixelColor(x,y).red()<240;
 QVERIFY(colored>100);
 }
 j.action="long";auto longImage=run(j).first();QImage im(longImage),first(images[0]);
 QCOMPARE(im.width(),first.width());QCOMPARE(im.height(),first.height()*2);
 j.action="extract";j.range="0-999";
 bool rejected=false;try{run(j);}catch(const QString&){rejected=true;}QVERIFY(rejected);
 auto report=diff({"A","removed","B","old","C"},{"A","B","new","C","added"},false);
 QCOMPARE(report.added,1);QCOMPARE(report.removed,1);QCOMPARE(report.changed,1);
 QCOMPARE(diff({},{"a","b"},true).added,2);
 const auto doc=tmp.filePath("photo.docx");
 QImage photo(3600,2400,QImage::Format_RGB32);
 for(int y=0;y<photo.height();++y)for(int x=0;x<photo.width();++x)photo.setPixelColor(x,y,QColor((x/32+y/24)%256,(x/21)%256,(y/17)%256));
 QBuffer encoded;encoded.open(QIODevice::WriteOnly);QVERIFY(photo.save(&encoded,"JPEG",96));
 QZipReader blank(QString(TOOLBOX_ROOT)+"/converter/empty/zh-CN/new.docx");QZipWriter zip(doc);
 for(auto entry:blank.fileInfoList()){
 if(!entry.isFile)continue;
 auto data=blank.fileData(entry.filePath);
 if(entry.filePath=="[Content_Types].xml"&&!data.contains("Extension=\"jpg\""))data.replace("</Types>","<Default Extension=\"jpg\" ContentType=\"image/jpeg\"/></Types>");
 if(entry.filePath=="word/_rels/document.xml.rels")data.replace("</Relationships>","<Relationship Id=\"photo\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" Target=\"media/photo.jpg\"/></Relationships>");
 if(entry.filePath=="word/document.xml")data.replace("<w:body>",R"(<w:body><w:p><w:r><w:drawing><wp:inline><wp:extent cx="5000000" cy="3200000"/><wp:docPr id="1" name="Measured test image"/><a:graphic xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main"><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/picture"><pic:pic xmlns:pic="http://schemas.openxmlformats.org/drawingml/2006/picture"><pic:nvPicPr><pic:cNvPr id="1" name="Measured test image"/><pic:cNvPicPr/></pic:nvPicPr><pic:blipFill><a:blip r:embed="photo"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill><pic:spPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="5000000" cy="3200000"/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></pic:spPr></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r></w:p>)");
 zip.addFile(entry.filePath,data);
 }
 zip.addFile("word/media/photo.jpg",encoded.data());zip.close();
 j.action="slim";j.inputs={doc};
 auto slimmed=run(j).first();QVERIFY(QFileInfo(slimmed).size()<QFileInfo(doc).size());
 QZipReader result(slimmed);
 int fileCount=0;for(auto entry:blank.fileInfoList())fileCount+=entry.isFile;
 QCOMPARE(result.fileInfoList().size(),fileCount+1);
 QVERIFY(QImage::fromData(result.fileData("word/media/photo.jpg")).width()<=1920);
 cli::Options check;check.args={slimmed};check.command="read";QVERIFY(!cli::readOffice(check).isEmpty());
 for(int id=0;id<templates().size();++id){
 auto path=tmp.filePath(QString::number(id)+(id<4?".docx":id<8?".xlsx":".pptx"));
 createTemplate(id,j.root,path);QVERIFY(QFileInfo(path).size()>0);
 QZipReader archive(path);
 if(id<4)QVERIFY(archive.fileData("word/document.xml").contains(QString("【待填】").toUtf8()));
 if(id>=4&&id<8){auto xml=archive.fileData("xl/worksheets/sheet1.xml");QVERIFY(xml.contains("<f>"));QVERIFY(!xml.contains("<v>"));}
 check.args={path};QVERIFY(!cli::readOffice(check).isEmpty());
 }
 QVERIFY(validateCommand({"document.cleanup",{{"halfWidth",true}}}).ok);
 QVERIFY(!validateCommand({"document.cleanup",{{"halfWidth","yes"}}}).ok);
 QVERIFY(validateCommand({"sheet.combine",{}}).ok);
 QVERIFY(!validateCommand({"cells.highlightDuplicates",{{"range","bad"}}}).ok);
 QFile js(QString(PROJECT_SOURCE_DIR)+"/app/engine/ribbon_launchers.js");QVERIFY(js.open(QIODevice::ReadOnly));
 auto script=js.readAll();QVERIFY(script.contains("view.after(tab)"));QVERIFY(script.contains("openoffice:toolbox"));QVERIFY(script.contains("ribbon.$panels = ribbon.$panels.add(panel)"));
 j.inputs={source};j.action="batch";j.format="docx";QCOMPARE(run(j).size(),1);
 j.inputs={source};j.action="batch";j.format="txt";QCOMPARE(run(j).size(),1);
 j.action="convert";j.format="pptx";QVERIFY(!run(j).isEmpty());
 }catch(const QString& e){QFAIL(qPrintable(e));}catch(const cli::Error& e){QFAIL(qPrintable(e.message));}
}