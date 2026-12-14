/*
 * Исправление краша NGI32 Error No.275 («Invalid fade function distance») в NGI32.DLL.
 *
 * Причина бага:
 *   1. rsLoadFadeTable (NGI32+0x1590) выделяет FadeData через malloc (NGI32+0x17000)
 *      и не инициализирует поля [+0x04..+0x23] (fade_type, cached_near, cached_far и др.).
 *   2. vrtSetFadeTable (NGI32+0x14F30) для .ALF-таблиц (fade_type & 0x08 или 0x10)
 *      устанавливает ctx->fade_mode (ctx+0x92) = 1 или 2 и возвращается без записи
 *      [FadeData+0x04].
 *   3. Все 3 вызова update_fade_distances (NGI32+0x1350) из растеризатора и вращения
 *      спрайтов (0x27C2, 0x2855, 0x14DA3) проверяют только ctx+0x58 != NULL, не проверяя
 *      ctx+0x92 == 0. Когда на Windows 11 куча выдаёт свежую обнулённую страницу
 *      ([FadeData+0x04] == 0), первый же рендер .ALF-полигона вызывает Error No.275.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include "ngi_fade_fix.h"
#include "game_ver.h"

typedef void  (__fastcall *FnNgiUpdateFade)(BYTE *ctx, void *unused_edx);
typedef void *(__cdecl *FnNgiMalloc)(size_t size);

static BOOL            g_hooked = FALSE;
static FnNgiUpdateFade real_ngi_update_fade = NULL;
static FnNgiMalloc     real_ngi_malloc = NULL;

static void __fastcall hook_ngi_update_fade(BYTE *ctx, void *unused_edx)
{
    (void)unused_edx;
    if (!ctx)
        return;
    /* Режимы .ALF (0x08 -> 1, 0x10 -> 2): дистанционная таблица не используется. */
    if (ctx[0x92] != 0)
        return;

    BYTE *fade = *(BYTE *const *)(ctx + 0x58);
    if (!fade)
        return;

    /* Защита от неинициализированного или некорректного fade_type (0 -> Error No.275). */
    DWORD ftype = *(const DWORD *)(fade + 0x04);
    if (ftype == 0u || ftype > 4u)
        return;

    real_ngi_update_fade(ctx, NULL);
}

static void *__cdecl hook_ngi_alloc_fade(size_t size)
{
    void *ptr = real_ngi_malloc(size);
    if (ptr && size >= 0x24u) {
        BYTE *b = (BYTE *)ptr;
        memset(b + 0x04u, 0, 0x20u);
        *(DWORD *)(b + 0x04u) = 3u; /* jump-table[3] в NGI32+0x1350 = безопасный no-op */
    }
    return ptr;
}

typedef struct {
    DWORD       rva;
    DWORD       target_rva;
    const void *hook_fn;
} NgiCallSite;

void ngi_fade_fix_init(void)
{
    if (g_hooked)
        return;

    uintptr_t nbase = (uintptr_t)GetModuleHandleA("NGI32.DLL");
    if (!nbase)
        nbase = (uintptr_t)GetModuleHandleA("ngi32.dll");
    if (!nbase)
        return;

    static const BYTE exp_update_fade[9] = {
        0x83, 0xEC, 0x0C, 0x53, 0x56, 0x8B, 0x71, 0x58, 0x57
    };
    static const BYTE exp_update_fade_jun97[9] = {
        0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x8B, 0x51, 0x58
    };
    static const BYTE exp_malloc[8] = {
        0x8B, 0x44, 0x24, 0x04, 0x6A, 0x01, 0x50, 0xE8
    };
    static const NgiCallSite sites_std[4] = {
        { 0x027C2u, 0x01350u, hook_ngi_update_fade },
        { 0x02855u, 0x01350u, hook_ngi_update_fade },
        { 0x14DA3u, 0x01350u, hook_ngi_update_fade },
        { 0x015E0u, 0x17000u, hook_ngi_alloc_fade  }
    };
    static const NgiCallSite sites_jun97[3] = {
        { 0x02339u, 0x01350u, hook_ngi_update_fade },
        { 0x0DF16u, 0x01350u, hook_ngi_update_fade },
        { 0x015C5u, 0x131C0u, hook_ngi_alloc_fade  }
    };

    BOOL is_jun97 = game_is_ngi32_jun97();
    const NgiCallSite *sites = is_jun97 ? sites_jun97 : sites_std;
    int num_sites = is_jun97 ? 3 : 4;

    MEMORY_BASIC_INFORMATION mbi;
    const BYTE *p_update = (const BYTE *)(nbase + NR(0x01350u));
    if (!VirtualQuery(p_update, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (memcmp(p_update, is_jun97 ? exp_update_fade_jun97 : exp_update_fade, 9) != 0)
        return;

    const BYTE *p_malloc = (const BYTE *)(nbase + NR(0x17000u));
    if (!VirtualQuery(p_malloc, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (memcmp(p_malloc, exp_malloc, sizeof(exp_malloc)) != 0)
        return;

    for (int i = 0; i < num_sites; ++i) {
        DWORD srva = is_jun97 ? sites[i].rva        : NR(sites[i].rva);
        DWORD trva = is_jun97 ? sites[i].target_rva : NR(sites[i].target_rva);
        const BYTE *p = (const BYTE *)(nbase + srva);
        uintptr_t target = nbase + trva;
        if (!game_verify_e8_call(p, target))
            return;
    }

    real_ngi_update_fade = (FnNgiUpdateFade)p_update;
    real_ngi_malloc = (FnNgiMalloc)p_malloc;

    for (int i = 0; i < num_sites; ++i) {
        DWORD srva = is_jun97 ? sites[i].rva : NR(sites[i].rva);
        BYTE *p = (BYTE *)(nbase + srva);
        DWORD old_prot = 0;
        if (VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
            int32_t rel = (int32_t)((uintptr_t)sites[i].hook_fn - ((uintptr_t)p + 5u));
            p[0] = 0xE8;
            memcpy(p + 1, &rel, sizeof(rel));
            VirtualProtect(p, 5, old_prot, &old_prot);
            FlushInstructionCache(GetCurrentProcess(), p, 5);
        }
    }

    g_hooked = TRUE;
}
