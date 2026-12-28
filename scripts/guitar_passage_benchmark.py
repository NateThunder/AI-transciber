"""Replay the actual desktop passes and compare source-time attacks with frozen references."""
import argparse
from collections import Counter
import json
from pathlib import Path
import subprocess
import sys
from time import perf_counter

import numpy as np


def score(ref, notes):
    from transcription_benchmark import match
    from guitar_review_benchmark import metrics
    counts, errors, matched = metrics(ref, notes)
    pairs = match(ref,notes)
    prior = {}
    missed_repeats = 0
    for i in sorted(range(len(ref)),key=lambda i:ref[i]["onset"]):
        n = ref[i]
        a,p = n["onset"],n["pitch"]
        if p in prior and .055 <= a-prior[p] <= 1.5 and i not in matched:
            missed_repeats+=1
        prior[p]=a
    counts["missed_repeats"]=missed_repeats
    # Symmetric repeat window. An unmatched repeat is a proxy for a
    # false attack, since the reference can omit genuine performance details.
    detected = set(pairs.values())
    prior.clear()
    extras = 0
    for j in sorted(range(len(notes)),key=lambda j:notes[j]["onset"]):
        a,p = notes[j]["onset"],notes[j]["pitch"]
        if p in prior and .055 <= a-prior[p] <= 1.5 and j not in detected:
            extras += 1
        prior[p] = a
    counts["unmatched_repeats"] = extras
    onsets = {i:abs(ref[i]["onset"]-notes[j]["onset"])*1000 for i,j in pairs.items()}
    return counts, errors, matched, onsets


def summarize(rows):
    counts=Counter()
    releases,attacks=[],[]
    for c,e,_,a in rows:
        counts.update(c)
        releases.extend(e.values())
        attacks.extend(a.values())
    m,r,p=counts["matched"],counts["reference"],counts["predicted"]
    def percentiles(values):
        return np.percentile(values,[50,95]).round(3).tolist() if values else None
    return dict(counts, precision=round(100*m/max(p,1),3), recall=round(100*m/max(r,1),3),
                f1=round(200*m/max(r+p,1),3), releases=len(releases),
                release_ms=percentiles(releases), onset_ms=percentiles(attacks))


def run(manifest, baseline, release, output, astra=None):
    if output.exists():
        raise FileExistsError(output)
    sys.path.insert(0,str(release))
    import guitar_evidence as ge
    import guitar_review
    import guitar_passages as gp
    from guitar_suite import read, validate, reference
    for module in (ge,guitar_review,gp):
        assert Path(module.__file__).resolve().parent==release
    cases=read(manifest)
    validate(cases)
    prior=json.loads(subprocess.check_output([sys.executable,
        str(Path(__file__).with_name("guitar_native_benchmark.py")),"--worker",str(baseline),str(manifest)]))
    report=dict(manifest=ge.digest(manifest),baseline=prior["hashes"],cases={},regressions=[],
                release={s:ge.digest(release/s) for s in
                         ("guitar_evidence.py","guitar_review.py","guitar_passages.py","mt-spectrum.exe")})
    all_rows=[]
    for case in cases:
        name=case["name"]
        files={k:Path(v["file"]) for k,v in case["inputs"].items()}
        path=files["reference"]
        ref=reference(path,case["origin"]) if path.suffix.lower() in (".mid",".midi") else read(path)
        start=case["start"]
        assert 0<=start<=min(n["onset"] for n in ref)
        raw=ge.reconcile(*(read(files[k]) for k in ("tab","band","basic")))
        states=[]
        stamps=[perf_counter()]
        def capture(notes):
            stamps.append(perf_counter())
            states.append(notes)
        result=ge.refine_performance(raw,files["wav"],observe=capture)
        log=result["passageReview"]
        assert states[0]==prior["results"][name]["notes"], "3.2 checkpoint changed"
        assert states[-1]==result["notes"]
        assert all(gp.restore(result,i)["notes"]==notes for i,notes in enumerate(states))
        assert len(states)==1+len(log["passes"])<=1+gp.LIMIT
        def evaluate(notes):
            return score(ref,[n for n in notes if n["onset"]>=start])
        scored=list(map(evaluate,states))
        # Only compare releases on the same labelled attacks in all passes.
        common=set.intersection(*(set(r[1]) for r in scored))
        for _,errors,_,_ in scored:
            for k in set(errors)-common:
                del errors[k]
        all_rows.append(scored)
        entry=dict(stop=log["stop"],passes=[],baseline_seconds=prior["results"][name]["seconds"])
        if name=="34" and astra:
            entry["astra"]=summarize([evaluate(read(astra))])
            entry["astra_sha256"]=ge.digest(astra)
        for i,row in enumerate(scored):
            earlier=scored[max(0,i-1)]
            metrics=summarize([row])
            metrics.update(seconds=round(stamps[i+1]-stamps[i],6),
                           lost_previous=len(earlier[2]-row[2]),lost_baseline=len(scored[0][2]-row[2]),
                           gained_baseline=len(row[2]-scored[0][2]))
            if i:
                step=log["passes"][i-1]
                metrics.update(changes=Counter(c["reason"] for c in step["changes"]),
                               alternatives=len(step["reviews"]),blocked=Counter(step["blocked"].values()))
                if (metrics["lost_previous"] or metrics["lost_baseline"] or
                        metrics["f1"]<summarize([earlier])["f1"] or any(
                        row[0][k]>earlier[0][k] for k in ("possible_merges","missed_repeats"))):
                    report["regressions"].append([name,i,"attacks"])
                if common and any(a>b+.001 for a,b in zip(metrics["release_ms"],summarize([earlier])["release_ms"])):
                    report["regressions"].append([name,i,"release"])
            entry["passes"].append(metrics)
        report["cases"][name]=entry
        print(name,entry["stop"],[(m["extra"],m["release_ms"]) for m in entry["passes"]],flush=True)
    report["pooled"]=[]
    for i in range(max(map(len,all_rows))):
        stats=summarize([rows[min(i,len(rows)-1)] for rows in all_rows])
        stats["seconds"]=round(sum(c["passes"][i]["seconds"] for c in report["cases"].values()
                                   if i<len(c["passes"])),4)
        report["pooled"].append(stats)
    print(report["regressions"])
    with output.open("x") as f:
        json.dump(report,f,indent=2,allow_nan=False)
    if report["regressions"]:
        sys.exit("Review per-recording regressions before release")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    for k in ("manifest","baseline","release","output"):
        parser.add_argument(k,type=Path)
    parser.add_argument("--astra",type=Path)
    args=parser.parse_args()
    run(args.manifest,args.baseline.resolve(),args.release.resolve(),args.output,args.astra)
