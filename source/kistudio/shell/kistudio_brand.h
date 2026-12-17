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
 * together with the version of KiCad it is built on.  The rest of the box (KiCad's
 * description, contributors and licence, and the version information to copy) is left as
 * KiCad wrote it.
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
