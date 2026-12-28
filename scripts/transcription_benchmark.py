"""Compare saved TabSampler output against an aligned, single-performance MIDI reference."""
import argparse
from collections import defaultdict, deque
import json
from pathlib import Path
from statistics import median
import mido


def reference(path, origin):
    active = defaultdict(deque)
    seconds = origin
    notes = []
    for msg in mido.MidiFile(path):  # tempo-aware deltas in seconds
        seconds += msg.time
        if msg.type not in ("note_on", "note_off"):
            continue
        key = msg.channel, msg.note
        if msg.type == "note_on" and msg.velocity:
            active[key].append(seconds)
        elif active[key]:
            notes.append(dict(onset=active[key].popleft(), offset=seconds, pitch=msg.note))
        else:
            raise ValueError("Unpaired reference note-off")
    if any(active.values()):
        raise ValueError("Missing reference note-off")
    return sorted(notes, key=lambda n: n["onset"])


def match(ref, pred, interval=0, *, tolerance=.050):
    if not 0 <= tolerance <= 1:
        raise ValueError("Invalid onset tolerance")
    # Maximum-cardinality bipartite matching. Prefer closer attacks when exploring ties.
    candidates = {}
    for i, a in enumerate(ref):
        distances = [(abs(a["onset"]-b["onset"]), j) for j, b in enumerate(pred)
                     if abs(a["pitch"]-b["pitch"]) == interval and abs(a["onset"]-b["onset"]) <= tolerance + 1e-9]
        candidates[i] = [j for _, j in sorted(distances)]
    owners = {}

    def assign(i, seen):
        for j in candidates[i]:
            if j not in seen:
                seen.add(j)
                if j not in owners or assign(owners[j], seen):
                    owners[j] = i
                    return True
        return False

    for i in sorted(candidates, key=lambda k: len(candidates[k])):
        assign(i, set())
    return {i: j for j, i in owners.items()}


def assess(ref, pred, start, end, corrections=None):
    if not start < end:
        raise ValueError("Invalid evaluation window")
    ref = [n for n in ref if start <= n["onset"] < end]
    # TabSampler uses low E first. Count at most one conflict per attack.
    tuning = [40, 45, 50, 55, 59, 64]
    busy = defaultdict(float)
    invalid = unassigned = 0
    selected = []
    for n in sorted(pred, key=lambda x: x["onset"]):
        if "string" not in n:
            if start <= n["onset"] < end:
                selected.append(n)
                unassigned += 1
            continue
        string, fret = n["string"], n["fret"]
        if start <= n["onset"] < end:
            selected.append(n)
            if (not 0 <= string < len(tuning) or not 0 <= fret <= 24
                    or tuning[string]+fret != n["pitch"] or busy[string] > n["onset"] + 1e-6):
                invalid += 1
        busy[string] = max(busy[string], n["offset"])
    pairs = match(ref, selected)
    used = set(pairs.values())
    octaves = match([n for i, n in enumerate(ref) if i not in pairs],
                    [n for j, n in enumerate(selected) if j not in used], 12)
    r, p, hits = len(ref), len(selected), len(pairs)

    def error(key):
        if any(ref[i].get(key) is None for i in pairs):
            return None
        return round(1000*median(abs(ref[i][key]-selected[j][key]) for i, j in pairs.items()), 2) if hits else None

    def ratio(a, b):
        return round(a/b, 5) if b else None

    # One insert/delete per unmatched attack, or one transpose for an octave pair.
    edits = r + p - 2*hits - len(octaves)
    return dict(reference=r, predicted=p, matched=hits, precision=ratio(hits, p),
                recall=ratio(hits, r), f1=ratio(2*hits, r+p), median_onset_ms=error("onset"),
                median_release_ms=error("offset"), possible_octave_errors=len(octaves),
                invalid_fingerings=invalid, unassigned=unassigned, attack_corrections=edits,
                attack_corrections_per_minute=ratio(60*edits, end-start),
                observed_corrections_per_minute=(
                    ratio(60*corrections, end-start) if corrections is not None else None))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("midi", type=Path)
    parser.add_argument("tabsampler", type=Path)
    parser.add_argument("--origin", required=True, type=float, help="source seconds at MIDI time zero")
    parser.add_argument("--start", required=True, type=float)
    parser.add_argument("--end", required=True, type=float)
    parser.add_argument("--corrections", type=int, help="observed manual edits in this interval")
    args = parser.parse_args()
    if args.start >= args.end or (args.corrections is not None and args.corrections < 0):
        parser.error("Check time range and correction count")
    print(json.dumps(assess(reference(args.midi, args.origin), json.loads(args.tabsampler.read_text())["notes"],
                            args.start, args.end, args.corrections), indent=2))
