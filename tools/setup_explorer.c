/*
 * setup_explorer.c -- standalone installer for the custom explorer.exe.
 *
 * This is a PLAIN Windows console program -- it is NOT part of the Wine
 * source tree and does not need Wine's build system at all. It only
 * copies files around on the C: (and Z:) drives, which needs nothing
 * Wine-specific. Build it with a bare mingw-w64 cross compiler (see
 * build_setup_explorer.yml), which takes seconds, not the 20-60 minutes
 * the full Wine build takes.
 *
 * What it does, in order:
 *   1. Finds explorer_i386.exe / explorer_x86_64.exe next to itself.
 *   2. Stops every currently running explorer.exe process (so the files
 *      underneath can actually be overwritten).
 *   3. Backs up (once) and replaces explorer.exe at the fixed Windows
 *      locations.
 *   4. Recursively searches Z:\opt\wine\lib for any other explorer.exe
 *      (handles either lib\i386-windows or lib\wine\i386-windows style
 *      layouts, whichever this install actually uses) and replaces those
 *      too, by architecture.
 *
 * Every step is wrapped so a missing file/dir/permission failure prints a
 * warning and moves on, rather than crashing.
 */

#include <windows.h>
#include <tlhelp32.h>
#include <wchar.h>
#include <stdio.h>

#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))

static void pause_exit( int code )
{
    wprintf( L"\nPress Enter to exit..." );
    fflush( stdout );
    getchar();
    ExitProcess( code );
}

static BOOL file_exists( const WCHAR *path )
{
    DWORD attr = GetFileAttributesW( path );
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL dir_exists( const WCHAR *path )
{
    DWORD attr = GetFileAttributesW( path );
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

static void kill_running_explorer(void)
{
    HANDLE snap;
    PROCESSENTRY32W pe;
    int killed = 0;

    snap = CreateToolhelp32Snapshot( TH32CS_SNAPPROCESS, 0 );
    if (snap == INVALID_HANDLE_VALUE)
    {
        wprintf( L"[WARN] could not list running processes (error %lu)\n", GetLastError() );
        return;
    }

    pe.dwSize = sizeof(pe);
    if (Process32FirstW( snap, &pe ))
    {
        do
        {
            if (_wcsicmp( pe.szExeFile, L"explorer.exe" ) == 0)
            {
                HANDLE proc = OpenProcess( PROCESS_TERMINATE, FALSE, pe.th32ProcessID );
                if (proc)
                {
                    TerminateProcess( proc, 0 );
                    CloseHandle( proc );
                    killed++;
                }
            }
        }
        while (Process32NextW( snap, &pe ));
    }
    CloseHandle( snap );

    wprintf( L"Stopped %d running explorer.exe process(es).\n", killed );
    if (killed) Sleep( 1500 );  /* give the file handle a moment to release */
}

static void replace_one( const WCHAR *target, const WCHAR *source )
{
    WCHAR backup[MAX_PATH * 2];
    WCHAR dir[MAX_PATH];
    WCHAR *slash;

    wcsncpy( dir, target, ARRAY_SIZE(dir) - 1 );
    dir[ARRAY_SIZE(dir) - 1] = 0;
    slash = wcsrchr( dir, L'\\' );
    if (slash) *slash = 0; else dir[0] = 0;

    if (dir[0] && !dir_exists( dir ))
    {
        wprintf( L"[SKIP] directory not found: %s\n", dir );
        return;
    }

    if (file_exists( target ))
    {
        swprintf( backup, ARRAY_SIZE(backup), L"%s.orig", target );
        if (!file_exists( backup ))
        {
            if (CopyFileW( target, backup, FALSE ))
                wprintf( L"[BACKUP] %s -> %s\n", target, backup );
            else
                wprintf( L"[WARN] could not back up %s (error %lu)\n", target, GetLastError() );
        }
    }

    if (CopyFileW( source, target, FALSE ))
        wprintf( L"[OK] %s\n", target );
    else
        wprintf( L"[ERROR] failed to copy to %s (error %lu)\n", target, GetLastError() );
}

/* recursively finds every file literally named explorer.exe under root,
 * and replaces each with src32 or src64 depending on whether its path
 * contains "i386" or "x86_64" */
static void scan_and_replace( const WCHAR *root, const WCHAR *src32, const WCHAR *src64 )
{
    WCHAR pattern[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;

    swprintf( pattern, ARRAY_SIZE(pattern), L"%s\\*", root );
    h = FindFirstFileW( pattern, &fd );
    if (h == INVALID_HANDLE_VALUE) return;

    do
    {
        WCHAR path[MAX_PATH];

        if (wcscmp( fd.cFileName, L"." ) == 0 || wcscmp( fd.cFileName, L".." ) == 0) continue;

        swprintf( path, ARRAY_SIZE(path), L"%s\\%s", root, fd.cFileName );

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            scan_and_replace( path, src32, src64 );
        }
        else if (_wcsicmp( fd.cFileName, L"explorer.exe" ) == 0)
        {
            if (wcsstr( path, L"i386" )) replace_one( path, src32 );
            else if (wcsstr( path, L"x86_64" )) replace_one( path, src64 );
        }
    }
    while (FindNextFileW( h, &fd ));

    FindClose( h );
}

int wmain(void)
{
    WCHAR self_path[MAX_PATH];
    WCHAR self_dir[MAX_PATH];
    WCHAR src32[MAX_PATH], src64[MAX_PATH];
    WCHAR *slash;

    wprintf( L"Custom explorer.exe installer\n==============================\n\n" );

    if (!GetModuleFileNameW( NULL, self_path, ARRAY_SIZE(self_path) ))
    {
        wprintf( L"[ERROR] could not determine my own path.\n" );
        pause_exit( 1 );
    }

    wcsncpy( self_dir, self_path, ARRAY_SIZE(self_dir) - 1 );
    self_dir[ARRAY_SIZE(self_dir) - 1] = 0;
    slash = wcsrchr( self_dir, L'\\' );
    if (slash) *(slash + 1) = 0;

    swprintf( src32, ARRAY_SIZE(src32), L"%sexplorer_i386.exe", self_dir );
    swprintf( src64, ARRAY_SIZE(src64), L"%sexplorer_x86_64.exe", self_dir );

    if (!file_exists( src32 ))
    {
        wprintf( L"[ERROR] missing %s\n", src32 );
        wprintf( L"Put explorer_i386.exe and explorer_x86_64.exe next to this .exe first.\n" );
        pause_exit( 1 );
    }
    if (!file_exists( src64 ))
    {
        wprintf( L"[ERROR] missing %s\n", src64 );
        wprintf( L"Put explorer_i386.exe and explorer_x86_64.exe next to this .exe first.\n" );
        pause_exit( 1 );
    }

    wprintf( L"Stopping explorer.exe...\n" );
    kill_running_explorer();

    wprintf( L"\n=== Fixed Windows locations ===\n" );
    replace_one( L"C:\\windows\\explorer.exe", src64 );
    replace_one( L"C:\\windows\\system32\\explorer.exe", src64 );
    replace_one( L"C:\\windows\\syswow64\\explorer.exe", src32 );

    wprintf( L"\n=== Searching Z:\\opt\\wine\\lib ===\n" );
    if (dir_exists( L"Z:\\opt\\wine\\lib" ))
        scan_and_replace( L"Z:\\opt\\wine\\lib", src32, src64 );
    else
        wprintf( L"[WARN] Z:\\opt\\wine\\lib not found on this system -- skipping.\n" );

    wprintf( L"\nDone. Review any [WARN]/[ERROR] lines above.\n" );
    wprintf( L"If the taskbar didn't come back on its own, restart the Winlator\n" );
    wprintf( L"container/session now.\n" );

    pause_exit( 0 );
    return 0;
}
