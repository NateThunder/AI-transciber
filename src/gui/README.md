# GUI editing

Edit the desktop interface in this folder. CMake compiles it into MT Application.

See the [GUI design](../../GUI.md) for the full specification.

- MainWindow.h declares the application window.
- MainWindow.cpp builds the window and its controls.
- ../main.cpp starts the application.

The approved visual reference is the user's Local Score screenshot.

```text
Transport / Transcribe / Tempo / Developer mode
---------------------------------------------------
Project explorer | Score, Piano Roll, Mixer | Assistant
                 | Score and TAB           | Developer
                 | Audio waveform          | console
                 | Guitar fretboard        |
---------------------------------------------------
Save status / Undo / Redo / Synchronisation
```

Use charcoal panels, amber controls, a cream notation canvas and resizable panels.
The current implementation is the starter window. The full reference layout is a future implementation.

GUI controls will call the project engine and launch Python transcription through QProcess. Keep model loading and musical processing in their corresponding modules as those are introduced.
