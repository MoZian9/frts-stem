#include "Separator.h"
#include "demucs/separator.hpp"
#include <vector>
#include <string>
#include <cstring>
#include <mutex>

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace frts
{
namespace
{
    constexpr int modelRate = 44100;

    // the folder the plugin module itself lives in: that is where the runtime DLL sits
    juce::File moduleDir()
    {
       #if JUCE_WINDOWS
        HMODULE h = nullptr;
        if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                                    | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                (LPCWSTR) &moduleDir, &h) != 0)
        {
            wchar_t buf[MAX_PATH] = {};
            if (GetModuleFileNameW (h, buf, MAX_PATH) > 0)
                return juce::File (juce::String (buf)).getParentDirectory();
        }
       #endif
        return {};
    }

    // Which of the model's output planes belongs in which row of the plugin.
    // Filled from the sidecar's source names; anything unrecognised keeps its
    // own index so nothing is silently dropped.
    std::array<int, 4> mapSources (const std::vector<std::string>& modelOrder)
    {
        const char* ours[4] = { "vocals", "drums", "bass", "other" };
        std::array<int, 4> map { 0, 1, 2, 3 };

        if (modelOrder.size() < 4)
            return map;

        for (int row = 0; row < 4; ++row)
        {
            int found = -1;
            for (int m = 0; m < (int) modelOrder.size(); ++m)
                if (modelOrder[(size_t) m] == ours[row])
                    found = m;

            map[(size_t) row] = found >= 0 ? found : row;
        }

        return map;
    }
}

const char* StemSeparator::stemName (int i)
{
    static const char* names[4] = { "vocals", "drums", "bass", "other" };
    return names[juce::jlimit (0, 3, i)];
}

const char* StemSeparator::stemNameAr (int i)
{
    static const char* names[4] = { u8"فوكال", u8"درامز", u8"باس", u8"غيرها" };
    return names[juce::jlimit (0, 3, i)];
}

juce::String StemSeparator::run (const juce::AudioBuffer<float>& mix,
                                 double sampleRate,
                                 const juce::File& modelPath,
                                 const std::function<void (float)>& progress,
                                 const std::atomic<bool>& cancel,
                                 std::array<juce::AudioBuffer<float>, numStems>& out)
{
    if (mix.getNumSamples() <= 0 || mix.getNumChannels() <= 0)
        return "no audio";

    if (! modelPath.existsAsFile())
        return "model missing";

   #if JUCE_WINDOWS
    // checked before anything touches the ONNX API, so the failure is a message
    // in the window, not a module that cannot load
    const auto dir = moduleDir();
    if (dir != juce::File() && ! dir.getChildFile ("onnxruntime.dll").existsAsFile())
        return "runtime missing";

    // Load the runtime that sits beside the plugin, by full path, once. The module
    // is delay-linked against onnxruntime.dll, and a host that resolves that name
    // through PATH can otherwise pick up a different build of it: the runner's own
    // helper did exactly that and got 1.17.1 instead of the 1.20.1 in the bundle.
    if (dir != juce::File())
    {
        static std::once_flag once;
        std::call_once (once, [dir]
        {
            LoadLibraryExW (dir.getChildFile ("onnxruntime.dll").getFullPathName().toWideCharPointer(),
                            nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        });
    }
   #endif

    if (sampleRate <= 0.0)
        return "bad sample rate";

    // 1. bring the mix to 44.1 kHz stereo, planar
    const int n = mix.getNumSamples();
    const int outLen = (int) std::llround ((double) n * (double) modelRate / sampleRate);

    juce::AudioBuffer<float> at44 (2, outLen);
    at44.clear();

    for (int ch = 0; ch < 2; ++ch)
    {
        const int srcCh = juce::jmin (ch, mix.getNumChannels() - 1);
        juce::LagrangeInterpolator interp;
        interp.reset();
        interp.process (sampleRate / (double) modelRate,
                        mix.getReadPointer (srcCh), at44.getWritePointer (ch), outLen);
    }

    std::vector<float> planar ((size_t) 2 * (size_t) outLen, 0.0f);
    for (int ch = 0; ch < 2; ++ch)
        std::copy (at44.getReadPointer (ch), at44.getReadPointer (ch) + outLen,
                   planar.begin() + (size_t) ch * (size_t) outLen);

    // 2. run the model
    demucs::SeparatorOptions options;
    options.batch = 1;
    options.overlap = 0.25f;

    std::vector<float> stemsPlanar;
    std::array<int, 4> sourceMap { 0, 1, 2, 3 };

    try
    {
        demucs::Separator sep (modelPath.getFullPathName().toStdString(), options);
        sourceMap = mapSources (sep.config().sources);

        auto sink = [&stemsPlanar, &sourceMap, outLen] (std::int64_t offset, std::int64_t count, const float* data)
        {
            const int chans = 2;
            if (stemsPlanar.empty())
                stemsPlanar.assign ((size_t) numStems * chans * (size_t) outLen, 0.0f);

            for (int row = 0; row < numStems; ++row)
            {
                const int s = sourceMap[(size_t) row];
                for (int ch = 0; ch < chans; ++ch)
                {
                    const auto* src = data + ((size_t) s * chans + (size_t) ch) * (size_t) count;
                    auto* dst = stemsPlanar.data()
                                + ((size_t) row * chans + (size_t) ch) * (size_t) outLen
                                + (size_t) offset;
                    const auto avail = juce::jmin ((std::int64_t) count, (std::int64_t) outLen - offset);
                    if (avail > 0)
                        std::memcpy (dst, src, sizeof (float) * (size_t) avail);
                }
            }
        };

        auto prog = [&progress, &cancel] (int done, int total)
        {
            if (progress && total > 0)
                progress ((float) done / (float) total);

            if (cancel.load())
                throw std::runtime_error ("cancelled");
        };

        sep.separate (planar.data(), (std::int64_t) outLen, sink, prog);
    }
    catch (const std::exception& e)
    {
        const juce::String msg (e.what());
        if (msg.containsIgnoreCase ("cancel"))
            return "cancelled";
        return msg.isNotEmpty() ? msg : juce::String ("separation failed");
    }

    if (stemsPlanar.empty())
        return "no output";

    // 3. back to the mix's sample rate
    for (int s = 0; s < numStems; ++s)
    {
        auto& dst = out[(size_t) s];
        dst.setSize (2, n);
        dst.clear();

        for (int ch = 0; ch < 2; ++ch)
        {
            const auto* src = stemsPlanar.data()
                              + ((size_t) s * 2 + (size_t) ch) * (size_t) outLen;
            juce::LagrangeInterpolator interp;
            interp.reset();
            interp.process ((double) modelRate / sampleRate, src, dst.getWritePointer (ch), n);
        }
    }

    if (progress)
        progress (1.0f);

    return {};
}
}
