/*
 * Drawing / icon / dialog helpers shared by the taskbar, the start panel and
 * the settings window.
 *
 * Design notes:
 *  - All blending is done by hand on 32bpp DIB sections, so nothing here needs
 *    msimg32 (AlphaBlend) or layered windows, which are not reliable on every
 *    Wine display driver.
 *  - GDI+ and comdlg32 are loaded dynamically (LoadLibrary/GetProcAddress) so
 *    explorer.exe does not gain new hard import dependencies; if either DLL is
 *    missing the caller simply falls back (default logo / no colour dialog).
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

#define COBJMACROS
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <wine/debug.h>

#include "explorer_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(explorer);

#ifndef PROCESS_QUERY_LIMITED_INFORMATION
#define PROCESS_QUERY_LIMITED_INFORMATION 0x1000
#endif

/* defined in desktop.c */
extern IShellLinkW *load_shelllink( const WCHAR *path );
extern HICON extract_icon( IShellLinkW *link, BOOL large_icon );

/* ------------------------------------------------------------------ */
/* DPI / fonts                                                          */
/* ------------------------------------------------------------------ */

int ui_dpi(void)
{
    static int dpi;

    if (!dpi)
    {
        HDC hdc = GetDC( 0 );
        dpi = hdc ? GetDeviceCaps( hdc, LOGPIXELSY ) : 96;
        if (hdc) ReleaseDC( 0, hdc );
        if (dpi < 48) dpi = 96;
    }
    return dpi;
}

int ui_scale( int value )
{
    return MulDiv( value, ui_dpi(), 96 );
}

HFONT ui_create_font( int height_px, int weight )
{
    LOGFONTW lf;
    HFONT font;
    HDC hdc;
    HGDIOBJ old;
    WCHAR face[LF_FACESIZE];

    memset( &lf, 0, sizeof(lf) );
    lf.lfHeight = -height_px;
    lf.lfWeight = weight;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = ANTIALIASED_QUALITY;
    lstrcpyW( lf.lfFaceName, L"Segoe UI" );
    font = CreateFontIndirectW( &lf );

    /* If Segoe UI is not installed Wine silently substitutes something; make
     * sure we end up with a sensible face rather than a random one */
    if ((hdc = GetDC( 0 )))
    {
        face[0] = 0;
        old = SelectObject( hdc, font );
        GetTextFaceW( hdc, ARRAY_SIZE(face), face );
        SelectObject( hdc, old );
        ReleaseDC( 0, hdc );

        if (lstrcmpiW( face, L"Segoe UI" ))
        {
            NONCLIENTMETRICSW ncm;

            memset( &ncm, 0, sizeof(ncm) );
            ncm.cbSize = sizeof(ncm);
            if (SystemParametersInfoW( SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0 ))
            {
                lf = ncm.lfMessageFont;
                lf.lfHeight = -height_px;
                lf.lfWeight = weight;
                lf.lfQuality = ANTIALIASED_QUALITY;
                DeleteObject( font );
                font = CreateFontIndirectW( &lf );
            }
        }
    }
    return font;
}

/* ------------------------------------------------------------------ */
/* colours                                                              */
/* ------------------------------------------------------------------ */

COLORREF ui_blend( COLORREF a, COLORREF b, int pct_b )
{
    int r, g, bl;

    if (pct_b < 0) pct_b = 0;
    if (pct_b > 100) pct_b = 100;
    r  = (GetRValue(a) * (100 - pct_b) + GetRValue(b) * pct_b) / 100;
    g  = (GetGValue(a) * (100 - pct_b) + GetGValue(b) * pct_b) / 100;
    bl = (GetBValue(a) * (100 - pct_b) + GetBValue(b) * pct_b) / 100;
    return RGB( r, g, bl );
}

int ui_luma( COLORREF c )
{
    return (299 * GetRValue(c) + 587 * GetGValue(c) + 114 * GetBValue(c)) / 1000;
}

/* stable, pleasant "random" colour derived from a seed (e.g. a window handle) */
COLORREF ui_hash_color( UINT_PTR seed )
{
    UINT32 h = (UINT32)seed;
    int hue, sector, f, v = 235, s = 158, p, q, t;

    h ^= h >> 16; h *= 0x7feb352dU;
    h ^= h >> 15; h *= 0x846ca68bU;
    h ^= h >> 16;

    hue = h % 360;
    sector = hue / 60;
    f = (hue % 60) * 255 / 60;
    p = v * (255 - s) / 255;
    q = v * (255 - s * f / 255) / 255;
    t = v * (255 - s * (255 - f) / 255) / 255;

    switch (sector)
    {
    case 0:  return RGB( v, t, p );
    case 1:  return RGB( q, v, p );
    case 2:  return RGB( p, v, t );
    case 3:  return RGB( p, q, v );
    case 4:  return RGB( t, p, v );
    default: return RGB( v, p, q );
    }
}

/* ------------------------------------------------------------------ */
/* canvas                                                               */
/* ------------------------------------------------------------------ */

BOOL ui_canvas_resize( struct ui_canvas *c, int w, int h )
{
    BITMAPINFO bi;
    HDC screen;

    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (c->dc && c->bmp && c->w == w && c->h == h) return TRUE;

    ui_canvas_free( c );

    screen = GetDC( 0 );
    c->dc = CreateCompatibleDC( screen );

    memset( &bi, 0, sizeof(bi) );
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;       /* top-down */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    c->bmp = CreateDIBSection( screen, &bi, DIB_RGB_COLORS, (void **)&c->bits, NULL, 0 );
    ReleaseDC( 0, screen );

    if (!c->dc || !c->bmp || !c->bits)
    {
        ui_canvas_free( c );
        return FALSE;
    }
    c->old = SelectObject( c->dc, c->bmp );
    c->w = w;
    c->h = h;
    return TRUE;
}

void ui_canvas_free( struct ui_canvas *c )
{
    if (c->dc && c->old) SelectObject( c->dc, c->old );
    if (c->bmp) DeleteObject( c->bmp );
    if (c->dc) DeleteDC( c->dc );
    memset( c, 0, sizeof(*c) );
}

static inline DWORD pack_rgb( COLORREF c )
{
    return 0xff000000 | (GetRValue(c) << 16) | (GetGValue(c) << 8) | GetBValue(c);
}

static BOOL clip_rect( const struct ui_canvas *c, const RECT *in, RECT *out )
{
    out->left   = max( in->left, 0 );
    out->top    = max( in->top, 0 );
    out->right  = min( in->right, c->w );
    out->bottom = min( in->bottom, c->h );
    return out->left < out->right && out->top < out->bottom;
}

void ui_fill( struct ui_canvas *c, const RECT *rc, COLORREF color, int alpha )
{
    RECT r;
    int x, y, cr = GetRValue(color), cg = GetGValue(color), cb = GetBValue(color);

    if (!c->bits || !clip_rect( c, rc, &r )) return;
    if (alpha > 255) alpha = 255;
    if (alpha <= 0) return;

    for (y = r.top; y < r.bottom; y++)
    {
        DWORD *p = c->bits + (size_t)y * c->w + r.left;

        if (alpha >= 255)
        {
            DWORD v = pack_rgb( color );
            for (x = r.left; x < r.right; x++) *p++ = v;
        }
        else for (x = r.left; x < r.right; x++, p++)
        {
            DWORD d = *p;
            int dr = (d >> 16) & 0xff, dg = (d >> 8) & 0xff, db = d & 0xff;
            dr = (dr * (255 - alpha) + cr * alpha) / 255;
            dg = (dg * (255 - alpha) + cg * alpha) / 255;
            db = (db * (255 - alpha) + cb * alpha) / 255;
            *p = 0xff000000 | (dr << 16) | (dg << 8) | db;
        }
    }
}

/* fills with a colour whose alpha ramps from alpha0 to alpha1 across the rect */
void ui_fill_gradient( struct ui_canvas *c, const RECT *rc, COLORREF color, int alpha0, int alpha1, BOOL vertical )
{
    int span = vertical ? (rc->bottom - rc->top) : (rc->right - rc->left);
    int i;
    RECT line;

    if (span <= 0) return;
    for (i = 0; i < span; i++)
    {
        int a = alpha0 + (alpha1 - alpha0) * i / (span > 1 ? span - 1 : 1);

        line = *rc;
        if (vertical) { line.top = rc->top + i; line.bottom = line.top + 1; }
        else { line.left = rc->left + i; line.right = line.left + 1; }
        ui_fill( c, &line, color, a );
    }
}

static void blur_pass( const DWORD *src, DWORD *dst, int w, int h, int r, BOOL horizontal )
{
    int len = horizontal ? w : h;
    int lines = horizontal ? h : w;
    int step = horizontal ? 1 : w;
    int line_step = horizontal ? w : 1;
    int win = 2 * r + 1;
    int line, i;

    for (line = 0; line < lines; line++)
    {
        const DWORD *s = src + (size_t)line * line_step;
        DWORD *d = dst + (size_t)line * line_step;
        int sr = 0, sg = 0, sb = 0;

        for (i = -r; i <= r; i++)
        {
            int idx = i < 0 ? 0 : (i >= len ? len - 1 : i);
            DWORD p = s[idx * step];
            sr += (p >> 16) & 0xff; sg += (p >> 8) & 0xff; sb += p & 0xff;
        }
        for (i = 0; i < len; i++)
        {
            int add = i + r + 1, sub = i - r;
            DWORD pa, ps;

            d[i * step] = 0xff000000 | ((sr / win) << 16) | ((sg / win) << 8) | (sb / win);

            if (add >= len) add = len - 1;
            if (sub < 0) sub = 0;
            pa = s[add * step];
            ps = s[sub * step];
            sr += ((pa >> 16) & 0xff) - ((ps >> 16) & 0xff);
            sg += ((pa >> 8) & 0xff) - ((ps >> 8) & 0xff);
            sb += (pa & 0xff) - (ps & 0xff);
        }
    }
}

/* two iterations of a separable box blur ~ a cheap gaussian */
void ui_box_blur( struct ui_canvas *c, int radius )
{
    DWORD *tmp;

    if (!c->bits || radius < 1) return;
    if (radius > 24) radius = 24;
    if (!(tmp = malloc( (size_t)c->w * c->h * sizeof(DWORD) ))) return;

    blur_pass( c->bits, tmp, c->w, c->h, radius, TRUE );
    blur_pass( tmp, c->bits, c->w, c->h, radius, FALSE );
    blur_pass( c->bits, tmp, c->w, c->h, radius, TRUE );
    blur_pass( tmp, c->bits, c->w, c->h, radius, FALSE );
    free( tmp );
}

/* alpha-blend a straight (non pre-multiplied) ARGB image onto the canvas */
void ui_blend_argb( struct ui_canvas *c, int x, int y, const DWORD *src, int sw, int sh )
{
    int sx, sy;

    if (!c->bits || !src) return;
    for (sy = 0; sy < sh; sy++)
    {
        int dy = y + sy;
        if (dy < 0 || dy >= c->h) continue;
        for (sx = 0; sx < sw; sx++)
        {
            int dx = x + sx;
            DWORD s = src[sy * sw + sx], d;
            int a = s >> 24;
            int dr, dg, db;

            if (dx < 0 || dx >= c->w || !a) continue;
            d = c->bits[(size_t)dy * c->w + dx];
            dr = (((d >> 16) & 0xff) * (255 - a) + ((s >> 16) & 0xff) * a) / 255;
            dg = (((d >> 8) & 0xff) * (255 - a) + ((s >> 8) & 0xff) * a) / 255;
            db = ((d & 0xff) * (255 - a) + (s & 0xff) * a) / 255;
            c->bits[(size_t)dy * c->w + dx] = 0xff000000 | (dr << 16) | (dg << 8) | db;
        }
    }
}

/* ------------------------------------------------------------------ */
/* icons -> straight ARGB                                               */
/* ------------------------------------------------------------------ */

/* Renders an icon on black and on white and recovers per-pixel alpha from the
 * difference. Works for both mask-based and 32bpp-alpha icons. */
static BOOL hicon_to_argb( HICON icon, int size, DWORD *out )
{
    struct ui_canvas black, white;
    int i, count = size * size;
    BOOL ok = FALSE;

    memset( &black, 0, sizeof(black) );
    memset( &white, 0, sizeof(white) );

    if (!ui_canvas_resize( &black, size, size ) || !ui_canvas_resize( &white, size, size )) goto done;

    memset( black.bits, 0, (size_t)count * sizeof(DWORD) );
    for (i = 0; i < count; i++) white.bits[i] = 0x00ffffff;
    GdiFlush();

    DrawIconEx( black.dc, 0, 0, icon, size, size, 0, NULL, DI_NORMAL );
    DrawIconEx( white.dc, 0, 0, icon, size, size, 0, NULL, DI_NORMAL );
    GdiFlush();

    for (i = 0; i < count; i++)
    {
        DWORD b = black.bits[i], w = white.bits[i];
        int a = 255 - (int)(((w >> 8) & 0xff) - ((b >> 8) & 0xff));
        int r, g, bl;

        if (a < 0) a = 0;
        if (a > 255) a = 255;
        if (!a) { out[i] = 0; continue; }

        r  = min( 255, (int)((b >> 16) & 0xff) * 255 / a );
        g  = min( 255, (int)((b >> 8) & 0xff) * 255 / a );
        bl = min( 255, (int)(b & 0xff) * 255 / a );
        out[i] = ((DWORD)a << 24) | (r << 16) | (g << 8) | bl;
    }
    ok = TRUE;

done:
    ui_canvas_free( &black );
    ui_canvas_free( &white );
    return ok;
}

COLORREF ui_icon_color( HICON icon )
{
    enum { N = 24 };
    DWORD pixels[N * N];
    unsigned long long sr = 0, sg = 0, sb = 0, sw = 0;
    int i;
    COLORREF result;

    if (!icon || !hicon_to_argb( icon, N, pixels )) return RGB(0,120,215);

    for (i = 0; i < N * N; i++)
    {
        DWORD p = pixels[i];
        int a = p >> 24, r = (p >> 16) & 0xff, g = (p >> 8) & 0xff, b = p & 0xff;
        int mx, mn, weight;

        if (a < 48) continue;
        mx = max( r, max( g, b ) );
        mn = min( r, min( g, b ) );
        weight = a * (8 + (mx - mn));        /* favour saturated pixels */
        sr += (unsigned long long)r * weight;
        sg += (unsigned long long)g * weight;
        sb += (unsigned long long)b * weight;
        sw += weight;
    }
    if (!sw) return RGB(0,120,215);

    result = RGB( (int)(sr / sw), (int)(sg / sw), (int)(sb / sw) );
    if (ui_luma( result ) < 90) result = ui_blend( result, RGB(255,255,255), 40 );
    return result;
}

/* ------------------------------------------------------------------ */
/* file icons                                                           */
/* ------------------------------------------------------------------ */

static const WCHAR *find_ext( const WCHAR *path )
{
    const WCHAR *dot = NULL, *p;

    for (p = path; *p; p++)
    {
        if (*p == '\\' || *p == '/') dot = NULL;
        else if (*p == '.') dot = p;
    }
    return dot ? dot : p;
}

BOOL ui_expand_path( const WCHAR *in, WCHAR *out, int len )
{
    DWORD n = ExpandEnvironmentStringsW( in, out, len );

    if (!n || n > (DWORD)len)
    {
        lstrcpynW( out, in, len );
        return FALSE;
    }
    return TRUE;
}

/* returns an icon the caller must DestroyIcon(); never NULL */
HICON ui_file_icon( const WCHAR *path, BOOL large )
{
    WCHAR full[MAX_PATH];
    const WCHAR *ext;
    HICON icon = NULL;

    ui_expand_path( path, full, ARRAY_SIZE(full) );
    ext = find_ext( full );

    if (!lstrcmpiW( ext, L".lnk" ))
    {
        IShellLinkW *link = load_shelllink( full );
        if (link)
        {
            icon = extract_icon( link, large );
            IShellLinkW_Release( link );
        }
    }
    if (!icon && (!lstrcmpiW( ext, L".exe" ) || !lstrcmpiW( ext, L".ico" ) ||
                  !lstrcmpiW( ext, L".dll" ) || !lstrcmpiW( ext, L".icl" )))
    {
        ExtractIconExW( full, 0, large ? &icon : NULL, large ? NULL : &icon, 1 );
    }
    if (!icon)
    {
        SHFILEINFOW sfi;

        memset( &sfi, 0, sizeof(sfi) );
        if (SHGetFileInfoW( full, 0, &sfi, sizeof(sfi), SHGFI_ICON | (large ? SHGFI_LARGEICON : SHGFI_SMALLICON) ))
            icon = sfi.hIcon;
    }
    if (!icon) icon = CopyIcon( LoadIconW( NULL, (const WCHAR *)IDI_APPLICATION ) );
    return icon;
}

void ui_display_name( const WCHAR *path, WCHAR *out, int len )
{
    static const struct { const WCHAR *file; const WCHAR *name; } known[] =
    {
        { L"explorer", L"File Explorer" }, { L"control", L"Control Panel" },
        { L"notepad", L"Notepad" },        { L"cmd", L"Command Prompt" },
        { L"regedit", L"Registry Editor" },{ L"winecfg", L"Wine Configuration" },
        { L"taskmgr", L"Task Manager" },   { L"wordpad", L"WordPad" },
    };
    const WCHAR *base = path, *p, *ext;
    WCHAR tmp[MAX_PATH];
    int n;
    unsigned int i;

    for (p = path; *p; p++) if (*p == '\\' || *p == '/') base = p + 1;
    ext = find_ext( base );
    n = (int)(ext - base);
    if (n >= (int)ARRAY_SIZE(tmp)) n = ARRAY_SIZE(tmp) - 1;
    memcpy( tmp, base, n * sizeof(WCHAR) );
    tmp[n] = 0;

    if (!lstrcmpiW( ext, L".exe" ))
    {
        for (i = 0; i < ARRAY_SIZE(known); i++)
            if (!lstrcmpiW( tmp, known[i].file ))
            {
                lstrcpynW( out, known[i].name, len );
                return;
            }
    }
    if (tmp[0] >= 'a' && tmp[0] <= 'z' && !lstrcmpiW( ext, L".exe" )) tmp[0] -= 32;
    lstrcpynW( out, tmp, len );
}

BOOL ui_window_exe_path( HWND hwnd, WCHAR *out, int len )
{
    DWORD pid = 0, size = len;
    HANDLE process;
    BOOL ret;

    if (!GetWindowThreadProcessId( hwnd, &pid ) || !pid) return FALSE;
    if (!(process = OpenProcess( PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid ))) return FALSE;
    ret = QueryFullProcessImageNameW( process, 0, out, &size );
    CloseHandle( process );
    return ret;
}

/* ------------------------------------------------------------------ */
/* start-button logo                                                    */
/* ------------------------------------------------------------------ */

void ui_default_logo_argb( int size, COLORREF color, DWORD *out )
{
    int gap = max( 1, size / 10 );
    int cell = (size - 2 * gap) / 3;
    int total = 3 * cell + 2 * gap;
    int off = (size - total) / 2;
    int cx, cy, x, y;
    DWORD v = pack_rgb( color );

    memset( out, 0, (size_t)size * size * sizeof(DWORD) );
    for (cy = 0; cy < 3; cy++)
        for (cx = 0; cx < 3; cx++)
            for (y = 0; y < cell; y++)
                for (x = 0; x < cell; x++)
                {
                    int px = off + cx * (cell + gap) + x;
                    int py = off + cy * (cell + gap) + y;
                    if (px < size && py < size) out[py * size + px] = v;
                }
}

typedef struct { UINT32 version; void *debug_cb; BOOL no_thread; BOOL no_codecs; } gdip_startup_input;
typedef struct { INT x, y, w, h; } gdip_rect;
typedef struct { UINT width, height; INT stride; INT format; void *scan0; UINT_PTR reserved; } gdip_bitmap_data;

static BOOL load_via_gdiplus( const WCHAR *file, int size, DWORD *out )
{
    int (WINAPI *pStartup)( ULONG_PTR *, const gdip_startup_input *, void * );
    void (WINAPI *pShutdown)( ULONG_PTR );
    int (WINAPI *pFromFile)( const WCHAR *, void ** );
    int (WINAPI *pThumbnail)( void *, UINT, UINT, void **, void *, void * );
    int (WINAPI *pLock)( void *, const gdip_rect *, UINT, INT, gdip_bitmap_data * );
    int (WINAPI *pUnlock)( void *, gdip_bitmap_data * );
    int (WINAPI *pDispose)( void * );
    gdip_startup_input input;
    gdip_bitmap_data data;
    gdip_rect rect;
    ULONG_PTR token = 0;
    void *bitmap = NULL, *thumb = NULL;
    HMODULE gp;
    BOOL ok = FALSE;
    int y;

    if (!(gp = LoadLibraryW( L"gdiplus.dll" ))) return FALSE;

    pStartup   = (void *)GetProcAddress( gp, "GdiplusStartup" );
    pShutdown  = (void *)GetProcAddress( gp, "GdiplusShutdown" );
    pFromFile  = (void *)GetProcAddress( gp, "GdipCreateBitmapFromFile" );
    pThumbnail = (void *)GetProcAddress( gp, "GdipGetImageThumbnail" );
    pLock      = (void *)GetProcAddress( gp, "GdipBitmapLockBits" );
    pUnlock    = (void *)GetProcAddress( gp, "GdipBitmapUnlockBits" );
    pDispose   = (void *)GetProcAddress( gp, "GdipDisposeImage" );
    if (!pStartup || !pShutdown || !pFromFile || !pThumbnail || !pLock || !pUnlock || !pDispose) goto done;

    memset( &input, 0, sizeof(input) );
    input.version = 1;
    if (pStartup( &token, &input, NULL )) goto done;

    if (!pFromFile( file, &bitmap ) && !pThumbnail( bitmap, size, size, &thumb, NULL, NULL ))
    {
        rect.x = rect.y = 0;
        rect.w = rect.h = size;
        memset( &data, 0, sizeof(data) );
        /* ImageLockModeRead = 1, PixelFormat32bppARGB = 0x0026200A */
        if (!pLock( thumb, &rect, 1, 0x0026200A, &data ))
        {
            for (y = 0; y < size; y++)
                memcpy( out + (size_t)y * size, (BYTE *)data.scan0 + (ptrdiff_t)y * data.stride,
                        size * sizeof(DWORD) );
            pUnlock( thumb, &data );
            ok = TRUE;
        }
    }
    if (thumb) pDispose( thumb );
    if (bitmap) pDispose( bitmap );
    pShutdown( token );

done:
    FreeLibrary( gp );
    return ok;
}

/* Loads .ico / .bmp natively and anything else (png, jpg, gif...) through
 * GDI+. `out` must hold size*size DWORDs. */
BOOL ui_load_image_argb( const WCHAR *file, int size, DWORD *out )
{
    const WCHAR *ext;

    if (!file || !file[0] || size < 4 || size > UI_ARGB_SIZE_MAX) return FALSE;
    if (GetFileAttributesW( file ) == INVALID_FILE_ATTRIBUTES) return FALSE;

    ext = find_ext( file );

    if (!lstrcmpiW( ext, L".ico" ))
    {
        HICON icon = LoadImageW( NULL, file, IMAGE_ICON, size, size, LR_LOADFROMFILE );
        BOOL ok;

        if (!icon) return FALSE;
        ok = hicon_to_argb( icon, size, out );
        DestroyIcon( icon );
        return ok;
    }

    if (!lstrcmpiW( ext, L".bmp" ))
    {
        HBITMAP bmp = LoadImageW( NULL, file, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION );
        BITMAP info;
        HDC src_dc;
        HGDIOBJ old;
        struct ui_canvas canvas;
        BOOL ok = FALSE;
        int i;

        if (!bmp) return FALSE;
        memset( &canvas, 0, sizeof(canvas) );
        if (GetObjectW( bmp, sizeof(info), &info ) && ui_canvas_resize( &canvas, size, size ) &&
            (src_dc = CreateCompatibleDC( canvas.dc )))
        {
            old = SelectObject( src_dc, bmp );
            SetStretchBltMode( canvas.dc, HALFTONE );
            SetBrushOrgEx( canvas.dc, 0, 0, NULL );
            StretchBlt( canvas.dc, 0, 0, size, size, src_dc, 0, 0, info.bmWidth, info.bmHeight, SRCCOPY );
            SelectObject( src_dc, old );
            DeleteDC( src_dc );
            GdiFlush();
            for (i = 0; i < size * size; i++) out[i] = 0xff000000 | (canvas.bits[i] & 0x00ffffff);
            ok = TRUE;
        }
        ui_canvas_free( &canvas );
        DeleteObject( bmp );
        return ok;
    }

    return load_via_gdiplus( file, size, out );
}

/* ------------------------------------------------------------------ */
/* common dialogs (loaded on demand)                                    */
/* ------------------------------------------------------------------ */

BOOL ui_choose_color( HWND owner, COLORREF *color )
{
    static COLORREF custom[16];
    BOOL (WINAPI *pChooseColorW)( LPCHOOSECOLORW );
    HMODULE lib;
    CHOOSECOLORW cc;
    BOOL ok;

    if (!(lib = LoadLibraryW( L"comdlg32.dll" ))) return FALSE;
    pChooseColorW = (void *)GetProcAddress( lib, "ChooseColorW" );
    if (!pChooseColorW)
    {
        FreeLibrary( lib );
        return FALSE;
    }

    memset( &cc, 0, sizeof(cc) );
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = owner;
    cc.rgbResult = *color;
    cc.lpCustColors = custom;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;

    ok = pChooseColorW( &cc );
    if (ok) *color = cc.rgbResult;
    FreeLibrary( lib );
    return ok;
}

BOOL ui_browse_file( HWND owner, WCHAR *path, int len, const WCHAR *filter )
{
    BOOL (WINAPI *pGetOpenFileNameW)( LPOPENFILENAMEW );
    HMODULE lib;
    OPENFILENAMEW ofn;
    BOOL ok;

    if (!(lib = LoadLibraryW( L"comdlg32.dll" ))) return FALSE;
    pGetOpenFileNameW = (void *)GetProcAddress( lib, "GetOpenFileNameW" );
    if (!pGetOpenFileNameW)
    {
        FreeLibrary( lib );
        return FALSE;
    }

    memset( &ofn, 0, sizeof(ofn) );
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = path;
    ofn.nMaxFile = len;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;

    path[0] = 0;
    ok = pGetOpenFileNameW( &ofn );
    FreeLibrary( lib );
    return ok;
}

/* ------------------------------------------------------------------ */
/* vector glyphs used by the start panel's power bar                    */
/* ------------------------------------------------------------------ */

void ui_draw_glyph( HDC hdc, int kind, int cx, int cy, int size, COLORREF color )
{
    static const int dir[8][2] = { {1000,0},{707,707},{0,1000},{-707,707},{-1000,0},{-707,-707},{0,-1000},{707,-707} };
    int pw = max( 1, size / 12 );
    HPEN pen = CreatePen( PS_SOLID, pw, color );
    HGDIOBJ old_pen = SelectObject( hdc, pen );
    HGDIOBJ old_brush = SelectObject( hdc, GetStockObject( NULL_BRUSH ) );
    int h = size / 2;
    int i;

    switch (kind)
    {
    case GLYPH_POWER:
    {
        int r = size * 38 / 100;
        Arc( hdc, cx - r, cy - r + pw, cx + r, cy + r + pw,
             cx - r * 6 / 10, cy + pw - r * 8 / 10, cx + r * 6 / 10, cy + pw - r * 8 / 10 );
        MoveToEx( hdc, cx, cy - r - pw, NULL );
        LineTo( hdc, cx, cy );
        break;
    }
    case GLYPH_GEAR:
    {
        int r_out = size * 30 / 100, r_in = size * 12 / 100, r_t0 = size * 28 / 100, r_t1 = size * 44 / 100;

        Ellipse( hdc, cx - r_out, cy - r_out, cx + r_out, cy + r_out );
        Ellipse( hdc, cx - r_in, cy - r_in, cx + r_in, cy + r_in );
        for (i = 0; i < 8; i++)
        {
            MoveToEx( hdc, cx + dir[i][0] * r_t0 / 1000, cy + dir[i][1] * r_t0 / 1000, NULL );
            LineTo( hdc, cx + dir[i][0] * r_t1 / 1000, cy + dir[i][1] * r_t1 / 1000 );
        }
        break;
    }
    case GLYPH_DOC:
    {
        int w = size * 55 / 100, hh = size * 72 / 100, fold = size / 5;
        int x0 = cx - w / 2, y0 = cy - hh / 2, x1 = cx + w / 2, y1 = cy + hh / 2;
        POINT pts[6] = { {x0,y0}, {x1-fold,y0}, {x1,y0+fold}, {x1,y1}, {x0,y1}, {x0,y0} };

        Polyline( hdc, pts, 6 );
        MoveToEx( hdc, x1 - fold, y0, NULL ); LineTo( hdc, x1 - fold, y0 + fold ); LineTo( hdc, x1, y0 + fold );
        for (i = 1; i <= 3; i++)
        {
            int y = y0 + fold + i * (hh - fold) / 4;
            MoveToEx( hdc, x0 + pw * 2, y, NULL ); LineTo( hdc, x1 - pw * 2, y );
        }
        break;
    }
    case GLYPH_PICTURE:
    {
        int w = size * 76 / 100, hh = size * 58 / 100;
        int x0 = cx - w / 2, y0 = cy - hh / 2, x1 = cx + w / 2, y1 = cy + hh / 2;
        POINT mt[4] = { {x0+pw,y1-pw}, {x0+w*3/10,y0+hh*45/100}, {x0+w*55/100,y1-hh*30/100}, {x0+w*70/100,y0+hh*60/100} };

        Rectangle( hdc, x0, y0, x1, y1 );
        Polyline( hdc, mt, 4 );
        LineTo( hdc, x1 - pw, y1 - pw );
        Ellipse( hdc, x0 + w * 62 / 100, y0 + hh * 14 / 100, x0 + w * 82 / 100, y0 + hh * 34 / 100 );
        break;
    }
    case GLYPH_FOLDER:
    {
        int w = size * 78 / 100, hh = size * 56 / 100;
        int x0 = cx - w / 2, y0 = cy - hh / 2, x1 = cx + w / 2, y1 = cy + hh / 2;
        POINT pts[8] = { {x0,y1}, {x0,y0}, {x0+w*38/100,y0}, {x0+w*48/100,y0+hh/5},
                         {x1,y0+hh/5}, {x1,y1}, {x0,y1}, {x0,y1} };

        Polyline( hdc, pts, 7 );
        break;
    }
    case GLYPH_USER:
    {
        int r = size * 17 / 100;
        Ellipse( hdc, cx - r, cy - h * 62 / 100 - r + r, cx + r, cy - h * 62 / 100 + r + r );
        Arc( hdc, cx - size * 30 / 100, cy + size / 50, cx + size * 30 / 100, cy + size * 62 / 100,
             cx + size * 30 / 100, cy + size * 32 / 100, cx - size * 30 / 100, cy + size * 32 / 100 );
        break;
    }
    case GLYPH_SEARCH:
    {
        int r = size * 24 / 100;
        Ellipse( hdc, cx - r - size / 12, cy - r - size / 12, cx + r - size / 12, cy + r - size / 12 );
        MoveToEx( hdc, cx + r * 6 / 10 - size / 12 + pw, cy + r * 6 / 10 - size / 12 + pw, NULL );
        LineTo( hdc, cx + size * 36 / 100, cy + size * 36 / 100 );
        break;
    }
    case GLYPH_MENU:
        for (i = -1; i <= 1; i++)
        {
            MoveToEx( hdc, cx - h * 6 / 10, cy + i * size / 5, NULL );
            LineTo( hdc, cx + h * 6 / 10, cy + i * size / 5 );
        }
        break;
    }

    SelectObject( hdc, old_brush );
    SelectObject( hdc, old_pen );
    DeleteObject( pen );
}
