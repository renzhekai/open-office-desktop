#include "tools.h"
#include "pdf_api.h"
#include "cli/cli.h"
#include "assistant/publish_file.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QLibrary>
#include <QMutex>
#include <QPainter>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QThreadPool>
#include <memory>

namespace openoffice::tools {
namespace {
using Handle=std::unique_ptr<void,void(*)(void*)>;
const PdfApi& engine(){
 static QLibrary lib(QCoreApplication::applicationDirPath()+"/openoffice_pdf_tools");
 lib.setLoadHints(QLibrary::PreventUnloadHint);
 static auto fn=reinterpret_cast<const PdfApi*(*)()>(lib.resolve("openoffice_pdf_v1"));
 require(fn,"无法加载 PDF 引擎 "+lib.errorString());
 return *fn();
}
QList<int> selection(QString spec,int count){
 QSet<int> indices;
 for(auto token:spec.replace("，",",").split(',')){
 auto m=QRegularExpression(R"(^\s*(\d+)\s*(?:-\s*(\d+))?\s*$)").match(token);
 int start=m.captured(1).toInt(),end=m.captured(2).isEmpty()?start:m.captured(2).toInt();
 require(m.hasMatch()&&start>0&&end>=start&&end<=count,QString("页码无效，文档共 %1 页").arg(count));
 for(int i=start-1;i<end;++i)indices.insert(i);
 }
 auto pages=indices.values();std::sort(pages.begin(),pages.end());return pages;
}
QStringList pdf(const Job& j,const QString& source,QString prefix,Progress progress){
 // CPdfFile shares global font and reader state.
 static QMutex mutex;
 QMutexLocker lock(&mutex);
 const auto& api=engine();
 auto open=[&](QString path,QString key=QString()){
 Handle f(api.open(path.toStdWString().c_str(),key.toStdWString().c_str()),api.close);
 require(bool(f),"无法打开 PDF，请检查文件或密码");return f;
 };
 const auto a=j.action;
 auto doc=open(source,a=="decrypt"?j.password:QString());
 auto p=doc.get();
 int count=api.pages(p);
 QStringList paths;
 auto pageName=[](int i){return QString("-第%1页").arg(i+1,2,10,QChar('0'));};
 QTemporaryDir tmp;
 require(tmp.isValid(),tmp.errorString());
 auto dest=tmp.filePath("out.pdf");
 auto publish=[&](QString path,int n,QString password=QString()){
 doc.reset();
 auto check=open(dest,password);
 require(api.pages(check.get())==n,"输出 PDF 页数异常");
 check.reset();
 if(a=="encrypt")require(!Handle(api.open(dest.toStdWString().c_str(),L""),api.close),"未能启用打开密码");
 require(publishFile(dest,path,false),"写入失败或目标已存在 "+path);
 paths<<path;progress(path);
 };
 if(a=="pages"||a=="long"){
 require(j.dpi==150||j.dpi==200||j.dpi==300,"无效 DPI");
 QList<QSize> sizes;int width=0;
 for(int i=0;i<count;++i){
 double w=0,h=0;
 require(api.size(p,i,&w,&h)&&w*j.dpi<=30000*72&&h*j.dpi<=30000*72,"页面尺寸超限");
 QSize size(qRound(w*j.dpi/72),qRound(h*j.dpi/72));
 require(!size.isEmpty(),"页面尺寸无效");
 sizes<<size;width=qMax(width,size.width());
 }
 if(a=="long") for(auto& s:sizes){
 double h=double(width)*s.height()/s.width();require(h<=30000,"等宽后单页高度超限，请降低 DPI");s=QSize(width,qRound(h));}
 int i=0;
 while(i<count){
 int end=i,height=0,w=sizes[i].width();
 do{
 int next=height+sizes[end].height();
 if(next>30000||qint64(next)*w>80000000)break;
 height=next;++end;
 }while(a=="long"&&end<count);
 require(end>i,"单页超过像素上限，请降低 DPI");
 QImage image(w,height,QImage::Format_RGBA8888);
 require(!image.isNull(),"图片内存不足");
 image.setDotsPerMeterX(qRound(j.dpi/0.0254));image.setDotsPerMeterY(image.dotsPerMeterX());
 QString suffix=a=="pages"?pageName(i):i==0&&end==count?"-长图":QString("-长图-卷%1").arg(paths.size()+1);
 int y=0;
 while(i<end){
 progress(QString("正在渲染 %1 / %2").arg(i+1).arg(count));
 require(api.pixels(p,i,w,sizes[i].height(),image.scanLine(y)),"页面渲染失败");
 y+=sizes[i++].height();
 }
 auto path=prefix+suffix+".png",temp=tmp.filePath("image.png");
 require(image.save(temp)&&publishFile(temp,path,false),"无法写入或已存在 "+path);
 paths<<path;progress(path);
 }
 if(a=="long"&&paths.size()>1)progress(QString("长图已自动分为 %1 卷").arg(paths.size()));
 return paths;
 }
 auto out=dest.toStdWString();
 if(a=="encrypt"||a=="decrypt"){
 require(!j.password.isEmpty(),"请输入密码");
 auto key=a=="encrypt"?j.password:QString();
 require(api.password(p,out.c_str(),key.toStdWString().c_str()),"密码处理失败");
 doc.reset();publish(prefix+(a=="encrypt"?"-加密.pdf":"-解密.pdf"),count,key);return paths;
 }
 if(a=="split"){
 for(int i=0;i<count;++i){
 require(api.extract(p,&i,1,out.c_str()),"拆分失败");
 publish(prefix+pageName(i)+".pdf",1);
 if(i+1<count){doc=open(source);p=doc.get();}
 }
 return paths;
 }
 QList<int> pages;
 QString tag;
 if(a=="merge"){
 require(j.inputs.size()>1,"请选择至少两份 PDF");
 for(auto path:j.inputs.mid(1)){
 progress("正在合并 "+path);
 int before=api.pages(p);
 QFile f(path);require(f.open(QIODevice::ReadOnly)&&f.size()<INT_MAX,"无法读取 "+path);
 auto data=f.readAll(); require(data.size()==f.size()&&api.append(p,data.constData(),int(data.size())),"无法合并 "+path);
 require(api.pages(p)>before,"合并未添加页面"); count=api.pages(p);
 }
 for(int i=0;i<count;++i)pages<<i;
 tag="合并";
 }else pages=selection(j.range,count);
 if(a=="rotate"){
 require(j.angle==90||j.angle==180||j.angle==270,"旋转角度无效");
 QList<int> angles;for(int i:pages)angles<<(api.angle(p,i)+j.angle)%360;
 require(api.rotate(p,pages.data(),int(pages.size()),j.angle,out.c_str()),"旋转失败");
 doc.reset();auto check=open(dest);
 for(int i=0;i<pages.size();++i)require(api.angle(check.get(),pages[i])==angles[i],"旋转校验失败");
 check.reset();publish(prefix+"-旋转.pdf",count);return paths;
 }
 if(a=="delete"){
 QList<int> keep;for(int i=0;i<count;++i)if(!std::binary_search(pages.begin(),pages.end(),i))keep<<i;
 require(!keep.empty(),"至少保留一页");pages=keep;tag="删页";
 }else if(a=="extract")tag="提取";
 require(!tag.isEmpty()&&api.extract(p,pages.data(),int(pages.size()),out.c_str()),"页面提取失败");
 publish(prefix+"-"+tag+".pdf",int(pages.size()));return paths;
}
void convert(const Job& j,QString from,QString to,Progress progress){
 try{
 cli::Options o;o.root=j.root;o.command="convert";o.args={from,to};
 if(from.endsWith(".pdf",Qt::CaseInsensitive)){
 QTemporaryDir temp;
 require(temp.isValid(),temp.errorString());
 if(to.endsWith(".pptx")){
 Job image=j;image.action="pages";
 slidesFromImages(j.root,pdf(image,from,temp.filePath("slide"),progress),to);return;
 }
 if(to.endsWith(".xlsx")){
 o.args={from,temp.filePath("pdf.txt")};cli::convert(o);
 QFile text(o.args.last());require(text.open(QIODevice::ReadOnly),text.errorString());
 QFile csv(temp.filePath("pdf.csv"));require(csv.open(QIODevice::WriteOnly),csv.errorString());
 bool any=false;
 while(!text.atEnd()){
 auto line=text.readLine().trimmed();if(line.isEmpty())continue;
 any=true;csv.write("\""+line.replace("\"","\"\"").replace("\t","\",\"")+"\"\r\n");
 }
 require(any&&csv.flush(),"PDF 中没有可提取的文本");csv.close();o.args={csv.fileName(),to};
 }
 }
 cli::convert(o);
 }catch(const cli::Error& e){throw e.message;}
}
}
QStringList run(const Job& j,Progress progress){
 if(!progress)progress=[](QString){};
 require(!j.inputs.isEmpty()&&!j.dir.isEmpty()&&QDir().mkpath(j.dir),"请选择输入文件和输出目录");
 auto src=j.inputs.first();QFileInfo f(src);
 auto prefix=QDir(j.dir).filePath(f.completeBaseName());
 if(j.action=="slim"){
 auto path=prefix+"-瘦身版."+f.suffix();slim(src,path,j.light,progress);return {path};}
 if(j.action=="batch"||j.action=="convert"){
 QThreadPool pool;pool.setMaxThreadCount(3);
 QMutex lock;QStringList results,errors;QSet<QString> outputs;
 for(auto path:j.inputs){
 auto to=QDir(j.dir).filePath(QFileInfo(path).completeBaseName()+"."+j.format);
 if(outputs.contains(to.toCaseFolded())){progress("同名冲突 "+path);continue;}
 outputs.insert(to.toCaseFolded());
 pool.start([&,path,to]{
 try{convert(j,path,to,progress);QMutexLocker guard(&lock);results<<to;progress("已转换 "+to);}
 catch(const QString& e){QMutexLocker guard(&lock);errors<<QFileInfo(path).fileName()+": "+e;progress(path+" → "+to+" 失败 · "+e);}
 });
 }
 pool.waitForDone();require(results.size()==j.inputs.size(),QString("完成 %1 / %2，%3").arg(results.size()).arg(j.inputs.size()).arg(errors.join("；")));return results;
 }
 QTemporaryDir temp;
 if((j.action=="pages"||j.action=="long")&&f.suffix().toLower()!="pdf"){
 require(temp.isValid(),temp.errorString());
 // 编辑器持有原件时，转换器可能无法识别 OOXML 包并按纯文本读取。
 // 在独立路径转换已保存的副本，保留扩展名供转换器识别。
 const auto snapshot=temp.filePath("input."+f.suffix());
 require(QFile::copy(f.filePath(),snapshot),"无法读取已保存的文档副本");
 progress("正在转换为 PDF");src=temp.filePath("source.pdf");convert(j,snapshot,src,progress);
 }
 return pdf(j,src,prefix,progress);
}
}
