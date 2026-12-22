// A way to exercise the update path without a host.
//
// Creating a VST3 component needs a host context, so the CI harness cannot build
// one on its own. This entry point runs the same code the plugin runs when it
// checks for an update: fetch the manifest, verify its signature, download the
// setup, check its hash, and hand it to the helper. The harness calls it through
// GetProcAddress and then reads the helper's log, which proves the whole path
// including the silent install.
//
// It is only reached when a test asks for it by name; nothing in the plugin calls
// it.

#include <juce_core/juce_core.h>
#include "Updater.h"

namespace
{
    void note (const juce::String& line)
    {
        const auto dir = frts::Updater::stagingDir();
        dir.createDirectory();
        const auto file = dir.getChildFile ("selftest.log");
        file.appendText (line + "\n");
    }
}

// The export is forced explicitly: a link that uses a .def file would otherwise
// drop it, and the round trip would fail on a missing name instead of on the
// update itself.
#if defined (_WIN32)
 #pragma comment (linker, "/EXPORT:FRTSSelfTestUpdate")
#endif

extern "C" __declspec(dllexport) int FRTSSelfTestUpdate()
{
    // 0 the helper was started, 1 the manifest could not be fetched or verified,
    // 2 the manifest is not newer than this build, 3 the download failed,
    // 4 the helper could not be started
    frts::Updater::Manifest m;
    auto err = frts::Updater::fetch (m);

    if (err.isNotEmpty())
    {
        note ("fetch failed: " + err);
        return 1;
    }

    note ("manifest " + m.version + ", this build " + frts::Updater::installedVersion());

    if (m.version == frts::Updater::installedVersion())
        return 2;

    juce::File landed;
    err = frts::Updater::downloadSetup (m, nullptr, landed);

    if (err.isNotEmpty())
    {
        note ("download failed: " + err);
        return 3;
    }

    note ("downloaded and verified " + landed.getFullPathName());

    err = frts::Updater::launchInstaller (landed);

    if (err.isNotEmpty())
    {
        note ("launch failed: " + err);
        return 4;
    }

    note ("helper started for " + m.version);
    return 0;
}
