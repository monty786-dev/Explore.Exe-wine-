/*
 * Persistent settings for the taskbar, start panel and window theme.
 *
 * Everything lives under HKCU\Software\Wine\Explorer\Taskbar, next to the
 * desktop settings that desktop.c already keeps under Software\Wine\Explorer.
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

#include <wine/debug.h>

#include "explorer_private.h"
#include "resource.h"

WINE_DEFAULT_DEBUG_CHANNEL(explorer);

#define KEY_TASKBAR  L"Software\\Wine\\Explorer\\Taskbar"
#define KEY_PINNED   L"Software\\Wine\\Explorer\\Taskbar\\Pinned"
#define KEY_TILES    L"Software\\Wine\\Explorer\\Taskbar\\Tiles"

#define WIN10_ACCENT RGB(0,120,215)

struct tb_settings tb_cfg;

static BOOL pins_initialized;
static BOOL tiles_initialized;

/* set when the previous explorer start never reached "everything is up" */
BOOL tb_safe_mode;

/* ------------------------------------------------------------------ */
/* helpers                                                              */
/* ------------------------------------------------------------------ */

static int clamp_int( int value, int lo, int hi )
{
    return value < lo ? lo : (value > hi ? hi : value);
}

static BOOL read_dword( HKEY key, const WCHAR *name, DWORD *value )
{
    DWORD type, size = sizeof(*value);

    if (RegQueryValueExW( key, name, NULL, &type, (BYTE *)value, &size )) return FALSE;
    return type == REG_DWORD;
}

static void read_int( HKEY key, const WCHAR *name, int *dest, int lo, int hi )
{
    DWORD v;
    if (read_dword( key, name, &v )) *dest = clamp_int( (int)v, lo, hi );
}

static void read_bool( HKEY key, const WCHAR *name, BOOL *dest )
{
    DWORD v;
    if (read_dword( key, name, &v )) *dest = (v != 0);
}

static void read_color( HKEY key, const WCHAR *name, COLORREF *dest )
{
    DWORD v;
    if (read_dword( key, name, &v )) *dest = (COLORREF)(v & 0x00ffffff);
}

static void write_dword( HKEY key, const WCHAR *name, DWORD value )
{
    RegSetValueExW( key, name, 0, REG_DWORD, (const BYTE *)&value, sizeof(value) );
}

static void write_string( HKEY key, const WCHAR *name, const WCHAR *str )
{
    RegSetValueExW( key, name, 0, REG_SZ, (const BYTE *)str, (lstrlenW( str ) + 1) * sizeof(WCHAR) );
}

BOOL tb_is_horizontal(void)
{
    return tb_cfg.edge == TB_EDGE_BOTTOM || tb_cfg.edge == TB_EDGE_TOP;
}

/* ------------------------------------------------------------------ */
/* defaults                                                             */
/* ------------------------------------------------------------------ */

static void default_pins(void)
{
    WCHAR self[MAX_PATH];

    tb_cfg.pin_count = 0;
    if (GetModuleFileNameW( NULL, self, ARRAY_SIZE(self) ))
    {
        lstrcpynW( tb_cfg.pins[0], self, MAX_PATH );
        tb_cfg.pin_count = 1;
    }
}

static BOOL add_default_tile( const WCHAR *path, int size )
{
    WCHAR full[MAX_PATH];

    if (tb_cfg.tile_count >= TB_MAX_TILES) return FALSE;
    if (!ExpandEnvironmentStringsW( path, full, ARRAY_SIZE(full) )) return FALSE;
    if (GetFileAttributesW( full ) == INVALID_FILE_ATTRIBUTES) return FALSE;

    lstrcpynW( tb_cfg.tiles[tb_cfg.tile_count].path, full, MAX_PATH );
    tb_cfg.tiles[tb_cfg.tile_count].size = size;
    tb_cfg.tile_count++;
    return TRUE;
}

static void default_tiles(void)
{
    WCHAR self[MAX_PATH];

    tb_cfg.tile_count = 0;
    if (GetModuleFileNameW( NULL, self, ARRAY_SIZE(self) ))
    {
        lstrcpynW( tb_cfg.tiles[0].path, self, MAX_PATH );
        tb_cfg.tiles[0].size = TILE_WIDE;
        tb_cfg.tile_count = 1;
    }
    add_default_tile( L"%SystemRoot%\\system32\\control.exe",  TILE_MEDIUM );
    add_default_tile( L"%SystemRoot%\\system32\\notepad.exe",  TILE_MEDIUM );
    add_default_tile( L"%SystemRoot%\\system32\\cmd.exe",      TILE_MEDIUM );
    add_default_tile( L"%SystemRoot%\\system32\\regedit.exe",  TILE_MEDIUM );
    add_default_tile( L"%SystemRoot%\\system32\\winecfg.exe",  TILE_MEDIUM );
    add_default_tile( L"%SystemRoot%\\system32\\taskmgr.exe",  TILE_MEDIUM );
}

void tb_settings_defaults(void)
{
    memset( &tb_cfg, 0, sizeof(tb_cfg) );

    tb_cfg.edge                 = TB_EDGE_BOTTOM;
    tb_cfg.thickness            = 40;
    tb_cfg.length_pct           = 100;
    tb_cfg.placement            = TB_ALIGN_CENTER;
    tb_cfg.item_align           = TB_ALIGN_START;

    tb_cfg.always_on_top        = TRUE;
    tb_cfg.autohide             = FALSE;
    tb_cfg.autohide_delay       = 2;
    tb_cfg.reveal_enabled       = FALSE;
    tb_cfg.reveal_thickness     = 3;
    tb_cfg.reveal_length_pct    = 30;
    tb_cfg.reveal_align         = TB_ALIGN_CENTER;
    tb_cfg.reveal_color         = WIN10_ACCENT;

    tb_cfg.show_titles          = TRUE;
    tb_cfg.show_clock           = TRUE;
    tb_cfg.show_date            = TRUE;
    tb_cfg.show_desktop_btn     = TRUE;
    tb_cfg.show_tray            = TRUE;
    tb_cfg.separator            = 1;

    tb_cfg.style                = TB_STYLE_DARK;
    tb_cfg.custom_color         = FALSE;
    tb_cfg.color                = RGB(32,32,32);
    tb_cfg.transparency         = 0;
    tb_cfg.glass                = FALSE;
    tb_cfg.glass_blur           = 6;
    tb_cfg.accent               = WIN10_ACCENT;
    tb_cfg.indicator_mode       = TB_IND_CUSTOM;
    tb_cfg.indicator_color      = WIN10_ACCENT;
    tb_cfg.indicator_thickness  = 3;
    tb_cfg.indicator_length_pct = 100;

    tb_cfg.start_image[0]       = 0;

    tb_cfg.clock_zone           = TB_CLOCK_INDIA;
    tb_cfg.clock_offset_min     = 330;
    tb_cfg.clock_24h            = FALSE;
    tb_cfg.clock_seconds        = FALSE;
    tb_cfg.date_format          = 0;

    tb_cfg.classic_start        = FALSE;
    tb_cfg.builtin_fm           = FALSE;
    tb_cfg.window_theme         = TB_WINTHEME_OFF;

    default_pins();
    default_tiles();
}

/* ------------------------------------------------------------------ */
/* load                                                                 */
/* ------------------------------------------------------------------ */

/* reads "0","1",... REG_SZ values from a key; returns the number found */
static int read_string_list( HKEY key, WCHAR (*out)[MAX_PATH], int max )
{
    int i, count = 0;
    WCHAR name[16];
    DWORD size, type;

    for (i = 0; i < max; i++)
    {
        wsprintfW( name, L"%d", i );
        size = sizeof(out[count]);
        if (RegQueryValueExW( key, name, NULL, &type, (BYTE *)out[count], &size )) continue;
        if (type != REG_SZ || !out[count][0]) continue;
        out[count][MAX_PATH - 1] = 0;
        count++;
    }
    return count;
}

/* The risky options (anything that draws through new code paths or changes
 * system-wide colours) are switched off, so a bad combination can never lock
 * you in a crash loop. The bar position and the pins are kept. */
static void apply_safe_mode(void)
{
    WARN( "previous explorer start did not finish: using safe settings\n" );
    tb_safe_mode = TRUE;
    tb_cfg.glass          = FALSE;
    tb_cfg.transparency   = 0;
    tb_cfg.window_theme   = TB_WINTHEME_OFF;
    tb_cfg.classic_start  = TRUE;
    tb_cfg.start_image[0] = 0;
    tb_cfg.autohide       = FALSE;
    tb_cfg.length_pct     = 100;
    tb_cfg.thickness      = 40;
    tb_cfg.edge           = TB_EDGE_BOTTOM;
    tb_settings_save();
}

void tb_settings_load(void)
{
    HKEY key;
    DWORD size, type;
    BOOL crashed = FALSE;

    tb_settings_defaults();
    pins_initialized = tiles_initialized = FALSE;

    if (RegOpenKeyExW( HKEY_CURRENT_USER, KEY_TASKBAR, 0, KEY_READ, &key )) return;

    read_int( key, L"Edge",               &tb_cfg.edge, 0, 3 );
    read_int( key, L"Thickness",          &tb_cfg.thickness, 24, 128 );
    read_int( key, L"LengthPercent",      &tb_cfg.length_pct, 30, 100 );
    read_int( key, L"Placement",          &tb_cfg.placement, 0, 2 );
    read_int( key, L"ItemAlign",          &tb_cfg.item_align, 0, 2 );

    read_bool( key, L"AlwaysOnTop",       &tb_cfg.always_on_top );
    read_bool( key, L"AutoHide",          &tb_cfg.autohide );
    read_int( key, L"AutoHideDelay",      &tb_cfg.autohide_delay, 0, 30 );
    read_bool( key, L"RevealEnabled",     &tb_cfg.reveal_enabled );
    read_int( key, L"RevealThickness",    &tb_cfg.reveal_thickness, 1, 12 );
    read_int( key, L"RevealLengthPercent",&tb_cfg.reveal_length_pct, 5, 100 );
    read_int( key, L"RevealAlign",        &tb_cfg.reveal_align, 0, 2 );
    read_color( key, L"RevealColor",      &tb_cfg.reveal_color );

    read_bool( key, L"ShowTitles",        &tb_cfg.show_titles );
    read_bool( key, L"ShowClock",         &tb_cfg.show_clock );
    read_bool( key, L"ShowDate",          &tb_cfg.show_date );
    read_bool( key, L"ShowDesktopButton", &tb_cfg.show_desktop_btn );
    read_bool( key, L"ShowTray",          &tb_cfg.show_tray );
    read_int( key, L"Separator",          &tb_cfg.separator, 0, 3 );

    read_int( key, L"Style",              &tb_cfg.style, 0, 3 );
    read_bool( key, L"CustomColorOn",     &tb_cfg.custom_color );
    read_color( key, L"Color",            &tb_cfg.color );
    read_int( key, L"Transparency",       &tb_cfg.transparency, 0, 90 );
    read_bool( key, L"Glass",             &tb_cfg.glass );
    read_int( key, L"GlassBlur",          &tb_cfg.glass_blur, 1, 12 );
    read_color( key, L"Accent",           &tb_cfg.accent );
    read_int( key, L"IndicatorMode",      &tb_cfg.indicator_mode, 0, 2 );
    read_color( key, L"IndicatorColor",   &tb_cfg.indicator_color );
    read_int( key, L"IndicatorThickness", &tb_cfg.indicator_thickness, 1, 6 );
    read_int( key, L"IndicatorLength",    &tb_cfg.indicator_length_pct, 10, 100 );

    size = sizeof(tb_cfg.start_image) - sizeof(WCHAR);
    if (!RegQueryValueExW( key, L"StartImage", NULL, &type, (BYTE *)tb_cfg.start_image, &size ) &&
        type == REG_SZ)
        tb_cfg.start_image[size / sizeof(WCHAR)] = 0;
    else
        tb_cfg.start_image[0] = 0;

    read_int( key, L"ClockZone",          &tb_cfg.clock_zone, 0, 3 );
    read_int( key, L"ClockOffsetMinutes", &tb_cfg.clock_offset_min, -720, 840 );
    read_bool( key, L"Clock24h",          &tb_cfg.clock_24h );
    read_bool( key, L"ClockSeconds",      &tb_cfg.clock_seconds );
    read_int( key, L"DateFormat",         &tb_cfg.date_format, 0, 4 );

    read_bool( key, L"ClassicStart",      &tb_cfg.classic_start );
    read_bool( key, L"BuiltinFileManager",&tb_cfg.builtin_fm );
    read_int( key, L"WindowTheme",        &tb_cfg.window_theme, 0, 3 );

    {
        DWORD v;
        if (read_dword( key, L"PinsInitialized", &v ) && v) pins_initialized = TRUE;
        if (read_dword( key, L"TilesInitialized", &v ) && v) tiles_initialized = TRUE;
        if (read_dword( key, L"Booting", &v ) && v) crashed = TRUE;
    }
    RegCloseKey( key );

    if (pins_initialized)
    {
        tb_cfg.pin_count = 0;
        if (!RegOpenKeyExW( HKEY_CURRENT_USER, KEY_PINNED, 0, KEY_READ, &key ))
        {
            tb_cfg.pin_count = read_string_list( key, tb_cfg.pins, TB_MAX_PINS );
            RegCloseKey( key );
        }
    }

    if (tiles_initialized)
    {
        WCHAR (*tmp)[MAX_PATH] = malloc( sizeof(WCHAR) * MAX_PATH * TB_MAX_TILES );
        tb_cfg.tile_count = 0;
        if (tmp && !RegOpenKeyExW( HKEY_CURRENT_USER, KEY_TILES, 0, KEY_READ, &key ))
        {
            int i, n = read_string_list( key, tmp, TB_MAX_TILES );

            /* each entry is "<size>|<path>" */
            for (i = 0; i < n; i++)
            {
                const WCHAR *sep = wcschr( tmp[i], '|' );
                if (!sep || sep == tmp[i]) continue;
                tb_cfg.tiles[tb_cfg.tile_count].size = (tmp[i][0] == '1') ? TILE_WIDE : TILE_MEDIUM;
                lstrcpynW( tb_cfg.tiles[tb_cfg.tile_count].path, sep + 1, MAX_PATH );
                tb_cfg.tile_count++;
            }
            RegCloseKey( key );
        }
        free( tmp );
    }

    if (crashed) apply_safe_mode();
}

/* ------------------------------------------------------------------ */
/* save                                                                 */
/* ------------------------------------------------------------------ */

void tb_settings_save(void)
{
    HKEY key;

    if (RegCreateKeyExW( HKEY_CURRENT_USER, KEY_TASKBAR, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL ))
    {
        ERR( "failed to open/create the taskbar settings key\n" );
        return;
    }

    write_dword( key, L"Edge",               tb_cfg.edge );
    write_dword( key, L"Thickness",          tb_cfg.thickness );
    write_dword( key, L"LengthPercent",      tb_cfg.length_pct );
    write_dword( key, L"Placement",          tb_cfg.placement );
    write_dword( key, L"ItemAlign",          tb_cfg.item_align );

    write_dword( key, L"AlwaysOnTop",        tb_cfg.always_on_top );
    write_dword( key, L"AutoHide",           tb_cfg.autohide );
    write_dword( key, L"AutoHideDelay",      tb_cfg.autohide_delay );
    write_dword( key, L"RevealEnabled",      tb_cfg.reveal_enabled );
    write_dword( key, L"RevealThickness",    tb_cfg.reveal_thickness );
    write_dword( key, L"RevealLengthPercent",tb_cfg.reveal_length_pct );
    write_dword( key, L"RevealAlign",        tb_cfg.reveal_align );
    write_dword( key, L"RevealColor",        tb_cfg.reveal_color );

    write_dword( key, L"ShowTitles",         tb_cfg.show_titles );
    write_dword( key, L"ShowClock",          tb_cfg.show_clock );
    write_dword( key, L"ShowDate",           tb_cfg.show_date );
    write_dword( key, L"ShowDesktopButton",  tb_cfg.show_desktop_btn );
    write_dword( key, L"ShowTray",           tb_cfg.show_tray );
    write_dword( key, L"Separator",          tb_cfg.separator );

    write_dword( key, L"Style",              tb_cfg.style );
    write_dword( key, L"CustomColorOn",      tb_cfg.custom_color );
    write_dword( key, L"Color",              tb_cfg.color );
    write_dword( key, L"Transparency",       tb_cfg.transparency );
    write_dword( key, L"Glass",              tb_cfg.glass );
    write_dword( key, L"GlassBlur",          tb_cfg.glass_blur );
    write_dword( key, L"Accent",             tb_cfg.accent );
    write_dword( key, L"IndicatorMode",      tb_cfg.indicator_mode );
    write_dword( key, L"IndicatorColor",     tb_cfg.indicator_color );
    write_dword( key, L"IndicatorThickness", tb_cfg.indicator_thickness );
    write_dword( key, L"IndicatorLength",    tb_cfg.indicator_length_pct );

    write_string( key, L"StartImage",        tb_cfg.start_image );

    write_dword( key, L"ClockZone",          tb_cfg.clock_zone );
    write_dword( key, L"ClockOffsetMinutes", (DWORD)tb_cfg.clock_offset_min );
    write_dword( key, L"Clock24h",           tb_cfg.clock_24h );
    write_dword( key, L"ClockSeconds",       tb_cfg.clock_seconds );
    write_dword( key, L"DateFormat",         tb_cfg.date_format );

    write_dword( key, L"ClassicStart",       tb_cfg.classic_start );
    write_dword( key, L"BuiltinFileManager", tb_cfg.builtin_fm );
    write_dword( key, L"WindowTheme",        tb_cfg.window_theme );

    write_dword( key, L"PinsInitialized",    pins_initialized );
    write_dword( key, L"TilesInitialized",   tiles_initialized );

    RegCloseKey( key );
}

void tb_pins_save(void)
{
    HKEY key;
    WCHAR name[16];
    int i;

    pins_initialized = TRUE;
    RegDeleteKeyW( HKEY_CURRENT_USER, KEY_PINNED );
    if (!RegCreateKeyExW( HKEY_CURRENT_USER, KEY_PINNED, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL ))
    {
        for (i = 0; i < tb_cfg.pin_count; i++)
        {
            wsprintfW( name, L"%d", i );
            write_string( key, name, tb_cfg.pins[i] );
        }
        RegCloseKey( key );
    }
    tb_settings_save();   /* persists PinsInitialized */
}

void tb_tiles_save(void)
{
    HKEY key;
    WCHAR name[16];
    WCHAR *value;
    int i;

    tiles_initialized = TRUE;
    RegDeleteKeyW( HKEY_CURRENT_USER, KEY_TILES );
    if (!(value = malloc( (MAX_PATH + 4) * sizeof(WCHAR) ))) return;

    if (!RegCreateKeyExW( HKEY_CURRENT_USER, KEY_TILES, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL ))
    {
        for (i = 0; i < tb_cfg.tile_count; i++)
        {
            wsprintfW( name, L"%d", i );
            value[0] = tb_cfg.tiles[i].size == TILE_WIDE ? '1' : '0';
            value[1] = '|';
            lstrcpynW( value + 2, tb_cfg.tiles[i].path, MAX_PATH );
            write_string( key, name, value );
        }
        RegCloseKey( key );
    }
    free( value );
    tb_settings_save();
}

/* "Booting" stays 1 in the registry until the taskbar has been up for a few
 * seconds; if explorer dies before that, the next start uses safe settings. */
static void set_boot_flag( DWORD value )
{
    HKEY key;

    if (RegCreateKeyExW( HKEY_CURRENT_USER, KEY_TASKBAR, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL )) return;
    write_dword( key, L"Booting", value );
    RegCloseKey( key );
}

void tb_boot_begin(void) { set_boot_flag( 1 ); }
void tb_boot_ok(void)    { set_boot_flag( 0 ); }

void tb_settings_reset(void)
{
    tb_settings_defaults();
    pins_initialized = tiles_initialized = FALSE;
    tb_settings_save();
    tb_pins_save();
    tb_tiles_save();
}

/* ------------------------------------------------------------------ */
/* list editing                                                         */
/* ------------------------------------------------------------------ */

BOOL tb_pin_add( const WCHAR *path )
{
    int i;

    if (!path || !path[0] || tb_cfg.pin_count >= TB_MAX_PINS) return FALSE;
    for (i = 0; i < tb_cfg.pin_count; i++)
        if (!lstrcmpiW( tb_cfg.pins[i], path )) return FALSE;   /* already pinned */

    lstrcpynW( tb_cfg.pins[tb_cfg.pin_count++], path, MAX_PATH );
    tb_pins_save();
    return TRUE;
}

void tb_pin_remove( int index )
{
    if (index < 0 || index >= tb_cfg.pin_count) return;
    memmove( tb_cfg.pins[index], tb_cfg.pins[index + 1],
             (tb_cfg.pin_count - index - 1) * sizeof(tb_cfg.pins[0]) );
    tb_cfg.pin_count--;
    tb_pins_save();
}

BOOL tb_tile_add( const WCHAR *path )
{
    int i;

    if (!path || !path[0] || tb_cfg.tile_count >= TB_MAX_TILES) return FALSE;
    for (i = 0; i < tb_cfg.tile_count; i++)
        if (!lstrcmpiW( tb_cfg.tiles[i].path, path )) return FALSE;

    lstrcpynW( tb_cfg.tiles[tb_cfg.tile_count].path, path, MAX_PATH );
    tb_cfg.tiles[tb_cfg.tile_count].size = TILE_MEDIUM;
    tb_cfg.tile_count++;
    tb_tiles_save();
    return TRUE;
}

void tb_tile_remove( int index )
{
    if (index < 0 || index >= tb_cfg.tile_count) return;
    memmove( &tb_cfg.tiles[index], &tb_cfg.tiles[index + 1],
             (tb_cfg.tile_count - index - 1) * sizeof(tb_cfg.tiles[0]) );
    tb_cfg.tile_count--;
    tb_tiles_save();
}

void tb_tile_move( int index, int delta )
{
    struct tb_tile tmp;
    int target = index + delta;

    if (index < 0 || index >= tb_cfg.tile_count) return;
    if (target < 0 || target >= tb_cfg.tile_count) return;
    tmp = tb_cfg.tiles[index];
    tb_cfg.tiles[index] = tb_cfg.tiles[target];
    tb_cfg.tiles[target] = tmp;
    tb_tiles_save();
}

/* ------------------------------------------------------------------ */
/* colours                                                              */
/* ------------------------------------------------------------------ */

COLORREF tb_base_color(void)
{
    if (tb_cfg.custom_color) return tb_cfg.color;

    switch (tb_cfg.style)
    {
    case TB_STYLE_LIGHT:   return RGB(238,238,238);
    case TB_STYLE_ACCENT:  return tb_cfg.accent;
    case TB_STYLE_CLASSIC: return GetSysColor( COLOR_3DFACE );
    default:               return RGB(32,32,32);
    }
}

COLORREF tb_text_color(void)
{
    return ui_luma( tb_base_color() ) > 150 ? RGB(24,24,24) : RGB(255,255,255);
}

/* ------------------------------------------------------------------ */
/* window frame colours ("Windows 10 style" title bars)                 */
/* ------------------------------------------------------------------ */

static const int theme_elements[] =
{
    COLOR_ACTIVECAPTION, COLOR_INACTIVECAPTION, COLOR_CAPTIONTEXT, COLOR_INACTIVECAPTIONTEXT,
    COLOR_GRADIENTACTIVECAPTION, COLOR_GRADIENTINACTIVECAPTION,
    COLOR_ACTIVEBORDER, COLOR_INACTIVEBORDER, COLOR_WINDOWFRAME, COLOR_3DFACE
};

static COLORREF saved_colors[ARRAY_SIZE(theme_elements)];
static BOOL     saved_valid;
static BOOL     theme_applied;
static int      last_theme = -1;
static COLORREF last_accent;

void apply_window_theme(void)
{
    COLORREF colors[ARRAY_SIZE(theme_elements)];
    COLORREF cap, cap_text, inactive, inactive_text, border;
    unsigned int i;

    /* settings apply is called on every slider tick: only touch the system
     * colours (which broadcasts to every window) when the theme really changed */
    if (tb_cfg.window_theme == last_theme &&
        (tb_cfg.window_theme != TB_WINTHEME_ACCENT || tb_cfg.accent == last_accent))
        return;
    last_theme = tb_cfg.window_theme;
    last_accent = tb_cfg.accent;

    if (!saved_valid)
    {
        for (i = 0; i < ARRAY_SIZE(theme_elements); i++)
            saved_colors[i] = GetSysColor( theme_elements[i] );
        saved_valid = TRUE;
    }

    if (tb_cfg.window_theme == TB_WINTHEME_OFF)
    {
        if (theme_applied)
        {
            SetSysColors( ARRAY_SIZE(theme_elements), theme_elements, saved_colors );
            theme_applied = FALSE;
        }
        return;
    }

    switch (tb_cfg.window_theme)
    {
    case TB_WINTHEME_DARK:
        cap = RGB(32,32,32);   cap_text = RGB(255,255,255);
        inactive = RGB(43,43,43); inactive_text = RGB(150,150,150);
        border = RGB(60,60,60);
        break;
    case TB_WINTHEME_ACCENT:
        cap = tb_cfg.accent;   cap_text = ui_luma( cap ) > 160 ? RGB(0,0,0) : RGB(255,255,255);
        inactive = RGB(255,255,255); inactive_text = RGB(120,120,120);
        border = tb_cfg.accent;
        break;
    default: /* light */
        cap = RGB(255,255,255); cap_text = RGB(0,0,0);
        inactive = RGB(255,255,255); inactive_text = RGB(150,150,150);
        border = RGB(120,120,120);
        break;
    }

    colors[0] = cap;       colors[1] = inactive;
    colors[2] = cap_text;  colors[3] = inactive_text;
    colors[4] = cap;       colors[5] = inactive;      /* no gradient */
    colors[6] = border;    colors[7] = RGB(170,170,170);
    colors[8] = border;
    colors[9] = RGB(240,240,240);

    SystemParametersInfoW( SPI_SETGRADIENTCAPTIONS, 0, (PVOID)(INT_PTR)FALSE, 0 );
    SetSysColors( ARRAY_SIZE(theme_elements), theme_elements, colors );
    theme_applied = TRUE;
}

/* ------------------------------------------------------------------ */
/* apply                                                                */
/* ------------------------------------------------------------------ */

void tb_settings_apply(void)
{
    tb_settings_save();
    apply_window_theme();
    taskbar_settings_changed();
    startpanel_settings_changed();
}
