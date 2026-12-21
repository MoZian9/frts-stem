#!/usr/bin/env python3
"""One pass rename: FRTS Stem -> Bimbo Stem, FRTS -> FRTS Audio Labs.

usage: python tools/rename_to_bimbo.py <version> [mark.png]

Touches every user-visible string at once so the window, the plugin list entry,
the setup program, the installer publisher and the data folder cannot disagree.
"""
import pathlib
import shutil
import sys

ver = sys.argv[1]
mark = sys.argv[2] if len(sys.argv) > 2 else None

def edit(path, pairs):
    p = pathlib.Path(path)
    s = p.read_text()
    for old, new in pairs:
        if old not in s:
            raise SystemExit(f"{path}: not found: {old!r}")
        s = s.replace(old, new)
    p.write_text(s)

edit('CMakeLists.txt', [
    ('COMPANY_NAME "FRTS"', 'COMPANY_NAME "FRTS Audio Labs"'),
    ('BUNDLE_ID "com.frtsaudio.frtsstem"', 'BUNDLE_ID "com.frtsaudiolabs.bimbostem"'),
    ('PRODUCT_NAME "FRTS Stem"', 'PRODUCT_NAME "Bimbo Stem"'),
    ('    VERSION 1.3.0\n', f'    VERSION {ver}\n'),
    ('FRTS_VERSION="1.3.0"', f'FRTS_VERSION="{ver}"'),
    ('project(FRTSStem VERSION 1.3.0', f'project(FRTSStem VERSION {ver}'),
    ('VST3/FRTS Stem.vst3', 'VST3/Bimbo Stem.vst3'),
    ('set_target_properties(FRTSStemUpdater PROPERTIES WIN32_EXECUTABLE TRUE)',
     'set_target_properties(FRTSStemUpdater PROPERTIES WIN32_EXECUTABLE TRUE OUTPUT_NAME "BimboStemUpdater")'),
])

edit('src/PluginProcessor.h', [
    ('const juce::String getName() const override { return "FRTS Stem"; }',
     'const juce::String getName() const override { return "Bimbo Stem"; }'),
    ('static constexpr const char* version = "1.3.0";',
     f'static constexpr const char* version = "{ver}";'),
])

edit('src/PluginEditor.cpp', [
    ('text (g, "FRTS Stem", nameArea', 'text (g, "Bimbo Stem", nameArea'),
])

edit('src/update/Updater.cpp', [
    ('.getChildFile ("FRTS Stem");', '.getChildFile ("Bimbo Stem");'),
])

edit('installer/frts-stem.iss', [
    ('VST3\\FRTS Stem.vst3', 'VST3\\Bimbo Stem.vst3'),
    ('bin\\FRTSStemUpdater.exe', 'bin\\BimboStemUpdater.exe'),
    ('#define AppName "FRTS Stem"', '#define AppName "Bimbo Stem"'),
    ('#define AppVersion "1.3.0"', f'#define AppVersion "{ver}"'),
    ('#define AppPublisher "FRTS"', '#define AppPublisher "FRTS Audio Labs"'),
    ('DefaultDirName={commoncf}\\VST3\\FRTS', 'DefaultDirName={commoncf}\\VST3\\FRTS Audio Labs'),
    ('OutputBaseFilename=FRTS-Stem-Setup-{#AppVersion}', 'OutputBaseFilename=Bimbo-Stem-Setup-{#AppVersion}'),
    ('{commoncf}\\VST3\\FRTS\\FRTS Stem.vst3', '{commoncf}\\VST3\\FRTS Audio Labs\\Bimbo Stem.vst3'),
    ('{commonappdata}\\FRTS Stem', '{commonappdata}\\Bimbo Stem'),
])

edit('.github/workflows/windows.yml', [
    ('VERSION: "1.3.0"', f'VERSION: "{ver}"'),
    ('FRTS-Stem-Setup-$env:VERSION.exe', 'Bimbo-Stem-Setup-$env:VERSION.exe'),
    ('FRTSStem-$env:VERSION.vst3', 'BimboStem-$env:VERSION.vst3'),
    ('FRTSStemUpdater.exe', 'BimboStemUpdater.exe'),
    ('VST3\\FRTS\\', 'VST3\\FRTS Audio Labs\\'),
    ('FRTS Stem.vst3', 'Bimbo Stem.vst3'),
    ('FRTS Stem\\bin', 'Bimbo Stem\\bin'),
    ('FRTS Stem\\models', 'Bimbo Stem\\models'),
    ('FRTS Stem $env:VERSION', 'Bimbo Stem $env:VERSION'),
])

edit('tools/sign_manifest.py', [
    ('FRTS-Stem-Setup-{args.version}.exe', 'Bimbo-Stem-Setup-{args.version}.exe'),
    ('f"FRTS Stem {args.version}"', 'f"Bimbo Stem {args.version}"'),
])

edit('README.md', [
    ('# FRTS Stem', '# Bimbo Stem'),
    ('FRTS Stem - VST3 plugin', 'Bimbo Stem - VST3 plugin, FRTS Audio Labs'),
])

if mark:
    shutil.copyfile(mark, 'assets/mark.png')
    print(f"mark: {mark} -> assets/mark.png")

print(f"renamed to Bimbo Stem {ver}")
