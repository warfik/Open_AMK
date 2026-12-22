#ifndef AppVersion
  #define AppVersion "1.2.0"
#endif

[Setup]
AppId={{782BD107-9F49-4870-8A19-2A0291E7D961}
AppName=OpenAMK
AppVersion={#AppVersion}
AppPublisher=OpenAMK Project
DefaultDirName={localappdata}\Programs\OpenAMK
DefaultGroupName=OpenAMK
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
WizardStyle=modern
ShowLanguageDialog=yes
OutputDir=..\dist
OutputBaseFilename=OpenAMK-{#AppVersion}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
ChangesAssociations=yes
UninstallDisplayIcon={app}\bin\OpenAMK.exe

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"

[CustomMessages]
en.EditScripts=Open .oamk scripts in the OpenAMK editor
ru.EditScripts=Открывать сценарии .oamk в редакторе OpenAMK
de.EditScripts=.oamk-Skripte im OpenAMK-Editor öffnen
en.ScriptName=OpenAMK script
ru.ScriptName=Сценарий OpenAMK
de.ScriptName=OpenAMK-Skript
en.Examples=Sample scripts
ru.Examples=Примеры сценариев
de.Examples=Beispielskripte

[Tasks]
Name: "associate"; Description: "{cm:EditScripts}"; Flags: unchecked
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "..\dist\stage\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\OpenAMK"; Filename: "{app}\bin\OpenAMK.exe"; WorkingDir: "{app}\bin"
Name: "{group}\{cm:Examples}"; Filename: "{app}\share\openamk\examples"
Name: "{userdesktop}\OpenAMK"; Filename: "{app}\bin\OpenAMK.exe"; WorkingDir: "{app}\bin"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\OpenAMK\OpenAMK\general"; ValueType: string; ValueName: "language"; ValueData: "{language}"
Root: HKCU; Subkey: "Software\Classes\.oamk\OpenWithProgids"; ValueType: string; ValueName: "OpenAMK.Script"; ValueData: ""; Flags: uninsdeletevalue; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\OpenAMK.Script"; ValueType: string; ValueName: ""; ValueData: "{cm:ScriptName}"; Flags: uninsdeletekey; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\OpenAMK.Script\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\bin\OpenAMK.exe"",0"; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\OpenAMK.Script\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\bin\OpenAMK.exe"" ""%1"""; Tasks: associate

[Run]
Filename: "{app}\bin\OpenAMK.exe"; Parameters: "--lang={language}"; WorkingDir: "{app}\bin"; Description: "{cm:LaunchProgram,OpenAMK}"; Flags: nowait postinstall skipifsilent
