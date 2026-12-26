# Guitar transcription audit | 26 December 2026

**Verdict.** Start with the TabSampler **Guitar Part** for continuity. Use YourMT3 to find missing attacks and independent voices. Resolve competing detections before string assignment. The biggest measured problems are repeated detections across instrument labels, missing passages and a separate GP5 writer that cuts notes short.

## 1. GPT-6.3 Astra versus the current system

| Component | What it sees | Appropriate job |
| --- | --- | --- |
| GPT-6.3 Astra with audio input | A recording explicitly attached to a request | Review questionable passages for a new pick, ringing note, slide, other sound or uncertainty. Test against human judgements. |
| MT's current [AgentPanel](../src/gui/AgentPanel.cpp) | Text and score JSON. The context removes audio and render paths. The request has no audio bytes. | Discuss the score. It currently cannot compare that score with the sound. |
| MERT / SheetSage2 | Recording | Beat map, structure, harmony and lead estimate. Its melody MIDI is not the guitar performance. |
| YourMT3 | Recording in overlapping windows | Estimate pitches, times and instrument programs. One performance can attract several labels. |
| TabSampler | Guitar audio, optionally separated from a mix | Estimate attacks, releases and string/fret locations. Check competing assignments and noise. |
| Open Fret + MT | Note events and candidate positions | Choose strings and constrain playability. No waveform reaches this step. |

[OpenAI's audio input guide](https://developers.openai.com/api/docs/guides/audio-understanding) describes music understanding in the Responses API. This is a comparison of capabilities. No recording was sent to an external service and no direct Astra listening benchmark was run. The measurements below use local waveform analysis and saved event files. No human-labelled reference was available.

## 2. What was compared

Local source: Russell Malone Plays You Send Me, video ID zfGAn-xm1Ss. The saved M4A files from all three jobs have identical SHA-256 hashes. Duration 127.269 s. The 16 kHz mono analysis signal correlates above 0.99999 with the latest band-input WAV. Above a -55 dBFS short-window RMS threshold, activity spans roughly 4.07 to 117.28 s.

| Job suffix, local time | Input and output | Configuration |
| --- | --- | --- |
| 152105_c751f8 | Latest solo guitar / TAB | YourMT3 Balanced, 20 s windows, 12 frets, playable, techniques requested |
| 151204_b893db | Latest Guitar score | TabSampler full recording mode with separation |
| 150340_29fb45 | Both generated in one job | YourMT3 High, 12 s windows, 12 frets, playable. TabSampler isolated mode |

The paired job checks whether the result persists when settings change. It does not isolate the effect of each setting. The 24-fret TAB field in the guitar-only request does not imply that the TAB exporter ran.

### MIDI integrity

- All three song_melody.mid files are identical, with 228 note-on events. The beat files also match. This is the lead estimate, separate from both guitar parts.
- The latest seven band-section MIDI files contain 956 positive-velocity note-ons before handling boundary overlap. The paired job has 944 across eleven files. Applying the backend's window ownership rule reproduced all **883** and **821** saved event starts, pitches and programs respectively. Do not concatenate those MIDI files.
- The latest 883 events consist of 562 program 48, 316 program 24 and 5 program 0. All velocities are 100. These are classifier labels, not proof of multiple musicians. Rejecting non-guitar labels would discard potentially useful notes.

## 3. Repeats and timing before fingering

A close repeat means consecutive detections of the same MIDI pitch starting within 80 ms across all programs. That flags candidates, including genuine unisons. It is not a count of confirmed mistakes.

| Raw input | Events | Close repeats | Same-pitch overlaps | Under 80 ms | Median duration | At least 500 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Latest YourMT3 Balanced | 883 | 119 | 166 | 71 | 250 ms | 190 |
| Latest TabSampler full | 623 | 1 | 0 | 20 | 313 ms | 190 |
| Paired YourMT3 High | 821 | 135 | 174 | 54 | 260 ms | 190 |
| Paired TabSampler isolated | 613 | 2 | 0 | 27 | 313 ms | 199 |

Of the latest 119 close pairs, 115 crossed program labels, 112 were specifically programs 24 and 48, and 113 overlapped. These categories overlap. Moving to High recovered some passages but increased the close-repeat count.

Matching the latest two streams one-to-one by pitch and nearest onset within 60 ms yielded 420 pairs. Their median absolute attack difference was **14.6 ms**, compared with **158.9 ms** for duration. Of these, 133 were longer by over 100 ms in YourMT3 and 123 longer by over 100 ms in TabSampler. In the paired job, 417 matches gave 14.8 ms and 143.9 ms respectively. Once both engines find the same event, release timing is a much bigger disagreement than attack timing.

### Check these passages first

| Time in original audio | Evidence | Review decision |
| --- | --- | --- |
| 0:05.11-0:05.62 | TabSampler has a gap. Both YourMT3 runs sustain through it. No separate strong attack detected inside. | Check for a missing tail, not a new pick. |
| 0:39.48-0:40.10 | Balanced is empty. Full TabSampler has 3 starts and High has 2. | Compare with alternate windows. |
| 1:21.05-1:23.11 | Balanced has no sounding event. Full and isolated TabSampler each have 8 starts. High has 10. The recording has 11 transient candidates. | Highest-priority dropout. It is already present before guitar fingering. |
| 1:24-1:30 | Balanced has 54 events and 19 close repeats. Full TabSampler has 30 events and no close repeats. | Best comparison for flutter and doubled attacks. |
| 1:45.14-1:45.98 | A further near-empty Balanced passage. High and TabSampler both show activity. | Check coverage before imposing a chord or silence. |
| After 1:57.28 | Full TabSampler has 2 more starts in the quiet tail. Isolated has none. | Suppress unsupported tail detections, keeping real decays. |

The full TabSampler stream also has 83 adjacent same-string overlaps, 42 over 100 ms. Treat its release times and string predictions as suggestions. Same-string overlap is a different measure from same-pitch repetition.

## 4. Two separate causes of broken flow

### A. Editor route and MIDI playback

The latest solo request prefers band-notes.json. [read_v1](../src/exchange.py) combines exact pitch/start matches only, leaving 882 events. [Quantisation](../src/Score.cpp) keeps performance offsets. The enhanced arrangement pass uses written ticks for occupancy. Default [playback](../src/gui/Transport.cpp) restores source timing and clears techniques for notes with source timing. The rendered string and the MIDI channel are different concepts. Two strings on the same track can still play the same pitch on one channel, and an earlier release can interrupt the later note on some synths.

I replayed the fresh import processing path in an isolated scoring harness using the project's parser, quantiser, Open Fret Vulkan worker and arrangement code. Standard tuning, no capo, 12 frets and the saved span of 6 were used. This is a reconstruction of processing from saved input, not a capture of unsaved edits or a recording of the user's speakers.

- Result: 771 notes, 111 omissions and 89 octave changes relative to the 882 input events.
- 64 close repeats remained. Only 3 were on the same string. A same-string-only rule would miss most of them.
- 92 adjacent same-pitch overlaps remained. In 69 instances the first release fell strictly inside the later note. This flags a playback risk, not 69 proven audible cutoffs.
- No slide marks were present in these imported streams. A slide can still have been misdetected upstream. The data does not support blaming slide playback for most of the doubling.

### B. Files written to disk

Count tied continuations as one sounding note. For TabSampler use only Guitar Part and the GP5 tempo changes. Do not add its alternate Chord Melody part to the performance.

| GP5 file / part | Attacks | Tie continuations | Median duration | At least 500 ms |
| --- | ---: | ---: | ---: | ---: |
| Latest Guitar_Bass_Tab.gp5 | 681 | 0 | 240 ms | 1 |
| Latest Guitar_score.gp5 / Guitar Part | 606 | 856 | 283 ms | 156 |
| Paired Guitar_Bass_Tab.gp5 | 690 | 0 | 240 ms | 1 |
| Paired Guitar_score.gp5 / Guitar Part | 596 | 927 | 323 ms | 171 |

- **TAB writer:** external LocalScore/tab_score.py, build_tab, assign_fretboard and write_gp5. The writer snaps starts to sixteenths at a single 125 BPM, combines chord ends, truncates at the next event or bar, then selects a single power-of-two duration. It does not continue the leftover duration with ties. Among 681 matched export attacks, 286 were over 100 ms shorter than their raw counterparts. Of the matched raw notes, 162 lasted at least half a second. The duration loss is not explained solely by fewer exported notes.
- **TabSampler writer:** LocalScore/guitar_score.py uses a beat grid and ties. Guitar_score.gp5 also contains a separate 403-attack Chord Melody arrangement. Both tracks are unmuted. Solo Guitar Part before judging timing or apparent doubling.
- **GP import:** exchange.py read_gp reads the opening 108 BPM but does not apply the 24 later tempo changes in the latest Guitar_score.gp5. The last Guitar Part release maps to 117.03 s with changes versus 129.44 s in MT's flat-tempo import. This affects direct GP5 import, not tabsampler.json. Fixing the importer prevents a good performance drifting by about 12.4 s.
- **Flow check:** between 1 and 115 s, in note-free gaps of at least 100 ms, the source was above -35 dBFS for about 19.7 s in the TAB GP5 versus 8.0 s in the tempo-aware Guitar Part. Other sounds and reverberation can also exceed that threshold.

## 5. Tested improvement before string assignment

I tested temporary, in-memory alternatives using the same 12-fret and span settings. The application, source files and saved outputs were not changed. All rows below were scored on Vulkan0, Radeon 780M.

| Candidate rule | Inputs to arranger | Final close repeats | Early release risks | Octave shifts | Arranger omissions |
| --- | ---: | ---: | ---: | ---: | ---: |
| Current exact-start rule | 882 | 64 | 69 | 89 | 111 |
| 30 ms + overlap and attack checks | 836 | 43 | 52 | 75 | 98 |
| 60 ms + overlap and attack checks | 785 | 15 | 25 | 63 | 89 |
| 80 ms + overlap and attack checks | 780 | 12 | 25 | 64 | 87 |
| **60 ms + checks + one corroborating TabSampler attack** | **797** | **18** | **29** | **69** | **94** |

The 60 ms rule grouped only equal pitches from different programs, with at least half the shorter duration overlapping and no chaining beyond the window. It kept candidates separate if the audio indicated two attacks or if TabSampler had multiple nearby same-pitch attacks. For the test, grouped events used the mean onset and latest end. Velocities were identical. Six candidate groupings were vetoed by the transient test. Of 98 remaining pairs, 86 also had one TabSampler match within 60 ms of their mean onset.

**Recommended first trial:** automatically combine only the 86 corroborated pairs and flag the other 12 for review. This reduced the close-repeat indicator by 72% and early-release risks by 58%. It does not prove every merge is correct. Three same-string close repeats remained, as before. The preview still needs a separate slide and re-pick review. Raising the fret limit from 12 to 24 in this conservative trial changed 18 repeats to 19, so widening the fretboard is not the main remedy.

## 6. What to improve, in order

1. **Preserve separate detections until duplicate review.** Keep program, original timing, velocity and string evidence. Score duplicate candidates before solo flattening and quantisation, then pass one event per supported attack to Open Fret. For future tests, compare a tempo-aware window around one eighth of a quarter note, capped at 60 ms, with the fixed windows above. Do not apply a blind threshold to deliberate repeats.
2. **Recover missing passages selectively.** Detect audio-active regions with no supported events. Recheck those regions with alternate window boundaries and TabSampler. Keep a candidate when independent evidence supports it. Do not simply union both streams. The 81-83 s dropout is near a 20 s window boundary, but the boundary has not been proven causal.
3. **Separate note attack, sustain and re-pick.** Track the original pitch's partials through the disputed tail. End the note at a supported release, damping or a genuine new attack. Use continuous pitch movement to flag slides. Avoid a global longest-duration rule. If evidence conflicts, preserve both options for review.
4. **Keep independent releases through export.** Split beats at attacks, releases, tempo changes and bars. Tie only the strings still ringing. Preserve the GP tempo map on import and default to one performance part when a second part is an alternative arrangement.
5. **Validate before retraining.** Label a sample of the disputed passages by ear. Include intentional fast picking, slides, held bass under changing upper voices, quiet tails and genuine unisons. Score false merges, missed attacks, release error and GP round-trip drift on held-out recordings. Use Astra as a blind reviewer of short, explicitly supplied clips if desired. Do not use either engine as ground truth.

## Measurement notes

- Audio features used a mono 16 kHz decode of the local M4A. Transient screen: 32 ms Hann frames, 5 ms hop, positive log spectral change over 10 ms, smoothed and compared with the local median. Peaks were separated by at least 35 ms. Of 118 non-simultaneous close pairs in Balanced, only 7 had two separate nearby peaks at the permissive setting. The detector cannot resolve attacks closer than its spacing, and chord tones share transients. A missing second peak alone is insufficient to merge.
- Release check: compare same-pitch onsets within 60 ms where one source extends at least 220 ms further and there is no intervening same-pitch attack. In 120 ms Hann windows, track the first four partials against flanks 16 Hz away. Require at least two supported partials, amplitude at least 10% of initial peak and 1.5 times the flank level for at least half the tested frames. Start 60 ms after the earlier release and examine up to 200 ms, ending at least 60 ms before the later release.
- Of 68 eligible cases where YourMT3 was longer, 43 showed sustained harmonic evidence. Where TabSampler was longer, 46 of 63 did. On raw YourMT3 versus its own GP5, 115 of 171 eligible cases showed sustained evidence after the GP release. Varying the flank ratio from 1.35 to 1.75 changed that last count from 125 to 105. Harmonics can belong to other voices or room decay. This is evidence for review, not a labelled accuracy score.
- Matching is greedy by smallest absolute onset difference, one-to-one at identical pitch. Raw versus GP comparisons use 75 ms to allow for grid rounding. The flow and release measurements use the file tempo map, not the current GP importer. Results describe this recording only.
