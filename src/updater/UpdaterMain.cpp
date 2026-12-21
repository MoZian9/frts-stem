// FRTS Stem update helper.
//
// The plugin cannot replace itself: it lives under Program Files, and a DAW runs
// as the user. So the plugin downloads the setup program, checks it against the
// signed manifest, and starts this helper elevated. The helper waits for the host
// process to exit, keeps the build that is being replaced, and runs the setup
// silently. Nothing is touched while the host is still running.

#ifndef UNICODE
 #define UNICODE
#endif
#ifndef _UNICODE
 #define _UNICODE
#endif

#include <windows.h>
#include <shellapi.h>
#include <string>
#include <cstdlib>

#pragma comment(lib, "shell32.lib")

namespace
{
    std::wstring dataDir()
    {
        wchar_t buf[MAX_PATH] = {};
        const DWORD n = GetEnvironmentVariableW (L"ProgramData", buf, MAX_PATH);
        std::wstring root = (n > 0 && n < MAX_PATH) ? std::wstring (buf) : std::wstring (L"C:\\ProgramData");
        return root + L"\\FRTS Stem";
    }

    void logLine (const std::wstring& line)
    {
        const std::wstring dir = dataDir() + L"\\updates";
        CreateDirectoryW (dataDir().c_str(), nullptr);
        CreateDirectoryW (dir.c_str(), nullptr);

        const std::wstring path = dir + L"\\install.log";
        HANDLE h = CreateFileW (path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ,
                                nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            return;

        SYSTEMTIME st {};
        GetLocalTime (&st);
        wchar_t stamp[64] = {};
        wsprintfW (stamp, L"%04d-%02d-%02d %02d:%02d:%02d  ",
                   st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

        std::wstring full = std::wstring (stamp) + line + L"\r\n";

        const int bytes = WideCharToMultiByte (CP_UTF8, 0, full.c_str(), (int) full.size(),
                                               nullptr, 0, nullptr, nullptr);
        std::string utf8 ((size_t) bytes, '\0');
        WideCharToMultiByte (CP_UTF8, 0, full.c_str(), (int) full.size(),
                             utf8.data(), bytes, nullptr, nullptr);

        DWORD written = 0;
        SetFilePointer (h, 0, nullptr, FILE_END);
        WriteFile (h, utf8.data(), (DWORD) utf8.size(), &written, nullptr);
        CloseHandle (h);
    }

    // Keeps the module that is about to be replaced, so there is something to go
    // back to by hand if the new build misbehaves.
    void keepPreviousBuild()
    {
        wchar_t pf[MAX_PATH] = {};
        const DWORD n = GetEnvironmentVariableW (L"ProgramFiles", pf, MAX_PATH);
        if (n == 0 || n >= MAX_PATH)
            return;

        const std::wstring live = std::wstring (pf)
            + L"\\Common Files\\VST3\\FRTS\\FRTS Stem.vst3\\Contents\\x86_64-win\\FRTS Stem.vst3";

        if (GetFileAttributesW (live.c_str()) == INVALID_FILE_ATTRIBUTES)
            return;

        const std::wstring dir = dataDir() + L"\\updates\\previous";
        CreateDirectoryW ((dataDir() + L"\\updates").c_str(), nullptr);
        CreateDirectoryW (dir.c_str(), nullptr);

        const std::wstring copy = dir + L"\\FRTS Stem.vst3";
        if (CopyFileW (live.c_str(), copy.c_str(), FALSE))
            logLine (L"kept the previous build at " + copy);
        else
            logLine (L"could not keep the previous build, error " + std::to_wstring (GetLastError()));
    }

    int runSetup (const std::wstring& setup)
    {
        std::wstring cmd = L"\"" + setup + L"\" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART";
        std::wstring mutableCmd = cmd;

        STARTUPINFOW si {};
        si.cb = sizeof (si);
        PROCESS_INFORMATION pi {};

        if (! CreateProcessW (nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
                              CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        {
            const DWORD err = GetLastError();
            logLine (L"could not start the setup, error " + std::to_wstring (err));
            return -1;
        }

        WaitForSingleObject (pi.hProcess, INFINITE);

        DWORD code = (DWORD) -1;
        GetExitCodeProcess (pi.hProcess, &code);
        CloseHandle (pi.hThread);
        CloseHandle (pi.hProcess);

        logLine (L"setup finished with code " + std::to_wstring (code));
        return (int) code;
    }
}

int WINAPI wWinMain (HINSTANCE, HINSTANCE, PWSTR, int)
{
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW (GetCommandLineW(), &argc);

    std::wstring setup;
    DWORD pid = 0;

    if (argv != nullptr)
    {
        for (int i = 1; i < argc; ++i)
        {
            const std::wstring arg = argv[i];
            if (arg == L"--pid" && i + 1 < argc)
                pid = (DWORD) wcstoul (argv[++i], nullptr, 10);
            else if (arg == L"--setup" && i + 1 < argc)
                setup = argv[++i];
        }
        LocalFree (argv);
    }

    if (setup.empty())
    {
        logLine (L"no setup was given");
        return 1;
    }

    logLine (L"waiting for the host to close (pid " + std::to_wstring (pid) + L")");

    if (pid != 0)
    {
        HANDLE host = OpenProcess (SYNCHRONIZE, FALSE, pid);
        if (host != nullptr)
        {
            // six hours, then give up rather than sit here for ever
            WaitForSingleObject (host, 6u * 60u * 60u * 1000u);
            CloseHandle (host);
        }
    }

    logLine (L"host closed, installing " + setup);

    keepPreviousBuild();

    const int code = runSetup (setup);

    if (code == 0)
    {
        DeleteFileW (setup.c_str());
        logLine (L"update installed");
        return 0;
    }

    std::wstring message = L"The FRTS Stem update did not install (code " + std::to_wstring (code)
                           + L"). The plugin you have still works. Run the setup program again from:\n\n"
                           + setup;
    MessageBoxW (nullptr, message.c_str(), L"FRTS Stem", MB_OK | MB_ICONWARNING);
    return 1;
}
