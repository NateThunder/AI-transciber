"""Replay frozen local guitar predictions. Only aggregate statistics belong in Git."""
import argparse
import hashlib
import json
from pathlib import Path
import sys

from transcription_benchmark import assess, match, reference

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))
import guitar_evidence as ge


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def validate(cases):
    if not cases:
        raise ValueError("No benchmark cases")
    families, seen, refs, recordings = {}, set(), set(), set()
    for c in cases:
        name, family, split = c["name"], c["family"], c["split"]
        if split not in ("development", "validation", "regression", "test"):
            raise ValueError(f"{name}: unknown split")
        if families.setdefault(family, split) != split:
            raise ValueError(f"Split family: {family}")
        if name in seen or c["inputs"]["reference"]["sha256"] in refs or c["inputs"]["wav"]["sha256"] in recordings:
            raise ValueError(f"Duplicate case, reference or recording: {name}")
        seen.add(name)
        refs.add(c["inputs"]["reference"]["sha256"])
        recordings.add(c["inputs"]["wav"]["sha256"])
        for kind, entry in c["inputs"].items():
            if ge.digest(Path(entry["file"])) != entry["sha256"]:
                raise ValueError(f"{name}: changed {kind} input")


def evaluate(ref, notes, start, end):
    result = assess(ref, notes, start, end)
    selected = [n for n in notes if start <= n["onset"] < end]
    truth = [n for n in ref if start <= n["onset"] < end]
    pairs = sorted(match(truth, selected))
    last = {}
    close = 0
    for n in sorted(selected, key=lambda n: n["onset"]):
        close += n["onset"] - last.get(n["pitch"], -1.) <= .080000001
        last[n["pitch"]] = n["onset"]
    result["same_pitch_pairs_80ms"] = close
    result.update(misses=len(truth)-len(pairs), extras=len(selected)-len(pairs),
                  matches_25ms=len(match(truth, selected, tolerance=.025)),
                  matches_100ms=len(match(truth, selected, tolerance=.1)))
    return result, pairs


def run(c):
    files = {k: Path(v["file"]) for k, v in c["inputs"].items()}
    ref_path = files["reference"]
    midi = ref_path.suffix.lower() in (".mid", ".midi")
    ref = reference(ref_path, c["origin"]) if midi else read(ref_path)
    bp = read(files["basic"])
    tab = read(files["tab"])
    end = bp["duration"]
    if not ref or not all(0 <= n["onset"] < end and 0 <= n["pitch"] <= 127 for n in ref):
        raise ValueError(f"{c['name']}: empty or misaligned reference")
    start = c["start"]
    if not 0 <= start <= min(n["onset"] for n in ref):
        raise ValueError("Window excludes a reference attack")
    raw = ge.reconcile(tab, read(files["band"]), bp)
    combined = ge.refine_performance(raw, files["wav"])
    if error := combined.get("multiResolutionReview", {}).get("error"):
        raise RuntimeError(f"Native review unavailable. Use --release <build>/Release. {error}")
    if error := combined.get("passageReview", {}).get("error"):
        raise RuntimeError(f"Passage review unavailable. {error}")
    pilot = ge.calibrated_result(combined, files["wav"])
    rows = {}
    streams = {"tab": tab, "ensemble": raw, "combined": combined}
    if pilot:
        streams["pilot"] = pilot
    for name, stream in streams.items():
        notes = stream["notes"]
        result, pairs = evaluate(ref, notes, start, end)
        if name == "pilot" and not stream["notes"]:
            raise ValueError("Empty pilot")
        result["full_f1"] = assess(ref, notes, 0, end)["f1"] if start else result["f1"]
        rows[name] = dict(metrics=result, matched_indices=pairs)
    return dict(split=c["split"], family=c["family"], start=start, end=end,
                reference_type="musician-checked pitches, estimated timing" if midi else "score-aligned estimates",
                streams=rows)


def pool(rows, stream):
    stats = [c["streams"][stream]["metrics"] for c in rows]
    r, p, m = [sum(s[k] for s in stats) for k in ("reference", "predicted", "matched")]
    return dict(reference=r, predicted=p, matched=m, misses=r-m, extras=p-m,
                precision=m/p if p else None, recall=m/r if r else None, f1=2*m/(r+p) if r+p else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--release", type=Path, help="Use the installed scripts and native spectrum helper")
    args = parser.parse_args()
    if args.release:
        global ge
        import importlib.util
        release = args.release.resolve()
        sys.path.insert(0, str(release))
        spec = importlib.util.spec_from_file_location("release_guitar_evidence", release/"guitar_evidence.py")
        ge = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(ge)
    cases = read(args.manifest)
    validate(cases)
    key = ge.digest(args.manifest)
    previous = read(args.baseline) if args.baseline else None
    scorer = ge.digest(Path(__file__).with_name("transcription_benchmark.py"))
    if previous and previous.get("scorer") != scorer:
        raise ValueError("Scorer changed. Re-evaluate the baseline first.")
    if previous and previous["manifest"] != key:
        raise ValueError("Baseline inputs or evaluation windows differ")
    if args.output.exists():
        raise FileExistsError("Choose a new report filename to keep previous results")
    report = dict(manifest=key, scorer=scorer, model=ge.digest(Path(ge.__file__)), cases={}, pooled={})
    review = Path(ge.__file__).with_name("guitar_review.py")
    if review.is_file():
        report["audio_review"] = ge.digest(review)
    native = review.with_name("mt-spectrum.exe")
    if native.is_file():
        report["spectrum"] = ge.digest(native)
    passages = review.with_name("guitar_passages.py")
    if passages.is_file():
        report["passages"] = ge.digest(passages)
    failures = []
    for c in cases:
        name = c["name"]
        row = report["cases"][name] = run(c)
        cur = row["streams"]["combined"]
        if previous:
            old = previous["cases"][name]["streams"]["combined"]
            lost = set(old["matched_indices"]) - set(cur["matched_indices"])
            gained = set(cur["matched_indices"]) - set(old["matched_indices"])
            row["change"] = dict(lost=len(lost), gained=len(gained))
            if (lost or cur["metrics"]["f1"] < old["metrics"]["f1"]
                    or cur["metrics"]["full_f1"] < old["metrics"]["full_f1"]):
                failures.append(name)
        print(name, *(f"{k} {v['metrics']['f1']:.2%}" for k,v in row["streams"].items()), row.get("change", ""))
    for split in sorted({c["split"] for c in cases}):
        rows = [r for r in report["cases"].values() if r["split"] == split]
        report["pooled"][split] = {k: pool(rows,k) for k in ("tab","ensemble","combined","pilot")
                                   if all(k in r["streams"] for r in rows)}
    report["regressions"] = failures
    with args.output.open("x", encoding="utf8") as f:
        json.dump(report, f, indent=2, allow_nan=False)
    if failures:
        sys.exit(f"Lost baseline attacks or F1 on {failures}")


if __name__ == "__main__":
    main()
