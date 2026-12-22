#include "Chords.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <array>
#include <numeric>

namespace frts
{
namespace
{
    // spelled out rather than M_PI, which MSVC does not define without a macro
    constexpr double pi = 3.14159265358979323846;

    constexpr int fftOrder = 12;                 // 4096, the window the first measurement used
    constexpr int fftSize = 1 << fftOrder;
    constexpr int hop = 1024;
    constexpr double lowestHz = 65.0;            // C2
    constexpr double highestHz = 4000.0;
    constexpr double bassHz = 260.0;             // below this is the bass, which names the root
    // triads first, then the sevenths: a triad template cannot describe a seventh
    // chord, and in real music that is most of what is playing
    constexpr int kinds = 5;          // maj, min, 7, m7, maj7
    constexpr int templates = 12 * kinds;

    void fft (std::vector<std::complex<float>>& a, bool inverse)
    {
        const int n = (int) a.size();
        for (int i = 1, j = 0; i < n; ++i)
        {
            int bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[(size_t) i], a[(size_t) j]);
        }

        for (int len = 2; len <= n; len <<= 1)
        {
            const double angle = (inverse ? 2.0 : -2.0) * pi / (double) len;
            const std::complex<float> w ((float) std::cos (angle), (float) std::sin (angle));

            for (int i = 0; i < n; i += len)
            {
                std::complex<float> cur (1.0f, 0.0f);
                for (int k = 0; k < len / 2; ++k)
                {
                    const auto u = a[(size_t) (i + k)];
                    const auto v = a[(size_t) (i + k + len / 2)] * cur;
                    a[(size_t) (i + k)] = u + v;
                    a[(size_t) (i + k + len / 2)] = u - v;
                    cur *= w;
                }
            }
        }
    }

    // One chroma frame per hop: magnitude summed into the twelve pitch classes,
    // weighted by frequency so the bass does not dominate the profile.
    struct Profile { std::array<double, 12> all {}, bass {}; };

    // A tuning offset in cents: the average distance of the strongest partials from
    // equal temperament. Records are not always at A440, and a few cents of drift
    // smears every pitch class into its neighbours.
    double estimateTuning (const std::vector<float>& mono, double sr)
    {
        if (mono.size() < (size_t) fftSize)
            return 0.0;

        std::vector<double> window ((size_t) fftSize);
        for (int i = 0; i < fftSize; ++i)
            window[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * pi * i / (fftSize - 1));

        std::vector<std::complex<float>> buf ((size_t) fftSize);
        double sumSin = 0.0, sumCos = 0.0;

        for (size_t start = 0; start + (size_t) fftSize <= mono.size(); start += (size_t) hop * 4)
        {
            for (int i = 0; i < fftSize; ++i)
                buf[(size_t) i] = { (float) (mono[start + (size_t) i] * window[(size_t) i]), 0.0f };

            fft (buf, false);

            for (int bin = 1; bin < fftSize / 2; ++bin)
            {
                const double hz = (double) bin * sr / (double) fftSize;
                if (hz < lowestHz || hz > 1500.0)
                    continue;

                const double mag = std::abs (buf[(size_t) bin]);
                if (mag <= 0.0)
                    continue;

                const double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
                const double frac = midi - std::floor (midi);
                const double angle = 2.0 * pi * frac;

                sumSin += mag * std::sin (angle);
                sumCos += mag * std::cos (angle);
            }
        }

        if (sumSin == 0.0 && sumCos == 0.0)
            return 0.0;

        double frac = std::atan2 (sumSin, sumCos) / (2.0 * pi);
        if (frac > 0.5) frac -= 1.0;
        if (frac < -0.5) frac += 1.0;

        return frac * 100.0;             // cents
    }

    std::vector<Profile> chroma (const std::vector<float>& mono, double sr, double tuningCents)
    {
        std::vector<Profile> frames;
        if (mono.size() < (size_t) fftSize)
            return frames;

        std::vector<double> window ((size_t) fftSize);
        for (int i = 0; i < fftSize; ++i)
            window[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * pi * i / (fftSize - 1));

        std::vector<std::complex<float>> buf ((size_t) fftSize);

        for (size_t start = 0; start + (size_t) fftSize <= mono.size(); start += hop)
        {
            for (int i = 0; i < fftSize; ++i)
                buf[(size_t) i] = { (float) (mono[start + (size_t) i] * window[(size_t) i]), 0.0f };

            fft (buf, false);

            Profile frame;

            for (int bin = 1; bin < fftSize / 2; ++bin)
            {
                const double hz = (double) bin * sr / (double) fftSize;
                if (hz < lowestHz || hz > highestHz)
                    continue;

                const double mag = std::abs (buf[(size_t) bin]);
                if (mag <= 0.0)
                    continue;

                const double midi = 69.0 + 12.0 * std::log2 (hz / 440.0) - tuningCents / 100.0;
                const int pitch = (int) std::llround (midi);
                const int pc = ((pitch % 12) + 12) % 12;

                // the low octaves are quieter than the harmonics above them, so
                // they are weighted up rather than drowned out
                const double weight = midi < 60.0 ? 2.0 : 1.0;
                frame.all[(size_t) pc] += weight * mag;

                if (hz < bassHz)
                    frame.bass[(size_t) pc] += mag;
            }

            const double norm = std::sqrt (std::inner_product (frame.all.begin(), frame.all.end(), frame.all.begin(), 0.0));
            if (norm > 0.0)
                for (auto& v : frame.all) v /= norm;

            const double bassNorm = std::sqrt (std::inner_product (frame.bass.begin(), frame.bass.end(), frame.bass.begin(), 0.0));
            if (bassNorm > 0.0)
                for (auto& v : frame.bass) v /= bassNorm;

            frames.push_back (frame);
        }

        return frames;
    }

    // The chords a key actually uses, as (semitones above the tonic, is minor).
    // The diminished triad is left out: it is rare and it steals from the rest.
    std::vector<std::pair<int, bool>> keyChords (bool minor)
    {
        if (! minor)
            return { {0, false}, {2, true}, {4, true}, {5, false}, {7, false}, {9, true} };

        return { {0, true}, {3, false}, {5, true}, {7, true}, {8, false}, {10, false} };
    }

    struct Template
    {
        std::array<double, 12> v {};
        int root = 0;
        int kind = 0;
    };

    std::vector<Template> makeTemplates (bool withSevenths, int keyRoot, bool keyMinor)
    {
        std::vector<Template> out;

        std::vector<std::pair<int, bool>> allowed;
        for (int root = 0; root < 12; ++root)
            for (int k = 0; k < 2; ++k)
                allowed.push_back ({ root, k == 1 });

        if (keyRoot >= 0)
        {
            allowed.clear();
            for (const auto& c : keyChords (keyMinor))
                allowed.push_back ({ ((keyRoot + c.first) % 12 + 12) % 12, c.second });
        }

        for (int kind = 0; kind < (withSevenths ? kinds : 2); ++kind)
        {
            for (const auto& entry : allowed)
            {
                const int root = entry.first;
                const bool wantMinor = entry.second;
                const bool isMinorKind = kind == 1 || kind == 3;
                if (wantMinor != isMinorKind)
                    continue;

                std::array<double, 12> v {};
                v.fill (0.0);
                v[(size_t) root] = 1.0;

                const int third = (kind == 1 || kind == 3) ? 3 : 4;
                v[(size_t) ((root + third) % 12)] = 0.8;
                v[(size_t) ((root + 7) % 12)] = 0.8;

                if (kind == 2) v[(size_t) ((root + 10) % 12)] = 0.6;   // dominant seventh
                if (kind == 3) v[(size_t) ((root + 10) % 12)] = 0.6;   // minor seventh
                if (kind == 4) v[(size_t) ((root + 11) % 12)] = 0.6;   // major seventh

                double norm = std::sqrt (std::inner_product (v.begin(), v.end(), v.begin(), 0.0));
                for (auto& x : v) x /= norm;

                // the root and the kind travel with the template: with a key
                // constraint there is no longer a fixed stride to divide by
                out.push_back ({ v, root, kind });
            }
        }

        if (out.empty())
            out.push_back ({ {}, 0, 0 });          // never decode over an empty set

        return out;
    }

    bool isMinorKind (int kind) { return kind == 1 || kind == 3; }
    int seventhOf (int kind) { return kind == 0 || kind == 1 ? 0 : (kind == 2 ? 1 : (kind == 3 ? 2 : 3)); }
}

const char* chordRootName (int root)
{
    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[(size_t) (((root % 12) + 12) % 12)];
}

std::vector<ChordSegment> detectChords (const std::vector<std::vector<float>>& channels,
                                        double sampleRate,
                                        double bpm,
                                        ChordOptions options)
{
    if (channels.empty() || channels[0].empty() || sampleRate <= 0.0)
        return {};

    const auto& left = channels[0];
    std::vector<float> mono = left;
    if (channels.size() > 1)
        for (size_t i = 0; i < mono.size() && i < channels[1].size(); ++i)
            mono[i] = 0.5f * (mono[i] + channels[1][i]);

    const double tuning = options.tuning ? estimateTuning (mono, sampleRate) : 0.0;
    auto frames = chroma (mono, sampleRate, tuning);
    if (frames.empty())
        return {};

    const double frameSeconds = (double) hop / sampleRate;

    // average the chroma over one beat, so the decode works in musical time and a
    // chord that lasts four beats is four votes rather than ninety frames
    if (bpm < 20.0 || bpm > 300.0)
        bpm = 120.0;

    const double beatSeconds = 60.0 / bpm;
    // beat boundaries come from the clock, not from a rounded frame count: rounding
    // once per beat walks the whole grid off the music over a long melody
    const int beats = (int) std::floor ((double) frames.size() * frameSeconds / beatSeconds);
    if (beats <= 0)
        return {};

    const auto tmpl = makeTemplates (options.sevenths, options.keyRoot, options.keyMinor);
    const int count = (int) tmpl.size();

    // one profile per beat, then a median over three beats so a single blurred
    // beat cannot pull the reading off
    std::vector<std::array<double, 12>> perBeat ((size_t) beats);
    std::vector<std::array<double, 12>> bassBeat ((size_t) beats);

    for (int b = 0; b < beats; ++b)
    {
        perBeat[(size_t) b].fill (0.0);
        bassBeat[(size_t) b].fill (0.0);

        const int from = std::min ((int) frames.size() - 1,
                                   (int) std::llround (b * beatSeconds / frameSeconds));
        const int to = std::min ((int) frames.size(),
                                 (int) std::llround ((b + 1) * beatSeconds / frameSeconds));

        for (int f = from; f < to; ++f)
            for (int p = 0; p < 12; ++p)
            {
                perBeat[(size_t) b][(size_t) p] += frames[(size_t) f].all[(size_t) p];
                bassBeat[(size_t) b][(size_t) p] += frames[(size_t) f].bass[(size_t) p];
            }

        const double span = (double) std::max (1, to - from);
        for (int p = 0; p < 12; ++p)
        {
            perBeat[(size_t) b][(size_t) p] /= span;
            bassBeat[(size_t) b][(size_t) p] /= span;
        }
    }

    std::vector<std::vector<double>> obs ((size_t) beats, std::vector<double> ((size_t) count, 0.0));
    for (int b = 0; b < beats; ++b)
    {
        std::array<double, 12> mean {};
        mean.fill (0.0);

        for (int k = options.median ? -1 : 0; k <= (options.median ? 1 : 0); ++k)
        {
            const int at = b + k;
            if (at < 0 || at >= beats) continue;
            for (int p = 0; p < 12; ++p) mean[(size_t) p] += perBeat[(size_t) at][(size_t) p] / 3.0;
        }

        for (int t = 0; t < count; ++t)
        {
            double s = 0.0;
            for (int p = 0; p < 12; ++p) s += tmpl[(size_t) t].v[(size_t) p] * mean[(size_t) p];

            // the bass names the root, so a template whose root is down there wins
            const int root = tmpl[(size_t) t].root;
            if (options.bass)
                s += 0.35 * bassBeat[(size_t) b][(size_t) root];

            // a seventh only counts if the seventh is actually sounding: without
            // this every plain triad is read as its own maj7
            const int kind = tmpl[(size_t) t].kind;
            if (kind >= 2)
            {
                const int pc = (root + (kind == 4 ? 11 : 10)) % 12;
                s *= 0.5 + 0.5 * std::clamp (mean[(size_t) pc] * 3.0, 0.0, 1.0);
            }

            obs[(size_t) b][(size_t) t] = s;
        }

        // centre and scale it, so one beat's scores are in units of "how much
        // better than the average chord this one fits", whatever the frame energy
        const double avg = std::accumulate (obs[(size_t) b].begin(), obs[(size_t) b].end(), 0.0) / count;
        double var = 0.0;
        for (const auto v : obs[(size_t) b]) var += (v - avg) * (v - avg);
        const double sd = std::sqrt (var / count);

        for (auto& v : obs[(size_t) b])
            v = sd > 1e-9 ? (v - avg) / sd : 0.0;
    }

    // Viterbi: staying put costs nothing, moving costs one standard deviation of
    // fit, so a chord changes when another one is clearly the better reading and
    // holds through the beats where the reading is a coin toss
    const double movePenalty = 0.5;
    const double logSelf = 0.0;
    const double logMove = -movePenalty;

    std::vector<std::vector<double>> score ((size_t) beats, std::vector<double> ((size_t) count, 0.0));
    std::vector<std::vector<int>> back ((size_t) beats, std::vector<int> ((size_t) count, 0));

    for (int t = 0; t < count; ++t) score[0][(size_t) t] = obs[0][(size_t) t];

    for (int b = 1; b < beats; ++b)
    {
        const auto& prev = score[(size_t) (b - 1)];
        const int best = (int) (std::max_element (prev.begin(), prev.end()) - prev.begin());

        for (int t = 0; t < count; ++t)
        {
            const double stay = prev[(size_t) t] + logSelf;
            const double move = prev[(size_t) best] + logMove;

            if (stay >= move)
            {
                score[(size_t) b][(size_t) t] = stay + obs[(size_t) b][(size_t) t];
                back[(size_t) b][(size_t) t] = t;
            }
            else
            {
                score[(size_t) b][(size_t) t] = move + obs[(size_t) b][(size_t) t];
                back[(size_t) b][(size_t) t] = best;
            }
        }
    }

    std::vector<int> path ((size_t) beats);
    path[(size_t) (beats - 1)] = (int) (std::max_element (score[(size_t) (beats - 1)].begin(),
                                                          score[(size_t) (beats - 1)].end())
                                       - score[(size_t) (beats - 1)].begin());

    for (int b = beats - 1; b > 0; --b)
        path[(size_t) (b - 1)] = back[(size_t) b][(size_t) path[(size_t) b]];

    std::vector<ChordSegment> out;
    for (int b = 0; b < beats; ++b)
    {
        const int t = path[(size_t) b];
        const int root = tmpl[(size_t) t].root;
        const int kind = tmpl[(size_t) t].kind;
        const bool minor = isMinorKind (kind);
        const int seventh = seventhOf (kind);
        const double start = b * beatSeconds;
        const double end = start + beatSeconds;

        if (! out.empty() && out.back().root == root && out.back().minor == minor
            && out.back().seventh == seventh)
            out.back().end = end;
        else
            out.push_back ({ root, minor, seventh, start, end });
    }

    return out;
}
}
