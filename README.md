# Bimbo Stem

Bimbo Stem - VST3 plugin, FRTS Audio Labs. Windows x64.

- Loads in the host, the kiraz window in dark and light, tempo and key detection,
  file drop, recording from the host, four-stem separation, drag-out, updates.
- A stem row plays its own audio: the play control in the row starts and stops
  that stem and the row carries its play position. The same row drags out the
  file it plays.
- A stem's width follows the source: a stereo source gives stereo stems, and the
  MONO/STEREO cell writes a genuinely single-channel file when set to mono. A
  mono source stays mono and the cell is disabled, because there is no second
  channel to invent. The row reads the width back from the written file, so it
  cannot show one width while handing over another.
- The tabs select work, not layout: stems only separates without the tempo/key
  analysis, tempo and key analyses without separating, both does both.
- The model is HTDemucs (int8, ONNX Runtime, CPU) and it emits its stems in the
  order drums, bass, other, vocals; the plugin reads that order from the model's
  sidecar and maps each stem to its own row.
- Update flow: signed manifest -> setup downloaded and checked -> the helper
  (`FRTSStemUpdater.exe`) waits for the host to close, keeps the build it
  replaces, and runs the setup silently. Activation is the next host start.

Host contract: a plain VST3 effect (category Fx), 64-bit, one main input and one
main output of the same width, mono through 7.1. It is not tuned to any host and
carries no host-specific code: the audio input is what the track feeds the insert,
and the drag-out is an ordinary Windows file drop of a written WAV. Cubase 16 is
the host it is tested against.

Build: `.github/workflows/windows.yml`. The manifest is signed by
`tools/sign_manifest.py` from the repository's `FRTS_SIGNING_KEY` secret.
