#include "ModelAnalyser.h"
#include "OrtRuntime.h"

#include <onnxruntime_cxx_api.h>
#include <vector>
#include <string>
#include <array>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <mutex>

namespace frts
{
namespace
{
    constexpr int modelRate = 22050;
    constexpr int melBins = 128;
    constexpr int chunkFrames = 1500;     // the length the beat model was trained on
    constexpr double fps = 50.0;

    // the key order S-KEY's softmax uses
    const char* keyOrder[24] = {
        "A", "A#", "B", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#",
        "A", "A#", "B", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#"
    };
    // S-KEY's own labels: A Major, Bb Major, B Major, C Major, C# Major, D Major,
    // D# Major, E Major, F Major, F# Major, G Major, G# Major, then the minors in
    // the same order starting at B minor.
    int semitoneOf (int index)
    {
        // 0 -> A, 1 -> Bb (10), 2 -> B, 3 -> C, 4 -> C#, 5 -> D, 6 -> Eb, 7 -> E,
        // 8 -> F, 9 -> F#, 10 -> G, 11 -> Ab; the minors repeat the same run
        static const int pc[12] = { 9, 10, 11, 0, 1, 2, 3, 4, 5, 6, 7, 8 };
        return pc[index % 12];
    }

    std::once_flag envOnce;
    std::unique_ptr<Ort::Env> env;

    Ort::Env& ortEnv()
    {
        std::call_once (envOnce, []
        {
            env = std::make_unique<Ort::Env> (ORT_LOGGING_LEVEL_WARNING, "BimboStem");
        });
        return *env;
    }

    std::vector<float> toModelRateMono (const juce::AudioBuffer<float>& mix, double sampleRate, int& outLen)
    {
        const int n = mix.getNumSamples();
        outLen = (int) std::llround ((double) n * (double) modelRate / juce::jmax (1.0, sampleRate));

        std::vector<float> mono ((size_t) juce::jmax (1, outLen), 0.0f);
        if (n <= 0) return mono;

        std::vector<float> src ((size_t) n, 0.0f);
        const int chans = mix.getNumChannels();
        for (int ch = 0; ch < chans; ++ch)
        {
            const auto* p = mix.getReadPointer (ch);
            for (int i = 0; i < n; ++i) src[(size_t) i] += p[i] / (float) chans;
        }

        juce::LagrangeInterpolator interp;
        interp.reset();
        interp.process (sampleRate / (double) modelRate, src.data(), mono.data(), outLen);
        return mono;
    }

    // peaks exactly as Beat This! post-processes them: a local maximum within
    // +/-3 frames whose logit is above zero, then adjacent peaks merged
    std::vector<int> peaksOf (const std::vector<float>& logits)
    {
        std::vector<int> peaks;
        const int n = (int) logits.size();

        for (int i = 0; i < n; ++i)
        {
            if (logits[(size_t) i] <= 0.0f) continue;

            float best = logits[(size_t) i];
            for (int k = juce::jmax (0, i - 3); k <= juce::jmin (n - 1, i + 3); ++k)
                best = juce::jmax (best, logits[(size_t) k]);

            if (logits[(size_t) i] >= best)
                peaks.push_back (i);
        }

        std::vector<int> merged;
        for (int p : peaks)
            if (merged.empty() || p - merged.back() > 1)
                merged.push_back (p);

        return merged;
    }
}

bool analyseWithModels (const juce::AudioBuffer<float>& mix, double sampleRate,
                        const juce::File& modelsDir, Analysis& out)
{
    const auto melPath   = modelsDir.getChildFile ("logmel.onnx");
    const auto beatPath  = modelsDir.getChildFile ("beat_this_small0.onnx");
    const auto keyPath   = modelsDir.getChildFile ("skey.onnx");

    if (! melPath.existsAsFile() || ! beatPath.existsAsFile() || ! keyPath.existsAsFile())
        return false;

    if (ort::ensureLoaded().isNotEmpty())
        return false;

    if (mix.getNumSamples() <= 0 || sampleRate <= 0.0)
        return false;

    try
    {
        auto& e = ortEnv();
        Ort::SessionOptions opts;
        opts.SetIntraOpNumThreads (1);
        opts.SetGraphOptimizationLevel (GraphOptimizationLevel::ORT_ENABLE_ALL);

        Ort::Session melSession (e, melPath.getFullPathName().toWideCharPointer(), opts);
        Ort::Session beatSession (e, beatPath.getFullPathName().toWideCharPointer(), opts);
        Ort::Session keySession (e, keyPath.getFullPathName().toWideCharPointer(), opts);

        int len = 0;
        auto audio = toModelRateMono (mix, sampleRate, len);
        if (len < modelRate) return false;

        const auto memInfo = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);

        // ---- log mel front end
        const std::array<int64_t, 2> audioShape { 1, (int64_t) len };
        auto audioTensor = Ort::Value::CreateTensor<float> (memInfo, audio.data(), audio.size(),
                                                            audioShape.data(), audioShape.size());

        const char* melIn[]  = { "audio" };
        const char* melOut[] = { "mel" };
        auto melResult = melSession.Run (Ort::RunOptions { nullptr }, melIn, &audioTensor, 1, melOut, 1);

        auto melInfo = melResult[0].GetTensorTypeAndShapeInfo();
        const auto melShape = melInfo.GetShape();          // frames x 128
        if (melShape.size() != 2 || melShape[1] != melBins) return false;

        const int frames = (int) melShape[0];
        const float* melData = melResult[0].GetTensorData<float>();

        // ---- beat and downbeat logits, in the model's own chunk length
        std::vector<float> beatLogits, downLogits;
        beatLogits.reserve ((size_t) frames);
        downLogits.reserve ((size_t) frames);

        const char* beatIn[]   = { "mel" };
        const char* beatOut[]  = { "beat_logits", "downbeat_logits" };

        for (int start = 0; start < frames; start += chunkFrames)
        {
            const int count = juce::jmin (chunkFrames, frames - start);
            if (count < 8) break;

            std::vector<float> chunk ((size_t) count * melBins);
            std::memcpy (chunk.data(), melData + (size_t) start * melBins,
                         (size_t) count * melBins * sizeof (float));

            const std::array<int64_t, 3> shape { 1, (int64_t) count, melBins };
            auto t = Ort::Value::CreateTensor<float> (memInfo, chunk.data(), chunk.size(),
                                                      shape.data(), shape.size());

            auto res = beatSession.Run (Ort::RunOptions { nullptr }, beatIn, &t, 1, beatOut, 2);

            const auto bShape = res[0].GetTensorTypeAndShapeInfo().GetShape();
            const int bCount = (int) bShape[bShape.size() - 1];
            const float* bp = res[0].GetTensorData<float>();
            const float* dp = res[1].GetTensorData<float>();

            beatLogits.insert (beatLogits.end(), bp, bp + bCount);
            downLogits.insert (downLogits.end(), dp, dp + bCount);
        }

        if (beatLogits.size() < 16) return false;

        const auto beats = peaksOf (beatLogits);
        if (beats.size() < 6) return false;

        std::vector<double> gaps;
        for (std::size_t i = 1; i < beats.size(); ++i)
            gaps.push_back ((double) (beats[i] - beats[i - 1]) / fps);

        std::sort (gaps.begin(), gaps.end());
        const double median = gaps[gaps.size() / 2];
        if (median <= 0.0) return false;

        out.bpm = 60.0 / median;
        out.tempoConfidence = (float) juce::jlimit (0.0, 1.0, (double) beats.size() / (double) juce::jmax (1, frames) * 40.0);
        out.valid = true;

        // ---- key
        std::vector<float> norm = audio;
        float peak = 0.0f;
        for (float v : norm) peak = juce::jmax (peak, std::abs (v));
        if (peak > 0.0f) for (auto& v : norm) v /= peak;

        const std::array<int64_t, 2> kShape { 1, (int64_t) norm.size() };
        auto kTensor = Ort::Value::CreateTensor<float> (memInfo, norm.data(), norm.size(),
                                                        kShape.data(), kShape.size());

        const char* keyIn[]  = { "audio" };
        const char* keyOut[] = { "probs" };
        auto keyResult = keySession.Run (Ort::RunOptions { nullptr }, keyIn, &kTensor, 1, keyOut, 1);

        const auto kInfo = keyResult[0].GetTensorTypeAndShapeInfo();
        const auto probs = kInfo.GetShape();
        const int classes = (int) probs[probs.size() - 1];
        if (classes != 24) return true;      // tempo stands, key left at its default

        const float* p = keyResult[0].GetTensorData<float>();
        int best = 0;
        for (int i = 1; i < classes; ++i) if (p[i] > p[best]) best = i;

        out.keyIndex = semitoneOf (best);
        out.minor = (best >= 12);
        out.keyConfidence = juce::jlimit (0.0f, 1.0f, p[best]);
        (void) keyOrder;
        return true;
    }
    catch (const std::exception&)
    {
        return false;
    }
}
}
