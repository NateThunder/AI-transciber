# GPU and CPU troubleshooting

Recorded 26 December 2026 for MT Application on Windows, AMD Radeon 780M, Vulkan SDK 1.4.370.0.

## 1. CPU activity while Vulkan is selected

**Status — Open Fret GPU execution verified. Full transcription performance remains unverified.**

The goal was to accelerate fingering on the Radeon while keeping a CPU option. The desktop app has separate processing stages. Selecting Vulkan for Auto TAB changes only the Open Fret model scoring stage. CPU activity alone does not establish that GPU acceleration failed.

| Stage | What runs where | How to check |
| --- | --- | --- |
| Open Fret scoring | The native GGML worker runs the model on Vulkan device 0 or CPU. | Run F2 → Edit → Auto TAB and read the returned backend in the status bar. On this machine the GPU result identifies Vulkan0 and AMD Radeon 780M Graphics. |
| Guitar fingering | C++ on the CPU prepares the draft, compares paths and enforces string occupancy and fret span. Built-in mode skips neural scoring. | Check the selected engine, any fallback message and note locks. A running worker may only be warming up. |
| Local Score transcription | The native MERT and SheetSage2 path can use Vulkan0. The installed Python PyTorch environments are CPU builds. | Check the processing log for the Vulkan attempt and any CPU retry. An attempt message alone does not establish success. |
| YuE2 AI Arrangement | The arrangement dialog independently selects the Vulkan or CPU build of `yue-synth.exe`. | Check the arrangement backend and render log separately. Open Fret settings do not select the YuE2 executable. |

**What changed** — Open Fret now uses a native [GGML worker](../src/vulkan/fret.cpp) to score a draft passage in parallel. The [desktop client](../src/gui/FretEngine.h) keeps the worker resident and starts a background warm-up in Vulkan mode. The [score engine](../src/Score.cpp) uses those scores alongside physical constraints.

## 2. Slow first request and warm performance

**Status — mitigated by background warm-up and worker reuse.** The first measured GPU request took about 4.6 seconds. Subsequent calls were much faster. Startup and first-use costs were not profiled separately. Switching engines or restarting the application can incur them again.

| Synthetic worker test | Vulkan0 | CPU |
| --- | ---: | ---: |
| 5 notes, warm | 6.7 ms | 4.9 ms |
| 100 notes, warm | 33–34 ms | 77–79 ms |

The GPU was about 2.3 times faster on the warm 100-note example. CPU was quicker on the five-note example. These small samples measure worker requests, excluding the editor's final phrase search, audio transcription and rendering. They do not predict full-song speed.

## 3. Fallbacks and diagnosis

**Status — both backends tested directly. Forced device failure remains untested.**

1. Use an unlocked six-string track in standard tuning with no partial capo. Keep the input, note durations and span identical across runs. Start each run from the same saved copy.
2. Compare **Open Fret (Vulkan)**, **Open Fret (CPU)** and **Built-in**. Record the requested mode, actual status message, cold and warm timings, and any changed pitches or fingerings. An existing lock anywhere on the track bypasses Open Fret for Auto TAB.
3. If Vulkan reports CPU, check device enumeration with `vulkaninfo --summary`. The worker can initialise CPU when Vulkan is unavailable. If a Vulkan request returns no reply, the client retries in CPU mode. A structured error such as unsupported tuning can go straight to built-in arrangement.
4. If the status says **Built-in TAB**, check the stated reason. Verify `mt-fret.exe` alongside the editor and `open-fret/model.safetensors` and `open-fret/tokenizer.json` beneath the same Release directory. The worker checks both file hashes. Built-in arrangement and Open Fret CPU are different paths.
5. For slow transcription, check [the transcription bridge](../src/exchange.py) separately. Directory inputs, a missing `mt-transcribe.exe` or a missing `SheetSage2-Q8_0.gguf` under `MT_YUE2_DIR` skip the native path. A failed native attempt or invalid output triggers a logged CPU retry.

**Verification** — The `build-phrase` Release editor test log recorded both Vulkan0 AMD Radeon 780M Graphics and CPU. The [editor regression](../tests/editor_check.cpp) preserved the example's pitches and onsets and assigned both disputed notes to fret 4 on both backends. The test permits CPU fallback in Vulkan mode, so inspect the device log as well as the pass result. The [fingering issue log](fingering-issues.md) tracks the remaining musical concerns.

**Still open** — Measure a representative full song by stage, test an unavailable Vulkan device and record the actual fallback. No evidence yet ties the player's awkward fingerings to a GPU or CPU difference.
