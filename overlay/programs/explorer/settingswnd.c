/*
 * Taskbar settings dialog
 *
 * Lets the user adjust taskbar height, always-on-top, icon/title display,
 * taskbar color, the Start button icon, transparency, the running-app
 * indicator's thickness and color, and auto-hide (including its reveal
 * strip and hide delay). Settings are persisted under
 * HKCU\Software\Wine\Explorer\Taskbar by systray.c.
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

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>

#include <wine/debug.h>

#include "explorer_private.h"
#include "resource.h"

WINE_DEFAULT_DEBUG_CHANNEL(explorer);

static const WCHAR *const align_names[] = { L"Left", L"Center", L"Right" };
static const WCHAR *const accent_mode_names[] =
{
    L"Default accent", L"Fixed color", L"Random per app"
};

/* dialog-session state for the settings that have no plain on-screen
 * number/text representation (colors, the custom icon file path); safe as
 * file-scope statics since this dialog is always modal (one at a time) */
static COLORREF dlg_taskbar_color;
static COLORREF dlg_accent_color;
static COLORREF dlg_reveal_color;
static WCHAR    dlg_start_icon_path[MAX_PATH];

static void update_icon_preview( HWND hwnd )
{
    HICON icon = NULL;
    HICON old;

    if (dlg_start_icon_path[0])
        icon = (HICON)LoadImageW( NULL, dlg_start_icon_path, IMAGE_ICON, 20, 20, LR_LOADFROMFILE );

    if (!icon) icon = create_default_start_icon();

    old = (HICON)SendDlgItemMessageW( hwnd, IDC_START_ICON_PREVIEW, STM_SETICON, (WPARAM)icon, 0 );
    if (old) DestroyIcon( old );
}

static void set_accent_controls_enabled( HWND hwnd, int mode )
{
    EnableWindow( GetDlgItem( hwnd, IDC_ACCENT_COLOR_BTN ), mode == 1 );
}

static void set_autohide_controls_enabled( HWND hwnd, BOOL on )
{
    EnableWindow( GetDlgItem( hwnd, IDC_REVEAL_WIDTH ), on );
    EnableWindow( GetDlgItem( hwnd, IDC_REVEAL_WIDTH_SPIN ), on );
    EnableWindow( GetDlgItem( hwnd, IDC_REVEAL_SPAN ), on );
    EnableWindow( GetDlgItem( hwnd, IDC_REVEAL_SPAN_SPIN ), on );
    EnableWindow( GetDlgItem( hwnd, IDC_REVEAL_ALIGN ), on );
    EnableWindow( GetDlgItem( hwnd, IDC_REVEAL_COLOR_BTN ), on );
    EnableWindow( GetDlgItem( hwnd, IDC_REVEAL_OPACITY_SLIDER ), on );
    EnableWindow( GetDlgItem( hwnd, IDC_AUTOHIDE_DELAY_SLIDER ), on );
}

static BOOL pick_color( HWND owner, COLORREF *color )
{
    static COLORREF custom_colors[16];
    CHOOSECOLORW cc;

    ZeroMemory( &cc, sizeof(cc) );
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = owner;
    cc.rgbResult = *color;
    cc.lpCustColors = custom_colors;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;

    if (!ChooseColorW( &cc )) return FALSE;

    *color = cc.rgbResult;
    return TRUE;
}

/* only .ico is supported for now: .bmp has no built-in transparency and
 * other formats (.png etc.) would need GDI+ to decode, which isn't wired
 * up here yet */
static BOOL browse_for_icon( HWND owner, WCHAR *path_out, DWORD path_out_size )
{
    OPENFILENAMEW ofn;
    WCHAR buf[MAX_PATH] = L"";

    ZeroMemory( &ofn, sizeof(ofn) );
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"Icon Files (*.ico)\0*.ico\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = ARRAY_SIZE(buf);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"Choose Start Button Icon (.ico)";

    if (!GetOpenFileNameW( &ofn )) return FALSE;

    lstrcpynW( path_out, buf, path_out_size );
    return TRUE;
}

static void init_controls( HWND hwnd )
{
    struct taskbar_settings s;
    HWND combo;
    UINT i;

    get_taskbar_settings( &s );

    SendDlgItemMessageW( hwnd, IDC_TASKBAR_HEIGHT_SPIN, UDM_SETRANGE32, 24, 96 );
    SendDlgItemMessageW( hwnd, IDC_TASKBAR_HEIGHT_SPIN, UDM_SETPOS32, 0, s.height );

    CheckDlgButton( hwnd, IDC_ALWAYSONTOP_CHECK, s.always_on_top ? BST_CHECKED : BST_UNCHECKED );
    CheckRadioButton( hwnd, IDC_SHOW_ICONTITLE, IDC_SHOW_ICONONLY,
                      s.icon_only ? IDC_SHOW_ICONONLY : IDC_SHOW_ICONTITLE );

    dlg_taskbar_color = s.taskbar_color;
    dlg_accent_color = s.accent_color;
    dlg_reveal_color = s.reveal_color;
    lstrcpynW( dlg_start_icon_path, s.start_icon_path, ARRAY_SIZE(dlg_start_icon_path) );
    update_icon_preview( hwnd );

    SendDlgItemMessageW( hwnd, IDC_TRANSPARENCY_SLIDER, TBM_SETRANGE, TRUE, MAKELPARAM(20, 255) );
    SendDlgItemMessageW( hwnd, IDC_TRANSPARENCY_SLIDER, TBM_SETPOS, TRUE, s.opacity );

    SendDlgItemMessageW( hwnd, IDC_ICON_SIZE_SLIDER, TBM_SETRANGE, TRUE, MAKELPARAM(12, 32) );
    SendDlgItemMessageW( hwnd, IDC_ICON_SIZE_SLIDER, TBM_SETPOS, TRUE, s.icon_size ? s.icon_size : 16 );

    SendDlgItemMessageW( hwnd, IDC_ACCENT_THICKNESS_SLIDER, TBM_SETRANGE, TRUE, MAKELPARAM(1, 6) );
    SendDlgItemMessageW( hwnd, IDC_ACCENT_THICKNESS_SLIDER, TBM_SETPOS, TRUE, s.accent_thickness );

    combo = GetDlgItem( hwnd, IDC_ACCENT_COLOR_MODE );
    for (i = 0; i < ARRAY_SIZE(accent_mode_names); i++)
        SendMessageW( combo, CB_ADDSTRING, 0, (LPARAM)accent_mode_names[i] );
    SendMessageW( combo, CB_SETCURSEL, s.accent_color_mode, 0 );
    set_accent_controls_enabled( hwnd, s.accent_color_mode );

    CheckDlgButton( hwnd, IDC_AUTOHIDE_CHECK, s.autohide ? BST_CHECKED : BST_UNCHECKED );

    SendDlgItemMessageW( hwnd, IDC_REVEAL_WIDTH_SPIN, UDM_SETRANGE32, 1, 10 );
    SendDlgItemMessageW( hwnd, IDC_REVEAL_WIDTH_SPIN, UDM_SETPOS32, 0, s.reveal_width );

    SendDlgItemMessageW( hwnd, IDC_REVEAL_SPAN_SPIN, UDM_SETRANGE32, 40, 2000 );
    SendDlgItemMessageW( hwnd, IDC_REVEAL_SPAN_SPIN, UDM_SETPOS32, 0, s.reveal_span );

    combo = GetDlgItem( hwnd, IDC_REVEAL_ALIGN );
    for (i = 0; i < ARRAY_SIZE(align_names); i++)
        SendMessageW( combo, CB_ADDSTRING, 0, (LPARAM)align_names[i] );
    SendMessageW( combo, CB_SETCURSEL, s.reveal_align, 0 );

    SendDlgItemMessageW( hwnd, IDC_REVEAL_OPACITY_SLIDER, TBM_SETRANGE, TRUE, MAKELPARAM(0, 255) );
    SendDlgItemMessageW( hwnd, IDC_REVEAL_OPACITY_SLIDER, TBM_SETPOS, TRUE, s.reveal_opacity );

    SendDlgItemMessageW( hwnd, IDC_AUTOHIDE_DELAY_SLIDER, TBM_SETRANGE, TRUE, MAKELPARAM(0, 5) );
    SendDlgItemMessageW( hwnd, IDC_AUTOHIDE_DELAY_SLIDER, TBM_SETPOS, TRUE, s.autohide_delay );

    set_autohide_controls_enabled( hwnd, s.autohide );
}

/* repopulates the form with built-in defaults; does NOT apply or save
 * anything -- the user still has to press Apply or OK, same as any other
 * change in this dialog */
static void reset_controls_to_defaults( HWND hwnd )
{
    SendDlgItemMessageW( hwnd, IDC_TASKBAR_HEIGHT_SPIN, UDM_SETPOS32, 0, 40 );
    CheckDlgButton( hwnd, IDC_ALWAYSONTOP_CHECK, BST_CHECKED );
    CheckRadioButton( hwnd, IDC_SHOW_ICONTITLE, IDC_SHOW_ICONONLY, IDC_SHOW_ICONTITLE );

    dlg_taskbar_color = RGB(32,32,32);
    dlg_accent_color = RGB(0,120,215);
    dlg_reveal_color = RGB(32,32,32);
    dlg_start_icon_path[0] = 0;
    update_icon_preview( hwnd );

    SendDlgItemMessageW( hwnd, IDC_TRANSPARENCY_SLIDER, TBM_SETPOS, TRUE, 255 );
    SendDlgItemMessageW( hwnd, IDC_ICON_SIZE_SLIDER, TBM_SETPOS, TRUE, 16 );
    SendDlgItemMessageW( hwnd, IDC_ACCENT_THICKNESS_SLIDER, TBM_SETPOS, TRUE, 3 );
    SendMessageW( GetDlgItem( hwnd, IDC_ACCENT_COLOR_MODE ), CB_SETCURSEL, 0, 0 );
    set_accent_controls_enabled( hwnd, 0 );

    CheckDlgButton( hwnd, IDC_AUTOHIDE_CHECK, BST_UNCHECKED );
    SendDlgItemMessageW( hwnd, IDC_REVEAL_WIDTH_SPIN, UDM_SETPOS32, 0, 2 );
    SendDlgItemMessageW( hwnd, IDC_REVEAL_SPAN_SPIN, UDM_SETPOS32, 0, 220 );
    SendMessageW( GetDlgItem( hwnd, IDC_REVEAL_ALIGN ), CB_SETCURSEL, 0, 0 );
    SendDlgItemMessageW( hwnd, IDC_REVEAL_OPACITY_SLIDER, TBM_SETPOS, TRUE, 255 );
    SendDlgItemMessageW( hwnd, IDC_AUTOHIDE_DELAY_SLIDER, TBM_SETPOS, TRUE, 0 );
    set_autohide_controls_enabled( hwnd, FALSE );
}

static void apply_from_controls( HWND hwnd )
{
    struct taskbar_settings s;
    LRESULT sel;

    ZeroMemory( &s, sizeof(s) );

    s.height = GetDlgItemInt( hwnd, IDC_TASKBAR_HEIGHT, NULL, FALSE );
    s.always_on_top = IsDlgButtonChecked( hwnd, IDC_ALWAYSONTOP_CHECK ) == BST_CHECKED;
    s.icon_only = IsDlgButtonChecked( hwnd, IDC_SHOW_ICONONLY ) == BST_CHECKED;

    s.taskbar_color = dlg_taskbar_color;
    s.accent_color = dlg_accent_color;
    s.reveal_color = dlg_reveal_color;
    lstrcpynW( s.start_icon_path, dlg_start_icon_path, ARRAY_SIZE(s.start_icon_path) );

    s.opacity = (int)SendDlgItemMessageW( hwnd, IDC_TRANSPARENCY_SLIDER, TBM_GETPOS, 0, 0 );
    s.icon_size = (int)SendDlgItemMessageW( hwnd, IDC_ICON_SIZE_SLIDER, TBM_GETPOS, 0, 0 );
    s.accent_thickness = (int)SendDlgItemMessageW( hwnd, IDC_ACCENT_THICKNESS_SLIDER, TBM_GETPOS, 0, 0 );

    sel = SendDlgItemMessageW( hwnd, IDC_ACCENT_COLOR_MODE, CB_GETCURSEL, 0, 0 );
    s.accent_color_mode = (sel == CB_ERR) ? 0 : (int)sel;

    s.autohide = IsDlgButtonChecked( hwnd, IDC_AUTOHIDE_CHECK ) == BST_CHECKED;
    s.reveal_width = GetDlgItemInt( hwnd, IDC_REVEAL_WIDTH, NULL, FALSE );
    s.reveal_span = GetDlgItemInt( hwnd, IDC_REVEAL_SPAN, NULL, FALSE );

    sel = SendDlgItemMessageW( hwnd, IDC_REVEAL_ALIGN, CB_GETCURSEL, 0, 0 );
    s.reveal_align = (sel == CB_ERR) ? 0 : (int)sel;

    s.reveal_opacity = (int)SendDlgItemMessageW( hwnd, IDC_REVEAL_OPACITY_SLIDER, TBM_GETPOS, 0, 0 );
    s.autohide_delay = (int)SendDlgItemMessageW( hwnd, IDC_AUTOHIDE_DELAY_SLIDER, TBM_GETPOS, 0, 0 );

    apply_taskbar_settings( &s );
}

static INT_PTR CALLBACK settings_dlgproc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    switch (msg)
    {
    case WM_INITDIALOG:
        init_controls( hwnd );
        return TRUE;

    case WM_DESTROY:
    {
        HICON icon = (HICON)SendDlgItemMessageW( hwnd, IDC_START_ICON_PREVIEW, STM_GETICON, 0, 0 );
        if (icon) DestroyIcon( icon );
        return TRUE;
    }

    case WM_COMMAND:
        switch (LOWORD( wparam ))
        {
        case IDC_AUTOHIDE_CHECK:
            set_autohide_controls_enabled( hwnd, IsDlgButtonChecked( hwnd, IDC_AUTOHIDE_CHECK ) == BST_CHECKED );
            return TRUE;

        case IDC_ACCENT_COLOR_MODE:
            if (HIWORD( wparam ) == CBN_SELCHANGE)
            {
                LRESULT sel = SendDlgItemMessageW( hwnd, IDC_ACCENT_COLOR_MODE, CB_GETCURSEL, 0, 0 );
                set_accent_controls_enabled( hwnd, sel == CB_ERR ? 0 : (int)sel );
            }
            return TRUE;

        case IDC_TASKBAR_COLOR_BTN:
            pick_color( hwnd, &dlg_taskbar_color );
            return TRUE;

        case IDC_ACCENT_COLOR_BTN:
            pick_color( hwnd, &dlg_accent_color );
            return TRUE;

        case IDC_REVEAL_COLOR_BTN:
            pick_color( hwnd, &dlg_reveal_color );
            return TRUE;

        case IDC_START_ICON_BROWSE_BTN:
            if (browse_for_icon( hwnd, dlg_start_icon_path, ARRAY_SIZE(dlg_start_icon_path) ))
                update_icon_preview( hwnd );
            return TRUE;

        case IDC_START_ICON_RESET_BTN:
            dlg_start_icon_path[0] = 0;
            update_icon_preview( hwnd );
            return TRUE;

        case IDC_RESET_BTN:
            reset_controls_to_defaults( hwnd );
            return TRUE;

        case IDC_APPLY:
            apply_from_controls( hwnd );
            return TRUE;

        case IDOK:
            apply_from_controls( hwnd );
            EndDialog( hwnd, IDOK );
            return TRUE;

        case IDCANCEL:
            EndDialog( hwnd, IDCANCEL );
            return TRUE;
        }
        break;
    }
    return FALSE;
}

/* shows the modal taskbar settings dialog; called from systray.c when the
 * user picks "Taskbar settings..." from the taskbar's context menu */
void show_taskbar_settings( HWND owner )
{
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_UPDOWN_CLASS | ICC_BAR_CLASSES };

    InitCommonControlsEx( &icc );
    DialogBoxParamW( NULL, MAKEINTRESOURCEW(IDD_TASKBAR_SETTINGS), owner, settings_dlgproc, 0 );
}
