; FRTS Stem - Windows installer (Inno Setup 6)
#define AppName "Bimbo Stem"
#define AppVersion "1.4.0"
#define AppPublisher "FRTS Audio Labs"

[Setup]
AppId={{8C1B5E7A-3F2D-4A86-9E1C-5B7D2A4F6C10}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={commoncf}\VST3\FRTS Audio Labs
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir=Output
OutputBaseFilename=Bimbo-Stem-Setup-{#AppVersion}
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName={#AppName}

[Files]
Source: "..\build\FRTSStem_artefacts\Release\VST3\Bimbo Stem.vst3\*"; DestDir: "{commoncf}\VST3\FRTS Audio Labs\Bimbo Stem.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "model\htdemucs_int8.onnx"; DestDir: "{commonappdata}\Bimbo Stem\models"; Flags: ignoreversion
Source: "model\htdemucs_int8.json"; DestDir: "{commonappdata}\Bimbo Stem\models"; Flags: ignoreversion
Source: "bin\BimboStemUpdater.exe"; DestDir: "{commonappdata}\Bimbo Stem\bin"; Flags: ignoreversion
Source: "..\LICENSES.md"; DestDir: "{commonappdata}\Bimbo Stem\licenses"; Flags: ignoreversion
Source: "..\LICENSE-GPL-3.0.txt"; DestDir: "{commonappdata}\Bimbo Stem\licenses"; Flags: ignoreversion

[Dirs]
Name: "{commonappdata}\Bimbo Stem\models"; Permissions: users-modify
Name: "{commonappdata}\Bimbo Stem\updates"; Permissions: users-modify
Name: "{commonappdata}\Bimbo Stem\updates\previous"; Permissions: users-modify
Name: "{commonappdata}\Bimbo Stem\models\pending"; Permissions: users-modify
Name: "{commonappdata}\Bimbo Stem\bin"; Permissions: users-readexec
