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

#include "shell/kistudio_shell_pcb.h"

#include "pcb/kistudio_design_browser.h"
#include "pcb/kistudio_layer_tabs.h"
#include "shell/kistudio_workspace.h"

#include <algorithm>
#include <cmath>

#include <3d_canvas/board_adapter.h>
#include <3d_canvas/eda_3d_canvas.h>
#include <3d_viewer/eda_3d_viewer_frame.h>
#include <bitmaps.h>
#include <class_draw_panel_gal.h>
#include <eda_base_frame.h>
#include <eda_draw_frame.h>
#include <gal/3d/camera.h>
#include <gal/graphics_abstraction_layer.h>
#include <pcb_edit_frame.h>
#include <view/view.h>

#include <wx/aui/framemanager.h>
#include <wx/timer.h>
#include <wx/window.h>

using namespace KISTUDIO;

namespace
{
// The tangent of half the 3D camera's field of view (45 degrees).  KiCad's camera shows,
// in both of its projections, this much of the plane it looks at: its distance from the
// plane times its zoom, times this, above and below the middle of the picture.
const float HALF_FIELD_TANGENT = 0.41421356f;

// How far in the 3D view may go to match a close 2D view.  KiCad's own limit is 0.02; a
// parallel projection draws the same at any distance, so it can go closer.
const float CLOSEST_ZOOM = 0.0005f;

const int FOLLOW_TICK_MS = 50;

// The 3D view is given the 2D view once the board is in its scene (it is loaded when the
// view is first drawn), and once more if its size settles afterwards.
const int FOLLOW_PATIENCE_TICKS = 600;
const int FOLLOW_SETTLE_TICKS = 20;


/// What a view of the board shows: the point of the board in the middle of the picture,
/// and how much of the board one pixel is.  Board units, Y down, as in the editor.
struct BOARD_VIEW
{
    VECTOR2D centre;
    double   unitsPerPixel = 0.0;
};


bool readBoardView( PCB_EDIT_FRAME* aFrame, BOARD_VIEW& aBoardView )
{
    EDA_DRAW_PANEL_GAL* canvas = aFrame->GetCanvas();
    KIGFX::VIEW*        view = canvas ? canvas->GetView() : nullptr;
    KIGFX::GAL*         gal = view ? view->GetGAL() : nullptr;
    const int           pixels = gal ? gal->GetScreenPixelSize().y : 0;

    if( pixels <= 0 )
        return false;

    const BOX2D shown = view->GetViewport();

    aBoardView.centre = shown.Centre();
    aBoardView.unitsPerPixel = shown.GetHeight() / pixels;

    return aBoardView.unitsPerPixel > 0.0;
}


void applyBoardView( PCB_EDIT_FRAME* aFrame, const BOARD_VIEW& aWanted )
{
    BOARD_VIEW now;

    if( !readBoardView( aFrame, now ) || aWanted.unitsPerPixel <= 0.0 )
        return;

    KIGFX::VIEW* view = aFrame->GetCanvas()->GetView();

    view->SetScale( view->GetScale() * now.unitsPerPixel / aWanted.unitsPerPixel );
    view->SetCenter( aWanted.centre );
    aFrame->GetCanvas()->Refresh();
}


/// The 3D viewer's scene: true once the board is in it.  The scene has the board scaled
/// to a fixed size and its Y axis up.
bool sceneOf( EDA_3D_VIEWER_FRAME* aViewer, double& aUnitsToScene, int& aPixels, float& aDistance )
{
    EDA_3D_CANVAS* canvas = aViewer ? aViewer->GetCanvas() : nullptr;

    if( !canvas || !aViewer->IsShown() || canvas->IsReloadRequestPending()
        || !aViewer->GetAdapter().GetBBox().IsInitialized() )
    {
        return false;
    }

    aUnitsToScene = aViewer->GetAdapter().BiuTo3dUnits();
    aPixels = canvas->GetNativePixelSize().y;
    aDistance = glm::length( aViewer->GetCurrentCamera().GetCameraInitPos() );

    return aUnitsToScene > 0.0 && aPixels > 0 && aDistance > 0.0f;
}


/// Have the 3D view look straight down at the same point of the board, from where it
/// shows as much of it, as a 2D view.
bool applyToView3d( EDA_3D_VIEWER_FRAME* aViewer, const BOARD_VIEW& aBoardView )
{
    double toScene = 0.0;
    int    pixels = 0;
    float  distance = 0.0f;

    if( !sceneOf( aViewer, toScene, pixels, distance ) )
        return false;

    CAMERA& camera = aViewer->GetCurrentCamera();

    // Straight down at the point, the picture's middle on it: the camera's own way of
    // going to a view, taken to its end at once.
    camera.SetT0_and_T1_current_T();
    camera.Reset_T1();

    SFVEC3F lookAt = camera.GetLookAtPos_T1();

    lookAt.x = (float) ( aBoardView.centre.x * toScene );
    lookAt.y = (float) ( -aBoardView.centre.y * toScene );
    camera.SetLookAtPos_T1( lookAt );
    camera.Interpolate( 1.0f );

    // The height of the board that the picture shows, in the scene, gives the zoom.
    const float height = (float) ( aBoardView.unitsPerPixel * pixels * toScene );
    float       zoom = height / ( 2.0f * distance * HALF_FIELD_TANGENT );

    if( camera.GetProjection() == PROJECTION_TYPE::ORTHO && zoom < camera.GetMinZoom() )
        camera.SetMinZoom( std::max( zoom, CLOSEST_ZOOM ) );

    zoom = std::clamp( zoom, camera.GetMinZoom(), camera.GetMaxZoom() );

    if( zoom != camera.GetZoom() )
        camera.Zoom( camera.GetZoom() / zoom );

    aViewer->GetCanvas()->Request_refresh();
    return true;
}


/// The part of the board the 3D view shows, when it looks straight down at it.  False
/// when the view has been turned: it shows no rectangle of the board then.
bool readView3d( EDA_3D_VIEWER_FRAME* aViewer, BOARD_VIEW& aBoardView )
{
    double toScene = 0.0;
    int    pixels = 0;
    float  distance = 0.0f;

    if( !sceneOf( aViewer, toScene, pixels, distance ) )
        return false;

    CAMERA&         camera = aViewer->GetCurrentCamera();
    const glm::mat4 rotation = camera.GetRotationMatrix();

    for( int column = 0; column < 4; ++column )
    {
        for( int row = 0; row < 4; ++row )
        {
            if( std::abs( rotation[column][row] - ( column == row ? 1.0f : 0.0f ) ) > 1e-3f )
                return false;
        }
    }

    // Unturned, the camera shows the point it looks at, moved by where it has been panned.
    const SFVEC3F middle = camera.GetLookAtPos() - camera.GetCameraPos();
    const float   height = 2.0f * distance * camera.GetZoom() * HALF_FIELD_TANGENT;

    aBoardView.centre = VECTOR2D( middle.x / toScene, -middle.y / toScene );
    aBoardView.unitsPerPixel = height / toScene / pixels;

    return aBoardView.unitsPerPixel > 0.0;
}


/**
 * Keeps the board in 3D, in the PCB tab, on what the 2D board shows: an invisible child of
 * the PCB editor's frame.  Switching to 3D gives the 3D view the 2D view's place and zoom,
 * looking straight down; switching back gives the 2D view what the 3D view was moved to,
 * as long as that is still a view from straight above.
 */
class VIEW3D_FOLLOWER : public wxWindow
{
public:
    explicit VIEW3D_FOLLOWER( PCB_EDIT_FRAME* aFrame ) :
            wxWindow( aFrame, wxID_ANY, wxDefaultPosition, wxSize( 0, 0 ) ),
            m_frame( aFrame ),
            m_ticks( 0 ),
            m_settleTicks( 0 ),
            m_appliedPixels( 0 ),
            m_given( false )
    {
        Hide();

        m_timer.SetOwner( this );
        Bind( wxEVT_TIMER, &VIEW3D_FOLLOWER::onTimer, this, m_timer.GetId() );
    }

    ~VIEW3D_FOLLOWER() override { m_timer.Stop(); }

    /// The PCB tab now shows the board in 3D.
    void Shown3d()
    {
        m_given = false;

        if( !readBoardView( m_frame, m_wanted ) )
            return;

        m_ticks = 0;
        m_settleTicks = 0;
        m_appliedPixels = 0;
        m_timer.Start( FOLLOW_TICK_MS );
        give();
    }

    /// The PCB tab is about to show the 2D board again.
    void Showing2d()
    {
        m_timer.Stop();

        BOARD_VIEW shown;

        // Only what the user has done in the 3D view goes back: a 3D view that could not
        // go as close as the 2D view was must not change the 2D view.
        if( !m_given || !readView3d( m_frame->Get3DViewerFrame(), shown ) || sameAs( shown, m_givenAs ) )
            return;

        applyBoardView( m_frame, shown );
    }

private:
    static bool sameAs( const BOARD_VIEW& aLeft, const BOARD_VIEW& aRight )
    {
        // Within a pixel, and within a thousandth of the zoom.
        const double pixel = std::max( aLeft.unitsPerPixel, aRight.unitsPerPixel );

        return std::abs( aLeft.centre.x - aRight.centre.x ) < pixel
               && std::abs( aLeft.centre.y - aRight.centre.y ) < pixel
               && std::abs( aLeft.unitsPerPixel - aRight.unitsPerPixel ) < pixel * 1e-3;
    }

    bool give()
    {
        EDA_3D_VIEWER_FRAME* viewer = m_frame->Get3DViewerFrame();

        if( !applyToView3d( viewer, m_wanted ) )
            return false;

        m_given = readView3d( viewer, m_givenAs );
        m_appliedPixels = viewer->GetCanvas()->GetNativePixelSize().y;
        return true;
    }

    void onTimer( wxTimerEvent& aEvent )
    {
        EDA_3D_VIEWER_FRAME* viewer = m_frame->Get3DViewerFrame();

        if( !viewer || ++m_ticks > FOLLOW_PATIENCE_TICKS )
        {
            m_timer.Stop();
            return;
        }

        if( m_appliedPixels == 0 )
        {
            // The board is not in the scene yet.
            give();
            return;
        }

        // The viewer is laid out for its place a moment after it is shown there.
        if( viewer->GetCanvas()->GetNativePixelSize().y != m_appliedPixels )
            give();

        if( ++m_settleTicks > FOLLOW_SETTLE_TICKS )
            m_timer.Stop();
    }

    PCB_EDIT_FRAME* m_frame;
    wxTimer         m_timer;
    BOARD_VIEW      m_wanted;        ///< the 2D view when the tab switched to 3D
    BOARD_VIEW      m_givenAs;       ///< what the 3D view showed once it was given that
    int             m_ticks;
    int             m_settleTicks;
    int             m_appliedPixels; ///< the height of the 3D picture it was given for
    bool            m_given;
};
} // namespace


void KISTUDIO::AttachPcbEditor( PCB_EDIT_FRAME* aFrame, wxAuiManager& aAuiManager )
{
    if( !ShellEnabled() )
        return;

    // The hand-arranged Home page; every entry is a KiCad action referred to by name.
    SHELL_OPTIONS options;
    options.document = DOCUMENT::PCB;
    options.inspectorCaption = _( "PCB Inspector" );

    // "Footprint Properties", "Track & Via Properties" and the like open in the right
    // column, as in the schematic editor.
    options.dockPropertyDialogs = true;
    options.homeGroups = {
        { _( "Project" ),
          { "common.Control.save", "common.Control.updatePcbFromSchematic",
            "pcbnew.EditorControl.boardSetup" } },
        { _( "Place" ),
          { "pcbnew.EditorControl.placeFootprint", "pcbnew.InteractiveDrawing.via",
            "pcbnew.InteractiveDrawing.zone", "pcbnew.InteractiveDrawing.text",
            "pcbnew.InteractiveDrawing.line" } },
        { _( "Route" ),
          { "pcbnew.InteractiveRouter.SingleTrack", "pcbnew.InteractiveRouter.DiffPair" } },
        { _( "Inspect" ), { "pcbnew.DRCTool.runDRC", "common.Interactive.measureTool" } },
        { _( "Outputs" ), { "pcbnew.EditorControl.generateGerbers", "common.Control.plot" } },
        { _( "View" ), { "common.Control.zoomFitScreen", "common.Control.show3DViewer" } },
    };

    // Fabrication: what turns a finished board into files for the manufacturer.  KiCad
    // has these under File > Fabrication Outputs, File > Export, File > Plot, Inspect and
    // Edit; the page has them side by side, in the order they are usually done.
    RIBBON_PAGE fabrication;
    fabrication.title = _( "Fabrication" );
    fabrication.beforeLast = 2; // before Preferences and Help, after Tools
    fabrication.groups = {
        { _( "Check" ),
          { "pcbnew.DRCTool.runDRC", "pcbnew.ZoneFiller.zoneFillAll",
            "pcbnew.InspectionTool.ShowBoardStatistics", "pcbnew.EditorControl.boardSetup" },
          { { "pcbnew.InspectionTool.ShowBoardStatistics", _( "Board Statistics" ) } } },
        { _( "Manufacturing Files" ),
          { "pcbnew.EditorControl.generateGerbers", "pcbnew.EditorControl.generateDrillFiles",
            "pcbnew.EditorControl.generateIPC2581File", "pcbnew.EditorControl.generateODBPPFile",
            "pcbnew.EditorControl.generateD356File" },
          { { "pcbnew.EditorControl.generateIPC2581File", _( "IPC-2581 (.xml)" ) },
            { "pcbnew.EditorControl.generateODBPPFile", _( "ODB++" ) },
            { "pcbnew.EditorControl.generateD356File", _( "IPC-D-356 Netlist" ) } } },
        { _( "Assembly" ),
          { "pcbnew.EditorControl.generatePosFile", "pcbnew.EditorControl.generateBOM",
            "pcbnew.EditorControl.generateReportFile" },
          { { "pcbnew.EditorControl.generatePosFile", _( "Component Placement (.pos)" ) } } },
        { _( "Drawings" ),
          { "common.Control.plot", "common.Control.print", "common.Control.pageSettings" },
          {} },
        { _( "3D and Mechanical" ),
          { "pcbnew.EditorControl.exportSTEP", "pcbnew.EditorControl.exportVRML",
            "pcbnew.EditorControl.exportIDF" },
          { { "pcbnew.EditorControl.exportSTEP", _( "STEP / GLB / STL" ) },
            { "pcbnew.EditorControl.exportVRML", _( "VRML" ) },
            { "pcbnew.EditorControl.exportIDF", _( "IDFv3" ) } } },
        { _( "Other Formats" ),
          { "pcbnew.EditorControl.exportGenCAD", "pcbnew.EditorControl.exportSpecctraDSN",
            "pcbnew.EditorControl.exportHyperlynx",
            "pcbnew.EditorControl.exportFootprintAssociations" },
          { { "pcbnew.EditorControl.exportGenCAD", _( "GenCAD" ) },
            { "pcbnew.EditorControl.exportSpecctraDSN", _( "Specctra DSN" ) },
            { "pcbnew.EditorControl.exportFootprintAssociations",
              _( "Footprint Association (.cmp)" ) } } },
    };
    options.pages.push_back( fabrication );

    // The Design panel: everything on the board, by sheet, as a bill of materials, by net,
    // layer and kind, for choosing items to edit together.  It shares the left column with
    // the Projects pane (the column's layer, 9, is the workspace's PROJECTS_LAYER).
    DESIGN_BROWSER* design = new DESIGN_BROWSER( aFrame );

    aAuiManager.AddPane( design, EDA_PANE().Palette().Name( DESIGN_PANE_NAME )
                                         .Caption( _( "Design" ) )
                                         .Left().Layer( 9 ).Row( 0 ).Position( 1 )
                                         .MinSize( aFrame->FromDIP( wxSize( 160, 120 ) ) )
                                         .BestSize( aFrame->FromDIP( wxSize( 260, 500 ) ) )
                                         .FloatingSize( aFrame->FromDIP( wxSize( 300, 600 ) ) )
                                         .CloseButton( true )
                                         .DestroyOnClose( false ) );

    RIBBON_CUSTOM_BUTTON designButton;
    designButton.group = _( "View" );
    designButton.label = _( "Design Panel" );
    designButton.help = _( "Show or hide the Design panel: components by sheet or as a bill of "
                           "materials, nets, tracks, text and graphics, to select and edit "
                           "together" );
    designButton.icon = BITMAPS::list_nets;
    designButton.afterAction = "common.Control.show3DViewer";
    designButton.isChecked = [aFrame]()
                             {
                                 wxAuiManager* manager = wxAuiManager::GetManager( aFrame );
                                 return manager && manager->GetPane( DESIGN_PANE_NAME ).IsShown();
                             };
    designButton.onClick = [aFrame]()
                           {
                               wxAuiManager* manager = wxAuiManager::GetManager( aFrame );

                               if( !manager )
                                   return;

                               wxAuiPaneInfo& pane = manager->GetPane( DESIGN_PANE_NAME );

                               if( pane.IsOk() )
                               {
                                   pane.Show( !pane.IsShown() );
                                   manager->Update();
                               }
                           };
    options.customButtons.push_back( std::move( designButton ) );

    // Layer tabs directly under the canvas (layer 0 keeps them between the side panes).
    LAYER_TABS* layerTabs = new LAYER_TABS( aFrame );
    const int   layerTabsHeight = layerTabs->GetPreferredHeight();

    aAuiManager.AddPane( layerTabs, EDA_PANE().Name( wxS( "KiStudioLayerTabs" ) )
                                            .Bottom().Layer( 0 )
                                            .CaptionVisible( false )
                                            .DockFixed( true )
                                            .Movable( false )
                                            .Resizable( true )
                                            .MinSize( -1, layerTabsHeight )
                                            .BestSize( -1, layerTabsHeight ) );

    // The Inspector joins the right-hand column at the top; keep KiCad's own panes below it.
    if( wxAuiPaneInfo& inspector = aAuiManager.GetPane( EDA_DRAW_FRAME::PropertiesPaneName() );
        inspector.IsOk() && inspector.IsDocked() && inspector.dock_direction == wxAUI_DOCK_LEFT )
    {
        aAuiManager.GetPane( wxS( "LayersManager" ) ).Position( 1 );
        aAuiManager.GetPane( wxS( "SelectionFilter" ) ).Position( 2 );
    }

    AttachShell( aFrame, aAuiManager, options );

    // The board in 3D, in this tab, shows what the 2D board shows (and the other way).
    VIEW3D_FOLLOWER* follower = new VIEW3D_FOLLOWER( aFrame );

    follower->SetName( wxS( "KiStudioView3dFollower" ) );

    SetView3dPlaceObserver(
            []( bool aShown3d )
            {
                // The frame of the moment: the observer outlives a PCB editor that is closed.
                wxWindow*        board = wxWindow::FindWindowByName( PCB_EDIT_FRAME_NAME );
                VIEW3D_FOLLOWER* current =
                        board ? dynamic_cast<VIEW3D_FOLLOWER*>(
                                        wxWindow::FindWindowByName( wxS( "KiStudioView3dFollower" ), board ) )
                              : nullptr;

                if( !current )
                    return;

                if( aShown3d )
                    current->Shown3d();
                else
                    current->Showing2d();
            } );
}
