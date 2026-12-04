/*
 * Copyright (C) 2004 Mike Hearn, for CodeWeavers
 * Copyright (C) 2005 Robert Shearman
 * Copyright (C) 2008 Alexandre Julliard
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

#include <assert.h>

#include <windows.h>
#include <ntuser.h>
#include <commctrl.h>
#include <shellapi.h>

#include <wine/debug.h>
#include <wine/list.h>

#include "explorer_private.h"
#include "resource.h"

WINE_DEFAULT_DEBUG_CHANNEL(systray);

#define TRAY_MINIMIZE_ALL 419
#define TRAY_MINIMIZE_ALL_UNDO 416

struct notify_data_icon
{
    /* data for the icon bitmap */
    UINT width;
    UINT height;
    UINT planes;
    UINT bpp;
};

struct notify_data  /* platform-independent format for NOTIFYICONDATA */
{
    LONG  hWnd;
    UINT  uID;
    UINT  uFlags;
    UINT  uCallbackMessage;
    struct notify_data_icon icon_info; /* systray icon bitmap info */
    WCHAR szTip[128];
    DWORD dwState;
    DWORD dwStateMask;
    WCHAR szInfo[256];
    union {
        UINT uTimeout;
        UINT uVersion;
    } u;
    WCHAR szInfoTitle[64];
    DWORD dwInfoFlags;
    GUID  guidItem;
    struct notify_data_icon balloon_icon_info; /* balloon icon bitmap info */
    BYTE icon_data[];
};

#define ICON_DISPLAY_HIDDEN -1
#define ICON_DISPLAY_DOCKED -2

/* an individual systray icon, unpacked from the NOTIFYICONDATA and always in unicode */
struct icon
{
    struct list    entry;
    HICON          image;    /* the image to render */
    HWND           owner;    /* the HWND passed in to the Shell_NotifyIcon call */
    HWND           window;   /* the adaptor window */
    BOOL           layered;  /* whether we are using a layered window */
    HWND           tooltip;  /* Icon tooltip */
    UINT           state;    /* state flags */
    UINT           id;       /* the unique id given by the app */
    UINT           callback_message;
    int            display;  /* index in display list, or -1 if hidden */
    WCHAR          tiptext[128]; /* Tooltip text. If empty => tooltip disabled */
    WCHAR          info_text[256];  /* info balloon text */
    WCHAR          info_title[64];  /* info balloon title */
    UINT           info_flags;      /* flags for info balloon */
    UINT           info_timeout;    /* timeout for info balloon */
    HICON          info_icon;       /* info balloon icon */
    UINT           version;         /* notify icon api version */
};

static struct list icon_list = LIST_INIT( icon_list );

struct taskbar_button
{
    struct list entry;
    HWND        hwnd;
    HWND        button;
    BOOL        active;
    BOOL        visible;
    HICON       fallback_icon;   /* from the exe file, cached; see get_button_icon() */
    BOOL        fallback_tried;  /* so a failed lookup isn't retried every paint */
};

static struct list taskbar_buttons = LIST_INIT( taskbar_buttons );

/* tracks exactly which windows "Show Desktop" minimized, so a second click
 * restores only those, not anything the user had already minimized */
struct minimized_window
{
    struct list entry;
    HWND hwnd;
};
static struct list desktop_minimized_list = LIST_INIT( desktop_minimized_list );
static BOOL desktop_shown;

static HWND tray_window;

static unsigned int nb_displayed;

static BOOL enable_taskbar; /* show full taskbar, with dedicated systray area */
static BOOL show_systray; /* show a standalone systray window */
static BOOL enable_dock; /* allow systray icons to be docked in the host systray */
static BOOL no_tray_items; /* hide the systray and all systray icons */

static int icon_cx, icon_cy, tray_width, tray_height;
static int start_button_width, taskbar_button_width;
static WCHAR start_label[50];

static struct icon *balloon_icon;
static HWND balloon_window;
static POINT balloon_pos;
static HICON start_icon;

/* user-adjustable taskbar settings (height/auto-hide/reveal strip) */
static int  taskbar_height_setting;   /* 0 = auto size from font metrics */
static BOOL autohide_enabled;
static int  reveal_width_setting = 2; /* pixels */
static int  reveal_align_setting;     /* 0=left, 1=center, 2=right */
static BOOL taskbar_autohidden;       /* currently collapsed to the reveal strip */
static BOOL height_dragging;          /* user is dragging the top edge to resize */
static int  height_drag_start_y;
static int  height_drag_start_height;
static int  autohide_delay_setting;   /* seconds, 0-5, before auto-hiding */
static int  outside_ticks;            /* consecutive poll ticks with cursor outside */

static BOOL     always_on_top_setting = TRUE;
static BOOL     icon_only_setting;
static int      taskbar_opacity_setting = 255;          /* 0-255 */
static COLORREF taskbar_color_setting;                  /* set to WIN10_TASKBAR_BG below */
static int      accent_thickness_setting = 3;           /* px */
static int      accent_color_mode_setting;              /* 0=default,1=fixed,2=per-app */
static COLORREF accent_color_setting;                   /* set to WIN10_ACCENT_COLOR below */
static WCHAR    start_icon_path_setting[MAX_PATH];       /* empty = built-in default icon */
static int      taskbar_icon_size_setting;               /* px, 0 = default (16 app / 20 start) */

/* reveal strip: independent from the taskbar's own look, since it's a
 * separate, deliberately minimal hover-trigger surface */
static COLORREF reveal_color_setting;        /* set to WIN10_TASKBAR_BG below */
static int      reveal_opacity_setting = 255;/* 0-255, 0 = fully invisible but still hoverable */
static int      reveal_span_setting = 220;   /* px, how wide along the dock edge */

#define CLOCK_BUTTON_ID        ((UINT_PTR)1)
#define SHOW_DESKTOP_BUTTON_ID ((UINT_PTR)2)
#define NOTIFY_CHEVRON_ID      ((UINT_PTR)3)
#define CLOCK_WIDTH   70
#define SHOW_DESKTOP_WIDTH 10
#define NOTIFY_CHEVRON_WIDTH 18
#define CLOCK_TIMER_ID 11
#define RIGHT_ELEMENTS_WIDTH (SHOW_DESKTOP_WIDTH + CLOCK_WIDTH + NOTIFY_CHEVRON_WIDTH)

static HWND clock_button, show_desktop_button, notify_chevron_button;

#define TASKBAR_MIN_HEIGHT   24
#define TASKBAR_MAX_HEIGHT   96

/* Windows 10 style flat taskbar colors (dark theme) */
#define WIN10_TASKBAR_BG        RGB(32,32,32)
#define WIN10_BUTTON_ACTIVE_BG  RGB(60,60,60)
#define WIN10_BUTTON_PRESSED_BG RGB(80,80,80)
#define WIN10_ACCENT_COLOR      RGB(0,120,215)
#define WIN10_TEXT_COLOR        RGB(255,255,255)
#define TASKBAR_DRAG_BORDER   4   /* pixels of hit-test area on the top edge */
#define AUTOHIDE_POLL_TIMER   10
#define AUTOHIDE_POLL_MS     150

#define MIN_DISPLAYED 8
#define ICON_BORDER  2

#define BALLOON_CREATE_TIMER 1
#define BALLOON_SHOW_TIMER   2

#define BALLOON_CREATE_TIMEOUT   2000
#define BALLOON_SHOW_MIN_TIMEOUT 10000
#define BALLOON_SHOW_MAX_TIMEOUT 30000

#define WM_POPUPSYSTEMMENU  0x0313

static LRESULT WINAPI shell_traywnd_proc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam );
static LRESULT WINAPI tray_icon_wndproc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam );

static void show_icon( struct icon *icon );
static void hide_icon( struct icon *icon );
static BOOL delete_icon( struct icon *icon );

static void load_taskbar_settings(void);
static void save_taskbar_settings(void);
extern HICON create_default_start_icon(void);
static void reload_start_icon(void);
static void get_reveal_rect( RECT *rect );
static void collapse_taskbar(void);
static void expand_taskbar(void);
static void CALLBACK autohide_poll( HWND hwnd, UINT msg, UINT_PTR id, DWORD time );
static void update_autohide_state(void);

static WNDCLASSEXW shell_traywnd_class =
{
    .cbSize = sizeof(WNDCLASSEXW),
    .style = CS_DBLCLKS | CS_HREDRAW,
    .lpfnWndProc = shell_traywnd_proc,
    .hbrBackground = (HBRUSH)COLOR_WINDOW,
    .lpszClassName = L"Shell_TrayWnd",
};
static WNDCLASSEXW tray_icon_class =
{
    .cbSize = sizeof(WNDCLASSEXW),
    .style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS,
    .lpfnWndProc = tray_icon_wndproc,
    .lpszClassName = L"__wine_tray_icon",
};

static void do_hide_systray(void);
static void do_show_systray(void);

/* Retrieves icon record by owner window and ID */
static struct icon *get_icon(HWND owner, UINT id)
{
    struct icon *this;

    /* search for the icon */
    LIST_FOR_EACH_ENTRY( this, &icon_list, struct icon, entry )
        if ((this->id == id) && (this->owner == owner)) return this;

    return NULL;
}

static void init_common_controls(void)
{
    static BOOL initialized = FALSE;

    if (!initialized)
    {
        INITCOMMONCONTROLSEX init_tooltip;

        init_tooltip.dwSize = sizeof(INITCOMMONCONTROLSEX);
        init_tooltip.dwICC = ICC_TAB_CLASSES|ICC_STANDARD_CLASSES;

        InitCommonControlsEx(&init_tooltip);
        initialized = TRUE;
    }
}

/* Creates tooltip window for icon. */
static void create_tooltip(struct icon *icon)
{
    TTTOOLINFOW ti;

    init_common_controls();
    icon->tooltip = CreateWindowExW( WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_ALWAYSTIP,
                                     CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                     icon->window, NULL, NULL, NULL );

    ZeroMemory(&ti, sizeof(ti));
    ti.cbSize = sizeof(TTTOOLINFOW);
    ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
    ti.hwnd = icon->window;
    ti.uId = (UINT_PTR)icon->window;
    ti.lpszText = icon->tiptext;
    SendMessageW(icon->tooltip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
}

static void set_balloon_position( struct icon *icon )
{
    RECT rect;
    POINT pos;

    GetWindowRect( icon->window, &rect );
    pos.x = (rect.left + rect.right) / 2;
    pos.y = (rect.top + rect.bottom) / 2;
    SendMessageW( balloon_window, TTM_TRACKPOSITION, 0, MAKELONG( pos.x, pos.y ));
}

static void update_systray_balloon_position(void)
{
    RECT rect;
    POINT pos;

    if (!balloon_icon) return;
    GetWindowRect( balloon_icon->window, &rect );
    pos.x = (rect.left + rect.right) / 2;
    pos.y = (rect.top + rect.bottom) / 2;
    if (pos.x == balloon_pos.x && pos.y == balloon_pos.y) return; /* nothing changed */
    balloon_pos = pos;
    SendMessageW( balloon_window, TTM_TRACKPOSITION, 0, MAKELONG( pos.x, pos.y ));
}

static void balloon_create_timer( struct icon *icon )
{
    TTTOOLINFOW ti;

    init_common_controls();
    balloon_window = CreateWindowExW( WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL,
                                      WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX | TTS_BALLOON | TTS_CLOSE,
                                      CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                      icon->window, NULL, NULL, NULL );

    memset( &ti, 0, sizeof(ti) );
    ti.cbSize = sizeof(TTTOOLINFOW);
    ti.hwnd = icon->window;
    ti.uId = (UINT_PTR)icon->window;
    ti.uFlags = TTF_TRACK | TTF_IDISHWND;
    ti.lpszText = icon->info_text;
    SendMessageW( balloon_window, TTM_ADDTOOLW, 0, (LPARAM)&ti );
    if ((icon->info_flags & NIIF_ICONMASK) == NIIF_USER)
    {
        SendMessageW( balloon_window, TTM_SETTITLEW, (WPARAM)icon->info_icon, (LPARAM)icon->info_title );
    }
    else
    {
        UINT info_flags_wparam = icon->info_flags & NIIF_ERROR;

        if (icon->info_flags & NIIF_LARGEICON)
            info_flags_wparam += TTI_ERROR;
        SendMessageW( balloon_window, TTM_SETTITLEW, info_flags_wparam, (LPARAM)icon->info_title );
    }
    balloon_icon = icon;
    balloon_pos.x = balloon_pos.y = MAXLONG;
    update_systray_balloon_position();
    SendMessageW( balloon_window, TTM_TRACKACTIVATE, TRUE, (LPARAM)&ti );
    KillTimer( icon->window, BALLOON_CREATE_TIMER );
    SetTimer( icon->window, BALLOON_SHOW_TIMER, icon->info_timeout, NULL );
}

static BOOL show_balloon( struct icon *icon )
{
    if (!show_systray) return FALSE;  /* systray has been hidden */
    if (icon->display == ICON_DISPLAY_HIDDEN) return FALSE;  /* not displayed */
    if (!icon->info_text[0]) return FALSE;  /* no balloon */
    balloon_icon = icon;
    SetTimer( icon->window, BALLOON_CREATE_TIMER, BALLOON_CREATE_TIMEOUT, NULL );
    return TRUE;
}

static void hide_balloon( struct icon *icon )
{
    if (!balloon_icon) return;
    if (balloon_window)
    {
        KillTimer( balloon_icon->window, BALLOON_SHOW_TIMER );
        DestroyWindow( balloon_window );
        balloon_window = 0;
    }
    else KillTimer( balloon_icon->window, BALLOON_CREATE_TIMER );
    balloon_icon = NULL;
}

static void show_next_balloon(void)
{
    struct icon *icon;

    LIST_FOR_EACH_ENTRY( icon, &icon_list, struct icon, entry )
        if (show_balloon( icon )) break;
}

static void update_balloon( struct icon *icon )
{
    if (balloon_icon == icon)
    {
        hide_balloon( icon );
        show_balloon( icon );
    }
    else if (!balloon_icon)
    {
        show_balloon( icon );
    }
}

static void balloon_timer( struct icon *icon )
{
    icon->info_text[0] = 0;  /* clear text now that balloon has been shown */
    hide_balloon( icon );
    show_next_balloon();
}

/* Synchronize tooltip text with tooltip window */
static void update_tooltip_text(struct icon *icon)
{
    TTTOOLINFOW ti;

    ZeroMemory(&ti, sizeof(ti));
    ti.cbSize = sizeof(TTTOOLINFOW);
    ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
    ti.hwnd = icon->window;
    ti.uId = (UINT_PTR)icon->window;
    ti.lpszText = icon->tiptext;

    SendMessageW(icon->tooltip, TTM_UPDATETIPTEXTW, 0, (LPARAM)&ti);
}

/* get the position of an icon in the stand-alone tray */
static POINT get_icon_pos( struct icon *icon )
{
    POINT pos;

    if (enable_taskbar)
    {
        pos.x = tray_width - RIGHT_ELEMENTS_WIDTH - icon_cx * (icon->display + 1);
        pos.y = (tray_height - icon_cy) / 2;
    }
    else
    {
        pos.x = icon_cx * icon->display;
        pos.y = 0;
    }

    return pos;
}

/* get the size of the stand-alone tray window */
static SIZE get_window_size(void)
{
    SIZE size;
    RECT rect;

    rect.left = 0;
    rect.top = 0;
    rect.right = icon_cx * max( nb_displayed, MIN_DISPLAYED );
    rect.bottom = icon_cy;
    AdjustWindowRect( &rect, WS_CAPTION, FALSE );
    size.cx = rect.right - rect.left;
    size.cy = rect.bottom - rect.top;
    return size;
}

/* synchronize tooltip position with tooltip window */
static void update_tooltip_position( struct icon *icon )
{
    TTTOOLINFOW ti;

    ZeroMemory(&ti, sizeof(ti));
    ti.cbSize = sizeof(TTTOOLINFOW);
    ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
    ti.hwnd = icon->window;
    ti.uId = (UINT_PTR)icon->window;
    ti.lpszText = icon->tiptext;
    SendMessageW( icon->tooltip, TTM_NEWTOOLRECTW, 0, (LPARAM)&ti );
    if (balloon_icon == icon) set_balloon_position( icon );
}

static void paint_layered_icon( struct icon *icon )
{
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    int width = GetSystemMetrics( SM_CXSMICON );
    int height = GetSystemMetrics( SM_CYSMICON );
    BITMAPINFO *info;
    HBITMAP dib, mask;
    HDC hdc;
    RECT rc;
    SIZE size;
    POINT pos;
    int i, x, y;
    void *color_bits, *mask_bits;
    DWORD *ptr;
    BOOL has_alpha = FALSE;

    GetWindowRect( icon->window, &rc );
    size.cx = rc.right - rc.left;
    size.cy = rc.bottom - rc.top;
    pos.x = (size.cx - width) / 2;
    pos.y = (size.cy - height) / 2;

    if (!(info = calloc( 1, FIELD_OFFSET( BITMAPINFO, bmiColors[2] ) ))) return;
    info->bmiHeader.biSize = sizeof(info->bmiHeader);
    info->bmiHeader.biWidth = size.cx;
    info->bmiHeader.biHeight = size.cy;
    info->bmiHeader.biBitCount = 32;
    info->bmiHeader.biPlanes = 1;
    info->bmiHeader.biCompression = BI_RGB;

    hdc = CreateCompatibleDC( 0 );
    if (!(dib = CreateDIBSection( 0, info, DIB_RGB_COLORS, &color_bits, NULL, 0 ))) goto done;
    SelectObject( hdc, dib );
    DrawIconEx( hdc, pos.x, pos.y, icon->image, width, height, 0, 0, DI_DEFAULTSIZE | DI_NORMAL );

    /* check if the icon was drawn with an alpha channel */
    for (i = 0, ptr = color_bits; i < size.cx * size.cy; i++)
        if ((has_alpha = (ptr[i] & 0xff000000) != 0)) break;

    if (!has_alpha)
    {
        unsigned int width_bytes = (size.cx + 31) / 32 * 4;

        info->bmiHeader.biBitCount = 1;
        info->bmiColors[0].rgbRed = 0;
        info->bmiColors[0].rgbGreen = 0;
        info->bmiColors[0].rgbBlue = 0;
        info->bmiColors[0].rgbReserved = 0;
        info->bmiColors[1].rgbRed = 0xff;
        info->bmiColors[1].rgbGreen = 0xff;
        info->bmiColors[1].rgbBlue = 0xff;
        info->bmiColors[1].rgbReserved = 0;

        if (!(mask = CreateDIBSection( 0, info, DIB_RGB_COLORS, &mask_bits, NULL, 0 ))) goto done;
        memset( mask_bits, 0xff, width_bytes * size.cy );
        SelectObject( hdc, mask );
        DrawIconEx( hdc, pos.x, pos.y, icon->image, width, height, 0, 0, DI_DEFAULTSIZE | DI_MASK );

        for (y = 0, ptr = color_bits; y < size.cy; y++)
            for (x = 0; x < size.cx; x++, ptr++)
                if (!((((BYTE *)mask_bits)[y * width_bytes + x / 8] << (x % 8)) & 0x80))
                    *ptr |= 0xff000000;

        SelectObject( hdc, dib );
        DeleteObject( mask );
    }

    UpdateLayeredWindow( icon->window, 0, NULL, NULL, hdc, NULL, 0, &blend, ULW_ALPHA );
done:
    free( info );
    if (hdc) DeleteDC( hdc );
    if (dib) DeleteObject( dib );
}

static BOOL notify_owner( struct icon *icon, UINT msg, LPARAM lparam )
{
    WPARAM wp = icon->id;
    LPARAM lp = msg;

    if (icon->version >= NOTIFYICON_VERSION_4)
    {
        POINT pt = {.x = (short)LOWORD(lparam), .y = (short)HIWORD(lparam)};
        ClientToScreen( icon->window, &pt );
        wp = MAKEWPARAM( pt.x, pt.y );
        lp = MAKELPARAM( msg, icon->id );
    }

    TRACE( "relaying 0x%x\n", msg );
    if (!SendNotifyMessageW( icon->owner, icon->callback_message, wp, lp ) &&
        (GetLastError() == ERROR_INVALID_WINDOW_HANDLE))
    {
        WARN( "application window was destroyed, removing icon %u\n", icon->id );
        delete_icon( icon );
        return FALSE;
    }
    return TRUE;
}

/* window procedure for the individual tray icon window */
static LRESULT WINAPI tray_icon_wndproc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    struct icon *icon = (struct icon *)GetWindowLongPtrW( hwnd, GWLP_USERDATA );

    TRACE( "hwnd %p, msg %#x, wparam %#Ix, lparam %#Ix\n", hwnd, msg, wparam, lparam );

    switch (msg)
    {
    case WM_NCCREATE:
    {
        /* set the icon data for the window from the data passed into CreateWindow */
        const CREATESTRUCTW *info = (const CREATESTRUCTW *)lparam;
        icon = info->lpCreateParams;
        SetWindowLongPtrW( hwnd, GWLP_USERDATA, (LONG_PTR)icon );
        break;
    }

    case WM_CLOSE:
        if (icon->display == ICON_DISPLAY_DOCKED)
        {
            TRACE( "icon %u no longer embedded\n", icon->id );
            hide_icon( icon );
            show_icon( icon );
        }
        return 0;

    case WM_CREATE:
        icon->window = hwnd;
        create_tooltip( icon );
        break;

    case WM_SIZE:
    case WM_MOVE:
        if (icon->layered) paint_layered_icon( icon );
        break;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        RECT rc;
        HDC hdc;
        int cx, cy;

        if (icon->layered) break;

        cx = GetSystemMetrics( SM_CXSMICON );
        cy = GetSystemMetrics( SM_CYSMICON );
        hdc = BeginPaint( hwnd, &ps );
        GetClientRect( hwnd, &rc );
        TRACE( "painting rect %s\n", wine_dbgstr_rect( &rc ) );
        DrawIconEx( hdc, (rc.left + rc.right - cx) / 2, (rc.top + rc.bottom - cy) / 2,
                    icon->image, cx, cy, 0, 0, DI_DEFAULTSIZE | DI_NORMAL );
        EndPaint( hwnd, &ps );
        return 0;
    }

    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDBLCLK:
    {
        MSG message = {.hwnd = hwnd, .message = msg, .wParam = wparam, .lParam = lparam};
        SendMessageW( icon->tooltip, TTM_RELAYEVENT, 0, (LPARAM)&message );
        if (!notify_owner( icon, msg, lparam )) break;
        if (icon->version > 0)
        {
            if (msg == WM_LBUTTONUP) notify_owner( icon, NIN_SELECT, lparam );
            if (msg == WM_RBUTTONUP) notify_owner( icon, WM_CONTEXTMENU, lparam );
        }
        break;
    }

    case WM_WINDOWPOSCHANGING:
        if (icon->display == ICON_DISPLAY_HIDDEN)
        {
            /* Changing the icon's parent via SetParent would activate it, stealing the focus. */
            WINDOWPOS *wp = (WINDOWPOS*)lparam;
            wp->flags |= SWP_NOACTIVATE;
        }
        break;

    case WM_WINDOWPOSCHANGED:
        update_systray_balloon_position();
        break;

    case WM_TIMER:
        switch (wparam)
        {
        case BALLOON_CREATE_TIMER: balloon_create_timer( icon ); break;
        case BALLOON_SHOW_TIMER: balloon_timer( icon ); break;
        }
        return 0;
    }

    return DefWindowProcW( hwnd, msg, wparam, lparam );
}

/* add an icon to the system tray window */
static void systray_add_icon( struct icon *icon )
{
    POINT pos;

    if (icon->display != ICON_DISPLAY_HIDDEN) return;  /* already added */

    SetWindowLongW( icon->window, GWL_STYLE, GetWindowLongW( icon->window, GWL_STYLE ) | WS_CHILD );
    SetParent( icon->window, tray_window );
    icon->display = nb_displayed++;
    pos = get_icon_pos( icon );
    SetWindowPos( icon->window, 0, pos.x, pos.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW );

    if (nb_displayed == 1 && show_systray) do_show_systray();
    TRACE( "added %u now %d icons\n", icon->id, nb_displayed );
}

/* remove an icon from the stand-alone tray */
static void systray_remove_icon( struct icon *icon )
{
    struct icon *ptr;
    POINT pos;

    if (icon->display == ICON_DISPLAY_HIDDEN) return;  /* already removed */

    assert( nb_displayed );
    LIST_FOR_EACH_ENTRY( ptr, &icon_list, struct icon, entry )
    {
        if (ptr == icon) continue;
        if (ptr->display < icon->display) continue;
        ptr->display--;
        update_tooltip_position( ptr );
        pos = get_icon_pos( ptr );
        SetWindowPos( ptr->window, 0, pos.x, pos.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER );
    }

    if (!--nb_displayed && !enable_taskbar) do_hide_systray();
    TRACE( "removed %u now %d icons\n", icon->id, nb_displayed );

    icon->display = ICON_DISPLAY_HIDDEN;
    SetParent( icon->window, GetDesktopWindow() );
    SetWindowLongW( icon->window, GWL_STYLE, GetWindowLongW( icon->window, GWL_STYLE ) & ~WS_CHILD );
}

/* make an icon visible */
static void show_icon(struct icon *icon)
{
    TRACE( "id=0x%x, hwnd=%p\n", icon->id, icon->owner );

    if (no_tray_items) return;

    if (icon->display != ICON_DISPLAY_HIDDEN) return;  /* already displayed */

    if (enable_dock)
    {
        DWORD old_exstyle = GetWindowLongW( icon->window, GWL_EXSTYLE );

        /* make sure it is layered before calling into the driver */
        SetWindowLongW( icon->window, GWL_EXSTYLE, old_exstyle | WS_EX_LAYERED );
        paint_layered_icon( icon );

        if (!NtUserMessageCall( icon->window, WINE_SYSTRAY_DOCK_INSERT, icon_cx, icon_cy,
                                icon, NtUserSystemTrayCall, FALSE ))
            SetWindowLongW( icon->window, GWL_EXSTYLE, old_exstyle );
        else
        {
            icon->display = ICON_DISPLAY_DOCKED;
            icon->layered = TRUE;
            SendMessageW( icon->window, WM_SIZE, SIZE_RESTORED, MAKELONG( icon_cx, icon_cy ) );
        }
    }
    systray_add_icon( icon );

    update_tooltip_position( icon );
    update_balloon( icon );
}

/* make an icon invisible */
static void hide_icon(struct icon *icon)
{
    TRACE( "id=0x%x, hwnd=%p\n", icon->id, icon->owner );

    if (icon->display == ICON_DISPLAY_HIDDEN) return;  /* already hidden */

    if (enable_dock && NtUserMessageCall( icon->window, WINE_SYSTRAY_DOCK_REMOVE, 0, 0,
                                          NULL, NtUserSystemTrayCall, FALSE ))
    {
        icon->display = ICON_DISPLAY_HIDDEN;
        icon->layered = FALSE;
        SetWindowLongW( icon->window, GWL_EXSTYLE, GetWindowLongW( icon->window, GWL_EXSTYLE ) & ~WS_EX_LAYERED );
    }
    ShowWindow( icon->window, SW_HIDE );
    systray_remove_icon( icon );

    update_balloon( icon );
    update_tooltip_position( icon );
}

/* Modifies an existing icon record */
static BOOL modify_icon( struct icon *icon, NOTIFYICONDATAW *nid )
{
    TRACE( "id=0x%x, hwnd=%p\n", nid->uID, nid->hWnd );

    /* demarshal the request from the NID */
    if (!icon)
    {
        WARN( "Invalid icon ID (0x%x) for HWND %p\n", nid->uID, nid->hWnd );
        return FALSE;
    }

    if (nid->uFlags & NIF_STATE)
    {
        icon->state = (icon->state & ~nid->dwStateMask) | (nid->dwState & nid->dwStateMask);
    }

    if (nid->uFlags & NIF_ICON)
    {
        if (icon->image) DestroyIcon(icon->image);
        icon->image = CopyIcon(nid->hIcon);

        if (icon->display >= 0)
            InvalidateRect( icon->window, NULL, TRUE );
        else if (icon->layered)
            paint_layered_icon( icon );
        else if (enable_dock)
            NtUserMessageCall( icon->window, WINE_SYSTRAY_DOCK_CLEAR, 0, 0,
                               NULL, NtUserSystemTrayCall, FALSE );
    }

    if (nid->uFlags & NIF_MESSAGE)
    {
        icon->callback_message = nid->uCallbackMessage;
    }
    if (nid->uFlags & NIF_TIP)
    {
        lstrcpynW( icon->tiptext, nid->szTip, ARRAY_SIZE( icon->tiptext ));
        update_tooltip_text( icon );
    }
    if (nid->uFlags & NIF_INFO && nid->cbSize >= NOTIFYICONDATAA_V2_SIZE)
    {
        lstrcpynW( icon->info_text, nid->szInfo, ARRAY_SIZE( icon->info_text ));
        lstrcpynW( icon->info_title, nid->szInfoTitle, ARRAY_SIZE( icon->info_title ));
        icon->info_flags = nid->dwInfoFlags;
        icon->info_timeout = max(min(nid->uTimeout, BALLOON_SHOW_MAX_TIMEOUT), BALLOON_SHOW_MIN_TIMEOUT);

        if (icon->info_icon) DestroyIcon( icon->info_icon );
        icon->info_icon = CopyIcon( nid->hBalloonIcon );

        update_balloon( icon );
    }
    if (icon->state & NIS_HIDDEN) hide_icon( icon );
    else show_icon( icon );
    return TRUE;
}

/* Adds a new icon record to the list */
static BOOL add_icon(NOTIFYICONDATAW *nid)
{
    struct icon  *icon;

    TRACE( "id=0x%x, hwnd=%p\n", nid->uID, nid->hWnd );

    if ((icon = get_icon(nid->hWnd, nid->uID)))
    {
        WARN( "duplicate tray icon add, buggy app?\n" );
        return FALSE;
    }

    if (!(icon = calloc( 1, sizeof(*icon) )))
    {
        ERR( "out of memory\n" );
        return FALSE;
    }

    ZeroMemory(icon, sizeof(struct icon));
    icon->id     = nid->uID;
    icon->owner  = nid->hWnd;
    icon->display = ICON_DISPLAY_HIDDEN;

    CreateWindowExW( 0, tray_icon_class.lpszClassName, NULL, WS_CLIPSIBLINGS | WS_POPUP,
                     0, 0, icon_cx, icon_cy, 0, NULL, NULL, icon );
    if (!icon->window) ERR( "Failed to create systray icon window\n" );

    list_add_tail(&icon_list, &icon->entry);

    return modify_icon( icon, nid );
}

/* Deletes tray icon window and icon record */
static BOOL delete_icon( struct icon *icon )
{
    hide_icon( icon );
    list_remove( &icon->entry );
    DestroyWindow( icon->tooltip );
    DestroyWindow( icon->window );
    DestroyIcon( icon->image );
    free( icon );
    return TRUE;
}

/* cleanup icons belonging to a window that has been destroyed */
static void cleanup_systray_window( HWND hwnd )
{
    NOTIFYICONDATAW nid = {.cbSize = sizeof(nid), .hWnd = hwnd};
    struct icon *icon, *next;

    LIST_FOR_EACH_ENTRY_SAFE( icon, next, &icon_list, struct icon, entry )
        if (icon->owner == hwnd) delete_icon( icon );

    NtUserMessageCall( hwnd, WINE_SYSTRAY_CLEANUP_ICONS, 0, 0, NULL, NtUserSystemTrayCall, FALSE );
}

/* update the taskbar buttons when something changed */
static void sync_taskbar_buttons(void)
{
    struct taskbar_button *win;
    int pos = 0, count = 0;
    int width = taskbar_button_width;
    int right = tray_width - RIGHT_ELEMENTS_WIDTH - nb_displayed * icon_cx;
    HWND foreground = GetAncestor( GetForegroundWindow(), GA_ROOTOWNER );

    if (!enable_taskbar) return;
    if (!IsWindowVisible( tray_window )) return;

    if (show_desktop_button)
        SetWindowPos( show_desktop_button, 0, tray_width - SHOW_DESKTOP_WIDTH, 0,
                      SHOW_DESKTOP_WIDTH, tray_height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW );
    if (clock_button)
        SetWindowPos( clock_button, 0, tray_width - SHOW_DESKTOP_WIDTH - CLOCK_WIDTH, 0,
                      CLOCK_WIDTH, tray_height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW );
    if (notify_chevron_button)
        SetWindowPos( notify_chevron_button, 0,
                      tray_width - SHOW_DESKTOP_WIDTH - CLOCK_WIDTH - NOTIFY_CHEVRON_WIDTH, 0,
                      NOTIFY_CHEVRON_WIDTH, tray_height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW );

    LIST_FOR_EACH_ENTRY( win, &taskbar_buttons, struct taskbar_button, entry )
    {
        if (!win->hwnd)  /* start button */
        {
            SetWindowPos( win->button, 0, pos, 0, start_button_width, tray_height,
                          SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW );
            pos += start_button_width;
            continue;
        }
        win->active = (win->hwnd == foreground);
        win->visible = IsWindowVisible( win->hwnd ) && !GetWindow( win->hwnd, GW_OWNER );
        if (win->visible) count++;
    }

    /* shrink buttons if space is tight */
    if (count && (count * width > right - pos))
        width = max( taskbar_button_width / 4, (right - pos) / count );

    LIST_FOR_EACH_ENTRY( win, &taskbar_buttons, struct taskbar_button, entry )
    {
        if (!win->hwnd) continue;  /* start button */
        if (win->visible && right - pos >= width)
        {
            SetWindowPos( win->button, 0, pos, 0, width, tray_height,
                          SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW );
            InvalidateRect( win->button, NULL, TRUE );
            pos += width;
        }
        else SetWindowPos( win->button, 0, 0, 0, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW );
    }
}

static BOOL handle_incoming(HWND hwndSource, COPYDATASTRUCT *cds)
{
    struct icon *icon = NULL;
    const struct notify_data *data;
    const BYTE *icon_data;
    NOTIFYICONDATAW nid;
    int ret = FALSE;

    if (cds->cbData < sizeof(*data)) return FALSE;
    data = cds->lpData;
    icon_data = data->icon_data;

    nid.cbSize           = sizeof(nid);
    nid.hWnd             = LongToHandle( data->hWnd );
    nid.uID              = data->uID;
    nid.uFlags           = data->uFlags;
    nid.uCallbackMessage = data->uCallbackMessage;
    nid.hIcon            = 0;
    nid.dwState          = data->dwState;
    nid.dwStateMask      = data->dwStateMask;
    nid.uTimeout         = data->u.uTimeout;
    nid.dwInfoFlags      = data->dwInfoFlags;
    nid.guidItem         = data->guidItem;
    lstrcpyW( nid.szTip, data->szTip );
    lstrcpyW( nid.szInfo, data->szInfo );
    lstrcpyW( nid.szInfoTitle, data->szInfoTitle );
    nid.hBalloonIcon     = 0;

    /* FIXME: if statement only needed because we don't support interprocess
     * icon handles */
    if (nid.uFlags & NIF_ICON)
    {
        LONG cbMaskBits;
        LONG cbColourBits;

        cbMaskBits = (data->icon_info.width * data->icon_info.height + 15) / 16 * 2;
        cbColourBits = (data->icon_info.planes * data->icon_info.width * data->icon_info.height * data->icon_info.bpp + 15) / 16 * 2;

        if (cds->cbData < sizeof(*data) + cbMaskBits + cbColourBits)
        {
            ERR( "buffer underflow\n" );
            return FALSE;
        }
        nid.hIcon = CreateIcon(NULL, data->icon_info.width, data->icon_info.height, data->icon_info.planes, data->icon_info.bpp,
                               icon_data, icon_data + cbMaskBits);
        icon_data += cbMaskBits + cbColourBits;
    }

    if ((nid.uFlags & NIF_INFO) && (nid.dwInfoFlags & NIIF_ICONMASK) == NIIF_USER)
    {
        /* Balloon icon */
        LONG cbMaskBits;
        LONG cbColourBits;

        cbMaskBits = (data->balloon_icon_info.width * data->balloon_icon_info.height + 15) / 16 * 2;
        cbColourBits = (data->balloon_icon_info.planes * data->balloon_icon_info.width * data->balloon_icon_info.height * data->balloon_icon_info.bpp + 15) / 16 * 2;

        if (cds->cbData < ((char*)icon_data - (char*)data) + cbMaskBits + cbColourBits)
        {
            ERR( "buffer underflow\n" );
            return FALSE;
        }
        nid.hBalloonIcon = CreateIcon(NULL, data->balloon_icon_info.width, data->balloon_icon_info.height, data->balloon_icon_info.planes, data->balloon_icon_info.bpp,
                                      icon_data, icon_data + cbMaskBits);
    }
    /* try forwarding to the display driver first */
    if (cds->dwData == NIM_ADD || !(icon = get_icon( nid.hWnd, nid.uID )))
    {
        if ((ret = NtUserMessageCall( hwndSource, WINE_SYSTRAY_NOTIFY_ICON, cds->dwData, 0,
                                      &nid, NtUserSystemTrayCall, FALSE )) != -1)
            goto done;
        ret = FALSE;
    }

    switch (cds->dwData)
    {
    case NIM_ADD:
        ret = add_icon(&nid);
        break;
    case NIM_DELETE:
        if (icon) ret = delete_icon( icon );
        break;
    case NIM_MODIFY:
        if (icon) ret = modify_icon( icon, &nid );
        break;
    case NIM_SETVERSION:
        if (icon)
        {
            icon->version = nid.uVersion;
            ret = TRUE;
        }
        break;
    default:
        FIXME( "unhandled tray message: %Id\n", cds->dwData );
        break;
    }

done:
    if (nid.hIcon) DestroyIcon( nid.hIcon );
    if (nid.hBalloonIcon) DestroyIcon( nid.hBalloonIcon );
    sync_taskbar_buttons();
    return ret;
}

static void add_taskbar_button( HWND hwnd )
{
    struct taskbar_button *win;

    if (!enable_taskbar) return;

    /* ignore our own windows */
    if (hwnd)
    {
        DWORD process;
        if (!GetWindowThreadProcessId( hwnd, &process ) || process == GetCurrentProcessId()) return;
    }

    if (!(win = malloc( sizeof(*win) ))) return;
    win->hwnd = hwnd;
    win->button = CreateWindowW( WC_BUTTONW, NULL, WS_CHILD | BS_OWNERDRAW,
                                 0, 0, 0, 0, tray_window, (HMENU)hwnd, 0, 0 );
    list_add_tail( &taskbar_buttons, &win->entry );
}

static struct taskbar_button *find_taskbar_button( HWND hwnd )
{
    struct taskbar_button *win;

    LIST_FOR_EACH_ENTRY( win, &taskbar_buttons, struct taskbar_button, entry )
        if (win->hwnd == hwnd) return win;

    return NULL;
}

static void remove_taskbar_button( HWND hwnd )
{
    struct taskbar_button *win = find_taskbar_button( hwnd );

    if (!win) return;
    list_remove( &win->entry );
    DestroyWindow( win->button );
    if (win->fallback_icon) DestroyIcon( win->fallback_icon );
    free( win );
}

/* draws a running window's small icon + title, left-aligned, in white, the
 * way the Windows 10 taskbar renders its running-application buttons */
/* a window's icon is normally fetched live via WM_GETICON/class icon
 * (cheap, always up to date), but plenty of ordinary apps never set either
 * and only have an icon as a resource of their .exe, the way the real
 * Windows taskbar still finds one for them. That lookup (SHGetFileInfoW)
 * is comparatively expensive and allocates a new icon each time, so the
 * result is cached on the button entry and only looked up once. */
static HICON get_button_icon( struct taskbar_button *win )
{
    HICON icon;

    icon = (HICON)SendMessageW( win->hwnd, WM_GETICON, ICON_SMALL2, 0 );
    if (!icon) icon = (HICON)SendMessageW( win->hwnd, WM_GETICON, ICON_SMALL, 0 );
    if (!icon) icon = (HICON)GetClassLongPtrW( win->hwnd, GCLP_HICONSM );
    if (icon) return icon;

    if (win->fallback_icon) return win->fallback_icon;
    if (win->fallback_tried) return NULL;

    win->fallback_tried = TRUE;
    {
        DWORD pid = 0;
        HANDLE process;

        GetWindowThreadProcessId( win->hwnd, &pid );
        process = OpenProcess( PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid );
        if (process)
        {
            WCHAR path[MAX_PATH];
            DWORD len = ARRAY_SIZE(path);

            if (QueryFullProcessImageNameW( process, 0, path, &len ))
            {
                SHFILEINFOW shfi;
                ZeroMemory( &shfi, sizeof(shfi) );
                if (SHGetFileInfoW( path, 0, &shfi, sizeof(shfi), SHGFI_ICON | SHGFI_SMALLICON ))
                    win->fallback_icon = shfi.hIcon;
            }
            CloseHandle( process );
        }
    }
    return win->fallback_icon;
}

static void draw_app_button_content( HDC hdc, const RECT *rect, struct taskbar_button *win )
{
    static const int icon_size_default = 16;
    int icon_size = taskbar_icon_size_setting ? taskbar_icon_size_setting : icon_size_default;
    HICON icon = get_button_icon( win );
    int x, y;

    if (icon_only_setting)
    {
        x = (rect->left + rect->right - icon_size) / 2;
        y = (rect->top + rect->bottom - icon_size) / 2;
        if (icon) DrawIconEx( hdc, x, y, icon, icon_size, icon_size, 0, 0, DI_NORMAL );
        return;
    }

    x = rect->left + 6;
    y = (rect->top + rect->bottom - icon_size) / 2;
    if (icon) DrawIconEx( hdc, x, y, icon, icon_size, icon_size, 0, 0, DI_NORMAL );

    {
        WCHAR title[256];
        RECT text_rect = *rect;
        HFONT old_font;

        if (!GetWindowTextW( win->hwnd, title, ARRAY_SIZE(title) )) title[0] = 0;

        text_rect.left = x + icon_size + 6;
        text_rect.right -= 4;

        old_font = SelectObject( hdc, GetStockObject( DEFAULT_GUI_FONT ));
        SetBkMode( hdc, TRANSPARENT );
        SetTextColor( hdc, WIN10_TEXT_COLOR );
        DrawTextW( hdc, title, -1, &text_rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE |
                   DT_END_ELLIPSIS | DT_NOPREFIX );
        SelectObject( hdc, old_font );
    }
}

/* draws the Start button's icon, centered, with no text, matching the
 * icon-only Start button on the Windows 10 taskbar */
static void draw_start_button_content( HDC hdc, const RECT *rect )
{
    static const int icon_size_default = 20;
    int icon_size = taskbar_icon_size_setting ? taskbar_icon_size_setting + 4 : icon_size_default;
    int x = (rect->left + rect->right - icon_size) / 2;
    int y = (rect->top + rect->bottom - icon_size) / 2;

    if (start_icon) DrawIconEx( hdc, x, y, start_icon, icon_size, icon_size, 0, 0, DI_NORMAL );
}

/* a small fixed palette, indexed by the window handle, so each running
 * app's indicator color is stable across repaints without needing to
 * analyze its icon's pixels */
static COLORREF random_color_for_hwnd( HWND hwnd )
{
    static const COLORREF palette[] =
    {
        RGB(0,120,215), RGB(232,17,35), RGB(16,124,16), RGB(255,140,0),
        RGB(136,23,152), RGB(0,153,188), RGB(194,57,52), RGB(118,118,118)
    };
    UINT idx = (UINT)(((UINT_PTR)hwnd) / 4) % ARRAY_SIZE(palette);
    return palette[idx];
}

static COLORREF get_accent_color( HWND hwnd )
{
    switch (accent_color_mode_setting)
    {
    case 1: return accent_color_setting;
    case 2: return random_color_for_hwnd( hwnd );
    default: return WIN10_ACCENT_COLOR;
    }
}

static WCHAR clock_text[32];

/* always the device's own actual local time -- only the FORMATTING
 * (DD-MM-YYYY date order, 12-hour clock with AM/PM) follows the
 * conventional Indian style, rather than assuming or forcing any
 * particular timezone */
static void update_clock_text(void)
{
    SYSTEMTIME st;
    int hour12;
    const WCHAR *ampm;

    GetLocalTime( &st );

    hour12 = st.wHour % 12;
    if (!hour12) hour12 = 12;
    ampm = st.wHour < 12 ? L"AM" : L"PM";

    wsprintfW( clock_text, L"%02d:%02d %s\n%02d-%02d-%04d",
               hour12, st.wMinute, ampm, st.wDay, st.wMonth, st.wYear );

    if (clock_button) InvalidateRect( clock_button, NULL, TRUE );
}

static void paint_clock_button( const DRAWITEMSTRUCT *dis )
{
    RECT rect;
    HBRUSH brush = CreateSolidBrush( taskbar_color_setting );
    HFONT old_font;

    GetClientRect( dis->hwndItem, &rect );
    FillRect( dis->hDC, &rect, brush );
    DeleteObject( brush );

    old_font = SelectObject( dis->hDC, GetStockObject( DEFAULT_GUI_FONT ));
    SetBkMode( dis->hDC, TRANSPARENT );
    SetTextColor( dis->hDC, WIN10_TEXT_COLOR );
    DrawTextW( dis->hDC, clock_text, -1, &rect, DT_CENTER | DT_NOCLIP | DT_NOPREFIX );
    SelectObject( dis->hDC, old_font );
}

/* deliberately blank, matching the real Windows 10 "show desktop" sliver,
 * which is invisible until hovered -- no hover-highlight yet */
static void paint_show_desktop_button( const DRAWITEMSTRUCT *dis )
{
    RECT rect;
    HBRUSH brush = CreateSolidBrush( taskbar_color_setting );

    GetClientRect( dis->hwndItem, &rect );
    FillRect( dis->hDC, &rect, brush );
    DeleteObject( brush );
}

/* visual placeholder only: there is no hidden/overflow icon concept yet
 * (every notification icon is always shown), so this doesn't do anything
 * functional when clicked yet -- see SETTINGS_PANEL notes */
static void paint_notify_chevron( const DRAWITEMSTRUCT *dis )
{
    RECT rect;
    HBRUSH brush = CreateSolidBrush( taskbar_color_setting );
    HFONT old_font;

    GetClientRect( dis->hwndItem, &rect );
    FillRect( dis->hDC, &rect, brush );
    DeleteObject( brush );

    old_font = SelectObject( dis->hDC, GetStockObject( DEFAULT_GUI_FONT ));
    SetBkMode( dis->hDC, TRANSPARENT );
    SetTextColor( dis->hDC, WIN10_TEXT_COLOR );
    DrawTextW( dis->hDC, L"^", -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX );
    SelectObject( dis->hDC, old_font );
}

static void paint_taskbar_button( const DRAWITEMSTRUCT *dis )
{
    RECT rect;
    HBRUSH brush;
    COLORREF bg_color;
    struct taskbar_button *win = find_taskbar_button( LongToHandle( dis->CtlID ));

    if (!win) return;
    GetClientRect( dis->hwndItem, &rect );

    if (dis->itemState & ODS_SELECTED)
        bg_color = WIN10_BUTTON_PRESSED_BG;
    else if (win->hwnd && win->active)
        bg_color = WIN10_BUTTON_ACTIVE_BG;
    else
        bg_color = taskbar_color_setting;

    brush = CreateSolidBrush( bg_color );
    FillRect( dis->hDC, &rect, brush );
    DeleteObject( brush );

    if (win->hwnd)
    {
        if (win->active)
        {
            /* accent-colored "running/active" indicator along the bottom
             * edge, matching the native Windows 10 taskbar */
            RECT accent = rect;
            accent.top = rect.bottom - accent_thickness_setting;
            brush = CreateSolidBrush( get_accent_color( win->hwnd ));
            FillRect( dis->hDC, &accent, brush );
            DeleteObject( brush );
        }
        draw_app_button_content( dis->hDC, &rect, win );
    }
    else /* start button */
    {
        draw_start_button_content( dis->hDC, &rect );
    }
}

static void click_taskbar_button( HWND button )
{
    LONG_PTR id = GetWindowLongPtrW( button, GWLP_ID );
    HWND hwnd = (HWND)id;

    if (!hwnd)  /* start button */
    {
        do_startmenu( tray_window );
        return;
    }

    if (IsIconic( hwnd ))
    {
        SendMessageW( hwnd, WM_SYSCOMMAND, SC_RESTORE, 0 );
        return;
    }

    if (IsWindowEnabled( hwnd ))
    {
        if (hwnd == GetForegroundWindow())
        {
            SendMessageW( hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0 );
            return;
        }
    }
    else  /* look for an enabled window owned by this one */
    {
        HWND owned = GetWindow( GetDesktopWindow(), GW_CHILD );
        while (owned && owned != hwnd)
        {
            if (IsWindowVisible( owned ) &&
                IsWindowEnabled( owned ) &&
                (GetWindow( owned, GW_OWNER ) == hwnd))
                break;
            owned = GetWindow( owned, GW_HWNDNEXT );
        }
        hwnd = owned;
    }
    SetForegroundWindow( hwnd );
}

static void show_taskbar_contextmenu( HWND button, LPARAM lparam )
{
    ULONG_PTR id;

    if (button == tray_window)
    {
        /* right click on empty taskbar background, not on a button */
        HMENU menu = CreatePopupMenu();
        WCHAR label[64];
        POINT pt;

        pt.x = (SHORT)LOWORD( lparam );
        pt.y = (SHORT)HIWORD( lparam );

        if (LoadStringW( NULL, IDS_TASKBAR_SETTINGS_MENU, label, ARRAY_SIZE( label )))
            AppendMenuW( menu, MF_STRING, ID_TASKBAR_SETTINGS_CMD, label );
        else
            AppendMenuW( menu, MF_STRING, ID_TASKBAR_SETTINGS_CMD, L"Taskbar settings..." );

        TrackPopupMenu( menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, tray_window, NULL );
        DestroyMenu( menu );
        return;
    }

    id = GetWindowLongPtrW( button, GWLP_ID );
    if (id) SendNotifyMessageW( (HWND)id, WM_POPUPSYSTEMMENU, 0, lparam );
}

/* read taskbar height / auto-hide / reveal-strip settings from the registry,
 * falling back to the built-in defaults if they are missing */
/* draws a simple 3x3 grid of white squares on a transparent background,
 * used as the default Start button icon (no icon file shipped, so this is
 * built at runtime instead) */
HICON create_default_start_icon(void)
{
    const int SZ = 32, SQ = 7, GAP = 3, MARGIN = 3;
    HDC screen_dc, color_dc, mask_dc;
    HBITMAP color_bmp, mask_bmp, old_color_bmp, old_mask_bmp;
    HBRUSH white_brush, black_brush;
    RECT full = { 0, 0, SZ, SZ };
    ICONINFO ii;
    HICON icon;
    int i;

    screen_dc = GetDC( NULL );
    color_dc = CreateCompatibleDC( screen_dc );
    mask_dc = CreateCompatibleDC( screen_dc );

    color_bmp = CreateCompatibleBitmap( screen_dc, SZ, SZ );
    mask_bmp = CreateBitmap( SZ, SZ, 1, 1, NULL );

    old_color_bmp = (HBITMAP)SelectObject( color_dc, color_bmp );
    old_mask_bmp = (HBITMAP)SelectObject( mask_dc, mask_bmp );

    white_brush = (HBRUSH)GetStockObject( WHITE_BRUSH );
    black_brush = (HBRUSH)GetStockObject( BLACK_BRUSH );

    /* mask: white(1) = transparent everywhere by default */
    FillRect( mask_dc, &full, white_brush );
    FillRect( color_dc, &full, black_brush );

    for (i = 0; i < 9; i++)
    {
        int row = i / 3, col = i % 3;
        int x = MARGIN + col * (SQ + GAP);
        int y = MARGIN + row * (SQ + GAP);
        RECT r = { x, y, x + SQ, y + SQ };

        FillRect( mask_dc, &r, black_brush );   /* 0 = opaque */
        FillRect( color_dc, &r, white_brush );  /* visible square */
    }

    SelectObject( color_dc, old_color_bmp );
    SelectObject( mask_dc, old_mask_bmp );
    DeleteDC( color_dc );
    DeleteDC( mask_dc );
    ReleaseDC( NULL, screen_dc );

    ii.fIcon = TRUE;
    ii.xHotspot = 0;
    ii.yHotspot = 0;
    ii.hbmMask = mask_bmp;
    ii.hbmColor = color_bmp;

    icon = CreateIconIndirect( &ii );

    DeleteObject( color_bmp );
    DeleteObject( mask_bmp );

    return icon;
}

/* (re)loads the Start button icon: the user's chosen .ico file if one is
 * set and still loads successfully, otherwise the built-in default */
static void reload_start_icon(void)
{
    HICON new_icon = NULL;
    HICON old_icon = start_icon;

    if (start_icon_path_setting[0])
    {
        new_icon = (HICON)LoadImageW( NULL, start_icon_path_setting, IMAGE_ICON, 0, 0,
                                       LR_LOADFROMFILE | LR_DEFAULTSIZE );
        if (!new_icon)
            WARN( "failed to load custom start icon %s, using default\n",
                  debugstr_w( start_icon_path_setting ));
    }

    if (!new_icon) new_icon = create_default_start_icon();
    if (!new_icon)
    {
        ERR( "failed to create even the default start icon\n" );
        return;
    }

    start_icon = new_icon;
    if (old_icon) DestroyIcon( old_icon );

    if (tray_window) InvalidateRect( tray_window, NULL, TRUE );
}

static void load_taskbar_settings(void)
{
    HKEY hkey;
    DWORD value, size, type;

    taskbar_height_setting = 0;
    autohide_enabled = FALSE;
    reveal_width_setting = 2;
    reveal_align_setting = 0;
    autohide_delay_setting = 0;
    always_on_top_setting = TRUE;
    icon_only_setting = FALSE;
    taskbar_opacity_setting = 255;
    taskbar_color_setting = WIN10_TASKBAR_BG;
    accent_thickness_setting = 3;
    accent_color_mode_setting = 0;
    accent_color_setting = WIN10_ACCENT_COLOR;
    start_icon_path_setting[0] = 0;
    taskbar_icon_size_setting = 0;
    reveal_color_setting = WIN10_TASKBAR_BG;
    reveal_opacity_setting = 255;
    reveal_span_setting = 220;

    if (RegOpenKeyW( HKEY_CURRENT_USER, L"Software\\Wine\\Explorer\\Taskbar", &hkey ))
        return;

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"Height", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        taskbar_height_setting = max( TASKBAR_MIN_HEIGHT, min( TASKBAR_MAX_HEIGHT, (int)value ));

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"AutoHide", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        autohide_enabled = value != 0;

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"RevealWidth", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        reveal_width_setting = max( 1, min( 10, (int)value ));

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"RevealAlign", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        reveal_align_setting = max( 0, min( 2, (int)value ));

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"AutoHideDelay", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        autohide_delay_setting = max( 0, min( 5, (int)value ));

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"AlwaysOnTop", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        always_on_top_setting = value != 0;

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"IconOnly", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        icon_only_setting = value != 0;

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"Opacity", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        taskbar_opacity_setting = max( 20, min( 255, (int)value ));

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"TaskbarColor", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        taskbar_color_setting = (COLORREF)value;

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"AccentThickness", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        accent_thickness_setting = max( 1, min( 6, (int)value ));

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"AccentColorMode", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        accent_color_mode_setting = max( 0, min( 2, (int)value ));

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"AccentColor", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        accent_color_setting = (COLORREF)value;

    size = sizeof(start_icon_path_setting);
    if (RegQueryValueExW( hkey, L"StartIconPath", NULL, &type, (LPBYTE)start_icon_path_setting, &size ) ||
        type != REG_SZ)
        start_icon_path_setting[0] = 0;

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"IconSize", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        taskbar_icon_size_setting = max( 0, min( 32, (int)value ));

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"RevealColor", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        reveal_color_setting = (COLORREF)value;

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"RevealOpacity", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        reveal_opacity_setting = max( 0, min( 255, (int)value ));

    size = sizeof(value);
    if (!RegQueryValueExW( hkey, L"RevealSpan", NULL, &type, (LPBYTE)&value, &size ) && type == REG_DWORD)
        reveal_span_setting = max( 40, min( 2000, (int)value ));

    RegCloseKey( hkey );
}

/* persist the current taskbar height / auto-hide / reveal-strip settings */
static void save_taskbar_settings(void)
{
    HKEY hkey;
    DWORD value;

    if (RegCreateKeyExW( HKEY_CURRENT_USER, L"Software\\Wine\\Explorer\\Taskbar", 0, NULL,
                          0, KEY_SET_VALUE, NULL, &hkey, NULL ))
    {
        ERR( "failed to open/create taskbar settings key\n" );
        return;
    }

    value = taskbar_height_setting;
    RegSetValueExW( hkey, L"Height", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = autohide_enabled ? 1 : 0;
    RegSetValueExW( hkey, L"AutoHide", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = reveal_width_setting;
    RegSetValueExW( hkey, L"RevealWidth", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = reveal_align_setting;
    RegSetValueExW( hkey, L"RevealAlign", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = autohide_delay_setting;
    RegSetValueExW( hkey, L"AutoHideDelay", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = always_on_top_setting ? 1 : 0;
    RegSetValueExW( hkey, L"AlwaysOnTop", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = icon_only_setting ? 1 : 0;
    RegSetValueExW( hkey, L"IconOnly", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = taskbar_opacity_setting;
    RegSetValueExW( hkey, L"Opacity", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = taskbar_color_setting;
    RegSetValueExW( hkey, L"TaskbarColor", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = accent_thickness_setting;
    RegSetValueExW( hkey, L"AccentThickness", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = accent_color_mode_setting;
    RegSetValueExW( hkey, L"AccentColorMode", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = accent_color_setting;
    RegSetValueExW( hkey, L"AccentColor", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    RegSetValueExW( hkey, L"StartIconPath", 0, REG_SZ, (BYTE *)start_icon_path_setting,
                    (lstrlenW( start_icon_path_setting ) + 1) * sizeof(WCHAR) );
    value = taskbar_icon_size_setting;
    RegSetValueExW( hkey, L"IconSize", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = reveal_color_setting;
    RegSetValueExW( hkey, L"RevealColor", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = reveal_opacity_setting;
    RegSetValueExW( hkey, L"RevealOpacity", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    value = reveal_span_setting;
    RegSetValueExW( hkey, L"RevealSpan", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );

    RegCloseKey( hkey );
}

/* current screen-edge "reveal strip" rectangle used to detect the mouse while
 * the taskbar is auto-hidden; only the bottom edge is implemented for now */
static void get_reveal_rect( RECT *rect )
{
    int screen_w = GetSystemMetrics( SM_CXSCREEN );
    int screen_h = GetSystemMetrics( SM_CYSCREEN );
    int thickness = max( 1, reveal_width_setting );
    int span = max( 1, min( screen_w, reveal_span_setting ));

    SetRect( rect, 0, screen_h - thickness, screen_w, screen_h );

    switch (reveal_align_setting)
    {
    case 1: /* center */
        rect->left = (screen_w - span) / 2;
        rect->right = rect->left + span;
        break;
    case 2: /* right */
        rect->left = screen_w - span;
        break;
    default: /* left */
        rect->right = span;
        break;
    }
}

static void set_all_buttons_visible( BOOL visible )
{
    struct taskbar_button *win;
    int cmd = visible ? SW_SHOWNA : SW_HIDE;

    LIST_FOR_EACH_ENTRY( win, &taskbar_buttons, struct taskbar_button, entry )
        ShowWindow( win->button, cmd );

    if (clock_button) ShowWindow( clock_button, cmd );
    if (show_desktop_button) ShowWindow( show_desktop_button, cmd );
    if (notify_chevron_button) ShowWindow( notify_chevron_button, cmd );
}

static void collapse_taskbar(void)
{
    RECT rect;

    if (taskbar_autohidden) return;
    get_reveal_rect( &rect );
    set_all_buttons_visible( FALSE );
    SetWindowPos( tray_window, HWND_TOPMOST, rect.left, rect.top, rect.right - rect.left,
                  rect.bottom - rect.top, SWP_NOACTIVATE );
    SetLayeredWindowAttributes( tray_window, 0, (BYTE)reveal_opacity_setting, LWA_ALPHA );
    InvalidateRect( tray_window, NULL, TRUE );
    taskbar_autohidden = TRUE;
}

static void expand_taskbar(void)
{
    if (!taskbar_autohidden) return;
    SetWindowPos( tray_window, HWND_TOPMOST, 0, GetSystemMetrics( SM_CYSCREEN ) - tray_height,
                  tray_width, tray_height, SWP_NOACTIVATE );
    SetLayeredWindowAttributes( tray_window, 0, (BYTE)taskbar_opacity_setting, LWA_ALPHA );
    taskbar_autohidden = FALSE;
    set_all_buttons_visible( TRUE );
    sync_taskbar_buttons();
    update_clock_text();
}

/* polled on a timer rather than WM_MOUSEMOVE, since the mouse is usually
 * outside our window while the taskbar is collapsed */
static void CALLBACK autohide_poll( HWND hwnd, UINT msg, UINT_PTR id, DWORD time )
{
    POINT pt;
    RECT taskbar_rect;

    if (!enable_taskbar)
    {
        KillTimer( tray_window, AUTOHIDE_POLL_TIMER );
        return;
    }

    if (!autohide_enabled && !always_on_top_setting)
    {
        KillTimer( tray_window, AUTOHIDE_POLL_TIMER );
        return;
    }

    /* fullscreen/exclusive-mode apps can grab the topmost spot for
     * themselves; periodically take it back if the user asked for it */
    if (always_on_top_setting)
        SetWindowPos( tray_window, HWND_TOPMOST, 0, 0, 0, 0,
                      SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE );

    if (!autohide_enabled) return;

    GetCursorPos( &pt );

    if (taskbar_autohidden)
    {
        RECT reveal;
        get_reveal_rect( &reveal );
        if (PtInRect( &reveal, pt ))
        {
            expand_taskbar();
            outside_ticks = 0;
        }
    }
    else if (!height_dragging)
    {
        GetWindowRect( tray_window, &taskbar_rect );
        if (!PtInRect( &taskbar_rect, pt ))
        {
            outside_ticks++;
            if (outside_ticks * AUTOHIDE_POLL_MS >= autohide_delay_setting * 1000)
                collapse_taskbar();
        }
        else outside_ticks = 0;
    }
}

/* called whenever auto-hide / always-on-top are changed from the settings
 * dialog, and once at startup */
static void update_autohide_state(void)
{
    if (!enable_taskbar) return;

    outside_ticks = 0;

    if (autohide_enabled || always_on_top_setting)
    {
        SetTimer( tray_window, AUTOHIDE_POLL_TIMER, AUTOHIDE_POLL_MS, autohide_poll );
    }
    else
    {
        KillTimer( tray_window, AUTOHIDE_POLL_TIMER );
    }

    if (!autohide_enabled && taskbar_autohidden) expand_taskbar();
}

/* read-only accessor used by the settings dialog (settingswnd.c) */
void get_taskbar_settings( struct taskbar_settings *s )
{
    s->height = taskbar_height_setting ? taskbar_height_setting : tray_height;
    s->autohide = autohide_enabled;
    s->reveal_width = reveal_width_setting;
    s->reveal_align = reveal_align_setting;
    s->autohide_delay = autohide_delay_setting;
    s->always_on_top = always_on_top_setting;
    s->icon_only = icon_only_setting;
    s->opacity = taskbar_opacity_setting;
    s->taskbar_color = taskbar_color_setting;
    s->accent_thickness = accent_thickness_setting;
    s->accent_color_mode = accent_color_mode_setting;
    s->accent_color = accent_color_setting;
    lstrcpynW( s->start_icon_path, start_icon_path_setting, ARRAY_SIZE(s->start_icon_path) );
    s->icon_size = taskbar_icon_size_setting;
    s->reveal_color = reveal_color_setting;
    s->reveal_opacity = reveal_opacity_setting;
    s->reveal_span = reveal_span_setting;
}

/* called by the settings dialog (settingswnd.c) when the user hits OK/Apply */
void apply_taskbar_settings( const struct taskbar_settings *s )
{
    BOOL icon_changed = lstrcmpW( start_icon_path_setting, s->start_icon_path ) != 0;

    taskbar_height_setting = max( TASKBAR_MIN_HEIGHT, min( TASKBAR_MAX_HEIGHT, s->height ));
    autohide_enabled = s->autohide;
    reveal_width_setting = max( 1, min( 10, s->reveal_width ));
    reveal_align_setting = max( 0, min( 2, s->reveal_align ));
    autohide_delay_setting = max( 0, min( 5, s->autohide_delay ));
    always_on_top_setting = s->always_on_top;
    icon_only_setting = s->icon_only;
    taskbar_opacity_setting = max( 20, min( 255, s->opacity ));  /* never fully invisible */
    taskbar_color_setting = s->taskbar_color;
    accent_thickness_setting = max( 1, min( 6, s->accent_thickness ));
    accent_color_mode_setting = max( 0, min( 2, s->accent_color_mode ));
    accent_color_setting = s->accent_color;
    lstrcpynW( start_icon_path_setting, s->start_icon_path, ARRAY_SIZE(start_icon_path_setting) );
    taskbar_icon_size_setting = max( 0, min( 32, s->icon_size ));
    reveal_color_setting = s->reveal_color;
    reveal_opacity_setting = max( 0, min( 255, s->reveal_opacity ));
    reveal_span_setting = max( 40, min( 2000, s->reveal_span ));

    save_taskbar_settings();

    if (icon_changed) reload_start_icon();

    if (tray_window)
        SetLayeredWindowAttributes( tray_window, 0, (BYTE)taskbar_opacity_setting, LWA_ALPHA );

    if (enable_taskbar)
    {
        do_show_systray();
        update_autohide_state();
    }
    else if (tray_window)
    {
        InvalidateRect( tray_window, NULL, TRUE );
    }
}

static BOOL CALLBACK show_desktop_enum_proc( HWND hwnd, LPARAM lparam )
{
    struct minimized_window *entry;

    if (hwnd == tray_window) return TRUE;
    if (!IsWindowVisible( hwnd ) || IsIconic( hwnd )) return TRUE;
    if (GetWindow( hwnd, GW_OWNER )) return TRUE;  /* skip dialogs/tool windows */

    if (!(entry = malloc( sizeof(*entry) ))) return TRUE;
    entry->hwnd = hwnd;
    list_add_tail( &desktop_minimized_list, &entry->entry );
    ShowWindow( hwnd, SW_MINIMIZE );
    return TRUE;
}

/* "Show Desktop": minimizes every top-level window the first time, restores
 * exactly those windows (not anything already minimized beforehand) the
 * next time. Reachable today via TRAY_MINIMIZE_ALL/_UNDO and by
 * double-clicking empty taskbar space; a dedicated corner button is a
 * reasonable follow-up once this is confirmed working. */
static void toggle_show_desktop(void)
{
    if (!desktop_shown)
    {
        EnumWindows( show_desktop_enum_proc, 0 );
        desktop_shown = TRUE;
    }
    else
    {
        struct minimized_window *entry, *next;

        LIST_FOR_EACH_ENTRY_SAFE( entry, next, &desktop_minimized_list, struct minimized_window, entry )
        {
            if (IsWindow( entry->hwnd )) ShowWindow( entry->hwnd, SW_RESTORE );
            list_remove( &entry->entry );
            free( entry );
        }
        desktop_shown = FALSE;
    }
}

static void do_hide_systray(void)
{
    ShowWindow( tray_window, SW_HIDE );
}

static void do_show_systray(void)
{
    SIZE size;
    NONCLIENTMETRICSW ncm;
    HFONT font;
    HDC hdc;

    if (!enable_taskbar)
    {
        size = get_window_size();
        SetWindowPos( tray_window, 0, 0, 0, size.cx, size.cy, SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW );
        return;
    }

    hdc = GetDC( 0 );

    ncm.cbSize = sizeof(NONCLIENTMETRICSW);
    SystemParametersInfoW( SPI_GETNONCLIENTMETRICS, sizeof(NONCLIENTMETRICSW), &ncm, 0 );
    font = CreateFontIndirectW( &ncm.lfCaptionFont );
    /* FIXME: Implement BCM_GETIDEALSIZE and use that instead. */
    SelectObject( hdc, font );
    GetTextExtentPointA( hdc, "abcdefghijklmnopqrstuvwxyz", 26, &size );
    taskbar_button_width = size.cx;
    GetTextExtentPointW( hdc, start_label, lstrlenW(start_label), &size );
    /* add some margins (FIXME) */
    size.cx += 12 + GetSystemMetrics( SM_CXSMICON );
    size.cy += 4;
    ReleaseDC( 0, hdc );
    DeleteObject( font );

    tray_width = GetSystemMetrics( SM_CXSCREEN );
    tray_height = taskbar_height_setting ? taskbar_height_setting : max( icon_cy, size.cy );
    start_button_width = size.cx;
    taskbar_autohidden = FALSE;  /* re-evaluated by update_autohide_state() below */
    SetWindowPos( tray_window, always_on_top_setting ? HWND_TOPMOST : HWND_TOP, 0,
                  GetSystemMetrics( SM_CYSCREEN ) - tray_height,
                  tray_width, tray_height, SWP_NOACTIVATE | SWP_SHOWWINDOW );
    sync_taskbar_buttons();

    if (autohide_enabled) collapse_taskbar();
}

static LRESULT WINAPI shell_traywnd_proc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    switch (msg)
    {
    case WM_COPYDATA:
        return handle_incoming((HWND)wparam, (COPYDATASTRUCT *)lparam);

    case WM_DISPLAYCHANGE:
        if (!show_systray) do_hide_systray();
        else if (!nb_displayed && !enable_taskbar) do_hide_systray();
        else do_show_systray();
        break;

    case WM_WINDOWPOSCHANGING:
    {
        WINDOWPOS *p = (WINDOWPOS *)lparam;

        if (p->flags & SWP_SHOWWINDOW && (!show_systray || !nb_displayed) && !enable_taskbar)
        {
            TRACE( "WM_WINDOWPOSCHANGING clearing SWP_SHOWWINDOW.\n" );
            p->flags &= ~SWP_SHOWWINDOW;
        }
        break;
    }

    case WM_MOVE:
        update_systray_balloon_position();
        break;

    case WM_CLOSE:
        /* don't destroy the tray window, just hide it */
        ShowWindow( hwnd, SW_HIDE );
        hide_balloon( balloon_icon );
        show_systray = FALSE;
        return 0;

    case WM_DRAWITEM:
    {
        const DRAWITEMSTRUCT *dis = (const DRAWITEMSTRUCT *)lparam;
        switch (dis->CtlID)
        {
        case CLOCK_BUTTON_ID: paint_clock_button( dis ); break;
        case SHOW_DESKTOP_BUTTON_ID: paint_show_desktop_button( dis ); break;
        case NOTIFY_CHEVRON_ID: paint_notify_chevron( dis ); break;
        default: paint_taskbar_button( dis ); break;
        }
        break;
    }

    case WM_ERASEBKGND:
    {
        RECT rc;
        HBRUSH brush = CreateSolidBrush( taskbar_autohidden ? reveal_color_setting : taskbar_color_setting );
        GetClientRect( hwnd, &rc );
        FillRect( (HDC)wparam, &rc, brush );
        DeleteObject( brush );
        return 1;
    }

    case WM_TIMER:
        if (wparam == CLOCK_TIMER_ID) { update_clock_text(); return 0; }
        break;

    case WM_COMMAND:
        if (LOWORD(wparam) == ID_TASKBAR_SETTINGS_CMD)
        {
            show_taskbar_settings( tray_window );
            break;
        }
        if (HIWORD(wparam) == BN_CLICKED)
        {
            if (LOWORD(wparam) == TRAY_MINIMIZE_ALL || LOWORD(wparam) == TRAY_MINIMIZE_ALL_UNDO ||
                LOWORD(wparam) == SHOW_DESKTOP_BUTTON_ID)
            {
                toggle_show_desktop();
                break;
            }
            if (LOWORD(wparam) == NOTIFY_CHEVRON_ID || LOWORD(wparam) == CLOCK_BUTTON_ID)
            {
                /* chevron: visual placeholder only, nothing to show yet.
                 * clock: no calendar flyout yet. Neither is an app window,
                 * so neither goes through click_taskbar_button. */
                break;
            }
            click_taskbar_button( (HWND)lparam );
        }
        break;

    case WM_SETCURSOR:
        if (enable_taskbar && !taskbar_autohidden && !height_dragging)
        {
            POINT pt;
            GetCursorPos( &pt );
            ScreenToClient( hwnd, &pt );
            if (pt.y >= 0 && pt.y <= TASKBAR_DRAG_BORDER)
            {
                SetCursor( LoadCursorW( 0, (const WCHAR *)IDC_SIZENS ) );
                return TRUE;
            }
        }
        return DefWindowProcW( hwnd, msg, wparam, lparam );

    case WM_LBUTTONDOWN:
    {
        int y = (SHORT)HIWORD( lparam );

        if (enable_taskbar && !taskbar_autohidden && y >= 0 && y <= TASKBAR_DRAG_BORDER)
        {
            POINT pt = { (SHORT)LOWORD( lparam ), (SHORT)HIWORD( lparam ) };

            ClientToScreen( hwnd, &pt );
            height_dragging = TRUE;
            height_drag_start_y = pt.y;
            height_drag_start_height = tray_height;
            SetCapture( hwnd );
        }
        break;
    }

    case WM_MOUSEMOVE:
        if (height_dragging)
        {
            POINT pt = { (SHORT)LOWORD( lparam ), (SHORT)HIWORD( lparam ) };
            int new_height;

            ClientToScreen( hwnd, &pt );
            new_height = height_drag_start_height + (height_drag_start_y - pt.y);
            new_height = max( TASKBAR_MIN_HEIGHT, min( TASKBAR_MAX_HEIGHT, new_height ));

            if (new_height != tray_height)
            {
                tray_height = new_height;
                SetWindowPos( tray_window, 0, 0, GetSystemMetrics( SM_CYSCREEN ) - tray_height,
                              tray_width, tray_height, SWP_NOZORDER | SWP_NOACTIVATE );
                sync_taskbar_buttons();
            }
        }
        break;

    case WM_LBUTTONUP:
        if (height_dragging)
        {
            height_dragging = FALSE;
            ReleaseCapture();
            taskbar_height_setting = tray_height;
            save_taskbar_settings();
        }
        break;

    case WM_CAPTURECHANGED:
        height_dragging = FALSE;
        break;

    case WM_LBUTTONDBLCLK:
        /* only fires for clicks on empty taskbar background; a click on a
         * button is handled by that child button, not bubbled up here */
        toggle_show_desktop();
        break;

    case WM_CONTEXTMENU:
        show_taskbar_contextmenu( (HWND)wparam, lparam );
        break;

    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_INITMENUPOPUP:
    case WM_MENUCOMMAND:
        return menu_wndproc(hwnd, msg, wparam, lparam);

    case WM_USER + 0:
        update_systray_balloon_position();
        return 0;

    case WM_USER + 1:
    {
        struct icon *icon;

        LIST_FOR_EACH_ENTRY( icon, &icon_list, struct icon, entry )
        {
            if (!icon->window) continue;
            hide_icon( icon );
            show_icon( icon );
        }

        return 0;
    }

    default:
        return DefWindowProcW( hwnd, msg, wparam, lparam );
    }
    return 0;
}

/* notification posted to the desktop window */
void handle_parent_notify( HWND hwnd, WPARAM wp )
{
    switch (LOWORD(wp))
    {
    case WM_CREATE:
        add_taskbar_button( hwnd );
        break;
    case WM_DESTROY:
        remove_taskbar_button( hwnd );
        cleanup_systray_window( hwnd );
        break;
    }
    sync_taskbar_buttons();
}

/* this function creates the listener window */
void initialize_systray( BOOL arg_using_root, BOOL arg_enable_shell, BOOL arg_show_systray, BOOL arg_no_tray_items )
{
    RECT work_rect, primary_rect, taskbar_rect;

    shell_traywnd_class.hIcon = LoadIconW( 0, (const WCHAR *)IDI_WINLOGO );
    shell_traywnd_class.hCursor = LoadCursorW( 0, (const WCHAR *)IDC_ARROW );
    shell_traywnd_class.hbrBackground = CreateSolidBrush( WIN10_TASKBAR_BG );
    tray_icon_class.hIcon = shell_traywnd_class.hIcon;
    tray_icon_class.hCursor = shell_traywnd_class.hCursor;

    icon_cx = GetSystemMetrics( SM_CXSMICON ) + 2*ICON_BORDER;
    icon_cy = GetSystemMetrics( SM_CYSMICON ) + 2*ICON_BORDER;

    if (arg_using_root)
    {
        show_systray = arg_show_systray;
        enable_taskbar = FALSE;
        enable_dock = TRUE;
    }
    else
    {
        show_systray = arg_show_systray && !arg_enable_shell;
        enable_taskbar = arg_enable_shell;
        enable_dock = FALSE;
    }

    no_tray_items = arg_no_tray_items;

    /* register the systray listener window class */
    if (!RegisterClassExW( &shell_traywnd_class ))
    {
        ERR( "Could not register SysTray window class\n" );
        return;
    }
    if (!RegisterClassExW( &tray_icon_class ))
    {
        ERR( "Could not register Wine SysTray window classes\n" );
        return;
    }

    if (enable_taskbar)
    {
        SystemParametersInfoW( SPI_GETWORKAREA, 0, &work_rect, 0 );
        SetRect( &primary_rect, 0, 0, GetSystemMetrics( SM_CXSCREEN ), GetSystemMetrics( SM_CYSCREEN ) );
        SubtractRect( &taskbar_rect, &primary_rect, &work_rect );

        tray_window = CreateWindowExW( WS_EX_NOACTIVATE | WS_EX_LAYERED, shell_traywnd_class.lpszClassName, NULL,
                                       WS_POPUP, taskbar_rect.left, taskbar_rect.top,
                                       taskbar_rect.right - taskbar_rect.left,
                                       taskbar_rect.bottom - taskbar_rect.top, 0, 0, 0, 0 );
    }
    else
    {
        SIZE size = get_window_size();
        tray_window = CreateWindowExW( 0, shell_traywnd_class.lpszClassName, L"", WS_CAPTION | WS_SYSMENU,
                                       CW_USEDEFAULT, CW_USEDEFAULT, size.cx, size.cy, 0, 0, 0, 0 );
        NtUserMessageCall( tray_window, WINE_SYSTRAY_DOCK_INIT, 0, 0, NULL, NtUserSystemTrayCall, FALSE );
    }

    if (!tray_window)
    {
        ERR( "Could not create tray window\n" );
        return;
    }

    LoadStringW( NULL, IDS_START_LABEL, start_label, ARRAY_SIZE( start_label ));

    load_taskbar_settings();
    reload_start_icon();

    if (enable_taskbar)
        SetLayeredWindowAttributes( tray_window, 0, (BYTE)taskbar_opacity_setting, LWA_ALPHA );

    add_taskbar_button( 0 );

    if (enable_taskbar)
    {
        clock_button = CreateWindowW( WC_BUTTONW, NULL, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                      0, 0, 0, 0, tray_window, (HMENU)CLOCK_BUTTON_ID, NULL, NULL );
        show_desktop_button = CreateWindowW( WC_BUTTONW, NULL, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                             0, 0, 0, 0, tray_window, (HMENU)SHOW_DESKTOP_BUTTON_ID,
                                             NULL, NULL );
        notify_chevron_button = CreateWindowW( WC_BUTTONW, NULL, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                               0, 0, 0, 0, tray_window, (HMENU)NOTIFY_CHEVRON_ID,
                                               NULL, NULL );
        update_clock_text();
        SetTimer( tray_window, CLOCK_TIMER_ID, 15000, NULL );

        do_show_systray();
        update_autohide_state();
    }
    else do_hide_systray();
}
