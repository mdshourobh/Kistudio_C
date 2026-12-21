/*
 * KiStudio shell for KiCad: updates from the project's releases on GitHub.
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

#include "shell/kistudio_update.h"

#include "shell/kistudio_embed.h"

#include <kistudio_version.h>

#include <kicad_curl/kicad_curl_easy.h>
#include <wx/filename.h> // before notifications_manager.h, which uses it
#include <wx/log.h>
#include <notifications_manager.h>
#include <paths.h>
#include <pgm_base.h>

#include <curl/curl.h>
#include <json_common.h> // KiCad's nlohmann::json, whose code is in kicommon
#include <picosha2.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <sstream>
#include <thread>

#include <wx/app.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/dialog.h>
#include <wx/evtloop.h>
#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/progdlg.h>
#include <wx/regex.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/timer.h>
#include <wx/toplevel.h>
#include <wx/utils.h>
#include <wx/weakref.h>

#ifdef __WXMSW__
#include <windows.h>
#endif

using namespace KISTUDIO;

namespace
{
/// Where the program notes a newer release for its other editors (separate libraries).
const wxChar* const AVAILABLE_VARIABLE = wxS( "KISTUDIO_UPDATE_AVAILABLE" );

/// The key of KiCad's notification about a newer release.
const wxChar* const NOTIFICATION_KEY = wxS( "kistudio_update" );

/// How long after the program has started it looks, and how often at most.
const int  FIRST_LOOK_DELAY_S = 15;
const long LOOK_INTERVAL_S = 20 * 60 * 60;


/// A release on GitHub, as far as an update needs it.
struct RELEASE
{
    bool        found = false;
    wxString    error;      ///< why nothing was found
    wxString    version;    ///< "0.12.0"
    wxString    title;      ///< the release's name
    wxString    page;       ///< its page on GitHub
    wxString    notes;      ///< its description (Markdown), when known
    wxString    assetName;  ///< the installer for this system, when there is one
    std::string assetUrl;
    long long   assetSize = -1;
    std::string sha256;     ///< of the installer, lower-case hexadecimal, when known
};


/// The preferences of the updater, in KiCad's settings folder.
struct UPDATE_SETTINGS
{
    bool     checkAtStart = true;
    long     lastCheck = 0;   ///< seconds since 1970
    wxString latest;          ///< the newest version seen then
    wxString skipped;         ///< a version the user does not want to be told about again
};


wxString settingsFile()
{
    return wxFileName( PATHS::GetUserSettingsPath(), wxS( "kistudio_update.json" ) ).GetFullPath();
}


UPDATE_SETTINGS loadSettings()
{
    UPDATE_SETTINGS settings;

    // None yet the first time.
    if( !wxFileName::FileExists( settingsFile() ) )
        return settings;

    wxLogNull noErrorBox;
    wxFFile   file( settingsFile(), wxS( "r" ) );
    wxString  text;

    if( !file.IsOpened() || !file.ReadAll( &text ) )
        return settings;

    try
    {
        nlohmann::json json = nlohmann::json::parse( text.ToStdString( wxConvUTF8 ) );

        settings.checkAtStart = json.value( "check_at_start", true );
        settings.lastCheck = json.value( "last_check", 0L );
        settings.latest = wxString::FromUTF8( json.value( "latest", std::string() ) );
        settings.skipped = wxString::FromUTF8( json.value( "skipped", std::string() ) );
    }
    catch( ... )
    {
    }

    return settings;
}


void saveSettings( const UPDATE_SETTINGS& aSettings )
{
    nlohmann::json json;

    json["check_at_start"] = aSettings.checkAtStart;
    json["last_check"] = aSettings.lastCheck;
    json["latest"] = aSettings.latest.ToStdString( wxConvUTF8 );
    json["skipped"] = aSettings.skipped.ToStdString( wxConvUTF8 );

    wxLogNull noErrorBox;
    wxFFile   file( settingsFile(), wxS( "w" ) );

    if( file.IsOpened() )
        file.Write( wxString::FromUTF8( json.dump( 2 ) ) );
}


/// The version in a text ("KiStudio-0.12.0-kicad10.0.8-x64-setup.exe", "Kistudio_V0.12.0").
wxString versionIn( const wxString& aText, bool aAfterName = false )
{
    wxRegEx named( wxS( "KiStudio-([0-9]+\\.[0-9]+\\.[0-9]+)" ), wxRE_ADVANCED | wxRE_ICASE );
    wxRegEx any( wxS( "([0-9]+\\.[0-9]+\\.[0-9]+)" ), wxRE_ADVANCED );

    if( aAfterName )
        return named.Matches( aText ) ? named.GetMatch( aText, 1 ) : wxString();

    return any.Matches( aText ) ? any.GetMatch( aText, 1 ) : wxString();
}


/// True when version aFirst is newer than aSecond ("0.12.0" > "0.11.1").
bool isNewer( const wxString& aFirst, const wxString& aSecond )
{
    auto parts = []( const wxString& aVersion )
    {
        std::array<long, 3> numbers = { 0, 0, 0 };
        wxArrayString       pieces = wxSplit( aVersion, '.' );

        for( size_t index = 0; index < pieces.size() && index < numbers.size(); ++index )
            pieces[index].ToLong( &numbers[index] );

        return numbers;
    };

    return !aFirst.IsEmpty() && parts( aFirst ) > parts( aSecond );
}


/// True for the installer of this system among a release's files.
bool isInstallerForThisSystem( const wxString& aName )
{
#ifdef __WXMSW__
    return aName.Lower().StartsWith( wxS( "kistudio-" ) ) && aName.Lower().EndsWith( wxS( "-x64-setup.exe" ) );
#else
    return false; // Linux packages are installed with the system's package manager
#endif
}


/// Get a page.  The HTTP status, or -1 when there was no answer.
int httpGet( const std::string& aUrl, std::string& aBody, bool aApi, std::string* aFinalUrl = nullptr )
{
    KICAD_CURL_EASY   curl;
    std::stringstream output;

    curl.SetUserAgent( std::string( "KiStudio/" ) + KISTUDIO_VERSION );

    if( aApi )
    {
        curl.SetHeader( "Accept", "application/vnd.github+json" );
        curl.SetHeader( "X-GitHub-Api-Version", "2022-11-28" );
    }

    curl.SetURL( aUrl );
    curl.SetFollowRedirects( true );
    curl.SetOutputStream( &output );
    curl.SetConnectTimeout( 15 );
    curl.SetTimeout( 40 );

    if( curl.Perform() != CURLE_OK )
        return -1;

    if( aFinalUrl )
    {
        char* finalUrl = nullptr;

        if( curl_easy_getinfo( curl.GetCurl(), CURLINFO_EFFECTIVE_URL, &finalUrl ) == CURLE_OK && finalUrl )
            *aFinalUrl = finalUrl;
    }

    aBody = output.str();
    return curl.GetResponseStatusCode();
}


/// The latest release, from GitHub's API.
bool fromApi( RELEASE& aRelease )
{
    std::string body;
    const int   status = httpGet( std::string( "https://api.github.com/repos/" ) + RELEASES_PROJECT
                                          + "/releases/latest",
                                  body, true );

    if( status != 200 )
        return false;

    try
    {
        nlohmann::json json = nlohmann::json::parse( body );

        auto text = []( const nlohmann::json& aObject, const char* aKey ) -> std::string
        {
            return aObject.contains( aKey ) && aObject[aKey].is_string() ? aObject[aKey].get<std::string>()
                                                                          : std::string();
        };

        const wxString tag = wxString::FromUTF8( text( json, "tag_name" ) );

        aRelease.title = wxString::FromUTF8( text( json, "name" ) );
        aRelease.page = wxString::FromUTF8( text( json, "html_url" ) );
        aRelease.notes = wxString::FromUTF8( text( json, "body" ) );

        if( json.contains( "assets" ) && json["assets"].is_array() )
        {
            for( const nlohmann::json& asset : json["assets"] )
            {
                const wxString name = wxString::FromUTF8( text( asset, "name" ) );

                if( aRelease.version.IsEmpty() )
                    aRelease.version = versionIn( name, true );

                if( !isInstallerForThisSystem( name ) )
                    continue;

                aRelease.assetName = name;
                aRelease.assetUrl = text( asset, "browser_download_url" );
                aRelease.assetSize = asset.contains( "size" ) && asset["size"].is_number()
                                             ? asset["size"].get<long long>() : -1;

                const std::string digest = text( asset, "digest" );

                if( digest.rfind( "sha256:", 0 ) == 0 )
                    aRelease.sha256 = digest.substr( 7 );
            }
        }

        if( aRelease.version.IsEmpty() )
            aRelease.version = versionIn( tag );

        if( aRelease.version.IsEmpty() )
            aRelease.version = versionIn( aRelease.title );
    }
    catch( ... )
    {
        return false;
    }

    aRelease.found = !aRelease.version.IsEmpty();
    return aRelease.found;
}


/// The latest release, from GitHub's pages: the API allows a few dozen requests an hour
/// for each address, which a shared connection can use up.
bool fromPages( RELEASE& aRelease )
{
    const std::string project = RELEASES_PROJECT;
    std::string       body;
    std::string       finalUrl;

    if( httpGet( "https://github.com/" + project + "/releases/latest", body, false, &finalUrl ) != 200 )
        return false;

    const size_t at = finalUrl.find( "/releases/tag/" );

    if( at == std::string::npos )
        return false;

    const std::string tag = finalUrl.substr( at + 14 );

    aRelease.page = wxString::FromUTF8( finalUrl );
    aRelease.title = wxString::FromUTF8( tag );

    if( httpGet( "https://github.com/" + project + "/releases/expanded_assets/" + tag, body, false ) != 200 )
        return false;

    // Each file is a link to its download, followed by its SHA-256.
    const std::string link = "/" + project + "/releases/download/" + tag + "/";
    size_t            position = body.find( link );

    while( position != std::string::npos )
    {
        const size_t      nameEnd = body.find( '"', position );
        const std::string name = body.substr( position + link.size(), nameEnd - position - link.size() );
        const size_t      next = body.find( link, nameEnd );
        const size_t      digest = body.find( "sha256:", nameEnd );
        const wxString    wxName = wxString::FromUTF8( name );

        if( aRelease.version.IsEmpty() )
            aRelease.version = versionIn( wxName, true );

        if( isInstallerForThisSystem( wxName ) )
        {
            aRelease.assetName = wxName;
            aRelease.assetUrl = "https://github.com" + link + name;

            if( digest != std::string::npos && ( next == std::string::npos || digest < next ) )
                aRelease.sha256 = body.substr( digest + 7, 64 );
        }

        position = next;
    }

    if( aRelease.version.IsEmpty() )
        aRelease.version = versionIn( wxString::FromUTF8( tag ) );

    aRelease.found = !aRelease.version.IsEmpty();
    return aRelease.found;
}


/// Ask GitHub for the latest release.  May be called from any thread.
RELEASE latestRelease()
{
    RELEASE release;

    if( fromApi( release ) )
        return release;

    release = RELEASE();

    if( fromPages( release ) )
        return release;

    release = RELEASE();
    release.error = _( "GitHub could not be reached, or its answer was not understood." );
    return release;
}


wxString releasesPage()
{
    return wxString::Format( wxS( "https://github.com/%s/releases/latest" ), RELEASES_PROJECT );
}


/// Tell the program's editors and KiCad's notifications that a newer release exists.
void announce( const RELEASE& aRelease )
{
    wxSetEnv( AVAILABLE_VARIABLE, aRelease.version );

    if( PgmOrNull() )
    {
        Pgm().GetNotificationsManager().CreateOrUpdate(
                NOTIFICATION_KEY, wxString::Format( _( "KiStudio %s is available" ), aRelease.version ),
                _( "Click Update at the right end of the ribbon's tab row to install it." ),
                aRelease.page.IsEmpty() ? releasesPage() : aRelease.page );
    }
}


void withdraw()
{
    wxUnsetEnv( AVAILABLE_VARIABLE );

    if( PgmOrNull() )
        Pgm().GetNotificationsManager().Remove( NOTIFICATION_KEY );
}


/// Download the installer, with a progress window.  The file, or empty.
wxString download( wxWindow* aParent, const RELEASE& aRelease, wxString& aError )
{
    wxFileName folder( wxFileName::GetTempDir(), wxEmptyString );
    folder.AppendDir( wxS( "KiStudio-update" ) );

    if( !folder.DirExists() && !folder.Mkdir( wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL ) )
    {
        aError = _( "No folder for the download could be made." );
        return wxEmptyString;
    }

    const wxString path = wxFileName( folder.GetPath(), aRelease.assetName ).GetFullPath();

    {
        std::ofstream file( path.fn_str(), std::ios::binary | std::ios::trunc );

        if( !file )
        {
            aError = wxString::Format( _( "%s could not be written." ), path );
            return wxEmptyString;
        }

        wxProgressDialog progress( _( "KiStudio Update" ),
                                   wxString::Format( _( "Downloading %s" ), aRelease.assetName ),
                                   1000, aParent,
                                   wxPD_APP_MODAL | wxPD_AUTO_HIDE | wxPD_CAN_ABORT
                                           | wxPD_ELAPSED_TIME | wxPD_REMAINING_TIME );
        bool cancelled = false;

        KICAD_CURL_EASY curl;
        curl.SetUserAgent( std::string( "KiStudio/" ) + KISTUDIO_VERSION );
        curl.SetURL( aRelease.assetUrl );
        curl.SetFollowRedirects( true );
        curl.SetOutputStream( &file );
        curl.SetConnectTimeout( 20 );
        curl.SetStallTimeout( 1024, 60 );
        curl.SetTransferCallback(
                [&]( size_t aTotal, size_t aNow, size_t, size_t ) -> int
                {
                    const long long total = aTotal > 0 ? (long long) aTotal : aRelease.assetSize;
                    const int       value = total > 0 ? (int) std::min<long long>( 999, aNow * 1000 / total ) : 0;
                    const wxString  text = total > 0
                            ? wxString::Format( _( "Downloading %s: %.1f of %.1f MB" ), aRelease.assetName,
                                                aNow / 1e6, total / 1e6 )
                            : wxString::Format( _( "Downloading %s: %.1f MB" ), aRelease.assetName, aNow / 1e6 );

                    if( !progress.Update( value, text ) )
                    {
                        cancelled = true;
                        return 1;
                    }

                    return 0;
                },
                250000 );

        const int code = curl.Perform();
        const int status = curl.GetResponseStatusCode();

        file.close();

        if( cancelled )
        {
            wxRemoveFile( path );
            aError = _( "The download was cancelled." );
            return wxEmptyString;
        }

        if( code != CURLE_OK || status != 200 )
        {
            wxRemoveFile( path );
            aError = wxString::Format( _( "The download failed (%s)." ),
                                       code != CURLE_OK ? wxString::FromUTF8( curl.GetErrorText( code ) )
                                                        : wxString::Format( wxS( "HTTP %d" ), status ) );
            return wxEmptyString;
        }
    }

    // The file is the one GitHub has: its size, and its SHA-256 when GitHub gives one.
    if( aRelease.assetSize > 0 && wxFileName::GetSize( path ) != wxULongLong( (wxULongLong_t) aRelease.assetSize ) )
    {
        wxRemoveFile( path );
        aError = _( "The downloaded file does not have the size GitHub gives for it." );
        return wxEmptyString;
    }

    if( !aRelease.sha256.empty() )
    {
        std::ifstream              input( path.fn_str(), std::ios::binary );
        std::vector<unsigned char> hash( picosha2::k_digest_size );

        picosha2::hash256( input, hash.begin(), hash.end() );

        if( picosha2::bytes_to_hex_string( hash.begin(), hash.end() ) != aRelease.sha256 )
        {
            wxRemoveFile( path );
            aError = _( "The downloaded file is not the one GitHub lists (its SHA-256 differs)." );
            return wxEmptyString;
        }
    }

    return path;
}


#ifdef __WXMSW__
/**
 * Run the installer once this program has ended: a small PowerShell command, started now,
 * waits for this process and then starts setup (which asks Windows for administrator
 * rights when KiStudio is installed for all users).  With aRelaunch, setup starts KiStudio
 * again when it is done.
 */
bool installAfterExit( const wxString& aSetup, bool aRelaunch, wxString& aError )
{
    wxString setup = aSetup;
    setup.Replace( wxS( "'" ), wxS( "''" ) );

    const wxString script = wxString::Format(
            wxS( "Wait-Process -Id %lu -ErrorAction SilentlyContinue; "
                 "Start-Process -FilePath '%s' -ArgumentList '/SILENT','/CLOSEAPPLICATIONS','/RELAUNCH=%d'" ),
            (unsigned long) ::GetCurrentProcessId(), setup, aRelaunch ? 1 : 0 );

    wxString command = wxS( "powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass "
                            "-WindowStyle Hidden -Command \"" ) + script + wxS( "\"" );

    STARTUPINFOW        startup = {};
    PROCESS_INFORMATION process = {};
    startup.cb = sizeof( startup );

    std::wstring line = command.ToStdWstring();

    // Out of any job KiStudio was started in (the command shims put it in one that ends
    // with it), so that it outlives KiStudio.
    DWORD flags = CREATE_NO_WINDOW | CREATE_BREAKAWAY_FROM_JOB;

    BOOL started = ::CreateProcessW( nullptr, line.data(), nullptr, nullptr, FALSE, flags, nullptr,
                                     nullptr, &startup, &process );

    if( !started )
    {
        line = command.ToStdWstring();
        started = ::CreateProcessW( nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                                    nullptr, nullptr, &startup, &process );
    }

    if( !started )
    {
        aError = _( "The installer could not be scheduled." );
        return false;
    }

    ::CloseHandle( process.hThread );
    ::CloseHandle( process.hProcess );
    return true;
}
#endif


/// The update dialog.
class UPDATE_DIALOG : public wxDialog
{
public:
    UPDATE_DIALOG( wxWindow* aParent, const RELEASE& aRelease ) :
            wxDialog( aParent, wxID_ANY, _( "KiStudio Update" ), wxDefaultPosition, wxDefaultSize,
                      wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
            m_release( aRelease )
    {
        const bool newer = m_release.found && isNewer( m_release.version, KISTUDIO_VERSION );

        wxString headline;

        if( !m_release.found )
            headline = m_release.error;
        else if( newer )
            headline = wxString::Format( _( "KiStudio %s is available.  This is KiStudio %s." ),
                                         m_release.version, KISTUDIO_VERSION );
        else
            headline = wxString::Format( _( "This is the latest KiStudio (%s)." ), KISTUDIO_VERSION );

        wxStaticText* title = new wxStaticText( this, wxID_ANY, headline );
        title->SetFont( title->GetFont().Bold() );

        wxBoxSizer* sizer = new wxBoxSizer( wxVERTICAL );
        sizer->Add( title, 0, wxALL, FromDIP( 12 ) );

        if( m_release.found )
        {
            wxString notes = m_release.notes;

            if( notes.IsEmpty() )
                notes = _( "The release notes are on the release's page." );

            wxTextCtrl* text = new wxTextCtrl( this, wxID_ANY,
                                               wxString::Format( wxS( "%s\n\n%s" ), m_release.title, notes ),
                                               wxDefaultPosition, FromDIP( wxSize( 560, 300 ) ),
                                               wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2 );
            sizer->Add( text, 1, wxEXPAND | wxLEFT | wxRIGHT, FromDIP( 12 ) );
        }

        m_checkAtStart = new wxCheckBox( this, wxID_ANY,
                                         _( "Look for a newer KiStudio when it starts (once a day)" ) );
        m_checkAtStart->SetValue( loadSettings().checkAtStart );
        sizer->Add( m_checkAtStart, 0, wxALL, FromDIP( 12 ) );

        wxBoxSizer* buttons = new wxBoxSizer( wxHORIZONTAL );

        if( newer )
        {
#ifdef __WXMSW__
            if( !m_release.assetUrl.empty() )
            {
                wxButton* install = new wxButton( this, wxID_ANY, _( "Download and Install" ) );
                install->SetDefault();
                install->Bind( wxEVT_BUTTON, &UPDATE_DIALOG::onInstall, this );
                buttons->Add( install, 0, wxRIGHT, FromDIP( 6 ) );
            }
#endif
            wxButton* skip = new wxButton( this, wxID_ANY, _( "Skip This Version" ) );
            skip->Bind( wxEVT_BUTTON,
                        [this]( wxCommandEvent& )
                        {
                            UPDATE_SETTINGS settings = loadSettings();
                            settings.skipped = m_release.version;
                            saveSettings( settings );
                            EndModal( wxID_CANCEL );
                        } );
            buttons->Add( skip, 0, wxRIGHT, FromDIP( 6 ) );
        }

        wxButton* page = new wxButton( this, wxID_ANY, _( "Release Page" ) );
        page->Bind( wxEVT_BUTTON,
                    [this]( wxCommandEvent& )
                    {
                        wxLaunchDefaultBrowser( m_release.page.IsEmpty() ? releasesPage() : m_release.page );
                    } );
        buttons->Add( page, 0, wxRIGHT, FromDIP( 6 ) );

        buttons->AddStretchSpacer();
        buttons->Add( new wxButton( this, wxID_CANCEL, _( "Close" ) ), 0 );

        sizer->Add( buttons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP( 12 ) );
        SetSizerAndFit( sizer );
        CentreOnParent();
    }

    ~UPDATE_DIALOG() override
    {
        UPDATE_SETTINGS settings = loadSettings();

        if( settings.checkAtStart != m_checkAtStart->GetValue() )
        {
            settings.checkAtStart = m_checkAtStart->GetValue();
            saveSettings( settings );
        }
    }

private:
    void onInstall( wxCommandEvent& aEvent )
    {
#ifdef __WXMSW__
        wxString error;
        wxString setup = download( this, m_release, error );

        if( setup.IsEmpty() )
        {
            wxMessageBox( error, _( "KiStudio Update" ), wxOK | wxICON_WARNING, this );
            return;
        }

        wxMessageDialog ask( this,
                             wxString::Format( _( "KiStudio %s is downloaded and checked.\n\n"
                                                  "KiStudio closes to install it (you are asked about "
                                                  "anything unsaved) and starts again when it is done.  "
                                                  "Windows may ask for permission to install." ),
                                               m_release.version ),
                             _( "KiStudio Update" ), wxYES_NO | wxCANCEL | wxICON_INFORMATION );
        ask.SetYesNoCancelLabels( _( "Install Now" ), _( "When KiStudio Closes" ), _( "Cancel" ) );

        const int answer = ask.ShowModal();

        if( answer == wxID_CANCEL )
            return;

        const bool now = answer == wxID_YES;

        if( !installAfterExit( setup, now, error ) )
        {
            wxMessageBox( error, _( "KiStudio Update" ), wxOK | wxICON_WARNING, this );
            return;
        }

        EndModal( wxID_OK );

        if( now )
        {
            // The workspace window is closed as by its close button: KiCad asks about
            // anything unsaved.  If the closing is cancelled, the update waits for the end.
            if( wxTopLevelWindow* frame = dynamic_cast<wxTopLevelWindow*>( wxGetTopLevelParent( GetParent() ) ) )
                EMBED::RequestClose( frame );
        }
#endif
    }

    RELEASE     m_release;
    wxCheckBox* m_checkAtStart;
};


/// The window the background look reports to (the project manager).
wxWeakRef<wxWindow> g_reportTo;


/// Not over another dialog or while KiCad is busy; tried again a little later then.
void offerWhenIdle( RELEASE aRelease, int aTries )
{
    wxWindow*        parent = g_reportTo.get();
    wxEventLoopBase* loop = wxEventLoopBase::GetActive();

    if( !parent || !PgmOrNull() || Pgm().m_Quitting )
        return;

    if( !loop || !loop->IsMain() || loop->IsYielding() )
    {
        if( aTries > 0 )
        {
            wxTimer* timer = new wxTimer();
            timer->Bind( wxEVT_TIMER,
                         [timer, aRelease, aTries]( wxTimerEvent& )
                         {
                             timer->Stop();
                             wxTheApp->CallAfter( [timer]() { delete timer; } );
                             offerWhenIdle( aRelease, aTries - 1 );
                         } );
            timer->StartOnce( 30000 );
        }

        return;
    }

    wxWindow* front = wxGetTopLevelParent( parent );
    UPDATE_DIALOG dialog( front ? front : parent, aRelease );
    dialog.ShowModal();
}


/// What the look in the background found, on the main thread.
void backgroundResult( const RELEASE& aRelease )
{
    if( !PgmOrNull() || Pgm().m_Quitting )
        return;

    UPDATE_SETTINGS settings = loadSettings();
    settings.lastCheck = (long) wxDateTime::Now().GetTicks();

    if( aRelease.found )
        settings.latest = aRelease.version;

    saveSettings( settings );

    if( !aRelease.found || !isNewer( aRelease.version, KISTUDIO_VERSION ) )
    {
        withdraw();
        return;
    }

    announce( aRelease );

    // The dialog comes once for each release, unless the user has skipped it.
    if( aRelease.version != settings.skipped )
        offerWhenIdle( aRelease, 20 );
}
} // namespace


wxString KISTUDIO::AvailableUpdate()
{
    wxString version;

    if( wxGetEnv( AVAILABLE_VARIABLE, &version ) && isNewer( version, KISTUDIO_VERSION ) )
        return version;

    return wxEmptyString;
}


void KISTUDIO::CheckForUpdatesLater( wxWindow* aParent )
{
    static bool started = false;

    if( started || !aParent )
        return;

    started = true;
    g_reportTo = aParent;

    UPDATE_SETTINGS settings = loadSettings();

    if( !settings.checkAtStart )
        return;

    const long now = (long) wxDateTime::Now().GetTicks();

    // Looked recently: what was found then is still announced, without asking GitHub.
    if( now - settings.lastCheck < LOOK_INTERVAL_S )
    {
        if( isNewer( settings.latest, KISTUDIO_VERSION ) )
        {
            RELEASE known;
            known.found = true;
            known.version = settings.latest;
            known.page = releasesPage();
            announce( known );
        }

        return;
    }

    std::thread(
            []()
            {
                std::this_thread::sleep_for( std::chrono::seconds( FIRST_LOOK_DELAY_S ) );

                RELEASE release = latestRelease();

                if( wxTheApp )
                    wxTheApp->CallAfter( [release]() { backgroundResult( release ); } );
            } )
            .detach();
}


void KISTUDIO::ShowUpdates( wxWindow* aParent )
{
    RELEASE release;

    {
        wxBusyCursor busy;
        release = latestRelease();
    }

    if( release.found )
    {
        UPDATE_SETTINGS settings = loadSettings();
        settings.lastCheck = (long) wxDateTime::Now().GetTicks();
        settings.latest = release.version;
        saveSettings( settings );

        if( isNewer( release.version, KISTUDIO_VERSION ) )
            announce( release );
        else
            withdraw();
    }

    UPDATE_DIALOG dialog( aParent, release );
    dialog.ShowModal();
}
