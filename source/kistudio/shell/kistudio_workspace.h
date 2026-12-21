/*
 * KiStudio shell for KiCad: ribbon UI and docked 3D view.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef KISTUDIO_WORKSPACE_H
#define KISTUDIO_WORKSPACE_H

#include <functional>
#include <vector>

#include <wx/string.h>

#include "shell/kistudio_ribbon.h"

class EDA_BASE_FRAME;
class wxFileName;
class TOOL_EVENT;
class wxAuiManager;

namespace KISTUDIO
{

/// What the shell presents as tabs of one workspace: the documents of a project, and
/// KiCad's other editors and tools.
enum class DOCUMENT
{
    PROJECT,
    SCHEMATIC,
    PCB,
    VIEW3D,
    SYMBOL_EDITOR,
    FOOTPRINT_EDITOR,
    GERBER_VIEWER,
    IMAGE_CONVERTER,
    CALCULATOR,
    DRAWING_SHEET,
    PLUGINS
};


struct SHELL_OPTIONS
{
    DOCUMENT                          document = DOCUMENT::PCB;
    std::vector<RIBBON_HOME_GROUP>    homeGroups;

    /// Further pages arranged by hand, placed among the pages made from the menu bar.
    std::vector<RIBBON_PAGE>          pages;
    std::vector<RIBBON_CUSTOM_BUTTON> customButtons;

    /// Add the shell's own Projects pane (the project manager already has a project tree).
    bool                              projectBrowser = true;

    /// Hide the editor's main toolbar, whose commands the ribbon carries.
    bool                              hideMainToolbar = true;

    /// When not empty, KiCad's Properties panel is presented as the Inspector: it gets this
    /// caption and, if it is still docked on the left, moves to the top of the right side.
    wxString                          inspectorCaption;

    /// Names of the editor's other side panels (AUI pane names).  Those still docked on
    /// the left move to the right side, below the Inspector, in this order.
    std::vector<wxString>             rightPanels;

    /// Names of side panels that share the left side with the Projects pane, below it, in
    /// this order.
    std::vector<wxString>             leftPanels;

    /// How much of the left column's height each of those panels gets, the Projects pane
    /// having 1.
    int                               leftPanelShare = 1;

    /// Show the editor's property dialogs docked in the right column, under the
    /// Inspector, instead of as pop-up windows (kistudio_dialog_dock.h).
    bool                              dockPropertyDialogs = false;
};


/// False when the environment variable KISTUDIO_UI=0 asks for the stock interface.
bool ShellEnabled();

/**
 * For a schematic or a board given to the project manager on its command line: the
 * project it belongs to, so that opening either one opens the workspace with its project
 * (KiCad itself accepts a project file only).  That is the project of the same name next
 * to the file, or, for a sheet with a name of its own, the one project in its folder.
 * Other files, and files without a project, are left as they are.
 *
 * Returns false for a schematic or a board whose project is not found: it is not to be
 * loaded as a project.  The workspace opens it once it is up, as Open File does, which
 * offers to make a project for it or to open it in a window of its own.
 */
bool ProjectOfArgument( wxFileName& aFile );

/**
 * Add the shell to a frame whose own AUI layout is finished: the ribbon, the Projects pane,
 * and the frame's place in the workspace.
 *
 * Where frames can be hosted (see kistudio_embed.h) the frame becomes a tab of the single
 * workspace window, which is created with the first frame.  Elsewhere the frame gets its
 * own strip of document tabs and the frames are kept stacked on top of each other.
 *
 * Returns the ribbon, or nullptr when the shell is disabled.
 */
RIBBON* AttachShell( EDA_BASE_FRAME* aFrame, wxAuiManager& aAuiManager,
                     const SHELL_OPTIONS& aOptions );

/// Shell for the schematic editor frame.  Defined in kistudio_shell_sch.cpp, which is part
/// of the schematic editor only.
void AttachSchematicEditor( EDA_BASE_FRAME* aFrame, wxAuiManager& aAuiManager );

/// Environment variable in which the Projects pane leaves the full path of a schematic file
/// whose sheet the schematic editor is to show.  The process environment is the one place
/// all of the program's shared libraries can read and write.
inline const wxChar* const PENDING_SHEET_VARIABLE = wxS( "KISTUDIO_PENDING_SHEET" );

/// Environment variable in which the schematic editor leaves the names of the nets whose
/// colour it has changed (Net Color), one per line, for the PCB editor to show them too.
inline const wxChar* const NET_COLORS_PENDING_VARIABLE = wxS( "KISTUDIO_NET_COLORS_PENDING" );

/// Shell for the KiCad project manager frame.
void AttachProjectManager( EDA_BASE_FRAME* aFrame, wxAuiManager& aAuiManager );

/// Shell for the 3D viewer frame of the PCB editor; other 3D viewer frames are left alone.
void Attach3DViewer( EDA_BASE_FRAME* aFrame, wxAuiManager& aAuiManager );

/// Have a function called when the PCB tab has switched to the board in 3D (true), and
/// when it is about to switch back to the 2D board (false).  The PCB editor's part of
/// the shell uses it to make the one view show what the other showed.
void SetView3dPlaceObserver( std::function<void( bool aShown3d )> aObserver );

/// Shell for one of KiCad's other editors and tools: the symbol editor, the footprint
/// editor, the Gerber viewer, the image converter, the calculator, the drawing sheet
/// editor.  aAuiManager is the frame's own; a frame that does not use it (the calculator
/// and the image converter lay themselves out with a sizer) gets the ribbon and the
/// document tabs at the top of its sizer.
void AttachTool( EDA_BASE_FRAME* aFrame, wxAuiManager& aAuiManager, DOCUMENT aDocument );

/**
 * Called by the project manager where it is about to start one of KiCad's separate
 * programs (Gerber viewer, image converter, calculator, drawing sheet editor).  Where
 * frames are hosted, the tool is opened inside this program instead, as a tab of the
 * workspace: each of those programs is also a module KiCad can load.
 *
 * Returns false when the request is not for such a tool, or the tool cannot be opened
 * here; KiCad then starts the program as it always has.
 */
bool OpenTool( EDA_BASE_FRAME* aManager, const TOOL_EVENT& aRequest );

} // namespace KISTUDIO

#endif // KISTUDIO_WORKSPACE_H
