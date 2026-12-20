#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace frts
{
Processor::Processor()
    : juce::AudioProcessor (BusesProperties()
                                .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                                .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    formats.registerBasicFormats();
}

Processor::~Processor()
{
    if (worker && worker->joinable())
        worker->join();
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
    // milestone 1: the plugin does not process audio yet; it passes the host's audio through untouched
}

void Processor::loadFile (const juce::File& file)
{
    if (! file.existsAsFile()) return;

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
