"""Local solo guitar evidence. Time zero is the start of the decoded source, including silence."""
import csv
import hashlib
import json
import math
import subprocess
import tempfile
import wave
from collections import defaultdict
from bisect import bisect_left
from pathlib import Path

PITCH_SETTINGS = {"onset-threshold": .5, "frame-threshold": .3, "minimum-note-length": 58}
WSL = ["wsl.exe", "-d", "Ubuntu", "--exec"]


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def linux_path(path):
    return subprocess.check_output([*WSL, "wslpath", "-a", "-u", path.resolve().as_posix()],
                                   encoding="utf8").strip()


def basic_pitch(backend, source, seconds, job):
    """Use the offline environment shipped with TabSampler, at more sensitive thresholds."""
    model = backend.ROOT / ".runtime/TabSampler/offline/basic-pitch/nmp.onnx"
    home = subprocess.check_output([*WSL, "printenv", "HOME"], encoding="utf8").strip()
    with tempfile.TemporaryDirectory(dir=job) as tmp:
        audio = Path(tmp) / "mono.wav"
        limit = ["-t", seconds] if seconds else []
        backend.run([backend.FFMPEG, "-v", "error", "-nostdin", "-i", source, *limit,
                     "-ac", 1, "-ar", 22050, "-c:a", "pcm_s16le", audio])
        with wave.open(str(audio), "rb") as wav:
            duration = wav.getnframes() / wav.getframerate()
        folder = linux_path(Path(tmp))
        backend.run([*WSL, "unshare", "-Urn", home + "/.local/share/sheetsage-guitar/pitch/bin/basic-pitch",
                     folder, folder + "/mono.wav", "--save-note-events", "--model-path", linux_path(model),
                     *[item for k, v in PITCH_SETTINGS.items() for item in ("--" + k, v)]])
        output, = Path(tmp).glob("*.csv")
        with output.open(encoding="utf-8-sig", newline="") as stream:
            rows = csv.reader(stream)
            if next(rows)[:4] != ["start_time_s", "end_time_s", "pitch_midi", "velocity"]:
                raise ValueError("Unexpected Basic Pitch note format.")
            notes = [dict(onset=float(a), offset=float(b), pitch=int(p), velocity=int(v),
                          bends=[int(x) for x in bends]) for a, b, p, v, *bends in rows]
    result = dict(notes=notes, duration=duration, sampleRate=22050, settings=PITCH_SETTINGS,
                  modelSha256=digest(model))
    (job / "basic-pitch.json").write_text(json.dumps(result), encoding="utf8")
    return result


def pair(left, right, window):
    """Pair nearest equal pitches once. Distinct attacks from one stream never collapse."""
    by_pitch = defaultdict(list)
    for row in right:
        by_pitch[row["pitch"]].append(row)
    edges = []
    for a in left:
        for b in by_pitch[a["pitch"]]:
            delta = abs(a["onset"] - b["onset"])
            if delta <= window:
                edges.append((delta, a["id"], b["id"]))
    taken, matched = set(), {}
    for _, a, b in sorted(edges):
        if a not in matched and b not in taken:
            matched[a] = b
            taken.add(b)
    return matched


def reconcile(tab, band, basic):
    """TabSampler is the primary take. Basic Pitch shares its model, so only
    YourMT3 plus a separate Basic Pitch attack can fill a missing note."""
    duration = basic["duration"]
    if not math.isfinite(duration) or duration <= 0:
        raise ValueError("Invalid source duration.")
    candidates = {}

    def collect(model, rows):
        valid = []
        for index, raw in enumerate(rows):
            a, b = (raw["start"], raw["end"]) if model == "YourMT3" else (raw["onset"], raw["offset"])
            key = f"{model}:{index}"
            row = dict(id=key, model=model, onset=a, offset=b, pitch=raw["pitch"], raw=raw, decision="unconfirmed")
            candidates[key] = row
            if raw.get("drum"):
                row["decision"] = "percussion"
            elif not (math.isfinite(a) and math.isfinite(b) and 0 <= a < min(b, duration)
                      and 0 <= raw["pitch"] <= 127):
                row["decision"] = "outside-source"
            else:
                valid.append(row)
        return valid

    anchors = collect("TabSampler", tab["notes"])
    mt = collect("YourMT3", band)
    bp = collect("BasicPitch", basic["notes"])
    tuning = tab["tuning"]
    notes = []
    window = .060
    recovery = .045
    previous_end = defaultdict(float)
    available = {}
    anchors_by_pitch = defaultdict(list)
    for anchor in sorted(anchors, key=lambda x: x["onset"]):
        string = anchor["raw"]["string"]
        available[anchor["id"]] = previous_end[string]
        previous_end[string] = max(previous_end[string], anchor["offset"])
        anchors_by_pitch[anchor["pitch"]].append(anchor)
    mt_links = pair(anchors, mt, window)
    bp_links = pair(anchors, bp, window)

    def accept(head, support, reason):
        members = [head] + [candidates[k] for k in support if k]
        raw = head["raw"]
        velocity = raw.get("velocity", round(127 * raw.get("transcriber_confidence", .76)))
        note = dict(eventId=head["id"], onset=head["onset"], offset=min(head["offset"], duration),
                    pitch=head["pitch"], velocity=max(1, min(127, velocity)), reason=reason,
                    evidence=[r["id"] for r in members])
        if any(raw.get(k) for k in ("locked", "stringLocked", "fretLocked", "protected")):
            note["locked"] = True
        if raw.get("letRing"):
            note["letRing"] = True
        # Estimate the attack from the two independent detector families.
        # Preserve close neighbours (including unisons) exactly as played.
        mt_note = next((r for r in members if r["model"] == "YourMT3"), None)
        if mt_note and not note.get("locked") and not any(a is not head and abs(a["onset"]-head["onset"]) <= 2*window
                               for a in anchors_by_pitch[head["pitch"]]):
            centre = (head["onset"] + mt_note["onset"]) / 2
            # A small onset refinement must not introduce a new string collision.
            if available.get(head["id"], 0) <= centre < note["offset"]:
                note["onset"] = centre
        # String and fret are evidence only. The editor assigns all strings after quantisation.
        if "string" in raw:
            note.update(string=raw["string"], fret=raw["fret"])
        notes.append(note)
        for row in members:
            row.update(decision="accepted" if row is head else "support", eventId=head["id"])

    for n in anchors:
        accept(n, [mt_links.get(n["id"]), bp_links.get(n["id"])], "TabSampler")
    free_bp = [r for r in bp if "eventId" not in r]
    free_mt = [r for r in mt if "eventId" not in r]
    # A second instrument label is not an independent vote. Require an unused
    # onset in both streams and an overlapping sounding interval.
    fills = pair(free_bp, free_mt, recovery)
    for n in free_bp:
        if n["id"] not in fills:
            continue
        other = candidates[fills[n["id"]]]
        if min(n["offset"], other["offset"]) <= max(n["onset"], other["onset"]):
            continue
        # A second, softer decode often splits a continuous sustain. If the
        # proposed note is mostly covered, keep it for review unless the
        # independent stream also resolves a distinct re-pick.
        covered = False
        for anchor in anchors_by_pitch[n["pitch"]]:
            overlap = min(anchor["offset"], n["offset"]) - max(anchor["onset"], n["onset"])
            close = abs(n["onset"] - anchor["onset"]) <= .080
            if overlap <= 0 or (not close and overlap <= .5 * (n["offset"] - n["onset"])):
                continue
            prior = candidates.get(mt_links.get(anchor["id"]))
            if prior and (prior["offset"] <= other["onset"] or other["offset"] <= prior["onset"]):
                continue
            n.update(decision="possible-sustain", nearEventId=anchor["id"])
            covered = True
            break
        if covered:
            continue
        if not any(0 <= n["pitch"]-p-tuning.get("capo", 0) <= tuning.get("n_frets", 24)
                   for p in tuning["open_pitches"]):
            n["decision"] = "outside-tuning"
            continue
        accept(n, [other["id"]], "BasicPitch+YourMT3")

    for row in free_mt:
        if "eventId" not in row:
            nearby = [n for n in notes if n["pitch"] == row["pitch"]
                      and abs(n["onset"]-row["onset"]) <= window]
            if nearby:
                closest = min(nearby, key=lambda n: abs(n["onset"]-row["onset"]))
                row.update(decision="possible-duplicate", nearEventId=closest["eventId"])
    notes.sort(key=lambda n: n["onset"])
    notes, deferred = screen_singletons(notes, candidates, mt, bp)
    return dict(schemaVersion=1, type="guitar-evidence", clock="source seconds", duration=duration,
                settings=dict(supportSeconds=window, recoverySeconds=recovery, singletonReview=1),
                deferredSingletons=deferred,
                tuning=tuning, candidates=list(candidates.values()), notes=notes)


def screen_singletons(notes, candidates, mt, bp):
    """Set aside weak, isolated TabSampler proposals only where both other streams are active."""
    activity = [sorted(r["onset"] for r in rows) for rows in (mt, bp)]
    pitch_times = defaultdict(list)
    for r in candidates.values():
        if r["decision"] not in ("percussion", "outside-source"):
            pitch_times[r["pitch"]].append(r["onset"])
    for times in pitch_times.values():
        times.sort()

    def active(times, onset):
        i = bisect_left(times, onset - .75)
        return i < len(times) and times[i] <= onset + .75

    keep, defer = [], []
    for note in notes:
        head = candidates[note["eventId"]]
        onset = note["onset"]
        times = pitch_times[note["pitch"]]
        i = bisect_left(times, onset - .15)
        # A second same-pitch event can be a fast re-pick, unison or near miss.
        isolated = i+1 == len(times) or times[i+1] > onset + .15
        weak = head["raw"].get("transcriber_confidence", 1.) < .60
        if (not note.get("locked") and head["model"] == "TabSampler" and len(note["evidence"]) == 1 and weak
                and isolated and all(active(t, onset) for t in activity)):
            defer.append(note)
        else:
            keep.append(note)
    if not keep:
        return notes, []
    for n in defer:
        candidates[n["eventId"]]["decision"] = "weak-singleton"
    return keep, defer


def refine_performance(evidence, wav, *, cache=None, observe=None):
    """Check short same-string precursors and disputed releases on the source clock."""
    import numpy as np

    rows = {r["id"]: r for r in evidence["candidates"]}
    notes = evidence["notes"]
    with wave.open(str(wav), "rb") as source:
        if (source.getframerate(), source.getsampwidth(), source.getnchannels()) != (16000, 2, 1):
            raise ValueError("Expected mono 16 kHz PCM16")
        if abs(source.getnframes()/16000 - evidence["duration"]) > .1:
            raise ValueError("Audio duration mismatch")
        kernels = {}

        def levels(note, times):
            pitch = note["pitch"]
            if pitch not in kernels:
                phase = np.arange(960) * (2j * np.pi * 440 * 2**((pitch-69)/12) / 16000)
                kernels[pitch] = np.hanning(960) * np.exp(phase) / 240
            starts = np.rint(np.asarray(times) * 16000).astype(int) - 480
            start = max(0, int(starts.min()))
            source.setpos(start)
            raw = np.frombuffer(source.readframes(int(starts.max())+960-start), "<i2")
            data = np.pad(raw, (480, 960)).astype(float) / 32768
            frames = data[(starts-start+480)[:, None]+np.arange(960)]
            return np.abs(np.einsum("ij,j->i", frames, kernels[pitch]))

        next_string, next_pitch = {}, {}
        removed, kept, releases = [], [], []
        for n in reversed(notes):
            p, st, a, b = n["pitch"], n.get("string"), n["onset"], n["offset"]
            other = next_pitch.get(p)
            mt = next((rows[i] for i in n["evidence"] if rows[i]["model"] == "YourMT3"), None)
            # Two Basic Pitch decodes can split a quiet lead-in before a single pluck.
            if (not n.get("locked") and other and st is not None and other.get("string") == st and not mt
                    and .060 <= other["onset"]-a <= .150 and abs(b-other["onset"]) <= .025
                    and other["offset"]-other["onset"] >= .16):
                u = other["onset"]
                before = levels(n, np.linspace(a+.015, u-.03, 4)).max()
                after = levels(n, [u+.03, u+.07]).min()
                if after > .015 and before < .10*after:
                    removed.append(n)
                    continue
            end = n
            # Only arbitrate detector disagreements. Require sustained energy or
            # sustained decay and never extend across a re-pluck or string change.
            if not n.get("locked") and not n.get("letRing") and mt and st is not None and abs(mt["offset"]-b) >= .14:
                limit = min(evidence["duration"], next_string.get(st, math.inf),
                            other["onset"] if other else math.inf, b+.6, a+5)
                stop = min(limit, max(b, mt["offset"]))
                early = min(b, mt["offset"])
                dispute = dict(eventId=n["eventId"], original=b, alternative=mt["offset"],
                               selected=b, status="bounded")
                releases.append(dispute)
                if stop > early+.12 and early >= a+.09:
                    times = np.arange(a+.03, stop-.01, .02)
                    power = levels(n, times)
                    peak = power[:7].max()
                    dispute.update(status="uncertain", firstFrame=round(float(times[0]), 6), step=.02,
                                   envelope=power.round(6).tolist())
                    if peak > .012:
                        low = power < max(.002, .10*peak)
                        quiet = np.flatnonzero(np.convolve(low.astype(int), np.ones(5), "valid") == 5)
                        decay = times[quiet[0]] if len(quiet) else stop
                        release = b
                        # Both detectors may carry a muted string past an abrupt stop.
                        # Require a clear attack and persistent silence well before both ends.
                        if (a+.10 <= decay < early-.10 and peak > .03
                                and np.max(power[times >= decay]) < .065*peak):
                            release = decay
                        elif mt["offset"] < b and early-.06 <= decay <= b-.12 and decay < stop:
                            release = max(early, decay)
                        elif mt["offset"] > b and decay >= b+.12:
                            sustain = power[(times >= b-.04) & (times < decay)]
                            if len(sustain) and sustain.min() > .14*peak:
                                release = decay
                        if release != b:
                            end = dict(n, offset=float(release), originalOffset=b)
                            dispute.update(selected=float(release), status="extend" if release > b else "shorten")
            kept.append(end)
            next_pitch[p] = n
            if st is not None:
                next_string[st] = a
    deferred = {n["eventId"] for n in removed}
    candidates = [dict(r, decision="weak-precursor") if r.get("eventId") in deferred else r
                  for r in evidence["candidates"]]
    from guitar_review import review
    adjusted = dict(evidence, notes=kept[::-1], candidates=candidates,
                    performanceReview=dict(version=2, deferred=removed[::-1], releases=releases[::-1]))
    initial = review(adjusted, wav, cache)
    if "measurements" not in initial["multiResolutionReview"]:
        return initial
    from guitar_passages import refine
    if observe:
        observe(initial["notes"])
    try:
        return refine(initial, wav, observe)
    except (OSError, wave.Error, EOFError, MemoryError) as exc:
        return dict(initial, passageReview=dict(error=str(exc)))


# Experimental logistic filter fitted on three turnarounds and one performance.
# See tools used.md for the split, false negatives and evaluation limitations.
PILOT_WEIGHTS = (-7.4360789, 10.7177686, 3.0525428, .480911, -.163192)
PILOT_CUTOFF = .14


def calibrated_result(evidence, wav):
    """Return an optional filtered view. Keep the original evidence and its event IDs intact."""
    import numpy as np

    window = np.hanning(2048)
    size = 8192
    offsets = np.array([-1440, -800, 360, 880, 1440])
    indices = offsets[:, None] + np.arange(-1024, 1024) + 2464
    harmonic_weights = np.array([.6, .25, .15])
    models = {c["id"]: c["model"] for c in evidence["candidates"]}
    kept, deferred = [], []
    with wave.open(str(wav), "rb") as source:
        if (source.getframerate(), source.getsampwidth(), source.getnchannels()) != (16000, 2, 1):
            raise ValueError("Expected mono 16 kHz PCM16 for the optional guitar filter")
        if abs(source.getnframes() / 16000 - evidence["duration"]) > .1:
            raise ValueError("Guitar filter audio length differs from the recording")
        for note in evidence["notes"]:
            # The training data covers standard guitar. Preserve out-of-range events.
            if not 40 <= note["pitch"] <= 88:
                kept.append(dict(note, attackScore=None))
                continue
            # Read a small region around each pluck, including silence beyond either edge.
            centre = round(note["onset"] * 16000)
            start = max(0, centre - 2464)
            source.setpos(start)
            left = max(0, 2464 - centre)
            raw = np.frombuffer(source.readframes(4928 - left), dtype="<i2")
            audio = np.zeros(4928, dtype=np.float32)
            audio[left:left+len(raw)] = raw.astype(np.float32) / 32768
            spectrum = np.abs(np.fft.rfft(audio[indices] * window, n=size))
            frequency = 440 * 2 ** ((note["pitch"] - 69) / 12)
            bins = np.rint(frequency * np.arange(1, 4) * size / 16000).astype(int)
            peaks = spectrum[:, bins[:, None] + np.arange(-2, 3)].max(axis=2)
            before, after = peaks[:2].mean(axis=0), peaks[2:].max(axis=0)
            rise = np.clip(np.log2((after + .05) / (before + .05)), -2, 5) @ harmonic_weights
            level = (after @ harmonic_weights) / (.05 + spectrum[2:, 36:1500].max())
            supported = any(models[i] == "YourMT3" for i in note["evidence"])
            features = [1., note["velocity"] / 127, float(supported), rise, level]
            score = 1 / (1 + math.exp(-float(np.dot(PILOT_WEIGHTS, features))))
            dest = kept if note.get("locked") or score >= PILOT_CUTOFF else deferred
            dest.append(dict(note, attackScore=score))
    if not kept or not deferred:
        return None
    view = {k: v for k, v in evidence.items() if k not in ("notes", "candidates", "acousticReview", "performanceReview", "multiResolutionReview", "passageReview")}
    view.update(notes=kept, sourceEvidence="guitar-evidence.v1.json",
                calibration=dict(profile="solo-pilot-b", weights=PILOT_WEIGHTS,
                                 cutoff=PILOT_CUTOFF, deferred=deferred))
    return view


def write_calibrated(backend, job, evidence):
    # A missing optional dependency or unusable WAV must never fail the primary result.
    path = job / "guitar-calibrated.v1.json"
    tmp = path.with_suffix(".tmp")
    try:
        path.unlink(missing_ok=True)
        view = calibrated_result(evidence, job / "band-input.wav")
        if view is not None:
            tmp.write_text(json.dumps(view, allow_nan=False), encoding="utf8")
            tmp.replace(path)
            count = len(view["calibration"]["deferred"])
            backend.event(f"Optional guitar pilot set aside {count} attacks for review", 99)
    except Exception as exc:
        backend.event(f"Optional guitar pilot unavailable: {exc}", 99)


def combine_job(backend, source, job, seconds, quality, *, voice_to_guitar=False):
    # Preserve the combined detector path that already captures pitched speech.
    # Both modes share the same source clock, note review and TAB assignment.
    tab = job / "tabsampler.json"
    if not tab.exists():
        backend.event("Mapping voice to guitar TAB" if voice_to_guitar else "Listening for solo guitar with TabSampler", 80)
        wav = job / "guitar-input.wav"
        limit = ["-t", seconds] if seconds else []
        backend.run([backend.FFMPEG, "-v", "error", "-nostdin", "-y", "-i", source, *limit,
                     "-ac", 2, "-ar", 44100, wav])
        backend.run(["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                     backend.ROOT / "Run-OfflineGuitar.ps1", "-Audio", wav, "-Output", tab])
    backend.event("Checking additional attacks with Basic Pitch", 90)
    basic = basic_pitch(backend, source, seconds, job)
    backend.event("Combining guitar detections before fingering", 98)
    result = reconcile(json.loads(tab.read_text(encoding="utf-8-sig")),
                       json.loads((job / "band-notes.json").read_text(encoding="utf8")), basic)
    if not result["notes"]:
        raise ValueError("No supported guitar attacks. Original detections are in the results folder.")
    backend.event("Checking octave attacks, gaps and ringing strings", 98)
    try:
        result = refine_performance(result, job / "band-input.wav")
        if error := result.get("multiResolutionReview", {}).get("error"):
            backend.event(f"Using single-resolution audio review: {error}", 98)
        if error := result.get("passageReview", {}).get("error"):
            backend.event(f"Keeping initial audio review. Passage analysis failed. {error}", 98)
    except (ImportError, OSError, ValueError, wave.Error, EOFError) as exc:
        backend.event(f"Audio duration check unavailable: {exc}", 98)
    if voice_to_guitar:
        result["voiceToGuitar"] = True
    result.update(sourceSha256=digest(source), tabQuality=quality,
                  basicPitch={k: v for k, v in basic.items() if k != "notes"})
    path = job / "guitar-evidence.v1.json"
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(result, allow_nan=False), encoding="utf8")
    tmp.replace(path)
    write_calibrated(backend, job, result)
    backend.event(f'Combined {len(result["notes"])} guitar attacks', 99)
