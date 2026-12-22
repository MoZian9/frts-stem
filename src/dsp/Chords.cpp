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

    constexpr int fftOrder = 12;                 // 4096
    constexpr int fftSize = 1 << fftOrder;
    constexpr int hop = 1024;
    constexpr double lowestHz = 65.0;            // C2
    constexpr double highestHz = 2000.0;
    constexpr int templates = 24;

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
    std::vector<std::array<double, 12>> chroma (const std::vector<float>& mono, double sr)
    {
        std::vector<std::array<double, 12>> frames;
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

            std::array<double, 12> frame {};
            frame.fill (0.0);

            for (int bin = 1; bin < fftSize / 2; ++bin)
            {
                const double hz = (double) bin * sr / (double) fftSize;
                if (hz < lowestHz || hz > highestHz)
                    continue;

                const double mag = std::abs (buf[(size_t) bin]);
                if (mag <= 0.0)
                    continue;

                const double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
                const int pitch = ((int) std::llround (midi)) % 12;
                frame[(size_t) ((pitch + 12) % 12)] += mag;
            }

            const double norm = std::sqrt (std::inner_product (frame.begin(), frame.end(), frame.begin(), 0.0));
            if (norm > 0.0)
                for (auto& v : frame) v /= norm;

            frames.push_back (frame);
        }

        return frames;
    }

    std::vector<std::array<double, 12>> makeTemplates()
    {
        std::vector<std::array<double, 12>> out;
        for (int root = 0; root < 12; ++root)
        {
            for (int kind = 0; kind < 2; ++kind)
            {
                std::array<double, 12> v {};
                v.fill (0.0);
                v[(size_t) root] = 1.0;
                v[(size_t) ((root + (kind == 0 ? 4 : 3)) % 12)] = 0.8;
                v[(size_t) ((root + 7) % 12)] = 0.8;

                double norm = std::sqrt (std::inner_product (v.begin(), v.end(), v.begin(), 0.0));
                for (auto& x : v) x /= norm;

                out.push_back (v);
            }
        }
        return out;
    }
}

const char* chordRootName (int root)
{
    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[(size_t) (((root % 12) + 12) % 12)];
}

std::vector<ChordSegment> detectChords (const std::vector<std::vector<float>>& channels,
                                        double sampleRate,
                                        double bpm)
{
    if (channels.empty() || channels[0].empty() || sampleRate <= 0.0)
        return {};

    const auto& left = channels[0];
    std::vector<float> mono = left;
    if (channels.size() > 1)
        for (size_t i = 0; i < mono.size() && i < channels[1].size(); ++i)
            mono[i] = 0.5f * (mono[i] + channels[1][i]);

    auto frames = chroma (mono, sampleRate);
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

    const auto tmpl = makeTemplates();

    std::vector<std::array<double, 24>> obs ((size_t) beats);
    for (int b = 0; b < beats; ++b)
    {
        std::array<double, 12> mean {};
        mean.fill (0.0);

        const int from = std::min ((int) frames.size() - 1,
                                   (int) std::llround (b * beatSeconds / frameSeconds));
        const int to = std::min ((int) frames.size(),
                                 (int) std::llround ((b + 1) * beatSeconds / frameSeconds));

        for (int f = from; f < to; ++f)
            for (int p = 0; p < 12; ++p) mean[(size_t) p] += frames[(size_t) f][(size_t) p];

        const double span = (double) std::max (1, to - from);
        for (auto& v : mean) v /= span;

        for (int t = 0; t < templates; ++t)
        {
            double s = 0.0;
            for (int p = 0; p < 12; ++p) s += tmpl[(size_t) t][(size_t) p] * mean[(size_t) p];
            obs[(size_t) b][(size_t) t] = s;
        }

        // centre and scale it, so one beat's scores are in units of "how much
        // better than the average chord this one fits", whatever the frame energy
        const double avg = std::accumulate (obs[(size_t) b].begin(), obs[(size_t) b].end(), 0.0) / templates;
        double var = 0.0;
        for (const auto v : obs[(size_t) b]) var += (v - avg) * (v - avg);
        const double sd = std::sqrt (var / templates);

        for (auto& v : obs[(size_t) b])
            v = sd > 1e-9 ? (v - avg) / sd : 0.0;
    }

    // Viterbi: staying put costs nothing, moving costs one standard deviation of
    // fit, so a chord changes when another one is clearly the better reading and
    // holds through the beats where the reading is a coin toss
    const double movePenalty = 0.5;
    const double logSelf = 0.0;
    const double logMove = -movePenalty;

    std::vector<std::array<double, 24>> score ((size_t) beats);
    std::vector<std::array<int, 24>> back ((size_t) beats);

    for (int t = 0; t < templates; ++t) score[0][(size_t) t] = obs[0][(size_t) t];

    for (int b = 1; b < beats; ++b)
    {
        const auto& prev = score[(size_t) (b - 1)];
        const int best = (int) (std::max_element (prev.begin(), prev.end()) - prev.begin());

        for (int t = 0; t < templates; ++t)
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
        const int root = t / 2;
        const bool minor = (t % 2) == 1;
        const double start = b * beatSeconds;
        const double end = start + beatSeconds;

        if (! out.empty() && out.back().root == root && out.back().minor == minor)
            out.back().end = end;
        else
            out.push_back ({ root, minor, start, end });
    }

    return out;
}
}
