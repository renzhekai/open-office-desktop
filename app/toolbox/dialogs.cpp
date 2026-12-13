#include "tools.h"
#include "ui/theme_tokens.h"
#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QJsonObject>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QThreadPool>
#ifdef Q_OS_WIN
#include <dwmapi.h>
#endif

namespace openoffice::tools {
namespace {
struct Dialog : QDialog{
 bool busy=false;
 Dialog(QWidget* parent,bool dark,QString title):QDialog(parent){
 setWindowTitle(title);setObjectName("tools");
#ifdef Q_OS_WIN
 BOOL immersiveDark=dark?TRUE:FALSE;
 DwmSetWindowAttribute(reinterpret_cast<HWND>(winId()),20,&immersiveDark,sizeof(immersiveDark));
#endif
 auto t=themeTokens(dark);
 setStyleSheet(QString(R"(
 QDialog#tools {background:%1}
 #tools QWidget {color:%2; font-family:'Microsoft YaHei UI';font-size:13px;}
 #tools QLabel {background:transparent;}
 #tools QLabel#title {font-size:21px;font-weight:600;}
 #tools QLabel#hint {color:%3;}
 #tools QLabel#metric {font-family:Consolas;font-size:18px;font-weight:600;color:%2;}
 #tools QCheckBox {spacing:10px;padding:5px 0;}
 #tools QCheckBox::indicator {width:14px;height:14px;background:%4;border:1px solid %5;border-radius:4px;}
 #tools QCheckBox::indicator:checked {background:%7;border:3px solid %4;width:10px;height:10px;}
 #tools QCheckBox::indicator:hover {border-color:%7;}
 #tools QLineEdit:disabled {color:%3;background:%9;}
 #tools QPushButton,#tools QLineEdit,#tools QComboBox,#tools QListWidget,#tools QTextBrowser {
 background:%4;border:1px solid %5;border-radius:7px;padding:7px 12px;min-height:20px;}
 #tools QPushButton:hover,#tools QListWidget::item:hover {background:%6;}
 #tools QPushButton:focus,#tools QLineEdit:focus,#tools QComboBox:focus,#tools QListWidget:focus,#tools QTextBrowser:focus {border:2px solid %7;outline:none;}
 #tools QLineEdit,#tools QTextBrowser,#tools QListWidget {selection-background-color:%8;selection-color:%2;}
 #tools QPushButton:checked,#tools QListWidget::item:selected {color:%7;background:%8;}
 #tools QListWidget::item {border-radius:5px;padding:7px;}
 #tools QListWidget#nav {padding:8px;background:%9;border:0;}
 #tools QPushButton#go {background:#2863d9;color:white;font-weight:600;min-width:106px;}
 #tools QPushButton#go:hover {background:#174ab4;}
 #tools QPushButton#card {text-align:left;min-height:64px;padding:10px 18px;font-size:14px;font-weight:600;}
 #tools QPushButton#card:hover {border:1px solid %7;}
 #tools QProgressBar {background:%6;border:none;height:3px;}
 #tools QProgressBar::chunk {background:%7;}
 #tools QComboBox QAbstractItemView {background:%4;color:%2;}
 )").arg(t.surface0.name(),t.inkPrimary.name(),t.inkSecondary.name(),t.surface2.name(),cssColor(t.hairlineStrong),t.surface3.name(),t.accent.name(),cssColor(t.accentSoft),t.surface1.name()));
 }
 void reject() override{if(!busy)QDialog::reject();}
};
QLabel* label(QString s,const char* name="hint"){auto* l=new QLabel(s);l->setObjectName(name);return l;}
QPushButton* button(QString s,const char* name=""){
 auto* b=new QPushButton(s);b->setObjectName(name);b->setAutoDefault(false);b->setCursor(Qt::PointingHandCursor);return b;
}
void report(QWidget* parent,bool dark,const Report& r){
 Dialog d(parent,dark,"文档对比");d.resize(910,610);
 auto* v=new QVBoxLayout(&d);v->setContentsMargins(24,22,24,24);v->setSpacing(16);
 auto* head=new QHBoxLayout;v->addLayout(head);head->addWidget(label("段落对比","title"));head->addStretch();
 auto* exportButton=button("导出报告","go");head->addWidget(exportButton);
 auto* text=new QTextBrowser;text->setHtml(r.html);v->addWidget(text);
 QObject::connect(exportButton,&QPushButton::clicked,&d,[&]{
 auto path=QFileDialog::getSaveFileName(&d,"导出对比报告","文档对比.html","网页 (*.html);;文本 (*.txt)");
 if(path.isEmpty())return;
 auto data=(path.endsWith(".txt",Qt::CaseInsensitive)?r.plain:r.html).toUtf8();
 QSaveFile out(path);if(!out.open(QIODevice::WriteOnly)||out.write(data)!=data.size()||!out.commit())QMessageBox::warning(&d,"导出失败",out.errorString());
 });
 d.exec();
}
}
QString templateCenter(QWidget* parent,bool dark,const QString& outputRoot){
 Dialog d(parent,dark,"免费模板中心");
 auto* v=new QVBoxLayout(&d);v->setContentsMargins(26,22,26,26);v->setSpacing(16);
 auto* h=new QHBoxLayout;v->addLayout(h);h->addWidget(label("免费模板中心","title"));h->addStretch();
 auto* grid=new QGridLayout;grid->setSpacing(12);v->addLayout(grid);v->addStretch();
 auto dir=(outputRoot.isEmpty()?QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation):outputRoot)+"/Open Office";
 v->addWidget(label("点击模板创建可编辑文档　·　保存位置  "+QDir::toNativeSeparators(dir)));
 QString result;QList<QPushButton*> cards,filters;
 const QStringList desc={"成果  /  差距  /  行动","红色标题  /  通知正文","观点  /  依据  /  建议","摘要  /  研究方法  /  三线表","剩余额度  /  执行率","营收  /  成本  /  净利润","任务量  /  完成率","数量  ×  单价  /  汇总","浅色清爽  /  现代商务","深蓝金线  /  咨询简报","深邃石板  /  主题发布"};
 for(int i=0;i<templates().size();++i){
 auto ext=QString(i<4?"docx":i<8?"xlsx":"pptx");
 auto* card=button(templates()[i]+"\n\n"+desc[i],"card");
 card->setFixedSize(252,98);
 auto t=themeTokens(dark);
 card->setStyleSheet("QPushButton#card{border-left:4px solid "+(i<4?t.docBlue:i<8?t.sheetGreen:t.slideAmber).name()+";}");
 cards<<card;grid->addWidget(card,i/3,i%3);
 QObject::connect(card,&QPushButton::clicked,&d,[&,i,ext]{
 try{
 require(QDir().mkpath(dir),"无法创建文档目录");
 auto base=dir+"/"+templates()[i];auto path=base+"."+ext;
 for(int k=2;QFileInfo::exists(path);++k)path=base+QString(" (%1).").arg(k)+ext;
 createTemplate(i,QCoreApplication::applicationDirPath(),path);result=path;d.accept();
 }catch(const QString& e){QMessageBox::warning(&d,"创建失败",e);}
 });
 }
 for(auto name:QStringList{"全部","文字","表格","演示"}){
 auto* filter=button(name);filter->setCheckable(true);h->addWidget(filter);filters<<filter;
 QObject::connect(filter,&QPushButton::clicked,&d,[&,filter]{
 int f=int(filters.indexOf(filter)),pos=0;for(auto* b:filters)b->setChecked(b==filter);
 for(int i=0;i<cards.size();++i){
 auto* card=cards[i];grid->removeWidget(card);bool visible=!f||i/4+1==f;
 card->setVisible(visible);if(visible){grid->addWidget(card,pos/3,pos%3);++pos;}
 }
 });
 }
 filters[0]->setChecked(true);d.exec();return result;
}
void showWordStats(QWidget* parent, QString title, const WordStats& stats, bool dark)
{
    Dialog d(parent, dark, "字数与排版统计");
    auto* layout = new QVBoxLayout(&d);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(16);
    layout->addWidget(label("字数与排版统计", "title"));
    auto* name = label(d.fontMetrics().elidedText(title, Qt::ElideMiddle, 372));
    name->setTextFormat(Qt::PlainText);
    layout->addWidget(name);
    auto* grid = new QGridLayout;
    grid->setVerticalSpacing(9);
    grid->setColumnMinimumWidth(0, 252);
    grid->setColumnMinimumWidth(1, 120);
    layout->addLayout(grid);
    int row = 0;
    auto metric = [&](QString caption, int count) {
        grid->addWidget(label(caption, "caption"), row, 0);
        grid->addWidget(label(QString::number(count), "metric"), row++, 1, Qt::AlignRight);
    };
    metric("中文字符", stats.cjkChars);
    metric("英文单词", stats.latinWords);
    metric("数字", stats.digits);
    metric("标点符号", stats.punctuation);
    metric("总字符数（含空格）", stats.charsWithSpaces);
    metric("总字符数（不含空格）", stats.charsNoSpaces);
    metric("段落数", stats.paragraphs);
    metric("非空段落", stats.nonEmptyParagraphs);
    metric("预估页数", stats.estPages);
    layout->addWidget(label("每页按 800 个非空白字符估算，实际页数取决于排版。"));
    auto* close = button("关闭", "go");
    layout->addWidget(close, 0, Qt::AlignRight);
    QObject::connect(close, &QPushButton::clicked, &d, &QDialog::accept);
    d.exec();
}

bool chooseDataClean(QWidget* parent, bool dark, QJsonObject& args)
{
    Dialog d(parent, dark, "数据清洗助手");
    auto* layout = new QVBoxLayout(&d);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(12);
    layout->addWidget(label("数据清洗助手", "title"));
    layout->addWidget(label("处理区域"));
    auto* range = new QLineEdit;
    range->setPlaceholderText("如 A2:D100，留空使用当前数据区");
    layout->addWidget(range);
    auto* trim = new QCheckBox("去除首尾空格（含不换行空格）");
    auto* remove = new QCheckBox("删除整行为空白的行");
    auto* numbers = new QCheckBox("将文本数字转为数值，保留前导零");
    auto* split = new QCheckBox("按分隔符拆分首列");
    trim->setChecked(true);
    for (auto* option : {trim, remove, numbers, split}) layout->addWidget(option);
    auto* delimiter = new QLineEdit;
    delimiter->setPlaceholderText("输入分隔符，如逗号、竖线或空格");
    delimiter->setMaxLength(16);
    layout->addWidget(delimiter);
    layout->addWidget(label("分列仅写入右侧相邻空单元格。所有更改可一步撤销。"));
    auto* footer = new QHBoxLayout;
    footer->addStretch();
    auto* cancel = button("取消");
    auto* apply = button("开始清洗", "go");
    footer->addWidget(cancel);
    footer->addWidget(apply);
    layout->addLayout(footer);
    auto update = [&] {
        delimiter->setEnabled(split->isChecked());
        apply->setEnabled(split->isChecked() ? !delimiter->text().isEmpty()
            : trim->isChecked() || remove->isChecked() || numbers->isChecked());
    };
    for (auto* option : {trim, remove, numbers, split})
        QObject::connect(option, &QCheckBox::toggled, &d, update);
    QObject::connect(delimiter, &QLineEdit::textChanged, &d, update);
    QObject::connect(cancel, &QPushButton::clicked, &d, &QDialog::reject);
    QObject::connect(apply, &QPushButton::clicked, &d, &QDialog::accept);
    update();
    if (d.exec() != QDialog::Accepted) return false;
    args = {{"trim", trim->isChecked()}, {"removeEmptyRows", remove->isChecked()}, {"numbers", numbers->isChecked()}};
    if (!range->text().trimmed().isEmpty()) args["range"] = range->text().trimmed().toUpper();
    if (split->isChecked()) args["delimiter"] = delimiter->text();
    return true;
}

void showTools(QWidget* parent,QString action,QString current,bool dark){
 Dialog d(parent,dark,"免费工具箱");d.resize(836,582);
 const QStringList ids{"convert","merge","extract","rotate","encrypt","long","pages","batch","slim","diff"};
 const QStringList titles{"PDF 与 Office 互转","PDF 合并","PDF 拆分与提取","旋转与删除页面","PDF 加密与解密","输出长图","逐页高清图片","批量格式转换","文档瘦身","文档对比"};
 auto* outer=new QHBoxLayout(&d);outer->setContentsMargins(16,16,24,16);outer->setSpacing(24);
 auto* nav=new QListWidget;nav->setObjectName("nav");nav->addItems(titles);nav->setFixedWidth(184);outer->addWidget(nav);
 auto* pane=new QVBoxLayout;pane->setSpacing(12);pane->setContentsMargins(0,8,0,8);outer->addLayout(pane);
 auto* title=label("","title");pane->addWidget(title);
 auto* hint=label("");hint->setWordWrap(true);pane->addWidget(hint);
 auto* row=new QHBoxLayout;pane->addLayout(row);
 auto* add=button("＋  添加文件"),*folder=button("添加文件夹"),*remove=button("移除"),*clear=button("清空");
 row->addWidget(add);row->addWidget(folder);row->addStretch();row->addWidget(remove);row->addWidget(clear);
 auto* list=new QListWidget;list->setDragDropMode(QAbstractItemView::InternalMove);list->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
 pane->addWidget(list,3);
 auto* options=new QHBoxLayout;pane->addLayout(options);
 auto* mode=new QComboBox;auto* range=new QLineEdit;auto* password=new QLineEdit;
 range->setPlaceholderText("页码范围，如 1-3, 5");password->setEchoMode(QLineEdit::Password);password->setPlaceholderText("PDF 打开密码");
 options->addWidget(mode);options->addWidget(range);options->addWidget(password);
 auto* destination=new QHBoxLayout;pane->addLayout(destination);
 auto* dir=new QLineEdit;dir->setPlaceholderText("输出目录");auto* browse=button("选择目录");
 destination->addWidget(dir);destination->addWidget(browse);
 auto* log=new QTextBrowser;log->setPlaceholderText("处理进度和输出路径将显示在这里");log->setMinimumHeight(78);pane->addWidget(log,2);
 auto* progress=new QProgressBar;progress->setRange(0,0);progress->setTextVisible(false);progress->setFixedHeight(3);progress->hide();pane->addWidget(progress);
 auto* foot=new QHBoxLayout;pane->addLayout(foot);foot->addWidget(label("仅在本机处理　·　保留原文件"));foot->addStretch();
 auto* go=button("开始处理","go");foot->addWidget(go);
 auto append=[&](QString path){if(dir->text().isEmpty())dir->setText(QFileInfo(path).absolutePath());list->addItem(path);};
 auto update=[&]{
 int i=nav->currentRow();int k=mode->currentIndex();
 range->setVisible((i==2&&k==0)||(i==3&&k>=0));
 };
 QObject::connect(mode,&QComboBox::currentIndexChanged,&d,update);
 QObject::connect(nav,&QListWidget::currentRowChanged,&d,[&](int i){
 title->setText(titles[i]);list->clear();log->clear();mode->clear();range->clear();password->clear();
 const QStringList hints{"PDF 转表格提取文本，转演示保留逐页图像。扫描件不做文字识别。","拖动文件调整合并顺序，首份文件名用于命名结果。","按原始页序提取选中页，或将每一页保存为单独的 PDF。","选择顺时针旋转角度或删除页面，然后填写页码。","加密时输入新密码，解密时输入当前打开密码。","自动等宽拼接为 PNG，超过 30,000 像素或像素上限时自动分卷。","每页保存为一张独立 PNG，支持 PDF、文字、表格和演示文档。","并行转换多个本地文件。不同类型的文件可能不支持同一种目标格式。","仅缩小嵌入图片，保留图片格式与文档关系。","依次添加 DOCX 原稿和修订稿。拖动文件可交换顺序。"};
 hint->setText(hints[i]);folder->setVisible(i==7);dir->setVisible(i!=9);browse->setVisible(i!=9);
 password->setVisible(i==4);mode->setVisible(i!=1&&i!=9);
 const QStringList formats{"pdf","docx","xlsx","pptx","txt","csv","rtf","odt","ods","odp"};
 if(i==0)mode->addItems({"docx","xlsx","pptx","txt","pdf"});
 if(i==2)mode->addItems({"按页提取","逐页拆分"});
 if(i==3)mode->addItems({"旋转 90°","旋转 180°","旋转 270°","删除指定页"});
 if(i==4)mode->addItems({"设置密码","去除密码"});
 if(i==5||i==6)mode->addItems({"150 DPI","200 DPI","300 DPI"});
 if(i==7)mode->addItems(formats);
 if(i==8)mode->addItems({"高清分享    1920 px  /  JPEG 85%","邮件轻量    1280 px  /  JPEG 72%"});
 update();
 });
 QObject::connect(add,&QPushButton::clicked,&d,[&]{
 int i=nav->currentRow();
 auto filter=i>=1&&i<=4?"PDF (*.pdf)":i==9?"Word (*.docx)":i==8?"Office (*.docx *.pptx *.xlsx)":"文档 (*.pdf *.doc* *.xls* *.ppt* *.odt *.ods *.odp *.txt *.csv *.rtf)";
 for(auto p:QFileDialog::getOpenFileNames(&d,"选择文件",{},filter))append(p);
 });
 QObject::connect(folder,&QPushButton::clicked,&d,[&]{
 auto path=QFileDialog::getExistingDirectory(&d,"添加文件夹");if(path.isEmpty())return;
 for(auto f:QDir(path).entryInfoList({"*.pdf","*.doc","*.docx","*.xlsx","*.xls","*.ppt","*.pptx","*.txt","*.csv","*.rtf","*.odt","*.ods","*.odp"},QDir::Files|QDir::NoSymLinks))if(!f.fileName().startsWith("~$"))append(f.absoluteFilePath());
 });
 QObject::connect(remove,&QPushButton::clicked,&d,[&]{delete list->takeItem(list->currentRow());});
 QObject::connect(clear,&QPushButton::clicked,list,&QListWidget::clear);
 QObject::connect(browse,&QPushButton::clicked,&d,[&]{auto s=QFileDialog::getExistingDirectory(&d,"选择输出目录",dir->text());if(!s.isEmpty())dir->setText(s);});
 QObject::connect(go,&QPushButton::clicked,&d,[&]{
 int i=nav->currentRow(),k=mode->currentIndex();Job j;j.action=ids[i];j.root=QCoreApplication::applicationDirPath();
 for(int x=0;x<list->count();++x)j.inputs<<list->item(x)->text();
 if(j.inputs.isEmpty()||(i!=1&&i!=7&&i!=9&&j.inputs.size()!=1)){log->setPlainText("请核对文件数量，此操作需要选择输入文件，单文件工具只处理一份。");return;}
 j.dir=dir->text();j.format=mode->currentText();j.range=range->text();j.password=password->text();password->clear();
 if(i==2&&k==1)j.action="split";
 if(i==3){j.angle=90*(k+1);if(k==3)j.action="delete";}
 if(i==4&&k==1)j.action="decrypt";
 if(i==5||i==6)j.dpi=mode->currentText().section(' ',0,0).toInt();
 j.light=k==1;
 log->clear();d.busy=true;d.setEnabled(false);progress->show();
 QThreadPool::globalInstance()->start([&,j]{
 auto post=[log](QString s){QMetaObject::invokeMethod(log,[log,s]{log->append(s.toHtmlEscaped());},Qt::QueuedConnection);};
 Report r;
 try{if(j.action=="diff")r=compare(j.inputs,dark);else run(j,post);post("处理完成");}
 catch(const QString& e){post(e);}catch(...){post("处理失败，请检查文档或降低分辨率");}
 QMetaObject::invokeMethod(&d,[&,r]{d.busy=false;d.setEnabled(true);progress->hide();if(!r.html.isEmpty())report(&d,dark,r);},Qt::QueuedConnection);
 });
 });
 nav->setCurrentRow(qMax(0,int(ids.indexOf(action=="image"?"pages":action))));
 if(!current.isEmpty()&&(action=="long"||action=="pages"||action=="slim"||action=="diff"))append(current);
 d.exec();
}
}
