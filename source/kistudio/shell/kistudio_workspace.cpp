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

#include "shell/kistudio_workspace.h"

#include "shell/kistudio_brand.h"
#include "shell/kistudio_canvas.h"
#include "shell/kistudio_dialog_dock.h"
#include "shell/kistudio_embed.h"
#include "shell/kistudio_input.h"
#include "shell/kistudio_theme.h"
#include "shell/kistudio_update.h"

#include <kistudio_version.h>
#include "shell/kistudio_view3d.h"

#include <config.h>
#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <typeinfo>
#include <vector>

#include <bitmaps.h>
#include <class_draw_panel_gal.h>
#include <confirm.h>
#include <eda_base_frame.h>
#include <eda_draw_frame.h>
#include <eda_units.h>
#include <frame_type.h>
#include <gal/graphics_abstraction_layer.h>
#include <gestfich.h>
#include <kiway.h>
#include <kiway_player.h>
#include <paths.h>
#include <pgm_base.h>
#include <project.h>
#include <settings/common_settings.h>
#include <tool/action_manager.h>
#include <tool/tool_action.h>
#include <tool/tool_event.h>
#include <tool/tool_manager.h>
#include <view/view_controls.h>
#include <widgets/wx_aui_utils.h>

#ifdef KICAD_IPC_API
#include <api/api_plugin_manager.h>
#include <api/api_server.h>
#endif

#include <wx/app.h>
#include <wx/artprov.h>
#include <wx/aui/framemanager.h>
#include <wx/clipbrd.h>
#include <wx/dcbuffer.h>
#include <wx/dialog.h>
#include <wx/dir.h>
#include <wx/display.h>
#include <wx/evtloop.h>
#include <wx/ffile.h>
#include <wx/filedlg.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/filesys.h>
#include <wx/iconbndl.h>
#include <wx/frame.h>
#include <wx/image.h>
#include <wx/imaglist.h>
#include <wx/longlong.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/statusbr.h>
#include <wx/stdpaths.h>
#include <wx/timer.h>
#include <wx/tokenzr.h>
#include <wx/toplevel.h>
#include <wx/treectrl.h>
#include <wx/utils.h>
#include <wx/weakref.h>

using namespace KISTUDIO;

namespace
{
// Requests sent to another frame as plain menu events.  The numbers are fixed because the
// sender and the receiver are compiled into different shared libraries.
const int ID_OPEN_SCHEMATIC = wxID_HIGHEST + 27501;
const int ID_OPEN_PCB = wxID_HIGHEST + 27502;
const int ID_OPEN_VIEW3D = wxID_HIGHEST + 27503;
const int ID_OPEN_SYMBOL_EDITOR = wxID_HIGHEST + 27504;
const int ID_OPEN_FOOTPRINT_EDITOR = wxID_HIGHEST + 27505;
const int ID_OPEN_GERBER_VIEWER = wxID_HIGHEST + 27506;
const int ID_OPEN_IMAGE_CONVERTER = wxID_HIGHEST + 27507;
const int ID_OPEN_CALCULATOR = wxID_HIGHEST + 27508;
const int ID_OPEN_DRAWING_SHEET = wxID_HIGHEST + 27509;
const int ID_OPEN_PLUGINS = wxID_HIGHEST + 27510;
const int ID_OPEN_FIRST = ID_OPEN_SCHEMATIC;
const int ID_OPEN_LAST = ID_OPEN_PLUGINS;

// Requests to show lengths in a given unit, so that the units button acts on every editor.
const int ID_UNITS_MM = wxID_HIGHEST + 27511;
const int ID_UNITS_MILS = wxID_HIGHEST + 27512;
const int ID_UNITS_INCH = wxID_HIGHEST + 27513;
const int ID_UNITS_FIRST = ID_UNITS_MM;
const int ID_UNITS_LAST = ID_UNITS_INCH;

const int POLL_INTERVAL_MS = 1000;
const int HOST_POLL_INTERVAL_MS = 250;
const int RESIZE_SETTLE_MS = 180;
const int GEOMETRY_SYNC_DELAY_MS = 150;
const int BROWSER_REFRESH_MS = 2500;
const int MAX_SYNC_RETRIES = 6;

// A frame that has just been opened or brought to the front receives move and size
// events that are not the user's doing; they must not be pushed to the other frames.
const int JOIN_QUIET_MS = 2500;
const int ACTIVATE_QUIET_MS = 800;
const int JOIN_DELAY_MS = 350;
const int JOIN_PASSES = 3;

// State shared by the code of all frames.  The process environment is the one place every
// shared library of the process can read and write.
const wxString ACTIVE_DOCUMENT_VARIABLE = wxS( "KISTUDIO_ACTIVE_DOCUMENT" );

/// The document whose tab is in front in the workspace window, kept by that window.
const wxString FRONT_DOCUMENT_VARIABLE = wxS( "KISTUDIO_FRONT_DOCUMENT" );
const wxString PENDING_OPEN_VARIABLE = wxS( "KISTUDIO_PENDING_OPEN" );

// Set while the workspace is being closed after the user has confirmed it, so that the
// frames that are closed with it do not ask again.
const wxString CLOSE_CONFIRMED_VARIABLE = wxS( "KISTUDIO_CLOSE_CONFIRMED" );

// The full path of a file that a tool is to show when it is next asked for (a Gerber file,
// a drawing sheet), left by the Projects pane for OpenTool.
const wxString PENDING_TOOL_FILE_VARIABLE = wxS( "KISTUDIO_PENDING_TOOL_FILE" );

// The full path of a schematic or a board without a project that the program was started
// with, left by ProjectOfArgument for the project manager to open once it is up.
const wxString PENDING_FILE_VARIABLE = wxS( "KISTUDIO_PENDING_FILE" );
const wxString UNDOCKED_VARIABLE_PREFIX = wxS( "KISTUDIO_UNDOCKED_" );

// The single workspace window and the area inside it that holds the documents.
const wxString HOST_FRAME_NAME = wxS( "KiStudioWorkspace" );
const wxString HOST_CONTAINER_NAME = wxS( "KiStudioContainer" );

// The pane with the document tabs inside a frame.
const wxString DOCUMENTS_PANE_NAME = wxS( "KiStudioDocuments" );

// The Plugin and Content Manager is a dialog; the shell gives its window this name when
// it places it in the workspace, so that it is found like the frames are.
const wxString PLUGINS_WINDOW_NAME = wxS( "KiStudioPlugins" );

// AUI layer of the column of panels on the right (Inspector on top).  It is the layer the
// PCB editor's Appearance panel already uses, outside the editors' vertical tool bars.
const int SIDE_PANEL_LAYER = 4;

// The Projects pane's column on the left, outside the editor's tool bars.
const int PROJECTS_LAYER = 9;

// Menu ids of a tab's context menu (only used inside one popup).  They must stay below
// 32768: Windows hands a menu command's id over in 16 bits, which wxWidgets reads as a
// signed number, so a larger id comes back negative and the command is lost.
const int MENU_SHOW = wxID_HIGHEST + 17601;
const int MENU_TOGGLE_DOCK = wxID_HIGHEST + 17602;
const int MENU_CLOSE = wxID_HIGHEST + 17603;

// Showing two documents at once: one id per document of the table for each arrangement.
const int MENU_SPLIT_SIDE = wxID_HIGHEST + 17610;
const int MENU_SPLIT_STACKED = wxID_HIGHEST + 17630;
const int MENU_SPLIT_SWAP = wxID_HIGHEST + 17650;
const int MENU_SPLIT_TURN = wxID_HIGHEST + 17651;
const int MENU_SPLIT_END = wxID_HIGHEST + 17652;

static_assert( wxID_HIGHEST + 17652 < 32768, "menu ids must fit a signed 16-bit number" );
const int MENU_SPLIT_RANGE = 20;

struct DOCUMENT_INFO
{
    DOCUMENT    document;
    wxString    frameName;
    wxString    key;
    bool        closable;      ///< can be closed and detached from its tab
    DOCUMENT    opener;        ///< the document whose frame knows how to open this one
    int         openRequestId;
    const char* openAction;    ///< action of the opener's frame that opens the document
    BITMAPS     icon;

    /// For a tool that KiCad runs as a program of its own: the kind of frame it is, and
    /// the name of the module that has it, so that it can be opened inside this program.
    /// -1 and nullptr for the others.
    int         toolFrame = -1;
    const char* toolModule = nullptr;
};


const std::vector<DOCUMENT_INFO>& documentTable()
{
    static const std::vector<DOCUMENT_INFO> table = {
        { DOCUMENT::PROJECT, KICAD_MANAGER_FRAME_NAME, wxS( "project" ), false,
          DOCUMENT::PROJECT, 0, nullptr, BITMAPS::icon_kicad_24 },
        { DOCUMENT::SCHEMATIC, SCH_EDIT_FRAME_NAME, wxS( "schematic" ), true, DOCUMENT::PROJECT,
          ID_OPEN_SCHEMATIC, "kicad.Control.editSchematic", BITMAPS::icon_eeschema_24 },
        { DOCUMENT::PCB, PCB_EDIT_FRAME_NAME, wxS( "pcb" ), true, DOCUMENT::PROJECT, ID_OPEN_PCB,
          "kicad.Control.editPCB", BITMAPS::icon_pcbnew_24 },
        // The 3D viewer of the board is created by, and belongs to, the PCB editor.
        { DOCUMENT::VIEW3D, wxString( VIEWER3D_FRAMENAME ) + wxS( ":" ) + PCB_EDIT_FRAME_NAME,
          wxS( "view3d" ), true, DOCUMENT::PCB, ID_OPEN_VIEW3D, "common.Control.show3DViewer",
          BITMAPS::three_d },

        // KiCad's other editors and tools, in the order of the project manager's launcher.
        // The frame names are KiCad's (the last four have no macro for theirs).
        { DOCUMENT::SYMBOL_EDITOR, LIB_EDIT_FRAME_NAME, wxS( "symbols" ), true, DOCUMENT::PROJECT,
          ID_OPEN_SYMBOL_EDITOR, "kicad.Control.editSymbols", BITMAPS::icon_libedit_24 },
        { DOCUMENT::FOOTPRINT_EDITOR, FOOTPRINT_EDIT_FRAME_NAME, wxS( "footprints" ), true,
          DOCUMENT::PROJECT, ID_OPEN_FOOTPRINT_EDITOR, "kicad.Control.editFootprints",
          BITMAPS::icon_modedit_24 },
        { DOCUMENT::GERBER_VIEWER, wxS( "GerberFrame" ), wxS( "gerbers" ), true, DOCUMENT::PROJECT,
          ID_OPEN_GERBER_VIEWER, "kicad.Control.viewGerbers", BITMAPS::icon_gerbview_24,
          FRAME_GERBER, "gerbview" },
        { DOCUMENT::IMAGE_CONVERTER, wxS( "bitmap2cmp" ), wxS( "image" ), true, DOCUMENT::PROJECT,
          ID_OPEN_IMAGE_CONVERTER, "kicad.Control.convertImage",
          BITMAPS::icon_bitmap2component_24, FRAME_BM2CMP, "bitmap2component" },
        { DOCUMENT::CALCULATOR, wxS( "calculator_tools" ), wxS( "calculator" ), true,
          DOCUMENT::PROJECT, ID_OPEN_CALCULATOR, "kicad.Control.showCalculator",
          BITMAPS::icon_pcbcalculator_24, FRAME_CALC, "pcb_calculator" },
        { DOCUMENT::DRAWING_SHEET, PL_EDITOR_FRAME_NAME, wxS( "drawingsheet" ), true,
          DOCUMENT::PROJECT, ID_OPEN_DRAWING_SHEET, "kicad.Control.editDrawingSheet",
          BITMAPS::icon_pagelayout_editor_24, FRAME_PL_EDITOR, "pl_editor" },

        // A dialog of the project manager, shown in the workspace while it is open.
        { DOCUMENT::PLUGINS, PLUGINS_WINDOW_NAME, wxS( "plugins" ), true, DOCUMENT::PROJECT,
          ID_OPEN_PLUGINS, "kicad.Control.pluginContentManager", BITMAPS::icon_pcm_24 },
    };

    return table;
}


const DOCUMENT_INFO& documentInfo( DOCUMENT aDocument )
{
    for( const DOCUMENT_INFO& info : documentTable() )
    {
        if( info.document == aDocument )
            return info;
    }

    return documentTable().front();
}


wxString documentLabel( DOCUMENT aDocument )
{
    switch( aDocument )
    {
    case DOCUMENT::PROJECT:   return _( "Project" );
    case DOCUMENT::SCHEMATIC: return _( "Schematic" );
    case DOCUMENT::PCB:       return _( "PCB" );
    case DOCUMENT::VIEW3D:    return _( "3D View" );

    case DOCUMENT::SYMBOL_EDITOR:    return _( "Symbol Editor" );
    case DOCUMENT::FOOTPRINT_EDITOR: return _( "Footprint Editor" );
    case DOCUMENT::GERBER_VIEWER:    return _( "Gerber Viewer" );
    case DOCUMENT::IMAGE_CONVERTER:  return _( "Image Converter" );
    case DOCUMENT::CALCULATOR:       return _( "Calculator" );
    case DOCUMENT::DRAWING_SHEET:    return _( "Drawing Sheet" );
    case DOCUMENT::PLUGINS:          return _( "Plugins" );
    }

    return wxEmptyString;
}


/// The document that Ctrl+Alt and a digit bring to the front: 1 to 4 are the project, its
/// schematic, its board and the 3D view; 5 to 9 and 0 the tools in the launcher's order.
std::optional<DOCUMENT> documentForDigit( int aKeyCode )
{
    if( aKeyCode < '0' || aKeyCode > '9' )
        return std::nullopt;

    const size_t index = aKeyCode == '0' ? 9 : (size_t) ( aKeyCode - '1' );

    if( index >= documentTable().size() )
        return std::nullopt;

    return documentTable()[index].document;
}


wxTopLevelWindow* findTopLevel( const wxString& aName )
{
    for( wxWindow* window : wxTopLevelWindows )
    {
        if( window && !window->IsBeingDeleted() && window->GetName() == aName )
            return wxDynamicCast( window, wxTopLevelWindow );
    }

    return nullptr;
}


/// The frame showing a document, found by its window name; nullptr when it is not open.
wxTopLevelWindow* findFrame( DOCUMENT aDocument )
{
    return findTopLevel( documentInfo( aDocument ).frameName );
}


std::optional<DOCUMENT> documentOf( const wxTopLevelWindow* aFrame )
{
    if( aFrame )
    {
        for( const DOCUMENT_INFO& info : documentTable() )
        {
            if( info.frameName == aFrame->GetName() )
                return info.document;
        }
    }

    return std::nullopt;
}


/// The workspace window, when the documents are hosted in one; nullptr otherwise.
wxTopLevelWindow* findHost()
{
    return findTopLevel( HOST_FRAME_NAME );
}


wxWindow* findContainer()
{
    wxTopLevelWindow* host = findHost();

    return host ? wxWindow::FindWindowByName( HOST_CONTAINER_NAME, host ) : nullptr;
}


bool isOpen( wxTopLevelWindow* aFrame )
{
    return aFrame && aFrame->IsShown();
}


bool isUndocked( DOCUMENT aDocument )
{
    wxString value;

    return wxGetEnv( UNDOCKED_VARIABLE_PREFIX + documentInfo( aDocument ).key, &value )
           && value == wxS( "1" );
}


void setUndockedFlag( DOCUMENT aDocument, bool aUndocked )
{
    const wxString variable = UNDOCKED_VARIABLE_PREFIX + documentInfo( aDocument ).key;

    if( aUndocked )
        wxSetEnv( variable, wxS( "1" ) );
    else
        wxUnsetEnv( variable );
}


/// Every frame carries the document tabs above its canvas.  A pane layout saved by an
/// earlier version may have them hidden; this brings them back.
void ensureFrameTabs( wxTopLevelWindow* aFrame )
{
    wxAuiManager* manager = aFrame ? wxAuiManager::GetManager( aFrame ) : nullptr;

    if( !manager )
        return;

    wxAuiPaneInfo& pane = manager->GetPane( DOCUMENTS_PANE_NAME );

    if( pane.IsOk() && !pane.IsShown() )
    {
        pane.Show( true );
        manager->Update();
    }
}


// The board's 3D view can be shown in two places: as a tab of the workspace, like the
// other documents, or in place of the 2D board inside the PCB tab.  It is the same frame;
// "1" in this variable says that it belongs to the PCB tab at the moment (shown there, or
// waiting behind the 2D board).
const wxString VIEW3D_IN_PLACE_VARIABLE = wxS( "KISTUDIO_VIEW3D_IN_PLACE" );

// The side panels the 3D viewer's frame had open before it became a picture in the PCB tab.
const wxString VIEW3D_PANES_VARIABLE = wxS( "KISTUDIO_VIEW3D_PANES" );

// The window in the PCB editor's frame that the 3D viewer is placed in, and its pane.
const wxString VIEW3D_PLACE_NAME = wxS( "KiStudioView3DPlace" );

// KiCad's action for the 3D viewer; its shortcut and its buttons switch in place.
const char* const SHOW_3D_ACTION = "common.Control.show3DViewer";


// Which of the two KiCad's "3D Viewer" command gives in the PCB tab: "place", the board
// in 3D in place of the 2D board (the default), or "tab", KiCad's 3D viewer as a tab of
// its own.  The choice is kept in a small file in KiCad's settings folder.
const wxString VIEW3D_MODE_VARIABLE = wxS( "KISTUDIO_VIEW3D_MODE" );


wxString view3dModeFile()
{
    return wxFileName( PATHS::GetUserSettingsPath(), wxS( "kistudio_view3d.txt" ) ).GetFullPath();
}


/// True when the board in 3D is wanted in the PCB tab, false when as a tab of its own.
bool view3dWantedInPlace()
{
    wxString mode;

    if( !wxGetEnv( VIEW3D_MODE_VARIABLE, &mode ) || mode.IsEmpty() )
    {
        // First use in this run: what was chosen last.
        mode = wxS( "place" );

        if( wxFileName::FileExists( view3dModeFile() ) )
        {
            wxFFile  file( view3dModeFile(), wxS( "r" ) );
            wxString text;

            if( file.IsOpened() && file.ReadAll( &text ) && text.Trim().Trim( false ) == wxS( "tab" ) )
                mode = wxS( "tab" );
        }

        wxSetEnv( VIEW3D_MODE_VARIABLE, mode );
    }

    return mode != wxS( "tab" );
}


void setView3dWantedInPlace( bool aInPlace )
{
    const wxString mode = aInPlace ? wxS( "place" ) : wxS( "tab" );

    wxSetEnv( VIEW3D_MODE_VARIABLE, mode );

    wxFFile file( view3dModeFile(), wxS( "w" ) );

    if( file.IsOpened() )
        file.Write( mode + wxS( "\n" ) );
}


// Told when the PCB tab switches between the board and the board in 3D; see
// SetView3dPlaceObserver.  The switch is always made by the PCB editor's own copy of
// the shell, which is also the one that sets this.
std::function<void( bool )> s_view3dObserver;


bool view3dInPlace()
{
    wxString value;

    return wxGetEnv( VIEW3D_IN_PLACE_VARIABLE, &value ) && value == wxS( "1" );
}


wxWindow* findView3dPlace()
{
    wxTopLevelWindow* board = findFrame( DOCUMENT::PCB );

    return board ? wxWindow::FindWindowByName( VIEW3D_PLACE_NAME, board ) : nullptr;
}


/// True while the PCB tab shows the board in 3D.
bool view3dPlaceShown()
{
    wxWindow* place = findView3dPlace();

    return place && place->IsShown();
}


/// The open frame of a document that is docked (stacked or hosted), or nullptr.
wxTopLevelWindow* dockedFrame( DOCUMENT aDocument )
{
    // In the PCB tab the 3D view is part of that tab, not a document of the workspace.
    if( aDocument == DOCUMENT::VIEW3D && view3dInPlace() )
        return nullptr;

    wxTopLevelWindow* frame = findFrame( aDocument );

    return isOpen( frame ) && !isUndocked( aDocument ) ? frame : nullptr;
}


// ---------------------------------------------------------------------------------------
// Two documents at once: side by side, or one above the other, in the workspace window
// ---------------------------------------------------------------------------------------

// "side|<first>|<second>|<share>" or "stacked|<first>|<second>|<share>" while two
// documents share the workspace window; <first> is on the left (or on top) and <share>
// is the part of the window it has.  In the environment, for the code of every frame.
const wxString SPLIT_VARIABLE = wxS( "KISTUDIO_SPLIT" );

const double SPLIT_MIN_SHARE = 0.15;
const double SPLIT_MAX_SHARE = 0.85;

/// Width of the bar between the two documents, which moves the division.
const int SPLIT_BAR_DIP = 6;

struct SPLIT
{
    bool     stacked = false;              ///< one above the other; side by side otherwise
    DOCUMENT first = DOCUMENT::SCHEMATIC;  ///< on the left, or on top
    DOCUMENT second = DOCUMENT::PCB;       ///< on the right, or below
    double   share = 0.5;                  ///< part of the window the first one has
};


std::optional<DOCUMENT> documentWithKey( const wxString& aKey )
{
    for( const DOCUMENT_INFO& info : documentTable() )
    {
        if( info.key == aKey )
            return info.document;
    }

    return std::nullopt;
}


/// The split as it was asked for, whether or not both documents are still there.
std::optional<SPLIT> recordedSplit()
{
    wxString value;

    if( !wxGetEnv( SPLIT_VARIABLE, &value ) || value.IsEmpty() )
        return std::nullopt;

    const wxArrayString     parts = wxSplit( value, '|' );
    std::optional<DOCUMENT> first;
    std::optional<DOCUMENT> second;
    double                  share = 0.5;

    if( parts.size() == 4 )
    {
        first = documentWithKey( parts[1] );
        second = documentWithKey( parts[2] );
    }

    if( !first || !second || *first == *second || !parts[3].ToCDouble( &share ) )
        return std::nullopt;

    SPLIT split;
    split.stacked = parts[0] == wxS( "stacked" );
    split.first = *first;
    split.second = *second;
    split.share = std::clamp( share, SPLIT_MIN_SHARE, SPLIT_MAX_SHARE );
    return split;
}


void recordSplit( const std::optional<SPLIT>& aSplit )
{
    if( !aSplit )
    {
        wxUnsetEnv( SPLIT_VARIABLE );
        return;
    }

    wxSetEnv( SPLIT_VARIABLE,
              wxString( aSplit->stacked ? wxS( "stacked" ) : wxS( "side" ) ) + wxS( "|" )
                      + documentInfo( aSplit->first ).key + wxS( "|" )
                      + documentInfo( aSplit->second ).key + wxS( "|" )
                      + wxString::FromCDouble( aSplit->share, 4 ) );
}


/// The split in effect: both of its documents open and inside the workspace window.
std::optional<SPLIT> activeSplit()
{
    std::optional<SPLIT> split = recordedSplit();

    if( !split || !findTopLevel( HOST_FRAME_NAME ) || !dockedFrame( split->first )
        || !dockedFrame( split->second ) )
    {
        return std::nullopt;
    }

    return split;
}


bool inSplit( const SPLIT& aSplit, DOCUMENT aDocument )
{
    return aDocument == aSplit.first || aDocument == aSplit.second;
}


DOCUMENT splitPartner( const SPLIT& aSplit, DOCUMENT aDocument )
{
    return aDocument == aSplit.first ? aSplit.second : aSplit.first;
}


/// Whether a document can be one of two shown at once: the plugin manager is a dialog.
bool splittable( DOCUMENT aDocument )
{
    return aDocument != DOCUMENT::PLUGINS;
}


/// The parts of the workspace window's container the two documents fill, and the bar
/// between them.
void splitAreas( const SPLIT& aSplit, const wxSize& aSize, int aBar, wxRect& aFirst,
                 wxRect& aSecond, wxRect& aBarArea )
{
    const int extent = aSplit.stacked ? aSize.y : aSize.x;
    const int room = std::max( 2, extent - aBar );
    const int firstExtent = std::clamp( (int) std::lround( room * aSplit.share ), 1, room - 1 );
    const int secondStart = firstExtent + aBar;
    const int secondExtent = std::max( 1, extent - secondStart );

    if( aSplit.stacked )
    {
        aFirst = wxRect( 0, 0, aSize.x, firstExtent );
        aBarArea = wxRect( 0, firstExtent, aSize.x, aBar );
        aSecond = wxRect( 0, secondStart, aSize.x, secondExtent );
    }
    else
    {
        aFirst = wxRect( 0, 0, firstExtent, aSize.y );
        aBarArea = wxRect( firstExtent, 0, aBar, aSize.y );
        aSecond = wxRect( secondStart, 0, secondExtent, aSize.y );
    }
}


/// Give every document of the workspace window its place: all of the window, or its half
/// of it during a split.  The two documents of a split come to the front, aOnTop (when it
/// is one of them) last, with the keyboard.
void applySplitLayout( std::optional<DOCUMENT> aOnTop = std::nullopt )
{
    wxTopLevelWindow* host = findTopLevel( HOST_FRAME_NAME );
    wxWindow* container = host ? wxWindow::FindWindowByName( HOST_CONTAINER_NAME, host ) : nullptr;

    if( !container )
        return;

    for( const DOCUMENT_INFO& info : documentTable() )
    {
        wxTopLevelWindow* frame = dockedFrame( info.document );

        if( frame && EMBED::IsAttached( frame, container ) )
            EMBED::Fit( frame, container, true );
    }

    std::optional<SPLIT> split = activeSplit();

    if( !split )
        return;

    const DOCUMENT    top = aOnTop && inSplit( *split, *aOnTop ) ? *aOnTop : split->first;
    wxTopLevelWindow* partner = dockedFrame( splitPartner( *split, top ) );
    wxTopLevelWindow* topFrame = dockedFrame( top );

    if( partner )
        EMBED::Raise( partner );

    if( topFrame )
    {
        EMBED::Raise( topFrame );
        EMBED::Focus( topFrame );
    }
}


/// Bring a document of the workspace window to the front.  During a split the other
/// document comes forward with it, so that both stay in sight.
void raiseDocument( wxTopLevelWindow* aFrame )
{
    if( !aFrame )
        return;

    std::optional<SPLIT>    split = activeSplit();
    std::optional<DOCUMENT> document = documentOf( aFrame );

    if( split && document && inSplit( *split, *document ) )
    {
        if( wxTopLevelWindow* partner = dockedFrame( splitPartner( *split, *document ) ) )
            EMBED::Raise( partner );
    }

    EMBED::Raise( aFrame );
}


/// Show two documents at once: aFirst on the left (or on top), aSecond beside (or below) it.
void splitDocuments( DOCUMENT aFirst, DOCUMENT aSecond, bool aStacked )
{
    SPLIT split;
    split.first = aFirst;
    split.second = aSecond;
    split.stacked = aStacked;

    // The division stays where it was put for this arrangement.
    if( std::optional<SPLIT> earlier = recordedSplit(); earlier && earlier->stacked == aStacked )
        split.share = earlier->share;

    recordSplit( split );
    applySplitLayout( aFirst );
}


/// One document again in the whole window: aKeep in front.
void endSplit( std::optional<DOCUMENT> aKeep )
{
    recordSplit( std::nullopt );
    applySplitLayout();

    if( wxTopLevelWindow* frame = aKeep ? dockedFrame( *aKeep ) : nullptr )
    {
        EMBED::Raise( frame );
        EMBED::Focus( frame );
    }
}


/// During a split, a document that comes to the front takes the place of one of the two:
/// of aReplaced when that is one of them, otherwise of the second.  It has to be open in
/// the workspace window.
void takeSplitPlace( DOCUMENT aDocument, std::optional<DOCUMENT> aReplaced )
{
    std::optional<SPLIT> split = activeSplit();

    if( !split || inSplit( *split, aDocument ) || !splittable( aDocument )
        || !dockedFrame( aDocument ) )
    {
        return;
    }

    const DOCUMENT replaced = aReplaced && inSplit( *split, *aReplaced ) ? *aReplaced
                                                                         : split->second;

    if( replaced == split->first )
        split->first = aDocument;
    else
        split->second = aDocument;

    recordSplit( split );
}


// ---------------------------------------------------------------------------------------
// One workspace window over monitors that stand side by side
// ---------------------------------------------------------------------------------------

// While the workspace window is spread over several monitors: where it was before,
// "x y width height maximized", to go back to.
const wxString SPAN_RESTORE_VARIABLE = wxS( "KISTUDIO_SPAN_RESTORE" );


/// The monitor a window is on together with the monitors in a row with it, edge to edge,
/// that are the same as it: the same size, resolution and scaling.  The area is their
/// work areas joined (as high as all of them allow, without the taskbar).  Empty when no
/// such monitor stands beside it.
wxRect spanArea( wxWindow* aWindow )
{
    const unsigned count = wxDisplay::GetCount();

    if( count < 2 || !aWindow )
        return wxRect();

    int own = wxDisplay::GetFromWindow( aWindow );

    if( own == wxNOT_FOUND )
        own = 0;

    const wxDisplay base( (unsigned) own );
    const wxRect    baseGeometry = base.GetGeometry();
    const double    baseScale = base.GetScaleFactor();

    auto same = [&]( const wxDisplay& aOther )
    {
        const wxRect geometry = aOther.GetGeometry();

        return geometry.width == baseGeometry.width && geometry.height == baseGeometry.height
               && geometry.y == baseGeometry.y
               && std::abs( aOther.GetScaleFactor() - baseScale ) < 0.01;
    };

    // From the window's monitor to the left and to the right, as long as the next one
    // touches the last and is the same.
    std::vector<unsigned> row = { (unsigned) own };

    for( int direction : { -1, 1 } )
    {
        wxRect edge = baseGeometry;
        bool   found = true;

        while( found )
        {
            found = false;

            for( unsigned index = 0; index < count; ++index )
            {
                if( std::find( row.begin(), row.end(), index ) != row.end() )
                    continue;

                const wxDisplay other( index );
                const wxRect    geometry = other.GetGeometry();
                const bool      touches = direction < 0 ? geometry.GetRight() + 1 == edge.x
                                                        : geometry.x == edge.GetRight() + 1;

                if( touches && same( other ) )
                {
                    row.push_back( index );
                    edge = geometry;
                    found = true;
                    break;
                }
            }
        }
    }

    if( row.size() < 2 )
        return wxRect();

    int left = std::numeric_limits<int>::max();
    int top = std::numeric_limits<int>::min();
    int right = std::numeric_limits<int>::min();
    int bottom = std::numeric_limits<int>::max();

    for( unsigned index : row )
    {
        const wxRect work = wxDisplay( index ).GetClientArea();

        left = std::min( left, work.x );
        top = std::max( top, work.y );
        right = std::max( right, work.GetRight() );
        bottom = std::min( bottom, work.GetBottom() );
    }

    if( right <= left || bottom <= top )
        return wxRect();

    return wxRect( wxPoint( left, top ), wxPoint( right, bottom ) );
}


bool monitorsSpanned()
{
    wxString value;

    return wxGetEnv( SPAN_RESTORE_VARIABLE, &value ) && !value.IsEmpty();
}


/// Spread the workspace window over the monitors beside the one it is on, as one wide
/// screen, or put it back where it was.  aQuiet: say nothing when it cannot be spread.
void setMonitorsSpanned( bool aSpan, bool aQuiet )
{
    wxTopLevelWindow* host = findTopLevel( HOST_FRAME_NAME );

    if( !host || aSpan == monitorsSpanned() )
        return;

    if( aSpan )
    {
        const wxRect area = spanArea( host );

        if( area.IsEmpty() )
        {
            if( !aQuiet )
            {
                wxMessageBox( _( "The workspace can be spread over monitors that stand side by "
                                 "side and are the same: the same size, resolution and "
                                 "scaling.\n\nNo such monitor was found next to the one the "
                                 "window is on." ),
                              wxS( KISTUDIO_NAME ), wxOK | wxICON_INFORMATION, host );
            }

            return;
        }

        const bool maximized = host->IsMaximized();

        if( maximized )
            host->Maximize( false );

        const wxRect normal = host->GetRect();

        wxSetEnv( SPAN_RESTORE_VARIABLE,
                  wxString::Format( wxS( "%d %d %d %d %d" ), normal.x, normal.y, normal.width,
                                    normal.height, maximized ? 1 : 0 ) );
        EMBED::PlaceOver( host, area );
        return;
    }

    wxString value;
    wxGetEnv( SPAN_RESTORE_VARIABLE, &value );
    wxUnsetEnv( SPAN_RESTORE_VARIABLE );

    wxStringTokenizer tokens( value, wxS( " " ), wxTOKEN_STRTOK );
    long              values[5] = { 0, 0, 0, 0, 0 };
    int               read = 0;

    while( tokens.HasMoreTokens() && read < 5 && tokens.GetNextToken().ToLong( &values[read] ) )
        ++read;

    if( read == 5 && values[2] > 0 && values[3] > 0 )
        host->SetSize( wxRect( values[0], values[1], values[2], values[3] ) );

    if( read == 5 && values[4] != 0 )
        host->Maximize( true );
}


/// True when the application is in its normal event loop: not loading a file, not in a dialog.
bool mainLoopIdle()
{
    wxEventLoopBase* loop = wxEventLoopBase::GetActive();

    return loop && loop->IsMain() && !loop->IsYielding();
}


bool environmentFlag( const wxString& aName, bool aDefault )
{
    wxString value;

    if( !wxGetEnv( aName, &value ) )
        return aDefault;

    return value != wxS( "0" ) && !value.IsEmpty();
}


/// KiCad marks a document that has unsaved changes with a star at the start of its
/// frame's title, and asks about them itself when the frame is closed.
bool hasUnsavedChanges( wxTopLevelWindow* aFrame )
{
    return aFrame && aFrame->GetTitle().StartsWith( wxS( "*" ) );
}


/// Ask before something is closed, so that a slip of the hand closes nothing.  True to
/// go ahead.  KISTUDIO_CONFIRM_CLOSE=0 closes without asking, as stock KiCad does.
bool confirmClose( wxWindow* aParent, const wxString& aQuestion )
{
    if( !environmentFlag( wxS( "KISTUDIO_CONFIRM_CLOSE" ), true ) )
        return true;

    return IsOK( aParent, aQuestion );
}


/// Diagnostics on stderr, enabled with the environment variable KISTUDIO_DEBUG=1.
void debugNote( const char* aWhat, wxTopLevelWindow* aFrame )
{
    static const bool enabled = wxGetEnv( wxS( "KISTUDIO_DEBUG" ), nullptr );

    if( !enabled || !aFrame )
        return;

    const wxRect rect = aFrame->GetRect();

    fprintf( stderr, "KISTUDIO %-22s %-28s pos=%d,%d size=%dx%d max=%d active=%d\n", aWhat,
             (const char*) aFrame->GetName().utf8_str(), rect.x, rect.y, rect.width, rect.height,
             (int) aFrame->IsMaximized(), (int) aFrame->IsActive() );
}


void copyGeometry( wxTopLevelWindow* aFrom, wxTopLevelWindow* aTo )
{
    if( !aFrom || !aTo || aFrom == aTo || aFrom->IsIconized() )
        return;

    if( aFrom->IsMaximized() )
    {
        if( !aTo->IsMaximized() )
            aTo->Maximize( true );

        return;
    }

    if( aTo->IsMaximized() )
        aTo->Maximize( false );

    const wxRect rect = aFrom->GetRect();

    if( aTo->GetRect() != rect )
        aTo->SetSize( rect );
}


/// Where a document goes when it leaves the workspace: a smaller window set off from it.
wxRect detachedRect( const wxRect& aWorkspaceRect, const wxWindow* aScaleFrom )
{
    wxRect rect( aWorkspaceRect );
    rect.Deflate( aWorkspaceRect.width / 10, aWorkspaceRect.height / 10 );
    rect.Offset( aScaleFrom->FromDIP( 36 ), aScaleFrom->FromDIP( 36 ) );
    return rect;
}


wxBitmap smallBitmap( const wxBitmap& aBitmap, int aSize )
{
    if( !aBitmap.IsOk() )
        return wxBitmap( aSize, aSize );

    if( aBitmap.GetWidth() == aSize && aBitmap.GetHeight() == aSize )
        return aBitmap;

    wxImage image = aBitmap.ConvertToImage();

    return wxBitmap( image.Rescale( aSize, aSize, wxIMAGE_QUALITY_HIGH ) );
}


wxBitmap smallBitmap( BITMAPS aBitmap, int aSize )
{
    return smallBitmap( KiBitmapBundleDef( aBitmap, aSize ).GetBitmap( wxSize( aSize, aSize ) ),
                        aSize );
}


class PATH_ITEM_DATA : public wxTreeItemData
{
public:
    explicit PATH_ITEM_DATA( const wxString& aPath ) :
            m_path( aPath )
    {
    }

    wxString m_path;
};

// Entry of the Projects pane that stands for the 3D view rather than for a file.
const wxString VIEW3D_ITEM_PATH = wxS( ":view3d" );


// ---------------------------------------------------------------------------------------
// Workspace operations.  They work on frames found by name, so any frame's code (or the
// workspace window's) can carry them out for any document.
// ---------------------------------------------------------------------------------------

/// Show the 2D board or the place of the 3D view in the PCB editor's frame.  They are
/// two centre panes of its layout, one shown at a time; the tool bars, the layer tabs and
/// the side panels stay as they are.
void showView3dPlace( bool aShow )
{
    wxTopLevelWindow* board = findFrame( DOCUMENT::PCB );
    wxAuiManager*     manager = board ? wxAuiManager::GetManager( board ) : nullptr;

    if( !manager )
        return;

    wxAuiPaneInfo& place = manager->GetPane( VIEW3D_PLACE_NAME );
    wxAuiPaneInfo& canvas = manager->GetPane( wxS( "DrawFrame" ) );

    if( !place.IsOk() || !canvas.IsOk() || place.IsShown() == aShow )
        return;

    place.Show( aShow );
    canvas.Show( !aShow );
    manager->Update();
}


/// The 3D viewer's frame as a document of its own (ribbon, document tabs, side panels,
/// status bar), or as nothing but its picture.
void setView3dChrome( wxTopLevelWindow* aView, bool aWhole )
{
    wxAuiManager* manager = aView ? wxAuiManager::GetManager( aView ) : nullptr;

    if( !manager )
        return;

    wxAuiPaneInfo& tabs = manager->GetPane( DOCUMENTS_PANE_NAME );

    if( !tabs.IsOk() || tabs.IsShown() == aWhole )
        return;

    const std::vector<wxString> always = { wxS( "KiStudioRibbon" ), DOCUMENTS_PANE_NAME };
    const std::vector<wxString> sidePanels = { wxS( "KiStudioProjects" ), wxS( "LayersManager" ) };

    if( aWhole )
    {
        // The side panels come back as they were.
        wxString were;
        wxGetEnv( VIEW3D_PANES_VARIABLE, &were );
        wxUnsetEnv( VIEW3D_PANES_VARIABLE );

        for( const wxString& name : always )
            manager->GetPane( name ).Show( true );

        for( const wxString& name : sidePanels )
        {
            wxAuiPaneInfo& pane = manager->GetPane( name );

            if( pane.IsOk() && were.Contains( wxS( "|" ) + name + wxS( "|" ) ) )
                pane.Show( true );
        }
    }
    else
    {
        wxString were = wxS( "|" );

        for( const wxString& name : sidePanels )
        {
            wxAuiPaneInfo& pane = manager->GetPane( name );

            if( pane.IsOk() && pane.IsShown() )
            {
                were += name + wxS( "|" );
                pane.Hide();
            }
        }

        for( const wxString& name : always )
            manager->GetPane( name ).Hide();

        wxSetEnv( VIEW3D_PANES_VARIABLE, were );
    }

    manager->Update();

    if( wxFrame* frame = wxDynamicCast( aView, wxFrame ) )
    {
        if( wxStatusBar* statusBar = frame->GetStatusBar() )
            statusBar->Show( aWhole );

        // The menu bar is hidden where the ribbon stands for it, and in the PCB tab.
        if( wxMenuBar* menuBar = frame->GetMenuBar() )
            menuBar->Show( aWhole && environmentFlag( wxS( "KISTUDIO_MENUBAR" ), false ) );

        frame->SendSizeEvent();
    }
}


/// Put the 3D viewer's frame in the PCB tab, in place of the 2D board, and show it there.
void enterView3dPlace( wxTopLevelWindow* aView )
{
    wxWindow* place = findView3dPlace();

    if( !aView || !place )
        return;

    wxSetEnv( VIEW3D_IN_PLACE_VARIABLE, wxS( "1" ) );
    setUndockedFlag( DOCUMENT::VIEW3D, false );

    setView3dChrome( aView, false );
    showView3dPlace( true );

    EMBED::PrepareContainer( place, Theme().surface );
    EMBED::Attach( aView, place );
    EMBED::Fit( aView, place, true );
    EMBED::Raise( aView );

    // KiCad marks the 3D view when the board changes and loads the board again when
    // the view is next drawn.
    if( wxAuiManager* manager = wxAuiManager::GetManager( aView ) )
    {
        if( wxWindow* picture = manager->GetPane( wxS( "DrawFrame" ) ).window )
            picture->Refresh();
    }

    if( s_view3dObserver )
        s_view3dObserver( true );
}


/// The 3D view is wanted as a tab of its own again (or is gone): the PCB tab shows the
/// 2D board, and the 3D viewer's frame is whole again.
void leaveView3dPlace()
{
    if( !view3dInPlace() )
        return;

    wxUnsetEnv( VIEW3D_IN_PLACE_VARIABLE );
    showView3dPlace( false );
    setView3dChrome( findFrame( DOCUMENT::VIEW3D ), true );
}


void activateDocument( wxTopLevelWindow* aFrom, DOCUMENT aDocument );


/// Switch the PCB tab between the 2D board and the board in 3D.  This is what KiCad's
/// "3D Viewer" command does in the shell: its shortcut, its ribbon buttons and the 3D
/// button of the PCB tab.
void toggleView3dInPlace( wxTopLevelWindow* aFrom )
{
    wxTopLevelWindow* board = findFrame( DOCUMENT::PCB );

    // Where the 3D view cannot be placed in the PCB tab it is a document of its own.
    if( !isOpen( board ) || !findView3dPlace() )
    {
        activateDocument( aFrom, DOCUMENT::VIEW3D );
        return;
    }

    wxTopLevelWindow* view = findFrame( DOCUMENT::VIEW3D );

    if( isOpen( view ) && view3dInPlace() && view3dPlaceShown() )
    {
        // Back to the 2D board; the 3D view stays behind it, ready for the next time.
        if( s_view3dObserver )
            s_view3dObserver( false );

        showView3dPlace( false );
        EMBED::Focus( board );
        return;
    }

    if( isOpen( view ) )
    {
        enterView3dPlace( view );
        activateDocument( aFrom, DOCUMENT::PCB );

        // Keys go to the 3D view: its own shortcuts, and the one that switches back.
        wxTheApp->CallAfter(
                []()
                {
                    wxTopLevelWindow* shown = findFrame( DOCUMENT::VIEW3D );

                    if( isOpen( shown ) && view3dInPlace() && view3dPlaceShown() )
                        EMBED::Focus( shown );
                } );
        return;
    }

    // Not open yet: the PCB editor creates the viewer, and the viewer's own part of the
    // shell places it here when it sees what was asked for.
    wxSetEnv( VIEW3D_IN_PLACE_VARIABLE, wxS( "1" ) );

    wxCommandEvent request( wxEVT_MENU, ID_OPEN_VIEW3D );
    board->GetEventHandler()->AddPendingEvent( request );
}


/// KiCad's "3D Viewer" command in the PCB tab: the board in 3D in place of the 2D board
/// (and the 2D board again), or the 3D viewer as a tab of its own, as the user has chosen
/// with the button next to the 3D button.
void showBoardIn3d( wxTopLevelWindow* aFrom )
{
    if( view3dWantedInPlace() )
        toggleView3dInPlace( aFrom );
    else
        activateDocument( aFrom, DOCUMENT::VIEW3D );
}


/// Change between the two, and take a 3D view that is showing along.
void toggleView3dMode( wxTopLevelWindow* aFrom )
{
    const bool inPlace = !view3dWantedInPlace();

    setView3dWantedInPlace( inPlace );

    wxTopLevelWindow* view = findFrame( DOCUMENT::VIEW3D );

    if( !isOpen( view ) )
        return;

    if( inPlace )
    {
        // Asked from the 3D viewer's tab: the viewer goes into the PCB tab.
        if( aFrom == view && !view3dInPlace() && findView3dPlace() )
            toggleView3dInPlace( aFrom );
    }
    else if( view3dInPlace() && view3dPlaceShown() )
    {
        // The board in 3D that is showing in the PCB tab becomes the tab.
        activateDocument( aFrom, DOCUMENT::VIEW3D );
    }
}


/// True when a key press is the shortcut KiCad has for one of the frame's actions.
bool isShortcutOf( const wxKeyEvent& aEvent, EDA_BASE_FRAME* aFrame, const char* aActionName )
{
    TOOL_MANAGER*      toolManager = aFrame->GetToolManager();
    ACTION_MANAGER*    actions = toolManager ? toolManager->GetActionManager() : nullptr;
    const TOOL_ACTION* action = actions ? actions->FindAction( aActionName ) : nullptr;

    if( !action )
        return false;

    // The way KiCad writes a shortcut: the key, upper case, and its modifiers.
    int key = aEvent.GetKeyCode();

    if( key >= 'a' && key <= 'z' )
        key += 'A' - 'a';

    if( key <= 0 || key == WXK_ALT || key == WXK_CONTROL || key == WXK_SHIFT )
        return false;

    if( aEvent.ShiftDown() )
        key |= MD_SHIFT;

    if( aEvent.ControlDown() )
        key |= MD_CTRL;

    if( aEvent.AltDown() )
        key |= MD_ALT;

    return key == action->GetHotKey() || ( action->GetHotKeyAlt() && key == action->GetHotKeyAlt() );
}


/// Bring a document to the front, opening it first if needed.  aFrom is the frame the
/// request comes from, when there is one.
void activateDocument( wxTopLevelWindow* aFrom, DOCUMENT aDocument )
{
    // The 3D view as a document of its own: no longer part of the PCB tab.
    if( aDocument == DOCUMENT::VIEW3D )
        leaveView3dPlace();

    wxTopLevelWindow* target = findFrame( aDocument );
    wxString          toolFile;

    // A tool that has been given a file to show is asked for through the project manager
    // even when it is open: that is where the file is handed over.
    const bool withFile = documentInfo( aDocument ).toolFrame >= 0
                          && wxGetEnv( PENDING_TOOL_FILE_VARIABLE, &toolFile ) && !toolFile.IsEmpty()
                          && isOpen( findFrame( DOCUMENT::PROJECT ) );

    if( !withFile )
        wxUnsetEnv( PENDING_TOOL_FILE_VARIABLE );

    if( isOpen( target ) && !withFile )
    {
        wxTopLevelWindow* host = findHost();

        if( host && !isUndocked( aDocument ) )
        {
            // A tab of the workspace window: bring it to the front inside the window.
            wxWindow* container = findContainer();

            if( !EMBED::IsAttached( target, container ) )
                EMBED::Attach( target, container );

            std::optional<SPLIT> split = activeSplit();

            if( split && !inSplit( *split, aDocument ) && splittable( aDocument ) )
            {
                // Two documents are shown: this one takes the place of the one it was asked
                // for from (its tabs were used), or of the one in front.
                std::optional<DOCUMENT> replaced = documentOf( aFrom );
                wxString                front;

                if( !replaced && wxGetEnv( FRONT_DOCUMENT_VARIABLE, &front ) )
                    replaced = documentWithKey( front );

                takeSplitPlace( aDocument, replaced );
                applySplitLayout( aDocument );
            }
            else
            {
                EMBED::Fit( target, container, false );
                raiseDocument( target );
            }

            if( host->IsIconized() )
                host->Iconize( false );

            if( !host->IsActive() )
                host->Raise();

            EMBED::Focus( target );
            return;
        }

        if( !host )
        {
            // Stacked frames swap in place.
            std::optional<DOCUMENT> from = documentOf( aFrom );

            if( from && !isUndocked( *from ) && !isUndocked( aDocument ) )
                copyGeometry( aFrom, target );
        }

        if( target->IsIconized() )
            target->Iconize( false );

        target->Raise();
        target->SetFocus();
        return;
    }

    // Not open yet: ask the frame that knows how to create it.
    const DOCUMENT_INFO& info = documentInfo( aDocument );

    if( info.openRequestId == 0 )
        return;

    wxTopLevelWindow* opener = findFrame( info.opener );

    if( isOpen( opener ) )
    {
        wxCommandEvent request( wxEVT_MENU, info.openRequestId );
        opener->GetEventHandler()->AddPendingEvent( request );
    }
    else if( info.opener != DOCUMENT::PROJECT )
    {
        // Its opener has to be opened first; that frame picks the request up once it is ready.
        wxSetEnv( PENDING_OPEN_VARIABLE, info.key );
        activateDocument( aFrom, info.opener );
    }
}


/// Runs a function once, later, from the event loop; deletes itself afterwards.
class DELAYED_CALL : public wxTimer
{
public:
    DELAYED_CALL( int aMilliseconds, std::function<void()> aFunction ) :
            m_function( std::move( aFunction ) )
    {
        StartOnce( aMilliseconds );
    }

    void Notify() override
    {
        m_function();
        delete this;
    }

private:
    std::function<void()> m_function;
};


/// Give a detached document's window the size it was meant to have.  The window manager
/// that adopts the window may start it at a size of its own choosing.
void settleDetachedSize( DOCUMENT aDocument, const wxRect& aRect )
{
    wxTopLevelWindow* frame = findFrame( aDocument );

    if( !isOpen( frame ) || !isUndocked( aDocument ) || frame->IsMaximized() )
        return;

    const wxSize size = frame->GetSize();

    if( std::abs( size.x - aRect.width ) > aRect.width / 10
        || std::abs( size.y - aRect.height ) > aRect.height / 10 )
    {
        frame->SetSize( aRect.GetSize() );
    }
}


/// The request that asks an editor for the units aFrame now shows, or 0.
int unitsRequestFor( const EDA_DRAW_FRAME* aFrame )
{
    switch( aFrame->GetUserUnits() )
    {
    case EDA_UNITS::MM:   return ID_UNITS_MM;
    case EDA_UNITS::MILS: return ID_UNITS_MILS;
    case EDA_UNITS::INCH: return ID_UNITS_INCH;
    default:              return 0;
    }
}


/// KiCad's action that sets the units a request asks for.
const char* unitsActionFor( int aRequestId )
{
    switch( aRequestId )
    {
    case ID_UNITS_MM:   return "common.Control.metricUnits";
    case ID_UNITS_MILS: return "common.Control.mils";
    case ID_UNITS_INCH: return "common.Control.imperialUnits";
    default:            return nullptr;
    }
}


/// Bring the other open editors to the units aFrame has just been switched to.
void spreadUnits( EDA_DRAW_FRAME* aFrame )
{
    const int request = unitsRequestFor( aFrame );

    if( request == 0 )
        return;

    for( DOCUMENT document : { DOCUMENT::SCHEMATIC, DOCUMENT::PCB } )
    {
        wxTopLevelWindow* other = findFrame( document );

        if( isOpen( other ) && other != aFrame )
        {
            wxCommandEvent event( wxEVT_MENU, request );
            other->GetEventHandler()->AddPendingEvent( event );
        }
    }
}


/// Detach a document into a window of its own, or attach it to the workspace again.
void setDocumentUndocked( DOCUMENT aDocument, bool aUndocked )
{
    wxTopLevelWindow* target = findFrame( aDocument );

    if( !documentInfo( aDocument ).closable || !isOpen( target )
        || isUndocked( aDocument ) == aUndocked )
    {
        return;
    }

    if( wxTopLevelWindow* host = findHost() )
    {
        if( aUndocked )
        {
            const wxRect area = detachedRect( host->GetRect(), host );

            setUndockedFlag( aDocument, true );
            EMBED::Detach( target, area );
            target->Raise();

            // Checked twice: once the desktop has adopted the window, and once more for
            // a slow one.  Only the first has an effect when the size is already right.
            for( int delay : { 350, 1200 } )
            {
                new DELAYED_CALL( delay,
                                  [aDocument, area]()
                                  {
                                      settleDetachedSize( aDocument, area );
                                  } );
            }
        }
        else
        {
            setUndockedFlag( aDocument, false );
            EMBED::Attach( target, findContainer() );
            EMBED::Fit( target, findContainer(), true );
            raiseDocument( target );
            host->Raise();
            EMBED::Focus( target );
        }

        return;
    }

    // Stacked frames.
    if( aUndocked )
    {
        wxRect area = target->GetRect();

        if( target->IsMaximized() )
        {
            int display = wxDisplay::GetFromWindow( target );
            area = wxDisplay( display == wxNOT_FOUND ? 0 : display ).GetClientArea();
            target->Maximize( false );
        }

        const wxRect floating = detachedRect( area, target );

        setUndockedFlag( aDocument, true );
        target->SetSize( floating );

        // Leaving the maximised state is asynchronous; apply the size once more shortly.
        wxTheApp->CallAfter(
                [aDocument, floating]()
                {
                    wxTopLevelWindow* frame = findFrame( aDocument );

                    if( isOpen( frame ) && isUndocked( aDocument ) && !frame->IsMaximized() )
                        frame->SetSize( floating );
                } );
    }
    else
    {
        setUndockedFlag( aDocument, false );

        // Back into the stack: take the geometry of a document that is still docked.
        for( const DOCUMENT_INFO& info : documentTable() )
        {
            wxTopLevelWindow* reference = dockedFrame( info.document );

            if( reference && reference != target )
            {
                copyGeometry( reference, target );
                break;
            }
        }
    }

    if( target->IsIconized() )
        target->Iconize( false );

    target->Raise();
}


/// True when a document that is open has unsaved changes.
bool anyUnsavedChanges()
{
    for( const DOCUMENT_INFO& info : documentTable() )
    {
        wxTopLevelWindow* frame = findFrame( info.document );

        if( isOpen( frame ) && hasUnsavedChanges( frame ) )
            return true;
    }

    return false;
}


wxString closeWorkspaceQuestion()
{
    return wxString::Format( _( "Close %s? Every open tab is closed with it." ),
                             wxS( KISTUDIO_NAME ) );
}


wxString closeDocumentQuestion( DOCUMENT aDocument )
{
    return wxString::Format( _( "Close %s?" ), documentLabel( aDocument ) );
}


/// Close a document's frame, after asking.  With unsaved changes it is KiCad that asks
/// (save, discard or cancel), as usual.
void closeDocument( DOCUMENT aDocument )
{
    if( !documentInfo( aDocument ).closable )
        return;

    // Closing may destroy the window the request comes from, so do it from the event loop.
    wxTheApp->CallAfter(
            [aDocument]()
            {
                wxTopLevelWindow* frame = findFrame( aDocument );

                if( !frame )
                    return;

                // Not for the plugin manager: nothing is lost by closing it, and it asks
                // about what is pending itself.
                // Asked from the workspace window when the document is a tab of it, so
                // that the question does not bring that tab to the front.
                wxTopLevelWindow* host = findHost();
                wxWindow*         parent = host && !isUndocked( aDocument ) ? host : frame;

                if( aDocument != DOCUMENT::PLUGINS && !hasUnsavedChanges( frame )
                    && !confirmClose( parent, closeDocumentQuestion( aDocument ) ) )
                {
                    return;
                }

                frame->Close();
            } );
}


// ---------------------------------------------------------------------------------------
// WORKSPACE_BAR: the strip of document tabs
// ---------------------------------------------------------------------------------------

/**
 * The document tabs: Project, Schematic, PCB, 3D View.
 *
 * Every frame carries one strip directly above its canvas, below the ribbon, and the
 * active tab is that frame's document.  Because the frames share one place (the workspace
 * window, or the same rectangle when stacked) the strip reads as one set of tabs.  It only
 * draws and forwards clicks; the work is done by the workspace operations above.
 */
class WORKSPACE_BAR : public wxWindow
{
public:
    WORKSPACE_BAR( wxTopLevelWindow* aFrame, DOCUMENT aDocument );
    ~WORKSPACE_BAR() override;

    int GetPreferredHeight() const;

private:
    enum class PART
    {
        NONE,
        LABEL,
        DOCK_BUTTON,
        CLOSE_BUTTON
    };

    struct TAB
    {
        DOCUMENT document;
        wxString label;
        wxBitmap icon;
        wxRect   rect;
        wxRect   dockButton;
        wxRect   closeButton;
        bool     open = false;
        bool     undocked = false;
        bool     labelled = true;   ///< false where there is only room for the icon
    };

    void layoutTabs( wxDC& aDc );
    void refreshStates();
    int  hitTest( const wxPoint& aPosition, PART& aPart ) const;
    void showContextMenu( const TAB& aTab );

    void onPaint( wxPaintEvent& aEvent );
    void onLeftDown( wxMouseEvent& aEvent );
    void onRightDown( wxMouseEvent& aEvent );
    void onMotion( wxMouseEvent& aEvent );
    void onLeave( wxMouseEvent& aEvent );
    void onSize( wxSizeEvent& aEvent );
    void onPollTimer( wxTimerEvent& aEvent );

    wxTopLevelWindow*       m_requester; ///< the frame this strip belongs to
    std::optional<DOCUMENT> m_activeDocument;

    /// The strip is in a modal dialog (the plugin manager): the program takes no other
    /// input until the dialog is closed, so going to another document closes it first.
    bool                    m_modal;
    std::vector<TAB>        m_tabs;
    int                     m_hoverTab;
    PART                    m_hoverPart;
    wxTimer                 m_pollTimer;
};


WORKSPACE_BAR::WORKSPACE_BAR( wxTopLevelWindow* aFrame, DOCUMENT aDocument ) :
        wxWindow( aFrame, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE ),
        m_requester( aFrame ),
        m_activeDocument( aDocument ),
        m_modal( aDocument == DOCUMENT::PLUGINS ),
        m_hoverTab( -1 ),
        m_hoverPart( PART::NONE )
{
    SetBackgroundStyle( wxBG_STYLE_PAINT );

    const int iconSize = FromDIP( 16 );

    for( const DOCUMENT_INFO& info : documentTable() )
    {
        TAB tab;
        tab.document = info.document;
        tab.label = documentLabel( info.document );
        tab.icon = smallBitmap( info.icon, iconSize );
        m_tabs.push_back( tab );
    }

    Bind( wxEVT_PAINT, &WORKSPACE_BAR::onPaint, this );
    Bind( wxEVT_LEFT_DOWN, &WORKSPACE_BAR::onLeftDown, this );
    Bind( wxEVT_RIGHT_DOWN, &WORKSPACE_BAR::onRightDown, this );
    Bind( wxEVT_MOTION, &WORKSPACE_BAR::onMotion, this );
    Bind( wxEVT_LEAVE_WINDOW, &WORKSPACE_BAR::onLeave, this );
    Bind( wxEVT_SIZE, &WORKSPACE_BAR::onSize, this );

    m_pollTimer.SetOwner( this );
    Bind( wxEVT_TIMER, &WORKSPACE_BAR::onPollTimer, this, m_pollTimer.GetId() );
    m_pollTimer.Start( POLL_INTERVAL_MS );

    refreshStates();
}


WORKSPACE_BAR::~WORKSPACE_BAR()
{
    m_pollTimer.Stop();
}


int WORKSPACE_BAR::GetPreferredHeight() const
{
    return GetCharHeight() + FromDIP( 18 );
}


void WORKSPACE_BAR::refreshStates()
{
    bool changed = false;

    for( TAB& tab : m_tabs )
    {
        bool open = isOpen( findFrame( tab.document ) );

        // Shown in the PCB tab, the 3D view has no tab of its own.
        if( tab.document == DOCUMENT::VIEW3D && view3dInPlace() )
            open = false;

        // A document that has been closed is docked again the next time it is opened.
        if( !open && isUndocked( tab.document ) )
            setUndockedFlag( tab.document, false );

        bool undocked = open && isUndocked( tab.document );

        if( open != tab.open || undocked != tab.undocked )
        {
            tab.open = open;
            tab.undocked = undocked;
            changed = true;
        }
    }

    if( changed )
        Refresh();
}


void WORKSPACE_BAR::layoutTabs( wxDC& aDc )
{
    const int paddingX = FromDIP( 12 );
    const int iconSize = FromDIP( 16 );
    const int iconGap = FromDIP( 7 );
    const int buttonSize = FromDIP( 18 );
    const int buttonGap = FromDIP( 2 );
    const int tabGap = FromDIP( 2 );
    const int top = FromDIP( 4 );
    const int height = GetClientSize().y - top;

    aDc.SetFont( GetFont().Bold() );

    // With many documents open the tabs do not all fit as they are.  The tab of the
    // frame's own document is always whole; the others first lose their buttons (they
    // are still in the tab's right-click menu), then their names.
    enum
    {
        WHOLE,
        WITHOUT_BUTTONS,
        ICONS_ONLY
    };

    auto place = [&]( int aLevel )
    {
        int x = FromDIP( 6 );

        for( TAB& tab : m_tabs )
        {
            const DOCUMENT_INFO& info = documentInfo( tab.document );
            const bool           own = m_activeDocument && tab.document == *m_activeDocument;

            tab.dockButton = wxRect();
            tab.closeButton = wxRect();
            tab.labelled = own || aLevel < ICONS_ONLY;

            // Only open documents have a tab.  The others are opened from the Projects
            // pane, by KiCad's own commands or with the tab shortcuts.
            if( !tab.open )
            {
                tab.rect = wxRect();
                continue;
            }

            int width = paddingX + iconSize + paddingX;

            if( tab.labelled )
                width += iconGap + aDc.GetTextExtent( tab.label ).x;

            if( info.closable && ( own || ( aLevel < WITHOUT_BUTTONS && !m_modal ) ) )
            {
                int buttonsX = x + width - paddingX + FromDIP( 8 );
                int buttonsY = top + ( height - buttonSize ) / 2;

                tab.dockButton = wxRect( buttonsX, buttonsY, buttonSize, buttonSize );
                tab.closeButton = wxRect( buttonsX + buttonSize + buttonGap, buttonsY, buttonSize,
                                          buttonSize );
                width = tab.closeButton.GetRight() + 1 - x + FromDIP( 8 );
            }

            tab.rect = wxRect( x, top, width, height );
            x += width + tabGap;
        }

        return x;
    };

    for( int level : { WHOLE, WITHOUT_BUTTONS, ICONS_ONLY } )
    {
        if( place( level ) <= GetClientSize().x )
            break;
    }
}


void WORKSPACE_BAR::onPaint( wxPaintEvent& aEvent )
{
    wxAutoBufferedPaintDC dc( this );
    const PALETTE&        palette = Theme();
    const wxSize          size = GetClientSize();
    const int             radius = FromDIP( CORNER_RADIUS_DIP );

    const wxColour stripColour = palette.surface;
    const wxColour activeColour = palette.window;

    dc.SetBackground( wxBrush( stripColour ) );
    dc.Clear();

    layoutTabs( dc );

    for( size_t index = 0; index < m_tabs.size(); ++index )
    {
        const TAB& tab = m_tabs[index];

        if( tab.rect.IsEmpty() )
            continue;

        const bool active = m_activeDocument && tab.document == *m_activeDocument;
        const bool hovered = (int) index == m_hoverTab;

        dc.SetPen( *wxTRANSPARENT_PEN );

        if( active )
        {
            dc.SetBrush( wxBrush( activeColour ) );
            DrawTabShape( dc, tab.rect, radius );
        }
        else if( hovered )
        {
            wxRect hoverRect( tab.rect );
            hoverRect.height -= FromDIP( 3 );

            dc.SetBrush( wxBrush( Veil( palette.text, 22 ) ) );
            DrawGlass( dc, hoverRect, radius );
        }

        int x = tab.rect.x + FromDIP( 12 );

        if( tab.icon.IsOk() )
        {
            wxBitmap icon = tab.open ? tab.icon : tab.icon.ConvertToDisabled();
            dc.DrawBitmap( icon, x, tab.rect.y + ( tab.rect.height - icon.GetHeight() ) / 2, true );
            x += tab.icon.GetWidth() + FromDIP( 7 );
        }

        wxFont font = active ? GetFont().Bold() : GetFont();

        // A document living in a window of its own is written in italics.
        if( tab.undocked )
            font.MakeItalic();

        dc.SetFont( font );
        dc.SetTextForeground( active ? palette.text
                                     : ( tab.open ? palette.textMuted : palette.textFaint ) );

        if( tab.labelled )
        {
            wxSize textSize = dc.GetTextExtent( tab.label );
            dc.DrawText( tab.label, x, tab.rect.y + ( tab.rect.height - textSize.y ) / 2 );
        }

        if( tab.closeButton.IsEmpty() )
            continue;

        // Detach / attach and close buttons.
        for( PART part : { PART::DOCK_BUTTON, PART::CLOSE_BUTTON } )
        {
            const wxRect& button = part == PART::DOCK_BUTTON ? tab.dockButton : tab.closeButton;
            const bool    buttonHovered = hovered && m_hoverPart == part;

            if( buttonHovered )
            {
                dc.SetPen( *wxTRANSPARENT_PEN );
                dc.SetBrush( wxBrush( Veil( palette.text, 40 ) ) );
                DrawGlassEllipse( dc, button );
            }

            wxColour glyphColour = buttonHovered ? palette.text
                                                 : ( active || hovered ? palette.textMuted
                                                                       : palette.textFaint );
            dc.SetPen( wxPen( glyphColour, FromDIP( 1 ) ) );
            dc.SetBrush( *wxTRANSPARENT_BRUSH );

            const int centreX = button.x + button.width / 2;
            const int centreY = button.y + button.height / 2;
            const int reach = FromDIP( 4 );

            if( part == PART::CLOSE_BUTTON )
            {
                dc.DrawLine( centreX - reach, centreY - reach, centreX + reach + 1,
                             centreY + reach + 1 );
                dc.DrawLine( centreX - reach, centreY + reach, centreX + reach + 1,
                             centreY - reach - 1 );
            }
            else if( !tab.undocked )
            {
                // Detach: an arrow leaving a frame towards the top right.
                dc.DrawLine( centreX - reach, centreY - reach + 2, centreX - reach,
                             centreY + reach );
                dc.DrawLine( centreX - reach, centreY + reach, centreX + reach - 1,
                             centreY + reach );
                dc.DrawLine( centreX - 1, centreY + 1, centreX + reach, centreY - reach );
                dc.DrawLine( centreX + reach, centreY - reach, centreX, centreY - reach );
                dc.DrawLine( centreX + reach, centreY - reach, centreX + reach, centreY );
            }
            else
            {
                // Attach: an arrow coming back into the frame at the bottom left.
                dc.DrawLine( centreX - reach, centreY - reach + 2, centreX - reach,
                             centreY + reach );
                dc.DrawLine( centreX - reach, centreY + reach, centreX + reach - 1,
                             centreY + reach );
                dc.DrawLine( centreX + reach, centreY - reach, centreX - 1, centreY + 1 );
                dc.DrawLine( centreX - 1, centreY + 1, centreX + reach - 1, centreY + 1 );
                dc.DrawLine( centreX - 1, centreY + 1, centreX - 1, centreY - reach + 1 );
            }
        }
    }
}


int WORKSPACE_BAR::hitTest( const wxPoint& aPosition, PART& aPart ) const
{
    aPart = PART::NONE;

    for( size_t index = 0; index < m_tabs.size(); ++index )
    {
        const TAB& tab = m_tabs[index];

        if( !tab.rect.Contains( aPosition ) )
            continue;

        if( tab.closeButton.Contains( aPosition ) )
            aPart = PART::CLOSE_BUTTON;
        else if( tab.dockButton.Contains( aPosition ) )
            aPart = PART::DOCK_BUTTON;
        else
            aPart = PART::LABEL;

        return (int) index;
    }

    return -1;
}


void WORKSPACE_BAR::onLeftDown( wxMouseEvent& aEvent )
{
    PART part = PART::NONE;
    int  index = hitTest( aEvent.GetPosition(), part );

    if( index < 0 )
        return;

    const TAB& tab = m_tabs[index];

    if( m_modal && !( m_activeDocument && tab.document == *m_activeDocument ) )
    {
        // KiCad's dialog may ask about changes that are pending and stay open.
        const DOCUMENT wanted = tab.document;

        m_requester->Close();

        if( !m_requester->IsShown() )
        {
            new DELAYED_CALL( 250,
                              [wanted]()
                              {
                                  activateDocument( nullptr, wanted );
                              } );
        }

        return;
    }

    switch( part )
    {
    case PART::CLOSE_BUTTON: closeDocument( tab.document );                       break;
    case PART::DOCK_BUTTON:  setDocumentUndocked( tab.document, !tab.undocked );  break;
    default:                 activateDocument( m_requester, tab.document );       break;
    }

    refreshStates();
    Refresh();
}


void WORKSPACE_BAR::showContextMenu( const TAB& aTab )
{
    const DOCUMENT_INFO& info = documentInfo( aTab.document );
    const DOCUMENT       document = aTab.document;
    const bool           undocked = aTab.undocked;
    wxTopLevelWindow*    requester = m_requester;

    wxMenu menu;

    menu.Append( MENU_SHOW, aTab.open ? _( "Show" ) : _( "Open" ) );

    if( aTab.open && info.closable )
    {
        menu.Append( MENU_TOGGLE_DOCK, undocked ? _( "Attach to Workspace" )
                                                : _( "Detach into Own Window" ) );
    }

    // Two documents at once, in the workspace window.
    std::vector<wxMenu*>       submenus;
    const std::optional<SPLIT> split = activeSplit();

    if( aTab.open && !undocked && findHost() && splittable( document ) && !m_modal )
    {
        wxMenu* side = new wxMenu();
        wxMenu* stacked = new wxMenu();

        for( size_t index = 0; index < documentTable().size() && (int) index < MENU_SPLIT_RANGE;
             ++index )
        {
            const DOCUMENT other = documentTable()[index].document;

            if( other == document || !splittable( other ) || !dockedFrame( other ) )
                continue;

            side->Append( MENU_SPLIT_SIDE + (int) index, documentLabel( other ) );
            stacked->Append( MENU_SPLIT_STACKED + (int) index, documentLabel( other ) );
        }

        if( side->GetMenuItemCount() > 0 )
        {
            menu.AppendSeparator();
            menu.AppendSubMenu( side, _( "Side by Side With" ),
                                _( "Show this document on the left and the chosen one on "
                                   "the right" ) );
            menu.AppendSubMenu( stacked, _( "Above and Below With" ),
                                _( "Show this document on top and the chosen one below it" ) );
            submenus = { side, stacked };
        }
        else
        {
            delete side;
            delete stacked;
        }

        if( split && inSplit( *split, document ) )
        {
            if( submenus.empty() )
                menu.AppendSeparator();

            menu.Append( MENU_SPLIT_SWAP, split->stacked ? _( "Swap Top and Bottom" )
                                                         : _( "Swap Left and Right" ) );
            menu.Append( MENU_SPLIT_TURN, split->stacked ? _( "Show Side by Side" )
                                                         : _( "Show Above and Below" ) );
            menu.Append( MENU_SPLIT_END, _( "Show Alone" ) );
        }
    }

    if( aTab.open && info.closable )
    {
        menu.AppendSeparator();
        menu.Append( MENU_CLOSE, _( "Close" ) );
    }

    auto handler =
            [requester, document, undocked]( wxCommandEvent& aMenuEvent )
            {
                const int id = aMenuEvent.GetId();

                if( id >= MENU_SPLIT_SIDE && id < MENU_SPLIT_SIDE + MENU_SPLIT_RANGE )
                {
                    splitDocuments( document, documentTable()[id - MENU_SPLIT_SIDE].document,
                                    false );
                    return;
                }

                if( id >= MENU_SPLIT_STACKED && id < MENU_SPLIT_STACKED + MENU_SPLIT_RANGE )
                {
                    splitDocuments( document, documentTable()[id - MENU_SPLIT_STACKED].document,
                                    true );
                    return;
                }

                std::optional<SPLIT> current = activeSplit();

                switch( id )
                {
                case MENU_SHOW:        activateDocument( requester, document );       break;
                case MENU_TOGGLE_DOCK: setDocumentUndocked( document, !undocked );    break;
                case MENU_CLOSE:       closeDocument( document );                     break;

                case MENU_SPLIT_SWAP:
                    if( current )
                    {
                        std::swap( current->first, current->second );
                        current->share = 1.0 - current->share;
                        recordSplit( current );
                        applySplitLayout( document );
                    }

                    break;

                case MENU_SPLIT_TURN:
                    if( current )
                    {
                        current->stacked = !current->stacked;
                        recordSplit( current );
                        applySplitLayout( document );
                    }

                    break;

                case MENU_SPLIT_END:   endSplit( document );                          break;
                default:               aMenuEvent.Skip();                             break;
                }
            };

    menu.Bind( wxEVT_MENU, handler );

    for( wxMenu* submenu : submenus )
        submenu->Bind( wxEVT_MENU, handler );

    PopupMenu( &menu );
    refreshStates();
    Refresh();
}


void WORKSPACE_BAR::onRightDown( wxMouseEvent& aEvent )
{
    PART part = PART::NONE;
    int  index = hitTest( aEvent.GetPosition(), part );

    if( index < 0 )
        return;

    // Nothing can be done to the other documents while a modal dialog is open.
    if( m_modal && !( m_activeDocument && m_tabs[index].document == *m_activeDocument ) )
        return;

    showContextMenu( m_tabs[index] );
}


void WORKSPACE_BAR::onMotion( wxMouseEvent& aEvent )
{
    PART part = PART::NONE;
    int  hover = hitTest( aEvent.GetPosition(), part );

    if( hover == m_hoverTab && part == m_hoverPart )
        return;

    m_hoverTab = hover;
    m_hoverPart = part;

    wxString tip;

    if( hover >= 0 && part == PART::CLOSE_BUTTON )
        tip = _( "Close" );
    else if( hover >= 0 && part == PART::DOCK_BUTTON )
        tip = m_tabs[hover].undocked ? _( "Attach to the workspace" )
                                     : _( "Detach into its own window" );
    else if( hover >= 0 && !m_tabs[hover].labelled )
        tip = m_tabs[hover].label;

    if( tip.IsEmpty() )
        UnsetToolTip();
    else
        SetToolTip( tip );

    Refresh();
}


void WORKSPACE_BAR::onLeave( wxMouseEvent& aEvent )
{
    if( m_hoverTab != -1 )
    {
        m_hoverTab = -1;
        m_hoverPart = PART::NONE;
        Refresh();
    }
}


void WORKSPACE_BAR::onSize( wxSizeEvent& aEvent )
{
    Refresh();
    aEvent.Skip();
}


void WORKSPACE_BAR::onPollTimer( wxTimerEvent& aEvent )
{
    refreshStates();
}


// ---------------------------------------------------------------------------------------
// HOST_FRAME: the single workspace window
// ---------------------------------------------------------------------------------------

/**
 * The window the documents live in: a title bar and the container that the frames of the
 * attached documents are placed in.  All of them fill the container and the one in front
 * is the document being worked on.  The window belongs to the frame it was created for
 * (the project manager, or an editor started on its own) and goes away with it.
 */
class HOST_FRAME : public wxFrame
{
public:
    explicit HOST_FRAME( wxTopLevelWindow* aOwner );
    ~HOST_FRAME() override;

private:
    wxString          geometryFile() const;
    void              loadGeometry();
    void              saveGeometry();
    void              fitDocuments( bool aAnnouncePosition );
    void              releaseDocuments();
    wxTopLevelWindow* frontFrame() const;

    void onClose( wxCloseEvent& aEvent );
    void onMove( wxMoveEvent& aEvent );
    void onContainerSize( wxSizeEvent& aEvent );
    void onActivate( wxActivateEvent& aEvent );
    void onCharHook( wxKeyEvent& aEvent );
    void onPollTimer( wxTimerEvent& aEvent );
    void onSettleTimer( wxTimerEvent& aEvent );
    void onOwnerDestroy( wxWindowDestroyEvent& aEvent );
    void onContainerMouse( wxMouseEvent& aEvent );
    void onContainerCaptureLost( wxMouseCaptureLostEvent& aEvent );
    void fitSplit();

    wxTopLevelWindow*       m_owner;
    wxPanel*                m_container;
    wxTimer                 m_pollTimer;
    wxTimer                 m_settleTimer;   ///< runs out when resizing has paused
    std::optional<DOCUMENT> m_frontDocument;
    bool                    m_draggingSplit; ///< the bar between two documents is being moved
};


/// KiStudio's icon in the sizes the desktop asks for, or an empty bundle where the shell's
/// resources are not installed.  For the workspace window and for every document window,
/// so that a document shown in a window of its own is KiStudio's too.
const wxIconBundle& shellIcons()
{
    static wxIconBundle icons;
    static bool         loaded = false;

    if( loaded )
        return icons;

    loaded = true;

    for( int size : { 16, 24, 32, 48, 64, 128, 256 } )
    {
        wxFileName file( PATHS::GetStockDataPath() + wxS( "/resources/kistudio" ),
                         wxString::Format( wxS( "kistudio_%d.png" ), size ) );

        if( !file.FileExists() )
            continue;

        wxBitmap bitmap( file.GetFullPath(), wxBITMAP_TYPE_PNG );

        if( bitmap.IsOk() )
        {
            wxIcon icon;
            icon.CopyFromBitmap( bitmap );
            icons.AddIcon( icon );
        }
    }

    return icons;
}


HOST_FRAME::HOST_FRAME( wxTopLevelWindow* aOwner ) :
        wxFrame( nullptr, wxID_ANY, wxS( "KiStudio" ), wxDefaultPosition, wxDefaultSize,
                 wxDEFAULT_FRAME_STYLE, HOST_FRAME_NAME ),
        m_owner( aOwner ),
        m_container( nullptr ),
        m_draggingSplit( false )
{
    const PALETTE& palette = Theme();

    SetBackgroundColour( palette.base );

    // The shell's own icon; KiCad's where the shell's resources are not installed.
    const wxIconBundle& icons = shellIcons();

    SetIcons( icons.IsEmpty() ? aOwner->GetIcons() : icons );
    EMBED::ClaimTaskbarIdentity( this );

    // The window is nothing but the place for the documents; each document's frame
    // brings its own ribbon and document tabs.
    m_container = new wxPanel( this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE,
                               HOST_CONTAINER_NAME );
    m_container->SetBackgroundColour( palette.surface );

    wxBoxSizer* sizer = new wxBoxSizer( wxVERTICAL );
    sizer->Add( m_container, 1, wxEXPAND, 0 );
    SetSizer( sizer );

    SetMinSize( FromDIP( wxSize( 900, 600 ) ) );
    loadGeometry();
    Layout();

    EMBED::PrepareContainer( m_container, palette.surface );
    EMBED::InstallClickToFocus();

    Bind( wxEVT_CLOSE_WINDOW, &HOST_FRAME::onClose, this );
    Bind( wxEVT_MOVE, &HOST_FRAME::onMove, this );
    Bind( wxEVT_ACTIVATE, &HOST_FRAME::onActivate, this );
    Bind( wxEVT_CHAR_HOOK, &HOST_FRAME::onCharHook, this );
    m_container->Bind( wxEVT_SIZE, &HOST_FRAME::onContainerSize, this );

    // The bar between two documents shown at once is the container itself, showing
    // through the gap the frames leave.
    for( const wxEventTypeTag<wxMouseEvent>& type :
         { wxEVT_LEFT_DOWN, wxEVT_LEFT_UP, wxEVT_LEFT_DCLICK, wxEVT_MOTION, wxEVT_LEAVE_WINDOW } )
    {
        m_container->Bind( type, &HOST_FRAME::onContainerMouse, this );
    }

    m_container->Bind( wxEVT_MOUSE_CAPTURE_LOST, &HOST_FRAME::onContainerCaptureLost, this );

    m_pollTimer.SetOwner( this );
    Bind( wxEVT_TIMER, &HOST_FRAME::onPollTimer, this, m_pollTimer.GetId() );
    m_pollTimer.Start( HOST_POLL_INTERVAL_MS );

    m_settleTimer.SetOwner( this );
    Bind( wxEVT_TIMER, &HOST_FRAME::onSettleTimer, this, m_settleTimer.GetId() );

    m_owner->Bind( wxEVT_DESTROY, &HOST_FRAME::onOwnerDestroy, this );
}


HOST_FRAME::~HOST_FRAME()
{
    m_pollTimer.Stop();
    m_settleTimer.Stop();

    if( m_owner )
        m_owner->Unbind( wxEVT_DESTROY, &HOST_FRAME::onOwnerDestroy, this );
}


wxString HOST_FRAME::geometryFile() const
{
    wxFileName file( PATHS::GetUserSettingsPath(), wxS( "kistudio_workspace.txt" ) );
    return file.GetFullPath();
}


void HOST_FRAME::loadGeometry()
{
    // "x y width height maximized [spread]", written by saveGeometry().
    long   values[6] = { 0, 0, 0, 0, 1, 0 };
    bool   valid = false;
    wxFFile file;

    if( wxFileName::FileExists( geometryFile() ) && file.Open( geometryFile(), wxS( "r" ) ) )
    {
        wxString text;
        file.ReadAll( &text );

        wxStringTokenizer tokens( text, wxS( " \t\r\n" ), wxTOKEN_STRTOK );
        int               count = 0;

        while( tokens.HasMoreTokens() && count < 6 && tokens.GetNextToken().ToLong( &values[count] ) )
            ++count;

        wxRect saved( values[0], values[1], values[2], values[3] );

        // Only trust a rectangle that is still on one of the displays.  The lookup may
        // answer with the nearest display for a point that is on none, so check that too.
        const wxPoint anchor = saved.GetPosition() + wxPoint( 40, 40 );
        const int     display = wxDisplay::GetFromPoint( anchor );

        valid = count >= 5 && saved.width >= 600 && saved.height >= 400 && display != wxNOT_FOUND
                && wxDisplay( (unsigned) display ).GetGeometry().Contains( anchor );

        if( valid )
            SetSize( saved );
    }

    if( !valid )
    {
        wxRect area = wxDisplay( 0u ).GetClientArea();
        wxRect initial( area );
        initial.Deflate( area.width / 12, area.height / 12 );
        SetSize( initial );
    }

    if( values[4] != 0 )
        Maximize( true );

    // It was spread over side-by-side monitors when it was closed: again, once it is up
    // (quietly, should those monitors not be there now).
    if( valid && values[5] != 0 )
        new DELAYED_CALL( 400, []() { setMonitorsSpanned( true, true ); } );
}


void HOST_FRAME::saveGeometry()
{
    if( IsIconized() )
        return;

    // The size to return to when the window is not maximised.
    wxRect rect = GetRect();
    wxFFile file;

    // Spread over several monitors: the place it had before is the one to keep, and that
    // it was spread.
    wxString spanRestore;

    if( wxGetEnv( SPAN_RESTORE_VARIABLE, &spanRestore ) && !spanRestore.IsEmpty() )
    {
        if( file.Open( geometryFile(), wxS( "w" ) ) )
            file.Write( spanRestore.Trim().Trim( false ) + wxS( " 1\n" ) );

        return;
    }

    if( IsMaximized() )
    {
        int    display = wxDisplay::GetFromWindow( this );
        wxRect area = wxDisplay( display == wxNOT_FOUND ? 0u : (unsigned) display ).GetClientArea();
        rect = area;
        rect.Deflate( area.width / 12, area.height / 12 );
    }

    if( file.Open( geometryFile(), wxS( "w" ) ) )
    {
        file.Write( wxString::Format( wxS( "%d %d %d %d %d\n" ), rect.x, rect.y, rect.width,
                                      rect.height, IsMaximized() ? 1 : 0 ) );
    }
}


wxTopLevelWindow* HOST_FRAME::frontFrame() const
{
    return m_frontDocument ? dockedFrame( *m_frontDocument ) : nullptr;
}


void HOST_FRAME::fitDocuments( bool aAnnouncePosition )
{
    for( const DOCUMENT_INFO& info : documentTable() )
    {
        wxTopLevelWindow* frame = dockedFrame( info.document );

        if( frame && EMBED::IsAttached( frame, m_container ) )
            EMBED::Fit( frame, m_container, aAnnouncePosition );
    }
}


void HOST_FRAME::releaseDocuments()
{
    // A frame still inside the container would lose its window when the container goes.
    for( const DOCUMENT_INFO& info : documentTable() )
    {
        wxTopLevelWindow* frame = findFrame( info.document );

        if( frame && frame != m_owner && EMBED::IsAttached( frame, m_container ) )
        {
            setUndockedFlag( info.document, true );
            EMBED::Detach( frame, detachedRect( GetRect(), this ) );
        }
    }
}


void HOST_FRAME::onClose( wxCloseEvent& aEvent )
{
    saveGeometry();

    // Closing the workspace closes the program it belongs to, which may ask about unsaved
    // work and be cancelled; the window follows when that frame really goes away.
    if( m_owner && aEvent.CanVeto() )
    {
        const wxString ownerName = m_owner->GetName();

        aEvent.Veto();
        wxTheApp->CallAfter(
                [ownerName]()
                {
                    wxTopLevelWindow* owner = findTopLevel( ownerName );

                    if( !owner )
                        return;

                    // With unsaved changes KiCad asks itself, and that can be cancelled.
                    if( !anyUnsavedChanges()
                        && !confirmClose( findHost(), closeWorkspaceQuestion() ) )
                    {
                        return;
                    }

                    // The frames that close with the workspace do not ask again.
                    wxSetEnv( CLOSE_CONFIRMED_VARIABLE, wxS( "1" ) );
                    owner->Close();
                    wxUnsetEnv( CLOSE_CONFIRMED_VARIABLE );
                } );
        return;
    }

    releaseDocuments();
    Destroy();
}


void HOST_FRAME::onOwnerDestroy( wxWindowDestroyEvent& aEvent )
{
    // Destroy events of the owner's child windows pass through here as well.
    if( aEvent.GetWindow() == m_owner )
    {
        m_pollTimer.Stop();
        saveGeometry();
        releaseDocuments();
        m_owner = nullptr;
        Destroy();
    }

    aEvent.Skip();
}


void HOST_FRAME::onMove( wxMoveEvent& aEvent )
{
    fitDocuments( true );
    aEvent.Skip();
}


void HOST_FRAME::onContainerSize( wxSizeEvent& aEvent )
{
    // While the window is being resized only the document in front follows every step;
    // laying out the ones behind it as well makes the resizing stutter.  They are fitted
    // once the resizing pauses.
    if( wxTopLevelWindow* front = frontFrame() )
    {
        EMBED::Fit( front, m_container, true );

        // Both documents of a split are in sight.
        std::optional<SPLIT> split = activeSplit();

        if( split && m_frontDocument && inSplit( *split, *m_frontDocument ) )
        {
            if( wxTopLevelWindow* partner = dockedFrame( splitPartner( *split, *m_frontDocument ) ) )
                EMBED::Fit( partner, m_container, true );
        }
    }
    else
    {
        fitDocuments( true );
    }

    m_settleTimer.StartOnce( RESIZE_SETTLE_MS );
    aEvent.Skip();
}


void HOST_FRAME::onSettleTimer( wxTimerEvent& aEvent )
{
    fitDocuments( true );
}


void HOST_FRAME::fitSplit()
{
    if( std::optional<SPLIT> split = activeSplit() )
    {
        for( DOCUMENT document : { split->first, split->second } )
        {
            if( wxTopLevelWindow* frame = dockedFrame( document ) )
                EMBED::Fit( frame, m_container, false );
        }
    }
}


void HOST_FRAME::onContainerMouse( wxMouseEvent& aEvent )
{
    aEvent.Skip();

    std::optional<SPLIT> split = activeSplit();

    if( !split )
    {
        if( m_draggingSplit && m_container->HasCapture() )
            m_container->ReleaseMouse();

        m_draggingSplit = false;
        m_container->SetCursor( wxNullCursor );
        return;
    }

    wxRect first;
    wxRect second;
    wxRect bar;
    splitAreas( *split, m_container->GetClientSize(), m_container->FromDIP( SPLIT_BAR_DIP ),
                first, second, bar );

    // A little more than the bar itself is easier to hit.
    wxRect grip( bar );
    grip.Inflate( split->stacked ? 0 : m_container->FromDIP( 2 ),
                  split->stacked ? m_container->FromDIP( 2 ) : 0 );

    const wxPoint position = aEvent.GetPosition();

    if( aEvent.LeftDClick() && grip.Contains( position ) )
    {
        // Back to halves.
        split->share = 0.5;
        recordSplit( split );
        fitDocuments( true );
    }
    else if( aEvent.LeftDown() && grip.Contains( position ) )
    {
        m_draggingSplit = true;

        if( !m_container->HasCapture() )
            m_container->CaptureMouse();
    }
    else if( aEvent.Dragging() && m_draggingSplit )
    {
        const wxSize size = m_container->GetClientSize();
        const int    extent = split->stacked ? size.y : size.x;
        const int    at = split->stacked ? position.y : position.x;

        if( extent > 0 )
        {
            const double share = std::clamp( (double) at / extent, SPLIT_MIN_SHARE,
                                             SPLIT_MAX_SHARE );

            if( std::abs( share - split->share ) * extent >= 2.0 )
            {
                split->share = share;
                recordSplit( split );
                fitSplit();
            }
        }
    }
    else if( aEvent.LeftUp() && m_draggingSplit )
    {
        m_draggingSplit = false;

        if( m_container->HasCapture() )
            m_container->ReleaseMouse();

        fitDocuments( true );
    }

    const bool overBar = m_draggingSplit || ( !aEvent.Leaving() && grip.Contains( position ) );

    m_container->SetCursor( overBar ? wxCursor( split->stacked ? wxCURSOR_SIZENS : wxCURSOR_SIZEWE )
                                    : wxNullCursor );
}


void HOST_FRAME::onContainerCaptureLost( wxMouseCaptureLostEvent& aEvent )
{
    if( m_draggingSplit )
    {
        m_draggingSplit = false;
        fitDocuments( true );
    }
}


void HOST_FRAME::onActivate( wxActivateEvent& aEvent )
{
    // The desktop gives the keyboard to the workspace window; pass it on to the document.
    if( aEvent.GetActive() )
    {
        CallAfter(
                [this]()
                {
                    if( wxTopLevelWindow* front = frontFrame() )
                        EMBED::Focus( front );
                } );
    }

    aEvent.Skip();
}


void HOST_FRAME::onCharHook( wxKeyEvent& aEvent )
{
    // The same tab shortcuts the documents answer, for the moments the keyboard is here.
    if( aEvent.ControlDown() && aEvent.AltDown() && !aEvent.ShiftDown() )
    {
        if( std::optional<DOCUMENT> document = documentForDigit( aEvent.GetKeyCode() ) )
        {
            activateDocument( nullptr, *document );
            return;
        }
    }

    aEvent.Skip();
}


void HOST_FRAME::onPollTimer( wxTimerEvent& aEvent )
{
    std::optional<DOCUMENT> front;
    bool                    anyShown = false;

    // Two documents shown at once, one of which has been closed or taken out of the
    // window: the other one has the window to itself again.
    if( recordedSplit() && !activeSplit() )
    {
        recordSplit( std::nullopt );
        fitDocuments( true );
    }

    // Of the two, the one with the keyboard (it was clicked in) is the one in front.
    if( std::optional<SPLIT> split = activeSplit() )
    {
        for( DOCUMENT document : { split->first, split->second } )
        {
            wxTopLevelWindow* frame = dockedFrame( document );

            if( frame && EMBED::HasKeyboard( frame ) && !EMBED::IsFrontmost( frame, m_container ) )
                EMBED::Raise( frame );
        }
    }

    // A spread window that has been maximised is on one monitor again.
    if( monitorsSpanned() && IsMaximized() )
        wxUnsetEnv( SPAN_RESTORE_VARIABLE );

    for( const DOCUMENT_INFO& info : documentTable() )
    {
        wxTopLevelWindow* frame = dockedFrame( info.document );

        if( !frame )
            continue;

        // Frames place themselves in the container when they are created; this also
        // catches one that has been taken out behind the shell's back.
        if( !EMBED::IsAttached( frame, m_container ) && !EMBED::Attach( frame, m_container ) )
            continue;

        anyShown = true;

        // KiCad restores each frame's saved position and size after creating it.  While
        // the window is being resized the frames behind the front one wait.
        if( !m_settleTimer.IsRunning() || info.document == m_frontDocument )
            EMBED::Fit( frame, m_container, false );

        if( EMBED::IsFrontmost( frame, m_container ) )
            front = info.document;
    }

    if( front )
        wxSetEnv( FRONT_DOCUMENT_VARIABLE, documentInfo( *front ).key );

    if( front != m_frontDocument )
    {
        // KiCad itself brings frames forward too (cross-probing, "switch to PCB editor").
        // During a split such a document takes the place of the one worked in last.
        std::optional<SPLIT> split = activeSplit();

        if( split && front && !inSplit( *split, *front ) && splittable( *front ) )
        {
            takeSplitPlace( *front, m_frontDocument );
            applySplitLayout( *front );
        }

        m_frontDocument = front;

        if( front && IsActive() )
            EMBED::Focus( frontFrame() );
    }
    else if( front && EMBED::KeyboardIsOnHost( this, m_container ) )
    {
        // The desktop only knows the workspace window, and hands it the keyboard after
        // Alt+Tab, when a dialog closes or after a click on the tabs.  It belongs to the
        // document in front.
        EMBED::Focus( frontFrame() );
    }

    // Menus and drop-downs that close without a click end a pointer grab too.
    EMBED::TrackPointer();

    wxString title = wxS( KISTUDIO_NAME );

    if( wxTopLevelWindow* frame = frontFrame() )
    {
        wxString document = frame->GetTitle();

        // The project manager's own title ends in "KiCad" and its version.  The frame
        // keeps that title, which is how other programs know it; the workspace window
        // shows the page under the shell's name.
        if( frame->GetName() == documentInfo( DOCUMENT::PROJECT ).frameName )
        {
            const int at = document.Find( wxS( "KiCad" ) );

            if( at != wxNOT_FOUND )
                document = document.Left( at ) + _( "Project" );
        }

        title = document + wxS( " \u2014 " ) + wxS( KISTUDIO_NAME );
    }

    if( title != GetTitle() )
        SetTitle( title );

    if( anyShown && !IsShown() )
        Show();
}


// ---------------------------------------------------------------------------------------
// DOCUMENT_AGENT: one per document frame
// ---------------------------------------------------------------------------------------


// ---------------------------------------------------------------------------------------
// Sessions: the documents a project had open, to open again with the project
// ---------------------------------------------------------------------------------------

/// The documents that are part of a session: the ones with a tab of their own.  The plugin
/// manager is a dialog that is not reopened.
bool sessionDocument( DOCUMENT aDocument )
{
    return aDocument != DOCUMENT::PROJECT && aDocument != DOCUMENT::PLUGINS;
}


std::optional<DOCUMENT> documentOfKey( const wxString& aKey )
{
    for( const DOCUMENT_INFO& info : documentTable() )
    {
        if( info.key == aKey )
            return info.document;
    }

    return std::nullopt;
}


/// The file the sessions of all projects are kept in, in KiCad's settings folder: one
/// line per project, "project file <tab> open documents <tab> document in front".
wxString sessionFile()
{
    return wxFileName( PATHS::GetUserSettingsPath(), wxS( "kistudio_sessions.txt" ) ).GetFullPath();
}


struct SESSION
{
    std::vector<DOCUMENT>   open;
    std::optional<DOCUMENT> front;
};


std::vector<wxString> sessionLines()
{
    std::vector<wxString> lines;
    wxString              text;

    if( wxFileName::FileExists( sessionFile() ) )
    {
        wxFFile file( sessionFile(), wxS( "r" ) );

        if( file.IsOpened() )
            file.ReadAll( &text, wxConvUTF8 );
    }

    for( wxString line : wxSplit( text, '\n', 0 ) )
    {
        line.Replace( wxS( "\r" ), wxEmptyString );

        if( !wxString( line ).Trim().IsEmpty() )
            lines.push_back( line );
    }

    return lines;
}


bool loadSession( const wxString& aProject, SESSION& aSession )
{
    for( const wxString& line : sessionLines() )
    {
        wxArrayString fields = wxSplit( line, '\t', 0 );

        if( fields.size() < 3 || fields[0] != aProject )
            continue;

        aSession = SESSION();

        for( const wxString& key : wxSplit( fields[1], ',', 0 ) )
        {
            if( std::optional<DOCUMENT> document = documentOfKey( key );
                document && sessionDocument( *document ) )
            {
                aSession.open.push_back( *document );
            }
        }

        aSession.front = documentOfKey( fields[2] );
        return true;
    }

    return false;
}


void saveSession( const wxString& aProject, const SESSION& aSession )
{
    wxString open;

    for( DOCUMENT document : aSession.open )
        open += ( open.IsEmpty() ? wxString() : wxString( wxS( "," ) ) ) + documentInfo( document ).key;

    const wxString front = aSession.front ? documentInfo( *aSession.front ).key : wxString();
    const wxString entry = aProject + wxS( "\t" ) + open + wxS( "\t" ) + front;

    // The most recent project last; the oldest ones are forgotten.
    std::vector<wxString> lines;

    for( const wxString& line : sessionLines() )
    {
        if( line.BeforeFirst( '\t' ) != aProject )
            lines.push_back( line );
    }

    lines.push_back( entry );

    const size_t keep = 200;
    const size_t first = lines.size() > keep ? lines.size() - keep : 0;
    wxString     text;

    for( size_t index = first; index < lines.size(); ++index )
        text += lines[index] + wxS( "\n" );

    wxFFile file( sessionFile(), wxS( "w" ) );

    if( file.IsOpened() )
        file.Write( text, wxConvUTF8 );
}


/// The documents that are open now, in the order of the tabs, and the one in front.
SESSION currentSession()
{
    SESSION session;

    for( const DOCUMENT_INFO& info : documentTable() )
    {
        if( !sessionDocument( info.document ) || !isOpen( findFrame( info.document ) ) )
            continue;

        // The 3D view shown inside the PCB tab is part of that tab.
        if( info.document == DOCUMENT::VIEW3D && view3dInPlace() )
            continue;

        session.open.push_back( info.document );
    }

    // The tab in front of the workspace window; with frames stacked or detached, the
    // document last worked in.
    wxString activeKey;

    if( !( findHost() && wxGetEnv( FRONT_DOCUMENT_VARIABLE, &activeKey ) )
        && !wxGetEnv( ACTIVE_DOCUMENT_VARIABLE, &activeKey ) )
    {
        activeKey.clear();
    }

    if( !activeKey.IsEmpty() )
    {
        std::optional<DOCUMENT> active = documentOfKey( activeKey );

        if( active == DOCUMENT::VIEW3D && view3dInPlace() )
            active = DOCUMENT::PCB;

        const bool shown = active
                           && ( *active == DOCUMENT::PROJECT
                                || std::find( session.open.begin(), session.open.end(), *active )
                                           != session.open.end() );

        if( shown )
            session.front = active;
    }

    return session;
}


/**
 * The shell's presence inside a document frame.  It is an invisible child window, so it
 * lives exactly as long as the frame.
 *
 * It answers requests to open other documents (the frame's own actions do the opening),
 * handles the tab shortcuts, and keeps the frame in its place: inside the workspace
 * window when frames are hosted, or in step with the stack when they are not.
 */
class DOCUMENT_AGENT : public wxWindow
{
public:
    DOCUMENT_AGENT( EDA_BASE_FRAME* aFrame, DOCUMENT aDocument, bool aHosted );
    ~DOCUMENT_AGENT() override;

private:
    void handlePendingRequests();
    void autoOpenBoard();
    void continueRestore();
    void recordSession();

    void onOpenRequest( wxCommandEvent& aEvent );
    void onUnitsRequest( wxCommandEvent& aEvent );
    void onFrameCharHook( wxKeyEvent& aEvent );
    void onCanvasCharHook( wxKeyEvent& aEvent );
    void onFrameClose( wxCloseEvent& aEvent );
    void onPollTimer( wxTimerEvent& aEvent );

    // Hosted frames.
    void onFrameShowHosted( wxShowEvent& aEvent );

    // Stacked frames.
    void joinStack();
    void pushGeometryToStack();
    void startQuietPeriod( int aMilliseconds );
    bool userGeometryChange() const;

    void onSyncTimer( wxTimerEvent& aEvent );
    void onJoinTimer( wxTimerEvent& aEvent );
    void onFrameMove( wxMoveEvent& aEvent );
    void onFrameSize( wxSizeEvent& aEvent );
    void onFrameMaximize( wxMaximizeEvent& aEvent );
    void onFrameShowStacked( wxShowEvent& aEvent );
    void onFrameIconize( wxIconizeEvent& aEvent );
    void onFrameActivate( wxActivateEvent& aEvent );

    EDA_BASE_FRAME* m_frame;
    DOCUMENT        m_document;
    bool            m_hosted;
    int             m_syncRetries;
    int             m_joinPasses;
    wxTimer         m_pollTimer;
    wxTimer         m_syncTimer;
    wxTimer         m_joinTimer;
    wxLongLong      m_quietUntil;
    wxString        m_lastProject;
    bool            m_autoOpenBoard;
    bool            m_askingToClose;

    // The project's session, for the project manager's frame.
    std::vector<DOCUMENT>   m_restoreQueue;   ///< documents still to be opened again
    std::optional<DOCUMENT> m_restoreFront;   ///< then brought to the front
    std::optional<DOCUMENT> m_restoreAsked;   ///< asked to open, not open yet
    wxLongLong              m_restoreAskedAt;
    wxLongLong              m_restoreUntil;
    std::map<DOCUMENT, int> m_missingTicks;   ///< how long a remembered document is closed

    /// The frame's drawing, which is asked about a key before the frame is.
    wxWeakRef<wxWindow> m_canvas;
};


DOCUMENT_AGENT::DOCUMENT_AGENT( EDA_BASE_FRAME* aFrame, DOCUMENT aDocument, bool aHosted ) :
        wxWindow( aFrame, wxID_ANY, wxDefaultPosition, wxSize( 0, 0 ) ),
        m_frame( aFrame ),
        m_document( aDocument ),
        m_hosted( aHosted ),
        m_syncRetries( 0 ),
        m_joinPasses( 0 ),
        m_autoOpenBoard( environmentFlag( wxS( "KISTUDIO_AUTO_OPEN" ), true ) ),
        m_askingToClose( false )
{
    Hide();

    // A frame that is created now starts out docked.
    setUndockedFlag( m_document, false );

    m_pollTimer.SetOwner( this );
    m_syncTimer.SetOwner( this );
    m_joinTimer.SetOwner( this );
    Bind( wxEVT_TIMER, &DOCUMENT_AGENT::onPollTimer, this, m_pollTimer.GetId() );
    Bind( wxEVT_TIMER, &DOCUMENT_AGENT::onSyncTimer, this, m_syncTimer.GetId() );
    Bind( wxEVT_TIMER, &DOCUMENT_AGENT::onJoinTimer, this, m_joinTimer.GetId() );
    m_pollTimer.Start( POLL_INTERVAL_MS );

    m_frame->Bind( wxEVT_CHAR_HOOK, &DOCUMENT_AGENT::onFrameCharHook, this );
    m_frame->Bind( wxEVT_MENU, &DOCUMENT_AGENT::onOpenRequest, this, ID_OPEN_FIRST, ID_OPEN_LAST );

    // Bound after KiCad's own handler, so asked before it.
    m_frame->Bind( wxEVT_CLOSE_WINDOW, &DOCUMENT_AGENT::onFrameClose, this );
    EMBED::NoteCloseButtons();

    // KiCad runs its shortcuts from the drawing, which gets a key before the frame does;
    // the one shortcut the shell does in its own way is taken there.
    if( m_document == DOCUMENT::PCB || m_document == DOCUMENT::VIEW3D )
    {
        if( wxAuiManager* manager = wxAuiManager::GetManager( m_frame ) )
            m_canvas = manager->GetPane( wxS( "DrawFrame" ) ).window;

        if( m_canvas )
            m_canvas->Bind( wxEVT_CHAR_HOOK, &DOCUMENT_AGENT::onCanvasCharHook, this );
    }
    m_frame->Bind( wxEVT_MENU, &DOCUMENT_AGENT::onUnitsRequest, this, ID_UNITS_FIRST,
                   ID_UNITS_LAST );

    if( m_hosted )
    {
        // The first document frame of the process brings the workspace window with it.
        if( !findHost() )
            new HOST_FRAME( m_frame );

        // Placed in the workspace before it is ever shown, the frame never appears as a
        // window of its own.
        wxWindow* place = m_document == DOCUMENT::VIEW3D && view3dInPlace() ? findView3dPlace()
                                                                            : nullptr;

        if( place )
        {
            // The 3D viewer was asked for in the PCB tab: only its picture, there.
            setView3dChrome( m_frame, false );
            showView3dPlace( true );
            EMBED::PrepareContainer( place, Theme().surface );
            EMBED::Attach( m_frame, place );
        }
        else
        {
            if( m_document == DOCUMENT::VIEW3D )
                wxUnsetEnv( VIEW3D_IN_PLACE_VARIABLE );

            EMBED::Attach( m_frame, findContainer() );
        }

        m_frame->Bind( wxEVT_SHOW, &DOCUMENT_AGENT::onFrameShowHosted, this );
    }
    else
    {
        startQuietPeriod( JOIN_QUIET_MS );

        m_frame->Bind( wxEVT_MOVE, &DOCUMENT_AGENT::onFrameMove, this );
        m_frame->Bind( wxEVT_SIZE, &DOCUMENT_AGENT::onFrameSize, this );
        m_frame->Bind( wxEVT_MAXIMIZE, &DOCUMENT_AGENT::onFrameMaximize, this );
        m_frame->Bind( wxEVT_SHOW, &DOCUMENT_AGENT::onFrameShowStacked, this );
        m_frame->Bind( wxEVT_ICONIZE, &DOCUMENT_AGENT::onFrameIconize, this );
        m_frame->Bind( wxEVT_ACTIVATE, &DOCUMENT_AGENT::onFrameActivate, this );
    }
}


DOCUMENT_AGENT::~DOCUMENT_AGENT()
{
    m_pollTimer.Stop();
    m_syncTimer.Stop();
    m_joinTimer.Stop();

    // The 3D viewer goes: the PCB tab shows the 2D board again.
    if( m_document == DOCUMENT::VIEW3D && view3dInPlace() )
    {
        wxUnsetEnv( VIEW3D_IN_PLACE_VARIABLE );
        wxUnsetEnv( VIEW3D_PANES_VARIABLE );
        showView3dPlace( false );
    }

    if( m_canvas )
        m_canvas->Unbind( wxEVT_CHAR_HOOK, &DOCUMENT_AGENT::onCanvasCharHook, this );

    m_frame->Unbind( wxEVT_CLOSE_WINDOW, &DOCUMENT_AGENT::onFrameClose, this );
    m_frame->Unbind( wxEVT_CHAR_HOOK, &DOCUMENT_AGENT::onFrameCharHook, this );
    m_frame->Unbind( wxEVT_MENU, &DOCUMENT_AGENT::onUnitsRequest, this, ID_UNITS_FIRST,
                     ID_UNITS_LAST );
    m_frame->Unbind( wxEVT_MENU, &DOCUMENT_AGENT::onOpenRequest, this, ID_OPEN_FIRST,
                     ID_OPEN_LAST );

    if( m_hosted )
    {
        m_frame->Unbind( wxEVT_SHOW, &DOCUMENT_AGENT::onFrameShowHosted, this );
    }
    else
    {
        m_frame->Unbind( wxEVT_MOVE, &DOCUMENT_AGENT::onFrameMove, this );
        m_frame->Unbind( wxEVT_SIZE, &DOCUMENT_AGENT::onFrameSize, this );
        m_frame->Unbind( wxEVT_MAXIMIZE, &DOCUMENT_AGENT::onFrameMaximize, this );
        m_frame->Unbind( wxEVT_SHOW, &DOCUMENT_AGENT::onFrameShowStacked, this );
        m_frame->Unbind( wxEVT_ICONIZE, &DOCUMENT_AGENT::onFrameIconize, this );
        m_frame->Unbind( wxEVT_ACTIVATE, &DOCUMENT_AGENT::onFrameActivate, this );
    }
}


// --- requests ---------------------------------------------------------------------------

void DOCUMENT_AGENT::onOpenRequest( wxCommandEvent& aEvent )
{
    TOOL_MANAGER* toolManager = m_frame->GetToolManager();

    for( const DOCUMENT_INFO& info : documentTable() )
    {
        if( info.openRequestId != aEvent.GetId() || info.opener != m_document )
            continue;

        // The frame's own action creates the other frame, loads its document and shows it.
        if( toolManager && info.openAction )
            toolManager->RunAction( std::string( info.openAction ) );

        return;
    }

    aEvent.Skip();
}


void DOCUMENT_AGENT::onUnitsRequest( wxCommandEvent& aEvent )
{
    TOOL_MANAGER* toolManager = m_frame->GetToolManager();
    const char*   action = unitsActionFor( aEvent.GetId() );

    if( toolManager && action )
        toolManager->RunAction( std::string( action ) );
}


void DOCUMENT_AGENT::handlePendingRequests()
{
    wxString pending;

    if( !wxGetEnv( PENDING_OPEN_VARIABLE, &pending ) || pending.IsEmpty() )
        return;

    if( !m_frame->IsShown() || !mainLoopIdle() )
        return;

    for( const DOCUMENT_INFO& info : documentTable() )
    {
        if( info.key == pending && info.opener == m_document && info.openRequestId != 0 )
        {
            wxUnsetEnv( PENDING_OPEN_VARIABLE );

            wxCommandEvent request( wxEVT_MENU, info.openRequestId );
            m_frame->GetEventHandler()->AddPendingEvent( request );
            return;
        }
    }
}


void DOCUMENT_AGENT::autoOpenBoard()
{
    if( m_document != DOCUMENT::PROJECT || !m_autoOpenBoard || !mainLoopIdle() )
        return;

    wxString project = m_frame->Prj().GetProjectFullName();

    if( project == m_lastProject )
        return;

    m_lastProject = project;

    if( project.IsEmpty() )
        return;

    // The program was started with a schematic (a double-click on one in the file
    // browser, or a program that opens one): go to the schematic.
    static bool startingUp = true;
    bool        schematicAsked = false;

    if( startingUp && wxTheApp )
    {
        for( int index = 1; index < wxTheApp->argc; ++index )
        {
            if( wxFileName( wxTheApp->argv[index] ).GetExt().IsSameAs( wxS( "kicad_sch" ), false ) )
                schematicAsked = true;
        }
    }

    startingUp = false;

    wxFileName schematic( project );
    schematic.SetExt( wxS( "kicad_sch" ) );

    wxFileName board( project );
    board.SetExt( wxS( "kicad_pcb" ) );

    m_restoreQueue.clear();
    m_restoreFront.reset();
    m_restoreAsked.reset();
    m_missingTicks.clear();

    SESSION session;

    if( schematicAsked && schematic.FileExists() )
    {
        activateDocument( m_frame, DOCUMENT::SCHEMATIC );
    }
    else if( loadSession( project, session ) )
    {
        // The project has been open in KiStudio before: as it was left, the documents
        // that were open in the order of their tabs, then the one that was in front.
        // KiCad may reopen some itself (its "remember open files"); those are skipped.
        m_restoreQueue = session.open;
        m_restoreFront = session.front;
        m_restoreUntil = wxGetLocalTimeMillis() + 120000;
        continueRestore();
    }
    else if( board.FileExists() )
    {
        // First time: straight to the board, if it has one.
        activateDocument( m_frame, DOCUMENT::PCB );
    }
}


/// Open the next document of the session that is being restored, one at a time: each
/// is opened by the frame that opens it, and some by the one opened before.
void DOCUMENT_AGENT::continueRestore()
{
    if( m_restoreQueue.empty() && !m_restoreFront )
        return;

    if( !mainLoopIdle() )
        return;

    const wxLongLong now = wxGetLocalTimeMillis();

    if( now > m_restoreUntil )
    {
        m_restoreQueue.clear();
        m_restoreFront.reset();
        return;
    }

    while( !m_restoreQueue.empty() )
    {
        const DOCUMENT next = m_restoreQueue.front();
        const bool     open = isOpen( findFrame( next ) )
                          && !( next == DOCUMENT::VIEW3D && view3dInPlace() );

        if( open )
        {
            m_restoreQueue.erase( m_restoreQueue.begin() );
            m_restoreAsked.reset();
            continue;
        }

        // Asked and still coming (an editor loads its file first): wait for it, though
        // not for ever.
        if( m_restoreAsked == next && now - m_restoreAskedAt < 30000 )
            return;

        if( m_restoreAsked == next )
        {
            m_restoreQueue.erase( m_restoreQueue.begin() );
            m_restoreAsked.reset();
            continue;
        }

        m_restoreAsked = next;
        m_restoreAskedAt = now;
        activateDocument( m_frame, next );
        return;
    }

    // All open: the document that was in front comes to the front again.
    if( m_restoreFront )
    {
        const DOCUMENT front = *m_restoreFront;

        m_restoreFront.reset();

        if( front == DOCUMENT::PROJECT || isOpen( findFrame( front ) ) )
            activateDocument( m_frame, front );
    }
}


/// Keep the project's session up to date: the documents open now and the one in front.
/// A document that closes is forgotten only once it has stayed closed for a while with the
/// project still loaded, so that closing the project or the program, which closes all
/// documents, does not empty the session.
void DOCUMENT_AGENT::recordSession()
{
    if( m_document != DOCUMENT::PROJECT || !m_autoOpenBoard || !mainLoopIdle() )
        return;

    const wxString project = m_frame->Prj().GetProjectFullName();

    // Not while the session is still being opened again, nor for another project.
    if( project.IsEmpty() || project != m_lastProject || !m_restoreQueue.empty() || m_restoreFront )
        return;

    SESSION now = currentSession();
    SESSION stored;
    const bool known = loadSession( project, stored );

    // Remembered documents that are not open now: kept until they have been closed for
    // three checks in a row.
    std::vector<DOCUMENT> keep;

    for( DOCUMENT document : stored.open )
    {
        if( std::find( now.open.begin(), now.open.end(), document ) != now.open.end() )
        {
            m_missingTicks.erase( document );
            continue;
        }

        if( ++m_missingTicks[document] < 3 )
            keep.push_back( document );
    }

    SESSION merged;

    for( const DOCUMENT_INFO& info : documentTable() )
    {
        const bool open = std::find( now.open.begin(), now.open.end(), info.document ) != now.open.end();
        const bool kept = std::find( keep.begin(), keep.end(), info.document ) != keep.end();

        if( open || kept )
            merged.open.push_back( info.document );
    }

    merged.front = now.front ? now.front : stored.front;

    if( !known || merged.open != stored.open || merged.front != stored.front )
        saveSession( project, merged );
}


void DOCUMENT_AGENT::onPollTimer( wxTimerEvent& aEvent )
{
    handlePendingRequests();
    autoOpenBoard();
    continueRestore();
    recordSession();

    // As a picture in the PCB tab the 3D viewer has no tabs of its own.
    if( !( m_document == DOCUMENT::VIEW3D && view3dInPlace() ) )
        ensureFrameTabs( m_frame );
}


void DOCUMENT_AGENT::onFrameCharHook( wxKeyEvent& aEvent )
{
    // KiCad's shortcut for the 3D viewer (Alt+3 unless it has been changed) switches the
    // PCB tab between the 2D board and the board in 3D.
    if( ( m_document == DOCUMENT::PCB || ( m_document == DOCUMENT::VIEW3D && view3dInPlace() ) )
        && findView3dPlace() && isShortcutOf( aEvent, m_frame, SHOW_3D_ACTION ) )
    {
        if( m_document == DOCUMENT::PCB )
            showBoardIn3d( m_frame );
        else
            toggleView3dInPlace( m_frame );

        return;
    }

    // Ctrl+Alt+1 / 2 / 3 / 4 switch to the Project, Schematic, PCB and 3D View tabs, the
    // digits after them to the tools.
    if( aEvent.ControlDown() && aEvent.AltDown() && !aEvent.ShiftDown() )
    {
        if( std::optional<DOCUMENT> document = documentForDigit( aEvent.GetKeyCode() ) )
        {
            activateDocument( m_frame, *document );
            return;
        }
    }

    aEvent.Skip();
}


void DOCUMENT_AGENT::onCanvasCharHook( wxKeyEvent& aEvent )
{
    // KiCad's shortcut for the 3D viewer, before KiCad runs it; see onFrameCharHook.
    if( ( m_document == DOCUMENT::PCB || view3dInPlace() ) && findView3dPlace()
        && isShortcutOf( aEvent, m_frame, SHOW_3D_ACTION ) )
    {
        if( m_document == DOCUMENT::PCB )
            showBoardIn3d( m_frame );
        else
            toggleView3dInPlace( m_frame );

        return;
    }

    aEvent.Skip();
}


/// The frame is about to close.  KiCad closes frames itself (with the project, with the
/// workspace); the user is asked where it is the user who closes one.
void DOCUMENT_AGENT::onFrameClose( wxCloseEvent& aEvent )
{
    aEvent.Skip();

    // The PCB editor saves the arrangement of its panes as it closes: with the 2D board
    // showing, not the board in 3D.
    if( m_document == DOCUMENT::PCB )
        showView3dPlace( false );

    wxString confirmed;

    if( !aEvent.CanVeto()
        || ( wxGetEnv( CLOSE_CONFIRMED_VARIABLE, &confirmed ) && confirmed == wxS( "1" ) ) )
    {
        return;
    }

    wxString question;

    if( m_document == DOCUMENT::PROJECT )
    {
        // The project manager is closed by Quit, from any editor's menu or by its
        // shortcut, and everything with it.  With unsaved changes KiCad asks itself.
        if( anyUnsavedChanges() )
            return;

        question = closeWorkspaceQuestion();
    }
    else if( EMBED::CloseButtonPressed( m_frame ) )
    {
        // The close button of a document's own window (a detached one).
        if( hasUnsavedChanges( m_frame ) )
            return;

        question = closeDocumentQuestion( m_document );
    }
    else
    {
        return;
    }

    // A second request while the question is up is not another question.
    bool goAhead = false;

    if( !m_askingToClose )
    {
        // Asked from the workspace window when the frame is a tab of it: a question of
        // the frame's own would bring its tab to the front.
        wxTopLevelWindow* host = findHost();
        wxWindow*         parent = host && !isUndocked( m_document ) ? host : m_frame;

        m_askingToClose = true;
        goAhead = confirmClose( parent, question );
        m_askingToClose = false;
    }

    if( !goAhead )
    {
        aEvent.Veto();
        aEvent.Skip( false );
    }
}


// --- hosted frames ----------------------------------------------------------------------

void DOCUMENT_AGENT::onFrameShowHosted( wxShowEvent& aEvent )
{
    // The 3D viewer in the PCB tab: it has just been created for that.
    if( m_document == DOCUMENT::VIEW3D && view3dInPlace() )
    {
        if( aEvent.IsShown() )
        {
            enterView3dPlace( m_frame );
            CallAfter( [this]() { EMBED::Focus( m_frame ); } );
        }

        aEvent.Skip();
        return;
    }

    wxTopLevelWindow* host = findHost();
    wxWindow*         container = findContainer();

    if( aEvent.IsShown() && host && container && !isUndocked( m_document ) )
    {
        if( !EMBED::IsAttached( m_frame, container ) )
            EMBED::Attach( m_frame, container );

        EMBED::Fit( m_frame, container, true );

        if( !host->IsShown() )
            host->Show();

        // A document that has just been opened is the one the user wants to see.
        raiseDocument( m_frame );
        CallAfter( [this]() { EMBED::Focus( m_frame ); } );
    }

    aEvent.Skip();
}


// --- stacked frames ---------------------------------------------------------------------

void DOCUMENT_AGENT::joinStack()
{
    if( !m_frame->IsShown() || m_frame->IsIconized() || isUndocked( m_document ) )
        return;

    debugNote( "join stack", m_frame );

    // Join at the size of the stack's largest member, so that a small project manager
    // window does not shrink the editors, and maximise everything if anything is maximised.
    wxTopLevelWindow* largest = m_frame;
    bool              anyMaximized = m_frame->IsMaximized();
    long              largestArea = (long) m_frame->GetRect().width * m_frame->GetRect().height;

    for( const DOCUMENT_INFO& info : documentTable() )
    {
        wxTopLevelWindow* sibling = dockedFrame( info.document );

        if( !sibling || sibling == m_frame || sibling->IsIconized() )
            continue;

        anyMaximized = anyMaximized || sibling->IsMaximized();

        long area = (long) sibling->GetRect().width * sibling->GetRect().height;

        if( area > largestArea )
        {
            largest = sibling;
            largestArea = area;
        }
    }

    for( const DOCUMENT_INFO& info : documentTable() )
    {
        wxTopLevelWindow* sibling = dockedFrame( info.document );

        if( !sibling || sibling->IsIconized() )
            continue;

        if( anyMaximized )
        {
            if( !sibling->IsMaximized() )
                sibling->Maximize( true );
        }
        else
        {
            copyGeometry( largest, sibling );
        }
    }
}


void DOCUMENT_AGENT::pushGeometryToStack()
{
    // The user moved or resized this frame: bring the frames stacked under it along.
    if( !m_frame->IsShown() || m_frame->IsIconized() || !userGeometryChange() )
    {
        m_syncRetries = 0;
        return;
    }

    bool settled = true;

    for( const DOCUMENT_INFO& info : documentTable() )
    {
        wxTopLevelWindow* sibling = dockedFrame( info.document );

        if( !sibling || sibling == m_frame || sibling->IsIconized() )
            continue;

        if( sibling->IsMaximized() != m_frame->IsMaximized()
            || ( !m_frame->IsMaximized() && sibling->GetRect() != m_frame->GetRect() ) )
        {
            settled = false;
            copyGeometry( m_frame, sibling );
        }
    }

    // Leaving the maximised state is asynchronous on some platforms, so check again
    // shortly; give up after a few rounds if a window manager refuses the geometry.
    if( !settled && m_syncRetries < MAX_SYNC_RETRIES )
    {
        ++m_syncRetries;
        m_syncTimer.StartOnce( GEOMETRY_SYNC_DELAY_MS * 2 );
    }
    else
    {
        m_syncRetries = 0;
    }
}


void DOCUMENT_AGENT::startQuietPeriod( int aMilliseconds )
{
    wxLongLong until = wxGetLocalTimeMillis() + aMilliseconds;

    if( until > m_quietUntil )
        m_quietUntil = until;
}


bool DOCUMENT_AGENT::userGeometryChange() const
{
    return m_frame->IsActive() && !isUndocked( m_document )
           && wxGetLocalTimeMillis() > m_quietUntil;
}


void DOCUMENT_AGENT::onSyncTimer( wxTimerEvent& aEvent )
{
    pushGeometryToStack();
}


void DOCUMENT_AGENT::onJoinTimer( wxTimerEvent& aEvent )
{
    joinStack();

    if( --m_joinPasses > 0 )
        m_joinTimer.StartOnce( JOIN_DELAY_MS );
}


void DOCUMENT_AGENT::onFrameMove( wxMoveEvent& aEvent )
{
    if( userGeometryChange() )
        m_syncTimer.StartOnce( GEOMETRY_SYNC_DELAY_MS );

    aEvent.Skip();
}


void DOCUMENT_AGENT::onFrameSize( wxSizeEvent& aEvent )
{
    if( userGeometryChange() )
        m_syncTimer.StartOnce( GEOMETRY_SYNC_DELAY_MS );

    aEvent.Skip();
}


void DOCUMENT_AGENT::onFrameMaximize( wxMaximizeEvent& aEvent )
{
    if( userGeometryChange() )
        m_syncTimer.StartOnce( GEOMETRY_SYNC_DELAY_MS );

    aEvent.Skip();
}


void DOCUMENT_AGENT::onFrameShowStacked( wxShowEvent& aEvent )
{
    // A frame that has just been opened takes its place in the stack, once KiCad has
    // finished restoring the frame's own saved window state.
    if( aEvent.IsShown() )
    {
        startQuietPeriod( JOIN_QUIET_MS );
        m_joinPasses = JOIN_PASSES;
        m_joinTimer.StartOnce( JOIN_DELAY_MS );
    }

    aEvent.Skip();
}


void DOCUMENT_AGENT::onFrameIconize( wxIconizeEvent& aEvent )
{
    const bool iconized = aEvent.IsIconized();

    if( !isUndocked( m_document ) )
    {
        // Minimising or restoring one frame of the stack does the same to the others.
        for( const DOCUMENT_INFO& info : documentTable() )
        {
            wxTopLevelWindow* sibling = dockedFrame( info.document );

            if( sibling && sibling != m_frame && sibling->IsIconized() != iconized )
                sibling->Iconize( iconized );
        }

        wxString activeKey;

        if( !iconized && wxGetEnv( ACTIVE_DOCUMENT_VARIABLE, &activeKey )
            && activeKey == documentInfo( m_document ).key )
        {
            // The document the user was working in ends up on top again.
            CallAfter( [this]() { m_frame->Raise(); } );
        }
    }

    aEvent.Skip();
}


void DOCUMENT_AGENT::onFrameActivate( wxActivateEvent& aEvent )
{
    if( aEvent.GetActive() )
    {
        wxSetEnv( ACTIVE_DOCUMENT_VARIABLE, documentInfo( m_document ).key );
        startQuietPeriod( ACTIVATE_QUIET_MS );
    }

    aEvent.Skip();
}


// ---------------------------------------------------------------------------------------
// PROJECT_BROWSER
// ---------------------------------------------------------------------------------------

/// Start a program without waiting for it; the arguments are passed as they are.
bool runDetached( const std::vector<wxString>& aArguments )
{
#if defined( _WIN32 )
    // Windows takes its arguments as wide strings; 8-bit ones would go through the code
    // page and lose the characters it does not have.
    std::vector<const wchar_t*> wideArguments;

    for( const wxString& argument : aArguments )
        wideArguments.push_back( argument.wc_str() );

    wideArguments.push_back( nullptr );

    return wxExecute( wideArguments.data(), wxEXEC_ASYNC ) != 0;
#endif

    std::vector<wxCharBuffer> buffers;
    std::vector<const char*>  arguments;

    for( const wxString& argument : aArguments )
        buffers.push_back( argument.utf8_str() );

    for( const wxCharBuffer& buffer : buffers )
        arguments.push_back( buffer.data() );

    arguments.push_back( nullptr );

    return wxExecute( arguments.data(), wxEXEC_ASYNC ) != 0;
}


/// The name Windows knows a file of this Linux system by, for programs started under WSL.
wxString windowsPathOf( const wxString& aPath, const wxString& aDistribution )
{
    wxString path;

    // Windows drives are mounted as /mnt/c, /mnt/d ...
    if( aPath.StartsWith( wxS( "/mnt/" ) ) && aPath.length() >= 6 && wxIsalpha( aPath[5] )
        && ( aPath.length() == 6 || aPath[6] == '/' ) )
    {
        path = wxString( aPath[5] ).Upper() + wxS( ":" ) + aPath.Mid( 6 );

        if( path.length() == 2 )
            path += wxS( "/" );
    }
    else
    {
        path = wxS( "//wsl.localhost/" ) + aDistribution + aPath;
    }

    path.Replace( wxS( "/" ), wxS( "\\" ) );
    return path;
}


/**
 * Open the desktop's file browser at a file (or at a folder).
 *
 * Under WSL the desktop is Windows, so that is its Explorer, with the file selected.  On a
 * Linux desktop the file manager is asked to show the file through the freedesktop
 * interface; one that does not offer it opens the folder.
 */
void showInFileBrowser( const wxString& aPath )
{
    const bool     isFolder = wxDirExists( aPath );
    const wxString folder = isFolder ? aPath : wxFileName( aPath ).GetPath();

#if defined( _WIN32 )
    // Explorer, with the file selected.  It wants the name with backslashes, and the
    // quotes around the name only, which is why this is one command line.
    wxString native = aPath;
    native.Replace( wxS( "/" ), wxS( "\\" ) );

    if( wxExecute( isFolder ? wxS( "explorer.exe \"" ) + native + wxS( "\"" )
                            : wxS( "explorer.exe /select,\"" ) + native + wxS( "\"" ),
                   wxEXEC_ASYNC ) != 0 )
    {
        return;
    }
#endif

    wxString       distribution;
    const wxString explorer = wxS( "/mnt/c/Windows/explorer.exe" );

    if( wxGetEnv( wxS( "WSL_DISTRO_NAME" ), &distribution ) && wxFileExists( explorer ) )
    {
        const wxString target = windowsPathOf( aPath, distribution );

        if( runDetached( { explorer, isFolder ? target : wxS( "/select," ) + target } ) )
            return;
    }

#if defined( __WXGTK__ )
    wxArrayString output;
    wxArrayString errors;
    wxString      request = wxS( "dbus-send --session --print-reply --reply-timeout=2000 "
                                 "--dest=org.freedesktop.FileManager1 "
                                 "/org/freedesktop/FileManager1 "
                                 "org.freedesktop.FileManager1." );

    request += isFolder ? wxS( "ShowFolders" ) : wxS( "ShowItems" );
    request += wxS( " array:string:\"" ) + wxFileSystem::FileNameToURL( wxFileName( aPath ) )
               + wxS( "\" string:\"\"" );

    if( wxExecute( request, output, errors, wxEXEC_SYNC | wxEXEC_NODISABLE ) == 0 )
        return;
#endif

    wxLaunchDefaultApplication( folder );
}


/// The first of the given programs that is on the PATH (or exists, for a full path).
wxString firstProgram( const std::vector<wxString>& aNames )
{
    wxPathList path;
    path.AddEnvList( wxS( "PATH" ) );

    for( const wxString& name : aNames )
    {
        if( name.StartsWith( wxS( "/" ) ) )
        {
            if( wxFileExists( name ) )
                return name;

            continue;
        }

        const wxString found = path.FindAbsoluteValidPath( name );

        if( !found.IsEmpty() )
            return found;
    }

    return wxEmptyString;
}


/// A word of a shell command, quoted so that the shell takes it as it is.
wxString shellQuoted( const wxString& aWord )
{
    wxString quoted = aWord;
    quoted.Replace( wxS( "'" ), wxS( "'\\''" ) );
    return wxS( "'" ) + quoted + wxS( "'" );
}


/**
 * Open a terminal with a command shell for the project: it starts in the project's folder
 * and has this KiCad's programs (kicad-cli among them) on its PATH, with the library
 * settings this KiCad runs with.  It is what "KiCad Command Prompt" is on Windows.
 *
 * Under WSL the terminal is Windows Terminal (or a console window) running a shell of
 * this Linux system; on a Linux desktop it is the desktop's terminal emulator.
 */
void openCommandShell( EDA_BASE_FRAME* aFrame )
{
    wxString folder = aFrame->Prj().GetProjectPath();

    if( folder.IsEmpty() || !wxDirExists( folder ) )
        folder = wxGetHomeDir();

    const wxString programs = wxFileName( wxStandardPaths::Get().GetExecutablePath() ).GetPath();

#if defined( _WIN32 )
    // A Command Prompt in the project's folder, with this KiCad's programs first on its
    // PATH.  cmd.exe takes off the outermost pair of quotes of what follows /k.
    wxString prompt = wxS( "cmd.exe /k \"cd /d \"" ) + folder + wxS( "\" && set \"PATH=" ) + programs
                      + wxS( ";%PATH%\" && echo KiCad command shell: kicad-cli and the KiCad "
                             "programs are on the PATH.\"" );

    if( wxExecute( prompt, wxEXEC_ASYNC | wxEXEC_SHOW_CONSOLE ) == 0 )
        aFrame->ShowInfoBarError( _( "The command shell could not be started." ) );

    return;
#endif

    // The shell reads its usual start-up file and then these additions.
    wxString       setup = wxS( "[ -f ~/.bashrc ] && . ~/.bashrc\n" );

    setup += wxS( "export PATH=" ) + shellQuoted( programs ) + wxS( ":\"$PATH\"\n" );

    wxEnvVariableHashMap environment;
    wxGetEnvMap( &environment );

    for( const auto& [name, value] : environment )
    {
        if( name == wxS( "LD_LIBRARY_PATH" ) || name.StartsWith( wxS( "KICAD" ) ) )
            setup += wxS( "export " ) + name + wxS( "=" ) + shellQuoted( value ) + wxS( "\n" );
    }

    setup += wxS( "cd " ) + shellQuoted( folder ) + wxS( "\n" );
    setup += wxS( "echo 'KiCad command shell: kicad-cli and the KiCad programs are on the PATH.'\n" );

    wxFileName setupFile( wxStandardPaths::Get().GetTempDir(),
                          wxString::Format( wxS( "kistudio-shell-%lu.rc" ), wxGetProcessId() ) );
    wxFFile    file( setupFile.GetFullPath(), wxS( "w" ) );

    if( !file.IsOpened() || !file.Write( setup ) )
    {
        aFrame->ShowInfoBarError( _( "The command shell could not be prepared." ) );
        return;
    }

    file.Close();

    const std::vector<wxString> shell = { wxS( "bash" ), wxS( "--rcfile" ),
                                          setupFile.GetFullPath() };
    std::vector<wxString>       command;
    wxString                    distribution;

    if( wxGetEnv( wxS( "WSL_DISTRO_NAME" ), &distribution ) )
    {
        // The desktop is Windows: its terminal, running a shell of this system.
        const wxString wsl = firstProgram( { wxS( "wsl.exe" ), wxS( "/mnt/c/Windows/System32/wsl.exe" ) } );
        const wxString terminal = firstProgram( { wxS( "wt.exe" ) } );
        const wxString console = firstProgram( { wxS( "cmd.exe" ),
                                                 wxS( "/mnt/c/Windows/System32/cmd.exe" ) } );

        if( !wsl.IsEmpty() && !terminal.IsEmpty() )
            command = { terminal, wxS( "wsl.exe" ), wxS( "-d" ), distribution, wxS( "--" ) };
        else if( !wsl.IsEmpty() && !console.IsEmpty() )
            command = { console, wxS( "/c" ), wxS( "start" ), wxS( "wsl.exe" ), wxS( "-d" ),
                        distribution, wxS( "--" ) };
    }

    if( command.empty() )
    {
        // Each terminal has its own way of being given a command.
        const std::vector<std::pair<wxString, wxString>> terminals = {
            { wxS( "x-terminal-emulator" ), wxS( "-e" ) }, { wxS( "gnome-terminal" ), wxS( "--" ) },
            { wxS( "konsole" ), wxS( "-e" ) },             { wxS( "xfce4-terminal" ), wxS( "-x" ) },
            { wxS( "kitty" ), wxEmptyString },             { wxS( "alacritty" ), wxS( "-e" ) },
            { wxS( "xterm" ), wxS( "-e" ) }
        };

        for( const auto& [name, option] : terminals )
        {
            const wxString terminal = firstProgram( { name } );

            if( terminal.IsEmpty() )
                continue;

            command = { terminal };

            if( !option.IsEmpty() )
                command.push_back( option );

            break;
        }
    }

    if( command.empty() )
    {
        aFrame->ShowInfoBarError( _( "No terminal program was found to open a command shell in." ) );
        return;
    }

    command.insert( command.end(), shell.begin(), shell.end() );

    if( !runDetached( command ) )
        aFrame->ShowInfoBarError( _( "The command shell could not be started." ) );
}


/// A Projects pane for the editor frames: the files of the open project as a tree.
class PROJECT_BROWSER : public wxPanel
{
public:
    PROJECT_BROWSER( EDA_BASE_FRAME* aFrame, std::function<void( DOCUMENT )> aActivate );
    ~PROJECT_BROWSER() override;

private:
    void refresh();
    bool openItem( const wxString& aPath );
    void onRefreshTimer( wxTimerEvent& aEvent );
    void onItemActivated( wxTreeEvent& aEvent );
    void onItemMenu( wxTreeEvent& aEvent );

    EDA_BASE_FRAME*                 m_frame;
    std::function<void( DOCUMENT )> m_activate;
    wxTreeCtrl*                     m_tree;
    wxTimer                         m_refreshTimer;
    wxString                        m_signature;
};
} // namespace

namespace
{
enum BROWSER_ICON
{
    ICON_PROJECT = 0,
    ICON_SCHEMATIC,
    ICON_BOARD,
    ICON_VIEW3D,
    ICON_FOLDER,
    ICON_FILE
};


/// Schematics first, then boards, then everything else; alphabetical inside each group.
int browserRank( const wxString& aName )
{
    if( aName.EndsWith( wxS( ".kicad_sch" ) ) )
        return 0;

    if( aName.EndsWith( wxS( ".kicad_pcb" ) ) )
        return 1;

    return 2;
}


/// A file the Gerber viewer shows: Gerber files by their usual extensions (.gbr, and the
/// older .gtl, .gbs, .gm1 and so on), job files and drill files.
bool isGerberFile( const wxString& aPath )
{
    const wxString extension = wxFileName( aPath ).GetExt().Lower();

    if( extension == wxS( "gbr" ) || extension == wxS( "gbrjob" ) || extension == wxS( "drl" )
        || extension == wxS( "nc" ) || extension == wxS( "xnc" ) )
    {
        return true;
    }

    // Protel style: g, then the layer (t, b, a digit, m, k ...), then what is on it.
    return extension.length() == 3 && extension[0] == 'g'
           && wxString( wxS( "tbpm0123456789k" ) ).Find( extension[1] ) != wxNOT_FOUND
           && wxString( wxS( "lsopa0123456789trkd" ) ).Find( extension[2] ) != wxNOT_FOUND;
}


// --- Open File (project manager's Home page) ---------------------------------------------

/// Run an action of the project manager that is given a file: KiCad's own way of loading a
/// project or of starting a tool with a file.  False when the action is not there.
bool runWithFile( EDA_BASE_FRAME* aManager, const char* aActionName, const wxString& aPath )
{
    TOOL_MANAGER*      toolManager = aManager ? aManager->GetToolManager() : nullptr;
    ACTION_MANAGER*    actions = toolManager ? toolManager->GetActionManager() : nullptr;
    const TOOL_ACTION* action = actions ? actions->FindAction( aActionName ) : nullptr;

    if( !action )
        return false;

    // The action reads the name while it runs, and RunAction runs it now.
    wxString path = aPath;

    toolManager->RunAction( *action, &path );
    return true;
}


bool sameFile( const wxString& aFirst, const wxString& aSecond )
{
    return !aFirst.IsEmpty() && !aSecond.IsEmpty()
           && wxFileName( aFirst ).SameAs( wxFileName( aSecond ) );
}


/// Is the file in the folder, or in a folder below it?
bool isInFolder( const wxFileName& aFile, const wxString& aFolder )
{
    if( aFolder.IsEmpty() )
        return false;

    wxString folder = wxFileName::DirName( aFolder ).GetPath( wxPATH_GET_SEPARATOR );
    wxString path = aFile.GetPath( wxPATH_GET_SEPARATOR );

#ifdef __WXMSW__
    folder.MakeLower();
    path.MakeLower();
#endif

    return path.StartsWith( folder );
}


/// The project next to a schematic or a board: the one of the same name, or else the one
/// project in its folder.  False when there is no such project.
bool projectNextTo( const wxFileName& aFile, wxFileName& aProject )
{
    wxFileName project( aFile );

    project.MakeAbsolute();
    project.SetExt( wxS( "kicad_pro" ) );

    if( project.FileExists() )
    {
        aProject = project;
        return true;
    }

    wxArrayString projects;

    wxDir::GetAllFiles( project.GetPath(), &projects, wxS( "*.kicad_pro" ), wxDIR_FILES );

    if( projects.size() != 1 )
        return false;

    aProject = wxFileName( projects[0] );
    return true;
}


/// The project a schematic or a board belongs to: the project of the same name next to it;
/// else the open project when the file is in its folder or below (a sheet with a name of
/// its own; a folder can hold several projects); else the one project in its folder.  A
/// file whose project is not found keeps its own extension.
wxFileName projectOfFile( EDA_BASE_FRAME* aManager, const wxFileName& aFile )
{
    wxFileName project( aFile );
    project.SetExt( wxS( "kicad_pro" ) );

    if( project.FileExists() )
        return project;

    const wxFileName openProject( aManager->Prj().GetProjectFullName() );

    if( openProject.FileExists() && isInFolder( aFile, openProject.GetPath() ) )
        return openProject;

    if( projectNextTo( aFile, project ) )
        return project;

    return aFile;
}


/// A schematic or a board that belongs to no project.  The workspace shows one only as a
/// document of its project, so the user is offered a project next to it, named after it,
/// or the file in an editor window of its own as KiCad opens it.  Returns the new project
/// file, or an invalid name; aSeparate tells whether the user chose the separate window.
wxFileName offerProject( wxWindow* aParent, const wxFileName& aFile, bool& aSeparate )
{
    wxFileName project( aFile );
    project.SetExt( wxS( "kicad_pro" ) );
    aSeparate = false;

    wxMessageDialog question( aParent,
                              wxString::Format( _( "'%s' does not belong to a KiCad project." ),
                                                aFile.GetFullName() ),
                              _( "Open File" ), wxYES_NO | wxCANCEL | wxICON_QUESTION );

    question.SetExtendedMessage( wxString::Format(
            _( "KiStudio shows a schematic or a board as a tab of its project. It can create "
               "the project '%s' next to the file, or open the file in a separate editor "
               "window, as KiCad does." ),
            project.GetFullName() ) );

    question.SetYesNoCancelLabels( _( "Create Project" ), _( "Separate Window" ), _( "Cancel" ) );

    switch( question.ShowModal() )
    {
    case wxID_YES:
        break;

    case wxID_NO:
        aSeparate = true;
        return wxFileName();

    default:
        return wxFileName();
    }

    if( !project.IsDirWritable() )
    {
        DisplayErrorMessage( aParent, wxString::Format( _( "The folder '%s' cannot be written to." ),
                                                        project.GetPath() ) );
        return wxFileName();
    }

    // What KiCad writes itself when it has no project template: an empty project, which
    // takes KiCad's defaults and is completed when the project is saved.
    wxFFile file( project.GetFullPath(), wxS( "wb" ) );

    if( !file.IsOpened() || !file.Write( wxS( "{\n}\n" ) ) || !file.Close() )
    {
        DisplayErrorMessage( aParent, wxString::Format( _( "The project '%s' could not be created." ),
                                                        project.GetFullPath() ) );
        return wxFileName();
    }

    return project;
}


/// Open a file in the workspace, as a tab: a project is loaded; a schematic or a board is
/// shown in its project, which is loaded first when another one is open; a drawing sheet
/// or a Gerber, drill or job file goes to its tool.  A board that is not its project's own
/// board opens in a separate editor window, as KiCad does: a project has one board.
void openFileInWorkspace( EDA_BASE_FRAME* aManager, const wxString& aPath )
{
    wxFileName file( aPath );
    file.MakeAbsolute();

    const wxString path = file.GetFullPath();
    const wxString extension = file.GetExt().Lower();

    if( extension == wxS( "kicad_pro" ) || extension == wxS( "pro" ) )
    {
        runWithFile( aManager, "kicad.Control.loadProject", path );
        return;
    }

    if( extension == wxS( "kicad_wks" ) )
    {
        runWithFile( aManager, "kicad.Control.editDrawingSheet", path );
        return;
    }

    if( isGerberFile( path ) )
    {
        runWithFile( aManager, "kicad.Control.viewGerbers", path );
        return;
    }

    const bool board = extension == wxS( "kicad_pcb" );

    if( !board && extension != wxS( "kicad_sch" ) )
    {
        DisplayErrorMessage( aManager, wxString::Format( _( "KiStudio cannot open '%s'." ),
                                                         file.GetFullName() ) );
        return;
    }

    const char* separateWindow = board ? "kicad.Control.editOtherPCB"
                                       : "kicad.Control.editOtherSch";
    wxFileName  project = projectOfFile( aManager, file );

    if( project.GetExt() != wxS( "kicad_pro" ) )
    {
        bool separate = false;

        project = offerProject( aManager, file, separate );

        if( separate )
            runWithFile( aManager, separateWindow, path );

        if( !project.IsOk() )
            return;
    }

    // Another project: KiCad closes the open one first, and asks about unsaved changes.
    // The file is shown only when its project is the one that is open afterwards.
    if( !sameFile( aManager->Prj().GetProjectFullName(), project.GetFullPath() ) )
    {
        runWithFile( aManager, "kicad.Control.loadProject", project.GetFullPath() );

        if( !sameFile( aManager->Prj().GetProjectFullName(), project.GetFullPath() ) )
            return;
    }

    if( board )
    {
        wxFileName projectBoard( project );
        projectBoard.SetExt( wxS( "kicad_pcb" ) );

        if( !projectBoard.SameAs( file ) )
        {
            runWithFile( aManager, separateWindow, path );
            return;
        }
    }

    // Once the project manager is done with the project it has just loaded (it opens its
    // board, and the documents that were open in it).
    aManager->CallAfter(
            [aManager, board, path]()
            {
                // The schematic editor picks the sheet up, also when it has to be opened first.
                if( !board )
                    wxSetEnv( PENDING_SHEET_VARIABLE, path );

                activateDocument( aManager, board ? DOCUMENT::PCB : DOCUMENT::SCHEMATIC );
            } );
}


/// The Open File button: any file KiStudio can show, chosen in one dialog.
void chooseFileToOpen( EDA_BASE_FRAME* aManager )
{
    // Start in the folder of the open project.
    wxString folder;

    if( !aManager->Prj().GetProjectFullName().IsEmpty() )
        folder = aManager->Prj().GetProjectPath();

    const wxString wildcard =
            _( "KiCad files" ) + wxS( " (*.kicad_pro;*.kicad_sch;*.kicad_pcb;*.kicad_wks)"
                                      "|*.kicad_pro;*.kicad_sch;*.kicad_pcb;*.kicad_wks" )
            + wxS( "|" ) + _( "Schematics" ) + wxS( " (*.kicad_sch)|*.kicad_sch" )
            + wxS( "|" ) + _( "Boards" ) + wxS( " (*.kicad_pcb)|*.kicad_pcb" )
            + wxS( "|" ) + _( "Projects" ) + wxS( " (*.kicad_pro)|*.kicad_pro" )
            + wxS( "|" ) + _( "Drawing sheets" ) + wxS( " (*.kicad_wks)|*.kicad_wks" )
            + wxS( "|" ) + _( "Gerber, drill and job files" )
            + wxS( " (*.gbr;*.gbrjob;*.drl;*.nc;*.xnc;*.g??)|*.gbr;*.gbrjob;*.drl;*.nc;*.xnc;*.g??" )
            + wxS( "|" ) + _( "All files" ) + wxS( " (*.*)|*.*" );

    wxFileDialog dialog( aManager, _( "Open File" ), folder, wxEmptyString, wildcard,
                         wxFD_OPEN | wxFD_FILE_MUST_EXIST );

    if( dialog.ShowModal() != wxID_OK )
        return;

    openFileInWorkspace( aManager, dialog.GetPath() );
}


/// Opens the schematic or board without a project that the program was started with
/// (ProjectOfArgument).  The project manager's frame exists before KiCad reads its command
/// line, and KiCad then loads the last project and yields while it does; so the file is
/// looked for once the main loop runs, and a moment later, when the workspace has settled.
class PENDING_FILE_OPENER : public wxTimer
{
public:
    explicit PENDING_FILE_OPENER( EDA_BASE_FRAME* aManager ) :
            m_manager( aManager )
    {
        Start( TICK_MS );
    }

    void Notify() override
    {
        if( !wxTheApp || !wxTheApp->IsMainLoopRunning() || ++m_runningTicks < SETTLE_TICKS )
            return;

        Stop();

        wxString file;

        if( m_manager && wxGetEnv( PENDING_FILE_VARIABLE, &file ) && !file.IsEmpty() )
        {
            wxUnsetEnv( PENDING_FILE_VARIABLE );
            openFileInWorkspace( m_manager, file );
        }

        delete this;
    }

private:
    static const int TICK_MS = 250;
    static const int SETTLE_TICKS = 4;

    wxWeakRef<EDA_BASE_FRAME> m_manager;
    int                       m_runningTicks = 0;
};


bool browserHides( const wxString& aName )
{
    return aName.StartsWith( wxS( "." ) ) || aName.StartsWith( wxS( "~" ) )
           || aName.StartsWith( wxS( "_autosave" ) ) || aName.EndsWith( wxS( ".lck" ) )
           || aName.EndsWith( wxS( ".kicad_prl" ) ) || aName.EndsWith( wxS( ".kicad_pro" ) )
           || aName.EndsWith( wxS( "-backups" ) ) || aName == wxS( "fp-info-cache" );
}
} // namespace


PROJECT_BROWSER::PROJECT_BROWSER( EDA_BASE_FRAME* aFrame,
                                  std::function<void( DOCUMENT )> aActivate ) :
        wxPanel( aFrame, wxID_ANY ),
        m_frame( aFrame ),
        m_activate( std::move( aActivate ) ),
        m_tree( nullptr )
{
    m_tree = new wxTreeCtrl( this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                             wxTR_DEFAULT_STYLE | wxTR_HIDE_ROOT | wxBORDER_NONE );

    const int    iconSize = FromDIP( 16 );
    wxImageList* icons = new wxImageList( iconSize, iconSize, true );
    icons->Add( smallBitmap( BITMAPS::icon_kicad_24, iconSize ) );
    icons->Add( smallBitmap( BITMAPS::icon_eeschema_24, iconSize ) );
    icons->Add( smallBitmap( BITMAPS::icon_pcbnew_24, iconSize ) );
    icons->Add( smallBitmap( BITMAPS::three_d, iconSize ) );
    icons->Add( smallBitmap( BITMAPS::directory, iconSize ) );
    icons->Add( smallBitmap( wxArtProvider::GetBitmap( wxART_NORMAL_FILE, wxART_LIST,
                                                       wxSize( iconSize, iconSize ) ),
                             iconSize ) );
    m_tree->AssignImageList( icons );

    wxBoxSizer* sizer = new wxBoxSizer( wxVERTICAL );
    sizer->Add( m_tree, 1, wxEXPAND, 0 );
    SetSizer( sizer );

    m_tree->Bind( wxEVT_TREE_ITEM_ACTIVATED, &PROJECT_BROWSER::onItemActivated, this );
    m_tree->Bind( wxEVT_TREE_ITEM_MENU, &PROJECT_BROWSER::onItemMenu, this );

    m_refreshTimer.SetOwner( this );
    Bind( wxEVT_TIMER, &PROJECT_BROWSER::onRefreshTimer, this, m_refreshTimer.GetId() );
    m_refreshTimer.Start( BROWSER_REFRESH_MS );

    refresh();
}


PROJECT_BROWSER::~PROJECT_BROWSER()
{
    m_refreshTimer.Stop();
}


void PROJECT_BROWSER::onRefreshTimer( wxTimerEvent& aEvent )
{
    if( IsShownOnScreen() && mainLoopIdle() )
        refresh();
}


void PROJECT_BROWSER::refresh()
{
    const wxString projectFile = m_frame->Prj().GetProjectFullName();
    const wxString projectPath = m_frame->Prj().GetProjectPath();

    std::vector<wxString> files;
    std::vector<wxString> folders;

    if( !projectFile.IsEmpty() && wxDir::Exists( projectPath ) )
    {
        wxDir    directory( projectPath );
        wxString name;

        for( bool more = directory.GetFirst( &name, wxEmptyString, wxDIR_FILES ); more;
             more = directory.GetNext( &name ) )
        {
            if( !browserHides( name ) )
                files.push_back( name );
        }

        for( bool more = directory.GetFirst( &name, wxEmptyString, wxDIR_DIRS ); more;
             more = directory.GetNext( &name ) )
        {
            if( !browserHides( name ) )
                folders.push_back( name );
        }
    }

    std::sort( files.begin(), files.end(),
               []( const wxString& aLeft, const wxString& aRight )
               {
                   if( browserRank( aLeft ) != browserRank( aRight ) )
                       return browserRank( aLeft ) < browserRank( aRight );

                   return aLeft.CmpNoCase( aRight ) < 0;
               } );

    std::sort( folders.begin(), folders.end(),
               []( const wxString& aLeft, const wxString& aRight )
               {
                   return aLeft.CmpNoCase( aRight ) < 0;
               } );

    // Rebuild only when the project or its file list has changed.
    wxString signature = projectFile;

    for( const wxString& name : files )
        signature += wxS( "|" ) + name;

    for( const wxString& name : folders )
        signature += wxS( "|/" ) + name;

    if( signature == m_signature && m_tree->GetCount() > 0 )
        return;

    m_signature = signature;

    m_tree->Freeze();
    m_tree->DeleteAllItems();

    wxTreeItemId root = m_tree->AddRoot( wxS( "workspace" ) );

    if( projectFile.IsEmpty() )
    {
        m_tree->AppendItem( root, _( "No project" ), ICON_PROJECT );
    }
    else
    {
        wxFileName   projectName( projectFile );
        wxTreeItemId project = m_tree->AppendItem( root, projectName.GetFullName(), ICON_PROJECT,
                                                   -1, new PATH_ITEM_DATA( projectFile ) );
        m_tree->SetItemBold( project, true );

        bool hasBoard = false;

        for( const wxString& name : files )
        {
            int icon = ICON_FILE;

            if( browserRank( name ) == 0 )
                icon = ICON_SCHEMATIC;
            else if( browserRank( name ) == 1 )
                icon = ICON_BOARD;

            // The 3D view of the board is listed right after the board files.
            if( hasBoard && browserRank( name ) > 1 )
            {
                m_tree->AppendItem( project, _( "3D View" ), ICON_VIEW3D, -1,
                                    new PATH_ITEM_DATA( VIEW3D_ITEM_PATH ) );
                hasBoard = false;
            }

            m_tree->AppendItem( project, name, icon, -1,
                                new PATH_ITEM_DATA( projectPath + name ) );

            if( browserRank( name ) == 1 )
                hasBoard = true;
        }

        if( hasBoard )
        {
            m_tree->AppendItem( project, _( "3D View" ), ICON_VIEW3D, -1,
                                new PATH_ITEM_DATA( VIEW3D_ITEM_PATH ) );
        }

        for( const wxString& name : folders )
        {
            m_tree->AppendItem( project, name, ICON_FOLDER, -1,
                                new PATH_ITEM_DATA( projectPath + name ) );
        }

        m_tree->Expand( project );
    }

    m_tree->Thaw();
}


bool PROJECT_BROWSER::openItem( const wxString& aPath )
{
    if( !m_activate )
        return false;

    if( aPath == VIEW3D_ITEM_PATH )
    {
        m_activate( DOCUMENT::VIEW3D );
    }
    else if( aPath.EndsWith( wxS( ".kicad_sch" ) ) )
    {
        // The schematic editor picks the request up, also when it has to be opened first.
        wxSetEnv( PENDING_SHEET_VARIABLE, aPath );
        m_activate( DOCUMENT::SCHEMATIC );
    }
    else if( aPath.EndsWith( wxS( ".kicad_pcb" ) ) )
    {
        m_activate( DOCUMENT::PCB );
    }
    else if( aPath.EndsWith( wxS( ".kicad_pro" ) ) )
    {
        m_activate( DOCUMENT::PROJECT );
    }
    else if( aPath.EndsWith( wxS( ".kicad_sym" ) ) || aPath.EndsWith( wxS( "sym-lib-table" ) ) )
    {
        m_activate( DOCUMENT::SYMBOL_EDITOR );
    }
    else if( aPath.EndsWith( wxS( ".kicad_mod" ) ) || aPath.EndsWith( wxS( ".pretty" ) )
             || aPath.EndsWith( wxS( "fp-lib-table" ) ) )
    {
        m_activate( DOCUMENT::FOOTPRINT_EDITOR );
    }
    else if( aPath.EndsWith( wxS( ".kicad_wks" ) ) )
    {
        // The tool picks the file up when the project manager opens it.
        wxSetEnv( PENDING_TOOL_FILE_VARIABLE, aPath );
        m_activate( DOCUMENT::DRAWING_SHEET );
    }
    else if( isGerberFile( aPath ) )
    {
        wxSetEnv( PENDING_TOOL_FILE_VARIABLE, aPath );
        m_activate( DOCUMENT::GERBER_VIEWER );
    }
    else
    {
        return false;
    }

    return true;
}


void PROJECT_BROWSER::onItemActivated( wxTreeEvent& aEvent )
{
    PATH_ITEM_DATA* data = aEvent.GetItem().IsOk()
                                   ? dynamic_cast<PATH_ITEM_DATA*>(
                                             m_tree->GetItemData( aEvent.GetItem() ) )
                                   : nullptr;

    if( !data || !openItem( data->m_path ) )
        aEvent.Skip();
}


void PROJECT_BROWSER::onItemMenu( wxTreeEvent& aEvent )
{
    const wxTreeItemId item = aEvent.GetItem();
    PATH_ITEM_DATA*    data = item.IsOk() ? dynamic_cast<PATH_ITEM_DATA*>( m_tree->GetItemData( item ) )
                                          : nullptr;

    if( !data )
        return;

    m_tree->SelectItem( item );

    // The 3D view is not a file; its place on disk is that of the board it shows.
    const bool isView3D = data->m_path == VIEW3D_ITEM_PATH;
    wxString   path = data->m_path;

    if( isView3D )
    {
        wxFileName board( m_frame->Prj().GetProjectFullName() );
        board.SetExt( wxS( "kicad_pcb" ) );
        path = board.FileExists() ? board.GetFullPath() : m_frame->Prj().GetProjectFullName();
    }

    const bool     isFolder = !isView3D && wxDirExists( path );
    const bool     isDocument = isView3D || path.EndsWith( wxS( ".kicad_sch" ) )
                                || path.EndsWith( wxS( ".kicad_pcb" ) )
                                || path.EndsWith( wxS( ".kicad_pro" ) );

    enum
    {
        MENU_OPEN = 1,
        MENU_TEXT_EDITOR,
        MENU_SHOW_LOCATION,
        MENU_COPY_PATH
    };

    wxMenu menu;

    if( isDocument )
        menu.Append( MENU_OPEN, _( "Open" ) );
    else if( !isFolder )
        menu.Append( MENU_TEXT_EDITOR, _( "Open in Text Editor" ) );

    menu.Append( MENU_SHOW_LOCATION, isFolder ? _( "Open Folder in File Browser" )
                                              : _( "Go to File Location" ) );
    menu.AppendSeparator();
    menu.Append( MENU_COPY_PATH, _( "Copy Full Path" ) );

    switch( m_tree->GetPopupMenuSelectionFromUser( menu ) )
    {
    case MENU_OPEN:
        openItem( data->m_path );
        break;

    case MENU_TEXT_EDITOR:
    {
        // KiCad's own preferred text editor; it asks for one when none is set.
        wxString editor = Pgm().GetTextEditor();

        if( !editor.IsEmpty() )
            ExecuteFile( editor, path );

        break;
    }

    case MENU_SHOW_LOCATION:
        showInFileBrowser( path );
        break;

    case MENU_COPY_PATH:
        if( wxTheClipboard->Open() )
        {
            wxTheClipboard->SetData( new wxTextDataObject( path ) );
            wxTheClipboard->Close();
        }

        break;

    default:
        break;
    }
}



// ---------------------------------------------------------------------------------------
// Attaching the shell to frames
// ---------------------------------------------------------------------------------------

namespace
{
/// Number of the set of defaults below; raise it when a default is added.
const int SHELL_DEFAULTS_VERSION = 2;


/// The installer leaves this file in the program's resources when the user asked it to turn
/// on KiCad's API server ("so that AI agents and MCP servers can work in KiStudio").
const wxChar* const API_ON_FIRST_START_FILE = wxS( "api-on-first-start.txt" );


/**
 * KiCad's API server (Preferences > Plugins > Enable KiCad API) is what plugins of the new
 * kind, scripts with kicad-python and the AI agents and MCP servers that work in an open
 * KiCad talk to.  Turned on here, it is started at once rather than at the next start.
 */
void enableApiServer( COMMON_SETTINGS* aSettings )
{
#ifdef KICAD_IPC_API
    aSettings->m_Api.enable_server = true;

    // The first frame is attached before the program makes its API server (which starts
    // by itself when the preference is on); once the program is up, it is there.
    wxTheApp->CallAfter(
            []()
            {
                if( !PgmOrNull() )
                    return;

                if( !Pgm().GetApiServer().Running() )
                    Pgm().GetApiServer().Start();

                Pgm().GetPluginManager().ReloadPlugins();
            } );
#else
    wxUnusedVar( aSettings );
#endif
}


/**
 * The Python that plugins of the new kind run with is a preference shared with an installed
 * KiCad of the same series, and it can name a KiCad that has since been removed.  Then
 * KiStudio's own Python takes its place, which is what KiCad finds when the preference is
 * empty.
 */
void checkPluginPython( COMMON_SETTINGS* aSettings )
{
#if defined( KICAD_IPC_API ) && defined( __WXMSW__ )
    const wxString saved = aSettings->m_Api.python_interpreter;

    if( !saved.IsEmpty() && wxFileName::FileExists( saved ) )
        return;

    wxFileName own( wxStandardPaths::Get().GetExecutablePath() );
    own.SetFullName( wxS( "pythonw.exe" ) );

    if( !own.FileExists() || own.GetFullPath() == saved )
        return;

    aSettings->m_Api.python_interpreter = own.GetFullPath();

    wxTheApp->CallAfter(
            []()
            {
                if( PgmOrNull() )
                    Pgm().GetPluginManager().HandlePythonInterpreterChanged();
            } );
#else
    wxUnusedVar( aSettings );
#endif
}


/**
 * Preferences the shell starts out with where they differ from KiCad's.  Each set is
 * applied once per user (a small file in KiCad's settings folder records the last set
 * applied), so a preference the user changes afterwards stays changed.
 *
 * 1: the mouse wheel zooms about the pointer.  KiCad's default centres the view on the
 *    pointer and moves the pointer to the centre; where the pointer cannot be moved by a
 *    program (Wayland, WSLg) every further step then zooms about the first position.
 * 2: KiCad's API server is on, when the installer was asked for it (it leaves
 *    API_ON_FIRST_START_FILE in the program's resources).
 */
void applyShellDefaults( EDA_BASE_FRAME* aFrame )
{
    if( !PgmOrNull() )
        return;

    COMMON_SETTINGS* settings = Pgm().GetCommonSettings();

    if( !settings )
        return;

    static bool pythonChecked = false;

    if( !pythonChecked )
    {
        pythonChecked = true;
        checkPluginPython( settings );
    }

    wxFileName marker( PATHS::GetUserSettingsPath(), wxS( "kistudio_defaults.txt" ) );
    long       applied = 0;

    if( marker.FileExists() )
    {
        wxFFile  file( marker.GetFullPath(), wxS( "r" ) );
        wxString text;

        if( file.IsOpened() && file.ReadAll( &text ) )
            text.Trim().ToLong( &applied );
    }

    if( applied >= SHELL_DEFAULTS_VERSION )
        return;

    if( applied < 1 )
        settings->m_Input.center_on_zoom = false;

    if( applied < 2 )
    {
        wxFileName request( PATHS::GetStockDataPath() + wxS( "/resources/kistudio" ),
                            API_ON_FIRST_START_FILE );

        if( request.FileExists() )
            enableApiServer( settings );
    }

    Pgm().SaveCommonSettings();

    wxFFile file( marker.GetFullPath(), wxS( "w" ) );

    if( file.IsOpened() )
        file.Write( wxString::Format( wxS( "%d\n" ), SHELL_DEFAULTS_VERSION ) );

    // A frame that was created before this read the old value.
    if( applied < 1 )
    {
        if( EDA_DRAW_FRAME* drawFrame = dynamic_cast<EDA_DRAW_FRAME*>( aFrame ) )
        {
            if( drawFrame->GetCanvas() && drawFrame->GetCanvas()->GetViewControls() )
                drawFrame->GetCanvas()->GetViewControls()->LoadSettings();
        }
    }
}


/// Number of the arrangement of side panels the shell starts a frame with; raise it when
/// the arrangement changes.
///
/// 2: the schematic hierarchy shares the left side with the Projects pane.
const int LAYOUT_VERSION = 2;


/**
 * True the first time a kind of frame is opened since the shell's arrangement of its side
 * panels changed.  KiCad restores the arrangement the user last had, so a changed
 * arrangement is put in place once (a small file in KiCad's settings folder records it)
 * and the user's own changes after that are kept.
 */
bool layoutIsOutdated( const wxString& aFrameKey )
{
    wxFileName marker( PATHS::GetUserSettingsPath(), wxS( "kistudio_layout.txt" ) );
    wxString   text;

    if( marker.FileExists() )
    {
        wxFFile file( marker.GetFullPath(), wxS( "r" ) );

        if( file.IsOpened() )
            file.ReadAll( &text );
    }

    // One "frame=version" line for each kind of frame.
    wxString others;
    long     applied = 1;

    for( const wxString& line : wxSplit( text, '\n' ) )
    {
        if( line.BeforeFirst( '=' ) == aFrameKey )
            line.AfterFirst( '=' ).ToLong( &applied );
        else if( !line.IsEmpty() )
            others += line + wxS( "\n" );
    }

    if( applied >= LAYOUT_VERSION )
        return false;

    wxFFile file( marker.GetFullPath(), wxS( "w" ) );

    if( file.IsOpened() )
        file.Write( others + wxString::Format( wxS( "%s=%d\n" ), aFrameKey, LAYOUT_VERSION ) );

    return true;
}


// ---------------------------------------------------------------------------------------
// The Plugin and Content Manager, a modal dialog of the project manager, as a document
// ---------------------------------------------------------------------------------------

bool isPluginManager( wxTopLevelWindow* aWindow )
{
    wxDialog* dialog = dynamic_cast<wxDialog*>( aWindow );

    // Told by its class; DIALOG_PCM_PROGRESS and the others it opens are pop-up windows.
    return dialog && wxString::FromUTF8( typeid( *dialog ).name() ).EndsWith( wxS( "DIALOG_PCM" ) );
}


/**
 * The shell's presence in the plugin manager while it is shown in the workspace: an
 * invisible child of the dialog.  It gives the dialog the document tabs, keeps it the
 * size of the workspace (KiCad restores a dialog's last size after showing it), and has
 * the workspace window's close button close the dialog first.
 */
class PLUGINS_AGENT : public wxWindow
{
public:
    explicit PLUGINS_AGENT( wxDialog* aDialog ) :
            wxWindow( aDialog, wxID_ANY, wxDefaultPosition, wxSize( 0, 0 ) ),
            m_dialog( aDialog ),
            m_closeAfter( false )
    {
        Hide();

        if( wxSizer* sizer = m_dialog->GetSizer() )
        {
            WORKSPACE_BAR* bar = new WORKSPACE_BAR( m_dialog, DOCUMENT::PLUGINS );

            bar->SetMinSize( wxSize( -1, bar->GetPreferredHeight() ) );
            sizer->Insert( 0, bar, 0, wxEXPAND, 0 );
        }

        m_dialog->Bind( wxEVT_SIZE, &PLUGINS_AGENT::onDialogSize, this );

        m_timer.SetOwner( this );
        Bind( wxEVT_TIMER, &PLUGINS_AGENT::onTimer, this, m_timer.GetId() );
        m_timer.Start( 100 );

        EMBED::AROUND around;

        around.closeRequested = [this]()
                                {
                                    if( !m_closeAfter )
                                    {
                                        m_closeAfter = true;
                                        CallAfter( [this]() { closeForWorkspace(); } );
                                    }
                                };

        EMBED::WatchAround( findFrame( DOCUMENT::PROJECT ), m_dialog, around );

        fit();
        m_dialog->Layout();
    }

    ~PLUGINS_AGENT() override
    {
        m_timer.Stop();
        m_dialog->Unbind( wxEVT_SIZE, &PLUGINS_AGENT::onDialogSize, this );
        EMBED::StopWatchingAround();

        // The workspace window was asked to close and the dialog was in the way.
        if( m_closeAfter )
        {
            new DELAYED_CALL( 250,
                              []()
                              {
                                  if( wxTopLevelWindow* host = findHost() )
                                      EMBED::RequestClose( host );
                              } );
        }
    }

private:
    void closeForWorkspace()
    {
        m_dialog->Close();

        // The dialog asked about pending changes and the user chose to stay.
        if( m_dialog->IsShown() )
            m_closeAfter = false;
    }

    void fit()
    {
        wxWindow* container = findContainer();

        if( !container || isUndocked( DOCUMENT::PLUGINS ) || !m_dialog->IsShown() )
            return;

        if( m_dialog->GetClientSize() != container->GetClientSize() )
            m_dialog->SetClientSize( container->GetClientSize() );

        EMBED::Fit( m_dialog, container, false );
    }

    void onDialogSize( wxSizeEvent& aEvent )
    {
        aEvent.Skip();

        // Back to the workspace's size at once, before the dialog is laid out for another.
        wxWindow* container = findContainer();

        if( container && !isUndocked( DOCUMENT::PLUGINS )
            && m_dialog->GetClientSize() != container->GetClientSize() )
        {
            m_dialog->SetClientSize( container->GetClientSize() );
        }
    }

    void onTimer( wxTimerEvent& aEvent )
    {
        fit();
        EMBED::KeepWatchingAround();
    }

    wxDialog* m_dialog;
    bool      m_closeAfter;
    wxTimer   m_timer;
};


/// Have the plugin manager open in the workspace.  Called for the project manager, whose
/// copy of the shell is the one that sees the dialog being created.
void hostPluginManager()
{
    EMBED::WatchDialogs(
            []( wxTopLevelWindow* aWindow ) -> wxWindow*
            {
                wxWindow* container = findContainer();

                if( !container || !isPluginManager( aWindow ) )
                    return nullptr;

                aWindow->SetName( PLUGINS_WINDOW_NAME );
                setUndockedFlag( DOCUMENT::PLUGINS, false );
                return container;
            },
            []( wxTopLevelWindow* aWindow )
            {
                // Told of every hosted window that is shown.
                wxDialog* dialog = dynamic_cast<wxDialog*>( aWindow );
                wxWindow* container = findContainer();

                if( !dialog || !container || dialog->GetName() != PLUGINS_WINDOW_NAME )
                    return;

                EMBED::Fit( dialog, container, true );
                EMBED::Raise( dialog );

                // The rest once the dialog has set itself up.
                dialog->CallAfter(
                        [dialog]()
                        {
                            new PLUGINS_AGENT( dialog );
                            EMBED::Focus( dialog, false );
                        } );
            } );
}


/**
 * The place of the 3D view in the PCB editor's frame: a centre pane of its layout that
 * takes the 2D board's place while the board is shown in 3D.  The 3D viewer's frame is
 * put inside it, as the frames are put inside the workspace window, and kept its size.
 */
class VIEW3D_PLACE : public wxPanel
{
public:
    explicit VIEW3D_PLACE( wxWindow* aFrame ) :
            wxPanel( aFrame, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE,
                     VIEW3D_PLACE_NAME )
    {
        Hide();
        SetBackgroundColour( Theme().surface );

        Bind( wxEVT_SIZE, &VIEW3D_PLACE::onSize, this );

        m_timer.SetOwner( this );
        Bind( wxEVT_TIMER, &VIEW3D_PLACE::onTimer, this, m_timer.GetId() );
        m_timer.Start( HOST_POLL_INTERVAL_MS );
    }

    ~VIEW3D_PLACE() override
    {
        m_timer.Stop();

        // The viewer's window is inside this one, which is about to go.  KiCad closes
        // the viewer with the PCB editor, so it is looked for among the frames that are
        // on their way out as well.
        const wxString name = documentInfo( DOCUMENT::VIEW3D ).frameName;

        for( wxWindow* window : wxTopLevelWindows )
        {
            wxTopLevelWindow* view = window && window->GetName() == name
                                             ? wxDynamicCast( window, wxTopLevelWindow )
                                             : nullptr;

            if( view && EMBED::IsAttached( view, this ) )
                EMBED::Release( view );
        }
    }

private:
    void fit( bool aAnnouncePosition )
    {
        wxTopLevelWindow* view = findFrame( DOCUMENT::VIEW3D );

        if( !IsShownOnScreen() || !view3dInPlace() || !isOpen( view ) )
            return;

        // KiCad restores the viewer's saved position and size after creating it.
        if( !EMBED::IsAttached( view, this ) )
            EMBED::Attach( view, this );

        // And makes its menu bar again (at start-up, when shortcuts change); the ribbon
        // that keeps it hidden is hidden itself here.
        if( wxFrame* frame = wxDynamicCast( view, wxFrame ) )
        {
            if( wxMenuBar* menuBar = frame->GetMenuBar(); menuBar && menuBar->IsShown() )
            {
                menuBar->Show( false );
                frame->SendSizeEvent();
            }
        }

        EMBED::Fit( view, this, aAnnouncePosition );
    }

    void onSize( wxSizeEvent& aEvent )
    {
        aEvent.Skip();

        // After this window has taken its new size.
        CallAfter( [this]() { fit( true ); } );
    }

    void onTimer( wxTimerEvent& aEvent ) { fit( false ); }

    wxTimer m_timer;
};


/// The buttons at the right end of the ribbon's tab row: command shell, 3D view,
/// keyboard shortcuts, units, grid.
void addQuickButtons( RIBBON* aRibbon, EDA_BASE_FRAME* aFrame, DOCUMENT aDocument )
{
    const bool is3dView = aDocument == DOCUMENT::VIEW3D;

    // In the PCB tab the button switches in place, as KiCad's shortcut does.
    const bool inPlace = aDocument == DOCUMENT::PCB && EMBED::Available();

    RIBBON_QUICK_BUTTON commandShell;
    commandShell.label = []() { return wxString( wxS( ">_" ) ); };
    commandShell.tooltip = _( "Open a command shell in the project folder, with kicad-cli "
                              "and the KiCad programs on its PATH" );
    commandShell.onClick = [aFrame]() { openCommandShell( aFrame ); };
    aRibbon->AddQuickButton( commandShell );

    RIBBON_QUICK_BUTTON view3d;
    view3d.icon = BITMAPS::three_d;
    view3d.label = []() { return wxString( wxS( "3D" ) ); };
    if( inPlace )
    {
        // The action is done by the shell (AttachShell): the tooltip gets its shortcut.
        view3d.tooltip = _( "Show the board in 3D: in place of the 2D board, or as a tab of "
                            "its own, as chosen with the button next to this one" );
        view3d.actionName = SHOW_3D_ACTION;
        view3d.isActive = []() { return view3dInPlace() && view3dPlaceShown(); };
    }
    else
    {
        view3d.tooltip = is3dView ? _( "Back to the PCB (Ctrl+Alt+3)" )
                                  : _( "Show the board in 3D (Ctrl+Alt+4)" );
        view3d.isActive = [is3dView]() { return is3dView; };
        view3d.onClick =
                [aFrame, is3dView]()
                {
                    activateDocument( aFrame, is3dView ? DOCUMENT::PCB : DOCUMENT::VIEW3D );
                };
    }

    aRibbon->AddQuickButton( view3d );

    // What the 3D button and KiCad's shortcut give in the PCB tab.  In the 3D viewer's
    // own tab too, for the way back.
    if( ( inPlace || is3dView ) && EMBED::Available() )
    {
        RIBBON_QUICK_BUTTON mode;
        mode.label = []() { return view3dWantedInPlace() ? _( "3D View" ) : _( "3D Edit" ); };
        mode.tooltip = _( "3D View: the board in 3D takes the place of the 2D board in the PCB "
                          "tab, at the same place and zoom, for looking.\n"
                          "3D Edit: KiCad's 3D viewer opens as a tab of its own, with its "
                          "commands and settings.\n"
                          "Click to change between the two" );
        mode.onClick = [aFrame]() { toggleView3dMode( aFrame ); };
        aRibbon->AddQuickButton( mode );
    }

    // KiCad's own page for the keyboard shortcuts, where they are listed and changed.  The
    // ribbon reads the shortcuts it shows from the same place, so a change made there is
    // on the buttons when the dialog closes.
    RIBBON_QUICK_BUTTON shortcuts;
    shortcuts.icon = BITMAPS::hotkeys;
    shortcuts.label = []() { return _( "Shortcuts" ); };
    shortcuts.tooltip = _( "Keyboard shortcuts: see and change them (Preferences, Hotkeys)" );
    shortcuts.onClick =
            [aFrame]()
            {
                // Once the click is over: the preferences are a dialog that waits.
                aFrame->CallAfter(
                        [aFrame]()
                        {
                            aFrame->ShowPreferences( _( "Hotkeys" ), wxEmptyString );
                        } );
            };
    aRibbon->AddQuickButton( shortcuts );

    // One workspace window over side-by-side monitors, as one wide screen.  Last, at the
    // right end of the row, below the window's own buttons.
    auto addSpanButton = [&]()
    {
        if( !EMBED::Available() )
            return;

        RIBBON_QUICK_BUTTON span;
        span.label = []() { return _( "Span" ); };
        span.tooltip = _( "Spread the KiStudio window over the monitors beside this one that "
                          "are the same (size, resolution, scaling), as one wide screen.  "
                          "Click again to put it back" );
        span.isActive = []() { return monitorsSpanned(); };
        span.onClick =
                []()
                {
                    // Once the click is over: it may have to say why it cannot.
                    wxTheApp->CallAfter( []() { setMonitorsSpanned( !monitorsSpanned(), false ); } );
                };
        aRibbon->AddQuickButton( span );
    };

    // Units and grid belong to the drawing editors.
    EDA_DRAW_FRAME* drawFrame = dynamic_cast<EDA_DRAW_FRAME*>( aFrame );

    if( !drawFrame )
    {
        addSpanButton();
        return;
    }

    RIBBON_QUICK_BUTTON units;
    units.icon = BITMAPS::unit_mm;
    units.label = [drawFrame]() { return EDA_UNIT_UTILS::GetLabel( drawFrame->GetUserUnits() ); };
    units.tooltip = _( "Switch between metric and imperial units in all editors" );
    units.actionName = "common.Control.toggleUnits";
    units.onClick = [drawFrame]() { spreadUnits( drawFrame ); };
    aRibbon->AddQuickButton( units );

    RIBBON_QUICK_BUTTON grid;
    grid.icon = BITMAPS::grid_select;
    grid.label =
            [drawFrame]() -> wxString
            {
                EDA_DRAW_PANEL_GAL* canvas = drawFrame->GetCanvas();

                if( !canvas || !canvas->GetGAL() )
                    return _( "Grid" );

                return drawFrame->MessageTextFromValue( canvas->GetGAL()->GetGridSize().x );
            };
    grid.tooltip = _( "Current grid; click to edit the grids" );
    grid.actionName = "common.Control.editGrids";
    aRibbon->AddQuickButton( grid );

    addSpanButton();
}
} // namespace


wxRect KISTUDIO::DocumentArea( wxTopLevelWindow* aFrame, wxWindow* aContainer )
{
    // Only the workspace window's documents are ever split; other containers (the 3D view
    // in the PCB tab, docked dialogs) are filled.
    if( !aFrame || !aContainer || aContainer->GetName() != HOST_CONTAINER_NAME )
        return wxRect();

    std::optional<SPLIT>    split = activeSplit();
    std::optional<DOCUMENT> document = documentOf( aFrame );

    if( !split || !document || !splittable( *document ) )
        return wxRect();

    wxRect first;
    wxRect second;
    wxRect bar;
    splitAreas( *split, aContainer->GetClientSize(), aContainer->FromDIP( SPLIT_BAR_DIP ), first,
                second, bar );

    if( *document == split->second )
        return second;

    // The first of the two, and the documents waiting behind them: those must not reach
    // under the bar between the two, or they would take the clicks that move it.
    return first;
}


bool KISTUDIO::ShellEnabled()
{
    return environmentFlag( wxS( "KISTUDIO_UI" ), true );
}


bool KISTUDIO::ProjectOfArgument( wxFileName& aFile )
{
    if( !ShellEnabled() )
        return true;

    const wxString extension = aFile.GetExt().Lower();

    if( extension != wxS( "kicad_sch" ) && extension != wxS( "kicad_pcb" ) )
        return true;

    wxFileName project;

    if( !projectNextTo( aFile, project ) )
    {
        // Opened once the workspace is up (AttachProjectManager), as Open File does.
        wxFileName file( aFile );
        file.MakeAbsolute();
        wxSetEnv( PENDING_FILE_VARIABLE, file.GetFullPath() );
        return false;
    }

    aFile = project;
    return true;
}


RIBBON* KISTUDIO::AttachShell( EDA_BASE_FRAME* aFrame, wxAuiManager& aAuiManager,
                               const SHELL_OPTIONS& aOptions )
{
    if( !ShellEnabled() )
        return nullptr;

    // One workspace window where frames can be hosted, stacked frames elsewhere.
    const bool hosted = EMBED::Available();

    // A frame that lays itself out with a sizer (the calculator, the image converter) has
    // no panes: the ribbon and the document tabs go to the top of its sizer, and it gets
    // no side panels.
    const bool panes = aAuiManager.GetManagedWindow() != nullptr;
    wxSizer*   sizer = panes ? nullptr : aFrame->GetSizer();

    if( !panes && !sizer )
        return nullptr;

    applyShellDefaults( aFrame );

    // A document detached into a window of its own (the PCB editor, the schematic ...)
    // shows KiStudio's icon on its title bar, the taskbar and Alt+Tab, not KiCad's.
    if( const wxIconBundle& icons = shellIcons(); !icons.IsEmpty() )
        aFrame->SetIcons( icons );

    EMBED::ClaimTaskbarIdentity( aFrame );

    EMBED::ApplyWidgetStyle( Theme() );
    ApplyDockTheme( aAuiManager );
    InstallWheelGuard();

    // The drawing stays still while panel borders or the window are dragged.
    if( EDA_DRAW_FRAME* drawFrame = dynamic_cast<EDA_DRAW_FRAME*>( aFrame ) )
    {
        SteadyCanvas( drawFrame->GetCanvas() );
    }
    else if( aOptions.document == DOCUMENT::VIEW3D )
    {
        // The 3D view's canvas is the frame's centre pane.
        wxWindow* canvas = aAuiManager.GetPane( wxS( "DrawFrame" ) ).window;

        SteadyPainting( canvas );
        ZoomAboutPointer( canvas );
    }

    RIBBON* ribbon = new RIBBON( aFrame );

    // The Projects pane can be closed with its close button; this brings it back.  On the
    // Home page next to Zoom to Fit, which every editor has there.
    if( aOptions.projectBrowser && panes )
    {
        RIBBON_CUSTOM_BUTTON projectsButton;
        projectsButton.group = _( "View" );
        projectsButton.label = _( "Projects Panel" );
        projectsButton.help = _( "Show or hide the Projects panel: the files of the project, to "
                                 "open them" );
        projectsButton.icon = BITMAPS::project;
        projectsButton.afterAction = "common.Control.zoomFitScreen";
        projectsButton.isChecked =
                [aFrame]()
                {
                    wxAuiManager* manager = wxAuiManager::GetManager( aFrame );
                    return manager && manager->GetPane( wxS( "KiStudioProjects" ) ).IsShown();
                };
        projectsButton.onClick =
                [aFrame]()
                {
                    wxAuiManager* manager = wxAuiManager::GetManager( aFrame );

                    if( !manager )
                        return;

                    wxAuiPaneInfo& pane = manager->GetPane( wxS( "KiStudioProjects" ) );

                    if( !pane.IsOk() )
                        return;

                    if( !pane.IsShown() && pane.IsDocked() )
                    {
                        // Back at the top of its column, above the panels that share it.
                        wxAuiPaneInfoArray& panes = manager->GetAllPanes();

                        for( size_t index = 0; index < panes.GetCount(); ++index )
                        {
                            wxAuiPaneInfo& other = panes.Item( index );

                            if( other.window != pane.window && other.IsDocked()
                                && other.dock_direction == pane.dock_direction
                                && other.dock_layer == pane.dock_layer
                                && other.dock_row == pane.dock_row )
                            {
                                other.dock_pos += 1;
                            }
                        }

                        pane.dock_pos = 0;
                    }

                    pane.Show( !pane.IsShown() );
                    manager->Update();
                };
        ribbon->AddCustomButton( projectsButton );
    }

    for( const RIBBON_CUSTOM_BUTTON& button : aOptions.customButtons )
        ribbon->AddCustomButton( button );

    // KiStudio's updates from GitHub: on the Help page, with About, and in the About box
    // (which asks the agent window, kistudio_brand.h).
    RIBBON_CUSTOM_BUTTON updates;
    updates.group = wxS( "KiStudio" );
    updates.label = _( "Check for Updates" );
    updates.help = wxString::Format( _( "Look on GitHub for a newer KiStudio than this one (%s), see "
                                        "what is new and install it" ),
                                     wxS( KISTUDIO_VERSION ) );
    updates.icon = BITMAPS::reload;
    updates.onPageWithAction = "common.SuiteControl.about"; // the Help page
    updates.onClick = [aFrame]()
                      {
                          // Once the click is over: the dialog waits for the user.
                          aFrame->CallAfter( [aFrame]() { ShowUpdates( aFrame ); } );
                      };
    ribbon->AddCustomButton( updates );

    wxWindow* updateAgent = new wxWindow( aFrame, wxID_ANY, wxDefaultPosition, wxSize( 0, 0 ) );
    updateAgent->Hide();
    updateAgent->SetName( wxS( KISTUDIO_UPDATE_AGENT ) );
    updateAgent->Bind( wxEVT_BUTTON,
                       []( wxCommandEvent& aEvent )
                       {
                           // Over the About box that asked, which is modal.
                           ShowUpdates( dynamic_cast<wxWindow*>( aEvent.GetEventObject() ) );
                       } );

    ribbon->SetHomeGroups( aOptions.homeGroups );

    for( const RIBBON_PAGE& page : aOptions.pages )
        ribbon->AddPage( page );

    // KiCad's "3D Viewer" command shows the board in 3D in place of the 2D board, in the
    // PCB tab: its buttons in the ribbon, and (in the frame's key handling) its shortcut.
    if( aOptions.document == DOCUMENT::PCB && hosted && panes )
    {
        ribbon->SetActionOverride( SHOW_3D_ACTION,
                                   [aFrame]()
                                   {
                                       showBoardIn3d( aFrame );
                                   } );

        aAuiManager.AddPane( new VIEW3D_PLACE( aFrame ),
                             EDA_PANE().Canvas().Name( VIEW3D_PLACE_NAME ).Center().Hide() );

        // KiCad keeps the arrangement of a frame's panes from one session to the next.
        // The editor always starts with the 2D board, whatever was showing when an
        // earlier session ended.
        aAuiManager.GetPane( wxS( "DrawFrame" ) ).Show( true );
    }

    addQuickButtons( ribbon, aFrame, aOptions.document );

    // The ribbon replaces the menu bar; KISTUDIO_MENUBAR=1 keeps the stock one visible as well.
    ribbon->SetMenuBarHidden( !environmentFlag( wxS( "KISTUDIO_MENUBAR" ), false ) );
    ribbon->Rebuild();

    const int ribbonHeight = ribbon->GetPreferredHeight();

    if( panes )
    {
        aAuiManager.AddPane( ribbon, EDA_PANE().Name( wxS( "KiStudioRibbon" ) )
                                             .Top().Layer( 10 )
                                             .CaptionVisible( false )
                                             .DockFixed( true )
                                             .Movable( false )
                                             .Resizable( true )
                                             .MinSize( -1, ribbonHeight )
                                             .BestSize( -1, ribbonHeight ) );
    }
    else
    {
        ribbon->SetMinSize( wxSize( -1, ribbonHeight ) );
        sizer->Insert( 0, ribbon, 0, wxEXPAND, 0 );
    }

    {
        // The document tabs sit directly above the canvas, inside the frame's tool bars and
        // side panels, so that the ribbon stays the top of the window.
        WORKSPACE_BAR* workspaceBar = new WORKSPACE_BAR( aFrame, aOptions.document );
        const int      barHeight = workspaceBar->GetPreferredHeight();

        if( panes )
        {
            aAuiManager.AddPane( workspaceBar, EDA_PANE().Name( DOCUMENTS_PANE_NAME )
                                                       .Top().Layer( 0 )
                                                       .CaptionVisible( false )
                                                       .DockFixed( true )
                                                       .Movable( false )
                                                       .Resizable( true )
                                                       .MinSize( -1, barHeight )
                                                       .BestSize( -1, barHeight ) );
        }
        else
        {
            workspaceBar->SetMinSize( wxSize( -1, barHeight ) );
            sizer->Insert( 1, workspaceBar, 0, wxEXPAND, 0 );
        }
    }

    if( aOptions.projectBrowser && panes )
    {
        PROJECT_BROWSER* browser = new PROJECT_BROWSER( aFrame,
                                                        [aFrame]( DOCUMENT aDocument )
                                                        {
                                                            activateDocument( aFrame, aDocument );
                                                        } );

        aAuiManager.AddPane( browser, EDA_PANE().Palette().Name( wxS( "KiStudioProjects" ) )
                                              .Caption( _( "Projects" ) )
                                              .Left().Layer( PROJECTS_LAYER ).Row( 0 ).Position( 0 )
                                              .MinSize( aFrame->FromDIP( wxSize( 160, 120 ) ) )
                                              .BestSize( aFrame->FromDIP( wxSize( 230, 400 ) ) )
                                              .FloatingSize( aFrame->FromDIP( wxSize( 260, 500 ) ) )
                                              .CloseButton( true )
                                              .DestroyOnClose( false ) );
    }

    if( !aOptions.inspectorCaption.IsEmpty() )
    {
        wxAuiPaneInfo& inspector = aAuiManager.GetPane( EDA_DRAW_FRAME::PropertiesPaneName() );

        if( inspector.IsOk() )
        {
            inspector.Caption( aOptions.inspectorCaption );

            // Only the stock placement is changed; a pane the user has put somewhere else
            // (another side, floating) stays where it is.
            if( inspector.IsDocked() && inspector.dock_direction == wxAUI_DOCK_LEFT )
                inspector.Right().Layer( SIDE_PANEL_LAYER ).Row( 0 ).Position( 0 );
        }
    }

    // The editor's other side panels join the Inspector's column, below it, in the order
    // given.  The same rule applies: only panels still docked on the left are moved.
    int position = 1;

    for( const wxString& name : aOptions.rightPanels )
    {
        wxAuiPaneInfo& panel = aAuiManager.GetPane( name );

        if( panel.IsOk() && panel.IsDocked() && panel.dock_direction == wxAUI_DOCK_LEFT )
            panel.Right().Layer( SIDE_PANEL_LAYER ).Row( 0 ).Position( position );

        ++position;
    }

    // Property dialogs open as a panel of the right column, directly under the Inspector.
    if( aOptions.dockPropertyDialogs && hosted )
        AttachDialogDock( aFrame, aAuiManager, SIDE_PANEL_LAYER, 1 );

    // Panels that belong with the project: the left side is split, Projects above them.
    // KiCad puts these on the left itself and then restores where the user last had them.
    // They are put under the Projects pane the first time after this arrangement was
    // introduced; later a panel stays where the user puts it, and one that is floating is
    // never docked.
    if( aOptions.projectBrowser && !aOptions.leftPanels.empty()
        && layoutIsOutdated( documentInfo( aOptions.document ).key ) )
    {
        position = 1;

        for( const wxString& name : aOptions.leftPanels )
        {
            wxAuiPaneInfo& panel = aAuiManager.GetPane( name );

            if( panel.IsOk() && panel.IsDocked() )
            {
                panel.Left().Layer( PROJECTS_LAYER ).Row( 0 ).Position( position );

                // Its share of the column's height, against the Projects pane's.
                panel.dock_proportion = 100000 * std::max( 1, aOptions.leftPanelShare );

                // KiCad then gives the panel the width it had where it was before, and the
                // whole column with it; start with the Projects pane's width instead.
                aFrame->CallAfter(
                        [aFrame, name]()
                        {
                            wxAuiManager* manager = wxAuiManager::GetManager( aFrame );

                            if( !manager )
                                return;

                            wxAuiPaneInfo& moved = manager->GetPane( name );

                            if( !moved.IsOk() || !moved.IsDocked() )
                                return;

                            moved.MinSize( aFrame->FromDIP( wxSize( 120, 60 ) ) );

                            // A column of panels can be made wider through its panels but
                            // not narrower; its width is part of the saved arrangement.
                            wxString       layout = manager->SavePerspective();
                            const wxString key = wxString::Format( wxS( "dock_size(%d,%d,%d)=" ),
                                                                   (int) wxAUI_DOCK_LEFT,
                                                                   PROJECTS_LAYER, 0 );
                            const int      at = layout.Find( key );

                            if( at == wxNOT_FOUND )
                                return;

                            const size_t valueAt = at + key.length();
                            size_t       valueEnd = valueAt;

                            while( valueEnd < layout.length() && wxIsdigit( layout[valueEnd] ) )
                                ++valueEnd;

                            layout = layout.Left( valueAt )
                                     + wxString::Format( wxS( "%d" ), aFrame->FromDIP( 230 ) )
                                     + layout.Mid( valueEnd );

                            manager->LoadPerspective( layout, true );
                        } );
            }

            ++position;
        }
    }

    // The Projects pane is the top of its column in every editor; the panels that share
    // the column (the Schematic Hierarchy) follow below it in the order they had.  KiCad
    // restores the places of its own panels before the Projects pane exists, so the
    // order is settled here, each time a frame is opened.
    if( wxAuiPaneInfo& projects = aAuiManager.GetPane( wxS( "KiStudioProjects" ) );
        projects.IsOk() && projects.IsDocked() )
    {
        std::vector<wxAuiPaneInfo*> below;
        wxAuiPaneInfoArray&         panes = aAuiManager.GetAllPanes();

        for( size_t index = 0; index < panes.GetCount(); ++index )
        {
            wxAuiPaneInfo& other = panes.Item( index );

            if( other.window != projects.window && other.IsDocked()
                && other.dock_direction == projects.dock_direction
                && other.dock_layer == projects.dock_layer
                && other.dock_row == projects.dock_row )
            {
                below.push_back( &other );
            }
        }

        std::stable_sort( below.begin(), below.end(),
                          []( const wxAuiPaneInfo* aLeft, const wxAuiPaneInfo* aRight )
                          {
                              return aLeft->dock_pos < aRight->dock_pos;
                          } );

        projects.Position( 0 );

        for( size_t index = 0; index < below.size(); ++index )
            below[index]->Position( (int) index + 1 );
    }

    if( aOptions.hideMainToolbar )
    {
        if( wxAuiPaneInfo& mainToolbar = aAuiManager.GetPane( wxS( "TopMainToolbar" ) );
            mainToolbar.IsOk() )
        {
            mainToolbar.Hide();
        }
    }

    if( panes )
        aAuiManager.Update();
    else
        aFrame->Layout();

    // Last, so that the frame is complete when it takes its place in the workspace.
    new DOCUMENT_AGENT( aFrame, aOptions.document, hosted );

    return ribbon;
}


void KISTUDIO::AttachProjectManager( EDA_BASE_FRAME* aFrame, wxAuiManager& aAuiManager )
{
    SHELL_OPTIONS options;
    options.document = DOCUMENT::PROJECT;
    options.projectBrowser = false; // the manager has its own, richer project tree
    options.hideMainToolbar = false; // in this frame that name is the editor launcher bar
    options.homeGroups = {
        { _( "Project" ),
          { "kicad.Control.newProject", "kicad.Control.openProject", "kicad.Control.closeProject",
            "kicad.Control.archiveProject" } },
        { _( "Editors" ),
          { "kicad.Control.editSchematic", "kicad.Control.editSymbols", "kicad.Control.editPCB",
            "kicad.Control.editFootprints" } },
        { _( "Tools" ),
          { "kicad.Control.viewGerbers", "kicad.Control.convertImage",
            "kicad.Control.showCalculator", "kicad.Control.editDrawingSheet" } },
        { _( "Manage" ),
          { "kicad.Control.pluginContentManager", "common.SuiteControl.showSymbolLibTable",
            "common.SuiteControl.showFootprintLibTable", "common.SuiteControl.configurePaths",
            "common.SuiteControl.openPreferences" } },
    };

    // KiCad opens projects only; this opens a schematic, a board, a drawing sheet or a
    // Gerber file too, each as a tab (openFileInWorkspace).
    RIBBON_CUSTOM_BUTTON openFile;
    openFile.group = _( "Project" );
    openFile.label = _( "Open File" );
    openFile.help = _( "Open a schematic, board, project, drawing sheet or Gerber file in the "
                       "workspace" );
    openFile.icon = BITMAPS::directory_open;
    openFile.onClick = [aFrame]()
                       {
                           chooseFileToOpen( aFrame );
                       };
    openFile.afterAction = "kicad.Control.openProject";
    options.customButtons.push_back( std::move( openFile ) );

    AttachShell( aFrame, aAuiManager, options );

    if( ShellEnabled() && EMBED::Available() )
        hostPluginManager();

    // Started with a schematic or a board that has no project (ProjectOfArgument): opened
    // once the program is up.  KiCad reads its command line after creating this frame.
    if( ShellEnabled() )
        new PENDING_FILE_OPENER( aFrame );

    // A newer KiStudio on GitHub is looked for once the program is up (at most daily).
    if( ShellEnabled() )
        CheckForUpdatesLater( aFrame );
}


void KISTUDIO::AttachTool( EDA_BASE_FRAME* aFrame, wxAuiManager& aAuiManager, DOCUMENT aDocument )
{
    // The hooks are in the constructors of the frames; a frame of another kind made from
    // the same class stays an ordinary window.
    if( !ShellEnabled() || aFrame->GetName() != documentInfo( aDocument ).frameName )
        return;

    SHELL_OPTIONS options;
    options.document = aDocument;

    switch( aDocument )
    {
    case DOCUMENT::SYMBOL_EDITOR:
        options.inspectorCaption = _( "Symbol Inspector" );

        // The libraries belong with the files of the project, under the Projects pane, and
        // get the larger part of that column; the selection filter joins the Inspector.
        options.leftPanels = { wxS( "LibraryTree" ) };
        options.leftPanelShare = 2;
        options.rightPanels = { wxS( "SelectionFilter" ) };
        options.dockPropertyDialogs = true;
        options.homeGroups = {
            { _( "Library" ),
              { "eeschema.SymbolLibraryControl.newSymbol", "common.Control.save",
                "common.Control.saveAll", "common.Control.newLibrary",
                "common.Control.addLibrary" } },
            { _( "Draw" ),
              { "eeschema.SymbolDrawing.placeSymbolPin", "eeschema.SymbolDrawing.placeSymbolText",
                "eeschema.SymbolDrawing.drawSymbolTextBox",
                "eeschema.InteractiveDrawing.drawRectangle",
                "eeschema.InteractiveDrawing.drawCircle", "eeschema.InteractiveDrawing.drawArc",
                "eeschema.SymbolDrawing.drawSymbolLines",
                "eeschema.SymbolDrawing.drawSymbolPolygon",
                "eeschema.SymbolDrawing.placeSymbolAnchor" } },
            { _( "Symbol" ),
              { "eeschema.InteractiveEdit.symbolProperties", "eeschema.InteractiveEdit.pinTable",
                "eeschema.InspectionTool.checkSymbol" } },
            { _( "Schematic" ), { "eeschema.SymbolLibraryControl.addSymbolToSchematic" } },
            { _( "Zoom" ), { "common.Control.zoomFitScreen" } },
        };
        break;

    case DOCUMENT::FOOTPRINT_EDITOR:
        options.inspectorCaption = _( "Footprint Inspector" );
        options.leftPanels = { wxS( "Footprints" ) };
        options.leftPanelShare = 2;
        options.dockPropertyDialogs = true;
        options.homeGroups = {
            { _( "Library" ),
              { "pcbnew.ModuleEditor.newFootprint", "pcbnew.ModuleEditor.createFootprint",
                "common.Control.save", "common.Control.newLibrary",
                "common.Control.addLibrary" } },
            { _( "Place" ),
              { "pcbnew.PadTool.placePad", "pcbnew.InteractiveDrawing.line",
                "pcbnew.InteractiveDrawing.rectangle", "pcbnew.InteractiveDrawing.circle",
                "pcbnew.InteractiveDrawing.arc", "pcbnew.InteractiveDrawing.text",
                "pcbnew.InteractiveDrawing.setAnchor" } },
            { _( "Footprint" ),
              { "pcbnew.ModuleEditor.footprintProperties", "pcbnew.ModuleEditor.padTable",
                "pcbnew.PadTool.defaultPadProperties", "pcbnew.ModuleEditor.checkFootprint" } },
            { _( "Board" ),
              { "pcbnew.ModuleEditor.saveFootprintToBoard",
                "pcbnew.ModuleEditor.loadFootprintFromBoard" } },
            { _( "View" ), { "common.Control.zoomFitScreen", "common.Control.show3DViewer" } },
        };

        // The Inspector goes to the top of a column of its own on the right; the editor's
        // Appearance panel and selection filter, which are on the right already, join it
        // there.  Like the Inspector, only while they are where KiCad puts them.
        if( wxAuiPaneInfo& inspector = aAuiManager.GetPane( EDA_DRAW_FRAME::PropertiesPaneName() );
            inspector.IsOk() && inspector.IsDocked() && inspector.dock_direction == wxAUI_DOCK_LEFT )
        {
            int position = 1;

            for( const wxString& name : { wxString( wxS( "LayersManager" ) ),
                                          wxString( wxS( "SelectionFilter" ) ) } )
            {
                wxAuiPaneInfo& panel = aAuiManager.GetPane( name );

                if( panel.IsOk() && panel.IsDocked() && panel.dock_direction == wxAUI_DOCK_RIGHT )
                    panel.Layer( SIDE_PANEL_LAYER ).Row( 0 ).Position( position );

                ++position;
            }
        }

        break;

    case DOCUMENT::GERBER_VIEWER:
        options.homeGroups = {
            { _( "Open" ),
              { "gerbview.Control.openAutodetected", "gerbview.Control.openGerber",
                "gerbview.Control.openDrillFile", "gerbview.Control.openJobFile",
                "gerbview.Control.openZipFile" } },
            { _( "Layers" ),
              { "gerbview.Control.reloadAllLayers", "gerbview.Control.clearAllLayers" } },
            { _( "Inspect" ),
              { "common.Interactive.measureTool", "gerbview.Inspection.showDCodes",
                "gerbview.Inspection.showSource" } },
            { _( "Outputs" ), { "gerbview.Control.exportToPcbnew", "common.Control.print" } },
            { _( "View" ), { "common.Control.zoomFitScreen", "gerbview.Control.flipGerberView" } },
        };
        break;

    case DOCUMENT::DRAWING_SHEET:
        options.homeGroups = {
            { _( "File" ),
              { "common.Control.open", "common.Control.save", "common.Control.saveAs" } },
            { _( "Draw" ),
              { "plEditor.InteractiveDrawing.drawLine", "plEditor.InteractiveDrawing.drawRectangle",
                "plEditor.InteractiveDrawing.placeText", "plEditor.InteractiveDrawing.placeImage",
                "plEditor.InteractiveEdit.appendWorksheet" } },
            { _( "Page" ),
              { "common.Control.pageSettings", "plEditor.EditorControl.PreviewSettings",
                "plEditor.EditorControl.LayoutNormalMode",
                "plEditor.EditorControl.LayoutEditMode" } },
            { _( "Zoom" ), { "common.Control.zoomFitScreen" } },
        };
        break;

    default:
        // The image converter and the calculator have what their menus have.
        break;
    }

    AttachShell( aFrame, aAuiManager, options );
}


bool KISTUDIO::OpenTool( EDA_BASE_FRAME* aManager, const TOOL_EVENT& aRequest )
{
    // Only where the tool can be a tab; elsewhere it is the separate program it always was.
    if( !ShellEnabled() || !EMBED::Available() || !aManager || !aManager->GetToolManager() )
        return false;

    ACTION_MANAGER* actions = aManager->GetToolManager()->GetActionManager();

    for( const DOCUMENT_INFO& info : documentTable() )
    {
        if( info.toolFrame < 0 || !info.openAction || !actions )
            continue;

        const TOOL_ACTION* action = actions->FindAction( info.openAction );

        if( !action || !aRequest.IsAction( action ) )
            continue;

        // The module with the tool, next to the program.  KiCad builds the image converter
        // only as a program; the shell's build adds its module.
        // ("_gerbview.kiface" on Linux, "_gerbview.dll" on Windows.)
        wxFileName module( PATHS::GetExecutablePath(),
                           wxString::FromUTF8( KIFACE_PREFIX ) + wxString::FromUTF8( info.toolModule )
                                   + wxString::FromUTF8( KIFACE_SUFFIX ) );

        if( !module.FileExists() )
            return false;

        KIWAY_PLAYER* player = aManager->Kiway().Player( (FRAME_T) info.toolFrame, true );

        if( !player )
            return false;

        // A file to show (a Gerber or drill file, a drawing sheet): the one KiCad asks for,
        // or the one the Projects pane has left.
        wxString file;

        if( aRequest.HasParameter() && aRequest.Parameter<wxString*>() )
            file = *aRequest.Parameter<wxString*>();
        else
            wxGetEnv( PENDING_TOOL_FILE_VARIABLE, &file );

        wxUnsetEnv( PENDING_TOOL_FILE_VARIABLE );

        if( !file.IsEmpty() && wxFileName::FileExists( file ) )
        {
            std::vector<wxString> files{ file };

            player->OpenProjectFiles( files );
        }

        if( !player->IsShown() )
            player->Show( true );

        activateDocument( aManager, info.document );
        return true;
    }

    return false;
}


void KISTUDIO::SetView3dPlaceObserver( std::function<void( bool )> aObserver )
{
    s_view3dObserver = std::move( aObserver );
}


void KISTUDIO::Attach3DViewer( EDA_BASE_FRAME* aFrame, wxAuiManager& aAuiManager )
{
    // Only the 3D viewer of the board is a workspace document; the viewers of the footprint
    // editor and footprint chooser stay ordinary windows.
    if( aFrame->GetName() != documentInfo( DOCUMENT::VIEW3D ).frameName )
        return;

    SHELL_OPTIONS options;
    options.document = DOCUMENT::VIEW3D;
    options.homeGroups = {
        { _( "Board" ), { "3DViewer.Control.reloadBoard", "3DViewer.Control.toggleRaytacing" } },
        { _( "View" ),
          { "common.Control.zoomFitScreen", "3DViewer.Control.homeView",
            "3DViewer.Control.flipView", "3DViewer.Control.toggleOrtho" } },
        { _( "Direction" ),
          { "3DViewer.Control.viewTop", "3DViewer.Control.viewBottom",
            "3DViewer.Control.viewFront", "3DViewer.Control.viewBack",
            "3DViewer.Control.viewLeft", "3DViewer.Control.viewRight" } },
        { _( "Rotate" ),
          { "3DViewer.Control.rotateXclockwise", "3DViewer.Control.rotateXcounterclockwise",
            "3DViewer.Control.rotateYclockwise", "3DViewer.Control.rotateYcounterclockwise",
            "3DViewer.Control.rotateZclockwise", "3DViewer.Control.rotateZcounterclockwise" } },
        { _( "Outputs" ),
          { "3DViewer.Control.exportImage", "3DViewer.Control.copyToClipboard" } },
    };

    AttachShell( aFrame, aAuiManager, options );
}
