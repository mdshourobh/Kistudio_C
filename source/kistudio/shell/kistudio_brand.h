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

#ifndef KISTUDIO_BRAND_H
#define KISTUDIO_BRAND_H

#include <functional>

#include <wx/button.h>
#include <wx/hyperlink.h>
#include <wx/intl.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/string.h>
#include <wx/toplevel.h>
#include <wx/utils.h>
#include <wx/window.h>

/**
 * The name the shell goes by.
 *
 * KiStudio is KiCad with another interface, and it presents itself to its user as
 * KiStudio: the launcher, the icon, the workspace window and the About box.  To everything
 * else it stays KiCad: the programs keep their names (kicad, kicad-cli, pcbnew ...), their
 * version is KiCad's, the files, the settings folder and the scripting interface are
 * KiCad's, and the version information that is copied for a bug report names KiCad.  A
 * script or an agent that works with KiCad works with it unchanged.
 *
 * This header has no code of its own to link, so that KiCad's common library can use it.
 */

#include <kistudio_version.h> // KISTUDIO_VERSION, from kistudio/VERSION.txt

#define KISTUDIO_NAME "KiStudio"

/// Whom to write to about KiStudio.  It is KiStudio's own line in the About box; KiCad's
/// developers and contributors are in that box's other tabs, as KiCad lists them.
#define KISTUDIO_CONTACT "mdshourobh@gmail.com"

/// Where KiStudio's sources are kept.
#define KISTUDIO_PROJECT_URL "https://github.com/mdshourobh/Kistudio_C"

/// The hidden window of a frame that opens the update dialog when the About box asks
/// (kistudio_update.cpp is not part of the library the About box is in).
#define KISTUDIO_UPDATE_AGENT "KiStudioUpdateAgent"

namespace KISTUDIO
{
/// False when the environment variable KISTUDIO_UI=0 asks for the stock interface.
inline bool BrandEnabled()
{
    wxString value;

    return !( wxGetEnv( wxS( "KISTUDIO_UI" ), &value ) && value == wxS( "0" ) );
}


/// A name of one of KiCad's programs as the shell shows it: "KiStudio PCB Editor".
inline wxString Branded( const wxString& aKiCadName )
{
    wxString name = aKiCadName;

    name.Replace( wxS( "KiCad" ), wxS( KISTUDIO_NAME ) );
    return name;
}


/**
 * The About box says what the program is called and what it is: the heading and the
 * window title carry the shell's name, and the version line gives the shell's version
 * together with the version of KiCad it is built on.  Under it, on a line of its own, are
 * whom to write to about KiStudio and where its sources are.  The Donate button says that it is for KiCad (it opens
 * KiCad's donation page; KiStudio takes none).  The rest of the box (KiCad's description,
 * contributors and licence, and the version information to copy) is left as KiCad wrote it.
 */
inline void BrandAbout( wxTopLevelWindow* aDialog, wxStaticText* aHeading, wxStaticText* aVersion )
{
    if( !BrandEnabled() )
        return;

    if( aHeading )
        aHeading->SetLabel( Branded( aHeading->GetLabel() ) );

    if( aVersion )
    {
        // "Version: 10.0.8-kistudio-0.1.0, release build": KiCad's version, with the mark
        // this build carries wherever it reports its full version.
        wxString engine = aVersion->GetLabel().AfterFirst( ':' );
        engine.Trim( false );
        engine.Replace( wxS( "-kistudio-" ) wxS( KISTUDIO_VERSION ), wxEmptyString );

        aVersion->SetLabel( wxString::Format( wxS( "Version: %s, on KiCad %s" ),
                                              wxS( KISTUDIO_VERSION ), engine ) );
    }

    if( aDialog )
        aDialog->SetTitle( Branded( aDialog->GetTitle() ) );

    // KiStudio's line, under the version line: whom to write to, and where its sources are.
    const wxString contactName = wxS( "KiStudioContact" );
    wxSizer*       versionSizer = aVersion ? aVersion->GetContainingSizer() : nullptr;

    if( versionSizer && !( aDialog && aDialog->FindWindow( contactName ) ) )
    {
        wxWindow*   parent = aVersion->GetParent();
        wxBoxSizer* line = new wxBoxSizer( wxHORIZONTAL );

        wxStaticText* name = new wxStaticText( parent, wxID_ANY, wxS( KISTUDIO_NAME ":" ) );

        wxHyperlinkCtrl* mail = new wxHyperlinkCtrl( parent, wxID_ANY, wxS( KISTUDIO_CONTACT ),
                                                     wxS( "mailto:" KISTUDIO_CONTACT ),
                                                     wxDefaultPosition, wxDefaultSize,
                                                     wxHL_DEFAULT_STYLE, contactName );
        mail->SetToolTip( wxGetTranslation( wxS( "Write about KiStudio (its interface and this "
                                                 "build) to its maker" ) ) );

        wxStaticText* separator = new wxStaticText( parent, wxID_ANY, wxS( "\u00B7" ) );

        wxString projectLabel = wxS( KISTUDIO_PROJECT_URL );
        projectLabel.Replace( wxS( "https://" ), wxEmptyString );

        wxHyperlinkCtrl* project = new wxHyperlinkCtrl( parent, wxID_ANY, projectLabel,
                                                        wxS( KISTUDIO_PROJECT_URL ) );
        project->SetToolTip( wxGetTranslation( wxS( "KiStudio's sources, releases and issues "
                                                    "on GitHub" ) ) );

        const int gap = parent->FromDIP( 5 );

        line->Add( name, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, gap );
        line->Add( mail, 0, wxALIGN_CENTER_VERTICAL );
        line->Add( separator, 0, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, gap );
        line->Add( project, 0, wxALIGN_CENTER_VERTICAL );

        // Updates: the frame's agent shows the dialog over this box; without one (the
        // stock interface) the releases are opened in the browser.
        wxButton* updates = new wxButton( parent, wxID_ANY,
                                          wxGetTranslation( wxS( "Check for Updates" ) ) );
        updates->SetToolTip( wxGetTranslation( wxS( "Look on GitHub for a newer KiStudio, see "
                                                    "what is new and install it" ) ) );
        updates->Bind( wxEVT_BUTTON,
                       [aDialog]( wxCommandEvent& )
                       {
                           wxWindow* frame = aDialog ? wxGetTopLevelParent( aDialog->GetParent() ) : nullptr;
                           wxWindow* agent = frame ? wxWindow::FindWindowByName( wxS( KISTUDIO_UPDATE_AGENT ), frame )
                                                   : nullptr;

                           if( agent )
                           {
                               wxCommandEvent ask( wxEVT_BUTTON, wxID_ANY );
                               ask.SetEventObject( aDialog );
                               agent->GetEventHandler()->ProcessEvent( ask );
                           }
                           else
                           {
                               wxLaunchDefaultBrowser( wxS( KISTUDIO_PROJECT_URL "/releases/latest" ) );
                           }
                       } );
        line->Add( updates, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap * 3 );

        int          flags = wxALL;
        int          border = 0;
        wxSizerItem* versionItem = versionSizer->GetItem( aVersion );

        if( versionItem )
        {
            flags = versionItem->GetFlag();
            border = versionItem->GetBorder();
        }

        // A sizer cannot grow sideways inside a vertical one: centring is all it takes.
        flags &= ~wxEXPAND;

        for( size_t index = 0; index < versionSizer->GetItemCount(); ++index )
        {
            if( versionSizer->GetItem( index )->GetWindow() == aVersion )
            {
                versionSizer->Insert( index + 1, line, 0, flags, border );
                break;
            }
        }
    }

    // The Donate button opens KiCad's donation page: say so on it.
    if( aDialog )
    {
        const wxString donate = wxGetTranslation( wxS( "Donate" ) );

        std::function<void( wxWindow* )> relabel =
                [&]( wxWindow* aParent )
                {
                    for( wxWindow* child : aParent->GetChildren() )
                    {
                        wxButton* button = dynamic_cast<wxButton*>( child );

                        if( button && wxStripMenuCodes( button->GetLabel() ) == donate )
                        {
                            button->SetLabel( wxGetTranslation( wxS( "Donate to KiCad" ) ) );
                            button->SetToolTip( wxGetTranslation(
                                    wxS( "Donate to the KiCad project, on KiCad's website.  "
                                         "KiStudio itself takes no donations." ) ) );
                        }
                        else
                        {
                            relabel( child );
                        }
                    }
                };

        relabel( aDialog );
    }
}



/**
 * The first-run set-up, which is the first thing a new user sees: its title and its
 * welcome page carry the shell's name, and the welcome text says once what the shell is
 * built on, since the settings and libraries it goes on to set up are KiCad's.
 */
inline void BrandWelcome( wxTopLevelWindow* aWizard, wxWindow* aWelcomePage )
{
    if( !BrandEnabled() )
        return;

    if( aWizard )
        aWizard->SetTitle( Branded( aWizard->GetTitle() ) );

    if( !aWelcomePage )
        return;

    bool noted = false;

    for( wxWindow* child : aWelcomePage->GetChildren() )
    {
        wxStaticText* text = dynamic_cast<wxStaticText*>( child );

        if( !text || !text->GetLabel().Contains( wxS( "KiCad" ) ) )
            continue;

        wxString label = text->GetLabel();

        if( label.length() < 40 )
        {
            // The heading: "Welcome to KiCad 10.0".  The number is KiCad's, not the shell's.
            label = label.BeforeFirst( 'K' ) + wxS( KISTUDIO_NAME );
        }
        else
        {
            label = Branded( label );

            if( !noted )
            {
                label += wxS( "\n\n" KISTUDIO_NAME " is built on KiCad; the settings and libraries "
                              "set up here are KiCad's, and are shared with a KiCad of the same "
                              "version on this computer." );
                noted = true;
            }
        }

        text->SetLabel( label );
    }

    aWelcomePage->Layout();
}

} // namespace KISTUDIO

#endif // KISTUDIO_BRAND_H
