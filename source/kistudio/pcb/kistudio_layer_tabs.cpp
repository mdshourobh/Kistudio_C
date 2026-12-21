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

#include "pcb/kistudio_layer_tabs.h"

#include "shell/kistudio_theme.h"

#include <algorithm>
#include <array>
#include <cmath>

#include <board.h>
#include <lset.h>
#include <pcb_display_options.h>
#include <pcb_draw_panel_gal.h>
#include <pcb_edit_frame.h>
#include <pcb_painter.h>
#include <pgm_base.h>
#include <settings/color_settings.h>
#include <settings/common_settings.h>
#include <view/view.h>
#include <widgets/appearance_controls.h>
#include <hotkeys_basic.h>
#include <tool/actions.h>
#include <tool/tool_action.h>
#include <tool/tool_interactive.h>
#include <tool/tool_manager.h>
#include <tools/pcb_actions.h>

#include <wx/dcbuffer.h>
#include <wx/evtloop.h>

using namespace KISTUDIO;

namespace
{
const int POLL_INTERVAL_MS = 250;
const int WHEEL_SCROLL_DIP = 80;

// The steps of the opacity button, in percent of the other layers' own colour.
const std::array<int, 5> OPACITY_STEPS = { 100, 75, 50, 25, 0 };


/// True when the application is in its normal event loop: not loading a file, not in a dialog.
bool mainLoopIdle()
{
    wxEventLoopBase* loop = wxEventLoopBase::GetActive();

    return loop && loop->IsMain() && !loop->IsYielding();
}

// The strip's commands as KiCad actions: their shortcuts are listed and can be changed in
// Preferences > Hotkeys, like KiCad's own.  Their names start with "pcbnew." so that they
// are among the PCB editor's commands there.  Their texts are plain: KiCad translates an
// action's texts when it shows them.
TOOL_ACTION g_layerPrevAll( TOOL_ACTION_ARGS()
        .Name( "pcbnew.KiStudioLayerTabs.previousLayer" )
        .Scope( AS_GLOBAL )
        .DefaultHotkey( '[' )
        .FriendlyName( ( "Previous Layer (all layers)" ) )
        .Tooltip( ( "Make the previous layer of the layer tabs active, copper or not" ) ) );

TOOL_ACTION g_layerNextAll( TOOL_ACTION_ARGS()
        .Name( "pcbnew.KiStudioLayerTabs.nextLayer" )
        .Scope( AS_GLOBAL )
        .DefaultHotkey( ']' )
        .FriendlyName( ( "Next Layer (all layers)" ) )
        .Tooltip( ( "Make the next layer of the layer tabs active, copper or not" ) ) );

TOOL_ACTION g_otherLayersLessOpaque( TOOL_ACTION_ARGS()
        .Name( "pcbnew.KiStudioLayerTabs.otherLayersLessOpaque" )
        .Scope( AS_GLOBAL )
        .DefaultHotkey( MD_ALT + '[' )
        .FriendlyName( ( "Other Layers More Transparent" ) )
        .Tooltip( ( "Step the opacity of the layers other than the active one down: 100, 75, "
                     "50, 25, 0 %" ) ) );

TOOL_ACTION g_otherLayersMoreOpaque( TOOL_ACTION_ARGS()
        .Name( "pcbnew.KiStudioLayerTabs.otherLayersMoreOpaque" )
        .Scope( AS_GLOBAL )
        .DefaultHotkey( MD_ALT + ']' )
        .FriendlyName( ( "Other Layers More Opaque" ) )
        .Tooltip( ( "Step the opacity of the layers other than the active one up" ) ) );


/// The shortcut of an action as text, for a tooltip: " (Alt+[)", or nothing.
wxString shortcutOf( const TOOL_ACTION& aAction )
{
    const int key = aAction.GetHotKey();

    return key ? wxString::Format( wxS( " (%s)" ), KeyNameFromKeyCode( key ) ) : wxString();
}


/// Carries the actions above to the strip.  A tool of the PCB editor's tool manager,
/// added after KiCad's own tools.
class LAYER_TABS_TOOL : public TOOL_INTERACTIVE
{
public:
    explicit LAYER_TABS_TOOL( LAYER_TABS* aTabs ) :
            TOOL_INTERACTIVE( "kistudio.LayerTabsTool" ),
            m_tabs( aTabs )
    {
    }

    void Reset( RESET_REASON aReason ) override {}

    /// The tool manager reads the transitions when its tools are reset; this one is added
    /// after that, so it asks for them itself once.
    void Start() { setTransitions(); }

    void setTransitions() override
    {
        Go( &LAYER_TABS_TOOL::previousLayer, g_layerPrevAll.MakeEvent() );
        Go( &LAYER_TABS_TOOL::nextLayer, g_layerNextAll.MakeEvent() );
        Go( &LAYER_TABS_TOOL::lessOpaque, g_otherLayersLessOpaque.MakeEvent() );
        Go( &LAYER_TABS_TOOL::moreOpaque, g_otherLayersMoreOpaque.MakeEvent() );
    }

private:
    int previousLayer( const TOOL_EVENT& aEvent ) { m_tabs->StepActiveLayer( -1 ); return 0; }
    int nextLayer( const TOOL_EVENT& aEvent ) { m_tabs->StepActiveLayer( 1 ); return 0; }
    int lessOpaque( const TOOL_EVENT& aEvent ) { m_tabs->StepOtherLayersOpacity( 1 ); return 0; }
    int moreOpaque( const TOOL_EVENT& aEvent ) { m_tabs->StepOtherLayersOpacity( -1 ); return 0; }

    LAYER_TABS* m_tabs;
};
} // namespace


LAYER_TABS::LAYER_TABS( PCB_EDIT_FRAME* aFrame ) :
        wxWindow( aFrame, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE ),
        m_frame( aFrame ),
        m_activeLayer( UNDEFINED_LAYER ),
        m_otherOpacity( 100 ),
        m_tabsStart( 0 ),
        m_tabsEnd( 0 ),
        m_tabsWidth( 0 ),
        m_scroll( 0 ),
        m_hoverPart( PART::NONE ),
        m_hoverTab( -1 ),
        m_needScrollToActive( true )
{
    SetBackgroundStyle( wxBG_STYLE_PAINT );

    Bind( wxEVT_PAINT, &LAYER_TABS::onPaint, this );
    Bind( wxEVT_LEFT_DOWN, &LAYER_TABS::onLeftDown, this );
    Bind( wxEVT_LEFT_DCLICK, &LAYER_TABS::onLeftDown, this );
    Bind( wxEVT_RIGHT_DOWN, &LAYER_TABS::onRightDown, this );
    Bind( wxEVT_MOUSEWHEEL, &LAYER_TABS::onWheel, this );
    Bind( wxEVT_MOTION, &LAYER_TABS::onMotion, this );
    Bind( wxEVT_LEAVE_WINDOW, &LAYER_TABS::onLeave, this );
    Bind( wxEVT_SIZE, &LAYER_TABS::onSize, this );

    m_pollTimer.SetOwner( this );
    Bind( wxEVT_TIMER, &LAYER_TABS::onPollTimer, this, m_pollTimer.GetId() );
    m_pollTimer.Start( POLL_INTERVAL_MS );
}


LAYER_TABS::~LAYER_TABS()
{
    m_pollTimer.Stop();
}


int LAYER_TABS::GetPreferredHeight() const
{
    return GetCharHeight() + FromDIP( 16 );
}


int LAYER_TABS::otherLayersOpacity() const
{
    switch( m_frame->GetDisplayOptions().m_ContrastModeDisplay )
    {
    case HIGH_CONTRAST_MODE::HIDDEN:
        return 0;

    case HIGH_CONTRAST_MODE::DIMMED:
    {
        // KiCad's preference is how far the other layers are dimmed.
        COMMON_SETTINGS* common = PgmOrNull() ? Pgm().GetCommonSettings() : nullptr;
        double           dimming = common ? common->m_Appearance.hicontrast_dimming_factor : 0.8;

        return std::clamp( (int) std::lround( ( 1.0 - dimming ) * 100.0 ), 1, 99 );
    }

    default:
        return 100;
    }
}


bool LAYER_TABS::readBoardState()
{
    BOARD* board = m_frame->GetBoard();

    if( !board )
        return false;

    COLOR_SETTINGS* colours = m_frame->GetColorSettings();

    std::vector<TAB> tabs;

    for( PCB_LAYER_ID layer : board->GetEnabledLayers().UIOrder() )
    {
        TAB tab;
        tab.layer = layer;
        tab.name = board->GetLayerName( layer );
        tab.visible = board->IsLayerVisible( layer );
        tab.colour = colours ? colours->GetColor( layer ).ToColour() : wxColour( 128, 128, 128 );
        tabs.push_back( tab );
    }

    PCB_LAYER_ID activeLayer = m_frame->GetActiveLayer();
    int          otherOpacity = otherLayersOpacity();

    // Everything the strip draws, as one string to compare against the previous poll.
    wxString signature = wxString::Format( wxS( "%d|%d" ), (int) activeLayer, otherOpacity );

    for( const TAB& tab : tabs )
    {
        signature += wxString::Format( wxS( "|%d,%s,%d,%lu" ), (int) tab.layer, tab.name,
                                       (int) tab.visible, (unsigned long) tab.colour.GetRGB() );
    }

    if( signature == m_signature )
        return false;

    if( activeLayer != m_activeLayer || tabs.size() != m_tabs.size() )
        m_needScrollToActive = true;

    m_signature = signature;
    m_tabs = std::move( tabs );
    m_activeLayer = activeLayer;
    m_otherOpacity = otherOpacity;

    return true;
}


void LAYER_TABS::layout( wxDC& aDc )
{
    const wxSize size = GetClientSize();
    const int    margin = FromDIP( 3 );
    const int    gap = FromDIP( 3 );
    const int    buttonHeight = size.y - 2 * margin;
    const int    arrowWidth = FromDIP( 22 );

    aDc.SetFont( GetFont() );

    // Left: the active layer's colour, the opacity of the other layers, single-layer mode
    // and a pair of arrows.
    int x = margin;

    m_swatchRect = wxRect( x, margin, FromDIP( 46 ), buttonHeight );
    x = m_swatchRect.GetRight() + 1 + gap;

    m_opacityRect = wxRect( x, margin, aDc.GetTextExtent( wxS( "100%" ) ).x + FromDIP( 14 ),
                            buttonHeight );
    x = m_opacityRect.GetRight() + 1 + gap;

    m_singleLayerRect = wxRect( x, margin, aDc.GetTextExtent( wxS( "LS" ) ).x + FromDIP( 16 ),
                                buttonHeight );
    x = m_singleLayerRect.GetRight() + 1 + gap;

    m_stackupRect = wxRect( x, margin, aDc.GetTextExtent( _( "Stackup" ) ).x + FromDIP( 16 ),
                            buttonHeight );
    x = m_stackupRect.GetRight() + 1 + FromDIP( 8 );

    for( wxRect& arrow : m_leftArrows )
    {
        arrow = wxRect( x, margin, arrowWidth, buttonHeight );
        x = arrow.GetRight() + 1 + FromDIP( 1 );
    }

    m_tabsStart = x + FromDIP( 5 );

    // Right: the same pair of arrows.
    x = size.x - margin;

    for( int index = 1; index >= 0; --index )
    {
        x -= arrowWidth;
        m_rightArrows[index] = wxRect( x, margin, arrowWidth, buttonHeight );
        x -= FromDIP( 1 );
    }

    m_tabsEnd = std::max( m_tabsStart, x - FromDIP( 5 ) );

    // Tab widths use the bold font so that a tab does not change size when it becomes active.
    aDc.SetFont( GetFont().Bold() );

    int offset = 0;

    for( TAB& tab : m_tabs )
    {
        tab.offset = offset;
        tab.width = aDc.GetTextExtent( tab.name ).x + FromDIP( 36 );
        offset += tab.width + FromDIP( 2 );
    }

    m_tabsWidth = offset;
    aDc.SetFont( GetFont() );

    m_scroll = std::max( 0, std::min( m_scroll, m_tabsWidth - ( m_tabsEnd - m_tabsStart ) ) );
}


void LAYER_TABS::scrollToActive()
{
    const int visibleWidth = m_tabsEnd - m_tabsStart;

    for( const TAB& tab : m_tabs )
    {
        if( tab.layer != m_activeLayer )
            continue;

        if( tab.offset < m_scroll )
            m_scroll = tab.offset;
        else if( tab.offset + tab.width > m_scroll + visibleWidth )
            m_scroll = tab.offset + tab.width - visibleWidth;
    }

    m_scroll = std::max( 0, std::min( m_scroll, std::max( 0, m_tabsWidth - visibleWidth ) ) );
}


LAYER_TABS::PART LAYER_TABS::partAt( const wxPoint& aPosition, int& aTab ) const
{
    aTab = -1;

    if( m_swatchRect.Contains( aPosition ) )
        return PART::SWATCH;

    if( m_opacityRect.Contains( aPosition ) )
        return PART::OPACITY;

    if( m_singleLayerRect.Contains( aPosition ) )
        return PART::SINGLE_LAYER;

    if( m_stackupRect.Contains( aPosition ) )
        return PART::STACKUP;

    if( m_leftArrows[0].Contains( aPosition ) || m_rightArrows[0].Contains( aPosition ) )
        return PART::PREVIOUS;

    if( m_leftArrows[1].Contains( aPosition ) || m_rightArrows[1].Contains( aPosition ) )
        return PART::NEXT;

    if( aPosition.x < m_tabsStart || aPosition.x >= m_tabsEnd )
        return PART::NONE;

    const int position = aPosition.x - m_tabsStart + m_scroll;

    for( size_t index = 0; index < m_tabs.size(); ++index )
    {
        if( position >= m_tabs[index].offset
            && position < m_tabs[index].offset + m_tabs[index].width )
        {
            aTab = (int) index;
            return PART::TAB;
        }
    }

    return PART::NONE;
}


wxString LAYER_TABS::tipFor( PART aPart ) const
{
    switch( aPart )
    {
    case PART::SWATCH:
        return _( "Colour of the active layer" );

    case PART::OPACITY:
        return wxString::Format( _( "Opacity of the layers other than the active one.  Click "
                                    "to step down (100, 75, 50, 25, 0 %%)%s, right-click to "
                                    "step back up%s.  %s cycles normal, dimmed and hidden." ),
                                 shortcutOf( g_otherLayersLessOpaque ),
                                 shortcutOf( g_otherLayersMoreOpaque ),
                                 KeyNameFromKeyCode( ACTIONS::highContrastModeCycle.GetHotKey() ) );

    case PART::SINGLE_LAYER:
        return _( "Show the active layer only" );

    case PART::STACKUP:
        return _( "The layer stack: Board Setup > Board Stackup > Physical Stackup (number of "
                  "copper layers, thicknesses, materials).  The layers' names and which are in "
                  "use are on the Board Editor Layers page next to it." );

    case PART::PREVIOUS:
        return wxString::Format( _( "Make the previous layer active%s.  %s goes to the previous "
                                    "copper layer." ),
                                 shortcutOf( g_layerPrevAll ),
                                 KeyNameFromKeyCode( PCB_ACTIONS::layerPrev.GetHotKey() ) );

    case PART::NEXT:
        return wxString::Format( _( "Make the next layer active%s.  %s goes to the next copper "
                                    "layer." ),
                                 shortcutOf( g_layerNextAll ),
                                 KeyNameFromKeyCode( PCB_ACTIONS::layerNext.GetHotKey() ) );

    case PART::TAB:
        return _( "Click to make the layer active, right-click to show or hide it, scroll to "
                  "see more layers" );

    default:
        return wxEmptyString;
    }
}


void LAYER_TABS::drawButton( wxDC& aDc, const wxRect& aRect, PART aPart, bool aChecked,
                             const wxString& aLabel )
{
    const PALETTE& palette = Theme();
    const int      radius = FromDIP( CORNER_RADIUS_DIP );
    const bool     hovered = m_hoverPart == aPart && aRect.Contains( m_hoverPosition );

    aDc.SetPen( wxPen( aChecked ? palette.accent : palette.border ) );
    aDc.SetBrush( wxBrush( aChecked ? palette.accentSoft
                                    : ( hovered ? Veil( palette.text, 30 ) : palette.window ) ) );
    DrawGlass( aDc, aRect, radius );

    if( !aLabel.IsEmpty() )
    {
        aDc.SetFont( GetFont() );
        aDc.SetTextForeground( palette.text );

        const wxSize textSize = aDc.GetTextExtent( aLabel );

        aDc.DrawText( aLabel, aRect.x + ( aRect.width - textSize.x ) / 2,
                      aRect.y + ( aRect.height - textSize.y ) / 2 );
        return;
    }

    // An arrow head pointing left (previous) or right (next).
    const int direction = aPart == PART::PREVIOUS ? -1 : 1;
    const int reach = FromDIP( 4 );
    const int centreX = aRect.x + aRect.width / 2;
    const int centreY = aRect.y + aRect.height / 2;

    wxPoint arrow[3] = { wxPoint( centreX - direction * reach / 2, centreY - reach ),
                         wxPoint( centreX + direction * ( reach - reach / 2 ), centreY ),
                         wxPoint( centreX - direction * reach / 2, centreY + reach ) };

    aDc.SetPen( *wxTRANSPARENT_PEN );
    aDc.SetBrush( wxBrush( hovered ? palette.text : palette.textMuted ) );
    aDc.DrawPolygon( 3, arrow );
}


void LAYER_TABS::onPaint( wxPaintEvent& aEvent )
{
    wxAutoBufferedPaintDC dc( this );

    const PALETTE& palette = Theme();
    const wxColour barColour = palette.surface;
    const wxColour textColour = palette.textMuted;
    const wxColour activeTextColour = palette.text;
    const wxColour hiddenTextColour = palette.textFaint;

    const wxSize size = GetClientSize();
    const int    margin = FromDIP( 3 );
    const int    radius = FromDIP( CORNER_RADIUS_DIP );

    dc.SetBackground( wxBrush( barColour ) );
    dc.Clear();
    dc.SetFont( GetFont() );

    layout( dc );

    if( m_needScrollToActive )
    {
        scrollToActive();
        m_needScrollToActive = false;
    }

    // Layer tabs, clipped to the area between the fixed controls.
    dc.SetClippingRegion( m_tabsStart, 0, m_tabsEnd - m_tabsStart, size.y );

    for( size_t index = 0; index < m_tabs.size(); ++index )
    {
        const TAB& tab = m_tabs[index];
        const bool active = tab.layer == m_activeLayer;
        wxRect     rect( m_tabsStart + tab.offset - m_scroll, margin, tab.width,
                         size.y - 2 * margin );

        if( rect.GetRight() < m_tabsStart || rect.x > m_tabsEnd )
            continue;

        if( active )
        {
            // The active layer is a pill of glass tinted and outlined in its own colour.
            dc.SetPen( wxPen( tab.colour, FromDIP( 1 ) ) );
            dc.SetBrush( wxBrush( Veil( tab.colour, 52 ) ) );
            DrawGlass( dc, rect, radius );
        }
        else if( m_hoverPart == PART::TAB && (int) index == m_hoverTab )
        {
            dc.SetPen( *wxTRANSPARENT_PEN );
            dc.SetBrush( wxBrush( Veil( palette.text, 22 ) ) );
            DrawGlass( dc, rect, radius );
        }

        // Every tab carries a small dot in its layer's colour.
        const int dotSize = FromDIP( 8 );
        const int dotX = rect.x + FromDIP( 10 );

        dc.SetPen( *wxTRANSPARENT_PEN );
        dc.SetBrush( wxBrush( tab.visible ? tab.colour : hiddenTextColour ) );
        dc.DrawEllipse( dotX, rect.y + ( rect.height - dotSize ) / 2, dotSize, dotSize );

        dc.SetFont( active ? GetFont().Bold() : GetFont() );
        dc.SetTextForeground( !tab.visible ? hiddenTextColour
                                           : ( active ? activeTextColour : textColour ) );

        wxSize textSize = dc.GetTextExtent( tab.name );
        dc.DrawText( tab.name, dotX + dotSize + FromDIP( 6 ),
                     rect.y + ( rect.height - textSize.y ) / 2 );
    }

    dc.DestroyClippingRegion();

    // Fixed controls on both sides of the tabs.
    wxColour activeColour( 128, 128, 128 );

    for( const TAB& tab : m_tabs )
    {
        if( tab.layer == m_activeLayer )
            activeColour = tab.colour;
    }

    dc.SetPen( *wxTRANSPARENT_PEN );
    dc.SetBrush( wxBrush( activeColour ) );
    dc.DrawRoundedRectangle( m_swatchRect, radius );

    drawButton( dc, m_opacityRect, PART::OPACITY, m_otherOpacity > 0 && m_otherOpacity < 100,
                wxString::Format( wxS( "%d%%" ), m_otherOpacity ) );
    drawButton( dc, m_singleLayerRect, PART::SINGLE_LAYER, m_otherOpacity == 0, wxS( "LS" ) );
    drawButton( dc, m_stackupRect, PART::STACKUP, false, _( "Stackup" ) );

    for( const auto* arrows : { &m_leftArrows, &m_rightArrows } )
    {
        drawButton( dc, ( *arrows )[0], PART::PREVIOUS, false, wxEmptyString );
        drawButton( dc, ( *arrows )[1], PART::NEXT, false, wxEmptyString );
    }

    dc.SetPen( wxPen( palette.border ) );
    dc.DrawLine( 0, 0, size.x, 0 );
}


void LAYER_TABS::returnFocusToCanvas()
{
    if( m_frame->GetCanvas() )
        m_frame->GetCanvas()->SetFocus();
}


void LAYER_TABS::setOtherLayersOpacity( int aPercent )
{
    // These are KiCad's own display options for the layers that are not active: shown
    // normally, dimmed by the amount set in the preferences, or hidden.
    PCB_DISPLAY_OPTIONS options = m_frame->GetDisplayOptions();
    KIGFX::VIEW*        view = m_frame->GetCanvas() ? m_frame->GetCanvas()->GetView() : nullptr;

    if( aPercent >= 100 )
    {
        options.m_ContrastModeDisplay = HIGH_CONTRAST_MODE::NORMAL;
    }
    else if( aPercent <= 0 )
    {
        options.m_ContrastModeDisplay = HIGH_CONTRAST_MODE::HIDDEN;
    }
    else
    {
        options.m_ContrastModeDisplay = HIGH_CONTRAST_MODE::DIMMED;

        if( COMMON_SETTINGS* common = PgmOrNull() ? Pgm().GetCommonSettings() : nullptr )
            common->m_Appearance.hicontrast_dimming_factor = 1.0 - aPercent / 100.0;

        // The painter takes the amount when it loads the colours.
        if( view && view->GetPainter() && view->GetPainter()->GetSettings() )
            view->GetPainter()->GetSettings()->LoadColors( m_frame->GetColorSettings() );
    }

    m_frame->SetDisplayOptions( options );

    if( APPEARANCE_CONTROLS* appearance = m_frame->GetAppearancePanel() )
        appearance->UpdateDisplayOptions();

    if( view )
    {
        view->UpdateAllLayersColor();
        m_frame->GetCanvas()->Refresh();
    }
}


void LAYER_TABS::StepOtherLayersOpacity( int aDirection )
{
    const int current = otherLayersOpacity();

    if( aDirection > 0 )
    {
        // Down to the next step, and from nothing back to everything.
        for( int step : OPACITY_STEPS )
        {
            if( step < current )
            {
                setOtherLayersOpacity( step );
                return;
            }
        }

        setOtherLayersOpacity( OPACITY_STEPS.front() );
    }
    else
    {
        for( auto step = OPACITY_STEPS.rbegin(); step != OPACITY_STEPS.rend(); ++step )
        {
            if( *step > current )
            {
                setOtherLayersOpacity( *step );
                return;
            }
        }

        setOtherLayersOpacity( OPACITY_STEPS.back() );
    }
}


void LAYER_TABS::StepActiveLayer( int aDirection )
{
    if( m_tabs.empty() )
        return;

    const int count = (int) m_tabs.size();
    int       index = 0;

    for( int candidate = 0; candidate < count; ++candidate )
    {
        if( m_tabs[candidate].layer == m_activeLayer )
            index = candidate;
    }

    // Round and round: the last layer is followed by the first.
    index = ( index + aDirection + count ) % count;
    m_frame->SetActiveLayer( m_tabs[index].layer );
}


void LAYER_TABS::onLeftDown( wxMouseEvent& aEvent )
{
    if( !m_frame->GetBoard() )
        return;

    int tab = -1;

    switch( partAt( aEvent.GetPosition(), tab ) )
    {
    case PART::OPACITY:      StepOtherLayersOpacity( 1 );                             break;
    case PART::SINGLE_LAYER: setOtherLayersOpacity( m_otherOpacity == 0 ? 100 : 0 );  break;
    case PART::STACKUP:      ShowStackup();                                           return;
    case PART::PREVIOUS:     StepActiveLayer( -1 );                                   break;
    case PART::NEXT:         StepActiveLayer( 1 );                                    break;
    case PART::TAB:          m_frame->SetActiveLayer( m_tabs[tab].layer );            break;
    default:                                                                          break;
    }

    if( readBoardState() )
        Refresh();

    returnFocusToCanvas();
}


void LAYER_TABS::onRightDown( wxMouseEvent& aEvent )
{
    if( !m_frame->GetBoard() )
        return;

    int  tab = -1;
    PART part = partAt( aEvent.GetPosition(), tab );

    if( part == PART::OPACITY )
    {
        StepOtherLayersOpacity( -1 );
    }
    else if( part == PART::TAB )
    {
        // Same path as the eye icon in the Appearance panel, which keeps that panel in step.
        if( APPEARANCE_CONTROLS* appearance = m_frame->GetAppearancePanel() )
        {
            appearance->SetLayerVisible( m_tabs[tab].layer, !m_tabs[tab].visible );
            m_frame->GetCanvas()->Refresh();
        }
    }
    else
    {
        return;
    }

    if( readBoardState() )
        Refresh();

    returnFocusToCanvas();
}


void LAYER_TABS::onWheel( wxMouseEvent& aEvent )
{
    const int visibleWidth = m_tabsEnd - m_tabsStart;
    const int step = FromDIP( WHEEL_SCROLL_DIP ) * ( aEvent.GetWheelRotation() > 0 ? -1 : 1 );

    m_scroll = std::max( 0, std::min( m_scroll + step, std::max( 0, m_tabsWidth - visibleWidth ) ) );
    Refresh();
}


void LAYER_TABS::onMotion( wxMouseEvent& aEvent )
{
    int  tab = -1;
    PART part = partAt( aEvent.GetPosition(), tab );

    // The two pairs of arrows are the same parts; the position tells which one is under
    // the pointer.
    const bool sameButton = part == m_hoverPart && tab == m_hoverTab
                            && ( part != PART::PREVIOUS && part != PART::NEXT );

    m_hoverPosition = aEvent.GetPosition();

    if( part != m_hoverPart )
        SetToolTip( tipFor( part ) );

    if( !sameButton )
    {
        m_hoverPart = part;
        m_hoverTab = tab;
        Refresh();
    }
}


void LAYER_TABS::onLeave( wxMouseEvent& aEvent )
{
    if( m_hoverPart != PART::NONE )
    {
        m_hoverPart = PART::NONE;
        m_hoverTab = -1;
        Refresh();
    }
}


void LAYER_TABS::onSize( wxSizeEvent& aEvent )
{
    m_needScrollToActive = true;
    Refresh();
    aEvent.Skip();
}


void LAYER_TABS::onPollTimer( wxTimerEvent& aEvent )
{
    // The board is not safe to read while a file is being loaded.
    if( !IsShownOnScreen() || !mainLoopIdle() )
        return;

    if( readBoardState() )
        Refresh();
}


void LAYER_TABS::ShowStackup()
{
    // Once the click is over: the dialog waits for the user.
    CallAfter(
            [this]()
            {
                m_frame->ShowBoardSetupDialog( _( "Physical Stackup" ) );
            } );
}


void KISTUDIO::RegisterLayerTabsTool( PCB_EDIT_FRAME* aFrame, LAYER_TABS* aTabs )
{
    TOOL_MANAGER* toolManager = aFrame ? aFrame->GetToolManager() : nullptr;

    if( !toolManager || !aTabs || toolManager->FindTool( "kistudio.LayerTabsTool" ) )
        return;

    LAYER_TABS_TOOL* tool = new LAYER_TABS_TOOL( aTabs );

    toolManager->RegisterTool( tool );
    tool->Start();
}
