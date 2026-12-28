"""Deterministic tone bursts for the phase 3 attack, octave, gap and release rules."""
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import wave

import numpy as np

sys.path.insert(0, str(Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]/"src"))
from guitar_evidence import reconcile, refine_performance


def render(path, spans):
    t = np.arange(32000)/16000.
    signal = np.zeros_like(t)
    for p, a, b, level, harmonics in spans:
        phase = 2*np.pi*440*2**((p-69)/12)*(t-a)
        signal += level*((t>=a)&(t<b))*sum(h*np.sin(phase*i) for i,h in enumerate(harmonics,1))
    with wave.open(str(path), "wb") as f:
        f.setparams((1, 2, 16000, 0, "NONE", "not compressed"))
        f.writeframes((signal*31000).astype("<i2").tobytes())


def take(tabs, mt=()):
    tuning = [40,45,50,55,59,64]
    tab = dict(tuning=dict(open_pitches=tuning, n_frets=24),
               notes=[dict(pitch=p,onset=a,offset=b,string=s,fret=p-tuning[s],transcriber_confidence=.55)
                      for p,a,b,s in tabs])
    band = [dict(pitch=p,start=a,end=b,velocity=80,program=24) for p,a,b in mt]
    return reconcile(tab,band,dict(duration=2.,notes=[]))


def check(wav, data, spans):
    snapshot = json.dumps(data)
    render(wav, spans)
    out = refine_performance(data, wav)
    assert snapshot == json.dumps(data)
    json.dumps(out,allow_nan=False)
    assert out == refine_performance(data,wav,cache=out["acousticReview"])
    return out


with TemporaryDirectory() as folder:
    wav = Path(folder)/"test.wav"
    bass = (45,.2,1.6,.32,[1,.20,.13])
    high = (57,.2,1.15,.26,[1,.20,.15])
    late = (57,.7,1.15,.26,[1,.20,.15])
    data = take([(45,.2,1.6,1),(57,.7,1.15,2)])
    out = check(wav,data,[bass])
    assert len(out["notes"]) == 1
    old = out["acousticReview"]
    assert old["decisions"][1]["assessment"] == "ringing-overtone" and len(old["deferred"]) == 1
    out = check(wav,data,[bass,late])
    assert len(out["notes"]) == 2 and out["acousticReview"]["decisions"][1]["assessment"] == "delayed-attack"
    assert out == refine_performance(data,wav,cache=old)  # stale audio must invalidate the cache
    dyad = take([(45,.2,1.6,1),(57,.2,1.15,2)])
    out = check(wav,dyad,[bass,high])
    assert len(out["notes"]) == 2 and out["acousticReview"]["decisions"][1]["assessment"] == "possible-octave-dyad"
    out = check(wav,dyad,[bass])
    assert len(out["notes"]) == 2 and out["acousticReview"]["decisions"][1]["assessment"] == "ambiguous-octave"
    out = check(wav,take([(45,.2,1.6,1),(57,.7,1.15,2)],[(57,.7,1.15)]),[bass])
    assert len(out["notes"]) == 2
    print("Overtone, octave dyad, delayed pluck, ambiguity, source identity and cache passed")

    anchors = [(45,.1,.38,1),(55,1.4,1.7,3)]
    gap = take(anchors,[(64,.75,1.1)])
    pluck = [(64,.75,1.1,.24,[1,.2,.1])]
    out = check(wav,gap,pluck)
    assert [n["pitch"] for n in out["notes"]] == [45,64,55]
    assert out["acousticReview"]["recovered"] == ["YourMT3:0"]
    out = check(wav,gap,[])
    assert len(out["notes"]) == 2
    assert any(r["assessment"]=="gap-alternative" for r in out["acousticReview"]["decisions"])
    out = check(wav,take(anchors),pluck)
    assert len(out["notes"]) == 2 and any(abs(r["onset"]-.75)<.05 for r in out["acousticReview"]["audioOnlyAlternatives"])
    out = check(wav,take([(57,.2,1.6,2)],[(57,.2,1.3)]),[high])
    dispute, = out["performanceReview"]["releases"]
    assert abs(dispute["selected"]-1.15)<.055 and dispute["status"] == "shorten"
    assert dispute["original"] == 1.6 and dispute["alternative"] == 1.3 and dispute["envelope"]
    print("Confirmed and uncertain gaps, detector dropout, cached decay and alternative releases passed")

