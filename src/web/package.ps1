$ErrorActionPreference = "Stop"
$root = Resolve-Path "$PSScriptRoot/../.."
$demo = New-Item -ItemType Directory -Force "$root/site/demo"
$build = "$root/build-web/src/web"
Copy-Item "$build/editor.js","$build/editor.wasm","$build/qtloader.js","$PSScriptRoot/index.html","$PSScriptRoot/demo.js","$PSScriptRoot/node_modules/@tonejs/midi/build/Midi.js" -Destination $demo
Get-Content "$PSScriptRoot/node_modules/@tonejs/midi/LICENSE.md","$PSScriptRoot/node_modules/midi-file/LICENSE.md","$PSScriptRoot/node_modules/array-flatten/LICENSE","$root/src/gui/Leland-LICENSE.txt","$root/src/gui/TuxGuitar-LICENSE.txt" | Set-Content "$demo/licenses.txt" -Encoding utf8
Copy-Item "$root/src/gui/Leland.otf" -Destination $demo
