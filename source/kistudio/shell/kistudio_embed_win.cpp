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

// Frame hosting for Windows.  A hosted frame becomes a child window (WS_CHILD) of the
// workspace window's container with SetParent, and gets its own window style back when it
// is detached.
//
// A dialog is placed in a frame the same way.  What is different about a dialog is that the
// program waits for it: wxWidgets and KiCad disable the frame that opened it (or every
// window of the program) while it is shown, and Windows gives no input to a window inside a
// disabled one.  So while such a dialog is watched (WatchAround) the windows it is in are
// kept enabled for Windows, and the input for everything else in them is taken out of the
// message queue instead: the dialog works, the rest of the window does not, and the window
// can still be moved and minimised.

#include "shell/kistudio_embed.h"
#include "shell/kistudio_theme.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include <wx/app.h>
#include <wx/event.h>
#include <wx/eventfilter.h>
#include <wx/frame.h>
#include <wx/toplevel.h>
#include <wx/utils.h>
#include <wx/window.h>

#include <wx/msw/private.h>

#include <commctrl.h>
#include <dwmapi.h>
#include <shobjidl.h>
#include <propsys.h>
#include <propkey.h>
#include <propvarutil.h>
#include <shellapi.h>
#include <shlobj.h>

#pragma comment( lib, "comctl32.lib" )
#pragma comment( lib, "dwmapi.lib" )
#pragma comment( lib, "propsys.lib" )
#pragma comment( lib, "shell32.lib" )

using namespace KISTUDIO;


namespace
{
// The shell is part of each of the program's modules (kicad.exe and the editors' DLLs),
// so a variable here exists once per module.  What has to be known to all of them is
// kept where all of them find it: in properties of the windows themselves.

/// On a hosted frame: its window styles from before it was hosted.
const wchar_t* const PROPERTY_HOSTED = L"KiStudio.Hosted";
const wchar_t* const PROPERTY_STYLE = L"KiStudio.Style";
const wchar_t* const PROPERTY_EX_STYLE = L"KiStudio.ExStyle";

/// On a hosted window that had an owner (a dialog): that owner, to give it back.
const wchar_t* const PROPERTY_OWNER = L"KiStudio.Owner";

/// On a hosted frame: the control in it that had the keyboard last.
const wchar_t* const PROPERTY_LAST_FOCUS = L"KiStudio.LastFocus";

/// On a container: the hosted frame that was last told it is the active one.
const wchar_t* const PROPERTY_ACTIVE = L"KiStudio.Active";

/// On a window: when its close button (or Alt+F4) was last used, as a tick count (never 0).
const wchar_t* const PROPERTY_CLOSE_TICK = L"KiStudio.CloseTick";

/// The styles that make a window one of the desktop's: caption, borders, buttons.
const LONG_PTR DESKTOP_STYLES = WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX
                                | WS_MAXIMIZEBOX | WS_SYSMENU | WS_MAXIMIZE | WS_MINIMIZE;

const LONG_PTR DESKTOP_EX_STYLES = WS_EX_APPWINDOW | WS_EX_WINDOWEDGE | WS_EX_DLGMODALFRAME
                                   | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_TOOLWINDOW;

HHOOK s_closeButtonHook = nullptr;


HWND hwndOf( const wxWindow* aWindow )
{
    return aWindow ? (HWND) aWindow->GetHandle() : nullptr;
}


bool isOrHolds( HWND aWindow, HWND aOther )
{
    return aWindow && aOther && ( aWindow == aOther || ::IsChild( aWindow, aOther ) );
}


bool isHosted( HWND aWindow )
{
    return aWindow && ::GetProp( aWindow, PROPERTY_HOSTED ) != nullptr;
}


/// The hosted frame a window is in (or is), or nothing.
HWND hostedHolding( HWND aWindow )
{
    for( HWND window = aWindow; window; window = ::GetAncestor( window, GA_PARENT ) )
    {
        if( isHosted( window ) )
            return window;
    }

    return nullptr;
}


/// Ask a frame and everything in it to be drawn again.  A frame that is placed, fitted or
/// brought to the front has parts that were not on the screen before.
void redraw( HWND aFrame )
{
    ::RedrawWindow( aFrame, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN );
}


/// Tell a frame that it has become the active one, or that it no longer is.  Windows tells
/// top-level windows; a hosted frame is a child window and would never hear of it.
void announceActive( HWND aFrame, bool aActive )
{
    wxWindow* frame = ::IsWindow( aFrame ) ? wxFindWinFromHandle( aFrame ) : nullptr;

    if( !frame )
        return;

    wxActivateEvent* event = new wxActivateEvent( wxEVT_ACTIVATE, aActive, frame->GetId() );
    event->SetEventObject( frame );
    wxQueueEvent( frame, event );
}


void setActive( HWND aFrame )
{
    HWND container = aFrame ? ::GetParent( aFrame ) : nullptr;

    if( !container )
        return;

    HWND previous = (HWND) ::GetProp( container, PROPERTY_ACTIVE );

    if( previous == aFrame )
        return;

    ::SetProp( container, PROPERTY_ACTIVE, (HANDLE) aFrame );

    if( previous && isHosted( previous ) )
        announceActive( previous, false );

    announceActive( aFrame, true );
}


/// Remember, for the hosted frame that has the keyboard, which of its controls has it.
void noteFocus()
{
    HWND focus = ::GetFocus();
    HWND frame = hostedHolding( focus );

    if( frame && focus != frame )
        ::SetProp( frame, PROPERTY_LAST_FOCUS, (HANDLE) focus );
}


/// Take a frame's hosting properties off it again.
void forget( HWND aFrame )
{
    if( HWND container = ::GetParent( aFrame ) )
    {
        if( (HWND) ::GetProp( container, PROPERTY_ACTIVE ) == aFrame )
            ::RemoveProp( container, PROPERTY_ACTIVE );
    }

    ::RemoveProp( aFrame, PROPERTY_HOSTED );
    ::RemoveProp( aFrame, PROPERTY_STYLE );
    ::RemoveProp( aFrame, PROPERTY_EX_STYLE );
    ::RemoveProp( aFrame, PROPERTY_OWNER );
    ::RemoveProp( aFrame, PROPERTY_LAST_FOCUS );
}


/// Notices clicks and keyboard arrivals in hosted frames, which is when a frame becomes the
/// active one.
class ACTIVATION_FILTER : public wxEventFilter
{
public:
    int FilterEvent( wxEvent& aEvent ) override
    {
        const wxEventType type = aEvent.GetEventType();

        if( type == wxEVT_LEFT_DOWN || type == wxEVT_RIGHT_DOWN || type == wxEVT_MIDDLE_DOWN
            || type == wxEVT_SET_FOCUS )
        {
            if( wxWindow* window = dynamic_cast<wxWindow*>( aEvent.GetEventObject() ) )
            {
                if( HWND frame = hostedHolding( hwndOf( window ) ) )
                    setActive( frame );
            }
        }

        return Event_Skip;
    }
};


LRESULT CALLBACK closeButtonProc( int aCode, WPARAM aWParam, LPARAM aLParam )
{
    if( aCode == HC_ACTION )
    {
        const CWPSTRUCT* message = reinterpret_cast<const CWPSTRUCT*>( aLParam );

        if( message->message == WM_SYSCOMMAND && ( message->wParam & 0xFFF0 ) == SC_CLOSE )
        {
            const ULONG_PTR tick = std::max<DWORD>( 1, ::GetTickCount() );
            ::SetProp( message->hwnd, PROPERTY_CLOSE_TICK, (HANDLE) tick );
        }
        else if( message->message == WM_NCDESTROY )
        {
            ::RemoveProp( message->hwnd, PROPERTY_CLOSE_TICK );
            ::RemoveProp( message->hwnd, PROPERTY_ACTIVE );

            if( isHosted( message->hwnd ) )
                forget( message->hwnd );
        }
    }

    return ::CallNextHookEx( s_closeButtonHook, aCode, aWParam, aLParam );
}


/// True the first time it is asked in this process, by whichever module asks first.
bool firstInProcess( const wxString& aVariable )
{
    if( wxGetEnv( aVariable, nullptr ) )
        return false;

    wxSetEnv( aVariable, wxS( "1" ) );
    return true;
}


/// True while a menu or a drop-down of the program has the input to itself.
bool inMenuMode()
{
    GUITHREADINFO info = {};
    info.cbSize = sizeof( info );

    return ::GetGUIThreadInfo( ::GetCurrentThreadId(), &info )
           && ( info.flags & ( GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_SYSTEMMENUMODE ) );
}


// ---------------------------------------------------------------------------------------
// Dialogs placed in windows
// ---------------------------------------------------------------------------------------

const UINT_PTR PLACED_SUBCLASS = 0x4B695374; // "KiSt"

// The rectangle of its container a placed window is to keep, when it is not all of it
// (a dialog scrolled in its dock): set by Fit() with an area.
const wchar_t* const PROPERTY_AREA_SET = L"KiStudio.AreaSet";
const wchar_t* const PROPERTY_AREA_X = L"KiStudio.AreaX";
const wchar_t* const PROPERTY_AREA_Y = L"KiStudio.AreaY";
const wchar_t* const PROPERTY_AREA_WIDTH = L"KiStudio.AreaWidth";
const wchar_t* const PROPERTY_AREA_HEIGHT = L"KiStudio.AreaHeight";


void setPlacedArea( HWND aWindow, const RECT* aArea )
{
    if( !aArea )
    {
        ::RemoveProp( aWindow, PROPERTY_AREA_SET );
        return;
    }

    ::SetProp( aWindow, PROPERTY_AREA_X, (HANDLE) (LONG_PTR) aArea->left );
    ::SetProp( aWindow, PROPERTY_AREA_Y, (HANDLE) (LONG_PTR) aArea->top );
    ::SetProp( aWindow, PROPERTY_AREA_WIDTH, (HANDLE) (LONG_PTR) ( aArea->right - aArea->left ) );
    ::SetProp( aWindow, PROPERTY_AREA_HEIGHT, (HANDLE) (LONG_PTR) ( aArea->bottom - aArea->top ) );
    ::SetProp( aWindow, PROPERTY_AREA_SET, (HANDLE) 1 );
}


/// A window that was placed in another fills it, or keeps the part of it that it was given,
/// whatever position and size it is asked to take: KiCad puts a dialog back where it last
/// was on the screen after showing it, and for a child window that would be a place inside
/// its container.
LRESULT CALLBACK placedProc( HWND aWindow, UINT aMessage, WPARAM aWParam, LPARAM aLParam,
                             UINT_PTR aId, DWORD_PTR aData )
{
    if( aMessage == WM_WINDOWPOSCHANGING )
    {
        WINDOWPOS* position = reinterpret_cast<WINDOWPOS*>( aLParam );
        HWND       container = ::GetParent( aWindow );
        RECT       client = {};

        if( ( ::GetWindowLongPtr( aWindow, GWL_STYLE ) & WS_CHILD ) && container
            && ::GetClientRect( container, &client ) && client.right > 1 && client.bottom > 1 )
        {
            if( ::GetProp( aWindow, PROPERTY_AREA_SET ) )
            {
                position->x = (int) (LONG_PTR) ::GetProp( aWindow, PROPERTY_AREA_X );
                position->y = (int) (LONG_PTR) ::GetProp( aWindow, PROPERTY_AREA_Y );
                position->cx = (int) (LONG_PTR) ::GetProp( aWindow, PROPERTY_AREA_WIDTH );
                position->cy = (int) (LONG_PTR) ::GetProp( aWindow, PROPERTY_AREA_HEIGHT );
            }
            else
            {
                position->x = 0;
                position->y = 0;
                position->cx = client.right;
                position->cy = client.bottom;
            }

            position->flags &= ~( SWP_NOMOVE | SWP_NOSIZE );
        }
    }
    else if( aMessage == WM_NCDESTROY )
    {
        ::RemoveWindowSubclass( aWindow, placedProc, aId );
    }

    return ::DefSubclassProc( aWindow, aMessage, aWParam, aLParam );
}


/// Asked about every dialog of the program that is about to be shown, and told when one
/// that was placed is shown.  These belong to this module's copy of the shell.
std::function<wxWindow*( wxTopLevelWindow* )> s_containerFor;
std::function<void( wxTopLevelWindow* )>      s_placedShown;


/// The dialog that is watched, and what is around it.
struct AROUND_WATCH
{
    HWND              frame = nullptr;    ///< the frame that waits for the dialog
    HWND              dialog = nullptr;
    std::vector<HWND> ancestors;          ///< the windows the dialog is in, innermost first
    EMBED::AROUND     events;
    HHOOK             hook = nullptr;
};

AROUND_WATCH s_around;


/// The window on the desktop that the watched dialog is shown in.
HWND aroundRoot()
{
    return s_around.ancestors.empty() ? nullptr : s_around.ancestors.back();
}


/// True while the watched dialog is there to be worked in.
bool aroundShowing()
{
    return s_around.dialog && ::IsWindow( s_around.dialog ) && ::IsWindowVisible( s_around.dialog );
}


/// True when the window the watched dialog is shown in is the one the user is working in:
/// not another program, and not a window in front of it (a message box, a dialog opened
/// from the watched one).  A hosted window can be the active one in the place of the
/// window it is in; the toolkit asks for that when it brings a frame to the front.
bool aroundIsActive()
{
    HWND active = ::GetActiveWindow();
    HWND root = aroundRoot();

    return active && root && ( active == root || ::IsChild( root, active ) );
}


/// True when no other window of the program is in front of the one the watched dialog is
/// shown in.  While the program is not the one in use there is no active window to tell
/// by; a window in front is then one that the dialog's window owns and that takes input.
bool aroundIsInFront()
{
    if( ::GetActiveWindow() )
        return aroundIsActive();

    HWND root = aroundRoot();
    HWND front = root ? ::GetWindow( root, GW_ENABLEDPOPUP ) : nullptr;

    return root && ( !front || front == root || !::IsWindowVisible( front ) );
}


/// Keep the windows the watched dialog is in enabled for Windows.  The program disables
/// them while it waits for the dialog, which would take the dialog's input away too.
///
/// Not while another window is in front of them: what that disabled is to stay disabled.
void keepReachable()
{
    HWND dialog = s_around.dialog;

    if( !dialog || !::IsWindow( dialog ) || !::IsWindowEnabled( dialog ) || s_around.ancestors.empty()
        || ::GetParent( dialog ) != s_around.ancestors.front() || !aroundIsInFront() )
    {
        return;
    }

    for( HWND window : s_around.ancestors )
    {
        if( ::IsWindow( window ) && !::IsWindowEnabled( window ) )
            ::EnableWindow( window, TRUE );
    }
}


/// Give the windows the watched dialog was in the state the program believes they have.
void restoreEnabled()
{
    for( HWND window : s_around.ancestors )
    {
        if( !::IsWindow( window ) )
            continue;

        wxWindow* object = wxFindWinFromHandle( window );

        if( object && !object->IsThisEnabled() && ::IsWindowEnabled( window ) )
            ::EnableWindow( window, FALSE );
    }
}


/// The mouse button (1 left, 2 middle, 3 right) a message says went down, or 0.
int pressedButton( UINT aMessage )
{
    switch( aMessage )
    {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK: return 1;

    case WM_MBUTTONDOWN:
    case WM_MBUTTONDBLCLK:
    case WM_NCMBUTTONDOWN:
    case WM_NCMBUTTONDBLCLK: return 2;

    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK:
    case WM_NCRBUTTONDOWN:
    case WM_NCRBUTTONDBLCLK: return 3;

    default: return 0;
    }
}


/// Look at a message of the mouse or the keyboard on its way out of the queue.  One for the
/// watched dialog goes through; one for the rest of the window the dialog is in is noted
/// and emptied, which is what being disabled would have done to it.
void sortInput( MSG* aMessage, bool aTaken )
{
    const UINT message = aMessage->message;
    const bool mouse = message >= WM_MOUSEFIRST && message <= WM_MOUSELAST;
    const bool frameMouse = message >= WM_NCMOUSEMOVE && message <= WM_NCXBUTTONDBLCLK;
    const bool key = message >= WM_KEYFIRST && message <= WM_KEYLAST;
    HWND       target = aMessage->hwnd;

    if( ( !mouse && !frameMouse && !key ) || !target )
        return;

    const int button = pressedButton( message );

    if( isOrHolds( s_around.dialog, target ) )
    {
        const bool used = button || message == WM_KEYDOWN || message == WM_SYSKEYDOWN;

        if( aTaken && used && s_around.events.usedDialog )
            s_around.events.usedDialog();

        return;
    }

    // What else is in the window the dialog is placed in (the scroll bar of the dock)
    // stays in use with it.
    if( !s_around.ancestors.empty() && ::IsChild( s_around.ancestors.front(), target ) )
        return;

    HWND root = aroundRoot();

    // A window of its own (a drop-down list, a menu, a dialog opened from this one) is not
    // part of the window the dialog is in.
    if( !root || ::GetAncestor( target, GA_ROOT ) != root )
        return;

    // The title bar and the borders of the window itself stay in use: it can be moved,
    // resized and minimised.  Its close button asks the program, which is asked in turn.
    if( frameMouse && target == root )
        return;

    if( aTaken && button && s_around.events.pressedOutside )
        s_around.events.pressedOutside( wxPoint( aMessage->pt.x, aMessage->pt.y ), button );

    // Escape leaves the dialog wherever the keyboard is: the way out that is always there.
    if( aTaken && message == WM_KEYDOWN && aMessage->wParam == VK_ESCAPE
        && s_around.events.escapePressed )
    {
        s_around.events.escapePressed();
    }

    aMessage->message = WM_NULL;
    aMessage->wParam = 0;
    aMessage->lParam = 0;
}


LRESULT CALLBACK aroundProc( int aCode, WPARAM aWParam, LPARAM aLParam )
{
    if( aCode == HC_ACTION && s_around.dialog )
    {
        keepReachable();

        if( aroundShowing() )
            sortInput( reinterpret_cast<MSG*>( aLParam ), aWParam == PM_REMOVE );
    }

    return ::CallNextHookEx( s_around.hook, aCode, aWParam, aLParam );
}


/// What this module's copy of the shell needs to hear from the toolkit about dialogs.
class DIALOG_FILTER : public wxEventFilter
{
public:
    int FilterEvent( wxEvent& aEvent ) override
    {
        const wxEventType type = aEvent.GetEventType();

        if( type == wxEVT_INIT_DIALOG )
            place( dynamic_cast<wxTopLevelWindow*>( aEvent.GetEventObject() ) );
        else if( type == wxEVT_SHOW )
            shown( static_cast<wxShowEvent&>( aEvent ) );
        else if( type == wxEVT_CLOSE_WINDOW )
            return closing( static_cast<wxCloseEvent&>( aEvent ) );

        return Event_Skip;
    }

private:
    /// A dialog sets up what is in it just before it is shown, and says so first.  That
    /// is the moment to place it: it is complete, and has not been on the screen.
    void place( wxTopLevelWindow* aWindow )
    {
        HWND window = hwndOf( aWindow );

        if( !window || !s_containerFor || ::IsWindowVisible( window )
            || ( ::GetWindowLongPtr( window, GWL_STYLE ) & WS_CHILD ) )
        {
            return;
        }

        wxWindow* container = s_containerFor( aWindow );

        if( container && EMBED::Attach( aWindow, container ) )
            ::SetWindowSubclass( window, placedProc, PLACED_SUBCLASS, 0 );
    }

    void shown( wxShowEvent& aEvent )
    {
        wxTopLevelWindow* window = dynamic_cast<wxTopLevelWindow*>( aEvent.GetEventObject() );
        HWND              handle = hwndOf( window );

        if( aEvent.IsShown() && handle && s_placedShown && isHosted( handle )
            && ( ::GetWindowLongPtr( handle, GWL_STYLE ) & WS_CHILD ) )
        {
            s_placedShown( window );
        }
    }

    /// The window the watched dialog is in is asked to close.  The dialog is in the way:
    /// whoever watches is told instead, and closes the dialog first.
    int closing( wxCloseEvent& aEvent )
    {
        HWND window = hwndOf( dynamic_cast<wxWindow*>( aEvent.GetEventObject() ) );

        if( !window || !aroundShowing() || !aEvent.CanVeto() || !s_around.events.closeRequested
            || ( window != aroundRoot() && window != s_around.frame ) )
        {
            return Event_Skip;
        }

        aEvent.Veto();
        s_around.events.closeRequested();
        return Event_Processed;
    }
};


void installDialogFilter()
{
    static bool installed = false;

    if( !installed )
    {
        installed = true;
        wxEvtHandler::AddFilter( new DIALOG_FILTER() );
    }
}
} // namespace


bool EMBED::Available()
{
    wxString value;

    return !( wxGetEnv( wxS( "KISTUDIO_EMBED" ), &value ) && value == wxS( "0" ) );
}


bool EMBED::SteadiesDrawings()
{
    return false;
}


bool EMBED::PrepareContainer( wxWindow* aContainer, const wxColour& aBackdrop )
{
    HWND container = hwndOf( aContainer );

    if( !container )
        return false;

    // The container does not draw over the frames inside it.
    LONG_PTR style = ::GetWindowLongPtr( container, GWL_STYLE );

    if( !( style & WS_CLIPCHILDREN ) )
        ::SetWindowLongPtr( container, GWL_STYLE, style | WS_CLIPCHILDREN );

    aContainer->SetBackgroundColour( aBackdrop );
    return true;
}


void EMBED::MakeCompact( wxWindow* aTextField )
{
}


void EMBED::SetBackdrop( wxWindow* aWindow, const wxColour& aBackdrop )
{
}


void EMBED::ApplyGeometry( wxWindow* aWindow )
{
    // Windows moves and sizes a window at the moment it is asked to.
}


bool EMBED::SampleColour( wxWindow* aWindow, const wxPoint& aPoint, wxColour& aColour )
{
    HWND window = hwndOf( aWindow );

    if( !window || !::IsWindowVisible( window ) )
        return false;

    RECT client;

    if( !::GetClientRect( window, &client ) || aPoint.x < 0 || aPoint.y < 0
        || aPoint.x >= client.right || aPoint.y >= client.bottom )
    {
        return false;
    }

    // From the screen, which also has what OpenGL drew.
    POINT point = { aPoint.x, aPoint.y };
    ::ClientToScreen( window, &point );

    HDC      screen = ::GetDC( nullptr );
    COLORREF colour = ::GetPixel( screen, point.x, point.y );
    ::ReleaseDC( nullptr, screen );

    if( colour == CLR_INVALID )
        return false;

    aColour.Set( GetRValue( colour ), GetGValue( colour ), GetBValue( colour ) );
    return true;
}


void EMBED::KeepContents( wxWindow* aWindow )
{
}


bool EMBED::Attach( wxTopLevelWindow* aFrame, wxWindow* aContainer )
{
    HWND frame = hwndOf( aFrame );
    HWND container = hwndOf( aContainer );

    if( !frame || !container )
        return false;

    LONG_PTR style = ::GetWindowLongPtr( frame, GWL_STYLE );
    LONG_PTR exStyle = ::GetWindowLongPtr( frame, GWL_EXSTYLE );

    if( ( style & WS_CHILD ) && ::GetParent( frame ) == container )
        return true;

    if( !( style & WS_CHILD ) )
    {
        ::SetProp( frame, PROPERTY_STYLE, (HANDLE) style );
        ::SetProp( frame, PROPERTY_EX_STYLE, (HANDLE) exStyle );

        // A dialog is owned by the window it was opened from; a child window has no owner.
        if( HWND owner = ::GetWindow( frame, GW_OWNER ) )
            ::SetProp( frame, PROPERTY_OWNER, (HANDLE) owner );

        // A child window has no menu bar; the ribbon shows the frame's menus.
        if( ::GetMenu( frame ) )
            ::SetMenu( frame, nullptr );

        // The style first, then the parent, as SetParent asks for.
        style = ( style & ~DESKTOP_STYLES ) | WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
        exStyle &= ~DESKTOP_EX_STYLES;

        ::SetWindowLongPtr( frame, GWL_STYLE, style );
        ::SetWindowLongPtr( frame, GWL_EXSTYLE, exStyle );
    }

    ::SetProp( frame, PROPERTY_HOSTED, (HANDLE) 1 );

    if( !::SetParent( frame, container ) )
        return false;

    RECT client = {};
    ::GetClientRect( container, &client );

    ::SetWindowPos( frame, HWND_TOP, 0, 0, std::max<int>( 1, client.right ),
                    std::max<int>( 1, client.bottom ), SWP_FRAMECHANGED | SWP_NOACTIVATE );

    // Focus rectangles and underlined letters follow the new top-level window.
    ::SendMessage( frame, WM_UPDATEUISTATE, MAKEWPARAM( UIS_INITIALIZE, 0 ), 0 );

    Fit( aFrame, aContainer, true );
    redraw( frame );
    return true;
}


bool EMBED::Detach( wxTopLevelWindow* aFrame, const wxRect& aScreenRect )
{
    HWND frame = hwndOf( aFrame );

    if( !frame )
        return false;

    LONG_PTR style = ::GetWindowLongPtr( frame, GWL_STYLE );

    if( !( style & WS_CHILD ) )
        return true;

    noteFocus();

    const bool visible = ( style & WS_VISIBLE ) != 0;
    LONG_PTR   desktopStyle = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    LONG_PTR   desktopExStyle = ::GetWindowLongPtr( frame, GWL_EXSTYLE );

    if( ::GetProp( frame, PROPERTY_STYLE ) )
    {
        // KiCad may have asked for the frame to be maximised; as a detached window it
        // starts out at the requested size, and the user can maximise it from there.
        desktopStyle = (LONG_PTR) ::GetProp( frame, PROPERTY_STYLE )
                       & ~( WS_MAXIMIZE | WS_MINIMIZE | WS_VISIBLE | WS_CHILD );
        desktopExStyle = (LONG_PTR) ::GetProp( frame, PROPERTY_EX_STYLE );
    }

    if( visible )
        desktopStyle |= WS_VISIBLE;

    HWND owner = (HWND) ::GetProp( frame, PROPERTY_OWNER );

    forget( frame );
    ::RemoveWindowSubclass( frame, placedProc, PLACED_SUBCLASS );
    setPlacedArea( frame, nullptr );

    // The parent first, then the style: the reverse of Attach.
    ::SetParent( frame, nullptr );
    ::SetWindowLongPtr( frame, GWL_STYLE, desktopStyle );
    ::SetWindowLongPtr( frame, GWL_EXSTYLE, desktopExStyle );

    // A dialog goes back in front of the window it belongs to, and off the taskbar.
    if( owner && ::IsWindow( owner ) )
        ::SetWindowLongPtr( frame, GWLP_HWNDPARENT, (LONG_PTR) owner );

    // The frame's menu bar stays away, as on the other platforms: the ribbon has its menus.

    ::SetWindowPos( frame, HWND_TOP, aScreenRect.x, aScreenRect.y,
                    std::max( 200, aScreenRect.width ), std::max( 150, aScreenRect.height ),
                    SWP_FRAMECHANGED | ( visible ? SWP_SHOWWINDOW : 0 ) );

    // Windows draws a title bar's icon from the icon it was last given while the window
    // had a title bar; the frame was given its icon while it was hosted.  It is given
    // again (taken away first, so that Windows sees a change).
    for( WPARAM kind : { (WPARAM) ICON_SMALL, (WPARAM) ICON_BIG } )
    {
        if( LRESULT icon = ::SendMessage( frame, WM_GETICON, kind, 0 ) )
        {
            ::SendMessage( frame, WM_SETICON, kind, 0 );
            ::SendMessage( frame, WM_SETICON, kind, icon );
        }
    }

    redraw( frame );
    return true;
}


bool EMBED::IsAttached( wxTopLevelWindow* aFrame, wxWindow* aContainer )
{
    HWND frame = hwndOf( aFrame );
    HWND container = hwndOf( aContainer );

    if( !frame || !container )
        return false;

    return ( ::GetWindowLongPtr( frame, GWL_STYLE ) & WS_CHILD ) && ::GetParent( frame ) == container;
}


bool EMBED::Fit( wxTopLevelWindow* aFrame, wxWindow* aContainer, bool aAnnouncePosition,
                 const wxRect* aArea )
{
    HWND frame = hwndOf( aFrame );
    HWND container = hwndOf( aContainer );

    if( !frame || !container || ::GetParent( frame ) != container )
        return false;

    RECT client = {};
    RECT current = {};

    if( !::GetClientRect( container, &client ) || !::GetWindowRect( frame, &current )
        || client.right <= 1 || client.bottom <= 1 )
    {
        return false;
    }

    // The frame's rectangle, in the container's coordinates.
    ::MapWindowPoints( nullptr, container, reinterpret_cast<POINT*>( &current ), 2 );

    // All of the container, the part of it the workspace gives this frame, or the
    // rectangle asked for (which may reach past the container).
    RECT         target = client;
    const wxRect area = aArea ? *aArea : DocumentArea( aFrame, aContainer );

    if( aArea )
    {
        target.left = area.x;
        target.top = area.y;
        target.right = area.x + area.width;
        target.bottom = area.y + area.height;
    }
    else if( !area.IsEmpty() )
    {
        target.left = std::max<LONG>( 0, area.x );
        target.top = std::max<LONG>( 0, area.y );
        target.right = std::min<LONG>( client.right, area.x + area.width );
        target.bottom = std::min<LONG>( client.bottom, area.y + area.height );
    }

    // A placed dialog is held to this rectangle by placedProc, whatever else asks to move
    // or size it; a frame of the workspace is not subclassed and the properties do nothing.
    setPlacedArea( frame, aArea ? &target : nullptr );

    if( target.right - target.left <= 1 || target.bottom - target.top <= 1 )
        return false;

    if( current.left == target.left && current.top == target.top
        && current.right == target.right && current.bottom == target.bottom )
    {
        return false;
    }

    ::SetWindowPos( frame, nullptr, target.left, target.top, target.right - target.left,
                    target.bottom - target.top, SWP_NOZORDER | SWP_NOACTIVATE );
    return true;
}


void EMBED::PlaceOver( wxTopLevelWindow* aWindow, const wxRect& aArea )
{
    HWND window = hwndOf( aWindow );

    if( !window )
        return;

    // The invisible resize borders: how far the window's rectangle reaches past what DWM
    // draws of it on each side.
    RECT outer = {};
    RECT seen = {};
    LONG left = 0;
    LONG top = 0;
    LONG right = 0;
    LONG bottom = 0;

    if( ::GetWindowRect( window, &outer )
        && SUCCEEDED( ::DwmGetWindowAttribute( window, DWMWA_EXTENDED_FRAME_BOUNDS, &seen,
                                               sizeof( seen ) ) ) )
    {
        left = seen.left - outer.left;
        top = seen.top - outer.top;
        right = outer.right - seen.right;
        bottom = outer.bottom - seen.bottom;
    }

    ::SetWindowPos( window, nullptr, aArea.x - left, aArea.y - top, aArea.width + left + right,
                    aArea.height + top + bottom, SWP_NOZORDER | SWP_NOACTIVATE );
}


void EMBED::Raise( wxTopLevelWindow* aFrame )
{
    HWND frame = hwndOf( aFrame );

    if( !frame )
        return;

    ::SetWindowPos( frame, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE );

    // What was under another frame until now has to be drawn.
    if( isHosted( frame ) )
        redraw( frame );
}


bool EMBED::IsFrontmost( wxTopLevelWindow* aFrame, wxWindow* aContainer )
{
    HWND frame = hwndOf( aFrame );
    HWND container = hwndOf( aContainer );

    if( !frame || !container )
        return false;

    // Children are listed from the top of the stack to the bottom.
    for( HWND child = ::GetWindow( container, GW_CHILD ); child;
         child = ::GetWindow( child, GW_HWNDNEXT ) )
    {
        if( ::IsWindowVisible( child ) )
            return child == frame;
    }

    return false;
}


void EMBED::Focus( wxTopLevelWindow* aFrame, bool aChooseControl )
{
    HWND frame = hwndOf( aFrame );

    if( !frame || !::IsWindowVisible( frame ) )
        return;

    noteFocus();

    if( isHosted( frame ) )
        setActive( frame );

    // A control that was hidden with the keyboard in it (a dialog that has been closed)
    // does not count: the keys would go nowhere.
    HWND focus = ::GetFocus();

    if( isOrHolds( frame, focus ) && ::IsWindowVisible( focus ) )
        return;

    // The control that had the keyboard the last time, when it can still take it.
    HWND last = (HWND) ::GetProp( frame, PROPERTY_LAST_FOCUS );

    if( last && ::IsWindow( last ) && ::IsChild( frame, last ) && ::IsWindowVisible( last )
        && ::IsWindowEnabled( last ) )
    {
        ::SetFocus( last );
        return;
    }

    // Otherwise the frame itself; KiCad's editors pass the keyboard on to their drawing
    // when they are told that they are active.
    if( aChooseControl )
        ::SetFocus( frame );
}


bool EMBED::KeyboardIsOnHost( wxTopLevelWindow* aHost, wxWindow* aContainer )
{
    HWND host = hwndOf( aHost );
    HWND container = hwndOf( aContainer );

    if( !host || !container )
        return false;

    // Walk up from the window that has the keyboard: through the container means a hosted
    // frame has it, reaching the workspace window first means the workspace itself has.
    HWND focus = ::GetFocus();

    for( int depth = 0; focus && depth < 64; ++depth )
    {
        if( focus == container )
            return false;

        if( focus == host )
            return true;

        focus = ::GetAncestor( focus, GA_PARENT );
    }

    return false;
}


void EMBED::InstallClickToFocus()
{
    // Windows gives the keyboard to the control that is clicked.  What is missing for a
    // hosted frame is the news that it is the active window now.  One filter per process,
    // whichever of the program's modules asks first.
    if( firstInProcess( wxS( "KISTUDIO_CLICK_FOCUS_INSTALLED" ) ) )
        wxEvtHandler::AddFilter( new ACTIVATION_FILTER() );
}


bool EMBED::TrackPointer()
{
    return false;
}


void EMBED::WatchDialogs( std::function<wxWindow*( wxTopLevelWindow* )> aContainerFor,
                          std::function<void( wxTopLevelWindow* )>      aShown )
{
    s_containerFor = std::move( aContainerFor );
    s_placedShown = std::move( aShown );
    installDialogFilter();
}


void EMBED::Release( wxTopLevelWindow* aWindow )
{
    HWND window = hwndOf( aWindow );

    if( !window || !( ::GetWindowLongPtr( window, GWL_STYLE ) & WS_CHILD ) )
        return;

    RECT rect = {};
    ::GetWindowRect( window, &rect );
    Detach( aWindow, wxRect( rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top ) );
}


bool EMBED::HasKeyboard( wxWindow* aWindow )
{
    return isOrHolds( hwndOf( aWindow ), ::GetFocus() );
}


void EMBED::WatchAround( wxTopLevelWindow* aFrame, wxTopLevelWindow* aDialog, AROUND aEvents )
{
    StopWatchingAround();

    HWND frame = hwndOf( aFrame );
    HWND dialog = hwndOf( aDialog );

    // Only a dialog that is placed in a window needs this; one that is a window of its own
    // is looked after by Windows.
    if( !frame || !dialog || !( ::GetWindowLongPtr( dialog, GWL_STYLE ) & WS_CHILD ) )
        return;

    s_around.frame = frame;
    s_around.dialog = dialog;
    s_around.events = std::move( aEvents );

    HWND desktop = ::GetDesktopWindow();

    for( HWND window = ::GetAncestor( dialog, GA_PARENT ); window && window != desktop;
         window = ::GetAncestor( window, GA_PARENT ) )
    {
        s_around.ancestors.push_back( window );
    }

    if( s_around.ancestors.empty() )
    {
        s_around = AROUND_WATCH();
        return;
    }

    // The dialog is the active one of its container from the start.  Being told so later
    // would have it choose a control for the keyboard again.
    ::SetProp( s_around.ancestors.front(), PROPERTY_ACTIVE, (HANDLE) dialog );

    installDialogFilter();
    s_around.hook = ::SetWindowsHookEx( WH_GETMESSAGE, aroundProc, nullptr, ::GetCurrentThreadId() );

    keepReachable();
}


void EMBED::KeepWatchingAround()
{
    HWND dialog = s_around.dialog;
    HWND root = aroundRoot();

    if( !dialog || !root )
        return;

    keepReachable();

    if( !aroundShowing() || !aroundIsActive() || inMenuMode() )
        return;

    if( !::IsWindowEnabled( dialog ) )
    {
        // A window opened from the dialog is in front of it and has disabled it.  Windows
        // does not let the window behind such a one be chosen; this one has been kept
        // enabled and can be, so the window in front is chosen again here.
        HWND front = ::GetWindow( root, GW_ENABLEDPOPUP );

        if( front && front != root && ::IsWindowVisible( front ) && ::IsWindowEnabled( front ) )
            ::SetActiveWindow( front );

        return;
    }

    if( !::IsWindowEnabled( root ) )
        return;

    // The keyboard belongs in the dialog.  Windows hands it to the outer window (after
    // switching between programs, when a window opened from the dialog has closed), and
    // that passes it on to a control the program is not listening to at the moment.
    HWND focus = ::GetFocus();

    if( isOrHolds( dialog, focus ) && ::IsWindowVisible( focus ) )
    {
        if( focus != dialog )
            ::SetProp( dialog, PROPERTY_LAST_FOCUS, (HANDLE) focus );

        return;
    }

    // With a drop-down or another window of the dialog's: leave it there.
    if( focus && ::GetAncestor( focus, GA_ROOT ) != root )
        return;

    HWND last = (HWND) ::GetProp( dialog, PROPERTY_LAST_FOCUS );

    if( last && ::IsWindow( last ) && ::IsChild( dialog, last ) && ::IsWindowVisible( last )
        && ::IsWindowEnabled( last ) )
    {
        ::SetFocus( last );
    }
    else
    {
        ::SetFocus( dialog );
    }
}


void EMBED::StopWatchingAround()
{
    if( s_around.hook )
        ::UnhookWindowsHookEx( s_around.hook );

    if( !s_around.ancestors.empty() )
    {
        HWND container = s_around.ancestors.front();

        if( ::IsWindow( container ) && (HWND) ::GetProp( container, PROPERTY_ACTIVE ) == s_around.dialog )
            ::RemoveProp( container, PROPERTY_ACTIVE );

        restoreEnabled();
    }

    s_around = AROUND_WATCH();
}


bool EMBED::IsWatching( wxTopLevelWindow* aDialog )
{
    HWND dialog = hwndOf( aDialog );

    return dialog && dialog == s_around.dialog && s_around.hook && !s_around.ancestors.empty();
}


wxTopLevelWindow* EMBED::UnreachableDialogIn( wxWindow* aContainer )
{
    HWND container = hwndOf( aContainer );

    if( !container || !::IsWindowVisible( container ) )
        return nullptr;

    HWND root = ::GetAncestor( container, GA_ROOT );

    if( !root || !::IsWindowEnabled( root ) )
        return nullptr;

    // Another window of the program is the one in use (a detached editor, a message): the
    // windows behind it may well be disabled, and are reached again through it.
    HWND active = ::GetActiveWindow();

    if( active && active != root && !::IsChild( root, active ) )
        return nullptr;

    HWND front = ::GetWindow( root, GW_ENABLEDPOPUP );

    if( front && front != root && ::IsWindowVisible( front ) )
        return nullptr;

    if( inMenuMode() || ::GetCapture() )
        return nullptr;

    for( HWND child = ::GetWindow( container, GW_CHILD ); child; child = ::GetWindow( child, GW_HWNDNEXT ) )
    {
        // A dialog placed here, shown, and itself ready for input (one that has opened a
        // window of its own in front of it is disabled, and waits for that window).
        if( !::IsWindowVisible( child ) || !::IsWindowEnabled( child )
            || !::GetProp( child, PROPERTY_HOSTED ) )
        {
            continue;
        }

        wxTopLevelWindow* dialog = dynamic_cast<wxTopLevelWindow*>( wxFindWinFromHandle( child ) );

        if( !dialog )
            continue;

        for( HWND window = container; window && window != root; window = ::GetAncestor( window, GA_PARENT ) )
        {
            if( !::IsWindowEnabled( window ) )
                return dialog;
        }
    }

    return nullptr;
}


void EMBED::NoteCloseButtons()
{
    // A close button and Alt+F4 both arrive as a system command, before the request to
    // close that the program can also make itself.  One hook per process.
    if( firstInProcess( wxS( "KISTUDIO_CLOSE_HOOK_INSTALLED" ) ) )
    {
        s_closeButtonHook = ::SetWindowsHookEx( WH_CALLWNDPROC, closeButtonProc, nullptr,
                                                ::GetCurrentThreadId() );
    }
}


bool EMBED::CloseButtonPressed( wxTopLevelWindow* aWindow )
{
    HWND window = hwndOf( aWindow );

    if( !window )
        return false;

    const DWORD tick = (DWORD) (ULONG_PTR) ::GetProp( window, PROPERTY_CLOSE_TICK );

    return tick != 0 && ::GetTickCount() - tick < 1000;
}


bool EMBED::HasInput( wxTopLevelWindow* aWindow )
{
    HWND window = hwndOf( aWindow );

    if( !window || !::IsWindowEnabled( window )
        || !::IsWindowEnabled( ::GetAncestor( window, GA_ROOT ) ) )
    {
        return false;
    }

    // An open menu or drop-down has the input to itself.
    return !inMenuMode();
}


void EMBED::RequestClose( wxTopLevelWindow* aFrame )
{
    if( HWND frame = hwndOf( aFrame ) )
        ::PostMessage( ::GetAncestor( frame, GA_ROOT ), WM_CLOSE, 0, 0 );
}


bool EMBED::ReplayClick( const wxPoint& aScreenPosition, int aButton, int aTolerance )
{
    POINT pointer = {};

    if( aButton < 1 || aButton > 3 || !::GetCursorPos( &pointer )
        || std::abs( pointer.x - aScreenPosition.x ) > aTolerance
        || std::abs( pointer.y - aScreenPosition.y ) > aTolerance )
    {
        return false;
    }

    // Not while a menu, a drop-down or a drag holds the pointer.
    if( inMenuMode() || ::GetCapture() )
        return false;

    // For the window of this program that is under the pointer, and only for the inside
    // of it: title bars and borders are the desktop's.
    HWND target = ::WindowFromPoint( pointer );

    if( !target || ::GetWindowThreadProcessId( target, nullptr ) != ::GetCurrentThreadId()
        || ::SendMessage( target, WM_NCHITTEST, 0, MAKELPARAM( pointer.x, pointer.y ) ) != HTCLIENT )
    {
        return false;
    }

    static const UINT down[] = { WM_LBUTTONDOWN, WM_MBUTTONDOWN, WM_RBUTTONDOWN };
    static const UINT up[] = { WM_LBUTTONUP, WM_MBUTTONUP, WM_RBUTTONUP };
    static const WPARAM held[] = { MK_LBUTTON, MK_MBUTTON, MK_RBUTTON };

    POINT inside = pointer;
    ::ScreenToClient( target, &inside );

    const LPARAM position = MAKELPARAM( inside.x, inside.y );

    ::PostMessage( target, WM_MOUSEMOVE, 0, position );
    ::PostMessage( target, down[aButton - 1], held[aButton - 1], position );
    ::PostMessage( target, up[aButton - 1], 0, position );
    return true;
}


void EMBED::ApplyWidgetStyle( const PALETTE& aPalette )
{
    // KiCad follows the Windows dark mode by itself.
}


void EMBED::ClaimTaskbarIdentity( wxTopLevelWindow* aWindow )
{
    // Also given to the Start menu entry by the installer (kistudio.iss): a pinned
    // KiStudio and its running windows are then one taskbar button.
    static const wchar_t* const APP_ID = L"KiStudio.Workspace";

    // For the windows that are made later, and those without an identity of their own.
    if( firstInProcess( wxS( "KISTUDIO_APP_ID_CLAIMED" ) ) )
        ::SetCurrentProcessExplicitAppUserModelID( APP_ID );

    HWND window = hwndOf( aWindow );

    if( !window )
        return;

    // KiCad gives its main window KiCad's identity directly, which counts before the
    // program's: each KiStudio window gets KiStudio's the same way.  Pinning the button
    // starts this program, under KiStudio's name and with its icon (the program's first).
    wchar_t program[MAX_PATH] = {};
    ::GetModuleFileNameW( nullptr, program, MAX_PATH );

    const std::wstring relaunch = L"\"" + std::wstring( program ) + L"\"";
    const std::wstring icon = std::wstring( program ) + L",0";

    IPropertyStore* store = nullptr;

    if( FAILED( ::SHGetPropertyStoreForWindow( window, IID_PPV_ARGS( &store ) ) ) )
        return;

    const std::pair<const PROPERTYKEY*, const wchar_t*> values[] = {
        { &PKEY_AppUserModel_ID, APP_ID },
        { &PKEY_AppUserModel_RelaunchCommand, relaunch.c_str() },
        { &PKEY_AppUserModel_RelaunchDisplayNameResource, L"KiStudio" },
        { &PKEY_AppUserModel_RelaunchIconResource, icon.c_str() },
    };

    for( const auto& [key, value] : values )
    {
        PROPVARIANT variant;

        if( SUCCEEDED( ::InitPropVariantFromString( value, &variant ) ) )
        {
            store->SetValue( *key, variant );
            ::PropVariantClear( &variant );
        }
    }

    store->Commit();
    store->Release();
}
