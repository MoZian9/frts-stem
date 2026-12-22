#include "Match.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numeric>

namespace frts
{
namespace
{
    constexpr double pi = 3.14159265358979323846;
    constexpr int fftOrder = 12;
    constexpr int fftSize = 1 << fftOrder;
    constexpr int hop = 2048;
    constexpr double lowestHz = 65.0;
    constexpr double highestHz = 3000.0;

    void fft (std::vector<std::complex<float>>& a)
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
            const double angle = -2.0 * pi / (double) len;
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

    // A profile per frame, not one for the whole file: two pieces of music both use
    // most of the twelve pitch classes somewhere, so a global histogram says little.
    // What says something is whether they use them at the same time.
    std::vector<std::array<double, 12>> profile (const std::vector<std::vector<float>>& in, double rate)
    {
        std::vector<std::array<double, 12>> frames;

        if (in.empty() || in[0].empty() || rate <= 0.0)
            return frames;

        std::vector<float> mono = in[0];
        if (in.size() > 1)
            for (size_t i = 0; i < mono.size() && i < in[1].size(); ++i)
                mono[i] = 0.5f * (mono[i] + in[1][i]);

        std::vector<double> window ((size_t) fftSize);
        for (int i = 0; i < fftSize; ++i)
            window[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * pi * i / (fftSize - 1));

        std::vector<std::complex<float>> buf ((size_t) fftSize);

        for (size_t start = 0; start + (size_t) fftSize <= mono.size(); start += hop)
        {
            for (int i = 0; i < fftSize; ++i)
                buf[(size_t) i] = { (float) (mono[start + (size_t) i] * window[(size_t) i]), 0.0f };

            fft (buf);

            std::array<double, 12> frame {};
            frame.fill (0.0);

            for (int bin = 1; bin < fftSize / 2; ++bin)
            {
                const double hz = (double) bin * rate / (double) fftSize;
                if (hz < lowestHz || hz > highestHz)
                    continue;

                const double mag = std::abs (buf[(size_t) bin]);
                if (mag <= 0.0)
                    continue;

                const double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
                const int pc = ((int) std::llround (midi) % 12 + 12) % 12;
                frame[(size_t) pc] += mag;
            }

            const double norm = std::sqrt (std::inner_product (frame.begin(), frame.end(), frame.begin(), 0.0));
            if (norm > 0.0)
            {
                for (auto& v : frame) v /= norm;
                frames.push_back (frame);
            }
        }

        return frames;
    }

    // Centred, not raw: every piece of tonal music uses most of the twelve pitch
    // classes, so the plain cosine of two profiles is high whatever they are. What
    // separates them is how the weight is distributed, which is what centring leaves.
    double correlation (const std::array<double, 12>& a, const std::array<double, 12>& b, int shift)
    {
        double meanA = 0.0, meanB = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            meanA += a[(size_t) i] / 12.0;
            meanB += b[(size_t) i] / 12.0;
        }

        double num = 0.0, da = 0.0, db = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            const int j = ((i + shift) % 12 + 12) % 12;
            const double x = a[(size_t) i] - meanA;
            const double y = b[(size_t) j] - meanB;
            num += x * y;
            da += x * x;
            db += y * y;
        }

        if (da <= 0.0 || db <= 0.0)
            return 0.0;

        return num / std::sqrt (da * db);
    }
}

double fitScore (const std::vector<std::vector<float>>& a, double rateA,
                 const std::vector<std::vector<float>>& b, double rateB,
                 int semitones)
{
    const auto fa = profile (a, rateA);
    const auto fb = profile (b, rateB);

    if (fa.empty() || fb.empty())
        return 0.0;

    // the two files are different lengths, so the comparison runs over the shorter
    // one: a melody against a vocal of another length is normal, not an error
    const size_t n = std::min (fa.size(), fb.size());
    if (n == 0)
        return 0.0;

    double sum = 0.0;
    for (size_t i = 0; i < n; ++i)
        sum += correlation (fa[i], fb[i], semitones);

    return 50.0 * (1.0 + std::clamp (sum / (double) n, -1.0, 1.0));
}

FitBest bestFit (const std::vector<std::vector<float>>& a, double rateA,
                 const std::vector<std::vector<float>>& b, double rateB)
{
    FitBest best;
    best.fit = -1.0;

    for (int k = -6; k <= 6; ++k)
    {
        const double f = fitScore (a, rateA, b, rateB, k);
        if (f > best.fit)
        {
            best.fit = f;
            best.semitones = k;
        }
    }

    return best;
}
}
