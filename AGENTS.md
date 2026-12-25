# Agent instructions

## Browser demo

- Maintain one C++20 and Qt Widgets codebase with Windows and Qt WebAssembly targets. Share the score model, editing commands, score and TAB canvas and piano roll. Show the resizable piano roll below the score in the demo.
- Use the single-threaded Qt WebAssembly kit with its matching Emscripten version. Keep Windows MIDI, MuseScore subprocesses, Python and local transcription in the desktop target. Use the built-in notation renderer, Web Audio and browser file APIs for the demo.
- Keep the demo free and account-free. Support the built-in study, local project downloads and reopening, MIDI import and export, editing and playback. Keep user files on the device.
- Build and test the demo in a browser before publishing it under /demo/ alongside the Windows download on Netlify.
- From an activated Emscripten 5.0.5 shell, configure with the Qt 6.12 wasm_singlethread kit's `qt-cmake -S . -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release` and set QT_HOST_PATH to the desktop Qt kit. Run `cmake --build build-web`, `npm ci --prefix src/web` and `./src/web/package.ps1` from the repository root. Serve `site` over HTTP for local testing. Publish the assembled directory with `netlify deploy --dir site --no-build --prod`.

## Desktop application updates

- After every change affecting MT Application, build the latest Release version and run the relevant regression tests.
- Deploy the tested executable and its required runtime files, resources and scripts to the build used by the existing `MT Application` desktop shortcut.
- If the application is running and its executable is locked, deploy to a separate Release directory and update the existing desktop shortcut to point to it. Preserve the running session and any unsaved work.
- Verify that the shortcut target, working directory and executable match the latest tested build before reporting the task complete.
- Tell the user that the desktop application is updated. If an older instance is still running, tell them to reopen MT Application using the desktop shortcut.
- If building, testing or deployment fails, report the specific failure and which version the shortcut currently opens.
