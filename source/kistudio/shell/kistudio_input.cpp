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

#include "shell/kistudio_input.h"

#include <wx/choice.h>
#include <wx/combo.h>
#include <wx/combobox.h>
#include <wx/event.h>
#include <wx/eventfilter.h>
#include <wx/slider.h>
#include <wx/spinbutt.h>
#include <wx/spinctrl.h>
#include <wx/utils.h>
#include <wx/window.h>

namespace
{
// The process environment is the one place all of the program's modules can read.
const wxChar* const WHEEL_GUARD_VARIABLE = wxS( "KISTUDIO_WHEEL_GUARD" );


/// True for a control whose value the wheel changes.
bool changesWithWheel( const wxWindow* aWindow )
{
    return dynamic_cast<const wxChoice*>( aWindow ) || dynamic_cast<const wxComboBox*>( aWindow )
           || dynamic_cast<const wxComboCtrl*>( aWindow )
           || dynamic_cast<const wxSpinCtrl*>( aWindow )
           || dynamic_cast<const wxSpinCtrlDouble*>( aWindow )
           || dynamic_cast<const wxSpinButton*>( aWindow )
           || dynamic_cast<const wxSlider*>( aWindow );
}


class WHEEL_GUARD : public wxEventFilter
{
public:
    WHEEL_GUARD() :
            m_passing( false )
    {
        wxEvtHandler::AddFilter( this );
    }

    ~WHEEL_GUARD() override { wxEvtHandler::RemoveFilter( this ); }

    int FilterEvent( wxEvent& aEvent ) override
    {
        if( aEvent.GetEventType() != wxEVT_MOUSEWHEEL || m_passing )
            return Event_Skip;

        wxWindow* window = dynamic_cast<wxWindow*>( aEvent.GetEventObject() );

        if( !window )
            return Event_Skip;

        // Such a control can be made of parts (the text field of a spin control or of a
        // drop-down list); the wheel arrives at the part.
        wxWindow* control = nullptr;
        int       level = 0;

        for( wxWindow* candidate = window; candidate && level < 3 && !candidate->IsTopLevel();
             candidate = candidate->GetParent(), ++level )
        {
            if( changesWithWheel( candidate ) )
                control = candidate;
        }

        if( !control )
            return Event_Skip;

        // The wheel goes to the first window around the control that takes it: a panel,
        // a property list or a dialog page that scrolls.
        const wxMouseEvent& wheel = static_cast<const wxMouseEvent&>( aEvent );
        const wxPoint       onScreen = window->ClientToScreen( wheel.GetPosition() );

        m_passing = true;

        for( wxWindow* around = control->GetParent(); around; around = around->GetParent() )
        {
            wxMouseEvent passed( wheel );
            passed.SetEventObject( around );
            passed.SetId( around->GetId() );
            passed.SetPosition( around->ScreenToClient( onScreen ) );

            if( around->GetEventHandler()->ProcessEvent( passed ) || around->IsTopLevel() )
                break;
        }

        m_passing = false;
        return Event_Processed;
    }

private:
    bool m_passing;
};
} // namespace


void KISTUDIO::InstallWheelGuard()
{
    // The variable is "0" when the user switches the guard off, and names this process
    // once one of its modules has installed it (a program started from here inherits the
    // variable, and must install its own).
    const wxString installed = wxString::Format( wxS( "installed by %lu" ), wxGetProcessId() );
    wxString       state;

    if( wxGetEnv( WHEEL_GUARD_VARIABLE, &state ) && ( state == wxS( "0" ) || state == installed ) )
        return;

    wxSetEnv( WHEEL_GUARD_VARIABLE, installed );

    // It stays for the life of the module and takes itself off the list when that ends.
    static WHEEL_GUARD guard;
}
