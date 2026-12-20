# demucs-onnx (C++)

`include/demucs/*.hpp` is taken from https://github.com/HRSadeghi/demucs-onnx
(c) 2026 Hamidreza Sadeghi, MIT licence, see LICENSE in this directory.

It provides the STFT/ISTFT, overlap-add, resampling and ONNX session handling
that reproduce Demucs v4 preprocessing exactly. The model weights
(htdemucs, MIT) are downloaded at first run, not bundled.
