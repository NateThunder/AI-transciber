# Rendering issues

## 2026-12-27 — Initial staff and TAB layout flashes (open)

Reported old view appearing before the new one. Expected a single stable layout. Candidate reproduction on desktop with MuseScore Studio 4 installed and staff plus TAB visible — open a guitar project or change the viewport width and watch the first paint. Exact trigger unconfirmed.

Source inspection confirms src/gui/Views.cpp draws built-in notation and positions TAB before engraving is ready. src/gui/MuseEngraving.cpp resets incompatible layouts and waits 550 ms before launching conversion. Compatible edits can retain previous engraving. No runtime reproduction or regression tests yet. Confirm which transition the user sees.

### 2026-12-28 — Flat transport tempo field

The desktop toolbar BPM field showed raised native spin buttons. The requested reference used a flat dark field with a fine rounded outline. MainWindow.cpp now paints the tempo frame and chevrons using Qt spin-button hit regions. Other fields retain their styles. Restored UTF-8 punctuation in existing labels affected by the previous edit.

Verified build-phrase Release with all three CTests passing. Set MT_TEMPO_PREVIEW to a PNG path and run the editor test offscreen with QT_QPA_FONTDIR pointing to Windows Fonts. Inspected the 120 bpm capture and confirmed flat controls, visible text and both chevrons. Verified desktop shortcut target, working directory and executable hash. Native Windows scaling was not visually checked.

### 2026-12-28 — Flat number and dropdown controls

Instrument and tuning still showed raised arrow buttons after the BPM change. Open the dialog and inspect string count, capo, fret limits and string pitches. Replaced the BPM-specific painter with shared desktop QAbstractSpinBox and QComboBox styling in MainWindow.cpp and embedded two SVG chevrons via CMakeLists.txt. Native controls retain their input handling.

Release build-phrase passed 3/3 CTests. Verified the shortcut path, working directory and executable hash. The older build-merge process was running, so the idle shortcut build was reused. Inspected offscreen editor_check captures from MT_TUNING_PREVIEW and MT_TEMPO_PREVIEW. Both showed flat arrows and readable values. Native Windows display scaling remains unchecked.
