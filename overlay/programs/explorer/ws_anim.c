/* Slide / fade / zoom / pop animations (with optional bounce) for the taskbar, the Start panel and
 * other programs' windows: open, close, minimise, maximise, restore. */
#include "app.h"
#include <string.h>
#include <math.h>

#define MAX_ANIM 24
typedef struct { HWND h; RECT from, to, restore; DWORD t0, late; int ms, a_from, a_to, end, on, bounce, added; } Anim;
static Anim g_a[MAX_ANIM];
static HWND g_timer_wnd;
static int g_running;
static LRESULT CALLBACK anim_proc(HWND h, UINT m, WPARAM w, LPARAM l);

static void ensure(void) {
    if (g_timer_wnd) return;
    WNDCLASSW wc; memset(&wc, 0, sizeof wc); wc.lpfnWndProc = anim_proc; wc.hInstance = GetModuleHandleW(NULL); wc.lpszClassName = L"WinShellAnim"; RegisterClassW(&wc);
    g_timer_wnd = CreateWindowExW(0, L"WinShellAnim", L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL, wc.hInstance, NULL);
}
int anim_busy(HWND h) { for (int i = 0; i < MAX_ANIM; i++) if (g_a[i].on && g_a[i].h == h) return 1; return 0; }

static int is_ours(HWND h) { wchar_t c[48]; GetClassNameW(h, c, 48); return !wcsncmp(c, L"WinShell", 8); }
static void layered(Anim *a) {
    LONG_PTR ex = GetWindowLongPtrW(a->h, GWL_EXSTYLE);
    if (!(ex & WS_EX_LAYERED)) { SetWindowLongPtrW(a->h, GWL_EXSTYLE, ex | WS_EX_LAYERED); a->added = !is_ours(a->h); }
}
static void unlayer(Anim *a) {
    if (!a->added || !IsWindow(a->h)) return; LONG_PTR ex = GetWindowLongPtrW(a->h, GWL_EXSTYLE); SetWindowLongPtrW(a->h, GWL_EXSTYLE, ex & ~(LONG_PTR)WS_EX_LAYERED); a->added = 0; InvalidateRect(a->h, NULL, TRUE);
}
static void put(Anim *a, RECT r, int alpha) {
    SetWindowPos(a->h, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    if (alpha >= 0) { layered(a); SetLayeredWindowAttributes(a->h, 0, (BYTE)alpha, LWA_ALPHA); }
}
static void finish(Anim *a) {
    a->on = 0; if (!IsWindow(a->h)) return;
    if (a->end == ANIM_END_HIDE) { ShowWindow(a->h, SW_HIDE); put(a, a->restore, a->a_to < 0 ? -1 : a->a_to); }
    else if (a->end == ANIM_END_CLOSE) { PostMessageW(a->h, WM_CLOSE, 0, 0); a->on = 1; a->late = GetTickCount() + 600; if (!a->late) a->late = 1; }   /* snap back if the program refuses to close */
    else if (a->end == ANIM_END_MIN) { ShowWindow(a->h, SW_MINIMIZE); put(a, a->restore, 255); unlayer(a); }
    else if (a->end == ANIM_END_MAX) { ShowWindow(a->h, SW_MAXIMIZE); put(a, a->to, 255); unlayer(a); }
    else { put(a, a->to, a->a_to); if (a->a_to >= 255) unlayer(a); }
}
static double ease(const Anim *a, double t) {
    if (!a->bounce) return 1 - (1 - t) * (1 - t) * (1 - t);
    double c1 = 1.70158, c3 = c1 + 1, u = t - 1; return 1 + c3 * u * u * u + c1 * u * u;          /* ease-out-back: overshoots and settles */
}
static void tick(void) {
    int any = 0; DWORD now = GetTickCount();
    for (int i = 0; i < MAX_ANIM; i++) {
        Anim *a = &g_a[i]; if (!a->on) continue;
        if (!IsWindow(a->h)) { a->on = 0; continue; }
        if (a->late) { if ((int)(now - a->late) >= 0) { a->late = 0; a->on = 0; put(a, a->restore, 255); unlayer(a); } else any = 1; continue; }
        double t = a->ms > 0 ? (double)(now - a->t0) / a->ms : 1; if (t > 1) t = 1;
        if (t >= 1) { finish(a); if (a->on) any = 1; continue; }
        double e = ease(a, t), ee = e > 1 ? 1 : (e < 0 ? 0 : e);
        RECT r; r.left = a->from.left + (int)((a->to.left - a->from.left) * e); r.top = a->from.top + (int)((a->to.top - a->from.top) * e);
        r.right = a->from.right + (int)((a->to.right - a->from.right) * e); r.bottom = a->from.bottom + (int)((a->to.bottom - a->from.bottom) * e);
        if (r.right - r.left < 20) r.right = r.left + 20; if (r.bottom - r.top < 20) r.bottom = r.top + 20;
        int al = a->a_from < 0 || a->a_to < 0 ? -1 : a->a_from + (int)((a->a_to - a->a_from) * ee);
        put(a, r, al); any = 1;
    }
    if (!any && g_running) { KillTimer(g_timer_wnd, 1); g_running = 0; }
}
static LRESULT CALLBACK anim_proc(HWND h, UINT m, WPARAM w, LPARAM l) { if (m == WM_TIMER) { tick(); return 0; } return DefWindowProcW(h, m, w, l); }

void anim_run(HWND h, RECT from, RECT to, int ms, int a_from, int a_to, int end, RECT restore) {
    ensure(); Anim *slot = NULL;
    for (int i = 0; i < MAX_ANIM; i++) if (g_a[i].on && g_a[i].h == h) slot = &g_a[i];
    for (int i = 0; i < MAX_ANIM && !slot; i++) if (!g_a[i].on) slot = &g_a[i];
    if (!slot) return;
    int keep_added = slot->on && slot->h == h ? slot->added : 0; memset(slot, 0, sizeof *slot); slot->added = keep_added;
    slot->h = h; slot->from = from; slot->to = to; slot->restore = restore; slot->t0 = GetTickCount(); slot->ms = ms < 20 ? 20 : ms; slot->a_from = a_from; slot->a_to = a_to; slot->end = end; slot->on = 1; slot->bounce = cfg_bool("anim_bounce");
    put(slot, from, a_from);
    if (!g_running) { SetTimer(g_timer_wnd, 1, 15, NULL); g_running = 1; }
}
void anim_cancel(HWND h) { for (int i = 0; i < MAX_ANIM; i++) if (g_a[i].on && g_a[i].h == h) { g_a[i].on = 0; unlayer(&g_a[i]); } }

RECT anim_offset(RECT r, const char *dir, int dist) {
    int dx = 0, dy = 0;
    if (!strcmp(dir, "left")) dx = -dist; else if (!strcmp(dir, "right")) dx = dist; else if (!strcmp(dir, "up")) dy = -dist; else if (!strcmp(dir, "down")) dy = dist;
    OffsetRect(&r, dx, dy); return r;
}
const char *anim_edge_dir(const char *pos) { if (!strcmp(pos, "top")) return "up"; if (!strcmp(pos, "left")) return "left"; if (!strcmp(pos, "right")) return "right"; return "down"; }

/* ---------------------------------------------------------- program windows */
enum { K_OPEN, K_CLOSE, K_MIN, K_MAX, K_REST };
static int kind_cfg(int kind, int *ms, const char **eff, const char **dir) {
    switch (kind) {
    case K_OPEN: *ms = cfg_int("anim_app_ms"); *eff = cfg_str("anim_app_effect"); *dir = cfg_str("anim_app_dir"); return cfg_bool("anim_app_on");
    case K_CLOSE: *ms = cfg_int("anim_app_close_ms"); *eff = cfg_str("anim_app_close_effect"); *dir = cfg_str("anim_app_close_dir"); return cfg_bool("anim_app_close_on");
    case K_MIN: *ms = cfg_int("anim_min_ms"); *eff = cfg_str("anim_min_effect"); *dir = "down"; return cfg_bool("anim_min_on");
    case K_MAX: *ms = cfg_int("anim_max_ms"); *eff = cfg_str("anim_max_effect"); *dir = "up"; return cfg_bool("anim_max_on");
    default: *ms = cfg_int("anim_rest_ms"); *eff = cfg_str("anim_rest_effect"); *dir = "up"; return cfg_bool("anim_rest_on");
    }
}
static RECT shrink(RECT r, int pct) { int w = r.right - r.left, h = r.bottom - r.top, dx = w * pct / 200, dy = h * pct / 200; InflateRect(&r, -dx, -dy); return r; }

/* "in" animations (open / restore) go from the effect's start state to r; "out" ones (close) from r to the end state. */
static void do_effect(HWND h, int kind, RECT r, int in, RECT other_end, int end, RECT restore) {
    int ms; const char *eff, *dir; kind_cfg(kind, &ms, &eff, &dir); RECT a = r, b = r; int af = -1, at = -1;
    if (other_end.right > other_end.left) { if (in) a = other_end; else b = other_end; }          /* explicit target (taskbar button / work area) */
    else if (!strcmp(eff, "slide")) { int sw, sh; screen_size(&sw, &sh); int dist = (!strcmp(dir, "left") || !strcmp(dir, "right")) ? (sw < 480 ? sw : 480) : (sh < 360 ? sh : 360); dist = dist * 2 / 3; if (in) a = anim_offset(r, dir, dist); else b = anim_offset(r, dir, dist); }
    else if (!strcmp(eff, "zoom") || !strcmp(eff, "pop")) { if (in) a = shrink(r, 22); else b = shrink(r, 22); }
    if (strcmp(eff, "slide") != 0 || other_end.right > other_end.left) { af = in ? 0 : 255; at = in ? 255 : 0; }
    anim_run(h, a, b, ms, af, at, end, restore);
    if (!strcmp(eff, "pop")) for (int i = 0; i < MAX_ANIM; i++) if (g_a[i].on && g_a[i].h == h) g_a[i].bounce = 1;
}
static int usable(HWND h, RECT *r) { return h && IsWindow(h) && !IsIconic(h) && GetWindowRect(h, r) && r->right - r->left > 40; }

void anim_window(HWND h, int closing) {
    RECT r; int ms; const char *e, *d; int on = kind_cfg(closing ? K_CLOSE : K_OPEN, &ms, &e, &d);
    if (!cfg_bool("animations") || !on || !usable(h, &r) || IsZoomed(h)) { if (closing) PostMessageW(h, WM_CLOSE, 0, 0); return; }
    RECT none = { 0, 0, 0, 0 }; do_effect(h, closing ? K_CLOSE : K_OPEN, r, !closing, none, closing ? ANIM_END_CLOSE : ANIM_END_NONE, r);
}
void anim_minimize(HWND h) {
    RECT r, tb; int ms; const char *e, *d;
    if (!cfg_bool("animations") || !kind_cfg(K_MIN, &ms, &e, &d) || !usable(h, &r)) { ShowWindow(h, SW_MINIMIZE); return; }
    if (!bar_entry_rect(h, &tb)) { RECT bb = bar_rect(); tb = bb; }
    do_effect(h, K_MIN, r, 0, tb, ANIM_END_MIN, r);
}
void anim_maximize(HWND h) {
    RECT r, wk = work_rect(); int ms; const char *e, *d;
    if (!cfg_bool("animations") || !kind_cfg(K_MAX, &ms, &e, &d) || !usable(h, &r) || IsZoomed(h)) { ShowWindow(h, SW_MAXIMIZE); return; }
    anim_run(h, r, wk, ms, -1, -1, ANIM_END_MAX, r);
}
void anim_restore(HWND h) {
    int ms; const char *e, *d; int on = cfg_bool("animations") && kind_cfg(K_REST, &ms, &e, &d); RECT tb, r;
    if (IsIconic(h)) {
        if (!on) { ShowWindow(h, SW_RESTORE); return; }
        if (!bar_entry_rect(h, &tb)) tb = bar_rect(); ShowWindow(h, SW_RESTORE); if (GetWindowRect(h, &r)) { SetWindowPos(h, NULL, tb.left, tb.top, tb.right - tb.left, tb.bottom - tb.top, SWP_NOZORDER | SWP_NOACTIVATE); do_effect(h, K_REST, r, 1, tb, ANIM_END_NONE, r); }
    } else if (IsZoomed(h)) {
        if (!on) { ShowWindow(h, SW_RESTORE); return; }
        RECT from; GetWindowRect(h, &from); ShowWindow(h, SW_RESTORE); if (GetWindowRect(h, &r)) { SetWindowPos(h, NULL, from.left, from.top, from.right - from.left, from.bottom - from.top, SWP_NOZORDER | SWP_NOACTIVATE); anim_run(h, from, r, ms, -1, -1, ANIM_END_NONE, r); }
    } else ShowWindow(h, SW_RESTORE);
}
