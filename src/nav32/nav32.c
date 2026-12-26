#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "iv32.h"
#include "iv41.h"
#include "rle8.h"

#define NAV_MAGIC        0x6976614Eu /* 'Navi' */
#define FOURCC_IV32      0x32335649u /* 'IV32' */
#define FOURCC_iv32      0x32337669u /* 'iv32' */
#define FOURCC_IV41      0x31345649u /* 'IV41' */
#define FOURCC_iv41      0x31347669u /* 'iv41' */
#define FOURCC_mrle      0x656C726Du /* 'mrle' */

#define CHUNK_FLAG_AUDIO 0x02u
#define CHUNK_FLAG_KEY   0x04u

#pragma pack(push, 1)
typedef struct {
    uint32_t         magic;
    uint32_t         nframes;
    uint32_t         aud_bytes_per_frame;
    uint32_t         total_audio_bytes;
    uint32_t         vframes;
    uint32_t         codec_tag;
    uint32_t         data_start;
    BITMAPINFOHEADER bmi;
    uint32_t         frame_ms;
    uint32_t         num_chunks;
    uint32_t         preload_chunks;
    WAVEFORMATEX     wfx;
    uint16_t         wfx_pad;
} NavFileHeader;

typedef struct {
    uint32_t a_off;
    uint32_t v_off;
    uint32_t flags;
    uint32_t v_sz;
    uint32_t a_sz;
} NavChunkRecord;
#pragma pack(pop)

_Static_assert(sizeof(NavFileHeader) == 0x64, "NavFileHeader size mismatch");
_Static_assert(sizeof(NavChunkRecord) == 20, "NavChunkRecord size mismatch");

typedef int (__cdecl *NavAbortCallback)(void);

typedef struct NavVideo NavVideo;

typedef struct {
    int  (__stdcall *Open)(NavVideo *self, HWND hwnd, const char *filename);
    void (__stdcall *Close)(NavVideo *self);
    void (__stdcall *Release)(NavVideo *self);
    int  (__stdcall *Play)(NavVideo *self, NavAbortCallback abort_cb, DWORD unused);
    int  (__stdcall *GetRect)(NavVideo *self, RECT *rc);
    int  (__stdcall *IsOpen)(NavVideo *self);
    int  (__stdcall *GetFrameCount)(NavVideo *self);
    int  (__stdcall *GetCurFrame)(NavVideo *self);
    void (__stdcall *SetOffset)(NavVideo *self, int dx, int dy);
    int  (__stdcall *PtInVideo)(NavVideo *self, int px, int py);
} NavVideoVtbl;

struct NavVideo {
    const NavVideoVtbl   *lpVtbl;
    IDirectSound         *lpDS;
    HWND                  hwnd;
    HANDLE                hFile;
    HANDLE                hMap;
    const uint8_t        *view;
    uint32_t              file_size;
    const NavFileHeader  *hdr;
    const NavChunkRecord *chunks;
    int                   width;
    int                   height;
    int                   x;
    int                   y;
    int                   is_open;
    int                   cur_frame;
    int                   is_iv32;
    int                   is_iv41;
    int                   is_rle8;
    uint32_t              palette_bgra[256];
    uint8_t              *idx_buf;
    uint32_t             *frame_bgra;
    Iv32Decoder          *iv32;
    Iv41Decoder          *iv41;
};

/* --- Вспомогательный вывод кадра --- */

static void blit_frame_to_hwnd(const NavVideo *self)
{
    if (!self->hwnd || !self->frame_bgra || !IsWindow(self->hwnd))
        return;

    typedef BOOL (WINAPI *FnGetViewport)(HWND, RECT *);
    typedef BOOL (WINAPI *FnPresentNavFrame)(HWND, const uint32_t *, int, int, int, int);
    static FnGetViewport s_get_vp = NULL;
    static FnPresentNavFrame s_present_nav = NULL;
    static int s_checked_dd = 0;
    if (!s_checked_dd) {
        HMODULE dd = GetModuleHandleA("ddraw.dll");
        if (dd) {
            s_get_vp = (FnGetViewport)GetProcAddress(dd, "ParkanGetViewportRect");
            s_present_nav = (FnPresentNavFrame)GetProcAddress(dd, "ParkanPresentNavFrame");
            s_checked_dd = 1;
        }
    }

    if (s_present_nav &&
        s_present_nav(self->hwnd, self->frame_bgra,
                      self->width, self->height, self->x, self->y))
        return;

    HDC hdc = GetDC(self->hwnd);
    if (!hdc)
        return;

    RECT client_rc = { 0, 0, 640, 480 };
    GetClientRect(self->hwnd, &client_rc);

    RECT vp = client_rc;
    if (s_get_vp)
        s_get_vp(self->hwnd, &vp);

    int vp_x = vp.left;
    int vp_y = vp.top;
    int vp_w = vp.right - vp.left;
    int vp_h = vp.bottom - vp.top;
    if (vp_w <= 0) { vp_x = 0; vp_w = 640; }
    if (vp_h <= 0) { vp_y = 0; vp_h = 480; }

    if (self->x == 0 && self->y == 0 && self->width == 640 && self->height == 480) {
        if (vp_x > 0)
            PatBlt(hdc, 0, 0, vp_x, client_rc.bottom, BLACKNESS);
        if (vp.right < client_rc.right)
            PatBlt(hdc, vp.right, 0, client_rc.right - vp.right, client_rc.bottom, BLACKNESS);
        if (vp_y > 0)
            PatBlt(hdc, vp_x, 0, vp_w, vp_y, BLACKNESS);
        if (vp.bottom < client_rc.bottom)
            PatBlt(hdc, vp_x, vp.bottom, vp_w, client_rc.bottom - vp.bottom, BLACKNESS);
    }

    int dst_x = vp_x + MulDiv(self->x, vp_w, 640);
    int dst_y = vp_y + MulDiv(self->y, vp_h, 480);
    int dst_w = MulDiv(self->width, vp_w, 640);
    int dst_h = MulDiv(self->height, vp_h, 480);
    if (dst_w != self->width || dst_h != self->height)
        SetStretchBltMode(hdc, COLORONCOLOR);

    BITMAPINFO bmi;
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = self->width;
    bmi.bmiHeader.biHeight      = -self->height; /* top-down 32bpp BGRA */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    StretchDIBits(hdc,
                  dst_x, dst_y, dst_w, dst_h,
                  0, 0, self->width, self->height,
                  self->frame_bgra, &bmi, DIB_RGB_COLORS, SRCCOPY);
    GdiFlush();
    ReleaseDC(self->hwnd, hdc);
}

/* --- Декодирование одного видеочанка --- */

static int decode_chunk_video(NavVideo *self, uint32_t frame_idx)
{
    if (frame_idx >= self->hdr->num_chunks)
        return 0;

    const NavChunkRecord *rec = &self->chunks[frame_idx];
    if (rec->v_sz == 0)
        return 0;
    if ((uint64_t)rec->v_off + rec->v_sz > self->file_size)
        return -1;

    const uint8_t *vdata = self->view + rec->v_off;

    if (self->is_iv32) {
        int ow = 0, oh = 0;
        int r = iv32_decode_frame(self->iv32, vdata, rec->v_sz,
                                  self->frame_bgra, self->width, &ow, &oh);
        return (r < 0) ? -1 : 0;
    }

    if (self->is_iv41) {
        int ow = 0, oh = 0;
        int r = iv41_decode_frame(self->iv41, vdata, rec->v_sz,
                                  self->frame_bgra, self->width, &ow, &oh);
        return (r < 0) ? -1 : 0;
    }

    if (self->is_rle8) {
        int r = rle8_decode_frame(vdata, rec->v_sz,
                                  self->width, self->height,
                                  self->palette_bgra,
                                  self->idx_buf,
                                  self->frame_bgra,
                                  self->width);
        return (r < 0) ? -1 : 0;
    }

    /* Простейший запасной вариант BI_RGB 8bpp (bottom-up) */
    if (self->hdr->bmi.biCompression == BI_RGB && self->hdr->bmi.biBitCount == 8) {
        int stride = (self->width + 3) & ~3;
        if ((uint64_t)stride * (uint64_t)self->height <= rec->v_sz) {
            for (int y = 0; y < self->height; ++y) {
                const uint8_t *src = vdata + (self->height - 1 - y) * stride;
                uint32_t *dst = self->frame_bgra + y * self->width;
                for (int x = 0; x < self->width; ++x)
                    dst[x] = self->palette_bgra[src[x]];
            }
        }
    }

    return 0;
}

/* --- DirectSound кольцевой аудиобуфер --- */

typedef struct {
    IDirectSoundBuffer *buf;
    DWORD               buf_bytes;
    DWORD               write_pos;
    DWORD               last_play_cur;
    uint64_t            total_played;
    uint64_t            total_written;
    uint32_t            next_audio_chunk;
    DWORD               last_progress_tick;
} NavAudioRing;

static HRESULT lock_and_write(IDirectSoundBuffer *buf, DWORD offset,
                              const void *src, DWORD len)
{
    void *p1 = NULL, *p2 = NULL;
    DWORD s1 = 0, s2 = 0;
    HRESULT hr = IDirectSoundBuffer_Lock(buf, offset, len, &p1, &s1, &p2, &s2, 0);
    if (hr == DSERR_BUFFERLOST) {
        IDirectSoundBuffer_Restore(buf);
        hr = IDirectSoundBuffer_Lock(buf, offset, len, &p1, &s1, &p2, &s2, 0);
    }
    if (FAILED(hr))
        return hr;

    if (src) {
        const uint8_t *b = (const uint8_t *)src;
        if (p1 && s1 > 0) memcpy(p1, b, s1);
        if (p2 && s2 > 0) memcpy(p2, b + s1, s2);
    } else {
        if (p1 && s1 > 0) ZeroMemory(p1, s1);
        if (p2 && s2 > 0) ZeroMemory(p2, s2);
    }

    IDirectSoundBuffer_Unlock(buf, p1, s1, p2, s2);
    return DS_OK;
}

static void feed_audio_chunk(const NavVideo *self, NavAudioRing *ring)
{
    if (!ring->buf || self->hdr->aud_bytes_per_frame == 0)
        return;

    DWORD chunk_len = self->hdr->aud_bytes_per_frame;
    const void *src = NULL;

    if (ring->next_audio_chunk < self->hdr->num_chunks) {
        const NavChunkRecord *rec = &self->chunks[ring->next_audio_chunk];
        if ((rec->flags & CHUNK_FLAG_AUDIO) && rec->a_sz > 0 &&
            (uint64_t)rec->a_off + rec->a_sz <= self->file_size) {
            src = self->view + rec->a_off;
            chunk_len = rec->a_sz;
        }
        ring->next_audio_chunk++;
    }

    if (chunk_len > ring->buf_bytes)
        chunk_len = ring->buf_bytes;

    if (SUCCEEDED(lock_and_write(ring->buf, ring->write_pos, src, chunk_len))) {
        ring->write_pos = (ring->write_pos + chunk_len) % ring->buf_bytes;
        ring->total_written += chunk_len;
    }
}

static void audio_ring_init(const NavVideo *self, NavAudioRing *ring)
{
    ZeroMemory(ring, sizeof(*ring));
    const NavFileHeader *hdr = self->hdr;

    if (!self->lpDS || hdr->total_audio_bytes == 0 ||
        hdr->aud_bytes_per_frame == 0 || hdr->num_chunks == 0)
        return;

    uint32_t preload = hdr->preload_chunks ? hdr->preload_chunks : 40u;
    if (preload < 4u)
        preload = 4u;

    DWORD buf_bytes = (preload + 8u) * hdr->aud_bytes_per_frame;
    if (buf_bytes < hdr->aud_bytes_per_frame * 8u)
        buf_bytes = hdr->aud_bytes_per_frame * 8u;

    WAVEFORMATEX wfx = hdr->wfx;
    wfx.cbSize = 0;

    DSBUFFERDESC desc;
    ZeroMemory(&desc, sizeof(desc));
    desc.dwSize        = sizeof(desc);
    desc.dwFlags       = DSBCAPS_GLOBALFOCUS | DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_CTRLVOLUME;
    desc.dwBufferBytes = buf_bytes;
    desc.lpwfxFormat   = &wfx;

    typedef void (WINAPI *FnSetRole)(int);
    typedef LONG (WINAPI *FnGetVideoDb)(void);
    HMODULE wm = GetModuleHandleA("winmm.dll");
    FnSetRole set_role = wm ? (FnSetRole)GetProcAddress(wm, "ParkanAudioSetCreateRole") : NULL;
    FnGetVideoDb get_video_db = (!set_role && wm) ? (FnGetVideoDb)GetProcAddress(wm, "ParkanAudioGetVideoVolumeDb") : NULL;
    if (!set_role && !get_video_db) {
        HMODULE dd = GetModuleHandleA("ddraw.dll");
        if (dd) {
            set_role = (FnSetRole)GetProcAddress(dd, "ParkanAudioSetCreateRole");
            if (!set_role)
                get_video_db = (FnGetVideoDb)GetProcAddress(dd, "ParkanAudioGetVideoVolumeDb");
        }
    }

    if (set_role)
        set_role(1);
    IDirectSoundBuffer *dsb = NULL;
    HRESULT create_hr = IDirectSound_CreateSoundBuffer(self->lpDS, &desc, &dsb, NULL);
    if (set_role)
        set_role(0);
    if (FAILED(create_hr) || !dsb)
        return;

    if (get_video_db)
        IDirectSoundBuffer_SetVolume(dsb, get_video_db());

    ring->buf       = dsb;
    ring->buf_bytes = buf_bytes;

    lock_and_write(dsb, 0, NULL, buf_bytes);

    uint32_t init_chunks = preload;
    if (init_chunks > hdr->num_chunks)
        init_chunks = hdr->num_chunks;
    for (uint32_t i = 0; i < init_chunks; ++i)
        feed_audio_chunk(self, ring);

    IDirectSoundBuffer_SetCurrentPosition(dsb, 0);
    if (FAILED(IDirectSoundBuffer_Play(dsb, 0, 0, DSBPLAY_LOOPING))) {
        IDirectSoundBuffer_Release(dsb);
        ZeroMemory(ring, sizeof(*ring));
        return;
    }

    ring->last_progress_tick = timeGetTime();
}

static void audio_ring_close(NavAudioRing *ring)
{
    if (ring->buf) {
        IDirectSoundBuffer_Stop(ring->buf);
        IDirectSoundBuffer_Release(ring->buf);
        ring->buf = NULL;
    }
}

/* --- Проверка клавиши ESC, если abort_cb == NULL --- */

static int default_esc_poll(HWND hwnd)
{
    MSG msg;
    while (PeekMessageA(&msg, hwnd, 0x0100u, 0x0108u, PM_REMOVE)) {
        if (msg.message == WM_KEYUP && msg.wParam == VK_ESCAPE)
            return 1;
    }
    return 0;
}

static int pump_non_input_messages(const NavVideo *self)
{
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0x00FFu, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            PostQuitMessage((int)msg.wParam);
            return 1;
        }
        if (msg.message == WM_PAINT) {
            ValidateRect(msg.hwnd, NULL);
            if (msg.hwnd == self->hwnd)
                blit_frame_to_hwnd(self);
        } else {
            DispatchMessageA(&msg);
        }
    }
    /* Сбрасываем счётчик зависания окна DWM и обрабатываем межпоточные SendMessage */
    PeekMessageA(&msg, NULL, 0, 0, PM_NOREMOVE);
    return 0;
}

/* --- Методы VTable NavVideo --- */

static void __stdcall nav_close(NavVideo *self)
{
    if (!self)
        return;

    if (self->iv32) {
        iv32_destroy(self->iv32);
        self->iv32 = NULL;
    }
    if (self->iv41) {
        iv41_destroy(self->iv41);
        self->iv41 = NULL;
    }
    free(self->frame_bgra);
    self->frame_bgra = NULL;
    free(self->idx_buf);
    self->idx_buf = NULL;

    if (self->view) {
        UnmapViewOfFile(self->view);
        self->view = NULL;
    }
    if (self->hMap) {
        CloseHandle(self->hMap);
        self->hMap = NULL;
    }
    if (self->hFile && self->hFile != INVALID_HANDLE_VALUE) {
        CloseHandle(self->hFile);
        self->hFile = NULL;
    }

    self->hdr       = NULL;
    self->chunks    = NULL;
    self->hwnd      = NULL;
    self->file_size = 0;
    self->width     = 0;
    self->height    = 0;
    self->is_open   = 0;
    self->cur_frame = 0;
    self->is_iv32   = 0;
    self->is_iv41   = 0;
    self->is_rle8   = 0;
}

static int __stdcall nav_open(NavVideo *self, HWND hwnd, const char *filename)
{
    if (!self || !filename)
        return 1;

    nav_close(self);
    self->x = 0;
    self->y = 0;

    HANDLE hFile = CreateFileA(filename, GENERIC_READ, FILE_SHARE_READ, NULL,
                               OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
        return 1;

    DWORD fsize_hi = 0;
    DWORD fsize = GetFileSize(hFile, &fsize_hi);
    if (fsize == INVALID_FILE_SIZE || fsize_hi != 0 || fsize < sizeof(NavFileHeader)) {
        CloseHandle(hFile);
        return 1;
    }

    HANDLE hMap = CreateFileMappingA(hFile, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!hMap) {
        CloseHandle(hFile);
        return 2;
    }

    const uint8_t *view = (const uint8_t *)MapViewOfFile(hMap, FILE_MAP_READ, 0, 0, 0);
    if (!view) {
        CloseHandle(hMap);
        CloseHandle(hFile);
        return 3;
    }

    const NavFileHeader *hdr = (const NavFileHeader *)view;
    if (hdr->magic != NAV_MAGIC ||
        hdr->bmi.biWidth <= 0 || hdr->bmi.biWidth > 2048 ||
        hdr->bmi.biHeight <= 0 || hdr->bmi.biHeight > 2048) {
        UnmapViewOfFile(view);
        CloseHandle(hMap);
        CloseHandle(hFile);
        return 4;
    }

    size_t pal_bytes = 0;
    if (hdr->bmi.biBitCount == 8) {
        uint32_t ncolors = hdr->bmi.biClrUsed ? hdr->bmi.biClrUsed : 256u;
        if (ncolors > 256u)
            ncolors = 256u;
        pal_bytes = (size_t)ncolors * 4u;
    }

    uint64_t chunks_end = (uint64_t)sizeof(NavFileHeader) + pal_bytes +
                          (uint64_t)hdr->num_chunks * sizeof(NavChunkRecord);
    if (chunks_end > fsize) {
        UnmapViewOfFile(view);
        CloseHandle(hMap);
        CloseHandle(hFile);
        return 4;
    }

    self->hFile     = hFile;
    self->hMap      = hMap;
    self->view      = view;
    self->file_size = fsize;
    self->hdr       = hdr;
    self->hwnd      = hwnd;
    self->width     = hdr->bmi.biWidth;
    self->height    = hdr->bmi.biHeight;

    if (pal_bytes > 0) {
        const uint32_t *raw_pal = (const uint32_t *)(view + sizeof(NavFileHeader));
        size_t ncolors = pal_bytes / 4u;
        ZeroMemory(self->palette_bgra, sizeof(self->palette_bgra));
        for (size_t i = 0; i < ncolors; ++i)
            self->palette_bgra[i] = raw_pal[i] | 0xFF000000u;
    }

    self->chunks = (const NavChunkRecord *)(view + sizeof(NavFileHeader) + pal_bytes);

    size_t npixels = (size_t)self->width * (size_t)self->height;
    self->frame_bgra = (uint32_t *)calloc(npixels, sizeof(uint32_t));
    if (!self->frame_bgra) {
        nav_close(self);
        return 5;
    }

    uint32_t tag = hdr->codec_tag;
    uint32_t comp = hdr->bmi.biCompression;
    if (tag == FOURCC_iv32 || tag == FOURCC_IV32 ||
        comp == FOURCC_IV32 || comp == FOURCC_iv32) {
        self->is_iv32 = 1;
        self->iv32 = iv32_create();
        if (!self->iv32) {
            nav_close(self);
            return 5;
        }
    } else if (tag == FOURCC_iv41 || tag == FOURCC_IV41 ||
               comp == FOURCC_IV41 || comp == FOURCC_iv41) {
        self->is_iv41 = 1;
        self->iv41 = iv41_create();
        if (!self->iv41) {
            nav_close(self);
            return 5;
        }
    } else if (comp == BI_RLE8 || tag == FOURCC_mrle) {
        self->is_rle8 = 1;
        self->idx_buf = (uint8_t *)calloc(npixels, 1);
        if (!self->idx_buf) {
            nav_close(self);
            return 5;
        }
    }

    self->is_open   = 1;
    self->cur_frame = 0;
    return 0;
}

static void __stdcall nav_release(NavVideo *self)
{
    if (!self)
        return;
    nav_close(self);
    free(self);
}

static int __stdcall nav_play(NavVideo *self, NavAbortCallback abort_cb, DWORD unused)
{
    (void)unused;
    if (!self || !self->is_open || !self->hdr)
        return 0;

    const NavFileHeader *hdr = self->hdr;
    uint32_t total_frames = hdr->vframes;
    if (total_frames > hdr->num_chunks)
        total_frames = hdr->num_chunks;
    if (total_frames == 0)
        return 0;

    /*
     * Windows AppCompat (sysmain.sdb SingleProcAffinity) сажает PARKAN.EXE на одно ядро CPU 0,
     * из-за чего поток микшера DirectSound/WASAPI и главный поток nav_play периодически
     * голодают одновременно (фризы звука и видео на 300-500 мс). На время проигрывания ролика
     * временно разрешаем все доступные ядра и включаем 1-мс разрешение таймера, затем возвращаем.
     */
    DWORD_PTR saved_aff = 0, sys_aff = 0;
    BOOL changed_aff = FALSE;
    if (GetProcessAffinityMask(GetCurrentProcess(), &saved_aff, &sys_aff) &&
        sys_aff != 0 && saved_aff != sys_aff) {
        if (SetProcessAffinityMask(GetCurrentProcess(), sys_aff))
            changed_aff = TRUE;
    }
    BOOL timer_hi = (timeBeginPeriod(1) == TIMERR_NOERROR);

    NavAudioRing audio;
    audio_ring_init(self, &audio);

    DWORD frame_ms = hdr->frame_ms ? hdr->frame_ms : 100u;
    DWORD preload = hdr->preload_chunks ? hdr->preload_chunks : 40u;
    DWORD start_ms = timeGetTime();
    int use_timer = (audio.buf == NULL);

    /* Декодируем и сразу рисуем кадр 0 */
    if (decode_chunk_video(self, 0) == 0)
        blit_frame_to_hwnd(self);
    self->cur_frame = 1;

    int aborted = 0;
    while ((uint32_t)self->cur_frame < total_frames) {
        if (abort_cb ? (abort_cb() != 0) : default_esc_poll(self->hwnd)) {
            aborted = 1;
            break;
        }
        if (pump_non_input_messages(self)) {
            aborted = 1;
            break;
        }

        uint32_t target_frame;
        if (!use_timer && audio.buf) {
            DWORD play_cur = 0;
            if (SUCCEEDED(IDirectSoundBuffer_GetCurrentPosition(audio.buf, &play_cur, NULL))) {
                DWORD delta = (play_cur >= audio.last_play_cur)
                    ? (play_cur - audio.last_play_cur)
                    : (audio.buf_bytes - audio.last_play_cur + play_cur);

                if (delta > 0 && delta < audio.buf_bytes / 2u) {
                    audio.total_played += delta;
                    audio.last_play_cur = play_cur;
                    audio.last_progress_tick = timeGetTime();
                } else if (timeGetTime() - audio.last_progress_tick > 300u) {
                    /* Если аудиоустройство не продвигает курсор, переходим на системный таймер */
                    use_timer = 1;
                }
            } else {
                use_timer = 1;
            }
        }

        if (!use_timer && hdr->aud_bytes_per_frame > 0) {
            uint64_t tf = audio.total_played / hdr->aud_bytes_per_frame;
            target_frame = (tf > total_frames) ? total_frames : (uint32_t)tf;
        } else {
            DWORD elapsed = timeGetTime() - start_ms;
            target_frame = elapsed / frame_ms;
            if (target_frame > total_frames)
                target_frame = total_frames;
        }

        /* Поддерживаем опережающее заполнение аудиобуфера без перезаписи непроигранного звука */
        if (audio.buf) {
            uint64_t want_bytes = audio.total_played + (uint64_t)preload * hdr->aud_bytes_per_frame;
            while (audio.total_written < want_bytes &&
                   audio.next_audio_chunk < hdr->num_chunks + 4u)
                feed_audio_chunk(self, &audio);
        }

        if ((uint32_t)self->cur_frame <= target_frame &&
            (uint32_t)self->cur_frame < total_frames) {
            int decoded_any = 0;
            while ((uint32_t)self->cur_frame <= target_frame &&
                   (uint32_t)self->cur_frame < total_frames) {
                if (decode_chunk_video(self, (uint32_t)self->cur_frame) == 0)
                    decoded_any = 1;
                self->cur_frame++;
            }
            if (decoded_any)
                blit_frame_to_hwnd(self);
        } else {
            Sleep(2);
        }
    }

    audio_ring_close(&audio);
    if (timer_hi)
        timeEndPeriod(1);
    if (changed_aff)
        SetProcessAffinityMask(GetCurrentProcess(), saved_aff);
    return aborted;
}

static int __stdcall nav_get_rect(NavVideo *self, RECT *rc)
{
    if (!self || !self->is_open || !rc)
        return 0;
    rc->left   = self->x;
    rc->top    = self->y;
    rc->right  = self->x + self->width;
    rc->bottom = self->y + self->height;
    return 1;
}

static int __stdcall nav_is_open(NavVideo *self)
{
    return (self && self->is_open) ? 1 : 0;
}

static int __stdcall nav_get_frame_count(NavVideo *self)
{
    if (!self || !self->is_open || !self->hdr)
        return 0;
    return (int)self->hdr->num_chunks;
}

static int __stdcall nav_get_cur_frame(NavVideo *self)
{
    if (!self || !self->is_open)
        return 0;
    return self->cur_frame;
}

static void __stdcall nav_set_offset(NavVideo *self, int dx, int dy)
{
    if (!self)
        return;
    self->x += dx;
    self->y += dy;
}

static int __stdcall nav_pt_in_video(NavVideo *self, int px, int py)
{
    RECT rc;
    if (!nav_get_rect(self, &rc))
        return 0;
    POINT pt = { px, py };
    return PtInRect(&rc, pt) ? 1 : 0;
}

static const NavVideoVtbl g_nav_vtbl = {
    nav_open,
    nav_close,
    nav_release,
    nav_play,
    nav_get_rect,
    nav_is_open,
    nav_get_frame_count,
    nav_get_cur_frame,
    nav_set_offset,
    nav_pt_in_video
};

/* --- Ранний перехватчик на случай, если системная winmm.dll загрузилась раньше локальной --- */

typedef MCIERROR (WINAPI *FnNavMciSendA)(MCIDEVICEID, UINT, DWORD_PTR, DWORD_PTR);
typedef BOOL     (WINAPI *FnNavMciErrA)(MCIERROR, LPSTR, UINT);
typedef HRESULT  (WINAPI *FnNavDsc)(LPCGUID, LPDIRECTSOUND *, LPUNKNOWN);
typedef void     (WINAPI *FnEnsureFb)(LPVOID, LPVOID, LPVOID);

static FnNavMciSendA s_orig_mci_send = NULL;
static FnNavMciErrA  s_orig_mci_err  = NULL;
static FnNavDsc      s_orig_dsc      = NULL;

static HMODULE        s_fb_dd = NULL;
static volatile LONG  s_fb_init = 0;
static FnNavMciSendA  s_fb_mci_send = NULL;
static FnNavMciErrA   s_fb_mci_err  = NULL;
static FnNavDsc       s_fb_dsc      = NULL;

static void ensure_ddraw_fallback(void)
{
    for (;;) {
        LONG st = InterlockedCompareExchange(&s_fb_init, 0, 0);
        if (st == 2)
            return;
        if (InterlockedCompareExchange(&s_fb_init, 1, 0) == 0)
            break;
        Sleep(0);
    }

    HMODULE dd = GetModuleHandleA("ddraw.dll");
    if (!dd) {
        char path[MAX_PATH] = {0};
        DWORD n = GetModuleFileNameA(NULL, path, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            char *slash = strrchr(path, '\\');
            if (slash && (size_t)(slash + 1 - path) + 10 < MAX_PATH) {
                memcpy(slash + 1, "ddraw.dll", 10);
                dd = LoadLibraryA(path);
            }
        }
        if (!dd)
            dd = LoadLibraryA("ddraw.dll");
    }

    if (dd) {
        s_fb_dd = dd;
        FnEnsureFb pEnsure = (FnEnsureFb)GetProcAddress(dd, "ParkanEnsureWinmmFallbackWithOrig");
        if (pEnsure)
            pEnsure((LPVOID)s_orig_mci_send, (LPVOID)s_orig_mci_err, (LPVOID)s_orig_dsc);
        s_fb_mci_send = (FnNavMciSendA)GetProcAddress(dd, "ParkanFallbackMciSendCommandA");
        s_fb_mci_err  = (FnNavMciErrA)GetProcAddress(dd, "ParkanFallbackMciGetErrorStringA");
        s_fb_dsc      = (FnNavDsc)GetProcAddress(dd, "ParkanFallbackDirectSoundCreate");
    }

    InterlockedExchange(&s_fb_init, 2);
}

static MCIERROR WINAPI nav32_boot_mci_send_a(MCIDEVICEID id, UINT msg, DWORD_PTR flags, DWORD_PTR param)
{
    ensure_ddraw_fallback();
    if (s_fb_mci_send)
        return s_fb_mci_send(id, msg, flags, param);
    return s_orig_mci_send ? s_orig_mci_send(id, msg, flags, param) : 0;
}

static BOOL WINAPI nav32_boot_mci_err_a(MCIERROR err, LPSTR buf, UINT len)
{
    ensure_ddraw_fallback();
    if (s_fb_mci_err)
        return s_fb_mci_err(err, buf, len);
    return s_orig_mci_err ? s_orig_mci_err(err, buf, len) : TRUE;
}

static HRESULT WINAPI nav32_boot_dsc(LPCGUID pcGuidDevice, LPDIRECTSOUND *ppDS, LPUNKNOWN pUnkOuter)
{
    ensure_ddraw_fallback();
    if (s_fb_dsc)
        return s_fb_dsc(pcGuidDevice, ppDS, pUnkOuter);
    return s_orig_dsc ? s_orig_dsc(pcGuidDevice, ppDS, pUnkOuter) : DSERR_GENERIC;
}

extern void heap_unify_init(void);

void WINAPI ParkanHeapUnifyInit(void)
{
    HMODULE wm = GetModuleHandleA("winmm.dll");
    if (wm && GetProcAddress(wm, "ParkanAudioGetConfig"))
        return;
    heap_unify_init();
}

static void nav32_patch_missing_cd_rom_cfg(void)
{
    /*
     * Если рядом с PARKAN.EXE отсутствует CD_ROM.CFG (например, оригинальная
     * папка CD без запуска make_runtime.ps1), подменяем ветку ошибки
     * («Невозможно открыть CD_ROM.CFG!» / "Can't open CD_ROM.CFG!") записью
     * пути по умолчанию (.\ или .\MUSIC\) в буфер CD-пути и переходом на штатное
     * продолжение. Поддерживаем обе сборки: RU (0x00422917 -> buf 0x00469BC8)
     * и ENG (0x00422937 -> buf 0x00469098).
     */
    static const BYTE kExpectedRu[16] = {
        0x6A, 0x10, 0x68, 0x90, 0x75, 0x44, 0x00, 0x68,
        0xE4, 0xB3, 0x44, 0x00, 0x8B, 0x4D, 0x08, 0x51
    };
    static const BYTE kExpectedEng[16] = {
        0x6A, 0x10, 0x68, 0x6C, 0x65, 0x44, 0x00, 0x68,
        0xFC, 0x98, 0x44, 0x00, 0x8B, 0x4D, 0x08, 0x51
    };
    static const BYTE kExpectedFe[16] = {
        0x6A, 0x10, 0x68, 0x14, 0x49, 0x43, 0x00, 0x68,
        0xF4, 0x48, 0x43, 0x00, 0x53, 0xFF, 0x15, 0x84
    };

    BYTE *site = NULL;
    uint32_t cd_buf_va = 0;
    uint32_t cont_va = 0; /* 0 = короткий jmp вперёд (Dec97/Nov97); !=0 = jmp rel32 (FE) */
    MEMORY_BASIC_INFORMATION mbi;

    BYTE *site_ru = (BYTE *)(uintptr_t)0x00422917u;
    if (VirtualQuery(site_ru, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
        (uintptr_t)site_ru + 34u <= (uintptr_t)mbi.BaseAddress + mbi.RegionSize &&
        memcmp(site_ru, kExpectedRu, sizeof(kExpectedRu)) == 0) {
        site = site_ru;
        cd_buf_va = 0x00469BC8u;
    } else {
        BYTE *site_eng = (BYTE *)(uintptr_t)0x00422937u;
        if (VirtualQuery(site_eng, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
            (uintptr_t)site_eng + 34u <= (uintptr_t)mbi.BaseAddress + mbi.RegionSize &&
            memcmp(site_eng, kExpectedEng, sizeof(kExpectedEng)) == 0) {
            site = site_eng;
            cd_buf_va = 0x00469098u;
        } else {
            BYTE *site_fe = (BYTE *)(uintptr_t)0x00403DD8u;
            if (VirtualQuery(site_fe, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
                (uintptr_t)site_fe + 34u <= (uintptr_t)mbi.BaseAddress + mbi.RegionSize &&
                memcmp(site_fe, kExpectedFe, sizeof(kExpectedFe)) == 0) {
                site = site_fe;
                cd_buf_va = 0x00441E00u;
                cont_va = 0x00403051u;
            }
        }
    }
    if (!site)
        return;

    BOOL use_music_dir = FALSE;
    char probe[MAX_PATH] = {0};
    if (GetModuleFileNameA(NULL, probe, MAX_PATH)) {
        char *slash = strrchr(probe, '\\');
        if (slash) {
            *(slash + 1) = '\0';
            if (strlen(probe) + 17 < sizeof(probe)) {
                strcat(probe, "MUSIC\\INTRO0.NAV");
                if (GetFileAttributesA(probe) != INVALID_FILE_ATTRIBUTES)
                    use_music_dir = TRUE;
            }
        }
    }

    BYTE patch_buf[32];
    SIZE_T patch_len = 0;
    uint32_t va0 = cd_buf_va;
    uint32_t va4 = cd_buf_va + 4u;
    uint32_t va8 = cd_buf_va + 8u;
    if (use_music_dir) {
        patch_buf[0] = 0xC7; patch_buf[1] = 0x05;
        memcpy(patch_buf + 2, &va0, 4);
        patch_buf[6] = '.'; patch_buf[7] = '\\'; patch_buf[8] = 'M'; patch_buf[9] = 'U';
        patch_buf[10] = 0xC7; patch_buf[11] = 0x05;
        memcpy(patch_buf + 12, &va4, 4);
        patch_buf[16] = 'S'; patch_buf[17] = 'I'; patch_buf[18] = 'C'; patch_buf[19] = '\\';
        patch_buf[20] = 0xC6; patch_buf[21] = 0x05;
        memcpy(patch_buf + 22, &va8, 4);
        patch_buf[26] = 0x00;
        if (cont_va) {
            int32_t rel = (int32_t)(cont_va - ((uint32_t)(uintptr_t)site + 32u));
            patch_buf[27] = 0xE9;
            memcpy(patch_buf + 28, &rel, 4);
            patch_len = 32;
        } else {
            patch_buf[27] = 0xEB; patch_buf[28] = 0x05;
            patch_len = 29;
        }
    } else {
        patch_buf[0] = 0xC7; patch_buf[1] = 0x05;
        memcpy(patch_buf + 2, &va0, 4);
        patch_buf[6] = '.'; patch_buf[7] = '\\'; patch_buf[8] = 0x00; patch_buf[9] = 0x00;
        if (cont_va) {
            int32_t rel = (int32_t)(cont_va - ((uint32_t)(uintptr_t)site + 15u));
            patch_buf[10] = 0xE9;
            memcpy(patch_buf + 11, &rel, 4);
            patch_len = 15;
        } else {
            patch_buf[10] = 0xEB; patch_buf[11] = 0x16;
            patch_len = 12;
        }
    }

    DWORD old_prot = 0;
    if (VirtualProtect(site, 34, PAGE_EXECUTE_READWRITE, &old_prot)) {
        memcpy(site, patch_buf, patch_len);
        if (patch_len < 34)
            memset(site + patch_len, 0x90, 34 - patch_len);
        FlushInstructionCache(GetCurrentProcess(), site, 34);
        VirtualProtect(site, 34, old_prot, &old_prot);
    }
}

static void nav32_install_early_fallback_hooks(void)
{
    HMODULE wm = GetModuleHandleA("winmm.dll");
    if (wm && GetProcAddress(wm, "ParkanAudioGetConfig"))
        return; /* Локальный winmm.dll загружен и работает штатно */

    /*
     * Локальный winmm.dll не загрузился (например, из-за SDB-шима AppCompat):
     * унифицируем CRT-кучи здесь, до инициализации NGI32.DLL и WALK3D.DLL.
     */
    heap_unify_init();

    HMODULE u32 = GetModuleHandleA("user32.dll");
    if (u32) {
        typedef BOOL (WINAPI *FnSetDpiCtx)(HANDLE);
        typedef BOOL (WINAPI *FnSetDpiAware)(void);
        FnSetDpiCtx pCtx = (FnSetDpiCtx)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        if (!pCtx || !pCtx((HANDLE)(INT_PTR)-4)) {
            FnSetDpiAware pOld = (FnSetDpiAware)GetProcAddress(u32, "SetProcessDPIAware");
            if (pOld)
                pOld();
        }
    }

    if (GetModuleHandleA("ddraw.dll"))
        return; /* ddraw.dll уже загружен и перехватил IAT самостоятельно */

    HMODULE exe = GetModuleHandleA(NULL);
    if (!exe)
        return;
    BYTE *base = (BYTE *)exe;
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
        BOOL is_winmm = (_stricmp(dll, "winmm.dll") == 0);
        BOOL is_dsound = (_stricmp(dll, "dsound.dll") == 0);
        if (!is_winmm && !is_dsound)
            continue;

        IMAGE_THUNK_DATA *iat = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk);
        IMAGE_THUNK_DATA *orig = imp->OriginalFirstThunk
                                 ? (IMAGE_THUNK_DATA *)(base + imp->OriginalFirstThunk)
                                 : iat;
        for (; iat->u1.Function; ++iat, ++orig) {
            DWORD_PTR target = 0;
            if (is_winmm) {
                if (orig->u1.Ordinal & IMAGE_ORDINAL_FLAG)
                    continue;
                const char *fn = (const char *)((IMAGE_IMPORT_BY_NAME *)(base + orig->u1.AddressOfData))->Name;
                if (strcmp(fn, "mciSendCommandA") == 0) {
                    if (iat->u1.Function != (DWORD_PTR)nav32_boot_mci_send_a)
                        s_orig_mci_send = (FnNavMciSendA)(DWORD_PTR)iat->u1.Function;
                    target = (DWORD_PTR)nav32_boot_mci_send_a;
                } else if (strcmp(fn, "mciGetErrorStringA") == 0) {
                    if (iat->u1.Function != (DWORD_PTR)nav32_boot_mci_err_a)
                        s_orig_mci_err = (FnNavMciErrA)(DWORD_PTR)iat->u1.Function;
                    target = (DWORD_PTR)nav32_boot_mci_err_a;
                }
            } else if (is_dsound) {
                BOOL match = FALSE;
                if (orig->u1.Ordinal & IMAGE_ORDINAL_FLAG) {
                    if (IMAGE_ORDINAL(orig->u1.Ordinal) == 1u)
                        match = TRUE;
                } else {
                    const char *fn = (const char *)((IMAGE_IMPORT_BY_NAME *)(base + orig->u1.AddressOfData))->Name;
                    if (strcmp(fn, "DirectSoundCreate") == 0)
                        match = TRUE;
                }
                if (match) {
                    if (iat->u1.Function != (DWORD_PTR)nav32_boot_dsc)
                        s_orig_dsc = (FnNavDsc)(DWORD_PTR)iat->u1.Function;
                    target = (DWORD_PTR)nav32_boot_dsc;
                }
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

void * __stdcall navCreateInstance(void *lpDS)
{
    NavVideo *v = (NavVideo *)calloc(1, sizeof(NavVideo));
    if (!v)
        return NULL;
    v->lpVtbl = &g_nav_vtbl;
    v->lpDS   = (IDirectSound *)lpDS;
    return v;
}

static void nav32_disable_tsf_ime(void)
{
    /*
     * Windows 11 загружает в PARKAN.EXE (особенно First Edition без DINPUT.DLL)
     * фоновый поток msctfmonitor.dll / MSUTB.dll / InputSwitch.dll / DUI70.dll,
     * который конфликтует со встроенным шимом AcGenral.DLL (EmulateHeap) и приводит
     * к случайным падениям при старте (~50% запусков). Отключаем IME/TSF для процесса
     * до создания окна игры — Parkan использует только скан-коды.
     */
    HMODULE imm = GetModuleHandleA("imm32.dll");
    if (!imm)
        imm = GetModuleHandleA("IMM32.DLL");
    if (!imm)
        return;
    typedef BOOL (WINAPI *FnImmDisable)(DWORD);
    FnImmDisable pDisIme = (FnImmDisable)GetProcAddress(imm, "ImmDisableIME");
    if (pDisIme)
        pDisIme((DWORD)-1);
    FnImmDisable pDisTsf = (FnImmDisable)GetProcAddress(imm, "ImmDisableTextFrameService");
    if (pDisTsf)
        pDisTsf((DWORD)-1);
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{
    (void)lpvReserved;
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        nav32_disable_tsf_ime();
        nav32_patch_missing_cd_rom_cfg();
        nav32_install_early_fallback_hooks();
    }
    return TRUE;
}
