#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#include "ngi_d3d9.h"
#include "ngi_d3d9_shaders.h"
#include "energy_wheel.h"
#include "video_config.h"
#include "game_ver.h"

extern void frame_interp_invalidate(void);
extern BOOL settings_menu_is_active(void);

typedef HRESULT (WINAPI *PFN_Direct3DCreate9Ex)(UINT SDKVersion, IDirect3D9Ex **ppDD);
typedef IDirect3D9 * (WINAPI *PFN_Direct3DCreate9)(UINT SDKVersion);

typedef struct QuadVertex {
    float x, y, z, w;
    float u, v;
} QuadVertex;

/* ---------------- Кэши GPU-ресурсов ---------------- */

#define TEX_CACHE_CAP    1024u
#define TEX_TOMBSTONE    ((const void *)(uintptr_t)1)
#define FADE_CACHE_CAP   256u
#define VBUF_CAP_VERTS   65536u
#define MAX_ALPHA_CMDS   2048u
#define MAX_ALPHA_VERTS  32768u
#define MAX_OPAQUE_CMDS  2048u
#define MAX_OPAQUE_VERTS 32768u

typedef struct TexCacheEntry {
    const void        *tex_ptr;
    const void        *pixels_ptr;
    DWORD              w;
    DWORD              h;
    DWORD              raw_dim;
    DWORD              sig;
    DWORD              last_frame;
    IDirect3DTexture9 *d3d_tex;
} TexCacheEntry;

typedef struct FadeCacheEntry {
    const void        *fd_ptr;
    int                mode; /* 0=shade, 1/2=.ALF */
    DWORD              num_levels;
    DWORD              pal_gen;
    DWORD              last_frame;
    IDirect3DTexture9 *d3d_tex;
    BOOL               alf_additive;
    float              alf_tint_r;
    float              alf_tint_g;
    float              alf_tint_b;
    float              alf_alpha;
} FadeCacheEntry;

typedef struct QueuedDrawCmd {
    BOOL               is_lines;
    DWORD              start_vert;
    DWORD              prim_count;
    const void        *tex_ptr;
    DWORD              raw_dim;
    const void        *fade_ptr;
    int                fade_mode;
    int                color_key0;
    int                uv_clamp;
    BOOL               z_enable;
    BOOL               z_write;
    RECT               scissor_rc;
    BOOL               has_scissor;
} QueuedDrawCmd;

typedef struct D3d9DrawStateCache {
    BOOL                    valid;
    BOOL                    z_enable;
    BOOL                    z_write;
    BOOL                    has_scissor;
    RECT                    scissor_rc;
    int                     blend_kind; /* 0=off, 1=PREMUL(1,INVSRCALPHA), 2=ALF_ADD(SRCALPHA,1), 3=ALF_BLEND(SRCALPHA,INVSRCALPHA) */
    float                   tint[4];
    float                   fade_c[4];
    IDirect3DPixelShader9  *ps;
    IDirect3DTexture9      *tex0;
    IDirect3DTexture9      *tex1;
    IDirect3DTexture9      *tex2;
    DWORD                   addr0;
    BOOL                    tint_valid;
    BOOL                    fade_c_valid;
    BOOL                    samp1_init;
    BOOL                    samp2_init;
} D3d9DrawStateCache;

/* ---------------- Глобальное состояние ---------------- */

static volatile LONG       g_cs_state = 0; /* 0=uninit, 1=initing, 2=ready */
static CRITICAL_SECTION    g_cs;

static HMODULE             g_d3d9_dll = NULL;
static BOOL                g_d3d9_probed = FALSE;
static BOOL                g_d3d9_disabled = FALSE;

static IDirect3D9Ex       *g_d3d_ex = NULL;
static IDirect3D9         *g_d3d = NULL;
static IDirect3DDevice9Ex *g_dev_ex = NULL;
static IDirect3DDevice9   *g_dev = NULL;

static HWND                g_hwnd = NULL;
static DWORD               g_bb_w = 0;
static DWORD               g_bb_h = 0;
static DWORD               g_max_rt_w = 8192;
static DWORD               g_max_rt_h = 8192;
static BOOL                g_use_ex = FALSE;

/* Шейдеры и вершинные декларации */
static IDirect3DVertexDeclaration9 *g_quad_vdecl = NULL;
static IDirect3DVertexDeclaration9 *g_3d_vdecl = NULL;
static IDirect3DVertexShader9      *g_vs_quad = NULL;
static IDirect3DPixelShader9       *g_ps_quad_opaque = NULL;
static IDirect3DPixelShader9       *g_ps_quad_opaque_gamma = NULL;
static IDirect3DPixelShader9       *g_ps_quad_alpha = NULL;
static IDirect3DVertexShader9      *g_vs_world3d = NULL;
static IDirect3DPixelShader9       *g_ps_pal_lit = NULL;
static IDirect3DPixelShader9       *g_ps_pal_lit_key0 = NULL;
static IDirect3DPixelShader9       *g_ps_pal_unlit = NULL;
static IDirect3DPixelShader9       *g_ps_pal_unlit_key0 = NULL;
static IDirect3DPixelShader9       *g_ps_pal_alf = NULL;
static IDirect3DPixelShader9       *g_ps_pal_alf_key0 = NULL;
static IDirect3DPixelShader9       *g_ps_flat = NULL;

/* Текстуры презентации, палитры и 3D-рендер-таргета */
static IDirect3DTexture9  *g_upload_tex = NULL;
static DWORD               g_upload_w = 0;
static DWORD               g_upload_h = 0;
static D3DFORMAT           g_upload_fmt = D3DFMT_UNKNOWN;
static IDirect3DTexture9  *g_wheel_tex[9];
static DWORD               g_wheel_tex_dim = 0;

static IDirect3DTexture9  *g_pal_tex = NULL;
static DWORD               g_pal_bgra[256];
static BOOL                g_pal_dirty = TRUE;
static DWORD               g_pal_gen = 1;

static IDirect3DTexture9  *g_rt3d_tex = NULL;
static IDirect3DSurface9  *g_rt3d_surf = NULL;
static IDirect3DSurface9  *g_rt3d_depth = NULL;
static DWORD               g_rt3d_w = 0;
static DWORD               g_rt3d_h = 0;

static IDirect3DTexture9  *g_gamma_rt_tex = NULL;
static IDirect3DSurface9  *g_gamma_rt_surf = NULL;
static DWORD               g_gamma_rt_w = 0;
static DWORD               g_gamma_rt_h = 0;
static volatile LONG       g_gamma_preview_pct = 0; /* 0 = из VideoConfig, иначе 50..200 */

static IDirect3DVertexBuffer9 *g_vbuf = NULL;
static DWORD               g_vbuf_cursor = 0;

/* Кэши текстур и Fade-таблиц */
static TexCacheEntry       g_tex_cache[TEX_CACHE_CAP];
static DWORD               g_tex_cache_count = 0;
static FadeCacheEntry      g_fade_cache[FADE_CACHE_CAP];
static DWORD               g_frame_counter = 1;

/* Состояние активной 3D-сцены и очереди полупрозрачных полигонов */
static BOOL                g_in_scene_3d = FALSE;
static BOOL                g_scene_began = FALSE;
static BOOL                g_rt3d_has_frame = FALSE;
static RECT                g_cur_scissor = { 0, 0, 0, 0 };
static BOOL                g_has_scissor = FALSE;

static NgiD3d9Vertex       g_alpha_verts[MAX_ALPHA_VERTS];
static DWORD               g_alpha_vert_cnt = 0;
static QueuedDrawCmd       g_alpha_cmds[MAX_ALPHA_CMDS];
static DWORD               g_alpha_cmd_cnt = 0;

static NgiD3d9Vertex       g_opaque_verts[MAX_OPAQUE_VERTS];
static DWORD               g_opaque_vert_cnt = 0;
static QueuedDrawCmd       g_opaque_cmds[MAX_OPAQUE_CMDS];
static DWORD               g_opaque_cmd_cnt = 0;

static D3d9DrawStateCache  g_sc = { 0 };

static volatile DWORD      g_d3d9_diag[16] = { 0x44334439u, 0xCAFEBABEu };
static LARGE_INTEGER       g_qpc_freq;
static BOOL                g_qpc_init = FALSE;
static DWORD               g_cur_frame_draws = 0;
static DWORD               g_cur_frame_tris = 0;

static void d3d9_log(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, ap);
    va_end(ap);
    OutputDebugStringA(buf);
}

static void init_qpc_locked(void)
{
    if (!g_qpc_init) {
        g_qpc_init = TRUE;
        QueryPerformanceFrequency(&g_qpc_freq);
    }
}

static void lock_d3d9(void)
{
    while (g_cs_state != 2) {
        if (InterlockedCompareExchange(&g_cs_state, 1, 0) == 0) {
            InitializeCriticalSection(&g_cs);
            InterlockedExchange(&g_cs_state, 2);
            break;
        }
        Sleep(0);
    }
    EnterCriticalSection(&g_cs);
}

static void unlock_d3d9(void)
{
    LeaveCriticalSection(&g_cs);
}

static void clear_caches_locked(void)
{
    for (DWORD i = 0; i < TEX_CACHE_CAP; ++i) {
        if (g_tex_cache[i].d3d_tex)
            IDirect3DTexture9_Release(g_tex_cache[i].d3d_tex);
        memset(&g_tex_cache[i], 0, sizeof(g_tex_cache[i]));
    }
    g_tex_cache_count = 0;
    for (DWORD i = 0; i < FADE_CACHE_CAP; ++i) {
        if (g_fade_cache[i].d3d_tex)
            IDirect3DTexture9_Release(g_fade_cache[i].d3d_tex);
        memset(&g_fade_cache[i], 0, sizeof(g_fade_cache[i]));
    }
}

static void release_pool_default_locked(void)
{
    if (g_upload_tex) {
        IDirect3DTexture9_Release(g_upload_tex);
        g_upload_tex = NULL;
    }
    g_upload_w = 0;
    g_upload_h = 0;
    g_upload_fmt = D3DFMT_UNKNOWN;

    for (int i = 0; i < 9; ++i) {
        if (g_wheel_tex[i]) {
            IDirect3DTexture9_Release(g_wheel_tex[i]);
            g_wheel_tex[i] = NULL;
        }
    }
    g_wheel_tex_dim = 0;

    if (g_rt3d_surf) {
        IDirect3DSurface9_Release(g_rt3d_surf);
        g_rt3d_surf = NULL;
    }
    if (g_rt3d_tex) {
        IDirect3DTexture9_Release(g_rt3d_tex);
        g_rt3d_tex = NULL;
    }
    if (g_rt3d_depth) {
        IDirect3DSurface9_Release(g_rt3d_depth);
        g_rt3d_depth = NULL;
    }
    g_rt3d_w = 0;
    g_rt3d_h = 0;

    if (g_gamma_rt_surf) {
        IDirect3DSurface9_Release(g_gamma_rt_surf);
        g_gamma_rt_surf = NULL;
    }
    if (g_gamma_rt_tex) {
        IDirect3DTexture9_Release(g_gamma_rt_tex);
        g_gamma_rt_tex = NULL;
    }
    g_gamma_rt_w = 0;
    g_gamma_rt_h = 0;

    if (g_vbuf) {
        IDirect3DVertexBuffer9_Release(g_vbuf);
        g_vbuf = NULL;
    }
    g_vbuf_cursor = 0;

    clear_caches_locked();
    if (g_pal_tex) {
        IDirect3DTexture9_Release(g_pal_tex);
        g_pal_tex = NULL;
    }
    g_pal_dirty = TRUE;

    g_in_scene_3d = FALSE;
    g_scene_began = FALSE;
    g_rt3d_has_frame = FALSE;
    g_alpha_vert_cnt = 0;
    g_alpha_cmd_cnt = 0;
    g_opaque_vert_cnt = 0;
    g_opaque_cmd_cnt = 0;
    g_sc.valid = FALSE;
}

static void release_resources_locked(void)
{
    release_pool_default_locked();

#define REL(x) do { if (x) { IDirect3DVertexDeclaration9_Release(x); (x) = NULL; } } while (0)
    REL(g_quad_vdecl);
    REL(g_3d_vdecl);
#undef REL
#define RELVS(x) do { if (x) { IDirect3DVertexShader9_Release(x); (x) = NULL; } } while (0)
    RELVS(g_vs_quad);
    RELVS(g_vs_world3d);
#undef RELVS
#define RELPS(x) do { if (x) { IDirect3DPixelShader9_Release(x); (x) = NULL; } } while (0)
    RELPS(g_ps_quad_opaque);
    RELPS(g_ps_quad_opaque_gamma);
    RELPS(g_ps_quad_alpha);
    RELPS(g_ps_pal_lit);
    RELPS(g_ps_pal_lit_key0);
    RELPS(g_ps_pal_unlit);
    RELPS(g_ps_pal_unlit_key0);
    RELPS(g_ps_pal_alf);
    RELPS(g_ps_pal_alf_key0);
    RELPS(g_ps_flat);
#undef RELPS
}

static void release_device_locked(void)
{
    release_resources_locked();

    if (g_dev_ex) {
        IDirect3DDevice9Ex_Release(g_dev_ex);
        g_dev_ex = NULL;
        g_dev = NULL;
    } else if (g_dev) {
        IDirect3DDevice9_Release(g_dev);
        g_dev = NULL;
    }
    g_hwnd = NULL;
    g_bb_w = 0;
    g_bb_h = 0;
}

static BOOL ensure_factory_locked(void)
{
    init_qpc_locked();
    if (g_d3d9_disabled) {
        g_d3d9_diag[13] = 1;
        return FALSE;
    }
    if (g_d3d != NULL)
        return TRUE;
    if (!g_d3d9_probed) {
        g_d3d9_probed = TRUE;
        char sys_dir[MAX_PATH];
        char d3d9_path[MAX_PATH];
        UINT n = GetSystemDirectoryA(sys_dir, MAX_PATH);
        if (n > 0 && n < MAX_PATH - 12) {
            _snprintf_s(d3d9_path, sizeof(d3d9_path), _TRUNCATE, "%s\\d3d9.dll", sys_dir);
            g_d3d9_dll = LoadLibraryA(d3d9_path);
        }
        if (!g_d3d9_dll)
            g_d3d9_dll = LoadLibraryA("d3d9.dll");
    }
    if (!g_d3d9_dll) {
        g_d3d9_diag[15] = 1;
        g_d3d9_diag[14] = GetLastError();
        g_d3d9_disabled = TRUE;
        return FALSE;
    }

    PFN_Direct3DCreate9Ex pCreateEx =
        (PFN_Direct3DCreate9Ex)GetProcAddress(g_d3d9_dll, "Direct3DCreate9Ex");
    if (pCreateEx) {
        IDirect3D9Ex *ex = NULL;
        HRESULT hr = pCreateEx(D3D_SDK_VERSION, &ex);
        g_d3d9_diag[14] = (DWORD)hr;
        if (SUCCEEDED(hr) && ex) {
            g_d3d_ex = ex;
            g_d3d = (IDirect3D9 *)ex;
            g_use_ex = TRUE;
            return TRUE;
        }
    }

    PFN_Direct3DCreate9 pCreate =
        (PFN_Direct3DCreate9)GetProcAddress(g_d3d9_dll, "Direct3DCreate9");
    if (pCreate) {
        IDirect3D9 *d3d = pCreate(D3D_SDK_VERSION);
        if (d3d) {
            g_d3d = d3d;
            g_use_ex = FALSE;
            return TRUE;
        }
    }

    g_d3d9_diag[15] = 2;
    g_d3d9_disabled = TRUE;
    return FALSE;
}

static BOOL create_static_objects_locked(void)
{
    if (!g_dev)
        return FALSE;

    static const D3DVERTEXELEMENT9 quad_elems[] = {
        { 0,  0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
        { 0, 16, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
        D3DDECL_END()
    };
    static const D3DVERTEXELEMENT9 world3d_elems[] = {
        { 0,  0, D3DDECLTYPE_FLOAT4,   D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
        { 0, 16, D3DDECLTYPE_FLOAT2,   D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
        { 0, 24, D3DDECLTYPE_FLOAT1,   D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1 },
        { 0, 28, D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR,    0 },
        D3DDECL_END()
    };

    if (!g_quad_vdecl && FAILED(IDirect3DDevice9_CreateVertexDeclaration(g_dev, quad_elems, &g_quad_vdecl))) {
        g_d3d9_diag[15] = 6;
        return FALSE;
    }
    if (!g_3d_vdecl && FAILED(IDirect3DDevice9_CreateVertexDeclaration(g_dev, world3d_elems, &g_3d_vdecl))) {
        g_d3d9_diag[15] = 7;
        return FALSE;
    }

#define MKVS(ptr, code, stg) do { if (!(ptr)) { HRESULT _hr = IDirect3DDevice9_CreateVertexShader(g_dev, (code), &(ptr)); if (FAILED(_hr)) { g_d3d9_diag[14] = (DWORD)_hr; g_d3d9_diag[15] = (stg); return FALSE; } } } while (0)
#define MKPS(ptr, code, stg) do { if (!(ptr)) { HRESULT _hr = IDirect3DDevice9_CreatePixelShader(g_dev, (code), &(ptr)); if (FAILED(_hr)) { g_d3d9_diag[14] = (DWORD)_hr; g_d3d9_diag[15] = (stg); return FALSE; } } } while (0)
    MKVS(g_vs_quad, g_d3d9_vs_quad, 8);
    MKVS(g_vs_world3d, g_d3d9_vs_world3d, 9);
    MKPS(g_ps_quad_opaque, g_d3d9_ps_quad_opaque, 10);
    MKPS(g_ps_quad_opaque_gamma, g_d3d9_ps_quad_opaque_gamma, 20);
    MKPS(g_ps_quad_alpha, g_d3d9_ps_quad_alpha, 11);
    MKPS(g_ps_pal_lit, g_d3d9_ps_pal_lit, 12);
    MKPS(g_ps_pal_lit_key0, g_d3d9_ps_pal_lit_key0, 13);
    MKPS(g_ps_pal_unlit, g_d3d9_ps_pal_unlit, 14);
    MKPS(g_ps_pal_unlit_key0, g_d3d9_ps_pal_unlit_key0, 15);
    MKPS(g_ps_pal_alf, g_d3d9_ps_pal_alf, 16);
    MKPS(g_ps_pal_alf_key0, g_d3d9_ps_pal_alf_key0, 17);
    MKPS(g_ps_flat, g_d3d9_ps_flat, 18);
#undef MKVS
#undef MKPS

    if (!g_pal_tex) {
        HRESULT _hr = IDirect3DDevice9_CreateTexture(
                g_dev, 256, 1, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &g_pal_tex, NULL);
        if (FAILED(_hr)) {
            g_d3d9_diag[14] = (DWORD)_hr;
            g_d3d9_diag[15] = 19;
            return FALSE;
        }
        g_pal_dirty = TRUE;
    }
    return TRUE;
}

static BOOL ensure_vbuf_locked(void)
{
    if (g_vbuf)
        return TRUE;
    HRESULT hr = IDirect3DDevice9_CreateVertexBuffer(
        g_dev, VBUF_CAP_VERTS * sizeof(NgiD3d9Vertex),
        D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &g_vbuf, NULL);
    if (FAILED(hr) || !g_vbuf)
        return FALSE;
    g_vbuf_cursor = 0;
    return TRUE;
}

static void fill_present_params(HWND hwnd, DWORD w, DWORD h, D3DPRESENT_PARAMETERS *pp)
{
    memset(pp, 0, sizeof(*pp));
    pp->BackBufferWidth = w;
    pp->BackBufferHeight = h;
    pp->BackBufferFormat = D3DFMT_X8R8G8B8;
    pp->BackBufferCount = 1;
    pp->MultiSampleType = D3DMULTISAMPLE_NONE;
    pp->SwapEffect = D3DSWAPEFFECT_COPY;
    pp->hDeviceWindow = hwnd;
    pp->Windowed = TRUE;
    pp->EnableAutoDepthStencil = TRUE;
    pp->AutoDepthStencilFormat = D3DFMT_D24S8;
    pp->Flags = 0;
    pp->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
}

static UINT pick_adapter_for_hwnd_locked(HWND hwnd)
{
    if (!g_d3d || !hwnd || !IsWindow(hwnd))
        return D3DADAPTER_DEFAULT;
    HMONITOR want_mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (!want_mon)
        return D3DADAPTER_DEFAULT;
    UINT count = IDirect3D9_GetAdapterCount(g_d3d);
    for (UINT i = 0; i < count; ++i) {
        if (IDirect3D9_GetAdapterMonitor(g_d3d, i) == want_mon)
            return i;
    }
    return D3DADAPTER_DEFAULT;
}

static HRESULT try_create_device_locked(UINT adapter, HWND hwnd, DWORD flags, D3DPRESENT_PARAMETERS *pp)
{
    if (g_use_ex && g_d3d_ex) {
        HRESULT hr = IDirect3D9Ex_CreateDeviceEx(g_d3d_ex, adapter, D3DDEVTYPE_HAL,
                                                 hwnd, flags, pp, NULL, &g_dev_ex);
        if (SUCCEEDED(hr) && g_dev_ex)
            g_dev = (IDirect3DDevice9 *)g_dev_ex;
        return hr;
    }
    if (g_d3d) {
        return IDirect3D9_CreateDevice(g_d3d, adapter, D3DDEVTYPE_HAL,
                                       hwnd, flags, pp, &g_dev);
    }
    return E_FAIL;
}

static BOOL ensure_device_locked(HWND hwnd, DWORD client_w, DWORD client_h)
{
    if (client_w == 0) client_w = 1;
    if (client_h == 0) client_h = 1;

    if (!ensure_factory_locked())
        return FALSE;

    if (g_dev && g_hwnd == hwnd) {
        if (g_bb_w == client_w && g_bb_h == client_h)
            return TRUE;

        D3DPRESENT_PARAMETERS pp;
        fill_present_params(hwnd, client_w, client_h, &pp);
        release_pool_default_locked();
        HRESULT hr;
        if (g_use_ex && g_dev_ex)
            hr = IDirect3DDevice9Ex_ResetEx(g_dev_ex, &pp, NULL);
        else
            hr = IDirect3DDevice9_Reset(g_dev, &pp);
        if (SUCCEEDED(hr)) {
            g_bb_w = client_w;
            g_bb_h = client_h;
            return TRUE;
        }
        d3d9_log("[d3d9] Reset(%ux%u) failed hr=0x%08X, recreating device\n",
                 (unsigned)client_w, (unsigned)client_h, (unsigned)hr);
        release_device_locked();
    } else if (g_dev && g_hwnd != hwnd) {
        release_device_locked();
    }

    D3DPRESENT_PARAMETERS pp;
    fill_present_params(hwnd, client_w, client_h, &pp);

    UINT adapter = pick_adapter_for_hwnd_locked(hwnd);
    const DWORD flags = D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE |
                        D3DCREATE_MULTITHREADED | D3DCREATE_NOWINDOWCHANGES;
    HRESULT hr = try_create_device_locked(adapter, hwnd, flags, &pp);
    if ((FAILED(hr) || !g_dev) && adapter != D3DADAPTER_DEFAULT) {
        adapter = D3DADAPTER_DEFAULT;
        hr = try_create_device_locked(adapter, hwnd, flags, &pp);
    }

    if (FAILED(hr) || !g_dev) {
        const DWORD sw_flags = D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE |
                               D3DCREATE_MULTITHREADED | D3DCREATE_NOWINDOWCHANGES;
        hr = try_create_device_locked(adapter, hwnd, sw_flags, &pp);
        if (FAILED(hr) || !g_dev) {
            g_d3d9_diag[14] = (DWORD)hr;
            g_d3d9_diag[15] = 5;
            d3d9_log("[d3d9] CreateDevice completely failed hr=0x%08X\n", (unsigned)hr);
            release_device_locked();
            g_d3d9_disabled = TRUE;
            return FALSE;
        }
    }

    g_hwnd = hwnd;
    g_bb_w = client_w;
    g_bb_h = client_h;

    {
        D3DCAPS9 caps;
        ZeroMemory(&caps, sizeof(caps));
        if (SUCCEEDED(IDirect3DDevice9_GetDeviceCaps(g_dev, &caps))) {
            DWORD mw = caps.MaxTextureWidth;
            DWORD mh = caps.MaxTextureHeight;
            if (mw == 0 || mw > 8192u) mw = 8192u;
            if (mh == 0 || mh > 8192u) mh = 8192u;
            g_max_rt_w = mw;
            g_max_rt_h = mh;
        }
    }

    if (!create_static_objects_locked()) {
        release_device_locked();
        g_d3d9_disabled = TRUE;
        g_d3d9_diag[13] = 2;
        return FALSE;
    }

    return TRUE;
}

static BOOL ensure_upload_tex_locked(DWORD w, DWORD h, D3DFORMAT fmt)
{
    if (g_upload_tex && g_upload_w == w && g_upload_h == h && g_upload_fmt == fmt)
        return TRUE;

    if (g_upload_tex) {
        IDirect3DTexture9_Release(g_upload_tex);
        g_upload_tex = NULL;
    }
    g_upload_w = 0;
    g_upload_h = 0;
    g_upload_fmt = D3DFMT_UNKNOWN;

    HRESULT hr = IDirect3DDevice9_CreateTexture(
        g_dev, w, h, 1, D3DUSAGE_DYNAMIC, fmt, D3DPOOL_DEFAULT,
        &g_upload_tex, NULL);
    if (FAILED(hr) || !g_upload_tex)
        return FALSE;
    g_upload_w = w;
    g_upload_h = h;
    g_upload_fmt = fmt;
    return TRUE;
}

static BOOL ensure_rt3d_locked(DWORD w, DWORD h)
{
    if (g_rt3d_tex && g_rt3d_surf && g_rt3d_depth && g_rt3d_w == w && g_rt3d_h == h)
        return TRUE;

    if (g_rt3d_surf) { IDirect3DSurface9_Release(g_rt3d_surf); g_rt3d_surf = NULL; }
    if (g_rt3d_tex)  { IDirect3DTexture9_Release(g_rt3d_tex);  g_rt3d_tex = NULL; }
    if (g_rt3d_depth){ IDirect3DSurface9_Release(g_rt3d_depth);g_rt3d_depth = NULL; }
    g_rt3d_w = 0;
    g_rt3d_h = 0;

    if (FAILED(IDirect3DDevice9_CreateTexture(
            g_dev, w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
            D3DPOOL_DEFAULT, &g_rt3d_tex, NULL)) || !g_rt3d_tex)
        return FALSE;

    if (FAILED(IDirect3DTexture9_GetSurfaceLevel(g_rt3d_tex, 0, &g_rt3d_surf)) || !g_rt3d_surf) {
        IDirect3DTexture9_Release(g_rt3d_tex);
        g_rt3d_tex = NULL;
        return FALSE;
    }

    if (FAILED(IDirect3DDevice9_CreateDepthStencilSurface(
            g_dev, w, h, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE,
            &g_rt3d_depth, NULL)) || !g_rt3d_depth) {
        IDirect3DSurface9_Release(g_rt3d_surf);
        IDirect3DTexture9_Release(g_rt3d_tex);
        g_rt3d_surf = NULL;
        g_rt3d_tex = NULL;
        return FALSE;
    }

    g_rt3d_w = w;
    g_rt3d_h = h;
    return TRUE;
}

static BOOL ensure_gamma_rt_locked(DWORD w, DWORD h)
{
    if (w == 0 || h == 0)
        return FALSE;
    if (g_gamma_rt_tex && g_gamma_rt_surf && g_gamma_rt_w == w && g_gamma_rt_h == h)
        return TRUE;

    if (g_gamma_rt_surf) { IDirect3DSurface9_Release(g_gamma_rt_surf); g_gamma_rt_surf = NULL; }
    if (g_gamma_rt_tex)  { IDirect3DTexture9_Release(g_gamma_rt_tex);  g_gamma_rt_tex = NULL; }
    g_gamma_rt_w = 0;
    g_gamma_rt_h = 0;

    if (FAILED(IDirect3DDevice9_CreateTexture(
            g_dev, w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8,
            D3DPOOL_DEFAULT, &g_gamma_rt_tex, NULL)) || !g_gamma_rt_tex)
        return FALSE;

    if (FAILED(IDirect3DTexture9_GetSurfaceLevel(g_gamma_rt_tex, 0, &g_gamma_rt_surf)) || !g_gamma_rt_surf) {
        IDirect3DTexture9_Release(g_gamma_rt_tex);
        g_gamma_rt_tex = NULL;
        return FALSE;
    }

    g_gamma_rt_w = w;
    g_gamma_rt_h = h;
    return TRUE;
}

void ngi_d3d9_set_gamma_preview(int gamma_pct)
{
    if (gamma_pct >= VIDEO_GAMMA_MIN && gamma_pct <= VIDEO_GAMMA_MAX)
        InterlockedExchange(&g_gamma_preview_pct, (LONG)gamma_pct);
    else
        InterlockedExchange(&g_gamma_preview_pct, 0);
}

static int get_active_gamma_pct(void)
{
    LONG prev = InterlockedCompareExchange(&g_gamma_preview_pct, 0, 0);
    if (prev >= VIDEO_GAMMA_MIN && prev <= VIDEO_GAMMA_MAX)
        return (int)prev;
    VideoConfig cfg;
    video_config_get(&cfg);
    return video_config_get_effective_gamma(&cfg);
}

static void set_gamma_ps_const_locked(int gamma_pct)
{
    float gamma = (float)gamma_pct / 100.0f;
    if (gamma < 0.1f)
        gamma = 0.1f;
    float c[4] = { 1.0f / gamma, 0.0f, 0.0f, 0.0f };
    IDirect3DDevice9_SetPixelShaderConstantF(g_dev, 2, c, 1);
}

static void sync_palette_locked(void)
{
    if (!g_pal_tex && g_dev) {
        if (SUCCEEDED(IDirect3DDevice9_CreateTexture(
                g_dev, 256, 1, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &g_pal_tex, NULL))) {
            g_pal_dirty = TRUE;
        }
    }
    if (!g_pal_dirty || !g_pal_tex)
        return;
    D3DLOCKED_RECT lr;
    if (SUCCEEDED(IDirect3DTexture9_LockRect(g_pal_tex, 0, &lr, NULL, D3DLOCK_DISCARD)) && lr.pBits) {
        memcpy(lr.pBits, g_pal_bgra, 256 * sizeof(DWORD));
        IDirect3DTexture9_UnlockRect(g_pal_tex, 0);
        g_pal_dirty = FALSE;
    }
}

static void upload_ngb_to_l8(const BYTE *ngb, DWORD w, DWORD h, BYTE key_col, DWORD magic,
                             BYTE *dst, int pitch)
{
    if (magic == 0x01F0CDABu) {
        const BYTE *src = ngb + 0x10u;
        for (DWORD y = 0; y < h; ++y) {
            for (DWORD x = 0; x < w; ++x) {
                BYTE px = src[x];
                dst[x] = (px == key_col) ? 0u : ((px == 0u) ? 1u : px);
            }
            dst += pitch;
            src += w;
        }
        return;
    }

    const DWORD *row_offs = (const DWORD *)(ngb + 0x10u);
    for (DWORD y = 0; y < h; ++y) {
        memset(dst, 0, w);
        DWORD roff = row_offs[y];
        if (roff >= 0x10u + h * 4u && roff < 0x1000000u) {
            const BYTE *p = ngb + roff;
            DWORD x_cur = 0;
            for (DWORD iter = 0; iter < 4096u; ++iter) {
                DWORD hdr = *(const DWORD *)p;
                if (hdr & 0x8000u)
                    break;
                DWORD skip = hdr & 0xFFFFu;
                int len = (int)((int32_t)hdr >> 16);
                if (len <= 0)
                    break;
                x_cur += skip;
                p += 4;
                if (x_cur >= w)
                    break;
                DWORD copy_n = (DWORD)len;
                if (x_cur + copy_n > w)
                    copy_n = w - x_cur;
                for (DWORD i = 0; i < copy_n; ++i) {
                    BYTE px = p[i];
                    dst[x_cur + i] = (px == key_col) ? 0u : ((px == 0u) ? 1u : px);
                }
                x_cur += (DWORD)len;
                p += (DWORD)len;
            }
        }
        dst += pitch;
    }
}

static __inline DWORD fnv1a_mix(DWORD h, DWORD v)
{
    return (h ^ v) * 16777619u;
}

static DWORD sample_bytes_sig(DWORD sig, const BYTE *px, size_t nbytes)
{
    if (!px || nbytes == 0)
        return sig;
    for (DWORD i = 0; i < 16u; ++i) {
        size_t off = (nbytes > 1u) ? ((size_t)i * (nbytes - 1u)) / 15u : 0u;
        if (off + 4u <= nbytes) {
            DWORD v;
            memcpy(&v, px + off, sizeof(v));
            sig = fnv1a_mix(sig, v);
        } else {
            sig = fnv1a_mix(sig, (DWORD)px[off]);
        }
    }
    return sig;
}

static TexCacheEntry *get_or_upload_texture_locked(const void *tex_ptr, DWORD raw_dim)
{
    if (!tex_ptr)
        return NULL;

    const BYTE *base = (const BYTE *)tex_ptr;
    const DWORD *tdw = (const DWORD *)tex_ptr;
    DWORD w = 0, h = 0, sig = 0;
    const void *pixels_id = NULL;
    int kind = 0; /* 1=Texm, 2=NGB, 3=raw_dim */
    BYTE ngb_key = 0;
    DWORD ngb_magic = 0;

    if (raw_dim > 0) {
        if (raw_dim > 4096u)
            return NULL;
        w = 256u;
        h = raw_dim;
        DWORD total_dw = 64u * raw_dim;
        sig = fnv1a_mix(2166136261u, raw_dim);
        for (DWORD i = 0; i < 16u; ++i) {
            DWORD pos = (total_dw > 1u) ? (i * (total_dw - 1u)) / 15u : 0u;
            sig = fnv1a_mix(sig, tdw[pos]);
        }
        pixels_id = tex_ptr;
        kind = 3;
    } else if (tdw[0] == 0x6D786554u) { /* 'Texm' */
        w = tdw[1];
        h = tdw[2];
        pixels_id = (const void *)(uintptr_t)tdw[4];
        if (!pixels_id || w == 0 || h == 0 || w > 4096u || h > 4096u)
            return NULL;
        sig = fnv1a_mix(fnv1a_mix(2166136261u, (w << 16) ^ h), (DWORD)(uintptr_t)pixels_id);
        sig = sample_bytes_sig(sig, (const BYTE *)pixels_id, (size_t)w * (size_t)h);
        kind = 1;
    } else if (tdw[3] == 0x01F0CDABu || tdw[3] == 0x01EFCDABu) {
        int min_x = *(const int16_t *)(base + 0);
        int min_y = *(const int16_t *)(base + 2);
        int max_x = *(const int16_t *)(base + 4);
        int max_y = *(const int16_t *)(base + 6);
        int iw = max_x - min_x + 1;
        int ih = max_y - min_y + 1;
        if (iw <= 0 || ih <= 0 || iw > 4096 || ih > 4096)
            return NULL;
        w = (DWORD)iw;
        h = (DWORD)ih;
        ngb_key = base[8];
        ngb_magic = tdw[3];
        sig = fnv1a_mix(fnv1a_mix(fnv1a_mix(2166136261u, ngb_magic), (w << 16) ^ h), (DWORD)ngb_key);
        if (ngb_magic == 0x01EFCDABu) {
            const DWORD *row_offs = (const DWORD *)(base + 0x10u);
            for (DWORD i = 0; i < 16u; ++i) {
                DWORD y = (h > 1u) ? (i * (h - 1u)) / 15u : 0u;
                DWORD roff = row_offs[y];
                sig = fnv1a_mix(sig, roff);
                if (roff >= 0x10u + h * 4u && roff < 0x1000000u) {
                    const BYTE *p = base + roff;
                    DWORD hdr = *(const DWORD *)p;
                    sig = fnv1a_mix(sig, hdr);
                    if (!(hdr & 0x8000u)) {
                        int len = (int)((int32_t)hdr >> 16);
                        if (len > 0) {
                            DWORD sample_n = (DWORD)len;
                            if (sample_n > w)
                                sample_n = w;
                            for (DWORD k = 0; k < sample_n && k < 4u; ++k)
                                sig = fnv1a_mix(sig, (DWORD)p[4u + k]);
                            sig = fnv1a_mix(sig, (DWORD)p[4u + sample_n / 2u]);
                        }
                    }
                }
            }
        } else {
            sig = sample_bytes_sig(sig, base + 0x10u, (size_t)w * (size_t)h);
        }
        pixels_id = base;
        kind = 2;
    } else {
        return NULL;
    }

    const DWORD hash = (DWORD)((((uintptr_t)tex_ptr >> 4) ^ raw_dim) * 2654435761u) % TEX_CACHE_CAP;
    DWORD free_slot = TEX_CACHE_CAP;
    DWORD lru_slot = 0;
    DWORD lru_age = 0xFFFFFFFFu;

    for (DWORD step = 0; step < TEX_CACHE_CAP; ++step) {
        DWORD idx = (hash + step) % TEX_CACHE_CAP;
        TexCacheEntry *e = &g_tex_cache[idx];
        if (e->tex_ptr == NULL) {
            if (free_slot == TEX_CACHE_CAP)
                free_slot = idx;
            break;
        }
        if (e->tex_ptr == TEX_TOMBSTONE) {
            if (free_slot == TEX_CACHE_CAP)
                free_slot = idx;
            continue;
        }
        if (e->tex_ptr == tex_ptr && e->pixels_ptr == pixels_id &&
            e->w == w && e->h == h && e->raw_dim == raw_dim && e->sig == sig && e->d3d_tex) {
            e->last_frame = g_frame_counter;
            return e;
        }
        if (e->tex_ptr == tex_ptr && e->raw_dim == raw_dim) {
            /* Тот же адрес, но изменились пиксели/размер — пересоздаём на месте. */
            if (e->d3d_tex)
                IDirect3DTexture9_Release(e->d3d_tex);
            memset(e, 0, sizeof(*e));
            e->tex_ptr = TEX_TOMBSTONE;
            if (g_tex_cache_count > 0)
                g_tex_cache_count--;
            free_slot = idx;
            break;
        }
        if (e->last_frame < lru_age) {
            lru_age = e->last_frame;
            lru_slot = idx;
        }
    }

    DWORD slot = (free_slot < TEX_CACHE_CAP) ? free_slot : lru_slot;
    TexCacheEntry *e = &g_tex_cache[slot];
    if (e->tex_ptr != NULL && e->tex_ptr != TEX_TOMBSTONE) {
        if (e->d3d_tex) {
            IDirect3DTexture9_Release(e->d3d_tex);
            e->d3d_tex = NULL;
        }
        e->tex_ptr = TEX_TOMBSTONE;
        if (g_tex_cache_count > 0)
            g_tex_cache_count--;
    }

    IDirect3DTexture9 *new_tex = NULL;
    if (FAILED(IDirect3DDevice9_CreateTexture(
            g_dev, w, h, 1, D3DUSAGE_DYNAMIC, D3DFMT_L8, D3DPOOL_DEFAULT, &new_tex, NULL)) || !new_tex)
        return NULL;

    D3DLOCKED_RECT lr;
    if (SUCCEEDED(IDirect3DTexture9_LockRect(new_tex, 0, &lr, NULL, D3DLOCK_DISCARD)) && lr.pBits) {
        BYTE *dst = (BYTE *)lr.pBits;
        if (kind == 2) {
            upload_ngb_to_l8(base, w, h, ngb_key, ngb_magic, dst, lr.Pitch);
        } else {
            const BYTE *src = (kind == 1) ? (const BYTE *)pixels_id : base;
            for (DWORD y = 0; y < h; ++y) {
                memcpy(dst, src, w);
                dst += lr.Pitch;
                src += w;
            }
        }
        IDirect3DTexture9_UnlockRect(new_tex, 0);
    }

    e->d3d_tex = new_tex;
    e->tex_ptr = tex_ptr;
    e->pixels_ptr = pixels_id;
    e->w = w;
    e->h = h;
    e->raw_dim = raw_dim;
    e->sig = sig;
    e->last_frame = g_frame_counter;
    g_tex_cache_count++;
    return e;
}

static BOOL fade_mem_readable(const void *p, SIZE_T sz)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!p || sz == 0)
        return FALSE;
    uintptr_t cur = (uintptr_t)p;
    uintptr_t end = cur + sz;
    if (end < cur)
        return FALSE;
    while (cur < end) {
        if (VirtualQuery((LPCVOID)cur, &mbi, sizeof(mbi)) != sizeof(mbi))
            return FALSE;
        if (mbi.State != MEM_COMMIT ||
            (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0 ||
            (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                            PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) == 0)
            return FALSE;
        uintptr_t reg_end = (uintptr_t)mbi.BaseAddress + (uintptr_t)mbi.RegionSize;
        if (reg_end <= cur)
            return FALSE;
        cur = reg_end;
    }
    return TRUE;
}

static BYTE clamp_u8_d(double v)
{
    int iv = (int)(v * 255.0 + 0.5);
    if (iv < 0) return 0;
    if (iv > 255) return 255;
    return (BYTE)iv;
}

static void build_alf_lut_and_params(const void *fd_ptr,
                                     DWORD num_levels,
                                     FadeCacheEntry *out,
                                     DWORD *out_lut256)
{
    /*
     * Оценка параметров .ALF и построение точной 256x1 LUT в premultiplied-alpha:
     * out_rgb = lut.rgb + (1 - lut.a) * bg_rgb  (SRCBLEND=ONE, DESTBLEND=INVSRCALPHA).
     * В NGI32 режим fade_mode == 2 оставляет пиксели > 0x20 (32) непрозрачными (pal[idx]),
     * а для fade_mode == 1/2 (1..32 или 256-строчные .ALF) смешивает по row[idx][bg].
     */
    double pal_r[256], pal_g[256], pal_b[256];
    double mbr = 0.0, mbg = 0.0, mbb = 0.0;
    for (int i = 0; i < 256; ++i) {
        DWORD c = g_pal_bgra[i];
        pal_r[i] = ((c >> 16) & 0xFF) / 255.0;
        pal_g[i] = ((c >> 8) & 0xFF) / 255.0;
        pal_b[i] = (c & 0xFF) / 255.0;
        mbr += pal_r[i];
        mbg += pal_g[i];
        mbb += pal_b[i];
    }
    mbr /= 256.0;
    mbg /= 256.0;
    mbb /= 256.0;
    double den = 0.0;
    for (int i = 0; i < 256; ++i) {
        double dr = pal_r[i] - mbr;
        double dg = pal_g[i] - mbg;
        double db = pal_b[i] - mbb;
        den += dr * dr + dg * dg + db * db;
    }

    const size_t rows_off = ngi_fd_off_rows();
    double global_sr = 1.0, global_sg = 1.0, global_sb = 1.0;
    if (num_levels >= 256 && fade_mem_readable(fd_ptr, rows_off + 256u * 8u)) {
        double sum_f = 0.0, sum_b = 0.0, sum_fb = 0.0;
        double sum_rf = 0.0, sum_rb = 0.0;
        double sum_gf = 0.0, sum_gb = 0.0;
        double sum_bf = 0.0, sum_bb = 0.0;
        int samples = 0;

        for (int i = 1; i < 16; ++i) {
            int fg = (i * 15) & 0xFF;
            int bg = ((i * 37 + 19) & 0xFF);
            if (bg == 0) bg = 128;
            const BYTE *row = *(const BYTE *const *)((const BYTE *)fd_ptr + rows_off + (size_t)fg * 8u);
            if (!fade_mem_readable(row, 256))
                continue;
            BYTE res = row[bg];
            samples++;

            double f_lum = (pal_r[fg] + pal_g[fg] + pal_b[fg]) / 3.0;
            double b_lum = (pal_r[bg] + pal_g[bg] + pal_b[bg]) / 3.0;

            sum_f += f_lum * f_lum;
            sum_b += b_lum * b_lum;
            sum_fb += f_lum * b_lum;

            sum_rf += pal_r[res] * f_lum; sum_rb += pal_r[res] * b_lum;
            sum_gf += pal_g[res] * f_lum; sum_gb += pal_g[res] * b_lum;
            sum_bf += pal_b[res] * f_lum; sum_bb += pal_b[res] * b_lum;
        }

        double det = sum_f * sum_b - sum_fb * sum_fb;
        double sr = 0.5, sg = 0.5, sb = 0.5, d = 0.5;
        if (samples >= 4 && det > 1e-6) {
            sr = ( sum_rf * sum_b - sum_rb * sum_fb) / det;
            sg = ( sum_gf * sum_b - sum_gb * sum_fb) / det;
            sb = ( sum_bf * sum_b - sum_bb * sum_fb) / det;
            double d_r = (-sum_rf * sum_fb + sum_rb * sum_f) / det;
            double d_g = (-sum_gf * sum_fb + sum_gb * sum_f) / det;
            double d_b = (-sum_bf * sum_fb + sum_bb * sum_f) / det;
            d = (d_r + d_g + d_b) / 3.0;
        }

        if (sr < 0.0) sr = 0.0; if (sr > 1.0) sr = 1.0;
        if (sg < 0.0) sg = 0.0; if (sg > 1.0) sg = 1.0;
        if (sb < 0.0) sb = 0.0; if (sb > 1.0) sb = 1.0;
        if (d < 0.0)  d = 0.0;  if (d > 1.0)  d = 1.0;

        global_sr = sr;
        global_sg = sg;
        global_sb = sb;

        if (d > 0.72) {
            out->alf_additive = TRUE;
            out->alf_alpha = 1.0f;
            out->alf_tint_r = (float)sr;
            out->alf_tint_g = (float)sg;
            out->alf_tint_b = (float)sb;
        } else {
            float a = 1.0f - (float)d;
            if (a < 0.1f) a = 0.1f;
            out->alf_additive = FALSE;
            out->alf_alpha = a;
            out->alf_tint_r = (float)(sr / a);
            out->alf_tint_g = (float)(sg / a);
            out->alf_tint_b = (float)(sb / a);
            if (out->alf_tint_r > 1.25f) out->alf_tint_r = 1.25f;
            if (out->alf_tint_g > 1.25f) out->alf_tint_g = 1.25f;
            if (out->alf_tint_b > 1.25f) out->alf_tint_b = 1.25f;
        }
    } else {
        /* 33-строчные (0..32) космические .ALF: для PS_FlatColor берём max-строку и 50% alpha. */
        DWORD max_r = (num_levels > 1u) ? (num_levels - 1u) : 0u;
        const BYTE *top_row = fade_mem_readable(fd_ptr, rows_off + (size_t)max_r * 8u + 8u)
            ? *(const BYTE *const *)((const BYTE *)fd_ptr + rows_off + (size_t)max_r * 8u) : NULL;
        if (top_row && fade_mem_readable(top_row, 256)) {
            BYTE c = top_row[0];
            out->alf_tint_r = (float)pal_r[c];
            out->alf_tint_g = (float)pal_g[c];
            out->alf_tint_b = (float)pal_b[c];
        } else {
            out->alf_tint_r = 1.0f;
            out->alf_tint_g = 1.0f;
            out->alf_tint_b = 1.0f;
        }
        out->alf_additive = FALSE;
        out->alf_alpha = 0.5f;
    }

    if (!out_lut256)
        return;

    for (int fg = 0; fg < 256; ++fg) {
        if (out->mode == 2 && fg > 32) {
            out_lut256[fg] = 0xFF000000u | (g_pal_bgra[fg] & 0x00FFFFFFu);
            continue;
        }
        if (num_levels >= 66 && out->alf_additive) {
            if (fg == 0) {
                out_lut256[fg] = 0x00000000u;
            } else {
                BYTE qr = clamp_u8_d(pal_r[fg] * global_sr);
                BYTE qg = clamp_u8_d(pal_g[fg] * global_sg);
                BYTE qb = clamp_u8_d(pal_b[fg] * global_sb);
                out_lut256[fg] = ((DWORD)qr << 16) | ((DWORD)qg << 8) | (DWORD)qb;
            }
            continue;
        }

        DWORD ridx = ((DWORD)fg < num_levels) ? (DWORD)fg : (num_levels - 1u);
        const BYTE *row = fade_mem_readable(fd_ptr, rows_off + (size_t)ridx * 8u + 8u)
            ? *(const BYTE *const *)((const BYTE *)fd_ptr + rows_off + (size_t)ridx * 8u) : NULL;
        if (!row || !fade_mem_readable(row, 256)) {
            out_lut256[fg] = (fg == 0) ? 0x00000000u : (0x80000000u | (g_pal_bgra[fg] & 0x00FFFFFFu));
            continue;
        }

        int id_cnt = 0;
        double mor = 0.0, mog = 0.0, mob = 0.0;
        for (int bg = 0; bg < 256; ++bg) {
            BYTE res = row[bg];
            if (res == (BYTE)bg)
                ++id_cnt;
            mor += pal_r[res];
            mog += pal_g[res];
            mob += pal_b[res];
        }
        if (id_cnt >= 250) {
            out_lut256[fg] = 0x00000000u;
            continue;
        }
        mor /= 256.0;
        mog /= 256.0;
        mob /= 256.0;

        double num = 0.0;
        for (int bg = 0; bg < 256; ++bg) {
            BYTE res = row[bg];
            num += (pal_r[bg] - mbr) * (pal_r[res] - mor) +
                   (pal_g[bg] - mbg) * (pal_g[res] - mog) +
                   (pal_b[bg] - mbb) * (pal_b[res] - mob);
        }
        double d_row = (den > 1e-6) ? (num / den) : 0.0;
        if (d_row < 0.0) d_row = 0.0;
        if (d_row > 1.0) d_row = 1.0;

        double c_r = mor - d_row * mbr;
        double c_g = mog - d_row * mbg;
        double c_b = mob - d_row * mbb;
        double a_row = 1.0 - d_row;

        BYTE qa = clamp_u8_d(a_row);
        BYTE qr = clamp_u8_d(c_r);
        BYTE qg = clamp_u8_d(c_g);
        BYTE qb = clamp_u8_d(c_b);
        out_lut256[fg] = ((DWORD)qa << 24) | ((DWORD)qr << 16) | ((DWORD)qg << 8) | (DWORD)qb;
    }
}

static FadeCacheEntry *get_or_upload_fade_locked(const void *fd_ptr, int mode)
{
    if (!fd_ptr)
        return NULL;

    const DWORD hash = (DWORD)((((uintptr_t)fd_ptr >> 4) ^ (DWORD)mode) * 2654435761u) % FADE_CACHE_CAP;
    DWORD free_slot = FADE_CACHE_CAP;
    DWORD lru_slot = 0;
    DWORD lru_age = 0xFFFFFFFFu;

    for (DWORD step = 0; step < FADE_CACHE_CAP; ++step) {
        DWORD idx = (hash + step) % FADE_CACHE_CAP;
        FadeCacheEntry *e = &g_fade_cache[idx];
        if (e->fd_ptr == fd_ptr && e->mode == mode &&
            e->d3d_tex != NULL && (mode == 0 || e->pal_gen == g_pal_gen)) {
            e->last_frame = g_frame_counter;
            return e;
        }
        if (e->fd_ptr == NULL) {
            if (free_slot == FADE_CACHE_CAP)
                free_slot = idx;
            break;
        }
        if (e->last_frame < lru_age) {
            lru_age = e->last_frame;
            lru_slot = idx;
        }
    }

    const size_t rows_off = ngi_fd_off_rows();
    if (!fade_mem_readable(fd_ptr, rows_off + 8u))
        return NULL;
    DWORD num_levels = *(const DWORD *)fd_ptr;
    if (num_levels == 0 || num_levels > 512)
        return NULL;

    DWORD slot = (free_slot < FADE_CACHE_CAP) ? free_slot : lru_slot;
    FadeCacheEntry *e = &g_fade_cache[slot];
    if (e->d3d_tex) {
        IDirect3DTexture9_Release(e->d3d_tex);
        e->d3d_tex = NULL;
    }
    memset(e, 0, sizeof(*e));
    e->fd_ptr = fd_ptr;
    e->mode = mode;
    e->num_levels = num_levels;
    e->pal_gen = g_pal_gen;
    e->last_frame = g_frame_counter;

    if (mode != 0) {
        DWORD lut[256];
        build_alf_lut_and_params(fd_ptr, num_levels, e, lut);
        if (FAILED(IDirect3DDevice9_CreateTexture(
                g_dev, 256, 1, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &e->d3d_tex, NULL)) || !e->d3d_tex)
            return NULL;
        D3DLOCKED_RECT lr;
        if (SUCCEEDED(IDirect3DTexture9_LockRect(e->d3d_tex, 0, &lr, NULL, D3DLOCK_DISCARD)) && lr.pBits) {
            memcpy(lr.pBits, lut, sizeof(lut));
            IDirect3DTexture9_UnlockRect(e->d3d_tex, 0);
        }
        return e;
    }

    if (!fade_mem_readable(fd_ptr, rows_off + (size_t)num_levels * 8u))
        return NULL;

    if (FAILED(IDirect3DDevice9_CreateTexture(
            g_dev, 256, num_levels, 1, D3DUSAGE_DYNAMIC, D3DFMT_L8, D3DPOOL_DEFAULT, &e->d3d_tex, NULL)) || !e->d3d_tex)
        return NULL;

    D3DLOCKED_RECT lr;
    if (SUCCEEDED(IDirect3DTexture9_LockRect(e->d3d_tex, 0, &lr, NULL, D3DLOCK_DISCARD)) && lr.pBits) {
        BYTE *dst = (BYTE *)lr.pBits;
        for (DWORD l = 0; l < num_levels; ++l) {
            const BYTE *row = *(const BYTE *const *)((const BYTE *)fd_ptr + rows_off + l * 8);
            if (row && fade_mem_readable(row, 256))
                memcpy(dst, row, 256);
            else
                for (int x = 0; x < 256; ++x) dst[x] = (BYTE)x;
            dst += lr.Pitch;
        }
        IDirect3DTexture9_UnlockRect(e->d3d_tex, 0);
    }

    return e;
}

static BOOL push_vbuf_verts_locked(const NgiD3d9Vertex *verts, DWORD count, DWORD *out_start)
{
    if (!ensure_vbuf_locked() || !verts || count == 0 || count > VBUF_CAP_VERTS)
        return FALSE;

    DWORD lock_flags = D3DLOCK_NOOVERWRITE;
    if (g_vbuf_cursor + count > VBUF_CAP_VERTS) {
        g_vbuf_cursor = 0;
        lock_flags = D3DLOCK_DISCARD;
    }

    void *ptr = NULL;
    HRESULT hr = IDirect3DVertexBuffer9_Lock(
        g_vbuf, g_vbuf_cursor * sizeof(NgiD3d9Vertex),
        count * sizeof(NgiD3d9Vertex), &ptr, lock_flags);
    if (FAILED(hr) || !ptr)
        return FALSE;

    memcpy(ptr, verts, count * sizeof(NgiD3d9Vertex));
    IDirect3DVertexBuffer9_Unlock(g_vbuf);

    *out_start = g_vbuf_cursor;
    g_vbuf_cursor += count;
    return TRUE;
}

static void set_sampler_point_clamp_locked(DWORD stage, DWORD addr_uv)
{
    IDirect3DDevice9_SetSamplerState(g_dev, stage, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    IDirect3DDevice9_SetSamplerState(g_dev, stage, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    IDirect3DDevice9_SetSamplerState(g_dev, stage, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    IDirect3DDevice9_SetSamplerState(g_dev, stage, D3DSAMP_ADDRESSU, addr_uv);
    IDirect3DDevice9_SetSamplerState(g_dev, stage, D3DSAMP_ADDRESSV, addr_uv);
}

static void apply_draw_state_locked(const void *tex_ptr,
                                    DWORD raw_dim,
                                    const void *fade_ptr,
                                    int fade_mode,
                                    int color_key0,
                                    int uv_clamp,
                                    BOOL z_enable,
                                    BOOL z_write,
                                    BOOL is_lines,
                                    const RECT *scissor_rc,
                                    BOOL has_scissor)
{
    sync_palette_locked();

    TexCacheEntry *te = tex_ptr ? get_or_upload_texture_locked(tex_ptr, raw_dim) : NULL;
    FadeCacheEntry *fe = fade_ptr ? get_or_upload_fade_locked(fade_ptr, fade_mode) : NULL;

    if (!g_sc.valid) {
        IDirect3DDevice9_SetVertexDeclaration(g_dev, g_3d_vdecl);
        IDirect3DDevice9_SetVertexShader(g_dev, g_vs_world3d);
        IDirect3DDevice9_SetStreamSource(g_dev, 0, g_vbuf, 0, sizeof(NgiD3d9Vertex));
        IDirect3DDevice9_SetRenderState(g_dev, D3DRS_CULLMODE, D3DCULL_NONE);
        IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ALPHATESTENABLE, FALSE);
        IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        IDirect3DDevice9_SetRenderState(g_dev, D3DRS_BLENDOP, D3DBLENDOP_ADD);
        IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        g_sc.z_enable     = !z_enable;
        g_sc.z_write      = !z_write;
        g_sc.has_scissor  = !has_scissor;
        g_sc.blend_kind   = -1;
        g_sc.ps           = NULL;
        g_sc.tex0         = NULL;
        g_sc.tex1         = NULL;
        g_sc.tex2         = NULL;
        g_sc.addr0        = 0xFFFFFFFFu;
        g_sc.tint_valid   = FALSE;
        g_sc.fade_c_valid = FALSE;
        g_sc.samp1_init   = FALSE;
        g_sc.samp2_init   = FALSE;
        g_sc.valid        = TRUE;
    }

    if (g_sc.z_enable != z_enable) {
        g_sc.z_enable = z_enable;
        IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ZENABLE, z_enable ? TRUE : FALSE);
    }
    if (g_sc.z_write != z_write) {
        g_sc.z_write = z_write;
        IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ZWRITEENABLE, z_write ? TRUE : FALSE);
    }

    if (g_sc.has_scissor != has_scissor) {
        g_sc.has_scissor = has_scissor;
        IDirect3DDevice9_SetRenderState(g_dev, D3DRS_SCISSORTESTENABLE, has_scissor ? TRUE : FALSE);
        if (has_scissor) {
            g_sc.scissor_rc = *scissor_rc;
            IDirect3DDevice9_SetScissorRect(g_dev, scissor_rc);
        }
    } else if (has_scissor && !EqualRect(&g_sc.scissor_rc, scissor_rc)) {
        g_sc.scissor_rc = *scissor_rc;
        IDirect3DDevice9_SetScissorRect(g_dev, scissor_rc);
    }

    BOOL use_alf_lut = (!is_lines && te && fade_mode != 0 && fe && fe->d3d_tex);
    int want_blend = 0;
    float want_tint[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    BOOL need_tint = FALSE;
    if (use_alf_lut) {
        want_blend = 1;
    } else if (fade_mode != 0 && fe) {
        want_blend = fe->alf_additive ? 2 : 3;
        want_tint[0] = fe->alf_tint_r;
        want_tint[1] = fe->alf_tint_g;
        want_tint[2] = fe->alf_tint_b;
        want_tint[3] = fe->alf_alpha;
        need_tint = TRUE;
    } else if (fade_mode != 0) {
        want_blend = (fade_mode == 2) ? 2 : 3;
        want_tint[0] = 1.0f;
        want_tint[1] = 1.0f;
        want_tint[2] = 1.0f;
        want_tint[3] = 0.5f;
        need_tint = TRUE;
    }

    if (g_sc.blend_kind != want_blend) {
        g_sc.blend_kind = want_blend;
        if (want_blend == 0) {
            IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ALPHABLENDENABLE, FALSE);
        } else {
            IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ALPHABLENDENABLE, TRUE);
            IDirect3DDevice9_SetRenderState(g_dev, D3DRS_SRCBLEND,
                                            (want_blend == 1) ? D3DBLEND_ONE : D3DBLEND_SRCALPHA);
            IDirect3DDevice9_SetRenderState(g_dev, D3DRS_DESTBLEND,
                                            (want_blend == 2) ? D3DBLEND_ONE : D3DBLEND_INVSRCALPHA);
        }
    }
    if (need_tint && (!g_sc.tint_valid || memcmp(g_sc.tint, want_tint, sizeof(want_tint)) != 0)) {
        memcpy(g_sc.tint, want_tint, sizeof(want_tint));
        g_sc.tint_valid = TRUE;
        IDirect3DDevice9_SetPixelShaderConstantF(g_dev, 1, want_tint, 1);
    }

    if (is_lines || !te) {
        if (g_sc.ps != g_ps_flat) {
            g_sc.ps = g_ps_flat;
            IDirect3DDevice9_SetPixelShader(g_dev, g_ps_flat);
        }
        return;
    }

    const DWORD addr = uv_clamp ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP;
    if (g_sc.tex0 != te->d3d_tex) {
        g_sc.tex0 = te->d3d_tex;
        IDirect3DDevice9_SetTexture(g_dev, 0, (IDirect3DBaseTexture9 *)te->d3d_tex);
    }
    if (g_sc.addr0 != addr) {
        g_sc.addr0 = addr;
        IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_ADDRESSU, addr);
        IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_ADDRESSV, addr);
    }

    if (g_sc.tex1 != g_pal_tex) {
        g_sc.tex1 = g_pal_tex;
        IDirect3DDevice9_SetTexture(g_dev, 1, (IDirect3DBaseTexture9 *)g_pal_tex);
        if (!g_sc.samp1_init) {
            g_sc.samp1_init = TRUE;
            set_sampler_point_clamp_locked(1, D3DTADDRESS_CLAMP);
        }
    }

    IDirect3DPixelShader9 *want_ps = NULL;
    if (use_alf_lut) {
        if (g_sc.tex2 != fe->d3d_tex) {
            g_sc.tex2 = fe->d3d_tex;
            IDirect3DDevice9_SetTexture(g_dev, 2, (IDirect3DBaseTexture9 *)fe->d3d_tex);
            if (!g_sc.samp2_init) {
                g_sc.samp2_init = TRUE;
                set_sampler_point_clamp_locked(2, D3DTADDRESS_CLAMP);
            }
        }
        want_ps = (color_key0 || fade_mode == 2) ? g_ps_pal_alf_key0 : g_ps_pal_alf;
    } else if (fade_mode == 0 && fe && fe->d3d_tex) {
        float fade_c[4] = {
            (fe->num_levels > 1) ? (float)(fe->num_levels - 1) : 0.0f,
            1.0f / (float)fe->num_levels,
            0.0f, 0.0f
        };
        if (!g_sc.fade_c_valid || memcmp(g_sc.fade_c, fade_c, sizeof(fade_c)) != 0) {
            memcpy(g_sc.fade_c, fade_c, sizeof(fade_c));
            g_sc.fade_c_valid = TRUE;
            IDirect3DDevice9_SetPixelShaderConstantF(g_dev, 0, fade_c, 1);
        }
        if (g_sc.tex2 != fe->d3d_tex) {
            g_sc.tex2 = fe->d3d_tex;
            IDirect3DDevice9_SetTexture(g_dev, 2, (IDirect3DBaseTexture9 *)fe->d3d_tex);
            if (!g_sc.samp2_init) {
                g_sc.samp2_init = TRUE;
                set_sampler_point_clamp_locked(2, D3DTADDRESS_CLAMP);
            }
        }
        want_ps = color_key0 ? g_ps_pal_lit_key0 : g_ps_pal_lit;
    } else {
        want_ps = color_key0 ? g_ps_pal_unlit_key0 : g_ps_pal_unlit;
    }

    if (g_sc.ps != want_ps) {
        g_sc.ps = want_ps;
        IDirect3DDevice9_SetPixelShader(g_dev, want_ps);
    }
}

static void flush_opaque_queue_locked(void)
{
    if (g_opaque_cmd_cnt == 0 || g_opaque_vert_cnt == 0) {
        g_opaque_cmd_cnt = 0;
        g_opaque_vert_cnt = 0;
        return;
    }

    DWORD base_vb = 0;
    if (push_vbuf_verts_locked(g_opaque_verts, g_opaque_vert_cnt, &base_vb)) {
        for (DWORD i = 0; i < g_opaque_cmd_cnt; ++i) {
            const QueuedDrawCmd *c = &g_opaque_cmds[i];
            apply_draw_state_locked(c->tex_ptr, c->raw_dim, c->fade_ptr, c->fade_mode,
                                    c->color_key0, c->uv_clamp,
                                    c->z_enable, c->z_write, c->is_lines,
                                    &c->scissor_rc, c->has_scissor);
            IDirect3DDevice9_DrawPrimitive(
                g_dev, c->is_lines ? D3DPT_LINELIST : D3DPT_TRIANGLELIST,
                base_vb + c->start_vert, c->prim_count);
            if (!c->is_lines) {
                g_cur_frame_draws++;
                g_cur_frame_tris += c->prim_count;
                g_d3d9_diag[14]++;
                g_d3d9_diag[15] += c->prim_count;
            }
        }
    }
    g_opaque_cmd_cnt = 0;
    g_opaque_vert_cnt = 0;
}

static void flush_alpha_queue_locked(void)
{
    if (g_alpha_cmd_cnt == 0 || g_alpha_vert_cnt == 0) {
        g_alpha_cmd_cnt = 0;
        g_alpha_vert_cnt = 0;
        return;
    }

    DWORD base_vb = 0;
    if (push_vbuf_verts_locked(g_alpha_verts, g_alpha_vert_cnt, &base_vb)) {
        for (DWORD i = 0; i < g_alpha_cmd_cnt; ++i) {
            const QueuedDrawCmd *c = &g_alpha_cmds[i];
            apply_draw_state_locked(c->tex_ptr, c->raw_dim, c->fade_ptr, c->fade_mode,
                                    c->color_key0, c->uv_clamp,
                                    c->z_enable, FALSE, c->is_lines,
                                    &c->scissor_rc, c->has_scissor);
            IDirect3DDevice9_DrawPrimitive(
                g_dev, c->is_lines ? D3DPT_LINELIST : D3DPT_TRIANGLELIST,
                base_vb + c->start_vert, c->prim_count);
        }
    }
    g_alpha_cmd_cnt = 0;
    g_alpha_vert_cnt = 0;
}

/* ---------------- Публичный API ---------------- */

BOOL ngi_d3d9_is_supported(void)
{
    lock_d3d9();
    BOOL ok = ensure_factory_locked();
    unlock_d3d9();
    return ok;
}

void ngi_d3d9_get_max_rt_size(DWORD *out_w, DWORD *out_h)
{
    lock_d3d9();
    if (out_w) *out_w = g_max_rt_w;
    if (out_h) *out_h = g_max_rt_h;
    unlock_d3d9();
}

void ngi_d3d9_on_window_resize(HWND hwnd)
{
    lock_d3d9();
    if (g_dev && g_hwnd == hwnd && IsWindow(hwnd)) {
        RECT cr;
        if (GetClientRect(hwnd, &cr) && cr.right > 0 && cr.bottom > 0)
            ensure_device_locked(hwnd, (DWORD)cr.right, (DWORD)cr.bottom);
    }
    unlock_d3d9();
    frame_interp_invalidate();
}

void ngi_d3d9_shutdown(void)
{
    frame_interp_invalidate();
    lock_d3d9();
    release_device_locked();
    if (g_d3d_ex) {
        IDirect3D9Ex_Release(g_d3d_ex);
        g_d3d_ex = NULL;
        g_d3d = NULL;
    } else if (g_d3d) {
        IDirect3D9_Release(g_d3d);
        g_d3d = NULL;
    }
    unlock_d3d9();
}

void ngi_d3d9_set_palette_entries(const PALETTEENTRY *entries_256)
{
    if (!entries_256)
        return;
    lock_d3d9();
    BOOL changed = FALSE;
    for (int i = 0; i < 256; ++i) {
        DWORD bgra = 0xFF000000u |
                     ((DWORD)entries_256[i].peRed << 16) |
                     ((DWORD)entries_256[i].peGreen << 8) |
                     ((DWORD)entries_256[i].peBlue);
        if (g_pal_bgra[i] != bgra) {
            g_pal_bgra[i] = bgra;
            changed = TRUE;
        }
    }
    if (changed) {
        g_pal_dirty = TRUE;
        g_pal_gen++;
    }
    unlock_d3d9();
}

void ngi_d3d9_set_palette_bgra(const DWORD *bgra_256)
{
    if (!bgra_256)
        return;
    lock_d3d9();
    for (int i = 0; i < 256; ++i) {
        DWORD v = bgra_256[i] | 0xFF000000u;
        if (g_pal_bgra[i] != v) {
            g_pal_bgra[i] = v;
            g_pal_dirty = TRUE;
        }
    }
    if (g_pal_dirty)
        g_pal_gen++;
    unlock_d3d9();
}

DWORD ngi_d3d9_get_palette_bgra(BYTE idx)
{
    lock_d3d9();
    DWORD c = g_pal_bgra[idx];
    unlock_d3d9();
    return c;
}

void ngi_d3d9_invalidate_texture(const void *tex_ptr)
{
    if (!tex_ptr || !g_dev)
        return;
    lock_d3d9();
    if (g_tex_cache_count == 0) {
        unlock_d3d9();
        return;
    }
    BOOL removed = FALSE;
    for (DWORD i = 0; i < TEX_CACHE_CAP; ++i) {
        const void *tp = g_tex_cache[i].tex_ptr;
        if (tp != NULL && tp != TEX_TOMBSTONE &&
            (tp == tex_ptr || g_tex_cache[i].pixels_ptr == tex_ptr)) {
            if (g_tex_cache[i].d3d_tex)
                IDirect3DTexture9_Release(g_tex_cache[i].d3d_tex);
            memset(&g_tex_cache[i], 0, sizeof(g_tex_cache[i]));
            g_tex_cache[i].tex_ptr = TEX_TOMBSTONE;
            if (g_tex_cache_count > 0)
                g_tex_cache_count--;
            removed = TRUE;
        }
    }
    unlock_d3d9();
    if (removed)
        frame_interp_invalidate();
}

void ngi_d3d9_invalidate_fade(const void *fade_data_ptr)
{
    if (!fade_data_ptr)
        return;
    lock_d3d9();
    for (DWORD i = 0; i < FADE_CACHE_CAP; ++i) {
        if (g_fade_cache[i].fd_ptr == fade_data_ptr) {
            if (g_fade_cache[i].d3d_tex)
                IDirect3DTexture9_Release(g_fade_cache[i].d3d_tex);
            memset(&g_fade_cache[i], 0, sizeof(g_fade_cache[i]));
        }
    }
    unlock_d3d9();
    frame_interp_invalidate();
}

BOOL ngi_d3d9_begin_scene_3d(HWND hwnd, DWORD rt_w, DWORD rt_h)
{
    if (!hwnd || !IsWindow(hwnd) || rt_w == 0 || rt_h == 0)
        return FALSE;

    RECT cr = { 0, 0, (LONG)rt_w, (LONG)rt_h };
    GetClientRect(hwnd, &cr);
    if (cr.right <= 0 || cr.bottom <= 0)
        return FALSE;

    lock_d3d9();
    if (!ensure_device_locked(hwnd, (DWORD)cr.right, (DWORD)cr.bottom) ||
        !ensure_rt3d_locked(rt_w, rt_h) || !ensure_vbuf_locked()) {
        unlock_d3d9();
        return FALSE;
    }

    if (g_in_scene_3d && g_scene_began) {
        IDirect3DDevice9_EndScene(g_dev);
        g_scene_began = FALSE;
    }

    g_frame_counter++;
    g_alpha_vert_cnt = 0;
    g_alpha_cmd_cnt = 0;
    g_opaque_vert_cnt = 0;
    g_opaque_cmd_cnt = 0;
    g_has_scissor = FALSE;
    g_sc.valid = FALSE;

    IDirect3DDevice9_SetRenderTarget(g_dev, 0, g_rt3d_surf);
    IDirect3DDevice9_SetDepthStencilSurface(g_dev, g_rt3d_depth);

    D3DVIEWPORT9 vp = { 0, 0, rt_w, rt_h, 0.0f, 1.0f };
    IDirect3DDevice9_SetViewport(g_dev, &vp);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_SCISSORTESTENABLE, FALSE);
    IDirect3DDevice9_Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF000000u, 1.0f, 0);

    if (SUCCEEDED(IDirect3DDevice9_BeginScene(g_dev))) {
        g_in_scene_3d = TRUE;
        g_scene_began = TRUE;
        unlock_d3d9();
        return TRUE;
    }

    g_in_scene_3d = FALSE;
    g_scene_began = FALSE;
    unlock_d3d9();
    return FALSE;
}

BOOL ngi_d3d9_in_scene_3d(void)
{
    return g_in_scene_3d;
}

BOOL ngi_d3d9_has_frame_3d(void)
{
    return (g_rt3d_has_frame || g_in_scene_3d) && (g_rt3d_tex != NULL);
}

DWORD ngi_d3d9_get_frame_idx(void)
{
    return g_d3d9_diag[2];
}

void ngi_d3d9_discard_scene_3d(void)
{
    lock_d3d9();
    if (g_dev && g_scene_began) {
        IDirect3DDevice9_EndScene(g_dev);
        IDirect3DSurface9 *bb_color = NULL;
        IDirect3DDevice9_GetBackBuffer(g_dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb_color);
        if (bb_color) {
            IDirect3DDevice9_SetRenderTarget(g_dev, 0, bb_color);
            IDirect3DDevice9_Release(bb_color);
        }
        IDirect3DDevice9_SetDepthStencilSurface(g_dev, NULL);
    }
    g_scene_began = FALSE;
    g_in_scene_3d = FALSE;
    g_rt3d_has_frame = FALSE;
    g_alpha_vert_cnt = 0;
    g_alpha_cmd_cnt = 0;
    g_opaque_vert_cnt = 0;
    g_opaque_cmd_cnt = 0;
    g_sc.valid = FALSE;
    unlock_d3d9();
}

void ngi_d3d9_clear_3d(DWORD clear_flags, DWORD clear_bgra, float clear_z, const RECT *scissor_rc)
{
    if (!g_in_scene_3d || !clear_flags)
        return;
    lock_d3d9();
    if (g_in_scene_3d && g_dev) {
        DWORD d3d_flags = 0;
        if (clear_flags & 1u) d3d_flags |= D3DCLEAR_TARGET;
        if (clear_flags & 2u) d3d_flags |= D3DCLEAR_ZBUFFER;
        if (d3d_flags) {
            if (g_opaque_cmd_cnt > 0)
                flush_opaque_queue_locked();
            if ((d3d_flags & D3DCLEAR_ZBUFFER) && g_alpha_cmd_cnt > 0)
                flush_alpha_queue_locked();
            if (scissor_rc) {
                IDirect3DDevice9_SetRenderState(g_dev, D3DRS_SCISSORTESTENABLE, TRUE);
                IDirect3DDevice9_SetScissorRect(g_dev, scissor_rc);
            } else {
                IDirect3DDevice9_SetRenderState(g_dev, D3DRS_SCISSORTESTENABLE, FALSE);
            }
            g_sc.valid = FALSE;
            IDirect3DDevice9_Clear(g_dev, 0, NULL, d3d_flags, clear_bgra, clear_z, 0);
        }
    }
    unlock_d3d9();
}

void ngi_d3d9_set_scissor(const RECT *scissor_rc)
{
    lock_d3d9();
    if (scissor_rc) {
        g_cur_scissor = *scissor_rc;
        g_has_scissor = TRUE;
    } else {
        g_has_scissor = FALSE;
    }
    unlock_d3d9();
}

void ngi_d3d9_draw_triangles_ex(const NgiD3d9Vertex *verts,
                                int nverts,
                                const void *tex_ptr,
                                DWORD raw_dim,
                                const void *fade_ptr,
                                int fade_mode,
                                int color_key0,
                                int uv_clamp,
                                int z_mode,
                                int defer_alpha)
{
    if (!verts || nverts < 3 || !g_in_scene_3d)
        return;

    lock_d3d9();
    if (!g_in_scene_3d || !g_scene_began) {
        unlock_d3d9();
        return;
    }

    BOOL z_enable = (z_mode != NGI_D3D9_Z_NONE);
    BOOL z_write = (z_mode == 1) && (fade_mode == 0);

    if (fade_mode != 0 && defer_alpha) {
        if (g_alpha_cmd_cnt < MAX_ALPHA_CMDS &&
            g_alpha_vert_cnt + (DWORD)nverts <= MAX_ALPHA_VERTS) {
            QueuedDrawCmd *c = &g_alpha_cmds[g_alpha_cmd_cnt++];
            c->is_lines = FALSE;
            c->start_vert = g_alpha_vert_cnt;
            c->prim_count = (DWORD)(nverts / 3);
            c->tex_ptr = tex_ptr;
            c->raw_dim = raw_dim;
            c->fade_ptr = fade_ptr;
            c->fade_mode = fade_mode;
            c->color_key0 = color_key0;
            c->uv_clamp = uv_clamp;
            c->z_enable = z_enable;
            c->z_write = FALSE;
            c->scissor_rc = g_cur_scissor;
            c->has_scissor = g_has_scissor;
            memcpy(&g_alpha_verts[g_alpha_vert_cnt], verts, (size_t)nverts * sizeof(NgiD3d9Vertex));
            g_alpha_vert_cnt += (DWORD)nverts;
        }
        unlock_d3d9();
        return;
    }

    if ((DWORD)nverts <= MAX_OPAQUE_VERTS) {
        if (g_opaque_cmd_cnt > 0 &&
            g_opaque_vert_cnt + (DWORD)nverts <= MAX_OPAQUE_VERTS) {
            QueuedDrawCmd *last = &g_opaque_cmds[g_opaque_cmd_cnt - 1];
            if (!last->is_lines &&
                last->tex_ptr == tex_ptr &&
                last->raw_dim == raw_dim &&
                last->fade_ptr == fade_ptr &&
                last->fade_mode == fade_mode &&
                last->color_key0 == color_key0 &&
                last->uv_clamp == uv_clamp &&
                last->z_enable == z_enable &&
                last->z_write == z_write &&
                last->has_scissor == g_has_scissor &&
                (!g_has_scissor || EqualRect(&last->scissor_rc, &g_cur_scissor))) {
                memcpy(&g_opaque_verts[g_opaque_vert_cnt], verts, (size_t)nverts * sizeof(NgiD3d9Vertex));
                g_opaque_vert_cnt += (DWORD)nverts;
                last->prim_count += (DWORD)(nverts / 3);
                unlock_d3d9();
                return;
            }
        }
        if (g_opaque_cmd_cnt >= MAX_OPAQUE_CMDS ||
            g_opaque_vert_cnt + (DWORD)nverts > MAX_OPAQUE_VERTS) {
            flush_opaque_queue_locked();
        }
        QueuedDrawCmd *c = &g_opaque_cmds[g_opaque_cmd_cnt++];
        c->is_lines = FALSE;
        c->start_vert = g_opaque_vert_cnt;
        c->prim_count = (DWORD)(nverts / 3);
        c->tex_ptr = tex_ptr;
        c->raw_dim = raw_dim;
        c->fade_ptr = fade_ptr;
        c->fade_mode = fade_mode;
        c->color_key0 = color_key0;
        c->uv_clamp = uv_clamp;
        c->z_enable = z_enable;
        c->z_write = z_write;
        c->scissor_rc = g_cur_scissor;
        c->has_scissor = g_has_scissor;
        memcpy(&g_opaque_verts[g_opaque_vert_cnt], verts, (size_t)nverts * sizeof(NgiD3d9Vertex));
        g_opaque_vert_cnt += (DWORD)nverts;
        unlock_d3d9();
        return;
    }

    flush_opaque_queue_locked();
    DWORD start = 0;
    if (push_vbuf_verts_locked(verts, (DWORD)nverts, &start)) {
        apply_draw_state_locked(tex_ptr, raw_dim, fade_ptr, fade_mode, color_key0, uv_clamp,
                                z_enable, z_write, FALSE,
                                &g_cur_scissor, g_has_scissor);
        IDirect3DDevice9_DrawPrimitive(g_dev, D3DPT_TRIANGLELIST, start, (UINT)(nverts / 3));
        g_cur_frame_draws++;
        g_cur_frame_tris += (DWORD)(nverts / 3);
        g_d3d9_diag[14]++;
        g_d3d9_diag[15] += (DWORD)(nverts / 3);
    }
    unlock_d3d9();
}

void ngi_d3d9_draw_triangles(const NgiD3d9Vertex *verts,
                             int nverts,
                             const void *tex_ptr,
                             const void *fade_ptr,
                             int fade_mode,
                             int color_key0,
                             int uv_clamp,
                             int z_write)
{
    ngi_d3d9_draw_triangles_ex(verts, nverts, tex_ptr, 0, fade_ptr, fade_mode,
                               color_key0, uv_clamp, z_write ? 1 : 0, 1);
}

void ngi_d3d9_draw_lines(const NgiD3d9Vertex *verts,
                         int nverts,
                         const void *fade_ptr,
                         int fade_mode)
{
    if (!verts || nverts < 2 || !g_in_scene_3d)
        return;

    lock_d3d9();
    if (!g_in_scene_3d || !g_scene_began) {
        unlock_d3d9();
        return;
    }

    if (fade_mode != 0) {
        if (g_alpha_cmd_cnt < MAX_ALPHA_CMDS &&
            g_alpha_vert_cnt + (DWORD)nverts <= MAX_ALPHA_VERTS) {
            QueuedDrawCmd *c = &g_alpha_cmds[g_alpha_cmd_cnt++];
            c->is_lines = TRUE;
            c->start_vert = g_alpha_vert_cnt;
            c->prim_count = (DWORD)(nverts / 2);
            c->tex_ptr = NULL;
            c->raw_dim = 0;
            c->fade_ptr = fade_ptr;
            c->fade_mode = fade_mode;
            c->color_key0 = 0;
            c->uv_clamp = 0;
            c->z_enable = FALSE;
            c->z_write = FALSE;
            c->scissor_rc = g_cur_scissor;
            c->has_scissor = g_has_scissor;
            memcpy(&g_alpha_verts[g_alpha_vert_cnt], verts, (size_t)nverts * sizeof(NgiD3d9Vertex));
            g_alpha_vert_cnt += (DWORD)nverts;
        }
        unlock_d3d9();
        return;
    }

    if ((DWORD)nverts <= MAX_OPAQUE_VERTS) {
        if (g_opaque_cmd_cnt > 0 &&
            g_opaque_vert_cnt + (DWORD)nverts <= MAX_OPAQUE_VERTS) {
            QueuedDrawCmd *last = &g_opaque_cmds[g_opaque_cmd_cnt - 1];
            if (last->is_lines &&
                last->fade_ptr == fade_ptr &&
                last->fade_mode == 0 &&
                last->has_scissor == g_has_scissor &&
                (!g_has_scissor || EqualRect(&last->scissor_rc, &g_cur_scissor))) {
                memcpy(&g_opaque_verts[g_opaque_vert_cnt], verts, (size_t)nverts * sizeof(NgiD3d9Vertex));
                g_opaque_vert_cnt += (DWORD)nverts;
                last->prim_count += (DWORD)(nverts / 2);
                unlock_d3d9();
                return;
            }
        }
        if (g_opaque_cmd_cnt >= MAX_OPAQUE_CMDS ||
            g_opaque_vert_cnt + (DWORD)nverts > MAX_OPAQUE_VERTS) {
            flush_opaque_queue_locked();
        }
        QueuedDrawCmd *c = &g_opaque_cmds[g_opaque_cmd_cnt++];
        c->is_lines = TRUE;
        c->start_vert = g_opaque_vert_cnt;
        c->prim_count = (DWORD)(nverts / 2);
        c->tex_ptr = NULL;
        c->raw_dim = 0;
        c->fade_ptr = fade_ptr;
        c->fade_mode = 0;
        c->color_key0 = 0;
        c->uv_clamp = 0;
        c->z_enable = FALSE;
        c->z_write = FALSE;
        c->scissor_rc = g_cur_scissor;
        c->has_scissor = g_has_scissor;
        memcpy(&g_opaque_verts[g_opaque_vert_cnt], verts, (size_t)nverts * sizeof(NgiD3d9Vertex));
        g_opaque_vert_cnt += (DWORD)nverts;
        unlock_d3d9();
        return;
    }

    flush_opaque_queue_locked();
    DWORD start = 0;
    if (push_vbuf_verts_locked(verts, (DWORD)nverts, &start)) {
        apply_draw_state_locked(NULL, 0, fade_ptr, 0, 0, 0,
                                FALSE, FALSE, TRUE,
                                &g_cur_scissor, g_has_scissor);
        IDirect3DDevice9_DrawPrimitive(g_dev, D3DPT_LINELIST, start, (UINT)(nverts / 2));
    }
    unlock_d3d9();
}

static IDirect3DTexture9 *ensure_wheel_tex_locked(int hovered, const DWORD *spr, DWORD dim)
{
    if (hovered < 0 || hovered >= 9 || !spr || dim == 0)
        return NULL;
    if (g_wheel_tex_dim != dim) {
        for (int i = 0; i < 9; ++i) {
            if (g_wheel_tex[i]) {
                IDirect3DTexture9_Release(g_wheel_tex[i]);
                g_wheel_tex[i] = NULL;
            }
        }
        g_wheel_tex_dim = dim;
    }
    if (g_wheel_tex[hovered])
        return g_wheel_tex[hovered];

    IDirect3DTexture9 *tex = NULL;
    HRESULT hr = IDirect3DDevice9_CreateTexture(
        g_dev, dim, dim, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
        &tex, NULL);
    if (FAILED(hr) || !tex)
        return NULL;

    D3DLOCKED_RECT lr;
    if (SUCCEEDED(IDirect3DTexture9_LockRect(tex, 0, &lr, NULL, D3DLOCK_DISCARD)) && lr.pBits) {
        const size_t row_bytes = (size_t)dim * sizeof(DWORD);
        if ((DWORD)lr.Pitch == row_bytes) {
            memcpy(lr.pBits, spr, row_bytes * (size_t)dim);
        } else {
            BYTE *dst = (BYTE *)lr.pBits;
            const DWORD *src = spr;
            for (DWORD y = 0; y < dim; ++y) {
                memcpy(dst, src, row_bytes);
                dst += lr.Pitch;
                src += dim;
            }
        }
        IDirect3DTexture9_UnlockRect(tex, 0);
    }
    g_wheel_tex[hovered] = tex;
    return tex;
}

static void draw_wheel_quad_locked(IDirect3DTexture9 *tex,
                                   DWORD vp_w, DWORD vp_h,
                                   int cx, int cy, int dim,
                                   DWORD ui_w, DWORD ui_h,
                                   BOOL linear_filter)
{
    if (!tex || vp_w == 0 || vp_h == 0 || ui_w == 0 || ui_h == 0 || dim <= 0)
        return;

    g_sc.valid = FALSE;
    const int rad_c = dim / 2;
    const float nx0 = (float)(cx - rad_c) / (float)ui_w;
    const float nx1 = (float)(cx - rad_c + dim) / (float)ui_w;
    const float ny0 = (float)(cy - rad_c) / (float)ui_h;
    const float ny1 = (float)(cy - rad_c + dim) / (float)ui_h;

    const float dx = 1.0f / (float)vp_w;
    const float dy = 1.0f / (float)vp_h;
    const float l = (2.0f * nx0 - 1.0f) - dx;
    const float r = (2.0f * nx1 - 1.0f) - dx;
    const float t = (1.0f - 2.0f * ny0) + dy;
    const float b = (1.0f - 2.0f * ny1) + dy;
    const QuadVertex verts[4] = {
        { l, t, 0.5f, 1.0f, 0.0f, 0.0f },
        { r, t, 0.5f, 1.0f, 1.0f, 0.0f },
        { l, b, 0.5f, 1.0f, 0.0f, 1.0f },
        { r, b, 0.5f, 1.0f, 1.0f, 1.0f },
    };

    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ZENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ZWRITEENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ALPHATESTENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_SCISSORTESTENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ALPHABLENDENABLE, TRUE);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_BLENDOP, D3DBLENDOP_ADD);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_SRCBLEND, D3DBLEND_ONE);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);

    const DWORD flt = linear_filter ? D3DTEXF_LINEAR : D3DTEXF_POINT;
    IDirect3DDevice9_SetTexture(g_dev, 0, (IDirect3DBaseTexture9 *)tex);
    IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_MINFILTER, flt);
    IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_MAGFILTER, flt);
    IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);

    IDirect3DDevice9_SetVertexDeclaration(g_dev, g_quad_vdecl);
    IDirect3DDevice9_SetVertexShader(g_dev, g_vs_quad);
    IDirect3DDevice9_SetPixelShader(g_dev, g_ps_quad_alpha);
    IDirect3DDevice9_DrawPrimitiveUP(g_dev, D3DPT_TRIANGLESTRIP, 2, verts, sizeof(QuadVertex));
}

static void draw_fullscreen_quad_locked(IDirect3DTexture9 *tex,
                                        DWORD vp_w, DWORD vp_h,
                                        IDirect3DPixelShader9 *ps,
                                        BOOL alpha_blend,
                                        BOOL linear_filter)
{
    g_sc.valid = FALSE;
    const float dx = 1.0f / (float)vp_w;
    const float dy = 1.0f / (float)vp_h;
    const float l = -1.0f - dx;
    const float r =  1.0f - dx;
    const float t =  1.0f + dy;
    const float b = -1.0f + dy;
    const QuadVertex verts[4] = {
        { l, t, 0.5f, 1.0f, 0.0f, 0.0f },
        { r, t, 0.5f, 1.0f, 1.0f, 0.0f },
        { l, b, 0.5f, 1.0f, 0.0f, 1.0f },
        { r, b, 0.5f, 1.0f, 1.0f, 1.0f },
    };

    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ZENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ZWRITEENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ALPHATESTENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_SCISSORTESTENABLE, FALSE);
    if (alpha_blend) {
        IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ALPHABLENDENABLE, TRUE);
        IDirect3DDevice9_SetRenderState(g_dev, D3DRS_BLENDOP, D3DBLENDOP_ADD);
        IDirect3DDevice9_SetRenderState(g_dev, D3DRS_SRCBLEND, D3DBLEND_ONE);
        IDirect3DDevice9_SetRenderState(g_dev, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    } else {
        IDirect3DDevice9_SetRenderState(g_dev, D3DRS_ALPHABLENDENABLE, FALSE);
    }

    const DWORD flt = linear_filter ? D3DTEXF_LINEAR : D3DTEXF_POINT;
    IDirect3DDevice9_SetTexture(g_dev, 0, (IDirect3DBaseTexture9 *)tex);
    IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_MINFILTER, flt);
    IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_MAGFILTER, flt);
    IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    IDirect3DDevice9_SetSamplerState(g_dev, 0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);

    IDirect3DDevice9_SetVertexDeclaration(g_dev, g_quad_vdecl);
    IDirect3DDevice9_SetVertexShader(g_dev, g_vs_quad);
    IDirect3DDevice9_SetPixelShader(g_dev, ps);
    IDirect3DDevice9_DrawPrimitiveUP(g_dev, D3DPT_TRIANGLESTRIP, 2, verts, sizeof(QuadVertex));
}

static void upload_bgra_rect_locked(const DWORD *bgra, DWORD buf_stride_px, DWORD w, DWORD h)
{
    D3DLOCKED_RECT lr;
    if (FAILED(IDirect3DTexture9_LockRect(g_upload_tex, 0, &lr, NULL, D3DLOCK_DISCARD)) || !lr.pBits)
        return;

    const size_t row_bytes = (size_t)w * sizeof(DWORD);
    const DWORD stride = (buf_stride_px >= w) ? buf_stride_px : w;
    if ((DWORD)lr.Pitch == row_bytes && stride == w) {
        memcpy(lr.pBits, bgra, row_bytes * (size_t)h);
    } else {
        BYTE *dst = (BYTE *)lr.pBits;
        const DWORD *src = bgra;
        for (DWORD y = 0; y < h; ++y) {
            memcpy(dst, src, row_bytes);
            dst += lr.Pitch;
            src += stride;
        }
    }
    IDirect3DTexture9_UnlockRect(g_upload_tex, 0);
}

static BOOL present_3d_internal(HWND hwnd,
                                const DWORD *ui_bgra,
                                DWORD ui_stride_px,
                                DWORD ui_w,
                                DWORD ui_h,
                                BOOL reuse_ui,
                                const RECT *viewport)
{
    if (!hwnd || !IsWindow(hwnd))
        return FALSE;

    RECT cr = { 0, 0, (LONG)g_bb_w, (LONG)g_bb_h };
    GetClientRect(hwnd, &cr);
    if (cr.right <= 0 || cr.bottom <= 0)
        return TRUE;

    LARGE_INTEGER t0 = {0}, t1 = {0}, t2 = {0}, t3 = {0};
    QueryPerformanceCounter(&t0);

    lock_d3d9();
    if (!ensure_device_locked(hwnd, (DWORD)cr.right, (DWORD)cr.bottom) ||
        !g_rt3d_tex || (!g_in_scene_3d && !g_rt3d_has_frame)) {
        g_in_scene_3d = FALSE;
        g_scene_began = FALSE;
        unlock_d3d9();
        return FALSE;
    }

    if (g_in_scene_3d && g_scene_began) {
        flush_opaque_queue_locked();
        flush_alpha_queue_locked();
        IDirect3DDevice9_EndScene(g_dev);
        g_scene_began = FALSE;
        g_in_scene_3d = FALSE;
        g_rt3d_has_frame = TRUE;
        g_sc.valid = FALSE;
    }
    QueryPerformanceCounter(&t1);

    IDirect3DSurface9 *bb_color = NULL;
    IDirect3DDevice9_GetBackBuffer(g_dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb_color);
    if (bb_color)
        IDirect3DDevice9_SetRenderTarget(g_dev, 0, bb_color);
    IDirect3DDevice9_SetDepthStencilSurface(g_dev, NULL);

    if (!reuse_ui && ui_bgra && ui_w > 0 && ui_h > 0 && ensure_upload_tex_locked(ui_w, ui_h, D3DFMT_A8R8G8B8))
        upload_bgra_rect_locked(ui_bgra, ui_stride_px, ui_w, ui_h);

    RECT vp = viewport ? *viewport : cr;
    int vp_w = vp.right - vp.left;
    int vp_h = vp.bottom - vp.top;
    if (vp_w <= 0 || vp_h <= 0) {
        vp = cr;
        vp_w = cr.right;
        vp_h = cr.bottom;
    }

    D3DVIEWPORT9 full_vp = { 0, 0, g_bb_w, g_bb_h, 0.0f, 1.0f };
    IDirect3DDevice9_SetViewport(g_dev, &full_vp);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_SCISSORTESTENABLE, FALSE);
    IDirect3DDevice9_Clear(g_dev, 0, NULL, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);

    D3DVIEWPORT9 draw_vp = {
        (vp.left > 0) ? (DWORD)vp.left : 0u,
        (vp.top > 0) ? (DWORD)vp.top : 0u,
        (DWORD)vp_w, (DWORD)vp_h, 0.0f, 1.0f
    };
    if (draw_vp.X + draw_vp.Width > g_bb_w)
        draw_vp.Width = (draw_vp.X < g_bb_w) ? (g_bb_w - draw_vp.X) : 1u;
    if (draw_vp.Y + draw_vp.Height > g_bb_h)
        draw_vp.Height = (draw_vp.Y < g_bb_h) ? (g_bb_h - draw_vp.Y) : 1u;

    int gamma_pct = get_active_gamma_pct();
    BOOL use_gamma = (gamma_pct != VIDEO_GAMMA_DEFAULT && g_ps_quad_opaque_gamma != NULL && bb_color != NULL &&
                      ensure_gamma_rt_locked(draw_vp.Width, draw_vp.Height));

    if (SUCCEEDED(IDirect3DDevice9_BeginScene(g_dev))) {
        if (use_gamma) {
            D3DVIEWPORT9 comp_vp = { 0, 0, draw_vp.Width, draw_vp.Height, 0.0f, 1.0f };
            IDirect3DDevice9_SetRenderTarget(g_dev, 0, g_gamma_rt_surf);
            IDirect3DDevice9_SetViewport(g_dev, &comp_vp);
        } else {
            IDirect3DDevice9_SetViewport(g_dev, &draw_vp);
        }
        BOOL filter_3d = (g_rt3d_w != draw_vp.Width || g_rt3d_h != draw_vp.Height);
        draw_fullscreen_quad_locked(g_rt3d_tex, draw_vp.Width, draw_vp.Height,
                                    g_ps_quad_opaque, FALSE, filter_3d);
        if ((reuse_ui || ui_bgra) && g_upload_tex && g_upload_fmt == D3DFMT_A8R8G8B8) {
            DWORD chk_w = reuse_ui ? g_upload_w : ui_w;
            DWORD chk_h = reuse_ui ? g_upload_h : ui_h;
            BOOL ui_downscale = (chk_w > draw_vp.Width || chk_h > draw_vp.Height);
            draw_fullscreen_quad_locked(g_upload_tex, draw_vp.Width, draw_vp.Height,
                                        g_ps_quad_alpha, TRUE, ui_downscale);
            if (!settings_menu_is_active() && energy_wheel_is_active() && chk_w > 0 && chk_h > 0) {
                int wcx = 0, wcy = 0, wdim = 0, whov = 0;
                const DWORD *wspr = energy_wheel_get_overlay_sprite(hwnd, &wcx, &wcy, &wdim, &whov);
                if (wspr && wdim > 0) {
                    IDirect3DTexture9 *wtex = ensure_wheel_tex_locked(whov, wspr, (DWORD)wdim);
                    if (wtex)
                        draw_wheel_quad_locked(wtex, draw_vp.Width, draw_vp.Height,
                                               wcx, wcy, wdim, chk_w, chk_h, ui_downscale);
                }
            }
        }
        if (use_gamma) {
            IDirect3DDevice9_SetRenderTarget(g_dev, 0, bb_color);
            IDirect3DDevice9_SetViewport(g_dev, &draw_vp);
            set_gamma_ps_const_locked(gamma_pct);
            draw_fullscreen_quad_locked(g_gamma_rt_tex, draw_vp.Width, draw_vp.Height,
                                        g_ps_quad_opaque_gamma, FALSE, FALSE);
            IDirect3DDevice9_SetTexture(g_dev, 0, NULL);
        }
        IDirect3DDevice9_EndScene(g_dev);
    }
    if (bb_color)
        IDirect3DDevice9_Release(bb_color);

    QueryPerformanceCounter(&t2);
    HRESULT hr;
    if (g_use_ex && g_dev_ex)
        hr = IDirect3DDevice9Ex_PresentEx(g_dev_ex, NULL, NULL, NULL, NULL, 0);
    else
        hr = IDirect3DDevice9_Present(g_dev, NULL, NULL, NULL, NULL);
    QueryPerformanceCounter(&t3);
    if (g_qpc_freq.QuadPart > 0) {
        g_d3d9_diag[2]++;
        g_d3d9_diag[4] = g_rt3d_w;
        g_d3d9_diag[5] = g_rt3d_h;
        g_d3d9_diag[6] = g_bb_w;
        g_d3d9_diag[7] = g_bb_h;
        if (g_cur_frame_draws > 0) {
            g_d3d9_diag[8] = g_cur_frame_draws;
            g_d3d9_diag[9] = g_cur_frame_tris;
            g_d3d9_diag[10] = (DWORD)((t1.QuadPart - t0.QuadPart) * 1000000LL / g_qpc_freq.QuadPart);
        }
        g_d3d9_diag[11] = (DWORD)((t2.QuadPart - t1.QuadPart) * 1000000LL / g_qpc_freq.QuadPart);
        g_d3d9_diag[12] = (DWORD)((t3.QuadPart - t2.QuadPart) * 1000000LL / g_qpc_freq.QuadPart);
        g_cur_frame_draws = 0;
        g_cur_frame_tris = 0;
    }

    if ((hr == D3DERR_DEVICELOST || hr == D3DERR_DEVICENOTRESET) && !g_use_ex)
        release_device_locked();
    else if (hr == D3DERR_DEVICEHUNG || hr == D3DERR_DEVICEREMOVED)
        release_device_locked();
#ifdef S_PRESENT_MODE_CHANGED
    else if (hr == S_PRESENT_MODE_CHANGED) {
        g_bb_w = 0;
        g_bb_h = 0;
    }
#endif

    unlock_d3d9();
    return TRUE;
}

BOOL ngi_d3d9_present_3d_with_ui(HWND hwnd,
                                 const DWORD *ui_bgra,
                                 DWORD ui_stride_px,
                                 DWORD ui_w,
                                 DWORD ui_h,
                                 const RECT *viewport)
{
    return present_3d_internal(hwnd, ui_bgra, ui_stride_px, ui_w, ui_h, FALSE, viewport);
}

BOOL ngi_d3d9_present_3d_reuse_ui(HWND hwnd, const RECT *viewport)
{
    return present_3d_internal(hwnd, NULL, 0, 0, 0, TRUE, viewport);
}

BOOL ngi_d3d9_present_bgra(HWND hwnd,
                           const DWORD *bgra,
                           DWORD buf_stride_px,
                           DWORD pres_w,
                           DWORD pres_h,
                           const RECT *viewport)
{
    frame_interp_invalidate();
    if (!hwnd || !IsWindow(hwnd) || !bgra || pres_w == 0 || pres_h == 0)
        return FALSE;

    RECT cr = { 0, 0, (LONG)pres_w, (LONG)pres_h };
    GetClientRect(hwnd, &cr);
    if (cr.right <= 0 || cr.bottom <= 0)
        return TRUE;

    RECT vp = viewport ? *viewport : cr;
    int vp_w = vp.right - vp.left;
    int vp_h = vp.bottom - vp.top;
    if (vp_w <= 0 || vp_h <= 0) {
        vp = cr;
        vp_w = cr.right;
        vp_h = cr.bottom;
    }

    lock_d3d9();
    if (g_dev == NULL && GetCurrentThreadId() != GetWindowThreadProcessId(hwnd, NULL)) {
        unlock_d3d9();
        return FALSE;
    }
    if (!ensure_device_locked(hwnd, (DWORD)cr.right, (DWORD)cr.bottom)) {
        unlock_d3d9();
        return FALSE;
    }

    if (g_in_scene_3d && g_scene_began) {
        IDirect3DDevice9_EndScene(g_dev);
        g_scene_began = FALSE;
        g_in_scene_3d = FALSE;
    }

    {
        IDirect3DSurface9 *bb_color = NULL;
        IDirect3DDevice9_GetBackBuffer(g_dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb_color);
        if (bb_color) {
            IDirect3DDevice9_SetRenderTarget(g_dev, 0, bb_color);
            IDirect3DDevice9_Release(bb_color);
        }
        IDirect3DDevice9_SetDepthStencilSurface(g_dev, NULL);
    }

    if (!ensure_upload_tex_locked(pres_w, pres_h, D3DFMT_X8R8G8B8)) {
        unlock_d3d9();
        return FALSE;
    }

    upload_bgra_rect_locked(bgra, buf_stride_px, pres_w, pres_h);

    D3DVIEWPORT9 full_vp = { 0, 0, g_bb_w, g_bb_h, 0.0f, 1.0f };
    IDirect3DDevice9_SetViewport(g_dev, &full_vp);
    IDirect3DDevice9_SetRenderState(g_dev, D3DRS_SCISSORTESTENABLE, FALSE);
    IDirect3DDevice9_Clear(g_dev, 0, NULL, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);

    D3DVIEWPORT9 draw_vp = {
        (vp.left > 0) ? (DWORD)vp.left : 0u,
        (vp.top > 0) ? (DWORD)vp.top : 0u,
        (DWORD)vp_w, (DWORD)vp_h, 0.0f, 1.0f
    };
    if (draw_vp.X + draw_vp.Width > g_bb_w)
        draw_vp.Width = (draw_vp.X < g_bb_w) ? (g_bb_w - draw_vp.X) : 1u;
    if (draw_vp.Y + draw_vp.Height > g_bb_h)
        draw_vp.Height = (draw_vp.Y < g_bb_h) ? (g_bb_h - draw_vp.Y) : 1u;

    if (SUCCEEDED(IDirect3DDevice9_BeginScene(g_dev))) {
        IDirect3DDevice9_SetViewport(g_dev, &draw_vp);
        BOOL bg_downscale = (pres_w > draw_vp.Width || pres_h > draw_vp.Height);
        int gamma_pct = get_active_gamma_pct();
        BOOL use_gamma = (gamma_pct != VIDEO_GAMMA_DEFAULT && g_ps_quad_opaque_gamma != NULL);
        if (use_gamma)
            set_gamma_ps_const_locked(gamma_pct);
        draw_fullscreen_quad_locked(g_upload_tex, draw_vp.Width, draw_vp.Height,
                                    use_gamma ? g_ps_quad_opaque_gamma : g_ps_quad_opaque,
                                    FALSE, bg_downscale);
        IDirect3DDevice9_EndScene(g_dev);
    }

    HRESULT hr;
    if (g_use_ex && g_dev_ex)
        hr = IDirect3DDevice9Ex_PresentEx(g_dev_ex, NULL, NULL, NULL, NULL, 0);
    else
        hr = IDirect3DDevice9_Present(g_dev, NULL, NULL, NULL, NULL);

    if ((hr == D3DERR_DEVICELOST || hr == D3DERR_DEVICENOTRESET) && !g_use_ex)
        release_device_locked();
    else if (hr == D3DERR_DEVICEHUNG || hr == D3DERR_DEVICEREMOVED)
        release_device_locked();
#ifdef S_PRESENT_MODE_CHANGED
    else if (hr == S_PRESENT_MODE_CHANGED) {
        g_bb_w = 0;
        g_bb_h = 0;
    }
#endif

    g_d3d9_diag[3]++;
    g_d3d9_diag[6] = g_bb_w;
    g_d3d9_diag[7] = g_bb_h;

    unlock_d3d9();
    return TRUE;
}
