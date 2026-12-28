"""Check the real Release helper, protected attacks, and failure behavior without recordings."""
from copy import deepcopy
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import wave

import numpy as np

release = Path(sys.argv[1]).resolve()
sys.path.insert(0, str(release))
from guitar_review import multi_resolution

exe = release/"mt-spectrum.exe"
assert exe.is_file()


def example(times):
    notes, candidates = [], []
    for i,t in enumerate(times):
        key=f"TabSampler:{i}"
        notes.append(dict(onset=t, offset=t+.12, pitch=57, velocity=55, eventId=key,
                          reason="TabSampler", evidence=[key]))
        candidates.append(dict(id=key, onset=t, pitch=57, model="TabSampler",
                               raw=dict(string=2), decision="accepted"))
    return dict(notes=notes, candidates=candidates, duration=2.)


with TemporaryDirectory() as folder:
    wav = Path(folder)/"test Ω.wav"
    def render(repick=False):
        t=np.arange(32000)/16000
        signal=np.sin(2*np.pi*220*t)*.5*(t>=.2)
        if repick:
            signal[t>=.64]=0
            signal+=np.sin(2*np.pi*220*t)*.6*(t>=.8)
        with wave.open(str(wav),"wb") as f:
            f.setparams((1,2,16000,0,"NONE",""))
            f.writeframes((signal*32000).astype("<i2").tobytes())

    render()
    events=example([.2,.8])
    original=deepcopy(events)
    out=multi_resolution(events,wav,exe)
    native=out["multiResolutionReview"]
    assert events==original and out["notes"]==events["notes"][:1]
    assert native["deferred"]==events["notes"][1:]
    assert out["candidates"][1]["priorDecision"]=="accepted"
    assert native["measurements"]["TabSampler:0"]["attack"]
    assert native["measurements"]["TabSampler:1"]["continuing"]
    assert native["comparison"][0]["models"][1]==[.8,57,"TabSampler","TabSampler:1",2]
    for times in ([.8],[.2,.8,.8],[.2,.8,.93],[.2,1.97]):
        data=example(times)
        assert multi_resolution(data,wav,exe)["notes"]==data["notes"]
    for change in ("locked","velocity","independent"):
        data=deepcopy(events)
        if change=="independent":
            data["candidates"][1]["model"]="YourMT3"
        else:
            data["notes"][1][change]=True if change=="locked" else 90
        assert multi_resolution(data,wav,exe)["notes"]==data["notes"]
    render(True)
    out=multi_resolution(events,wav,exe)
    assert out["notes"]==events["notes"]
    assert out["multiResolutionReview"]["measurements"]["TabSampler:1"]["attack"]
    for source,program in [(wav,wav.with_suffix(".exe")),(wav.with_suffix(".missing"),exe)]:
        fallback=multi_resolution(events,source,program)
        assert fallback["multiResolutionReview"]["error"] and fallback["notes"]==events["notes"]
    with wave.open(str(wav),"wb") as f:
        f.setparams((1,2,16000,0,"NONE",""))
        f.writeframes(bytes(20))
    tiny=json.loads(subprocess.check_output([str(exe)],input=json.dumps(dict(wav=str(wav),diagnostics=True)).encode()))
    assert tiny["frames"]==1 and tiny["flux"]==[0] and not tiny["signatures"]
print("Native sustain, re-pick, unison, edge, independent vote, lock, diagnostics and fallback passed")
