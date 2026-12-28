# Playback issues

## 2026-12-26 — Guitar harmonics and Guitar Pro RSE (open)

Reported symptom: harmonics lack realistic playback. Expected: the correct sounding pitch and harmonic tone for the string, touch point and technique.

To reproduce, mark the high E string at fret 7 as a natural harmonic in standard tuning. Compare desktop playback with the same note entered in Guitar Pro 8 with RSE enabled, then export GP5 from MT and reopen in Guitar Pro to check the marking.

Source inspection confirmed that src/gui/Transport.cpp adds 12 semitones to every harmonic and retains the MIDI instrument. src/exchange.py omits harmonic effects during GP export and import.

Read-only inspection of Guitar Pro 8.0.2-24 found GPRSE.dll, Qt 5 and proprietary dependencies, and the standard soundbank. The DLL exports C++ symbols but no standard VST2, VST3 or CLAP entry point. No public SDK or desktop embedding terms were verified. Ask Arobas Music about supported integration and licensing.

No application changes or regression runs. The comparison and GP5 round trip remain untested.

2026-12-26 follow-up: copied the installed Soundbanks directory to E:\Music transcriber\Guitar Pro 8\Soundbanks outside the repository. All 723 SHA-256 checks matched. The copy contains 350 .gp7bank archives, 372 JSON files and META. The 12-Steel bank starts with AMARCHIVE and ffprobe did not recognise it. MT uses Windows MIDI and has no bank reader. Playback from the copy remains open.

### 2026-12-26 — Missing artificial harmonics with Let ring (GP5 import verified)

Open What_a_Friend_We_Have_in_Jesus.gp5 in Guitar Pro and MT. The previous src/exchange.py ignored harmonic objects and chose only the first enabled technique, so the harmonic notes showed Let ring alone. The local file has 273 artificial and 26 natural harmonic markings, all with Let ring. The artificial harmonics specify the octave above the fretted pitch and the natural harmonics use fret 12.

The GP3–5 reader now keeps simultaneous effects in the existing technique field separated by pipes, preserves harmonic fingering and writes harmonic types with supported companion effects. src/Score.h, gui/MainWindow.cpp, Views.cpp, MuseEngraving.cpp and Transport.cpp handle combined markings, independent toggles and playback pitch. Natural fret 12 sounds at open + 12, artificial defaults to fretted + 12.

Verified the 299 source markings with Let ring before tie consolidation and after Python GP5 export/reimport. The deployed converter output passed the optional tests/score_check.cpp native parse/save/reload check. Tied fragments can combine into fewer attacks. Release score and editor CTests passed 2/2. tests/gp_effects_check.py passed against build-merge/Release including artificial + vibrato + let ring and natural + accent. The older build-phrase session remained running.

Open limitations: no listening or visual comparison, no RSE timbre, no custom artificial intervals or detailed bend curves preserved. Modern .gp/.gpx conversion is a separate path and remains unverified. Existing MT saves missing effects require reimport.

### 2026-12-26 — Jazz bank compatibility probe (open)

Earlier ffprobe failure applies to the outer archive. Run python tests/jazz_bank_check.py with the local Jazz-Guitar.gp7bank path and --gp5 followed by the local What_a_Friend_We_Have_in_Jesus.gp5 path. The read-only test parses the AMARCHIVE v1 directory and Samples.xml, then decodes each referenced Ogg with FFmpeg in memory. All 164 recordings produced nonzero PCM. The 18 natural positions have neck and bridge variants. All 26 natural markings matched. For 273 octave artificials, nearest same-string harmonic distances were 0/1/2/3 semitones for 4/65/125/79 markings. A separate scan of all 350 XML maps found 45 harmonic branches with natural children only. This does not establish how RSE renders artificial harmonics. No listening comparison, desktop integration or licence confirmation yet. No runtime changes.

### 2026-12-26 — Desktop Jazz Guitar playback (local routing verified, listening comparison open)

Previously program 26 was sent to the Windows MIDI mapper even with Jazz-Guitar.gp7bank on E. Reopen MT, open What_a_Friend_We_Have_in_Jesus.gp5, check Playback > Sound library and press Play. Expect Jazz Guitar on the program 26 track. Disable the local option to compare with MIDI.

src/gui/JazzSampler.h and .cpp read the version 1 directory and XML and use Qt Multimedia to decode 32 picked and 18 natural harmonic neck recordings in memory. The nearest matching root on the same string is resampled to the target pitch, including octave artificial harmonics. The bank remains external. Transport.h/.cpp route playback, previews, controls and note-offs and wait for initial decoding. MainWindow.cpp adds detection relative to the local Release folder, selection, status and a saved MIDI opt-out. CMakeLists.txt adds the desktop implementation and tests/jazz_check.cpp. The initial polling test starved decoder event processing and timed out. An event loop with timeout allowed all 50 samples to finish.

Release build-phrase passed score, editor, jazz and the GP5 combined effects check after runtime deployment. The mixer test exercised both articulations on all six strings, finite signal levels and release to silence. With --device and the converted local GP5, the transport opened the stereo sink, started and stopped. All 669 attacks including 296 harmonics mapped after tie consolidation. The existing desktop link was verified against the Release path, working directory and SHA-256. Running build-merge remained open.

Open: no subjective comparison to RSE, no independent licence confirmation. Only program 26 uses this bank. Artificial harmonics approximate the sound with pitched natural recordings. No other banks, amp models or installer assets were added.

### 2026-12-26 — Artificial harmonic TAB notation (resolved for octave harmonics)

In What_a_Friend_We_Have_in_Jesus.gp5, open Score + TAB at bars 2–3. MT put brackets around the stopped fret, e.g. <2>, and chord effects overlapped. The imported type was correct. Views.cpp used the same formatting for all harmonics and restarted effect placement on each chord tone. It now keeps the stopped number centred, adds a smaller <14> to the right of 2 for the octave touch, and draws shared labels once per column with AH above L.R. Natural harmonics keep their brackets. Playback was unchanged. Non-octave artificial intervals still lack source metadata.

Release build-phrase passed score, editor and jazz CTests. The GP5 editor preview passed with QT_QPA_PLATFORM=offscreen and QT_QPA_FONTDIR=C:\Windows\Fonts. Without that font directory the preview omitted text, and the Windows platform test exited 1 before capture. Visually verified 2<14>, 1<13> and separate AH and L.R. rows in the rendered score. The running build-merge was preserved. The existing desktop shortcut already pointed to the idle build-phrase Release directory and was verified after the rebuild.

### 2026-12-28 — Metronome severely out of sync (open)

The click should follow the beat throughout playback. Exact file, playback mode and offset pattern are unconfirmed. Reproduce with the metronome enabled from bar one, then seek to a later bar and compare the first and subsequent beats against on-grid attacks.

Inspection of src/gui/Transport.cpp shows ordinary attached audio uses elapsed time from the play request for clicks, while arrangement audio follows player position. Loading or buffering may introduce an offset. Score playback schedules MIDI and clicks from the same timer but sends them through separate outputs. Neither hypothesis has been verified against the reported session. Next test is to measure click and note onset differences at start and after seeking in the affected mode. No runtime changes or comparable Astra measurement yet.

User confirmed score/MIDI playback and perceived lag. Desktop Metronome.h/.cpp now own the beat schedule, accents and click output. Transport sends wood blocks via the score MIDI device or triggers a short pulse mixed by JazzSampler when sampling is active. Attached audio retains its WAV path. The separate sound-effect output was a possible source of differing latency.

Release build-merge passed 3/3 CTests before and after. tests/jazz_check.cpp now checks MIDI messages, repeated bar accents, a mid-beat start, stop and stereo pulse onset and decay. The --device smoke test passed with the local bank and metronome enabled. Verified the desktop shortcut target, working directory and executable hash. Audible improvement and Astra comparison remain unverified. Next measure loopback onset differences on the reported score, including mixed MIDI and sampler tracks where the click follows the sampler.

### 2026-12-28 — Named MIDI sound selector (open)

Track > Instrument and tuning showed only the number 26 on a jazz guitar track. The QSpinBox in src/gui/Tuning.cpp required knowing the program number. Replaced it with a Sound combo listing all 128 zero-based General MIDI names and numbers. The selected index feeds the existing preview and save paths. Guitar and bass defaults remain 24 and 33. In tests/editor_check.cpp check the loaded selection, jazz and final labels, select steel-string guitar, keep fingering and undo. Baseline build-merge Release passed 3/3 CTests. Pending Release verification and shortcut deployment. No comparable Astra UI result. Next check the selector in the rebuilt editor and audition on the user's playback device.
