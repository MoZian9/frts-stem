"""Score the chord detector against Slakh, where the harmony is known exactly.

Slakh is synthesised from MIDI, so the chords can be read from the notes rather
than guessed: for each beat the sounding pitch classes are matched to a triad,
and a beat that has no clear triad is left out of the score instead of being
counted as an error.

Evaluation only. The audio is used here and never ships.
"""
import argparse
import io
import json
import os
import struct
import subprocess
import sys
import urllib.request
import zipfile
from pathlib import Path

NOTES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B']


# ---------------------------------------------------------------- MIDI
def read_varlen(data, i):
    value = 0
    while True:
        b = data[i]
        i += 1
        value = (value << 7) | (b & 0x7F)
        if not b & 0x80:
            return value, i


def parse_midi(path):
    """Returns (tempo_us_per_quarter, ticks_per_quarter, [(start_s, end_s, pitch)])."""
    data = Path(path).read_bytes()
    if data[:4] != b'MThd':
        raise SystemExit('%s is not a MIDI file' % path)

    header_len = struct.unpack('>I', data[4:8])[0]
    _, ntracks, division = struct.unpack('>HHH', data[8:14])
    if division & 0x8000:
        raise SystemExit('SMPTE timing is not handled')

    at = 8 + header_len
    tempo = 500000
    notes = []
    abs_time = []          # per track running tick, filled as we go

    for _ in range(ntracks):
        if data[at:at + 4] != b'MTrk':
            break
        track_len = struct.unpack('>I', data[at + 4:at + 8])[0]
        i = at + 8
        end = i + track_len
        tick = 0
        running = None
        open_notes = {}

        while i < end:
            delta, i = read_varlen(data, i)
            tick += delta
            status = data[i]

            if status == 0xFF:
                kind = data[i + 1]
                length, j = read_varlen(data, i + 2)
                payload = data[j:j + length]
                if kind == 0x51 and length == 3:
                    tempo = (payload[0] << 16) | (payload[1] << 8) | payload[2]
                i = j + length
                continue

            if status in (0xF0, 0xF7):
                length, j = read_varlen(data, i + 1)
                i = j + length
                continue

            if status & 0x80:
                running = status
                i += 1
            else:
                status = running
                if status is None:
                    i += 1
                    continue

            kind = status & 0xF0
            if kind in (0x80, 0x90):
                note = data[i]
                vel = data[i + 1]
                i += 2
                key = (status & 0x0F, note)
                if kind == 0x90 and vel > 0:
                    open_notes[key] = tick
                else:
                    start = open_notes.pop(key, None)
                    if start is not None:
                        notes.append((start, tick, note))
            elif kind in (0xC0, 0xD0):
                i += 1
            else:
                i += 2

        at = end

    seconds_per_tick = tempo / 1e6 / division
    # the beat is the quarter note the file declares
    return seconds_per_tick * division, [(a * seconds_per_tick, b * seconds_per_tick, p)
                                         for a, b, p in notes]


# ------------------------------------------------------------- labels
def triad_templates():
    out = []
    for root in range(12):
        for minor, third in ((False, 4), (True, 3)):
            out.append((root, minor, {root, (root + third) % 12, (root + 7) % 12}))
    return out


def label_beats(notes, bpm, beats):
    """The chord each beat actually holds, read from the notes that sound in it."""
    templates = triad_templates()
    beat_s = 60.0 / bpm
    labels = []

    for b in range(beats):
        a, z = b * beat_s, (b + 1) * beat_s
        weight = [0.0] * 12

        for start, end, pitch in notes:
            overlap = min(end, z) - max(start, a)
            if overlap > 0:
                weight[pitch % 12] += overlap

        pcs = {p for p in range(12) if weight[p] > 0.02 * beat_s}
        best, best_score = None, 0.0

        for root, minor, tones in templates:
            if not tones <= pcs:
                continue
            score = sum(weight[p] for p in tones)
            if score > best_score:
                best, best_score = (root, minor), score

        labels.append(best)      # None where no triad is clearly sounding

    return labels


SCALES = {
    False: {0, 2, 4, 5, 7, 9, 11},
    True: {0, 2, 3, 5, 7, 8, 10},
}


def key_from_notes(notes):
    """The key whose scale covers the most of what is played, read from the MIDI."""
    weight = [0.0] * 12
    for start, end, pitch in notes:
        weight[pitch % 12] += end - start

    best = (-1.0, 0, False)
    for root in range(12):
        for minor, scale in SCALES.items():
            inside = sum(weight[(root + step) % 12] for step in scale)
            if inside > best[0]:
                best = (inside, root, minor)

    return best[1], best[2]


def label_name(root, minor):
    return NOTES[root] + ('m' if minor else '')


# ---------------------------------------------------------------- main
def fetch(url, dest):
    if Path(dest).exists():
        return

    import time
    for attempt in range(5):
        try:
            with urllib.request.urlopen(url, timeout=300) as r, open(dest, 'wb') as f:
                while True:
                    chunk = r.read(1 << 20)
                    if not chunk:
                        break
                    f.write(chunk)
            return
        except Exception as error:
            print('download %d failed: %s' % (attempt + 1, error))
            time.sleep(10 * (attempt + 1))

    raise SystemExit('the reference archive could not be downloaded')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--zip', default='slakh-tiny.zip')
    parser.add_argument('--work', default='chords-work')
    parser.add_argument('--tracks', type=int, default=20)
    parser.add_argument('--tool', required=True)
    parser.add_argument('--record', default='4603870')
    parser.add_argument('--variants', default='baseline,tuning,keyed,keyed_tuning')
    parser.add_argument('--tune', type=int, default=14, help='tracks used for tuning')
    parser.add_argument('--test', type=int, default=6, help='held-back tracks, never tuned on')
    args = parser.parse_args()

    if not Path(args.zip).exists():
        # Zenodo answers with a gateway timeout often enough that a single try is
        # a coin toss; the record is small and static, so retrying is cheap
        import time
        api = 'https://zenodo.org/api/records/%s' % args.record
        meta = None
        for attempt in range(5):
            try:
                with urllib.request.urlopen(api, timeout=180) as r:
                    meta = json.load(r)
                break
            except Exception as error:
                print('record lookup %d failed: %s' % (attempt + 1, error))
                time.sleep(10 * (attempt + 1))

        if meta is None:
            raise SystemExit('the record could not be read from Zenodo after five tries')
        files = meta.get('files', [])
        if not files:
            raise SystemExit('the record lists no files')
        url = files[0]['links']['self']
        print('downloading', files[0]['key'], files[0]['size'], 'bytes')
        fetch(url, args.zip)

    work = Path(args.work)
    work.mkdir(exist_ok=True)

    # the record ships a tar.gz, not a zip: the first run found that out the hard way
    if args.zip.endswith(('.tar.gz', '.tgz')):
        import tarfile
        with tarfile.open(args.zip) as t:
            t.extractall(work)
    else:
        with zipfile.ZipFile(args.zip) as z:
            z.extractall(work)

    # Slakh names the mixture mix.wav; other exports call it mixture.wav
    mixes = sorted(p for p in work.rglob('*.wav') if p.stem.lower() in ('mix', 'mixture'))
    if not mixes:
        every = [p for p in work.rglob('*') if p.is_file()]
        print('the archive holds %d files; the first few are:' % len(every))
        for p in every[:20]:
            print('  ' + str(p.relative_to(work)))
        raise SystemExit('no mixture file in the archive')

    variants = [v.strip() for v in args.variants.split(',') if v.strip()]
    results = {}

    # the first --tune tracks are for choosing, the last --test are never touched
    # while choosing: a number measured on tracks that shaped the change is not a number
    tune_set = mixes[:args.tune]
    test_set = mixes[args.tune:args.tune + args.test]
    print('tuning on %d tracks, holding back %d' % (len(tune_set), len(test_set)))

    for variant in variants:
        hits = total = 0
        testHits = testTotal = 0
        per_track = []

        for mix in tune_set:
            midis = sorted(mix.parent.rglob('*.mid'))
            midis.sort(key=lambda p: (p.stem.lower() != 'all_src', str(p)))
            if not midis:
                continue

            quarter_seconds, notes = parse_midi(midis[0])
            if not notes or quarter_seconds <= 0:
                continue

            bpm = max(40.0, min(240.0, 60.0 / quarter_seconds))
            length = max(e for _, e, _ in notes)
            beats = int(length * bpm / 60.0)
            if beats < 8:
                continue

            truth = label_beats(notes, bpm, beats)

            key_root, key_minor = key_from_notes(notes)
            out = subprocess.run([args.tool, str(mix), '%.3f' % bpm, variant,
                                  str(key_root), '1' if key_minor else '0'],
                                 capture_output=True, text=True)
            if out.returncode != 0:
                raise SystemExit('%s failed: %s' % (args.tool, out.stderr))

            got = []
            for line in out.stdout.strip().splitlines():
                parts = line.split()
                if len(parts) == 3:
                    got.append((parts[0], float(parts[1]), float(parts[2])))

            def core(name):
                for suffix in ('maj7', 'm7', '7'):
                    if name.endswith(suffix):
                        return name[:-len(suffix)]
                return name

            def at(segments, t):
                for name, a, b in segments:
                    if a <= t < b:
                        return name
                return '?'

            beat_s = 60.0 / bpm
            ok = seen = 0
            for b in range(beats):
                want = truth[b]
                if want is None:
                    continue
                seen += 1
                if core(at(got, b * beat_s)) == label_name(*want):
                    ok += 1

            hits += ok
            total += seen
            per_track.append((mix.parent.name, ok, seen, bpm))

        for mix in test_set:
            midis = sorted(mix.parent.rglob('*.mid'))
            midis.sort(key=lambda p: (p.stem.lower() != 'all_src', str(p)))
            if not midis:
                continue

            quarter_seconds, notes = parse_midi(midis[0])
            if not notes or quarter_seconds <= 0:
                continue

            bpm = max(40.0, min(240.0, 60.0 / quarter_seconds))
            length = max(e for _, e, _ in notes)
            beats = int(length * bpm / 60.0)
            if beats < 8:
                continue

            truth = label_beats(notes, bpm, beats)
            key_root, key_minor = key_from_notes(notes)
            out = subprocess.run([args.tool, str(mix), '%.3f' % bpm, variant,
                                  str(key_root), '1' if key_minor else '0'],
                                 capture_output=True, text=True)
            if out.returncode != 0:
                raise SystemExit('%s failed: %s' % (args.tool, out.stderr))

            got = []
            for line in out.stdout.strip().splitlines():
                parts = line.split()
                if len(parts) == 3:
                    got.append((parts[0], float(parts[1]), float(parts[2])))

            def core(name):
                for suffix in ('maj7', 'm7', '7'):
                    if name.endswith(suffix):
                        return name[:-len(suffix)]
                return name

            def at(segments, t):
                for name, a, b in segments:
                    if a <= t < b:
                        return name
                return '?'

            beat_s = 60.0 / bpm
            for b in range(beats):
                want = truth[b]
                if want is None:
                    continue
                testTotal += 1
                if core(at(got, b * beat_s)) == label_name(*want):
                    testHits += 1

        if total:
            results[variant] = (hits, total, per_track, testHits, testTotal)

    if not results:
        raise SystemExit('nothing was scored')

    print()
    print('| variant | tuning set | held-back set |')
    print('|---|---|---|')
    for variant, (hits, total, _, th, tt) in results.items():
        print('| %s | %.1f%% (%d/%d) | %s |' % (
            variant, 100.0 * hits / total, hits, total,
            '%.1f%% (%d/%d)' % (100.0 * th / tt, th, tt) if tt else '-'))

    print()
    print('per track, best variant:')
    best = max(results.items(), key=lambda kv: kv[1][0] / kv[1][1])
    for name, ok, seen, bpm in best[1][2]:
        print('  %-24s %3d/%-3d  %.1f bpm' % (name[:24], ok, seen, bpm))

    hits, total, _, testHits, testTotal = best[1]

    if total == 0:
        raise SystemExit('no scored beats: the archive layout was not what this expected')

    print()
    print('best variant %s: %d of %d beats with a clear triad, %.1f%%'
          % (best[0], hits, total, 100.0 * hits / total))

    if os.environ.get('GITHUB_STEP_SUMMARY'):
        with open(os.environ['GITHUB_STEP_SUMMARY'], 'a') as h:
            h.write('\n### Chord accuracy (Slakh, labels from MIDI)\n\n')
            h.write('| variant | correct | beats | accuracy |\n|---|---|---|---|\n')
            for variant, (hv, tv, _, th, tt) in results.items():
                h.write('| %s | %.1f%% | %s |\n' % (
                    variant, 100.0 * hv / tv,
                    '%.1f%%' % (100.0 * th / tt) if tt else '-'))
            h.write('\n| track | correct | beats | bpm |\n|---|---|---|---|\n')
            for name, ok, seen, bpm in best[1][2]:
                h.write('| %s | %d | %d | %.1f |\n' % (name, ok, seen, bpm))
            h.write('\n**%d of %d beats with a clear triad: %.1f%%**\n'
                    % (hits, total, 100.0 * hits / total))

    return 0


if __name__ == '__main__':
    sys.exit(main())
