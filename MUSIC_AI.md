# Music AI

[Open the ASCII architecture and control map](docs/architecture-map.md) for the current model paths, UI controls, processing routes and source files.

[Open the shared Music AI folder](../Music%20AI/). It sits beside the Qt repository at `E:\Music transcriber\Music AI`.

```text
Music transcriber/
|-- MT Application/
|   `-- MUSIC_AI.md
`-- Music AI/
    |-- models/
    |-- runtimes/
    |-- workers/
    `-- ffmpeg/
```

| Model folder | Role |
| --- | --- |
| [MERT-v2](../Music%20AI/models/MERT-v2/) | Encodes audio for SheetSage2 |
| [SheetSage2](../Music%20AI/models/SheetSage2/) | Adapter and decoder weights for melody, chords, beats, key and structure |
| [YourMT3](../Music%20AI/models/YourMT3/) | Detects instrument notes and drum hits |
| [Demucs](../Music%20AI/models/Demucs/) | Separates guitar from a full mix |
| [Basic Pitch](../Music%20AI/models/BasicPitch/) | Detects notes in guitar audio |

The model weights live in [E:\AI models](../../AI%20models/). The application also has a [models folder](models/) linked directly to that central location. The model folders listed above use directory junctions. SheetSage2 uses hard links to the same weight file.

The original V1 model paths also link to the central storage, allowing the existing app to keep using them. Python runtimes, FFmpeg and the TabSampler source remain in V1 and are accessed through the shared Music AI folder.

The [workers folder](../Music%20AI/workers/) is reserved for future integration. The desktop editor now launches the transcription backend and native workers directly.
