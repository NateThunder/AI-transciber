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
Views.cpp draws and edits the linked staff, TAB, piano roll, automation lane and fretboard. Transport.cpp schedules MIDI and plays attached recordings. The shared model and undo history live in ../Score.cpp and ../Document.cpp. MainWindow.cpp launches ../exchange.py with QProcess for saved V1 results and file conversion.
