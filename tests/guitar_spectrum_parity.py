"""Check the native helper against the locally saved Astra spectra (SciPy environment)."""
import argparse
import ast
import json
from pathlib import Path
import subprocess
from time import perf_counter

import numpy as np
from scipy.signal import find_peaks


def run(executable, astra):
    # Extract the original inspection parameters without executing user scripts.
    tree = ast.parse((astra / "review.py").read_text(encoding="utf-8-sig"))
    function = next(node for node in tree.body if isinstance(node, ast.FunctionDef) and node.name == "inspect")
    regions = next(node for node in tree.body if isinstance(node, ast.For))
    pitches = ast.literal_eval(function.args.defaults[-1])
    step = ast.literal_eval(regions.body[0].value.args[2])
    times = [t for x,y in ast.literal_eval(regions.iter) for t in np.arange(x,y,step)]
    with np.load(astra / "spectra.npz") as data:
        t, flux, s, freq = (data[k] for k in ("t","flux","s","f"))
    probes = np.linspace(0,len(t)-1,33,dtype=int).tolist()
    request = dict(diagnostics=True, times=times, pitches=pitches, probes=probes,
                   wav=str((astra.parent/"analysis"/"guitar-input.wav").resolve()))
    start = perf_counter()
    output = subprocess.check_output([str(executable.resolve())],input=json.dumps(request).encode())
    sec = perf_counter()-start
    r = json.loads(output)
    assert r["frames"]==len(t) and len(r["probes"])==len(probes)
    assert [i for i,_ in r["probes"]] == probes
    err = np.abs(flux-r["flux"])
    np.testing.assert_allclose(r["flux"],flux,atol=.005,rtol=1e-5)
    diff = np.abs(s[probes]-np.array([v for i,v in r["probes"]]))
    np.testing.assert_allclose(diff,0,atol=.01)
    expected = find_peaks(flux,distance=7,prominence=45,height=80)[0]
    assert [p for group in r["comparison"] for p in group["peaks"]] == [[int(i),bool(flux[i]>230)] for i in expected]
    attacks = find_peaks(flux,distance=6,prominence=40,height=85)[0]
    assert [i for i,_ in r["signatures"]]==list(attacks)
    checked=0
    for i,native in r["signatures"]:
        if i<10 or i+9>=len(t):
            continue
        v=s[i+3:i+10].mean(axis=0)
        u=s[i-10:i-3].mean(axis=0)
        ids=find_peaks(v,distance=4)[0]
        ranked=[]
        for k in sorted(ids,key=lambda j:v[j]-.7*u[j],reverse=True):
            if k<27 or v[k]<max(100,v.max()*.035):
                continue
            p=69+12*np.log2((k+(v[k-1]-v[k+1])*.5/(v[k-1]-2*v[k]+v[k+1]))*11025/4096/440)
            if p<=90:
                ranked.append([round(p),round(v[k]/100),bool(u[k]>.62*v[k])])
        assert native==ranked[:7], (i,native,ranked[:7])
        checked+=1
    assert len(r["inspections"])==len(times)
    for time,(requested,i,observed) in zip(times,r["inspections"]):
        assert time==requested and i==np.searchsorted(t,time)
        ids=find_peaks(s[i],distance=3,height=60)[0]
        ids=ids[ids>25]
        mid=np.round(69+12*np.log2(freq[ids]/440)).astype(int)
        assert observed==[[p,round(v/50)] for p,v in zip(mid,s[i,ids]) if p in pitches and v>85]
    print(json.dumps(dict(frames=len(t),max_flux_error=float(err.max()),max_bin_error=float(diff.max()),
                          bins=diff.size,comparison_peaks=len(expected),examined=checked,
                          inspected=len(times),native_seconds=sec),indent=2))


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable",type=Path)
    parser.add_argument("astra",type=Path)
    run(**vars(parser.parse_args()))
