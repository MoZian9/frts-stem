// Prove the standalone never passes its input through.
//
// The application hosts the same processor the plugin does, but it is a player:
// what arrives from the sound card is not what should leave it. This feeds a tone
// through the processor in standalone mode and fails if any of it comes out.

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    frts::Processor proc;
    proc.prepareToPlay (44100.0, 512);
    proc.forceStandaloneForTest = true;

    juce::AudioBuffer<float> buffer (2, 512);

    double worst = 0.0;

    for (int block = 0; block < 64; ++block)
    {
        // a loud tone on both channels, the way an input bus would arrive
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto v = (float) (0.5 * std::sin (2.0 * 3.14159265 * 440.0 * (double) (block * 512 + i) / 44100.0));
            buffer.setSample (0, i, v);
            buffer.setSample (1, i, v);
        }

        juce::MidiBuffer midi;
        proc.processBlock (buffer, midi);

        worst = juce::jmax (worst, (double) buffer.getMagnitude (0, buffer.getNumSamples()));
    }

    std::printf ("standalone pass-through: loudest sample out %.6f\n", worst);

    proc.releaseResources();
    std::fflush (nullptr);

    if (worst > 1.0e-6)
    {
        std::printf ("FAIL: the standalone passed its input through\n");
        std::_Exit (1);
    }

    std::printf ("PASS: the standalone output is silent when nothing is playing\n");
    std::_Exit (0);
}
