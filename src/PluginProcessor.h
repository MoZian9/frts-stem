#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "dsp/TempoKey.h"
#include <atomic>
#include <vector>
#include <thread>

namespace frts
{
class Processor : public juce::AudioProcessor
{
public:
    Processor();
    ~Processor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "FRTS Stem"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- the loaded beat -------------------------------------------------
    void loadFile (const juce::File& file);
    juce::String loadedName() const { return fileName; }
    juce::String loadedMeta() const;
    double loadedSeconds() const;
    bool   hasAudio() const { return audio.getNumSamples() > 0; }

    // no separator in this build: the four rows are drawn only when this is true
    bool   hasStems() const { return false; }

    // preview playback of the loaded file through the plugin output
    void togglePlay();
    bool   isPlaying() const { return playing.load(); }
    double playPosition() const;

    const std::vector<float>& getPeaks() const { return peaks; }

    Analysis getAnalysis() const { return analysis; }
    bool     isAnalysing() const { return analysing.load(); }

    // theme: 0 = follow the system, 1 = dark, 2 = light
    std::atomic<int> themeChoice { 0 };
    std::atomic<int> activeTab { 0 };

    static constexpr const char* version = "1.0.0";

private:
    void analyseAsync();

    juce::AudioFormatManager formats;
    juce::AudioBuffer<float> audio;
    double audioRate = 44100.0;
    juce::String fileName;

    std::vector<float> peaks;
    std::atomic<bool> playing { false };
    std::atomic<juce::int64> playPos { 0 };

    Analysis analysis;
    std::atomic<bool> analysing { false };
    std::unique_ptr<std::thread> worker;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
}
