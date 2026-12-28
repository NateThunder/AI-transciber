"""Compare the two TAB routes on a local job without modifying its files."""
from pathlib import Path
import json
import shutil
import sys
import tempfile
from types import SimpleNamespace
from unittest.mock import patch

release, original = (Path(arg).resolve() for arg in sys.argv[1:])
sys.path.insert(0, str(release))
import exchange
import guitar_evidence as ge


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def prepare(source, job, args):
    for file in ("tabsampler.json", "band-notes.json", "band-input.wav"):
        shutil.copyfile(original/file, job/file)
    shutil.copytree(original/"transcription"/"notation", job/"transcription"/"notation")


def replay(folder, mode):
    backend = SimpleNamespace(safe_name=lambda value:mode, event=lambda *a, **kw:None,
                              prepare_notation=prepare)
    args = SimpleNamespace(source=original/"band-input.wav", outputs=[mode], seconds=None,
                           destination=folder, tab_quality="balanced")
    with patch.object(ge, "basic_pitch", return_value=read(original/"basic-pitch.json")):
        exchange.run_transcription(backend, args, [], None)
    job, = folder.glob(mode+"_*")
    evidence = job/"guitar-evidence.v1.json"
    result = read(evidence)
    assert result["passageReview"]["stop"] == "stable"
    assert read(job/"request.json")["outputs"] == [mode]
    assert result.get("voiceToGuitar", False) == (mode=="voice")
    title = "Voice to guitar" if mode=="voice" else "Combined solo guitar"
    for source in [job,evidence]+([job/"request.json"] if mode=="voice" else []):
        track, = exchange.read_v1(source)["tracks"]
        assert track["name"] == title and track["guitar"]
        assert len(track["notes"]) == len(result["notes"])
    return result["notes"]


with tempfile.TemporaryDirectory() as folder:
    solo = replay(Path(folder),"combined")
    voice = replay(Path(folder),"voice")
    assert solo == voice and voice
    print(f"Both modes retained {len(voice)} identical notes including "
          f"{sum(n['onset']<8 for n in voice)} in the first eight seconds. Result titles and imports passed.")
