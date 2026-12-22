#pragma once
#include <juce_core/juce_core.h>
#include <functional>

namespace frts
{
// Update handling.
//
// The plugin lives in C:\Program Files\Common Files\VST3, which a DAW running as
// the user cannot write to, so nothing here swaps the module in place. The update
// is the setup program: it is downloaded, checked against the signed manifest,
// and then handed to a small helper that waits for the host to close and runs the
// installer silently. Activation is the next time the host starts.
class Updater
{
public:
    struct Manifest
    {
        juce::String version;
        juce::String setupUrl, setupSha256;
        juce::int64  setupSize = 0;
        juce::String modelUrl, modelSha256;
        juce::int64  modelSize = 0;
        juce::String notes;
    };

    static constexpr const char* manifestUrl =
        "https://github.com/MoZian9/frts-stem/releases/latest/download/update.json";

    // 32 byte ed25519 public key, hex. The matching private key never leaves the release pipeline.
    static constexpr const char* publicKeyHex = "559e434c14dd4f443f669021e54cfaeb1b9bda7da93d2f9b4a83f3002a0042f9";

    static juce::File dataDir();       // %ProgramData%\FRTS Stem
    static juce::File stagingDir();    // ...\updates
    static juce::File modelsDir();     // ...\models
    static juce::File pendingModel();  // ...\models\pending\htdemucs_int8.onnx
    static juce::File moduleFile();    // the .vst3 this code is running from
    static juce::File updaterExe();    // ...\bin\BimboStemUpdater.exe

    // Empty on success, otherwise the reason.
    static juce::String fetch (Manifest& out);
    static juce::String downloadSetup (const Manifest& m,
                                       const std::function<void (double)>& progress,
                                       juce::File& landed);

    // Model updates are data: staged, then moved into place at the start of the
    // next separation, when no inference session is holding the file open.
    static juce::String stageModel (const Manifest& m, const std::function<void (double)>& progress);
    static void applyPendingModel();

    // Starts the helper, which asks for elevation, waits for this host process to
    // exit, keeps the current build aside, and runs the setup silently.
    static juce::String launchInstaller (const juce::File& setup);

    static void settleOnStart();
    static void cleanupStaging();
    static juce::String installedVersion();

    // The other half of the install: the app next to the plugin. The two are one
    // version; when they are not, the one that is running says so.
    static juce::File standaloneExe();
    static juce::String fileVersion (const juce::File& f);   // empty when the file has none

    // A Windows notification, raised from whichever half found the update.
    static void notify (const juce::String& title, const juce::String& body);
};
}
