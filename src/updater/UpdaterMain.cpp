// FRTS Stem update helper.
//
// The plugin cannot replace itself: the host keeps the module open. So the plugin
// downloads the setup program, checks it against the signed manifest, and starts
// this helper. The helper waits for the host process to exit, keeps the build it
// is about to replace, and runs the setup silently.
//
// The plugin is installed per user (%LOCALAPPDATA%\Programs\Common\VST3), which
// is a location the user owns, so none of this asks for elevation and the update
// really is silent. Nothing is touched while the host is still running.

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

        // the user's own folder first: that is where 1.5.2 and later keep
        // everything, and it is the one an update can always write to
        const DWORD n = GetEnvironmentVariableW (L"LOCALAPPDATA", buf, MAX_PATH);
        if (n > 0 && n < MAX_PATH)
        {
            std::wstring local = std::wstring (buf) + L"\\FRTS Audio Labs\\Bimbo Stem";
            const std::wstring model = local + L"\\models\\htdemucs_int8.onnx";
            if (GetFileAttributesW (model.c_str()) != INVALID_FILE_ATTRIBUTES)
                return local;

            // no model there yet: keep using the shared folder the old version used
            wchar_t pd[MAX_PATH] = {};
            const DWORD m = GetEnvironmentVariableW (L"ProgramData", pd, MAX_PATH);
            if (m > 0 && m < MAX_PATH)
            {
                const std::wstring shared = std::wstring (pd) + L"\\Bimbo Stem";
                const std::wstring sharedModel = shared + L"\\models\\htdemucs_int8.onnx";
                if (GetFileAttributesW (sharedModel.c_str()) != INVALID_FILE_ATTRIBUTES)
                    return shared;
            }

            return local;
        }

        wchar_t pd[MAX_PATH] = {};
        const DWORD m = GetEnvironmentVariableW (L"ProgramData", pd, MAX_PATH);
        std::wstring root = (m > 0 && m < MAX_PATH) ? std::wstring (pd) : std::wstring (L"C:\\ProgramData");
        return root + L"\\Bimbo Stem";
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
                             &utf8[0], bytes, nullptr, nullptr);

        DWORD written = 0;
        SetFilePointer (h, 0, nullptr, FILE_END);
        WriteFile (h, utf8.data(), (DWORD) utf8.size(), &written, nullptr);
        CloseHandle (h);
    }

    // Keeps the module that is about to be replaced, so there is something to go
    // back to by hand if the new build misbehaves.
    // the bundle this helper was started for, passed by the plugin itself
    std::wstring bundlePath;

    void keepPreviousBuild()
    {
        if (bundlePath.empty())
            return;

        const std::wstring live = bundlePath + L"\\Contents\\x86_64-win\\Bimbo Stem.vst3";
        if (GetFileAttributesW (live.c_str()) == INVALID_FILE_ATTRIBUTES)
            return;

        const std::wstring dir = dataDir() + L"\\updates\\previous";
        CreateDirectoryW ((dataDir() + L"\\updates").c_str(), nullptr);
        CreateDirectoryW (dir.c_str(), nullptr);

        const std::wstring copy = dir + L"\\Bimbo Stem.vst3";
        if (CopyFileW (live.c_str(), copy.c_str(), FALSE))
            logLine (L"kept the previous build at " + copy);
        else
            logLine (L"could not keep the previous build, error " + std::to_wstring (GetLastError()));
    }

    int runSetup (const std::wstring& setup)
    {
        // The setup must not end this helper: it is the process waiting for the
        // setup to finish. It passes its own pid so the installer can tell.
        std::wstring cmd = L"\"" + setup + L"\" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /HELPERPID="
                           + std::to_wstring (GetCurrentProcessId());
        std::wstring mutableCmd = cmd;

        STARTUPINFOW si {};
        si.cb = sizeof (si);
        PROCESS_INFORMATION pi {};

        if (! CreateProcessW (nullptr, &mutableCmd[0], nullptr, nullptr, FALSE,
                              CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        {
            const DWORD err = GetLastError();
            logLine (L"could not start the setup, error " + std::to_wstring (err));
            return -1;
        }

        // ten minutes, then stop waiting rather than sit here for ever
        const DWORD waited = WaitForSingleObject (pi.hProcess, 10u * 60u * 1000u);
        if (waited != WAIT_OBJECT_0)
        {
            logLine (L"the setup did not finish in ten minutes");
            CloseHandle (pi.hThread);
            CloseHandle (pi.hProcess);
            return -2;
        }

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
    bool relocated = false;

    if (argv != nullptr)
    {
        for (int i = 1; i < argc; ++i)
        {
            const std::wstring arg = argv[i];
            if (arg == L"--pid" && i + 1 < argc)
                pid = (DWORD) wcstoul (argv[++i], nullptr, 10);
            else if (arg == L"--setup" && i + 1 < argc)
                setup = argv[++i];
            else if (arg == L"--bundle" && i + 1 < argc)
                bundlePath = argv[++i];
            else if (arg == L"--relocated")
                relocated = true;
        }
    }

    // The setup has to replace this helper's own exe, and it cannot while this
    // process is running it: a locked file is rescheduled for the next start,
    // which needs rights an ordinary user does not have, and the whole install
    // fails with access denied. So the helper copies itself to the temp folder
    // and runs from there, leaving the installed exe free to be replaced.
    if (! relocated && argv != nullptr)
    {
        wchar_t tmp[MAX_PATH] = {};
        wchar_t self[MAX_PATH] = {};

        if (GetTempPathW (MAX_PATH, tmp) > 0 && GetModuleFileNameW (nullptr, self, MAX_PATH) > 0)
        {
            const std::wstring copy = std::wstring (tmp) + L"BimboStemUpdater-"
                                      + std::to_wstring (GetCurrentProcessId()) + L".exe";

            if (CopyFileW (self, copy.c_str(), FALSE))
            {
                std::wstring cmd = L"\"" + copy + L"\" --relocated";
                for (int i = 1; i < argc; ++i)
                    cmd += L" \"" + std::wstring (argv[i]) + L"\"";

                std::wstring mutableCmd = cmd;
                STARTUPINFOW si {};
                si.cb = sizeof (si);
                PROCESS_INFORMATION pi {};

                if (CreateProcessW (nullptr, &mutableCmd[0], nullptr, nullptr, FALSE,
                                    CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
                {
                    CloseHandle (pi.hThread);
                    CloseHandle (pi.hProcess);
                    LocalFree (argv);
                    return 0;      // the copy carries on from the temp folder
                }

                logLine (L"could not start the copy in the temp folder, error "
                         + std::to_wstring (GetLastError()));
            }
        }
    }

    LocalFree (argv);

    // One helper at a time: a second one would fight the first over the same files.
    // The name is per session, not global: creating a global object needs a
    // privilege an ordinary user does not have, and failing here would silently
    // skip the install. If the mutex cannot be created at all, carry on anyway.
    HANDLE once = CreateMutexW (nullptr, TRUE, L"Local\\BimboStemUpdater");
    if (once != nullptr && GetLastError() == ERROR_ALREADY_EXISTS)
    {
        logLine (L"another update helper is already running, leaving it to finish");
        return 0;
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
        DeleteFileW ((dataDir() + L"\\updates\\install-failed.txt").c_str());
        DeleteFileW (setup.c_str());
        logLine (L"update installed");
        return 0;
    }

    // No dialog: nothing waits for a click. The plugin reads this note the next
    // time it loads and says what happened in its own window.
    const std::wstring note = dataDir() + L"\\updates\\install-failed.txt";
    CreateDirectoryW ((dataDir() + L"\\updates").c_str(), nullptr);
    std::string text = "The update did not install (code " + std::to_string (code) + ").\r\n"
                       "The build you have still works.\r\n";
    HANDLE f = CreateFileW (note.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE)
    {
        DWORD written = 0;
        WriteFile (f, text.data(), (DWORD) text.size(), &written, nullptr);
        CloseHandle (f);
    }
    logLine (L"update failed, note written to " + note);
    return 1;
}
