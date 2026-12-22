// Paint the real editor into PNGs, one per tab.
//
// Not a mockup and not a drawing: this constructs the same Processor and the same
// Editor the plugin ships, asks JUCE to snapshot the component at its real size,
// and writes the image. If a control is misplaced in the build, it is misplaced
// here too, which is the point.

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;

    const juce::File outDir (argc > 1 ? juce::String (argv[1]) : juce::String ("shots"));
    outDir.createDirectory();

    frts::Processor proc;
    proc.prepareToPlay (44100.0, 512);

    const char* names[3] = { "tab0-separation", "tab1-melody", "tab2-matching" };

    {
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
