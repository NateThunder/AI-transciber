"""Local spectral review of octave conflicts and gaps in solo-guitar candidates."""
from bisect import bisect_left
from collections import defaultdict
import hashlib
import math
from pathlib import Path
import wave

# Keys are source sample and sounding pitch. Model decisions are always recomputed.
VERSION = 1


class Spectrum:
    def __init__(self, wav, cache=None):
        import numpy as np

        with open(wav, "rb") as f:
            self.identity = hashlib.file_digest(f, "sha256").hexdigest()
        self.values = {}
        if cache and cache.get("audioSha256") == self.identity and cache.get("version") == VERSION:
            self.values.update(cache["measurements"])
        self.window = np.hanning(1280)
        self.offsets = np.array([-1280, -720, 480, 960, 1600, 2560])
        self.indices = self.offsets[:, None] + np.arange(-640, 640) + 1920
        self.source = wave.open(str(wav), "rb")
        if (self.source.getframerate(), self.source.getsampwidth(), self.source.getnchannels()) != (16000, 2, 1):
            self.source.close()
            raise ValueError("Spectral review requires mono 16 kHz PCM16")

    def gap_peaks(self, start, stop):
        """Scan even where all three models were silent. Proposals stay review-only."""
        import numpy as np

        # Bounded chunks avoid allocating a whole silent passage at once.
        last = -1.
        for left in np.arange(start+.11, stop-.11, 3.):
            centres = np.arange(left, min(left+3., stop-.11), .02)
            if not len(centres):
                continue
            first = round(left*16000)-1280
            self.source.setpos(min(first, self.source.getnframes()))
            count = 2560+320*len(centres)
            raw = np.frombuffer(self.source.readframes(count), "<i2")
            data = np.pad(raw, (0, count-len(raw))).astype(float)/32768
            frames = np.lib.stride_tricks.sliding_window_view(data, 1280)[::320]
            mag = np.abs(np.fft.rfft(frames*self.window, n=2048))[:, 10:190]/320
            change = mag[4:]-mag[:-4]
            for t, delta in zip(centres, change):
                k = delta.argmax()
                if delta[k] < .025 or t-last < .10:
                    continue
                hz = (k+10)*16000/2048
                p = round(69+12*math.log2(hz/440))
                key, m = self.measure(t, p)
                if m["rise"] > 3 and m["sustain"] > .008 and m["dominance"] > .55:
                    yield dict(onset=round(float(t), 5), pitch=p, measurement=key)
                    last = t

    def measure(self, onset, pitch):
        import numpy as np

        centre = round(onset * 16000)
        key = f"{centre}/{pitch}"
        if key in self.values:
            return key, self.values[key]
        start = max(0, centre-1920)
        left = max(0, 1920-centre)
        self.source.setpos(min(start, self.source.getnframes()))
        raw = np.frombuffer(self.source.readframes(5120-left), dtype="<i2")
        region = np.zeros(5120)
        region[left:left+len(raw)] = raw / 32768.
        spec = np.abs(np.fft.rfft(region[self.indices] * self.window, n=4096)) / 320
        hz = 440 * 2 ** ((pitch-69)/12)
        bins = np.rint(hz * np.array([.5, 1, 2, 3]) * 4096/16000).astype(int)
        bands = spec[:, bins[:, None]+np.arange(-2, 3)].max(axis=2)
        low, main, second, third = bands.T
        before = main[:2].max()
        level = main[2:4].max()
        values = dict(before=before, attack=level, sustain=main[4], tail=main[5],
                      bassBefore=low[:2].max(), bass=low[2:4].max(),
                      second=second[2:4].max(), third=third[2:4].max(),
                      rise=(level+.001)/(before+.001),
                      dominance=level/(.001+spec[2:4, 18:1200].max()))
        self.values[key] = {k: round(float(v), 6) for k,v in values.items()}
        return key, self.values[key]


def octave_decision(m, delay):
    """An octave shares partials with the bass. Simultaneous evidence is suggestive only."""
    if delay >= .12 and m["bassBefore"] > .008:
        if m["rise"] >= 2 and m["attack"] > .008 and m["sustain"] > .004:
            return "delayed-attack"
        if (m["rise"] < 1.2 and m["before"] > .005 and m["attack"] < .55*m["bass"]
                and .65*m["bassBefore"] <= m["bass"] <= 1.35*m["bassBefore"]):
            return "ringing-overtone"
    if (abs(delay) <= .05 and m["attack"] > max(.01, .45*m["bass"])
            and m["sustain"] > .006 and m["rise"] > 2 and m["third"] > .04*m["attack"]):
        return "possible-octave-dyad"
    return "ambiguous-octave"


def review(evidence, wav, cache=None):
    spec = Spectrum(wav, cache)
    try:
        result = _review(evidence, spec)
    finally:
        spec.source.close()
    return multi_resolution(result, wav, Path(__file__).with_name("mt-spectrum.exe"))


def _review(evidence, spec):
    events = evidence["notes"]
    by_pitch = defaultdict(list)
    for event in events:
        by_pitch[event["pitch"]].append(event)
    times = {p: [n["onset"] for n in ns] for p, ns in by_pitch.items()}
    attacks = [n["onset"] for n in events]
    tuning = evidence["tuning"]
    sources = {r["id"]: r for r in evidence["candidates"]}
    decisions, deferred, recovered = [], [], []
    kept, updates = [], {}
    for n in events:
        a, p = n["onset"], n["pitch"]
        if not 28 <= p <= 96:
            kept.append(n)
            continue
        key, m = spec.measure(a, p)
        bass = next((b for b in reversed(by_pitch[p-12]) if b["onset"] <= a+.05
                     and b["offset"] >= a+.035), None)
        tag = "attack"
        if bass:
            tag = octave_decision(m, a-bass["onset"])
        elif len(n["evidence"]) < 2 or m["rise"] < 1.35:
            tag = "uncertain-attack"
        linked = [sources[i] for i in n["evidence"]]
        decisions.append(dict(eventId=n["eventId"], measurement=key, assessment=tag,
                              bassId=bass["eventId"] if bass else None))
        # Do not erase a possible simultaneous dyad or an independently supported pluck.
        if (not n.get("locked") and tag == "ringing-overtone" and n["velocity"] < 76
                and not any(r["model"] == "YourMT3" for r in linked)
                and m["rise"] <= 1.02 and m["attack"] < .32*m["bass"]
                and m["third"] < .04*m["attack"]):
            deferred.append(n)
            for r in linked:
                updates[r["id"]] = "possible-overtone"
        else:
            kept.append(n)

    # Check unused model events inside gaps, including fragments that the first
    # pass considered a sustain. Keep close repeats for review, never double them.
    for r in sorted(sources.values(), key=lambda c: c["onset"]):
        if r["decision"] not in ("unconfirmed", "possible-sustain", "weak-singleton"):
            continue
        p, a = r["pitch"], r["onset"]
        if not 28 <= p <= 96 or not any(0 <= p-s-tuning.get("capo", 0) <= tuning.get("n_frets", 24)
                                       for s in tuning["open_pitches"]):
            continue
        i = bisect_left(attacks, a)
        in_gap = 0 < i < len(attacks) and attacks[i]-attacks[i-1] >= .26
        if not in_gap:
            # A deferred string can also be missing inside an otherwise detected chord.
            if r["decision"] == "weak-singleton":
                key, _ = spec.measure(a, p)
                decisions.append(dict(eventId=r["id"], measurement=key, assessment="chord-alternative"))
            continue
        key, m = spec.measure(a, p)
        same = times.get(p, [])
        j = bisect_left(same, a)
        separated = ((not j or a-same[j-1] > .16) and (j == len(same) or same[j]-a > .16)
                     and not any(n["onset"] < a < n["offset"] for n in by_pitch[p]))
        # Restrict automatic fills to isolated, dominant new fundamentals
        # inside a phrase. A ringing partial or a weak inner voice remains reviewable.
        clear = (separated and .10 <= a-attacks[i-1] <= 1.5 and .10 <= attacks[i]-a <= 1.5
                 and r["offset"]-a >= .10 and m["rise"] > 6 and m["dominance"] > .80
                 and m["attack"] > .035 and m["sustain"] > .30*m["attack"]
                 and m["second"] > .035*m["attack"] and m["bass"] < .15*m["attack"]
                 and r["model"] == "YourMT3" and 24 <= r["raw"].get("program", -1) <= 31
                 and not any(n["pitch"] == p and abs(n["onset"]-a) < .16 for n in recovered))
        decisions.append(dict(eventId=r["id"], measurement=key,
                              assessment="gap-recovered" if clear else "gap-alternative"))
        if clear:
            end = min(evidence["duration"], r["offset"], same[j] if j < len(same) else math.inf)
            recovered.append(dict(eventId=r["id"], onset=a, offset=end, pitch=p,
                                  velocity=max(1, min(127, r["raw"].get("velocity", 80))),
                                  reason="YourMT3+audio", evidence=[r["id"]]))
            updates[r["id"]] = "audio-recovered"
    if not kept and not recovered:
        kept, deferred, updates = events, [], {}
    candidates = [dict(r, decision=updates[r["id"]], eventId=r.get("eventId", r["id"]))
                  if r["id"] in updates else r for r in evidence["candidates"]]
    silent_gaps = []
    candidate_times = sorted(r["onset"] for r in sources.values()
                             if r["decision"] not in ("percussion", "outside-source"))
    for start, stop in zip(attacks, attacks[1:]):
        if stop-start < .35:
            continue
        for proposal in spec.gap_peaks(start, stop):
            a = proposal["onset"]
            i = bisect_left(candidate_times, a-.08)
            if (i == len(candidate_times) or candidate_times[i] > a+.08) and any(
                    0 <= proposal["pitch"]-s-tuning.get("capo", 0) <= tuning.get("n_frets", 24)
                    for s in tuning["open_pitches"]):
                silent_gaps.append(proposal)
    details = dict(version=VERSION, audioSha256=spec.identity, measurements=spec.values,
                   audioOnlyAlternatives=silent_gaps,
                   decisions=decisions, deferred=deferred, recovered=[n["eventId"] for n in recovered])
    return dict(evidence, notes=sorted(kept+recovered, key=lambda n:n["onset"]),
                candidates=candidates, acousticReview=details)



def multi_resolution(evidence, wav, executable):
    """Compare each proposed attack with both FFT windows on the original clock."""
    import json
    import subprocess

    notes = evidence["notes"]
    request = dict(wav=str(Path(wav).resolve()),
                   events=[[n["eventId"], n["onset"], n["pitch"]] for n in notes],
                   models=[[r["onset"], r["pitch"], r["model"], r["id"], r["raw"].get("string")]
                           for r in evidence["candidates"] if r["decision"] not in ("outside-source", "percussion")])
    try:
        run = subprocess.run([str(executable)], input=json.dumps(request).encode(),
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True,
                             creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
                             timeout=max(30., evidence["duration"]))
        native = json.loads(run.stdout)
        if native["version"] != 1 or not isinstance(native["measurements"], dict):
            raise ValueError("Invalid spectrum response")
        return apply_spectrum(evidence, native)
    except (OSError, subprocess.SubprocessError, ValueError, KeyError, TypeError) as exc:
        return dict(evidence, multiResolutionReview=dict(error=str(exc)))


def apply_spectrum(evidence, native):
    """Defer weak re-detections only when both time scales suggest sustain."""
    notes = evidence["notes"]
    candidates = {r["id"]: r for r in evidence["candidates"]}
    pitch_times = defaultdict(list)
    for n in notes:
        pitch_times[n["pitch"]].append(n["onset"])
    kept, deferred = [], []
    for n in notes:
        m = native["measurements"].get(n["eventId"])
        onset = n["onset"]
        same = pitch_times[n["pitch"]]
        i = bisect_left(same, onset-.18)
        repeat = i+1 < len(same) and same[i+1] <= onset+.18
        # Basic Pitch and TabSampler share a detector. An independent YourMT3
        # vote, an audible attack or a possible fast repeat vetoes deferral.
        if (m and m["complete"] and not m["attack"] and m["continuing"]
                and m["before"] > 85 and n["velocity"] < 76 and not repeat
                and not n.get("locked") and n["reason"] == "TabSampler"
                and all(candidates[k]["model"] != "YourMT3" for k in n["evidence"])):
            deferred.append(n)
        else:
            kept.append(n)
    if not kept:
        kept, deferred = notes, []
    ids = {k for n in deferred for k in n["evidence"]}
    rows = [dict(r, decision="possible-continuation", priorDecision=r["decision"])
            if r["id"] in ids else r for r in evidence["candidates"]]
    return dict(evidence, notes=kept, candidates=rows,
                multiResolutionReview=dict(native, deferred=deferred))
