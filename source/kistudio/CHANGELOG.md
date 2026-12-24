# KiStudio changes

The version is written once, in `kistudio/VERSION.txt`; the programs, the Linux launcher,
the packages and the installers take it from there. Every delivered change raises it:
the last number for fixes (0.2.1, 0.2.2 ...), the middle one for new features (0.3.0).

## 0.13.0

PCB and schematic editors (docked property dialogs):
- A properties dialog that is higher than the room in the panel column is docked all the
  same: the dock shows as much of it as the column has (at least 260 DIP) with a scroll bar,
  and the mouse wheel over the dialog scrolls it. Before, such a dialog opened as a window of
  its own, which on monitors of smaller height (1080p) was the rule for the footprint and pad
  dialogs.
- A docked dialog that KiCad moves (KiCad keeps a dialog inside the work area of its
  monitor, with coordinates that are the dock's and not the screen's once the dock is on a
  second monitor, as with **Span**) is put back in the dock at once.
- Every decision of the dock not to dock a dialog, or to let one go, is noted with the sizes
  it saw in `kistudio-dialog-dock.log` in the temporary folder (`%TEMP%` on Windows).

Windows installer:
- **Code signing.** `build-windows.ps1` signs every program and library and the installer when
  a certificate is given: `-SignPfx <file> -SignPassword <password>` (or the environment
  variables `KISTUDIO_SIGN_PFX` / `KISTUDIO_SIGN_PASSWORD`), or `-SignCommand "<command>"`
  (`KISTUDIO_SIGN_COMMAND`) for a tool that signs a file given as `$f` (Azure Trusted Signing,
  a hardware token, SignPath). Without one, the programs are unsigned as before, and Windows
  SmartScreen warns about an unknown publisher on a PC that has not seen the installer.

## 0.12.2

All:
- **Check for Updates** is on the Help page of the ribbon (its last group, KiStudio, next to
  About) and in the About box, on KiStudio's line; it is no longer in the ribbon's tab row.

## 0.12.1

All:
- The first look for updates no longer shows an error box about `kistudio_update.json`
  (the file does not exist before the first look).

## 0.12.0

All:
- **Updates from GitHub.** An **Update** button at the right end of the ribbon's tab row
  looks at the latest release of github.com/mdshourobh/Kistudio_C, shows its version and
  notes, and on Windows downloads the installer, checks it against the size and SHA-256
  GitHub gives, and installs it: KiStudio closes (asking about anything unsaved), setup runs
  and KiStudio starts again; or the update waits until KiStudio is closed. Once a day, when
  KiStudio starts, it looks by itself (can be switched off in the dialog); a newer release is
  then announced by the button ("Update 0.12.1"), in KiCad's notifications, and once by the
  dialog ("Skip This Version" stops that for the release).
- KiCad's own update check is no longer built in: it announces stock KiCad releases, which
  are not KiStudio.

## 0.11.1

3D view:
- The selection and the highlighted nets are drawn in the colour of the board's copper (a
  little brighter than the copper around them) instead of the green selection colour: it
  is copper that is shown, also where it is seen through the board.

## 0.11.0

PCB editor:
- **What is chosen in the Design panel stands out.** While items chosen in the Design panel
  are the selection, the rest of the board is dimmed (KiCad's net highlighting, with no net
  highlighted). A new **Dim the rest** slider at the top of the panel sets how much, 0 to
  90 %; it is KiCad's own highlight factor, so it sets the dimming of highlighted nets (Net
  Inspector, Highlight Net) too, and it is kept with KiCad's settings. Selecting something
  else in the editor ends the dimming.
- **Shortcuts for the layer tabs**: `[` and `]` make the previous or next layer active (all
  layers, as the arrows of the strip; KiCad's `+` and `-` go through the copper layers),
  `Alt+[` and `Alt+]` step the opacity of the other layers down and up (`H` still cycles
  normal, dimmed, hidden). They are KiCad actions: listed and changeable in
  Preferences > Hotkeys, and named in the tooltips of the strip.
- **Stackup** button on the layer tabs: opens Board Setup on Physical Stackup, KiCad's layer
  stack manager (copper layers, thicknesses, materials; the layers' names and which are in use
  are on Board Editor Layers next to it).

All editors:
- The command search lists every command that matches, not only the first ten: the list
  shows twelve at a time and scrolls with the mouse wheel (over the list or the search box),
  the arrow keys, Page Up and Page Down.

## 0.10.0

PCB editor and 3D view:
- **The selection in 3D.** What is selected in the PCB editor (tracks, arcs, vias, pads,
  zones, copper shapes, a whole net) and the highlighted nets are drawn over the 3D board
  in the 3D view's selection colour (Preferences > 3D Viewer > Colors): solid where they
  can be seen, and faintly through the parts and the board, so that a net can be followed
  under the components as in the PCB editor. The 3D view follows the selection as it
  changes, in the PCB tab (3D) and in the 3D Viewer. OpenGL rendering only (not the
  raytracer).

Property dialogs docked:
- **The freeze with a docked dialog.** A dialog shown in the side panel could be left
  waiting inside the editor while Windows took all input away from the editor, the
  dialog included: the PCB tab no longer reacted to anything, the other tabs did (seen
  with Footprint Properties, after clicking on the board again while it opened). A
  guard now looks at the windows themselves a few times a second: a docked dialog that
  cannot be reached for about a second is made reachable again, and becomes an ordinary
  pop-up window if that does not help. Each time is noted in
  `%TEMP%\kistudio-dialog-guard.log`.

## 0.9.0

Windows installer: KiStudio no longer needs KiCad on the PC.
- **3D models**: a new component downloads KiCad's 3D models during setup (690 MB from
  gitlab.com/kicad, 3.4 GB installed) into `share\kicad\3dmodels`, where KiCad looks for
  them. With KiCad of the same series installed, its models are linked instead, as before
  (the choice is on the Tasks page).
- **Demo projects** and **translations** of KiCad are installed (new components), with the
  toolkit's own translations of the standard dialogs.
- **Python as KiCad's**: `python -m venv` works (the two programs it copies were missing,
  so plugins of the new kind could not set up their environment), pip's commands work
  wherever KiStudio is installed, and the packages of KiCad's Python are there: pip,
  wheel, requests, Pillow, six, packaging, numpy, and kicad-python for KiCad's API.
- **KiStudio Command Prompt** and KiCad's other programs (standalone editors, Gerber
  Viewer, Calculator, Image Converter, Drawing Sheet Editor) in the Start menu.
- The user's folders (`Documents\KiCad\<series>\projects`, `symbols`, `footprints`,
  `3dmodels`, `template`, `plugins`, `scripting`, `3rdparty`) are made by setup, as KiCad
  makes them; they are kept when KiStudio is removed.
- **AI agents and MCP servers**: a task sets `KICAD_PYTHON`, `KICAD_CLI_PATH` and
  `KICAD_APP_PATH`, where KiCad MCP servers look for KiCad; another turns on KiCad's API
  server the first time each user starts KiStudio (Preferences > Plugins), through which
  agents, kicad-python scripts and IPC plugins work in the open KiStudio. Uninstalling
  removes the variables that name this KiStudio.
- Setup lists what it installs on its first page, and everything it will do on the Ready
  page (folders, variables, PATH).

All:
- The Python that plugins run with is a preference shared with an installed KiCad; when it
  names a Python that is no longer there (KiCad was removed), KiStudio's own is used.

## 0.8.0

Schematic and PCB editors:
- **Net Color** button on the schematic editor's Home page (Inspect group, after the
  rule check): select a wire, a label or a pin, click it and choose a colour. The net is
  drawn in that colour in the schematic (wires, junctions, labels, bus entries) and on
  the board (tracks, pads, ratsnest), at once when the PCB tab is open. "Clear Color" in
  the colour dialog takes it away. It is KiCad's own per-net colour of the project, the
  one the PCB editor's Appearance panel shows under Nets, so a colour set there is drawn
  in the schematic too.
- A net's colour is kept when the board is saved before the net is on the board (KiCad
  dropped the colours of nets the board did not have).

PCB editor:
- The layer tabs keep their height when the Net Inspector or the Search panel is opened
  at the bottom (View > Panels): they shared a row with those panels and were stretched
  to their height.

Property dialogs docked:
- A docked dialog can no longer hold the editor with nothing to click: Escape cancels it
  wherever the keyboard is, and it becomes an ordinary pop-up window when its panel is
  hidden or has less room than the dialog needs, or when two clicks elsewhere in the
  editor could not finish it.

## 0.7.2

All:
- About box: KiStudio's line has its GitHub project next to the contact address:
  "KiStudio: mdshourobh@gmail.com · github.com/mdshourobh/Kistudio_C", both links.

## 0.7.1

All:
- The Projects pane comes back at the top of its column (it came back below the Design
  panel).
- The Donate button of the ribbon's Help page reads "Donate to KiCad" too.

## 0.7.0

All:
- **Projects Panel** button on every editor's Home page (next to Zoom to Fit): the
  Projects pane, once closed with its close button, could not be brought back.
- About box: KiStudio's contact, mdshourobh@gmail.com, under the version line (apart
  from KiCad's contributors). The Donate button now reads "Donate to KiCad"; it opens
  KiCad's donation page, and KiStudio takes no donations.

## 0.6.2

All:
- Two documents at once: the bar between them can be dragged (the documents waiting
  behind the two reached under it and took the clicks).

## 0.6.1

All:
- The right-click menu of the document tabs did nothing on Windows: Show, Detach, Close
  and the new Side by Side / Above and Below commands were lost on the way (their menu
  ids were too large for Windows' 16-bit command ids). They work now.

## 0.6.0

All:
- **Two documents at once.** Right-click a tab: Side by Side With, or Above and Below
  With, and another open document. Each half is the whole editor with its ribbon. The bar
  between them moves the division (double-click: halves); Swap, turn and Show Alone are
  in the same menu. Another document brought to the front takes the place of a half.
- **Span**: a toggle at the right end of the ribbon's tab row spreads the KiStudio window
  over side-by-side monitors that are the same (size, resolution, scaling), so that two
  monitors are used like one ultrawide screen. Click again to put the window back.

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
