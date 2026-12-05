/*
 * Explorer settings window (taskbar, appearance, clock, start, windows, pins).
 *
 * The window is built in code (no dialog template) so that every control can
 * be bound straight to a field of tb_cfg: each change is applied and saved
 * immediately, so sliders give a live preview of the taskbar.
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

#include <wine/debug.h>

#include "explorer_private.h"
#include "resource.h"

#define SETTINGS_CLASS   L"WineExplorerSettings"

#define ID_TAB           500
#define ID_RESET         501
#define ID_CLOSE         502
#define ID_OPT_BASE      1000
#define ID_COLOR_BASE    2000
#define ID_START_PATH    3000
#define ID_START_BROWSE  3001
#define ID_START_DEFAULT 3002
#define ID_PIN_LIST      3010
#define ID_PIN_ADD       3011
#define ID_PIN_REMOVE    3012
#define ID_TILE_LIST     3020
#define ID_TILE_ADD      3021
#define ID_TILE_REMOVE   3022

#define MAX_OPTS    64
#define MAX_COLORS  8
#define MAX_CTLS    200
#define PAGE_COUNT  6

static const WCHAR offset_marker[] = L"@offset";

enum { OPT_CHECK, OPT_SLIDER, OPT_COMBO };

struct opt
{
    int         id;
    int         kind;
    int        *value;
    int         min, max;
    const WCHAR *suffix;
    HWND        ctl;
    HWND        value_label;      /* sliders */
    int         enable_when;      /* -1 = always; otherwise enabled when *enable_ptr == enable_when */
    const int  *enable_ptr;
};

struct color_opt
{
    int       id;
    COLORREF *color;
    HWND      ctl;
};

struct ctl
{
    HWND hwnd;
    int  page;
};

static HWND win, tab;
static HFONT gui_font;
static struct opt opts[MAX_OPTS];
static int n_opts;
static struct color_opt colors[MAX_COLORS];
static int n_colors;
static struct ctl ctls[MAX_CTLS];
static int n_ctls;
static int cur_page;
static int row_h;
static HWND start_path_label, pin_list, tile_list;

#define S(x) ui_scale( x )

/* ------------------------------------------------------------------ */
/* control factory                                                      */
/* ------------------------------------------------------------------ */

static HWND add_ctl( int page, const WCHAR *cls, const WCHAR *text, DWORD style, int x, int y, int w, int h, int id )
{
    HWND ctl;

    if (n_ctls >= MAX_CTLS) return NULL;
    ctl = CreateWindowExW( 0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, win,
                           (HMENU)(INT_PTR)id, GetModuleHandleW( NULL ), NULL );
    if (!ctl) return NULL;
    SendMessageW( ctl, WM_SETFONT, (WPARAM)gui_font, TRUE );
    ctls[n_ctls].hwnd = ctl;
    ctls[n_ctls].page = page;
    n_ctls++;
    return ctl;
}

static void add_label( int page, const WCHAR *text, int y )
{
    add_ctl( page, L"STATIC", text, SS_LEFT, S( 24 ), y + S( 3 ), S( 200 ), row_h, 0 );
}

static struct opt *new_opt( int kind, int *value, int min, int max )
{
    struct opt *o;

    if (n_opts >= MAX_OPTS) return NULL;
    o = &opts[n_opts];
    memset( o, 0, sizeof(*o) );
    o->id = ID_OPT_BASE + n_opts++;
    o->kind = kind;
    o->value = value;
    o->min = min;
    o->max = max;
    o->enable_when = -1;
    return o;
}

static void depend( struct opt *o, const int *ptr, int when )
{
    if (o) { o->enable_ptr = ptr; o->enable_when = when; }
}

static struct opt *row_check( int page, int y, const WCHAR *text, int *value )
{
    struct opt *o = new_opt( OPT_CHECK, value, 0, 1 );

    if (!o) return NULL;
    o->ctl = add_ctl( page, L"BUTTON", text, BS_AUTOCHECKBOX | WS_TABSTOP, S( 24 ), y, S( 500 ), row_h, o->id );
    return o;
}

static struct opt *row_combo( int page, int y, const WCHAR *label, int *value, const WCHAR *const *items, int n )
{
    struct opt *o = new_opt( OPT_COMBO, value, 0, n - 1 );
    int i;

    add_label( page, label, y );
    if (!o) return NULL;
    o->ctl = add_ctl( page, L"COMBOBOX", NULL, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                      S( 230 ), y, S( 250 ), S( 220 ), o->id );
    for (i = 0; i < n; i++) SendMessageW( o->ctl, CB_ADDSTRING, 0, (LPARAM)items[i] );
    return o;
}

static struct opt *row_slider( int page, int y, const WCHAR *label, int *value, int min, int max, const WCHAR *suffix )
{
    struct opt *o = new_opt( OPT_SLIDER, value, min, max );

    add_label( page, label, y );
    if (!o) return NULL;
    o->suffix = suffix;
    o->ctl = add_ctl( page, TRACKBAR_CLASSW, NULL, TBS_HORZ | TBS_NOTICKS | WS_TABSTOP,
                      S( 226 ), y, S( 220 ), row_h, o->id );
    SendMessageW( o->ctl, TBM_SETRANGEMIN, FALSE, min );
    SendMessageW( o->ctl, TBM_SETRANGEMAX, TRUE, max );
    SendMessageW( o->ctl, TBM_SETPAGESIZE, 0, max - min > 100 ? 10 : 5 );
    o->value_label = add_ctl( page, L"STATIC", L"", SS_LEFT, S( 452 ), y + S( 3 ), S( 90 ), row_h, 0 );
    return o;
}

static void row_color( int page, int y, const WCHAR *label, COLORREF *color )
{
    struct color_opt *c;

    add_label( page, label, y );
    if (n_colors >= MAX_COLORS) return;
    c = &colors[n_colors];
    c->id = ID_COLOR_BASE + n_colors++;
    c->color = color;
    c->ctl = add_ctl( page, L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, S( 230 ), y, S( 90 ), row_h - S( 2 ), c->id );
}

/* ------------------------------------------------------------------ */
/* keeping the controls and the settings in step                        */
/* ------------------------------------------------------------------ */

static void slider_text( const struct opt *o, WCHAR *buf )
{
    if (o->suffix == offset_marker)
    {
        int v = *o->value, a = v < 0 ? -v : v;

        wsprintfW( buf, L"UTC%c%d:%02d", v < 0 ? '-' : '+', a / 60, a % 60 );
    }
    else wsprintfW( buf, L"%d%s", *o->value, o->suffix ? o->suffix : L"" );
}

static void refresh_lists(void)
{
    WCHAR name[96];
    int i;

    if (pin_list)
    {
        SendMessageW( pin_list, LB_RESETCONTENT, 0, 0 );
        for (i = 0; i < tb_cfg.pin_count; i++)
        {
            ui_display_name( tb_cfg.pins[i], name, ARRAY_SIZE(name) );
            SendMessageW( pin_list, LB_ADDSTRING, 0, (LPARAM)name );
        }
    }
    if (tile_list)
    {
        SendMessageW( tile_list, LB_RESETCONTENT, 0, 0 );
        for (i = 0; i < tb_cfg.tile_count; i++)
        {
            ui_display_name( tb_cfg.tiles[i].path, name, ARRAY_SIZE(name) );
            SendMessageW( tile_list, LB_ADDSTRING, 0, (LPARAM)name );
        }
    }
}

static void update_enables(void)
{
    int i;

    for (i = 0; i < n_opts; i++)
    {
        BOOL enable = TRUE;

        if (opts[i].enable_ptr) enable = (*opts[i].enable_ptr == opts[i].enable_when);
        if (opts[i].ctl) EnableWindow( opts[i].ctl, enable );
        if (opts[i].value_label) EnableWindow( opts[i].value_label, enable );
    }
}

static void sync_controls(void)
{
    WCHAR text[64];
    int i;

    if (!win) return;
    for (i = 0; i < n_opts; i++)
    {
        struct opt *o = &opts[i];

        switch (o->kind)
        {
        case OPT_CHECK:
            SendMessageW( o->ctl, BM_SETCHECK, *o->value ? BST_CHECKED : BST_UNCHECKED, 0 );
            break;
        case OPT_COMBO:
            SendMessageW( o->ctl, CB_SETCURSEL, *o->value, 0 );
            break;
        case OPT_SLIDER:
            SendMessageW( o->ctl, TBM_SETPOS, TRUE, *o->value );
            slider_text( o, text );
            SetWindowTextW( o->value_label, text );
            break;
        }
    }
    for (i = 0; i < n_colors; i++) InvalidateRect( colors[i].ctl, NULL, TRUE );

    if (start_path_label)
        SetWindowTextW( start_path_label, tb_cfg.start_image[0] ? tb_cfg.start_image
                                                              : L"(default: nine squares)" );
    refresh_lists();
    update_enables();
}

void settings_window_sync(void)
{
    sync_controls();
}

static void changed(void)
{
    tb_settings_apply();
    update_enables();
}

static void show_page( int page )
{
    int i;

    cur_page = page;
    for (i = 0; i < n_ctls; i++)
        ShowWindow( ctls[i].hwnd, (ctls[i].page == page || ctls[i].page < 0) ? SW_SHOW : SW_HIDE );
    if (tab) SendMessageW( tab, TCM_SETCURSEL, page, 0 );
}

/* ------------------------------------------------------------------ */
/* pages                                                                */
/* ------------------------------------------------------------------ */

static const WCHAR *const edge_names[]   = { L"Bottom", L"Top", L"Left", L"Right" };
static const WCHAR *const align_names[]  = { L"Start (left / top)", L"Center", L"End (right / bottom)" };
static const WCHAR *const style_names[]  = { L"Windows 10 dark", L"Windows 10 light", L"Accent colour", L"Classic" };
static const WCHAR *const sep_names[]    = { L"None", L"Thin", L"Medium", L"Bold" };
static const WCHAR *const ind_names[]    = { L"From the app icon", L"Random per app", L"Custom colour" };
static const WCHAR *const zone_names[]   = { L"India (IST, UTC+5:30)", L"System local time", L"UTC", L"Custom offset" };
static const WCHAR *const date_names[]   = { L"28-12-2026  (dd-MM-yyyy)", L"28/12/2026  (dd/MM/yyyy)",
                                             L"12/28/2026  (MM/dd/yyyy)", L"2026-12-28  (yyyy-MM-dd)",
                                             L"Mon, 28 Dec 2026" };
static const WCHAR *const theme_names[]  = { L"System default", L"Windows 10 light", L"Windows 10 dark",
                                             L"Accent colour" };

static void build_taskbar_page( int p, int y )
{
    struct opt *o;

    row_combo( p, y, L"Position on screen", &tb_cfg.edge, edge_names, 4 );                        y += row_h;
    row_slider( p, y, L"Height (width when vertical)", &tb_cfg.thickness, 24, 128, L" px" );       y += row_h;
    row_slider( p, y, L"Length along the edge", &tb_cfg.length_pct, 30, 100, L" %" );              y += row_h;
    row_combo( p, y, L"Bar placement on the edge", &tb_cfg.placement, align_names, 3 );            y += row_h;
    row_combo( p, y, L"Icon alignment inside bar", &tb_cfg.item_align, align_names, 3 );           y += row_h;
    row_check( p, y, L"Always on top (above maximized / full-screen windows)", &tb_cfg.always_on_top ); y += row_h;
    row_check( p, y, L"Auto-hide the taskbar", &tb_cfg.autohide );                                 y += row_h;
    o = row_slider( p, y, L"Hide again after", &tb_cfg.autohide_delay, 0, 30, L" s" );
    depend( o, &tb_cfg.autohide, TRUE );                                                           y += row_h;
    o = row_check( p, y, L"Show a reveal bar while hidden", &tb_cfg.reveal_enabled );
    depend( o, &tb_cfg.autohide, TRUE );                                                           y += row_h;
    o = row_slider( p, y, L"Reveal bar thickness", &tb_cfg.reveal_thickness, 1, 12, L" px" );
    depend( o, &tb_cfg.reveal_enabled, TRUE );                                                     y += row_h;
    o = row_slider( p, y, L"Reveal bar length", &tb_cfg.reveal_length_pct, 5, 100, L" %" );
    depend( o, &tb_cfg.reveal_enabled, TRUE );                                                     y += row_h;
    o = row_combo( p, y, L"Reveal bar position", &tb_cfg.reveal_align, align_names, 3 );
    depend( o, &tb_cfg.reveal_enabled, TRUE );                                                     y += row_h;
    row_color( p, y, L"Reveal bar colour", &tb_cfg.reveal_color );
}

static void build_look_page( int p, int y )
{
    struct opt *o;

    row_combo( p, y, L"Taskbar style", &tb_cfg.style, style_names, 4 );                            y += row_h;
    row_check( p, y, L"Use a custom taskbar colour", &tb_cfg.custom_color );                       y += row_h;
    row_color( p, y, L"Taskbar colour", &tb_cfg.color );                                           y += row_h;
    row_slider( p, y, L"Transparency", &tb_cfg.transparency, 0, 90, L" %" );                       y += row_h;
    row_check( p, y, L"Liquid glass effect (blurred, glossy)", &tb_cfg.glass );                    y += row_h;
    o = row_slider( p, y, L"Glass blur", &tb_cfg.glass_blur, 1, 12, L" px" );
    depend( o, &tb_cfg.glass, TRUE );                                                              y += row_h;
    row_color( p, y, L"Accent colour", &tb_cfg.accent );                                           y += row_h;
    row_check( p, y, L"Show window titles (icon + title)", &tb_cfg.show_titles );                  y += row_h;
    row_check( p, y, L"Show clock", &tb_cfg.show_clock );                                          y += row_h;
    o = row_check( p, y, L"Show date under the time", &tb_cfg.show_date );
    depend( o, &tb_cfg.show_clock, TRUE );                                                         y += row_h;
    row_check( p, y, L"Show 'show desktop' button", &tb_cfg.show_desktop_btn );                    y += row_h;
    row_check( p, y, L"Show system tray icons", &tb_cfg.show_tray );                               y += row_h;
    row_combo( p, y, L"Line between shortcuts and apps", &tb_cfg.separator, sep_names, 4 );        y += row_h;
    row_combo( p, y, L"Running-app line colour", &tb_cfg.indicator_mode, ind_names, 3 );           y += row_h;
    o = NULL;
    row_color( p, y, L"Custom line colour", &tb_cfg.indicator_color );                             y += row_h;
    row_slider( p, y, L"Running-app line thickness", &tb_cfg.indicator_thickness, 1, 6, L" px" );  y += row_h;
    row_slider( p, y, L"Running-app line length", &tb_cfg.indicator_length_pct, 10, 100, L" %" );
    (void)o;
}

static void build_clock_page( int p, int y )
{
    struct opt *o;

    row_combo( p, y, L"Time zone shown", &tb_cfg.clock_zone, zone_names, 4 );                      y += row_h;
    o = row_slider( p, y, L"Custom offset from UTC", &tb_cfg.clock_offset_min, -720, 840, offset_marker );
    depend( o, &tb_cfg.clock_zone, TB_CLOCK_CUSTOM );                                              y += row_h;
    row_check( p, y, L"24-hour clock", &tb_cfg.clock_24h );                                        y += row_h;
    row_check( p, y, L"Show seconds", &tb_cfg.clock_seconds );                                     y += row_h;
    row_combo( p, y, L"Date format", &tb_cfg.date_format, date_names, 5 );                         y += row_h * 2;
    add_ctl( p, L"STATIC",
             L"The default is Indian Standard Time. Wine cannot change the host's real clock, so "
             L"this only changes what the taskbar and the calendar show.",
             SS_LEFT, S( 24 ), y, S( 500 ), row_h * 3, 0 );
}

static void build_start_page( int p, int y )
{
    add_label( p, L"Start button image", y );
    y += row_h;
    start_path_label = add_ctl( p, L"STATIC", L"", SS_LEFT | SS_PATHELLIPSIS | WS_BORDER,
                                S( 24 ), y, S( 500 ), row_h, ID_START_PATH );
    y += row_h + S( 4 );
    add_ctl( p, L"BUTTON", L"Browse...", BS_PUSHBUTTON | WS_TABSTOP, S( 24 ), y, S( 110 ), row_h, ID_START_BROWSE );
    add_ctl( p, L"BUTTON", L"Use default", BS_PUSHBUTTON | WS_TABSTOP, S( 144 ), y, S( 110 ), row_h, ID_START_DEFAULT );
    y += row_h + S( 6 );
    add_ctl( p, L"STATIC", L"Supports .ico, .bmp, .png, .jpg and .gif (png/jpg/gif need Wine's gdiplus).",
             SS_LEFT, S( 24 ), y, S( 500 ), row_h * 2, 0 );
    y += row_h * 2 + S( 10 );
    row_check( p, y, L"Use the classic Start menu instead of the Start panel", &tb_cfg.classic_start );
    y += row_h * 2;
    add_label( p, L"File manager", y );
    y += row_h;
    row_check( p, y, L"Use Wine's built-in File Explorer window instead of Files (WinShellFM)", &tb_cfg.builtin_fm );
    y += row_h;
    add_ctl( p, L"STATIC", L"Folders opened from the taskbar, the Start panel or by double-clicking open in Files "
             L"(winshellfm.exe, installed next to explorer.exe by setup_explorer.exe). If it is missing or fails to "
             L"start, the built-in window is used automatically.", SS_LEFT, S( 24 ), y, S( 500 ), row_h * 3, 0 );
}

static void build_windows_page( int p, int y )
{
    row_combo( p, y, L"Window title bars and frames", &tb_cfg.window_theme, theme_names, 4 );
    y += row_h * 2;
    add_ctl( p, L"STATIC",
             L"Changes the title-bar and frame colours of every window (flat white, dark or accent "
             L"coloured, no gradient). The shape of the minimize / maximize / close buttons is drawn by "
             L"Wine itself and is not changed. 'System default' restores your original colours.",
             SS_LEFT, S( 24 ), y, S( 500 ), row_h * 5, 0 );
}

static void build_pins_page( int p, int y )
{
    int list_h = row_h * 6;

    add_label( p, L"Taskbar shortcuts", y );
    add_label( p, L"Start panel tiles", y );
    SetWindowPos( ctls[n_ctls - 1].hwnd, NULL, S( 290 ), y + S( 3 ), S( 200 ), row_h, SWP_NOZORDER );
    y += row_h;

    pin_list = add_ctl( p, L"LISTBOX", NULL, LBS_NOTIFY | WS_VSCROLL | WS_BORDER | WS_TABSTOP,
                        S( 24 ), y, S( 240 ), list_h, ID_PIN_LIST );
    tile_list = add_ctl( p, L"LISTBOX", NULL, LBS_NOTIFY | WS_VSCROLL | WS_BORDER | WS_TABSTOP,
                         S( 290 ), y, S( 240 ), list_h, ID_TILE_LIST );
    y += list_h + S( 6 );
    add_ctl( p, L"BUTTON", L"Add...", BS_PUSHBUTTON | WS_TABSTOP, S( 24 ), y, S( 110 ), row_h, ID_PIN_ADD );
    add_ctl( p, L"BUTTON", L"Remove", BS_PUSHBUTTON | WS_TABSTOP, S( 144 ), y, S( 110 ), row_h, ID_PIN_REMOVE );
    add_ctl( p, L"BUTTON", L"Add...", BS_PUSHBUTTON | WS_TABSTOP, S( 290 ), y, S( 110 ), row_h, ID_TILE_ADD );
    add_ctl( p, L"BUTTON", L"Remove", BS_PUSHBUTTON | WS_TABSTOP, S( 410 ), y, S( 110 ), row_h, ID_TILE_REMOVE );
    y += row_h + S( 10 );
    add_ctl( p, L"STATIC",
             L"Tip: right-click a running app on the taskbar and choose 'Pin to taskbar', or right-click "
             L"an app in the Start list to pin it to the taskbar or as a tile. Drag taskbar buttons to "
             L"reorder them.",
             SS_LEFT, S( 24 ), y, S( 500 ), row_h * 3, 0 );
}

static void build_ui(void)
{
    static const WCHAR *const page_names[PAGE_COUNT] =
        { L"Taskbar", L"Appearance", L"Clock", L"Start", L"Windows", L"Pinned" };
    int i, top = S( 44 );
    TCITEMW item;

    tab = CreateWindowExW( 0, WC_TABCONTROLW, NULL, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP,
                           S( 8 ), S( 8 ), S( 548 ), row_h * 17 + S( 60 ), win, (HMENU)ID_TAB,
                           GetModuleHandleW( NULL ), NULL );
    SendMessageW( tab, WM_SETFONT, (WPARAM)gui_font, TRUE );
    for (i = 0; i < PAGE_COUNT; i++)
    {
        memset( &item, 0, sizeof(item) );
        item.mask = TCIF_TEXT;
        item.pszText = (WCHAR *)page_names[i];
        SendMessageW( tab, TCM_INSERTITEMW, i, (LPARAM)&item );
    }

    build_taskbar_page( 0, top );
    build_look_page( 1, top );
    build_clock_page( 2, top );
    build_start_page( 3, top );
    build_windows_page( 4, top );
    build_pins_page( 5, top );

    {
        int y = S( 8 ) + row_h * 17 + S( 60 ) + S( 10 );

        add_ctl( -1, L"BUTTON", L"Reset to defaults", BS_PUSHBUTTON | WS_TABSTOP, S( 8 ), y, S( 150 ), S( 28 ), ID_RESET );
        add_ctl( -1, L"BUTTON", L"Close", BS_PUSHBUTTON | WS_TABSTOP, S( 446 ), y, S( 110 ), S( 28 ), ID_CLOSE );
    }
}

/* ------------------------------------------------------------------ */
/* events                                                               */
/* ------------------------------------------------------------------ */

static struct opt *find_opt( int id )
{
    int i;

    for (i = 0; i < n_opts; i++) if (opts[i].id == id) return &opts[i];
    return NULL;
}

static struct opt *find_opt_by_ctl( HWND ctl )
{
    int i;

    for (i = 0; i < n_opts; i++) if (opts[i].ctl == ctl) return &opts[i];
    return NULL;
}

static struct color_opt *find_color( int id )
{
    int i;

    for (i = 0; i < n_colors; i++) if (colors[i].id == id) return &colors[i];
    return NULL;
}

static void browse_pin_target( BOOL tile )
{
    static const WCHAR filter[] = L"Programs and shortcuts (*.exe;*.lnk)\0*.exe;*.lnk\0All files (*.*)\0*.*\0\0";
    WCHAR path[MAX_PATH];

    if (!ui_browse_file( win, path, ARRAY_SIZE(path), filter )) return;
    if (tile) tb_tile_add( path ); else tb_pin_add( path );
    changed();
    refresh_lists();
}

static LRESULT CALLBACK settings_proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    switch (msg)
    {
    case WM_CREATE:
        win = hwnd;
        return 0;

    case WM_NOTIFY:
    {
        NMHDR *hdr = (NMHDR *)lp;

        if (hdr->idFrom == ID_TAB && hdr->code == TCN_SELCHANGE)
            show_page( (int)SendMessageW( tab, TCM_GETCURSEL, 0, 0 ));
        return 0;
    }

    case WM_HSCROLL:
    {
        struct opt *o = find_opt_by_ctl( (HWND)lp );
        WCHAR text[64];

        if (o && o->kind == OPT_SLIDER)
        {
            *o->value = (int)SendMessageW( o->ctl, TBM_GETPOS, 0, 0 );
            slider_text( o, text );
            SetWindowTextW( o->value_label, text );
            changed();
        }
        return 0;
    }

    case WM_DRAWITEM:
    {
        DRAWITEMSTRUCT *dis = (DRAWITEMSTRUCT *)lp;
        struct color_opt *c = find_color( (int)wp );

        if (c)
        {
            RECT r = dis->rcItem;
            HBRUSH swatch = CreateSolidBrush( *c->color );

            FrameRect( dis->hDC, &r, (HBRUSH)GetStockObject( BLACK_BRUSH ) );
            InflateRect( &r, -2, -2 );
            FillRect( dis->hDC, &r, swatch );
            DeleteObject( swatch );
            if (dis->itemState & ODS_DISABLED) DrawFocusRect( dis->hDC, &r );
            return TRUE;
        }
        break;
    }

    case WM_COMMAND:
    {
        int id = LOWORD( wp ), code = HIWORD( wp );
        struct opt *o = find_opt( id );
        struct color_opt *c = find_color( id );

        if (o)
        {
            if (o->kind == OPT_CHECK && code == BN_CLICKED)
            {
                *o->value = SendMessageW( o->ctl, BM_GETCHECK, 0, 0 ) == BST_CHECKED;
                changed();
            }
            else if (o->kind == OPT_COMBO && code == CBN_SELCHANGE)
            {
                LRESULT sel = SendMessageW( o->ctl, CB_GETCURSEL, 0, 0 );

                if (sel != CB_ERR) { *o->value = (int)sel; changed(); }
            }
            return 0;
        }
        if (c)
        {
            if (code == BN_CLICKED && ui_choose_color( hwnd, c->color ))
            {
                InvalidateRect( c->ctl, NULL, TRUE );
                changed();
            }
            return 0;
        }

        switch (id)
        {
        case ID_START_BROWSE:
        {
            static const WCHAR filter[] =
                L"Images (*.ico;*.bmp;*.png;*.jpg;*.jpeg;*.gif)\0*.ico;*.bmp;*.png;*.jpg;*.jpeg;*.gif\0"
                L"All files (*.*)\0*.*\0\0";
            WCHAR path[MAX_PATH];

            if (ui_browse_file( hwnd, path, ARRAY_SIZE(path), filter ))
            {
                lstrcpynW( tb_cfg.start_image, path, MAX_PATH );
                changed();
                sync_controls();
            }
            return 0;
        }
        case ID_START_DEFAULT:
            tb_cfg.start_image[0] = 0;
            changed();
            sync_controls();
            return 0;
        case ID_PIN_ADD:   browse_pin_target( FALSE ); return 0;
        case ID_TILE_ADD:  browse_pin_target( TRUE ); return 0;
        case ID_PIN_REMOVE:
        {
            LRESULT sel = SendMessageW( pin_list, LB_GETCURSEL, 0, 0 );

            if (sel != LB_ERR) { tb_pin_remove( (int)sel ); changed(); refresh_lists(); }
            return 0;
        }
        case ID_TILE_REMOVE:
        {
            LRESULT sel = SendMessageW( tile_list, LB_GETCURSEL, 0, 0 );

            if (sel != LB_ERR) { tb_tile_remove( (int)sel ); changed(); refresh_lists(); }
            return 0;
        }
        case ID_RESET:
            if (MessageBoxW( hwnd, L"Reset every taskbar, Start and appearance setting to its default?",
                             L"Reset settings", MB_YESNO | MB_ICONQUESTION ) == IDYES)
            {
                tb_settings_reset();
                tb_settings_apply();
                sync_controls();
            }
            return 0;
        case ID_CLOSE:
            DestroyWindow( hwnd );
            return 0;
        }
        return 0;
    }

    case WM_CLOSE:
        DestroyWindow( hwnd );
        return 0;

    case WM_DESTROY:
        win = tab = NULL;
        pin_list = tile_list = start_path_label = NULL;
        n_opts = n_colors = n_ctls = 0;
        if (gui_font) gui_font = NULL;       /* stock font, nothing to free */
        return 0;
    }
    return DefWindowProcW( hwnd, msg, wp, lp );
}

/* ------------------------------------------------------------------ */
/* entry point                                                          */
/* ------------------------------------------------------------------ */

void show_settings_window( HWND owner, int page )
{
    static BOOL registered;
    HINSTANCE inst = GetModuleHandleW( NULL );
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_TAB_CLASSES | ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    WCHAR title[64];
    RECT rc;
    int sw = GetSystemMetrics( SM_CXSCREEN ), sh = GetSystemMetrics( SM_CYSCREEN ), x, y;

    if (page < 0 || page >= PAGE_COUNT) page = 0;

    if (win)     /* already open: just switch page and bring it forward */
    {
        sync_controls();
        show_page( page );
        ShowWindow( win, SW_SHOW );
        SetForegroundWindow( win );
        return;
    }

    InitCommonControlsEx( &icc );

    if (!registered)
    {
        WNDCLASSEXW wc;

        memset( &wc, 0, sizeof(wc) );
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = settings_proc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW( NULL, (LPCWSTR)IDC_ARROW );
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = SETTINGS_CLASS;
        if (!RegisterClassExW( &wc )) return;
        registered = TRUE;
    }

    gui_font = (HFONT)GetStockObject( DEFAULT_GUI_FONT );
    row_h = sh >= 720 ? S( 28 ) : S( 23 );

    SetRect( &rc, 0, 0, S( 564 ), S( 8 ) + row_h * 17 + S( 60 ) + S( 10 ) + S( 28 ) + S( 10 ) );
    AdjustWindowRect( &rc, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE );
    x = max( 0, (sw - (rc.right - rc.left)) / 2 );
    y = max( 0, (sh - (rc.bottom - rc.top)) / 2 );

    if (!LoadStringW( NULL, IDS_TASKBAR_SETTINGS_TITLE, title, ARRAY_SIZE(title) ))
        lstrcpyW( title, L"Taskbar Settings" );

    win = NULL;
    CreateWindowExW( WS_EX_DLGMODALFRAME, SETTINGS_CLASS, title,
                     WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                     x, y, rc.right - rc.left, rc.bottom - rc.top, NULL, NULL, inst, NULL );
    if (!win) return;

    build_ui();
    sync_controls();
    show_page( page );
    ShowWindow( win, SW_SHOW );
    SetForegroundWindow( win );
}
