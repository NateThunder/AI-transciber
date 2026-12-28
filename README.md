# MT Application

Music notation, guitar TAB and MIDI editing for Windows and desktop browsers.

**[Open the live web editor](https://mt-score-editor.netlify.app/demo/)** · [Current Windows x64 ZIP](https://github.com/NateThunder/AI-transciber/raw/refs/heads/main/site/MT-Windows-x64.zip) · [Web demo ZIP](https://github.com/NateThunder/AI-transciber/raw/refs/heads/main/MT-Web-Demo.zip)

Extract the Windows ZIP before running MT Application.exe. This build uses built-in fingering and excludes optional model weights. The installer links below refer to the separately packaged release.

To host the browser build locally, extract the web ZIP, run `python -m http.server 8080 --bind 127.0.0.1` in the extracted folder and open [the local demo](http://127.0.0.1:8080/demo/). Files stay on your device. See [browser checks and limitations](docs/browser-issues.md).

## Demo

[![MT Application playing a score with guitar TAB and piano roll](docs/demo.gif)](https://cdn.jsdelivr.net/gh/NateThunder/AI-transciber@cd401a9/docs/watch.mp4)

[Watch with sound (1:10)](https://cdn.jsdelivr.net/gh/NateThunder/AI-transciber@cd401a9/docs/watch.mp4) · [Download original MP4](https://raw.githubusercontent.com/NateThunder/AI-transciber/cd401a9/docs/demo.mp4)

See [MT architecture](ARCHITECTURE.md) for score playback and platform support.

## Download and install (Windows)

**[Download MT-Setup.exe](https://github.com/NateThunder/AI-transciber/releases/latest/download/MT-Setup.exe)** for Windows x64, or get the [portable editor ZIP](https://github.com/NateThunder/AI-transciber/releases/latest/download/MT-Portable.zip). Extract the portable ZIP completely before opening MT Application.exe. The portable edition uses locally installed Python and MuseScore for file exchange and rendering.

Run the installer with an internet connection and Windows App Installer (WinGet). Choose the editor folder, then enter a short writable AI folder such as `D:\MT-AI` at the console prompt. Allow at least 25 GB of free space for downloads, extraction and models. Setup downloads and verifies Local Score and YuE2, installs missing dependencies and opens the editor. Rerun Configure MT Application from the Start menu to resume after interruption. AI files are kept separately when uninstalling.

Guitar separation requires Ubuntu on WSL2. Setup asks before enabling it. If Windows requests a reboot, finish Ubuntu initialization and rerun configuration. The editor and other transcription modes can run without WSL. AI Chat requires a separate Codex sign-in.

### Guitar and bass TAB

For a recording of one guitar, open the desktop transcription panel, select **Guitar / bass TAB** under **Create**, leave **Solo guitar** selected and choose **Create score**. Clear **Lead sheet** if you only want TAB. For a band recording choose **Guitar in a mix**. Choose **Bass** for solo bass or **Custom TAB** for manual tuning and arrangement controls. Use **First 30 seconds** for a shorter trial. This option needs the local YourMT3 and Ubuntu TabSampler/Basic Pitch environments. It opens one editable guitar track and keeps the other results available. Leave it unchecked to retain the existing workflow.

The combined mode starts with TabSampler and checks additional attacks against YourMT3 and a more sensitive Basic Pitch pass. It can find extra notes and also introduce false positives. The results folder contains the three raw prediction files and `guitar-evidence.v1.json`. Open the evidence file in MT to regenerate the combined score without running inference again. Use a native MT project to save your edits. See the [comparison and limitations](docs/transcription-issues.md#2026-12-27--phase-2-combined-solo-guitar).

### Build from a clone

Download the [installer branch ZIP](https://github.com/NateThunder/AI-transciber/archive/refs/heads/installer.zip) or clone it and double-click **Setup.bat** in the extracted folder.

```powershell
git clone --branch installer https://github.com/NateThunder/AI-transciber.git
cd AI-transciber
.\Setup.bat
```

Source setup detects or installs build tools and Qt, builds Release, runs both CTest checks and deploys the Qt runtime before configuring AI. For a developer build without AI downloads, run `powershell -ExecutionPolicy Bypass -File scripts/setup.ps1 -BuildOnly`.

### Installed components

- Visual Studio 2022 C++ and Windows SDK, Git, CMake, Ninja, Qt 6.12 MSVC x64 and FFmpeg support the source build.
- MuseScore Studio 4, Python with mido and PyGuitarPro, Node.js and yt-dlp support rendering, exchange and media input.
- Local Score includes separate CPU PyTorch environments for SheetSage2 and YourMT3. The guitar integration uses TabSampler, Demucs and Basic Pitch.
- YuE2 uses GGML with CPU and Vulkan builds, YuE2-3B-Q5_K_M and YuE2-Vae-F32. The development machine uses AMD Radeon 780M and Vulkan SDK 1.4.370.0. Setup checks Vulkan device discovery and sets `MT_YUE2_DIR` and `MT_PYTHON` for the current user.
- Browser development separately uses Qt wasm_singlethread, Emscripten 5.0.5, Node.js/npm and Netlify CLI.

### Requirements

- Windows 64-bit, [Qt 6.12](https://www.qt.io/download) with Widgets, Multimedia and SVG, [CMake](https://cmake.org/download/) 3.21 or newer, and [Visual Studio 2022 C++ build tools](https://visualstudio.microsoft.com/downloads/).
- [MuseScore Studio 4](https://musescore.org/en/download) for standard notation and score rendering.
- [Python](https://www.python.org/downloads/) 3.11 for file exchange. Install MIDI and Guitar Pro support with `python -m pip install mido PyGuitarPro`.
- The separate Local Score installation for audio transcription. See the model setup below.

## Build the Qt app

Open `CMakeLists.txt` in Qt Creator, select the **Qt 6.12 MSVC 2022 64-bit** kit and run. Enable `MT_TESTS` for the score model and Qt interaction checks. Run CTest with the Qt bin directory on PATH.

Alternatively, open a Visual Studio 2022 developer PowerShell and run the following commands, replacing the Qt path with your installation directory:

```powershell
$qt = 'C:\Qt\6.12.0\msvc2022_64'
$env:PATH = "$qt\bin;$env:PATH"
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="$qt" -DMT_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
windeployqt --release 'build\Release\MT Application.exe'
& 'build\Release\MT Application.exe'
```

Keep the executable, Qt runtime files, plugin folders and `exchange.py` together when moving the Release build to another folder. The editor can open and edit existing scores without downloading transcription models.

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

File exchange runs the adjacent `exchange.py` with Python on PATH. MIDI needs `mido` and GP3–5 need `PyGuitarPro`. MusicXML and MXL use the Python standard library. MuseScore Studio 4 is required for standard notation display. It also handles GP and GPX import and renders PDF, WAV and MP3 from written MusicXML. GP3–5 export requires assigned guitar notes and rhythms supported by the target version. For editable timing, per-note locks, automation and complete project state use `.mt`.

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

The Studio transcription panel invokes the separate V1 Local Score Python backend. Inference runs locally after the dependencies and weights have been installed. The approximate download sizes below refer to the weight files used by the existing installation and exclude Python environments and supporting files.

| Model | Download / upstream documentation | Weights | Used for |
| --- | --- | ---: | --- |
| MERT-v2-FullSong | [Hugging Face](https://huggingface.co/m-a-p/MERT-v2-FullSong) | 2.53 GB | Audio encoder required by SheetSage2 |
| SheetSage2 | [Hugging Face](https://huggingface.co/m-a-p/SheetSage2) | 229 MB | Lead sheets with melody, chords, beats, key and structure |
| YourMT3 | [Model and code](https://github.com/mimbres/YourMT3), [checkpoints](https://huggingface.co/spaces/mimbres/YourMT3), [inference wrapper](https://github.com/openmirlab/mt3-infer) | 562 MB | Instrument and drum transcription for full-band scores |
| Demucs (htdemucs_6s) | [GitHub](https://github.com/facebookresearch/demucs) | 55 MB | Guitar stem separation when starting from a full mix |
| Basic Pitch (ONNX) | [GitHub](https://github.com/spotify/basic-pitch) | 230 KB | Polyphonic note detection for guitar transcription |

MERT-v2 and SheetSage2 weights are licensed under [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/). Review each upstream model's license before redistribution or commercial use. Transcriptions are editable estimates, including instrument labels, rhythm and guitar fingering.

### Connect the transcription backend

1. Obtain a working copy of the separate Local Score / SheetSage2 V1 installation, including its `LocalScore/backend.py` and `.runtime` directory. The MT source download does not include that installation. See the [V1 reference](V1.md) for the original workspace.
2. Install or restore the weights and runtime dependencies in the backend's expected layout:

   ```text
   SheetSage2/
     model.safetensors
     LocalScore/backend.py
     .runtime/
       python311/python.exe
       MERT-v2-FullSong/
       full-band/Scripts/python.exe
       full-band-models/yourmt3.ckpt
       TabSampler/
   ```

   Download the MERT and SheetSage2 model snapshots from the links above, retaining their configuration and model code. The full-band environment also requires the `mt3-infer` integration and a compatible YourMT3 checkpoint. Guitar-score generation requires the configured [TabSampler](https://github.com/Afillex/TabSampler) offline WSL environments, Demucs and Basic Pitch. The upstream model downloads alone do not provide the Local Score integration or its runtime setup.
3. Start MT Application, open **View → Studio**, select **Locate SheetSage2** and choose the backend's root directory. Select an audio file, choose the desired score outputs and click **Create score**.

On the development workstation, the weights are shared via `../Music AI/models/` and the repo's ignored `models/` junction points to `E:\AI models`. See [Music AI](MUSIC_AI.md) for the local folder layout.

| Dependency | Used for |
| --- | --- |
| Python 3.11 runtime and separate full-band Python environment with PyTorch | Local model inference using the existing V1 environments |
| FFmpeg | Audio decoding and conversion |
| yt-dlp | Downloading audio from YouTube links |
| TabSampler and its Ubuntu WSL environments | V1 guitar tablature generation |
| MuseScore Studio 4 | Standard notation display, score conversion and rendering |
| Guitar Pro (optional) | Opening exported tablature |

See [V1 reference](V1.md) for the original project, earlier research and reusable Python code.

Edit the interface in [src/gui](src/gui/README.md).

See [GUI design](GUI.md) for the approved workspace layout and planned interactions.
