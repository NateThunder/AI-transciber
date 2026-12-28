# Danny Boy performance transcription

27 December 2026 · Example 7.5 · Track 34

The GP5 and model tests are complete. The tested Windows Release is deployed to the existing MT Application desktop shortcut. The three underlying transcription networks retain their original weights. The local [working folder](<E:/Music transcriber/Training Data/Danny Boy 34>) contains the scores, scripts, audio analysis and model outputs. Musical material stays outside Git.

## Files to open

- [Revised Astra GP5](<E:/Music transcriber/Training Data/Danny Boy 34/Danny Boy - Astra (performance timing).gp5>) contains the independent audio transcription. Its beat-time F1 was 90.54%.
- [Score-aligned GP5](<E:/Music transcriber/Training Data/Danny Boy 34/Danny Boy - Performance (score aligned).gp5>) keeps the supplied TAB positions and adds estimated performance timing.
- [Native MT project](<E:/Music transcriber/Training Data/Danny Boy 34/Danny Boy - Astra (performance timing).mt>) preserves the individual pluck times for playback in the editor.
- [Per-attack audit](<E:/Music transcriber/Training Data/Danny Boy 34/Attack audit.md>) compares each selection with the three detector streams and the reference.
- [Results for all nine recordings](<E:/Music transcriber/Training Data/Danny Boy 34/analysis/heldout-comparison.json>) list reference count, prediction count, matches, precision, recall and F1 in that order. The three withheld tests gained 2.07 F1 percentage points overall.

## Work log

- [x] Match the user's MP3 to the training pack via `index.csv`. Audio track **34** corresponds to **35_7_5_Danny_Boy_Performance.gp5**, PDF pages 62–64. File 34 in the GP5 folder is a different arrangement.
- [x] Use PyMuPDF to inspect the supplied scan. Use PyGuitarPro to read the reference. Its 37 measures contain 565 attacks and 32 tied continuations. Its fixed 90 BPM and single voice approximate the print. They do not give reliable recorded onset or release labels.
- [x] Use FFmpeg to decode the complete recording. Keep the original time origin. The first musical attack is around 12.95 seconds, after speech. Use 12.80 seconds as the start of the guitar evaluation. Count the full track separately.
- [x] Run TabSampler through the local offline guitar script, YourMT3 in Balanced CPU mode and Basic Pitch ONNX. Keep each raw output. Run the current MT combiner in `src/guitar_evidence.py` before quantisation and fingering.
- [x] Have GPT-6.3 Astra work from the recording and the three detector outputs without seeing the supplied GP5, PDF or scores. See [Astra's method](<E:/Music transcriber/Training Data/Danny Boy 34/astra/METHOD.md>). NumPy and SciPy supplied spectral and attack measurements. PyGuitarPro wrote and reopened [Astra's GP5](<E:/Music transcriber/Training Data/Danny Boy 34/astra/Danny Boy - Astra.gp5>). All 577 authored attacks round-tripped in 44 bars with 58 tie continuations. That checks file integrity. The musical choices remain estimates.
- [x] Estimate the reference timeline from the supplied GP5 and recording with coarse timing and detector landmarks, 10 ms spectral frames, monotonic sequence alignment and individual string adjustments for rolls. See `analysis/loose.py`, `labels.py` and `aligned.json`. There are 48 review flags. These timings have not been independently verified by a musician.
- [x] Run the first comparison using `scripts/transcription_benchmark.py` for one-to-one sounding-pitch matches within 50 ms. Astra's source-time estimates matched 539 of 565 reference attacks. Of these, 427 agreed on both printed string and fret. Alternative positions may be playable.
- [x] Run an initial calibration on tracks 04–06 with 72 reference attacks. Fit a regularised logistic model to attack strength, relative spectral level, detector support and velocity. Select a cutoff by leaving out one turnaround at a time. Check tracks 16–17 and 34 separately. The guitar-only Danny Boy F1 rose from 85.95% to 87.46%, but the filter lost 82 matches. Keep it out of the default app.
- [x] Verify actual GP5 beat times after reopening both scores and make a performance-timed edition using the supplied TAB.
- [x] Test a more conservative calibration on separate recordings. Record the split, results and any regressions before deciding what to adopt.
- [x] Finish the reproducibility notes and [issue log](docs/transcription-issues.md).

## Astra 6.3 decision and verification log

This log records observable actions, model outputs, rules in the scripts and checks anyone can repeat. The numbers below come from the files. A decision based on musical judgement is identified as an estimate. Rebuilding the GP5 from the saved selections is deterministic. Running the detectors alone does not reproduce Astra's selections.

### 1. Separate the blind pass from the reference

GPT-6.3 Astra worked in [astra](<E:/Music transcriber/Training Data/Danny Boy 34/astra>) using the audio and the three raw detector outputs. The independent pass had no access to the comparison results in its task. The original selection is preserved in `score.txt` and `attacks.json`. The reference-assisted work is in the adjacent `analysis` folder. The benchmark compares these two branches only after the independent transcription was saved. Both branches use the same recording, and the timing estimates share some detector evidence.

| Tool or file | What it did | What to inspect |
| --- | --- | --- |
| FFmpeg | Decoded stereo 44.1 kHz PCM and the mono 16 kHz model input. | `guitar-input.wav` and `band-input.wav` |
| TabSampler | Supplied 686 proposals including candidate string and fret information. | `tabsampler.json` |
| YourMT3 | Supplied 575 raw events from nine overlapping windows in Balanced mode on CPU. | `band-notes.json` |
| Basic Pitch ONNX | Supplied 1,030 proposals at a more sensitive setting. The local TabSampler setup also uses Basic Pitch, so agreement between these two is weaker evidence than two independent models. | `basic-pitch.json` |
| MT combined | Reconciled the three sets to 706 events, of which 673 fall in the guitar window. | `src/guitar_evidence.py` |
| Astra | Reviewed raw candidates and acoustic evidence, chose 577 attacks at 447 written positions and specified string choices, roll timing and suspected harmonics. | `astra/score.txt` and `astra/attacks.json` |

### 2. Inspect where a new pluck occurs

1. `spectrum.py` averages the stereo channels and downsamples to 11,025 Hz. It uses Hann windows of 384 and 1,600 samples, approximately 35 and 145 ms, every 110 samples. The shorter window locates changes in sound. The longer window helps separate nearby pitches. It caches the measurements in `spectra.npz`.
2. `compare.py` orders candidate events by source time, puts the detector timestamps on the same clock, and displays four-second windows alongside peaks in spectral flux. Flux measures change in the spectrum between frames.
3. `examine.py` compares the spectral peaks roughly 30–100 ms before and after a candidate. It ranks peaks by their post-attack strength minus 70% of the earlier strength. A peak already above 62% of its later level gets a sustain flag. This is evidence that the sound was already ringing. A real re-pluck can still be present.
4. `review.py` examines difficult windows more closely. Examples include 22.30–22.80 s, 65.15–65.70 s, 119.10–119.80 s, 142.50–143.30 s and 161.35–161.90 s. These are source times with narration included.
5. Astra selected individual events in `score.txt`. A distinct onset can support a second note. A sustained octave peak alone is weak evidence for a new pluck. These are judgement calls. The script does not expose a probability for each of those choices.

### 3. Make TAB and estimate note endings

- `build.py` uses standard tuning with high E as string 1. It computes frets from sounding pitch and string, subtracting 12 semitones for an inferred artificial octave. The version saved by Astra contains 14 inferred octave harmonics. The supplied GP5 explicitly marks four. The technique is uncertain.
- The script checks fret bounds and rejects two notes assigned to the same string at one written position. It reports simultaneous fretted spans over four frets for review. These checks cannot guarantee that a player can move between the shapes at tempo.
- The bass rule puts the first attack in a group below MIDI 50 in the second voice unless marked as a harmonic. That is a heuristic. The remaining attacks use the first voice. A written chord spread by more than 50 ms within a voice gets a brush marking. Exact per-string estimates stay in the JSON.
- For each attack, the script looks for the nearest same-pitch candidate from each detector within 82 ms. It compares their median ending with a sustained drop below a level based on 16% of the early peak, with a noise floor. It gives the measured decay more weight when fewer than two detectors agree. It caps the result at the next use of that string and handles the final chord separately. Velocities are estimated from the early spectral peak and limited to 47–111.
- Astra used a two-quarter pickup, two voices, local tempo changes and a final tied bar. Its 44 bars differ from the reference's 37. Compare sounding attacks on the recording clock. Comparing bar numbers directly would mislabel correct notes.

### 4. Check the written file

Astra refined subdivisions after the first export. The source attack times, pitches and positions stayed fixed. PyGuitarPro reopened the final GP5 and recovered all 577 expected attack tuples including tick, voice, sounding pitch, string and fret. The final file has 58 tied continuations. Each populated voice fills its bar. The same-string overlap check passed. The score lasts about 153.32 seconds from its first attack. No native Guitar Pro listening test or human playability check was performed.

The printed version is a separate edit of the supplied GP5. `analysis/edition.py` fits local tempos to the estimated timing and adjusts dynamics conservatively. It preserves the 37 bars, the printed attacks, ties, playing positions and encoded effects. The tempo map has 154 changes. The reference edition cannot establish recognition accuracy because it starts from the answer key.


### 5. Check every note against the recording and the reference

The local [attack audit](<E:/Music transcriber/Training Data/Danny Boy 34/Attack audit.md>) contains 577 rows, 26 unmatched reference attacks and 69 decisions made by the second filter. The [machine-readable version](<E:/Music transcriber/Training Data/Danny Boy 34/Attack audit.json>) stores the individual measurements, proposals and identifiers. The following are observations from those files.

| Time from start | Evidence | Outcome |
| --- | --- | --- |
| 12.95 s | The first sounding pitch agrees. The string and fret differ. | Count the pitch match and record a position difference. The printed position is one playable option. |
| 51.31 s | The three raw detectors support the pitch Astra selected within 21 ms. At 51.32 s the supplied TAB gives a pitch two semitones higher with weak acoustic support. | Keep the discrepancy as a miss and an extra in the strict score. Flag bar 12 for a musician to check. The reference was not silently corrected. |
| 63.09 s | There is no same-pitch detector proposal within 82 ms. Astra's selection agrees with the supplied TAB and its estimated onset within 10 ms. | This is one observed recovery outside the raw proposals. It does not establish a general recovery rate. |
| 118.57–119.16 s | The notes of a spread chord arrive separately. Some share one written beat in the Astra score. | Two source-time matches around 118.94 s and 119.01 s fall outside 50 ms at their shared GP5 beat. Retain the individual estimates in JSON. |
| 161.04–161.30 s | The upper notes of the closing chord arrive over about a quarter of a second. | The common written beat loses timing detail. Playback may depend on the reader's handling of the brush mark. |

Of the 577 chosen attacks, 472 have same-pitch proposals from all three streams within 82 ms, 95 have two, nine have one and one has none. These are retrospective support counts. The 82 ms search used for candidate inspection is wider than the 50 ms scoring tolerance.

### 6. Separate recognition from GP5 timing

`analysis/compare_files.py` integrates the tempo events from the reopened scores and places the first pluck at 12.95 s. A tie does not count as an attack. Each reference attack can match at most one same-pitch prediction within 50 ms. Precision measures the fraction of predictions that matched. Recall measures the fraction of the 565 reference attacks found. F1 is their harmonic mean.

| Version | Predicted | Matched | Extra | Missed | Precision | Recall | F1 | Matches at 100 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Astra source-time choices | 577 | 539 | 38 | 26 | 93.41% | 95.40% | 94.40% | 541 |
| Original Astra GP5 beats | 577 | 427 | 150 | 138 | 74.00% | 75.58% | 74.78% | 494 |
| Revised Astra GP5 beats | 577 | 517 | 60 | 48 | 89.60% | 91.50% | 90.54% | 530 |
| Reference-assisted GP5 beats | 565 | 519 | 46 | 46 | 91.86% | 91.86% | 91.86% | 536 |

- The first GP5 preserved all selected notes. Writing them into beats reduced the number of matches by 112. Its internal 95th-percentile absolute onset discrepancy was 134 ms.
- `analysis/retime_astra.py` changed tempos using only the saved Astra attack times. It fits a piecewise tempo curve to each group's median onset, penalises excessive changes and corrects accumulated rounding drift. The revised file has 245 tempo changes. Their range of 24–200 BPM reflects attempts to fit rubato and imperfect written subdivisions. This density can make the score cumbersome to edit.
- All original Astra notes, ticks, voices, frets, ties, harmonics and velocities are preserved. The 95th-percentile internal timing error fell to 32.6 ms. The revised score recovered 90 matches on net. It remains 22 short of the source-time benchmark. This revision was prompted by the first comparison, so it is a development result.
- The reference-assisted row measures how well the edited score encodes the same alignment used to make it. It cannot be used to assess pitch recognition. Neither beat-time test simulates a player's brush delay.
- In MT's Release score check, the first reference edit reopened with 569 attacks. Four held strings in bars 14, 17, 25 and 29 had gaps between the note and its continuation. The fixed edition adds 16 tie continuations across those gaps. The original 597 positions remain. It reopens with 565 attacks. Both Astra files reopen with 577. All three checks compare tick, sounding pitch and string after tie consolidation.
- MT's current GP5 importer reads the initial tempo and omits the local tempo events. Use a reader that supports GP5 tempo changes to hear the fitted timing. These tests measure the written GP5 map. A native Guitar Pro rendering remains untested.


## What changed in the automatic model

The MT model now has a second, optional result. It ranks the reconciled attacks using a small, locally fitted logistic regression. TabSampler, Basic Pitch and YourMT3 keep their existing weights. Astra's note choices do not enter the training labels. The supplied GP5 attacks aligned to the recording provide the labels.

### Pilot A exposed a recall problem

- Train on tracks 04–06 only. There are 72 reference attacks and 94 combined detections in the guitar windows. Fit a ridge logistic model with penalty 3, leaving out one exercise at a time to choose a threshold. Keep at least 95% of pooled baseline matches during that test. The selected threshold was 0.70.
- On track 34, the original combiner matched 532 attacks with 141 extra and 33 missed. Pilot A matched 450 with 14 extra and 115 missed. Precision rose from 79.05% to 96.98%, while recall fell from 94.16% to 79.65%. That loss of 82 matches made the setting unsuitable for the default workflow.
- Track 34 became development data after this inspection. No Danny Boy variation is used as a fresh test for Pilot B.

### Pilot B favours retaining quiet notes

- Add the complete performance on track 34 to tracks 04–06. Fit once on the turnarounds and evaluate on Danny Boy, then reverse those roles. Select a cutoff that retains at least 99% of baseline matches in each of those two validation groups while maximising their mean F1. Refit on both groups together. The 99% validation rule applies only to those two groups.
- The four features are velocity divided by 127, a YourMT3 support flag, the rise across the first three partials and their level relative to the strongest local spectral bin. The window is 128 ms, sampled at five offsets around the attack. Harmonic weights are 0.60, 0.25 and 0.15. The model uses a 16 kHz mono PCM16 input.
- The fitted intercept is −7.4360789. The feature coefficients in the order above are 10.7177686, 3.0525428, 0.480911 and −0.163192. The output is a ranking score. A value below 0.14 defers the note in the alternate result. The filter cannot add a note that all earlier stages missed or repair a bad release.
- On Danny Boy, Pilot B deferred 69 guitar-window events. Of those, 67 were unmatched and two previously matched the reference, around 81.449 s and 155.372 s. The latter two remain in the primary version. F1 improved from 85.95% to 90.68% on this training recording. One turnaround regressed from 92.06% to 91.80%.
- The implementation reads a small region of audio for each event. It retains pitches outside MIDI 40–88 without filtering. A missing or incompatible WAV leaves the primary result intact. It suppresses a duplicate or empty alternate.

### Frozen test results

The three evaluation recordings below were excluded from fitting and cutoff selection. Tracks 13 and 14 are related blues studies and stay together. Track 37 is the reserved full performance of Bhai Bhai Blues. Each matched attack counts separately, including attacks inside chords. Figures are pooled by note count. The two families share a player, recording collection and transcription method with the development data.

| Track | PDF pages | Window starts | Reference | Matched before → after | Extras before → after | Guitar F1 before → after | Full-file F1 before → after |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 13 · Example 4.6 | 27–28 | 22.75 s | 151 | 141 → 141 | 28 → 18 | 88.12 → 90.97% | 73.82 → 77.90% |
| 14 · Example 4.7 | 29–30 | 28.94 s | 162 | 150 → 149 | 31 → 16 | 87.46 → 91.13% | 70.42 → 74.31% |
| 37 · Example 8.1 | 74–79 | 18.74 s | 1,026 | 910 → 907 | 182 → 137 | 85.93 → 87.63% | 83.18 → 85.00% |
| Pooled guitar windows | | | 1,339 | 1,201 → 1,197 | 241 → 171 | 86.37 → 88.44% | |

**The measured trade-off is 70 fewer unmatched detections and four additional misses.** Precision rose from 83.29% to 87.50%. Recall fell from 89.69% to 89.40%. Counting one addition per miss and one deletion per extra gives 379 → 313 attack edits. This does not measure human editing time or finger, duration and notation corrections.

The guitar window begins 150 ms before the first aligned reference attack and runs to the end of the recording. Full-file figures include additional material outside the printed performance, such as speech and opening sounds. The supplied print and recordings may differ. Alignment uses the score, waveform and coarse landmarks informed by detector outputs. Its errors may favour a detector. The scan checks covered the example identities, layout and selected passages. They did not verify every attack by ear. On track 37, 39 of 1,026 reference attack estimates have weak spectral support under the alignment threshold. Release accuracy, harmonic classification and exact left-hand playability were not scored.

The two early checks on tracks 16 and 17 rose from a pooled 76.74% to 84.62% F1. Both had already been inspected during Pilot A, so they are excluded from the fresh-test totals. Fitting the three neural networks on this collection alone is premature. A separate player and recording setup with musician-checked labels would be a stronger next test.

### Listening in MT Application

The [native MT companion](<E:/Music transcriber/Training Data/Danny Boy 34/Danny Boy - Astra (performance timing).mt>) carries Astra's individual onset and release estimates in performance offsets and gates, using local bar tempos. It starts at the first guitar attack, with the spoken lead-in removed. After save and reopen the maximum timing discrepancy against those estimates was 1.37 ms for attacks and 1.39 ms or less for releases. This is a storage check. The release estimates themselves remain uncertain.


## Reproduction and verification

### Local inputs and programs

The original MP3 and GP5 are unchanged. All paths below are local. The user-supplied PDF sits beside the MP3. The right-hand drills and the combined book GP5 were excluded.

- Audio is in `C:\Users\NSome\Downloads\99650MEB\The Martin Taylor Guitar Method\34 Example 7.5 _ Performance Version.mp3`.
- The supplied score is in `C:\Users\NSome\Downloads\Martin_Taylor_GP5_Training\gp5\35_7_5_Danny_Boy_Performance.gp5`.
- The [analysis folder](<E:/Music transcriber/Training Data/Danny Boy 34/analysis>) contains the two calibration profiles, waveform measurements, scripts, independent comparison results and validation logs. The [Astra folder](<E:/Music transcriber/Training Data/Danny Boy 34/astra>) preserves the initial GP5, measurements, selected events and build scripts.
- The full-band environment used Python 3.12.14, NumPy 1.26.4, SciPy 1.17.1, SoundFile 0.14.0 and PyTorch 2.5.1 CPU. The score and document checks used Python 3.13.7, PyGuitarPro 0.11, NumPy 2.4.4, mido 1.3.3 and PyMuPDF 1.27.2.2. The Windows build used CMake, Visual Studio 2022, Qt 6.12, windeployqt and CTest.
- Reference alignment starts with `loose.py` for track 34. `labels.py` refines spread chords and aligns the short exercises. `blues_labels.py` handles tracks 13–14 and `long_labels.py` handles track 37. `calibration_inputs.py` and `blues_inputs.py` run the local detectors for the additional recordings. They reuse existing outputs.
- `gate.py` extracts the four features. `pilot.py` fits the first profile. `conservative.py` trains the second. `verify_model.py` checks the deployed implementation against the frozen profile on all nine examples, verifies the primary remains intact and checks that each alternate imports with the expected event count.
- `edition.py` makes the score-aligned GP5. `retime_astra.py` makes the revised independent GP5 using the original Astra file and its attack JSON. `compare_files.py` measures the GP5 timing and checks MT round trips. `ledger.py` writes the per-event audit and `mt_companion.py` writes the native copy.

### Repeat checks with the existing local evidence

From the MT Application repository root, these PowerShell commands re-evaluate the saved predictions and regenerate the derived reports. They leave the downloaded originals and base network weights alone.

```powershell
$env:WORK = 'E:\Music transcriber\Training Data\Danny Boy 34'
$analysis = Join-Path $env:WORK 'analysis'
$runtime = 'E:\Codex\SheetSage2\outputs\SheetSage2'
$python = Join-Path $runtime '.runtime\full-band\Scripts\python.exe'
$env:PYTHONPATH = "$PWD\build-phrase\Release;$PWD\scripts;$runtime\LocalScore"
$env:PYTHONUTF8 = '1'
python "$analysis\compare_files.py"
& $python "$analysis\verify_model.py"
& $python "$analysis\ledger.py"
python tests/guitar_evidence_check.py build-phrase/Release
python tests/benchmark_check.py
python tests/phase1_check.py build-phrase/Release build-phrase/Release/score_check.exe
python tests/gp_effects_check.py build-phrase/Release
ctest --test-dir build-phrase -C Release --output-on-failure
```

### Desktop checks completed on 27 December 2026

- [x] Build the inactive build-phrase Release and deploy its Qt dependencies. Score, editor and jazz passed, 3/3. The Python checks passed for benchmark matching, harmonic and tied releases, GP effects, protected primary output, optional-filter fallback, edge padding and import.
- [x] Run a fresh 30-second track 34 preview with MT_SHEET_COMBINED and MT_SHEET_EXPECT_PILOT enabled. The editor test checked that the original result was selected first, the pilot appeared second with its own file, and the opened track was editable with source timing and could be saved.
- [x] Open the revised Astra GP5, the score-aligned GP5, the native MT project and the calibrated JSON in the Release editor test. Editing, undoing, saving and reading back the project passed for each. See [import checks](<E:/Music transcriber/Training Data/Danny Boy 34/analysis/editor-import.log>), [model checks](<E:/Music transcriber/Training Data/Danny Boy 34/analysis/verify-results.log>) and [GP5 scores](<E:/Music transcriber/Training Data/Danny Boy 34/analysis/gp5-comparison.json>).
- [x] Verify the runtime files and both Python scripts. Switch the existing desktop shortcut to build-phrase Release. Reopen the shortcut definition and verify its target, working directory and executable SHA-256 against the tested build. The [deployment record](<E:/Music transcriber/Training Data/Danny Boy 34/analysis/deployment.json>) gives the exact path and hash. No older MT instance was running.

To try the pilot, select **Guitar / bass TAB**, leave **Solo guitar** selected and create a score. The original opens first. Choose **Calibrated solo guitar (pilot)** in the results list and open it to compare. If both views would be identical, or the filter would discard everything, the editor only offers the original. The alternate file retains deferred attacks under `calibration.deferred`. The complete candidate evidence remains in the primary file.

The roadmap remains at 4/16 tasks verified, 25% overall. Phases 1 and 2 are complete under their defined checks. Phase 3 remains open at 0/2. This experiment covers attack ranking. It does not settle sustained overtones, deliberate octave dyads, delayed octave plucks or release accuracy on held-out excerpts.


## 27 December 2026 · Bossa Nova follow-up

Track 35 used the original combined job, the supplied Example 7.6 GP5, Python, NumPy, PyGuitarPro, the MT benchmark matcher and the Release editor. The new local audio check deferred six likely false repeats and changed 58 endings. [Review each timestamp](<E:/Music transcriber/Training Data/Danny Boy 35 - Bossa Nova/Changes.md>) or see the [issue log](docs/transcription-issues.md). Listening verification remains open.

## 27 December 2026 · Phase 1 and 2 refinement

PyGuitarPro, the Release score checker and the new GP5 audit verified 38 supplied files after correcting interrupted ties. The benchmark suite replayed 12 fixed inputs and checked both default and pilot results. FFmpeg, YourMT3, Basic Pitch and TabSampler provided two fresh exercises. PyMuPDF and the supplied scan verified the exercise identities. NumPy and SciPy aligned their printed dyads with the audio. See the [results, limitations and commands](docs/transcription-issues.md#2026-12-27--phase-1-and-2-refinement). The default combined stream retained all 2,237 matches and deferred 71 unmatched proposals.

## 28 December 2026 · Phase 3

The local spectral review is active on new combined guitar runs. FFmpeg, TabSampler, Basic Pitch and YourMT3 supplied predictions and audio. NumPy measured onset changes, sustained energy and partials. A separate SoundFile and SciPy analysis used the supplied MP3s and GP5s for approximate time labels. PyMuPDF was used to check the corresponding scanned exercises. The [verification log](docs/transcription-issues.md#2026-12-28--phase-3-audio-verification) lists the rules, benchmark limits and reproduction commands. [Local measurements](<E:/Music transcriber/Training Data/Phase 3/results-evidence>) include the alternatives for recordings 18, 26, 27 and 28 in that order.

The four fresh excerpts showed no change in pooled F1 or median release error. The 12 earlier recordings gained one match and had two fewer extras. The controlled release checks passed. The harmonic passages still need listening review.

## 28 December 2026 · Native Phase 3 review

I ported the measurements in Astra's local `spectrum.py`, `compare.py`, `examine.py` and `review.py` to [GuitarSpectrum.cpp](src/GuitarSpectrum.cpp). CMake and MSVC built the Qt Core console helper. The [Python review](src/guitar_review.py) applies a new sustain rule and keeps deferred events in the local evidence. The previous release scripts were saved separately. I used SciPy and NumPy to compare the original spectral cache with the [native diagnostics](tests/guitar_spectrum_parity.py), then ran the [isolated comparison](scripts/guitar_native_benchmark.py) on frozen predictions. I checked a track 26 result through the desktop pipeline, CTest, the timing and GP5 tests, and verified the shortcut and deployed files with PowerShell.

Across the 16 existing recordings there were 54 fewer extras, no lost matches and no improvement in missed notes or release timing. The added audio review took about 4.45 seconds in total. The [report](docs/transcription-issues.md#phase-3-native-spectrum-verification) records thresholds, limitations, commands and evidence.

## 28 December 2026 · Phase 3 passage review

I used Astra’s independent source-time choices as the Danny Boy comparison and reviewed its documented method for uncertain attacks, ringing voices and release boundaries. The new [passage review](src/guitar_passages.py) uses the native measurements and NumPy to check separate pitch envelopes and nearby phrases. It keeps a reversible history for each local pass. CMake and MSVC built the Release. The [controlled tests](tests/guitar_passages_check.py) exercise quiet attacks, overlaps, gaps and rollback.

For the [per-pass comparison](scripts/guitar_passage_benchmark.py), I ran the previous release in a separate process and checked the initial checkpoint against it. I inspected Taylor examples 5.4 and 5.5 with PyMuPDF and prepared approximate timings using the supplied scores, SoundFile and SciPy. FFmpeg, TabSampler, YourMT3 and Basic Pitch supplied the two additional takes. A track 26 desktop job and editor import checked the deployed path.

Across 18 recordings the new pass removed 11 unmatched detections and preserved every prior match. Danny Boy reached 89.49% source-time F1 against Astra’s 94.40%. Missed repeats and possible merges were unchanged. The [Phase 3 report](docs/transcription-issues.md#phase-3-iterative-acoustic-review) records the tests, known limitations, measurements and commands.

## 28 December 2026 · Offline source study

I replayed the existing detector outputs and used YAMNet with LiteRT in an isolated folder, plus the installed six-stem Demucs model in WSL. I compared 18 introductions, 17 score-aligned performances and a controlled speech overlap. The [source study](docs/transcription-issues.md#speech-and-guitar-source-experiment) records the results, limits and replay steps. No filtering was deployed.

## 28 December 2026 · Voice to guitar

Added a named recording option to Guitar / bass TAB. Solo guitar and Voice to guitar share the existing detection and review rules. The editor test used a temporary Bossa Nova excerpt, and the cached comparison preserved all 1,056 events in both modes. Existing TABs were untouched. The [verification record](docs/transcription-issues.md#voice-to-guitar-recording-type) describes the checks and a possible future speech and noise experiment.

## 28 December 2026 · Phase 4 MIDI2Tab

Checked the local Martin Taylor PDF and GP5 index against the turnaround, tenths and bass studies. Used PyMuPDF for page review, the local exchange importer for temporary score fixtures and C++/Qt for before-and-after assignment on identical notes. The Astra comparison used the supplied 577-note score. Python compared string choices, shifts, reach and held notes. MSVC/CMake, Qt Test, CTest, the Python regression scripts, windeployqt and PowerShell verified the Windows Release and shortcut. The [fingering report](docs/fingering-issues.md#phase-4-phrase-search) records the recipe, regressions and limits. No audio model was retrained.

## 28 December 2026 · Independent decay

Used the recorded Astra method as a baseline. Added two-rate partial fitting and joint nonnegative gain fitting in the C++ spectrum helper, then integrated results with Python passage review. MSVC, Qt, NumPy and the local benchmark scripts tested known stops and 18 recording windows. The [decay report](docs/transcription-issues.md#independent-decay-tracker) records the failed extension experiment, safeguards, remaining limitations and deployment status.

## 28 December 2026 - Repeated plucks

NumPy phase continuity, native spectral review, Python replay, MIDI/GP5 checks and Qt Release tests are documented in the [repeat report](docs/transcription-issues.md#repeated-pluck-checks). The controlled result did not improve the 18-window recording benchmark.
