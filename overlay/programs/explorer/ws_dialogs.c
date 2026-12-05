/* Small themed modal dialogs: text input and a colour palette with presets. */
#include "app.h"
#include <commdlg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static RECT RC(int l, int t, int r, int b) { RECT x = { l, t, r, b }; return x; }
static int g_done, g_result;

/* ------------------------------------------------------------ text input */
static HWND g_in, g_edit; static const wchar_t *g_in_title; static wchar_t *g_in_buf; static int g_in_n;
static RECT in_ok(void) { RECT rc; GetClientRect(g_in, &rc); return RC(rc.right - px(190), rc.bottom - px(46), rc.right - px(100), rc.bottom - px(14)); }
static RECT in_cancel(void) { RECT rc; GetClientRect(g_in, &rc); return RC(rc.right - px(92), rc.bottom - px(46), rc.right - px(14), rc.bottom - px(14)); }
static void finish_in(int ok) { if (ok) GetWindowTextW(g_edit, g_in_buf, g_in_n); g_result = ok; g_done = 1; }
static LRESULT CALLBACK in_edit_proc(HWND h, UINT m, WPARAM w, LPARAM l);
static WNDPROC g_in_old;
static LRESULT CALLBACK in_edit_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN && w == VK_RETURN) { finish_in(1); return 0; } if (m == WM_KEYDOWN && w == VK_ESCAPE) { finish_in(0); return 0; } if (m == WM_CHAR && (w == 13 || w == 27)) return 0;
    return CallWindowProcW(g_in_old, h, m, w, l);
}
static LRESULT CALLBACK in_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT rc; GetClientRect(h, &rc); Spec sp; app_spec(&sp); COLORREF acc = app_accent(), border = c_mix(sp.bg, sp.text, 0.32);
        g_fill(dc, rc, sp.bg); SetBkMode(dc, TRANSPARENT); HGDIOBJ o = SelectObject(dc, g_font); g_text(dc, g_in_title, RC(px(16), px(10), rc.right - px(16), px(40)), DT_VCENTER | DT_SINGLELINE, sp.text);
        RECT ok = in_ok(), cn = in_cancel(); g_fill(dc, ok, acc); g_text(dc, L"OK", ok, DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(255, 255, 255)); g_fill(dc, cn, c_mix(sp.bg, sp.text, 0.12)); g_frame(dc, cn, border, 1);
        g_text(dc, L"Cancel", cn, DT_CENTER | DT_VCENTER | DT_SINGLELINE, sp.text); g_frame(dc, rc, border, 1); SelectObject(dc, o); EndPaint(h, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_CTLCOLOREDIT: { Spec sp; app_spec(&sp); COLORREF f = c_mix(sp.bg, sp.text, 0.10); SetTextColor((HDC)w, sp.text); SetBkColor((HDC)w, f); static HBRUSH br; static COLORREF last = (COLORREF)-1; if (last != f) { if (br) DeleteObject(br); br = CreateSolidBrush(f); last = f; } return (LRESULT)br; }
    case WM_LBUTTONUP: { RECT ok = in_ok(), cn = in_cancel(); int x = (short)LOWORD(l), y = (short)HIWORD(l); if (in_rect(&ok, x, y)) finish_in(1); else if (in_rect(&cn, x, y)) finish_in(0); return 0; }
    case WM_CLOSE: finish_in(0); return 0;
    case WM_ACTIVATE: return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static void pump(void) {
    MSG msg; while (!g_done && GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
}
int ui_input(HWND owner, const wchar_t *title, wchar_t *buf, int n) {
    static int reg; if (!reg) { WNDCLASSW wc; memset(&wc, 0, sizeof wc); wc.lpfnWndProc = in_proc; wc.hInstance = GetModuleHandleW(NULL); wc.hCursor = LoadCursorW(NULL, IDC_ARROW); wc.lpszClassName = L"WinShellInput"; RegisterClassW(&wc); reg = 1; }
    int sw, sh; screen_size(&sw, &sh); int w = px(460), h = px(150); (void)owner;
    g_in_title = title; g_in_buf = buf; g_in_n = n; g_done = 0; g_result = 0; g_menu_depth++;
    g_in = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"WinShellInput", title, WS_POPUP, (sw - w) / 2, (sh - h) / 2 - px(40), w, h, NULL, NULL, GetModuleHandleW(NULL), NULL);
    g_edit = CreateWindowExW(0, L"EDIT", buf, WS_CHILD | ES_AUTOHSCROLL, px(16), px(48), w - px(32), px(30), g_in, NULL, GetModuleHandleW(NULL), NULL);
    SendMessageW(g_edit, WM_SETFONT, (WPARAM)g_font, TRUE); g_in_old = (WNDPROC)SetWindowLongPtrW(g_edit, GWLP_WNDPROC, (LONG_PTR)in_edit_proc);
    ShowWindow(g_in, SW_SHOW); ShowWindow(g_edit, SW_SHOW); SetForegroundWindow(g_in); SetFocus(g_edit); SendMessageW(g_edit, 0xB1, 0, -1);
    pump(); DestroyWindow(g_in); g_in = NULL; g_menu_depth--; return g_result;
}

/* ------------------------------------------------------------ colour palette */
static const DWORD PRESETS[48] = {
    0xFFB900, 0xFF8C00, 0xF7630C, 0xCA5010, 0xDA3B01, 0xEF6950, 0xD13438, 0xFF4343, 0xE74856, 0xE81123, 0xEA005E, 0xC30052, 0xE3008C, 0xBF0077, 0xC239B3, 0x9A0089,
    0x0078D7, 0x0063B1, 0x8E8CD8, 0x6B69D6, 0x8764B8, 0x744DA9, 0xB146C2, 0x881798, 0x0099BC, 0x2D7D9A, 0x00B7C3, 0x038387, 0x00B294, 0x018574, 0x00CC6A, 0x10893E,
    0x7A7574, 0x5D5A58, 0x68768A, 0x515C6B, 0x567C73, 0x486860, 0x498205, 0x107C10, 0xFFFFFF, 0xF2F2F2, 0xD9D9D9, 0xA6A6A6, 0x737373, 0x404040, 0x262626, 0x000000 };
static HWND g_pal; static COLORREF g_pal_out; static int g_pal_clear, g_pal_hot = -1;
static COLORREF pcol(int i) { DWORD v = PRESETS[i]; return RGB((v >> 16) & 255, (v >> 8) & 255, v & 255); }
static RECT cell(int i) { int s = px(34), gp = px(6); return RC(px(14) + (i % 8) * (s + gp), px(14) + (i / 8) * (s + gp), px(14) + (i % 8) * (s + gp) + s, px(14) + (i / 8) * (s + gp) + s); }
static RECT pbtn(int k) { int y = px(14) + 6 * (px(34) + px(6)) + px(4); int w = px(112); return RC(px(14) + k * (w + px(6)), y, px(14) + k * (w + px(6)) + w, y + px(32)); }
static LRESULT CALLBACK pal_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT rc; GetClientRect(h, &rc); Spec sp; app_spec(&sp); COLORREF border = c_mix(sp.bg, sp.text, 0.32); g_fill(dc, rc, sp.bg); SetBkMode(dc, TRANSPARENT); HGDIOBJ o = SelectObject(dc, g_font);
        for (int i = 0; i < 48; i++) { RECT c = cell(i); g_fill(dc, c, pcol(i)); g_frame(dc, c, g_pal_hot == i ? app_accent() : border, g_pal_hot == i ? 3 : 1); }
        static const wchar_t *lab[3] = { L"More colours...", L"Default", L"Cancel" }; for (int k = 0; k < 3; k++) { RECT b = pbtn(k); g_fill(dc, b, c_mix(sp.bg, sp.text, 0.12)); g_frame(dc, b, border, 1); g_text(dc, lab[k], b, DT_CENTER | DT_VCENTER | DT_SINGLELINE, sp.text); }
        g_frame(dc, rc, border, 1); SelectObject(dc, o); EndPaint(h, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEMOVE: { int x = (short)LOWORD(l), y = (short)HIWORD(l), hot = -1; for (int i = 0; i < 48; i++) { RECT c = cell(i); if (in_rect(&c, x, y)) hot = i; } if (hot != g_pal_hot) { g_pal_hot = hot; InvalidateRect(h, NULL, FALSE); } return 0; }
    case WM_LBUTTONUP: { int x = (short)LOWORD(l), y = (short)HIWORD(l);
        for (int i = 0; i < 48; i++) { RECT c = cell(i); if (in_rect(&c, x, y)) { g_pal_out = pcol(i); g_result = 1; g_done = 1; return 0; } }
        for (int k = 0; k < 3; k++) { RECT b = pbtn(k); if (in_rect(&b, x, y)) { if (k == 0) { g_result = 3; } else if (k == 1) { g_result = 2; } else g_result = 0; g_done = 1; return 0; } } return 0; }
    case WM_KEYDOWN: if (w == VK_ESCAPE) { g_result = 0; g_done = 1; } return 0;
    case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE && !g_done) { g_result = 0; g_done = 1; } return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
/* returns 1 = colour chosen, 2 = default / clear, 0 = cancelled */
int pick_color_ex(HWND owner, COLORREF cur, COLORREF *out) {
    static int reg; if (!reg) { WNDCLASSW wc; memset(&wc, 0, sizeof wc); wc.lpfnWndProc = pal_proc; wc.hInstance = GetModuleHandleW(NULL); wc.hCursor = LoadCursorW(NULL, IDC_ARROW); wc.lpszClassName = L"WinShellPalette"; RegisterClassW(&wc); reg = 1; }
    int w = px(14) * 2 + 8 * px(34) + 7 * px(6), h = px(14) * 2 + 6 * (px(34) + px(6)) + px(40); POINT pt; GetCursorPos(&pt); int sw, sh; screen_size(&sw, &sh); int x = pt.x - w / 2, y = pt.y + px(10);
    if (x + w > sw - 4) x = sw - w - 4; if (x < 4) x = 4; if (y + h > sh - 4) y = pt.y - h - px(10); if (y < 4) y = 4; g_done = 0; g_result = 0; g_pal_hot = -1; g_menu_depth++;
    g_pal = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"WinShellPalette", L"", WS_POPUP, x, y, w, h, NULL, NULL, GetModuleHandleW(NULL), NULL); ShowWindow(g_pal, SW_SHOW); SetForegroundWindow(g_pal); pump(); DestroyWindow(g_pal); g_pal = NULL; g_menu_depth--;
    if (g_result == 1) { *out = g_pal_out; return 1; } if (g_result == 2) return 2;
    if (g_result == 3) { static COLORREF cust[16]; static int init; if (!init) { for (int i = 0; i < 16; i++) cust[i] = pcol(i * 3); init = 1; }
        CHOOSECOLORW cc; memset(&cc, 0, sizeof cc); cc.lStructSize = sizeof cc; cc.hwndOwner = owner; cc.rgbResult = cur; cc.lpCustColors = cust; cc.Flags = CC_RGBINIT | CC_FULLOPEN; g_menu_depth++; BOOL ok = ChooseColorW(&cc); g_menu_depth--; if (ok) { *out = cc.rgbResult; return 1; } }
    return 0;
}

int pick_image_file(HWND owner, char *out, int n) {
    static const wchar_t IMG[] = L"Images\0*.png;*.ico;*.jpg;*.jpeg;*.bmp;*.gif\0All files\0*.*\0"; wchar_t f[MAX_PATH] = L""; OPENFILENAMEW o; memset(&o, 0, sizeof o);
    o.lStructSize = sizeof o; o.hwndOwner = owner; o.lpstrFile = f; o.nMaxFile = MAX_PATH; o.lpstrFilter = IMG; o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    g_menu_depth++; BOOL ok = GetOpenFileNameW(&o); g_menu_depth--; if (!ok) return 0; char *u = utf8_from_w(f); lstrcpynA(out, u, n); free(u); return 1;
}
