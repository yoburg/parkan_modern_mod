/*
 * Прокси winmm.dll для «Паркан: Хроники Империи».
 *
 * Задачи:
 * 1. Прозрачно пробрасывает системные функции winmm (таймеры, джойстик) в SysWOW64\winmm.dll.
 * 2. Эмулирует MCI CD-Audio через mci_cd_emu.c (WAV и OGG) и управляет громкостью DirectSound.
 */
#define WIN32_LEAN_AND_MEAN
#define _WINMM_
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <string.h>
#include "audio_engine.h"
#include "mci_cd_emu.h"

extern void winmm_init_forwards(HMODULE sys_winmm);
extern void heap_unify_init(void);

static HMODULE g_sys_winmm = NULL;
static char    g_exe_dir[MAX_PATH] = {0};

static void load_sys_winmm(void)
{
    char sysdir[MAX_PATH];
    char path[MAX_PATH];
    if (g_sys_winmm)
        return;

    GetSystemDirectoryA(sysdir, MAX_PATH);
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\winmm.dll", sysdir);
    g_sys_winmm = LoadLibraryA(path);
    if (!g_sys_winmm)
        return;

    winmm_init_forwards(g_sys_winmm);
    mci_cd_set_sys_winmm(g_sys_winmm);
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved)
{
    (void)hinst;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
        {
            HMODULE u32 = GetModuleHandleA("user32.dll");
            if (u32) {
                typedef BOOL (WINAPI *FnSetDpiCtx)(HANDLE);
                typedef BOOL (WINAPI *FnSetDpiAware)(void);
                FnSetDpiCtx pCtx = (FnSetDpiCtx)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
                if (!pCtx || !pCtx((HANDLE)(INT_PTR)-4)) { /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */
                    FnSetDpiAware pOld = (FnSetDpiAware)GetProcAddress(u32, "SetProcessDPIAware");
                    if (pOld) pOld();
                }
            }
        }
        heap_unify_init();
        GetModuleFileNameA(NULL, g_exe_dir, MAX_PATH);
        char *slash = strrchr(g_exe_dir, '\\');
        if (slash)
            *slash = '\0';
        load_sys_winmm();
        audio_engine_init(g_exe_dir);
        mci_cd_init(g_exe_dir, g_sys_winmm);
    } else if (reason == DLL_PROCESS_DETACH) {
        if (reserved == NULL) {
            mci_cd_shutdown();
            audio_engine_shutdown();
            if (g_sys_winmm) {
                FreeLibrary(g_sys_winmm);
                g_sys_winmm = NULL;
            }
        }
    }
    return TRUE;
}

BOOL WINAPI mciGetErrorStringA(MCIERROR err, LPSTR buf, UINT len)
{
    return mci_cd_get_error_string_a(err, buf, len);
}

MCIERROR WINAPI mciSendCommandA(MCIDEVICEID id, UINT msg, DWORD_PTR flags, DWORD_PTR param)
{
    return mci_cd_send_command_a(id, msg, flags, param);
}

void WINAPI ParkanAudioGetConfig(int *master, int *music, int *effects, int *video)
{
    audio_engine_get_config(master, music, effects, video);
}

void WINAPI ParkanAudioSetConfig(int master, int music, int effects, int video)
{
    audio_engine_set_config(master, music, effects, video);
}

int WINAPI ParkanAudioGetPauseMax(void)
{
    return audio_engine_get_pause_max();
}

void WINAPI ParkanAudioSetPauseMax(int max_master_pct)
{
    audio_engine_set_pause_max(max_master_pct);
}

void WINAPI ParkanAudioSetPauseCap(int max_master_pct)
{
    audio_engine_set_pause_cap(max_master_pct);
}

int WINAPI ParkanAudioGetEffectiveMaster(void)
{
    return audio_engine_get_effective_master();
}

void WINAPI ParkanAudioSetCreateRole(int role)
{
    audio_engine_set_create_role(role);
}

LONG WINAPI ParkanAudioGetVideoVolumeDb(void)
{
    return audio_engine_get_video_volume_db();
}
