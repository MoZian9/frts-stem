#include "../src/dsp/TempoKey.h"
#include <vector>
#include <cmath>
#include <cstdio>
#include <random>

static std::vector<float> clickTrack (double bpm, double seconds, double sr, double rootHz, bool minor)
{
    const int n = (int) (seconds * sr);
    std::vector<float> x ((size_t) n, 0.0f);
    const double beat = 60.0 / bpm;
    std::mt19937 rng (7);
    std::uniform_real_distribution<float> noise (-1.0f, 1.0f);

    // chords of the scale on every beat: root, third, fifth
    const double third = minor ? 3.0 : 4.0;
    const double chord[3] = { rootHz, rootHz * std::pow (2.0, third / 12.0), rootHz * std::pow (2.0, 7.0 / 12.0) };

    for (int b = 0; b * beat < seconds; ++b)
    {
        const int start = (int) (b * beat * sr);
        const int len = (int) (0.25 * sr);
        for (int i = 0; i < len && start + i < n; ++i)
        {
            const double t = i / sr;
            const double env = std::exp (-t * 8.0);
            double v = 0.0;
            for (int c = 0; c < 3; ++c)
                v += 0.25 * env * std::sin (2.0 * M_PI * chord[c] * t)
                   + 0.08 * env * std::sin (4.0 * M_PI * chord[c] * t);
            x[(size_t) (start + i)] += (float) v;
        }
        // kick-ish transient on the beat
        for (int i = 0; i < 2000 && start + i < n; ++i)
            x[(size_t) (start + i)] += 0.3f * std::exp (-i / 300.0f) * noise (rng);
    }
    return x;
}

int main()
{
    const double sr = 44100.0;
    struct Case { double bpm; double rootHz; bool minor; const char* name; const char* key; };
    const Case cases[] = {
        { 142.0, 185.00, true,  "F#3 minor @142", "F#" },
        {  90.0, 261.63, false, "C4 major @90",  "C" },
        { 120.0, 220.00, true,  "A3 minor @120", "A" },
        {  75.0, 293.66, false, "D4 major @75",  "D" },
    };

    int fails = 0;
    for (auto& c : cases)
    {
        auto x = clickTrack (c.bpm, 8.0, sr, c.rootHz, c.minor);
        auto a = frts::analyse (x.data(), x.size(), sr);
        const char* expected = c.name;
        const bool tempoOk = std::abs (a.bpm - c.bpm) < 2.0
                          || std::abs (a.bpm * 2.0 - c.bpm) < 2.0
                          || std::abs (a.bpm / 2.0 - c.bpm) < 2.0;
        const bool keyOk = std::string (frts::keyName (a.keyIndex, a.minor)) == std::string (c.key)
                           && a.minor == c.minor;
        if (! tempoOk || ! keyOk) ++fails;
        std::printf ("%s -> bpm %.1f (conf %.2f)  key %s%s (conf %.2f)  %s%s\n",
                     expected, a.bpm, a.tempoConfidence, frts::keyName (a.keyIndex, a.minor),
                     a.minor ? " min" : " maj", a.keyConfidence,
                     tempoOk ? "TEMPO-OK" : "TEMPO-FAIL", keyOk ? " KEY-OK" : " KEY-FAIL");
    }
    std::printf ("%s\n", fails == 0 ? "ALL PASS" : "FAILURES");
    return fails == 0 ? 0 : 1;
}
