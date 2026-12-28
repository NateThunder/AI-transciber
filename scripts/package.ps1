param([Parameter(Mandatory)][string]$LocalScore, [Parameter(Mandatory)][string]$Yue)
$ErrorActionPreference = 'Stop'
Set-Location "$PSScriptRoot\.."
foreach ($stage in 'out\editor','out\extras') {
    if (Test-Path $stage) {
        $resolved = (Resolve-Path $stage).Path
        if ($resolved -ne "$PWD\$stage" -or (Get-Item $stage).LinkType) { throw "Unexpected staging path $resolved" }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
$editor = 'out\editor'
$overlay = 'out\extras\overlay'
$tab = '.runtime\TabSampler'
foreach ($dir in @($editor,"$overlay\LocalScore","$overlay\$tab\offline",'out\extras\yue')) {
    New-Item -Force -ItemType Directory $dir | Out-Null
}
foreach ($file in 'MT Application.exe','exchange.py','guitar_evidence.py','guitar_review.py','guitar_passages.py','mt-spectrum.exe','TuxGuitar-LICENSE.txt') {
    Copy-Item "build-installer\Release\$file" $editor
}
if (Test-Path 'build-installer\Release\mt-fret.exe') {
    Copy-Item 'build-installer\Release\mt-fret.exe' $editor
    Copy-Item 'build-installer\Release\open-fret' $editor -Recurse
}
& windeployqt --release --compiler-runtime "$editor\MT Application.exe"
if ($LASTEXITCODE) { throw 'Qt deployment failed' }
Copy-Item src\gui\Leland-LICENSE.txt $editor
$vswhere = [Environment]::GetFolderPath('ProgramFilesX86') + '\Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products '*' -version '[17,18)' -property installationPath
$crt = Get-ChildItem "$vs\VC\Redist\MSVC\*\x64\Microsoft.VC143.CRT" -Directory | Sort-Object FullName -Descending | Select-Object -First 1
if (!$crt) { throw 'Visual C++ x64 redistributable DLLs missing' }
Copy-Item "$($crt.FullName)\*.dll" $editor
foreach ($module in 'backend','band_score','number_score','tab_score','guitar_score') {
    Copy-Item "$LocalScore\LocalScore\$module.py" "$overlay\LocalScore"
}
Copy-Item "$LocalScore\Run-OfflineGuitar.ps1" $overlay
foreach ($item in 'src','configs','LICENSE','offline\demucs','offline\basic-pitch','offline\run.sh') {
    Copy-Item "$LocalScore\$tab\$item" "$overlay\$tab\$item" -Recurse -Force -Exclude '*.pyc','__pycache__'
}
Copy-Item scripts\install.sh "$overlay\$tab\offline"
foreach ($build in 'build','build-vulkan') {
    $dest = "out\extras\yue\$build\Release"
    New-Item -Force -ItemType Directory $dest | Out-Null
    Copy-Item "$Yue\$build\Release\yue-synth.exe" $dest
    Copy-Item "$($crt.FullName)\*.dll" $dest
}
Copy-Item "$Yue\LICENSE" out\extras\yue
if (Test-Path 'build-installer\Release\mt-transcribe.exe') {
    Copy-Item 'build-installer\Release\mt-transcribe.exe' out\extras
}
foreach ($pair in @{editor='MT-Portable';extras='extras'}.GetEnumerator()) {
    tar.exe -a -cf "out\$($pair.Value).zip" -C "out\$($pair.Key)" .
    if ($LASTEXITCODE) { throw 'Packaging failed' }
}
(Get-FileHash out\extras.zip).Hash | Set-Content scripts\extras.sha256 -Encoding ASCII
& "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" /Q scripts\installer.iss
if ($LASTEXITCODE) { throw 'Installer compilation failed' }
