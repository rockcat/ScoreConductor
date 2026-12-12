"""Convert MIDI files into carol_<name>.h headers and rewrite carols.h to list them.

    python midiconvert.py                  Convert every MIDI file in the midi folder
    python midiconvert.py silent_night.mid --title "Silent Night"

To remove a carol, delete its midi/<name>.mid and carol_<name>.h files, then run this again.
"""
import argparse
import re
import sys
from collections import defaultdict
from itertools import combinations
from pathlib import Path

import mido

SKETCH_DIR = Path(__file__).resolve().parent
MIDI_DIR = SKETCH_DIR / "midi"
DEFAULT_TEMPO = 500000  # 120 BPM, the MIDI default
NUM_PARTS = 4           # 1=Soprano, 2=Alto, 3=Tenor, 4=Bass
TYPICAL_PITCH = {1: 70, 2: 64, 3: 57, 4: 50}  # Starting guess for each part
MAX_TITLE_CHARS = 25    # Longer titles do not fit on the T-Display-S3
MAX_TITLE_BYTES = 36    # Must fit the sketch's 64-byte JSON buffer


def read_tempo_map(mid):
    """Return sorted (tick, tempo) changes from every track (usually all in track 0)."""
    changes = {0: DEFAULT_TEMPO}
    for track in mid.tracks:
        tick = 0
        for msg in track:
            tick += msg.time
            if msg.type == "set_tempo":
                changes[tick] = msg.tempo
    return sorted(changes.items())


def tick_to_ms(tick, tempo_map, ticks_per_beat):
    """Convert an absolute tick to milliseconds, honouring every tempo change before it."""
    ms = 0.0
    for i, (start, tempo) in enumerate(tempo_map):
        if start >= tick:
            break
        end = tempo_map[i + 1][0] if i + 1 < len(tempo_map) else tick
        ms += mido.tick2second(min(end, tick) - start, ticks_per_beat, tempo) * 1000
    return ms


def read_notes(track):
    """Return a track's notes as (start_tick, end_tick, pitch)."""
    notes = []
    sounding = defaultdict(list)  # (channel, pitch) -> start ticks, as repeats can overlap
    tick = 0
    for msg in track:
        tick += msg.time
        if msg.type == "note_on" and msg.velocity > 0:
            sounding[msg.channel, msg.note].append(tick)
        elif msg.type in ("note_on", "note_off") and sounding[msg.channel, msg.note]:
            notes.append((sounding[msg.channel, msg.note].pop(0), tick, msg.note))
    return notes


def split_voices(notes, tolerance):
    """Assign notes to parts 1-4 by pitch. Returns (voiced_notes, dropped_count).

    Parts still holding a note are skipped, and new notes go to the free parts,
    highest first, choosing the parts whose previous notes were closest in pitch.
    """
    by_start = defaultdict(list)
    for note in notes:
        by_start[note[0]].append(note)

    voiced = []
    dropped = 0
    busy_until = dict.fromkeys(TYPICAL_PITCH, 0)
    last_pitch = dict(TYPICAL_PITCH)
    for start in sorted(by_start):
        chord = sorted(by_start[start], key=lambda n: -n[2])
        free = [p for p in TYPICAL_PITCH if busy_until[p] <= start + tolerance]
        while len(chord) > len(free):  # Too many notes: drop inner ones first
            chord.pop(len(chord) // 2)
            dropped += 1
        parts = min(
            combinations(free, len(chord)),
            key=lambda ps: sum(abs(n[2] - last_pitch[p]) for p, n in zip(ps, chord)),
        )
        for part, (_, end, pitch) in zip(parts, chord):
            voiced.append((part, start, end, pitch))
            busy_until[part] = end
            last_pitch[part] = pitch
    return voiced, dropped


def assign_parts(mid):
    """Return (voiced_notes, dropped_count, description of the method used)."""
    tracks = [notes for notes in map(read_notes, mid.tracks) if notes]
    if len(tracks) == NUM_PARTS:
        voiced = [(part, *note) for part, notes in enumerate(tracks, 1) for note in notes]
        return voiced, 0, "one part per track"
    merged = [note for notes in tracks for note in notes]
    voiced, dropped = split_voices(merged, tolerance=mid.ticks_per_beat // 16)
    return voiced, dropped, f"split {len(tracks)} track(s) into parts by pitch"


def to_events(voiced, tempo_map, ticks_per_beat):
    """Return (start_ms, part, pitch, duration_ms) sorted by time, as the sketch requires."""
    events = []
    for part, start, end, pitch in voiced:
        start_ms = round(tick_to_ms(start, tempo_map, ticks_per_beat))
        end_ms = round(tick_to_ms(end, tempo_map, ticks_per_beat))
        events.append((start_ms, part, pitch, min(65535, max(50, end_ms - start_ms))))
    return sorted(events)


def render_header(symbol, title, events, source):
    """Return the text of a carol header defining `const Carol <symbol>`."""
    rows = "\n".join(f"  {{{part}, {pitch}, {start}, {dur}}}," for start, part, pitch, dur in events)
    return f"""// Generated from {source}
#pragma once
#include "score_types.h"

const NoteEvent {symbol}_notes[] = {{
  // part, midiNote, startMs, durMs
{rows}
}};

const Carol {symbol} = {{"{title}", {symbol}_notes, sizeof({symbol}_notes) / sizeof(NoteEvent)}};
"""


def render_playlist(symbols):
    """Return the text of carols.h, listing every carol in the given order."""
    includes = "\n".join(f'#include "{symbol}.h"' for symbol in symbols)
    entries = "\n".join(f"  {symbol}," for symbol in symbols)
    return f"""// Generated by midiconvert.py from the carol_*.h files - do not edit.
#pragma once
#include "score_types.h"

{includes}

const Carol playlist[] = {{
{entries}
}};
const int numCarols = sizeof(playlist) / sizeof(Carol);
"""


def find_midi_files(folder):
    return sorted(p for p in folder.rglob("*") if p.suffix.lower() in (".mid", ".midi"))


def locate(midi_file):
    """Allow a file in the midi folder to be given by name alone."""
    in_midi_dir = MIDI_DIR / midi_file
    return in_midi_dir if not midi_file.exists() and in_midi_dir.exists() else midi_file


def existing_title(header):
    """Return the title in an already generated header, so custom titles survive a re-run."""
    if not header.exists():
        return None
    match = re.search(r'^const Carol \w+ = \{"([^"]*)"', header.read_text(encoding="utf-8"), re.M)
    return match and match[1]


def symbol_for(midi_file):
    slug = re.sub(r"[^a-z0-9]+", "_", midi_file.stem.lower()).strip("_")
    if not slug:
        raise ValueError("the file name needs at least one letter or digit")
    return f"carol_{slug}"


def convert(midi_file, symbol, title=None):
    """Write the carol header for one MIDI file and print a summary."""
    output = SKETCH_DIR / f"{symbol}.h"
    title = title or existing_title(output) or symbol.removeprefix("carol_").replace("_", " ").title()
    if re.search(r'["\\\x00-\x1f]', title) or len(title.encode()) > MAX_TITLE_BYTES:
        raise ValueError(f"title must be at most {MAX_TITLE_BYTES} bytes, without quotes or backslashes")

    mid = mido.MidiFile(midi_file)
    voiced, dropped, method = assign_parts(mid)
    if not voiced:
        raise ValueError("no notes found")
    events = to_events(voiced, read_tempo_map(mid), mid.ticks_per_beat)
    output.write_text(render_header(symbol, title, events, midi_file.name), encoding="utf-8")

    counts = ", ".join(f"{name} {sum(e[1] == part for e in events)}"
                       for part, name in enumerate(("S", "A", "T", "B"), 1))
    length = max(start + dur for start, _, _, dur in events) / 1000
    print(f"{midi_file.name} -> {output.name}: '{title}', {len(events)} notes ({counts}), {length:.1f}s, {method}")
    if dropped:
        print(f"  Warning: dropped {dropped} notes that did not fit in {NUM_PARTS} parts")
    if len(title) > MAX_TITLE_CHARS:
        print(f"  Warning: the title is over {MAX_TITLE_CHARS} characters and will not fit on the display")


def parse_args():
    parser = argparse.ArgumentParser(description="Convert MIDI files to ScoreConductor carols")
    parser.add_argument("midi_files", type=Path, nargs="*",
                        help="MIDI files to convert (default: all in the midi folder)")
    parser.add_argument("--title", help=f"title to display, ideally up to {MAX_TITLE_CHARS} characters "
                                        "(one file only; default: existing title, or the file name)")
    args = parser.parse_args()
    if args.title and len(args.midi_files) != 1:
        parser.error("--title needs exactly one MIDI file")
    return args


def main():
    args = parse_args()
    midi_files = [locate(f) for f in args.midi_files] or find_midi_files(MIDI_DIR)
    if not midi_files:
        print(f"No MIDI files found in {MIDI_DIR}")

    failed = False
    converted = set()
    for midi_file in midi_files:
        try:
            symbol = symbol_for(midi_file)
            if symbol in converted:
                raise ValueError(f"another file has already been converted to {symbol}.h")
            convert(midi_file, symbol, args.title)
            converted.add(symbol)
        except Exception as error:  # Keep going so one bad file doesn't block the rest
            print(f"Skipped {midi_file}: {error or type(error).__name__}", file=sys.stderr)
            failed = True

    symbols = sorted(header.stem for header in SKETCH_DIR.glob("carol_*.h"))
    if not symbols:
        sys.exit("No carols available, so carols.h was not changed")
    (SKETCH_DIR / "carols.h").write_text(render_playlist(symbols), encoding="utf-8")
    print(f"Wrote carols.h with {len(symbols)} carols: {', '.join(symbols)}")
    if failed:
        sys.exit(1)


if __name__ == "__main__":
    main()
