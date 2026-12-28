# Browser editor

## 2026-12-28 — Desktop editing in the online editor

The previous web build exposed 12 numeric commands around the shared score and roll. The right panel advertised future AI features. Desktop editing operations including quantisation, instrument setup, alternative fingerings and merging were inaccessible through the browser menus. Reproduce on the old demo by opening the study and looking for Edit, Track, mixer controls or project recovery.

The replacement keeps the shared Qt canvases, Document history, score validation and local file processing. The new web command bridge in src/web/main.cpp and Editing.h uses the desktop tuning presets, merge plan, native fingering, quantisation and repeat timeline. The web target uses the built-in arranger. External desktop workers remain separate. The HTML menus, dialogs and shortcuts live in workspace.js. The piano roll can float within the Qt workspace. Original TAB is protected against automatic refingering.

Storage uses IndexedDB for project snapshots, local handles and mixer settings. File pickers depend on browser support and permission. Save or download an MT file for a permanent copy. Browser storage can be cleared. Attach the original recording again after reopening. Volume, pan and solo belong to the local mixer. The MT score stores track mute.

Playback uses SpessaSynth and the GeneralUser GS bank distributed with alphaTab. Sampling, controller events and selected articulations replace the previous triangle-wave note player. Pitch wheel effects apply to a channel and can affect simultaneous notes. Technique playback is approximate. External audio, instrument banks and desktop sound devices are not embedded in the project.

### Round-trip defect and verification

A synthetic two-voice example had simultaneous 1440- and 240-tick notes and a 480-tick note in voice 2 at tick 480. An early MusicXML export extended the second note to 1440 ticks. Splitting at each endpoint and tying only continued notes fixed this. Explicit rhythmic types for rests and note slices also fixed a GP7 conversion that moved the last study chord from tick 7200 to 8640. The importer uses outgoing ties, as required by Track::joinWrittenTies. Regression tests check independent durations after reopening GP5, GP7 and MusicXML in the editor.

Build with Qt 6.12.0 wasm_singlethread, Emscripten 5.0.5 and the desktop host kit as documented in AGENTS.md. Run npm ci --prefix src/web and ./src/web/package.ps1 after linking completes. Packaging before the WebAssembly linker finished produced an inconsistent pair of files and an Edge startup timeout. Repackaging the completed build fixed it.

Serve site with python -m http.server 8137 --bind 127.0.0.1 --directory site and run python tests/web_editor_check.py. The Playwright check uses a fresh Edge profile. The local Release passed clipboard and undo/redo, bar insertion, stacked effects, track creation and tuning, merge preview and undo, controller and fretboard toggles, floating and redocking, recovery after reload, project download/reopen, direct writing using a browser-private file handle, playback start/stop, live mute, metronome and loop controls, and desktop widths 960, 1024 and 1280. Windows native picker interaction is not automated.

On the built-in study all 24 attacks matched by pitch, start and duration after MIDI, GP3, GP4, GP5, GP7 and MusicXML conversion. PyGuitarPro independently read all three legacy versions with four bars, the edited tempo and 24 notes. These checks are not proof of lossless conversion of arbitrary files. Legacy GP export requires assigned strings, at most seven strings, one voice in GP3/4 or two in GP5, and supported durations. Tempo changes, notation details, expressive timing and effects may be lost in interchange. Use MT for editable originals. Next checks should include third-party scores with complex tuplets, drum parts, tempo changes, ornaments and independent acoustic playback review.

No transcription models, desktop targets, Windows shortcuts or roadmap tasks changed. No directly comparable Astra editor benchmark exists, so musical quality parity is unverified.


### Production verification

[Netlify release 6b32b0cd6c5673e9d597f039](https://6b32b0cd6c5673e9d597f039--mt-score-editor.netlify.app/demo/) replaced the existing demo. All 22 packaged site files matched the production manifest, including the unchanged homepage and Windows download. The full Edge check passed again with `python tests/web_editor_check.py https://mt-score-editor.netlify.app/demo/`. The tested WebAssembly SHA-256 was `6B1190492C06334EBC812EFF338C57B51FE196C14569DB47063307ED035D0A38`.
