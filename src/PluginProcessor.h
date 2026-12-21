#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "dsp/TempoKey.h"
#include "dsp/Separator.h"
#include "update/Updater.h"
#include <array>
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
    double rate() const { return audioRate; }
    double loadedSeconds() const;
    bool   hasAudio() const { return audio.getNumSamples() > 0; }

    // separation state: the four rows are drawn only when this says ready
    enum StemState { noStems = 0, separatingStems = 1, stemsReady = 2, stemsFailed = 3 };

    int   stemsState() const { return stemState.load(); }
    float separationProgress() const { return stemProgress.load(); }
    bool  hasStems() const { return stemState.load() == stemsReady; }

    const juce::AudioBuffer<float>& stemBuffer (int i) const { return stems[(size_t) juce::jlimit (0, 3, i)]; }
    const std::vector<float>& stemPeaks (int i) const { return stemPk[(size_t) juce::jlimit (0, 3, i)]; }
    juce::String separationError() const;

    void startSeparation();
    void cancelSeparation();
    juce::File modelFile() const;

    // preview playback of the loaded file through the plugin output
    void togglePlay (int stemIndex = -1);   // -1 = the loaded mix, 0..3 = a stem
    int  previewStem() const { return preview.load(); }
    bool   isPlaying() const { return playing.load(); }
    double playPosition() const;

    const std::vector<float>& getPeaks() const { return peaks; }

    Analysis getAnalysis() const { return analysis; }
    bool     isAnalysing() const { return analysing.load(); }

    // theme: 0 = follow the system, 1 = dark, 2 = light
    std::atomic<int> themeChoice { 0 };
    std::atomic<int> activeTab { 0 };

    // ---- updates ---------------------------------------------------------
    enum UpdateState { updateIdle = 0, updateAvailable = 1, updateDownloading = 2,
                       updateDownloaded = 3, updateFailed = 4 };

    int updateState() const { return upState.load(); }
    float updateProgress() const { return upProgress.load(); }
    juce::String updateVersion() const;
    juce::String updateNote() const;
    void startUpdateDownload();
    void checkForUpdate();
    void dismissUpdate() { upState = updateIdle; }

    static constexpr const char* version = "1.1.0";

private:
    void analyseAsync();

    juce::AudioFormatManager formats;
    juce::AudioBuffer<float> audio;
    double audioRate = 44100.0;
    juce::String fileName;

    std::vector<float> peaks;

    std::array<juce::AudioBuffer<float>, StemSeparator::numStems> stems;
    std::array<std::vector<float>, StemSeparator::numStems> stemPk;
    std::atomic<int> stemState { noStems };
    std::atomic<float> stemProgress { 0.0f };
    std::atomic<bool> stemCancel { false };
    std::unique_ptr<std::thread> sepWorker;
    juce::String stemError;

    std::atomic<int> upState { updateIdle };
    std::atomic<float> upProgress { 0.0f };
    std::atomic<bool> upStop { false };
    std::unique_ptr<std::thread> upWorker;
    mutable juce::CriticalSection upLock;
    Updater::Manifest upManifest;
    juce::String upNote;
    std::atomic<bool> playing { false };
    std::atomic<juce::int64> playPos { 0 };
    std::atomic<int> preview { -1 };

    Analysis analysis;
    std::atomic<bool> analysing { false };
    std::unique_ptr<std::thread> worker;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
}
