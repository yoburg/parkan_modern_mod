/*
 * Программная эмуляция DirectDraw (v1/v2) для «Паркан: Хроники Империи» на Windows 11.
 *
 * Реализует программные поверхности (8/16/24/32 bpp) и палитру в памяти,
 * отвязывает игру от устаревших монопольных видеорежимов (SetDisplayMode 640x480x16/8)
 * и выводит кадр в окно игры через 32-битный GDI DIB.
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define INITGUID
#define DIRECTDRAW_VERSION 0x0300
#include <windows.h>
#include <ddraw.h>
#include <stdlib.h>
#include <string.h>
#include "video_config.h"
#include "difficulty.h"
#include "gameplay_fixes.h"
#include "controls_config.h"
#include "autosave.h"
#include "energy_wheel.h"
#include "ngi_fade_fix.h"
#include "ngi_d3d9.h"
#include "frame_interp.h"
#include "cockpit_16x9.h"
#include "walk3d_16x9.h"
#include "walk3d_hires.h"
#include "space_hires.h"
#include "winmm_fallback.h"
#include "game_ver.h"
#include "compat_fix.h"

extern void cursor_fix_attach(HWND hwnd, DWORD width, DWORD height);
extern void cursor_fix_on_present(void);
extern void crash_diag_init(void);
extern void settings_menu_install_hook(void);
extern void settings_menu_patch_fonts(void);
extern BOOL settings_menu_is_active(void);

typedef struct FakeDDState FakeDDState;
typedef struct FakeSurface FakeSurface;
typedef struct FakePalette FakePalette;
typedef struct FakeClipper FakeClipper;

struct FakeDDState {
    LONG          ref;
    HWND          hwnd;
    DWORD         coop_flags;
    DWORD         width;
    DWORD         height;
    DWORD         bpp;
    FakeSurface  *primary;
    DWORD        *conv_buf;
    DWORD         conv_cap;
    CRITICAL_SECTION cs;
};

typedef struct {
    const IDirectDrawVtbl *lpVtbl;
    LONG                   ref;
    FakeDDState           *st;
} FakeDD1;

typedef struct {
    const IDirectDraw2Vtbl *lpVtbl;
    LONG                    ref;
    FakeDDState            *st;
} FakeDD2;

struct FakePalette {
    const IDirectDrawPaletteVtbl *lpVtbl;
    LONG         ref;
    DWORD        caps;
    PALETTEENTRY entries[256];
};

struct FakeClipper {
    const IDirectDrawClipperVtbl *lpVtbl;
    LONG         ref;
    FakeDDState *st;
    HWND         hwnd;
    RECT         last_rc;
    BOOL         has_rc;
};

static FakeDDState *g_active_dd = NULL;
static BOOL         g_defer_present = FALSE;
static BOOL         g_in_credits = FALSE;

void ddraw_emu_set_defer_present(BOOL defer)
{
    g_defer_present = defer;
}

BOOL ddraw_emu_get_defer_present(void)
{
    return g_defer_present;
}

void ddraw_emu_set_in_credits(BOOL active)
{
    g_in_credits = active ? TRUE : FALSE;
    if (g_in_credits)
        frame_interp_invalidate();
}

static BOOL   g_walk3d_overlay_active = FALSE;
static RECT   g_walk3d_overlay_rc = { 0, 0, 0, 0 };
static BOOL   g_walk3d_dim_save_btn = FALSE;
static DWORD *g_walk3d_bg_bgra = NULL;
static BYTE  *g_walk3d_bg_raw = NULL;
static DWORD  g_walk3d_bg_w = 0;
static DWORD  g_walk3d_bg_h = 0;
static DWORD  g_walk3d_bg_pitch = 0;
static DWORD  g_walk3d_bg_bpp = 0;
static int    g_walk3d_bg_shift = 0;

struct FakeSurface {
    const IDirectDrawSurface3Vtbl *lpVtbl; /* префикс совместим с IDirectDrawSurface/2/3 */
    LONG          ref;
    FakeDDState  *st;
    DDSURFACEDESC desc;
    BYTE         *pixels;
    DWORD         pitch;
    BOOL          is_primary;
    FakeSurface  *backbuffer;
    FakePalette  *palette;
    FakeClipper  *clipper;
    HDC           gdi_dc;
    HBITMAP       gdi_bmp;
    HGDIOBJ       gdi_old;
    void         *gdi_bits;
};

static const IDirectDrawVtbl         g_dd1_vtbl;
static const IDirectDraw2Vtbl        g_dd2_vtbl;
static const IDirectDrawSurface3Vtbl g_surf_vtbl;
static const IDirectDrawPaletteVtbl  g_pal_vtbl;
static const IDirectDrawClipperVtbl  g_clip_vtbl;

static void fill_pixel_format(DDPIXELFORMAT *pf, DWORD bpp)
{
    ZeroMemory(pf, sizeof(*pf));
    pf->dwSize = sizeof(*pf);
    if (bpp == 8) {
        pf->dwFlags = DDPF_RGB | DDPF_PALETTEINDEXED8;
        pf->dwRGBBitCount = 8;
    } else if (bpp == 16) {
        pf->dwFlags = DDPF_RGB;
        pf->dwRGBBitCount = 16;
        pf->dwRBitMask = 0xF800;
        pf->dwGBitMask = 0x07E0;
        pf->dwBBitMask = 0x001F;
    } else if (bpp == 24) {
        pf->dwFlags = DDPF_RGB;
        pf->dwRGBBitCount = 24;
        pf->dwRBitMask = 0x00FF0000;
        pf->dwGBitMask = 0x0000FF00;
        pf->dwBBitMask = 0x000000FF;
    } else {
        pf->dwFlags = DDPF_RGB;
        pf->dwRGBBitCount = 32;
        pf->dwRBitMask = 0x00FF0000;
        pf->dwGBitMask = 0x0000FF00;
        pf->dwBBitMask = 0x000000FF;
    }
}

static void convert_surface_to_bgra(FakeSurface *s, DWORD *dst)
{
    DWORD w = s->desc.dwWidth;
    DWORD h = s->desc.dwHeight;
    DWORD bpp = s->desc.ddpfPixelFormat.dwRGBBitCount;
    const BYTE *src = s->pixels;
    DWORD pitch = s->pitch;

    if (bpp == 8) {
        DWORD pal[256];
        if (s->palette) {
            for (int i = 0; i < 256; ++i) {
                PALETTEENTRY e = s->palette->entries[i];
                pal[i] = 0xFF000000u | ((DWORD)e.peRed << 16) | ((DWORD)e.peGreen << 8) | (DWORD)e.peBlue;
            }
        } else {
            for (int i = 0; i < 256; ++i)
                pal[i] = 0xFF000000u | ((DWORD)i << 16) | ((DWORD)i << 8) | (DWORD)i;
        }
        if (s->is_primary)
            ngi_d3d9_set_palette_bgra(pal);
        for (DWORD y = 0; y < h; ++y) {
            const BYTE *row = src + y * pitch;
            DWORD *out = dst + y * w;
            for (DWORD x = 0; x < w; ++x)
                out[x] = pal[row[x]];
        }
    } else if (bpp == 16) {
        for (DWORD y = 0; y < h; ++y) {
            const WORD *row = (const WORD *)(src + y * pitch);
            DWORD *out = dst + y * w;
            for (DWORD x = 0; x < w; ++x) {
                WORD p = row[x];
                DWORD r = ((p >> 11) & 0x1F) * 255 / 31;
                DWORD g = ((p >> 5) & 0x3F) * 255 / 63;
                DWORD b = (p & 0x1F) * 255 / 31;
                out[x] = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
        }
    } else if (bpp == 24) {
        for (DWORD y = 0; y < h; ++y) {
            const BYTE *row = src + y * pitch;
            DWORD *out = dst + y * w;
            for (DWORD x = 0; x < w; ++x)
                out[x] = 0xFF000000u | ((DWORD)row[x * 3 + 2] << 16) |
                         ((DWORD)row[x * 3 + 1] << 8) | (DWORD)row[x * 3];
        }
    } else {
        for (DWORD y = 0; y < h; ++y)
            memcpy(dst + y * w, src + y * pitch, w * 4);
    }

    if (!g_in_credits && s->is_primary && g_walk3d_overlay_active && g_walk3d_bg_bgra &&
        w == g_walk3d_bg_w && h == g_walk3d_bg_h) {
        int xoff = walk3d_16x9_get_xoff();
        RECT rc = g_walk3d_overlay_rc;
        rc.left  += xoff;
        rc.right += xoff;
        int shift = g_walk3d_bg_shift;
        for (DWORD y = 0; y < h; ++y) {
            DWORD *out = dst + y * w;
            const DWORD *bg = g_walk3d_bg_bgra + y * w;
            BOOL y_in = ((int)y >= rc.top && (int)y < rc.bottom);
            BOOL y_dim = (g_walk3d_dim_save_btn && y >= 138 && y <= 155);
            if (!y_in && shift == 0) {
                memcpy(out, bg, (size_t)w * sizeof(DWORD));
            } else {
                for (DWORD x = 0; x < w; ++x) {
                    if (!y_in || (int)x < rc.left || (int)x >= rc.right) {
                        int sx = (int)x - shift;
                        out[x] = (sx >= 0 && (DWORD)sx < w) ? bg[sx] : 0xFF000000u;
                    } else if (y_dim && (int)x >= 205 + xoff && (int)x <= 434 + xoff) {
                        DWORD c = out[x];
                        out[x] = ((c & 0x00FEFEFEu) >> 1) | 0xFF000000u;
                    }
                }
            }
        }
    }
}

static BOOL ensure_conv_buf_locked(FakeDDState *st, DWORD w, DWORD h)
{
    DWORD need = w * h;
    if (st->conv_cap < need) {
        DWORD *nb = (DWORD *)HeapReAlloc(GetProcessHeap(), 0, st->conv_buf, need * 4);
        if (!nb && !st->conv_buf)
            nb = (DWORD *)HeapAlloc(GetProcessHeap(), 0, need * 4);
        if (nb) {
            st->conv_buf = nb;
            st->conv_cap = need;
        }
    }
    return (st->conv_buf != NULL && st->conv_cap >= need);
}

static void blit_bgra_to_hwnd(HWND hwnd, const DWORD *bgra,
                              DWORD buf_w, DWORD buf_h,
                              DWORD pres_w, DWORD pres_h)
{
    RECT vp;
    video_config_get_viewport(hwnd, &vp);
    if (ngi_d3d9_present_bgra(hwnd, bgra, buf_w, pres_w, pres_h, &vp))
        return;

    HDC hdc = GetDC(hwnd);
    if (!hdc)
        return;

    RECT cr = { 0, 0, (LONG)buf_w, (LONG)buf_h };
    GetClientRect(hwnd, &cr);
    int vp_x = vp.left;
    int vp_y = vp.top;
    int vp_w = vp.right - vp.left;
    int vp_h = vp.bottom - vp.top;
    if (vp_w <= 0) vp_w = (int)pres_w;
    if (vp_h <= 0) vp_h = (int)pres_h;

    if (vp_x > 0)
        PatBlt(hdc, 0, 0, vp_x, cr.bottom, BLACKNESS);
    if (vp.right < cr.right)
        PatBlt(hdc, vp.right, 0, cr.right - vp.right, cr.bottom, BLACKNESS);
    if (vp_y > 0)
        PatBlt(hdc, vp_x, 0, vp_w, vp_y, BLACKNESS);
    if (vp.bottom < cr.bottom)
        PatBlt(hdc, vp_x, vp.bottom, vp_w, cr.bottom - vp.bottom, BLACKNESS);

    BITMAPINFO bmi = {0};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = (LONG)buf_w;
    bmi.bmiHeader.biHeight = -(LONG)buf_h; /* сверху вниз */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    if (vp_w == (int)pres_w && vp_h == (int)pres_h && buf_w == pres_w) {
        SetDIBitsToDevice(hdc, vp_x, vp_y, pres_w, pres_h, 0, 0, 0, pres_h, bgra, &bmi, DIB_RGB_COLORS);
    } else {
        SetStretchBltMode(hdc, COLORONCOLOR);
        StretchDIBits(hdc, vp_x, vp_y, vp_w, vp_h, 0, 0, (int)pres_w, (int)pres_h,
                      bgra, &bmi, DIB_RGB_COLORS, SRCCOPY);
    }
    GdiFlush();
    ReleaseDC(hwnd, hdc);
}

static DWORD get_active_pres_w(DWORD buf_w, DWORD buf_h)
{
    if (buf_w != WIDE_MAX_W || buf_h != COCKPIT_16X9_H)
        return buf_w;
    if (g_in_credits)
        return 640u;
    if (walk3d_16x9_is_wide_surface())
        return (DWORD)walk3d_16x9_get_surface_w();
    if (cockpit_16x9_is_non_cockpit())
        return 640u;
    if (cockpit_16x9_is_wide_surface())
        return (DWORD)cockpit_16x9_get_surface_w();
    return 640u;
}

static void present_surface(FakeSurface *s)
{
    if (g_defer_present)
        return;

    cursor_fix_on_present();
    settings_menu_patch_fonts();

    if (!s || !s->is_primary || !s->pixels)
        return;
    FakeDDState *st = s->st;
    HWND hwnd = (s->clipper && s->clipper->hwnd) ? s->clipper->hwnd : st->hwnd;
    if (!hwnd || !IsWindow(hwnd) || IsIconic(hwnd))
        return;

    DWORD w = s->desc.dwWidth;
    DWORD h = s->desc.dwHeight;
    if (w == 0 || h == 0)
        return;

    if (s->is_primary && walk3d_16x9_is_terminal_active())
        gameplay_fixes_sync_planet_terminal();

    EnterCriticalSection(&st->cs);
    if (ensure_conv_buf_locked(st, w, h)) {
        cockpit_16x9_sync_layout();
        convert_surface_to_bgra(s, st->conv_buf);

        DWORD pres_w = get_active_pres_w(w, h);
        DWORD pres_h = h;
        if (pres_w > 640u && cockpit_16x9_should_draw_wings())
            cockpit_16x9_draw_wings(st->conv_buf, w);

        if (s->is_primary && !settings_menu_is_active())
            energy_wheel_render_fs_icon(st->conv_buf, w, h);

        RECT vp;
        video_config_get_viewport(hwnd, &vp);
        DWORD vp_w = (vp.right > vp.left) ? (DWORD)(vp.right - vp.left) : pres_w;
        DWORD vp_h = (vp.bottom > vp.top) ? (DWORD)(vp.bottom - vp.top) : pres_h;

        DWORD *hi_bgra = NULL;
        DWORD hi_w = 0, hi_h = 0;
        if (!g_in_credits && space_hires_present_d3d9(hwnd, st->conv_buf, w, pres_w, &vp)) {
            /* Выведено напрямую через D3D9 GPU (колесо энергии рисуется отдельным GPU-квадом) */
        } else {
            if (s->is_primary && !settings_menu_is_active())
                energy_wheel_render_wheel_cpu(st->conv_buf, w, h, hwnd);
            if (!g_in_credits && space_hires_composite(st->conv_buf, w, pres_w, vp_w, vp_h, &hi_bgra, &hi_w, &hi_h)) {
                blit_bgra_to_hwnd(hwnd, hi_bgra, hi_w, hi_h, hi_w, hi_h);
            } else if (!g_in_credits && walk3d_hires_present_d3d9(hwnd, st->conv_buf, w, pres_w, &vp)) {
                /* Выведено напрямую через D3D9 GPU */
            } else if (!g_in_credits && walk3d_hires_composite(st->conv_buf, w, pres_w, vp_w, vp_h, &hi_bgra, &hi_w, &hi_h)) {
                blit_bgra_to_hwnd(hwnd, hi_bgra, hi_w, hi_h, hi_w, hi_h);
            } else {
                blit_bgra_to_hwnd(hwnd, st->conv_buf, w, h, pres_w, pres_h);
            }
        }
    }
    LeaveCriticalSection(&st->cs);
}

HWND ddraw_emu_get_hwnd(void)
{
    return g_active_dd ? g_active_dd->hwnd : NULL;
}

void ddraw_emu_refresh_present(void)
{
    if (g_active_dd && g_active_dd->primary)
        present_surface(g_active_dd->primary);
}

BOOL ddraw_emu_capture_primary_rect(int x, int y, int w, int h, BYTE *out_buf, size_t cap)
{
    if (!g_active_dd || !g_active_dd->primary || !out_buf || w <= 0 || h <= 0)
        return FALSE;
    FakeDDState *st = g_active_dd;
    FakeSurface *p = st->primary;
    DWORD bpp_bytes = p->desc.ddpfPixelFormat.dwRGBBitCount / 8;
    if (bpp_bytes == 0 || !p->pixels)
        return FALSE;
    if (x < 0 || y < 0 ||
        (DWORD)(x + w) > p->desc.dwWidth ||
        (DWORD)(y + h) > p->desc.dwHeight)
        return FALSE;

    size_t row_bytes = (size_t)w * bpp_bytes;
    if (row_bytes * (size_t)h > cap)
        return FALSE;

    EnterCriticalSection(&st->cs);
    for (int row = 0; row < h; ++row) {
        memcpy(out_buf + (size_t)row * row_bytes,
               p->pixels + (size_t)(y + row) * p->pitch + (size_t)x * bpp_bytes,
               row_bytes);
    }
    LeaveCriticalSection(&st->cs);
    space_hires_mask_push_opaque_rect(x, y, w, h);
    return TRUE;
}

void ddraw_emu_restore_primary_rect(int x, int y, int w, int h, const BYTE *in_buf)
{
    if (!g_active_dd || !g_active_dd->primary || !in_buf || w <= 0 || h <= 0)
        return;
    FakeDDState *st = g_active_dd;
    FakeSurface *p = st->primary;
    DWORD bpp_bytes = p->desc.ddpfPixelFormat.dwRGBBitCount / 8;
    if (bpp_bytes == 0 || !p->pixels)
        return;
    if (x < 0 || y < 0 ||
        (DWORD)(x + w) > p->desc.dwWidth ||
        (DWORD)(y + h) > p->desc.dwHeight)
        return;

    size_t row_bytes = (size_t)w * bpp_bytes;
    EnterCriticalSection(&st->cs);
    for (int row = 0; row < h; ++row) {
        memcpy(p->pixels + (size_t)(y + row) * p->pitch + (size_t)x * bpp_bytes,
               in_buf + (size_t)row * row_bytes,
               row_bytes);
    }
    LeaveCriticalSection(&st->cs);
    space_hires_mask_pop_rect(x, y, w, h);
    present_surface(p);
}

void ddraw_emu_shift_primary_x(int dx)
{
    if (!g_active_dd || !g_active_dd->primary || dx == 0)
        return;
    FakeDDState *st = g_active_dd;
    FakeSurface *p = st->primary;
    DWORD bpp_bytes = p->desc.ddpfPixelFormat.dwRGBBitCount / 8;
    if (bpp_bytes == 0 || !p->pixels)
        return;

    DWORD w = p->desc.dwWidth;
    DWORD h = p->desc.dwHeight;
    if (w < 640u)
        return;

    EnterCriticalSection(&st->cs);
    if (dx > 0) {
        DWORD udx = (DWORD)dx;
        DWORD copy_w = (w > udx) ? (w - udx) : 0;
        for (DWORD y = 0; y < h; ++y) {
            BYTE *row = p->pixels + (size_t)y * p->pitch;
            if (copy_w > 0)
                memmove(row + (size_t)udx * bpp_bytes, row, (size_t)copy_w * bpp_bytes);
            if (udx > 0)
                memset(row, 0, (size_t)udx * bpp_bytes);
            if (udx + copy_w < w)
                memset(row + (size_t)(udx + copy_w) * bpp_bytes, 0,
                       (size_t)(w - udx - copy_w) * bpp_bytes);
        }
    } else {
        DWORD adx = (DWORD)(-dx);
        DWORD copy_w = (w > adx) ? (w - adx) : 0;
        for (DWORD y = 0; y < h; ++y) {
            BYTE *row = p->pixels + (size_t)y * p->pitch;
            if (copy_w > 0)
                memmove(row, row + (size_t)adx * bpp_bytes, (size_t)copy_w * bpp_bytes);
            if (copy_w < w)
                memset(row + (size_t)copy_w * bpp_bytes, 0, (size_t)(w - copy_w) * bpp_bytes);
        }
    }
    LeaveCriticalSection(&st->cs);
    space_hires_mask_shift_x(dx);
}

void ddraw_emu_clear_primary_wings(void)
{
    if (!g_active_dd || !g_active_dd->primary)
        return;
    FakeDDState *st = g_active_dd;
    FakeSurface *p = st->primary;
    DWORD bpp_bytes = p->desc.ddpfPixelFormat.dwRGBBitCount / 8;
    if (bpp_bytes == 0 || !p->pixels ||
        p->desc.dwWidth < COCKPIT_16X9_W || p->desc.dwHeight != COCKPIT_16X9_H)
        return;

    int xoff = walk3d_16x9_is_wide_surface() ? walk3d_16x9_get_xoff() : cockpit_16x9_get_xoff();
    if (xoff <= 0 || (DWORD)(xoff + 640) > p->desc.dwWidth)
        return;

    size_t left_bytes = (size_t)xoff * bpp_bytes;
    size_t right_off = (size_t)(xoff + 640) * bpp_bytes;
    size_t right_bytes = (size_t)(p->desc.dwWidth - (DWORD)(xoff + 640)) * bpp_bytes;

    EnterCriticalSection(&st->cs);
    for (DWORD y = 0; y < p->desc.dwHeight; ++y) {
        BYTE *row = p->pixels + (size_t)y * p->pitch;
        memset(row, 0, left_bytes);
        memset(row + right_off, 0, right_bytes);
    }
    LeaveCriticalSection(&st->cs);
}

void ddraw_emu_clear_primary_rect(int x, int y, int w, int h)
{
    if (!g_active_dd || !g_active_dd->primary || w <= 0 || h <= 0)
        return;
    FakeDDState *st = g_active_dd;
    FakeSurface *p = st->primary;
    DWORD bpp_bytes = p->desc.ddpfPixelFormat.dwRGBBitCount / 8;
    if (bpp_bytes == 0 || !p->pixels)
        return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x >= (int)p->desc.dwWidth || y >= (int)p->desc.dwHeight || w <= 0 || h <= 0)
        return;
    if (x + w > (int)p->desc.dwWidth)  w = (int)p->desc.dwWidth - x;
    if (y + h > (int)p->desc.dwHeight) h = (int)p->desc.dwHeight - y;

    size_t row_bytes = (size_t)w * bpp_bytes;
    EnterCriticalSection(&st->cs);
    for (int row = 0; row < h; ++row) {
        memset(p->pixels + (size_t)(y + row) * p->pitch + (size_t)x * bpp_bytes,
               0, row_bytes);
    }
    LeaveCriticalSection(&st->cs);
}

BOOL WINAPI ParkanPresentNavFrame(HWND hwnd, const DWORD *bgra,
                                  int src_w, int src_h, int x, int y)
{
    if (!bgra || x != 0 || y != 62 || src_w != 640 || src_h != 248)
        return FALSE;
    if (!g_active_dd || !g_active_dd->primary)
        return FALSE;

    FakeDDState *st = g_active_dd;
    FakeSurface *s = st->primary;
    space_hires_invalidate_frame();
    cockpit_16x9_sync_layout();
    if (!cockpit_16x9_should_draw_wings())
        return FALSE;

    int pres_w = cockpit_16x9_get_surface_w();
    int xoff = cockpit_16x9_get_xoff();
    if (pres_w <= 640 || !s->pixels || s->desc.dwWidth < (DWORD)pres_w || s->desc.dwHeight != COCKPIT_16X9_H)
        return FALSE;

    HWND target_hwnd = (hwnd && IsWindow(hwnd))
        ? hwnd
        : ((s->clipper && s->clipper->hwnd) ? s->clipper->hwnd : st->hwnd);
    if (!target_hwnd || !IsWindow(target_hwnd))
        return FALSE;

    BOOL ok = FALSE;
    DWORD buf_w = s->desc.dwWidth;
    EnterCriticalSection(&st->cs);
    if (s->pixels && s->desc.dwWidth == buf_w && s->desc.dwHeight == COCKPIT_16X9_H &&
        ensure_conv_buf_locked(st, buf_w, COCKPIT_16X9_H)) {
        convert_surface_to_bgra(s, st->conv_buf);

        for (int ry = 0; ry < COCKPIT_16X9_H; ++ry) {
            DWORD *row = st->conv_buf + (size_t)ry * buf_w;
            for (int lx = 0; lx < xoff; ++lx)
                row[lx] = 0xFF000000u;
            for (int rx = xoff + 640; rx < pres_w; ++rx)
                row[rx] = 0xFF000000u;
        }

        for (int vy = 0; vy < src_h; ++vy) {
            memcpy(st->conv_buf + (size_t)(y + vy) * buf_w + xoff,
                   bgra + (size_t)vy * (size_t)src_w,
                   (size_t)src_w * sizeof(DWORD));
        }

        cockpit_16x9_draw_wings(st->conv_buf, buf_w);
        blit_bgra_to_hwnd(target_hwnd, st->conv_buf,
                          buf_w, COCKPIT_16X9_H,
                          (DWORD)pres_w, COCKPIT_16X9_H);
        ok = TRUE;
    }
    LeaveCriticalSection(&st->cs);
    return ok;
}

static void walk3d_free_bg_buffers_locked(void)
{
    g_walk3d_overlay_active = FALSE;
    g_walk3d_dim_save_btn = FALSE;
    SetRectEmpty(&g_walk3d_overlay_rc);
    if (g_walk3d_bg_bgra) {
        HeapFree(GetProcessHeap(), 0, g_walk3d_bg_bgra);
        g_walk3d_bg_bgra = NULL;
    }
    if (g_walk3d_bg_raw) {
        HeapFree(GetProcessHeap(), 0, g_walk3d_bg_raw);
        g_walk3d_bg_raw = NULL;
    }
    g_walk3d_bg_w = 0;
    g_walk3d_bg_h = 0;
    g_walk3d_bg_pitch = 0;
    g_walk3d_bg_bpp = 0;
    g_walk3d_bg_shift = 0;
}

void ddraw_emu_shift_walk3d_overlay_bg_x(int dx)
{
    if (dx != 0)
        walk3d_hires_invalidate_frame();
    if (!g_active_dd) {
        g_walk3d_bg_shift += dx;
        return;
    }
    FakeDDState *st = g_active_dd;
    EnterCriticalSection(&st->cs);
    g_walk3d_bg_shift += dx;
    LeaveCriticalSection(&st->cs);
}

BOOL ddraw_emu_begin_walk3d_menu_overlay(void)
{
    if (!g_active_dd || !g_active_dd->primary || !g_active_dd->primary->pixels)
        return FALSE;

    FakeDDState *st = g_active_dd;
    FakeSurface *p = st->primary;
    EnterCriticalSection(&st->cs);

    walk3d_free_bg_buffers_locked();

    DWORD w = p->desc.dwWidth;
    DWORD h = p->desc.dwHeight;
    DWORD pitch = p->pitch;
    DWORD bpp = p->desc.ddpfPixelFormat.dwRGBBitCount;
    if (w == 0 || h == 0 || pitch == 0 || bpp == 0) {
        LeaveCriticalSection(&st->cs);
        return FALSE;
    }

    size_t bgra_sz = (size_t)w * (size_t)h * sizeof(DWORD);
    size_t raw_sz  = (size_t)pitch * (size_t)h;
    DWORD *bgra = (DWORD *)HeapAlloc(GetProcessHeap(), 0, bgra_sz);
    BYTE  *raw  = (BYTE *)HeapAlloc(GetProcessHeap(), 0, raw_sz);
    if (!bgra || !raw) {
        if (bgra) HeapFree(GetProcessHeap(), 0, bgra);
        if (raw)  HeapFree(GetProcessHeap(), 0, raw);
        LeaveCriticalSection(&st->cs);
        return FALSE;
    }

    /* g_walk3d_overlay_active пока FALSE — конвертируем с текущей палитрой WALK3D */
    convert_surface_to_bgra(p, bgra);
    memcpy(raw, p->pixels, raw_sz);

    walk3d_hires_begin_pause_overlay();

    g_walk3d_bg_bgra  = bgra;
    g_walk3d_bg_raw   = raw;
    g_walk3d_bg_w     = w;
    g_walk3d_bg_h     = h;
    g_walk3d_bg_pitch = pitch;
    g_walk3d_bg_bpp   = bpp;
    SetRect(&g_walk3d_overlay_rc, 0, 0, (int)w, (int)h);
    g_walk3d_dim_save_btn = FALSE;
    g_walk3d_overlay_active = TRUE;

    LeaveCriticalSection(&st->cs);
    return TRUE;
}

void ddraw_emu_set_walk3d_overlay_rect(int x0, int y0, int x1, int y1)
{
    walk3d_hires_set_pause_rect(x0, y0, x1, y1);
    if (!g_active_dd) {
        SetRect(&g_walk3d_overlay_rc, x0, y0, x1, y1);
        return;
    }
    FakeDDState *st = g_active_dd;
    EnterCriticalSection(&st->cs);
    SetRect(&g_walk3d_overlay_rc, x0, y0, x1, y1);
    LeaveCriticalSection(&st->cs);
}

void ddraw_emu_set_walk3d_dim_save(BOOL dim)
{
    if (!g_active_dd) {
        g_walk3d_dim_save_btn = dim;
        return;
    }
    FakeDDState *st = g_active_dd;
    EnterCriticalSection(&st->cs);
    g_walk3d_dim_save_btn = dim;
    LeaveCriticalSection(&st->cs);
}

void ddraw_emu_end_walk3d_menu_overlay(BOOL restore_raw_and_present)
{
    FakeDDState *st = g_active_dd;
    FakeSurface *p = NULL;
    if (st) {
        EnterCriticalSection(&st->cs);
        p = st->primary;
        if (restore_raw_and_present && p && p->pixels && g_walk3d_bg_raw &&
            p->desc.dwWidth == g_walk3d_bg_w &&
            p->desc.dwHeight == g_walk3d_bg_h &&
            p->pitch == g_walk3d_bg_pitch &&
            p->desc.ddpfPixelFormat.dwRGBBitCount == g_walk3d_bg_bpp) {
            memcpy(p->pixels, g_walk3d_bg_raw, (size_t)g_walk3d_bg_pitch * (size_t)g_walk3d_bg_h);
        }
        walk3d_free_bg_buffers_locked();
        LeaveCriticalSection(&st->cs);
        walk3d_hires_end_pause_overlay();
        if (restore_raw_and_present && p)
            present_surface(p);
    } else {
        walk3d_free_bg_buffers_locked();
        walk3d_hires_end_pause_overlay();
    }
}

/* ==================== FakePalette ==================== */

static HRESULT WINAPI pal_QueryInterface(IDirectDrawPalette *This, REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IDirectDrawPalette)) {
        *ppv = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI pal_AddRef(IDirectDrawPalette *This)
{
    return (ULONG)InterlockedIncrement(&((FakePalette *)This)->ref);
}

static ULONG WINAPI pal_Release(IDirectDrawPalette *This)
{
    FakePalette *p = (FakePalette *)This;
    LONG r = InterlockedDecrement(&p->ref);
    if (r == 0)
        HeapFree(GetProcessHeap(), 0, p);
    return (ULONG)r;
}

static HRESULT WINAPI pal_GetCaps(IDirectDrawPalette *This, LPDWORD caps)
{
    if (!caps) return DDERR_INVALIDPARAMS;
    *caps = ((FakePalette *)This)->caps;
    return DD_OK;
}

static HRESULT WINAPI pal_GetEntries(IDirectDrawPalette *This, DWORD flags, DWORD start, DWORD count, LPPALETTEENTRY entries)
{
    (void)flags;
    FakePalette *p = (FakePalette *)This;
    if (!entries || start + count > 256) return DDERR_INVALIDPARAMS;
    memcpy(entries, &p->entries[start], count * sizeof(PALETTEENTRY));
    return DD_OK;
}

static HRESULT WINAPI pal_Initialize(IDirectDrawPalette *This, LPDIRECTDRAW dd, DWORD flags, LPPALETTEENTRY entries)
{
    (void)This; (void)dd; (void)flags; (void)entries;
    return DDERR_ALREADYINITIALIZED;
}

static HRESULT WINAPI pal_SetEntries(IDirectDrawPalette *This, DWORD flags, DWORD start, DWORD count, LPPALETTEENTRY entries)
{
    (void)flags;
    FakePalette *p = (FakePalette *)This;
    if (!entries || start + count > 256) return DDERR_INVALIDPARAMS;
    memcpy(&p->entries[start], entries, count * sizeof(PALETTEENTRY));
    return DD_OK;
}

static const IDirectDrawPaletteVtbl g_pal_vtbl = {
    pal_QueryInterface, pal_AddRef, pal_Release,
    pal_GetCaps, pal_GetEntries, pal_Initialize, pal_SetEntries
};

/* ==================== FakeClipper ==================== */

static HRESULT WINAPI clip_QueryInterface(IDirectDrawClipper *This, REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IDirectDrawClipper)) {
        *ppv = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI clip_AddRef(IDirectDrawClipper *This)
{
    return (ULONG)InterlockedIncrement(&((FakeClipper *)This)->ref);
}

static ULONG WINAPI clip_Release(IDirectDrawClipper *This)
{
    FakeClipper *c = (FakeClipper *)This;
    LONG r = InterlockedDecrement(&c->ref);
    if (r == 0)
        HeapFree(GetProcessHeap(), 0, c);
    return (ULONG)r;
}

static void clipper_calc_screen_rc(FakeClipper *c, RECT *out, DWORD *nrects)
{
    SetRectEmpty(out);
    *nrects = 0;
    if (c->hwnd && IsWindow(c->hwnd) && !IsIconic(c->hwnd)) {
        DWORD gw = (c->st && c->st->primary && c->st->primary->desc.dwWidth)
                       ? c->st->primary->desc.dwWidth
                       : ((c->st && c->st->width) ? c->st->width : 640);
        DWORD gh = (c->st && c->st->primary && c->st->primary->desc.dwHeight)
                       ? c->st->primary->desc.dwHeight
                       : ((c->st && c->st->height) ? c->st->height : 480);
        POINT tl = { 0, 0 };
        ClientToScreen(c->hwnd, &tl);
        out->left   = tl.x;
        out->top    = tl.y;
        out->right  = tl.x + (LONG)gw;
        out->bottom = tl.y + (LONG)gh;
        *nrects = 1;
    }
}

static HRESULT WINAPI clip_GetClipList(IDirectDrawClipper *This, LPRECT rc, LPRGNDATA rgn, LPDWORD sz)
{
    FakeClipper *c = (FakeClipper *)This;
    (void)rc;
    DWORD needed = sizeof(RGNDATAHEADER) + sizeof(RECT);
    if (!sz) return DDERR_INVALIDPARAMS;
    if (!rgn) {
        *sz = needed;
        return DD_OK;
    }
    if (*sz < needed) {
        *sz = needed;
        return DDERR_REGIONTOOSMALL;
    }
    RECT screen_rc = {0};
    DWORD nrects = 0;
    clipper_calc_screen_rc(c, &screen_rc, &nrects);
    c->last_rc = screen_rc;
    c->has_rc = TRUE;
    rgn->rdh.dwSize = sizeof(RGNDATAHEADER);
    rgn->rdh.iType = RDH_RECTANGLES;
    rgn->rdh.nCount = nrects;
    rgn->rdh.nRgnSize = nrects * sizeof(RECT);
    rgn->rdh.rcBound = screen_rc;
    if (nrects)
        memcpy(rgn->Buffer, &screen_rc, sizeof(RECT));
    *sz = sizeof(RGNDATAHEADER) + rgn->rdh.nRgnSize;
    return DD_OK;
}

static HRESULT WINAPI clip_GetHWnd(IDirectDrawClipper *This, HWND *hwnd)
{
    if (!hwnd) return DDERR_INVALIDPARAMS;
    *hwnd = ((FakeClipper *)This)->hwnd;
    return DD_OK;
}

static HRESULT WINAPI clip_Initialize(IDirectDrawClipper *This, LPDIRECTDRAW dd, DWORD flags)
{
    (void)This; (void)dd; (void)flags;
    return DDERR_ALREADYINITIALIZED;
}

static HRESULT WINAPI clip_IsClipListChanged(IDirectDrawClipper *This, BOOL *changed)
{
    FakeClipper *c = (FakeClipper *)This;
    if (changed) {
        RECT cur = {0};
        DWORD n = 0;
        clipper_calc_screen_rc(c, &cur, &n);
        *changed = (!c->has_rc || !EqualRect(&cur, &c->last_rc));
    }
    return DD_OK;
}

static HRESULT WINAPI clip_SetClipList(IDirectDrawClipper *This, LPRGNDATA rgn, DWORD flags)
{
    (void)This; (void)rgn; (void)flags;
    return DD_OK;
}

static HRESULT WINAPI clip_SetHWnd(IDirectDrawClipper *This, DWORD flags, HWND hwnd)
{
    (void)flags;
    ((FakeClipper *)This)->hwnd = hwnd;
    return DD_OK;
}

static const IDirectDrawClipperVtbl g_clip_vtbl = {
    clip_QueryInterface, clip_AddRef, clip_Release,
    clip_GetClipList, clip_GetHWnd, clip_Initialize,
    clip_IsClipListChanged, clip_SetClipList, clip_SetHWnd
};

/* ==================== FakeSurface ==================== */

static FakeSurface *create_surface_obj(FakeDDState *st, DWORD w, DWORD h, DWORD bpp, DWORD caps, BOOL is_primary)
{
    FakeSurface *s = (FakeSurface *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(FakeSurface));
    if (!s) return NULL;
    s->lpVtbl = &g_surf_vtbl;
    s->ref = 1;
    s->st = st;
    s->is_primary = is_primary;
    s->pitch = ((w * (bpp / 8)) + 3) & ~3u;
    s->pixels = (BYTE *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, s->pitch * h);
    if (!s->pixels) {
        HeapFree(GetProcessHeap(), 0, s);
        return NULL;
    }

    s->desc.dwSize = sizeof(DDSURFACEDESC);
    s->desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PITCH | DDSD_PIXELFORMAT;
    s->desc.dwWidth = w;
    s->desc.dwHeight = h;
    s->desc.lPitch = (LONG)s->pitch;
    s->desc.ddsCaps.dwCaps = caps;
    fill_pixel_format(&s->desc.ddpfPixelFormat, bpp);
    return s;
}

static HRESULT WINAPI surf_QueryInterface(IDirectDrawSurface3 *This, REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, &IID_IUnknown) ||
        IsEqualGUID(riid, &IID_IDirectDrawSurface) ||
        IsEqualGUID(riid, &IID_IDirectDrawSurface2) ||
        IsEqualGUID(riid, &IID_IDirectDrawSurface3)) {
        *ppv = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI surf_AddRef(IDirectDrawSurface2 *This)
{
    return (ULONG)InterlockedIncrement(&((FakeSurface *)This)->ref);
}

static ULONG WINAPI surf_Release(IDirectDrawSurface2 *This)
{
    FakeSurface *s = (FakeSurface *)This;
    LONG r = InterlockedDecrement(&s->ref);
    if (r == 0) {
        if (s->is_primary && s->st && s->st->primary == s)
            s->st->primary = NULL;
        if (s->backbuffer)
            s->backbuffer->lpVtbl->Release((IDirectDrawSurface3 *)s->backbuffer);
        if (s->palette)
            s->palette->lpVtbl->Release((IDirectDrawPalette *)s->palette);
        if (s->clipper)
            s->clipper->lpVtbl->Release((IDirectDrawClipper *)s->clipper);
        if (s->gdi_dc) {
            SelectObject(s->gdi_dc, s->gdi_old);
            DeleteObject(s->gdi_bmp);
            DeleteDC(s->gdi_dc);
        }
        HeapFree(GetProcessHeap(), 0, s->pixels);
        HeapFree(GetProcessHeap(), 0, s);
    }
    return (ULONG)r;
}

static HRESULT WINAPI surf_AddAttachedSurface(IDirectDrawSurface2 *This, LPDIRECTDRAWSURFACE2 att)
{
    (void)This; (void)att;
    return DD_OK;
}

static HRESULT WINAPI surf_AddOverlayDirtyRect(IDirectDrawSurface2 *This, LPRECT rc)
{
    (void)This; (void)rc;
    return DDERR_UNSUPPORTED;
}

static HRESULT WINAPI surf_Blt(IDirectDrawSurface2 *This, LPRECT dst_rc, LPDIRECTDRAWSURFACE2 src_if,
                               LPRECT src_rc, DWORD flags, LPDDBLTFX fx)
{
    FakeSurface *dst = (FakeSurface *)This;
    FakeSurface *src = (FakeSurface *)src_if;
    RECT dr = { 0, 0, (LONG)dst->desc.dwWidth, (LONG)dst->desc.dwHeight };
    if (dst_rc) dr = *dst_rc;

    if (dr.left < 0) dr.left = 0;
    if (dr.top < 0) dr.top = 0;
    if (dr.right > (LONG)dst->desc.dwWidth) dr.right = (LONG)dst->desc.dwWidth;
    if (dr.bottom > (LONG)dst->desc.dwHeight) dr.bottom = (LONG)dst->desc.dwHeight;
    if (dr.right <= dr.left || dr.bottom <= dr.top)
        return DD_OK;

    DWORD bpp_bytes = dst->desc.ddpfPixelFormat.dwRGBBitCount / 8;
    if ((flags & DDBLT_COLORFILL) && fx) {
        DWORD col = fx->dwFillColor;
        for (LONG y = dr.top; y < dr.bottom; ++y) {
            BYTE *row = dst->pixels + y * dst->pitch + dr.left * bpp_bytes;
            if (bpp_bytes == 1) {
                memset(row, (BYTE)col, (size_t)(dr.right - dr.left));
            } else if (bpp_bytes == 2) {
                WORD *wrow = (WORD *)row;
                for (LONG x = 0; x < dr.right - dr.left; ++x) wrow[x] = (WORD)col;
            } else if (bpp_bytes == 4) {
                DWORD *drow = (DWORD *)row;
                for (LONG x = 0; x < dr.right - dr.left; ++x) drow[x] = col;
            }
        }
    } else if (src && src->pixels) {
        RECT sr = { 0, 0, (LONG)src->desc.dwWidth, (LONG)src->desc.dwHeight };
        if (src_rc) sr = *src_rc;
        LONG cw = dr.right - dr.left;
        LONG ch = dr.bottom - dr.top;
        if (sr.right - sr.left < cw) cw = sr.right - sr.left;
        if (sr.bottom - sr.top < ch) ch = sr.bottom - sr.top;
        if (cw > 0 && ch > 0 && dst->desc.ddpfPixelFormat.dwRGBBitCount == src->desc.ddpfPixelFormat.dwRGBBitCount) {
            for (LONG y = 0; y < ch; ++y) {
                memcpy(dst->pixels + (dr.top + y) * dst->pitch + dr.left * bpp_bytes,
                       src->pixels + (sr.top + y) * src->pitch + sr.left * bpp_bytes,
                       (size_t)cw * bpp_bytes);
            }
        }
    }

    if (dst->is_primary)
        present_surface(dst);
    return DD_OK;
}

static HRESULT WINAPI surf_BltBatch(IDirectDrawSurface2 *This, LPDDBLTBATCH b, DWORD cnt, DWORD flags)
{
    (void)This; (void)b; (void)cnt; (void)flags;
    return DDERR_UNSUPPORTED;
}

static HRESULT WINAPI surf_BltFast(IDirectDrawSurface2 *This, DWORD x, DWORD y, LPDIRECTDRAWSURFACE2 src_if,
                                   LPRECT src_rc, DWORD trans)
{
    FakeSurface *src = (FakeSurface *)src_if;
    (void)trans;
    if (!src) return DDERR_INVALIDPARAMS;
    RECT sr = src_rc ? *src_rc : (RECT){ 0, 0, (LONG)src->desc.dwWidth, (LONG)src->desc.dwHeight };
    RECT dr = { (LONG)x, (LONG)y, (LONG)x + (sr.right - sr.left), (LONG)y + (sr.bottom - sr.top) };
    return surf_Blt(This, &dr, src_if, &sr, 0, NULL);
}

static HRESULT WINAPI surf_DeleteAttachedSurface(IDirectDrawSurface2 *This, DWORD flags, LPDIRECTDRAWSURFACE2 att)
{
    (void)This; (void)flags; (void)att;
    return DD_OK;
}

static HRESULT WINAPI surf_EnumAttachedSurfaces(IDirectDrawSurface2 *This, LPVOID ctx, LPDDENUMSURFACESCALLBACK cb)
{
    FakeSurface *s = (FakeSurface *)This;
    if (s->backbuffer && cb) {
        DDSURFACEDESC d = s->backbuffer->desc;
        s->backbuffer->lpVtbl->AddRef((IDirectDrawSurface3 *)s->backbuffer);
        cb((LPDIRECTDRAWSURFACE)s->backbuffer, &d, ctx);
    }
    return DD_OK;
}

static HRESULT WINAPI surf_EnumOverlayZOrders(IDirectDrawSurface2 *This, DWORD flags, LPVOID ctx, LPDDENUMSURFACESCALLBACK cb)
{
    (void)This; (void)flags; (void)ctx; (void)cb;
    return DD_OK;
}

static HRESULT WINAPI surf_Flip(IDirectDrawSurface2 *This, LPDIRECTDRAWSURFACE2 override_surf, DWORD flags)
{
    (void)override_surf; (void)flags;
    FakeSurface *s = (FakeSurface *)This;
    if (s->backbuffer && s->pixels && s->backbuffer->pixels) {
        DWORD sz = s->pitch * s->desc.dwHeight;
        memcpy(s->pixels, s->backbuffer->pixels, sz);
        present_surface(s);
    }
    return DD_OK;
}

static HRESULT WINAPI surf_GetAttachedSurface(IDirectDrawSurface2 *This, LPDDSCAPS caps, LPDIRECTDRAWSURFACE2 *out)
{
    FakeSurface *s = (FakeSurface *)This;
    if (!out) return DDERR_INVALIDPARAMS;
    if (s->backbuffer && (!caps || (caps->dwCaps & DDSCAPS_BACKBUFFER))) {
        *out = (LPDIRECTDRAWSURFACE2)s->backbuffer;
        s->backbuffer->lpVtbl->AddRef((IDirectDrawSurface3 *)s->backbuffer);
        return DD_OK;
    }
    *out = NULL;
    return DDERR_NOTFOUND;
}

static HRESULT WINAPI surf_GetBltStatus(IDirectDrawSurface2 *This, DWORD flags)
{
    (void)This; (void)flags;
    return DD_OK;
}

static HRESULT WINAPI surf_GetCaps(IDirectDrawSurface2 *This, LPDDSCAPS caps)
{
    if (!caps) return DDERR_INVALIDPARAMS;
    *caps = ((FakeSurface *)This)->desc.ddsCaps;
    return DD_OK;
}

static HRESULT WINAPI surf_GetClipper(IDirectDrawSurface2 *This, LPDIRECTDRAWCLIPPER *out)
{
    FakeSurface *s = (FakeSurface *)This;
    if (!out) return DDERR_INVALIDPARAMS;
    *out = (LPDIRECTDRAWCLIPPER)s->clipper;
    if (s->clipper) s->clipper->lpVtbl->AddRef(*out);
    return s->clipper ? DD_OK : DDERR_NOCLIPPERATTACHED;
}

static HRESULT WINAPI surf_GetColorKey(IDirectDrawSurface2 *This, DWORD flags, LPDDCOLORKEY ck)
{
    (void)This; (void)flags; (void)ck;
    return DDERR_NOCOLORKEY;
}

static HRESULT WINAPI surf_GetDC(IDirectDrawSurface2 *This, HDC *hdc_out)
{
    FakeSurface *s = (FakeSurface *)This;
    if (!hdc_out) return DDERR_INVALIDPARAMS;
    if (s->gdi_dc) return DDERR_DCALREADYCREATED;

    DWORD w = s->desc.dwWidth;
    DWORD h = s->desc.dwHeight;
    BITMAPINFO bmi = {0};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = (LONG)w;
    bmi.bmiHeader.biHeight = -(LONG)h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    HDC hdc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &s->gdi_bits, NULL, 0);
    if (!hdc || !bmp || !s->gdi_bits) {
        if (bmp) DeleteObject(bmp);
        if (hdc) DeleteDC(hdc);
        return DDERR_GENERIC;
    }
    s->gdi_old = SelectObject(hdc, bmp);
    s->gdi_dc = hdc;
    s->gdi_bmp = bmp;
    convert_surface_to_bgra(s, (DWORD *)s->gdi_bits);
    *hdc_out = hdc;
    return DD_OK;
}

static HRESULT WINAPI surf_GetFlipStatus(IDirectDrawSurface2 *This, DWORD flags)
{
    (void)This; (void)flags;
    return DD_OK;
}

static HRESULT WINAPI surf_GetOverlayPosition(IDirectDrawSurface2 *This, LPLONG x, LPLONG y)
{
    (void)This; (void)x; (void)y;
    return DDERR_UNSUPPORTED;
}

static HRESULT WINAPI surf_GetPalette(IDirectDrawSurface2 *This, LPDIRECTDRAWPALETTE *out)
{
    FakeSurface *s = (FakeSurface *)This;
    if (!out) return DDERR_INVALIDPARAMS;
    *out = (LPDIRECTDRAWPALETTE)s->palette;
    if (s->palette) s->palette->lpVtbl->AddRef(*out);
    return s->palette ? DD_OK : DDERR_NOPALETTEATTACHED;
}

static HRESULT WINAPI surf_GetPixelFormat(IDirectDrawSurface2 *This, LPDDPIXELFORMAT pf)
{
    if (!pf || pf->dwSize < sizeof(DDPIXELFORMAT)) return DDERR_INVALIDPARAMS;
    *pf = ((FakeSurface *)This)->desc.ddpfPixelFormat;
    return DD_OK;
}

static HRESULT WINAPI surf_GetSurfaceDesc(IDirectDrawSurface2 *This, LPDDSURFACEDESC desc)
{
    if (!desc || desc->dwSize < sizeof(DDSURFACEDESC)) return DDERR_INVALIDPARAMS;
    *desc = ((FakeSurface *)This)->desc;
    return DD_OK;
}

static HRESULT WINAPI surf_Initialize(IDirectDrawSurface2 *This, LPDIRECTDRAW dd, LPDDSURFACEDESC desc)
{
    (void)This; (void)dd; (void)desc;
    return DDERR_ALREADYINITIALIZED;
}

static HRESULT WINAPI surf_IsLost(IDirectDrawSurface2 *This)
{
    (void)This;
    return DD_OK;
}

static HRESULT WINAPI surf_Lock(IDirectDrawSurface2 *This, LPRECT rc, LPDDSURFACEDESC desc, DWORD flags, HANDLE evt)
{
    (void)flags; (void)evt;
    FakeSurface *s = (FakeSurface *)This;
    if (!desc) return DDERR_INVALIDPARAMS;
    DWORD sz = desc->dwSize ? desc->dwSize : sizeof(DDSURFACEDESC);
    *desc = s->desc;
    desc->dwSize = sz;
    desc->dwFlags |= DDSD_LPSURFACE | DDSD_PITCH;
    DWORD bpp_bytes = s->desc.ddpfPixelFormat.dwRGBBitCount / 8;
    if (rc) {
        desc->lpSurface = s->pixels + rc->top * s->pitch + rc->left * bpp_bytes;
    } else if (s->is_primary) {
        /* NGI32 индексирует Primary->lpSurface в экранных координатах (ClientToScreen) */
        BYTE *base = s->pixels;
        HWND hwnd = (s->clipper && s->clipper->hwnd) ? s->clipper->hwnd : s->st->hwnd;
        if (hwnd && IsWindow(hwnd)) {
            POINT pt = {0, 0};
            ClientToScreen(hwnd, &pt);
            base -= (pt.y * (LONG)s->pitch) + (pt.x * (LONG)bpp_bytes);
        }
        desc->lpSurface = base;
    } else {
        desc->lpSurface = s->pixels;
    }
    return DD_OK;
}

static HRESULT WINAPI surf_ReleaseDC(IDirectDrawSurface2 *This, HDC hdc)
{
    FakeSurface *s = (FakeSurface *)This;
    if (!s->gdi_dc || s->gdi_dc != hdc) return DDERR_INVALIDPARAMS;

    /* Возвращаем 32-бит BGRA пиксели обратно в буфер поверхности, если это 16/24/32 bpp */
    DWORD w = s->desc.dwWidth;
    DWORD h = s->desc.dwHeight;
    DWORD bpp = s->desc.ddpfPixelFormat.dwRGBBitCount;
    const DWORD *src = (const DWORD *)s->gdi_bits;
    if (bpp == 16) {
        for (DWORD y = 0; y < h; ++y) {
            WORD *out = (WORD *)(s->pixels + y * s->pitch);
            const DWORD *in = src + y * w;
            for (DWORD x = 0; x < w; ++x) {
                DWORD c = in[x];
                out[x] = (WORD)((((c >> 16) & 0xF8) << 8) | (((c >> 8) & 0xFC) << 3) | ((c & 0xF8) >> 3));
            }
        }
    } else if (bpp == 32) {
        for (DWORD y = 0; y < h; ++y)
            memcpy(s->pixels + y * s->pitch, src + y * w, w * 4);
    }

    SelectObject(s->gdi_dc, s->gdi_old);
    DeleteObject(s->gdi_bmp);
    DeleteDC(s->gdi_dc);
    s->gdi_dc = NULL;
    s->gdi_bmp = NULL;
    s->gdi_bits = NULL;

    if (s->is_primary)
        present_surface(s);
    return DD_OK;
}

static HRESULT WINAPI surf_Restore(IDirectDrawSurface2 *This)
{
    (void)This;
    return DD_OK;
}

static HRESULT WINAPI surf_SetClipper(IDirectDrawSurface2 *This, LPDIRECTDRAWCLIPPER cl)
{
    FakeSurface *s = (FakeSurface *)This;
    if (s->clipper) s->clipper->lpVtbl->Release((IDirectDrawClipper *)s->clipper);
    s->clipper = (FakeClipper *)cl;
    if (cl) cl->lpVtbl->AddRef(cl);
    return DD_OK;
}

static HRESULT WINAPI surf_SetColorKey(IDirectDrawSurface2 *This, DWORD flags, LPDDCOLORKEY ck)
{
    (void)This; (void)flags; (void)ck;
    return DD_OK;
}

static HRESULT WINAPI surf_SetOverlayPosition(IDirectDrawSurface2 *This, LONG x, LONG y)
{
    (void)This; (void)x; (void)y;
    return DDERR_UNSUPPORTED;
}

static HRESULT WINAPI surf_SetPalette(IDirectDrawSurface2 *This, LPDIRECTDRAWPALETTE pal)
{
    FakeSurface *s = (FakeSurface *)This;
    if (s->palette) s->palette->lpVtbl->Release((IDirectDrawPalette *)s->palette);
    s->palette = (FakePalette *)pal;
    if (pal) pal->lpVtbl->AddRef(pal);
    if (s->backbuffer)
        surf_SetPalette((IDirectDrawSurface2 *)s->backbuffer, pal);
    return DD_OK;
}

static HRESULT WINAPI surf_Unlock(IDirectDrawSurface2 *This, LPVOID ptr)
{
    (void)ptr;
    FakeSurface *s = (FakeSurface *)This;
    if (s->is_primary)
        present_surface(s);
    return DD_OK;
}

static HRESULT WINAPI surf_UpdateOverlay(IDirectDrawSurface2 *This, LPRECT a, LPDIRECTDRAWSURFACE2 b,
                                         LPRECT c, DWORD d, LPDDOVERLAYFX e)
{
    (void)This; (void)a; (void)b; (void)c; (void)d; (void)e;
    return DDERR_UNSUPPORTED;
}

static HRESULT WINAPI surf_UpdateOverlayDisplay(IDirectDrawSurface2 *This, DWORD flags)
{
    (void)This; (void)flags;
    return DDERR_UNSUPPORTED;
}

static HRESULT WINAPI surf_UpdateOverlayZOrder(IDirectDrawSurface2 *This, DWORD flags, LPDIRECTDRAWSURFACE2 ref)
{
    (void)This; (void)flags; (void)ref;
    return DDERR_UNSUPPORTED;
}

static HRESULT WINAPI surf_GetDDInterface(IDirectDrawSurface2 *This, LPVOID *dd)
{
    (void)This;
    if (!dd) return DDERR_INVALIDPARAMS;
    *dd = NULL;
    return DDERR_UNSUPPORTED;
}

static HRESULT WINAPI surf_PageLock(IDirectDrawSurface2 *This, DWORD flags)
{
    (void)This; (void)flags;
    return DD_OK;
}

static HRESULT WINAPI surf_PageUnlock(IDirectDrawSurface2 *This, DWORD flags)
{
    (void)This; (void)flags;
    return DD_OK;
}

static HRESULT WINAPI surf_SetSurfaceDesc(IDirectDrawSurface3 *This, LPDDSURFACEDESC desc, DWORD flags)
{
    (void)This; (void)desc; (void)flags;
    return DD_OK;
}

static const IDirectDrawSurface3Vtbl g_surf_vtbl = {
    (void *)surf_QueryInterface, (void *)surf_AddRef, (void *)surf_Release,
    (void *)surf_AddAttachedSurface, (void *)surf_AddOverlayDirtyRect, (void *)surf_Blt, (void *)surf_BltBatch, (void *)surf_BltFast,
    (void *)surf_DeleteAttachedSurface, (void *)surf_EnumAttachedSurfaces, (void *)surf_EnumOverlayZOrders,
    (void *)surf_Flip, (void *)surf_GetAttachedSurface, (void *)surf_GetBltStatus, (void *)surf_GetCaps, (void *)surf_GetClipper,
    (void *)surf_GetColorKey, (void *)surf_GetDC, (void *)surf_GetFlipStatus, (void *)surf_GetOverlayPosition,
    (void *)surf_GetPalette, (void *)surf_GetPixelFormat, (void *)surf_GetSurfaceDesc, (void *)surf_Initialize,
    (void *)surf_IsLost, (void *)surf_Lock, (void *)surf_ReleaseDC, (void *)surf_Restore,
    (void *)surf_SetClipper, (void *)surf_SetColorKey, (void *)surf_SetOverlayPosition, (void *)surf_SetPalette,
    (void *)surf_Unlock, (void *)surf_UpdateOverlay, (void *)surf_UpdateOverlayDisplay, (void *)surf_UpdateOverlayZOrder,
    (void *)surf_GetDDInterface, (void *)surf_PageLock, (void *)surf_PageUnlock,
    surf_SetSurfaceDesc
};

/* ==================== Общая реализация IDirectDraw / IDirectDraw2 ==================== */

static void dd_release_state(FakeDDState *st)
{
    if (InterlockedDecrement(&st->ref) == 0) {
        if (g_active_dd == st) {
            EnterCriticalSection(&st->cs);
            walk3d_free_bg_buffers_locked();
            LeaveCriticalSection(&st->cs);
            g_active_dd = NULL;
        }
        DeleteCriticalSection(&st->cs);
        HeapFree(GetProcessHeap(), 0, st->conv_buf);
        HeapFree(GetProcessHeap(), 0, st);
    }
}

static HRESULT dd_qi_common(FakeDDState *st, REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IDirectDraw)) {
        FakeDD1 *d = (FakeDD1 *)HeapAlloc(GetProcessHeap(), 0, sizeof(FakeDD1));
        d->lpVtbl = &g_dd1_vtbl;
        d->ref = 1;
        d->st = st;
        InterlockedIncrement(&st->ref);
        *ppv = d;
        return S_OK;
    }
    if (IsEqualGUID(riid, &IID_IDirectDraw2)) {
        FakeDD2 *d = (FakeDD2 *)HeapAlloc(GetProcessHeap(), 0, sizeof(FakeDD2));
        d->lpVtbl = &g_dd2_vtbl;
        d->ref = 1;
        d->st = st;
        InterlockedIncrement(&st->ref);
        *ppv = d;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static HRESULT WINAPI dd1_QueryInterface(IDirectDraw *This, REFIID riid, void **ppv)
{
    return dd_qi_common(((FakeDD1 *)This)->st, riid, ppv);
}

static ULONG WINAPI dd1_AddRef(IDirectDraw *This)
{
    return (ULONG)InterlockedIncrement(&((FakeDD1 *)This)->ref);
}

static ULONG WINAPI dd1_Release(IDirectDraw *This)
{
    FakeDD1 *d = (FakeDD1 *)This;
    LONG r = InterlockedDecrement(&d->ref);
    if (r == 0) {
        dd_release_state(d->st);
        HeapFree(GetProcessHeap(), 0, d);
    }
    return (ULONG)r;
}

static HRESULT WINAPI dd2_QueryInterface(IDirectDraw2 *This, REFIID riid, void **ppv)
{
    return dd_qi_common(((FakeDD2 *)This)->st, riid, ppv);
}

static ULONG WINAPI dd2_AddRef(IDirectDraw2 *This)
{
    return (ULONG)InterlockedIncrement(&((FakeDD2 *)This)->ref);
}

static ULONG WINAPI dd2_Release(IDirectDraw2 *This)
{
    FakeDD2 *d = (FakeDD2 *)This;
    LONG r = InterlockedDecrement(&d->ref);
    if (r == 0) {
        dd_release_state(d->st);
        HeapFree(GetProcessHeap(), 0, d);
    }
    return (ULONG)r;
}

static HRESULT WINAPI dd_Compact(IDirectDraw *This) { (void)This; return DD_OK; }

static HRESULT WINAPI dd_CreateClipper(IDirectDraw *This, DWORD flags, LPDIRECTDRAWCLIPPER *out, IUnknown *unk)
{
    (void)flags; (void)unk;
    if (!out) return DDERR_INVALIDPARAMS;
    FakeClipper *c = (FakeClipper *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(FakeClipper));
    c->lpVtbl = &g_clip_vtbl;
    c->ref = 1;
    c->st = ((FakeDD1 *)This)->st;
    *out = (LPDIRECTDRAWCLIPPER)c;
    return DD_OK;
}

static HRESULT WINAPI dd_CreatePalette(IDirectDraw *This, DWORD caps, LPPALETTEENTRY entries,
                                       LPDIRECTDRAWPALETTE *out, IUnknown *unk)
{
    (void)This; (void)unk;
    if (!out || !entries) return DDERR_INVALIDPARAMS;
    FakePalette *p = (FakePalette *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(FakePalette));
    p->lpVtbl = &g_pal_vtbl;
    p->ref = 1;
    p->caps = caps;
    memcpy(p->entries, entries, 256 * sizeof(PALETTEENTRY));
    *out = (LPDIRECTDRAWPALETTE)p;
    return DD_OK;
}

static HRESULT WINAPI dd_CreateSurface(IDirectDraw *This, LPDDSURFACEDESC desc,
                                       LPDIRECTDRAWSURFACE *out, IUnknown *unk)
{
    (void)unk;
    FakeDDState *st = ((FakeDD1 *)This)->st;
    if (!desc || !out) return DDERR_INVALIDPARAMS;

    BOOL is_primary = (desc->ddsCaps.dwCaps & DDSCAPS_PRIMARYSURFACE) != 0;
    DWORD w = (desc->dwFlags & DDSD_WIDTH) ? desc->dwWidth : st->width;
    DWORD h = (desc->dwFlags & DDSD_HEIGHT) ? desc->dwHeight : st->height;
    DWORD bpp = (desc->dwFlags & DDSD_PIXELFORMAT) ? desc->ddpfPixelFormat.dwRGBBitCount : st->bpp;
    if (w == 0) w = 640;
    if (h == 0) h = 480;
    if (bpp == 0) bpp = 16;
    if (is_primary && w == 640 && h == 480)
        w = WIDE_MAX_W;

    FakeSurface *surf = create_surface_obj(st, w, h, bpp, desc->ddsCaps.dwCaps, is_primary);
    if (!surf) return DDERR_OUTOFMEMORY;

    if (is_primary) {
        st->primary = surf;
        if ((desc->ddsCaps.dwCaps & DDSCAPS_FLIP) && (desc->dwFlags & DDSD_BACKBUFFERCOUNT) &&
            desc->dwBackBufferCount > 0) {
            surf->backbuffer = create_surface_obj(st, w, h, bpp,
                                                  DDSCAPS_BACKBUFFER | DDSCAPS_OFFSCREENPLAIN, FALSE);
        }
    }
    *out = (LPDIRECTDRAWSURFACE)surf;
    return DD_OK;
}

static HRESULT WINAPI dd_DuplicateSurface(IDirectDraw *This, LPDIRECTDRAWSURFACE src, LPDIRECTDRAWSURFACE *dst)
{
    (void)This; (void)src; (void)dst;
    return DDERR_UNSUPPORTED;
}

static HRESULT WINAPI dd_EnumDisplayModes(IDirectDraw *This, DWORD flags, LPDDSURFACEDESC filter,
                                          LPVOID ctx, LPDDENUMMODESCALLBACK cb)
{
    (void)This; (void)flags; (void)filter;
    if (!cb) return DDERR_INVALIDPARAMS;
    static const DWORD modes[][3] = {
        { 320, 240, 8 }, { 640, 480, 8 }, { 640, 480, 16 }, { 640, 480, 32 },
        { 800, 600, 8 }, { 800, 600, 16 }, { 800, 600, 32 }
    };
    for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
        DDSURFACEDESC d = {0};
        d.dwSize = sizeof(DDSURFACEDESC);
        d.dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PITCH | DDSD_PIXELFORMAT;
        d.dwWidth = modes[i][0];
        d.dwHeight = modes[i][1];
        d.lPitch = (LONG)(modes[i][0] * (modes[i][2] / 8));
        fill_pixel_format(&d.ddpfPixelFormat, modes[i][2]);
        if (cb(&d, ctx) == DDENUMRET_CANCEL)
            break;
    }
    return DD_OK;
}

static HRESULT WINAPI dd_EnumSurfaces(IDirectDraw *This, DWORD a, LPDDSURFACEDESC b, LPVOID c, LPDDENUMSURFACESCALLBACK d)
{
    (void)This; (void)a; (void)b; (void)c; (void)d;
    return DD_OK;
}

static HRESULT WINAPI dd_FlipToGDISurface(IDirectDraw *This)
{
    FakeDDState *st = ((FakeDD1 *)This)->st;
    if (st->primary)
        present_surface(st->primary);
    return DD_OK;
}

static HRESULT WINAPI dd_GetCaps(IDirectDraw *This, LPDDCAPS hal, LPDDCAPS hel)
{
    (void)This;
    if (hal && hal->dwSize >= sizeof(DWORD)) {
        DWORD sz = hal->dwSize;
        ZeroMemory(hal, sz);
        hal->dwSize = sz;
        hal->dwCaps = DDCAPS_BLT | DDCAPS_PALETTE | DDCAPS_GDI;
        hal->dwVidMemTotal = 64u * 1024u * 1024u;
        hal->dwVidMemFree = 64u * 1024u * 1024u;
    }
    if (hel && hel->dwSize >= sizeof(DWORD)) {
        DWORD sz = hel->dwSize;
        ZeroMemory(hel, sz);
        hel->dwSize = sz;
        hel->dwCaps = DDCAPS_BLT | DDCAPS_PALETTE | DDCAPS_GDI;
    }
    return DD_OK;
}

static HRESULT WINAPI dd_GetDisplayMode(IDirectDraw *This, LPDDSURFACEDESC desc)
{
    FakeDDState *st = ((FakeDD1 *)This)->st;
    if (!desc || desc->dwSize < sizeof(DDSURFACEDESC)) return DDERR_INVALIDPARAMS;
    ZeroMemory(desc, sizeof(DDSURFACEDESC));
    desc->dwSize = sizeof(DDSURFACEDESC);
    desc->dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PITCH | DDSD_PIXELFORMAT;
    desc->dwWidth = st->width;
    desc->dwHeight = st->height;
    desc->lPitch = (LONG)(st->width * (st->bpp / 8));
    fill_pixel_format(&desc->ddpfPixelFormat, st->bpp);
    return DD_OK;
}

static HRESULT WINAPI dd_GetFourCCCodes(IDirectDraw *This, LPDWORD cnt, LPDWORD codes)
{
    (void)This; (void)codes;
    if (cnt) *cnt = 0;
    return DD_OK;
}

static HRESULT WINAPI dd_GetGDISurface(IDirectDraw *This, LPDIRECTDRAWSURFACE *out)
{
    FakeDDState *st = ((FakeDD1 *)This)->st;
    if (!out) return DDERR_INVALIDPARAMS;
    *out = (LPDIRECTDRAWSURFACE)st->primary;
    if (st->primary) st->primary->lpVtbl->AddRef((IDirectDrawSurface3 *)st->primary);
    return st->primary ? DD_OK : DDERR_NOTFOUND;
}

static HRESULT WINAPI dd_GetMonitorFrequency(IDirectDraw *This, LPDWORD freq)
{
    (void)This;
    if (freq) *freq = 60;
    return DD_OK;
}

static HRESULT WINAPI dd_GetScanLine(IDirectDraw *This, LPDWORD line)
{
    (void)This;
    if (line) *line = 0;
    return DD_OK;
}

static HRESULT WINAPI dd_GetVerticalBlankStatus(IDirectDraw *This, LPBOOL vblank)
{
    (void)This;
    if (vblank) *vblank = TRUE;
    return DD_OK;
}

static HRESULT WINAPI dd_Initialize(IDirectDraw *This, GUID *guid)
{
    (void)This; (void)guid;
    return DDERR_ALREADYINITIALIZED;
}

static HRESULT WINAPI dd_RestoreDisplayMode(IDirectDraw *This)
{
    (void)This;
    return DD_OK;
}

static HRESULT WINAPI dd_SetCooperativeLevel(IDirectDraw *This, HWND hwnd, DWORD flags)
{
    FakeDDState *st = ((FakeDD1 *)This)->st;
    st->hwnd = hwnd;
    st->coop_flags = flags;
    g_active_dd = st;
    cursor_fix_attach(hwnd, st->width, st->height);
    if (hwnd && st->width && st->height)
        video_config_apply(hwnd);
    return DD_OK;
}

static HRESULT WINAPI dd1_SetDisplayMode(IDirectDraw *This, DWORD w, DWORD h, DWORD bpp)
{
    FakeDDState *st = ((FakeDD1 *)This)->st;
    st->width = w;
    st->height = h;
    st->bpp = bpp;
    cursor_fix_attach(st->hwnd, w, h);
    video_config_apply(st->hwnd);
    return DD_OK;
}

static HRESULT WINAPI dd2_SetDisplayMode(IDirectDraw2 *This, DWORD w, DWORD h, DWORD bpp, DWORD hz, DWORD flags)
{
    (void)hz; (void)flags;
    FakeDDState *st = ((FakeDD2 *)This)->st;
    st->width = w;
    st->height = h;
    st->bpp = bpp;
    cursor_fix_attach(st->hwnd, w, h);
    video_config_apply(st->hwnd);
    return DD_OK;
}

static HRESULT WINAPI dd_WaitForVerticalBlank(IDirectDraw *This, DWORD flags, HANDLE evt)
{
    (void)This; (void)flags; (void)evt;
    return DD_OK;
}

static HRESULT WINAPI dd2_GetAvailableVidMem(IDirectDraw2 *This, LPDDSCAPS caps, LPDWORD total, LPDWORD free_mem)
{
    (void)This; (void)caps;
    if (total) *total = 64u * 1024u * 1024u;
    if (free_mem) *free_mem = 64u * 1024u * 1024u;
    return DD_OK;
}

static const IDirectDrawVtbl g_dd1_vtbl = {
    dd1_QueryInterface, dd1_AddRef, dd1_Release,
    dd_Compact, dd_CreateClipper, dd_CreatePalette, dd_CreateSurface,
    dd_DuplicateSurface, dd_EnumDisplayModes, dd_EnumSurfaces,
    dd_FlipToGDISurface, dd_GetCaps, dd_GetDisplayMode, dd_GetFourCCCodes,
    dd_GetGDISurface, dd_GetMonitorFrequency, dd_GetScanLine,
    dd_GetVerticalBlankStatus, dd_Initialize, dd_RestoreDisplayMode,
    dd_SetCooperativeLevel, dd1_SetDisplayMode, dd_WaitForVerticalBlank
};

static const IDirectDraw2Vtbl g_dd2_vtbl = {
    dd2_QueryInterface, dd2_AddRef, dd2_Release,
    (void *)dd_Compact, (void *)dd_CreateClipper, (void *)dd_CreatePalette, (void *)dd_CreateSurface,
    (void *)dd_DuplicateSurface, (void *)dd_EnumDisplayModes, (void *)dd_EnumSurfaces,
    (void *)dd_FlipToGDISurface, (void *)dd_GetCaps, (void *)dd_GetDisplayMode, (void *)dd_GetFourCCCodes,
    (void *)dd_GetGDISurface, (void *)dd_GetMonitorFrequency, (void *)dd_GetScanLine,
    (void *)dd_GetVerticalBlankStatus, (void *)dd_Initialize, (void *)dd_RestoreDisplayMode,
    (void *)dd_SetCooperativeLevel, dd2_SetDisplayMode, (void *)dd_WaitForVerticalBlank,
    dd2_GetAvailableVidMem
};

/* ==================== Экспортируемые точки входа ==================== */

HRESULT WINAPI DirectDrawCreate(GUID *lpGUID, LPDIRECTDRAW *lplpDD, IUnknown *pUnkOuter)
{
    (void)lpGUID;
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    if (!lplpDD) return DDERR_INVALIDPARAMS;
    winmm_fallback_ensure();
    winmm_fallback_post_loader_init();
    game_ver_init();
    compat_fix_check_and_prompt();
    crash_diag_init();
    ngi_fade_fix_init();
    video_config_init();
    settings_menu_install_hook();
    autosave_install_hooks();
    difficulty_init();
    gameplay_fixes_init();
    controls_config_init();
    energy_wheel_init();
    cockpit_16x9_init();

    FakeDDState *st = (FakeDDState *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(FakeDDState));
    FakeDD1 *dd1 = (FakeDD1 *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(FakeDD1));
    if (!st || !dd1) {
        HeapFree(GetProcessHeap(), 0, st);
        HeapFree(GetProcessHeap(), 0, dd1);
        return DDERR_OUTOFMEMORY;
    }
    st->ref = 1;
    st->width = 640;
    st->height = 480;
    st->bpp = 16;
    InitializeCriticalSection(&st->cs);
    g_active_dd = st;

    dd1->lpVtbl = &g_dd1_vtbl;
    dd1->ref = 1;
    dd1->st = st;
    *lplpDD = (LPDIRECTDRAW)dd1;
    return DD_OK;
}

HRESULT WINAPI DirectDrawEnumerateA(LPDDENUMCALLBACKA lpCallback, LPVOID lpContext)
{
    if (!lpCallback) return DDERR_INVALIDPARAMS;
    lpCallback(NULL, "display", "Parkan Win11 Software DirectDraw", lpContext);
    return DD_OK;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
        if (GetEnvironmentVariableW(L"PARKAN_RESTART_PID", NULL, 0) == 0)
            winmm_fallback_ensure();
    } else if (reason == DLL_PROCESS_DETACH) {
        if (reserved == NULL) {
            frame_interp_shutdown();
            ngi_d3d9_shutdown();
        }
        difficulty_shutdown();
        video_config_shutdown();
        if (reserved == NULL)
            winmm_fallback_shutdown();
    }
    return TRUE;
}
