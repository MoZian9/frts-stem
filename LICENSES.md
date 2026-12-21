# FRTS Stem — licences and notices

FRTS Stem is free software. The plugin source is published under the **GNU General
Public License v3.0** (see `LICENSE-GPL-3.0.txt`), because it is built with JUCE 8
under JUCE's GPL option. There is no paid tier and no closed component.

Third-party components:

| Component | What it does here | Licence | Source |
|---|---|---|---|
| JUCE 8.0.4 | plugin framework, UI, audio | GPL v3 (or commercial) | https://github.com/juce-framework/JUCE |
| demucs-onnx (C++ headers) | STFT, overlap-add, ONNX session handling for Demucs | MIT, (c) 2026 Hamidreza Sadeghi | https://github.com/HRSadeghi/demucs-onnx |
| HTDemucs model weights (htdemucs_int8.onnx) | stem separation | MIT, Demucs by Meta AI Research (Alexandre Défossez et al.) | https://github.com/facebookresearch/demucs |
| ONNX Runtime 1.20.1 | runs the model | MIT, (c) Microsoft Corporation | https://github.com/microsoft/onnxruntime |
| ed25519 (orlp) | verifies the update signature | zlib, (c) 2015 Orson Peters | https://github.com/orlp/ed25519 |

Full licence texts for the vendored components are in `third_party/*/LICENSE`.
The model is downloaded or installed separately and is not part of the plugin binary.
