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
Root: HKA; Subkey: "Software\KarmanPrime\Torrenter"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\KarmanPrime\Torrenter"; ValueType: string; ValueName: "InstallLocation"; ValueData: "{app}"
Root: HKA; Subkey: "Software\KarmanPrime\Torrenter\Capabilities"; ValueType: string; ValueName: "ApplicationName"; ValueData: "Torrenter"; Tasks: associate
Root: HKA; Subkey: "Software\KarmanPrime\Torrenter\Capabilities"; ValueType: string; ValueName: "ApplicationDescription"; ValueData: "Torrenter BitTorrent client"; Tasks: associate
Root: HKA; Subkey: "Software\KarmanPrime\Torrenter\Capabilities\FileAssociations"; ValueType: string; ValueName: ".torrent"; ValueData: "Torrenter.File.Torrent"; Tasks: associate
Root: HKA; Subkey: "Software\KarmanPrime\Torrenter\Capabilities\UrlAssociations"; ValueType: string; ValueName: "magnet"; ValueData: "Torrenter.Url.Magnet"; Tasks: associate
Root: HKA; Subkey: "Software\RegisteredApplications"; ValueType: string; ValueName: "Torrenter"; ValueData: "Software\KarmanPrime\Torrenter\Capabilities"; Tasks: associate; Flags: uninsdeletevalue

Root: HKA; Subkey: "Software\Classes\Torrenter.File.Torrent"; ValueType: string; ValueData: "BitTorrent File"; Tasks: associate; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Torrenter.File.Torrent\DefaultIcon"; ValueType: string; ValueData: """{app}\torrenter.exe"",1"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\Torrenter.File.Torrent\shell\open\command"; ValueType: string; ValueData: """{app}\torrenter.exe"" ""%1"""; Tasks: associate

Root: HKA; Subkey: "Software\Classes\Torrenter.Url.Magnet"; ValueType: string; ValueData: "Magnet URI"; Tasks: associate; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Torrenter.Url.Magnet\DefaultIcon"; ValueType: string; ValueData: """{app}\torrenter.exe"",1"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\Torrenter.Url.Magnet\shell\open\command"; ValueType: string; ValueData: """{app}\torrenter.exe"" ""%1"""; Tasks: associate

Root: HKA; Subkey: "Software\Classes\.torrent"; ValueType: string; ValueName: "Content Type"; ValueData: "application/x-bittorrent"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\.torrent"; ValueType: string; ValueData: "Torrenter.File.Torrent"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\magnet"; ValueType: string; ValueData: "URL:Magnet URI"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\magnet"; ValueType: string; ValueName: "URL Protocol"; ValueData: ""; Tasks: associate
Root: HKA; Subkey: "Software\Classes\magnet"; ValueType: string; ValueName: "Content Type"; ValueData: "application/x-magnet"; Tasks: associate
