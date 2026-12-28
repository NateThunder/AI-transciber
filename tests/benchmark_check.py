"""Synthetic attacks with exact boundary cases. No recordings required."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from transcription_benchmark import assess, match


def note(start, pitch=40, end=None):
    return dict(pitch=pitch, onset=start, offset=end if end is not None else start+.02, string=0, fret=pitch-40)


assert match([note(0)], [note(.050)]) == {0: 0}
assert not match([note(0)], [note(.051)])
assert len(match([note(0), note(.06)], [note(.04), note(.08)])) == 2
assert len(match([note(0)], [note(0), note(.01)])) == 1
assert not match([note(0)], [note(0, 52)])
result = assess([note(0), note(.5)], [note(0), note(.5, 52), note(.8)], 0, 60, 4)
assert result["matched"] == 1 and result["possible_octave_errors"] == 1
assert result["attack_corrections_per_minute"] == 2 and result["observed_corrections_per_minute"] == 4
assert result["f1"] == .4 and result["median_release_ms"] == 0
result = assess([], [note(.1, end=1.1), note(1), note(2)], 1, 2)
assert result["predicted"] == result["invalid_fingerings"] == 1
assert result["recall"] is None and result["median_onset_ms"] is None
print("Benchmark matching, windows, string conflicts and correction counts passed")

candidate = note(.5)
del candidate["string"], candidate["fret"]
mixed = assess([note(.5)], [candidate], 0, 1)
assert mixed["matched"] == mixed["unassigned"] == 1 and mixed["invalid_fingerings"] == 0

from guitar_suite import evaluate, validate, pool
import tempfile
from hashlib import sha256

assert len(match([note(0)], [note(.08)], tolerance=.1)) == 1
assert not match([note(0)], [note(.08)])
metrics, found = evaluate([dict(onset=1., pitch=40)], [note(1.04), note(1.11)], 0, 2)
assert metrics["matches_25ms"] == 0 and metrics["matches_100ms"] == 1
assert metrics["same_pitch_pairs_80ms"] == 1 and found == [0]
assert metrics["median_release_ms"] is None and metrics["median_onset_ms"] == 40
assert pool([dict(streams={"combined": dict(metrics=metrics)})]*2, "combined")["extras"] == 2

with tempfile.TemporaryDirectory() as root:
    def fixture(name, split):
        entry = dict(name=name, family="siblings", split=split, inputs={})
        for kind in ("reference", "wav"):
            path = Path(root)/(name + kind)
            path.write_text(name + kind)
            entry["inputs"][kind] = dict(file=str(path), sha256=sha256(path.read_bytes()).hexdigest())
        return entry

    def rejected(cases):
        try:
            validate(cases)
        except ValueError:
            return
        raise AssertionError("Benchmark accepted invalid manifest")

    a, b = fixture("a", "test"), fixture("b", "test")
    validate([a, b])
    rejected([a, dict(b, split="development")])
    rejected([a, dict(b, inputs=a["inputs"])])
    Path(a["inputs"]["wav"]["file"]).write_text("changed")
    rejected([a])
    rejected([])
print("Tolerance, missing releases, pooling, input identity and family isolation passed")
