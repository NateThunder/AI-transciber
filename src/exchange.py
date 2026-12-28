"""File exchange for the Qt editor. All internal positions use 480 ticks per quarter."""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from collections import defaultdict, deque
from bisect import bisect_right
from fractions import Fraction
from pathlib import Path
from xml.etree import ElementTree as ET

PPQ = 480
STANDARD = [64, 59, 55, 50, 45, 40]


def project(title, tempo=120):
    return dict(mt=1, title=title, bpm=tempo, tracks=[], bars=[], chords=[])


def part(name, program=24, guitar=True, drums=False):
    return dict(name=name, program=program, guitar=guitar, drums=drums,
                notes=[], controls=[], tuning=STANDARD.copy(), capo=0)


def export_tuning(track):
    # Fold the partial capo into the affected strings for single-capo formats.
    extra = max(0, track.get("partialCapo", 0) - track["capo"])
    mask = track.get("partialMask", 0)
    return [p + (extra if mask & (1 << i) else 0) for i, p in enumerate(track["tuning"])]


def add_note(track, pitch, start, end, velocity=96, grid=1, **extra):
    tick = max(0, round(start / grid) * grid)
    duration = max(1, end - start)
    length = max(grid, round(duration / grid) * grid)
    track["notes"].append(dict(pitch=int(pitch), tick=tick, length=length, offset=start-tick,
                               gate=duration-length, velocity=max(1, min(127, int(velocity))), **extra))


def finish(data):
    number = 0
    for track in data["tracks"]:
        track["notes"].sort(key=lambda n: n["tick"])
        for note in track["notes"]:
            number += 1
            note["id"] = number
    if not number:
        raise ValueError("No playable notes found in this file.")
    if not data["bars"]:
        data["bars"].append([4, 4, 0, 0, False, False])
    return data


def beat_clock(data, notation, tempo=None):
    beat_file = notation / "song_beats.txt"
    if not beat_file.is_file():
        return None
    rows = [line.split() for line in beat_file.read_text(encoding="utf8").splitlines() if line.strip()]
    downbeats = [(float(row[0]), int(row[2]), int(row[3])) for row in rows
                 if len(row) >= 4 and row[1] == "1"]
    if len(downbeats) < 2:
        return None
    measures = []
    for (start, beats, unit), (end, _, _) in zip(downbeats, downbeats[1:]):
        if end <= start or unit not in (1, 2, 4, 8, 16, 32) or not 1 <= beats <= 32:
            return None
        measures.append(dict(start=start, end=end, score_start=0, score_end=beats/unit))
    if tempo:
        data["bpm"] = round(tempo)
        data["bars"] = [[b, u, 0, 0, False, False] for _, b, u in downbeats[:-1]]
        return lambda seconds: round(seconds * data["bpm"] * 8)
    position = v1_clock(data, measures)
    for bar, (_, beats, unit) in zip(data["bars"], downbeats):
        bar[:2] = beats, unit
    data["bpm"] = data["bars"][0][2] or data["bpm"]
    return position


def read_midi(path):
    import mido
    midi = mido.MidiFile(path)
    data = project(path.stem)
    position = None
    if path.name == "song_melody.mid":
        job = path.parent.parent.parent
        request = load_json(job/"request.json") if (job/"request.json").is_file() else {}
        position = beat_clock(data, path.parent, request.get("tempo"))
        audio = Path(request.get("source") or "")
        if audio.is_file():
            data["audio"] = str(audio)
    meters, tempos = {0: (4, 4)}, {}
    last = 0
    # mido merges tracks and integrates tempo changes when iterated in seconds.
    streams = [midi] if position else midi.tracks
    for source in streams:
        active = defaultdict(deque)
        parts = {}
        clock = 0
        for msg in source:
            clock += msg.time
            tick = position(clock) if position else round(clock * PPQ / midi.ticks_per_beat)
            last = max(last, tick)
            if msg.type == "time_signature":
                meters[tick] = (msg.numerator, msg.denominator)
            if msg.type == "set_tempo":
                tempos[tick] = round(mido.tempo2bpm(msg.tempo))
            if msg.is_meta or not hasattr(msg, "channel"):
                continue
            channel = msg.channel
            if channel not in parts:
                parts[channel] = part(getattr(source, "name", "") or f"Channel {channel+1}", 0 if channel == 9 else 24,
                                      channel != 9, channel == 9)
            track = parts[channel]
            if msg.type == "program_change":
                track.update(program=msg.program, guitar=channel != 9 and 24 <= msg.program < 32)
            elif msg.type == "note_on" and msg.velocity:
                active[channel, msg.note].append((tick, msg.velocity))
            elif msg.type in ("note_off", "note_on") and active[channel, msg.note]:
                start, velocity = active[channel, msg.note].popleft()
                add_note(track, msg.note, start, tick, velocity)
            elif msg.type == "control_change":
                track["controls"].append([tick, msg.control, msg.value])
            elif msg.type == "pitchwheel":
                track["controls"].append([tick, -1, msg.pitch])
        for (channel, pitch), pending in active.items():
            for start, velocity in pending:
                add_note(parts[channel], pitch, start, max(start + 1, tick), velocity)
        data["tracks"].extend(t for t in parts.values() if t["notes"] or t["controls"])
    if position:
        return data
    data["bpm"] = tempos.pop(0, 120)
    if len(data["tracks"]) == 1 and not data["tracks"][0]["drums"]:
        data["tracks"][0]["guitar"] = True
    clock = 0
    meter = (4, 4)
    for_start = sorted(meters.items(), reverse=True)
    changes = sorted(tempos.items(), reverse=True)
    while clock < last:
        while for_start and for_start[-1][0] <= clock:
            meter = for_start.pop()[1]
        tempo = 0
        while changes and changes[-1][0] <= clock:
            tempo = changes.pop()[1]
        beats, unit = meter
        if not (1 <= beats <= 32 and unit in (1, 2, 4, 8, 16, 32)):
            raise ValueError("Unsupported MIDI meter.")
        data["bars"].append([beats, unit, tempo, 0, False, False])
        clock += PPQ * 4 * beats // unit
    return data


def measures(data):
    clock = 0
    for bar in data["bars"]:
        end = clock + PPQ * 4 * bar[0] // bar[1]
        yield clock, end, bar
        clock = end


# Node fret -> semitones above the open string, not above the node.
NATURAL = {3: 31, 4: 28, 5: 24, 7: 19, 9: 28, 12: 12, 16: 28, 19: 19, 24: 24}


def tab_fret(n, tuning, capo):
    action = n.get("harmonic")
    if action:
        return action["touchFret"] if action["kind"] == "natural" else action["baseFret"]
    return n["pitch"] - tuning[n["string"]] - capo


def sounding_pitch(n, track):
    # Text-only MT projects store the stopped/node pitch. Match Track::playbackPitch.
    if n.get("harmonic") or "harmonic" not in n.get("technique", "").lower():
        return n["pitch"]
    s = n.get("string", -1)
    if s >= 0 and "Natural harmonic" in n["technique"]:
        base = export_tuning(track)[s] + track["capo"]
        node = n["pitch"] - base
        if node in NATURAL:
            return min(127, base + NATURAL[node])
    return min(127, n["pitch"] + 12)


def midi_attacks(track):
    attacks, pending = [], {}
    for n in sorted(track["notes"], key=lambda n: n["tick"]):
        start = n["tick"] + n["offset"]
        end = start + n["length"] + n["gate"]
        pitch = sounding_pitch(n, track)
        key = (n.get("voice", 1), n.get("string", -1), pitch)
        head = pending.pop((key, n["tick"]), None)
        if head is None:
            head = [start, end, pitch, n["velocity"]]
            attacks.append(head)
        else:
            head[1] = max(head[0]+1, end)
        if n.get("tie"):
            pending[key, n["tick"] + n["length"]] = head
    return attacks


def write_midi(data, path):
    import mido
    midi = mido.MidiFile(ticks_per_beat=PPQ)
    meta = midi.add_track()
    previous = 0
    for tick, _, bar in measures(data):
        meta.append(mido.MetaMessage("time_signature", numerator=bar[0], denominator=bar[1], time=tick-previous))
        previous = tick
        if bar[2] or not tick:
            meta.append(mido.MetaMessage("set_tempo", tempo=mido.bpm2tempo(bar[2] or data["bpm"])))
    melodic = 0
    for track in data["tracks"]:
        if track["mute"]:
            continue
        channel = 9
        if not track["drums"]:
            channel = melodic % 15
            channel += int(channel >= 9)
            melodic += 1
        dest = midi.add_track(track["name"].encode("latin1", "replace").decode("latin1"))
        dest.append(mido.Message("program_change", channel=channel, program=track["program"]))
        events = []
        for start, end, pitch, velocity in midi_attacks(track):
            events.append((start, 2, mido.Message("note_on", channel=channel, note=pitch, velocity=velocity)))
            events.append((end, 0, mido.Message("note_off", channel=channel, note=pitch)))
        for tick, number, value in track["controls"]:
            msg = (mido.Message("pitchwheel", channel=channel, pitch=value) if number < 0 else
                   mido.Message("control_change", channel=channel, control=number, value=value))
            events.append((tick, 1, msg))
        previous = 0
        for tick, _, message in sorted(events, key=lambda e: e[:2]):
            dest.append(message.copy(time=tick-previous))
            previous = tick
    midi.save(path)


_GP_ROOT = r"[A-G][#b♯♭]?"
_GP_CHORD = (_GP_ROOT + r"(?:maj|min|dim|aug|sus|add|alt|m|M|ø|°|Δ|\+|-)?"
             r"(?:[0-9]|sus|add|alt|[#b♯♭][0-9]|\((?:maj|[#b♯♭])?[0-9]+\))*"
             rf"(?:/{_GP_ROOT})?")
_GP_LABEL = re.compile(rf"{_GP_CHORD}(?:\s+[-–]\s+{_GP_CHORD})*")


def read_gp(path):
    import guitarpro
    song = guitarpro.parse(path)
    data = project(song.title or path.stem, song.tempo)
    symbols = {}
    unresolved = 0
    for header in song.measureHeaders:
        meter = header.timeSignature
        data["bars"].append([meter.numerator, meter.denominator.value, 0,
                             min(2, header.repeatAlternative), header.isRepeatOpen, header.repeatClose > 0])
    for src in song.tracks:
        guitar = 1 <= len(src.strings) <= 7 and not src.isPercussionTrack
        t = part(src.name, max(0, src.channel.instrument), guitar, src.isPercussionTrack)
        if guitar:
            t.update(tuning=[s.value for s in src.strings], capo=src.offset, high=min(36, max(24, src.fretCount)))
        data["tracks"].append(t)
        prior = {}
        # GP5 can omit a held string on intervening beats of a moving voice.
        # Never bridge across a rest or another voice taking that string.
        uses = defaultdict(list)
        if guitar:
            for measure in src.measures:
                for stream in measure.voices:
                    for beat in stream.beats:
                        for note in beat.notes:
                            uses[note.string-1].append((beat.start-960)//2)
            for starts in uses.values():
                starts.sort()
        last_rest = defaultdict(lambda: -1)
        frets = {}
        for m in src.measures:
            for voice, stream in enumerate(m.voices, 1):
                for beat in stream.beats:
                    start = max(0, (beat.start-960)//2)
                    if beat.status.name == "rest":
                        last_rest[voice] = start
                    if beat.effect.chord and beat.effect.chord.name:
                        symbols[start] = beat.effect.chord.name
                    elif beat.text and _GP_LABEL.fullmatch(beat.text.strip()):
                        # Beat text is a fallback across all tracks and voices.
                        symbols.setdefault(start, beat.text.strip())
                    for note in beat.notes:
                        s = note.string-1
                        pitch = note.value if t["drums"] else src.strings[s].value + note.value + src.offset
                        prev = prior.get((voice, s)) if note.type.name == "tie" else None
                        if prev and prev["tick"] + prev["length"] != start:
                            starts = uses[s]
                            left = bisect_right(starts, prev["tick"])
                            if (guitar and prev["tick"] + prev["length"] < start
                                    and last_rest[voice] < prev["tick"] and frets[voice, s] == note.value
                                    and "Dead note" not in prev["technique"]
                                    and left < len(starts) and starts[left] == start):
                                prev["length"] = start - prev["tick"]
                            else:
                                prev = None
                        if prev:
                            pitch = prev["pitch"]
                            prev["tie"] = True
                        effects = note.effect
                        beat_fx = beat.effect
                        harmonic = {1: "Natural harmonic", 2: "Artificial harmonic",
                                    3: "Tapped harmonic", 4: "Pinch harmonic",
                                    5: "Semi harmonic"}.get(getattr(effects.harmonic, "type", None))
                        slap = {"tapping": "Tapping", "slapping": "Slap",
                                "popping": "Pop"}.get(beat_fx.slapEffect.name)
                        names = [(harmonic, harmonic), (effects.hammer, "Hammer-on"),
                                 (effects.vibrato or beat_fx.vibrato, "Vibrato"),
                                 (effects.slides, "Slide"), (effects.bend, "Bend"),
                                 (effects.palmMute, "Palm mute"), (effects.letRing, "Let ring"),
                                 (effects.ghostNote, "Ghost note"), (note.type.name == "dead", "Dead note"),
                                 (effects.staccato, "Staccato"), (effects.accentuatedNote, "Accent"),
                                 (effects.heavyAccentuatedNote, "Heavy accent"), (effects.trill, "Trill"),
                                 (effects.grace, "Grace note"), (effects.tremoloPicking, "Tremolo picking"),
                                 (beat_fx.fadeIn, "Fade in"), (beat_fx.tremoloBar, "Tremolo bar"), (slap, slap)]
                        technique = "|".join(name for present, name in names if present)
                        action = None
                        if prev:
                            action = prev.get("harmonic")
                            technique = prev["technique"]
                        elif guitar and harmonic:
                            fx = effects.harmonic
                            if fx.type == 1 and note.value in NATURAL:
                                action = dict(kind="natural", baseFret=0, touchFret=note.value)
                                pitch += NATURAL[note.value] - note.value
                            elif (fx.type == 2 and fx.octave == guitarpro.Octave.ottava
                                  and fx.pitch is not None and fx.pitch.value % 12 == pitch % 12):
                                action = dict(kind="artificialOctave", baseFret=note.value, touchFret=note.value+12)
                                pitch += 12
                            elif fx.type in (1, 3, 4, 5):
                                # Preserve legacy effect and TAB when GP gives no exact sounding pitch.
                                unresolved += 1
                            else:
                                raise ValueError(f"Unsupported {harmonic} at tick {start}, string {s+1}, "
                                                 f"fret {note.value}. Cannot infer sounding pitch.")
                        add_note(t, pitch, start, start+beat.duration.time//2, note.velocity,
                                 string=s if guitar else -1, locked=bool(prev["locked"] if prev else guitar and harmonic), tie=False,
                                 voice=voice, technique=technique)
                        if action:
                            t["notes"][-1]["harmonic"] = action
                        prior[voice, s] = t["notes"][-1]
                        frets[voice, s] = note.value
    data["chords"] = [[tick, symbols[tick]] for tick in sorted(symbols)]
    if unresolved:
        print(f"GP warning: {unresolved} harmonic(s) have no supported exact pitch. "
              "Their original fret and technique are retained with estimated octave playback.", file=sys.stderr)
    return data


def write_gp(data, path):
    import guitarpro
    import guitarpro.models as g
    song = g.Song(title=data["title"], tempo=data["bpm"], measureHeaders=[], tracks=[])
    bars = list(measures(data))
    for i, (start, end, bar) in enumerate(bars, 1):
        header = g.MeasureHeader(number=i, start=960+2*start, isRepeatOpen=bar[4],
                                 repeatClose=2 if bar[5] else -1, repeatAlternative=bar[3])
        header.timeSignature.numerator = bar[0]
        header.timeSignature.denominator.value = bar[1]
        song.measureHeaders.append(header)
    for index, track in enumerate(data["tracks"]):
        if not track["guitar"] or any(n["string"] < 0 for n in track["notes"]):
            raise ValueError("GP export requires guitar tracks with a playable string for every note.")
        if len(track["tuning"]) > 7:
            raise ValueError("GP3-5 supports up to seven strings. Export MusicXML instead.")
        tuning = export_tuning(track)
        target = g.Track(song, number=index+1, name=track["name"][:40], offset=track["capo"], measures=[],
                         strings=[g.GuitarString(i+1, pitch) for i, pitch in enumerate(tuning)])
        target.channel.instrument = track["program"]
        target.channel.channel = index*2
        target.channel.effectChannel = index*2+1
        song.tracks.append(target)
        max_voice = max((n["voice"] for n in track["notes"]), default=1)
        if max_voice > (2 if path.suffix == ".gp5" else 1):
            raise ValueError("This GP version cannot represent all voices. Export MusicXML instead.")
        for header, (start, end, _) in zip(song.measureHeaders, bars):
            measure = g.Measure(target, header)
            target.measures.append(measure)
            for voice in range(max_voice):
                stream = measure.voices[voice]
                notes = [n for n in track["notes"] if n["voice"] == voice+1 and
                         n["tick"] < end and n["tick"]+n["length"] > start]
                edges = {start, end}
                for n in notes:
                    edges.update([max(start, n["tick"]), min(end, n["tick"]+n["length"])])
                edges = sorted(edges)
                for a, b in zip(edges, edges[1:]):
                    sounding = [n for n in notes if n["tick"] <= a < n["tick"]+n["length"]]
                    while a < b:
                        for ticks in (1920, 1440, 960, 720, 640, 480, 360, 320, 240, 180, 160, 120, 90, 80, 60, 40, 30, 20):
                            if ticks <= b-a and (ticks == b-a or b-a-ticks >= 20):
                                break
                        else:
                            raise ValueError("Quantise the notes to a supported GP rhythm before exporting.")
                        beat = g.Beat(stream, start=960+a*2, duration=g.Duration.fromTime(ticks*2),
                                      status=g.BeatStatus.normal if sounding else g.BeatStatus.rest)
                        stream.beats.append(beat)
                        for n in sounding:
                            s = n["string"]
                            fret = tab_fret(n, tuning, track["capo"])
                            tied = n["tick"] < a or any(prev.get("tie") and prev["voice"] == n["voice"] and prev["string"] == s and
                                prev["tick"]+prev["length"] == a and prev["pitch"] == n["pitch"] for prev in track["notes"])
                            note = g.Note(beat, value=fret, velocity=n["velocity"], string=s+1,
                                          type=g.NoteType.tie if tied else g.NoteType.normal)
                            fx = set(n.get("technique", "").split("|"))
                            note.effect.hammer = bool(fx & {"Hammer-on", "Pull-off"})
                            note.effect.vibrato = "Vibrato" in fx
                            note.effect.palmMute = "Palm mute" in fx
                            note.effect.letRing = "Let ring" in fx
                            note.effect.ghostNote = "Ghost note" in fx
                            note.effect.staccato = "Staccato" in fx
                            note.effect.accentuatedNote = "Accent" in fx
                            note.effect.heavyAccentuatedNote = "Heavy accent" in fx
                            if "Dead note" in fx and not tied:
                                note.type = g.NoteType.dead
                            if "Slide" in fx:
                                note.effect.slides = [g.SlideType.shiftSlideTo]
                            if "Artificial harmonic" in fx:
                                note.effect.harmonic = g.ArtificialHarmonic(g.PitchClass(n["pitch"] % 12), g.Octave.ottava)
                            elif fx & {"Natural harmonic", "Harmonic"}:
                                note.effect.harmonic = g.NaturalHarmonic()
                            elif "Tapped harmonic" in fx:
                                note.effect.harmonic = g.TappedHarmonic(fret + 12)
                            elif "Pinch harmonic" in fx:
                                note.effect.harmonic = g.PinchHarmonic()
                            elif "Semi harmonic" in fx:
                                note.effect.harmonic = g.SemiHarmonic()
                            beat.notes.append(note)
                        a += ticks
    guitarpro.write(song, str(path))


def read_xml(path):
    if path.suffix.lower() == ".mxl":
        with zipfile.ZipFile(path) as archive:
            manifest = ET.fromstring(archive.read("META-INF/container.xml"))
            name = manifest.find(".//{*}rootfile").attrib["full-path"]
            root = ET.fromstring(archive.read(name))
    else:
        root = ET.parse(path).getroot()
    for el in root.iter():
        el.tag = el.tag.split("}")[-1]
    data = project(root.findtext("work/work-title") or path.stem)
    for index, src in enumerate(root.findall("part")):
        spec = root.find(f"./part-list/score-part[@id='{src.get('id')}']")
        name = spec.findtext("part-name") or f"Track {index+1}"
        program = int(spec.findtext("midi-instrument/midi-program", "1"))-1
        guitar = "guitar" in name.lower() or 24 <= program < 32 or src.find(".//technical/string") is not None
        t = part(name, program, guitar)
        data["tracks"].append(t)
        details = src.find(".//staff-details[staff-tuning]")
        if details is not None:
            strings = sorted(details.findall("staff-tuning"), key=lambda item: int(item.get("line")), reverse=True)
            t["guitar"] = True
            t["tuning"] = [(int(item.findtext("tuning-octave")) + 1) * 12
                           + "C D EF G A B".index(item.findtext("tuning-step"))
                           + int(float(item.findtext("tuning-alter", "0"))) for item in strings]
            t["capo"] = int(details.findtext("capo", "0"))
        clock = last = transpose = 0
        beats, unit, divisions = 4, 4, 1
        for m in src.findall("measure"):
            divisions = int(m.findtext("attributes/divisions", str(divisions)))
            beats = int(m.findtext("attributes/time/beats", str(beats)))
            unit = int(m.findtext("attributes/time/beat-type", str(unit)))
            trans = m.find("attributes/transpose")
            if trans is not None:
                transpose = int(trans.findtext("chromatic", "0")) + 12*int(trans.findtext("octave-change", "0"))
            tempo = m.find(".//sound[@tempo]")
            if index == 0:
                bpm = round(float(tempo.get("tempo"))) if tempo is not None else 0
                if bpm and not clock:
                    data["bpm"] = bpm
                data["bars"].append([beats, unit, bpm, 0, m.find(".//repeat[@direction='forward']") is not None,
                                     m.find(".//repeat[@direction='backward']") is not None])
            pos = clock
            for child in m:
                duration = round(int(child.findtext("duration", "0"))*PPQ/divisions)
                if child.tag == "backup":
                    pos -= duration
                elif child.tag == "forward":
                    pos += duration
                elif child.tag == "harmony" and not index:
                    def harmony_pitch(element):
                        step = child.findtext(f"{element}/{element}-step", "")
                        alter = int(float(child.findtext(f"{element}/{element}-alter", "0")))
                        return step + ("#" * alter if alter > 0 else "b" * -alter)
                    root = harmony_pitch("root")
                    if root:
                        bass = harmony_pitch("bass")
                        kind = child.findtext("kind", "")
                        symbol = root + kind + ("/" + bass if bass else "")
                        offset = round(int(child.findtext("offset", "0")) * PPQ / divisions)
                        data["chords"].append([max(0, pos + offset), symbol])
                elif child.tag == "direction" and not index:
                    words = child.findtext("direction-type/words")
                    if words:
                        data["chords"].append([pos+int(child.findtext("offset", "0")), words])
                elif child.tag == "note" and duration:
                    if child.find("chord") is None:
                        last = pos
                        pos += duration
                    p = child.find("pitch")
                    if p is None:
                        continue
                    pitch = (int(p.findtext("octave"))+1)*12 + "C D EF G A B".index(p.findtext("step"))
                    pitch += int(float(p.findtext("alter", "0"))) + transpose
                    s = int(child.findtext(".//technical/string", "0"))-1
                    fret = int(child.findtext(".//technical/fret", "-1"))
                    if not 0 <= s < len(t["tuning"]) or not 0 <= pitch-t["tuning"][s]-t["capo"] <= 36:
                        s = -1
                    if s >= 0 and fret >= 0 and pitch-t["tuning"][s]-t["capo"] != fret:
                        s = -1
                    if s >= 0:
                        t["high"] = max(t.get("high", 24), pitch-t["tuning"][s]-t["capo"])
                    add_note(t, pitch, last, last+duration, string=s,
                             voice=max(1, min(4, int(child.findtext("voice", "1")))),
                             tie=child.find("tie[@type='start']") is not None)
            clock += beats*4*PPQ//unit
    return data


def write_xml(data, path):
    def tag(parent, key, value=None, **attrs):
        node = ET.SubElement(parent, key, attrs)
        if value is not None:
            node.text = str(value)
        return node
    root = ET.Element("score-partwise", version="4.0")
    tag(tag(root, "work"), "work-title", data["title"])
    listing = tag(root, "part-list")
    for idx, t in enumerate(data["tracks"], 1):
        spec = tag(listing, "score-part", id=f"P{idx}")
        tag(spec, "part-name", t["name"])
        tag(tag(spec, "score-instrument", id=f"P{idx}-I1"), "instrument-name", t["name"])
        tag(tag(spec, "midi-instrument", id=f"P{idx}-I1"), "midi-program", t["program"]+1)
        part_node = tag(root, "part", id=f"P{idx}")
        for i, (start, end, bar) in enumerate(measures(data), 1):
            measure = tag(part_node, "measure", number=str(i))
            attrs = tag(measure, "attributes")
            tag(attrs, "divisions", PPQ)
            time = tag(attrs, "time")
            tag(time, "beats", bar[0])
            tag(time, "beat-type", bar[1])
            if i == 1:
                clef = tag(attrs, "clef")
                tag(clef, "sign", "G")
                tag(clef, "line", 2)
                if t["guitar"]:
                    tag(clef, "clef-octave-change", -1)
                    tuning = export_tuning(t)
                    details = tag(attrs, "staff-details")
                    for line, value in enumerate(reversed(tuning), 1):
                        item = tag(details, "staff-tuning", line=str(line))
                        tag(item, "tuning-step", "CCDDEFFGGAAB"[value % 12])
                        if value % 12 in (1, 3, 6, 8, 10):
                            tag(item, "tuning-alter", 1)
                        tag(item, "tuning-octave", value // 12 - 1)
                    tag(details, "capo", t["capo"])
                    tag(tag(attrs, "transpose"), "chromatic", -12)
            if bar[4]:
                tag(tag(measure, "barline", location="left"), "repeat", direction="forward")
            if bar[2] or i == 1:
                tag(measure, "sound", tempo=str(bar[2] or data["bpm"]))
            if idx == 1:
                for tick, symbol in data["chords"]:
                    if start <= tick < end:
                        direction = tag(measure, "direction", placement="above")
                        tag(tag(direction, "direction-type"), "words", symbol)
                        tag(direction, "offset", tick-start)
            cursor = start
            previous = None
            for n in sorted(t["notes"], key=lambda n: (n["voice"], n["tick"], n["pitch"])):
                a, b = max(n["tick"], start), min(n["tick"]+n["length"], end)
                if a >= b:
                    continue
                chord = previous == (a, b, n["voice"])
                if not chord and a != cursor:
                    tag(tag(measure, "backup" if a < cursor else "forward"), "duration", abs(a-cursor))
                note = tag(measure, "note")
                if chord:
                    tag(note, "chord")
                pitch = tag(note, "pitch")
                midi = n["pitch"] + (12 if t["guitar"] else 0)
                degree = midi % 12
                flat = t.get("flats", False)
                tag(pitch, "step", ("CDDEEFGGAABB" if flat else "CCDDEFFGGAAB")[degree])
                if degree in (1, 3, 6, 8, 10):
                    tag(pitch, "alter", -1 if flat else 1)
                tag(pitch, "octave", midi//12-1)
                tag(note, "duration", b-a)
                if a > n["tick"]:
                    tag(note, "tie", type="stop")
                if b < n["tick"]+n["length"] or n["tie"]:
                    tag(note, "tie", type="start")
                tag(note, "voice", n["voice"])
                count = n.get("tuplet", 0)
                if count:
                    normal = 2 if count == 3 else 4 if count <= 7 else 8
                    for power, name in enumerate(("whole", "half", "quarter", "eighth", "16th", "32nd", "64th")):
                        if abs((PPQ * 4 >> power) * normal / count - (b - a)) <= 1:
                            tag(note, "type", name)
                            ratio = tag(note, "time-modification")
                            tag(ratio, "actual-notes", count)
                            tag(ratio, "normal-notes", normal)
                            break
                if n["string"] >= 0:
                    technical = tag(tag(note, "notations"), "technical")
                    tag(technical, "string", n["string"]+1)
                    tag(technical, "fret", tab_fret(n, tuning, t["capo"]))
                cursor, previous = b, (a, b, n["voice"])
            if cursor < end:
                rest = tag(measure, "note")
                tag(rest, "rest")
                tag(rest, "duration", end-cursor)
            if bar[5]:
                tag(tag(measure, "barline", location="right"), "repeat", direction="backward")
    content = ET.tostring(root, encoding="utf-8", xml_declaration=True)
    if path.suffix == ".mxl":
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr("META-INF/container.xml", '<container><rootfiles><rootfile full-path="score.musicxml" media-type="application/vnd.recordare.musicxml+xml"/></rootfiles></container>')
            z.writestr("score.musicxml", content)
    else:
        path.write_bytes(content)


def muse(source, target):
    exe = shutil.which("MuseScore4") or Path(os.environ.get("ProgramFiles", "C:/Program Files"))/"MuseScore 4/bin/MuseScore4.exe"
    env = {key: value for key, value in os.environ.items() if not key.startswith("QT_")}
    result = subprocess.run([exe, "-o", target, source], capture_output=True, timeout=180, env=env)
    if not target.exists() or not target.stat().st_size:
        raise ValueError(result.stderr.decode(errors="replace")[-700:] or "MuseScore could not convert this file.")


def load_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def v1_clock(data, measures):
    """Fit each notated bar to V1's audio downbeats, including partial pickups."""
    starts, ticks, rates = [], [], []
    elapsed = tick = 0
    for i, m in enumerate(measures):
        span = m["score_end"]-m["score_start"]-m.get("leading_rest", 0)-m.get("trailing_rest", 0)
        whole = Fraction(span).limit_denominator(32)
        if whole <= 0 or whole.denominator not in (1, 2, 4, 8, 16, 32):
            whole = Fraction(1)
        beats, unit = whole.numerator, whole.denominator
        if unit < 4:
            beats, unit = beats * (4//unit), 4
        length = beats*4*PPQ//unit
        end = measures[i+1]["start"] if i+1 < len(measures) else m["end"]
        # Feed rounding error into the next bar so long songs stay aligned.
        bpm = min(999, max(1, round(length / (8 * max(.01, end-elapsed)))))
        starts.append(elapsed)
        ticks.append(tick)
        rates.append(bpm*8)
        if not i:
            data["bpm"] = bpm
        data["bars"].append([beats, unit, bpm if i else 0, 0, False, False])
        elapsed += length / rates[-1]
        tick += length

    def position(seconds):
        if not starts:
            return round(seconds*data["bpm"]*8)
        index = max(0, bisect_right(starts, seconds)-1)
        return round(ticks[index]+(seconds-starts[index])*rates[index])
    return position


def read_v1(path):
    """Accept a V1 job, a saved manifest or one of the original prediction files."""
    folder = path if path.is_dir() else path.parent
    job = folder.parent if folder.name == "transcription" else folder
    request = load_json(job/"request.json") if (job/"request.json").is_file() else {}
    solo = None
    transcription = job/"transcription"
    if not transcription.is_dir():
        transcription = folder
    if path.is_dir() or path.name in ("report.json", "result.json", "request.json", "events.json"):
        melody = transcription/"notation/song_melody.mid"
        choices = [folder/"tabsampler.json", folder/"band-notes.json", melody, transcription/"playback.json"]
        if path.name not in ("result.json", "events.json") and folder == job:
            choices = [job/"tabsampler.json", job/"band-notes.json", melody, job/"Guitar_score.gp5",
                       job/"Guitar_Bass_Tab.gp5", transcription/"playback.json"]
            outputs = request.get("outputs") or []
            if "tab" in outputs and not {"band", "guitar"}.intersection(outputs):
                choices.insert(0, job/"Guitar_Bass_Tab.gp5")
                if request.get("tab_input") in ("solo-guitar", "solo-bass") and (job/"band-notes.json").is_file():
                    solo = request["tab_input"]
                    choices.insert(0, job/"band-notes.json")
        if folder == job and (path.name != "request.json" or "voice" in (request.get("outputs") or [])):
            choices.insert(0, job/"guitar-evidence.v1.json")
        path = next((p for p in choices if p.is_file()), None)
        if path == melody:
            return read_midi(path)
        if path is None:
            raise ValueError("No V1 playback, guitar score or prediction file in this result folder.")
    report = load_json(job/"report.json") if (job/"report.json").is_file() else {}
    bpm = round(float(report.get("tempo") or request.get("tempo") or 120))
    data = project(job.name, bpm)
    if path.suffix.lower() == ".gp5":
        data = read_gp(path)
    else:
        payload = load_json(path)
        playback = transcription/"playback.json"
        timing = load_json(playback) if playback.is_file() else {}
        if isinstance(payload, dict) and "measures" in payload:
            timing = payload
        position = beat_clock(data, transcription/"notation", request.get("tempo"))
        if position is None:
            position = v1_clock(data, timing.get("measures", []))
        if isinstance(payload, dict) and payload.get("type") == "guitar-evidence":
            if payload.get("schemaVersion") != 1 or payload.get("clock") != "source seconds":
                raise ValueError("Unsupported guitar evidence format.")
            instrument = payload["tuning"]
            pilot = payload.get("calibration", {}).get("profile") == "solo-pilot-b"
            name = "Voice to guitar" if payload.get("voiceToGuitar") else "Combined solo guitar"
            track = part("Calibrated solo guitar (pilot)" if pilot else name)
            track.update(tuning=list(reversed(instrument["open_pitches"])), capo=instrument.get("capo", 0),
                         high=instrument.get("n_frets", 24))
            # Assigning even one string here would misclassify these estimates as protected source TAB.
            for note in payload["notes"]:
                add_note(track, note["pitch"], position(note["onset"]), position(note["offset"]),
                         note["velocity"], string=-1)
            data["tracks"] = [track]
        elif solo and isinstance(payload, list):
            bass = solo == "solo-bass"
            track = part("Bass" if bass else "Guitar", 33 if bass else 24)
            if bass:
                track["bass"] = True
                track["tuning"] = [43, 38, 33, 28]
            if request.get("tab_tuning"):
                import re
                tuning = []
                semitones = dict(C=0, D=2, E=4, F=5, G=7, A=9, B=11)
                for token in re.split(r"[,\s]+", request["tab_tuning"].strip()):
                    match = re.fullmatch(r"([A-Ga-g])([#b]?)(-?\d+)", token)
                    if not match:
                        raise ValueError(f"Invalid tuning note: {token}")
                    letter, accidental, octave = match.groups()
                    tuning.append(12 * (int(octave) + 1) + semitones[letter.upper()]
                                  + {"#": 1, "b": -1, "": 0}[accidental])
                track["tuning"] = tuning
            track["capo"] = request.get("tab_capo", 0)
            track["high"] = request.get("tab_frets", 24)
            # Multiple classifiers can assign the same attack to different programs.
            attacks = {}
            for note in payload:
                if note.get("drum"):
                    continue
                pitch = note["pitch"]
                start, end = position(note["start"]), position(note["end"])
                key = pitch, start
                if key in attacks:
                    prior = attacks[key]
                    prior["length"] = max(prior["length"], end - start)
                else:
                    add_note(track, pitch, start, end, note.get("velocity", 96))
                    attacks[key] = track["notes"][-1]
            data["tracks"] = [track]
        elif isinstance(payload, list):
            groups = {}
            for note in payload:
                program, drums = note.get("program", 0), note.get("drum", False)
                guitar = not drums and 24 <= program <= 31
                name = "Drums" if drums else f"Guitar {program}" if guitar else f"MIDI {program}"
                t = groups.setdefault((program, drums), part(name, program, guitar, drums))
                add_note(t, note["pitch"], position(note["start"]), position(note["end"]),
                         note.get("velocity", 96))
            data["tracks"] = list(groups.values())
        elif "tracks" in payload:
            for src in payload["tracks"]:
                program = src.get("program", 0)
                guitar = 24 <= program <= 31 or "guitar" in src["name"].lower()
                t = part(src["name"], program, guitar)
                data["tracks"].append(t)
                for note in src["notes"]:
                    add_note(t, note["pitch"], position(note["start"]), position(note["end"]),
                             note.get("velocity", 96))
        elif "notes" in payload and "tuning" in payload:
            instrument = payload["tuning"]
            t = part("Guitar")
            t["tuning"] = list(reversed(instrument["open_pitches"]))
            t["capo"] = instrument.get("capo", 0)
            t["high"] = instrument.get("n_frets", 24)
            if not 1 <= len(t["tuning"]) <= 12:
                raise ValueError("MT supports 1 to 12 strings.")
            data["tracks"].append(t)
            for note in payload["notes"]:
                s = len(t["tuning"])-1-note["string"]
                pitch = note["pitch"]
                if not 0 <= s < len(t["tuning"]) or pitch != t["tuning"][s]+t["capo"]+note["fret"]:
                    s = -1
                add_note(t, pitch, position(note["onset"]), position(note["offset"]),
                         note.get("velocity", 96), string=s)
        else:
            raise ValueError("Select V1 playback.json, band-notes.json or tabsampler.json.")
        events = transcription/"events.json"
        if events.is_file():
            for event in load_json(events).get("events", []):
                chord = event.get("values", {}).get("chord")
                if isinstance(chord, str) and chord != "N":
                    data["chords"].append([max(0, position(event["time"])), chord])
    for audio in (job/"band-input.wav", job/"guitar-input.wav", Path(request.get("source") or "")):
        if audio.is_file() and audio.suffix.lower() in (".mp3", ".wav", ".m4a", ".flac"):
            data["audio"] = str(audio.resolve())
            break
    return data


def restore_gp_fingering(path, data):
    """Restore string information omitted by MuseScore's GP MusicXML export."""
    if not zipfile.is_zipfile(path):
        return
    with zipfile.ZipFile(path) as archive:
        name = next((name for name in archive.namelist() if name.lower().endswith("/score.gpif")), None)
        if name is None:
            return
        root = ET.fromstring(archive.read(name))
    tables = {name: {item.get("id"): item for item in root.findall(f"{name}/*")}
              for name in ("Tracks", "Bars", "Voices", "Beats", "Notes", "Rhythms")}
    track_ids = root.findtext("MasterTrack/Tracks", "").split()
    if len(track_ids) != len(data["tracks"]) or any(i not in tables["Tracks"] for i in track_ids):
        return
    durations = {"Whole": 1920, "Half": 960, "Quarter": 480, "Eighth": 240,
                 "16th": 120, "32nd": 60, "64th": 30, "128th": 15, "256th": Fraction(15, 2)}
    staff_index = 0
    for track_id, track in zip(track_ids, data["tracks"]):
        source = tables["Tracks"][track_id]
        staves = source.findall("Staves/Staff")
        index = staff_index
        staff_index += len(staves)
        if len(staves) != 1 or track["drums"]:
            continue
        props = {p.get("name"): p for p in staves[0].findall("Properties/Property")}
        tuning = props.get("Tuning")
        if tuning is None:
            continue
        pitches = list(reversed([int(p) for p in tuning.findtext("Pitches", "").split()]))
        if not 1 <= len(pitches) <= 12:
            continue
        capo_prop = props.get("CapoFret")
        capo = int(capo_prop.findtext("Fret", "0")) if capo_prop is not None else 0
        if not 0 <= capo <= 24 or any(not 0 <= pitch <= 127 for pitch in pitches):
            continue
        positions = defaultdict(deque)
        clock = 0
        for master in root.findall("MasterBars/MasterBar"):
            bar_ids = master.findtext("Bars", "").split()
            bar = tables["Bars"].get(bar_ids[index]) if index < len(bar_ids) else None
            if bar is not None:
                for voice_id in bar.findtext("Voices", "").split():
                    voice = tables["Voices"].get(voice_id)
                    if voice is None:
                        continue
                    tick = Fraction(clock)
                    for beat_id in voice.findtext("Beats", "").split():
                        beat = tables["Beats"][beat_id]
                        for note_id in beat.findtext("Notes", "").split():
                            note = tables["Notes"][note_id]
                            string = note.findtext("Properties/Property[@name='String']/String")
                            fret = note.findtext("Properties/Property[@name='Fret']/Fret")
                            if string is None or fret is None:
                                continue
                            s = len(pitches) - 1 - int(string)
                            f = int(fret)
                            if 0 <= s < len(pitches) and 0 <= f <= 36:
                                positions[round(tick), pitches[s] + capo + f].append((s, f))
                        rhythm = tables["Rhythms"][beat.find("Rhythm").get("ref")]
                        value = durations.get(rhythm.findtext("NoteValue"))
                        if value is None:
                            break
                        length = Fraction(value)
                        dot = rhythm.find("AugmentationDot")
                        if dot is not None:
                            count = int(dot.get("count", "1"))
                            length *= Fraction(2) - Fraction(1, 2**count)
                        tuplet = rhythm.find("PrimaryTuplet")
                        if tuplet is not None:
                            length *= Fraction(int(tuplet.get("den")), int(tuplet.get("num")))
                        tick += length
            beats, unit = map(int, master.findtext("Time", "4/4").split("/"))
            clock += beats * 4 * PPQ // unit
        track.update(guitar=True, tuning=pitches, capo=capo)
        for note in track["notes"]:
            matches = positions[note["tick"], note["pitch"]]
            if matches:
                string, fret = matches.popleft()
                note.update(string=string, locked=True)
                track["high"] = max(track.get("high", 24), fret)
            elif note.get("string", -1) >= 0:
                note["string"] = -1


def read(path):
    ext = path.suffix.lower()
    if path.is_dir() or ext == ".json":
        return read_v1(path)
    if ext in (".mid", ".midi"):
        return read_midi(path)
    if ext in (".gp3", ".gp4", ".gp5"):
        return read_gp(path)
    if ext in (".gp", ".gpx", ".mscz"):
        with tempfile.TemporaryDirectory() as folder:
            xml = Path(folder)/"converted.musicxml"
            muse(path, xml)
            data = read_xml(xml)
            if ext == ".gp":
                restore_gp_fingering(path, data)
            return data
    if ext in (".xml", ".musicxml", ".mxl"):
        return read_xml(path)
    raise ValueError("Unsupported file type.")


def write(data, target):
    ext = target.suffix.lower()
    with tempfile.TemporaryDirectory(dir=target.parent) as folder:
        path = Path(folder)/("score"+ext)
        if ext in (".mid", ".midi"):
            write_midi(data, path)
        elif ext in (".gp3", ".gp4", ".gp5"):
            write_gp(data, path)
        elif ext in (".musicxml", ".mxl", ".xml"):
            write_xml(data, path)
        elif ext in (".wav", ".mp3", ".pdf"):
            xml = path.with_suffix(".musicxml")
            write_xml(data, xml)
            muse(xml, path)
        else:
            raise ValueError("Choose a supported filename extension.")
        path.replace(target)


def write_timed_events(events, folder):
    import pretty_midi
    midi = pretty_midi.PrettyMIDI(resolution=960)
    voices = [pretty_midi.Instrument(0, name=name) for name in ("Voice", "Instrument")]
    labels = {key: [] for key in ("beats", "keys", "chords", "structures")}
    previous = -1
    for row in events.read_text(encoding="utf8").splitlines():
        kind, data = row.split(" ", 1)
        if kind == "note":
            start, end, pitch, voice = data.split()
            if float(end) > float(start) >= 0:
                voices[int(voice)].notes.append(pretty_midi.Note(90, int(pitch), float(start), float(end)))
        elif kind == "beat":
            time, position, count, unit = data.split()
            if float(time) <= previous or not 1 <= int(position) <= int(count) or int(unit) <= 0:
                raise ValueError("Invalid Vulkan beat grid")
            previous = float(time)
            labels["beats"].append(data)
        else:
            labels[kind].append(data)
    midi.instruments = [voice for voice in voices if voice.notes]
    if not midi.instruments or len(labels["beats"]) < 2 or not labels["keys"]:
        raise ValueError("Incomplete Vulkan transcription")
    folder.mkdir()
    midi.write(str(folder / "song_melody.mid"))
    for key, rows in labels.items():
        (folder / f"song_{key}.txt").write_text("\n".join(rows), encoding="utf8")


def vulkan_notation(backend, args, work):
    tool = Path(__file__).with_name("mt-transcribe.exe")
    runtime = Path(os.environ.get("MT_YUE2_DIR", ""))
    model = runtime / "SheetSage2-Q8_0.gguf"
    if args.source.is_dir() or not tool.is_file() or not model.is_file():
        return None
    backend.event("Running MERT and SheetSage2 on Vulkan0", 5)
    audio, events = work / "audio.wav", work / "events.txt"
    limit = ["-t", str(args.seconds)] if args.seconds else []
    try:
        subprocess.run([backend.FFMPEG, "-nostdin", "-v", "error", "-i", args.source,
                        *limit, "-ar", "24000", "-ac", "1", audio], check=True)
        subprocess.run([tool, "--device", "Vulkan0", "--model", model,
                        "--audio", audio, "--out", events], check=True)
        write_timed_events(events, work / "notation")
        return work / "notation"
    except (OSError, subprocess.CalledProcessError, ValueError, IndexError, KeyError) as error:
        backend.event(f"Vulkan transcription failed ({error}). Retrying on CPU.", 6)
        return None


def transcribe():
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument("backend", type=Path)
    parser.add_argument("--source", type=Path)
    parser.add_argument("--destination", type=Path)
    parser.add_argument("--outputs", nargs="+")
    parser.add_argument("--tempo", type=float)
    parser.add_argument("--seconds", type=float)
    parser.add_argument("--tab-quality", default="balanced")
    args, extra = parser.parse_known_args(sys.argv[2:])
    sys.path.insert(0, str(args.backend.parent))
    import backend
    os.environ.update(HF_HUB_OFFLINE="1", TRANSFORMERS_OFFLINE="1",
                      HF_HOME=str(backend.ROOT/".runtime/hf-cache"))
    with tempfile.TemporaryDirectory() as work:
        notation = vulkan_notation(backend, args, Path(work))
        run_transcription(backend, args, extra, notation)


def run_transcription(backend, args, extra, notation):
    import uuid
    exports = [item for item in args.outputs if item in ("tab", "guitar")]
    if exports:
        # Only request instrument exports. The backend also leaves the raw melody in this job.
        command = [sys.executable, "-u", args.backend, "--source", args.source,
                   "--destination", args.destination, "--outputs", *exports, *extra,
                   "--tab-quality", args.tab_quality]
        if notation:
            command.extend(["--notation", notation])
        for key in ("tempo", "seconds"):
            if getattr(args, key):
                command.extend(["--" + key, str(getattr(args, key))])
        job = None
        with subprocess.Popen(command, stdout=subprocess.PIPE, encoding="utf8", errors="replace") as worker:
            for line in worker.stdout:
                print(line, end="", flush=True)
                if line.startswith("@event "):
                    summary = json.loads(line[7:]).get("summary", "")
                    if summary.startswith("Results: "):
                        job = Path(summary[9:])
        if worker.returncode or job is None:
            raise RuntimeError("Instrument export failed. Check the processing log.")
    else:
        args.notation = notation
        args.audio_work_dir = None
        job = args.destination / (backend.safe_name(args.source.stem) + "_" + uuid.uuid4().hex[:12])
        job.mkdir(parents=True)
        backend.event("Preparing MIDI", 2, summary=f"Results: {job}")
        (job/"request.json").write_text(json.dumps(vars(args), default=str), encoding="utf8")
        backend.prepare_notation(args.source, job, args)
    voice = "voice" in args.outputs
    combined = voice or "combined" in args.outputs
    if (combined or "band" in args.outputs) and not (job/"band-notes.json").exists():
        backend.transcribe_band(args.source, job, args.seconds, args.tab_quality, None)
    if combined:
        from guitar_evidence import combine_job
        combine_job(backend, args.source, job, args.seconds, args.tab_quality, voice_to_guitar=voice)
    backend.event("Performance ready", 100)


if __name__ == "__main__":
    try:
        if sys.argv[1] == "transcribe":
            transcribe()
            sys.exit(0)
        operation, source, destination = sys.argv[1:]
        if operation == "read":
            print(json.dumps(finish(read(Path(source)))))
        else:
            write(json.loads(Path(source).read_text(encoding="utf8")), Path(destination))
    except Exception as error:
        sys.exit(str(error))
