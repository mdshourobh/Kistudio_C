# KiStudio changes

The version is written once, in `kistudio/VERSION.txt`; the programs, the Linux launcher,
the packages and the installers take it from there. Every delivered change raises it:
the last number for fixes (0.2.1, 0.2.2 ...), the middle one for new features (0.3.0).

## 0.5.0

Schematic and PCB editors:
- **IPC plugin buttons on the ribbon.** Plugins of KiCad's new kind (IPC API, installed
  through the Plugin and Content Manager) had their buttons only on KiCad's top toolbar,
  which the ribbon replaces, so they could not be started at all. They are now a
  "Plugins" group on the Tools page, with each plugin's icon and name, in the order and
  with the "Show button" choices of Preferences > Plugins. The group follows plugins as
  they become ready, are installed or removed, and the search box finds them.

## 0.4.2

All:
- Faster start and project opening, especially with many PCM packages installed: KiCad
  looked for IPC plugins by walking the whole 3rd-party folder (every installed footprint,
  symbol and 3D model file) on the UI thread, three times while a project opened its
  editors. It now looks only where plugins are installed, and skips a repeat search when
  no plugin changed within the last 30 seconds, so plugin environments are not checked
  again either.
- The PCM library search at start no longer walks into library folders.
- Plugins becoming ready no longer rebuild the editor toolbars once per plugin while a
  board is still loading: the rebuilds are combined into one.
- Background jobs (library loading) no longer re-lay out every status bar on each progress
  step; this kept the window "Not Responding" for seconds after a project opened.

## 0.4.1

All:
- Design panel: By Sheet names the schematic sheets also on a board that has not been
  updated from the schematic yet (its footprints have no sheet names): the names are read
  from the project's schematic files through the footprints' schematic paths. Footprints
  that are on the board only are grouped as such.
- Design panel: choosing items opens the Inspector when it is hidden, since that is where
  they are edited.

## 0.4.0

All:
- **Design panel** in the PCB editor's left column: components by sheet, as a bill of
  materials or by reference prefix; footprint references and values; nets by net class;
  tracks by layer and width; vias; zones; text; graphics; other items. Choosing entries
  (several with Ctrl or Shift, or a whole group) selects them on the board for editing
  together in the Inspector; double-click zooms to them; the context menu selects their
  references, values or pads and opens KiCad's bulk-edit dialogs. Shown and hidden with
  the Design Panel button (Home, View).

## 0.3.0

All:
- **Open File** on the Home page of the Project tab, next to Open Project: opens a
  schematic, a board, a project, a drawing sheet or a Gerber, drill or job file as a tab.
  A schematic or a board is shown in its project, which is loaded first when another one
  is open. For one that belongs to no project, KiStudio offers to create the project next
  to it, or opens it in a separate editor window as KiCad does.
- A sheet of the open project with a name of its own opens in that project, also when its
  folder holds several projects.
- A schematic or a board without a project, opened from the file browser ("Open with",
  double-click) or as `kicad <file>`, no longer stops at "does not appear to be a KiCad
  project file": KiStudio starts and offers to create its project, as Open File does.

Windows:
- "Open with" in Explorer lists KiStudio as "KiStudio", apart from an installed KiCad's
  programs (it was "KiCad EDA", told apart only by its icon).

## 0.2.1

Windows:
- KiStudio's Python finds the packages installed for KiCad in
  Documents\KiCad\10.0\3rdparty, as KiCad's own does: plugins whose Python part is
  installed there (KiKit's backend, for one) work, and "KiKit installation not found"
  no longer appears when KiKit is installed for KiCad.

## 0.2.0

Windows:
- Property dialogs (Symbol, Footprint, Track & Via, Wire ... Properties) dock in the right
  column under the Inspector, as on Linux; a dialog opened from one (Configure Paths,
  Color Picker) comes in front of it.
- The Plugin and Content Manager opens as a tab.
- KiStudio's own icon on kicad.exe, the taskbar, Alt+Tab and the title bar of detached
  editors, and a taskbar button of its own, no longer grouped under an installed KiCad's.
- On PCs with two graphics processors, the NVIDIA or AMD one draws KiStudio.

All:
- A project opens as it was left: the documents that were open, and the tab that was in
  front (the first time, with its board).
- A Debian package for Ubuntu 24.04 next to the one for 26.04.

## 0.1.0

First test release: KiCad 10.0.8 with the KiStudio workspace for Linux (Ubuntu 26.04,
WSL) and Windows.
