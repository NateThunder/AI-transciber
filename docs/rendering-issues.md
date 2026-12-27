# Rendering issues

## 2026-12-27 — Initial staff and TAB layout flashes (open)

Reported old view appearing before the new one. Expected a single stable layout. Candidate reproduction on desktop with MuseScore Studio 4 installed and staff plus TAB visible — open a guitar project or change the viewport width and watch the first paint. Exact trigger unconfirmed.

Source inspection confirms src/gui/Views.cpp draws built-in notation and positions TAB before engraving is ready. src/gui/MuseEngraving.cpp resets incompatible layouts and waits 550 ms before launching conversion. Compatible edits can retain previous engraving. No runtime reproduction or regression tests yet. Confirm which transition the user sees.
