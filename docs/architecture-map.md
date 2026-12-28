# MT Application | ASCII architecture and control map

Windows and browser source snapshot, 2026-12-26. Start at the symptom in [1].
Search for a bracketed number to jump to a diagram. Paths beginning with
src/ are relative to this repository. Function names are search anchors.

~~~text
[0] SYSTEM AT A GLANCE

  Audio / notation folder                 Existing project or score
            |                                          |
            v                                          |
  Studio.cpp -> Local Score [2]                         |
                  |                                    |
                  +-- MERT + SheetSage2                |
                  +-- YourMT3                          |
                  +-- TabSampler                       |
                  +-- Python TAB export                |
                  |                                    |
                  v                                    v
            Result files ---------------------> Workspace::open [3]
                                                       |
                           +---------------------------+--------------+
                           |                                          |
                     External formats                           Native .mt
                     exchange.py read                          Score::parse
                     -> parse, quantise as needed                     |
                     -> assign strings as needed                      |
                           |                                          |
                           +---------------+--------------------------+
                                           |
                                           v
  +----------------------- ONE EDITABLE SCORE [4] ---------------------+
  | Document: selection, history, validation, save, undo, redo         |
  | Score -> bars + tempo + chords + tracks -> notes + controllers     |
  +---------+----------------+----------------+----------------+-------+
            |                |                |                |
            v                v                v                v
       Edit / view      Merge tracks     Play / render    Save / export
       Views.cpp        MergeTracks.h    Transport.cpp    .mt -> JSON
       Tuning.cpp           |            MIDI / audio     exchange.py
       StaffRhythm.cpp      v                |            MIDI / GP / XML
       MuseEngraving    Auto TAB [5]         +-> YuE2 [7] PDF / WAV / MP3
                         |         |
                   Open Fret    C++ search
                    GPU/CPU     + span repair
                         +----+----+
                              |
                              +--> updated strings/frets in the score

  Separate paths: assistant edits [7] | browser demo [8] | build [9]
  Model files and actual device selection [6] | worked traces [10]

  -> data or control passes to    +-- branch    [EXT] outside this repo
  [GPU] Vulkan-capable stage       [CPU] host code, including Python here
~~~

## [1] What controls what?

~~~text
WHAT YOU NOTICE                     FIRST PLACE TO LOOK
----------------------------------  ------------------------------------------
Wrong melody, beat or chord label   [2] SheetSage2 / MERT, beat_clock
Notes split into MIDI 0, MIDI 48    [2] YourMT3 events -> [3] read_v1 grouping
Wrong instrument sound              [4] Track.program -> [7] Transport::schedule
Duplicate attacks across tracks     [5] MergeTracks.h -> mergeParts
Repeated picks within one track     [4] Note.start/duration; [7] schedule
Rhythm or triplets look wrong       [4] Score.cpp -> quantise; StaffRhythm.cpp
Written timing differs from sound   [4] tick/length vs offset/gate
Unexpected fret 18 or odd shifts    [5] phraseFingering, FretCosts, occupied strings
Uncomfortable simultaneous chord    [5] Max fret span, held notes, grip cost
Unexpected octave or missing note   [5] Track::arrangeTab repair; preview changes
A lock changes the entire result    [5] Workspace::regenerateTab early exit
Generated GP differs from editor    [2] tab_score.py vs [3] result selection
Slide printed but sounds picked     [7] Views.cpp vs Transport.cpp vs exchange.py
A note disappears after dragging    [4] Document::editRoll / overwriteNotes
Staff spacing, stems or beams       [7] Views.cpp, StaffRhythm, MuseEngraving
AI sound differs from source MIDI   [7] Arrangement.cpp, YuE2, audio source
GPU selected but CPU still busy     [6] identify which stage is running
Wrong executable or stale scripts   [9] shortcut target and adjacent files
~~~

## [2] Create score and local transcription

~~~text
src/gui/Studio.cpp
  Studio::run
  |-- collect outputs: lead / band / tab / guitar
  |-- collect source, destination, tempo, duration and TAB options
  |-- keep resultSpan for the editor when TAB is checked
  +-- Studio::launch -> [EXT] ROOT/.runtime/full-band/python.exe
        |                     or full-band/Scripts/python.exe
        |
        |-- lead, band, or mt-transcribe.exe present
        |     -> src/exchange.py transcribe -> vulkan_notation
        |          |-- [CPU] FFmpeg prepares mono 24 kHz WAV
        |          |      -> [GPU] mt-transcribe.exe -> events.txt
        |          |      -> write_timed_events -> notation files
        |          +-- missing prerequisites / failed attempt -> backend path
        |     -> run_transcription -> prepare_notation or instrument export
        |
        +-- other requests -> [EXT] ROOT/LocalScore/backend.py directly

[EXT] ROOT/LocalScore/backend.py                         MAIN OUTPUTS
  |
  |-- prepare_notation
  |     |-- supplied notation folder -> reuse/copy
  |     |-- native notation above -> reuse/copy
  |     +-- [CPU] .runtime/python311/python.exe -> ROOT/infer.py
  |           MERT-v2 features -> SheetSage2 -> transcription/notation/
  |                                     |-- song_melody.mid
  |                                     |-- song_beats.txt, song_chords.txt
  |                                     +-- song_keys.txt, song_structures.txt
  |
  |-- transcribe_band -> FFmpeg mono 16 kHz -> mt3_infer + YourMT3
  |     -> instrument-labelled notes and drums -> band-notes.json
  |     -> band_score.py for band notation where requested
  |
  |-- TAB settings / tab output -> tab_score.py::build_tab
  |     |-- notation folder -> melody MIDI
  |     |-- solo input -> pitched detections, excluding drums
  |     |-- mixed input -> guitar programs 24..31 or bass 32..39
  |     +-- assign_fretboard -> shapes + static cost + transition cost
  |           -> Guitar_Bass_Tab.* (including GP5)
  |
  |-- Guitar score / guitar output -> guitar_score.py::export_guitar
  |     -> Run-OfflineGuitar.ps1 -> .runtime/TabSampler
  |     -> Demucs separation where needed + Basic Pitch note detection
  |     -> tabsampler.json / Guitar_score.gp5
  |
  +-- number_score.py -> numeric chord labels on applicable export paths

  Job metadata: request.json = inputs/options; report.json = result summary.
  Studio::readOutput reads worker events. finish -> showResults -> openScore.
  Available files vary with the selected outputs and successful stages.
~~~

### Two separate sets of TAB decisions

~~~text
STUDIO CONTROL                 FIRST CONSUMER                  EFFECT
-----------------------------  ------------------------------  ------------------
Input / Instrument             backend.py                      event filtering
Tuning / Capo / Frets          backend.py + read_v1            pitch availability
Difficulty                     backend.py -> tab_score.py      export span below
Position                       tab_score.py                    export preference
Arrangement (exact/playable)   tab_score.py                    export policy
Quality                        transcribe_band                 detection options
Infer techniques               infer_conservative_techniques   hammer-on/pull-off
Hide review markers            tab_score.py                    export annotations

Difficulty -> Python max_span: beginner 4 | intermediate 5 | advanced 6 | custom 5

Max fret span -> Studio / Editing tools -> Track::arrangeTab   editor span
Fingering     -> Studio / Editing tools -> FretEngine          editor backend

IMPORTANT: editor Max fret span is not passed as Python --tab-frets.
--tab-frets means the highest available fret. The two span policies can differ.
Exact on the export path does not disable the editor's octave/omission repair.
~~~

## [3] Which file actually reaches the screen?

~~~text
src/gui/MainWindow.cpp :: Workspace::open(path, span = -1)
  |
  |-- .mt -> Score::parse directly. Preserve saved project assignments.
  |
  +-- external -> Workspace::convert -> adjacent exchange.py read
        |-- MIDI -> read_midi (mido)
        |-- GP3/4/5 -> read_gp (PyGuitarPro)
        |-- GP/GPX/MSCZ -> MuseScore conversion; GP restoration where possible
        |-- MusicXML -> read_xml
        +-- JSON or result folder -> read_v1 -> choose an available input
              |
              |-- ordinary job: tabsampler.json, then band-notes.json,
              |   melody MIDI, guitar exports or playback data as available
              |-- TAB without band/guitar: prefer Guitar_Bass_Tab.gp5
              |-- solo TAB with band-notes.json: prefer raw pitched detections
              |   and combine equal-pitch, equal-onset events into one part
              +-- direct band-note list: group by program and drum flag
                  (opening a specific file bypasses job-level selection)

  -> Score::parse -> quantise for external MIDI, JSON and suffixless inputs
  -> generated JSON + span supplied + unlocked guitar -> FretEngine::arrange
  -> otherwise, guitar with missing string assignments -> Track::optimise
  -> Document::replace -> chooseTrack -> refresh all views

  Open Recent -> open(path) -> span defaults to -1.
  Studio result -> openScore(path, resultSpan) -> can enter enhanced arrangement.
  A worker process in Task Manager does not prove a specific file used it.
~~~

## [4] Score data, timing and editing

~~~text
src/main.cpp -> QApplication -> MainWindow -> Workspace (MainWindow.cpp)
  |
  +-- Document.h/.cpp
        |-- selection, current track/voice, cursor and grid
        |-- change -> snapshot -> edit -> validate -> rebuild -> history
        |-- undo / redo / save / replace
        |-- enter, editNotes, editRoll, moveString, overwriteNotes
        +-- Score.h/.cpp
              |-- Score: title, audio, bpm, nextId, tracks, bars, chords
              |-- Bar: beats, unit, tempo override, endings and repeats
              |-- boundaries: bar starts; timeline(): playback spans
              +-- Track
                    |-- program, drums, mute, arrangement, renderPath
                    |-- tuning[], capo, partialCapo, partialMask, low/high
                    |-- controls[]: controller events and pitch wheel
                    +-- notes[]: stable ID, pitch, string, voice, velocity,
                          timing, technique, tie, locked, edited and tuplet

  quarter = 480 ticks             internal string 0 = high E in standard tuning
  fret = pitch - openPitch(s)     openPitch includes the applicable capo
  written onset = tick            written length = length
  played onset  = max(0, tick + offset)
  played length = max(1, length + gate)
  original timing = sourceTick / sourceLength / sourceVelocity

  quantise -> infer grid or use chosen grid + phase -> snap written timing
           -> store offsets so the original performance can still be heard
  A written tie can continue one attack. Quantising alone does not identify
  two independent detections as the same note or infer an audio slide.
~~~

## [5] Guitar fingering and merge decisions

~~~text
ENTRY POINT                       ROUTE
--------------------------------  -------------------------------------------
Auto TAB / Regenerate TAB         MainWindow.cpp -> Workspace::regenerateTab
  |-- any locked note             Track::optimise (locks kept, no AI/span pass)
  +-- unlocked fretted track      FretEngine::arrange -> confirm edits -> change
New TAB result                    See [3] for file, span and lock conditions
Merge tracks                      Workspace::mergeTracks -> mergeParts -> preview
Local note or roll edits          Document::optimiseSelection -> Track::optimise
                                  (selection plus 4 quarters on either side)

FretEngine::arrange                                        src/gui/FretEngine.h
  |
  |-- Built-in / unsupported / no worker -------> no model penalties
  |
  +-- Open Fret (Vulkan or CPU)
        draft = copy of track -> draft.optimise()
        -> JSON line: tuning, capo, [tick,length,pitch,draft string] per note
        -> mt-fret.exe                                      src/vulkan/fret.cpp
             |-- Model::score orders note-on/off events and time shifts
             |-- chunks up to 240 events without splitting an onset
             |-- Model::forward runs T5 encoder + causal decoder
             |   using draft TAB prefixes for parallel scoring
             +-- score valid string/fret tokens for each original pitch
        <- JSON reply: actual device + per-note string scores
        -> FretCosts[note ID][string] = round(5 * gap from best), limited 0..45
           Higher penalty makes a string less attractive.
           This is draft rescoring, not the upstream sequential beam decoder.
                             |
                             v
Track::arrangeTab(span, costs)                                  src/Score.cpp
  |
  |  1. Track::optimise
  |     Assign simultaneous notes together. Reserve occupied/locked strings.
  |     Cost = 3 * abs(fret - position) + fret, or 1 for open, plus AI cost.
  |     Assignment bonus = 1000. Next position uses mean fretted position.
  |
  |  2. phraseFingering (six strings)
  |     Keep up to 48 competing paths. Each remembers active strings,
  |     possible hand positions, last string, accumulated cost and parent.
  |     Reject occupied strings, unavailable pitches and excessive held span.
  |     Prefer economical movements, supported grips and fewer crossings.
  |     Movement cost uses tick spacing and rests, not elapsed milliseconds.
  |     familiarGrip matches exact transposable shapes in standard tuning.
  |     Finger count estimates possible barres. No individual finger IDs.
  |     Current costs: +90 per finger over four, +8 per fret beyond
  |     a three-fret spread, +2 per fret of spread, -30 for a known grip.
  |     These are preferences. The user span is a separate limit.
  |
  |  3. Repair unassigned, conflicting or over-span attacks
  |     Hold ringing strings fixed. Search possible fret windows.
  |     Try original pitches first, then +/-12 semitones.
  |     Reward different pitch classes and melody/bass preservation.
  |     Unassigned notes can be removed. No complete playability proof.
  |
  +-> Auto TAB: confirm octave changes/removals before committing.
      Merge: preview changes before creating a track.
      Generated result: applied during import on eligible paths.

MAX SPAN = highest held fretted position - lowest held fretted position.
Open strings still occupy strings but contribute no left-hand stretch.
A limit of 5 allows fret 2 through 7. It does not cap a later position shift.

MERGE TRACKS                                                src/MergeTracks.h
  chosen non-empty pitched tracks -> mergeParts
    -> group equal pitches by played onset, including offset
    -> window = 1/16 quarter, bounded to 15..60 ms in local tempo
    -> require different sources and >=50% overlap of the shorter note
    -> strongest written note + weighted onset/velocity + median release
    -> new IDs and unassigned strings -> FretEngine -> preview
    -> Document::change -> new guitar track + optional mute on originals
    -> Undo restores the prior score. Source controllers stay on originals.
  This does not join two fragments from the same track.
~~~

## [6] Model files, devices and runtime locations

~~~text
LOCAL PATH KEY (this Windows checkout; installed copies may differ)

REPO     E:/Music transcriber/MT Application
ROOT     E:/Codex/SheetSage2/outputs/SheetSage2    Studio setting: sheetRoot
          |-- LocalScore/                       external Python backend
          |-- LocalScore/results/               default destination
          |-- infer.py                          SheetSage2 CPU entry
          |-- .runtime/python311/               SheetSage2 Python
          |-- .runtime/full-band/               full-band Python + PyTorch
          |-- .runtime/mt3-infer/               YourMT3 inference code
          |-- .runtime/full-band-models/        yourmt3.ckpt lookup
          |-- .runtime/MERT-v2-FullSong/        Python feature model lookup
          +-- .runtime/TabSampler/              offline guitar pipeline
SHARED   E:/Music transcriber/Music AI          sibling, outside Git checkout
YUE      SHARED/runtimes/yue2.cpp               default developer runtime
CACHE    REPO/models -> E:/AI models            local directory junction
RELEASE  REPO/build-merge/Release               shortcut at time of inspection

MODEL / WEIGHTS                             ROLE AND EXECUTION
------------------------------------------  -----------------------------------
CACHE/MERT-v2/model.safetensors             audio features for SheetSage2
CACHE/SheetSage2/model.safetensors          melody, beats, chords, keys, structure
CACHE/YourMT3/yourmt3.ckpt                  instrument events; mt3_infer + PyTorch
CACHE/Demucs/5c90dfd2-34c22ccb.th           stem separation; htdemucs_6s.yaml
CACHE/BasicPitch/nmp.onnx                   guitar note detection for TabSampler
CACHE/open-fret/model.safetensors           T5 string scoring; ~14.4 MB
CACHE/open-fret/tokenizer.json              event and TAB token vocabulary

YUE/MERT-v2-FullSong-Q8_0.gguf              native transcriber companion model
YUE/SheetSage2-Q8_0.gguf                    mt-transcribe.exe --model
YUE/YuE2-3B-Q5_K_M.gguf                     selected arrangement generator
YUE/YuE2-Vae-F32.gguf                       arrangement audio decoder
YUE/YuE2-3B-Q8_0.gguf                       present; not selected by this GUI

CACHE is a storage inventory. Each runtime resolves its own paths. In
particular mt-fret reads RELEASE/open-fret, not the Python environments.

WHICH DEVICE?
  Create score -> exchange.py::vulkan_notation
    |-- mt-transcribe.exe + GGUF files -> Vulkan0 on Radeon 780M
    +-- unavailable / invalid result -> Python notation or supplied folder
  Full-band YourMT3 -> local CPU PyTorch environment (separate stage)
  Auto TAB -> FretEngine -> mt-fret.exe
    |-- Vulkan mode -> device 0, background warm-up, reuse worker
    |-- no usable Vulkan backend -> worker can initialise CPU
    |-- empty reply -> retry CPU; invalid response -> built-in TAB
    +-- CPU mode -> same T5 weights; Built-in -> no T5
  Final fret search, merge, editing and validation -> CPU
  AI Arrangement -> separate render device -> yue-synth.exe
    |-- GPU: YUE/build-vulkan/Release/yue-synth.exe
    +-- CPU: YUE/build/Release/yue-synth.exe

  YuE2 style and creativity affect arrangement audio, not Auto TAB.
  A Vulkan option in one panel does not change the other engines.
  Check the reported device and job log. CPU activity alone proves little.

CONFIGURATION                       OWNER / PURPOSE
----------------------------------  ------------------------------------------
QSettings MT / Editor               Windows user preferences
  sheetRoot, sheetDestination       Studio backend folder and results folder
  tabMaxSpan                        editor span, default 5; saved value can differ
  fretMode                          0 Vulkan / 1 CPU / 2 Built-in
  yueBackend                        independent arrangement device
  recentProjects                    which files Open Recent reopens
MT_PYTHON                           exchange conversion Python, else python / py
MT_YUE2_DIR                         runtime GGUFs and CPU/Vulkan binaries
YUE_DIR                             CMake build path for native workers
OPENAI_API_KEY                      optional AgentPanel access; never log value
~~~

## [7] Windows views, playback, rendering and assistant edits

~~~text
src/gui/                            FILE RESPONSIBILITY (.h declares; .cpp runs)
  MainWindow.h/.cpp                 window, Workspace, menus, tabs, dialogs,
                                    file conversion, track actions, render jobs
  Studio.h/.cpp                     Create score, job settings, worker logs,
                                    results and the Codex CLI assistant
  Tuning.h/.cpp                     instrument, tuning, capo, fret range
  Views.h/.cpp                      Display, Canvas, staff, TAB, roll, neck,
                                    selection, drawing, mouse/key handling
  StaffRhythm.h/.cpp                rhythm layout, note grouping and beams
  NotationPaths.h                   built-in notation glyph paths
  MuseEngraving.h/.cpp              desktop MuseScore engraving and alignment
  Transport.h/.cpp                  clock, MIDI, recording and render playback
  Arrangement.h/.cpp                renderRequest, score/chord preparation
  AgentPanel.h/.cpp                 separate API panel and file edit bridge
  FretEngine.h                      worker lifetime, request, costs and fallback
  Leland.otf / NotationPaths.h      notation resources; see bundled licences
  click.wav / click-accent.wav      metronome sounds
  mt.rc / mt.ico                    Windows icon resources
  README.md / prototype_image.png   design references

PLAYBACK
  Document -> Score.cpp::timeline -> Transport::schedule
    |-- MIDI notes/controllers -> dispatch / advance -> WinMM MIDI_MAPPER
    |-- audition -> short preview of a note
    +-- switchAudio / audioFile -> Qt Multimedia -> recording or render
  Muted tracks, source audio and rendered audio affect what you hear.
  A MIDI edit cannot change an already recorded WAV.

SLIDE AND TIE TRACE
  GP import -> exchange.py::read_gp -> Note.technique = Slide
    |-- Views.cpp::paintTechnique -> drawn slide mark
    |-- Transport::schedule -> pitch wheel, interval clamped to +/-2 semitones
    |   then reset; destination can still receive a separate note-on
    +-- write_gp writes selected effects; no matching slide write in this path
  A tied continuation has different handling from a slide. The Python
  conservative technique detector marks hammer-ons/pull-offs. It does not
  recover a continuous slide contour. Inspect the input events before
  treating every repeated pitch as a bad slide.

AI ARRANGEMENT
  Workspace::arrangeMusic -> Arrangement.cpp::renderRequest -> request.json
  -> selected yue-synth.exe -> render.wav -> performance.wav -> playback
  This creates audio. Open Fret chooses string locations. Neither is the
  instrument classifier responsible for MIDI program numbers.

ASSISTANTS
  Studio -> codex.exe -> src/ScoreEdit.h/.cpp capture / prepare / apply
  AgentPanel -> OpenAI Responses API or context.json / edit.json bridge
             -> validate proposed changes -> Document
  These are separate from local model inference. An assistant request can
  send score context externally. No API key is needed for local Open Fret.

FILES OUT
  Document::save -> Score::json -> QSaveFile -> .mt
  Workspace::convert -> exchange.py::write
    |-- write_midi -> MIDI     |-- write_gp -> GP3/4/5
    |-- write_xml -> MusicXML / MXL
    +-- intermediate XML -> MuseScore Studio 4 -> WAV / MP3 / PDF
  External formats do not all retain the same techniques or editor metadata.
~~~

## [8] Browser demo

~~~text
site/index.html -------------------------> Windows download: MT-Windows-x64.zip
    +-- /demo/ -> src/web/index.html + demo.js
                     |-- storage.js -> IndexedDB, local file handles and downloads
                     |-- @tonejs/midi -> JS conversion to/from score data
                     |-- formats.js + legacy-gp.js -> alphaTab, MusicXML and Guitar Pro
                     |-- playback.js -> Web Audio, SpessaSynth, GeneralUser GS
                     |-- workspace.js -> menus, dialogs, shortcuts and mixer
                     +-- Qt loader -> editor.js + editor.wasm
                             |
                         src/web/main.cpp :: Editor + Editing.h
                             |-- Score::study or loadProject
                             |-- MIDI load -> Track::midi2tab
                             |-- shared Score, Document, Views, StaffRhythm
                             +-- vertical splitter: score/TAB over piano roll

  No desktop Python, WinMM, native GGML workers or MuseScore subprocesses.
  Browser files stay on the device. The browser and Windows merge dialogs
  share MergeTracks.h. See docs/browser-issues.md for verification and limitations.
~~~

## [9] Source tree, builds, tests and deployment

~~~text
REPO/
|-- CMakeLists.txt
|    |-- mt_score    <- src/Score.cpp + Document.cpp + ScoreEdit.cpp
|    |-- EMSCRIPTEN  -> src/web/CMakeLists.txt -> editor -> return
|    |-- mt_editor   <- src/gui/ desktop components [7] + mt_score
|    |-- MTApplication <- src/main.cpp + mt_editor -> MT Application.exe
|    |-- mt_exchange -> copy src/exchange.py beside the executable
|    |-- if YUE_DIR -> src/vulkan/CMakeLists.txt
|    |    |-- events.cpp -> mt-transcribe.exe
|    |    |     includes [EXT] YUE/tools/yue-transcribe.cpp
|    |    |     replaces ABC output with timed notes, beats and labels
|    |    +-- fret.cpp -> mt-fret.exe + RELEASE/open-fret/
|    |          OpenFret.cmake pins the checkpoint and verifies SHA-256
|    |          both workers link the external GGML/Vulkan build
|    +-- if MT_TESTS
|         |-- tests/score_check.cpp -> score_check.exe (data and algorithms)
|         +-- tests/editor_check.cpp -> editor_check.exe (offscreen Qt UI)
|
|-- Setup.bat -> scripts/setup.ps1              Windows setup entry
|-- scripts/
|    |-- configure.cmd -> setup.ps1             configure installation folder
|    |-- setup.ps1                              runtimes, models, paths, setup
|    |-- install.sh                             optional Ubuntu/TabSampler setup
|    |-- package.ps1                            editor and extras archives
|    |-- installer.iss                          Inno Setup installer definition
|    +-- checksums.json / extras.sha256         download integrity checks
|
|-- build-*/                                    generated, independent builds
|    +-- build-merge/Release/                   verified shortcut target folder
|         |-- MT Application.exe + Qt DLLs, plugins, multimedia libraries
|         |-- exchange.py                       live conversion/transcribe bridge
|         |-- mt-fret.exe + open-fret/          neural fingering
|         +-- mt-transcribe.exe                 native notation worker
|-- out/                                        generated packaging stages
|-- src/web/
|    |-- main.cpp / CMakeLists.txt              Qt WebAssembly entry and build
|    |-- demo.js / index.html                   controls, browser APIs and shell
|    |-- package.json / package-lock.json       JS dependency versions
|    +-- package.ps1                            assemble static site/demo/
|-- site/                                       Netlify publish directory
|    |-- index.html / style.css / mt.ico        landing page
|    +-- demo/ + MT-Windows-x64.zip             assembled outputs
|-- netlify.toml                                publish = site
|-- AGENTS.md                                   project and deployment rules
|-- README.md / GUI.md / V1.md                  overview, UI and legacy references
|-- ARCHITECTURE.md / MUSIC_AI.md               earlier architecture and storage
+-- docs/                                       maps, issue logs and demo media

  Build folder names are not version selection. The desktop .lnk target
  and working directory determine which Release files run. Editing src/
  does not change an existing executable. Keep a locked instance running
  and point the shortcut at a separately tested Release when necessary.

  Setup and package contents can differ from this workstation. YUE_DIR
  enables worker targets at build time. MT_YUE2_DIR locates assets at run
  time. A runtime setting cannot add a missing executable to a package.
  setup.ps1 does not supply YUE_DIR on a fresh build-installer configure.
  package.ps1 copies workers conditionally. Check the staged files before
  assuming a fresh installation includes both native workers.

  Browser build: Qt 6.12 wasm_singlethread + Emscripten 5.0.5
    -> build-web -> npm ci --prefix src/web -> src/web/package.ps1
    -> serve site over HTTP -> test /demo/ -> Netlify (see AGENTS.md)
~~~

## [10] Worked troubleshooting traces

~~~text
A. Same pitch, wrong fret
   Check tuning/capo -> pitch -> note.string -> track.fret(pitch,string).
   Example: G#4 (68) = D string 50 + 18 = high E 64 + 4.
   Check locked notes and which strings are still occupied at the attack.
   Check which file opened [3], then compare built-in vs Open Fret [5].
   Span does not distinguish two single notes at different neck positions.

B. A repeated note survives quantisation
   Inspect note IDs -> start()/duration() -> source track -> overlap.
   Different tracks? Merge preview [5]. Same track? Existing merge keeps
   separate attacks. Check ties and technique data before changing timing.
   If only playback sounds wrong, inspect Transport::schedule [7].

C. Generated TAB and exported GP5 disagree
   Record selected output, input mode and actual opened filename.
   Compare backend.py difficulty -> tab_score.py with editor span and mode.
   Check whether the editor opened band-notes.json instead of GP5.
   Save a .mt copy to preserve the editor's assignments before experimenting.

D. GPU appears idle
   Which task? Full-band analysis, T5 scoring and YuE2 rendering are three
   independent jobs. Check the live Release files, backend message and log.
   The GPU can finish before the CPU phrase search or preview finishes.
~~~

## Open the controlling code

| Area | Source files |
| --- | --- |
| Desktop actions | [MainWindow](../src/gui/MainWindow.cpp) / [Studio](../src/gui/Studio.cpp) / [Tuning](../src/gui/Tuning.cpp) |
| Data and edits | [Score fields](../src/Score.h) / [Score algorithms](../src/Score.cpp) / [Document](../src/Document.cpp) |
| Merge and AI fingering | [MergeTracks](../src/MergeTracks.h) / [FretEngine](../src/gui/FretEngine.h) / [T5 worker](../src/vulkan/fret.cpp) |
| Transcription and formats | [Python bridge](../src/exchange.py) / [Native event output](../src/vulkan/events.cpp) |
| Drawing | [Canvas](../src/gui/Views.cpp) / [StaffRhythm](../src/gui/StaffRhythm.cpp) / [MuseEngraving](../src/gui/MuseEngraving.cpp) |
| Sound | [Transport](../src/gui/Transport.cpp) / [Arrangement](../src/gui/Arrangement.cpp) |
| Assistant editing | [ScoreEdit](../src/ScoreEdit.cpp) / [AgentPanel](../src/gui/AgentPanel.cpp) |
| Web | [Qt entry](../src/web/main.cpp) / [Browser code](../src/web/demo.js) |
| Builds | [CMake](../CMakeLists.txt) / [Workers](../src/vulkan/CMakeLists.txt) / [Setup](../scripts/setup.ps1) / [Packaging](../scripts/package.ps1) |
| Verification | [Score tests](../tests/score_check.cpp) / [Editor tests](../tests/editor_check.cpp) |

## Related project notes

- [Guitar fingering issues and regression examples](fingering-issues.md)
- [Track merge logic and limitations](track-merge-issues.md)
- [GPU and CPU measurements and fallback checks](gpu-cpu-issues.md)
- [Project build and deployment instructions](../AGENTS.md)
- [Shared model storage](../MUSIC_AI.md)

Scope: application-owned source, assets, build scripts, important external
entry points and model files. Generated build internals, third-party library
source, dependency caches and user recordings are excluded. Local paths
describe this checkout. A file on disk is not evidence that a job used it.
