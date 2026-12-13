#pragma once
#include "assistant/assistant_tasks.h"

namespace openoffice {
struct GuardHit {
    int offset;
    Correction fix;
};
QList<PlannedEdit> guardTable(QList<PlannedEdit> plan, const QList<Correction>& model, const TableGrid& grid, int table);
QList<GuardHit> chineseGuard(const QString& text);
QString cleanChinese(QString text, bool particles = false);
QList<Correction> mergedCorrections(const QString& text, const QList<Correction>& model);
}
