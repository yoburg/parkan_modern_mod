/*
 * Резервная активация эмуляции MCI CD-Audio и аудиоподсистемы из ddraw.dll.
 *
 * Когда Windows AppCompat (например, глобальный SDB-шим GOG) загружает
 * системную C:\Windows\SysWOW64\winmm.dll раньше нашего прокси winmm.dll,
 * управление передаётся сюда: перехватываются IAT-слоты PARKAN.EXE
 * (mciSendCommandA / mciGetErrorStringA) и DSOUND.dll!DirectSoundCreate.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <stdio.h>
#include <string.h>
#include "../winmm_proxy/audio_engine.h"
#include "../winmm_proxy/mci_cd_emu.h"
#include "winmm_fallback.h"

/* 0 = не проверено, 1 = идёт инициализация, 2 = активен fallback в ddraw, -1 = работает локальный winmm.dll */
static volatile LONG g_fb_state = 0;
static HMODULE       g_local_winmm = NULL;

typedef void (WINAPI *FnAudioGetConfig)(int *, int *, int *, int *);
typedef void (WINAPI *FnAudioSetConfig)(int, int, int, int);
typedef int  (WINAPI *FnAudioGetPauseMax)(void);
typedef void (WINAPI *FnAudioSetPauseMax)(int);
typedef void (WINAPI *FnAudioSetPauseCap)(int);
typedef int  (WINAPI *FnAudioGetEffMaster)(void);
typedef void (WINAPI *FnAudioSetCreateRole)(int);
typedef LONG (WINAPI *FnAudioGetVideoDb)(void);
typedef HRESULT (WINAPI *FnDirectSoundCreate)(LPCGUID, LPDIRECTSOUND *, LPUNKNOWN);

static void apply_dpi_awareness(void)
{
    HMODULE u32 = GetModuleHandleA("user32.dll");
    if (!u32)
        return;
    typedef BOOL (WINAPI *FnSetDpiCtx)(HANDLE);
    typedef BOOL (WINAPI *FnSetDpiAware)(void);
    FnSetDpiCtx pCtx = (FnSetDpiCtx)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
    if (!pCtx || !pCtx((HANDLE)(INT_PTR)-4)) { /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */
        FnSetDpiAware pOld = (FnSetDpiAware)GetProcAddress(u32, "SetProcessDPIAware");
        if (pOld)
            pOld();
    }
}

static void patch_winmm_mci_iat(HMODULE mod)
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
        if (_stricmp(dll, "winmm.dll") != 0)
            continue;

        IMAGE_THUNK_DATA *iat = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk);
        IMAGE_THUNK_DATA *orig = imp->OriginalFirstThunk
                                 ? (IMAGE_THUNK_DATA *)(base + imp->OriginalFirstThunk)
                                 : iat;

        for (; iat->u1.Function; ++iat, ++orig) {
            if (orig->u1.Ordinal & IMAGE_ORDINAL_FLAG)
                continue;
            IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + orig->u1.AddressOfData);
            const char *name = (const char *)ibn->Name;

            DWORD_PTR target = 0;
            if (strcmp(name, "mciSendCommandA") == 0) {
                if (iat->u1.Function != (DWORD_PTR)mci_cd_send_command_a)
                    mci_cd_set_passthrough((FnMciSendCommandA)(DWORD_PTR)iat->u1.Function, NULL);
                target = (DWORD_PTR)mci_cd_send_command_a;
            } else if (strcmp(name, "mciGetErrorStringA") == 0) {
                if (iat->u1.Function != (DWORD_PTR)mci_cd_get_error_string_a)
                    mci_cd_set_passthrough(NULL, (FnMciGetErrorStringA)(DWORD_PTR)iat->u1.Function);
                target = (DWORD_PTR)mci_cd_get_error_string_a;
            }

            if (target && iat->u1.Function != target) {
                DWORD old_prot = 0;
                if (VirtualProtect(&iat->u1.Function, sizeof(DWORD_PTR), PAGE_READWRITE, &old_prot)) {
                    iat->u1.Function = target;
                    VirtualProtect(&iat->u1.Function, sizeof(DWORD_PTR), old_prot, &old_prot);
                }
            }
        }
    }
}

void WINAPI ParkanEnsureWinmmFallbackWithOrig(LPVOID orig_mci_send, LPVOID orig_mci_err, LPVOID orig_dsc)
{
    for (;;) {
        LONG st = InterlockedCompareExchange(&g_fb_state, 0, 0);
        if (st == 2) {
            if (orig_mci_send || orig_mci_err)
                mci_cd_set_passthrough((FnMciSendCommandA)orig_mci_send, (FnMciGetErrorStringA)orig_mci_err);
            if (orig_dsc)
                audio_engine_set_real_direct_sound_create((FnDirectSoundCreate)orig_dsc);
            return;
        }
        if (st == -1)
            return;
        if (InterlockedCompareExchange(&g_fb_state, 1, 0) == 0)
            break;
        Sleep(0);
    }

    HMODULE wm = GetModuleHandleA("winmm.dll");
    if (!wm)
        wm = GetModuleHandleA("WINMM.DLL");

    if (wm && GetProcAddress(wm, "ParkanAudioGetConfig")) {
        g_local_winmm = wm;
        InterlockedExchange(&g_fb_state, -1);
        return;
    }

    apply_dpi_awareness();

    char exe_dir[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
    char *slash = strrchr(exe_dir, '\\');
    if (slash)
        *slash = '\0';

    if (orig_mci_send || orig_mci_err)
        mci_cd_set_passthrough((FnMciSendCommandA)orig_mci_send, (FnMciGetErrorStringA)orig_mci_err);
    if (orig_dsc)
        audio_engine_set_real_direct_sound_create((FnDirectSoundCreate)orig_dsc);

    mci_cd_init(exe_dir, wm);
    audio_engine_init(exe_dir);
    patch_winmm_mci_iat(GetModuleHandleA(NULL));

    InterlockedExchange(&g_fb_state, 2);
}

void winmm_fallback_post_loader_init(void)
{
    static volatile LONG s_done = 0;
    /* Повторно унифицируем кучи для динамически подгруженных BSP32/LIGHT32 */
    HMODULE nav = GetModuleHandleA("NAV32.dll");
    if (nav) {
        typedef void (WINAPI *FnHeapUnify)(void);
        FnHeapUnify pUnify = (FnHeapUnify)GetProcAddress(nav, "ParkanHeapUnifyInit");
        if (pUnify)
            pUnify();
    }
    if (InterlockedCompareExchange(&s_done, 1, 0) != 0)
        return;
    if (GetModuleHandleA("AcGenral.DLL")) {
        HMODULE imm = GetModuleHandleA("imm32.dll");
        if (!imm)
            imm = LoadLibraryA("imm32.dll");
        if (imm) {
            typedef BOOL (WINAPI *FnImmDisableIME)(DWORD);
            FnImmDisableIME pDisable = (FnImmDisableIME)GetProcAddress(imm, "ImmDisableIME");
            if (pDisable)
                pDisable((DWORD)-1);
        }
    }
}

void winmm_fallback_ensure(void)
{
    ParkanEnsureWinmmFallbackWithOrig(NULL, NULL, NULL);
}

void winmm_fallback_shutdown(void)
{
    if (InterlockedCompareExchange(&g_fb_state, 0, 0) == 2) {
        mci_cd_shutdown();
        audio_engine_shutdown();
    }
}

MCIERROR WINAPI ParkanFallbackMciSendCommandA(MCIDEVICEID id, UINT msg, DWORD_PTR flags, DWORD_PTR param)
{
    winmm_fallback_ensure();
    winmm_fallback_post_loader_init();
    return mci_cd_send_command_a(id, msg, flags, param);
}

BOOL WINAPI ParkanFallbackMciGetErrorStringA(MCIERROR err, LPSTR buf, UINT len)
{
    winmm_fallback_ensure();
    winmm_fallback_post_loader_init();
    return mci_cd_get_error_string_a(err, buf, len);
}

HRESULT WINAPI ParkanFallbackDirectSoundCreate(LPCGUID pcGuidDevice, LPDIRECTSOUND *ppDS, LPUNKNOWN pUnkOuter)
{
    winmm_fallback_ensure();
    winmm_fallback_post_loader_init();
    return audio_engine_direct_sound_create(pcGuidDevice, ppDS, pUnkOuter);
}

void WINAPI ParkanAudioGetConfig(int *master, int *music, int *effects, int *video)
{
    winmm_fallback_ensure();
    if (InterlockedCompareExchange(&g_fb_state, 0, 0) == -1 && g_local_winmm) {
        FnAudioGetConfig fn = (FnAudioGetConfig)GetProcAddress(g_local_winmm, "ParkanAudioGetConfig");
        if (fn) {
            fn(master, music, effects, video);
            return;
        }
    }
    audio_engine_get_config(master, music, effects, video);
}

void WINAPI ParkanAudioSetConfig(int master, int music, int effects, int video)
{
    winmm_fallback_ensure();
    if (InterlockedCompareExchange(&g_fb_state, 0, 0) == -1 && g_local_winmm) {
        FnAudioSetConfig fn = (FnAudioSetConfig)GetProcAddress(g_local_winmm, "ParkanAudioSetConfig");
        if (fn) {
            fn(master, music, effects, video);
            return;
        }
    }
    audio_engine_set_config(master, music, effects, video);
}

void WINAPI ParkanAudioSetPauseMax(int max_master_pct)
{
    winmm_fallback_ensure();
    if (InterlockedCompareExchange(&g_fb_state, 0, 0) == -1 && g_local_winmm) {
        FnAudioSetPauseMax fn = (FnAudioSetPauseMax)GetProcAddress(g_local_winmm, "ParkanAudioSetPauseMax");
        if (fn) {
            fn(max_master_pct);
            return;
        }
    }
    audio_engine_set_pause_max(max_master_pct);
}

int WINAPI ParkanAudioGetPauseMax(void)
{
    winmm_fallback_ensure();
    if (InterlockedCompareExchange(&g_fb_state, 0, 0) == -1 && g_local_winmm) {
        FnAudioGetPauseMax fn = (FnAudioGetPauseMax)GetProcAddress(g_local_winmm, "ParkanAudioGetPauseMax");
        if (fn)
            return fn();
    }
    return audio_engine_get_pause_max();
}

void WINAPI ParkanAudioSetPauseCap(int max_master_pct)
{
    winmm_fallback_ensure();
    if (InterlockedCompareExchange(&g_fb_state, 0, 0) == -1 && g_local_winmm) {
        FnAudioSetPauseCap fn = (FnAudioSetPauseCap)GetProcAddress(g_local_winmm, "ParkanAudioSetPauseCap");
        if (fn) {
            fn(max_master_pct);
            return;
        }
    }
    audio_engine_set_pause_cap(max_master_pct);
}

int WINAPI ParkanAudioGetEffectiveMaster(void)
{
    winmm_fallback_ensure();
    if (InterlockedCompareExchange(&g_fb_state, 0, 0) == -1 && g_local_winmm) {
        FnAudioGetEffMaster fn = (FnAudioGetEffMaster)GetProcAddress(g_local_winmm, "ParkanAudioGetEffectiveMaster");
        if (fn)
            return fn();
    }
    return audio_engine_get_effective_master();
}

void WINAPI ParkanAudioSetCreateRole(int role)
{
    winmm_fallback_ensure();
    if (InterlockedCompareExchange(&g_fb_state, 0, 0) == -1 && g_local_winmm) {
        FnAudioSetCreateRole fn = (FnAudioSetCreateRole)GetProcAddress(g_local_winmm, "ParkanAudioSetCreateRole");
        if (fn) {
            fn(role);
            return;
        }
    }
    audio_engine_set_create_role(role);
}

LONG WINAPI ParkanAudioGetVideoVolumeDb(void)
{
    winmm_fallback_ensure();
    if (InterlockedCompareExchange(&g_fb_state, 0, 0) == -1 && g_local_winmm) {
        FnAudioGetVideoDb fn = (FnAudioGetVideoDb)GetProcAddress(g_local_winmm, "ParkanAudioGetVideoVolumeDb");
        if (fn)
            return fn();
    }
    return audio_engine_get_video_volume_db();
}
