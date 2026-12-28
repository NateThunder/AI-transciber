"""Known-stop validation on isolated decaying test tones, separate from the development fixtures."""
from pathlib import Path
import sys
import tempfile
import wave

import numpy as np

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(sys.argv[1]) if len(sys.argv)>1 else root/"src"))
sys.path.insert(1, str(root/"scripts"))
from guitar_evidence import reconcile, refine_performance
from guitar_review_benchmark import compare, summary

rng = np.random.default_rng(7823)
sr = 16000
t = np.arange(2*sr)/sr
results = []
with tempfile.TemporaryDirectory() as folder:
    path = Path(folder)/"tones.wav"
    for i in range(24):
        st = i%6
        tuning = [40,45,50,55,59,64]
        fret = int(rng.integers(0, 10))
        p = tuning[st]+fret
        a = rng.uniform(.18,.32)
        b = a+rng.uniform(.30,.61)
        repeat = b+rng.uniform(.085,.16)
        finish = repeat+rng.uniform(.25,.38)
        ref = [dict(onset=a, offset=b, pitch=p), dict(onset=repeat, offset=finish, pitch=p)]
        samples = rng.normal(0,.0003,len(t))
        for n in ref:
            dt = t-n["onset"]
            env = np.clip(dt/.004,0,1)*np.exp(-1.2*dt)*np.clip((n["offset"]-t)/.012,0,1)
            phase = 2*np.pi*440*2**((p-69)/12)*dt
            samples += rng.uniform(.13,.31)*env*sum(np.sin(k*phase+rng.uniform(-3,3))/k**2 for k in range(1,6))
        with wave.open(str(path),"wb") as f:
            f.setparams((1,2,sr,0,"NONE","not compressed"))
            f.writeframes((samples*32767).astype("<i2").tobytes())
        tabs = [dict(onset=a,offset=b,pitch=p,string=st,fret=fret,transcriber_confidence=.8),
                dict(onset=repeat,offset=finish+.16,pitch=p,string=st,fret=fret,transcriber_confidence=.8)]
        mt = [dict(start=a,end=b,pitch=p,program=24), dict(start=repeat,end=finish+.38,pitch=p,program=24)]
        raw = reconcile(dict(notes=tabs,tuning=dict(open_pitches=tuning)),mt,dict(duration=2.,notes=[]))
        out = refine_performance(raw,path)
        results.append(compare(ref,raw["notes"],out["notes"]))
        assert out["notes"][0]["offset"] <= repeat
        assert out["notes"][-1]["offset"] <= finish+.16
    pooled = summary(results)
    print(pooled)
    assert pooled["after"]["missed"] == 0 and pooled["after"]["possible_merges"] == 0
    assert pooled["after"]["releases"] == 48 and pooled["after"]["median_release_ms"] < 50
    # A deliberate false merge must be detected by the metric.
    merged = [dict(ref[0], offset=finish)]
    assert compare(ref,ref,merged)["after"]["possible_merges"] == 1

