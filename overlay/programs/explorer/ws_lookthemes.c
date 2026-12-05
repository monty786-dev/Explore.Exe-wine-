/* Save the current look as a named theme file (in ProgramData\WinShell\themes) and apply it again later. */
#include "app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *LOOK_KEYS[] = { "os_theme", "theme", "accent", "bar_color", "skin_theme", "skin_color", "skin_title_align", "skin_icon_pos", "skin_buttons_side",
    "ctrl_preset", "ctrl_enabled", "ctrl_colors", "custom_themes", "skin_custom_themes", "icon_shape", "icon_fill_color", "pill_seed", "ui_pills",
    "start_style", "start_size", "start_theme", "glass", "glass_opacity", "round_corners", "corner_radius", "icon_shape_on", "letter_on", "pills_on",
    "glass_on", "corner_on", "tile_color_mode", "tile_colors", "icon_letter", "font", "font_size" };
#define NK ((int)(sizeof LOOK_KEYS / sizeof LOOK_KEYS[0]))

static void themes_dir(wchar_t *out) { CreateDirectoryW(g_config_dir, NULL); _snwprintf(out, MAX_PATH, L"%ls\\themes", g_config_dir); CreateDirectoryW(out, NULL); }
static void make_safe(wchar_t *s) { for (wchar_t *p = s; *p; p++) if (wcschr(L"\\/:*?\"<>|", *p)) *p = L'_'; }

void look_save(HWND owner) {
    wchar_t name[80] = L"My theme";
    if (!ui_input(owner, L"Name of this theme", name, 80)) return;
    make_safe(name); if (!name[0]) return;
    JNode *o = json_new(J_OBJ);
    for (int i = 0; i < NK; i++) { JNode *v = json_get(g_cfg, LOOK_KEYS[i]); if (v) json_put(o, LOOK_KEYS[i], json_clone(v)); }
    char *txt = json_dump(o); json_free(o);
    wchar_t d[MAX_PATH], path[MAX_PATH]; themes_dir(d); _snwprintf(path, MAX_PATH, L"%ls\\%ls.wstheme", d, name);
    FILE *f = _wfopen(path, L"wb"); int ok = f && txt; if (ok) fwrite(txt, 1, strlen(txt), f); if (f) fclose(f); free(txt);
    MessageBoxW(owner, ok ? L"Theme saved. Use 'Apply a saved theme file' to recover it." : L"Could not write the theme file.", L"Themes", MB_OKCANCEL | MB_TOPMOST);
}

void look_apply(HWND owner) {
    wchar_t d[MAX_PATH], pat[MAX_PATH]; themes_dir(d); _snwprintf(pat, MAX_PATH, L"%ls\\*.wstheme", d);
    static wchar_t names[40][80]; static const wchar_t *lab[40]; static int ids[40], fl[40]; int n = 0;
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do { if (n >= 40) break; lstrcpynW(names[n], fd.cFileName, 80); size_t l = wcslen(names[n]); if (l > 8) names[n][l - 8] = 0;
             lab[n] = names[n]; ids[n] = n + 1; fl[n] = 0; n++; } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!n) { MessageBoxW(owner, L"No saved themes yet. Use 'Save current look as a theme file' first.", L"Themes", MB_OKCANCEL | MB_TOPMOST); return; }
    POINT pt; GetCursorPos(&pt); int cmd = app_popup(owner, lab, ids, fl, n, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y);
    if (cmd < 1 || cmd > n) return;
    wchar_t path[MAX_PATH]; _snwprintf(path, MAX_PATH, L"%ls\\%ls.wstheme", d, names[cmd - 1]);
    FILE *f = _wfopen(path, L"rb"); if (!f) return;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 4 * 1024 * 1024) { fclose(f); return; }
    char *buf = (char *)malloc((size_t)sz + 1); if (!buf) { fclose(f); return; }
    size_t got = fread(buf, 1, (size_t)sz, f); buf[got] = 0; fclose(f);
    JNode *o = json_parse(buf); free(buf);
    if (!o || o->t != J_OBJ) { json_free(o); return; }
    for (JNode *c = o->child; c; c = c->next) if (c->key) json_put(g_cfg, c->key, json_clone(c));
    json_free(o);
}
