# GUI design

The user's Local Score screenshot defines the interface for MT Application. This document records the agreed design. The current Qt implementation is a starter window.

## Layout

```text
+--------------------------------------------------------------------------+
| Local Score | Project | Transcribe | Transport | Time | BPM | Meter | Dev |
+--------------+------------------------------------------+----------------+
| Project      | Score | Piano Roll | Mixer | Analysis    | Assistant      |
| explorer     +------------------------------------------+ Codex / Local  |
|              | Note editing toolbar                     |                |
| project.json | Split code | Confidence | Compare models | Context file   |
| audio/       +------------------------------------------+ Conversation   |
| score/       |                                          | Review / Undo  |
| predictions/ |       Cream score and TAB canvas         |                |
| corrections/ |                                          | Prompt input   |
| exports/     +------------------------------------------+----------------+
|              | Original / Generated | Loop | Volume     | Developer      |
|              | Waveform and shared playhead             | console        |
|              +------------------------------------------+ Connections    |
|              | Tuning | Fingering alternatives           | Revision       |
|              | Interactive guitar fretboard             | Validation     |
+--------------+------------------------------------------+----------------+
| Saved | Undo | Redo                            | Live sync | In sync    |
+--------------------------------------------------------------------------+
```

The centre receives most of the width. Side panels and the waveform and fretboard areas are resizable and collapsible. Preserve usable controls at smaller window sizes by collapsing panels and allowing toolbar overflow.

## Visual style

- Charcoal backgrounds with subtle borders between panels.
- Amber for primary actions, active tabs, selections and the playhead.
- Cream notation canvas with black musical symbols.
- Teal waveform and selection outlines.
- Green for confirmed connection, validation and saved states.
- Warm muted red for passages needing review.
- Legible sans-serif interface text and a dedicated music font for notation.

Colours are guided by the screenshot. Exact colour values can be established during implementation.

## Top bar

Show the Local Score identity, current project selector and prominent Transcribe button.
Provide transport controls for start, previous position, stop, play/pause, next position and repeat.
Show elapsed time, tempo, time signature and a Developer Mode toggle.
Tempo and meter controls edit the selected musical location when changes occur within a project.

Transcribe opens recording selection and output options, then displays job progress and cancellation.
Connect this workflow to the existing local Python inference workers.

## Project explorer

Display the open project's files and folders.

```text
Night Sketch/
|-- project.json
|-- audio/
|   `-- original.wav
|-- score/
|   |-- guitar.json
|   |-- melody.json
|   |-- chords.json
|   `-- tempo.json
|-- predictions/
|-- corrections/
`-- exports/
```

Selecting a score file activates its track. Audio opens in the playback area.
Developer Mode allows project data to open in the split code editor.
The illustrated file structure is the planned project format.

## Score workspace

Provide Score, Piano Roll, Mixer and Analysis tabs.
The Score tab shows standard notation above guitar TAB, with measure numbers, chord symbols and linked note selection.

The editing toolbar provides selection, note durations, ties, accidentals, text, tuplets, repeats and an instrument selector.
Edits cover pitch, duration, string, fret, independent voices and guitar articulations.
Support ties, triplets and sustained bass underneath melody.

The second toolbar contains Split code, Confidence and Compare models.

- Split code opens editable project JSON beside the score.
- Confidence highlights available model confidence or review indicators. Explain the source of each indicator.
- Compare models shows disagreements between YourMT3 and Basic Pitch after aligning their notes and timing.

Use one project engine for score, TAB, fretboard, code and external edits. Keep stable note IDs, validate changes and make edits reversible.

## Audio panel

Display the source filename, play/pause, volume, Original and Generated playback choices and a bar-loop selector.
Draw a waveform with time markers, a draggable selection and an amber playhead.

Link playback position to score selection using the beat map. Support click-to-seek, looping selected bars and switching playback sources at the corresponding position.
A score edit updates generated playback data. The original recording remains the comparison source.

## Fretboard

Show the selected instrument's tuning and an interactive fretboard with string labels and fret numbers.
Highlight the selected note's position and offer alternate string/fret combinations that preserve pitch.

For example, E4 can use string 1 fret 0, string 2 fret 5 or string 3 fret 9 in standard tuning.
Selecting an alternative updates TAB and project data. Flag conflicts with other sounding notes.

## Assistant

Provide Codex and Local AI provider choices, a selected-file context chip, conversation history, prompt input, attachment control and send action.
Replies describing edits show affected bars and provide Review and Undo actions.

Assistant changes use the same validated editing commands as manual edits.
Provider connections and the local language model remain implementation decisions. Show actual provider availability and connection state.

## Developer console

Developer Mode reveals the split code editor and connection controls.
Display the local API address, REST, WebSocket and MCP availability, connected clients, project revision, validation results and History.

The proposed address is `http://localhost:8765`. Confirm availability at startup and report the actual address.
External editors and AI clients use the project engine with revision checks, undo and live updates.
File changes from VS Code undergo validation before being applied. Present invalid JSON and edit conflicts with actionable messages.

## Status bar

Show saved or unsaved state, Undo and Redo with keyboard shortcuts, and synchronisation status.
Connection, validation and sync indicators must reflect current application state.

## Implementation boundaries

- C++ and Qt own the desktop interface and project editing.
- GUI source lives in [src/gui](src/gui/README.md).
- Python workers perform existing model inference through QProcess and structured JSON messages.
- [Music AI](MUSIC_AI.md) records shared model storage.
- [V1](V1.md) links earlier research, algorithms and export code.
- Guitar Pro 5 exchange provides an integration path with TuxGuitar.
- MuseScore can open and render exported notation.

The full editor, audio synchronisation, assistant and developer API described here are planned capabilities. Their controls become active as the corresponding functionality is implemented.
