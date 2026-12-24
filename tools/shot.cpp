// Paint the real editor into PNGs, one per tab.
//
// Not a mockup and not a drawing: this constructs the same Processor and the same
// Editor the plugin ships, asks JUCE to snapshot the component at its real size,
// and writes the image. If a control is misplaced in the build, it is misplaced
// here too, which is the point.

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "ui/MelodyPanel.h"
#include "PluginProcessor.h"

namespace
{
    // A short sung line, so the range strip has something real to draw instead of
    // its empty state. Sixteen-bit stereo, the same thing a dropped file would be.
    // An arpeggio over Am F C G, one note at a time: it has a key, a lowest note
    // and a highest note, so the window has something honest to show rather than a
    // glide that no key detector can name.
    juce::File makeLine (const juce::File& dir, const juce::String& name,
                         double lowMidi, double highMidi, double seconds)
    {
        const double sr = 44100.0;
        const int n = (int) (seconds * sr);
        juce::AudioBuffer<float> buf (2, n);
        buf.clear();

        const int chords[4][3] = { { 9, 0, 4 }, { 5, 9, 0 }, { 0, 4, 7 }, { 7, 11, 2 } };
        const double noteLen = seconds / 16.0;
        const int noteSamples = (int) (noteLen * sr);

        for (int i = 0; i < n; ++i)
        {
            const int step = i / juce::jmax (1, noteSamples);
            const int chordIndex = (step / 4) % 4;
            const int toneIndex = step % 3;
            double midi = 48.0 + chords[chordIndex][toneIndex];
            while (midi < lowMidi) midi += 12.0;
            while (midi > highMidi) midi -= 12.0;

            const double hz = 440.0 * std::pow (2.0, (midi - 69.0) / 12.0);
            const double t = (double) (i % juce::jmax (1, noteSamples)) / sr;
            const double env = std::min (1.0, std::min (t / 0.01, (noteLen - t) / 0.05));
            const double phase = 2.0 * 3.14159265 * hz * t;
            const auto v = (float) (env * (0.4 * std::sin (phase) + 0.12 * std::sin (2.0 * phase)));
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

        // The test line has no detected tempo or key, so the window would show its
        // empty states. These two are set here, deliberately, so the snapshot shows
        // a filled row; they are not a measurement and the report says so.
        // Wait for the real analysis rather than setting values by hand: the point
        // of the snapshot is to show what the build works out. The message loop has
        // to be pumped while waiting, because the work that fills the cells is
        // dispatched through it, and a snapshot taken without pumping shows the
        // empty states of a window that simply had not been given a chance to fill.
        auto* mm = juce::MessageManager::getInstance();
        for (int i = 0; i < 300; ++i)
        {
            mm->runDispatchLoopUntil (100);
            if (proc.getAnalysis().valid && proc.melodySourceRoot() >= 0)
                break;
        }

        mm->runDispatchLoopUntil (300);

        std::printf ("melody: bpm %.2f source %.2f root %d minor %d semis %d\n",
                     proc.melodyBpm(), proc.melodySourceBpm(), proc.melodySourceRoot(),
                     (int) proc.melodySourceMinor(), proc.melodySemitones());
        std::printf ("track: valid %d bpm %.2f key %d\n",
                     (int) proc.getAnalysis().valid, proc.getAnalysis().bpm, proc.getAnalysis().keyIndex);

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

        // Split with a track in it: the field that says «No file loaded» when it is
        // empty has a name, a length and a clear button when it is not, and that is
        // the state he sees a second after he drops a beat on it.
        {
            const auto beat = makeLine (outDir, "beat.wav", 45.0, 67.0, 8.0);
            proc.loadFile (beat);

            // wait for the real reading rather than a fixed pause: a shot taken too
            // early shows the empty cells of a window that had not been given time
            int waited = 0;
            for (; waited < 900; ++waited)
            {
                mm->runDispatchLoopUntil (100);
                if (proc.getAnalysis().valid)
                    break;
            }

            std::printf ("loaded shot: analysis valid %d after %.1f s, bpm %.2f, key %d, analysing %d\n",
                         (int) proc.getAnalysis().valid, waited * 0.1,
                         proc.getAnalysis().bpm, proc.getAnalysis().keyIndex,
                         (int) proc.isAnalysing());

            proc.activeTab = 0;
            editor.resized();

            const auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
            const auto file = outDir.getChildFile ("tab0-loaded.png");
            file.deleteFile();

            if (auto stream = std::unique_ptr<juce::FileOutputStream> (file.createOutputStream()))
            {
                png.writeImageToStream (image, *stream);
                std::printf ("%s  %d x %d  %lld bytes\n", file.getFileName().toRawUTF8(),
                             image.getWidth(), image.getHeight(), (long long) file.getSize());
            }
        }

        // The panel behind the cherry, open: it must not dim the window and must
        // not sit on top of the cards.
        {
            editor.setInfoOpenForTest (true);
            editor.resized();

            const auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
            const auto file = outDir.getChildFile ("info-panel.png");
            file.deleteFile();

            if (auto stream = std::unique_ptr<juce::FileOutputStream> (file.createOutputStream()))
            {
                png.writeImageToStream (image, *stream);
                std::printf ("%s  %d x %d  %lld bytes\n", file.getFileName().toRawUTF8(),
                             image.getWidth(), image.getHeight(), (long long) file.getSize());
            }

            editor.setInfoOpenForTest (false);
        }

        // Melody with a change applied, so the status line and its arrow are seen
        // in pixels rather than assumed to paint. The press goes through the
        // panel's own nudge, because that is what writes the line.
        {
            proc.activeTab = 1;
            editor.resized();

            frts::MelodyPanel* panel = nullptr;
            for (auto* child : editor.getChildren())
                if (auto* p = dynamic_cast<frts::MelodyPanel*> (child))
                    panel = p;

            if (panel != nullptr)
                panel->nudge (1);

            for (int i = 0; i < 40; ++i)
                mm->runDispatchLoopUntil (100);

            editor.resized();

            const auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
            const auto file = outDir.getChildFile ("tab1-status.png");
            file.deleteFile();

            if (auto stream = std::unique_ptr<juce::FileOutputStream> (file.createOutputStream()))
            {
                png.writeImageToStream (image, *stream);
                std::printf ("%s  %d x %d  %lld bytes\n", file.getFileName().toRawUTF8(),
                             image.getWidth(), image.getHeight(), (long long) file.getSize());
            }

            proc.setMelodySemitones (0);
        }

    }

    // The processor owns worker threads and a model runtime; letting static
    // destructors run after those have been torn down is what made this tool exit
    // non-zero after it had already written every image.
    proc.releaseResources();
    std::fflush (nullptr);
    std::_Exit (0);
}
