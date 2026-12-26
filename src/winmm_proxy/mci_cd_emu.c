/*
 * Общая эмуляция MCI CD-Audio (7 дорожек) для «Паркан: Хроники Империи».
 *
 * Воспроизводит как WAV (music\track02.wav .. track07.wav), так и OGG Vorbis
 * из GOG-версии (MUSIC\Track02.ogg .. Track07.ogg при наличии libvorbisfile-3.dll)
 * напрямую через потоковый IDirectSoundBuffer (без waveOut/winmmbase).
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define _WINMM_
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "audio_engine.h"
#include "mci_cd_emu.h"

#define VIRTUAL_CD_DEVICE_ID 1
#define CD_TOTAL_TRACKS      7
#define VORBIS_FILE_BUF_SIZE 4096

typedef struct {
    int  version;
    int  channels;
    long rate;
    long bitrate_upper;
    long bitrate_nominal;
    long bitrate_lower;
    long bitrate_window;
    void *codec_setup;
} VorbisInfoMin;

typedef int  (__cdecl *FnOvFopen)(const char *path, void *vf);
typedef const VorbisInfoMin * (__cdecl *FnOvInfo)(void *vf, int link);
typedef long (__cdecl *FnOvRead)(void *vf, char *buffer, int length, int bigendianp, int word, int sgned, int *bitstream);
typedef int  (__cdecl *FnOvClear)(void *vf);

typedef HRESULT (WINAPI *FnRawDirectSoundCreate)(LPCGUID, LPDIRECTSOUND *, LPUNKNOWN);
typedef HRESULT (WINAPI *FnCoInitializeEx)(LPVOID, DWORD);
typedef void    (WINAPI *FnCoUninitialize)(void);

static CRITICAL_SECTION g_cs;
static BOOL             g_cs_ready = FALSE;
static HANDLE           g_thread = NULL;
static HANDLE           g_stop_event = NULL;
static IDirectSoundBuffer *g_dsb = NULL;
static DWORD            g_mode = MCI_MODE_STOP;
static int              g_track = 2;
static HWND             g_notify_hwnd = NULL;
static char             g_exe_dir[MAX_PATH] = {0};

static HMODULE              g_sys_winmm = NULL;
static FnMciSendCommandA    p_mciSendCommandA = NULL;
static FnMciGetErrorStringA p_mciGetErrorStringA = NULL;

static HMODULE      g_vorbis_dll = NULL;
static BOOL         g_vorbis_checked = FALSE;
static FnOvFopen    p_ov_fopen = NULL;
static FnOvInfo     p_ov_info = NULL;
static FnOvRead     p_ov_read = NULL;
static FnOvClear    p_ov_clear = NULL;

static void bind_sys_winmm_procs(HMODULE wm)
{
    if (!wm)
        return;
    g_sys_winmm = wm;
    if (!p_mciSendCommandA)
        p_mciSendCommandA = (FnMciSendCommandA)GetProcAddress(wm, "mciSendCommandA");
    if (!p_mciGetErrorStringA)
        p_mciGetErrorStringA = (FnMciGetErrorStringA)GetProcAddress(wm, "mciGetErrorStringA");
}

static BOOL ensure_vorbis_apis(void)
{
    if (g_vorbis_checked)
        return (p_ov_fopen && p_ov_info && p_ov_read && p_ov_clear);
    g_vorbis_checked = TRUE;

    char dll_path[MAX_PATH];
    if (g_exe_dir[0]) {
        _snprintf_s(dll_path, sizeof(dll_path), _TRUNCATE, "%s\\libvorbisfile-3.dll", g_exe_dir);
        g_vorbis_dll = LoadLibraryExA(dll_path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    }
    if (!g_vorbis_dll)
        g_vorbis_dll = LoadLibraryA("libvorbisfile-3.dll");
    if (!g_vorbis_dll)
        return FALSE;

    p_ov_fopen = (FnOvFopen)GetProcAddress(g_vorbis_dll, "ov_fopen");
    p_ov_info  = (FnOvInfo)GetProcAddress(g_vorbis_dll, "ov_info");
    p_ov_read  = (FnOvRead)GetProcAddress(g_vorbis_dll, "ov_read");
    p_ov_clear = (FnOvClear)GetProcAddress(g_vorbis_dll, "ov_clear");
    return (p_ov_fopen && p_ov_info && p_ov_read && p_ov_clear);
}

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

typedef struct {
    BOOL   is_ogg;
    HANDLE wav_fh;
    DWORD  wav_remaining;
    WORD   bits_per_sample;
    void  *ov_file;
    BOOL   eof;
} TrackSource;

static DWORD read_track_pcm(TrackSource *src, BYTE *dst, DWORD need)
{
    if (src->eof || need == 0)
        return 0;

    DWORD total = 0;
    if (!src->is_ogg) {
        DWORD to_read = (src->wav_remaining < need) ? src->wav_remaining : need;
        if (to_read > 0 && ReadFile(src->wav_fh, dst, to_read, &total, NULL) && total > 0)
            src->wav_remaining -= total;
        if (total == 0 || src->wav_remaining == 0)
            src->eof = TRUE;
    } else {
        int bitstream = 0;
        while (total < need) {
            long n = p_ov_read(src->ov_file, (char *)(dst + total), (int)(need - total), 0, 2, 1, &bitstream);
            if (n > 0) {
                total += (DWORD)n;
            } else if (n == 0) {
                src->eof = TRUE;
                break;
            } else if (n != -1) {
                src->eof = TRUE;
                break;
            }
        }
    }
    return total;
}

static BOOL write_ring_silence(IDirectSoundBuffer *dsb, DWORD offset, DWORD bytes, WORD bits_per_sample)
{
    void *p1 = NULL, *p2 = NULL;
    DWORD s1 = 0, s2 = 0;
    HRESULT hr = IDirectSoundBuffer_Lock(dsb, offset, bytes, &p1, &s1, &p2, &s2, 0);
    if (hr == DSERR_BUFFERLOST) {
        IDirectSoundBuffer_Restore(dsb);
        hr = IDirectSoundBuffer_Lock(dsb, offset, bytes, &p1, &s1, &p2, &s2, 0);
    }
    if (FAILED(hr))
        return FALSE;

    BYTE fill = (bits_per_sample == 8) ? 0x80 : 0x00;
    if (p1 && s1) FillMemory(p1, s1, fill);
    if (p2 && s2) FillMemory(p2, s2, fill);
    IDirectSoundBuffer_Unlock(dsb, p1, s1, p2, s2);
    return TRUE;
}

static DWORD write_ring_from_source(IDirectSoundBuffer *dsb, DWORD offset, DWORD bytes,
                                    TrackSource *src, BYTE *scratch, WORD bits_per_sample)
{
    void *p1 = NULL, *p2 = NULL;
    DWORD s1 = 0, s2 = 0;
    HRESULT hr = IDirectSoundBuffer_Lock(dsb, offset, bytes, &p1, &s1, &p2, &s2, 0);
    if (hr == DSERR_BUFFERLOST) {
        IDirectSoundBuffer_Restore(dsb);
        hr = IDirectSoundBuffer_Lock(dsb, offset, bytes, &p1, &s1, &p2, &s2, 0);
    }
    if (FAILED(hr))
        return 0;

    BYTE fill = (bits_per_sample == 8) ? 0x80 : 0x00;
    DWORD pcm_written = 0;

    if (p1 && s1) {
        DWORD got = read_track_pcm(src, scratch, s1);
        if (got > 0) {
            memcpy(p1, scratch, got);
            pcm_written += got;
        }
        if (got < s1)
            FillMemory((BYTE *)p1 + got, s1 - got, fill);
    }
    if (p2 && s2) {
        DWORD got = read_track_pcm(src, scratch, s2);
        if (got > 0) {
            memcpy(p2, scratch, got);
            pcm_written += got;
        }
        if (got < s2)
            FillMemory((BYTE *)p2 + got, s2 - got, fill);
    }

    IDirectSoundBuffer_Unlock(dsb, p1, s1, p2, s2);
    return pcm_written;
}

typedef struct {
    DWORD pid;
    HWND  hwnd;
} FindPidWinCtx;

static BOOL CALLBACK enum_pid_window_cb(HWND hwnd, LPARAM lp)
{
    FindPidWinCtx *ctx = (FindPidWinCtx *)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == ctx->pid && IsWindowVisible(hwnd)) {
        ctx->hwnd = hwnd;
        return FALSE;
    }
    return TRUE;
}

static HWND find_process_hwnd(HWND notify_hint)
{
    if (notify_hint && IsWindow(notify_hint))
        return notify_hint;
    FindPidWinCtx ctx = { GetCurrentProcessId(), NULL };
    EnumWindows(enum_pid_window_cb, (LPARAM)&ctx);
    return ctx.hwnd ? ctx.hwnd : GetDesktopWindow();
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

    HMODULE ole32 = GetModuleHandleA("ole32.dll");
    if (!ole32)
        ole32 = LoadLibraryA("ole32.dll");
    FnCoInitializeEx pCoInit = ole32 ? (FnCoInitializeEx)GetProcAddress(ole32, "CoInitializeEx") : NULL;
    FnCoUninitialize pCoUninit = ole32 ? (FnCoUninitialize)GetProcAddress(ole32, "CoUninitialize") : NULL;
    BOOL com_init = (pCoInit && SUCCEEDED(pCoInit(NULL, 0x0 /* COINIT_MULTITHREADED */)));

    TrackSource src;
    ZeroMemory(&src, sizeof(src));
    src.wav_fh = INVALID_HANDLE_VALUE;
    WAVEFORMATEX wfx = {0};

    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\music\\track%02d.wav", g_exe_dir, track);
    src.wav_fh = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (src.wav_fh != INVALID_HANDLE_VALUE) {
        if (!parse_wav_header(src.wav_fh, &wfx, &src.wav_remaining)) {
            CloseHandle(src.wav_fh);
            if (com_init && pCoUninit) pCoUninit();
            return 0;
        }
        src.bits_per_sample = wfx.wBitsPerSample;
    } else {
        _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\MUSIC\\Track%02d.ogg", g_exe_dir, track);
        if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES && ensure_vorbis_apis()) {
            src.ov_file = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, VORBIS_FILE_BUF_SIZE);
            if (src.ov_file) {
                char open_path[MAX_PATH];
                DWORD sp = GetShortPathNameA(path, open_path, MAX_PATH);
                if (sp == 0 || sp >= MAX_PATH)
                    _snprintf_s(open_path, sizeof(open_path), _TRUNCATE, "%s", path);

                if (p_ov_fopen(open_path, src.ov_file) == 0) {
                    const VorbisInfoMin *vi = p_ov_info(src.ov_file, -1);
                    if (vi && vi->channels >= 1 && vi->channels <= 2 && vi->rate > 0) {
                        src.is_ogg = TRUE;
                        src.bits_per_sample = 16;
                        wfx.wFormatTag      = WAVE_FORMAT_PCM;
                        wfx.nChannels       = (WORD)vi->channels;
                        wfx.nSamplesPerSec  = (DWORD)vi->rate;
                        wfx.wBitsPerSample  = 16;
                        wfx.nBlockAlign     = (WORD)(wfx.nChannels * 2);
                        wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;
                    } else {
                        p_ov_clear(src.ov_file);
                    }
                }
                if (!src.is_ogg) {
                    HeapFree(GetProcessHeap(), 0, src.ov_file);
                    src.ov_file = NULL;
                }
            }
        }
        if (!src.is_ogg) {
            WaitForSingleObject(g_stop_event, 2000);
            if (com_init && pCoUninit) pCoUninit();
            return 0;
        }
    }

    HMODULE ds_mod = GetModuleHandleA("DSOUND.dll");
    if (!ds_mod)
        ds_mod = LoadLibraryA("DSOUND.dll");
    FnRawDirectSoundCreate pDSC = ds_mod ? (FnRawDirectSoundCreate)GetProcAddress(ds_mod, "DirectSoundCreate") : NULL;
    IDirectSound *ds = NULL;
    if (!pDSC || FAILED(pDSC(NULL, &ds, NULL)) || !ds) {
        if (src.wav_fh != INVALID_HANDLE_VALUE) CloseHandle(src.wav_fh);
        if (src.ov_file) { p_ov_clear(src.ov_file); HeapFree(GetProcessHeap(), 0, src.ov_file); }
        WaitForSingleObject(g_stop_event, 2000);
        if (com_init && pCoUninit) pCoUninit();
        return 0;
    }

    IDirectSound_SetCooperativeLevel(ds, find_process_hwnd(notify), DSSCL_NORMAL);

    DWORD align = wfx.nBlockAlign ? wfx.nBlockAlign : 4;
    DWORD buf_bytes = (wfx.nAvgBytesPerSec / align) * align;
    if (buf_bytes < 65536)
        buf_bytes = (65536 / align) * align;

    DSBUFFERDESC desc;
    ZeroMemory(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DSBCAPS_GLOBALFOCUS | DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_CTRLVOLUME;
    desc.dwBufferBytes = buf_bytes;
    desc.lpwfxFormat = &wfx;

    IDirectSoundBuffer *dsb = NULL;
    if (FAILED(IDirectSound_CreateSoundBuffer(ds, &desc, &dsb, NULL)) || !dsb) {
        IDirectSound_Release(ds);
        if (src.wav_fh != INVALID_HANDLE_VALUE) CloseHandle(src.wav_fh);
        if (src.ov_file) { p_ov_clear(src.ov_file); HeapFree(GetProcessHeap(), 0, src.ov_file); }
        if (com_init && pCoUninit) pCoUninit();
        return 0;
    }

    BYTE *scratch = (BYTE *)HeapAlloc(GetProcessHeap(), 0, buf_bytes);
    if (!scratch) {
        IDirectSoundBuffer_Release(dsb);
        IDirectSound_Release(ds);
        if (src.wav_fh != INVALID_HANDLE_VALUE) CloseHandle(src.wav_fh);
        if (src.ov_file) { p_ov_clear(src.ov_file); HeapFree(GetProcessHeap(), 0, src.ov_file); }
        if (com_init && pCoUninit) pCoUninit();
        return 0;
    }

    LONG last_vol = audio_engine_get_music_volume_db();
    IDirectSoundBuffer_SetVolume(dsb, last_vol);

    DWORD written_pcm = write_ring_from_source(dsb, 0, buf_bytes, &src, scratch, wfx.wBitsPerSample);
    DWORD write_cursor = written_pcm % buf_bytes;
    ULONGLONG total_pcm_written = written_pcm;
    ULONGLONG total_played = 0;
    DWORD prev_play = 0;

    EnterCriticalSection(&g_cs);
    g_dsb = dsb;
    if (g_mode == MCI_MODE_PLAY)
        IDirectSoundBuffer_Play(dsb, 0, 0, DSBPLAY_LOOPING);
    LeaveCriticalSection(&g_cs);

    BOOL stopped = FALSE;
    for (;;) {
        if (WaitForSingleObject(g_stop_event, 20) == WAIT_OBJECT_0) {
            stopped = TRUE;
            break;
        }

        EnterCriticalSection(&g_cs);
        BOOL is_paused = (g_mode == MCI_MODE_PAUSE);
        LeaveCriticalSection(&g_cs);
        if (is_paused)
            continue;

        LONG cur_vol = audio_engine_get_music_volume_db();
        if (cur_vol != last_vol) {
            IDirectSoundBuffer_SetVolume(dsb, cur_vol);
            last_vol = cur_vol;
        }

        DWORD play_pos = 0, cur_write = 0;
        if (FAILED(IDirectSoundBuffer_GetCurrentPosition(dsb, &play_pos, &cur_write)))
            break;

        DWORD delta = (play_pos >= prev_play)
                      ? (play_pos - prev_play)
                      : ((buf_bytes - prev_play) + play_pos);
        prev_play = play_pos;
        total_played += delta;

        if (src.eof && total_played >= total_pcm_written)
            break;

        DWORD free_bytes = (play_pos >= write_cursor)
                           ? (play_pos - write_cursor)
                           : ((buf_bytes - write_cursor) + play_pos);
        if (free_bytes >= align) {
            free_bytes = (free_bytes / align) * align;
            if (!src.eof) {
                DWORD got = write_ring_from_source(dsb, write_cursor, free_bytes, &src, scratch, wfx.wBitsPerSample);
                total_pcm_written += got;
            } else {
                write_ring_silence(dsb, write_cursor, free_bytes, wfx.wBitsPerSample);
            }
            write_cursor = (write_cursor + free_bytes) % buf_bytes;
        }
    }

    EnterCriticalSection(&g_cs);
    BOOL should_notify = (!stopped && g_mode == MCI_MODE_PLAY);
    HWND notify_target = g_notify_hwnd;
    g_dsb = NULL;
    if (!stopped)
        g_mode = MCI_MODE_STOP;
    LeaveCriticalSection(&g_cs);

    IDirectSoundBuffer_Stop(dsb);
    IDirectSoundBuffer_Release(dsb);
    IDirectSound_Release(ds);
    HeapFree(GetProcessHeap(), 0, scratch);

    if (src.wav_fh != INVALID_HANDLE_VALUE)
        CloseHandle(src.wav_fh);
    if (src.ov_file) {
        p_ov_clear(src.ov_file);
        HeapFree(GetProcessHeap(), 0, src.ov_file);
    }

    if (com_init && pCoUninit)
        pCoUninit();

    if (should_notify && notify_target && IsWindow(notify_target))
        PostMessageA(notify_target, MM_MCINOTIFY, MCI_NOTIFY_SUCCESSFUL, VIRTUAL_CD_DEVICE_ID);
    return 0;
}

static void stop_playback_locked(void)
{
    HANDLE th = g_thread;
    g_thread = NULL;
    if (g_stop_event)
        SetEvent(g_stop_event);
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

void mci_cd_init(const char *exe_dir, HMODULE sys_winmm)
{
    if (!g_cs_ready) {
        InitializeCriticalSection(&g_cs);
        g_stop_event = CreateEventA(NULL, TRUE, FALSE, NULL);
        g_cs_ready = TRUE;
    }
    if (exe_dir && exe_dir[0])
        _snprintf_s(g_exe_dir, sizeof(g_exe_dir), _TRUNCATE, "%s", exe_dir);
    if (sys_winmm)
        bind_sys_winmm_procs(sys_winmm);
}

void mci_cd_set_sys_winmm(HMODULE sys_winmm)
{
    if (sys_winmm)
        bind_sys_winmm_procs(sys_winmm);
}

void mci_cd_set_passthrough(FnMciSendCommandA orig_send, FnMciGetErrorStringA orig_err)
{
    if (orig_send && orig_send != mci_cd_send_command_a)
        p_mciSendCommandA = orig_send;
    if (orig_err && orig_err != mci_cd_get_error_string_a)
        p_mciGetErrorStringA = orig_err;
}

void mci_cd_shutdown(void)
{
    if (!g_cs_ready)
        return;
    EnterCriticalSection(&g_cs);
    stop_playback_locked();
    LeaveCriticalSection(&g_cs);
    if (g_stop_event) {
        CloseHandle(g_stop_event);
        g_stop_event = NULL;
    }
    if (g_vorbis_dll) {
        FreeLibrary(g_vorbis_dll);
        g_vorbis_dll = NULL;
    }
    DeleteCriticalSection(&g_cs);
    g_cs_ready = FALSE;
}

BOOL WINAPI mci_cd_get_error_string_a(MCIERROR err, LPSTR buf, UINT len)
{
    if (p_mciGetErrorStringA)
        return p_mciGetErrorStringA(err, buf, len);
    if (buf && len)
        buf[0] = '\0';
    return TRUE;
}

MCIERROR WINAPI mci_cd_send_command_a(MCIDEVICEID id, UINT msg, DWORD_PTR flags, DWORD_PTR param)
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
            if (g_cs_ready) {
                EnterCriticalSection(&g_cs);
                stop_playback_locked();
                LeaveCriticalSection(&g_cs);
            }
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
            if (!(flags & MCI_FROM)) {
                EnterCriticalSection(&g_cs);
                if (g_mode == MCI_MODE_PAUSE && g_thread != NULL) {
                    g_notify_hwnd = notify;
                    g_mode = MCI_MODE_PLAY;
                    if (g_dsb != NULL)
                        IDirectSoundBuffer_Play(g_dsb, 0, 0, DSBPLAY_LOOPING);
                    LeaveCriticalSection(&g_cs);
                    return 0;
                }
                LeaveCriticalSection(&g_cs);
            }
            start_playback(track, notify);
            return 0;
        }

        case MCI_PAUSE:
            EnterCriticalSection(&g_cs);
            if (g_mode == MCI_MODE_PLAY) {
                if (g_dsb)
                    IDirectSoundBuffer_Stop(g_dsb);
                g_mode = MCI_MODE_PAUSE;
            }
            LeaveCriticalSection(&g_cs);
            return 0;

        case MCI_RESUME:
            EnterCriticalSection(&g_cs);
            if (g_dsb && g_mode == MCI_MODE_PAUSE) {
                IDirectSoundBuffer_Play(g_dsb, 0, 0, DSBPLAY_LOOPING);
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
