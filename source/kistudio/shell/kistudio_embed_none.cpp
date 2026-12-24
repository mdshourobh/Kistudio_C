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

// Platforms without an implementation of frame hosting: the shell keeps the frames stacked.

#include "shell/kistudio_embed.h"

#include <wx/toplevel.h>

using namespace KISTUDIO;


bool EMBED::Available()
{
    return false;
}


bool EMBED::SteadiesDrawings()
{
    return false;
}


bool EMBED::PrepareContainer( wxWindow* aContainer, const wxColour& aBackdrop )
{
    return false;
}


void EMBED::SetBackdrop( wxWindow* aWindow, const wxColour& aBackdrop )
{
}


void EMBED::MakeCompact( wxWindow* aTextField )
{
}


void EMBED::KeepContents( wxWindow* aWindow )
{
}


bool EMBED::SampleColour( wxWindow* aWindow, const wxPoint& aPoint, wxColour& aColour )
{
    return false;
}


void EMBED::ApplyGeometry( wxWindow* aWindow )
{
}


bool EMBED::Attach( wxTopLevelWindow* aFrame, wxWindow* aContainer )
{
    return false;
}


bool EMBED::Detach( wxTopLevelWindow* aFrame, const wxRect& aScreenRect )
{
    return false;
}


bool EMBED::IsAttached( wxTopLevelWindow* aFrame, wxWindow* aContainer )
{
    return false;
}


bool EMBED::Fit( wxTopLevelWindow* aFrame, wxWindow* aContainer, bool aAnnouncePosition,
                 const wxRect* aArea )
{
    return false;
}


void EMBED::Raise( wxTopLevelWindow* aFrame )
{
}


void EMBED::PlaceOver( wxTopLevelWindow* aWindow, const wxRect& aArea )
{
    if( aWindow )
        aWindow->SetSize( aArea );
}


bool EMBED::IsFrontmost( wxTopLevelWindow* aFrame, wxWindow* aContainer )
{
    return false;
}


void EMBED::Focus( wxTopLevelWindow* aFrame, bool aChooseControl )
{
}


bool EMBED::KeyboardIsOnHost( wxTopLevelWindow* aHost, wxWindow* aContainer )
{
    return false;
}


void EMBED::InstallClickToFocus()
{
}


bool EMBED::TrackPointer()
{
    return false;
}


void EMBED::WatchDialogs( std::function<wxWindow*( wxTopLevelWindow* )> aContainerFor,
                          std::function<void( wxTopLevelWindow* )>      aShown )
{
}


void EMBED::Release( wxTopLevelWindow* aWindow )
{
}


bool EMBED::HasKeyboard( wxWindow* aWindow )
{
    return false;
}


void EMBED::WatchAround( wxTopLevelWindow* aFrame, wxTopLevelWindow* aDialog, AROUND aEvents )
{
}


void EMBED::KeepWatchingAround()
{
}


void EMBED::StopWatchingAround()
{
}

bool EMBED::IsWatching( wxTopLevelWindow* aDialog )
{
    return false;
}


wxTopLevelWindow* EMBED::UnreachableDialogIn( wxWindow* aContainer )
{
    // GTK gives input to a dialog placed in a window by itself.
    return nullptr;
}


void EMBED::NoteCloseButtons()
{
}


bool EMBED::CloseButtonPressed( wxTopLevelWindow* aWindow )
{
    return false;
}


bool EMBED::HasInput( wxTopLevelWindow* aWindow )
{
    return true;
}


void EMBED::RequestClose( wxTopLevelWindow* aFrame )
{
}


bool EMBED::ReplayClick( const wxPoint& aScreenPosition, int aButton, int aTolerance )
{
    return false;
}


void EMBED::ApplyWidgetStyle( const PALETTE& aPalette )
{
}


void EMBED::ClaimTaskbarIdentity( wxTopLevelWindow* aWindow )
{
    // The desktop goes by the program's menu entry (kistudio.desktop) here.
}
