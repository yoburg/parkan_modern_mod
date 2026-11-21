/*
 * Настройки сложности («Паркан: Хроники Империи») и перехват расчёта урона
 * и случайного выпадения/спавна ресурсов.
 *
 * Хранит 4 множителя урона (50%..200%, шаг 5%, по умолчанию 100%) и множитель
 * выпадения ресурсов (50%..500%, шаг 10%, по умолчанию 100%) в секции
 * [Difficulty] файла setting.ini и патчит в памяти:
 *   1) Урон в космосе (PARKAN.EXE):
 *      - входящий урон по игроку: 0x004331B0 (вызовы 0x0042C537, 0x004304F9, 0x00430997)
 *      - исходящий урон игрока:   0x0042D27B..0x0042D2AB (вызов 0x00432F70 при shooter == -1)
 *   2) Урон в пешем режиме (WALK3D.DLL, относительно GetModuleHandleA("walk3d.dll")):
 *      - входящие попадания:      base + 0xADB9 (вызов _ftol перед прибавлением к 10163AAC)
 *      - входящие зоны поражения: base + 0x25585, 0x258AD, 0x259E3, 0x25B19, 0x25C4F
 *      - исходящие попадания:     base + 0xB86E (вызов _ftol при shooter_id < 0 в [esi+58h])
 *   3) Выпадение и спавн ресурсов:
 *      - PARKAN.EXE 0x004290AA:   случайные ресурсы планеты по таблице 0x0044AD88
 *      - PARKAN.EXE 0x0042FB37:   контейнеры с уничтоженных кораблей (id 0..12, без квестов >= 13)
 *      - WALK3D.DLL base+0x27E01: случайный спавн ящиков с боеприпасами (0x1A..0x1C)
 *      - WALK3D.DLL base+0x1300A / 0x12DC4 / 0xCF15 / 0xC6C9 / 0xC7A3:
 *        выпадение «Обломков робота» (id 7) с роботов и подбор «Топлива» (id 8, кроме колонии игрока)
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "difficulty.h"

/* Смещения WALK3D.DLL относительно базы модуля */
#define WALK3D_RVA_PROJ_IN       0x0000ADB9u
#define WALK3D_RVA_PROJ_OUT      0x0000B86Eu
#define WALK3D_RVA_HAZ_FS        0x00025585u
#define WALK3D_RVA_HAZ_V1        0x000258ADu
#define WALK3D_RVA_HAZ_V2        0x000259E3u
#define WALK3D_RVA_HAZ_V3        0x00025B19u
#define WALK3D_RVA_HAZ_V4        0x00025C4Fu
#define WALK3D_RVA_FTOL          0x0002E0A0u
#define WALK3D_RVA_HUD_MODE      0x0003B2B4u
#define WALK3D_RVA_PLAYER_DMG    0x00163AACu

#define WALK3D_RVA_ADD_PLR_INV   0x00001EE0u
#define WALK3D_RVA_ADD_LVL_INV   0x00001FD0u
#define WALK3D_RVA_SUB_LVL_INV   0x000020C0u
#define WALK3D_RVA_PICKUP_XFER   0x0000C6C9u
#define WALK3D_RVA_HUD_FUEL_NUM  0x0000C7A3u
#define WALK3D_RVA_SPAWN_ITEM    0x0000CEB0u
#define WALK3D_RVA_SPAWN_SLOT    0x0000CF15u
#define WALK3D_RVA_ROBOT_SPAWN_7 0x00012DC4u
#define WALK3D_RVA_ROBOT_INV_7   0x0001300Au
#define WALK3D_RVA_AMMO_SPAWN    0x00027E01u
#define WALK3D_RVA_RAND          0x0002D930u
#define WALK3D_RVA_RAND_STATE    0x0003C14Cu
#define WALK3D_RVA_FUEL_UNIT     0x0003B28Cu
#define WALK3D_RVA_OBJ_ARRAY     0x0003F710u
#define WALK3D_RVA_SHARED_PTR    0x0004C608u
#define WALK3D_OBJ_STRIDE        0x90u
#define WALK3D_MAX_ROBOTS        512
#define WALK3D_MAX_OBJS          256

#define PARKAN_ADDR_SPACE_IN       0x004331B0u
#define PARKAN_ADDR_SPACE_OUT      0x0042D27Bu
#define PARKAN_ADDR_ENT_STEP       0x00432F70u
#define PARKAN_ADDR_PLANET_LOOT    0x004290AAu
#define PARKAN_ADDR_SHIP_DROP      0x0042FB37u
#define PARKAN_ADDR_SHIP_DROP_CONT 0x0042FC87u
#define PARKAN_ADDR_RAND           0x004380B0u
#define PARKAN_ADDR_LOOT_DIVS      0x0044AD88u
#define PARKAN_ENT_HP_BASE         0x00486E74u
#define PARKAN_ENT_SRC_BASE        0x00486E88u
#define PARKAN_ENT_CARGO_BASE      0x00486EA4u
#define PARKAN_ENT_STRIDE          0x0000010Cu
#define PARKAN_ENT_MAX             0x91

typedef int (__cdecl *FnSpacePlayerDamage)(int dmg);
typedef int (__cdecl *FnSpaceEntityDamage)(int target_idx, int dmg);
typedef int (__cdecl *FnCRand)(void);
typedef int (__cdecl *FnWalkInvOp)(int item_id, int faction);
typedef int (__cdecl *FnWalkSpawnItem)(uint32_t x, uint32_t y, uint32_t z, int item_id, int sector);

static DifficultyConfig g_cfg = {
    DIFFICULTY_DEFAULT_PCT,
    DIFFICULTY_DEFAULT_PCT,
    DIFFICULTY_DEFAULT_PCT,
    DIFFICULTY_DEFAULT_PCT,
    DIFFICULTY_DROP_DEFAULT_PCT
};

static int g_accum_space_in  = 50;
static int g_accum_space_out = 50;
static int g_accum_walk_in   = 50;
static int g_accum_walk_out  = 50;

static BOOL g_init               = FALSE;
static BOOL g_parkan_hooked      = FALSE;
static BOOL g_walk3d_hooked      = FALSE;
static BOOL g_parkan_drop_hooked = FALSE;
static BOOL g_walk3d_drop_hooked = FALSE;
static char g_ini_path[MAX_PATH] = "setting.ini";

static BYTE                *g_space_in_tramp = NULL;
static FnSpacePlayerDamage  g_space_in_orig  = NULL;
static uintptr_t            g_walk3d_base      = 0;
static void                *g_walk3d_ftol      = NULL;
static uintptr_t            g_walk3d_drop_base = 0;

static int g_walk3d_robot_drop_qty[WALK3D_MAX_ROBOTS];
static int g_walk3d_pickup_qty[WALK3D_MAX_OBJS];
static int g_walk3d_pending_drop_qty = 0;
static int g_walk3d_last_fuel_amt    = 0;

static void init_ini_path(void)
{
    char exe[MAX_PATH] = {0};
    if (GetModuleFileNameA(NULL, exe, MAX_PATH)) {
        char *slash = strrchr(exe, '\\');
        if (slash) {
            *(slash + 1) = '\0';
            _snprintf_s(g_ini_path, sizeof(g_ini_path), _TRUNCATE, "%ssetting.ini", exe);
        }
    }
}

static int clamp_range_step(int val, int min_v, int max_v, int step_v)
{
    if (val < min_v)
        val = min_v;
    if (val > max_v)
        val = max_v;
    return ((val + (step_v / 2)) / step_v) * step_v;
}

static int clamp_pct(int val)
{
    return clamp_range_step(val, DIFFICULTY_MIN_PCT, DIFFICULTY_MAX_PCT, DIFFICULTY_STEP_PCT);
}

static int clamp_drop_pct(int val)
{
    return clamp_range_step(val, DIFFICULTY_DROP_MIN_PCT, DIFFICULTY_DROP_MAX_PCT, DIFFICULTY_DROP_STEP_PCT);
}

static int scale_damage_accum(int *accum, int raw_dmg, int pct)
{
    if (raw_dmg <= 0 || pct == 100)
        return raw_dmg;
    int total = *accum + raw_dmg * pct;
    int out = total / 100;
    *accum = total % 100;
    return out;
}

static int scale_qty_stochastic(int raw_qty, int pct, FnCRand fn_rand)
{
    if (raw_qty <= 0 || pct == DIFFICULTY_DROP_DEFAULT_PCT)
        return raw_qty;
    int total = raw_qty * pct;
    int out = total / 100;
    int rem = total % 100;
    if (rem > 0 && fn_rand && ((fn_rand() % 100) < rem))
        out += 1;
    return out;
}

static BOOL verify_code_bytes(const void *addr, const BYTE *expected, size_t len)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(addr, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;
    return memcmp(addr, expected, len) == 0;
}

static BOOL write_code_bytes(void *addr, const void *data, size_t len)
{
    DWORD old_prot = 0;
    if (!VirtualProtect(addr, len, PAGE_EXECUTE_READWRITE, &old_prot))
        return FALSE;
    memcpy(addr, data, len);
    VirtualProtect(addr, len, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), addr, len);
    return TRUE;
}

/* ==================== Космос (PARKAN.EXE) ==================== */

static int __cdecl hook_space_player_damage(int raw_dmg)
{
    if (raw_dmg <= 0)
        return g_space_in_orig(raw_dmg);
    int scaled = scale_damage_accum(&g_accum_space_in, raw_dmg, g_cfg.space_incoming);
    if (scaled <= 0)
        return 0;
    return g_space_in_orig(scaled);
}

static int __cdecl hook_space_entity_damage(int target_idx, int proj_idx, int raw_dmg)
{
    int dmg = raw_dmg;
    if (proj_idx >= 0 && proj_idx < PARKAN_ENT_MAX && dmg > 0) {
        int shooter = *(const int *)(uintptr_t)(PARKAN_ENT_SRC_BASE + (uintptr_t)proj_idx * PARKAN_ENT_STRIDE);
        if (shooter == -1)
            dmg = scale_damage_accum(&g_accum_space_out, dmg, g_cfg.space_outgoing);
    }
    if (dmg <= 0)
        return 0;

    volatile int *hp = (volatile int *)(uintptr_t)(PARKAN_ENT_HP_BASE + (uintptr_t)target_idx * PARKAN_ENT_STRIDE);
    *hp -= dmg;
    return ((FnSpaceEntityDamage)PARKAN_ADDR_ENT_STEP)(target_idx, dmg);
}

static void install_parkan_hooks(void)
{
    if (g_parkan_hooked)
        return;

    BYTE *p_in  = (BYTE *)PARKAN_ADDR_SPACE_IN;
    BYTE *p_out = (BYTE *)PARKAN_ADDR_SPACE_OUT;

    static const BYTE exp_in[11] = {
        0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0xA1, 0x88, 0x81, 0x49, 0x00
    };
    static const BYTE exp_out_head[16] = {
        0x8B, 0x4D, 0xAC, 0x69, 0xC9, 0x0C, 0x01, 0x00,
        0x00, 0x8B, 0x91, 0x74, 0x6E, 0x48, 0x00, 0x2B
    };
    static const BYTE exp_out_tail[8] = {
        0xE8, 0xC7, 0x5C, 0x00, 0x00, 0x83, 0xC4, 0x08
    };

    if (!verify_code_bytes(p_in, exp_in, sizeof(exp_in)))
        return;
    if (!verify_code_bytes(p_out, exp_out_head, sizeof(exp_out_head)))
        return;
    if (!verify_code_bytes(p_out + 0x29, exp_out_tail, sizeof(exp_out_tail)))
        return;

    BYTE *tramp = (BYTE *)VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp)
        return;

    memcpy(tramp, p_in, 6);
    tramp[6] = 0xE9;
    int32_t rel_back = (int32_t)((uintptr_t)(p_in + 6) - (uintptr_t)(tramp + 11));
    memcpy(tramp + 7, &rel_back, sizeof(rel_back));
    FlushInstructionCache(GetCurrentProcess(), tramp, 16);

    g_space_in_tramp = tramp;
    g_space_in_orig  = (FnSpacePlayerDamage)tramp;

    BYTE patch_in[6];
    patch_in[0] = 0xE9;
    int32_t rel_in = (int32_t)((uintptr_t)hook_space_player_damage - (uintptr_t)(p_in + 5));
    memcpy(patch_in + 1, &rel_in, sizeof(rel_in));
    patch_in[5] = 0x90;

    BYTE patch_out[49];
    memset(patch_out, 0x90, sizeof(patch_out));
    patch_out[0]  = 0xFF; patch_out[1]  = 0x75; patch_out[2]  = 0xB0; /* push [ebp-50h] (raw_dmg) */
    patch_out[3]  = 0xFF; patch_out[4]  = 0x75; patch_out[5]  = 0xA4; /* push [ebp-5Ch] (proj_idx) */
    patch_out[6]  = 0xFF; patch_out[7]  = 0x75; patch_out[8]  = 0xAC; /* push [ebp-54h] (target_idx) */
    patch_out[9]  = 0xE8;
    int32_t rel_out = (int32_t)((uintptr_t)hook_space_entity_damage - (uintptr_t)(p_out + 14));
    memcpy(patch_out + 10, &rel_out, sizeof(rel_out));
    patch_out[14] = 0x83; patch_out[15] = 0xC4; patch_out[16] = 0x0C; /* add esp, 0Ch */

    if (write_code_bytes(p_in, patch_in, sizeof(patch_in)) &&
        write_code_bytes(p_out, patch_out, sizeof(patch_out))) {
        g_parkan_hooked = TRUE;
    } else {
        VirtualFree(tramp, 0, MEM_RELEASE);
        g_space_in_tramp = NULL;
        g_space_in_orig  = NULL;
    }
}

/* ==================== Пеший режим (WALK3D.DLL) ==================== */

static int __cdecl walk3d_scale_incoming_c(int raw_dmg)
{
    if (raw_dmg <= 0)
        return raw_dmg;
    return scale_damage_accum(&g_accum_walk_in, raw_dmg, g_cfg.walk_incoming);
}

static int __cdecl walk3d_scale_outgoing_c(int shooter_id, int raw_dmg)
{
    if (shooter_id < 0 && raw_dmg > 0)
        return scale_damage_accum(&g_accum_walk_out, raw_dmg, g_cfg.walk_outgoing);
    return raw_dmg;
}

static void __cdecl walk3d_hazard_add_mem_c(void)
{
    int delta = scale_damage_accum(&g_accum_walk_in, 1, g_cfg.walk_incoming);
    if (delta > 0 && g_walk3d_base != 0) {
        volatile int *p_dmg = (volatile int *)(g_walk3d_base + WALK3D_RVA_PLAYER_DMG);
        *p_dmg += delta;
    }
}

static int __cdecl walk3d_hazard_next_eax_c(void)
{
    if (g_walk3d_base == 0)
        return 0;
    int cur = *(const volatile int *)(g_walk3d_base + WALK3D_RVA_PLAYER_DMG);
    int delta = scale_damage_accum(&g_accum_walk_in, 1, g_cfg.walk_incoming);
    return cur + delta;
}

static __declspec(naked) void walk3d_incoming_ftol_hook(void)
{
    __asm {
        call dword ptr [g_walk3d_ftol]
        push ecx
        push edx
        push eax
        call walk3d_scale_incoming_c
        add  esp, 4
        pop  edx
        pop  ecx
        ret
    }
}

static __declspec(naked) void walk3d_outgoing_ftol_hook(void)
{
    __asm {
        call dword ptr [g_walk3d_ftol]
        push ecx
        push edx
        push eax
        push dword ptr [esi + 58h]
        call walk3d_scale_outgoing_c
        add  esp, 8
        pop  edx
        pop  ecx
        ret
    }
}

static __declspec(naked) void walk3d_hazard_inc_mem_hook(void)
{
    __asm {
        push eax
        push ecx
        push edx
        call walk3d_hazard_add_mem_c
        pop  edx
        pop  ecx
        pop  eax
        ret
    }
}

static __declspec(naked) void walk3d_hazard_next_eax_hook(void)
{
    __asm {
        push ecx
        push edx
        call walk3d_hazard_next_eax_c
        pop  edx
        pop  ecx
        ret
    }
}

static BOOL verify_walk3d_visor_site(const BYTE *p, uintptr_t base)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;
    return p[0] == 0xA1 &&
           *(const uintptr_t *)(p + 1) == base + WALK3D_RVA_PLAYER_DMG &&
           p[5] == 0x8B && p[6] == 0x0D &&
           *(const uintptr_t *)(p + 7) == base + WALK3D_RVA_HUD_MODE &&
           p[11] == 0x40 && p[12] == 0x3B && p[13] == 0xCF;
}

static void install_walk3d_hooks(void)
{
    if (g_walk3d_hooked)
        return;

    HMODULE w3d = GetModuleHandleA("walk3d.dll");
    if (!w3d)
        w3d = GetModuleHandleA("WALK3D.DLL");
    if (!w3d)
        return;

    uintptr_t base = (uintptr_t)w3d;

    static const BYTE exp_ftol[6]     = { 0x55, 0x8B, 0xEC, 0x83, 0xC4, 0xF4 };
    static const BYTE exp_proj_in[7]  = { 0xE8, 0xE2, 0x32, 0x02, 0x00, 0x8B, 0xF8 };
    static const BYTE exp_proj_out[9] = { 0xE8, 0x2D, 0x28, 0x02, 0x00, 0x89, 0x44, 0x24, 0x20 };

    BYTE *p_ftol     = (BYTE *)(base + WALK3D_RVA_FTOL);
    BYTE *p_proj_in  = (BYTE *)(base + WALK3D_RVA_PROJ_IN);
    BYTE *p_proj_out = (BYTE *)(base + WALK3D_RVA_PROJ_OUT);
    BYTE *p_haz_fs   = (BYTE *)(base + WALK3D_RVA_HAZ_FS);

    static const DWORD visor_rvas[4] = {
        WALK3D_RVA_HAZ_V1, WALK3D_RVA_HAZ_V2, WALK3D_RVA_HAZ_V3, WALK3D_RVA_HAZ_V4
    };

    if (!verify_code_bytes(p_ftol, exp_ftol, sizeof(exp_ftol)))
        return;
    if (!verify_code_bytes(p_proj_in, exp_proj_in, sizeof(exp_proj_in)))
        return;
    if (!verify_code_bytes(p_proj_out, exp_proj_out, sizeof(exp_proj_out)))
        return;

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p_haz_fs, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (p_haz_fs[0] != 0xFF || p_haz_fs[1] != 0x05 ||
        *(const uintptr_t *)(p_haz_fs + 2) != base + WALK3D_RVA_PLAYER_DMG)
        return;

    for (int i = 0; i < 4; ++i) {
        if (!verify_walk3d_visor_site((const BYTE *)(base + visor_rvas[i]), base))
            return;
    }

    g_walk3d_base = base;
    g_walk3d_ftol = (void *)p_ftol;

    BYTE call5[5];
    call5[0] = 0xE8;

    int32_t rel = (int32_t)((uintptr_t)walk3d_incoming_ftol_hook - (uintptr_t)(p_proj_in + 5));
    memcpy(call5 + 1, &rel, sizeof(rel));
    if (!write_code_bytes(p_proj_in, call5, sizeof(call5)))
        return;

    rel = (int32_t)((uintptr_t)walk3d_outgoing_ftol_hook - (uintptr_t)(p_proj_out + 5));
    memcpy(call5 + 1, &rel, sizeof(rel));
    if (!write_code_bytes(p_proj_out, call5, sizeof(call5)))
        return;

    BYTE haz_fs_patch[6];
    haz_fs_patch[0] = 0xE8;
    rel = (int32_t)((uintptr_t)walk3d_hazard_inc_mem_hook - (uintptr_t)(p_haz_fs + 5));
    memcpy(haz_fs_patch + 1, &rel, sizeof(rel));
    haz_fs_patch[5] = 0x90;
    if (!write_code_bytes(p_haz_fs, haz_fs_patch, sizeof(haz_fs_patch)))
        return;

    for (int i = 0; i < 4; ++i) {
        BYTE *pv = (BYTE *)(base + visor_rvas[i]);
        BYTE visor_patch[12];
        uintptr_t hud_addr = base + WALK3D_RVA_HUD_MODE;
        visor_patch[0] = 0x8B;
        visor_patch[1] = 0x0D;
        memcpy(visor_patch + 2, &hud_addr, sizeof(hud_addr));
        visor_patch[6] = 0xE8;
        rel = (int32_t)((uintptr_t)walk3d_hazard_next_eax_hook - (uintptr_t)(pv + 11));
        memcpy(visor_patch + 7, &rel, sizeof(rel));
        visor_patch[11] = 0x90;
        if (!write_code_bytes(pv, visor_patch, sizeof(visor_patch)))
            return;
    }

    g_walk3d_hooked = TRUE;
}

/* ==================== Ресурсы и лут (PARKAN.EXE) ==================== */

static void __cdecl parkan_planet_loot_c(int ent_idx)
{
    if (ent_idx < 0 || ent_idx >= PARKAN_ENT_MAX)
        return;

    FnCRand fn_rand = (FnCRand)(uintptr_t)PARKAN_ADDR_RAND;
    const int *divs = (const int *)(uintptr_t)PARKAN_ADDR_LOOT_DIVS;
    float *cargo = (float *)(uintptr_t)(PARKAN_ENT_CARGO_BASE +
                                       (uintptr_t)ent_idx * PARKAN_ENT_STRIDE);
    int pct = g_cfg.resource_drop;

    for (int i = 0; i < 26; ++i) {
        int div = divs[i];
        if (div <= 0)
            continue;
        if (pct == DIFFICULTY_DROP_DEFAULT_PCT) {
            if ((fn_rand() % div) == 0)
                cargo[i] += 1.0f;
        } else {
            int den = div * 100;
            int add = pct / den;
            int rem = pct % den;
            if (rem > 0 && (fn_rand() % den) < rem)
                add += 1;
            if (add > 0)
                cargo[i] += (float)add;
        }
    }
}

static int __cdecl parkan_ship_drop_item_c(int ship_idx, int item_id, int *out_drop_type)
{
    *out_drop_type = (item_id == 6) ? 7 : item_id;
    /* Не трогаем квестовые/уникальные предметы (id >= 13) */
    if (ship_idx < 0 || ship_idx >= PARKAN_ENT_MAX || item_id < 0 || item_id >= 13)
        return 1;

    int pct = g_cfg.resource_drop;
    if (pct == DIFFICULTY_DROP_DEFAULT_PCT)
        return 1;

    float *slot = (float *)(uintptr_t)(PARKAN_ENT_CARGO_BASE +
                                       (uintptr_t)ship_idx * PARKAN_ENT_STRIDE +
                                       (uintptr_t)item_id * 4u);
    int raw_qty = (int)(*slot);
    int scaled = scale_qty_stochastic(raw_qty, pct, (FnCRand)(uintptr_t)PARKAN_ADDR_RAND);
    if (scaled <= 0)
        return 0;

    *slot = (float)scaled;
    return 1;
}

static __declspec(naked) void parkan_ship_drop_thunk(void)
{
    __asm {
        lea  eax, [ebp - 1Ch]
        push eax
        push dword ptr [ebp - 20h]
        push dword ptr [ebp + 14h]
        call parkan_ship_drop_item_c
        add  esp, 0Ch
        ret
    }
}

static void install_parkan_drop_hooks(void)
{
    if (g_parkan_drop_hooked)
        return;

    BYTE *p_planet_loot = (BYTE *)(uintptr_t)PARKAN_ADDR_PLANET_LOOT;
    BYTE *p_planet_tail = (BYTE *)(uintptr_t)(PARKAN_ADDR_PLANET_LOOT + 0x5Bu);
    BYTE *p_ship_cmp    = (BYTE *)(uintptr_t)0x0042FB2Du;
    BYTE *p_ship_drop   = (BYTE *)(uintptr_t)PARKAN_ADDR_SHIP_DROP;
    BYTE *p_ship_cont   = (BYTE *)(uintptr_t)PARKAN_ADDR_SHIP_DROP_CONT;
    BYTE *p_rand        = (BYTE *)(uintptr_t)PARKAN_ADDR_RAND;

    static const BYTE exp_planet_head[16] = {
        0xC7, 0x45, 0xE8, 0x00, 0x00, 0x00, 0x00, 0xEB,
        0x09, 0x8B, 0x55, 0xE8, 0x83, 0xC2, 0x01, 0x89
    };
    static const BYTE exp_planet_tail[12] = {
        0x8B, 0x55, 0xE8, 0xD9, 0x9C, 0x91, 0xA4, 0x6E, 0x48, 0x00, 0xEB, 0xA2
    };
    static const BYTE exp_ship_drop[31] = {
        0x83, 0x7D, 0xE0, 0x08, 0x0F, 0x84, 0x50, 0x01, 0x00, 0x00,
        0x83, 0x7D, 0xE0, 0x06, 0x75, 0x09, 0xC7, 0x45, 0xE4, 0x07,
        0x00, 0x00, 0x00, 0xEB, 0x06, 0x8B, 0x45, 0xE0, 0x89, 0x45, 0xE4
    };
    static const BYTE exp_ship_cont[5] = { 0xE9, 0x6A, 0xFE, 0xFF, 0xFF };
    static const BYTE exp_rand[8]      = { 0xE8, 0xFB, 0x21, 0x00, 0x00, 0x8B, 0x48, 0x14 };

    if (!verify_code_bytes(p_planet_loot, exp_planet_head, sizeof(exp_planet_head)) ||
        !verify_code_bytes(p_planet_tail, exp_planet_tail, sizeof(exp_planet_tail)) ||
        !verify_code_bytes(p_ship_cmp, exp_ship_drop, sizeof(exp_ship_drop)) ||
        !verify_code_bytes(p_ship_cont, exp_ship_cont, sizeof(exp_ship_cont)) ||
        !verify_code_bytes(p_rand, exp_rand, sizeof(exp_rand)))
        return;

    BYTE patch_planet[103];
    memset(patch_planet, 0x90, sizeof(patch_planet));
    patch_planet[0] = 0xFF; patch_planet[1] = 0x75; patch_planet[2] = 0xF4; /* push [ebp-0Ch] */
    patch_planet[3] = 0xE8;
    int32_t rel_pl = (int32_t)((uintptr_t)parkan_planet_loot_c - (uintptr_t)(p_planet_loot + 8));
    memcpy(patch_planet + 4, &rel_pl, sizeof(rel_pl));
    patch_planet[8] = 0x83; patch_planet[9] = 0xC4; patch_planet[10] = 0x04; /* add esp, 4 */

    BYTE patch_ship[21];
    memset(patch_ship, 0x90, sizeof(patch_ship));
    patch_ship[0] = 0xE8;
    int32_t rel_sh = (int32_t)((uintptr_t)parkan_ship_drop_thunk - (uintptr_t)(p_ship_drop + 5));
    memcpy(patch_ship + 1, &rel_sh, sizeof(rel_sh));
    patch_ship[5] = 0x85; patch_ship[6] = 0xC0; /* test eax, eax */
    patch_ship[7] = 0x0F; patch_ship[8] = 0x84; /* jz 0x0042FC87 */
    int32_t rel_cont = (int32_t)((uintptr_t)p_ship_cont - (uintptr_t)(p_ship_drop + 13));
    memcpy(patch_ship + 9, &rel_cont, sizeof(rel_cont));

    if (write_code_bytes(p_planet_loot, patch_planet, sizeof(patch_planet)) &&
        write_code_bytes(p_ship_drop, patch_ship, sizeof(patch_ship))) {
        g_parkan_drop_hooked = TRUE;
    }
}

/* ==================== Ресурсы и лут (WALK3D.DLL) ==================== */

static int __cdecl walk3d_roll_ammo_crates_c(int limit)
{
    if (g_walk3d_drop_base == 0 || limit <= 11)
        return 0;

    FnCRand fn_rand = (FnCRand)(g_walk3d_drop_base + WALK3D_RVA_RAND);
    int pct = g_cfg.resource_drop;
    if (pct == DIFFICULTY_DROP_DEFAULT_PCT)
        return ((fn_rand() % limit) > 10) ? 1 : 0;

    int num = (limit - 11) * pct;
    int den = limit * 100;
    int crates = num / den;
    int rem = num % den;
    if (rem > 0 && (fn_rand() % den) < rem)
        crates += 1;
    return crates;
}

static void __cdecl walk3d_robot_death_inv_c(int edi_shifted)
{
    if (g_walk3d_drop_base == 0)
        return;

    FnCRand fn_rand = (FnCRand)(g_walk3d_drop_base + WALK3D_RVA_RAND);
    FnWalkInvOp add_lvl = (FnWalkInvOp)(g_walk3d_drop_base + WALK3D_RVA_ADD_LVL_INV);

    int idx = (int)((unsigned int)edi_shifted >> 7);
    int qty = scale_qty_stochastic(1, g_cfg.resource_drop, fn_rand);
    if (idx >= 0 && idx < WALK3D_MAX_ROBOTS)
        g_walk3d_robot_drop_qty[idx] = qty;

    for (int i = 0; i < qty; ++i)
        add_lvl(7, 0);
}

static void __cdecl walk3d_robot_spawn_scrap_c(int robot_idx, uint32_t x, uint32_t y,
                                               uint32_t z, int item_id, int sector)
{
    if (g_walk3d_drop_base == 0)
        return;

    int qty = 1;
    if (robot_idx >= 0 && robot_idx < WALK3D_MAX_ROBOTS) {
        if (g_walk3d_robot_drop_qty[robot_idx] >= 0)
            qty = g_walk3d_robot_drop_qty[robot_idx];
        g_walk3d_robot_drop_qty[robot_idx] = -1;
    }
    if (qty <= 0)
        return;

    FnWalkSpawnItem spawn_fn = (FnWalkSpawnItem)(g_walk3d_drop_base + WALK3D_RVA_SPAWN_ITEM);
    g_walk3d_pending_drop_qty = qty;
    spawn_fn(x, y, z, item_id, sector);
    g_walk3d_pending_drop_qty = 0;
}

static __declspec(naked) void walk3d_robot_spawn_scrap_thunk(void)
{
    __asm {
        push dword ptr [esp + 14h]
        push dword ptr [esp + 14h]
        push dword ptr [esp + 14h]
        push dword ptr [esp + 14h]
        push dword ptr [esp + 14h]
        push esi
        call walk3d_robot_spawn_scrap_c
        add  esp, 18h
        ret
    }
}

static void __cdecl walk3d_record_spawn_slot_c(int slot)
{
    if (slot >= 0 && slot < WALK3D_MAX_OBJS)
        g_walk3d_pickup_qty[slot] = g_walk3d_pending_drop_qty;
}

static __declspec(naked) void walk3d_record_spawn_slot_thunk(void)
{
    __asm {
        push ecx
        push edx
        push ebp
        call walk3d_record_spawn_slot_c
        add  esp, 4
        pop  edx
        pop  ecx
        mov  eax, dword ptr [esp + 2Ch]
        lea  ebp, [ebp + ebp * 8]
        shl  ebp, 4
        ret
    }
}

static void __cdecl walk3d_pickup_transfer_c(int item_id, uintptr_t edi_obj_plus_8c)
{
    if (g_walk3d_drop_base == 0)
        return;

    FnCRand fn_rand     = (FnCRand)(g_walk3d_drop_base + WALK3D_RVA_RAND);
    FnWalkInvOp sub_lvl = (FnWalkInvOp)(g_walk3d_drop_base + WALK3D_RVA_SUB_LVL_INV);
    FnWalkInvOp add_plr = (FnWalkInvOp)(g_walk3d_drop_base + WALK3D_RVA_ADD_PLR_INV);

    if (item_id == 8) {
        int vanilla_amt = *(const int *)(g_walk3d_drop_base + WALK3D_RVA_FUEL_UNIT);
        int add_amt = vanilla_amt;
        uintptr_t shared = *(const uintptr_t *)(g_walk3d_drop_base + WALK3D_RVA_SHARED_PTR);
        int faction = shared ? *(const int *)(shared + 0x28u) : -1;

        /* На собственной колонии игрока (faction == 7) топливо не масштабируем */
        if (faction != 7 && vanilla_amt > 0 && g_cfg.resource_drop != DIFFICULTY_DROP_DEFAULT_PCT) {
            add_amt = scale_qty_stochastic(vanilla_amt, g_cfg.resource_drop, fn_rand);
            if (add_amt < 1)
                add_amt = 1;
        }
        g_walk3d_last_fuel_amt = add_amt;

        for (int i = 0; i < vanilla_amt; ++i)
            sub_lvl(8, 0);
        for (int i = 0; i < add_amt; ++i)
            add_plr(8, 0);
        return;
    }

    uintptr_t obj_ptr = edi_obj_plus_8c - 0x8Cu;
    uintptr_t arr_base = g_walk3d_drop_base + WALK3D_RVA_OBJ_ARRAY;
    int qty = 1;
    if (obj_ptr >= arr_base) {
        uintptr_t diff = obj_ptr - arr_base;
        if ((diff % WALK3D_OBJ_STRIDE) == 0) {
            uintptr_t slot = diff / WALK3D_OBJ_STRIDE;
            if (slot < WALK3D_MAX_OBJS) {
                int rec = g_walk3d_pickup_qty[slot];
                g_walk3d_pickup_qty[slot] = 0;
                if (item_id == 7 && rec > 1)
                    qty = rec;
            }
        }
    }

    for (int i = 0; i < qty; ++i) {
        sub_lvl(item_id, 0);
        add_plr(item_id, 0);
    }
}

static BOOL verify_walk3d_pickup_site(const BYTE *p, uintptr_t base)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;

    static const BYTE exp_head[6] = { 0x83, 0xFD, 0x08, 0x75, 0x2F, 0xA1 };
    static const BYTE exp_tail[22] = {
        0x6A, 0x00, 0x55, 0xE8, 0xBB, 0x59, 0xFF, 0xFF, 0x83, 0xC4, 0x08,
        0x6A, 0x00, 0x55, 0xE8, 0xD0, 0x57, 0xFF, 0xFF, 0x83, 0xC4, 0x08
    };
    return memcmp(p, exp_head, sizeof(exp_head)) == 0 &&
           *(const uintptr_t *)(p + 6) == base + WALK3D_RVA_FUEL_UNIT &&
           p[37] == 0xA1 &&
           *(const uintptr_t *)(p + 38) == base + WALK3D_RVA_FUEL_UNIT &&
           memcmp(p + 52, exp_tail, sizeof(exp_tail)) == 0;
}

static void install_walk3d_drop_hooks(void)
{
    if (g_walk3d_drop_hooked)
        return;

    HMODULE w3d = GetModuleHandleA("walk3d.dll");
    if (!w3d)
        w3d = GetModuleHandleA("WALK3D.DLL");
    if (!w3d)
        return;

    uintptr_t base = (uintptr_t)w3d;

    BYTE *p_rand      = (BYTE *)(base + WALK3D_RVA_RAND);
    BYTE *p_ammo      = (BYTE *)(base + WALK3D_RVA_AMMO_SPAWN);
    BYTE *p_rob_inv   = (BYTE *)(base + WALK3D_RVA_ROBOT_INV_7);
    BYTE *p_rob_sp_b  = (BYTE *)(base + 0x00012DC2u);
    BYTE *p_rob_sp_id = (BYTE *)(base + 0x00012DB4u);
    BYTE *p_rob_sp    = (BYTE *)(base + WALK3D_RVA_ROBOT_SPAWN_7);
    BYTE *p_slot      = (BYTE *)(base + WALK3D_RVA_SPAWN_SLOT);
    BYTE *p_pickup    = (BYTE *)(base + WALK3D_RVA_PICKUP_XFER);
    BYTE *p_hud_fuel  = (BYTE *)(base + WALK3D_RVA_HUD_FUEL_NUM);

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p_rand, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (p_rand[0] != 0xA1 || *(const uintptr_t *)(p_rand + 1) != base + WALK3D_RVA_RAND_STATE ||
        p_rand[5] != 0x8D || p_rand[6] != 0x0C || p_rand[7] != 0x40)
        return;

    static const BYTE exp_ammo[20] = {
        0xE8, 0x2A, 0x5B, 0x00, 0x00, 0x99, 0xF7, 0x7C, 0x24, 0x10,
        0x33, 0xC0, 0x83, 0xFA, 0x0A, 0x0F, 0x9F, 0xC0, 0x8B, 0xE8
    };
    static const BYTE exp_rob_inv[12] = {
        0x6A, 0x00, 0x6A, 0x07, 0xE8, 0xBD, 0xEF, 0xFE, 0xFF, 0x83, 0xC4, 0x08
    };
    static const BYTE exp_rob_sp[10] = {
        0x51, 0x52, 0xE8, 0xE7, 0xA0, 0xFF, 0xFF, 0x83, 0xC4, 0x14
    };
    static const BYTE exp_rob_id[2] = { 0x6A, 0x07 };
    static const BYTE exp_slot[11] = {
        0x8B, 0x44, 0x24, 0x28, 0x8D, 0x6C, 0xED, 0x00, 0xC1, 0xE5, 0x04
    };

    if (!verify_code_bytes(p_ammo, exp_ammo, sizeof(exp_ammo)) ||
        !verify_code_bytes(p_rob_inv, exp_rob_inv, sizeof(exp_rob_inv)) ||
        !verify_code_bytes(p_rob_sp_b, exp_rob_sp, sizeof(exp_rob_sp)) ||
        !verify_code_bytes(p_rob_sp_id, exp_rob_id, sizeof(exp_rob_id)) ||
        !verify_code_bytes(p_slot, exp_slot, sizeof(exp_slot)) ||
        !verify_walk3d_pickup_site(p_pickup, base))
        return;

    if (!VirtualQuery(p_hud_fuel, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (p_hud_fuel[0] != 0x8B || p_hud_fuel[1] != 0x0D ||
        *(const uintptr_t *)(p_hud_fuel + 2) != base + WALK3D_RVA_FUEL_UNIT ||
        p_hud_fuel[6] != 0x51)
        return;

    for (int i = 0; i < WALK3D_MAX_ROBOTS; ++i)
        g_walk3d_robot_drop_qty[i] = -1;
    memset(g_walk3d_pickup_qty, 0, sizeof(g_walk3d_pickup_qty));
    g_walk3d_pending_drop_qty = 0;
    g_walk3d_last_fuel_amt    = *(const int *)(base + WALK3D_RVA_FUEL_UNIT);
    g_walk3d_drop_base        = base;

    BYTE patch_ammo[20];
    memset(patch_ammo, 0x90, sizeof(patch_ammo));
    patch_ammo[0] = 0xFF; patch_ammo[1] = 0x74; patch_ammo[2] = 0x24; patch_ammo[3] = 0x10;
    patch_ammo[4] = 0xE8;
    int32_t rel = (int32_t)((uintptr_t)walk3d_roll_ammo_crates_c - (uintptr_t)(p_ammo + 9));
    memcpy(patch_ammo + 5, &rel, sizeof(rel));
    patch_ammo[9]  = 0x83; patch_ammo[10] = 0xC4; patch_ammo[11] = 0x04;
    patch_ammo[12] = 0x8B; patch_ammo[13] = 0xE8;

    BYTE patch_rob_inv[12];
    memset(patch_rob_inv, 0x90, sizeof(patch_rob_inv));
    patch_rob_inv[0] = 0x57; /* push edi */
    patch_rob_inv[1] = 0xE8;
    rel = (int32_t)((uintptr_t)walk3d_robot_death_inv_c - (uintptr_t)(p_rob_inv + 6));
    memcpy(patch_rob_inv + 2, &rel, sizeof(rel));
    patch_rob_inv[6] = 0x83; patch_rob_inv[7] = 0xC4; patch_rob_inv[8] = 0x04;

    BYTE patch_rob_sp[5];
    patch_rob_sp[0] = 0xE8;
    rel = (int32_t)((uintptr_t)walk3d_robot_spawn_scrap_thunk - (uintptr_t)(p_rob_sp + 5));
    memcpy(patch_rob_sp + 1, &rel, sizeof(rel));

    BYTE patch_slot[11];
    memset(patch_slot, 0x90, sizeof(patch_slot));
    patch_slot[0] = 0xE8;
    rel = (int32_t)((uintptr_t)walk3d_record_spawn_slot_thunk - (uintptr_t)(p_slot + 5));
    memcpy(patch_slot + 1, &rel, sizeof(rel));

    BYTE patch_pickup[74];
    memset(patch_pickup, 0x90, sizeof(patch_pickup));
    patch_pickup[0] = 0x57; /* push edi */
    patch_pickup[1] = 0x55; /* push ebp */
    patch_pickup[2] = 0xE8;
    rel = (int32_t)((uintptr_t)walk3d_pickup_transfer_c - (uintptr_t)(p_pickup + 7));
    memcpy(patch_pickup + 3, &rel, sizeof(rel));
    patch_pickup[7] = 0x83; patch_pickup[8] = 0xC4; patch_pickup[9] = 0x08;

    BYTE patch_hud_fuel[6];
    uintptr_t p_last_fuel = (uintptr_t)&g_walk3d_last_fuel_amt;
    patch_hud_fuel[0] = 0x8B; patch_hud_fuel[1] = 0x0D;
    memcpy(patch_hud_fuel + 2, &p_last_fuel, sizeof(p_last_fuel));

    if (write_code_bytes(p_ammo, patch_ammo, sizeof(patch_ammo)) &&
        write_code_bytes(p_rob_inv, patch_rob_inv, sizeof(patch_rob_inv)) &&
        write_code_bytes(p_rob_sp, patch_rob_sp, sizeof(patch_rob_sp)) &&
        write_code_bytes(p_slot, patch_slot, sizeof(patch_slot)) &&
        write_code_bytes(p_pickup, patch_pickup, sizeof(patch_pickup)) &&
        write_code_bytes(p_hud_fuel, patch_hud_fuel, sizeof(patch_hud_fuel))) {
        g_walk3d_drop_hooked = TRUE;
    }
}

static void save_config_to_ini(const DifficultyConfig *cfg)
{
    char buf[32];
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->space_incoming);
    WritePrivateProfileStringA("Difficulty", "SpaceIncoming", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->space_outgoing);
    WritePrivateProfileStringA("Difficulty", "SpaceOutgoing", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->walk_incoming);
    WritePrivateProfileStringA("Difficulty", "WalkIncoming", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->walk_outgoing);
    WritePrivateProfileStringA("Difficulty", "WalkOutgoing", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->resource_drop);
    WritePrivateProfileStringA("Difficulty", "ResourceDrop", buf, g_ini_path);
}

void difficulty_init(void)
{
    if (!g_init) {
        g_init = TRUE;
        init_ini_path();

        g_cfg.space_incoming = clamp_pct((int)GetPrivateProfileIntA("Difficulty", "SpaceIncoming", DIFFICULTY_DEFAULT_PCT, g_ini_path));
        g_cfg.space_outgoing = clamp_pct((int)GetPrivateProfileIntA("Difficulty", "SpaceOutgoing", DIFFICULTY_DEFAULT_PCT, g_ini_path));
        g_cfg.walk_incoming  = clamp_pct((int)GetPrivateProfileIntA("Difficulty", "WalkIncoming",  DIFFICULTY_DEFAULT_PCT, g_ini_path));
        g_cfg.walk_outgoing  = clamp_pct((int)GetPrivateProfileIntA("Difficulty", "WalkOutgoing",  DIFFICULTY_DEFAULT_PCT, g_ini_path));
        g_cfg.resource_drop  = clamp_drop_pct((int)GetPrivateProfileIntA("Difficulty", "ResourceDrop", DIFFICULTY_DROP_DEFAULT_PCT, g_ini_path));
    }

    install_parkan_hooks();
    install_walk3d_hooks();
    install_parkan_drop_hooks();
    install_walk3d_drop_hooks();
}

void difficulty_get(DifficultyConfig *out)
{
    if (!g_init)
        difficulty_init();
    if (out)
        *out = g_cfg;
}

void difficulty_set(const DifficultyConfig *cfg)
{
    if (!cfg)
        return;
    if (!g_init)
        difficulty_init();

    DifficultyConfig next;
    next.space_incoming = clamp_pct(cfg->space_incoming);
    next.space_outgoing = clamp_pct(cfg->space_outgoing);
    next.walk_incoming  = clamp_pct(cfg->walk_incoming);
    next.walk_outgoing  = clamp_pct(cfg->walk_outgoing);
    next.resource_drop  = clamp_drop_pct(cfg->resource_drop);

    if (next.space_incoming != g_cfg.space_incoming)
        g_accum_space_in = 50;
    if (next.space_outgoing != g_cfg.space_outgoing)
        g_accum_space_out = 50;
    if (next.walk_incoming != g_cfg.walk_incoming)
        g_accum_walk_in = 50;
    if (next.walk_outgoing != g_cfg.walk_outgoing)
        g_accum_walk_out = 50;

    g_cfg = next;
    save_config_to_ini(&g_cfg);

    if (!g_walk3d_hooked)
        install_walk3d_hooks();
    if (!g_walk3d_drop_hooked)
        install_walk3d_drop_hooks();
}

void difficulty_shutdown(void)
{
    if (g_space_in_tramp && !g_parkan_hooked) {
        VirtualFree(g_space_in_tramp, 0, MEM_RELEASE);
        g_space_in_tramp = NULL;
        g_space_in_orig  = NULL;
    }
}

void WINAPI ParkanDifficultyGetConfig(int *space_in, int *space_out, int *walk_in, int *walk_out)
{
    DifficultyConfig cur;
    difficulty_get(&cur);
    if (space_in)  *space_in  = cur.space_incoming;
    if (space_out) *space_out = cur.space_outgoing;
    if (walk_in)   *walk_in   = cur.walk_incoming;
    if (walk_out)  *walk_out  = cur.walk_outgoing;
}

void WINAPI ParkanDifficultySetConfig(int space_in, int space_out, int walk_in, int walk_out)
{
    DifficultyConfig next;
    difficulty_get(&next);
    next.space_incoming = space_in;
    next.space_outgoing = space_out;
    next.walk_incoming  = walk_in;
    next.walk_outgoing  = walk_out;
    difficulty_set(&next);
}

int WINAPI ParkanDifficultyGetResourceDrop(void)
{
    DifficultyConfig cur;
    difficulty_get(&cur);
    return cur.resource_drop;
}

void WINAPI ParkanDifficultySetResourceDrop(int pct)
{
    DifficultyConfig next;
    difficulty_get(&next);
    next.resource_drop = pct;
    difficulty_set(&next);
}
