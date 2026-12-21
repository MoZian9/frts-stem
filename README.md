# FRTS Stem

FRTS Stem - VST3 plugin. Windows x64.

- Loads in the host, the kiraz window in dark and light, tempo and key detection,
  file drop, recording from the host, four-stem separation, drag-out, updates.
- The model is HTDemucs (int8, ONNX Runtime, CPU) and it emits its stems in the
  order drums, bass, other, vocals; the plugin reads that order from the model's
  sidecar and maps each stem to its own row.
- Update flow: signed manifest -> setup downloaded and checked -> the helper
  (`FRTSStemUpdater.exe`) waits for the host to close, keeps the build it
  replaces, and runs the setup silently. Activation is the next host start.

Build: `.github/workflows/windows.yml`. The manifest is signed by
`tools/sign_manifest.py` from the repository's `FRTS_SIGNING_KEY` secret.
