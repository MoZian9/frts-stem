"""Score the chord detector against real recordings with published chord labels.

RWC 2.0 is the set that makes this possible with a clean licence: the audio is a
Creative Commons release (Zenodo) and the curated chord annotations are public
(GitHub). Isophonics and McGill Billboard publish the labels but not the audio, so
they cannot be scored on a machine that does not own the records.

The audio is fetched at run time and never kept: this is a measurement, and
nothing from it enters the build, the repository or a release.

Two numbers are printed, never one: the tuning set and the held-back set, so a
number measured on tracks the method was tuned on is not presented as a number.
"""
import argparse
import csv
import io
import os
import statistics
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

NOTES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B']
RAW = ('https://raw.githubusercontent.com/rwc-music/rwc-annotations/main/'
       '01_annotations_preprocessed')
ZIP_URL = 'https://zenodo.org/records/17177919/files/RWC-CGJPR.zip?download=1'
FRAME = 0.01                      # the annotations are at 10 ms


def parse_label(text):
    """RWC label -> (root, minor) or None for no chord."""
    t = text.strip()
    if not t or t in ('N', 'X', ''):
        return None
    # forms seen in the set: C:maj, C:maj7, C:min, C:min7, C:7, C:sus4, C
    body = t.split(':')[0]
    quality = t.split(':')[1] if ':' in t else ''
    root = None
    for i, n in enumerate(NOTES):
        if body.upper().startswith(n.upper()):
            root = i
            break
    if root is None:
        return None
    minor = quality.lower().startswith('min') or body.lower().endswith('m')
    return (root, minor)


def read_chords(path):
    out = []
    with open(path, newline='', encoding='utf-8', errors='replace') as fh:
        for row in csv.reader(fh, delimiter=';'):
            if len(row) < 3:
                continue
            try:
                start, end = float(row[0]), float(row[1])
            except ValueError:
                continue
            out.append((start, end, parse_label(row[2])))
    return out


def read_beats(path):
    times = []
    with open(path, newline='', encoding='utf-8', errors='replace') as fh:
        for row in csv.reader(fh, delimiter=';'):
            if not row:
                continue
            try:
                times.append(float(row[0]))
            except ValueError:
                continue
    return times


def fetch(url, dest):
    if Path(dest).exists() and Path(dest).stat().st_size > 0:
        return
    req = urllib.request.Request(url, headers={'User-Agent': 'frts-chord-eval'})
    last = None
    for attempt in range(4):
        try:
            with urllib.request.urlopen(req, timeout=120) as r, open(dest, 'wb') as fh:
                fh.write(r.read())
            return
        except Exception as e:          # a blip on the annotation host is not a result
            last = e
            time.sleep(5 * (attempt + 1))
    raise SystemExit('could not fetch %s: %s' % (url, last))


def run_tool(tool, wav, bpm, variant, key=None):
    cmd = [tool, wav, '%.3f' % bpm, variant]
    if key is not None:
        cmd += [str(key[0]), '1' if key[1] else '0']
    out = subprocess.run(cmd, capture_output=True, text=True)
    if out.returncode != 0:
        raise SystemExit('chord tool failed on %s: %s' % (wav, out.stderr.strip()))
    segs = []
    for line in out.stdout.splitlines():
        parts = line.split()
        if len(parts) != 3:
            continue
        segs.append((float(parts[1]), float(parts[2]), parts[0]))
    return segs


def label_at(truth, t):
    for start, end, lab in truth:
        if start <= t < end:
            return lab
    return None


def name_root(name):
    for i, n in enumerate(NOTES):
        if name.startswith(n):
            return i
    return -1


def score(truth, segs, length):
    total = root_ok = quality_ok = 0
    i = 0
    t = 0.0
    while t < length:
        ref = label_at(truth, t)
        if ref is not None:
            got = None
            for s, e, name in segs:
                if s <= t < e:
                    got = name
                    break
            total += 1
            if got is not None:
                gr = name_root(got)
                if gr == ref[0]:
                    root_ok += 1
                    gminor = 'm' in got[len(NOTES[gr]):]
                    if bool(gminor) == bool(ref[1]):
                        quality_ok += 1
        t += FRAME
    if total == 0:
        return None
    return (100.0 * root_ok / total, 100.0 * quality_ok / total, total)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tool', required=True)
    ap.add_argument('--tracks', type=int, default=12)
    ap.add_argument('--tune', type=int, default=8)
    ap.add_argument('--work', default='rwc-work')
    ap.add_argument('--zip-url', default=ZIP_URL)
    ap.add_argument('--variant', default='all')
    args = ap.parse_args()

    work = Path(args.work)
    work.mkdir(parents=True, exist_ok=True)

    try:
        from remotezip import RemoteZip
    except ImportError:
        print('remotezip is missing: pip install remotezip', file=sys.stderr)
        return 2

    rows = []
    ids = ['RWC_P%03d' % n for n in range(1, args.tracks + 1)]

    with RemoteZip(args.zip_url) as z:
        names = {n.split('/')[-1]: n for n in z.namelist()}
        for rid in ids:
            wav_name = rid + '.wav'
            if wav_name not in names:
                print('missing in the archive: %s' % wav_name, file=sys.stderr)
                continue

            wav = work / wav_name
            if not wav.exists():
                z.extract(names[wav_name], path=str(work))
                extracted = work / names[wav_name]
                if extracted != wav and extracted.exists():
                    extracted.rename(wav)

            chords_csv = work / (rid + '.csv')
            beats_csv = work / (rid + '-beats.csv')
            fetch('%s/chords/RWC-P/%s.csv' % (RAW, rid), chords_csv)
            try:
                fetch('%s/beats/RWC-P/%s.csv' % (RAW, rid), beats_csv)
            except Exception:
                beats_csv = None

            bpm = 120.0
            if beats_csv is not None and Path(beats_csv).exists():
                times = read_beats(beats_csv)
                gaps = [b - a for a, b in zip(times, times[1:]) if 0.1 < b - a < 2.0]
                if gaps:
                    bpm = 60.0 / statistics.median(gaps)

            truth = read_chords(chords_csv)
            if not truth:
                continue

            # the key, as the harness knows it: the root that carries the most time
            weight = {}
            for start, end, lab in truth:
                if lab is not None:
                    weight[lab] = weight.get(lab, 0.0) + (end - start)
            key = max(weight, key=weight.get) if weight else None

            segs = run_tool(args.tool, str(wav), bpm, args.variant, key)
            length = max(end for _, end, _ in truth)
            got = score(truth, segs, length)
            if got is None:
                continue
            rows.append((rid, bpm, got))

    if not rows:
        print('nothing was scored', file=sys.stderr)
        return 1

    tune = rows[:args.tune]
    held = rows[args.tune:]

    def mean(sub, idx):
        vals = [r[2][idx] for r in sub]
        return sum(vals) / len(vals) if vals else 0.0

    print('RWC 2.0, %d real recordings, %d for tuning and %d held back, time weighted at %.0f ms'
          % (len(rows), len(tune), len(held), FRAME * 1000))
    print('| variant | tracks | root-only | majmin |')
    print('| %s | %d | %.1f%% | %.1f%% |' % (args.variant, len(tune), mean(tune, 0), mean(tune, 1)))
    if held:
        print('| %s | %d | %.1f%% | %.1f%% |' % (args.variant, len(held), mean(held, 0), mean(held, 1)))
    for rid, bpm, got in rows:
        print('  %s  bpm %.1f  root %.1f%%  majmin %.1f%%  frames %d' % (rid, bpm, got[0], got[1], got[2]))
    return 0


if __name__ == '__main__':
    sys.exit(main())
