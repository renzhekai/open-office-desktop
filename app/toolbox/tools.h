#pragma once
#include <QStringList>
#include <functional>
class QWidget;
class QJsonObject;
namespace openoffice::tools {
using Progress=std::function<void(QString)>;
struct Job{
 QString action,dir,format,range,password,root;
 QStringList inputs;
 int dpi=150, angle=90;
 bool light=false;
};
struct Report{QString html,plain; int added=0,removed=0,changed=0;};
struct WordStats {
    int cjkChars = 0, latinWords = 0, digits = 0, punctuation = 0;
    int charsWithSpaces = 0, charsNoSpaces = 0, paragraphs = 0, nonEmptyParagraphs = 0, estPages = 0;
};
WordStats analyzeDocxText(const QStringList& paragraphs);
WordStats wordStatsFromFile(const QString& path);
void showWordStats(QWidget* parent, QString title, const WordStats& stats, bool dark);
bool chooseDataClean(QWidget* parent, bool dark, QJsonObject& args);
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
