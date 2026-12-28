"""Compare GP5 attack counts with MT imports and optional Release save/reopen checks."""
import argparse
from collections import Counter
import json
from pathlib import Path
import subprocess
import sys
import tempfile

import guitarpro as gp


def audit(folder, release=None):
    sys.path.insert(0, str(release or Path(__file__).resolve().parents[1] / "src"))
    import exchange
    totals = Counter()
    with tempfile.TemporaryDirectory() as tmp:
        project = Path(tmp)/"input.mt"
        output = Path(tmp)/"reopened.mt"
        for path in sorted(folder.glob("*.gp5")):
            data = exchange.finish(exchange.read_gp(path))
            if release:
                project.write_text(json.dumps(data))
                subprocess.run([release/"score_check.exe", project, output], check=True)
                reopened = json.loads(output.read_text())
            song = gp.parse(path)
            issues = 0
            for index, track in enumerate(song.tracks):
                src = [(beat, vi, note) for m in track.measures for vi, v in enumerate(m.voices, 1)
                       for beat in v.beats for note in beat.notes]
                expected = Counter(((b.start-960)//2, v, n.string-1) for b,v,n in src if n.type != gp.NoteType.tie)
                totals["positions"] += len(src)
                totals["ties"] += len(src)-expected.total()
                totals["attacks"] += expected.total()
                events = exchange.midi_attacks(data["tracks"][index])
                issues += abs(len(events)-expected.total())
                if release:
                    current = reopened["tracks"][index]
                    actual = Counter((n["tick"], n["voice"], n["string"]) for n in current["notes"])
                    if actual != expected or sorted(exchange.midi_attacks(current)) != sorted(events):
                        issues += 1
            totals["files"] += 1
            if issues:
                print(path.name, "mismatches", issues)
                totals["failed_files"] += 1
    if not totals["files"]:
        raise ValueError("No GP5 files found")
    print(dict(totals))
    return totals["failed_files"]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--release", type=Path)
    args = parser.parse_args()
    sys.exit(bool(audit(args.folder, args.release)))
