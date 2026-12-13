#include "tools.h"
#include "assistant/publish_file.h"
#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>
#include <QImageReader>
#include <QTemporaryDir>

namespace openoffice::tools {
QStringList templates(){
 return {"现代商务季度复盘","标准规范公文通知","咨询分析一页纸白皮书","学术研究报告","部门预算执行看板","月度财务利润表","项目里程碑进度追踪表","销售明细汇总表","浅色科技风发布提案","咨询高管复盘简报","深色主题发布会"};
}
namespace {
using Parts=QMap<QString,QByteArray>;
Parts base(QString root,QString ext){
 QZipReader zip(root+"/converter/empty/zh-CN/new."+ext);
 Parts parts;
 for(auto e:zip.fileInfoList())if(e.isFile)parts[e.filePath]=zip.fileData(e.filePath);
 require(parts.contains("[Content_Types].xml"),"未找到空白文档");return parts;
}
void save(const Parts& parts,QString dest,const QStringList& images={}){
 QTemporaryDir tmp;require(tmp.isValid(),tmp.errorString());
 auto path=tmp.filePath("package.zip");QZipWriter zip(path);
 for(auto i=parts.begin();i!=parts.end();++i)zip.addFile(i.key(),i.value());
 int index=0;
 for(auto p:images){QFile f(p);require(f.open(QIODevice::ReadOnly),f.errorString());zip.addFile(QString("ppt/media/page%1.png").arg(++index),&f);}
 zip.close();require(zip.status()==QZipWriter::NoError&&publishFile(path,dest,false),"无法写入或已存在 "+dest);
}
void word(Parts& parts,int id){
 // 中文空白母版声明了 webSettings 关系，部分发行版未附对应部件。
 if(!parts.contains("word/webSettings.xml") && parts.value("word/_rels/document.xml.rels").contains("webSettings.xml"))
     parts["word/webSettings.xml"]=R"(<w:webSettings xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"/>)";
 const QStringList sections={"核心成果|目标与差距|关键复盘|下季度行动","主送单位|通知事项|工作要求|发文单位及日期","核心观点|背景与证据|方案评估|决策建议","摘要与关键词|研究问题|方法与结果|讨论与参考文献"};
 auto accent=QStringList{"215AC0","AA292D","09766C","253955"}[id];
 auto para=[&](QString text,int size,QString color,bool bold,bool center=false){
 return QString(R"(<w:p><w:pPr><w:spacing w:before="130" w:after="80" w:line="380"/><w:jc w:val="%1"/></w:pPr><w:r><w:rPr><w:rFonts w:ascii="Calibri" w:eastAsia="%2"/>%3<w:color w:val="%4"/><w:sz w:val="%5"/></w:rPr><w:t>%6</w:t></w:r></w:p>)").arg(center?"center":"left",id==1?(bold?"黑体":"仿宋"):id==3?"宋体":"微软雅黑",bold?"<w:b/>":"",color,QString::number(size),text);};
 QString body=para(QStringList{"季度复盘","关于【待填】的通知","观点白皮书","研究报告"}[id],id==1?44:42,accent,true,id%2==1);
 body+=QString(R"(<w:p><w:pPr><w:pBdr><w:bottom w:val="single" w:sz="14" w:color="%1"/></w:pBdr></w:pPr></w:p>)").arg(accent);
 int i=0;
 for(auto title:sections[id].split('|')){
 ++i;body+=para(title,id==1?32:27,accent,true);
 body+=para("【待填】",id==1?32:23,"394659",false);
 if(id==3&&i==3){
 body+=R"(<w:tbl><w:tblPr><w:tblW w:w="5000" w:type="pct"/><w:tblBorders><w:top w:val="single" w:sz="12"/><w:bottom w:val="single" w:sz="12"/></w:tblBorders></w:tblPr><w:tblGrid><w:gridCol w:w="2800"/><w:gridCol w:w="2800"/><w:gridCol w:w="2800"/></w:tblGrid>)";
 for(int n=0;n<3;++n){
 body+="<w:tr>";for(QString h:QStringList{"指标","结果","说明"})body+="<w:tc>"+QString(n?"":R"(<w:tcPr><w:tcBorders><w:bottom w:val="single" w:sz="6"/></w:tcBorders></w:tcPr>)")+para(n?"":h,21,accent,!n,true)+"</w:tc>";body+="</w:tr>";}
 body+="</w:tbl>";
 }
 }
 auto& doc=parts["word/document.xml"];auto start=doc.indexOf("<w:body>")+8;
 doc.replace(start,doc.indexOf("<w:sectPr")-start,body.toUtf8());
}
void sheet(Parts& parts,int id){
 const QStringList heads={"部门|项目|预算金额|已执行|剩余额度|执行率","月份|营业收入|营业成本|期间费用|税费|净利润","项目|里程碑|负责人|计划任务|已完成|完成率","日期|产品|渠道|数量|单价|销售额"};
 const QStringList formulas={R"(IF(COUNT(C@,D@)=2,C@-D@,""))",R"(IF(COUNT(B@:E@)=4,B@-SUM(C@:E@),""))",R"(IFERROR(IF(E@="","",E@/D@),""))",R"(IF(COUNT(D@:E@)=2,D@*E@,""))"};
 const QStringList colors={"225FBA","087267","634AB5","15597F"};
 QString styles=R"(<styleSheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><fonts count="2"><font><sz val="11"/><name val="微软雅黑"/></font><font><b/><color rgb="FFFFFFFF"/><sz val="12"/><name val="微软雅黑"/></font></fonts><fills count="4"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill><fill><patternFill patternType="solid"><fgColor rgb="FF%1"/></patternFill></fill><fill><patternFill patternType="solid"><fgColor rgb="FFEAF2FA"/></patternFill></fill></fills><borders count="1"><border/></borders><cellStyleXfs count="1"><xf numFmtId="0" fontId="0" fillId="0" borderId="0"/></cellStyleXfs><cellXfs count="6">)";
 for(int i=0;i<6;++i)styles+=QString(R"(<xf numFmtId="%1" fontId="%2" fillId="%3" borderId="0" xfId="0" applyFont="1" applyFill="1" applyNumberFormat="1"/>)").arg(i>=4?10:i==3?4:0).arg(i==1?1:0).arg(i==1?2:i==2||i==5?3:0);
 parts["xl/styles.xml"]=(styles.arg(colors[id])+"</cellXfs></styleSheet>").toUtf8();
 QString data=R"(<worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><sheetViews><sheetView showGridLines="0" workbookViewId="0"><pane ySplit="3" topLeftCell="A4" activePane="bottomLeft" state="frozen"/></sheetView></sheetViews><cols><col min="1" max="6" width="21" customWidth="1"/></cols><sheetData>)";
 auto cell=[](QString ref,QString value,int style,bool formula=false){return QString("<c r=\"%1\" s=\"%2\" ").arg(ref).arg(style)+(formula?"><f>"+value.toHtmlEscaped()+"</f>":"t=\"inlineStr\"><is><t>"+value+"</t></is>")+"</c>";};
 data+="<row r=\"1\" ht=\"36\" customHeight=\"1\">"+cell("A1",templates()[id+4],1)+"</row><row r=\"2\" ht=\"28\" customHeight=\"1\">"+cell("A2",id==2?"总体完成率":id==0?"预算总额":id==1?"净利润合计":"销售总额",2);
 QString total=id==2?R"(IFERROR(IF(COUNT(E4:E103),SUM(E4:E103)/SUM(D4:D103),""),""))":QString(R"(IF(COUNT(%1),SUM(%1),""))").arg(id==0?"C4:C103":"F4:F103");
 data+=cell("B2",total,id==2?4:3,true)+"</row><row r=\"3\" ht=\"28\" customHeight=\"1\">";
 int c=0;for(auto h:heads[id].split('|'))data+=cell(QString(QChar('A'+c++))+"3",h,1);
 data+="</row>";
 for(int i=4;i<=103;++i){
 auto row=QString::number(i);data+="<row r=\""+row+"\" ht=\"24\" customHeight=\"1\">";
 for(int k=0;k<6;++k){
 bool formula=k==5||(id==0&&k==4);bool percent=k==5&&(id==0||id==2);
 QString expr=percent&&id==0?R"(IFERROR(IF(D@="","",D@/C@),""))":formulas[id];
 data+=cell(QString(QChar('A'+k))+row,formula?expr.replace("@",row):QString(),(percent?4:0)+(i%2?(percent?1:2):0),formula);}
 data+="</row>";}
 parts["xl/worksheets/sheet1.xml"]=(data+R"(</sheetData><autoFilter ref="A3:F103"/><mergeCells count="1"><mergeCell ref="A1:F1"/></mergeCells></worksheet>)").toUtf8();
}
void slides(Parts& parts,int id,const QStringList& images){
 const bool pdf=!images.isEmpty();
 const QStringList topics{"发布提案|用户需求|产品亮点|实施计划","高管复盘|执行摘要|偏差分析|决策事项","主题发布|核心主张|技术突破|下一步"};
 auto pages=topics[id].split('|');
 auto& types=parts["[Content_Types].xml"];
 auto& pres=parts["ppt/presentation.xml"];
 auto& rel=parts["ppt/_rels/presentation.xml.rels"];
 if(pdf&&!types.contains("Extension=\"png\""))types.replace("</Types>","<Default Extension=\"png\" ContentType=\"image/png\"/></Types>");
 QString bg=id==2?"101B31":id==1?"FFFFFF":"F1F6FF",ink=id==2?"F1F5FF":"102F50",accent=id==2?"80DBF9":id==1?"006B80":"235BD7";
 auto layout=parts["ppt/slides/_rels/slide1.xml.rels"];
 layout.remove(layout.indexOf("<Relationship Id=\"rId2"),layout.indexOf("/>",layout.indexOf("<Relationship Id=\"rId2"))+2-layout.indexOf("<Relationship Id=\"rId2"));
 for(int i=1;i<=(pdf?images.size():pages.size());++i){
 QString n=QString::number(i),file="slide"+n+".xml";
 if(i>1){
 pres.replace("</p:sldIdLst>",QString("<p:sldId id=\"%1\" r:id=\"oo%2\"/></p:sldIdLst>").arg(255+i).arg(i).toUtf8());
 rel.replace("</Relationships>",QString(R"(<Relationship Id="oo%1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slide" Target="slides/%2"/></Relationships>)").arg(n,file).toUtf8());
 types.replace("</Types>",QString(R"(<Override PartName="/ppt/slides/%1" ContentType="application/vnd.openxmlformats-officedocument.presentationml.slide+xml"/></Types>)").arg(file).toUtf8());
 }
 auto links=i==1?parts["ppt/slides/_rels/slide1.xml.rels"]:layout;
 QString xml=QString(R"(<p:sld xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships" showMasterSp="0"><p:cSld><p:bg><p:bgPr><a:solidFill><a:srgbClr val="%1"/></a:solidFill><a:effectLst/></p:bgPr></p:bg><p:spTree><p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr/>)").arg(pdf?"FFFFFF":bg);
 if(pdf){
 auto sz=QImageReader(images[i-1]).size().scaled(12192000,6858000,Qt::KeepAspectRatio);
 links.replace("</Relationships>",QString(R"(<Relationship Id="page" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/image" Target="../media/page%1.png"/></Relationships>)").arg(n).toUtf8());
 xml+=QString(R"(<p:pic><p:nvPicPr><p:cNvPr id="2" name="PDF"/><p:cNvPicPr/><p:nvPr/></p:nvPicPr><p:blipFill><a:blip r:embed="page"/><a:stretch><a:fillRect/></a:stretch></p:blipFill><p:spPr><a:xfrm><a:off x="%1" y="%2"/><a:ext cx="%3" cy="%4"/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></p:spPr></p:pic>)").arg((12192000-sz.width())/2).arg((6858000-sz.height())/2).arg(sz.width()).arg(sz.height());
 }else{
 auto box=[&](int k,int y,int size,QString color,QString text){
 xml+=QString(R"(<p:sp><p:nvSpPr><p:cNvPr id="%1" name="%5"/><p:cNvSpPr txBox="1"/><p:nvPr/></p:nvSpPr><p:spPr><a:xfrm><a:off x="850000" y="%2"/><a:ext cx="10400000" cy="1100000"/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom><a:noFill/></p:spPr><p:txBody><a:bodyPr/><a:lstStyle/><a:p><a:r><a:rPr sz="%3" b="%6"><a:solidFill><a:srgbClr val="%4"/></a:solidFill><a:latin typeface="Calibri"/><a:ea typeface="微软雅黑"/></a:rPr><a:t>%5</a:t></a:r></a:p></p:txBody></p:sp>)").arg(k).arg(y).arg(size).arg(color,text).arg(k==3?1:0);};
 box(2,450000,1500,accent,QString("0%1   /   ").arg(i)+pages.first());
 box(3,i==1?2280000:1160000,i==1?5000:3400,ink,pages[i-1]);
 box(4,i==1?3560000:2600000,2100,accent,i==1?"【待填】":"关键观点　【待填】");
 if(i>1)box(5,3950000,1800,ink,"支撑依据　【待填】");
 }
 parts["ppt/slides/"+file]=(xml+"</p:spTree></p:cSld></p:sld>").toUtf8();
 parts["ppt/slides/_rels/"+file+".rels"]=links;
 }
}
}
void slidesFromImages(const QString& root,const QStringList& images,const QString& path){
 auto parts=base(root,"pptx");slides(parts,0,images);save(parts,path,images);
}
void createTemplate(int id,const QString& root,const QString& path){
 require(id>=0&&id<templates().size(),"模板无效");
 auto parts=base(root,id<4?"docx":id<8?"xlsx":"pptx");
 if(id<4)word(parts,id);else if(id<8)sheet(parts,id-4);else slides(parts,id-8,{});
 save(parts,path);
}
}
