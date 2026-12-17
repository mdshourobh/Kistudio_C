# KiStudio 0.2.1

What changed in each version: `CHANGELOG.md` (0.2.1 changed only the Windows program;
the Linux packages are 0.2.0). The version is in the file names and in
Help > About; on Linux `kistudio --version`.

KiStudio is KiCad 10.0.8 with a different interface: one workspace window with a ribbon,
document tabs for the project, schematic, PCB, 3D view and KiCad's other editors and
tools, a Projects pane, a command search, layer tabs and an Inspector. The editors, the file formats, the libraries and the
command-line tools are KiCad's, unchanged.

It is a test release for engineers to try. It is free software under the GNU General
Public License, version 3 or later, like KiCad (see `docs/`).

## What is in this folder

| Folder | What it is for |
|---|---|
| `linux/` | The program for 64-bit PCs: a Debian package for Ubuntu 26.04 and one for Ubuntu 24.04, and an installer script with its archive (Ubuntu 26.04) |
| `windows/` | The Windows program: `KiStudio-0.2.1-kicad10.0.8-x64-setup.exe` |
| `windows/wsl/` | The other way on Windows: KiStudio's Linux build inside WSL 2 |
| `source/` | Everything needed to build it yourself: the patch for KiCad 10.0.8, build scripts for Linux and Windows, and the KiStudio sources for reading |
| `docs/` | Licence texts and notices |

Copy the whole folder; the WSL installer expects `linux/` and `windows/` side by side.

## Install on Linux (Ubuntu 26.04 or 24.04)

Either way KiStudio goes to `/opt/kistudio`, with **KiStudio** in the application menu
and the `kistudio` command. Use one of the two, not both.

### The Debian package

```
cd linux
sudo apt install ./kistudio_0.2.0+kicad10.0.8-1~ubuntu26.04_amd64.deb
```

On **Ubuntu 24.04** take the package of that release instead:

```
cd linux
sudo add-apt-repository ppa:kicad/kicad-10.0-releases
sudo apt install ./kistudio_0.2.0+kicad10.0.8-1~ubuntu24.04_amd64.deb
```

(The first line gives KiCad 10's libraries; without it Ubuntu 24.04 installs those of
KiCad 7.0, which lack the newer parts.)

`apt` installs the packages KiStudio needs along with it, and KiCad's symbol, footprint
and template libraries. Update with the same command and a newer file; remove with
`sudo apt remove kistudio` (your settings, projects and the libraries stay).

- The libraries come from where your system gets `kicad-symbols`: Ubuntu 26.04's own
  archive has those of KiCad 9.0, which work. For KiCad 10's, add the KiCad project's
  archive first: `sudo add-apt-repository ppa:kicad/kicad-10.0-releases`.
- 3D models are not installed (several GB): `sudo apt install kicad-packages3d`.
- The package can be installed next to Ubuntu's `kicad` package. KiCad's command names
  (`kicad`, `kicad-cli`, `pcbnew` ...) are linked into `/usr/local/bin` only when no
  other KiCad is on the PATH; `sudo KISTUDIO_KICAD_COMMANDS=no apt install ./...deb`
  (or `yes`) decides it instead.
- It replaces a KiStudio that was installed with the installer below.

### The installer script

```
cd linux
bash install-kistudio.sh
```

It installs the packages KiStudio needs with `apt` (it asks for your password), adds the
KiCad project's archive for KiCad 10's libraries, and unpacks the `.tar.xz` package.
Options: `--with-3d-models` (KiCad's 3D model library, several GB),
`--kicad-commands=yes|no`, `--help`. Remove it with `bash uninstall-kistudio.sh`. This is
what the Windows installer uses inside WSL.

Each package runs on its Ubuntu release only (it uses that system's libraries); the
installer script and its archive are for Ubuntu 26.04. On another distribution, build
from source (below).

## Install on Windows 10 / 11

### The Windows program

Run `windows\KiStudio-0.2.1-kicad10.0.8-x64-setup.exe`. It needs nothing else: the
program, the libraries it is built on, Python, and KiCad's symbol, footprint and template
libraries are in it (800 MB installed). It installs for you alone without administrator
rights (to `%LOCALAPPDATA%\Programs\KiStudio`), or for everyone on the PC (to
`C:\Program Files\KiStudio`), and adds **KiStudio** to the Start menu. Remove it in
Windows' Settings > Apps.

The installer's options:

- **Put KiCad's commands on the PATH**: `kicad`, `kicad-cli`, `pcbnew` and the others are
  then found by scripts and by AI agents that work with KiCad, and start KiStudio. Only
  these commands go on the PATH (a `cmd` folder), not KiStudio's Python and libraries.
- **Open KiCad projects, schematics and boards with KiStudio**: a double-click on a
  `.kicad_pro`, `.kicad_sch` or `.kicad_pcb` file opens the workspace with its project.
- **Use the 3D models of the KiCad that is installed on this PC**: offered when KiCad
  10.0 is installed. The models are not copied; KiStudio's folder gets a link to them.
  Without a KiCad on the PC, boards are shown in 3D without component models.

It can be installed next to KiCad. Settings and libraries tables (`%APPDATA%\kicad\10.0`)
are shared with a KiCad 10.0 on the same PC; KiCad's own toolbars and menus are as
before when you start KiCad.

The program is not signed. Windows may ask before running the installer ("Windows
protected your PC" > More info > Run anyway), and a PC with **Smart App Control**
switched on does not run it at all: use the WSL way there.

### Inside WSL 2

KiStudio's Linux build runs on Windows through WSL 2 (Windows Subsystem for Linux); its
windows appear on the Windows desktop like any other program's.

1. Open the `windows\wsl` folder and double-click **Install-KiStudio.cmd**. It gets what
   is not there yet, from the Internet:
   - WSL itself, if the PC has none: Windows asks for administrator rights, and has to
     be restarted once. Run the installer again afterwards;
   - Ubuntu 26.04 (about 0.5 GB), if it is not installed, with a Linux user: it asks
     for a user name and a password of your choice;
   - KiStudio inside Ubuntu, with the packages it needs and KiCad's libraries;
   - the **KiStudio (WSL)** shortcut in the Start menu.
   For a Desktop shortcut as well: `Install-KiStudio.cmd -DesktopShortcut`. To keep
   KiStudio in a Linux of its own, apart from an Ubuntu you already use:
   `Install-KiStudio.cmd -Distro KiStudio`.
2. Start **KiStudio (WSL)** from the Start menu.

Both ways can be installed on one PC: the Windows program's shortcut is **KiStudio**, this
one's is **KiStudio (WSL)**.

Projects can live on the Windows disk (`C:\...` is `/mnt/c/...` inside KiStudio) or in
the Linux home folder, which Windows Explorer shows under `\\wsl.localhost\Ubuntu-26.04`.
Opening files from the Linux home folder is noticeably faster.

Requirements: Windows 10 21H2 or Windows 11 with WSL 2 and WSLg (the current WSL from the
Microsoft Store has both), about 2 GB of disk space, and a graphics driver that supports
WSL (current Intel, AMD and NVIDIA drivers do).

Remove: `powershell -ExecutionPolicy Bypass -File windows\wsl\Uninstall-KiStudio.ps1 -RemoveFromWsl`.

## KiStudio and KiCad

To you it is KiStudio: the menu entry, the icon, the window title, the About box.

To everything else it is KiCad 10.0.8, so scripts, plugins and AI agents that work with
KiCad work with it, and can find and start it:

- the programs keep KiCad's names: `kicad`, `kicad-cli`, `eeschema`, `pcbnew`, `gerbview`,
  `pl_editor`, `pcb_calculator`, in the `bin` folder of the installation. On Linux the
  installer puts them on the PATH unless another KiCad is already there
  (`--kicad-commands=yes` to do it anyway); on Windows it is an option of the installer
  that is on unless you switch it off;
- `kicad-cli version` prints `10.0.8`; the full version string is `10.0.8-kistudio-0.2.0`;
- `kicad` started with a project, a schematic or a board opens the workspace with that
  project (and with the schematic, when a schematic was given);
- `import pcbnew` works (in the system's Python on Linux, in `bin\python.exe` on
  Windows), and KiCad's IPC API (Preferences > Plugins > Enable KiCad API) serves the
  same interface as KiCad 10;
- projects, libraries and settings (`~/.config/kicad/10.0`, `%APPDATA%\kicad\10.0`) are
  KiCad's, and are shared with a KiCad 10 on the same system;
- the windows of the editors keep KiCad's class and titles ("... — PCB Editor"), and the
  running program is `kicad` (`kicad.exe`);
- on Windows the installation is also recorded in the registry, for programs that look
  there: `Software\KiStudio` (`InstallPath`, `KiCadVersion`), `App Paths\kicad.exe`, and
  the usual entry in the list of installed programs.

`KISTUDIO_UI=0` in the environment starts the same programs with KiCad's own interface,
which is a quick way to tell a KiStudio problem from a KiCad one.

## Using it

- `kistudio` or `kistudio /path/to/project.kicad_pro`.
- Double-click a file in the **Projects** pane to open it as a tab; right-click for
  "Go to File Location".
- **Search commands** (top right): type a name, pick a result, and the ribbon shows where
  that command is. It runs when you click it there.
- **Fabrication** tab of the PCB editor (between Tools and Preferences): everything for
  the manufacturer in one place. Check (DRC, fill zones, board statistics, board
  setup), Manufacturing Files (Gerbers, drill, IPC-2581, ODB++, IPC-D-356), Assembly
  (placement, BOM, footprint report), Drawings (plot, print), 3D and Mechanical (STEP,
  VRML, IDF) and Other Formats. The buttons open KiCad's own dialogs.
- **Properties dialogs** of the schematic and the PCB editor (double-click or E on a
  symbol, sheet, label, footprint, track, pad ...) open docked in the right column under
  the Inspector instead of as pop-up windows; the column widens for the dialog and goes
  back when you press OK or Cancel. You do not have to: clicking anywhere else in the
  editor (or closing the window) finishes the dialog for you, with OK if you changed or
  clicked anything in it and with Cancel if you only looked, and your click then selects
  what you clicked on. A dialog that is too big for the window pops up as before:
  Footprint Properties and Pad Properties need a window about 1150 pixels high, so they
  dock on a 1440p or ultrawide screen and pop up on a 1080p one.
  `KISTUDIO_DOCK_DIALOGS=0 kistudio` switches this off.
- The **Projects** pane is always at the top of the left side; the Schematic Hierarchy
  and anything else docked there follow below it.
- **A project opens as you left it**: the documents that were open (Schematic, PCB, 3D View,
  the editors and tools) open again in their tabs, and the tab that was in front comes to
  the front. The first time a project is opened in KiStudio it opens with its board.
  `KISTUDIO_AUTO_OPEN=0` switches this off.
- **Everything on the Project page opens as a tab**: Symbol Editor, Footprint Editor,
  Gerber Viewer, Image Converter, Calculator Tools, Drawing Sheet Editor and the Plugin
  and Content Manager, next to Schematic, PCB and 3D View. Ctrl+Alt+1 to 9 and 0 switch
  between them. Double-click a Gerber, drill or `.kicad_wks` file in the Projects pane
  to see it in its tab. The Plugin and Content Manager is still a modal dialog: choose
  another tab (or Close) to leave it.
- **Alt+3 in the PCB tab** (KiCad's 3D Viewer shortcut, or the 3D button at the top
  right) shows the board in 3D in place of the 2D board, and Alt+3 again brings the 2D
  board back. The 3D view starts at the same place and zoom as the 2D view, looking
  straight down, and the 2D view follows where you moved the 3D view unless you turned
  it. It is for looking: turn and zoom with the mouse; edits made in 2D show up the next
  time you switch. Ctrl+Alt+4 opens the 3D view as a tab of its own, with its settings.
- **3D View / 3D Edit** (the button next to 3D, top right of the PCB and 3D tabs)
  chooses what Alt+3 and the 3D buttons do. "3D View" is the Altium-like view in
  place described above. "3D Edit" is KiCad's normal 3D viewer as a tab of its own,
  with its ribbon, Appearance panel and all its commands. The button shows the current
  choice, a click switches (an open 3D view moves along), and the choice is remembered.
- **>_** opens a terminal in the project folder with `kicad-cli` ready.
- **Shortcuts** (next to the 3D button, top right) opens the list of keyboard shortcuts,
  where you can search and change them.
- Tabs can be detached to their own window (second monitor) and attached again.
- Closing a tab or the KiStudio window asks first (Yes / No), so a stray click closes
  nothing. With unsaved changes you get KiCad's own Save / Discard / Cancel instead.
  `KISTUDIO_CONFIRM_CLOSE=0 kistudio` switches the question off.
- More in `source/kistudio/README.md`.

## Graphics

KiStudio draws with OpenGL, like KiCad: any Intel, AMD or NVIDIA graphics with a current
driver will do; nothing in it is made for one graphics card. On a laptop with two graphics
processors (the processor's own and an NVIDIA or AMD one) the Windows program asks to be
drawn by the more capable one; Windows' Settings > System > Display > Graphics can still
choose per program. If the drawing is wrong or slow on an old graphics chip, KiCad's
Preferences > Common > Rendering engine: Fallback draws without OpenGL.

## Known limits of this test release

- Linux packages for Ubuntu 26.04 and 24.04 only. The Windows program is for 64-bit Windows 10/11 (Intel/AMD).
- The Windows program is not signed (see above), and has had far less use than the
  Linux build.
- English only (KiCad's translations are not built in).
- Under WSL the mouse pointer sometimes stops changing shape (no resize arrows) after
  the PC has slept or been locked. That is WSLg, not KiStudio. Close KiStudio and start
  it again: when no other Linux window is open it restarts WSLg's display first, which
  brings the pointer shapes back. With other Linux windows open, use
  `kistudio --refresh-display` (it closes them).
- KiCad's demo projects and 3D models are not included (Linux: `--with-3d-models` or
  `sudo apt install kicad-packages3d`; Windows: the installer's link to an installed KiCad).
- Please report what you find, with "Copy Version Info" from Help > About KiStudio.

## Build from source

Linux (Ubuntu 26.04):

```
cd source
bash build-from-source.sh
```

It downloads KiCad 10.0.8 and its build dependencies, applies
`kistudio-kicad-10.0.8.patch` (all of KiStudio: a new `kistudio/` folder and fifteen small
hooks in KiCad's sources), builds, and installs to `/opt/kistudio`.

To make the Debian package from what was built and installed:
`bash kistudio/packaging/deb/build-deb.sh --output .` (needs `dpkg-dev`). Its
dependencies are worked out on the system it runs on, so the package is for that
release of Ubuntu or Debian.

Windows 10/11, in PowerShell:

```
cd source
powershell -ExecutionPolicy Bypass -File build-windows.ps1
```

It gets what is missing (Visual Studio's C++ build tools, Git, SWIG and Inno Setup with
winget; vcpkg, which builds KiCad's dependencies; KiCad's sources and libraries), builds
KiStudio and makes the installer in `C:\kistudio-build\dist`. The first run takes two
to three hours and about 40 GB. Smart App Control has to be off on the PC that builds.

The complete corresponding source of the programs in `linux/` and `windows/` is KiCad
10.0.8 (https://gitlab.com/kicad/code/kicad, tag `10.0.8`) with that patch.

## Files

- `CHANGELOG.md`: what changed in each version
- `linux/kistudio_0.2.0+kicad10.0.8-1~ubuntu26.04_amd64.deb`: the program as a Debian package
- `linux/kistudio_0.2.0+kicad10.0.8-1~ubuntu24.04_amd64.deb`: the same for Ubuntu 24.04
- `linux/kistudio-0.2.0-kicad10.0.8-ubuntu26.04-amd64.tar.xz`: the program, for the installer script
- `linux/install-kistudio.sh`, `linux/uninstall-kistudio.sh`
- `windows/KiStudio-0.2.1-kicad10.0.8-x64-setup.exe`: the Windows program's installer
- `windows/wsl/Install-KiStudio.cmd`, `windows/wsl/Install-KiStudio.ps1`,
  `windows/wsl/Uninstall-KiStudio.ps1`: KiStudio inside WSL 2
- `source/kistudio-kicad-10.0.8.patch`, `source/build-from-source.sh`,
  `source/build-windows.ps1`, `source/kistudio/`
- `SHA256SUMS.txt`: checksums of the above

