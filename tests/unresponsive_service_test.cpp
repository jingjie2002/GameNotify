#include <windows.h>
#include <cwchar>
#include <filesystem>
#include <string>

// Release QA substitutes this only inside its private copied service directory.
// It intentionally ignores the stop event to exercise both bounded timers.
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    wchar_t executable[4096]{};GetModuleFileNameW(nullptr, executable, 4096);
    const auto directory=std::filesystem::path(executable).parent_path();
    const bool fileFlag=GetFileAttributesW((directory/L"qa-spawn-child.flag").c_str())!=INVALID_FILE_ATTRIBUTES;
    if (!wcsstr(GetCommandLineW(), L"--leaf") && (wcsstr(GetCommandLineW(), L"--spawn-child") || fileFlag)) {
        std::wstring command = L"\"" + std::wstring(executable) + L"\" --leaf";
        // The leaf must not recursively spawn; only the root receives this flag.
        SetEnvironmentVariableW(L"GAMENOTIFY_TEST_SPAWN_CHILD", nullptr);
        STARTUPINFOW startup{};startup.cb=sizeof(startup);PROCESS_INFORMATION child{};
        if (!CreateProcessW(executable, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child)) return 2;
        wchar_t marker[4096]{};GetEnvironmentVariableW(L"GAMENOTIFY_TEST_CHILD_MARKER", marker, 4096);
        const auto markerPath=marker[0]?std::filesystem::path(marker):directory/L"qa-child.pid";
        HANDLE file=CreateFileW(markerPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
        if (file == INVALID_HANDLE_VALUE) { TerminateProcess(child.hProcess,2);CloseHandle(child.hThread);CloseHandle(child.hProcess);return 3; }
        const std::string pid=std::to_string(child.dwProcessId);DWORD written=0;WriteFile(file,pid.data(),static_cast<DWORD>(pid.size()),&written,nullptr);CloseHandle(file);
        CloseHandle(child.hThread);CloseHandle(child.hProcess);
    }
    Sleep(INFINITE);
    return 0;
}
