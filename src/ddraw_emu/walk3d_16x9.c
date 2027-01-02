/*
 * Нативный широкоформатный рендеринг 16:9 (856x480 Hor+) для пешего режима WALK3D.DLL.
 *
 * Поддерживает все режимы отображения от 1 лица:
 *   - Режим 2 (Без шлема): полный нативный 3D-буфер 856x480 Hor+, динамический HUD, бинокль.
 *   - Режим 1 (В шлеме): расширенный визор 776x273 Hor+ (40..816), процедурно расширенный
 *     шлем head.lib (856x480), перенесённые боковые шкалы/углы/иконки/энергия/оружие.
 *   - Режим 0 (320x240): центрирование 320x240 на экране 856x480.
 *   - Компьютер / терминал базы: нативный широкий монитор в визоре (776x273 в 16:9, 1040x273 в 21:9).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <intrin.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "walk3d_16x9.h"
#include "walk3d_16x9_art.h"
#include "walk3d_21x9_art.h"
#include "walk3d_hires.h"
#include "difficulty.h"
#include "walk3d_door_fix.h"
#include "gameplay_fixes.h"
#include "cockpit_16x9.h"
#include "video_config.h"
#include "frame_interp.h"
#include "game_ver.h"

extern HWND ddraw_emu_get_hwnd(void);
extern void ddraw_emu_clear_primary_rect(int x, int y, int w, int h);
extern void ddraw_emu_set_defer_present(BOOL defer);
extern BOOL ddraw_emu_get_defer_present(void);
extern void ddraw_emu_refresh_present(void);
extern void settings_menu_patch_font_glyph_color(void *font_ptr, BYTE ch, BYTE bad_color);

static void *g_patched_w3d_fonts[8];
static int   g_patched_w3d_font_cnt = 0;

/* --- RVA глобальных переменных и функций WALK3D.DLL (от ImageBase) --- */
#define W3D_RVA_CFG_W            WR(0x03B2FCu)
#define W3D_RVA_CFG_H            WR(0x03B300u)
#define W3D_RVA_FIRST_FRAME      WR(0x03B2B0u)
#define W3D_RVA_HELMET_MODE      WR(0x03B2B4u)
#define W3D_RVA_HDC              WR(0x066864u)
#define W3D_RVA_VRT_WEAPON       WR(0x0678E4u)
#define W3D_RVA_HALF_HFOV        WR(0x08C47Cu)
#define W3D_RVA_BASE_HFOV        WR(0x08C480u)
#define W3D_RVA_VP_X0            WR(0x0F0A30u)
#define W3D_RVA_VP_X1            WR(0x0F0A34u)
#define W3D_RVA_VP_Y0            WR(0x0F0A40u)
#define W3D_RVA_VP_Y1            WR(0x0F0A44u)
#define W3D_RVA_VRT_LEFT         WR(0x0F4100u)
#define W3D_RVA_VRT_RIGHT        WR(0x0F5F44u)
#define W3D_RVA_VRT_STATUS       WR(0x0F4130u)
#define W3D_RVA_HFOV             WR(0x0F5F50u)
#define W3D_RVA_VRT_ENERGY       WR(0x11F814u)
#define W3D_RVA_VRT_3D           WR(0x11F85Cu)
#define W3D_RVA_CORNER_BOTTOM    WR(0x11F998u)
#define W3D_RVA_AMMO_ARRAY       WR(0x11F9B8u)
#define W3D_RVA_MAX_ENERGY       WR(0x11FAD4u)
#define W3D_RVA_WEP_MAX_AMMO     WR(0x0F5EB4u)
#define W3D_RVA_CORNER_TOP       WR(0x159CC8u)
#define W3D_RVA_CUR_WEAPON       WR(0x15ACD4u)
#define W3D_RVA_AMMO_BAR_LEVEL   WR(0x15ACDCu)
#define W3D_RVA_VRT_TOPMSG       WR(0x15D150u)
#define W3D_RVA_CUR_ZONE         WR(0x1639ACu)
#define W3D_RVA_PAUSED           WR(0x163A78u)
#define W3D_RVA_GATE0_SND        WR(0x163BDCu)

#define W3D_RVA_VRT_SET_TRANSP   WR(0x16645Cu)
#define W3D_RVA_IAT_VRTUNBIND    WR(0x166464u)
#define W3D_RVA_IAT_VRTFLUSH     WR(0x1664A4u)
#define W3D_RVA_IAT_NGIORIGIN    WR(0x1664D0u)
#define W3D_RVA_IAT_VRTPUTNGB    WR(0x1664D4u)
#define W3D_RVA_IAT_VRTRECTANGLE WR(0x1664F0u)
#define W3D_RVA_IAT_VRTTEXTOUT   WR(0x1664F4u)
#define W3D_RVA_IAT_VRTPUTDIB    WR(0x1664F8u)
#define W3D_RVA_IAT_VRTBIND      WR(0x1664FCu)

#define W3D_RVA_TERM_ENTER_FN    WR(0x002170u)
#define W3D_RVA_TERM_LOAD_FN     WR(0x0022A0u)
#define W3D_RVA_TERM_EXIT_FN     WR(0x003940u)
#define W3D_RVA_TERM_CALL_ENTER  WR(0x006233u)
#define W3D_RVA_TERM_CALL_LOAD   WR(0x006238u)
#define W3D_RVA_TERM_CALL_EXIT   WR(0x006499u)
#define W3D_RVA_HELP_RIGHT_IMM   WR(0x0082F9u)
#define W3D_RVA_CALL_LEVEL_INIT  WR(0x017A8Eu)
#define W3D_RVA_FN_LEVEL_INIT    WR(0x01CF60u)
#define W3D_RVA_INIT_VP_DETOUR   WR(0x01D3EEu)
#define W3D_RVA_INIT_VP_CONT     WR(0x01D3F4u)
#define W3D_RVA_FAST_AMMO_MOV    WR(0x01F030u)
#define W3D_RVA_CALL_GATE0_STOP  WR(0x01F055u)
#define W3D_RVA_FN_SND_STOP      WR(0x02D050u)
#define W3D_RVA_DRAW_HELMET_HUD  WR(0x0252B0u)
#define W3D_RVA_DRAW_HUD_FN      WR(0x0253F0u)
#define W3D_RVA_REBUILD_VP       WR(0x029A60u)
#define W3D_RVA_REBUILD_VP_CONT  WR(0x029A69u)
#define W3D_RVA_BOOT_HUD_CALL    WR(0x02AE11u)
#define W3D_RVA_RET_TERM_RETREAT WR(0x01ACFEu)
#define W3D_RVA_RET_APPROACH     WR(0x027319u)
#define W3D_RVA_RET_SHIELD_RET   WR(0x02BB4Fu)

#define W3D_RVA_TERM_BG_NGBS     WR(0x04B968u)
#define W3D_RVA_TERM_ANIMS       WR(0x04BCA8u)
#define W3D_RVA_TERM_HITBOXES    WR(0x04DBA8u)
#define W3D_RVA_TERM_MASK_NGBS   WR(0x0607B0u)
#define W3D_RVA_TERM_OBJ_TYPE    WR(0x0607C0u)
#define W3D_RVA_TERM_ITEM_ICON   WR(0x06681Cu)
#define W3D_RVA_TERM_UI_SCREEN   WR(0x066820u)

typedef struct {
    void *ngb[3];
    int   x0, y0, x1, y1;
    int   stay_flag;
    int   active;
    int   layer;
    int   scr_group;
    int   click_cnt;
} CompAnimButton;

typedef struct {
    int x0, y0, x1, y1;
    int hover_anim_idx;
    int click_anim_idx;
    int is_hovered;
} CompHitbox;

typedef void *(__stdcall *FnVrtBind)(HDC hdc, int x, int y, int w, int h, DWORD flags);
typedef void  (__stdcall *FnVrtUnbind)(void *vrt);
typedef void  (__stdcall *FnVrtFlush)(void *vrt);
typedef void  (__stdcall *FnVrtPutNgb)(void *vrt, void *ngb);
typedef int   (__stdcall *FnVrtRectangle)(void *vrt, int color, int x0, int y0, int x1, int y1);
typedef int   (__stdcall *FnVrtTextOut)(void *vrt, void *font, const char *str, int len, int x, int y);
typedef void  (__stdcall *FnVrtPutDib)(void *vrt, void *dib);
typedef void  (__stdcall *FnVrtSetTransparent)(void *vrt, int enable);
typedef void  (__stdcall *FnNgiSetNgbOrigin)(void *ngb, int x, int y);
typedef int   (__cdecl   *FnTermHelper)(void);
typedef int   (__cdecl   *FnRebuildVp)(void);
typedef int   (__cdecl   *FnDrawHelmetHud)(void);

static uintptr_t     g_wbase              = 0;
static BOOL          g_hooks_installed    = FALSE;
static BOOL          g_active             = FALSE;
static BOOL          g_in_terminal        = FALSE;
static float         g_base_hfov_43       = 0.0f;
static float         g_last_scale         = 1.0f;
static int           g_applied_code_w     = -1;
static int           g_applied_ngb_w      = -1;
static int           g_hud_vrts_w         = -1;
static void         *g_temp_helmet_vrt    = NULL;
static BOOL          g_first_helmet_drawn = FALSE;

static void         *g_c1_cached_ngb      = NULL;
static int           g_c1_cached_w        = 0;
static BYTE          g_c1_pix[12][1040];
static BYTE          g_c1_opq[12][1040];

static void         *g_c4_cached_ngb      = NULL;
static int           g_c4_cached_w        = 0;
static BYTE          g_c4_pix[13][1040];
static BYTE          g_c4_opq[13][1040];

/* Маска непрозрачности 4:3 HEAD.NGB внутри визора 560x273 (для очистки углов COMP.LIB) */
static BYTE          g_head43_opq[273][560];
static BOOL          g_head43_valid       = FALSE;

/* Рабочие и запечённые буферы широкого терминала */
static BYTE          s_term_p0[273 * 560];
static BYTE          s_term_pff[273 * 560];
static BYTE          g_term_bg_wide[9][273][1040];
static BYTE          g_term_bg_valid[9];
static int           g_term_baked_w       = 0;

static BOOL          g_term_base_saved    = FALSE;
static int           g_term_hb_x0[16];
static int           g_term_hb_x1[16];

#define MAX_TERM_ORIGINS 80
static struct {
    void *ngb;
    int   x0;
    int   y0;
} g_term_origins[MAX_TERM_ORIGINS];
static int           g_term_origin_cnt    = 0;

#define MAX_TERM_MASKED_SPR 36
#define TERM_SPR_POOL_BYTES (420 * 1024)
static struct {
    void       *ngb;
    int         rx, ry, rw, rh;
    const BYTE *pix;
    const BYTE *opq;
} g_term_masked[MAX_TERM_MASKED_SPR];
static int           g_term_masked_cnt    = 0;
static BYTE          g_term_spr_pool[TERM_SPR_POOL_BYTES];
static size_t        g_term_spr_used      = 0;

static uintptr_t     g_init_vp_cont_addr  = 0;
static uintptr_t     g_rebuild_cont_addr  = 0;

static FnVrtBind     real_vrtBind         = NULL;
static FnVrtUnbind   real_vrtUnbind       = NULL;
static FnVrtFlush    real_vrtFlush        = NULL;
static FnVrtPutNgb   real_vrtPutNgb       = NULL;
static FnVrtRectangle real_vrtRectangle   = NULL;
static FnVrtTextOut  real_vrtTextOut      = NULL;
static FnVrtPutDib   real_vrtPutDib       = NULL;
static FnTermHelper  real_term_enter      = NULL;
static FnTermHelper  real_term_load       = NULL;
static FnTermHelper  real_term_exit       = NULL;
typedef void  (__cdecl   *FnSndStop)(void *snd_obj);
static FnTermHelper  real_level_init      = NULL;
static FnSndStop     real_gate0_stop      = NULL;
static BOOL          g_in_gate0_wait      = FALSE;
static BOOL          g_gate0_active       = FALSE;
static BOOL          g_gate0_skipped      = FALSE;
static BOOL          g_gate0_anim_ran     = FALSE;
static int           g_gate0_step         = 0;
static DWORD         g_gate0_start_ms     = 0;
static DWORD         g_gate0_total_ms     = 0;
static void         *g_gate0_snd_obj      = NULL;
static LARGE_INTEGER g_approach_qpc_freq  = { 0 };
static LONGLONG      g_approach_next_qpc  = 0;

/* Кэш исходных (4:3) координат NGB-спрайтов шлема (всего 1 + 37 + 55 = 93 макс.) */
#define MAX_TRACKED_NGBS 112

typedef struct {
    DWORD rva_array;
    int   count;
    int   shift_mult; /* 2 для правого края (dx2 = 2*xoff), 1 для центральной панели (xoff) */
} HelmetNgbGroup;

static const HelmetNgbGroup k_helmet_ngb_groups[] = {
    /* Правая сторона и правые индикаторы (+2*xoff) */
    { 0x12076Cu,  1, 2 }, /* Фон правой панели */
    { 0x0F1218u,  2, 2 }, /* Верхние правые индикаторы */
    { 0x066870u,  2, 2 }, /* Средние правые индикаторы */
    { 0x155CB0u, 16, 2 }, /* Шкала справа (16 кадров) */
    { 0x11F878u, 16, 2 }, /* Индикаторы справа (16 кадров) */

    /* Нижняя центральная полоса статусов (+xoff) */
    { 0x154524u,  1, 1 }, /* Положка статусных иконок */
    { 0x154490u,  6, 1 },
    { 0x08C810u,  6, 1 },
    { 0x154500u,  6, 1 },
    { 0x0790E8u,  6, 1 },
    { 0x08B618u,  6, 1 },
    { 0x08C4A0u,  6, 1 },
    { 0x15ACE8u,  6, 1 },
    { 0x067060u,  6, 1 },
    { 0x11F8F8u,  6, 1 }
};

static const DWORD k_corner_ngb_rvas[4] = {
    0x159CC8u, 0x15571Cu, 0x154520u, 0x11F998u
};

static void *g_tracked_ngb_ptr[MAX_TRACKED_NGBS];
static int   g_tracked_ngb_x[MAX_TRACKED_NGBS];
static int   g_tracked_ngb_y[MAX_TRACKED_NGBS];

static const struct {
    DWORD rva;
    DWORD orig_val;
    int   shift_mult;
} k_code_imm_patches[] = {
    /* Все нетерминальные записи vp_x1 для режима 1 (В шлеме): 258h (600) + 2*xoff */
    { 0x01774Du, 0x00000258u, 2 },
    { 0x01B72Fu, 0x00000258u, 2 },
    { 0x01B773u, 0x00000258u, 2 },
    { 0x01E826u, 0x00000258u, 2 },
    { 0x029EA5u, 0x00000258u, 2 },
    { 0x029F63u, 0x00000258u, 2 },
    { 0x02C7EEu, 0x00000258u, 2 },
    { 0x02C8CCu, 0x00000258u, 2 },

    /* Сообщения визора в режиме 2 (без шлема): x1 1D4h + xoff, x0 A8h + xoff */
    { 0x01EE8Au, 0x000001D4u, 1 },
    { 0x01EE91u, 0x000000A8u, 1 },
    { 0x01EFA0u, 0x000001D4u, 1 },
    { 0x01EFA7u, 0x000000A8u, 1 },
    { 0x01F4CBu, 0x000001D4u, 1 },
    { 0x01F4D2u, 0x000000A8u, 1 },
    { 0x0272C7u, 0x000001D4u, 1 },
    { 0x0272CEu, 0x000000A8u, 1 },
    { 0x02BAFDu, 0x000001D4u, 1 },
    { 0x02BB04u, 0x000000A8u, 1 }
};

static BOOL is_committed(const void *ptr)
{
    MEMORY_BASIC_INFORMATION mbi;
    return ptr && VirtualQuery(ptr, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT;
}

static BOOL is_wide_terminal_surface(int target_w)
{
    return (target_w == WALK3D_21X9_W || target_w == COCKPIT_16X9_W);
}

static void reset_terminal_caches(void)
{
    ZeroMemory(g_term_bg_valid, sizeof(g_term_bg_valid));
    g_term_baked_w    = 0;
    g_term_base_saved = FALSE;
    g_term_origin_cnt = 0;
    g_term_masked_cnt = 0;
    g_term_spr_used   = 0;
    g_patched_w3d_font_cnt = 0;
}

static void reset_session_caches(void)
{
    ZeroMemory(g_tracked_ngb_ptr, sizeof(g_tracked_ngb_ptr));
    ZeroMemory(g_tracked_ngb_x, sizeof(g_tracked_ngb_x));
    ZeroMemory(g_tracked_ngb_y, sizeof(g_tracked_ngb_y));
    g_base_hfov_43 = 0.0f;
    g_last_scale = 1.0f;
    g_applied_ngb_w = -1;
    g_hud_vrts_w = -1;
    g_temp_helmet_vrt = NULL;
    g_first_helmet_drawn = FALSE;
    g_c1_cached_ngb = NULL;
    g_c1_cached_w = 0;
    g_c4_cached_ngb = NULL;
    g_c4_cached_w = 0;
    g_head43_valid = FALSE;
    g_in_terminal = FALSE;
    g_in_gate0_wait = FALSE;
    g_gate0_active = FALSE;
    g_gate0_skipped = FALSE;
    g_gate0_anim_ran = FALSE;
    g_gate0_step = 0;
    g_gate0_start_ms = 0;
    g_gate0_total_ms = 0;
    g_gate0_snd_obj = NULL;
    g_approach_next_qpc = 0;
    reset_terminal_caches();
}

int walk3d_16x9_get_surface_w(void)
{
    if (!g_active || g_in_gate0_wait)
        return 640;
    VideoConfig cfg;
    video_config_get(&cfg);
    if (cfg.aspect == VIDEO_ASPECT_21_9)
        return WALK3D_21X9_W;
    if (cfg.aspect == VIDEO_ASPECT_16_9)
        return COCKPIT_16X9_W;
    return 640;
}

int walk3d_16x9_get_xoff(void)
{
    int w = walk3d_16x9_get_surface_w();
    return (w > 640) ? ((w - 640) / 2) : 0;
}

BOOL walk3d_16x9_is_wide_surface(void)
{
    return (walk3d_16x9_get_surface_w() > 640);
}

BOOL walk3d_16x9_is_terminal_active(void)
{
    return (g_active && g_in_terminal);
}

BOOL walk3d_16x9_is_wide_terminal(void)
{
    return (g_active && g_in_terminal && is_wide_terminal_surface(walk3d_16x9_get_surface_w()));
}

static FnNgiSetNgbOrigin get_ngi_set_origin(void)
{
    if (g_wbase && is_committed((const void *)(g_wbase + W3D_RVA_IAT_NGIORIGIN))) {
        FnNgiSetNgbOrigin fn = *(FnNgiSetNgbOrigin *)(g_wbase + W3D_RVA_IAT_NGIORIGIN);
        if (fn)
            return fn;
    }
    HMODULE ngi = GetModuleHandleA("ngi32.dll");
    return ngi ? (FnNgiSetNgbOrigin)GetProcAddress(ngi, "ngiSetNgbOrigin") : NULL;
}

static FnVrtSetTransparent get_vrt_set_transparent(void)
{
    if (g_wbase && is_committed((const void *)(g_wbase + W3D_RVA_VRT_SET_TRANSP)))
        return *(FnVrtSetTransparent *)(g_wbase + W3D_RVA_VRT_SET_TRANSP);
    HMODULE ngi = GetModuleHandleA("ngi32.dll");
    return ngi ? (FnVrtSetTransparent)GetProcAddress(ngi, "vrtSetBuffer") : NULL;
}

static void center_2d_vrt(void *vrt, int xoff)
{
    if (vrt && xoff != 0)
        *(int *)((BYTE *)vrt + ngi_vrt_off_x()) -= xoff;
}

static void patch_code_imm_dword(DWORD *p, DWORD orig, int shift_mult, int xoff)
{
    DWORD m    = (DWORD)shift_mult;
    DWORD want = orig + m * (DWORD)xoff;
    if (!is_committed(p))
        return;
    DWORD cur = *p;
    if (cur == want)
        return;
    if (cur != orig && cur != orig + m * 108u && cur != orig + m * 240u)
        return;

    DWORD old_prot = 0;
    if (VirtualProtect(p, sizeof(DWORD), PAGE_EXECUTE_READWRITE, &old_prot)) {
        *p = want;
        VirtualProtect(p, sizeof(DWORD), old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p, sizeof(DWORD));
    }
}

static void apply_code_patches(int target_w)
{
    if (!g_wbase)
        return;

    if (g_applied_code_w == target_w)
        return;

    int xoff = (target_w > 640) ? ((target_w - 640) / 2) : 0;
    int count = (int)(sizeof(k_code_imm_patches) / sizeof(k_code_imm_patches[0]));
    for (int i = 0; i < count; ++i) {
        DWORD *p = (DWORD *)(g_wbase + WR(k_code_imm_patches[i].rva));
        patch_code_imm_dword(p, k_code_imm_patches[i].orig_val,
                             k_code_imm_patches[i].shift_mult, xoff);
    }
    if (game_is_walk3d_jul97()) {
        patch_code_imm_dword((DWORD *)(g_wbase + 0x02E653u), 0x000001D4u, 1, xoff);
        patch_code_imm_dword((DWORD *)(g_wbase + 0x02E65Au), 0x000000A8u, 1, xoff);
    }

    /* Полоса выравнивания спрайтов Help.lib по правому краю центрированного текста (560 + xoff) */
    BYTE *help_mov = (BYTE *)(g_wbase + W3D_RVA_HELP_RIGHT_IMM);
    if (is_committed(help_mov) && (help_mov[0] == 0xB8u || help_mov[0] == 0xB9u)) {
        DWORD want = 0x230u + (DWORD)xoff;
        DWORD cur = *(const DWORD *)(help_mov + 1);
        if (cur == 0x230u || cur == 0x29Cu || cur == 0x320u || cur == 0x308u || cur == 0x410u) {
            DWORD old_prot = 0;
            if (cur != want && VirtualProtect(help_mov + 1, sizeof(DWORD), PAGE_EXECUTE_READWRITE, &old_prot)) {
                *(DWORD *)(help_mov + 1) = want;
                VirtualProtect(help_mov + 1, sizeof(DWORD), old_prot, &old_prot);
                FlushInstructionCache(GetCurrentProcess(), help_mov + 1, sizeof(DWORD));
            }
        }
    }

    g_applied_code_w = target_w;
}

static void sync_helmet_sprites(int target_w)
{
    if (!g_wbase)
        return;

    FnNgiSetNgbOrigin set_origin = get_ngi_set_origin();
    if (!set_origin)
        return;

    int xoff = (target_w > 640) ? ((target_w - 640) / 2) : 0;
    int dx2 = 2 * xoff;
    int slot = 0;
    BOOL dirty = (g_applied_ngb_w != target_w);

    /* 4 угловых спрайта визора: правые два (orig_x >= 320) сдвигаются на +2*xoff */
    for (int c = 0; c < 4; ++c) {
        void **pp = (void **)(g_wbase + WR(k_corner_ngb_rvas[c]));
        if (!is_committed(pp)) {
            ++slot;
            continue;
        }
        void *p = *pp;
        if (p && is_committed(p)) {
            if (p != g_tracked_ngb_ptr[slot]) {
                g_tracked_ngb_ptr[slot] = p;
                g_tracked_ngb_x[slot] = (int)*(const int16_t *)((const BYTE *)p + 0);
                g_tracked_ngb_y[slot] = (int)*(const int16_t *)((const BYTE *)p + 2);
                dirty = TRUE;
            }
        }
        ++slot;
    }

    /* Массивы правых шкал и нижней полосы статусных иконок */
    int ngroups = (int)(sizeof(k_helmet_ngb_groups) / sizeof(k_helmet_ngb_groups[0]));
    for (int g = 0; g < ngroups; ++g) {
        void **arr = (void **)(g_wbase + WR(k_helmet_ngb_groups[g].rva_array));
        for (int k = 0; k < k_helmet_ngb_groups[g].count; ++k) {
            if (slot >= MAX_TRACKED_NGBS)
                break;
            if (is_committed(&arr[k])) {
                void *p = arr[k];
                if (p && is_committed(p) && p != g_tracked_ngb_ptr[slot]) {
                    g_tracked_ngb_ptr[slot] = p;
                    g_tracked_ngb_x[slot] = (int)*(const int16_t *)((const BYTE *)p + 0);
                    g_tracked_ngb_y[slot] = (int)*(const int16_t *)((const BYTE *)p + 2);
                    dirty = TRUE;
                }
            }
            ++slot;
        }
    }

    if (!dirty)
        return;

    slot = 0;
    for (int c = 0; c < 4; ++c) {
        void **pp = (void **)(g_wbase + WR(k_corner_ngb_rvas[c]));
        void *p = is_committed(pp) ? *pp : NULL;
        if (p && p == g_tracked_ngb_ptr[slot] && is_committed(p)) {
            int dx = (g_tracked_ngb_x[slot] >= 320) ? dx2 : 0;
            set_origin(p, g_tracked_ngb_x[slot] + dx, g_tracked_ngb_y[slot]);
        }
        ++slot;
    }

    for (int g = 0; g < ngroups; ++g) {
        void **arr = (void **)(g_wbase + WR(k_helmet_ngb_groups[g].rva_array));
        int dx = k_helmet_ngb_groups[g].shift_mult * xoff;
        for (int k = 0; k < k_helmet_ngb_groups[g].count; ++k) {
            if (slot >= MAX_TRACKED_NGBS)
                break;
            void *p = is_committed(&arr[k]) ? arr[k] : NULL;
            if (p && p == g_tracked_ngb_ptr[slot] && is_committed(p))
                set_origin(p, g_tracked_ngb_x[slot] + dx, g_tracked_ngb_y[slot]);
            ++slot;
        }
    }

    g_applied_ngb_w = target_w;
}

static void adjust_viewport_and_fov(void)
{
    if (!g_wbase)
        return;

    float *p_base_hfov = (float *)(g_wbase + W3D_RVA_BASE_HFOV);
    float *p_cur_hfov  = (float *)(g_wbase + W3D_RVA_HFOV);
    float *p_half_hfov = (float *)(g_wbase + W3D_RVA_HALF_HFOV);

    if (g_base_hfov_43 <= 0.1f && is_committed(p_base_hfov)) {
        float val = *p_base_hfov;
        if (val >= 0.5f && val <= 2.5f)
            g_base_hfov_43 = val;
        else
            g_base_hfov_43 = 1.8f;
    }
    if (g_base_hfov_43 <= 0.1f)
        g_base_hfov_43 = 1.8f;

    int surface_w = walk3d_16x9_get_surface_w();
    int target_w = (g_in_terminal && !is_wide_terminal_surface(surface_w)) ? 640 : surface_w;
    apply_code_patches(target_w);

    int mode = *(const int *)(g_wbase + W3D_RVA_HELMET_MODE);
    int *p_x0 = (int *)(g_wbase + W3D_RVA_VP_X0);
    int *p_x1 = (int *)(g_wbase + W3D_RVA_VP_X1);
    float new_scale = 1.0f;

    if (mode == 1) {
        *p_x0 = 40;
        *p_x1 = target_w - 40;
        new_scale = (float)(target_w - 80) / 560.0f;
    } else if (mode == 2) {
        if (target_w > 640) {
            *p_x0 = 0;
            *p_x1 = target_w;
            new_scale = (float)target_w / 640.0f;
        } else {
            int cw = *(const int *)(g_wbase + W3D_RVA_CFG_W);
            if (cw <= 0 || cw > 640)
                cw = 640;
            int x0 = (640 - cw) / 2;
            *p_x0 = x0;
            *p_x1 = x0 + cw;
            new_scale = 1.0f;
        }
    } else {
        /* Низкое разрешение (режим 0): центрируем окно 320px */
        int w = *p_x1 - *p_x0;
        if (w <= 0 || w > 320)
            w = 320;
        int x0 = ((target_w - w) / 2) & ~3;
        *p_x0 = x0;
        *p_x1 = x0 + w;
        new_scale = 1.0f;
    }

    /* Hor+ FOV: сохраняем неизменным фокусное расстояние и вертикальный угол обзора */
    float target_base = 2.0f * atanf(tanf(g_base_hfov_43 * 0.5f) * new_scale);
    float old_cur = *p_cur_hfov;
    float old_base = *p_base_hfov;

    if (old_cur < old_base - 0.01f && old_cur > 0.1f && g_last_scale > 0.1f) {
        float cur_43 = 2.0f * atanf(tanf(old_cur * 0.5f) / g_last_scale);
        float target_cur = 2.0f * atanf(tanf(cur_43 * 0.5f) * new_scale);
        *p_base_hfov = target_base;
        *p_cur_hfov  = target_cur;
        *p_half_hfov = target_cur * 0.5f;
    } else {
        *p_base_hfov = target_base;
        *p_cur_hfov  = target_base;
        *p_half_hfov = target_base * 0.5f;
    }
    g_last_scale = new_scale;
}

static void __cdecl walk3d_16x9_on_init_vp(void)
{
    adjust_viewport_and_fov();
}

static void __cdecl walk3d_16x9_on_pre_rebuild(void)
{
    adjust_viewport_and_fov();
    sync_helmet_sprites(walk3d_16x9_get_surface_w());
}

static uintptr_t g_vp_x0_addr = 0;
static uintptr_t g_vp_x1_addr = 0;
static uintptr_t g_vp_y0_addr = 0;
static uintptr_t g_vp_y1_addr = 0;
static uintptr_t g_vrt_3d_addr = 0;

static __declspec(naked) void bridge_init_vp(void)
{
    __asm {
        pushad
        pushfd
        call walk3d_16x9_on_init_vp
        popfd
        popad
        mov eax, dword ptr [g_vp_x0_addr]
        mov ecx, dword ptr [eax]
        mov eax, dword ptr [g_vp_x1_addr]
        mov edi, dword ptr [eax]
        mov eax, dword ptr [g_vp_y0_addr]
        mov esi, dword ptr [eax]
        mov eax, dword ptr [g_vp_y1_addr]
        mov edx, dword ptr [eax]
        sub edi, ecx
        sub edx, esi
        mov eax, edi
        jmp dword ptr [g_init_vp_cont_addr]
    }
}

static __declspec(naked) void bridge_vp_rebuild(void)
{
    __asm {
        pushad
        pushfd
        call walk3d_16x9_on_pre_rebuild
        popfd
        popad
        sub esp, 40h
        mov ecx, dword ptr [g_vrt_3d_addr]
        mov ecx, dword ptr [ecx]
        jmp dword ptr [g_rebuild_cont_addr]
    }
}

static __declspec(naked) void bridge_vp_rebuild_jul97(void)
{
    __asm {
        pushad
        pushfd
        call walk3d_16x9_on_pre_rebuild
        popfd
        popad
        sub esp, 60h
        mov ecx, dword ptr [g_vrt_3d_addr]
        mov ecx, dword ptr [ecx]
        jmp dword ptr [g_rebuild_cont_addr]
    }
}

static int clamp_byte_val(int v)
{
    if (v < 0)
        return 0;
    if (v > 255)
        return 255;
    return v;
}

static BYTE quantize_rgb_to_candidates(int r, int g, int b, const PALETTEENTRY pal[256], const BYTE *cands, int cand_cnt)
{
    BYTE best_idx = cands[0];
    int best_err = 0x7FFFFFFF;
    for (int i = 0; i < cand_cnt; ++i) {
        BYTE idx = cands[i];
        int dr = r - (int)pal[idx].peRed;
        int dg = g - (int)pal[idx].peGreen;
        int db = b - (int)pal[idx].peBlue;
        int err = 2 * dr * dr + 4 * dg * dg + db * db;
        if (err < best_err) {
            best_err = err;
            best_idx = idx;
            if (err == 0)
                break;
        }
    }
    return best_idx;
}

static BYTE blend_dither_quantize(BYTE base_idx, int pr, int pg, int pb, int a, int dither,
                                  const PALETTEENTRY pal[256], const BYTE *cands, int cand_cnt)
{
    int tr, tg, tb;
    if (a >= 255) {
        tr = pr;
        tg = pg;
        tb = pb;
    } else {
        PALETTEENTRY bc = pal[base_idx];
        int inv = 255 - a;
        tr = (bc.peRed   * inv + pr * a + 127) / 255;
        tg = (bc.peGreen * inv + pg * a + 127) / 255;
        tb = (bc.peBlue  * inv + pb * a + 127) / 255;
    }
    tr = clamp_byte_val(tr + dither);
    tg = clamp_byte_val(tg + dither);
    tb = clamp_byte_val(tb + dither);
    return quantize_rgb_to_candidates(tr, tg, tb, pal, cands, cand_cnt);
}

typedef const PALETTEENTRY *(__stdcall *FnNgiGetPalette)(void);

static const PALETTEENTRY *get_ngi_palette(void)
{
    HMODULE ngi = GetModuleHandleA("ngi32.dll");
    if (!ngi)
        return NULL;
    FnNgiGetPalette fn = (FnNgiGetPalette)GetProcAddress(ngi, "ngiGetPalette");
    return fn ? fn() : NULL;
}

/* Применяет симметричный переход Варианта 1 / 1A, квантованный в палитру кожи шлема (head.lib#1) */
static void apply_variant1_helmet_transitions(BYTE *buf, int dst_w, int h, const BYTE src_bot[131][640])
{
    const int art_x0 = (dst_w == WALK3D_21X9_W) ? WALK3D_21X9_ART_X0 : WALK3D_16X9_ART_X0;
    const int art_y0 = (dst_w == WALK3D_21X9_W) ? WALK3D_21X9_ART_Y0 : WALK3D_16X9_ART_Y0;
    const int art_w  = (dst_w == WALK3D_21X9_W) ? WALK3D_21X9_ART_W  : WALK3D_16X9_ART_W;
    const int art_h  = (dst_w == WALK3D_21X9_W) ? WALK3D_21X9_ART_H  : WALK3D_16X9_ART_H;
    const unsigned int *art = (dst_w == WALK3D_21X9_W) ? k_walk3d_21x9_bot_art : k_walk3d_16x9_bot_art;

    if ((dst_w != COCKPIT_16X9_W && dst_w != WALK3D_21X9_W) || h != COCKPIT_16X9_H || art_y0 + art_h > h)
        return;

    const PALETTEENTRY *pal = get_ngi_palette();
    if (!pal || !is_committed(pal))
        return;

    BYTE used[256];
    ZeroMemory(used, sizeof(used));
    for (int ry = 0; ry < 131; ++ry) {
        for (int x = 0; x < 72; ++x)
            used[src_bot[ry][x]] = 1;
        for (int x = 568; x < 640; ++x)
            used[src_bot[ry][x]] = 1;
    }
    for (int ry = 66; ry < 131; ++ry) {
        for (int x = 290; x <= 350; ++x)
            used[src_bot[ry][x]] = 1;
    }

    BYTE cands[256];
    int cand_cnt = 0;
    int max_ch = 0;
    for (int i = 0; i < 256; ++i) {
        if (!used[i])
            continue;
        cands[cand_cnt++] = (BYTE)i;
        if (pal[i].peRed   > max_ch) max_ch = pal[i].peRed;
        if (pal[i].peGreen > max_ch) max_ch = pal[i].peGreen;
        if (pal[i].peBlue  > max_ch) max_ch = pal[i].peBlue;
    }
    if (cand_cnt < 4 || max_ch <= 16)
        return;

    static const int bayer4[4][4] = {
        {  0,  8,  2, 10 },
        { 12,  4, 14,  6 },
        {  3, 11,  1,  9 },
        { 15,  7, 13,  5 }
    };

    for (int ly = 0; ly < art_h; ++ly) {
        BYTE *row = buf + (size_t)(art_y0 + ly) * (size_t)dst_w;
        for (int lx = 0; lx < art_w; ++lx) {
            uint32_t argb = art[ly * art_w + lx];
            int a = (int)((argb >> 24) & 0xFFu);
            if (a == 0)
                continue;

            int pr = (int)((argb >> 16) & 0xFFu);
            int pg = (int)((argb >>  8) & 0xFFu);
            int pb = (int)(argb & 0xFFu);
            int dither = bayer4[ly & 3][lx & 3] - 8;

            int xL = art_x0 + lx;
            int xR = (dst_w - 1) - xL;
            row[xL] = blend_dither_quantize(row[xL], pr, pg, pb, a, dither, pal, cands, cand_cnt);
            row[xR] = blend_dither_quantize(row[xR], pr, pg, pb, a, dither, pal, cands, cand_cnt);
        }
    }
}

/* Процедурно расширяет 8-битный индексированный кадр шлема head.lib#1 до 856x480 (16:9) или 1120x480 (21:9) */
static void widen_helmet_frame_8bit(BYTE *buf, int dst_w, int h)
{
    if (!buf || (dst_w != COCKPIT_16X9_W && dst_w != WALK3D_21X9_W) || h != COCKPIT_16X9_H)
        return;

    int xoff = (dst_w - 640) / 2;
    int dx2  = 2 * xoff;
    const int l_cut = 72;
    const int r_cut = 568;
    const int center_w = r_cut - l_cut; /* 496 */
    const int right_w = 640 - r_cut;    /* 72 */
    static BYTE src_bot[131][640];
    BYTE src_row[640];

    for (int yy = 349; yy < h; ++yy)
        memcpy(src_bot[yy - 349], buf + (size_t)yy * (size_t)dst_w, sizeof(src_bot[0]));

    for (int y = 0; y < 349; ++y) {
        BYTE *row = buf + (size_t)y * (size_t)dst_w;
        memcpy(src_row, row, sizeof(src_row));

        if (y < 76) {
            /* Верхний купол шлема + тёмный овальный дисплей: бесшовное расширение плоской середины */
            memcpy(row + 320 + dx2, src_row + 320, 320);
            if (dx2 == 216) {
                for (int i = 0; i < 108; ++i)
                    row[320 + i] = src_row[319 - i];
                for (int i = 0; i < 108; ++i)
                    row[428 + i] = src_row[320 + (107 - i)];
            } else {
                for (int i = 0; i < 120; ++i)
                    row[320 + i] = src_row[319 - i];
                for (int i = 0; i < 120; ++i)
                    row[440 + i] = src_row[200 + i];
                for (int i = 0; i < 120; ++i)
                    row[560 + i] = src_row[320 + i];
                for (int i = 0; i < 120; ++i)
                    row[680 + i] = src_row[439 - i];
            }
        } else {
            /* Полоса визора: левая щека 0..39, открытый визор, правая щека dst_w-40..dst_w-1 */
            memset(row + 40, 0, (size_t)(dst_w - 80));
            memcpy(row + dst_w - 40, src_row + 600, 40);
        }
    }

    for (int y = 349; y < h; ++y) {
        int ry = y - 349;
        const BYTE *src = src_bot[ry];
        BYTE *row = buf + (size_t)y * (size_t)dst_w;

        /* Нижняя панель: левая щека 0..71, сдвинутая центральная консоль +xoff, правая +2*xoff */
        memcpy(row + dst_w - right_w, src + r_cut, (size_t)right_w);
        memmove(row + l_cut + xoff, src + l_cut, (size_t)center_w);

        /* Плавная фоновая фактура кожи (колонки 71..73 и 565..567 без точек динамиков и диагональных швов) */
        for (int i = 0; i < xoff; ++i) {
            uint32_t h1 = (uint32_t)(i * 73 + y * 37) ^ (uint32_t)((i + 11) * 19 + y * 13);
            int sy = ry;
            if (y >= 355 && i > 0 && i < xoff - 1) {
                int dy = (int)((h1 >> 3) % 3u) - 1;
                int ny = y + dy;
                if (ny < 355) ny = 355;
                if (ny >= h) ny = h - 1;
                sy = ny - 349;
            }
            int lx = (i == 0) ? 71 : ((i == xoff - 1) ? 72 : (71 + (int)(h1 % 3u)));
            row[l_cut + i] = src_bot[sy][lx];

            int ri = xoff - 1 - i;
            uint32_t h2 = (uint32_t)(ri * 73 + y * 37) ^ (uint32_t)((ri + 11) * 19 + y * 13);
            int sy2 = ry;
            if (y >= 355 && i > 0 && i < xoff - 1) {
                int dy2 = (int)((h2 >> 3) % 3u) - 1;
                int ny2 = y + dy2;
                if (ny2 < 355) ny2 = 355;
                if (ny2 >= h) ny2 = h - 1;
                sy2 = ny2 - 349;
            }
            int rx = (i == 0) ? 567 : ((i == xoff - 1) ? 568 : (565 + (int)(h2 % 3u)));
            row[r_cut + xoff + i] = src_bot[sy2][rx];
        }
    }

    if (dst_w == COCKPIT_16X9_W || dst_w == WALK3D_21X9_W)
        apply_variant1_helmet_transitions(buf, dst_w, h, src_bot);
}

/* Двухпроходный захват NGB-маски (0x00 / 0xFF) во временный VRT для сохранения прозрачности и индекса 0 */
static BOOL extract_ngb_two_pass(int rx, int ry, int rw, int rh, void *ngb, BYTE *out_p0, BYTE *out_pff)
{
    if (!g_wbase || !real_vrtBind || !real_vrtPutNgb || !real_vrtUnbind || !ngb)
        return FALSE;
    if (rw <= 0 || rh <= 0)
        return FALSE;
    if (!is_committed((const void *)(g_wbase + W3D_RVA_HDC)))
        return FALSE;
    HDC hdc = *(HDC *)(g_wbase + W3D_RVA_HDC);
    if (!hdc)
        return FALSE;

    /* NGI32!vrtBind требует x >= 0, y >= 0 и кратность x и w четырём (иначе Error No.37) */
    int bind_x = (rx < 0) ? 0 : (rx & ~3);
    int bind_y = (ry < 0) ? 0 : ry;
    int right  = rx + rw;
    int bot    = ry + rh;
    int bind_w = ((right - bind_x) + 3) & ~3;
    if (bind_w < 4) bind_w = 4;
    int bind_h = bot - bind_y;
    if (bind_h < 1) bind_h = 1;

    void *tmp = real_vrtBind(hdc, bind_x, bind_y, bind_w, bind_h, 0);
    if (!tmp)
        return FALSE;

    int vw = *(const int *)((const BYTE *)tmp + 0x7Cu);
    int vh = *(const int *)((const BYTE *)tmp + 0x80u);
    BYTE *bits = *(BYTE *const *)((const BYTE *)tmp + 0x4Cu);
    int off_x = rx - bind_x;
    int off_y = ry - bind_y;
    BOOL ok = (bits != NULL && off_x >= 0 && off_y >= 0 && off_x + rw <= vw && off_y + rh <= vh);

    if (ok) {
        size_t sz = (size_t)vw * (size_t)vh;
        memset(bits, 0x00, sz);
        real_vrtPutNgb(tmp, ngb);
        for (int y = 0; y < rh; ++y)
            memcpy(out_p0 + (size_t)y * (size_t)rw,
                   bits + (size_t)(off_y + y) * (size_t)vw + (size_t)off_x,
                   (size_t)rw);

        memset(bits, 0xFF, sz);
        real_vrtPutNgb(tmp, ngb);
        for (int y = 0; y < rh; ++y)
            memcpy(out_pff + (size_t)y * (size_t)rw,
                   bits + (size_t)(off_y + y) * (size_t)vw + (size_t)off_x,
                   (size_t)rw);
    }

    real_vrtUnbind(tmp);
    return ok;
}

static BOOL bake_c1_wide(void *ngb, int visor_w)
{
    enum { RW = 588, RH = 12 };
    if (visor_w <= 560 || visor_w > 1040)
        return FALSE;
    BYTE p0[RW * RH];
    BYTE pff[RW * RH];
    if (!extract_ngb_two_pass(36, 76, RW, RH, ngb, p0, pff))
        return FALSE;

    int mid_w = visor_w - 200;
    for (int y = 0; y < RH; ++y) {
        for (int bx = 0; bx < visor_w; ++bx) {
            int src_sx;
            if (bx < 100)
                src_sx = 40 + bx;
            else if (bx >= visor_w - 100)
                src_sx = 500 + (bx - (visor_w - 100));
            else
                src_sx = 140 + ((bx - 100) * 360) / mid_w;
            int lx = src_sx - 36;
            int idx = y * RW + lx;
            g_c1_opq[y][bx] = (pff[idx] == p0[idx]) ? 1 : 0;
            g_c1_pix[y][bx] = p0[idx];
        }
    }
    g_c1_cached_ngb = ngb;
    g_c1_cached_w   = visor_w;
    return TRUE;
}

static BOOL bake_c4_wide(void *ngb, int visor_w)
{
    enum { RW = 504, RH = 14 };
    if (visor_w <= 560 || visor_w > 1040)
        return FALSE;
    BYTE p0[RW * RH];
    BYTE pff[RW * RH];
    if (!extract_ngb_two_pass(68, 336, RW, RH, ngb, p0, pff))
        return FALSE;

    int xoff = (visor_w - 560) / 2;
    ZeroMemory(g_c4_opq, sizeof(g_c4_opq));
    ZeroMemory(g_c4_pix, sizeof(g_c4_pix));
    for (int cy = 0; cy < 13; ++cy) {
        for (int u = 0; u < 500; ++u) {
            int bx;
            if (u < 25)
                bx = 30 + u;
            else if (u < 475)
                bx = 30 + u + xoff;
            else
                bx = 30 + u + 2 * xoff;
            int lx = 2 + u;
            int idx = cy * RW + lx;
            g_c4_opq[cy][bx] = (pff[idx] == p0[idx]) ? 1 : 0;
            g_c4_pix[cy][bx] = p0[idx];
        }
    }
    g_c4_cached_ngb = ngb;
    g_c4_cached_w   = visor_w;
    return TRUE;
}

/* --- Широкоформатный (16:9 / 21:9) компьютер/терминал на базах и кораблях --- */

enum {
    TERM_SPR_RIGHT       = 1,
    TERM_SPR_CENTER_DASH = 2,
    TERM_SPR_NSPEC       = 3,
    TERM_TOP_CENTER_DX   = 108, /* 211.5 -> 319.5 (центр верхнего заголовка) */
    TERM_BOT_CENTER_DX   = 80   /* 239.5 -> 319.5 (центр нижней кнопки FON1) */
};

static int pingpong_coord(int idx, int lo, int hi)
{
    int len = hi - lo + 1;
    int period = 2 * len;
    int m = idx % period;
    if (m < 0)
        m += period;
    return (m < len) ? (lo + m) : (hi - (m - len));
}

static BYTE sample_clean_bg(const BYTE *src, const BYTE *src_pff, const BYTE *clean_fallback,
                            int y, int sx)
{
    int lx = sx - 40;
    if (lx < 0) lx = 0;
    if (lx >= 560) lx = 559;
    BOOL is_transp = (src_pff && src_pff[y * 560 + lx] != src[y * 560 + lx]);
    BOOL is_head   = (g_head43_valid && g_head43_opq[y][lx]);
    if (is_transp || (is_head && y <= 7))
        return 0x00u;
    if (is_head)
        return clean_fallback[y * 560 + (100 - 40)];
    return src[y * 560 + lx];
}

static void bake_head43_mask(void *head_ngb)
{
    if (!head_ngb || g_head43_valid || !is_committed(head_ngb))
        return;
    const int16_t *h = (const int16_t *)head_ngb;
    if (h[0] != 0 || h[1] != 0 || h[2] < 639 || h[3] < 479)
        return;
    if (!extract_ngb_two_pass(40, 76, 560, 273, head_ngb, s_term_p0, s_term_pff))
        return;

    for (int y = 0; y < 273; ++y) {
        for (int x = 0; x < 560; ++x) {
            int i = y * 560 + x;
            g_head43_opq[y][x] = (s_term_pff[i] == s_term_p0[i]) ? 1 : 0;
        }
    }
    g_head43_valid = TRUE;
}

static void bake_top_bar_row(BYTE *dst_row, const BYTE *src, const BYTE *src_pff,
                             const BYTE *clean_fb, int y, int visor_w, int xoff)
{
    int dx2       = 2 * xoff;
    int top_shift = xoff + TERM_TOP_CENTER_DX;
    for (int bx = 0; bx < visor_w; ++bx) {
        int x = 40 + bx;
        if (x < 76) {
            int lx = x - 40;
            if (y <= 7 || (src_pff && src_pff[y * 560 + lx] != src[y * 560 + lx]))
                dst_row[bx] = sample_clean_bg(src, src_pff, clean_fb, y, x);
            else
                dst_row[bx] = src[y * 560 + lx];
        } else if (x < 76 + top_shift) {
            int sx = pingpong_coord(x - 76, 348, 467);
            dst_row[bx] = sample_clean_bg(src, src_pff, clean_fb, y, sx);
        } else if (x < 348 + top_shift) {
            dst_row[bx] = sample_clean_bg(src, src_pff, clean_fb, y, x - top_shift);
        } else if (x < 468 + dx2) {
            int sx = pingpong_coord(x - (348 + top_shift), 348, 467);
            dst_row[bx] = sample_clean_bg(src, src_pff, clean_fb, y, sx);
        } else {
            int sx = x - dx2;
            if (sx < 546 || y <= 7 || (src_pff && src_pff[y * 560 + (sx - 40)] != src[y * 560 + (sx - 40)]))
                dst_row[bx] = sample_clean_bg(src, src_pff, clean_fb, y, sx);
            else
                dst_row[bx] = src[y * 560 + (sx - 40)];
        }
    }
}

static void bake_crt_interior_row(BYTE *dst_row, const BYTE *src, int src_y, int visor_w, int xoff)
{
    int dx2 = 2 * xoff;
    for (int bx = 0; bx < visor_w; ++bx) {
        int x = 40 + bx;
        if (x < 74) {
            dst_row[bx] = src[src_y * 560 + (x - 40)];
        } else if (x < 74 + xoff) {
            int sx = 74 + (xoff - 1) - (x - 74);
            dst_row[bx] = src[src_y * 560 + (sx - 40)];
        } else if (x < 566 + xoff) {
            int sx = x - xoff;
            dst_row[bx] = src[src_y * 560 + (sx - 40)];
        } else if (x < 566 + dx2) {
            int sx = 565 - (x - (566 + xoff));
            dst_row[bx] = src[src_y * 560 + (sx - 40)];
        } else {
            int sx = x - dx2;
            dst_row[bx] = src[src_y * 560 + (sx - 40)];
        }
    }
}

static BOOL bake_term_bg_wide(int bg_idx, int visor_w)
{
    if (bg_idx < 0 || bg_idx >= 9 || visor_w <= 560 || visor_w > 1040 || !g_wbase)
        return FALSE;

    void **pp_bg = (void **)(g_wbase + W3D_RVA_TERM_BG_NGBS);
    if (!is_committed(pp_bg) || !pp_bg[bg_idx] || !is_committed(pp_bg[bg_idx]))
        return FALSE;

    if (g_term_baked_w != visor_w) {
        ZeroMemory(g_term_bg_valid, sizeof(g_term_bg_valid));
        g_term_baked_w = visor_w;
    }

    int xoff = (visor_w - 560) / 2;
    int dx2  = 2 * xoff;

    if (bg_idx < 3) {
        /* FON1_1..3 */
        if (!extract_ngb_two_pass(40, 76, 560, 273, pp_bg[bg_idx], s_term_p0, s_term_pff))
            return FALSE;

        for (int y = 0; y < 273; ++y) {
            int sy = 76 + y;
            BYTE *dst = g_term_bg_wide[bg_idx][y];
            if (sy <= 114) {
                bake_top_bar_row(dst, s_term_p0, s_term_pff, s_term_p0, y, visor_w, xoff);
            } else if (sy <= 307) {
                bake_crt_interior_row(dst, s_term_p0, y, visor_w, xoff);
            } else {
                int bot_shift = xoff + TERM_BOT_CENTER_DX;
                for (int bx = 0; bx < visor_w; ++bx) {
                    int x = 40 + bx;
                    if (x <= 88) {
                        int lx = x - 40;
                        dst[bx] = (s_term_pff[y * 560 + lx] != s_term_p0[y * 560 + lx])
                                ? 0x00u : s_term_p0[y * 560 + lx];
                    } else if (x <= 88 + bot_shift) {
                        int sx = pingpong_coord((88 + bot_shift) - x, 89, 390);
                        dst[bx] = sample_clean_bg(s_term_p0, s_term_pff, s_term_p0, y, sx);
                    } else if (x <= 390 + bot_shift) {
                        dst[bx] = sample_clean_bg(s_term_p0, s_term_pff, s_term_p0, y, x - bot_shift);
                    } else if (x <= 390 + dx2) {
                        int d  = x - (391 + bot_shift);
                        int sx = pingpong_coord(301 - d, 89, 390);
                        dst[bx] = sample_clean_bg(s_term_p0, s_term_pff, s_term_p0, y, sx);
                    } else {
                        int sx = x - dx2;
                        if (sx < 540)
                            dst[bx] = sample_clean_bg(s_term_p0, s_term_pff, s_term_p0, y, sx);
                        else {
                            int lx = sx - 40;
                            dst[bx] = (s_term_pff[y * 560 + lx] != s_term_p0[y * 560 + lx])
                                    ? 0x00u : s_term_p0[y * 560 + lx];
                        }
                    }
                }
            }
        }
    } else {
        /* FON2_1..3 и FON3_1..3: центрированная приборная панель в расширенном мониторе FON1 */
        static BYTE s_fon1_560[273 * 560];
        void *ngb_f1 = pp_bg[bg_idx % 3];
        if (!ngb_f1 || !is_committed(ngb_f1))
            ngb_f1 = pp_bg[0];
        if (!ngb_f1 || !extract_ngb_two_pass(40, 76, 560, 273, ngb_f1, s_fon1_560, s_term_pff))
            return FALSE;
        if (!extract_ngb_two_pass(40, 76, 560, 273, pp_bg[bg_idx], s_term_p0, s_term_pff))
            return FALSE;

        for (int y = 0; y < 273; ++y) {
            int sy = 76 + y;
            BYTE *dst = g_term_bg_wide[bg_idx][y];
            if (sy <= 113) {
                bake_top_bar_row(dst, s_term_p0, s_term_pff, s_fon1_560, y, visor_w, xoff);
            } else if (sy <= 304) {
                bake_crt_interior_row(dst, s_fon1_560, y, visor_w, xoff);
            } else if (sy <= 334) {
                int sym_y = (304 - (sy - 305)) - 76;
                bake_crt_interior_row(dst, s_fon1_560, sym_y, visor_w, xoff);
            } else if (sy <= 337) {
                int rim_y = (305 + (sy - 335)) - 76;
                bake_crt_interior_row(dst, s_fon1_560, rim_y, visor_w, xoff);
            } else {
                for (int bx = 0; bx < visor_w; ++bx) {
                    int x = 40 + bx;
                    if (x < 74)
                        dst[bx] = s_fon1_560[y * 560 + (x - 40)];
                    else if (x >= 566 + dx2)
                        dst[bx] = s_fon1_560[y * 560 + ((x - dx2) - 40)];
                    else
                        dst[bx] = s_fon1_560[y * 560 + (100 - 40)];
                }
            }

            if (sy >= 114 && sy <= 335) {
                for (int sx = 44; sx <= 595; ++sx) {
                    int si = y * 560 + (sx - 40);
                    if (s_term_pff[si] != s_term_p0[si])
                        continue;
                    if (g_head43_valid && g_head43_opq[y][sx - 40])
                        continue;
                    int bx = (sx + xoff) - 40;
                    if (bx >= 0 && bx < visor_w)
                        dst[bx] = s_term_p0[si];
                }
            }
        }
    }

    g_term_bg_valid[bg_idx] = 1;
    return TRUE;
}

static void record_term_origin(void *ngb)
{
    if (!ngb || !is_committed(ngb) || g_term_origin_cnt >= MAX_TERM_ORIGINS)
        return;
    for (int i = 0; i < g_term_origin_cnt; ++i) {
        if (g_term_origins[i].ngb == ngb)
            return;
    }
    const int16_t *h = (const int16_t *)ngb;
    g_term_origins[g_term_origin_cnt].ngb = ngb;
    g_term_origins[g_term_origin_cnt].x0  = (int)h[0];
    g_term_origins[g_term_origin_cnt].y0  = (int)h[1];
    ++g_term_origin_cnt;
}

static BOOL is_custom_masked_anim_idx(int idx)
{
    return (idx >= 0 && idx <= 3) || (idx >= 8 && idx <= 10) || (idx >= 27 && idx <= 30);
}

static void snapshot_and_sync_terminal_layout(int target_w)
{
    if (!g_wbase)
        return;

    CompHitbox *hb = (CompHitbox *)(g_wbase + W3D_RVA_TERM_HITBOXES);
    CompAnimButton *anims = (CompAnimButton *)(g_wbase + W3D_RVA_TERM_ANIMS);
    void **masks = (void **)(g_wbase + W3D_RVA_TERM_MASK_NGBS);

    if (!g_term_base_saved && is_committed(hb)) {
        for (int i = 0; i < 16; ++i) {
            g_term_hb_x0[i] = hb[i].x0;
            g_term_hb_x1[i] = hb[i].x1;
        }
        g_term_origin_cnt = 0;
        if (is_committed(anims)) {
            for (int i = 0; i < 31; ++i) {
                if (is_custom_masked_anim_idx(i))
                    continue;
                for (int f = 0; f < 3; ++f)
                    record_term_origin(anims[i].ngb[f]);
            }
        }
        if (is_committed(masks)) {
            for (int m = 0; m < 4; ++m)
                record_term_origin(masks[m]);
        }
        g_term_base_saved = TRUE;
    }

    if (!g_term_base_saved)
        return;

    BOOL wide_term = is_wide_terminal_surface(target_w);
    int xoff   = wide_term ? ((target_w - 640) / 2) : 0;
    int dx2    = 2 * xoff;
    int bot_dx = wide_term ? (xoff + TERM_BOT_CENTER_DX) : 0;

    if (is_committed(hb)) {
        for (int i = 0; i < 16; ++i) {
            int shift;
            if (i == 0 || i == 1 || i == 2 || i == 15)
                shift = dx2;
            else if (i == 4)
                shift = bot_dx;
            else
                shift = xoff;
            hb[i].x0 = g_term_hb_x0[i] + shift;
            hb[i].x1 = g_term_hb_x1[i] + shift;
        }
    }

    FnNgiSetNgbOrigin set_origin = get_ngi_set_origin();
    if (set_origin) {
        for (int i = 0; i < g_term_origin_cnt; ++i) {
            if (is_committed(g_term_origins[i].ngb))
                set_origin(g_term_origins[i].ngb, g_term_origins[i].x0 + xoff, g_term_origins[i].y0);
        }
    }

    int visor_w = (target_w > 640) ? (target_w - 80) : 560;
    if (g_term_baked_w != visor_w)
        ZeroMemory(g_term_bg_valid, sizeof(g_term_bg_valid));
}

static int find_term_spr_kind(void *ngb)
{
    if (!g_wbase || !ngb)
        return 0;
    CompAnimButton *anims = (CompAnimButton *)(g_wbase + W3D_RVA_TERM_ANIMS);
    if (!is_committed(anims))
        return 0;
    for (int i = 0; i < 31; ++i) {
        if (!is_custom_masked_anim_idx(i))
            continue;
        for (int f = 0; f < 3; ++f) {
            if (anims[i].ngb[f] == ngb) {
                if (i <= 3)  return TERM_SPR_RIGHT;
                if (i <= 10) return TERM_SPR_NSPEC;
                return TERM_SPR_CENTER_DASH;
            }
        }
    }
    return 0;
}

static BOOL blit_masked_spr_to_visor(BYTE *bits, int visor_w, void *ngb, int kind, int xoff)
{
    if (!bits || !ngb || !is_committed(ngb))
        return FALSE;

    int slot = -1;
    for (int i = 0; i < g_term_masked_cnt; ++i) {
        if (g_term_masked[i].ngb == ngb) {
            slot = i;
            break;
        }
    }

    if (slot < 0) {
        if (g_term_masked_cnt >= MAX_TERM_MASKED_SPR)
            return FALSE;
        const int16_t *h = (const int16_t *)ngb;
        int rx = (int)h[0];
        int ry = (int)h[1];
        int rw = (int)h[2] - rx + 1;
        int rh = (int)h[3] - ry + 1;
        if (rw <= 0 || rh <= 0 || (size_t)rw * (size_t)rh > sizeof(s_term_p0))
            return FALSE;
        size_t need = (size_t)rw * (size_t)rh * 2u;
        if (g_term_spr_used + need > TERM_SPR_POOL_BYTES)
            return FALSE;
        if (!extract_ngb_two_pass(rx, ry, rw, rh, ngb, s_term_p0, s_term_pff))
            return FALSE;

        slot = g_term_masked_cnt++;
        BYTE *dst_pix = g_term_spr_pool + g_term_spr_used;
        g_term_spr_used += (size_t)rw * (size_t)rh;
        BYTE *dst_opq = g_term_spr_pool + g_term_spr_used;
        g_term_spr_used += (size_t)rw * (size_t)rh;

        for (int ly = 0; ly < rh; ++ly) {
            int sy = ry + ly;
            for (int lx = 0; lx < rw; ++lx) {
                int sx = rx + lx;
                int idx = ly * rw + lx;
                BYTE opq = (s_term_pff[idx] == s_term_p0[idx]) ? 1 : 0;
                if (opq && g_head43_valid && sy >= 76 && sy < 349 && sx >= 40 && sx < 600 &&
                    g_head43_opq[sy - 76][sx - 40]) {
                    opq = 0;
                }
                dst_pix[idx] = s_term_p0[idx];
                dst_opq[idx] = opq;
            }
        }
        g_term_masked[slot].ngb = ngb;
        g_term_masked[slot].rx  = rx;
        g_term_masked[slot].ry  = ry;
        g_term_masked[slot].rw  = rw;
        g_term_masked[slot].rh  = rh;
        g_term_masked[slot].pix = dst_pix;
        g_term_masked[slot].opq = dst_opq;
    }

    int rx  = g_term_masked[slot].rx;
    int ry  = g_term_masked[slot].ry;
    int rw  = g_term_masked[slot].rw;
    int rh  = g_term_masked[slot].rh;
    int dx2 = 2 * xoff;
    const BYTE *pix = g_term_masked[slot].pix;
    const BYTE *opq = g_term_masked[slot].opq;

    for (int ly = 0; ly < rh; ++ly) {
        int sy = ry + ly;
        if (sy < 76 || sy >= 349)
            continue;
        BYTE *row = bits + (size_t)(sy - 76) * (size_t)visor_w;
        for (int lx = 0; lx < rw; ++lx) {
            int idx = ly * rw + lx;
            if (!opq[idx])
                continue;
            int sx = rx + lx;
            int dx;
            if (kind == TERM_SPR_RIGHT) {
                dx = sx + dx2;
            } else if (kind == TERM_SPR_CENTER_DASH) {
                if (sx < 45 || sx > 594)
                    continue;
                dx = sx + xoff;
            } else {
                if (sx <= 88)
                    dx = sx;
                else if (sx <= 390)
                    dx = sx + xoff + TERM_BOT_CENTER_DX;
                else
                    dx = sx + dx2;
            }
            int bx = dx - 40;
            if (bx >= 0 && bx < visor_w)
                row[bx] = pix[idx];
        }
    }
    return TRUE;
}

static void *__stdcall hook_walk3d_vrtBind(HDC hdc, int x, int y, int w, int h, DWORD flags)
{
    if (!real_vrtBind)
        return NULL;

    int target_w = walk3d_16x9_get_surface_w();
    int xoff = (target_w > 640) ? ((target_w - 640) / 2) : 0;
    BOOL wide = (target_w > 640);

    /* Полноэкранный временный буфер шлема (100251F1 / 100252F2) или чёрной очистки (10029DE4) */
    if (flags == 0 && x == 0 && y == 0 && w == 640 && h == 480) {
        void *vrt = real_vrtBind(hdc, 0, 0, wide ? target_w : 640, COCKPIT_16X9_H, 0);
        if (vrt)
            g_temp_helmet_vrt = vrt;
        return vrt;
    }

    /* Правая шкала (x=600 + 2*xoff) и статусная строка (x=176 + xoff) — разделяют NGB с G_VRT_3D */
    int req_x = x;
    if (wide && flags == 0) {
        if (x == 600 && y == 111 && w == 20 && h == 181)
            req_x = 600 + 2 * xoff;
        else if (x == 176 && y == 349 && w == 288 && h == 14)
            req_x = 176 + xoff;
    }

    void *vrt = real_vrtBind(hdc, req_x, y, w, h, flags);
    if (!vrt)
        return NULL;

    /* Верхнее сообщение визора, полоса энергии и иконка оружия — центрируем сдвигом vrt+0x124 */
    if (wide && flags == 0) {
        if ((x == 168 && y == 35  && w == 300 && h == 36) ||
            (x == 104 && y == 368 && w == 160 && h == 70) ||
            (x == 408 && y == 375 && w == 128 && h == 84)) {
            center_2d_vrt(vrt, xoff);
        }
    }

    /* Повторная привязка weapon_vrt (последний из 6 HUD-буферов в 10025187 / 1002CEF3) */
    if (flags == 0 && x == 408 && y == 375 && w == 128 && h == 84) {
        g_hud_vrts_w = target_w;
        sync_helmet_sprites(target_w);
    }

    /* Центрированный 560x273 терминал (резервная ветка при выключенном широком мониторе): +xoff */
    if (wide && flags == 2 && g_in_terminal && !is_wide_terminal_surface(target_w) && w == 560 && h == 273) {
        center_2d_vrt(vrt, xoff);
    }

    return vrt;
}

static void __stdcall hook_walk3d_vrtUnbind(void *vrt)
{
    if (vrt == g_temp_helmet_vrt)
        g_temp_helmet_vrt = NULL;
    walk3d_hires_on_vrt_unbind(vrt);
    if (real_vrtUnbind)
        real_vrtUnbind(vrt);
}

static void __stdcall hook_walk3d_vrtPutNgb(void *vrt, void *ngb);

static void draw_helmet_hud_jul97(void)
{
    if (!g_wbase || !real_vrtBind || !real_vrtUnbind || !real_vrtFlush)
        return;
    if (*(const int *)(g_wbase + W3D_RVA_HELMET_MODE) != 1)
        return;
    HDC hdc = *(HDC *)(g_wbase + W3D_RVA_HDC);
    if (!hdc)
        return;

    HMODULE ngi = GetModuleHandleA("NGI32.DLL");
    if (!ngi)
        ngi = GetModuleHandleA("ngi32.dll");
    if (!ngi)
        return;

    typedef void *(__stdcall *FnRsOpenLib)(const char *, int);
    typedef void *(__stdcall *FnRsLoad)(void *, int);
    typedef void  (__stdcall *FnRsCloseLib)(void *);
    typedef void  (__stdcall *FnNgiFree)(void *);
    FnRsOpenLib  pOpen  = (FnRsOpenLib)GetProcAddress(ngi, "rsOpenLib");
    FnRsLoad     pLoad  = (FnRsLoad)GetProcAddress(ngi, "rsLoad");
    FnRsCloseLib pClose = (FnRsCloseLib)GetProcAddress(ngi, "rsCloseLib");
    FnNgiFree    pFree  = (FnNgiFree)GetProcAddress(ngi, "ngiFree");
    if (!pOpen || !pLoad || !pClose || !pFree)
        return;

    void *lib = pOpen("head.lib", 0);
    if (!lib)
        return;
    void *head = pLoad(lib, 1);
    pClose(lib);
    if (!head)
        return;

    void *vrt = hook_walk3d_vrtBind(hdc, 0, 0, 640, 480, 0);
    if (vrt) {
        hook_walk3d_vrtPutNgb(vrt, head);
        if (*(const DWORD *)(g_wbase + W3D_RVA_PAUSED) == 0)
            real_vrtFlush(vrt);
        hook_walk3d_vrtUnbind(vrt);
    }
    pFree(head);
}

typedef MMRESULT (WINAPI *FnTimePeriod)(UINT);
static FnTimePeriod g_pTimeBeginPeriod = NULL;
static FnTimePeriod g_pTimeEndPeriod   = NULL;
static BOOL         g_time_api_inited  = FALSE;

static void walk3d_ensure_time_api(void)
{
    if (g_time_api_inited)
        return;
    g_time_api_inited = TRUE;
    HMODULE hm = GetModuleHandleA("winmm.dll");
    if (!hm)
        hm = LoadLibraryA("winmm.dll");
    if (hm) {
        g_pTimeBeginPeriod = (FnTimePeriod)GetProcAddress(hm, "timeBeginPeriod");
        g_pTimeEndPeriod   = (FnTimePeriod)GetProcAddress(hm, "timeEndPeriod");
    }
}

/*
 * Ограничение скорости анимаций подхода к терминалам и станции восстановления щитов
 * (20 шагов в 10026E60 -> ~0.65с) и обратного отхода (11 и 15 шагов в том же темпе ~31 к/с).
 * При активном D3D9 High-FPS прокачиваем frame_interp_tick для плавного движения камеры.
 */
static void walk3d_pace_approach_step(double step_ms)
{
    if (g_approach_qpc_freq.QuadPart == 0)
        QueryPerformanceFrequency(&g_approach_qpc_freq);
    if (g_approach_qpc_freq.QuadPart <= 0) {
        Sleep((DWORD)(step_ms + 0.5));
        return;
    }

    LONGLONG step_qpc = (LONGLONG)(step_ms * (double)g_approach_qpc_freq.QuadPart / 1000.0 + 0.5);
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);

    if (g_approach_next_qpc == 0 ||
        now.QuadPart - g_approach_next_qpc > step_qpc * 3 ||
        g_approach_next_qpc - now.QuadPart > step_qpc * 3) {
        g_approach_next_qpc = now.QuadPart + step_qpc;
    } else {
        g_approach_next_qpc += step_qpc;
    }

    walk3d_ensure_time_api();
    HWND hwnd = ddraw_emu_get_hwnd();
    BOOL interp = frame_interp_is_enabled();
    if (g_pTimeBeginPeriod)
        g_pTimeBeginPeriod(1);
    for (;;) {
        QueryPerformanceCounter(&now);
        LONGLONG rem = g_approach_next_qpc - now.QuadPart;
        if (rem <= 0)
            break;
        if (interp && hwnd)
            frame_interp_tick(hwnd);
        double rem_ms = (double)rem * 1000.0 / (double)g_approach_qpc_freq.QuadPart;
        if (rem_ms > 2.0)
            Sleep(1);
        else
            SwitchToThread();
    }
    if (g_pTimeEndPeriod)
        g_pTimeEndPeriod(1);
}

static void __stdcall hook_walk3d_vrtFlush(void *vrt)
{
    uintptr_t ret = (uintptr_t)_ReturnAddress();

    if (g_wbase && vrt != NULL) {
        void **pp_vrt3d = (void **)(g_wbase + W3D_RVA_VRT_3D);
        if (is_committed(pp_vrt3d) && vrt == *pp_vrt3d &&
            walk3d_door_fix_consume_skip_empty_flush()) {
            return;
        }
    }

    /* Первый кадр в режиме шлема (1002521D пропускает head.lib#1 при 0,0): принудительно рисуем широкий шлем */
    int target_w = walk3d_16x9_get_surface_w();
    if (target_w > 640 && !g_in_terminal && !g_first_helmet_drawn && g_wbase && vrt != NULL) {
        void **pp_vrt3d = (void **)(g_wbase + W3D_RVA_VRT_3D);
        if (is_committed(pp_vrt3d) && vrt == *pp_vrt3d &&
            *(const int *)(g_wbase + W3D_RVA_HELMET_MODE) == 1 &&
            *(const DWORD *)(g_wbase + W3D_RVA_PAUSED) == 0 &&
            *(const int *)(g_wbase + W3D_RVA_MAX_ENERGY) > 0) {
            g_first_helmet_drawn = TRUE;
            sync_helmet_sprites(target_w);
            if (game_is_walk3d_jul97())
                draw_helmet_hud_jul97();
            else
                ((FnDrawHelmetHud)(g_wbase + W3D_RVA_DRAW_HELMET_HUD))();
        }
    }

    if (vrt != g_temp_helmet_vrt)
        walk3d_hires_on_vrt_flush(vrt);
    BOOL defer = FALSE;
    if (g_wbase && vrt != NULL && walk3d_hires_is_mid_frame()) {
        void **pp_vrt3d  = (void **)(g_wbase + W3D_RVA_VRT_3D);
        void **pp_left   = (void **)(g_wbase + W3D_RVA_VRT_LEFT);
        void **pp_right  = (void **)(g_wbase + W3D_RVA_VRT_RIGHT);
        void **pp_status = (void **)(g_wbase + W3D_RVA_VRT_STATUS);
        void **pp_energy = (void **)(g_wbase + W3D_RVA_VRT_ENERGY);
        void **pp_topmsg = (void **)(g_wbase + W3D_RVA_VRT_TOPMSG);
        void **pp_weapon = (void **)(g_wbase + W3D_RVA_VRT_WEAPON);
        if (is_committed(pp_vrt3d) && vrt != *pp_vrt3d &&
            ((g_temp_helmet_vrt && vrt == g_temp_helmet_vrt) ||
             (is_committed(pp_left)   && vrt == *pp_left)    ||
             (is_committed(pp_right)  && vrt == *pp_right)   ||
             (is_committed(pp_status) && vrt == *pp_status)  ||
             (is_committed(pp_energy) && vrt == *pp_energy)  ||
             (is_committed(pp_topmsg) && vrt == *pp_topmsg)  ||
             (is_committed(pp_weapon) && vrt == *pp_weapon))) {
            defer = TRUE;
        }
    }
    BOOL prev_defer = ddraw_emu_get_defer_present();
    if (defer)
        ddraw_emu_set_defer_present(TRUE);
    if (real_vrtFlush)
        real_vrtFlush(vrt);
    if (defer)
        ddraw_emu_set_defer_present(prev_defer);

    if (g_wbase && !defer &&
        (ret == g_wbase + W3D_RVA_RET_APPROACH ||
         ret == g_wbase + W3D_RVA_RET_TERM_RETREAT ||
         ret == g_wbase + W3D_RVA_RET_SHIELD_RET)) {
        walk3d_pace_approach_step(32.5);
    }
}

static int __stdcall hook_walk3d_vrtRectangle(void *vrt, int color, int x0, int y0, int x1, int y1)
{
    uintptr_t ret = (uintptr_t)_ReturnAddress();
    if (walk3d_16x9_is_wide_terminal() && g_wbase && vrt != NULL) {
        void **pp_vrt3d = (void **)(g_wbase + W3D_RVA_VRT_3D);
        if (is_committed(pp_vrt3d) && vrt == *pp_vrt3d) {
            int xoff = (walk3d_16x9_get_surface_w() - 640) / 2;
            int ui_scr = is_committed((const void *)(g_wbase + W3D_RVA_TERM_UI_SCREEN))
                       ? *(const int *)(g_wbase + W3D_RVA_TERM_UI_SCREEN) : 0;
            int dx;
            if (y0 >= 88 && y1 <= 104)
                dx = (x0 >= 468) ? (2 * xoff) : (xoff + TERM_TOP_CENTER_DX);
            else if (ui_scr < 2 && y0 >= 280 && y1 <= 306 && x0 >= 416)
                dx = 2 * xoff;
            else if (ui_scr < 2 && y0 >= 316 && y1 <= 336)
                dx = xoff + TERM_BOT_CENTER_DX;
            else
                dx = xoff;
            x0 += dx;
            x1 += dx;
        }
    } else if (!g_in_terminal) {
        if (walk3d_hires_on_vrt3d_rectangle(vrt, ret, color, x0, y0, x1, y1))
            return 0;
    }
    return real_vrtRectangle ? real_vrtRectangle(vrt, color, x0, y0, x1, y1) : 0;
}

static void ensure_walk3d_font_patched(void *font)
{
    if (!font)
        return;
    for (int i = 0; i < g_patched_w3d_font_cnt; ++i) {
        if (g_patched_w3d_fonts[i] == font)
            return;
    }
    /* Удаляем лишний светло-зелёный пиксель (индекс 0xE6) в литере «а» (0xE0) шрифтов терминала */
    settings_menu_patch_font_glyph_color(font, 0xE0u, 0xE6u);
    if (g_patched_w3d_font_cnt < (int)(sizeof(g_patched_w3d_fonts) / sizeof(g_patched_w3d_fonts[0])))
        g_patched_w3d_fonts[g_patched_w3d_font_cnt++] = font;
}

static int __stdcall hook_walk3d_vrtTextOut(void *vrt, void *font, const char *str, int len, int x, int y)
{
    ensure_walk3d_font_patched(font);
    if (walk3d_16x9_is_wide_terminal() && g_wbase && vrt != NULL) {
        void **pp_vrt3d = (void **)(g_wbase + W3D_RVA_VRT_3D);
        if (is_committed(pp_vrt3d) && vrt == *pp_vrt3d) {
            int xoff = (walk3d_16x9_get_surface_w() - 640) / 2;
            int ui_scr = is_committed((const void *)(g_wbase + W3D_RVA_TERM_UI_SCREEN))
                       ? *(const int *)(g_wbase + W3D_RVA_TERM_UI_SCREEN) : 0;
            if (y >= 88 && y <= 104) {
                if (x >= 468)
                    x += 2 * xoff;
                else
                    x += xoff + TERM_TOP_CENTER_DX;
            } else if (ui_scr < 2 && y >= 280 && y <= 306 && x >= 416) {
                x += 2 * xoff;
            } else if (ui_scr < 2 && y >= 316 && y <= 336) {
                x += xoff + TERM_BOT_CENTER_DX;
            } else {
                x += xoff;
            }
        }
    } else if (!g_in_terminal && g_wbase && vrt != NULL && str && font && len > 0) {
        void **pp_vrt3d = (void **)(g_wbase + W3D_RVA_VRT_3D);
        if (is_committed(pp_vrt3d) && vrt == *pp_vrt3d && is_committed(vrt)) {
            int org_x = *(const int *)((const BYTE *)vrt + 0x04u);
            int org_y = *(const int *)((const BYTE *)vrt + 0x08u);
            int bx0 = org_x + x - 2;
            int by0 = org_y + y - 2;
            int bx1 = org_x + x + len * 12 + 8;
            int by1 = org_y + y + 24;
            BOOL diff = walk3d_hires_begin_vrt3d_text_diff(vrt, bx0, by0, bx1, by1);
            int rc = real_vrtTextOut ? real_vrtTextOut(vrt, font, str, len, x, y) : 0;
            if (diff)
                walk3d_hires_end_vrt3d_text_diff(vrt, bx0, by0, bx1, by1);
            return rc;
        }
    }
    return real_vrtTextOut ? real_vrtTextOut(vrt, font, str, len, x, y) : 0;
}

/* Отмечаем изменённые строки [y_rel_start .. y_rel_end] в таблице грязных интервалов NGI32 VRT */
static void mark_vrt_dirty_rows(void *vrt, int y_rel_start, int y_rel_end)
{
    if (!vrt || !is_committed(vrt))
        return;
    BYTE *v = (BYTE *)vrt;
    int x0 = *(const int *)(v + 0x5Cu);
    int y0 = *(const int *)(v + 0x60u);
    int x1 = *(const int *)(v + 0x64u);
    int y1 = *(const int *)(v + 0x68u);
    int gy_start = y0 + y_rel_start;
    int gy_end   = y0 + y_rel_end;
    if (gy_start < y0) gy_start = y0;
    if (gy_end   > y1) gy_end   = y1;
    if (gy_start > gy_end || x0 > x1)
        return;

    if (*(const BYTE *)(v + 0x48u) == 0) {
        size_t dirty_base = ngi_vrt_off_rows() - 8u;
        for (int gy = gy_start; gy <= gy_end; ++gy) {
            int32_t *slot = (int32_t *)(v + dirty_base + ((size_t)gy << 4));
            if (slot[0] > x0) slot[0] = x0;
            if (slot[1] < x1) slot[1] = x1;
        }
    }
    *(BYTE *)(v + 0x4Bu) = 0x11u;
    int32_t dirty_cnt = *(const int32_t *)(v + 0x88u);
    if (dirty_cnt >= 0)
        *(int32_t *)(v + 0x88u) = dirty_cnt + 1;
}

static void __stdcall hook_walk3d_vrtPutNgb(void *vrt, void *ngb)
{
    int target_w = walk3d_16x9_get_surface_w();
    int visor_w  = target_w - 80;
    BOOL wide_term = (g_active && g_in_terminal && is_wide_terminal_surface(target_w));

    /* Захват точной 4:3 маски HEAD.NGB до её расширения — один раз за сессию */
    if (!g_head43_valid && target_w > 640 && vrt != NULL && ngb != NULL && vrt == g_temp_helmet_vrt)
        bake_head43_mask(ngb);

    /* Расширяем маски c1/c4 и перехватываем графику широкого терминала внутри vrt_3d */
    if (visor_w > 560 && visor_w <= 1040 && (!g_in_terminal || wide_term) &&
        g_wbase && vrt != NULL && ngb != NULL) {
        void **pp_vrt3d = (void **)(g_wbase + W3D_RVA_VRT_3D);
        if (is_committed(pp_vrt3d) && vrt == *pp_vrt3d && is_committed(vrt)) {
            int vw = *(const int *)((const BYTE *)vrt + 0x7Cu);
            int vh = *(const int *)((const BYTE *)vrt + 0x80u);
            BYTE *bits = *(BYTE *const *)((const BYTE *)vrt + 0x4Cu);
            if (vw == visor_w && vh == 273 && bits != NULL) {
                void **pp_c1 = (void **)(g_wbase + W3D_RVA_CORNER_TOP);
                void **pp_c4 = (void **)(g_wbase + W3D_RVA_CORNER_BOTTOM);
                if (is_committed(pp_c1) && ngb == *pp_c1) {
                    if ((g_c1_cached_ngb == ngb && g_c1_cached_w == visor_w) || bake_c1_wide(ngb, visor_w)) {
                        for (int y = 0; y < 12; ++y) {
                            BYTE *row = bits + (size_t)y * (size_t)visor_w;
                            for (int x = 0; x < visor_w; ++x) {
                                if (g_c1_opq[y][x])
                                    row[x] = g_c1_pix[y][x];
                            }
                        }
                        mark_vrt_dirty_rows(vrt, 0, 11);
                        walk3d_hires_mark_opaque_bitmap(40, 76, visor_w, 12, &g_c1_opq[0][0], 1040);
                        return;
                    }
                } else if (is_committed(pp_c4) && ngb == *pp_c4) {
                    if ((g_c4_cached_ngb == ngb && g_c4_cached_w == visor_w) || bake_c4_wide(ngb, visor_w)) {
                        for (int cy = 0; cy < 13; ++cy) {
                            BYTE *row = bits + (size_t)(260 + cy) * (size_t)visor_w;
                            for (int x = 30; x <= visor_w - 31; ++x) {
                                if (g_c4_opq[cy][x])
                                    row[x] = g_c4_pix[cy][x];
                            }
                        }
                        mark_vrt_dirty_rows(vrt, 260, 272);
                        walk3d_hires_mark_opaque_bitmap(40, 336, visor_w, 13, &g_c4_opq[0][0], 1040);
                        return;
                    }
                } else if (wide_term) {
                    int xoff = (target_w - 640) / 2;

                    void **pp_bg = (void **)(g_wbase + W3D_RVA_TERM_BG_NGBS);
                    if (is_committed(pp_bg)) {
                        for (int i = 0; i < 9; ++i) {
                            if (ngb == pp_bg[i]) {
                                if ((g_term_bg_valid[i] && g_term_baked_w == visor_w) || bake_term_bg_wide(i, visor_w)) {
                                    for (int y = 0; y < 273; ++y)
                                        memcpy(bits + (size_t)y * (size_t)visor_w, g_term_bg_wide[i][y], (size_t)visor_w);
                                    mark_vrt_dirty_rows(vrt, 0, 272);
                                    return;
                                }
                                break;
                            }
                        }
                    }

                    int kind = find_term_spr_kind(ngb);
                    if (kind != 0 && blit_masked_spr_to_visor(bits, visor_w, ngb, kind, xoff)) {
                        mark_vrt_dirty_rows(vrt, 0, 272);
                        return;
                    }

                    void **pp_item = (void **)(g_wbase + W3D_RVA_TERM_ITEM_ICON);
                    if (is_committed(pp_item) && ngb == *pp_item && is_committed(ngb)) {
                        int16_t cur_x = *(const int16_t *)((const BYTE *)ngb + 0);
                        int16_t cur_y = *(const int16_t *)((const BYTE *)ngb + 2);
                        if ((cur_x == 256 || cur_x == 256 + 108 || cur_x == 256 + 240) && cur_x != 256 + xoff) {
                            FnNgiSetNgbOrigin set_origin = get_ngi_set_origin();
                            if (set_origin)
                                set_origin(ngb, 256 + xoff, (int)cur_y);
                        }
                    }
                }
            }
        }
    }

    if (real_vrtPutNgb)
        real_vrtPutNgb(vrt, ngb);

    if (!g_in_terminal && g_wbase && vrt != NULL && ngb != NULL) {
        void **pp_vrt3d = (void **)(g_wbase + W3D_RVA_VRT_3D);
        if (is_committed(pp_vrt3d) && vrt == *pp_vrt3d)
            walk3d_hires_on_vrt3d_put_ngb(vrt, ngb);
    }

    if (target_w > 640 && vrt != NULL && vrt == g_temp_helmet_vrt) {
        int vw = *(const int *)((const BYTE *)vrt + 0x7Cu);
        int vh = *(const int *)((const BYTE *)vrt + 0x80u);
        BYTE *bits = *(BYTE *const *)((const BYTE *)vrt + 0x4Cu);
        if (vw == target_w && vh == COCKPIT_16X9_H && bits) {
            widen_helmet_frame_8bit(bits, vw, vh);
            mark_vrt_dirty_rows(vrt, 0, vh - 1);
        }
    }
}

static void __stdcall hook_walk3d_vrtPutDib(void *vrt, void *dib)
{
    walk3d_hires_invalidate_frame();
    if (real_vrtPutDib)
        real_vrtPutDib(vrt, dib);

    /* Очистка правого крыла (>640) при заливке 640x480 чёрным DIB [1003B398] */
    if (walk3d_16x9_is_wide_surface() && vrt && is_committed(vrt)) {
        int vw = *(const int *)((const BYTE *)vrt + 0x7Cu);
        int vh = *(const int *)((const BYTE *)vrt + 0x80u);
        BYTE *bits = *(BYTE *const *)((const BYTE *)vrt + 0x4Cu);
        if (vw > 640 && vw <= WIDE_MAX_W && vh > 0 && vh <= COCKPIT_16X9_H && bits) {
            for (int y = 0; y < vh; ++y)
                memset(bits + (size_t)y * (size_t)vw + 640u, 0, (size_t)(vw - 640));
        }
    }
}

static int __cdecl hook_terminal_enter(void)
{
    g_in_terminal = TRUE;
    reset_terminal_caches();
    walk3d_hires_invalidate_frame();

    int target_w = walk3d_16x9_get_surface_w();
    int xoff = (target_w > 640) ? ((target_w - 640) / 2) : 0;
    if (g_wbase && xoff > 0) {
        if (is_wide_terminal_surface(target_w)) {
            int want_x1 = target_w - 40;
            if (*(const int *)(g_wbase + W3D_RVA_VP_X0) != 40 ||
                *(const int *)(g_wbase + W3D_RVA_VP_X1) != want_x1) {
                *(int *)(g_wbase + W3D_RVA_VP_X0) = 40;
                *(int *)(g_wbase + W3D_RVA_VP_X1) = want_x1;
                *(int *)(g_wbase + W3D_RVA_VP_Y0) = 76;
                *(int *)(g_wbase + W3D_RVA_VP_Y1) = 349;
                ((FnRebuildVp)(g_wbase + W3D_RVA_REBUILD_VP))();
            }
        } else {
            *(int *)(g_wbase + W3D_RVA_VP_X0) = 40;
            *(int *)(g_wbase + W3D_RVA_VP_X1) = 600;
            *(int *)(g_wbase + W3D_RVA_VP_Y0) = 76;
            *(int *)(g_wbase + W3D_RVA_VP_Y1) = 349;
            ((FnRebuildVp)(g_wbase + W3D_RVA_REBUILD_VP))();
            /* Затемняем поля визора слева и справа от центрированного окна 560x273 */
            ddraw_emu_clear_primary_rect(40,              76, xoff, 273);
            ddraw_emu_clear_primary_rect(40 + xoff + 560, 76, xoff, 273);
        }
    }
    return real_term_enter ? real_term_enter() : 0;
}

static int __cdecl hook_terminal_load(void)
{
    int ret = real_term_load ? real_term_load() : 0;
    snapshot_and_sync_terminal_layout(walk3d_16x9_get_surface_w());
    gameplay_fixes_sync_planet_terminal();
    return ret;
}

static int __cdecl hook_terminal_exit(void)
{
    int ret = real_term_exit ? real_term_exit() : 0;
    g_in_terminal = FALSE;
    reset_terminal_caches();
    int target_w = walk3d_16x9_get_surface_w();
    if (g_wbase && target_w > 640 &&
        *(const int *)(g_wbase + W3D_RVA_HELMET_MODE) == 1 &&
        *(const int *)(g_wbase + W3D_RVA_VP_X1) != target_w - 40) {
        ((FnRebuildVp)(g_wbase + W3D_RVA_REBUILD_VP))();
    }
    return ret;
}

static void rebind_helmet_hud_vrts(int target_w)
{
    if (!g_wbase || !real_vrtBind || !real_vrtUnbind)
        return;

    if (g_hud_vrts_w == target_w)
        return;

    HDC hdc = *(HDC *)(g_wbase + W3D_RVA_HDC);
    FnVrtSetTransparent set_transp = get_vrt_set_transparent();
    if (!hdc)
        return;

    int prev_xoff = (g_hud_vrts_w > 640) ? ((g_hud_vrts_w - 640) / 2) : 0;
    int new_xoff  = (target_w > 640)     ? ((target_w - 640) / 2)     : 0;

    void **pp_right  = (void **)(g_wbase + W3D_RVA_VRT_RIGHT);
    void **pp_status = (void **)(g_wbase + W3D_RVA_VRT_STATUS);

    if (is_committed(pp_right) && *pp_right) {
        real_vrtUnbind(*pp_right);
        void *nv = real_vrtBind(hdc, 600 + 2 * new_xoff, 111, 20, 181, 0);
        *pp_right = nv;
        if (nv && set_transp)
            set_transp(nv, 1);
    }
    if (is_committed(pp_status) && *pp_status) {
        real_vrtUnbind(*pp_status);
        void *nv = real_vrtBind(hdc, 176 + new_xoff, 349, 288, 14, 0);
        *pp_status = nv;
        if (nv && set_transp)
            set_transp(nv, 1);
    }

    int ox_delta = prev_xoff - new_xoff;
    const DWORD center_rvas[3] = {
        W3D_RVA_VRT_TOPMSG, W3D_RVA_VRT_ENERGY, W3D_RVA_VRT_WEAPON
    };
    for (int i = 0; i < 3; ++i) {
        void **pp = (void **)(g_wbase + center_rvas[i]);
        if (is_committed(pp) && *pp && is_committed(*pp))
            *(int *)((BYTE *)(*pp) + ngi_vrt_off_x()) += ox_delta;
    }

    g_hud_vrts_w = target_w;
}

void walk3d_16x9_rebind_if_needed(void)
{
    if (!g_active || !g_wbase)
        return;

    int target_w = walk3d_16x9_get_surface_w();
    rebind_helmet_hud_vrts(target_w);
    sync_helmet_sprites(target_w);
    walk3d_hires_sync_config();
    if (g_in_terminal)
        snapshot_and_sync_terminal_layout(target_w);
    if (is_committed((const void *)(g_wbase + W3D_RVA_VRT_3D)))
        ((FnRebuildVp)(g_wbase + W3D_RVA_REBUILD_VP))();
}

static BOOL patch_jmp_rel(BYTE *at, size_t total_len, const BYTE *expected, void *target)
{
    if (!is_committed(at) || memcmp(at, expected, total_len) != 0)
        return FALSE;

    DWORD old_prot = 0;
    if (!VirtualProtect(at, total_len, PAGE_EXECUTE_READWRITE, &old_prot))
        return FALSE;

    int32_t rel = (int32_t)((uintptr_t)target - ((uintptr_t)at + 5u));
    at[0] = 0xE9u;
    memcpy(at + 1, &rel, sizeof(rel));
    for (size_t i = 5; i < total_len; ++i)
        at[i] = 0x90u;

    VirtualProtect(at, total_len, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), at, total_len);
    return TRUE;
}

static BOOL patch_call_e8(uintptr_t wbase, DWORD call_rva, DWORD expected_target_rva,
                          void *hook_fn, void **orig_out)
{
    BYTE *site = (BYTE *)(wbase + call_rva);
    if (!is_committed(site) || site[0] != 0xE8u)
        return FALSE;

    uintptr_t target = (uintptr_t)site + 5u + (uintptr_t)*(const int32_t *)(site + 1);
    if (target != wbase + expected_target_rva)
        return FALSE;

    if (orig_out)
        *orig_out = (void *)target;

    DWORD old_prot = 0;
    if (!VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &old_prot))
        return FALSE;

    int32_t rel = (int32_t)((uintptr_t)hook_fn - ((uintptr_t)site + 5u));
    memcpy(site + 1, &rel, sizeof(rel));
    VirtualProtect(site, 5, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), site, 5);
    return TRUE;
}

static int compute_walk3d_ammo_bar_level(void)
{
    if (!g_wbase)
        return 15;
    const int *p_wep = (const int *)(g_wbase + W3D_RVA_CUR_WEAPON);
    if (!is_committed(p_wep))
        return 15;
    int cur_wep = *p_wep;
    if (cur_wep < 1 || cur_wep > 3)
        return 15;
    const int *p_ammo = (const int *)(g_wbase + W3D_RVA_AMMO_ARRAY + (size_t)cur_wep * 4u);
    const int *p_max  = (const int *)(g_wbase + W3D_RVA_WEP_MAX_AMMO + (size_t)cur_wep * 0x24u);
    if (!is_committed(p_ammo) || !is_committed(p_max))
        return 15;
    int ammo = *p_ammo;
    int max_ammo = *p_max;
    if (max_ammo <= 0 || ammo <= 0)
        return 0;
    int lvl = (int)(0.5f + 15.0f * (float)ammo / (float)max_ammo);
    if (lvl < 0) lvl = 0;
    if (lvl > 15) lvl = 15;
    return lvl;
}

static BOOL walk3d_is_sound_obj_playing(const void *snd_obj)
{
    if (!snd_obj || !is_committed(snd_obj))
        return FALSE;
    int count = *(const int *)((const BYTE *)snd_obj + 0x08);
    if (count <= 0 || count > 32)
        return FALSE;
    const BYTE *base = (const BYTE *)snd_obj + 0x10;
    if (!is_committed(base))
        return FALSE;
    for (int i = 0; i < count; ++i) {
        IDirectSoundBuffer *dsb = ((IDirectSoundBuffer *const *)base)[i];
        if (!dsb || !is_committed(dsb) || !is_committed(dsb->lpVtbl))
            continue;
        DWORD status = 0;
        if (SUCCEEDED(dsb->lpVtbl->GetStatus(dsb, &status)) && (status & DSBSTATUS_PLAYING))
            return TRUE;
    }
    return FALSE;
}

static DWORD walk3d_get_sound_obj_duration_ms(const void *snd_obj)
{
    if (!snd_obj || !is_committed(snd_obj))
        return 3000u;
    int count = *(const int *)((const BYTE *)snd_obj + 0x08);
    if (count <= 0 || count > 32)
        return 3000u;
    const BYTE *base = (const BYTE *)snd_obj + 0x10;
    if (!is_committed(base))
        return 3000u;
    IDirectSoundBuffer *dsb = ((IDirectSoundBuffer *const *)base)[0];
    if (!dsb || !is_committed(dsb) || !is_committed(dsb->lpVtbl))
        return 3000u;

    DSBCAPS caps;
    ZeroMemory(&caps, sizeof(caps));
    caps.dwSize = sizeof(caps);
    WAVEFORMATEX wfx;
    ZeroMemory(&wfx, sizeof(wfx));
    if (SUCCEEDED(dsb->lpVtbl->GetCaps(dsb, &caps)) &&
        SUCCEEDED(dsb->lpVtbl->GetFormat(dsb, &wfx, sizeof(wfx), NULL)) &&
        caps.dwBufferBytes > 0 && wfx.nAvgBytesPerSec > 0) {
        DWORD ms = (DWORD)(((uint64_t)caps.dwBufferBytes * 1000ull) / (uint64_t)wfx.nAvgBytesPerSec);
        if (ms < 1200u) ms = 1200u;
        if (ms > 5000u) ms = 5000u;
        return ms;
    }
    return 3000u;
}

/* Опрос сообщений пропуска (ESC / Пробел / клик ЛКМ — аналогично PARKAN.EXE 0x0041EC40) */
static BOOL walk3d_gate0_poll_skip(void)
{
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0x0100u, 0x0108u, PM_REMOVE)) {
        if ((msg.wParam == VK_ESCAPE || msg.wParam == VK_SPACE) &&
            ((msg.lParam & 0x80000000L) != 0 || msg.message == WM_KEYUP)) {
            return TRUE;
        }
    }
    while (PeekMessageA(&msg, NULL, 0x0200u, 0x0209u, PM_REMOVE)) {
        if (msg.message == WM_LBUTTONUP)
            return TRUE;
    }
    while (PeekMessageA(&msg, NULL, 0, 0x00FFu, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            PostQuitMessage((int)msg.wParam);
            return TRUE;
        }
        if (msg.message == WM_PAINT) {
            ValidateRect(msg.hwnd, NULL);
            ddraw_emu_refresh_present();
        } else {
            DispatchMessageA(&msg);
        }
    }
    return FALSE;
}

static void (__cdecl *real_walk3d_draw_hud)(void) = NULL;

static void __cdecl hook_walk3d_boot_draw_hud(void)
{
    /*
     * 15-шаговая анимация заполнения левого/правого баров и проявления HUD шлема (1002AD00)
     * в оригинале шла синхронно с фразой GATE0.WAV / GATE0E.WAV ("Производится монтаж
     * боевого костюма"). Равномерно распределяем 15 шагов на длительность фразы с пропуском.
     */
    if (g_gate0_active && !g_gate0_skipped) {
        g_gate0_anim_ran = TRUE;
        int step = g_gate0_step++;
        if (step >= 1 && step < 15 && g_gate0_snd_obj) {
            DWORD target_ms = g_gate0_start_ms +
                (DWORD)(((uint64_t)step * (uint64_t)g_gate0_total_ms) / 15ull);
            while ((LONG)(GetTickCount() - target_ms) < 0) {
                if (!walk3d_is_sound_obj_playing(g_gate0_snd_obj))
                    break;
                if (walk3d_gate0_poll_skip()) {
                    g_gate0_skipped = TRUE;
                    break;
                }
                Sleep(10);
            }
        }
    }

    if (g_wbase) {
        int *p_bar = (int *)(g_wbase + W3D_RVA_AMMO_BAR_LEVEL);
        if (is_committed(p_bar)) {
            int max_lvl = compute_walk3d_ammo_bar_level();
            if (*p_bar > max_lvl)
                *p_bar = max_lvl;
        }
    }
    if (real_walk3d_draw_hud)
        real_walk3d_draw_hud();
}

static void __cdecl hook_walk3d_fast_ammo_init(void)
{
    if (g_wbase) {
        int *p_bar = (int *)(g_wbase + W3D_RVA_AMMO_BAR_LEVEL);
        if (is_committed(p_bar))
            *p_bar = compute_walk3d_ammo_bar_level();
    }
}

static void __cdecl hook_walk3d_level_init(void)
{
    if (real_level_init)
        real_level_init();

    difficulty_walk3d_on_level_init();

    g_gate0_active   = FALSE;
    g_gate0_skipped  = FALSE;
    g_gate0_anim_ran = FALSE;
    g_gate0_step     = 0;
    g_gate0_start_ms = 0;
    g_gate0_total_ms = 0;
    g_gate0_snd_obj  = NULL;

    if (!g_wbase)
        return;

    const DWORD *p_first = (const DWORD *)(g_wbase + W3D_RVA_FIRST_FRAME);
    const DWORD *p_zone  = (const DWORD *)(g_wbase + W3D_RVA_CUR_ZONE);
    void *const *p_snd   = (void *const *)(g_wbase + W3D_RVA_GATE0_SND);
    const DWORD *p_abort = (const DWORD *)PV(0x004AA464u);

    if (!is_committed(p_first) || !is_committed(p_zone) || !is_committed(p_snd))
        return;
    if (*p_first == 0 || *p_zone != 0)
        return;
    if (is_committed(p_abort) && *p_abort != 0)
        return;

    void *snd_obj = *p_snd;
    if (!snd_obj || !walk3d_is_sound_obj_playing(snd_obj))
        return;

    g_gate0_active   = TRUE;
    g_gate0_snd_obj  = snd_obj;
    g_gate0_start_ms = GetTickCount();
    g_gate0_total_ms = walk3d_get_sound_obj_duration_ms(snd_obj);
}

static void __cdecl hook_walk3d_gate0_stop(void *snd_obj)
{
    if (g_gate0_active && !g_gate0_skipped && snd_obj && walk3d_is_sound_obj_playing(snd_obj)) {
        /* В режиме без шлема анимация 1002AD00 не запускалась — держим экран 640x480 */
        if (!g_gate0_anim_ran)
            g_in_gate0_wait = TRUE;

        while (walk3d_is_sound_obj_playing(snd_obj)) {
            if (GetTickCount() - g_gate0_start_ms >= 5500u)
                break;
            if (walk3d_gate0_poll_skip()) {
                g_gate0_skipped = TRUE;
                break;
            }
            Sleep(10);
        }

        g_in_gate0_wait = FALSE;
    }

    g_gate0_active  = FALSE;
    g_gate0_snd_obj = NULL;

    if (real_gate0_stop)
        real_gate0_stop(snd_obj);
}

static void install_hooks_once(uintptr_t wbase)
{
    if (g_hooks_installed || !wbase)
        return;

    g_wbase = wbase;
    g_vp_x0_addr  = wbase + W3D_RVA_VP_X0;
    g_vp_x1_addr  = wbase + W3D_RVA_VP_X1;
    g_vp_y0_addr  = wbase + W3D_RVA_VP_Y0;
    g_vp_y1_addr  = wbase + W3D_RVA_VP_Y1;
    g_vrt_3d_addr = wbase + W3D_RVA_VRT_3D;
    g_init_vp_cont_addr = wbase + W3D_RVA_INIT_VP_CONT;
    g_rebuild_cont_addr = wbase + W3D_RVA_REBUILD_VP_CONT;

    /* 1. Подмена слотов IAT NGI32 в WALK3D.DLL */
    struct {
        DWORD  rva;
        void **orig_out;
        void  *hook_fn;
    } iat_hooks[] = {
        { W3D_RVA_IAT_VRTBIND,      (void **)&real_vrtBind,      (void *)hook_walk3d_vrtBind      },
        { W3D_RVA_IAT_VRTUNBIND,    (void **)&real_vrtUnbind,    (void *)hook_walk3d_vrtUnbind    },
        { W3D_RVA_IAT_VRTFLUSH,     (void **)&real_vrtFlush,     (void *)hook_walk3d_vrtFlush     },
        { W3D_RVA_IAT_VRTPUTNGB,    (void **)&real_vrtPutNgb,    (void *)hook_walk3d_vrtPutNgb    },
        { W3D_RVA_IAT_VRTRECTANGLE, (void **)&real_vrtRectangle, (void *)hook_walk3d_vrtRectangle },
        { W3D_RVA_IAT_VRTTEXTOUT,   (void **)&real_vrtTextOut,   (void *)hook_walk3d_vrtTextOut   },
        { W3D_RVA_IAT_VRTPUTDIB,    (void **)&real_vrtPutDib,    (void *)hook_walk3d_vrtPutDib    }
    };
    for (int i = 0; i < (int)(sizeof(iat_hooks) / sizeof(iat_hooks[0])); ++i) {
        void **slot = (void **)(wbase + iat_hooks[i].rva);
        if (!is_committed(slot) || !*slot || *slot == iat_hooks[i].hook_fn)
            continue;
        *iat_hooks[i].orig_out = *slot;
        DWORD old_prot = 0;
        if (VirtualProtect(slot, sizeof(void *), PAGE_READWRITE, &old_prot)) {
            *slot = iat_hooks[i].hook_fn;
            VirtualProtect(slot, sizeof(void *), old_prot, &old_prot);
        }
    }

    /* 2. Детур 0x1D3EE (инициализация viewport в начале кадра/уровня) */
    static const BYTE exp_init[6] = { 0x2B, 0xF9, 0x2B, 0xD6, 0x8B, 0xC7 };
    patch_jmp_rel((BYTE *)(wbase + W3D_RVA_INIT_VP_DETOUR), 6, exp_init, (void *)bridge_init_vp);

    /* 3. Детур 0x29A60 (пересборка 3D-буфера и камеры): 83 EC 40/60 8B 0D <wbase+0x11F85C> */
    BYTE *p_reb = (BYTE *)(wbase + W3D_RVA_REBUILD_VP);
    DWORD exp_vrt3d_va = (DWORD)(wbase + W3D_RVA_VRT_3D);
    BYTE exp_sub = game_is_walk3d_jul97() ? 0x60u : 0x40u;
    if (is_committed(p_reb) &&
        p_reb[0] == 0x83u && p_reb[1] == 0xECu && p_reb[2] == exp_sub &&
        p_reb[3] == 0x8Bu && p_reb[4] == 0x0Du &&
        *(const DWORD *)(p_reb + 5) == exp_vrt3d_va) {
        BYTE exp_reb[9];
        memcpy(exp_reb, p_reb, sizeof(exp_reb));
        patch_jmp_rel(p_reb, 9, exp_reb,
                      game_is_walk3d_jul97() ? (void *)bridge_vp_rebuild_jul97 : (void *)bridge_vp_rebuild);
    }

    /* 4. Перехват вызовов входа, загрузки COMP.LIB/хитбоксов и выхода терминала */
    patch_call_e8(wbase, W3D_RVA_TERM_CALL_ENTER, W3D_RVA_TERM_ENTER_FN,
                  (void *)hook_terminal_enter, (void **)&real_term_enter);
    patch_call_e8(wbase, W3D_RVA_TERM_CALL_LOAD, W3D_RVA_TERM_LOAD_FN,
                  (void *)hook_terminal_load, (void **)&real_term_load);
    patch_call_e8(wbase, W3D_RVA_TERM_CALL_EXIT, W3D_RVA_TERM_EXIT_FN,
                  (void *)hook_terminal_exit, (void **)&real_term_exit);

    /* 4b. Доигрывание GATE0.WAV / GATE0E.WAV ("Производится монтаж боевого костюма") с пропуском */
    patch_call_e8(wbase, W3D_RVA_CALL_LEVEL_INIT, W3D_RVA_FN_LEVEL_INIT,
                  (void *)hook_walk3d_level_init, (void **)&real_level_init);
    patch_call_e8(wbase, W3D_RVA_CALL_GATE0_STOP, W3D_RVA_FN_SND_STOP,
                  (void *)hook_walk3d_gate0_stop, (void **)&real_gate0_stop);

    /* 5. Коррекция начальной шкалы боеприпасов при посадке (быстрый путь и анимация визора) */
    patch_call_e8(wbase, W3D_RVA_BOOT_HUD_CALL, W3D_RVA_DRAW_HUD_FN,
                  (void *)hook_walk3d_boot_draw_hud, (void **)&real_walk3d_draw_hud);
    if (!game_is_walk3d_jul97()) {
        BYTE *p_fast = (BYTE *)(wbase + W3D_RVA_FAST_AMMO_MOV);
        uint32_t expected_va = (uint32_t)(wbase + W3D_RVA_AMMO_BAR_LEVEL);
        uint32_t actual_va = 0;
        if (is_committed(p_fast) && p_fast[0] == 0xA3u) {
            memcpy(&actual_va, p_fast + 1, sizeof(actual_va));
            if (actual_va == expected_va) {
                DWORD old_prot = 0;
                if (VirtualProtect(p_fast, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
                    int32_t rel = (int32_t)((uintptr_t)hook_walk3d_fast_ammo_init - ((uintptr_t)p_fast + 5u));
                    p_fast[0] = 0xE8u;
                    memcpy(p_fast + 1, &rel, sizeof(rel));
                    VirtualProtect(p_fast, 5, old_prot, &old_prot);
                    FlushInstructionCache(GetCurrentProcess(), p_fast, 5);
                }
            }
        }
    }

    g_hooks_installed = TRUE;
}

void walk3d_16x9_on_enter(void)
{
    uintptr_t wbase = (uintptr_t)GetModuleHandleA("walk3d.dll");
    reset_session_caches();
    g_active = TRUE;
    if (wbase) {
        install_hooks_once(wbase);
        apply_code_patches(walk3d_16x9_get_surface_w());
        walk3d_hires_on_enter(wbase);
    }
}

void walk3d_16x9_on_exit(void)
{
    g_active = FALSE;
    walk3d_hires_on_exit();
    reset_session_caches();
}
