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
#ifndef PythonVersion
  #define PythonVersion "3"
#endif
#ifndef KiCadVersion
  #define KiCadVersion "10.0.8"
#endif
#define KiCadSeries Copy(KiCadVersion, 1, RPos(".", KiCadVersion) - 1)

; KiCad's 3D models, at the release's tag.  Downloaded during setup (about 690 MB) rather
; than packed: they are 3.4 GB unpacked.  build-windows.ps1 gives the size the archive
; unpacks to (ModelsSize), so that the disk space is checked first.
#define ModelsUrl "https://gitlab.com/kicad/libraries/kicad-packages3D/-/archive/" + KiCadVersion + "/kicad-packages3D-" + KiCadVersion + ".zip"
#define ModelsFolder "kicad-packages3D-" + KiCadVersion
#ifndef ModelsSize
  #define ModelsSize "3387732675"
#endif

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
; Signed when build-windows.ps1 is given a certificate: it defines the sign tool "kistudio"
; on ISCC's command line (/Skistudio=<command with $f>) and SignTool here.
#ifdef SignTool
SignTool=kistudio
SignedUninstaller=yes
#endif
; What is installed, listed before anything is chosen (made by build-windows.ps1).
#ifdef ContentsFile
InfoBeforeFile={#ContentsFile}
#endif
; The 3D models are downloaded as a .zip archive.
ArchiveExtraction=full

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full"; Description: "Everything KiCad's own installer puts on a PC (3D models downloaded)"
Name: "compact"; Description: "KiStudio only (no libraries, 3D models, demos or translations)"
Name: "custom"; Description: "Custom"; Flags: iscustom

[Components]
Name: "program"; Description: "KiStudio: KiCad {#KiCadVersion} with the workspace, kicad-cli, Python 3 with pcbnew, wxPython, pip and kicad-python"; Types: full compact custom; Flags: fixed
Name: "libraries"; Description: "KiCad's symbol, footprint and template libraries"; Types: full
Name: "models"; Description: "KiCad's 3D models of the footprints (downloaded during setup: 690 MB)"; Types: full
Name: "demos"; Description: "KiCad's demo projects"; Types: full
Name: "translations"; Description: "Translations of KiCad (Preferences > Set Language)"; Types: full

[Tasks]
Name: "commands"; Description: "Put KiCad's commands on the PATH (kicad, kicad-cli, pcbnew ...)"; GroupDescription: "So that scripts and AI agents that work with KiCad find and start KiStudio:"
Name: "associate"; Description: "Open KiCad projects, schematics and boards with KiStudio"; GroupDescription: "So that scripts and AI agents that work with KiCad find and start KiStudio:"
Name: "agents"; Description: "Let AI agents and MCP servers find KiStudio (sets KICAD_PYTHON, KICAD_CLI_PATH, KICAD_APP_PATH)"; GroupDescription: "So that scripts and AI agents that work with KiCad find and start KiStudio:"
Name: "api"; Description: "Turn on KiCad's API server, through which agents, MCP servers and plugins work in the open KiStudio"; GroupDescription: "So that scripts and AI agents that work with KiCad find and start KiStudio:"
Name: "models"; Description: "Use the 3D models of the KiCad {#KiCadSeries} installed on this PC instead of downloading them (a link, nothing is copied)"; GroupDescription: "3D models:"; Check: StockModelsFound
Name: "toolicons"; Description: "Start menu entries for the KiStudio Command Prompt and KiCad's other programs"; GroupDescription: "Shortcuts:"
Name: "desktopicon"; Description: "Put a KiStudio shortcut on the Desktop"; GroupDescription: "Shortcuts:"; Flags: unchecked

[Dirs]
; The user's KiCad folders, as KiCad makes them when it starts (KiCad's paths.cpp).  Kept when
; KiStudio is removed: they hold the user's own work.
Name: "{userdocs}\KiCad\{#KiCadSeries}\projects"; Flags: uninsneveruninstall
Name: "{userdocs}\KiCad\{#KiCadSeries}\symbols"; Flags: uninsneveruninstall
Name: "{userdocs}\KiCad\{#KiCadSeries}\footprints"; Flags: uninsneveruninstall
Name: "{userdocs}\KiCad\{#KiCadSeries}\3dmodels"; Flags: uninsneveruninstall
Name: "{userdocs}\KiCad\{#KiCadSeries}\template"; Flags: uninsneveruninstall
Name: "{userdocs}\KiCad\{#KiCadSeries}\plugins"; Flags: uninsneveruninstall
Name: "{userdocs}\KiCad\{#KiCadSeries}\scripting"; Flags: uninsneveruninstall
Name: "{userdocs}\KiCad\{#KiCadSeries}\3rdparty"; Flags: uninsneveruninstall

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Components: program; Excludes: "\share\kicad\demos,\share\kicad\internat,\share\locale"; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#SourceDir}\share\kicad\demos\*"; DestDir: "{app}\share\kicad\demos"; Components: demos; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#SourceDir}\share\kicad\internat\*"; DestDir: "{app}\share\kicad\internat"; Components: translations; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#SourceDir}\share\locale\*"; DestDir: "{app}\share\locale"; Components: translations; Flags: recursesubdirs createallsubdirs ignoreversion
; Downloaded and unpacked by setup; moved to share\kicad\3dmodels afterwards (MoveModels).
Source: "{#ModelsUrl}"; DestName: "kicad-packages3D.zip"; DestDir: "{app}\share\kicad\3dmodels.download"; Components: models; ExternalSize: {#ModelsSize}; Check: ModelsDownloadWanted; Flags: external download extractarchive recursesubdirs createallsubdirs ignoreversion
Source: "api-on-first-start.txt"; DestDir: "{app}\share\kicad\resources\kistudio"; Tasks: api; Flags: ignoreversion
Source: "{#LibrariesDir}\*"; DestDir: "{app}"; Components: libraries; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#LicenseDir}\LICENSE*"; DestDir: "{app}\share\doc\kistudio"; Components: program; Flags: ignoreversion
Source: "{#LicenseDir}\AUTHORS.txt"; DestDir: "{app}\share\doc\kistudio"; Components: program; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\KiStudio"; Filename: "{app}\bin\kicad.exe"; AppUserModelID: "KiStudio.Workspace"; IconFilename: "{app}\share\kistudio\kistudio.ico"; Comment: "Schematic and PCB design in one workspace (KiCad {#KiCadSeries} engine)"
Name: "{autodesktop}\KiStudio"; Filename: "{app}\bin\kicad.exe"; AppUserModelID: "KiStudio.Workspace"; IconFilename: "{app}\share\kistudio\kistudio.ico"; Tasks: desktopicon
; What KiCad's installer puts in its Start menu folder.
Name: "{autoprograms}\KiStudio Tools\KiStudio Command Prompt"; Filename: "{cmd}"; Parameters: "/k ""{app}\bin\kistudio-cmd.bat"""; WorkingDir: "{userdocs}"; Comment: "kicad-cli, KiStudio's Python and pip"; Tasks: toolicons
Name: "{autoprograms}\KiStudio Tools\Schematic Editor (standalone)"; Filename: "{app}\bin\eeschema.exe"; Tasks: toolicons
Name: "{autoprograms}\KiStudio Tools\PCB Editor (standalone)"; Filename: "{app}\bin\pcbnew.exe"; Tasks: toolicons
Name: "{autoprograms}\KiStudio Tools\Gerber Viewer"; Filename: "{app}\bin\gerbview.exe"; Tasks: toolicons
Name: "{autoprograms}\KiStudio Tools\Calculator Tools"; Filename: "{app}\bin\pcb_calculator.exe"; Tasks: toolicons
Name: "{autoprograms}\KiStudio Tools\Image Converter"; Filename: "{app}\bin\bitmap2component.exe"; Tasks: toolicons
Name: "{autoprograms}\KiStudio Tools\Drawing Sheet Editor"; Filename: "{app}\bin\pl_editor.exe"; Tasks: toolicons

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
; After an update started from KiStudio (/RELAUNCH=1): KiStudio again, as the user who started it.
Filename: "{app}\bin\kicad.exe"; Flags: nowait runasoriginaluser; Check: RelaunchWanted

[UninstallRun]
; Only the link is removed (rmdir without /s never looks inside it).
Filename: "{cmd}"; Parameters: "/c rmdir ""{app}\share\kicad\3dmodels"""; Flags: runhidden; RunOnceId: "RemoveModelsLink"

[UninstallDelete]
; The downloaded 3D models (moved after setup unpacked them, so not in setup's log).  A link
; to an installed KiCad's models has been removed by [UninstallRun] before this.
Type: filesandordirs; Name: "{app}\share\kicad\3dmodels"
Type: filesandordirs; Name: "{app}\share\kicad\3dmodels.download"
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

{ Started by KiStudio's updater, which asks for KiStudio to be started again. }
function RelaunchWanted(): Boolean;
begin
  Result := ExpandConstant('{param:relaunch|0}') = '1';
end;

{ --- 3D models ------------------------------------------------------------------------------ }

function ModelsDir(): string;
begin
  Result := ExpandConstant('{app}\share\kicad\3dmodels');
end;

function DownloadDir(): string;
begin
  Result := ExpandConstant('{app}\share\kicad\3dmodels.download');
end;

function GetFileAttributes(lpFileName: string): DWord;
  external 'GetFileAttributesW@kernel32.dll stdcall';

{ A link (junction) to an installed KiCad's models, as the "models" task makes. }
function IsLink(const Path: string): Boolean;
var
  Attributes: DWord;
begin
  Attributes := GetFileAttributes(Path);
  Result := (Attributes <> $FFFFFFFF) and ((Attributes and $400) <> 0);
end;

{ Downloaded: not when the models are there already (an earlier installation downloaded
  them), nor when the user chose the installed KiCad's models instead. }
function ModelsDownloadWanted(): Boolean;
begin
  Result := not WizardIsTaskSelected('models')
            and not (DirExists(ModelsDir()) and not IsLink(ModelsDir())
                     and FileExists(ModelsDir() + '\Resistor_SMD.3dshapes\R_0603_1608Metric.step'));
end;

{ Setup unpacked the archive into 3dmodels.download\kicad-packages3D-<version>: the models go
  where KiCad looks for them (its 3D model folder variable is share\kicad\3dmodels). }
procedure MoveModels();
var
  Unpacked: string;
begin
  Unpacked := DownloadDir() + '\{#ModelsFolder}';

  if not DirExists(Unpacked) then
    exit;

  { The repository's own files are not models. }
  DelTree(Unpacked + '\.github', True, True, True);
  DelTree(Unpacked + '\CMakeModules', True, True, True);
  DeleteFile(Unpacked + '\CMakeLists.txt');
  DeleteFile(Unpacked + '\.gitignore');
  DeleteFile(Unpacked + '\.gitattributes');

  { A link is only removed, never what it leads to (DelTree does not go into a link). }
  if DirExists(ModelsDir()) then
    DelTree(ModelsDir(), True, True, True);

  if RenameFile(Unpacked, ModelsDir()) then
    DelTree(DownloadDir(), True, True, True)
  else
    Log('The 3D models could not be moved to ' + ModelsDir());
end;

{ --- environment for AI agents and MCP servers --------------------------------------------------- }

procedure SetVariable(const Name, Value: string; Wanted: Boolean);
var
  RootKey: Integer;
  SubKey, Present: string;
begin
  EnvironmentKey(RootKey, SubKey);

  if Wanted then
    RegWriteStringValue(RootKey, SubKey, Name, Value)
  { Only a value that names this KiStudio is taken away. }
  else if RegQueryStringValue(RootKey, SubKey, Name, Present) and (CompareText(Present, Value) = 0) then
    RegDeleteValue(RootKey, SubKey, Name);
end;

procedure SetAgentVariables(Wanted: Boolean);
begin
  SetVariable('KICAD_PYTHON', ExpandConstant('{app}\bin\python.exe'), Wanted);
  SetVariable('KICAD_CLI_PATH', ExpandConstant('{app}\bin\kicad-cli.exe'), Wanted);
  SetVariable('KICAD_APP_PATH', ExpandConstant('{app}'), Wanted);
end;

{ --- choices that depend on this PC --------------------------------------------------------------- }

var
  ComponentsChosen, TasksChosen: Boolean;

{ An earlier KiStudio installation, whose choices setup starts from. }
function PreviousInstallation(): Boolean;
var
  Key: string;
begin
  Key := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{6C1F8B0E-52A4-4F5B-9D0A-7C2E94B3A651}_is1';
  Result := RegValueExists(HKLM64, Key, 'Inno Setup: Setup Type')
            or RegValueExists(HKCU, Key, 'Inno Setup: Setup Type');
end;

{ The choices this PC suggests are made once, for a first installation, and not over the
  command line's (/COMPONENTS, /TASKS, /MERGETASKS). Setup goes through the pages also when
  it is silent, so this is done when the pages are shown. }
function SuggestChoices(): Boolean;
var
  Tail: string;
begin
  Tail := Uppercase(GetCmdTail());
  Result := (StockKiCadDir() <> '') and not PreviousInstallation()
            and (Pos('/COMPONENTS', Tail) = 0) and (Pos('TASKS', Tail) = 0);
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if not SuggestChoices() then
    exit;

  { With KiCad's own installation on the PC, its 3D models are linked rather than downloaded,
    and the agents keep finding that KiCad unless the user chooses otherwise. }
  if (CurPageID = wpSelectComponents) and not ComponentsChosen then
  begin
    ComponentsChosen := True;

    if StockModelsFound() then
      WizardSelectComponents('!models');
  end;

  if (CurPageID = wpSelectTasks) and not TasksChosen then
  begin
    TasksChosen := True;

    if StockKiCadDir() <> '' then
      WizardSelectTasks('!agents');

    if not WizardIsComponentSelected('models') and StockModelsFound() then
      WizardSelectTasks('models');
  end;
end;

{ The Ready page lists, besides the choices, everything setup does to the PC. }
function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo,
                         MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: string): string;
var
  Text: string;
begin
  Text := MemoDirInfo + NewLine + NewLine;

  if MemoTypeInfo <> '' then
    Text := Text + MemoTypeInfo + NewLine + NewLine;

  if MemoComponentsInfo <> '' then
    Text := Text + MemoComponentsInfo + NewLine + NewLine;

  if MemoGroupInfo <> '' then
    Text := Text + MemoGroupInfo + NewLine + NewLine;

  if MemoTasksInfo <> '' then
    Text := Text + MemoTasksInfo + NewLine + NewLine;

  Text := Text + 'Programs (in ' + ExpandConstant('{app}\bin') + '):' + NewLine
          + Space + 'KiStudio (kicad.exe), eeschema, pcbnew, gerbview, pl_editor, pcb_calculator, bitmap2component' + NewLine
          + Space + 'kicad-cli (command line: plots, Gerbers, BOM, ERC/DRC, STEP)' + NewLine
          + Space + 'Python {#PythonVersion} with pcbnew, wxPython, pip and the packages listed before' + NewLine
          + Space + 'ngspice (simulator) and its code models' + NewLine + NewLine;

  Text := Text + 'Folders:' + NewLine;

  if WizardIsComponentSelected('libraries') then
    Text := Text + Space + ExpandConstant('{app}\share\kicad\symbols, footprints, template') + NewLine;

  if WizardIsComponentSelected('models') then
    Text := Text + Space + ExpandConstant('{app}\share\kicad\3dmodels') + ' (downloaded from gitlab.com/kicad: 690 MB, 3.4 GB unpacked)' + NewLine
  else if WizardIsTaskSelected('models') then
    Text := Text + Space + ExpandConstant('{app}\share\kicad\3dmodels') + ' -> ' + StockModelsDir('') + NewLine;

  if WizardIsComponentSelected('demos') then
    Text := Text + Space + ExpandConstant('{app}\share\kicad\demos') + NewLine;

  Text := Text + Space + ExpandConstant('{userdocs}\KiCad\{#KiCadSeries}') + ' (projects, symbols, footprints, 3dmodels, template, plugins, scripting, 3rdparty)' + NewLine;

  if WizardIsTaskSelected('agents') then
    Text := Text + NewLine + 'Environment:' + NewLine
            + Space + 'KICAD_PYTHON=' + ExpandConstant('{app}\bin\python.exe') + NewLine
            + Space + 'KICAD_CLI_PATH=' + ExpandConstant('{app}\bin\kicad-cli.exe') + NewLine
            + Space + 'KICAD_APP_PATH=' + ExpandConstant('{app}') + NewLine;

  if WizardIsTaskSelected('commands') then
    Text := Text + Space + 'PATH + ' + CommandsDir() + NewLine;

  Result := Text;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    SetOnPath(CommandsDir(), WizardIsTaskSelected('commands'));
    SetAgentVariables(WizardIsTaskSelected('agents'));
    MoveModels();
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
  begin
    SetOnPath(CommandsDir(), False);
    SetAgentVariables(False);
  end;
end;
