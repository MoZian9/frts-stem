#include "Updater.h"
#include <cstdlib>
#include "ed25519.h"
#include <juce_cryptography/juce_cryptography.h>
#include <memory>
#include <vector>

#if JUCE_WINDOWS
 #include <windows.h>
 #include <shellapi.h>
 #include <winver.h>
 #pragma comment(lib, "shell32.lib")
 #pragma comment(lib, "version.lib")
#endif

namespace frts
{
namespace
{
    // Where the model, the update helper and the staging files live. From 1.5.2
    // this is the user's own folder, so an update never needs rights the user
    // does not have; the shared folder is only read while it still holds the
    // model from an earlier version.
    juce::File localDir()
    {
       #if JUCE_WINDOWS
        // %LOCALAPPDATA%, which is where the installer puts the model, the helper
        // and the staging files. JUCE's userApplicationDataDirectory is %APPDATA%
        // (roaming), a different folder: reading there finds nothing, the models
        // are never seen and the update helper is never found.
        if (const auto* local = std::getenv ("LOCALAPPDATA"))
            if (local != nullptr && *local != 0)
                return juce::File (juce::String::fromUTF8 (local))
                         .getChildFile ("FRTS Audio Labs")
                         .getChildFile ("Bimbo Stem");
       #endif

        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                 .getChildFile ("FRTS Audio Labs")
                 .getChildFile ("Bimbo Stem");
    }

    juce::File sharedDir()
    {
        return juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory)
                 .getChildFile ("Bimbo Stem");
    }

    juce::File appDir()
    {
        const auto local = localDir();
        const auto shared = sharedDir();

        const bool localHasModel = local.getChildFile ("models").getChildFile ("htdemucs_fp16.onnx").existsAsFile()
                                   || local.getChildFile ("models").getChildFile ("htdemucs_int8.onnx").existsAsFile();
        const bool sharedHasModel = shared.getChildFile ("models").getChildFile ("htdemucs_fp16.onnx").existsAsFile()
                                        || shared.getChildFile ("models").getChildFile ("htdemucs_int8.onnx").existsAsFile();

        if (! localHasModel && sharedHasModel)
            return shared;

        return local;
    }

    juce::File ownModule()
    {
       #if JUCE_WINDOWS
        HMODULE h = nullptr;
        if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                                    | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                (LPCWSTR) &ownModule, &h) != 0)
        {
            wchar_t buf[MAX_PATH] = {};
            if (GetModuleFileNameW (h, buf, MAX_PATH) > 0)
                return juce::File (juce::String (buf));
        }
       #endif
        return {};
    }

    juce::MemoryBlock hexToBytes (const juce::String& hex)
    {
        juce::MemoryBlock out;
        const auto clean = hex.trim();
        if (clean.length() % 2 != 0) return out;
        out.setSize ((size_t) clean.length() / 2);
        for (size_t i = 0; i < out.getSize(); ++i)
            out[i] = (char) (juce::CharacterFunctions::getHexDigitValue (clean[(int) i * 2]) * 16
                             + juce::CharacterFunctions::getHexDigitValue (clean[(int) i * 2 + 1]));
        return out;
    }

    bool readAll (const juce::String& url, juce::MemoryBlock& dest, int maxBytes = 1 << 20)
    {
        juce::URL u (url);
        auto stream = u.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                               .withConnectionTimeoutMs (15000)
                                               .withNumRedirectsToFollow (4));
        if (stream == nullptr) return false;

        dest.reset();
        char buf[8192];
        for (;;)
        {
            const int n = stream->read (buf, (int) sizeof (buf));
            if (n <= 0) break;
            dest.append (buf, (size_t) n);
            if ((int) dest.getSize() > maxBytes) return false;
        }
        return dest.getSize() > 0;
    }

    juce::String sha256Of (const juce::File& f)
    {
        juce::FileInputStream in (f);
        if (! in.openedOk()) return {};
        juce::SHA256 hash (in);
        return hash.toHexString().toLowerCase();
    }

    // One download, used for both the setup program and the model.
    juce::String fetchFile (const juce::String& url, const juce::File& part,
                            juce::int64 expectSize, const juce::String& expectSha,
                            const std::function<void (double)>& progress)
    {
        part.deleteFile();
        part.getParentDirectory().createDirectory();

        {
            juce::URL u (url);
            auto stream = u.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                   .withConnectionTimeoutMs (20000)
                                                   .withNumRedirectsToFollow (4));
            if (stream == nullptr) return "network";

            juce::FileOutputStream os (part);
            if (! os.openedOk()) return "disk";

            char buf[65536];
            juce::int64 written = 0;
            for (;;)
            {
                const int n = stream->read (buf, (int) sizeof (buf));
                if (n <= 0) break;
                os.write (buf, (size_t) n);
                written += n;
                if (progress && expectSize > 0)
                    progress (juce::jlimit (0.0, 1.0, (double) written / (double) expectSize));
            }
            os.flush();
        }

        if (expectSize > 0 && part.getSize() != expectSize)
        {
            part.deleteFile();
            return "size";
        }

        if (expectSha.isNotEmpty())
        {
            if (sha256Of (part) != expectSha.toLowerCase())
            {
                part.deleteFile();
                return "hash";
            }
        }

        return {};
    }

   #if JUCE_WINDOWS
    void copyWide (WCHAR* dest, size_t cap, const juce::String& text)
    {
        const auto* src = text.toWideCharPointer();
        size_t i = 0;
        for (; i + 1 < cap && src[i] != 0; ++i)
            dest[i] = src[i];
        dest[i] = 0;
    }

    // The balloon is tied to a tray icon, and a tray icon has to belong to a
    // window. This one is a message-only window of the host process: it shows the
    // notification and takes itself down when the balloon has had its time.
    LRESULT CALLBACK balloonProc (HWND h, UINT msg, WPARAM w, LPARAM l)
    {
        if (msg == WM_TIMER)
        {
            KillTimer (h, 1);
            NOTIFYICONDATAW nid {};
            nid.cbSize = sizeof (nid);
            nid.hWnd = h;
            nid.uID = 1;
            Shell_NotifyIconW (NIM_DELETE, &nid);
            return 0;
        }
        return DefWindowProcW (h, msg, w, l);
    }

    HWND balloonWindow()
    {
        static HWND hwnd = nullptr;
        if (hwnd != nullptr)
            return hwnd;

        static bool registered = false;
        if (! registered)
        {
            WNDCLASSEXW wc {};
            wc.cbSize = sizeof (wc);
            wc.lpfnWndProc = balloonProc;
            wc.hInstance = GetModuleHandleW (nullptr);
            wc.lpszClassName = L"BimboStemBalloon";
            if (RegisterClassExW (&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS)
                registered = true;
        }

        if (! registered)
            return nullptr;

        hwnd = CreateWindowExW (0, L"BimboStemBalloon", L"Bimbo Stem", 0, 0, 0, 0, 0,
                                HWND_MESSAGE, nullptr, GetModuleHandleW (nullptr), nullptr);
        return hwnd;
    }
   #endif
}

juce::File Updater::dataDir()      { return appDir(); }
juce::File Updater::stagingDir()   { return appDir().getChildFile ("updates"); }
juce::File Updater::modelsDir()
{
    // A test can point the models somewhere else, the same way it can point the
    // manifest somewhere else. It changes where the files are read from, not what
    // is trusted: the model still has to be the one the installer shipped.
    if (auto* override = std::getenv ("FRTS_MODELS_DIR"))
        return juce::File (juce::String (override));

    return appDir().getChildFile ("models");
}
juce::File Updater::pendingModel() { return modelsDir().getChildFile ("pending").getChildFile ("htdemucs_int8.onnx"); }
juce::File Updater::moduleFile()   { return ownModule(); }
juce::File Updater::updaterExe()   { return appDir().getChildFile ("bin").getChildFile ("BimboStemUpdater.exe"); }

juce::String Updater::installedVersion() { return JUCE_STRINGIFY (FRTS_VERSION); }

juce::File Updater::standaloneExe()
{
    return appDir().getChildFile ("Bimbo Stem.exe");
}

juce::String Updater::fileVersion (const juce::File& f)
{
   #if JUCE_WINDOWS
    if (! f.existsAsFile())
        return {};

    const auto full = f.getFullPathName();
    const auto* path = full.toWideCharPointer();
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW (path, &ignored);
    if (size == 0)
        return {};

    std::vector<char> buf ((size_t) size);
    if (! GetFileVersionInfoW (path, 0, size, buf.data()))
        return {};

    VS_FIXEDFILEINFO* info = nullptr;
    UINT len = 0;
    if (! VerQueryValueW (buf.data(), L"\\", (LPVOID*) &info, &len) || info == nullptr || len == 0)
        return {};

    const int a = (int) (info->dwFileVersionMS >> 16);
    const int b = (int) (info->dwFileVersionMS & 0xffff);
    const int c = (int) (info->dwFileVersionLS >> 16);
    const int d = (int) (info->dwFileVersionLS & 0xffff);

    juce::String v = juce::String (a) + "." + juce::String (b);
    if (c > 0 || d > 0) v << "." << c;
    if (d > 0)             v << "." << d;
    return v;
   #else
    juce::ignoreUnused (f);
    return {};
   #endif
}

void Updater::notify (const juce::String& title, const juce::String& body)
{
   #if JUCE_WINDOWS
    auto hwnd = balloonWindow();
    if (hwnd == nullptr)
        return;

    NOTIFYICONDATAW nid {};
    nid.cbSize = sizeof (nid);
    nid.hWnd = hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_INFO | NIF_ICON | NIF_MESSAGE;
    nid.uCallbackMessage = WM_APP + 1;
    nid.hIcon = LoadIconW (nullptr, (LPCWSTR) IDI_APPLICATION);
    nid.dwInfoFlags = NIIF_INFO;
    copyWide (nid.szInfoTitle, sizeof (nid.szInfoTitle) / sizeof (WCHAR), title);
    copyWide (nid.szInfo, sizeof (nid.szInfo) / sizeof (WCHAR), body);

    if (Shell_NotifyIconW (NIM_ADD, &nid))
        SetTimer (hwnd, 1, 12000, nullptr);     // the balloon goes, and the icon with it
   #else
    juce::ignoreUnused (title, body);
   #endif
}

juce::String Updater::fetch (Manifest& out)
{
    // The address can be pointed somewhere else by the environment, which is how
    // the update round trip is tested against a local server. A manifest from
    // anywhere still has to carry a signature made with our key, so this cannot
    // make the plugin install something we did not sign.
    juce::String url (manifestUrl);
    if (auto* overrideUrl = std::getenv ("FRTS_MANIFEST_URL"))
        if (*overrideUrl != 0)
            url = juce::String::fromUTF8 (overrideUrl);

    juce::MemoryBlock raw;
    if (! readAll (url, raw))
        return "network";

    const auto doc = juce::JSON::parse (juce::String::fromUTF8 ((const char*) raw.getData(), (int) raw.getSize()));
    if (! doc.isObject())
        return "manifest";

    const auto payloadB64 = doc.getProperty ("payload", {}).toString();
    const auto sigHex     = doc.getProperty ("sig", {}).toString();

    juce::MemoryOutputStream decoded;
    if (! juce::Base64::convertFromBase64 (decoded, payloadB64))
        return "manifest";

    const auto sig = hexToBytes (sigHex);
    const auto pub = hexToBytes (publicKeyHex);

    if (sig.getSize() != 64 || pub.getSize() != 32)
        return "key";

    if (ed25519_verify ((const unsigned char*) sig.getData(),
                        (const unsigned char*) decoded.getData(),
                        decoded.getDataSize(),
                        (const unsigned char*) pub.getData()) != 1)
        return "signature";

    const auto body = juce::JSON::parse (juce::String::fromUTF8 ((const char*) decoded.getData(),
                                                                 (int) decoded.getDataSize()));
    if (! body.isObject())
        return "manifest";

    out.version     = body.getProperty ("version", {}).toString();
    out.setupUrl    = body.getProperty ("setup_url", {}).toString();
    out.setupSha256 = body.getProperty ("setup_sha256", {}).toString();
    out.setupSize   = (juce::int64) body.getProperty ("setup_size", 0);
    out.modelUrl    = body.getProperty ("model_url", {}).toString();
    out.modelSha256 = body.getProperty ("model_sha256", {}).toString();
    out.modelSize   = (juce::int64) body.getProperty ("model_size", 0);
    out.notes       = body.getProperty ("notes", {}).toString();

    if (out.version.isEmpty() || out.setupUrl.isEmpty())
        return "manifest";

    return {};
}

juce::String Updater::downloadSetup (const Manifest& m,
                                     const std::function<void (double)>& progress,
                                     juce::File& landed)
{
    if (m.setupUrl.isEmpty())
        return "manifest";

    auto part = stagingDir().getChildFile ("setup.part");
    const auto err = fetchFile (m.setupUrl, part, m.setupSize, m.setupSha256, progress);
    if (err.isNotEmpty())
        return err;

    landed = stagingDir().getChildFile ("FRTS-Stem-Setup-" + m.version + ".exe");
    landed.deleteFile();
    if (! part.moveFileTo (landed))
        return "disk";

    return {};
}

juce::String Updater::stageModel (const Manifest& m, const std::function<void (double)>& progress)
{
    if (m.modelUrl.isEmpty() || m.modelSha256.isEmpty())
        return "manifest";

    auto part = modelsDir().getChildFile ("pending").getChildFile ("model.part");
    const auto err = fetchFile (m.modelUrl, part, m.modelSize, m.modelSha256, progress);
    if (err.isNotEmpty())
        return err;

    auto landed = pendingModel();
    landed.deleteFile();
    if (! part.moveFileTo (landed))
        return "disk";

    return {};
}

void Updater::applyPendingModel()
{
    auto pending = pendingModel();
    if (! pending.existsAsFile())
        return;

    auto live = modelsDir().getChildFile ("htdemucs_fp16.onnx");
    live.deleteFile();

    if (! pending.moveFileTo (live))
        return;   // stays pending; the next separation tries again
}

#if JUCE_WINDOWS
juce::String Updater::launchInstaller (const juce::File& setup)
{
    if (! setup.existsAsFile())
        return "setup";

    const auto exe = updaterExe();
    if (! exe.existsAsFile())
        return "updater";

    juce::String bundle;
    {
        auto m = ownModule();                       // .../Bimbo Stem.vst3/Contents/x86_64-win/Bimbo Stem.vst3
        if (m.existsAsFile())
            bundle = m.getParentDirectory().getParentDirectory().getParentDirectory().getFullPathName();
    }

    const juce::String params = "--pid " + juce::String ((int) GetCurrentProcessId())
                                + " --setup \"" + setup.getFullPathName() + "\""
                                + (bundle.isNotEmpty() ? " --bundle \"" + bundle + "\"" : juce::String());

    // the strings have to outlive the call, so they are kept in locals
    const auto exePath = exe.getFullPathName();
    const auto paramz  = params;

    SHELLEXECUTEINFOW sei {};
    sei.cbSize       = sizeof (sei);
    sei.fMask        = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    sei.lpVerb       = L"open";   // the plugin lives in the user profile now: no elevation
    sei.lpFile       = exePath.toWideCharPointer();
    sei.lpParameters = paramz.toWideCharPointer();
    sei.nShow        = SW_SHOWNORMAL;

    if (! ShellExecuteExW (&sei))
        return "launch";       // the helper could not be started

    if (sei.hProcess != nullptr)
        CloseHandle (sei.hProcess);

    return {};
}
#else
juce::String Updater::launchInstaller (const juce::File&) { return "windows"; }
#endif

void Updater::settleOnStart()
{
    // a leftover staging folder from an interrupted download is harmless, but a
    // half written part file is not: drop those at every start
    auto dir = stagingDir();
    if (dir.isDirectory())
        for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.part"))
            f.deleteFile();
}

void Updater::cleanupStaging()
{
    auto dir = stagingDir();
    if (! dir.isDirectory())
        return;

    const auto cutoff = juce::Time::getCurrentTime() - juce::RelativeTime::days (14);

    for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.exe"))
        if (f.getLastModificationTime() < cutoff)
            f.deleteFile();
}
}
