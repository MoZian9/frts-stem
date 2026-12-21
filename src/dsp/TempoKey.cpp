#include "TempoKey.h"
#include <cmath>
#include <algorithm>
#include <complex>
#include <vector>

namespace frts
{
namespace
{
    constexpr double kPi = 3.14159265358979323846;

    // ---------------------------------------------------------------- FFT
    void fft (std::vector<std::complex<float>>& a)
    {
        const std::size_t n = a.size();
        for (std::size_t i = 1, j = 0; i < n; ++i)
        {
            std::size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (std::size_t len = 2; len <= n; len <<= 1)
        {
            const float ang = (float) (-2.0 * kPi / (double) len);
            const std::complex<float> wl (std::cos (ang), std::sin (ang));
            for (std::size_t i = 0; i < n; i += len)
            {
                std::complex<float> w (1.0f, 0.0f);
                for (std::size_t k = 0; k < len / 2; ++k)
                {
                    auto u = a[i + k];
                    auto v = a[i + k + len / 2] * w;
                    a[i + k] = u + v;
                    a[i + k + len / 2] = u - v;
                    w *= wl;
                }
            }
        }
    }

    // --------------------------------------------------- onset envelope
    // Spectral flux: how much the log spectrum grew since the last frame. This
    // reacts to any new note, drum or chord, where a plain energy difference
    // mostly reacts to the loudest thing in the mix.
    struct Envelope { std::vector<float> env; double hopRate = 0.0; };

    Envelope onsetEnvelope (const float* x, std::size_t n, double sr)
    {
        Envelope r;
        const int frame = 2048, hop = 512;
        if (n < (std::size_t) frame || sr <= 0.0) return r;

        std::vector<float> win ((std::size_t) frame);
        for (int i = 0; i < frame; ++i)
            win[(std::size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * i / (frame - 1)));

        const int kLo = std::max (1, (int) std::floor (30.0 * (double) frame / sr));
        const int kHi = std::min (frame / 2 - 1, (int) std::ceil (16000.0 * (double) frame / sr));
        if (kHi <= kLo) return r;

        std::vector<std::complex<float>> buf ((std::size_t) frame);
        std::vector<float> prev ((std::size_t) frame / 2, 0.0f), cur ((std::size_t) frame / 2, 0.0f);
        std::vector<float> flux;
        bool first = true;

        for (std::size_t pos = 0; pos + (std::size_t) frame <= n; pos += (std::size_t) hop)
        {
            for (int i = 0; i < frame; ++i)
                buf[(std::size_t) i] = std::complex<float> (x[pos + (std::size_t) i] * win[(std::size_t) i], 0.0f);
            fft (buf);

            float s = 0.0f;
            for (int k = kLo; k <= kHi; ++k)
            {
                const float m = std::log1p (1000.0f * std::abs (buf[(std::size_t) k]));
                cur[(std::size_t) k] = m;
                if (! first) s += std::max (0.0f, m - prev[(std::size_t) k]);
            }
            std::swap (cur, prev);
            if (! first) flux.push_back (s);
            first = false;
        }

        if (flux.empty()) return r;

        double mean = 0.0;
        for (auto v : flux) mean += (double) v;
        mean /= (double) flux.size();

        float mx = 0.0f;
        for (auto& v : flux) { v = (float) std::max (0.0, (double) v - mean); mx = std::max (mx, v); }
        if (mx > 0.0f) for (auto& v : flux) v /= mx;

        r.env = std::move (flux);
        r.hopRate = sr / (double) hop;
        return r;
    }

    double acAt (const std::vector<double>& ac, double lag)
    {
        if (lag < 1.0 || lag >= (double) ac.size() - 1.0) return 0.0;
        const int i = (int) lag;
        const double f = lag - (double) i;
        return ac[(std::size_t) i] * (1.0 - f) + ac[(std::size_t) i + 1] * f;
    }

    double beatCoverage (const std::vector<float>& env, double hopRate, double bpm,
                         const std::vector<int>& onsets);

    double beatCoverage (const std::vector<float>& env, double hopRate, double bpm,
                         const std::vector<int>& onsets);

    // Tempo: every real peak of the onset autocorrelation is a candidate, each
    // is tried at its own octave, its half and its double, and the winner is
    // the one whose beat grid actually explains the onsets. A single global
    // peak is not enough: a two-hit bar correlates just as well as the beat.
    double estimateTempo (const std::vector<float>& env, double hopRate, float& conf)
    {
        conf = 0.0f;
        const int N = (int) env.size();
        if (N < 64 || hopRate <= 0.0) return 0.0;

        std::vector<double> x ((std::size_t) N);
        double z = 0.0;
        for (int i = 0; i < N; ++i) { x[(std::size_t) i] = (double) env[(std::size_t) i]; z += x[(std::size_t) i] * x[(std::size_t) i]; }
        if (z <= 1e-12) return 0.0;

        const int minLag = std::max (2, (int) std::floor (hopRate * 60.0 / 220.0));
        const int maxLag = std::min (N / 2, (int) std::ceil (hopRate * 60.0 / 40.0));
        if (maxLag <= minLag + 2) return 0.0;

        std::vector<double> ac ((std::size_t) maxLag + 2, 0.0);
        for (int lag = minLag; lag <= maxLag + 1; ++lag)
        {
            double s = 0.0;
            for (int i = 0; i + lag < N; ++i) s += x[(std::size_t) i] * x[(std::size_t) i + lag];
            ac[(std::size_t) lag] = s / (double) (N - lag);
        }
        const double scale = z / (double) N;
        for (auto& v : ac) v /= scale;

        // peaks of the autocorrelation, strongest first
        struct Peak { double bpm, ac; };
        std::vector<Peak> peaks;
        for (int lag = minLag + 1; lag <= maxLag; ++lag)
        {
            const double v = ac[(std::size_t) lag];
            if (v <= 0.0 || v < ac[(std::size_t) lag - 1] || v < ac[(std::size_t) lag + 1]) continue;
            // parabolic refinement of the lag
            double fine = (double) lag;
            const double y0 = ac[(std::size_t) lag - 1], y1 = v, y2 = ac[(std::size_t) lag + 1];
            const double den = y0 - 2.0 * y1 + y2;
            if (std::abs (den) > 1e-12) fine += 0.5 * (y0 - y2) / den;
            if (fine < 1.0) continue;
            peaks.push_back ({ 60.0 * hopRate / fine, v });
        }
        if (peaks.empty()) return 0.0;

        std::sort (peaks.begin(), peaks.end(), [] (const Peak& a, const Peak& b) { return a.ac > b.ac; });
        if (peaks.size() > 12) peaks.resize (12);

        // onsets: local maxima standing clear of the floor
        std::vector<int> onsets;
        double mean = 0.0;
        for (auto v : env) mean += (double) v;
        mean /= (double) env.size();
        for (int i = 1; i + 1 < N; ++i)
            if (env[(std::size_t) i] > 0.25f && env[(std::size_t) i] >= env[(std::size_t) i - 1]
                && env[(std::size_t) i] >= env[(std::size_t) i + 1] && env[(std::size_t) i] > 2.0 * mean)
                onsets.push_back (i);
        if (onsets.size() < 8)
        {
            // nothing crisp enough to score against: report the strongest
            // periodicity rather than nothing, and say plainly that it is a guess
            conf = 0.15f;
            return peaks.front().bpm;
        }

        struct Cand { double bpm, score; };
        std::vector<Cand> cands;
        for (const auto& p : peaks)
            for (double mult : { 0.5, 1.0, 2.0 })
            {
                const double cand = p.bpm * mult;
                if (cand < 50.0 || cand > 200.0) continue;
                double sc = beatCoverage (env, hopRate, cand, onsets);
                if (sc <= 0.0) continue;
                sc *= std::exp (-0.5 * std::pow (std::log2 (cand / 118.0) / 0.6, 2.0));
                cands.push_back ({ cand, sc });
            }
        if (cands.empty()) return 0.0;

        std::sort (cands.begin(), cands.end(), [] (const Cand& a, const Cand& b) { return a.score > b.score; });

        double second = 0.0;
        for (const auto& c : cands)
            if (std::abs (std::log2 (c.bpm / cands.front().bpm)) > 0.05) { second = c.score; break; }

        const double bestScore = cands.front().score;
        const double margin = bestScore > 1e-9 ? std::min (1.0, std::max (0.0, (bestScore - second) / bestScore / 0.25)) : 0.0;
        conf = (float) std::min (1.0, std::max (0.0, 0.35 * std::min (1.0, bestScore) + 0.65 * margin));

        return cands.front().bpm;
    }

    // How well a candidate tempo's beat grid explains the detected onsets:
    // how many beats land on an onset (precision) and how many onsets get a
    // beat (recall), as an F measure. Precision alone always prefers half
    // tempo, recall alone always prefers double, so the truth is where both
    // are high.
    double beatCoverage (const std::vector<float>& env, double hopRate, double bpm,
                         const std::vector<int>& onsets)
    {
        if (bpm <= 0.0 || hopRate <= 0.0 || onsets.empty()) return 0.0;
        const double period = 60.0 * hopRate / bpm;
        if (period < 2.0) return 0.0;

        const int phases = (int) std::ceil (period);
        double best = 0.0;

        for (int ph = 0; ph < phases; ++ph)
        {
            int beats = 0, beatsOnOnset = 0, onsetsOnBeat = 0;

            std::vector<int> beatFrames;
            for (double at = (double) ph; at + 0.5 < (double) env.size(); at += period)
            {
                beatFrames.push_back ((int) (at + 0.5));
                ++beats;
            }
            if (beats < 4) continue;

            for (int bf : beatFrames)
                for (int o : onsets)
                    if (std::abs (o - bf) <= 1) { ++beatsOnOnset; break; }

            for (int o : onsets)
            {
                for (int bf : beatFrames)
                    if (std::abs (o - bf) <= 1) { ++onsetsOnBeat; break; }
            }

            const double precision = (double) beatsOnOnset / (double) beats;
            const double recall = (double) onsetsOnBeat / (double) onsets.size();
            if (precision + recall <= 1e-9) continue;
            best = std::max (best, 2.0 * precision * recall / (precision + recall));
        }
        return best;
    }

    // ------------------------------------------------------------ chroma
    // A pitch-class histogram with the recording's tuning measured first: a
    // track sitting 20 cents flat otherwise smears every note into two bins.
    void chromaOf (const float* x, std::size_t n, double sr, double chroma[12], double& tuningCents)
    {
        for (int i = 0; i < 12; ++i) chroma[i] = 0.0;
        tuningCents = 0.0;

        const int frame = 8192, hop = 4096;
        if (n < (std::size_t) frame || sr <= 0.0) return;

        std::vector<float> win ((std::size_t) frame);
        for (int i = 0; i < frame; ++i)
            win[(std::size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * i / (frame - 1)));

        const double fLo = 65.0, fHi = 2000.0;
        const int bins = 36;                      // a third of a semitone each
        std::vector<double> hist ((std::size_t) bins, 0.0);
        std::vector<std::complex<float>> buf ((std::size_t) frame);

        const std::size_t maxFrames = (std::size_t) (90.0 * sr / (double) hop);   // first 90 s is plenty
        std::size_t used = 0;

        for (std::size_t pos = 0; pos + (std::size_t) frame <= n && used < maxFrames; pos += (std::size_t) hop, ++used)
        {
            for (int i = 0; i < frame; ++i)
                buf[(std::size_t) i] = std::complex<float> (x[pos + (std::size_t) i] * win[(std::size_t) i], 0.0f);
            fft (buf);

            const int kLo = std::max (1, (int) std::floor (fLo * (double) frame / sr));
            const int kHi = std::min (frame / 2 - 1, (int) std::ceil (fHi * (double) frame / sr));

            // log magnitude, and every frame carries the same weight, so a loud
            // chorus cannot outvote a quiet verse and a loud low note cannot
            // outvote the chord above it
            std::vector<double> vals ((std::size_t) (kHi - kLo + 1), 0.0);
            double frameSum = 0.0;
            for (int k = kLo; k <= kHi; ++k)
            {
                const double m = std::log1p (1000.0 * (double) std::abs (buf[(std::size_t) k]));
                vals[(std::size_t) (k - kLo)] = m;
                frameSum += m;
            }
            if (frameSum <= 1e-9) continue;

            // only peaks close to the strongest one in this frame: a snare or a
            // hat is a hundred small peaks, a note is one big one
            double frameMax = 0.0;
            for (auto v : vals) frameMax = std::max (frameMax, v);
            const double floorLevel = frameMax - 2.5;

            for (int k = kLo + 1; k < kHi; ++k)
            {
                const double m0 = vals[(std::size_t) (k - 1 - kLo)];
                const double m1 = vals[(std::size_t) (k - kLo)];
                const double m2 = vals[(std::size_t) (k + 1 - kLo)];
                if (m1 < m0 || m1 < m2 || m1 <= 0.0 || m1 < floorLevel) continue;   // strong peaks only

                double delta = 0.0;
                const double den = m0 - 2.0 * m1 + m2;
                if (std::abs (den) > 1e-12) delta = 0.5 * (m0 - m2) / den;
                delta = std::max (-0.5, std::min (0.5, delta));

                const double f = ((double) k + delta) * sr / (double) frame;
                if (f < fLo || f > fHi) continue;

                const double mag = m1 / frameSum;
                const double midi = 69.0 + 12.0 * std::log2 (f / 440.0);
                const double slot = midi * 3.0;              // three bins per semitone
                const double base = std::floor (slot);
                const double frac = slot - base;
                const int b0 = ((int) base % bins + bins) % bins;
                const int b1 = (b0 + 1) % bins;
                hist[(std::size_t) b0] += mag * (1.0 - frac);
                hist[(std::size_t) b1] += mag * frac;
            }
        }

        double total = 0.0;
        for (auto v : hist) total += v;
        if (total <= 1e-12) return;

        // Tuning: the circular mean of how far the energy sits from the semitone
        // grid. Peakiness scoring was biased (it always answered the same shift),
        // this measures the offset instead of guessing it.
        double sx = 0.0, sy = 0.0;
        for (int b = 0; b < bins; ++b)
        {
            const double within = (double) (b % 3) / 3.0;          // 0, 1/3, 2/3 of a semitone
            const double ang = 2.0 * kPi * within;
            sx += hist[(std::size_t) b] * std::cos (ang);
            sy += hist[(std::size_t) b] * std::sin (ang);
        }

        double offset = std::atan2 (sy, sx) / (2.0 * kPi);          // in semitones, -0.5 .. 0.5
        if (offset > 0.5) offset -= 1.0;
        if (offset < -0.5) offset += 1.0;

        // the bins are a third of a semitone, so a shift of three is a whole tone
        const int shiftBins = (int) std::llround (offset * 3.0);

        for (int b = 0; b < bins; ++b)
        {
            // C++ integer division truncates towards zero, so the wrap has to be
            // done before the divide or the first bins land a class too high
            int bb = b - shiftBins;
            if (bb < 0) bb += bins;
            chroma[(bb / 3) % 12] += hist[(std::size_t) b];
        }

        tuningCents = offset * 100.0;

        // Remove the broadband floor: drums and noise put a little energy in
        // every pitch class, and left in it flattens the profile until every key
        // correlates the same. What is above the floor is the harmony.
        double mean = 0.0;
        for (int i = 0; i < 12; ++i) mean += chroma[i];
        mean /= 12.0;

        double mx = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            chroma[i] = std::max (0.0, chroma[i] - mean);
            mx = std::max (mx, chroma[i]);
        }
        if (mx > 0.0) for (int i = 0; i < 12; ++i) chroma[i] /= mx;
    }

    const double krumhanslMajor[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    const double krumhanslMinor[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    const double temperleyMajor[12] = { 5.0, 2.0, 3.5, 2.0, 4.5, 4.0, 2.0, 4.5, 2.0, 3.5, 1.5, 4.0 };
    const double temperleyMinor[12] = { 5.0, 2.0, 3.5, 4.5, 2.0, 4.0, 2.0, 4.5, 3.5, 2.0, 1.5, 4.0 };

    double correlate (const double chroma[12], const double profile[12], int rotation)
    {
        double a = 0.0, b = 0.0, ab = 0.0, aa = 0.0, bb = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            const double x = chroma[i];
            const double y = profile[(i - rotation + 12) % 12];
            a += x; b += y; ab += x * y; aa += x * x; bb += y * y;
        }
        const double num = ab - a * b / 12.0;
        const double den = std::sqrt ((aa - a * a / 12.0) * (bb - b * b / 12.0));
        return den > 1e-12 ? num / den : 0.0;
    }
}

const char* keyName (int keyIndex, bool minor)
{
    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    (void) minor;
    return names[((keyIndex % 12) + 12) % 12];
}

Analysis analyse (const float* mono, std::size_t numSamples, double sampleRate)
{
    Analysis r;
    if (mono == nullptr || numSamples == 0 || sampleRate <= 0.0) return r;

    const auto env = onsetEnvelope (mono, numSamples, sampleRate);
    float tempoConf = 0.0f;
    const double bpm = estimateTempo (env.env, env.hopRate, tempoConf);

    double chroma[12];
    double tuning = 0.0;
    chromaOf (mono, numSamples, sampleRate, chroma, tuning);

    double best = -2.0, second = -2.0;
    int bestKey = 0;
    bool bestMinor = false;

    for (int rot = 0; rot < 12; ++rot)
    {
        for (int m = 0; m < 2; ++m)
        {
            const double score = 0.5 * (correlate (chroma, m ? krumhanslMinor : krumhanslMajor, rot)
                                      + correlate (chroma, m ? temperleyMinor : temperleyMajor, rot));
            if (score > best) { second = best; best = score; bestKey = rot; bestMinor = (m == 1); }
            else if (score > second) second = score;
        }
    }

    r.bpm = bpm;
    r.tempoConfidence = tempoConf;
    r.keyIndex = bestKey;
    r.minor = bestMinor;
    r.tuningCents = (float) tuning;
    r.keyConfidence = (float) std::min (1.0, std::max (0.0, (best - second) / 0.12));
    r.valid = (bpm > 0.0);
    return r;
}
}
