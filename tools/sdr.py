"""Measure separation quality against reference stems.

Evaluation only. The reference stems are never part of a build: they are read
here, scored, and thrown away with the runner.

The score is SI-SDR in dB -- the estimate is scaled to the reference before the
error is measured, so a model is not punished for being a little quiet. It is
not the BSS Eval v4 SDR the MUSDB leaderboard uses, so the numbers here are
comparable between our own models and not directly comparable to a published
paper's figure.

    python tools/sdr.py --ref ref/test --est int8=out/int8 --est fp16=out/fp16

Each --est names a directory holding <track>/<stem>.wav for every track.
"""
import argparse
import json
import sys
import wave
from pathlib import Path

import numpy as np

STEMS = ("drums", "bass", "other", "vocals")


def read_wav(path):
    with wave.open(str(path), "rb") as handle:
        channels = handle.getnchannels()
        width = handle.getsampwidth()
        frames = handle.readframes(handle.getnframes())
    if width == 2:
        data = np.frombuffer(frames, dtype="<i2").astype(np.float64) / 32768.0
    elif width == 4:
        data = np.frombuffer(frames, dtype="<i4").astype(np.float64) / 2147483648.0
    elif width == 1:
        data = (np.frombuffer(frames, dtype=np.uint8).astype(np.float64) - 128.0) / 128.0
    else:
        raise SystemExit("%s: unsupported sample width %d" % (path, width))
    if channels > 1:
        data = data.reshape(-1, channels).mean(axis=1)
    return data


def si_sdr(reference, estimate):
    length = min(len(reference), len(estimate))
    if length == 0:
        return float("nan")
    ref = reference[:length]
    est = estimate[:length]
    energy = float(np.dot(ref, ref))
    if energy <= 0.0:
        return float("nan")
    scale = float(np.dot(est, ref)) / energy
    target = scale * ref
    noise = est - target
    noise_energy = float(np.dot(noise, noise))
    if noise_energy <= 0.0:
        return float("inf")
    return 10.0 * np.log10(float(np.dot(target, target)) / noise_energy)


def tracks(ref_root):
    found = []
    for track in sorted(p for p in ref_root.iterdir() if p.is_dir()):
        if all((track / (stem + ".wav")).exists() for stem in STEMS):
            found.append(track.name)
    return found


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--ref", required=True, help="directory of <track>/<stem>.wav references")
    parser.add_argument("--est", action="append", default=[], metavar="NAME=DIR")
    parser.add_argument("--time", action="append", default=[], metavar="NAME=SECONDS")
    parser.add_argument("--json-out", default="")
    args = parser.parse_args()

    ref_root = Path(args.ref)
    names = tracks(ref_root)
    if not names:
        raise SystemExit("no reference tracks with all four stems under %s" % ref_root)

    timings = {}
    for item in args.time:
        name, seconds = item.split("=", 1)
        timings[name] = float(seconds)

    results = {}
    for spec in args.est:
        name, directory = spec.split("=", 1)
        est_root = Path(directory)
        scores = {}
        for track in names:
            row = {}
            for stem in STEMS:
                estimate = est_root / track / (stem + ".wav")
                if not estimate.exists():
                    raise SystemExit("%s: %s produced no %s.wav" % (name, track, stem))
                row[stem] = si_sdr(read_wav(ref_root / track / (stem + ".wav")),
                                   read_wav(estimate))
            scores[track] = row
        results[name] = scores

    order = [spec.split("=", 1)[0] for spec in args.est]
    header = "| track | " + " | ".join(STEMS) + " | mean |"
    print(header)
    print("|" + "---|" * (len(STEMS) + 2))

    summary = {}
    for name in order:
        scores = results[name]
        means = []
        for track in names:
            values = [scores[track][stem] for stem in STEMS]
            mean = float(np.mean(values))
            means.append(mean)
            cells = " | ".join("%.2f" % v for v in values)
            print("| %s (%s) | %s | %.2f |" % (track, name, cells, mean))
        summary[name] = {
            "mean_si_sdr": float(np.mean(means)),
            "per_stem": {stem: float(np.mean([scores[t][stem] for t in names])) for stem in STEMS},
            "seconds": timings.get(name),
        }
        print("| **%s mean** | %s | **%.2f** |" % (
            name,
            " | ".join("%.2f" % summary[name]["per_stem"][stem] for stem in STEMS),
            summary[name]["mean_si_sdr"]))

    print()
    print("| model | mean SI-SDR (dB) | " + " | ".join(STEMS) + " | seconds |")
    print("|" + "---|" * (len(STEMS) + 3))
    for name in order:
        entry = summary[name]
        seconds = entry["seconds"]
        print("| %s | %.2f | %s | %s |" % (
            name,
            entry["mean_si_sdr"],
            " | ".join("%.2f" % entry["per_stem"][stem] for stem in STEMS),
            "-" if seconds is None else "%.1f" % seconds))

    if len(order) == 2:
        delta = summary[order[1]]["mean_si_sdr"] - summary[order[0]]["mean_si_sdr"]
        print()
        print("%s minus %s: %+.2f dB mean SI-SDR over %d track%s"
              % (order[1], order[0], delta, len(names), "" if len(names) == 1 else "s"))

    if args.json_out:
        Path(args.json_out).write_text(json.dumps(
            {"tracks": names, "models": summary}, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
