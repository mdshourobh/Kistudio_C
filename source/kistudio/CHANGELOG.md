# KiStudio changes

The version is written once, in `kistudio/VERSION.txt`; the programs, the Linux launcher,
the packages and the installers take it from there. Every delivered change raises it:
the last number for fixes (0.2.1, 0.2.2 ...), the middle one for new features (0.3.0).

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
