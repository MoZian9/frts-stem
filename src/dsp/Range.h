// Where a singer actually sits, and how far a melody has to move to sit there.
//
// The two ends are the anchor: the lowest note sung on the track and the highest,
// guarded so one mis-tracked frame cannot set either. The melody is placed inside
// that span with room at both ends, so the singer does not have to push up or
// change their voice to reach it.

#pragma once
#include <array>
#include <vector>

namespace frts
{
struct RangeInfo
{
    bool valid = false;          // false when the file gave nothing worth reading
    float lowMidi = 0.0f;        // the guarded lowest note
    float highMidi = 0.0f;       // the guarded highest note
    int   voicedFrames = 0;
    int   totalFrames = 0;
    double meanConfidence = 0.0; // 0..1, the tracker's own certainty
    float tessituraLow = 0.0f;   // where the notes it spends its time on sit
    float tessituraHigh = 0.0f;
    std::array<float, 128> hist {};  // weight per midi note, for drawing
};

// A monophonic pitch track over the whole file, then the ends of it.
RangeInfo measureRange (const std::vector<std::vector<float>>& in, double rate);

// True when the file cannot be read for a range: too few voiced frames or too
// little confidence, which is what a spoken, whispered or heavily processed take
// looks like.
bool rangeIsUnreadable (const RangeInfo&);

struct ShiftFit
{
    bool  fits = false;   // does any shift put the melody inside the vocal's span
    int   best = 0;       // the shift the two rules agree on
    int   lowest = 0;     // the lowest shift that still fits
    int   highest = 0;    // the highest shift that still fits
    int   centreShift = 0;   // what the tessitura rule asks for on its own
    int   ceilingShift = 0;  // what the ceiling rule allows at most
    bool  ceilingWon = false;  // the two disagreed and the ceiling ruled
    float vocalLow = 0.0f, vocalHigh = 0.0f;    // the span the melody has to land in
    float melodyLow = 0.0f, melodyHigh = 0.0f;  // the melody as it stands
    float tessituraLow = 0.0f, tessituraHigh = 0.0f;  // after the chosen shift
};

// margin is the room kept at each end of the vocal's span, in semitones.
ShiftFit fitMelodyToVocal (const RangeInfo& vocal, const RangeInfo& melody, float margin = 2.0f);
}
