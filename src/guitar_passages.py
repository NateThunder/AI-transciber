"""Local passage review on the source clock. No score, labels or AI service at runtime."""
from bisect import bisect_left, bisect_right
from collections import defaultdict
import wave
import json
import subprocess
from pathlib import Path

import numpy as np

STEP = .01
LIMIT = 3


def locked(note):
    return any(note.get(k) for k in ("locked", "stringLocked", "fretLocked", "protected"))


class Audio:
    """Reuse pitch and partial envelopes. A frame belongs to its centre, even across blocks."""
    def __init__(self, wav):
        self.tracks = {}
        with wave.open(str(wav), "rb") as source:
            if (source.getframerate(),source.getsampwidth(),source.getnchannels()) != (16000,2,1):
                raise ValueError("Expected mono 16 kHz PCM16")
            count = source.getnframes()
            self.wav = wav
            self.power = np.zeros((count//160+1,69,3),dtype=np.float32)
            window = np.hanning(1280)/320/32768
            freq = 440*2**((np.arange(28,97)-69)/12)
            bins = np.rint(freq[:,None]*np.arange(1,4)*2048/16000).astype(int)
            for first in range(0,len(self.power),256):
                size = min(256,len(self.power)-first)
                start = first*160-640
                source.setpos(max(0,start))
                left = max(0,-start)
                buf = np.zeros((size-1)*160+1280,dtype=np.int16)
                raw = np.frombuffer(source.readframes(len(buf)-left),"<i2")
                buf[left:left+len(raw)] = raw
                frames = np.lib.stride_tricks.sliding_window_view(buf,1280)[::160]
                mag = np.abs(np.fft.rfft(frames*window,n=2048))
                self.power[first:first+size] = np.maximum.reduce([mag[:,bins+k] for k in (-1,0,1)])

    def continuity(self, a, p):
        # Demodulate four adjacent 40 ms frames. A ringing string should
        # keep rotating at its measured detuning through the disputed attack.
        start = round(a*16000)-1280
        if start < 0:
            return None
        with wave.open(str(self.wav), "rb") as source:
            if start+2560 > source.getnframes():
                return None
            source.setpos(start)
            samples = np.frombuffer(source.readframes(2560), "<i2") / 32768.
        phase = -2j*np.pi*440*2**((p-69)/12)*np.arange(2560)/16000
        z = (samples*np.exp(np.arange(1,4)[:,None]*phase)).reshape(3,4,640)
        z = (z*np.hanning(640)).sum(axis=2)/160
        amplitude = np.abs(z)
        steps = np.angle(z[:,1:]*z[:,:-1].conj())
        drift = np.abs(np.angle(np.exp(1j*np.diff(steps,axis=1)))).max(axis=1)
        ratio = amplitude[:,1:]/np.maximum(amplitude[:,:-1],1e-8)
        audible = amplitude.min(axis=1)>.001
        stable = audible & (drift<.24) & (ratio.min(axis=1)>.72) & (ratio.max(axis=1)<1.08)
        return dict(stable=np.flatnonzero(stable).tolist(), drift=drift.round(4).tolist(),
                    continuous=bool(stable[0] and stable.sum()>=2 and np.all(stable[audible])))

    def attack(self, a, p):
        i = round(a/STEP)
        band = self.power[:,p-28]
        if i<10 or i+10>=len(band):
            return None
        pre = band[i-9:i-3].mean(axis=0)
        post = band[i+2:i+9].mean(axis=0)
        # Look for a brief dip and a renewed partial even when a nearby note
        # dominates broadband flux. The three bands are evaluated separately.
        valley = band[i-5:i+1].min(axis=0)
        top = band[i+1:i+7].max(axis=0)
        fresh = (top-valley > np.maximum(.0015,.32*top)) & (top>pre*1.12)
        return dict(before=pre.round(6).tolist(), after=post.round(6).tolist(),
                    trough=valley.round(6).tolist(), peak=top.round(6).tolist(),
                    renewed=np.flatnonzero(fresh).tolist())

    def track_decay(self, wav, notes, duration):
        context = Context(notes, duration)
        rows = [dict(eventId=n["eventId"], pitch=n["pitch"], onset=n["onset"],
                     until=min(context.bound(n), n["offset"]+.48, n["onset"]+6.))
                for n in notes if 28 <= n["pitch"] <= 96]
        try:
            run = subprocess.run([str(Path(__file__).with_name("mt-spectrum.exe"))],
                    input=json.dumps(dict(wav=str(wav), decay=rows)).encode(),
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=180, check=True,
                    creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            result = json.loads(run.stdout)
            if result["version"] != 1 or not isinstance(result["tracks"], dict):
                raise ValueError("Invalid decay response")
            self.tracks = result["tracks"]
            return result
        except (OSError, subprocess.SubprocessError, ValueError, KeyError, TypeError) as exc:
            return dict(fallback=type(exc).__name__)

    def ending(self, note, boundary):
        original = self.envelope_end(note, boundary)
        track = self.tracks.get(note["eventId"])
        if not track or not track["confident"] or (original and original["confident"]):
            return original
        end = round(track["offset"], 5)
        # A later spectral dip can belong to the following phrase. Keep
        # extensions as evidence until independently validated.
        if end >= note["offset"] or end+.075 > boundary or end < note["onset"]+.15:
            return original
        return dict(offset=end, confident=True, bands=track["bands"], method="partial-decay")

    def envelope_end(self, note, boundary):
        p,a,b = note["pitch"],note["onset"],note["offset"]
        start = round(a/STEP)
        stop = min(len(self.power),round(min(boundary,b+.48,a+6.)/STEP))
        band = self.power[start:stop,p-28]
        if len(band)<20:
            return None
        peak = band[2:12].max(axis=0)
        if peak[0]<.012:
            return None
        # Follow the fundamental and audible harmonics independently of total volume.
        used = peak>max(.003,.055*peak[0])
        ratio = band[:,used]/peak[used]
        low = np.max(ratio,axis=1)<.16
        drops = np.flatnonzero(np.convolve(low.astype(int),np.ones(8),"valid")==8)
        if not len(drops) or drops[0]<11:
            return None
        i = int(drops[0])
        after = float(ratio[i:i+12].max())
        before = float(ratio[i-7:i-3,0].max())
        end = round((start+i-1)*STEP,5)
        # A slow fade or competing partial has no uniquely audible endpoint.
        clear = before>.32 and after<.16 and peak[0]>.025 and i>=14
        if end>b:
            clear = clear and bool(np.all(ratio[3:i-3,0]>.12))
        return dict(offset=end, confident=bool(clear), before=round(before,4),
                    after=round(after,4), bands=np.flatnonzero(used).tolist())


class Context:
    def __init__(self, notes, duration):
        self.notes = notes
        self.times = [n["onset"] for n in notes]
        self.duration = duration
        self.pitch = defaultdict(list)
        self.strings = defaultdict(list)
        for n in notes:
            self.pitch[n["pitch"]].append(n["onset"])
            if "string" in n:
                self.strings[n["string"]].append(n["onset"])
        # Retain ringing voices even if their attacks precede the context window.
        self.holds = {}
        active = []
        for n in notes:
            active = [r for r in active if r["offset"]>n["onset"]]
            self.holds[n["eventId"]] = active
            active = active+[n]

    def sounding(self, a, index):
        if not index:
            return []
        last = self.notes[index-1]
        return [n for n in self.holds[last["eventId"]]+[last] if n["offset"]>a]

    def around(self, a, p):
        i,j = bisect_left(self.times,a-1.5),bisect_right(self.times,a+1.5)
        nearby = self.notes[i:j]
        same = [r for r in nearby if r["pitch"]==p and abs(r["onset"]-a)>.05]
        prior = [r for r in nearby if r["onset"]<a-.05]
        later = [r for r in nearby if r["onset"]>a+.05]
        pulse = False
        if prior and later:
            left,right = a-prior[-1]["onset"],later[0]["onset"]-a
            pulse = abs(left-right) <= .15*max(left,right)
        return dict(previous=prior[-1]["eventId"] if prior else None,
                    following=later[0]["eventId"] if later else None,
                    recurringPitch=bool(same), evenSpacing=pulse)

    def bound(self, n):
        limit = self.duration
        for seq in (self.pitch[n["pitch"]],self.strings.get(n.get("string"),[])):
            i = bisect_right(seq,n["onset"])
            if i<len(seq):
                limit = min(limit,seq[i])
        return limit


def _inspect(notes, sources, native, audio, duration, alternatives):
    ctx = Context(notes,duration)
    reviews, proposals = {}, {}
    previous = {}
    for n in notes:
        key,p,a = n["eventId"],n["pitch"],n["onset"]
        if not 28<=p<=96:
            continue
        prev = previous.get(p)
        previous[p] = n
        repeated = prev is not None and .055 <= a-prev["onset"] <= 1.5
        m = audio.attack(a,p)
        tied = [sources[k] for k in n["evidence"]]
        independent = any(r["model"]=="YourMT3" for r in tied)
        times = ctx.pitch[p]
        close = bisect_right(times,a+.18)-bisect_left(times,a-.18)>1
        bound = ctx.bound(n)
        ending = audio.ending(n,bound)
        prior = ctx.holds[key]
        lower = next((r for r in reversed(prior) if p-r["pitch"] in (12,19,24)
                      and r["onset"]<a-.12 and r["offset"]>a+.05),None)
        flags = []
        if not independent or len(tied)<2:
            flags.append("detector-disagreement")
        if close or repeated:
            flags.append("repeat-or-unison")
        if lower:
            flags.append("possible-partial")
        if (ending and abs(ending["offset"]-n["offset"])>.055) or any(
                abs(r["offset"]-n["offset"])>.10 for r in tied):
            flags.append("release")
        if m and not m["renewed"]:
            flags.append("weak-attack")
        if not flags:
            continue
        nearby = ctx.around(a,p)
        item = reviews[key] = dict(flags=flags, context=nearby, attack=m, decay=ending,
                                   boundary=bound, sustained=[r["eventId"] for r in prior],
                                   decision="retain")
        if locked(n) or any(locked(r["raw"]) for r in tied):
            item["decision"]="protected"
            continue
        fft = native.get(key,{})
        if repeated and m:
            same = n.get("string") is not None and prev.get("string")==n["string"]
            signal = audio.continuity(a,p) if same and not m["renewed"] else None
            item["repeat"] = dict(previous=prev["eventId"], sameString=same,
                                  renewed=m["renewed"], continuity=signal)
            # Only discard a redundant detection within an existing hold.
            # A short, separate pluck or unison needs its own attack.
            if (signal and signal["continuous"] and prev["offset"]>=a-.025
                    and a-prev["onset"]>=.12 and not independent and len(tied)==1
                    and not n.get("letRing") and m["after"][0]<=m["before"][0]
                    and not locked(prev) and not prev.get("letRing")
                    and not any(locked(sources[k]["raw"]) for k in prev["evidence"])
                    and prev["eventId"] not in proposals):
                item["decision"]="continuous-repeat"
                proposals[key]=(n,None,item["decision"])
                continue
        if m and fft.get("complete") and not close and not independent and n["velocity"]<76:
            old,new = m["before"],m["after"]
            no_rise = not m["renewed"] and old[0]>.005 and new[0]<=old[0]*.98
            # Another string may have caused the broadband attack. Require a
            # declining pitch and no renewed harmonics before suppressing it.
            falling = fft["before"]>=fft["after"] and fft["continuing"]
            if no_rise and falling and (lower or not nearby["recurringPitch"]):
                item["decision"]="ringing-partial" if lower else "continuing-tone"
                proposals[key] = (n,None,item["decision"])
                continue
        if ending and ending["confident"] and not close and not n.get("letRing"):
            delta = ending["offset"]-n["offset"]
            # Do not use an inferred string on its own to cut a voice short.
            # Require a clean drop and an unambiguous attack in separate bands.
            if (abs(delta)>.075 and m and 0 in m["renewed"] and not lower
                    and len(ending["bands"])>=2 and n.get("string") is not None
                    and not any(r["pitch"]==p for r in prior)
                    and ending["offset"]<=bound and (delta<0 or independent)):
                item["decision"]="damping" if delta<0 else "continued-ring"
                proposals[key]=(n,dict(n,offset=ending["offset"]),item["decision"])

    for r in alternatives:
        a,p,key = r["onset"],r["pitch"],r["id"]
        if not 28<=p<=96 or key in reviews:
            continue
        same = ctx.pitch[p]
        j = bisect_left(same,a)
        if (j and a-same[j-1]<.055) or (j<len(same) and same[j]-a<.055):
            continue
        i = bisect_left(ctx.times,a)
        gap = 0<i<len(notes) and ctx.times[i]-ctx.times[i-1]>=.26
        repeat = j>0 and .055<=a-same[j-1]<=1.5
        if not (gap or repeat or r["decision"]=="weak-singleton"):
            continue
        m = audio.attack(a,p)
        nearby = ctx.around(a,p)
        sustained = ctx.sounding(a,i)
        item = reviews[key] = dict(flags=["gap" if gap else "disputed-attack"],
            context=nearby, attack=m, decision="alternative", onset=a, pitch=p,
            sustained=[n["eventId"] for n in sustained])
        # A missing re-pluck needs a clear new fundamental, a renewed harmonic
        # and a real detector proposal. Context alone never manufactures notes.
        if (repeat and m and r["decision"]=="weak-singleton" and r["model"]=="TabSampler"
                and not locked(r["raw"]) and 0 in m["renewed"] and len(m["renewed"])>=2
                and m["after"][0]>.035 and m["before"][0]<.08*m["after"][0]
                and r["offset"]-a>=.12 and (j==len(same) or same[j]-a>.18)
                and not any(n["pitch"]==p or n.get("string")==r["raw"].get("string")
                            for n in sustained)
                and not any(n.get("string")==r["raw"].get("string")
                            for n in notes[i:bisect_right(ctx.times,a+.05)])):
            raw = r["raw"]
            added = dict(eventId=key,pitch=p,onset=a,offset=min(duration,r["offset"]),
                         string=raw["string"],fret=raw["fret"],reason="TabSampler+passage",
                         velocity=max(1,min(127,round(raw.get("transcriber_confidence",.5)*127))),
                         evidence=[key])
            item["decision"]="renewed-attack"
            proposals[key]=(None,added,item["decision"])
    return reviews, proposals


def _verify(audio, before, after, boundary):
    """Re-read the source envelopes at the proposed edit, using the revised neighbours."""
    n = before or after
    feature = audio.attack(n["onset"],n["pitch"])
    if feature is None:
        return False
    if after is None:
        return not feature["renewed"] and feature["after"][0] <= feature["before"][0]
    if before is None:
        return 0 in feature["renewed"] and len(feature["renewed"])>=2 and after["offset"]<=boundary
    ending = audio.ending(before,boundary)
    return bool(ending and ending["confident"] and ending["offset"]==after["offset"])


def _commit(notes, proposals, seen, audio, duration):
    current = {n["eventId"]:n for n in notes}
    changes,blocked = [],{}
    for key,(before,after,why) in proposals.items():
        if key in seen:
            blocked[key]="conflicting-revision"
        elif before and locked(before):
            blocked[key]="protected"
        elif not after and len(current)==1:
            blocked[key]="empty-take"
        elif after is None:
            del current[key]
        else:
            current[key]=after
    def ordered():
        return sorted(current.values(),key=lambda n:n["onset"])
    revised = Context(ordered(),duration)
    for key,(before,after,why) in proposals.items():
        if key in blocked:
            continue
        if not _verify(audio,before,after,revised.bound(before or after)):
            blocked[key]="failed-recheck"
            if before is None:
                del current[key]
            else:
                current[key]=before
        else:
            changes.append(dict(eventId=key,before=before,after=after,reason=why))
            seen.add(key)
    # Rejoin adjacent fragments atomically. Do not delete a tail if
    # a competing edit, intervening string use or lock prevents its recovery.
    for change in list(changes):
        if change["reason"]!="continuous-repeat":
            continue
        tail=change["before"]
        key=tail["eventId"]
        head=max((n for n in notes if n["pitch"]==tail["pitch"] and n["onset"]<tail["onset"]),
                 key=lambda n:n["onset"],default=None)
        if (not head or head["eventId"] in seen or head.get("string")!=tail["string"]
                or any(n["eventId"]!=head["eventId"] and n.get("string")==tail["string"]
                       and head["onset"]<=n["onset"]<tail["offset"] for n in current.values())):
            current[key]=tail
            seen.remove(key)
            changes.remove(change)
            blocked[key]="repeat-conflict"
        elif head["offset"]<tail["offset"]:
            merged=dict(head,offset=tail["offset"])
            current[head["eventId"]]=merged
            seen.add(head["eventId"])
            changes.append(dict(eventId=head["eventId"],before=head,after=merged,reason="restore-tail"))
    return ordered(),changes,blocked


def restore(evidence, passes=0):
    """Return any recorded checkpoint, including the exact 3.2 input at zero."""
    log = evidence["passageReview"]
    if not 0<=passes<=len(log["passes"]):
        raise ValueError("Unknown review checkpoint")
    notes={n["eventId"]:n for n in evidence["notes"]}
    for step in reversed(log["passes"][passes:]):
        for change in reversed(step["changes"]):
            key=change["eventId"]
            if change["before"] is None:
                notes.pop(key)
            else:
                notes[key]=change["before"]
    order={k:i for i,k in enumerate(log["order"])}
    result=dict(evidence,notes=sorted(notes.values(),key=lambda n:(n["onset"],order.get(n["eventId"],len(order)))))
    if not passes:
        del result["passageReview"]
    else:
        result["passageReview"]=dict(log,passes=log["passes"][:passes],stop="checkpoint")
    return result


def refine(evidence, wav, observe=None):
    if "passageReview" in evidence:
        return evidence
    notes=evidence["notes"]
    duration=evidence["duration"]
    audio=Audio(wav)
    sources={r["id"]:r for r in evidence["candidates"]}
    native=evidence["multiResolutionReview"]["measurements"]
    alternatives=[r for r in sources.values() if r["decision"] in
                  ("weak-singleton","possible-sustain","unconfirmed","possible-duplicate")]
    for r in evidence["acousticReview"]["audioOnlyAlternatives"]:
        alternatives.append(dict(r,id="audio:"+r["measurement"],decision="audio-only"))
    seen=set()
    decay=audio.track_decay(wav,notes,duration)
    log=dict(version=1,decay=decay,limit=LIMIT,order=[n["eventId"] for n in notes],passes=[],stop="limit")
    for index in range(LIMIT):
        reviews,proposals=_inspect(notes,sources,native,audio,duration,alternatives)
        # Empty gaps deserve a check even if all detectors and the first gap scan missed them.
        for left,right in zip(notes,notes[1:]):
            a,b=left["onset"],right["onset"]
            if b-a<.35:
                continue
            first,last=round((a+.08)/STEP),round((b-.08)/STEP)
            band=audio.power[first:last,:,0]
            if len(band)<=6:
                continue
            rise=band[6:]-band[:-6]
            t,k=np.unravel_index(rise.argmax(),rise.shape)
            time=round((first+int(t)+3)*STEP,5)
            pitch=28+int(k)
            reviews["gap:"+left["eventId"]]=dict(flags=["gap"],previous=left["eventId"],
                  following=right["eventId"],onset=time,pitch=pitch,rise=round(float(rise[t,k]),6),
                  attack=audio.attack(time,pitch),decision="alternative" if rise[t,k]>.015 else "quiet")
        notes,changes,blocked=_commit(notes,proposals,seen,audio,duration)
        log["passes"].append(dict(reviews=reviews,changes=changes,blocked=blocked))
        if observe:
            observe(notes)
        if not changes:
            log["stop"]="stable"
            break
    return dict(evidence,notes=notes,passageReview=log)

