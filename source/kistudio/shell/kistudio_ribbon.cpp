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

#include "shell/kistudio_ribbon.h"

#include "shell/kistudio_brand.h"
#include "shell/kistudio_search.h"
#include "shell/kistudio_theme.h"

#include <algorithm>
#include <memory>

#include <eda_base_frame.h>
#include <eda_draw_frame.h>
#include <hotkeys_basic.h>
#include <pgm_base.h>
#include <reporter.h>
#include <settings/common_settings.h>
#include <widgets/kistatusbar.h>
#include <tool/action_manager.h>
#include <tool/action_menu.h>
#include <tool/tool_action.h>
#include <tool/tool_event.h>
#include <tool/tool_manager.h>

#include <wx/dcbuffer.h>
#include <wx/evtloop.h>
#include <wx/image.h>
#include <wx/menu.h>
#include <wx/popupwin.h>
#include <wx/ribbon/art.h>
#include <wx/ribbon/page.h>
#include <wx/ribbon/panel.h>
#include <wx/utils.h>
#include <wx/weakref.h>
#include <wx/wupdlock.h>

#if defined( __WXMSW__ )
#include <wx/msw/wrapwin.h>
#endif

#ifdef KICAD_IPC_API
#include <api/api_plugin.h>
#include <api/api_plugin_manager.h>
#endif

using namespace KISTUDIO;

namespace
{
const int STATE_POLL_INTERVAL_MS = 300;
const int QUICK_BAR_POLL_INTERVAL_MS = 400;
const int QUICK_ICON_SIZE_DIP = 16;
const int LARGE_ICON_SIZE_DIP = 32;
const int FALLBACK_HEIGHT_DIP = 118;


/// Diagnostics on stderr, enabled with the environment variable KISTUDIO_DEBUG=1.
bool debugEnabled()
{
    static const bool enabled = wxGetEnv( wxS( "KISTUDIO_DEBUG" ), nullptr );
    return enabled;
}


/// Registry name of KiCad's Refresh Plugins command: the plugin buttons go on its page.
const char* const PLUGINS_RELOAD_ACTION = "common.API.pluginsReload";

/// KiCad's Donate command, which opens KiCad's donation page.
const char* const DONATE_ACTION = "common.SuiteControl.donate";

/// How often (in state polls) the ribbon checks whether the plugin buttons changed.
const int PLUGIN_POLL_TICKS = 3;


/// The IPC API plugin actions a frame shows as buttons, in the order the preferences give
/// them: KiCad's own list for its top toolbar (ready plugins of the frame's kind whose
/// "Show button" is on).
std::vector<const PLUGIN_ACTION*> visiblePluginActions( EDA_BASE_FRAME* aFrame )
{
    std::vector<const PLUGIN_ACTION*> result;

#ifdef KICAD_IPC_API
    EDA_DRAW_FRAME* drawFrame = dynamic_cast<EDA_DRAW_FRAME*>( aFrame );

    if( !drawFrame || drawFrame->PluginActionScope() == PLUGIN_ACTION_SCOPE::INVALID )
        return result;

    COMMON_SETTINGS* common = Pgm().GetCommonSettings();

    if( !common || !common->m_Api.enable_server )
        return result;

    APP_SETTINGS_BASE* cfg = drawFrame->config();

    if( !cfg )
        return result;

    for( const PLUGIN_ACTION* action :
         EDA_DRAW_FRAME::GetOrderedPluginActions( drawFrame->PluginActionScope(), cfg ) )
    {
        if( action && EDA_DRAW_FRAME::IsPluginActionButtonVisible( *action, cfg ) )
            result.push_back( action );
    }
#endif

    return result;
}


/// Plain title of a menu bar entry, without the keyboard mnemonic marker.
wxString menuTitle( wxMenuBar* aMenuBar, size_t aIndex )
{
    wxString title = wxMenuItem::GetLabelText( aMenuBar->GetMenuLabel( aIndex ) );

    if( title.IsEmpty() )
    {
        // On GTK the menu bar asks the menu for its title, and ACTION_MENU keeps the title
        // to itself, in GTK form: "_File", with a literal underscore written as "__".
        if( ACTION_MENU* actionMenu = dynamic_cast<ACTION_MENU*>( aMenuBar->GetMenu( aIndex ) ) )
        {
            const wxString gtkTitle = actionMenu->GetTitle();

            for( size_t pos = 0; pos < gtkTitle.length(); ++pos )
            {
                if( gtkTitle[pos] == '_' || gtkTitle[pos] == '&' )
                {
                    if( pos + 1 < gtkTitle.length() && gtkTitle[pos + 1] == gtkTitle[pos] )
                        title += gtkTitle[++pos];

                    continue;
                }

                title += gtkTitle[pos];
            }
        }
    }

    if( title.IsEmpty() )
        title = wxString::Format( _( "Menu %zu" ), aIndex + 1 );

    return title;
}


/// Menu labels end in an ellipsis when they open a dialog; a button does not need it.
wxString buttonLabel( const wxString& aMenuLabel )
{
    wxString label = aMenuLabel;

    if( label.EndsWith( wxS( "..." ) ) )
        label.RemoveLast( 3 );
    else if( label.EndsWith( wxString::FromUTF8( "\xE2\x80\xA6" ) ) )
        label.RemoveLast( 1 );

    return label.Trim();
}


/// The text of a menu item as a button shows it.
wxString itemLabel( const wxMenuItem* aItem )
{
    const wxString label = buttonLabel( aItem->GetItemLabelText() );

    // The About box is under the shell's name (see kistudio_brand.h).
    return aItem->GetId() == wxID_ABOUT ? Branded( label ) : label;
}


/// The name of an action's shortcut ("A", "Ctrl+S"), empty when it has none.
wxString hotkeyName( const TOOL_ACTION* aAction )
{
    if( !aAction || aAction->GetHotKey() == 0 )
        return wxEmptyString;

    bool     found = false;
    wxString name = KeyNameFromKeyCode( aAction->GetHotKey(), &found );

    return found ? name : wxString();
}


/// A button's label with its shortcut: "Place Symbols (A)".
wxString labelWithHotkey( const wxString& aLabel, const wxString& aHotkey )
{
    wxString hotkey = aHotkey;
    hotkey.Trim().Trim( false );

    return hotkey.IsEmpty() ? aLabel : aLabel + wxS( " (" ) + hotkey + wxS( ")" );
}
} // namespace


// ---------------------------------------------------------------------------------------
// QUICK_BAR: the buttons at the right end of the tab row
// ---------------------------------------------------------------------------------------

namespace KISTUDIO
{
/**
 * The ribbon's quick buttons, drawn as a row of small pills.  The bar is a child of the
 * ribbon placed over the unused right end of its tab row.
 */
class QUICK_BAR : public wxWindow
{
public:
    explicit QUICK_BAR( RIBBON* aRibbon );
    ~QUICK_BAR() override;

    /// Read the buttons' labels and states again.  Returns true when something changed.
    bool Sync();

    wxSize GetPreferredSize() const { return m_preferredSize; }

private:
    struct ITEM
    {
        wxString label;
        wxBitmap icon;
        wxRect   rect;
        bool     active = false;
    };

    void layout();
    int  itemAt( const wxPoint& aPosition ) const;
    void updateToolTip();

    void onPaint( wxPaintEvent& aEvent );
    void onLeftDown( wxMouseEvent& aEvent );
    void onLeftUp( wxMouseEvent& aEvent );
    void onMotion( wxMouseEvent& aEvent );
    void onLeave( wxMouseEvent& aEvent );
    void onTimer( wxTimerEvent& aEvent );

    RIBBON*           m_ribbon;
    std::vector<ITEM> m_items;
    wxSize            m_preferredSize;
    int               m_hover;
    int               m_pressed;
    wxTimer           m_timer;
};
} // namespace KISTUDIO


QUICK_BAR::QUICK_BAR( RIBBON* aRibbon ) :
        wxWindow( aRibbon, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE ),
        m_ribbon( aRibbon ),
        m_hover( -1 ),
        m_pressed( -1 )
{
    SetBackgroundStyle( wxBG_STYLE_PAINT );

    Bind( wxEVT_PAINT, &QUICK_BAR::onPaint, this );
    Bind( wxEVT_LEFT_DOWN, &QUICK_BAR::onLeftDown, this );
    Bind( wxEVT_LEFT_UP, &QUICK_BAR::onLeftUp, this );
    Bind( wxEVT_MOTION, &QUICK_BAR::onMotion, this );
    Bind( wxEVT_LEAVE_WINDOW, &QUICK_BAR::onLeave, this );

    m_timer.SetOwner( this );
    Bind( wxEVT_TIMER, &QUICK_BAR::onTimer, this, m_timer.GetId() );
    m_timer.Start( QUICK_BAR_POLL_INTERVAL_MS );
}


QUICK_BAR::~QUICK_BAR()
{
    m_timer.Stop();
}


bool QUICK_BAR::Sync()
{
    const std::vector<RIBBON_QUICK_BUTTON>& buttons = m_ribbon->QuickButtons();
    const int                               iconSize = FromDIP( QUICK_ICON_SIZE_DIP );
    bool                                    changed = buttons.size() != m_items.size();

    m_items.resize( buttons.size() );

    for( size_t index = 0; index < buttons.size(); ++index )
    {
        const RIBBON_QUICK_BUTTON& button = buttons[index];
        ITEM&                      item = m_items[index];

        wxString label = button.label ? button.label() : wxString();
        bool     active = button.isActive && button.isActive();

        if( label != item.label || active != item.active )
        {
            item.label = label;
            item.active = active;
            changed = true;
        }

        if( !item.icon.IsOk() && button.icon != BITMAPS::INVALID_BITMAP )
        {
            wxBitmapBundle bundle = KiBitmapBundleDef( button.icon, iconSize );

            if( bundle.IsOk() )
                item.icon = bundle.GetBitmap( wxSize( iconSize, iconSize ) );
        }
    }

    if( changed )
    {
        layout();
        Refresh();
    }

    return changed;
}


void QUICK_BAR::layout()
{
    wxClientDC dc( this );
    dc.SetFont( GetFont() );

    const int padding = FromDIP( 9 );
    const int iconGap = FromDIP( 5 );
    const int gap = FromDIP( 6 );
    const int height = GetCharHeight() + FromDIP( 8 );
    int       x = 0;

    for( ITEM& item : m_items )
    {
        int width = 2 * padding;

        if( item.icon.IsOk() )
            width += item.icon.GetWidth();

        if( !item.label.IsEmpty() )
            width += dc.GetTextExtent( item.label ).x + ( item.icon.IsOk() ? iconGap : 0 );

        item.rect = wxRect( x, 0, width, height );
        x += width + gap;
    }

    m_preferredSize = wxSize( std::max( 0, x - gap ), height );
}


int QUICK_BAR::itemAt( const wxPoint& aPosition ) const
{
    for( size_t index = 0; index < m_items.size(); ++index )
    {
        if( m_items[index].rect.Contains( aPosition ) )
            return (int) index;
    }

    return -1;
}


void QUICK_BAR::updateToolTip()
{
    const std::vector<RIBBON_QUICK_BUTTON>& buttons = m_ribbon->QuickButtons();

    if( m_hover < 0 || m_hover >= (int) buttons.size() )
    {
        UnsetToolTip();
        return;
    }

    // Read now, so that it always names the shortcut currently assigned.
    const RIBBON_QUICK_BUTTON& button = buttons[m_hover];
    wxString                   hotkey = m_ribbon->ActionHotkey( button.actionName );

    SetToolTip( hotkey.IsEmpty() ? button.tooltip
                                 : button.tooltip + wxS( " (" ) + hotkey + wxS( ")" ) );
}


void QUICK_BAR::onPaint( wxPaintEvent& aEvent )
{
    wxAutoBufferedPaintDC dc( this );
    const PALETTE&        palette = Theme();
    const int             radius = FromDIP( CORNER_RADIUS_DIP );

    // The tab row of the ribbon shows through between the buttons.
    dc.SetBackground( wxBrush( palette.surface ) );
    dc.Clear();
    dc.SetFont( GetFont() );

    for( size_t index = 0; index < m_items.size(); ++index )
    {
        const ITEM& item = m_items[index];
        const bool  hovered = (int) index == m_hover;
        const bool  pressed = (int) index == m_pressed && hovered;

        // Glass pills: a thin veil of the text colour over the row, stronger under the
        // pointer, and the accent colour for a button that is switched on.
        if( item.active )
        {
            dc.SetPen( wxPen( palette.accent ) );
            dc.SetBrush( wxBrush( Veil( palette.accent, pressed ? 46 : 30 ) ) );
        }
        else
        {
            dc.SetPen( wxPen( Veil( palette.text, hovered ? 34 : 20 ) ) );
            dc.SetBrush( wxBrush( Veil( palette.text, pressed ? 26 : ( hovered ? 16 : 7 ) ) ) );
        }

        wxRect pill( item.rect );
        pill.Deflate( 0, 1 );
        DrawGlass( dc, pill, radius );

        int x = item.rect.x + FromDIP( 9 );

        if( item.icon.IsOk() )
        {
            dc.DrawBitmap( item.icon, x, item.rect.y + ( item.rect.height - item.icon.GetHeight() ) / 2,
                           true );
            x += item.icon.GetWidth() + FromDIP( 5 );
        }

        if( !item.label.IsEmpty() )
        {
            wxSize textSize = dc.GetTextExtent( item.label );

            dc.SetTextForeground( palette.text );
            dc.DrawText( item.label, x, item.rect.y + ( item.rect.height - textSize.y ) / 2 );
        }
    }
}


void QUICK_BAR::onLeftDown( wxMouseEvent& aEvent )
{
    m_pressed = itemAt( aEvent.GetPosition() );
    Refresh();
}


void QUICK_BAR::onLeftUp( wxMouseEvent& aEvent )
{
    const int index = itemAt( aEvent.GetPosition() );
    const int pressed = m_pressed;

    m_pressed = -1;
    Refresh();

    const std::vector<RIBBON_QUICK_BUTTON>& buttons = m_ribbon->QuickButtons();

    if( index < 0 || index != pressed || index >= (int) buttons.size() )
        return;

    // A copy: the click may rebuild or re-place things.
    const RIBBON_QUICK_BUTTON button = buttons[index];

    if( !button.actionName.empty() )
        m_ribbon->RunAction( button.actionName );

    if( button.onClick )
        button.onClick();

    if( Sync() )
        m_ribbon->PlaceQuickBar();
}


void QUICK_BAR::onMotion( wxMouseEvent& aEvent )
{
    const int hover = itemAt( aEvent.GetPosition() );

    if( hover != m_hover )
    {
        m_hover = hover;
        updateToolTip();
        Refresh();
    }
}


void QUICK_BAR::onLeave( wxMouseEvent& aEvent )
{
    if( m_hover != -1 || m_pressed != -1 )
    {
        m_hover = -1;
        m_pressed = -1;
        UnsetToolTip();
        Refresh();
    }
}


void QUICK_BAR::onTimer( wxTimerEvent& aEvent )
{
    if( !IsShownOnScreen() )
        return;

    // Leave KiCad alone while it is yielding (file load) or running a modal dialog.
    wxEventLoopBase* loop = wxEventLoopBase::GetActive();

    if( !loop || loop->IsYielding() || !loop->IsMain() )
        return;

    if( Sync() )
        m_ribbon->PlaceQuickBar();
}


// ---------------------------------------------------------------------------------------
// REVEAL_MARK: points out the button of a command that was searched for
// ---------------------------------------------------------------------------------------

namespace
{
const int MARK_TICK_MS = 280;

/// The colour of the mark: not the accent colour, which a switched-on button already has.
wxColour markColour()
{
    return wxColour( 245, 166, 35 );
}

const int MARK_PULSES = 8;    // ticks during which the mark blinks
const int MARK_LIFE = 45;     // ticks after which it goes away by itself


/// A line of text next to the marked button, for a command that is in the button's list.
class HINT_BUBBLE : public wxPopupWindow
{
public:
    HINT_BUBBLE( wxWindow* aParent, const wxString& aText ) :
            wxPopupWindow( aParent, wxBORDER_NONE ),
            m_text( aText )
    {
        SetBackgroundStyle( wxBG_STYLE_PAINT );
        Bind( wxEVT_PAINT, &HINT_BUBBLE::onPaint, this );

        wxClientDC dc( this );
        dc.SetFont( GetFont() );

        const wxSize textSize = dc.GetTextExtent( m_text );

        SetSize( textSize.x + FromDIP( 20 ), textSize.y + FromDIP( 12 ) );
    }

private:
    void onPaint( wxPaintEvent& aEvent )
    {
        wxAutoBufferedPaintDC dc( this );
        const PALETTE&        palette = Theme();
        const wxSize          size = GetClientSize();

        dc.SetBackground( wxBrush( palette.window ) );
        dc.Clear();
        dc.SetPen( wxPen( markColour() ) );
        dc.SetBrush( *wxTRANSPARENT_BRUSH );
        dc.DrawRectangle( 0, 0, size.x, size.y );
        dc.SetFont( GetFont() );
        dc.SetTextForeground( palette.text );
        dc.DrawText( m_text, FromDIP( 10 ), FromDIP( 6 ) );
    }

    wxString m_text;
};
} // namespace


namespace KISTUDIO
{
/**
 * A frame in the accent colour around a ribbon button, with an optional line of text
 * under it.  The frame is four thin windows on the button bar, so the button under it is
 * drawn and clicked as always.  It blinks a few times and goes away by itself.
 */
class REVEAL_MARK : public wxEvtHandler
{
public:
    REVEAL_MARK( wxWindow* aBar, const wxRect& aButton, const wxString& aHint ) :
            m_ticks( 0 )
    {
        const int thickness = aBar->FromDIP( 3 );
        wxRect    frame = aButton;

        frame.Inflate( 2 );

        const wxRect sides[] = {
            wxRect( frame.x, frame.y, frame.width, thickness ),
            wxRect( frame.x, frame.GetBottom() + 1 - thickness, frame.width, thickness ),
            wxRect( frame.x, frame.y, thickness, frame.height ),
            wxRect( frame.GetRight() + 1 - thickness, frame.y, thickness, frame.height )
        };

        for( const wxRect& side : sides )
        {
            wxWindow* part = new wxWindow( aBar, wxID_ANY, side.GetPosition(), side.GetSize(),
                                           wxBORDER_NONE );

            part->SetBackgroundColour( markColour() );
            m_parts.emplace_back( part );
        }

        if( !aHint.IsEmpty() )
        {
            HINT_BUBBLE* bubble = new HINT_BUBBLE( wxGetTopLevelParent( aBar ), aHint );

            bubble->Move( aBar->ClientToScreen( wxPoint( frame.x, frame.GetBottom() + aBar->FromDIP( 6 ) ) ) );
            bubble->Show();
            m_parts.emplace_back( bubble );
        }

        m_timer.SetOwner( this );
        Bind( wxEVT_TIMER, &REVEAL_MARK::onTimer, this, m_timer.GetId() );
        m_timer.Start( MARK_TICK_MS );
    }

    ~REVEAL_MARK() override
    {
        m_timer.Stop();

        // The button bar may have gone already, and its children with it.
        for( wxWeakRef<wxWindow>& part : m_parts )
        {
            if( part )
                part->Destroy();
        }
    }

    bool Expired() const { return m_ticks >= MARK_LIFE; }

private:
    void onTimer( wxTimerEvent& aEvent )
    {
        ++m_ticks;

        if( m_ticks > MARK_PULSES )
            return;

        const PALETTE& palette = Theme();
        const bool     bright = m_ticks % 2 == 1 && m_ticks < MARK_PULSES;

        for( size_t index = 0; index < m_parts.size() && index < 4; ++index )
        {
            if( wxWindow* part = m_parts[index] )
            {
                part->SetBackgroundColour( bright ? palette.text : markColour() );
                part->Refresh();
            }
        }
    }

    std::vector<wxWeakRef<wxWindow>> m_parts;
    wxTimer                          m_timer;
    int                              m_ticks;
};
} // namespace KISTUDIO


// ---------------------------------------------------------------------------------------
// RIBBON
// ---------------------------------------------------------------------------------------

RIBBON::RIBBON( EDA_BASE_FRAME* aFrame ) :
        wxRibbonBar( aFrame, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                     // Always showing the tab strip keeps the bar's height the same whether
                     // it holds one page (before the menus exist) or all of them.
                     wxRIBBON_BAR_FLOW_HORIZONTAL | wxRIBBON_BAR_SHOW_PAGE_LABELS
                             | wxRIBBON_BAR_ALWAYS_SHOW_TABS ),
        m_frame( aFrame ),
        m_sourceMenuBar( nullptr ),
        m_quickBar( nullptr ),
        m_search( nullptr ),
        m_nextButtonId( 1 ),
        m_iconSize( LARGE_ICON_SIZE_DIP ),
        m_menuBarHidden( false ),
        m_pluginPollTicks( 0 )
{
    m_iconSize = FromDIP( LARGE_ICON_SIZE_DIP );

    applyTheme();

    m_search = new COMMAND_SEARCH( this );

    Bind( wxEVT_RIBBONBAR_PAGE_CHANGED, &RIBBON::onPageChanged, this );
    Bind( wxEVT_RIBBONBUTTONBAR_CLICKED, &RIBBON::onButtonClicked, this );
    Bind( wxEVT_RIBBONBUTTONBAR_DROPDOWN_CLICKED, &RIBBON::onDropdownClicked, this );
    Bind( wxEVT_SIZE, &RIBBON::onSize, this );

    m_stateTimer.SetOwner( this );
    Bind( wxEVT_TIMER, &RIBBON::onStateTimer, this, m_stateTimer.GetId() );
    m_stateTimer.Start( STATE_POLL_INTERVAL_MS );
}


void RIBBON::applyTheme()
{
    // Flat look in the colours of the shell's palette, independent of the desktop theme.
    SetArtProvider( NewRibbonArt() );
}


RIBBON::~RIBBON()
{
    m_stateTimer.Stop();
    m_mark.reset();
}


void RIBBON::SetHomeGroups( std::vector<RIBBON_HOME_GROUP> aGroups )
{
    m_homeGroups = std::move( aGroups );
}


void RIBBON::AddPage( RIBBON_PAGE aPage )
{
    m_pages.push_back( std::move( aPage ) );
}


namespace
{
/// Show or hide a frame's menu bar.  Elsewhere the menu bar is a window that can be hidden;
/// on Windows it is part of the frame's own window, and is taken off it instead.
void showMenuBar( wxFrame* aFrame, wxMenuBar* aMenuBar, bool aShow )
{
    aMenuBar->Show( aShow );

#if defined( __WXMSW__ )
    HWND window = (HWND) aFrame->GetHandle();

    // A frame that is hosted in the workspace window is a child window and has none.
    if( window && !( ::GetWindowLongPtr( window, GWL_STYLE ) & WS_CHILD ) )
    {
        HMENU wanted = aShow ? (HMENU) aMenuBar->GetHMenu() : nullptr;

        if( ::GetMenu( window ) != wanted )
            ::SetMenu( window, wanted );
    }
#endif

    aFrame->SendSizeEvent();
}
} // namespace


void RIBBON::SetMenuBarHidden( bool aHidden )
{
    m_menuBarHidden = aHidden;

    if( wxMenuBar* menuBar = m_frame->GetMenuBar() )
        showMenuBar( m_frame, menuBar, !aHidden );
}


void RIBBON::SetActionOverride( const std::string& aActionName, std::function<void()> aRun )
{
    m_overrides[aActionName] = std::move( aRun );
}


void RIBBON::AddCustomButton( RIBBON_CUSTOM_BUTTON aButton )
{
    m_customButtons.push_back( std::move( aButton ) );
}


void RIBBON::AddQuickButton( RIBBON_QUICK_BUTTON aButton )
{
    m_quickButtons.push_back( std::move( aButton ) );

    if( !m_quickBar )
        m_quickBar = new QUICK_BAR( this );

    m_quickBar->Sync();
    PlaceQuickBar();
}


void RIBBON::PlaceQuickBar()
{
    const wxSize buttons = m_quickBar ? m_quickBar->GetPreferredSize() : wxSize( 0, 0 );
    const wxSize search = m_search ? m_search->GetPreferredSize() : wxSize( 0, 0 );
    const int    margin = FromDIP( 8 );

    // From the right: the buttons, then the search box.
    int reserved = 0;

    if( buttons.x > 0 )
        reserved += buttons.x + margin;

    if( search.x > 0 )
        reserved += search.x + margin;

    if( reserved > 0 )
        reserved += margin;

    // The page tabs stop short of them (and scroll if they do not fit).
    if( m_tab_margin_right != reserved )
    {
        m_tab_margin_right = reserved;
        RecalculateTabSizes();
        RefreshTabBar();
    }

    const int rowHeight = m_tab_height > 0 ? m_tab_height
                                           : std::max( buttons.y, search.y ) + FromDIP( 8 );
    int       right = GetClientSize().x - margin;

    if( m_quickBar && buttons.x > 0 )
    {
        m_quickBar->SetSize( right - buttons.x, std::max( 0, ( rowHeight - buttons.y ) / 2 ),
                             buttons.x, buttons.y );
        right -= buttons.x + margin;
    }

    if( m_search )
    {
        const int height = std::min( search.y, rowHeight );

        m_search->SetSize( right - search.x, std::max( 0, ( rowHeight - height ) / 2 ), search.x,
                           height );
    }
}


void RIBBON::onSize( wxSizeEvent& aEvent )
{
    aEvent.Skip();
    PlaceQuickBar();
}


void RIBBON::RunAction( const std::string& aActionName )
{
    // An action the shell does in its own way.
    if( auto override = m_overrides.find( aActionName );
        override != m_overrides.end() && override->second )
    {
        override->second();
        return;
    }

    TOOL_MANAGER*      toolManager = m_frame->GetToolManager();
    ACTION_MANAGER*    actionManager = toolManager ? toolManager->GetActionManager() : nullptr;
    const TOOL_ACTION* action = actionManager ? actionManager->FindAction( aActionName ) : nullptr;

    if( !action )
        return;

    // Same dispatch as a toolbar button.
    TOOL_EVENT toolEvent = action->MakeEvent();
    toolEvent.SetHasPosition( false );
    toolManager->ProcessEvent( toolEvent );
    m_frame->RefreshCanvas();

    returnFocusToCanvas();
}


wxString RIBBON::ActionHotkey( const std::string& aActionName ) const
{
    if( aActionName.empty() )
        return wxEmptyString;

    TOOL_MANAGER*   toolManager = m_frame->GetToolManager();
    ACTION_MANAGER* actionManager = toolManager ? toolManager->GetActionManager() : nullptr;

    return hotkeyName( actionManager ? actionManager->FindAction( aActionName ) : nullptr );
}


int RIBBON::GetPreferredHeight() const
{
    int height = GetBestSize().y;

    return height > FromDIP( 60 ) ? height : FromDIP( FALLBACK_HEIGHT_DIP );
}


void RIBBON::Rebuild()
{
    wxWindowUpdateLocker updateLock( this );

    int activePage = GetActivePage();

    // The mark is on a button that is about to go.
    clearMark();
    ClearPages();
    m_entries.clear();
    m_popupOwners.clear();
    m_nextButtonId = 1;
    m_sourceMenuBar = m_frame->GetMenuBar();

    // KiCad recreates its menu bar (start-up, language or hotkey changes); hide the new one too.
    if( m_menuBarHidden && m_sourceMenuBar && m_sourceMenuBar->IsShown() )
        showMenuBar( m_frame, m_sourceMenuBar, false );

    indexActions();
    m_pluginSignature = pluginSignature();
    buildHomePage();

    // The pages made from the menu bar, with the hand-arranged pages at their places
    // among them.  Before the menus exist only Home is there.
    const size_t menuCount = m_sourceMenuBar ? m_sourceMenuBar->GetMenuCount() : 0;

    auto buildPagesBefore = [&]( size_t aMenusLeft )
    {
        for( const RIBBON_PAGE& extra : m_pages )
        {
            const size_t place = std::min<size_t>( std::max( 0, extra.beforeLast ), menuCount );

            if( place != aMenusLeft )
                continue;

            // No page for a frame that has none of its actions.
            TOOL_MANAGER*   toolManager = m_frame->GetToolManager();
            ACTION_MANAGER* actionManager = toolManager ? toolManager->GetActionManager()
                                                        : nullptr;
            bool            any = false;

            for( const RIBBON_HOME_GROUP& group : extra.groups )
            {
                for( const std::string& actionName : group.actionNames )
                    any = any || ( actionManager && actionManager->FindAction( actionName ) );
            }

            if( any )
                buildActionGroups( new wxRibbonPage( this, wxID_ANY, extra.title ), extra.groups );
        }
    };

    for( size_t menuIndex = 0; menuIndex < menuCount; ++menuIndex )
    {
        buildPagesBefore( menuCount - menuIndex );
        buildMenuPage( menuTitle( m_sourceMenuBar, menuIndex ),
                       m_sourceMenuBar->GetMenu( menuIndex ) );
    }

    if( menuCount > 0 )
        buildPagesBefore( 0 );

    Realize();
    PlaceQuickBar();

    if( debugEnabled() )
    {
        fprintf( stderr, "KISTUDIO ribbon rebuilt: menubar=%p pages=%zu buttons=%zu\n",
                 (void*) m_sourceMenuBar, GetPageCount(), m_entries.size() );
    }

    if( activePage >= 0 && activePage < (int) GetPageCount() )
        SetActivePage( (size_t) activePage );

    // Realize() recomputes the tab strip but does not repaint it once the bar is on screen.
    Refresh();
}


void RIBBON::indexActions()
{
    m_actionByUiId.clear();

    TOOL_MANAGER* toolManager = m_frame->GetToolManager();

    if( !toolManager || !toolManager->GetActionManager() )
        return;

    for( const auto& [name, action] : toolManager->GetActionManager()->GetActions() )
        m_actionByUiId[action->GetUIId()] = action;
}


std::vector<RIBBON_COMMAND> RIBBON::Commands()
{
    std::vector<RIBBON_COMMAND> commands;
    std::vector<wxRibbonPage*>  pages;
    std::map<wxString, size_t>  known;

    const int     activeIndex = GetActivePage();
    wxRibbonPage* activePage = activeIndex >= 0 ? GetPage( activeIndex ) : nullptr;
    const bool    menusUsable = menuBarIsCurrent();

    // The page and the lists a command is found in, as "Place > Draw Shapes".
    const wxString separator = wxS( " \u203A " );

    auto add = [&]( RIBBON_COMMAND aCommand, wxRibbonPage* aPage, const TOOL_ACTION* aAction )
    {
        aCommand.label.Trim().Trim( false );

        if( aCommand.label.IsEmpty() )
            return;

        // The same action is the same command wherever it is and however a page words
        // it; commands that are no action are told apart by name and shortcut.
        const wxString key = aAction ? wxS( "action:" ) + wxString( aAction->GetName() )
                                     : aCommand.label.Lower() + wxS( "\t" ) + aCommand.hotkey;
        auto           found = known.find( key );

        if( found == known.end() )
        {
            known[key] = commands.size();
            commands.push_back( aCommand );
            pages.push_back( aPage );
            return;
        }

        // A command that is in several places is shown where it is quickest to reach: as
        // a button of its own before inside a list, on the page that is open before
        // another one, and otherwise where it was found first (the Home page).
        RIBBON_COMMAND& kept = commands[found->second];
        wxRibbonPage*&  keptPage = pages[found->second];
        const bool      better = ( kept.nested && !aCommand.nested )
                                 || ( kept.nested == aCommand.nested && aPage == activePage
                                      && keptPage != activePage );

        if( better )
        {
            kept = aCommand;
            keptPage = aPage;
        }
    };

    auto hotkeyOf = [&]( const wxMenuItem* aItem )
    {
        wxString hotkey = aItem->GetItemLabel().AfterFirst( '\t' );
        hotkey.Trim().Trim( false );

        if( hotkey.IsEmpty() )
        {
            auto actionIt = m_actionByUiId.find( aItem->GetId() );

            if( actionIt != m_actionByUiId.end() )
                hotkey = hotkeyName( actionIt->second );
        }

        return hotkey;
    };

    std::function<void( wxMenu*, const wxString&, const ENTRY& )> addList =
            [&]( wxMenu* aMenu, const wxString& aPlace, const ENTRY& aEntry )
            {
                for( wxMenuItem* item : aMenu->GetMenuItems() )
                {
                    if( item->IsSeparator() || item->GetItemLabelText().IsEmpty() )
                        continue;

                    const wxString label = itemLabel( item );

                    if( wxMenu* submenu = item->GetSubMenu() )
                    {
                        addList( submenu, aPlace + separator + label, aEntry );
                        continue;
                    }

                    RIBBON_COMMAND command;
                    command.label = label;
                    command.hotkey = hotkeyOf( item );
                    command.place = aPlace;
                    command.buttonId = aEntry.buttonId;
                    command.nested = true;

                    auto actionIt = m_actionByUiId.find( item->GetId() );

                    add( command, aEntry.page,
                         actionIt != m_actionByUiId.end() ? actionIt->second : nullptr );
                }
            };

    for( const ENTRY& entry : m_entries )
    {
        RIBBON_COMMAND command;
        command.buttonId = entry.buttonId;
        command.place = entry.page ? entry.page->GetLabel() : wxString();

        switch( entry.source )
        {
        case SOURCE::CUSTOM:
            if( entry.customIndex >= m_customButtons.size() )
                continue;

            command.label = m_customButtons[entry.customIndex].label;
            break;

        case SOURCE::PLUGIN:
            command.label = entry.label;
            break;

        case SOURCE::ACTION:
            command.label = entry.label.IsEmpty() ? buttonLabel( entry.action->GetFriendlyName() )
                                                  : entry.label;
            command.hotkey = hotkeyName( entry.action );
            break;

        case SOURCE::MENU_ITEM:
        {
            wxMenuItem* item = menusUsable ? entry.ownerMenu->FindChildItem( entry.menuItemId )
                                           : nullptr;

            if( !item )
                continue;

            command.label = itemLabel( item );
            command.hotkey = hotkeyOf( item );

            if( wxMenu* submenu = item->GetSubMenu() )
            {
                // Conditional menus fill themselves in when they are about to be shown.
                if( ACTION_MENU* actionMenu = dynamic_cast<ACTION_MENU*>( submenu ) )
                    actionMenu->UpdateAll();

                addList( submenu, command.place + separator + command.label, entry );
            }

            break;
        }
        }

        add( command, entry.page,
             entry.source == SOURCE::CUSTOM || entry.source == SOURCE::PLUGIN ? nullptr
                                                                               : entry.action );
    }

    return commands;
}


void RIBBON::Reveal( const RIBBON_COMMAND& aCommand )
{
    ENTRY* entry = findEntry( aCommand.buttonId );

    if( !entry )
        return;

    clearMark();

    for( size_t index = 0; index < GetPageCount(); ++index )
    {
        if( GetPage( index ) == entry->page )
        {
            if( GetActivePage() != (int) index )
                SetActivePage( index );

            break;
        }
    }

    // For a command inside a list the button of the list is marked, and a line of text
    // says what to look for in it.
    wxString hint;

    if( aCommand.nested )
    {
        hint = wxString::Format( _( "In this list: %s" ),
                                 labelWithHotkey( aCommand.label, aCommand.hotkey ) );
    }

    // After the page has been laid out.
    const int buttonId = aCommand.buttonId;

    CallAfter( [this, buttonId, hint]() { showMark( buttonId, hint ); } );
}


void RIBBON::showMark( int aButtonId, const wxString& aHint )
{
    ENTRY* entry = findEntry( aButtonId );

    if( !entry || !entry->bar )
        return;

    const wxRect button = entry->bar->GetItemRect( aButtonId );

    if( button.IsEmpty() )
        return;

    m_mark = std::make_unique<REVEAL_MARK>( entry->bar, button, aHint );
}


void RIBBON::clearMark()
{
    m_mark.reset();
}


void RIBBON::onPageChanged( wxRibbonBarEvent& aEvent )
{
    // The mark belongs to a button of the page that was open.
    clearMark();
    aEvent.Skip();
}


wxRibbonButtonBar* RIBBON::newGroup( wxRibbonPage* aPage, const wxString& aLabel )
{
    wxRibbonPanel* panel = new wxRibbonPanel( aPage, wxID_ANY, aLabel, wxNullBitmap,
                                              wxDefaultPosition, wxDefaultSize,
                                              wxRIBBON_PANEL_NO_AUTO_MINIMISE );

    return new wxRibbonButtonBar( panel );
}


RIBBON::ENTRY& RIBBON::addEntry( wxRibbonPage* aPage, wxRibbonButtonBar* aBar )
{
    ENTRY entry;
    entry.buttonId = m_nextButtonId++;
    entry.page = aPage;
    entry.bar = aBar;
    m_entries.push_back( entry );

    return m_entries.back();
}


void RIBBON::buildHomePage()
{
    if( m_homeGroups.empty() && m_customButtons.empty() )
        return;

    wxRibbonPage* page = new wxRibbonPage( this, wxID_ANY, _( "Home" ) );

    // Shell-owned buttons, grouped by the group name they ask for.  One that follows an
    // action of the page is placed with that action instead (buildActionGroups).
    std::map<wxString, wxRibbonButtonBar*> customBars;

    for( size_t index = 0; index < m_customButtons.size(); ++index )
    {
        const RIBBON_CUSTOM_BUTTON& custom = m_customButtons[index];

        if( !custom.onPageWithAction.empty() )
            continue;

        if( !custom.afterAction.empty() && homeHasAction( custom.afterAction ) )
            continue;

        wxRibbonButtonBar*& bar = customBars[custom.group];

        if( !bar )
            bar = newGroup( page, custom.group );

        addCustomButton( page, bar, index );
    }

    buildActionGroups( page, m_homeGroups );
}


void RIBBON::addCustomButton( wxRibbonPage* aPage, wxRibbonButtonBar* aBar, size_t aIndex )
{
    const RIBBON_CUSTOM_BUTTON& custom = m_customButtons[aIndex];

    ENTRY& entry = addEntry( aPage, aBar );
    entry.source = SOURCE::CUSTOM;
    entry.customIndex = aIndex;
    entry.checkable = static_cast<bool>( custom.isChecked );

    aBar->AddButton( entry.buttonId, custom.label, iconFor( custom.icon ), custom.help,
                     entry.checkable ? wxRIBBON_BUTTON_TOGGLE : wxRIBBON_BUTTON_NORMAL );
}


bool RIBBON::homeHasAction( const std::string& aActionName ) const
{
    TOOL_MANAGER*   toolManager = m_frame->GetToolManager();
    ACTION_MANAGER* actionManager = toolManager ? toolManager->GetActionManager() : nullptr;

    if( !actionManager || !actionManager->FindAction( aActionName ) )
        return false;

    for( const RIBBON_HOME_GROUP& group : m_homeGroups )
    {
        if( std::find( group.actionNames.begin(), group.actionNames.end(), aActionName )
            != group.actionNames.end() )
        {
            return true;
        }
    }

    return false;
}


void RIBBON::buildActionGroups( wxRibbonPage* aPage, const std::vector<RIBBON_HOME_GROUP>& aGroups )
{
    TOOL_MANAGER*   toolManager = m_frame->GetToolManager();
    ACTION_MANAGER* actionManager = toolManager ? toolManager->GetActionManager() : nullptr;

    // The shell's own buttons that follow an action go with it on the Home page only.
    const bool home = &aGroups == &m_homeGroups;

    // Action-backed buttons, looked up by registry name.
    for( const RIBBON_HOME_GROUP& group : aGroups )
    {
        wxRibbonButtonBar* bar = nullptr;

        for( const std::string& actionName : group.actionNames )
        {
            const TOOL_ACTION* action = actionManager ? actionManager->FindAction( actionName )
                                                      : nullptr;

            if( !action )
                continue;

            if( !bar )
                bar = newGroup( aPage, group.label );

            // The page's own wording for the button, or KiCad's name for the action.
            auto           worded = group.buttonLabels.find( actionName );
            const wxString label = worded != group.buttonLabels.end()
                                           ? worded->second
                                           : buttonLabel( action->GetFriendlyName() );

            // The tooltip says what the action is in KiCad's words, so that a button with
            // a short name can still be matched with the manual.
            wxString help = action->GetTooltip( true );

            if( help.IsEmpty() || worded != group.buttonLabels.end() )
            {
                help = labelWithHotkey( buttonLabel( action->GetFriendlyName() ),
                                        hotkeyName( action ) );
            }

            ENTRY& entry = addEntry( aPage, bar );
            entry.source = SOURCE::ACTION;
            entry.action = action;
            entry.label = label;
            entry.checkable = action->CheckToolbarState( TOOLBAR_STATE::TOGGLE );

            bar->AddButton( entry.buttonId, labelWithHotkey( label, hotkeyName( action ) ),
                            iconFor( action, nullptr ), help,
                            entry.checkable ? wxRIBBON_BUTTON_TOGGLE : wxRIBBON_BUTTON_NORMAL );

            for( size_t index = 0; home && index < m_customButtons.size(); ++index )
            {
                if( m_customButtons[index].afterAction == actionName )
                    addCustomButton( aPage, bar, index );
            }
        }
    }
}


void RIBBON::buildMenuPage( const wxString& aTitle, wxMenu* aMenu )
{
    if( !aMenu )
        return;

    wxRibbonPage* page = new wxRibbonPage( this, wxID_ANY, aTitle );

    // Split the menu into its separator-delimited groups first.
    std::vector<std::vector<wxMenuItem*>> groups( 1 );

    for( wxMenuItem* item : aMenu->GetMenuItems() )
    {
        if( item->IsSeparator() )
        {
            if( !groups.back().empty() )
                groups.emplace_back();

            continue;
        }

        if( !item->GetItemLabelText().IsEmpty() )
            groups.back().push_back( item );
    }

    for( const std::vector<wxMenuItem*>& group : groups )
    {
        if( group.empty() )
            continue;

        // A group made of a single submenu takes that submenu's name.
        wxString groupLabel;

        if( group.size() == 1 && group.front()->GetSubMenu() )
            groupLabel = buttonLabel( group.front()->GetItemLabelText() );

        wxRibbonButtonBar* bar = newGroup( page, groupLabel );

        for( wxMenuItem* item : group )
        {
            auto               actionIt = m_actionByUiId.find( item->GetId() );
            const TOOL_ACTION* action = actionIt != m_actionByUiId.end() ? actionIt->second
                                                                         : nullptr;

            ENTRY& entry = addEntry( page, bar );
            entry.source = SOURCE::MENU_ITEM;
            entry.ownerMenu = aMenu;
            entry.menuItemId = item->GetId();
            entry.isSubmenu = item->GetSubMenu() != nullptr;
            entry.checkable = !entry.isSubmenu && item->IsCheckable();
            entry.action = action;

            wxRibbonButtonKind kind = wxRIBBON_BUTTON_NORMAL;

            if( entry.isSubmenu )
                kind = wxRIBBON_BUTTON_DROPDOWN;
            else if( entry.checkable )
                kind = wxRIBBON_BUTTON_TOGGLE;

            // The shortcut as the menu shows it, or the action's own when the menu has none.
            wxString hotkey = item->GetItemLabel().AfterFirst( '\t' );
            hotkey.Trim().Trim( false );

            if( hotkey.IsEmpty() )
                hotkey = hotkeyName( action );

            wxString label = itemLabel( item );
            wxString help = item->GetHelp();

            // KiCad's Donate opens KiCad's donation page; KiStudio takes none.
            if( action && action->GetName() == DONATE_ACTION )
            {
                label = _( "Donate to KiCad" );
                help = _( "Donate to the KiCad project, on KiCad's website.  KiStudio itself "
                          "takes no donations." );
            }

            bar->AddButton( entry.buttonId, labelWithHotkey( label, hotkey ),
                            iconFor( action, item ), labelWithHotkey( help, hotkey ), kind );
        }
    }

    // The IPC plugins' buttons go where KiCad keeps the command that reloads them.
    if( menuHasAction( aMenu, PLUGINS_RELOAD_ACTION ) )
        addPluginGroup( page );

    // The shell's own buttons that asked for this page, grouped by name, at its end.
    std::map<wxString, wxRibbonButtonBar*> customBars;

    for( size_t index = 0; index < m_customButtons.size(); ++index )
    {
        const RIBBON_CUSTOM_BUTTON& custom = m_customButtons[index];

        if( custom.onPageWithAction.empty() || !menuHasAction( aMenu, custom.onPageWithAction ) )
            continue;

        wxRibbonButtonBar*& bar = customBars[custom.group];

        if( !bar )
            bar = newGroup( page, custom.group );

        addCustomButton( page, bar, index );
    }
}


bool RIBBON::menuHasAction( wxMenu* aMenu, const std::string& aActionName ) const
{
    if( !aMenu )
        return false;

    for( wxMenuItem* item : aMenu->GetMenuItems() )
    {
        if( wxMenu* submenu = item->GetSubMenu() )
        {
            if( menuHasAction( submenu, aActionName ) )
                return true;

            continue;
        }

        auto actionIt = m_actionByUiId.find( item->GetId() );

        if( actionIt != m_actionByUiId.end() && actionIt->second->GetName() == aActionName )
            return true;
    }

    return false;
}


void RIBBON::addPluginGroup( wxRibbonPage* aPage )
{
    const std::vector<const PLUGIN_ACTION*> actions = visiblePluginActions( m_frame );

    if( actions.empty() )
        return;

    wxRibbonButtonBar* bar = newGroup( aPage, _( "Plugins" ) );

#ifdef KICAD_IPC_API
    for( const PLUGIN_ACTION* action : actions )
    {
        ENTRY& entry = addEntry( aPage, bar );
        entry.source = SOURCE::PLUGIN;
        entry.pluginAction = action->identifier;
        entry.label = action->name;

        const wxString help = action->description.IsEmpty() ? action->name : action->description;

        bar->AddButton( entry.buttonId, action->name, pluginIcon( *action ), help );
    }
#endif
}


wxString RIBBON::pluginSignature() const
{
    // What the plugin buttons depend on: which actions are shown, in which order, and the
    // palette their icons were picked for.
    wxString signature = Theme().dark ? wxS( "dark" ) : wxS( "light" );

#ifdef KICAD_IPC_API
    for( const PLUGIN_ACTION* action : visiblePluginActions( m_frame ) )
        signature << wxS( "\n" ) << action->identifier;
#endif

    return signature;
}


void RIBBON::invokePlugin( const wxString& aIdentifier )
{
#ifdef KICAD_IPC_API
    // As KiCad's toolbar button does: problems are reported in the status bar.
    std::shared_ptr<REPORTER> reporter;

    if( KISTATUSBAR* statusBar = dynamic_cast<KISTATUSBAR*>( m_frame->GetStatusBar() ) )
        reporter = std::make_shared<STATUSBAR_WARNING_REPORTER>( statusBar, wxS( "plugin" ) );

    Pgm().GetPluginManager().InvokeAction( aIdentifier, reporter );
#endif
}


wxBitmap RIBBON::iconFor( BITMAPS aIcon ) const
{
    if( aIcon == BITMAPS::INVALID_BITMAP )
        return placeholderIcon();

    wxBitmapBundle bundle = KiBitmapBundleDef( aIcon, m_iconSize );

    if( !bundle.IsOk() )
        return placeholderIcon();

    return normalizeIcon( bundle.GetBitmap( wxSize( m_iconSize, m_iconSize ) ) );
}


wxBitmap RIBBON::iconFor( const TOOL_ACTION* aAction, const wxMenuItem* aItem ) const
{
    if( aAction && aAction->GetIcon() != BITMAPS::INVALID_BITMAP )
        return iconFor( aAction->GetIcon() );

    if( aItem )
    {
        wxBitmapBundle bundle = aItem->GetBitmapBundle();

        if( bundle.IsOk() )
            return normalizeIcon( bundle.GetBitmap( wxSize( m_iconSize, m_iconSize ) ) );
    }

    return placeholderIcon();
}


wxBitmap RIBBON::normalizeIcon( const wxBitmap& aBitmap ) const
{
    // wxRibbonButtonBar requires every large bitmap in a bar to have the same size.
    if( !aBitmap.IsOk() )
        return placeholderIcon();

    if( aBitmap.GetWidth() == m_iconSize && aBitmap.GetHeight() == m_iconSize )
        return aBitmap;

    wxImage image = aBitmap.ConvertToImage();

    return wxBitmap( image.Rescale( m_iconSize, m_iconSize, wxIMAGE_QUALITY_HIGH ) );
}


wxBitmap RIBBON::placeholderIcon() const
{
    // Neutral outlined square for commands that have no icon upstream.
    wxImage image( m_iconSize, m_iconSize );
    image.InitAlpha();

    const int margin = m_iconSize / 5;

    for( int y = 0; y < m_iconSize; ++y )
    {
        for( int x = 0; x < m_iconSize; ++x )
        {
            bool inside = x >= margin && x < m_iconSize - margin && y >= margin
                          && y < m_iconSize - margin;
            bool border = inside && ( x == margin || x == m_iconSize - margin - 1 || y == margin
                                      || y == m_iconSize - margin - 1 );

            if( border )
            {
                image.SetRGB( x, y, 120, 130, 145 );
                image.SetAlpha( x, y, 255 );
            }
            else if( inside )
            {
                image.SetRGB( x, y, 205, 212, 222 );
                image.SetAlpha( x, y, 160 );
            }
            else
            {
                image.SetRGB( x, y, 0, 0, 0 );
                image.SetAlpha( x, y, 0 );
            }
        }
    }

    return wxBitmap( image );
}


wxBitmap RIBBON::pluginIcon( const PLUGIN_ACTION& aAction ) const
{
#ifdef KICAD_IPC_API
    const std::vector<wxImage>& images = Theme().dark && !aAction.icon_dark.empty()
                                                 ? aAction.icon_dark
                                                 : aAction.icon_light;

    // The smallest image that is at least as large as a button icon, or else the largest.
    const wxImage* best = nullptr;

    for( const wxImage& image : images )
    {
        if( !image.IsOk() )
            continue;

        if( !best )
        {
            best = &image;
            continue;
        }

        const int  bestSize = best->GetWidth();
        const int  size = image.GetWidth();
        const bool better = ( bestSize < m_iconSize && size > bestSize )
                            || ( size >= m_iconSize && size < bestSize );

        if( better )
            best = &image;
    }

    if( best )
        return normalizeIcon( wxBitmap( *best ) );
#endif

    return placeholderIcon();
}


RIBBON::ENTRY* RIBBON::findEntry( int aButtonId )
{
    for( ENTRY& entry : m_entries )
    {
        if( entry.buttonId == aButtonId )
            return &entry;
    }

    return nullptr;
}


bool RIBBON::menuBarIsCurrent() const
{
    return m_sourceMenuBar && m_frame->GetMenuBar() == m_sourceMenuBar;
}


void RIBBON::queryUiState( int aUiId, bool& aEnabled, bool& aChecked ) const
{
    // KiCad registers the enable/check conditions of every action as UPDATE_UI
    // handlers on the frame, keyed by the action's UI id.
    wxUpdateUIEvent updateEvent( aUiId );
    updateEvent.SetEventObject( m_frame );
    m_frame->GetEventHandler()->ProcessEvent( updateEvent );

    if( updateEvent.GetSetEnabled() )
        aEnabled = updateEvent.GetEnabled();

    if( updateEvent.GetSetChecked() )
        aChecked = updateEvent.GetChecked();
}


void RIBBON::returnFocusToCanvas()
{
    if( wxWindow* canvas = m_frame->GetToolCanvas() )
        canvas->SetFocus();
}


void RIBBON::onButtonClicked( wxRibbonButtonBarEvent& aEvent )
{
    // The button that was being pointed out has been found (or another one was wanted).
    clearMark();

    ENTRY* entry = findEntry( aEvent.GetId() );

    if( !entry )
        return;

    // The visual toggle is owned by KiCad's conditions; force a resync on the next poll.
    entry->lastChecked = -1;

    // An action the shell does in its own way.
    if( entry->source != SOURCE::CUSTOM && entry->source != SOURCE::PLUGIN && !m_overrides.empty() )
    {
        const TOOL_ACTION* action = entry->action;

        if( !action )
        {
            auto byId = m_actionByUiId.find( entry->menuItemId );

            if( byId != m_actionByUiId.end() )
                action = byId->second;
        }

        auto override = action ? m_overrides.find( action->GetName() ) : m_overrides.end();

        if( override != m_overrides.end() && override->second )
        {
            override->second();
            return;
        }
    }

    switch( entry->source )
    {
    case SOURCE::CUSTOM:
        if( entry->customIndex < m_customButtons.size()
            && m_customButtons[entry->customIndex].onClick )
        {
            m_customButtons[entry->customIndex].onClick();
        }

        break;

    case SOURCE::ACTION:
        RunAction( entry->action->GetName() );
        break;

    case SOURCE::PLUGIN:
        invokePlugin( entry->pluginAction );
        returnFocusToCanvas();
        break;

    case SOURCE::MENU_ITEM:
        if( !menuBarIsCurrent() )
        {
            // Rebuilding destroys the bar that is dispatching this event, so defer it.
            CallAfter( [this]() { Rebuild(); } );
            return;
        }

        // Replay the command through the menu that owns it, exactly as a menu click would.
        entry->ownerMenu->SendEvent( entry->menuItemId, entry->checkable ? aEvent.GetInt() : -1 );
        returnFocusToCanvas();
        break;
    }
}


wxMenu* RIBBON::clonePopup( wxMenu* aSource )
{
    wxMenu* clone = new wxMenu();

    for( wxMenuItem* item : aSource->GetMenuItems() )
    {
        if( item->IsSeparator() )
        {
            clone->AppendSeparator();
            continue;
        }

        wxBitmapBundle bundle = item->GetBitmapBundle();

        if( wxMenu* submenu = item->GetSubMenu() )
        {
            wxMenuItem* cloned = clone->AppendSubMenu( clonePopup( submenu ), item->GetItemLabel(),
                                                       item->GetHelp() );

            if( bundle.IsOk() )
                cloned->SetBitmap( bundle );

            continue;
        }

        wxMenuItem* cloned = new wxMenuItem( clone, item->GetId(), item->GetItemLabel(),
                                             item->GetHelp(), item->GetKind() );

        if( item->GetKind() == wxITEM_NORMAL && bundle.IsOk() )
            cloned->SetBitmap( bundle );

        clone->Append( cloned );

        bool enabled = item->IsEnabled();
        bool checked = item->IsCheckable() && item->IsChecked();
        queryUiState( item->GetId(), enabled, checked );

        cloned->Enable( enabled );

        if( cloned->IsCheckable() )
            cloned->Check( checked );

        m_popupOwners[item->GetId()] = aSource;
    }

    clone->Bind( wxEVT_MENU,
                 [this]( wxCommandEvent& aMenuEvent )
                 {
                     auto ownerIt = m_popupOwners.find( aMenuEvent.GetId() );

                     if( ownerIt == m_popupOwners.end() )
                     {
                         aMenuEvent.Skip();
                         return;
                     }

                     wxMenu*  owner = ownerIt->second;
                     int      itemId = aMenuEvent.GetId();
                     wxMenuItem* ownerItem = owner->FindChildItem( itemId );
                     int      checked = ownerItem && ownerItem->IsCheckable() ? aMenuEvent.GetInt()
                                                                              : -1;

                     // Run the command once the popup has closed.
                     CallAfter(
                             [this, owner, itemId, checked]()
                             {
                                 if( menuBarIsCurrent() )
                                     owner->SendEvent( itemId, checked );

                                 returnFocusToCanvas();
                             } );
                 } );

    return clone;
}


void RIBBON::onDropdownClicked( wxRibbonButtonBarEvent& aEvent )
{
    clearMark();

    ENTRY* entry = findEntry( aEvent.GetId() );

    if( !entry || !entry->isSubmenu )
        return;

    if( !menuBarIsCurrent() )
    {
        CallAfter( [this]() { Rebuild(); } );
        return;
    }

    wxMenuItem* item = entry->ownerMenu->FindChildItem( entry->menuItemId );

    if( !item || !item->GetSubMenu() )
        return;

    wxMenu* source = item->GetSubMenu();

    // Conditional menus rebuild their contents when they are about to be shown.
    if( ACTION_MENU* actionMenu = dynamic_cast<ACTION_MENU*>( source ) )
        actionMenu->UpdateAll();

    m_popupOwners.clear();

    std::unique_ptr<wxMenu> popup( clonePopup( source ) );
    aEvent.PopupMenu( popup.get() );
}


void RIBBON::onStateTimer( wxTimerEvent& aEvent )
{
    if( !IsShownOnScreen() )
        return;

    // Leave KiCad alone while it is yielding (file load) or running a modal dialog.
    wxEventLoopBase* loop = wxEventLoopBase::GetActive();

    if( !loop || loop->IsYielding() || !loop->IsMain() )
        return;

    if( !menuBarIsCurrent() )
    {
        Rebuild();
        return;
    }

    // Plugins become ready one by one after start, and are installed, removed or have
    // their button switched on or off in the preferences: the plugin buttons follow.
    if( ++m_pluginPollTicks >= PLUGIN_POLL_TICKS )
    {
        m_pluginPollTicks = 0;

        if( pluginSignature() != m_pluginSignature )
        {
            Rebuild();
            return;
        }
    }

    if( m_mark && m_mark->Expired() )
        clearMark();

    int activeIndex = GetActivePage();

    if( activeIndex < 0 )
        return;

    wxRibbonPage* activePage = GetPage( activeIndex );

    for( ENTRY& entry : m_entries )
    {
        if( entry.page != activePage || entry.isSubmenu )
            continue;

        bool enabled = true;
        bool checked = false;

        switch( entry.source )
        {
        case SOURCE::CUSTOM:
            if( entry.customIndex < m_customButtons.size()
                && m_customButtons[entry.customIndex].isChecked )
            {
                checked = m_customButtons[entry.customIndex].isChecked();
            }

            break;

        case SOURCE::ACTION:
            queryUiState( entry.action->GetUIId(), enabled, checked );
            break;

        case SOURCE::PLUGIN:
            break;

        case SOURCE::MENU_ITEM:
            queryUiState( entry.menuItemId, enabled, checked );
            break;
        }

        if( entry.lastEnabled != (int) enabled )
        {
            entry.bar->EnableButton( entry.buttonId, enabled );
            entry.lastEnabled = (int) enabled;
        }

        if( entry.checkable && entry.lastChecked != (int) checked )
        {
            entry.bar->ToggleButton( entry.buttonId, checked );
            entry.lastChecked = (int) checked;
        }
    }
}
