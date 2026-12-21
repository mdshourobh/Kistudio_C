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

#include "shell/kistudio_search.h"

#include "shell/kistudio_embed.h"
#include "shell/kistudio_ribbon.h"
#include "shell/kistudio_theme.h"

#include <algorithm>

#include <wx/dcbuffer.h>
#include <wx/display.h>
#include <wx/popupwin.h>
#include <wx/textctrl.h>
#include <wx/tokenzr.h>

using namespace KISTUDIO;

namespace
{
const int    SEARCH_WIDTH_DIP = 210;
const int    LIST_WIDTH_DIP = 460;
const size_t MOST_SUGGESTIONS = 300;   // matches kept; the list scrolls
const size_t VISIBLE_SUGGESTIONS = 12; // rows shown at once


/**
 * How well a command answers what was typed: 0 when it does not, more for a better
 * answer.  Every word typed has to be found; a word at the start of the command's name
 * counts most, at the start of one of its words next, anywhere in the name after that,
 * and least when it is only in the name of the place the command is in.
 */
int matchScore( const RIBBON_COMMAND& aCommand, const wxArrayString& aWords )
{
    const wxString label = aCommand.label.Lower();
    const wxString place = aCommand.place.Lower();
    const wxString hotkey = aCommand.hotkey.Lower();
    int            score = 0;

    for( const wxString& word : aWords )
    {
        const int at = label.Find( word );

        if( at == 0 )
            score += 100;
        else if( at > 0 && !wxIsalnum( label[at - 1] ) )
            score += 60;
        else if( at > 0 )
            score += 30;
        else if( hotkey == word )
            score += 40;
        else if( place.Contains( word ) )
            score += 10;
        else
            return 0;
    }

    // Among equals, the shorter name is the closer one; a command that is a button of
    // its own comes before one inside a list.
    score = score * 100 - std::min<int>( 90, label.length() );

    return aCommand.nested ? score - 5 : score;
}
} // namespace


// ---------------------------------------------------------------------------------------
// SUGGESTIONS: the list under the search box
// ---------------------------------------------------------------------------------------

namespace KISTUDIO
{
/**
 * The list of commands that match.  It is a pop-up window that never takes the keyboard:
 * typing goes on in the search box while the list is open.
 */
class SUGGESTIONS : public wxPopupWindow
{
public:
    SUGGESTIONS( COMMAND_SEARCH* aSearch, wxWindow* aParent ) :
            wxPopupWindow( aParent, wxBORDER_NONE ),
            m_search( aSearch ),
            m_selected( 0 ),
            m_first( 0 )
    {
        SetBackgroundStyle( wxBG_STYLE_PAINT );

        Bind( wxEVT_PAINT, &SUGGESTIONS::onPaint, this );
        Bind( wxEVT_MOTION, &SUGGESTIONS::onMotion, this );
        Bind( wxEVT_LEFT_UP, &SUGGESTIONS::onLeftUp, this );
        Bind( wxEVT_MOUSEWHEEL, &SUGGESTIONS::onWheel, this );
    }

    void SetRows( const std::vector<RIBBON_COMMAND>& aRows )
    {
        m_rows = aRows;
        m_selected = 0;
        m_first = 0;

        SetSize( FromDIP( LIST_WIDTH_DIP ), 2 * margin() + std::max( 1, visibleRows() ) * rowHeight() );
        Refresh();
    }

    int  Selected() const { return m_rows.empty() ? -1 : m_selected; }

    void Step( int aBy )
    {
        if( m_rows.empty() )
            return;

        const int count = (int) m_rows.size();

        m_selected = ( m_selected + aBy % count + count ) % count;
        keepSelectedInSight();
        Refresh();
    }

    /// Scroll the list by a number of rows (the mouse wheel, here or over the search box).
    void Scroll( int aRows )
    {
        const int last = std::max( 0, (int) m_rows.size() - visibleRows() );
        const int first = std::clamp( m_first + aRows, 0, last );

        if( first != m_first )
        {
            m_first = first;
            Refresh();
        }
    }

private:
    int margin() const { return FromDIP( 5 ); }
    int rowHeight() const { return GetCharHeight() + FromDIP( 12 ); }
    int scrollBarWidth() const { return scrolls() ? FromDIP( 6 ) : 0; }

    int visibleRows() const
    {
        return (int) std::min( m_rows.size(), VISIBLE_SUGGESTIONS );
    }

    bool scrolls() const { return m_rows.size() > VISIBLE_SUGGESTIONS; }

    void keepSelectedInSight()
    {
        if( m_selected < m_first )
            m_first = m_selected;
        else if( m_selected >= m_first + visibleRows() )
            m_first = m_selected - visibleRows() + 1;
    }

    int rowAt( const wxPoint& aPosition ) const
    {
        const int row = ( aPosition.y - margin() ) / rowHeight();

        if( aPosition.y < margin() || row >= visibleRows() )
            return -1;

        const int index = m_first + row;
        return index < (int) m_rows.size() ? index : -1;
    }

    void onWheel( wxMouseEvent& aEvent )
    {
        const int delta = aEvent.GetWheelDelta() > 0 ? aEvent.GetWheelDelta() : 120;
        const int steps = aEvent.GetWheelRotation() / delta;

        Scroll( -3 * ( steps == 0 ? ( aEvent.GetWheelRotation() > 0 ? 1 : -1 ) : steps ) );
    }

    void onPaint( wxPaintEvent& aEvent )
    {
        wxAutoBufferedPaintDC dc( this );
        const PALETTE&        palette = Theme();
        const wxSize          size = GetClientSize();
        const int             radius = FromDIP( CORNER_RADIUS_DIP );
        const int             padding = FromDIP( 10 );

        dc.SetBackground( wxBrush( palette.window ) );
        dc.Clear();

        dc.SetPen( wxPen( palette.border ) );
        dc.SetBrush( *wxTRANSPARENT_BRUSH );
        dc.DrawRectangle( 0, 0, size.x, size.y );

        wxFont small = GetFont();
        small.SetPointSize( std::max( 7, small.GetPointSize() - 1 ) );

        if( m_rows.empty() )
        {
            dc.SetFont( GetFont() );
            dc.SetTextForeground( palette.textMuted );
            dc.DrawText( _( "No command of this editor matches" ), padding,
                         margin() + ( rowHeight() - GetCharHeight() ) / 2 );
            return;
        }

        // How far the list is scrolled: a thin bar at the right.
        if( scrolls() )
        {
            const int    trackHeight = size.y - 2 * margin();
            const int    count = (int) m_rows.size();
            const int    thumbHeight = std::max( FromDIP( 16 ), trackHeight * visibleRows() / count );
            const int    thumbTop = margin() + ( trackHeight - thumbHeight ) * m_first
                                                   / std::max( 1, count - visibleRows() );
            const wxRect thumb( size.x - margin() - scrollBarWidth(), thumbTop, scrollBarWidth(),
                                thumbHeight );

            dc.SetPen( *wxTRANSPARENT_PEN );
            dc.SetBrush( wxBrush( palette.border ) );
            dc.DrawRoundedRectangle( thumb, scrollBarWidth() / 2.0 );
        }

        for( int index = m_first; index < (int) m_rows.size() && index < m_first + visibleRows(); ++index )
        {
            const RIBBON_COMMAND& row = m_rows[index];
            const wxRect          rect( margin(), margin() + ( index - m_first ) * rowHeight(),
                                        size.x - 2 * margin() - scrollBarWidth() - ( scrolls() ? FromDIP( 3 ) : 0 ),
                                        rowHeight() );
            const int             middle = rect.y + rect.height / 2;

            if( index == m_selected )
            {
                dc.SetPen( *wxTRANSPARENT_PEN );
                dc.SetBrush( wxBrush( palette.accentSoft ) );
                dc.DrawRoundedRectangle( rect, radius );
            }

            int right = rect.GetRight() - padding;

            // The shortcut, as a key cap at the right.
            if( !row.hotkey.IsEmpty() )
            {
                dc.SetFont( small );

                const wxSize keySize = dc.GetTextExtent( row.hotkey );
                const wxRect cap( right - keySize.x - FromDIP( 12 ), middle - keySize.y / 2 - FromDIP( 2 ),
                                  keySize.x + FromDIP( 12 ), keySize.y + FromDIP( 4 ) );

                dc.SetPen( wxPen( palette.border ) );
                dc.SetBrush( wxBrush( palette.surface ) );
                dc.DrawRoundedRectangle( cap, FromDIP( 4 ) );
                dc.SetTextForeground( palette.text );
                dc.DrawText( row.hotkey, cap.x + FromDIP( 6 ), cap.y + FromDIP( 2 ) );

                right = cap.x - padding;
            }

            dc.SetFont( GetFont() );
            dc.SetTextForeground( palette.text );

            const wxSize labelSize = dc.GetTextExtent( row.label );
            int          x = rect.x + padding;

            dc.SetClippingRegion( rect.x, rect.y, std::max( 0, right - rect.x ), rect.height );
            dc.DrawText( row.label, x, middle - labelSize.y / 2 );
            x += labelSize.x + padding;

            // Where it is found.
            dc.SetFont( small );
            dc.SetTextForeground( palette.textMuted );
            dc.DrawText( row.place, x, middle - dc.GetTextExtent( row.place ).y / 2 );
            dc.DestroyClippingRegion();
        }
    }

    void onMotion( wxMouseEvent& aEvent )
    {
        const int row = rowAt( aEvent.GetPosition() );

        if( row >= 0 && row != m_selected )
        {
            m_selected = row;
            Refresh();
        }
    }

    void onLeftUp( wxMouseEvent& aEvent )
    {
        const int row = rowAt( aEvent.GetPosition() );

        if( row >= 0 )
            m_search->Choose( row );
    }

    COMMAND_SEARCH*             m_search;
    std::vector<RIBBON_COMMAND> m_rows;
    int                         m_selected;
    int                         m_first; ///< the row shown at the top
};
} // namespace KISTUDIO


// ---------------------------------------------------------------------------------------
// COMMAND_SEARCH
// ---------------------------------------------------------------------------------------

COMMAND_SEARCH::COMMAND_SEARCH( RIBBON* aRibbon ) :
        wxWindow( aRibbon, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE ),
        m_ribbon( aRibbon ),
        m_text( nullptr ),
        m_suggestions( nullptr )
{
    SetBackgroundColour( Theme().surface );

    m_text = new wxTextCtrl( this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                             wxTE_PROCESS_ENTER );
    m_text->SetHint( _( "Search commands" ) );
    m_text->SetToolTip( _( "Find a command of this editor by name.  Choosing one shows where "
                           "it is; it runs when you click it there." ) );

    // The tab row is lower than a text field usually is.
    EMBED::MakeCompact( m_text );

    m_text->Bind( wxEVT_TEXT, &COMMAND_SEARCH::onText, this );
    m_text->Bind( wxEVT_KEY_DOWN, &COMMAND_SEARCH::onKey, this );
    m_text->Bind( wxEVT_SET_FOCUS, &COMMAND_SEARCH::onFocus, this );
    m_text->Bind( wxEVT_KILL_FOCUS, &COMMAND_SEARCH::onLoseFocus, this );
    m_text->Bind( wxEVT_MOUSEWHEEL,
                  [this]( wxMouseEvent& aEvent )
                  {
                      // While the list is open the wheel scrolls it, wherever the pointer is
                      // (Windows gives the wheel to the window with the keyboard).
                      if( m_suggestions && m_suggestions->IsShown() )
                      {
                          const int delta = aEvent.GetWheelDelta() > 0 ? aEvent.GetWheelDelta() : 120;
                          const int steps = aEvent.GetWheelRotation() / delta;
                          m_suggestions->Scroll( -3 * ( steps == 0 ? ( aEvent.GetWheelRotation() > 0 ? 1 : -1 ) : steps ) );
                          return;
                      }

                      aEvent.Skip();
                  } );
    Bind( wxEVT_SIZE, &COMMAND_SEARCH::onSize, this );
}


COMMAND_SEARCH::~COMMAND_SEARCH()
{
    if( m_suggestions )
        m_suggestions->Destroy();
}


wxSize COMMAND_SEARCH::GetPreferredSize() const
{
    return wxSize( FromDIP( SEARCH_WIDTH_DIP ), GetCharHeight() + FromDIP( 10 ) );
}


void COMMAND_SEARCH::onSize( wxSizeEvent& aEvent )
{
    m_text->SetSize( GetClientSize() );
}


void COMMAND_SEARCH::onFocus( wxFocusEvent& aEvent )
{
    aEvent.Skip();

    // The commands are read when the search is begun, so that they are the frame's
    // current ones (menus and shortcuts change with the settings and the language).
    m_commands = m_ribbon->Commands();

    if( !m_text->GetValue().IsEmpty() )
        update();
}


void COMMAND_SEARCH::onLoseFocus( wxFocusEvent& aEvent )
{
    aEvent.Skip();
    showSuggestions( false );
}


void COMMAND_SEARCH::onText( wxCommandEvent& aEvent )
{
    update();
}


void COMMAND_SEARCH::update()
{
    wxArrayString words = wxStringTokenize( m_text->GetValue().Lower(), wxS( " \t" ),
                                            wxTOKEN_STRTOK );

    if( words.IsEmpty() )
    {
        showSuggestions( false );
        return;
    }

    if( m_commands.empty() )
        m_commands = m_ribbon->Commands();

    std::vector<std::pair<int, size_t>> scored;

    for( size_t index = 0; index < m_commands.size(); ++index )
    {
        const int score = matchScore( m_commands[index], words );

        if( score > 0 )
            scored.emplace_back( score, index );
    }

    std::stable_sort( scored.begin(), scored.end(),
                      []( const std::pair<int, size_t>& aLeft, const std::pair<int, size_t>& aRight )
                      {
                          return aLeft.first > aRight.first;
                      } );

    m_matches.clear();

    for( size_t index = 0; index < scored.size() && index < MOST_SUGGESTIONS; ++index )
        m_matches.push_back( m_commands[scored[index].second] );

    if( !m_suggestions )
        m_suggestions = new SUGGESTIONS( this, wxGetTopLevelParent( this ) );

    m_suggestions->SetRows( m_matches );
    showSuggestions( true );
}


void COMMAND_SEARCH::showSuggestions( bool aShow )
{
    if( !m_suggestions )
        return;

    if( !aShow )
    {
        m_suggestions->Hide();
        return;
    }

    // Under the search box, its right edge on the box's, and inside the screen.
    const wxRect box = m_text->GetScreenRect();
    const wxSize size = m_suggestions->GetSize();
    wxPoint      position( box.GetRight() + 1 - size.x, box.GetBottom() + FromDIP( 4 ) );

    const int display = wxDisplay::GetFromWindow( wxGetTopLevelParent( this ) );

    if( display != wxNOT_FOUND )
    {
        const wxRect screen = wxDisplay( (unsigned) display ).GetClientArea();

        position.x = std::max( screen.x, std::min( position.x, screen.GetRight() - size.x ) );
    }

    m_suggestions->Move( position );
    m_suggestions->Show();
}


void COMMAND_SEARCH::onKey( wxKeyEvent& aEvent )
{
    const bool open = m_suggestions && m_suggestions->IsShown();

    switch( aEvent.GetKeyCode() )
    {
    case WXK_DOWN:
        if( open )
            m_suggestions->Step( 1 );
        else
            update();

        return;

    case WXK_UP:
        if( open )
            m_suggestions->Step( -1 );

        return;

    case WXK_PAGEDOWN:
        if( open )
            m_suggestions->Step( (int) VISIBLE_SUGGESTIONS - 1 );

        return;

    case WXK_PAGEUP:
        if( open )
            m_suggestions->Step( 1 - (int) VISIBLE_SUGGESTIONS );

        return;

    case WXK_RETURN:
    case WXK_NUMPAD_ENTER:
        if( open )
            Choose( m_suggestions->Selected() );

        return;

    case WXK_ESCAPE:
        if( open )
            showSuggestions( false );
        else
            leave();

        return;

    default:
        aEvent.Skip();
        break;
    }
}


void COMMAND_SEARCH::Choose( int aIndex )
{
    if( aIndex < 0 || aIndex >= (int) m_matches.size() )
        return;

    // A copy: showing the command can rebuild the ribbon and with it the lists.
    const RIBBON_COMMAND command = m_matches[aIndex];

    showSuggestions( false );
    leave();
    m_ribbon->Reveal( command );
}


void COMMAND_SEARCH::leave()
{
    // The keyboard goes back to the drawing, so that shortcuts work again.
    m_ribbon->ReturnFocus();
}
