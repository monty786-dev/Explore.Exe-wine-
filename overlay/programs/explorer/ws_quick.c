/* Notification / quick panel: one-tap actions. Grid size comes from Settings (columns 3-8, rows 3-6). */
#include "app.h"
#include <stdio.h>
#include <string.h>

#define CLASS_NAME L"WinShellQuick"
typedef struct { const wchar_t *label; int glyph, act; } Tile;
enum { Q_SET = 1, Q_EDIT, Q_GAME, Q_DESK, Q_SHOW, Q_WIN, Q_TASK, Q_RUN, Q_GLASS, Q_PILLS, Q_HIDE, Q_BACKUP };
static const Tile TILES[] = { { L"Settings", G_GEAR, Q_SET }, { L"Layout editor", G_PANEL, Q_EDIT }, { L"Desktop mode", G_DESK, Q_DESK },
    { L"Show desktop", G_MIN, Q_SHOW }, { L"Windows", G_PREVIEW, Q_WIN }, { L"Task manager", G_SYSTEM, Q_TASK }, { L"Run", G_RUN, Q_RUN },
    { L"Glass", G_SHADE, Q_GLASS }, { L"Pill style", G_PROGRAMS, Q_PILLS }, { L"Auto-hide", G_COLLAPSE, Q_HIDE }, { L"Backup", G_FOLDER, Q_BACKUP } };
#define NT ((int)(sizeof TILES / sizeof TILES[0]))
static HWND g_w; static int g_vis, g_hot = -1;

static RECT RC(int l, int t, int r, int b) { RECT x = { l, t, r, b }; return x; }
static int qcols(void) { int c = cfg_int("quick_cols"); return c < 3 ? 3 : (c > 8 ? 8 : c); }
static int qrows(void) { int r = cfg_int("quick_rows"); return r < 3 ? 3 : (r > 6 ? 6 : r); }
static int qcount(void) { int n = qcols() * qrows(); return n < NT ? n : NT; }
static RECT cell(int i) { int w = px(98), h = px(84), gp = px(8), c = qcols(); int x = gp + (i % c) * (w + gp), y = px(44) + (i / c) * (h + gp); return RC(x, y, x + w, y + h); }
static int size_w(void) { return px(8) + qcols() * (px(98) + px(8)); }
static int size_h(void) { return px(44) + qrows() * (px(84) + px(8)) + px(4); }
static int is_on(int a) { switch (a) { case Q_DESK: return cfg_bool("full_desktop"); case Q_GLASS: return cfg_bool("glass"); case Q_PILLS: return cfg_bool("ui_pills"); case Q_HIDE: return cfg_bool("bar_autohide"); default: return 0; } }

void quick_close(void) { if (!g_vis) return; g_vis = 0; ShowWindow(g_w, SW_HIDE); }
static void act(int a) {
    quick_close();
    switch (a) {
    case Q_SET: settings_open(-1); break; case Q_EDIT: editor_open(0); break; case Q_DESK: app_toggle_desktop(); break;
    case Q_SHOW: bar_show_desktop(); break; case Q_WIN: preview_toggle(); break; case Q_TASK: app_run(L"taskmgr.exe", NULL, SW_SHOWNORMAL); break; case Q_RUN: app_run(L"cmd.exe", NULL, SW_SHOWNORMAL); break;
    case Q_GLASS: cfg_set_bool("glass", !cfg_bool("glass")); app_save(); app_apply_all(); break; case Q_PILLS: cfg_set_bool("ui_pills", !cfg_bool("ui_pills")); app_save(); app_apply_all(); break;
    case Q_HIDE: cfg_set_bool("bar_autohide", !cfg_bool("bar_autohide")); app_save(); app_apply_all(); break; case Q_BACKUP: app_backup_save(NULL); break;
    }
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT rc; GetClientRect(h, &rc); ui_target("taskbar"); Theme th = app_theme(1); g_fill(dc, rc, th.bg); SetBkMode(dc, TRANSPARENT); HGDIOBJ of = SelectObject(dc, g_font_big);
        g_text(dc, L"Quick panel", RC(px(14), 0, rc.right, px(42)), DT_VCENTER | DT_SINGLELINE, th.text); SelectObject(dc, g_font);
        for (int i = 0; i < qcount(); i++) {
            RECT c = cell(i); int on = is_on(TILES[i].act); g_fill(dc, c, on ? th.accent : c_mix(th.bg, th.text, i == g_hot ? 0.18 : 0.09)); if (i == g_hot) g_frame(dc, c, th.accent, 1);
            COLORREF fg = on ? RGB(255, 255, 255) : th.text; int s = px(30); glyph_draw(TILES[i].glyph, dc, RC((c.left + c.right) / 2 - s / 2, c.top + px(10), (c.left + c.right) / 2 + s / 2, c.top + px(10) + s), fg);
            g_text(dc, TILES[i].label, RC(c.left + 2, c.top + px(46), c.right - 2, c.bottom - 2), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX, fg); }
        g_frame(dc, rc, th.active, 1); SelectObject(dc, of); EndPaint(h, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE && g_vis && g_menu_depth == 0) quick_close(); return 0;
    case WM_KEYDOWN: if (w == VK_ESCAPE) quick_close(); return 0;
    case WM_MOUSEMOVE: { int x = (short)LOWORD(l), y = (short)HIWORD(l), hot = -1; for (int i = 0; i < qcount(); i++) { RECT c = cell(i); if (in_rect(&c, x, y)) hot = i; } if (hot != g_hot) { g_hot = hot; InvalidateRect(h, NULL, FALSE); } return 0; }
    case WM_LBUTTONUP: { int x = (short)LOWORD(l), y = (short)HIWORD(l); for (int i = 0; i < qcount(); i++) { RECT c = cell(i); if (in_rect(&c, x, y)) { act(TILES[i].act); return 0; } } return 0; }
    }
    return DefWindowProcW(h, m, w, l);
}
void quick_toggle(void) {
    if (g_vis) { quick_close(); return; }
    if (!g_w) { WNDCLASSW wc; memset(&wc, 0, sizeof wc); wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(NULL); wc.hCursor = LoadCursorW(NULL, IDC_ARROW); wc.lpszClassName = CLASS_NAME; RegisterClassW(&wc);
        g_w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLASS_NAME, L"WinShell Quick Panel", WS_POPUP, 0, 0, 100, 100, NULL, NULL, wc.hInstance, NULL); if (!g_w) return; }
    int W = size_w(), H = size_h(), sw, sh; screen_size(&sw, &sh); RECT b = bar_rect(); POINT pt; GetCursorPos(&pt); int x, y; const char *pos = cfg_str("position");
    if (bar_vertical()) { x = !strcmp(pos, "left") ? b.right + px(8) : b.left - W - px(8); y = pt.y - H / 2; } else { x = pt.x - W / 2; y = !strcmp(pos, "top") ? b.bottom + px(8) : b.top - H - px(8); }
    if (x + W > sw - 4) x = sw - W - 4; if (x < 4) x = 4; if (y + H > sh - 4) y = sh - H - 4; if (y < 4) y = 4;
    apply_glass(g_w, glass_on("taskbar"), cfg_int("glass_opacity")); SetWindowPos(g_w, HWND_TOPMOST, x, y, W, H, 0); g_vis = 1; ShowWindow(g_w, SW_SHOW); SetForegroundWindow(g_w); InvalidateRect(g_w, NULL, FALSE);
}
void quick_destroy(void) { if (g_w) { DestroyWindow(g_w); g_w = NULL; } }
