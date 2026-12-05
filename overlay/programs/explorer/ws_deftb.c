/* "Set as default taskbar": Winlator starts C:\windows\wfm.exe. The original is renamed to
 * wfm_original.exe, a shortcut to it is created (Start menu + app list), and WinShell is copied to wfm.exe. */
#include "app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put32(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }
/* Minimal .lnk (header + LinkInfo with a local base path). Wine and Windows both read it. */
static int write_lnk(const wchar_t *lnk, const wchar_t *target) {
    char t[MAX_PATH * 2]; WideCharToMultiByte(CP_ACP, 0, target, -1, t, (int)sizeof t, NULL, NULL); size_t tl = strlen(t);
    size_t li = 0x2D + tl + 1 + 1; unsigned char *b = (unsigned char *)calloc(76 + li + 4, 1); if (!b) return 0;
    put32(b, 0x4C); static const unsigned char clsid[16] = { 0x01, 0x14, 0x02, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46 }; memcpy(b + 4, clsid, 16);
    put32(b + 0x14, 0x80002); put32(b + 0x18, 0x20); put32(b + 0x3C, 1);
    unsigned char *l = b + 76; put32(l, (unsigned)li); put32(l + 4, 0x1C); put32(l + 8, 1); put32(l + 12, 0x1C); put32(l + 16, 0x2D); put32(l + 20, 0); put32(l + 24, (unsigned)(0x2D + tl + 1));
    put32(l + 0x1C, 0x11); put32(l + 0x20, 3); put32(l + 0x28, 0x10); memcpy(l + 0x2D, t, tl + 1);
    FILE *f = _wfopen(lnk, L"wb"); if (!f) { free(b); return 0; } fwrite(b, 1, 76 + li + 4, f); fclose(f); free(b); return 1;
}
static void windir(wchar_t *out) { DWORD n = GetEnvironmentVariableW(L"SystemRoot", out, MAX_PATH); if (!n || n >= MAX_PATH) lstrcpyW(out, L"C:\\windows"); }

void deftb_set(HWND owner) {
    if (g_embedded) { MessageBoxW(owner, L"Not available inside explorer.exe: the default-taskbar copy would replace explorer.exe itself.", L"Default taskbar", MB_ICONQUESTION | MB_TOPMOST); return; }
    wchar_t self[MAX_PATH], wd[MAX_PATH], dst[MAX_PATH], orig[MAX_PATH]; GetModuleFileNameW(NULL, self, MAX_PATH); windir(wd);
    _snwprintf(dst, MAX_PATH, L"%ls\\wfm.exe", wd); _snwprintf(orig, MAX_PATH, L"%ls\\wfm_original.exe", wd);
    if (!_wcsicmp(self, dst)) { MessageBoxW(owner, L"WinShell is already running as the default taskbar (C:\\windows\\wfm.exe).", L"Default taskbar", MB_OKCANCEL | MB_TOPMOST); return; }
    if (!app_confirm(owner, L"Set as default taskbar", L"The original C:\\windows\\wfm.exe will be renamed to wfm_original.exe, a shortcut to it will be created, and WinShell will be copied to C:\\windows\\wfm.exe. Continue?")) return;
    if (path_exists(dst)) {
        if (path_exists(orig)) for (int i = 2; i < 50; i++) { _snwprintf(orig, MAX_PATH, L"%ls\\wfm_original_%d.exe", wd, i); if (!path_exists(orig)) break; }
        if (!MoveFileW(dst, orig)) { MessageBoxW(owner, L"Could not rename the original wfm.exe (is it running?).", L"Default taskbar", MB_ICONERROR); return; }
        wchar_t base[MAX_PATH], lnk[MAX_PATH]; DWORD n = GetEnvironmentVariableW(L"PROGRAMDATA", base, MAX_PATH); if (!n || n >= MAX_PATH) lstrcpyW(base, L"C:\\ProgramData");
        _snwprintf(lnk, MAX_PATH, L"%ls\\Microsoft\\Windows\\Start Menu\\Programs", base); { wchar_t t[MAX_PATH]; lstrcpynW(t, lnk, MAX_PATH); for (wchar_t *p = t + 3; *p; p++) if (*p == L'\\') { *p = 0; CreateDirectoryW(t, NULL); *p = L'\\'; } CreateDirectoryW(t, NULL); }
        _snwprintf(lnk, MAX_PATH, L"%ls\\Microsoft\\Windows\\Start Menu\\Programs\\Winlator File Manager (original).lnk", base);
        if (write_lnk(lnk, orig)) { char *u = utf8_from_w(lnk); JNode *a = cfg_node("start_apps"); if (a && !cfg_list_has("start_apps", u)) json_push(a, json_str(u)); free(u); app_save(); }
    }
    if (!CopyFileW(self, dst, FALSE)) {
        /* roll back: never leave the system without a wfm.exe */
        if (path_exists(orig) && !path_exists(dst)) MoveFileW(orig, dst);
        MessageBoxW(owner, L"Could not copy WinShell to C:\\windows\\wfm.exe. The original was put back.", L"Default taskbar", MB_ICONERROR);
        return;
    }
    MessageBoxW(owner, L"Done. WinShell will start as the taskbar next time. The original is available in the Start list as \"Winlator File Manager (original)\".", L"Default taskbar", MB_OKCANCEL | MB_TOPMOST);
}
void deftb_restore(HWND owner) {
    if (g_embedded) { MessageBoxW(owner, L"Not available inside explorer.exe: the default-taskbar copy would replace explorer.exe itself.", L"Default taskbar", MB_ICONQUESTION | MB_TOPMOST); return; }
    wchar_t wd[MAX_PATH], dst[MAX_PATH], orig[MAX_PATH]; windir(wd); _snwprintf(dst, MAX_PATH, L"%ls\\wfm.exe", wd); _snwprintf(orig, MAX_PATH, L"%ls\\wfm_original.exe", wd);
    if (!path_exists(orig)) { MessageBoxW(owner, L"No wfm_original.exe was found.", L"Default taskbar", MB_ICONERROR); return; }
    if (!app_confirm(owner, L"Restore original taskbar", L"Replace C:\\windows\\wfm.exe with the original wfm_original.exe?")) return;
    wchar_t aside[MAX_PATH]; _snwprintf(aside, MAX_PATH, L"%ls\\wfm_winshell_old.exe", wd);
    SetFileAttributesW(aside, 0x80); DeleteFileW(aside);
    int had_dst = path_exists(dst);
    if (had_dst && !MoveFileW(dst, aside)) { MessageBoxW(owner, L"Could not replace C:\\windows\\wfm.exe (is it running?).", L"Default taskbar", MB_ICONERROR); return; }
    if (MoveFileW(orig, dst)) { if (had_dst) DeleteFileW(aside); MessageBoxW(owner, L"The original taskbar is restored.", L"Default taskbar", MB_OKCANCEL | MB_TOPMOST); }
    else { if (had_dst) MoveFileW(aside, dst); MessageBoxW(owner, L"Could not restore the original file.", L"Default taskbar", MB_ICONERROR); }
}
