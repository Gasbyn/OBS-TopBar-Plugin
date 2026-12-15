#ifndef AppVersion
  #define AppVersion "1.3.3"
#endif

[Setup]
AppId={{A4F5C230-8B41-4A9A-B44E-6F9FC04CB8D1}
AppName=Gasbyn OBS TopBar
AppVersion={#AppVersion}
AppPublisher=Gasbyn
AppPublisherURL=https://github.com/Gasbyn/OBS-TopBar-Plugin
AppSupportURL=https://github.com/Gasbyn/OBS-TopBar-Plugin
AppUpdatesURL=https://github.com/Gasbyn/OBS-TopBar-Plugin
DefaultDirName={commonappdata}\obs-studio\plugins\gasbyn-obs-topbar
DefaultGroupName=Gasbyn OBS TopBar
DisableProgramGroupPage=yes
OutputDir=..\release
OutputBaseFilename=Gasbyn-OBS-TopBar-Setup-{#AppVersion}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
PrivilegesRequired=admin
UninstallDisplayIcon={app}\gasbyn-obs-topbar.dll
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Files]
Source: "..\release\payload\gasbyn-obs-topbar\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[InstallDelete]
; Remove the previous OBS 32 / OBS 33 legacy layout when upgrading.
Type: filesandordirs; Name: "{app}\bin\64bit"

[Icons]
Name: "{group}\Gasbyn OBS TopBar - Uninstall"; Filename: "{uninstallexe}"

[Code]
function InitializeSetup(): Boolean;
begin
  if MsgBox('Close OBS Studio before installing Gasbyn OBS TopBar. Continue?', mbConfirmation, MB_YESNO) = IDYES then
    Result := True
  else
    Result := False;
end;
