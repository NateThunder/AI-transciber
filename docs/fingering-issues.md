# MT Application guitar TAB fingering issues

Recorded 26 December 2026 for the Windows desktop build in `build-phrase`. This log covers reports from the Russell Malone transcription and related screenshot examples. The examples assume standard six-string tuning with no capo. String names run from low E to high E unless stated otherwise.

## Current assessment

The main unresolved issue is **choosing between pitch-equivalent fingerings that both satisfy the span limit**. The latest example is the clearest test case. The player prefers a compact third-position opening, then a shift later in the phrase. A large shift can be intentional. The goal is to choose a useful place to shift, with no blanket movement limit or genre preset.

The exact live score was not replayed during this review. Screenshots show string choices, but they do not establish every note duration, lock, engine setting or candidate score. The earlier explanation that the engine moved to seventh position too early is a hypothesis.

## 1. Extreme simultaneous stretch

**Reported** — The original chord read 2, 5, 13, 16, 18, 2 from high E to low E. Its fretted notes span 16 frets.

**Verified cause in the original optimiser** — Each note was scored against a previous hand position. Instrument fret limits and string availability did not impose a maximum distance between the lowest and highest fretted notes.

**Changed** — Max fret span is available under TAB settings and F2 → Editing tools → Edit. The default is 5. The saved setting observed during troubleshooting was 6. Changing it alone does not rewrite the open track. Click Auto TAB to apply it.

The span is the highest held fret minus the lowest held fret, excluding open strings. Frets 2 and 7 fit a limit of 5. Frets 2 and 8 exceed it. Ringing fretted notes count while their score durations overlap.

**Remaining risk** — Arrangement can move notes by an octave or remove notes when it cannot fit a voicing. Explicit regeneration asks before applying those changes. Generated TAB can also make these changes in Exact mode. A span check alone cannot guarantee comfortable fingering or preserve every voice.

## 2. Unnecessary jump to fret 18

**Reported** — In bar 4, a low-position chord was followed by two quick notes at fret 18. The next bar began higher up the neck.

| Pitch | Reported TAB | Equivalent alternative |
| --- | --- | --- |
| G♯4 | D string, fret 18 | High E string, fret 4 |
| D♯4 | A string, fret 18 | B string, fret 4 |

**Changed** — Open Fret scores alternatives in context. The phrase search retains several paths across successive attacks and considers sustained strings, hand movement, string crossings and familiar grips.

**Verified** — The reduced regression example picked fret 4 twice on both CPU and Vulkan, preserving pitch and onset. The original optimiser also favours low frets in simple cases. This test does not establish why the full passage originally chose fret 18. Check actual note overlaps, available strings and the route used to open the score.

## 3. Third position versus eighth position

**Open — player-provided correction.** C and G sound together. D♯ follows.

| Sounding pitch | Application | Player's edit |
| --- | --- | --- |
| C3 | Low E, fret 8 | A, fret 3 |
| G3 | Open G | Open G |
| D♯4 | G, fret 8 | B, fret 4 |

Both versions preserve all three pitches. The edit puts the bass one string closer to the open G and leaves G available when D♯ begins. Whether G should continue ringing depends on its written duration and the player's intent.

**Why the span control permits both** — At the opening attack only C is fretted, so the measured span is zero in both versions. If C continues through D♯, the respective spans are zero and one. If C has ended, each later single note also has zero span. The distance across strings and the timing of a position change are separate concerns.

**Potential causes to check**

- The next visible group sits around frets 7–9. Staying near fret 8 may reduce the search's movement cost. No candidate trace confirms this yet.
- The familiar-grip bonus requires at least three sounding notes. It cannot favour the opening two-note shape on its own.
- The search scores some melodic string crossings, but does not directly reward compact spacing between bass and melody in this opening dyad.
- The engine reserves G only for its recorded duration. If G overlaps D♯ in the actual score and both are assigned to G, investigate occupancy or the active processing route.

**Acceptance check** — With the player's actual timing and surrounding bars, compare both paths. Prefer A3 plus open G followed by B4 when musically equivalent and feasible. Here A3 and B4 mean string and fret. Preserve pitch, onset, duration and the later chord. Also test a passage where staying high is preferable, so this example does not become a blanket low-fret rule.

## 4. Processing routes and hidden fallbacks

See [GPU and CPU troubleshooting](gpu-cpu-issues.md) for device verification, startup delays, measured timings and fallback checks.

| Condition | Current behaviour |
| --- | --- |
| Reopen a result through Recent Projects | The normal open call has no span argument. It can skip the generated-TAB arrangement pass. The player confirmed using Auto TAB, so reopening alone does not explain the latest report. |
| Any locked note on the current track | Auto TAB uses the older optimiser for the entire track and reports that locks must be released to apply span. Even a distant lock can affect the passage. |
| Unsupported tuning, partial capo mask, more than six strings or unavailable model | The app can use built-in arrangement. The phrase search itself only runs on six strings. |
| GPU worker fails to respond | Vulkan mode retries on CPU. If inference fails, built-in arrangement remains available. |
| Open Fret selected | The model scores alternatives against a draft TAB prefix. MT combines bounded model penalties with its own costs. A running GPU worker does not prove which choice won. |

## 5. What remains to verify

1. Preserve a copy of the player's original passage and edited version, including preceding and following bars. Record tuning, capo, span, locks, written note ends and actual backend. Avoid overwriting the working score.
2. Compare the same input through Auto TAB with Open Fret Vulkan, Open Fret CPU and Built-in. Repeat after reopening. Check whether any route changes pitches or timing.
3. Add a diagnostic trace for the two paths in issue 3. Record model preference, fret cost, movement, crossings, active strings, grip bonus and where a path was discarded. The current search retains at most 48 paths.
4. Add a regression for the exact third-position correction, with separate cases for G ending before D♯ and G sustaining through it. Keep tests for intentional shifts, locks and repeated regeneration.
5. Review the finger-count approximation. The current barre estimate and four-finger penalty do not assign individual fingers or prove a shape is playable. Movement uses musical ticks and rests, without converting tempo to elapsed time.

## Evidence and code

The last Release build passed the score and editor suites. Coverage includes the span boundary, open strings, held notes, a familiar Amaj7 grip, position preparation and the reduced fret-18 example. The latest player correction remains unverified. The earlier warm 100-note synthetic benchmark measured about 33–34 ms on Radeon 780M Vulkan and 77–79 ms on CPU for model scoring only. It did not measure fingering quality or full-song performance.

- [Score search and span repair](../src/Score.cpp) — `phraseFingering`, `familiarGrip`, `Track::arrangeTab`, `Track::optimise`
- [Open and Auto TAB routes](../src/gui/MainWindow.cpp) — `Workspace::open`, `Workspace::regenerateTab`
- [Model integration and fallback](../src/gui/FretEngine.h) and [native scoring worker](../src/vulkan/fret.cpp)
- [Score regression tests](../tests/score_check.cpp) and [editor regression tests](../tests/editor_check.cpp)

## 2026-12-27 — MIDI2Tab engine and original TAB protection

Import guitar MIDI or AI note events, or run Regenerate TAB. Previously MIDI used Track::optimise directly and regeneration could rewrite imported TAB because most GP notes were unlocked. The requested default is the playable-sequence approach from https://github.com/stephenmthomas/midi2tab/blob/main/index.html.

Score.cpp and Score.h now score equal-tick attacks with span, highest fret, fret sum and centre movement weights 8, 2, 0.2 and 4. The bounded search retains up to 96 states per note, including sustained strings, and respects locks and the configured span. Unassignable pitches remain in the score. This differs from exhaustive chord enumeration and may miss a playable path. Studio.cpp, FretEngine.h and MainWindow.cpp default to MIDI2Tab and retain prior choices. Merge keeps its original repair path. Any imported TAB protects the entire file, including after saving. Older projects with assigned strings are conservatively protected. Reading the missing JSON key with operator[] initially defeated that check. Using value() fixed it.

Release build-phrase passed score, editor and jazz. tests/score_check.cpp covers 64 then 69, locked overlap, zero span, impossible pitch and legacy project round trips. tests/editor_check.cpp verifies default selection and protected versus unprotected regeneration. The second-row click now accounts for chord label space. Browser MIDI routing changed in src/web/main.cpp but was not built or published. Real-song preference and the earlier reported phrase remain open.

Follow-up on 2026-12-27 — Moved Track::midi2tab unchanged into src/midi2tab.cpp and registered it in the shared mt_score CMake target. Score.h retains the declaration. Release build-phrase passed score, editor and jazz after extraction.
