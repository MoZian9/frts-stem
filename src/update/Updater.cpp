#include "Updater.h"
#include "ed25519.h"
#include <juce_cryptography/juce_cryptography.h>
#include <memory>

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace frts
{
namespace
{
    juce::File appDir()
    {
        return juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory)
                 .getChildFile ("FRTS Stem");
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
}

juce::File Updater::dataDir()    { return appDir(); }
juce::File Updater::stagingDir() { return appDir().getChildFile ("updates"); }
juce::File Updater::moduleFile() { return ownModule(); }
juce::File Updater::backupFile() { return ownModule().getSiblingFile (ownModule().getFileName() + ".previous"); }
juce::File Updater::pendingMarker() { return appDir().getChildFile ("update-pending"); }

juce::String Updater::installedVersion() { return JUCE_STRINGIFY (FRTS_VERSION); }

juce::String Updater::fetch (Manifest& out)
{
    juce::MemoryBlock raw;
    if (! readAll (manifestUrl, raw))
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
    out.binaryUrl   = body.getProperty ("binary_url", {}).toString();
    out.binarySha256 = body.getProperty ("binary_sha256", {}).toString();
    out.binarySize  = (juce::int64) body.getProperty ("binary_size", 0);
    out.modelUrl    = body.getProperty ("model_url", {}).toString();
    out.modelSha256 = body.getProperty ("model_sha256", {}).toString();
    out.modelSize   = (juce::int64) body.getProperty ("model_size", 0);
    out.notes       = body.getProperty ("notes", {}).toString();

    if (out.version.isEmpty() || out.binaryUrl.isEmpty())
        return "manifest";

    return {};
}

juce::String Updater::download (const Manifest& m, bool model,
                                const std::function<void (double)>& progress,
                                juce::File& landed)
{
    const auto url  = model ? m.modelUrl  : m.binaryUrl;
    const auto sha  = model ? m.modelSha256 : m.binarySha256;
    const auto size = model ? m.modelSize : m.binarySize;

    if (url.isEmpty()) return "nothing";

    auto dir = model ? appDir().getChildFile ("models") : stagingDir();
    dir.createDirectory();

    auto part = dir.getChildFile (model ? "model.part" : "binary.part");
    part.deleteFile();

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
            if (progress && size > 0)
                progress (juce::jlimit (0.0, 1.0, (double) written / (double) size));
        }
        os.flush();
    }

    if (size > 0 && part.getSize() != size)
    {
        part.deleteFile();
        return "size";
    }

    if (sha.isNotEmpty())
    {
        juce::FileInputStream in (part);
        if (! in.openedOk()) return "disk";
        juce::SHA256 hash (in);
        const auto got = hash.toHexString().toLowerCase();
        if (got != sha.toLowerCase())
        {
            part.deleteFile();
            return "hash";
        }
    }

    landed = model ? appDir().getChildFile ("models").getChildFile ("htdemucs_int8.onnx") : stagingDir().getChildFile ("FRTS Stem.vst3");
    landed.deleteFile();
    if (! part.moveFileTo (landed)) return "disk";

    return {};
}

juce::String Updater::stageBinaryForNextStart (const juce::File& staged, const Manifest&)
{
    auto live = moduleFile();
    if (live == juce::File() || ! live.existsAsFile()) return "module";
    if (! staged.existsAsFile()) return "staged";

    auto bak = backupFile();
    bak.deleteFile();

    // Windows keeps the loaded image; renaming it is allowed, deleting it is not
    if (! live.moveFileTo (bak)) return "backup";
    if (! staged.copyFileTo (live))
    {
        bak.moveFileTo (live);
        return "swap";
    }

    pendingMarker().replaceWithText (installedVersion());
    return {};
}

void Updater::settleOnStart()
{
    auto marker = pendingMarker();
    if (! marker.existsAsFile()) return;

    // A swap happened last time. If this build started, it is good: drop the backup.
    auto bak = backupFile();
    if (bak.existsAsFile()) bak.deleteFile();
    marker.deleteFile();
}
}
