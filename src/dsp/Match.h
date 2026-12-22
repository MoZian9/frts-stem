// How well one file sits on another, and how far it has to move to sit better.
//
// This is not a key comparison. Two files can be in different keys and fit, and
// two files can share a tonic and fight. What is measured is pitch content: the
// chroma of one against the chroma of the other after the shift, so the answer is
// about the notes that are actually sounding.
//
// JUCE-free, so the harness can score it.

#pragma once

#include <vector>

namespace frts
{

// 0..100. 100 means the two files carry the same pitch content after the shift.
double fitScore (const std::vector<std::vector<float>>& a, double rateA,
                 const std::vector<std::vector<float>>& b, double rateB,
                 int semitones);

// The shift in [-6, +6] that makes the two sit together best, and the score there.
// The value is the interval between the two files as they stand: the interval to
// apply to `b` is its negative, which is what the window shows.
struct FitBest
{
    int semitones = 0;
    double fit = 0.0;
};

FitBest bestFit (const std::vector<std::vector<float>>& a, double rateA,
                 const std::vector<std::vector<float>>& b, double rateB);
}

