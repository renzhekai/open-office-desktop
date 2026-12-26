#pragma once

#include <QString>

// Repairs of .xlsx packages that need no editor. Depends on Qt Core only.
namespace openoffice {

// ECMA-376 keeps the first two fills of a workbook for "none" and "gray125". Files written by
// scripts may not have them; the converter then shows the first real fill wrongly (B-134-8).
enum class FillRepair {
    NotNeeded, // nothing to repair, or no .xlsx with a style sheet
    Repaired,
    Failed,    // the file is as it was
};
FillRepair ensureXlsxReservedFills(const QString& path);

// A corrected copy in stagingDir for a workbook that needs it, a missing style sheet included.
// The original is never touched. Empty when the workbook can be opened as it is.
QString stageXlsxWithReservedFills(const QString& sourcePath, const QString& stagingDir);

} // namespace openoffice
