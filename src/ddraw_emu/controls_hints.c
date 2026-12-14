/*
 * Динамическая подмена внутриигровых подсказок и инструкций управления в памяти
 * в соответствии с текущим профилем и привязками клавиш/мыши:
 *   1) PARKAN.EXE: подсказка кнопки кабины, HUD-строка стыковки, 3 совета
 *      «Руководства молодого пилота» (а также живое обновление 0x00457508 / 0x0049DA94).
 *   2) WALK3D.DLL: страницы 4..13 (Часть 1 .. 1.8 и Дополнение) файла PARKANR.HLP
 *      в компьютере базы Аргус.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "controls_config.h"
#include "controls_hints.h"
#include "game_ver.h"

typedef void *(__cdecl *FnWalk3dMalloc)(size_t size);
typedef void  (__cdecl *FnWalk3dFree)(void *ptr);

static BOOL      g_parkan_hints_patched = FALSE;
static BOOL      g_hints_formatted      = FALSE;

static char      g_hint_rear_view[96];
static char      g_hint_dock[128];
static char      g_hint_tip_attack[256];
static char      g_hint_tip_recall[256];
static char      g_hint_tip_mine[256];

static uintptr_t g_walk3d_base   = 0;
static uintptr_t g_walk3d_fclose = 0;
static uintptr_t g_walk3d_malloc = 0;
static uintptr_t g_walk3d_free   = 0;

/* Безопасный формат привязки для подсказок и PARKANR.HLP/PARKANE.HLP (без 0x7E '~', т.к. '~' — разделитель страниц) */
static void format_bind_for_hint(uint16_t code, BOOL feminine, char *out, size_t cap)
{
    if (!out || cap == 0)
        return;

    if (code == CTRL_BIND_NONE) {
        if (G_ENG()) {
            lstrcpynA(out, "unassigned", (int)cap);
        } else {
            lstrcpynA(out,
                      feminine
                      ? "\xED\xE5 \xED\xE0\xE7\xED\xE0\xF7\xE5\xED\xE0"   /* не назначена */
                      : "\xED\xE5 \xED\xE0\xE7\xED\xE0\xF7\xE5\xED\xEE",  /* не назначено */
                      (int)cap);
        }
        return;
    }

    controls_format_bind_name(code, FALSE, out, cap);
    if (strcmp(out, "~") == 0)
        lstrcpynA(out, LSTR("\xD2\xE8\xEB\xFC\xE4\xE0", "Tilde"), (int)cap);
}

static uint16_t get_profile_bind(const ControlsConfig *cfg, int act)
{
    if (!cfg || act < 0 || act >= SP_ACT_COUNT)
        return CTRL_BIND_NONE;
    if (cfg->space_profile == CTRL_PROFILE_MODERN)
        return controls_get_modern_default(act);
    if (cfg->space_profile == CTRL_PROFILE_CUSTOM)
        return cfg->space_custom[act];
    return CTRL_BIND_NONE;
}

static void replace_substring_in_buf(char *buf, size_t buf_cap, const char *old_sub, const char *new_sub)
{
    if (!buf || !old_sub || !new_sub || !old_sub[0])
        return;
    if (strcmp(old_sub, new_sub) == 0)
        return;

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(buf, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if ((mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY)) == 0)
        return;

    size_t len = strnlen(buf, buf_cap);
    if (len >= buf_cap)
        return;

    char *hit = strstr(buf, old_sub);
    if (!hit)
        return;

    size_t old_len = strlen(old_sub);
    size_t new_len = strlen(new_sub);
    if (len - old_len + new_len >= buf_cap)
        return;

    size_t offset = (size_t)(hit - buf);
    size_t tail_len = len - (offset + old_len);
    memmove(hit + new_len, hit + old_len, tail_len + 1u);
    memcpy(hit, new_sub, new_len);
}

void controls_hints_refresh(void)
{
    char prev_dock[sizeof(g_hint_dock)];
    char prev_attack[sizeof(g_hint_tip_attack)];
    char prev_recall[sizeof(g_hint_tip_recall)];
    char prev_mine[sizeof(g_hint_tip_mine)];

    if (g_hints_formatted) {
        lstrcpynA(prev_dock, g_hint_dock, (int)sizeof(prev_dock));
        lstrcpynA(prev_attack, g_hint_tip_attack, (int)sizeof(prev_attack));
        lstrcpynA(prev_recall, g_hint_tip_recall, (int)sizeof(prev_recall));
        lstrcpynA(prev_mine, g_hint_tip_mine, (int)sizeof(prev_mine));
    } else if (G_ENG()) {
        lstrcpynA(prev_dock,   "Hold the DOCKING KEY for docking (/).", (int)sizeof(prev_dock));
        lstrcpynA(prev_attack, "Marked enemy ship can be attacked by MISSILE (ENTER) or DRONE (INS).", (int)sizeof(prev_attack));
        lstrcpynA(prev_recall, "Marked fighting DRONE can be returned on board (DEL).", (int)sizeof(prev_recall));
        lstrcpynA(prev_mine,   "To avoid missile you can take a speed and lay mine (SHIFT).", (int)sizeof(prev_mine));
    } else {
        /* Оригинальные строки PARKAN.EXE на случай первого вызова после генерации совета */
        lstrcpynA(prev_dock,
                  "\xC4\xEB\xFF \xF1\xF2\xFB\xEA\xEE\xE2\xEA\xE8 \xE4\xE5\xF0\xE6\xE8\xF2\xE5 \xED\xE0\xE6\xE0\xF2\xEE\xE9 \xCA\xCB\xC0\xC2\xC8\xD8\xD3 \xD1\xD2\xDB\xCA\xCE\xC2\xCA\xC8 (/).",
                  (int)sizeof(prev_dock));
        lstrcpynA(prev_attack,
                  "\xCF\xEE\xEC\xE5\xF7\xE5\xED\xED\xFB\xE9 \xE2\xF0\xE0\xE6\xE5\xF1\xEA\xE8\xE9 \xEA\xEE\xF0\xE0\xE1\xEB\xFC \xEC\xEE\xE6\xE5\xF2 \xE1\xFB\xF2\xFC \xE0\xF2\xE0\xEA\xEE\xE2\xE0\xED \xD0\xC0\xCA\xC5\xD2\xCE\xC9 (ENTER) \xE8\xEB\xE8 \xE0\xE2\xF2\xEE\xEC\xE0\xF2\xE8\xF7\xE5\xF1\xEA\xE8\xEC \xE1\xEE\xE5\xE2\xFB\xEC \xC4\xD0\xCE\xCD\xCE\xCC (INS).",
                  (int)sizeof(prev_attack));
        lstrcpynA(prev_recall,
                  "\xCF\xEE\xEC\xE5\xF7\xE5\xED\xED\xFB\xE9 \xC4\xD0\xCE\xCD \xEC\xEE\xE6\xE5\xF2 \xE1\xFB\xF2\xFC \xE2\xEE\xE7\xE2\xF0\xE0\xF9\xE5\xED \xE8\xE7 \xC1\xCE\xDF \xED\xE0 \xE1\xEE\xF0\xF2 \xE4\xEB\xFF \xF0\xE5\xEC\xEE\xED\xF2\xE0 \xE8\xEB\xE8 \xEE\xE6\xE8\xE4\xE0\xED\xE8\xFF (DEL).",
                  (int)sizeof(prev_recall));
        lstrcpynA(prev_mine,
                  "\xC4\xEB\xFF \xF3\xF5\xEE\xE4\xE0 \xEE\xF2 \xE2\xF0\xE0\xE6\xE5\xF1\xEA\xE8\xF5 \xD0\xC0\xCA\xC5\xD2 \xF1\xEB\xE5\xE4\xF3\xE5\xF2 \xD3\xD1\xCA\xCE\xD0\xC8\xD2\xDC\xD1\xDF \xE8 \xE2\xFB\xEF\xF3\xF1\xF2\xE8\xF2\xFC \xCC\xC8\xCD\xD3 (SHIFT), \xF1\xEE\xE7\xE4\xE0\xE2 \xEB\xEE\xE6\xED\xF3\xFE \xF6\xE5\xEB\xFC.",
                  (int)sizeof(prev_mine));
    }

    ControlsConfig cfg;
    controls_config_get(&cfg);

    if (cfg.space_profile == CTRL_PROFILE_CLASSIC) {
        if (G_ENG()) {
            lstrcpynA(g_hint_rear_view,  "Rear/Front View (BACKSPACE)", (int)sizeof(g_hint_rear_view));
            lstrcpynA(g_hint_dock,       "To dock, hold the DOCKING KEY (/).", (int)sizeof(g_hint_dock));
            lstrcpynA(g_hint_tip_attack, "A targeted enemy ship can be attacked with a MISSILE (ENTER) or an automatic combat DRONE (INS).", (int)sizeof(g_hint_tip_attack));
            lstrcpynA(g_hint_tip_recall, "A targeted DRONE can be recalled from COMBAT back aboard for repair or standby (DEL).", (int)sizeof(g_hint_tip_recall));
            lstrcpynA(g_hint_tip_mine,   "To evade enemy MISSILES, ACCELERATE and drop a MINE (SHIFT) to create a decoy target.", (int)sizeof(g_hint_tip_mine));
        } else {
            /* Задний/Передний вид (BACKSPACE) */
            lstrcpynA(g_hint_rear_view,
                      "\xC7\xE0\xE4\xED\xE8\xE9/\xCF\xE5\xF0\xE5\xE4\xED\xE8\xE9 \xE2\xE8\xE4 (BACKSPACE)",
                      (int)sizeof(g_hint_rear_view));
            /* Для стыковки держите нажатой КЛАВИШУ СТЫКОВКИ (/). */
            lstrcpynA(g_hint_dock,
                      "\xC4\xEB\xFF \xF1\xF2\xFB\xEA\xEE\xE2\xEA\xE8 \xE4\xE5\xF0\xE6\xE8\xF2\xE5 \xED\xE0\xE6\xE0\xF2\xEE\xE9 \xCA\xCB\xC0\xC2\xC8\xD8\xD3 \xD1\xD2\xDB\xCA\xCE\xC2\xCA\xC8 (/).",
                      (int)sizeof(g_hint_dock));
            /* Помеченный вражеский корабль может быть атакован РАКЕТОЙ (ENTER) или автоматическим боевым ДРОНОМ (INS). */
            lstrcpynA(g_hint_tip_attack,
                      "\xCF\xEE\xEC\xE5\xF7\xE5\xED\xED\xFB\xE9 \xE2\xF0\xE0\xE6\xE5\xF1\xEA\xE8\xE9 \xEA\xEE\xF0\xE0\xE1\xEB\xFC \xEC\xEE\xE6\xE5\xF2 \xE1\xFB\xF2\xFC \xE0\xF2\xE0\xEA\xEE\xE2\xE0\xED \xD0\xC0\xCA\xC5\xD2\xCE\xC9 (ENTER) \xE8\xEB\xE8 \xE0\xE2\xF2\xEE\xEC\xE0\xF2\xE8\xF7\xE5\xF1\xEA\xE8\xEC \xE1\xEE\xE5\xE2\xFB\xEC \xC4\xD0\xCE\xCD\xCE\xCC (INS).",
                      (int)sizeof(g_hint_tip_attack));
            /* Помеченный ДРОН может быть возвращен из БОЯ на борт для ремонта или ожидания (DEL). */
            lstrcpynA(g_hint_tip_recall,
                      "\xCF\xEE\xEC\xE5\xF7\xE5\xED\xED\xFB\xE9 \xC4\xD0\xCE\xCD \xEC\xEE\xE6\xE5\xF2 \xE1\xFB\xF2\xFC \xE2\xEE\xE7\xE2\xF0\xE0\xF9\xE5\xED \xE8\xE7 \xC1\xCE\xDF \xED\xE0 \xE1\xEE\xF0\xF2 \xE4\xEB\xFF \xF0\xE5\xEC\xEE\xED\xF2\xE0 \xE8\xEB\xE8 \xEE\xE6\xE8\xE4\xE0\xED\xE8\xFF (DEL).",
                      (int)sizeof(g_hint_tip_recall));
            /* Для ухода от вражеских РАКЕТ следует УСКОРИТЬСЯ и выпустить МИНУ (SHIFT), создав ложную цель. */
            lstrcpynA(g_hint_tip_mine,
                      "\xC4\xEB\xFF \xF3\xF5\xEE\xE4\xE0 \xEE\xF2 \xE2\xF0\xE0\xE6\xE5\xF1\xEA\xE8\xF5 \xD0\xC0\xCA\xC5\xD2 \xF1\xEB\xE5\xE4\xF3\xE5\xF2 \xD3\xD1\xCA\xCE\xD0\xC8\xD2\xDC\xD1\xDF \xE8 \xE2\xFB\xEF\xF3\xF1\xF2\xE8\xF2\xFC \xCC\xC8\xCD\xD3 (SHIFT), \xF1\xEE\xE7\xE4\xE0\xE2 \xEB\xEE\xE6\xED\xF3\xFE \xF6\xE5\xEB\xFC.",
                      (int)sizeof(g_hint_tip_mine));
        }
    } else {
        uint16_t b_rear   = get_profile_bind(&cfg, SP_ACT_REAR_VIEW);
        uint16_t b_dock   = get_profile_bind(&cfg, SP_ACT_DOCK);
        uint16_t b_msl    = get_profile_bind(&cfg, SP_ACT_FIRE_MISSILE);
        uint16_t b_drone  = get_profile_bind(&cfg, SP_ACT_LAUNCH_DRONE);
        uint16_t b_recall = get_profile_bind(&cfg, SP_ACT_RECALL_DRONE);
        uint16_t b_mine   = get_profile_bind(&cfg, SP_ACT_DROP_MINE);

        char k_rear[32], k_dock[32], k_msl[32], k_drone[32], k_recall[32], k_mine[32];
        format_bind_for_hint(b_rear, FALSE, k_rear, sizeof(k_rear));
        format_bind_for_hint(b_dock, TRUE, k_dock, sizeof(k_dock));
        format_bind_for_hint(b_msl, FALSE, k_msl, sizeof(k_msl));
        format_bind_for_hint(b_drone, FALSE, k_drone, sizeof(k_drone));
        format_bind_for_hint(b_recall, FALSE, k_recall, sizeof(k_recall));
        format_bind_for_hint(b_mine, FALSE, k_mine, sizeof(k_mine));

        if (G_ENG()) {
            if (b_rear == CTRL_BIND_NONE)
                lstrcpynA(g_hint_rear_view, "Rear/Front View", (int)sizeof(g_hint_rear_view));
            else
                _snprintf_s(g_hint_rear_view, sizeof(g_hint_rear_view), _TRUNCATE, "Rear/Front View (%s)", k_rear);
            _snprintf_s(g_hint_dock, sizeof(g_hint_dock), _TRUNCATE,
                        "To dock, hold the DOCKING KEY (%s).", k_dock);
            _snprintf_s(g_hint_tip_attack, sizeof(g_hint_tip_attack), _TRUNCATE,
                        "A targeted enemy ship can be attacked with a MISSILE (%s) or an automatic combat DRONE (%s).", k_msl, k_drone);
            _snprintf_s(g_hint_tip_recall, sizeof(g_hint_tip_recall), _TRUNCATE,
                        "A targeted DRONE can be recalled from COMBAT back aboard for repair or standby (%s).", k_recall);
            _snprintf_s(g_hint_tip_mine, sizeof(g_hint_tip_mine), _TRUNCATE,
                        "To evade enemy MISSILES, ACCELERATE and drop a MINE (%s) to create a decoy target.", k_mine);
        } else {
            if (b_rear == CTRL_BIND_NONE) {
                /* Задний/Передний вид */
                lstrcpynA(g_hint_rear_view,
                          "\xC7\xE0\xE4\xED\xE8\xE9/\xCF\xE5\xF0\xE5\xE4\xED\xE8\xE9 \xE2\xE8\xE4",
                          (int)sizeof(g_hint_rear_view));
            } else {
                /* Задний/Передний вид (%s) */
                _snprintf_s(g_hint_rear_view, sizeof(g_hint_rear_view), _TRUNCATE,
                            "\xC7\xE0\xE4\xED\xE8\xE9/\xCF\xE5\xF0\xE5\xE4\xED\xE8\xE9 \xE2\xE8\xE4 (%s)",
                            k_rear);
            }

            /* Для стыковки держите нажатой КЛАВИШУ СТЫКОВКИ (%s). */
            _snprintf_s(g_hint_dock, sizeof(g_hint_dock), _TRUNCATE,
                        "\xC4\xEB\xFF \xF1\xF2\xFB\xEA\xEE\xE2\xEA\xE8 \xE4\xE5\xF0\xE6\xE8\xF2\xE5 \xED\xE0\xE6\xE0\xF2\xEE\xE9 \xCA\xCB\xC0\xC2\xC8\xD8\xD3 \xD1\xD2\xDB\xCA\xCE\xC2\xCA\xC8 (%s).",
                        k_dock);

            /* Помеченный вражеский корабль может быть атакован РАКЕТОЙ (%s) или автоматическим боевым ДРОНОМ (%s). */
            _snprintf_s(g_hint_tip_attack, sizeof(g_hint_tip_attack), _TRUNCATE,
                        "\xCF\xEE\xEC\xE5\xF7\xE5\xED\xED\xFB\xE9 \xE2\xF0\xE0\xE6\xE5\xF1\xEA\xE8\xE9 \xEA\xEE\xF0\xE0\xE1\xEB\xFC \xEC\xEE\xE6\xE5\xF2 \xE1\xFB\xF2\xFC \xE0\xF2\xE0\xEA\xEE\xE2\xE0\xED \xD0\xC0\xCA\xC5\xD2\xCE\xC9 (%s) \xE8\xEB\xE8 \xE0\xE2\xF2\xEE\xEC\xE0\xF2\xE8\xF7\xE5\xF1\xEA\xE8\xEC \xE1\xEE\xE5\xE2\xFB\xEC \xC4\xD0\xCE\xCD\xCE\xCC (%s).",
                        k_msl, k_drone);

            /* Помеченный ДРОН может быть возвращен из БОЯ на борт для ремонта или ожидания (%s). */
            _snprintf_s(g_hint_tip_recall, sizeof(g_hint_tip_recall), _TRUNCATE,
                        "\xCF\xEE\xEC\xE5\xF7\xE5\xED\xED\xFB\xE9 \xC4\xD0\xCE\xCD \xEC\xEE\xE6\xE5\xF2 \xE1\xFB\xF2\xFC \xE2\xEE\xE7\xE2\xF0\xE0\xF9\xE5\xED \xE8\xE7 \xC1\xCE\xDF \xED\xE0 \xE1\xEE\xF0\xF2 \xE4\xEB\xFF \xF0\xE5\xEC\xEE\xED\xF2\xE0 \xE8\xEB\xE8 \xEE\xE6\xE8\xE4\xE0\xED\xE8\xFF (%s).",
                        k_recall);

            /* Для ухода от вражеских РАКЕТ следует УСКОРИТЬСЯ и выпустить МИНУ (%s), создав ложную цель. */
            _snprintf_s(g_hint_tip_mine, sizeof(g_hint_tip_mine), _TRUNCATE,
                        "\xC4\xEB\xFF \xF3\xF5\xEE\xE4\xE0 \xEE\xF2 \xE2\xF0\xE0\xE6\xE5\xF1\xEA\xE8\xF5 \xD0\xC0\xCA\xC5\xD2 \xF1\xEB\xE5\xE4\xF3\xE5\xF2 \xD3\xD1\xCA\xCE\xD0\xC8\xD2\xDC\xD1\xDF \xE8 \xE2\xFB\xEF\xF3\xF1\xF2\xE8\xF2\xFC \xCC\xC8\xCD\xD3 (%s), \xF1\xEE\xE7\xE4\xE0\xE2 \xEB\xEE\xE6\xED\xF3\xFE \xF6\xE5\xEB\xFC.",
                        k_mine);
        }
    }

    g_hints_formatted = TRUE;

    /* Обновляем живой буфер компьютера планеты/корабля (0x00457508) и HUD-строку (0x0049DA94) */
    char *shared_info = (char *)PV(0x00457508u);
    replace_substring_in_buf(shared_info, 5000u, prev_attack, g_hint_tip_attack);
    replace_substring_in_buf(shared_info, 5000u, prev_recall, g_hint_tip_recall);
    replace_substring_in_buf(shared_info, 5000u, prev_mine,   g_hint_tip_mine);

    char *hud_msg = (char *)PV(0x0049DA94u);
    replace_substring_in_buf(hud_msg, 240u, prev_dock,   g_hint_dock);
    replace_substring_in_buf(hud_msg, 240u, prev_attack, g_hint_tip_attack);
    replace_substring_in_buf(hud_msg, 240u, prev_recall, g_hint_tip_recall);
    replace_substring_in_buf(hud_msg, 240u, prev_mine,   g_hint_tip_mine);
}

typedef struct {
    uintptr_t   ru_addr;
    BYTE        len;
    BYTE        imm_off;
    BYTE        prefix[6];
    uint32_t    ru_imm;
    uint32_t    eng_imm;
    const char *buf_ptr;
} ParkanHintPatch;

void controls_hints_init_parkan(void)
{
    controls_hints_refresh();

    if (g_parkan_hints_patched)
        return;

    static const ParkanHintPatch patches_std[5] = {
        { 0x0040785Eu, 7, 3, { 0xC7, 0x45, 0xA8 },                         0x00447744u, 0x004466ECu, g_hint_rear_view  },
        { 0x00430D0Au, 5, 1, { 0x68 },                                     0x0044B44Cu, 0x00449954u, g_hint_dock       },
        { 0x0041F19Cu, 10, 6, { 0xC7, 0x85, 0x4C, 0xFE, 0xFF, 0xFF },     0x0044A63Cu, 0x00448BACu, g_hint_tip_attack },
        { 0x0041F1A6u, 10, 6, { 0xC7, 0x85, 0x50, 0xFE, 0xFF, 0xFF },     0x0044A5E8u, 0x00448B74u, g_hint_tip_recall },
        { 0x0041F1BAu, 10, 6, { 0xC7, 0x85, 0x58, 0xFE, 0xFF, 0xFF },     0x0044A500u, 0x00448B00u, g_hint_tip_mine   }
    };
    static const ParkanHintPatch patches_fe[5] = {
        { 0x00414808u, 5, 1, { 0x68 },                                     0x0043551Cu, 0x0043551Cu, g_hint_rear_view  },
        { 0x0040C115u, 5, 1, { 0x68 },                                     0x004349B4u, 0x004349B4u, g_hint_dock       },
        { 0x0040103Fu, 8, 4, { 0xC7, 0x44, 0x24, 0x5C },                   0x004335B0u, 0x004335B0u, g_hint_tip_attack },
        { 0x00401047u, 8, 4, { 0xC7, 0x44, 0x24, 0x60 },                   0x0043355Cu, 0x0043355Cu, g_hint_tip_recall },
        { 0x00401057u, 8, 4, { 0xC7, 0x44, 0x24, 0x68 },                   0x00433474u, 0x00433474u, g_hint_tip_mine   }
    };

    BOOL is_fe = game_is_first_edition();
    const ParkanHintPatch *patches = is_fe ? patches_fe : patches_std;

    /* Сначала проверяем все сигнатуры, затем патчим */
    for (int i = 0; i < 5; ++i) {
        MEMORY_BASIC_INFORMATION mbi;
        const BYTE *p = (const BYTE *)(is_fe ? patches[i].ru_addr : PV(patches[i].ru_addr));
        uint32_t want_imm = G_ENG() ? patches[i].eng_imm : patches[i].ru_imm;
        uint32_t got_imm = 0;
        if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
            return;
        if (memcmp(p, patches[i].prefix, patches[i].imm_off) != 0)
            return;
        memcpy(&got_imm, p + patches[i].imm_off, sizeof(got_imm));
        if (got_imm != want_imm)
            return;
    }

    for (int i = 0; i < 5; ++i) {
        BYTE *p = (BYTE *)(is_fe ? patches[i].ru_addr : PV(patches[i].ru_addr));
        DWORD old_prot = 0;
        if (VirtualProtect(p, patches[i].len, PAGE_EXECUTE_READWRITE, &old_prot)) {
            uint32_t ptr_val = (uint32_t)(uintptr_t)patches[i].buf_ptr;
            memcpy(p + patches[i].imm_off, &ptr_val, sizeof(ptr_val));
            VirtualProtect(p, patches[i].len, old_prot, &old_prot);
            FlushInstructionCache(GetCurrentProcess(), p, patches[i].len);
        }
    }

    g_parkan_hints_patched = TRUE;
}

typedef struct {
    char  *cur;
    char  *end;
    BOOL   overflow;
} TextBuilder;

static void tb_append_n(TextBuilder *tb, const char *s, size_t n)
{
    if (!tb || tb->overflow)
        return;
    if ((size_t)(tb->end - tb->cur) <= n) {
        tb->overflow = TRUE;
        return;
    }
    memcpy(tb->cur, s, n);
    tb->cur += n;
    *tb->cur = '\0';
}

static void tb_append(TextBuilder *tb, const char *s)
{
    if (!s)
        return;
    tb_append_n(tb, s, strlen(s));
}

static void tb_linef(TextBuilder *tb, const char *fmt, ...)
{
    if (!tb || tb->overflow)
        return;
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = _vsnprintf_s(tmp, sizeof(tmp), _TRUNCATE, fmt, ap);
    va_end(ap);
    if (n < 0) {
        tb->overflow = TRUE;
        return;
    }
    tb_append_n(tb, tmp, (size_t)n);
    tb_append_n(tb, "\r\n", 2);
}

static void tb_eq_row(TextBuilder *tb, int eq_end_col, const char *label, const char *rhs_fmt, ...)
{
    if (!tb || tb->overflow || !label)
        return;

    int label_len = (int)strlen(label);
    int eq_count = eq_end_col - (label_len + 1);
    if (eq_count < 2)
        eq_count = 2;
    if (eq_count > 64)
        eq_count = 64;

    char eq_buf[68];
    for (int i = 0; i < eq_count; ++i)
        eq_buf[i] = '=';
    eq_buf[eq_count] = '\0';

    char rhs[256];
    va_list ap;
    va_start(ap, rhs_fmt);
    int rn = _vsnprintf_s(rhs, sizeof(rhs), _TRUNCATE, rhs_fmt, ap);
    va_end(ap);
    if (rn < 0) {
        tb->overflow = TRUE;
        return;
    }

    tb_linef(tb, "%s %s   %s", label, eq_buf, rhs);
}

static int find_nth_tilde(const char *buf, int len, int nth)
{
    int count = 0;
    for (int i = 0; i < len; ++i) {
        if ((unsigned char)buf[i] == 0x7Eu) {
            ++count;
            if (count == nth)
                return i;
        }
    }
    return -1;
}

static int build_hlp_pages_4_to_13_eng(const ControlsConfig *cfg, char *out, size_t out_cap)
{
    TextBuilder tb;
    tb.cur = out;
    tb.end = out + out_cap;
    tb.overflow = FALSE;
    *tb.cur = '\0';

    const char *profile_name = (cfg->space_profile == CTRL_PROFILE_MODERN)
        ? "Modern" : "Custom";

    char k_pdown[32], k_pup[32], k_yleft[32], k_yright[32], k_rcw[32], k_rccw[32];
    char k_acc[32], k_dec[32], k_afb[32];
    char k_fire[32], k_msl[32], k_nxtmsl[32], k_mine[32], k_ldrn[32], k_rdrn[32];
    char k_auto[32], k_rear[32], k_tctr[32], k_tnxt[32], k_dock[32];
    char k_swap[32], k_wheel[32], k_manual[32];
    char k_mfd[7][32];

    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_PITCH_DOWN),    FALSE, k_pdown,  sizeof(k_pdown));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_PITCH_UP),      FALSE, k_pup,    sizeof(k_pup));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_YAW_LEFT),      FALSE, k_yleft,  sizeof(k_yleft));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_YAW_RIGHT),     FALSE, k_yright, sizeof(k_yright));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_ROLL_CW),       FALSE, k_rcw,    sizeof(k_rcw));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_ROLL_CCW),      FALSE, k_rccw,   sizeof(k_rccw));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_ACCEL),         FALSE, k_acc,    sizeof(k_acc));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_DECEL),         FALSE, k_dec,    sizeof(k_dec));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_AFTERBURN),     FALSE, k_afb,    sizeof(k_afb));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_FIRE_MAIN),     FALSE, k_fire,   sizeof(k_fire));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_FIRE_MISSILE),  FALSE, k_msl,    sizeof(k_msl));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_NEXT_MISSILE),  FALSE, k_nxtmsl, sizeof(k_nxtmsl));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_DROP_MINE),     FALSE, k_mine,   sizeof(k_mine));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_LAUNCH_DRONE),  FALSE, k_ldrn,   sizeof(k_ldrn));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_RECALL_DRONE),  FALSE, k_rdrn,   sizeof(k_rdrn));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_AUTOPILOT),     FALSE, k_auto,   sizeof(k_auto));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_REAR_VIEW),     FALSE, k_rear,   sizeof(k_rear));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_TARGET_CENTER), FALSE, k_tctr,   sizeof(k_tctr));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_TARGET_NEXT),   FALSE, k_tnxt,   sizeof(k_tnxt));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_DOCK),          TRUE,  k_dock,   sizeof(k_dock));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_PANEL_SWAP),    FALSE, k_swap,   sizeof(k_swap));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_ENG_WHEEL),     FALSE, k_wheel,  sizeof(k_wheel));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_MANUAL_FLIGHT), TRUE,  k_manual, sizeof(k_manual));

    BOOL mfd_default_f1_f7 = TRUE;
    for (int m = 0; m < 7; ++m) {
        uint16_t mc = get_profile_bind(cfg, SP_ACT_MFD_COMM + m);
        if (mc != (uint16_t)(0x3Bu + m))
            mfd_default_f1_f7 = FALSE;
        format_bind_for_hint(mc, FALSE, k_mfd[m], sizeof(k_mfd[m]));
    }

    /* Page 4: Part 1 */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "$1Part 1:$0  Controlling the PARKAN starship:");
    tb_linef(&tb, "");
    tb_linef(&tb, "     Active control profile: $1%s$0", profile_name);
    tb_linef(&tb, "");
    tb_linef(&tb, "   $2=>$1Semi-automatic mode$0 - ship turns are controlled with");
    tb_linef(&tb, "     the keyboard, while the mouse operates cockpit systems.");
    tb_linef(&tb, "");
    tb_linef(&tb, "   $2=>$1Manual flight$0 - ship turns are controlled with the mouse;");
    tb_linef(&tb, "     toggle this mode with the $1%s$0 key.", k_manual);
    tb_linef(&tb, "");
    tb_linef(&tb, "   $2=>$1Switch profile$0 - in $1Esc$0 -> Settings -> Controls.");
    tb_linef(&tb, "Active key assignments are described in detail below.");

    /* Page 5: %H_HAND.NGB, Part 1.1 */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "%%H_HAND.NGB");
    tb_linef(&tb, "$1Part 1.1:$0  Ship control mode.");
    tb_linef(&tb, "");
    tb_linef(&tb, "Profile: $1%s$0", profile_name);
    tb_linef(&tb, "");
    tb_eq_row(&tb, 31, "Manual flight (ON/OFF)", "$1%s$0", k_manual);
    tb_linef(&tb, "");
    tb_eq_row(&tb, 31, "Turning (manual mode)", "$1mouse$0");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 29, "Turning (normal mode)", "$1keyboard$0");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 31, "Cockpit panels & screens", "$1mouse$0");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 23, "Switch profile", "$1Esc$0 -> Settings");

    /* Page 6: Part 1.2 */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "$1Part 1.2:$0  Controlling the PARKAN starship: maneuvering.");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 40, "   Pitch down", "$1%s$0", k_pdown);
    tb_eq_row(&tb, 40, "   Pitch up", "$1%s$0", k_pup);
    tb_eq_row(&tb, 40, "   Turn left", "$1%s$0", k_yleft);
    tb_eq_row(&tb, 40, "   Turn right", "$1%s$0", k_yright);
    tb_eq_row(&tb, 40, "   Roll clockwise", "$1%s$0", k_rcw);
    tb_eq_row(&tb, 40, "   Roll counter-clockwise", "$1%s$0", k_rccw);
    tb_eq_row(&tb, 40, "   Increase speed", "$1%s$0", k_acc);
    tb_eq_row(&tb, 40, "   Decrease speed", "$1%s$0", k_dec);
    tb_eq_row(&tb, 40, "   Afterburner (boost)", "$1%s$0", k_afb);
    tb_eq_row(&tb, 40, "   Manual flight (mouse steering)", "$1%s$0", k_manual);

    /* Page 7: %H_MAIN.NGB, Part 1.3 */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "%%H_MAIN.NGB");
    tb_linef(&tb, "$1Part 1.3:$0  Controlling the PARKAN ship:");
    tb_linef(&tb, "                functional screens.");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 26, "Switch screens", "$1%s$0", k_swap);
    tb_linef(&tb, "");
    tb_eq_row(&tb, 26, "Screen modes", "$1%s$0",
              mfd_default_f1_f7 ? "F1 - F7" : "see next");
    tb_linef(&tb, "");
    tb_linef(&tb, "");
    tb_linef(&tb, "");
    tb_linef(&tb, "");
    tb_linef(&tb, "");
    tb_linef(&tb, "Screen button functions are described next.");

    /* Page 8: Part 1.3 Continued */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "$1Part 1.3:$0 Continued.");
    tb_linef(&tb, "");
    tb_linef(&tb, "");
    tb_linef(&tb, "      $1%s$0 - Communications with the selected ship", k_mfd[0]);
    tb_linef(&tb, "      $1%s$0 - PARKAN cargo holds ($1mouse$0 on screen)", k_mfd[1]);
    tb_linef(&tb, "      $1%s$0 - Interstellar navigation system ($1mouse$0 on screen)", k_mfd[2]);
    tb_linef(&tb, "      $1%s$0 - Interplanetary navigation system (for autopilot)", k_mfd[3]);
    tb_linef(&tb, "      $1%s$0 - Ship systems status (current damage)", k_mfd[4]);
    tb_linef(&tb, "      $1%s$0 - Selected ship status", k_mfd[5]);
    tb_linef(&tb, "      $1%s$0 - Main screen ($1RMB$0 on screen panel)", k_mfd[6]);

    /* Page 9: Part 1.4 & Part 1.5 */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "$1Part 1.4:$0  Controlling the PARKAN starship: weapons control.");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 37, "Fire (primary weapon)", "$1%s$0", k_fire);
    tb_eq_row(&tb, 37, "Launch missile", "$1%s$0 (when target locked)", k_msl);
    tb_eq_row(&tb, 37, "Switch missile type", "$1%s$0", k_nxtmsl);
    tb_eq_row(&tb, 37, "Drop decoy mine", "$1%s$0", k_mine);
    tb_linef(&tb, "");
    tb_linef(&tb, "$1Part 1.5:$0  Controlling the PARKAN starship: Drone control.");
    tb_linef(&tb, "");
    tb_linef(&tb, "$2Attention!$0 Drone operations require active radar power.");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 37, "Launch combat Drone", "$1%s$0 (when target locked)", k_ldrn);
    tb_eq_row(&tb, 37, "Recall combat Drone", "$1%s$0 (when Drone targeted)", k_rdrn);

    /* Page 10: %H_ENERG.NGB, Part 1.6 */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "$1Part 1.6:$0  Controlling the PARKAN starship:");
    tb_linef(&tb, "                energy distribution.");
    tb_linef(&tb, "%%H_ENERG.NGB");
    tb_linef(&tb, "PARKAN reactor power distribution is");
    tb_linef(&tb, "set via the $1energy wheel$0 or by clicking");
    tb_linef(&tb, "the $1mouse$0 on the cockpit indicator.");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 37, "Energy distribution wheel", "$1%s$0", k_wheel);
    tb_linef(&tb, "");
    tb_linef(&tb, "Hold the wheel button, point the cursor at the desired sector,");
    tb_linef(&tb, "and release the button to switch (cancel selection - $1Esc$0).");
    tb_linef(&tb, "");
    tb_linef(&tb, "All wheel energy modes are described on the next page.");

    /* Page 11: Part 1.6 Continued */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "$1Part 1.6:$0 Continued (wheel sectors $1%s$0):", k_wheel);
    tb_linef(&tb, "");
    tb_linef(&tb, "   $1Shield$0  - Power to SHIELD (Full defense)");
    tb_linef(&tb, "   $1Battle$0  - Power to SHIELD and GUN (Combat mode)");
    tb_linef(&tb, "   $1Gun$0     - Power to GUN (Destroy enemy)");
    tb_linef(&tb, "   $1Flight$0  - Power to ENGINE and SHIELD (Flight mode)");
    tb_linef(&tb, "   $1Engine$0  - Power to ENGINE (Max speed)");
    tb_linef(&tb, "   $1Hunting$0 - Power to GUN and RADAR (Attack mode)");
    tb_linef(&tb, "   $1Pursuit$0 - Power to RADAR and ENGINE (Chase mode)");
    tb_linef(&tb, "   $1Radar$0   - Power to RADAR (Search mode)");
    tb_linef(&tb, "   $1Balance$0 - Even power distribution (wheel center)");

    /* Page 12: Part 1.7 & Part 1.8 */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "$1Part 1.7:$0  Controlling the PARKAN starship: targeting.");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 37, "Lock target in crosshair", "$1%s$0", k_tctr);
    tb_eq_row(&tb, 37, "Select next target", "$1%s$0", k_tnxt);
    tb_linef(&tb, "");
    tb_linef(&tb, "$1Part 1.8:$0  Controlling the PARKAN starship: other functions.");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 37, "Autopilot ON/OFF", "$1%s$0 (when planet selected)", k_auto);
    tb_eq_row(&tb, 37, "Rear view ON/OFF", "$1%s$0", k_rear);
    tb_eq_row(&tb, 37, "Activate docking mode", "$1%s$0", k_dock);
    tb_eq_row(&tb, 37, "Pause, settings, quit game", "$1Esc$0");
    tb_linef(&tb, "");
    tb_linef(&tb, "All cockpit instruments can also be operated by clicking on screen.");

    /* Page 13: Addendum */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "Addendum: Controlling the PARKAN starship: tactical maneuvers.");
    tb_linef(&tb, "");
    tb_linef(&tb, "$11.$0 A targeted enemy ship can be attacked with a MISSILE ($1%s$0)", k_msl);
    tb_linef(&tb, "or an automatic combat DRONE ($1%s$0).", k_ldrn);
    tb_linef(&tb, "");
    tb_linef(&tb, "$12.$0 A targeted DRONE can be recalled from COMBAT back aboard for");
    tb_linef(&tb, "repair or standby ($1%s$0).", k_rdrn);
    tb_linef(&tb, "");
    tb_linef(&tb, "$13.$0 DOCKING with another ship ($1%s$0) or recovering DRONES aboard", k_dock);
    tb_linef(&tb, "must be performed at a low relative SPEED.");
    tb_linef(&tb, "");
    tb_linef(&tb, "$14.$0 To evade enemy MISSILES, ACCELERATE and drop a");
    tb_linef(&tb, "MINE ($1%s$0) to create a decoy target.", k_mine);

    if (tb.overflow)
        return -1;
    return (int)(tb.cur - out);
}

static int build_hlp_pages_4_to_13(const ControlsConfig *cfg, char *out, size_t out_cap)
{
    TextBuilder tb;
    tb.cur = out;
    tb.end = out + out_cap;
    tb.overflow = FALSE;
    *tb.cur = '\0';

    const char *profile_name = (cfg->space_profile == CTRL_PROFILE_MODERN)
        ? "\xD1\xEE\xE2\xF0\xE5\xEC\xE5\xED\xED\xEE\xE5"                     /* Современное */
        : "\xCF\xEE\xEB\xFC\xE7\xEE\xE2\xE0\xF2\xE5\xEB\xFC\xF1\xEA\xEE\xE5"; /* Пользовательское */

    char k_pdown[32], k_pup[32], k_yleft[32], k_yright[32], k_rcw[32], k_rccw[32];
    char k_acc[32], k_dec[32], k_afb[32];
    char k_fire[32], k_msl[32], k_nxtmsl[32], k_mine[32], k_ldrn[32], k_rdrn[32];
    char k_auto[32], k_rear[32], k_tctr[32], k_tnxt[32], k_dock[32];
    char k_swap[32], k_wheel[32], k_manual[32];
    char k_mfd[7][32];

    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_PITCH_DOWN),    FALSE, k_pdown,  sizeof(k_pdown));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_PITCH_UP),      FALSE, k_pup,    sizeof(k_pup));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_YAW_LEFT),      FALSE, k_yleft,  sizeof(k_yleft));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_YAW_RIGHT),     FALSE, k_yright, sizeof(k_yright));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_ROLL_CW),       FALSE, k_rcw,    sizeof(k_rcw));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_ROLL_CCW),      FALSE, k_rccw,   sizeof(k_rccw));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_ACCEL),         FALSE, k_acc,    sizeof(k_acc));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_DECEL),         FALSE, k_dec,    sizeof(k_dec));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_AFTERBURN),     FALSE, k_afb,    sizeof(k_afb));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_FIRE_MAIN),     FALSE, k_fire,   sizeof(k_fire));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_FIRE_MISSILE),  FALSE, k_msl,    sizeof(k_msl));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_NEXT_MISSILE),  FALSE, k_nxtmsl, sizeof(k_nxtmsl));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_DROP_MINE),     FALSE, k_mine,   sizeof(k_mine));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_LAUNCH_DRONE),  FALSE, k_ldrn,   sizeof(k_ldrn));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_RECALL_DRONE),  FALSE, k_rdrn,   sizeof(k_rdrn));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_AUTOPILOT),     FALSE, k_auto,   sizeof(k_auto));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_REAR_VIEW),     FALSE, k_rear,   sizeof(k_rear));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_TARGET_CENTER), FALSE, k_tctr,   sizeof(k_tctr));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_TARGET_NEXT),   FALSE, k_tnxt,   sizeof(k_tnxt));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_DOCK),          TRUE,  k_dock,   sizeof(k_dock));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_PANEL_SWAP),    FALSE, k_swap,   sizeof(k_swap));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_ENG_WHEEL),     FALSE, k_wheel,  sizeof(k_wheel));
    format_bind_for_hint(get_profile_bind(cfg, SP_ACT_MANUAL_FLIGHT), TRUE,  k_manual, sizeof(k_manual));

    BOOL mfd_default_f1_f7 = TRUE;
    for (int m = 0; m < 7; ++m) {
        uint16_t mc = get_profile_bind(cfg, SP_ACT_MFD_COMM + m);
        if (mc != (uint16_t)(0x3Bu + m))
            mfd_default_f1_f7 = FALSE;
        format_bind_for_hint(mc, FALSE, k_mfd[m], sizeof(k_mfd[m]));
    }

    /* === Страница 4: Часть 1 === */
    tb_append(&tb, "~\r\n");
    /* $1Часть 1:$0  Управление космическим кораблем PARKAN: */
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 1:$0  \xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xEA\xEE\xF1\xEC\xE8\xF7\xE5\xF1\xEA\xE8\xEC \xEA\xEE\xF0\xE0\xE1\xEB\xE5\xEC PARKAN:");
    tb_linef(&tb, "");
    /*      Активный профиль управления: $1%s$0 */
    tb_linef(&tb, "     \xC0\xEA\xF2\xE8\xE2\xED\xFB\xE9 \xEF\xF0\xEE\xF4\xE8\xEB\xFC \xF3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xFF: $1%s$0", profile_name);
    tb_linef(&tb, "");
    /*    $2=>$1Полуавтоматический режим$0 - повороты корабля осуществляются */
    tb_linef(&tb, "   $2=>$1\xCF\xEE\xEB\xF3\xE0\xE2\xF2\xEE\xEC\xE0\xF2\xE8\xF7\xE5\xF1\xEA\xE8\xE9 \xF0\xE5\xE6\xE8\xEC$0 - \xEF\xEE\xE2\xEE\xF0\xEE\xF2\xFB \xEA\xEE\xF0\xE0\xE1\xEB\xFF \xEE\xF1\xF3\xF9\xE5\xF1\xF2\xE2\xEB\xFF\xFE\xF2\xF1\xFF");
    /*      клавишами, а мышь используется для управления системами кабины. */
    tb_linef(&tb, "     \xEA\xEB\xE0\xE2\xE8\xF8\xE0\xEC\xE8, \xE0 \xEC\xFB\xF8\xFC \xE8\xF1\xEF\xEE\xEB\xFC\xE7\xF3\xE5\xF2\xF1\xFF \xE4\xEB\xFF \xF3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xFF \xF1\xE8\xF1\xF2\xE5\xEC\xE0\xEC\xE8 \xEA\xE0\xE1\xE8\xED\xFB.");
    tb_linef(&tb, "");
    /*    $2=>$1Ручное управление$0 - повороты корабля осуществляются мышью, */
    tb_linef(&tb, "   $2=>$1\xD0\xF3\xF7\xED\xEE\xE5 \xF3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5$0 - \xEF\xEE\xE2\xEE\xF0\xEE\xF2\xFB \xEA\xEE\xF0\xE0\xE1\xEB\xFF \xEE\xF1\xF3\xF9\xE5\xF1\xF2\xE2\xEB\xFF\xFE\xF2\xF1\xFF \xEC\xFB\xF8\xFC\xFE,");
    /*      переключение режима осуществляется по клавише $1%s$0. */
    tb_linef(&tb, "     \xEF\xE5\xF0\xE5\xEA\xEB\xFE\xF7\xE5\xED\xE8\xE5 \xF0\xE5\xE6\xE8\xEC\xE0 \xEE\xF1\xF3\xF9\xE5\xF1\xF2\xE2\xEB\xFF\xE5\xF2\xF1\xFF \xEF\xEE \xEA\xEB\xE0\xE2\xE8\xF8\xE5 $1%s$0.", k_manual);
    tb_linef(&tb, "");
    /*    $2=>$1Смена профиля$0 - в меню $1Esc$0 -> Настройки -> Управление. */
    tb_linef(&tb, "   $2=>$1\xD1\xEC\xE5\xED\xE0 \xEF\xF0\xEE\xF4\xE8\xEB\xFF$0 - \xE2 \xEC\xE5\xED\xFE $1Esc$0 -> \xCD\xE0\xF1\xF2\xF0\xEE\xE9\xEA\xE8 -> \xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5.");
    /* Назначение активных кнопок подробно описано далее. */
    tb_linef(&tb, "\xCD\xE0\xE7\xED\xE0\xF7\xE5\xED\xE8\xE5 \xE0\xEA\xF2\xE8\xE2\xED\xFB\xF5 \xEA\xED\xEE\xEF\xEE\xEA \xEF\xEE\xE4\xF0\xEE\xE1\xED\xEE \xEE\xEF\xE8\xF1\xE0\xED\xEE \xE4\xE0\xEB\xE5\xE5.");

    /* === Страница 5: %H_HAND.NGB, Часть 1.1 (строки слева от картинки <= 43 симв.) === */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "%%H_HAND.NGB");
    /* $1Часть 1.1:$0  Режим управления кораблем. */
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 1.1:$0  \xD0\xE5\xE6\xE8\xEC \xF3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xFF \xEA\xEE\xF0\xE0\xE1\xEB\xE5\xEC.");
    tb_linef(&tb, "");
    /* Профиль: $1%s$0 */
    tb_linef(&tb, "\xCF\xF0\xEE\xF4\xE8\xEB\xFC: $1%s$0", profile_name);
    tb_linef(&tb, "");
    /* Ручное управление (ВКЛ/ВЫКЛ) ==   $1%s$0 */
    tb_eq_row(&tb, 31, "\xD0\xF3\xF7\xED\xEE\xE5 \xF3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 (\xC2\xCA\xCB/\xC2\xDB\xCA\xCB)", "$1%s$0", k_manual);
    tb_linef(&tb, "");
    /* Повороты (ручной режим) =======   $1мышь$0 */
    tb_eq_row(&tb, 31, "\xCF\xEE\xE2\xEE\xF0\xEE\xF2\xFB (\xF0\xF3\xF7\xED\xEE\xE9 \xF0\xE5\xE6\xE8\xEC)", "$1\xEC\xFB\xF8\xFC$0");
    tb_linef(&tb, "");
    /* Повороты (обычный режим) ====   $1клавиатура$0 */
    tb_eq_row(&tb, 29, "\xCF\xEE\xE2\xEE\xF0\xEE\xF2\xFB (\xEE\xE1\xFB\xF7\xED\xFB\xE9 \xF0\xE5\xE6\xE8\xEC)", "$1\xEA\xEB\xE0\xE2\xE8\xE0\xF2\xF3\xF0\xE0$0");
    tb_linef(&tb, "");
    /* Приборы и экраны кабины =======   $1мышь$0 */
    tb_eq_row(&tb, 31, "\xCF\xF0\xE8\xE1\xEE\xF0\xFB \xE8 \xFD\xEA\xF0\xE0\xED\xFB \xEA\xE0\xE1\xE8\xED\xFB", "$1\xEC\xFB\xF8\xFC$0");
    tb_linef(&tb, "");
    /* Смена профиля =========   $1Esc$0 -> Настройки */
    tb_eq_row(&tb, 23, "\xD1\xEC\xE5\xED\xE0 \xEF\xF0\xEE\xF4\xE8\xEB\xFF", "$1Esc$0 -> \xCD\xE0\xF1\xF2\xF0\xEE\xE9\xEA\xE8");

    /* === Страница 6: Часть 1.2 (маневрирование, 10 привязок) === */
    tb_append(&tb, "~\r\n");
    /* $1Часть 1.2:$0  Управление космическим кораблем PARKAN: маневрирование. */
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 1.2:$0  \xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xEA\xEE\xF1\xEC\xE8\xF7\xE5\xF1\xEA\xE8\xEC \xEA\xEE\xF0\xE0\xE1\xEB\xE5\xEC PARKAN: \xEC\xE0\xED\xE5\xE2\xF0\xE8\xF0\xEE\xE2\xE0\xED\xE8\xE5.");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 40, "   \xCF\xEE\xE2\xEE\xF0\xEE\xF2 \xE2\xED\xE8\xE7", "$1%s$0", k_pdown);
    tb_eq_row(&tb, 40, "   \xCF\xEE\xE2\xEE\xF0\xEE\xF2 \xE2\xE2\xE5\xF0\xF5", "$1%s$0", k_pup);
    tb_eq_row(&tb, 40, "   \xCF\xEE\xE2\xEE\xF0\xEE\xF2 \xE2\xEB\xE5\xE2\xEE", "$1%s$0", k_yleft);
    tb_eq_row(&tb, 40, "   \xCF\xEE\xE2\xEE\xF0\xEE\xF2 \xE2\xEF\xF0\xE0\xE2\xEE", "$1%s$0", k_yright);
    tb_eq_row(&tb, 40, "   \xC2\xF0\xE0\xF9\xE5\xED\xE8\xE5 \xEF\xEE \xF7\xE0\xF1\xEE\xE2\xEE\xE9 \xF1\xF2\xF0\xE5\xEB\xEA\xE5", "$1%s$0", k_rcw);
    tb_eq_row(&tb, 40, "   \xC2\xF0\xE0\xF9\xE5\xED\xE8\xE5 \xEF\xF0\xEE\xF2\xE8\xE2 \xF7\xE0\xF1\xEE\xE2\xEE\xE9 \xF1\xF2\xF0\xE5\xEB\xEA\xE8", "$1%s$0", k_rccw);
    tb_eq_row(&tb, 40, "   \xD3\xE2\xE5\xEB\xE8\xF7\xE5\xED\xE8\xE5 \xF1\xEA\xEE\xF0\xEE\xF1\xF2\xE8", "$1%s$0", k_acc);
    tb_eq_row(&tb, 40, "   \xD3\xEC\xE5\xED\xFC\xF8\xE5\xED\xE8\xE5 \xF1\xEA\xEE\xF0\xEE\xF1\xF2\xE8", "$1%s$0", k_dec);
    tb_eq_row(&tb, 40, "   \xD4\xEE\xF0\xF1\xE0\xE6 (\xFD\xEA\xF1\xF2\xF0\xE5\xEC\xE0\xEB\xFC\xED\xEE\xE5 \xF3\xF1\xEA\xEE\xF0\xE5\xED\xE8\xE5)", "$1%s$0", k_afb);
    tb_eq_row(&tb, 40, "   \xD0\xF3\xF7\xED\xEE\xE5 \xF3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 (\xEF\xEE\xE2\xEE\xF0\xEE\xF2\xFB \xEC\xFB\xF8\xFC\xFE)", "$1%s$0", k_manual);

    /* === Страница 7: %H_MAIN.NGB, Часть 1.3 (строки слева от картинки <= 43 симв.) === */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "%%H_MAIN.NGB");
    /* $1Часть 1.3:$0  Управление кораблем PARKAN: */
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 1.3:$0  \xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xEA\xEE\xF0\xE0\xE1\xEB\xE5\xEC PARKAN:");
    /*                 функциональные экраны. */
    tb_linef(&tb, "                \xF4\xF3\xED\xEA\xF6\xE8\xEE\xED\xE0\xEB\xFC\xED\xFB\xE5 \xFD\xEA\xF0\xE0\xED\xFB.");
    tb_linef(&tb, "");
    /* Переключение экранов =====   $1%s$0 */
    tb_eq_row(&tb, 26, "\xCF\xE5\xF0\xE5\xEA\xEB\xFE\xF7\xE5\xED\xE8\xE5 \xFD\xEA\xF0\xE0\xED\xEE\xE2", "$1%s$0", k_swap);
    tb_linef(&tb, "");
    /* Режимы экрана ============   $1F1 - F7$0 / $1см. далее$0 */
    tb_eq_row(&tb, 26, "\xD0\xE5\xE6\xE8\xEC\xFB \xFD\xEA\xF0\xE0\xED\xE0", "$1%s$0",
              mfd_default_f1_f7 ? "F1 - F7" : "\xF1\xEC. \xE4\xE0\xEB\xE5\xE5");
    tb_linef(&tb, "");
    tb_linef(&tb, "");
    tb_linef(&tb, "");
    tb_linef(&tb, "");
    tb_linef(&tb, "");
    /* Назначение кнопок экранов описано далее. */
    tb_linef(&tb, "\xCD\xE0\xE7\xED\xE0\xF7\xE5\xED\xE8\xE5 \xEA\xED\xEE\xEF\xEE\xEA \xFD\xEA\xF0\xE0\xED\xEE\xE2 \xEE\xEF\xE8\xF1\xE0\xED\xEE \xE4\xE0\xEB\xE5\xE5.");

    /* === Страница 8: Часть 1.3 Продолжение === */
    tb_append(&tb, "~\r\n");
    /* $1Часть 1.3:$0 Продолжение. */
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 1.3:$0 \xCF\xF0\xEE\xE4\xEE\xEB\xE6\xE5\xED\xE8\xE5.");
    tb_linef(&tb, "");
    tb_linef(&tb, "");
    /*       $1%s$0 - Сеанс связи между PARKAN и выбранным кораблем */
    tb_linef(&tb, "      $1%s$0 - \xD1\xE5\xE0\xED\xF1 \xF1\xE2\xFF\xE7\xE8 \xEC\xE5\xE6\xE4\xF3 PARKAN \xE8 \xE2\xFB\xE1\xF0\xE0\xED\xED\xFB\xEC \xEA\xEE\xF0\xE0\xE1\xEB\xE5\xEC", k_mfd[0]);
    /*       $1%s$0 - Содержимое трюмов PARKAN ($1мышь$0 на экране) */
    tb_linef(&tb, "      $1%s$0 - \xD1\xEE\xE4\xE5\xF0\xE6\xE8\xEC\xEE\xE5 \xF2\xF0\xFE\xEC\xEE\xE2 PARKAN ($1\xEC\xFB\xF8\xFC$0 \xED\xE0 \xFD\xEA\xF0\xE0\xED\xE5)", k_mfd[1]);
    /*       $1%s$0 - Система межзвездной навигации ($1мышь$0 на экране) */
    tb_linef(&tb, "      $1%s$0 - \xD1\xE8\xF1\xF2\xE5\xEC\xE0 \xEC\xE5\xE6\xE7\xE2\xE5\xE7\xE4\xED\xEE\xE9 \xED\xE0\xE2\xE8\xE3\xE0\xF6\xE8\xE8 ($1\xEC\xFB\xF8\xFC$0 \xED\xE0 \xFD\xEA\xF0\xE0\xED\xE5)", k_mfd[2]);
    /*       $1%s$0 - Система межпланетной навигации (для автопилота) */
    tb_linef(&tb, "      $1%s$0 - \xD1\xE8\xF1\xF2\xE5\xEC\xE0 \xEC\xE5\xE6\xEF\xEB\xE0\xED\xE5\xF2\xED\xEE\xE9 \xED\xE0\xE2\xE8\xE3\xE0\xF6\xE8\xE8 (\xE4\xEB\xFF \xE0\xE2\xF2\xEE\xEF\xE8\xEB\xEE\xF2\xE0)", k_mfd[3]);
    /*       $1%s$0 - Состояние систем корабля (текущие повреждения) */
    tb_linef(&tb, "      $1%s$0 - \xD1\xEE\xF1\xF2\xEE\xFF\xED\xE8\xE5 \xF1\xE8\xF1\xF2\xE5\xEC \xEA\xEE\xF0\xE0\xE1\xEB\xFF (\xF2\xE5\xEA\xF3\xF9\xE8\xE5 \xEF\xEE\xE2\xF0\xE5\xE6\xE4\xE5\xED\xE8\xFF)", k_mfd[4]);
    /*       $1%s$0 - Состояние выбранного корабля */
    tb_linef(&tb, "      $1%s$0 - \xD1\xEE\xF1\xF2\xEE\xFF\xED\xE8\xE5 \xE2\xFB\xE1\xF0\xE0\xED\xED\xEE\xE3\xEE \xEA\xEE\xF0\xE0\xE1\xEB\xFF", k_mfd[5]);
    /*       $1%s$0 - Вызов базового экрана ($1ПКМ$0 по панели экрана) */
    tb_linef(&tb, "      $1%s$0 - \xC2\xFB\xE7\xEE\xE2 \xE1\xE0\xE7\xEE\xE2\xEE\xE3\xEE \xFD\xEA\xF0\xE0\xED\xE0 ($1\xCF\xCA\xCC$0 \xEF\xEE \xEF\xE0\xED\xE5\xEB\xE8 \xFD\xEA\xF0\xE0\xED\xE0)", k_mfd[6]);

    /* === Страница 9: Часть 1.4 и Часть 1.5 (вооружение и Дроны) === */
    tb_append(&tb, "~\r\n");
    /* $1Часть 1.4:$0  Управление космическим кораблем PARKAN: управление вооружением. */
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 1.4:$0  \xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xEA\xEE\xF1\xEC\xE8\xF7\xE5\xF1\xEA\xE8\xEC \xEA\xEE\xF0\xE0\xE1\xEB\xE5\xEC PARKAN: \xF3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xE2\xEE\xEE\xF0\xF3\xE6\xE5\xED\xE8\xE5\xEC.");
    tb_linef(&tb, "");
    /* Огонь (основное оружие) =============   $1%s$0 */
    tb_eq_row(&tb, 37, "\xCE\xE3\xEE\xED\xFC (\xEE\xF1\xED\xEE\xE2\xED\xEE\xE5 \xEE\xF0\xF3\xE6\xE8\xE5)", "$1%s$0", k_fire);
    /* Запуск ракеты =======================   $1%s$0 (если помечена цель) */
    tb_eq_row(&tb, 37, "\xC7\xE0\xEF\xF3\xF1\xEA \xF0\xE0\xEA\xE5\xF2\xFB", "$1%s$0 (\xE5\xF1\xEB\xE8 \xEF\xEE\xEC\xE5\xF7\xE5\xED\xE0 \xF6\xE5\xEB\xFC)", k_msl);
    /* Переключение типа ракет =============   $1%s$0 */
    tb_eq_row(&tb, 37, "\xCF\xE5\xF0\xE5\xEA\xEB\xFE\xF7\xE5\xED\xE8\xE5 \xF2\xE8\xEF\xE0 \xF0\xE0\xEA\xE5\xF2", "$1%s$0", k_nxtmsl);
    /* Сброс мины ==========================   $1%s$0 */
    tb_eq_row(&tb, 37, "\xD1\xE1\xF0\xEE\xF1 \xEC\xE8\xED\xFB", "$1%s$0", k_mine);
    tb_linef(&tb, "");
    /* $1Часть 1.5:$0  Управление космическим кораблем PARKAN: управление Дронами. */
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 1.5:$0  \xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xEA\xEE\xF1\xEC\xE8\xF7\xE5\xF1\xEA\xE8\xEC \xEA\xEE\xF0\xE0\xE1\xEB\xE5\xEC PARKAN: \xF3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xC4\xF0\xEE\xED\xE0\xEC\xE8.");
    tb_linef(&tb, "");
    /* $2Внимание!$0 Операции с Дронами требуют одновременного использования радара. */
    tb_linef(&tb, "$2\xC2\xED\xE8\xEC\xE0\xED\xE8\xE5!$0 \xCE\xEF\xE5\xF0\xE0\xF6\xE8\xE8 \xF1 \xC4\xF0\xEE\xED\xE0\xEC\xE8 \xF2\xF0\xE5\xE1\xF3\xFE\xF2 \xEE\xE4\xED\xEE\xE2\xF0\xE5\xEC\xE5\xED\xED\xEE\xE3\xEE \xE8\xF1\xEF\xEE\xEB\xFC\xE7\xEE\xE2\xE0\xED\xE8\xFF \xF0\xE0\xE4\xE0\xF0\xE0.");
    tb_linef(&tb, "");
    /* Запуск боевого Дрона ================   $1%s$0 (если помечена цель) */
    tb_eq_row(&tb, 37, "\xC7\xE0\xEF\xF3\xF1\xEA \xE1\xEE\xE5\xE2\xEE\xE3\xEE \xC4\xF0\xEE\xED\xE0", "$1%s$0 (\xE5\xF1\xEB\xE8 \xEF\xEE\xEC\xE5\xF7\xE5\xED\xE0 \xF6\xE5\xEB\xFC)", k_ldrn);
    /* Возврат боевого Дрона ===============   $1%s$0 (если помечен Дрон) */
    tb_eq_row(&tb, 37, "\xC2\xEE\xE7\xE2\xF0\xE0\xF2 \xE1\xEE\xE5\xE2\xEE\xE3\xEE \xC4\xF0\xEE\xED\xE0", "$1%s$0 (\xE5\xF1\xEB\xE8 \xEF\xEE\xEC\xE5\xF7\xE5\xED \xC4\xF0\xEE\xED)", k_rdrn);

    /* === Страница 10: %H_ENERG.NGB, Часть 1.6 (3 строки рядом с картинкой <= 42 симв.) === */
    tb_append(&tb, "~\r\n");
    /* $1Часть 1.6:$0  Управление космическим кораблем PARKAN: */
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 1.6:$0  \xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xEA\xEE\xF1\xEC\xE8\xF7\xE5\xF1\xEA\xE8\xEC \xEA\xEE\xF0\xE0\xE1\xEB\xE5\xEC PARKAN:");
    /*                 распределение энергии. */
    tb_linef(&tb, "                \xF0\xE0\xF1\xEF\xF0\xE5\xE4\xE5\xEB\xE5\xED\xE8\xE5 \xFD\xED\xE5\xF0\xE3\xE8\xE8.");
    tb_linef(&tb, "%%H_ENERG.NGB");
    /* Распределение энергии реактора PARKAN */
    tb_linef(&tb, "\xD0\xE0\xF1\xEF\xF0\xE5\xE4\xE5\xEB\xE5\xED\xE8\xE5 \xFD\xED\xE5\xF0\xE3\xE8\xE8 \xF0\xE5\xE0\xEA\xF2\xEE\xF0\xE0 PARKAN");
    /* задается через $1колесо энергии$0 или */
    tb_linef(&tb, "\xE7\xE0\xE4\xE0\xE5\xF2\xF1\xFF \xF7\xE5\xF0\xE5\xE7 $1\xEA\xEE\xEB\xE5\xF1\xEE \xFD\xED\xE5\xF0\xE3\xE8\xE8$0 \xE8\xEB\xE8");
    /* кликом $1мыши$0 по индикатору в кабине. */
    tb_linef(&tb, "\xEA\xEB\xE8\xEA\xEE\xEC $1\xEC\xFB\xF8\xE8$0 \xEF\xEE \xE8\xED\xE4\xE8\xEA\xE0\xF2\xEE\xF0\xF3 \xE2 \xEA\xE0\xE1\xE8\xED\xE5.");
    tb_linef(&tb, "");
    /* Колесо распределения энергии ========   $1%s$0 */
    tb_eq_row(&tb, 37, "\xCA\xEE\xEB\xE5\xF1\xEE \xF0\xE0\xF1\xEF\xF0\xE5\xE4\xE5\xEB\xE5\xED\xE8\xFF \xFD\xED\xE5\xF0\xE3\xE8\xE8", "$1%s$0", k_wheel);
    tb_linef(&tb, "");
    /* Удерживайте кнопку колеса, наведите курсор на нужный сектор и */
    tb_linef(&tb, "\xD3\xE4\xE5\xF0\xE6\xE8\xE2\xE0\xE9\xF2\xE5 \xEA\xED\xEE\xEF\xEA\xF3 \xEA\xEE\xEB\xE5\xF1\xE0, \xED\xE0\xE2\xE5\xE4\xE8\xF2\xE5 \xEA\xF3\xF0\xF1\xEE\xF0 \xED\xE0 \xED\xF3\xE6\xED\xFB\xE9 \xF1\xE5\xEA\xF2\xEE\xF0 \xE8");
    /* отпустите кнопку для переключения (отмена выбора - $1Esc$0). */
    tb_linef(&tb, "\xEE\xF2\xEF\xF3\xF1\xF2\xE8\xF2\xE5 \xEA\xED\xEE\xEF\xEA\xF3 \xE4\xEB\xFF \xEF\xE5\xF0\xE5\xEA\xEB\xFE\xF7\xE5\xED\xE8\xFF (\xEE\xF2\xEC\xE5\xED\xE0 \xE2\xFB\xE1\xEE\xF0\xE0 - $1Esc$0).");
    tb_linef(&tb, "");
    /* Описание всех режимов колеса приведено далее. */
    tb_linef(&tb, "\xCE\xEF\xE8\xF1\xE0\xED\xE8\xE5 \xE2\xF1\xE5\xF5 \xF0\xE5\xE6\xE8\xEC\xEE\xE2 \xEA\xEE\xEB\xE5\xF1\xE0 \xEF\xF0\xE8\xE2\xE5\xE4\xE5\xED\xEE \xE4\xE0\xEB\xE5\xE5.");

    /* === Страница 11: Часть 1.6 Продолжение (9 секторов колеса) === */
    tb_append(&tb, "~\r\n");
    /* $1Часть 1.6:$0 Продолжение (секторы колеса $1%s$0): */
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 1.6:$0 \xCF\xF0\xEE\xE4\xEE\xEB\xE6\xE5\xED\xE8\xE5 (\xF1\xE5\xEA\xF2\xEE\xF0\xFB \xEA\xEE\xEB\xE5\xF1\xE0 $1%s$0):", k_wheel);
    tb_linef(&tb, "");
    /*    $1Защита$0    - Энергия на ЗАЩИТУ (SHIELD - Глухая оборона) */
    tb_linef(&tb, "   $1\xC7\xE0\xF9\xE8\xF2\xE0$0    - \xDD\xED\xE5\xF0\xE3\xE8\xFF \xED\xE0 \xC7\xC0\xD9\xC8\xD2\xD3 (SHIELD - \xC3\xEB\xF3\xF5\xE0\xFF \xEE\xE1\xEE\xF0\xEE\xED\xE0)");
    /*    $1Бой$0       - Энергия на ЗАЩИТУ и ПУШКУ (BATTLE - Боевой режим) */
    tb_linef(&tb, "   $1\xC1\xEE\xE9$0       - \xDD\xED\xE5\xF0\xE3\xE8\xFF \xED\xE0 \xC7\xC0\xD9\xC8\xD2\xD3 \xE8 \xCF\xD3\xD8\xCA\xD3 (BATTLE - \xC1\xEE\xE5\xE2\xEE\xE9 \xF0\xE5\xE6\xE8\xEC)");
    /*    $1Оружие$0    - Энергия на ПУШКУ (GUN - Уничтожение противника) */
    tb_linef(&tb, "   $1\xCE\xF0\xF3\xE6\xE8\xE5$0    - \xDD\xED\xE5\xF0\xE3\xE8\xFF \xED\xE0 \xCF\xD3\xD8\xCA\xD3 (GUN - \xD3\xED\xE8\xF7\xF2\xEE\xE6\xE5\xED\xE8\xE5 \xEF\xF0\xEE\xF2\xE8\xE2\xED\xE8\xEA\xE0)");
    /*    $1Полет$0     - Энергия на ДВИГАТЕЛЬ и ЗАЩИТУ (FLIGHT - Полетный режим) */
    tb_linef(&tb, "   $1\xCF\xEE\xEB\xE5\xF2$0     - \xDD\xED\xE5\xF0\xE3\xE8\xFF \xED\xE0 \xC4\xC2\xC8\xC3\xC0\xD2\xC5\xCB\xDC \xE8 \xC7\xC0\xD9\xC8\xD2\xD3 (FLIGHT - \xCF\xEE\xEB\xE5\xF2\xED\xFB\xE9 \xF0\xE5\xE6\xE8\xEC)");
    /*    $1Двигатель$0 - Энергия на ДВИГАТЕЛЬ (ENGINE - Макс. скорость) */
    tb_linef(&tb, "   $1\xC4\xE2\xE8\xE3\xE0\xF2\xE5\xEB\xFC$0 - \xDD\xED\xE5\xF0\xE3\xE8\xFF \xED\xE0 \xC4\xC2\xC8\xC3\xC0\xD2\xC5\xCB\xDC (ENGINE - \xCC\xE0\xEA\xF1. \xF1\xEA\xEE\xF0\xEE\xF1\xF2\xFC)");
    /*    $1Охота$0     - Энергия на ПУШКУ и РАДАР (HUNTING - Нападение) */
    tb_linef(&tb, "   $1\xCE\xF5\xEE\xF2\xE0$0     - \xDD\xED\xE5\xF0\xE3\xE8\xFF \xED\xE0 \xCF\xD3\xD8\xCA\xD3 \xE8 \xD0\xC0\xC4\xC0\xD0 (HUNTING - \xCD\xE0\xEF\xE0\xE4\xE5\xED\xE8\xE5)");
    /*    $1Погоня$0    - Энергия на РАДАР и ДВИГАТЕЛЬ (PURSUIT - Преследование) */
    tb_linef(&tb, "   $1\xCF\xEE\xE3\xEE\xED\xFF$0    - \xDD\xED\xE5\xF0\xE3\xE8\xFF \xED\xE0 \xD0\xC0\xC4\xC0\xD0 \xE8 \xC4\xC2\xC8\xC3\xC0\xD2\xC5\xCB\xDC (PURSUIT - \xCF\xF0\xE5\xF1\xEB\xE5\xE4\xEE\xE2\xE0\xED\xE8\xE5)");
    /*    $1Радар$0     - Энергия на РАДАР (RADAR - Режим поиска) */
    tb_linef(&tb, "   $1\xD0\xE0\xE4\xE0\xF0$0     - \xDD\xED\xE5\xF0\xE3\xE8\xFF \xED\xE0 \xD0\xC0\xC4\xC0\xD0 (RADAR - \xD0\xE5\xE6\xE8\xEC \xEF\xEE\xE8\xF1\xEA\xE0)");
    /*    $1Баланс$0    - Равномерное распределение энергии (центр колеса) */
    tb_linef(&tb, "   $1\xC1\xE0\xEB\xE0\xED\xF1$0    - \xD0\xE0\xE2\xED\xEE\xEC\xE5\xF0\xED\xEE\xE5 \xF0\xE0\xF1\xEF\xF0\xE5\xE4\xE5\xEB\xE5\xED\xE8\xE5 \xFD\xED\xE5\xF0\xE3\xE8\xE8 (\xF6\xE5\xED\xF2\xF0 \xEA\xEE\xEB\xE5\xF1\xE0)");

    /* === Страница 12: Часть 1.7 и Часть 1.8 === */
    tb_append(&tb, "~\r\n");
    /* $1Часть 1.7:$0  Управление космическим кораблем PARKAN: целеуказание. */
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 1.7:$0  \xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xEA\xEE\xF1\xEC\xE8\xF7\xE5\xF1\xEA\xE8\xEC \xEA\xEE\xF0\xE0\xE1\xEB\xE5\xEC PARKAN: \xF6\xE5\xEB\xE5\xF3\xEA\xE0\xE7\xE0\xED\xE8\xE5.");
    tb_linef(&tb, "");
    /* Захват цели перед прицелом ==========   $1%s$0 */
    tb_eq_row(&tb, 37, "\xC7\xE0\xF5\xE2\xE0\xF2 \xF6\xE5\xEB\xE8 \xEF\xE5\xF0\xE5\xE4 \xEF\xF0\xE8\xF6\xE5\xEB\xEE\xEC", "$1%s$0", k_tctr);
    /* Выбор следующей цели ================   $1%s$0 */
    tb_eq_row(&tb, 37, "\xC2\xFB\xE1\xEE\xF0 \xF1\xEB\xE5\xE4\xF3\xFE\xF9\xE5\xE9 \xF6\xE5\xEB\xE8", "$1%s$0", k_tnxt);
    tb_linef(&tb, "");
    /* $1Часть 1.8:$0  Управление космическим кораблем PARKAN: прочие функции. */
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 1.8:$0  \xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xEA\xEE\xF1\xEC\xE8\xF7\xE5\xF1\xEA\xE8\xEC \xEA\xEE\xF0\xE0\xE1\xEB\xE5\xEC PARKAN: \xEF\xF0\xEE\xF7\xE8\xE5 \xF4\xF3\xED\xEA\xF6\xE8\xE8.");
    tb_linef(&tb, "");
    /* Автопилот ВКЛ/ВЫКЛ ==================   $1%s$0 (если задана планета) */
    tb_eq_row(&tb, 37, "\xC0\xE2\xF2\xEE\xEF\xE8\xEB\xEE\xF2 \xC2\xCA\xCB/\xC2\xDB\xCA\xCB", "$1%s$0 (\xE5\xF1\xEB\xE8 \xE7\xE0\xE4\xE0\xED\xE0 \xEF\xEB\xE0\xED\xE5\xF2\xE0)", k_auto);
    /* Задний вид ВКЛ/ВЫКЛ =================   $1%s$0 */
    tb_eq_row(&tb, 37, "\xC7\xE0\xE4\xED\xE8\xE9 \xE2\xE8\xE4 \xC2\xCA\xCB/\xC2\xDB\xCA\xCB", "$1%s$0", k_rear);
    /* Активация режима стыковки ===========   $1%s$0 */
    tb_eq_row(&tb, 37, "\xC0\xEA\xF2\xE8\xE2\xE0\xF6\xE8\xFF \xF0\xE5\xE6\xE8\xEC\xE0 \xF1\xF2\xFB\xEA\xEE\xE2\xEA\xE8", "$1%s$0", k_dock);
    /* Пауза, настройки, выход из игры =====   $1Esc$0 */
    tb_eq_row(&tb, 37, "\xCF\xE0\xF3\xE7\xE0, \xED\xE0\xF1\xF2\xF0\xEE\xE9\xEA\xE8, \xE2\xFB\xF5\xEE\xE4 \xE8\xE7 \xE8\xE3\xF0\xFB", "$1Esc$0");
    tb_linef(&tb, "");
    /* Все приборы кабины также доступны нажатием мыши на рабочем экране. */
    tb_linef(&tb, "\xC2\xF1\xE5 \xEF\xF0\xE8\xE1\xEE\xF0\xFB \xEA\xE0\xE1\xE8\xED\xFB \xF2\xE0\xEA\xE6\xE5 \xE4\xEE\xF1\xF2\xF3\xEF\xED\xFB \xED\xE0\xE6\xE0\xF2\xE8\xE5\xEC \xEC\xFB\xF8\xE8 \xED\xE0 \xF0\xE0\xE1\xEE\xF7\xE5\xEC \xFD\xEA\xF0\xE0\xED\xE5.");

    /* === Страница 13: Дополнение: тактические приемы === */
    tb_append(&tb, "~\r\n");
    /* Дополнение: Управление космическим кораблем PARKAN: тактические приемы. */
    tb_linef(&tb, "\xC4\xEE\xEF\xEE\xEB\xED\xE5\xED\xE8\xE5: \xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xEA\xEE\xF1\xEC\xE8\xF7\xE5\xF1\xEA\xE8\xEC \xEA\xEE\xF0\xE0\xE1\xEB\xE5\xEC PARKAN: \xF2\xE0\xEA\xF2\xE8\xF7\xE5\xF1\xEA\xE8\xE5 \xEF\xF0\xE8\xE5\xEC\xFB.");
    tb_linef(&tb, "");
    /* $11.$0 Помеченный вражеский корабль может быть атакован РАКЕТОЙ ($1%s$0) */
    tb_linef(&tb, "$11.$0 \xCF\xEE\xEC\xE5\xF7\xE5\xED\xED\xFB\xE9 \xE2\xF0\xE0\xE6\xE5\xF1\xEA\xE8\xE9 \xEA\xEE\xF0\xE0\xE1\xEB\xFC \xEC\xEE\xE6\xE5\xF2 \xE1\xFB\xF2\xFC \xE0\xF2\xE0\xEA\xEE\xE2\xE0\xED \xD0\xC0\xCA\xC5\xD2\xCE\xC9 ($1%s$0)", k_msl);
    /* или автоматическим боевым ДРОНОМ ($1%s$0). */
    tb_linef(&tb, "\xE8\xEB\xE8 \xE0\xE2\xF2\xEE\xEC\xE0\xF2\xE8\xF7\xE5\xF1\xEA\xE8\xEC \xE1\xEE\xE5\xE2\xFB\xEC \xC4\xD0\xCE\xCD\xCE\xCC ($1%s$0).", k_ldrn);
    tb_linef(&tb, "");
    /* $12.$0 Помеченный ДРОН может быть возвращен из БОЯ на борт для ремонта или */
    tb_linef(&tb, "$12.$0 \xCF\xEE\xEC\xE5\xF7\xE5\xED\xED\xFB\xE9 \xC4\xD0\xCE\xCD \xEC\xEE\xE6\xE5\xF2 \xE1\xFB\xF2\xFC \xE2\xEE\xE7\xE2\xF0\xE0\xF9\xE5\xED \xE8\xE7 \xC1\xCE\xDF \xED\xE0 \xE1\xEE\xF0\xF2 \xE4\xEB\xFF \xF0\xE5\xEC\xEE\xED\xF2\xE0 \xE8\xEB\xE8");
    /* ожидания ($1%s$0). */
    tb_linef(&tb, "\xEE\xE6\xE8\xE4\xE0\xED\xE8\xFF ($1%s$0).", k_rdrn);
    tb_linef(&tb, "");
    /* $13.$0 СТЫКОВКА с чужим кораблем ($1%s$0) или прием ДРОНОВ на борт */
    tb_linef(&tb, "$13.$0 \xD1\xD2\xDB\xCA\xCE\xC2\xCA\xC0 \xF1 \xF7\xF3\xE6\xE8\xEC \xEA\xEE\xF0\xE0\xE1\xEB\xE5\xEC ($1%s$0) \xE8\xEB\xE8 \xEF\xF0\xE8\xE5\xEC \xC4\xD0\xCE\xCD\xCE\xC2 \xED\xE0 \xE1\xEE\xF0\xF2", k_dock);
    /* должна осуществляться с ограниченной относительной СКОРОСТЬЮ. */
    tb_linef(&tb, "\xE4\xEE\xEB\xE6\xED\xE0 \xEE\xF1\xF3\xF9\xE5\xF1\xF2\xE2\xEB\xFF\xF2\xFC\xF1\xFF \xF1 \xEE\xE3\xF0\xE0\xED\xE8\xF7\xE5\xED\xED\xEE\xE9 \xEE\xF2\xED\xEE\xF1\xE8\xF2\xE5\xEB\xFC\xED\xEE\xE9 \xD1\xCA\xCE\xD0\xCE\xD1\xD2\xDC\xDE.");
    tb_linef(&tb, "");
    /* $14.$0 Для ухода от вражеских РАКЕТ следует УСКОРИТЬСЯ и выпустить */
    tb_linef(&tb, "$14.$0 \xC4\xEB\xFF \xF3\xF5\xEE\xE4\xE0 \xEE\xF2 \xE2\xF0\xE0\xE6\xE5\xF1\xEA\xE8\xF5 \xD0\xC0\xCA\xC5\xD2 \xF1\xEB\xE5\xE4\xF3\xE5\xF2 \xD3\xD1\xCA\xCE\xD0\xC8\xD2\xDC\xD1\xDF \xE8 \xE2\xFB\xEF\xF3\xF1\xF2\xE8\xF2\xFC");
    /* МИНУ ($1%s$0), создав ложную цель. */
    tb_linef(&tb, "\xCC\xC8\xCD\xD3 ($1%s$0), \xF1\xEE\xE7\xE4\xE0\xE2 \xEB\xEE\xE6\xED\xF3\xFE \xF6\xE5\xEB\xFC.", k_mine);

    if (tb.overflow)
        return -1;
    return (int)(tb.cur - out);
}

static uint16_t get_fp_profile_bind(const ControlsConfig *cfg, int act)
{
    if (!cfg || act < 0 || act >= FP_ACT_COUNT)
        return CTRL_BIND_NONE;
    if (cfg->fp_profile == CTRL_PROFILE_MODERN)
        return controls_get_fp_modern_default(act);
    if (cfg->fp_profile == CTRL_PROFILE_CUSTOM)
        return cfg->fp_custom[act];
    return CTRL_BIND_NONE;
}

static void format_fp_bind_for_hint(uint16_t code, BOOL eng, char *out, size_t cap)
{
    if (!out || cap == 0)
        return;

    if (code == CTRL_BIND_NONE) {
        lstrcpynA(out, eng ? "unassigned" : "\xED\xE5 \xED\xE0\xE7\xED\xE0\xF7\xE5\xED\xEE", (int)cap);
        return;
    }
    if (code == CTRL_BIND_WHEEL_BOTH) {
        lstrcpynA(out, eng ? "Mouse Wheel" : "\xCA\xEE\xEB\xE5\xF1\xE8\xEA\xEE \xEC\xFB\xF8\xE8", (int)cap);
        return;
    }
    if (code == 0x148u) {
        lstrcpynA(out, eng ? "Up Arrow" : "\xD1\xF2\xF0\xE5\xEB\xEA\xE0 \xE2\xE2\xE5\xF0\xF5", (int)cap);
        return;
    }
    if (code == 0x150u) {
        lstrcpynA(out, eng ? "Down Arrow" : "\xD1\xF2\xF0\xE5\xEB\xEA\xE0 \xE2\xED\xE8\xE7", (int)cap);
        return;
    }
    if (code == 0x14Bu) {
        lstrcpynA(out, eng ? "Left Arrow" : "\xD1\xF2\xF0\xE5\xEB\xEA\xE0 \xE2\xEB\xE5\xE2\xEE", (int)cap);
        return;
    }
    if (code == 0x14Du) {
        lstrcpynA(out, eng ? "Right Arrow" : "\xD1\xF2\xF0\xE5\xEB\xEA\xE0 \xE2\xEF\xF0\xE0\xE2\xEE", (int)cap);
        return;
    }

    controls_format_bind_name(code, FALSE, out, cap);
    if (strcmp(out, "~") == 0)
        lstrcpynA(out, eng ? "Tilde" : "\xD2\xE8\xEB\xFC\xE4\xE0", (int)cap);
}

static int build_hlp_pages_16_to_18_eng(const ControlsConfig *cfg, char *out, size_t out_cap)
{
    TextBuilder tb;
    tb.cur = out;
    tb.end = out + out_cap;
    tb.overflow = FALSE;
    *tb.cur = '\0';

    BOOL is_classic = (cfg->fp_profile == CTRL_PROFILE_CLASSIC);
    const char *profile_name = is_classic
        ? "Classic"
        : ((cfg->fp_profile == CTRL_PROFILE_MODERN) ? "Modern" : "Custom");

    char k_fwd[40], k_bwd[40], k_left[40], k_right[40], k_crouch[40], k_climb[40];
    char k_pri[40], k_sec[40], k_w1[40], k_w2[40], k_w3[40], k_wheel[40];
    char k_cross[40], k_binoc[40], k_helmtog[40];

    if (is_classic) {
        format_fp_bind_for_hint(0x148u, TRUE, k_fwd, sizeof(k_fwd));
        format_fp_bind_for_hint(0x150u, TRUE, k_bwd, sizeof(k_bwd));
        format_fp_bind_for_hint(0x14Bu, TRUE, k_left, sizeof(k_left));
        format_fp_bind_for_hint(0x14Du, TRUE, k_right, sizeof(k_right));
        lstrcpynA(k_crouch, "Right Ctrl", sizeof(k_crouch));
        lstrcpynA(k_climb, "Num0", sizeof(k_climb));
        format_fp_bind_for_hint(CTRL_BIND_LMB, TRUE, k_pri, sizeof(k_pri));
        format_fp_bind_for_hint(CTRL_BIND_RMB, TRUE, k_sec, sizeof(k_sec));
        lstrcpynA(k_w1, "1", sizeof(k_w1));
        lstrcpynA(k_w2, "2", sizeof(k_w2));
        lstrcpynA(k_w3, "3", sizeof(k_w3));
        lstrcpynA(k_cross, "4", sizeof(k_cross));
        lstrcpynA(k_binoc, "Shift", sizeof(k_binoc));
        k_wheel[0] = '\0';
        k_helmtog[0] = '\0';
    } else {
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_FORWARD),        TRUE, k_fwd,     sizeof(k_fwd));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_BACKWARD),       TRUE, k_bwd,     sizeof(k_bwd));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_LEFT),           TRUE, k_left,    sizeof(k_left));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_RIGHT),          TRUE, k_right,   sizeof(k_right));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_CROUCH),         TRUE, k_crouch,  sizeof(k_crouch));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_CLIMB),          TRUE, k_climb,   sizeof(k_climb));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_FIRE_PRIMARY),   TRUE, k_pri,     sizeof(k_pri));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_FIRE_SECONDARY), TRUE, k_sec,     sizeof(k_sec));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_WEAPON_1),       TRUE, k_w1,      sizeof(k_w1));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_WEAPON_2),       TRUE, k_w2,      sizeof(k_w2));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_WEAPON_3),       TRUE, k_w3,      sizeof(k_w3));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_WEAPON_WHEEL),   TRUE, k_wheel,   sizeof(k_wheel));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_CROSSHAIR),      TRUE, k_cross,   sizeof(k_cross));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_BINOCULARS),     TRUE, k_binoc,   sizeof(k_binoc));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_HELMET_TOGGLE),  TRUE, k_helmtog, sizeof(k_helmtog));
    }

    /* Page 16: Part 2.1 Movement */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "$1Part 2.1:$0 Using the combat suit: movement controls.");
    tb_linef(&tb, "");
    tb_linef(&tb, "First-person control profile: $1%s$0", profile_name);
    tb_linef(&tb, "");
    tb_eq_row(&tb, 40, "Forward",        "$1%s$0", k_fwd);
    tb_eq_row(&tb, 40, "Backward",       "$1%s$0", k_bwd);
    tb_eq_row(&tb, 40, "Strafe left",    "$1%s$0", k_left);
    tb_eq_row(&tb, 40, "Strafe right",   "$1%s$0", k_right);
    tb_eq_row(&tb, 40, "Turn and look",  "$1mouse$0");
    tb_eq_row(&tb, 40, "Stand / Crouch", "$1%s$0", k_crouch);
    tb_eq_row(&tb, 40, "Climb wall",     "$1%s$0", k_climb);

    /* Page 17: Part 2.2 Weapon controls */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "$1Part 2.2:$0 Using the combat suit: weapon controls.");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 40, "Primary weapon (laser)", "$1%s$0", k_pri);
    tb_eq_row(&tb, 40, "Secondary weapon",       "$1%s$0", k_sec);
    tb_linef(&tb, "");
    tb_linef(&tb, "Switch secondary weapon type");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 40, "   $2=>$1 autocannon$0",              "$1%s$0", k_w1);
    tb_eq_row(&tb, 40, "   $2=>$1 rocket launcher$0",         "$1%s$0", k_w2);
    tb_eq_row(&tb, 40, "   $2=>$1 special rocket launcher$0", "$1%s$0", k_w3);
    if (!is_classic)
        tb_eq_row(&tb, 40, "   $2=>$1 cycle secondary weapon$0", "$1%s$0", k_wheel);
    tb_linef(&tb, "");
    tb_eq_row(&tb, 40, "Toggle crosshair", "$1%s$0", k_cross);

    /* Page 18: Part 2.3 Other functions */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "$1Part 2.3:$0 Using the combat suit: other functions.");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 40, "Binoculars", "$1%s$0", k_binoc);
    if (is_classic) {
        tb_eq_row(&tb, 40, "Helmet off", "$1+$0");
        tb_eq_row(&tb, 40, "Helmet on",  "$1-$0");
        tb_eq_row(&tb, 40, "Pause",      "$1P$0");
    } else {
        tb_eq_row(&tb, 40, "Toggle helmet on/off", "$1%s$0", k_helmtog);
    }
    tb_eq_row(&tb, 40, "Pause / settings menu / quit", "$1Esc$0");

    if (tb.overflow)
        return -1;
    return (int)(tb.cur - out);
}

static int build_hlp_pages_16_to_18(const ControlsConfig *cfg, char *out, size_t out_cap)
{
    TextBuilder tb;
    tb.cur = out;
    tb.end = out + out_cap;
    tb.overflow = FALSE;
    *tb.cur = '\0';

    BOOL is_classic = (cfg->fp_profile == CTRL_PROFILE_CLASSIC);
    const char *profile_name = is_classic
        ? "\xCA\xEB\xE0\xF1\xF1\xE8\xF7\xE5\xF1\xEA\xEE\xE5"                     /* Классическое */
        : ((cfg->fp_profile == CTRL_PROFILE_MODERN)
           ? "\xD1\xEE\xE2\xF0\xE5\xEC\xE5\xED\xED\xEE\xE5"                     /* Современное */
           : "\xCF\xEE\xEB\xFC\xE7\xEE\xE2\xE0\xF2\xE5\xEB\xFC\xF1\xEA\xEE\xE5"); /* Пользовательское */

    char k_fwd[40], k_bwd[40], k_left[40], k_right[40], k_crouch[40], k_climb[40];
    char k_pri[40], k_sec[40], k_w1[40], k_w2[40], k_w3[40], k_wheel[40];
    char k_cross[40], k_binoc[40], k_helmtog[40];

    if (is_classic) {
        format_fp_bind_for_hint(0x148u, FALSE, k_fwd, sizeof(k_fwd));
        format_fp_bind_for_hint(0x150u, FALSE, k_bwd, sizeof(k_bwd));
        format_fp_bind_for_hint(0x14Bu, FALSE, k_left, sizeof(k_left));
        format_fp_bind_for_hint(0x14Du, FALSE, k_right, sizeof(k_right));
        lstrcpynA(k_crouch, "Right Ctrl", sizeof(k_crouch));
        lstrcpynA(k_climb, "Num0", sizeof(k_climb));
        format_fp_bind_for_hint(CTRL_BIND_LMB, FALSE, k_pri, sizeof(k_pri));
        format_fp_bind_for_hint(CTRL_BIND_RMB, FALSE, k_sec, sizeof(k_sec));
        lstrcpynA(k_w1, "1", sizeof(k_w1));
        lstrcpynA(k_w2, "2", sizeof(k_w2));
        lstrcpynA(k_w3, "3", sizeof(k_w3));
        lstrcpynA(k_cross, "4", sizeof(k_cross));
        lstrcpynA(k_binoc, "Shift", sizeof(k_binoc));
        k_wheel[0] = '\0';
        k_helmtog[0] = '\0';
    } else {
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_FORWARD),        FALSE, k_fwd,     sizeof(k_fwd));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_BACKWARD),       FALSE, k_bwd,     sizeof(k_bwd));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_LEFT),           FALSE, k_left,    sizeof(k_left));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_RIGHT),          FALSE, k_right,   sizeof(k_right));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_CROUCH),         FALSE, k_crouch,  sizeof(k_crouch));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_CLIMB),          FALSE, k_climb,   sizeof(k_climb));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_FIRE_PRIMARY),   FALSE, k_pri,     sizeof(k_pri));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_FIRE_SECONDARY), FALSE, k_sec,     sizeof(k_sec));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_WEAPON_1),       FALSE, k_w1,      sizeof(k_w1));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_WEAPON_2),       FALSE, k_w2,      sizeof(k_w2));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_WEAPON_3),       FALSE, k_w3,      sizeof(k_w3));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_WEAPON_WHEEL),   FALSE, k_wheel,   sizeof(k_wheel));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_CROSSHAIR),      FALSE, k_cross,   sizeof(k_cross));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_BINOCULARS),     FALSE, k_binoc,   sizeof(k_binoc));
        format_fp_bind_for_hint(get_fp_profile_bind(cfg, FP_ACT_HELMET_TOGGLE),  FALSE, k_helmtog, sizeof(k_helmtog));
    }

    /* === Страница 16: Часть 2.1 (движение) === */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 2.1:$0 \xC8\xF1\xEF\xEE\xEB\xFC\xE7\xEE\xE2\xE0\xED\xE8\xE5 \xE1\xEE\xE5\xE2\xEE\xE3\xEE \xEA\xEE\xF1\xF2\xFE\xEC\xE0: \xF3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xE4\xE2\xE8\xE6\xE5\xED\xE8\xE5\xEC.");
    tb_linef(&tb, "");
    tb_linef(&tb, "\xCF\xF0\xEE\xF4\xE8\xEB\xFC \xF3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xFF \xEE\xF2 1 \xEB\xE8\xF6\xE0: $1%s$0", profile_name);
    tb_linef(&tb, "");
    tb_eq_row(&tb, 40, "\xC2\xEF\xE5\xF0\xE5\xE4",                                     "$1%s$0", k_fwd);
    tb_eq_row(&tb, 40, "\xCD\xE0\xE7\xE0\xE4",                                         "$1%s$0", k_bwd);
    tb_eq_row(&tb, 40, "\xC2\xEB\xE5\xE2\xEE",                                         "$1%s$0", k_left);
    tb_eq_row(&tb, 40, "\xC2\xEF\xF0\xE0\xE2\xEE",                                     "$1%s$0", k_right);
    tb_eq_row(&tb, 40, "\xCF\xEE\xE2\xEE\xF0\xEE\xF2\xFB \xE8 \xEE\xE1\xE7\xEE\xF0",   "$1\xEC\xFB\xF8\xFC$0");
    tb_eq_row(&tb, 40, "\xC2\xF1\xF2\xE0\xF2\xFC/\xCB\xE5\xF7\xFC",                    "$1%s$0", k_crouch);
    tb_eq_row(&tb, 40, "\xCF\xEE\xE4\xED\xE8\xEC\xE0\xF2\xFC\xF1\xFF \xEF\xEE \xF1\xF2\xE5\xED\xE5", "$1%s$0", k_climb);

    /* === Страница 17: Часть 2.2 (вооружение) === */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 2.2:$0 \xC8\xF1\xEF\xEE\xEB\xFC\xE7\xEE\xE2\xE0\xED\xE8\xE5 \xE1\xEE\xE5\xE2\xEE\xE3\xEE \xEA\xEE\xF1\xF2\xFE\xEC\xE0: \xE8\xF1\xEF\xEE\xEB\xFC\xE7\xEE\xE2\xE0\xED\xE8\xE5 \xE2\xEE\xEE\xF0\xF3\xE6\xE5\xED\xE8\xFF.");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 40, "\xC1\xE0\xE7\xEE\xE2\xEE\xE5 \xEE\xF0\xF3\xE6\xE8\xE5 (\xEB\xE0\xE7\xE5\xF0)", "$1%s$0", k_pri);
    tb_eq_row(&tb, 40, "\xC4\xEE\xEF\xEE\xEB\xED\xE8\xF2\xE5\xEB\xFC\xED\xEE\xE5 \xEE\xF0\xF3\xE6\xE8\xE5", "$1%s$0", k_sec);
    tb_linef(&tb, "");
    tb_linef(&tb, "\xCF\xE5\xF0\xE5\xEA\xEB\xFE\xF7\xE5\xED\xE8\xE5 \xE4\xEE\xEF\xEE\xEB\xED\xE8\xF2\xE5\xEB\xFC\xED\xEE\xE3\xEE \xF2\xE8\xEF\xE0 \xE2\xEE\xEE\xF0\xF3\xE6\xE5\xED\xE8\xFF");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 40, "   $2=>$1 \xE0\xE2\xF2\xEE\xEC\xE0\xF2\xE8\xF7\xE5\xF1\xEA\xE0\xFF \xEF\xF3\xF8\xEA\xE0$0", "$1%s$0", k_w1);
    tb_eq_row(&tb, 40, "   $2=>$1 \xF0\xE0\xEA\xE5\xF2\xED\xE0\xFF \xF3\xF1\xF2\xE0\xED\xEE\xE2\xEA\xE0$0", "$1%s$0", k_w2);
    tb_eq_row(&tb, 40, "   $2=>$1 \xF1\xEF\xE5\xF6. \xF0\xE0\xEA\xE5\xF2\xED\xE0\xFF \xF3\xF1\xF2\xE0\xED\xEE\xE2\xEA\xE0$0", "$1%s$0", k_w3);
    if (!is_classic)
        tb_eq_row(&tb, 40, "   $2=>$1 \xEF\xF0\xEE\xEA\xF0\xF3\xF2\xEA\xE0 \xE4\xEE\xEF\xEE\xEB\xED\xE8\xF2\xE5\xEB\xFC\xED\xEE\xE3\xEE \xEE\xF0\xF3\xE6\xE8\xFF$0", "$1%s$0", k_wheel);
    tb_linef(&tb, "");
    tb_eq_row(&tb, 40, "\xC2\xEA\xEB/\xC2\xFB\xEA\xEB \xEF\xF0\xE8\xF6\xE5\xEB", "$1%s$0", k_cross);

    /* === Страница 18: Часть 2.3 (прочие функции) === */
    tb_append(&tb, "~\r\n");
    tb_linef(&tb, "$1\xD7\xE0\xF1\xF2\xFC 2.3:$0 \xC8\xF1\xEF\xEE\xEB\xFC\xE7\xEE\xE2\xE0\xED\xE8\xE5 \xE1\xEE\xE5\xE2\xEE\xE3\xEE \xEA\xEE\xF1\xF2\xFE\xEC\xE0: \xEF\xF0\xEE\xF7\xE8\xE5 \xF4\xF3\xED\xEA\xF6\xE8\xE8.");
    tb_linef(&tb, "");
    tb_eq_row(&tb, 40, "\xC1\xE8\xED\xEE\xEA\xEB\xFC", "$1%s$0", k_binoc);
    if (is_classic) {
        tb_eq_row(&tb, 40, "\xD0\xE5\xE6\xE8\xEC \xE1\xE5\xE7 \xF8\xEB\xE5\xEC\xE0", "$1+$0");
        tb_eq_row(&tb, 40, "\xD0\xE5\xE6\xE8\xEC \xE2 \xF8\xEB\xE5\xEC\xE5", "$1-$0");
        tb_eq_row(&tb, 40, "\xCF\xE0\xF3\xE7\xE0", "$1P$0");
    } else {
        tb_eq_row(&tb, 40, "\xCF\xE5\xF0\xE5\xEA\xEB\xFE\xF7\xE5\xED\xE8\xE5 \xF0\xE5\xE6\xE8\xEC\xE0 \xE2 \xF8\xEB\xE5\xEC\xE5/\xE1\xE5\xE7 \xF8\xEB\xE5\xEC\xE0", "$1%s$0", k_helmtog);
    }
    tb_eq_row(&tb, 40, "\xCF\xE0\xF3\xE7\xE0 / \xEC\xE5\xED\xFE \xED\xE0\xF1\xF2\xF0\xEE\xE5\xEA / \xE2\xFB\xF5\xEE\xE4", "$1Esc$0");

    if (tb.overflow)
        return -1;
    return (int)(tb.cur - out);
}

static int __cdecl c_walk3d_transform_hlp_buffer(int orig_len)
{
    if (orig_len <= 0 || !g_walk3d_base || !g_walk3d_malloc || !g_walk3d_free)
        return orig_len;

    /* [wbase + WR(0x163A1C)]: 0 = PARKANE.HLP (ENG), 1 = PARKANR.HLP (RU) */
    DWORD hlp_lang = *(const volatile DWORD *)(g_walk3d_base + WR(0x163A1Cu));
    if (hlp_lang != 0u && hlp_lang != 1u)
        return orig_len;
    BOOL eng = (hlp_lang == 0u);

    ControlsConfig cfg;
    controls_config_get(&cfg);

    char **pp_buf = (char **)(g_walk3d_base + WR(0x607ACu));
    char *orig = *pp_buf;
    if (!orig)
        return orig_len;

    int pos4  = find_nth_tilde(orig, orig_len, 4);
    int pos14 = find_nth_tilde(orig, orig_len, 14);
    int pos16 = find_nth_tilde(orig, orig_len, 16);
    int pos19 = find_nth_tilde(orig, orig_len, 19);
    if (pos4 < 0 || pos14 <= pos4 || pos16 <= pos14 || pos19 <= pos16)
        return orig_len;

    char *buf_4_13 = NULL;
    const char *src_4_13 = orig + pos4;
    int len_4_13 = pos14 - pos4;
    if (cfg.space_profile != CTRL_PROFILE_CLASSIC) {
        buf_4_13 = (char *)HeapAlloc(GetProcessHeap(), 0, 16384u);
        if (!buf_4_13)
            return orig_len;
        int gen = eng ? build_hlp_pages_4_to_13_eng(&cfg, buf_4_13, 16384u)
                      : build_hlp_pages_4_to_13(&cfg, buf_4_13, 16384u);
        if (gen <= 0) {
            HeapFree(GetProcessHeap(), 0, buf_4_13);
            return orig_len;
        }
        src_4_13 = buf_4_13;
        len_4_13 = gen;
    }

    char *buf_16_18 = (char *)HeapAlloc(GetProcessHeap(), 0, 8192u);
    if (!buf_16_18) {
        if (buf_4_13) HeapFree(GetProcessHeap(), 0, buf_4_13);
        return orig_len;
    }
    int len_16_18 = eng ? build_hlp_pages_16_to_18_eng(&cfg, buf_16_18, 8192u)
                        : build_hlp_pages_16_to_18(&cfg, buf_16_18, 8192u);
    if (len_16_18 <= 0) {
        if (buf_4_13) HeapFree(GetProcessHeap(), 0, buf_4_13);
        HeapFree(GetProcessHeap(), 0, buf_16_18);
        return orig_len;
    }

    int len_14_15 = pos16 - pos14;
    int tail_len  = orig_len - pos19;
    int new_len   = pos4 + len_4_13 + len_14_15 + len_16_18 + tail_len;
    char *new_buf = (char *)((FnWalk3dMalloc)g_walk3d_malloc)((size_t)new_len);
    if (!new_buf) {
        if (buf_4_13) HeapFree(GetProcessHeap(), 0, buf_4_13);
        HeapFree(GetProcessHeap(), 0, buf_16_18);
        return orig_len;
    }

    int off = 0;
    memcpy(new_buf + off, orig, (size_t)pos4);                     off += pos4;
    memcpy(new_buf + off, src_4_13, (size_t)len_4_13);             off += len_4_13;
    memcpy(new_buf + off, orig + pos14, (size_t)len_14_15);        off += len_14_15;
    memcpy(new_buf + off, buf_16_18, (size_t)len_16_18);           off += len_16_18;
    memcpy(new_buf + off, orig + pos19, (size_t)tail_len);

    if (buf_4_13) HeapFree(GetProcessHeap(), 0, buf_4_13);
    HeapFree(GetProcessHeap(), 0, buf_16_18);
    ((FnWalk3dFree)g_walk3d_free)(orig);
    *pp_buf = new_buf;
    return new_len;
}

static __declspec(naked) void walk3d_hlp_fclose_bridge(void)
{
    __asm {
        push dword ptr [esp+4]
        call dword ptr [g_walk3d_fclose]
        add esp, 4
        push esi
        call c_walk3d_transform_hlp_buffer
        add esp, 4
        mov esi, eax
        ret
    }
}

void controls_hints_init_walk3d(void)
{
    HMODULE h_walk = GetModuleHandleA("walk3d.dll");
    if (!h_walk)
        h_walk = GetModuleHandleA("WALK3D.DLL");
    if (!h_walk)
        return;

    uintptr_t wbase = (uintptr_t)h_walk;
    BYTE *p_call = (BYTE *)(wbase + WR(0x060E3u));
    uintptr_t fclose_addr = wbase + WR(0x2D9B0u);

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p_call, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;

    int32_t want_rel = (int32_t)((uintptr_t)walk3d_hlp_fclose_bridge - ((uintptr_t)p_call + 5u));
    BOOL already_ours = (p_call[0] == 0xE8 && memcmp(p_call + 1, &want_rel, sizeof(want_rel)) == 0);
    if (!already_ours && !game_verify_e8_call(p_call, fclose_addr))
        return;

    g_walk3d_base   = wbase;
    g_walk3d_fclose = fclose_addr;
    g_walk3d_malloc = wbase + WR(0x2DB70u);
    g_walk3d_free   = wbase + WR(0x2D960u);

    if (!already_ours) {
        DWORD old_prot = 0;
        if (VirtualProtect(p_call, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
            p_call[0] = 0xE8;
            memcpy(p_call + 1, &want_rel, sizeof(want_rel));
            VirtualProtect(p_call, 5, old_prot, &old_prot);
            FlushInstructionCache(GetCurrentProcess(), p_call, 5);
        }
    }
}
