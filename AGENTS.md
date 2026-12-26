# Agent instructions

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
