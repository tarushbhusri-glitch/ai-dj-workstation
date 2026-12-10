; Windows installer for AI DJ Workstation (Inno Setup 6, https://jrsoftware.org/isinfo.php).
; Built by CI:  ISCC /DAppVersion=1.1.0 /DSourceDir=..\dist installer\AiDjWorkstation.iss
;
; - Per-user install by default (no administrator rights needed); "install for all users" is
;   offered when the installer is run as administrator.
; - The library database and settings live in %APPDATA%\AI DJ Workstation and are NOT removed by
;   the uninstaller unless the user ticks the box, so reinstalling keeps the library.
; - Code signing: ISCC "/Saidjsign=signtool sign ... $f" /DSign ... (see docs/RELEASE.md).

#ifndef AppVersion
  #define AppVersion "1.1.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\dist"
#endif

[Setup]
AppId={{6C1E0A47-3B8E-4F7B-9E2D-5A1D2C9B7E31}
AppName=AI DJ Workstation
AppVersion={#AppVersion}
AppVerName=AI DJ Workstation {#AppVersion}
AppPublisher=AI DJ Workstation Project
DefaultDirName={autopf}\AI DJ Workstation
DefaultGroupName=AI DJ Workstation
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir=..\installer-output
OutputBaseFilename=AiDjWorkstation-{#AppVersion}-setup
SetupIconFile=..\resources\AppIcon.ico
UninstallDisplayIcon={app}\AiDjWorkstation.exe
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
LicenseFile={#SourceDir}\LICENSE.txt
#ifdef Sign
SignTool=aidjsign
#endif

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\AiDjWorkstation.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\aidj_playcheck.exe"; DestDir: "{app}\tools"; Flags: ignoreversion
Source: "{#SourceDir}\aidj_analyze.exe"; DestDir: "{app}\tools"; Flags: ignoreversion
Source: "{#SourceDir}\aidj_automix.exe"; DestDir: "{app}\tools"; Flags: ignoreversion
Source: "{#SourceDir}\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\USER_GUIDE.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\DEPENDENCY_LICENCES.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\THIRD_PARTY_NOTICES.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\LICENSE.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\AI DJ Workstation"; Filename: "{app}\AiDjWorkstation.exe"
Name: "{autoprograms}\AI DJ Workstation User Guide"; Filename: "{app}\USER_GUIDE.md"
Name: "{autodesktop}\AI DJ Workstation"; Filename: "{app}\AiDjWorkstation.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\AiDjWorkstation.exe"; Description: "{cm:LaunchProgram,AI DJ Workstation}"; Flags: nowait postinstall skipifsilent

[Code]
var
  RemoveData: Boolean;

function InitializeUninstall(): Boolean;
begin
  RemoveData := False;
  if not UninstallSilent() then
    RemoveData := MsgBox('Also delete your music library database, playlists, sessions and settings?' + #13#10 + #13#10 +
                         'Your music files are never touched. Choose No to keep the library for a later reinstall.',
                         mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES;
  Result := True;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if (CurUninstallStep = usPostUninstall) and RemoveData then
  begin
    DelTree(ExpandConstant('{userappdata}\AI DJ Workstation'), True, True, True);
    DelTree(ExpandConstant('{localappdata}\AI DJ Workstation'), True, True, True);
  end;
end;
