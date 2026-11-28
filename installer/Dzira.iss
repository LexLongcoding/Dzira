; Dzira installer (Inno Setup 6). Built by tools/make_release.ps1, which passes the version:
;   ISCC.exe /DAppVersion=0.1.0 installer\Dzira.iss
; Installs Dzira.vst3 into C:\Program Files\Common Files\VST3 (where every DAW looks), optionally the
; standalone app, and removes an old Elixir.vst3 (Dzira's earlier name: same plugin ID, so the two
; must not be installed together). Uninstall from Windows Settings > Apps.

#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#define Root ".."
; tools can install into a test folder instead (no admin): /DTestDir=<folder>
#ifdef TestDir
  #define VstDir TestDir + "\VST3"
#else
  #define VstDir "{commoncf64}\VST3"
#endif
#define Artefacts Root + "\build\Elixir_artefacts\Release"

[Setup]
AppId={{5B0B6E4C-8E1D-4F5B-9D0A-3C2F6A7D9E21}
AppName=Dzira
AppVersion={#AppVersion}
AppVerName=Dzira {#AppVersion}
AppPublisher=Dzira
AppComments=Drum synthesizer (VST3). Sound engine ported from the open-source LXR-02 firmware.
#ifdef TestDir
DefaultDirName={#TestDir}\App
#else
DefaultDirName={autopf}\Dzira
#endif
DefaultGroupName=Dzira
DisableDirPage=yes
DisableProgramGroupPage=yes
LicenseFile={#Root}\LICENSE
OutputDir={#Root}\build\installer
OutputBaseFilename=Dzira-Setup
SetupIconFile={#Artefacts}\VST3\Dzira.vst3\Plugin.ico
UninstallDisplayIcon={app}\Dzira.ico
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
#ifdef TestDir
PrivilegesRequired=lowest
#else
PrivilegesRequired=admin
#endif
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
CloseApplications=yes

[Tasks]
Name: "standalone"; Description: "Also install the standalone Dzira app (play it without a DAW)"; Flags: unchecked
Name: "standalone\icon"; Description: "Desktop shortcut for the standalone app"; Flags: unchecked

[InstallDelete]
; the earlier name, and an older Dzira, before copying the new one
Type: filesandordirs; Name: "{#VstDir}\Elixir.vst3"
Type: filesandordirs; Name: "{#VstDir}\Dzira.vst3"

[Files]
Source: "{#Artefacts}\VST3\Dzira.vst3\*"; DestDir: "{#VstDir}\Dzira.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Artefacts}\Standalone\Dzira.exe"; DestDir: "{app}"; Flags: ignoreversion; Tasks: standalone
Source: "{#Artefacts}\VST3\Dzira.vst3\Plugin.ico"; DestDir: "{app}"; DestName: "Dzira.ico"; Flags: ignoreversion
Source: "{#Root}\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "{#Root}\README.md"; DestDir: "{app}"; DestName: "README.txt"; Flags: ignoreversion
Source: "{#Root}\docs\manual\Dzira-Manual.pdf"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Dzira User Manual"; Filename: "{app}\Dzira-Manual.pdf"
Name: "{autoprograms}\Dzira"; Filename: "{app}\Dzira.exe"; Tasks: standalone
Name: "{autodesktop}\Dzira"; Filename: "{app}\Dzira.exe"; Tasks: standalone\icon

[UninstallDelete]
Type: filesandordirs; Name: "{#VstDir}\Dzira.vst3"

[Messages]
FinishedLabel=Dzira is installed.%n%nOpen your DAW and rescan plugins (in Cubase: Studio > VST Plug-in Manager > Rescan). Projects made with Elixir open with Dzira.%n%nYour kits, patterns and setups are in Documents\Dzira. The user manual is in the Start menu (Dzira User Manual).
