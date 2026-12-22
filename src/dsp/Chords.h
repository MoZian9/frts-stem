// Chord detection for a melody: which chord, in what order, and where.
//
// No model and no network: a chroma profile from the audio, twenty-four chord
// templates, and a Viterbi pass so a chord holds until the music actually moves.
// The beat grid comes from the tempo the analyser already found, so this does not
// carry a second beat tracker.
//
// JUCE-free so the harness compiles it on its own and scores it.

#pragma once

#include <vector>

namespace frts
{

struct ChordSegment
{
    int root = 0;          // 0 = C, 1 = C#, ...
    bool minor = false;
    int seventh = 0;       // 0 none, 1 dominant, 2 minor seventh, 3 major seventh
    double start = 0.0;    // seconds
    double end = 0.0;
};

// `channels` is planar. Returns the chords in order, with their spans. An empty
// result means nothing harmonic was found, not that the audio was silent.
// Every stage can be switched off so a change can be measured on its own rather
// than judged as a bundle.
struct ChordOptions
{
    bool sevenths = true;
    bool bass = true;
    bool tuning = true;
    bool median = true;
    // when the key is known the decode can be held to its chords; -1 means unknown
    // and the whole template set is in play
    int keyRoot = -1;
    bool keyMinor = false;
};

std::vector<ChordSegment> detectChords (const std::vector<std::vector<float>>& channels,
                                        double sampleRate,
                                        double bpm,
                                        ChordOptions options = {});

const char* chordRootName (int root);   // "C", "F#", ...
}

