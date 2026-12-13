#pragma once
#include <QStringList>
#include <functional>
class QWidget;
namespace openoffice::tools {
using Progress=std::function<void(QString)>;
struct Job{
 QString action,dir,format,range,password,root;
 QStringList inputs;
 int dpi=150, angle=90;
 bool light=false;
};
struct Report{QString html,plain; int added=0,removed=0,changed=0;};
inline void require(bool ok,const QString& error){if(!ok)throw error;}
QStringList run(const Job&,Progress={});
Report compare(const QStringList&,bool dark);
Report diff(const QStringList&,const QStringList&,bool dark);
void slim(const QString&,const QString&,bool,Progress);
QStringList templates();
void createTemplate(int,const QString& root,const QString& path);
void slidesFromImages(const QString&,const QStringList&,const QString&);
void showTools(QWidget*,QString action,QString current,bool dark);
QString templateCenter(QWidget*,bool dark,const QString& outputRoot);
}
