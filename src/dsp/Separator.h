#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <functional>

namespace frts
{
// Thin wrapper over the vendored demucs-onnx library: takes the loaded mix,
// returns four stems at the mix's sample rate.
//
// The model decides the order of its sources and its sidecar says what they are
// (htdemucs emits drums, bass, other, vocals). Every index this class hands back
// is in the plugin's own order: vocals, drums, bass, other. The mapping happens
// inside run(), from the names, so a different graph with a different order
// still lands in the right row.
class StemSeparator
{
public:
    static constexpr int numStems = 4;

    static const char* stemName (int i);          // "vocals", "drums", "bass", "other"
    static const char* stemNameAr (int i);        // Arabic label, UTF-8

    // modelPath points at the .onnx graph; its .json sidecar must sit next to it.
    // Returns an empty string on success, or the reason it failed.
    static juce::String run (const juce::AudioBuffer<float>& mix,
                             double sampleRate,
                             const juce::File& modelPath,
                             const std::function<void (float)>& progress,
                             const std::atomic<bool>& cancel,
                             std::array<juce::AudioBuffer<float>, numStems>& out);
};
}
