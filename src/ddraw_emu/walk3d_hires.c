/*
 * Нативный 3D-рендеринг пешего режима (WALK3D.DLL) в целевом разрешении из настроек
 * (до 3840x2160) без изменения размеров и внешнего вида статичного/динамического HUD
 * (шлем, углы визора, шкалы без шлема, прицел, бинокль, терминалы и меню).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "walk3d_hires.h"
#include "walk3d_16x9.h"
#include "space_hires.h"
#include "video_config.h"
#include "ngi_d3d9.h"
#include "ngi_3d_bridge.h"
#include "frame_interp.h"
#include "game_ver.h"

extern HWND ddraw_emu_get_hwnd(void);

/* RVAs WALK3D.DLL */
#define W3D_RVA_HELMET_MODE          WR(0x03B2B4u)
#define W3D_RVA_VRT_3D               WR(0x11F85Cu)
#define W3D_RVA_IAT_VRTPUTSHADEDNGB  WR(0x166444u)
#define W3D_RVA_IAT_N3DCLEARBUFFERS  WR(0x16647Cu)
#define W3D_RVA_IAT_VRTLINE            WR(0x1664ACu)
#define W3D_RVA_IAT_N3DPRIMITIVE       WR(0x1664B4u)
#define W3D_RVA_IAT_RSLOADMULTITEXTURE WR(0x1664BCu)
#define W3D_RVA_RET_WATER_RECT_1       WR(0x01C872u)
#define W3D_RVA_RET_WATER_RECT_2       WR(0x01C8BFu)

/* RVAs для интерполяции снарядов, лифтов и дверей (WALK3D.DLL Dec97 + Nov97 через WR) */
#define W3D_RVA_PROJ_TYPE_MAX_OFF      WR(0x03A084u)
#define W3D_RVA_WALLS_PTR              WR(0x0678F0u)
#define W3D_RVA_FLOORS_PTR             WR(0x0678F8u)
#define W3D_RVA_VERTS_PTR              WR(0x078F70u)
#define W3D_RVA_CUR_ZONE               WR(0x1639ACu)
#define W3D_RVA_WALL_COUNT             WR(0x163B30u)
#define W3D_RVA_FN_RENDER_OBJ          WR(0x008E50u)
#define W3D_RVA_CALL_RENDER_OBJ_1      WR(0x01C47Cu)
#define W3D_RVA_CALL_RENDER_OBJ_2      WR(0x01C673u)
#define W3D_RVA_FN_RENDER_WALL         WR(0x024500u)
#define W3D_RVA_FN_RENDER_FLOOR        WR(0x0248D0u)
#define W3D_RVA_CALL_DOOR_WALL_1       WR(0x026AFAu)
#define W3D_RVA_CALL_DOOR_WALL_2       WR(0x026C18u)
#define W3D_RVA_CALL_ELEV_FLOOR_1      WR(0x027390u)
#define W3D_RVA_CALL_ELEV_FLOOR_2      WR(0x0273BDu)
#define W3D_RVA_CALL_ELEV_WALL_1       WR(0x027430u)
#define W3D_RVA_CALL_ELEV_FLOOR_3      WR(0x0274BCu)
#define W3D_RVA_CALL_ELEV_FLOOR_4      WR(0x0274E9u)
#define W3D_RVA_CALL_ELEV_WALL_2       WR(0x02755Cu)
#define W3D_MAX_LEVEL_VERTS            10000
#define W3D_MAX_LEVEL_WALLS            5000

#define HIRES_MAX_W                  4096
#define HIRES_MAX_H                  2160
#define NGB_OPQ_CACHE_MAX            36
#define NGB_OPQ_POOL_BYTES           (192 * 1024)

/* Типы функций NGI32 */
typedef void *(__stdcall *FnVrtBind)(HDC hdc, int x, int y, int w, int h, int flags);
typedef void  (__stdcall *FnVrtUnbind)(void *vrt);
typedef void  (__stdcall *FnVrtSetCameraParam)(void *vrt, void *cam);
typedef void  (__stdcall *FnVrtSetBuffer)(void *vrt, int mode);
typedef void  (__stdcall *FnVrtSetClipRect)(void *vrt, int x0, int y0, int x1, int y1);
typedef void  (__stdcall *FnVrtLine)(void *vrt, int color, DWORD pattern, int x0, int y0, int x1, int y1);
typedef void  (__stdcall *FnVrtPutNgb)(void *vrt, void *ngb);
typedef int   (__stdcall *FnVrtRectangle)(void *vrt, int color, int x0, int y0, int x1, int y1);
typedef void  (__stdcall *FnVrtSetRasterMode)(void *vrt, int mode);
typedef void  (__stdcall *FnVrtPutShadedNgb)(void *vrt, void *ngb);
typedef const BYTE *(__stdcall *FnNgiGetPalette)(void);
typedef void  (__stdcall *FnN3dClearBuffers)(void *vrt, int color, uint32_t z_bits, int flags);
typedef void  (__stdcall *FnN3dPrimitive)(void *vrt, void *verts, int nverts, int arg3,
                                          void *material, int flags);
typedef int   (__stdcall *FnN3dSetSpanNum)(void *vrt, int count);
typedef int   (__stdcall *FnRsLoadMultiTexture)(void *lib, uint32_t *tex_ids,
                                                void *out_tex_array, int count);

/* Прямые экспорты NGI32 */
static FnVrtBind         ngi_vrtBind           = NULL;
static FnVrtUnbind       ngi_vrtUnbind         = NULL;
static FnVrtSetCameraParam ngi_vrtSetCameraParam = NULL;
static FnVrtSetBuffer    ngi_vrtSetBuffer      = NULL;
static FnVrtSetClipRect  ngi_vrtSetClipRect    = NULL;
static FnVrtPutNgb       ngi_vrtPutNgb         = NULL;
static FnVrtRectangle    ngi_vrtRectangle      = NULL;
static FnVrtSetRasterMode ngi_vrtSetRasterMode = NULL;
static FnNgiGetPalette   ngi_ngiGetPalette     = NULL;
static FnN3dClearBuffers ngi_n3dClearBuffers   = NULL;
static FnN3dSetSpanNum   ngi_n3dSetSpanNum     = NULL;
static BOOL              g_ngi_resolved        = FALSE;

/* Оригинальные слоты IAT WALK3D.DLL */
static FnN3dPrimitive       real_w3d_n3dPrimitive       = NULL;
static FnN3dClearBuffers    real_w3d_n3dClearBuffers    = NULL;
static FnVrtLine            real_w3d_vrtLine            = NULL;
static FnVrtPutShadedNgb    real_w3d_vrtPutShadedNgb    = NULL;
static FnRsLoadMultiTexture real_w3d_rsLoadMultiTexture = NULL;

typedef void (__cdecl   *FnW3dRenderObj)(void *obj);
typedef void (__stdcall *FnW3dRenderElevFloor)(int face_idx, int use_lm, int flags);
typedef void (__stdcall *FnW3dRenderElevWall)(void *vrt, int wall_idx, int use_lm, int flags);
typedef void (__stdcall *FnW3dRenderFloorJul97)(int face_idx, int flags);
typedef void (__stdcall *FnW3dRenderWallJul97)(void *vrt, int wall_idx, int flags);

static FnW3dRenderObj       real_w3d_render_obj         = NULL;
static FnW3dRenderElevFloor real_w3d_render_elev_floor  = NULL;
static FnW3dRenderElevWall  real_w3d_render_elev_wall   = NULL;
static FnW3dRenderElevWall  real_w3d_render_door_wall   = NULL;
static FnW3dRenderFloorJul97 real_w3d_render_elev_floor_jul97 = NULL;
static FnW3dRenderWallJul97  real_w3d_render_elev_wall_jul97  = NULL;
static FnW3dRenderWallJul97  real_w3d_render_door_wall_jul97  = NULL;

static CRITICAL_SECTION  g_w3d_cs;
static BOOL              g_cs_init             = FALSE;
static BOOL              g_w3d_active          = FALSE;
static uintptr_t         g_wbase               = 0;

/* Состояние hi-res буфера и синхронизации камеры */
static void             *g_w3d_vrt_hi          = NULL;
static int               g_hi_w                = 0;
static int               g_hi_h                = 0;
static int               g_hi_lo_w             = 640;
static int               g_cam_vx0             = -1;
static int               g_cam_vy0             = -1;
static int               g_cam_vx1             = -1;
static int               g_cam_vy1             = -1;
static int               g_cam_lo_w            = -1;
static float             g_cam_cx              = -1.0f;
static float             g_cam_cy              = -1.0f;
static float             g_cam_near            = -1.0f;
static float             g_cam_far             = -1.0f;
static float             g_cam_focal           = -1.0f;
static BOOL              g_frame_prepared      = FALSE;
static BOOL              g_frame_dirty         = FALSE;

/* Снимок готового hi-res кадра и буфер вьюпорта */
static BYTE             *g_hi_pixels_snap      = NULL;
static size_t            g_hi_snap_cap         = 0;
static DWORD            *g_hi_out_bgra         = NULL;
static size_t            g_hi_out_cap          = 0;
static uint16_t         *g_x_lo_lut            = NULL;
static uint16_t         *g_x_hi0_lut           = NULL;
static uint16_t         *g_x_hi1_lut           = NULL;
static int               g_lo_lut_out_w        = 0;
static int               g_lo_lut_lo_w         = 0;
static int               g_hi_lut_out_w        = 0;
static int               g_hi_lut_hi_w         = 0;
static BOOL              g_hi_has_frame        = FALSE;
static int               g_hi_snap_w           = 0;
static int               g_hi_snap_h           = 0;
static int               g_hi_snap_lo_w        = 0;
static BOOL              g_gpu_has_frame       = FALSE;
static BOOL              g_gpu_frame_dirty     = FALSE;
static int               g_gpu_w               = 0;
static int               g_gpu_h               = 0;
static int               g_gpu_lo_w            = 640;
static DWORD             g_gpu_ui_argb[WIDE_MAX_W * 480];

/* Маска 480p (1120x480): 0=непрозрачный HUD/шлем/меню, 1=hi-res 3D, 2=полупрозрачный оверлей (бинокль).
 * g_hud_mask_draw собирается в течение кадра и атомарно публикуется в g_hud_mask при vrtFlush(vrt_3d),
 * чтобы последующий n3dClearBuffers (и меню паузы/ресайз) не стирали маску углов шлема и прицела. */
static BYTE              g_hud_mask[WIDE_MAX_W * 480];
static BYTE              g_hud_mask_draw[WIDE_MAX_W * 480];
static BYTE              g_diff_snap[WIDE_MAX_W * 480];

/* Замороженная палитра и зона меню при паузе в Walk3D */
static BOOL              g_pause_overlay       = FALSE;
static DWORD             g_frozen_pal[256];
static RECT              g_pause_rc            = { 0, 0, 0, 0 };

/* Снимки вершин и UV стен уровня (для дельт лифтов и дверей) и текущая дельта примитива */
static float             g_w3d_vtx_prev[W3D_MAX_LEVEL_VERTS][3];
static float             g_w3d_vtx_curr[W3D_MAX_LEVEL_VERTS][3];
static const void       *g_w3d_vtx_last_ptr    = NULL;
static int               g_w3d_vtx_last_zone   = -9999;
static BOOL              g_w3d_vtx_has_prev    = FALSE;
static BOOL              g_w3d_vtx_has_curr    = FALSE;
static BOOL              g_w3d_vtx_snapped_frame = FALSE;
static float             g_w3d_wall_uv_prev[W3D_MAX_LEVEL_WALLS][8];
static float             g_w3d_wall_uv_curr[W3D_MAX_LEVEL_WALLS][8];
static const void       *g_w3d_wall_last_ptr   = NULL;
static int               g_w3d_wall_last_cnt   = 0;
static BOOL              g_w3d_wall_uv_has_prev = FALSE;
static BOOL              g_w3d_wall_uv_has_curr = FALSE;
static float             g_w3d_cur_delta[3]    = { 0.0f, 0.0f, 0.0f };
static BOOL              g_w3d_has_cur_delta   = FALSE;
static FiW3dVertDeltas   g_w3d_cur_vdeltas;
static BOOL              g_w3d_has_cur_vdeltas = FALSE;

/* Кэш точных масок непрозрачности NGB-спрайтов, рисуемых поверх vrt_3d (углы c1..c4, шкалы) */
typedef struct {
    void       *ngb;
    int         rw, rh;
    const BYTE *opq;
} NgbOpqEntry;

static NgbOpqEntry       g_ngb_cache[NGB_OPQ_CACHE_MAX];
static int               g_ngb_cache_cnt       = 0;
static BYTE              g_ngb_pool[NGB_OPQ_POOL_BYTES];
static size_t            g_ngb_pool_used       = 0;
static BYTE              g_ngb_tmp_p0[640 * 280];
static BYTE              g_ngb_tmp_pff[640 * 280];

static BOOL is_committed(const void *ptr)
{
    MEMORY_BASIC_INFORMATION mbi;
    return ptr && VirtualQuery(ptr, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT;
}

static BOOL is_writable(const void *ptr)
{
    MEMORY_BASIC_INFORMATION mbi;
    return ptr && VirtualQuery(ptr, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
           (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY |
                           PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}

static BOOL is_w3d_force_max_lod(void)
{
    VideoConfig cfg;
    video_config_get(&cfg);
    return !(cfg.width == 640u && cfg.height == 480u);
}

static void ensure_cs_init(void)
{
    if (!g_cs_init) {
        InitializeCriticalSection(&g_w3d_cs);
        g_cs_init = TRUE;
    }
}

static void *get_w3d_vrt3d(void)
{
    if (!g_wbase || !is_committed((const void *)(g_wbase + W3D_RVA_VRT_3D)))
        return NULL;
    return *(void *const volatile *)(g_wbase + W3D_RVA_VRT_3D);
}

static int get_w3d_helmet_mode(void)
{
    if (!g_wbase || !is_committed((const void *)(g_wbase + W3D_RVA_HELMET_MODE)))
        return 0;
    return *(const volatile int *)(g_wbase + W3D_RVA_HELMET_MODE);
}

static BOOL resolve_ngi32_exports(void)
{
    if (g_ngi_resolved)
        return ngi_vrtBind != NULL;

    HMODULE ngi = GetModuleHandleA("ngi32.dll");
    if (!ngi)
        return FALSE;

    ngi_vrtBind           = (FnVrtBind)          GetProcAddress(ngi, "vrtBind");
    ngi_vrtUnbind         = (FnVrtUnbind)        GetProcAddress(ngi, "vrtUnbind");
    ngi_vrtSetCameraParam = (FnVrtSetCameraParam)GetProcAddress(ngi, "vrtSetCameraParam");
    ngi_vrtSetBuffer      = (FnVrtSetBuffer)     GetProcAddress(ngi, "vrtSetBuffer");
    ngi_vrtSetClipRect    = (FnVrtSetClipRect)   GetProcAddress(ngi, "vrtSetClipRect");
    ngi_vrtPutNgb         = (FnVrtPutNgb)        GetProcAddress(ngi, "vrtPutNgb");
    ngi_vrtRectangle      = (FnVrtRectangle)     GetProcAddress(ngi, "vrtRectangle");
    ngi_vrtSetRasterMode  = (FnVrtSetRasterMode) GetProcAddress(ngi, "vrtSetRasterMode");
    ngi_ngiGetPalette     = (FnNgiGetPalette)    GetProcAddress(ngi, "ngiGetPalette");
    ngi_n3dClearBuffers   = (FnN3dClearBuffers)  GetProcAddress(ngi, "n3dClearBuffers");
    ngi_n3dSetSpanNum     = (FnN3dSetSpanNum)    GetProcAddress(ngi, "n3dSetSpanNum");

    g_ngi_resolved = TRUE;
    return ngi_vrtBind && ngi_vrtUnbind && ngi_vrtSetCameraParam &&
           ngi_vrtSetBuffer && ngi_vrtSetClipRect && ngi_vrtPutNgb &&
           ngi_vrtRectangle && ngi_vrtSetRasterMode && ngi_ngiGetPalette &&
           ngi_n3dClearBuffers && ngi_n3dSetSpanNum;
}

static BOOL get_target_hires_size_ex(int *out_w, int *out_h, int *out_lo_w, BOOL allow_classic_1x)
{
    VideoConfig cfg;
    video_config_get(&cfg);
    if (game_is_ngi32_jun97() && cfg.renderer != VIDEO_RENDERER_D3D9)
        return FALSE;
    int lo_w = walk3d_16x9_get_surface_w();

    int num = 4, den = 3;
    if (cfg.aspect == VIDEO_ASPECT_16_9) {
        num = 16;
        den = 9;
    } else if (cfg.aspect == VIDEO_ASPECT_21_9) {
        num = 21;
        den = 9;
    }

    int cw = (int)cfg.width;
    int ch = (int)cfg.height;
    int w, h;
    if ((LONGLONG)cw * den >= (LONGLONG)ch * num) {
        h = ch;
        w = MulDiv(ch, num, den);
        if (w > cw) w = cw;
    } else {
        w = cw;
        h = MulDiv(cw, den, num);
        if (h > ch) h = ch;
    }

    w &= ~3;
    if (w > HIRES_MAX_W) {
        h = MulDiv(h, HIRES_MAX_W, w);
        w = HIRES_MAX_W;
    }
    if (h > HIRES_MAX_H) {
        w = MulDiv(w, HIRES_MAX_H, h) & ~3;
        h = HIRES_MAX_H;
    }

    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
    if (out_lo_w) *out_lo_w = lo_w;
    return (w >= 640 && h >= 480 && (allow_classic_1x || w > lo_w || h > 480));
}

static BOOL get_target_hires_size(int *out_w, int *out_h, int *out_lo_w)
{
    return get_target_hires_size_ex(out_w, out_h, out_lo_w, FALSE);
}

static void destroy_vrt_hi_locked(void)
{
    if (g_w3d_vrt_hi && ngi_vrtUnbind)
        ngi_vrtUnbind(g_w3d_vrt_hi);
    g_w3d_vrt_hi = NULL;
    g_hi_w = 0;
    g_hi_h = 0;
    g_cam_vx0 = -1;
    g_cam_vy0 = -1;
    g_cam_vx1 = -1;
    g_cam_vy1 = -1;
    g_cam_lo_w = -1;
    g_cam_cx = -1.0f;
    g_cam_cy = -1.0f;
    g_cam_near = -1.0f;
    g_cam_far = -1.0f;
    g_cam_focal = -1.0f;
    g_frame_dirty = FALSE;
    g_hi_has_frame = FALSE;
    g_frame_prepared = FALSE;
}

static BOOL ensure_hi_snap_buf_locked(int w, int h)
{
    size_t px_count = (size_t)w * (size_t)h;
    if (!g_hi_pixels_snap || g_hi_snap_cap < px_count) {
        BYTE *nb = g_hi_pixels_snap
            ? (BYTE *)HeapReAlloc(GetProcessHeap(), 0, g_hi_pixels_snap, px_count)
            : (BYTE *)HeapAlloc(GetProcessHeap(), 0, px_count);
        if (!nb)
            return FALSE;
        g_hi_pixels_snap = nb;
        g_hi_snap_cap = px_count;
    }
    return TRUE;
}

static BOOL ensure_out_bgra_locked(int w, int h)
{
    size_t px_count = (size_t)w * (size_t)h;
    if (!g_hi_out_bgra || g_hi_out_cap < px_count) {
        DWORD *nb = g_hi_out_bgra
            ? (DWORD *)HeapReAlloc(GetProcessHeap(), 0, g_hi_out_bgra, px_count * sizeof(DWORD))
            : (DWORD *)HeapAlloc(GetProcessHeap(), 0, px_count * sizeof(DWORD));
        if (!nb)
            return FALSE;
        g_hi_out_bgra = nb;
        g_hi_out_cap = px_count;
    }
    return TRUE;
}

static BOOL ensure_u16_lut(uint16_t **plut, int count)
{
    uint16_t *nl = *plut
        ? (uint16_t *)HeapReAlloc(GetProcessHeap(), 0, *plut, (size_t)count * sizeof(uint16_t))
        : (uint16_t *)HeapAlloc(GetProcessHeap(), 0, (size_t)count * sizeof(uint16_t));
    if (!nl)
        return FALSE;
    *plut = nl;
    return TRUE;
}

static BOOL ensure_lo_x_lut_locked(int out_w, int lo_w)
{
    if (g_x_lo_lut && g_lo_lut_out_w == out_w && g_lo_lut_lo_w == lo_w)
        return TRUE;
    if ((!g_x_lo_lut || g_lo_lut_out_w < out_w) && !ensure_u16_lut(&g_x_lo_lut, out_w))
        return FALSE;
    for (int vx = 0; vx < out_w; ++vx) {
        int lx = (int)(((uint32_t)vx * (uint32_t)lo_w) / (uint32_t)out_w);
        if (lx >= lo_w) lx = lo_w - 1;
        g_x_lo_lut[vx] = (uint16_t)lx;
    }
    g_lo_lut_out_w = out_w;
    g_lo_lut_lo_w = lo_w;
    return TRUE;
}

static BOOL ensure_hi_x_lut_locked(int out_w, int hi_w)
{
    if (g_x_hi0_lut && g_x_hi1_lut && g_hi_lut_out_w == out_w && g_hi_lut_hi_w == hi_w)
        return TRUE;
    if ((!g_x_hi0_lut || g_hi_lut_out_w < out_w) && !ensure_u16_lut(&g_x_hi0_lut, out_w))
        return FALSE;
    if ((!g_x_hi1_lut || g_hi_lut_out_w < out_w) && !ensure_u16_lut(&g_x_hi1_lut, out_w))
        return FALSE;
    for (int vx = 0; vx < out_w; ++vx) {
        int hx0 = (int)(((uint32_t)vx * (uint32_t)hi_w) / (uint32_t)out_w);
        int hx1 = (int)(((uint32_t)(vx + 1) * (uint32_t)hi_w) / (uint32_t)out_w);
        if (hx0 >= hi_w) hx0 = hi_w - 1;
        if (hx1 <= hx0) hx1 = hx0 + 1;
        if (hx1 > hi_w) hx1 = hi_w;
        if (hx1 - hx0 > 4) hx1 = hx0 + 4;
        g_x_hi0_lut[vx] = (uint16_t)hx0;
        g_x_hi1_lut[vx] = (uint16_t)hx1;
    }
    g_hi_lut_out_w = out_w;
    g_hi_lut_hi_w = hi_w;
    return TRUE;
}

static void copy_w3d_vrt_state(void *dst_vrt, const void *src_vrt)
{
    const BYTE *src = (const BYTE *)src_vrt;
    BYTE *dst = (BYTE *)dst_vrt;
    memcpy(dst + 0x30u, src + 0x30u, 0x18u); /* view_pos */
    memcpy(dst + 0xACu, src + 0xACu, game_is_ngi32_jun97() ? 0x24u : 0x54u); /* view_mat */
    *(DWORD *)(dst + 0x0Cu)  = *(const DWORD *)(src + 0x0Cu);  /* fade_ratio */
    *(void **)(dst + 0x58u)  = *(void *const *)(src + 0x58u);  /* fade_table */
    *(BYTE *)(dst + 0x92u)   = *(const BYTE *)(src + 0x92u);   /* fade_mode */
    *(void **)(dst + ngi_vrt_off_light()) = *(void *const *)(src + ngi_vrt_off_light()); /* LIGHT32 lighting */
    if (is_w3d_force_max_lod()) {
        *(float *)(dst + ngi_vrt_off_mip_sel())  = 0.0f; /* mipmap_selector: без деградации LOD по дистанции */
        *(float *)(dst + ngi_vrt_off_min_area()) = 0.0f; /* min_textured_area */
    } else {
        *(float *)(dst + ngi_vrt_off_mip_sel())  = *(const float *)(src + ngi_vrt_off_mip_sel()); /* mipmap_selector */
        *(float *)(dst + ngi_vrt_off_min_area()) = *(const float *)(src + ngi_vrt_off_min_area()); /* min_textured_area */
    }
    *(float *)(dst + 0xA8u)  = *(const float *)(src + 0xA8u);  /* inv_granularity (n3dSetGranularity) */
    *(DWORD *)(dst + ngi_vrt_off_d110()) = *(const DWORD *)(src + ngi_vrt_off_d110()); /* granularity (n3dSetGranularity) */
}

static void sync_hi_camera_and_state(void *vrt3d)
{
    if (!g_w3d_vrt_hi || !vrt3d || !is_committed(vrt3d))
        return;

    const BYTE *v3d = (const BYTE *)vrt3d;
    int vx0 = *(const int *)(v3d + 0x5Cu);
    int vy0 = *(const int *)(v3d + 0x60u);
    int vx1 = *(const int *)(v3d + 0x64u);
    int vy1 = *(const int *)(v3d + 0x68u);

    float lo_cx    = *(const float *)(v3d + 0x10u);
    float lo_cy    = *(const float *)(v3d + 0x14u);
    float lo_near  = *(const float *)(v3d + 0x1Cu);
    float lo_far   = *(const float *)(v3d + 0x20u);
    float lo_focal = *(const float *)(v3d + 0x24u);

    if (vx0 != g_cam_vx0 || vy0 != g_cam_vy0 || vx1 != g_cam_vx1 || vy1 != g_cam_vy1 ||
        lo_cx != g_cam_cx || lo_cy != g_cam_cy || lo_near != g_cam_near ||
        lo_far != g_cam_far || lo_focal != g_cam_focal || g_hi_lo_w != g_cam_lo_w) {
        double sx = (double)g_hi_w / (double)g_hi_lo_w;
        double sy = (double)g_hi_h / 480.0;

        float cam[8];
        cam[0] = (float)((double)lo_cx * sx);
        cam[1] = (float)((double)lo_cy * sy);
        cam[2] = 0.0f;
        cam[3] = lo_near;
        cam[4] = lo_far;
        cam[5] = (float)((double)lo_focal * sy);
        cam[6] = *(const float *)(v3d + 0x28u);
        cam[7] = *(const float *)(v3d + 0x2Cu);
        ngi_vrtSetCameraParam(g_w3d_vrt_hi, cam);

        int hx0 = (int)(((LONGLONG)vx0 * g_hi_w) / g_hi_lo_w);
        int hy0 = (int)(((LONGLONG)vy0 * g_hi_h) / 480);
        int hx1 = (int)(((LONGLONG)(vx1 + 1) * g_hi_w) / g_hi_lo_w) - 1;
        int hy1 = (int)(((LONGLONG)(vy1 + 1) * g_hi_h) / 480) - 1;
        if (hx0 < 0) hx0 = 0;
        if (hy0 < 0) hy0 = 0;
        if (hx1 >= g_hi_w) hx1 = g_hi_w - 1;
        if (hy1 >= g_hi_h) hy1 = g_hi_h - 1;
        if (hx1 < hx0) hx1 = hx0;
        if (hy1 < hy0) hy1 = hy0;
        ngi_vrtSetClipRect(g_w3d_vrt_hi, hx0, hy0, hx1, hy1);

        g_cam_vx0 = vx0;
        g_cam_vy0 = vy0;
        g_cam_vx1 = vx1;
        g_cam_vy1 = vy1;
        g_cam_lo_w = g_hi_lo_w;
        g_cam_cx = lo_cx;
        g_cam_cy = lo_cy;
        g_cam_near = lo_near;
        g_cam_far = lo_far;
        g_cam_focal = lo_focal;
    }

    copy_w3d_vrt_state(g_w3d_vrt_hi, vrt3d);
}

static BOOL ensure_w3d_vrt_hi(void)
{
    if (!g_w3d_active || !g_wbase || !resolve_ngi32_exports())
        return FALSE;
    if (walk3d_16x9_is_terminal_active() || get_w3d_helmet_mode() == 0)
        return FALSE;

    void *vrt3d = get_w3d_vrt3d();
    if (!vrt3d || !is_committed(vrt3d))
        return FALSE;

    space_hires_ensure_ngi32_patched();

    int target_w = 0, target_h = 0, lo_w = 640;
    if (!get_target_hires_size(&target_w, &target_h, &lo_w)) {
        if (g_w3d_vrt_hi) {
            ensure_cs_init();
            EnterCriticalSection(&g_w3d_cs);
            destroy_vrt_hi_locked();
            LeaveCriticalSection(&g_w3d_cs);
        }
        return FALSE;
    }

    g_hi_lo_w = lo_w;
    if (g_w3d_vrt_hi && g_hi_w == target_w && g_hi_h == target_h)
        return TRUE;

    HDC hdc = *(HDC *)((const BYTE *)vrt3d + ngi_vrt_off_hdc());
    if (!hdc)
        return FALSE;

    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    destroy_vrt_hi_locked();

    void *nvrt = ngi_vrtBind(hdc, 0, 0, target_w, target_h, 2);
    if (!nvrt || !ensure_hi_snap_buf_locked(target_w, target_h)) {
        if (nvrt)
            ngi_vrtUnbind(nvrt);
        LeaveCriticalSection(&g_w3d_cs);
        return FALSE;
    }

    ngi_vrtSetBuffer(nvrt, 1);
    ngi_n3dSetSpanNum(nvrt, target_h * 128);
    ngi_vrtSetRasterMode(nvrt, 0);

    g_w3d_vrt_hi = nvrt;
    g_hi_w = target_w;
    g_hi_h = target_h;
    g_hi_lo_w = lo_w;

    sync_hi_camera_and_state(vrt3d);
    ngi_n3dClearBuffers(g_w3d_vrt_hi, 0, 0x3F800000u, 3);
    g_frame_dirty = FALSE;
    LeaveCriticalSection(&g_w3d_cs);
    return TRUE;
}

static void snapshot_w3d_vrt_hi_pixels(void)
{
    if (!g_w3d_vrt_hi || !is_committed(g_w3d_vrt_hi))
        return;
    const BYTE *src = *(const BYTE *const *)((const BYTE *)g_w3d_vrt_hi + 0x4Cu);
    if (!src || !is_committed(src))
        return;

    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    if (ensure_hi_snap_buf_locked(g_hi_w, g_hi_h)) {
        memcpy(g_hi_pixels_snap, src, (size_t)g_hi_w * (size_t)g_hi_h);
        g_hi_snap_w = g_hi_w;
        g_hi_snap_h = g_hi_h;
        g_hi_snap_lo_w = g_hi_lo_w;
        g_hi_has_frame = TRUE;
    }
    LeaveCriticalSection(&g_w3d_cs);
}

static void clear_vrt3d_and_init_visor_mask(void *vrt3d)
{
    if (!vrt3d || !is_committed(vrt3d))
        return;

    int vx0 = *(const int *)((const BYTE *)vrt3d + 0x5Cu);
    int vy0 = *(const int *)((const BYTE *)vrt3d + 0x60u);
    int vx1 = *(const int *)((const BYTE *)vrt3d + 0x64u);
    int vy1 = *(const int *)((const BYTE *)vrt3d + 0x68u);
    if (vx0 < 0) vx0 = 0;
    if (vy0 < 0) vy0 = 0;
    if (vx1 >= WIDE_MAX_W) vx1 = WIDE_MAX_W - 1;
    if (vy1 >= 480) vy1 = 479;
    if (vx0 > vx1 || vy0 > vy1)
        return;

    size_t span = (size_t)(vx1 - vx0 + 1);
    for (int y = vy0; y <= vy1; ++y) {
        BYTE *rptr = *(BYTE *const *)((const BYTE *)vrt3d + ngi_vrt_off_rows() + (size_t)y * 16u);
        if (rptr)
            memset(rptr + vx0, 0, span);
    }

    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    memset(g_hud_mask_draw, 0, sizeof(g_hud_mask_draw));
    for (int y = vy0; y <= vy1; ++y)
        memset(g_hud_mask_draw + (size_t)y * WIDE_MAX_W + vx0, 1, span);
    LeaveCriticalSection(&g_w3d_cs);
    g_frame_prepared = TRUE;
}

static BOOL clamp_vrt_bbox(const void *vrt, int *bx0, int *by0, int *bx1, int *by1)
{
    if (!vrt || !is_committed(vrt))
        return FALSE;
    const int *clip = (const int *)((const BYTE *)vrt + 0x6Cu);
    if (*bx0 < clip[0]) *bx0 = clip[0];
    if (*by0 < clip[1]) *by0 = clip[1];
    if (*bx1 > clip[2]) *bx1 = clip[2];
    if (*by1 > clip[3]) *by1 = clip[3];
    if (*bx0 < 0) *bx0 = 0;
    if (*by0 < 0) *by0 = 0;
    if (*bx1 >= WIDE_MAX_W) *bx1 = WIDE_MAX_W - 1;
    if (*by1 >= 480) *by1 = 479;
    return (*bx0 <= *bx1 && *by0 <= *by1);
}

static void mark_mask_rect_val(BYTE *mask, int x0, int y0, int x1, int y1, BYTE val)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= WIDE_MAX_W) x1 = WIDE_MAX_W - 1;
    if (y1 >= 480) y1 = 479;
    if (x0 > x1 || y0 > y1)
        return;

    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    size_t span = (size_t)(x1 - x0 + 1);
    for (int y = y0; y <= y1; ++y)
        memset(mask + (size_t)y * WIDE_MAX_W + x0, val, span);
    LeaveCriticalSection(&g_w3d_cs);
}

/* ==================== Хуки IAT WALK3D.DLL ==================== */

static void snapshot_w3d_level_verts_once(void);

static BOOL use_w3d_gpu_3d(int *out_w, int *out_h, int *out_lo_w)
{
    VideoConfig cfg;
    video_config_get(&cfg);
    if (cfg.renderer != VIDEO_RENDERER_D3D9)
        return FALSE;
    char env_v[8];
    if (GetEnvironmentVariableA("PARKAN_D3D9_3D", env_v, sizeof(env_v)) == 1 && env_v[0] == '0')
        return FALSE;
    int tw = 0, th = 0, lo_w = 640;
    if (!g_w3d_active || walk3d_16x9_is_terminal_active() || get_w3d_helmet_mode() == 0)
        return FALSE;
    BOOL allow_1x = (video_config_get_effective_fps(&cfg) > 0);
    if (!get_target_hires_size_ex(&tw, &th, &lo_w, allow_1x))
        return FALSE;
    if (!ngi_d3d9_is_supported())
        return FALSE;
    if (cfg.ssaa > 1) {
        DWORD max_w = 8192, max_h = 8192;
        ngi_d3d9_get_max_rt_size(&max_w, &max_h);
        video_config_apply_ssaa_size(cfg.ssaa, tw, th, (int)max_w, (int)max_h, &tw, &th);
    }
    if (out_w) *out_w = tw;
    if (out_h) *out_h = th;
    if (out_lo_w) *out_lo_w = lo_w;
    return TRUE;
}

static void __stdcall hook_w3d_n3dPrimitive(void *vrt, void *verts, int nverts, int arg3,
                                            void *material, int flags)
{
    void *vrt3d = get_w3d_vrt3d();
    int gpu_w = 0, gpu_h = 0, gpu_lo_w = 640;
    if (vrt && vrt == vrt3d && use_w3d_gpu_3d(&gpu_w, &gpu_h, &gpu_lo_w)) {
        if (!g_frame_prepared)
            clear_vrt3d_and_init_visor_mask(vrt);
        if (frame_interp_is_enabled()) {
            snapshot_w3d_level_verts_once();
            g_gpu_w = gpu_w;
            g_gpu_h = gpu_h;
            g_gpu_lo_w = gpu_lo_w;
            g_gpu_has_frame = TRUE;
            g_gpu_frame_dirty = TRUE;
            frame_interp_w3d_record_primitive(vrt, verts, nverts, arg3, material, flags,
                                              g_w3d_has_cur_delta ? g_w3d_cur_delta : NULL,
                                              g_w3d_has_cur_vdeltas ? &g_w3d_cur_vdeltas : NULL,
                                              gpu_w, gpu_h, gpu_lo_w, 480);
            return;
        }
        if (!ngi_d3d9_in_scene_3d() || g_gpu_w != gpu_w || g_gpu_h != gpu_h || g_gpu_lo_w != gpu_lo_w) {
            HWND hwnd = ddraw_emu_get_hwnd();
            if (ngi_d3d9_begin_scene_3d(hwnd, (DWORD)gpu_w, (DWORD)gpu_h)) {
                g_gpu_w = gpu_w;
                g_gpu_h = gpu_h;
                g_gpu_lo_w = gpu_lo_w;
                ngi_3d_submit_clear(vrt, 0, 0x3F800000u, 3, gpu_w, gpu_h, gpu_lo_w, 480);
            }
        }
        if (ngi_d3d9_in_scene_3d()) {
            g_gpu_has_frame = TRUE;
            g_gpu_frame_dirty = TRUE;
            ngi_3d_submit_primitive(vrt, verts, nverts, arg3, material, flags,
                                    g_gpu_w, g_gpu_h, g_gpu_lo_w, 480);
            return;
        }
    }

    BOOL force_max_lod = is_w3d_force_max_lod();
    uint32_t saved_mips = 0;
    BOOL patched_mat = FALSE;
    if (force_max_lod && material && is_writable(material) &&
        *(const uint32_t *)material == 0x6D786554u) {
        saved_mips = *(const uint32_t *)((const BYTE *)material + 0x0Cu);
        if (saved_mips > 1u) {
            *(uint32_t *)((BYTE *)material + 0x0Cu) = 1u;
            patched_mat = TRUE;
        }
    }

    if (vrt && vrt == vrt3d && ensure_w3d_vrt_hi()) {
        if (!g_frame_prepared)
            clear_vrt3d_and_init_visor_mask(vrt);
        sync_hi_camera_and_state(vrt);
        g_frame_dirty = TRUE;
        if (real_w3d_n3dPrimitive)
            real_w3d_n3dPrimitive(g_w3d_vrt_hi, verts, nverts, arg3, material, flags);
    } else if (real_w3d_n3dPrimitive) {
        float saved_mip_sel = 0.0f;
        float saved_min_area = 0.0f;
        BOOL patched_vrt = FALSE;
        if (force_max_lod && vrt && is_writable(vrt)) {
            saved_mip_sel = *(const float *)((const BYTE *)vrt + ngi_vrt_off_mip_sel());
            saved_min_area = *(const float *)((const BYTE *)vrt + ngi_vrt_off_min_area());
            *(float *)((BYTE *)vrt + ngi_vrt_off_mip_sel()) = 0.0f;
            *(float *)((BYTE *)vrt + ngi_vrt_off_min_area()) = 0.0f;
            patched_vrt = TRUE;
        }
        real_w3d_n3dPrimitive(vrt, verts, nverts, arg3, material, flags);
        if (patched_vrt) {
            *(float *)((BYTE *)vrt + ngi_vrt_off_mip_sel()) = saved_mip_sel;
            *(float *)((BYTE *)vrt + ngi_vrt_off_min_area()) = saved_min_area;
        }
    }

    if (patched_mat)
        *(uint32_t *)((BYTE *)material + 0x0Cu) = saved_mips;
}

static void __stdcall hook_w3d_n3dClearBuffers(void *vrt, int color, uint32_t z_bits, int flags)
{
    void *vrt3d = get_w3d_vrt3d();
    int gpu_w = 0, gpu_h = 0, gpu_lo_w = 640;
    if (vrt && vrt == vrt3d && use_w3d_gpu_3d(&gpu_w, &gpu_h, &gpu_lo_w)) {
        if (frame_interp_is_enabled()) {
            g_w3d_vtx_snapped_frame = FALSE;
            g_gpu_w = gpu_w;
            g_gpu_h = gpu_h;
            g_gpu_lo_w = gpu_lo_w;
            /* Не помечаем g_gpu_frame_dirty на одном clear: если в тике не будет
               3D-примитивов (межзонный переход, пауза), сохраняем предыдущий 3D-кадр. */
            frame_interp_w3d_record_clear(vrt, color, z_bits, flags, gpu_w, gpu_h, gpu_lo_w, 480);
            clear_vrt3d_and_init_visor_mask(vrt);
            return;
        }
        /* Сцену D3D9 открываем лениво только при первом n3dPrimitive, чтобы пауза/бинокль
           без 3D-примитивов не затирали предыдущий 3D-кадр в g_rt3d_tex. */
        if (ngi_d3d9_in_scene_3d() && g_gpu_w == gpu_w && g_gpu_h == gpu_h && g_gpu_lo_w == gpu_lo_w)
            ngi_3d_submit_clear(vrt, color, z_bits, flags, gpu_w, gpu_h, gpu_lo_w, 480);
        clear_vrt3d_and_init_visor_mask(vrt);
        return;
    }

    if (real_w3d_n3dClearBuffers)
        real_w3d_n3dClearBuffers(vrt, color, z_bits, flags);
    if (vrt && vrt == vrt3d && ensure_w3d_vrt_hi()) {
        ngi_n3dClearBuffers(g_w3d_vrt_hi, 0, 0x3F800000u, 3);
        g_frame_dirty = FALSE;
        clear_vrt3d_and_init_visor_mask(vrt);
    }
}

static void __stdcall hook_w3d_vrtLine(void *vrt, int color, DWORD pattern,
                                       int x0, int y0, int x1, int y1)
{
    void *vrt3d = get_w3d_vrt3d();
    if (g_frame_prepared && vrt && vrt == vrt3d && is_committed(vrt)) {
        BYTE alf_pal = 0, alf_alpha = 0;
        if (ngi_3d_extract_alf_line_style(vrt, color, &alf_pal, &alf_alpha)) {
            if (frame_interp_w3d_is_recording() && g_gpu_w > 0 && g_gpu_h > 0) {
                if (alf_alpha > 0u) {
                    frame_interp_w3d_record_shaded_line(vrt, alf_pal, alf_alpha,
                                                        x0, y0, x1, y1,
                                                        g_gpu_w, g_gpu_h, g_gpu_lo_w, 480);
                }
                g_gpu_has_frame = TRUE;
                g_gpu_frame_dirty = TRUE;
                return;
            }
            if (ngi_d3d9_in_scene_3d() && g_gpu_w > 0 && g_gpu_h > 0) {
                if (alf_alpha > 0u) {
                    ngi_3d_submit_shaded_line(vrt, alf_pal, alf_alpha,
                                              x0, y0, x1, y1,
                                              g_gpu_w, g_gpu_h, g_gpu_lo_w, 480);
                }
                g_gpu_has_frame = TRUE;
                g_gpu_frame_dirty = TRUE;
                return;
            }
            if (g_w3d_vrt_hi && real_w3d_vrtLine && g_hi_w > 0 && g_hi_h > 0 && g_hi_lo_w > 0) {
                int org_x = *(const int *)((const BYTE *)vrt + 0x04u);
                int org_y = *(const int *)((const BYTE *)vrt + 0x08u);
                double sx = (double)g_hi_w / (double)g_hi_lo_w;
                double sy = (double)g_hi_h / 480.0;
                int hx0 = (int)floor((double)(x0 + org_x) * sx + 0.5);
                int hy0 = (int)floor((double)(y0 + org_y) * sy + 0.5);
                int hx1 = (int)floor((double)(x1 + org_x) * sx + 0.5);
                int hy1 = (int)floor((double)(y1 + org_y) * sy + 0.5);
                if (hx0 < 0) hx0 = 0; else if (hx0 >= g_hi_w) hx0 = g_hi_w - 1;
                if (hy0 < 0) hy0 = 0; else if (hy0 >= g_hi_h) hy0 = g_hi_h - 1;
                if (hx1 < 0) hx1 = 0; else if (hx1 >= g_hi_w) hx1 = g_hi_w - 1;
                if (hy1 < 0) hy1 = 0; else if (hy1 >= g_hi_h) hy1 = g_hi_h - 1;
                *(DWORD *)((BYTE *)g_w3d_vrt_hi + 0x0Cu) = *(const DWORD *)((const BYTE *)vrt + 0x0Cu);
                *(void **)((BYTE *)g_w3d_vrt_hi + 0x58u) = *(void *const *)((const BYTE *)vrt + 0x58u);
                *((BYTE *)g_w3d_vrt_hi + 0x92u)          = *((const BYTE *)vrt + 0x92u);
                real_w3d_vrtLine(g_w3d_vrt_hi, color, pattern, hx0, hy0, hx1, hy1);
                g_frame_dirty = TRUE;
                return;
            }
        }

        int org_x = *(const int *)((const BYTE *)vrt + 0x04u);
        int org_y = *(const int *)((const BYTE *)vrt + 0x08u);
        int bx0 = ((x0 < x1) ? x0 : x1) + org_x;
        int bx1 = ((x0 > x1) ? x0 : x1) + org_x;
        int by0 = ((y0 < y1) ? y0 : y1) + org_y;
        int by1 = ((y0 > y1) ? y0 : y1) + org_y;

        if (clamp_vrt_bbox(vrt, &bx0, &by0, &bx1, &by1)) {
            BOOL opaque_black = ((color & 0xFFFF) == 0);
            if (opaque_black) {
                /* Заполняем фоновые пиксели сентинелом 0xFF, чтобы отличить от прозрачных 0x00 */
                for (int y = by0; y <= by1; ++y) {
                    BYTE *rptr = *(BYTE *const *)((const BYTE *)vrt + ngi_vrt_off_rows() + (size_t)y * 16u);
                    const BYTE *mrow = g_hud_mask_draw + (size_t)y * WIDE_MAX_W;
                    if (!rptr)
                        continue;
                    for (int x = bx0; x <= bx1; ++x) {
                        if (mrow[x] == 1u && rptr[x] == 0u)
                            rptr[x] = 0xFFu;
                    }
                }
                if (real_w3d_vrtLine)
                    real_w3d_vrtLine(vrt, color, pattern, x0, y0, x1, y1);

                ensure_cs_init();
                EnterCriticalSection(&g_w3d_cs);
                for (int y = by0; y <= by1; ++y) {
                    BYTE *rptr = *(BYTE *const *)((const BYTE *)vrt + ngi_vrt_off_rows() + (size_t)y * 16u);
                    BYTE *mrow = g_hud_mask_draw + (size_t)y * WIDE_MAX_W;
                    if (!rptr)
                        continue;
                    for (int x = bx0; x <= bx1; ++x) {
                        if (mrow[x] == 1u) {
                            if (rptr[x] != 0xFFu)
                                mrow[x] = 0u;
                            else
                                rptr[x] = 0u;
                        }
                    }
                }
                LeaveCriticalSection(&g_w3d_cs);
            } else {
                size_t span = (size_t)(bx1 - bx0 + 1);
                for (int y = by0; y <= by1; ++y) {
                    const BYTE *rptr = *(const BYTE *const *)((const BYTE *)vrt + ngi_vrt_off_rows() + (size_t)y * 16u);
                    BYTE *drow = g_diff_snap + (size_t)y * WIDE_MAX_W + bx0;
                    if (rptr)
                        memcpy(drow, rptr + bx0, span);
                    else
                        memset(drow, 0, span);
                }
                if (real_w3d_vrtLine)
                    real_w3d_vrtLine(vrt, color, pattern, x0, y0, x1, y1);

                ensure_cs_init();
                EnterCriticalSection(&g_w3d_cs);
                for (int y = by0; y <= by1; ++y) {
                    const BYTE *rptr = *(const BYTE *const *)((const BYTE *)vrt + ngi_vrt_off_rows() + (size_t)y * 16u);
                    const BYTE *drow = g_diff_snap + (size_t)y * WIDE_MAX_W;
                    BYTE *mrow = g_hud_mask_draw + (size_t)y * WIDE_MAX_W;
                    if (!rptr)
                        continue;
                    for (int x = bx0; x <= bx1; ++x) {
                        if (rptr[x] != drow[x])
                            mrow[x] = 0u;
                    }
                }
                LeaveCriticalSection(&g_w3d_cs);
            }
            return;
        }
    }
    if (real_w3d_vrtLine)
        real_w3d_vrtLine(vrt, color, pattern, x0, y0, x1, y1);
}

static void __stdcall hook_w3d_vrtPutShadedNgb(void *vrt, void *ngb)
{
    /*
     * 1002AD00 (загрузка шлема при посадке) и 1002A9A0 (выключение HUD) вызывают
     * vrtPutShadedNgb для 2D-буферов энергии и оружия (vrt_energy / vrt_weapon).
     * Инвалидируем 3D-кадр только если затенённый NGB рисуется в сам 3D-визор (vrt_3d),
     * иначе первый 3D-кадр интерьера корабля стирается во время анимации заполнения шкал.
     */
    if (vrt && vrt == get_w3d_vrt3d())
        walk3d_hires_invalidate_frame();
    if (real_w3d_vrtPutShadedNgb)
        real_w3d_vrtPutShadedNgb(vrt, ngb);
}

static int __stdcall hook_w3d_rsLoadMultiTexture(void *lib, uint32_t *tex_ids,
                                                   void *out_tex_array, int count)
{
    if (is_w3d_force_max_lod() && tex_ids && count > 0 && count <= 4096) {
        uint32_t stack_ids[512];
        uint32_t *tmp_ids = (count <= 512)
            ? stack_ids
            : (uint32_t *)HeapAlloc(GetProcessHeap(), 0, (size_t)count * sizeof(uint32_t));
        if (tmp_ids) {
            for (int i = 0; i < count; ++i)
                tmp_ids[i] = tex_ids[i] & ~0x72000000u;
            int ret = real_w3d_rsLoadMultiTexture
                ? real_w3d_rsLoadMultiTexture(lib, tmp_ids, out_tex_array, count)
                : 0;
            if (tmp_ids != stack_ids)
                HeapFree(GetProcessHeap(), 0, tmp_ids);
            return ret;
        }
    }
    return real_w3d_rsLoadMultiTexture
        ? real_w3d_rsLoadMultiTexture(lib, tex_ids, out_tex_array, count)
        : 0;
}

static void patch_w3d_iat_slot(uintptr_t wbase, DWORD rva, void *hook, void **out_real)
{
    void **iat = (void **)(wbase + rva);
    if (!is_committed(iat))
        return;
    void *cur = *iat;
    if (cur && cur != hook) {
        if (out_real)
            *out_real = cur;
        DWORD old_prot = 0;
        if (VirtualProtect(iat, sizeof(void *), PAGE_READWRITE, &old_prot)) {
            *iat = hook;
            VirtualProtect(iat, sizeof(void *), old_prot, &old_prot);
        }
    }
}

static void reset_w3d_vtx_snapshot(void)
{
    g_w3d_vtx_last_ptr = NULL;
    g_w3d_vtx_last_zone = -9999;
    g_w3d_vtx_has_prev = FALSE;
    g_w3d_vtx_has_curr = FALSE;
    g_w3d_vtx_snapped_frame = FALSE;
    g_w3d_wall_last_ptr = NULL;
    g_w3d_wall_last_cnt = 0;
    g_w3d_wall_uv_has_prev = FALSE;
    g_w3d_wall_uv_has_curr = FALSE;
    g_w3d_has_cur_delta = FALSE;
    g_w3d_has_cur_vdeltas = FALSE;
    g_w3d_cur_delta[0] = 0.0f;
    g_w3d_cur_delta[1] = 0.0f;
    g_w3d_cur_delta[2] = 0.0f;
}

static void snapshot_w3d_level_verts_once(void)
{
    if (g_w3d_vtx_snapped_frame || !g_wbase)
        return;

    const BYTE *const *pvbase = (const BYTE *const *)(g_wbase + W3D_RVA_VERTS_PTR);
    if (!is_committed(pvbase))
        return;
    const BYTE *vbase = *pvbase;
    if (!vbase || !is_committed(vbase) ||
        !is_committed(vbase + (size_t)W3D_MAX_LEVEL_VERTS * 32u - 4u))
        return;

    int cur_zone = -9999;
    const int *pzone = (const int *)(g_wbase + W3D_RVA_CUR_ZONE);
    if (is_committed(pzone))
        cur_zone = *pzone;

    if (vbase != g_w3d_vtx_last_ptr || cur_zone != g_w3d_vtx_last_zone) {
        g_w3d_vtx_has_prev = FALSE;
        g_w3d_vtx_has_curr = FALSE;
        g_w3d_wall_uv_has_prev = FALSE;
        g_w3d_wall_uv_has_curr = FALSE;
        g_w3d_vtx_last_ptr = vbase;
        g_w3d_vtx_last_zone = cur_zone;
    }
    if (g_w3d_vtx_has_curr) {
        memcpy(g_w3d_vtx_prev, g_w3d_vtx_curr, sizeof(g_w3d_vtx_prev));
        g_w3d_vtx_has_prev = TRUE;
    }

    for (int i = 0; i < W3D_MAX_LEVEL_VERTS; ++i) {
        const float *fv = (const float *)(vbase + (size_t)i * 32u);
        g_w3d_vtx_curr[i][0] = fv[0];
        g_w3d_vtx_curr[i][1] = fv[1];
        g_w3d_vtx_curr[i][2] = fv[2];
    }
    g_w3d_vtx_has_curr = TRUE;

    const BYTE *const *pwbase = (const BYTE *const *)(g_wbase + W3D_RVA_WALLS_PTR);
    const int *pwcnt = (const int *)(g_wbase + W3D_RVA_WALL_COUNT);
    if (is_committed(pwbase) && is_committed(pwcnt)) {
        const BYTE *wptr = *pwbase;
        int wcnt = *pwcnt;
        if (wcnt < 0) wcnt = 0;
        if (wcnt > W3D_MAX_LEVEL_WALLS) wcnt = W3D_MAX_LEVEL_WALLS;
        if (wptr && wcnt > 0 && is_committed(wptr) &&
            is_committed(wptr + (size_t)wcnt * 0x80u - 4u)) {
            if (wptr != g_w3d_wall_last_ptr || wcnt != g_w3d_wall_last_cnt) {
                g_w3d_wall_uv_has_prev = FALSE;
                g_w3d_wall_uv_has_curr = FALSE;
                g_w3d_wall_last_ptr = wptr;
                g_w3d_wall_last_cnt = wcnt;
            }
            if (g_w3d_wall_uv_has_curr) {
                memcpy(g_w3d_wall_uv_prev, g_w3d_wall_uv_curr,
                       (size_t)wcnt * 8u * sizeof(float));
                g_w3d_wall_uv_has_prev = TRUE;
            }
            for (int i = 0; i < wcnt; ++i) {
                memcpy(g_w3d_wall_uv_curr[i], wptr + (size_t)i * 0x80u + 0x28u,
                       8u * sizeof(float));
            }
            g_w3d_wall_uv_has_curr = TRUE;
        }
    }

    g_w3d_vtx_snapped_frame = TRUE;
}

static BOOL compute_face_rigid_delta(const int16_t vidx[4], float out_delta[3])
{
    if (!g_w3d_vtx_has_prev || !g_w3d_vtx_has_curr)
        return FALSE;

    int cnt = 0;
    float sum[3] = { 0.0f, 0.0f, 0.0f };
    float min_d[3] = { 0.0f, 0.0f, 0.0f };
    float max_d[3] = { 0.0f, 0.0f, 0.0f };

    for (int i = 0; i < 4; ++i) {
        int v = (int)vidx[i];
        if (v < 0 || v >= W3D_MAX_LEVEL_VERTS)
            continue;
        float d[3];
        for (int k = 0; k < 3; ++k) {
            d[k] = g_w3d_vtx_curr[v][k] - g_w3d_vtx_prev[v][k];
            if (!isfinite(d[k]))
                return FALSE;
        }
        if (cnt == 0) {
            for (int k = 0; k < 3; ++k)
                min_d[k] = max_d[k] = d[k];
        } else {
            for (int k = 0; k < 3; ++k) {
                if (d[k] < min_d[k]) min_d[k] = d[k];
                if (d[k] > max_d[k]) max_d[k] = d[k];
            }
        }
        sum[0] += d[0];
        sum[1] += d[1];
        sum[2] += d[2];
        cnt++;
    }
    if (cnt == 0)
        return FALSE;

    for (int k = 0; k < 3; ++k) {
        if (max_d[k] - min_d[k] > 1.0f)
            return FALSE;
    }

    float inv = 1.0f / (float)cnt;
    float dx = sum[0] * inv;
    float dy = sum[1] * inv;
    float dz = sum[2] * inv;
    float d2 = dx * dx + dy * dy + dz * dz;
    if (d2 <= 1e-6f || d2 >= 16000.0f * 16000.0f)
        return FALSE;

    out_delta[0] = dx;
    out_delta[1] = dy;
    out_delta[2] = dz;
    return TRUE;
}

static BOOL compute_wall_vert_deltas(int wall_idx, const BYTE *wall, FiW3dVertDeltas *out_vd)
{
    if (!g_w3d_vtx_has_prev || !g_w3d_vtx_has_curr ||
        !g_w3d_wall_uv_has_prev || !g_w3d_wall_uv_has_curr ||
        !wall || !out_vd || wall_idx < 0 || wall_idx >= g_w3d_wall_last_cnt)
        return FALSE;

    const int16_t *vidx = (const int16_t *)wall;
    int nv = (vidx[2] != vidx[3]) ? 4 : 3;
    memset(out_vd, 0, sizeof(*out_vd));
    out_vd->vert_count = nv;

    BOOL any_moved = FALSE;
    for (int i = 0; i < nv; ++i) {
        int v = (int)vidx[i];
        if (v < 0 || v >= W3D_MAX_LEVEL_VERTS)
            return FALSE;
        float dx = g_w3d_vtx_curr[v][0] - g_w3d_vtx_prev[v][0];
        float dy = g_w3d_vtx_curr[v][1] - g_w3d_vtx_prev[v][1];
        float dz = g_w3d_vtx_curr[v][2] - g_w3d_vtx_prev[v][2];
        float du = g_w3d_wall_uv_curr[wall_idx][i * 2]     - g_w3d_wall_uv_prev[wall_idx][i * 2];
        float dv = g_w3d_wall_uv_curr[wall_idx][i * 2 + 1] - g_w3d_wall_uv_prev[wall_idx][i * 2 + 1];
        if (!isfinite(dx) || !isfinite(dy) || !isfinite(dz) ||
            !isfinite(du) || !isfinite(dv))
            return FALSE;
        float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 >= 16000.0f * 16000.0f || fabsf(du) >= 4.0f || fabsf(dv) >= 4.0f)
            return FALSE;
        if (d2 > 1e-6f || du * du + dv * dv > 1e-8f)
            any_moved = TRUE;
        out_vd->d[i][0] = dx;
        out_vd->d[i][1] = dy;
        out_vd->d[i][2] = dz;
        out_vd->d[i][3] = du;
        out_vd->d[i][4] = dv;
    }
    return any_moved;
}

static void __cdecl hook_w3d_render_obj(void *obj)
{
    BOOL prev_has = g_w3d_has_cur_delta;
    float prev_d[3] = { g_w3d_cur_delta[0], g_w3d_cur_delta[1], g_w3d_cur_delta[2] };
    BOOL prev_has_vd = g_w3d_has_cur_vdeltas;
    FiW3dVertDeltas prev_vd = g_w3d_cur_vdeltas;

    g_w3d_has_cur_delta = FALSE;
    g_w3d_has_cur_vdeltas = FALSE;
    if (frame_interp_is_enabled() && g_wbase && obj && is_committed(obj)) {
        const int *pmax = (const int *)(g_wbase + W3D_RVA_PROJ_TYPE_MAX_OFF);
        if (is_committed(pmax)) {
            int max_off = *pmax;
            int otype = *(const int *)((const BYTE *)obj + 0x44u);
            if (max_off >= 0 && max_off <= 64 && otype >= 0x4B && otype <= 0x4B + max_off) {
                const float *vel = (const float *)((const BYTE *)obj + 0x18u);
                if (isfinite(vel[0]) && isfinite(vel[1]) && isfinite(vel[2])) {
                    float d2 = vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2];
                    if (d2 > 1e-6f && d2 < 50000.0f * 50000.0f) {
                        g_w3d_cur_delta[0] = vel[0];
                        g_w3d_cur_delta[1] = vel[1];
                        g_w3d_cur_delta[2] = vel[2];
                        g_w3d_has_cur_delta = TRUE;
                    }
                }
            }
        }
    }

    if (real_w3d_render_obj)
        real_w3d_render_obj(obj);

    g_w3d_has_cur_delta = prev_has;
    memcpy(g_w3d_cur_delta, prev_d, sizeof(prev_d));
    g_w3d_has_cur_vdeltas = prev_has_vd;
    g_w3d_cur_vdeltas = prev_vd;
}

static void __stdcall hook_w3d_render_elev_floor(int face_idx, int use_lm, int flags)
{
    BOOL prev_has = g_w3d_has_cur_delta;
    float prev_d[3] = { g_w3d_cur_delta[0], g_w3d_cur_delta[1], g_w3d_cur_delta[2] };
    BOOL prev_has_vd = g_w3d_has_cur_vdeltas;
    FiW3dVertDeltas prev_vd = g_w3d_cur_vdeltas;

    g_w3d_has_cur_delta = FALSE;
    g_w3d_has_cur_vdeltas = FALSE;
    if (frame_interp_is_enabled() && g_wbase && face_idx >= 0) {
        snapshot_w3d_level_verts_once();
        const BYTE *const *pfloors = (const BYTE *const *)(g_wbase + W3D_RVA_FLOORS_PTR);
        if (is_committed(pfloors) && *pfloors && is_committed(*pfloors + ((size_t)face_idx << 7))) {
            const int16_t *vidx = (const int16_t *)(*pfloors + ((size_t)face_idx << 7));
            float d[3];
            if (compute_face_rigid_delta(vidx, d)) {
                memcpy(g_w3d_cur_delta, d, sizeof(d));
                g_w3d_has_cur_delta = TRUE;
            }
        }
    }

    if (real_w3d_render_elev_floor)
        real_w3d_render_elev_floor(face_idx, use_lm, flags);

    g_w3d_has_cur_delta = prev_has;
    memcpy(g_w3d_cur_delta, prev_d, sizeof(prev_d));
    g_w3d_has_cur_vdeltas = prev_has_vd;
    g_w3d_cur_vdeltas = prev_vd;
}

static void __stdcall hook_w3d_render_elev_wall(void *vrt, int wall_idx, int use_lm, int flags)
{
    BOOL prev_has = g_w3d_has_cur_delta;
    float prev_d[3] = { g_w3d_cur_delta[0], g_w3d_cur_delta[1], g_w3d_cur_delta[2] };
    BOOL prev_has_vd = g_w3d_has_cur_vdeltas;
    FiW3dVertDeltas prev_vd = g_w3d_cur_vdeltas;

    g_w3d_has_cur_delta = FALSE;
    g_w3d_has_cur_vdeltas = FALSE;
    if (frame_interp_is_enabled() && g_wbase && wall_idx >= 0) {
        snapshot_w3d_level_verts_once();
        const BYTE *const *pwalls = (const BYTE *const *)(g_wbase + W3D_RVA_WALLS_PTR);
        if (is_committed(pwalls) && *pwalls && is_committed(*pwalls + ((size_t)wall_idx << 7))) {
            const int16_t *vidx = (const int16_t *)(*pwalls + ((size_t)wall_idx << 7));
            float d[3];
            if (compute_face_rigid_delta(vidx, d)) {
                memcpy(g_w3d_cur_delta, d, sizeof(d));
                g_w3d_has_cur_delta = TRUE;
            }
        }
    }

    if (real_w3d_render_elev_wall)
        real_w3d_render_elev_wall(vrt, wall_idx, use_lm, flags);

    g_w3d_has_cur_delta = prev_has;
    memcpy(g_w3d_cur_delta, prev_d, sizeof(prev_d));
    g_w3d_has_cur_vdeltas = prev_has_vd;
    g_w3d_cur_vdeltas = prev_vd;
}

static void __stdcall hook_w3d_render_door_wall(void *vrt, int wall_idx, int use_lm, int flags)
{
    BOOL prev_has = g_w3d_has_cur_delta;
    float prev_d[3] = { g_w3d_cur_delta[0], g_w3d_cur_delta[1], g_w3d_cur_delta[2] };
    BOOL prev_has_vd = g_w3d_has_cur_vdeltas;
    FiW3dVertDeltas prev_vd = g_w3d_cur_vdeltas;

    g_w3d_has_cur_delta = FALSE;
    g_w3d_has_cur_vdeltas = FALSE;
    if (frame_interp_is_enabled() && g_wbase && wall_idx >= 0) {
        snapshot_w3d_level_verts_once();
        const BYTE *const *pwalls = (const BYTE *const *)(g_wbase + W3D_RVA_WALLS_PTR);
        if (is_committed(pwalls) && *pwalls && is_committed(*pwalls + ((size_t)wall_idx << 7))) {
            const BYTE *wall = *pwalls + ((size_t)wall_idx << 7);
            if (compute_wall_vert_deltas(wall_idx, wall, &g_w3d_cur_vdeltas))
                g_w3d_has_cur_vdeltas = TRUE;
        }
    }

    if (real_w3d_render_door_wall)
        real_w3d_render_door_wall(vrt, wall_idx, use_lm, flags);

    g_w3d_has_cur_delta = prev_has;
    memcpy(g_w3d_cur_delta, prev_d, sizeof(prev_d));
    g_w3d_has_cur_vdeltas = prev_has_vd;
    g_w3d_cur_vdeltas = prev_vd;
}

static void __stdcall hook_w3d_render_elev_floor_jul97(int face_idx, int flags)
{
    BOOL prev_has = g_w3d_has_cur_delta;
    float prev_d[3] = { g_w3d_cur_delta[0], g_w3d_cur_delta[1], g_w3d_cur_delta[2] };
    BOOL prev_has_vd = g_w3d_has_cur_vdeltas;
    FiW3dVertDeltas prev_vd = g_w3d_cur_vdeltas;

    g_w3d_has_cur_delta = FALSE;
    g_w3d_has_cur_vdeltas = FALSE;
    if (frame_interp_is_enabled() && g_wbase && face_idx >= 0) {
        snapshot_w3d_level_verts_once();
        const BYTE *const *pfloors = (const BYTE *const *)(g_wbase + W3D_RVA_FLOORS_PTR);
        if (is_committed(pfloors) && *pfloors && is_committed(*pfloors + ((size_t)face_idx << 7))) {
            const int16_t *vidx = (const int16_t *)(*pfloors + ((size_t)face_idx << 7));
            float d[3];
            if (compute_face_rigid_delta(vidx, d)) {
                memcpy(g_w3d_cur_delta, d, sizeof(d));
                g_w3d_has_cur_delta = TRUE;
            }
        }
    }

    if (real_w3d_render_elev_floor_jul97)
        real_w3d_render_elev_floor_jul97(face_idx, flags);

    g_w3d_has_cur_delta = prev_has;
    memcpy(g_w3d_cur_delta, prev_d, sizeof(prev_d));
    g_w3d_has_cur_vdeltas = prev_has_vd;
    g_w3d_cur_vdeltas = prev_vd;
}

static void __stdcall hook_w3d_render_elev_wall_jul97(void *vrt, int wall_idx, int flags)
{
    BOOL prev_has = g_w3d_has_cur_delta;
    float prev_d[3] = { g_w3d_cur_delta[0], g_w3d_cur_delta[1], g_w3d_cur_delta[2] };
    BOOL prev_has_vd = g_w3d_has_cur_vdeltas;
    FiW3dVertDeltas prev_vd = g_w3d_cur_vdeltas;

    g_w3d_has_cur_delta = FALSE;
    g_w3d_has_cur_vdeltas = FALSE;
    if (frame_interp_is_enabled() && g_wbase && wall_idx >= 0) {
        snapshot_w3d_level_verts_once();
        const BYTE *const *pwalls = (const BYTE *const *)(g_wbase + W3D_RVA_WALLS_PTR);
        if (is_committed(pwalls) && *pwalls && is_committed(*pwalls + ((size_t)wall_idx << 7))) {
            const int16_t *vidx = (const int16_t *)(*pwalls + ((size_t)wall_idx << 7));
            float d[3];
            if (compute_face_rigid_delta(vidx, d)) {
                memcpy(g_w3d_cur_delta, d, sizeof(d));
                g_w3d_has_cur_delta = TRUE;
            }
        }
    }

    if (real_w3d_render_elev_wall_jul97)
        real_w3d_render_elev_wall_jul97(vrt, wall_idx, flags);

    g_w3d_has_cur_delta = prev_has;
    memcpy(g_w3d_cur_delta, prev_d, sizeof(prev_d));
    g_w3d_has_cur_vdeltas = prev_has_vd;
    g_w3d_cur_vdeltas = prev_vd;
}

static void __stdcall hook_w3d_render_door_wall_jul97(void *vrt, int wall_idx, int flags)
{
    BOOL prev_has = g_w3d_has_cur_delta;
    float prev_d[3] = { g_w3d_cur_delta[0], g_w3d_cur_delta[1], g_w3d_cur_delta[2] };
    BOOL prev_has_vd = g_w3d_has_cur_vdeltas;
    FiW3dVertDeltas prev_vd = g_w3d_cur_vdeltas;

    g_w3d_has_cur_delta = FALSE;
    g_w3d_has_cur_vdeltas = FALSE;
    if (frame_interp_is_enabled() && g_wbase && wall_idx >= 0) {
        snapshot_w3d_level_verts_once();
        const BYTE *const *pwalls = (const BYTE *const *)(g_wbase + W3D_RVA_WALLS_PTR);
        if (is_committed(pwalls) && *pwalls && is_committed(*pwalls + ((size_t)wall_idx << 7))) {
            const BYTE *wall = *pwalls + ((size_t)wall_idx << 7);
            if (compute_wall_vert_deltas(wall_idx, wall, &g_w3d_cur_vdeltas))
                g_w3d_has_cur_vdeltas = TRUE;
        }
    }

    if (real_w3d_render_door_wall_jul97)
        real_w3d_render_door_wall_jul97(vrt, wall_idx, flags);

    g_w3d_has_cur_delta = prev_has;
    memcpy(g_w3d_cur_delta, prev_d, sizeof(prev_d));
    g_w3d_has_cur_vdeltas = prev_has_vd;
    g_w3d_cur_vdeltas = prev_vd;
}

static void patch_w3d_e8_call(uintptr_t wbase, DWORD call_rva, DWORD target_rva,
                              void *hook, void **out_real)
{
    BYTE *site = (BYTE *)(wbase + call_rva);
    if (!is_committed(site) || !is_committed(site + 4) || site[0] != 0xE8u)
        return;

    int32_t cur_rel = 0;
    memcpy(&cur_rel, site + 1, sizeof(cur_rel));
    uintptr_t cur_target = (uintptr_t)site + 5u + (uintptr_t)(intptr_t)cur_rel;
    if (cur_target == (uintptr_t)hook) {
        if (out_real && !*out_real)
            *out_real = (void *)(wbase + target_rva);
        return;
    }

    uintptr_t expected = wbase + target_rva;
    if (!game_verify_e8_call(site, expected))
        return;

    if (out_real)
        *out_real = (void *)expected;

    int32_t new_rel = (int32_t)((intptr_t)hook - (intptr_t)(site + 5u));
    DWORD old_prot = 0;
    if (VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
        memcpy(site + 1, &new_rel, sizeof(new_rel));
        VirtualProtect(site, 5, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), site, 5);
    }
}

/* Двухпроходный кэш масок непрозрачности для NGB, рисуемых на vrt_3d (углы визора, шкалы) */
static const NgbOpqEntry *get_or_extract_ngb_opacity(void *vrt3d, void *ngb)
{
    if (!ngb || !is_committed(ngb) || !resolve_ngi32_exports())
        return NULL;

    for (int i = 0; i < g_ngb_cache_cnt; ++i) {
        if (g_ngb_cache[i].ngb == ngb)
            return &g_ngb_cache[i];
    }

    if (g_ngb_cache_cnt >= NGB_OPQ_CACHE_MAX)
        return NULL;

    const int16_t *nbb = (const int16_t *)ngb;
    int rx = (int)nbb[0];
    int ry = (int)nbb[1];
    int rw = (int)nbb[2] - rx + 1;
    int rh = (int)nbb[3] - ry + 1;
    if (rw <= 0 || rh <= 0 || (size_t)rw * (size_t)rh > sizeof(g_ngb_tmp_p0))
        return NULL;
    size_t sz = (size_t)rw * (size_t)rh;
    if (g_ngb_pool_used + sz > NGB_OPQ_POOL_BYTES)
        return NULL;

    HDC hdc = *(HDC *)((const BYTE *)vrt3d + ngi_vrt_off_hdc());
    if (!hdc)
        return NULL;

    int bind_x = (rx < 0) ? 0 : (rx & ~3);
    int bind_y = (ry < 0) ? 0 : ry;
    int bind_w = ((rx + rw - bind_x) + 3) & ~3;
    if (bind_w < 4) bind_w = 4;
    int bind_h = (ry + rh) - bind_y;
    if (bind_h < 1) bind_h = 1;

    void *tmp = ngi_vrtBind(hdc, bind_x, bind_y, bind_w, bind_h, 0);
    if (!tmp)
        return NULL;

    int vw = *(const int *)((const BYTE *)tmp + 0x7Cu);
    int vh = *(const int *)((const BYTE *)tmp + 0x80u);
    BYTE *bits = *(BYTE *const *)((const BYTE *)tmp + 0x4Cu);
    int off_x = rx - bind_x;
    int off_y = ry - bind_y;
    BOOL ok = (bits != NULL && off_x >= 0 && off_y >= 0 && off_x + rw <= vw && off_y + rh <= vh);

    if (ok) {
        size_t vsz = (size_t)vw * (size_t)vh;
        memset(bits, 0x00, vsz);
        ngi_vrtPutNgb(tmp, ngb);
        for (int y = 0; y < rh; ++y)
            memcpy(g_ngb_tmp_p0 + (size_t)y * (size_t)rw,
                   bits + (size_t)(off_y + y) * (size_t)vw + (size_t)off_x, (size_t)rw);

        memset(bits, 0xFF, vsz);
        ngi_vrtPutNgb(tmp, ngb);
        for (int y = 0; y < rh; ++y)
            memcpy(g_ngb_tmp_pff + (size_t)y * (size_t)rw,
                   bits + (size_t)(off_y + y) * (size_t)vw + (size_t)off_x, (size_t)rw);
    }

    ngi_vrtUnbind(tmp);
    if (!ok)
        return NULL;

    BYTE *dst_opq = g_ngb_pool + g_ngb_pool_used;
    g_ngb_pool_used += sz;
    for (size_t i = 0; i < sz; ++i)
        dst_opq[i] = (g_ngb_tmp_pff[i] == g_ngb_tmp_p0[i]) ? 1u : 0u;

    NgbOpqEntry *ent = &g_ngb_cache[g_ngb_cache_cnt++];
    ent->ngb = ngb;
    ent->rw  = rw;
    ent->rh  = rh;
    ent->opq = dst_opq;
    return ent;
}

/* ==================== Публичный API ==================== */

void walk3d_hires_on_enter(uintptr_t wbase)
{
    ensure_cs_init();
    g_wbase = wbase;
    space_hires_ensure_ngi32_patched();
    ngi_3d_install_ngi_hooks();

    if (wbase) {
        patch_w3d_iat_slot(wbase, W3D_RVA_IAT_N3DPRIMITIVE,       (void *)hook_w3d_n3dPrimitive,       (void **)&real_w3d_n3dPrimitive);
        patch_w3d_iat_slot(wbase, W3D_RVA_IAT_N3DCLEARBUFFERS,    (void *)hook_w3d_n3dClearBuffers,    (void **)&real_w3d_n3dClearBuffers);
        patch_w3d_iat_slot(wbase, W3D_RVA_IAT_VRTLINE,            (void *)hook_w3d_vrtLine,            (void **)&real_w3d_vrtLine);
        patch_w3d_iat_slot(wbase, W3D_RVA_IAT_VRTPUTSHADEDNGB,    (void *)hook_w3d_vrtPutShadedNgb,    (void **)&real_w3d_vrtPutShadedNgb);
        patch_w3d_iat_slot(wbase, W3D_RVA_IAT_RSLOADMULTITEXTURE, (void *)hook_w3d_rsLoadMultiTexture, (void **)&real_w3d_rsLoadMultiTexture);
        if (!game_is_walk3d_jul97()) {
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_RENDER_OBJ_1, W3D_RVA_FN_RENDER_OBJ,   (void *)hook_w3d_render_obj,        (void **)&real_w3d_render_obj);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_RENDER_OBJ_2, W3D_RVA_FN_RENDER_OBJ,   (void *)hook_w3d_render_obj,        (void **)&real_w3d_render_obj);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_ELEV_FLOOR_1, W3D_RVA_FN_RENDER_FLOOR, (void *)hook_w3d_render_elev_floor, (void **)&real_w3d_render_elev_floor);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_ELEV_FLOOR_2, W3D_RVA_FN_RENDER_FLOOR, (void *)hook_w3d_render_elev_floor, (void **)&real_w3d_render_elev_floor);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_ELEV_FLOOR_3, W3D_RVA_FN_RENDER_FLOOR, (void *)hook_w3d_render_elev_floor, (void **)&real_w3d_render_elev_floor);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_ELEV_FLOOR_4, W3D_RVA_FN_RENDER_FLOOR, (void *)hook_w3d_render_elev_floor, (void **)&real_w3d_render_elev_floor);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_ELEV_WALL_1,  W3D_RVA_FN_RENDER_WALL,  (void *)hook_w3d_render_elev_wall,  (void **)&real_w3d_render_elev_wall);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_ELEV_WALL_2,  W3D_RVA_FN_RENDER_WALL,  (void *)hook_w3d_render_elev_wall,  (void **)&real_w3d_render_elev_wall);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_DOOR_WALL_1,  W3D_RVA_FN_RENDER_WALL,  (void *)hook_w3d_render_door_wall,  (void **)&real_w3d_render_door_wall);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_DOOR_WALL_2,  W3D_RVA_FN_RENDER_WALL,  (void *)hook_w3d_render_door_wall,  (void **)&real_w3d_render_door_wall);
        } else {
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_RENDER_OBJ_1, W3D_RVA_FN_RENDER_OBJ,   (void *)hook_w3d_render_obj,              (void **)&real_w3d_render_obj);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_RENDER_OBJ_2, W3D_RVA_FN_RENDER_OBJ,   (void *)hook_w3d_render_obj,              (void **)&real_w3d_render_obj);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_ELEV_FLOOR_1, W3D_RVA_FN_RENDER_FLOOR, (void *)hook_w3d_render_elev_floor_jul97, (void **)&real_w3d_render_elev_floor_jul97);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_ELEV_FLOOR_3, W3D_RVA_FN_RENDER_FLOOR, (void *)hook_w3d_render_elev_floor_jul97, (void **)&real_w3d_render_elev_floor_jul97);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_ELEV_WALL_1,  W3D_RVA_FN_RENDER_WALL,  (void *)hook_w3d_render_elev_wall_jul97,  (void **)&real_w3d_render_elev_wall_jul97);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_ELEV_WALL_2,  W3D_RVA_FN_RENDER_WALL,  (void *)hook_w3d_render_elev_wall_jul97,  (void **)&real_w3d_render_elev_wall_jul97);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_DOOR_WALL_1,  W3D_RVA_FN_RENDER_WALL,  (void *)hook_w3d_render_door_wall_jul97,  (void **)&real_w3d_render_door_wall_jul97);
            patch_w3d_e8_call(wbase, W3D_RVA_CALL_DOOR_WALL_2,  W3D_RVA_FN_RENDER_WALL,  (void *)hook_w3d_render_door_wall_jul97,  (void **)&real_w3d_render_door_wall_jul97);
        }
    }
    reset_w3d_vtx_snapshot();

    EnterCriticalSection(&g_w3d_cs);
    g_ngb_cache_cnt = 0;
    g_ngb_pool_used = 0;
    g_pause_overlay = FALSE;
    SetRectEmpty(&g_pause_rc);
    memset(g_hud_mask, 0, sizeof(g_hud_mask));
    memset(g_hud_mask_draw, 0, sizeof(g_hud_mask_draw));
    g_frame_prepared = FALSE;
    g_frame_dirty = FALSE;
    g_hi_has_frame = FALSE;
    g_gpu_has_frame = FALSE;
    g_gpu_frame_dirty = FALSE;
    ngi_d3d9_discard_scene_3d();
    LeaveCriticalSection(&g_w3d_cs);
    frame_interp_invalidate();

    g_w3d_active = TRUE;
}

void walk3d_hires_on_exit(void)
{
    g_w3d_active = FALSE;
    frame_interp_invalidate();
    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    destroy_vrt_hi_locked();
    g_gpu_has_frame = FALSE;
    g_gpu_frame_dirty = FALSE;
    reset_w3d_vtx_snapshot();
    ngi_d3d9_discard_scene_3d();
    g_ngb_cache_cnt = 0;
    g_ngb_pool_used = 0;
    g_pause_overlay = FALSE;
    SetRectEmpty(&g_pause_rc);
    memset(g_hud_mask, 0, sizeof(g_hud_mask));
    memset(g_hud_mask_draw, 0, sizeof(g_hud_mask_draw));
    LeaveCriticalSection(&g_w3d_cs);
}

void walk3d_hires_sync_config(void)
{
    if (!g_w3d_active)
        return;
    int tw = 0, th = 0, lo_w = 640;
    BOOL want = get_target_hires_size(&tw, &th, &lo_w);
    int gw = 0, gh = 0, glo = 640;
    BOOL want_gpu = use_w3d_gpu_3d(&gw, &gh, &glo);

    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    if (g_w3d_vrt_hi && (!want || want_gpu || tw != g_hi_w || th != g_hi_h || lo_w != g_hi_lo_w)) {
        destroy_vrt_hi_locked();
        g_ngb_cache_cnt = 0;
        g_ngb_pool_used = 0;
    }
    if (!want_gpu || gw != g_gpu_w || gh != g_gpu_h || glo != g_gpu_lo_w) {
        if (g_gpu_has_frame || g_gpu_w > 0 || ngi_d3d9_in_scene_3d() || ngi_d3d9_has_frame_3d()) {
            g_gpu_has_frame = FALSE;
            g_gpu_frame_dirty = FALSE;
            g_gpu_w = 0;
            g_gpu_h = 0;
            ngi_d3d9_discard_scene_3d();
            frame_interp_invalidate();
        }
    }
    LeaveCriticalSection(&g_w3d_cs);
}

void walk3d_hires_invalidate_frame(void)
{
    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    g_hi_has_frame = FALSE;
    g_frame_dirty = FALSE;
    g_gpu_has_frame = FALSE;
    g_gpu_frame_dirty = FALSE;
    reset_w3d_vtx_snapshot();
    ngi_d3d9_discard_scene_3d();
    g_frame_prepared = FALSE;
    memset(g_hud_mask, 0, sizeof(g_hud_mask));
    memset(g_hud_mask_draw, 0, sizeof(g_hud_mask_draw));
    LeaveCriticalSection(&g_w3d_cs);
    frame_interp_invalidate();
}

void walk3d_hires_on_vrt_unbind(void *vrt)
{
    if (!vrt)
        return;
    if (vrt == get_w3d_vrt3d()) {
        ensure_cs_init();
        EnterCriticalSection(&g_w3d_cs);
        destroy_vrt_hi_locked();
        g_gpu_has_frame = FALSE;
        g_gpu_frame_dirty = FALSE;
        reset_w3d_vtx_snapshot();
        ngi_d3d9_discard_scene_3d();
        memset(g_hud_mask, 0, sizeof(g_hud_mask));
        memset(g_hud_mask_draw, 0, sizeof(g_hud_mask_draw));
        LeaveCriticalSection(&g_w3d_cs);
        frame_interp_invalidate();
    }
}

void walk3d_hires_on_vrt_flush(void *vrt)
{
    if (!g_w3d_active || !vrt || !is_committed(vrt))
        return;

    if (vrt == get_w3d_vrt3d()) {
        if (g_w3d_vrt_hi && g_frame_dirty) {
            snapshot_w3d_vrt_hi_pixels();
            g_frame_dirty = FALSE;
        }
        if (g_frame_prepared) {
            ensure_cs_init();
            EnterCriticalSection(&g_w3d_cs);
            memcpy(g_hud_mask, g_hud_mask_draw, sizeof(g_hud_mask));
            LeaveCriticalSection(&g_w3d_cs);
            g_frame_prepared = FALSE;
        }
        return;
    }

    if (!g_frame_prepared && !g_hi_has_frame)
        return;

    DWORD magic = *(const DWORD *)vrt;
    if (magic != 0x74726956u)
        return;

    int off_x = -(*(const int *)((const BYTE *)vrt + ngi_vrt_off_x()));
    int off_y = -(*(const int *)((const BYTE *)vrt + ngi_vrt_off_y()));
    int sx0 = off_x + *(const int *)((const BYTE *)vrt + 0x5Cu);
    int sy0 = off_y + *(const int *)((const BYTE *)vrt + 0x60u);
    int sx1 = off_x + *(const int *)((const BYTE *)vrt + 0x64u);
    int sy1 = off_y + *(const int *)((const BYTE *)vrt + 0x68u);
    mark_mask_rect_val(g_hud_mask_draw, sx0, sy0, sx1, sy1, 0u);
    if (!g_frame_prepared)
        mark_mask_rect_val(g_hud_mask, sx0, sy0, sx1, sy1, 0u);
}

void walk3d_hires_mark_opaque_bitmap(int sx0, int sy0, int w, int h, const BYTE *opq, int opq_stride)
{
    if (!g_frame_prepared || !opq || w <= 0 || h <= 0)
        return;

    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    for (int y = 0; y < h; ++y) {
        int dy = sy0 + y;
        if (dy < 0 || dy >= 480)
            continue;
        const BYTE *orow = opq + (size_t)y * (size_t)opq_stride;
        BYTE *mrow = g_hud_mask_draw + (size_t)dy * WIDE_MAX_W;
        for (int x = 0; x < w; ++x) {
            int dx = sx0 + x;
            if (dx >= 0 && dx < WIDE_MAX_W && orow[x] != 0u)
                mrow[dx] = 0u;
        }
    }
    LeaveCriticalSection(&g_w3d_cs);
}

void walk3d_hires_on_vrt3d_put_ngb(void *vrt, void *ngb)
{
    if (!g_frame_prepared || !vrt || !ngb || vrt != get_w3d_vrt3d() ||
        !is_committed(vrt) || !is_committed(ngb))
        return;

    const int16_t *nbb = (const int16_t *)ngb;
    int org_x = *(const int *)((const BYTE *)vrt + 0x04u);
    int org_y = *(const int *)((const BYTE *)vrt + 0x08u);
    int sx0 = org_x + (int)nbb[0];
    int sy0 = org_y + (int)nbb[1];

    const NgbOpqEntry *ent = get_or_extract_ngb_opacity(vrt, ngb);
    if (ent) {
        int bx0 = sx0;
        int by0 = sy0;
        int bx1 = sx0 + ent->rw - 1;
        int by1 = sy0 + ent->rh - 1;
        if (!clamp_vrt_bbox(vrt, &bx0, &by0, &bx1, &by1))
            return;

        ensure_cs_init();
        EnterCriticalSection(&g_w3d_cs);
        for (int y = by0; y <= by1; ++y) {
            const BYTE *orow = ent->opq + (size_t)(y - sy0) * (size_t)ent->rw;
            BYTE *mrow = g_hud_mask_draw + (size_t)y * WIDE_MAX_W;
            for (int x = bx0; x <= bx1; ++x) {
                if (orow[x - sx0] != 0u)
                    mrow[x] = 0u;
            }
        }
        LeaveCriticalSection(&g_w3d_cs);
        return;
    }

    int bx0 = sx0;
    int by0 = sy0;
    int bx1 = org_x + (int)nbb[2];
    int by1 = org_y + (int)nbb[3];
    if (!clamp_vrt_bbox(vrt, &bx0, &by0, &bx1, &by1))
        return;

    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    for (int y = by0; y <= by1; ++y) {
        const BYTE *rptr = *(const BYTE *const *)((const BYTE *)vrt + ngi_vrt_off_rows() + (size_t)y * 16u);
        BYTE *mrow = g_hud_mask_draw + (size_t)y * WIDE_MAX_W;
        if (!rptr)
            continue;
        for (int x = bx0; x <= bx1; ++x) {
            if (rptr[x] != 0u)
                mrow[x] = 0u;
        }
    }
    LeaveCriticalSection(&g_w3d_cs);
}

BOOL walk3d_hires_on_vrt3d_rectangle(void *vrt, uintptr_t ret_addr, int color,
                                     int x0, int y0, int x1, int y1)
{
    if (!g_w3d_active || !vrt || vrt != get_w3d_vrt3d() || !is_committed(vrt))
        return FALSE;

    if (g_wbase &&
        (ret_addr == g_wbase + W3D_RVA_RET_WATER_RECT_1 ||
         ret_addr == g_wbase + W3D_RVA_RET_WATER_RECT_2)) {
        if (frame_interp_w3d_is_recording() && g_gpu_w > 0 && g_gpu_h > 0) {
            frame_interp_w3d_record_screen_rect(vrt, color, x0, y0, x1, y1,
                                                g_gpu_w, g_gpu_h, g_gpu_lo_w, 480, 0.9999f);
            g_gpu_has_frame = TRUE;
            g_gpu_frame_dirty = TRUE;
            return TRUE;
        }
        if (ngi_d3d9_in_scene_3d() && g_gpu_w > 0 && g_gpu_h > 0) {
            ngi_3d_submit_screen_rect(vrt, color, x0, y0, x1, y1,
                                      g_gpu_w, g_gpu_h, g_gpu_lo_w, 480, 0.9999f);
            g_gpu_has_frame = TRUE;
            g_gpu_frame_dirty = TRUE;
            return TRUE;
        }
        if (g_w3d_vrt_hi && ngi_vrtRectangle) {
            sync_hi_camera_and_state(vrt);
            double sx = (double)g_hi_w / (double)g_hi_lo_w;
            double sy = (double)g_hi_h / 480.0;
            int org_x = *(const int *)((const BYTE *)vrt + 0x04u);
            int org_y = *(const int *)((const BYTE *)vrt + 0x08u);
            int hx0 = (int)floor((double)(x0 + org_x) * sx + 0.5);
            int hy0 = (int)floor((double)(y0 + org_y) * sy + 0.5);
            int hx1 = (int)floor((double)(x1 + org_x + 1) * sx + 0.5) - 1;
            int hy1 = (int)floor((double)(y1 + org_y + 1) * sy + 0.5) - 1;
            if (hx1 < hx0) hx1 = hx0;
            if (hy1 < hy0) hy1 = hy0;
            ngi_vrtRectangle(g_w3d_vrt_hi, color, hx0, hy0, hx1, hy1);
            g_frame_dirty = TRUE;
            return TRUE;
        }
        return FALSE;
    }

    if (!g_frame_prepared)
        return FALSE;

    int org_x = *(const int *)((const BYTE *)vrt + 0x04u);
    int org_y = *(const int *)((const BYTE *)vrt + 0x08u);
    int bx0 = ((x0 < x1) ? x0 : x1) + org_x;
    int bx1 = ((x0 > x1) ? x0 : x1) + org_x;
    int by0 = ((y0 < y1) ? y0 : y1) + org_y;
    int by1 = ((y0 > y1) ? y0 : y1) + org_y;
    if (!clamp_vrt_bbox(vrt, &bx0, &by0, &bx1, &by1))
        return FALSE;

    void *fade_tbl = *(void *const *)((const BYTE *)vrt + 0x58u);
    BOOL is_shaded = ((color & 0x10000) == 0 && fade_tbl != NULL);
    mark_mask_rect_val(g_hud_mask_draw, bx0, by0, bx1, by1, is_shaded ? 2u : 0u);
    return FALSE;
}

BOOL walk3d_hires_begin_vrt3d_text_diff(void *vrt, int bx0, int by0, int bx1, int by1)
{
    if (!g_frame_prepared || !vrt || vrt != get_w3d_vrt3d() ||
        !clamp_vrt_bbox(vrt, &bx0, &by0, &bx1, &by1))
        return FALSE;

    size_t span = (size_t)(bx1 - bx0 + 1);
    for (int y = by0; y <= by1; ++y) {
        const BYTE *rptr = *(const BYTE *const *)((const BYTE *)vrt + ngi_vrt_off_rows() + (size_t)y * 16u);
        BYTE *drow = g_diff_snap + (size_t)y * WIDE_MAX_W + bx0;
        if (rptr)
            memcpy(drow, rptr + bx0, span);
        else
            memset(drow, 0, span);
    }
    return TRUE;
}

void walk3d_hires_end_vrt3d_text_diff(void *vrt, int bx0, int by0, int bx1, int by1)
{
    if (!vrt || vrt != get_w3d_vrt3d() || !clamp_vrt_bbox(vrt, &bx0, &by0, &bx1, &by1))
        return;

    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    for (int y = by0; y <= by1; ++y) {
        const BYTE *rptr = *(const BYTE *const *)((const BYTE *)vrt + ngi_vrt_off_rows() + (size_t)y * 16u);
        const BYTE *drow = g_diff_snap + (size_t)y * WIDE_MAX_W;
        BYTE *mrow = g_hud_mask_draw + (size_t)y * WIDE_MAX_W;
        if (!rptr)
            continue;
        for (int x = bx0; x <= bx1; ++x) {
            if (rptr[x] != drow[x])
                mrow[x] = 0u;
        }
    }
    LeaveCriticalSection(&g_w3d_cs);
}

void walk3d_hires_begin_pause_overlay(void)
{
    if (!g_w3d_active)
        return;
    reset_w3d_vtx_snapshot();
    frame_interp_invalidate();

    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    int gw = 0, gh = 0, glo = 0;
    BOOL have_frame = g_hi_has_frame || (use_w3d_gpu_3d(&gw, &gh, &glo) && ngi_d3d9_has_frame_3d());
    if (have_frame && resolve_ngi32_exports() && ngi_ngiGetPalette) {
        const BYTE *pal = ngi_ngiGetPalette();
        if (pal && is_committed(pal)) {
            g_frozen_pal[0] = 0xFF000000u;
            for (int i = 1; i < 256; ++i) {
                const BYTE *e = pal + (size_t)i * 4u;
                g_frozen_pal[i] = 0xFF000000u | ((DWORD)e[0] << 16) | ((DWORD)e[1] << 8) | (DWORD)e[2];
            }
            g_pause_overlay = TRUE;
        }
    }
    LeaveCriticalSection(&g_w3d_cs);
}

void walk3d_hires_set_pause_rect(int x0, int y0, int x1, int y1)
{
    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    SetRect(&g_pause_rc, x0, y0, x1, y1);
    LeaveCriticalSection(&g_w3d_cs);
}

void walk3d_hires_end_pause_overlay(void)
{
    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    g_pause_overlay = FALSE;
    SetRectEmpty(&g_pause_rc);
    LeaveCriticalSection(&g_w3d_cs);
}

static __inline DWORD blend_shaded_bgra(DWORD fg, DWORD bg)
{
    DWORD r = ((fg >> 16) & 0xFFu) + ((bg >> 17) & 0x7Fu);
    DWORD g = ((fg >>  8) & 0xFFu) + ((bg >>  9) & 0x7Fu);
    DWORD b = ( fg        & 0xFFu) + ((bg >>  1) & 0x7Fu);
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static __inline DWORD sample_hi_box_bgra(const BYTE *snap, int sw, const DWORD *pal_bgra,
                                         int hx0, int hx1, int hy0, int hy1)
{
    static const DWORD k_recip16[17] = {
        0u, 65536u, 32768u, 21846u, 16384u, 13108u, 10923u, 9363u, 8192u,
        7282u, 6554u, 5958u, 5462u, 5042u, 4682u, 4370u, 4096u
    };
    DWORD rb = 0, g = 0, cnt = 0;
    for (int hy = hy0; hy < hy1; ++hy) {
        const BYTE *row = snap + (size_t)hy * (size_t)sw;
        for (int hx = hx0; hx < hx1; ++hx) {
            DWORD c = pal_bgra[row[hx]];
            rb += c & 0x00FF00FFu;
            g  += c & 0x0000FF00u;
            ++cnt;
        }
    }
    if (cnt <= 1u)
        return pal_bgra[snap[(size_t)hy0 * (size_t)sw + (size_t)hx0]];
    if (cnt == 4u)
        return 0xFF000000u | ((rb >> 2) & 0x00FF00FFu) | ((g >> 2) & 0x0000FF00u);
    if (cnt == 2u)
        return 0xFF000000u | ((rb >> 1) & 0x00FF00FFu) | ((g >> 1) & 0x0000FF00u);
    DWORD m  = k_recip16[cnt <= 16u ? cnt : 16u];
    DWORD sr = ((rb >> 16) * m) >> 16;
    DWORD sg = ((g >> 8) * m) >> 16;
    DWORD sb = ((rb & 0xFFFFu) * m) >> 16;
    return 0xFF000000u | (sr << 16) | (sg << 8) | sb;
}

BOOL walk3d_hires_present_d3d9(HWND hwnd, const DWORD *lo_bgra, DWORD lo_pitch_px,
                               DWORD pres_w, const RECT *vp)
{
    if (!g_w3d_active || !hwnd || !lo_bgra || pres_w == 0u || pres_w > WIDE_MAX_W)
        return FALSE;
    if (walk3d_16x9_is_terminal_active() || get_w3d_helmet_mode() == 0) {
        if (ngi_d3d9_in_scene_3d() || ngi_d3d9_has_frame_3d())
            ngi_d3d9_discard_scene_3d();
        frame_interp_invalidate();
        return FALSE;
    }
    VideoConfig cfg;
    video_config_get(&cfg);
    if (cfg.renderer != VIDEO_RENDERER_D3D9 || !ngi_d3d9_is_supported())
        return FALSE;

    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    if (!g_gpu_has_frame || g_gpu_lo_w != (int)pres_w || g_gpu_w <= 0 || g_gpu_h <= 0 ||
        (!ngi_d3d9_in_scene_3d() && !ngi_d3d9_has_frame_3d() && !g_gpu_frame_dirty)) {
        LeaveCriticalSection(&g_w3d_cs);
        return FALSE;
    }
    if (g_gpu_frame_dirty && frame_interp_w3d_has_pending_rec()) {
        g_w3d_vtx_snapped_frame = FALSE;
        if (!frame_interp_w3d_commit_and_render(hwnd, g_gpu_w, g_gpu_h, g_gpu_lo_w, 480)) {
            g_gpu_frame_dirty = FALSE;
            LeaveCriticalSection(&g_w3d_cs);
            return FALSE;
        }
        g_gpu_frame_dirty = FALSE;
    }

    int xoff = walk3d_16x9_get_xoff();
    BOOL has_pause = g_pause_overlay && (g_pause_rc.right > g_pause_rc.left) && (g_pause_rc.bottom > g_pause_rc.top);
    int px0 = g_pause_rc.left + xoff;
    int px1 = g_pause_rc.right + xoff;
    int py0 = g_pause_rc.top;
    int py1 = g_pause_rc.bottom;

    for (int ly = 0; ly < 480; ++ly) {
        BOOL in_pause_y   = has_pause && (ly >= py0 && ly < py1);
        const BYTE  *mrow = g_hud_mask + (size_t)ly * WIDE_MAX_W;
        const DWORD *hrow = lo_bgra + (size_t)ly * (size_t)lo_pitch_px;
        DWORD *drow       = g_gpu_ui_argb + (size_t)ly * (size_t)pres_w;

        for (DWORD lx = 0; lx < pres_w; ++lx) {
            if (in_pause_y && (int)lx >= px0 && (int)lx < px1) {
                drow[lx] = (hrow[lx] & 0x00FFFFFFu) | 0xFF000000u;
                continue;
            }
            BYTE m = mrow[lx];
            if (m == 0u)
                drow[lx] = (hrow[lx] & 0x00FFFFFFu) | 0xFF000000u;
            else if (m == 1u)
                drow[lx] = 0x00000000u;
            else
                drow[lx] = (hrow[lx] & 0x00FFFFFFu) | 0x80000000u;
        }
    }
    LeaveCriticalSection(&g_w3d_cs);

    return ngi_d3d9_present_3d_with_ui(hwnd, g_gpu_ui_argb, pres_w, pres_w, 480u, vp);
}

BOOL walk3d_hires_composite(const DWORD *lo_bgra, DWORD lo_pitch_px, DWORD pres_w,
                            DWORD vp_w, DWORD vp_h,
                            DWORD **out_bgra, DWORD *out_w, DWORD *out_h)
{
    if (!g_w3d_active || !lo_bgra || !out_bgra || !out_w || !out_h || pres_w > WIDE_MAX_W)
        return FALSE;
    if (walk3d_16x9_is_terminal_active() || get_w3d_helmet_mode() == 0)
        return FALSE;
    if (!resolve_ngi32_exports() || !ngi_ngiGetPalette)
        return FALSE;

    ensure_cs_init();
    EnterCriticalSection(&g_w3d_cs);
    if (!g_hi_has_frame || !g_hi_pixels_snap ||
        g_hi_snap_lo_w != (int)pres_w || g_hi_snap_w <= 0 || g_hi_snap_h <= 0) {
        LeaveCriticalSection(&g_w3d_cs);
        return FALSE;
    }

    int sw = g_hi_snap_w;
    int sh = g_hi_snap_h;
    int ow = (vp_w > 0u && vp_w <= 8192u) ? (int)vp_w : sw;
    int oh = (vp_h > 0u && vp_h <= 4320u) ? (int)vp_h : sh;

    if (!ensure_out_bgra_locked(ow, oh) ||
        !ensure_lo_x_lut_locked(ow, (int)pres_w) ||
        !ensure_hi_x_lut_locked(ow, sw)) {
        LeaveCriticalSection(&g_w3d_cs);
        return FALSE;
    }

    DWORD pal_bgra[256];
    if (g_pause_overlay) {
        memcpy(pal_bgra, g_frozen_pal, sizeof(pal_bgra));
    } else {
        const BYTE *pal = ngi_ngiGetPalette();
        if (!pal || !is_committed(pal)) {
            LeaveCriticalSection(&g_w3d_cs);
            return FALSE;
        }
        pal_bgra[0] = 0xFF000000u;
        for (int i = 1; i < 256; ++i) {
            const BYTE *e = pal + (size_t)i * 4u;
            pal_bgra[i] = 0xFF000000u | ((DWORD)e[0] << 16) | ((DWORD)e[1] << 8) | (DWORD)e[2];
        }
    }

    int xoff = walk3d_16x9_get_xoff();
    BOOL has_pause = g_pause_overlay && (g_pause_rc.right > g_pause_rc.left) && (g_pause_rc.bottom > g_pause_rc.top);
    int px0 = g_pause_rc.left + xoff;
    int px1 = g_pause_rc.right + xoff;
    int py0 = g_pause_rc.top;
    int py1 = g_pause_rc.bottom;

    const uint16_t *x_lo  = g_x_lo_lut;
    const uint16_t *x_hi0 = g_x_hi0_lut;
    const uint16_t *x_hi1 = g_x_hi1_lut;
    BOOL exact_1to1   = (sw == ow && sh == oh);
    BOOL use_box_ssaa = (!exact_1to1 && (sw > ow || sh > oh));

    for (int vy = 0; vy < oh; ++vy) {
        int ly = (int)(((uint32_t)vy * 480u) / (uint32_t)oh);
        if (ly >= 480) ly = 479;
        BOOL in_pause_y   = has_pause && (ly >= py0 && ly < py1);
        const BYTE  *mrow = g_hud_mask + (size_t)ly * WIDE_MAX_W;
        const DWORD *hrow = lo_bgra + (size_t)ly * (size_t)lo_pitch_px;
        DWORD *drow       = g_hi_out_bgra + (size_t)vy * (size_t)ow;

        if (exact_1to1) {
            const BYTE *srow = g_hi_pixels_snap + (size_t)vy * (size_t)sw;
            for (int vx = 0; vx < ow; ++vx) {
                uint16_t lx = x_lo[vx];
                if (in_pause_y && (int)lx >= px0 && (int)lx < px1) {
                    drow[vx] = hrow[lx];
                    continue;
                }
                BYTE m = mrow[lx];
                if (m == 0u) {
                    drow[vx] = hrow[lx];
                } else if (m == 1u) {
                    drow[vx] = pal_bgra[srow[vx]];
                } else {
                    drow[vx] = blend_shaded_bgra(hrow[lx], pal_bgra[srow[vx]]);
                }
            }
        } else if (use_box_ssaa) {
            int hy0 = (int)(((uint32_t)vy * (uint32_t)sh) / (uint32_t)oh);
            int hy1 = (int)(((uint32_t)(vy + 1) * (uint32_t)sh) / (uint32_t)oh);
            if (hy0 >= sh) hy0 = sh - 1;
            if (hy1 <= hy0) hy1 = hy0 + 1;
            if (hy1 > sh) hy1 = sh;
            if (hy1 - hy0 > 4) hy1 = hy0 + 4;

            for (int vx = 0; vx < ow; ++vx) {
                uint16_t lx = x_lo[vx];
                if (in_pause_y && (int)lx >= px0 && (int)lx < px1) {
                    drow[vx] = hrow[lx];
                    continue;
                }
                BYTE m = mrow[lx];
                if (m == 0u) {
                    drow[vx] = hrow[lx];
                } else if (m == 1u) {
                    drow[vx] = sample_hi_box_bgra(g_hi_pixels_snap, sw, pal_bgra,
                                                  x_hi0[vx], x_hi1[vx], hy0, hy1);
                } else {
                    DWORD bg = sample_hi_box_bgra(g_hi_pixels_snap, sw, pal_bgra,
                                                  x_hi0[vx], x_hi1[vx], hy0, hy1);
                    drow[vx] = blend_shaded_bgra(hrow[lx], bg);
                }
            }
        } else {
            int hy = (int)(((uint32_t)vy * (uint32_t)sh) / (uint32_t)oh);
            if (hy >= sh) hy = sh - 1;
            const BYTE *srow = g_hi_pixels_snap + (size_t)hy * (size_t)sw;

            for (int vx = 0; vx < ow; ++vx) {
                uint16_t lx = x_lo[vx];
                if (in_pause_y && (int)lx >= px0 && (int)lx < px1) {
                    drow[vx] = hrow[lx];
                    continue;
                }
                BYTE m = mrow[lx];
                if (m == 0u) {
                    drow[vx] = hrow[lx];
                } else if (m == 1u) {
                    drow[vx] = pal_bgra[srow[x_hi0[vx]]];
                } else {
                    drow[vx] = blend_shaded_bgra(hrow[lx], pal_bgra[srow[x_hi0[vx]]]);
                }
            }
        }
    }

    *out_bgra = g_hi_out_bgra;
    *out_w = (DWORD)ow;
    *out_h = (DWORD)oh;
    LeaveCriticalSection(&g_w3d_cs);
    return TRUE;
}

BOOL walk3d_hires_is_mid_frame(void)
{
    return g_w3d_active && !g_pause_overlay &&
           (g_frame_prepared || ngi_d3d9_in_scene_3d() || frame_interp_w3d_is_recording());
}

BOOL walk3d_hires_is_active_3d(void)
{
    return g_w3d_active && !walk3d_16x9_is_terminal_active() &&
           get_w3d_helmet_mode() != 0 && !g_pause_overlay &&
           !ngi_d3d9_in_scene_3d();
}
