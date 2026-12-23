# MT Application

Windows desktop music editor in C++20 and Qt 6 Widgets.

See [MT architecture](ARCHITECTURE.md) for score playback and platform support.

## Build the Qt app

Install Qt 6.12 with Widgets and Multimedia, CMake 3.21 or newer, and the Visual Studio 2022 C++ build tools. Open `CMakeLists.txt` in Qt Creator, select the **Qt 6.12 MSVC 2022 64-bit** kit and run. Enable `MT_TESTS` for the model and Qt interaction checks. Run CTest with the Qt bin directory on PATH.

## Editing a song

Open **View → Studio** for the right-hand panel. In **SheetSage2**, choose an audio file, notation folder or YouTube video, select the outputs and press **Create score**. The panel runs the installed Local Score backend. You can switch tabs while processing. Choose a result and press **Open in MT** to edit it. **Locate SheetSage2** selects the installation folder containing `LocalScore/backend.py` and `.runtime`.

**AI Chat** uses the signed-in Codex CLI. **Include selected notes** adds pitches, timing and guitar positions to a question. For a score change, enable **Edit selection or current bar**. This sends the selection or, if empty, the current bar of the active track and its tuning. Describe the entire change in one message. Review the proposed notes and choose **Apply changes** or **Discard**. Ctrl+Z undoes the whole edit. Clear the conversation to remove previous chat context.

Use **File → Open V1 result folder** to load a saved Local Score job. To choose a particular output, open `tabsampler.json`, `band-notes.json`, `playback.json`, GP5 or MusicXML directly. The importer looks for a nearby V1 beat map and source recording. Save corrections as an `.mt` project. The project references audio by its local path.

- Click TAB and type a fret. Arrow keys move the cursor. Tab switches to the staff, where 0 assigns a string and 1–6 specify one. Each manual string choice locks that fingering. Press L to toggle the lock.
- Double-click in the piano roll to draw. Drag a note to change time or pitch, or drag either end to resize. Drag empty space to select a group. Ctrl-click extends the selection. Hover for string, fret, pitch, duration and velocity. A red box with a question mark means no available string was found.
- Choose **Free timing** for fine MIDI adjustments. Use **Edit → Quantise to grid** to align both written and performed timing. Click the lane below the roll to edit velocity or add a controller point. Right-click a controller point to remove it.
- Use **View** to move the piano roll into a tab or floating window. The **Track** menu controls instruments, tuning, capo and fret range. The fretboard shows alternative positions for the current pitch.

Use **Track > Instrument and tuning** for 1?12 strings. Choose **George Van Eps (low A)** or **Hybrid D standard (low G)**, or set each string and save a named preset. String 1 is the top TAB line. In staff entry, Alt+0 through Alt+2 select strings 10?12. **Keep fingering** changes pitches. **Adjust fingering** keeps pitches and releases incompatible string locks. Notes without a playable position appear in red.

Partial capo checkboxes select the strings covered at the chosen fret. The higher fret applies where capos overlap. **Use track tuning** in Guitar / bass TAB copies the sounding setup. MusicXML and GP3?5 encode partial capo offsets in the tuning. GP3?5 supports up to seven strings. Save as .mt to preserve both capo settings.

File exchange runs the adjacent `exchange.py` with Python on PATH. MIDI needs `mido` and GP3–5 need `PyGuitarPro`. MusicXML and MXL use the Python standard library. MuseScore 4 handles GP and GPX import and renders PDF, WAV and MP3 from written MusicXML. GP3–5 export requires assigned guitar notes and rhythms supported by the target version. For editable timing, per-note locks, automation and complete project state use `.mt`.

## Feature checklist

This checklist tracks the Qt application.

### Score and project editing

- [x] Open the Qt desktop window.
- [x] Display standard notation and guitar TAB with linked note selection, measure numbers and chord symbols.
- [x] Edit pitches, durations, voices, ties, triplets, articulations, tempo and meter.
- [x] Save and reopen projects, undo and redo edits.
- [x] Edit notes and controllers in a linked piano roll.
- [x] Link the interactive fretboard to TAB and offer alternate fingerings that preserve pitch.
- [ ] Add the project explorer, mixer and analysis views.

### Transcription and playback

- [x] Accept local recordings and YouTube links, with transcription progress and cancellation.
- [ ] Run local Python workers for lead sheets, full-band scores and guitar TAB from full mixes or isolated guitar.
- [ ] Show confidence indicators and compare aligned YourMT3 and Basic Pitch predictions.
- [ ] Play original and generated audio with a shared waveform playhead, seeking and bar loops.
- [x] Import saved V1 results and export MusicXML and Guitar Pro 5 files.

### Assistant and developer tools

- [ ] Add Codex and local AI providers with file context and reviewable, undoable score edits.
- [ ] Add a split JSON editor with validation and live synchronisation.
- [ ] Add local REST, WebSocket and MCP connections with revision checks and connection status.

## Transcription setup

Install the models below for the transcription features you need. This setup is for the V1 transcription pipeline and its planned Qt integration. The Qt starter can build and run without it.

| Model folder | Used for |
| --- | --- |
| `MERT-v2` | Audio encoder required by SheetSage2 |
| `SheetSage2` | Lead sheets with melody, chords, beats, key and structure |
| `YourMT3` | Instrument and drum transcription for full-band scores, alongside MERT-v2 and SheetSage2 |
| `Demucs` | Guitar stem separation when starting from a full mix |
| `BasicPitch` | Note detection in isolated guitar audio |

Keep the model weights in the shared `../Music AI/models/` setup. On the existing workstation, the repo's ignored `models/` junction points to `E:\AI models`. See [Music AI](MUSIC_AI.md) for the folder layout and links.

| Dependency | Used for |
| --- | --- |
| Python 3.11 runtime and separate full-band Python environment with PyTorch | Local model inference using the existing V1 environments |
| FFmpeg | Audio decoding and conversion |
| yt-dlp | Downloading audio from YouTube links |
| TabSampler and its Ubuntu WSL environments | V1 guitar tablature generation |
| MuseScore or Guitar Pro (optional) | Opening exported scores or tablature |

See [V1 reference](V1.md) for the original project, earlier research and reusable Python code.

Edit the interface in [src/gui](src/gui/README.md).

See [GUI design](GUI.md) for the approved workspace layout and planned interactions.
