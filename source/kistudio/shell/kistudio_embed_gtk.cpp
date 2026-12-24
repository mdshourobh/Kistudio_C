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

// Frame hosting for GTK on X11 (Linux desktops and WSLg).  KiCad runs on the X11 backend
// of GTK on every Linux session type, so this covers Linux as a whole.

#include "shell/kistudio_embed.h"

#include "shell/kistudio_theme.h"

#include <algorithm>
#include <cstdlib>
#include <functional>

#include <wx/evtloop.h>
#include <wx/toplevel.h>
#include <wx/utils.h>
#include <wx/window.h>

// The X11 headers define very common words as macros; keep them after everything else.
#include <gtk/gtk.h>
#include <gdk/gdkx.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#if __has_include( <X11/extensions/XInput2.h> )
#include <X11/extensions/XInput2.h>
#define KISTUDIO_HAVE_XINPUT2 1
#endif

using namespace KISTUDIO;

namespace
{
Display* xDisplay()
{
    GdkDisplay* display = gdk_display_get_default();

    if( !display || !GDK_IS_X11_DISPLAY( display ) )
        return nullptr;

    return GDK_DISPLAY_XDISPLAY( display );
}


/// The X window of a wx window, creating it if the widget has not been shown yet.
Window xWindowOf( const wxWindow* aWindow )
{
    if( !aWindow || !aWindow->GetHandle() )
        return 0;

    GtkWidget* widget = aWindow->GetHandle();

    if( !gtk_widget_get_realized( widget ) )
        gtk_widget_realize( widget );

    GdkWindow* window = gtk_widget_get_window( widget );

    if( !window )
        return 0;

    // A child widget normally shares its parent's X window; a container for other
    // programs' windows needs one of its own.
    if( !gdk_window_ensure_native( window ) )
        return 0;

    return GDK_WINDOW_XID( window );
}


Window parentOf( Display* aDisplay, Window aWindow, Window* aRoot = nullptr )
{
    Window       root = 0;
    Window       parent = 0;
    Window*      children = nullptr;
    unsigned int childCount = 0;

    gdk_x11_display_error_trap_push( gdk_display_get_default() );
    Status ok = XQueryTree( aDisplay, aWindow, &root, &parent, &children, &childCount );
    gdk_x11_display_error_trap_pop_ignored( gdk_display_get_default() );

    if( children )
        XFree( children );

    if( aRoot )
        *aRoot = ok ? root : 0;

    return ok ? parent : 0;
}


/// The event code of the XInput 2 extension, which is asked for once; 0 without it.
int xiOpcodeOf( Display* aDisplay )
{
    static int xiOpcode = -1;

    if( xiOpcode == -1 )
    {
        int firstEvent = 0;
        int firstError = 0;

        if( !XQueryExtension( aDisplay, "XInputExtension", &xiOpcode, &firstEvent, &firstError ) )
            xiOpcode = 0;
    }

    return xiOpcode;
}


/// True for the release of a mouse button, as a core event or as an XInput 2 event.
bool isButtonRelease( const XEvent* aEvent )
{
    if( aEvent->type == ButtonRelease )
        return true;

    if( aEvent->type != GenericEvent )
        return false;

    // XI_ButtonRelease, from XInput2.h.
    const int xiButtonRelease = 5;
    const int xiOpcode = xiOpcodeOf( aEvent->xcookie.display );

    return xiOpcode > 0 && aEvent->xcookie.extension == xiOpcode
           && aEvent->xcookie.evtype == xiButtonRelease;
}


gboolean pointerSyncCallback( gpointer aData )
{
    *static_cast<bool*>( aData ) = false;
    EMBED::TrackPointer();
    return G_SOURCE_REMOVE;
}


/// Run EMBED::TrackPointer once the events that are being read now have been handled.
void schedulePointerSync()
{
    static bool pending = false;

    if( pending )
        return;

    pending = true;
    g_timeout_add_full( G_PRIORITY_DEFAULT, 0, pointerSyncCallback, &pending, nullptr );
}


/// A click inside a hosted frame gives that frame the keyboard.  This sees the clicks when
/// the toolkit uses core input events (plain X11 sessions); with XInput 2 (XWayland) clicks
/// arrive differently and the workspace window's periodic check hands the keyboard over.
GdkFilterReturn clickToFocusFilter( GdkXEvent* aXEvent, GdkEvent* aEvent, gpointer aData )
{
    XEvent* event = static_cast<XEvent*>( aXEvent );

    // The end of a click ends a pointer grab; see EMBED::TrackPointer.
    if( isButtonRelease( event ) )
        schedulePointerSync();

    if( event->type != ButtonPress )
        return GDK_FILTER_CONTINUE;

    GdkDisplay* display = gdk_display_get_default();
    GdkWindow*  window = gdk_x11_window_lookup_for_display( display, event->xbutton.window );

    if( !window )
        return GDK_FILTER_CONTINUE;

    GdkWindow* toplevel = gdk_window_get_effective_toplevel( window );

    if( !toplevel || gdk_window_get_window_type( toplevel ) != GDK_WINDOW_TOPLEVEL )
        return GDK_FILTER_CONTINUE;

    Display* xdisplay = event->xbutton.display;
    Window   xtoplevel = GDK_WINDOW_XID( toplevel );
    Window   root = 0;
    Window   parent = parentOf( xdisplay, xtoplevel, &root );

    // Hosted frames are the toplevels whose parent is not the root window (and not a
    // window manager frame, which is never one of this program's own windows).
    if( parent && parent != root && gdk_x11_window_lookup_for_display( display, parent ) )
    {
        gdk_x11_display_error_trap_push( display );
        XSetInputFocus( xdisplay, xtoplevel, RevertToParent, event->xbutton.time );
        gdk_x11_display_error_trap_pop_ignored( display );
    }

    return GDK_FILTER_CONTINUE;
}


/// Give a pop-up window (the window of a menu or of a tooltip) an alpha channel, so that
/// the style sheet can make it see-through.  Has to happen before the window is created
/// on the display; a window that exists but is hidden is taken down to be created anew.
void makeGlass( GtkWidget* aToplevel )
{
    if( !aToplevel || !GTK_IS_WINDOW( aToplevel ) )
        return;

    GtkStyleContext* context = gtk_widget_get_style_context( aToplevel );

    if( gtk_style_context_has_class( context, "kistudio-glass" ) )
        return;

    GdkScreen* screen = gtk_widget_get_screen( aToplevel );
    GdkVisual* visual = screen ? gdk_screen_get_rgba_visual( screen ) : nullptr;

    if( !visual || !gdk_screen_is_composited( screen ) )
        return;

    if( gtk_widget_get_realized( aToplevel ) )
    {
        if( gtk_widget_get_visible( aToplevel ) )
            return;

        gtk_widget_unrealize( aToplevel );
    }

    gtk_widget_set_visual( aToplevel, visual );
    gtk_style_context_add_class( context, "kistudio-glass" );
}


bool isTooltipWindow( GtkWidget* aToplevel )
{
    return aToplevel && GTK_IS_WINDOW( aToplevel )
           && g_strcmp0( G_OBJECT_TYPE_NAME( aToplevel ), "GtkTooltipWindow" ) == 0;
}


/// Called whenever a widget is put into a window: catches every menu as it is created
/// (a menu is placed in its own pop-up window at once) and the tooltip window's content.
gboolean glassHierarchyHook( GSignalInvocationHint* aHint, guint aParameterCount,
                             const GValue* aParameters, gpointer aData )
{
    if( aParameterCount < 1 )
        return TRUE;

    gpointer instance = g_value_peek_pointer( &aParameters[0] );

    if( !instance || !GTK_IS_WIDGET( instance ) )
        return TRUE;

    GtkWidget* widget = GTK_WIDGET( instance );
    GtkWidget* toplevel = gtk_widget_get_toplevel( widget );

    if( GTK_IS_MENU( widget ) || isTooltipWindow( toplevel ) )
        makeGlass( toplevel );

    // Stay installed.
    return TRUE;
}


/// Make menus and tooltips see-through where the desktop can blend windows.  Returns false
/// where it cannot (no compositor, no windows with an alpha channel).
bool installGlassPopups()
{
    GdkScreen* screen = gdk_screen_get_default();

    if( !screen || !gdk_screen_is_composited( screen ) || !gdk_screen_get_rgba_visual( screen ) )
        return false;

    // The pop-ups that exist already.
    GList* toplevels = gtk_window_list_toplevels();

    for( GList* entry = toplevels; entry; entry = entry->next )
    {
        GtkWidget* toplevel = GTK_WIDGET( entry->data );
        GtkWidget* child = GTK_IS_BIN( toplevel ) ? gtk_bin_get_child( GTK_BIN( toplevel ) ) : nullptr;

        if( isTooltipWindow( toplevel ) || ( child && GTK_IS_MENU( child ) ) )
            makeGlass( toplevel );
    }

    g_list_free( toplevels );

    // And every one created from now on.
    g_type_class_unref( g_type_class_ref( GTK_TYPE_MENU ) );

    const guint signal = g_signal_lookup( "hierarchy-changed", GTK_TYPE_WIDGET );

    if( signal != 0 )
        g_signal_add_emission_hook( signal, 0, glassHierarchyHook, nullptr, nullptr );

    return true;
}


/// The window of this program that a window is hosted in: the frame a docked dialog is
/// in, the workspace window for a frame.  nullptr for a window the desktop looks after.
GtkWindow* holderOf( GtkWindow* aWindow )
{
    Display* xdisplay = xDisplay();

    if( !xdisplay || !aWindow || !gtk_widget_get_realized( GTK_WIDGET( aWindow ) ) )
        return nullptr;

    GdkDisplay* display = gdk_display_get_default();
    GdkWindow*  window = gtk_widget_get_window( GTK_WIDGET( aWindow ) );

    if( !window )
        return nullptr;

    Window     root = 0;
    Window     parent = parentOf( xdisplay, GDK_WINDOW_XID( window ), &root );
    GdkWindow* holder = parent && parent != root
                                ? gdk_x11_window_lookup_for_display( display, parent )
                                : nullptr;

    if( !holder )
        return nullptr;

    // The window it is in belongs to a widget of the hosting window.
    gpointer holderWidget = nullptr;
    gdk_window_get_user_data( holder, &holderWidget );

    GtkWidget* host = holderWidget && GTK_IS_WIDGET( holderWidget )
                              ? gtk_widget_get_toplevel( GTK_WIDGET( holderWidget ) )
                              : nullptr;

    return host && GTK_IS_WINDOW( host ) && GTK_WINDOW( host ) != aWindow ? GTK_WINDOW( host )
                                                                          : nullptr;
}


/**
 * Called whenever a widget is about to be shown.  A dialog belongs to the frame it was
 * opened from, and the desktop keeps a dialog in front of the window it belongs to.  A
 * hosted frame is not a window the desktop looks after, so a dialog of one would be on
 * its own: a click on the workspace window puts that window in front of the dialog, and
 * the program then looks stuck, waiting for a dialog that cannot be seen.  Such a dialog
 * is made to belong to the workspace window, before it is created on the display.
 */
gboolean dialogOwnerHook( GSignalInvocationHint* aHint, guint aParameterCount,
                          const GValue* aParameters, gpointer aData )
{
    if( aParameterCount < 1 )
        return TRUE;

    gpointer instance = g_value_peek_pointer( &aParameters[0] );

    if( !instance || !GTK_IS_WINDOW( instance ) )
        return TRUE;

    GtkWindow* window = GTK_WINDOW( instance );
    GtkWindow* owner = gtk_window_get_transient_for( window );

    if( !owner || gtk_window_get_window_type( window ) != GTK_WINDOW_TOPLEVEL
        || !gtk_widget_get_realized( GTK_WIDGET( owner ) ) )
    {
        return TRUE;
    }

    // The owner may be hosted, and what it is hosted in may be hosted again (a dialog
    // docked in an editor that is a tab of the workspace): go out to the window the
    // desktop looks after.
    GtkWindow* host = nullptr;

    for( int depth = 0; depth < 4; ++depth )
    {
        GtkWindow* holder = holderOf( host ? host : owner );

        if( !holder )
            break;

        host = holder;
    }

    if( host && host != window )
        gtk_window_set_transient_for( window, host );

    // Stay installed.
    return TRUE;
}


// What this copy of the shell does about dialogs; see EMBED::WatchDialogs.  The shell is
// part of several of the program's shared libraries, and each looks after the dialogs of
// its own editor.
std::function<wxWindow*( wxTopLevelWindow* )> s_containerFor;
std::function<void( wxTopLevelWindow* )>      s_dialogShown;


wxTopLevelWindow* toplevelOf( GtkWidget* aWidget )
{
    for( wxWindowList::compatibility_iterator node = wxTopLevelWindows.GetFirst(); node;
         node = node->GetNext() )
    {
        wxWindow* window = node->GetData();

        if( window && window->GetHandle() == aWidget )
            return dynamic_cast<wxTopLevelWindow*>( window );
    }

    return nullptr;
}


GtkWindow* toplevelWindowOf( GSignalInvocationHint* aHint, guint aParameterCount,
                             const GValue* aParameters )
{
    if( aParameterCount < 1 )
        return nullptr;

    gpointer instance = g_value_peek_pointer( &aParameters[0] );

    if( !instance || !GTK_IS_WINDOW( instance )
        || gtk_window_get_window_type( GTK_WINDOW( instance ) ) != GTK_WINDOW_TOPLEVEL )
    {
        return nullptr;
    }

    return GTK_WINDOW( instance );
}


/**
 * Called whenever a widget has been given its native window.  For a toplevel that is the
 * moment between its creation on the display and its being shown: the desktop does not
 * know the window yet.  A dialog that is to be docked is moved into its container now,
 * so it never appears as a window of its own (and no window manager ever adopts it).
 */
gboolean dialogRealizeHook( GSignalInvocationHint* aHint, guint aParameterCount,
                            const GValue* aParameters, gpointer aData )
{
    GtkWindow* window = toplevelWindowOf( aHint, aParameterCount, aParameters );
    GdkWindow* native = window ? gtk_widget_get_window( GTK_WIDGET( window ) ) : nullptr;
    Display*   display = xDisplay();

    if( !native || !display || !s_containerFor )
        return TRUE;

    wxTopLevelWindow* dialog = toplevelOf( GTK_WIDGET( window ) );
    wxWindow*         container = dialog ? s_containerFor( dialog ) : nullptr;
    Window            containerWindow = container ? xWindowOf( container ) : 0;

    if( containerWindow )
    {
        gdk_x11_display_error_trap_push( gdk_display_get_default() );
        XReparentWindow( display, GDK_WINDOW_XID( native ), containerWindow, 0, 0 );
        XSync( display, False );
        gdk_x11_display_error_trap_pop_ignored( gdk_display_get_default() );
    }

    // Stay installed.
    return TRUE;
}


/// Called whenever a widget is shown: tells about the dialogs that were placed.
gboolean dialogShownHook( GSignalInvocationHint* aHint, guint aParameterCount,
                          const GValue* aParameters, gpointer aData )
{
    GtkWindow* window = toplevelWindowOf( aHint, aParameterCount, aParameters );

    if( window && s_dialogShown && holderOf( window ) )
    {
        if( wxTopLevelWindow* dialog = toplevelOf( GTK_WIDGET( window ) ) )
            s_dialogShown( dialog );
    }

    // Stay installed.
    return TRUE;
}


// The frame that is waiting for a docked dialog, the dialog, and who is told what the
// user does there; see EMBED::WatchAround.
GtkWidget*    s_watchedFrame = nullptr;
GtkWidget*    s_watchedDialog = nullptr;
EMBED::AROUND s_around;


/// The window the desktop looks after that a window is shown in: itself, unless it is
/// hosted (a frame in the workspace window).
GtkWindow* outermostOf( GtkWindow* aWindow )
{
    GtkWindow* outermost = aWindow;

    for( int depth = 0; depth < 4; ++depth )
    {
        GtkWindow* holder = holderOf( outermost );

        if( !holder )
            break;

        outermost = holder;
    }

    return outermost;
}


/// A mouse button or a key going down, as a core event or as an XInput 2 event: the
/// window it is for and, for a button, where on the screen and which.  aButton is 0 for
/// a key.
bool pressOf( const XEvent* aEvent, Window& aWindow, wxPoint& aScreenPosition, int& aButton )
{
    if( aEvent->type == ButtonPress )
    {
        aWindow = aEvent->xbutton.window;
        aScreenPosition = wxPoint( aEvent->xbutton.x_root, aEvent->xbutton.y_root );
        aButton = (int) aEvent->xbutton.button;
        return true;
    }

    if( aEvent->type == KeyPress )
    {
        aWindow = aEvent->xkey.window;
        aButton = 0;
        return true;
    }

#ifdef KISTUDIO_HAVE_XINPUT2
    if( aEvent->type == GenericEvent && aEvent->xcookie.data
        && xiOpcodeOf( aEvent->xcookie.display ) > 0
        && aEvent->xcookie.extension == xiOpcodeOf( aEvent->xcookie.display )
        && ( aEvent->xcookie.evtype == XI_ButtonPress || aEvent->xcookie.evtype == XI_KeyPress ) )
    {
        const XIDeviceEvent* device = static_cast<const XIDeviceEvent*>( aEvent->xcookie.data );

        aWindow = device->event;
        aScreenPosition = wxPoint( (int) device->root_x, (int) device->root_y );
        aButton = aEvent->xcookie.evtype == XI_ButtonPress ? device->detail : 0;
        return true;
    }
#endif

    return false;
}


/// Sees every event of the program before the toolkit handles it; takes note of what
/// the user does in the watched frame and its dialog.
GdkFilterReturn aroundFilter( GdkXEvent* aXEvent, GdkEvent* aEvent, gpointer aData )
{
    if( !s_watchedFrame || !s_watchedDialog )
        return GDK_FILTER_CONTINUE;

    Window  xwindow = 0;
    wxPoint position;
    int     button = 0;

    // Buttons 4 and up are the wheel.
    if( !pressOf( static_cast<XEvent*>( aXEvent ), xwindow, position, button ) || button > 3 )
        return GDK_FILTER_CONTINUE;

    GdkWindow* window = gdk_x11_window_lookup_for_display( gdk_display_get_default(), xwindow );
    GdkWindow* toplevel = window ? gdk_window_get_effective_toplevel( window ) : nullptr;

    if( !toplevel )
        return GDK_FILTER_CONTINUE;

    if( toplevel == gtk_widget_get_window( s_watchedDialog ) )
    {
        if( s_around.usedDialog )
            s_around.usedDialog();
    }
    else if( button > 0 && toplevel == gtk_widget_get_window( s_watchedFrame ) )
    {
        // A press can arrive both as a core event and as an XInput 2 event.
        static Time    lastTime = 0;
        static wxPoint lastPosition;
        const Time     now = gdk_x11_display_get_user_time( gdk_display_get_default() );

        if( !( now == lastTime && position == lastPosition ) && s_around.pressedOutside )
            s_around.pressedOutside( position, button );

        lastTime = now;
        lastPosition = position;
    }

    return GDK_FILTER_CONTINUE;
}


/// True for the window the watched frame is shown in.
bool holdsWatchedFrame( GdkWindow* aWindow )
{
    if( !aWindow || !s_watchedFrame || !GTK_IS_WINDOW( s_watchedFrame ) )
        return false;

    GtkWindow* outermost = outermostOf( GTK_WINDOW( s_watchedFrame ) );

    return gtk_widget_get_window( GTK_WIDGET( outermost ) ) == aWindow;
}


// The window whose close button was last pressed, and when; see EMBED::CloseButtonPressed.
GtkWidget* s_closeButtonWindow = nullptr;
gint64     s_closeButtonTime = 0;


/// Called whenever a window is asked to close (its close button, Alt+F4), before the
/// window's own handlers: takes note of the window, and tells when it is the one the
/// watched frame is shown in.
gboolean closeRequestHook( GSignalInvocationHint* aHint, guint aParameterCount,
                           const GValue* aParameters, gpointer aData )
{
    if( aParameterCount >= 1 )
    {
        gpointer instance = g_value_peek_pointer( &aParameters[0] );

        if( instance && GTK_IS_WINDOW( instance ) )
        {
            // For EMBED::CloseButtonPressed; the pointer is only compared.
            s_closeButtonWindow = GTK_WIDGET( instance );
            s_closeButtonTime = g_get_monotonic_time();

            if( s_around.closeRequested
                && holdsWatchedFrame( gtk_widget_get_window( GTK_WIDGET( instance ) ) ) )
            {
                s_around.closeRequested();
            }
        }
    }

    // Stay installed.
    return TRUE;
}


void installCloseRequestHook()
{
    static bool installed = false;

    if( installed )
        return;

    installed = true;
    g_type_class_unref( g_type_class_ref( GTK_TYPE_WINDOW ) );

    if( const guint closing = g_signal_lookup( "delete-event", GTK_TYPE_WIDGET ) )
        g_signal_add_emission_hook( closing, 0, closeRequestHook, nullptr, nullptr );
}


/// The same, for a request the toolkit is about to drop: while a dialog is modal it
/// does not ask the window's handlers at all.
void closeRequested( GdkWindow* aWindow )
{
    if( s_around.closeRequested && holdsWatchedFrame( aWindow ) )
        s_around.closeRequested();
}


using CLOSE_WATCHER = void ( * )( GdkWindow* );

/// Every event of the program on its way to the toolkit.
void eventHandler( GdkEvent* aEvent, gpointer aWatchers )
{
    if( aEvent->type == GDK_DELETE && aEvent->any.window )
    {
        GPtrArray* watchers = static_cast<GPtrArray*>( aWatchers );

        for( guint index = 0; index < watchers->len; ++index )
            reinterpret_cast<CLOSE_WATCHER>( g_ptr_array_index( watchers, index ) )( aEvent->any.window );
    }

    gtk_main_do_event( aEvent );
}


/// Have closeRequested told of the requests to close a window that reach the program.
/// The program has one event handler and several copies of this code (one per shared
/// library of KiCad): the list of whom to tell is kept with the display, and whichever
/// copy is watching puts the handler in place.  wxWidgets puts the toolkit's own back
/// after each of its yields, so this is done again while a dialog is watched.
void watchCloseRequests()
{
    static bool listed = false;

    const char* const key = "kistudio-close-watchers";
    GdkDisplay*       display = gdk_display_get_default();
    GPtrArray*        watchers = static_cast<GPtrArray*>( g_object_get_data( G_OBJECT( display ), key ) );

    if( !watchers )
    {
        watchers = g_ptr_array_new();
        g_object_set_data( G_OBJECT( display ), key, watchers );
    }

    if( !listed )
    {
        listed = true;
        g_ptr_array_add( watchers, reinterpret_cast<gpointer>( &closeRequested ) );
    }

    gdk_event_handler_set( eventHandler, watchers, nullptr );
}


wxString cssColour( const wxColour& aColour )
{
    return wxString::Format( wxS( "#%02x%02x%02x" ), (int) aColour.Red(), (int) aColour.Green(),
                             (int) aColour.Blue() );
}
} // namespace


bool EMBED::Available()
{
    wxString value;

    if( wxGetEnv( wxS( "KISTUDIO_EMBED" ), &value ) && value == wxS( "0" ) )
        return false;

    return xDisplay() != nullptr;
}


bool EMBED::SteadiesDrawings()
{
    return Available();
}


bool EMBED::PrepareContainer( wxWindow* aContainer, const wxColour& aBackdrop )
{
    Display* display = xDisplay();
    Window   containerWindow = xWindowOf( aContainer );

    if( !display || !containerWindow )
        return false;

    SetBackdrop( aContainer, aBackdrop );
    SetBackdrop( wxGetTopLevelParent( aContainer ), aBackdrop );
    return true;
}


void EMBED::MakeCompact( wxWindow* aTextField )
{
    if( !aTextField || !aTextField->GetHandle() )
        return;

    // The style sheet of the shell has a rule for this class.
    gtk_style_context_add_class( gtk_widget_get_style_context( aTextField->GetHandle() ),
                                 "kistudio-compact" );
}


void EMBED::SetBackdrop( wxWindow* aWindow, const wxColour& aBackdrop )
{
    if( !xDisplay() || !aWindow || !aWindow->GetHandle() )
        return;

    // A window that is drawn in directly (a canvas) has its own window for that, which
    // is not always the one of its outermost widget.
    GdkWindow* window = gtk_widget_get_window( aWindow->GetHandle() );
    GdkWindow* drawingWindow = aWindow->GTKGetDrawingWindow();

    if( !window && !drawingWindow )
        return;

    // The server paints a window's background itself, as soon as an area is uncovered and
    // before the program has drawn anything.  The toolkit has to be the one to set it: it
    // takes the background away around some of its own requests and puts back the one it
    // knows about.  The call is deprecated because GTK draws its backgrounds itself now;
    // it remains the only way to say what the server shows in the meantime.
    GdkRGBA backdrop;
    backdrop.red = aBackdrop.Red() / 255.0;
    backdrop.green = aBackdrop.Green() / 255.0;
    backdrop.blue = aBackdrop.Blue() / 255.0;
    backdrop.alpha = 1.0;

    G_GNUC_BEGIN_IGNORE_DEPRECATIONS

    if( window )
        gdk_window_set_background_rgba( window, &backdrop );

    if( drawingWindow && drawingWindow != window )
        gdk_window_set_background_rgba( drawingWindow, &backdrop );

    G_GNUC_END_IGNORE_DEPRECATIONS
}


void EMBED::ApplyGeometry( wxWindow* aWindow )
{
    if( !xDisplay() || !aWindow || !aWindow->GetHandle() )
        return;

    GtkWidget* widget = aWindow->GetHandle();

    if( !gtk_widget_get_realized( widget ) || !gtk_widget_get_has_window( widget ) )
        return;

    const wxPoint position = aWindow->GetPosition();
    const wxSize  size = aWindow->GetSize();

    if( size.x <= 0 || size.y <= 0 )
        return;

    // Both the widget's record of its place and the window itself; the layout that follows
    // then finds nothing left to do.
    GtkAllocation allocation;
    allocation.x = position.x;
    allocation.y = position.y;
    allocation.width = size.x;
    allocation.height = size.y;

    // GTK wants a widget to have been asked for its size before it is given one.
    gtk_widget_get_preferred_size( widget, nullptr, nullptr );
    gtk_widget_size_allocate( widget, &allocation );
    gdk_display_flush( gtk_widget_get_display( widget ) );
}


bool EMBED::SampleColour( wxWindow* aWindow, const wxPoint& aPoint, wxColour& aColour )
{
    if( !xDisplay() || !aWindow || !aWindow->GetHandle() )
        return false;

    GdkWindow* window = aWindow->GTKGetDrawingWindow();

    if( !window )
        window = gtk_widget_get_window( aWindow->GetHandle() );

    if( !window || !gdk_window_is_viewable( window ) || aPoint.x < 0 || aPoint.y < 0
        || aPoint.x >= gdk_window_get_width( window ) || aPoint.y >= gdk_window_get_height( window ) )
    {
        return false;
    }

    GdkPixbuf* pixel = gdk_pixbuf_get_from_window( window, aPoint.x, aPoint.y, 1, 1 );

    if( !pixel )
        return false;

    const guchar* data = gdk_pixbuf_get_pixels( pixel );
    aColour.Set( data[0], data[1], data[2] );
    g_object_unref( pixel );
    return true;
}


void EMBED::KeepContents( wxWindow* aWindow )
{
    Display* display = xDisplay();

    if( !display || !aWindow || !aWindow->GetHandle() )
        return;

    GdkWindow* window = aWindow->GTKGetDrawingWindow();

    if( !window )
        window = gtk_widget_get_window( aWindow->GetHandle() );

    // Only a window the server knows about can be kept by it.
    if( !window || !gdk_window_has_native( window ) )
        return;

    XSetWindowAttributes attributes;
    attributes.backing_store = Always;

    gdk_x11_display_error_trap_push( gdk_display_get_default() );
    XChangeWindowAttributes( display, GDK_WINDOW_XID( window ), CWBackingStore, &attributes );
    gdk_x11_display_error_trap_pop_ignored( gdk_display_get_default() );
}


bool EMBED::Attach( wxTopLevelWindow* aFrame, wxWindow* aContainer )
{
    Display* display = xDisplay();
    Window   frameWindow = xWindowOf( aFrame );
    Window   containerWindow = xWindowOf( aContainer );

    if( !display || !frameWindow || !containerWindow )
        return false;

    if( parentOf( display, frameWindow ) == containerWindow )
        return true;

    // The same request a window manager makes when it puts a client into its frame window.
    // For a visible frame the server unmaps, moves and maps it again; the window manager
    // that was looking after it lets go when it sees the window leave.
    gdk_x11_display_error_trap_push( gdk_display_get_default() );
    XReparentWindow( display, frameWindow, containerWindow, 0, 0 );
    XSync( display, False );
    bool failed = gdk_x11_display_error_trap_pop( gdk_display_get_default() ) != 0;

    if( failed )
        return false;

    // Fit also maps the frame again if the window manager hid it while letting it go.
    Fit( aFrame, aContainer, true );
    return true;
}


bool EMBED::Detach( wxTopLevelWindow* aFrame, const wxRect& aScreenRect )
{
    Display* display = xDisplay();
    Window   frameWindow = xWindowOf( aFrame );

    if( !display || !frameWindow )
        return false;

    Window root = 0;
    Window parent = parentOf( display, frameWindow, &root );

    if( !root || parent == root )
        return true;

    GtkWidget* widget = aFrame->GetHandle();

    // KiCad may have asked for the frame to be maximised; as a detached window it starts
    // out at the requested size, and the user can maximise it from there.
    if( GTK_IS_WINDOW( widget ) )
        gtk_window_unmaximize( GTK_WINDOW( widget ) );

    // Back under the root window: the window manager adopts and decorates it again.
    gdk_x11_display_error_trap_push( gdk_display_get_default() );
    XDeleteProperty( display, frameWindow, XInternAtom( display, "_NET_WM_STATE", False ) );
    XResizeWindow( display, frameWindow, std::max( 200, aScreenRect.width ),
                   std::max( 150, aScreenRect.height ) );

    // Say that the position is wanted; a window manager chooses one of its own otherwise.
    XSizeHints sizeHints = {};
    long       suppliedHints = 0;

    XGetWMNormalHints( display, frameWindow, &sizeHints, &suppliedHints );
    sizeHints.flags |= USPosition | PPosition;
    sizeHints.x = aScreenRect.x;
    sizeHints.y = aScreenRect.y;
    XSetWMNormalHints( display, frameWindow, &sizeHints );

    XReparentWindow( display, frameWindow, root, aScreenRect.x, aScreenRect.y );
    XSync( display, False );

    return gdk_x11_display_error_trap_pop( gdk_display_get_default() ) == 0;
}


bool EMBED::IsAttached( wxTopLevelWindow* aFrame, wxWindow* aContainer )
{
    Display* display = xDisplay();
    Window   frameWindow = xWindowOf( aFrame );
    Window   containerWindow = xWindowOf( aContainer );

    if( !display || !frameWindow || !containerWindow )
        return false;

    return parentOf( display, frameWindow ) == containerWindow;
}


bool EMBED::Fit( wxTopLevelWindow* aFrame, wxWindow* aContainer, bool aAnnouncePosition,
                 const wxRect* aArea )
{
    Display* display = xDisplay();
    Window   frameWindow = xWindowOf( aFrame );
    Window   containerWindow = xWindowOf( aContainer );

    if( !display || !frameWindow || !containerWindow )
        return false;

    GdkDisplay* gdkDisplay = gdk_display_get_default();

    gdk_x11_display_error_trap_push( gdkDisplay );

    Window       root = 0;
    Window       child = 0;
    int          x = 0;
    int          y = 0;
    int          rootX = 0;
    int          rootY = 0;
    unsigned int width = 0;
    unsigned int height = 0;
    unsigned int containerWidth = 0;
    unsigned int containerHeight = 0;
    unsigned int border = 0;
    unsigned int depth = 0;
    bool         corrected = false;

    if( XGetGeometry( display, containerWindow, &root, &x, &y, &containerWidth, &containerHeight,
                      &border, &depth )
        && XGetGeometry( display, frameWindow, &root, &x, &y, &width, &height, &border, &depth )
        && containerWidth > 1 && containerHeight > 1 )
    {
        // All of the container, the part of it the workspace gives this frame, or the
        // rectangle asked for (which may reach past the container).
        int          targetX = 0;
        int          targetY = 0;
        unsigned int targetWidth = containerWidth;
        unsigned int targetHeight = containerHeight;
        const wxRect area = aArea ? *aArea : DocumentArea( aFrame, aContainer );

        if( aArea && area.width > 1 && area.height > 1 )
        {
            targetX = area.x;
            targetY = area.y;
            targetWidth = (unsigned int) area.width;
            targetHeight = (unsigned int) area.height;
        }
        else if( !area.IsEmpty() && area.width > 1 && area.height > 1 )
        {
            targetX = std::max( 0, area.x );
            targetY = std::max( 0, area.y );
            targetWidth = (unsigned int) std::min<int>( area.width, (int) containerWidth - targetX );
            targetHeight = (unsigned int) std::min<int>( area.height, (int) containerHeight - targetY );
        }

        if( x != targetX || y != targetY || width != targetWidth || height != targetHeight )
        {
            XMoveResizeWindow( display, frameWindow, targetX, targetY, targetWidth, targetHeight );
            corrected = true;
        }

        // A window manager hides a window it stops managing (it expects the program to
        // have withdrawn it).  The toolkit still shows the frame, so show it here too.
        XWindowAttributes attributes;
        GtkWidget*        widget = aFrame->GetHandle();

        if( widget && gtk_widget_get_mapped( widget )
            && XGetWindowAttributes( display, frameWindow, &attributes )
            && attributes.map_state == IsUnmapped
            && parentOf( display, frameWindow ) == containerWindow )
        {
            XMapWindow( display, frameWindow );
            corrected = true;
        }

        if( corrected || aAnnouncePosition )
        {
            // A window manager tells its clients where they are on the screen with a
            // synthetic ConfigureNotify; the toolkit places its pop-ups from it.
            XTranslateCoordinates( display, containerWindow, root, 0, 0, &rootX, &rootY, &child );

            XEvent event = {};
            event.xconfigure.type = ConfigureNotify;
            event.xconfigure.display = display;
            event.xconfigure.event = frameWindow;
            event.xconfigure.window = frameWindow;
            event.xconfigure.x = rootX + targetX;
            event.xconfigure.y = rootY + targetY;
            event.xconfigure.width = (int) targetWidth;
            event.xconfigure.height = (int) targetHeight;
            event.xconfigure.border_width = 0;
            event.xconfigure.above = 0;
            event.xconfigure.override_redirect = False;

            XSendEvent( display, frameWindow, False, StructureNotifyMask, &event );
        }
    }

    XFlush( display );
    gdk_x11_display_error_trap_pop_ignored( gdkDisplay );

    return corrected;
}


void EMBED::PlaceOver( wxTopLevelWindow* aWindow, const wxRect& aArea )
{
    if( aWindow )
        aWindow->SetSize( aArea );
}


void EMBED::Raise( wxTopLevelWindow* aFrame )
{
    Display* display = xDisplay();
    Window   frameWindow = xWindowOf( aFrame );

    if( !display || !frameWindow )
        return;

    gdk_x11_display_error_trap_push( gdk_display_get_default() );
    XRaiseWindow( display, frameWindow );
    XFlush( display );
    gdk_x11_display_error_trap_pop_ignored( gdk_display_get_default() );
}


bool EMBED::IsFrontmost( wxTopLevelWindow* aFrame, wxWindow* aContainer )
{
    Display* display = xDisplay();
    Window   frameWindow = xWindowOf( aFrame );
    Window   containerWindow = xWindowOf( aContainer );

    if( !display || !frameWindow || !containerWindow )
        return false;

    Window       root = 0;
    Window       parent = 0;
    Window*      children = nullptr;
    unsigned int childCount = 0;
    bool         frontmost = false;

    gdk_x11_display_error_trap_push( gdk_display_get_default() );

    // Children are listed from the bottom of the stack to the top.
    if( XQueryTree( display, containerWindow, &root, &parent, &children, &childCount ) )
    {
        for( int index = (int) childCount - 1; index >= 0; --index )
        {
            XWindowAttributes attributes;

            if( XGetWindowAttributes( display, children[index], &attributes )
                && attributes.map_state != IsUnmapped )
            {
                frontmost = children[index] == frameWindow;
                break;
            }
        }
    }

    gdk_x11_display_error_trap_pop_ignored( gdk_display_get_default() );

    if( children )
        XFree( children );

    return frontmost;
}


void EMBED::Focus( wxTopLevelWindow* aFrame, bool aChooseControl )
{
    Display* display = xDisplay();
    Window   frameWindow = xWindowOf( aFrame );

    if( !display || !frameWindow )
        return;

    // Fails harmlessly while the frame is not viewable yet.
    gdk_x11_display_error_trap_push( gdk_display_get_default() );
    XSetInputFocus( display, frameWindow, RevertToParent, CurrentTime );
    XFlush( display );
    gdk_x11_display_error_trap_pop_ignored( gdk_display_get_default() );

    // Keys go to the widget that has the focus inside the frame; a frame that has never
    // been clicked may not have one yet.
    GtkWidget* widget = aFrame->GetHandle();

    if( aChooseControl && GTK_IS_WINDOW( widget ) && !gtk_window_get_focus( GTK_WINDOW( widget ) ) )
        gtk_widget_child_focus( widget, GTK_DIR_TAB_FORWARD );
}


bool EMBED::KeyboardIsOnHost( wxTopLevelWindow* aHost, wxWindow* aContainer )
{
    Display* display = xDisplay();
    Window   hostWindow = xWindowOf( aHost );
    Window   containerWindow = xWindowOf( aContainer );

    if( !display || !hostWindow || !containerWindow )
        return false;

    Window focus = 0;
    int    revert = 0;

    gdk_x11_display_error_trap_push( gdk_display_get_default() );
    XGetInputFocus( display, &focus, &revert );
    gdk_x11_display_error_trap_pop_ignored( gdk_display_get_default() );

    // Walk up from the window that has the keyboard: through the container means a hosted
    // frame has it, reaching the workspace window first means the workspace itself has.
    for( int depth = 0; focus > PointerRoot && depth < 32; ++depth )
    {
        if( focus == containerWindow )
            return false;

        if( focus == hostWindow )
            return true;

        focus = parentOf( display, focus );
    }

    return false;
}


bool EMBED::TrackPointer()
{
    GdkDisplay* gdkDisplay = gdk_display_get_default();
    Display*    display = xDisplay();
    GdkSeat*    seat = display ? gdk_display_get_default_seat( gdkDisplay ) : nullptr;
    GdkDevice*  pointer = seat ? gdk_seat_get_pointer( seat ) : nullptr;

    // Nothing to do while a menu, a drop-down or a drag holds the pointer.
    if( !pointer || gdk_display_device_is_grabbed( gdkDisplay, pointer ) )
        return false;

    // Walk from the root of the display down to the window the pointer is in.  The toolkit
    // takes the first of its own windows on that way for the toplevel; a hosted frame is a
    // toplevel further down.
    const Window root = gdk_x11_get_default_root_xwindow();
    Window       window = root;
    bool         insideOwnWindow = false;
    GdkWindow*   hosted = nullptr;
    XEvent       enter = {};

    gdk_x11_display_error_trap_push( gdkDisplay );

    for( int depth = 0; depth < 32; ++depth )
    {
        Window       queryRoot = 0;
        Window       child = 0;
        int          rootX = 0;
        int          rootY = 0;
        int          x = 0;
        int          y = 0;
        unsigned int state = 0;

        if( !XQueryPointer( display, window, &queryRoot, &child, &rootX, &rootY, &x, &y, &state ) )
            break;

        // A button that is held down means a click or a drag is still going on.
        if( state & ( Button1Mask | Button2Mask | Button3Mask ) )
        {
            hosted = nullptr;
            break;
        }

        GdkWindow* known = window != root ? gdk_x11_window_lookup_for_display( gdkDisplay, window )
                                          : nullptr;

        if( known && gdk_window_get_window_type( known ) != GDK_WINDOW_FOREIGN )
        {
            if( insideOwnWindow && gdk_window_get_window_type( known ) == GDK_WINDOW_TOPLEVEL )
            {
                hosted = known;

                enter.xcrossing.type = EnterNotify;
                enter.xcrossing.display = display;
                enter.xcrossing.window = window;
                enter.xcrossing.root = root;
                enter.xcrossing.subwindow = child;
                enter.xcrossing.time = gdk_x11_display_get_user_time( gdkDisplay );
                enter.xcrossing.x = x;
                enter.xcrossing.y = y;
                enter.xcrossing.x_root = rootX;
                enter.xcrossing.y_root = rootY;
                enter.xcrossing.mode = NotifyNormal;
                enter.xcrossing.detail = NotifyNonlinear;
                enter.xcrossing.same_screen = True;
                enter.xcrossing.focus = True;
                enter.xcrossing.state = state;
            }

            insideOwnWindow = true;
        }

        if( !child )
            break;

        window = child;
    }

    bool corrected = false;

    if( hosted )
    {
        // The window the toolkit last delivered a pointer event to tells where it believes
        // the pointer is.
        GdkWindow* believed = gdk_device_get_last_event_window( pointer );

        if( !believed || gdk_window_get_toplevel( believed ) != hosted )
        {
            // With no event mask the event goes to the program that created the window,
            // which is this one.
            XSendEvent( display, enter.xcrossing.window, False, NoEventMask, &enter );
            XFlush( display );
            corrected = true;
        }
    }

    gdk_x11_display_error_trap_pop_ignored( gdkDisplay );

    return corrected;
}


void EMBED::InstallClickToFocus()
{
    // One filter per process, whichever of the program's shared libraries asks first.
    if( wxGetEnv( wxS( "KISTUDIO_CLICK_FOCUS_INSTALLED" ), nullptr ) )
        return;

    wxSetEnv( wxS( "KISTUDIO_CLICK_FOCUS_INSTALLED" ), wxS( "1" ) );
    gdk_window_add_filter( nullptr, clickToFocusFilter, nullptr );

    // The other thing a window manager does for a frame: keeping its dialogs in front.
    g_type_class_unref( g_type_class_ref( GTK_TYPE_WINDOW ) );

    const guint signal = g_signal_lookup( "show", GTK_TYPE_WIDGET );

    if( signal != 0 )
        g_signal_add_emission_hook( signal, 0, dialogOwnerHook, nullptr, nullptr );
}


void EMBED::WatchDialogs( std::function<wxWindow*( wxTopLevelWindow* )> aContainerFor,
                          std::function<void( wxTopLevelWindow* )>      aShown )
{
    const bool installed = s_containerFor || s_dialogShown;

    s_containerFor = std::move( aContainerFor );
    s_dialogShown = std::move( aShown );

    if( installed || !xDisplay() )
        return;

    g_type_class_unref( g_type_class_ref( GTK_TYPE_WINDOW ) );

    if( const guint realized = g_signal_lookup( "realize", GTK_TYPE_WIDGET ) )
        g_signal_add_emission_hook( realized, 0, dialogRealizeHook, nullptr, nullptr );

    if( const guint shown = g_signal_lookup( "show", GTK_TYPE_WIDGET ) )
        g_signal_add_emission_hook( shown, 0, dialogShownHook, nullptr, nullptr );
}


void EMBED::Release( wxTopLevelWindow* aWindow )
{
    Display*   display = xDisplay();
    GtkWidget* widget = aWindow ? aWindow->GetHandle() : nullptr;

    if( !display || !widget || !gtk_widget_get_realized( widget ) )
        return;

    GdkWindow* window = gtk_widget_get_window( widget );

    if( !window )
        return;

    const Window xwindow = GDK_WINDOW_XID( window );
    Window       root = 0;
    Window       parent = parentOf( display, xwindow, &root );

    if( !root || !parent || parent == root )
        return;

    gdk_x11_display_error_trap_push( gdk_display_get_default() );
    XReparentWindow( display, xwindow, root, 0, 0 );
    XFlush( display );
    gdk_x11_display_error_trap_pop_ignored( gdk_display_get_default() );
}


bool EMBED::HasKeyboard( wxWindow* aWindow )
{
    Display*   display = xDisplay();
    GtkWidget* widget = aWindow ? aWindow->GetHandle() : nullptr;

    if( !display || !widget || !gtk_widget_get_realized( widget ) )
        return false;

    GdkWindow* window = gtk_widget_get_window( widget );

    if( !window || !gdk_window_has_native( window ) )
        return false;

    const Window target = GDK_WINDOW_XID( window );
    Window       focus = 0;
    int          revert = 0;

    gdk_x11_display_error_trap_push( gdk_display_get_default() );
    XGetInputFocus( display, &focus, &revert );
    gdk_x11_display_error_trap_pop_ignored( gdk_display_get_default() );

    for( int depth = 0; focus > PointerRoot && depth < 32; ++depth )
    {
        if( focus == target )
            return true;

        focus = parentOf( display, focus );
    }

    return false;
}


void EMBED::WatchAround( wxTopLevelWindow* aFrame, wxTopLevelWindow* aDialog, AROUND aEvents )
{
    static bool installed = false;

    StopWatchingAround();

    if( !xDisplay() || !aFrame || !aDialog || !aFrame->GetHandle() || !aDialog->GetHandle() )
        return;

    if( !installed )
    {
        installed = true;
        gdk_window_add_filter( nullptr, aroundFilter, nullptr );
        installCloseRequestHook();
    }

    // The windows may go before the watch is stopped.
    s_watchedFrame = aFrame->GetHandle();
    s_watchedDialog = aDialog->GetHandle();
    g_object_add_weak_pointer( G_OBJECT( s_watchedFrame ), (gpointer*) &s_watchedFrame );
    g_object_add_weak_pointer( G_OBJECT( s_watchedDialog ), (gpointer*) &s_watchedDialog );
    s_around = std::move( aEvents );

    KeepWatchingAround();
}


void EMBED::KeepWatchingAround()
{
    if( !xDisplay() || !s_watchedFrame || !s_watchedDialog )
        return;

    // Not during a yield: wxWidgets sorts the events itself then, and puts the usual
    // handling back when it is done.
    wxEventLoopBase* loop = wxEventLoopBase::GetActive();

    if( loop && loop->IsYielding() )
        return;

    watchCloseRequests();
}


void EMBED::StopWatchingAround()
{
    if( s_watchedFrame )
        g_object_remove_weak_pointer( G_OBJECT( s_watchedFrame ), (gpointer*) &s_watchedFrame );

    if( s_watchedDialog )
        g_object_remove_weak_pointer( G_OBJECT( s_watchedDialog ), (gpointer*) &s_watchedDialog );

    s_watchedFrame = nullptr;
    s_watchedDialog = nullptr;
    s_around = AROUND();
}

bool EMBED::IsWatching( wxTopLevelWindow* aDialog )
{
    GtkWidget* widget = aDialog ? aDialog->GetHandle() : nullptr;
    return widget && widget == s_watchedDialog;
}


wxTopLevelWindow* EMBED::UnreachableDialogIn( wxWindow* aContainer )
{
    // GTK gives input to a dialog placed in a window by itself.
    return nullptr;
}


void EMBED::NoteCloseButtons()
{
    installCloseRequestHook();
}


bool EMBED::CloseButtonPressed( wxTopLevelWindow* aWindow )
{
    GtkWidget* widget = aWindow ? aWindow->GetHandle() : nullptr;

    // The toolkit closes the window from inside its handling of the request.
    return widget && widget == s_closeButtonWindow
           && g_get_monotonic_time() - s_closeButtonTime < G_USEC_PER_SEC;
}


bool EMBED::HasInput( wxTopLevelWindow* aWindow )
{
    GtkWidget* widget = aWindow ? aWindow->GetHandle() : nullptr;
    GtkWidget* grab = gtk_grab_get_current();

    if( !widget || !gtk_widget_is_sensitive( widget ) )
        return false;

    return !grab || gtk_widget_get_toplevel( grab ) == widget;
}


void EMBED::RequestClose( wxTopLevelWindow* aFrame )
{
    GtkWidget* widget = aFrame ? aFrame->GetHandle() : nullptr;

    if( !xDisplay() || !widget || !GTK_IS_WINDOW( widget ) )
        return;

    gtk_window_close( outermostOf( GTK_WINDOW( widget ) ) );
}


bool EMBED::ReplayClick( const wxPoint& aScreenPosition, int aButton, int aTolerance )
{
    GdkDisplay* display = gdk_display_get_default();
    GdkSeat*    seat = xDisplay() ? gdk_display_get_default_seat( display ) : nullptr;
    GdkDevice*  pointer = seat ? gdk_seat_get_pointer( seat ) : nullptr;

    // Not while a menu, a drop-down or a drag holds the pointer.
    if( !pointer || aButton < 1 || aButton > 3 || gdk_display_device_is_grabbed( display, pointer ) )
        return false;

    int rootX = 0;
    int rootY = 0;

    gdk_device_get_position( pointer, nullptr, &rootX, &rootY );

    if( std::abs( rootX - aScreenPosition.x ) > aTolerance
        || std::abs( rootY - aScreenPosition.y ) > aTolerance )
    {
        return false;
    }

    int        x = 0;
    int        y = 0;
    GdkWindow* window = gdk_device_get_window_at_position( pointer, &x, &y );

    if( !window )
        return false;

    const GdkEventType steps[] = { GDK_BUTTON_PRESS, GDK_BUTTON_RELEASE };

    for( GdkEventType step : steps )
    {
        GdkEvent* event = gdk_event_new( step );

        event->button.window = GDK_WINDOW( g_object_ref( window ) );
        event->button.send_event = TRUE;
        event->button.time = gdk_x11_display_get_user_time( display );
        event->button.x = x;
        event->button.y = y;
        event->button.x_root = rootX;
        event->button.y_root = rootY;
        event->button.axes = nullptr;
        event->button.button = (guint) aButton;
        event->button.state = step == GDK_BUTTON_RELEASE ? ( GDK_BUTTON1_MASK << ( aButton - 1 ) ) : 0;
        gdk_event_set_device( event, pointer );

        gtk_main_do_event( event );
        gdk_event_free( event );
    }

    return true;
}


void EMBED::ApplyWidgetStyle( const PALETTE& aPalette )
{
    // Once per process, whichever of the program's shared libraries asks first.
    if( wxGetEnv( wxS( "KISTUDIO_WIDGET_STYLE_APPLIED" ), nullptr ) )
        return;

    wxSetEnv( wxS( "KISTUDIO_WIDGET_STYLE_APPLIED" ), wxS( "1" ) );

    GdkScreen* screen = gdk_screen_get_default();

    if( !screen )
        return;

    // The toolkit's stock widgets in the palette of the shell, with rounded controls.
    wxString css = wxString::FromUTF8( R"CSS(
window, dialog, .background { background-color: SURFACE; color: TEXT; }
.view, treeview.view, textview text, iconview, list, entry, spinbutton {
    background-color: BASE; color: TEXT; }
.view:selected, treeview.view:selected, row:selected, text selection, entry selection {
    background-color: ACCENTSOFT; color: TEXT; }
treeview.view header button { background-image: none; background-color: SURFACE; color: MUTED;
    border-color: BORDER; border-radius: 0; box-shadow: none; }
entry, spinbutton { background-image: none; border: 1px solid BORDER; border-radius: 6px;
    box-shadow: none; }
entry:focus, spinbutton:focus { border-color: ACCENT; }
entry.kistudio-compact { min-height: 0; padding-top: 1px; padding-bottom: 1px;
    border-radius: 10px; }
button { background-image: none; background-color: WINDOW; color: TEXT; border: 1px solid BORDER;
    border-radius: 6px; box-shadow: none; text-shadow: none; -gtk-icon-shadow: none; }
button:hover { background-color: HOVER; }
button:checked, button:active { background-color: ACCENTSOFT; border-color: ACCENT; }
button:disabled, label:disabled { color: FAINT; }
notebook > header { background-color: SURFACE; border-color: BORDER; }
notebook > header tab { color: MUTED; border-radius: 8px 8px 0 0; margin: 0 1px; padding: 4px 10px; }
notebook > header tab:hover { background-color: HOVER; }
notebook > header tab:checked { background-color: WINDOW; color: TEXT;
    box-shadow: inset 0 -2px ACCENT; }
notebook > stack { background-color: SURFACE; }
scrollbar { background-color: SURFACE; border: none; }
scrollbar slider { background-color: HOVER; border-radius: 8px; min-width: 7px; min-height: 7px;
    border: 2px solid SURFACE; }
scrollbar slider:hover { background-color: FAINT; }
menu, .menu, .context-menu { background-color: WINDOW; color: TEXT; border: 1px solid BORDER;
    padding: 4px; }
menuitem { border-radius: 6px; padding: 4px 8px; }
menuitem:hover { background-color: HOVER; color: TEXT; }
menuitem:disabled { color: FAINT; }
menubar { background-color: SURFACE; color: TEXT; }
tooltip, tooltip.background { background-color: BASE; color: TEXT; border: 1px solid BORDER;
    border-radius: 6px; }
tooltip label { color: TEXT; }
check, radio { background-image: none; background-color: BASE; border: 1px solid BORDER;
    box-shadow: none; -gtk-icon-shadow: none; }
check { border-radius: 4px; }
check:checked, radio:checked { background-color: ACCENT; border-color: ACCENT; color: BASE; }
separator { background-color: BORDER; }
toolbar, .toolbar, statusbar, paned { background-color: SURFACE; color: TEXT; }
progressbar trough { background-color: BASE; border-color: BORDER; border-radius: 6px; }
progressbar progress { background-image: none; background-color: ACCENT; border-radius: 6px; }
scale trough { background-color: BASE; border-color: BORDER; border-radius: 6px; }
scale highlight { background-color: ACCENT; border-radius: 6px; }
infobar, infobar.info > revealer > box { background-color: ACCENTSOFT; color: TEXT; }
)CSS" );

    // Where the desktop blends windows, pop-ups become panes of glass: what is under a menu
    // or a tooltip shows through faintly, and their corners are really round.
    if( installGlassPopups() )
    {
        css += wxString::FromUTF8( R"CSS(
.kistudio-glass.background { background-color: transparent; }
.kistudio-glass menu, .kistudio-glass .menu, .kistudio-glass .context-menu {
    background-color: alpha(WINDOW, 0.90); border: 1px solid alpha(TEXT, 0.16);
    border-radius: 10px; }
.kistudio-glass menuitem:hover { background-color: alpha(ACCENT, 0.32); }
tooltip.kistudio-glass, tooltip.kistudio-glass.background {
    background-color: alpha(BASE, 0.88); border: 1px solid alpha(TEXT, 0.18);
    border-radius: 8px; }
)CSS" );
    }

    css.Replace( wxS( "ACCENTSOFT" ), cssColour( aPalette.accentSoft ) );
    css.Replace( wxS( "ACCENT" ), cssColour( aPalette.accent ) );
    css.Replace( wxS( "SURFACE" ), cssColour( aPalette.surface ) );
    css.Replace( wxS( "WINDOW" ), cssColour( aPalette.window ) );
    css.Replace( wxS( "BASE" ), cssColour( aPalette.base ) );
    css.Replace( wxS( "HOVER" ), cssColour( aPalette.hover ) );
    css.Replace( wxS( "BORDER" ), cssColour( aPalette.border ) );
    css.Replace( wxS( "MUTED" ), cssColour( aPalette.textMuted ) );
    css.Replace( wxS( "FAINT" ), cssColour( aPalette.textFaint ) );
    css.Replace( wxS( "TEXT" ), cssColour( aPalette.text ) );

    // The toolkit's stock theme in its matching variant, for everything the rules above
    // do not reach (symbolic icons, file dialogs).  A theme forced with GTK_THEME wins.
    if( GtkSettings* settings = gtk_settings_get_default() )
    {
        g_object_set( settings, "gtk-application-prefer-dark-theme",
                      aPalette.dark ? TRUE : FALSE, nullptr );
    }

    GtkCssProvider* provider = gtk_css_provider_new();

    if( gtk_css_provider_load_from_data( provider, css.utf8_str(), -1, nullptr ) )
    {
        gtk_style_context_add_provider_for_screen( screen, GTK_STYLE_PROVIDER( provider ),
                                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION );

        // wxWidgets caches the toolkit's colours and refreshes them when the theme name is
        // announced as changed; announce it so that its own drawing picks the new ones up.
        if( GtkSettings* settings = gtk_settings_get_default() )
            g_object_notify( G_OBJECT( settings ), "gtk-theme-name" );
    }

    g_object_unref( provider );
}


void EMBED::ClaimTaskbarIdentity( wxTopLevelWindow* aWindow )
{
    // The desktop goes by the program's menu entry (kistudio.desktop) here.
}
