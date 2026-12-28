"""Phase 3.3–3.6 exact timing, interference, context, and reversible review checks."""
import json
from pathlib import Path
import sys
import tempfile
import wave
from unittest.mock import patch

import numpy as np

sys.path.insert(0,str(Path(sys.argv[1]).resolve()))
import guitar_passages as gp
from guitar_evidence import reconcile, refine_performance

tuning=[40,45,50,55,59,64]


def render(path, tones, duration=3., seed=0):
    rng=np.random.default_rng(seed)
    t=np.arange(round(16000*duration))/16000
    signal=rng.normal(0,.00008,len(t))
    for pitch,start,end,level,partials in tones:
        dt=t-start
        phase=2*np.pi*440*2**((pitch-69)/12)*dt
        env=np.clip(dt/.003,0,1)*np.exp(-.68*np.maximum(0,dt))*np.clip((end-t)/.008,0,1)
        signal+=level*env*sum(h*np.sin((i+1)*phase+rng.uniform(-3,3)) for i,h in enumerate(partials))
    with wave.open(str(path),"wb") as f:
        f.setparams((1,2,16000,0,"NONE",""))
        f.writeframes((np.clip(signal,-1,1)*32767).astype("<i2").tobytes())


def perform(path, rows, duration=3., protected=(), basic=False, ring=()):
    tab,band=[],[]
    for i,(p,a,b,s,confidence,mt) in enumerate(rows):
        tab.append(dict(pitch=p,onset=a,offset=b,string=s,fret=p-tuning[s],
                        transcriber_confidence=confidence,locked=i in protected,letRing=i in ring))
        if mt:
            band.append(dict(pitch=p,start=a,end=b,velocity=80,program=24))
    raw=reconcile(dict(notes=tab,tuning=dict(open_pitches=tuning)),band,dict(notes=[dict(onset=r["start"],offset=r["end"],pitch=r["pitch"]) for r in band if basic],duration=duration))
    old=json.dumps(raw)
    passes=[]
    result=refine_performance(raw,path,observe=passes.append)
    assert json.dumps(raw)==old
    restored=gp.restore(json.loads(json.dumps(result,allow_nan=False)))
    assert restored["notes"]==passes[0] and restored["candidates"]==result["candidates"]
    assert gp.refine(restored,path)==result
    assert result["passageReview"]["stop"]=="stable"
    for i,notes in enumerate(passes):
        assert gp.restore(result,i)["notes"]==notes
    return result,passes


with tempfile.TemporaryDirectory() as tmp:
    path=Path(tmp)/"repeat.wav"
    h=[1,.23,.10]
    # A partial of a sustained bass coincides with an unrelated fresh attack.
    bass=(45,.2,2.4,.28,[1,.30,.15,.08])
    other=(68,.82,1.24,.18,h)
    rows=[(45,.2,2.4,1,.9,True),(64,.82,1.2,4,.5,False),(68,.82,1.24,5,.9,True)]
    render(path,[bass,other])
    out,states=perform(path,rows)
    assert len(states[0])==3 and [n["pitch"] for n in out["notes"]]==[45,68]
    assert out["passageReview"]["passes"][0]["changes"][0]["reason"]=="ringing-partial"
    assert len(states)==3
    first=states[0][1]
    _,changes,blocked=gp._commit(out["notes"],{first["eventId"]:(None,first,"reverse")},
                                   {first["eventId"]},gp.Audio(path),3.)
    assert not changes and blocked[first["eventId"]]=="conflicting-revision"
    locked,_=perform(path,rows,protected=[1])
    assert len(locked["notes"])==3 and locked["notes"][1]["locked"]
    render(path,[bass,other,(64,.82,1.2,.047,h)])
    out,_=perform(path,rows)
    assert len(out["notes"])==3
    # Distinguish a quiet re-pick from unison and a simultaneous octave.
    for delay in (0,.070,.085,.15,.24):
        start=.3+delay
        render(path,[(57,.3,.89,.12,h),(57,start,.96,.032,h),(69,.3,.9,.10,h)])
        out,_=perform(path,[(57,.3,.89,2,.83,True),(57,start,.96,3,.7,True),(69,.3,.9,5,.83,True)])
        assert len(out["notes"])==3
    # A deferred, weak TabSampler re-pluck has a new fundamental and harmonics.
    render(path,[(57,.2,.49,.12,h),(57,.8,1.14,.10,h),(67,1.3,1.65,.10,h)])
    rows=[(57,.2,.49,2,.9,True),(57,.8,1.14,2,.48,False),(67,1.3,1.65,5,.9,True)]
    out,states=perform(path,rows,basic=True)
    assert len(states[0])==2 and len(out["notes"])==3
    assert out["notes"][1]["reason"]=="TabSampler+passage"
    # The same repeated phrase on silence is insufficient.
    render(path,[])
    silent,states=perform(path,rows,basic=True)
    assert states[0]==silent["notes"]
    assert any("gap" in r["flags"] for r in silent["passageReview"]["passes"][0]["reviews"].values())
    print("Overtone, delayed pluck, fast and quiet repeats, dyad, unison, lock, conflict and rollback passed")

    # Repeating a passage across the 20 s window and the 256-frame FFT blocks
    # must not move attacks or change the sustain decision.
    for shift in (1.74,19.18):
        render(path,[(p,a+shift,b+shift,v,hs) for p,a,b,v,hs in [bass,other]],23.)
        shifted=[(45,.2+shift,2.4+shift,1,.9,True),(64,.82+shift,1.2+shift,4,.5,False),
                 (68,.82+shift,1.24+shift,5,.9,True),(52,22.1,22.4,2,.9,True)]
        out,states=perform(path,shifted,23.)
        assert [n["pitch"] for n in out["notes"]]==[45,68,52]
        assert states[0][-1]==out["notes"][-1]
        item=out["passageReview"]["passes"][0]["reviews"]["TabSampler:1"]
        assert item["sustained"]==["TabSampler:0"] and item["context"]["previous"]=="TabSampler:0"
    print("Passage boundaries, held context, unrelated notes and silence passed")

    # Deterministic overlapping voices, with independent known damping times.
    errors=[[],[]]
    rng=np.random.default_rng(4281)
    for trial in range(12):
        pitches=[43,57,66] if trial%2 else [45,55,68]
        start=[.2,.35,.55]
        end=[1.86,1.3,1.03]+rng.uniform(-.05,.05,3)
        tones=[(p,a,b,.17,h) for p,a,b in zip(pitches,start,end)]
        rows=[(p,a,float(b+error),s,.91,True) for p,a,b,s,error in
              zip(pitches,start,end,[0,2,5],[.20,-.19,.22])]
        render(path,tones,seed=trial+17)
        out,states=perform(path,rows)
        for i,notes in enumerate([states[0],out["notes"]]):
            assert len(notes)==3
            errors[i].extend(abs(n["offset"]-b)*1000 for n,b in zip(notes,end))
    stats=np.percentile(errors,[50,95],axis=1).T
    print("Known stops",len(errors[0]),"median/p95 ms",stats.round(2).tolist())
    assert np.all(stats[1]<stats[0]) and stats[1][0]<25
    # Respect earlier string reuse even if a coincident harmonic continues.
    render(path,[(57,.2,1.6,.18,h),(60,.85,1.6,.15,h)])
    out,states=perform(path,[(57,.2,.65,2,.89,True),(60,.85,1.6,2,.9,True)])
    assert out["notes"][0]["offset"]<=.85
    # A sounding harmonic has its own envelope. An explicit let-ring is preserved.
    render(path,[(76,.2,.87,.12,h)])
    harmonic=[(76,.2,1.28,5,.9,True)]
    out,_=perform(path,harmonic)
    assert abs(out["notes"][0]["offset"]-.87)<.02
    out,_=perform(path,harmonic,ring=[0])
    assert out["notes"][0]["letRing"] and out["notes"][0]["offset"]==1.28
    print("String reuse, harmonic pitch, let-ring and independent overlapping releases passed")

    # A higher octave keeps the bass second partial loud after damping.
    render(path,[(45,.2,.95,.18,[1,.35,.25,.2,.16]),(57,.53,1.89,.15,h)])
    rows=[(45,.2,1.42,1,.9,True),(57,.53,1.89,3,.9,True)]
    out,states=perform(path,rows)
    tracker=out["passageReview"]["decay"]["tracks"]["TabSampler:0"]
    with patch.object(gp.Audio, "track_decay", return_value={}):
        previous,_=perform(path,rows)
    print("Masked bass stop at 950 ms, old/new",previous["notes"][0]["offset"],out["notes"][0]["offset"])
    assert abs(out["notes"][0]["offset"]-.95)<abs(previous["notes"][0]["offset"]-.95)
    assert out["passageReview"]["passes"][0]["reviews"]["TabSampler:0"]["decay"]["method"]=="partial-decay"
    assert abs(out["notes"][0]["offset"]-.95)<.035
    assert tracker["confident"] and 1 not in tracker["bands"]
    assert len(tracker["model"])>=3 and tracker["states"][-1][1]=="release"
    assert abs(out["notes"][1]["offset"]-1.89)<.035
    for settings in ({"protected":[0]}, {"ring":[0]}):
        kept,original=perform(path,rows,**settings)
        assert kept["notes"][0]["offset"]==original[0][0]["offset"]

    # A predicted later drop alone must never extend a note.
    audio=gp.Audio(path)
    short=dict(out["notes"][0],offset=.70)
    audio.tracks={short["eventId"]:tracker}
    assert audio.ending(short,1.8)==audio.envelope_end(short,1.8)
    with patch("subprocess.run",side_effect=FileNotFoundError):
        assert "fallback" in gp.Audio(path).track_decay(path,notes=[],duration=3.)

    # A redundant same-string proposal inside an uninterrupted hold.
    rows=[(57,.2,1.52,2,.93,True),(57,.72,1.15,2,.78,False)]
    render(path,[(57,.2,1.52,.16,h)])
    out,states=perform(path,rows)
    assert out["passageReview"]["passes"][0]["reviews"]["TabSampler:1"]["repeat"]["continuity"]["continuous"]
    assert len(states[0])==2 and out["notes"]==states[0][:1]
    assert out["passageReview"]["passes"][0]["changes"][0]["reason"]=="continuous-repeat"
    for kwargs in (dict(protected=[1]),dict(ring=[1])):
        kept,_=perform(path,rows,**kwargs)
        assert len(kept["notes"])==2
    other=[rows[0],(57,.72,1.15,3,.78,False)]
    assert len(perform(path,other)[0]["notes"])==2
    render(path,[(57,.2,1.52,.16,h),(57,.72,1.15,.045,h)])
    assert len(perform(path,rows)[0]["notes"])==2

    split=[(57,.2,.72,2,.93,True),(57,.72,1.52,2,.78,False)]
    render(path,[(57,.2,1.52,.16,h)])
    merged,states=perform(path,split)
    assert len(states[0])==2 and len(merged["notes"])==1
    assert merged["notes"][0]["offset"]==1.52
    assert len(perform(path,split,protected=[0])[0]["notes"])==2
    print("Continuous holds, split tails, quiet repeats, unisons and protected notes passed")

    # Carry the recovered sustain across a bar in both output formats.
    import exchange
    import mido
    score=exchange.project("Continuous hold")
    score["bars"]=[[4,4,0,0,False,False]]*2
    part=exchange.part("Guitar")
    part["mute"]=False
    score["tracks"].append(part)
    for n in merged["notes"]:
        exchange.add_note(part,n["pitch"],480,2400,
                          string=2,voice=1,tie=False)
    data=exchange.finish(score)
    midi,tab=Path(tmp)/"hold.mid",Path(tmp)/"hold.gp5"
    exchange.write_midi(data,midi)
    exchange.write_gp(data,tab)
    assert sum(e.type=="note_on" and e.velocity>0 for e in mido.MidiFile(midi).tracks[1])==1
    assert len(exchange.midi_attacks(exchange.read_gp(tab)["tracks"][0]))==1
    print("One accepted attack through MIDI and GP5 TAB passed")
