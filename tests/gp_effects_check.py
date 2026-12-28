"""Run with Python and PyGuitarPro. Optionally pass the deployed script folder."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1] / "src"))
import exchange

with tempfile.TemporaryDirectory() as folder:
    path = Path(folder) / "effects.gp5"
    score = exchange.project("Effects")
    track = exchange.part("Guitar")
    score["tracks"].append(track)
    expected = [{"Artificial harmonic", "Let ring", "Vibrato"}, {"Natural harmonic", "Accent"}]
    for index, effects in enumerate(expected):
        exchange.add_note(track, 76, index * 480, (index + 1) * 480,
                          string=0, voice=1, tie=False, technique="|".join(sorted(effects)))
    exchange.write_gp(exchange.finish(score), path)
    notes = exchange.read(path)["tracks"][0]["notes"]
    assert [set(n["technique"].split("|")) for n in notes] == expected
    assert all(n["locked"] and n["string"] == 0 for n in notes)
    assert [n["pitch"] for n in notes] == [88, 76]
    print("GP5 combined effects passed")

    import guitarpro
    song = guitarpro.parse(str(path))
    beats = song.tracks[0].measures[0].voices[0].beats
    beats[0].text = "C#7(b13)"
    beats[1].text = "A Theme"
    guitarpro.write(song, str(path))
    assert exchange.read(path)["chords"] == [[0, "C#7(b13)"]]
    print("GP5 beat text chord import passed")
