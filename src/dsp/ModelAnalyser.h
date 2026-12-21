#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "TempoKey.h"

namespace frts
{
// Tempo, beats and key from the bundled models, run on the ONNX Runtime the
// plugin already loads for the separator:
//   logmel.onnx          Beat This!'s front end, 22050 Hz mono in, mel frames out
//   beat_this_small0.onnx  beat and downbeat logits, 50 frames per second
//   skey.onnx            S-KEY, 22050 Hz mono in, 24 key probabilities out
//
// Returns false when a model is missing or the runtime cannot be opened, so the
// caller can fall back to the built-in estimator instead of showing nothing.
bool analyseWithModels (const juce::AudioBuffer<float>& mix, double sampleRate,
                        const juce::File& modelsDir, Analysis& out);
}
