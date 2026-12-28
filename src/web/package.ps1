$ErrorActionPreference = "Stop"
$root = Resolve-Path "$PSScriptRoot/../.."
$demo = New-Item -ItemType Directory -Force "$root/site/demo"
$build = "$root/build-web/src/web"
Copy-Item "$build/editor.js","$build/editor.wasm","$build/qtloader.js","$PSScriptRoot/index.html","$PSScriptRoot/demo.js","$PSScriptRoot/node_modules/@tonejs/midi/build/Midi.js" -Destination $demo
Get-Content "$PSScriptRoot/node_modules/@tonejs/midi/LICENSE.md","$PSScriptRoot/node_modules/midi-file/LICENSE.md","$PSScriptRoot/node_modules/array-flatten/LICENSE","$root/src/gui/Leland-LICENSE.txt","$root/src/gui/TuxGuitar-LICENSE.txt" | Set-Content "$demo/licenses.txt" -Encoding utf8
Copy-Item "$root/src/gui/Leland.otf" -Destination $demo
$modules = "$PSScriptRoot/node_modules"
$alpha = "$modules/@coderline/alphatab/dist"
Copy-Item "$PSScriptRoot/workspace.css","$PSScriptRoot/workspace.js","$PSScriptRoot/formats.js","$PSScriptRoot/legacy-gp.js","$PSScriptRoot/playback.js","$PSScriptRoot/storage.js","$alpha/alphaTab.core.min.mjs","$alpha/soundfont/default.sf3","$modules/spessasynth_lib/dist/spessasynth_processor.min.js" -Destination $demo
& "$modules/.bin/esbuild.cmd" "$modules/spessasynth_lib/dist/index.js" --bundle --format=esm --minify "--outfile=$demo/synth.js"
if ($LASTEXITCODE -ne 0) { throw "Sample player packaging failed" }
foreach ($name in "@coderline/alphatab","spessasynth_lib","spessasynth_core","fflate","stb-vorbis") {
    Add-Content "$demo/licenses.txt" -Value "`n$name`n" -Encoding utf8
    Get-Content "$modules/$name/LICENSE" -Encoding utf8 | Add-Content "$demo/licenses.txt" -Encoding utf8
}
Get-Content "$alpha/soundfont/default-LICENSE.txt","$alpha/soundfont/default-README.md" -Encoding utf8 | Add-Content "$demo/licenses.txt" -Encoding utf8
