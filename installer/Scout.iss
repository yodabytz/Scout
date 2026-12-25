#ifndef AppVersion
  #error AppVersion must be supplied by the build script
#endif
#ifndef PackageDir
  #error PackageDir must point to the deployed Scout folder
#endif
#ifndef InstallerOutputDir
  #define InstallerOutputDir "output"
#endif

[Setup]
AppId={{C0A7B4B1-5E1E-4F1F-9F6B-2C8E2F6A7B11}
AppName=Scout Newsreader
AppVersion={#AppVersion}
AppPublisher=Cerberix
DefaultDirName={localappdata}\Programs\Scout
DefaultGroupName=Scout Newsreader
OutputDir={#InstallerOutputDir}
OutputBaseFilename=Scout-{#AppVersion}-Setup
Compression=lzma
SolidCompression=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\scout.exe
SetupIconFile=..\scout.ico
VersionInfoVersion={#AppVersion}
WizardImageFile=scout-installer-logo.bmp
WizardSmallImageFile=scout-installer-logo-small.bmp
WizardImageStretch=no

[Files]
Source: "{#PackageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autodesktop}\Scout"; Filename: "{app}\scout.exe"; WorkingDir: "{app}"
Name: "{autoprograms}\Scout Newsreader\Scout"; Filename: "{app}\scout.exe"; WorkingDir: "{app}"
Name: "{autoprograms}\Scout Newsreader\Uninstall Scout"; Filename: "{uninstallexe}"

[Run]
Filename: "{app}\scout.exe"; Description: "Launch Scout Newsreader"; Flags: nowait postinstall skipifsilent
