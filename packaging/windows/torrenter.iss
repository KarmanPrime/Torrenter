; Torrenter Windows installer (Inno Setup 6).
; Compiled by packaging/windows/build-installer.ps1

#ifndef MyAppVersion
#define MyAppVersion "0.1.0"
#endif
#ifndef PayloadDir
#define PayloadDir "C:\Users\Scott\Desktop\Torrenter\dist-installer\payload"
#endif
#ifndef OutputDir
#define OutputDir "C:\Users\Scott\Desktop\Torrenter\dist-installer"
#endif
#ifndef OutputName
#define OutputName "Torrenter-0.1.0-Setup"
#endif
#ifndef SetupIcon
#define SetupIcon "C:\Users\Scott\Desktop\Torrenter\torrenter\src\icons\qbittorrent.ico"
#endif
#ifndef LicenseFilePath
#define LicenseFilePath "C:\Users\Scott\Desktop\Torrenter\dist-installer\LICENSE.txt"
#endif

[Setup]
AppId={{9A570D98-EBCD-400E-AC4C-58B60189EF71}
AppName=Torrenter
AppVersion={#MyAppVersion}
AppVerName=Torrenter {#MyAppVersion}
AppPublisher=KarmanPrime
AppPublisherURL=https://github.com/KarmanPrime/Torrenter
AppSupportURL=https://github.com/KarmanPrime/Torrenter/issues
AppCopyright=Copyright (C) 2006-2026 The qBittorrent project; Torrenter modifications 2026 KarmanPrime
DefaultDirName={autopf}\Torrenter
DefaultGroupName=Torrenter
DisableProgramGroupPage=yes
LicenseFile={#LicenseFilePath}
OutputDir={#OutputDir}
OutputBaseFilename={#OutputName}
SetupIconFile={#SetupIcon}
UninstallDisplayIcon={app}\torrenter.exe
UninstallDisplayName=Torrenter
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=commandline
MinVersion=10.0
ChangesAssociations=yes
CloseApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional shortcuts:"; Flags: unchecked
Name: "associate"; Description: "Associate with magnet links and .torrent files"; GroupDescription: "File associations:"; Flags: checkedonce

[Files]
Source: "{#PayloadDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Torrenter"; Filename: "{app}\torrenter.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\Torrenter"; Filename: "{app}\torrenter.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Registry]
; Install location bookkeeping (unchanged).
Root: HKA; Subkey: "Software\KarmanPrime\Torrenter"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\KarmanPrime\Torrenter"; ValueType: string; ValueName: "InstallLocation"; ValueData: "{app}"

; Register Torrenter as a possible default for magnet links and .torrent files (Default Apps).
; HKA = HKLM for an all-users install, HKCU for a per-user install.
Root: HKA; Subkey: "Software\Torrenter"; Flags: uninsdeletekeyifempty; Tasks: associate
Root: HKA; Subkey: "Software\Torrenter\Capabilities"; Flags: uninsdeletekey; Tasks: associate
Root: HKA; Subkey: "Software\Torrenter\Capabilities"; ValueType: string; ValueName: "ApplicationName"; ValueData: "Torrenter"; Tasks: associate
Root: HKA; Subkey: "Software\Torrenter\Capabilities"; ValueType: string; ValueName: "ApplicationDescription"; ValueData: "Torrenter BitTorrent client"; Tasks: associate
Root: HKA; Subkey: "Software\Torrenter\Capabilities\FileAssociations"; ValueType: string; ValueName: ".torrent"; ValueData: "Torrenter.File.Torrent"; Tasks: associate
Root: HKA; Subkey: "Software\Torrenter\Capabilities\UrlAssociations"; ValueType: string; ValueName: "magnet"; ValueData: "Torrenter.Url.Magnet"; Tasks: associate
Root: HKA; Subkey: "Software\RegisteredApplications"; ValueType: string; ValueName: "Torrenter"; ValueData: "Software\Torrenter\Capabilities"; Tasks: associate; Flags: uninsdeletevalue

; ProgID for magnet links
Root: HKA; Subkey: "Software\Classes\Torrenter.Url.Magnet"; ValueType: string; ValueData: "Magnet URI"; Tasks: associate; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Torrenter.Url.Magnet"; ValueType: string; ValueName: "URL Protocol"; ValueData: ""; Tasks: associate
Root: HKA; Subkey: "Software\Classes\Torrenter.Url.Magnet\DefaultIcon"; ValueType: string; ValueData: """{app}\torrenter.exe"",0"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\Torrenter.Url.Magnet\shell\open\command"; ValueType: string; ValueData: """{app}\torrenter.exe"" ""%1"""; Tasks: associate

; ProgID for .torrent files
Root: HKA; Subkey: "Software\Classes\Torrenter.File.Torrent"; ValueType: string; ValueData: "Torrent File"; Tasks: associate; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Torrenter.File.Torrent\DefaultIcon"; ValueType: string; ValueData: """{app}\torrenter.exe"",0"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\Torrenter.File.Torrent\shell\open\command"; ValueType: string; ValueData: """{app}\torrenter.exe"" ""%1"""; Tasks: associate

; "Open with" entry for .torrent. Only our value is removed on uninstall; the shared .torrent key is kept.
; (Inno "ValueType: none" only creates the key, so the REG_NONE value is written from [Code] below.)

[Run]
; Optional finished-page checkbox. Windows 11 lets only the user pick defaults, so just open the settings page.
Filename: "{win}\explorer.exe"; Parameters: "ms-settings:defaultapps"; Description: "Open Windows Default Apps settings to choose Torrenter for magnet links and .torrent files"; Flags: postinstall nowait skipifsilent unchecked; Tasks: associate

[Code]
const
  REG_NONE_TYPE = 0;
  KEY_SET_VALUE_ACCESS = $0002;

function RegCreateKeyExW(hKey: LongWord; lpSubKey: String; Reserved: LongWord; lpClass: String;
  dwOptions: LongWord; samDesired: LongWord; lpSecurityAttributes: LongWord;
  var phkResult: LongWord; var lpdwDisposition: LongWord): LongInt;
  external 'RegCreateKeyExW@advapi32.dll stdcall';
function RegSetValueExW(hKey: LongWord; lpValueName: String; Reserved: LongWord; dwType: LongWord;
  lpData: LongWord; cbData: LongWord): LongInt;
  external 'RegSetValueExW@advapi32.dll stdcall';
function RegDeleteValueW(hKey: LongWord; lpValueName: String): LongInt;
  external 'RegDeleteValueW@advapi32.dll stdcall';
function RegCloseKey(hKey: LongWord): LongInt;
  external 'RegCloseKey@advapi32.dll stdcall';

function AssocRootKey: LongWord;
begin
  { HKA: HKLM for an all-users install, HKCU for a per-user install }
  if IsAdminInstallMode then
    Result := $80000002
  else
    Result := $80000001;
end;

function OpenOpenWithProgids(var Key: LongWord): Boolean;
var
  Disp: LongWord;
begin
  Result := RegCreateKeyExW(AssocRootKey, 'Software\Classes\.torrent\OpenWithProgids', 0, '', 0,
    KEY_SET_VALUE_ACCESS, 0, Key, Disp) = 0;
end;

procedure WriteOpenWithProgId;
var
  Key: LongWord;
begin
  if not WizardIsTaskSelected('associate') then
    Exit;
  if OpenOpenWithProgids(Key) then
  begin
    RegSetValueExW(Key, 'Torrenter.File.Torrent', 0, REG_NONE_TYPE, 0, 0);
    RegCloseKey(Key);
  end;
end;

procedure RemoveOpenWithProgId;
var
  Key: LongWord;
begin
  { Remove only our value; the shared .torrent key and OpenWithProgids key stay. }
  if OpenOpenWithProgids(Key) then
  begin
    RegDeleteValueW(Key, 'Torrenter.File.Torrent');
    RegCloseKey(Key);
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
    WriteOpenWithProgId;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usPostUninstall then
    RemoveOpenWithProgId;
end;