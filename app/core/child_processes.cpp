#include "core/child_processes.h"

#include <QtGlobal>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <tlhelp32.h>
#endif

namespace openoffice {
#ifdef Q_OS_WIN
namespace {
// Never closed: Windows closes the last handle when this process ends, and that ends the job.
HANDLE job()
{
    static const HANDLE handle = [] {
        HANDLE created = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (created && !SetInformationJobObject(created, JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
            CloseHandle(created);
            created = nullptr;
        }
        return created;
    }();
    return handle;
}
}

bool endWithThisProcess(qint64 processId)
{
    if (!job() || processId <= 0) return false;
    const HANDLE process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION,
                                       FALSE, static_cast<DWORD>(processId));
    if (!process) return false;
    BOOL already = FALSE;
    const bool added = (IsProcessInJob(process, job(), &already) && already) || AssignProcessToJobObject(job(), process);
    CloseHandle(process);
    return added;
}

int endChildrenWithThisProcess(const QString& fileName)
{
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    int added = 0;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry))
        if (entry.th32ParentProcessID == GetCurrentProcessId()
            && fileName.compare(QString::fromWCharArray(entry.szExeFile), Qt::CaseInsensitive) == 0
            && endWithThisProcess(entry.th32ProcessID))
            ++added;
    CloseHandle(snapshot);
    return added;
}
#else
bool endWithThisProcess(qint64) { return false; }
int endChildrenWithThisProcess(const QString&) { return 0; }
#endif
} // namespace openoffice
