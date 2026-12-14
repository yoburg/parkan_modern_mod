#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "audio_engine.h"

typedef struct {
    int master;
    int pause_max;
    int music;
    int effects;
    int video;
} AudioConfig;

typedef struct WrappedDSB WrappedDSB;

typedef struct {
    const IDirectSoundVtbl *lpVtbl;
    LONG                    ref;
    IDirectSound           *real;
} WrappedDS;

struct WrappedDSB {
    const IDirectSoundBufferVtbl *lpVtbl;
    LONG                          ref;
    IDirectSoundBuffer           *real;
    int                           role;
    LONG                          game_vol;
    LONG                          applied_gen;
    WrappedDSB                   *prev;
    WrappedDSB                   *next;
};

static const GUID kIID_IUnknown = {
    0x00000000u, 0x0000u, 0x0000u,
    { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 }
};

static CRITICAL_SECTION g_audio_cs;
static BOOL             g_cs_init = FALSE;
static BOOL             g_cfg_loaded = FALSE;
static DWORD            g_role_tls = TLS_OUT_OF_INDEXES;
static char             g_ini_path[MAX_PATH] = "setting.ini";

static AudioConfig      g_cfg = { 100, 20, 100, 100, 100 };
static int              g_pause_master_cap = 100;
static volatile LONG    g_music_gain_q16 = 65536;
static volatile LONG    g_music_db = DSBVOLUME_MAX;
static LONG             g_sfx_db = DSBVOLUME_MAX;
static LONG             g_video_db = DSBVOLUME_MAX;
static LONG             g_vol_gen = 1;

static WrappedDSB      *g_dsb_head = NULL;

typedef HRESULT (WINAPI *FnDirectSoundCreate)(LPCGUID, LPDIRECTSOUND *, LPUNKNOWN);
static FnDirectSoundCreate real_DirectSoundCreate = NULL;

static const IDirectSoundVtbl       g_wrapped_ds_vtbl;
static const IDirectSoundBufferVtbl g_wrapped_dsb_vtbl;

static int normalize_pct(int v)
{
    if (v <= 0) return 0;
    if (v >= 100) return 100;
    return ((v + 2) / 5) * 5;
}

static LONG compute_music_q16(int master, int music)
{
    double f = ((double)master / 100.0) * ((double)music / 100.0);
    if (f <= 0.0)
        return 0;
    if (f >= 1.0)
        return 65536;
    LONG q = (LONG)(pow(f, 1.5) * 65536.0 + 0.5);
    if (q < 0) q = 0;
    if (q > 65536) q = 65536;
    return q;
}

static LONG compute_ds_db(int master, int ch)
{
    double f = ((double)master / 100.0) * ((double)ch / 100.0);
    if (f <= 0.0)
        return DSBVOLUME_MIN;
    if (f >= 1.0)
        return DSBVOLUME_MAX;
    LONG db = (LONG)(3000.0 * log10(f) - 0.5);
    if (db < DSBVOLUME_MIN) db = DSBVOLUME_MIN;
    if (db > DSBVOLUME_MAX) db = DSBVOLUME_MAX;
    return db;
}

static int effective_master_locked(void)
{
    return (g_cfg.master > g_pause_master_cap) ? g_pause_master_cap : g_cfg.master;
}

static void recompute_gains_locked(void)
{
    int eff_master = effective_master_locked();
    LONG music_q16 = compute_music_q16(eff_master, g_cfg.music);
    InterlockedExchange(&g_music_gain_q16, music_q16);
    InterlockedExchange(&g_music_db, compute_ds_db(eff_master, g_cfg.music));
    g_sfx_db = compute_ds_db(eff_master, g_cfg.effects);
    g_video_db = compute_ds_db(eff_master, g_cfg.video);
}

static void ensure_config_loaded(void)
{
    if (!g_cs_init)
        return;

    EnterCriticalSection(&g_audio_cs);
    if (!g_cfg_loaded) {
        g_cfg.master    = normalize_pct((int)GetPrivateProfileIntA("Audio", "Master",      100, g_ini_path));
        g_cfg.pause_max = normalize_pct((int)GetPrivateProfileIntA("Audio", "MasterPause",  20, g_ini_path));
        g_cfg.music     = normalize_pct((int)GetPrivateProfileIntA("Audio", "Music",       100, g_ini_path));
        g_cfg.effects   = normalize_pct((int)GetPrivateProfileIntA("Audio", "Effects",     100, g_ini_path));
        g_cfg.video     = normalize_pct((int)GetPrivateProfileIntA("Audio", "Video",       100, g_ini_path));
        recompute_gains_locked();
        g_cfg_loaded = TRUE;
    }
    LeaveCriticalSection(&g_audio_cs);
}

static LONG combine_db_locked(LONG game_vol, int role)
{
    LONG ch_db = (role == AUDIO_ROLE_VIDEO) ? g_video_db : g_sfx_db;
    if (ch_db <= DSBVOLUME_MIN)
        return DSBVOLUME_MIN;
    LONG v = game_vol + ch_db;
    if (v < DSBVOLUME_MIN) v = DSBVOLUME_MIN;
    if (v > DSBVOLUME_MAX) v = DSBVOLUME_MAX;
    return v;
}

static void link_dsb_locked(WrappedDSB *b)
{
    b->prev = NULL;
    b->next = g_dsb_head;
    if (g_dsb_head)
        g_dsb_head->prev = b;
    g_dsb_head = b;
}

static void unlink_dsb_locked(WrappedDSB *b)
{
    if (b->prev)
        b->prev->next = b->next;
    else if (g_dsb_head == b)
        g_dsb_head = b->next;

    if (b->next)
        b->next->prev = b->prev;

    b->prev = NULL;
    b->next = NULL;
}

static HRESULT wrap_dsb(IDirectSoundBuffer *real_buf, int role, LONG game_vol,
                        IDirectSoundBuffer **out_buf)
{
    WrappedDSB *w = (WrappedDSB *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(WrappedDSB));
    if (!w) {
        real_buf->lpVtbl->Release(real_buf);
        *out_buf = NULL;
        return E_OUTOFMEMORY;
    }
    w->lpVtbl = &g_wrapped_dsb_vtbl;
    w->ref = 1;
    w->real = real_buf;
    w->role = role;
    w->game_vol = game_vol;

    EnterCriticalSection(&g_audio_cs);
    w->applied_gen = g_vol_gen;
    link_dsb_locked(w);
    LONG target = combine_db_locked(w->game_vol, w->role);
    real_buf->lpVtbl->SetVolume(real_buf, target);
    LeaveCriticalSection(&g_audio_cs);

    *out_buf = (IDirectSoundBuffer *)w;
    return DS_OK;
}

/* --- WrappedDSB (IDirectSoundBuffer) --- */

static HRESULT STDMETHODCALLTYPE wdsb_QueryInterface(IDirectSoundBuffer *This, REFIID riid, LPVOID *ppvObj)
{
    WrappedDSB *self = (WrappedDSB *)This;
    if (!ppvObj)
        return E_POINTER;
    if (riid && (memcmp(riid, &kIID_IUnknown, sizeof(GUID)) == 0 ||
                 memcmp(riid, &IID_IDirectSoundBuffer, sizeof(GUID)) == 0)) {
        self->lpVtbl->AddRef(This);
        *ppvObj = self;
        return S_OK;
    }
    return self->real->lpVtbl->QueryInterface(self->real, riid, ppvObj);
}

static ULONG STDMETHODCALLTYPE wdsb_AddRef(IDirectSoundBuffer *This)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return (ULONG)InterlockedIncrement(&self->ref);
}

static ULONG STDMETHODCALLTYPE wdsb_Release(IDirectSoundBuffer *This)
{
    WrappedDSB *self = (WrappedDSB *)This;
    EnterCriticalSection(&g_audio_cs);
    LONG r = InterlockedDecrement(&self->ref);
    if (r == 0) {
        unlink_dsb_locked(self);
        IDirectSoundBuffer *real = self->real;
        self->real = NULL;
        LeaveCriticalSection(&g_audio_cs);
        if (real)
            real->lpVtbl->Release(real);
        HeapFree(GetProcessHeap(), 0, self);
        return 0;
    }
    LeaveCriticalSection(&g_audio_cs);
    return (ULONG)r;
}

static HRESULT STDMETHODCALLTYPE wdsb_GetCaps(IDirectSoundBuffer *This, LPDSBCAPS pDSBufferCaps)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return self->real->lpVtbl->GetCaps(self->real, pDSBufferCaps);
}

static HRESULT STDMETHODCALLTYPE wdsb_GetCurrentPosition(IDirectSoundBuffer *This, LPDWORD pdwPlay, LPDWORD pdwWrite)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return self->real->lpVtbl->GetCurrentPosition(self->real, pdwPlay, pdwWrite);
}

static HRESULT STDMETHODCALLTYPE wdsb_GetFormat(IDirectSoundBuffer *This, LPWAVEFORMATEX pwfx, DWORD dwSz, LPDWORD pdwWritten)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return self->real->lpVtbl->GetFormat(self->real, pwfx, dwSz, pdwWritten);
}

static HRESULT STDMETHODCALLTYPE wdsb_GetVolume(IDirectSoundBuffer *This, LPLONG plVolume)
{
    WrappedDSB *self = (WrappedDSB *)This;
    if (!plVolume)
        return DSERR_INVALIDPARAM;
    EnterCriticalSection(&g_audio_cs);
    *plVolume = self->game_vol;
    LeaveCriticalSection(&g_audio_cs);
    return DS_OK;
}

static HRESULT STDMETHODCALLTYPE wdsb_GetPan(IDirectSoundBuffer *This, LPLONG plPan)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return self->real->lpVtbl->GetPan(self->real, plPan);
}

static HRESULT STDMETHODCALLTYPE wdsb_GetFrequency(IDirectSoundBuffer *This, LPDWORD pdwFrequency)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return self->real->lpVtbl->GetFrequency(self->real, pdwFrequency);
}

static HRESULT STDMETHODCALLTYPE wdsb_GetStatus(IDirectSoundBuffer *This, LPDWORD pdwStatus)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return self->real->lpVtbl->GetStatus(self->real, pdwStatus);
}

static HRESULT STDMETHODCALLTYPE wdsb_Initialize(IDirectSoundBuffer *This, LPDIRECTSOUND pDS, LPCDSBUFFERDESC pcDesc)
{
    WrappedDSB *self = (WrappedDSB *)This;
    IDirectSound *real_ds = pDS;
    if (pDS && pDS->lpVtbl == &g_wrapped_ds_vtbl)
        real_ds = ((WrappedDS *)pDS)->real;
    return self->real->lpVtbl->Initialize(self->real, real_ds, pcDesc);
}

static HRESULT STDMETHODCALLTYPE wdsb_Lock(IDirectSoundBuffer *This, DWORD dwOffset, DWORD dwBytes,
                                            LPVOID *pp1, LPDWORD ps1, LPVOID *pp2, LPDWORD ps2, DWORD dwFlags)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return self->real->lpVtbl->Lock(self->real, dwOffset, dwBytes, pp1, ps1, pp2, ps2, dwFlags);
}

static HRESULT STDMETHODCALLTYPE wdsb_Play(IDirectSoundBuffer *This, DWORD dwRes1, DWORD dwPri, DWORD dwFlags)
{
    WrappedDSB *self = (WrappedDSB *)This;
    EnterCriticalSection(&g_audio_cs);
    if (self->applied_gen != g_vol_gen) {
        self->applied_gen = g_vol_gen;
        self->real->lpVtbl->SetVolume(self->real, combine_db_locked(self->game_vol, self->role));
    }
    LeaveCriticalSection(&g_audio_cs);
    return self->real->lpVtbl->Play(self->real, dwRes1, dwPri, dwFlags);
}

static HRESULT STDMETHODCALLTYPE wdsb_SetCurrentPosition(IDirectSoundBuffer *This, DWORD dwPos)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return self->real->lpVtbl->SetCurrentPosition(self->real, dwPos);
}

static HRESULT STDMETHODCALLTYPE wdsb_SetFormat(IDirectSoundBuffer *This, LPCWAVEFORMATEX pcfx)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return self->real->lpVtbl->SetFormat(self->real, pcfx);
}

static HRESULT STDMETHODCALLTYPE wdsb_SetVolume(IDirectSoundBuffer *This, LONG lVolume)
{
    WrappedDSB *self = (WrappedDSB *)This;
    EnterCriticalSection(&g_audio_cs);
    self->game_vol = lVolume;
    self->applied_gen = g_vol_gen;
    HRESULT hr = self->real->lpVtbl->SetVolume(self->real, combine_db_locked(lVolume, self->role));
    LeaveCriticalSection(&g_audio_cs);
    return hr;
}

static HRESULT STDMETHODCALLTYPE wdsb_SetPan(IDirectSoundBuffer *This, LONG lPan)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return self->real->lpVtbl->SetPan(self->real, lPan);
}

static HRESULT STDMETHODCALLTYPE wdsb_SetFrequency(IDirectSoundBuffer *This, DWORD dwFreq)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return self->real->lpVtbl->SetFrequency(self->real, dwFreq);
}

static HRESULT STDMETHODCALLTYPE wdsb_Stop(IDirectSoundBuffer *This)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return self->real->lpVtbl->Stop(self->real);
}

static HRESULT STDMETHODCALLTYPE wdsb_Unlock(IDirectSoundBuffer *This, LPVOID p1, DWORD s1, LPVOID p2, DWORD s2)
{
    WrappedDSB *self = (WrappedDSB *)This;
    return self->real->lpVtbl->Unlock(self->real, p1, s1, p2, s2);
}

static HRESULT STDMETHODCALLTYPE wdsb_Restore(IDirectSoundBuffer *This)
{
    WrappedDSB *self = (WrappedDSB *)This;
    HRESULT hr = self->real->lpVtbl->Restore(self->real);
    if (SUCCEEDED(hr)) {
        EnterCriticalSection(&g_audio_cs);
        self->applied_gen = g_vol_gen;
        self->real->lpVtbl->SetVolume(self->real, combine_db_locked(self->game_vol, self->role));
        LeaveCriticalSection(&g_audio_cs);
    }
    return hr;
}

static const IDirectSoundBufferVtbl g_wrapped_dsb_vtbl = {
    wdsb_QueryInterface,
    wdsb_AddRef,
    wdsb_Release,
    wdsb_GetCaps,
    wdsb_GetCurrentPosition,
    wdsb_GetFormat,
    wdsb_GetVolume,
    wdsb_GetPan,
    wdsb_GetFrequency,
    wdsb_GetStatus,
    wdsb_Initialize,
    wdsb_Lock,
    wdsb_Play,
    wdsb_SetCurrentPosition,
    wdsb_SetFormat,
    wdsb_SetVolume,
    wdsb_SetPan,
    wdsb_SetFrequency,
    wdsb_Stop,
    wdsb_Unlock,
    wdsb_Restore
};

/* --- WrappedDS (IDirectSound) --- */

static HRESULT STDMETHODCALLTYPE wds_QueryInterface(IDirectSound *This, REFIID riid, LPVOID *ppvObj)
{
    WrappedDS *self = (WrappedDS *)This;
    if (!ppvObj)
        return E_POINTER;
    if (riid && (memcmp(riid, &kIID_IUnknown, sizeof(GUID)) == 0 ||
                 memcmp(riid, &IID_IDirectSound, sizeof(GUID)) == 0)) {
        self->lpVtbl->AddRef(This);
        *ppvObj = self;
        return S_OK;
    }
    return self->real->lpVtbl->QueryInterface(self->real, riid, ppvObj);
}

static ULONG STDMETHODCALLTYPE wds_AddRef(IDirectSound *This)
{
    WrappedDS *self = (WrappedDS *)This;
    return (ULONG)InterlockedIncrement(&self->ref);
}

static ULONG STDMETHODCALLTYPE wds_Release(IDirectSound *This)
{
    WrappedDS *self = (WrappedDS *)This;
    LONG r = InterlockedDecrement(&self->ref);
    if (r == 0) {
        IDirectSound *real = self->real;
        self->real = NULL;
        if (real)
            real->lpVtbl->Release(real);
        HeapFree(GetProcessHeap(), 0, self);
        return 0;
    }
    return (ULONG)r;
}

static HRESULT STDMETHODCALLTYPE wds_CreateSoundBuffer(IDirectSound *This, LPCDSBUFFERDESC pcDSBufferDesc,
                                                       LPDIRECTSOUNDBUFFER *ppDSBuffer, LPUNKNOWN pUnkOuter)
{
    WrappedDS *self = (WrappedDS *)This;
    if (!ppDSBuffer)
        return DSERR_INVALIDPARAM;
    *ppDSBuffer = NULL;

    if (!pcDSBufferDesc || pcDSBufferDesc->dwSize < 20u)
        return self->real->lpVtbl->CreateSoundBuffer(self->real, pcDSBufferDesc, ppDSBuffer, pUnkOuter);

    DSBUFFERDESC desc_copy;
    ZeroMemory(&desc_copy, sizeof(desc_copy));
    DWORD copy_sz = pcDSBufferDesc->dwSize;
    if (copy_sz > sizeof(desc_copy))
        copy_sz = sizeof(desc_copy);
    memcpy(&desc_copy, pcDSBufferDesc, copy_sz);
    desc_copy.dwSize = copy_sz;

    if (desc_copy.dwFlags & DSBCAPS_PRIMARYBUFFER)
        return self->real->lpVtbl->CreateSoundBuffer(self->real, pcDSBufferDesc, ppDSBuffer, pUnkOuter);

    ensure_config_loaded();
    DWORD orig_flags = desc_copy.dwFlags;
    desc_copy.dwFlags = (orig_flags & ~DSBCAPS_STICKYFOCUS) | DSBCAPS_CTRLVOLUME | DSBCAPS_GLOBALFOCUS;

    IDirectSoundBuffer *real_buf = NULL;
    HRESULT hr = self->real->lpVtbl->CreateSoundBuffer(self->real, &desc_copy, &real_buf, pUnkOuter);
    if (FAILED(hr) || !real_buf) {
        desc_copy.dwFlags = orig_flags | DSBCAPS_CTRLVOLUME;
        hr = self->real->lpVtbl->CreateSoundBuffer(self->real, &desc_copy, &real_buf, pUnkOuter);
        if (FAILED(hr) || !real_buf)
            return hr;
    }

    int role = AUDIO_ROLE_SFX;
    if (g_role_tls != TLS_OUT_OF_INDEXES && TlsGetValue(g_role_tls) != NULL)
        role = AUDIO_ROLE_VIDEO;

    return wrap_dsb(real_buf, role, 0, ppDSBuffer);
}

static HRESULT STDMETHODCALLTYPE wds_GetCaps(IDirectSound *This, LPDSCAPS pDSCaps)
{
    WrappedDS *self = (WrappedDS *)This;
    return self->real->lpVtbl->GetCaps(self->real, pDSCaps);
}

static HRESULT STDMETHODCALLTYPE wds_DuplicateSoundBuffer(IDirectSound *This, LPDIRECTSOUNDBUFFER pOriginal,
                                                          LPDIRECTSOUNDBUFFER *ppDuplicate)
{
    WrappedDS *self = (WrappedDS *)This;
    if (!ppDuplicate)
        return DSERR_INVALIDPARAM;
    *ppDuplicate = NULL;

    IDirectSoundBuffer *real_orig = pOriginal;
    int role = AUDIO_ROLE_SFX;
    LONG game_vol = 0;

    if (pOriginal && pOriginal->lpVtbl == &g_wrapped_dsb_vtbl) {
        WrappedDSB *orig_w = (WrappedDSB *)pOriginal;
        real_orig = orig_w->real;
        role = orig_w->role;
        EnterCriticalSection(&g_audio_cs);
        game_vol = orig_w->game_vol;
        LeaveCriticalSection(&g_audio_cs);
    }

    IDirectSoundBuffer *real_dup = NULL;
    HRESULT hr = self->real->lpVtbl->DuplicateSoundBuffer(self->real, real_orig, &real_dup);
    if (FAILED(hr) || !real_dup)
        return hr;

    return wrap_dsb(real_dup, role, game_vol, ppDuplicate);
}

static HRESULT STDMETHODCALLTYPE wds_SetCooperativeLevel(IDirectSound *This, HWND hwnd, DWORD dwLevel)
{
    WrappedDS *self = (WrappedDS *)This;
    return self->real->lpVtbl->SetCooperativeLevel(self->real, hwnd, dwLevel);
}

static HRESULT STDMETHODCALLTYPE wds_Compact(IDirectSound *This)
{
    WrappedDS *self = (WrappedDS *)This;
    return self->real->lpVtbl->Compact(self->real);
}

static HRESULT STDMETHODCALLTYPE wds_GetSpeakerConfig(IDirectSound *This, LPDWORD pdwSpeakerConfig)
{
    WrappedDS *self = (WrappedDS *)This;
    return self->real->lpVtbl->GetSpeakerConfig(self->real, pdwSpeakerConfig);
}

static HRESULT STDMETHODCALLTYPE wds_SetSpeakerConfig(IDirectSound *This, DWORD dwSpeakerConfig)
{
    WrappedDS *self = (WrappedDS *)This;
    return self->real->lpVtbl->SetSpeakerConfig(self->real, dwSpeakerConfig);
}

static HRESULT STDMETHODCALLTYPE wds_Initialize(IDirectSound *This, LPCGUID pcGuidDevice)
{
    WrappedDS *self = (WrappedDS *)This;
    return self->real->lpVtbl->Initialize(self->real, pcGuidDevice);
}

static const IDirectSoundVtbl g_wrapped_ds_vtbl = {
    wds_QueryInterface,
    wds_AddRef,
    wds_Release,
    wds_CreateSoundBuffer,
    wds_GetCaps,
    wds_DuplicateSoundBuffer,
    wds_SetCooperativeLevel,
    wds_Compact,
    wds_GetSpeakerConfig,
    wds_SetSpeakerConfig,
    wds_Initialize
};

/* --- Перехват DirectSoundCreate по IAT --- */

static HRESULT WINAPI hook_DirectSoundCreate(LPCGUID pcGuidDevice, LPDIRECTSOUND *ppDS, LPUNKNOWN pUnkOuter);

void audio_engine_set_real_direct_sound_create(HRESULT (WINAPI *real_fn)(LPCGUID, LPDIRECTSOUND *, LPUNKNOWN))
{
    if (real_fn && real_fn != hook_DirectSoundCreate && real_fn != audio_engine_direct_sound_create)
        real_DirectSoundCreate = real_fn;
}

HRESULT WINAPI audio_engine_direct_sound_create(LPCGUID pcGuidDevice, LPDIRECTSOUND *ppDS, LPUNKNOWN pUnkOuter)
{
    if (!real_DirectSoundCreate) {
        HMODULE ds = GetModuleHandleA("DSOUND.dll");
        if (!ds)
            ds = LoadLibraryA("DSOUND.dll");
        if (ds)
            real_DirectSoundCreate = (FnDirectSoundCreate)GetProcAddress(ds, "DirectSoundCreate");
    }
    if (!real_DirectSoundCreate)
        return DSERR_GENERIC;
    if (!ppDS)
        return DSERR_INVALIDPARAM;

    ensure_config_loaded();

    IDirectSound *real_ds = NULL;
    HRESULT hr = real_DirectSoundCreate(pcGuidDevice, &real_ds, pUnkOuter);
    if (FAILED(hr) || !real_ds) {
        *ppDS = NULL;
        return hr;
    }

    WrappedDS *wds = (WrappedDS *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(WrappedDS));
    if (!wds) {
        real_ds->lpVtbl->Release(real_ds);
        *ppDS = NULL;
        return E_OUTOFMEMORY;
    }
    wds->lpVtbl = &g_wrapped_ds_vtbl;
    wds->ref = 1;
    wds->real = real_ds;
    *ppDS = (IDirectSound *)wds;
    return DS_OK;
}

static HRESULT WINAPI hook_DirectSoundCreate(LPCGUID pcGuidDevice, LPDIRECTSOUND *ppDS, LPUNKNOWN pUnkOuter)
{
    return audio_engine_direct_sound_create(pcGuidDevice, ppDS, pUnkOuter);
}

static void patch_dsound_iat(HMODULE mod)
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
        if (_stricmp(dll, "DSOUND.dll") != 0)
            continue;

        IMAGE_THUNK_DATA *iat = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk);
        IMAGE_THUNK_DATA *orig = imp->OriginalFirstThunk
                                 ? (IMAGE_THUNK_DATA *)(base + imp->OriginalFirstThunk)
                                 : iat;

        for (; iat->u1.Function; ++iat, ++orig) {
            BOOL match = FALSE;
            if (orig->u1.Ordinal & IMAGE_ORDINAL_FLAG) {
                if (IMAGE_ORDINAL(orig->u1.Ordinal) == 1u)
                    match = TRUE;
            } else {
                IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + orig->u1.AddressOfData);
                if (strcmp((const char *)ibn->Name, "DirectSoundCreate") == 0)
                    match = TRUE;
            }
            if (match) {
                if (!real_DirectSoundCreate && iat->u1.Function != (DWORD_PTR)hook_DirectSoundCreate)
                    real_DirectSoundCreate = (FnDirectSoundCreate)(DWORD_PTR)iat->u1.Function;

                DWORD old_prot = 0;
                if (VirtualProtect(&iat->u1.Function, sizeof(DWORD_PTR), PAGE_READWRITE, &old_prot)) {
                    iat->u1.Function = (DWORD_PTR)hook_DirectSoundCreate;
                    VirtualProtect(&iat->u1.Function, sizeof(DWORD_PTR), old_prot, &old_prot);
                }
            }
        }
    }
}

/* --- Публичные и внутренние функции аудиоподсистемы --- */

void audio_engine_init(const char *exe_dir)
{
    if (g_cs_init)
        return;
    InitializeCriticalSection(&g_audio_cs);
    g_cs_init = TRUE;
    g_role_tls = TlsAlloc();

    if (exe_dir && exe_dir[0])
        _snprintf_s(g_ini_path, sizeof(g_ini_path), _TRUNCATE, "%s\\setting.ini", exe_dir);

    patch_dsound_iat(GetModuleHandleA(NULL));
    patch_dsound_iat(GetModuleHandleA("walk3d.dll"));
}

void audio_engine_shutdown(void)
{
    if (!g_cs_init)
        return;
    if (g_role_tls != TLS_OUT_OF_INDEXES) {
        TlsFree(g_role_tls);
        g_role_tls = TLS_OUT_OF_INDEXES;
    }
    DeleteCriticalSection(&g_audio_cs);
    g_cs_init = FALSE;
}

LONG audio_engine_get_music_gain_q16(void)
{
    ensure_config_loaded();
    return InterlockedCompareExchange(&g_music_gain_q16, 0, 0);
}

LONG audio_engine_get_music_volume_db(void)
{
    ensure_config_loaded();
    return InterlockedCompareExchange(&g_music_db, 0, 0);
}

void audio_engine_get_config(int *master, int *music, int *effects, int *video)
{
    ensure_config_loaded();
    if (!g_cs_init) {
        if (master)  *master  = 100;
        if (music)   *music   = 100;
        if (effects) *effects = 100;
        if (video)   *video   = 100;
        return;
    }

    EnterCriticalSection(&g_audio_cs);
    if (master)  *master  = g_cfg.master;
    if (music)   *music   = g_cfg.music;
    if (effects) *effects = g_cfg.effects;
    if (video)   *video   = g_cfg.video;
    LeaveCriticalSection(&g_audio_cs);
}

static void apply_dsb_volumes_locked(void)
{
    g_vol_gen++;
    recompute_gains_locked();

    for (WrappedDSB *b = g_dsb_head; b; b = b->next) {
        if (b->real) {
            b->applied_gen = g_vol_gen;
            b->real->lpVtbl->SetVolume(b->real, combine_db_locked(b->game_vol, b->role));
        }
    }
}

void audio_engine_set_config(int master, int music, int effects, int video)
{
    ensure_config_loaded();
    if (!g_cs_init)
        return;

    AudioConfig next;
    EnterCriticalSection(&g_audio_cs);
    next.master    = normalize_pct(master);
    next.pause_max = g_cfg.pause_max;
    next.music     = normalize_pct(music);
    next.effects   = normalize_pct(effects);
    next.video     = normalize_pct(video);
    g_cfg = next;
    g_cfg_loaded = TRUE;
    apply_dsb_volumes_locked();
    LeaveCriticalSection(&g_audio_cs);

    char buf[16];
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", next.master);
    WritePrivateProfileStringA("Audio", "Master", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", next.music);
    WritePrivateProfileStringA("Audio", "Music", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", next.effects);
    WritePrivateProfileStringA("Audio", "Effects", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", next.video);
    WritePrivateProfileStringA("Audio", "Video", buf, g_ini_path);
}

int audio_engine_get_pause_max(void)
{
    ensure_config_loaded();
    if (!g_cs_init)
        return 20;

    EnterCriticalSection(&g_audio_cs);
    int v = g_cfg.pause_max;
    LeaveCriticalSection(&g_audio_cs);
    return v;
}

void audio_engine_set_pause_max(int max_master_pct)
{
    ensure_config_loaded();
    if (!g_cs_init)
        return;

    int v = normalize_pct(max_master_pct);
    EnterCriticalSection(&g_audio_cs);
    g_cfg.pause_max = v;
    g_cfg_loaded = TRUE;
    LeaveCriticalSection(&g_audio_cs);

    char buf[16];
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", v);
    WritePrivateProfileStringA("Audio", "MasterPause", buf, g_ini_path);
}

void audio_engine_set_pause_cap(int max_master_pct)
{
    ensure_config_loaded();
    if (!g_cs_init)
        return;

    int cap = max_master_pct;
    if (cap < 0) cap = 0;
    if (cap > 100) cap = 100;

    EnterCriticalSection(&g_audio_cs);
    if (g_pause_master_cap != cap) {
        g_pause_master_cap = cap;
        apply_dsb_volumes_locked();
    }
    LeaveCriticalSection(&g_audio_cs);
}

int audio_engine_get_effective_master(void)
{
    ensure_config_loaded();
    if (!g_cs_init)
        return 100;

    EnterCriticalSection(&g_audio_cs);
    int eff = effective_master_locked();
    LeaveCriticalSection(&g_audio_cs);
    return eff;
}

void audio_engine_set_create_role(int role)
{
    if (g_role_tls != TLS_OUT_OF_INDEXES)
        TlsSetValue(g_role_tls, (LPVOID)(INT_PTR)(role == AUDIO_ROLE_VIDEO ? 1 : 0));
}

LONG audio_engine_get_video_volume_db(void)
{
    ensure_config_loaded();
    if (!g_cs_init)
        return DSBVOLUME_MAX;

    EnterCriticalSection(&g_audio_cs);
    LONG db = g_video_db;
    LeaveCriticalSection(&g_audio_cs);
    return db;
}
