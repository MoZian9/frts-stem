// Pitch and time change for a melody, done offline on the whole buffer.
//
// Two things are deliberately separate here: transposing (pitch moves, length
// stays) and tempo (length moves, pitch stays). A resampler would do the first
// and ruin the second, so both go through the same phase-vocoder style stretcher
// with its own transpose control.
//
// JUCE-free on purpose: the measurement harness compiles this file on its own and
// scores the output, so what is measured is the code that ships.

#pragma once

#include <vector>

namespace frts
{

struct TransposeSettings
{
    float semitones = 0.0f;   // +12 is an octave up
    double speed = 1.0;       // 1.0 keeps the tempo; 1.25 plays a quarter faster
};

// `in` is planar. The result is planar with the same channel count, and its length
// is the input length divided by `speed`, give or take a sample.
std::vector<std::vector<float>> transposeMelody (const std::vector<std::vector<float>>& in,
                                                 double sampleRate,
                                                 TransposeSettings settings);

// Shortest way round from one tonic to another, in semitones, in [-6, +6].
// Transposing moves the tonic; it does not turn a minor melody into a major one,
// which is why only the tonic pitch class is used here.
int semitonesBetween (int fromRoot, int toRoot);

} // namespace frts
