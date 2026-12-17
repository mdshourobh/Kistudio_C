; KiStudio for Windows: the installer (Inno Setup 6).
;
; Compile with ISCC, giving it where things are:
;   ISCC /DKiCadVersion=10.0.8 /DSourceDir=<installed tree>
;        /DLibrariesDir=<folder with share\kicad\symbols ...> /DLicenseDir=<KiCad sources>
;        /DOutputDir=<folder> kistudio.iss
; packaging\windows\build-windows.ps1 does that.

; KiStudio's version is written once, in kistudio\VERSION.txt.
#ifndef KiStudioVersion
  #define VersionFile FileOpen(AddBackslash(SourcePath) + "..\..\VERSION.txt")
  #define KiStudioVersion Trim(FileRead(VersionFile))
  #expr FileClose(VersionFile)
  #undef VersionFile
#endif
#ifndef KiCadVersion
  #define KiCadVersion "10.0.8"
#endif
#define KiCadSeries Copy(KiCadVersion, 1, RPos(".", KiCadVersion) - 1)

[Setup]
AppId={{6C1F8B0E-52A4-4F5B-9D0A-7C2E94B3A651}
AppName=KiStudio
AppVersion={#KiStudioVersion}
AppVerName=KiStudio {#KiStudioVersion} (KiCad {#KiCadVersion})
AppPublisher=KiStudio (unofficial KiCad build)
AppComments=KiCad {#KiCadVersion} with the KiStudio workspace
DefaultDirName={autopf}\KiStudio
DisableProgramGroupPage=yes
DisableWelcomePage=no
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog commandline
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir={#OutputDir}
OutputBaseFilename=KiStudio-{#KiStudioVersion}-kicad{#KiCadVersion}-x64-setup
SetupIconFile={#SourceDir}\share\kistudio\kistudio.ico
UninstallDisplayIcon={app}\share\kistudio\kistudio.ico
UninstallDisplayName=KiStudio {#KiStudioVersion} (KiCad {#KiCadVersion})
VersionInfoVersion={#KiStudioVersion}.0
VersionInfoDescription=KiStudio setup
LicenseFile={#LicenseDir}\LICENSE.GPLv3
Compression=lzma2/max
SolidCompression=yes
LZMAUseSeparateProcess=yes
LZMANumBlockThreads=4
WizardStyle=modern
ChangesEnvironment=yes
ChangesAssociations=yes
CloseApplications=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full"; Description: "KiStudio with KiCad's libraries"
Name: "compact"; Description: "KiStudio only (no libraries)"
Name: "custom"; Description: "Custom"; Flags: iscustom

[Components]
Name: "program"; Description: "KiStudio (KiCad {#KiCadVersion} with the KiStudio workspace)"; Types: full compact custom; Flags: fixed
Name: "libraries"; Description: "KiCad's symbol, footprint and template libraries"; Types: full

[Tasks]
Name: "commands"; Description: "Put KiCad's commands on the PATH (kicad, kicad-cli, pcbnew ...)"; GroupDescription: "So that scripts and AI agents that work with KiCad find and start KiStudio:"
Name: "associate"; Description: "Open KiCad projects, schematics and boards with KiStudio"; GroupDescription: "So that scripts and AI agents that work with KiCad find and start KiStudio:"
Name: "models"; Description: "Use the 3D models of the KiCad {#KiCadSeries} that is installed on this PC"; GroupDescription: "3D models (not part of this package):"; Check: StockModelsFound
Name: "desktopicon"; Description: "Put a KiStudio shortcut on the Desktop"; GroupDescription: "Shortcuts:"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Components: program; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#LibrariesDir}\*"; DestDir: "{app}"; Components: libraries; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#LicenseDir}\LICENSE*"; DestDir: "{app}\share\doc\kistudio"; Components: program; Flags: ignoreversion
Source: "{#LicenseDir}\AUTHORS.txt"; DestDir: "{app}\share\doc\kistudio"; Components: program; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\KiStudio"; Filename: "{app}\bin\kicad.exe"; AppUserModelID: "KiStudio.Workspace"; IconFilename: "{app}\share\kistudio\kistudio.ico"; Comment: "Schematic and PCB design in one workspace (KiCad {#KiCadSeries} engine)"
Name: "{autodesktop}\KiStudio"; Filename: "{app}\bin\kicad.exe"; AppUserModelID: "KiStudio.Workspace"; IconFilename: "{app}\share\kistudio\kistudio.ico"; Tasks: desktopicon

[Registry]
; Where KiStudio is, for programs that ask.
Root: HKA; Subkey: "Software\KiStudio"; ValueType: string; ValueName: "InstallPath"; ValueData: "{app}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\KiStudio"; ValueType: string; ValueName: "Version"; ValueData: "{#KiStudioVersion}"
Root: HKA; Subkey: "Software\KiStudio"; ValueType: string; ValueName: "KiCadVersion"; ValueData: "{#KiCadVersion}"

; "kistudio" from the Run box and from programs that start others by name.
Root: HKA; Subkey: "Software\Microsoft\Windows\CurrentVersion\App Paths\kistudio.exe"; ValueType: string; ValueName: ""; ValueData: "{app}\bin\kicad.exe"; Flags: uninsdeletekey

; KiCad's own names, when KiStudio is to be the KiCad that is found.
Root: HKA; Subkey: "Software\Microsoft\Windows\CurrentVersion\App Paths\kicad.exe"; ValueType: string; ValueName: ""; ValueData: "{app}\bin\kicad.exe"; Flags: uninsdeletekey; Tasks: commands
Root: HKA; Subkey: "Software\Microsoft\Windows\CurrentVersion\App Paths\kicad-cli.exe"; ValueType: string; ValueName: ""; ValueData: "{app}\bin\kicad-cli.exe"; Flags: uninsdeletekey; Tasks: commands
Root: HKA; Subkey: "Software\Microsoft\Windows\CurrentVersion\App Paths\pcbnew.exe"; ValueType: string; ValueName: ""; ValueData: "{app}\bin\pcbnew.exe"; Flags: uninsdeletekey; Tasks: commands
Root: HKA; Subkey: "Software\Microsoft\Windows\CurrentVersion\App Paths\eeschema.exe"; ValueType: string; ValueName: ""; ValueData: "{app}\bin\eeschema.exe"; Flags: uninsdeletekey; Tasks: commands

; File types.  All three open the workspace with the file's project.  FriendlyAppName is the
; name Explorer shows for KiStudio in "Open with"; without it Explorer takes the program's
; own description ("KiCad EDA"), the same as an installed KiCad's.
Root: HKA; Subkey: "Software\Classes\KiStudio.Project"; ValueType: string; ValueName: ""; ValueData: "KiCad project"; Flags: uninsdeletekey; Tasks: associate
Root: HKA; Subkey: "Software\Classes\KiStudio.Project\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\share\kistudio\kistudio.ico"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\KiStudio.Project\shell\open"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "KiStudio"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\KiStudio.Project\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\bin\kicad.exe"" ""%1"""; Tasks: associate
Root: HKA; Subkey: "Software\Classes\.kicad_pro"; ValueType: string; ValueName: ""; ValueData: "KiStudio.Project"; Flags: uninsdeletevalue; Tasks: associate
Root: HKA; Subkey: "Software\Classes\.kicad_pro\OpenWithProgids"; ValueType: string; ValueName: "KiStudio.Project"; ValueData: ""; Flags: uninsdeletevalue; Tasks: associate

Root: HKA; Subkey: "Software\Classes\KiStudio.Schematic"; ValueType: string; ValueName: ""; ValueData: "KiCad schematic"; Flags: uninsdeletekey; Tasks: associate
Root: HKA; Subkey: "Software\Classes\KiStudio.Schematic\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\share\kistudio\kistudio.ico"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\KiStudio.Schematic\shell\open"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "KiStudio"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\KiStudio.Schematic\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\bin\kicad.exe"" ""%1"""; Tasks: associate
Root: HKA; Subkey: "Software\Classes\.kicad_sch"; ValueType: string; ValueName: ""; ValueData: "KiStudio.Schematic"; Flags: uninsdeletevalue; Tasks: associate
Root: HKA; Subkey: "Software\Classes\.kicad_sch\OpenWithProgids"; ValueType: string; ValueName: "KiStudio.Schematic"; ValueData: ""; Flags: uninsdeletevalue; Tasks: associate

Root: HKA; Subkey: "Software\Classes\KiStudio.Board"; ValueType: string; ValueName: ""; ValueData: "KiCad board"; Flags: uninsdeletekey; Tasks: associate
Root: HKA; Subkey: "Software\Classes\KiStudio.Board\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\share\kistudio\kistudio.ico"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\KiStudio.Board\shell\open"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "KiStudio"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\KiStudio.Board\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\bin\kicad.exe"" ""%1"""; Tasks: associate
Root: HKA; Subkey: "Software\Classes\.kicad_pcb"; ValueType: string; ValueName: ""; ValueData: "KiStudio.Board"; Flags: uninsdeletevalue; Tasks: associate
Root: HKA; Subkey: "Software\Classes\.kicad_pcb\OpenWithProgids"; ValueType: string; ValueName: "KiStudio.Board"; ValueData: ""; Flags: uninsdeletevalue; Tasks: associate

[Run]
; The 3D models of the KiCad that is installed, through a link: nothing is copied.
Filename: "{cmd}"; Parameters: "/c mklink /J ""{app}\share\kicad\3dmodels"" ""{code:StockModelsDir}"""; Flags: runhidden; Tasks: models; Check: ModelsLinkWanted
Filename: "{app}\bin\kicad.exe"; Description: "Start KiStudio"; Flags: nowait postinstall skipifsilent

[UninstallRun]
; Only the link is removed (rmdir without /s never looks inside it).
Filename: "{cmd}"; Parameters: "/c rmdir ""{app}\share\kicad\3dmodels"""; Flags: runhidden; RunOnceId: "RemoveModelsLink"

[UninstallDelete]
; What Python writes beside its modules when they are first used.
Type: filesandordirs; Name: "{app}\bin\Lib"
Type: filesandordirs; Name: "{app}\bin\scripting"
Type: filesandordirs; Name: "{app}\share\kicad\scripting"

[Code]
const
  UserEnvironment = 'Environment';
  SystemEnvironment = 'SYSTEM\CurrentControlSet\Control\Session Manager\Environment';

function CommandsDir(): string;
begin
  Result := ExpandConstant('{app}\cmd');
end;

{ The KiCad of the same series that KiCad's own installer put on this PC, if any. }
function StockKiCadDir(): string;
var
  Location: string;
begin
  Result := '';

  if RegQueryStringValue(HKLM64, 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\KiCad {#KiCadSeries}',
                         'InstallLocation', Location) and DirExists(Location) then
    Result := RemoveBackslash(Location)
  else if DirExists(ExpandConstant('{commonpf64}\KiCad\{#KiCadSeries}')) then
    Result := ExpandConstant('{commonpf64}\KiCad\{#KiCadSeries}');
end;

function StockModelsDir(Param: string): string;
begin
  Result := StockKiCadDir() + '\share\kicad\3dmodels';
end;

function StockModelsFound(): Boolean;
begin
  Result := (StockKiCadDir() <> '') and DirExists(StockModelsDir(''));
end;

{ Not over models that are already there (a link from an earlier installation, or a copy). }
function ModelsLinkWanted(): Boolean;
begin
  Result := StockModelsFound() and not DirExists(ExpandConstant('{app}\share\kicad\3dmodels'));
end;

procedure EnvironmentKey(var RootKey: Integer; var SubKey: string);
begin
  if IsAdminInstallMode() then
  begin
    RootKey := HKLM;
    SubKey := SystemEnvironment;
  end
  else
  begin
    RootKey := HKCU;
    SubKey := UserEnvironment;
  end;
end;

function WithoutFolder(const Path, Folder: string): string;
var
  Rest, Item: string;
  At: Integer;
begin
  Result := '';
  Rest := Path;

  while Rest <> '' do
  begin
    At := Pos(';', Rest);

    if At = 0 then
    begin
      Item := Rest;
      Rest := '';
    end
    else
    begin
      Item := Copy(Rest, 1, At - 1);
      Rest := Copy(Rest, At + 1, Length(Rest));
    end;

    if (Item <> '') and (CompareText(RemoveBackslash(Item), RemoveBackslash(Folder)) <> 0) then
    begin
      if Result <> '' then
        Result := Result + ';';

      Result := Result + Item;
    end;
  end;
end;

procedure SetOnPath(const Folder: string; Wanted: Boolean);
var
  RootKey: Integer;
  SubKey, Path, Changed: string;
begin
  EnvironmentKey(RootKey, SubKey);

  if not RegQueryStringValue(RootKey, SubKey, 'Path', Path) then
  begin
    { A Path that is there but cannot be read is left alone. }
    if RegValueExists(RootKey, SubKey, 'Path') then
      exit;

    Path := '';
  end;

  Changed := WithoutFolder(Path, Folder);

  if Wanted then
  begin
    if Changed <> '' then
      Changed := Changed + ';';

    Changed := Changed + Folder;
  end;

  if Changed <> Path then
    RegWriteExpandStringValue(RootKey, SubKey, 'Path', Changed);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
    SetOnPath(CommandsDir(), WizardIsTaskSelected('commands'));
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
    SetOnPath(CommandsDir(), False);
end;
