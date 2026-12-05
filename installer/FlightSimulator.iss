#define AppName "Flight Simulator — Cinematic Edition"
#ifndef PayloadDir
  #error PayloadDir must point to a staged game directory
#endif

[Setup]
AppId={{B2CF4353-5048-41B2-B9B0-4F12916E630C}
AppName={#AppName}
AppVersion=1.0.0
AppPublisher=Mohamed Ashraf
AppPublisherURL=https://github.com/MohamedAshraf-DE/Flight-Simulator
AppSupportURL=https://github.com/MohamedAshraf-DE/Flight-Simulator/issues
AppUpdatesURL=https://github.com/MohamedAshraf-DE/Flight-Simulator/releases
DefaultDirName={localappdata}\Programs\Flight Simulator
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
SetupIconFile=..\OpenGL_Flightsim\branding\flight.ico
UninstallDisplayIcon={app}\flight.ico
LicenseFile=..\LICENSE
OutputDir=..\dist
OutputBaseFilename=Flight-Simulator-v1.0.0-Windows-x64-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional shortcuts:"

[Files]
Source: "{#PayloadDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\OpenGL_Flightsim\branding\flight.ico"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\Flight Simulator"; Filename: "{app}\flightsim.exe"; WorkingDir: "{app}"; IconFilename: "{app}\flight.ico"
Name: "{group}\Uninstall Flight Simulator"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Flight Simulator"; Filename: "{app}\flightsim.exe"; WorkingDir: "{app}"; IconFilename: "{app}\flight.ico"; Tasks: desktopicon

[Run]
Filename: "{app}\flightsim.exe"; Description: "Launch Flight Simulator"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent
