/* winshell_glue.c - runs WinShell as the desktop shell inside explorer.exe /desktop.
 *
 * Called from manage_desktop() (desktop.c). Returns TRUE when WinShell owns the
 * desktop; FALSE means "use the stock Wine desktop" (the original code path).
 *
 * Crash guard (registry HKCU\Software\Wine\Explorer\WinShell):
 *   Starting = 1  set when WinShell starts; cleared 6 s after the bar is up.
 *   Starting still 1 at the next launch -> the previous run died early:
 *   Disabled = 1 is written and WinShell stays off (stock desktop) until
 *   Disabled is deleted. Explorer never loops on a bad WinShell build.
 */
#include <windows.h>
#include <shellapi.h>
#include "app.h"

int g_embedded = 0;   /* 1 while WinShell runs inside explorer.exe */

#define WS_REG_KEY    L"Software\\Wine\\Explorer\\WinShell"
#define WS_BOOT_OK_MS 6000

static int reg_get_dword(const wchar_t *name, DWORD *v)
{
    HKEY k; DWORD type = 0, size = sizeof(*v); int ok = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, WS_REG_KEY, 0, KEY_READ, &k)) return 0;
    if (RegQueryValueExW(k, name, NULL, &type, (LPBYTE)v, &size) == ERROR_SUCCESS && type == REG_DWORD) ok = 1;
    RegCloseKey(k);
    return ok;
}

static void reg_set_dword(const wchar_t *name, DWORD v)
{
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, WS_REG_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL)) return;
    RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
    RegCloseKey(k);
}

static void CALLBACK boot_ok_cb(HWND hwnd, UINT msg, UINT_PTR id, DWORD now)
{
    (void)hwnd; (void)msg; (void)now;
    KillTimer(NULL, id);
    reg_set_dword(L"Starting", 0);      /* survived the first 6 seconds */
}

int winshell_start(void)
{
    DWORD flag = 0;
    typedef BOOL (WINAPI *SetDpiAware_t)(void);
    SetDpiAware_t dpi;
    JNode *as;
    JNode *c;

    if (reg_get_dword(L"Disabled", &flag) && flag) return 0;       /* sticky fallback */
    if (reg_get_dword(L"Starting", &flag) && flag) {               /* last run died early */
        reg_set_dword(L"Disabled", 1);
        reg_set_dword(L"Starting", 0);
        return 0;
    }

    reg_set_dword(L"Starting", 1);
    g_embedded = 1;                     /* must be set before any WinShell window is created */

    dpi = (SetDpiAware_t)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDPIAware");
    if (dpi) dpi();

    cfg_load();
    app_save();
    apply_fonts();
    if (!bar_create()) {                /* could not build the bar: stock desktop instead */
        g_embedded = 0;
        reg_set_dword(L"Starting", 0);
        return 0;
    }
    app_apply_all();

    as = cfg_node("autostart_apps");
    for (c = as ? as->child : NULL; c; c = c->next) {
        wchar_t w[MAX_PATH];
        if (c->s && c->s[0]) { w_from_utf8_buf(c->s, w, MAX_PATH); app_run(w, NULL, SW_SHOWNORMAL); }
    }

    SetTimer(NULL, 0, WS_BOOT_OK_MS, boot_ok_cb);
    return 1;
}
