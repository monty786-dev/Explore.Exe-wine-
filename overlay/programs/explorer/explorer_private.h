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

/* taskbar settings dialog (settingswnd.c) <-> taskbar (systray.c)
 *
 * accent_color_mode: 0 = default Windows accent color, 1 = fixed
 * user-chosen color (accent_color), 2 = stable color derived from each
 * running window's HWND (so the same app's button is always the same
 * color, without needing to analyze its icon's pixels). */
struct taskbar_settings
{
    int height;                /* px, clamped 24-96 */
    BOOL autohide;
    int reveal_width;          /* px, clamped 1-10 */
    int reveal_align;          /* 0=left, 1=center, 2=right */
    int autohide_delay;        /* seconds before hiding once the mouse
                                 * leaves, clamped 0-5 */
    BOOL always_on_top;
    BOOL icon_only;            /* TRUE = icon only, FALSE = icon + title */
    int opacity;                /* 0-255, applied via a layered window */
    COLORREF taskbar_color;
    int accent_thickness;      /* px, clamped 1-6 */
    int accent_color_mode;
    COLORREF accent_color;
    WCHAR start_icon_path[MAX_PATH]; /* empty = built-in default icon */
    int icon_size;              /* px, 0 = default (16 app / 20 start) */

    /* reveal strip: deliberately independent from the taskbar's own look */
    COLORREF reveal_color;
    int reveal_opacity;         /* 0-255; 0 = fully invisible but still hoverable */
    int reveal_span;            /* px, how wide along the dock edge */
};

extern void show_taskbar_settings( HWND owner );
extern void get_taskbar_settings( struct taskbar_settings *settings );
extern void apply_taskbar_settings( const struct taskbar_settings *settings );
extern HICON create_default_start_icon(void);

#endif  /* __WINE_EXPLORER_PRIVATE_H */
