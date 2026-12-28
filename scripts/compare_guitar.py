"""Repeat a Phase 2 comparison on two local jobs for the same source. Prints aggregates only."""
import argparse
from collections import Counter
import json
from pathlib import Path
from statistics import median
import sys
import tempfile

from transcription_benchmark import assess, match, reference

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))
from guitar_evidence import basic_pitch, digest, reconcile


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def compare(backend_dir, tab_job, band_job, midi, origin, end):
    tab_request = read(tab_job / "request.json")
    band_request = read(band_job / "request.json")
    source = Path(tab_request["source"])
    if digest(source) != digest(Path(band_request["source"])) or tab_request.get("seconds") != band_request.get("seconds"):
        raise ValueError("The recordings or preview limits differ.")
    sys.path.insert(0, str(backend_dir.resolve()))
    import backend
    with tempfile.TemporaryDirectory() as work:
        bp = basic_pitch(backend, source, tab_request.get("seconds"), Path(work))
    if abs(end - bp["duration"]) > .05:
        raise ValueError("Use the duration of the decoded input, including silence.")
    tab = read(tab_job / "tabsampler.json")
    band = read(band_job / "band-notes.json")
    result = reconcile(tab, band, bp)
    ref = reference(midi, origin)
    print("Raw candidates", Counter(n["model"] for n in result["candidates"]))
    print("Decisions", Counter(n["decision"] for n in result["candidates"]))
    mt_notes = [dict(onset=r["start"], offset=r["end"], pitch=r["pitch"]) for r in band if not r.get("drum")]
    for name, notes in [("TabSampler", tab["notes"]), ("YourMT3", mt_notes), ("Combined", result["notes"])]:
        potential = sum(any(n["pitch"] == a["pitch"] and abs(n["onset"] - a["onset"]) <= .050000001
                            for a in ref) for n in notes)
        print(name, "excess detections near reference attacks", potential - len(match(ref, notes)))
        print(name, assess(ref, notes, 0, end))
        last = {}
        close = 0
        for note in sorted(notes, key=lambda n: n["onset"]):
            p = note["pitch"]
            close += note["onset"] - last.get(p, -1) <= .08
            last[p] = note["onset"]
        print("Same-pitch neighbours within 80 ms", close)
    # Compare nearest same-pitch timestamps, without shifting the score to fit the reference.
    step = {"balanced": 20, "quick": 30, "high": 12}[band_request["tab_quality"]]
    last = max(n["onset"] for n in tab["notes"])
    windows = [(0, 10)] + [(x-1, x+1) for x in range(step, int(end), step)] + [(last-10, end)]
    for lo, hi in windows:
        for model in ("BasicPitch", "YourMT3"):
            candidates = [r for r in result["candidates"] if r["model"] == model and not r["raw"].get("drum")]
            offsets = []
            for anchor in tab["notes"]:
                if lo <= anchor["onset"] < hi:
                    delta = min((r["onset"]-anchor["onset"] for r in candidates if r["pitch"] == anchor["pitch"]),
                                key=abs, default=1)
                    if abs(delta) < .1:
                        offsets.append(delta)
            print(model, round(lo, 2), round(hi, 2), len(offsets),
                  round(1000*median(offsets), 2) if offsets else "no comparable attacks")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("backend_dir", type=Path, help="Trusted LocalScore installation containing backend.py")
    parser.add_argument("tab_job", type=Path)
    parser.add_argument("band_job", type=Path)
    parser.add_argument("midi", type=Path)
    parser.add_argument("--origin", type=float, required=True)
    parser.add_argument("--end", type=float, required=True)
    compare(**vars(parser.parse_args()))
