#pragma once
#include <vector>
#include <cstddef>

namespace frts
{
struct Analysis
{
    double bpm = 0.0;
    float  tempoConfidence = 0.0f;   // 0..1
    int    keyIndex = 0;             // 0 = C .. 11 = B
    bool   minor = false;
    float  keyConfidence = 0.0f;     // 0..1
    float  tuningCents = 0.0f;
    bool   valid = false;
};

// mono must hold numSamples of mono audio in -1..1
Analysis analyse (const float* mono, std::size_t numSamples, double sampleRate);

const char* keyName (int keyIndex, bool minor); // "C", "F#", ...
}
