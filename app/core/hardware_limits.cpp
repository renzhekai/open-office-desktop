#include "core/hardware_limits.h"

#include <QtGlobal>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace openoffice {

// A Job Object may constrain the app even when the machine has ample RAM.
bool constrainedMemory()
{
#ifdef Q_OS_WIN
    constexpr quint64 limit = 8ULL << 30;
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status) && status.ullTotalPhys <= limit) return true;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION job{};
    if (!QueryInformationJobObject(nullptr, JobObjectExtendedLimitInformation, &job, sizeof(job), nullptr))
        return false;
    const auto flags = job.BasicLimitInformation.LimitFlags;
    return ((flags & JOB_OBJECT_LIMIT_JOB_MEMORY) && job.JobMemoryLimit <= limit)
        || ((flags & JOB_OBJECT_LIMIT_PROCESS_MEMORY) && job.ProcessMemoryLimit <= limit);
#else
    return false;
#endif
}

} // namespace openoffice
