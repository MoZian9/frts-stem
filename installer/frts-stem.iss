; FRTS Stem - Windows installer (Inno Setup 6)
#define AppName "Bimbo Stem"
#define AppVersion "1.5.11"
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
CloseApplications=yes
RestartApplications=no
UninstallDisplayName={#AppName}

[Files]
Source: "..\build\FRTSStem_artefacts\Release\VST3\Bimbo Stem.vst3\*"; DestDir: "{localappdata}\Programs\Common\VST3\FRTS Audio Labs\Bimbo Stem.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "model\htdemucs_fp16.onnx"; DestDir: "{localappdata}\FRTS Audio Labs\Bimbo Stem\models"; Flags: ignoreversion
Source: "model\htdemucs_fp16.json"; DestDir: "{localappdata}\FRTS Audio Labs\Bimbo Stem\models"; Flags: ignoreversion
Source: "model\beat_this_small0.onnx"; DestDir: "{localappdata}\FRTS Audio Labs\Bimbo Stem\models"; Flags: ignoreversion
Source: "model\logmel.onnx"; DestDir: "{localappdata}\FRTS Audio Labs\Bimbo Stem\models"; Flags: ignoreversion
Source: "model\skey.onnx"; DestDir: "{localappdata}\FRTS Audio Labs\Bimbo Stem\models"; Flags: ignoreversion
Source: "..\build\FRTSStem_artefacts\Release\Standalone\Bimbo Stem.exe"; DestDir: "{localappdata}\FRTS Audio Labs\Bimbo Stem"; Flags: ignoreversion
Source: "..\build\FRTSStem_artefacts\Release\Standalone\onnxruntime.dll"; DestDir: "{localappdata}\FRTS Audio Labs\Bimbo Stem"; Flags: ignoreversion
Source: "bin\BimboStemUpdater.exe"; DestDir: "{localappdata}\FRTS Audio Labs\Bimbo Stem\bin"; Flags: ignoreversion
Source: "..\LICENSES.md"; DestDir: "{localappdata}\FRTS Audio Labs\Bimbo Stem\licenses"; Flags: ignoreversion
Source: "..\LICENSE-GPL-3.0.txt"; DestDir: "{localappdata}\FRTS Audio Labs\Bimbo Stem\licenses"; Flags: ignoreversion

[Code]
procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
  begin
    { Earlier versions installed under Program Files. That copy would sit next to
      this one in the host's list, so it should go. Removing it needs rights the
      user may not have, and a failed delete must never fail the install: the
      plugin says in its own window when an older copy is still there. }
    try
      DelTree(ExpandConstant('{commoncf}\VST3\FRTS Audio Labs'), True, True, True);
    except
    end;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ResultCode: Integer;
begin
  Result := '';
  { A helper started by an update passes its own pid, because this setup is
    running under it: ending it would kill the process waiting for the install.
    Only an install the user runs by hand ends a stale helper from an older
    version that would otherwise keep its exe open. }
  if ExpandConstant('{param:HELPERPID|}') = '' then
  begin
    Exec('taskkill.exe', '/F /IM BimboStemUpdater.exe /T', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
    Sleep(700);
  end;
end;

[Dirs]
Name: "{localappdata}\FRTS Audio Labs\Bimbo Stem\models"
Name: "{localappdata}\FRTS Audio Labs\Bimbo Stem\updates"
Name: "{localappdata}\FRTS Audio Labs\Bimbo Stem\updates\previous"
Name: "{localappdata}\FRTS Audio Labs\Bimbo Stem\models\pending"
Name: "{localappdata}\FRTS Audio Labs\Bimbo Stem\bin"
