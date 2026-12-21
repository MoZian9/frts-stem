#pragma once
#include <juce_core/juce_core.h>
#include <functional>

namespace frts
{
// Update handling: check a signed manifest, stage the download, verify it, and
// swap only when the host is closed. The model is data and never waits for a restart.
class Updater
{
public:
    struct Manifest
    {
        juce::String version;
        juce::String binaryUrl, binarySha256;
        juce::int64  binarySize = 0;
        juce::String modelUrl, modelSha256;
        juce::int64  modelSize = 0;
        juce::String notes;
    };

    static constexpr const char* manifestUrl =
        "https://raw.githubusercontent.com/MoZian9/frts-stem-releases/main/update.json";

    // 32 byte ed25519 public key, hex. The matching private key never leaves the release pipeline.
    static constexpr const char* publicKeyHex = "559e434c14dd4f443f669021e54cfaeb1b9bda7da93d2f9b4a83f3002a0042f9";

    static juce::File dataDir();       // %ProgramData%\FRTS Stem
    static juce::File stagingDir();    // ...\updates
    static juce::File moduleFile();    // the .vst3 this code is running from
    static juce::File backupFile();    // the previous .vst3, kept for revert
    static juce::File pendingMarker(); // written when a swap happens, cleared once the plugin loads

    // Empty on success, otherwise the reason.
    static juce::String fetch (Manifest& out);
    static juce::String download (const Manifest& m, bool model,
                                  const std::function<void (double)>& progress,
                                  juce::File& landed);

    // Called at editor construction: finishes an interrupted update and reverts a bad one.
    static void settleOnStart();

    // Applies a staged binary by renaming the old one aside and copying the new one in.
    // Windows allows replacing a loaded module this way; the running host keeps the old code
    // until the plugin is unloaded, so activation is on the next host start.
    static juce::String stageBinaryForNextStart (const juce::File& staged, const Manifest& m);

    static juce::String installedVersion();
};
}
