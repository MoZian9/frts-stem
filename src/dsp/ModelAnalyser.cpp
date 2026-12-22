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
#include <memory>
#include <initializer_list>

namespace frts
{
namespace
{
    constexpr int modelRate = 22050;
    constexpr int melBins = 128;
    constexpr int chunkFrames = 1500;     // the length the beat model was trained on
    constexpr int chunkSamples = 661500;  // 30 s at the model rate, one mel block
    constexpr double fps = 50.0;

    // S-KEY's 24 labels, from the key map published with the model:
    //   A Major, Bb, B, C, C#, D, D#, E, F, F#, G, G#, then
    //   B minor, C, C#, D, D#, E, F, F#, G, G#, A, Bb
    // The result is a pitch class with C at 0, which is what Analysis::keyIndex is.
    int semitoneOf (int index)
    {
        if (index < 12) return (index + 9) % 12;    // the majors start at A
        return (index + 11) % 12;                   // the minors start at B
    }

    // tempo from the beat activations themselves: autocorrelation over the lags that
    // correspond to 50..220 BPM. Independent of peak picking, so a dropped beat
    // moves it much less than it moves a median gap.
    double bpmFromActivation (const std::vector<float>& logits)
    {
        const int n = (int) logits.size();
        if (n < 64) return 0.0;

        std::vector<double> a ((size_t) n);
        double mean = 0.0;
        for (int i = 0; i < n; ++i) { a[(size_t) i] = juce::jmax (0.0f, logits[(size_t) i]); mean += a[(size_t) i]; }
        mean /= (double) n;
        for (auto& v : a) v -= mean;

        double energy = 0.0;
        for (auto v : a) energy += v * v;
        if (energy <= 1e-9) return 0.0;

        const int minLag = (int) std::llround (fps * 60.0 / 220.0);
        const int maxLag = (int) std::llround (fps * 60.0 / 50.0);

        double best = 0.0;
        int bestLag = 0;

        for (int lag = minLag; lag <= maxLag && lag < n; ++lag)
        {
            double sum = 0.0;
            for (int i = lag; i < n; ++i) sum += a[(size_t) i] * a[(size_t) (i - lag)];
            const double r = sum / energy;

            if (r > best) { best = r; bestLag = lag; }
        }

        return bestLag > 0 ? 60.0 * fps / (double) bestLag : 0.0;
    }

    // The reading that repeats wins. Every voter offers its number and its octave
    // neighbours; the cluster with the most distinct voters takes it, and a tie
    // goes to the level nearest the median of all the voters. Never the mean.
    double voteTempo (const std::vector<double>& votes)
    {
        if (votes.empty()) return 0.0;
        if (votes.size() == 1) return votes[0];

        std::vector<double> sorted = votes;
        std::sort (sorted.begin(), sorted.end());
        const double centre = sorted[sorted.size() / 2];

        struct Cand { double value; int votes; double distance; };
        std::vector<Cand> cands;

        for (double v : votes)
        {
            if (v <= 0.0) continue;

            for (double k : { 0.5, 1.0, 2.0 })
            {
                const double folded = v * k;
                if (folded < 40.0 || folded > 240.0) continue;

                int count = 0;
                for (double w : votes)
                {
                    if (w <= 0.0) continue;
                    for (double kk : { 0.5, 1.0, 2.0 })
                        if (std::abs (w * kk - folded) <= 0.015 * folded) { ++count; break; }
                }

                cands.push_back ({ folded, count, std::abs (folded - centre) });
            }
        }

        if (cands.empty()) return votes[0];

        std::sort (cands.begin(), cands.end(), [] (const Cand& a, const Cand& b)
        {
            if (a.votes != b.votes) return a.votes > b.votes;
            return a.distance < b.distance;
        });

        const double winner = cands.front().value;

        // The half-tempo trap: two voters can agree an octave down while the beat
        // grid is right, because a strong downbeat makes the activation repeat at
        // half speed. When the winner sits under 70 BPM and twice it agrees with
        // the beat grid's own reading, the grid is the one telling the truth.
        const double grid = votes[0];
        const double doubled = winner * 2.0;

        if (winner < 70.0 && doubled <= 180.0 && grid > 0.0
            && std::abs (grid - doubled) <= 0.02 * doubled)
            return doubled;

        // The same trap the other way up: a reading at exactly double the truth
        // while the beat grid is on the right octave.
        const double halved = winner * 0.5;

        if (winner > 130.0 && halved >= 55.0 && grid > 0.0
            && std::abs (grid - halved) <= 0.02 * halved)
            return halved;

        return winner;
    }

    // ONNX Runtime takes a wide path on Windows and a UTF-8 one everywhere else
   #if defined (_WIN32)
    const wchar_t* ortPath (const juce::String& s) { return s.toWideCharPointer(); }
   #else
    const char* ortPath (const juce::String& s) { return s.toRawUTF8(); }
   #endif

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

        Ort::Session melSession (e, ortPath (melPath.getFullPathName()), opts);
        Ort::Session beatSession (e, ortPath (beatPath.getFullPathName()), opts);
        Ort::Session keySession (e, ortPath (keyPath.getFullPathName()), opts);

        int len = 0;
        auto audio = toModelRateMono (mix, sampleRate, len);
        if (len < modelRate) return false;

        const auto memInfo = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);

        // ---- log mel front end, in 30 s blocks so a long file does not need a
        // whole-file spectrogram in memory. The seams cost at most one repeated
        // frame, which is a 20 ms offset and does not move a beat.
        const char* melIn[]  = { "audio" };
        const char* melOut[] = { "mel" };

        std::vector<float> melFrames;
        int frames = 0;

        for (int start = 0; start < len; start += chunkSamples)
        {
            const int count = juce::jmin (chunkSamples, len - start);

            const std::array<int64_t, 2> audioShape { 1, (int64_t) count };
            auto audioTensor = Ort::Value::CreateTensor<float> (memInfo, audio.data() + start, (size_t) count,
                                                                audioShape.data(), audioShape.size());

            auto melResult = melSession.Run (Ort::RunOptions { nullptr }, melIn, &audioTensor, 1, melOut, 1);

            const auto melShape = melResult[0].GetTensorTypeAndShapeInfo().GetShape();   // frames x 128
            if (melShape.size() != 2 || melShape[1] != melBins) return false;

            const int got = (int) melShape[0];
            const float* melData = melResult[0].GetTensorData<float>();
            melFrames.insert (melFrames.end(), melData, melData + (size_t) got * melBins);
            frames += got;
        }

        if (frames < 16) return false;
        const float* melData = melFrames.data();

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

        // ---- three tempo estimators, and the reading that repeats wins
        std::vector<double> votes;
        votes.push_back (60.0 / median);                       // 1. the beat grid itself
        votes.push_back (bpmFromActivation (beatLogits));      // 2. its autocorrelation

        // 3. the built-in detector on the same audio, folded to this family
        {
            const auto classic = frts::analyse (audio.data(), audio.size(), (double) modelRate);
            if (classic.bpm > 0.0)
                votes.push_back (classic.bpm);
        }

        out.bpm = voteTempo (votes);
        out.tempoConfidence = (float) juce::jlimit (0.0, 1.0, (double) beats.size() / (double) juce::jmax (1, frames) * 40.0);
        out.valid = out.bpm > 0.0;

        try
        {
        // ---- key: S-KEY wants a passage, not a moment. 120 s windows keep a long
        // file out of one spectrogram and are averaged; a window shorter than 20 s
        // is skipped because the model cannot run on it.
        constexpr int keyWindow = modelRate * 120;
        constexpr int keyMin    = modelRate * 20;

        float keyProbs[24] = {};
        int keyWindows = 0;

        for (int start = 0; start < len; start += keyWindow)
        {
            const int count = juce::jmin (keyWindow, len - start);
            if (count < keyMin) break;

            std::vector<float> norm ((size_t) count);
            std::memcpy (norm.data(), audio.data() + start, (size_t) count * sizeof (float));
            float peak = 0.0f;
            for (float v : norm) peak = juce::jmax (peak, std::abs (v));
            if (peak > 0.0f) for (auto& v : norm) v /= peak;

            const std::array<int64_t, 2> kShape { 1, (int64_t) count };
            auto kTensor = Ort::Value::CreateTensor<float> (memInfo, norm.data(), norm.size(),
                                                            kShape.data(), kShape.size());

            const char* keyIn[]  = { "audio" };
            const char* keyOut[] = { "probs" };
            auto keyResult = keySession.Run (Ort::RunOptions { nullptr }, keyIn, &kTensor, 1, keyOut, 1);

            const auto probs = keyResult[0].GetTensorTypeAndShapeInfo().GetShape();
            const int classes = (int) probs[probs.size() - 1];
            if (classes != 24) continue;

            const float* p = keyResult[0].GetTensorData<float>();
            for (int i = 0; i < 24; ++i) keyProbs[i] += p[i];
            ++keyWindows;
        }

        if (keyWindows > 0)
        {
            int best = 0;
            float total = 0.0f;
            for (int i = 0; i < 24; ++i)
            {
                total += keyProbs[i];
                if (keyProbs[i] > keyProbs[best]) best = i;
            }

            out.keyIndex = semitoneOf (best);
            out.minor = (best >= 12);
            out.keyConfidence = total > 0.0f ? juce::jlimit (0.0f, 1.0f, keyProbs[best] / total) : 0.0f;
        }

        }
        catch (const std::exception&)
        {
            // the key is a bonus here: a key model that cannot run on this file
            // leaves the key empty and keeps the tempo
        }

        return true;
    }
    catch (const std::exception&)
    {
        return false;
    }
}
}
