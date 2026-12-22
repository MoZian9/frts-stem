#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "dsp/TempoKey.h"
#include "dsp/Separator.h"
#include "dsp/Transposer.h"
#include "dsp/Match.h"
#include "dsp/Range.h"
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

    const juce::String getName() const override { return "Bimbo Stem"; }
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

    // the longest file that is loaded and separated in one go
    static constexpr double maxSeconds = 600.0;
    // the longest take that can be recorded from the host
    static constexpr double maxCaptureSeconds = 180.0;

    // ---- the loaded beat -------------------------------------------------
    void loadFile (const juce::File& file);
    void clearAll();     // forget the loaded track and everything made from it
    void resetAll();     // everything back to a fresh insert, settings included
    juce::String loadedName() const { return fileName; }
    juce::String loadedMeta() const;
    double rate() const { return audioRate; }
    double loadedSeconds() const;
    bool   hasAudio() const { return audio.getNumSamples() > 0; }
    bool   wasTruncated() const { return truncated.load(); }

    // ---- recording the host's own output ---------------------------------
    // Captures whatever arrives on the input bus while armed, up to
    // maxCaptureSeconds. Everything is allocated on the message thread when
    // recording starts, so the audio thread only ever writes into memory it
    // already owns.
    void startCapture();
    void stopCapture();                 // message thread: turns the take into the loaded beat
    bool isCapturing() const { return capturing.load(); }
    bool captureIsFull() const { return captureFull.load(); }
    double captureSeconds() const;

    // ---- separation ------------------------------------------------------
    enum StemState { noStems = 0, separatingStems = 1, stemsReady = 2, stemsFailed = 3 };

    int   stemsState() const { return stemState.load(); }
    float separationProgress() const { return stemProgress.load(); }
    bool  hasStems() const { return stemState.load() == stemsReady; }

    bool  copyStem (int i, juce::AudioBuffer<float>& dest) const;
    void  copyStemPeaks (int i, std::vector<float>& dest) const;
    double stemSeconds (int i) const;
    int stemFileChannels (int i);            // width of the file on disk, 0 if not written yet
    juce::String separationError() const;

    // mono/stereo per row: vocals and bass start mono, drums and other stereo
    bool stemWidthAllowed() const { return sourceChannels.load() > 1; }
    bool stemMono (int i) const { return monoStem[(size_t) juce::jlimit (0, 3, i)].load(); }
    void setStemMono (int i, bool mono);

    // monitoring only: these never touch the WAV written for the host
    bool  stemMuted (int i) const { return stemMute[(size_t) juce::jlimit (0, 3, i)].load(); }
    void  setStemMuted (int i, bool m) { stemMute[(size_t) juce::jlimit (0, 3, i)] = m; }
    float stemGain (int i) const { return stemGainDb[(size_t) juce::jlimit (0, 3, i)].load(); }
    void  setStemGain (int i, float g) { stemGainDb[(size_t) juce::jlimit (0, 3, i)] = juce::jlimit (0.0f, 1.5f, g); }

    // A WAV of that stem on disk, ready to drag into the host. Written once
    // after separation, rewritten only if the mono/stereo choice changed.
    juce::File stemWavFile (int i);
    bool saveStemTo (int i, const juce::File& dest);

    void ensureWorkForTab (int tab);   // run the work the chosen tab stands for
    void startSeparation();
    void cancelSeparation();
    juce::File modelFile() const;

    // ---- preview playback -------------------------------------------------
    void togglePlay (int stemIndex = -1);   // -1 = the loaded mix, 0..3 = a stem
    int  previewStem() const { return preview.load(); }
    bool   isPlaying() const { return playing.load(); }
    double playPosition() const;

    const std::vector<float>& getPeaks() const { return peaks; }

    Analysis getAnalysis() const;

    // a correction he makes by hand outranks the estimators, and it is what the
    // window shows and what the stems carry
    void nudgeTempo (bool doubleIt);
    void toggleRelativeKey();
    bool tempoCorrected() const { return tempoScale.load() != 1.0; }
    bool keyCorrected() const { return keyShift.load() != 0; }
    // with no file there is nothing to analyse, so the window never says it is
    // working on something that is not there
    bool     isAnalysing() const { return analysing.load() && hasAudio(); }

    // theme: 0 = follow the system, 1 = dark, 2 = light
    std::atomic<int> themeChoice { 0 };
    std::atomic<int> activeTab { 0 };
    std::atomic<int> sourceChannels { 2 };   // width of the loaded file: 1 or 2

    // ---- updates ----------------------------------------------------------
    enum UpdateState { updateIdle = 0, updateAvailable = 1, updateDownloading = 2,
                       updateDownloaded = 3, updateInstalling = 4, updateFailed = 5,
                       updateCurrent = 6, updateChecking = 7 };

    int updateState() const { return upState.load(); }
    float updateProgress() const { return upProgress.load(); }
    juce::String updateVersion() const;
    juce::String updateNote() const;
    void startUpdateDownload();
    void startUpdateInstall();
    void checkForUpdate();
    // the button asks the worker to check, so the window never waits on the network
    void requestUpdateCheck();
    void dismissUpdate() { upState = updateIdle; }

    // ---- the melody section ----------------------------------------------
    // A second, independent workspace: one melody of its own, moved to any key and
    // any tempo. It shares nothing with the separation above except the models.
    bool loadMelody (const juce::File& file);
    bool loadMelodyFromStem (int stemIndex);      // a stem dragged in from the window
    void clearMelody();
    bool hasMelody() const;
    juce::String melodyName() const { return melName; }
    double melodySeconds() const;

    int    melodySourceRoot() const { return melSourceRoot.load(); }    // -1 until known
    bool   melodySourceMinor() const { return melSourceMinor.load(); }
    double melodySourceBpm() const { return melSourceBpm.load(); }
    // the type the audio actually has: transposing moves the tonic, it does not
    // turn a minor melody into a major one, so the readout never claims a change
    // the transposition cannot make
    bool   melodyTargetMinor() const { return melSourceMinor.load(); }

    int  melodySemitones() const { return melSemitones.load(); }
    void setMelodySemitones (int semitones);            // any interval, either way
    int  melodyTargetRoot() const;                      // where the tonic has moved to
    void setMelodyTargetKey (int root, bool minor);     // works back to the interval

    double melodyBpm() const { return melTargetBpm.load(); }
    void   setMelodyBpm (double bpm);                   // typed or nudged

    bool melodyRendering() const { return melRendering.load(); }
    const std::vector<float>& melodyPeaks() const { return melPeaks; }
    juce::File melodyWavFile();                         // the rendered melody, for a drag-out
    bool saveMelodyTo (const juce::File& dest);         // the same file, kept where he wants it
    juce::String melodyFileName() const;                // name + key + tempo, so two versions differ

    void   toggleMelodyPlay();
    bool   melodyPlaying() const { return melPlaying.load(); }
    double melodyPlayPosition() const;

    // the standalone application is a player, not an insert: what arrives from the
    // sound card is never sent back out of it
    bool runningStandalone() const
    {
        return forceStandaloneForTest.load() || juce::JUCEApplicationBase::isStandaloneApp();
    }

    std::atomic<bool> forceStandaloneForTest { false };

    // ---- matching: a vocal and a melody, either moved to the other ----------
    enum MatchSide { matchVocal = 0, matchMelody = 1 };

    bool loadMatchFile (int side, const juce::File& file);
    void clearMatch (int side);
    bool hasMatch (int side) const;
    juce::String matchName (int side) const;
    double matchSeconds (int side) const;
    const std::vector<float>& matchPeaks (int side) const;

    // where the melody sits, and where the singer sits, in midi notes
    frts::RangeInfo melodyRange() const;
    frts::RangeInfo singerRange() const;

    int  matchDirection() const { return matchDir.load(); }   // 0 = vocal moves, 1 = melody moves
    void setMatchDirection (int dir);

    int  matchSemitones (int side) const;
    void setMatchSemitones (int side, int semitones);

    int    matchNeeded() const { return matchNeeds.load(); }
    double matchFit() const { return matchFitValue.load(); }
    void   refreshMatch();

    juce::File matchWavFile (int side);       // the side as it stands, moved
    bool saveMatchTo (int side, const juce::File& dest);
    juce::String matchFileName (int side) const;

    // tempo and key again, from the audio already loaded: no separation, no stems
    void reanalyse();

    // the version this build actually reports, from the same macro the module
    // resource carries, so a check can never compare against a stale literal
    static constexpr const char* version = FRTS_VERSION;

private:
    void analyseAsync();
    void exportStemToDisk (int i, bool mono);
    void trimToLimit();

    juce::AudioFormatManager formats;
    juce::AudioBuffer<float> audio;
    double audioRate = 44100.0;
    juce::String fileName;
    std::atomic<bool> truncated { false };

    std::vector<float> peaks;

    // the four stems, and the lock that keeps the audio thread out while they change
    mutable juce::CriticalSection stemLock;
    std::array<juce::AudioBuffer<float>, StemSeparator::numStems> stems;
    std::array<std::vector<float>, StemSeparator::numStems> stemPk;
    std::array<double, StemSeparator::numStems> stemSecs {};
    std::atomic<int> stemState { noStems };
    std::atomic<float> stemProgress { 0.0f };
    std::atomic<bool> stemCancel { false };
    std::unique_ptr<std::thread> sepWorker;
    juce::String stemError;

    std::array<std::atomic<bool>, StemSeparator::numStems> monoStem;
    std::array<std::atomic<bool>, StemSeparator::numStems> stemMute;
    std::array<std::atomic<float>, StemSeparator::numStems> stemGainDb;
    std::array<juce::File, StemSeparator::numStems> stemWav;
    std::array<std::atomic<bool>, StemSeparator::numStems> stemWavMono;

    // recording
    juce::AudioBuffer<float> recBuf;
    std::atomic<juce::int64> recWrite { 0 };
    std::atomic<bool> capturing { false };
    std::atomic<bool> captureFull { false };

    // updates
    std::atomic<int> upState { updateIdle };
    std::atomic<float> upProgress { 0.0f };
    std::atomic<bool> upStop { false };
    std::atomic<bool> upCheckRequest { false };
    std::atomic<bool> upNotified { false };   // one notification per version found
    std::unique_ptr<std::thread> upWorker;
    std::unique_ptr<std::thread> upDownload;
    mutable juce::CriticalSection upLock;
    Updater::Manifest upManifest;
    juce::File upSetup;
    juce::String upNote;

    std::atomic<bool> playing { false };
    std::atomic<juce::int64> playPos { 0 };
    std::atomic<int> preview { -1 };

    // matching
    struct MatchSlot
    {
        juce::AudioBuffer<float> audio;
        juce::String name;
        std::atomic<int> semis { 0 };
        juce::File wav;
        juce::String wavState;
        std::vector<float> peaks;
        double seconds = 0.0;
    };

    void renderMatchAsync (int side);
    void renderMatchNow (int side);
    void computeMatch();
    void measureMelodyRange();
    void measureSingerRange();

    frts::RangeInfo melodyRangeInfo, singerRangeInfo;
    mutable juce::CriticalSection rangeLock;

    MatchSlot matchSlot[2];
    std::atomic<int> matchDir { 0 };
    std::atomic<int> matchNeeds { 0 };
    std::atomic<double> matchFitValue { 0.0 };
    std::atomic<bool> matchBusy { false };
    std::unique_ptr<std::thread> matchWorker;
    mutable juce::CriticalSection matchLock;

    // melody
    void renderMelodyAsync();
    void renderMelodyNow (int generation);
    void analyseMelodyKey (int generation);
    juce::AudioBuffer<float> melSource, melRendered;
    double melRate = 44100.0;
    juce::String melName;
    std::atomic<int> melSourceRoot { -1 };
    std::atomic<bool> melSourceMinor { false };
    std::atomic<double> melSourceBpm { 0.0 };
    std::atomic<int> melSemitones { 0 };
    std::atomic<double> melTargetBpm { 0.0 };
    std::atomic<bool> melRendering { false };
    std::atomic<int> melGen { 0 };
    std::unique_ptr<std::thread> melWorker;
    mutable juce::CriticalSection melLock;
    std::atomic<bool> melPlaying { false };
    std::atomic<juce::int64> melPlayPos { 0 };
    juce::File melWav;
    juce::String melWavState;          // the key and tempo melWav was written for
    std::vector<float> melPeaks;
    int melWavSemis = 0;
    double melWavBpm = 0.0;

    Analysis analysis;
    std::atomic<double> tempoScale { 1.0 };
    std::atomic<int> keyShift { 0 };
    std::atomic<bool> analysing { false };
    std::atomic<int> analysisGen { 0 };
    std::unique_ptr<std::thread> worker;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
}
