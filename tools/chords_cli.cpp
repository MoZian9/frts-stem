// Runs the plugin's chord detector over one file and prints the chords.
// Used by the chords-eval job; the detector itself is src/dsp/Chords.cpp, the
// same code the plugin runs.
#include "dsp/Chords.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace
{
struct Wav
{
    std::vector<std::vector<float>> channels;
    double rate = 44100.0;
};

// Just enough of the format for what the job feeds it: PCM 16 or 24, or float 32,
// which is what the dataset ships.
bool readWav (const char* path, Wav& out)
{
    FILE* f = std::fopen (path, "rb");
    if (f == nullptr) return false;

    char riff[12];
    if (std::fread (riff, 1, 12, f) != 12 || std::memcmp (riff, "RIFF", 4) != 0 || std::memcmp (riff + 8, "WAVE", 4) != 0)
    {
        std::fclose (f);
        return false;
    }

    int channels = 0, bits = 0, format = 0;
    long dataAt = 0, dataSize = 0;

    while (true)
    {
        char id[4], size[4];
        if (std::fread (id, 1, 4, f) != 4 || std::fread (size, 1, 4, f) != 4) break;

        long len = (long) (unsigned char) size[0] | ((long) (unsigned char) size[1] << 8)
                 | ((long) (unsigned char) size[2] << 16) | ((long) (unsigned char) size[3] << 24);

        if (std::memcmp (id, "fmt ", 4) == 0)
        {
            unsigned char fmt[40] = {0};
            const long take = len < 40 ? len : 40;
            if (std::fread (fmt, 1, (size_t) take, f) != (size_t) take) break;
            format = fmt[0] | (fmt[1] << 8);
            channels = fmt[2] | (fmt[3] << 8);
            out.rate = (double) ((unsigned) fmt[4] | ((unsigned) fmt[5] << 8) | ((unsigned) fmt[6] << 16) | ((unsigned) fmt[7] << 24));
            bits = fmt[14] | (fmt[15] << 8);
            if (len > take) std::fseek (f, len - take, SEEK_CUR);
        }
        else if (std::memcmp (id, "data", 4) == 0)
        {
            dataAt = std::ftell (f);
            dataSize = len;
            break;
        }
        else
        {
            std::fseek (f, len, SEEK_CUR);
        }
    }

    if (dataAt == 0 || channels <= 0 || bits <= 0)
    {
        std::fclose (f);
        return false;
    }

    const int bytes = bits / 8;
    const long frames = dataSize / (bytes * channels);
    std::vector<unsigned char> raw ((size_t) dataSize);
    std::fseek (f, dataAt, SEEK_SET);
    const size_t got = std::fread (raw.data(), 1, raw.size(), f);
    std::fclose (f);

    if (got < (size_t) dataSize)
        return false;

    out.channels.assign ((size_t) channels, std::vector<float> ((size_t) frames, 0.0f));

    for (long i = 0; i < frames; ++i)
    {
        for (int c = 0; c < channels; ++c)
        {
            const size_t at = (size_t) ((i * channels + c) * bytes);
            float v = 0.0f;

            if (format == 3 && bits == 32)
            {
                float fv;
                std::memcpy (&fv, raw.data() + at, 4);
                v = fv;
            }
            else if (bits == 16)
            {
                short sv;
                std::memcpy (&sv, raw.data() + at, 2);
                v = (float) sv / 32768.0f;
            }
            else if (bits == 24)
            {
                const int sv = (int) ((unsigned) raw[at] << 8 | (unsigned) raw[at + 1] << 16 | (unsigned) raw[at + 2] << 24) >> 8;
                v = (float) sv / 8388608.0f;
            }
            else if (bits == 32)
            {
                int sv;
                std::memcpy (&sv, raw.data() + at, 4);
                v = (float) ((double) sv / 2147483648.0);
            }

            out.channels[(size_t) c][(size_t) i] = v;
        }
    }

    return true;
}
}

int main (int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf (stderr, "usage: chords_cli <audio.wav> <bpm>\n");
        return 2;
    }

    Wav wav;
    if (! readWav (argv[1], wav) || wav.channels.empty())
    {
        std::fprintf (stderr, "cannot read %s\n", argv[1]);
        return 1;
    }

    const double bpm = std::atof (argv[2]);

    // one stage at a time against the baseline, so a change is measured rather
    // than bundled: "baseline" is everything off, "all" is everything on
    frts::ChordOptions options;
    const std::string variant = argc > 3 ? argv[3] : "all";

    // the key, when the caller knows it and the variant asks for it
    const bool wantsKey = variant == "keyed" || variant == "keyed_tuning";
    if (wantsKey && argc > 5 && std::atoi (argv[4]) >= 0)
    {
        options.keyRoot = std::atoi (argv[4]);
        options.keyMinor = std::atoi (argv[5]) != 0;
    }

    options.sevenths = variant == "all" || variant == "sevenths";
    options.bass     = variant == "all" || variant == "bass";
    options.tuning   = variant == "all" || variant == "tuning";
    options.median   = variant == "all" || variant == "median";
    if (variant == "baseline") { options = {}; options.sevenths = false; options.bass = false; options.tuning = false; options.median = false; }

    for (const auto& c : frts::detectChords (wav.channels, wav.rate, bpm, options))
    {
        const char* seventh = c.seventh == 1 ? "7" : (c.seventh == 2 ? "m7" : (c.seventh == 3 ? "maj7" : ""));
        std::printf ("%s%s%s %.3f %.3f\n", frts::chordRootName (c.root),
                     c.minor ? "m" : "", seventh, c.start, c.end);
    }

    return 0;
}
