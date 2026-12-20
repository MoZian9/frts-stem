#include "TempoKey.h"
#include <cmath>
#include <algorithm>
#include <complex>

namespace frts
{
namespace
{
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
            const float ang = -2.0f * 3.14159265358979323846f / (float) len;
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
    // half-wave rectified energy difference per hop, normalised to 0..1
    std::vector<float> onsetEnvelope (const float* x, std::size_t n, double sr,
                                      int frame, int hop, double& hopRate)
    {
        std::vector<float> env;
        if (n < (std::size_t) frame) { hopRate = 0.0; return env; }
        std::vector<float> energy;
        for (std::size_t pos = 0; pos + frame <= n; pos += hop)
        {
            double e = 0.0;
            for (int i = 0; i < frame; ++i) e += (double) x[pos + i] * x[pos + i];
            energy.push_back ((float) std::log (1.0 + 1000.0 * e / frame));
        }
        env.resize (energy.size(), 0.0f);
        for (std::size_t i = 1; i < energy.size(); ++i)
            env[i] = std::max (0.0f, energy[i] - energy[i - 1]);

        float mx = 0.0f;
        for (auto v : env) mx = std::max (mx, v);
        if (mx > 0.0f) for (auto& v : env) v /= mx;
        hopRate = sr / (double) hop;
        return env;
    }

    double estimateTempo (const std::vector<float>& env, double hopRate)
    {
        if (env.size() < 16 || hopRate <= 0.0) return 0.0;

        // remove the local mean so the autocorrelation is not dominated by loudness
        std::vector<float> x (env.size(), 0.0f);
        const int w = 8;
        for (std::size_t i = 0; i < env.size(); ++i)
        {
            float s = 0.0f; int c = 0;
            for (int k = -w; k <= w; ++k)
            {
                const long j = (long) i + k;
                if (j >= 0 && j < (long) env.size()) { s += env[(std::size_t) j]; ++c; }
            }
            x[i] = env[i] - s / (float) std::max (1, c);
        }

        const double minBpm = 60.0, maxBpm = 200.0;
        const int minLag = std::max (2, (int) std::floor (hopRate * 60.0 / maxBpm));
        const int maxLag = std::min ((int) x.size() / 2, (int) std::ceil (hopRate * 60.0 / minBpm));
        if (maxLag <= minLag) return 0.0;

        std::vector<double> ac ((std::size_t) maxLag + 2, 0.0);
        for (int lag = minLag; lag <= maxLag + 1; ++lag)
        {
            double s = 0.0;
            for (std::size_t i = 0; i + (std::size_t) lag < x.size(); ++i)
                s += (double) x[i] * x[i + (std::size_t) lag];
            ac[(std::size_t) lag] = s;
        }

        // normalise by the zero lag so scores are comparable
        double z = 0.0;
        for (auto v : x) z += (double) v * v;
        if (z <= 1e-12) return 0.0;
        for (auto& v : ac) v /= z;

        // a tempo needs support at its own lag and at twice the lag
        int bestLag = 0; double best = -1e9;
        for (int lag = minLag; lag <= maxLag; ++lag)
        {
            double score = ac[(std::size_t) lag];
            const int twice = lag * 2;
            if (twice <= maxLag) score += 0.5 * ac[(std::size_t) twice];
            const int half = lag / 2;
            if (lag % 2 == 0 && half >= minLag) score += 0.25 * ac[(std::size_t) half];
            if (score > best) { best = score; bestLag = lag; }
        }
        if (bestLag <= 0) return 0.0;

        // parabolic refinement around the peak
        double lag = bestLag;
        if (bestLag > minLag && bestLag < maxLag)
        {
            const double y0 = ac[(std::size_t) bestLag - 1], y1 = ac[(std::size_t) bestLag], y2 = ac[(std::size_t) bestLag + 1];
            const double denom = (y0 - 2.0 * y1 + y2);
            if (std::abs (denom) > 1e-12)
                lag += 0.5 * (y0 - y2) / denom;
        }

        double bpm = 60.0 * hopRate / lag;
        while (bpm < 90.0)  bpm *= 2.0;
        while (bpm > 175.0) bpm /= 2.0;
        return bpm;
    }

    float tempoConfidenceOf (const std::vector<float>& env, double hopRate, double bpm)
    {
        if (bpm <= 0.0 || env.size() < 32 || hopRate <= 0.0) return 0.0f;
        const double lag = 60.0 * hopRate / bpm;
        double s = 0.0, z = 0.0;
        for (std::size_t i = 0; i + (std::size_t) lag + 1 < env.size(); ++i)
        {
            s += (double) env[i] * env[i + (std::size_t) lag];
            z += (double) env[i] * env[i];
        }
        if (z <= 1e-9) return 0.0f;
        return (float) std::min (1.0, std::max (0.0, s / z));
    }

    // ------------------------------------------------------------ chroma
    void chromaOf (const float* x, std::size_t n, double sr, double chroma[12])
    {
        for (int i = 0; i < 12; ++i) chroma[i] = 0.0;

        const int frame = 8192;
        const int hop = 4096;
        if (n < (std::size_t) frame) return;

        std::vector<double> window ((std::size_t) frame);
        for (int i = 0; i < frame; ++i)
            window[(std::size_t) i] = 0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * i / (frame - 1));

        std::vector<std::complex<float>> buf ((std::size_t) frame);
        int frames = 0;

        for (std::size_t pos = 0; pos + frame <= n; pos += hop)
        {
            for (int i = 0; i < frame; ++i)
                buf[(std::size_t) i] = std::complex<float> ((float) (x[pos + i] * window[(std::size_t) i]), 0.0f);
            fft (buf);

            for (int k = 1; k < frame / 2; ++k)
            {
                const double f = (double) k * sr / (double) frame;
                if (f < 55.0 || f > 2000.0) continue;
                const double mag = std::abs (buf[(std::size_t) k]);
                if (mag <= 0.0) continue;
                const double midi = 69.0 + 12.0 * std::log2 (f / 440.0);
                const int pc = ((int) std::llround (midi)) % 12;
                chroma[(pc + 12) % 12] += mag;
            }
            ++frames;
        }
        if (frames == 0) return;

        double mx = 0.0;
        for (int i = 0; i < 12; ++i) mx = std::max (mx, chroma[i]);
        if (mx > 0.0) for (int i = 0; i < 12; ++i) chroma[i] /= mx;
    }

    const double krumhanslMajor[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    const double krumhanslMinor[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

    double correlate (const double chroma[12], const double profile[12], int rotation)
    {
        double a = 0.0, b = 0.0, ab = 0.0, aa = 0.0, bb = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            const double x = chroma[i];
            const double y = profile[(i - rotation + 12) % 12];
            a += x; b += y; ab += x * y; aa += x * x; bb += y * y;
        }
        const double n = 12.0;
        const double num = ab - a * b / n;
        const double den = std::sqrt ((aa - a * a / n) * (bb - b * b / n));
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

    double hopRate = 0.0;
    const auto env = onsetEnvelope (mono, numSamples, sampleRate, 1024, 512, hopRate);
    const double bpm = estimateTempo (env, hopRate);

    double chroma[12];
    chromaOf (mono, numSamples, sampleRate, chroma);

    double best = -2.0; int bestKey = 0; bool bestMinor = false;
    for (int rot = 0; rot < 12; ++rot)
    {
        const double maj = correlate (chroma, krumhanslMajor, rot);
        if (maj > best) { best = maj; bestKey = rot; bestMinor = false; }
        const double min = correlate (chroma, krumhanslMinor, rot);
        if (min > best) { best = min; bestKey = rot; bestMinor = true; }
    }

    r.bpm = bpm;
    r.tempoConfidence = tempoConfidenceOf (env, hopRate, bpm);
    r.keyIndex = bestKey;
    r.minor = bestMinor;
    r.keyConfidence = (float) std::min (1.0, std::max (0.0, best));
    r.valid = (bpm > 0.0);
    return r;
}
}
