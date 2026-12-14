/*
 * Унификация CRT-куч между модулями (PARKAN.EXE, WALK3D.DLL, NGI32.DLL, BSP32.DLL, LIGHT32.DLL, MRT32.DLL).
 *
 * Игровые бинарники 1997 года статически слинкованы с разными копиями CRT, каждая из которых
 * создаёт свою частную Win32-кучу через HeapCreate. При освобождении буфера, выделенного
 * в одном модуле (например, NGI32!rsLoad), из другого модуля (например, WALK3D!free при смене
 * или выходе из 3DWalk-сцены) Windows 11 RtlFreeHeap падает с 0xC0000005.
 *
 * Подключается из winmm.dll::DllMain до инициализации CRT зависимых модулей.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

typedef struct {
    DWORD base;
    DWORD size;
} SbhRegion;

#define MAX_SBH_REGIONS 64

static SbhRegion g_sbh_regions[MAX_SBH_REGIONS];
static volatile LONG g_sbh_count = 0;
static BOOL g_unify_done = FALSE;

static HANDLE (WINAPI *k32_HeapCreate)(DWORD flOptions, SIZE_T dwInitialSize, SIZE_T dwMaximumSize) = NULL;
static BOOL   (WINAPI *k32_HeapDestroy)(HANDLE hHeap) = NULL;
static BOOL   (WINAPI *k32_HeapFree)(HANDLE hHeap, DWORD dwFlags, LPVOID lpMem) = NULL;
static LPVOID (WINAPI *k32_VirtualAlloc)(LPVOID lpAddress, SIZE_T dwSize, DWORD flAllocationType, DWORD flProtect) = NULL;

static HANDLE (WINAPI *real_HeapCreate)(DWORD flOptions, SIZE_T dwInitialSize, SIZE_T dwMaximumSize) = NULL;
static BOOL   (WINAPI *real_HeapDestroy)(HANDLE hHeap) = NULL;
static BOOL   (WINAPI *real_HeapFree)(HANDLE hHeap, DWORD dwFlags, LPVOID lpMem) = NULL;
static LPVOID (WINAPI *real_VirtualAlloc)(LPVOID lpAddress, SIZE_T dwSize, DWORD flAllocationType, DWORD flProtect) = NULL;

static BOOL g_shimmed_create = FALSE;
static BOOL g_shimmed_destroy = FALSE;
static BOOL g_shimmed_free = FALSE;
static BOOL g_shimmed_valloc = FALSE;

static BOOL is_sbh_addr(LPCVOID ptr)
{
    DWORD addr = (DWORD)(DWORD_PTR)ptr;
    LONG n = g_sbh_count;
    if (n > MAX_SBH_REGIONS)
        n = MAX_SBH_REGIONS;
    for (LONG i = 0; i < n; ++i) {
        DWORD base = g_sbh_regions[i].base;
        DWORD size = g_sbh_regions[i].size;
        if (addr >= base && addr - base < size)
            return TRUE;
    }
    return FALSE;
}

static HANDLE g_shared_game_heap = NULL;

static HANDLE WINAPI hook_HeapCreate(DWORD flOptions, SIZE_T dwInitialSize, SIZE_T dwMaximumSize)
{
    (void)flOptions;
    (void)dwInitialSize;
    (void)dwMaximumSize;
    if (!g_shared_game_heap) {
        if (real_HeapCreate)
            g_shared_game_heap = real_HeapCreate(0, 0, 0);
        if (!g_shared_game_heap)
            g_shared_game_heap = GetProcessHeap();
    }
    return g_shared_game_heap;
}

static BOOL WINAPI hook_HeapDestroy(HANDLE hHeap)
{
    if (!hHeap || hHeap == GetProcessHeap() || hHeap == g_shared_game_heap)
        return TRUE;
    return real_HeapDestroy ? real_HeapDestroy(hHeap) : TRUE;
}

static LPVOID WINAPI hook_VirtualAlloc(LPVOID lpAddress, SIZE_T dwSize, DWORD flAllocationType, DWORD flProtect)
{
    LPVOID res = real_VirtualAlloc(lpAddress, dwSize, flAllocationType, flProtect);
    if (res && !lpAddress && (flAllocationType & MEM_RESERVE) && dwSize >= 0x100000u) {
        LONG idx = InterlockedIncrement(&g_sbh_count) - 1;
        if (idx >= 0 && idx < MAX_SBH_REGIONS) {
            g_sbh_regions[idx].base = (DWORD)(DWORD_PTR)res;
            g_sbh_regions[idx].size = (DWORD)dwSize;
        }
    }
    return res;
}

static BOOL WINAPI hook_HeapFree(HANDLE hHeap, DWORD dwFlags, LPVOID lpMem)
{
    if (!lpMem)
        return TRUE;
    if (is_sbh_addr(lpMem))
        return TRUE;
    if (!hHeap)
        hHeap = g_shared_game_heap ? g_shared_game_heap : GetProcessHeap();
    return real_HeapFree(hHeap, dwFlags, lpMem);
}

static void patch_heap_iat(HMODULE mod)
{
    if (!mod)
        return;
    BYTE *base = (BYTE *)mod;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE)
        return;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE)
        return;

    DWORD dir_rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!dir_rva)
        return;

    IMAGE_IMPORT_DESCRIPTOR *imp = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir_rva);
    for (; imp->Name; ++imp) {
        const char *dll = (const char *)(base + imp->Name);
        if (_stricmp(dll, "KERNEL32.dll") != 0)
            continue;

        IMAGE_THUNK_DATA *iat = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk);
        IMAGE_THUNK_DATA *orig = imp->OriginalFirstThunk
                                 ? (IMAGE_THUNK_DATA *)(base + imp->OriginalFirstThunk)
                                 : iat;

        for (; iat->u1.Function; ++iat, ++orig) {
            void *target = NULL;
            if (!(orig->u1.Ordinal & IMAGE_ORDINAL_FLAG)) {
                IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + orig->u1.AddressOfData);
                const char *fn = (const char *)ibn->Name;
                if (strcmp(fn, "HeapCreate") == 0) {
                    DWORD_PTR cur = iat->u1.Function;
                    if (!g_shimmed_create && cur && cur != (DWORD_PTR)hook_HeapCreate && cur != (DWORD_PTR)k32_HeapCreate) {
                        real_HeapCreate = (HANDLE (WINAPI *)(DWORD, SIZE_T, SIZE_T))cur;
                        g_shimmed_create = TRUE;
                    }
                    target = (void *)hook_HeapCreate;
                } else if (strcmp(fn, "HeapDestroy") == 0) {
                    DWORD_PTR cur = iat->u1.Function;
                    if (!g_shimmed_destroy && cur && cur != (DWORD_PTR)hook_HeapDestroy && cur != (DWORD_PTR)k32_HeapDestroy) {
                        real_HeapDestroy = (BOOL (WINAPI *)(HANDLE))cur;
                        g_shimmed_destroy = TRUE;
                    }
                    target = (void *)hook_HeapDestroy;
                } else if (strcmp(fn, "HeapFree") == 0 && real_HeapFree) {
                    DWORD_PTR cur = iat->u1.Function;
                    if (!g_shimmed_free && cur && cur != (DWORD_PTR)hook_HeapFree && cur != (DWORD_PTR)k32_HeapFree) {
                        real_HeapFree = (BOOL (WINAPI *)(HANDLE, DWORD, LPVOID))cur;
                        g_shimmed_free = TRUE;
                    }
                    target = (void *)hook_HeapFree;
                } else if (strcmp(fn, "VirtualAlloc") == 0 && real_VirtualAlloc) {
                    DWORD_PTR cur = iat->u1.Function;
                    if (!g_shimmed_valloc && cur && cur != (DWORD_PTR)hook_VirtualAlloc && cur != (DWORD_PTR)k32_VirtualAlloc) {
                        real_VirtualAlloc = (LPVOID (WINAPI *)(LPVOID, SIZE_T, DWORD, DWORD))cur;
                        g_shimmed_valloc = TRUE;
                    }
                    target = (void *)hook_VirtualAlloc;
                }
            }
            if (target && iat->u1.Function != (DWORD_PTR)target) {
                DWORD old_prot = 0;
                if (VirtualProtect(&iat->u1.Function, sizeof(DWORD_PTR), PAGE_READWRITE, &old_prot)) {
                    iat->u1.Function = (DWORD_PTR)target;
                    VirtualProtect(&iat->u1.Function, sizeof(DWORD_PTR), old_prot, &old_prot);
                }
            }
        }
    }
}

void heap_unify_init(void)
{
    if (!g_unify_done) {
        HMODULE k32 = GetModuleHandleA("KERNEL32.dll");
        if (!k32)
            return;

        k32_HeapCreate    = (void *)GetProcAddress(k32, "HeapCreate");
        k32_HeapDestroy   = (void *)GetProcAddress(k32, "HeapDestroy");
        k32_HeapFree      = (void *)GetProcAddress(k32, "HeapFree");
        k32_VirtualAlloc  = (void *)GetProcAddress(k32, "VirtualAlloc");
        real_HeapCreate   = k32_HeapCreate;
        real_HeapDestroy  = k32_HeapDestroy;
        real_HeapFree     = k32_HeapFree;
        real_VirtualAlloc = k32_VirtualAlloc;
        g_unify_done = TRUE;
    }

    static const char *const kMods[] = {
        NULL,
        "ngi32.dll",
        "walk3d.dll",
        "bsp32.dll",
        "light32.dll",
        "mrt32.dll",
        "nav32.dll"
    };
    for (size_t i = 0; i < sizeof(kMods) / sizeof(kMods[0]); ++i)
        patch_heap_iat(GetModuleHandleA(kMods[i]));
}
