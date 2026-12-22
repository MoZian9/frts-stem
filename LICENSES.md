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
| Signalsmith Stretch 1.3.2 | pitch and time change for the melody section | MIT, (c) 2022 Geraint Luff / Signalsmith Audio Ltd | https://github.com/Signalsmith-Audio/signalsmith-stretch |
| Signalsmith Linear 0.6.6 | STFT the stretcher is built on | MIT, (c) 2025 Signalsmith Audio | https://github.com/Signalsmith-Audio/linear |

Full licence texts for the vendored components are in `third_party/*/LICENSE`.
The model is downloaded or installed separately and is not part of the plugin binary.
| Beat This! (beat and downbeat tracking) | beats and tempo | MIT | https://github.com/CPJKU/beat_this |
| Beat This! ONNX conversion | model files | MIT | https://huggingface.co/nilsbc/beat-this-onnx |
| S-KEY (musical key detection) | key | MIT | https://github.com/deezer/skey |
| S-KEY ONNX conversion | model file | MIT | https://huggingface.co/musetric/skey-onnx |

The beat and key models are MIT-licensed and run locally on the ONNX Runtime that
already ships with the plugin. They are downloaded at build time and pinned by
SHA-256; nothing is fetched at run time and no audio leaves the machine.
