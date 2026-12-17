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

#ifndef KISTUDIO_SEARCH_H
#define KISTUDIO_SEARCH_H

#include <vector>

#include <wx/string.h>
#include <wx/timer.h>
#include <wx/window.h>

class wxTextCtrl;

namespace KISTUDIO
{
class RIBBON;
class SUGGESTIONS;


/// A command of the frame as the search knows it: what it is called and where it is.
struct RIBBON_COMMAND
{
    wxString label;         ///< "Add Arc"
    wxString hotkey;        ///< "Ctrl+Shift+A", empty when it has none
    wxString place;         ///< "Place > Draw Shapes": the page and the lists it is in
    int      buttonId = 0;  ///< the ribbon button it is, or is reached through
    bool     nested = false; ///< true when it is in the button's drop-down list
};


/**
 * The search box in the ribbon's tab row: finds a command of the frame by name.
 *
 * While a name is typed the commands that match are listed with their shortcuts and the
 * place they are found.  Choosing one does not run it: the ribbon opens the page the
 * command is on and marks its button, and the command runs when that button is clicked.
 * It is a way to learn where things are, and safe to try on a command one is not sure of.
 */
class COMMAND_SEARCH : public wxWindow
{
public:
    explicit COMMAND_SEARCH( RIBBON* aRibbon );
    ~COMMAND_SEARCH() override;

    wxSize GetPreferredSize() const;

    /// The suggestion in the list was chosen (by the keyboard or a click).
    void Choose( int aIndex );

private:
    void update();
    void showSuggestions( bool aShow );
    void leave();

    void onText( wxCommandEvent& aEvent );
    void onKey( wxKeyEvent& aEvent );
    void onFocus( wxFocusEvent& aEvent );
    void onLoseFocus( wxFocusEvent& aEvent );
    void onSize( wxSizeEvent& aEvent );

    RIBBON*                     m_ribbon;
    wxTextCtrl*                 m_text;
    SUGGESTIONS*                m_suggestions;
    std::vector<RIBBON_COMMAND> m_commands;
    std::vector<RIBBON_COMMAND> m_matches;
};

} // namespace KISTUDIO

#endif // KISTUDIO_SEARCH_H
