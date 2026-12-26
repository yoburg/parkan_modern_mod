/*
 * Геймплейные и аудио-исправления PARKAN.EXE:
 * 1. Встреча с торговым транспортом сбрасывает автопилот в первый раз, но при
 *    повторном включении автопилота игрок может сразу улететь, не дожидаясь,
 *    пока этот транспорт выйдет за пределы радара (после выхода с радара или
 *    смены системы флаг сбрасывается).
 * 2. Ускоренный набор щитов и зарядка оружия во время ускоренного автопилота
 *    (также ограничивается старый длинный таймер восстановления после перераспределения энергии).
 * 3. Блокировка запуска фоновой CD-музыки (MCI_Play), пока активна боевая музыка в космосе.
 * 4. Отображение в терминалах планет поэтапного количества механозародышей и
 *    следующего картриджа для развития шахты/завода.
 * 5. Защита переходов нижних МФД-панелей космоса (DrawMfdPanel 0x004098A0):
 *    всегда сбрасываем частичное отсечение (vrtSetClipRect) на границах вызова,
 *    сбрасываем anim_step при прерывании перехода (атака пиратов, вылет с планеты, F1-F6)
 *    и восстанавливаем полную перерисовку при оборванном переходе state==2.
 * 6. Независимая работа половин МФД при открытом 2-экранном блоке (карта + инфо):
 *    отключаем принудительный сброс экрана 7 (инфо звезды) в 0 при открытии
 *    1-экранного блока (инвентарь, связь, статус, цель, главный экран) на половине карты.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "gameplay_fixes.h"
#include "cockpit_16x9.h"
#include "walk3d_16x9.h"
#include "game_ver.h"

#define MAX_SPACE_SHIPS 145

static BOOL  g_installed = FALSE;
static int   g_ap_shield_acc = 0;
static int   g_ap_weapon_acc = 0;
static BYTE  g_trade_dismissed[MAX_SPACE_SHIPS];
static DWORD g_trade_dismissed_star = 0xFFFFFFFFu;

typedef void (__cdecl *FnVoid)(void);
typedef void (__cdecl *FnHudRefresh)(int section);
typedef void (__cdecl *FnMciPlay)(HWND hwnd, int track);
typedef void (__cdecl *FnShipHail)(int ship_idx, int arg2);
typedef int  (__cdecl   *FnPlanetDev)(int obj_idx, int planet_idx, DWORD cur_time);
typedef void (__cdecl   *FnDrawMfdPanel)(int panel, int dx_step, int dy_step);
typedef void (__stdcall *FnVrtSetClipRect)(void *vrt, int x0, int y0, int x1, int y1);

static FnMciPlay        g_orig_mci_play       = NULL;
static FnDrawMfdPanel   g_orig_draw_mfd_panel = NULL;
static FnVrtSetClipRect g_fn_vrt_set_clip     = NULL;
static BOOL             g_mfd_seen[2]         = { FALSE, FALSE };
static int              g_mfd_last_state[2]   = { 0, 0 };
static int              g_mfd_last_screen[2]  = { -1, -1 };

static BOOL is_committed_bytes(const void *ptr, size_t len)
{
    if (!ptr || len == 0)
        return FALSE;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(ptr, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;
    if ((uintptr_t)ptr + len > (uintptr_t)mbi.BaseAddress + mbi.RegionSize)
        return FALSE;
    return TRUE;
}

static void sync_trade_dismissed_star(void)
{
    DWORD cur_star = *(const volatile DWORD *)PV(0x0049D998u);
    if (cur_star != g_trade_dismissed_star) {
        ZeroMemory(g_trade_dismissed, sizeof(g_trade_dismissed));
        g_trade_dismissed_star = cur_star;
    }
}

static void cleanup_trade_dismissed_radar(void)
{
    sync_trade_dismissed_star();
    int radar_r = *(const volatile int *)PV(0x004A795Cu);
    const BYTE *ship_base = (const BYTE *)PV(0x00486E4Cu);
    for (int i = 0; i < MAX_SPACE_SHIPS; ++i) {
        if (!g_trade_dismissed[i])
            continue;
        const BYTE *ship = ship_base + (size_t)i * 0x10Cu;
        BYTE stype = ship[1];
        float sdist = 0.0f;
        memcpy(&sdist, ship + 0x40, sizeof(sdist));
        if (stype != 2u || sdist >= (float)radar_r)
            g_trade_dismissed[i] = 0;
    }
}

static void __cdecl hook_autopilot_ship_hail(int ship_idx, int arg2)
{
    sync_trade_dismissed_star();
    if (ship_idx >= 0 && ship_idx < MAX_SPACE_SHIPS && g_trade_dismissed[ship_idx] != 0) {
        /* Повторное включение автопилота рядом с тем же транспортом: ставим нейтральный статус радио */
        *(int *)PV(0x0049DB90u) = 5;
        return;
    }

    ((FnShipHail)PV(0x004121E0u))(ship_idx, arg2);

    if (ship_idx >= 0 && ship_idx < MAX_SPACE_SHIPS &&
        *(const volatile int *)PV(0x0049DB90u) == 1) {
        /* Первая встреча с торговым транспортом: позволяем сбросить автопилот один раз */
        g_trade_dismissed[ship_idx] = 1;
    }
}

static void install_autopilot_trade_fix(void)
{
    BYTE *p_call = (BYTE *)PV(0x004328CFu);
    uintptr_t fn_hail = PV(0x004121E0u);

    if (!is_committed_bytes(p_call, 5u) || !game_verify_e8_call(p_call, fn_hail))
        return;

    DWORD old_prot = 0;
    if (!VirtualProtect(p_call, 5u, PAGE_EXECUTE_READWRITE, &old_prot))
        return;

    int32_t rel = (int32_t)((uintptr_t)hook_autopilot_ship_hail - ((uintptr_t)p_call + 5u));
    memcpy(p_call + 1, &rel, sizeof(rel));
    VirtualProtect(p_call, 5u, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), p_call, 5u);
}

static void __cdecl hook_space_regen_tick(void)
{
    ((FnVoid)PV(0x00433CC0u))();
    cleanup_trade_dismissed_radar();

    BYTE  ap    = *(const volatile BYTE  *)PV(0x0049E420u);
    DWORD tdiv  = *(const volatile DWORD *)PV(0x0044AD80u);
    DWORD tstep = *(const volatile DWORD *)PV(0x0044AD84u);
    if (ap == 0 || tdiv != 1u || tstep <= 1u) {
        g_ap_shield_acc = 0;
        g_ap_weapon_acc = 0;
        return;
    }

    DWORD cur_tick  = *(const volatile DWORD *)PV(0x0049D994u);
    BOOL  hud_dirty = FALSE;

    /* Ускоренная зарядка оружия (20x относительно базовой скорости wep_en / 160 ед./тик) */
    int  wep_en = *(const volatile int *)PV(0x00498174u);
    int *p_wep  = (int *)PV(0x004A6144u);
    if (wep_en <= 0 || *p_wep >= wep_en) {
        g_ap_weapon_acc = 0;
    } else {
        DWORD  wep_delay  = *(const volatile DWORD *)PV(0x0049DBB0u);
        DWORD *p_wep_next = (DWORD *)PV(0x004AA4E0u);
        if (*p_wep_next > cur_tick + wep_delay)
            *p_wep_next = cur_tick + wep_delay;

        g_ap_weapon_acc += wep_en * 20;
        int w_added = 0;
        while (g_ap_weapon_acc >= 160 && *p_wep < wep_en) {
            g_ap_weapon_acc -= 160;
            (*p_wep)++;
            w_added++;
        }
        if (w_added > 0) {
            *p_wep_next = cur_tick + wep_delay;
            hud_dirty = TRUE;
        }
    }

    /* Ускоренный набор щитов (20x относительно базовой скорости sh_en / 800 ед./тик) */
    int  sh_sys = *(const volatile int *)PV(0x0049818Cu);
    int  sh_en  = *(const volatile int *)PV(0x00498170u);
    int *p_sh   = (int *)PV(0x00498188u);
    int  sh_max = *(const volatile int *)PV(0x0049DF60u);
    if (sh_sys <= 3 || sh_en <= 0 || *p_sh >= sh_max) {
        g_ap_shield_acc = 0;
    } else {
        DWORD  delay  = *(const volatile DWORD *)PV(0x0049DBACu);
        DWORD *p_next = (DWORD *)PV(0x004AA4CCu);
        if (*p_next > cur_tick + delay)
            *p_next = cur_tick + delay;

        g_ap_shield_acc += sh_en * 20;
        int added = 0;
        while (g_ap_shield_acc >= 800 && *p_sh < sh_max) {
            g_ap_shield_acc -= 800;
            (*p_sh)++;
            added++;
        }
        if (added > 0) {
            *p_next = cur_tick + delay;
            ((FnHudRefresh)PV(0x00433310u))(4);
            hud_dirty = TRUE;
        }
    }

    if (hud_dirty) {
        DWORD *p_dirty = (DWORD *)PV(0x004A660Cu);
        if (*p_dirty == 0u)
            *p_dirty = 1u;
    }
}

static void install_autopilot_shield_boost(void)
{
    BYTE *p_call = (BYTE *)PV(0x004264EDu);
    uintptr_t fn_regen = PV(0x00433CC0u);

    if (!is_committed_bytes(p_call, 5u) || !game_verify_e8_call(p_call, fn_regen))
        return;

    DWORD old_prot = 0;
    if (!VirtualProtect(p_call, 5u, PAGE_EXECUTE_READWRITE, &old_prot))
        return;

    int32_t rel = (int32_t)((uintptr_t)hook_space_regen_tick - ((uintptr_t)p_call + 5u));
    memcpy(p_call + 1, &rel, sizeof(rel));
    VirtualProtect(p_call, 5u, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), p_call, 5u);
}

static void __cdecl hook_parkan_mci_play(HWND hwnd, int track)
{
    const volatile DWORD *p_combat = (const volatile DWORD *)PV(0x004AA460u);
    if (is_committed_bytes((const void *)p_combat, sizeof(DWORD)) && *p_combat != 0u)
        return;
    if (g_orig_mci_play)
        g_orig_mci_play(hwnd, track);
}

static void install_mci_combat_guard(void)
{
    BYTE *p_mci = (BYTE *)PV(0x0041EF10u);
    BOOL is_fe = game_is_first_edition();
    static const BYTE exp_std[6] = { 0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x08 };
    static const BYTE exp_fe[8]  = { 0x8B, 0x44, 0x24, 0x04, 0x8B, 0x4C, 0x24, 0x08 };
    const BYTE *expected = is_fe ? exp_fe : exp_std;
    size_t stolen_len = is_fe ? sizeof(exp_fe) : sizeof(exp_std);

    if (!is_committed_bytes(p_mci, stolen_len) || memcmp(p_mci, expected, stolen_len) != 0)
        return;

    BYTE *tramp = (BYTE *)VirtualAlloc(NULL, 32u, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp)
        return;

    memcpy(tramp, p_mci, stolen_len);
    tramp[stolen_len] = 0xE9u;
    int32_t back_rel = (int32_t)((uintptr_t)(p_mci + stolen_len) - ((uintptr_t)tramp + stolen_len + 5u));
    memcpy(tramp + stolen_len + 1u, &back_rel, sizeof(back_rel));
    FlushInstructionCache(GetCurrentProcess(), tramp, stolen_len + 5u);
    g_orig_mci_play = (FnMciPlay)(void *)tramp;

    DWORD old_prot = 0;
    if (!VirtualProtect(p_mci, stolen_len, PAGE_EXECUTE_READWRITE, &old_prot))
        return;

    p_mci[0] = 0xE9u;
    int32_t jmp_rel = (int32_t)((uintptr_t)hook_parkan_mci_play - ((uintptr_t)p_mci + 5u));
    memcpy(p_mci + 1, &jmp_rel, sizeof(jmp_rel));
    if (stolen_len > 5u)
        memset(p_mci + 5, 0x90, stolen_len - 5u);
    VirtualProtect(p_mci, stolen_len, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), p_mci, stolen_len);
}

typedef void *(__cdecl *FnW3dMalloc)(size_t sz);
typedef void  (__cdecl *FnW3dFree)(void *ptr);

typedef struct {
    DWORD rva_mission_ptr;
    DWORD rva_term_text_ptr;
    DWORD rva_term_text_page;
    DWORD rva_term_text_lines;
    DWORD rva_term_text_offset;
    DWORD rva_term_text_len;
    DWORD rva_term_type;
    DWORD rva_fn_malloc;
    DWORD rva_fn_free;
} W3dTermTextLayout;

static const W3dTermTextLayout k_term_lay_dec97 = {
    0x04C608u, 0x04B954u, 0x04B958u, 0x0483B0u, 0x048B90u, 0x04BC98u, 0x0607C0u, 0x02DB70u, 0x02D960u
};
static const W3dTermTextLayout k_term_lay_nov97 = {
    0x04D470u, 0x04B974u, 0x04B9F8u, 0x0483D0u, 0x048BB0u, 0x04CAE0u, 0x062FC8u, 0x02E410u, 0x02E200u
};
static const W3dTermTextLayout k_term_lay_jul97 = {
    0x04DF90u, 0x04C564u, 0x04C5E8u, 0x048FC0u, 0x0497A0u, 0x04D604u, 0x0636B0u, 0x0308B0u, 0x0306A0u
};

static BOOL g_planet_term_valid       = FALSE;
static int  g_planet_term_idx         = -1;
static BOOL g_planet_term_has_mine    = FALSE;
static BOOL g_planet_term_has_plant   = FALSE;
static char g_planet_term_mine_str[96];
static char g_planet_term_plant_str[96];
static BOOL g_planet_term_wh_init     = FALSE;
static int  g_planet_term_last_wh[7];
static void *g_planet_term_last_tptr  = NULL;

static void format_planet_dev_strings(int planet_idx,
                                      int mine_rob, int plant_rob,
                                      BOOL has_geo, BOOL has_tech,
                                      BOOL has_eng, BOOL has_sci,
                                      char *out_mine, size_t mine_cap,
                                      char *out_plant, size_t plant_cap)
{
    if (out_mine && mine_cap > 0)
        out_mine[0] = '\0';
    if (out_plant && plant_cap > 0)
        out_plant[0] = '\0';
    if (planet_idx < 0)
        return;

    const BYTE *p = (const BYTE *)PV(0x0047A240u) + (size_t)planet_idx * 0x44u;
    if (!is_committed_bytes(p, 0x44u))
        return;

    int has_org   = (int)(signed char)p[0x02];
    int mine_lvl  = (int)(signed char)p[0x27];
    int plant_lvl = (int)(signed char)p[0x29];

    const char *mine_ref   = (const char *)PV(0x00448C0Cu);
    const char *mine_geo   = (const char *)PV(0x00448C2Cu);
    const char *mine_done  = (const char *)PV(0x00448BF0u);
    const char *plant_ref  = (const char *)PV(0x00448AE8u);
    const char *plant_sci  = (const char *)PV(0x00448B0Cu);
    const char *plant_eng  = (const char *)PV(0x00448B30u);
    const char *plant_tec  = (const char *)PV(0x00448B54u);
    const char *plant_done = (const char *)PV(0x00448ACCu);

    if (out_mine && mine_cap > 0 && is_committed_bytes(mine_ref, 16u)) {
        int mine_max = (has_org > 0 && plant_lvl <= 0) ? 12 : 10;
        if (mine_lvl >= 5 && mine_rob >= mine_max) {
            if (is_committed_bytes(mine_done, 12u))
                _snprintf_s(out_mine, mine_cap, _TRUNCATE, "%s", mine_done);
        } else if (mine_lvl < 2 && !has_geo) {
            int mine_need = 2 - mine_rob;
            if (mine_need > 0) {
                _snprintf_s(out_mine, mine_cap, _TRUNCATE, "%s (%d) + %s",
                            mine_ref, mine_need,
                            LSTR("\xC3\xC5\xCE\xCB\xCE\xC3", "GEOLOG"));
            } else if (is_committed_bytes(mine_geo, 16u)) {
                _snprintf_s(out_mine, mine_cap, _TRUNCATE, "%s", mine_geo);
            }
        } else {
            int mine_need = mine_max - mine_rob;
            if (mine_need > 0) {
                _snprintf_s(out_mine, mine_cap, _TRUNCATE, "%s (%d)", mine_ref, mine_need);
            } else if (is_committed_bytes(mine_done, 12u)) {
                _snprintf_s(out_mine, mine_cap, _TRUNCATE, "%s", mine_done);
            }
        }
    }

    if (out_plant && plant_cap > 0 && plant_lvl > 0 && is_committed_bytes(plant_ref, 16u)) {
        if (plant_lvl >= 8 && plant_rob >= 16) {
            if (is_committed_bytes(plant_done, 12u))
                _snprintf_s(out_plant, plant_cap, _TRUNCATE, "%s", plant_done);
        } else {
            int         plant_need_cap = 16;
            const char *next_cart_name = NULL;
            const char *next_cart_full = NULL;

            if (plant_lvl < 2 && !has_tech) {
                plant_need_cap = 2;
                next_cart_name = LSTR("\xD2\xC5\xD5\xCD\xCE\xCB\xCE\xC3", "TECHNOLOG");
                next_cart_full = plant_tec;
            } else if (plant_lvl < 4 && !has_eng) {
                plant_need_cap = 6;
                next_cart_name = LSTR("\xC8\xCD\xC6\xC5\xCD\xC5\xD0", "ENGINEER");
                next_cart_full = plant_eng;
            } else if (plant_lvl < 8 && !has_sci) {
                plant_need_cap = 14;
                next_cart_name = LSTR("\xD3\xD7\xC5\xCD\xDB\xC9", "SCIENTIST");
                next_cart_full = plant_sci;
            }

            int plant_need = plant_need_cap - plant_rob;
            if (plant_need > 0) {
                if (next_cart_name) {
                    _snprintf_s(out_plant, plant_cap, _TRUNCATE, "%s (%d) + %s",
                                plant_ref, plant_need, next_cart_name);
                } else {
                    _snprintf_s(out_plant, plant_cap, _TRUNCATE, "%s (%d)", plant_ref, plant_need);
                }
            } else if (next_cart_full && is_committed_bytes(next_cart_full, 16u)) {
                _snprintf_s(out_plant, plant_cap, _TRUNCATE, "%s", next_cart_full);
            } else if (is_committed_bytes(plant_done, 12u)) {
                _snprintf_s(out_plant, plant_cap, _TRUNCATE, "%s", plant_done);
            }
        }
    }
}

static BOOL replace_substring_inplace(char *buf, size_t buf_cap,
                                      const char *old_sub, const char *new_sub)
{
    if (!buf || !old_sub || !new_sub || old_sub[0] == '\0')
        return FALSE;
    if (strcmp(old_sub, new_sub) == 0)
        return FALSE;

    char *pos = strstr(buf, old_sub);
    if (!pos)
        return FALSE;

    size_t old_len  = strlen(old_sub);
    size_t new_len  = strlen(new_sub);
    size_t cur_len  = strlen(buf);
    size_t tail_len = strlen(pos + old_len);
    if (cur_len - old_len + new_len + 1u > buf_cap)
        return FALSE;

    memmove(pos + new_len, pos + old_len, tail_len + 1u);
    memcpy(pos, new_sub, new_len);
    return TRUE;
}

static int __cdecl hook_planet_dev_info(int obj_idx, int planet_idx, DWORD cur_time)
{
    int res = ((FnPlanetDev)PV(0x00419600u))(obj_idx, planet_idx, cur_time);

    g_planet_term_valid     = FALSE;
    g_planet_term_idx       = -1;
    g_planet_term_has_mine  = FALSE;
    g_planet_term_has_plant = FALSE;
    g_planet_term_mine_str[0]  = '\0';
    g_planet_term_plant_str[0] = '\0';
    g_planet_term_wh_init   = FALSE;
    g_planet_term_last_tptr = NULL;

    if (planet_idx >= 0) {
        const BYTE *p = (const BYTE *)PV(0x0047A240u) + (size_t)planet_idx * 0x44u;
        if (is_committed_bytes(p, 0x44u)) {
            int mine_rob  = (int)(signed char)p[0x28];
            int plant_lvl = (int)(signed char)p[0x29];
            int plant_rob = (int)(signed char)p[0x2A];

            BOOL has_geo  = FALSE;
            BOOL has_tech = FALSE;
            BOOL has_eng  = FALSE;
            BOOL has_sci  = FALSE;
            if (obj_idx >= 0) {
                const float *inv = (const float *)((const BYTE *)PV(0x00486EA4u) +
                                                   (size_t)obj_idx * 0x10Cu);
                if (is_committed_bytes(inv, 13u * sizeof(float))) {
                    has_geo  = (inv[9]  > 0.0f);
                    has_tech = (inv[10] > 0.0f);
                    has_eng  = (inv[11] > 0.0f);
                    has_sci  = (inv[12] > 0.0f);
                }
            }

            char       *mine_buf  = (char *)PV(0x00456FD8u);
            const char *mine_ref  = (const char *)PV(0x00448C0Cu);
            char       *plant_buf = (char *)PV(0x004699B0u);
            const char *plant_ref = (const char *)PV(0x00448AE8u);

            char fmt_mine[96];
            char fmt_plant[96];
            format_planet_dev_strings(planet_idx, mine_rob, plant_rob,
                                      has_geo, has_tech, has_eng, has_sci,
                                      fmt_mine, sizeof(fmt_mine),
                                      fmt_plant, sizeof(fmt_plant));

            if (is_committed_bytes(mine_buf, 52u) && is_committed_bytes(mine_ref, 16u) &&
                strcmp(mine_buf, mine_ref) == 0 && fmt_mine[0] != '\0') {
                _snprintf_s(mine_buf, 52u, _TRUNCATE, "%s", fmt_mine);
            }

            if (is_committed_bytes(plant_buf, 52u) && is_committed_bytes(plant_ref, 16u) &&
                strcmp(plant_buf, plant_ref) == 0 && fmt_plant[0] != '\0') {
                _snprintf_s(plant_buf, 52u, _TRUNCATE, "%s", fmt_plant);
            }

            g_planet_term_valid = TRUE;
            g_planet_term_idx   = planet_idx;
            if (is_committed_bytes(mine_buf, 52u) && mine_buf[0] != '\0') {
                _snprintf_s(g_planet_term_mine_str, sizeof(g_planet_term_mine_str), _TRUNCATE, "%s", mine_buf);
                g_planet_term_has_mine = TRUE;
            }
            if (plant_lvl > 0 && is_committed_bytes(plant_buf, 52u) && plant_buf[0] != '\0') {
                _snprintf_s(g_planet_term_plant_str, sizeof(g_planet_term_plant_str), _TRUNCATE, "%s", plant_buf);
                g_planet_term_has_plant = TRUE;
            }
        }
    }
    return res;
}

void gameplay_fixes_sync_planet_terminal(void)
{
    if (!g_planet_term_valid || g_planet_term_idx < 0 ||
        (!g_planet_term_has_mine && !g_planet_term_has_plant))
        return;

    if (!walk3d_16x9_is_terminal_active())
        return;

    uintptr_t wbase = (uintptr_t)GetModuleHandleA("walk3d.dll");
    if (!wbase)
        return;

    const W3dTermTextLayout *lay = game_is_walk3d_jul97() ? &k_term_lay_jul97 :
                                   (game_is_walk3d_nov97() ? &k_term_lay_nov97 : &k_term_lay_dec97);

    const volatile int *p_term_type = (const volatile int *)(wbase + lay->rva_term_type);
    if (!is_committed_bytes((const void *)p_term_type, sizeof(int)) || *p_term_type != 7)
        return;

    BYTE *const *pp_mission = (BYTE *const *)(wbase + lay->rva_mission_ptr);
    if (!is_committed_bytes(pp_mission, sizeof(void *)) || !*pp_mission)
        return;
    char *mission_text = (char *)(*pp_mission + 0x40u);
    if (!is_committed_bytes(mission_text, 4900u))
        return;

    char **p_text_ptr = (char **)(wbase + lay->rva_term_text_ptr);
    if (!is_committed_bytes(p_text_ptr, sizeof(void *)) || !*p_text_ptr)
        return;

    const BYTE *wh = (const BYTE *)PV(0x00469018u);
    if (!is_committed_bytes(wh, 32u * 0x18u))
        return;

    const BYTE *p = (const BYTE *)PV(0x0047A240u) + (size_t)g_planet_term_idx * 0x44u;
    if (!is_committed_bytes(p, 0x44u))
        return;

    int embryos = 0, geo = 0, tech = 0, eng = 0, sci = 0;
    for (int j = 0; j < 100; ++j) {
        const BYTE *e = wh + (size_t)j * 0x18u;
        if (!is_committed_bytes(e, 0x18u))
            break;
        int32_t cnt = *(const int32_t *)(e + 0x08u);
        if (cnt == -1)
            break;
        int32_t id = *(const int32_t *)(e + 0x04u);
        if (cnt > 0) {
            if (id == 6)       embryos += cnt;
            else if (id == 9)  geo     += cnt;
            else if (id == 10) tech    += cnt;
            else if (id == 11) eng     += cnt;
            else if (id == 12) sci     += cnt;
        }
    }

    int base_mine_rob  = *(const int32_t *)(wh + 26u * 0x18u + 0x08u);
    int base_plant_rob = *(const int32_t *)(wh + 27u * 0x18u + 0x08u);
    if (base_mine_rob < 0 || base_mine_rob > 30)
        base_mine_rob = (int)(signed char)p[0x28];
    if (base_plant_rob < 0 || base_plant_rob > 30)
        base_plant_rob = (int)(signed char)p[0x2A];

    int cur_wh[7] = { embryos, geo, tech, eng, sci, base_mine_rob, base_plant_rob };
    if (g_planet_term_wh_init &&
        *p_text_ptr == g_planet_term_last_tptr &&
        memcmp(cur_wh, g_planet_term_last_wh, sizeof(cur_wh)) == 0) {
        return;
    }

    memcpy(g_planet_term_last_wh, cur_wh, sizeof(cur_wh));
    g_planet_term_wh_init = TRUE;
    g_planet_term_last_tptr = *p_text_ptr;

    int has_org   = (int)(signed char)p[0x02];
    int plant_lvl = (int)(signed char)p[0x29];

    /* Точная симуляция распределения внесённых механозародышей (как в 0x00417D4D) */
    int eff_mine_rob  = base_mine_rob;
    int eff_plant_rob = base_plant_rob;
    int rem = embryos;
    while (rem > 0) {
        if (plant_lvl > 0 && eff_plant_rob < 16) {
            eff_plant_rob++;
            rem--;
        } else if (eff_mine_rob < 10 || (plant_lvl <= 0 && has_org > 0 && eff_mine_rob < 12)) {
            eff_mine_rob++;
            rem--;
        } else if (has_org > 0 && eff_plant_rob < 14) {
            eff_plant_rob++;
            rem--;
        } else {
            break;
        }
    }

    char new_mine[96];
    char new_plant[96];
    format_planet_dev_strings(g_planet_term_idx, eff_mine_rob, eff_plant_rob,
                              geo > 0, tech > 0, eng > 0, sci > 0,
                              new_mine, sizeof(new_mine),
                              new_plant, sizeof(new_plant));

    BOOL changed = FALSE;
    if (g_planet_term_has_mine && new_mine[0] != '\0') {
        if (replace_substring_inplace(mission_text, 4900u, g_planet_term_mine_str, new_mine)) {
            _snprintf_s(g_planet_term_mine_str, sizeof(g_planet_term_mine_str), _TRUNCATE, "%s", new_mine);
            changed = TRUE;
        }
    }
    if (g_planet_term_has_plant && new_plant[0] != '\0') {
        if (replace_substring_inplace(mission_text, 4900u, g_planet_term_plant_str, new_plant)) {
            _snprintf_s(g_planet_term_plant_str, sizeof(g_planet_term_plant_str), _TRUNCATE, "%s", new_plant);
            changed = TRUE;
        }
    }

    if (!changed)
        return;

    /* Пересобираем живой буфер текста терминала WALK3D.DLL его же аллокатором */
    FnW3dMalloc fn_malloc = (FnW3dMalloc)(wbase + lay->rva_fn_malloc);
    FnW3dFree   fn_free   = (FnW3dFree)(wbase + lay->rva_fn_free);
    size_t tlen = strlen(mission_text);
    size_t alloc_sz = tlen + 2u;
    char *nbuf = (char *)fn_malloc(alloc_sz);
    if (!nbuf)
        return;

    nbuf[0] = '@';
    memcpy(nbuf + 1, mission_text, tlen + 1u);

    char *old_buf = *p_text_ptr;
    *p_text_ptr = nbuf;
    g_planet_term_last_tptr = nbuf;
    if (old_buf)
        fn_free(old_buf);

    int lines = 0;
    for (size_t i = 0; i < alloc_sz; ++i) {
        if (nbuf[i] == '@')
            lines++;
    }

    int *p_lines  = (int *)(wbase + lay->rva_term_text_lines);
    int *p_len    = (int *)(wbase + lay->rva_term_text_len);
    int *p_page   = (int *)(wbase + lay->rva_term_text_page);
    int *p_offset = (int *)(wbase + lay->rva_term_text_offset);

    if (is_committed_bytes(p_lines, sizeof(int)))
        *p_lines = lines;
    if (is_committed_bytes(p_len, sizeof(int)))
        *p_len = (int)alloc_sz;

    if (is_committed_bytes(p_page, sizeof(int)) && is_committed_bytes(p_offset, sizeof(int))) {
        int page = *p_page;
        if (page < 0)
            page = 0;
        if (lines > 0 && page >= lines)
            page = lines - 1;
        *p_page = page;

        int target_at = page + 1;
        int seen_at = 0;
        size_t pos = 0;
        while (pos < alloc_sz && seen_at < target_at) {
            if (nbuf[pos] == '@')
                seen_at++;
            pos++;
        }
        *p_offset = (int)pos;
    }
}

static void install_planet_embryo_count_hint(void)
{
    BYTE *p_call = (BYTE *)PV(0x00416944u);
    uintptr_t fn_dev = PV(0x00419600u);

    if (!is_committed_bytes(p_call, 5u) || !game_verify_e8_call(p_call, fn_dev))
        return;

    DWORD old_prot = 0;
    if (!VirtualProtect(p_call, 5u, PAGE_EXECUTE_READWRITE, &old_prot))
        return;

    int32_t rel = (int32_t)((uintptr_t)hook_planet_dev_info - ((uintptr_t)p_call + 5u));
    memcpy(p_call + 1, &rel, sizeof(rel));
    VirtualProtect(p_call, 5u, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), p_call, 5u);
}

static void mfd_reset_clip(void *vrt)
{
    if (!vrt || !is_committed_bytes(vrt, 4u))
        return;
    if (!g_fn_vrt_set_clip) {
        HMODULE ngi = GetModuleHandleA("ngi32.dll");
        if (ngi)
            g_fn_vrt_set_clip = (FnVrtSetClipRect)GetProcAddress(ngi, "vrtSetClipRect");
    }
    if (g_fn_vrt_set_clip)
        g_fn_vrt_set_clip(vrt, 0, 0, 639, 479);
}

static BOOL g_mfd_map_mode_seen = FALSE;
static int  g_mfd_last_map_mode = -1;

void gameplay_fixes_on_mfd_map_frame(int panel)
{
    if (panel != 0 && panel != 1)
        return;

    int *mfd_tbl   = (int *)PV(0x0049DA84u);
    int *anim_step = (int *)PV(0x004AA530u);
    if (!is_committed_bytes(mfd_tbl, 16u) || !is_committed_bytes(anim_step, 8u))
        return;

    if (mfd_tbl[panel * 2 + 1] != 1)
        return;

    int st = mfd_tbl[panel * 2];
    const int *p_map_mode = (const int *)PV(0x0049DA50u);
    const int *p_map_rot  = (const int *)PV(0x004AA514u);
    const int *p_map_clk  = (const int *)PV(0x004AA544u);
    int map_mode = is_committed_bytes(p_map_mode, sizeof(int)) ? *p_map_mode : 0;
    int map_rot  = is_committed_bytes(p_map_rot,  sizeof(int)) ? *p_map_rot  : 0;
    int map_clk  = is_committed_bytes(p_map_clk,  sizeof(int)) ? *p_map_clk  : 0;

    BOOL zoom_anim    = (st == 4 || st == 5);
    BOOL mode_changed = (g_mfd_map_mode_seen && map_mode != g_mfd_last_map_mode);
    BOOL input_action = (map_rot != 0 || map_clk == 1);
    g_mfd_last_map_mode = map_mode;
    g_mfd_map_mode_seen = TRUE;

    if (zoom_anim || mode_changed || input_action) {
        int other = 1 - panel;
        int comp_screen = (map_mode < 3) ? 7 : 5;
        if (mfd_tbl[other * 2 + 1] != comp_screen) {
            int *auto_close = (int *)PV(0x00447930u);
            if (is_committed_bytes(auto_close, 8u))
                auto_close[other] = 10000000;
            mfd_tbl[other * 2]     = 2;
            mfd_tbl[other * 2 + 1] = comp_screen;
            anim_step[other]       = 0;
        }
    }
}

static void __cdecl hook_draw_mfd_panel(int panel, int dx_step, int dy_step)
{
    if ((panel == 0 || panel == 1) && g_orig_draw_mfd_panel) {
        int   *mfd_tbl   = (int   *)PV(0x0049DA84u);
        int   *anim_step = (int   *)PV(0x004AA530u);
        void **mfd_vrts  = (void **)PV(0x004AA4A0u);
        int   *p_dir     = (int   *)PV(0x00447938u);
        int   *p_st6     = (int   *)PV(0x004AA538u);
        int   *mfd_cx    = (int   *)PV(0x0044F6C0u);
        int   *mfd_cy    = (int   *)PV(0x0044F6C8u);

        if (is_committed_bytes(mfd_tbl, 16u) &&
            is_committed_bytes(anim_step, 8u) &&
            is_committed_bytes(mfd_vrts, 8u)) {

            int *p_state  = &mfd_tbl[panel * 2];
            int *p_screen = &mfd_tbl[panel * 2 + 1];
            int  st       = *p_state;
            int  scr      = *p_screen;

            if (mfd_tbl[1] != 1 && mfd_tbl[3] != 1)
                g_mfd_map_mode_seen = FALSE;
            else if (scr == 1)
                gameplay_fixes_on_mfd_map_frame(panel);

            /*
             * При смене экрана на панели сбрасываем таймер автозакрытия
             * (0x00447930[panel]), иначе устаревший таймер от предыдущего экрана
             * (например, «нет данных о планете» на экране 5) закроет новый экран
             * (например, инфо звезды 7, который сам этот таймер не сбрасывает).
             */
            if (g_mfd_seen[panel] && g_mfd_last_screen[panel] != scr) {
                int *auto_close = (int *)PV(0x00447930u);
                if (is_committed_bytes(auto_close, 8u))
                    auto_close[panel] = 10000000;
            }

            mfd_reset_clip(mfd_vrts[panel]);

            if (mfd_tbl[0] < 4 && mfd_tbl[2] < 4) {
                if (is_committed_bytes(p_dir, 4u) && *p_dir != 1)
                    *p_dir = 1;
                if (is_committed_bytes(p_st6, 4u) && *p_st6 != 0)
                    *p_st6 = 0;
            }

            if (st == 0 && g_mfd_seen[panel] &&
                (g_mfd_last_state[panel] == 2 || g_mfd_last_screen[panel] != scr)) {
                *p_state = 1;
                anim_step[panel] = 0;
                st = 1;
            } else if (st == 1) {
                anim_step[panel] = 0;
            } else if (st == 2) {
                BOOL fresh_or_interrupted = (!g_mfd_seen[panel] ||
                                             g_mfd_last_state[panel] != 2 ||
                                             g_mfd_last_screen[panel] != scr);
                if (fresh_or_interrupted || anim_step[panel] < 0 || anim_step[panel] > 120) {
                    anim_step[panel] = 0;
                } else if (anim_step[panel] > 0 &&
                           is_committed_bytes(mfd_cx, 8u) &&
                           is_committed_bytes(mfd_cy, 8u)) {
                    int px = (panel == 0) ? 29 : 463;
                    if (mfd_cx[panel] < px - 32 || mfd_cx[panel] > px + 172 ||
                        mfd_cy[panel] < 290     || mfd_cy[panel] > 480) {
                        mfd_cx[panel] = px + ((panel == 0) ? 0 : 5) + 70;
                        mfd_cy[panel] = 322 + 65;
                    }
                }
            } else if (st == 3) {
                if (anim_step[panel] < 0 || anim_step[panel] >= 4)
                    anim_step[panel] = 0;
            } else if (st == 4 || st == 5) {
                if (anim_step[panel] < 0 || anim_step[panel] > 2)
                    anim_step[panel] = 0;
            }

            BOOL shift_click  = FALSE;
            int  orig_click_x = 0;
            if (st == 2 && anim_step[panel] == 0 && scr != 1 && cockpit_16x9_is_wide_surface()) {
                int  xoff      = cockpit_16x9_get_xoff();
                int *p_click_x = (int *)PV(0x004A7948u);
                if (xoff != 0 && is_committed_bytes(p_click_x, 4u)) {
                    orig_click_x = *p_click_x;
                    *p_click_x = orig_click_x - xoff;
                    shift_click = TRUE;
                }
            }

            g_orig_draw_mfd_panel(panel, dx_step, dy_step);

            if (shift_click)
                *(int *)PV(0x004A7948u) = orig_click_x;

            if (st == 2 && scr == 1 && cockpit_16x9_is_wide_surface() &&
                anim_step[panel] == 1 &&
                is_committed_bytes(mfd_cx, 8u) && is_committed_bytes(mfd_cy, 8u)) {
                int px     = (panel == 0) ? 29 : 463;
                int def_cx = px + ((panel == 0) ? 0 : 5) + 70;
                if (mfd_cx[panel] != def_cx) {
                    int fixed_cx = mfd_cx[panel] - cockpit_16x9_get_xoff();
                    if (fixed_cx >= px && fixed_cx < px + 140)
                        mfd_cx[panel] = fixed_cx;
                    else
                        mfd_cx[panel] = def_cx;
                }
            }

            mfd_reset_clip(mfd_vrts[panel]);

            g_mfd_seen[panel]        = TRUE;
            g_mfd_last_state[panel]  = *p_state;
            g_mfd_last_screen[panel] = *p_screen;
            return;
        }
    }
    if (g_orig_draw_mfd_panel)
        g_orig_draw_mfd_panel(panel, dx_step, dy_step);
}

static void install_mfd_transition_fix(void)
{
    BYTE *p_fn = (BYTE *)PV(0x004098A0u);
    BOOL is_fe = game_is_first_edition();
    static const BYTE exp_std[9] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0xB4, 0x02, 0x00, 0x00 };
    static const BYTE exp_fe[6]  = { 0x81, 0xEC, 0xBC, 0x01, 0x00, 0x00 };
    const BYTE *expected = is_fe ? exp_fe : exp_std;
    size_t stolen_len = is_fe ? sizeof(exp_fe) : sizeof(exp_std);

    if (!is_committed_bytes(p_fn, stolen_len) || memcmp(p_fn, expected, stolen_len) != 0)
        return;

    BYTE *tramp = (BYTE *)VirtualAlloc(NULL, 32u, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp)
        return;

    memcpy(tramp, p_fn, stolen_len);
    tramp[stolen_len] = 0xE9u;
    int32_t back_rel = (int32_t)((uintptr_t)(p_fn + stolen_len) - ((uintptr_t)tramp + stolen_len + 5u));
    memcpy(tramp + stolen_len + 1u, &back_rel, sizeof(back_rel));
    FlushInstructionCache(GetCurrentProcess(), tramp, stolen_len + 5u);
    g_orig_draw_mfd_panel = (FnDrawMfdPanel)(void *)tramp;

    DWORD old_prot = 0;
    if (!VirtualProtect(p_fn, stolen_len, PAGE_EXECUTE_READWRITE, &old_prot))
        return;

    p_fn[0] = 0xE9u;
    int32_t jmp_rel = (int32_t)((uintptr_t)hook_draw_mfd_panel - ((uintptr_t)p_fn + 5u));
    memcpy(p_fn + 1, &jmp_rel, sizeof(jmp_rel));
    if (stolen_len > 5u)
        memset(p_fn + 5, 0x90, stolen_len - 5u);
    VirtualProtect(p_fn, stolen_len, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), p_fn, stolen_len);
}

static int __cdecl handle_mfd_f3_activate(void)
{
    int *p_active   = (int *)PV(0x0049DA80u);
    int *mfd_tbl    = (int *)PV(0x0049DA84u);
    int *p_map_mode = (int *)PV(0x0049DA50u);
    if (!is_committed_bytes(p_active, sizeof(int)) ||
        !is_committed_bytes(mfd_tbl, 4u * sizeof(int)) ||
        !is_committed_bytes(p_map_mode, sizeof(int)))
        return 0;

    int active = *p_active;
    if (active != 0 && active != 1)
        return 0;
    int other = 1 - active;
    int comp_screen = (*p_map_mode < 3) ? 7 : 5;
    int act_scr = mfd_tbl[active * 2 + 1];
    int oth_scr = mfd_tbl[other * 2 + 1];

    /* На активной половине уже открыта карта (1) — ничего не делаем. */
    if (act_scr == 1)
        return 0;

    /*
     * Если другая половина уже показывает карту (1), вход в этот же 2-экранный
     * модуль на второй половине открывает его парную информационную половину
     * (7 для звёздной карты, 5 для карты системы), не трогая карту.
     */
    if (oth_scr == 1) {
        if (act_scr == comp_screen)
            return 0;
        mfd_tbl[active * 2]     = 2;
        mfd_tbl[active * 2 + 1] = comp_screen;
        return 1;
    }

    /*
     * Если на другой половине уже открыта парная информационная половина
     * (7 для звёздной карты или 5 для карты системы), открываем на активной
     * половине карту (1), оставляя уже открытую половину без лишнего сброса.
     */
    if (oth_scr == comp_screen) {
        if (mfd_tbl[other * 2] != 0)
            mfd_tbl[other * 2] = 1;
        mfd_tbl[active * 2]     = 2;
        mfd_tbl[active * 2 + 1] = 1;
        return 1;
    }

    /* Если на другой половине открыт экран 7 (инфо звезды), возвращаем map_mode в звёздную карту. */
    if (oth_scr == 7) {
        *p_map_mode = 0;
        if (mfd_tbl[other * 2] != 0)
            mfd_tbl[other * 2] = 1;
        mfd_tbl[active * 2]     = 2;
        mfd_tbl[active * 2 + 1] = 1;
        return 1;
    }

    /* Штатное открытие 2-экранного модуля навигации. */
    mfd_tbl[other * 2 + 1]  = comp_screen;
    mfd_tbl[other * 2]      = 1;
    mfd_tbl[active * 2]     = 2;
    mfd_tbl[active * 2 + 1] = 1;
    return 1;
}

static void install_mfd_independent_halves_fix(void)
{
    /*
     * 1) В обработчиках F1, F2, F5, F4, F6, F7 (0x004042ED..0x004047BC в RU/ENG,
     *    0x004119D4..0x00411E14 в First Edition) перед переключением активного экрана
     *    проверяется: if (mfd[other].screen == 7) { mfd[other].state = 2; mfd[other].screen = 0; }.
     *    Заменяем условный jne на безусловный jmp, чтобы экран 7 (инфо звезды / прыжок)
     *    оставался на второй половине при открытии любого 1-экранного блока на первой.
     */
    static const DWORD addrs_std[6] = {
        0x004042EDu, 0x004043F7u, 0x004044E8u,
        0x004045DBu, 0x004046CBu, 0x004047BCu
    };
    static const DWORD addrs_fe[6] = {
        0x004119D4u, 0x00411AC4u, 0x00411B98u,
        0x00411C6Cu, 0x00411D40u, 0x00411E14u
    };
    BOOL is_fe = game_is_first_edition();
    const DWORD *addrs = is_fe ? addrs_fe : addrs_std;
    BYTE exp_disp = is_fe ? 0x20u : 0x2Eu;

    for (int i = 0; i < 6; ++i) {
        BYTE *p = (BYTE *)(uintptr_t)addrs[i];
        if (!is_committed_bytes(p, 2u) || p[0] != 0x75u || p[1] != exp_disp)
            continue;
        DWORD old_prot = 0;
        if (VirtualProtect(p, 1u, PAGE_EXECUTE_READWRITE, &old_prot)) {
            p[0] = 0xEBu; /* jne -> jmp */
            VirtualProtect(p, 1u, old_prot, &old_prot);
            FlushInstructionCache(GetCurrentProcess(), p, 1u);
        }
    }

    /*
     * 2) Перехват обработчика F3 (вход в 2-экранный модуль навигации):
     *    если на одной половине уже открыта половина этого модуля (карта 1 или инфо 7/5),
     *    вход в модуль на второй половине открывает недостающую парную половину.
     */
    if (!is_fe) {
        BYTE *p = (BYTE *)(uintptr_t)0x004041AFu;
        if (is_committed_bytes(p, 20u) &&
            p[0] == 0x8Bu && p[1] == 0x15u &&
            p[6] == 0x83u && p[7] == 0x3Cu && p[8] == 0xD5u &&
            p[13] == 0x01u && p[14] == 0x0Fu && p[15] == 0x84u) {
            DWORD old_prot = 0;
            if (VirtualProtect(p, 15u, PAGE_EXECUTE_READWRITE, &old_prot)) {
                BYTE stub[15];
                int32_t call_rel = (int32_t)((uintptr_t)handle_mfd_f3_activate - ((uintptr_t)p + 5u));
                int32_t je_rel   = (int32_t)(0x00404287u - ((uintptr_t)(p + 7u) + 6u));
                stub[0] = 0xE8u;
                memcpy(stub + 1, &call_rel, 4u);
                stub[5] = 0x85u; stub[6] = 0xC0u;          /* test eax, eax */
                stub[7] = 0x0Fu; stub[8] = 0x84u;          /* je 0x00404287 */
                memcpy(stub + 9, &je_rel, 4u);
                stub[13] = 0xEBu; stub[14] = 0x76u;        /* jmp 0x00404234 */
                memcpy(p, stub, sizeof(stub));
                VirtualProtect(p, 15u, old_prot, &old_prot);
                FlushInstructionCache(GetCurrentProcess(), p, 15u);
            }
        }
    } else {
        BYTE *p = (BYTE *)(uintptr_t)0x004118B4u;
        if (is_committed_bytes(p, 24u) &&
            p[0] == 0xA1u && p[1] == 0xC0u && p[2] == 0x5Cu &&
            p[5] == 0x83u && p[6] == 0x3Cu && p[7] == 0xC5u &&
            p[12] == 0x01u && p[13] == 0x0Fu && p[14] == 0x84u) {
            DWORD old_prot = 0;
            if (VirtualProtect(p, 24u, PAGE_EXECUTE_READWRITE, &old_prot)) {
                BYTE stub[24];
                int32_t call_rel = (int32_t)((uintptr_t)handle_mfd_f3_activate - ((uintptr_t)(p + 1u) + 5u));
                int32_t je_rel   = (int32_t)(0x00411EE5u - ((uintptr_t)(p + 9u) + 6u));
                stub[0] = 0x51u;                            /* push ecx */
                stub[1] = 0xE8u;                            /* call handle_mfd_f3_activate */
                memcpy(stub + 2, &call_rel, 4u);
                stub[6] = 0x59u;                            /* pop ecx */
                stub[7] = 0x85u; stub[8] = 0xC0u;           /* test eax, eax */
                stub[9] = 0x0Fu; stub[10] = 0x84u;          /* je 0x00411EE5 */
                memcpy(stub + 11, &je_rel, 4u);
                /* cmp dword ptr [0x004340A0], 0 */
                stub[15] = 0x83u; stub[16] = 0x3Du;
                stub[17] = 0xA0u; stub[18] = 0x40u; stub[19] = 0x43u; stub[20] = 0x00u;
                stub[21] = 0x00u;
                stub[22] = 0xEBu; stub[23] = 0x69u;         /* jmp 0x00411935 */
                memcpy(p, stub, sizeof(stub));
                VirtualProtect(p, 24u, old_prot, &old_prot);
                FlushInstructionCache(GetCurrentProcess(), p, 24u);
            }
        }
    }
}

typedef void (__cdecl *FnDrawWandererMap)(int panel, int star_idx, int cx, int cy);
static FnDrawWandererMap g_orig_draw_wanderer_map = NULL;

/*
 * Собранная из 3 частей карта Wanderer (0x00413A50 в RU/ENG, 0x0041D0E0 в FE)
 * использует общий буфер 3D-координат звёзд (0x0049DF68, 0x90 байт = 12 точек)
 * как временный буфер и перезаписывает его поверх текущих координат навигационной
 * карты (экран 1), из-за чего звёзды на карте сжимаются. Сохраняем буфер до вызова
 * и восстанавливаем сразу после него.
 */
static void __cdecl hook_draw_wanderer_map(int panel, int star_idx, int cx, int cy)
{
    BYTE *coords = (BYTE *)PV(0x0049DF68u);
    BYTE  saved[0x90];
    BOOL  ok = is_committed_bytes(coords, sizeof(saved));
    if (ok)
        memcpy(saved, coords, sizeof(saved));

    if (g_orig_draw_wanderer_map)
        g_orig_draw_wanderer_map(panel, star_idx, cx, cy);

    if (ok)
        memcpy(coords, saved, sizeof(saved));
}

static void install_wanderer_map_isolation_fix(void)
{
    BYTE *p_fn = (BYTE *)PV(0x00413A50u);
    BOOL is_fe = game_is_first_edition();
    static const BYTE exp_std[9] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x78, 0x01, 0x00, 0x00 };
    static const BYTE exp_fe[10] = { 0x8B, 0x44, 0x24, 0x08, 0x81, 0xEC, 0x18, 0x01, 0x00, 0x00 };
    const BYTE *expected = is_fe ? exp_fe : exp_std;
    size_t stolen_len = is_fe ? sizeof(exp_fe) : sizeof(exp_std);

    if (!is_committed_bytes(p_fn, stolen_len) || memcmp(p_fn, expected, stolen_len) != 0)
        return;

    BYTE *tramp = (BYTE *)VirtualAlloc(NULL, 32u, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp)
        return;

    memcpy(tramp, p_fn, stolen_len);
    tramp[stolen_len] = 0xE9u;
    int32_t back_rel = (int32_t)((uintptr_t)(p_fn + stolen_len) - ((uintptr_t)tramp + stolen_len + 5u));
    memcpy(tramp + stolen_len + 1u, &back_rel, sizeof(back_rel));
    FlushInstructionCache(GetCurrentProcess(), tramp, stolen_len + 5u);
    g_orig_draw_wanderer_map = (FnDrawWandererMap)(void *)tramp;

    DWORD old_prot = 0;
    if (!VirtualProtect(p_fn, stolen_len, PAGE_EXECUTE_READWRITE, &old_prot))
        return;

    p_fn[0] = 0xE9u;
    int32_t jmp_rel = (int32_t)((uintptr_t)hook_draw_wanderer_map - ((uintptr_t)p_fn + 5u));
    memcpy(p_fn + 1, &jmp_rel, sizeof(jmp_rel));
    if (stolen_len > 5u)
        memset(p_fn + 5, 0x90, stolen_len - 5u);
    VirtualProtect(p_fn, stolen_len, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), p_fn, stolen_len);
}

typedef void (__cdecl *FnDrawTopBar)(int mode, int dx_step, int dy_step);
static FnDrawTopBar g_orig_draw_top_bar = NULL;

/*
 * При выходе с планеты после активации планетарного телепорта (0x00459C20 == -4)
 * LoadSector("starsec1.dbn") сбрасывает mfd[0].state в 1, из-за чего цикл
 * разворачивания панелей в 0x00415F09..0x00415F67 завершается после 1 шага
 * с остаточным счётчиком 0x004A660C == 19. На первом кадре космоса 0x00428089
 * вызывает DrawTopBar(1, 31, 2), где x0 = 4 + 18*31 = 562 > x1 = 640 - 18*31 = 82:
 * инвертированный clip rect передаёт отрицательную ширину в NGI32PM.DLL+0x280D
 * и вызывает мгновенный вылет (0xC0000005). Ограничиваем счётчик максимальным
 * безопасным шагом для текущих (dx_step, dy_step), сохраняя плавную анимацию.
 */
static void __cdecl hook_draw_top_bar(int mode, int dx_step, int dy_step)
{
    int *p_step = (int *)PV(0x004A660Cu);
    if (is_committed_bytes(p_step, sizeof(int))) {
        int step = *p_step;
        if (step > 0) {
            int s  = step - 1;
            int x0 = 4   + s * dx_step;
            int x1 = 640 - s * dx_step;
            int y0 =       s * dy_step;
            int y1 = 60  - s * dy_step;
            if (x0 >= x1 || y0 >= y1) {
                int max_s = step;
                if (dx_step > 0) {
                    int mx = 300 / dx_step;
                    if (mx < max_s) max_s = mx;
                }
                if (dy_step > 0) {
                    int my = 25 / dy_step;
                    if (my < max_s) max_s = my;
                }
                if (max_s < 0)
                    max_s = 0;
                *p_step = max_s + 1;
            }
        }
    }
    if (g_orig_draw_top_bar)
        g_orig_draw_top_bar(mode, dx_step, dy_step);
}

static void install_top_bar_clip_fix(void)
{
    BYTE *p_fn = (BYTE *)PV(0x00410BA0u);
    BOOL is_fe = game_is_first_edition();
    static const BYTE exp_std[6] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x30 };
    static const BYTE exp_fe[8]  = { 0x83, 0xEC, 0x08, 0xA1, 0x6C, 0xE8, 0x47, 0x00 };
    const BYTE *expected = is_fe ? exp_fe : exp_std;
    size_t stolen_len = is_fe ? sizeof(exp_fe) : sizeof(exp_std);

    if (!is_committed_bytes(p_fn, stolen_len) || memcmp(p_fn, expected, stolen_len) != 0)
        return;

    BYTE *tramp = (BYTE *)VirtualAlloc(NULL, 32u, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp)
        return;

    memcpy(tramp, p_fn, stolen_len);
    tramp[stolen_len] = 0xE9u;
    int32_t back_rel = (int32_t)((uintptr_t)(p_fn + stolen_len) - ((uintptr_t)tramp + stolen_len + 5u));
    memcpy(tramp + stolen_len + 1u, &back_rel, sizeof(back_rel));
    FlushInstructionCache(GetCurrentProcess(), tramp, stolen_len + 5u);
    g_orig_draw_top_bar = (FnDrawTopBar)(void *)tramp;

    DWORD old_prot = 0;
    if (!VirtualProtect(p_fn, stolen_len, PAGE_EXECUTE_READWRITE, &old_prot))
        return;

    p_fn[0] = 0xE9u;
    int32_t jmp_rel = (int32_t)((uintptr_t)hook_draw_top_bar - ((uintptr_t)p_fn + 5u));
    memcpy(p_fn + 1, &jmp_rel, sizeof(jmp_rel));
    if (stolen_len > 5u)
        memset(p_fn + 5, 0x90, stolen_len - 5u);
    VirtualProtect(p_fn, stolen_len, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), p_fn, stolen_len);
}

void gameplay_fixes_init(void)
{
    if (g_installed)
        return;
    g_installed = TRUE;
    install_autopilot_trade_fix();
    install_autopilot_shield_boost();
    install_mci_combat_guard();
    install_planet_embryo_count_hint();
    install_mfd_transition_fix();
    install_mfd_independent_halves_fix();
    install_wanderer_map_isolation_fix();
    install_top_bar_clip_fix();
}
