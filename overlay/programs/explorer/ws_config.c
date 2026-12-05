#include "app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

JNode *g_cfg = NULL;
wchar_t g_config_dir[MAX_PATH];
wchar_t g_config_path[MAX_PATH];

/* kinds: s=string i=int f=float b=bool a=string list ('|' separated) o={} n=null */
typedef struct { const char *key; char kind; const char *s; double n; } Def;

#define S(k, v) { k, 's', v, 0 }
#define I(k, v) { k, 'i', NULL, v }
#define F(k, v) { k, 'f', NULL, v }
#define B(k, v) { k, 'b', NULL, v }
#define A(k, v) { k, 'a', v, 0 }
#define O(k)    { k, 'o', NULL, 0 }
#define N(k)    { k, 'n', NULL, 0 }

static const Def DEFAULTS[] = {
    /* ---- look ---- */
    S("os_theme","windows10"), S("theme","dark"), S("accent",""), S("bar_color",""),
    B("glass",1), I("glass_opacity",88), I("glass_gloss",45), I("glass_blur_amount",14),
    B("glass_blur",1), B("glass_blur_bar",1), B("glass_blur_start",1), B("glass_blur_title",1),
    S("glass_preset","custom"), B("round_corners",0), I("corner_radius",12),
    S("font","Segoe UI"), I("font_size",14), F("scale",1.0),
    S("icon_shape","none"), S("icon_fill_color",""), B("icon_letter",1), B("ui_pills",0), I("pill_seed",1), B("icon_border",0), I("icon_border_width",1), S("icon_border_color",""),
    /* ---- taskbar ---- */
    S("position","bottom"), S("alignment","left"), I("height",40), I("icon_size",24),
    I("button_width",170), B("show_titles",0), B("icon_accent",1),
    B("bar_mirror",0), B("bar_float",0), I("bar_margin",0), I("bar_gap",8), S("bar_style","flat"),
    B("reserve_work_area",1), B("bar_autohide",0), I("reveal_seconds",5),
    B("show_separator",1), B("show_preview_button",1), B("tray_icons",1), B("hide_wine_taskbar",0),
    S("clock_format","%I:%M %p\n%d-%m-%Y"), S("clock_timezone","india"), I("clock_utc_offset",330), I("clock_offset",0),
    B("search_box",0), I("search_w",220), S("search_text","Type here to search"),
    S("start_style","ninebox"), I("start_btn_w",0), I("start_btn_h",0), I("start_icon_scale",100),
    I("desk_w",10), I("clock_w",100), I("tray_cell",24), I("preview_w",220),
    O("elements"), A("tray_apps",""), A("fake_apps",""), A("pane_links",""), A("list_custom",""), O("icon_overrides"), O("list_colors"), O("texts"), O("bar_buttons"),
    A("icon_shape_on","taskbar|startlist|tiles|desktop|tray"), A("pills_on","taskbar|settings|start|titlebar|powerbar"), A("letter_on","taskbar|startlist|tiles|desktop|tray"),
    A("glass_on","taskbar|start|settings|preview"), A("corner_on","taskbar|start|settings|titlebar"),
    I("window_alpha",100), I("quick_cols",4), I("quick_rows",3), I("skin_alpha",100), I("start_alpha",100), I("list_bg_alpha",0), I("tiles_bg_alpha",0), I("rail_bg_alpha",100),
    S("avatar_shape","circle"), I("avatar_border",0), S("avatar_border_color",""), S("user_font",""), I("user_font_size",0), B("user_bold",0),
    I("bar_length",100), S("bar_bg_image",""), S("bar_bg_mode","fill"), I("bar_bg_alpha",100), I("bar_bg_dy",0), I("search_h_bar",0), S("widget_text_color",""),
    I("run_line_th",3), S("run_line_mode","app"), S("run_line_color",""), I("run_line_seed",1), B("tb_ungroup",0),
    I("start_gap_up",8), I("start_gap_down",8), I("start_gap_left",8), I("start_gap_right",8), I("start_slide_dist",70),
    B("anim_bounce",0), S("anim_app_effect","fade"), S("anim_app_close_effect","fade"), B("anim_min_on",0), S("anim_min_effect","zoom"), I("anim_min_ms",200), B("anim_max_on",0), S("anim_max_effect","zoom"), I("anim_max_ms",220), B("anim_rest_on",0), S("anim_rest_effect","zoom"), I("anim_rest_ms",220),
    I("bar_icon_alpha",100), I("bar_text_alpha",100), I("start_icon_alpha",100), I("start_text_alpha",100),
    /* ---- reveal bar ---- */
    B("strip_enabled",0), S("strip_pos","center"), I("strip_width",40), I("strip_height",6),
    S("strip_color",""), I("strip_opacity",80), I("strip_seconds",4), A("strip_exclude",""),
    B("strip_maximized",0),
    /* ---- start panel ---- */
    S("start_theme","windows10"), S("start_size","normal"), I("tile_level",4),
    I("tile_w_adj",100), I("tile_h_adj",100), I("list_w",290), I("rail_w",48), I("avatar_size",40),
    I("list_row_h",40), I("search_h",32), I("pane_w",230),
    B("start_rounded",0), B("start_list_collapsed",0), B("start_tiles_collapsed",0),
    I("start_width",0), I("start_height",0), I("start_off_x",0), I("start_off_y",0), I("tiles_w",0), I("tiles_h",0), I("list_h",0), I("rail_h",100), I("start_stack_split",50),
    B("start_autoclose",1), S("list_view","list"), S("pane_view","tiles"),
    S("start_rail_pos","left"), S("start_tiles_side","right"), S("start_pane","tiles"),
    B("start_search_in_bar",0), S("start_bg_image",""), I("start_opacity",100),
    B("start_show_recent",1), B("start_show_most_used",1), B("start_programs_mode",0),
    S("tile_color_mode","multi"), O("tile_sizes"), O("tile_colors"), B("tile_shuffle",0), I("tile_shuffle_seconds",8),
    O("app_usage"), A("app_recent",""), A("start_apps",""),
    A("start_pins","explorer.exe|control.exe|cmd.exe|taskmgr.exe|regedit.exe|notepad.exe"),
    A("pane_items","documents|pictures|music|computer|controlpanel|run"),
    O("pane_custom"), S("user_name","User"), S("user_photo",""),
    /* ---- animations ---- */
    B("animations",1), I("anim_ms",160),
    B("anim_bar_on",1), S("anim_bar_dir","auto"), I("anim_bar_ms",220),
    B("anim_start_on",1), S("anim_start_dir","auto"), I("anim_start_ms",180),
    B("anim_app_on",0), S("anim_app_dir","up"), I("anim_app_ms",200),
    B("anim_app_close_on",0), S("anim_app_close_dir","down"), I("anim_app_close_ms",160),
    /* ---- window title bar (skin) ---- */
    B("skin_enabled",1), B("skin_autopin",1), S("skin_theme","windows10"), O("skin_custom_themes"), S("skin_color_mode","theme"),
    S("skin_color",""), B("skin_hide_native",0), I("skin_height",31),
    B("skin_btn_pin",1), B("skin_btn_snap",0), B("skin_btn_shade",0), B("skin_click_anim",1),
    O("skin_btn_hover"), I("skin_icon_size",0), I("skin_min_size",40), I("skin_max_size",40), I("skin_close_size",40), I("skin_extra_size",40), O("skin_icons"), O("skin_draft"), S("skin_title_align","auto"), S("skin_buttons_side","auto"), S("skin_icon_pos","auto"), A("skin_exclude",""),
    /* ---- wine controls (system colours) ---- */
    B("ctrl_enabled",0), S("ctrl_preset","windows10"), O("ctrl_colors"),
    /* ---- theme labs ---- */
    O("custom_themes"),
    /* ---- full desktop ---- */
    B("full_desktop",0), S("wallpaper",""), S("wallpaper_mode","fill"), S("desktop_color","#1E3A5F"), B("desktop_lock",0), B("desktop_grid",1),
    I("widget_alpha",75), B("analog_seconds",1), I("grid_size",96), I("desktop_icon_size",48), B("desktop_labels",1), A("desktop_items",""), B("sync_desktop_to_start",1), B("sync_start_to_desktop",1), A("sync_seen",""), A("desk_removed",""),
    /* ---- game mode ---- */
    
    /* ---- misc ---- */
    B("autostart",0), A("autostart_apps",""), A("pinned","explorer.exe"), A("run_history",""),
};

#undef S
#undef I
#undef F
#undef B
#undef A
#undef O
#undef N

static JNode *make_default(const Def *d) {
    switch (d->kind) {
        case 's': return json_str(d->s);
        case 'i': return json_num(d->n, 1);
        case 'f': return json_num(d->n, 0);
        case 'b': return json_bool((int)d->n);
        case 'o': return json_new(J_OBJ);
        case 'n': return json_new(J_NULL);
        case 'a': {
            JNode *arr = json_new(J_ARR);
            if (d->s && *d->s) {
                char *copy = _strdup(d->s), *tok = copy;
                while (tok && *tok) {
                    char *bar = strchr(tok, '|');
                    if (bar) *bar = 0;
                    json_push(arr, json_str(tok));
                    tok = bar ? bar + 1 : NULL;
                }
                free(copy);
            }
            return arr;
        }
    }
    return json_new(J_NULL);
}

static void init_paths(void) {
    wchar_t base[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"PROGRAMDATA", base, MAX_PATH);
    if (!n || n >= MAX_PATH) lstrcpyW(base, L"C:\\ProgramData");
    _snwprintf(g_config_dir, MAX_PATH, L"%ls\\WinShell", base);
    _snwprintf(g_config_path, MAX_PATH, L"%ls\\config.json", g_config_dir);
}

static char *read_file(const wchar_t *path) {
    FILE *f = _wfopen(path, L"rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 0 || sz > 16 * 1024 * 1024) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)sz, f); buf[got] = 0; fclose(f);
    return buf;
}

/* nested objects that Settings and the editor write into must exist */
static JNode *sub(JNode *parent, const char *k) { JNode *n = json_get(parent, k); if (!n || n->t != J_OBJ) n = json_put(parent, k, json_new(J_OBJ)); return n; }
static void ensure_objects(void) {
    static const char *tx[] = { "tx1", "tx2", "tx3", "stx1", "stx2" }, *bt[] = { "btn1", "btn2", "btn3", "btn4" };
    JNode *t = json_get(g_cfg, "texts"), *b = json_get(g_cfg, "bar_buttons"); if (t) for (int i = 0; i < 5; i++) sub(t, tx[i]); if (b) for (int i = 0; i < 4; i++) sub(b, bt[i]);
}
int cfg_target(const char *key, const char *target) { return cfg_list_has(key, target); }
int glass_on(const char *target) { return cfg_bool("glass") && cfg_target("glass_on", target); }
int corner_on(const char *target) { return cfg_bool("round_corners") && cfg_target("corner_on", target); }
static const char *g_ui_target = "settings";
const char *ui_target(const char *t) { const char *old = g_ui_target; g_ui_target = t; return old; }
int pill_on(void) { return cfg_bool("ui_pills") && cfg_target("pills_on", g_ui_target); }
int icon_shape_active(void) { return cfg_target("icon_shape_on", g_ui_target); }
int letter_active(void) { return cfg_bool("icon_letter") && cfg_target("letter_on", g_ui_target); }

void cfg_load(void) {
    init_paths();
    json_free(g_cfg);
    g_cfg = json_new(J_OBJ);
    for (size_t i = 0; i < sizeof(DEFAULTS) / sizeof(DEFAULTS[0]); i++)
        json_put(g_cfg, DEFAULTS[i].key, make_default(&DEFAULTS[i]));

    CreateDirectoryW(g_config_dir, NULL);
    char *text = read_file(g_config_path);
    JNode *data = text ? json_parse(text) : NULL;
    free(text);
    if (data && data->t == J_OBJ) {
        /* migrations from older versions */
        JNode *cf = json_get(data, "clock_format");
        if (cf && cf->s && strcmp(cf->s, "%H:%M\n%d/%m/%Y") == 0)
            json_put(data, "clock_format", json_str("%I:%M %p\n%d-%m-%Y"));
        JNode *sca = json_get(data, "show_close_all");
        if (sca && !json_get(data, "show_preview_button")) json_put(data, "show_preview_button", json_clone(sca));
        for (JNode *c = data->child; c; c = c->next)
            if (c->key) json_put(g_cfg, c->key, json_clone(c));
    } else {
        cfg_save();   /* first run: write the defaults */
    }
    json_free(data);
    ensure_objects();
}

void cfg_save(void) {
    char *text = json_dump(g_cfg);
    if (!text) return;
    FILE *f = _wfopen(g_config_path, L"wb");
    if (f) { fwrite(text, 1, strlen(text), f); fclose(f); }
    free(text);
}

ULONGLONG cfg_mtime(void) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(g_config_path, GetFileExInfoStandard, &fa)) return 0;
    return ((ULONGLONG)fa.ftLastWriteTime.dwHighDateTime << 32) | fa.ftLastWriteTime.dwLowDateTime;
}

JNode *cfg_node(const char *key) { return json_get(g_cfg, key); }
double cfg_num(const char *key) {
    JNode *n = cfg_node(key);
    if (!n) return 0;
    if (n->t == J_NUM) return n->n;
    if (n->t == J_BOOL) return n->b;
    if (n->t == J_STR && n->s) return atof(n->s);
    return 0;
}
int cfg_int(const char *key) { return (int)cfg_num(key); }
int cfg_bool(const char *key) {
    JNode *n = cfg_node(key);
    if (!n) return 0;
    if (n->t == J_BOOL) return n->b;
    if (n->t == J_NUM) return n->n != 0;
    if (n->t == J_STR) return n->s && *n->s;
    return 0;
}
const char *cfg_str(const char *key) {
    JNode *n = cfg_node(key);
    return (n && n->t == J_STR && n->s) ? n->s : "";
}
void cfg_set_str(const char *key, const char *v) { json_put(g_cfg, key, json_str(v)); }
void cfg_set_int(const char *key, int v) { json_put(g_cfg, key, json_num(v, 1)); }
void cfg_set_bool(const char *key, int v) { json_put(g_cfg, key, json_bool(v)); }

int cfg_list_has(const char *key, const char *val) {
    JNode *a = cfg_node(key);
    if (!a || a->t != J_ARR) return 0;
    for (JNode *c = a->child; c; c = c->next) if (c->s && strcmp(c->s, val) == 0) return 1;
    return 0;
}
void cfg_list_set(const char *key, const char **vals, int n) {
    JNode *arr = json_new(J_ARR);
    for (int i = 0; i < n; i++) json_push(arr, json_str(vals[i]));
    json_put(g_cfg, key, arr);
}

/* Put every setting back to the original defaults (saved theme files on disk are kept). */
void cfg_reset(void) {
    init_paths(); json_free(g_cfg); g_cfg = json_new(J_OBJ);
    for (size_t i = 0; i < sizeof(DEFAULTS) / sizeof(DEFAULTS[0]); i++) json_put(g_cfg, DEFAULTS[i].key, make_default(&DEFAULTS[i]));
    ensure_objects(); cfg_save();
}
