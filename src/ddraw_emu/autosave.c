/*
 * Автосохранение перед межзвёздным прыжком (джампер / суперджампер)
 * и перед стыковкой с планетами, орбитальными станциями и кораблями.
 *
 * Автосохранение хранится в каталоге AUTO.SAV (слот SAVE_SLOT_AUTO = 9,
 * нижняя 10-я строка подменю «Загрузить Игру»). Ручные сохранения —
 * GAME0.SAV..GAME8.SAV (слоты 0..8, строки 1..9).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "autosave.h"
#include "game_ver.h"

#define SAVE_DBN_ADDR          PV(0x00469C00u)
#define SAVE_DBN_SIZE          0x33FACu

#define ADDR_STAR_NAME_PFX     PV(0x0044F5DCu)
#define ADDR_WORLD_OBJECTS     PV(0x00486E4Cu)
#define ADDR_WORLD_POINTS      PV(0x00490618u)
#define ADDR_FIRST_DYNAMIC_PT  PV(0x0044A81Cu)
#define ADDR_TIME_STR_BUF      PV(0x0049E030u)
#define ADDR_STAR_ARRAY        PV(0x00471D1Cu)
#define ADDR_SYS_CUR           PV(0x0049D998u)
#define ADDR_UNIV_TIME         PV(0x00498164u)
#define ADDR_SAVE_SPEED        PV(0x00498180u)
#define ADDR_LOAD_STEP_8194    PV(0x00498194u)
#define ADDR_DOCK_OBJ          PV(0x00498238u)
#define ADDR_DOCK_STATE_DB90   PV(0x0049DB90u)
#define ADDR_REAR_VIEW         PV(0x0049D9A4u)

#define WORLD_OBJ_COUNT        0x91u
#define WORLD_OBJ_STRIDE       0x10Cu
#define WORLD_PT_COUNT         0x9C4u

#define HOOK_STD_JUMP_ADDR     PV(0x0040A326u)
#define HOOK_SUPER_JUMP_ADDR   PV(0x0040A751u)
#define HOOK_DOCK_PLANET_ADDR  PV(0x0042C7FEu)
#define HOOK_DOCK_SHIP_ADDR    PV(0x00431184u)

#define FN_REAR_VIEW_RESET     PV(0x00434640u)
#define FN_NGI_PUT_NGB         PV(0x00437F86u)
#define FN_PLAY_SOUND          PV(0x00437830u)
#define FN_FORMAT_STAR_NAME    PV(0x004134B0u)
#define FN_FORMAT_DATETIME     PV(0x00413350u)

#define DBN_OFF(abs_va)        ((size_t)((abs_va) - SAVE_DBN_ADDR))

typedef enum {
    AUTOSAVE_JUMP = 0,
    AUTOSAVE_DOCK_PLANET = 1,
    AUTOSAVE_DOCK_SHIP = 2
} AutosaveReason;

static BOOL g_hooks_installed = FALSE;

static BOOL get_slot_dir(int slot, char *out, size_t cap)
{
    if (!out || cap == 0)
        return FALSE;
    if (slot == SAVE_SLOT_AUTO) {
        _snprintf_s(out, cap, _TRUNCATE, "AUTO.SAV");
        return TRUE;
    }
    if (slot >= 0 && slot < SAVE_MANUAL_SLOT_COUNT) {
        _snprintf_s(out, cap, _TRUNCATE, "GAME%d.SAV", slot);
        return TRUE;
    }
    return FALSE;
}

static BOOL get_slot_file(int slot, const char *filename, char *out, size_t cap)
{
    char dir[64];
    if (!get_slot_dir(slot, dir, sizeof(dir)) || !filename || !out || cap == 0)
        return FALSE;
    _snprintf_s(out, cap, _TRUNCATE, "%s\\%s", dir, filename);
    return TRUE;
}

static BOOL write_exact_file(const char *path, const void *data, DWORD size)
{
    HANDLE hf = CreateFileA(path, GENERIC_WRITE, 0, NULL,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE)
        return FALSE;
    DWORD written = 0;
    BOOL ok = WriteFile(hf, data, size, &written, NULL) && (written == size);
    CloseHandle(hf);
    return ok;
}

static BOOL read_exact_file(const char *path, void *data, DWORD size)
{
    HANDLE hf = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE)
        return FALSE;
    DWORD got = 0;
    BOOL ok = ReadFile(hf, data, size, &got, NULL) && (got == size);
    CloseHandle(hf);
    return ok;
}

static void delete_inv_in_dir(const char *dir)
{
    char pattern[MAX_PATH];
    if (dir && dir[0])
        _snprintf_s(pattern, sizeof(pattern), _TRUNCATE, "%s\\*.inv", dir);
    else
        _snprintf_s(pattern, sizeof(pattern), _TRUNCATE, "*.inv");

    WIN32_FIND_DATAA wfd;
    HANDLE hf = FindFirstFileA(pattern, &wfd);
    if (hf == INVALID_HANDLE_VALUE)
        return;
    do {
        if ((wfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            continue;
        char full[MAX_PATH];
        if (dir && dir[0])
            _snprintf_s(full, sizeof(full), _TRUNCATE, "%s\\%s", dir, wfd.cFileName);
        else
            _snprintf_s(full, sizeof(full), _TRUNCATE, "%s", wfd.cFileName);
        DeleteFileA(full);
    } while (FindNextFileA(hf, &wfd));
    FindClose(hf);
}

static void copy_inv_between_dirs(const char *src_dir, const char *dst_dir)
{
    char pattern[MAX_PATH];
    if (src_dir && src_dir[0])
        _snprintf_s(pattern, sizeof(pattern), _TRUNCATE, "%s\\*.inv", src_dir);
    else
        _snprintf_s(pattern, sizeof(pattern), _TRUNCATE, "*.inv");

    WIN32_FIND_DATAA wfd;
    HANDLE hf = FindFirstFileA(pattern, &wfd);
    if (hf == INVALID_HANDLE_VALUE)
        return;
    do {
        if ((wfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            continue;
        char src_path[MAX_PATH];
        char dst_path[MAX_PATH];
        if (src_dir && src_dir[0])
            _snprintf_s(src_path, sizeof(src_path), _TRUNCATE, "%s\\%s", src_dir, wfd.cFileName);
        else
            _snprintf_s(src_path, sizeof(src_path), _TRUNCATE, "%s", wfd.cFileName);

        if (dst_dir && dst_dir[0])
            _snprintf_s(dst_path, sizeof(dst_path), _TRUNCATE, "%s\\%s", dst_dir, wfd.cFileName);
        else
            _snprintf_s(dst_path, sizeof(dst_path), _TRUNCATE, "%s", wfd.cFileName);

        CopyFileA(src_path, dst_path, FALSE);
    } while (FindNextFileA(hf, &wfd));
    FindClose(hf);
}

static void build_save_desc(char *out, size_t cap)
{
    if (!out || cap == 0)
        return;
    out[0] = '\0';

    char pfx_buf[128];
    ZeroMemory(pfx_buf, sizeof(pfx_buf));
    lstrcpynA(pfx_buf, (const char *)ADDR_STAR_NAME_PFX, (int)sizeof(pfx_buf));

    DWORD cur_sys = *(const volatile DWORD *)ADDR_SYS_CUR;
    DWORD sys_type = *(const volatile DWORD *)(ADDR_STAR_ARRAY + cur_sys * 64u + 0x38u);
    if (sys_type == 5u) {
        /* 0x00447544: "Система АРГУС" / ENG: "ARGUS System" */
        lstrcatA(pfx_buf, LSTR("\xD1\xE8\xF1\xF2\xE5\xEC\xE0 \xC0\xD0\xC3\xD3\xD1", "ARGUS System"));
    } else {
        typedef void (__cdecl *FnFormatStar)(DWORD sys_idx, char *dst);
        ((FnFormatStar)FN_FORMAT_STAR_NAME)(cur_sys, pfx_buf);
    }

    char saved_time_buf[64];
    memcpy(saved_time_buf, (const void *)ADDR_TIME_STR_BUF, sizeof(saved_time_buf));

    typedef void (__cdecl *FnFormatDt)(DWORD sec);
    ((FnFormatDt)FN_FORMAT_DATETIME)(*(const volatile DWORD *)ADDR_UNIV_TIME);

    char dt_copy[64];
    lstrcpynA(dt_copy, (const char *)ADDR_TIME_STR_BUF, (int)sizeof(dt_copy));

    memcpy((void *)ADDR_TIME_STR_BUF, saved_time_buf, sizeof(saved_time_buf));

    _snprintf_s(out, cap, _TRUNCATE, "%s - %s", pfx_buf, dt_copy);
}

static BOOL write_save_dir(const char *dir, const BYTE *dbn_buf, const char *desc)
{
    if (!dir || !dbn_buf || !desc)
        return FALSE;

    if (!CreateDirectoryA(dir, NULL)) {
        DWORD err = GetLastError();
        if (err != ERROR_ALREADY_EXISTS)
            return FALSE;
    }

    char tmp_dbn[MAX_PATH];
    char dst_dbn[MAX_PATH];
    char dst_name[MAX_PATH];
    _snprintf_s(tmp_dbn,  sizeof(tmp_dbn),  _TRUNCATE, "%s\\starsec.tmp",  dir);
    _snprintf_s(dst_dbn,  sizeof(dst_dbn),  _TRUNCATE, "%s\\starsec.dbn",  dir);
    _snprintf_s(dst_name, sizeof(dst_name), _TRUNCATE, "%s\\gamename.dbn", dir);

    if (!write_exact_file(tmp_dbn, dbn_buf, SAVE_DBN_SIZE)) {
        DeleteFileA(tmp_dbn);
        return FALSE;
    }
    if (!MoveFileExA(tmp_dbn, dst_dbn, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileA(tmp_dbn);
        return FALSE;
    }

    if (!write_exact_file(dst_name, desc, (DWORD)strlen(desc)))
        return FALSE;

    delete_inv_in_dir(dir);
    copy_inv_between_dirs(NULL, dir);
    return TRUE;
}

static void apply_planet_standoff_to_buf(BYTE *buf, int obj_idx)
{
    if (!buf || obj_idx < 0 || (DWORD)obj_idx >= WORLD_OBJ_COUNT)
        return;

    BYTE *obj = buf + DBN_OFF(ADDR_WORLD_OBJECTS) + (size_t)obj_idx * WORLD_OBJ_STRIDE;
    if (obj[0] == 0u || (obj[1] != 1u && obj[1] != 8u))
        return;

    float radius = *(const float *)(obj + 0x10u);
    if (!(radius > 0.0f))
        return;

    int pt_idx = *(const int *)(obj + 0x18u);
    if (pt_idx < 0 || (DWORD)pt_idx >= WORLD_PT_COUNT)
        return;

    float *pts = (float *)(buf + DBN_OFF(ADDR_WORLD_POINTS));
    float px = pts[pt_idx * 3 + 0];
    float py = pts[pt_idx * 3 + 1];
    float pz = pts[pt_idx * 3 + 2];

    double len_d = sqrt((double)px * (double)px + (double)py * (double)py + (double)pz * (double)pz);
    float cur_dist = (len_d > 1.0) ? (float)len_d : *(const float *)(obj + 0x40u);

    /* Порог посадки в 0x0042C8FC равен radius * 1.6f, предупреждение — 2.0f; отводим на 2.3f */
    float safe_dist = radius * 2.3f;
    float push = safe_dist - cur_dist;
    if (push < radius * 0.8f)
        push = radius * 0.8f;

    float ux = 0.0f, uy = 0.0f, uz = 1.0f;
    if (len_d > 1e-3) {
        ux = (float)((double)px / len_d);
        uy = (float)((double)py / len_d);
        uz = (float)((double)pz / len_d);
    } else if (*(const volatile DWORD *)ADDR_REAR_VIEW != 0u) {
        uz = -1.0f;
    }

    float sx = ux * push;
    float sy = uy * push;
    float sz = uz * push;

    DWORD first_pt = *(const volatile DWORD *)ADDR_FIRST_DYNAMIC_PT;
    if (first_pt >= WORLD_PT_COUNT)
        first_pt = 0u;

    for (DWORD i = first_pt; i < WORLD_PT_COUNT; ++i) {
        pts[i * 3 + 0] += sx;
        pts[i * 3 + 1] += sy;
        pts[i * 3 + 2] += sz;
    }

    DWORD cur_sys = *(const DWORD *)(buf + DBN_OFF(ADDR_SYS_CUR));
    DWORD sun_pt = *(const DWORD *)buf + cur_sys;
    if (sun_pt < first_pt && sun_pt < WORLD_PT_COUNT) {
        pts[sun_pt * 3 + 0] += sx;
        pts[sun_pt * 3 + 1] += sy;
        pts[sun_pt * 3 + 2] += sz;
    }

    for (DWORD oi = 0; oi < WORLD_OBJ_COUNT; ++oi) {
        BYTE *o = buf + DBN_OFF(ADDR_WORLD_OBJECTS) + (size_t)oi * WORLD_OBJ_STRIDE;
        if (o[0] == 0u)
            continue;
        int op = *(const int *)(o + 0x18u);
        if (op >= 0 && (DWORD)op < WORLD_PT_COUNT) {
            float x = pts[op * 3 + 0];
            float y = pts[op * 3 + 1];
            float z = pts[op * 3 + 2];
            *(float *)(o + 0x40u) = (float)sqrt((double)x * (double)x + (double)y * (double)y + (double)z * (double)z);
        }
    }
}

static void perform_autosave(AutosaveReason reason, int obj_idx)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((const void *)SAVE_DBN_ADDR, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;

    BYTE *buf = (BYTE *)HeapAlloc(GetProcessHeap(), 0, SAVE_DBN_SIZE);
    if (!buf)
        return;

    memcpy(buf, (const void *)SAVE_DBN_ADDR, SAVE_DBN_SIZE);

    /* Сбрасываем индекс стыкуемого объекта и состояние перехода в снимке */
    *(DWORD *)(buf + DBN_OFF(ADDR_DOCK_OBJ)) = 0u;
    if (*(DWORD *)(buf + DBN_OFF(ADDR_DOCK_STATE_DB90)) == 0x64u)
        *(DWORD *)(buf + DBN_OFF(ADDR_DOCK_STATE_DB90)) = 5u;

    if (reason == AUTOSAVE_DOCK_PLANET) {
        *(DWORD *)(buf + DBN_OFF(ADDR_SAVE_SPEED)) = 0u;
        apply_planet_standoff_to_buf(buf, obj_idx);
    } else if (reason == AUTOSAVE_DOCK_SHIP) {
        *(DWORD *)(buf + DBN_OFF(ADDR_SAVE_SPEED)) = 0u;
    }

    char desc[160];
    build_save_desc(desc, sizeof(desc));

    write_save_dir("AUTO.SAV", buf, desc);
    HeapFree(GetProcessHeap(), 0, buf);
}

static void __cdecl hook_jump_standard(void)
{
    ((void (__cdecl *)(void))FN_REAR_VIEW_RESET)();
    perform_autosave(AUTOSAVE_JUMP, -1);
}

static void __stdcall hook_jump_super(void *vrt, void *spr)
{
    perform_autosave(AUTOSAVE_JUMP, -1);
    ((void (__stdcall *)(void *, void *))FN_NGI_PUT_NGB)(vrt, spr);
}

static void __cdecl on_planet_dock(int obj_idx)
{
    perform_autosave(AUTOSAVE_DOCK_PLANET, obj_idx);
}

static void __cdecl on_ship_dock(int obj_idx)
{
    perform_autosave(AUTOSAVE_DOCK_SHIP, obj_idx);
}

static uintptr_t g_fn_play_sound_addr = 0;

static __declspec(naked) void hook_dock_planet_bridge(void)
{
    __asm {
        pushad
        pushfd
        mov eax, dword ptr [ebp-0x54]
        push eax
        call on_planet_dock
        add esp, 4
        popfd
        popad
        jmp dword ptr [g_fn_play_sound_addr]
    }
}

static __declspec(naked) void hook_dock_ship_bridge(void)
{
    __asm {
        pushad
        pushfd
        mov eax, dword ptr [ebp-0x74]
        push eax
        call on_ship_dock
        add esp, 4
        popfd
        popad
        jmp dword ptr [g_fn_play_sound_addr]
    }
}

static __declspec(naked) void hook_dock_planet_bridge_fe(void)
{
    __asm {
        pushad
        pushfd
        push edi
        call on_planet_dock
        add esp, 4
        popfd
        popad
        jmp dword ptr [g_fn_play_sound_addr]
    }
}

static __declspec(naked) void hook_dock_ship_bridge_fe(void)
{
    __asm {
        pushad
        pushfd
        push esi
        call on_ship_dock
        add esp, 4
        popfd
        popad
        jmp dword ptr [g_fn_play_sound_addr]
    }
}

static BOOL patch_e8_call(uintptr_t addr, uintptr_t expected_callee, uintptr_t target_fn)
{
    BYTE *p = (BYTE *)addr;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;

    int32_t rel = (int32_t)(target_fn - (addr + 5u));
    if (p[0] == 0xE8 && memcmp(p + 1, &rel, sizeof(rel)) == 0)
        return TRUE;
    if (!game_verify_e8_call(p, expected_callee))
        return FALSE;

    DWORD old_prot = 0;
    if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old_prot))
        return FALSE;
    p[0] = 0xE8;
    memcpy(p + 1, &rel, sizeof(rel));
    VirtualProtect(p, 5, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    return TRUE;
}

void autosave_install_hooks(void)
{
    if (g_hooks_installed)
        return;

    g_fn_play_sound_addr = FN_PLAY_SOUND;

    BOOL is_fe = game_is_first_edition();
    BOOL ok = TRUE;
    ok &= patch_e8_call(HOOK_STD_JUMP_ADDR,    FN_REAR_VIEW_RESET, (uintptr_t)hook_jump_standard);
    ok &= patch_e8_call(HOOK_SUPER_JUMP_ADDR,  FN_NGI_PUT_NGB,     (uintptr_t)hook_jump_super);
    ok &= patch_e8_call(HOOK_DOCK_PLANET_ADDR, FN_PLAY_SOUND,
                        (uintptr_t)(is_fe ? hook_dock_planet_bridge_fe : hook_dock_planet_bridge));
    ok &= patch_e8_call(HOOK_DOCK_SHIP_ADDR,   FN_PLAY_SOUND,
                        (uintptr_t)(is_fe ? hook_dock_ship_bridge_fe : hook_dock_ship_bridge));
    g_hooks_installed = ok;
}

BOOL autosave_slot_exists(int slot)
{
    char dbn_path[MAX_PATH];
    if (!get_slot_file(slot, "starsec.dbn", dbn_path, sizeof(dbn_path)))
        return FALSE;
    DWORD attr = GetFileAttributesA(dbn_path);
    return (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

BOOL autosave_has_any_save(void)
{
    for (int i = 0; i < SAVE_MANUAL_SLOT_COUNT; ++i) {
        if (autosave_slot_exists(i))
            return TRUE;
    }
    return autosave_slot_exists(SAVE_SLOT_AUTO);
}

BOOL autosave_read_slot_desc(int slot, char *out, size_t cap)
{
    if (!out || cap == 0)
        return FALSE;
    out[0] = '\0';

    char name_path[MAX_PATH];
    if (!get_slot_file(slot, "gamename.dbn", name_path, sizeof(name_path)))
        return FALSE;

    HANDLE hf = CreateFileA(name_path, GENERIC_READ, FILE_SHARE_READ, NULL,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE)
        return FALSE;

    char raw[128];
    DWORD got = 0;
    BOOL ok = ReadFile(hf, raw, (DWORD)(sizeof(raw) - 1u), &got, NULL);
    CloseHandle(hf);
    if (!ok)
        return FALSE;

    if (got > 80u)
        got = 80u;
    raw[got] = '\0';
    while (got > 0u && (raw[got - 1u] == '\r' || raw[got - 1u] == '\n' || raw[got - 1u] == '\0'))
        raw[--got] = '\0';

    lstrcpynA(out, raw, (int)cap);
    return TRUE;
}

BOOL autosave_save_manual_slot(int slot)
{
    if (slot < 0 || slot >= SAVE_MANUAL_SLOT_COUNT)
        return FALSE;

    char dir[64];
    if (!get_slot_dir(slot, dir, sizeof(dir)))
        return FALSE;

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((const void *)SAVE_DBN_ADDR, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;

    BYTE *buf = (BYTE *)HeapAlloc(GetProcessHeap(), 0, SAVE_DBN_SIZE);
    if (!buf)
        return FALSE;
    memcpy(buf, (const void *)SAVE_DBN_ADDR, SAVE_DBN_SIZE);

    char desc[160];
    build_save_desc(desc, sizeof(desc));

    /* В оригинале ручного сохранения в 0x0040656D Аргус также переключает шаг загрузки 0x00498194=15, 0x00498238=0 */
    DWORD cur_sys = *(const volatile DWORD *)ADDR_SYS_CUR;
    if (*(const volatile DWORD *)(ADDR_STAR_ARRAY + cur_sys * 64u + 0x38u) == 5u) {
        *(DWORD *)(buf + DBN_OFF(ADDR_LOAD_STEP_8194)) = 15u;
        *(DWORD *)(buf + DBN_OFF(ADDR_DOCK_OBJ)) = 0u;
    }

    BOOL ok = write_save_dir(dir, buf, desc);
    HeapFree(GetProcessHeap(), 0, buf);
    return ok;
}

BOOL autosave_load_slot(int slot)
{
    char dir[64];
    char dbn_path[MAX_PATH];
    if (!get_slot_dir(slot, dir, sizeof(dir)) ||
        !get_slot_file(slot, "starsec.dbn", dbn_path, sizeof(dbn_path)))
        return FALSE;

    BYTE *buf = (BYTE *)HeapAlloc(GetProcessHeap(), 0, SAVE_DBN_SIZE);
    if (!buf)
        return FALSE;

    BOOL ok = read_exact_file(dbn_path, buf, SAVE_DBN_SIZE);
    if (ok) {
        delete_inv_in_dir(NULL);
        memcpy((void *)SAVE_DBN_ADDR, buf, SAVE_DBN_SIZE);
        copy_inv_between_dirs(dir, NULL);
    }

    HeapFree(GetProcessHeap(), 0, buf);
    return ok;
}
