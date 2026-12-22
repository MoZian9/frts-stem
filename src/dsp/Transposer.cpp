#include "Transposer.h"

#include "signalsmith-stretch.h"

#include <algorithm>
#include <cmath>

namespace frts
{
namespace
{
    // Big enough that the stretcher works on real blocks, small enough that the
    // fractional bookkeeping below stays exact over a long melody.
    constexpr int blockSamples = 1024;
}

int semitonesBetween (int fromRoot, int toRoot)
{
    int delta = ((toRoot - fromRoot) % 12 + 12) % 12;

    if (delta > 6)
        delta -= 12;

    return delta;
}

std::vector<std::vector<float>> transposeMelody (const std::vector<std::vector<float>>& in,
                                                 double sampleRate,
                                                 TransposeSettings settings)
{
    const int channels = (int) in.size();
    if (channels <= 0 || in[0].empty() || sampleRate <= 0.0)
        return {};

    const int length = (int) in[0].size();
    const double speed = std::clamp (settings.speed, 0.25, 4.0);
    const int outLength = std::max (1, (int) std::llround ((double) length / speed));

    signalsmith::stretch::SignalsmithStretch<float> stretch;
    stretch.presetDefault (channels, (float) sampleRate);
    stretch.setTransposeSemitones (std::clamp (settings.semitones, -24.0f, 24.0f));

    // The stretcher reports its output a little behind the input it was given. Ask
    // for that much extra and drop it from the front, so the melody starts where
    // the file does and a drag-out WAV lines up with the bar.
    const int lead = std::max (0, stretch.outputLatency());
    const int wanted = outLength + lead;

    std::vector<std::vector<float>> out ((size_t) channels, std::vector<float> ((size_t) wanted, 0.0f));
    std::vector<std::vector<float>> zeros ((size_t) channels, std::vector<float> ((size_t) blockSamples, 0.0f));

    int read = 0;
    int written = 0;
    double credit = 0.0;

    while (written < wanted)
    {
        const int available = std::clamp (length - read, 0, blockSamples);
        const bool draining = available == 0;

        // Every sample of input owes 1/speed samples of output; the fractional part
        // is carried so a ratio like 1.1 does not drift over thousands of blocks.
        credit += (double) (draining ? blockSamples : available) / speed;
        int take = std::min ((int) credit, wanted - written);
        credit -= take;

        if (take <= 0)
        {
            if (draining && credit < 1.0)
                break;                        // nothing left to drain

            continue;
        }

        std::vector<float*> outPtrs ((size_t) channels);
        for (int c = 0; c < channels; ++c)
            outPtrs[(size_t) c] = out[(size_t) c].data() + written;

        if (draining)
        {
            std::vector<const float*> inPtrs ((size_t) channels);
            for (int c = 0; c < channels; ++c)
                inPtrs[(size_t) c] = zeros[(size_t) c].data();

            stretch.process (inPtrs, blockSamples, outPtrs, take);
        }
        else
        {
            std::vector<const float*> inPtrs ((size_t) channels);
            for (int c = 0; c < channels; ++c)
                inPtrs[(size_t) c] = in[(size_t) c].data() + read;

            stretch.process (inPtrs, available, outPtrs, take);
            read += available;
        }

        written += take;

        if (draining && take < blockSamples && written < wanted)
        {
            // keep draining in block-sized bites until the tail has come through
            continue;
        }
    }

    // Drop the latency the stretcher reported, keeping the requested length.
    std::vector<std::vector<float>> result ((size_t) channels);
    for (int c = 0; c < channels; ++c)
    {
        auto& dst = result[(size_t) c];
        dst.assign ((size_t) outLength, 0.0f);
        const int take = std::min (outLength, written - lead);
        if (take > 0)
            std::copy_n (out[(size_t) c].data() + lead, take, dst.data());
    }

    return result;
}
}
