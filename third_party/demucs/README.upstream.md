# demucs-onnx (C++)

Demucs v4 stem separation as a header-only C++17 library plus a command line
tool. ONNX Runtime is the only dependency; the FFT, the spectrogram, the
overlap-add, the WAV codec and the resampler are all in this directory.

The same source builds for Windows, Linux and macOS, on CPU or on CUDA,
TensorRT, DirectML, ROCm and CoreML.

## Build

You need CMake 3.18+, a C++17 compiler, and an unpacked ONNX Runtime release.

```bash
# grab a runtime once (pick the build that matches your hardware)
curl -L -o ort.tgz https://github.com/microsoft/onnxruntime/releases/download/v1.20.1/onnxruntime-linux-x64-1.20.1.tgz
mkdir -p third_party/onnxruntime && tar xzf ort.tgz -C third_party/onnxruntime --strip-components=1

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

`third_party/onnxruntime` is searched by default; anywhere else, pass
`-DONNXRUNTIME_ROOT=/path/to/onnxruntime`.

**Windows**

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DONNXRUNTIME_ROOT=C:/onnxruntime
cmake --build build --config Release --parallel
```

The runtime DLLs are copied next to the executable, so `build\Release\demucs-onnx.exe`
runs as it stands.

**GPU builds.** CUDA, TensorRT and ROCm need no build flags — download the
matching ONNX Runtime package (`onnxruntime-linux-x64-gpu-*`,
`onnxruntime-win-x64-gpu-*`) and pick the provider at run time with `-d`.
DirectML and CoreML need their own headers, so they are behind options:

```bash
cmake -S . -B build -DDEMUCS_WITH_DML=ON        # Windows, any vendor's GPU
cmake -S . -B build -DDEMUCS_WITH_COREML=ON     # macOS / iOS
```

Two things about the GPU package that cost an afternoon to find out:

- **The `-gpu-` archive stops at 1.26.0.** Releases from 1.27 on publish no
  `onnxruntime-win-x64-gpu-*.zip` at all, so that is the version to fetch for a
  C++ CUDA build.
- **The CUDA provider needs cuDNN and cuBLAS on the library path**, and the
  package does not carry them. The toolkit is one way; the lighter one is
  NVIDIA's own redistributable wheels, which need no administrator:

  ```bash
  pip install nvidia-cuda-runtime-cu12 nvidia-cublas-cu12 nvidia-cufft-cu12 \
              nvidia-curand-cu12 nvidia-cudnn-cu12
  # then put the nvidia/*/bin directories from site-packages on PATH
  ```

  Without them the session refuses to start, names the DLL it could not find,
  and falls back to the CPU rather than dying.

**TensorRT** is worth 1.44x over the CUDA provider on this model, and 2.38x
alongside a half-precision graph and a batch of 4 -- a five-minute track in
2.3 s. The GPU
package ships the provider but not TensorRT itself:

```bash
pip install --extra-index-url https://pypi.nvidia.com tensorrt-cu12-libs==10.13.3.9
# put site-packages/tensorrt_libs on PATH too
./build/demucs-onnx song.wav -d tensorrt --cache-dir .trtcache -m models/htdemucs_fp16.onnx
```

Match the major version to the runtime: 1.26 looks for `nvinfer_10.dll`, so
TensorRT 10.x. The first run builds an engine, which takes minutes; `--cache-dir`
means it happens once.

Do **not** pass `--fp16` to TensorRT on this model. It sets `trt_fp16_enable`,
TensorRT overflows, and every output sample comes back NaN. Use the graph from
`export_onnx.py --fp16` instead, which keeps the delicate layers in fp32 and
runs at the same speed. The separator checks its first batch and stops with an
explanation if a provider does this, rather than writing four files of silence.

Other options: `-DDEMUCS_BUILD_TESTS=OFF` to skip the self-test,
`-DDEMUCS_NATIVE_ARCH=ON` for `-march=native`.

## Get the model

The graph is exported once with the Python tooling in this repository:

```bash
cd ../python
pip install -r requirements-export.txt
python tools/export_onnx.py --name htdemucs --out ../models
```

That produces `models/htdemucs.onnx` and `models/htdemucs.json`. The tool finds
them via `-m`, `$DEMUCS_ONNX_MODEL`, or `models/htdemucs.onnx` relative to the
working directory.

## Run

```bash
# four stems, best available device
./build/demucs-onnx song.wav -o separated

# explicit GPU, four chunks per inference call
./build/demucs-onnx song.wav -d cuda -b 4

# vocals plus everything else, 16-bit output
./build/demucs-onnx song.wav --two-stems vocals --format int16

# how fast is this machine?
./build/demucs-onnx --bench 60 -d cuda -b 4

./build/demucs-onnx --devices
./build/demucs-onnx --help
```

Input is WAV (PCM 8/16/24/32 or IEEE float, any sample rate, any channel
count — it is resampled and remixed as needed). For compressed formats, decode
first: `ffmpeg -i song.mp3 -ar 44100 -ac 2 song.wav`.

## Use it as a library

Everything is header-only; add `include/` to your include path and link
ONNX Runtime.

```cpp
#include "demucs/resample.hpp"
#include "demucs/separator.hpp"

demucs::SeparatorOptions options;
options.session.device = demucs::Device::Cuda;
options.batch = 4;

demucs::Separator separator("models/htdemucs.onnx", options);
const auto audio = demucs::audio::load("song.wav",
                                       separator.config().samplerate,
                                       separator.config().channels);

separator.separate(audio.samples.data(), audio.frames,
                   [&](std::int64_t offset, std::int64_t count, const float* data) {
                       // data is [sources][channels][count], planar.
                       // Spans arrive in order and never overlap.
                   });
```

`separate_to_buffer()` is there when you would rather have the whole result at
once, laid out as `[sources][channels][samples]`.

With CMake:

```cmake
add_subdirectory(path/to/cpp)
target_link_libraries(your_target PRIVATE demucs_onnx ONNXRuntime::ONNXRuntime)
```

## How it works

`torch.stft` and `torch.istft` have no ONNX equivalent — there is no ISTFT
operator at all — so the model is cut at the complex boundary:

| stage | where |
|---|---|
| STFT, CaC packing | `spectrogram.hpp` (radix-2 real FFT in `fft.hpp`) |
| conv encoder → cross-domain transformer → conv decoder | ONNX Runtime |
| ISTFT, overlap-add, cross-fade | `spectrogram.hpp`, `overlap_add.hpp` |

The graph takes `mix [B, 2, 343980]` and `mag [B, 4, 2048, 336]` and returns
`spec [B, 4, 4, 2048, 336]` and `wav [B, 4, 2, 343980]`; the host computes
`stem[s] = wav[s] + ISTFT(spec[s])`.

Three things differ from how upstream demucs runs the same model. None of
them made it faster -- measured on an RTX 4080, PyTorch on CUDA is about
20 % ahead and the two are level on the CPU -- but they are what lets it
run without PyTorch at all:

- **Batching.** Consecutive chunks can go into one inference call, which
  upstream cannot do at all. On an RTX 4080 it measured no faster than one
  chunk at a time; it is a knob for accelerators where per-call overhead bites.
- **Pipelining.** The spectrogram of the next batch is built on a worker thread
  while the current batch is in the network.
- **Streaming.** Once a sample can no longer be touched by a later chunk it is
  written out and dropped, so peak memory is flat in track length.

Nothing here changes the arithmetic: the chunk offsets, the triangular
cross-fade and the global normalisation are demucs' own, so the output matches
`apply_model(split=True, shifts=0)` to within float32 rounding.

## Tuning

| flag | effect |
|---|---|
| `-b/--batch` | chunks per inference call. Worth 1.07x on TensorRT and nothing on the CUDA and DirectML providers, measured on an RTX 4080; batch 16 at fp32 on CUDA runs a 12 GB card out of VRAM. `--bench` settles it for your hardware. |
| `--overlap` | 0.25 matches upstream. 0.1 cuts inference calls by about a fifth and is inaudible on most material; 0.0 is audibly worse at the seams. |
| `-t/--threads` | sizes both the ONNX Runtime intra-op pool and the spectrogram pool. Defaults to all cores. |
| `--fp16` | half precision for TensorRT. Pair it with an fp16 graph on CUDA or DirectML. |
| `--cache-dir` | TensorRT engine cache; the first run pays the build, later runs start immediately. |
| `--no-pipeline` | serialise the spectrogram and the network. Useful when profiling. |

## Memory

Weights are memory-mapped by ONNX Runtime. What this code allocates scales with
the batch size, not with the track:

```
spec tensor        44 MB per batch item
waveform tensors   11 MB per batch item
overlap window     11 MB + 5 MB per extra batch item
decoded input       8 MB per minute of stereo audio
```

Only the decoded input grows with length. For very long files on a small
device, decode in pieces and call `separate()` per piece.

## Tests

```bash
ctest --test-dir build -C Release --output-on-failure
# or run it directly:
./build/demucs_dsp_test
```

The self-test needs no model and no ONNX Runtime. It checks the FFT against a
direct DFT, the spectrogram round trip (>130 dB in the interior — the transform
deliberately drops the Nyquist bin and two frames at each edge, exactly as
`HTDemucs._spec` does), that a batched forward equals separate single calls,
that cross-faded chunks sum back to unity, and that the WAV codec and the
resampler are sane. It is the first thing to run when a port misbehaves.

## Layout

```
include/demucs/
  fft.hpp            radix-2 real FFT, numpy conventions
  spectrogram.hpp    STFT/ISTFT with demucs' padding, batched and threaded
  overlap_add.hpp    sliding weighted overlap-add and the cross-fade window
  model_config.hpp   geometry from the graph, stem names from the sidecar
  session.hpp        ONNX Runtime session and provider selection
  separator.hpp      chunking, batching, pipelining, streaming
  audio_file.hpp     RIFF/WAVE reading and incremental writing
  resample.hpp       windowed-sinc rate conversion
  thread_pool.hpp    the pool the spectrogram runs on
src/
  main.cpp           command line
  test_dsp.cpp       self-test
```
