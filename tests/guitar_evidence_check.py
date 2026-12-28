"""Synthetic reconciliation fixtures. No local model installation required."""
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1] / "src"))
import exchange
from guitar_evidence import reconcile

tuning = dict(open_pitches=[40, 45, 50, 55, 59, 64], n_frets=22, capo=0)


def tab(start, end, string=1):
    return dict(onset=start, offset=end, pitch=52, string=string, fret=52-tuning["open_pitches"][string],
                transcriber_confidence=.7, alternatives=[dict(string=0, fret=12, posterior=.3)])


def mt(start, end, program=24):
    return dict(start=start, end=end, pitch=52, velocity=100, program=program, drum=False)


def bp(start, end):
    return dict(onset=start, offset=end, pitch=52, velocity=63, bends=[1])


def merge(ts, band, basic):
    result = reconcile(dict(notes=ts, tuning=tuning), band, dict(notes=basic, duration=41))
    assert [r["raw"] for r in result["candidates"]] == ts + band + basic
    ids = [key for n in result["notes"] for key in n["evidence"]]
    assert len(ids) == len(set(ids))
    return result


# Time zero includes silence. A model-window boundary has no new origin.
times = [.17, 19.99, 20.05, 40.84]
res = merge([tab(t, t+.05) for t in times], [mt(t, t+.05) for t in times],
            [bp(t, t+.05) for t in times])
assert [n["onset"] for n in res["notes"]] == times
assert all(len(n["evidence"]) == 3 for n in res["notes"])
# Equal-pitch unison on two strings, with independent releases.
unison = merge([tab(1, 2), tab(1, 1.5, 0)], [mt(1, 2)], [bp(1, 2)])
assert [(n["string"], n["offset"]) for n in unison["notes"]] == [(1, 2), (0, 1.5)]
# Multiple program labels and a split sustain cannot produce a new pluck.
res = merge([tab(1, 2)], [mt(1, 2), mt(1.03, 1.5, 48)], [bp(1, 2), bp(1.04, 1.4)])
assert len(res["notes"]) == 1 and any(n["decision"] == "possible-sustain" for n in res["candidates"])
assert sum(n["decision"] == "possible-duplicate" for n in res["candidates"]) == 1
# But a genuine re-pick has a distinct release in YourMT3.
res = merge([tab(1, 2)], [mt(1, 1.05), mt(1.06, 1.5)], [bp(1, 1.05), bp(1.06, 1.5)])
assert [n["onset"] for n in res["notes"]] == [1, 1.06]
# A gap is filled with two sources, not repeated program labels or percussion.
res = merge([tab(1, 2)], [mt(4, 5), mt(4, 5, 48), mt(6, 7), dict(mt(8, 9), drum=True)],
            [bp(6, 7), bp(8, 9), bp(42, 43)])
assert [n["onset"] for n in res["notes"]] == [1, 6]
assert res["notes"][1]["velocity"] == 63
with tempfile.TemporaryDirectory() as folder:
    job = Path(folder)
    (job/"guitar-evidence.v1.json").write_text(json.dumps(res))
    (job/"tabsampler.json").write_text(json.dumps(dict(notes=[tab(1, 2)], tuning=tuning)))
    score = exchange.finish(exchange.read(job))
    track, = score["tracks"]
    assert track["tuning"] == exchange.STANDARD and track["name"] == "Combined solo guitar"
    assert [(n["tick"], n["string"]) for n in track["notes"]] == [(960, -1), (5760, -1)]
    assert exchange.read(job/"tabsampler.json")["tracks"][0]["notes"][0]["string"] == 4
print("Three-model evidence, duplicate, re-pick, unison, gap, source clock and import checks passed")

# The pilot is a separate projection, with every deferred event recoverable.
import wave
from guitar_evidence import calibrated_result, write_calibrated

with tempfile.TemporaryDirectory() as folder:
    job = Path(folder)
    wav = job / "band-input.wav"
    with wave.open(str(wav), "wb") as f:
        f.setparams((1, 2, 16000, 0, "NONE", "not compressed"))
        f.writeframes(bytes(32000))
    data = merge([tab(0, .25), tab(.999, 1)], [mt(0, .25)], [])
    data["duration"] = 1
    data["notes"][1]["velocity"] = 12
    snapshot = json.dumps(data)
    primary = job / "guitar-evidence.v1.json"
    primary.write_text(snapshot)
    events = []
    class Reporter:
        @staticmethod
        def event(text, progress):
            events.append(text)

    write_calibrated(Reporter, job, data)
    other = job / "guitar-calibrated.v1.json"
    view = json.loads(other.read_text())
    assert primary.read_text() == json.dumps(data) == snapshot
    assert view["notes"][0]["eventId"] == data["notes"][0]["eventId"]
    assert view["calibration"]["deferred"][0]["eventId"] == data["notes"][1]["eventId"]
    assert view["notes"][0]["attackScore"] >= .14 > view["calibration"]["deferred"][0]["attackScore"]
    assert len(exchange.read(job)["tracks"][0]["notes"]) == 2
    track, = exchange.read(other)["tracks"]
    assert track["name"] == "Calibrated solo guitar (pilot)" and len(track["notes"]) == 1
    assert track["notes"][0]["string"] == -1
    for n in data["notes"]:
        assert calibrated_result(dict(data, notes=[n]), wav) is None
    # A missing file, a mismatched clock and stale results must never replace the primary.
    write_calibrated(Reporter, job, dict(data, duration=23))
    assert "unavailable" in events[-1] and not other.exists()
    wav.unlink()
    write_calibrated(Reporter, job, data)
    assert "unavailable" in events[-1] and not other.exists() and primary.read_text() == snapshot
print("Pilot scoring, edge padding, import, fallback and unchanged primary checks passed")

# Verify audio-driven release decisions separately from candidate reconciliation.
import numpy as np
from guitar_evidence import refine_performance

with tempfile.TemporaryDirectory() as folder:
    wav = Path(folder) / "band-input.wav"
    t = np.arange(16000) / 16000

    def render(*spans):
        active = np.zeros(len(t), dtype=bool)
        for start, stop in spans:
            active |= (t >= start) & (t < stop)
        samples = (active * 8000 * np.sin(2*np.pi*440*2**((52-69)/12)*t)).astype("<i2")
        with wave.open(str(wav), "wb") as f:
            f.setparams((1, 2, 16000, 0, "NONE", "not compressed"))
            f.writeframes(samples.tobytes())

    def check_audio(tabs, band):
        raw = merge(tabs, band, [])
        raw["duration"] = 1
        original = json.dumps(raw)
        result = refine_performance(raw, wav)
        assert json.dumps(raw) == original
        return result["notes"]

    render((.2, .8))
    pair = [tab(.1, .2), tab(.2, .8)]
    assert len(check_audio(pair, [mt(.2, .8)])) == 1
    assert len(check_audio([tab(.1, .2, 0), pair[1]], [])) == 2
    assert len(check_audio(pair, [mt(.1, .2), mt(.2, .8)])) == 2
    render((.1, .18), (.2, .8))
    assert len(check_audio(pair, [mt(.2, .8)])) == 2
    assert check_audio([tab(.2, .4)], [mt(.2, .78)])[0]["offset"] > .7
    assert check_audio([tab(.2, .4), tab(.6, .8)], [mt(.2, .78)])[0]["offset"] <= .6
    render((.2, .45))
    assert .44 <= check_audio([tab(.2, .9)], [mt(.2, .45)])[0]["offset"] <= .50
print("Weak precursor, fast attack, unison, held string, extension and decay checks passed")

# A weak TabSampler-only event needs active neighbours in both other streams.
weak = dict(tab(1.4, 1.6), transcriber_confidence=.45)
def isolated_case(tabs, band, basic):
    return merge([tab(1, 1.1), *tabs], band, basic)

result = isolated_case([weak], [mt(1, 1.1)], [bp(1, 1.1)])
assert len(result["notes"]) == 1 and result["deferredSingletons"][0]["onset"] == 1.4
assert result["candidates"][1]["decision"] == "weak-singleton"
assert not isolated_case([weak], [], [bp(1, 1.1)])["deferredSingletons"]
assert not isolated_case([weak], [mt(1, 1.1)], [])["deferredSingletons"]
for other in [tab(1.4, 1.7, 0), tab(1.49, 1.6)]:
    assert not isolated_case([weak, other], [mt(1, 1.1)], [bp(1, 1.1)])["deferredSingletons"]
assert not isolated_case([dict(weak, transcriber_confidence=.6)], [mt(1, 1.1)], [bp(1, 1.1)])["deferredSingletons"]
print("Weak isolated candidate, preserved gap, boundary, unison and repeat checks passed")
