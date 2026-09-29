#include "launcher/service_job.h"
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace gamenotify::launcher {
struct ServiceJob::State {
#ifdef Q_OS_WIN
    HANDLE job = nullptr;
    STARTUPINFOEXW startup{};
    bool attributesInitialized = false;
    ~State() {
        if (attributesInitialized) DeleteProcThreadAttributeList(startup.lpAttributeList);
        if (startup.lpAttributeList) HeapFree(GetProcessHeap(), 0, startup.lpAttributeList);
        if (job) CloseHandle(job);
    }
#endif
};

ServiceJob::ServiceJob() = default;
ServiceJob::~ServiceJob() = default;
bool ServiceJob::prepare() {
    clear();
#ifdef Q_OS_WIN
    auto state = std::make_unique<State>();
    // A null security descriptor creates a non-inheritable handle.
    state->job = CreateJobObjectW(nullptr, nullptr);
    if (!state->job) return false;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(state->job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))) return false;
    SIZE_T bytes = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
    if (!bytes) return false;
    state->startup.lpAttributeList = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(HeapAlloc(GetProcessHeap(), 0, bytes));
    if (!state->startup.lpAttributeList || !InitializeProcThreadAttributeList(state->startup.lpAttributeList, 1, 0, &bytes)) return false;
    state->attributesInitialized = true;
    // Assignment is part of CreateProcess, so the service cannot run or spawn outside this job.
    if (!UpdateProcThreadAttribute(state->startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                   &state->job, sizeof(state->job), nullptr, nullptr)) return false;
    state_ = std::move(state);
    return true;
#else
    return false;
#endif
}
#ifdef Q_OS_WIN
void ServiceJob::configure(QProcess::CreateProcessArguments* arguments) {
    state_->startup.StartupInfo = *arguments->startupInfo;
    state_->startup.StartupInfo.cb = sizeof(STARTUPINFOEXW);
    state_->startup.StartupInfo.dwFlags |= STARTF_USESHOWWINDOW;
    state_->startup.StartupInfo.wShowWindow = SW_HIDE;
    arguments->flags |= CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT;
    arguments->startupInfo = &state_->startup.StartupInfo;
}
#endif
bool ServiceJob::empty() const {
#ifdef Q_OS_WIN
    if (state_) {
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION information{};
        return QueryInformationJobObject(state_->job, JobObjectBasicAccountingInformation,
                                         &information, sizeof(information), nullptr) && information.ActiveProcesses == 0;
    }
#endif
    return true;
}
void ServiceJob::terminate() {
#ifdef Q_OS_WIN
    if (state_) TerminateJobObject(state_->job, 1);
#endif
}
void ServiceJob::clear() { state_.reset(); }
}
