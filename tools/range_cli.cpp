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

        int channels = 0, bits = 0;
        rate = 0.0;
        std::vector<float> data;

        while (true)
        {
            char id[4] {};
            std::uint32_t size = 0;
            if (std::fread (id, 1, 4, f) != 4 || std::fread (&size, 4, 1, f) != 1)
                break;

            if (std::memcmp (id, "fmt ", 4) == 0)
            {
                std::uint16_t format = 0, chans = 0, blockAlign = 0;
                std::uint32_t sr = 0;
                std::uint16_t bps = 0;
                if (std::fread (&format, 2, 1, f) != 1 || std::fread (&chans, 2, 1, f) != 1
                    || std::fread (&sr, 4, 1, f) != 1 || std::fread (&blockAlign, 2, 1, f) != 1
                    || std::fread (&bps, 2, 1, f) != 1)
                    break;

                channels = chans;
                bits = bps;
                rate = (double) sr;

                if (size > 16)
                    std::fseek (f, (long) (size - 16), SEEK_CUR);
            }
            else if (std::memcmp (id, "data", 4) == 0)
            {
                if (channels <= 0 || bits != 16)
                {
                    std::fclose (f);
                    return false;
                }

                const std::uint32_t frames = size / (std::uint32_t) (2 * channels);
                data.resize ((size_t) frames * (size_t) channels);

                if (std::fread (data.data(), 2, data.size(), f) != data.size())
                    break;

                out.assign ((size_t) channels, std::vector<float> ((size_t) frames));
                for (std::uint32_t i = 0; i < frames; ++i)
                    for (int c = 0; c < channels; ++c)
                    {
                        std::int16_t v = 0;
                        std::memcpy (&v, &data[(size_t) i * (size_t) channels + (size_t) c], 2);
                        out[(size_t) c][(size_t) i] = (float) v / 32768.0f;
                    }

                std::fclose (f);
                return ! out.empty() && ! out[0].empty();
            }
            else
            {
                std::fseek (f, (long) size + (long) (size & 1), SEEK_CUR);
            }
        }

        std::fclose (f);
        return false;
    }

    const char* noteName (float midi)
    {
        static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int n = (int) std::lround (midi);
        static char buf[16];
        std::snprintf (buf, sizeof (buf), "%s%d", names[((n % 12) + 12) % 12], n / 12 - 1);
        return buf;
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

        std::printf ("%-40s %s low %s (%.0f) high %s (%.0f) weight %s..%s voiced %.0f%% conf %.2f\n",
                     argv[i], frts::rangeIsUnreadable (r) ? "UNREADABLE" : "read",
                     noteName (r.lowMidi), r.lowMidi, noteName (r.highMidi), r.highMidi,
                     noteName (r.tessituraLow), noteName (r.tessituraHigh),
                     100.0 * voicedShare, r.meanConfidence);
    }

    return 0;
}
