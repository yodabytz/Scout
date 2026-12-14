#define AppVersion "0.1.0"

[Setup]
AppId={{C0A7B4B1-5E1E-4F1F-9F6B-2C8E2F6A7B11}
AppName=Scout Newsreader
AppVersion={#AppVersion}
AppPublisher=Cerberix
DefaultDirName={localappdata}\Programs\Scout
DefaultGroupName=Scout Newsreader
OutputDir=C:\Scout\installer-output
OutputBaseFilename=Scout-{#AppVersion}-Setup
Compression=lzma
SolidCompression=yes
PrivilegesRequired=lowest
ArchitecturesInstallIn64BitMode=x64
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\scout.exe
WizardImageFile=installer\scout-installer-logo.bmp
WizardSmallImageFile=installer\scout-installer-logo-small.bmp
WizardImageStretch=no

[Files]
Source: "C:\Scout\package\Scout\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autodesktop}\Scout"; Filename: "{app}\scout.exe"; WorkingDir: "{app}"
Name: "{autoprograms}\Scout Newsreader\Scout"; Filename: "{app}\scout.exe"; WorkingDir: "{app}"
Name: "{autoprograms}\Scout Newsreader\Uninstall Scout"; Filename: "{uninstallexe}"

[Run]
Filename: "{app}\scout.exe"; Description: "Launch Scout Newsreader"; Flags: nowait postinstall skipifsilent
