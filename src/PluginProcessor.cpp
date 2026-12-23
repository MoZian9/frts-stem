#include "dsp/StemWidth.h"
#include "dsp/ModelAnalyser.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_core/juce_core.h>
#include <chrono>
#include <cmath>

namespace frts
{
namespace
{
    juce::String ar (const char* utf8) { return juce::String::fromUTF8 (utf8); }

    bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double sr)
    {
        if (b.getNumSamples() <= 0 || b.getNumChannels() <= 0)
            return false;

        f.deleteFile();
        std::unique_ptr<juce::FileOutputStream> os (f.createOutputStream());
        if (os == nullptr)
            return false;

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (
            wav.createWriterFor (os.get(), sr, (unsigned int) b.getNumChannels(), 24, {}, 0));

        if (w == nullptr)
            return false;

        os.release();
        return w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    void computePeaks (const juce::AudioBuffer<float>& b, std::vector<float>& out)
    {
        out.assign (256, 0.0f);
        const int len = b.getNumSamples();
        if (len <= 0) return;

        const int per = juce::jmax (1, len / (int) out.size());
        for (size_t k = 0; k < out.size(); ++k)
        {
            const int start = (int) k * per;
            const int n = juce::jmin (len, start + per) - start;
            if (n <= 0) break;

            float m = 0.0f;
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
                m = juce::jmax (m, b.getMagnitude (ch, start, n));
            out[k] = m;
        }
    }
}

Processor::Processor()
    : juce::AudioProcessor (BusesProperties()
                                .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                                .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    formats.registerBasicFormats();

    // the model produces stereo stems, so every row starts stereo; a mono
    // source file turns them all mono on load
    for (int i = 0; i < StemSeparator::numStems; ++i)
    {
        monoStem[(size_t) i] = false;
        stemWavMono[(size_t) i] = false;
        stemMute[(size_t) i] = false;
        stemGainDb[(size_t) i] = 1.0f;
    }

    Updater::settleOnStart();
    Updater::cleanupStaging();

    {
        // the update helper cannot show a dialog, so it leaves a note behind and
        // the window says what happened the next time the plugin loads
        const auto failed = Updater::stagingDir().getChildFile ("install-failed.txt");
        if (failed.existsAsFile())
        {
            const juce::ScopedLock sl (upLock);
            upNote = failed.loadFileAsString().trim();
            failed.deleteFile();
        }
    }

    upWorker = std::make_unique<std::thread> ([this]
    {
        // One check now, then one every five minutes, and one whenever the window
        // asks. All of it happens here, never on the message thread: the check
        // talks to the network and a frozen window looks like a broken plugin.
        int ticks = 300;

        for (;;)
        {
            if (upStop.load()) break;

            const bool asked = upCheckRequest.exchange (false);

            if (asked || ++ticks >= 300)
            {
                ticks = 0;
                checkForUpdate();

                // He asked for a notification first, not a silent install: the
                // check says there is a newer version, the window shows the card
                // and Windows shows a balloon, and nothing is fetched until he
                // presses the button. The silent path is still here for the day
                // he says he wants it: set FRTS_SILENT_UPDATE=1.
                const auto* silentEnv = std::getenv ("FRTS_SILENT_UPDATE");
                const bool silent = silentEnv != nullptr && *silentEnv != 0 && *silentEnv != '0';

                if (upState.load() == updateAvailable)
                {
                    if (silent)
                    {
                        startUpdateDownload();

                        if (upDownload && upDownload->joinable())
                            upDownload->join();
                    }
                    else if (! upNotified.exchange (true))
                    {
                        const auto v = updateVersion();
                        Updater::notify ("Bimbo Stem", v.isNotEmpty()
                                                          ? "Version " + v + " is ready to install"
                                                          : juce::String ("An update is ready to install"));
                    }
                }

                if (silent && upState.load() == updateDownloaded && ! upStop.load())
                    startUpdateInstall();
            }

            for (int s = 0; s < 60 && ! upStop.load(); ++s)
                std::this_thread::sleep_for (std::chrono::milliseconds (1000));
        }
    });
}

Processor::~Processor()
{
    upStop = true;

    if (upWorker && upWorker->joinable())  upWorker->join();
    if (upDownload && upDownload->joinable()) upDownload->join();

    capturing = false;
    cancelSeparation();

    melGen = melGen.load() + 1;
    if (melWorker && melWorker->joinable()) melWorker->join();

    if (worker && worker->joinable())
        worker->join();
}

// ---------------------------------------------------------------------------
// updates

void Processor::requestUpdateCheck()
{
    // what the button does: a truthful answer either way, never a silent fetch
    if (upState.load() != updateDownloading && upState.load() != updateInstalling)
        upState = updateChecking;

    upCheckRequest = true;
}

void Processor::checkForUpdate()
{
    const int s = upState.load();
    if (s == updateDownloading || s == updateDownloaded || s == updateInstalling)
        return;

    Updater::Manifest m;
    const auto err = Updater::fetch (m);

    if (err.isNotEmpty())
    {
        // a check that cannot reach the server is not something to put in the
        // window on its own, but a check he asked for gets an answer either way
        const juce::ScopedLock sl (upLock);
        upNote = err;

        if (upState.load() == updateChecking)
            upState = updateFailed;

        return;
    }

    {
        const juce::ScopedLock sl (upLock);
        upManifest = m;
        upNote = {};
    }

    // The plugin and the app are one install and one version. If the file next to
    // this one is a different version, the older half says so and offers the
    // update rather than letting him run the two mixed.
    const auto mine  = juce::String (version);
    const auto other = Updater::fileVersion (Updater::standaloneExe());
    const bool halvesDisagree = other.isNotEmpty() && other != mine;

    // "1.5.9" against "1.5.12": the numbers decide, not the text, or nine would
    // read as newer than twelve. Only a version ahead of this one is an update.
    const auto compare = [] (const juce::String& a, const juce::String& b)
    {
        const auto parts = [] (const juce::String& s)
        {
            juce::Array<int> out;
            for (const auto& tok : juce::StringArray::fromTokens (s.retainCharacters ("0123456789."), ".", ""))
                out.add (tok.getIntValue());
            while (out.size() < 3) out.add (0);
            return out;
        };

        const auto x = parts (a), y = parts (b);
        for (int i = 0; i < juce::jmax (x.size(), y.size()); ++i)
        {
            const int xi = i < x.size() ? x[i] : 0;
            const int yi = i < y.size() ? y[i] : 0;
            if (xi != yi) return xi < yi ? -1 : 1;
        }
        return 0;
    };

    const int newer   = compare (m.version, mine);
    const int vsOther = other.isEmpty() ? 0 : compare (m.version, other);

    if (newer <= 0 && ! (halvesDisagree && vsOther > 0))
    {
        // already current: say so instead of fetching the release again
        {
            const juce::ScopedLock sl (upLock);
            upNote = {};
        }
        upState = updateCurrent;
        return;
    }

    {
        const juce::ScopedLock sl (upLock);
        upNote = halvesDisagree ? ("App " + other + " \xc2\xb7 plugin " + mine) : juce::String();
    }

    upState = updateAvailable;
}

juce::String Processor::updateVersion() const
{
    const juce::ScopedLock sl (upLock);
    return upManifest.version;
}

juce::String Processor::updateNote() const
{
    const juce::ScopedLock sl (upLock);
    return upNote;
}

void Processor::reanalyse()
{
    if (hasAudio() && ! analysing.load())
        analyseAsync();
}

void Processor::startUpdateDownload()
{
    if (upState.load() != updateAvailable)
        return;

    if (upDownload && upDownload->joinable())
        upDownload->join();

    Updater::Manifest m;
    {
        const juce::ScopedLock sl (upLock);
        m = upManifest;
    }

    upState = updateDownloading;
    upProgress = 0.0f;

    upDownload = std::make_unique<std::thread> ([this, m]
    {
        juce::File landed;
        const auto err = Updater::downloadSetup (m,
                                                 [this] (double p) { upProgress = (float) p; },
                                                 landed);

        if (err.isNotEmpty())
        {
            const juce::ScopedLock sl (upLock);
            upNote = err;
            upState = updateFailed;
            return;
        }

        {
            const juce::ScopedLock sl (upLock);
            upSetup = landed;
            upNote = {};
        }

        upState = updateDownloaded;

        // the model is data and never waits for a restart; only fetched when the
        // manifest actually carries a hash for it
        if (m.modelSha256.isNotEmpty())
            Updater::stageModel (m, nullptr);
    });
}

void Processor::startUpdateInstall()
{
    if (upState.load() != updateDownloaded)
        return;

    juce::File setup;
    {
        const juce::ScopedLock sl (upLock);
        setup = upSetup;
    }

    const auto err = Updater::launchInstaller (setup);

    if (err.isNotEmpty())
    {
        const juce::ScopedLock sl (upLock);
        upNote = err;
        upState = updateFailed;
        return;
    }

    upState = updateInstalling;
}

// ---------------------------------------------------------------------------
// files

juce::File Processor::modelFile() const
{
    // fp16 first: the same weights at full precision, 91 MB and 7% slower than
    // the int8 build, which was quantised and lost accuracy for no size gain worth
    // having. The int8 file is still accepted so an older install keeps working.
    const auto dir = Updater::modelsDir();

    if (dir.getChildFile ("htdemucs_fp16.onnx").existsAsFile())
        return dir.getChildFile ("htdemucs_fp16.onnx");

    return dir.getChildFile ("htdemucs_int8.onnx");
}

juce::String Processor::separationError() const
{
    return stemError;
}

void Processor::cancelSeparation()
{
    stemCancel = true;

    if (sepWorker && sepWorker->joinable())
        sepWorker->join();

    sepWorker.reset();
    stemCancel = false;

    if (stemState.load() == separatingStems)
        stemState = noStems;
}

void Processor::clearAll()
{
    // stop first: nothing may read a buffer while it is being dropped
    playing = false;
    playPos = 0;
    preview = -1;

    cancelSeparation();
    capturing = false;
    analysisGen.fetch_add (1);
    analysing = false;

    if (worker && worker->joinable())
        worker->join();

    std::vector<juce::File> doomed;

    {
        const juce::ScopedLock sl (stemLock);

        for (int i = 0; i < StemSeparator::numStems; ++i)
        {
            if (stemWav[(size_t) i].existsAsFile())
                doomed.push_back (stemWav[(size_t) i]);

            stemWav[(size_t) i] = {};
            stemPk[(size_t) i].clear();
            stemSecs[(size_t) i] = 0.0;
        }

        stems = {};
        stemState = noStems;
        stemProgress = 0.0f;
        stemError = {};

        audio.setSize (0, 0);
        audioRate = 44100.0;
        peaks.clear();
        analysis = Analysis();
        tempoScale = 1.0;
        keyShift = 0;
        truncated = false;
        fileName = {};
        sourceChannels = 2;
    }

    // the rendered stem files go with it, so nothing stale is left for a drag
    for (const auto& f : doomed)
        f.deleteFile();

    computePeaks (audio, peaks);

    if (auto* ed = getActiveEditor())
        ed->repaint();
}

void Processor::resetAll()
{
    // the track first, then the settings, so it ends up exactly as a fresh insert
    clearAll();

    {
        const juce::ScopedLock sl (stemLock);
        for (int i = 0; i < StemSeparator::numStems; ++i)
        {
            monoStem[(size_t) i] = false;      // a fresh insert is stereo
            stemWavMono[(size_t) i] = false;
            stemWav[(size_t) i] = {};
        }
    }

    themeChoice = 0;
    activeTab = 0;
    {
        const juce::ScopedLock sl (upLock);
        upManifest = Updater::Manifest();
        upSetup = {};
        upNote = {};
    }

    upState = updateIdle;
    upProgress = 0.0f;

    if (auto* ed = getActiveEditor())
        ed->repaint();
}

void Processor::ensureWorkForTab (int tab)
{
    // the melody tab works on its own material; it never starts work on the beat
    if (tab == 1)
        return;

    if (! hasAudio())
        return;

    if (stemState.load() == noStems && stemProgress.load() <= 0.0f)
        startSeparation();

    if (analysing.load() == false)
        analyseAsync();
}

void Processor::startSeparation()
{
    if (! hasAudio())
        return;

    // the tempo/key tab never runs the separation
    if (activeTab.load() == 2)
        return;

    cancelSeparation();

    // a model that arrived with an update takes effect on the next track
    Updater::applyPendingModel();

    stemError = {};
    stemProgress = 0.0f;
    stemState = separatingStems;

    juce::AudioBuffer<float> mixCopy;
    double rate = 44100.0;
    {
        const juce::ScopedLock sl (stemLock);
        mixCopy.makeCopyOf (audio);
        rate = audioRate;
    }

    sepWorker = std::make_unique<std::thread> ([this, mixCopy = std::move (mixCopy), rate]() mutable
    {
        std::array<juce::AudioBuffer<float>, StemSeparator::numStems> out;

        const auto err = StemSeparator::run (mixCopy, rate, modelFile(),
                                             [this] (float p) { stemProgress = p; },
                                             stemCancel, out);

        if (stemCancel.load())
        {
            stemState = noStems;
            return;
        }

        if (err.isNotEmpty())
        {
            stemError = err;
            stemState = stemsFailed;
            return;
        }

        std::array<std::vector<float>, StemSeparator::numStems> pk;
        std::array<double, StemSeparator::numStems> secs {};
        for (int s = 0; s < StemSeparator::numStems; ++s)
        {
            computePeaks (out[(size_t) s], pk[(size_t) s]);
            secs[(size_t) s] = rate > 0.0 ? (double) out[(size_t) s].getNumSamples() / rate : 0.0;
        }

        {
            const juce::ScopedLock sl (stemLock);
            stems = std::move (out);
            stemPk = std::move (pk);
            stemSecs = secs;
            for (int s = 0; s < StemSeparator::numStems; ++s)
                stemWav[(size_t) s] = {};
            stemState = stemsReady;
        }

        // the four files the drag hands to the host, written once, off the message thread
        for (int s = 0; s < StemSeparator::numStems; ++s)
            exportStemToDisk (s, stemMono (s));
    });
}

bool Processor::copyStem (int i, juce::AudioBuffer<float>& dest) const
{
    const juce::ScopedLock sl (stemLock);
    if (stemState.load() != stemsReady)
        return false;

    dest.makeCopyOf (stems[(size_t) juce::jlimit (0, 3, i)]);
    return true;
}

void Processor::copyStemPeaks (int i, std::vector<float>& dest) const
{
    const juce::ScopedLock sl (stemLock);
    dest = stemPk[(size_t) juce::jlimit (0, 3, i)];
}

double Processor::stemSeconds (int i) const
{
    const juce::ScopedLock sl (stemLock);
    return stemSecs[(size_t) juce::jlimit (0, 3, i)];
}

void Processor::setStemMono (int i, bool mono)
{
    const int idx = juce::jlimit (0, 3, i);

    if (! frts::stemWidthChoiceAllowed (sourceChannels.load()))
        mono = true;

    if (monoStem[(size_t) idx].load() == mono)
        return;

    monoStem[(size_t) idx] = mono;

    // the file on disk no longer matches the choice; drop it so the next drag rewrites it
    stemWav[(size_t) idx] = {};
}

void Processor::exportStemToDisk (int i, bool mono)
{
    juce::AudioBuffer<float> buf;
    if (! copyStem (i, buf))
        return;

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("FRTS Stem");
    dir.createDirectory();

    double sr = 44100.0;
    {
        const juce::ScopedLock sl (stemLock);
        sr = audioRate;
    }

    const auto base = juce::File::createLegalFileName (fileName.upToLastOccurrenceOf (".", false, false));
    const juce::String stemName = (base.isEmpty() ? juce::String ("mix") : base)
                                  + "_" + StemSeparator::stemName (i) + ".wav";
    auto f = dir.getChildFile (stemName);

    const int wantChannels = frts::stemChannelsFor (sourceChannels.load(), mono);

    if (wantChannels == 1 && buf.getNumChannels() > 1)
    {
        juce::AudioBuffer<float> m (1, buf.getNumSamples());
        m.copyFrom (0, 0, buf, 0, 0, buf.getNumSamples());
        m.addFrom (0, 0, buf, 1, 0, buf.getNumSamples());
        m.applyGain (0, 0, m.getNumSamples(), 0.5f);
        writeWav (f, m, sr);
    }
    else if (wantChannels == 2 && buf.getNumChannels() == 1)
    {
        // a stereo request on a one-channel buffer: duplicate, never invent
        juce::AudioBuffer<float> st (2, buf.getNumSamples());
        st.copyFrom (0, 0, buf, 0, 0, buf.getNumSamples());
        st.copyFrom (1, 0, buf, 0, 0, buf.getNumSamples());
        writeWav (f, st, sr);
    }
    else
    {
        writeWav (f, buf, sr);
    }

    stemWav[(size_t) i] = f;
    stemWavMono[(size_t) i] = mono;
}

int Processor::stemFileChannels (int i)
{
    const int idx = juce::jlimit (0, 3, i);
    const auto f = stemWavFile (idx);

    if (! f.existsAsFile())
        return 0;

    juce::AudioFormatReader* r = formats.createReaderFor (f);
    if (r == nullptr)
        return 0;

    const int ch = (int) r->numChannels;
    delete r;
    return ch;
}

bool Processor::saveStemTo (int i, const juce::File& dest)
{
    const auto made = stemWavFile (i);
    if (! made.existsAsFile() || dest.getFullPathName().isEmpty())
        return false;

    return made.copyFileTo (dest);
}

juce::File Processor::stemWavFile (int i)
{
    const int idx = juce::jlimit (0, 3, i);
    const bool mono = stemMono (idx);

    if (! stemWav[(size_t) idx].existsAsFile() || stemWavMono[(size_t) idx].load() != mono)
        exportStemToDisk (idx, mono);

    return stemWav[(size_t) idx];
}

// ---------------------------------------------------------------------------
// recording from the host

void Processor::startCapture()
{
    const double sr = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    const int frames = (int) std::floor (sr * maxCaptureSeconds);

    recBuf.setSize (2, frames);
    recBuf.clear();
    recWrite = 0;
    captureFull = false;
    playing = false;
    capturing = true;
}

double Processor::captureSeconds() const
{
    const double sr = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    return sr > 0.0 ? (double) recWrite.load() / sr : 0.0;
}

void Processor::stopCapture()
{
    if (! capturing.load())
        return;

    capturing = false;

    const int n = (int) juce::jlimit ((juce::int64) 0,
                                      (juce::int64) recBuf.getNumSamples(),
                                      recWrite.load());
    recWrite = 0;
    captureFull = false;

    if (n <= 0)
        return;

    cancelSeparation();

    const double sr = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;

    {
        const juce::ScopedLock sl (stemLock);
        playing = false;
        playPos = 0;
        stems = {};
        stemPk = {};
        stemSecs = {};
        stemState = noStems;
        stemProgress = 0.0f;
        stemError = {};

        audio.setSize (2, n);
        for (int ch = 0; ch < 2; ++ch)
            audio.copyFrom (ch, 0, recBuf, ch, 0, n);

        audioRate = sr;
        fileName = juce::String ("Recording");
        truncated = false;
        analysis = Analysis();
        tempoScale = 1.0;
        keyShift = 0;
        computePeaks (audio, peaks);
    }

    recBuf.setSize (0, 0);
    analyseAsync();
}

// ---------------------------------------------------------------------------
// loading

void Processor::loadFile (const juce::File& file)
{
    if (! file.existsAsFile())
        return;

    capturing = false;
    cancelSeparation();

    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (file));
    if (r == nullptr)
        return;

    const int channels = juce::jlimit (1, 2, (int) r->numChannels);
    sourceChannels = channels;

    // a mono source cannot give stereo stems: the choice follows the file
    for (int i = 0; i < StemSeparator::numStems; ++i)
    {
        monoStem[(size_t) i] = (channels == 1);
        stemWavMono[(size_t) i] = (channels == 1);
        stemWav[(size_t) i] = {};
    }
    const auto capFrames = (juce::int64) std::floor (maxSeconds * r->sampleRate);
    const bool cut = r->lengthInSamples > capFrames;
    const int len = (int) juce::jmin (capFrames, r->lengthInSamples);

    juce::AudioBuffer<float> buf (channels, juce::jmax (0, len));
    buf.clear();
    if (len > 0)
        r->read (&buf, 0, len, 0, true, true);

    {
        const juce::ScopedLock sl (stemLock);
        playing = false;
        playPos = 0;
        stems = {};
        stemPk = {};
        stemSecs = {};
        stemState = noStems;
        stemProgress = 0.0f;
        stemError = {};

        audio = std::move (buf);
        audioRate = r->sampleRate;
        fileName = file.getFileName();
        truncated = cut;
        analysis = Analysis();
        tempoScale = 1.0;
        keyShift = 0;
        computePeaks (audio, peaks);
    }

    // the stems-only tab is a separation job: it does not run the tempo/key analysis
    if (activeTab.load() != 1)
        analyseAsync();
}

void Processor::analyseAsync()
{
    const int gen = ++analysisGen;
    analysing = true;

    if (worker && worker->joinable())
        worker->join();

    juce::AudioBuffer<float> mixCopy;
    std::vector<float> mono;
    double sr = 44100.0;
    {
        const juce::ScopedLock sl (stemLock);
        const int n = audio.getNumSamples();
        if (n <= 0)
        {
            analysing = false;
            return;
        }

        mixCopy.makeCopyOf (audio);

        mono.assign ((size_t) n, 0.0f);
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            const auto* src = audio.getReadPointer (ch);
            for (int i = 0; i < n; ++i)
                mono[(size_t) i] += src[i] / (float) audio.getNumChannels();
        }
        sr = audioRate;
    }

    worker = std::make_unique<std::thread> ([this, mono = std::move (mono), mix = std::move (mixCopy), sr, gen]
    {
        // the bundled models first; the built-in estimator is the fallback for a
        // machine where the models did not arrive
        Analysis a;
        if (! analyseWithModels (mix, sr, Updater::modelsDir(), a))
            a = analyse (mono.data(), mono.size(), sr);

        if (analysisGen.load() != gen)
            return;     // a newer file has been loaded since; this answer is about the old one

        {
            const juce::ScopedLock sl (stemLock);
            analysis = a;
        }
        analysing = false;
    });
}

Analysis Processor::getAnalysis() const
{
    Analysis a;
    {
        const juce::ScopedLock sl (stemLock);
        a = analysis;
    }

    a.bpm *= tempoScale.load();

    if (keyShift.load() != 0)
    {
        a.keyIndex = ((a.keyIndex + 3 * keyShift.load()) % 12 + 12) % 12;
        a.minor = ! a.minor;
    }

    return a;
}

void Processor::nudgeTempo (bool doubleIt)
{
    const double next = tempoScale.load() * (doubleIt ? 2.0 : 0.5);

    if (next >= 0.24 && next <= 4.1)
        tempoScale = next;
}

void Processor::toggleRelativeKey()
{
    keyShift = keyShift.load() == 0 ? 1 : 0;
}

juce::String Processor::loadedMeta() const
{
    if (! hasAudio()) return {};
    const int totalSeconds = (int) (loadedSeconds() + 0.5);
    const juce::String mmss = juce::String (totalSeconds / 60) + ":" + juce::String (totalSeconds % 60).paddedLeft ('0', 2);
    return mmss + " · " + juce::String (audioRate / 1000.0, 1) + " kHz · "
           + (audio.getNumChannels() > 1 ? juce::String ("Stereo") : juce::String ("Mono"));
}

double Processor::loadedSeconds() const
{
    return audioRate > 0.0 ? (double) audio.getNumSamples() / audioRate : 0.0;
}

// ---------------------------------------------------------------------------
// playback

void Processor::prepareToPlay (double, int) {}
void Processor::releaseResources() {}

bool Processor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // An insert effect: the same channel count in and out, mono through 7.1.
    // Cubase offers a plugin whatever the track carries and refuses one that
    // cannot take it, so the answer is yes for every common track format rather
    // than only for stereo. Capture takes the first two channels; preview fills
    // every output channel.
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();

    if (in != out)
        return false;

    const int n = in.size();
    return n >= 1 && n <= 8;
}

void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // while armed, whatever the host feeds the input bus is kept. No allocation,
    // no locks: the memory was sized when the take started.
    if (capturing.load())
    {
        const int n = buffer.getNumSamples();
        const auto w = recWrite.load();
        const auto cap = (juce::int64) recBuf.getNumSamples();

        if (w + n <= cap && buffer.getNumChannels() > 0)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                const int srcCh = juce::jmin (ch, buffer.getNumChannels() - 1);
                recBuf.copyFrom (ch, (int) w, buffer, srcCh, 0, n);
            }
            recWrite = w + n;
        }
        else
        {
            captureFull = true;
        }
    }

    // nothing the sound card hands us goes back to it. In a host the input bus is
    // the host's audio and passing it through is the point; in the standalone it is
    // a live microphone or a loopback, and the window is a player, so it is dropped
    // here and only what the window is playing leaves.
    if (runningStandalone())
        buffer.clear();

    // the melody section has its own transport; only one of the two ever plays
    if (melPlaying.load())
    {
        const juce::ScopedTryLock sl (melLock);
        if (sl.isLocked() && melRendered.getNumSamples() > 0)
        {
            const int total = melRendered.getNumSamples();
            const int pos = (int) melPlayPos.load();

            if (pos < total)
            {
                const int todo = juce::jmin (buffer.getNumSamples(), total - pos);
                buffer.clear();

                for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                    buffer.copyFrom (ch, 0, melRendered,
                                     juce::jmin (ch, melRendered.getNumChannels() - 1), pos, todo);

                melPlayPos = pos + todo;

                if (pos + todo >= total)
                    melPlaying = false;

                return;
            }
        }

        melPlaying = false;
        return;
    }

    // nothing is previewing: the host's audio passes through untouched
    if (! playing.load())
        return;

    const juce::ScopedTryLock stl (stemLock);
    if (! stl.isLocked())
        return;

    const int which = preview.load();
    const bool stemsReadyNow = stemState.load() == stemsReady;
    const bool mixAll = which < 0 && stemsReadyNow;

    const juce::AudioBuffer<float>* src = &audio;
    bool mono = false;

    if (which >= 0 && which < StemSeparator::numStems && stemsReadyNow)
    {
        src = &stems[(size_t) which];
        mono = monoStem[(size_t) which].load();
    }

    if (mixAll)
        src = &stems[0];

    const int total = src->getNumSamples();
    int pos = (int) playPos.load();

    if (total <= 0 || pos >= total)
    {
        playing = false;
        return;
    }

    const int todo = juce::jmin (buffer.getNumSamples(), total - pos);

    buffer.clear();

    // what the monitor plays: the four stems together with their own mute and
    // level, or one stem on its own. The WAV handed to the host is written from
    // the untouched stems, so nothing here can change what he drags out.
    const auto addStem = [&] (const juce::AudioBuffer<float>& s, bool asMono, float gain)
    {
        if (gain <= 0.0f)
            return;

        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            const int srcCh = juce::jmin (ch, s.getNumChannels() - 1);
            if (srcCh < 0)
                continue;

            if (asMono && s.getNumChannels() > 1)
            {
                buffer.addFrom (ch, 0, s, 0, pos, todo, gain * 0.5f);
                buffer.addFrom (ch, 0, s, 1, pos, todo, gain * 0.5f);
            }
            else
            {
                buffer.addFrom (ch, 0, s, srcCh, pos, todo, gain);
            }
        }
    };

    if (mixAll)
    {
        for (int i = 0; i < StemSeparator::numStems; ++i)
            if (! stemMute[(size_t) i].load())
                addStem (stems[(size_t) i], monoStem[(size_t) i].load(), stemGainDb[(size_t) i].load());
    }
    else if (which >= 0 && which < StemSeparator::numStems && stemsReadyNow)
    {
        addStem (stems[(size_t) which], mono, stemGainDb[(size_t) which].load());
    }
    else
    {
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            const int srcCh = juce::jmin (ch, src->getNumChannels() - 1);
            if (srcCh >= 0)
                buffer.copyFrom (ch, 0, *src, srcCh, pos, todo);
        }
    }

    pos += todo;
    playPos = pos;

    if (pos >= total)
        playing = false;
}

void Processor::togglePlay (int stemIndex)
{
    const bool haveStem = stemIndex >= 0 && stemIndex < StemSeparator::numStems
                          && stemState.load() == stemsReady;

    if (stemIndex >= 0 && ! haveStem)
        return;

    if (! hasAudio())
        return;

    const int wanted = haveStem ? stemIndex : -1;

    if (playing.load() && preview.load() == wanted)
    {
        playing = false;
        return;
    }

    preview = wanted;
    playPos = 0;
    playing = true;
}

double Processor::playPosition() const
{
    const int which = preview.load();
    const juce::AudioBuffer<float>* src = &audio;

    if (which >= 0 && which < StemSeparator::numStems && stemState.load() == stemsReady)
        src = &stems[(size_t) which];

    if (audioRate <= 0.0 || src->getNumSamples() <= 0)
        return 0.0;
    return (double) playPos.load() / audioRate;
}

// ---------------------------------------------------------------------------

void Processor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree state ("FRTSStem");
    state.setProperty ("theme", (int) themeChoice.load(), nullptr);
    state.setProperty ("tab",   (int) activeTab.load(), nullptr);
    for (int i = 0; i < StemSeparator::numStems; ++i)
        state.setProperty ("mono" + juce::String (i), (bool) monoStem[(size_t) i].load(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void Processor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        auto state = juce::ValueTree::fromXml (*xml);
        if (state.hasType ("FRTSStem"))
        {
            themeChoice = (int) state.getProperty ("theme", 0);
            activeTab   = (int) state.getProperty ("tab", 0);

            for (int i = 0; i < StemSeparator::numStems; ++i)
            {
                const bool dflt = (i == 0 || i == 2);
                const bool mono = (bool) state.getProperty ("mono" + juce::String (i), dflt);
                if (mono != monoStem[(size_t) i].load())
                {
                    monoStem[(size_t) i] = mono;
                    stemWav[(size_t) i] = {};
                }
            }
        }
    }
}

juce::AudioProcessorEditor* Processor::createEditor()
{
    return new Editor (*this);
}

// ---- the melody section ----------------------------------------------------
// One melody, moved to any key and any tempo. Nothing here touches the loaded
// beat or the stems: the two workspaces only share the models and the window.

bool Processor::hasMelody() const
{
    const juce::ScopedLock sl (melLock);
    return melSource.getNumSamples() > 0;
}

double Processor::melodySeconds() const
{
    const juce::ScopedLock sl (melLock);
    return melRate > 0.0 ? (double) melRendered.getNumSamples() / melRate : 0.0;
}

bool Processor::loadMelody (const juce::File& file)
{
    if (! file.existsAsFile())
        return false;

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;

    const double sr = reader->sampleRate > 0.0 ? reader->sampleRate : audioRate;
    const int n = (int) juce::jmin (reader->lengthInSamples,
                                    (juce::int64) (maxSeconds * sr));

    juce::AudioBuffer<float> raw ((int) juce::jmax (1u, reader->numChannels), n);
    reader->read (&raw, 0, n, 0, true, true);

    // stereo at the host's rate, so playback never resamples and the render is the
    // only place a ratio is applied
    juce::AudioBuffer<float> st (2, n);
    for (int ch = 0; ch < 2; ++ch)
        st.copyFrom (ch, 0, raw, juce::jmin (ch, raw.getNumChannels() - 1), 0, n);

    if (std::abs (sr - audioRate) > 1.0 && audioRate > 0.0)
    {
        const int outN = juce::jmax (1, (int) std::llround ((double) n * audioRate / sr));
        juce::AudioBuffer<float> rs (2, outN);
        for (int ch = 0; ch < 2; ++ch)
        {
            juce::LagrangeInterpolator interp;
            interp.reset();
            interp.process (sr / audioRate, st.getReadPointer (ch), rs.getWritePointer (ch), outN);
        }
        st = std::move (rs);
    }

    {
        const juce::ScopedLock sl (melLock);
        melSource = std::move (st);
        melRendered.makeCopyOf (melSource);
        melRate = audioRate > 0.0 ? audioRate : 44100.0;
    }

    melName = file.getFileName();
    melWav = {};
    melSourceRoot = -1;
    melSourceMinor = false;
    melSourceBpm = 0.0;
    melSemitones = 0;
    melTargetBpm = 0.0;
    melPlaying = false;
    melPlayPos = 0;

    // a melody from disk brings no key and no tempo with it, so the same models
    // that read the loaded beat read this too, on the worker, before the first render
    const int gen = melGen.load() + 1;
    melGen = gen;
    melRendering = true;

    if (melWorker && melWorker->joinable())
        melWorker->join();

    melWorker = std::make_unique<std::thread> ([this, gen]
    {
        analyseMelodyKey (gen);
        renderMelodyNow (gen);
        melRendering = false;
    });

    return true;
}

void Processor::analyseMelodyKey (int generation)
{
    juce::AudioBuffer<float> src;
    double rate = 44100.0;
    {
        const juce::ScopedLock sl (melLock);
        src.makeCopyOf (melSource);
        rate = melRate;
    }

    if (src.getNumSamples() <= 0)
        return;

    // the directory, not the separation model file: analyseWithModels looks for
    // the three analysis models inside it, and passing a file here meant the
    // melody's key and tempo could never be read at all
    Analysis a;
    if (! analyseWithModels (src, rate, Updater::modelsDir(), a))
        return;

    if (generation != melGen.load())
        return;

    melSourceRoot = a.keyIndex;
    melSourceMinor = a.minor;

    if (a.bpm > 0.0)
    {
        melSourceBpm = a.bpm;
        if (melTargetBpm.load() <= 0.0)
            melTargetBpm = a.bpm;
    }
}

bool Processor::loadMelodyFromStem (int stemIndex)
{
    juce::AudioBuffer<float> buf;
    if (! copyStem (stemIndex, buf) || buf.getNumSamples() <= 0)
        return false;

    {
        const juce::ScopedLock sl (melLock);
        melSource.makeCopyOf (buf);
        melRendered.makeCopyOf (buf);
        melRate = audioRate > 0.0 ? audioRate : 44100.0;
    }

    // a stem comes from the track that is already analysed, so its key and tempo
    // are known without asking the models again
    const auto a = getAnalysis();
    melSourceRoot = a.keyIndex;
    melSourceMinor = a.minor;
    melSourceBpm = a.bpm;

    melName = loadedName() + " " + juce::String (StemSeparator::stemName (stemIndex));
    melWav = {};
    melSemitones = 0;
    melTargetBpm = a.bpm;
    melPlaying = false;
    melPlayPos = 0;

    renderMelodyAsync();
    return true;
}

void Processor::clearMelody()
{
    const juce::ScopedLock sl (melLock);
    melSource.setSize (0, 0);
    melRendered.setSize (0, 0);
    melName = {};
    melWav = {};
    melSourceRoot = -1;
    melSourceBpm = 0.0;
    melSemitones = 0;
    melTargetBpm = 0.0;
    melPlaying = false;
    melPlayPos = 0;
    melGen = melGen.load() + 1;
}

void Processor::setMelodySemitones (int semitones)
{
    semitones = juce::jlimit (-36, 36, semitones);
    if (semitones == melSemitones.load())
        return;

    melSemitones = semitones;
    renderMelodyAsync();
}

int Processor::melodyTargetRoot() const
{
    const int root = melSourceRoot.load();
    if (root < 0)
        return -1;

    return ((root + melSemitones.load()) % 12 + 12) % 12;
}

void Processor::setMelodyTargetKey (int root, bool minor)
{
    juce::ignoreUnused (minor);           // the type is what the audio carries, not a choice
    const int from = melSourceRoot.load();
    if (from < 0)
        return;

    setMelodySemitones (semitonesBetween (from, juce::jlimit (0, 11, root)));
}

void Processor::setMelodyBpm (double bpm)
{
    bpm = juce::jlimit (20.0, 300.0, bpm);
    if (std::abs (bpm - melTargetBpm.load()) < 0.01)
        return;

    melTargetBpm = bpm;
    renderMelodyAsync();
}

void Processor::renderMelodyAsync()
{
    const int gen = melGen.load() + 1;
    melGen = gen;
    melRendering = true;

    if (melWorker && melWorker->joinable())
        melWorker->join();                // the previous render bails out at once if stale

    melWorker = std::make_unique<std::thread> ([this, gen]
    {
        if (gen != melGen.load())
            return;

        renderMelodyNow (gen);
        melRendering = false;
    });
}

void Processor::renderMelodyNow (int generation)
{
    juce::AudioBuffer<float> src;
    double rate = 44100.0;
    {
        const juce::ScopedLock sl (melLock);
        src.makeCopyOf (melSource);
        rate = melRate;
    }

    const int n = src.getNumSamples();
    if (n <= 0)
        return;

    std::vector<std::vector<float>> in (2, std::vector<float> ((size_t) n, 0.0f));
    for (int ch = 0; ch < 2; ++ch)
        std::copy_n (src.getReadPointer (ch), n, in[(size_t) ch].begin());

    const double fromBpm = melSourceBpm.load();
    const double toBpm = melTargetBpm.load();
    // a tempo, not a period: the same guard the window uses, because a bad ratio
    // here stretches the melody as well as mislabelling it
    const bool plausible = fromBpm >= 20.0 && fromBpm <= 300.0 && toBpm >= 20.0 && toBpm <= 300.0;
    const double speed = plausible ? toBpm / fromBpm : 1.0;

    auto out = transposeMelody (in, rate, { (float) melSemitones.load(), speed });

    if (out.empty() || generation != melGen.load())
        return;

    juce::AudioBuffer<float> rendered (2, (int) out[0].size());
    for (int ch = 0; ch < 2; ++ch)
        std::copy_n (out[(size_t) ch].begin(), out[0].size(), rendered.getWritePointer (ch));

    {
        const juce::ScopedLock sl (melLock);
        melRendered = std::move (rendered);
        measureMelodyRange();
    }

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("FRTS Stem");
    dir.createDirectory();

    // the name carries where it ended up, so two versions of the same melody do
    // not land on the same name in his folder
    const int root = melodyTargetRoot();
    const juce::String state = (root >= 0 ? juce::String (keyName (root, melodyTargetMinor())) : juce::String ("-"))
                               + (melodyTargetMinor() ? "min" : "maj")
                               + "_" + juce::String (melTargetBpm.load() > 0.0 ? melTargetBpm.load() : melSourceBpm.load(), 1) + "bpm";
    auto f = dir.getChildFile (melodyFileName());

    juce::AudioBuffer<float> copy;
    {
        const juce::ScopedLock sl (melLock);
        copy.makeCopyOf (melRendered);
    }

    writeWav (f, copy, rate);
    melWav = f;
    melWavState = state;

    // an envelope of what will play, for the strip under the controls
    const int buckets = 240;
    std::vector<float> pk ((size_t) buckets, 0.0f);
    const int n2 = copy.getNumSamples();
    if (n2 > 0)
    {
        for (int i = 0; i < buckets; ++i)
        {
            const int from = (int) ((juce::int64) i * n2 / buckets);
            const int to = juce::jmax (from + 1, (int) ((juce::int64) (i + 1) * n2 / buckets));
            float peak = 0.0f;
            for (int ch = 0; ch < copy.getNumChannels(); ++ch)
                peak = juce::jmax (peak, copy.getMagnitude (ch, from, to - from));
            pk[(size_t) i] = peak;
        }

        const float loudest = *std::max_element (pk.begin(), pk.end());
        if (loudest > 0.0f)
            for (auto& v : pk) v /= loudest;
    }

    {
        const juce::ScopedLock sl (melLock);
        melPeaks = std::move (pk);
    }
}

juce::String Processor::melodyFileName() const
{
    const auto base = juce::File::createLegalFileName (melName.upToLastOccurrenceOf (".", false, false));
    const int root = melodyTargetRoot();

    const juce::String state = (root >= 0 ? juce::String (keyName (root, melodyTargetMinor())) : juce::String ("-"))
                               + (melodyTargetMinor() ? "min" : "maj")
                               + "_" + juce::String (melTargetBpm.load() > 0.0 ? melTargetBpm.load() : melSourceBpm.load(), 1) + "bpm";

    return (base.isEmpty() ? juce::String ("melody") : base) + "_" + state + ".wav";
}

juce::File Processor::melodyWavFile()
{
    // every change of key or tempo is a different file: a drag-out after a change
    // must never hand the host the previous one
    const auto want = melodyFileName();

    if (! melWav.existsAsFile() || melWavState != want || melWav.getFileName() != want)
    {
        if (melWorker && melWorker->joinable())
            melWorker->join();

        renderMelodyNow (melGen.load());
    }

    return melWav;
}

bool Processor::saveMelodyTo (const juce::File& dest)
{
    const auto made = melodyWavFile();
    if (! made.existsAsFile() || dest.getFullPathName().isEmpty())
        return false;

    return made.copyFileTo (dest);
}

void Processor::toggleMelodyPlay()
{
    if (! hasMelody())
        return;

    if (melPlaying.load())
    {
        melPlaying = false;
        return;
    }

    playing = false;              // one monitor at a time
    melPlayPos = 0;
    melPlaying = true;
}

double Processor::melodyPlayPosition() const
{
    const juce::ScopedLock sl (melLock);
    return melRate > 0.0 ? (double) melPlayPos.load() / melRate : 0.0;
}

// ---- matching: a vocal and a melody, either moved to the other --------------
// The fit number is not a key comparison. It is the pitch content of the two files
// compared frame by frame after the shift, so two files in different keys can fit
// and two files on one tonic can fight.

bool Processor::hasMatch (int side) const
{
    const juce::ScopedLock sl (matchLock);
    return matchSlot[juce::jlimit (0, 1, side)].audio.getNumSamples() > 0;
}

juce::String Processor::matchName (int side) const
{
    const juce::ScopedLock sl (matchLock);
    return matchSlot[juce::jlimit (0, 1, side)].name;
}

double Processor::matchSeconds (int side) const
{
    const juce::ScopedLock sl (matchLock);
    return matchSlot[juce::jlimit (0, 1, side)].seconds;
}

const std::vector<float>& Processor::matchPeaks (int side) const
{
    return matchSlot[juce::jlimit (0, 1, side)].peaks;
}

bool Processor::loadMatchFile (int side, const juce::File& file)
{
    const int idx = juce::jlimit (0, 1, side);
    if (! file.existsAsFile())
        return false;

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;

    const double sr = reader->sampleRate > 0.0 ? reader->sampleRate : audioRate;
    const int n = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (maxSeconds * sr));

    juce::AudioBuffer<float> raw ((int) juce::jmax (1u, reader->numChannels), n);
    reader->read (&raw, 0, n, 0, true, true);

    juce::AudioBuffer<float> st (2, n);
    for (int ch = 0; ch < 2; ++ch)
        st.copyFrom (ch, 0, raw, juce::jmin (ch, raw.getNumChannels() - 1), 0, n);

    if (std::abs (sr - audioRate) > 1.0 && audioRate > 0.0)
    {
        const int outN = juce::jmax (1, (int) std::llround ((double) n * audioRate / sr));
        juce::AudioBuffer<float> rs (2, outN);
        for (int ch = 0; ch < 2; ++ch)
        {
            juce::LagrangeInterpolator interp;
            interp.reset();
            interp.process (sr / audioRate, st.getReadPointer (ch), rs.getWritePointer (ch), outN);
        }
        st = std::move (rs);
    }

    {
        const juce::ScopedLock sl (matchLock);
        auto& slot = matchSlot[idx];
        slot.audio = std::move (st);
        slot.name = file.getFileName();
        slot.wav = {};
        slot.wavState = {};
        slot.semis = 0;
        slot.seconds = audioRate > 0.0 ? (double) slot.audio.getNumSamples() / audioRate : 0.0;

        const int buckets = 240;
        slot.peaks.assign ((size_t) buckets, 0.0f);
        const int total = slot.audio.getNumSamples();
        if (total > 0)
        {
            for (int i = 0; i < buckets; ++i)
            {
                const int from = (int) ((juce::int64) i * total / buckets);
                const int to = juce::jmax (from + 1, (int) ((juce::int64) (i + 1) * total / buckets));
                float peak = 0.0f;
                for (int ch = 0; ch < slot.audio.getNumChannels(); ++ch)
                    peak = juce::jmax (peak, slot.audio.getMagnitude (ch, from, to - from));
                slot.peaks[(size_t) i] = peak;
            }

            const float loudest = *std::max_element (slot.peaks.begin(), slot.peaks.end());
            if (loudest > 0.0f)
                for (auto& v : slot.peaks) v /= loudest;
        }
    }

    measureSingerRange();
    refreshMatch();
    return true;
}

void Processor::clearMatch (int side)
{
    const int idx = juce::jlimit (0, 1, side);
    {
        const juce::ScopedLock sl (matchLock);
        auto& slot = matchSlot[idx];
        slot.audio.setSize (0, 0);
        slot.name = {};
        slot.wav = {};
        slot.wavState = {};
        slot.semis = 0;
        slot.peaks.clear();
        slot.seconds = 0.0;
    }

    matchFitValue = 0.0;
    matchNeeds = 0;
}

int Processor::matchSemitones (int side) const
{
    return matchSlot[juce::jlimit (0, 1, side)].semis.load();
}

void Processor::setMatchSemitones (int side, int semitones)
{
    const int idx = juce::jlimit (0, 1, side);
    semitones = juce::jlimit (-36, 36, semitones);

    if (matchSlot[idx].semis.load() == semitones)
        return;

    matchSlot[idx].semis = semitones;
    renderMatchAsync (idx);
}

void Processor::setMatchDirection (int dir)
{
    matchDir = juce::jlimit (0, 1, dir);
}

frts::RangeInfo Processor::melodyRange() const
{
    const juce::ScopedLock sl (rangeLock);
    return melodyRangeInfo;
}

frts::RangeInfo Processor::singerRange() const
{
    const juce::ScopedLock sl (rangeLock);
    return singerRangeInfo;
}

void Processor::measureMelodyRange()
{
    std::vector<std::vector<float>> in (2);
    {
        const juce::ScopedLock sl (melLock);
        if (melRendered.getNumSamples() <= 0)
            return;
        for (int ch = 0; ch < 2; ++ch)
            in[(size_t) ch].assign (melRendered.getReadPointer (juce::jmin (ch, melRendered.getNumChannels() - 1)),
                                    melRendered.getReadPointer (juce::jmin (ch, melRendered.getNumChannels() - 1))
                                        + melRendered.getNumSamples());
    }

    auto r = measureRange (in, audioRate);
    const juce::ScopedLock sl (rangeLock);
    melodyRangeInfo = r;
}

void Processor::measureSingerRange()
{
    std::vector<std::vector<float>> in (2);
    {
        const juce::ScopedLock sl (matchLock);
        const auto& a = matchSlot[matchVocal].audio;
        if (a.getNumSamples() <= 0)
            return;
        for (int ch = 0; ch < 2; ++ch)
            in[(size_t) ch].assign (a.getReadPointer (juce::jmin (ch, a.getNumChannels() - 1)),
                                    a.getReadPointer (juce::jmin (ch, a.getNumChannels() - 1)) + a.getNumSamples());
    }

    auto r = measureRange (in, audioRate);
    const juce::ScopedLock sl (rangeLock);
    singerRangeInfo = r;
}

void Processor::computeMatch()
{
    if (! hasMatch (matchVocal) || ! hasMatch (matchMelody))
    {
        matchFitValue = 0.0;
        matchNeeds = 0;
        return;
    }

    juce::AudioBuffer<float> a, b;
    {
        const juce::ScopedLock sl (matchLock);
        a.makeCopyOf (matchSlot[matchVocal].audio);
        b.makeCopyOf (matchSlot[matchMelody].audio);
    }

    std::vector<std::vector<float>> va (2), vb (2);
    for (int ch = 0; ch < 2; ++ch)
    {
        va[(size_t) ch].assign (a.getReadPointer (ch), a.getReadPointer (ch) + a.getNumSamples());
        vb[(size_t) ch].assign (b.getReadPointer (ch), b.getReadPointer (ch) + b.getNumSamples());
    }

    // what the vocal needs is the melody moved onto it, and the other way round
    const auto best = bestFit (va, audioRate, vb, audioRate);

    matchNeeds = -best.semitones;              // the interval the moving side needs
    matchFitValue = best.fit;
}

void Processor::refreshMatch()
{
    matchBusy = true;

    if (matchWorker && matchWorker->joinable())
        matchWorker->join();

    matchWorker = std::make_unique<std::thread> ([this]
    {
        computeMatch();
        matchBusy = false;
    });
}

void Processor::renderMatchAsync (int side)
{
    const int idx = juce::jlimit (0, 1, side);
    matchBusy = true;

    if (matchWorker && matchWorker->joinable())
        matchWorker->join();

    matchWorker = std::make_unique<std::thread> ([this, idx]
    {
        renderMatchNow (idx);
        computeMatch();
        matchBusy = false;
    });
}

void Processor::renderMatchNow (int side)
{
    const int idx = juce::jlimit (0, 1, side);

    juce::AudioBuffer<float> src;
    juce::String name;
    int semis = 0;
    {
        const juce::ScopedLock sl (matchLock);
        src.makeCopyOf (matchSlot[idx].audio);
        name = matchSlot[idx].name;
        semis = matchSlot[idx].semis.load();
    }

    if (src.getNumSamples() <= 0)
        return;

    std::vector<std::vector<float>> in (2);
    for (int ch = 0; ch < 2; ++ch)
        in[(size_t) ch].assign (src.getReadPointer (ch), src.getReadPointer (ch) + src.getNumSamples());

    auto out = transposeMelody (in, audioRate, { (float) semis, 1.0 });
    if (out.empty())
        return;

    juce::AudioBuffer<float> rendered (2, (int) out[0].size());
    for (int ch = 0; ch < 2; ++ch)
        std::copy_n (out[(size_t) ch].begin(), out[0].size(), rendered.getWritePointer (ch));

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("FRTS Stem");
    dir.createDirectory();

    auto f = dir.getChildFile (matchFileName (idx));
    writeWav (f, rendered, audioRate);

    const juce::ScopedLock sl (matchLock);
    matchSlot[idx].wav = f;
    matchSlot[idx].wavState = juce::String (semis);
}

juce::String Processor::matchFileName (int side) const
{
    const int idx = juce::jlimit (0, 1, side);
    const auto base = juce::File::createLegalFileName (matchSlot[idx].name.upToLastOccurrenceOf (".", false, false));
    const juce::String which = idx == matchVocal ? "vocal" : "melody";
    const int semis = matchSlot[idx].semis.load();
    const juce::String state = (semis > 0 ? "+" : "") + juce::String (semis) + "st";

    return (base.isEmpty() ? juce::String (which) : base + "_" + which) + "_" + state + ".wav";
}

juce::File Processor::matchWavFile (int side)
{
    const int idx = juce::jlimit (0, 1, side);
    const auto want = matchFileName (idx);

    if (! matchSlot[idx].wav.existsAsFile()
        || matchSlot[idx].wavState != juce::String (matchSlot[idx].semis.load()))
    {
        if (matchWorker && matchWorker->joinable())
            matchWorker->join();

        renderMatchNow (idx);
    }

    return matchSlot[idx].wav;
}

bool Processor::saveMatchTo (int side, const juce::File& dest)
{
    const auto made = matchWavFile (side);
    if (! made.existsAsFile() || dest.getFullPathName().isEmpty())
        return false;

    return made.copyFileTo (dest);
}

} // namespace frts

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new frts::Processor();
}

// ---------------------------------------------------------------------------
// Update self test
//
// Creating a VST3 component needs a host context, so a bare harness cannot build
// one. This entry point runs the same code the plugin runs when it checks for an
// update, and the CI round trip calls it by name. It lives in this file, which the
// module always links, because a symbol in an object nothing references is never
// pulled out of the static library and so never reaches the export table.

#if defined (_WIN32)
 #pragma comment (linker, "/EXPORT:FRTSSelfTestUpdate")
#endif

extern "C" __declspec(dllexport) int FRTSSelfTestUpdate()
{
    // 0 the helper was started, 1 the manifest could not be fetched or verified,
    // 2 the manifest is not newer than this build, 3 the download failed,
    // 4 the helper could not be started
    const auto note = [] (const juce::String& line)
    {
        const auto dir = frts::Updater::stagingDir();
        dir.createDirectory();
        dir.getChildFile ("selftest.log").appendText (line + "\n");
    };

    frts::Updater::Manifest m;
    auto err = frts::Updater::fetch (m);

    if (err.isNotEmpty())
    {
        note ("fetch failed: " + err);
        return 1;
    }

    note ("manifest " + m.version + ", this build " + frts::Updater::installedVersion());

    if (m.version == frts::Updater::installedVersion())
        return 2;

    juce::File landed;
    err = frts::Updater::downloadSetup (m, nullptr, landed);

    if (err.isNotEmpty())
    {
        note ("download failed: " + err);
        return 3;
    }

    note ("downloaded and verified " + landed.getFullPathName());

    err = frts::Updater::launchInstaller (landed);

    if (err.isNotEmpty())
    {
        note ("launch failed: " + err);
        return 4;
    }

    note ("helper started for " + m.version);
    return 0;
}
