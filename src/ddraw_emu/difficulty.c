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
 *        выпадение «Обломков робота» (id 7) с роботов и подбор «Топлива» (id 8)
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "difficulty.h"
#include "game_ver.h"

/* Смещения WALK3D.DLL относительно базы модуля */
#define WALK3D_RVA_PROJ_IN       WR(0x0000ADB9u)
#define WALK3D_RVA_PROJ_OUT      WR(0x0000B86Eu)
#define WALK3D_RVA_HAZ_FS        WR(0x00025585u)
#define WALK3D_RVA_HAZ_V1        WR(0x000258ADu)
#define WALK3D_RVA_HAZ_V2        WR(0x000259E3u)
#define WALK3D_RVA_HAZ_V3        WR(0x00025B19u)
#define WALK3D_RVA_HAZ_V4        WR(0x00025C4Fu)
#define WALK3D_RVA_FTOL          WR(0x0002E0A0u)
#define WALK3D_RVA_HUD_MODE      WR(0x0003B2B4u)
#define WALK3D_RVA_PLAYER_DMG    WR(0x00163AACu)

#define WALK3D_RVA_ADD_PLR_INV   WR(0x00001EE0u)
#define WALK3D_RVA_ADD_LVL_INV   WR(0x00001FD0u)
#define WALK3D_RVA_SUB_LVL_INV   WR(0x000020C0u)
#define WALK3D_RVA_PICKUP_XFER   WR(0x0000C6C9u)
#define WALK3D_RVA_HUD_FUEL_NUM  WR(0x0000C7A3u)
#define WALK3D_RVA_SPAWN_ITEM    WR(0x0000CEB0u)
#define WALK3D_RVA_SPAWN_SLOT    WR(0x0000CF15u)
#define WALK3D_RVA_ROBOT_SPAWN_7 WR(0x00012DC4u)
#define WALK3D_RVA_ROBOT_INV_7   WR(0x0001300Au)
#define WALK3D_RVA_AMMO_SPAWN    WR(0x00027E01u)
#define WALK3D_RVA_RAND          WR(0x0002D930u)
#define WALK3D_RVA_RAND_STATE    WR(0x0003C14Cu)
#define WALK3D_RVA_FUEL_UNIT     WR(0x0003B28Cu)
#define WALK3D_RVA_OBJ_ARRAY     WR(0x0003F710u)
#define WALK3D_RVA_SHARED_PTR    WR(0x0004C608u)
#define WALK3D_OBJ_STRIDE        0x90u
#define WALK3D_MAX_ROBOTS        512
#define WALK3D_MAX_OBJS          256

#define PARKAN_ADDR_SPACE_IN       PV(0x004331B0u)
#define PARKAN_ADDR_SPACE_OUT      PV(0x0042D27Bu)
#define PARKAN_ADDR_ENT_STEP       PV(0x00432F70u)
#define PARKAN_ADDR_SPAWN_FLEET    PV(0x00429DA0u)
#define PARKAN_ADDR_PLANET_LOOT    PV(0x004290AAu)
#define PARKAN_ADDR_SHIP_DROP      PV(0x0042FB37u)
#define PARKAN_ADDR_SHIP_DROP_CONT PV(0x0042FC87u)
#define PARKAN_ADDR_RAND           PV(0x004380B0u)
#define PARKAN_ADDR_LOOT_DIVS      PV(0x0044AD88u)
#define PARKAN_ENT_ACTIVE_BASE     PV(0x00486E4Cu)
#define PARKAN_ENT_HP_BASE         PV(0x00486E74u)
#define PARKAN_ENT_SRC_BASE        PV(0x00486E88u)
#define PARKAN_ENT_CARGO_BASE      PV(0x00486EA4u)
#define PARKAN_ENT_STRIDE          0x0000010Cu
#define PARKAN_ENT_MAX             0x91
#define PARKAN_ENT_RESERVE_SLOTS   16
#define PARKAN_ADDR_MISSION_REWARD PV(0x00498260u)
#define PARKAN_ADDR_MISSION_TEXT   PV(0x00498264u)
#define PARKAN_ADDR_SHARED_MTEXT   PV(0x00458894u)
#define PARKAN_MISSION_TEXT_CAP    252u
#define PARKAN_ADDR_M_FMT_C0       PV(0x0041CCF6u)
#define PARKAN_ADDR_M_FMT_C1       PV(0x0041CDECu)
#define PARKAN_ADDR_M_FMT_C2       PV(0x0041CEE8u)
#define PARKAN_ADDR_M_FMT_C3       PV(0x0041D001u)
#define PARKAN_ADDR_M_FMT_C4       PV(0x0041D119u)
#define PARKAN_ADDR_M_FMT_C5       PV(0x0041D231u)
#define PARKAN_ADDR_M_FMT_C6       PV(0x0041D3EAu)

typedef int (__cdecl *FnSpacePlayerDamage)(int dmg);
typedef int (__cdecl *FnSpaceEntityDamage)(int target_idx, int dmg);
typedef int (__cdecl *FnSpaceSpawnFleet)(int planet_ent, int count, int role);
typedef int (__cdecl *FnCRand)(void);
typedef int (__cdecl *FnWalkInvOp)(int item_id, int faction);
typedef int (__cdecl *FnWalkSpawnItem)(uint32_t x, uint32_t y, uint32_t z, int item_id, int sector);
typedef void *(__stdcall *FnRsLoad)(void *lib, int index);

static DifficultyConfig g_cfg = {
    DIFFICULTY_DEFAULT_PCT,
    DIFFICULTY_DEFAULT_PCT,
    DIFFICULTY_DEFAULT_PCT,
    DIFFICULTY_DEFAULT_PCT,
    DIFFICULTY_PIRATE_DEFAULT_PCT,
    DIFFICULTY_PIRATE_ARRIVAL_DEFAULT,
    DIFFICULTY_DROP_DEFAULT_PCT,
    DIFFICULTY_MISSION_DEFAULT_PCT
};

static int g_accum_space_in  = 50;
static int g_accum_space_out = 50;
static int g_accum_walk_in   = 50;
static int g_accum_walk_out  = 50;

static BOOL g_init                  = FALSE;
static BOOL g_parkan_hooked         = FALSE;
static BOOL g_walk3d_hooked         = FALSE;
static BOOL g_parkan_drop_hooked    = FALSE;
static BOOL g_walk3d_drop_hooked    = FALSE;
static BOOL g_parkan_mission_hooked = FALSE;
static BOOL g_parkan_pirate_hooked  = FALSE;
static char g_ini_path[MAX_PATH] = "setting.ini";

static FnRsLoad g_rs_load_orig = NULL;

static BOOL        g_mission_valid       = FALSE;
static int         g_mission_base_reward = 0;
static int         g_mission_last_scaled = 0;
static const char *g_mission_fmt         = NULL;
static BOOL        g_mission_has_planet  = FALSE;
static int         g_mission_planet_num  = 0;
static char        g_mission_last_text[PARKAN_MISSION_TEXT_CAP] = {0};

static BYTE                *g_space_in_tramp    = NULL;
static FnSpacePlayerDamage  g_space_in_orig     = NULL;
static BYTE                *g_spawn_fleet_tramp = NULL;
static FnSpaceSpawnFleet    g_spawn_fleet_orig  = NULL;
static uintptr_t            g_walk3d_base      = 0;
static void                *g_walk3d_ftol      = NULL;
static uintptr_t            g_walk3d_drop_base = 0;

static int g_walk3d_robot_drop_qty[WALK3D_MAX_ROBOTS];
static int g_walk3d_pickup_qty[WALK3D_MAX_OBJS];
static int g_walk3d_pending_drop_qty = 0;
static int g_walk3d_last_fuel_amt    = 0;
static int g_walk3d_fuel_raw_amt     = 0;
static int g_walk3d_fuel_scaled_amt  = 0;
static BOOL g_walk3d_fuel_amount_valid = FALSE;
static LONG g_pirate_spawn_trace_count = 0;

static void install_walk3d_drop_hooks(void);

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

static void pirate_arrival_trace(const char *format, ...)
{
    char path[MAX_PATH] = {0};
    DWORD exe_len = GetModuleFileNameA(NULL, path, MAX_PATH);
    if (!exe_len || exe_len >= MAX_PATH)
        return;
    path[exe_len] = '\0';
    char *slash = strrchr(path, '\\');
    if (!slash)
        return;
    slash[1] = '\0';
    size_t path_len = strlen(path);
    _snprintf_s(path + path_len, sizeof(path) - path_len, _TRUNCATE, "ddraw_pirate.log");

    char message[256];
    va_list args;
    va_start(args, format);
    _vsnprintf_s(message, sizeof(message), _TRUNCATE, format, args);
    va_end(args);

    SYSTEMTIME now;
    GetLocalTime(&now);
    char line[320];
    int len = _snprintf_s(line, sizeof(line), _TRUNCATE,
                          "[%02u:%02u:%02u.%03u] %s\r\n",
                          now.wHour, now.wMinute, now.wSecond, now.wMilliseconds, message);
    if (len <= 0)
        return;

    HANDLE file = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return;
    DWORD written = 0;
    WriteFile(file, line, (DWORD)len, &written, NULL);
    CloseHandle(file);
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

static int clamp_pirate_pct(int val)
{
    return clamp_range_step(val, DIFFICULTY_PIRATE_MIN_PCT, DIFFICULTY_PIRATE_MAX_PCT, DIFFICULTY_PIRATE_STEP_PCT);
}

static int clamp_drop_pct(int val)
{
    return clamp_range_step(val, DIFFICULTY_DROP_MIN_PCT, DIFFICULTY_DROP_MAX_PCT, DIFFICULTY_DROP_STEP_PCT);
}

static int clamp_mission_pct(int val)
{
    return clamp_range_step(val, DIFFICULTY_MISSION_MIN_PCT, DIFFICULTY_MISSION_MAX_PCT, DIFFICULTY_MISSION_STEP_PCT);
}

static int scale_mission_reward(int raw_reward, int pct)
{
    if (raw_reward <= 0 || pct == DIFFICULTY_MISSION_DEFAULT_PCT)
        return raw_reward;
    int scaled = (raw_reward * pct + 50) / 100;
    if (scaled < 1)
        scaled = 1;
    return scaled;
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

static int predict_scaled_qty(int raw_qty, int pct)
{
    if (raw_qty <= 0 || pct == DIFFICULTY_DROP_DEFAULT_PCT)
        return raw_qty;
    int scaled = (raw_qty * pct + 50) / 100;
    return scaled > 0 ? scaled : 1;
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

static void **find_ngi_import_slot(HMODULE module, const char *function_name)
{
    if (!module || !function_name)
        return NULL;

    BYTE *base = (BYTE *)module;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE)
        return NULL;

    IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
        nt->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_IMPORT)
        return NULL;

    DWORD import_rva =
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!import_rva)
        return NULL;

    HMODULE ngi = GetModuleHandleA("NGI32.DLL");
    if (!ngi)
        ngi = GetModuleHandleA("ngi32.dll");
    FARPROC expected = ngi ? GetProcAddress(ngi, function_name) : NULL;
    if (!expected)
        return NULL;

    IMAGE_IMPORT_DESCRIPTOR *desc =
        (IMAGE_IMPORT_DESCRIPTOR *)(base + import_rva);
    for (; desc->Name; ++desc) {
        const char *dll_name = (const char *)(base + desc->Name);
        if (_stricmp(dll_name, "NGI32.DLL") != 0)
            continue;

        IMAGE_THUNK_DATA32 *iat = (IMAGE_THUNK_DATA32 *)(base + desc->FirstThunk);
        if (!desc->OriginalFirstThunk) {
            for (; iat->u1.Function; ++iat) {
                if ((FARPROC)(uintptr_t)iat->u1.Function == expected)
                    return (void **)&iat->u1.Function;
            }
            continue;
        }

        IMAGE_THUNK_DATA32 *imports =
            (IMAGE_THUNK_DATA32 *)(base + desc->OriginalFirstThunk);
        for (; iat->u1.Function; ++iat, ++imports) {
            if (IMAGE_SNAP_BY_ORDINAL32(imports->u1.Ordinal)) {
                LPCSTR ordinal = (LPCSTR)(uintptr_t)IMAGE_ORDINAL32(imports->u1.Ordinal);
                if (GetProcAddress(ngi, ordinal) == expected)
                    return (void **)&iat->u1.Function;
            } else {
                IMAGE_IMPORT_BY_NAME *import_name =
                    (IMAGE_IMPORT_BY_NAME *)(base + imports->u1.AddressOfData);
                if (strcmp((const char *)import_name->Name, function_name) == 0)
                    return (void **)&iat->u1.Function;
            }
        }
    }
    return NULL;
}

static BOOL replace_import_slot(void **slot, void *replacement, void **original)
{
    if (!slot || !*slot || !replacement || !original)
        return FALSE;

    DWORD old_protect = 0;
    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old_protect))
        return FALSE;
    *original = *slot;
    *slot = replacement;
    VirtualProtect(slot, sizeof(*slot), old_protect, &old_protect);
    return TRUE;
}

static size_t readable_range_size(const void *ptr, size_t limit)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!ptr || !limit || !VirtualQuery(ptr, &mbi, sizeof(mbi)) ||
        mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
        (mbi.Protect & 0xFFu) == PAGE_EXECUTE)
        return 0;

    uintptr_t region_end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    uintptr_t address = (uintptr_t)ptr;
    if (region_end <= address)
        return 0;
    size_t available = (size_t)(region_end - address);
    return available < limit ? available : limit;
}

static const BYTE *find_bytes_bounded(const BYTE *data, size_t data_len,
                                      const char *needle, size_t needle_len)
{
    if (!data || !needle || needle_len == 0 || data_len < needle_len)
        return NULL;
    for (size_t i = 0; i <= data_len - needle_len; ++i) {
        if (memcmp(data + i, needle, needle_len) == 0)
            return data + i;
    }
    return NULL;
}

static BYTE *read_scenario_field(const BYTE **cursor, const BYTE *end,
                                 const char *field_name)
{
    const BYTE *newline = (const BYTE *)memchr(*cursor, '\n', (size_t)(end - *cursor));
    if (!newline || ++newline >= end)
        return NULL;

    while (newline < end && (*newline == ' ' || *newline == '\t'))
        ++newline;
    if (newline >= end || *newline < '0' || *newline > '9')
        return NULL;

    BYTE *digit = (BYTE *)newline;
    while (newline < end && *newline >= '0' && *newline <= '9')
        ++newline;
    if (newline - (const BYTE *)digit != 1)
        return NULL;
    while (newline < end && (*newline == ' ' || *newline == '\t'))
        ++newline;

    size_t name_len = strlen(field_name);
    if ((size_t)(end - newline) < name_len ||
        memcmp(newline, field_name, name_len) != 0)
        return NULL;
    newline += name_len;
    if (newline < end && *newline != '\r' && *newline != '\n' &&
        *newline != ' ' && *newline != '\t')
        return NULL;

    *cursor = newline;
    return digit;
}

static BOOL disable_hunters_appear_event(void *resource)
{
    if (!resource) {
        pirate_arrival_trace("scenario resource is null");
        return TRUE;
    }

    const BYTE *data = (const BYTE *)resource;
    size_t data_len = readable_range_size(resource, 2048u);
    if (!data_len) {
        pirate_arrival_trace("scenario resource is unreadable: %p", resource);
        return TRUE;
    }
    static const char marker[] = "(EVENT_HUNTERS_APPEAR)";
    const BYTE *event = find_bytes_bounded(data, data_len, marker, sizeof(marker) - 1u);
    if (!event) {
        pirate_arrival_trace("hunter event marker missing: index data=%p bytes=%u",
                             resource, (unsigned)data_len);
        return TRUE;
    }
    const BYTE *after_event = event + sizeof(marker) - 1u;
    size_t remaining = data_len - (size_t)(after_event - data);
    if (find_bytes_bounded(after_event, remaining, marker, sizeof(marker) - 1u)) {
        pirate_arrival_trace("duplicate hunter event marker in resource=%p", resource);
        return FALSE;
    }

    const BYTE *end = data + data_len;
    const BYTE *cursor = event;
    BYTE *permission_value = read_scenario_field(&cursor, end, "Permission");
    BYTE *delay_value = read_scenario_field(&cursor, end, "Delay time (sec)");
    BYTE *object_count_value = read_scenario_field(&cursor, end, "Objects num for create");
    if (!permission_value || !delay_value || !object_count_value ||
        (*permission_value != '0' && *permission_value != '1') ||
        *delay_value != '5' ||
        (*object_count_value != '0' && *object_count_value != '3')) {
        pirate_arrival_trace("hunter event fields did not match in resource=%p", resource);
        return FALSE;
    }
    if (*permission_value == '0' && *object_count_value == '0') {
        pirate_arrival_trace("hunter event already disabled in resource=%p", resource);
        return TRUE;
    }

    /* A zero object count makes the trailing records inert without changing resource size. */
    DWORD old_protect = 0;
    if (!VirtualProtect(permission_value, sizeof(*permission_value),
                        PAGE_READWRITE, &old_protect)) {
        pirate_arrival_trace("could not write hunter event permission in resource=%p", resource);
        return FALSE;
    }
    *permission_value = '0';
    DWORD ignored_protect = 0;
    VirtualProtect(permission_value, sizeof(*permission_value),
                   old_protect, &ignored_protect);

    if (*object_count_value != '0') {
        if (!VirtualProtect(object_count_value, sizeof(*object_count_value),
                            PAGE_READWRITE, &old_protect)) {
            pirate_arrival_trace("could not write hunter event object count in resource=%p", resource);
            return FALSE;
        }
        *object_count_value = '0';
        VirtualProtect(object_count_value, sizeof(*object_count_value),
                       old_protect, &ignored_protect);
    }
    pirate_arrival_trace("hunter event disabled in resource=%p", resource);
    return TRUE;
}

static void * __stdcall hook_rs_load(void *lib, int index)
{
    if (!g_rs_load_orig)
        return NULL;
    void *resource = g_rs_load_orig(lib, index);
    if (!g_cfg.pirate_arrival_enabled && (index == 0 || index == 5)) {
        BOOL handled = disable_hunters_appear_event(resource);
        pirate_arrival_trace("rsLoad index=%d resource=%p handled=%d", index, resource, handled);
        if (!handled)
            OutputDebugStringA("Parkan: found an invalid pirate arrival scenario resource.\n");
    }
    return resource;
}

static void install_pirate_arrival_hooks(void)
{
    if (g_rs_load_orig)
        return;

    void **slot = find_ngi_import_slot(GetModuleHandleA(NULL), "rsLoad");
    if (!slot || *slot == (void *)hook_rs_load) {
        pirate_arrival_trace("rsLoad hook installation failed: import slot not found");
        OutputDebugStringA("Parkan: could not resolve the NGI32 rsLoad import.\n");
        return;
    }

    void *original = NULL;
    if (!replace_import_slot(slot, (void *)hook_rs_load, &original)) {
        pirate_arrival_trace("rsLoad hook installation failed: VirtualProtect failed");
        OutputDebugStringA("Parkan: could not install the NGI32 rsLoad hook.\n");
        return;
    }
    g_rs_load_orig = (FnRsLoad)original;
    pirate_arrival_trace("rsLoad hook installed slot=%p original=%p",
                         (void *)slot, original);
}

static void __cdecl walk3d_update_fuel_display_amount_c(void)
{
    if (g_walk3d_drop_base == 0)
        return;

    volatile int *fuel_amt = (volatile int *)(g_walk3d_drop_base + WALK3D_RVA_FUEL_UNIT);
    int current_amt = *fuel_amt;
    if (!g_walk3d_fuel_amount_valid) {
        g_walk3d_fuel_raw_amt = current_amt;
        g_walk3d_fuel_amount_valid = TRUE;
    }

    g_walk3d_fuel_scaled_amt = predict_scaled_qty(g_walk3d_fuel_raw_amt, g_cfg.resource_drop);
    *fuel_amt = g_walk3d_fuel_scaled_amt;
    g_walk3d_last_fuel_amt = g_walk3d_fuel_scaled_amt;
}

void difficulty_walk3d_on_level_init(void)
{
    install_pirate_arrival_hooks();

    if (g_walk3d_drop_base == 0)
        install_walk3d_drop_hooks();
    if (g_walk3d_drop_base == 0)
        return;

    g_walk3d_fuel_raw_amt = *(const volatile int *)(g_walk3d_drop_base + WALK3D_RVA_FUEL_UNIT);
    g_walk3d_fuel_amount_valid = TRUE;
    walk3d_update_fuel_display_amount_c();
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

static int __cdecl hook_space_entity_damage_fe(int target_idx, BYTE *target_p18, int shooter, int raw_dmg)
{
    int dmg = raw_dmg;
    if (shooter == -1 && dmg > 0)
        dmg = scale_damage_accum(&g_accum_space_out, dmg, g_cfg.space_outgoing);
    if (dmg <= 0)
        return 0;

    volatile int *hp = (volatile int *)(target_p18 + 0x10u);
    *hp -= dmg;
    return ((FnSpaceEntityDamage)PARKAN_ADDR_ENT_STEP)(target_idx, dmg);
}

static __declspec(naked) void parkan_space_out_fe_thunk(void)
{
    __asm {
        push eax
        push dword ptr [ebx + 24h]
        push esi
        push edi
        call hook_space_entity_damage_fe
        add  esp, 10h
        ret
    }
}

static void install_parkan_hooks(void)
{
    if (g_parkan_hooked)
        return;

    BYTE *p_in  = (BYTE *)PARKAN_ADDR_SPACE_IN;
    BYTE *p_out = (BYTE *)PARKAN_ADDR_SPACE_OUT;

    if (game_is_first_edition()) {
        static const BYTE exp_in_fe[8] = {
            0x8B, 0x44, 0x24, 0x04, 0x56, 0x57, 0x29, 0x05
        };
        static const BYTE exp_out_fe[5] = {
            0x50, 0x29, 0x46, 0x10, 0x57
        };
        if (!verify_code_bytes(p_in, exp_in_fe, sizeof(exp_in_fe)) ||
            *(const DWORD *)(p_in + 8) != (DWORD)(PV(0x00498180u) + 8u))
            return;
        if (!verify_code_bytes(p_out, exp_out_fe, sizeof(exp_out_fe)) ||
            !game_verify_e8_call(p_out + 5, PARKAN_ADDR_ENT_STEP) ||
            p_out[10] != 0x83u || p_out[11] != 0xC4u || p_out[12] != 0x08u)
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

        BYTE patch_out[13];
        memset(patch_out, 0x90, sizeof(patch_out));
        patch_out[0] = 0xE8;
        int32_t rel_out = (int32_t)((uintptr_t)parkan_space_out_fe_thunk - (uintptr_t)(p_out + 5));
        memcpy(patch_out + 1, &rel_out, sizeof(rel_out));

        if (write_code_bytes(p_in, patch_in, sizeof(patch_in)) &&
            write_code_bytes(p_out, patch_out, sizeof(patch_out))) {
            g_parkan_hooked = TRUE;
        } else {
            VirtualFree(tramp, 0, MEM_RELEASE);
            g_space_in_tramp = NULL;
            g_space_in_orig  = NULL;
        }
        return;
    }

    static const BYTE exp_in_hdr[7] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0xA1 };
    static const BYTE exp_out_hdr[11] = {
        0x8B, 0x4D, 0xAC, 0x69, 0xC9, 0x0C, 0x01, 0x00, 0x00, 0x8B, 0x91
    };

    if (!verify_code_bytes(p_in, exp_in_hdr, sizeof(exp_in_hdr)) ||
        *(const DWORD *)(p_in + 7) != (DWORD)(PV(0x00498180u) + 8u))
        return;
    if (!verify_code_bytes(p_out, exp_out_hdr, sizeof(exp_out_hdr)) ||
        *(const DWORD *)(p_out + 11) != (DWORD)PARKAN_ENT_HP_BASE ||
        p_out[15] != 0x2Bu)
        return;
    if (!game_verify_e8_call(p_out + 0x29, PARKAN_ADDR_ENT_STEP) ||
        p_out[0x29 + 5] != 0x83u || p_out[0x29 + 6] != 0xC4u || p_out[0x29 + 7] != 0x08u)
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

static __declspec(naked) void walk3d_outgoing_ftol_hook_jul97(void)
{
    __asm {
        call dword ptr [g_walk3d_ftol]
        push ecx
        push edx
        push eax
        push dword ptr [edi + 58h]
        call walk3d_scale_outgoing_c
        add  esp, 8
        pop  edx
        pop  ecx
        ret
    }
}

static __declspec(naked) void walk3d_hazard_next_ecx_hook(void)
{
    __asm {
        push eax
        push edx
        call walk3d_hazard_next_eax_c
        mov  ecx, eax
        pop  edx
        pop  eax
        ret
    }
}

static BOOL verify_walk3d_visor_site(const BYTE *p, uintptr_t base, BOOL is_jul97)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;
    if (is_jul97) {
        return p[0] == 0x8Bu && p[1] == 0x0Du &&
               *(const uintptr_t *)(p + 2) == base + WALK3D_RVA_PLAYER_DMG &&
               p[6] == 0xA1u &&
               *(const uintptr_t *)(p + 7) == base + WALK3D_RVA_HUD_MODE &&
               p[11] == 0x41u && p[12] == 0x3Bu && p[13] == 0xC3u;
    }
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
    BOOL is_jul97 = game_is_walk3d_jul97();

    static const BYTE exp_ftol[6] = { 0x55, 0x8B, 0xEC, 0x83, 0xC4, 0xF4 };

    BYTE *p_ftol     = (BYTE *)(base + WALK3D_RVA_FTOL);
    BYTE *p_proj_in  = (BYTE *)(base + WALK3D_RVA_PROJ_IN);
    BYTE *p_proj_out = (BYTE *)(base + WALK3D_RVA_PROJ_OUT);
    BYTE *p_haz_fs   = (BYTE *)(base + WALK3D_RVA_HAZ_FS);

    const DWORD visor_rvas[4] = {
        WALK3D_RVA_HAZ_V1, WALK3D_RVA_HAZ_V2, WALK3D_RVA_HAZ_V3, WALK3D_RVA_HAZ_V4
    };

    if (!verify_code_bytes(p_ftol, exp_ftol, sizeof(exp_ftol)))
        return;
    if (!game_verify_e8_call(p_proj_in, (uintptr_t)p_ftol) ||
        p_proj_in[5] != 0x8Bu || p_proj_in[6] != (is_jul97 ? 0xF0u : 0xF8u))
        return;
    if (!game_verify_e8_call(p_proj_out, (uintptr_t)p_ftol))
        return;
    if (is_jul97) {
        if (p_proj_out[5] != 0x8Bu || p_proj_out[6] != 0xD8u ||
            p_proj_out[7] != 0x89u || p_proj_out[8] != 0x5Cu ||
            p_proj_out[9] != 0x24u || p_proj_out[10] != 0x28u)
            return;
    } else {
        if (p_proj_out[5] != 0x89u || p_proj_out[6] != 0x44u ||
            p_proj_out[7] != 0x24u || p_proj_out[8] != 0x20u)
            return;
    }

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p_haz_fs, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (p_haz_fs[0] != 0xFF || p_haz_fs[1] != 0x05 ||
        *(const uintptr_t *)(p_haz_fs + 2) != base + WALK3D_RVA_PLAYER_DMG)
        return;

    for (int i = 0; i < 4; ++i) {
        if (!verify_walk3d_visor_site((const BYTE *)(base + visor_rvas[i]), base, is_jul97))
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

    uintptr_t out_hook = is_jul97 ? (uintptr_t)walk3d_outgoing_ftol_hook_jul97
                                  : (uintptr_t)walk3d_outgoing_ftol_hook;
    rel = (int32_t)(out_hook - (uintptr_t)(p_proj_out + 5));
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
        if (is_jul97) {
            visor_patch[0] = 0xA1; /* mov eax, [HUD_MODE] */
            memcpy(visor_patch + 1, &hud_addr, sizeof(hud_addr));
            visor_patch[5] = 0xE8;
            rel = (int32_t)((uintptr_t)walk3d_hazard_next_ecx_hook - (uintptr_t)(pv + 10));
            memcpy(visor_patch + 6, &rel, sizeof(rel));
            visor_patch[10] = 0x90;
            visor_patch[11] = 0x90;
        } else {
            visor_patch[0] = 0x8B;
            visor_patch[1] = 0x0D;
            memcpy(visor_patch + 2, &hud_addr, sizeof(hud_addr));
            visor_patch[6] = 0xE8;
            rel = (int32_t)((uintptr_t)walk3d_hazard_next_eax_hook - (uintptr_t)(pv + 11));
            memcpy(visor_patch + 7, &rel, sizeof(rel));
            visor_patch[11] = 0x90;
        }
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

static void __cdecl parkan_planet_loot_ptr_c(float *cargo)
{
    if (!cargo)
        return;

    FnCRand fn_rand = (FnCRand)(uintptr_t)PARKAN_ADDR_RAND;
    const int *divs = (const int *)(uintptr_t)PARKAN_ADDR_LOOT_DIVS;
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

static int __cdecl parkan_ship_drop_fe_c(float *slot, int item_id, int *out_drop_type)
{
    *out_drop_type = (item_id == 6) ? 7 : item_id;
    if (!slot || item_id < 0 || item_id >= 13)
        return 1;

    int pct = g_cfg.resource_drop;
    if (pct == DIFFICULTY_DROP_DEFAULT_PCT)
        return 1;

    int raw_qty = (int)(*slot);
    int scaled = scale_qty_stochastic(raw_qty, pct, (FnCRand)(uintptr_t)PARKAN_ADDR_RAND);
    if (scaled <= 0)
        return 0;

    *slot = (float)scaled;
    return 1;
}

static __declspec(naked) void parkan_ship_drop_fe_thunk(void)
{
    __asm {
        sub  esp, 4
        mov  eax, esp
        push eax
        push dword ptr [esp + 20h] /* item_id ([esp+14h] caller + ret(4) + local(4) + push(4) = +20h) */
        push edi
        call parkan_ship_drop_fe_c
        add  esp, 0Ch
        pop  esi
        ret
    }
}

static void install_parkan_drop_hooks(void)
{
    if (g_parkan_drop_hooked)
        return;

    BYTE *p_planet_loot = (BYTE *)(uintptr_t)PARKAN_ADDR_PLANET_LOOT;
    BYTE *p_ship_cmp    = (BYTE *)(uintptr_t)PV(0x0042FB2Du);
    BYTE *p_ship_drop   = (BYTE *)(uintptr_t)PARKAN_ADDR_SHIP_DROP;
    BYTE *p_ship_cont   = (BYTE *)(uintptr_t)PARKAN_ADDR_SHIP_DROP_CONT;
    BYTE *p_rand        = (BYTE *)(uintptr_t)PARKAN_ADDR_RAND;

    if (game_is_first_edition()) {
        DWORD divs_va = (DWORD)PARKAN_ADDR_LOOT_DIVS;
        DWORD divs_end = divs_va + 26u * 4u;
        static const BYTE exp_ship_fe[27] = {
            0x83, 0x7C, 0x24, 0x14, 0x08, 0x0F, 0x84, 0x46, 0x01, 0x00, 0x00,
            0x83, 0x7C, 0x24, 0x14, 0x06, 0xBE, 0x07, 0x00, 0x00, 0x00, 0x74, 0x04,
            0x8B, 0x74, 0x24, 0x14
        };
        static const BYTE exp_cont_fe[4] = { 0xFF, 0x4C, 0x24, 0x14 };
        if (!verify_code_bytes(p_planet_loot, (const BYTE *)"\xBF", 1) ||
            *(const DWORD *)(p_planet_loot + 1) != divs_va ||
            p_planet_loot[40] != 0x81u || p_planet_loot[41] != 0xFFu ||
            *(const DWORD *)(p_planet_loot + 42) != divs_end ||
            p_planet_loot[46] != 0x72u || p_planet_loot[47] != 0xD5u ||
            !verify_code_bytes(p_ship_cmp, exp_ship_fe, sizeof(exp_ship_fe)) ||
            !verify_code_bytes(p_ship_cont, exp_cont_fe, sizeof(exp_cont_fe)) ||
            p_rand[0] != 0xA1u)
            return;

        BYTE patch_planet[48];
        memset(patch_planet, 0x90, sizeof(patch_planet));
        patch_planet[0] = 0x55; /* push ebp (float *cargo) */
        patch_planet[1] = 0xE8;
        int32_t rel_pl = (int32_t)((uintptr_t)parkan_planet_loot_ptr_c - (uintptr_t)(p_planet_loot + 6));
        memcpy(patch_planet + 2, &rel_pl, sizeof(rel_pl));
        patch_planet[6] = 0x83; patch_planet[7] = 0xC4; patch_planet[8] = 0x04; /* add esp, 4 */
        patch_planet[9] = 0x83; patch_planet[10] = 0xC5; patch_planet[11] = 0x68; /* add ebp, 68h */
        patch_planet[12] = 0xBF; /* mov edi, divs_end */
        memcpy(patch_planet + 13, &divs_end, sizeof(divs_end));

        BYTE patch_ship[16];
        memset(patch_ship, 0x90, sizeof(patch_ship));
        patch_ship[0] = 0xE8;
        int32_t rel_sh = (int32_t)((uintptr_t)parkan_ship_drop_fe_thunk - (uintptr_t)(p_ship_drop + 5));
        memcpy(patch_ship + 1, &rel_sh, sizeof(rel_sh));
        patch_ship[5] = 0x85; patch_ship[6] = 0xC0; /* test eax, eax */
        patch_ship[7] = 0x0F; patch_ship[8] = 0x84; /* jz 0x0040B67D */
        int32_t rel_cont = (int32_t)((uintptr_t)p_ship_cont - (uintptr_t)(p_ship_drop + 13));
        memcpy(patch_ship + 9, &rel_cont, sizeof(rel_cont));

        if (write_code_bytes(p_planet_loot, patch_planet, sizeof(patch_planet)) &&
            write_code_bytes(p_ship_drop, patch_ship, sizeof(patch_ship))) {
            g_parkan_drop_hooked = TRUE;
        }
        return;
    }

    BYTE *p_planet_tail = (BYTE *)(uintptr_t)(PARKAN_ADDR_PLANET_LOOT + 0x5Bu);

    static const BYTE exp_planet_head[16] = {
        0xC7, 0x45, 0xE8, 0x00, 0x00, 0x00, 0x00, 0xEB,
        0x09, 0x8B, 0x55, 0xE8, 0x83, 0xC2, 0x01, 0x89
    };
    static const BYTE exp_planet_tail_hdr[6] = {
        0x8B, 0x55, 0xE8, 0xD9, 0x9C, 0x91
    };
    static const BYTE exp_ship_drop[31] = {
        0x83, 0x7D, 0xE0, 0x08, 0x0F, 0x84, 0x50, 0x01, 0x00, 0x00,
        0x83, 0x7D, 0xE0, 0x06, 0x75, 0x09, 0xC7, 0x45, 0xE4, 0x07,
        0x00, 0x00, 0x00, 0xEB, 0x06, 0x8B, 0x45, 0xE0, 0x89, 0x45, 0xE4
    };
    static const BYTE exp_ship_cont[5] = { 0xE9, 0x6A, 0xFE, 0xFF, 0xFF };

    if (!verify_code_bytes(p_planet_loot, exp_planet_head, sizeof(exp_planet_head)) ||
        !verify_code_bytes(p_planet_tail, exp_planet_tail_hdr, sizeof(exp_planet_tail_hdr)) ||
        *(const DWORD *)(p_planet_tail + 6) != (DWORD)PARKAN_ENT_CARGO_BASE ||
        p_planet_tail[10] != 0xEBu || p_planet_tail[11] != 0xA2u ||
        !verify_code_bytes(p_ship_cmp, exp_ship_drop, sizeof(exp_ship_drop)) ||
        !verify_code_bytes(p_ship_cont, exp_ship_cont, sizeof(exp_ship_cont)) ||
        !verify_code_bytes(p_rand + 5, (const BYTE *)"\x8B\x48\x14", 3) ||
        p_rand[0] != 0xE8u)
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

static __declspec(naked) void walk3d_record_spawn_slot_jul97_thunk(void)
{
    __asm {
        push ecx
        push edx
        push ecx
        call walk3d_record_spawn_slot_c
        add  esp, 4
        pop  edx
        pop  ecx
        mov  eax, dword ptr [esp + 2Ch]
        lea  ebp, [ecx + ecx * 2]
        mov  ecx, 1Bh
        ret
    }
}

static __declspec(naked) void walk3d_hud_fuel_thunk(void)
{
    __asm {
        pushfd
        push eax
        push edx
        call walk3d_update_fuel_display_amount_c
        pop  edx
        pop  eax
        popfd
        mov  ecx, dword ptr [g_walk3d_last_fuel_amt]
        ret
    }
}

static void __cdecl walk3d_pickup_transfer_c(int item_id, uintptr_t edi_obj_plus_8c)
{
    if (g_walk3d_drop_base == 0)
        return;

    FnWalkInvOp sub_lvl = (FnWalkInvOp)(g_walk3d_drop_base + WALK3D_RVA_SUB_LVL_INV);
    FnWalkInvOp add_plr = (FnWalkInvOp)(g_walk3d_drop_base + WALK3D_RVA_ADD_PLR_INV);

    if (item_id == 8) {
        walk3d_update_fuel_display_amount_c();
        int vanilla_amt = g_walk3d_fuel_raw_amt;
        int add_amt = predict_scaled_qty(vanilla_amt, g_cfg.resource_drop);
        g_walk3d_last_fuel_amt = add_amt;

        for (int i = 0; i < vanilla_amt; ++i)
            sub_lvl(8, 0);
        for (int i = 0; i < add_amt; ++i)
            add_plr(8, 0);
        return;
    }

    BOOL is_jul97 = game_is_walk3d_jul97();
    uintptr_t obj_ptr = is_jul97 ? edi_obj_plus_8c : (edi_obj_plus_8c - 0x8Cu);
    uintptr_t stride  = is_jul97 ? 0x6Cu : WALK3D_OBJ_STRIDE;
    uintptr_t arr_base = g_walk3d_drop_base + WALK3D_RVA_OBJ_ARRAY;
    int qty = 1;
    if (obj_ptr >= arr_base) {
        uintptr_t diff = obj_ptr - arr_base;
        if ((diff % stride) == 0) {
            uintptr_t slot = diff / stride;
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
    return memcmp(p, exp_head, sizeof(exp_head)) == 0 &&
           *(const uintptr_t *)(p + 6) == base + WALK3D_RVA_FUEL_UNIT &&
           p[37] == 0xA1 &&
           *(const uintptr_t *)(p + 38) == base + WALK3D_RVA_FUEL_UNIT &&
           p[52] == 0x6Au && p[53] == 0x00u && p[54] == 0x55u &&
           game_verify_e8_call(p + 55, base + WALK3D_RVA_SUB_LVL_INV) &&
           p[60] == 0x83u && p[61] == 0xC4u && p[62] == 0x08u &&
           p[63] == 0x6Au && p[64] == 0x00u && p[65] == 0x55u &&
           game_verify_e8_call(p + 66, base + WALK3D_RVA_ADD_PLR_INV) &&
           p[71] == 0x83u && p[72] == 0xC4u && p[73] == 0x08u;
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
    BYTE *p_rob_sp    = (BYTE *)(base + WALK3D_RVA_ROBOT_SPAWN_7);
    BYTE *p_rob_sp_b  = p_rob_sp - 2;
    BYTE *p_rob_sp_id = p_rob_sp - 16;
    BYTE *p_slot      = (BYTE *)(base + WALK3D_RVA_SPAWN_SLOT);
    BYTE *p_pickup    = (BYTE *)(base + WALK3D_RVA_PICKUP_XFER);
    BYTE *p_hud_fuel  = (BYTE *)(base + WALK3D_RVA_HUD_FUEL_NUM);

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p_rand, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (p_rand[0] != 0xA1 || *(const uintptr_t *)(p_rand + 1) != base + WALK3D_RVA_RAND_STATE ||
        p_rand[5] != 0x8D || p_rand[6] != 0x0C || p_rand[7] != 0x40)
        return;

    static const BYTE exp_ammo_tail[15] = {
        0x99, 0xF7, 0x7C, 0x24, 0x10,
        0x33, 0xC0, 0x83, 0xFA, 0x0A, 0x0F, 0x9F, 0xC0, 0x8B, 0xE8
    };
    static const BYTE exp_rob_id[2] = { 0x6A, 0x07 };
    static const BYTE exp_slot_std[11] = {
        0x8B, 0x44, 0x24, 0x28, 0x8D, 0x6C, 0xED, 0x00, 0xC1, 0xE5, 0x04
    };
    static const BYTE exp_slot_jul97[12] = {
        0x8B, 0x44, 0x24, 0x28, 0x8D, 0x2C, 0x49, 0xB9, 0x1B, 0x00, 0x00, 0x00
    };
    BOOL is_jul97 = game_is_walk3d_jul97();
    size_t slot_len = is_jul97 ? sizeof(exp_slot_jul97) : sizeof(exp_slot_std);

    if (!game_verify_e8_call(p_ammo, (uintptr_t)p_rand) ||
        !verify_code_bytes(p_ammo + 5, exp_ammo_tail, sizeof(exp_ammo_tail)) ||
        !verify_code_bytes(p_rob_inv, (const BYTE *)"\x6A\x00\x6A\x07", 4) ||
        !game_verify_e8_call(p_rob_inv + 4, base + WALK3D_RVA_ADD_LVL_INV) ||
        !verify_code_bytes(p_rob_inv + 9, (const BYTE *)"\x83\xC4\x08", 3) ||
        !verify_code_bytes(p_rob_sp_b, (const BYTE *)"\x51\x52", 2) ||
        !game_verify_e8_call(p_rob_sp_b + 2, base + WALK3D_RVA_SPAWN_ITEM) ||
        !verify_code_bytes(p_rob_sp_b + 7, (const BYTE *)"\x83\xC4\x14", 3) ||
        !verify_code_bytes(p_rob_sp_id, exp_rob_id, sizeof(exp_rob_id)) ||
        !verify_code_bytes(p_slot, is_jul97 ? exp_slot_jul97 : exp_slot_std, slot_len) ||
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
    g_walk3d_last_fuel_amt    = 0;
    g_walk3d_fuel_raw_amt     = 0;
    g_walk3d_fuel_scaled_amt  = 0;
    g_walk3d_fuel_amount_valid = FALSE;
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

    BYTE patch_slot[12];
    memset(patch_slot, 0x90, sizeof(patch_slot));
    patch_slot[0] = 0xE8;
    uintptr_t slot_thunk = is_jul97 ? (uintptr_t)walk3d_record_spawn_slot_jul97_thunk
                                    : (uintptr_t)walk3d_record_spawn_slot_thunk;
    rel = (int32_t)(slot_thunk - (uintptr_t)(p_slot + 5));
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
    patch_hud_fuel[0] = 0xE8;
    rel = (int32_t)((uintptr_t)walk3d_hud_fuel_thunk - (uintptr_t)(p_hud_fuel + 5));
    memcpy(patch_hud_fuel + 1, &rel, sizeof(rel));
    patch_hud_fuel[5] = 0x90;

    if (write_code_bytes(p_ammo, patch_ammo, sizeof(patch_ammo)) &&
        write_code_bytes(p_rob_inv, patch_rob_inv, sizeof(patch_rob_inv)) &&
        write_code_bytes(p_rob_sp, patch_rob_sp, sizeof(patch_rob_sp)) &&
        write_code_bytes(p_slot, patch_slot, slot_len) &&
        write_code_bytes(p_pickup, patch_pickup, sizeof(patch_pickup)) &&
        write_code_bytes(p_hud_fuel, patch_hud_fuel, sizeof(patch_hud_fuel))) {
        g_walk3d_drop_hooked = TRUE;
    }
}

/* ==================== Награды за планетарные миссии (PARKAN.EXE) ==================== */

static int format_mission_text(char *dst, size_t cap, const char *fmt,
                               int reward, BOOL has_planet, int planet_num)
{
    if (!dst || cap == 0 || !fmt)
        return 0;
    if (has_planet)
        return _snprintf_s(dst, cap, _TRUNCATE, fmt, reward, planet_num);
    return _snprintf_s(dst, cap, _TRUNCATE, fmt, reward);
}

static int parkan_mission_fmt_common(char *dst, const char *fmt, int raw_reward,
                                     BOOL has_planet, int planet_num)
{
    int scaled = scale_mission_reward(raw_reward, g_cfg.mission_reward);
    *(volatile int *)(uintptr_t)PARKAN_ADDR_MISSION_REWARD = scaled;

    int written = format_mission_text(dst, PARKAN_MISSION_TEXT_CAP, fmt, scaled, has_planet, planet_num);

    g_mission_base_reward = raw_reward;
    g_mission_last_scaled = scaled;
    g_mission_fmt         = fmt;
    g_mission_has_planet  = has_planet;
    g_mission_planet_num  = planet_num;
    _snprintf_s(g_mission_last_text, sizeof(g_mission_last_text), _TRUNCATE, "%s", dst ? dst : "");
    g_mission_valid       = TRUE;
    return written;
}

static int __cdecl parkan_mission_fmt1_c(char *dst, const char *fmt, int raw_reward)
{
    return parkan_mission_fmt_common(dst, fmt, raw_reward, FALSE, 0);
}

static int __cdecl parkan_mission_fmt2_c(char *dst, const char *fmt, int raw_reward, int planet_num)
{
    return parkan_mission_fmt_common(dst, fmt, raw_reward, TRUE, planet_num);
}

static void refresh_active_mission_reward(void)
{
    if (!g_parkan_mission_hooked || !g_mission_valid || !g_mission_fmt)
        return;

    volatile int *p_reward = (volatile int *)(uintptr_t)PARKAN_ADDR_MISSION_REWARD;
    char *p_text           = (char *)(uintptr_t)PARKAN_ADDR_MISSION_TEXT;
    char *p_shared         = (char *)(uintptr_t)PARKAN_ADDR_SHARED_MTEXT;

    if (*p_reward != g_mission_last_scaled)
        return;
    if (strncmp(p_text, g_mission_last_text, sizeof(g_mission_last_text)) != 0)
        return;

    BOOL shared_matches = (strncmp(p_shared, g_mission_last_text, sizeof(g_mission_last_text)) == 0);
    int scaled = scale_mission_reward(g_mission_base_reward, g_cfg.mission_reward);
    *p_reward = scaled;
    format_mission_text(p_text, PARKAN_MISSION_TEXT_CAP, g_mission_fmt,
                        scaled, g_mission_has_planet, g_mission_planet_num);
    if (shared_matches)
        _snprintf_s(p_shared, PARKAN_MISSION_TEXT_CAP, _TRUNCATE, "%s", p_text);

    g_mission_last_scaled = scaled;
    _snprintf_s(g_mission_last_text, sizeof(g_mission_last_text), _TRUNCATE, "%s", p_text);
}

static void install_parkan_mission_hooks(void)
{
    if (g_parkan_mission_hooked)
        return;

    typedef struct {
        uintptr_t addr;
        BOOL      has_planet;
    } MissionFmtSite;

    const MissionFmtSite sites_std[7] = {
        { PARKAN_ADDR_M_FMT_C0, TRUE  },
        { PARKAN_ADDR_M_FMT_C1, FALSE },
        { PARKAN_ADDR_M_FMT_C2, FALSE },
        { PARKAN_ADDR_M_FMT_C3, TRUE  },
        { PARKAN_ADDR_M_FMT_C4, TRUE  },
        { PARKAN_ADDR_M_FMT_C5, TRUE  },
        { PARKAN_ADDR_M_FMT_C6, TRUE  }
    };
    const MissionFmtSite sites_fe[3] = {
        { PARKAN_ADDR_M_FMT_C1, FALSE },
        { PARKAN_ADDR_M_FMT_C2, FALSE },
        { PARKAN_ADDR_M_FMT_C6, TRUE  }
    };
    BOOL is_fe = game_is_first_edition();
    const MissionFmtSite *sites = is_fe ? sites_fe : sites_std;
    int num_sites = is_fe ? 3 : 7;

    uintptr_t wsprintf_iat = PV(0x0044527Cu);
    for (int i = 0; i < num_sites; ++i) {
        const BYTE *p = (const BYTE *)sites[i].addr;
        BYTE add_imm = sites[i].has_planet ? 0x10u : 0x0Cu;
        if (!game_verify_ff15_call(p, wsprintf_iat) ||
            p[6] != 0x83u || p[7] != 0xC4u || p[8] != add_imm)
            return;
    }

    for (int i = 0; i < num_sites; ++i) {
        BYTE *p = (BYTE *)sites[i].addr;
        uintptr_t target = sites[i].has_planet
                           ? (uintptr_t)parkan_mission_fmt2_c
                           : (uintptr_t)parkan_mission_fmt1_c;
        BYTE patch[6];
        patch[0] = 0xE8;
        int32_t rel = (int32_t)(target - (uintptr_t)(p + 5));
        memcpy(patch + 1, &rel, sizeof(rel));
        patch[5] = 0x90;
        if (!write_code_bytes(p, patch, sizeof(patch)))
            return;
    }

    g_parkan_mission_hooked = TRUE;
}

/* ==================== Количество пиратов в системах (PARKAN.EXE) ==================== */

static int count_free_parkan_entities(void)
{
    int free_cnt = 0;
    for (int i = 0; i < PARKAN_ENT_MAX; ++i) {
        uint8_t active = *(const volatile uint8_t *)(uintptr_t)(
            PARKAN_ENT_ACTIVE_BASE + (uintptr_t)i * PARKAN_ENT_STRIDE);
        if (active == 0)
            ++free_cnt;
    }
    return free_cnt;
}

static int scale_pirate_count(int raw_count, int pct)
{
    if (raw_count <= 0 || pct == DIFFICULTY_PIRATE_DEFAULT_PCT)
        return raw_count;

    int scaled = (raw_count * pct + 50) / 100;
    if (scaled < 1)
        scaled = 1;

    int free_slots = count_free_parkan_entities();
    int max_spawn = free_slots - PARKAN_ENT_RESERVE_SLOTS;
    if (max_spawn < 0)
        max_spawn = 0;
    if (scaled > max_spawn)
        scaled = max_spawn;
    return scaled;
}

static int __cdecl hook_space_spawn_fleet(int planet_ent, int count, int role)
{
    if (role == 2) {
        if (!g_cfg.pirate_arrival_enabled) {
            int raw_count = count;
            count = 0;
            if (InterlockedIncrement(&g_pirate_spawn_trace_count) <= 16)
                pirate_arrival_trace("suppressed role-2 fleet: planet=%d count=%d",
                                     planet_ent, raw_count);
        } else if (count > 0) {
            count = scale_pirate_count(count, g_cfg.pirate_count);
        }
    }
    return g_spawn_fleet_orig(planet_ent, count, role);
}

static void install_parkan_pirate_hooks(void)
{
    if (g_parkan_pirate_hooked)
        return;

    BYTE *p_fn = (BYTE *)(uintptr_t)PARKAN_ADDR_SPAWN_FLEET;
    BOOL is_fe = game_is_first_edition();
    static const BYTE exp_fn_std[13] = {
        0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x6C,
        0xC7, 0x45, 0xE0, 0x00, 0x00, 0xFA, 0x43
    };
    static const BYTE exp_fn_fe[7] = {
        0x83, 0xEC, 0x2C, 0x53, 0x56, 0x57, 0x55
    };
    size_t steal = is_fe ? 7u : 6u;
    if (is_fe) {
        if (!verify_code_bytes(p_fn, exp_fn_fe, sizeof(exp_fn_fe))) {
            pirate_arrival_trace("fleet hook signature mismatch at %p (first edition)",
                                 (void *)p_fn);
            return;
        }
    } else {
        if (!verify_code_bytes(p_fn, exp_fn_std, sizeof(exp_fn_std))) {
            pirate_arrival_trace("fleet hook signature mismatch at %p", (void *)p_fn);
            return;
        }
    }

    BYTE *tramp = (BYTE *)VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) {
        pirate_arrival_trace("fleet hook trampoline allocation failed");
        return;
    }

    memcpy(tramp, p_fn, steal);
    tramp[steal] = 0xE9;
    int32_t rel_back = (int32_t)((uintptr_t)(p_fn + steal) - (uintptr_t)(tramp + steal + 5u));
    memcpy(tramp + steal + 1u, &rel_back, sizeof(rel_back));
    FlushInstructionCache(GetCurrentProcess(), tramp, 16);

    g_spawn_fleet_tramp = tramp;
    g_spawn_fleet_orig  = (FnSpaceSpawnFleet)tramp;

    BYTE patch[7];
    memset(patch, 0x90, sizeof(patch));
    patch[0] = 0xE9;
    int32_t rel_fn = (int32_t)((uintptr_t)hook_space_spawn_fleet - (uintptr_t)(p_fn + 5));
    memcpy(patch + 1, &rel_fn, sizeof(rel_fn));

    if (write_code_bytes(p_fn, patch, steal)) {
        g_parkan_pirate_hooked = TRUE;
        pirate_arrival_trace("fleet hook installed at %p", (void *)p_fn);
    } else {
        pirate_arrival_trace("fleet hook patch failed at %p", (void *)p_fn);
        VirtualFree(tramp, 0, MEM_RELEASE);
        g_spawn_fleet_tramp = NULL;
        g_spawn_fleet_orig  = NULL;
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
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->pirate_count);
    WritePrivateProfileStringA("Difficulty", "PirateCount", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->pirate_arrival_enabled ? 1 : 0);
    WritePrivateProfileStringA("Difficulty", "PirateArrivalAttacks", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->resource_drop);
    WritePrivateProfileStringA("Difficulty", "ResourceDrop", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->mission_reward);
    WritePrivateProfileStringA("Difficulty", "MissionReward", buf, g_ini_path);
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
        g_cfg.pirate_count   = clamp_pirate_pct((int)GetPrivateProfileIntA("Difficulty", "PirateCount", DIFFICULTY_PIRATE_DEFAULT_PCT, g_ini_path));
        g_cfg.pirate_arrival_enabled = GetPrivateProfileIntA(
            "Difficulty", "PirateArrivalAttacks", DIFFICULTY_PIRATE_ARRIVAL_DEFAULT, g_ini_path) != 0;
        pirate_arrival_trace("config PirateArrivalAttacks=%d",
                             g_cfg.pirate_arrival_enabled ? 1 : 0);
        g_cfg.resource_drop  = clamp_drop_pct((int)GetPrivateProfileIntA("Difficulty", "ResourceDrop", DIFFICULTY_DROP_DEFAULT_PCT, g_ini_path));
        g_cfg.mission_reward = clamp_mission_pct((int)GetPrivateProfileIntA("Difficulty", "MissionReward", DIFFICULTY_MISSION_DEFAULT_PCT, g_ini_path));
    }

    install_parkan_hooks();
    install_walk3d_hooks();
    install_parkan_drop_hooks();
    install_walk3d_drop_hooks();
    install_parkan_mission_hooks();
    install_parkan_pirate_hooks();
    install_pirate_arrival_hooks();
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
    next.pirate_count   = clamp_pirate_pct(cfg->pirate_count);
    next.pirate_arrival_enabled = cfg->pirate_arrival_enabled ? 1 : 0;
    next.resource_drop  = clamp_drop_pct(cfg->resource_drop);
    next.mission_reward = clamp_mission_pct(cfg->mission_reward);

    if (next.space_incoming != g_cfg.space_incoming)
        g_accum_space_in = 50;
    if (next.space_outgoing != g_cfg.space_outgoing)
        g_accum_space_out = 50;
    if (next.walk_incoming != g_cfg.walk_incoming)
        g_accum_walk_in = 50;
    if (next.walk_outgoing != g_cfg.walk_outgoing)
        g_accum_walk_out = 50;

    BOOL mission_changed = (next.mission_reward != g_cfg.mission_reward);

    g_cfg = next;
    save_config_to_ini(&g_cfg);

    if (g_walk3d_fuel_amount_valid)
        walk3d_update_fuel_display_amount_c();

    if (mission_changed)
        refresh_active_mission_reward();

    if (!g_walk3d_hooked)
        install_walk3d_hooks();
    if (!g_walk3d_drop_hooked)
        install_walk3d_drop_hooks();
    if (!g_parkan_mission_hooked)
        install_parkan_mission_hooks();
    if (!g_parkan_pirate_hooked)
        install_parkan_pirate_hooks();
}

void difficulty_shutdown(void)
{
    if (g_space_in_tramp && !g_parkan_hooked) {
        VirtualFree(g_space_in_tramp, 0, MEM_RELEASE);
        g_space_in_tramp = NULL;
        g_space_in_orig  = NULL;
    }
    if (g_spawn_fleet_tramp && !g_parkan_pirate_hooked) {
        VirtualFree(g_spawn_fleet_tramp, 0, MEM_RELEASE);
        g_spawn_fleet_tramp = NULL;
        g_spawn_fleet_orig  = NULL;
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

int WINAPI ParkanDifficultyGetPirateCount(void)
{
    DifficultyConfig cur;
    difficulty_get(&cur);
    return cur.pirate_count;
}

void WINAPI ParkanDifficultySetPirateCount(int pct)
{
    DifficultyConfig next;
    difficulty_get(&next);
    next.pirate_count = pct;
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

int WINAPI ParkanDifficultyGetMissionReward(void)
{
    DifficultyConfig cur;
    difficulty_get(&cur);
    return cur.mission_reward;
}

void WINAPI ParkanDifficultySetMissionReward(int pct)
{
    DifficultyConfig next;
    difficulty_get(&next);
    next.mission_reward = pct;
    difficulty_set(&next);
}
