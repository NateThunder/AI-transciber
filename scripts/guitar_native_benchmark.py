"""Compare two installed Phase 3 versions in separate processes on frozen local inputs."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
from time import perf_counter


def replay(release, manifest):
    # Load the release before guitar_suite adds the source tree to sys.path.
    sys.path.insert(0, str(release))
    import guitar_evidence as ge
    import guitar_review
    from guitar_suite import read

    for module in (ge, guitar_review):
        if Path(module.__file__).resolve().parent != release:
            raise RuntimeError(f"Unexpected module {module.__file__}")
    files = ("guitar_evidence.py", "guitar_review.py", "mt-spectrum.exe")
    hashes = {k: ge.digest(release/k) for k in files if (release/k).exists()}
    results = {}
    for case in read(manifest):
        paths = {k: Path(v["file"]) for k,v in case["inputs"].items()}
        raw = ge.reconcile(*(read(paths[k]) for k in ("tab","band","basic")))
        start = perf_counter()
        result = ge.refine_performance(raw,paths["wav"])
        elapsed = perf_counter()-start
        native = result.get("multiResolutionReview", {})
        if "mt-spectrum.exe" in hashes and not native.get("measurements"):
            raise RuntimeError(f"Native review failed: {native.get('error')}")
        results[case["name"]] = dict(notes=result["notes"], seconds=elapsed,
                                     deferred=len(native.get("deferred", [])))
    print(json.dumps(dict(hashes=hashes, results=results), allow_nan=False))


def benchmark(manifest, output, baseline, release):
    from guitar_suite import ge, read, validate, reference
    from guitar_review_benchmark import compare, summary

    cases = read(manifest)
    validate(cases)
    if not (release/"mt-spectrum.exe").is_file():
        raise FileNotFoundError("Expected a Release build with mt-spectrum.exe")
    if output.exists():
        raise FileExistsError(output)
    runs = [json.loads(subprocess.check_output(
        [sys.executable, __file__, "--worker", str(path.resolve()), str(manifest)]))
        for path in (baseline, release)]
    report = dict(manifest=ge.digest(manifest), versions=[r["hashes"] for r in runs], cases={})
    rows, failures = [], []
    for case in cases:
        name = case["name"]
        path = Path(case["inputs"]["reference"]["file"])
        ref = reference(path, case["origin"]) if path.suffix.lower() in (".mid",".midi") else read(path)
        if not 0 <= case["start"] <= min(n["onset"] for n in ref):
            raise ValueError("Reference outside evaluation window")
        pair = [r["results"][name] for r in runs]
        row = compare(ref, *[[n for n in side["notes"] if n["onset"] >= case["start"]] for side in pair])
        rows.append(row)
        stats = summary([row])
        stats.update(seconds=[side["seconds"] for side in pair], deferred=pair[1]["deferred"],
                     split=case["split"])
        report["cases"][name] = stats
        if (stats["lost"] or stats["after"]["f1"] < stats["before"]["f1"]
                or stats["after"]["possible_merges"] > stats["before"]["possible_merges"]):
            failures.append(name)
        print(name, stats["before"]["f1"], stats["after"]["f1"], "lost", stats["lost"])
    report["total"] = summary(rows)
    report["seconds"] = [sum(row["seconds"] for row in run["results"].values()) for run in runs]
    report["regressions"] = failures
    print(report["total"],report["seconds"])
    with output.open("x") as f:
        json.dump(report,f,indent=2,allow_nan=False)
    if failures:
        sys.exit(f"Check regressions on {failures}")


if __name__ == "__main__":
    if sys.argv[1:2] == ["--worker"]:
        replay(Path(sys.argv[2]), Path(sys.argv[3]))
    else:
        parser=argparse.ArgumentParser(description=__doc__)
        for field in ("manifest","output","baseline","release"):
            parser.add_argument(field,type=Path)
        benchmark(**vars(parser.parse_args()))
