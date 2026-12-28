"""GP5 action -> MT project -> GP5/MIDI. Optional second argument is score_check.exe."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

import guitarpro as gp
import mido

sys.path.insert(0, str(Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1] / "src"))
import exchange


def check_midi(data):
    exchange.write_midi(data, midi)
    times = []
    tick = 0
    for event in mido.MidiFile(midi).tracks[1]:
        tick += event.time
        if event.type in ("note_on", "note_off"):
            times.append((event.note, tick, event.type))
    assert sorted(t for p, t, kind in times if p == 69 and kind == "note_on") == [0, 480, 1440], times
    assert sorted(t for p, t, kind in times if p == 69 and kind == "note_off") == [480, 960, 2400]
    assert [(p, t) for p, t, kind in times if p != 69] == [(40, 0), (40, 960)]


with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    path, midi = folder / "fixture.gp5", folder / "out.mid"
    data = exchange.project("Three A4s")
    data["bars"] = [[4, 4, 0, 0, False, False]] * 2
    track = exchange.part("Guitar")
    data["tracks"].append(track)
    # Make an input file with independent releases, a rest and a bar-line tie.
    for string, fret, start, end in [(0, 5, 0, 480), (5, 0, 0, 960), (4, 5, 480, 960), (2, 2, 1440, 2400)]:
        exchange.add_note(track, track["tuning"][string]+fret, start, end, string=string, voice=1, tie=False)
    exchange.write_gp(exchange.finish(data), path)
    song = gp.parse(path)
    for measure in song.tracks[0].measures:
        for beat in measure.voices[0].beats:
            for note in beat.notes:
                if note.type == gp.NoteType.tie:
                    continue  # no repeated effect on the continuation
                note.effect.letRing = True
                if note.string == 5:
                    note.effect.harmonic = gp.NaturalHarmonic()
                if note.string == 3:
                    note.effect.harmonic = gp.ArtificialHarmonic(gp.PitchClass(9), gp.Octave.ottava)
    gp.write(song, str(path))
    data = exchange.finish(exchange.read(path))
    notes = data["tracks"][0]["notes"]
    assert [n["pitch"] for n in notes if n["string"] != 5] == [69]*4, notes
    for n in notes:
        if n["string"] in (2, 4):
            assert n["locked"] and "Let ring" in n["technique"] and n["harmonic"]
    track = data["tracks"][0]
    track["mute"] = False
    check_midi(data)
    if len(sys.argv) > 2:
        project = folder / "a.mt"
        reopened = folder / "b.mt"
        project.write_text(json.dumps(data))
        subprocess.run([sys.argv[2], project, reopened], check=True)
        data = json.loads(reopened.read_text())
        assert len(data["tracks"][0]["notes"]) == 4 and data["sourceTab"]
        check_midi(data)
    exchange.write_gp(data, path)
    song = gp.parse(path)
    actions = [(n.string, n.value, getattr(n.effect.harmonic, "type", None), n.effect.letRing)
               for m in song.tracks[0].measures for b in m.voices[0].beats for n in b.notes
               if n.type != gp.NoteType.tie]
    assert actions == [(1, 5, None, True), (6, 0, None, True), (5, 5, 1, True), (3, 2, 2, True)], actions
    again = exchange.finish(exchange.read(path))
    again["tracks"][0]["mute"] = False
    check_midi(again)
    print("Three A4s, ringing bass, harmonic ties and MIDI releases passed")

# Old text-only effects use a stopped pitch. A same-pitch re-pick and another
# voice are separate attacks even at the end of a valid chain.
legacy = exchange.part("Legacy")
for tick, voice, tie in [(0, 1, True), (480, 1, False), (480, 2, False), (960, 1, False)]:
    exchange.add_note(legacy, 57, tick, tick+480, string=2, voice=voice, tie=tie,
                      technique="Artificial harmonic|Let ring")
legacy["notes"][0]["offset"] = 12
legacy["notes"][1]["gate"] = -18
assert exchange.midi_attacks(legacy) == [[12, 942, 69, 96], [480, 960, 69, 96], [960, 1440, 69, 96]]
print("Legacy pitch, expressive timing, voice separation and re-pick passed")

# A tied bass string can be absent while another string moves within the voice.
def interrupted_tie(rest=False, other_voice=False, pluck=False):
    song = gp.Song()
    measure = song.tracks[0].measures[0]
    for vi, voice in enumerate(measure.voices):
        if vi and not other_voice:
            break
        for i in range(4):
            b = gp.Beat(voice, start=960+i*960, duration=gp.Duration(value=4), status=gp.BeatStatus.rest)
            voice.beats.append(b)
            if (vi and i != 1) or (not vi and (i == 3 or (i == 1 and rest))):
                continue
            b.status = gp.BeatStatus.normal
            string = 1 if not vi and i == 1 else 6
            kind = gp.NoteType.tie if i == 2 and not pluck else gp.NoteType.normal
            b.notes.append(gp.Note(b, value=0, string=string, type=kind))
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder)/"held.gp5"
        gp.write(song, path, version=(5, 1, 0))
        return exchange.midi_attacks(exchange.read_gp(path)["tracks"][0])


assert [(a,b,p) for a,b,p,_ in interrupted_tie()] == [(0,1440,40),(480,960,64)]
assert len(interrupted_tie(rest=True)) == 2
assert len(interrupted_tie(other_voice=True)) == 4
assert len(interrupted_tie(pluck=True)) == 3
print("Held strings through moving voices, explicit rests, string reuse and re-plucks passed")
