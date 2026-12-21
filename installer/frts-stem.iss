; FRTS Stem - Windows installer (Inno Setup 6)
#define AppName "FRTS Stem"
#define AppVersion "1.2.1"
#define AppPublisher "FRTS"

[Setup]
AppId={{8C1B5E7A-3F2D-4A86-9E1C-5B7D2A4F6C10}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={commoncf}\VST3\FRTS
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir=Output
OutputBaseFilename=FRTS-Stem-Setup-{#AppVersion}
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName={#AppName}

[Files]
Source: "..\build\FRTSStem_artefacts\Release\VST3\FRTS Stem.vst3\*"; DestDir: "{commoncf}\VST3\FRTS\FRTS Stem.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "model\htdemucs_int8.onnx"; DestDir: "{commonappdata}\FRTS Stem\models"; Flags: ignoreversion
Source: "model\htdemucs_int8.json"; DestDir: "{commonappdata}\FRTS Stem\models"; Flags: ignoreversion
Source: "bin\FRTSStemUpdater.exe"; DestDir: "{commonappdata}\FRTS Stem\bin"; Flags: ignoreversion
Source: "..\LICENSES.md"; DestDir: "{commonappdata}\FRTS Stem\licenses"; Flags: ignoreversion
Source: "..\LICENSE-GPL-3.0.txt"; DestDir: "{commonappdata}\FRTS Stem\licenses"; Flags: ignoreversion

[Dirs]
Name: "{commonappdata}\FRTS Stem\models"; Permissions: users-modify
Name: "{commonappdata}\FRTS Stem\updates"; Permissions: users-modify
Name: "{commonappdata}\FRTS Stem\updates\previous"; Permissions: users-modify
Name: "{commonappdata}\FRTS Stem\models\pending"; Permissions: users-modify
Name: "{commonappdata}\FRTS Stem\bin"; Permissions: users-readexec
