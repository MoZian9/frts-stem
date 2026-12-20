#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <functional>

namespace frts
{
// Thin wrapper over the vendored demucs-onnx library: takes the loaded mix,
// returns four stems at the mix's sample rate.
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
