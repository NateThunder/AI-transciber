# Guitar transcription verification

## 2026-12-27 — Phase 1 benchmark

The [earlier audit](transcription-audit-2026-12-26.md) found repeated detections, missing passages and inconsistent releases. It lacked a checked reference. The musician confirmed the Russell Malone MIDI notes by ear and judged the fingerings playable, with other positions also acceptable. Use the supplied MIDI as the reference for this take. Its timing is an estimate. The musician did not certify every millisecond of every attack or release.

Compare the original, unmodified TabSampler full-recording job against the MIDI. The guide places MIDI zero at 4.74 s of the source. Use the full 127.269 s so detections outside the reference performance count. No transcription model was changed or rerun. Only aggregate results belong in the repository.

```powershell
$jobs = 'E:/Codex/SheetSage2/outputs/SheetSage2/LocalScore/results'
$tab = (Get-ChildItem $jobs -Directory | Where-Object Name -like '*151204_b893db').FullName + '/tabsampler.json'
$ref = "$HOME/Downloads/You_Send_Me_Russell_Malone.mid"
python tests/benchmark_check.py
python scripts/transcription_benchmark.py $ref $tab --origin 4.74 --start 0 --end 127.269
```

Reference SHA-256 `DB65ADE213AC0969715A10E95D7A9FAB494045783E80CB437A0761D09D8257F4`. Prediction SHA-256 `2199903DCF5149469747C13DE8A740286E08B68737894761FB31636914A3AD0B`.

| Source seconds | Reference | Predicted | Matched | Precision | Recall | F1 | Median absolute onset / release error (ms) | Possible octave errors | String conflicts | Attack corrections/min |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0–40 | 184 | 186 | 120 | 64.52% | 65.22% | 64.87% | 18.13 / 192.29 | 2 | 26 | 192.00 |
| 40–80 | 237 | 241 | 110 | 45.64% | 46.41% | 46.03% | 25.78 / 206.38 | 4 | 38 | 381.00 |
| 80–127.269 | 176 | 196 | 104 | 53.06% | 59.09% | 55.91% | 23.19 / 183.92 | 1 | 25 | 206.90 |
| Full recording | 597 | 623 | 334 | 53.61% | 55.95% | 54.75% | 22.27 / 194.52 | 7 | 89 | 256.94 |

- Match one-to-one by exact MIDI pitch within 50 ms using maximum-cardinality matching. Time windows include the start and exclude the end. Compute timing errors only for matched attacks. Pair residual octave differences separately. Simultaneous voices may make those octave pairs ambiguous.
- The 89 physical conflicts all came from overlapping predicted intervals on a single string, including 64 over 50 ms. No pitch/fret mismatch was found under standard tuning, low E first, frets 0–24. These are raw TabSampler assignments. A different playable position from the musician's choice incurs no penalty. This check cannot prove overall hand reach.
- Correction rate uses a fixed attack-edit rule. Count one insertion per miss, one deletion per extra attack and one transpose instead of two edits for each octave pair. That gives 263 + 289 − 7 = 545 edits. A late note can count twice. Actual human edit counts and time were unavailable. Use `--corrections N` for observed counts. Never treat this proxy as measured musician effort.
- Synthetic regressions passed for the 50 ms boundary, competing matches, octave pairs, duplicates, window boundaries, held strings, empty references and edit counts. This is a baseline for one performance and one model. Keep model settings and input files fixed for comparisons.

## 2026-12-27 — GP5 harmonic pitches and tied releases

**Resolved for supported natural nodes and artificial octaves.** Three A4 actions should play MIDI 69 once each. Before the fix the GP5 fixture imported 69, 50 and 57. The importer added the written fret to the open pitch even for harmonic touches. Desktop playback had a separate adjustment, while the MIDI writer used the stored pitch and emitted a fresh attack for every written segment.

- `src/exchange.py` now decodes supported GP actions, carries them through contiguous same-string and same-voice ties and exports physical GP frets. MIDI joins tie chains with the first performed onset and final performed release. Repeated plucks remain separate.
- `src/Score.h` and `src/Score.cpp` persist and validate the sounding pitch and optional physical action. Legacy text-only projects keep their existing pitch interpretation. The editor collapses valid ties into a sustained editable note as before. GP export recreates continuations where required by bars and independent releases. Exact redundant internal beat splits are not guaranteed.
- `src/Document.cpp`, `src/ScoreEdit.cpp`, `src/midi2tab.cpp`, the desktop views and web editor now account for physical actions. Retuning applies the effective capo once. A duplicate local MIDI2Tab definition matched the dedicated implementation exactly and was removed from Score.cpp.

Reproduce from the repository root with PyGuitarPro, mido and the Release test build.

```powershell
ctest --test-dir build-phrase -C Release --output-on-failure
python tests/gp_effects_check.py build-phrase/Release
python tests/phase1_check.py build-phrase/Release build-phrase/Release/score_check.exe
```

The first build overlapped an editor test and the linker could not replace editor_check.exe. Running the build and tests sequentially succeeded. Score, editor and jazz passed. Synthetic checks covered frets 5, 5 and 2 with artificial touch 14, let-ring, separate bass release, a bar-line tie without a repeated effect, MIDI re-picks, expressive timing, partial capo, locks, invalid actions and legacy projects.

The local hymn GP5 had 675 written segments including six continuations. After import, C++ project save/reopen, GP5 export and another import, all 669 attacks matched by tick, duration, pitch, string, voice, lock, action and effects. MIDI had 669 attacks in the same pitch order. The separate pre-existing legacy hymn project already contained 666 notes and retained 666. No attempt was made to fill that difference. Unsupported artificial intervals report an import error. Other unresolved harmonic types retain legacy estimates with a warning. The original timing of other recordings and external LocalScore writers remain separate issues.

The Qt 6.12 single-threaded WebAssembly build with Emscripten 5.0.5 passed in local Edge via Playwright. Opening the synthetic MT project preserved both touch frets. Browser MIDI export contained three attacks at 69 and Web Audio scheduled three 440 Hz tones. No web deployment was made. The desktop shortcut target, icon, working directory, executable hash and deployed exchange script were verified against the tested build-phrase Release.

## 2026-12-27 — Phase 2 combined solo guitar

**Integration verified. Detection quality remains open.** The December audit found repeated YourMT3 labels and a dropout around 81–83 s. The expected result is one editable guitar track with independent attacks preserved, no blind union of model outputs, and enough information to review excluded events.

### Alignment and retained evidence

In the desktop transcription panel select **Combined solo guitar** and **Create score**. The checkbox defaults off. For solo input the worker runs TabSampler directly unless the job already generated its predictions. It reuses the backend's window-owned YourMT3 events and performs a second Basic Pitch pass on the original source at 22,050 Hz mono, onset threshold 0.5, frame threshold 0.3 and minimum length 58 ms. The local TabSampler CLI already uses the same Basic Pitch model at 0.7 and 0.4, so agreement between those two passes does not provide an independent vote.

All three streams keep the original recording origin, including leading silence. The job retains tabsampler.json, band-notes.json, basic-pitch.json and guitar-evidence.v1.json. Each evidence row stores its model, original record, source time, pitch and decision. Original records retain available velocity, program, bends, string, fret, alternatives and confidence. TabSampler confidence supplies an estimated velocity where none was recorded. Source and model hashes, decode settings and decision links are saved. Reopening the evidence file reads only the accepted attacks into the editor, before quantisation and string assignment. Predictions and rejected alternatives remain in the job folder.

The two Phase 1 jobs used identical local source bytes. The Basic Pitch decode lasted 127.26857 s. In the first ten seconds, median nearest equal-pitch differences from TabSampler were 0 ms for Basic Pitch and −24.54 ms for YourMT3. Within one second either side of 20, 40, 60, 80 and 100 s, the Basic Pitch medians were zero and the YourMT3 medians ranged from −8.31 to +6.14 ms. No comparable attack occurred around 120 s. In the final window from 113.02 s to the end the medians were +5.80 and +3.50 ms. This checks clock agreement where detections exist. Synthetic cases check exact timestamps across a boundary and near both ends. Conversion via the original beat map and C++ project reopen retained all 671 events, with onset and release rounding below 0.59 ms before written quantisation.

### Reconciliation and benchmark

TabSampler supplies the starting attacks. Each additional stream can support an attack once within 60 ms at the same pitch. Independent timing estimates are averaged where that would not disturb neighbouring same-pitch events or create a new string collision. A missing note requires unused, overlapping Basic Pitch and YourMT3 detections within 45 ms and a pitch in range. A likely split sustain is held for review unless YourMT3 resolves a distinct re-pick. Source unisons on separate strings remain separate. These rules do not prove a physical attack. The initial version accepted 685 events and had seven close pairs. Reviewing overlapping intervals led to the sustain and collision checks. This recording informed development and is not a blind validation set.

The benchmark used the checked Phase 1 MIDI, the original full-recording TabSampler job, Balanced YourMT3, and a fresh Basic Pitch pass. Same 50 ms one-to-one rule, 597 reference attacks over 127.269 seconds.

| Stream | Predictions | Matches | Misses | Unmatched predictions | Precision | Recall | F1 | Same-pitch pairs within 80 ms | Excess detections near reference |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| TabSampler | 623 | 334 | 263 | 289 | 53.61% | 55.95% | 54.75% | 1 | 1 |
| YourMT3 | 883 | 325 | 272 | 558 | 36.81% | 54.44% | 43.92% | 119 | 70 |
| Combined | 671 | 353 | 244 | 318 | 52.61% | 59.13% | 55.68% | 3 | 1 |

Excess counts predictions within 50 ms of a same-pitch reference minus unique matches. Neither that count nor close pairs alone proves duplication. Of 2,622 candidates, 671 were accepted, 1,033 supported those events, 105 were possible duplicates, 14 possible sustains and 799 unconfirmed. The combined result has 19 more matches and 29 more unmatched predictions than TabSampler. Median onset error improved from 22.27 to 21.25 ms, median release error increased from 194.52 to 200.68 ms, and the attack-edit proxy increased from 545 to 554. Forty-eight added notes have no initial string estimate. Fingering quality after assignment needs separate evaluation.

Between 81 and 83 s YourMT3 detected no attacks. TabSampler and combined each matched five of eleven. Six remain missed. With the alternate isolated TabSampler and High YourMT3 jobs on this same recording, F1 rose from 55.87% to 57.66%, but that passage fell from five to four matches. Keep the mode optional. Phase 3 should investigate missing attacks, false positives and ringing tails against audio and validate on additional recordings.

### Reproduction and verification

Run from the repository root with the installed offline Ubuntu environment. The comparison reads the two saved jobs, checks source identity and preview limits, and reruns Basic Pitch in a temporary directory. It leaves the original jobs untouched.

```powershell
$backend = 'E:/Codex/SheetSage2/outputs/SheetSage2/LocalScore'
$jobs = Get-ChildItem "$backend/results" -Directory
$tab = ($jobs | Where-Object Name -like '*151204_b893db').FullName
$band = ($jobs | Where-Object Name -like '*152105_c751f8').FullName
$env:PYTHONUTF8 = '1'
python scripts/compare_guitar.py $backend $tab $band "$HOME/Downloads/You_Send_Me_Russell_Malone.mid" --origin 4.74 --end 127.269
python tests/guitar_evidence_check.py build-merge/Release
python tests/benchmark_check.py
ctest --test-dir build-merge -C Release --output-on-failure
```

The Release desktop test with MT_SHEET_SOURCE set to the local recording and MT_SHEET_COMBINED=1 ran a fresh 30-second preview through Studio, verified automatic selection of the combined result, one editable guitar track with source timing, and project save. Synthetic tests passed for fast repeats, unisons, duplicated labels, split sustains, missing passages, drum exclusion and raw-file import. Score, editor, jazz, GP effects and Phase 1 checks passed. The existing shortcut points to the verified build-merge Release with both Python scripts and Qt runtime. No browser or external backend changes were needed.

Implementation covers src/guitar_evidence.py, src/exchange.py, src/gui/Studio.cpp and Studio.h, CMakeLists.txt and scripts/package.ps1. The benchmark and regression scripts live under scripts/ and tests/.

## 2026-12-27 — Danny Boy performance and optional attack calibration

**Status — Experimental.** Three withheld recordings show higher pooled note F1 with a small loss of recall. Keep the baseline first. Release accuracy, technique recognition, alternative string assignment and cross-player generalisation remain open. This experiment alone does not complete either Phase 3 task.

### Reproduction and findings

Use the local Martin Taylor track 34, Example 7.5, GP5 file 35 and PDF pages 62–64. The supplied score uses a practice tempo and simplified durations. Comparing it at 90 BPM with a rubato performance produces misleading timing errors. Align the score to the recording and separate the opening speech. Compare one-to-one sounding pitches within 50 ms, starting at 12.80 seconds for the guitar-window result. The [tool and experiment log](<../tools used.md>) records each split, method, file and limitation. Musical data remains outside Git.

An independent GPT-6.3 Astra pass selected 577 attacks from the audio and detector evidence. The source-time list matched 539 of 565 reference attacks. Reopening the first GP5 and integrating its tempo map gave only 427 matches. Fitting tempos to Astra's own grouped attack times recovered 90 matches without changing any note choice. The revised file matched 517 attacks, giving 90.54% F1. The benchmark excludes brush playback delays. The release times and printed fingerings are not independently verified.

A separate edit of the supplied TAB reopened in MT with four extra attacks. Four non-adjacent ties in bars 14, 17, 25 and 29 were read as fresh notes because the importer requires contiguous continuations. The local edition fills those gaps with 16 tied positions. The Release score check then preserved exactly 565 attacks. This is a file-level repair. Handling arbitrary gaps and mid-bar tempo automation in the general GP5 importer remains open. MT's native companion stores the performed timing using bar tempos and individual offsets and gates.

### Pilot and regression checks

The first filter trained on three short turnarounds and lost 82 baseline matches on track 34. A second, more conservative four-feature logistic filter used the turnarounds and track 34 for development. The 0.14 cutoff was frozen before evaluating tracks 13, 14 and 37. Across their 1,339 guitar-window reference attacks, precision rose from 83.29% to 87.50%, recall fell from 89.69% to 89.40% and F1 rose from 86.37% to 88.44%. Extras fell by 70 and misses increased by four. The original networks were unchanged. All references come from one collection with score-informed timing estimates. Treat this as provisional evidence.

In src/guitar_evidence.py the filter reads short PCM windows, scores the reconciled attacks and stores a separate guitar-calibrated.v1.json with deferred events and their evidence IDs. The primary guitar-evidence.v1.json remains available. Missing or mismatched optional audio cannot discard the primary result. In src/gui/Studio.cpp the pilot follows the default combined result and bypasses destructive TAB repair. In src/exchange.py it opens as a distinct editable guitar track. Tests live in tests/guitar_evidence_check.py and tests/editor_check.cpp.

The Release implementation reproduced the frozen event selections on all nine recordings. The score, editor and jazz CTest suites passed. Python checks passed for source clock, edge padding, recovery of deferred notes, empty projections, missing or mismatched audio, re-picks, unisons, onset matching, harmonics, ties, legacy projects, GP5 effects and imports. See the [verification log](<../tools used.md>) for the desktop result and reproduction commands.

The 30-second live Studio check passed with MT_SHEET_COMBINED and MT_SHEET_EXPECT_PILOT. Both GP5s, the native companion and calibrated evidence opened in the Release editor and passed edit, undo and save tests. The existing desktop shortcut now points to the tested build-phrase Release. Its target, working directory, runtime resources and executable hash were verified on 2026-12-27.

## 2026-12-27 — Simplify the Create menu

Resolved. Opening Create previously showed three overlapping guitar checkboxes and required selecting an engine. Studio.cpp and Studio.h now show one Guitar / bass TAB checkbox. Solo guitar uses the combined pipeline by default. Guitar in a mix uses the existing guitar export. Bass and Custom TAB use the configurable TAB route. Only one guitar route runs per request. Additional options stay hidden on the default path. Lead sheet, Full band and preview remain independent. Use Custom TAB for notation folders.

Release build-merge passed score, editor and jazz plus guitar evidence and pilot checks. The editor test checks the collapsed menu, default solo selection, alternate settings visibility and closing the controls. No fresh audio inference was run for this UI change. Verified runtime resources, deployed scripts, shortcut target, working directory and executable hash. The previous build-phrase session was left running.

## 2026-12-27 — Bossa Nova repeats and releases

Open for listening verification. Track 35, Example 7.6, combined solo guitar, Balanced, full recording, job ending 9d1f4422b2ac. The musician heard improved sound with incorrect lengths and occasional repetitions. The original combiner kept the primary detector release despite conflicting evidence. The supplied GP5 file 36 shows one attack at the corresponding bar 6 bass entry. The recorded fundamental near 27.870 s is weak before a clear attack at 27.951 s. Other rapid pairs have independent energy or detector support, so a blanket repeat cutoff would be unsafe.

In src/guitar_evidence.py the optional audio check now runs before calibration on new combined jobs. It defers weak same-string precursors when the independent detector does not support them and the second attack dominates. It adjusts disputed releases using sustained fundamental energy or a persistent decay, bounded by the next string use and same-pitch attack for extensions. Original offsets and deferred events are retained. The check cannot reliably resolve all overtones or quiet attacks.

Replayed the existing predictions against the original PCM and beat clock. Six of 15 close pairs had weak precursors deferred, 43 releases were extended and 15 shortened. Both revised JSON results passed Release editor open, edit, undo and save. The original folder was preserved. On tracks 13, 14, 34 and 37 all prior matched attack counts were preserved. The supplied GP5 has approximate durations, so listening and musician-reviewed release measurements remain outstanding. See [changes by source time](<E:/Music transcriber/Training Data/Danny Boy 35 - Bossa Nova/Changes.md>).

Release build-phrase passed score, editor, jazz, benchmark, Phase 1 and guitar evidence tests, including fast repeats, unisons, weak precursors, decay and extension boundaries in tests/guitar_evidence_check.py. Verified both deployed scripts, runtime resources, shortcut target, working directory and executable hash.

## 2026-12-27 — Phase 1 and 2 refinement

### Phase 1 verification

Resolved for the supplied GP5 cases. The original import treated a tied string as newly played whenever intermediate beats contained only other strings. This created 73 additional attacks across 11 of the 38 supplied GP5 files, including 19 on the Bossa Nova version. No change was made to the supplied files.

In src/exchange.py, a continuation can extend its prior note through intervening beats when the string, fret and voice agree. An intervening rest, string reuse, dead note or fresh pluck prevents this repair. tests/phase1_check.py covers held bass, explicit rests, other-voice reuse and genuine repetitions. scripts/gp5_tie_audit.py compared the original GP5 attack positions, strings and voices with the Release project after save and reopen, and compared MIDI attack and release tuples across that round trip. All 38 files passed with 5,309 positions, 4,741 attacks and 568 tied continuations. This tests representation, not whether the printed score matches every recorded event. Existing imported projects are unchanged. Reimport the source GP5 to apply the repair.

scripts/guitar_suite.py replays fixed detector outputs, scores each stream and compares individual reference matches in the default combined result. It rejects changed inputs, duplicate references or audio, and split musical families. It checks for lost matches and lower window or full-file F1. The suite reports counts at 25, 50 and 100 ms, with 50 ms as the primary one-to-one test. Unknown release times are left unscored. tests/benchmark_check.py covers these cases. The local manifest hashes each source, reference and model output. Keep the manifest and detailed results outside Git.

### Phase 2 comparison

The primary stream previously accepted isolated low-confidence TabSampler proposals even where both other streams were active without a nearby corresponding pitch. src/guitar_evidence.py now defers an unsupported TabSampler proposal only below 0.60 detector confidence, with both other streams active within 750 ms and no other same-pitch candidate within 150 ms. This protects near-matches, unisons and fast repeats. If filtering would remove every event the original is retained. Original proposals remain in candidates and deferredSingletons. No neural network was retrained. The calibrated pilot stays optional. The audio refinement code was unchanged.

The baseline is the version installed immediately before this update, including the earlier Bossa Nova checks. All results below use the same detector inputs and scoring windows within each comparison. Only default combined outputs are compared.

| Material | Role | Previous F1 | Updated F1 | Extras before → after |
| --- | --- | ---: | ---: | ---: |
| Russell Malone | Development | 55.77% | 56.75% | 316 → 294 |
| Danny Boy performance, 34 | Development | 86.43% | 88.59% | 134 → 104 |
| Turnarounds, 04–06 | Development | 85.37% | 86.96% | 22 → 19 |
| Bass examples, 16–17 | Validation | 76.74% | 78.57% | 20 → 18 |
| Blues examples, 13, 14 and 37 | Prior regression set | 86.56% | 86.90% | 235 → 224 |
| Tenths, 08–09 | First evaluation after rule selection | 89.72% | 92.31% | 11 → 8 |
| All 12, pooled | Mixed roles | 79.48% | 80.50% | 738 → 667 |

The primary result retained the same 2,237 matched attacks out of 2,654. All 417 misses remain. A detection outside the tolerance may represent timing error or a performance difference. This does not prove that all 71 deferred events were false. For Malone the median timing errors were unchanged at 21.25 ms for attacks and 199.39 ms for releases. Increasing tolerance to 100 ms raises matches from 353 to 467, which warrants reviewing the MIDI timing against the recording. The pilot matched 349 with 58.85% F1. It trades four matched notes for higher precision.

The two fresh exercises are Examples 4.1 and 4.2, GP5 files 04 and 05, PDF page 25. Their 48 reference notes were aligned by matching the printed dyads to local spectral energy in sequence. The rule was frozen before scoring. Their timings are estimates. The older Taylor exercises use previously estimated alignments. The only musician-checked pitches here are on Malone, whose MIDI timing is also approximate. There is no independent cross-player quality certification. Treat these two fresh exercises as regression material from now on.

### Reproduce the refinement

Run these checks from the repository root with the saved local data. Choose an unused report filename. The saved prior.json contains the old version's results using the identical manifest. The local compare_release.py and before.py preserve the prior implementation for inspection.

```powershell
$work = 'E:/Music transcriber/Training Data/Phase 1 and 2'
python scripts/guitar_suite.py "$work/suite12.json" "$work/recheck.json" --baseline "$work/prior.json"
python scripts/gp5_tie_audit.py "$HOME/Downloads/Martin_Taylor_GP5_Training/gp5" --release build-merge/Release
python tests/benchmark_check.py
python tests/guitar_evidence_check.py build-merge/Release
python tests/phase1_check.py build-merge/Release build-merge/Release/score_check.exe
python tests/gp_effects_check.py build-merge/Release
ctest --test-dir build-merge -C Release --output-on-failure
```

Release build-merge passed score, editor and jazz plus the Python checks and corpus audit. The existing desktop shortcut, working directory, executable hash, two Python scripts and required resources were verified. [Local test results](<E:/Music transcriber/Training Data/Phase 1 and 2/release.json>) and [deployment record](<E:/Music transcriber/Training Data/Phase 1 and 2/deployment.json>) are available. No changes were made to Phase 3.

## 2026-12-28 — Phase 3 audio verification

**Implementation verified. Accuracy remains open.** The Bossa Nova follow-up showed duplicate precursors and disputed note lengths. The earlier filter examined some same-string attacks and compared two release estimates. It did not store enough evidence to explain an octave, check discarded gap candidates or review a silent detector interval.

### Phase 3 attack and octave checks

In src/guitar_review.py each played pitch in the analysis range is measured in six 80 ms Hann windows on the original 16 kHz mono signal, centred at −80, −45, +30, +60, +100 and +160 ms. The measurements cover the lower octave, fundamental, second and third partials, onset increase and local dominance. The primary guitar-evidence.v1.json caches measurements by source sample and pitch in acousticReview. Reuse checks the PCM file hash and analysis version. Changes to detector evidence are evaluated again. Decisions retain the relevant bass identifier and source candidate IDs. No network weights changed.

- Delay and a fresh attack above a sustained bass support a newly plucked octave. Overlapping energy without a separate onset can indicate a ringing partial. Only a weak delayed proposal with a stable lower pitch, little independent spectral activity and no YourMT3 support is automatically deferred. The original remains in acousticReview.deferred and candidates.
- A simultaneous octave can share all its partials with the bass. Possible dyads and ambiguous octave events are retained. This check cannot identify the exact string technique or distinguish every dyad from a strong overtone.
- tests/guitar_review_check.py verified the ringing overtone, simultaneous octave dyad, independent delayed pluck, ambiguous and corroborated cases, input immutability, cache reuse and invalidation on a different waveform. The basic and pilot imports both passed on the Release build.

### Phase 3 gaps and releases

The second pass checks unused candidate attacks between neighbouring plucks. A previously unused guitar proposal from YourMT3 can enter the default score if a new, dominant and sustained fundamental has harmonic support and is separated from existing notes. The pass scans longer gaps directly for peaks even when all detectors are silent. These extra audio-only suggestions stay in acousticReview.audioOnlyAlternatives. Uncertain model proposals and weak chord tones remain reviewable in the JSON. The editor has no new review panel. This pass is limited to interior gaps. It does not infer missing beginnings or endings.

In src/guitar_evidence.py, performanceReview.releases stores disputed endpoints, constraints, the selected release and measured envelopes when available. A strong attack followed by sustained silence before both model endpoints can now shorten the note. Same-string reuse and re-plucks bound extensions. The earlier precursors remain in performanceReview.deferred. The calibrated pilot references the complete evidence file. Missing review dependencies or an incompatible WAV leave the earlier reconciliation available.

### Phase 3 evaluation

The new evaluation used full local recordings from the supplied book. Performance windows start 150 ms before the estimated first attack and include the remainder of the recording. The tests use the corresponding GP5 files and the supplied scan on PDF pages 33, 52 and 53. The four recordings were excluded from rule development before the first comparison. Track 18 belongs to a previously seen bass exercise family. All four share the same musician and production conditions. Treat these as regression cases from here on.

Local measure.py and reference.py used the original MP3, score, coarse waveform landmarks and a separate 8 kHz spectral analysis at 5 ms steps. The pitch-specific rise refines each attack. For unambiguous enough decays, release is estimated at the first sustained fall below 20% of early amplitude for 100 ms, with further checks for renewed energy and nearby notes. The GP5 step lengths are unsuitable as performed releases. Only 72 of 148 reference attacks had usable release estimates. Human release times were unavailable. A possible merge is a missed same-pitch re-pluck within 55–1,500 ms where the matched prior event continues through its onset. This is a diagnostic proxy and can also reflect a plain miss or a timing disagreement.

| Track · example | Matched / reference | Extras | Possible merges / repeated pitches | Release estimates | Median absolute release error |
| --- | ---: | ---: | ---: | ---: | ---: |
| 18 · 5.3 Rhythmic Intensity | 82/83 | 10 | 1/22 | 33 | 30.88 ms |
| 26 · 6.3 Open Strings and Harmonics | 22/22 | 26 | 0/2 | 18 | 319.47 ms |
| 27 · 6.4 Chordal Artificial Harmonics | 18/18 | 24 | 0/2 | 15 | 373.46 ms |
| 28 · 6.5 Artificial Harmonics Variation | 24/25 | 12 | 0/19 | 6 | 390.16 ms |
| Pooled | 146/148 | 72 | 1/45 | 72 | 72.53 ms |

The pooled old and new scores were identical at 79.78% F1, two misses, 72 extras, one possible merge and 72.53 ms median release error. A repeat around 21.04 s on track 18 and a harmonic around 8.07 s on track 28 remain missed. The former has weak evidence for a separate attack, the latter overlaps a chord. Both remain in the raw evidence. Retaining a proposal for review does not correct the score. The harmonic excerpts still contain many extras and substantial release errors. They need musician review before making stronger suppression rules.

The fixed 12-recording regression set went from 2,237 to 2,238 matched attacks out of 2,654 with no lost matches. Extra detections fell from 667 to 665. Pooled F1 moved from 80.50% to 80.55%. Track 37 gained one match. Danny Boy performance remained at 88.59%. Malone median release error remained 199.39 ms. There is no broad gain in release accuracy established here.

The separate deterministic test in tests/phase3_timing_check.py generates 24 pairs of isolated decaying tones with known stops and intentionally late detector releases on the second tone. The median error over 48 releases was 80 ms before correction and 4.94 ms after. All attacks were retained, with no false merges in those 24 pairs. The metric also identified an intentionally merged example. These controlled results only demonstrate that the logic responds to this particular kind of error.

### Phase 3 reproduction and deployment

Run from the repository root with the local evidence folders available and unused report filenames. New reports keep the musical material outside Git.

```powershell
$work = 'E:/Music transcriber/Training Data/Phase 3'
$prior = 'E:/Music transcriber/Training Data/Phase 1 and 2'
python tests/guitar_review_check.py build-phrase/Release
python tests/phase3_timing_check.py build-phrase/Release
python tests/guitar_evidence_check.py build-phrase/Release
python scripts/guitar_review_benchmark.py "$work/fresh.json" "$work/recheck.json" "$work/before.py" build-phrase/Release
python scripts/guitar_suite.py "$prior/suite12.json" "$work/recheck12.json" --baseline "$prior/release.json"
ctest --test-dir build-phrase -C Release --output-on-failure
```

CMakeLists.txt and scripts/package.ps1 include the review module. The build-phrase Release passed score, editor and jazz CTest, benchmark, Phase 1, GP5 effects, all 38 GP5 imports and the audio checks. An additional track 26 run used saved TabSampler and YourMT3 predictions and a fresh Basic Pitch decode. Both primary and calibrated files passed the editor open, edit, undo and save checks. The existing desktop shortcut, working directory, executable hash, three deployed Python scripts and runtime resources were verified. [Four-recording results](<E:/Music transcriber/Training Data/Phase 3/results.json>), [regression results](<E:/Music transcriber/Training Data/Phase 3/regression.json>) and [deployment record](<E:/Music transcriber/Training Data/Phase 3/deployment.json>) are stored locally.

### Phase 3 native spectrum verification

**28 December 2026 · Released.** The original review left 665 extra attacks on the fixed 12 recordings and 72 on tracks 18, 26, 27 and 28. The user asked to port the four Astra analysis scripts and check whether the combined guitar result improves. The specific hypothesis was that some weak events during a sustain were being interpreted as fresh attacks. These figures count unmatched detections under a 50 ms scoring window. Some may be timing errors or differences between the book and the performance.

#### What runs in the desktop application

- `src/GuitarSpectrum.cpp` implements `mt-spectrum.exe`, built as a desktop target in `CMakeLists.txt` and included by `scripts/package.ps1`. It reads local PCM16 WAV data and uses a centered polyphase filter to resample to 11,025 Hz. The combined path uses the same mono 16 kHz file as the prior review. The original analysis used 44.1 kHz stereo.
- `spectrum.py` supplied the two Hann windows. The short transform uses 384 samples padded to 512 to measure attack flux. The long transform uses 1,600 samples padded to 4,096 to measure pitch energy. The hop is 110 samples. A rolling buffer retains 21 long frames. The helper also reports tuning percentiles in diagnostic mode.
- `compare.py` supplied the four-second model timeline and peak settings. Model identifiers, pitches, timings and available strings are linked to the original candidates. `examine.py` supplied the before/after averages, interpolated pitch rankings and sustain test. `review.py` supplied the time and pitch inspection. The helper accepts a JSON request on stdin with a WAV path, events, models and optional times, pitches, probes and diagnostics. The normal path measures requested events. Diagnostic mode also examines every detected attack.
- `src/guitar_review.py` calls the helper once after the existing local review. It defers a TabSampler event only with complete windows, no detected attack within 50 ms, pre-attack amplitude above 85 and above 62% of post-attack amplitude, velocity under 76, no independent YourMT3 support and no other same-pitch event within 180 ms. It protects locks and never empties a take. This is a new conservative rule. Astra's manual choices were never used as predictions. No neural weights changed.
- The original notes, measurements and prior candidate decisions remain available under `multiResolutionReview` and `candidates` in the local evidence JSON. The existing acoustic cache remains available. Native measurements are recomputed per run. A helper failure preserves the previous review and `src/guitar_evidence.py` reports the fallback. No existing project is rewritten.

#### Verification and limits

On the original Danny Boy 44.1 kHz recording, all 16,867 flux samples agreed within tolerance with the saved SciPy run. The maximum absolute flux difference was 0.00101. A sample of 41,250 magnitude bins across 33 frames differed by at most 0.00196. All 654 comparison peaks and strength flags, 674 ranked signatures and 153 passage inspections matched. The desktop path uses a different input sample rate, so its end-to-end results are measured independently below.

Two isolated Python processes loaded the prior release scripts and the tested release. Each replay used hash-checked, identical detector predictions, audio and reference windows. Matching was one-to-one by pitch within 50 ms. The earlier 12 and four additional recordings have all been examined before. The weak-attack rule was developed on Malone and tracks 04, 05, 06 and 34. The results are regression evidence. They cannot establish the same improvement on unseen music. Taylor labels are score-aligned estimates. Malone pitches were checked by the musician and timing is approximate.

| Scope | Matches / reference, both | Extras before → after | Attack F1 before → after | Possible merges, both |
| --- | ---: | ---: | ---: | ---: |
| Fixed 12 | 2,238 / 2,654 | 665 → 620 | 80.55% → 81.20% | 39 |
| Danny Boy performance, included above | 532 / 565 | 104 → 95 | 88.59% → 89.26% | 8 |
| Tracks 18, 26, 27 and 28 | 146 / 148 | 72 → 63 | 79.78% → 81.79% | 1 |
| All 16 | 2,384 / 2,802 | 737 → 683 | 80.50% → 81.24% | 40 |

Thirteen recordings improved and three were unchanged. There were zero lost or gained reference matches. Precision rose from 76.39% to 77.73%. Recall remained 85.08%. The release medians stayed at 199.39 ms on the 353 matched Malone labels and 72.53 ms on the 72 available labels from the four additional excerpts. Misses, possible merges, harmonic release errors and the risk of suppressing genuine quiet plucks remain open. The four excerpts retained 9, 24, 19 and 11 extras respectively.

A single local run timed the review stage including helper startup and transfer. It took 1.96 → 5.88 seconds on 12 recordings and 0.28 → 0.81 seconds on four. This excludes neural inference and score rendering. The improvement is in precision and costs extra processing time.

The Release build passed all three CTest targets, guitar evidence, review, native protection and fallback checks, 48 controlled timing attacks with 24 repeats, benchmark, phase 1 and GP5 effects checks. The GP5 audit covered 38 files and 568 ties. Track 26 reused TabSampler and YourMT3 results and ran Basic Pitch again. The helper reviewed 63 events, deferred two and the editor opened the combined result. The desktop shortcut and working directory were verified against `build-merge/Release` with matching script and helper hashes.

#### Reproduction

Use new output filenames. Run the parity check with NumPy and SciPy installed. The stored baseline contains the previous two Python files without a native helper.

```powershell
$work = 'E:/Music transcriber/Training Data/Phase 3'
$prior = 'E:/Music transcriber/Training Data/Phase 1 and 2'
$astra = 'E:/Music transcriber/Training Data/Danny Boy 34/astra'
$release = 'build-merge/Release'
python tests/guitar_spectrum_check.py $release
python tests/guitar_spectrum_parity.py "$release/mt-spectrum.exe" $astra
python scripts/guitar_native_benchmark.py "$prior/suite12.json" "$work/native/replay12.json" "$work/native/baseline" $release
python scripts/guitar_native_benchmark.py "$work/fresh.json" "$work/native/replay4.json" "$work/native/baseline" $release
python scripts/guitar_suite.py "$prior/suite12.json" "$work/native/replay-suite.json" --baseline "$work/regression.json" --release $release
```

Local evidence includes [native parity](<E:/Music transcriber/Training Data/Phase 3/native/parity.json>), [12 recordings](<E:/Music transcriber/Training Data/Phase 3/native/compare12.json>), [four excerpts](<E:/Music transcriber/Training Data/Phase 3/native/compare4.json>), [full-window checks](<E:/Music transcriber/Training Data/Phase 3/native/regression.json>) and [deployment hashes](<E:/Music transcriber/Training Data/Phase 3/native/deployment.json>).

### Phase 3 iterative acoustic review

**28 December 2026.** Tasks 3.3–3.6 verified and released. The initial spectral pass still left weak re-detections during other plucks, overlapping voices with incorrect endings and unreviewed gaps. The expanded review runs locally on new combined guitar jobs before fingering and quantisation. It uses the C++ spectrum measurements and a Python/NumPy passage pass. It does not require an online AI service. No model was retrained.

#### 3.3 Overtone rejection and repeated plucks

Astra inspected pitch-specific changes around an attack and compared them with ringing bass notes. A strong broadband attack can come from another string. `src/guitar_passages.py` now measures a local trough and renewed energy at the fundamental, second and third harmonics on a 10 ms grid. It checks independently supported attacks, nearby repeats, unisons and sustained lower pitches before deferring a weak falling tone. A deferred TabSampler re-pluck can return only with renewed energy in multiple bands, a quiet interval, a prior occurrence and no conflicting hold. Candidates remain available even when the sounding note changes.

In controlled checks the new pass removed a bass partial under an unrelated attack, retained a quiet independent pluck at the same pitch and restored a genuine re-pluck. It preserved 70 and 85 ms repeats, unisons, octave dyads and delayed attacks. Against the same 18 source windows it removed 11 unmatched detections without losing any prior match. Missed repeats and possible merges did not fall. These remain open musical issues.

#### 3.4 Independent decay and releases

The new review follows each note's audible partials through other voices. It requires a persistent energy drop and checks subsequent same-pitch and same-string attacks before changing an ending. Extensions require independent detector support. A string estimate can bound an extension but cannot justify shortening on its own. Locks and explicit let-ring instructions are protected. Original and alternative timings, band indices, relative energy and the boundary remain in the evidence.

On 36 controlled overlapping notes with known stops the median and 95th-percentile absolute errors fell from 200.00 and 220.00 ms to 4.17 and 9.43 ms. These fixtures deliberately perturb detector offsets. The separate 48-attack timing test retained all attacks including 24 repeats. The harmonic-pitch, let-ring, damping and string-reuse checks passed. On recordings the Malone median improved by 4.83 ms. Upper-tail errors and the pooled Taylor release estimates did not improve. Technique recognition still belongs to Phase 6.

#### 3.5 Passage reanalysis

The review flags disagreements, weak attacks, possible partials, same-pitch neighbours and disputed releases. It compares retained and alternative events with the surrounding 1.5 seconds on each side, including prior voices still sounding. It records neighbouring attacks, pitch recurrence and spacing. A gap of 350 ms or more gets a separate search for renewed energy even if no detector proposed a note. Notes cannot be created solely from a phrase pattern. The same passage was tested across 2.56-second FFT blocks and at the 20-second model boundary. The hold survived, the unrelated event was unchanged and silence did not create a repeat.

#### 3.6 Iteration and rollback

Each pass rechecks proposed edits against the audio with revised neighbours, then runs again unless stable. A three-pass limit bounds processing. A second edit to the same event is blocked to prevent reversals. The original model records stay intact. The `passageReview` section of `guitar-evidence.v1.json` records the decisions and before/after notes. `guitar_passages.restore(result, 0)` restores the initial 3.2 result. A positive pass number restores a later checkpoint. This is a programmatic evidence operation. Editor suggestion controls belong to Phase 7.

Four recordings converged on the first pass. The other 14 reached a second pass with no further changes. No recording hit the limit. The test suite exercised an attempted reversal, protected notes, identical reruns and restoration after JSON serialisation. All benchmark checkpoints were checked against the observed note lists. The initial checkpoint matched the prior installed scripts and native helper in an isolated process on every recording.

#### Recording results

The scorer matches sounding MIDI pitch one-to-one within 50 ms. Reference windows and detector inputs were identical for all versions. The 16 earlier recordings are regression material. Additional evaluation used Taylor track 19, example 5.4, PDF pages 33–34, and track 20, example 5.5, pages 34–35. I inspected the scans and used the supplied GP5s with MP3 landmarks refined by a separate 8 kHz analysis before scoring. These are two additional bass studies from a related family. They provide estimated labels, not independent musician verification. Only known or estimated releases common to all passes were scored. The book, recordings, score-derived labels and detector files remain outside Git.

| Window | Matched / reference | Extras before → after | F1 before → after | Missed repeats / possible merges, both | Median / p95 release error in ms before → after |
| --- | ---: | ---: | ---: | ---: | --- |
| Fixed 12 | 2,238 / 2,654 | 620 → 615 | 81.20% → 81.28% | 173 / 39 | 199.39 / 1,129.19 → 194.56 / 1,129.19 on 353 Malone estimates |
| 18, 26, 27, 28 | 146 / 148 | 63 → 57 | 81.79% → 83.19% | 1 / 1 | 72.53 / 1,029.18 unchanged on 72 estimates |
| 19 and 20 | 136 / 139 | 21 → 21 | 91.89% → 91.89% | 2 / 1 | 43.37 / 330.04 unchanged on 75 estimates |
| All 18 | 2,520 / 2,941 | 704 → 693 | 81.75% → 81.90% | 176 / 41 | 500 common release labels |

Precision rose from 78.16% to 78.43%. Recall stayed at 85.69%. No new reference match was gained or lost. All changes occurred in the first correction pass. The second pass confirmed the result. Timings from the 18 runs totalled 12.33 seconds through the initial review, 3.68 additional seconds for the first correction and 0.68 for the second. These local timings exclude model inference and rendering, and other verification ran concurrently. Each report records per-pass timings and scores per recording. The optional pilot was scored separately in the fixed suite.

**Astra comparison.** On the same Danny Boy performance window, the default engine improved from 89.26% to 89.49% attack F1. Astra's independent source-time choices reached 94.40%. The engine matched 532 of 565 with 92 extras. Astra matched 539 with 38 extras. The engine had a lower median matched onset error at 6.95 versus 10.00 ms but a higher p95 at 22.18 versus 20.00 ms on their respective matched sets. The engine trails Astra on recognition, missed repeats (18 versus 17) and possible merges (8 versus 7). There is no comparable independent release reference for this recording. No claim of matching Astra's GP5 or fingering quality follows. The next useful check is musician-labelled quiet re-plucks and harmonic releases, especially the unresolved passages on tracks 18 and 28.

#### Release verification and replay

`src/guitar_evidence.py` and `src/guitar_review.py` protect locked notes and integrate the passage review. `CMakeLists.txt` and `scripts/package.ps1` include the new module. The tested `build-phrase/Release` passed all three CTest targets, evidence, review, native parity, timing, passage, benchmark, phase 1 and GP5 checks. The audit covered 38 GP5 files and 568 ties. A track 26 job reused TabSampler and YourMT3 predictions and reran Basic Pitch. It had 61 attacks before the new review and 58 after. The editor opened the output and the original 61 were recoverable. The desktop shortcut target, working directory, script, native helper and runtime hashes were verified.

Run from the repository root with local inputs, a tested Release and new output filenames.

```powershell
$work = 'E:/Music transcriber/Training Data/Phase 3'
$d = "$work/iterative"
$prior = 'E:/Music transcriber/Training Data/Phase 1 and 2'
$astra = 'E:/Music transcriber/Training Data/Danny Boy 34/astra'
$r = 'build-phrase/Release'
python tests/guitar_passages_check.py $r
python tests/phase3_timing_check.py $r
python scripts/guitar_passage_benchmark.py "$prior/suite12.json" "$d/baseline" $r "$d/recheck12.json" --astra "$astra/attacks.json"
python scripts/guitar_passage_benchmark.py "$work/fresh.json" "$d/baseline" $r "$d/recheck4.json"
python scripts/guitar_passage_benchmark.py "$d/held.json" "$d/baseline" $r "$d/recheck2.json"
python scripts/guitar_suite.py "$prior/suite12.json" "$d/recheck-suite.json" --baseline "$work/native/regression.json" --release $r
```

Local evidence includes the [fixed 12 and Astra](<E:/Music transcriber/Training Data/Phase 3/iterative/twelve-final.json>), [four excerpts](<E:/Music transcriber/Training Data/Phase 3/iterative/four-final.json>), [two additional studies](<E:/Music transcriber/Training Data/Phase 3/iterative/held-final.json>), [controlled checks](<E:/Music transcriber/Training Data/Phase 3/iterative/guitar_passages_check.log>) and [deployment](<E:/Music transcriber/Training Data/Phase 3/iterative/deployment.json>).

### Speech and guitar source experiment

**28 December 2026 · Offline evaluation.** Track 35 included 24 notes over the spoken opening. I replayed the current combined engine on cached predictions and evaluated optional flags without touching saved scores. The nearest YAMNet frame used 15,600 samples at 16 kHz with 240 ms steps. Rule B required speech or breathing ≥0.50, music <0.50 and plucked-string or guitar scores <0.25. On 18 complete Taylor recordings it flagged 499 of 527 events before scoring began. These include 24 of 24 opening events on Bossa Nova, with none of the next 1,032 flagged. Early events can include real playing. The breathing class returned zero throughout, with no independent breath labels available.

On the 17 full scored performances B retained all 2,167 prior matches out of 2,344 and reduced extras from 413 to 412. F1 moved from 88.018% to 88.036%. Danny Boy stayed at 89.49% against Astra’s 94.40% source-time F1. Reference times are estimates. These are regression examples.

For the matched stem test I used each opening and up to 20 seconds of playing. YAMNet took 4.08 seconds. Six-source Demucs added 288.94 seconds on CPU. Requiring vocal energy 10 dB above guitar from 40 ms before through 160 ms after the onset changed none of B’s decisions. Both retained 729 of 753 reference attacks. Lowering the speech threshold to 0.15 and dropping the music ceiling lost the track 19 entrance at 16.84 s with and without stem confirmation. In a separate in-memory mixture of track 35 speech over track 19 guitar, B flagged zero of 43 reference attacks at equal level and two with speech 6 dB louder. The stem check did not protect these two attacks. This tests flags at known times, not detector performance on mixed audio.

Keep this as an introduction review cue. Label actual breaths and neighbouring guitar attacks before considering automated rejection. No production rule changed. The [local study](<E:/Music transcriber/Training Data/Phase 3/source-study>) contains the manifest, scripts and measurements. Run compare.py, check_all.py and verify.py on the saved measurements from the app root, setting ASTRA to the local Danny Boy 34/astra directory. See [paired checks](<E:/Music transcriber/Training Data/Phase 3/source-study/verify.log>) and [full results](<E:/Music transcriber/Training Data/Phase 3/source-study/all-results.json>).

### Voice to guitar recording type

**28 December 2026.** The opening narration in Martin Taylor track 35, example 7.6, produced pitched notes. The user wanted that behavior available by name under Guitar / bass TAB and asked to explore future automation. Existing scores, Solo guitar and detector thresholds are unchanged. Whether individual breaths made it into a specific exported MIDI remains unverified.

**Reproduce.** In Create, enable Guitar / bass TAB. Select Voice to guitar and choose a recording with a spoken or sung phrase. Create the score and open the Voice to guitar result. It uses the existing combined pitch and fingering pipeline. Accompanying guitar can also appear. This option does not isolate a singer, remove speech from Solo guitar or clean up old results.

**Implementation.** `src/gui/Studio.cpp` adds a single recording type without extra controls. The worker request records `voice`. `src/exchange.py` runs the combined path and loads the named guitar track from the evidence, job directory or saved voice request. `src/guitar_evidence.py` preserves the mode on the result. The optional calibrated guitar pilot remains separate. `tests/editor_check.cpp` checks selection and the editor path. `tests/voice_guitar_check.py` replays local detector outputs in temporary jobs.

**Automation question remains open.** Astra's documented Danny Boy pass identified the first clear musical attack before selecting notes. For this Bossa Nova take there is a pause after the spoken introduction, then a guitar entrance near 8.4 s. The band detector assigns the opening a non-guitar program, which is insufficient by itself to classify speech. A possible experiment is to flag such regions for review, then compare stable pitch, harmonic changes and pluck decay with the surrounding noise floor. Test false detections alongside lost quiet notes, harmonics and muted attacks. Keep the full source clock. Inspect the accepted events, exported MIDI and assigned TAB separately. No such classifier or fixed time cut was enabled here. There is no independently annotated vocal benchmark for an Astra comparison on this take.

**Verification.** Release CTest passed score, editor and jazz. Guitar evidence, spectral review, timing, passage rollback, benchmark, GP5 effects and the 38-file tie audit passed. An offscreen editor test with `MT_SHEET_VOICE=1`, `MT_SHEET_TEST_ROOT` and `MT_SHEET_SOURCE` processed a temporary 14-second excerpt from the supplied Bossa Nova input, opened an editable guitar track named Voice to guitar and saved a temporary project. The [two-route replay](<E:/Music transcriber/Training Data/Phase 3/voice/routes.log>) retained 1,056 identical events in both modes including 24 in the first eight seconds. Run `python tests/voice_guitar_check.py build-merge/Release "<local combined job directory>"` to repeat the cached test. A [separate comparison](<E:/Music transcriber/Training Data/Phase 3/voice/prior.log>) found identical Solo guitar note hashes before and after the change. The [desktop release](<E:/Music transcriber/Training Data/Phase 3/voice/deployment.json>) was verified in build-merge.

## Phase 4 fingering comparison

On 28 December 2026 the [MIDI2Tab comparison](fingering-issues.md#comparison-on-fixed-note-data) used 2,703 notes from 21 supplied scores. Estimated shifts over five frets fell from 15 to 2. Same-string matches increased by 38 overall, with three fewer on the 18 Taylor exercises combined. Pitch and timing were unchanged. The measure covers assignments on existing notes. Detection F1, source filtering, breathing and repeated-note decisions were outside this comparison. The [preview tests](fingering-issues.md#phase-4-selection-preview) also checked boundary holds, fresh ties, protected TAB, cancel and undo.

## Independent decay tracker

**2026-12-28 · 3B.3 · Deployed. Real-world improvement remains unverified.** The reported symptoms are notes ending early or ringing too long and extra attacks. This change addresses disputed endings. Repeated-attack correction is 3B.4. The previous three-band review waits for all audible bands to fall. An octave played over the bass can keep the second partial loud after damping. This cause is confirmed in a controlled signal. The original user's Bossa Nova errors have not been individually labelled.

### Method

Astra's documented method compares nearby detector offsets, partial energy and the next string use. The following model is an engineering extension. In src/GuitarSpectrum.cpp the native helper accepts a decay request on the source clock. For each note it measures up to eight audible partials at local spectral peaks within a small tuning tolerance. It uses a centred 880-sample Hann window at 11,025 Hz, 2,048-point FFT and 110-sample hop (9.98 ms). Each partial is fit to A exp(−k1 t) + B exp(−k2 t) with nonnegative amplitudes over a grid of fast and slow rates. A projected coordinate-descent NNLS fit estimates the joint gains of active notes on overlapping frequency bins. The estimates are approximate. Collinear voices cannot be separated reliably.

The tracker stores fitted bands, state changes, masking counts, proposed release, gain and independent bands in passageReview.decay. Model rows contain harmonic number, Hz, fast amplitude and rate, slow amplitude and rate. State times are frame offsets relative to the nearest onset frame. A possible renewed pluck blocks correction. Unresolved or masked frames cannot establish a release. Require two independent drops, eight quiet frames and a corroborating gain drop. Analysis is bounded by the next pitch or string use, detector offset plus 480 ms, six seconds and the available audio. Shorter than 20 frames is skipped. Initial templates are cached for the passage. Full long-note tracking, refitting changed neighbours and signal subtraction remain later work.

src/guitar_passages.py preserves confident existing decisions. Only an earlier confident alternative from the tracker can change an ending. Existing attack, repeat, string, lock, let-ring, boundary and rollback checks still apply. The original method remains available if the native helper fails. This stage assumes the upstream pitch candidate. Speech, breathing and coincident unisons remain possible sources of ambiguity. It does not identify the instrument, retrain the model or change saved TABs.

### Tests and limits

Run tests/guitar_passages_check.py with the folder containing the compiled mt-spectrum.exe and matching scripts. The added fixture damps a bass at 950 ms while its octave continues to 1,890 ms. Without the tracker the bass ended at 1,420 ms. With it the bass ended at 957.82 ms, reducing error from 470 to 7.82 ms. The octave was preserved. Locks, let-ring, missing-helper fallback and rollback passed. The existing 36 stops stayed at 4.17 ms median and 9.43 ms p95. Native spectrum, evidence, review and timing checks passed including 48 attacks and 24 repeats. Voice and solo replay both retained 1,056 events.

The first implementation allowed an extension on Taylor track 19, TabSampler event 54 at 19.792 s. The proposed ending changed from 20.110 to 20.434 s. Track median error rose from 57.048 to 62.327 ms. A later drop does not prove continuous vibration. New extension proposals now stay in evidence. Replaying the 12, four and two recording manifests with scripts/guitar_passage_benchmark.py against the same iterative/baseline checkpoints restored track 19 to 57.048 ms. Across all 18 windows, the reported attack, repeat, merge and release metrics matched the prior Phase 3 final reports. The review alternative count increased by one on 04 and decreased by one on 34. Malone remained 194.555 ms median and 1,129.185 ms p95. The real-recording targets remain unmet. No independent Astra release labels are available. Next check musician-labelled damped bass, overlapping octaves, genuine quiet re-plucks and the original Bossa Nova bars.

Local [test evidence](<E:/Music transcriber/Training Data/Phase 3B>) includes guarded-test.log, held-first.json and the three guarded JSON reports. The native helper was compiled separately with MSVC and Qt for these checks. The build-merge desktop session held unsaved work, so the shortcut stayed on build-phrase pending Release build, CTest, replay and deployment.

**Release verification on 2026-12-28.** After the earlier session closed, build-merge Release passed score, editor and jazz (3/3), the Python regression suites, 38 GP5 tie audits, the 950 ms masked-bass test (957.82 ms) and both voice routes (1,056 identical events). The twelve-release, four-release and held-release JSON reports reproduced the guarded results across all 18 windows with matching runtime hashes. No measured gain in real-recording release accuracy. The [deployment record](<E:/Music transcriber/Training Data/Phase 3B/deployment.json>) confirms the existing shortcut now opens the tested build-merge executable with its Release working directory. The previous deployment hold is cleared.

## Repeated pluck checks

2026-12-28. 3B.4 deployed. Original Bossa Nova complaint remains open. Astra compared peaks before and after an attack. The new phase test is an engineering hypothesis. In src/guitar_passages.py a single-detector repeat on the same estimated string can be removed when the previous note covers or nearly touches it, no bands renew and the fundamental and at least one harmonic retain consistent amplitude and phase progression across four 40 ms windows. The first revision only handled redundant overlaps. The second also reconnects adjacent fragments while preserving the tail. Locks, let-ring, distinct strings and competing edits are protected. A phase-aligned quiet attack could still be mistaken for sustain. This does not identify speech or breathing.

Run tests/guitar_passages_check.py against build-phrase/Release. Both controlled false attacks were removed. Quiet and fast plucks, unisons, locks, rollback and independent releases passed. A bar-crossing rendition of the merged event produced one MIDI and one GP5 TAB attack. CTest passed 3/3 alongside evidence, timing, review, spectrum, benchmark, Phase 1 and GP effects checks. Cached Bossa Nova replay retained 1,056 events in each mode.

scripts/guitar_passage_benchmark.py counts unmatched detections 55 to 1,500 ms after the previous same-pitch detection as potential false repeats. Missed repeats use the reference sequence. Matching is one-to-one within 50 ms. The [local evidence](<E:/Music transcriber/Training Data/Phase 3B>) contains held, four and twelve reports with repeat-before, repeat-after and repeat-final suffixes and repeat-deployment.json. No new suppression fired on the 18 benchmark windows. All versions retained 2,520 matches, 693 extras, 277 unmatched repeats and 176 missed repeats. On Danny Boy the engine had 32 unmatched and 18 missed repeats versus Astra's 15 and 17. Unmatched repeats are estimates. The quality target remains unmet. Next trace player-confirmed Bossa Nova timestamps through source candidates, written ties, MIDI and playback before relaxing the rule. The shortcut and 18 runtime files were verified in build-phrase.

**28 December follow-up.** Replayed track 34 using build-phrase/Release modules and verified 624 source-window predictions. Matched the 32 unmatched repeats against Astra's attacks using the same one-to-one 50 ms pitch matcher on the full window. Ten had Astra counterparts. Of the 22 without counterparts, all 22 had two detector sources, so none could pass the singleton gate. Only seven also met same-string and gap <=25 ms conditions. Inspect 70.378, 72.214 and 119.729 seconds with surrounding audio before changing the gate. Absence from Astra is not proof of a false attack. The original Bossa complaint concerns a different performance.
