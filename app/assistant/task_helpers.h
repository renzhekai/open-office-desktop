#pragma once

// Shared by the *_tasks.cpp files only; the rest of the program uses assistant_tasks.h.

#include "assistant_tasks.h"

#include <QRegularExpression>

namespace openoffice {

QStringList missingDraftFields(const QString& request);
// 多义词仅在单独指定或紧邻风格语境时有效，避免把机构、作品名、风险/风电/像素等普通词当成风格。
bool styleCue(const QString& text, const QString& word);
// A color the model wrote as #RRGGBB anywhere in the value, or by name. Cell fills
// get light shades (text stays readable); text colors get strong ones.
QString planColor(const QString& value, bool fill);
// Points, or a Chinese size name (小四 is 12 pt, 五号 is 10.5 pt).
double planFontSize(const QString& value);
QRegularExpression phrase(const char* pattern);
// "第三", "12": a 1-based number; 0 when it is not one.
int ordinal(const QString& text);
// A header's words without a unit in brackets: "单价（元）" -> "单价".
QString headerCore(const QString& header);
struct ClauseFormat {
    QString key;
    QJsonValue value;
    QString words;
};

QString numbersText(const QList<int>& numbers, const QString& unit);
} // namespace openoffice
