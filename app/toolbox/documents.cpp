#include "tools.h"
#include "assistant/publish_file.h"
#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>
#include <QXmlStreamReader>
#include <QBuffer>
#include <QImageReader>
#include <QTemporaryDir>

namespace openoffice::tools {
WordStats analyzeDocxText(const QStringList& lines)
{
    WordStats stats;
    for (const auto& line : lines) {
        ++stats.paragraphs;
        const int before = stats.charsNoSpaces;
        bool inWord = false;
        const auto chars = line.toUcs4();
        for (qsizetype i = 0; i < chars.size(); ++i) {
            const auto ch = chars[i];
            ++stats.charsWithSpaces;
            if (!QChar::isSpace(ch)) ++stats.charsNoSpaces;
            if (QChar::script(ch) == QChar::Script_Han) ++stats.cjkChars;
            if (QChar::isDigit(ch)) ++stats.digits;
            if (QChar::isPunct(ch)) ++stats.punctuation;
            if (QChar::script(ch) == QChar::Script_Latin && QChar::isLetter(ch)) {
                if (!inWord) ++stats.latinWords;
                inWord = true;
            } else if (ch != U'\'' && ch != U'’' && ch != U'-' && !QChar::isMark(ch)) {
                inWord = false;
            }
        }
        if (stats.charsNoSpaces != before) ++stats.nonEmptyParagraphs;
    }
    stats.estPages = (stats.charsNoSpaces + 799) / 800;
    return stats;
}

namespace {
QStringList paragraphs(const QString& path){
 QZipReader zip(path);
 const QString part="word/document.xml";
 for(const auto& item:zip.fileInfoList())if(item.filePath==part)require(item.size<=64*1024*1024,"文档过大");
 QXmlStreamReader x(zip.fileData(part));QStringList out;QString line;
 while(!x.atEnd()){
 x.readNext();
 if(x.isStartElement()){
 if(x.name()==u"p")line.clear();
 else if(x.name()==u"t")line+=x.readElementText();
 else if(x.name()==u"tab")line+='\t';
 else if(x.name()==u"br")line+='\n';
 }else if(x.isEndElement()&&x.name()==u"p")out<<line;
 }
 require(!x.hasError(),"无法读取 DOCX 正文 "+path);return out;
}
QByteArray compressImage(QByteArray data,bool light){
 QBuffer source(&data);source.open(QIODevice::ReadOnly);
 QImageReader reader(&source);auto fmt=reader.format();
 if((fmt!="jpeg"&&fmt!="png")||reader.supportsAnimation())return data;
 reader.setAutoTransform(true);auto img=reader.read();int edge=light?1280:1920;
 if(img.isNull())return data;
 if(qMax(img.width(),img.height())>edge) img=img.scaled(edge,edge,Qt::KeepAspectRatio,Qt::SmoothTransformation);
 else if(fmt=="png")return data;
 QBuffer buf;buf.open(QIODevice::WriteOnly);
 if(img.save(&buf,fmt.constData(),fmt=="png"?-1:light?72:85)&&buf.size()<data.size())return buf.data();
 return data;
}
}
WordStats wordStatsFromFile(const QString& path)
{
    return analyzeDocxText(paragraphs(path));
}

void slim(const QString& src,const QString& path,bool light,Progress progress){
 QTemporaryDir tmp;require(tmp.isValid(),tmp.errorString());
 auto dest=tmp.filePath("out.zip");QZipReader zip(src);QZipWriter writer(dest);
 int changed=0;qint64 budget=512LL*1024*1024;
 QSet<QString> entries;
 for(const auto& entry:zip.fileInfoList()){
 if(entry.isDir)continue;
 auto part=entry.filePath;
 require(entry.isFile&&!entries.contains(part)&&entry.size>=0&&(budget-=entry.size)>=0&&!part.startsWith("_xmlsignatures/"),"不支持签名、异常或超大文件");
 entries.insert(part);
 auto data=zip.fileData(part);require(data.size()==entry.size,"读取失败 "+part);
 if(part.startsWith("word/media/")||part.startsWith("xl/media/")||part.startsWith("ppt/media/")){
 auto smaller=compressImage(data,light);
 if(smaller.size()<data.size()){++changed;data=smaller;progress("已压缩 "+part);}
 }
 writer.addFile(part,data);
 }
 writer.close();
 require(entries.contains("[Content_Types].xml")&&writer.status()==QZipWriter::NoError&&zip.status()==QZipReader::NoError,"无法重建 OOXML");
 QZipReader check(dest);require(check.fileInfoList().size()==entries.size(),"文档包校验失败");
 auto before=QFileInfo(src).size(),after=QFileInfo(dest).size();
 bool smaller=changed&&after>0&&after<before;
 require(publishFile(smaller?dest:src,path,false),"无法写入或已存在 "+path);
 if(!smaller){changed=0;after=before;}
 progress(QString("已替换 %1 张图片 · %2 → %3 字节 · 节省 %4%").arg(changed).arg(before).arg(after).arg((before-after)*100.0/before,0,'f',2));
}
Report compare(const QStringList& paths,bool dark){
 require(paths.size()==2,"请依次添加原稿与修订稿");return diff(paragraphs(paths[0]),paragraphs(paths[1]),dark);
}
Report diff(const QStringList& a,const QStringList& b,bool dark){
 const int m=int(a.size()),n=int(b.size());
 require((m+1LL)*(n+1LL)<=25000000,"段落过多，请按章节对比");
 QVector<int> table((m+1)*(n+1));
 auto at=[&](int i,int j)->int&{return table[i*(n+1)+j];};
 for(int i=m-1;i>=0;--i)for(int j=n-1;j>=0;--j)at(i,j)=a[i]==b[j]?at(i+1,j+1)+1:qMax(at(i+1,j),at(i,j+1));
 Report r;
 r.html=QString("<meta charset=utf-8><table width='100%' cellpadding='8' cellspacing='3' bgcolor='%1' style='color:%2'><tr><th>变化</th><th width='45%'>原稿</th><th width='45%'>修订稿</th></tr>").arg(dark?"#202733":"#f5f7fb",dark?"#e1e6ef":"#243047");
 auto row=[&](QString tag,QString left,QString right){
 auto cell=[&](QString s,QString color){return "<td"+(tag.isEmpty()?QString():" bgcolor='"+color+"'")+">"+s.toHtmlEscaped().replace("\n","<br>")+"</td>";};
 auto neutral=dark?"#28313f":"#ffffff";
 r.html+="<tr><td>"+tag+"</td>"+cell(left,tag=="新增"?neutral:dark?"#56343d":"#ffe6e8")+cell(right,tag=="删除"?neutral:dark?"#21493e":"#ddf5e8")+"</tr>";
 r.plain+=tag+"\t"+left+"\t"+right+"\n";};
 int i=0,j=0;
 while(i<m||j<n){
 if(i<m&&j<n&&a[i]==b[j]){row("",a[i++],b[j++]);continue;}
 int x=i,y=j;
 while((i<m||j<n)&&!(i<m&&j<n&&a[i]==b[j])){
 if(j==n||(i<m&&at(i+1,j)>=at(i,j+1)))++i;else ++j;
 }
 while(x<i&&y<j){row("修改",a[x++],b[y++]);++r.changed;}
 while(x<i){row("删除",a[x++],"");++r.removed;}
 while(y<j){row("新增","",b[y++]);++r.added;}
 }
 auto stats=QString("新增 %1 段　删除 %2 段　修改 %3 段").arg(r.added).arg(r.removed).arg(r.changed);
 r.html.insert(r.html.indexOf("<tr>"),"<tr><th colspan='3'>"+stats+"</th></tr>");
 r.html+="</table>";r.plain.prepend(stats+"\n");return r;
}
}
