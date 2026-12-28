# Agent instructions

## Astra 6.3 quality standard

At the start of every agent iteration, including each correction pass and final review, ask **“What would Astra 6.3 do?”** The goal across all phases is to match or exceed Astra 6.3 on the same musical task.

1. **Before changing anything**, consult the [documented Astra workflow](<tools used.md>) and the relevant evidence. Identify what Astra checked, what the current system misses and how to test the difference. Label any inferred approach as a hypothesis.
2. **When reviewing a passage**, compare competing interpretations against the recording. Check the attack, what continues ringing, nearby notes and playable fingerings. Revisit ambiguous passages in context and preserve uncertain alternatives.
3. **After each change**, compare the system with its previous version and, where available, Astra’s independent result. Use the same recording, time window, output type, reference and scoring rules. Keep source-time measurements separate from written GP5 timing. Check missed and extra notes, repeats, releases, timing and playability as relevant. Investigate regressions even when the overall score improves.
4. **Before reporting completion**, record the comparison, remaining gaps and next test in the relevant issue log. State which measures match, exceed or fall short of Astra. If no comparable Astra result exists, report the comparison as unverified. Keep roadmap completion and measured quality separate.

### Source check on every guitar transcription pass

Alongside the Astra question, ask **“Is this actually guitar?”** Review the passage first, then each disputed event before accepting or revising a note. Repeat the check at final review.

- **Solo guitar.** Consider speech, singing, breathing, other instruments and room noise. Compare the attack, pitch stability, harmonics and decay with nearby guitar playing and the local noise floor. Distinguish a new pluck from a ringing partial, a string squeak or a body tap.
- **Voice to guitar.** Pitched speech and singing are intentional inputs. Check whether the sound supports a musical pitch. Preserve the voice even when it clearly comes from a person.
- **When uncertain**, keep the candidate and record its source time, likely source, competing explanation and evidence. A short duration, a model label or a weak fundamental alone cannot rule out a quiet pluck, harmonic or muted stroke.
- **When checking results**, trace suspect events through the accepted notes, exported MIDI and final TAB separately. Measure false detections and genuine guitar attacks lost. Use the [Bossa Nova introduction](docs/transcription-issues.md#voice-to-guitar-recording-type) as a review example, never as a fixed cutoff.

## Guitar transcription roadmap

**Overall progress — 50% (16/32 tasks verified, 4/9 phases complete)**

When the next step or intended behaviour is unclear, consult `C:\Users\NSome\OneDrive\Coding\GUITAR_TRANSCRIPTION version 2.md`, starting with “Editor implementation plan”. Compare its assumptions with the current code and [transcription audit](docs/transcription-audit-2026-12-26.md). The guide's hand-authored scores are examples, not verified automatic results.

- Before working on a task, check the current implementation, tests and issue history for work already done. Verify existing behaviour before deciding what still needs changing.
- Mark a task `[x]` only after its checks pass and any required build and deployment below succeed. Record the date and a link to the verification evidence beside the task. Leave partial or blocked tasks unchecked and note what remains. Reopen failed tasks if a regression is confirmed.
- Update the markers whenever tasks are added, removed, completed or reopened. Give each task equal weight. For each phase and for the full roadmap, divide verified tasks by total tasks in that scope and round to the nearest whole percent. Count a phase as complete only when all its tasks pass.
- Tell the user when each task is done, what passed, the updated phase and overall percentages, and what remains. Explicitly announce phase completion and completion of the full roadmap.

### Martin Taylor teaching and benchmark references

For Phases 3–8, consult the relevant lessons in `C:\Users\NSome\Downloads\99650MEB\The Martin Taylor Guitar Method\TheMartinTaylorGuitarMethod.pdf` alongside the 38 numbered MP3s in the same folder. Use the explanations to propose musical rules and the paired examples to test them.

- Match each musical excerpt by track number, printed example number and PDF page. Separate narration, count-ins and tuning from played examples. Check any extracted TAB against the scanned page and align it to the recording. Record performance differences and uncertain labels. Accept alternative playable fingerings unless the actual string choice is verified.
- **Phase 3.** Use tracks 08–14 and 16–23 to test independent bass and melody attacks, sustained notes and repeated plucks. Use tracks 26–28 to distinguish played harmonics from overtones.
- **Phase 4.** Study turnarounds, tenths and bass construction on tracks 04–06, 08–14 and 16–23. Test whether candidate fingerings let one voice ring while another moves.
- **Phase 5.** Use tracks 20–23 and 30–36 to check swing, offbeat chord attacks, independent releases and the difference between written and performed timing.
- **Phase 6.** Use tracks 24–28 to test thumb upstrokes and artificial harmonics. Score technique recognition only where the action is known.
- **Phases 7–8.** Use the arrangement variations on tracks 30–36 to test whether suggestions preserve intentional differences. Keep inferred rules separate from confirmed musician corrections.

Use musical context to rank physically playable interpretations supported by the audio. Never invent or suppress a note solely because it fits a familiar pattern. Keep related variations in the same evaluation split. Reserve track 37 as a full-performance test before tuning on other examples. Compare against the existing baseline on identical inputs and document both gains and regressions in [the transcription log](docs/transcription-issues.md). Keep the book, recordings and extracted musical material local and outside Git.

### Phase 1 and 2 quality checks

Track implementation and measured quality separately. The percentages on the roadmap count verified tasks. The [27 December refinement](docs/transcription-issues.md#2026-12-27--phase-1-and-2-refinement) records the accuracy measurements and reproduction commands.

| Phase | Latest evidence | Quality work still open |
| --- | --- | --- |
| 1 | 38/38 GP5 attack and tie round trips passed. 12 recordings have repeatable comparison data. | Expand to at least 20 diverse performances with musician-verified timings and pitches. Check additional supported GP5 effects and releases. |
| 2 | 71 fewer unmatched detections, all 2,237 prior matches retained. Fresh tenths studies scored 92.31% F1 on 48 attacks. | Proposed quality targets are ≥95% F1, ≥96% precision, ≥95% recall, median onset error ≤15 ms and release error ≤50 ms on independently checked material. These remain unmet. |

Run the frozen suite before and after ensemble changes. Investigate lost matches or lower F1 per recording. Report the default and pilot separately. Keep 08–09 with their family as regression material after this first test. Do not reuse any measured example as an unseen test. Exclude unknown reference releases from release metrics.

### Phase 1 — Benchmark and preserve note data · 100%

- [x] Establish a repeatable baseline on manually checked excerpts. Record note precision, recall and F1 using one-to-one pitch matches within 50 ms, onset and release errors, octave errors, impossible fingerings and corrections per minute. Verified 2026-12-27 in the [benchmark report](docs/transcription-issues.md#2026-12-27--phase-1-benchmark). Corrections/min use a defined attack-edit count. Human effort was not timed.
- [x] Verify ordinary, natural and artificial harmonic versions of A4 through GP5 import, project save and reopen, TAB, playback and GP5/MIDI export. Check sounding pitch, physical action, locks, let-ring, independent releases and ties without extra attacks. Test legacy projects. Verified 2026-12-27 in the [round-trip report](docs/transcription-issues.md#2026-12-27--gp5-harmonic-pitches-and-tied-releases).

### Phase 2 — Combine transcription models · 100%

- [x] Align TabSampler, YourMT3 and Basic Pitch candidates to the source recording. Retain model, original timing, pitch, velocity and available string evidence. Verify alignment at the start, window boundaries and end. Verified 2026-12-27 in the [alignment report](docs/transcription-issues.md#alignment-and-retained-evidence).
- [x] Reconcile competing detections before quantisation and fingering. Compare duplicate and missed attacks against the baseline, including genuine fast repeats, unisons and missing passages. Verified 2026-12-27 in the [combined benchmark](docs/transcription-issues.md#reconciliation-and-benchmark). Precision and releases still need work.

### Phase 3 — Acoustic verification and correction · 100%

Reopened and completed 2026-12-28. All six tasks passed. The [iterative review](docs/transcription-issues.md#phase-3-iterative-acoustic-review) removed 11 more unmatched detections across 18 recordings without losing a match. Danny Boy reached 89.49% F1 against Astra’s 94.40%. Missed repeats and real harmonic release errors remain open quality issues. The [native spectrum benchmark](docs/transcription-issues.md#phase-3-native-spectrum-verification) reduced unmatched detections from 737 to 683 across 16 recordings without losing a match. Missed notes and release errors were unchanged. The separate [Danny Boy pilot](<tools used.md>) improved pooled F1 on three withheld recordings but added four misses.

Use the tested desktop Release with `--release` when running `guitar_suite.py`. Treat the 16 recordings as regression material. Report per-recording gains and losses, and use separate, independently checked passages to evaluate new rules. Keep Phase 3 automatic and local. Phase 4 handles string assignments, Phase 5 written durations, Phase 7 optional AI review and Phase 8 learning from corrections.

- [x] **3.1 Multi-resolution spectral analysis.** Measure attack flux with short windows and pitch energy with long windows. Verified 2026-12-28 against the [original Astra measurements](docs/transcription-issues.md#phase-3-native-spectrum-verification), including comparison peaks, ranked pitches and passage inspections.
- [x] **3.2 Initial attack, sustain, gap and release checks.** Test a ringing bass overtone, a deliberate octave dyad and a delayed octave pluck. Recheck gaps and disputed releases, retain alternatives and cache evidence. Verified 2026-12-28 in the [octave checks](docs/transcription-issues.md#phase-3-attack-and-octave-checks) and [evaluation report](docs/transcription-issues.md#phase-3-evaluation). Real release and merge labels are estimates.
- [x] **3.3 Overtone rejection and repeated plucks.** Distinguish a ringing partial from an independently plucked note using changes in the fundamental and its harmonics. Test quiet and fast repeats, unisons, octave dyads and delayed plucks. Measure false attacks, missed repeats and false merges against 3.2. Verify that fewer extras do not come at the expense of genuine attacks. Verified 2026-12-28 in the [3.3 report](docs/transcription-issues.md#33-overtone-rejection-and-repeated-plucks).
- [x] **3.4 Independent note decay and releases.** Track bass, inner voices and melody separately through overlapping notes. Use reliable string evidence to distinguish damping, re-plucking and continued ringing. Test let-ring, string reuse and harmonics. Compare median and 95th-percentile absolute release errors on the same matched notes with known releases. Keep uncertain endings available for review. Verified 2026-12-28 in the [3.4 report](docs/transcription-issues.md#34-independent-decay-and-releases).
- [x] **3.5 Automatic passage reanalysis.** Flag detector disagreements, unexplained gaps and uncertain attacks or releases. Reanalyse each passage with surrounding audio, sustained voices and nearby phrase patterns. Record the evidence for each alternative. Test passages across window boundaries and confirm that context alone cannot add or remove notes or change unrelated passages. Verified 2026-12-28 in the [3.5 report](docs/transcription-issues.md#35-passage-reanalysis).
- [x] **3.6 Iterative acoustic correction.** Recheck proposed changes against the audio after each pass. Preserve original candidates, locked notes and a reversible decision history. Stop when stable or at a documented pass limit. Test convergence, conflicting reversals and rollback. Benchmark each pass against the previous pass and the 3.2 baseline for precision, recall, F1, repeats, merges, release errors and runtime. Investigate regressions before enabling changes by default. Verified 2026-12-28 in the [3.6 report](docs/transcription-issues.md#36-iteration-and-rollback).

### Phase 3B — Advanced acoustic verification · 33%

Prioritise duration and repeated plucks before Phase 5. Tasks 3B.1 and 3B.2 reuse the completed Phase 3 checks. The expanded denominator counts each listed task once. Apply the Astra comparison and source check above to each task. Record per-recording results, regressions, fallback and deployment in the transcription log.

- [x] **3B.1 Multi-resolution spectral analysis.** Verified 2026-12-28 in [Phase 3](docs/transcription-issues.md#phase-3-evaluation).
- [x] **3B.2 Harmonic energy tracking.** Verified 2026-12-28 in the [partial and re-pluck tests](docs/transcription-issues.md#33-overtone-rejection-and-repeated-plucks).
- [x] **3B.3 Independent decay analysis.** Fit per-harmonic decay, resolve overlapping voices, track masking and test damping, independent holds, repeated attacks, locks and rollback. See [implementation and checks](docs/transcription-issues.md#independent-decay-tracker). Verified and deployed 2026-12-28. Real-recording metrics unchanged.
- [x] **3B.4 Repeated plucks.** Separate false retriggers, genuine quiet repeats and unisons. Count false repeats separately from missed ones. Verified and deployed 2026-12-28 in the [repeated pluck checks](docs/transcription-issues.md#repeated-pluck-checks). Recording counts unchanged.
- [ ] **3B.5 Musical context.** Compare alternatives across voices and phrase boundaries without creating attacks from rhythm alone.
- [ ] **3B.6 Continuous vibration tracking.** Follow long rings across blocks, masking, pitch drift and recovery. Verify against known stops.
- [ ] **3B.7 Predicted decay subtraction.** Measure residual attacks after subtracting predicted sustain. Protect quiet notes.
- [ ] **3B.8 Competing acoustic reconstructions.** Compare sustain, damping, new pluck, overtone and interference against the same audio.
- [ ] **3B.9 Joint fingering and duration optimisation.** Compare alternative string assignments before shortening notes. Preserve locks and let-ring.
- [ ] **3B.10 Iterative acoustic correction.** Refit revised neighbours, verify convergence and rollback, measure gains per pass.
- [ ] **3B.11 End-to-end error tracing.** Trace the same attack and release through detection, MIDI, written TAB, playback and export.
- [ ] **3B.12 Independent evaluation.** Use separately checked recordings. Target median and p95 release errors below 50 and 200 ms, 80% fewer false repeats, at least 95% genuine repeat recall and no loss of attack F1. Establish the baseline before claiming gains.

### Phase 4 — Improve MIDI2Tab playability · 100%

- [x] Extend phrase search for hand reach, feasible barres, movement time and voice continuity. Test held strings, locks, partial capos, seven-string tuning and the open cases in [the fingering log](docs/fingering-issues.md). Verified 2026-12-28 in the [phrase search checks and comparison](docs/fingering-issues.md#phase-4-phrase-search).
- [x] Preview alternative fingerings for a selection. Verify boundary holds, protected TAB, undo and explicit reporting of impossible assignments without losing notes. Verified 2026-12-28 in the [preview and deployment report](docs/fingering-issues.md#phase-4-selection-preview).

### Phase 5 — Separate performance timing from notation · 0%

- [ ] Preserve performed attacks and releases using the tempo map, offsets and gates while choosing readable written rhythms. Test rubato, swing, compound metre and rolled chords.
- [ ] Compare reopened scores and exported GP5/MIDI with the performance timeline. Verify independent bass and melody durations, pluck order and ties across bars.

### Phase 6 — Recognise guitar techniques and ornaments · 0%

- [ ] Distinguish plucks, hammer-ons, pull-offs, slides, harmonics and percussive attacks on labelled examples. Report ambiguous actions and measure accuracy where the technique is known.
- [ ] Verify fingerstyle and flamenco ornaments through editing, playback and export. Preserve intended pitches and timing and flag unsupported representations.

### Phase 7 — Add AI-assisted listening and correction · 0%

- [ ] Offer optional review of selected audio alongside candidate evidence. Compare proposed corrections with human judgements on held-out clips and record uncertain cases.
- [ ] Preview, accept, reject and undo suggestions. Verify that stale suggestions fail safely, locked notes survive and declining review leaves the score unchanged.

### Phase 8 — Learn from musician corrections · 0%

- [ ] Record confirmed corrections with their original candidates and musical context. Verify that rejected or undone suggestions do not become accepted examples.
- [ ] Compare correction-informed results with the baseline on separate recordings. Report accuracy and corrections per minute, check for regressions and verify that the previous behaviour can be restored.

## Issue and resolution history

- When investigating or fixing an issue, read the relevant history in `docs/` first. Update [the guitar fingering log](docs/fingering-issues.md) for TAB fingering issues. For other areas, use the matching issue log or create `docs/<area>-issues.md`.
- Record the date, symptoms, expected behaviour, reproduction steps and relevant settings or examples. Distinguish confirmed causes from hypotheses.
- Update the same entry as work progresses. Explain what changed, why it worked, which files were involved and how the fix was verified. Include regression test results, unsuccessful approaches worth remembering and any remaining limitations.
- Keep unresolved issues open. If only a simplified example passed, state what still needs checking against the original report. Mark an issue resolved only after verifying the reported behaviour. Preserve earlier findings if it recurs.

## Browser demo

- Maintain one C++20 and Qt Widgets codebase with Windows and Qt WebAssembly targets. Share the score model, editing commands, score and TAB canvas and piano roll. Show the resizable piano roll below the score in the demo.
- Use the single-threaded Qt WebAssembly kit with its matching Emscripten version. Keep Windows MIDI, MuseScore subprocesses, Python and local transcription in the desktop target. Use the built-in notation renderer, Web Audio and browser file APIs for the demo.
- Keep the demo free and account-free. Support the built-in study, local project downloads and reopening, MIDI import and export, editing and playback. Keep user files on the device.
- Build and test the demo in a browser before publishing it under /demo/ alongside the Windows download on Netlify.
- From an activated Emscripten 5.0.5 shell, configure with the Qt 6.12 wasm_singlethread kit's `qt-cmake -S . -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release` and set QT_HOST_PATH to the desktop Qt kit. Run `cmake --build build-web`, `npm ci --prefix src/web` and `./src/web/package.ps1` from the repository root. Serve `site` over HTTP for local testing. Publish the assembled directory with `netlify deploy --dir site --no-build --prod`.

## Desktop application updates

- After every change affecting MT Application, build the latest Release version and run the relevant regression tests.
- Deploy the tested executable and its required runtime files, resources and scripts to the build used by the existing `MT Application` desktop shortcut.
- Alternate desktop Release builds between `build-merge` and `build-phrase`. Reuse the inactive directory and switch the existing shortcut only after testing succeeds. Never create a build folder per feature or overwrite a running build. If both are in use, ask the user to free one. Preserve running sessions and unsaved work.
- Keep `build-web`, `build-installer`, `build-vk` and `build-vulkan-mt` separate for their dedicated tasks. Keep saved projects and reusable test fixtures outside build folders.
- Verify that the shortcut target, working directory and executable match the latest tested build before reporting the task complete.
- Tell the user that the desktop application is updated. If an older instance is still running, tell them to reopen MT Application using the desktop shortcut.
- If building, testing or deployment fails, report the specific failure and which version the shortcut currently opens.

## One-click Windows setup requirements

- Install or detect Git, Visual Studio 2022 C++ tools and Windows SDK, CMake, Ninja, Qt 6.12 MSVC 2022 x64 (Widgets, Multimedia, SVG, Network and Test), MuseScore Studio 4, FFmpeg and Python with mido and PyGuitarPro.
- Include the complete Local Score transcription backend: Python 3.11, its separate SheetSage2 and full-band environments, mt3-infer, yt-dlp, TabSampler, Demucs, Basic Pitch and the MERT-v2, SheetSage2 and YourMT3 weights. Let users choose the installation drive and folder. Ask before enabling WSL2 or installing Ubuntu.
- AMD GPU acceleration uses the Vulkan SDK (installed version 1.4.370.0) and the GGML Vulkan build of yue2.cpp. The current Radeon 780M uses the Vulkan0 device. Install or detect Vulkan, verify the available GPU backend, and retain a CPU fallback. Configure MT_YUE2_DIR to the runtime folder containing the CPU and Vulkan builds and their GGUF models. The existing Local Score Python PyTorch environments use CPU builds.
- Include the YuE2 runtime and its model dependencies for the AI Arrangement feature where applicable. The browser development toolchain additionally uses Node.js/npm, the Qt 6.12 wasm_singlethread kit and Emscripten 5.0.5.
