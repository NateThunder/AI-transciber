[Setup]
AppName=MT Application
AppVersion=0.1.0
DefaultDirName={localappdata}\Programs\MT Application
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
DisableDirPage=no
OutputDir=..\out
OutputBaseFilename=MT-Setup
SetupIconFile=..\src\gui\mt.ico
UninstallDisplayIcon={app}\MT Application.exe
Compression=lzma2/fast
[Files]
Source: "..\out\editor\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion
Source: "..\out\extras\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion
Source: "setup.ps1"; DestDir: "{app}\scripts"
Source: "checksums.json"; DestDir: "{app}\scripts"
Source: "configure.cmd"; DestDir: "{app}"
[Icons]
Name: "{autodesktop}\MT Application"; Filename: "{app}\MT Application.exe"; WorkingDir: "{app}"
Name: "{group}\Configure MT Application"; Filename: "{app}\configure.cmd"
[Run]
Filename: "{app}\configure.cmd"; WorkingDir: "{app}"; Flags: shellexec waituntilterminated skipifsilent
