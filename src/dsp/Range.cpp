#include "Range.h"

#include <algorithm>
#include <cmath>
#include <numeric>


namespace frts
{
namespace
{
    constexpr int frame = 2048;
    constexpr int hop = 512;
    constexpr double fMin = 65.0;
    constexpr double fMax = 1100.0;

    // YIN: the first dip of the difference function below the threshold, with
    // parabolic interpolation around it. Cheap, and it does not invent a pitch
    // where there is none, which matters more here than accuracy in cents.
    bool pitchAt (const std::vector<float>& x, int start, double rate, double& hz, double& conf)
    {
        const int n = frame;
        if (start + n >= (int) x.size())
            return false;

        const int minLag = (int) std::floor (rate / fMax);
        const int maxLag = (int) std::ceil (rate / fMin);
        if (maxLag + n >= (int) x.size() - start)
            return false;

        double energy = 0.0;
        for (int i = 0; i < n; ++i)
            energy += (double) x[(size_t) (start + i)] * x[(size_t) (start + i)];

        if (energy <= 1.0e-7)
            return false;

        std::vector<double> d ((size_t) maxLag + 2, 1.0);

        for (int lag = minLag; lag <= maxLag; ++lag)
        {
            double sum = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double diff = (double) x[(size_t) (start + i)] - (double) x[(size_t) (start + i + lag)];
                sum += diff * diff;
            }
            d[(size_t) lag] = sum;
        }

        // cumulative mean normalised difference
        double running = 0.0;
        for (int lag = minLag; lag <= maxLag; ++lag)
        {
            running += d[(size_t) lag];
            d[(size_t) lag] = running > 0.0 ? d[(size_t) lag] * (double) (lag - minLag + 1) / running : 1.0;
        }

        const double threshold = 0.15;
        int bestLag = -1;

        for (int lag = minLag; lag <= maxLag; ++lag)
        {
            if (d[(size_t) lag] < threshold)
            {
                while (lag + 1 <= maxLag && d[(size_t) (lag + 1)] < d[(size_t) lag])
                    ++lag;
                bestLag = lag;
                break;
            }
        }

        if (bestLag < 0)
        {
            // nothing under the threshold: take the deepest dip, but only if it is
            // deep enough to be a note rather than a rumble
            bestLag = (int) (std::min_element (d.begin() + minLag, d.begin() + maxLag + 1) - d.begin());
            if (d[(size_t) bestLag] > 0.35)
                return false;
        }

        double lagF = (double) bestLag;
        if (bestLag > minLag && bestLag < maxLag)
        {
            const double a = d[(size_t) (bestLag - 1)], b = d[(size_t) bestLag], c = d[(size_t) (bestLag + 1)];
            const double denom = 2.0 * (2.0 * b - a - c);
            if (std::abs (denom) > 1.0e-12)
                lagF += (a - c) / denom;
        }

        if (lagF <= 0.0)
            return false;

        hz = rate / lagF;
        conf = std::clamp (1.0 - d[(size_t) bestLag], 0.0, 1.0);
        return hz >= fMin && hz <= fMax;
    }
}

RangeInfo measureRange (const std::vector<std::vector<float>>& in, double rate)
{
    RangeInfo info;

    if (in.empty() || in[0].empty() || rate <= 0.0)
        return info;

    std::vector<float> mono = in[0];
    if (in.size() > 1)
        for (size_t i = 0; i < mono.size() && i < in[1].size(); ++i)
            mono[i] = 0.5f * (mono[i] + in[1][i]);

    double confSum = 0.0;
    int voiced = 0, total = 0;

    for (size_t start = 0; start + (size_t) frame < mono.size(); start += hop)
    {
        ++total;

        double hz = 0.0, conf = 0.0;
        if (! pitchAt (mono, (int) start, rate, hz, conf))
            continue;

        if (conf < 0.25)
            continue;

        const double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
        if (midi < 24.0 || midi > 108.0)
            continue;

        const int note = (int) std::llround (midi);
        info.hist[(size_t) std::clamp (note, 0, 127)] += (float) conf;

        confSum += conf;
        ++voiced;
    }

    info.totalFrames = total;
    info.voicedFrames = voiced;
    info.meanConfidence = voiced > 0 ? confSum / voiced : 0.0;

    if (voiced == 0)
        return info;

    // The ends. The ceiling keeps the light guard: a note sung once still counts,
    // because it is a note he can reach. The floor needs more than weight, because
    // a bass bleeding into a vocal stem sits under the singer and carries more
    // weight than the top note does. So the floor is found by shape: if the lowest
    // notes form their own small cluster with a gap above them, they are not him.
    const double totalWeight = std::accumulate (info.hist.begin(), info.hist.end(), 0.0);
    const double guard = totalWeight * 0.005;

    int high = -1;
    {
        double acc = 0.0;
        for (int i = 127; i >= 0; --i)
        {
            acc += info.hist[(size_t) i];
            if (acc >= guard && info.hist[(size_t) i] > 0.0f) { high = i; break; }
        }
    }

    int low = -1;
    {
        // the main mass: the run of occupied notes, allowing small gaps, that
        // carries the most weight
        int bestFrom = -1, bestTo = -1;
        double bestWeight = -1.0;

        int from = -1;
        double weight = 0.0;
        int lastOccupied = -1;

        for (int i = 0; i < 128; ++i)
        {
            const bool occupied = info.hist[(size_t) i] > 0.0f;

            if (occupied)
            {
                if (from < 0 || i - lastOccupied > 3)
                {
                    if (from >= 0 && weight > bestWeight)
                    {
                        bestWeight = weight;
                        bestFrom = from;
                        bestTo = lastOccupied;
                    }
                    from = i;
                    weight = 0.0;
                }

                weight += info.hist[(size_t) i];
                lastOccupied = i;
            }
        }

        if (from >= 0 && weight > bestWeight)
        {
            bestWeight = weight;
            bestFrom = from;
            bestTo = lastOccupied;
        }

        if (bestFrom < 0)
        {
            low = -1;
        }
        else
        {
            low = bestFrom;

            int lowestOccupied = -1;
            for (int i = 0; i < bestFrom; ++i)
                if (info.hist[(size_t) i] > 0.0f) { lowestOccupied = i; break; }

            if (lowestOccupied >= 0)
            {
                const double belowWeight = std::accumulate (info.hist.begin(),
                                                            info.hist.begin() + bestFrom, 0.0);
                const bool closeEnough = bestFrom - lowestOccupied < 7;

                // His only if it is close to the main mass, or carries real weight.
                // A small cluster an octave under him is the bass bleeding through,
                // and a floor that is a bass guitar is worse than no floor at all.
                if (closeEnough && belowWeight >= totalWeight * 0.005)
                    low = lowestOccupied;
            }
        }

        (void) bestTo;
    }

    info.lowMidi = (float) low;
    info.highMidi = (float) high;

    // the tessitura: the notes the file spends its time on, weighted by how long
    // each is held rather than by how often it appears. A song can touch a high
    // note once and live in the middle for three minutes, and the middle is what
    // decides whether a singer is comfortable.
    auto weighted = [&] (double fromShare)
    {
        double acc2 = 0.0;
        for (int i = 0; i < 128; ++i)
        {
            acc2 += info.hist[(size_t) i];
            if (acc2 >= totalWeight * fromShare && info.hist[(size_t) i] > 0.0f)
                return (float) i;
        }
        return (float) high;
    };

    info.tessituraLow = weighted (0.20);
    info.tessituraHigh = weighted (0.80);
    info.valid = true;
    return info;
}

bool rangeIsUnreadable (const RangeInfo& r)
{
    if (r.totalFrames <= 0)
        return true;

    const double voicedShare = (double) r.voicedFrames / (double) r.totalFrames;

    // a sung take is voiced for a good share of its length and the tracker is sure
    // of most of it; a spoken or heavily processed one is neither
    return voicedShare < 0.15 || r.meanConfidence < 0.35 || ! r.valid;
}

ShiftFit fitMelodyToVocal (const RangeInfo& vocal, const RangeInfo& melody, float margin)
{
    ShiftFit out;
    if (! vocal.valid || ! melody.valid)
        return out;

    out.vocalLow = vocal.lowMidi + margin;
    out.vocalHigh = vocal.highMidi - margin;
    out.melodyLow = melody.lowMidi;
    out.melodyHigh = melody.highMidi;

    if (out.vocalHigh < out.vocalLow)
    {
        // a range narrower than twice the margin: keep the middle of it
        const float mid = 0.5f * (vocal.lowMidi + vocal.highMidi);
        out.vocalLow = out.vocalHigh = mid;
    }

    const float width = out.melodyHigh - out.melodyLow;
    const float span = out.vocalHigh - out.vocalLow;

    // rule one: put the weight of the melody in the middle of his span
    const float centre = 0.5f * ((out.vocalLow + out.vocalHigh)
                                 - (melody.tessituraLow + melody.tessituraHigh));
    out.centreShift = (int) std::lround (centre);

    // rule two: the highest note stays under his ceiling, with room to spare
    constexpr float headroom = 3.0f;
    out.ceilingShift = (int) std::floor (out.vocalHigh - headroom - out.melodyHigh);

    // when they disagree the ceiling rules: a note he cannot reach is a hard
    // failure, an off-centre weight is a preference
    out.ceilingWon = out.ceilingShift < out.centreShift;
    out.best = out.ceilingWon ? out.ceilingShift : out.centreShift;

    out.fits = width <= span;

    if (out.fits)
    {
        out.lowest  = (int) std::ceil (out.vocalLow - out.melodyLow);
        out.highest = out.ceilingShift;
        if (out.lowest > out.highest)
            out.lowest = out.highest = out.best;
        out.best = std::clamp (out.best, out.lowest, out.highest);
    }
    else
    {
        // a melody wider than the voice: say so, and give the shift that puts its
        // weight where he can sing most of it, rather than one that clips the top
        out.best = out.centreShift;
        out.lowest = out.highest = out.best;
    }

    out.tessituraLow = melody.tessituraLow + (float) out.best;
    out.tessituraHigh = melody.tessituraHigh + (float) out.best;
    return out;
}
}
