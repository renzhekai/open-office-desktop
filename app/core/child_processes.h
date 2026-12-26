#pragma once

#include <QString>

namespace openoffice {

// Programs started by this one that must not stay behind when it ends for any reason, a crash or
// the task manager included: the AI engine (up to 10 GB of memory) and the editor's helpers.
// Windows ends them with this process (a job object). Programs opened for the person, such as a
// browser, are never added.
bool endWithThisProcess(qint64 processId);

// The same for the running children of this process with that file name; returns how many.
int endChildrenWithThisProcess(const QString& fileName);

} // namespace openoffice
