; FRTS Stem - Windows installer (Inno Setup 6)
#define AppName "Bimbo Stem"
#define AppVersion "1.5.0"
#define AppPublisher "FRTS Audio Labs"

[Setup]
AppId={{8C1B5E7A-3F2D-4A86-9E1C-5B7D2A4F6C10}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={localappdata}\Programs\Common\VST3\FRTS Audio Labs
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir=Output
OutputBaseFilename=Bimbo-Stem-Setup-{#AppVersion}
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=commandline
WizardStyle=modern
UninstallDisplayName={#AppName}

[Files]
Source: "..\build\FRTSStem_artefacts\Release\VST3\Bimbo Stem.vst3\*"; DestDir: "{localappdata}\Programs\Common\VST3\FRTS Audio Labs\Bimbo Stem.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "model\htdemucs_int8.onnx"; DestDir: "{commonappdata}\Bimbo Stem\models"; Flags: onlyifdoesntexist
Source: "model\htdemucs_int8.json"; DestDir: "{commonappdata}\Bimbo Stem\models"; Flags: onlyifdoesntexist
Source: "bin\BimboStemUpdater.exe"; DestDir: "{commonappdata}\Bimbo Stem\bin"; Flags: ignoreversion
Source: "..\LICENSES.md"; DestDir: "{commonappdata}\Bimbo Stem\licenses"; Flags: ignoreversion
Source: "..\LICENSE-GPL-3.0.txt"; DestDir: "{commonappdata}\Bimbo Stem\licenses"; Flags: ignoreversion

[InstallDelete]
; earlier versions installed under Program Files; that copy would sit next to this
; one in the host's list, so it goes on the first install of 1.5.0
Type: filesandordirs; Name: "{commoncf}\VST3\FRTS Audio Labs"

[Dirs]
Name: "{commonappdata}\Bimbo Stem\models"; Permissions: users-modify
Name: "{commonappdata}\Bimbo Stem\updates"; Permissions: users-modify
Name: "{commonappdata}\Bimbo Stem\updates\previous"; Permissions: users-modify
Name: "{commonappdata}\Bimbo Stem\models\pending"; Permissions: users-modify
Name: "{commonappdata}\Bimbo Stem\bin"; Permissions: users-readexec
