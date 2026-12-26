param([string]$InstallDir, [switch]$BuildOnly)
$ErrorActionPreference = 'Stop'
function Invoke-Tool($tool, [string[]]$parameters) {
    & $tool @parameters
    if ($LASTEXITCODE) { throw "$tool failed ($LASTEXITCODE)" }
}
function Install-Tool($id, $extra = @()) {
    Invoke-Tool winget (@('install','-e','--id',$id,'--source','winget','--accept-source-agreements','--accept-package-agreements') + $extra)
    $env:Path = [Environment]::GetEnvironmentVariable('Path','Machine') + ';' + [Environment]::GetEnvironmentVariable('Path','User')
}
function Get-VerifiedFile($url,$path,$hash) {
    if ((Test-Path $path) -and (Get-FileHash $path).Hash -eq $hash) { return }
    Invoke-Tool curl.exe @('-fL','--retry','4','-C','-','-o',"$path.partial",$url)
    if ((Get-FileHash "$path.partial").Hash -ne $hash) {
        Remove-Item -LiteralPath "$path.partial"
        throw "Checksum mismatch for $path"
    }
    Move-Item -Force -LiteralPath "$path.partial" -Destination $path
}
$release = 'https://github.com/NateThunder/AI-transciber/releases/download/v0.1.0'
if (!(Test-Path "$env:ProgramFiles\MuseScore 4\bin\MuseScore4.exe")) { Install-Tool Musescore.Musescore }
if (!(Get-Command node.exe -ErrorAction Ignore)) { Install-Tool OpenJS.NodeJS.LTS }
if (!(Get-Command py.exe -ErrorAction Ignore)) { Install-Tool Python.Python.3.11 }
$python = & py.exe -3 -c 'import sys; print(sys.executable)'
Invoke-Tool $python @('-m','pip','install','mido','PyGuitarPro')
if (!$BuildOnly) {
    $env:MT_PYTHON = $python
    [Environment]::SetEnvironmentVariable('MT_PYTHON',$python,'User')
}
if (!$InstallDir) {
    Set-Location "$PSScriptRoot\.."
    $tools = @{git='Git.Git';cmake='Kitware.CMake';ninja='Ninja-build.Ninja';ffmpeg='Gyan.FFmpeg'}
    foreach ($tool in $tools.GetEnumerator()) {
        if (!(Get-Command $tool.Key -ErrorAction Ignore)) { Install-Tool $tool.Value }
    }
    $vs = [Environment]::GetFolderPath('ProgramFilesX86') + '\Microsoft Visual Studio\Installer\vswhere.exe'
    if (!(Test-Path $vs) -or !(& $vs -products '*' -version '[17,18)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)) {
        Install-Tool Microsoft.VisualStudio.2022.BuildTools @('--override','--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended')
    }
    $qt = 'C:\Qt\6.12.0\msvc2022_64'
    if (!(Test-Path "$qt\bin\Qt6Multimedia.dll")) {
        $kits = "$env:LOCALAPPDATA\MT\Qt"
        $qt = "$kits\6.12.0\msvc2022_64"
        if (!(Test-Path "$qt\bin\Qt6Multimedia.dll")) {
            Invoke-Tool $python @('-m','pip','install','aqtinstall')
            Invoke-Tool $python @('-m','aqt','install-qt','windows','desktop','6.12.0','win64_msvc2022_64','-O',$kits,'-m','qtmultimedia')
        }
    }
    $env:Path = "$qt\bin;$env:Path"
    $env:QT_PLUGIN_PATH = "$qt\plugins"
    Invoke-Tool cmake @('-S','.','-B','build-installer','-G','Visual Studio 17 2022','-A','x64',"-DCMAKE_PREFIX_PATH=$qt",'-DMT_TESTS=ON')
    Invoke-Tool cmake @('--build','build-installer','--config','Release')
    Invoke-Tool ctest @('--test-dir','build-installer','-C','Release','--output-on-failure')
    $InstallDir = "$PWD\build-installer\Release"
    Invoke-Tool windeployqt @('--release',"$InstallDir\MT Application.exe")
    if ($BuildOnly) { return }
    $extras = "$InstallDir\extras.zip"
    Get-VerifiedFile "$release/extras.zip" $extras (Get-Content "$PSScriptRoot\extras.sha256")
    Expand-Archive $extras $InstallDir -Force
}
$location = Read-Host "AI installation folder (Enter for $InstallDir\AI)"
if (!$location) { $location = "$InstallDir\AI" }
$ai = (New-Item -Force -ItemType Directory -Path $location).FullName
$root = "$ai\Windows-Offline\SheetSage2"
$manifest = Get-Content "$PSScriptRoot\checksums.json" -Raw | ConvertFrom-Json
if (!(Test-Path "$ai\extracted.ok") -or !(Test-Path "$root\.runtime\full-band\python.exe")) {
    foreach ($part in $manifest.parts) {
        Get-VerifiedFile "$release/$($part.name)" "$ai\$($part.name)" $part.sha256
    }
    $zip = "$ai\LocalScore.zip"
    $stream = [IO.File]::Create($zip)
    try {
        foreach ($part in $manifest.parts) {
            $inputFile = [IO.File]::OpenRead("$ai\$($part.name)")
            try { $inputFile.CopyTo($stream) } finally { $inputFile.Dispose() }
        }
    } finally { $stream.Dispose() }
    if ((Get-FileHash $zip).Hash -ne $manifest.sha256) { throw 'Invalid Local Score archive' }
    Invoke-Tool tar.exe @('-xf',$zip,'-C',$ai)
    if (!(Test-Path "$root\LocalScore\backend.py")) { throw 'Missing backend' }
    Set-Content "$ai\extracted.ok" $manifest.sha256
    Remove-Item -LiteralPath $zip
    foreach ($part in $manifest.parts) { Remove-Item -LiteralPath "$ai\$($part.name)" }
}
Copy-Item "$InstallDir\overlay\*" $root -Recurse -Force
$band = "$root\.runtime\full-band"
if (!(Select-String -SimpleMatch '../../LocalScore' "$band\python312._pth")) {
    Add-Content "$band\python312._pth" '../../LocalScore' -Encoding ASCII
}
Invoke-Tool $python @('-m','pip','install','--target',"$band\Lib\site-packages",'--no-deps','yt-dlp','PyGuitarPro','attrs')
Invoke-Tool "$band\python.exe" @("$root\LocalScore\backend.py",'--help')
New-Item -Path HKCU:\Software\MT\Editor -Force | Out-Null
Set-ItemProperty HKCU:\Software\MT\Editor sheetRoot $root
$yue = "$ai\yue2.cpp"
New-Item -ItemType Directory -Force $yue | Out-Null
Copy-Item "$InstallDir\yue\*" $yue -Recurse -Force
$models = 'https://huggingface.co/Serveurperso/YuE2-GGUF/resolve/main'
if (Test-Path "$InstallDir\mt-transcribe.exe") {
    Get-VerifiedFile "$models/MERT-v2-FullSong-Q8_0.gguf" "$yue\MERT-v2-FullSong-Q8_0.gguf" '35a6032ec7e8123c02becdefc7bfe10a3adb33faa8a1951dc0af864b4494b8ef'
    Get-VerifiedFile "$models/SheetSage2-Q8_0.gguf" "$yue\SheetSage2-Q8_0.gguf" '95d8fa8761753b4833782a52b68d5c0afa3bd3cfbc03d3dcbbf8ded0c13f611e'
}
Get-VerifiedFile "$models/YuE2-3B-Q5_K_M.gguf" "$yue\YuE2-3B-Q5_K_M.gguf" 'CD3EFD250B734A229172800F08F33A893AD1F66B521666E176CDAE4A0729B281'
Get-VerifiedFile "$models/YuE2-Vae-F32.gguf" "$yue\YuE2-Vae-F32.gguf" '93E49DFB1970E89AD64CACB17CF13B5D05F6BB30EF7ED3ADAE3050BCB728638A'
$env:MT_YUE2_DIR = $yue
[Environment]::SetEnvironmentVariable('MT_YUE2_DIR',$yue,'User')
if (!(Get-Command vulkaninfo.exe -ErrorAction Ignore)) {
    try { Install-Tool KhronosGroup.VulkanSDK } catch { Write-Warning $_ }
}
if (!(Get-Command vulkaninfo.exe -ErrorAction Ignore) -or !(vulkaninfo.exe --summary | Select-String 'deviceName')) {
    Move-Item "$yue\build-vulkan\Release\yue-synth.exe" "$yue\build-vulkan\Release\disabled.exe" -Force
}
if ((Read-Host 'Set up guitar transcription with WSL2 and Ubuntu? [y/N]') -match '^y') {
    if (!(Get-Command wsl.exe -ErrorAction Ignore) -or !((wsl.exe -l -q | Out-String).Replace([string][char]0,'') -match '(?m)^Ubuntu\s*$')) {
        Start-Process wsl.exe -Verb RunAs -ArgumentList '--install -d Ubuntu' -Wait
    }
    $tab = & wsl.exe -d Ubuntu --exec wslpath -u ("$root\.runtime\TabSampler".Replace('\','/'))
    if ($LASTEXITCODE) { throw 'Finish Ubuntu initialization, restart if requested and run setup again.' }
    Invoke-Tool wsl.exe @('-d','Ubuntu','--exec','bash',"$tab/offline/install.sh")
}
$link = (New-Object -ComObject WScript.Shell).CreateShortcut([Environment]::GetFolderPath('Desktop') + '\MT Application.lnk')
$link.TargetPath = "$InstallDir\MT Application.exe"
$link.WorkingDirectory = $InstallDir
$link.Save()
Start-Process -FilePath $link.TargetPath -WorkingDirectory $InstallDir
