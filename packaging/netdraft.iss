; Inno Setup script for the Windows installer (unsigned).
; Built by CI:  ISCC /DAppVersion=x.y.z /DSourceDir=dist\NetDraft /DOutputDir=dist packaging\netdraft.iss

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\dist\NetDraft"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

[Setup]
AppId={{6E0B7A51-4C1D-4E8B-9C3A-5D2F6A8B1C47}
AppName=NetDraft
AppVersion={#AppVersion}
AppVerName=NetDraft {#AppVersion}
AppPublisher=NetDraft
AppPublisherURL=https://github.com/darkpila-oss/netdraft
DefaultDirName={autopf}\NetDraft
DefaultGroupName=NetDraft
DisableProgramGroupPage=yes
; Install for the current user without admin rights, or for everyone if chosen.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=NetDraft-{#AppVersion}-Setup
SetupIconFile=..\resources\icons\netdraft.ico
UninstallDisplayIcon={app}\netdraft.exe
LicenseFile=..\LICENSE
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ChangesAssociations=yes

[Languages]
Name: "italian"; MessagesFile: "compiler:Languages\Italian.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "assoc"; Description: "Open .netd files with NetDraft"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\NetDraft"; Filename: "{app}\netdraft.exe"
Name: "{group}\{cm:UninstallProgram,NetDraft}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\NetDraft"; Filename: "{app}\netdraft.exe"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.netd"; ValueType: string; ValueName: ""; ValueData: "NetDraft.Diagram"; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\NetDraft.Diagram"; ValueType: string; ValueName: ""; ValueData: "NetDraft diagram"; Flags: uninsdeletekey; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\NetDraft.Diagram\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\netdraft.exe,0"; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\NetDraft.Diagram\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\netdraft.exe"" ""%1"""; Tasks: assoc

[Run]
Filename: "{app}\netdraft.exe"; Description: "{cm:LaunchProgram,NetDraft}"; Flags: nowait postinstall skipifsilent
