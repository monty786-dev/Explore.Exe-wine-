/*
 * Explorer private definitions
 *
 * Copyright 2006 Alexandre Julliard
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

#ifndef __WINE_EXPLORER_PRIVATE_H
#define __WINE_EXPLORER_PRIVATE_H

extern void manage_desktop( WCHAR *arg );
extern void initialize_systray( BOOL using_root, BOOL enable_shell, BOOL show_systray, BOOL no_tray_items );
extern void initialize_appbar(void);
extern void handle_parent_notify( HWND hwnd, WPARAM wp );
extern void do_startmenu( HWND owner );
extern LRESULT menu_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
extern void open_file_manager( const WCHAR *path );   /* startmenu.c: new file-manager window */

/* ------------------------------------------------------------------ */
/* settings.c : persistent taskbar / start panel / theme settings       */
/* ------------------------------------------------------------------ */

enum { TB_EDGE_BOTTOM, TB_EDGE_TOP, TB_EDGE_LEFT, TB_EDGE_RIGHT };
enum { TB_STYLE_DARK, TB_STYLE_LIGHT, TB_STYLE_ACCENT, TB_STYLE_CLASSIC };
enum { TB_ALIGN_START, TB_ALIGN_CENTER, TB_ALIGN_END };
enum { TB_IND_ICON, TB_IND_RANDOM, TB_IND_CUSTOM };
enum { TB_CLOCK_INDIA, TB_CLOCK_SYSTEM, TB_CLOCK_UTC, TB_CLOCK_CUSTOM };
enum { TB_WINTHEME_OFF, TB_WINTHEME_LIGHT, TB_WINTHEME_DARK, TB_WINTHEME_ACCENT };

#define TB_MAX_PINS   24
#define TB_MAX_TILES  36

#define TILE_MEDIUM 0
#define TILE_WIDE   1

struct tb_tile
{
    WCHAR path[MAX_PATH];
    int   size;            /* TILE_MEDIUM / TILE_WIDE */
};

struct tb_settings
{
    /* geometry */
    int      edge;                 /* TB_EDGE_* */
    int      thickness;            /* 24..128: height (top/bottom) or width (left/right) */
    int      length_pct;           /* 30..100: length of the bar along its edge */
    int      placement;            /* TB_ALIGN_*: where a shortened bar sits on its edge */
    int      item_align;           /* TB_ALIGN_*: start button / pins / running apps inside the bar */

    /* behaviour */
    BOOL     always_on_top;        /* above maximized / fullscreen windows */
    BOOL     autohide;
    int      autohide_delay;       /* seconds before hiding again, 0..30 */
    BOOL     reveal_enabled;       /* draw a visible reveal bar while hidden */
    int      reveal_thickness;     /* 1..12 px */
    int      reveal_length_pct;    /* 5..100 */
    int      reveal_align;         /* TB_ALIGN_* */
    COLORREF reveal_color;

    /* elements */
    BOOL     show_titles;          /* icon + title instead of icon only */
    BOOL     show_clock;
    BOOL     show_date;
    BOOL     show_desktop_btn;
    BOOL     show_tray;
    int      separator;            /* 0 none, 1 thin, 2 medium, 3 bold */

    /* look */
    int      style;                /* TB_STYLE_* */
    BOOL     custom_color;
    COLORREF color;
    int      transparency;         /* 0..90 percent */
    BOOL     glass;                /* "liquid glass" */
    int      glass_blur;           /* 1..12 */
    COLORREF accent;               /* accent colour (Start highlight, tiles) */
    int      indicator_mode;       /* TB_IND_* */
    COLORREF indicator_color;
    int      indicator_thickness;  /* 1..6 px */
    int      indicator_length_pct; /* 10..100 */

    /* start button */
    WCHAR    start_image[MAX_PATH];/* empty = built-in 9 box logo */

    /* clock */
    int      clock_zone;           /* TB_CLOCK_* */
    int      clock_offset_min;     /* TB_CLOCK_CUSTOM only */
    BOOL     clock_24h;
    BOOL     clock_seconds;
    int      date_format;          /* 0..4 */

    /* start panel */
    BOOL     classic_start;        /* use the old popup menu instead of the panel */

    /* file manager */
    BOOL     builtin_fm;           /* TRUE: always use Wine's built-in File Explorer window */

    /* window frames */
    int      window_theme;         /* TB_WINTHEME_* */

    /* lists */
    int      pin_count;
    WCHAR    pins[TB_MAX_PINS][MAX_PATH];
    int      tile_count;
    struct tb_tile tiles[TB_MAX_TILES];
};

extern struct tb_settings tb_cfg;

extern void tb_settings_defaults(void);
extern void tb_settings_load(void);
extern void tb_settings_save(void);
extern void tb_settings_reset(void);
extern void tb_settings_apply(void);        /* save + push into running taskbar / start panel */
extern void tb_pins_save(void);
extern void tb_tiles_save(void);
extern BOOL tb_pin_add( const WCHAR *path );
extern void tb_pin_remove( int index );
extern BOOL tb_tile_add( const WCHAR *path );
extern void tb_tile_remove( int index );
extern void tb_tile_move( int index, int delta );
extern COLORREF tb_base_color(void);        /* effective taskbar colour */
extern COLORREF tb_text_color(void);        /* readable text colour on tb_base_color() */
extern BOOL tb_is_horizontal(void);
extern void apply_window_theme(void);
extern BOOL tb_safe_mode;                   /* last start did not finish: safe settings in use */
extern void tb_boot_begin(void);            /* mark "starting" */
extern void tb_boot_ok(void);               /* mark "started fine" */

/* ------------------------------------------------------------------ */
/* uiutil.c : drawing helpers shared by taskbar / start panel / dialogs */
/* ------------------------------------------------------------------ */

struct ui_canvas
{
    HDC     dc;
    HBITMAP bmp;
    HGDIOBJ old;
    DWORD  *bits;                  /* top-down 32bpp BGRA */
    int     w, h;
};

#define UI_ARGB_SIZE_MAX 128

extern int      ui_dpi(void);
extern int      ui_scale( int value );
extern HFONT    ui_create_font( int height_px, int weight );
extern COLORREF ui_blend( COLORREF a, COLORREF b, int pct_b );
extern int      ui_luma( COLORREF c );
extern COLORREF ui_icon_color( HICON icon );
extern COLORREF ui_hash_color( UINT_PTR seed );
extern BOOL     ui_canvas_resize( struct ui_canvas *c, int w, int h );
extern void     ui_canvas_free( struct ui_canvas *c );
extern void     ui_fill( struct ui_canvas *c, const RECT *rc, COLORREF color, int alpha );
extern void     ui_fill_gradient( struct ui_canvas *c, const RECT *rc, COLORREF color, int alpha0, int alpha1, BOOL vertical );
extern void     ui_box_blur( struct ui_canvas *c, int radius );
extern void     ui_blend_argb( struct ui_canvas *c, int x, int y, const DWORD *src, int sw, int sh );
extern HICON    ui_file_icon( const WCHAR *path, BOOL large );
extern BOOL     ui_load_image_argb( const WCHAR *file, int size, DWORD *out );
extern void     ui_default_logo_argb( int size, COLORREF color, DWORD *out );
extern BOOL     ui_choose_color( HWND owner, COLORREF *color );
extern BOOL     ui_browse_file( HWND owner, WCHAR *path, int len, const WCHAR *filter );
extern void     ui_display_name( const WCHAR *path, WCHAR *out, int len );
extern BOOL     ui_expand_path( const WCHAR *in, WCHAR *out, int len );
extern BOOL     ui_window_exe_path( HWND hwnd, WCHAR *out, int len );

enum { GLYPH_POWER, GLYPH_GEAR, GLYPH_DOC, GLYPH_PICTURE, GLYPH_FOLDER, GLYPH_USER,
       GLYPH_SEARCH, GLYPH_MENU };
extern void ui_draw_glyph( HDC hdc, int kind, int cx, int cy, int size, COLORREF color );

/* ------------------------------------------------------------------ */
/* taskbar.c <-> systray.c                                              */
/* ------------------------------------------------------------------ */

extern void taskbar_init( HWND hwnd );
extern void taskbar_show(void);
extern void taskbar_sync(void);
extern void taskbar_window_created( HWND hwnd );
extern void taskbar_window_destroyed( HWND hwnd );
extern BOOL taskbar_handle_message( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT *result );
extern BOOL taskbar_icon_pos( int index, POINT *pos, BOOL *visible );
extern void taskbar_erase_child( HWND child, HDC hdc );
extern void taskbar_settings_changed(void);
extern BOOL taskbar_get_start_rect( RECT *rect );       /* screen coords */
extern BOOL taskbar_get_bar_rect( RECT *rect );         /* screen coords */
extern BOOL taskbar_is_hidden(void);
extern void taskbar_set_menu_active( BOOL active );

extern unsigned int systray_get_count(void);
extern void systray_relayout_icons(void);

/* ------------------------------------------------------------------ */
/* startpanel.c / settingswnd.c                                         */
/* ------------------------------------------------------------------ */

extern BOOL show_start_panel( HWND owner );             /* FALSE: use classic menu */
extern void hide_start_panel(void);
extern BOOL start_panel_visible(void);
extern void startpanel_settings_changed(void);

#define SETTINGS_PAGE_TASKBAR   0
#define SETTINGS_PAGE_LOOK      1
#define SETTINGS_PAGE_CLOCK     2
#define SETTINGS_PAGE_START     3
#define SETTINGS_PAGE_WINDOWS   4
#define SETTINGS_PAGE_PINS      5

extern void show_settings_window( HWND owner, int page );
extern void settings_window_sync(void);          /* refresh the controls after an outside change */

#endif  /* __WINE_EXPLORER_PRIVATE_H */
