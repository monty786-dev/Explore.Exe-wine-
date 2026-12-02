/*
 * Taskbar settings dialog
 *
 * Lets the user adjust the taskbar height, turn auto-hide on/off, and
 * configure the width and screen alignment of the "reveal strip" that is
 * used to bring an auto-hidden taskbar back on screen. Settings are
 * persisted under HKCU\Software\Wine\Explorer\Taskbar by systray.c.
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

#include <wine/debug.h>

#include "explorer_private.h"
#include "resource.h"

WINE_DEFAULT_DEBUG_CHANNEL(explorer);

/* keep in sync with the 0/1/2 = left/center/right convention used in systray.c */
static const WCHAR *const align_names[] = { L"Left", L"Center", L"Right" };

static void init_controls( HWND hwnd )
{
    int height = 0, reveal_width = 2, reveal_align = 0;
    BOOL autohide = FALSE;
    HWND combo = GetDlgItem( hwnd, IDC_REVEAL_ALIGN );
    UINT i;

    get_taskbar_settings( &height, &autohide, &reveal_width, &reveal_align );

    SendDlgItemMessageW( hwnd, IDC_TASKBAR_HEIGHT_SPIN, UDM_SETRANGE32, 24, 96 );
    SendDlgItemMessageW( hwnd, IDC_TASKBAR_HEIGHT_SPIN, UDM_SETPOS32, 0, height );

    SendDlgItemMessageW( hwnd, IDC_REVEAL_WIDTH_SPIN, UDM_SETRANGE32, 1, 10 );
    SendDlgItemMessageW( hwnd, IDC_REVEAL_WIDTH_SPIN, UDM_SETPOS32, 0, reveal_width );

    CheckDlgButton( hwnd, IDC_AUTOHIDE_CHECK, autohide ? BST_CHECKED : BST_UNCHECKED );

    for (i = 0; i < ARRAY_SIZE(align_names); i++)
        SendMessageW( combo, CB_ADDSTRING, 0, (LPARAM)align_names[i] );
    SendMessageW( combo, CB_SETCURSEL, reveal_align, 0 );

    EnableWindow( GetDlgItem( hwnd, IDC_REVEAL_WIDTH ), autohide );
    EnableWindow( GetDlgItem( hwnd, IDC_REVEAL_WIDTH_SPIN ), autohide );
    EnableWindow( combo, autohide );
}

static void apply_from_controls( HWND hwnd )
{
    int height = GetDlgItemInt( hwnd, IDC_TASKBAR_HEIGHT, NULL, FALSE );
    int reveal_width = GetDlgItemInt( hwnd, IDC_REVEAL_WIDTH, NULL, FALSE );
    LRESULT sel = SendDlgItemMessageW( hwnd, IDC_REVEAL_ALIGN, CB_GETCURSEL, 0, 0 );
    BOOL autohide = IsDlgButtonChecked( hwnd, IDC_AUTOHIDE_CHECK ) == BST_CHECKED;

    apply_taskbar_settings( height, autohide, reveal_width, sel == CB_ERR ? 0 : (int)sel );
}

static INT_PTR CALLBACK settings_dlgproc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    switch (msg)
    {
    case WM_INITDIALOG:
        init_controls( hwnd );
        return TRUE;

    case WM_COMMAND:
        switch (LOWORD( wparam ))
        {
        case IDC_AUTOHIDE_CHECK:
        {
            BOOL on = IsDlgButtonChecked( hwnd, IDC_AUTOHIDE_CHECK ) == BST_CHECKED;

            EnableWindow( GetDlgItem( hwnd, IDC_REVEAL_WIDTH ), on );
            EnableWindow( GetDlgItem( hwnd, IDC_REVEAL_WIDTH_SPIN ), on );
            EnableWindow( GetDlgItem( hwnd, IDC_REVEAL_ALIGN ), on );
            return TRUE;
        }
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
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_UPDOWN_CLASS };

    InitCommonControlsEx( &icc );
    DialogBoxParamW( NULL, MAKEINTRESOURCEW(IDD_TASKBAR_SETTINGS), owner, settings_dlgproc, 0 );
}
