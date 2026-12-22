// Paint the real editor into PNGs, one per tab.
//
// Not a mockup and not a drawing: this constructs the same Processor and the same
// Editor the plugin ships, asks JUCE to snapshot the component at its real size,
// and writes the image. If a control is misplaced in the build, it is misplaced
// here too, which is the point.

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

namespace
{
    // A short sung line, so the range strip has something real to draw instead of
    // its empty state. Sixteen-bit stereo, the same thing a dropped file would be.
    juce::File makeLine (const juce::File& dir, const juce::String& name,
                         double lowMidi, double highMidi, double seconds)
    {
        const double sr = 44100.0;
        const int n = (int) (seconds * sr);
        juce::AudioBuffer<float> buf (2, n);
        buf.clear();

        double phase = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double u = (double) i / (double) n;
            const double midi = lowMidi + (highMidi - lowMidi) * u + 0.2 * std::sin (2.0 * 3.14159265 * 5.0 * i / sr);
            const double hz = 440.0 * std::pow (2.0, (midi - 69.0) / 12.0);
            phase += 2.0 * 3.14159265 * hz / sr;
            const auto v = (float) (0.4 * std::sin (phase) + 0.15 * std::sin (2.0 * phase));
            buf.setSample (0, i, v);
            buf.setSample (1, i, v);
        }

        const auto file = dir.getChildFile (name);
        file.deleteFile();

        juce::WavAudioFormat wav;
        if (auto stream = std::unique_ptr<juce::FileOutputStream> (file.createOutputStream()))
            if (auto* writer = wav.createWriterFor (stream.get(), sr, 2, 16, {}, 0))
            {
                stream.release();
                writer->writeFromAudioSampleBuffer (buf, 0, n);
                delete writer;
            }

        return file;
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;

    const juce::File outDir (argc > 1 ? juce::String (argv[1]) : juce::String ("shots"));
    outDir.createDirectory();

    frts::Processor proc;
    proc.prepareToPlay (44100.0, 512);

    const char* names[3] = { "tab0-separation", "tab1-melody", "tab2-matching" };

    {
        // a singer and a melody, so the windows show their filled states
        const auto singer = makeLine (outDir, "singer.wav", 45.0, 64.0, 6.0);
        const auto melody = makeLine (outDir, "melody.wav", 52.0, 60.0, 6.0);

        proc.loadMatchFile (frts::Processor::matchVocal, singer);
        proc.loadMatchFile (frts::Processor::matchMelody, melody);
        proc.loadMelody (melody);
        juce::Thread::sleep (1200);

        frts::Editor editor (proc);
        editor.setSize (960, 600);

        juce::PNGImageFormat png;

        for (int tab = 0; tab < 3; ++tab)
        {
            proc.activeTab = tab;
            editor.resized();

            const auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
            if (! image.isValid())
            {
                std::printf ("tab %d produced no image\n", tab);
                continue;
            }

            const auto file = outDir.getChildFile (juce::String (names[tab]) + ".png");
            file.deleteFile();

            if (auto stream = std::unique_ptr<juce::FileOutputStream> (file.createOutputStream()))
            {
                png.writeImageToStream (image, *stream);
                std::printf ("%s  %d x %d  %lld bytes\n", file.getFileName().toRawUTF8(),
                             image.getWidth(), image.getHeight(), (long long) file.getSize());
            }
        }
    }

    return 0;
}
