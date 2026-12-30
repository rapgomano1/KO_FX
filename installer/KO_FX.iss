[Setup]
AppName=KO FX
AppVersion=0.1.0
DefaultDirName={autopf}\KO FX
DisableDirPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=KO_FX_SETUP

[Files]
Source: "..\build\KOFX_artefacts\Release\VST3\KO FX.vst3\*"; DestDir: "{commoncf64}\VST3\KO FX.vst3"; Flags: recursesubdirs ignoreversion
Source: "..\LEEME.md"; DestDir: "{app}"
