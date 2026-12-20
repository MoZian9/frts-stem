// Copyright (c) 2026 Hamidreza Sadeghi
// SPDX-License-Identifier: MIT
//
// Command line front end for the Demucs ONNX runtime.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "demucs/audio_file.hpp"
#include "demucs/resample.hpp"
#include "demucs/separator.hpp"

namespace fs = std::filesystem;
using demucs::Device;
using demucs::Separator;
using demucs::SeparatorOptions;

namespace {

struct Arguments {
    std::vector<std::string> inputs;
    std::string model;
    std::string out = "separated";
    std::string two_stems;
    demucs::audio::SampleFormat format = demucs::audio::SampleFormat::Float32;
    SeparatorOptions options;
    double limit = 0.0;
    double bench = 0.0;
    bool list_devices = false;
    bool quiet = false;
};

void usage() {
    std::cout <<
        "demucs-onnx - Demucs v4 stem separation on ONNX Runtime\n"
        "\n"
        "  demucs-onnx [options] <audio.wav> [more.wav ...]\n"
        "\n"
        "  -m, --model NAME     model name (htdemucs, htdemucs_ft, htdemucs_6s,\n"
        "                       hdemucs_mmi, mdx, mdx_extra, ...) or a path to a\n"
        "                       graph or a bag manifest. Default: htdemucs, or\n"
        "                       $DEMUCS_ONNX_MODEL\n"
        "  -o, --out DIR        output directory (default: separated)\n"
        "  -d, --device NAME    auto | cpu | cuda | tensorrt | directml | coreml | rocm\n"
        "      --device-id N    GPU index (default 0)\n"
        "  -b, --batch N        chunks per inference call (0 = 1 on CPU, 4 on GPU)\n"
        "  -t, --threads N      threads for the spectrogram and the network\n"
        "      --overlap F      chunk overlap, 0.25 matches upstream demucs\n"
        "      --format F       float | int16 | int24 (default float)\n"
        "      --two-stems NAME write only NAME and its complement\n"
        "      --limit SEC      process only the first SEC seconds\n"
        "      --fp16           allow half precision (TensorRT)\n"
        "      --cache-dir DIR  TensorRT engine cache\n"
        "      --no-pipeline    do not overlap spectrogram work with inference\n"
        "      --bench SEC      time the pipeline on SEC seconds of synthetic audio\n"
        "      --devices        list usable execution providers\n"
        "  -q, --quiet          only report errors\n"
        "  -h, --help           this text\n";
}

// Turn -m into a path. It may be a file, or just a model name: a name with no
// directory in it is looked for as <name>.onnx -- a single graph -- and then as
// <name>.json, which is how bags such as htdemucs_ft and mdx_extra arrive.
std::string find_model(std::string spec) {
    if (spec.empty()) {
        const char* env = std::getenv("DEMUCS_ONNX_MODEL");
        spec = env ? env : "htdemucs";
    }

    const fs::path given(spec);
    std::vector<std::string> names;
    if (given.has_extension()) names.push_back(spec);
    else names = {spec + ".onnx", spec + ".json"};

    std::vector<fs::path> roots{""};
    if (!given.has_parent_path()) roots = {"", "models", "../models"};

    std::vector<std::string> tried;
    for (const fs::path& root : roots) {
        for (const std::string& name : names) {
            const fs::path candidate = root.empty() ? fs::path(name) : root / name;
            if (fs::exists(candidate)) return candidate.string();
            tried.push_back(candidate.string());
        }
    }

    std::string message = "model not found: " + spec + "\ntried:\n";
    for (const std::string& path : tried) message += "  " + path + "\n";
    message += "export one with: python tools/export_onnx.py --name " + spec;
    throw std::runtime_error(message);
}

bool parse(int argc, char** argv, Arguments& args) {
    auto need = [&](int& i, const char* name) -> const char* {
        if (++i >= argc) throw std::runtime_error(std::string("missing value for ") + name);
        return argv[i];
    };

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") { usage(); return false; }
        else if (arg == "-m" || arg == "--model") args.model = need(i, "--model");
        else if (arg == "-o" || arg == "--out") args.out = need(i, "--out");
        else if (arg == "-d" || arg == "--device") {
            if (!demucs::parse_device(need(i, "--device"), args.options.session.device))
                throw std::runtime_error("unknown device");
        }
        else if (arg == "--device-id") args.options.session.device_id = std::stoi(need(i, "--device-id"));
        else if (arg == "-b" || arg == "--batch") args.options.batch = std::stoi(need(i, "--batch"));
        else if (arg == "-t" || arg == "--threads") {
            const int threads = std::stoi(need(i, "--threads"));
            args.options.dsp_threads = threads;
            args.options.session.threads = threads;
        }
        else if (arg == "--overlap") args.options.overlap = std::stof(need(i, "--overlap"));
        else if (arg == "--two-stems") args.two_stems = need(i, "--two-stems");
        else if (arg == "--limit") args.limit = std::stod(need(i, "--limit"));
        else if (arg == "--bench") args.bench = std::stod(need(i, "--bench"));
        else if (arg == "--fp16") args.options.session.fp16 = true;
        else if (arg == "--cache-dir") args.options.session.cache_dir = need(i, "--cache-dir");
        else if (arg == "--no-pipeline") args.options.pipeline = false;
        else if (arg == "--devices") args.list_devices = true;
        else if (arg == "-q" || arg == "--quiet") args.quiet = true;
        else if (arg == "--format") {
            const std::string value = need(i, "--format");
            if (value == "float") args.format = demucs::audio::SampleFormat::Float32;
            else if (value == "int16") args.format = demucs::audio::SampleFormat::Int16;
            else if (value == "int24") args.format = demucs::audio::SampleFormat::Int24;
            else throw std::runtime_error("unknown format " + value);
        }
        else if (!arg.empty() && arg[0] == '-') throw std::runtime_error("unknown option " + arg);
        else args.inputs.push_back(arg);
    }
    return true;
}

// Writes one file per stem, fed straight from the separator's sink.
class StemWriter {
public:
    StemWriter(const fs::path& directory, const std::vector<std::string>& names,
               int samplerate, int channels, demucs::audio::SampleFormat format)
        : channels_(channels) {
        fs::create_directories(directory);
        for (const auto& name : names) {
            paths_.push_back((directory / (name + ".wav")).string());
            writers_.push_back(std::make_unique<demucs::audio::WavWriter>(
                paths_.back(), samplerate, channels, format));
        }
    }

    // `data` is [stems][channels][count]; `stems` may exceed the file count
    // when two-stem mode folds the rest together.
    void write(std::int64_t count, const float* data, int stems, int keep) {
        if (keep < 0) {
            for (std::size_t s = 0; s < writers_.size(); ++s)
                writers_[s]->write(data + s * channels_ * count, count, count);
            return;
        }
        folded_.assign(static_cast<std::size_t>(channels_) * count, 0.0f);
        for (int s = 0; s < stems; ++s) {
            if (s == keep) continue;
            const float* src = data + static_cast<std::size_t>(s) * channels_ * count;
            for (std::size_t i = 0; i < folded_.size(); ++i) folded_[i] += src[i];
        }
        writers_[0]->write(data + static_cast<std::size_t>(keep) * channels_ * count,
                           count, count);
        writers_[1]->write(folded_.data(), count, count);
    }

    void close() {
        for (auto& writer : writers_) writer->close();
    }

    const std::vector<std::string>& paths() const { return paths_; }

private:
    int channels_;
    std::vector<std::string> paths_;
    std::vector<std::unique_ptr<demucs::audio::WavWriter>> writers_;
    std::vector<float> folded_;
};

int run_bench(Separator& separator, double seconds) {
    const int channels = separator.config().channels;
    const std::int64_t frames =
        static_cast<std::int64_t>(seconds * separator.config().samplerate);

    std::mt19937 rng(0);
    std::normal_distribution<float> noise(0.0f, 0.05f);
    std::vector<float> mix(static_cast<std::size_t>(channels) * frames);
    for (auto& sample : mix) sample = noise(rng);

    // One warm-up chunk so the first measured run is not paying for lazy
    // kernel selection or an engine build.
    separator.separate(mix.data(), separator.config().segment,
                       [](std::int64_t, std::int64_t, const float*) {});

    const auto started = std::chrono::steady_clock::now();
    separator.separate(mix.data(), frames, [](std::int64_t, std::int64_t, const float*) {});
    const double elapsed = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - started).count();

    std::printf("device            %s\n", demucs::device_name(separator.device()));
    std::printf("batch             %d\n", separator.batch());
    std::printf("threads           %d\n", separator.threads());
    std::printf("audio             %.1f s\n", seconds);
    std::printf("elapsed           %.2f s\n", elapsed);
    std::printf("realtime factor   %.2fx\n", seconds / elapsed);
    return 0;
}

int run(const Arguments& args) {
    if (args.list_devices) {
        for (Device device : demucs::available_devices())
            std::printf("%s\n", demucs::device_name(device));
        return 0;
    }

    // Resolved here rather than in parse(), so --devices and --help do not need a model.
    Separator separator(find_model(args.model), args.options);
    if (!args.quiet) {
        std::printf("[i] %s\n", separator.config().describe().c_str());
        std::printf("[i] device %s, batch %d, %d threads",
                    demucs::device_name(separator.device()), separator.batch(),
                    separator.threads());
        if (separator.models() > 1) std::printf(", %d models blended", separator.models());
        std::printf("\n");
    }

    if (args.bench > 0.0) return run_bench(separator, args.bench);
    if (args.inputs.empty()) {
        std::fprintf(stderr, "no input files (try --help)\n");
        return 1;
    }

    const auto& sources = separator.config().sources;
    int keep = -1;
    std::vector<std::string> names(sources.begin(), sources.end());
    if (!args.two_stems.empty()) {
        for (std::size_t i = 0; i < sources.size(); ++i)
            if (sources[i] == args.two_stems) keep = static_cast<int>(i);
        if (keep < 0) {
            std::fprintf(stderr, "unknown stem '%s'\n", args.two_stems.c_str());
            return 1;
        }
        names = {args.two_stems, "no_" + args.two_stems};
    }

    for (const std::string& input : args.inputs) {
        demucs::audio::Buffer audio = demucs::audio::load(
            input, separator.config().samplerate, separator.config().channels);
        std::int64_t frames = audio.frames;
        if (args.limit > 0.0)
            frames = std::min<std::int64_t>(
                frames, static_cast<std::int64_t>(args.limit * audio.samplerate));

        const fs::path directory = fs::path(args.out) / fs::path(input).stem();
        if (!args.quiet)
            std::printf("[i] %s: %.1fs, %d ch -> %s\n", input.c_str(),
                        static_cast<double>(frames) / audio.samplerate, audio.channels,
                        directory.string().c_str());

        StemWriter writer(directory, names, audio.samplerate, audio.channels, args.format);
        const auto started = std::chrono::steady_clock::now();

        // The input buffer is planar with a row length of audio.frames, which
        // stays right even when --limit shortens the run.
        std::vector<float> trimmed;
        const float* mix = audio.samples.data();
        if (frames != audio.frames) {
            trimmed.resize(static_cast<std::size_t>(audio.channels) * frames);
            for (int c = 0; c < audio.channels; ++c)
                std::copy_n(audio.channel(c), frames,
                            trimmed.data() + static_cast<std::size_t>(c) * frames);
            mix = trimmed.data();
        }

        separator.separate(
            mix, frames,
            [&](std::int64_t, std::int64_t count, const float* data) {
                writer.write(count, data, separator.config().num_sources(), keep);
            },
            args.quiet ? demucs::Progress() : [&](int done, int total) {
                const double elapsed = std::chrono::duration<double>(
                    std::chrono::steady_clock::now() - started).count();
                std::printf("\r    chunk %d/%d  %5.1fs elapsed, %5.1fs left   ",
                            done, total, elapsed, elapsed / done * (total - done));
                std::fflush(stdout);
            });
        writer.close();

        if (!args.quiet) {
            const double elapsed = std::chrono::duration<double>(
                std::chrono::steady_clock::now() - started).count();
            std::printf("\r[i] done in %.1fs (%.1fx realtime)%20s\n", elapsed,
                        static_cast<double>(frames) / audio.samplerate / elapsed, "");
            for (const auto& path : writer.paths()) std::printf("     %s\n", path.c_str());
        }
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 1) {
        usage();
        return 1;
    }
    try {
        Arguments args;
        if (!parse(argc, argv, args)) return 0;
        return run(args);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "error: %s\n", error.what());
        return 1;
    }
}
