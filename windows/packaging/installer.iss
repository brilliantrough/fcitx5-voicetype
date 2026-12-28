; VoiceType — Per-User Windows Installer (Inno Setup 6)
; Per-user install ({localappdata}\Programs\VoiceType) avoids unnecessary UAC prompts,
; preserves %LOCALAPPDATA%\VoiceType\config.json, and supports in-place upgrades.

#ifndef AppVersion
  #define AppVersion "0.4.0"
#endif
#ifndef StageDir
  #define StageDir "..\..\build-win-release\stage"
#endif
#ifndef OutputDir
  #define OutputDir "..\..\dist"
#endif

[Setup]
AppId={{9C4D2E81-5F73-4A6B-8E21-3B7D9F14C6A2}
AppName=VoiceType
AppVersion={#AppVersion}
AppVerName=VoiceType {#AppVersion}
AppPublisher=brilliantrough / pezayo
AppPublisherURL=https://github.com/brilliantrough/fcitx5-voicetype
AppSupportURL=https://github.com/brilliantrough/fcitx5-voicetype/issues
AppUpdatesURL=https://github.com/brilliantrough/fcitx5-voicetype/releases
DefaultDirName={autopf}\VoiceType
DefaultGroupName=VoiceType
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=voicetype-v{#AppVersion}-win64-setup
SetupIconFile=..\voicetype.ico
UninstallDisplayIcon={app}\voicetype-win.exe
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
CloseApplications=force
CloseApplicationsFilter=voicetype-win.exe
RestartApplications=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Additional shortcuts:"; Flags: unchecked

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\VoiceType"; Filename: "{app}\voicetype-win.exe"
Name: "{group}\Uninstall VoiceType"; Filename: "{uninstallexe}"
Name: "{autodesktop}\VoiceType"; Filename: "{app}\voicetype-win.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\voicetype-win.exe"; Description: "Launch VoiceType"; Flags: nowait postinstall; Check: ShouldLaunch

[Code]
function ShouldLaunch: Boolean;
begin
  Result := ExpandConstant('{param:nolaunch|0}') <> '1';
end;
