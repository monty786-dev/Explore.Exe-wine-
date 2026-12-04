/*
 * Windows 10 style Start panel:
 *   - vertical power bar on one side (menu/expand, user, documents, pictures,
 *     settings, power),
 *   - search box that filters the app list (Enter runs the first match, or the
 *     typed text if nothing matches),
 *   - alphabetical app list built from the Start Menu folders (.lnk files, with
 *     their own icons),
 *   - pinned tiles (medium / wide) saved in the registry.
 *
 * When the taskbar is on the right edge the whole panel is mirrored.
 * If anything goes wrong while creating the panel, show_start_panel() returns
 * FALSE and startmenu.c falls back to the classic popup menu.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <wine/debug.h>

#include "explorer_private.h"
#include "resource.h"

WINE_DEFAULT_DEBUG_CHANNEL(explorer);

#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif
#ifndef GET_WHEEL_DELTA_WPARAM
#define GET_WHEEL_DELTA_WPARAM(w) ((short)HIWORD(w))
#endif
#ifndef WHEEL_DELTA
#define WHEEL_DELTA 120
#endif

#define ID_SEARCH_EDIT   1
#define TIMER_WATCH      1
#define WATCH_MS         100
#define SHOW_GRACE_MS    800

struct app_entry
{
    WCHAR name[96];
    WCHAR path[MAX_PATH];
    HICON icon;
    BOOL  icon_loaded;
};

struct row
{
    BOOL  header;
    int   index;           /* entry index (apps) */
    WCHAR letter;          /* headers */
};

enum { BAR_MENU, BAR_USER, BAR_DOCS, BAR_PICS, BAR_SETTINGS, BAR_POWER, BAR_COUNT };

static HWND panel, edit;
static WNDPROC edit_orig;
static HFONT font_ui, font_small, font_head, font_title;
static HBRUSH box_brush;
static struct ui_canvas cv;

static struct app_entry *entries;
static int n_entries, cap_entries;
static struct row *rows;
static int n_rows;
static DWORD last_scan, show_tick;

static HICON tile_icons[TB_MAX_TILES];
static BOOL  tile_loaded[TB_MAX_TILES];
static COLORREF tile_colors[TB_MAX_TILES];
static RECT tile_rc[TB_MAX_TILES];
static int tiles_total_h;

static int panel_w, panel_h, ncols;
static RECT r_search, r_list, r_tiles;
static int list_scroll, tile_scroll;
static int hot_row = -1, sel_row = -1, hot_tile = -1, hot_bar = -1;
static BOOL bar_expanded, menu_open, tracking, sb_dragging;
static int sb_grab;
static WCHAR filter[128];

/* ------------------------------------------------------------------ */
/* metrics / colours                                                    */
/* ------------------------------------------------------------------ */

#define S(x) ui_scale( x )

static BOOL mirrored(void)
{
    return tb_cfg.edge == TB_EDGE_RIGHT;
}

static void mirror_rect( RECT *rc )
{
    int l = panel_w - rc->right, r = panel_w - rc->left;

    rc->left = l;
    rc->right = r;
}

static COLORREF panel_bg(void)
{
    COLORREF base = tb_base_color();

    return ui_blend( base, ui_luma( base ) > 150 ? RGB(255,255,255) : RGB(0,0,0), 14 );
}

static COLORREF box_bg(void)
{
    return ui_luma( tb_base_color() ) > 150 ? RGB(255,255,255) : RGB(238,238,238);
}

static int bar_width(void)
{
    return bar_expanded ? S( 240 ) : S( 48 );
}

static void get_bar_rect( RECT *rc )
{
    SetRect( rc, 0, 0, bar_width(), panel_h );
    if (mirrored()) mirror_rect( rc );
}

static void get_bar_item_rect( int idx, RECT *rc )
{
    RECT bar;
    int item_h = S( 48 ), y;

    get_bar_rect( &bar );
    if (idx == BAR_MENU) y = S( 8 );
    else y = panel_h - (BAR_COUNT - idx) * item_h;
    SetRect( rc, bar.left, y, bar.right, y + item_h );
}

static int bar_glyph( int idx )
{
    switch (idx)
    {
    case BAR_MENU:     return GLYPH_MENU;
    case BAR_USER:     return GLYPH_USER;
    case BAR_DOCS:     return GLYPH_DOC;
    case BAR_PICS:     return GLYPH_PICTURE;
    case BAR_SETTINGS: return GLYPH_GEAR;
    default:           return GLYPH_POWER;
    }
}

static const WCHAR *bar_label( int idx )
{
    switch (idx)
    {
    case BAR_MENU:     return L"START";
    case BAR_USER:     return L"User folder";
    case BAR_DOCS:     return L"Documents";
    case BAR_PICS:     return L"Pictures";
    case BAR_SETTINGS: return L"Settings";
    default:           return L"Power";
    }
}

/* ------------------------------------------------------------------ */
/* app list                                                             */
/* ------------------------------------------------------------------ */

static void free_entries(void)
{
    int i;

    for (i = 0; i < n_entries; i++)
        if (entries[i].icon) DestroyIcon( entries[i].icon );
    free( entries );
    entries = NULL;
    n_entries = cap_entries = 0;
}

static void add_entry( const WCHAR *name, const WCHAR *path )
{
    int i;

    for (i = 0; i < n_entries; i++)
        if (!lstrcmpiW( entries[i].name, name )) return;      /* user + common duplicates */

    if (n_entries == cap_entries)
    {
        int cap = cap_entries ? cap_entries * 2 : 64;
        struct app_entry *tmp = realloc( entries, cap * sizeof(*tmp) );

        if (!tmp) return;
        entries = tmp;
        cap_entries = cap;
    }
    memset( &entries[n_entries], 0, sizeof(entries[0]) );
    lstrcpynW( entries[n_entries].name, name, ARRAY_SIZE(entries[0].name) );
    lstrcpynW( entries[n_entries].path, path, MAX_PATH );
    n_entries++;
}

static void scan_dir( const WCHAR *dir, int depth )
{
    WIN32_FIND_DATAW fd;
    WCHAR pattern[MAX_PATH];
    HANDLE h;

    if (lstrlenW( dir ) + 3 >= MAX_PATH) return;
    lstrcpyW( pattern, dir );
    lstrcatW( pattern, L"\\*" );
    if ((h = FindFirstFileW( pattern, &fd )) == INVALID_HANDLE_VALUE) return;

    do
    {
        WCHAR full[MAX_PATH], name[96];
        const WCHAR *dot;
        int len;

        if (fd.cFileName[0] == '.' && (!fd.cFileName[1] || (fd.cFileName[1] == '.' && !fd.cFileName[2])))
            continue;
        if (lstrlenW( dir ) + 1 + lstrlenW( fd.cFileName ) >= MAX_PATH) continue;
        lstrcpyW( full, dir );
        lstrcatW( full, L"\\" );
        lstrcatW( full, fd.cFileName );

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (depth < 4) scan_dir( full, depth + 1 );
            continue;
        }
        dot = wcsrchr( fd.cFileName, '.' );
        if (!dot || lstrcmpiW( dot, L".lnk" )) continue;

        len = (int)(dot - fd.cFileName);
        if (len >= (int)ARRAY_SIZE(name)) len = ARRAY_SIZE(name) - 1;
        memcpy( name, fd.cFileName, len * sizeof(WCHAR) );
        name[len] = 0;
        if (StrStrIW( name, L"uninstall" )) continue;
        add_entry( name, full );
    }
    while (FindNextFileW( h, &fd ));
    FindClose( h );
}

static void add_builtin( const WCHAR *name, const WCHAR *exe )
{
    WCHAR path[MAX_PATH];

    if (!ExpandEnvironmentStringsW( exe, path, ARRAY_SIZE(path) )) return;
    if (GetFileAttributesW( path ) == INVALID_FILE_ATTRIBUTES) return;
    add_entry( name, path );
}

static int cmp_entries( const void *a, const void *b )
{
    return lstrcmpiW( ((const struct app_entry *)a)->name, ((const struct app_entry *)b)->name );
}

static void scan_start_menu(void)
{
    WCHAR path[MAX_PATH], self[MAX_PATH];

    free_entries();

    if (SUCCEEDED( SHGetFolderPathW( NULL, CSIDL_PROGRAMS, NULL, 0, path ))) scan_dir( path, 0 );
    if (SUCCEEDED( SHGetFolderPathW( NULL, CSIDL_COMMON_PROGRAMS, NULL, 0, path ))) scan_dir( path, 0 );

    if (GetModuleFileNameW( NULL, self, ARRAY_SIZE(self) )) add_entry( L"File Explorer", self );
    add_builtin( L"Control Panel",      L"%SystemRoot%\\system32\\control.exe" );
    add_builtin( L"Notepad",            L"%SystemRoot%\\system32\\notepad.exe" );
    add_builtin( L"WordPad",            L"%SystemRoot%\\system32\\wordpad.exe" );
    add_builtin( L"Command Prompt",     L"%SystemRoot%\\system32\\cmd.exe" );
    add_builtin( L"Registry Editor",    L"%SystemRoot%\\regedit.exe" );
    add_builtin( L"Registry Editor",    L"%SystemRoot%\\system32\\regedit.exe" );
    add_builtin( L"Task Manager",       L"%SystemRoot%\\system32\\taskmgr.exe" );
    add_builtin( L"Wine Configuration", L"%SystemRoot%\\system32\\winecfg.exe" );
    add_builtin( L"Uninstaller",        L"%SystemRoot%\\system32\\uninstaller.exe" );

    if (n_entries > 1) qsort( entries, n_entries, sizeof(entries[0]), cmp_entries );
    last_scan = GetTickCount();
}

static HICON entry_icon( int i )
{
    if (!entries[i].icon_loaded)
    {
        entries[i].icon = ui_file_icon( entries[i].path, TRUE );
        entries[i].icon_loaded = TRUE;
    }
    return entries[i].icon;
}

static WCHAR entry_letter( const WCHAR *name )
{
    WCHAR c = name[0];

    if (c >= 'a' && c <= 'z') c -= 32;
    return (c >= 'A' && c <= 'Z') ? c : '#';
}

static void rebuild_rows(void)
{
    int i;
    WCHAR last = 0;

    free( rows );
    rows = malloc( (size_t)(n_entries * 2 + 2) * sizeof(*rows) );
    n_rows = 0;
    list_scroll = 0;
    hot_row = -1;
    if (!rows) return;

    for (i = 0; i < n_entries; i++)
    {
        if (filter[0])
        {
            if (!StrStrIW( entries[i].name, filter )) continue;
        }
        else
        {
            WCHAR letter = entry_letter( entries[i].name );

            if (letter != last)
            {
                rows[n_rows].header = TRUE;
                rows[n_rows].index = i;
                rows[n_rows].letter = letter;
                n_rows++;
                last = letter;
            }
        }
        rows[n_rows].header = FALSE;
        rows[n_rows].index = i;
        rows[n_rows].letter = 0;
        n_rows++;
    }

    sel_row = -1;
    for (i = 0; i < n_rows; i++)
        if (!rows[i].header) { sel_row = filter[0] ? i : -1; break; }
}

static int row_height( int r )
{
    return rows[r].header ? S( 30 ) : S( 40 );
}

static int list_content_height(void)
{
    int r, h = 0;

    for (r = 0; r < n_rows; r++) h += row_height( r );
    return h;
}

static int list_max_scroll(void)
{
    return max( 0, list_content_height() - (r_list.bottom - r_list.top) );
}

static void clamp_list_scroll(void)
{
    list_scroll = max( 0, min( list_max_scroll(), list_scroll ));
}

static int row_at( int x, int y )
{
    int r, top = r_list.top - list_scroll;

    if (x < r_list.left || x >= r_list.right || y < r_list.top || y >= r_list.bottom) return -1;
    for (r = 0; r < n_rows; r++)
    {
        int h = row_height( r );

        if (y >= top && y < top + h) return rows[r].header ? -1 : r;
        top += h;
    }
    return -1;
}

static void ensure_row_visible( int r )
{
    int top = 0, i;

    if (r < 0 || r >= n_rows) return;
    for (i = 0; i < r; i++) top += row_height( i );
    if (top < list_scroll) list_scroll = top;
    else if (top + row_height( r ) > list_scroll + (r_list.bottom - r_list.top))
        list_scroll = top + row_height( r ) - (r_list.bottom - r_list.top);
    clamp_list_scroll();
}

static void move_selection( int dir )
{
    int r = sel_row;

    do r += dir;
    while (r >= 0 && r < n_rows && rows[r].header);

    if (r < 0 || r >= n_rows) return;
    sel_row = r;
    ensure_row_visible( r );
    InvalidateRect( panel, NULL, FALSE );
}

/* ------------------------------------------------------------------ */
/* tiles                                                                */
/* ------------------------------------------------------------------ */

static void free_tile_icons(void)
{
    int i;

    for (i = 0; i < TB_MAX_TILES; i++)
    {
        if (tile_icons[i]) DestroyIcon( tile_icons[i] );
        tile_icons[i] = NULL;
        tile_loaded[i] = FALSE;
    }
}

static HICON tile_icon( int i )
{
    if (!tile_loaded[i])
    {
        tile_icons[i] = ui_file_icon( tb_cfg.tiles[i].path, TRUE );
        tile_loaded[i] = TRUE;
        tile_colors[i] = ui_blend( ui_icon_color( tile_icons[i] ), RGB(0,0,0), 38 );
    }
    return tile_icons[i];
}

static void layout_tiles(void)
{
    int unit = S( 100 ), gap = S( 4 );
    int x0 = r_tiles.left + S( 12 ), y0 = r_tiles.top + S( 44 );
    int col = 0, row = 0, i;

    for (i = 0; i < tb_cfg.tile_count; i++)
    {
        int units = (tb_cfg.tiles[i].size == TILE_WIDE && ncols >= 2) ? 2 : 1;

        if (col + units > ncols) { col = 0; row++; }
        SetRect( &tile_rc[i], x0 + col * unit, y0 + row * unit - tile_scroll,
                 x0 + (col + units) * unit - gap, y0 + (row + 1) * unit - gap - tile_scroll );
        if (mirrored())
        {
            /* reflect inside the tiles area so the first tile is next to the power bar */
            int l = r_tiles.left + r_tiles.right - tile_rc[i].right;
            int r = r_tiles.left + r_tiles.right - tile_rc[i].left;

            tile_rc[i].left = l;
            tile_rc[i].right = r;
        }
        col += units;
    }
    tiles_total_h = (row + (col > 0 ? 1 : 0)) * unit;
}

static int tile_at( int x, int y )
{
    int i;
    POINT pt = { x, y };

    if (!ncols || !PtInRect( &r_tiles, pt )) return -1;
    for (i = 0; i < tb_cfg.tile_count; i++)
        if (PtInRect( &tile_rc[i], pt )) return i;
    return -1;
}

/* ------------------------------------------------------------------ */
/* actions                                                              */
/* ------------------------------------------------------------------ */

static void close_panel(void)
{
    if (!panel) return;
    ShowWindow( panel, SW_HIDE );
    KillTimer( panel, TIMER_WATCH );
    bar_expanded = FALSE;
    if (edit) SetWindowTextW( edit, L"" );
    filter[0] = 0;
}

void hide_start_panel(void)
{
    close_panel();
}

BOOL start_panel_visible(void)
{
    return panel && IsWindowVisible( panel );
}

static void launch( const WCHAR *path )
{
    WCHAR full[MAX_PATH];

    ui_expand_path( path, full, ARRAY_SIZE(full) );
    close_panel();
    ShellExecuteW( NULL, L"open", full, NULL, NULL, SW_SHOWNORMAL );
}

static void launch_text( const WCHAR *text )
{
    WCHAR cmd[256];
    HINSTANCE result;

    lstrcpynW( cmd, text, ARRAY_SIZE(cmd) );
    StrTrimW( cmd, L" \t" );
    if (!cmd[0]) return;
    close_panel();
    result = ShellExecuteW( NULL, L"open", cmd, NULL, NULL, SW_SHOWNORMAL );
    if ((INT_PTR)result <= 32) TRACE( "could not run %s\n", debugstr_w( cmd ));
}

static void open_special_folder( int csidl )
{
    WCHAR path[MAX_PATH];

    if (SUCCEEDED( SHGetFolderPathW( NULL, csidl | CSIDL_FLAG_CREATE, NULL, 0, path )))
    {
        close_panel();
        open_file_manager( path );
    }
}

static void shut_down_prompt(void)
{
    WCHAR prompt[256];

    if (!LoadStringW( NULL, IDS_EXIT_PROMPT, prompt, ARRAY_SIZE(prompt) )) return;
    close_panel();
    if (MessageBoxW( NULL, prompt, L"Wine", MB_YESNO | MB_ICONQUESTION | MB_SYSTEMMODAL ) == IDYES)
        ExitWindows( 0, 0 );
}

static void bar_action( int idx )
{
    switch (idx)
    {
    case BAR_MENU:
        bar_expanded = !bar_expanded;
        InvalidateRect( panel, NULL, FALSE );
        break;
    case BAR_USER:     open_special_folder( CSIDL_PROFILE ); break;
    case BAR_DOCS:     open_special_folder( CSIDL_PERSONAL ); break;
    case BAR_PICS:     open_special_folder( CSIDL_MYPICTURES ); break;
    case BAR_SETTINGS:
        close_panel();
        show_settings_window( NULL, SETTINGS_PAGE_TASKBAR );
        break;
    case BAR_POWER:
    {
        HMENU menu = CreatePopupMenu();
        RECT item;
        POINT pt;
        int cmd;

        get_bar_item_rect( idx, &item );
        pt.x = mirrored() ? item.left : item.right;
        pt.y = item.top;
        ClientToScreen( panel, &pt );
        AppendMenuW( menu, MF_STRING, ID_SP_SHUTDOWN, L"Shut down (exit desktop)" );
        menu_open = TRUE;
        cmd = TrackPopupMenu( menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN |
                              (mirrored() ? TPM_RIGHTALIGN : TPM_LEFTALIGN), pt.x, pt.y + item.bottom - item.top,
                              0, panel, NULL );
        menu_open = FALSE;
        DestroyMenu( menu );
        if (cmd == ID_SP_SHUTDOWN) shut_down_prompt();
        break;
    }
    }
}

static void tiles_changed(void)
{
    free_tile_icons();
    InvalidateRect( panel, NULL, FALSE );
}

static void pin_to_taskbar( const WCHAR *path )
{
    if (tb_pin_add( path )) tb_settings_apply();
}

static void show_row_menu( int r, POINT screen )
{
    HMENU menu = CreatePopupMenu();
    const struct app_entry *e = &entries[rows[r].index];
    int cmd;

    AppendMenuW( menu, MF_STRING, ID_SP_OPEN, L"Open" );
    AppendMenuW( menu, MF_SEPARATOR, 0, NULL );
    AppendMenuW( menu, MF_STRING, ID_SP_PIN_START, L"Pin to Start" );
    AppendMenuW( menu, MF_STRING, ID_SP_PIN_TASKBAR, L"Pin to taskbar" );

    menu_open = TRUE;
    cmd = TrackPopupMenu( menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, panel, NULL );
    menu_open = FALSE;
    DestroyMenu( menu );

    switch (cmd)
    {
    case ID_SP_OPEN:        launch( e->path ); break;
    case ID_SP_PIN_START:   if (tb_tile_add( e->path )) tiles_changed(); break;
    case ID_SP_PIN_TASKBAR: pin_to_taskbar( e->path ); break;
    }
}

static void show_tile_menu( int t, POINT screen )
{
    HMENU menu = CreatePopupMenu();
    WCHAR path[MAX_PATH];
    int cmd;

    lstrcpyW( path, tb_cfg.tiles[t].path );

    AppendMenuW( menu, MF_STRING, ID_SP_OPEN, L"Open" );
    AppendMenuW( menu, MF_SEPARATOR, 0, NULL );
    AppendMenuW( menu, MF_STRING, ID_SP_UNPIN_START, L"Unpin from Start" );
    AppendMenuW( menu, MF_STRING, ID_SP_PIN_TASKBAR, L"Pin to taskbar" );
    AppendMenuW( menu, MF_SEPARATOR, 0, NULL );
    AppendMenuW( menu, MF_STRING | (tb_cfg.tiles[t].size == TILE_MEDIUM ? MF_CHECKED : 0), ID_SP_TILE_MEDIUM, L"Medium tile" );
    AppendMenuW( menu, MF_STRING | (tb_cfg.tiles[t].size == TILE_WIDE ? MF_CHECKED : 0), ID_SP_TILE_WIDE, L"Wide tile" );
    AppendMenuW( menu, MF_SEPARATOR, 0, NULL );
    AppendMenuW( menu, MF_STRING | (t == 0 ? MF_GRAYED : 0), ID_SP_MOVE_EARLIER, L"Move earlier" );
    AppendMenuW( menu, MF_STRING | (t == tb_cfg.tile_count - 1 ? MF_GRAYED : 0), ID_SP_MOVE_LATER, L"Move later" );

    menu_open = TRUE;
    cmd = TrackPopupMenu( menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, panel, NULL );
    menu_open = FALSE;
    DestroyMenu( menu );

    switch (cmd)
    {
    case ID_SP_OPEN:          launch( path ); return;
    case ID_SP_UNPIN_START:   tb_tile_remove( t ); break;
    case ID_SP_PIN_TASKBAR:   pin_to_taskbar( path ); return;
    case ID_SP_TILE_MEDIUM:   tb_cfg.tiles[t].size = TILE_MEDIUM; tb_tiles_save(); break;
    case ID_SP_TILE_WIDE:     tb_cfg.tiles[t].size = TILE_WIDE; tb_tiles_save(); break;
    case ID_SP_MOVE_EARLIER:  tb_tile_move( t, -1 ); break;
    case ID_SP_MOVE_LATER:    tb_tile_move( t, +1 ); break;
    default: return;
    }
    tiles_changed();
}

/* ------------------------------------------------------------------ */
/* layout and painting                                                  */
/* ------------------------------------------------------------------ */

static void layout_panel(void)
{
    int sw = GetSystemMetrics( SM_CXSCREEN ), sh = GetSystemMetrics( SM_CYSCREEN );
    int bar_w = S( 48 ), list_w = S( 296 ), unit = S( 100 );
    int avail_h = sh - (tb_is_horizontal() ? tb_cfg.thickness : 0) - S( 8 );
    int margin = S( 12 );

    panel_h = max( S( 320 ), min( S( 620 ), avail_h ));

    for (ncols = 3; ncols > 0; ncols--)
        if (bar_w + list_w + ncols * unit + S( 24 ) <= sw - S( 4 )) break;
    panel_w = bar_w + list_w + (ncols ? ncols * unit + S( 24 ) : 0);
    if (panel_w > sw) panel_w = sw;

    SetRect( &r_search, bar_w + margin, S( 14 ), bar_w + list_w - margin, S( 14 ) + S( 36 ) );
    SetRect( &r_list, bar_w, r_search.bottom + S( 10 ), bar_w + list_w, panel_h - S( 8 ) );
    SetRect( &r_tiles, bar_w + list_w, 0, ncols ? panel_w : bar_w + list_w, panel_h );

    if (mirrored())
    {
        mirror_rect( &r_search );
        mirror_rect( &r_list );
        mirror_rect( &r_tiles );
    }

    clamp_list_scroll();
    layout_tiles();
    tile_scroll = max( 0, min( max( 0, tiles_total_h + S( 56 ) - panel_h ), tile_scroll ));

    if (edit)
    {
        int eh = S( 20 ), pad_l = S( 36 ), pad_r = S( 8 );

        SetWindowPos( edit, NULL, r_search.left + pad_l, r_search.top + (r_search.bottom - r_search.top - eh) / 2,
                      r_search.right - r_search.left - pad_l - pad_r, eh, SWP_NOZORDER | SWP_NOACTIVATE );
    }
}

static void position_panel(void)
{
    RECT bar, start;
    int sw = GetSystemMetrics( SM_CXSCREEN ), sh = GetSystemMetrics( SM_CYSCREEN );
    int x = 0, y = 0;

    if (!taskbar_get_bar_rect( &bar )) SetRect( &bar, 0, sh - 40, sw, sh );
    if (!taskbar_get_start_rect( &start )) start = bar;

    switch (tb_cfg.edge)
    {
    case TB_EDGE_TOP:   x = start.left; y = bar.bottom; break;
    case TB_EDGE_LEFT:  x = bar.right;  y = start.top; break;
    case TB_EDGE_RIGHT: x = bar.left - panel_w; y = start.top; break;
    default:            x = start.left; y = bar.top - panel_h; break;
    }
    x = max( 0, min( x, sw - panel_w ));
    y = max( 0, min( y, sh - panel_h ));
    SetWindowPos( panel, HWND_TOPMOST, x, y, panel_w, panel_h, SWP_NOACTIVATE );
}

static void fill_clipped( const RECT *rc, const RECT *clip, COLORREF color, int alpha )
{
    RECT r;

    if (IntersectRect( &r, rc, clip )) ui_fill( &cv, &r, color, alpha );
}

static void paint_panel( HDC hdc )
{
    COLORREF bg = panel_bg(), fg = tb_text_color(), dim = ui_blend( fg, bg, 45 );
    COLORREF bar_bg = ui_blend( bg, ui_luma( bg ) > 150 ? RGB(255,255,255) : RGB(0,0,0), 12 );
    RECT all, bar, r;
    HGDIOBJ old_font;
    int i, y;
    BOOL light = ui_luma( bg ) > 150;

    if (!ui_canvas_resize( &cv, panel_w, panel_h )) return;
    SetRect( &all, 0, 0, panel_w, panel_h );
    ui_fill( &cv, &all, bg, 255 );

    get_bar_rect( &bar );
    ui_fill( &cv, &bar, bar_bg, 255 );
    if (bar_expanded) ui_fill( &cv, &bar, bg, 40 );

    /* search box */
    ui_fill( &cv, &r_search, box_bg(), 255 );
    r = r_search;
    r.bottom = r.top + 2;
    ui_fill( &cv, &r, tb_cfg.accent, 255 );

    /* power bar hover */
    for (i = 0; i < BAR_COUNT; i++)
    {
        get_bar_item_rect( i, &r );
        if (i == hot_bar) ui_fill( &cv, &r, fg, 30 );
    }

    /* app list highlights */
    y = r_list.top - list_scroll;
    for (i = 0; i < n_rows; i++)
    {
        int h = row_height( i );

        if (!rows[i].header && (i == hot_row || i == sel_row))
        {
            SetRect( &r, r_list.left, y, r_list.right, y + h );
            fill_clipped( &r, &r_list, fg, i == sel_row ? 40 : 26 );
        }
        y += h;
    }

    /* tiles */
    for (i = 0; ncols && i < tb_cfg.tile_count; i++)
    {
        RECT vis;

        tile_icon( i );    /* loads icon + colour */
        if (!IntersectRect( &vis, &tile_rc[i], &r_tiles )) continue;
        fill_clipped( &tile_rc[i], &r_tiles, tile_colors[i], 255 );
        if (i == hot_tile)
        {
            RECT e;
            int b = max( 1, S( 2 ) );

            e = tile_rc[i]; e.bottom = e.top + b;  fill_clipped( &e, &r_tiles, RGB(255,255,255), 190 );
            e = tile_rc[i]; e.top = e.bottom - b;  fill_clipped( &e, &r_tiles, RGB(255,255,255), 190 );
            e = tile_rc[i]; e.right = e.left + b;  fill_clipped( &e, &r_tiles, RGB(255,255,255), 190 );
            e = tile_rc[i]; e.left = e.right - b;  fill_clipped( &e, &r_tiles, RGB(255,255,255), 190 );
        }
    }

    /* list scrollbar */
    if (list_max_scroll() > 0)
    {
        int view = r_list.bottom - r_list.top, total = list_content_height();
        int thumb_h = max( S( 24 ), view * view / total );
        int thumb_y = r_list.top + (view - thumb_h) * list_scroll / list_max_scroll();
        int w = S( 4 );

        if (mirrored()) SetRect( &r, r_list.left + 1, thumb_y, r_list.left + 1 + w, thumb_y + thumb_h );
        else SetRect( &r, r_list.right - w - 1, thumb_y, r_list.right - 1, thumb_y + thumb_h );
        ui_fill( &cv, &r, fg, sb_dragging ? 150 : 80 );
    }
    GdiFlush();

    /* ---- GDI pass: glyphs, icons, text ---- */
    SetBkMode( cv.dc, TRANSPARENT );

    for (i = 0; i < BAR_COUNT; i++)
    {
        int gx;

        get_bar_item_rect( i, &r );
        gx = mirrored() ? r.right - S( 24 ) : r.left + S( 24 );
        ui_draw_glyph( cv.dc, bar_glyph( i ), gx, (r.top + r.bottom) / 2, S( 20 ), fg );
        if (bar_expanded)
        {
            RECT t = r;

            if (mirrored()) { t.right = gx - S( 26 ); t.left += S( 8 ); }
            else { t.left = gx + S( 26 ); t.right -= S( 8 ); }
            SetTextColor( cv.dc, fg );
            old_font = SelectObject( cv.dc, i == BAR_MENU ? font_head : font_ui );
            DrawTextW( cv.dc, bar_label( i ), -1, &t, (mirrored() ? DT_RIGHT : DT_LEFT) | DT_VCENTER |
                       DT_SINGLELINE | DT_NOPREFIX );
            SelectObject( cv.dc, old_font );
        }
    }

    ui_draw_glyph( cv.dc, GLYPH_SEARCH, mirrored() ? r_search.right - S( 20 ) : r_search.left + S( 20 ),
                   (r_search.top + r_search.bottom) / 2, S( 18 ), RGB(70,70,70) );

    /* list rows */
    SaveDC( cv.dc );
    IntersectClipRect( cv.dc, r_list.left, r_list.top, r_list.right, r_list.bottom );
    y = r_list.top - list_scroll;
    for (i = 0; i < n_rows; i++)
    {
        int h = row_height( i );
        RECT row_rc;

        SetRect( &row_rc, r_list.left, y, r_list.right, y + h );
        if (row_rc.bottom > r_list.top && row_rc.top < r_list.bottom)
        {
            if (rows[i].header)
            {
                WCHAR letter[2] = { rows[i].letter, 0 };

                row_rc.left += S( 16 ); row_rc.right -= S( 8 );
                SetTextColor( cv.dc, light ? RGB(0,100,190) : tb_cfg.accent );
                old_font = SelectObject( cv.dc, font_head );
                DrawTextW( cv.dc, letter, -1, &row_rc, DT_LEFT | DT_BOTTOM | DT_SINGLELINE | DT_NOPREFIX );
                SelectObject( cv.dc, old_font );
            }
            else
            {
                int isz = S( 24 );
                int ix = mirrored() ? r_list.right - S( 14 ) - isz : r_list.left + S( 14 );
                RECT t = row_rc;
                HICON icon = entry_icon( rows[i].index );

                if (icon) DrawIconEx( cv.dc, ix, y + (h - isz) / 2, icon, isz, isz, 0, NULL, DI_NORMAL );
                if (mirrored()) { t.right = ix - S( 12 ); t.left += S( 14 ); }
                else { t.left = ix + isz + S( 12 ); t.right -= S( 14 ); }
                SetTextColor( cv.dc, fg );
                old_font = SelectObject( cv.dc, font_ui );
                DrawTextW( cv.dc, entries[rows[i].index].name, -1, &t,
                           (mirrored() ? DT_RIGHT : DT_LEFT) | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX );
                SelectObject( cv.dc, old_font );
            }
        }
        y += h;
    }
    if (!n_rows)
    {
        RECT t = r_list;

        t.top += S( 12 );
        SetTextColor( cv.dc, dim );
        old_font = SelectObject( cv.dc, font_ui );
        DrawTextW( cv.dc, filter[0] ? L"No matching apps. Press Enter to run what you typed."
                                    : L"No apps found.", -1, &t, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX );
        SelectObject( cv.dc, old_font );
    }
    RestoreDC( cv.dc, -1 );

    /* tiles */
    if (ncols)
    {
        RECT title = r_tiles;

        SaveDC( cv.dc );
        IntersectClipRect( cv.dc, r_tiles.left, r_tiles.top, r_tiles.right, r_tiles.bottom );
        title.left += S( 14 ); title.right -= S( 12 );
        title.top = S( 12 ) - tile_scroll;
        title.bottom = title.top + S( 28 );
        SetTextColor( cv.dc, fg );
        old_font = SelectObject( cv.dc, font_title );
        DrawTextW( cv.dc, L"Pinned", -1, &title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX );
        SelectObject( cv.dc, old_font );

        for (i = 0; i < tb_cfg.tile_count; i++)
        {
            int isz = S( 32 );
            RECT t = tile_rc[i];
            WCHAR name[96];

            if (!IntersectRect( &r, &tile_rc[i], &r_tiles )) continue;
            if (tile_icons[i])
                DrawIconEx( cv.dc, (t.left + t.right - isz) / 2, t.top + (t.bottom - t.top - isz) / 2 - S( 8 ),
                            tile_icons[i], isz, isz, 0, NULL, DI_NORMAL );
            ui_display_name( tb_cfg.tiles[i].path, name, ARRAY_SIZE(name) );
            t.left += S( 8 ); t.right -= S( 6 ); t.bottom -= S( 6 );
            SetTextColor( cv.dc, RGB(255,255,255) );
            old_font = SelectObject( cv.dc, font_small );
            DrawTextW( cv.dc, name, -1, &t, DT_LEFT | DT_BOTTOM | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX );
            SelectObject( cv.dc, old_font );
        }
        RestoreDC( cv.dc, -1 );
    }

    BitBlt( hdc, 0, 0, panel_w, panel_h, cv.dc, 0, 0, SRCCOPY );
}

/* ------------------------------------------------------------------ */
/* window                                                               */
/* ------------------------------------------------------------------ */

static void commit_selection(void)
{
    if (sel_row >= 0 && sel_row < n_rows && !rows[sel_row].header)
        launch( entries[rows[sel_row].index].path );
    else if (filter[0] && !n_rows)
        launch_text( filter );
}

static LRESULT CALLBACK edit_subproc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    switch (msg)
    {
    case WM_KEYDOWN:
        switch (wp)
        {
        case VK_DOWN:   move_selection( +1 ); return 0;
        case VK_UP:     move_selection( -1 ); return 0;
        case VK_RETURN: commit_selection(); return 0;
        case VK_ESCAPE: close_panel(); return 0;
        }
        break;
    case WM_CHAR:
        if (wp == VK_RETURN || wp == VK_ESCAPE) return 0;
        break;
    }
    return CallWindowProcW( edit_orig, hwnd, msg, wp, lp );
}

static void free_fonts_and_brush(void)
{
    if (font_ui) DeleteObject( font_ui );
    if (font_small) DeleteObject( font_small );
    if (font_head) DeleteObject( font_head );
    if (font_title) DeleteObject( font_title );
    if (box_brush) DeleteObject( box_brush );
    font_ui = font_small = font_head = font_title = NULL;
    box_brush = NULL;
}

static void create_fonts_and_brush(void)
{
    free_fonts_and_brush();
    font_ui    = ui_create_font( S( 14 ), FW_NORMAL );
    font_small = ui_create_font( S( 12 ), FW_NORMAL );
    font_head  = ui_create_font( S( 13 ), FW_SEMIBOLD );
    font_title = ui_create_font( S( 16 ), FW_SEMIBOLD );
    box_brush  = CreateSolidBrush( box_bg() );
}

static void watch_panel(void)
{
    POINT pt;
    RECT rc, bar;
    HWND fg;

    if (!start_panel_visible() || menu_open) return;
    if (GetTickCount() - show_tick < SHOW_GRACE_MS) return;

    fg = GetForegroundWindow();
    if (fg && fg != panel && GetAncestor( fg, GA_ROOT ) != panel && GetAncestor( fg, GA_ROOTOWNER ) != panel)
    {
        close_panel();
        return;
    }

    if ((GetAsyncKeyState( VK_LBUTTON ) | GetAsyncKeyState( VK_RBUTTON )) & 0x8000)
    {
        GetCursorPos( &pt );
        GetWindowRect( panel, &rc );
        if (!PtInRect( &rc, pt ) && !(taskbar_get_bar_rect( &bar ) && PtInRect( &bar, pt )))
            close_panel();
    }
}

static void update_hover( int x, int y )
{
    int old_row = hot_row, old_tile = hot_tile, old_bar = hot_bar, i;
    POINT pt = { x, y };

    hot_row = row_at( x, y );
    hot_tile = tile_at( x, y );
    hot_bar = -1;
    for (i = 0; i < BAR_COUNT; i++)
    {
        RECT r;

        get_bar_item_rect( i, &r );
        if (PtInRect( &r, pt )) { hot_bar = i; break; }
    }
    if (old_row != hot_row || old_tile != hot_tile || old_bar != hot_bar)
        InvalidateRect( panel, NULL, FALSE );
}

static BOOL in_scrollbar( int x, int y )
{
    POINT pt = { x, y };
    RECT sb = r_list;

    if (list_max_scroll() <= 0) return FALSE;
    if (mirrored()) sb.right = sb.left + S( 12 ); else sb.left = sb.right - S( 12 );
    return PtInRect( &sb, pt );
}

static void drag_scrollbar( int y )
{
    int view = r_list.bottom - r_list.top, total = list_content_height();
    int thumb_h = max( S( 24 ), view * view / total );
    int range = max( 1, view - thumb_h );

    list_scroll = (y - r_list.top - sb_grab) * list_max_scroll() / range;
    clamp_list_scroll();
    InvalidateRect( panel, NULL, FALSE );
}

static LRESULT CALLBACK panel_proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    switch (msg)
    {
    case WM_CREATE:
    {
        WCHAR hint[64];

        create_fonts_and_brush();
        edit = CreateWindowExW( 0, L"EDIT", NULL, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10,
                                hwnd, (HMENU)ID_SEARCH_EDIT, GetModuleHandleW( NULL ), NULL );
        if (edit)
        {
            SendMessageW( edit, WM_SETFONT, (WPARAM)font_ui, TRUE );
            if (LoadStringW( NULL, IDS_SEARCH_HINT, hint, ARRAY_SIZE(hint) ))
                SendMessageW( edit, EM_SETCUEBANNER, TRUE, (LPARAM)hint );
            SendMessageW( edit, EM_SETLIMITTEXT, ARRAY_SIZE(filter) - 1, 0 );
            edit_orig = (WNDPROC)SetWindowLongPtrW( edit, GWLP_WNDPROC, (LONG_PTR)edit_subproc );
        }
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint( hwnd, &ps );

        paint_panel( hdc );
        EndPaint( hwnd, &ps );
        return 0;
    }

    case WM_CTLCOLOREDIT:
        if ((HWND)lp == edit)
        {
            SetTextColor( (HDC)wp, RGB(20,20,20) );
            SetBkColor( (HDC)wp, box_bg() );
            return (LRESULT)box_brush;
        }
        break;

    case WM_COMMAND:
        if (LOWORD( wp ) == ID_SEARCH_EDIT && HIWORD( wp ) == EN_CHANGE)
        {
            GetWindowTextW( edit, filter, ARRAY_SIZE(filter) );
            rebuild_rows();
            InvalidateRect( hwnd, NULL, FALSE );
        }
        return 0;

    case WM_MOUSEMOVE:
    {
        int x = (short)LOWORD( lp ), y = (short)HIWORD( lp );

        if (!tracking)
        {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            if (TrackMouseEvent( &tme )) tracking = TRUE;
        }
        if (sb_dragging) drag_scrollbar( y );
        else update_hover( x, y );
        return 0;
    }

    case WM_MOUSELEAVE:
        tracking = FALSE;
        hot_row = hot_tile = hot_bar = -1;
        InvalidateRect( hwnd, NULL, FALSE );
        return 0;

    case WM_LBUTTONDOWN:
    {
        int x = (short)LOWORD( lp ), y = (short)HIWORD( lp );

        if (in_scrollbar( x, y ))
        {
            int view = r_list.bottom - r_list.top, total = list_content_height();
            int thumb_h = max( S( 24 ), view * view / total );
            int thumb_y = r_list.top + (view - thumb_h) * list_scroll / max( 1, list_max_scroll() );

            sb_grab = (y >= thumb_y && y < thumb_y + thumb_h) ? y - thumb_y : thumb_h / 2;
            sb_dragging = TRUE;
            SetCapture( hwnd );
            drag_scrollbar( y );
        }
        return 0;
    }

    case WM_LBUTTONUP:
    {
        int x = (short)LOWORD( lp ), y = (short)HIWORD( lp );
        int idx;

        if (sb_dragging)
        {
            sb_dragging = FALSE;
            ReleaseCapture();
            InvalidateRect( hwnd, NULL, FALSE );
            return 0;
        }
        update_hover( x, y );
        if (hot_bar >= 0) { bar_action( hot_bar ); return 0; }
        if ((idx = row_at( x, y )) >= 0) { launch( entries[rows[idx].index].path ); return 0; }
        if ((idx = tile_at( x, y )) >= 0) { launch( tb_cfg.tiles[idx].path ); return 0; }
        return 0;
    }

    case WM_RBUTTONUP:
    {
        int x = (short)LOWORD( lp ), y = (short)HIWORD( lp );
        POINT screen = { x, y };
        int idx;

        ClientToScreen( hwnd, &screen );
        if ((idx = row_at( x, y )) >= 0) show_row_menu( idx, screen );
        else if ((idx = tile_at( x, y )) >= 0) show_tile_menu( idx, screen );
        return 0;
    }

    case WM_MOUSEWHEEL:
    {
        POINT pt = { (short)LOWORD( lp ), (short)HIWORD( lp ) };
        int delta = GET_WHEEL_DELTA_WPARAM( wp );
        int step = S( 60 ) * delta / WHEEL_DELTA;

        ScreenToClient( hwnd, &pt );
        if (ncols && PtInRect( &r_tiles, pt ))
        {
            tile_scroll = max( 0, min( max( 0, tiles_total_h + S( 56 ) - panel_h ), tile_scroll - step ));
            layout_tiles();
        }
        else
        {
            list_scroll -= step;
            clamp_list_scroll();
        }
        update_hover( pt.x, pt.y );
        InvalidateRect( hwnd, NULL, FALSE );
        return 0;
    }

    case WM_KEYDOWN:
        switch (wp)
        {
        case VK_ESCAPE: close_panel(); return 0;
        case VK_DOWN:   move_selection( +1 ); return 0;
        case VK_UP:     move_selection( -1 ); return 0;
        case VK_RETURN: commit_selection(); return 0;
        }
        break;

    case WM_ACTIVATE:
        if (LOWORD( wp ) == WA_INACTIVE && !menu_open && GetTickCount() - show_tick > SHOW_GRACE_MS)
            close_panel();
        return 0;

    case WM_TIMER:
        if (wp == TIMER_WATCH) watch_panel();
        return 0;

    case WM_MOUSEACTIVATE:
        return MA_ACTIVATE;

    case WM_CLOSE:
        close_panel();
        return 0;
    }
    return DefWindowProcW( hwnd, msg, wp, lp );
}

static BOOL ensure_panel(void)
{
    static BOOL registered;
    HINSTANCE inst = GetModuleHandleW( NULL );

    if (panel) return TRUE;

    if (!registered)
    {
        WNDCLASSEXW wc;

        memset( &wc, 0, sizeof(wc) );
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = panel_proc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW( NULL, (LPCWSTR)IDC_ARROW );
        wc.lpszClassName = L"WineStartPanel";
        if (!RegisterClassExW( &wc )) return FALSE;
        registered = TRUE;
    }

    layout_panel();
    panel = CreateWindowExW( WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"WineStartPanel", NULL,
                             WS_POPUP | WS_CLIPCHILDREN, 0, 0, panel_w, panel_h, NULL, NULL, inst, NULL );
    return panel != NULL;
}

BOOL show_start_panel( HWND owner )
{
    if (tb_cfg.classic_start) return FALSE;
    if (!ensure_panel()) return FALSE;

    if (!n_entries || GetTickCount() - last_scan > 60000) scan_start_menu();

    filter[0] = 0;
    if (edit) SetWindowTextW( edit, L"" );
    bar_expanded = FALSE;
    tile_scroll = 0;
    rebuild_rows();
    layout_panel();
    position_panel();

    show_tick = GetTickCount();
    ShowWindow( panel, SW_SHOW );
    SetForegroundWindow( panel );
    if (edit) SetFocus( edit );
    SetTimer( panel, TIMER_WATCH, WATCH_MS, NULL );
    InvalidateRect( panel, NULL, FALSE );
    return TRUE;
}

/* called by tb_settings_apply(): colours, tile list, orientation may have changed */
void startpanel_settings_changed(void)
{
    if (!panel) return;
    create_fonts_and_brush();
    if (edit) SendMessageW( edit, WM_SETFONT, (WPARAM)font_ui, TRUE );
    free_tile_icons();
    layout_panel();
    if (start_panel_visible()) position_panel();
    InvalidateRect( panel, NULL, FALSE );
}
