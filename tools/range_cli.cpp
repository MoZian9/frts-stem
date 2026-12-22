// Read a wav and print what the range measurement makes of it.
//
// Measurement only, like the other tools here: nothing in the plugin calls it.
// It exists so the range numbers can be checked against real sung vocals and a
// real bass, on the same runner that already separates them.

#include "dsp/Range.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <numeric>
#include <string>
#include <vector>

namespace
{
    bool readWav (const std::string& path, std::vector<std::vector<float>>& out, double& rate)
    {
        FILE* f = std::fopen (path.c_str(), "rb");
        if (f == nullptr)
            return false;

        char riff[12] {};
        if (std::fread (riff, 1, 12, f) != 12 || std::memcmp (riff, "RIFF", 4) != 0 || std::memcmp (riff + 8, "WAVE", 4) != 0)
        {
            std::fclose (f);
            return false;
        }

        int channels = 0, bits = 0, format = 0;
        rate = 0.0;
        long dataOffset = -1;
        std::uint32_t dataSize = 0;

        // every chunk is walked before anything is decoded: a writer is free to put
        // a LIST or a fact chunk before the data, and one that does must still read
        while (true)
        {
            char id[4] {};
            std::uint32_t size = 0;
            if (std::fread (id, 1, 4, f) != 4 || std::fread (&size, 4, 1, f) != 1)
                break;

            const long body = std::ftell (f);

            if (std::memcmp (id, "fmt ", 4) == 0)
            {
                std::uint16_t fmt = 0, chans = 0, blockAlign = 0, bps = 0;
                std::uint32_t sr = 0, bytesPerSec = 0;
                // wFormatTag, nChannels, nSamplesPerSec, nAvgBytesPerSec, nBlockAlign,
                // wBitsPerSample: the average-bytes field is four bytes and skipping it
                // shifts every field after it
                if (std::fread (&fmt, 2, 1, f) == 1 && std::fread (&chans, 2, 1, f) == 1
                    && std::fread (&sr, 4, 1, f) == 1 && std::fread (&bytesPerSec, 4, 1, f) == 1
                    && std::fread (&blockAlign, 2, 1, f) == 1
                    && std::fread (&bps, 2, 1, f) == 1)
                {
                    format = fmt;
                    channels = chans;
                    bits = bps;
                    rate = (double) sr;
                }
            }
            else if (std::memcmp (id, "data", 4) == 0)
            {
                dataOffset = body;
                dataSize = size;
            }

            if (std::fseek (f, body + (long) size + (long) (size & 1), SEEK_SET) != 0)
                break;
        }

        if (dataOffset < 0 || channels <= 0 || bits <= 0 || rate <= 0.0)
        {
            std::fclose (f);
            return false;
        }

        const int bytesPerSample = bits / 8;
        const std::uint32_t frames = dataSize / (std::uint32_t) (bytesPerSample * channels);
        if (frames == 0)
        {
            std::fclose (f);
            return false;
        }

        std::vector<unsigned char> raw ((size_t) dataSize);
        std::fseek (f, dataOffset, SEEK_SET);
        const auto got = std::fread (raw.data(), 1, raw.size(), f);
        std::fclose (f);

        if (got != raw.size())
            return false;

        out.assign ((size_t) channels, std::vector<float> ((size_t) frames));

        const bool isFloat = format == 3;

        for (std::uint32_t i = 0; i < frames; ++i)
            for (int c = 0; c < channels; ++c)
            {
                const unsigned char* p = &raw[((size_t) i * (size_t) channels + (size_t) c) * (size_t) bytesPerSample];
                float v = 0.0f;

                if (isFloat && bits == 32)
                {
                    float fv = 0.0f;
                    std::memcpy (&fv, p, 4);
                    v = fv;
                }
                else if (bits == 16)
                {
                    std::int16_t sv = 0;
                    std::memcpy (&sv, p, 2);
                    v = (float) sv / 32768.0f;
                }
                else if (bits == 24)
                {
                    const std::int32_t sv = (std::int32_t) ((p[2] << 24) | (p[1] << 16) | (p[0] << 8)) >> 8;
                    v = (float) sv / 8388608.0f;
                }
                else if (bits == 32)
                {
                    std::int32_t sv = 0;
                    std::memcpy (&sv, p, 4);
                    v = (float) ((double) sv / 2147483648.0);
                }
                else
                {
                    return false;
                }

                out[(size_t) c][(size_t) i] = v;
            }

        return ! out.empty() && ! out[0].empty();
    }

    // a value, not a pointer into one shared buffer: two calls in one printf would
    // otherwise both print the second answer
    std::string noteName (float midi)
    {
        static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int n = (int) std::lround (midi);
        char buf[16];
        std::snprintf (buf, sizeof (buf), "%s%d", names[((n % 12) + 12) % 12], n / 12 - 1);
        return std::string (buf);
    }
}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage: range-cli <file.wav> [more.wav ...]\n");
        return 1;
    }

    for (int i = 1; i < argc; ++i)
    {
        std::vector<std::vector<float>> audio;
        double rate = 0.0;

        if (! readWav (argv[i], audio, rate))
        {
            std::printf ("%-40s could not be read as 16-bit wav\n", argv[i]);
            continue;
        }

        const auto r = frts::measureRange (audio, rate);
        const double voicedShare = r.totalFrames > 0 ? (double) r.voicedFrames / (double) r.totalFrames : 0.0;

        // the shape of the ends, so a floor can be argued about with numbers
        {
            const double total = std::accumulate (r.hist.begin(), r.hist.end(), 0.0);
            std::printf ("  hist:");
            for (int i = 0; i < 128; ++i)
            {
                const double share = total > 0.0 ? 100.0 * r.hist[(size_t) i] / total : 0.0;
                if (share >= 0.2)
                    std::printf (" %s=%.1f%%", noteName ((float) i).c_str(), share);
            }
            std::printf ("\n");
        }

        const auto low = noteName (r.lowMidi), high = noteName (r.highMidi);
        const auto wlo = noteName (r.tessituraLow), whi = noteName (r.tessituraHigh);

        std::printf ("%-40s %s low %s (%.0f) high %s (%.0f) weight %s..%s voiced %.0f%% conf %.2f\n",
                     argv[i], frts::rangeIsUnreadable (r) ? "UNREADABLE" : "read",
                     low.c_str(), r.lowMidi, high.c_str(), r.highMidi, wlo.c_str(), whi.c_str(),
                     100.0 * voicedShare, r.meanConfidence);
    }

    return 0;
}
