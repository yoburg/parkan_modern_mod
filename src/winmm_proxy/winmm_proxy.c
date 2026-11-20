/*
 * Прокси winmm.dll для «Паркан: Хроники Империи».
 *
 * Задачи:
 * 1. Прозрачно пробрасывает системные функции winmm (таймеры, джойстик) в SysWOW64\winmm.dll.
 * 2. Эмулирует MCI CD-Audio (7 дорожек как на оригинальном CD), убирая ошибки MCICD
 *    и запрос «вставьте диск ПАРКАН».
 * 3. Проигрывает извлечённые аудиотреки music\track02.wav .. track07.wav через waveOut
 *    с отправкой MM_MCINOTIFY по окончании трека.
 */
#define WIN32_LEAN_AND_MEAN
#define _WINMM_
#include <windows.h>
#include <mmsystem.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "audio_engine.h"

#define VIRTUAL_CD_DEVICE_ID 1
#define CD_TOTAL_TRACKS      7
#define CHUNK_BYTES          (44100 * 4 / 25) /* 40 мс на буфер (быстрый отклик громкости) */

/* Системная winmm.dll и указатели на внутренние функции */
extern void winmm_init_forwards(HMODULE sys_winmm);
extern void heap_unify_init(void);

static HMODULE g_sys_winmm = NULL;

static MCIERROR (WINAPI *p_mciSendCommandA)(MCIDEVICEID, UINT, DWORD_PTR, DWORD_PTR);
static BOOL     (WINAPI *p_mciGetErrorStringA)(MCIERROR, LPSTR, UINT);

static MMRESULT (WINAPI *p_waveOutOpen)(LPHWAVEOUT, UINT, LPCWAVEFORMATEX, DWORD_PTR, DWORD_PTR, DWORD);
static MMRESULT (WINAPI *p_waveOutClose)(HWAVEOUT);
static MMRESULT (WINAPI *p_waveOutPrepareHeader)(HWAVEOUT, LPWAVEHDR, UINT);
static MMRESULT (WINAPI *p_waveOutUnprepareHeader)(HWAVEOUT, LPWAVEHDR, UINT);
static MMRESULT (WINAPI *p_waveOutWrite)(HWAVEOUT, LPWAVEHDR, UINT);
static MMRESULT (WINAPI *p_waveOutReset)(HWAVEOUT);
static MMRESULT (WINAPI *p_waveOutPause)(HWAVEOUT);
static MMRESULT (WINAPI *p_waveOutRestart)(HWAVEOUT);

/* Состояние виртуального CD-проигрывателя */
static CRITICAL_SECTION g_cs;
static HANDLE           g_thread = NULL;
static HANDLE           g_stop_event = NULL;
static HWAVEOUT         g_wave = NULL;
static DWORD            g_mode = MCI_MODE_STOP;
static int              g_track = 2;
static HWND             g_notify_hwnd = NULL;
static char             g_exe_dir[MAX_PATH] = {0};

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

#define RESOLVE(fn) p_##fn = (void *)GetProcAddress(g_sys_winmm, #fn)
    RESOLVE(mciSendCommandA);
    RESOLVE(mciGetErrorStringA);
    RESOLVE(waveOutOpen);
    RESOLVE(waveOutClose);
    RESOLVE(waveOutPrepareHeader);
    RESOLVE(waveOutUnprepareHeader);
    RESOLVE(waveOutWrite);
    RESOLVE(waveOutReset);
    RESOLVE(waveOutPause);
    RESOLVE(waveOutRestart);
#undef RESOLVE
}

/* Поиск data-чанка внутри WAV-файла (44100 Гц, 16-бит, стерео). */
static BOOL parse_wav_header(HANDLE fh, WAVEFORMATEX *fmt, DWORD *data_size)
{
    BYTE hdr[12];
    DWORD rd = 0;
    if (!ReadFile(fh, hdr, 12, &rd, NULL) || rd != 12)
        return FALSE;
    if (memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0)
        return FALSE;

    BOOL got_fmt = FALSE;
    for (;;) {
        BYTE ch[8];
        if (!ReadFile(fh, ch, 8, &rd, NULL) || rd != 8)
            return FALSE;
        DWORD sz = *(DWORD *)(ch + 4);
        if (memcmp(ch, "fmt ", 4) == 0 && sz >= 16) {
            BYTE fbuf[64];
            DWORD to_read = sz < sizeof(fbuf) ? sz : sizeof(fbuf);
            if (!ReadFile(fh, fbuf, to_read, &rd, NULL) || rd != to_read)
                return FALSE;
            memcpy(fmt, fbuf, sizeof(WAVEFORMATEX) < to_read ? sizeof(WAVEFORMATEX) : to_read);
            fmt->cbSize = 0;
            if (sz > to_read)
                SetFilePointer(fh, (LONG)(sz - to_read), NULL, FILE_CURRENT);
            got_fmt = TRUE;
        } else if (memcmp(ch, "data", 4) == 0) {
            *data_size = sz;
            return got_fmt;
        } else {
            SetFilePointer(fh, (LONG)(sz + (sz & 1)), NULL, FILE_CURRENT);
        }
    }
}

static void apply_pcm_gain(BYTE *data, DWORD bytes, WORD bits_per_sample, LONG gain_q16)
{
    if (!data || bytes == 0 || gain_q16 >= 65536)
        return;
    if (gain_q16 <= 0) {
        FillMemory(data, bytes, (bits_per_sample == 8) ? 0x80 : 0x00);
        return;
    }
    if (bits_per_sample == 16) {
        int16_t *samples = (int16_t *)data;
        DWORD count = bytes / 2u;
        for (DWORD i = 0; i < count; ++i) {
            int32_t v = ((int32_t)samples[i] * gain_q16) >> 16;
            if (v > 32767) v = 32767;
            else if (v < -32768) v = -32768;
            samples[i] = (int16_t)v;
        }
    } else if (bits_per_sample == 8) {
        for (DWORD i = 0; i < bytes; ++i) {
            int32_t v = ((((int32_t)data[i] - 128) * gain_q16) >> 16) + 128;
            if (v > 255) v = 255;
            else if (v < 0) v = 0;
            data[i] = (BYTE)v;
        }
    }
}

static BOOL submit_wav_chunk(HANDLE fh, HWAVEOUT wo, BYTE *buf, WAVEHDR *hdr,
                             DWORD *remaining, WORD bits_per_sample)
{
    DWORD to_read = (*remaining < CHUNK_BYTES) ? *remaining : CHUNK_BYTES;
    DWORD rd = 0;
    if (to_read > 0 && ReadFile(fh, buf, to_read, &rd, NULL) && rd > 0) {
        *remaining -= rd;
        apply_pcm_gain(buf, rd, bits_per_sample, audio_engine_get_music_gain_q16());
        ZeroMemory(hdr, sizeof(*hdr));
        hdr->lpData = (LPSTR)buf;
        hdr->dwBufferLength = rd;
        p_waveOutPrepareHeader(wo, hdr, sizeof(WAVEHDR));
        p_waveOutWrite(wo, hdr, sizeof(WAVEHDR));
        return TRUE;
    }
    return FALSE;
}

typedef struct {
    int  track;
    HWND notify_hwnd;
} PlayArgs;

static DWORD WINAPI play_thread_proc(LPVOID param)
{
    PlayArgs *args = (PlayArgs *)param;
    int track = args->track;
    HWND notify = args->notify_hwnd;
    HeapFree(GetProcessHeap(), 0, args);

    char wav_path[MAX_PATH];
    _snprintf_s(wav_path, sizeof(wav_path), _TRUNCATE, "%s\\music\\track%02d.wav", g_exe_dir, track);

    HANDLE fh = CreateFileA(wav_path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (fh == INVALID_HANDLE_VALUE || !p_waveOutOpen) {
        if (fh != INVALID_HANDLE_VALUE)
            CloseHandle(fh);
        /* Если WAV нет — тихо «играем» паузу или завершаемся без ошибки */
        WaitForSingleObject(g_stop_event, 2000);
        return 0;
    }

    WAVEFORMATEX wfx = {0};
    DWORD remaining = 0;
    if (!parse_wav_header(fh, &wfx, &remaining)) {
        CloseHandle(fh);
        return 0;
    }

    HANDLE done_evt = CreateEventA(NULL, FALSE, FALSE, NULL);
    HWAVEOUT wo = NULL;
    if (p_waveOutOpen(&wo, WAVE_MAPPER, &wfx, (DWORD_PTR)done_evt, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        CloseHandle(done_evt);
        CloseHandle(fh);
        return 0;
    }

    EnterCriticalSection(&g_cs);
    g_wave = wo;
    LeaveCriticalSection(&g_cs);

    BYTE *buf[2];
    WAVEHDR hdr[2];
    buf[0] = (BYTE *)HeapAlloc(GetProcessHeap(), 0, CHUNK_BYTES);
    buf[1] = (BYTE *)HeapAlloc(GetProcessHeap(), 0, CHUNK_BYTES);
    ZeroMemory(hdr, sizeof(hdr));

    BOOL stopped = FALSE;
    for (int i = 0; i < 2; ++i) {
        if (!submit_wav_chunk(fh, wo, buf[i], &hdr[i], &remaining, wfx.wBitsPerSample))
            hdr[i].dwFlags = WHDR_DONE;
    }

    HANDLE waits[2] = { g_stop_event, done_evt };
    for (;;) {
        DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (w == WAIT_OBJECT_0) {
            stopped = TRUE;
            break;
        }
        BOOL any_pending = FALSE;
        for (int i = 0; i < 2; ++i) {
            if (hdr[i].dwFlags & WHDR_DONE) {
                if (hdr[i].dwFlags & WHDR_PREPARED)
                    p_waveOutUnprepareHeader(wo, &hdr[i], sizeof(WAVEHDR));
                if (submit_wav_chunk(fh, wo, buf[i], &hdr[i], &remaining, wfx.wBitsPerSample))
                    any_pending = TRUE;
            } else if (hdr[i].dwFlags & WHDR_PREPARED) {
                any_pending = TRUE;
            }
        }
        if (!any_pending)
            break;
    }

    p_waveOutReset(wo);
    for (int i = 0; i < 2; ++i) {
        if (hdr[i].dwFlags & WHDR_PREPARED)
            p_waveOutUnprepareHeader(wo, &hdr[i], sizeof(WAVEHDR));
    }

    EnterCriticalSection(&g_cs);
    g_wave = NULL;
    if (!stopped)
        g_mode = MCI_MODE_STOP;
    LeaveCriticalSection(&g_cs);

    p_waveOutClose(wo);
    HeapFree(GetProcessHeap(), 0, buf[0]);
    HeapFree(GetProcessHeap(), 0, buf[1]);
    CloseHandle(done_evt);
    CloseHandle(fh);

    if (!stopped && notify && IsWindow(notify))
        PostMessageA(notify, MM_MCINOTIFY, MCI_NOTIFY_SUCCESSFUL, VIRTUAL_CD_DEVICE_ID);
    return 0;
}

static void stop_playback_locked(void)
{
    HANDLE th = g_thread;
    g_thread = NULL;
    if (g_stop_event)
        SetEvent(g_stop_event);
    if (g_wave && p_waveOutRestart)
        p_waveOutRestart(g_wave);
    LeaveCriticalSection(&g_cs);

    if (th) {
        WaitForSingleObject(th, 3000);
        CloseHandle(th);
    }

    EnterCriticalSection(&g_cs);
    g_mode = MCI_MODE_STOP;
}

static void start_playback(int track, HWND notify_hwnd)
{
    if (track < 2 || track > CD_TOTAL_TRACKS)
        track = 2;

    EnterCriticalSection(&g_cs);
    stop_playback_locked();
    ResetEvent(g_stop_event);
    g_track = track;
    g_notify_hwnd = notify_hwnd;
    g_mode = MCI_MODE_PLAY;

    PlayArgs *args = (PlayArgs *)HeapAlloc(GetProcessHeap(), 0, sizeof(PlayArgs));
    if (args) {
        args->track = track;
        args->notify_hwnd = notify_hwnd;
        g_thread = CreateThread(NULL, 0, play_thread_proc, args, 0, NULL);
        if (!g_thread) {
            HeapFree(GetProcessHeap(), 0, args);
            g_mode = MCI_MODE_STOP;
        }
    }
    LeaveCriticalSection(&g_cs);
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved)
{
    (void)hinst;
    (void)reserved;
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
        InitializeCriticalSection(&g_cs);
        g_stop_event = CreateEventA(NULL, TRUE, FALSE, NULL);
        GetModuleFileNameA(NULL, g_exe_dir, MAX_PATH);
        char *slash = strrchr(g_exe_dir, '\\');
        if (slash)
            *slash = '\0';
        audio_engine_init(g_exe_dir);
        load_sys_winmm();
    } else if (reason == DLL_PROCESS_DETACH) {
        if (reserved == NULL) {
            EnterCriticalSection(&g_cs);
            stop_playback_locked();
            LeaveCriticalSection(&g_cs);
            audio_engine_shutdown();
            if (g_stop_event)
                CloseHandle(g_stop_event);
            DeleteCriticalSection(&g_cs);
            if (g_sys_winmm)
                FreeLibrary(g_sys_winmm);
        }
    }
    return TRUE;
}

/* --- Перехват MCI CD-Audio --- */

BOOL WINAPI mciGetErrorStringA(MCIERROR err, LPSTR buf, UINT len)
{
    if (p_mciGetErrorStringA)
        return p_mciGetErrorStringA(err, buf, len);
    if (buf && len)
        buf[0] = '\0';
    return TRUE;
}

/* --- Эмуляция MCI CD-Audio --- */

MCIERROR WINAPI mciSendCommandA(MCIDEVICEID id, UINT msg, DWORD_PTR flags, DWORD_PTR param)
{
    if (msg == MCI_OPEN) {
        LPMCI_OPEN_PARMSA op = (LPMCI_OPEN_PARMSA)param;
        if (op)
            op->wDeviceID = VIRTUAL_CD_DEVICE_ID;
        return 0;
    }

    if (id == VIRTUAL_CD_DEVICE_ID) {
        switch (msg) {
        case MCI_CLOSE:
        case MCI_STOP:
            EnterCriticalSection(&g_cs);
            stop_playback_locked();
            LeaveCriticalSection(&g_cs);
            return 0;

        case MCI_SET:
            return 0;

        case MCI_STATUS: {
            LPMCI_STATUS_PARMS st = (LPMCI_STATUS_PARMS)param;
            if (!st)
                return MCIERR_NULL_PARAMETER_BLOCK;
            EnterCriticalSection(&g_cs);
            switch (st->dwItem) {
            case MCI_STATUS_MEDIA_PRESENT:
                st->dwReturn = TRUE;
                break;
            case MCI_STATUS_NUMBER_OF_TRACKS:
                st->dwReturn = CD_TOTAL_TRACKS;
                break;
            case MCI_STATUS_MODE:
                st->dwReturn = g_mode;
                break;
            case MCI_STATUS_CURRENT_TRACK:
                st->dwReturn = (DWORD)g_track;
                break;
            default:
                st->dwReturn = 0;
                break;
            }
            LeaveCriticalSection(&g_cs);
            return 0;
        }

        case MCI_PLAY: {
            LPMCI_PLAY_PARMS pl = (LPMCI_PLAY_PARMS)param;
            int track = g_track;
            HWND notify = NULL;
            if (pl) {
                if (flags & MCI_FROM)
                    track = (int)(pl->dwFrom & 0xFF);
                if (flags & MCI_NOTIFY)
                    notify = (HWND)(DWORD_PTR)pl->dwCallback;
            }
            start_playback(track, notify);
            return 0;
        }

        case MCI_PAUSE:
            EnterCriticalSection(&g_cs);
            if (g_wave && p_waveOutPause && g_mode == MCI_MODE_PLAY) {
                p_waveOutPause(g_wave);
                g_mode = MCI_MODE_PAUSE;
            }
            LeaveCriticalSection(&g_cs);
            return 0;

        case MCI_RESUME:
            EnterCriticalSection(&g_cs);
            if (g_wave && p_waveOutRestart && g_mode == MCI_MODE_PAUSE) {
                p_waveOutRestart(g_wave);
                g_mode = MCI_MODE_PLAY;
            }
            LeaveCriticalSection(&g_cs);
            return 0;

        default:
            return 0;
        }
    }

    return p_mciSendCommandA ? p_mciSendCommandA(id, msg, flags, param) : 0;
}
