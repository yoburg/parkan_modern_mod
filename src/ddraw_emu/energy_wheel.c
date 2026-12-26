/*
 * Колесо распределения энергии (Space HUD overlay) для «Паркан: Хроники Империи».
 *
 * По удержанию привязанной клавиши (по умолчанию Alt в профилях «Современное»
 * и «Пользовательское»):
 *   - Скрывает штатное кольцо прицеливания (патч проверки 0x0042766D).
 *   - Центрирует курсор мыши в центре кольца и рисует 9-зонное колесо выбора
 *     (пропорция: ширина кругового сектора == диаметру внутреннего круга).
 *   - Внешние 8 секторов продолжаются до границ экрана.
 *   - По отпусканию клавиши активирует выбранный режим распределения энергии.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "energy_wheel.h"
#include "controls_config.h"
#include "cockpit_16x9.h"
#include "space_hires.h"
#include "game_ver.h"

extern void cursor_fix_set_game_pos(int gx, int gy);
extern BOOL cursor_fix_get_game_pos_unclamped(HWND hwnd, int *out_gx, int *out_gy);
extern void ddraw_emu_refresh_present(void);
extern BOOL settings_menu_is_active(void);

#define PARKAN_ADDR_RETICLE_CHECK PV(0x0042766Du)
#define PARKAN_ADDR_RETICLE_CONT  PV(0x00427673u)
#define PARKAN_ADDR_RETICLE_SKIP  PV(0x00427ABBu)

#define PARKAN_ADDR_FS_HUD_CALL   PV(0x0042812Eu)
#define PARKAN_ADDR_FS_HUD_FN     PV(0x00414590u)
#define PARKAN_ADDR_FS_PARKAN_X   PV(0x004145D0u)
#define PARKAN_ADDR_FS_SHIELD_X   PV(0x00414628u)
#define PARKAN_ADDR_VRT_TEXTOUT   PV(0x00437FA4u)

#define G_GAME_MODE     (*(const volatile DWORD   *)PV(0x0044A7E8u))
#define G_DEAD_FLAG     (*(const volatile BYTE    *)PV(0x004A6A90u))
#define G_PAUSE_MENU    (*(const volatile DWORD   *)PV(0x004AA548u))
#define G_DIALOG_FLAG   (*(const volatile DWORD   *)PV(0x00498238u))
#define G_FULLSCREEN_3D (*(const volatile DWORD   *)PV(0x004AA484u))
#define G_TRANS_STATE2  (*(const volatile BYTE    *)PV(0x0049E420u))
#define G_RETICLE_VIS   (*(const volatile float   *)PV(0x004AA470u))
#define G_CENTER_X      (*(const volatile int     *)PV(0x0049E5C8u))
#define G_CENTER_Y      (*(const volatile int     *)PV(0x0049E5CCu))
#define G_MOUSE_X       (*(volatile DWORD         *)PV(0x0049E028u))
#define G_MOUSE_Y       (*(volatile DWORD         *)PV(0x0049E02Cu))
#define G_CURSOR_STATE  (*(volatile DWORD         *)PV(0x004AA540u))
#define G_PARKAN_CURSOR (*(const volatile HCURSOR *)PV(0x004A6B0Cu))
#define G_VRT_3D        (*(void *const volatile   *)PV(0x004AA494u))
#define G_FONT_HI       (*(void *const volatile   *)PV(0x0049E440u))
#define G_FONT_NORM     (*(void *const volatile   *)PV(0x004AA408u))
#define G_SHIELD_SPRITES ((void *const            *)PV(0x004A7A08u))
#define G_PLAYER_SPEED  (*(const volatile int     *)PV(0x00498180u))

#define S_SPEED_LABEL LSTR("\xD1\xEA\xEE\xF0\xEE\xF1\xF2\xFC", "Speed") /* Скорость / Speed */

#define ENERGY_MODE_COUNT 9
#define ENERGY_CENTER_IDX 8

/*
 * Пропорция колеса по требованию:
 *   BandW = OuterR - InnerR = 2 * InnerR = InnerD  =>  OuterR = 3 * InnerR.
 *   OuterD = 132 px, что соответствует размеру штатного кольца прицеливания.
 */
#define WHEEL_INNER_R 22
#define WHEEL_OUTER_R (WHEEL_INNER_R * 3)
#define WHEEL_ICON_R  (WHEEL_INNER_R * 2)
#define WHEEL_PI      3.14159265358979323846f

/* 9 утверждённых монохромных иконок 25x25 (бит x = 0..24 соответствует пикселю x). */
static const uint32_t k_wheel_icons[ENERGY_MODE_COUNT][25] = {
    { /* 0: Защита (NW, 180 px) */
        0x0000000u, 0x0000000u, 0x0000000u, 0x00FFFE0u, 0x01FFFF0u,
        0x01C0070u, 0x019FF30u, 0x01BEFB0u, 0x01BEFB0u, 0x01BC7B0u,
        0x01B01B0u, 0x01BC7B0u, 0x01BEFB0u, 0x009EF20u, 0x00CFE60u,
        0x0067CC0u, 0x0033980u, 0x0019300u, 0x000C600u, 0x0007C00u,
        0x0003800u, 0x0001000u, 0x0000000u, 0x0000000u, 0x0000000u
    },
    { /* 1: Бой (N, 191 px) */
        0x0000000u, 0x078003Cu, 0x07C007Cu, 0x07E00FCu, 0x03F01F8u,
        0x01F83F0u, 0x00FC7E0u, 0x007EFC0u, 0x003EF80u, 0x001C700u,
        0x000F600u, 0x000FA00u, 0x0007C00u, 0x0007E00u, 0x000E700u,
        0x019C398u, 0x01F81F8u, 0x00F81F0u, 0x01FC3F8u, 0x03CC33Cu,
        0x038001Cu, 0x030000Cu, 0x0000000u, 0x0000000u, 0x0000000u
    },
    { /* 2: Оружие (NE, 156 px) */
        0x0000000u, 0x0000000u, 0x0000000u, 0x0000000u, 0x0000000u,
        0x0000000u, 0x00003F0u, 0x0003FF8u, 0x0003FFCu, 0x03FFFFEu,
        0x1B0001Eu, 0x03FFFFEu, 0x0007FFEu, 0x0007FFCu, 0x0003FF8u,
        0x0000000u, 0x0003FF8u, 0x0007FFCu, 0x000FFFEu, 0x0000000u,
        0x0000000u, 0x0000000u, 0x0000000u, 0x0000000u, 0x0000000u
    },
    { /* 3: Полет (W, 232 px) */
        0x0000000u, 0x0003000u, 0x0007800u, 0x000FC00u, 0x000FC00u,
        0x001CE00u, 0x001CE00u, 0x003CF00u, 0x0038700u, 0x0038700u,
        0x0278790u, 0x02F87D0u, 0x07FCFF8u, 0x07FFFF8u, 0x07FFFF8u,
        0x0FFCFFCu, 0x0FF87FCu, 0x0E3CF1Cu, 0x0C1FE0Cu, 0x081FE04u,
        0x081FE04u, 0x003CF00u, 0x0038700u, 0x0030300u, 0x0000000u
    },
    { /* 4: Охота (E, 185 px) */
        0x0000000u, 0x0003800u, 0x0003800u, 0x001C700u, 0x007C7C0u,
        0x00FC7E0u, 0x01FC7F0u, 0x01C3870u, 0x0381038u, 0x0300018u,
        0x0300018u, 0x0F8383Eu, 0x0FC387Eu, 0x0F8383Eu, 0x0300018u,
        0x0300018u, 0x0381038u, 0x01C3870u, 0x01FC7F0u, 0x00FC7E0u,
        0x007C7C0u, 0x001C700u, 0x0003800u, 0x0003800u, 0x0000000u
    },
    { /* 5: Двигатель (SW, 173 px) */
        0x0000000u, 0x001FF00u, 0x003FF80u, 0x007FFC0u, 0x0000000u,
        0x003FF80u, 0x007FFC0u, 0x007FFC0u, 0x00FFFE0u, 0x01FFFF0u,
        0x0000000u, 0x008BA20u, 0x00DBB60u, 0x00FBBE0u, 0x00739C0u,
        0x00739C0u, 0x0023880u, 0x0023880u, 0x0003800u, 0x0003800u,
        0x0003800u, 0x0001000u, 0x0001000u, 0x0001000u, 0x0000000u
    },
    { /* 6: Погоня (S, 149 px) */
        0x0000000u, 0x01F01F0u, 0x03F01F8u, 0x070001Cu, 0x060100Cu,
        0x060380Cu, 0x0607C0Cu, 0x0003800u, 0x0001000u, 0x0000000u,
        0x0001000u, 0x0003800u, 0x0007C00u, 0x000FE00u, 0x001EF00u,
        0x003C780u, 0x00793C0u, 0x00F39E0u, 0x01E7CF0u, 0x038FE38u,
        0x001EF00u, 0x0038380u, 0x00600C0u, 0x0000000u, 0x0000000u
    },
    { /* 7: Радар (SE, 188 px) */
        0x00F0000u, 0x0100000u, 0x0270000u, 0x0480000u, 0x0930070u,
        0x0A40388u, 0x0A9C408u, 0x0A9C80Cu, 0x001C00Cu, 0x000600Cu,
        0x000300Eu, 0x0001C1Eu, 0x0010E3Eu, 0x002073Eu, 0x004077Cu,
        0x00402FCu, 0x00401FCu, 0x00803F8u, 0x0080FF4u, 0x0043FC8u,
        0x007FFB8u, 0x001FE38u, 0x00001F8u, 0x0000FFCu, 0x0001FFEu
    },
    { /* 8: Баланс (Center, 187 px) */
        0x0000000u, 0x0000000u, 0x0003800u, 0x0007C00u, 0x03FFFF8u,
        0x01FFFF0u, 0x0103810u, 0x0283828u, 0x0443844u, 0x0823882u,
        0x0FE38FEu, 0x0FE38FEu, 0x07C387Cu, 0x0383838u, 0x0003800u,
        0x0003800u, 0x0003800u, 0x0003800u, 0x0007C00u, 0x000FE00u,
        0x001FF00u, 0x007FFC0u, 0x00FFFE0u, 0x0000000u, 0x0000000u
    }
};

/* Центральные углы 8 внешних секторов (градусы по часовой стрелке от +X). */
static const float k_sector_angles_deg[8] = {
    -135.0f, /* 0: Защита (NW) */
     -90.0f, /* 1: Бой (N) */
     -45.0f, /* 2: Оружие (NE) */
     180.0f, /* 3: Полет (W) */
       0.0f, /* 4: Охота (E) */
     135.0f, /* 5: Двигатель (SW) */
      90.0f, /* 6: Погоня (S) */
      45.0f  /* 7: Радар (SE) */
};

/* Отображение индекса режима 0..7 в номер слота по часовой стрелке (-135 + slot*45). */
static const int k_mode_to_cw_slot[8] = {
    0, /* Защита    (-135) */
    1, /* Бой        (-90) */
    2, /* Оружие     (-45) */
    7, /* Полет      (180) */
    3, /* Охота        (0) */
    6, /* Двигатель (+135) */
    5, /* Погоня     (+90) */
    4  /* Радар      (+45) */
};

static DWORD g_reticle_cont_addr = 0;
static DWORD g_reticle_skip_addr = 0;
static DWORD g_reticle_vis_addr  = 0;

static volatile LONG g_wheel_active    = 0;
static volatile LONG g_reticle_cleared = 0;
static volatile LONG g_wheel_dirty     = 0;
static BOOL          g_reticle_hooked  = FALSE;
static BOOL          g_fs_hud_hooked   = FALSE;
static int           g_hovered         = ENERGY_CENTER_IDX;
static int           g_cursor_x        = 319;
static int           g_cursor_y        = 209;
static POINT         g_last_phys_pt    = { 0, 0 };
static BOOL          g_has_last_phys   = FALSE;

#define WHEEL_SPRITE_RAD  (WHEEL_OUTER_R + 2)
#define WHEEL_SPRITE_DIM  (WHEEL_SPRITE_RAD * 2 + 1)

/* Предзапечённые премультиплицированные A8R8G8B8-спрайты колеса для 9 состояний наведения. */
static DWORD g_wheel_sprites[ENERGY_MODE_COUNT][WHEEL_SPRITE_DIM * WHEEL_SPRITE_DIM];
static BOOL  g_wheel_sprite_baked[ENERGY_MODE_COUNT];

static __declspec(naked) void hook_reticle_check(void)
{
    __asm {
        cmp dword ptr [g_wheel_active], 0
        jne skip_reticle
        push eax
        mov eax, dword ptr [g_reticle_vis_addr]
        fld dword ptr [eax]
        pop eax
        jmp dword ptr [g_reticle_cont_addr]
    skip_reticle:
        mov dword ptr [g_reticle_cleared], 1
        jmp dword ptr [g_reticle_skip_addr]
    }
}

static __declspec(naked) void hook_reticle_check_fe(void)
{
    __asm {
        cmp dword ptr [g_wheel_active], 0
        jne skip_reticle_fe
        push eax
        mov eax, dword ptr [g_reticle_vis_addr]
        test dword ptr [eax], 7FFFFFFFh
        pop eax
        jmp dword ptr [g_reticle_cont_addr]
    skip_reticle_fe:
        mov dword ptr [g_reticle_cleared], 1
        jmp dword ptr [g_reticle_skip_addr]
    }
}

static void install_reticle_hook(void)
{
    if (g_reticle_hooked)
        return;

    g_reticle_cont_addr = (DWORD)PARKAN_ADDR_RETICLE_CONT;
    g_reticle_skip_addr = (DWORD)PARKAN_ADDR_RETICLE_SKIP;
    g_reticle_vis_addr  = (DWORD)PV(0x004AA470u);

    BYTE *p = (BYTE *)PARKAN_ADDR_RETICLE_CHECK;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;

    if (game_is_first_edition()) {
        /* test dword ptr ds:[G_RETICLE_VIS], 7FFFFFFFh (10 bytes: F7 05 <va> FF FF FF 7F) */
        if (p[0] != 0xF7u || p[1] != 0x05u ||
            *(const DWORD *)(p + 2) != g_reticle_vis_addr ||
            *(const DWORD *)(p + 6) != 0x7FFFFFFFu)
            return;

        DWORD old_prot = 0;
        if (VirtualProtect(p, 10, PAGE_EXECUTE_READWRITE, &old_prot)) {
            int32_t rel = (int32_t)((uintptr_t)hook_reticle_check_fe - ((uintptr_t)p + 5u));
            p[0] = 0xE9;
            memcpy(p + 1, &rel, sizeof(rel));
            memset(p + 5, 0x90, 5);
            VirtualProtect(p, 10, old_prot, &old_prot);
            FlushInstructionCache(GetCurrentProcess(), p, 10);
            g_reticle_hooked = TRUE;
        }
        return;
    }

    /* fld dword ptr ds:[G_RETICLE_VIS]; fcomp dword ptr ds:[...]; fnstsw ax; test ah, 40h */
    if (p[0] != 0xD9u || p[1] != 0x05u ||
        *(const DWORD *)(p + 2) != g_reticle_vis_addr ||
        p[6] != 0xD8u || p[7] != 0x1Du ||
        p[12] != 0xDFu || p[13] != 0xE0u ||
        p[14] != 0xF6u || p[15] != 0xC4u || p[16] != 0x40u)
        return;

    DWORD old_prot = 0;
    if (VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &old_prot)) {
        int32_t rel = (int32_t)((uintptr_t)hook_reticle_check - ((uintptr_t)p + 5u));
        p[0] = 0xE9;
        memcpy(p + 1, &rel, sizeof(rel));
        p[5] = 0x90;
        VirtualProtect(p, 6, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p, 6);
        g_reticle_hooked = TRUE;
    }
}

static int get_current_energy_mode(void)
{
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t ebase = PV(0x00498170u);
    if (!VirtualQuery((const void *)ebase, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return ENERGY_CENTER_IDX;

    int mask = 0;
    if (*(const volatile int *)PV(0x00498170u) > 0) mask |= 1; /* Защита */
    if (*(const volatile int *)PV(0x00498174u) > 0) mask |= 2; /* Оружие */
    if (*(const volatile int *)PV(0x00498178u) > 0) mask |= 4; /* Радар */
    if (*(const volatile int *)PV(0x0049817Cu) > 0) mask |= 8; /* Двигатель */

    switch (mask) {
    case 1:  return 0; /* Защита */
    case 3:  return 1; /* Бой */
    case 2:  return 2; /* Оружие */
    case 9:  return 3; /* Полет */
    case 6:  return 4; /* Охота */
    case 8:  return 5; /* Двигатель */
    case 12: return 6; /* Погоня */
    case 4:  return 7; /* Радар */
    case 15: return 8; /* Баланс */
    default: return 8;
    }
}

static void __cdecl hook_fs_hud_draw(void)
{
    ((void (__cdecl *)(void))PARKAN_ADDR_FS_HUD_FN)();

    void *vrt    = G_VRT_3D;
    void *f_norm = G_FONT_NORM;
    void *f_hi   = G_FONT_HI;
    if (!vrt || !f_norm || !f_hi)
        return;

    int max_shield_w = 72;
    void *spr9 = G_SHIELD_SPRITES[9];
    if (spr9) {
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery(spr9, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT) {
            DWORD w = *(const DWORD *)((const BYTE *)spr9 + 8u);
            if (w >= 32u && w <= 120u)
                max_shield_w = (int)w;
        }
    }

    int speed_x = 54 + max_shield_w + 2;
    if (speed_x > 158)
        speed_x = 158;

    typedef void (__stdcall *FnVrtTextOut)(void *vrt, void *font, const char *str, int len, int x, int y);
    FnVrtTextOut fn_text = (FnVrtTextOut)PARKAN_ADDR_VRT_TEXTOUT;
    const char *spd_lbl = S_SPEED_LABEL;
    fn_text(vrt, f_norm, spd_lbl, (int)strlen(spd_lbl), speed_x, 430);

    int spd = G_PLAYER_SPEED;
    if (spd < 0)
        spd = -spd;

    char spd_buf[16];
    const char *spd_str = spd_buf;
    if (spd > 30) {
        spd_str = (const char *)PV(0x004486A8u); /* АС / AS */
    } else {
        _snprintf_s(spd_buf, sizeof(spd_buf), _TRUNCATE, "%02d", spd);
    }
    fn_text(vrt, f_hi, spd_str, (int)strlen(spd_str), speed_x + 12, 450);
}

static BOOL patch_byte_pair(uintptr_t addr, BYTE exp0, BYTE exp1, BYTE rep0, BYTE rep1)
{
    BYTE *p = (BYTE *)addr;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;
    if (p[0] == rep0 && p[1] == rep1)
        return TRUE;
    if (p[0] != exp0 || p[1] != exp1)
        return FALSE;

    DWORD old_prot = 0;
    if (!VirtualProtect(p, 2, PAGE_EXECUTE_READWRITE, &old_prot))
        return FALSE;
    p[0] = rep0;
    p[1] = rep1;
    VirtualProtect(p, 2, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), p, 2);
    return TRUE;
}

static void install_fs_hud_hooks(void)
{
    if (g_fs_hud_hooked || game_is_first_edition())
        return;

    /* Сдвигаем блок Паркан (45->69) и спрайт щитов (30->54) вправо от иконки энергии */
    BOOL ok = TRUE;
    ok &= patch_byte_pair(PARKAN_ADDR_FS_PARKAN_X, 0x6Au, 0x2Du, 0x6Au, 0x45u);
    ok &= patch_byte_pair(PARKAN_ADDR_FS_SHIELD_X, 0x6Au, 0x1Eu, 0x6Au, 0x36u);

    BYTE *p_call = (BYTE *)PARKAN_ADDR_FS_HUD_CALL;
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery(p_call, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT) {
        int32_t rel = (int32_t)((uintptr_t)hook_fs_hud_draw - ((uintptr_t)p_call + 5u));
        if (p_call[0] == 0xE8 && memcmp(p_call + 1, &rel, sizeof(rel)) == 0) {
            /* already installed */
        } else if (game_verify_e8_call(p_call, PARKAN_ADDR_FS_HUD_FN)) {
            DWORD old_prot = 0;
            if (VirtualProtect(p_call, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
                p_call[0] = 0xE8;
                memcpy(p_call + 1, &rel, sizeof(rel));
                VirtualProtect(p_call, 5, old_prot, &old_prot);
                FlushInstructionCache(GetCurrentProcess(), p_call, 5);
            } else {
                ok = FALSE;
            }
        } else {
            ok = FALSE;
        }
    } else {
        ok = FALSE;
    }

    g_fs_hud_hooked = ok;
}

static void draw_fe_shield_bar(void *vrt, int x, int y, int shield_val)
{
    typedef void (__stdcall *FnVrtRect)(void *vrt, int color, int x0, int y0, int x1, int y1);
    FnVrtRect fn_rect = (FnVrtRect)0x0042613Au;

    int filled = shield_val / 4;
    if (filled < 0) filled = 0;
    if (filled > 10) filled = 10;

    int bw = 72;
    int bh = 14;
    BOOL diff = space_hires_begin_opaque_diff(vrt, x - 1, y - 1, x + bw + 1, y + bh + 1);
    fn_rect(vrt, 0x0F, x, y, x + bw - 1, y + bh - 1);
    fn_rect(vrt, 0x01, x + 1, y + 1, x + bw - 2, y + bh - 2);
    for (int i = 0; i < filled; ++i) {
        int sx0 = x + 3 + i * 7;
        int sx1 = sx0 + 4;
        int col = (filled <= 3) ? 0xAE : 0x32;
        fn_rect(vrt, col, sx0, y + 3, sx1, y + bh - 4);
    }
    if (diff)
        space_hires_end_opaque_diff(vrt, x - 1, y - 1, x + bw + 1, y + bh + 1);
}

void energy_wheel_draw_fe_fs_hud(void *vrt3d)
{
    if (!game_is_first_edition() || !vrt3d)
        return;

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((const void *)PV(0x0049E440u), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (!VirtualQuery((const void *)PV(0x004AA408u), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (!VirtualQuery((const void *)PV(0x00498180u), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (!VirtualQuery((const void *)PV(0x00498188u), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;

    void *f_norm = G_FONT_NORM;
    void *f_hi   = G_FONT_HI;
    if (!f_norm || !f_hi)
        return;

    typedef void (__stdcall *FnVrtTextOut)(void *vrt, void *font, const char *str, int len, int x, int y);
    FnVrtTextOut fn_text = (FnVrtTextOut)PARKAN_ADDR_VRT_TEXTOUT;

    /* "ПАРКАН" + полоса щита игрока + "СКОРОСТЬ" + значение скорости */
    static const char s_parkan[] = "\xCF\xC0\xD0\xCA\xC0\xCD";
    fn_text(vrt3d, f_norm, s_parkan, 6, 69, 430);
    draw_fe_shield_bar(vrt3d, 54, 452, *(const volatile int *)PV(0x00498188u));

    const char *spd_lbl = S_SPEED_LABEL;
    fn_text(vrt3d, f_norm, spd_lbl, (int)strlen(spd_lbl), 134, 430);

    int spd = G_PLAYER_SPEED;
    if (spd < 0)
        spd = -spd;
    char spd_buf[16];
    const char *spd_str = spd_buf;
    if (spd > 30) {
        spd_str = "\xC0\xD1"; /* АС */
    } else {
        _snprintf_s(spd_buf, sizeof(spd_buf), _TRUNCATE, "%02d", spd);
    }
    fn_text(vrt3d, f_hi, spd_str, (int)strlen(spd_str), 146, 450);

    if (VirtualQuery((const void *)PV(0x0049816Cu), &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT) {
        int tid = *(const volatile int *)PV(0x0049816Cu);
        if (tid >= 0 && tid < 145 &&
            VirtualQuery((const void *)PV(0x00486E4Cu), &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT) {
            const BYTE *obj = (const BYTE *)PV(0x00486E4Cu) + (size_t)tid * 0x10Cu;
            if (VirtualQuery(obj, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT && obj[0] != 0u) {
                int w = cockpit_16x9_get_surface_w();
                int rx = ((w > 640) ? w : 640) - 96;
                static const char s_target[] = "\xD6\xC5\xCB\xDC"; /* ЦЕЛЬ */
                fn_text(vrt3d, f_norm, s_target, 4, rx + 16, 430);
                draw_fe_shield_bar(vrt3d, rx, 452, *(const int *)(obj + 0x28u));
            }
        }
    }
}

static BOOL is_space_wheel_allowed(HWND hwnd)
{
    if (settings_menu_is_active())
        return FALSE;
    if (hwnd && IsIconic(hwnd))
        return FALSE;

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((const void *)PV(0x0044A7E8u), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;
    if (!VirtualQuery((const void *)PV(0x004AA470u), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;

    if (G_GAME_MODE != 1u || G_PAUSE_MENU != 0u || G_DEAD_FLAG != 0u || G_DIALOG_FLAG != 0u)
        return FALSE;
    if (G_RETICLE_VIS != 0.0f)
        return FALSE;
    return TRUE;
}

static void get_wheel_center(int *out_cx, int *out_cy)
{
    int cx = 319;
    int cy = 209;
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery((const void *)PV(0x0049E5C8u), &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT) {
        int gx = G_CENTER_X;
        int gy = G_CENTER_Y;
        if (gx >= 100 && gx <= 1020 && gy >= 100 && gy <= 380) {
            cx = gx;
            cy = gy;
        }
    }
    *out_cx = cx;
    *out_cy = cy;
}

static int hit_test_sector(int gx, int gy)
{
    int cx, cy;
    get_wheel_center(&cx, &cy);

    float dx = (float)(gx - cx);
    float dy = (float)(gy - cy);
    if (dx * dx + dy * dy <= (float)(WHEEL_INNER_R * WHEEL_INNER_R))
        return ENERGY_CENTER_IDX;

    float deg = atan2f(dy, dx) * (180.0f / WHEEL_PI);
    if (deg >= -157.5f && deg < -112.5f) return 0; /* Защита */
    if (deg >= -112.5f && deg <  -67.5f) return 1; /* Бой */
    if (deg >=  -67.5f && deg <  -22.5f) return 2; /* Оружие */
    if (deg >=  -22.5f && deg <   22.5f) return 4; /* Охота */
    if (deg >=   22.5f && deg <   67.5f) return 7; /* Радар */
    if (deg >=   67.5f && deg <  112.5f) return 6; /* Погоня */
    if (deg >=  112.5f && deg <  157.5f) return 5; /* Двигатель */
    return 3;                                      /* Полет */
}

static void sync_physical_cursor_snapshot(HWND hwnd)
{
    POINT pt;
    if (!GetCursorPos(&pt))
        return;
    if (!g_has_last_phys || pt.x != g_last_phys_pt.x || pt.y != g_last_phys_pt.y) {
        g_last_phys_pt = pt;
        g_has_last_phys = TRUE;
        int ugx = 0, ugy = 0;
        if (cursor_fix_get_game_pos_unclamped(hwnd, &ugx, &ugy)) {
            g_cursor_x = ugx;
            g_cursor_y = ugy;
            g_hovered = hit_test_sector(ugx, ugy);
        }
    }
}

void energy_wheel_init(void)
{
    install_reticle_hook();
    install_fs_hud_hooks();
}

BOOL energy_wheel_is_active(void)
{
    return (g_wheel_active != 0);
}

void energy_wheel_open(HWND hwnd)
{
    install_reticle_hook();
    if (!is_space_wheel_allowed(hwnd))
        return;

    int cx, cy;
    get_wheel_center(&cx, &cy);

    g_cursor_x = cx;
    g_cursor_y = cy;
    g_hovered = ENERGY_CENTER_IDX;
    InterlockedExchange(&g_reticle_cleared, 0);
    InterlockedExchange(&g_wheel_active, 1);
    InterlockedExchange(&g_wheel_dirty, 1);

    G_MOUSE_X = (DWORD)cx;
    G_MOUSE_Y = (DWORD)cy;
    G_CURSOR_STATE = 0u;
    if (G_PARKAN_CURSOR)
        SetCursor(G_PARKAN_CURSOR);

    cursor_fix_set_game_pos(cx, cy);
    g_has_last_phys = GetCursorPos(&g_last_phys_pt);
}

void energy_wheel_on_mouse_move(int gx, int gy)
{
    if (!g_wheel_active)
        return;

    g_cursor_x = gx;
    g_cursor_y = gy;
    int next = hit_test_sector(gx, gy);
    g_has_last_phys = GetCursorPos(&g_last_phys_pt);

    if (next != g_hovered) {
        g_hovered = next;
        InterlockedExchange(&g_wheel_dirty, 1);
    }
}

void energy_wheel_commit_and_close(HWND hwnd)
{
    if (!g_wheel_active)
        return;

    sync_physical_cursor_snapshot(hwnd);
    int selected = g_hovered;

    InterlockedExchange(&g_wheel_active, 0);
    InterlockedExchange(&g_reticle_cleared, 0);
    InterlockedExchange(&g_wheel_dirty, 1);
    g_has_last_phys = FALSE;

    controls_apply_energy_mode(hwnd, selected);
}

void energy_wheel_cancel(void)
{
    InterlockedExchange(&g_wheel_active, 0);
    InterlockedExchange(&g_reticle_cleared, 0);
    InterlockedExchange(&g_wheel_dirty, 1);
    g_has_last_phys = FALSE;
}

BOOL energy_wheel_consume_dirty(void)
{
    return (InterlockedExchange(&g_wheel_dirty, 0) != 0);
}

void energy_wheel_mark_dirty(void)
{
    InterlockedExchange(&g_wheel_dirty, 1);
}

static __inline float clamp01(float v)
{
    if (v <= 0.0f) return 0.0f;
    if (v >= 1.0f) return 1.0f;
    return v;
}

static __inline float wrap_pi(float a)
{
    while (a >  WHEEL_PI) a -= 2.0f * WHEEL_PI;
    while (a < -WHEEL_PI) a += 2.0f * WHEEL_PI;
    return a;
}

static __inline void blend_bgra(DWORD *px, uint8_t r, uint8_t g, uint8_t b, float a)
{
    if (a <= 0.0f)
        return;
    if (a >= 0.999f) {
        *px = 0xFF000000u | ((DWORD)r << 16) | ((DWORD)g << 8) | (DWORD)b;
        return;
    }
    DWORD p = *px;
    float pr = (float)((p >> 16) & 0xFFu);
    float pg = (float)((p >> 8)  & 0xFFu);
    float pb = (float)(p         & 0xFFu);
    DWORD nr = (DWORD)(pr + ((float)r - pr) * a + 0.5f);
    DWORD ng = (DWORD)(pg + ((float)g - pg) * a + 0.5f);
    DWORD nb = (DWORD)(pb + ((float)b - pb) * a + 0.5f);
    *px = 0xFF000000u | (nr << 16) | (ng << 8) | nb;
}

static void blit_icon_25x25(DWORD *bgra, int stride, int width, int height,
                            int ox, int oy, int icon_idx, DWORD color)
{
    const uint32_t *rows = k_wheel_icons[icon_idx];
    for (int y = 0; y < 25; ++y) {
        int sy = oy + y;
        if (sy < 0 || sy >= height)
            continue;
        uint32_t mask = rows[y];
        if (!mask)
            continue;
        DWORD *dst_row = bgra + sy * stride;
        for (int x = 0; x < 25; ++x) {
            if ((mask & (1u << x)) == 0u)
                continue;
            int sx = ox + x;
            if (sx >= 0 && sx < width)
                dst_row[sx] = color;
        }
    }
}

static void render_fs_energy_icon(DWORD *bgra, DWORD width, DWORD height)
{
    if (!bgra || (width != 640u && width != 856u && width != 1120u) || height != 480u)
        return;

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((const void *)PV(0x0044A7E8u), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (!VirtualQuery((const void *)PV(0x004AA484u), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;

    if (G_GAME_MODE != 1u || G_DEAD_FLAG != 0u || G_PAUSE_MENU != 0u ||
        G_DIALOG_FLAG != 0u || G_FULLSCREEN_3D == 0u || G_TRANS_STATE2 != 0u)
        return;

    const int cx = 26;
    const int cy = 455;
    const int r_lim = 17;
    for (int py = cy - r_lim; py <= cy + r_lim; ++py) {
        if (py < 0 || py >= (int)height)
            continue;
        float dy = (float)(py - cy);
        DWORD *row = bgra + py * (int)width;
        for (int px = cx - r_lim; px <= cx + r_lim; ++px) {
            if (px < 0 || px >= (int)width)
                continue;
            float dx = (float)(px - cx);
            float r = sqrtf(dx * dx + dy * dy);
            if (r > 16.5f)
                continue;
            float disc_cov = clamp01(16.0f - r);
            if (disc_cov > 0.0f)
                blend_bgra(&row[px], 16, 8, 15, 0.75f * disc_cov);
            float ring_cov = clamp01(1.1f - fabsf(r - 15.5f));
            if (ring_cov > 0.0f)
                blend_bgra(&row[px], 33, 188, 33, ring_cov);
        }
    }

    int mode = get_current_energy_mode();
    blit_icon_25x25(bgra, (int)width, (int)width, (int)height, cx - 12, cy - 12, mode, 0xFF28D828u);
}

static __inline void over_premul_f(float *pr, float *pg, float *pb, float *pa,
                                   float sr, float sg, float sb, float sa)
{
    if (sa <= 0.0f)
        return;
    if (sa >= 0.999f) {
        *pr = sr;
        *pg = sg;
        *pb = sb;
        *pa = 1.0f;
        return;
    }
    float inv = 1.0f - sa;
    *pr = sr * sa + (*pr) * inv;
    *pg = sg * sa + (*pg) * inv;
    *pb = sb * sa + (*pb) * inv;
    *pa = sa + (*pa) * inv;
}

static void bake_wheel_sprite(int hovered)
{
    if (hovered < 0 || hovered >= ENERGY_MODE_COUNT)
        hovered = ENERGY_CENTER_IDX;
    if (g_wheel_sprite_baked[hovered])
        return;

    DWORD *dst = g_wheel_sprites[hovered];
    memset(dst, 0, sizeof(g_wheel_sprites[hovered]));

    float spoke_ux[8], spoke_uy[8];
    for (int k = 0; k < 8; ++k) {
        float rad = (-157.5f + (float)k * 45.0f) * (WHEEL_PI / 180.0f);
        spoke_ux[k] = cosf(rad);
        spoke_uy[k] = sinf(rad);
    }

    int hi_slot = (hovered >= 0 && hovered < 8) ? k_mode_to_cw_slot[hovered] : -1;
    int hi_spoke_a = (hi_slot >= 0) ? hi_slot : -1;
    int hi_spoke_b = (hi_slot >= 0) ? ((hi_slot + 1) & 7) : -1;
    float hi_angle = (hi_slot >= 0) ? (k_sector_angles_deg[hovered] * (WHEEL_PI / 180.0f)) : 0.0f;
    const float half_wedge = WHEEL_PI / 8.0f;

    const int dim = WHEEL_SPRITE_DIM;
    const int rad_c = WHEEL_SPRITE_RAD;

    for (int sy = 0; sy < dim; ++sy) {
        float dy = (float)(sy - rad_c);
        DWORD *row = dst + sy * dim;
        for (int sx = 0; sx < dim; ++sx) {
            float dx = (float)(sx - rad_c);
            float r = sqrtf(dx * dx + dy * dy);
            if (r > (float)WHEEL_OUTER_R + 1.5f)
                continue;

            float disc_cov = clamp01((float)WHEEL_OUTER_R + 0.5f - r);
            float hub_cov  = clamp01((float)WHEEL_INNER_R + 0.5f - r);
            float band_cov = clamp01(disc_cov - hub_cov);

            float pr = 0.0f, pg = 0.0f, pb = 0.0f, pa = 0.0f;

            /* Тёмно-сливовый фон (#10080F) + зелёная/жёлтая заливка секторов */
            if (disc_cov > 0.0f)
                over_premul_f(&pr, &pg, &pb, &pa, 16.0f, 8.0f, 15.0f, 0.82f * disc_cov);

            float hi_ang_cov = 0.0f;
            if (hi_slot >= 0) {
                float da = fabsf(wrap_pi(atan2f(dy, dx) - hi_angle));
                hi_ang_cov = clamp01((half_wedge - da) * r + 0.5f);
            }

            if (band_cov > 0.0f) {
                float hi_w = hi_ang_cov * band_cov;
                float norm_w = band_cov - hi_w;
                if (norm_w > 0.0f)
                    over_premul_f(&pr, &pg, &pb, &pa, 33.0f, 188.0f, 33.0f, norm_w * (28.0f / 255.0f));
                if (hi_w > 0.0f)
                    over_premul_f(&pr, &pg, &pb, &pa, 255.0f, 196.0f, 0.0f, hi_w * (105.0f / 255.0f));
            }

            if (hovered == ENERGY_CENTER_IDX && hub_cov > 0.0f)
                over_premul_f(&pr, &pg, &pb, &pa, 255.0f, 196.0f, 0.0f, hub_cov * (105.0f / 255.0f));

            /* Разделительные спицы (#40263B) и выделение спиц активного сектора (#FFC400) */
            float r_seg = clamp01(r - (float)WHEEL_INNER_R + 0.5f) *
                          clamp01((float)WHEEL_OUTER_R + 0.5f - r);
            if (r_seg > 0.0f) {
                for (int k = 0; k < 8; ++k) {
                    if (k == hi_spoke_a || k == hi_spoke_b)
                        continue;
                    float t = dx * spoke_ux[k] + dy * spoke_uy[k];
                    if (t > 0.0f) {
                        float perp = fabsf(-dx * spoke_uy[k] + dy * spoke_ux[k]);
                        float scov = clamp01(0.95f - perp) * r_seg;
                        if (scov > 0.0f)
                            over_premul_f(&pr, &pg, &pb, &pa, 64.0f, 38.0f, 59.0f, scov);
                    }
                }
                if (hi_slot >= 0) {
                    int hi_pair[2] = { hi_spoke_a, hi_spoke_b };
                    for (int p = 0; p < 2; ++p) {
                        int k = hi_pair[p];
                        float t = dx * spoke_ux[k] + dy * spoke_uy[k];
                        if (t > 0.0f) {
                            float perp = fabsf(-dx * spoke_uy[k] + dy * spoke_ux[k]);
                            float scov = clamp01(1.15f - perp) * r_seg;
                            if (scov > 0.0f)
                                over_premul_f(&pr, &pg, &pb, &pa, 255.0f, 196.0f, 0.0f, scov);
                        }
                    }
                }
            }

            /* Контуры внешнего (#5A3952) и внутреннего кольца + жёлтая дуга выбора */
            float outer_ring = clamp01(1.05f - fabsf(r - (float)WHEEL_OUTER_R));
            if (outer_ring > 0.0f)
                over_premul_f(&pr, &pg, &pb, &pa, 90.0f, 57.0f, 82.0f, outer_ring);
            if (hi_ang_cov > 0.0f) {
                float hi_outer = clamp01(1.30f - fabsf(r - (float)WHEEL_OUTER_R)) * hi_ang_cov;
                if (hi_outer > 0.0f)
                    over_premul_f(&pr, &pg, &pb, &pa, 255.0f, 196.0f, 0.0f, hi_outer);
            }

            float inner_ring = clamp01(1.05f - fabsf(r - (float)WHEEL_INNER_R));
            if (inner_ring > 0.0f)
                over_premul_f(&pr, &pg, &pb, &pa, 90.0f, 57.0f, 82.0f, inner_ring);
            if (hovered == ENERGY_CENTER_IDX) {
                float hi_inner = clamp01(1.30f - fabsf(r - (float)WHEEL_INNER_R));
                if (hi_inner > 0.0f)
                    over_premul_f(&pr, &pg, &pb, &pa, 255.0f, 196.0f, 0.0f, hi_inner);
            } else if (hi_ang_cov > 0.0f) {
                float hi_inner = clamp01(1.20f - fabsf(r - (float)WHEEL_INNER_R)) * hi_ang_cov;
                if (hi_inner > 0.0f)
                    over_premul_f(&pr, &pg, &pb, &pa, 255.0f, 196.0f, 0.0f, hi_inner);
            }

            if (pa > 0.0f) {
                DWORD ia = (DWORD)(pa * 255.0f + 0.5f);
                if (ia > 255u) ia = 255u;
                DWORD ir = (DWORD)(pr + 0.5f);
                DWORD ig = (DWORD)(pg + 0.5f);
                DWORD ib = (DWORD)(pb + 0.5f);
                if (ir > ia) ir = ia;
                if (ig > ia) ig = ia;
                if (ib > ia) ib = ia;
                row[sx] = (ia << 24) | (ir << 16) | (ig << 8) | ib;
            }
        }
    }

    /* Отрисовка 9 иконок поверх кольца (непрозрачные, A=255) */
    for (int i = 0; i < 8; ++i) {
        float rad = k_sector_angles_deg[i] * (WHEEL_PI / 180.0f);
        int ix = rad_c + (int)lroundf((float)WHEEL_ICON_R * cosf(rad)) - 12;
        int iy = rad_c + (int)lroundf((float)WHEEL_ICON_R * sinf(rad)) - 12;
        DWORD col = (i == hovered) ? 0xFFFFC400u : 0xFF21BC21u;
        blit_icon_25x25(dst, dim, dim, dim, ix, iy, i, col);
    }
    {
        DWORD col = (hovered == ENERGY_CENTER_IDX) ? 0xFFFFC400u : 0xFF21BC21u;
        blit_icon_25x25(dst, dim, dim, dim,
                        rad_c - 12, rad_c - 12, ENERGY_CENTER_IDX, col);
    }

    g_wheel_sprite_baked[hovered] = TRUE;
}

const DWORD *energy_wheel_get_overlay_sprite(HWND hwnd, int *out_cx, int *out_cy,
                                             int *out_dim, int *out_hovered)
{
    if (!g_wheel_active)
        return NULL;

    if (!is_space_wheel_allowed(hwnd)) {
        energy_wheel_cancel();
        return NULL;
    }

    sync_physical_cursor_snapshot(hwnd);

    int cx, cy;
    get_wheel_center(&cx, &cy);
    int hovered = g_hovered;
    if (hovered < 0 || hovered >= ENERGY_MODE_COUNT)
        hovered = ENERGY_CENTER_IDX;

    bake_wheel_sprite(hovered);

    if (out_cx) *out_cx = cx;
    if (out_cy) *out_cy = cy;
    if (out_dim) *out_dim = WHEEL_SPRITE_DIM;
    if (out_hovered) *out_hovered = hovered;
    return g_wheel_sprites[hovered];
}

void energy_wheel_render_fs_icon(DWORD *bgra, DWORD width, DWORD height)
{
    render_fs_energy_icon(bgra, width, height);
}

void energy_wheel_render_wheel_cpu(DWORD *bgra, DWORD width, DWORD height, HWND hwnd)
{
    if (!g_wheel_active || !bgra || (width != 640u && width != 856u && width != 1120u) || height != 480u)
        return;

    int cx = 0, cy = 0, dim = 0, hovered = 0;
    const DWORD *spr = energy_wheel_get_overlay_sprite(hwnd, &cx, &cy, &dim, &hovered);
    if (!spr || dim <= 0)
        return;

    int rad_c = dim / 2;
    int ox = cx - rad_c;
    int oy = cy - rad_c;

    for (int sy = 0; sy < dim; ++sy) {
        int py = oy + sy;
        if (py < 0 || py >= (int)height)
            continue;
        const DWORD *srow = spr + sy * dim;
        DWORD *drow = bgra + py * (int)width;
        for (int sx = 0; sx < dim; ++sx) {
            DWORD sp = srow[sx];
            DWORD sa = sp >> 24;
            if (sa == 0u)
                continue;
            int px = ox + sx;
            if (px < 0 || px >= (int)width)
                continue;
            if (sa == 255u) {
                drow[px] = sp;
            } else {
                DWORD inv = 255u - sa;
                DWORD dp = drow[px];
                DWORD dr = ((sp >> 16) & 0xFFu) + ((((dp >> 16) & 0xFFu) * inv + 127u) / 255u);
                DWORD dg = ((sp >> 8)  & 0xFFu) + ((((dp >> 8)  & 0xFFu) * inv + 127u) / 255u);
                DWORD db = (sp         & 0xFFu) + (((dp         & 0xFFu) * inv + 127u) / 255u);
                if (dr > 255u) dr = 255u;
                if (dg > 255u) dg = 255u;
                if (db > 255u) db = 255u;
                drow[px] = 0xFF000000u | (dr << 16) | (dg << 8) | db;
            }
        }
    }
}

void energy_wheel_render(DWORD *bgra, DWORD width, DWORD height, HWND hwnd)
{
    energy_wheel_render_fs_icon(bgra, width, height);
    energy_wheel_render_wheel_cpu(bgra, width, height, hwnd);
}
