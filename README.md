<p align="center">
  <img src="media/kistudio-pcb.png" alt="KiStudio: the PCB editor in the KiStudio workspace" width="100%">
</p>

# KiStudio

**KiCad's engine, a Circuit-Studio-style workspace.**

KiStudio is [KiCad](https://www.kicad.org) 10.0.8 with a different front end: one window
with a ribbon, document tabs, a Projects pane, command search, layer tabs, an Inspector,
docked property dialogs and a 3D view that switches in place inside the PCB editor.

The editors, file formats, libraries, plugins and the command-line tools are KiCad's,
unchanged. A project made in KiStudio opens in KiCad and the other way round. KiStudio is
a thin layer on top of KiCad, so it can follow KiCad's releases.

> Status: personal project, test releases. Based on KiCad **10.0.8**; planned to follow
> KiCad 11. Free software under the GNU GPL v3 or later, like KiCad.

---

## What KiStudio adds to KiCad

| | KiCad 10 | KiStudio |
|---|---|---|
| Windows | Project manager, schematic, PCB and 3D viewer are separate top-level windows | **One workspace window.** Project, Schematic, PCB, 3D View and the other editors are **tabs**; each tab can be **detached** to its own window and attached again |
| Commands | Menus and toolbars | **Ribbon** (Home, File, Edit, View, Place, Route, Inspect, Tools, Preferences ...) with each command's **shortcut shown in its label**, updated live when you change a hotkey |
| Finding a command | Browse the menus | **Command search** with suggestions and shortcuts; picking a result shows the command in the ribbon, and it only runs when you click it there |
| 3D | A separate 3D viewer window | **3D in place in the PCB tab** (Alt+3 toggles 2D/3D with the same zoom and position), plus a **3D View/Edit** toggle and a 3D tab that docks/undocks like the others |
| Property dialogs | Pop-up windows over the canvas | **Docked in the right column** under the Inspector, for both schematic and PCB; clicking elsewhere finishes the dialog |
| Selection details | Properties panel on the left | **Inspector on the right**, Altium/Circuit Studio style |
| Layers | Layer list in the Appearance panel | **Layer tabs** under the canvas, a button that **cycles the opacity of the other layers**, and **bottom-layer flip** buttons |
| Fabrication | Spread over File > Fabrication Outputs, Plot, Inspect, Tools | A **Fabrication ribbon tab**: DRC, zone fill, board statistics, Gerbers, drill, IPC-2581, ODB++, IPC-D-356, placement, BOM, STEP/VRML/IDF, GenCAD, Specctra, Hyperlynx ... in one place |
| Project files | Project tree in the project manager | **Projects pane** in the workspace: double-click opens a document as a tab; right-click: Open, **Go to File Location**, Copy Full Path |
| Schematic sheets | Hierarchy navigator in the schematic window | **Schematic Hierarchy** in the left column under the Projects pane; any sheet opens with a double-click |
| Reopening a project | Opens the project manager | **Session restore per project**: the documents and the front tab you left are opened again |
| Zoom | Zoom at cursor | **Smooth zoom that keeps following the pointer** while you scroll, also in 3D |
| Scroll safety | Mouse wheel can change a value under the pointer | **Wheel guard**: fields and drop-downs ignore the wheel while you scroll past them |
| Closing | Closes immediately | **Close confirmation** for documents and projects, against accidental clicks |
| Look | Light or dark, system widgets | **Dark bluish theme** following the OS light/dark setting, rounded tabs, resize cursors and smooth splitter resizing |
| Top bar | - | Quick buttons: **3D**, **3D View/Edit**, **Shortcuts**, **global unit toggle**, **grid** and a **KiCad command shell** |
| Plugins | Plugin and Content Manager window | Opens **as a tab** in the workspace; all KiCad plugins (e.g. KiKit) keep working |

Everything else is KiCad: the router, DRC/ERC, simulation, libraries, `kicad-cli`,
Python scripting (`import pcbnew`) and the IPC API.

---

## Workflows

### In-place 3D view inside the PCB editor

Alt+3 (KiCad's own shortcut) switches the PCB tab between 2D and 3D **in the same place**,
with the same zoom and position, like Altium's 3D mode. Rotate and zoom, then switch back
to keep routing. Zoom follows the pointer in 3D as it does in 2D.

![In-place 3D view in the PCB editor](media/inplace3d.gif)

### One window, document tabs

Project, schematic sheets and PCB live in tabs of one window. Sheets open from the
Schematic Hierarchy; any tab can be detached to a second monitor and attached again.

![Switching between schematic, PCB and project tabs](media/tabs.gif)

### Docked property dialogs

Double-click a symbol, footprint, track or pad: its properties open in the right column,
not over the drawing. Click anywhere else and the dialog is finished for you (OK if you
changed something, Cancel if you only looked).

![Symbol properties docked in the right column](media/dock.gif)

### Command search

Type part of a command's name. Suggestions show the shortcut and the ribbon tab; picking
one opens that tab and highlights the button. Nothing runs until you click it.

![Searching for the DRC rule editor](media/search.gif)

### Layer tabs and opacity cycling

Switch the active layer from the tabs under the canvas; the button next to the colour
swatch steps the opacity of all the *other* layers down, so the active one stands out.

![Layer tabs and the opacity button](media/layers.gif)

### Fabrication ribbon tab

All manufacturing outputs of the PCB editor in one ribbon tab, grouped as Check,
Manufacturing Files, Assembly, Drawings, 3D and Mechanical, and Other Formats. Every
button opens KiCad's own dialog.

![The Fabrication ribbon tab](media/fabrication.gif)

### Projects pane

Every file of the project, with a right-click menu: Open, Go to File Location, Copy Full
Path.

![Projects pane context menu](media/projects.gif)

---

## Works wherever KiCad 10 works

To you it is KiStudio (name, icon, window title, About box, its own taskbar identity on
Windows). To everything else it is **KiCad 10.0.8**:

- the programs keep KiCad's names: `kicad`, `kicad-cli`, `eeschema`, `pcbnew`, ...;
  `kicad-cli version` prints `10.0.8`;
- settings, library tables and plugins are **shared** with a KiCad 10 on the same machine
  (`%APPDATA%\kicad\10.0`, `~/.config/kicad/10.0`);
- scripts, plugins and **AI agents that drive KiCad** find and use it like KiCad:
  `import pcbnew`, the IPC API, KiCad's window classes and titles;
- `KISTUDIO_UI=0` starts the same programs with KiCad's own interface.

It can be installed next to a regular KiCad 10; neither changes the other.

## Install

| Platform | Package |
|---|---|
| Windows 10/11 (native) | `KiStudio-<version>-kicad10.0.8-x64-setup.exe` - self-contained (program, Python, libraries), per-user or all-users |
| Ubuntu 26.04 | `kistudio_<version>+kicad10.0.8-1~ubuntu26.04_amd64.deb` (`sudo apt install ./...deb`) or the `.tar.xz` with `install-kistudio.sh` |
| Ubuntu 24.04 | `kistudio_<version>+kicad10.0.8-1~ubuntu24.04_amd64.deb` (add `ppa:kicad/kicad-10.0-releases` first for KiCad 10 libraries) |
| Windows via WSL 2 | `Install-KiStudio.cmd` installs Ubuntu 26.04 and the Linux build in WSL |

The Windows installer is not code-signed: SmartScreen asks before running it, and a PC
with Smart App Control on refuses it (use the WSL route there). Full instructions are in
the release's `README.md`.

## How it is built

- **Language:** C++17 and wxWidgets, the same as KiCad; rendering is KiCad's OpenGL GAL
  (2D) and its 3D viewer, so it behaves the same on Windows and Linux and on any GPU
  with OpenGL support (on Windows, laptops with two GPUs are asked to use the discrete one).
- **Thin fork:** all new code is in one folder, `kistudio/`. KiCad itself is touched only
  by a small set of hooks (about 15, ~125 lines) behind `#ifdef KISTUDIO_UI`. Updating to
  a new KiCad release means re-applying a small patch, not merging a fork.
- **Build:** apply `kistudio-kicad-10.0.8.patch` to the KiCad 10.0.8 tag and build with
  `-DKISTUDIO_UI=ON` (`build-from-source.sh` for Linux, `build-windows.ps1` with vcpkg and
  Visual Studio for Windows).
- **Version:** one file, `kistudio/VERSION.txt`; changes are listed in
  `kistudio/CHANGELOG.md`.

## Known limits

- Only tested against KiCad 10.0.8.
- The in-place 3D view is for viewing; 3D editing stays in KiCad's 3D tab.
- Footprint and Pad Properties need a window about 1150 px high to dock; on a 1080p
  screen they pop up as in KiCad.
- Linux packages are built per Ubuntu release; other distributions build from source.
- macOS is not built or tested.

## License

GNU General Public License v3 or later, like KiCad. KiCad is © the KiCad developers;
KiStudio is an independent project and is not affiliated with or endorsed by the KiCad
project.

<sub>The animations were recorded from the Linux build at 1920×1080 with KiCad's
`video` demo project.</sub>
