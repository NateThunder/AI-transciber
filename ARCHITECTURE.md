# MT Application architecture

[Open the ASCII architecture and control map](docs/architecture-map.md) for the current model paths, UI controls, processing routes and source files.

## Generated score playback

The C++/Qt editor uses one [score](src/Score.h) for standard notation, TAB, the piano roll and playback. A guitar fret is the sounding MIDI pitch minus the open string pitch and capo. Notes keep stable IDs, written position and length at 480 ticks per quarter, plus onset and length offsets for performance. The [document](src/Document.cpp) validates changes, maintains undo history and writes versioned JSON atomically with QSaveFile.

### Windows prototype

[Transport.cpp](src/gui/Transport.cpp) schedules note starts, releases and controller events with a monotonic clock. It sends MIDI through WinMM. The default guitar uses General MIDI program 24 (zero-based). Qt Multimedia plays attached recordings.

MT opens the default Windows MIDI output through `MIDI_MAPPER`. Windows includes the Microsoft GS Wavetable Synth, but the selected device can vary. If opening the output fails, MT disables playback and keeps editing available. [Microsoft MIDI documentation](https://learn.microsoft.com/en-us/windows/apps/develop/media-authoring-processing/midi)

### Planned macOS support

Move device setup, instrument selection, note output and silencing behind a shared C++ playback interface. Keep score interpretation, timing and transport controls in the shared Qt code. Select the native backend at build time.

| Platform | Playback backend | Status |
| --- | --- | --- |
| Windows | WinMM and the default MIDI output | Implemented directly in the editor |
| macOS | Core Audio and Apple's DLSMusicDevice Audio Unit | Planned |

Apple's instrument can play MIDI using SoundFont or DLS sound banks. Native instruments can sound different across systems. If consistent playback becomes a requirement, MT could bundle a shared synthesizer and sound bank. [Apple system audio units](https://developer.apple.com/library/archive/documentation/MusicAudio/Conceptual/CoreAudioOverview/SystemAudioUnits/SystemAudioUnits.html)

Generated playback runs independently of MuseScore, TuxGuitar and the transcription workers. The [planned audio controls](GUI.md) will use a beat map to align generated playback with the original recording.
