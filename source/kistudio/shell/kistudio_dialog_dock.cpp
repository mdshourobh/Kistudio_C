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


#include "shell/kistudio_dialog_dock.h"

#include "shell/kistudio_embed.h"
#include "shell/kistudio_theme.h"

#include <algorithm>
#include <typeinfo>
#include <vector>

#include <eda_base_frame.h>

#include <wx/aui/framemanager.h>
#include <wx/dialog.h>
#include <wx/datetime.h>
#include <wx/evtloop.h>
#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/longlong.h>
#include <wx/panel.h>
#include <wx/scrolbar.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/timer.h>
#include <wx/toplevel.h>
#include <wx/utils.h>
#include <wx/weakref.h>

using namespace KISTUDIO;

namespace
{
// How often a docked dialog is looked at: whether it has been closed, and whether it
// still fills the dock (KiCad restores a dialog's last position and size after showing it).
const int CHECK_MS = 50;

// The guard (DIALOG_DOCK::onGuard): how often it looks, and for how many looks in a row a
// dialog has to be unreachable before it acts.
const int GUARD_MS = 300;
const int GUARD_PATIENCE_TICKS = 4;

// How long after the toolkit has shown a dialog the dialog may take to say so itself.
const int SHOW_GRACE_MS = 500;

// What has to be left of the drawing next to a docked dialog, and of the column above
// and below it, in DIPs.  A dialog that does not leave this opens as a pop-up window.
const int MIN_CANVAS_WIDTH = 320;
const int MIN_COLUMN_REST = 150;

// A dialog higher than the room in the column is docked all the same and scrolled in the
// dock, as long as the dock can be this high, in DIPs.
const int MIN_SCROLLED_HEIGHT = 260;

// What one turn of the mouse wheel scrolls a docked dialog by, in DIPs.
const int WHEEL_STEP = 48;

// A click elsewhere in the editor finishes the dialog and is then made again where it
// was: this long after the dock has gone, and only if the pointer has stayed this near.
const int REPLAY_DELAY_MS = 160;
const int REPLAY_TOLERANCE = 8;

// A dialog that has not closed this long after it was asked to stays open (it has
// refused a value, or asked a question); what was waiting for it is forgotten.
const int FINISH_PATIENCE_MS = 1500;

// The dock while it is empty and hidden, in DIPs.
const wxSize IDLE_SIZE( 200, 120 );


/// A properties dialog.  It is told by its class, so that the rule is the same in every
/// language; a few of KiCad's are only called so ("Copper Zone Properties" is a
/// DIALOG_COPPER_ZONE), and those are told by their title.
bool isPropertyDialog( wxDialog* aDialog )
{
    const wxString type = wxString::FromUTF8( typeid( *aDialog ).name() ).Upper();

    return type.Contains( wxS( "PROPERTIES" ) ) || type.Contains( wxS( "PROPS" ) )
           || aDialog->GetTitle().Contains( wxS( "Properties" ) )
           || aDialog->GetTitle().Contains( _( "Properties" ) );
}


/// The smallest size a dialog can be given without cutting its controls.
wxSize smallestSizeOf( wxTopLevelWindow* aDialog )
{
    // What its layout needs now.  The size the dialog remembers as its best one can be
    // from before it hid the parts that do not apply to the item (a track's dialog
    // also has the settings of vias and teardrops).
    if( wxSizer* sizer = aDialog->GetSizer() )
        return aDialog->ClientToWindowSize( sizer->GetMinSize() );

    const wxSize best = aDialog->GetBestSize();
    const wxSize minimum = aDialog->GetMinSize();

    return wxSize( std::max( best.x, minimum.x ), std::max( best.y, minimum.y ) );
}


/// A line about a decision of the dock, in kistudio-dialog-dock.log in the temporary
/// folder: why a dialog was not docked, or stopped being.  The file starts over when it
/// has grown large.
void noteDock( const wxString& aWhat )
{
    wxFileName log( wxFileName::GetTempDir(), wxS( "kistudio-dialog-dock.log" ) );
    wxULongLong size = log.GetSize();
    wxFFile     file( log.GetFullPath(), size != wxInvalidSize && size > 512 * 1024 ? wxS( "w" ) : wxS( "a" ) );

    if( file.IsOpened() )
        file.Write( wxDateTime::Now().FormatISOCombined( ' ' ) + wxS( "  " ) + aWhat + wxS( "\n" ) );
}


wxString dockSizeKey( const wxAuiPaneInfo& aPane )
{
    return wxString::Format( wxS( "dock_size(%d,%d,%d)=" ), aPane.dock_direction,
                             aPane.dock_layer, aPane.dock_row );
}


/// The width of the column of panels a pane is in (the height, for a row), or -1 when
/// that column does not exist at the moment.
int dockSizeOf( wxAuiManager& aManager, const wxAuiPaneInfo& aPane )
{
    const wxString layout = aManager.SavePerspective();
    const wxString key = dockSizeKey( aPane );
    const int      at = layout.Find( key );
    long           size = -1;

    if( at == wxNOT_FOUND )
        return -1;

    wxString digits;

    for( size_t index = at + key.length(); index < layout.length() && wxIsdigit( layout[index] );
         ++index )
    {
        digits += layout[index];
    }

    return digits.ToLong( &size ) ? (int) size : -1;
}


/// Give a column of panels a width.  A column grows with the panels in it but does not
/// shrink again by itself; its width is part of the arrangement the manager saves.
bool setDockSize( wxAuiManager& aManager, const wxAuiPaneInfo& aPane, int aSize )
{
    wxString       layout = aManager.SavePerspective();
    const wxString key = dockSizeKey( aPane );
    const int      at = layout.Find( key );

    if( at == wxNOT_FOUND )
        return false;

    const size_t valueAt = at + key.length();
    size_t       valueEnd = valueAt;

    while( valueEnd < layout.length() && wxIsdigit( layout[valueEnd] ) )
        ++valueEnd;

    layout = layout.Left( valueAt ) + wxString::Format( wxS( "%d" ), aSize ) + layout.Mid( valueEnd );

    return aManager.LoadPerspective( layout, true );
}


class DIALOG_DOCK;

/// The docks of this copy of the shell (one per editor frame of this shared library).
std::vector<DIALOG_DOCK*> s_docks;


/**
 * The panel a dialog is docked in.  It is a pane of the editor's AUI layout that is
 * hidden while there is no dialog; the dialog's own window is placed inside it.
 */
class DIALOG_DOCK : public wxPanel
{
public:
    explicit DIALOG_DOCK( EDA_BASE_FRAME* aFrame ) :
            wxPanel( aFrame, wxID_ANY, wxDefaultPosition, aFrame->FromDIP( IDLE_SIZE ) ),
            m_frame( aFrame ),
            m_presented( false ),
            m_undecided( false ),
            m_sizing( false ),
            m_used( false ),
            m_finishing( false ),
            m_closeAfter( false ),
            m_replayButton( 0 ),
            m_refused( 0 ),
            m_unreachableTicks( 0 ),
            m_rewatched( false ),
            m_columnWidth( -1 ),
            m_scrollBar( nullptr ),
            m_scrollOffset( 0 ),
            m_scrollRange( 0 ),
            m_scrollThumb( 0 )
    {
        Hide();
        SetName( wxS( "KiStudioDialogDock" ) );
        SetBackgroundColour( Theme().surface );

        // For a dialog higher than the dock.
        m_scrollBar = new wxScrollBar( this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                       wxSB_VERTICAL );
        m_scrollBar->Hide();

        m_scrollBar->Bind( wxEVT_SCROLL_TOP, &DIALOG_DOCK::onScroll, this );
        m_scrollBar->Bind( wxEVT_SCROLL_BOTTOM, &DIALOG_DOCK::onScroll, this );
        m_scrollBar->Bind( wxEVT_SCROLL_LINEUP, &DIALOG_DOCK::onScroll, this );
        m_scrollBar->Bind( wxEVT_SCROLL_LINEDOWN, &DIALOG_DOCK::onScroll, this );
        m_scrollBar->Bind( wxEVT_SCROLL_PAGEUP, &DIALOG_DOCK::onScroll, this );
        m_scrollBar->Bind( wxEVT_SCROLL_PAGEDOWN, &DIALOG_DOCK::onScroll, this );
        m_scrollBar->Bind( wxEVT_SCROLL_THUMBTRACK, &DIALOG_DOCK::onScroll, this );
        m_scrollBar->Bind( wxEVT_SCROLL_THUMBRELEASE, &DIALOG_DOCK::onScroll, this );
        m_scrollBar->Bind( wxEVT_SCROLL_CHANGED, &DIALOG_DOCK::onScroll, this );

        // A turn of the wheel that nothing in the dialog takes comes up to the dock.
        Bind( wxEVT_MOUSEWHEEL, &DIALOG_DOCK::onWheel, this );

        m_timer.SetOwner( this );
        Bind( wxEVT_TIMER, &DIALOG_DOCK::onTimer, this, m_timer.GetId() );
        Bind( wxEVT_SIZE, &DIALOG_DOCK::onSize, this );

        m_afterTimer.SetOwner( this );
        Bind( wxEVT_TIMER, &DIALOG_DOCK::onAfterTimer, this, m_afterTimer.GetId() );

        // Looks after the dialog whatever the dock believes about it (onGuard).
        m_guardTimer.SetOwner( this );
        Bind( wxEVT_TIMER, &DIALOG_DOCK::onGuard, this, m_guardTimer.GetId() );
        m_guardTimer.Start( GUARD_MS );

        s_docks.push_back( this );
    }

    ~DIALOG_DOCK() override
    {
        m_timer.Stop();
        m_afterTimer.Stop();
        m_guardTimer.Stop();

        if( m_presented )
            EMBED::StopWatchingAround();

        s_docks.erase( std::remove( s_docks.begin(), s_docks.end(), this ), s_docks.end() );

        // The dock's window is about to go, and everything inside it with it.
        if( m_dialog )
        {
            if( m_presented )
                unbindDialog();

            EMBED::Release( m_dialog );
        }
    }

    /// Asked when a window is created on the display: is it a dialog for this dock?
    bool Accept( wxTopLevelWindow* aWindow )
    {
        wxDialog* dialog = dynamic_cast<wxDialog*>( aWindow );

        if( !dialog || wxGetTopLevelParent( dialog->GetParent() ) != m_frame
            || !isPropertyDialog( dialog ) )
        {
            return false;
        }

        // One dialog at a time; a second one (opened from the first) is a pop-up.
        if( m_dialog && m_dialog != dialog && m_dialog->IsShown() )
            return false;

        if( !m_frame->IsShown() || m_frame->IsIconized() )
            return false;

        // A dialog is asked about before it has set itself up, and some are taller then
        // than they will be: a track's dialog still has the settings of vias in it.  The
        // width is known; a height that does not fit is looked at again once the dialog
        // is ready, and the dialog is not shown in the dock before then.
        const wxSize need = smallestSizeOf( dialog );

        if( !hasWidthFor( need.x ) )
        {
            noteDock( wxS( "not docked, no width: " ) + describe( dialog, need ) );
            return false;
        }

        m_undecided = !hasHeightFor( need.y );

        if( m_undecided )
            noteDock( wxS( "height to be decided: " ) + describe( dialog, need ) );

        // A dialog that was closed but not deleted goes back to being an ordinary window.
        if( m_dialog && m_dialog != dialog )
            EMBED::Release( m_dialog );

        m_dialog = dialog;

        // From here on the dialog is looked after: shown in the dock when it is shown,
        // whatever way it is shown.
        m_timer.Start( CHECK_MS );
        return true;
    }

    bool Holds( wxTopLevelWindow* aWindow ) const { return aWindow && m_dialog == aWindow; }

    /// The toolkit has shown the dialog that was placed in the dock.
    void Shown()
    {
        if( !m_undecided )
        {
            // At once: the dialog is given the keyboard as early as a window manager
            // gives it to a pop-up, before the dialog sets up what is in it.
            Present();
            return;
        }

        // Once the dialog has set itself up, which it does right after being shown.
        CallAfter(
                [this]()
                {
                    decide();
                } );
    }

    /// For a dialog whose height did not fit when it was created: dock it if it fits
    /// now, and make it the pop-up window it would have been if it does not.
    void decide()
    {
        if( !m_undecided || m_presented || !m_dialog )
            return;

        m_undecided = false;

        const wxSize need = smallestSizeOf( m_dialog );

        if( hasWidthFor( need.x ) && hasHeightFor( need.y ) )
        {
            Present();
            return;
        }

        noteDock( wxS( "made a window of its own, no room once ready: " ) + describe( m_dialog, need ) );
        popOut();
    }

    /// Make the dialog the pop-up window it would have been without the dock: in the
    /// middle of the editor, at least as large as it needs to be.  It is no longer looked
    /// after; the editor waits for it as KiCad does.
    void popOut()
    {
        wxDialog* dialog = m_dialog;

        if( !dialog )
            return;

        const wxSize need = smallestSizeOf( dialog );
        wxRect       place( dialog->GetBestSize() );
        const wxRect frame = m_frame->GetScreenRect();

        place.width = std::max( place.width, need.x );
        place.height = std::max( place.height, need.y );
        place.x = frame.x + std::max( 0, ( frame.width - place.width ) / 2 );
        place.y = frame.y + std::max( 0, ( frame.height - place.height ) / 2 );

        if( m_presented )
            unbindDialog();

        // Nothing is asked of the dialog any more.
        m_finishing = false;
        m_closeAfter = false;
        m_replayButton = 0;
        m_refused = 0;

        m_dialog = nullptr;
        dismiss();
        m_timer.Stop();

        EMBED::Detach( dialog, place );
        dialog->Raise();
    }

    /// True while the dock is on the screen with the room the dialog needs.  A dialog that
    /// is out of sight, or whose buttons are, would hold the editor with no way to answer.
    bool dialogInSight()
    {
        if( !m_dialog || !IsShownOnScreen() )
            return false;

        const wxSize need = smallestSizeOf( m_dialog );
        const wxSize have = GetSize();
        const int    slack = FromDIP( 6 );

        // Scrolled, a dialog needs only part of its height in sight.
        return have.x + slack >= need.x + scrollBarWidthFor( need )
               && have.y + slack >= std::min( need.y, FromDIP( MIN_SCROLLED_HEIGHT ) );
    }

    /// Make room for the dialog and show it in the dock.  Called when the toolkit shows
    /// the dialog, which can be a moment before the dialog itself says that it is shown.
    void Present()
    {
        wxAuiManager* manager = wxAuiManager::GetManager( m_frame );

        if( m_presented || !manager || !m_dialog )
            return;

        wxAuiPaneInfo& pane = manager->GetPane( this );

        if( !pane.IsOk() )
            return;

        // The column is as wide as its widest panel needs; remember what it was.
        m_columnWidth = dockSizeOf( *manager, pane );

        const wxSize need = smallestSizeOf( m_dialog );

        // All the height the dialog needs when the column has it; otherwise what the
        // column can give, and the dialog is scrolled in the dock.
        const wxSize size( need.x + scrollBarWidthFor( need ), dockHeightFor( need.y ) );

        placeUnderTopPanel( *manager, pane );
        pane.Caption( m_dialog->GetTitle() ).MinSize( size ).BestSize( size ).Show();
        manager->Update();

        m_presented = true;
        m_origin = GetScreenPosition();
        m_scrollOffset = 0;

        // The dialog takes the size of the dock before it sets up what is in it, and
        // keeps it: KiCad restores a dialog's last position and size right after showing
        // it.  Left alone, the dialog would be laid out for that size and again for the
        // dock's once its controls are in use (a table that is resized then closes the
        // cell that is being edited).  KiCad also keeps a dialog inside the work area of
        // the monitor it is on, by coordinates that are the dock's and not the screen's
        // when the dock is on a second monitor: a dialog that is moved is put back at once.
        m_dialog->Bind( wxEVT_SIZE, &DIALOG_DOCK::onDialogSize, this );
        m_dialog->Bind( wxEVT_MOVE, &DIALOG_DOCK::onDialogMove, this );
        m_dialog->SetClientSize( dialogArea().GetSize() );

        // The dock's own window gets its new place when the toolkit next lays out; the
        // dialog is fitted to it now.
        EMBED::ApplyGeometry( this );
        fitDialog( true );
        EMBED::Focus( m_dialog, false );

        // And put back as soon as KiCad has moved it to where it last was on the screen.
        CallAfter(
                [this]()
                {
                    if( m_presented && m_dialog )
                        fitDialog( true );
                } );

        // The editor waits for the dialog and takes no input meanwhile.  So that the user
        // is not held up by it, a click elsewhere in the editor and the window's close
        // button finish the dialog first.
        m_used = false;
        m_finishing = false;
        m_closeAfter = false;
        m_replayButton = 0;
        m_refused = 0;
        m_afterTimer.Stop();

        m_unreachableTicks = 0;
        m_rewatched = false;
        watch();

        m_presentedAt = wxGetLocalTimeMillis();
        m_timer.Start( CHECK_MS );
    }

private:
    /// Watch the editor around the dialog while it is shown in the dock.
    void watch()
    {
        EMBED::AROUND around;

        around.pressedOutside = [this]( const wxPoint& aPosition, int aButton )
                                {
                                    onPressedOutside( aPosition, aButton );
                                };
        around.usedDialog = [this]()
                            {
                                m_used = true;
                            };
        around.closeRequested = [this]()
                                {
                                    requestFinish( true );
                                };
        around.escapePressed = [this]()
                               {
                                   // Escape is Cancel, also for a dialog that was worked in.
                                   m_used = false;
                                   m_replayButton = 0;
                                   requestFinish( false );
                               };

        EMBED::WatchAround( m_frame, m_dialog, around );
    }

    /// The rectangle of the drawing, the centre of the editor's layout, and the width of
    /// the column the dock is in (0 while the column does not exist).  False when the
    /// dock has no place in the layout.
    bool layoutRoom( wxRect& aCentre, int& aColumnWidth )
    {
        wxAuiManager* manager = wxAuiManager::GetManager( m_frame );

        if( !manager )
            return false;

        wxAuiPaneInfo& pane = manager->GetPane( this );

        if( !pane.IsOk() || !pane.IsDocked() )
            return false;

        wxAuiPaneInfoArray& panes = manager->GetAllPanes();

        for( size_t index = 0; index < panes.GetCount(); ++index )
        {
            const wxAuiPaneInfo& other = panes.Item( index );

            if( other.IsShown() && other.dock_direction == wxAUI_DOCK_CENTER )
                aCentre = other.rect;
        }

        aColumnWidth = std::max( 0, dockSizeOf( *manager, pane ) );
        return true;
    }

    /// Can the column be made wide enough for the dialog?  It grows at the expense of
    /// the drawing.
    bool hasWidthFor( int aWidth )
    {
        wxRect centre;
        int    column = 0;

        if( !layoutRoom( centre, column ) )
            return false;

        const int growth = std::max( 0, aWidth - column );

        return centre.width - growth >= m_frame->FromDIP( MIN_CANVAS_WIDTH );
    }

    /// Is the column high enough for the dialog, or for as much of it as is shown at a
    /// time when it is scrolled, and what is left of the other panels?
    bool hasHeightFor( int aHeight )
    {
        wxRect    centre;
        int       column = 0;
        const int least = std::min( aHeight, m_frame->FromDIP( MIN_SCROLLED_HEIGHT ) );

        return layoutRoom( centre, column )
               && centre.height >= least + m_frame->FromDIP( MIN_COLUMN_REST );
    }

    /// How high the dock is made for a dialog of this height: all of it when the column
    /// has the room, otherwise what the column can give.
    int dockHeightFor( int aHeight )
    {
        wxRect centre;
        int    column = 0;

        if( !layoutRoom( centre, column ) )
            return aHeight;

        const int room = std::max( centre.height - m_frame->FromDIP( MIN_COLUMN_REST ),
                                   m_frame->FromDIP( MIN_SCROLLED_HEIGHT ) );

        return std::min( aHeight, room );
    }

    /// The width the scroll bar takes beside a dialog of this size: none when it is not
    /// scrolled.
    int scrollBarWidthFor( const wxSize& aNeed )
    {
        if( aNeed.y <= dockHeightFor( aNeed.y ) )
            return 0;

        return m_scrollBar ? m_scrollBar->GetBestSize().x : wxSystemSettings::GetMetric( wxSYS_VSCROLL_X, this );
    }

    /// Where the dialog is in the dock: all of the dock, or, higher than the dock, beside
    /// the scroll bar and moved up by what has been scrolled.
    wxRect dialogArea()
    {
        const wxSize have = GetClientSize();

        if( !m_dialog )
            return wxRect( wxPoint(), have );

        const wxSize need = smallestSizeOf( m_dialog );

        if( need.y <= have.y || have.y <= 0 )
            return wxRect( wxPoint(), have );

        const int bar = m_scrollBar ? m_scrollBar->GetBestSize().x : 0;

        return wxRect( 0, -m_scrollOffset, std::max( 1, have.x - bar ), need.y );
    }

    /// The scroll bar for the dialog's height, and the dialog where it belongs.
    void fitDialog( bool aAnnouncePosition )
    {
        if( !m_dialog )
            return;

        const wxSize have = GetClientSize();
        const wxSize need = smallestSizeOf( m_dialog );
        const bool   scrolled = need.y > have.y && have.y > 0;

        if( scrolled && m_scrollBar )
        {
            const int bar = m_scrollBar->GetBestSize().x;

            m_scrollOffset = std::clamp( m_scrollOffset, 0, need.y - have.y );

            if( m_scrollRange != need.y || m_scrollThumb != have.y
                || m_scrollBar->GetThumbPosition() != m_scrollOffset )
            {
                m_scrollRange = need.y;
                m_scrollThumb = have.y;
                m_scrollBar->SetScrollbar( m_scrollOffset, have.y, need.y,
                                           std::max( 1, have.y - FromDIP( 24 ) ) );
            }

            const wxRect place( have.x - bar, 0, bar, have.y );

            if( m_scrollBar->GetRect() != place )
                m_scrollBar->SetSize( place );

            if( !m_scrollBar->IsShown() )
                m_scrollBar->Show();
        }
        else
        {
            m_scrollOffset = 0;
            m_scrollRange = 0;
            m_scrollThumb = 0;

            if( m_scrollBar && m_scrollBar->IsShown() )
                m_scrollBar->Hide();
        }

        const wxRect area = dialogArea();

        // Noted once per size (not for every step of scrolling).
        if( area.GetSize() != m_lastArea.GetSize() || ( area.y == 0 ) != ( m_lastArea.y == 0 ) )
        {
            m_lastArea = area;
            noteDock( wxString::Format( wxS( "docked %s: dialog %dx%d in dock %dx%d%s" ),
                                        m_dialog->GetTitle(), area.width, area.height, have.x,
                                        have.y, scrolled ? wxS( ", scrolled" ) : wxS( "" ) ) );
        }

        EMBED::Fit( m_dialog, this, aAnnouncePosition, &area );
    }

    void onScroll( wxScrollEvent& aEvent )
    {
        aEvent.Skip();

        if( !m_presented || !m_scrollBar )
            return;

        m_scrollOffset = m_scrollBar->GetThumbPosition();
        fitDialog( true );
    }

    void onWheel( wxMouseEvent& aEvent )
    {
        if( !m_presented || !m_scrollBar || !m_scrollBar->IsShown() || aEvent.GetWheelRotation() == 0
            || aEvent.GetWheelAxis() != wxMOUSE_WHEEL_VERTICAL )
        {
            aEvent.Skip();
            return;
        }

        const int delta = std::max( 1, aEvent.GetWheelDelta() );
        const int turns = aEvent.GetWheelRotation() / delta;

        m_scrollOffset -= turns * FromDIP( WHEEL_STEP ) * std::max( 1, aEvent.GetLinesPerAction() ) / 3;
        fitDialog( true );
    }

    /// The dialog and what it needs, for the log.
    wxString describe( wxDialog* aDialog, const wxSize& aNeed )
    {
        wxRect centre;
        int    column = 0;
        bool   placed = layoutRoom( centre, column );

        return wxString::Format( wxS( "%s needs %dx%d; drawing %dx%d at (%d,%d), column %d, "
                                      "dock %dx%d, frame %dx%d at (%d,%d)%s" ),
                                 aDialog ? aDialog->GetTitle() : wxString( wxS( "?" ) ), aNeed.x,
                                 aNeed.y, centre.width, centre.height, centre.x, centre.y, column,
                                 GetSize().x, GetSize().y, m_frame->GetScreenRect().width,
                                 m_frame->GetScreenRect().height, m_frame->GetScreenRect().x,
                                 m_frame->GetScreenRect().y, placed ? wxS( "" ) : wxS( ", no place in the layout" ) );
    }

    void unbindDialog()
    {
        if( !m_dialog )
            return;

        m_dialog->Unbind( wxEVT_SIZE, &DIALOG_DOCK::onDialogSize, this );
        m_dialog->Unbind( wxEVT_MOVE, &DIALOG_DOCK::onDialogMove, this );
    }

    /// The dock's place in its column: under the top panel (the Inspector) and above the
    /// others.  KiCad restores the arrangement the user last had after the dock was
    /// added, so the place is settled each time a dialog comes.
    void placeUnderTopPanel( wxAuiManager& aManager, wxAuiPaneInfo& aPane )
    {
        std::vector<wxAuiPaneInfo*> column;
        wxAuiPaneInfoArray&         panes = aManager.GetAllPanes();

        for( size_t index = 0; index < panes.GetCount(); ++index )
        {
            wxAuiPaneInfo& other = panes.Item( index );

            if( other.window != this && other.IsShown() && other.IsDocked()
                && other.dock_direction == aPane.dock_direction
                && other.dock_layer == aPane.dock_layer && other.dock_row == aPane.dock_row )
            {
                column.push_back( &other );
            }
        }

        std::stable_sort( column.begin(), column.end(),
                          []( const wxAuiPaneInfo* aLeft, const wxAuiPaneInfo* aRight )
                          {
                              return aLeft->dock_pos < aRight->dock_pos;
                          } );

        // The top panel keeps place 0, the dock takes 1, the others follow in their order.
        for( size_t index = 0; index < column.size(); ++index )
            column[index]->Position( index == 0 ? 0 : (int) index + 1 );

        aPane.Position( column.empty() ? 0 : 1 );
    }

    /// The dialog has been closed: take the panel away and give the column its width back.
    void dismiss()
    {
        // A dialog that still exists may be shown again; it stays looked after.
        if( !m_dialog )
            m_timer.Stop();

        if( !m_presented )
            return;

        m_presented = false;
        EMBED::StopWatchingAround();

        // What the user did to finish the dialog is done once the editor is itself again.
        if( m_finishing && ( m_closeAfter || m_replayButton ) )
            m_afterTimer.StartOnce( REPLAY_DELAY_MS );

        m_finishing = false;

        wxAuiManager* manager = wxAuiManager::GetManager( m_frame );

        if( !manager )
            return;

        wxAuiPaneInfo& pane = manager->GetPane( this );

        if( !pane.IsOk() )
            return;

        unbindDialog();

        m_scrollOffset = 0;
        m_scrollRange = 0;
        m_scrollThumb = 0;
        m_lastArea = wxRect();

        if( m_scrollBar && m_scrollBar->IsShown() )
            m_scrollBar->Hide();

        // The keyboard was with the dialog and is now with the dock, which is going too.
        if( EMBED::HasKeyboard( this ) )
            EMBED::Focus( m_frame );

        pane.MinSize( m_frame->FromDIP( IDLE_SIZE ) ).BestSize( m_frame->FromDIP( IDLE_SIZE ) ).Hide();

        if( m_columnWidth <= 0 || !setDockSize( *manager, pane, m_columnWidth ) )
            manager->Update();
    }

    void onTimer( wxTimerEvent& aEvent )
    {
        if( !m_dialog )
        {
            dismiss();
            return;
        }

        if( !m_presented )
        {
            // Placed in the dock and not shown yet, or shown in a way that was not seen:
            // a dialog that is showing must never stay inside the hidden dock.
            if( m_dialog->IsShown() )
            {
                if( m_undecided )
                    decide();
                else
                    Present();
            }

            return;
        }

        // The toolkit shows a dialog a moment before the dialog says that it is shown.
        if( !m_dialog->IsShown() && wxGetLocalTimeMillis() - m_presentedAt > SHOW_GRACE_MS )
        {
            dismiss();
            return;
        }

        // Out of sight, or without room for all of it (the column is too low now, the
        // panel was hidden): as a window of its own it can be answered.
        if( wxGetLocalTimeMillis() - m_presentedAt > SHOW_GRACE_MS && !dialogInSight() )
        {
            noteDock( wxS( "made a window of its own, out of sight: " )
                      + describe( m_dialog, smallestSizeOf( m_dialog ) ) );
            popOut();
            return;
        }

        // Asked to finish and still here: it has something to say first.
        if( m_finishing && wxGetLocalTimeMillis() - m_finishAsked > FINISH_PATIENCE_MS )
        {
            m_finishing = false;
            m_closeAfter = false;
            m_replayButton = 0;
        }

        EMBED::KeepWatchingAround();

        // A dialog places its drop-down lists and tooltips from where it is on the screen.
        const wxPoint origin = GetScreenPosition();
        const bool    moved = origin != m_origin;

        m_origin = origin;
        fitDialog( moved );

        // The desktop gives the keyboard to the outer window (when a pop-up of the dialog
        // has closed, after switching between programs) and that passes it on to the
        // editor.  The editor is waiting for the dialog: the dialog is where keys belong.
        if( EMBED::HasKeyboard( m_frame ) && !EMBED::HasKeyboard( this ) )
            EMBED::Focus( m_dialog, false );

        wxAuiManager* manager = wxAuiManager::GetManager( m_frame );

        if( !manager )
            return;

        // Some dialogs name the item in their title once they have loaded it.
        if( wxAuiPaneInfo& pane = manager->GetPane( this );
            pane.IsOk() && pane.caption != m_dialog->GetTitle() )
        {
            pane.Caption( m_dialog->GetTitle() );
            manager->Update();
        }
    }

    /**
     * The guard.  The editor waits for a docked dialog and is disabled meanwhile; Windows
     * gives no input to a window inside a disabled one, so the dock keeps the windows the
     * dialog is in reachable (EMBED::WatchAround).  Should that ever stop while the dialog
     * is waiting, nothing in the editor could be clicked, the dialog included, and it
     * would wait for ever.  This looks a few times a second at the windows themselves,
     * whatever the dock believes: a dialog that cannot be reached for about a second has
     * its watch set up again, and becomes a window of its own (which Windows then looks
     * after like any dialog) when that does not help.  Each time is noted in
     * kistudio-dialog-guard.log in the temporary folder.
     */
    void onGuard( wxTimerEvent& aEvent )
    {
        wxTopLevelWindow* stuck = EMBED::UnreachableDialogIn( this );

        if( !stuck )
        {
            m_unreachableTicks = 0;
            return;
        }

        if( ++m_unreachableTicks < GUARD_PATIENCE_TICKS )
            return;

        m_unreachableTicks = 0;

        const bool ours = m_dialog && stuck == m_dialog.get();
        const bool watched = EMBED::IsWatching( stuck );

        if( ours && m_presented && !watched && !m_rewatched )
        {
            noteRescue( stuck, wxS( "watch set up again" ), ours, watched );
            m_rewatched = true;
            watch();
            return;
        }

        noteRescue( stuck, wxS( "made a window of its own" ), ours, watched );

        if( ours )
        {
            popOut();
            return;
        }

        // A dialog the dock no longer knows about: it is shown in the middle of the
        // editor, and the panel goes away.
        const wxRect frame = m_frame->GetScreenRect();
        wxRect       place( stuck->GetSize() );

        place.x = frame.x + std::max( 0, ( frame.width - place.width ) / 2 );
        place.y = frame.y + std::max( 0, ( frame.height - place.height ) / 2 );

        EMBED::Detach( stuck, place );
        stuck->Raise();

        if( !m_presented )
        {
            if( wxAuiManager* manager = wxAuiManager::GetManager( m_frame ) )
            {
                wxAuiPaneInfo& pane = manager->GetPane( this );

                if( pane.IsOk() && pane.IsShown() )
                {
                    pane.Hide();
                    manager->Update();
                }
            }
        }
    }

    /// A line about what the guard did and in what state it found the dock.
    void noteRescue( wxTopLevelWindow* aDialog, const wxString& aWhat, bool aOurs, bool aWatched )
    {
        wxFileName log( wxFileName::GetTempDir(), wxS( "kistudio-dialog-guard.log" ) );
        wxFFile    file( log.GetFullPath(), wxS( "a" ) );

        if( !file.IsOpened() )
            return;

        file.Write( wxString::Format( wxS( "%s  %s: %s (known %d, shown in dock %d, watched %d, "
                                           "finishing %d, used %d, undecided %d, refused %d)\n" ),
                                      wxDateTime::Now().FormatISOCombined( ' ' ),
                                      aDialog->GetTitle(), aWhat, aOurs ? 1 : 0,
                                      m_presented ? 1 : 0, aWatched ? 1 : 0,
                                      m_finishing ? 1 : 0, m_used ? 1 : 0,
                                      m_undecided ? 1 : 0, m_refused ) );
    }

    /// The rectangle of the column of panels the dock is in, on the screen.
    wxRect columnOnScreen()
    {
        wxRect        column = GetScreenRect();
        wxAuiManager* manager = wxAuiManager::GetManager( m_frame );

        if( !manager )
            return column;

        wxAuiPaneInfo& own = manager->GetPane( this );

        if( !own.IsOk() )
            return column;

        wxAuiPaneInfoArray& panes = manager->GetAllPanes();

        for( size_t index = 0; index < panes.GetCount(); ++index )
        {
            const wxAuiPaneInfo& other = panes.Item( index );

            if( other.IsShown() && other.IsDocked() && other.window
                && other.dock_direction == own.dock_direction
                && other.dock_layer == own.dock_layer && other.dock_row == own.dock_row )
            {
                column.Union( other.window->GetScreenRect() );
            }
        }

        return column;
    }

    /// A mouse button went down in the editor while it waits for the dialog.
    void onPressedOutside( const wxPoint& aPosition, int aButton )
    {
        if( !m_presented || m_finishing )
            return;

        // The dock itself, with its caption and the borders around it, is not elsewhere.
        const int caption = FromDIP( 28 );
        wxRect    own = GetScreenRect();

        own.Inflate( FromDIP( 8 ) );
        own.y -= caption;
        own.height += caption;

        if( own.Contains( aPosition ) )
            return;

        // The click is made again once the dialog has gone, where that place will still
        // be the same: the column of the dock gets narrower again, the rest stays.
        wxRect column = columnOnScreen();

        column.Inflate( FromDIP( 8 ) );
        column.y -= caption;
        column.height += caption;

        m_replayButton = ( aButton == 1 && !column.Contains( aPosition ) ) ? aButton : 0;
        m_replayAt = aPosition;

        if( requestFinish( false ) || m_finishing )
        {
            m_refused = 0;
            return;
        }

        // The dialog cannot be finished from here (it has no input, for a reason that is
        // not on the screen).  A second click that gets nowhere makes it a window of its
        // own, which Windows then looks after like any dialog.
        if( m_presented && ++m_refused >= 2 )
        {
            noteDock( wxS( "made a window of its own, clicks elsewhere got nowhere: " )
                      + describe( m_dialog, smallestSizeOf( m_dialog ) ) );
            popOut();
        }
    }

    /// Finish the dialog, as soon as the toolkit is done with the event that asked for it.
    /// False when it cannot be asked to finish now.
    bool requestFinish( bool aCloseAfter )
    {
        // Not while something the dialog has opened is in front of it.
        if( !m_presented || m_finishing || !m_dialog || !m_dialog->IsEnabled()
            || !EMBED::HasInput( m_dialog ) )
        {
            return false;
        }

        m_finishing = true;
        m_closeAfter = aCloseAfter;
        m_finishAsked = wxGetLocalTimeMillis();

        if( aCloseAfter )
            m_replayButton = 0;

        CallAfter(
                [this]()
                {
                    finish();
                } );

        return true;
    }

    /// Finish the dialog the way its own buttons do: OK when the user has done anything
    /// in it, so that nothing entered is lost, and Cancel when it was only looked at.
    void finish()
    {
        if( !m_presented || !m_finishing || !m_dialog || !m_dialog->IsShown() )
            return;

        // Something the dialog has opened is in front of it and is to be answered first.
        if( !m_dialog->IsEnabled() || !EMBED::HasInput( m_dialog ) )
        {
            m_finishing = false;
            return;
        }

        const int affirmative = m_dialog->GetAffirmativeId();
        const int id = ( m_used && affirmative != wxID_NONE ) ? affirmative : wxID_CANCEL;
        wxWindow* button = m_dialog->FindWindow( id );

        // An OK button that is switched off says that the dialog cannot be accepted now.
        if( button && !button->IsEnabled() )
        {
            m_finishing = false;
            return;
        }

        wxWindow*      target = button ? button : m_dialog.get();
        wxCommandEvent press( wxEVT_BUTTON, id );

        press.SetEventObject( target );
        target->GetEventHandler()->ProcessEvent( press );
    }

    /// The dialog has gone and the editor is itself again.
    void onAfterTimer( wxTimerEvent& aEvent )
    {
        const bool closeAfter = m_closeAfter;
        const int  button = m_replayButton;

        m_closeAfter = false;
        m_replayButton = 0;

        // Not when the dialog has left something else open (a question, another dialog).
        wxEventLoopBase* loop = wxEventLoopBase::GetActive();

        if( m_presented || !loop || !loop->IsMain() || !m_frame->IsEnabled() )
            return;

        if( closeAfter )
            EMBED::RequestClose( m_frame );
        else if( button )
            EMBED::ReplayClick( m_replayAt, button, REPLAY_TOLERANCE );
    }

    /// The dialog has been given a size: by the dock, or by itself or KiCad.
    void onDialogSize( wxSizeEvent& aEvent )
    {
        aEvent.Skip();

        if( !m_presented || m_sizing || !m_dialog
            || m_dialog->GetClientSize() == dialogArea().GetSize() )
        {
            return;
        }

        // Back to the dock's size at once, before the dialog is laid out for another.
        m_sizing = true;
        m_dialog->SetClientSize( dialogArea().GetSize() );
        m_sizing = false;
    }

    /// The dialog has been moved inside the dock: by KiCad, keeping it on a monitor by
    /// coordinates that are not the screen's.  Back where it belongs at once.
    void onDialogMove( wxMoveEvent& aEvent )
    {
        aEvent.Skip();

        if( !m_presented || m_sizing || !m_dialog )
            return;

        m_sizing = true;
        fitDialog( false );
        m_sizing = false;
    }

    void onSize( wxSizeEvent& aEvent )
    {
        aEvent.Skip();

        if( m_presented && m_dialog && m_dialog->IsShown() )
        {
            // After the dock's window has taken the new size.
            CallAfter(
                    [this]()
                    {
                        if( m_presented && m_dialog && m_dialog->IsShown() )
                        {
                            EMBED::ApplyGeometry( this );
                            fitDialog( true );
                        }
                    } );
        }
    }

    EDA_BASE_FRAME*     m_frame;
    wxWeakRef<wxDialog> m_dialog;      ///< the dialog placed in the dock, shown or not
    bool                m_presented;   ///< the dock is showing m_dialog
    bool                m_undecided;   ///< m_dialog may be too high for the dock
    bool                m_sizing;      ///< the dock is giving m_dialog its size
    bool                m_used;        ///< the user has clicked or typed in m_dialog
    bool                m_finishing;   ///< m_dialog has been asked to finish
    bool                m_closeAfter;  ///< then the window is to close
    int                 m_replayButton; ///< then this click is to be made again, or 0
    int                 m_refused;     ///< clicks elsewhere that could not finish m_dialog
    int                 m_unreachableTicks; ///< guard checks that found a dialog unreachable
    bool                m_rewatched;   ///< the watch of m_dialog has been set up again once
    wxPoint             m_replayAt;
    wxLongLong          m_finishAsked;
    int                 m_columnWidth; ///< width of the column before the dialog came
    wxLongLong          m_presentedAt;
    wxPoint             m_origin;
    wxTimer             m_timer;
    wxTimer             m_afterTimer;  ///< what follows the dialog
    wxTimer             m_guardTimer;  ///< that a dialog in the dock can always be answered
    wxScrollBar*        m_scrollBar;   ///< for a dialog higher than the dock
    int                 m_scrollOffset; ///< how far the dialog is scrolled up, in pixels
    int                 m_scrollRange; ///< what the scroll bar was last set to
    int                 m_scrollThumb;
    wxRect              m_lastArea;    ///< how the dialog was last fitted (for the log)
};


wxWindow* containerFor( wxTopLevelWindow* aWindow )
{
    for( DIALOG_DOCK* dock : s_docks )
    {
        if( dock->Accept( aWindow ) )
            return dock;
    }

    return nullptr;
}


void dialogShown( wxTopLevelWindow* aWindow )
{
    for( DIALOG_DOCK* dock : s_docks )
    {
        if( !dock->Holds( aWindow ) )
            continue;

        dock->Shown();
    }
}
} // namespace


void KISTUDIO::AttachDialogDock( EDA_BASE_FRAME* aFrame, wxAuiManager& aAuiManager, int aLayer,
                                 int aPosition )
{
    wxString value;

    if( !EMBED::Available() || ( wxGetEnv( wxS( "KISTUDIO_DOCK_DIALOGS" ), &value ) && value == wxS( "0" ) ) )
        return;

    if( s_docks.empty() )
        EMBED::WatchDialogs( containerFor, dialogShown );

    DIALOG_DOCK* dock = new DIALOG_DOCK( aFrame );

    // Inserted: the panels already at this place and below it move down by one.
    aAuiManager.InsertPane( dock, EDA_PANE().Palette().Name( wxS( "KiStudioDialogDock" ) )
                                          .Caption( _( "Properties" ) )
                                          .Right().Layer( aLayer ).Row( 0 ).Position( aPosition )
                                          .MinSize( aFrame->FromDIP( IDLE_SIZE ) )
                                          .BestSize( aFrame->FromDIP( IDLE_SIZE ) )
                                          .CloseButton( false )
                                          .Floatable( false )
                                          .Movable( false )
                                          .DestroyOnClose( false )
                                          .Hide() );
}
