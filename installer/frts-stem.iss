; FRTS Stem - Windows installer (Inno Setup 6)
#define AppName "FRTS Stem"
#define AppVersion "1.0.0"
#define AppPublisher "FRTS Audio Labs"

[Setup]
AppId={{8C1B5E7A-3F2D-4A86-9E1C-5B7D2A4F6C10}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={commoncf}\VST3\FRTS
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir=Output
OutputBaseFilename=FRTS-Stem-Setup
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName={#AppName}

[Files]
Source: "..\build\FRTSStem_artefacts\Release\VST3\FRTS Stem.vst3\*"; DestDir: "{commoncf}\VST3\FRTS\FRTS Stem.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs

[Dirs]
Name: "{commonappdata}\FRTS Audio Labs\models"; Permissions: users-modify
Name: "{commonappdata}\FRTS Audio Labs\updates"; Permissions: users-modify
