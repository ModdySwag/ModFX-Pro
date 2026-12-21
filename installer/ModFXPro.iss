; ModFX Pro - Inno Setup 6 installer script
;
; Options offered to the user (the "usual VST installer" model):
;   - VST3 plug-in (64-bit)  -> {commonpf64}\Common Files\VST3\ModFX Pro.vst3  (always)
;   - Standalone app         -> {autopf}\Moddy Audio\ModFX Pro\ModFX Pro.exe    (optional)
;   - Desktop shortcut for the standalone app                                    (optional task)
;   - Start menu entries (app + uninstaller), Add/Remove Programs entry, silent
;     install / uninstall (/VERYSILENT, /DIR=, /COMPONENTS=, /TASKS=).
;
; Version comes from CMakeLists.txt via  ISCC /DAppVersion=x.y.z  (tools/make_installer.py).

#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif

#define AppName "ModFX Pro"
#define AppPublisher "Moddy Audio"
#define AppExeName "ModFX Pro.exe"
#define AppURL "https://moddys.net/modfx/"
#define Vst3Dir "{commonpf64}\Common Files\VST3\ModFX Pro.vst3"

; Supplied by tools/make_installer.py from the Visual Studio installation.
; The redistributable is embedded in Setup and only run when the x64 runtime is absent.
#ifndef VCRedistPath
  #error VCRedistPath must point to Microsoft's vc_redist.x64.exe (see tools/make_installer.py)
#endif

[Setup]
; a stable AppId keeps upgrades and the uninstaller tied to one product
AppId={{6E7C2A54-9B1D-4F0E-8E3A-2B5D7C1F9A44}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL=https://github.com/ModdySwag/ModFX-Pro/issues
AppUpdatesURL=https://github.com/ModdySwag/ModFX-Pro/releases
AppCopyright=Copyright (c) Moddy Audio
VersionInfoVersion={#AppVersion}
VersionInfoCompany={#AppPublisher}
VersionInfoDescription={#AppName} Setup
VersionInfoProductName={#AppName}
VersionInfoProductVersion={#AppVersion}
DefaultDirName={autopf}\{#AppPublisher}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
DisableWelcomePage=no
AllowNoIcons=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
PrivilegesRequired=admin
OutputDir=..\dist
OutputBaseFilename=ModFX-Pro-{#AppVersion}-Setup
SetupIconFile=..\Assets\icon.ico
UninstallDisplayIcon={uninstallexe}
UninstallDisplayName={#AppName} {#AppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
UsePreviousAppDir=yes
UsePreviousTasks=yes
CloseApplications=yes
RestartApplications=no
ShowLanguageDialog=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full"; Description: "Full installation (VST3 plug-in + standalone app)"
Name: "plugonly"; Description: "VST3 plug-in only (for a DAW)"
Name: "apponly"; Description: "Standalone app only"
Name: "custom"; Description: "Custom installation"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plug-in (64-bit) - installs to the system VST3 folder, for your DAW"; Types: full plugonly
Name: "standalone"; Description: "Standalone app - use ModFX Pro without a DAW"; Types: full apponly

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut for the standalone app"; GroupDescription: "Shortcuts:"; Components: standalone

[Files]
; the VST3 bundle goes to the standard per-machine VST3 folder where every DAW scans
Source: "..\build\ModFX_artefacts\Release\VST3\ModFX Pro.vst3\*"; DestDir: "{#Vst3Dir}"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: vst3
; the standalone app and the docs go to the app folder
Source: "..\build\ModFX_artefacts\Release\Standalone\{#AppExeName}"; DestDir: "{app}"; Flags: ignoreversion; Components: standalone
Source: "..\README.md"; DestDir: "{app}\docs"; Flags: ignoreversion
Source: "..\CHANGELOG.md"; DestDir: "{app}\docs"; Flags: ignoreversion
Source: "..\THIRD-PARTY-NOTICES.md"; DestDir: "{app}\docs"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}\docs"; Flags: ignoreversion
; Extracted only when PrepareToInstall finds the x64 VC++ runtime missing.
Source: "{#VCRedistPath}"; Flags: dontcopy

[Icons]
Name: "{autoprograms}\{#AppName}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Components: standalone
Name: "{autoprograms}\{#AppName}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon; Components: standalone

[Run]
Filename: "{app}\{#AppExeName}"; Description: "Launch {#AppName}"; Flags: nowait postinstall skipifsilent; Components: standalone

[Code]
const VCRedistKey = 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64';

function NeedsVCRedist(): Boolean;
var
  installed: Cardinal;
begin
  Result := not (RegQueryDWordValue(HKLM64, VCRedistKey, 'Installed', installed) and (installed = 1));
end;

// Runs before any ModFX files are copied. A failed redistributable install stops
// Setup with a readable reason instead of leaving an app that cannot start.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  resultCode: Integer;
begin
  Result := '';
  if NeedsVCRedist() then
  begin
    ExtractTemporaryFile('vc_redist.x64.exe');
    WizardForm.StatusLabel.Caption := 'Installing Microsoft Visual C++ 2015-2022 x64 Redistributable...';
    if not Exec(ExpandConstant('{tmp}\vc_redist.x64.exe'), '/install /quiet /norestart', '', SW_HIDE, ewWaitUntilTerminated, resultCode) then
      Result := 'Could not run the bundled Microsoft Visual C++ x64 runtime installer.'
    else if resultCode = 3010 then
      NeedsRestart := True
    else if resultCode <> 0 then
      Result := Format('Microsoft Visual C++ 2015-2022 x64 Redistributable failed to install (exit code %d). Install vc_redist.x64.exe from Microsoft and run Setup again.', [resultCode])
    else if NeedsVCRedist() then
      Result := 'Microsoft Visual C++ 2015-2022 x64 Redistributable could not be verified after installation. Restart Windows and run Setup again.';
  end;
end;

// After install, confirm what was placed where on the final page.
procedure CurPageChanged(CurPageID: Integer);
var
  msg: String;
begin
  if CurPageID = wpFinished then
  begin
    msg := 'ModFX Pro ' + '{#AppVersion}' + #13#10 + #13#10;
    if IsComponentSelected('vst3') then
      msg := msg + 'VST3 plug-in: ' + ExpandConstant('{commonpf64}\Common Files\VST3\ModFX Pro.vst3') + #13#10;
    if IsComponentSelected('standalone') then
      msg := msg + 'Standalone app: ' + ExpandConstant('{app}\{#AppExeName}') + #13#10;
    WizardForm.FinishedLabel.Caption := msg;
  end;
end;
