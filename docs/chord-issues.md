# Chord symbol issues

## 2026-12-27 — GP5 chord text missing above Score + TAB (resolved)

Open You_Send_Me_Russell_Malone.gp5 in Score + TAB. Bars 1–6 lacked the chord names shown above the staff in Guitar Pro. The file contains 72 beat text labels and no dedicated chord objects. src/exchange.py previously read only chord objects. It now accepts chord-shaped beat text as a fallback, prioritising explicit chord entries. src/gui/Views.cpp places symbols at the top of each row to clear high beams.

Verified all 72 names and ticks against PyGuitarPro and visually checked bars 1–6 in the Release editor preview with Windows fonts. Without QT_QPA_FONTDIR the offscreen preview omitted all ordinary text. tests/gp_effects_check.py covers altered chords and ignores A Theme. GP5 checks and Release score, editor and jazz tests passed. Earlier MT saves lack the skipped data and require reimport from GP5. Ambiguous single-letter text can be interpreted as a chord.

### 2026-12-27 — Clipping after MuseScore finishes engraving (resolved)

Reopen the same GP5 in Score + TAB and wait for engraving. Emaj9 lost its upper half above high beams in bars 2, 4 and 6. The earlier check captured the built-in renderer. MuseEngraving.cpp sent labels as staff text to MuseScore, which could position them outside the cropped SVG. The preview now leaves labels to Views.cpp, which reserves 26 units above the staff and aligns each label to its engraved beat. File export is unchanged.

Verified complete Emaj9 labels in all three bars in the engraved preview. The first editor checks used stale click heights and assumed the GP5 opened with the study's E4. tests/editor_check.cpp now accounts for the additional margin and checks that voicing on the study only. Release score, editor, jazz and GP5 checks passed, as did MT_TEST_MUSESCORE runs on the study and original GP5.
