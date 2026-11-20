/*
 * Настройки сложности («Паркан: Хроники Империи») и перехват расчёта урона.
 *
 * Хранит 4 множителя урона (50%..200%, шаг 5%, по умолчанию 100%) в секции
 * [Difficulty] файла setting.ini и патчит в памяти:
 *   1) Космос (PARKAN.EXE):
 *      - входящий урон по игроку: 0x004331B0 (вызовы 0x0042C537, 0x004304F9, 0x00430997)
 *      - исходящий урон игрока:   0x0042D27B..0x0042D2AB (вызов 0x00432F70 при shooter == -1)
 *   2) Пеший режим (WALK3D.DLL, относительно GetModuleHandleA("walk3d.dll")):
 *      - входящие попадания:      base + 0xADB9 (вызов _ftol перед прибавлением к 10163AAC)
 *      - входящие зоны поражения: base + 0x25585, 0x258AD, 0x259E3, 0x25B19, 0x25C4F
 *      - исходящие попадания:     base + 0xB86E (вызов _ftol при shooter_id < 0 в [esi+58h])
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "difficulty.h"

/* Базовый адрес WALK3D.DLL в файле до релокаций */
#define WALK3D_RVA_PROJ_IN    0x0000ADB9u
#define WALK3D_RVA_PROJ_OUT   0x0000B86Eu
#define WALK3D_RVA_HAZ_FS     0x00025585u
#define WALK3D_RVA_HAZ_V1     0x000258ADu
#define WALK3D_RVA_HAZ_V2     0x000259E3u
#define WALK3D_RVA_HAZ_V3     0x00025B19u
#define WALK3D_RVA_HAZ_V4     0x00025C4Fu
#define WALK3D_RVA_FTOL       0x0002E0A0u
#define WALK3D_RVA_HUD_MODE   0x0003B2B4u
#define WALK3D_RVA_PLAYER_DMG 0x00163AACu

#define PARKAN_ADDR_SPACE_IN  0x004331B0u
#define PARKAN_ADDR_SPACE_OUT 0x0042D27Bu
#define PARKAN_ADDR_ENT_STEP  0x00432F70u
#define PARKAN_ENT_HP_BASE    0x00486E74u
#define PARKAN_ENT_SRC_BASE   0x00486E88u
#define PARKAN_ENT_STRIDE     0x0000010Cu
#define PARKAN_ENT_MAX        0x91

typedef int (__cdecl *FnSpacePlayerDamage)(int dmg);
typedef int (__cdecl *FnSpaceEntityDamage)(int target_idx, int dmg);

static DifficultyConfig g_cfg = {
    DIFFICULTY_DEFAULT_PCT,
    DIFFICULTY_DEFAULT_PCT,
    DIFFICULTY_DEFAULT_PCT,
    DIFFICULTY_DEFAULT_PCT
};

static int g_accum_space_in  = 50;
static int g_accum_space_out = 50;
static int g_accum_walk_in   = 50;
static int g_accum_walk_out  = 50;

static BOOL g_init          = FALSE;
static BOOL g_parkan_hooked = FALSE;
static BOOL g_walk3d_hooked = FALSE;
static char g_ini_path[MAX_PATH] = "setting.ini";

static BYTE                *g_space_in_tramp = NULL;
static FnSpacePlayerDamage  g_space_in_orig  = NULL;
static uintptr_t            g_walk3d_base    = 0;
static void                *g_walk3d_ftol    = NULL;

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

static int clamp_pct(int val)
{
    if (val < DIFFICULTY_MIN_PCT)
        val = DIFFICULTY_MIN_PCT;
    if (val > DIFFICULTY_MAX_PCT)
        val = DIFFICULTY_MAX_PCT;
    return ((val + (DIFFICULTY_STEP_PCT / 2)) / DIFFICULTY_STEP_PCT) * DIFFICULTY_STEP_PCT;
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
    }

    install_parkan_hooks();
    install_walk3d_hooks();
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
    next.space_incoming = space_in;
    next.space_outgoing = space_out;
    next.walk_incoming  = walk_in;
    next.walk_outgoing  = walk_out;
    difficulty_set(&next);
}
