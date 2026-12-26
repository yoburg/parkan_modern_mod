/*
 * Нативный широкоформатный рендеринг 16:9 (856x480) для космического режима «Паркан».
 *
 * Расширяет 3D-буфер G_VRT_3D (0x004AA494) до 856x480 (кратно 4 для NGI32!vrtBind),
 * сдвигает вывод 2D-панелей кабины и меню паузы на +108 px вправо через vrt+0x124,
 * честно переносит координаты отрисовки стрелок, текста скорости/даты/звезды,
 * кнопок и подсказок в нативной системе 856x480, скрывает внутренние стойки
 * (Элемент 1) и накладывает боковые крылья варианта 3C.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <stdint.h>
#include <string.h>
#include "cockpit_16x9.h"
#include "gameplay_fixes.h"
#include "cockpit_16x9_art.h"
#include "cockpit_21x9_art.h"
#include "video_config.h"
#include "space_hires.h"
#include "energy_wheel.h"
#include "game_ver.h"

extern BOOL settings_menu_is_active(void);
extern void ddraw_emu_set_defer_present(BOOL defer);
extern BOOL ddraw_emu_get_defer_present(void);
extern void ddraw_emu_clear_primary_wings(void);
extern void ddraw_emu_clear_primary_rect(int x, int y, int w, int h);

/* Глобальные переменные PARKAN.EXE */
#define PARKAN_IAT_VRTBIND        PV(0x004451E4u)
#define PARKAN_IAT_VRTTEXTOUT     PV(0x004451F0u)
#define PARKAN_IAT_VRTFLUSH       PV(0x004451F4u)
#define PARKAN_IAT_VRTREDRAWRECT  PV(0x004451F8u)
#define PARKAN_ADDR_TOGGLE_HUD    PV(0x00434BB0u)
#define PARKAN_ADDR_TOOLTIP_CALC  PV(0x004084F0u)
#define PARKAN_ADDR_TOOLTIP_CONT  PV(0x004084F6u)
#define PARKAN_ADDR_RADAR_CX      PV(0x0040FF49u)
#define PARKAN_ADDR_RADAR_CONT    PV(0x0040FF53u)
#define PARKAN_ADDR_STARMAP_FN    PV(0x0040ECA0u)
#define PARKAN_ADDR_PLANETMAP_FN  PV(0x0040F640u)
#define PARKAN_ADDR_RADAR_FN      PV(0x0040FF40u)

#define G_GAME_MODE     (*(const volatile DWORD *)PV(0x0044A7E8u))
#define G_DEAD_FLAG     (*(const volatile BYTE  *)PV(0x004A6A90u))
#define G_DIALOG_FLAG   (*(const volatile DWORD *)PV(0x00498238u))
#define G_FULLSCREEN_3D (*(volatile DWORD       *)PV(0x004AA484u))
#define G_RETICLE_VIS   (*(const volatile float *)PV(0x004AA470u))
#define G_CLICK_X       (*(volatile int         *)PV(0x004A7948u))
#define G_MOUSE_X       (*(volatile int         *)PV(0x0049E028u))

#define G_VRT_3D        (*(void *const volatile *)PV(0x004AA494u))
#define G_MAX_X         (*(volatile int         *)PV(0x0044A814u))
#define G_RAD_PER_PX    (*(volatile double      *)PV(0x00469BB0u))
#define G_CENTER_X      (*(volatile int         *)PV(0x0049E5C8u))
#define G_3D_X0         (*(volatile int         *)PV(0x0049DBB8u))
#define G_3D_X1         (*(volatile int         *)PV(0x0049DBBCu))
#define G_3D_Y0         (*(volatile int         *)PV(0x0049DBC4u))
#define G_3D_Y1         (*(volatile int         *)PV(0x0049DBC8u))
#define G_3D_WIDTH      (*(volatile int         *)PV(0x00469BC0u))
#define G_3D_HEIGHT     (*(volatile int         *)PV(0x00469BC4u))

#define G_TOP_ICONS     ((void **                )PV(0x004A5B70u))
#define G_BTN_INACTIVE  ((void **                )PV(0x004A5D20u))
#define G_OVERLAY_NGBS  ((void **                )PV(0x0049E118u))
#define G_RETICLE_NGBS  ((void **                )PV(0x004A6560u))
#define G_COCKPIT_RECTS ((RECT *                 )PV(0x00447030u))

#pragma pack(push, 1)
typedef struct {
    int ngb_idx;
    int x;
    int y;
    int w;
    int h;
    int state;
} ParkanHudButton;
#pragma pack(pop)

#define G_HUD_BUTTONS   ((ParkanHudButton *      )PV(0x004A5BB8u))

typedef struct {
    DWORD addr;
    BYTE  off;
    BYTE  size;
    DWORD val_4x3;
    DWORD val_16x9;
    DWORD val_21x9;
} CodePatchImm;

static const CodePatchImm k_code_patches[] = {
    /* 4 записи G_3D_X1 = 640 -> 856 (16:9) / 1120 (21:9) */
    { 0x00425020u, 6, 4, 0x280u, 0x358u, 0x460u },
    { 0x0042504Au, 6, 4, 0x280u, 0x358u, 0x460u },
    { 0x00434BD5u, 6, 4, 0x280u, 0x358u, 0x460u },
    { 0x00434F05u, 6, 4, 0x280u, 0x358u, 0x460u },

    /* Скорость X: 19 -> 27 (+8) / 159 (+140) */
    { 0x00427AC8u, 3, 4, 19u,    27u,    159u   },
    { 0x004152C6u, 3, 4, 19u,    27u,    159u   },

    /* Зелёная шкала скорости X: 23 -> 31 (+8) / 163 (+140) */
    { 0x00431A39u, 3, 4, 23u,    31u,    163u   },

    /* Синие стрелки (горизонтальные +208/+340, вертикальные +208/+340) */
    { 0x00427C27u, 1, 4, 417u,   625u,   757u   },
    { 0x004153E9u, 1, 4, 417u,   625u,   757u   },
    { 0x00427C31u, 1, 4, 594u,   802u,   934u   },
    { 0x004153F3u, 1, 4, 594u,   802u,   934u   },

    /* Серые стрелки (горизонтальные +108/+240, вертикальная шкала +208/+340) */
    { 0x00427C71u, 1, 4, 244u,   352u,   484u   },
    { 0x00415433u, 1, 4, 244u,   352u,   484u   },
    { 0x00427C7Bu, 1, 4, 614u,   822u,   954u   },
    { 0x0041543Du, 1, 4, 614u,   822u,   954u   },

    /* Надписи "Дата/Время" (+208/+340) и "Звезда" (+108/+240) */
    { 0x00427FC4u, 1, 4, 435u,   643u,   775u   },
    { 0x00427FF5u, 1, 4, 265u,   373u,   505u   },

    /* Отсечение правой границы 3D-подписей и лучшей дистанции автоприцеливания */
    { 0x00426C2Du, 6, 4, 0x245u, 0x31Du, 0x425u },
    { 0x00403F5Fu, 3, 4, 0x280u, 0x358u, 0x460u },

    /* Правая граница clip для всплывающих подсказок на G_VRT_3D (7 мест) */
    { 0x00407CEBu, 1, 4, 0x27Fu, 0x357u, 0x45Fu },
    { 0x00407D1Eu, 1, 4, 0x27Fu, 0x357u, 0x45Fu },
    { 0x00407D52u, 1, 4, 0x27Fu, 0x357u, 0x45Fu },
    { 0x00407D84u, 1, 4, 0x27Fu, 0x357u, 0x45Fu },
    { 0x00407DB7u, 1, 4, 0x27Fu, 0x357u, 0x45Fu },
    { 0x00407DEBu, 1, 4, 0x27Fu, 0x357u, 0x45Fu },
    { 0x00407E1Du, 1, 4, 0x27Fu, 0x357u, 0x45Fu },

    /* Вертикальный диапазон 3D в режиме с кокпитом (62..310 -> 0..480) */
    { 0x00425054u, 6, 4, 0x3Eu,  0u,     0u     },
    { 0x0042505Eu, 6, 4, 0x136u, 0x1E0u, 0x1E0u },
    { 0x00434BDFu, 6, 4, 0x3Eu,  0u,     0u     },
    { 0x00434BE9u, 6, 4, 0x136u, 0x1E0u, 0x1E0u },

    /* Надпись "Мишень" и сфера щитов мишени в режиме без интерфейса (+216/+480) */
    { 0x00414688u, 1, 4, 0x230u, 0x308u, 0x410u },
    { 0x004146F0u, 1, 4, 0x221u, 0x2F9u, 0x401u },

    /* Циклы отрисовки G_OVERLAY_NGBS на G_VRT_3D: ограничиваем 3 спрайтами (y<=310),
     * чтобы элементы 3..12 (y>=329, 2D-VRT кабины) не проступали на крыльях 21:9 */
    { 0x004153B3u, 3, 1, 0x0Du,  0x03u,  0x03u  },
    { 0x00427BEBu, 6, 1, 0x0Du,  0x03u,  0x03u  }
};

/* Проверенные адреса и смещения непосредственных операндов для First Edition (July 1997, /O2) */
static const CodePatchImm k_code_patches_fe[] = {
    /* Записи G_3D_X1 = 640 -> 856 / 1120 в CockpitDraw (0x00404AE0) */
    { 0x00404B6Bu, 1, 4, 0x280u, 0x358u, 0x460u },
    { 0x00404B7Bu, 1, 4, 0x280u, 0x358u, 0x460u },

    /* Вертикальный диапазон 3D в режиме с кокпитом (62..310 -> 0..480) */
    { 0x00404B80u, 1, 4, 0x3Eu,  0u,     0u     },
    { 0x00404B85u, 1, 4, 0x136u, 0x1E0u, 0x1E0u },

    /* Синие стрелки (горизонтальные +208/+340, вертикальные +208/+340) */
    { 0x00406734u, 1, 4, 417u,   625u,   757u   },
    { 0x004160D0u, 1, 4, 417u,   625u,   757u   },
    { 0x0040673Eu, 1, 4, 594u,   802u,   934u   },
    { 0x004160DAu, 1, 4, 594u,   802u,   934u   },

    /* Серые стрелки (горизонтальные +108/+240, вертикальная шкала +208/+340) */
    { 0x0040677Au, 1, 4, 244u,   352u,   484u   },
    { 0x00416116u, 1, 4, 244u,   352u,   484u   },
    { 0x00406784u, 1, 4, 614u,   822u,   954u   },
    { 0x00416120u, 1, 4, 614u,   822u,   954u   },

    /* Надписи "Дата/Время" (+208/+340) и "Звезда" (+108/+240) */
    { 0x0040696Du, 1, 4, 435u,   643u,   775u   },
    { 0x0040699Bu, 1, 4, 265u,   373u,   505u   },

    /* Отсечение правой границы 3D-подписей и лучшей дистанции автоприцеливания */
    { 0x00405E8Au, 4, 4, 0x245u, 0x31Du, 0x425u },
    { 0x00411709u, 4, 4, 0x280u, 0x358u, 0x460u },

    /* Правая граница clip для всплывающих подсказок на G_VRT_3D (7 мест) */
    { 0x004147EEu, 1, 4, 0x27Fu, 0x357u, 0x45Fu },
    { 0x00414825u, 1, 4, 0x27Fu, 0x357u, 0x45Fu },
    { 0x0041485Cu, 1, 4, 0x27Fu, 0x357u, 0x45Fu },
    { 0x00414893u, 1, 4, 0x27Fu, 0x357u, 0x45Fu },
    { 0x004148CAu, 1, 4, 0x27Fu, 0x357u, 0x45Fu },
    { 0x00414901u, 1, 4, 0x27Fu, 0x357u, 0x45Fu },
    { 0x00414938u, 1, 4, 0x27Fu, 0x357u, 0x45Fu },

    /* Циклы отрисовки G_OVERLAY_NGBS (0x00476360): cmp esi, 0x476394 (13) -> 0x47636C (3) */
    { 0x00406709u, 2, 4, 0x00476394u, 0x0047636Cu, 0x0047636Cu },
    { 0x004160ACu, 2, 4, 0x00476394u, 0x0047636Cu, 0x0047636Cu }
};

static const DWORD k_mfd_subrect_tables[6] = {
    0x004471D0u,
    0x00447250u,
    0x004472D0u,
    0x00447350u,
    0x004473D0u,
    0x00447410u
};

typedef void *(__stdcall *FnVrtBind)(HDC hdc, int x, int y, int w, int h, int flags);
typedef void  (__stdcall *FnVrtTextOut)(void *vrt, void *font, const char *text, int len, int x, int y);
typedef void  (__stdcall *FnVrtFlush)(void *vrt);
typedef void  (__stdcall *FnVrtRedrawRect)(void *vrt, int x0, int y0, int x1, int y1);
typedef void  (__stdcall *FnNgiSetNgbOrigin)(void *ngb, int x, int y);
typedef void  (__cdecl   *FnToggleHud)(void);
typedef void  (__cdecl   *FnDrawArrows)(void *vrt, int obj_id, int color_id,
                                        int x_vert, int y_vert, int x_horiz, int y_horiz);
typedef void  (__cdecl   *FnDrawMfdMap)(int mfd_idx, int cx, int cy, int arg3);
typedef void  (__cdecl   *FnDrawRadarSphere)(void *vrt);

static FnVrtBind         real_vrtBind         = NULL;
static FnVrtTextOut      real_vrtTextOut      = NULL;
static FnVrtFlush        real_vrtFlush        = NULL;
static FnVrtRedrawRect   real_vrtRedrawRect   = NULL;
static FnNgiSetNgbOrigin fn_ngiSetNgbOrigin   = NULL;
static BOOL              g_init_done          = FALSE;
static int               g_applied_width      = 640;
static int               g_applied_ngb_width  = -1;
static BOOL              g_reentry_toggle     = FALSE;
static BOOL              g_in_non_cockpit     = FALSE;
static BOOL              g_in_walk3d          = FALSE;

static BOOL              g_orig_rects_saved   = FALSE;
static RECT              g_orig_cockpit_rects[25];
static RECT              g_orig_subrects[6][12];
static int               g_orig_subrect_counts[6];

static void             *g_orig_overlay_ptr[13];
static int               g_orig_overlay_x[13];
static int               g_orig_overlay_y[13];
static void             *g_orig_reticle_ptr[36];
static int               g_orig_reticle_x[36];
static int               g_orig_reticle_y[36];

static DWORD             g_tooltip_cont_addr  = 0;
static DWORD             g_radar_cont_addr    = 0;
static DWORD             g_vrt3d_va           = 0;
static DWORD             g_fs3d_va            = 0;
static void             *g_toggle_hud_tramp   = NULL;

static BOOL is_committed(const void *ptr)
{
    MEMORY_BASIC_INFORMATION mbi;
    return VirtualQuery(ptr, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT;
}

static FnNgiSetNgbOrigin get_ngi_set_origin(void)
{
    if (!fn_ngiSetNgbOrigin) {
        HMODULE ngi = GetModuleHandleA("ngi32.dll");
        if (ngi)
            fn_ngiSetNgbOrigin = (FnNgiSetNgbOrigin)GetProcAddress(ngi, "ngiSetNgbOrigin");
    }
    return fn_ngiSetNgbOrigin;
}

int cockpit_16x9_get_surface_w(void)
{
    VideoConfig cfg;
    video_config_get(&cfg);
    if (cfg.aspect == VIDEO_ASPECT_21_9)
        return COCKPIT_21X9_W;
    if (cfg.aspect == VIDEO_ASPECT_16_9)
        return COCKPIT_16X9_W;
    return 640;
}

int cockpit_16x9_get_xoff(void)
{
    int w = cockpit_16x9_get_surface_w();
    if (w == COCKPIT_21X9_W)
        return COCKPIT_21X9_XOFF;
    if (w == COCKPIT_16X9_W)
        return COCKPIT_16X9_XOFF;
    return 0;
}

int cockpit_16x9_get_lshift(void)
{
    int w = cockpit_16x9_get_surface_w();
    if (w == COCKPIT_21X9_W)
        return COCKPIT_21X9_LSHIFT;
    if (w == COCKPIT_16X9_W)
        return COCKPIT_16X9_LSHIFT;
    return 0;
}

int cockpit_16x9_get_rshift(void)
{
    int w = cockpit_16x9_get_surface_w();
    if (w == COCKPIT_21X9_W)
        return COCKPIT_21X9_RSHIFT;
    if (w == COCKPIT_16X9_W)
        return COCKPIT_16X9_RSHIFT;
    return 0;
}

static __declspec(naked) void hook_tooltip_calc(void)
{
    __asm {
        pushfd
        call cockpit_16x9_is_wide_surface
        test eax, eax
        jz   short tt_orig
        mov  eax, dword ptr [esp+8]      /* vrt (ret + eflags -> +8) */
        mov  ecx, dword ptr [g_vrt3d_va]
        cmp  eax, dword ptr [ecx]
        je   short tt_orig
        call cockpit_16x9_get_xoff
        sub  dword ptr [esp+1Ch], eax    /* mouse_x ([esp+18h] без pushfd) */
    tt_orig:
        popfd
        push ebp
        mov  ebp, esp
        sub  esp, 14h
        jmp  dword ptr [g_tooltip_cont_addr]
    }
}

static __declspec(naked) void hook_tooltip_calc_fe(void)
{
    __asm {
        pushfd
        call cockpit_16x9_is_wide_surface
        test eax, eax
        jz   short tt_fe_orig
        mov  eax, dword ptr [esp+8]      /* vrt (ret + eflags -> +8) */
        mov  ecx, dword ptr [g_vrt3d_va]
        cmp  eax, dword ptr [ecx]
        je   short tt_fe_orig
        call cockpit_16x9_get_xoff
        sub  dword ptr [esp+1Ch], eax    /* mouse_x ([esp+18h] без pushfd) */
    tt_fe_orig:
        popfd
        push ebx
        mov  ecx, 0FFFFFFFFh
        jmp  dword ptr [g_tooltip_cont_addr]
    }
}

static void install_tooltip_hook(void)
{
    g_tooltip_cont_addr = (DWORD)PARKAN_ADDR_TOOLTIP_CONT;
    g_vrt3d_va          = (DWORD)PV(0x004AA494u);

    BYTE *p = (BYTE *)PARKAN_ADDR_TOOLTIP_CALC;
    static const BYTE expected_std[6] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x14 };
    static const BYTE expected_fe[6]  = { 0x53, 0xB9, 0xFF, 0xFF, 0xFF, 0xFF };
    BOOL is_fe = game_is_first_edition();
    if (!is_committed(p) || memcmp(p, is_fe ? expected_fe : expected_std, 6) != 0)
        return;

    DWORD old_prot = 0;
    if (VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &old_prot)) {
        uintptr_t dst = is_fe ? (uintptr_t)hook_tooltip_calc_fe : (uintptr_t)hook_tooltip_calc;
        int32_t rel = (int32_t)(dst - ((uintptr_t)p + 5u));
        p[0] = 0xE9;
        memcpy(p + 1, &rel, sizeof(rel));
        p[5] = 0x90;
        VirtualProtect(p, 6, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p, 6);
    }
}

static __declspec(naked) void hook_radar_sphere_cx(void)
{
    __asm {
        mov  eax, 140h
        mov  ecx, dword ptr [g_fs3d_va]
        cmp  dword ptr [ecx], 0
        je   short rsc_done
        call cockpit_16x9_is_wide_surface
        test eax, eax
        mov  eax, 140h
        jz   short rsc_done
        call cockpit_16x9_get_xoff
        add  eax, 140h
    rsc_done:
        mov  dword ptr [ebp-0B90h], eax
        jmp  dword ptr [g_radar_cont_addr]
    }
}

static void install_radar_sphere_hook(void)
{
    if (game_is_first_edition())
        return;
    g_radar_cont_addr = (DWORD)PARKAN_ADDR_RADAR_CONT;
    g_fs3d_va         = (DWORD)PV(0x004AA484u);

    BYTE *p = (BYTE *)PARKAN_ADDR_RADAR_CX;
    static const BYTE expected[10] = {
        0xC7, 0x85, 0x70, 0xF4, 0xFF, 0xFF, 0x40, 0x01, 0x00, 0x00
    };
    if (!is_committed(p) || memcmp(p, expected, sizeof(expected)) != 0)
        return;

    DWORD old_prot = 0;
    if (VirtualProtect(p, 10, PAGE_EXECUTE_READWRITE, &old_prot)) {
        int32_t rel = (int32_t)((uintptr_t)hook_radar_sphere_cx - ((uintptr_t)p + 5u));
        p[0] = 0xE9;
        memcpy(p + 1, &rel, sizeof(rel));
        memset(p + 5, 0x90, 5);
        VirtualProtect(p, 10, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p, 10);
    }
}

static void __cdecl hook_draw_red_arrows(void *vrt, int obj_id, int color_id,
                                         int x_vert, int y_vert, int x_horiz, int y_horiz)
{
    int lshift = cockpit_16x9_is_wide_surface() ? cockpit_16x9_get_lshift() : 0;
    ((FnDrawArrows)PV(0x00431B90u))(vrt, obj_id, color_id,
                                    x_vert + lshift, y_vert,
                                    x_horiz + lshift, y_horiz);
}

static void patch_call_rel32(uintptr_t call_addr, uintptr_t expected_target, void *hook_fn)
{
    BYTE *p = (BYTE *)call_addr;
    if (!is_committed(p) || p[0] != 0xE8u)
        return;
    int32_t cur_rel = 0;
    memcpy(&cur_rel, p + 1, sizeof(cur_rel));
    uintptr_t target = (uintptr_t)p + 5u + (uintptr_t)(intptr_t)cur_rel;
    if (target != expected_target)
        return;

    DWORD old_prot = 0;
    if (VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
        int32_t new_rel = (int32_t)((uintptr_t)hook_fn - ((uintptr_t)p + 5u));
        memcpy(p + 1, &new_rel, sizeof(new_rel));
        VirtualProtect(p, 5, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p, 5);
    }
}

static void __cdecl hook_toggle_hud(void)
{
    if (!g_toggle_hud_tramp)
        return;
    BOOL prev_defer = ddraw_emu_get_defer_present();
    ddraw_emu_set_defer_present(TRUE);
    ((FnToggleHud)g_toggle_hud_tramp)();
    ddraw_emu_set_defer_present(prev_defer);
}

static void __cdecl hook_fe_pause_menu(void)
{
    if (is_committed((const void *)PV(0x004AA484u)) && G_FULLSCREEN_3D != 0u)
        cockpit_16x9_fe_toggle_hud();
    ((void (__cdecl *)(void))0x00412AC0u)();
}

static void install_toggle_hud_hook(void)
{
    if (game_is_first_edition()) {
        patch_call_rel32(0x00410160u, 0x00412AC0u, (void *)hook_fe_pause_menu);
        return;
    }
    BYTE *p = (BYTE *)PARKAN_ADDR_TOGGLE_HUD;
    if (!is_committed(p))
        return;
    if (p[0] != 0x55u || p[1] != 0x8Bu || p[2] != 0xECu ||
        p[3] != 0xA1u || *(const DWORD *)(p + 4) != (DWORD)PV(0x004AA494u))
        return;

    BYTE *tramp = (BYTE *)VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp)
        return;
    memcpy(tramp, p, 8);
    int32_t back_rel = (int32_t)(((uintptr_t)p + 8u) - ((uintptr_t)tramp + 8u + 5u));
    tramp[8] = 0xE9u;
    memcpy(tramp + 9, &back_rel, sizeof(back_rel));
    FlushInstructionCache(GetCurrentProcess(), tramp, 16);
    g_toggle_hud_tramp = tramp;

    DWORD old_prot = 0;
    if (VirtualProtect(p, 8, PAGE_EXECUTE_READWRITE, &old_prot)) {
        int32_t jmp_rel = (int32_t)((uintptr_t)hook_toggle_hud - ((uintptr_t)p + 5u));
        p[0] = 0xE9u;
        memcpy(p + 1, &jmp_rel, sizeof(jmp_rel));
        memset(p + 5, 0x90, 3);
        VirtualProtect(p, 8, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p, 8);
    }
}

static void install_red_arrows_hook(void)
{
    patch_call_rel32(PV(0x00415429u), PV(0x00431B90u), (void *)hook_draw_red_arrows);
    patch_call_rel32(PV(0x00427C67u), PV(0x00431B90u), (void *)hook_draw_red_arrows);
}

/*
 * В 16:9 / 21:9 2D-VRT панелей МФД и кабины центрированы на +xoff, но внутренняя
 * отрисовка звёздной карты (0x0040ECA0), карты системы (0x0040F640) и сферы радара
 * в кабине (0x0040FF40 из 0x00428097) работает в координатах 640x480, тогда как
 * G_CLICK_X (0x004A7948) и G_MOUSE_X (0x0049E028) хранят широкоформатный X (+xoff).
 * Временно переводим их в 640x480 на время вызова, чтобы работали клик, наведение
 * и позиция всплывающего названия звезды/планеты, а также клик по целям на радаре.
 */
/*
 * В оригинале глобалы g_sel_cluster_idx (0x0049DA78) и g_sel_star_idx (0x0049D99C)
 * пересчитываются только при отрисовке экрана 7 (0x0040BFFD, 0x0040C5DF, 0x0040C5EB).
 * Когда вторая половина МФД занята другим экраном (например, инвентарём), при
 * переходе между звёздными скоплениями эти индексы не обновляются, и DrawStarmap
 * показывает названия звёзд изначального скопления. Синхронизируем их напрямую
 * по таблице звёзд (0x00471D1C, шаг 0x40: +0=сектор, +1=скопление, +2=звезда).
 */
static void sync_starmap_selection_globals(void)
{
    int *p_map_mode = (int *)PV(0x0049DA50u);
    int *p_star_cnt = (int *)PV(0x00471D14u);
    const BYTE *stars_sec = (const BYTE *)PV(0x00471D1Cu);
    if (!is_committed(p_map_mode) || !is_committed(p_star_cnt) || !is_committed(stars_sec))
        return;

    int mode = *p_map_mode;
    if (mode != 1 && mode != 2)
        return;

    int *p_cur_sec  = (int *)PV(0x0049DA58u);
    int *p_cur_cl   = (int *)PV(0x0049DA5Cu);
    int *p_cur_st   = (int *)PV(0x0049DA60u);
    int *p_sel_sec  = (int *)PV(0x0049DA68u);
    int *p_sel_cl   = (int *)PV(0x0049DA6Cu);
    int *p_sel_st   = (int *)PV(0x0049DA70u);
    int *p_cl_idx   = (int *)PV(0x0049DA78u);
    int *p_star_idx = (int *)PV(0x0049D99Cu);
    int *p_jump_tmr = (int *)PV(0x004AA548u);
    if (!is_committed(p_cur_sec) || !is_committed(p_sel_st) ||
        !is_committed(p_cl_idx)  || !is_committed(p_star_idx) ||
        !is_committed(p_jump_tmr))
        return;

    int cnt = *p_star_cnt;
    if (cnt <= 0 || cnt > 4096)
        return;

    int sec = (*p_sel_sec == -1) ? *p_cur_sec : *p_sel_sec;
    int cl  = (*p_sel_cl  == -1) ? *p_cur_cl  : *p_sel_cl;
    int st  = (*p_sel_st  == -1) ? *p_cur_st  : *p_sel_st;

    int prev_cl = 0;
    int cl_idx  = 0;
    for (int i = 0; i < cnt; ++i) {
        const BYTE *e = stars_sec + (size_t)i * 0x40u;
        int e_sec = (int)e[0];
        int e_cl  = (int)e[1];
        int e_st  = (int)e[2];
        if (prev_cl != e_cl) {
            cl_idx++;
            prev_cl = e_cl;
        }
        if (e_sec == sec && e_cl == cl) {
            *p_cl_idx = cl_idx;
            if (mode == 2 && *p_jump_tmr == 0 && e_st == st) {
                *p_star_idx = i;
                break;
            }
        }
    }
}

static void call_mfd_map_shifted(FnDrawMfdMap fn, int map_kind, int mfd_idx, int cx, int cy, int arg3)
{
    static int s_last_map_kind = 0; /* 1 = starmap, 2 = planetmap */

    int xoff = cockpit_16x9_is_wide_surface() ? cockpit_16x9_get_xoff() : 0;
    BOOL shift = (xoff != 0 &&
                  is_committed((const void *)PV(0x004A7948u)) &&
                  is_committed((const void *)PV(0x0049E028u)));
    int orig_click_x = 0;
    int orig_mouse_x = 0;
    if (shift) {
        orig_click_x = G_CLICK_X;
        orig_mouse_x = G_MOUSE_X;
        G_CLICK_X = orig_click_x - xoff;
        G_MOUSE_X = orig_mouse_x - xoff;
    }

    if (map_kind == 1)
        sync_starmap_selection_globals();

    if (mfd_idx == 0 || mfd_idx == 1)
        gameplay_fixes_on_mfd_map_frame(mfd_idx);

    /*
     * QoL: DrawStarmap (0x0040ED7E) и DrawPlanetmap (0x0040F6AD) принудительно
     * перезаписывают вторую половину МФД экраном 7 (инфо звезды) или 5 (инфо планеты),
     * не давая открыть на ней 1-экранный блок (инвентарь, статус, связь, планету и т.д.).
     * Разрешаем обновление второй половины только если на ней показан парный экран
     * текущего вида карты (7 для звёздной карты, 5 для карты системы) или только что
     * произошёл переход зума между звёздной картой и картой системы (7 <-> 5).
     */
    int *mfd_tbl = (int *)PV(0x0049DA84u);
    int  other   = (mfd_idx == 0) ? 1 : 0;
    BOOL preserve_other = FALSE;
    int  saved_other_state  = 0;
    int  saved_other_screen = 0;
    if ((mfd_idx == 0 || mfd_idx == 1) && is_committed(mfd_tbl)) {
        saved_other_state  = mfd_tbl[other * 2];
        saved_other_screen = mfd_tbl[other * 2 + 1];
        BOOL allow_pair_update = FALSE;
        if (map_kind == 1) {
            allow_pair_update = (saved_other_screen == 7) ||
                                (saved_other_screen == 5 && s_last_map_kind == 2);
        } else if (map_kind == 2) {
            allow_pair_update = (saved_other_screen == 5) ||
                                (saved_other_screen == 7 && s_last_map_kind == 1);
        }
        if (!allow_pair_update)
            preserve_other = TRUE;
    }
    s_last_map_kind = map_kind;

    fn(mfd_idx, cx, cy, arg3);

    if (map_kind == 1)
        sync_starmap_selection_globals();

    if (preserve_other) {
        mfd_tbl[other * 2]     = saved_other_state;
        mfd_tbl[other * 2 + 1] = saved_other_screen;
    }
    if (shift) {
        G_CLICK_X = orig_click_x;
        G_MOUSE_X = orig_mouse_x;
    }
}

static void __cdecl hook_draw_starmap(int mfd_idx, int cx, int cy, int arg3)
{
    call_mfd_map_shifted((FnDrawMfdMap)PARKAN_ADDR_STARMAP_FN, 1, mfd_idx, cx, cy, arg3);
}

static void __cdecl hook_draw_planetmap(int mfd_idx, int cx, int cy, int arg3)
{
    call_mfd_map_shifted((FnDrawMfdMap)PARKAN_ADDR_PLANETMAP_FN, 2, mfd_idx, cx, cy, arg3);
}

static void __cdecl hook_draw_radar_cockpit(void *vrt)
{
    int xoff = (cockpit_16x9_is_wide_surface() &&
                is_committed((const void *)PV(0x004AA484u)) &&
                G_FULLSCREEN_3D == 0u)
               ? cockpit_16x9_get_xoff() : 0;
    BOOL shift = (xoff != 0 && is_committed((const void *)PV(0x004A7948u)));
    int orig_click_x = 0;
    if (shift) {
        orig_click_x = G_CLICK_X;
        G_CLICK_X = orig_click_x - xoff;
    }
    ((FnDrawRadarSphere)PARKAN_ADDR_RADAR_FN)(vrt);
    if (shift)
        G_CLICK_X = orig_click_x;
}

static void __cdecl hook_draw_radar_cockpit_fe(void)
{
    int xoff = (cockpit_16x9_is_wide_surface() &&
                is_committed((const void *)PV(0x004AA484u)) &&
                G_FULLSCREEN_3D == 0u)
               ? cockpit_16x9_get_xoff() : 0;
    BOOL shift = (xoff != 0 && is_committed((const void *)PV(0x004A7948u)));
    int orig_click_x = 0;
    if (shift) {
        orig_click_x = G_CLICK_X;
        G_CLICK_X = orig_click_x - xoff;
    }
    ((void (__cdecl *)(void))PARKAN_ADDR_RADAR_FN)();
    if (shift)
        G_CLICK_X = orig_click_x;
}

typedef void (__stdcall *FnVrtRectFE)(void *vrt, int color, int x0, int y0, int x1, int y1);
static void __stdcall hook_speedbar_rect_fe(void *vrt, int color, int x0, int y0, int x1, int y1)
{
    int lshift = cockpit_16x9_is_wide_surface() ? cockpit_16x9_get_lshift() : 0;
    ((FnVrtRectFE)0x0042613Au)(vrt, color, x0 + lshift, y0, x1 + lshift, y1);
}

static void install_mfd_map_click_hooks(void)
{
    patch_call_rel32(PV(0x0040B9F4u), PARKAN_ADDR_STARMAP_FN,   (void *)hook_draw_starmap);
    patch_call_rel32(PV(0x0040EACFu), PARKAN_ADDR_STARMAP_FN,   (void *)hook_draw_starmap);
    patch_call_rel32(PV(0x0040B4BEu), PARKAN_ADDR_PLANETMAP_FN, (void *)hook_draw_planetmap);
    patch_call_rel32(PV(0x0040EA6Cu), PARKAN_ADDR_PLANETMAP_FN, (void *)hook_draw_planetmap);
    if (game_is_first_edition()) {
        patch_call_rel32(PV(0x00428097u), PARKAN_ADDR_RADAR_FN, (void *)hook_draw_radar_cockpit_fe);
        patch_call_rel32(0x0040C8D0u,     0x0042613Au,          (void *)hook_speedbar_rect_fe);
    } else {
        patch_call_rel32(PV(0x00428097u), PARKAN_ADDR_RADAR_FN, (void *)hook_draw_radar_cockpit);
    }
}

/*
 * Устранение мигания 6 неактивных иконок на обеих нижних МФД-панелях космоса:
 * в RU/ENG (0x0040A99C и 0x0040E690 -> 0x0044F6B0[panel]) и в First Edition
 * (0x00417098 и 0x00419583 -> 0x004356F0[panel]) счётчик каждый кадр переключается
 * между 0 и 1 (2 кадра мерцания спрайта). Фиксируем его в 0, не затрагивая
 * 16-кадровую анимацию наведения (0x0044F6B8 / 0x004356F8).
 */
static void install_panel_icon_flicker_fix(void)
{
    static const BYTE patch_xor_edx[3] = { 0x31, 0xD2, 0x90 }; /* xor edx, edx; nop */
    static const BYTE patch_xor_eax[3] = { 0x31, 0xC0, 0x90 }; /* xor eax, eax; nop */

    if (game_is_first_edition()) {
        DWORD anim_va = 0x004356F0u;
        BYTE *p1 = (BYTE *)0x00417098u;
        BYTE *p2 = (BYTE *)0x00419583u;
        if (!is_committed(p1) || !is_committed(p2))
            return;
        if (p1[0] != 0x8Du || p1[1] != 0x8Bu || *(const DWORD *)(p1 + 2) != anim_va ||
            p1[6] != 0x8Bu || p1[7] != 0x01u || p1[8] != 0x40u ||
            p1[9] != 0x89u || p1[10] != 0x01u)
            return;
        if (p2[0] != 0x8Du || p2[1] != 0x8Au || *(const DWORD *)(p2 + 2) != anim_va ||
            p2[6] != 0x8Bu || p2[7] != 0x01u || p2[8] != 0x40u ||
            p2[9] != 0x89u || p2[10] != 0x01u)
            return;

        DWORD old_prot = 0;
        if (VirtualProtect(p1 + 6, 3, PAGE_EXECUTE_READWRITE, &old_prot)) {
            memcpy(p1 + 6, patch_xor_eax, sizeof(patch_xor_eax));
            VirtualProtect(p1 + 6, 3, old_prot, &old_prot);
            FlushInstructionCache(GetCurrentProcess(), p1 + 6, 3);
        }
        if (VirtualProtect(p2 + 6, 3, PAGE_EXECUTE_READWRITE, &old_prot)) {
            memcpy(p2 + 6, patch_xor_eax, sizeof(patch_xor_eax));
            VirtualProtect(p2 + 6, 3, old_prot, &old_prot);
            FlushInstructionCache(GetCurrentProcess(), p2 + 6, 3);
        }

        volatile DWORD *anim = (volatile DWORD *)(uintptr_t)anim_va;
        if (is_committed((const void *)anim)) {
            anim[0] = 0u;
            anim[1] = 0u;
        }
        return;
    }

    DWORD anim_va = (DWORD)PV(0x0044F6B0u);
    BYTE *p1 = (BYTE *)PV(0x0040A99Cu);
    BYTE *p2 = (BYTE *)PV(0x0040E690u);
    if (!is_committed(p1) || !is_committed(p2))
        return;
    if (p1[0] != 0x8Bu || p1[1] != 0x4Du || p1[2] != 0x08u ||
        p1[3] != 0x8Bu || p1[4] != 0x14u || p1[5] != 0x8Du ||
        *(const DWORD *)(p1 + 6) != anim_va ||
        p1[10] != 0x83u || p1[11] != 0xC2u || p1[12] != 0x01u)
        return;
    if (p2[0] != 0x8Bu || p2[1] != 0x55u || p2[2] != 0x08u ||
        p2[3] != 0x8Bu || p2[4] != 0x04u || p2[5] != 0x95u ||
        *(const DWORD *)(p2 + 6) != anim_va ||
        p2[10] != 0x83u || p2[11] != 0xC0u || p2[12] != 0x01u)
        return;

    DWORD old_prot = 0;
    if (VirtualProtect(p1 + 10, 3, PAGE_EXECUTE_READWRITE, &old_prot)) {
        memcpy(p1 + 10, patch_xor_edx, sizeof(patch_xor_edx));
        VirtualProtect(p1 + 10, 3, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p1 + 10, 3);
    }
    if (VirtualProtect(p2 + 10, 3, PAGE_EXECUTE_READWRITE, &old_prot)) {
        memcpy(p2 + 10, patch_xor_eax, sizeof(patch_xor_eax));
        VirtualProtect(p2 + 10, 3, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p2 + 10, 3);
    }

    volatile DWORD *anim = (volatile DWORD *)(uintptr_t)anim_va;
    if (is_committed((const void *)anim)) {
        anim[0] = 0u;
        anim[1] = 0u;
    }
}

static void apply_code_patches(int target_w)
{
    BOOL is_fe = game_is_first_edition();
    const CodePatchImm *tbl = is_fe ? k_code_patches_fe : k_code_patches;
    int count = is_fe
        ? (int)(sizeof(k_code_patches_fe) / sizeof(k_code_patches_fe[0]))
        : (int)(sizeof(k_code_patches)    / sizeof(k_code_patches[0]));
    for (int i = 0; i < count; ++i) {
        const CodePatchImm *cp = &tbl[i];
        BYTE *target = (BYTE *)((is_fe ? (uintptr_t)cp->addr : PV(cp->addr)) + cp->off);
        if (!is_committed(target))
            continue;

        DWORD want = (target_w == COCKPIT_21X9_W) ? cp->val_21x9
                   : ((target_w == COCKPIT_16X9_W) ? cp->val_16x9 : cp->val_4x3);
        DWORD cur  = 0;
        memcpy(&cur, target, cp->size);
        if (cur == want || (cur != cp->val_4x3 && cur != cp->val_16x9 && cur != cp->val_21x9))
            continue;

        DWORD old_prot = 0;
        if (VirtualProtect(target, cp->size, PAGE_EXECUTE_READWRITE, &old_prot)) {
            memcpy(target, &want, cp->size);
            VirtualProtect(target, cp->size, old_prot, &old_prot);
            FlushInstructionCache(GetCurrentProcess(), target, cp->size);
        }
    }
}

static void save_orig_rects_once(void)
{
    if (g_orig_rects_saved || !is_committed(G_COCKPIT_RECTS))
        return;

    for (int i = 0; i < 25; ++i)
        g_orig_cockpit_rects[i] = G_COCKPIT_RECTS[i];

    for (int t = 0; t < 6; ++t) {
        const RECT *tbl = (const RECT *)PV(k_mfd_subrect_tables[t]);
        int cnt = 0;
        if (is_committed(tbl)) {
            while (cnt < 12 && tbl[cnt].left >= 0) {
                g_orig_subrects[t][cnt] = tbl[cnt];
                ++cnt;
            }
        }
        g_orig_subrect_counts[t] = cnt;
    }
    g_orig_rects_saved = TRUE;
}

static void apply_rect_tables(int target_w)
{
    save_orig_rects_once();
    if (!g_orig_rects_saved)
        return;

    int xoff   = (target_w == COCKPIT_21X9_W) ? COCKPIT_21X9_XOFF
               : ((target_w == COCKPIT_16X9_W) ? COCKPIT_16X9_XOFF : 0);
    int lshift = (target_w == COCKPIT_21X9_W) ? COCKPIT_21X9_LSHIFT
               : ((target_w == COCKPIT_16X9_W) ? COCKPIT_16X9_LSHIFT : 0);
    int rshift = (target_w == COCKPIT_21X9_W) ? COCKPIT_21X9_RSHIFT
               : ((target_w == COCKPIT_16X9_W) ? COCKPIT_16X9_RSHIFT : 0);

    DWORD old_prot = 0;
    if (VirtualProtect(G_COCKPIT_RECTS, 25u * sizeof(RECT), PAGE_READWRITE, &old_prot)) {
        for (int i = 0; i < 25; ++i) {
            RECT r = g_orig_cockpit_rects[i];
            if (target_w > 640) {
                if (i <= 11 || i >= 20) {
                    r.left += xoff;
                    r.right += xoff;
                } else if (i >= 12 && i <= 16) {
                    r.left += lshift;
                    r.right += lshift;
                } else if (i == 17 || i == 18) {
                    r.left += rshift;
                    r.right += rshift;
                } else if (i == 19) {
                    r.left = 46;
                    r.right = target_w - 46;
                }
            }
            G_COCKPIT_RECTS[i] = r;
        }
        VirtualProtect(G_COCKPIT_RECTS, 25u * sizeof(RECT), old_prot, &old_prot);
    }

    for (int t = 0; t < 6; ++t) {
        int cnt = g_orig_subrect_counts[t];
        if (cnt <= 0)
            continue;
        RECT *tbl = (RECT *)PV(k_mfd_subrect_tables[t]);
        if (VirtualProtect(tbl, (SIZE_T)cnt * sizeof(RECT), PAGE_READWRITE, &old_prot)) {
            for (int k = 0; k < cnt; ++k) {
                tbl[k].left   = g_orig_subrects[t][k].left + xoff;
                tbl[k].top    = g_orig_subrects[t][k].top;
                tbl[k].right  = g_orig_subrects[t][k].right + xoff;
                tbl[k].bottom = g_orig_subrects[t][k].bottom;
            }
            VirtualProtect(tbl, (SIZE_T)cnt * sizeof(RECT), old_prot, &old_prot);
        }
    }
}

static void sync_ngb_sprites(int target_w)
{
    FnNgiSetNgbOrigin set_origin = get_ngi_set_origin();
    if (!set_origin || !is_committed((const void *)PV(0x004A5B70u)) ||
        !is_committed((const void *)PV(0x0049E118u)) ||
        !is_committed((const void *)PV(0x004A6560u)))
        return;

    BOOL dirty = (g_applied_ngb_width != target_w);
    for (int i = 0; i < 13; ++i) {
        void *p = G_OVERLAY_NGBS[i];
        if (p && p != g_orig_overlay_ptr[i]) {
            g_orig_overlay_ptr[i] = p;
            g_orig_overlay_x[i] = (int)*(const int16_t *)((const BYTE *)p + 0);
            g_orig_overlay_y[i] = (int)*(const int16_t *)((const BYTE *)p + 2);
            dirty = TRUE;
        }
    }
    for (int i = 0; i < 36; ++i) {
        void *p = G_RETICLE_NGBS[i];
        if (p && p != g_orig_reticle_ptr[i] && is_committed(p)) {
            g_orig_reticle_ptr[i] = p;
            g_orig_reticle_x[i] = (int)*(const int16_t *)((const BYTE *)p + 0);
            g_orig_reticle_y[i] = (int)*(const int16_t *)((const BYTE *)p + 2);
            dirty = TRUE;
        }
    }
    if (!dirty)
        return;

    BOOL wide = (target_w > 640);
    int lshift = (target_w == COCKPIT_21X9_W) ? COCKPIT_21X9_LSHIFT
               : ((target_w == COCKPIT_16X9_W) ? COCKPIT_16X9_LSHIFT : 0);
    int cshift = (target_w == COCKPIT_21X9_W) ? COCKPIT_21X9_XOFF
               : ((target_w == COCKPIT_16X9_W) ? COCKPIT_16X9_XOFF : 0);
    int rshift = (target_w == COCKPIT_21X9_W) ? COCKPIT_21X9_RSHIFT
               : ((target_w == COCKPIT_16X9_W) ? COCKPIT_16X9_RSHIFT : 0);

    if (G_TOP_ICONS[1]) set_origin(G_TOP_ICONS[1], 39  + lshift, 71); /* Корабль */
    if (G_TOP_ICONS[2]) set_origin(G_TOP_ICONS[2], 228 + cshift, 71); /* Звезда */
    if (G_TOP_ICONS[3]) set_origin(G_TOP_ICONS[3], 588 + rshift, 73); /* Планета */

    for (int i = 0; i < 13; ++i) {
        void *p = G_OVERLAY_NGBS[i];
        if (!p || !is_committed(p))
            continue;
        if (wide) {
            if (g_orig_overlay_y[i] < 200)
                set_origin(p, -2000, g_orig_overlay_y[i]); /* Скрываем Элемент 1 */
            else if (g_orig_overlay_y[i] < 310)
                set_origin(p, g_orig_overlay_x[i] + cshift, g_orig_overlay_y[i]);
            else
                set_origin(p, g_orig_overlay_x[i], g_orig_overlay_y[i]);
        } else {
            set_origin(p, g_orig_overlay_x[i], g_orig_overlay_y[i]);
        }
    }

    for (int i = 0; i < 36; ++i) {
        void *p = G_RETICLE_NGBS[i];
        if (!p || !is_committed(p))
            continue;
        if (i == 0 || i == 3)
            set_origin(p, ((target_w - 1) / 2) - 48, g_orig_reticle_y[i]);
        else
            set_origin(p, g_orig_reticle_x[i] + cshift, g_orig_reticle_y[i]);
    }

    for (int j = 0; j < 8; ++j) {
        int base_x = (j == 7) ? 578 : (44 + j * 26);
        int nx = base_x + ((j == 7) ? rshift : lshift);
        G_HUD_BUTTONS[j].x = nx;
        int ny = G_HUD_BUTTONS[j].y;
        int idx = G_HUD_BUTTONS[j].ngb_idx;
        if (idx >= 0 && idx < 16 && G_TOP_ICONS[idx] && is_committed(G_TOP_ICONS[idx]))
            set_origin(G_TOP_ICONS[idx], nx, ny);
        if (G_BTN_INACTIVE[j] && is_committed(G_BTN_INACTIVE[j]))
            set_origin(G_BTN_INACTIVE[j], nx, ny);
    }

    g_applied_ngb_width = target_w;
}

static void sync_camera_globals(int target_w)
{
    if (!is_committed((const void *)PV(0x0044A814u)) ||
        !is_committed((const void *)PV(0x0049E5C8u)) ||
        !is_committed((const void *)PV(0x0049DBBCu)))
        return;

    int max_x = target_w - 1;
    G_MAX_X = max_x;
    G_RAD_PER_PX = 1.57075 / (double)target_w;
    G_CENTER_X = max_x / 2;

    if (is_committed((const void *)PV(0x0049E5D8u))) {
        RECT *clip_rc = (RECT *)PV(0x0049E5D8u);
        clip_rc->left   = 60;
        clip_rc->top    = 109;
        clip_rc->right  = target_w - 60;
        clip_rc->bottom = 311;
    }

    if (G_VRT_3D != NULL) {
        G_3D_X1 = target_w;
        G_3D_WIDTH = target_w;
    }
}

void cockpit_16x9_center_2d_vrt(void *vrt)
{
    if (!vrt || !is_committed(vrt))
        return;
    *(int *)((BYTE *)vrt + ngi_vrt_off_x()) -= cockpit_16x9_get_xoff();
}

void cockpit_16x9_sync_layout(void)
{
    int target_w = cockpit_16x9_get_surface_w();

    if (target_w != g_applied_width) {
        apply_code_patches(target_w);
        apply_rect_tables(target_w);
        sync_camera_globals(target_w);
        g_applied_width = target_w;
        g_applied_ngb_width = -1;
    }

    sync_ngb_sprites(target_w);
    if (target_w > 640 && is_committed((const void *)PV(0x0044A814u)) &&
        (G_MAX_X != target_w - 1 ||
         (is_committed((const void *)PV(0x0049E5D8u)) && ((const RECT *)PV(0x0049E5D8u))->right != target_w - 60)))
        sync_camera_globals(target_w);
    space_hires_sync_config();
}

void cockpit_16x9_set_non_cockpit(BOOL active)
{
    g_in_non_cockpit = active ? TRUE : FALSE;
    if (g_in_non_cockpit)
        space_hires_invalidate_frame();
}

void cockpit_16x9_set_walk3d(BOOL active)
{
    g_in_walk3d = active ? TRUE : FALSE;
    if (g_in_walk3d)
        space_hires_invalidate_frame();
}

BOOL cockpit_16x9_is_non_cockpit(void)
{
    return g_in_non_cockpit;
}

BOOL cockpit_16x9_is_walk3d(void)
{
    return g_in_walk3d;
}

void cockpit_16x9_rebind_if_needed(void)
{
    if (g_reentry_toggle)
        return;
    cockpit_16x9_sync_layout();

    if (!is_committed((const void *)PV(0x0044A7E8u)) ||
        !is_committed((const void *)PV(0x004AA494u)))
        return;
    if (G_GAME_MODE != 1u || G_VRT_3D == NULL || g_in_non_cockpit || g_in_walk3d)
        return;

    int cur_w = *(const int *)((const BYTE *)G_VRT_3D + 0x7Cu);
    int want_w = cockpit_16x9_get_surface_w();
    if (cur_w != want_w) {
        if (game_is_first_edition()) {
            /* В FE нет ToggleHud: пересоздаём G_VRT_3D и сдвигаем 6 постоянных 2D-VRT кокпита */
            HMODULE ngi = GetModuleHandleA("ngi32.dll");
            void (__stdcall *fn_unbind)(void *) = ngi ? (void (__stdcall *)(void *))GetProcAddress(ngi, "vrtUnbind") : NULL;
            void (__stdcall *fn_setbuf)(void *, int) = ngi ? (void (__stdcall *)(void *, int))GetProcAddress(ngi, "vrtSetBuffer") : NULL;
            HDC hdc = *(HDC *)PV(0x00469B58u);
            if (fn_unbind && real_vrtBind && hdc) {
                int prev_xoff = (cur_w > 640) ? ((cur_w - 640) / 2) : 0;
                int new_xoff  = (want_w > 640) ? ((want_w - 640) / 2) : 0;
                int dx = new_xoff - prev_xoff;
                BOOL fs3d = is_committed((const void *)PV(0x004AA484u)) && G_FULLSCREEN_3D != 0u;

                g_reentry_toggle = TRUE;
                void *old_vrt = G_VRT_3D;
                int y = (want_w > 640 || fs3d) ? 0 : 62;
                int h = (want_w > 640 || fs3d) ? COCKPIT_16X9_H : 248;
                G_3D_X1 = want_w;
                G_3D_WIDTH = want_w;
                G_3D_Y0 = y;
                G_3D_Y1 = y + h;
                G_3D_HEIGHT = h;
                G_MAX_X = want_w - 1;
                G_RAD_PER_PX = 1.57075 / (double)want_w;
                G_CENTER_X = (want_w - 1) / 2;
                fn_unbind(old_vrt);
                void *nvrt = real_vrtBind(hdc, 0, y, want_w, h, 2);
                *(void *volatile *)PV(0x004AA494u) = nvrt;
                if (nvrt && fn_setbuf)
                    fn_setbuf(nvrt, 1);

                /* Сдвигаем 6 постоянных 2D-VRT кокпита (0x00433C20..0x00433C34) на -dx */
                if (dx != 0) {
                    static const uintptr_t fe_panel_vrts[6] = {
                        0x00433C20u, 0x00433C24u, 0x00433C28u,
                        0x00433C2Cu, 0x00433C30u, 0x00433C34u
                    };
                    size_t off_x = ngi_vrt_off_x();
                    for (int i = 0; i < 6; ++i) {
                        void *const volatile *pp = (void *const volatile *)fe_panel_vrts[i];
                        void *pvrt = is_committed((const void *)pp) ? *pp : NULL;
                        if (pvrt && is_committed(pvrt))
                            *(int *)((BYTE *)pvrt + off_x) -= dx;
                    }
                }

                ddraw_emu_clear_primary_rect(0, 0, COCKPIT_21X9_W, COCKPIT_16X9_H);
                ((void (__cdecl *)(void))0x0041FA00u)();
                if (!fs3d)
                    ((void (__cdecl *)(int))PV(0x004342B0u))(1);
                g_reentry_toggle = FALSE;
            }
        } else if (is_committed((const void *)PARKAN_ADDR_TOGGLE_HUD)) {
            FnToggleHud fn_toggle = (FnToggleHud)PARKAN_ADDR_TOGGLE_HUD;
            g_reentry_toggle = TRUE;
            fn_toggle();
            fn_toggle();
            g_reentry_toggle = FALSE;
        }
    }
}

static void flush_3d_around_cockpit(void *vrt)
{
    int w = cockpit_16x9_get_surface_w();
    int xoff = cockpit_16x9_get_xoff();
    if (w <= 640 || xoff <= 0) {
        if (real_vrtFlush)
            real_vrtFlush(vrt);
        return;
    }

    int *rc = (int *)((BYTE *)vrt + 0x5Cu);
    int orig0 = rc[0], orig1 = rc[1], orig2 = rc[2], orig3 = rc[3];

    BOOL prev_defer = ddraw_emu_get_defer_present();
    ddraw_emu_set_defer_present(TRUE);
    rc[0] = 0;          rc[1] = 0;  rc[2] = xoff - 1;   rc[3] = 479;
    space_hires_mark_vrt3d_rect(vrt, 0, 0, xoff - 1, 479);
    real_vrtRedrawRect(vrt, 0, 0, xoff - 1, 480);

    rc[0] = xoff;       rc[1] = 62; rc[2] = xoff + 639; rc[3] = 309;
    space_hires_mark_vrt3d_rect(vrt, xoff, 62, xoff + 639, 309);
    real_vrtRedrawRect(vrt, xoff, 62, xoff + 639, 310);

    ddraw_emu_set_defer_present(prev_defer);
    rc[0] = xoff + 640; rc[1] = 0;  rc[2] = w - 1;      rc[3] = 479;
    space_hires_mark_vrt3d_rect(vrt, xoff + 640, 0, w - 1, 479);
    real_vrtRedrawRect(vrt, xoff + 640, 0, w - 1, 480);

    rc[0] = orig0; rc[1] = orig1; rc[2] = orig2; rc[3] = orig3;
}

void cockpit_16x9_fe_toggle_hud(void)
{
    if (!game_is_first_edition() || g_reentry_toggle)
        return;
    if (!is_committed((const void *)PV(0x0044A7E8u)) ||
        !is_committed((const void *)PV(0x004AA494u)) ||
        !is_committed((const void *)PV(0x004AA484u)) ||
        !is_committed((const void *)PV(0x00469B58u)))
        return;
    if (G_GAME_MODE != 1u || G_VRT_3D == NULL || g_in_non_cockpit || g_in_walk3d)
        return;

    HMODULE ngi = GetModuleHandleA("ngi32.dll");
    void (__stdcall *fn_unbind)(void *) =
        ngi ? (void (__stdcall *)(void *))GetProcAddress(ngi, "vrtUnbind") : NULL;
    void (__stdcall *fn_setbuf)(void *, int) =
        ngi ? (void (__stdcall *)(void *, int))GetProcAddress(ngi, "vrtSetBuffer") : NULL;
    void (__stdcall *fn_putngb)(void *, void *) =
        ngi ? (void (__stdcall *)(void *, void *))GetProcAddress(ngi, "vrtPutNgb") : NULL;
    HDC hdc = *(HDC *)PV(0x00469B58u);
    if (!fn_unbind || !fn_setbuf || !fn_putngb || !real_vrtBind || !real_vrtFlush || !hdc)
        return;

    typedef void *(__stdcall *FnFeRsLoad)(void *mgr, int id);
    typedef void  (__stdcall *FnFeNgbFree)(void *ngb);
    typedef void  (__stdcall *FnFeVrtSetFadeTable)(void *vrt, void *table, DWORD a, DWORD b, DWORD ratio_bits, int flags);
    typedef void  (__stdcall *FnFeVrtSetFadeRatio)(void *vrt, DWORD ratio_bits);

    FnFeRsLoad          fn_rsload      = (FnFeRsLoad)0x00426092u;
    FnFeNgbFree         fn_ngbfree     = (FnFeNgbFree)0x004260C2u;
    FnFeVrtSetFadeTable fn_setfadetbl  = (FnFeVrtSetFadeTable)0x004260CEu;
    FnFeVrtSetFadeRatio fn_setfaderat  = (FnFeVrtSetFadeRatio)0x004260C8u;

    static const uintptr_t fe_panel_vas[6] = {
        0x00433C30u, 0x00433C34u, 0x00433C24u,
        0x00433C20u, 0x00433C28u, 0x00433C2Cu
    };
    static const struct { int x, y, w, h; } fe_panel_rects[6] = {
        { 0xBC,  0x149, 0x24,  0x34 },
        { 0x1A0, 0x149, 0x24,  0x34 },
        { 0x0C,  0x08,  0x26C, 0x34 },
        { 0xF4,  0x140, 0x98,  0x98 },
        { 0x14,  0x140, 0xA0,  0x88 },
        { 0x1CC, 0x140, 0xA0,  0x88 }
    };

    BOOL prev_defer = ddraw_emu_get_defer_present();
    ddraw_emu_set_defer_present(TRUE);
    g_reentry_toggle = TRUE;

    cockpit_16x9_sync_layout();
    int target_w = cockpit_16x9_get_surface_w();
    BOOL wide = (target_w > 640);

    fn_unbind(G_VRT_3D);
    *(void *volatile *)PV(0x004AA494u) = NULL;
    space_hires_invalidate_frame();

    if (G_FULLSCREEN_3D == 0u) {
        for (int i = 0; i < 6; ++i) {
            void *volatile *pp = (void *volatile *)fe_panel_vas[i];
            if (is_committed((const void *)pp) && *pp) {
                fn_unbind(*pp);
                *pp = NULL;
            }
        }

        G_3D_X0 = 0;
        G_3D_X1 = target_w;
        G_3D_Y0 = 0;
        G_3D_Y1 = 480;
        G_3D_WIDTH = target_w;
        G_3D_HEIGHT = 480;
        G_MAX_X = target_w - 1;
        G_RAD_PER_PX = 1.57075 / (double)target_w;
        G_CENTER_X = (target_w - 1) / 2;

        void *nvrt = real_vrtBind(hdc, 0, 0, target_w, 480, 2);
        *(void *volatile *)PV(0x004AA494u) = nvrt;
        if (nvrt) {
            fn_setbuf(nvrt, 1);
            ((void (__cdecl *)(void))0x0041FA00u)();
            fn_setfadetbl(nvrt, (void *)0x0047DF90u, 0u, 0u, 0x3DCCCCCDu, 1);
            fn_setfaderat(nvrt, *(const DWORD *)0x00433BD0u);
        }
        G_FULLSCREEN_3D = 1u;
        ddraw_emu_clear_primary_rect(0, 0, COCKPIT_21X9_W, COCKPIT_16X9_H);
    } else {
        int y = wide ? 0 : 62;
        int h = wide ? COCKPIT_16X9_H : 248;

        G_3D_X0 = 0;
        G_3D_X1 = target_w;
        G_3D_Y0 = y;
        G_3D_Y1 = y + h;
        G_3D_WIDTH = target_w;
        G_3D_HEIGHT = h;
        G_MAX_X = target_w - 1;
        G_RAD_PER_PX = 1.57075 / (double)target_w;
        G_CENTER_X = (target_w - 1) / 2;

        void *nvrt = real_vrtBind(hdc, 0, y, target_w, h, 2);
        *(void *volatile *)PV(0x004AA494u) = nvrt;
        if (nvrt) {
            fn_setbuf(nvrt, 1);
            ((void (__cdecl *)(void))0x0041FA00u)();
        }

        void *v_bg = real_vrtBind(hdc, 0, 0, 640, 480, 0);
        if (v_bg && wide)
            cockpit_16x9_center_2d_vrt(v_bg);
        if (is_committed((const void *)0x00433C18u))
            *(void *volatile *)0x00433C18u = v_bg;

        for (int i = 0; i < 6; ++i) {
            void *pv = real_vrtBind(hdc,
                                    fe_panel_rects[i].x, fe_panel_rects[i].y,
                                    fe_panel_rects[i].w, fe_panel_rects[i].h, 0);
            if (pv && wide)
                cockpit_16x9_center_2d_vrt(pv);
            if (is_committed((const void *)fe_panel_vas[i]))
                *(void *volatile *)fe_panel_vas[i] = pv;
        }

        void *res_mgr = is_committed((const void *)0x0047668Cu) ? *(void *const *)0x0047668Cu : NULL;
        void *ngb = res_mgr ? fn_rsload(res_mgr, 0x213) : NULL;
        if (is_committed((const void *)0x00476684u))
            *(void *volatile *)0x00476684u = ngb;

        if (wide)
            ddraw_emu_clear_primary_wings();

        if (ngb) {
            if (v_bg) {
                fn_putngb(v_bg, ngb);
                space_hires_mark_2d_vrt_opaque(v_bg);
                real_vrtFlush(v_bg);
            }
            if (!wide && nvrt)
                fn_putngb(nvrt, ngb);
            for (int i = 0; i < 6; ++i) {
                void *pv = *(void *const *)fe_panel_vas[i];
                if (pv)
                    fn_putngb(pv, ngb);
            }
        }

        if (nvrt) {
            fn_setfadetbl(nvrt, (void *)0x0047DF90u, 0u, 0u, 0x3DCCCCCDu, 1);
            fn_setfaderat(nvrt, *(const DWORD *)0x00433BD0u);
        }

        G_FULLSCREEN_3D = 0u;

        if (nvrt) {
            if (wide && real_vrtRedrawRect) {
                flush_3d_around_cockpit(nvrt);
            } else {
                if (is_committed(nvrt)) {
                    const int *rc = (const int *)((const BYTE *)nvrt + 0x5Cu);
                    space_hires_mark_vrt3d_rect(nvrt, rc[0], rc[1], rc[2], rc[3]);
                }
                real_vrtFlush(nvrt);
            }
        }

        if (is_committed((const void *)0x00475CC0u) && is_committed((const void *)0x0047637Cu)) {
            int btn_idx = *(const int *)0x00475CC0u;
            if (btn_idx == 0 || btn_idx == 1) {
                void *bvrt = ((void *const *)0x00433C30u)[btn_idx];
                void *bngb = ((void *const *)0x0047637Cu)[btn_idx];
                if (bvrt && bngb)
                    fn_putngb(bvrt, bngb);
            }
        }

        for (int i = 0; i < 6; ++i) {
            void *pv = *(void *const *)fe_panel_vas[i];
            if (pv) {
                space_hires_mark_2d_vrt_opaque(pv);
                real_vrtFlush(pv);
            }
        }

        if (v_bg) {
            fn_unbind(v_bg);
            if (is_committed((const void *)0x00433C18u))
                *(void *volatile *)0x00433C18u = NULL;
        }
        if (ngb) {
            fn_ngbfree(ngb);
            if (is_committed((const void *)0x00476684u))
                *(void *volatile *)0x00476684u = NULL;
        }
        if (is_committed((const void *)0x00475CC4u))
            *(volatile DWORD *)0x00475CC4u = 1u;
        if (is_committed((const void *)0x00475CCCu))
            *(volatile DWORD *)0x00475CCCu = 1u;
    }

    g_reentry_toggle = FALSE;
    ddraw_emu_set_defer_present(prev_defer);
}

static void __stdcall hook_vrtFlush(void *vrt)
{
    uintptr_t ret = (uintptr_t)_ReturnAddress();
    BOOL is_vrt3d = (vrt != NULL && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D);
    if (is_vrt3d) {
        if (game_is_first_edition() && !g_reentry_toggle &&
            is_committed((const void *)PV(0x004AA484u)) && G_FULLSCREEN_3D != 0u) {
            if ((is_committed((const void *)PV(0x004A6A90u)) && G_DEAD_FLAG != 0u) ||
                (is_committed((const void *)PV(0x00498238u)) && G_DIALOG_FLAG != 0u) ||
                (is_committed((const void *)PV(0x0044A7E8u)) && G_GAME_MODE != 1u)) {
                cockpit_16x9_fe_toggle_hud();
                vrt = G_VRT_3D;
                if (!vrt)
                    return;
            } else if (ret == 0x00406AA3u &&
                       is_committed((const void *)PV(0x0044A7E8u)) && G_GAME_MODE == 1u &&
                       !g_in_non_cockpit && !g_in_walk3d &&
                       (!is_committed((const void *)0x004340A8u) || *(const volatile DWORD *)0x004340A8u == 0u)) {
                energy_wheel_draw_fe_fs_hud(vrt);
            }
        }
        space_hires_on_vrt3d_flush(ret);
        if (real_vrtRedrawRect &&
            (cockpit_16x9_should_draw_wings() ||
             (!game_is_first_edition() && ret == PV(0x00434E35u) && cockpit_16x9_is_wide_surface()))) {
            flush_3d_around_cockpit(vrt);
            return;
        }
        if (is_committed(vrt)) {
            const int *rc = (const int *)((const BYTE *)vrt + 0x5Cu);
            space_hires_mark_vrt3d_rect(vrt, rc[0], rc[1], rc[2], rc[3]);
        }
    } else if (vrt) {
        space_hires_mark_2d_vrt_opaque(vrt);
    }
    if (real_vrtFlush)
        real_vrtFlush(vrt);
}

static void __stdcall hook_vrtRedrawRect(void *vrt, int x0, int y0, int x1, int y1)
{
    uintptr_t ret = (uintptr_t)_ReturnAddress();
    int xoff = cockpit_16x9_get_xoff();
    BOOL is_vrt3d = (vrt != NULL && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D);
    if (is_vrt3d) {
        space_hires_on_vrt3d_flush(ret);
        if (cockpit_16x9_should_draw_wings() &&
            y0 < 62 && y1 > 310 && x0 <= xoff && x1 >= xoff + 639) {
            flush_3d_around_cockpit(vrt);
            return;
        }
        if (is_committed(vrt))
            space_hires_mark_vrt3d_rect(vrt, x0, y0, x1, y1);
    } else if (vrt) {
        space_hires_mark_2d_vrt_opaque(vrt);
    }
    if (real_vrtRedrawRect)
        real_vrtRedrawRect(vrt, x0, y0, x1, y1);
}

static void *__stdcall hook_vrtBind(HDC hdc, int x, int y, int w, int h, int flags)
{
    uintptr_t ret = (uintptr_t)_ReturnAddress();
    cockpit_16x9_sync_layout();

    int target_w = cockpit_16x9_get_surface_w();
    BOOL wide = (target_w > 640);

    if (ret == PV(0x0041ECDEu) || ret == PV(0x0043533Eu)) {
        g_in_non_cockpit = TRUE;
        space_hires_invalidate_frame();
        return real_vrtBind(hdc, x, y, w, h, flags);
    }
    BOOL is_fe = game_is_first_edition();
    if (flags == 0 && w == 640 && h == 480 &&
        ret != PV(0x004250F4u) && ret != PV(0x004342CEu) && (is_fe || ret != PV(0x00434C72u))) {
        space_hires_invalidate_frame();
    }

    BOOL is_space_init   = (ret >= PV(0x004250AFu) && ret <= PV(0x004251C5u));
    BOOL is_toggle_hud   = (!is_fe && ret >= PV(0x00434C3Au) && ret <= PV(0x00434F70u));
    BOOL is_redraw_panel = (ret == PV(0x004342CEu));
    BOOL is_modal_ui     = ((ret == PV(0x00405C79u) || ret == PV(0x00407367u)) &&
                            G_GAME_MODE == 1u && !g_in_non_cockpit && !g_in_walk3d);

    if (is_space_init) {
        g_in_non_cockpit = FALSE;
    } else if (is_redraw_panel && !g_in_walk3d && g_in_non_cockpit) {
        g_in_non_cockpit = FALSE;
        if (wide)
            ddraw_emu_clear_primary_wings();
    }

    if (wide && (is_space_init || is_toggle_hud || is_redraw_panel || is_modal_ui)) {
        if (flags == 2 && w == 640) {
            w = target_w;
            G_3D_X1 = target_w;
            G_3D_WIDTH = target_w;
            G_MAX_X = target_w - 1;
            G_RAD_PER_PX = 1.57075 / (double)target_w;
            G_CENTER_X = (target_w - 1) / 2;
            if (y == 62 && h == 248) {
                y = 0;
                h = COCKPIT_16X9_H;
                G_3D_Y0 = 0;
                G_3D_Y1 = COCKPIT_16X9_H;
                G_3D_HEIGHT = COCKPIT_16X9_H;
            }
        }
        void *vrt = real_vrtBind(hdc, x, y, w, h, flags);
        if (vrt && flags == 0)
            cockpit_16x9_center_2d_vrt(vrt);
        return vrt;
    }

    return real_vrtBind(hdc, x, y, w, h, flags);
}

static int measure_ngi_text_width(const void *font, const char *text, int len)
{
    if (!font || !text || len <= 0 || !is_committed(font) || !is_committed(text))
        return 0;
    int total = 0;
    for (int i = 0; i < len; ++i) {
        unsigned char ch = (unsigned char)text[i];
        const int *adv_ptr = (const int *)((const BYTE *)font + (size_t)ch * 8u + 0x24u);
        if (!is_committed(adv_ptr))
            break;
        total += *adv_ptr;
    }
    return total;
}

static void __stdcall hook_vrtTextOut(void *vrt, void *font, const char *text, int len, int x, int y)
{
    uintptr_t ret = (uintptr_t)_ReturnAddress();
    if (vrt && is_committed((const void *)PV(0x004AA494u)) && vrt == G_VRT_3D &&
        text && font && len > 0) {
        if (game_is_first_edition() && ret == 0x004066C6u &&
            is_committed((const void *)PV(0x004AA484u)) && G_FULLSCREEN_3D != 0u)
            return;
        int px_w = measure_ngi_text_width(font, text, len);
        if (cockpit_16x9_is_wide_surface()) {
            BOOL is_fe = game_is_first_edition();
            if (ret == PV(0x00428083u) ||
                (is_fe && (ret == 0x004066C6u || ret == 0x00416075u))) {
                x += cockpit_16x9_get_lshift();
            } else if (ret == PV(0x00427F67u) || ret == PV(0x00427FA0u) ||
                       (!is_fe && (ret == PV(0x00428311u) || ret == PV(0x0042834Au)))) {
                int w = cockpit_16x9_get_surface_w();
                if (px_w > 0) {
                    int min_x = 230 + cockpit_16x9_get_lshift();
                    x = (w - px_w) / 2;
                    if ((ret == PV(0x00427F67u) || ret == PV(0x00427FA0u)) && x < min_x)
                        x = min_x;
                }
            }
        }
        if (px_w <= 0)
            px_w = len * 10;
        int org_x = is_committed(vrt) ? *(const int *)((const BYTE *)vrt + 0x04u) : 0;
        int org_y = is_committed(vrt) ? *(const int *)((const BYTE *)vrt + 0x08u) : 0;
        int bx0 = org_x + x - 2;
        int by0 = org_y + y - 2;
        int bx1 = org_x + x + px_w + 4;
        int by1 = org_y + y + 24;
        BOOL diff = space_hires_begin_opaque_diff(vrt, bx0, by0, bx1, by1);
        if (real_vrtTextOut)
            real_vrtTextOut(vrt, font, text, len, x, y);
        if (diff)
            space_hires_end_opaque_diff(vrt, bx0, by0, bx1, by1);
        return;
    }
    if (real_vrtTextOut)
        real_vrtTextOut(vrt, font, text, len, x, y);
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

void cockpit_16x9_init(void)
{
    if (g_init_done)
        return;
    g_init_done = TRUE;

    patch_iat_slot(PARKAN_IAT_VRTBIND, (void *)hook_vrtBind, (void **)&real_vrtBind);
    patch_iat_slot(PARKAN_IAT_VRTTEXTOUT, (void *)hook_vrtTextOut, (void **)&real_vrtTextOut);
    patch_iat_slot(PARKAN_IAT_VRTFLUSH, (void *)hook_vrtFlush, (void **)&real_vrtFlush);
    patch_iat_slot(PARKAN_IAT_VRTREDRAWRECT, (void *)hook_vrtRedrawRect, (void **)&real_vrtRedrawRect);

    install_tooltip_hook();
    install_radar_sphere_hook();
    install_red_arrows_hook();
    install_mfd_map_click_hooks();
    install_panel_icon_flicker_fix();
    install_toggle_hud_hook();
    cockpit_16x9_sync_layout();
    space_hires_init();
}

BOOL cockpit_16x9_is_wide_surface(void)
{
    VideoConfig cfg;
    video_config_get(&cfg);
    if (cfg.aspect != VIDEO_ASPECT_16_9 && cfg.aspect != VIDEO_ASPECT_21_9)
        return FALSE;

    if (!is_committed((const void *)PV(0x004AA494u)))
        return FALSE;

    if (G_VRT_3D == NULL || g_in_non_cockpit || g_in_walk3d)
        return FALSE;

    return TRUE;
}

BOOL cockpit_16x9_should_draw_wings(void)
{
    if (!cockpit_16x9_is_wide_surface())
        return FALSE;
    if (!is_committed((const void *)PV(0x004AA484u)))
        return FALSE;

    if (G_FULLSCREEN_3D != 0u)
        return FALSE;
    int target_w = cockpit_16x9_get_surface_w();
    if (target_w <= 640 || !is_committed(G_VRT_3D) ||
        *(const int *)((const BYTE *)G_VRT_3D + 0x7Cu) != target_w)
        return FALSE;

    return TRUE;
}

static __inline DWORD rgb565_to_bgra(unsigned short v)
{
    DWORD r = (DWORD)(((v >> 11) & 0x1Fu) * 255u / 31u);
    DWORD g = (DWORD)(((v >> 5)  & 0x3Fu) * 255u / 63u);
    DWORD b = (DWORD)((v         & 0x1Fu) * 255u / 31u);
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static void blit_wing_band(DWORD *bgra, DWORD pitch_px, const unsigned short *art,
                           int y_start, int h)
{
    for (int y = 0; y < h; ++y) {
        int sy = y_start + y;
        DWORD *row = bgra + (size_t)sy * pitch_px;
        const unsigned short *arow = art + y * COCKPIT_16X9_WING_W;
        for (int x = 0; x < COCKPIT_16X9_WING_W; ++x) {
            unsigned short v = arow[x];
            if (v != 0u) {
                DWORD col = rgb565_to_bgra(v);
                row[x] = col;
                row[(COCKPIT_16X9_W - 1) - x] = col;
            }
        }
    }
}

static void blit_wing_21x9(DWORD *bgra, DWORD pitch_px)
{
    for (int y = 0; y < COCKPIT_21X9_WING_H; ++y) {
        DWORD *row = bgra + (size_t)y * pitch_px;
        const unsigned short *arow = k_cockpit_21x9_wing + (size_t)y * COCKPIT_21X9_WING_W;
        for (int x = 0; x < COCKPIT_21X9_WING_W; ++x) {
            unsigned short v = arow[x];
            if (v != 0u) {
                DWORD col = rgb565_to_bgra(v);
                row[x] = col;
                row[(COCKPIT_21X9_W - 1) - x] = col;
            }
        }
    }
}

void cockpit_16x9_draw_wings(DWORD *bgra_wide, DWORD pitch_px)
{
    int target_w = cockpit_16x9_get_surface_w();
    if (!bgra_wide || pitch_px < (DWORD)target_w)
        return;

    if (target_w == COCKPIT_21X9_W) {
        blit_wing_21x9(bgra_wide, pitch_px);
    } else if (target_w == COCKPIT_16X9_W) {
        /* Промежуток между верхним и нижним крыльями вдоль краёв (y=196..294) оставляем полностью прозрачным для 3D */
        blit_wing_band(bgra_wide, pitch_px, k_cockpit_16x9_wing_top, 0, COCKPIT_16X9_TOP_H);
        blit_wing_band(bgra_wide, pitch_px, k_cockpit_16x9_wing_bot, COCKPIT_16X9_BOT_Y, COCKPIT_16X9_BOT_H);
    }
}
