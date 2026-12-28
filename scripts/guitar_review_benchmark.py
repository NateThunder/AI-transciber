"""Measure Phase 3 decisions on local excerpts with partial or complete release labels."""
import argparse
from collections import Counter
import json
from pathlib import Path
from statistics import median
import sys

from transcription_benchmark import match
from guitar_suite import read, validate


def metrics(ref, notes):
    pairs = match(ref, notes)
    # A missed re-pick under a continuing same-pitch event is a possible merge.
    # Timing mistakes and genuine missed attacks can produce the same pattern.
    previous = {}
    repeats = merges = 0
    for i in sorted(range(len(ref)), key=lambda i: ref[i]["onset"]):
        n = ref[i]
        prior = previous.get(n["pitch"])
        if prior is not None and .055 <= n["onset"] - ref[prior]["onset"] <= 1.5:
            repeats += 1
            if prior in pairs and i not in pairs and notes[pairs[prior]]["offset"] >= n["onset"]:
                merges += 1
        previous[n["pitch"]] = i
    release_errors = {i: abs(ref[i]["offset"]-notes[j]["offset"])*1000
                      for i,j in pairs.items() if ref[i].get("offset") is not None}
    return (Counter(reference=len(ref), predicted=len(notes), matched=len(pairs),
                    missed=len(ref)-len(pairs), extra=len(notes)-len(pairs),
                    repeats=repeats, possible_merges=merges), release_errors, set(pairs))


def compare(ref, before, after):
    old, oe, op = metrics(ref, before)
    new, ne, np = metrics(ref, after)
    common = sorted(set(oe) & set(ne))
    return dict(before=old, after=new, lost=len(op-np), gained=len(np-op),
                before_ms=[oe[i] for i in common], after_ms=[ne[i] for i in common])


def summary(results):
    result = {}
    for side in ("before","after"):
        counts = sum((Counter(row[side]) for row in results), Counter())
        errors = [e for row in results for e in row[side+"_ms"]]
        result[side] = dict(counts, f1=round(200*counts["matched"]/max(1,counts["reference"]+counts["predicted"]),2),
                            releases=len(errors), median_release_ms=round(median(errors),2) if errors else None,
                            possible_merges=counts["possible_merges"], missed=counts["missed"])
    result["lost"] = sum(r["lost"] for r in results)
    result["gained"] = sum(r["gained"] for r in results)
    return result


def run(manifest, output, baseline, release):
    import importlib.util
    sys.path.insert(0, str(release))
    def load(path, name):
        spec = importlib.util.spec_from_file_location(name,path)
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        return mod
    old = load(baseline,"prior_guitar")
    new = load(release/"guitar_evidence.py","updated_guitar")
    cases = read(manifest)
    validate(cases)
    report, rows = {}, []
    for c in cases:
        files = {k:Path(v["file"]) for k,v in c["inputs"].items()}
        ref = read(files["reference"])
        if not ref or not 0 <= c["start"] <= min(n["onset"] for n in ref):
            raise ValueError("Check the evaluation window and reference")
        inputs = [read(files[k]) for k in ("tab","band","basic")]
        before = old.refine_performance(old.reconcile(*inputs),files["wav"])
        after = new.refine_performance(new.reconcile(*inputs),files["wav"])
        start = c["start"]
        result = compare(ref, *[[n for n in data["notes"] if n["onset"] >= start] for data in (before,after)])
        rows.append(result)
        report[c["name"]] = summary([result])
        print(c["name"],report[c["name"]]["after"])
        cache_dir = output.parent / (output.stem+"-evidence")
        cache_dir.mkdir(exist_ok=True)
        (cache_dir / (str(len(rows))+".json")).write_text(json.dumps(after,allow_nan=False))
    report["total"] = summary(rows)
    print(report["total"])
    report["inputs"] = dict(manifest=new.digest(manifest), prior=new.digest(baseline),
                            current=new.digest(release/"guitar_evidence.py"),
                            review=new.digest(release/"guitar_review.py"))
    output.write_text(json.dumps(report,indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("manifest","output","baseline","release"):
        parser.add_argument(field,type=Path)
    run(**vars(parser.parse_args()))
