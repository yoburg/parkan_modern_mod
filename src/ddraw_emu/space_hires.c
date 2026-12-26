/*
 * Нативный 3D-рендеринг космоса в целевом разрешении из настроек (до 3840x2160)
 * без изменения размеров 2D-интерфейса, кокпита, прицела, шрифтов и иконок.
 *
 * Архитектура Dual-VRT:
 *  - Патчит фиксированный RasterizerCtx (0xA8F0 -> 0x454F0) в NGI32.DLL, устраняя
 *    переполнения (>640 строк, >320 спанов, >1020 px по X).
 *  - Выделяет отдельный 8-битный буфер g_vrt_hi (hi_w x hi_h) и перенаправляет
 *    в него ТОЛЬКО 3D-геометрию (n3dPrimitive), 3D-спрайты/планеты/выстрелы
 *    (vrtStretchNgb/vrtRotateImageOld) и звёзды с субпиксельной точностью.
 *  - G_VRT_3D (lo_w x 480) и 2D-панели/прицел/меню/логика мыши/автоприцеливания
 *    остаются в 480p координатах; однопроходный композитор накладывает 480p HUD
 *    по маске поверх hi-res 3D кадра.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "space_hires.h"
#include "cockpit_16x9.h"
#include "video_config.h"
#include "walk3d_16x9.h"
#include "ngi_d3d9.h"
#include "ngi_3d_bridge.h"
#include "frame_interp.h"
#include "game_ver.h"

/* Адреса PARKAN.EXE */
#define PARKAN_IAT_N3DPRIMITIVE      PV(0x00445170u)
#define PARKAN_IAT_VRTPUTPIXEL       PV(0x00445184u)
#define PARKAN_IAT_VRTSTRETCHNGB     PV(0x00445188u)
#define PARKAN_IAT_VRTPUTSHADEDNGB   PV(0x0044518Cu)
#define PARKAN_IAT_N3DCLEARBUFFERS   PV(0x00445190u)
#define PARKAN_IAT_VRTSETFADERATIO   PV(0x004451A0u)
#define PARKAN_IAT_VRTSETVIEWPOS     PV(0x004451B4u)
#define PARKAN_IAT_VRTROTATEIMAGEOLD PV(0x004451C0u)
#define PARKAN_IAT_VRTSETFADETABLE   PV(0x004451CCu)
#define PARKAN_IAT_VRTLINE           PV(0x004451D0u)
#define PARKAN_IAT_VRTRECTANGLE      PV(0x004451E8u)
#define PARKAN_IAT_VRTUNBIND         PV(0x004451FCu)
#define PARKAN_IAT_VRTPUTNGB         PV(0x00445204u)

#define PARKAN_CALL_ADV_BILLBOARD    PV(0x00427059u)
#define PARKAN_ADDR_ADV_BILLBOARD    PV(0x0042DCA0u)
#define PARKAN_CALL_RENDER_MESH      PV(0x0043728Eu)
#define PARKAN_ADDR_RENDER_MESH      PV(0x00436110u)
#define PARKAN_CALL_DRAW_STAR_NAV    PV(0x00426B16u)
#define PARKAN_CALL_DRAW_STAR_BG     PV(0x00426D48u)
#define PARKAN_ADDR_DRAW_STAR        PV(0x0042FD60u)
#define PARKAN_CALL_TARGET_BOX_STAR  PV(0x00426C18u)
#define PARKAN_CALL_TARGET_BOX_SHIP  PV(0x004275B6u)
#define PARKAN_CALL_TARGET_BOX_OBJ   PV(0x00427660u)
#define PARKAN_ADDR_TARGET_BOX       PV(0x0042FC90u)
#define PARKAN_RET_HYPERSPACE_FLUSH  PV(0x0041549Au)
#define PARKAN_RET_FADE_RECT         PV(0x0043473Bu)
#define PARKAN_RET_TOOLTIP_RECT      PV(0x004086A9u)
#define PARKAN_RET_TARGET_ICON_1     PV(0x0042704Du)
#define PARKAN_RET_TARGET_ICON_2     PV(0x004273B6u)
#define PARKAN_ADDR_PROJ_SPACE_PTS   PV(0x0042BAA0u)

#define G_GAME_MODE         (*(const volatile DWORD  *)PV(0x0044A7E8u))
#define G_FULLSCREEN_3D     (*(const volatile DWORD  *)PV(0x004AA484u))
#define G_VRT_3D            (*(void *const volatile  *)PV(0x004AA494u))
#define G_MAX_X_PROJ        (*(const volatile int    *)PV(0x0044A814u))
#define G_MAX_Y_PROJ        (*(const volatile int    *)PV(0x0044A818u))
#define G_NUM_STARS         (*(const volatile int    *)PV(0x0044A81Cu))
#define G_FOCAL_D           (*(const volatile double *)PV(0x0049E388u))
#define G_CENTER_X          (*(const volatile int    *)PV(0x0049E5C8u))
#define G_CENTER_Y          (*(const volatile int    *)PV(0x0049E5CCu))
#define G_PROJ_2D_ADDR      PV(0x0049E5F0u)
#define G_PROJ_2D_CNT       (*(volatile int          *)PV(0x004AA4C0u))
#define G_SHAKE_Y           (*(const volatile int    *)PV(0x004AA140u))
#define G_VIS_OBJ_COUNT     (*(const volatile int   *)PV(0x004A5CD8u))
#define G_TARGET_LOCK_ANIM  (*(const volatile int   *)PV(0x004A5B6Cu))
#define G_VIS_OBJ_TABLE_ADDR PV(0x004A6B18u)

#define G_CAM_PTS_ADDR  PV(0x00490618u)
#define G_SPACE_OBJ_ADDR PV(0x00486E4Cu)
#define G_STAR_SIZE_ADDR PV(0x00479A1Cu)
#define G_STAR_NGB_S2_0 PV(0x004A5C78u)
#define G_STAR_NGB_S2_1 PV(0x004A5C7Cu)
#define G_STAR_NGB_S3_0 PV(0x004A5C80u)
#define G_STAR_NGB_S3_1 PV(0x004A5C84u)

#define HIRES_MAX_W     4096
#define HIRES_MAX_H     2160
#define MASK_STACK_MAX  4

#pragma pack(push, 1)
typedef struct {
    float x;
    float y;
    float z;
} ParkanCamPt;
#pragma pack(pop)

/* Типы экспорта и хуков NGI32 / PARKAN */
typedef void *(__stdcall *FnVrtBind)(HDC hdc, int x, int y, int w, int h, int flags);
typedef void  (__stdcall *FnVrtUnbind)(void *vrt);
typedef void  (__stdcall *FnVrtSetViewPos)(void *vrt, void *pos);
typedef void  (__stdcall *FnVrtSetFadeTable)(void *vrt, void *table, int a2, int a3, int a4, int a5);
typedef void  (__stdcall *FnVrtSetCameraParam)(void *vrt, void *cam);
typedef void  (__stdcall *FnVrtSetFadeRatio)(void *vrt, uint32_t ratio_bits);
typedef void  (__stdcall *FnVrtSetBuffer)(void *vrt, int mode);
typedef void  (__stdcall *FnVrtSetClipRect)(void *vrt, int x0, int y0, int x1, int y1);
typedef void  (__stdcall *FnVrtPutPixel)(void *vrt, int color, int x, int y);
typedef void  (__stdcall *FnVrtLine)(void *vrt, int color, DWORD pattern, int x0, int y0, int x1, int y1);
typedef void  (__stdcall *FnVrtRectangle)(void *vrt, int color, int x0, int y0, int x1, int y1);
typedef void  (__stdcall *FnVrtPutNgb)(void *vrt, void *ngb);
typedef void  (__stdcall *FnVrtStretchNgb)(void *vrt, void *ngb, int x, int y, int w, int h);
typedef void  (__stdcall *FnVrtSetRasterMode)(void *vrt, int mode);
typedef void  (__stdcall *FnVrtRotateImageOld)(void *vrt, void *ngb, int angle, int x, int y,
                                               void *pivot, int w, int h);
typedef void  (__stdcall *FnVrtPutShadedNgb)(void *vrt, void *ngb);
typedef void  (__stdcall *FnNgiSetNgbOrigin)(void *ngb, int x, int y);
typedef const BYTE *(__stdcall *FnNgiGetPalette)(void);
typedef void  (__stdcall *FnN3dClearBuffers)(void *vrt, int color, uint32_t z_bits, int flags);
typedef void  (__stdcall *FnN3dPrimitive)(void *vrt, void *verts, int nverts, int arg3,
                                          void *material, int flags);
typedef int   (__stdcall *FnN3dSetSpanNum)(void *vrt, int count);
typedef int   (__cdecl   *FnAdvAnim)(int obj_idx);
typedef void  (__cdecl   *FnDrawStar)(int star_idx, int color, int lo_x, int lo_y);
typedef void  (__cdecl   *FnRenderSpaceMesh)(void *mesh_ptr, int arg1, float x, float y, float z);
typedef void  (__cdecl   *FnDrawTargetBox)(int color_type, int x0, int y0, int x1, int y1, void *vrt);

/* Прямые экспорты NGI32 */
static FnVrtBind         ngi_vrtBind         = NULL;
static FnVrtUnbind       ngi_vrtUnbind       = NULL;
static FnVrtSetViewPos   ngi_vrtSetViewPos   = NULL;
static FnVrtSetFadeTable ngi_vrtSetFadeTable = NULL;
static FnVrtSetCameraParam ngi_vrtSetCameraParam = NULL;
static FnVrtSetFadeRatio ngi_vrtSetFadeRatio = NULL;
static FnVrtSetBuffer    ngi_vrtSetBuffer    = NULL;
static FnVrtSetClipRect  ngi_vrtSetClipRect  = NULL;
static FnVrtPutPixel     ngi_vrtPutPixel     = NULL;
static FnVrtRectangle    ngi_vrtRectangle    = NULL;
static FnVrtStretchNgb   ngi_vrtStretchNgb   = NULL;
static FnVrtSetRasterMode ngi_vrtSetRasterMode = NULL;
static FnVrtRotateImageOld ngi_vrtRotateImageOld = NULL;
static FnVrtPutShadedNgb ngi_vrtPutShadedNgb = NULL;
static FnNgiSetNgbOrigin ngi_ngiSetNgbOrigin = NULL;
static FnNgiGetPalette   ngi_ngiGetPalette   = NULL;
static FnN3dClearBuffers ngi_n3dClearBuffers = NULL;
static FnN3dPrimitive    ngi_n3dPrimitive    = NULL;
static FnN3dSetSpanNum   ngi_n3dSetSpanNum   = NULL;

/* Оригинальные адреса IAT PARKAN.EXE */
static FnN3dPrimitive      real_n3dPrimitive      = NULL;
static FnVrtStretchNgb     real_vrtStretchNgb     = NULL;
static FnVrtRotateImageOld real_vrtRotateImageOld = NULL;
static FnVrtPutShadedNgb   real_vrtPutShadedNgb   = NULL;
static FnN3dClearBuffers   real_n3dClearBuffers   = NULL;
static FnVrtSetFadeRatio   real_vrtSetFadeRatio   = NULL;
static FnVrtSetViewPos     real_vrtSetViewPos     = NULL;
static FnVrtSetFadeTable   real_vrtSetFadeTable   = NULL;
static FnVrtLine           real_vrtLine           = NULL;
static FnVrtRectangle      real_vrtRectangle      = NULL;
static FnVrtUnbind         real_vrtUnbind         = NULL;
static FnVrtPutNgb         real_vrtPutNgb         = NULL;

static CRITICAL_SECTION g_hi_cs;
static BOOL             g_cs_init          = FALSE;
static BOOL             g_init_done        = FALSE;
static BOOL             g_ngi_resolved        = FALSE;
static BOOL             g_ngi_code_patched    = FALSE;
static BOOL             g_ngi_inv_lut_patched = FALSE;

/* Высокоразрешающий VRT и рабочие буферы */
static void            *g_vrt_hi           = NULL;
static int              g_hi_w             = 0;
static int              g_hi_h             = 0;
static int              g_hi_lo_w          = 640;
static int              g_cam_cx           = -1;
static int              g_cam_cy           = -1;
static int              g_cam_fs           = -1;
static int              g_cam_lo_w         = -1;
static int              g_cur_billboard_obj = -1;
static int              g_cur_mesh_obj     = -1;
static int              g_last_rendered_obj = -1;
static int              g_last_star_idx    = -1;
static BOOL             g_hi_frame_dirty   = FALSE;

/* Снимок готового hi-res кадра и однопроходный буфер вывода вьюпорта */
static BYTE            *g_hi_pixels_snap   = NULL;
static size_t           g_hi_snap_cap      = 0;
static DWORD           *g_hi_out_bgra      = NULL;
static size_t           g_hi_out_cap       = 0;
static uint16_t        *g_x_lo_lut         = NULL;
static uint16_t        *g_x_hi0_lut        = NULL;
static uint16_t        *g_x_hi1_lut        = NULL;
static int              g_lo_lut_out_w     = 0;
static int              g_lo_lut_lo_w      = 0;
static int              g_hi_lut_out_w     = 0;
static int              g_hi_lut_hi_w      = 0;
static BOOL             g_hi_has_frame     = FALSE;
static int              g_hi_snap_w        = 0;
static int              g_hi_snap_h        = 0;
static int              g_hi_snap_lo_w     = 0;

/* Состояние аппаратного 3D-рендера D3D9 для космоса */
static int              g_gpu_w            = 0;
static int              g_gpu_h            = 0;
static int              g_gpu_lo_w         = 0;
static BOOL             g_gpu_has_frame    = FALSE;
static BOOL             g_gpu_rec_dirty    = FALSE;
static BOOL             g_gpu_rec_ready    = FALSE;
static BOOL             g_gpu_pending_clear = FALSE;
static int              g_gpu_clear_color  = 0;
static int              g_gpu_clear_flags  = 3;
static DWORD           *g_gpu_ui_bgra      = NULL;
static size_t           g_gpu_ui_cap       = 0;

/* Маски HUD 480p (1120x480): 0=непрозрачный 2D, 1=космос, 2=полупрозрачный спрайт/тултип */
static BYTE             g_hud_mask[WIDE_MAX_W * 480];
static BYTE             g_vrt3d_shaded[WIDE_MAX_W * 480];
static BYTE             g_diff_snap[WIDE_MAX_W * 480];
static BOOL             g_vrt3d_has_shaded = FALSE;

typedef struct {
    int   x, y, w, h;
    BYTE *data;
} MaskSaveEntry;

static MaskSaveEntry    g_mask_stack[MASK_STACK_MAX];
static int              g_mask_depth = 0;

static BOOL is_committed(const void *ptr)
{
    MEMORY_BASIC_INFORMATION mbi;
    return ptr && VirtualQuery(ptr, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT;
}

static void ensure_cs_init(void)
{
    if (!g_cs_init) {
        InitializeCriticalSection(&g_hi_cs);
        g_cs_init = TRUE;
    }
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
    ngi_vrtSetViewPos     = (FnVrtSetViewPos)    GetProcAddress(ngi, "vrtSetViewPos");
    ngi_vrtSetFadeTable   = (FnVrtSetFadeTable)  GetProcAddress(ngi, "vrtSetFadeTable");
    ngi_vrtSetCameraParam = (FnVrtSetCameraParam)GetProcAddress(ngi, "vrtSetCameraParam");
    ngi_vrtSetFadeRatio   = (FnVrtSetFadeRatio)  GetProcAddress(ngi, "vrtSetFadeRatio");
    ngi_vrtSetBuffer      = (FnVrtSetBuffer)     GetProcAddress(ngi, "vrtSetBuffer");
    ngi_vrtSetClipRect    = (FnVrtSetClipRect)   GetProcAddress(ngi, "vrtSetClipRect");
    ngi_vrtPutPixel       = (FnVrtPutPixel)      GetProcAddress(ngi, "vrtPutPixel");
    ngi_vrtRectangle      = (FnVrtRectangle)     GetProcAddress(ngi, "vrtRectangle");
    ngi_vrtStretchNgb     = (FnVrtStretchNgb)    GetProcAddress(ngi, "vrtStretchNgb");
    ngi_vrtSetRasterMode  = (FnVrtSetRasterMode) GetProcAddress(ngi, "vrtSetRasterMode");
    ngi_vrtRotateImageOld = (FnVrtRotateImageOld)GetProcAddress(ngi, "vrtRotateImageOld");
    ngi_vrtPutShadedNgb   = (FnVrtPutShadedNgb)  GetProcAddress(ngi, "vrtPutShadedNgb");
    ngi_ngiSetNgbOrigin   = (FnNgiSetNgbOrigin)  GetProcAddress(ngi, "ngiSetNgbOrigin");
    ngi_ngiGetPalette     = (FnNgiGetPalette)    GetProcAddress(ngi, "ngiGetPalette");
    ngi_n3dClearBuffers   = (FnN3dClearBuffers)  GetProcAddress(ngi, "n3dClearBuffers");
    ngi_n3dPrimitive      = (FnN3dPrimitive)     GetProcAddress(ngi, "n3dPrimitive");
    ngi_n3dSetSpanNum     = (FnN3dSetSpanNum)    GetProcAddress(ngi, "n3dSetSpanNum");

    g_ngi_resolved = TRUE;
    return ngi_vrtBind && ngi_vrtUnbind && ngi_vrtSetViewPos &&
           ngi_vrtSetFadeTable && ngi_vrtSetCameraParam && ngi_vrtSetFadeRatio &&
           ngi_vrtSetBuffer && ngi_vrtSetClipRect && ngi_vrtPutPixel &&
           ngi_vrtStretchNgb && ngi_vrtSetRasterMode && ngi_vrtRotateImageOld &&
           ngi_vrtPutShadedNgb && ngi_ngiSetNgbOrigin && ngi_n3dClearBuffers &&
           ngi_n3dPrimitive && ngi_n3dSetSpanNum;
}

typedef struct {
    DWORD rva;
    DWORD orig_val;
    DWORD new_val;
} NgiImmPatch;

typedef void *(__cdecl *FnNgiMalloc)(size_t sz);
typedef void  (__cdecl *FnNgiFree)(void *ptr);
static FnNgiMalloc g_ngi_malloc_fn = NULL;
static uintptr_t   g_ngi_rot_cont_addr = 0;

/* Безопасный расчёт спанов эллипса для NGI32!vrtRotateImageOld (RVA 0x14720):
 * оригинальный алгоритм средней точки переполняет signed int32 в члене 2*ry*rx^2 при r >= 1024. */
static int __stdcall ngi_rot_build_ellipse_spans(uint32_t *frame, int abs_w, int abs_h, int x0, int y0)
{
    int clip_x0 = (int)frame[0x40u / 4u];
    int clip_y0 = (int)frame[0x44u / 4u];
    int clip_x1 = (int)frame[0x48u / 4u];
    int clip_y1 = (int)frame[0x4Cu / 4u];

    int rx = abs_w >> 1;
    int ry = abs_h >> 1;
    int cx = x0 + rx;
    int cy = y0 + ry;

    frame[0x68u / 4u] = (uint32_t)cx;
    frame[0x60u / 4u] = (uint32_t)cy;

    size_t alloc_rows = (clip_y1 >= 0) ? (size_t)(clip_y1 + 1) : 1u;
    int32_t *spans = g_ngi_malloc_fn ? (int32_t *)g_ngi_malloc_fn(alloc_rows * 16u) : NULL;
    frame[0x5Cu / 4u] = (uint32_t)(uintptr_t)spans;

    int ymin = 0x7FFFFFFE;
    int ymax = (int)0x80000001u;

    if (spans && clip_x0 <= clip_x1 && clip_y0 <= clip_y1 && rx >= 0 && ry >= 0) {
        int ys = cy - ry;
        int ye = cy + ry;
        int y_lo = (clip_y0 < 0) ? 0 : clip_y0;
        if (ys < y_lo) ys = y_lo;
        if (ye > clip_y1) ye = clip_y1;

        for (int y = ys; y <= ye; ++y) {
            int dx;
            if (ry <= 0) {
                dx = rx;
            } else {
                double t = (double)(y - cy) / (double)ry;
                double rem = 1.0 - t * t;
                dx = (rem > 0.0) ? (int)floor((double)rx * sqrt(rem) + 0.5) : 0;
            }
            int xl = cx - dx;
            int xr = cx + dx;
            if (xl < clip_x0) xl = clip_x0;
            if (xr > clip_x1) xr = clip_x1;
            if (xl <= xr) {
                spans[(size_t)y * 4u + 0u] = xl;
                spans[(size_t)y * 4u + 1u] = xr;
                if (y < ymin) ymin = y;
                if (y > ymax) ymax = y;
            }
        }
    }

    frame[0x58u / 4u] = (uint32_t)ymin;
    frame[0x10u / 4u] = (uint32_t)ymax;
    return ymin;
}

static __declspec(naked) void bridge_ngi_rot_ellipse(void)
{
    __asm {
        mov eax, esp
        push ebx /* y0 */
        push esi /* x0 */
        push edi /* abs_h */
        push ebp /* abs_w */
        push eax /* frame */
        call ngi_rot_build_ellipse_spans
        mov ecx, eax
        jmp dword ptr [g_ngi_rot_cont_addr]
    }
}

static void patch_ngi32_rasterizer(void)
{
    if (game_is_ngi32_jun97()) {
        g_ngi_code_patched = TRUE;
        g_ngi_inv_lut_patched = TRUE;
        return;
    }
    if (g_ngi_code_patched && g_ngi_inv_lut_patched)
        return;

    HMODULE ngi = GetModuleHandleA("ngi32.dll");
    if (!ngi)
        return;
    BYTE *base = (BYTE *)ngi;

    if (!g_ngi_code_patched) {
        g_ngi_code_patched = TRUE;

        /* Расширяем RasterizerCtx (0x0A8F0 -> 0x454F0):
         *  - таблица строк полигона: +0x04F0..+0x204EF (4096 строк)
         *  - массив под-спанов (+0x1B000): +0x204F0..+0x404EF (2048 спанов)
         *  - LUT освещения Гуро (+0x36000): +0x404F0..+0x454EF (5120 DWORD, до 20472 px)
         */
        static const NgiImmPatch k_patches[] = {
            { 0x02579u, 0x0A8F0u, 0x454F0u },
            { 0x086FCu, 0x0A8F0u, 0x454F0u },
            { 0x064DEu, 0x05508u, 0x20508u },
            { 0x064E4u, 0x0550Cu, 0x2050Cu },
            { 0x0669Eu, 0x05508u, 0x20508u },
            { 0x066A4u, 0x0550Cu, 0x2050Cu },
            { 0x066D8u, 0x05508u, 0x20508u },
            { 0x06FDEu, 0x05508u, 0x20508u },
            { 0x071F0u, 0x0550Cu, 0x2050Cu },
            { 0x07313u, 0x054F0u, 0x204F0u },
            { 0x07378u, 0x05514u, 0x20514u },
            { 0x074F8u, 0x05508u, 0x20508u },
            { 0x07552u, 0x05508u, 0x20508u },
            { 0x07558u, 0x0550Cu, 0x2050Cu },
            { 0x075ABu, 0x054F0u, 0x204F0u },
            { 0x0797Du, 0x054F0u, 0x204F0u },
            { 0x079AEu, 0x054F0u, 0x204F0u },
            { 0x07C0Bu, 0x05508u, 0x20508u },
            { 0x07C1Eu, 0x0550Cu, 0x2050Cu },
            { 0x07CADu, 0x05508u, 0x20508u },
            { 0x07CBDu, 0x0550Cu, 0x2050Cu },
            { 0x07E34u, 0x05508u, 0x20508u },
            { 0x07E47u, 0x0550Cu, 0x2050Cu },
            { 0x07E73u, 0x05508u, 0x20508u },
            { 0x07E83u, 0x0550Cu, 0x2050Cu },
            { 0x07FCEu, 0x05508u, 0x20508u },
            { 0x07FDEu, 0x0550Cu, 0x2050Cu },
            { 0x080B3u, 0x05508u, 0x20508u },
            { 0x080C3u, 0x0550Cu, 0x2050Cu },
            { 0x081C1u, 0x05508u, 0x20508u },
            { 0x081D1u, 0x0550Cu, 0x2050Cu },
            { 0x0822Au, 0x05508u, 0x20508u },
            { 0x0823Au, 0x0550Cu, 0x2050Cu },
            { 0x083F8u, 0x05508u, 0x20508u },
            { 0x08408u, 0x0550Cu, 0x2050Cu },
            { 0x08436u, 0x05508u, 0x20508u },
            { 0x08446u, 0x0550Cu, 0x2050Cu },
            { 0x06E85u, 0x0A4F0u, 0x404F0u },
            { 0x06EE4u, 0x0A4F0u, 0x404F0u },
            { 0x06F24u, 0x0A4F0u, 0x404F0u },
            { 0x06F55u, 0x0A4F0u, 0x404F0u },
            { 0x06F62u, 0x0A4ECu, 0x404ECu },
            { 0x06F69u, 0x0A4F0u, 0x404F0u },
            /* Порог линейного fallback-пути |d(v.z)/dx| < 7e-7f -> 1e-10f: на 1080p+/4K уклонные стены
             * иначе проваливаются в линейный сканер 10007130 (постоянный z по левому краю спана),
             * что ломает текстуры вдоль диагонали треугольников и на стыках квадов. */
            { 0x230B4u, 0x353BE7A2u, 0x2EDBE6FFu }
        };

        /* Таблица для NGI32.DLL Nov97 (GOG_ENG, размер RasterizerCtx 0x0A850 -> 0x45450) */
        static const NgiImmPatch k_patches_nov97[] = {
            { 0x02629u, 0x0A850u, 0x45450u },
            { 0x07B6Cu, 0x0A850u, 0x45450u },
            { 0x05A1Eu, 0x05464u, 0x20464u },
            { 0x05A24u, 0x05468u, 0x20468u },
            { 0x05BDEu, 0x05464u, 0x20464u },
            { 0x05BE4u, 0x05468u, 0x20468u },
            { 0x05C18u, 0x05464u, 0x20464u },
            { 0x0651Eu, 0x05464u, 0x20464u },
            { 0x06730u, 0x05468u, 0x20468u },
            { 0x06853u, 0x0544Cu, 0x2044Cu },
            { 0x068B8u, 0x05470u, 0x20470u },
            { 0x06A38u, 0x05464u, 0x20464u },
            { 0x06A92u, 0x05464u, 0x20464u },
            { 0x06A98u, 0x05468u, 0x20468u },
            { 0x06AEBu, 0x0544Cu, 0x2044Cu },
            { 0x06EBDu, 0x0544Cu, 0x2044Cu },
            { 0x06EEEu, 0x0544Cu, 0x2044Cu },
            { 0x0714Bu, 0x05464u, 0x20464u },
            { 0x0715Eu, 0x05468u, 0x20468u },
            { 0x071EDu, 0x05464u, 0x20464u },
            { 0x071FDu, 0x05468u, 0x20468u },
            { 0x07374u, 0x05464u, 0x20464u },
            { 0x07387u, 0x05468u, 0x20468u },
            { 0x073B3u, 0x05464u, 0x20464u },
            { 0x073C3u, 0x05468u, 0x20468u },
            { 0x0750Eu, 0x05464u, 0x20464u },
            { 0x0751Eu, 0x05468u, 0x20468u },
            { 0x075F3u, 0x05464u, 0x20464u },
            { 0x07603u, 0x05468u, 0x20468u },
            { 0x07701u, 0x05464u, 0x20464u },
            { 0x07711u, 0x05468u, 0x20468u },
            { 0x0776Au, 0x05464u, 0x20464u },
            { 0x0777Au, 0x05468u, 0x20468u },
            { 0x07938u, 0x05464u, 0x20464u },
            { 0x07948u, 0x05468u, 0x20468u },
            { 0x07976u, 0x05464u, 0x20464u },
            { 0x07986u, 0x05468u, 0x20468u },
            { 0x063C5u, 0x0A44Cu, 0x4044Cu },
            { 0x06424u, 0x0A44Cu, 0x4044Cu },
            { 0x06464u, 0x0A44Cu, 0x4044Cu },
            { 0x06495u, 0x0A44Cu, 0x4044Cu },
            { 0x064A2u, 0x0A448u, 0x40448u },
            { 0x064A9u, 0x0A44Cu, 0x4044Cu },
            { 0x220B4u, 0x353BE7A2u, 0x2EDBE6FFu }
        };

        const NgiImmPatch *patches = game_is_ngi32_nov97() ? k_patches_nov97 : k_patches;
        int count = game_is_ngi32_nov97()
                    ? (int)(sizeof(k_patches_nov97) / sizeof(k_patches_nov97[0]))
                    : (int)(sizeof(k_patches) / sizeof(k_patches[0]));
        for (int i = 0; i < count; ++i) {
            BYTE *target = base + patches[i].rva;
            if (!is_committed(target))
                continue;
            DWORD cur = 0;
            memcpy(&cur, target, sizeof(cur));
            if (cur != patches[i].orig_val)
                continue;
            DWORD old_prot = 0;
            if (VirtualProtect(target, sizeof(DWORD), PAGE_EXECUTE_READWRITE, &old_prot)) {
                memcpy(target, &patches[i].new_val, sizeof(DWORD));
                VirtualProtect(target, sizeof(DWORD), old_prot, &old_prot);
                FlushInstructionCache(GetCurrentProcess(), target, sizeof(DWORD));
            }
        }

        /* Исправляем 32-битное переполнение эллипса в vrtRotateImageOld (RVA 0x14894..0x149EC, Dec97). */
        if (!game_is_ngi32_nov97()) {
            static const BYTE exp_entry[8]  = { 0x33, 0xC0, 0xD1, 0xFF, 0x89, 0x44, 0x24, 0x64 };
            static const BYTE exp_malloc[5] = { 0xE8, 0x18, 0x27, 0x00, 0x00 };
            BYTE *p_entry  = base + 0x14894u;
            BYTE *p_malloc = base + 0x148E3u;
            if (is_committed(p_entry) && is_committed(p_malloc) &&
                memcmp(p_entry, exp_entry, sizeof(exp_entry)) == 0 &&
                memcmp(p_malloc, exp_malloc, sizeof(exp_malloc)) == 0) {
                g_ngi_malloc_fn     = (FnNgiMalloc)(base + 0x17000u);
                g_ngi_rot_cont_addr = (uintptr_t)(base + 0x149ECu);
                DWORD old_prot = 0;
                if (VirtualProtect(p_entry, sizeof(exp_entry), PAGE_EXECUTE_READWRITE, &old_prot)) {
                    int32_t rel = (int32_t)((uintptr_t)bridge_ngi_rot_ellipse - ((uintptr_t)p_entry + 5u));
                    p_entry[0] = 0xE9u;
                    memcpy(p_entry + 1, &rel, sizeof(rel));
                    p_entry[5] = 0x90u;
                    p_entry[6] = 0x90u;
                    p_entry[7] = 0x90u;
                    VirtualProtect(p_entry, sizeof(exp_entry), old_prot, &old_prot);
                    FlushInstructionCache(GetCurrentProcess(), p_entry, sizeof(exp_entry));
                }
            }
        }
    }

    /* Расширяем таблицу обратных величин 1.0f/dx NGI32!ds:[0x100291B8] с 804 до 4200 float
     * для широких текстурированных спанов в 1080p/1440p/4K. Выделяем через malloc самой NGI32,
     * т.к. NGI32!DllMain(DLL_PROCESS_DETACH) освобождает этот указатель через NGI32!free.
     * На первом вызове из DirectDrawCreate ds:[0x100291B8] ещё NULL — повторим позже. */
    if (!g_ngi_inv_lut_patched) {
        enum { NGI_INV_LUT_COUNT = 4200 };
        static const BYTE exp_fn[4] = { 0x8B, 0x44, 0x24, 0x04 };
        float **pp_lut = (float **)(base + NR(0x291B8u));
        BYTE *p_malloc = base + NR(0x17000u);
        BYTE *p_free   = base + NR(0x16FF0u);
        if (is_committed(pp_lut) && is_committed(p_malloc) && is_committed(p_free) &&
            memcmp(p_malloc, exp_fn, sizeof(exp_fn)) == 0 &&
            memcmp(p_free, exp_fn, sizeof(exp_fn)) == 0) {
            float *old_lut = *pp_lut;
            if (old_lut && is_committed(old_lut) && old_lut[0] == 0.0f && old_lut[1] == 1.0f) {
                FnNgiMalloc ngi_malloc = (FnNgiMalloc)p_malloc;
                FnNgiFree   ngi_free   = (FnNgiFree)p_free;
                float *new_lut = (float *)ngi_malloc((size_t)NGI_INV_LUT_COUNT * sizeof(float));
                if (new_lut) {
                    new_lut[0] = 0.0f;
                    for (int i = 1; i < NGI_INV_LUT_COUNT; ++i)
                        new_lut[i] = 1.0f / (float)i;
                    DWORD old_prot = 0;
                    if (VirtualProtect(pp_lut, sizeof(float *), PAGE_READWRITE, &old_prot)) {
                        *pp_lut = new_lut;
                        VirtualProtect(pp_lut, sizeof(float *), old_prot, &old_prot);
                        ngi_free(old_lut);
                        g_ngi_inv_lut_patched = TRUE;
                    } else {
                        ngi_free(new_lut);
                    }
                }
            }
        }
    }
}

void space_hires_ensure_ngi32_patched(void)
{
    patch_ngi32_rasterizer();
}

static BOOL get_target_hires_size_ex(int *out_w, int *out_h, int *out_lo_w, BOOL allow_classic_1x)
{
    VideoConfig cfg;
    video_config_get(&cfg);
    if (game_is_ngi32_jun97() && cfg.renderer != VIDEO_RENDERER_D3D9)
        return FALSE;
    int lo_w = cockpit_16x9_get_surface_w();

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
    if (g_vrt_hi && ngi_vrtUnbind)
        ngi_vrtUnbind(g_vrt_hi);
    g_vrt_hi = NULL;
    g_hi_w = 0;
    g_hi_h = 0;
    g_cam_cx = -1;
    g_cam_cy = -1;
    g_cam_fs = -1;
    g_cam_lo_w = -1;
    g_hi_frame_dirty = FALSE;
    g_hi_has_frame = FALSE;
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

static void sync_hi_camera(BOOL force)
{
    if (!g_vrt_hi || !ngi_vrtSetCameraParam || !ngi_vrtSetClipRect ||
        !is_committed((const void *)PV(0x0049E5C8u)) ||
        !is_committed((const void *)PV(0x004AA484u)))
        return;

    int cx = G_CENTER_X;
    int cy = G_CENTER_Y;
    int fs = (G_FULLSCREEN_3D != 0u) ? 1 : 0;
    if (!force && cx == g_cam_cx && cy == g_cam_cy && fs == g_cam_fs && g_hi_lo_w == g_cam_lo_w)
        return;

    float cam[6];
    cam[0] = (float)(((double)cx + 0.5) * ((double)g_hi_w / (double)g_hi_lo_w) - 0.5);
    cam[1] = (float)(((double)cy + 0.5) * ((double)g_hi_h / 480.0) - 0.5);
    cam[2] = 0.0f;
    cam[3] = 20.0f;
    cam[4] = 500000.0f;
    cam[5] = (float)(639.0 * ((double)g_hi_h / 480.0));
    ngi_vrtSetCameraParam(g_vrt_hi, cam);

    if (fs == 0 && g_hi_lo_w == 640) {
        int cy0 = (62 * g_hi_h) / 480;
        int cy1 = (310 * g_hi_h) / 480 - 1;
        ngi_vrtSetClipRect(g_vrt_hi, 0, cy0, g_hi_w - 1, cy1);
    } else {
        ngi_vrtSetClipRect(g_vrt_hi, 0, 0, g_hi_w - 1, g_hi_h - 1);
    }

    g_cam_cx = cx;
    g_cam_cy = cy;
    g_cam_fs = fs;
    g_cam_lo_w = g_hi_lo_w;
}

static void copy_vrt_transform_and_fade(void *dst_vrt, const void *src_vrt)
{
    memcpy((BYTE *)dst_vrt + 0x30u, (const BYTE *)src_vrt + 0x30u, 0x18u);
    memcpy((BYTE *)dst_vrt + 0xACu, (const BYTE *)src_vrt + 0xACu,
           game_is_ngi32_jun97() ? 0x24u : 0x54u);
    *(DWORD *)((BYTE *)dst_vrt + 0x0Cu)  = *(const DWORD *)((const BYTE *)src_vrt + 0x0Cu);
    *(void **)((BYTE *)dst_vrt + 0x58u)  = *(void *const *)((const BYTE *)src_vrt + 0x58u);
    *((BYTE *)dst_vrt + 0x92u)           = *((const BYTE *)src_vrt + 0x92u);
    *(float *)((BYTE *)dst_vrt + 0xA8u)  = *(const float *)((const BYTE *)src_vrt + 0xA8u);
    *(float *)((BYTE *)dst_vrt + ngi_vrt_off_mip_sel())  = *(const float *)((const BYTE *)src_vrt + ngi_vrt_off_mip_sel());
    *(float *)((BYTE *)dst_vrt + ngi_vrt_off_min_area()) = *(const float *)((const BYTE *)src_vrt + ngi_vrt_off_min_area());
    *(DWORD *)((BYTE *)dst_vrt + ngi_vrt_off_d110())     = *(const DWORD *)((const BYTE *)src_vrt + ngi_vrt_off_d110());
}

static BOOL ensure_vrt_hi(void)
{
    if (!resolve_ngi32_exports())
        return FALSE;
    patch_ngi32_rasterizer();
    if (!is_committed((const void *)PV(0x0044A7E8u)) ||
        !is_committed((const void *)PV(0x004AA494u)))
        return FALSE;
    if (G_GAME_MODE != 1u || G_VRT_3D == NULL ||
        cockpit_16x9_is_non_cockpit() || cockpit_16x9_is_walk3d())
        return FALSE;

    int target_w = 0, target_h = 0, lo_w = 640;
    if (!get_target_hires_size(&target_w, &target_h, &lo_w)) {
        if (g_vrt_hi) {
            ensure_cs_init();
            EnterCriticalSection(&g_hi_cs);
            destroy_vrt_hi_locked();
            LeaveCriticalSection(&g_hi_cs);
        }
        return FALSE;
    }

    g_hi_lo_w = lo_w;
    if (g_vrt_hi && g_hi_w == target_w && g_hi_h == target_h)
        return TRUE;

    void *vrt3d = G_VRT_3D;
    if (!is_committed(vrt3d))
        return FALSE;
    HDC hdc = *(HDC *)((const BYTE *)vrt3d + ngi_vrt_off_hdc());
    if (!hdc)
        return FALSE;

    ensure_cs_init();
    EnterCriticalSection(&g_hi_cs);
    destroy_vrt_hi_locked();

    void *nvrt = ngi_vrtBind(hdc, 0, 0, target_w, target_h, 2);
    if (!nvrt || !ensure_hi_snap_buf_locked(target_w, target_h)) {
        if (nvrt)
            ngi_vrtUnbind(nvrt);
        LeaveCriticalSection(&g_hi_cs);
        return FALSE;
    }

    ngi_vrtSetBuffer(nvrt, 1);
    ngi_n3dSetSpanNum(nvrt, target_h * 100);
    ngi_vrtSetRasterMode(nvrt, 0);

    g_vrt_hi = nvrt;
    g_hi_w = target_w;
    g_hi_h = target_h;
    g_hi_lo_w = lo_w;

    copy_vrt_transform_and_fade(g_vrt_hi, vrt3d);
    sync_hi_camera(TRUE);
    ngi_n3dClearBuffers(g_vrt_hi, 0, 0x3F800000u, 3);
    g_hi_frame_dirty = FALSE;
    LeaveCriticalSection(&g_hi_cs);
    return TRUE;
}

static void snapshot_vrt_hi_pixels(void)
{
    if (!g_vrt_hi || !is_committed(g_vrt_hi))
        return;
    const BYTE *src = *(const BYTE *const *)((const BYTE *)g_vrt_hi + 0x4Cu);
    if (!src || !is_committed(src))
        return;

    ensure_cs_init();
    EnterCriticalSection(&g_hi_cs);
    if (ensure_hi_snap_buf_locked(g_hi_w, g_hi_h)) {
        memcpy(g_hi_pixels_snap, src, (size_t)g_hi_w * (size_t)g_hi_h);
        g_hi_snap_w = g_hi_w;
        g_hi_snap_h = g_hi_h;
        g_hi_snap_lo_w = g_hi_lo_w;
        g_hi_has_frame = TRUE;
    }
    LeaveCriticalSection(&g_hi_cs);
}

static void compute_hi_billboard_rect(int lo_x, int lo_y, int lo_w, int lo_h,
                                      int *out_x, int *out_y, int *out_w, int *out_h)
{
    int obj_idx = g_cur_billboard_obj;
    g_cur_billboard_obj = -1;

    if (obj_idx >= 0 && obj_idx < 145 &&
        is_committed((const void *)PV(0x0044A81Cu)) &&
        is_committed((const void *)G_CAM_PTS_ADDR) &&
        is_committed((const void *)G_SPACE_OBJ_ADDR)) {
        int pt_idx = G_NUM_STARS + obj_idx;
        const ParkanCamPt *pt = (const ParkanCamPt *)(uintptr_t)G_CAM_PTS_ADDR + pt_idx;
        const BYTE *obj = (const BYTE *)(uintptr_t)(G_SPACE_OBJ_ADDR + (size_t)obj_idx * 0x10Cu);
        float radius = *(const float *)(obj + 0x10u);
        float dist   = *(const float *)(obj + 0x40u);
        int shake_y  = is_committed((const void *)PV(0x004AA140u)) ? G_SHAKE_Y : 0;

        if (pt->z > 1e-4f && dist > 1e-4f && radius > 0.0f) {
            double sy = (double)g_hi_h / 480.0;
            double sx = (double)g_hi_w / (double)g_hi_lo_w;
            double f_hi = 639.0 * sy;
            double cx_hi = ((double)G_CENTER_X + 0.5) * sx - 0.5;
            double cy_hi = ((double)G_CENTER_Y + 0.5) * sy - 0.5;
            double sx_c = cx_hi + (double)pt->x * (f_hi / (double)pt->z);
            double sy_c = cy_hi + (double)pt->y * (f_hi / (double)pt->z) + (double)shake_y * sy;
            int r_hi = (int)floor((double)radius * (f_hi / (double)dist) + 0.5);
            if (r_hi < 1)
                r_hi = 1;
            *out_x = (int)floor(sx_c - (double)r_hi + 0.5);
            *out_y = (int)floor(sy_c - (double)r_hi + 0.5);
            *out_w = 2 * r_hi + 1;
            *out_h = 2 * r_hi + 1;
            return;
        }
    }

    double sx = (double)g_hi_w / (double)g_hi_lo_w;
    double sy = (double)g_hi_h / 480.0;
    int x0 = (int)floor((double)lo_x * sx + 0.5);
    int y0 = (int)floor((double)lo_y * sy + 0.5);
    int w0 = (int)floor((double)lo_w * sx + 0.5);
    int h0 = (int)floor((double)lo_h * sy + 0.5);
    if (w0 < 1) w0 = 1;
    if (h0 < 1) h0 = 1;
    *out_x = x0;
    *out_y = y0;
    *out_w = w0;
    *out_h = h0;
}

/* ==================== Хуки рендеринга 3D-космоса ==================== */

static BOOL use_space_gpu_3d(int *out_w, int *out_h, int *out_lo_w)
{
    VideoConfig cfg;
    video_config_get(&cfg);
    if (cfg.renderer != VIDEO_RENDERER_D3D9)
        return FALSE;
    char env_v[8];
    if (GetEnvironmentVariableA("PARKAN_D3D9_3D", env_v, sizeof(env_v)) == 1 && env_v[0] == '0')
        return FALSE;
    if (!ngi_d3d9_is_supported())
        return FALSE;
    BOOL allow_1x = (video_config_get_effective_fps(&cfg) > 0);
    int tw = 0, th = 0, lo_w = 640;
    if (!get_target_hires_size_ex(&tw, &th, &lo_w, allow_1x))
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

static BOOL ensure_space_gpu_scene(int gpu_w, int gpu_h, int gpu_lo_w)
{
    HWND hwnd = GetActiveWindow();
    if (!hwnd)
        return FALSE;
    g_hi_w = gpu_w;
    g_hi_h = gpu_h;
    g_hi_lo_w = gpu_lo_w;
    if (!ngi_d3d9_in_scene_3d() || g_gpu_w != gpu_w || g_gpu_h != gpu_h || g_gpu_lo_w != gpu_lo_w) {
        if (ngi_d3d9_in_scene_3d())
            ngi_d3d9_discard_scene_3d();
        ngi_3d_sync_palette();
        if (!ngi_d3d9_begin_scene_3d(hwnd, (DWORD)gpu_w, (DWORD)gpu_h))
            return FALSE;
        g_gpu_w = gpu_w;
        g_gpu_h = gpu_h;
        g_gpu_lo_w = gpu_lo_w;
        if (g_gpu_pending_clear) {
            DWORD cbgra = (g_gpu_clear_color == 0)
                ? 0xFF000000u
                : ngi_d3d9_get_palette_bgra((BYTE)(g_gpu_clear_color & 0xFF));
            ngi_d3d9_clear_3d((DWORD)g_gpu_clear_flags, cbgra, 1.0f, NULL);
            g_gpu_pending_clear = FALSE;
        }
    }
    g_gpu_has_frame = TRUE;
    return TRUE;
}

static void __stdcall hook_n3dPrimitive(void *vrt, void *verts, int nverts, int arg3,
                                        void *material, int flags)
{
    int gpu_w = 0, gpu_h = 0, gpu_lo_w = 640;
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D &&
        use_space_gpu_3d(&gpu_w, &gpu_h, &gpu_lo_w)) {
        if (frame_interp_is_enabled()) {
            g_gpu_w = gpu_w; g_gpu_h = gpu_h; g_gpu_lo_w = gpu_lo_w;
            frame_interp_space_record_primitive(vrt, g_cur_mesh_obj, verts, nverts, arg3, material, flags, 1,
                                                gpu_w, gpu_h, gpu_lo_w, 480);
            g_gpu_has_frame = TRUE;
            g_gpu_rec_dirty = TRUE;
            return;
        }
        if (ensure_space_gpu_scene(gpu_w, gpu_h, gpu_lo_w)) {
            ngi_3d_sync_palette();
            ngi_3d_submit_primitive_ex(vrt, verts, nverts, arg3, material, flags,
                                       gpu_w, gpu_h, gpu_lo_w, 480, 1);
            return;
        }
    }
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D && ensure_vrt_hi()) {
        sync_hi_camera(FALSE);
        copy_vrt_transform_and_fade(g_vrt_hi, vrt);
        g_hi_frame_dirty = TRUE;
        real_n3dPrimitive(g_vrt_hi, verts, nverts, arg3, material, flags);
        return;
    }
    if (real_n3dPrimitive)
        real_n3dPrimitive(vrt, verts, nverts, arg3, material, flags);
}

static int __cdecl hook_adv_billboard_anim(int obj_idx)
{
    g_cur_billboard_obj = obj_idx;
    if (obj_idx >= 0 && obj_idx < 145)
        g_last_rendered_obj = obj_idx;
    return ((FnAdvAnim)PARKAN_ADDR_ADV_BILLBOARD)(obj_idx);
}

static void __cdecl hook_render_space_mesh(void *mesh_ptr, int arg1, float x, float y, float z)
{
    int prev = g_cur_mesh_obj;
    uintptr_t base = (uintptr_t)G_SPACE_OBJ_ADDR + 0xD4u;
    uintptr_t p = (uintptr_t)mesh_ptr;
    if (p >= base && p < base + 145u * 0x10Cu && ((p - base) % 0x10Cu) == 0u) {
        g_cur_mesh_obj = (int)((p - base) / 0x10Cu);
        g_last_rendered_obj = g_cur_mesh_obj;
    } else {
        g_cur_mesh_obj = -1;
    }
    ((FnRenderSpaceMesh)PARKAN_ADDR_RENDER_MESH)(mesh_ptr, arg1, x, y, z);
    g_cur_mesh_obj = prev;
}

static int resolve_target_box_pal(int color_type)
{
    /* В 0x0042FC90 таблица на стеке [ebp-1Ch..ebp-04h] индексируется как [ebp + color_type*4 - 20h] (1-based). */
    static const int k_tbox_pal[7] = { 0xAE, 0x96, 0x32, 0x32, 0x48, 0x48, 0x00 };
    if (color_type >= 1 && color_type <= 7)
        return k_tbox_pal[color_type - 1];
    return 0x48;
}

static int resolve_target_box_obj(int color_type, int x0, int y0, int x1, int y1)
{
    if (!is_committed((const void *)G_SPACE_OBJ_ADDR))
        return -1;

    if (g_last_rendered_obj >= 0 && g_last_rendered_obj < 145) {
        const BYTE *obj = (const BYTE *)(uintptr_t)(G_SPACE_OBJ_ADDR + (size_t)g_last_rendered_obj * 0x10Cu);
        if (obj[0] != 0u && *(const int *)(obj + 0x38u) == color_type)
            return g_last_rendered_obj;
    }

    if (!is_committed((const void *)PV(0x004A5CD8u)) ||
        !is_committed((const void *)G_VIS_OBJ_TABLE_ADDR))
        return -1;

    int cnt = G_VIS_OBJ_COUNT;
    if (cnt <= 0)
        return -1;
    if (cnt > 145)
        cnt = 145;

    const BYTE *vis = (const BYTE *)(uintptr_t)G_VIS_OBJ_TABLE_ADDR;
    int best_oid = -1;
    int best_err = 0x7FFFFFFF;
    for (int i = 0; i < cnt; ++i) {
        const BYTE *ve = vis + (size_t)i * 24u;
        int oid = *(const int *)(ve + 4u);
        if (oid < 0 || oid >= 145)
            continue;
        const BYTE *obj = (const BYTE *)(uintptr_t)(G_SPACE_OBJ_ADDR + (size_t)oid * 0x10Cu);
        if (obj[0] == 0u || *(const int *)(obj + 0x38u) != color_type)
            continue;
        int sx0 = *(const int *)(ve + 8u);
        int sy0 = *(const int *)(ve + 12u);
        int sw  = *(const int *)(ve + 16u);
        int sh  = *(const int *)(ve + 20u);
        int err = abs(sx0 - x0) + abs(sy0 - y0) + abs((sx0 + sw - 1) - x1) + abs((sy0 + sh - 1) - y1);
        if (err < best_err) {
            best_err = err;
            best_oid = oid;
        }
    }
    return best_oid;
}

static void handle_target_box_call(int is_star, int is_ship,
                                   int color_type, int x0, int y0, int x1, int y1, void *vrt)
{
    int gpu_w = 0, gpu_h = 0, gpu_lo_w = 640;
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D &&
        use_space_gpu_3d(&gpu_w, &gpu_h, &gpu_lo_w) && frame_interp_is_enabled()) {
        int pal_idx = resolve_target_box_pal(color_type);
        int target_idx = is_star ? g_last_star_idx : resolve_target_box_obj(color_type, x0, y0, x1, y1);
        int lock_anim = (is_ship && is_committed((const void *)PV(0x004A5B6Cu))) ? G_TARGET_LOCK_ANIM : 0;
        if (game_is_first_edition() && is_ship && target_idx >= 0 && target_idx < 145 &&
            is_committed((const void *)G_SPACE_OBJ_ADDR)) {
            const BYTE *obj = (const BYTE *)(uintptr_t)(G_SPACE_OBJ_ADDR + (size_t)target_idx * 0x10Cu);
            if (is_committed(obj) && obj[1] == 0x0Cu)
                lock_anim = 0;
        }
        g_gpu_w = gpu_w; g_gpu_h = gpu_h; g_gpu_lo_w = gpu_lo_w;
        frame_interp_space_record_target_box(vrt, is_star, target_idx, pal_idx,
                                             x0, y0, x1, y1, lock_anim,
                                             gpu_w, gpu_h, gpu_lo_w, 480);
        g_gpu_has_frame = TRUE;
        g_gpu_rec_dirty = TRUE;
        return;
    }
    ((FnDrawTargetBox)PARKAN_ADDR_TARGET_BOX)(color_type, x0, y0, x1, y1, vrt);
}

static void __cdecl hook_draw_target_box_star(int color_type, int x0, int y0, int x1, int y1, void *vrt)
{
    handle_target_box_call(1, 0, color_type, x0, y0, x1, y1, vrt);
}

static void __cdecl hook_draw_target_box_ship(int color_type, int x0, int y0, int x1, int y1, void *vrt)
{
    handle_target_box_call(0, 1, color_type, x0, y0, x1, y1, vrt);
}

static void __cdecl hook_draw_target_box_obj(int color_type, int x0, int y0, int x1, int y1, void *vrt)
{
    handle_target_box_call(0, 0, color_type, x0, y0, x1, y1, vrt);
}

static void __stdcall hook_vrtStretchNgb(void *vrt, void *ngb, int x, int y, int w, int h)
{
    int gpu_w = 0, gpu_h = 0, gpu_lo_w = 640;
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D &&
        use_space_gpu_3d(&gpu_w, &gpu_h, &gpu_lo_w)) {
        if (frame_interp_is_enabled()) {
            int obj_idx = g_cur_billboard_obj;
            g_cur_billboard_obj = -1;
            g_gpu_w = gpu_w; g_gpu_h = gpu_h; g_gpu_lo_w = gpu_lo_w;
            frame_interp_space_record_billboard(vrt, obj_idx, ngb, 0u,
                                                x, y, w, h, 0, 0,
                                                0, NULL, 1, gpu_w, gpu_h, gpu_lo_w, 480);
            g_gpu_has_frame = TRUE;
            g_gpu_rec_dirty = TRUE;
            return;
        }
        if (ensure_space_gpu_scene(gpu_w, gpu_h, gpu_lo_w)) {
            int hx = 0, hy = 0, hw = 1, hh = 1;
            compute_hi_billboard_rect(x, y, w, h, &hx, &hy, &hw, &hh);
            ngi_3d_sync_palette();
            ngi_3d_submit_ngb_quad(vrt, ngb, 0u, (float)hx, (float)hy, (float)hw, (float)hh,
                                   0, NULL, gpu_w, gpu_h, gpu_lo_w, 480, 1);
            return;
        }
    }
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D && ensure_vrt_hi()) {
        sync_hi_camera(FALSE);
        *(DWORD *)((BYTE *)g_vrt_hi + 0x0Cu) = *(const DWORD *)((const BYTE *)vrt + 0x0Cu);
        *(void **)((BYTE *)g_vrt_hi + 0x58u) = *(void *const *)((const BYTE *)vrt + 0x58u);
        *((BYTE *)g_vrt_hi + 0x92u)          = *((const BYTE *)vrt + 0x92u);
        int hx, hy, hw, hh;
        compute_hi_billboard_rect(x, y, w, h, &hx, &hy, &hw, &hh);
        g_hi_frame_dirty = TRUE;
        real_vrtStretchNgb(g_vrt_hi, ngb, hx, hy, hw, hh);
        return;
    }
    if (real_vrtStretchNgb)
        real_vrtStretchNgb(vrt, ngb, x, y, w, h);
}

static void __stdcall hook_vrtRotateImageOld(void *vrt, void *ngb, int angle, int x, int y,
                                             void *pivot, int w, int h)
{
    int gpu_w = 0, gpu_h = 0, gpu_lo_w = 640;
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D &&
        use_space_gpu_3d(&gpu_w, &gpu_h, &gpu_lo_w)) {
        DWORD dim = ngi_3d_get_rot_tex_dim(ngb);
        if (dim > 0u && pivot) {
            if (frame_interp_is_enabled()) {
                int obj_idx = g_cur_billboard_obj;
                g_cur_billboard_obj = -1;
                g_gpu_w = gpu_w; g_gpu_h = gpu_h; g_gpu_lo_w = gpu_lo_w;
                frame_interp_space_record_billboard(vrt, obj_idx, ngb, dim,
                                                    x, y, w, h, (w < 0), (h < 0),
                                                    angle, (const float *)pivot, 1,
                                                    gpu_w, gpu_h, gpu_lo_w, 480);
                g_gpu_has_frame = TRUE;
                g_gpu_rec_dirty = TRUE;
                return;
            }
            if (ensure_space_gpu_scene(gpu_w, gpu_h, gpu_lo_w)) {
                int hx = 0, hy = 0, hw = 1, hh = 1;
                compute_hi_billboard_rect(x, y, w, h, &hx, &hy, &hw, &hh);
                if (w < 0) hw = -hw;
                if (h < 0) hh = -hh;
                ngi_3d_sync_palette();
                ngi_3d_submit_ngb_quad(vrt, ngb, dim, (float)hx, (float)hy, (float)hw, (float)hh,
                                       angle, (const float *)pivot, gpu_w, gpu_h, gpu_lo_w, 480, 1);
                return;
            }
        }
    }
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D && ensure_vrt_hi()) {
        sync_hi_camera(FALSE);
        *(DWORD *)((BYTE *)g_vrt_hi + 0x0Cu) = *(const DWORD *)((const BYTE *)vrt + 0x0Cu);
        *(void **)((BYTE *)g_vrt_hi + 0x58u) = *(void *const *)((const BYTE *)vrt + 0x58u);
        *((BYTE *)g_vrt_hi + 0x92u)          = *((const BYTE *)vrt + 0x92u);
        int hx, hy, hw, hh;
        compute_hi_billboard_rect(x, y, w, h, &hx, &hy, &hw, &hh);
        g_hi_frame_dirty = TRUE;
        real_vrtRotateImageOld(g_vrt_hi, ngb, angle, hx, hy, pivot, hw, hh);
        return;
    }
    if (real_vrtRotateImageOld)
        real_vrtRotateImageOld(vrt, ngb, angle, x, y, pivot, w, h);
}

static void __cdecl hook_draw_star(int star_idx, int color, int lo_x, int lo_y)
{
    g_last_star_idx = star_idx;
    int gpu_w = 0, gpu_h = 0, gpu_lo_w = 640;
    if (is_committed((const void *)PV(0x004AA494u)) && G_VRT_3D &&
        use_space_gpu_3d(&gpu_w, &gpu_h, &gpu_lo_w)) {
        if (color == 0)
            return;
        void *vrt = G_VRT_3D;
        if (frame_interp_is_enabled()) {
            g_gpu_w = gpu_w; g_gpu_h = gpu_h; g_gpu_lo_w = gpu_lo_w;
            frame_interp_space_record_star(vrt, star_idx, color, lo_x, lo_y,
                                           gpu_w, gpu_h, gpu_lo_w, 480);
            g_gpu_has_frame = TRUE;
            g_gpu_rec_dirty = TRUE;
            return;
        }
        if (ensure_space_gpu_scene(gpu_w, gpu_h, gpu_lo_w)) {
            double sy = (double)gpu_h / 480.0;
            double sx = (double)gpu_w / (double)gpu_lo_w;
            float fx, fy;
            BOOL used_cam = FALSE;
            if (star_idx >= 0 && is_committed((const void *)PV(0x0044A81Cu)) &&
                star_idx < G_NUM_STARS && is_committed((const void *)G_CAM_PTS_ADDR)) {
                const ParkanCamPt *pt = (const ParkanCamPt *)(uintptr_t)G_CAM_PTS_ADDR + star_idx;
                if (pt->z > 1e-4f) {
                    int shake_y = is_committed((const void *)PV(0x004AA140u)) ? G_SHAKE_Y : 0;
                    double f_hi = 639.0 * sy;
                    double cx_hi = ((double)G_CENTER_X + 0.5) * sx - 0.5;
                    double cy_hi = ((double)G_CENTER_Y + 0.5) * sy - 0.5;
                    fx = (float)(cx_hi + (double)pt->x * (f_hi / (double)pt->z));
                    fy = (float)(cy_hi + (double)pt->y * (f_hi / (double)pt->z) + (double)shake_y * sy);
                    used_cam = TRUE;
                }
            }
            if (!used_cam) {
                fx = (float)(((double)lo_x + 0.5) * sx - 0.5);
                fy = (float)(((double)lo_y + 0.5) * sy - 0.5);
            }

            BYTE sz = is_committed((const void *)G_STAR_SIZE_ADDR)
                ? *(const BYTE *)(uintptr_t)(G_STAR_SIZE_ADDR + (uintptr_t)star_idx)
                : 1u;
            void *glow_ngb = NULL;
            float half_off = 0.0f;
            if (sz == 3u) {
                glow_ngb = *(void *const *)(uintptr_t)(color < 0x37 ? G_STAR_NGB_S3_0 : G_STAR_NGB_S3_1);
                half_off = 3.0f;
            } else if (sz == 2u) {
                glow_ngb = *(void *const *)(uintptr_t)(color < 0x37 ? G_STAR_NGB_S2_0 : G_STAR_NGB_S2_1);
                half_off = 2.0f;
            }

            if (glow_ngb && is_committed(glow_ngb)) {
                int min_x = *(const int16_t *)((const BYTE *)glow_ngb + 0);
                int min_y = *(const int16_t *)((const BYTE *)glow_ngb + 2);
                int max_x = *(const int16_t *)((const BYTE *)glow_ngb + 4);
                int max_y = *(const int16_t *)((const BYTE *)glow_ngb + 6);
                float nw = (float)(max_x - min_x + 1);
                float nh = (float)(max_y - min_y + 1);
                float star_sc = ((float)sy > 1.5f) ? (float)(sy * 0.45) : 1.0f;
                ngi_3d_submit_ngb_quad(vrt, glow_ngb, 0u,
                                       fx - half_off * star_sc, fy - half_off * star_sc,
                                       nw * star_sc, nh * star_sc,
                                       0, NULL, gpu_w, gpu_h, gpu_lo_w, 480, 1);
            } else {
                float p_half = ((float)sy > 1.5f) ? (float)(sy * 0.28) : 0.65f;
                ngi_3d_submit_star_point(vrt, color, fx, fy, p_half, p_half,
                                         gpu_w, gpu_h, gpu_lo_w, 480);
            }
            return;
        }
    }
    if (ensure_vrt_hi()) {
        if (color == 0)
            return;

        sync_hi_camera(FALSE);
        int hx, hy;
        BOOL used_cam = FALSE;
        if (star_idx >= 0 && is_committed((const void *)PV(0x0044A81Cu)) &&
            star_idx < G_NUM_STARS && is_committed((const void *)G_CAM_PTS_ADDR)) {
            const ParkanCamPt *pt = (const ParkanCamPt *)(uintptr_t)G_CAM_PTS_ADDR + star_idx;
            if (pt->z > 1e-4f) {
                int shake_y = is_committed((const void *)PV(0x004AA140u)) ? G_SHAKE_Y : 0;
                double sy = (double)g_hi_h / 480.0;
                double sx = (double)g_hi_w / (double)g_hi_lo_w;
                double f_hi = 639.0 * sy;
                double cx_hi = ((double)G_CENTER_X + 0.5) * sx - 0.5;
                double cy_hi = ((double)G_CENTER_Y + 0.5) * sy - 0.5;
                hx = (int)floor(cx_hi + (double)pt->x * (f_hi / (double)pt->z) + 0.5);
                hy = (int)floor(cy_hi + (double)pt->y * (f_hi / (double)pt->z) + (double)shake_y * sy + 0.5);
                used_cam = TRUE;
            }
        }
        if (!used_cam) {
            hx = (int)floor(((double)lo_x + 0.5) * ((double)g_hi_w / (double)g_hi_lo_w) - 0.5 + 0.5);
            hy = (int)floor(((double)lo_y + 0.5) * ((double)g_hi_h / 480.0) - 0.5 + 0.5);
        }

        BYTE sz = is_committed((const void *)G_STAR_SIZE_ADDR)
            ? *(const BYTE *)(uintptr_t)(G_STAR_SIZE_ADDR + (uintptr_t)star_idx)
            : 1u;

        void *glow_ngb = NULL;
        int half_off = 0;
        if (sz == 3u) {
            glow_ngb = *(void *const *)(uintptr_t)(color < 0x37 ? G_STAR_NGB_S3_0 : G_STAR_NGB_S3_1);
            half_off = 3;
        } else if (sz == 2u) {
            glow_ngb = *(void *const *)(uintptr_t)(color < 0x37 ? G_STAR_NGB_S2_0 : G_STAR_NGB_S2_1);
            half_off = 2;
        }

        if (glow_ngb && is_committed(glow_ngb)) {
            ngi_ngiSetNgbOrigin(glow_ngb, hx - half_off, hy - half_off);
            ngi_vrtPutShadedNgb(g_vrt_hi, glow_ngb);
        } else {
            ngi_vrtPutPixel(g_vrt_hi, color, hx, hy);
        }
        g_hi_frame_dirty = TRUE;
        return;
    }

    ((FnDrawStar)PARKAN_ADDR_DRAW_STAR)(star_idx, color, lo_x, lo_y);
}

static void __stdcall hook_vrtSetFadeTable(void *vrt, void *table, int a2, int a3, int a4, int a5)
{
    if (real_vrtSetFadeTable)
        real_vrtSetFadeTable(vrt, table, a2, a3, a4, a5);
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D && g_vrt_hi && real_vrtSetFadeTable)
        real_vrtSetFadeTable(g_vrt_hi, table, a2, a3, a4, a5);
}

static void __stdcall hook_vrtSetFadeRatio(void *vrt, uint32_t ratio_bits)
{
    if (real_vrtSetFadeRatio)
        real_vrtSetFadeRatio(vrt, ratio_bits);
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D && g_vrt_hi && real_vrtSetFadeRatio)
        real_vrtSetFadeRatio(g_vrt_hi, ratio_bits);
}

static void __stdcall hook_vrtSetViewPos(void *vrt, void *pos)
{
    if (real_vrtSetViewPos)
        real_vrtSetViewPos(vrt, pos);
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D && g_vrt_hi && real_vrtSetViewPos)
        real_vrtSetViewPos(g_vrt_hi, pos);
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

BOOL space_hires_begin_opaque_diff(void *vrt, int bx0, int by0, int bx1, int by1)
{
    if (!g_vrt3d_has_shaded || !vrt || !is_committed((const void *)PV(0x004AA494u)) ||
        vrt != G_VRT_3D || !clamp_vrt_bbox(vrt, &bx0, &by0, &bx1, &by1))
        return FALSE;

    BOOL any_shaded = FALSE;
    for (int y = by0; y <= by1 && !any_shaded; ++y) {
        const BYTE *srow = g_vrt3d_shaded + (size_t)y * WIDE_MAX_W;
        for (int x = bx0; x <= bx1; ++x) {
            if (srow[x] != 0u) {
                any_shaded = TRUE;
                break;
            }
        }
    }
    if (!any_shaded)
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

void space_hires_end_opaque_diff(void *vrt, int bx0, int by0, int bx1, int by1)
{
    if (!vrt || !is_committed((const void *)PV(0x004AA494u)) ||
        vrt != G_VRT_3D || !clamp_vrt_bbox(vrt, &bx0, &by0, &bx1, &by1))
        return;

    for (int y = by0; y <= by1; ++y) {
        const BYTE *rptr = *(const BYTE *const *)((const BYTE *)vrt + ngi_vrt_off_rows() + (size_t)y * 16u);
        const BYTE *drow = g_diff_snap + (size_t)y * WIDE_MAX_W;
        BYTE *srow = g_vrt3d_shaded + (size_t)y * WIDE_MAX_W;
        if (!rptr)
            continue;
        for (int x = bx0; x <= bx1; ++x) {
            if (rptr[x] != drow[x])
                srow[x] = 0u;
        }
    }
}

static void __stdcall hook_vrtRectangle(void *vrt, int color, int x0, int y0, int x1, int y1)
{
    uintptr_t ret = (uintptr_t)_ReturnAddress();
    if (real_vrtRectangle)
        real_vrtRectangle(vrt, color, x0, y0, x1, y1);
    if (!vrt || !is_committed((const void *)PV(0x004AA494u)) || vrt != G_VRT_3D || !is_committed(vrt))
        return;

    if (ret == PARKAN_RET_FADE_RECT) {
        int gpu_w = 0, gpu_h = 0, gpu_lo_w = 640;
        if (use_space_gpu_3d(&gpu_w, &gpu_h, &gpu_lo_w)) {
            if (frame_interp_is_enabled()) {
                g_gpu_w = gpu_w; g_gpu_h = gpu_h; g_gpu_lo_w = gpu_lo_w;
                frame_interp_space_record_screen_rect(vrt, color, 0, 0, gpu_lo_w - 1, 479,
                                                      gpu_w, gpu_h, gpu_lo_w, 480, 0.0f);
                g_gpu_has_frame = TRUE;
                g_gpu_rec_dirty = TRUE;
                return;
            }
            if (ensure_space_gpu_scene(gpu_w, gpu_h, gpu_lo_w))
                ngi_3d_submit_screen_rect(vrt, color, 0, 0, gpu_lo_w - 1, 479,
                                          gpu_w, gpu_h, gpu_lo_w, 480, 0.0f);
            return;
        }
        if (g_vrt_hi && real_vrtRectangle) {
            real_vrtRectangle(g_vrt_hi, color, 0, 0, g_hi_w - 1, g_hi_h - 1);
            snapshot_vrt_hi_pixels();
            return;
        }
    }

    int org_x = *(const int *)((const BYTE *)vrt + 0x04u);
    int org_y = *(const int *)((const BYTE *)vrt + 0x08u);
    int bx0 = ((x0 < x1) ? x0 : x1) + org_x;
    int bx1 = ((x0 > x1) ? x0 : x1) + org_x;
    int by0 = ((y0 < y1) ? y0 : y1) + org_y;
    int by1 = ((y0 > y1) ? y0 : y1) + org_y;
    if (!clamp_vrt_bbox(vrt, &bx0, &by0, &bx1, &by1))
        return;

    size_t span = (size_t)(bx1 - bx0 + 1);
    if (ret == PARKAN_RET_TOOLTIP_RECT) {
        for (int y = by0; y <= by1; ++y)
            memset(g_vrt3d_shaded + (size_t)y * WIDE_MAX_W + bx0, 3, span);
        g_vrt3d_has_shaded = TRUE;
    } else if (g_vrt3d_has_shaded) {
        for (int y = by0; y <= by1; ++y)
            memset(g_vrt3d_shaded + (size_t)y * WIDE_MAX_W + bx0, 0, span);
    }
}

static void __stdcall hook_n3dClearBuffers(void *vrt, int color, uint32_t z_bits, int flags)
{
    if (real_n3dClearBuffers)
        real_n3dClearBuffers(vrt, color, z_bits, flags);
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D) {
        g_last_rendered_obj = -1;
        g_last_star_idx = -1;
        memset(g_vrt3d_shaded, 0, sizeof(g_vrt3d_shaded));
        g_vrt3d_has_shaded = FALSE;
        int gpu_w = 0, gpu_h = 0, gpu_lo_w = 640;
        if (use_space_gpu_3d(&gpu_w, &gpu_h, &gpu_lo_w)) {
            if (frame_interp_is_enabled()) {
                g_gpu_w = gpu_w; g_gpu_h = gpu_h; g_gpu_lo_w = gpu_lo_w;
                frame_interp_space_record_clear(vrt, color, z_bits, flags, gpu_w, gpu_h, gpu_lo_w, 480);
                g_gpu_has_frame = TRUE;
                g_gpu_rec_dirty = TRUE;
                g_gpu_rec_ready = FALSE;
                return;
            }
            if (ngi_d3d9_in_scene_3d() && g_gpu_w == gpu_w && g_gpu_h == gpu_h && g_gpu_lo_w == gpu_lo_w) {
                DWORD cbgra = (color == 0) ? 0xFF000000u : ngi_d3d9_get_palette_bgra((BYTE)(color & 0xFF));
                ngi_d3d9_clear_3d((DWORD)flags, cbgra, 1.0f, NULL);
            } else {
                g_gpu_pending_clear = TRUE;
                g_gpu_clear_color = color;
                g_gpu_clear_flags = flags;
            }
            return;
        }
        if (g_vrt_hi && real_n3dClearBuffers) {
            real_n3dClearBuffers(g_vrt_hi, color, z_bits, flags);
            g_hi_frame_dirty = FALSE;
        }
    }
}

static void __stdcall hook_vrtUnbind(void *vrt)
{
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D) {
        ensure_cs_init();
        EnterCriticalSection(&g_hi_cs);
        destroy_vrt_hi_locked();
        if (g_gpu_has_frame && ngi_d3d9_in_scene_3d())
            ngi_d3d9_discard_scene_3d();
        g_gpu_has_frame = FALSE;
        g_gpu_rec_dirty = FALSE;
        g_gpu_rec_ready = FALSE;
        g_gpu_pending_clear = FALSE;
        memset(g_hud_mask, 0, sizeof(g_hud_mask));
        memset(g_vrt3d_shaded, 0, sizeof(g_vrt3d_shaded));
        g_vrt3d_has_shaded = FALSE;
        LeaveCriticalSection(&g_hi_cs);
        frame_interp_invalidate();
    }
    if (real_vrtUnbind)
        real_vrtUnbind(vrt);
}

static void __stdcall hook_vrtPutShadedNgb(void *vrt, void *ngb)
{
    int gw = 0, gh = 0, glo = 640;
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D &&
        (g_vrt_hi || use_space_gpu_3d(&gw, &gh, &glo)) && is_committed(vrt) && is_committed(ngb)) {
        const int16_t *nbb = (const int16_t *)ngb;
        int org_x = *(const int *)((const BYTE *)vrt + 0x04u);
        int org_y = *(const int *)((const BYTE *)vrt + 0x08u);
        int bx0 = org_x + (int)nbb[0];
        int by0 = org_y + (int)nbb[1];
        int bx1 = org_x + (int)nbb[2];
        int by1 = org_y + (int)nbb[3];

        if (clamp_vrt_bbox(vrt, &bx0, &by0, &bx1, &by1)) {
            for (int y = by0; y <= by1; ++y) {
                const BYTE *rptr = *(const BYTE *const *)((const BYTE *)vrt + ngi_vrt_off_rows() + (size_t)y * 16u);
                BYTE *srow = g_vrt3d_shaded + (size_t)y * WIDE_MAX_W;
                if (!rptr)
                    continue;
                for (int x = bx0; x <= bx1; ++x) {
                    if (rptr[x] == 0u)
                        srow[x] |= 0x80u;
                }
            }

            if (real_vrtPutShadedNgb)
                real_vrtPutShadedNgb(vrt, ngb);

            for (int y = by0; y <= by1; ++y) {
                const BYTE *rptr = *(const BYTE *const *)((const BYTE *)vrt + ngi_vrt_off_rows() + (size_t)y * 16u);
                BYTE *srow = g_vrt3d_shaded + (size_t)y * WIDE_MAX_W;
                if (!rptr)
                    continue;
                for (int x = bx0; x <= bx1; ++x) {
                    BYTE sv = srow[x];
                    if ((sv & 0x80u) != 0u && rptr[x] != 0u) {
                        srow[x] = (BYTE)((sv & 2u) | 1u);
                        g_vrt3d_has_shaded = TRUE;
                    } else {
                        srow[x] = (BYTE)(sv & 3u);
                    }
                }
            }
            return;
        }
    }

    if (real_vrtPutShadedNgb)
        real_vrtPutShadedNgb(vrt, ngb);
}

static void __stdcall hook_vrtLine(void *vrt, int color, DWORD pattern, int x0, int y0, int x1, int y1)
{
    if (g_vrt3d_has_shaded && vrt && is_committed((const void *)PV(0x004AA494u)) &&
        vrt == G_VRT_3D && is_committed(vrt)) {
        int org_x = *(const int *)((const BYTE *)vrt + 0x04u);
        int org_y = *(const int *)((const BYTE *)vrt + 0x08u);
        int bx0 = ((x0 < x1) ? x0 : x1) + org_x;
        int bx1 = ((x0 > x1) ? x0 : x1) + org_x;
        int by0 = ((y0 < y1) ? y0 : y1) + org_y;
        int by1 = ((y0 > y1) ? y0 : y1) + org_y;
        BOOL diff = space_hires_begin_opaque_diff(vrt, bx0, by0, bx1, by1);
        if (real_vrtLine)
            real_vrtLine(vrt, color, pattern, x0, y0, x1, y1);
        if (diff)
            space_hires_end_opaque_diff(vrt, bx0, by0, bx1, by1);
        return;
    }
    if (real_vrtLine)
        real_vrtLine(vrt, color, pattern, x0, y0, x1, y1);
}

static void __stdcall hook_vrtPutNgb(void *vrt, void *ngb)
{
    uintptr_t ret = (uintptr_t)_ReturnAddress();
    if (cockpit_16x9_is_wide_surface() &&
        vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D &&
        (ret == PV(0x0042520Fu) || (!game_is_first_edition() && ret == PV(0x00434D8Du))))
        return;

    if ((ret == PARKAN_RET_TARGET_ICON_1 || ret == PARKAN_RET_TARGET_ICON_2) &&
        vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D &&
        is_committed(vrt) && is_committed(ngb)) {
        int gpu_w = 0, gpu_h = 0, gpu_lo_w = 640;
        if (use_space_gpu_3d(&gpu_w, &gpu_h, &gpu_lo_w) && frame_interp_is_enabled()) {
            if (ret == PARKAN_RET_TARGET_ICON_1) {
                int oid = -1;
                if (is_committed((const void *)G_SPACE_OBJ_ADDR)) {
                    const BYTE *objs = (const BYTE *)(uintptr_t)G_SPACE_OBJ_ADDR;
                    for (int i = 0; i < 145; ++i) {
                        const BYTE *obj = objs + (size_t)i * 0x10Cu;
                        if (!is_committed(obj))
                            break;
                        if (obj[0] != 0u && obj[1] == 15u &&
                            *(void *const *)(obj + 0x04u) == ngb) {
                            oid = i;
                            break;
                        }
                    }
                }
                g_gpu_w = gpu_w; g_gpu_h = gpu_h; g_gpu_lo_w = gpu_lo_w;
                frame_interp_space_record_target_icon(vrt, oid, ngb, gpu_w, gpu_h, gpu_lo_w, 480);
                g_gpu_has_frame = TRUE;
                g_gpu_rec_dirty = TRUE;
            }
            return;
        }
    }

    if (g_vrt3d_has_shaded && vrt && is_committed((const void *)PV(0x004AA494u)) &&
        vrt == G_VRT_3D && is_committed(vrt) && is_committed(ngb)) {
        const int16_t *nbb = (const int16_t *)ngb;
        int org_x = *(const int *)((const BYTE *)vrt + 0x04u);
        int org_y = *(const int *)((const BYTE *)vrt + 0x08u);
        int bx0 = org_x + (int)nbb[0];
        int by0 = org_y + (int)nbb[1];
        int bx1 = org_x + (int)nbb[2];
        int by1 = org_y + (int)nbb[3];
        BOOL diff = space_hires_begin_opaque_diff(vrt, bx0, by0, bx1, by1);
        if (real_vrtPutNgb)
            real_vrtPutNgb(vrt, ngb);
        if (diff)
            space_hires_end_opaque_diff(vrt, bx0, by0, bx1, by1);
        return;
    }
    if (real_vrtPutNgb)
        real_vrtPutNgb(vrt, ngb);
}

static void patch_iat_slot(DWORD addr, void *hook, void **out_real)
{
    void **iat = (void **)(uintptr_t)addr;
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

static void patch_rel32_call(DWORD call_addr, DWORD expected_target, void *hook)
{
    BYTE *p = (BYTE *)(uintptr_t)call_addr;
    if (!is_committed(p) || p[0] != 0xE8u)
        return;
    int32_t cur_rel = 0;
    memcpy(&cur_rel, p + 1, sizeof(cur_rel));
    uintptr_t target = (uintptr_t)p + 5u + (uintptr_t)(intptr_t)cur_rel;
    if (target != (uintptr_t)expected_target)
        return;

    DWORD old_prot = 0;
    if (VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
        int32_t new_rel = (int32_t)((uintptr_t)hook - ((uintptr_t)p + 5u));
        memcpy(p + 1, &new_rel, sizeof(new_rel));
        VirtualProtect(p, 5, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p, 5);
    }
}

/*
 * Замена функции проекции 3D-точек космоса (0x0042BAA0 / 0x0042BAC0 / 0x00408E90).
 * Оригинальная 0x0041E9BC отсекает объекты по координатам их центра |sx| <= G_MAX_X,
 * |sy| <= G_MAX_Y (479 по вертикали), из-за чего вблизи планеты (радиус ~400 px) она
 * целиком исчезает при повороте вокруг оси, пока треть экрана всё ещё занята планетой.
 * Звёзды (0..nstars-1) по-прежнему отсекаются строго по (G_MAX_X, G_MAX_Y), а для
 * объектов космоса (nstars..nstars+144) запас увеличен на +1200 px; точное отсечение
 * по экранному bbox выполняет последующий цикл 0x00426983..0x00426A6D.
 */
static void __cdecl hook_proj_space_pts(void)
{
    typedef struct {
        int sx;
        int sy;
        int idx;
    } Proj2dEntry;

    if (!is_committed((const void *)PV(0x0044A81Cu)) ||
        !is_committed((const void *)G_CAM_PTS_ADDR) ||
        !is_committed((const void *)G_PROJ_2D_ADDR) ||
        !is_committed((const void *)PV(0x004AA4C0u)))
        return;

    int nstars = G_NUM_STARS;
    if (nstars < 0) nstars = 0;
    if (nstars > 2065) nstars = 2065;
    int total = nstars + 145;

    const ParkanCamPt *pts = (const ParkanCamPt *)(uintptr_t)G_CAM_PTS_ADDR;
    Proj2dEntry *out = (Proj2dEntry *)(uintptr_t)G_PROJ_2D_ADDR;
    double focal = G_FOCAL_D;
    float star_mx = (float)G_MAX_X_PROJ;
    float star_my = (float)G_MAX_Y_PROJ;
    if (star_mx < 639.0f) star_mx = 639.0f;
    if (star_my < 479.0f) star_my = 479.0f;
    float obj_mx = star_mx + 1200.0f;
    float obj_my = star_my + 1200.0f;

    int cnt = 0;
    for (int i = 0; i < total; ++i) {
        float z = pts[i].z;
        if (!(z > 1e-5f))
            continue;
        float inv_z = (float)(focal / (double)z);
        float sx = pts[i].x * inv_z;
        float mx = (i < nstars) ? star_mx : obj_mx;
        if (fabsf(sx) > mx)
            continue;
        float sy = pts[i].y * inv_z;
        float my = (i < nstars) ? star_my : obj_my;
        if (fabsf(sy) > my)
            continue;
        out[cnt].sx  = (int)lrintf(sx);
        out[cnt].sy  = (int)lrintf(sy);
        out[cnt].idx = i;
        cnt++;
    }
    G_PROJ_2D_CNT = cnt;
}

static void patch_proj_space_pts_entry(void)
{
    BYTE *p = (BYTE *)(uintptr_t)PARKAN_ADDR_PROJ_SPACE_PTS;
    if (!is_committed(p))
        return;
    BOOL match = game_is_first_edition()
        ? (p[0] == 0xDBu && p[1] == 0x05u)
        : (p[0] == 0x55u && p[1] == 0x8Bu && p[2] == 0xECu);
    if (!match)
        return;
    DWORD old_prot = 0;
    if (VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
        p[0] = 0xE9u;
        int32_t rel = (int32_t)((uintptr_t)&hook_proj_space_pts - ((uintptr_t)p + 5u));
        memcpy(p + 1, &rel, sizeof(rel));
        VirtualProtect(p, 5, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p, 5);
    }
}

/* ==================== Публичный API ==================== */

void space_hires_init(void)
{
    ensure_cs_init();
    if (g_init_done)
        return;
    g_init_done = TRUE;

    resolve_ngi32_exports();
    patch_ngi32_rasterizer();

    patch_iat_slot(PARKAN_IAT_N3DPRIMITIVE,      (void *)hook_n3dPrimitive,      (void **)&real_n3dPrimitive);
    patch_iat_slot(PARKAN_IAT_VRTSTRETCHNGB,     (void *)hook_vrtStretchNgb,     (void **)&real_vrtStretchNgb);
    patch_iat_slot(PARKAN_IAT_VRTROTATEIMAGEOLD, (void *)hook_vrtRotateImageOld, (void **)&real_vrtRotateImageOld);
    patch_iat_slot(PARKAN_IAT_VRTPUTSHADEDNGB,   (void *)hook_vrtPutShadedNgb,   (void **)&real_vrtPutShadedNgb);
    patch_iat_slot(PARKAN_IAT_N3DCLEARBUFFERS,   (void *)hook_n3dClearBuffers,   (void **)&real_n3dClearBuffers);
    patch_iat_slot(PARKAN_IAT_VRTSETFADERATIO,   (void *)hook_vrtSetFadeRatio,   (void **)&real_vrtSetFadeRatio);
    patch_iat_slot(PARKAN_IAT_VRTSETVIEWPOS,     (void *)hook_vrtSetViewPos,     (void **)&real_vrtSetViewPos);
    patch_iat_slot(PARKAN_IAT_VRTSETFADETABLE,   (void *)hook_vrtSetFadeTable,   (void **)&real_vrtSetFadeTable);
    patch_iat_slot(PARKAN_IAT_VRTLINE,           (void *)hook_vrtLine,           (void **)&real_vrtLine);
    patch_iat_slot(PARKAN_IAT_VRTRECTANGLE,      (void *)hook_vrtRectangle,      (void **)&real_vrtRectangle);
    patch_iat_slot(PARKAN_IAT_VRTUNBIND,         (void *)hook_vrtUnbind,         (void **)&real_vrtUnbind);
    patch_iat_slot(PARKAN_IAT_VRTPUTNGB,         (void *)hook_vrtPutNgb,         (void **)&real_vrtPutNgb);

    patch_rel32_call(PARKAN_CALL_ADV_BILLBOARD, PARKAN_ADDR_ADV_BILLBOARD, (void *)hook_adv_billboard_anim);
    patch_rel32_call(PARKAN_CALL_RENDER_MESH,   PARKAN_ADDR_RENDER_MESH,   (void *)hook_render_space_mesh);
    patch_rel32_call(PARKAN_CALL_DRAW_STAR_NAV, PARKAN_ADDR_DRAW_STAR,     (void *)hook_draw_star);
    patch_rel32_call(PARKAN_CALL_DRAW_STAR_BG,  PARKAN_ADDR_DRAW_STAR,     (void *)hook_draw_star);
    patch_rel32_call(PARKAN_CALL_TARGET_BOX_STAR, PARKAN_ADDR_TARGET_BOX,  (void *)hook_draw_target_box_star);
    patch_rel32_call(PARKAN_CALL_TARGET_BOX_SHIP, PARKAN_ADDR_TARGET_BOX,  (void *)hook_draw_target_box_ship);
    if (!game_is_first_edition())
        patch_rel32_call(PARKAN_CALL_TARGET_BOX_OBJ,  PARKAN_ADDR_TARGET_BOX,  (void *)hook_draw_target_box_obj);
    patch_proj_space_pts_entry();
}

void space_hires_sync_config(void)
{
    if (!g_init_done)
        return;
    int tw = 0, th = 0, lo_w = 640;
    BOOL want = get_target_hires_size(&tw, &th, &lo_w);
    int gw = 0, gh = 0, glo = 640;
    BOOL use_gpu = use_space_gpu_3d(&gw, &gh, &glo);
    if (g_vrt_hi && (!want || use_gpu || tw != g_hi_w || th != g_hi_h || lo_w != g_hi_lo_w)) {
        ensure_cs_init();
        EnterCriticalSection(&g_hi_cs);
        destroy_vrt_hi_locked();
        LeaveCriticalSection(&g_hi_cs);
    }
    if (g_gpu_w > 0 && (!use_gpu || gw != g_gpu_w || gh != g_gpu_h || glo != g_gpu_lo_w)) {
        g_gpu_has_frame = FALSE;
        g_gpu_rec_dirty = FALSE;
        g_gpu_rec_ready = FALSE;
        g_gpu_w = 0;
        g_gpu_h = 0;
        ngi_d3d9_discard_scene_3d();
        frame_interp_invalidate();
    }
}

void space_hires_invalidate_frame(void)
{
    ensure_cs_init();
    EnterCriticalSection(&g_hi_cs);
    g_hi_has_frame = FALSE;
    g_hi_frame_dirty = FALSE;
    if (g_gpu_has_frame && ngi_d3d9_in_scene_3d())
        ngi_d3d9_discard_scene_3d();
    g_gpu_has_frame = FALSE;
    g_gpu_rec_dirty = FALSE;
    g_gpu_rec_ready = FALSE;
    g_gpu_pending_clear = FALSE;
    memset(g_hud_mask, 0, sizeof(g_hud_mask));
    LeaveCriticalSection(&g_hi_cs);
    frame_interp_invalidate();
}

void space_hires_on_vrt3d_flush(uintptr_t ret_addr)
{
    if (ret_addr == PARKAN_RET_HYPERSPACE_FLUSH) {
        space_hires_invalidate_frame();
        return;
    }
    if (g_gpu_rec_dirty) {
        ensure_cs_init();
        EnterCriticalSection(&g_hi_cs);
        if (g_gpu_rec_dirty)
            g_gpu_rec_ready = TRUE;
        LeaveCriticalSection(&g_hi_cs);
    }
    if (g_vrt_hi && g_hi_frame_dirty) {
        snapshot_vrt_hi_pixels();
        g_hi_frame_dirty = FALSE;
    }
}

void space_hires_mark_vrt3d_rect(void *vrt, int x0, int y0, int x1, int y1)
{
    if (!vrt || !is_committed(vrt))
        return;
    int vy0 = *(const int *)((const BYTE *)vrt + 0x60u);
    int vy1 = *(const int *)((const BYTE *)vrt + 0x68u);
    int vx0 = *(const int *)((const BYTE *)vrt + 0x5Cu);
    int vx1 = *(const int *)((const BYTE *)vrt + 0x64u);

    if (x0 < vx0) x0 = vx0;
    if (y0 < vy0) y0 = vy0;
    if (x1 > vx1) x1 = vx1;
    if (y1 > vy1) y1 = vy1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= WIDE_MAX_W) x1 = WIDE_MAX_W - 1;
    if (y1 >= 480) y1 = 479;
    if (x0 > x1 || y0 > y1)
        return;

    ensure_cs_init();
    EnterCriticalSection(&g_hi_cs);
    for (int y = y0; y <= y1; ++y) {
        const BYTE *rptr = *(const BYTE *const *)((const BYTE *)vrt + ngi_vrt_off_rows() + (size_t)y * 16u);
        BYTE *mrow = g_hud_mask + (size_t)y * WIDE_MAX_W;
        const BYTE *srow = g_vrt3d_shaded + (size_t)y * WIDE_MAX_W;
        if (!rptr) {
            memset(mrow + x0, 0, (size_t)(x1 - x0 + 1));
            continue;
        }
        for (int x = x0; x <= x1; ++x) {
            BYTE sv = srow[x];
            if (sv & 2u) {
                mrow[x] = 2u;
            } else if (rptr[x] == 0u) {
                mrow[x] = 1u;
            } else {
                mrow[x] = (sv & 1u) ? 2u : 0u;
            }
        }
    }
    LeaveCriticalSection(&g_hi_cs);
}

void space_hires_mark_2d_vrt_opaque(void *vrt)
{
    if (!vrt || !is_committed(vrt))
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

    if (sx0 < 0) sx0 = 0;
    if (sy0 < 0) sy0 = 0;
    if (sx1 >= WIDE_MAX_W) sx1 = WIDE_MAX_W - 1;
    if (sy1 >= 480) sy1 = 479;
    if (sx0 > sx1 || sy0 > sy1)
        return;

    ensure_cs_init();
    EnterCriticalSection(&g_hi_cs);
    size_t span = (size_t)(sx1 - sx0 + 1);
    for (int y = sy0; y <= sy1; ++y)
        memset(g_hud_mask + (size_t)y * WIDE_MAX_W + sx0, 0, span);
    LeaveCriticalSection(&g_hi_cs);
}

void space_hires_mask_push_opaque_rect(int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0)
        return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > WIDE_MAX_W) w = WIDE_MAX_W - x;
    if (y + h > 480) h = 480 - y;
    if (w <= 0 || h <= 0)
        return;

    ensure_cs_init();
    EnterCriticalSection(&g_hi_cs);
    if (g_mask_depth < MASK_STACK_MAX) {
        size_t sz = (size_t)w * (size_t)h;
        BYTE *saved = (BYTE *)HeapAlloc(GetProcessHeap(), 0, sz);
        if (saved) {
            for (int r = 0; r < h; ++r)
                memcpy(saved + (size_t)r * (size_t)w,
                       g_hud_mask + (size_t)(y + r) * WIDE_MAX_W + x, (size_t)w);
            g_mask_stack[g_mask_depth].x = x;
            g_mask_stack[g_mask_depth].y = y;
            g_mask_stack[g_mask_depth].w = w;
            g_mask_stack[g_mask_depth].h = h;
            g_mask_stack[g_mask_depth].data = saved;
            ++g_mask_depth;
        }
    }
    for (int r = 0; r < h; ++r)
        memset(g_hud_mask + (size_t)(y + r) * WIDE_MAX_W + x, 0, (size_t)w);
    LeaveCriticalSection(&g_hi_cs);
}

void space_hires_mask_pop_rect(int x, int y, int w, int h)
{
    ensure_cs_init();
    EnterCriticalSection(&g_hi_cs);
    if (g_mask_depth > 0) {
        --g_mask_depth;
        MaskSaveEntry *e = &g_mask_stack[g_mask_depth];
        int cw = e->w;
        int ch = e->h;
        if (e->x == x && e->y == y && cw == w && ch == h && e->data) {
            for (int r = 0; r < ch; ++r)
                memcpy(g_hud_mask + (size_t)(y + r) * WIDE_MAX_W + x,
                       e->data + (size_t)r * (size_t)cw, (size_t)cw);
        } else if (e->data) {
            for (int r = 0; r < ch; ++r) {
                int dy = e->y + r;
                if (dy >= 0 && dy < 480 && e->x >= 0 && e->x + cw <= WIDE_MAX_W)
                    memcpy(g_hud_mask + (size_t)dy * WIDE_MAX_W + e->x,
                           e->data + (size_t)r * (size_t)cw, (size_t)cw);
            }
        }
        if (e->data) {
            HeapFree(GetProcessHeap(), 0, e->data);
            e->data = NULL;
        }
    }
    LeaveCriticalSection(&g_hi_cs);
}

void space_hires_mask_shift_x(int dx)
{
    if (dx == 0)
        return;
    ensure_cs_init();
    EnterCriticalSection(&g_hi_cs);
    if (dx > 0 && dx < WIDE_MAX_W) {
        size_t keep = (size_t)(WIDE_MAX_W - dx);
        for (int y = 0; y < 480; ++y) {
            BYTE *row = g_hud_mask + (size_t)y * WIDE_MAX_W;
            memmove(row + dx, row, keep);
            memset(row, 0, (size_t)dx);
        }
    } else if (dx < 0 && -dx < WIDE_MAX_W) {
        int adx = -dx;
        size_t keep = (size_t)(WIDE_MAX_W - adx);
        for (int y = 0; y < 480; ++y) {
            BYTE *row = g_hud_mask + (size_t)y * WIDE_MAX_W;
            memmove(row, row + adx, keep);
            memset(row + keep, 0, (size_t)adx);
        }
    }
    for (int i = 0; i < g_mask_depth; ++i)
        g_mask_stack[i].x += dx;
    LeaveCriticalSection(&g_hi_cs);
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

BOOL space_hires_present_d3d9(HWND hwnd,
                              const DWORD *lo_bgra,
                              DWORD lo_pitch_px,
                              DWORD pres_w,
                              const RECT *viewport)
{
    if (!hwnd || !lo_bgra || !viewport || pres_w == 0 || pres_w > WIDE_MAX_W)
        return FALSE;
    if (!is_committed((const void *)PV(0x0044A7E8u)) ||
        !is_committed((const void *)PV(0x004AA494u)))
        return FALSE;
    if (G_GAME_MODE != 1u || G_VRT_3D == NULL ||
        cockpit_16x9_is_non_cockpit() || cockpit_16x9_is_walk3d())
        return FALSE;

    int gpu_w = 0, gpu_h = 0, gpu_lo_w = 640;
    if (!use_space_gpu_3d(&gpu_w, &gpu_h, &gpu_lo_w))
        return FALSE;

    ensure_cs_init();
    EnterCriticalSection(&g_hi_cs);
    if (!g_gpu_has_frame || g_gpu_lo_w != (int)pres_w) {
        LeaveCriticalSection(&g_hi_cs);
        return FALSE;
    }
    if (!ngi_d3d9_has_frame_3d() && !ngi_d3d9_in_scene_3d() && !g_gpu_rec_ready) {
        BOOL defer_first = (g_gpu_rec_dirty && frame_interp_space_has_pending_rec());
        LeaveCriticalSection(&g_hi_cs);
        return defer_first;
    }
    if (g_gpu_rec_ready && g_gpu_rec_dirty && frame_interp_space_has_pending_rec()) {
        if (!frame_interp_space_commit_and_render(hwnd, g_gpu_w, g_gpu_h, g_gpu_lo_w, 480)) {
            g_gpu_rec_dirty = FALSE;
            g_gpu_rec_ready = FALSE;
            LeaveCriticalSection(&g_hi_cs);
            return FALSE;
        }
        g_gpu_rec_dirty = FALSE;
        g_gpu_rec_ready = FALSE;
    }

    int pw = (int)pres_w;
    size_t ui_px = (size_t)pw * 480u;
    if (!g_gpu_ui_bgra || g_gpu_ui_cap < ui_px) {
        DWORD *nb = g_gpu_ui_bgra
            ? (DWORD *)HeapReAlloc(GetProcessHeap(), 0, g_gpu_ui_bgra, ui_px * sizeof(DWORD))
            : (DWORD *)HeapAlloc(GetProcessHeap(), 0, ui_px * sizeof(DWORD));
        if (!nb) {
            LeaveCriticalSection(&g_hi_cs);
            return FALSE;
        }
        g_gpu_ui_bgra = nb;
        g_gpu_ui_cap = ui_px;
    }

    int xoff = (pw - gpu_lo_w) / 2;
    for (int ly = 0; ly < 480; ++ly) {
        const BYTE  *mrow = g_hud_mask + (size_t)ly * WIDE_MAX_W;
        const DWORD *hrow = lo_bgra + (size_t)ly * (size_t)lo_pitch_px;
        DWORD       *drow = g_gpu_ui_bgra + (size_t)ly * (size_t)pw;
        for (int lx = 0; lx < pw; ++lx) {
            int mx = lx - xoff;
            BYTE m = (mx >= 0 && mx < WIDE_MAX_W) ? mrow[mx] : 0u;
            DWORD hp = hrow[lx];
            if (m == 0u) {
                drow[lx] = hp | 0xFF000000u;
            } else if (m == 1u) {
                drow[lx] = (hp == 0xFF000000u) ? 0x00000000u : (hp | 0xFF000000u);
            } else {
                drow[lx] = (hp & 0x00FFFFFFu) | 0x80000000u;
            }
        }
    }

    BOOL ok = ngi_d3d9_present_3d_with_ui(hwnd, g_gpu_ui_bgra, (DWORD)pw, (DWORD)pw, 480u, viewport);
    LeaveCriticalSection(&g_hi_cs);
    return ok;
}

BOOL space_hires_composite(const DWORD *lo_bgra, DWORD lo_pitch_px, DWORD pres_w,
                           DWORD vp_w, DWORD vp_h,
                           DWORD **out_bgra, DWORD *out_w, DWORD *out_h)
{
    if (!lo_bgra || !out_bgra || !out_w || !out_h || pres_w > WIDE_MAX_W)
        return FALSE;
    if (!resolve_ngi32_exports() || !ngi_ngiGetPalette)
        return FALSE;
    if (!is_committed((const void *)PV(0x0044A7E8u)) ||
        !is_committed((const void *)PV(0x004AA494u)))
        return FALSE;
    if (G_GAME_MODE != 1u || G_VRT_3D == NULL ||
        cockpit_16x9_is_non_cockpit() || cockpit_16x9_is_walk3d())
        return FALSE;

    ensure_cs_init();
    EnterCriticalSection(&g_hi_cs);
    if (!g_hi_has_frame || !g_hi_pixels_snap ||
        g_hi_snap_lo_w != (int)pres_w || g_hi_snap_w <= 0 || g_hi_snap_h <= 0) {
        LeaveCriticalSection(&g_hi_cs);
        return FALSE;
    }

    const BYTE *pal = ngi_ngiGetPalette();
    if (!pal || !is_committed(pal)) {
        LeaveCriticalSection(&g_hi_cs);
        return FALSE;
    }

    int sw = g_hi_snap_w;
    int sh = g_hi_snap_h;
    int ow = (vp_w > 0u && vp_w <= 8192u) ? (int)vp_w : sw;
    int oh = (vp_h > 0u && vp_h <= 4320u) ? (int)vp_h : sh;

    if (!ensure_out_bgra_locked(ow, oh) ||
        !ensure_lo_x_lut_locked(ow, (int)pres_w) ||
        !ensure_hi_x_lut_locked(ow, sw)) {
        LeaveCriticalSection(&g_hi_cs);
        return FALSE;
    }

    DWORD pal_bgra[256];
    pal_bgra[0] = 0xFF000000u;
    for (int i = 1; i < 256; ++i) {
        const BYTE *e = pal + (size_t)i * 4u;
        pal_bgra[i] = 0xFF000000u | ((DWORD)e[0] << 16) | ((DWORD)e[1] << 8) | (DWORD)e[2];
    }

    const uint16_t *x_lo  = g_x_lo_lut;
    const uint16_t *x_hi0 = g_x_hi0_lut;
    const uint16_t *x_hi1 = g_x_hi1_lut;
    BOOL exact_1to1  = (sw == ow && sh == oh);
    BOOL use_box_ssaa = (!exact_1to1 && (sw > ow || sh > oh));

    for (int vy = 0; vy < oh; ++vy) {
        int ly = (int)(((uint32_t)vy * 480u) / (uint32_t)oh);
        if (ly >= 480) ly = 479;
        const BYTE  *mrow = g_hud_mask + (size_t)ly * WIDE_MAX_W;
        const DWORD *hrow = lo_bgra + (size_t)ly * (size_t)lo_pitch_px;
        DWORD *drow       = g_hi_out_bgra + (size_t)vy * (size_t)ow;

        if (exact_1to1) {
            const BYTE *srow = g_hi_pixels_snap + (size_t)vy * (size_t)sw;
            for (int vx = 0; vx < ow; ++vx) {
                uint16_t lx = x_lo[vx];
                BYTE m = mrow[lx];
                if (m == 0u) {
                    drow[vx] = hrow[lx];
                } else if (m == 1u) {
                    DWORD hp = hrow[lx];
                    drow[vx] = (hp == 0xFF000000u) ? pal_bgra[srow[vx]] : hp;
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
                BYTE m = mrow[lx];
                if (m == 0u) {
                    drow[vx] = hrow[lx];
                } else if (m == 1u) {
                    DWORD hp = hrow[lx];
                    drow[vx] = (hp == 0xFF000000u)
                        ? sample_hi_box_bgra(g_hi_pixels_snap, sw, pal_bgra,
                                             x_hi0[vx], x_hi1[vx], hy0, hy1)
                        : hp;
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
                BYTE m = mrow[lx];
                if (m == 0u) {
                    drow[vx] = hrow[lx];
                } else if (m == 1u) {
                    DWORD hp = hrow[lx];
                    drow[vx] = (hp == 0xFF000000u) ? pal_bgra[srow[x_hi0[vx]]] : hp;
                } else {
                    drow[vx] = blend_shaded_bgra(hrow[lx], pal_bgra[srow[x_hi0[vx]]]);
                }
            }
        }
    }

    *out_bgra = g_hi_out_bgra;
    *out_w = (DWORD)ow;
    *out_h = (DWORD)oh;
    LeaveCriticalSection(&g_hi_cs);
    return TRUE;
}
