"""Read-only Jazz bank diagnostic. No extracted recordings are written to disk."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import struct
import subprocess
import xml.etree.ElementTree as ET


def inspect_bank(path):
    data = path.read_bytes()
    if data[:9] != b"AMARCHIVE" or len(data) < 25:
        raise ValueError("Expected AMARCHIVE header")
    version, count, size, offset = struct.unpack_from("<4I", data, 9)
    end = offset + size
    if version != 1 or offset != 25 or end > len(data) or not 0 < count <= size // 13:
        raise ValueError("Unsupported bank directory")
    entries = {}
    for _ in range(count):
        start, length = struct.unpack_from("<QI", data, offset)
        offset += 12
        stop = data.index(b"\0", offset, end)
        name = data[offset:stop].decode()
        if name in entries or start < end or start + length > len(data):
            raise ValueError("Invalid bank entry")
        entries[name] = memoryview(data)[start:start + length]
        offset = stop + 1
    if offset != end:
        raise ValueError("Unexpected directory length")
    root = ET.fromstring(bytes(entries["Samples.xml"]))
    if root.get("id") != "Jazz-Guitar":
        raise ValueError("Expected Jazz-Guitar")
    return root, entries


def decode(blob):
    result = subprocess.run(["ffmpeg", "-v", "error", "-xerror", "-nostdin", "-f", "ogg",
                             "-i", "pipe:0", "-f", "s16le", "pipe:1"], input=bytes(blob),
                            capture_output=True, timeout=15, check=True)
    if not result.stdout or not any(result.stdout):
        raise ValueError("Empty or silent sample")
    return len(result.stdout)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bank", type=Path)
    parser.add_argument("--gp5", type=Path)
    args = parser.parse_args()
    root, entries = inspect_bank(args.bank)
    waves = {w.attrib["file"] for w in root.iter("Wave")}
    print("Mapped recordings:", len(waves), "classes:", [n.get("class") for n in root.iter("Node")])
    harmonics = root.findall(".//Node[@class='natural']//Sample")
    print("Natural harmonic positions:", len(harmonics))
    with ThreadPoolExecutor(max_workers=4) as pool:
        sizes = list(pool.map(decode, [entries[name] for name in sorted(waves)]))
    print("Decoded non-silent recordings:", len(sizes))
    if args.gp5:
        import guitarpro
        shifts = Counter()
        natural = exact = 0
        for track in guitarpro.parse(args.gp5).tracks:
            for measure in track.measures:
                for voice in measure.voices:
                    for beat in voice.beats:
                        for note in beat.notes:
                            effect = note.effect.harmonic
                            if not effect or effect.type not in (1, 2):
                                continue
                            roots = [int(h.get("midi")) for h in harmonics
                                     if int(h.get("string")) == 7 - note.string]
                            if effect.type == 1:
                                natural += 1
                                exact += note.value == 12 and note.realValue + track.offset in roots
                            elif effect.octave == guitarpro.models.Octave.ottava:
                                target = note.realValue + track.offset + 12
                                shifts[min(abs(target - base) for base in roots)] += 1
        print("12th-fret exact matches / all natural:", exact, natural)
        print("Octave artificial, nearest same-string shift (semitones: count):", dict(sorted(shifts.items())))


if __name__ == "__main__":
    main()
