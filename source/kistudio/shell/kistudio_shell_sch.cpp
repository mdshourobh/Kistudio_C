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

#include "shell/kistudio_shell_sch.h"

#include "shell/kistudio_workspace.h"

#include <bitmaps.h>
#include <connection_graph.h>
#include <dialogs/dialog_color_picker.h>
#include <pgm_base.h>
#include <project.h>
#include <project/net_settings.h>
#include <project/project_file.h>
#include <sch_connection.h>
#include <sch_edit_frame.h>
#include <sch_item.h>
#include <sch_screen.h>
#include <sch_sheet_path.h>
#include <schematic.h>
#include <settings/settings_manager.h>
#include <tool/tool_manager.h>
#include <tools/sch_actions.h>
#include <tools/sch_selection_tool.h>
#include <view/view.h>
#include <widgets/wx_infobar.h>

#include <map>
#include <set>

#include <wx/aui/framemanager.h>
#include <wx/evtloop.h>
#include <wx/filename.h>
#include <wx/timer.h>
#include <wx/utils.h>
#include <wx/window.h>

using namespace KISTUDIO;

namespace
{
const int REQUEST_POLL_MS = 200;

// A schematic that is still being loaded does not have its sheets yet; a request is kept
// this long before the file is reported as not being part of the schematic.
const int REQUEST_PATIENCE_MS = 8000;


bool sameFile( const wxString& aLeft, const wxString& aRight )
{
    if( aLeft.IsEmpty() || aRight.IsEmpty() )
        return false;

    wxFileName left( aLeft );
    wxFileName right( aRight );

    left.MakeAbsolute();
    right.MakeAbsolute();

    return left.SameAs( right );
}


/**
 * The shell's presence in the schematic editor for sheet requests.  It is an invisible
 * child window, so it lives exactly as long as the frame.
 */
class SHEET_NAVIGATOR : public wxWindow
{
public:
    explicit SHEET_NAVIGATOR( SCH_EDIT_FRAME* aFrame ) :
            wxWindow( aFrame, wxID_ANY, wxDefaultPosition, wxSize( 0, 0 ) ),
            m_frame( aFrame ),
            m_requestSeen( 0 )
    {
        Hide();

        m_timer.SetOwner( this );
        Bind( wxEVT_TIMER, &SHEET_NAVIGATOR::onTimer, this, m_timer.GetId() );
        m_timer.Start( REQUEST_POLL_MS );
    }

    ~SHEET_NAVIGATOR() override { m_timer.Stop(); }

private:
    void onTimer( wxTimerEvent& aEvent )
    {
        wxString file;

        if( !wxGetEnv( PENDING_SHEET_VARIABLE, &file ) || file.IsEmpty() )
        {
            m_request.clear();
            return;
        }

        if( file != m_request )
        {
            m_request = file;
            m_requestSeen = wxGetLocalTimeMillis();
        }

        // Not while the frame is being opened, a file is being loaded or a dialog is up.
        wxEventLoopBase* loop = wxEventLoopBase::GetActive();

        if( !m_frame->IsShown() || !loop || !loop->IsMain() || loop->IsYielding() )
            return;

        if( showSheetOf( file ) )
        {
            wxUnsetEnv( PENDING_SHEET_VARIABLE );
        }
        else if( wxGetLocalTimeMillis() - m_requestSeen > REQUEST_PATIENCE_MS )
        {
            wxUnsetEnv( PENDING_SHEET_VARIABLE );

            m_frame->ShowInfoBarMsg( wxString::Format( _( "%s is not a sheet of this schematic." ),
                                                       wxFileName( file ).GetFullName() ),
                                     true );
        }
    }

    /// Switch to the first sheet (in page order) that is kept in the file.
    bool showSheetOf( const wxString& aFile )
    {
        SCHEMATIC& schematic = m_frame->Schematic();

        if( !schematic.IsValid() || !m_frame->GetToolManager() )
            return false;

        SCH_SHEET_LIST sheets = schematic.BuildSheetListSortedByPageNumbers();

        for( SCH_SHEET_PATH& sheet : sheets )
        {
            SCH_SCREEN* screen = sheet.LastScreen();

            if( !screen || !sameFile( screen->GetFileName(), aFile ) )
                continue;

            if( !( sheet == m_frame->GetCurrentSheet() ) )
            {
                m_frame->GetToolManager()->RunAction<SCH_SHEET_PATH*>( SCH_ACTIONS::changeSheet,
                                                                      &sheet );
            }

            return true;
        }

        return false;
    }

    SCH_EDIT_FRAME* m_frame;
    wxTimer         m_timer;
    wxString        m_request;
    wxLongLong      m_requestSeen;
};
} // namespace


void KISTUDIO::AttachSheetNavigator( SCH_EDIT_FRAME* aFrame )
{
    new SHEET_NAVIGATOR( aFrame );
}


// ---------------------------------------------------------------------------------------
// Net Color: one colour for a net, in the schematic and on the board
// ---------------------------------------------------------------------------------------

KIGFX::COLOR4D KISTUDIO::NetColor( const SCH_ITEM* aItem, const KIGFX::COLOR4D& aNetclassColor )
{
    const SCHEMATIC* schematic = aItem ? aItem->Schematic() : nullptr;

    if( !schematic || !schematic->IsValid() )
        return aNetclassColor;

    const std::shared_ptr<NET_SETTINGS>& settings = schematic->Project().GetProjectFile().NetSettings();

    // The usual case: no net of the project has a colour of its own.
    if( !settings || settings->GetNetColorAssignments().empty() )
        return aNetclassColor;

    const SCH_CONNECTION* connection = aItem->Connection();

    if( !connection || connection->IsBus() )
        return aNetclassColor;

    const std::map<wxString, KIGFX::COLOR4D>& colors = settings->GetNetColorAssignments();
    auto                                      found = colors.find( connection->Name() );

    if( found == colors.end() || found->second == KIGFX::COLOR4D::UNSPECIFIED )
        return aNetclassColor;

    // The schematic has no see-through colours.
    KIGFX::COLOR4D color = found->second;
    color.a = 1.0;
    return color;
}


namespace
{
/// The nets of a connection: itself, or for a bus the nets it carries.
void collectNets( const SCH_CONNECTION* aConnection, std::set<wxString>& aNets )
{
    if( !aConnection )
        return;

    if( !aConnection->IsBus() )
    {
        if( !aConnection->Name().IsEmpty() )
            aNets.insert( aConnection->Name() );

        return;
    }

    for( const std::shared_ptr<SCH_CONNECTION>& member : aConnection->Members() )
        collectNets( member.get(), aNets );
}


/// Net Color: ask for a colour for the nets of what is selected and give it to them, in
/// the project, where the board reads it too.  "Clear Color" in the dialog takes it away.
void chooseNetColor( SCH_EDIT_FRAME* aFrame )
{
    SCH_SELECTION_TOOL* selectionTool =
            aFrame->GetToolManager() ? aFrame->GetToolManager()->GetTool<SCH_SELECTION_TOOL>()
                                     : nullptr;

    if( !selectionTool || !aFrame->Schematic().IsValid() )
        return;

    std::set<wxString> nets;

    for( EDA_ITEM* item : selectionTool->GetSelection() )
    {
        if( SCH_ITEM* schItem = dynamic_cast<SCH_ITEM*>( item ) )
            collectNets( schItem->Connection(), nets );
    }

    if( nets.empty() )
    {
        aFrame->ShowInfoBarMsg( _( "Net Color: select a wire, a label or a pin of the net first." ),
                                true );
        return;
    }

    std::shared_ptr<NET_SETTINGS>& settings = aFrame->Prj().GetProjectFile().NetSettings();

    if( !settings )
        return;

    // Start from the colour the (first) net has, or from a colour that stands out.
    KIGFX::COLOR4D current( 1.0, 0.45, 0.0, 1.0 );

    for( const wxString& net : nets )
    {
        auto found = settings->GetNetColorAssignments().find( net );

        if( found != settings->GetNetColorAssignments().end()
            && found->second != KIGFX::COLOR4D::UNSPECIFIED )
        {
            current = found->second;
            break;
        }
    }

    DIALOG_COLOR_PICKER dialog( aFrame, current, false, nullptr, KIGFX::COLOR4D::UNSPECIFIED );

    dialog.SetTitle( nets.size() == 1 ? wxString::Format( _( "Color of Net %s" ), *nets.begin() )
                                      : wxString::Format( _( "Color of %zu Nets" ), nets.size() ) );

    if( dialog.ShowModal() != wxID_OK )
        return;

    const KIGFX::COLOR4D chosen = dialog.GetColor();

    // The assignments with these nets changed.  A net without a colour has no entry.
    std::map<wxString, KIGFX::COLOR4D> colors = settings->GetNetColorAssignments();

    for( const wxString& net : nets )
    {
        if( chosen == KIGFX::COLOR4D::UNSPECIFIED )
            colors.erase( net );
        else
            colors[net] = chosen;
    }

    settings->ClearNetColorAssignments();

    for( const auto& [net, color] : colors )
        settings->SetNetColorAssignment( net, color );

    // In the project file now, so that it is there whichever editor is saved or closed first.
    Pgm().GetSettingsManager().SaveProject();

    // The PCB editor, when it is open, shows the colour on the board (kistudio_shell_pcb.cpp).
    wxString pending;
    wxGetEnv( NET_COLORS_PENDING_VARIABLE, &pending );

    for( const wxString& net : nets )
        pending << net << wxS( "\n" );

    wxSetEnv( NET_COLORS_PENDING_VARIABLE, pending );

    // The wires, junctions and labels of the nets are drawn again.
    if( aFrame->GetCanvas() && aFrame->GetCanvas()->GetView() )
    {
        aFrame->GetCanvas()->GetView()->UpdateAllItems( KIGFX::REPAINT );
        aFrame->GetCanvas()->Refresh();
    }
}
} // namespace


void KISTUDIO::AttachSchematicEditor( EDA_BASE_FRAME* aFrame, wxAuiManager& aAuiManager )
{
    if( !ShellEnabled() )
        return;

    SHELL_OPTIONS options;
    options.document = DOCUMENT::SCHEMATIC;
    options.inspectorCaption = _( "SCH Inspector" );

    // KiCad's names for the schematic editor's panels that start out on the left.  The
    // sheets of the schematic belong with the files of the project: the hierarchy shares
    // the left side with the Projects pane.  The others join the Inspector on the right.
    options.leftPanels = { wxS( "SchematicHierarchy" ) };
    options.rightPanels = { wxS( "NetNavigator" ), wxS( "SelectionFilter" ) };

    // "Symbol Properties", "Label Properties" and the like open in the right column.
    options.dockPropertyDialogs = true;
    options.homeGroups = {
        { _( "Project" ),
          { "common.Control.save", "eeschema.EditorControl.schematicSetup",
            "common.Control.updatePcbFromSchematic" } },
        { _( "Place" ),
          { "eeschema.InteractiveDrawing.placeSymbol",
            "eeschema.InteractiveDrawing.placePowerSymbol",
            "eeschema.InteractiveDrawingLineWireBus.drawWires",
            "eeschema.InteractiveDrawingLineWireBus.drawBuses",
            "eeschema.InteractiveDrawing.placeLabel",
            "eeschema.InteractiveDrawing.placeGlobalLabel",
            "eeschema.InteractiveDrawing.placeJunction",
            "eeschema.InteractiveDrawing.placeNoConnect",
            "eeschema.InteractiveDrawing.drawSheet" } },
        { _( "Annotate" ),
          { "eeschema.EditorControl.annotate", "eeschema.EditorControl.editSymbolFields",
            "eeschema.EditorControl.assignFootprints" } },
        { _( "Inspect" ), { "eeschema.InspectionTool.runERC" } },
        { _( "Outputs" ), { "eeschema.EditorControl.generateBOM", "common.Control.plot" } },
        { _( "Zoom" ), { "common.Control.zoomFitScreen" } },
    };

    // Net Color: one colour for a net here and on the board.
    if( SCH_EDIT_FRAME* editor = dynamic_cast<SCH_EDIT_FRAME*>( aFrame ) )
    {
        RIBBON_CUSTOM_BUTTON netColor;
        netColor.group = _( "Inspect" );
        netColor.label = _( "Net Color" );
        netColor.help = _( "Give the net of the selected wire, label or pin a colour, in the "
                           "schematic and on the board.  Clear Color in the colour dialog "
                           "takes it away again" );
        netColor.icon = BITMAPS::color_materials;
        netColor.afterAction = "eeschema.InspectionTool.runERC";
        netColor.onClick = [editor]()
                           {
                               // Once the click is over: the colour dialog waits.
                               editor->CallAfter( [editor]() { chooseNetColor( editor ); } );
                           };
        options.customButtons.push_back( std::move( netColor ) );
    }

    AttachShell( aFrame, aAuiManager, options );

    // The hook is in SCH_EDIT_FRAME's constructor, so the frame is a schematic editor.
    if( SCH_EDIT_FRAME* editor = dynamic_cast<SCH_EDIT_FRAME*>( aFrame ) )
        AttachSheetNavigator( editor );
}
