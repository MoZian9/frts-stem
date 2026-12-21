#pragma once
#include <juce_core/juce_core.h>

namespace frts::ort
{
// Loads onnxruntime.dll from the plugin's own folder and hands its API table to
// the ONNX C++ wrapper.
//
// The module must not import the runtime: a host loads a VST3 by full path, and
// Windows does not search the module's own folder for its dependencies unless the
// host happens to ask for that. Cubase's scanner does not, so an imported
// onnxruntime.dll makes the module fail to load and the plugin lands on the
// blocklist as "(Unknown)". Nothing here is touched at load time; the DLL is
// opened by full path on the first separation.
//
// Returns an empty string on success, or the reason it failed.
juce::String ensureLoaded();
}
