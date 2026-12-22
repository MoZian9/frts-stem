"""Run the separation models over a MUSDB18 subset and print an SI-SDR table.

This is the body of the `separation-sdr` job. It unpacks a few tracks out of the
MUSDB18 7-second excerpts, runs the same command line front end that the plugin's
engine is built from, and scores every model against the reference stems.

Evaluation only: the reference stems are read, scored and deleted with the
runner. Nothing here reaches the installer, and nothing here gates a release.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import time
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sdr  # noqa: E402

STEMS = sdr.STEMS


def unpack(zip_path, work, wanted):
    """Extract the first `wanted` tracks that carry a mixture and all four stems.

    The archive is grouped by folder rather than by a fixed path shape: the WAV
    release of the excerpts does not lay itself out the same way as the STEMS
    one, and guessing the prefix is what made the first run find nothing.
    """
    ref = work / "ref"
    ref.mkdir(parents=True, exist_ok=True)
    extracted = {}

    with zipfile.ZipFile(zip_path) as archive:
        infos = archive.infolist()
        groups = {}
        for info in infos:
            if info.is_dir() or not info.filename.lower().endswith(".wav"):
                continue
            member = Path(info.filename)
            stem = member.name[:-4].lower()
            if stem not in STEMS + ("mixture",):
                continue
            groups.setdefault(str(member.parent), {})[stem] = info

        complete = {d: m for d, m in groups.items()
                    if "mixture" in m and all(stem in m for stem in STEMS)}
        if not complete:
            print("no folder in the archive holds a mixture and four stems; "
                  "%d entries, first few:" % len(infos))
            for info in infos[:12]:
                print("  " + info.filename)
            return {}

        # the archive carries a train and a test split; the score belongs on test
        named_test = {d: m for d, m in complete.items() if "test" in Path(d).parts}
        for directory in sorted(named_test or complete)[:wanted]:
            track = Path(directory).name
            target = ref / track
            target.mkdir(parents=True, exist_ok=True)
            for stem, info in complete[directory].items():
                with archive.open(info) as src, open(target / (stem + ".wav"), "wb") as dst:
                    shutil.copyfileobj(src, dst)
            extracted[track] = target
    return extracted


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--zip", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--tracks", type=int, default=8)
    parser.add_argument("--tool", required=True, help="path to demucs-onnx")
    parser.add_argument("--model", action="append", default=[], metavar="NAME=PATH")
    parser.add_argument("--summary", default=os.environ.get("GITHUB_STEP_SUMMARY", ""))
    args = parser.parse_args()

    work = Path(args.work)
    tracks = unpack(args.zip, work, args.tracks)
    if not tracks:
        raise SystemExit("the archive held no test tracks with all four stems")
    print("scoring %d tracks: %s" % (len(tracks), ", ".join(sorted(tracks))))

    est_args = []
    time_args = []
    for spec in args.model:
        name, model_path = spec.split("=", 1)
        elapsed_total = 0.0
        for track in sorted(tracks):
            # The front end names its output folder after the input file, so each
            # track's mixture is staged under its own name and the stems of one
            # track cannot land on top of another's.
            staged = work / "in" / track / (track + ".wav")
            staged.parent.mkdir(parents=True, exist_ok=True)
            if not staged.exists():
                shutil.copyfile(tracks[track] / "mixture.wav", staged)

            out = work / "est" / name
            started = time.perf_counter()
            result = subprocess.run(
                [args.tool, "-m", model_path, "-o", str(out), "--format", "int16",
                 "-q", str(staged)],
                capture_output=True, text=True)
            elapsed = time.perf_counter() - started
            if result.returncode != 0:
                raise SystemExit(
                    "the %s model could not run on %s (exit %d):\n%s\n%s"
                    % (name, track, result.returncode, result.stdout, result.stderr))
            produced = out / track
            if not produced.is_dir():
                raise SystemExit("the %s model produced nothing for %s" % (name, track))
            elapsed_total += elapsed
            print("  %-6s %-45s %5.1f s" % (name, track, elapsed))
        est_args.append("%s=%s" % (name, out))
        time_args.append("%s=%.1f" % (name, elapsed_total))

    argv = ["sdr.py", "--ref", str(work / "ref")]
    for item in est_args:
        argv += ["--est", item]
    for item in time_args:
        argv += ["--time", item]
    argv += ["--json-out", str(work / "sdr.json")]

    saved = sys.argv
    sys.argv = argv
    try:
        sdr.main()
    finally:
        sys.argv = saved

    report = Path(work / "sdr.json").read_text()
    if args.summary:
        with open(args.summary, "a") as handle:
            handle.write("\n### Separation SI-SDR (MUSDB18 7 s excerpts, evaluation only)\n\n")
            handle.write("```\n%s\n```\n" % report)
    return 0


if __name__ == "__main__":
    sys.exit(main())
