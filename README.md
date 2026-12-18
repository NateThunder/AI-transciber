# MT Application

Windows desktop music editor in C++20 and Qt 6 Widgets.

## Build the Qt app

Install Qt 6.12 with Qt Widgets, CMake 3.21 or newer, and the Visual Studio 2022 C++ build tools. Open `CMakeLists.txt` in Qt Creator, select the **Qt 6.12 MSVC 2022 64-bit** kit and run.

The starter opens a window. The next milestone is the score and TAB workspace.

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
