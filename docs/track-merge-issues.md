# Track merge issues

## One guitar performance spread across instrument tracks

Reported 26 December 2026. The example had MIDI 0, MIDI 48 and Guitar 24. Listening to one track omitted notes. Playing all three could double the same attack. The source classifier's reason for splitting this performance is unknown.

**Workflow** — Choose Track → Merge tracks, check at least two pitched tracks, select a guitar tuning and click Preview. Review the source track numbers, pitches and string/fret assignments. Use the changes filter to inspect octave shifts and removals before creating the new track. The selected originals stay in the score. Muting them is optional and enabled by default. Undo restores the previous track list and mute states.

**How duplicates are resolved** — [MergeTracks.h](../src/MergeTracks.h) compares performance onsets including timing offsets. The window follows the local tempo at the first onset, using one-sixteenth of a quarter note bounded to 15–60 ms and rounded to MIDI ticks. At 120 BPM this is 30 ticks, about 31 ms. Every pair in a group must share a pitch, come from different tracks and overlap for at least half the shorter duration. A group can include only one note per source track.

The strongest detection supplies written timing. Playback uses a velocity-weighted onset and velocity, with the median release time to reduce the effect of outlying durations. The new part gets fresh note IDs and fresh string assignments. The [editor](../src/gui/MainWindow.cpp) applies the selected fingering engine and span before presenting the preview. Original locks, instrument controllers and rendered audio stay on the original tracks.

**Limits** — Timing and velocity are evidence, not proof of separate picks. Two genuine attacks on different tracks can still resemble a duplicate. This command does not infer a slide from audio or join fragments within one track. Fingering can move pitches by an octave or drop notes that cannot fit, including out-of-range pitches. Review the changes before applying. See [fingering issues](fingering-issues.md) and [engine fallback](gpu-cpu-issues.md).

**Verification** — Both Release suites passed in build-merge. [Score tests](../tests/score_check.cpp) cover three-source duplicates, tempo changes, same-track attacks, separated notes and velocity weighting. [Editor tests](../tests/editor_check.cpp) exercise preview, removal reporting, source selection, cancellation, creation, muting, undo and redo. The dialog test runs after keyboard tests because it changes focus. These tests use synthetic notes. The specific three-track performance remains unverified.
