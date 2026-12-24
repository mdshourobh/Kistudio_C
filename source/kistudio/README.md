# KiStudio shell

A thin layer on top of stock KiCad that gives its programs a ribbon interface and presents
the project manager, schematic editor, PCB editor, 3D viewer and KiCad's other editors and
tools (symbol editor, footprint editor, Gerber viewer, image converter, calculator,
drawing sheet editor, plugin manager) as tabs of one workspace.
KiCad stays the engine; nothing in the editors is reimplemented.

Baseline: KiCad `10.0.8` (branch `kistudio/10.0`).

## What is here

| Path | Purpose |
|---|---|
| `shell/kistudio_theme.*` | The colour palette (light and dark), rounded ribbon, tab and pane caption drawing |
| `shell/kistudio_ribbon.*` | Ribbon generated from a frame's menu bar and action registry |
| `shell/kistudio_workspace.*` | The workspace window, its document tabs, detaching, attaching and closing documents, the Projects pane, and the shells of the project manager, schematic editor and 3D viewer |
| `shell/kistudio_canvas.*` | Keeps the drawing still while a panel border or the window is dragged |
| `shell/kistudio_view3d.*` | Mouse wheel of the 3D view zooms about the pointer |
| `shell/kistudio_search.*` | The search box of the ribbon: finds a command and shows where it is |
| `shell/kistudio_input.*` | Keeps the mouse wheel from changing drop-down lists, spin fields and sliders |
| `shell/kistudio_dialog_dock.*` | Shows an editor's property dialogs docked in its right column |
| `shell/kistudio_embed.h` | Platform interface for hosting a frame inside the workspace window |
| `shell/kistudio_embed_gtk.cpp` | Its implementation for GTK on X11 (Linux, WSLg), and the widget style sheet |
| `shell/kistudio_embed_win.cpp` | Its implementation for Windows |
| `shell/kistudio_embed_none.cpp` | Stubs for platforms without an implementation (frames are stacked instead) |
| `shell/kistudio_shell_pcb.*` | Shell of the PCB editor |
| `shell/kistudio_shell_sch.*` | Shell of the schematic editor, and showing the sheet kept in a file |
| `pcb/kistudio_layer_tabs.*` | Layer tabs under the PCB canvas: active layer, visibility, single-layer mode |
| `pcb/kistudio_design_browser.*` | Design panel of the PCB editor: components by sheet or as a bill of materials, nets, tracks, text and the rest, to select and edit together |
| `scripts/kistudio` | Launcher for Linux: picks the light or dark look from the desktop and starts `kicad` |
| `packaging/deb/` | Makes the Debian package of an installed tree |
| `packaging/windows/` | Builds KiStudio on Windows and makes its installer; the command shims |
| `CMakeLists.txt` | Builds `kistudio_shell` and links it into `kicad`, `eeschema`, `pcbnew`, the 3D viewer, `gerbview`, `pl_editor` and `pcb_calculator`; builds the image converter as a module |

## One window, several documents

KiCad's programs are separate top-level frames, and KiCad itself treats a hidden frame as
"not open" (it reloads the file when the frame is shown again). The shell keeps them as
frames, open, and changes only where their native windows live:

- there is one workspace window, and it is nothing but a place for the frames. A frame's
  native window is made a child of it, the way a window manager places a client inside
  its frame window, so it is drawn inside the workspace and has no title bar of its own.
  This happens before the frame is first shown, so it never appears as a window of its own;
- every frame has the same layout: the ribbon across the top, then the frame's tool bars
  and side panels, and directly above the canvas the document tabs. There is a tab for
  the project and one for each document or tool that is open (Schematic, PCB, 3D View,
  Symbol Editor and so on); one that is closed has no tab. The active tab is the frame's
  own document; because all frames fill the same window the strips read as one set of
  tabs. When they do not all fit, the tabs of the other documents first lose their
  detach and close buttons (still in the tab's right-click menu) and then their names;
- a document is opened by double-clicking its entry in the Projects pane, by KiCad's own
  commands (the project page's editor buttons, "Switch to PCB Editor", the 3D button) or
  with Ctrl+Alt+1 / 2 / 3 / 4 (5 to 9 and 0 for the tools, in the order of the project
  page), and choosing a tab brings that document's frame to the
  front inside the workspace. Nothing is reloaded and no other window appears. The 3D
  view is opened by the PCB editor, which is opened first when necessary;
- every schematic file in the Projects pane opens the sheet that is kept in it: the
  schematic editor is brought forward (opened if needed) and switched to that sheet with
  KiCad's "change sheet" action, as the Schematic Hierarchy panel does. A file used for
  several sheets shows the first of them; a file that is not part of the schematic is
  reported in the editor's message bar;
- KiCad's own ways of switching (cross-probing, "switch to PCB editor") keep working: the
  tabs follow whichever frame is in front;
- loading a project in the project manager opens its board straight away;
- closing the workspace window closes KiCad, with the usual questions about unsaved work.
  Its position and size are kept in `kistudio_workspace.txt` in KiCad's settings folder.

Dialogs, menus and tooltips stay ordinary pop-up windows of their frame. A dialog is
kept in front of the workspace window, not only of its frame: the frame is a child
window, which a window manager does not stack dialogs over, so a click on the workspace
would otherwise put it in front of an open dialog that is waiting for an answer. The
shell names the workspace window as the dialog's owner just before the dialog is first
shown (`dialogOwnerHook` in `shell/kistudio_embed_gtk.cpp`).

### Projects pane

Double-clicking an entry opens it. Every entry also has a context menu (right-click):

- **Open** for the project, schematic sheets, the board and the 3D view; **Open in Text
  Editor** for any other file, with the text editor chosen in KiCad's preferences;
- **Go to File Location** opens the desktop's file browser at the file's folder with the
  file selected (**Open Folder in File Browser** for a folder). On Linux this is the
  freedesktop `FileManager1` service, or the default application for the folder when no
  file manager offers it. Under WSL it is Windows Explorer, on the file's
  `\\wsl.localhost\…` path. The 3D view's location is that of the board it shows;
- **Copy Full Path** puts the path on the clipboard.

### Opening files

KiCad's project manager opens projects only. The Home page of the Project tab has an
**Open File** button next to Open Project (`chooseFileToOpen` and `openFileInWorkspace` in
`shell/kistudio_workspace.cpp`) that opens any file the workspace can show, as a tab:

- a project (`.kicad_pro`) is loaded, as with Open Project;
- a schematic (`.kicad_sch`) or a board (`.kicad_pcb`) is shown in its project: the project
  of the same name next to it; else the open project, when the file is in its folder or in
  a folder below it (a sheet with a name of its own, in a folder that may hold several
  projects); else the one project in its folder (as on the command line).
  When another project is open, that project is loaded first; KiCad asks about unsaved
  changes as usual, and nothing more happens when the user keeps the open project. A
  schematic file shows its sheet, as from the Projects pane;
- a schematic or a board that belongs to no project: the user is asked whether to
  **Create Project** next to it, named after it (an empty project file, which is what KiCad
  writes itself when it has no template), or to open it in a **Separate Window**, the
  stock KiCad editor program, as KiCad opens such files;
- a board that is not its project's own board (a project has one) opens in a separate
  window too;
- a drawing sheet (`.kicad_wks`) or a Gerber, drill or job file goes to the drawing sheet
  editor or the Gerber viewer tab, as from the Projects pane.

Everything is done by KiCad's own actions (`kicad.Control.loadProject`,
`editOtherSch`, `editOtherPCB`, `viewGerbers`, `editDrawingSheet`), which take the file as
their parameter. Symbol and footprint libraries are not opened this way: KiCad edits them
through its library tables (Manage Symbol Libraries, Manage Footprint Libraries).

The same happens to a schematic or a board that KiStudio is started with (a double-click or
"Open with" in the file browser, or `kicad <file>`) and whose project is not found next to
it: instead of KiCad's "does not appear to be a KiCad project file", the workspace starts
and then opens the file as Open File does, asking whether to create a project for it
(`ProjectOfArgument` leaves the file in `KISTUDIO_PENDING_FILE`; `AttachProjectManager`
opens it once the program is up).

A shell button of a Home page can follow one of the page's actions in that action's group
(`RIBBON_CUSTOM_BUTTON::afterAction`); that is how Open File sits next to Open Project.

### Side panels: bringing them back

A side panel closed with its close button comes back from the ribbon: the **Projects
Panel** button on every editor's Home page (next to Zoom to Fit) for the Projects pane,
which comes back at the top of its column,
the **Design Panel** button (PCB editor, Home) for the Design panel, and KiCad's own
**View > Panels** list for KiCad's panels (Hierarchy Navigator, Ctrl+H; Properties, which
is the Inspector; Search; Net Navigator or Net Inspector; Appearance; Design Blocks). The
search box finds all of them by name.

### Two documents at once

A tab's right-click menu has **Side by Side With** and **Above and Below With**, each
listing the other documents that are open in the workspace window. The document whose
tab was clicked goes on the left (or on top), the chosen one next to it (or below it).
Each half is the whole editor, with its ribbon, its document tabs and its side panels.

- The bar between the two moves the division (from 15 % to 85 %); a double-click on it
  makes halves again.
- While two documents are shown, a tab click or a shortcut that brings another document
  takes the place of the half it came from (its tabs were used), or of the one in front.
  A document KiCad brings forward itself (the symbol editor opened from the schematic,
  cross-probing) takes the place of the half worked in last.
- The menu of either of the two has **Swap Left and Right** (or Top and Bottom),
  **Show Above and Below** (or Side by Side) and **Show Alone**, which gives the whole
  window back to that document. Closing one of the two, or detaching it into a window of
  its own, also ends the split.
- How it is done: the platform code fits every frame to the area `DocumentArea()` gives
  it: the whole container, or during a split the half of its document. The documents
  waiting behind the two get the first half, so that none of them is under the bar. The split is kept in the
  environment (`KISTUDIO_SPLIT`) like the other workspace state, for the code of every
  module. It lasts while the program runs.

### One window over two monitors

**Span**, the last of the quick buttons at the right end of the ribbon's tab row,
spreads the workspace window over the monitor it is on and the monitors beside it that
are the same (same size, resolution and scaling, edge to edge in one row), as one wide
screen: their work areas joined, as high as all of them allow (without the taskbar).
Two such monitors then work like an ultrawide one, for instance with the schematic on one
and the board on the other (see "Two documents at once"). Clicking Span again puts the
window back where and how it was (maximised or not). It is lit while the window is
spread. Where no such monitor stands beside the window's one, it says so and does
nothing. On Windows the window's invisible resize borders are allowed for, so that what is
seen of it covers the monitors exactly. A spread window that is maximised is on one
monitor again; one closed while spread is spread again at the next start, when the
monitors are there (`kistudio_workspace.txt` has a sixth number for it).

### Detaching, attaching and closing

Every tab but Project carries two buttons, also available from the tab's context menu:

- **Detach** hands the document's window back to the desktop: it becomes an ordinary
  window with its own title bar, position and size, for example on a second monitor.
  It keeps its document tabs, so the other documents and the way back are one click away;
  **Attach** (the same button, in any tab strip) puts it back into the workspace window.
- **Close** closes the document's frame in either state; KiCad asks about unsaved changes
  as usual. A document that is opened again starts attached.

### Asking before closing

A tab is closed with one click and KiStudio with one more, so the shell asks first
("Close Schematic?", "Close KiStudio? Every open tab is closed with it.", Yes or No):

- when a tab is closed with its close button or from its menu;
- when a detached document's window is closed with the window's own close button;
- when the workspace window is closed, and when KiCad's Quit is used from any editor
  (File > Quit, Ctrl+Q).

It does not ask where KiCad already does: a document with unsaved changes (the star in its
title) gets KiCad's own "Save changes?" with Save, Discard and Cancel, and nothing else.
Frames that KiCad closes itself (with the project, with the workspace) close without a
question, and so does the plugin manager. `KISTUDIO_CONFIRM_CLOSE=0` closes without asking,
as stock KiCad does.

The programs live in separate shared libraries that share no C++ state, so the frames find
each other by window name, talk through plain menu events with fixed ids, and keep their
few shared flags (detached documents, pending requests) in the process environment.

### Platforms

Hosting is platform code behind `shell/kistudio_embed.h`, with one implementation for
each platform:

- **GTK on X11** (`kistudio_embed_gtk.cpp`), which is what KiCad uses on every Linux
  session type, including XWayland and WSLg;
- **Windows** (`kistudio_embed_win.cpp`): a hosted frame becomes a child window of the
  workspace window's container (`SetParent`, with the window styles of a child) and gets
  its own styles back when it is detached;
- **none** (`kistudio_embed_none.cpp`, or `KISTUDIO_EMBED=0`): the shell falls back to
  stacked frames: attached documents share one position and size, and choosing a tab
  raises that frame in the same place. macOS has no equivalent of hosting and would stay
  stacked.

A hosted frame is a toplevel window inside another of the program's toplevel windows, which
GTK does not expect. Two things a window manager does for an ordinary window are therefore
done here: a click gives the frame the keyboard, and the toolkit is told that the pointer
is in the frame. The second matters after every pointer grab (each click, each menu that
closes): GTK then looks up the window under the pointer again, finds the workspace window
first, and would discard the frame's motion and wheel events until the pointer left the
frame and came back (`EMBED::TrackPointer`).

What is different on Windows:

- a child window hears nothing of becoming the active window, so the frame is told
  (`wxEVT_ACTIVATE`) when it is brought to the front or clicked in;
- a child window has no menu bar; the frame's is taken off it (the ribbon has its menus),
  also for detached frames, where `wxMenuBar::Show( false )` alone does nothing;
- the shell is a static library in each of the program's modules (`kicad.exe` and the
  editors' DLLs), so a variable of the hosting code exists once per module. What all of
  them must know (a frame's styles from before it was hosted, the active frame) is kept
  in properties of the windows (`SetProp`);
- a frame that is placed, fitted or raised is asked to draw again: the drawing of an
  editor that was loaded behind another frame is otherwise not drawn until it is used;
- transparency in the shell's own drawing (`Veil`) goes through the graphics context
  (`DrawGlass` in `shell/kistudio_theme.cpp`), because GDI has none;
- drawings need no looking after while sizes change (`EMBED::SteadiesDrawings`);
- placing property dialogs inside a frame (`EMBED::WatchDialogs` and what goes with it)
  is not implemented yet: the dialogs open as windows of their own.

## Updates from GitHub

KiStudio's releases are the releases of github.com/mdshourobh/Kistudio_C
(`shell/kistudio_update.cpp`):

- **Check for Updates**, on the Help page of every editor's ribbon (a KiStudio group at its
  end, next to About) and in the About box on KiStudio's line, asks GitHub for the latest
  release, compares its version with this one and shows its notes. "Download and
  Install" (Windows) downloads the installer of the release with a progress window and
  checks it: its size and its SHA-256 must be the ones GitHub gives for the file. KiStudio
  then closes as by its close button, asking about anything unsaved, and a small PowerShell
  command started beforehand waits for it to end, runs the installer (`/SILENT
  /CLOSEAPPLICATIONS /RELAUNCH=1`; Windows asks for permission when KiStudio is installed for
  all users) and setup starts KiStudio again, as the user who started the update. "When
  KiStudio Closes" leaves KiStudio open and installs at the end. Linux packages are
  updated with the system's package manager; the dialog opens the release page.
- When KiStudio starts it looks by itself, 15 seconds later in the background, at most once
  in 20 hours (`kistudio_update.json` in the settings folder holds when, what was found and
  the choices). A newer release is announced in KiCad's notifications (the bell in the status bar) and once by the
  dialog; "Skip This Version" stops the dialog for that release, and the check box in the
  dialog switches the looking off.
- The release is found through GitHub's API; when the API refuses (it allows a few dozen
  requests an hour for each address) through the release pages. The version is read from
  the installer's name, `KiStudio-<version>-kicad<KiCad version>-x64-setup.exe`, or else
  from the release's tag or name: a release needs the installer under that name.
- KiCad's own update check (`KICAD_UPDATE_CHECK`) is switched off in the build: it
  announces stock KiCad releases.

## Ribbon

- Every page except Home is generated from the frame's menu bar; Home is a list of action
  names per program.
- A shell's own button can also go on a generated page: `RIBBON_CUSTOM_BUTTON::
  onPageWithAction` names an action, and the button goes on the page made from the menu
  that holds it, in a group of its own at the end (Check for Updates on the Help page).
- A shell can add pages of its own, arranged by hand out of KiCad actions, for a job
  whose commands KiCad keeps in several menus (`RIBBON_PAGE`, `SHELL_OPTIONS::pages`).
  The PCB editor has one, **Fabrication**, described below.
- **Plugins**: the buttons KiCad puts on its top toolbar for IPC API plugins (installed
  through the Plugin and Content Manager, with a `plugin.json`) have no menu item, so the
  generated pages could not show them. They are a "Plugins" group at the end of the page
  that holds KiCad's Refresh Plugins command (Tools, in the schematic and PCB editors),
  one button per action with the plugin's icon, name and description. KiCad's own list is
  used, so the group shows the plugins that are ready and have "Show button" ticked in
  Preferences > Plugins, in the order set there. A click runs the plugin as KiCad's
  toolbar button does; problems appear in the status bar. The ribbon looks about once a
  second whether that list changed (a plugin finished setting up its Python environment,
  was installed or removed, or had its button switched) and rebuilds itself when it did.
  The search box finds the plugins by name. Python action plugins (the older kind) stay
  in Tools > External Plugins.
- A button's label carries its shortcut, as in "Place Symbols (A)". The text is read from
  KiCad's hotkey settings each time the ribbon is built, and KiCad rebuilds its menus when
  the Hotkeys page of the preferences is accepted, so a changed shortcut shows at once.
  Tooltips read the shortcut when they are shown.
- A **search box** sits at the right of the tab row. Typing part of a command's name
  lists the commands of the editor that match, each with its shortcut and the place it is
  found ("View > Panels"). Choosing one (Enter or a click; Up and Down move, Escape
  closes) does not run it: the ribbon opens the page the command is on and frames its
  button, and the command runs when that button is clicked. For a command inside a
  drop-down list the button of the list is framed and a line of text names the entry to
  pick. The frame goes away when a ribbon button is clicked, when another page is opened,
  and by itself after a short while. The commands are the ribbon's own, so everything in
  KiCad's menus is found, in the current language and with the current shortcuts.
  A command that has buttons on several pages is listed once; it is shown on the page
  that is open if it has a button there, otherwise where KiCad's menus have it.
  Every match is listed, the best first; twelve rows are shown at a time and the list
  scrolls with the mouse wheel (over the list or over the search box), the arrow keys,
  Page Up and Page Down.
- Quick buttons sit at the right end of the tab row, after the search box:
  - **>_** opens a command shell in the project's folder, with `kicad-cli` and the other
    KiCad programs on its PATH and the library settings this KiCad runs with (what "KiCad
    Command Prompt" is on Windows). Under WSL it is a shell of the Linux system in
    Windows Terminal (or a console window); on a Linux desktop it is the desktop's
    terminal emulator (every frame);
  - **3D** switches between the board and its 3D view (every frame). In the PCB tab it
    switches in place (see "The board in 3D, in the PCB tab"); elsewhere it opens the
    3D View tab;
  - **3D View / 3D Edit**, next to it (PCB editor and 3D viewer), chooses what the 3D
    command does and shows the choice: "3D View" is the board in 3D in place, for
    looking; "3D Edit" is KiCad's 3D viewer as a tab of its own, with its ribbon and
    its settings. A click changes it, and takes a 3D view that is open along;
  - **Shortcuts** opens KiCad's Preferences on the Hotkeys page, where the keyboard
    shortcuts of every editor are listed, searched and changed (every frame). The
    ribbon shows the shortcuts KiCad has, so a change is on the buttons afterwards;
  - **units** shows the current unit (mm, mils, in) and switches between metric and
    imperial. The change is passed on to the other open editors, so the whole workspace
    uses one unit;
  - **grid** shows the current grid and opens KiCad's grid settings.

  Units and grid appear in the schematic and PCB editors. They run KiCad's own actions
  (`common.Control.toggleUnits`, `common.Control.editGrids`).

## Net Color: one colour for a net, in the schematic and on the board

KiCad keeps a colour per net in the project (`net_settings.net_colors` in the
`.kicad_pro` file). The PCB editor's Appearance panel sets and shows it (Nets); the
schematic editor does not look at it, and only knows the colour of a net class. Here the
two editors share it (`shell/kistudio_shell_sch.cpp`, `shell/kistudio_shell_pcb.cpp`):

- **Net Color**, on the schematic editor's Home page (Inspect group), asks for a colour
  for the net of what is selected: a wire, a label, a pin; several at once; a bus stands
  for the nets it carries. KiCad's colour dialog is used; its "Clear Color" button takes
  the colour away. With nothing of a net selected the button says so in the editor's
  message bar.
- In the schematic the wires, junctions, labels and bus entries of the net are drawn in
  that colour, in place of the net class colour (`KISTUDIO::NetColor`, called where
  those items work out their colour). A colour given to a single wire in its properties
  still comes first, as in KiCad.
- On the board the tracks, pads and ratsnest of the net take the colour. The PCB editor
  looks once a second for nets the schematic editor has changed (it leaves their names
  in `KISTUDIO_NET_COLORS_PENDING`) and puts their colours in the board's view, so an
  open PCB tab follows within a second, saved or not. KiCad draws net colours on the
  ratsnest only unless "Net & netclass coloring" (Appearance > Objects) is "All"; it is
  set to All when a colour arrives. A net that is given its colour before it is on the
  board gets it when it arrives (Update PCB from Schematic).
- The colour is written to the project file at once. KiCad's board save rewrites the
  net colours from the nets the board has; the colours of nets the board does not have
  are kept now (`pcbnew/pcbnew_config.cpp`), so saving the board before updating it
  from the schematic does not lose them.
- The other way: a colour set in the Appearance panel of the PCB editor goes to the
  project when the board is saved, as in KiCad, and the schematic shows it from then on.

## Fabrication page (PCB editor)

Everything that turns a finished board into files for the manufacturer is on one page of
the PCB editor's ribbon, between Tools and Preferences. KiCad has these commands under
File > Fabrication Outputs, File > Export, File > Plot, Inspect and Edit; they stay there
too. The groups are in the order the work is usually done:

| Group | Buttons |
|---|---|
| Check | Design Rules Checker, Fill All Zones, Board Statistics, Board Setup |
| Manufacturing Files | Gerbers, Drill Files, IPC-2581, ODB++, IPC-D-356 Netlist |
| Assembly | Component Placement, Bill of Materials, Footprint Report |
| Drawings | Plot, Print, Page Settings |
| 3D and Mechanical | STEP / GLB / STL, VRML, IDFv3 |
| Other Formats | GenCAD, Specctra DSN, Hyperlynx, Footprint Association |

Each button runs KiCad's own action and opens KiCad's own dialog; its enabled state and
shortcut are KiCad's. The page is a list of action names in
`shell/kistudio_shell_pcb.cpp`:

```cpp
RIBBON_PAGE fabrication;
fabrication.title = _( "Fabrication" );
fabrication.beforeLast = 2; // before Preferences and Help
fabrication.groups = {
    { _( "Manufacturing Files" ),
      { "pcbnew.EditorControl.generateGerbers", "pcbnew.EditorControl.generateDrillFiles" },
      { { "pcbnew.EditorControl.generateODBPPFile", _( "ODB++" ) } } }, // shorter button text
};
options.pages.push_back( fabrication );
```

A name that the running KiCad does not have is skipped, so the page survives a renamed or
removed action; an output format that KiCad adds is put on the page by adding its name.
Other editors get a page of their own in the same way.

## Property dialogs docked (schematic and PCB editor)

KiCad edits an item in a dialog of its own: "Symbol Properties", "Sheet Properties",
"Label Properties", "Footprint Properties", "Track & Via Properties" and so on
(double-click, or E). In the schematic editor and the PCB editor these open as a panel
of the editor and not as a pop-up window (`shell/kistudio_dialog_dock.cpp`):

- the panel appears in the right column, under the Inspector and above the other panels,
  with the dialog's title as its caption, and goes away when the dialog is closed;
- the column becomes as wide as the dialog needs (Symbol Properties needs about 1000
  pixels) and gets its former width back afterwards. The drawing stays where it is while
  the column changes (see "The drawing stays still while sizes change");
- the dialog is KiCad's own, unchanged, and is finished with OK, Cancel or Escape as
  before. KiCad waits for a dialog and takes no other input meanwhile; so that a docked
  dialog does not hold the user up, the shell finishes it when the user turns to
  something else:
  - a click elsewhere in the editor (the drawing, a tab, the ribbon, another panel)
    finishes the dialog, and a left click is then made again where it was, so that it
    selects the item or presses the button it was made on;
  - the close button of the window finishes the dialog and then closes as usual, with
    KiCad's question about unsaved changes. The toolkit drops that request while a
    dialog is modal (Sheet Properties is), so the shell looks at the program's events
    itself while a dialog is docked (`EMBED::KeepWatchingAround`);
  - finishing means OK when the user has clicked or typed anything in the dialog, so
    that nothing entered is lost, and Cancel when the dialog was only looked at. A
    dialog that refuses a value stays open and says why, as it does for its OK button.
    Escape or Cancel is the way to drop what was entered. Escape cancels wherever the
    keyboard is, in the dialog or elsewhere in the editor;
  - the dialog must never wait where it cannot be answered. It becomes the pop-up
    window it would have been without the dock, in the middle of the editor, when
    its panel goes out of sight or has less room than the dialog needs (the window
    was made smaller, the panel was hidden by a change of arrangement), and when two
    clicks elsewhere in the editor could not finish it;
  - a guard looks a few times a second at the windows themselves, whatever the dock
    believes (`EMBED::UnreachableDialogIn`): a docked dialog that is shown and waiting
    while a window it is in takes no input (the editor's frame, disabled by KiCad while
    it waits) and nothing else of the program is in front, for about a second, has the
    watch that keeps it reachable set up again; if it is still unreachable after that,
    it becomes a pop-up window. This is what was left of the freeze in which the PCB
    tab took no input at all while a dialog waited in the side panel. Each time is
    noted in `kistudio-dialog-guard.log` in the temporary folder;
- what the dialog opens in turn (the symbol chooser, the simulation model editor,
  messages) are pop-up windows in front of the workspace, and are answered first: a
  click elsewhere does nothing while one of them is open;
- which dialogs: those opened from the editor frame itself whose class is a properties
  dialog (`DIALOG_..._PROPERTIES`, `DIALOG_..._PROPS`), so the rule is the same in every
  language, and the few that are only called so ("Copper Zone Properties"), which are
  told by their title. Other dialogs (set-up, plot, checks) are pop-up windows as before;
- a dialog is a pop-up window, in the middle of the editor, when the editor is too
  small for it: when its smallest width would leave less than 320 pixels of drawing,
  or its smallest height less than 150 pixels of the column for the other panels.
  Footprint Properties and Pad Properties need about 740 pixels of height, which a
  1920 x 1080 screen does not have and a larger one does. The height is judged once
  the dialog has set itself up: a track's dialog is created with the settings of vias
  in it and hides them then. A second dialog opened while the dock holds one is a
  pop-up window too;
- it works the same in a detached editor window. `KISTUDIO_DOCK_DIALOGS=0` switches it
  off, and an editor's shell asks for it with `SHELL_OPTIONS::dockPropertyDialogs`.

How it is done: the dialog stays a toplevel window of the toolkit, and its native window
is made a child of the dock's, as the frames are children of the workspace window
(`EMBED::WatchDialogs`). That happens at the moment the native window is created, which is
before the desktop has seen it, so the dialog never appears as a window of its own. The
dock then does for the dialog what a window manager does for a pop-up: it gives it its
size (and keeps it, because KiCad restores a dialog's last position and size after
showing it), tells it where it is on the screen for its drop-down lists, and gives it the
keyboard, again whenever the keyboard comes back to the editor while the dialog is open.

KiCad remembers a dialog's size and position when it is closed; for a docked dialog that
is the dock's. A dialog that is later shown as a pop-up window starts from there.

## KiCad's other editors and tools as tabs

Everything on the project page opens in the workspace (`AttachTool`, `OpenTool` and
`hostPluginManager` in `shell/kistudio_workspace.cpp`):

| Tab | What it is in KiCad | How it gets into the workspace |
|---|---|---|
| Symbol Editor, Footprint Editor | frames of the schematic and PCB modules | a hook in the frame, like the editors |
| Gerber Viewer, Calculator, Drawing Sheet | separate programs, each also a module (`_gerbview.kiface` ...) | the project manager loads the module instead of starting the program |
| Image Converter | a separate program only | the shell's build makes the module KiCad already has a name for (`_bitmap2component.kiface`) from the same sources |
| Plugins | a modal dialog of the project manager | its window is placed in the workspace when it is created |

- The symbol and footprint editors get the full shell: ribbon with a Home page, the
  Projects pane with the libraries below it (two thirds of the column), the Inspector on
  the right with the selection filter (and the footprint editor's Appearance panel) under
  it, and their property dialogs docked.
- The Gerber viewer and the drawing sheet editor get the ribbon, a Home page and the
  Projects pane. Double-clicking a Gerber, drill or job file, or a `.kicad_wks` file, in
  the Projects pane or in the project manager's own tree shows it in the tab; Gerber
  files are added as layers to the viewer that is open.
- The calculator and the image converter lay themselves out with a sizer and have no
  panes: the ribbon (their menus) and the document tabs go to the top of the sizer.
- `sym-lib-table` and `.kicad_sym` files in the Projects pane open the symbol editor,
  `fp-lib-table`, `.pretty` folders and `.kicad_mod` files the footprint editor.
- The tools are closed with the project like KiCad's other frames. Started on their own
  (`gerbview`, `pl_editor`, `pcb_calculator` from a shell) they have a workspace window
  with their one tab; `bitmap2component` started on its own is stock KiCad.
- The plugin manager stays what it is, a modal dialog: KiCad takes no other input until
  it is closed. So its tab strip is its own, at the top of the dialog; choosing another
  tab closes the dialog (KiCad asks about pending changes) and then goes there, and the
  workspace window's close button closes the dialog first. It can be detached into a
  window of its own like the others.
- Where frames are not hosted (`KISTUDIO_EMBED=0`, other platforms) the project manager
  starts the separate programs as stock KiCad does.

## The selection in 3D

KiCad's 3D view shows a selected footprint by tinting its model and nothing else of the
selection. Here the copper of what is selected in the PCB editor (tracks, arcs, vias, pads,
zones, copper shapes; selecting a net selects them all) and of the highlighted nets
(`` ` ``, Highlight Net) is drawn over the 3D board (`shell/kistudio_selection3d.cpp`):

- in the colour of the board's copper (the 3D view's copper colour, 30 % of the way to
  white so that it stands out from the copper around it), on the outer layers just
  outside the board (over the
  solder mask and the silk screen), on the inner layers in the middle of their copper;
- solid where it can be seen, and at 30 % through what is in front of it, the parts and
  the board, so that a net is followed under the components and on the inner layers as
  in the PCB editor;
- the shapes are worked out again only when the selection, the highlighted nets or the
  board change; the PCB editor looks about seven times a second whether they did and has
  the 3D view (in the PCB tab or the 3D Viewer) drawn again;
- the OpenGL renderer only, through one hook in `render_3d_opengl.cpp`; the raytracer
  renders as before.

## The board in 3D, in the PCB tab

KiCad's 3D viewer is a window of its own. In the shell its command ("3D Viewer", Alt+3
unless the shortcut has been changed) switches the PCB tab between the 2D board and the
board in 3D, in the same place, the way Altium's 2 and 3 keys do:

- the shortcut, the "3D Viewer" buttons of the ribbon and the **3D** button at the top
  right of the PCB tab all do it; the same shortcut, with the keyboard in the 3D view,
  goes back to the 2D board;
- only the drawing changes. The ribbon, the document tabs, the Inspector, the Appearance
  panel and the layer tabs stay where they are, and they remain the 2D editor's: the 3D
  view is for looking (turn it with the mouse, zoom with the wheel, KiCad's 3D shortcuts);
- it is KiCad's own 3D viewer, so it shows what KiCad shows, and it follows the board: an
  edit made in 2D is in the picture the next time the 3D view is shown;
- the 3D view starts where the 2D view is: looking straight down at the same point of
  the board, at the same zoom, so the board does not move when the tab switches. Going
  back, the 2D view takes what the 3D view was moved and zoomed to, as long as the 3D
  view still looks straight down; a view that has been turned leaves the 2D view as it
  was (`VIEW3D_FOLLOWER` in `shell/kistudio_shell_pcb.cpp`). KiCad's camera shows the
  same part of the board's plane in its parallel and its perspective projection, so
  this holds in both; in perspective the 3D view cannot go as close as a 2D view can;
- the PCB editor always starts with the 2D board, also after a session that ended with
  the board in 3D;
- the 3D view as a document of its own is still there: Ctrl+Alt+4, or "3D View" in the
  Projects pane, makes it a tab with its ribbon and its Appearance panel (the 3D settings
  are there). It is one viewer: as a tab it is no longer in the PCB tab, and the shortcut
  in the PCB tab takes it back;
- it goes with the PCB tab when that is detached, and is closed with it.

The button next to **3D** chooses between this and KiCad's way, and is labelled with the
current choice:

- **3D View** (the default): the 3D command shows the board in 3D in place, as above;
- **3D Edit**: the 3D command opens KiCad's 3D viewer as a document of its own, a tab
  with its ribbon, its Appearance panel and all its commands, which can be detached like
  the other documents. Nothing of the in-place view is used.

Clicking the button changes the choice and moves a 3D view that is open: the in-place
view becomes the tab, and the tab (the button is in the 3D viewer too) goes into the PCB
tab. The choice is kept between sessions in `kistudio_view3d.txt` in KiCad's settings
folder (`place` or `tab`); `showBoardIn3d` and `toggleView3dMode` in
`shell/kistudio_workspace.cpp` are the two entry points.

How it is done (`shell/kistudio_workspace.cpp`): the PCB editor's frame gets a second
centre pane, `VIEW3D_PLACE`, hidden behind the board; switching shows one centre pane and
hides the other. The 3D viewer's frame is placed inside that pane exactly as frames are
placed inside the workspace window, with its own ribbon, tabs, side panels, menu bar and
status bar hidden (`setView3dChrome`), so that only its picture is left. KiCad runs its
shortcuts from the drawing, before the frame sees the key, so the shell asks the drawing
for that one key first (`onCanvasCharHook`, which looks the shortcut up in KiCad's action
each time); the ribbon's buttons for the action are given to the shell with
`RIBBON::SetActionOverride`. No hook in KiCad's sources was added for it.

## Design panel (PCB editor)

The PCB editor's left column has a **Design** panel under the Projects pane
(`pcb/kistudio_design_browser.cpp`): everything on the board that can be edited, in the
groups a designer thinks in, for choosing many items at once and editing them together.

- **Components**, grouped **By Sheet** (the schematic sheet each footprint comes from), as
  a **Bill of Materials** (one entry per value and footprint, with the quantity and the
  references in it) or **By Reference** prefix (R, C, U ...). DNP footprints and those not
  in the BOM are marked. The board keeps each footprint's sheet name once it has been
  updated from the schematic; before that, the sheets on the footprint's schematic path
  are named from the project's schematic files (their `(sheet ...)` blocks), and
  footprints that are on the board only are a group of their own;
- **Footprint Text**: the references and the values of the footprints, by sheet, for
  changing the size, thickness or visibility of all of them at once;
- **Nets**, by net class, with their pads and tracks; **Tracks** by layer and width;
  **Vias** by diameter and drill;
- **Zones** (copper zones and rule areas), **Text** by layer, **Graphics** by layer and
  kind, and **Other** items (dimensions, tables, images, barcodes, groups, tuning
  patterns ...).

Choosing entries selects those items on the board; Ctrl and Shift choose several, and a
group stands for everything in it. KiCad's own Inspector then edits all of them together
(the properties they share); it is opened, with KiCad's own command, when it is hidden.
A net stands for its tracks and vias, or for its pads while
it is not routed. A double-click zooms to the items. The context menu also selects the
references, values or pads of what is chosen, and opens KiCad's bulk-edit dialogs on it
(Properties, Edit Text & Graphic Properties, Edit Track & Via Properties, Change
Footprints, Update Footprints from Library). The filter box keeps the entries whose name
contains its text.

How it is done: the tree is a model of the board built again from KiCad's board shortly
after any change (the panel is a `BOARD_LISTENER`, and follows a new board when KiCad
replaces it), only while it is on screen, keeping what was open, chosen and scrolled to.
Entries hold the KIIDs of their items, never pointers, and are resolved through
`BOARD::ResolveItem` when chosen; the selection is made with KiCad's `selectionClear` and
`selectItems` actions, so the Inspector, the selection filter and undo behave as for a
selection made on the canvas. The **Design Panel** button of the Home page (View) shows and
hides the panel.


While items chosen in the panel are the editor's selection, the rest of the board is
dimmed so that they stand out: KiCad's net highlighting is switched on for a net that does
not exist, and KiCad dims whatever is neither selected nor highlighted. **Dim the rest**, a
slider at the top of the panel, sets how much (0 to 90 %; 0 switches it off). It is
KiCad's own highlight factor (`graphics.highlight_factor` of the PCB editor's settings),
so it sets the dimming of highlighted nets too (Net Inspector, Highlight Net). A selection
made otherwise ends the dimming; nets highlighted by KiCad are left alone.
## Layer tabs, Inspector and side panels

- The strip under the PCB canvas lists the board's enabled layers in KiCad's order. Click a
  tab to make the layer active, right-click to show or hide it, scroll the wheel to reach
  more layers. The strip holds no state of its own and follows changes made elsewhere.
  - A pair of arrows at each end of the tabs makes the previous or the next layer active,
    going round from the last layer to the first; the strip scrolls to the active tab.
  - The button next to the active layer's colour shows the opacity of the *other* layers
    and steps it down with each click: 100, 75, 50, 25, 0 %, then 100 again (right-click
    steps back up). These are KiCad's display modes for inactive layers (normal, dimmed,
    hidden), and the amount of dimming is KiCad's "high-contrast dimming factor"
    preference, so the Appearance panel and the preferences stay in step.
  - `LS` shows the active layer only (the same as 0 %).
  - **Stackup** opens Board Setup on Physical Stackup, KiCad's layer stack manager.
  - Shortcuts (KiCad actions of their own, so they are in Preferences > Hotkeys and can
    be changed there): `[` and `]` previous and next layer of the strip, `Alt+[` and
    `Alt+]` other layers more transparent and more opaque. KiCad's own `+` and `-` (copper
    layers) and `H` (normal, dimmed, hidden) are named in the tooltips too.
  - The strip has a dock row of its own, next to the drawing. KiCad's Net Inspector and
    Search panels (View > Panels) dock at the bottom as well, in the row below it;
    panels that share a row share its height, which would make the tabs as high as
    those panels. A saved arrangement that has a panel in the tabs' row is put right
    when the editor opens.
- KiCad's Properties panel is presented as the Inspector ("PCB Inspector", "SCH Inspector")
  at the top of the right side. The schematic editor's Net Navigator and Selection Filter
  follow below it. Tool bars are not moved. A panel is moved only while it is still docked
  on the left, so floating it or docking it elsewhere is kept; putting one back on the left
  is not remembered yet.
- The Schematic Hierarchy shares the left side with the Projects pane: the sheets of the
  schematic under the files of the project. KiCad restores the arrangement the user last
  had, so this is put in place once when the arrangement changes (`LAYOUT_VERSION`,
  recorded in `kistudio_layout.txt` in the settings folder); after that the panel stays
  where the user puts it. The Projects pane itself is always the first panel of its
  column, in every editor: whatever else is docked there follows below it.
- The borders between panels are wide enough to find and carry a small grip; the pointer
  turns into the resize arrow for the direction the border moves.
- Panels follow their border while it is dragged, in every editor (`wxAUI_MGR_LIVE_RESIZE`;
  KiCad itself does this for the PCB editor only and elsewhere moves a line and resizes
  on release).

### The drawing stays still while sizes change

KiCad answers every change of a canvas' size at once: the frame buffers are allocated
again, the whole view is drawn again, and the view keeps its centre, so the drawing moves
by half of the change. With panels that follow the mouse this happened at every step; the
drawing swam and arrived late, and the panel being dragged waited for it (about 9 steps a
second with the demo board, measured on a 1920 x 1080 test display).

`shell/kistudio_canvas.cpp` looks after the canvases instead:

- While the size keeps changing (a mouse button is down, or the last change was less than
  `BURST_MS` ago) the drawing is left alone. In the schematic and PCB editors the drawing
  is a window of its own inside the canvas: it keeps its size and is moved against the
  canvas so that it stays where it is on the screen. Panels slide over it; the display
  is asked to keep what they cover (X11 backing store), so it is there again when they
  slide back. Beside the drawing the canvas shows the drawing's background colour.
- When the size has not changed for `SETTLE_MS` the canvas is resized once, and the view
  is moved so that everything is where it was on the screen. A single change of size
  (maximising, showing a panel, switching documents) is applied at once in the same way.
- The 3D view is drawn by its canvas directly, so its picture stays as it is until the
  size has settled and is then drawn again; the model is centred again at that moment.

The panels themselves now move at nearly every step of the mouse (about 24 a second in the
same measurement). A consequence to know: making the window or a canvas smaller crops the
drawing at the right and bottom where KiCad used to keep its centre; Zoom to Fit (Home)
centres it again.

This relies on X11 behaviour and is switched on where the frames are hosted (GTK on X11).

### Resizing the workspace window

- Only the document in front follows each step of the resizing; the frames behind it are
  fitted once the resizing has paused (`RESIZE_SETTLE_MS`), and a document brought to the
  front is fitted before it is shown. Laying out every open editor at every step made
  the resizing stutter.
- The display server uncovers new area a moment before the frame inside has grown into
  it. The workspace window's own background is the palette's surface colour, so that area
  is never a flash of the toolkit's default colour.

## 3D view: zoom about the pointer

KiCad's 3D view zooms about the middle of the canvas. With the shell the mouse wheel zooms
about the pointer, as in the schematic and PCB editors (`shell/kistudio_view3d.cpp`):

- the zoom itself is KiCad's (its limits, the wheel's direction and modifier keys); the
  view is then panned so that the point of the board that was under the pointer is under
  it again. The point is where the line of sight meets the plane of the board; over
  empty space far from the board it is taken at the depth the view is centred on;
- it works in perspective and orthographic projection and in tilted views;
- it follows KiCad's "Center and warp cursor on zoom" preference, like the editors: with
  that switched on, the 3D view zooms about its middle as before;
- the zoom commands of the ribbon and the keyboard still zoom about the middle.

## Mouse wheel over controls

Drop-down lists, spin fields and sliders change their value when the wheel is turned over
them, so scrolling a panel or a dialog changes whatever setting comes under the pointer.
The shell does not give the wheel to such a control (`shell/kistudio_input.cpp`); it goes
to the nearest window around it that scrolls. An open drop-down list still scrolls, and
clicks and the keyboard work as before. This holds for the whole program, dialogs
included. `KISTUDIO_WHEEL_GUARD=0` leaves the wheel as KiCad has it.

## Theme

Everything the shell draws takes its colours from one palette (`kistudio_theme.cpp`): a
flat design with rounded tabs, buttons and pane captions and one accent colour, in a light
variant and a dark, blue-tinted one. On GTK a style sheet built from the same palette
recolours the toolkit's own widgets (lists, inputs, menus, scroll bars) and rounds them.

The variant follows the desktop. Inside the program that means the darkness of KiCad's own
widgets; the `scripts/kistudio` launcher makes those follow the desktop setting too, which
it reads from the freedesktop colour scheme, or from the Windows app theme under WSL.
`KISTUDIO_THEME=light|dark` overrides the detection. The choice is made when the program
starts; a change of the desktop setting applies to the next start.

### Glass

- Hover, pressed and selected states are translucent veils of the accent colour over
  whatever is beneath them (`KISTUDIO::Veil`), not opaque fills.
- Menus, drop-down lists and tooltips are really see-through: their windows get an alpha
  channel and a translucent, rounded background. This needs a compositing desktop (WSLg,
  any current Linux desktop); without one they are drawn opaque. KiCad's canvases are
  OpenGL windows, so the panels and the ribbon themselves stay opaque, and there is no
  blur behind a pop-up (X11 offers none).

## Preferences the shell starts with

Where the shell's starting point differs from KiCad's, the preference is set once per user
and can be changed back in KiCad's preferences; `kistudio_defaults.txt` in the settings
folder records what has been applied.

- KiCad's API server is on (Preferences > Plugins > Enable KiCad API) when the installer
  was asked for it; it leaves `share\kicad\resources\kistudio\api-on-first-start.txt`.
- The Python that IPC plugins run with is KiStudio's when the saved one no longer exists
  (checked at every start, Windows).
- The mouse wheel zooms about the pointer ("Center and warp cursor on zoom" off). KiCad's
  default centres the view on the pointer and moves the pointer to the centre of the
  canvas; where a program cannot move the pointer (Wayland, WSLg) every further step then
  zooms about the first position until the mouse is moved.

## The name: KiStudio to its user, KiCad to everything else

KiStudio is KiCad with another interface, and it is installed and shown under its own
name (`shell/kistudio_brand.h`):

- the command and the desktop's menu entry are `kistudio` / "KiStudio", with the shell's
  own icon; KiCad's own menu entries are not put on the desktop;
- the workspace window is titled "<document> — <editor> — KiStudio" and carries the
  shell's icon; the project manager's page shows as "<project> — Project — KiStudio";
- the About box is "About KiStudio ..." and gives the shell's version together with the
  version of KiCad it is built on, and under it whom to write to about KiStudio
  (`KISTUDIO_CONTACT`, mdshourobh@gmail.com, a mail link) and where its sources are
  (`KISTUDIO_PROJECT_URL`, https://github.com/mdshourobh/Kistudio_C). Its Donate button reads
  "Donate to KiCad", and so does KiCad's Donate on the ribbon's Help page: both open
  KiCad's donation page, as in KiCad; KiStudio takes no donations. KiCad's description, contributors and licence in that box are KiCad's,
  unchanged, and KiStudio's maker is not added to them;
- the first-run set-up welcomes to KiStudio, and says that the settings and libraries it
  sets up are KiCad's.

Nothing that a program relies on is renamed:

- the executables are `kicad`, `kicad-cli`, `eeschema`, `pcbnew`, `gerbview` ... and the
  Python module is `pcbnew`; a package can put them on the PATH (`--kicad-commands`);
- `kicad-cli version` and the scripting interfaces report KiCad's version (10.0.8); the
  full version string, as in "Copy Version Info", is `10.0.8-kistudio-<version>` (the version in `kistudio/VERSION.txt`), so that a
  report says which build it comes from;
- files, the settings folder (`~/.config/kicad/10.0`), libraries, the IPC API and the
  windows of the editors themselves (class `KiCad`, titles "... — PCB Editor") are
  KiCad's. `KISTUDIO_UI=0` starts the same programs with KiCad's own interface.

Menus and dialogs of the editors still say "KiCad" where they mean the project (its
documentation, bug tracker, donations, libraries).

## Packaging

A package installs to `/opt/kistudio`, the prefix the build is configured for
(`CMAKE_INSTALL_PREFIX`, `KICAD_DATA=/opt/kistudio/share/kicad`); KiCad's symbol,
footprint, template and 3D libraries are used where the KiCad library packages put them
(`KICAD_LIBRARY_DATA=/usr/share/kicad`), and the programs find their own libraries
through `CMAKE_INSTALL_RPATH=/opt/kistudio/lib`, without any environment. The shell's
install rules add `bin/kistudio` (the launcher), the workspace icon under
`share/kicad/resources/kistudio`, and the menu entry and icons for a package to place
under `share/kistudio`. A release is built as from a release archive (no repository), so
that the version is KiCad's release version, with `KICAD_VERSION_EXTRA=kistudio-<version>`.

### Windows

`packaging/windows/build-windows.ps1` builds KiStudio from source on Windows and makes its
installer; it gets what is missing (Visual Studio's C++ tools, Git, SWIG, Inno Setup,
vcpkg and through it KiCad's dependencies, KiCad's sources and libraries). The parts:

- the build is KiCad's own Windows build (MSVC, vcpkg with KiCad's manifest), with the
  `x64-windows-release` triplet, which builds the dependencies once and not also for
  debugging;
- `assemble-runtime.ps1` completes the installed tree with what KiCad's install step
  leaves to its packagers: the dependencies' DLLs next to the programs, Python with its
  library and wxPython in `bin\` (KiCad's layout), ngspice's code models, fontconfig's
  configuration;
- `shim.c` is built into `cmd\kicad.exe`, `cmd\kicad-cli.exe` and so on: small programs
  (5 KB, no run-time library) that start the program of the same name in `bin\`, wait
  for it and return its exit code. `cmd\` is what the installer puts on the PATH, so
  that KiCad's commands are found without `bin\`, which also holds `python.exe` and the
  dependencies' DLLs, being on it;
- `assemble-runtime.ps1` also completes Python as KiCad's own package has it: the two
  programs `python -m venv` copies (`venvlauncher.exe`, `venvwlauncher.exe`; without them
  plugins of the new kind cannot make their environment), and with pip the packages
  KiCad's Python has (pip, wheel, requests, Pillow, six, packaging) plus `kicad-python`,
  the client of KiCad's API. pip's own `pip.exe` has the build's Python written into it,
  so `bin\Scripts` gets `pip.bat`/`pip3.bat` that start the Python next to them. It adds
  `kistudio-cmd.bat` (KiCad's `kicad-cmd.bat`: a command prompt with kicad-cli, python
  and pip of the installation) and the toolkit's translations;
- the build has KiCad's translations (`KICAD_BUILD_I18N`, with vcpkg's gettext) and demo
  projects (`KICAD_INSTALL_DEMOS`);
- `kistudio.iss` is the installer (Inno Setup): for one user without administrator
  rights or for all users. Its first page lists what is installed, with the versions of
  the build (`install-contents.txt`, written by `build-windows.ps1`), and the Ready page
  everything setup will do. Components: the program; KiCad's libraries; KiCad's 3D
  models, **downloaded during setup** (the archive of the `kicad-packages3D` repository at
  the release tag, 690 MB, unpacked by setup into `share\kicad\3dmodels`; 3.4 GB is too
  much to pack); the demo projects; the translations. Tasks: the PATH; the file types
  (`.kicad_pro`, `.kicad_sch`, `.kicad_pcb` open the workspace with their project; "Open
  with" lists them as "KiStudio", through `FriendlyAppName`, apart from an installed
  KiCad's programs); `KICAD_PYTHON`, `KICAD_CLI_PATH` and `KICAD_APP_PATH` for AI agents
  and MCP servers; KiCad's API server; a link (a junction, nothing is copied) to the 3D
  models of an installed KiCad of the same series instead of the download; Start menu
  entries for the Command Prompt and KiCad's other programs. With KiCad installed, the
  link is the default and the variables are not set, so that agents keep finding that
  KiCad. Setup also makes the user's folders under `Documents\KiCad\<series>`, as KiCad
  does when it starts. The uninstaller removes the link itself and never what it leads
  to, the variables only when they name this installation, and never the user's folders.
- **Signing.** With a certificate, `build-windows.ps1` signs every program and library
  (`*.exe`, `*.dll`, `*.pyd`) and the installer with its uninstaller: `-SignPfx <file>
  -SignPassword <password>` (or the environment variables `KISTUDIO_SIGN_PFX` and
  `KISTUDIO_SIGN_PASSWORD`; signtool of the Windows SDK, SHA-256, timestamped at
  `-TimestampUrl`), or `-SignCommand "<command with $f>"` (`KISTUDIO_SIGN_COMMAND`) for a
  certificate that is not a file: Azure Trusted Signing, a hardware token, SignPath. The
  installer is signed through Inno Setup's sign tool (`<Work>\sign.cmd`, which has the
  command). Without a certificate nothing is signed and Windows SmartScreen says "unknown
  publisher" on a PC that has not seen the installer; a self-signed certificate does not
  change that, only one from a certificate authority does (an OV code-signing certificate,
  about 200–400 USD a year, builds reputation over some weeks; an EV one or Azure Trusted
  Signing, about 10 USD a month, is trusted at once; SignPath signs open source projects
  for free).

  MCP servers find KiStudio as follows: mixelpixx's KiCAD-MCP-Server through
  `KICAD_PYTHON` (and the uninstall entry, whose name contains "KiCad"); lamaalrajih's
  kicad-mcp through `KICAD_CLI_PATH` or `kicad-cli` on the PATH; tools that use KiCad's
  API (kicad-python) through the API server, which has to be on.

Windows starts `bin\kicad.exe`; the `kistudio` launcher script is for Linux sessions.
The light or dark look follows Windows through KiCad's own handling of it. Settings are
KiCad's (`%APPDATA%\kicad\<series>`), shared with an installed KiCad of the same series.

### Debian package

`packaging/deb/build-deb.sh [--prefix /opt/kistudio] [--output DIR]` makes
`kistudio_<version>+kicad<KiCad version>-1~<distribution><release>_<architecture>.deb`
from an installed tree, without root rights (needs `dpkg-dev`):

- the tree goes into the package as it is, under the same prefix, with `/usr/bin/kistudio`,
  the menu entry and the icons added. Nothing is put where the `kicad` package has
  files, so the two can be installed side by side;
- `Depends` is what `dpkg-shlibdeps` finds in the programs, plus what they load at run
  time without being linked against it (OpenGL drivers, ngspice, Python and wxPython,
  the icon theme, a font). It is right for the release the script runs on, which is
  why the release is in the version;
- `Provides: kicad (= <KiCad version>)`: the library packages recommend `kicad`, and
  without this apt would install Ubuntu's KiCad along with them. `Recommends` has
  `kicad-symbols`, `kicad-footprints` and `kicad-templates`; `Suggests` the 3D models;
- `preinst` removes a KiStudio that the `.tar.xz` installer put in the same place;
  `postinst` makes Python's caches and, when no other KiCad is on the PATH, links
  KiCad's command names into `/usr/local/bin` and adds a `.pth` file for
  `import pcbnew` (`KISTUDIO_KICAD_COMMANDS=yes|no` decides it instead); `postrm`
  takes those away again, and only those;
- `KISTUDIO_MAINTAINER="Name <address>"` sets the Maintainer field.

lintian's remaining complaints are the consequences of living in `/opt` (the prefix, the
library path in the programs) and of not stripping the programs, which are the files
that were tested. `/opt` itself belongs to no package: when KiStudio was the only thing
in it, purging the package removes the empty directory too.

## How it stays close to upstream

- Every ribbon page except Home is generated at run time from the frame's menus, so
  commands added by KiCad appear without changes here.
- The Home pages and the Fabrication page are lists of action names; names that no
  longer exist are skipped.
- Clicks are replayed through the original menu or dispatched like a toolbar button, and
  enabled/checked states come from KiCad's own UI conditions.
- Documents are opened and closed by KiCad's own actions and frames.

Changes to upstream files are limited to twenty-one hooks, each one `#include` and one
call inside `#ifdef KISTUDIO_UI` (186 added lines in all):

1. `CMakeLists.txt`: the `KISTUDIO_UI` option and `add_subdirectory( kistudio )`.
2. `pcbnew/pcb_edit_frame.cpp`: one include and one call to `KISTUDIO::AttachPcbEditor`.
3. `eeschema/sch_edit_frame.cpp`: one include and one call to `KISTUDIO::AttachSchematicEditor`.
4. `kicad/kicad_manager_frame.cpp`: one include and one call to `KISTUDIO::AttachProjectManager`.
5. `3d-viewer/3d_viewer/eda_3d_viewer_frame.cpp`: one include and one call to `KISTUDIO::Attach3DViewer`.
6. `common/dialog_about/dialog_about.cpp`: one include and one call to `KISTUDIO::BrandAbout`.
7. `common/startwizard/startwizard.cpp`: one include and one call to `KISTUDIO::BrandWelcome`.
8. `eeschema/symbol_editor/symbol_edit_frame.cpp`, `pcbnew/footprint_edit_frame.cpp`,
   `gerbview/gerbview_frame.cpp`, `pagelayout_editor/pl_editor_frame.cpp`,
   `pcb_calculator/pcb_calculator_frame.cpp` and `bitmap2component/bitmap2cmp_frame.cpp`
   (hooks 8 to 13): one include and one call to `KISTUDIO::AttachTool` each.
14. `kicad/tools/kicad_manager_control.cpp`: one include and one call to
    `KISTUDIO::OpenTool`, where the project manager starts a tool as a separate program.
15. `kicad/kicad.cpp`: one include and one call to `KISTUDIO::ProjectOfArgument`, where
    the project manager reads its command line: a schematic or a board given there
    stands for its project (KiCad accepts a project file only), so that a double-click
    on either one, or a program that starts `kicad` with one, opens the workspace with
    that project. Started with a schematic, the workspace shows the schematic. When the
    file has no project the call returns false and the `else` it ends in skips KiCad's
    "not a project file" error: the workspace opens the file itself once it is up.
16. `eeschema/sch_line.cpp`, `eeschema/sch_junction.cpp`, `eeschema/sch_label.cpp` and
    `eeschema/sch_bus_entry.cpp` (hooks 16 to 19): one include and one call to
    `KISTUDIO::NetColor` each, where the item takes the colour of its net class: the
    colour its net was given with Net Color comes first.
20. `pcbnew/pcbnew_config.cpp`: where saving the board rewrites the project's net
    colours from the nets of the board, the colours of nets the board does not have
    are kept (a net coloured in the schematic before the board was updated). This one
    is a few lines in place, not a call.
21. `3d-viewer/3d_rendering/opengl/render_3d_opengl.cpp`: one include and one call to
    `KISTUDIO::DrawSelection3D`, after the models, before the grid.

Configure with `-DKISTUDIO_UI=OFF` for a stock build.

Besides the hooks, a few fixes to KiCad's own code make starting and opening projects
faster; they are not tied to `KISTUDIO_UI` and are kept in the patch as plain changes:

- `common/api/api_plugin_manager.cpp`: the IPC plugin search stays within three folder
  levels and, in the PCM 3rd-party folder, within `plugins` (it walked every installed
  library file before). A reload is skipped when the same `plugin.json` files, with the
  same dates and sizes, were loaded less than 30 seconds earlier.
- `common/libraries/library_manager.cpp`: the PCM library search does not enter library
  folders, nor top-level folders other than `symbols`, `footprints` and `design_blocks`.
- `pcbnew/pcb_edit_frame.cpp`, `eeschema/sch_edit_frame.cpp`: "plugin availability
  changed" rebuilds the toolbars once, 400 ms after the last such event, not on each one.
- `common/widgets/kistatusbar.cpp`: field widths are applied to the native status bar only
  when they change.

## Run-time switches (environment variables)

| Variable | Effect |
|---|---|
| `KISTUDIO_UI=0` | Stock KiCad interface from the same binaries |
| `KISTUDIO_THEME=light` / `dark` | Force the light or dark palette |
| `KISTUDIO_EMBED=0` | Stacked frames instead of one workspace window |
| `KISTUDIO_MENUBAR=1` | Keep the stock menu bar visible above the ribbon |
| `KISTUDIO_AUTO_OPEN=0` | Do not open the board automatically when a project is loaded |
| `KISTUDIO_WHEEL_GUARD=0` | Let the mouse wheel change drop-down lists, spin fields and sliders again |
| `KISTUDIO_DOCK_DIALOGS=0` | Property dialogs of the schematic and PCB editor as pop-up windows again |
| `KISTUDIO_CONFIRM_CLOSE=0` | Close tabs and the workspace without asking first |
| `KISTUDIO_REFRESH_DISPLAY=0` | (WSL) the launcher never restarts the display server unasked |
| `KISTUDIO_DEBUG=1` | Print ribbon and workspace diagnostics on stderr |

`KISTUDIO_SPLIT`, `KISTUDIO_PENDING_SHEET` and `KISTUDIO_NET_COLORS_PENDING` are set by the
program for itself while it runs (the editors are separate libraries of one process and
pass these notes to each other); they are not switches.

## WSLg: pointer shape stops changing

The shell sets the resize pointer on panel borders, but WSLg sometimes stops passing
pointer shapes to Windows after the PC has slept or been locked: every Linux program then
keeps the plain arrow (the X server still has the right pointer; Windows is not told).
Only a restart of WSLg's display server brings them back, and that closes every Linux
window. The launcher (`scripts/kistudio`) therefore does it when it costs nothing:

- on every start under WSL, if no other Linux program has a window open (no X client, and
  no process using the Wayland library on this display) and the display server has been
  running for more than ten minutes, it is restarted first. That takes a few seconds. So
  when the pointer shapes are gone, closing KiStudio and starting it again brings them
  back;
- `kistudio --refresh-display` does it regardless, for when other Linux windows are open
  (they are closed, so save first);
- `KISTUDIO_REFRESH_DISPLAY=0` switches the automatic restart off.

## Status

Works on Linux (tested on X11 with openbox and on WSLg) and on Windows 11 with the project
manager, schematic editor, PCB editor, 3D viewer and the tools of the project page. The
Windows port is new and has had little use. Not yet done: docked property dialogs on
Windows; a Messages pane; saved layout for the new panes; following a change of the
desktop's light/dark setting while running; translations of the new strings.
