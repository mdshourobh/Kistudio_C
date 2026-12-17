/*
 * KiStudio shell for KiCad: command shims for Windows.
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

/*
 * A shim is a small program in <install>\cmd that starts the program of the same name in
 * <install>\bin with the same arguments, waits for it and returns its exit code.
 *
 * The folder with the shims is what goes on the PATH, so that "kicad", "kicad-cli" and the
 * other KiCad commands are found by scripts and agents, without putting bin\ itself there:
 * bin\ also holds python.exe and several hundred libraries, which are not meant for the
 * rest of the system.
 *
 * It uses the Windows API only and is linked without the C run-time library, so that it
 * needs nothing beside itself.  It is built twice: as a console program for the command
 * line tools, and as a window program (no console window appears) for the editors.
 */

#include <windows.h>

static void fail( const wchar_t* aMessage, const wchar_t* aPath )
{
    HANDLE  output = GetStdHandle( STD_ERROR_HANDLE );
    DWORD   written = 0;
    wchar_t text[1024];

    wsprintfW( text, L"%s: %.800s\r\n", aMessage, aPath );

    if( output && output != INVALID_HANDLE_VALUE )
        WriteConsoleW( output, text, lstrlenW( text ), &written, NULL );

    ExitProcess( 127 );
}


/* The command line without its first word, which is the name the shim was called by. */
static const wchar_t* argumentsOf( const wchar_t* aCommandLine )
{
    const wchar_t* at = aCommandLine;

    if( *at == L'"' )
    {
        for( ++at; *at && *at != L'"'; ++at )
            ;

        if( *at == L'"' )
            ++at;
    }
    else
    {
        while( *at && *at != L' ' && *at != L'\t' )
            ++at;
    }

    while( *at == L' ' || *at == L'\t' )
        ++at;

    return at;
}


void ShimMain( void )
{
    static wchar_t own[32768];
    static wchar_t target[32768];
    static wchar_t command[32768];

    DWORD length = GetModuleFileNameW( NULL, own, 32767 );

    if( length == 0 || length >= 32767 )
        ExitProcess( 127 );

    /* <install>\cmd\name.exe -> <install>\bin\name.exe */
    wchar_t* name = own + length;

    while( name > own && name[-1] != L'\\' && name[-1] != L'/' )
        --name;

    wchar_t* folder = name > own ? name - 1 : own;

    while( folder > own && folder[-1] != L'\\' && folder[-1] != L'/' )
        --folder;

    lstrcpynW( target, own, (int) ( folder - own ) + 1 );
    lstrcatW( target, L"bin\\" );
    lstrcatW( target, name );

    if( GetFileAttributesW( target ) == INVALID_FILE_ATTRIBUTES )
        fail( L"KiStudio: program not found", target );

    const wchar_t* arguments = argumentsOf( GetCommandLineW() );

    if( lstrlenW( target ) + lstrlenW( arguments ) + 4 >= 32767 )
        fail( L"KiStudio: command line too long for", target );

    lstrcpyW( command, L"\"" );
    lstrcatW( command, target );
    lstrcatW( command, L"\"" );

    if( *arguments )
    {
        lstrcatW( command, L" " );
        lstrcatW( command, arguments );
    }

    /* The program ends with the shim: whoever stops the one stops the other. */
    HANDLE job = CreateJobObjectW( NULL, NULL );

    if( job )
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;

        ZeroMemory( &limits, sizeof( limits ) );
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
                                                  | JOB_OBJECT_LIMIT_BREAKAWAY_OK;
        SetInformationJobObject( job, JobObjectExtendedLimitInformation, &limits, sizeof( limits ) );
    }

    /* Ctrl+C is for the program, which shares the console; the shim waits for it. */
    SetConsoleCtrlHandler( NULL, TRUE );

    STARTUPINFOW        startup;
    PROCESS_INFORMATION process;

    GetStartupInfoW( &startup );
    ZeroMemory( &process, sizeof( process ) );

    if( !CreateProcessW( target, command, NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, NULL,
                         &startup, &process ) )
    {
        fail( L"KiStudio: could not start", target );
    }

    if( job )
        AssignProcessToJobObject( job, process.hProcess );

    ResumeThread( process.hThread );
    WaitForSingleObject( process.hProcess, INFINITE );

    DWORD code = 0;

    GetExitCodeProcess( process.hProcess, &code );
    ExitProcess( code );
}
