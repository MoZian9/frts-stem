#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_core/juce_core.h>
#include <chrono>

namespace frts
{
Processor::Processor()
    : juce::AudioProcessor (BusesProperties()
                                .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                                .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    formats.registerBasicFormats();

    // finish or revert an update that was staged by the previous session
    Updater::settleOnStart();

    upWorker = std::make_unique<std::thread> ([this]
    {
        // the check runs every ten minutes, quietly, for as long as the plugin is loaded
        for (int tick = 0; ! upStop.load(); ++tick)
        {
            if (tick % 600 == 0)
                checkForUpdate();

            for (int i = 0; i < 10 && ! upStop.load(); ++i)
                std::this_thread::sleep_for (std::chrono::milliseconds (100));
        }
    });
}

void Processor::checkForUpdate()
{
    if (upState.load() == updateDownloading || upState.load() == updateDownloaded)
        return;

    Updater::Manifest m;
    const auto err = Updater::fetch (m);

    if (err.isNotEmpty())
    {
        upNote = err;
        upState = updateFailed;
        return;
    }

    {
        const juce::ScopedLock sl (upLock);
        upManifest = m;
    }

    if (m.version == juce::String (version))
    {
        if (upState.load() != updateDownloaded)
            upState = updateIdle;
        return;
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

void Processor::startUpdateDownload()
{
    if (upState.load() != updateAvailable)
        return;

    upState = updateDownloading;
    upProgress = 0.0f;

    if (upWorker && upWorker->joinable())
        upWorker->join();

    Updater::Manifest m;
    {
        const juce::ScopedLock sl (upLock);
        m = upManifest;
    }

    upWorker = std::make_unique<std::thread> ([this, m]
    {
        juce::File landed;
        const auto err = Updater::download (m, false,
                                            [this] (double p) { upProgress = (float) p; },
                                            landed);

        if (err.isNotEmpty())
        {
            const juce::ScopedLock sl (upLock);
            upNote = err;
            upState = updateFailed;
            return;
        }

        const auto swap = Updater::stageBinaryForNextStart (landed, m);

        if (swap.isNotEmpty())
        {
            const juce::ScopedLock sl (upLock);
            upNote = swap;
            upState = updateFailed;
            return;
        }

        upState = updateDownloaded;

        // the model is data: it never waits for a restart
        juce::File modelLanded;
        Updater::download (m, true, nullptr, modelLanded);
    });
}

Processor::~Processor()
{
    upStop = true;

    if (upWorker && upWorker->joinable())
        upWorker->join();

    cancelSeparation();

    if (worker && worker->joinable())
        worker->join();

    if (sepWorker && sepWorker->joinable())
        sepWorker->join();
}

juce::File Processor::modelFile() const
{
    return juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory)
             .getChildFile ("FRTS Stem")
             .getChildFile ("models")
             .getChildFile ("htdemucs_int8.onnx");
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

void Processor::startSeparation()
{
    if (! hasAudio())
        return;

    cancelSeparation();

    stemError = {};
    stemProgress = 0.0f;
    stemState = separatingStems;

    juce::AudioBuffer<float> mixCopy;
    mixCopy.makeCopyOf (audio);
    const double rate = audioRate;

    sepWorker = std::make_unique<std::thread> ([this, mixCopy, rate]() mutable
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

        // peaks for the drawing, then hand the stems over
        for (int s = 0; s < StemSeparator::numStems; ++s)
        {
            auto& pk = stemPk[(size_t) s];
            pk.assign (256, 0.0f);
            const int len = out[(size_t) s].getNumSamples();
            const int per = juce::jmax (1, len / (int) pk.size());

            for (size_t b = 0; b < pk.size(); ++b)
            {
                const int start = (int) b * per;
                const int n = juce::jmin (len, start + per) - start;
                if (n <= 0) break;
                float m = 0.0f;
                for (int ch = 0; ch < out[(size_t) s].getNumChannels(); ++ch)
                    m = juce::jmax (m, out[(size_t) s].getMagnitude (ch, start, n));
                pk[b] = m;
            }
        }

        stems = std::move (out);
        stemState = stemsReady;
    });
}

void Processor::prepareToPlay (double, int) {}

void Processor::releaseResources() {}

bool Processor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    if (! playing.load())
        return;

    const int which = preview.load();
    const juce::AudioBuffer<float>* source = &audio;

    if (which >= 0 && which < StemSeparator::numStems && stemState.load() == stemsReady)
        source = &stems[(size_t) which];

    const juce::AudioBuffer<float>& src = *source;
    const int total = src.getNumSamples();
    int pos = (int) playPos.load();

    if (total <= 0 || pos >= total)
    {
        playing = false;
        return;
    }

    const int todo = juce::jmin (buffer.getNumSamples(), total - pos);
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        const int srcCh = juce::jmin (ch, src.getNumChannels() - 1);
        if (srcCh >= 0)
            buffer.copyFrom (ch, 0, src, srcCh, pos, todo);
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

void Processor::loadFile (const juce::File& file)
{
    if (! file.existsAsFile()) return;

    playing = false;
    playPos = 0;
    cancelSeparation();
    stemState = noStems;
    stemProgress = 0.0f;
    stemError = {};

    if (auto* reader = formats.createReaderFor (file))
    {
        std::unique_ptr<juce::AudioFormatReader> r (reader);
        const auto len = (int) juce::jmin ((juce::int64) (60 * r->sampleRate), r->lengthInSamples);
        audio.setSize ((int) r->numChannels, len);
        audio.clear();
        r->read (&audio, 0, len, 0, true, true);
        audioRate = r->sampleRate;
        fileName = file.getFileName();
        analysis = Analysis();

        peaks.assign (256, 0.0f);
        if (len > 0)
        {
            const int per = juce::jmax (1, len / (int) peaks.size());
            for (size_t b = 0; b < peaks.size(); ++b)
            {
                const int start = (int) b * per;
                const int n = juce::jmin (len, start + per) - start;
                if (n <= 0) break;
                float m = 0.0f;
                for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                    m = juce::jmax (m, audio.getMagnitude (ch, start, n));
                peaks[b] = m;
            }
        }

        analyseAsync();
    }
}

void Processor::analyseAsync()
{
    if (analysing.exchange (true)) return;
    if (worker && worker->joinable()) worker->join();

    // mix to mono for analysis
    const int n = audio.getNumSamples();
    if (n <= 0) { analysing = false; return; }

    std::vector<float> mono ((size_t) n, 0.0f);
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        const auto* src = audio.getReadPointer (ch);
        for (int i = 0; i < n; ++i) mono[(size_t) i] += src[i] / (float) audio.getNumChannels();
    }
    const double sr = audioRate;

    worker = std::make_unique<std::thread> ([this, mono = std::move (mono), sr]
    {
        const auto a = analyse (mono.data(), mono.size(), sr);
        analysis = a;
        analysing = false;
    });
}

juce::String Processor::loadedMeta() const
{
    if (! hasAudio()) return {};
    const int totalSeconds = (int) (loadedSeconds() + 0.5);
    const juce::String mmss = juce::String (totalSeconds / 60) + ":" + juce::String (totalSeconds % 60).paddedLeft ('0', 2);
    return mmss + " · " + juce::String (audioRate / 1000.0, 1) + " kHz · "
           + (audio.getNumChannels() > 1 ? juce::String::fromUTF8 (u8"ستيريو") : juce::String::fromUTF8 (u8"مونو"));
}

double Processor::loadedSeconds() const
{
    return audioRate > 0.0 ? (double) audio.getNumSamples() / audioRate : 0.0;
}

void Processor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree state ("FRTSStem");
    state.setProperty ("theme", (int) themeChoice.load(), nullptr);
    state.setProperty ("tab",   (int) activeTab.load(), nullptr);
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
        }
    }
}

juce::AudioProcessorEditor* Processor::createEditor()
{
    return new Editor (*this);
}

} // namespace frts

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new frts::Processor();
}
