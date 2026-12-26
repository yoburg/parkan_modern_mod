#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

#include "ngi_3d_bridge.h"
#include "ngi_d3d9.h"
#include "game_ver.h"

typedef const BYTE *(__stdcall *FnNgiGetPalette)(void);
typedef void (__fastcall *FnNgiUpdateFade)(BYTE *ctx, void *unused_edx);
typedef void (__stdcall *FnNgiFreeTexture)(void *tex);
typedef void (__stdcall *FnNgiFreeFadeTable)(void *ft);
typedef void (__stdcall *FnNgiFree)(void *ptr);

static BOOL               g_ngi_hooks_init = FALSE;
static uintptr_t          g_ngi_base = 0;
static FnNgiGetPalette    p_ngiGetPalette = NULL;
static FnNgiUpdateFade    p_ngiUpdateFade = NULL;

static FnNgiFreeTexture   real_ngiFreeTexture = NULL;
static FnNgiFreeFadeTable real_ngiFreeFadeTable = NULL;
static FnNgiFree          real_ngiFree = NULL;
static BYTE               g_tramp_free_tex[16];
static BYTE               g_tramp_free_fade[16];
static BYTE               g_tramp_free[16];

static uintptr_t g_readable_pages[16];

static void clear_readable_page_cache(void)
{
    memset(g_readable_pages, 0, sizeof(g_readable_pages));
}

static BOOL is_readable_mem(const void *ptr)
{
    if (!ptr)
        return FALSE;
    uintptr_t page = (uintptr_t)ptr & ~(uintptr_t)0xFFFu;
    if (page != 0 && g_readable_pages[(page >> 12) & 15u] == page)
        return TRUE;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(ptr, &mbi, sizeof(mbi)))
        return FALSE;
    if ((mbi.State == MEM_COMMIT) &&
        ((mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0)) {
        if (page != 0)
            g_readable_pages[(page >> 12) & 15u] = page;
        return TRUE;
    }
    return FALSE;
}

BOOL ngi_3d_is_readable(const void *ptr)
{
    return is_readable_mem(ptr);
}

static void __stdcall hook_ngiFreeTexture(void *tex)
{
    clear_readable_page_cache();
    ngi_d3d9_invalidate_texture(tex);
    if (real_ngiFreeTexture)
        real_ngiFreeTexture(tex);
}

static void __stdcall hook_ngiFreeFadeTable(void *ft)
{
    clear_readable_page_cache();
    if (ft && is_readable_mem(ft) && *(const uint32_t *)ft == 0x65646146u) {
        const void *fd = *(const void *const *)((const BYTE *)ft + 0x04u);
        ngi_d3d9_invalidate_fade(fd);
    }
    if (real_ngiFreeFadeTable)
        real_ngiFreeFadeTable(ft);
}

static void __stdcall hook_ngiFree(void *ptr)
{
    if (ptr) {
        clear_readable_page_cache();
        ngi_d3d9_invalidate_texture(ptr);
    }
    if (real_ngiFree)
        real_ngiFree(ptr);
}

static BOOL install_trampoline(void *target, const BYTE *expected, size_t steal_len,
                               BYTE *tramp, void *hook_fn, void **out_real)
{
    const BYTE *src = (const BYTE *)target;
    if (!src || !is_readable_mem(src) || memcmp(src, expected, steal_len) != 0)
        return FALSE;

    DWORD old_t = 0;
    VirtualProtect(tramp, 16, PAGE_EXECUTE_READWRITE, &old_t);
    memcpy(tramp, src, steal_len);
    tramp[steal_len] = 0xE9;
    *(int32_t *)(tramp + steal_len + 1) =
        (int32_t)((uintptr_t)(src + steal_len) - ((uintptr_t)tramp + steal_len + 5));
    FlushInstructionCache(GetCurrentProcess(), tramp, 16);

    DWORD old_p = 0;
    if (!VirtualProtect((void *)src, steal_len, PAGE_EXECUTE_READWRITE, &old_p))
        return FALSE;
    BYTE *dst = (BYTE *)src;
    dst[0] = 0xE9;
    *(int32_t *)(dst + 1) = (int32_t)((uintptr_t)hook_fn - ((uintptr_t)dst + 5));
    for (size_t i = 5; i < steal_len; ++i)
        dst[i] = 0x90;
    VirtualProtect((void *)src, steal_len, old_p, &old_p);
    FlushInstructionCache(GetCurrentProcess(), (void *)src, steal_len);

    *out_real = (void *)tramp;
    return TRUE;
}

typedef size_t (__cdecl *FnNgiMsize)(const void *ptr);
static FnNgiMsize p_ngiMsize = NULL;

void ngi_3d_install_ngi_hooks(void)
{
    if (g_ngi_hooks_init)
        return;

    HMODULE hNgi = GetModuleHandleA("NGI32.DLL");
    if (!hNgi)
        hNgi = GetModuleHandleA("ngi32.dll");
    if (!hNgi)
        return;

    g_ngi_hooks_init = TRUE;
    g_ngi_base = (uintptr_t)hNgi;
    p_ngiGetPalette = (FnNgiGetPalette)GetProcAddress(hNgi, "ngiGetPalette");
    p_ngiUpdateFade = (FnNgiUpdateFade)(g_ngi_base + NR(0x01350u));
    p_ngiMsize = (FnNgiMsize)(g_ngi_base + NR(0x17150u));

    /* ngiFreeTexture (RVA 0xD9D0 / Nov97 0xCF00): 56 8B 74 24 08 57 (6 байт) */
    static const BYTE exp_free_tex[6] = { 0x56, 0x8B, 0x74, 0x24, 0x08, 0x57 };
    install_trampoline((void *)(g_ngi_base + NR(0x0D9D0u)), exp_free_tex, 6,
                       g_tramp_free_tex, (void *)hook_ngiFreeTexture, (void **)&real_ngiFreeTexture);

    /* ngiFreeFadeTable (RVA 0xDAF0 / Nov97 0xD020): 56 8B 74 24 08 (5 байт) */
    static const BYTE exp_free_ft[5] = { 0x56, 0x8B, 0x74, 0x24, 0x08 };
    install_trampoline((void *)(g_ngi_base + NR(0x0DAF0u)), exp_free_ft, 5,
                       g_tramp_free_fade, (void *)hook_ngiFreeFadeTable, (void **)&real_ngiFreeFadeTable);

    /* ngiFree: 56 8B 74 24 08 (5 байт) — идентично во всех 7 изданиях */
    void *fn_free = (void *)GetProcAddress(hNgi, "ngiFree");
    static const BYTE exp_free[5] = { 0x56, 0x8B, 0x74, 0x24, 0x08 };
    if (fn_free) {
        install_trampoline(fn_free, exp_free, 5,
                           g_tramp_free, (void *)hook_ngiFree, (void **)&real_ngiFree);
    }
}

void ngi_3d_sync_palette(void)
{
    clear_readable_page_cache();
    ngi_3d_install_ngi_hooks();
    if (!p_ngiGetPalette)
        return;
    const BYTE *pal = p_ngiGetPalette();
    if (!pal || !is_readable_mem(pal))
        return;
    DWORD bgra[256];
    bgra[0] = 0xFF000000u;
    for (int i = 1; i < 256; ++i) {
        const BYTE *e = pal + (size_t)i * 4u;
        bgra[i] = 0xFF000000u | ((DWORD)e[0] << 16) | ((DWORD)e[1] << 8) | (DWORD)e[2];
    }
    ngi_d3d9_set_palette_bgra(bgra);
}

static void build_scissor_rect_coords(const int clip[4], int rt_w, int rt_h, int lo_w, int lo_h, RECT *out)
{
    int hx0 = (int)(((LONGLONG)clip[0] * rt_w) / lo_w);
    int hy0 = (int)(((LONGLONG)clip[1] * rt_h) / lo_h);
    int hx1 = (int)(((LONGLONG)(clip[2] + 1) * rt_w + lo_w - 1) / lo_w);
    int hy1 = (int)(((LONGLONG)(clip[3] + 1) * rt_h + lo_h - 1) / lo_h);
    if (hx0 < 0) hx0 = 0;
    if (hy0 < 0) hy0 = 0;
    if (hx1 > rt_w) hx1 = rt_w;
    if (hy1 > rt_h) hy1 = rt_h;
    if (hx1 < hx0) hx1 = hx0;
    if (hy1 < hy0) hy1 = hy0;
    out->left = hx0;
    out->top = hy0;
    out->right = hx1;
    out->bottom = hy1;
}

static void build_scissor_rect(const BYTE *v3d, int rt_w, int rt_h, int lo_w, int lo_h, RECT *out)
{
    build_scissor_rect_coords((const int *)(v3d + 0x6Cu), rt_w, rt_h, lo_w, lo_h, out);
}

void ngi_3d_build_scissor_from_cam(const Ngi3dCamSnapshot *cam,
                                   int rt_w, int rt_h, int lo_w, int lo_h,
                                   RECT *out_rc)
{
    if (!cam || !out_rc || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;
    build_scissor_rect_coords(cam->clip_rect, rt_w, rt_h, lo_w, lo_h, out_rc);
}

void ngi_3d_submit_clear(const void *vrt,
                         int color_idx,
                         uint32_t z_bits,
                         int flags,
                         int rt_w, int rt_h,
                         int lo_w, int lo_h)
{
    if (!vrt || !is_readable_mem(vrt) || lo_w <= 0 || lo_h <= 0)
        return;

    ngi_3d_sync_palette();

    const BYTE *v3d = (const BYTE *)vrt;
    DWORD clear_bgra = (color_idx == 0) ? 0xFF000000u : ngi_d3d9_get_palette_bgra((BYTE)color_idx);
    float clear_z = 1.0f;
    memcpy(&clear_z, &z_bits, sizeof(float));

    RECT rc;
    int vx0 = *(const int *)(v3d + 0x5Cu);
    int vy0 = *(const int *)(v3d + 0x60u);
    int vx1 = *(const int *)(v3d + 0x64u);
    int vy1 = *(const int *)(v3d + 0x68u);
    if (vx0 <= 0 && vy0 <= 0 && vx1 >= lo_w - 1 && vy1 >= lo_h - 1) {
        ngi_d3d9_clear_3d((DWORD)flags, clear_bgra, clear_z, NULL);
    } else {
        rc.left   = (int)(((LONGLONG)vx0 * rt_w) / lo_w);
        rc.top    = (int)(((LONGLONG)vy0 * rt_h) / lo_h);
        rc.right  = (int)(((LONGLONG)(vx1 + 1) * rt_w + lo_w - 1) / lo_w);
        rc.bottom = (int)(((LONGLONG)(vy1 + 1) * rt_h + lo_h - 1) / lo_h);
        if (rc.left < 0) rc.left = 0;
        if (rc.top < 0) rc.top = 0;
        if (rc.right > rt_w) rc.right = rt_w;
        if (rc.bottom > rt_h) rc.bottom = rt_h;
        ngi_d3d9_clear_3d((DWORD)flags, clear_bgra, clear_z, &rc);
    }
}

static void ensure_fade_distances_ready(const BYTE *v3d)
{
    const BYTE *fd = *(const BYTE *const *)(v3d + 0x58u);
    if (!fd || v3d[0x92u] != 0)
        return;

    float f1c = *(const float *)(fd + ngi_fd_off_f9c());
    float f20 = *(const float *)(fd + ngi_fd_off_fa4());
    float f9c = *(const float *)(v3d + 0x9Cu);
    float fa4 = *(const float *)(v3d + 0xA4u);
    if (f1c == f9c && f20 == fa4)
        return;

    DWORD ftype = *(const DWORD *)(fd + 0x04u);
    if (ftype >= 1u && ftype <= 4u && p_ngiUpdateFade)
        p_ngiUpdateFade((BYTE *)v3d, NULL);
}

void ngi_3d_snapshot_cam(const void *vrt, Ngi3dCamSnapshot *out_cam)
{
    if (!out_cam)
        return;
    memset(out_cam, 0, sizeof(*out_cam));
    const BYTE *v3d = (const BYTE *)vrt;
    if (!v3d || !is_readable_mem(v3d))
        return;

    ensure_fade_distances_ready(v3d);

    out_cam->org_x  = *(const int *)(v3d + 0x04u);
    out_cam->org_y  = *(const int *)(v3d + 0x08u);
    out_cam->cam_cx = *(const float *)(v3d + 0x10u);
    out_cam->cam_cy = *(const float *)(v3d + 0x14u);
    out_cam->near_z = *(const float *)(v3d + 0x1Cu);
    out_cam->far_z  = *(const float *)(v3d + 0x20u);
    out_cam->focal  = *(const float *)(v3d + 0x24u);
    memcpy(out_cam->view_pos, v3d + 0x30u, sizeof(out_cam->view_pos));
    memcpy(out_cam->view_mat, v3d + 0xACu, sizeof(out_cam->view_mat));
    out_cam->fade_ratio = *(const float *)(v3d + 0x0Cu);
    out_cam->fd         = *(const void *const *)(v3d + 0x58u);
    out_cam->fade_mode  = (int)v3d[0x92u];
    out_cam->f9c        = *(const float *)(v3d + 0x9Cu);
    out_cam->fa4        = *(const float *)(v3d + 0xA4u);
    memcpy(out_cam->clip_rect, v3d + 0x6Cu, sizeof(out_cam->clip_rect));
}

static float compute_vertex_shade_cam(const Ngi3dCamSnapshot *cam, int flags, float cz, float v_light)
{
    const BYTE *fd = (const BYTE *)cam->fd;
    if (!fd || cam->fade_mode != 0 || !is_readable_mem(fd))
        return 0.0f;

    int num_levels = *(const int *)fd;
    if (num_levels <= 1)
        return 0.0f;

    float f_num = (float)num_levels;
    float max_lvl = (float)(num_levels - 1);
    float min_lvl = 0.03125f * f_num;
    float hi_clamp = max_lvl - min_lvl;
    if (hi_clamp < min_lvl)
        hi_clamp = min_lvl;

    uint32_t mode_bits = (uint32_t)flags & 0x3000u;
    float lvl;
    if (mode_bits == 0u) {
        lvl = max_lvl * (1.0f - v_light);
    } else {
        float near_z = cam->near_z;
        float f9c = cam->f9c;
        float fa4 = cam->fa4;
        float z_safe = (cz > near_z && cz > 1e-4f) ? cz : (near_z > 1e-4f ? near_z : 1e-4f);
        float sz = f9c - fa4 / z_safe;
        int sz_fix = (int)(sz * 65536.0f);
        if (sz_fix < 0) sz_fix = 0;

        int ebp = -1;
        int lim = num_levels - 1;
        const size_t thresh_off = ngi_fd_off_thresh();
        for (int i = 0; i < lim; ++i) {
            uint32_t thresh = *(const uint32_t *)(fd + thresh_off + (size_t)i * 8u);
            if ((uint32_t)sz_fix <= thresh) {
                ebp = i;
                break;
            }
        }
        if (mode_bits == 0x2000u) {
            lvl = (ebp == -1) ? max_lvl : (f_num - (float)(num_levels - ebp) * v_light);
        } else if (mode_bits == 0x1000u) {
            float dist_lvl = (ebp == -1) ? max_lvl : (float)ebp;
            lvl = 0.5f * (dist_lvl + max_lvl * (1.0f - v_light));
        } else {
            lvl = (ebp == -1) ? max_lvl : (float)ebp;
        }
    }

    if (lvl < min_lvl) lvl = min_lvl;
    if (lvl > hi_clamp) lvl = hi_clamp;
    return lvl / max_lvl;
}

static __inline float get_gpu_near_z_cam(const Ngi3dCamSnapshot *cam)
{
    return (cam->near_z > 1e-3f) ? cam->near_z : 0.05f;
}

static void project_cam_to_clip_cam(const Ngi3dCamSnapshot *cam,
                                    float cx, float cy, float cz,
                                    float sx_scale, float sy_scale,
                                    float inv_rt_w, float inv_rt_h,
                                    float *out_xyzw)
{
    float hi_cx    = ((float)cam->org_x + cam->cam_cx) * sx_scale;
    float hi_cy    = ((float)cam->org_y + cam->cam_cy) * sy_scale;
    float hi_focal = cam->focal * sy_scale;
    float gpu_near = get_gpu_near_z_cam(cam);

    out_xyzw[0] = cx * (2.0f * hi_focal * inv_rt_w) + cz * ((2.0f * hi_cx - 1.0f) * inv_rt_w - 1.0f);
    out_xyzw[1] = cy * (2.0f * hi_focal * inv_rt_h) + cz * (1.0f - (2.0f * hi_cy - 1.0f) * inv_rt_h);
    out_xyzw[2] = cz - gpu_near;
    out_xyzw[3] = cz;
}

static void cam_world_to_cam(const Ngi3dCamSnapshot *cam,
                             float wx, float wy, float wz,
                             float *ocx, float *ocy, float *ocz)
{
    float dx = wx - cam->view_pos[0];
    float dy = wy - cam->view_pos[1];
    float dz = wz - cam->view_pos[2];
    const float *vm = cam->view_mat;
    *ocx = dx * vm[0] + dy * vm[1] + dz * vm[2];
    *ocy = dx * vm[6] + dy * vm[7] + dz * vm[8];
    *ocz = -(dx * vm[3] + dy * vm[4] + dz * vm[5]);
}

static float compute_vertex_shade(const BYTE *v3d, int flags, float cz, float v_light)
{
    Ngi3dCamSnapshot cam;
    cam.fd = *(const void *const *)(v3d + 0x58u);
    cam.fade_mode = (int)v3d[0x92u];
    cam.near_z = *(const float *)(v3d + 0x1Cu);
    cam.f9c = *(const float *)(v3d + 0x9Cu);
    cam.fa4 = *(const float *)(v3d + 0xA4u);
    return compute_vertex_shade_cam(&cam, flags, cz, v_light);
}

static __inline float get_gpu_near_z(const BYTE *v3d)
{
    float near_z = *(const float *)(v3d + 0x1Cu);
    return (near_z > 1e-3f) ? near_z : 0.05f;
}

static void project_cam_to_clip(const BYTE *v3d,
                                float cx, float cy, float cz,
                                float sx_scale, float sy_scale,
                                float inv_rt_w, float inv_rt_h,
                                float *out_xyzw)
{
    Ngi3dCamSnapshot cam;
    cam.org_x  = *(const int *)(v3d + 0x04u);
    cam.org_y  = *(const int *)(v3d + 0x08u);
    cam.cam_cx = *(const float *)(v3d + 0x10u);
    cam.cam_cy = *(const float *)(v3d + 0x14u);
    cam.near_z = *(const float *)(v3d + 0x1Cu);
    cam.focal  = *(const float *)(v3d + 0x24u);
    project_cam_to_clip_cam(&cam, cx, cy, cz, sx_scale, sy_scale, inv_rt_w, inv_rt_h, out_xyzw);
}

static void world_to_cam(const BYTE *v3d, int flags,
                         float x, float y, float z,
                         float *ocx, float *ocy, float *ocz)
{
    float wx = x, wy = y, wz = z;
    if ((flags & 0x1000000) && !game_is_ngi32_jun97()) {
        const float *om = (const float *)(v3d + 0xD0u);
        const float *ot = (const float *)(v3d + 0xF4u);
        wx = x * om[0] + y * om[1] + z * om[2] + ot[0];
        wy = x * om[3] + y * om[4] + z * om[5] + ot[1];
        wz = x * om[6] + y * om[7] + z * om[8] + ot[2];
    }

    float dx = wx - *(const float *)(v3d + 0x30u);
    float dy = wy - *(const float *)(v3d + 0x34u);
    float dz = wz - *(const float *)(v3d + 0x38u);
    const float *vm = (const float *)(v3d + 0xACu);
    *ocx = dx * vm[0] + dy * vm[1] + dz * vm[2];
    *ocy = dx * vm[6] + dy * vm[7] + dz * vm[8];
    *ocz = -(dx * vm[3] + dy * vm[4] + dz * vm[5]);
}

void ngi_3d_submit_primitive_ex(const void *vrt,
                                const void *verts,
                                int nverts,
                                int color,
                                const void *material,
                                int flags,
                                int rt_w, int rt_h,
                                int lo_w, int lo_h,
                                int defer_alpha)
{
    if (!vrt || !verts || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;

    const BYTE *v3d = (const BYTE *)vrt;
    if (!is_readable_mem(v3d))
        return;

    /* vrt+0x120 — это интерфейс динамического освещения (n3dSetLighting), а не BSP-меши:
       все полигоны уже передаются в verts[0..nverts-1]. */
    ensure_fade_distances_ready(v3d);

    const BYTE *fd = *(const BYTE *const *)(v3d + 0x58u);
    int fade_mode = (int)v3d[0x92u];

    const DWORD *tdw = (const DWORD *)material;
    const void *tex_ptr = (tdw && is_readable_mem(tdw) && tdw[0] == 0x6D786554u) ? material : NULL;
    int color_key0 = (tex_ptr && (tdw[5] & 0x01000000u)) ? 1 : 0;
    DWORD flat_col = (color >= 0 && color < 256)
        ? ngi_d3d9_get_palette_bgra((BYTE)color)
        : 0xFFFFFFFFu;

    RECT scissor;
    build_scissor_rect(v3d, rt_w, rt_h, lo_w, lo_h, &scissor);
    ngi_d3d9_set_scissor(&scissor);

    const float sx_scale = (float)rt_w / (float)lo_w;
    const float sy_scale = (float)rt_h / (float)lo_h;
    const float inv_rt_w = 1.0f / (float)rt_w;
    const float inv_rt_h = 1.0f / (float)rt_h;

    /* Режим спрайтов / билбордов (flags & 0x100) — точная формула NGI32 100028D0. */
    if (flags & 0x100) {
        if (!tex_ptr || nverts <= 0)
            return;
        const float *v0 = (const float *)verts;
        float near_z = *(const float *)(v3d + 0x1Cu);
        float clip_near = get_gpu_near_z(v3d);

        DWORD tex_w = tdw[1];
        DWORD tex_h = tdw[2];
        if (tex_w == 0u || tex_h == 0u)
            return;

        BOOL flip_u = (v0[3] < 0.0f);
        BOOL flip_v = (v0[4] < 0.0f);
        float half_w = (float)(tex_w >> 1) * fabsf(v0[3]);
        if (half_w <= 1e-4f)
            return;

        const float u_l = flip_u ? 1.0f : 0.0f;
        const float u_r = flip_u ? 0.0f : 1.0f;
        const float v_t = flip_v ? 1.0f : 0.0f;
        const float v_b = flip_v ? 0.0f : 1.0f;

        if (flags & 0x200) {
            /* Центрированный экранный билборд (NGI32 10002BC4..10002CB7): half_h = (tex_h >> 1) * |v0[4]|. */
            float cx, cy, cz;
            world_to_cam(v3d, flags, v0[0], v0[1], v0[2], &cx, &cy, &cz);
            if (cz <= near_z * 0.25f || cz <= 1e-4f)
                return;

            float shade = compute_vertex_shade(v3d, flags, cz, v0[5]);
            float half_h = (float)(tex_h >> 1) * fabsf(v0[4]);
            if (half_h <= 1e-4f) half_h = half_w;

            NgiD3d9Vertex q[4];
            const float ux[4] = { u_l, u_r, u_l, u_r };
            const float vx[4] = { v_t, v_t, v_b, v_b };
            const float sx_off[4] = { -half_w, +half_w, -half_w, +half_w };
            const float sy_off[4] = { +half_h, +half_h, -half_h, -half_h };
            for (int i = 0; i < 4; ++i) {
                float p[4];
                project_cam_to_clip(v3d, cx + sx_off[i], cy + sy_off[i], cz,
                                    sx_scale, sy_scale, inv_rt_w, inv_rt_h, p);
                q[i].x = p[0]; q[i].y = p[1]; q[i].z = p[2]; q[i].w = p[3];
                q[i].u = ux[i]; q[i].v = vx[i];
                q[i].shade = shade;
                q[i].color = flat_col;
            }
            NgiD3d9Vertex tris[6] = { q[0], q[1], q[2], q[2], q[1], q[3] };
            ngi_d3d9_draw_triangles_ex(tris, 6, tex_ptr, 0, fd, fade_mode, color_key0, 1, 1, defer_alpha);
            return;
        } else {
            /* Вертикальный цилиндрический билборд на полу (NGI32 100029D1..10002AD3): роботы и объекты Walk3D. */
            float cam_x = *(const float *)(v3d + 0x30u);
            float cam_y = *(const float *)(v3d + 0x34u);
            float dx = v0[0] - cam_x;
            float dy = v0[1] - cam_y;
            float dist_xy = sqrtf(dx * dx + dy * dy);
            if (dist_xy < 1e-4f)
                return;

            float scale = half_w / dist_xy;
            float rx = scale * dy;
            float ry = -scale * dx;
            float h = (float)tex_h * fabsf(v0[4]);
            if (h <= 1e-4f) h = half_w * 2.0f;

            typedef struct SprVtx { float cx, cy, cz, u, v; } SprVtx;
            const float wx[4] = { v0[0] - rx, v0[0] + rx, v0[0] + rx, v0[0] - rx };
            const float wy[4] = { v0[1] - ry, v0[1] + ry, v0[1] + ry, v0[1] - ry };
            /* NGI32 10002A6E..10002ACD: в Walk3D +Z направлен вверх (v=0 на v0[2], v=1 на v0[2]-h). */
            const float wz[4] = { v0[2],      v0[2],      v0[2] - h,  v0[2] - h  };
            const float wu[4] = { u_l,        u_r,        u_r,        u_l        };
            const float wv[4] = { v_t,        v_t,        v_b,        v_b        };

            SprVtx in_q[4];
            BOOL q_front = FALSE, q_behind = FALSE;
            for (int i = 0; i < 4; ++i) {
                world_to_cam(v3d, 0, wx[i], wy[i], wz[i], &in_q[i].cx, &in_q[i].cy, &in_q[i].cz);
                in_q[i].u = wu[i];
                in_q[i].v = wv[i];
                if (in_q[i].cz >= clip_near) q_front = TRUE;
                else q_behind = TRUE;
            }
            if (!q_front)
                return;

            SprVtx cl_q[8];
            int cn = 4;
            if (q_behind) {
                cn = 0;
                for (int i = 0; i < 4 && cn < 8; ++i) {
                    int j = (i + 1 < 4) ? (i + 1) : 0;
                    const SprVtx *a = &in_q[i];
                    const SprVtx *b = &in_q[j];
                    BOOL a_in = (a->cz >= clip_near);
                    BOOL b_in = (b->cz >= clip_near);
                    if (a_in && b_in) {
                        if (cn < 8) cl_q[cn++] = *b;
                    } else if (a_in && !b_in) {
                        float denom = b->cz - a->cz;
                        float t = (fabsf(denom) > 1e-6f) ? ((clip_near - a->cz) / denom) : 0.0f;
                        if (t < 0.0f) t = 0.0f;
                        if (t > 1.0f) t = 1.0f;
                        if (cn < 8) {
                            cl_q[cn].cx = a->cx + t * (b->cx - a->cx);
                            cl_q[cn].cy = a->cy + t * (b->cy - a->cy);
                            cl_q[cn].cz = clip_near;
                            cl_q[cn].u  = a->u  + t * (b->u  - a->u);
                            cl_q[cn].v  = a->v  + t * (b->v  - a->v);
                            cn++;
                        }
                    } else if (!a_in && b_in) {
                        float denom = b->cz - a->cz;
                        float t = (fabsf(denom) > 1e-6f) ? ((clip_near - a->cz) / denom) : 0.0f;
                        if (t < 0.0f) t = 0.0f;
                        if (t > 1.0f) t = 1.0f;
                        if (cn < 8) {
                            cl_q[cn].cx = a->cx + t * (b->cx - a->cx);
                            cl_q[cn].cy = a->cy + t * (b->cy - a->cy);
                            cl_q[cn].cz = clip_near;
                            cl_q[cn].u  = a->u  + t * (b->u  - a->u);
                            cl_q[cn].v  = a->v  + t * (b->v  - a->v);
                            cn++;
                        }
                        if (cn < 8) cl_q[cn++] = *b;
                    }
                }
                if (cn < 3)
                    return;
            } else {
                memcpy(cl_q, in_q, sizeof(in_q));
            }

            NgiD3d9Vertex pv[8];
            for (int i = 0; i < cn; ++i) {
                float p[4];
                project_cam_to_clip(v3d, cl_q[i].cx, cl_q[i].cy, cl_q[i].cz,
                                    sx_scale, sy_scale, inv_rt_w, inv_rt_h, p);
                pv[i].x = p[0]; pv[i].y = p[1]; pv[i].z = p[2]; pv[i].w = p[3];
                pv[i].u = cl_q[i].u; pv[i].v = cl_q[i].v;
                pv[i].shade = compute_vertex_shade(v3d, flags, cl_q[i].cz, v0[5]);
                pv[i].color = flat_col;
            }
            NgiD3d9Vertex tris[18];
            int tv = 0;
            for (int i = 1; i + 1 < cn; ++i) {
                tris[tv++] = pv[0];
                tris[tv++] = pv[i];
                tris[tv++] = pv[i + 1];
            }
            ngi_d3d9_draw_triangles_ex(tris, tv, tex_ptr, 0, fd, fade_mode, color_key0, 1, 1, defer_alpha);
            return;
        }
    }

    if (nverts >= 4) {
        const float *va = (const float *)((const BYTE *)verts + (size_t)(nverts - 2) * 32u);
        const float *vb = (const float *)((const BYTE *)verts + (size_t)(nverts - 1) * 32u);
        if (va[0] == vb[0] && va[1] == vb[1] && va[2] == vb[2])
            --nverts;
    }
    if (nverts < 3 || nverts > 64)
        return;

    typedef struct ClipVtx3D {
        float cx, cy, cz, u, v, l;
    } ClipVtx3D;

    /*
     * Точный 3D backface culling по NGI32.DLL 10005350:
     * выполняется до клиппинга и LIGHT32, если не wireframe (0x10000),
     * не double-sided (0x100000) и (есть текстура || (flags & 0x0002)).
     */
    if (!(flags & 0x10000) && !(flags & 0x100000) && (tex_ptr != NULL || (flags & 0x0002))) {
        float cam_pts[64][3];
        for (int i = 0; i < nverts; ++i) {
            const float *sv = (const float *)((const BYTE *)verts + (size_t)i * 32u);
            world_to_cam(v3d, flags, sv[0], sv[1], sv[2],
                         &cam_pts[i][0], &cam_pts[i][1], &cam_pts[i][2]);
        }
        float nx = 0.0f, ny = 0.0f, nz = 0.0f;
        for (int i = 0; i < nverts; ++i) {
            int prev = (i == 0) ? (nverts - 1) : (i - 1);
            nx += (cam_pts[prev][1] - cam_pts[i][1]) * (cam_pts[prev][2] + cam_pts[i][2]);
            ny += (cam_pts[prev][2] - cam_pts[i][2]) * (cam_pts[prev][0] + cam_pts[i][0]);
            nz += (cam_pts[prev][0] - cam_pts[i][0]) * (cam_pts[prev][1] + cam_pts[i][1]);
        }
        float dot = nx * cam_pts[0][0] + ny * cam_pts[0][1] + nz * cam_pts[0][2];
        if (!(dot > 0.0f))
            return;
    }

    float clip_near = get_gpu_near_z(v3d);

    /*
     * Walk3D LIGHT32 (vrt+0x120): при color != -1 (индекс BSP-полигона) LIGHT32::vtable[3]
     * возвращает тесселированные по границам теней подтреугольники с точными яркостями вершин.
     */
    const void *light_iface = *(const void *const *)(v3d + ngi_vrt_off_light());
    if (tex_ptr && color != -1 && !(flags & 0x10000) && !(flags & 0x1000000) &&
        light_iface && is_readable_mem(light_iface)) {
        const void *const *vtbl = *(const void *const *const *)light_iface;
        if (!game_is_ngi32_jun97() &&
            vtbl && is_readable_mem(vtbl) && vtbl[3] && is_readable_mem(vtbl[3])) {
            typedef struct Light32Mesh {
                const float *verts;
                const float *lums;
                const DWORD *tris;
                int          num_tris;
                int          num_verts;
            } Light32Mesh;
            typedef void (__stdcall *FnLight32GetMesh)(const void *, int, int, Light32Mesh *);
            Light32Mesh lmesh;
            memset(&lmesh, 0, sizeof(lmesh));
            ((FnLight32GetMesh)vtbl[3])(light_iface, color, 1, &lmesh);

            if (lmesh.num_tris > 0 && lmesh.num_tris <= 4096 &&
                lmesh.num_verts >= 3 && lmesh.num_verts <= 8192 &&
                lmesh.verts && lmesh.lums && lmesh.tris &&
                is_readable_mem(lmesh.verts) && is_readable_mem(lmesh.lums) && is_readable_mem(lmesh.tris)) {
                /* Выбираем 3 неколлинеарные вершины родительского полигона для точной UV-проекции. */
                const float *p0 = (const float *)verts;
                const float *p1 = (const float *)((const BYTE *)verts + 32u);
                const float *p2 = (const float *)((const BYTE *)verts + 64u);
                double best_area2 = -1.0;
                for (int ia = 1; ia + 1 < nverts; ++ia) {
                    const float *va = (const float *)((const BYTE *)verts + (size_t)ia * 32u);
                    const float *vb = (const float *)((const BYTE *)verts + (size_t)(ia + 1) * 32u);
                    double e1x = (double)va[0] - (double)p0[0];
                    double e1y = (double)va[1] - (double)p0[1];
                    double e1z = (double)va[2] - (double)p0[2];
                    double e2x = (double)vb[0] - (double)p0[0];
                    double e2y = (double)vb[1] - (double)p0[1];
                    double e2z = (double)vb[2] - (double)p0[2];
                    double cxp = e1y * e2z - e1z * e2y;
                    double cyp = e1z * e2x - e1x * e2z;
                    double czp = e1x * e2y - e1y * e2x;
                    double a2 = cxp * cxp + cyp * cyp + czp * czp;
                    if (a2 > best_area2) {
                        best_area2 = a2;
                        p1 = va;
                        p2 = vb;
                    }
                }
                double e1x = (double)p1[0] - (double)p0[0];
                double e1y = (double)p1[1] - (double)p0[1];
                double e1z = (double)p1[2] - (double)p0[2];
                double e2x = (double)p2[0] - (double)p0[0];
                double e2y = (double)p2[1] - (double)p0[1];
                double e2z = (double)p2[2] - (double)p0[2];
                double d11 = e1x * e1x + e1y * e1y + e1z * e1z;
                double d12 = e1x * e2x + e1y * e2y + e1z * e2z;
                double d22 = e2x * e2x + e2y * e2y + e2z * e2z;
                double det = d11 * d22 - d12 * d12;

                if (det > 1e-12) {
                    double inv_det = 1.0 / det;
                    double u0 = (double)p0[3], v0_uv = (double)p0[4];
                    double du1 = (double)p1[3] - u0, dv1 = (double)p1[4] - v0_uv;
                    double du2 = (double)p2[3] - u0, dv2 = (double)p2[4] - v0_uv;

                    NgiD3d9Vertex batch[192];
                    int batch_v = 0;

                    for (int ti = 0; ti < lmesh.num_tris; ++ti) {
                        const DWORD *tr = lmesh.tris + (size_t)ti * 8u;
                        DWORD vi[3] = { tr[0], tr[1], tr[2] };
                        DWORD li[3] = { tr[4], tr[5], tr[6] };
                        if (vi[0] >= (DWORD)lmesh.num_verts ||
                            vi[1] >= (DWORD)lmesh.num_verts ||
                            vi[2] >= (DWORD)lmesh.num_verts)
                            continue;

                        ClipVtx3D sub_in[3];
                        BOOL s_front = FALSE, s_behind = FALSE;
                        for (int k = 0; k < 3; ++k) {
                            const float *lv = lmesh.verts + (size_t)vi[k] * 4u;
                            world_to_cam(v3d, 0, lv[0], lv[1], lv[2],
                                         &sub_in[k].cx, &sub_in[k].cy, &sub_in[k].cz);
                            double dx = (double)lv[0] - (double)p0[0];
                            double dy = (double)lv[1] - (double)p0[1];
                            double dz = (double)lv[2] - (double)p0[2];
                            double b1 = dx * e1x + dy * e1y + dz * e1z;
                            double b2 = dx * e2x + dy * e2y + dz * e2z;
                            double s = (b1 * d22 - b2 * d12) * inv_det;
                            double t = (d11 * b2 - d12 * b1) * inv_det;
                            sub_in[k].u = (float)(u0 + s * du1 + t * du2);
                            sub_in[k].v = (float)(v0_uv + s * dv1 + t * dv2);
                            float lum = lmesh.lums[(size_t)li[k] * 4u];
                            if (tr[7] != 0u && ((const DWORD *)lv)[3] != 0u)
                                lum += lmesh.lums[(size_t)(li[k] + 1u) * 4u];
                            if (lum < 0.0f) lum = 0.0f;
                            if (lum > 1.0f) lum = 1.0f;
                            sub_in[k].l = lum;
                            if (sub_in[k].cz >= clip_near) s_front = TRUE;
                            else s_behind = TRUE;
                        }
                        if (!s_front)
                            continue;

                        ClipVtx3D sub_p[6];
                        int spn = 3;
                        if (s_behind) {
                            spn = 0;
                            for (int k = 0; k < 3 && spn < 6; ++k) {
                                int kn = (k + 1 < 3) ? (k + 1) : 0;
                                const ClipVtx3D *a = &sub_in[k];
                                const ClipVtx3D *b = &sub_in[kn];
                                BOOL a_in = (a->cz >= clip_near);
                                BOOL b_in = (b->cz >= clip_near);
                                if (a_in && b_in) {
                                    if (spn < 6) sub_p[spn++] = *b;
                                } else if (a_in && !b_in) {
                                    float denom = b->cz - a->cz;
                                    float tf = (fabsf(denom) > 1e-6f) ? ((clip_near - a->cz) / denom) : 0.0f;
                                    if (tf < 0.0f) tf = 0.0f;
                                    if (tf > 1.0f) tf = 1.0f;
                                    if (spn < 6) {
                                        sub_p[spn].cx = a->cx + tf * (b->cx - a->cx);
                                        sub_p[spn].cy = a->cy + tf * (b->cy - a->cy);
                                        sub_p[spn].cz = clip_near;
                                        sub_p[spn].u  = a->u  + tf * (b->u  - a->u);
                                        sub_p[spn].v  = a->v  + tf * (b->v  - a->v);
                                        sub_p[spn].l  = a->l  + tf * (b->l  - a->l);
                                        spn++;
                                    }
                                } else if (!a_in && b_in) {
                                    float denom = b->cz - a->cz;
                                    float tf = (fabsf(denom) > 1e-6f) ? ((clip_near - a->cz) / denom) : 0.0f;
                                    if (tf < 0.0f) tf = 0.0f;
                                    if (tf > 1.0f) tf = 1.0f;
                                    if (spn < 6) {
                                        sub_p[spn].cx = a->cx + tf * (b->cx - a->cx);
                                        sub_p[spn].cy = a->cy + tf * (b->cy - a->cy);
                                        sub_p[spn].cz = clip_near;
                                        sub_p[spn].u  = a->u  + tf * (b->u  - a->u);
                                        sub_p[spn].v  = a->v  + tf * (b->v  - a->v);
                                        sub_p[spn].l  = a->l  + tf * (b->l  - a->l);
                                        spn++;
                                    }
                                    if (spn < 6) sub_p[spn++] = *b;
                                }
                            }
                            if (spn < 3)
                                continue;
                        } else {
                            sub_p[0] = sub_in[0];
                            sub_p[1] = sub_in[1];
                            sub_p[2] = sub_in[2];
                        }

                        NgiD3d9Vertex sv_proj[6];
                        for (int k = 0; k < spn; ++k) {
                            float p[4];
                            project_cam_to_clip(v3d, sub_p[k].cx, sub_p[k].cy, sub_p[k].cz,
                                                sx_scale, sy_scale, inv_rt_w, inv_rt_h, p);
                            sv_proj[k].x = p[0];
                            sv_proj[k].y = p[1];
                            sv_proj[k].z = p[2];
                            sv_proj[k].w = p[3];
                            sv_proj[k].u = sub_p[k].u;
                            sv_proj[k].v = sub_p[k].v;
                            sv_proj[k].shade = compute_vertex_shade(v3d, flags, sub_p[k].cz, sub_p[k].l);
                            sv_proj[k].color = flat_col;
                        }

                        for (int k = 1; k + 1 < spn; ++k) {
                            if (batch_v + 3 > 192) {
                                ngi_d3d9_draw_triangles_ex(batch, batch_v, tex_ptr, 0, fd, fade_mode,
                                                           color_key0, 0, 1, defer_alpha);
                                batch_v = 0;
                            }
                            batch[batch_v++] = sv_proj[0];
                            batch[batch_v++] = sv_proj[k];
                            batch[batch_v++] = sv_proj[k + 1];
                        }
                    }

                    if (batch_v > 0) {
                        ngi_d3d9_draw_triangles_ex(batch, batch_v, tex_ptr, 0, fd, fade_mode,
                                                   color_key0, 0, 1, defer_alpha);
                    }
                    return;
                }
            }
        }
    }

    ClipVtx3D in_poly[64];
    float world_pts[64][4];
    BOOL any_front = FALSE;
    BOOL any_behind = FALSE;
    for (int i = 0; i < nverts; ++i) {
        const float *sv = (const float *)((const BYTE *)verts + (size_t)i * 32u);
        float wx = sv[0], wy = sv[1], wz = sv[2];
        if ((flags & 0x1000000) && !game_is_ngi32_jun97()) {
            const float *om = (const float *)(v3d + 0xD0u);
            const float *ot = (const float *)(v3d + 0xF4u);
            wx = sv[0] * om[0] + sv[1] * om[1] + sv[2] * om[2] + ot[0];
            wy = sv[0] * om[3] + sv[1] * om[4] + sv[2] * om[5] + ot[1];
            wz = sv[0] * om[6] + sv[1] * om[7] + sv[2] * om[8] + ot[2];
        }
        world_pts[i][0] = wx;
        world_pts[i][1] = wy;
        world_pts[i][2] = wz;
        world_pts[i][3] = 0.0f;
        world_to_cam(v3d, 0, wx, wy, wz,
                     &in_poly[i].cx, &in_poly[i].cy, &in_poly[i].cz);
        in_poly[i].u = sv[3];
        in_poly[i].v = sv[4];
        /* NGI32 Dec97 (10004F60) читает яркость из +0x1C (sv[7]), а Jun97 (10002624/28AD) из +0x14 (sv[5]). */
        in_poly[i].l = game_is_ngi32_jun97() ? sv[5] : sv[7];
        if (in_poly[i].cz >= clip_near)
            any_front = TRUE;
        else
            any_behind = TRUE;
    }
    if (!any_front)
        return;

    /*
     * NGI32 100027EC -> 10008450: при color == -1 и активном LIGHT32 (vrt+0x120)
     * 3D-объекты (двери, ящики, роботы) получают по-вершинное освещение от LIGHT32::vtable[9].
     */
    if (color == -1 && !(flags & 0x10000) && !game_is_ngi32_jun97() &&
        light_iface && is_readable_mem(light_iface)) {
        const void *const *vtbl = *(const void *const *const *)light_iface;
        if (vtbl && is_readable_mem(vtbl) && vtbl[9] && is_readable_mem(vtbl[9])) {
            typedef void (__stdcall *FnLight32EvalVerts)(const void *, const float *, int, float *);
            for (int base = 0; base < nverts; base += 4) {
                int cnt = (nverts - base > 4) ? 4 : (nverts - base);
                float out_lums[32];
                memset(out_lums, 0, sizeof(out_lums));
                ((FnLight32EvalVerts)vtbl[9])(light_iface, &world_pts[base][0], cnt, out_lums);
                for (int i = 0; i < cnt; ++i) {
                    float lum = out_lums[i * 4] + out_lums[16 + i * 4];
                    if (lum < 0.0f) lum = 0.0f;
                    if (lum > 1.0f) lum = 1.0f;
                    in_poly[base + i].l = lum;
                }
            }
        }
    }

    /* Сазерленд–Ходжман по плоскости cam_z >= clip_near до проекции (исключает w <= 0). */
    ClipVtx3D poly[64];
    int pn = nverts;
    if (any_behind) {
        pn = 0;
        for (int i = 0; i < nverts && pn < 64; ++i) {
            int j = (i + 1 < nverts) ? (i + 1) : 0;
            const ClipVtx3D *a = &in_poly[i];
            const ClipVtx3D *b = &in_poly[j];
            BOOL a_in = (a->cz >= clip_near);
            BOOL b_in = (b->cz >= clip_near);
            if (a_in && b_in) {
                if (pn < 64) poly[pn++] = *b;
            } else if (a_in && !b_in) {
                float denom = b->cz - a->cz;
                float t = (fabsf(denom) > 1e-6f) ? ((clip_near - a->cz) / denom) : 0.0f;
                if (t < 0.0f) t = 0.0f;
                if (t > 1.0f) t = 1.0f;
                if (pn < 64) {
                    poly[pn].cx = a->cx + t * (b->cx - a->cx);
                    poly[pn].cy = a->cy + t * (b->cy - a->cy);
                    poly[pn].cz = clip_near;
                    poly[pn].u  = a->u  + t * (b->u  - a->u);
                    poly[pn].v  = a->v  + t * (b->v  - a->v);
                    poly[pn].l  = a->l  + t * (b->l  - a->l);
                    pn++;
                }
            } else if (!a_in && b_in) {
                float denom = b->cz - a->cz;
                float t = (fabsf(denom) > 1e-6f) ? ((clip_near - a->cz) / denom) : 0.0f;
                if (t < 0.0f) t = 0.0f;
                if (t > 1.0f) t = 1.0f;
                if (pn < 64) {
                    poly[pn].cx = a->cx + t * (b->cx - a->cx);
                    poly[pn].cy = a->cy + t * (b->cy - a->cy);
                    poly[pn].cz = clip_near;
                    poly[pn].u  = a->u  + t * (b->u  - a->u);
                    poly[pn].v  = a->v  + t * (b->v  - a->v);
                    poly[pn].l  = a->l  + t * (b->l  - a->l);
                    pn++;
                }
                if (pn < 64) poly[pn++] = *b;
            }
        }
        if (pn < 3)
            return;
    } else {
        memcpy(poly, in_poly, (size_t)nverts * sizeof(ClipVtx3D));
    }

    NgiD3d9Vertex tmp[64];
    for (int i = 0; i < pn; ++i) {
        float p[4];
        project_cam_to_clip(v3d, poly[i].cx, poly[i].cy, poly[i].cz,
                            sx_scale, sy_scale, inv_rt_w, inv_rt_h, p);
        tmp[i].x = p[0];
        tmp[i].y = p[1];
        tmp[i].z = p[2];
        tmp[i].w = p[3];
        tmp[i].u = poly[i].u;
        tmp[i].v = poly[i].v;
        tmp[i].shade = compute_vertex_shade(v3d, flags, poly[i].cz, poly[i].l);
        tmp[i].color = flat_col;
    }

    NgiD3d9Vertex tris[64 * 3];
    int out_v = 0;
    for (int i = 1; i + 1 < pn; ++i) {
        tris[out_v++] = tmp[0];
        tris[out_v++] = tmp[i];
        tris[out_v++] = tmp[i + 1];
    }
    ngi_d3d9_draw_triangles_ex(tris, out_v, tex_ptr, 0, fd, fade_mode, color_key0, 0, 1, defer_alpha);
}

typedef struct RecClipVtx {
    float cx, cy, cz, u, v, l;
} RecClipVtx;

static BOOL cam_poly_is_front_facing(const Ngi3dCamSnapshot *cam, const float *world_6f, int nverts)
{
    float cam_pts[64][3];
    for (int i = 0; i < nverts; ++i) {
        const float *w = world_6f + (size_t)i * 6u;
        cam_world_to_cam(cam, w[0], w[1], w[2], &cam_pts[i][0], &cam_pts[i][1], &cam_pts[i][2]);
    }
    float nx = 0.0f, ny = 0.0f, nz = 0.0f;
    for (int i = 0; i < nverts; ++i) {
        int prev = (i == 0) ? (nverts - 1) : (i - 1);
        nx += (cam_pts[prev][1] - cam_pts[i][1]) * (cam_pts[prev][2] + cam_pts[i][2]);
        ny += (cam_pts[prev][2] - cam_pts[i][2]) * (cam_pts[prev][0] + cam_pts[i][0]);
        nz += (cam_pts[prev][0] - cam_pts[i][0]) * (cam_pts[prev][1] + cam_pts[i][1]);
    }
    float dot = nx * cam_pts[0][0] + ny * cam_pts[0][1] + nz * cam_pts[0][2];
    return (dot > 0.0f);
}

static int sutherland_hodgman_near(const RecClipVtx *in_v, int n_in, float clip_near, RecClipVtx *out_v, int max_out)
{
    int pn = 0;
    for (int i = 0; i < n_in && pn < max_out; ++i) {
        int j = (i + 1 < n_in) ? (i + 1) : 0;
        const RecClipVtx *a = &in_v[i];
        const RecClipVtx *b = &in_v[j];
        BOOL a_in = (a->cz >= clip_near);
        BOOL b_in = (b->cz >= clip_near);
        if (a_in && b_in) {
            if (pn < max_out) out_v[pn++] = *b;
        } else if (a_in && !b_in) {
            float denom = b->cz - a->cz;
            float t = (fabsf(denom) > 1e-6f) ? ((clip_near - a->cz) / denom) : 0.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            if (pn < max_out) {
                out_v[pn].cx = a->cx + t * (b->cx - a->cx);
                out_v[pn].cy = a->cy + t * (b->cy - a->cy);
                out_v[pn].cz = clip_near;
                out_v[pn].u  = a->u  + t * (b->u  - a->u);
                out_v[pn].v  = a->v  + t * (b->v  - a->v);
                out_v[pn].l  = a->l  + t * (b->l  - a->l);
                pn++;
            }
        } else if (!a_in && b_in) {
            float denom = b->cz - a->cz;
            float t = (fabsf(denom) > 1e-6f) ? ((clip_near - a->cz) / denom) : 0.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            if (pn < max_out) {
                out_v[pn].cx = a->cx + t * (b->cx - a->cx);
                out_v[pn].cy = a->cy + t * (b->cy - a->cy);
                out_v[pn].cz = clip_near;
                out_v[pn].u  = a->u  + t * (b->u  - a->u);
                out_v[pn].v  = a->v  + t * (b->v  - a->v);
                out_v[pn].l  = a->l  + t * (b->l  - a->l);
                pn++;
            }
            if (pn < max_out) out_v[pn++] = *b;
        }
    }
    return pn;
}

void ngi_3d_replay_cam_poly(const Ngi3dCamSnapshot *cam,
                            const float *cam_6f,
                            int nverts,
                            int flags,
                            const void *tex_ptr,
                            int color_key0,
                            uint32_t flat_col,
                            int defer_alpha,
                            int rt_w, int rt_h,
                            int lo_w, int lo_h)
{
    if (!cam || !cam_6f || nverts < 3 || nverts > 64 ||
        rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;

    if (tex_ptr && !is_readable_mem(tex_ptr))
        tex_ptr = NULL;
    const BYTE *fd = (cam->fd && is_readable_mem(cam->fd)) ? (const BYTE *)cam->fd : NULL;
    int fade_mode = fd ? cam->fade_mode : 0;

    RecClipVtx in_poly[64];
    BOOL any_front = FALSE, any_behind = FALSE;
    float clip_near = get_gpu_near_z_cam(cam);
    for (int i = 0; i < nverts; ++i) {
        const float *c = cam_6f + (size_t)i * 6u;
        in_poly[i].cx = c[0];
        in_poly[i].cy = c[1];
        in_poly[i].cz = c[2];
        in_poly[i].u  = c[3];
        in_poly[i].v  = c[4];
        in_poly[i].l  = c[5];
        if (c[2] >= clip_near) any_front = TRUE;
        else any_behind = TRUE;
    }
    if (!any_front)
        return;

    if (!(flags & 0x10000) && !(flags & 0x100000) && (tex_ptr != NULL || (flags & 0x0002))) {
        float nx = 0.0f, ny = 0.0f, nz = 0.0f;
        for (int i = 0; i < nverts; ++i) {
            int prev = (i == 0) ? (nverts - 1) : (i - 1);
            nx += (in_poly[prev].cy - in_poly[i].cy) * (in_poly[prev].cz + in_poly[i].cz);
            ny += (in_poly[prev].cz - in_poly[i].cz) * (in_poly[prev].cx + in_poly[i].cx);
            nz += (in_poly[prev].cx - in_poly[i].cx) * (in_poly[prev].cy + in_poly[i].cy);
        }
        float dot = nx * in_poly[0].cx + ny * in_poly[0].cy + nz * in_poly[0].cz;
        if (!(dot > 0.0f))
            return;
    }

    RecClipVtx poly[64];
    int pn = nverts;
    if (any_behind) {
        pn = sutherland_hodgman_near(in_poly, nverts, clip_near, poly, 64);
        if (pn < 3)
            return;
    } else {
        memcpy(poly, in_poly, (size_t)nverts * sizeof(RecClipVtx));
    }

    RECT scissor;
    ngi_3d_build_scissor_from_cam(cam, rt_w, rt_h, lo_w, lo_h, &scissor);
    ngi_d3d9_set_scissor(&scissor);

    const float sx_scale = (float)rt_w / (float)lo_w;
    const float sy_scale = (float)rt_h / (float)lo_h;
    const float inv_rt_w = 1.0f / (float)rt_w;
    const float inv_rt_h = 1.0f / (float)rt_h;

    NgiD3d9Vertex tmp[64];
    for (int i = 0; i < pn; ++i) {
        float p[4];
        project_cam_to_clip_cam(cam, poly[i].cx, poly[i].cy, poly[i].cz,
                                sx_scale, sy_scale, inv_rt_w, inv_rt_h, p);
        tmp[i].x = p[0];
        tmp[i].y = p[1];
        tmp[i].z = p[2];
        tmp[i].w = p[3];
        tmp[i].u = poly[i].u;
        tmp[i].v = poly[i].v;
        tmp[i].shade = compute_vertex_shade_cam(cam, flags, poly[i].cz, poly[i].l);
        tmp[i].color = flat_col;
    }

    NgiD3d9Vertex tris[64 * 3];
    int out_v = 0;
    for (int i = 1; i + 1 < pn; ++i) {
        tris[out_v++] = tmp[0];
        tris[out_v++] = tmp[i];
        tris[out_v++] = tmp[i + 1];
    }
    ngi_d3d9_draw_triangles_ex(tris, out_v, tex_ptr, 0, fd, fade_mode, color_key0, 0, 1, defer_alpha);
}

void ngi_3d_replay_world_verts(const Ngi3dCamSnapshot *cam,
                               const float *world_6f,
                               int nverts,
                               int is_trilist,
                               int flags,
                               const void *tex_ptr,
                               int color_key0,
                               uint32_t flat_col,
                               int defer_alpha,
                               int rt_w, int rt_h,
                               int lo_w, int lo_h)
{
    if (!cam || !world_6f || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;

    if (tex_ptr && !is_readable_mem(tex_ptr))
        tex_ptr = NULL;
    const BYTE *fd = (cam->fd && is_readable_mem(cam->fd)) ? (const BYTE *)cam->fd : NULL;
    int fade_mode = fd ? cam->fade_mode : 0;

    if (!is_trilist) {
        if (nverts < 3 || nverts > 64)
            return;
        if (!(flags & 0x10000) && !(flags & 0x100000) && (tex_ptr != NULL || (flags & 0x0002))) {
            if (!cam_poly_is_front_facing(cam, world_6f, nverts))
                return;
        }
        float cam_pts[64 * 6];
        for (int i = 0; i < nverts; ++i) {
            const float *w = world_6f + (size_t)i * 6u;
            float *c = cam_pts + (size_t)i * 6u;
            cam_world_to_cam(cam, w[0], w[1], w[2], &c[0], &c[1], &c[2]);
            c[3] = w[3];
            c[4] = w[4];
            c[5] = w[5];
        }
        ngi_3d_replay_cam_poly(cam, cam_pts, nverts, flags, tex_ptr, color_key0,
                               flat_col, defer_alpha, rt_w, rt_h, lo_w, lo_h);
        return;
    }

    int num_tris = nverts / 3;
    if (num_tris <= 0)
        return;

    RECT scissor;
    ngi_3d_build_scissor_from_cam(cam, rt_w, rt_h, lo_w, lo_h, &scissor);
    ngi_d3d9_set_scissor(&scissor);

    const float sx_scale = (float)rt_w / (float)lo_w;
    const float sy_scale = (float)rt_h / (float)lo_h;
    const float inv_rt_w = 1.0f / (float)rt_w;
    const float inv_rt_h = 1.0f / (float)rt_h;
    float clip_near = get_gpu_near_z_cam(cam);

    NgiD3d9Vertex batch[192];
    int batch_v = 0;
    for (int ti = 0; ti < num_tris; ++ti) {
        RecClipVtx sub_in[3];
        BOOL s_front = FALSE, s_behind = FALSE;
        for (int k = 0; k < 3; ++k) {
            const float *w = world_6f + (size_t)(ti * 3 + k) * 6u;
            cam_world_to_cam(cam, w[0], w[1], w[2], &sub_in[k].cx, &sub_in[k].cy, &sub_in[k].cz);
            sub_in[k].u = w[3];
            sub_in[k].v = w[4];
            sub_in[k].l = w[5];
            if (sub_in[k].cz >= clip_near) s_front = TRUE;
            else s_behind = TRUE;
        }
        if (!s_front)
            continue;

        RecClipVtx sub_p[6];
        int spn = 3;
        if (s_behind) {
            spn = sutherland_hodgman_near(sub_in, 3, clip_near, sub_p, 6);
            if (spn < 3)
                continue;
        } else {
            sub_p[0] = sub_in[0];
            sub_p[1] = sub_in[1];
            sub_p[2] = sub_in[2];
        }

        NgiD3d9Vertex sv_proj[6];
        for (int k = 0; k < spn; ++k) {
            float p[4];
            project_cam_to_clip_cam(cam, sub_p[k].cx, sub_p[k].cy, sub_p[k].cz,
                                    sx_scale, sy_scale, inv_rt_w, inv_rt_h, p);
            sv_proj[k].x = p[0];
            sv_proj[k].y = p[1];
            sv_proj[k].z = p[2];
            sv_proj[k].w = p[3];
            sv_proj[k].u = sub_p[k].u;
            sv_proj[k].v = sub_p[k].v;
            sv_proj[k].shade = compute_vertex_shade_cam(cam, flags, sub_p[k].cz, sub_p[k].l);
            sv_proj[k].color = flat_col;
        }
        for (int k = 1; k + 1 < spn; ++k) {
            if (batch_v + 3 > 192) {
                ngi_d3d9_draw_triangles_ex(batch, batch_v, tex_ptr, 0, fd, fade_mode,
                                           color_key0, 0, 1, defer_alpha);
                batch_v = 0;
            }
            batch[batch_v++] = sv_proj[0];
            batch[batch_v++] = sv_proj[k];
            batch[batch_v++] = sv_proj[k + 1];
        }
    }
    if (batch_v > 0) {
        ngi_d3d9_draw_triangles_ex(batch, batch_v, tex_ptr, 0, fd, fade_mode,
                                   color_key0, 0, 1, defer_alpha);
    }
}

void ngi_3d_replay_world_sprite(const Ngi3dCamSnapshot *cam,
                                const Ngi3dExtractedDraw *spr,
                                int rt_w, int rt_h,
                                int lo_w, int lo_h)
{
    if (!cam || !spr || !spr->tex_ptr || !is_readable_mem(spr->tex_ptr) ||
        rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;

    const BYTE *fd = (cam->fd && is_readable_mem(cam->fd)) ? (const BYTE *)cam->fd : NULL;
    int fade_mode = fd ? cam->fade_mode : 0;

    RECT scissor;
    ngi_3d_build_scissor_from_cam(cam, rt_w, rt_h, lo_w, lo_h, &scissor);
    ngi_d3d9_set_scissor(&scissor);

    const float sx_scale = (float)rt_w / (float)lo_w;
    const float sy_scale = (float)rt_h / (float)lo_h;
    const float inv_rt_w = 1.0f / (float)rt_w;
    const float inv_rt_h = 1.0f / (float)rt_h;
    float clip_near = get_gpu_near_z_cam(cam);

    if (spr->kind == NGI_REC_SCREEN_BB) {
        float cx, cy, cz;
        cam_world_to_cam(cam, spr->spr_pos[0], spr->spr_pos[1], spr->spr_pos[2], &cx, &cy, &cz);
        if (cz <= cam->near_z * 0.25f || cz <= 1e-4f)
            return;

        float shade = compute_vertex_shade_cam(cam, spr->flags, cz, spr->spr_lum);
        float hw = spr->spr_half_w;
        float hh = spr->spr_half_h;

        NgiD3d9Vertex q[4];
        const float ux[4] = { spr->spr_uv[0], spr->spr_uv[1], spr->spr_uv[0], spr->spr_uv[1] };
        const float vx[4] = { spr->spr_uv[2], spr->spr_uv[2], spr->spr_uv[3], spr->spr_uv[3] };
        const float sx_off[4] = { -hw, +hw, -hw, +hw };
        const float sy_off[4] = { +hh, +hh, -hh, -hh };
        for (int i = 0; i < 4; ++i) {
            float p[4];
            project_cam_to_clip_cam(cam, cx + sx_off[i], cy + sy_off[i], cz,
                                    sx_scale, sy_scale, inv_rt_w, inv_rt_h, p);
            q[i].x = p[0]; q[i].y = p[1]; q[i].z = p[2]; q[i].w = p[3];
            q[i].u = ux[i]; q[i].v = vx[i];
            q[i].shade = shade;
            q[i].color = spr->flat_col;
        }
        NgiD3d9Vertex tris[6] = { q[0], q[1], q[2], q[2], q[1], q[3] };
        ngi_d3d9_draw_triangles_ex(tris, 6, spr->tex_ptr, 0, fd, fade_mode,
                                   spr->color_key0, 1, 1, spr->defer_alpha);
        return;
    }

    if (spr->kind == NGI_REC_CYL_SPRITE) {
        float dx = spr->spr_pos[0] - cam->view_pos[0];
        float dy = spr->spr_pos[1] - cam->view_pos[1];
        float dist_xy = sqrtf(dx * dx + dy * dy);
        if (dist_xy < 1e-4f)
            return;

        float scale = spr->spr_half_w / dist_xy;
        float rx = scale * dy;
        float ry = -scale * dx;
        float h = spr->spr_half_h;

        const float wx[4] = { spr->spr_pos[0] - rx, spr->spr_pos[0] + rx, spr->spr_pos[0] + rx, spr->spr_pos[0] - rx };
        const float wy[4] = { spr->spr_pos[1] - ry, spr->spr_pos[1] + ry, spr->spr_pos[1] + ry, spr->spr_pos[1] - ry };
        const float wz[4] = { spr->spr_pos[2],      spr->spr_pos[2],      spr->spr_pos[2] - h,  spr->spr_pos[2] - h  };
        const float wu[4] = { spr->spr_uv[0],       spr->spr_uv[1],       spr->spr_uv[1],       spr->spr_uv[0]       };
        const float wv[4] = { spr->spr_uv[2],       spr->spr_uv[2],       spr->spr_uv[3],       spr->spr_uv[3]       };

        RecClipVtx in_q[4];
        BOOL q_front = FALSE, q_behind = FALSE;
        for (int i = 0; i < 4; ++i) {
            cam_world_to_cam(cam, wx[i], wy[i], wz[i], &in_q[i].cx, &in_q[i].cy, &in_q[i].cz);
            in_q[i].u = wu[i];
            in_q[i].v = wv[i];
            in_q[i].l = spr->spr_lum;
            if (in_q[i].cz >= clip_near) q_front = TRUE;
            else q_behind = TRUE;
        }
        if (!q_front)
            return;

        RecClipVtx cl_q[8];
        int cn = 4;
        if (q_behind) {
            cn = sutherland_hodgman_near(in_q, 4, clip_near, cl_q, 8);
            if (cn < 3)
                return;
        } else {
            memcpy(cl_q, in_q, sizeof(in_q));
        }

        NgiD3d9Vertex pv[8];
        for (int i = 0; i < cn; ++i) {
            float p[4];
            project_cam_to_clip_cam(cam, cl_q[i].cx, cl_q[i].cy, cl_q[i].cz,
                                    sx_scale, sy_scale, inv_rt_w, inv_rt_h, p);
            pv[i].x = p[0]; pv[i].y = p[1]; pv[i].z = p[2]; pv[i].w = p[3];
            pv[i].u = cl_q[i].u; pv[i].v = cl_q[i].v;
            pv[i].shade = compute_vertex_shade_cam(cam, spr->flags, cl_q[i].cz, spr->spr_lum);
            pv[i].color = spr->flat_col;
        }
        NgiD3d9Vertex tris[18];
        int tv = 0;
        for (int i = 1; i + 1 < cn; ++i) {
            tris[tv++] = pv[0];
            tris[tv++] = pv[i];
            tris[tv++] = pv[i + 1];
        }
        ngi_d3d9_draw_triangles_ex(tris, tv, spr->tex_ptr, 0, fd, fade_mode,
                                   spr->color_key0, 1, 1, spr->defer_alpha);
    }
}

BOOL ngi_3d_extract_w3d_primitive(const void *vrt,
                                  const Ngi3dCamSnapshot *cam,
                                  const Ngi3dCamSnapshot *opt_prev_cam,
                                  const void *verts,
                                  int nverts,
                                  int color,
                                  const void *material,
                                  int flags,
                                  float *out_verts_6f,
                                  int max_verts,
                                  Ngi3dExtractedDraw *out_draw)
{
    if (!vrt || !cam || !verts || !out_draw)
        return FALSE;
    const BYTE *v3d = (const BYTE *)vrt;
    if (!is_readable_mem(v3d))
        return FALSE;

    memset(out_draw, 0, sizeof(*out_draw));
    const DWORD *tdw = (const DWORD *)material;
    const void *tex_ptr = (tdw && is_readable_mem(tdw) && tdw[0] == 0x6D786554u) ? material : NULL;
    int color_key0 = (tex_ptr && (tdw[5] & 0x01000000u)) ? 1 : 0;
    uint32_t flat_col = (color >= 0 && color < 256)
        ? ngi_d3d9_get_palette_bgra((BYTE)color)
        : 0xFFFFFFFFu;

    out_draw->tex_ptr    = tex_ptr;
    out_draw->color_key0 = color_key0;
    out_draw->flat_col   = flat_col;
    out_draw->flags      = flags;
    out_draw->defer_alpha = 1;

    if (flags & 0x100) {
        if (!tex_ptr || nverts <= 0)
            return FALSE;
        const float *v0 = (const float *)verts;
        DWORD tex_w = tdw[1];
        DWORD tex_h = tdw[2];
        if (tex_w == 0u || tex_h == 0u)
            return FALSE;

        BOOL flip_u = (v0[3] < 0.0f);
        BOOL flip_v = (v0[4] < 0.0f);
        float half_w = (float)(tex_w >> 1) * fabsf(v0[3]);
        if (half_w <= 1e-4f)
            return FALSE;

        out_draw->spr_uv[0] = flip_u ? 1.0f : 0.0f;
        out_draw->spr_uv[1] = flip_u ? 0.0f : 1.0f;
        out_draw->spr_uv[2] = flip_v ? 1.0f : 0.0f;
        out_draw->spr_uv[3] = flip_v ? 0.0f : 1.0f;
        out_draw->spr_half_w = half_w;
        out_draw->spr_lum    = v0[5];

        float wx = v0[0], wy = v0[1], wz = v0[2];
        if ((flags & 0x200) && (flags & 0x1000000) && !game_is_ngi32_jun97()) {
            const float *om = (const float *)(v3d + 0xD0u);
            const float *ot = (const float *)(v3d + 0xF4u);
            wx = v0[0] * om[0] + v0[1] * om[1] + v0[2] * om[2] + ot[0];
            wy = v0[0] * om[3] + v0[1] * om[4] + v0[2] * om[5] + ot[1];
            wz = v0[0] * om[6] + v0[1] * om[7] + v0[2] * om[8] + ot[2];
        }
        out_draw->spr_pos[0] = wx;
        out_draw->spr_pos[1] = wy;
        out_draw->spr_pos[2] = wz;

        if (flags & 0x200) {
            float hh = (float)(tex_h >> 1) * fabsf(v0[4]);
            if (hh <= 1e-4f) hh = half_w;
            out_draw->spr_half_h = hh;
            out_draw->kind = NGI_REC_SCREEN_BB;
        } else {
            float h = (float)tex_h * fabsf(v0[4]);
            if (h <= 1e-4f) h = half_w * 2.0f;
            out_draw->spr_half_h = h;
            out_draw->kind = NGI_REC_CYL_SPRITE;
        }
        return TRUE;
    }

    if (nverts >= 4) {
        const float *va = (const float *)((const BYTE *)verts + (size_t)(nverts - 2) * 32u);
        const float *vb = (const float *)((const BYTE *)verts + (size_t)(nverts - 1) * 32u);
        if (va[0] == vb[0] && va[1] == vb[1] && va[2] == vb[2])
            --nverts;
    }
    if (nverts < 3 || nverts > 64 || !out_verts_6f || max_verts < nverts)
        return FALSE;

    float world_pts[64][4];
    for (int i = 0; i < nverts; ++i) {
        const float *sv = (const float *)((const BYTE *)verts + (size_t)i * 32u);
        float wx = sv[0], wy = sv[1], wz = sv[2];
        if ((flags & 0x1000000) && !game_is_ngi32_jun97()) {
            const float *om = (const float *)(v3d + 0xD0u);
            const float *ot = (const float *)(v3d + 0xF4u);
            wx = sv[0] * om[0] + sv[1] * om[1] + sv[2] * om[2] + ot[0];
            wy = sv[0] * om[3] + sv[1] * om[4] + sv[2] * om[5] + ot[1];
            wz = sv[0] * om[6] + sv[1] * om[7] + sv[2] * om[8] + ot[2];
        }
        world_pts[i][0] = wx;
        world_pts[i][1] = wy;
        world_pts[i][2] = wz;
        world_pts[i][3] = 0.0f;

        float *dst = out_verts_6f + (size_t)i * 6u;
        dst[0] = wx;
        dst[1] = wy;
        dst[2] = wz;
        dst[3] = sv[3];
        dst[4] = sv[4];
        dst[5] = game_is_ngi32_jun97() ? sv[5] : sv[7];
    }

    if (!(flags & 0x10000) && !(flags & 0x100000) && (tex_ptr != NULL || (flags & 0x0002))) {
        BOOL front = cam_poly_is_front_facing(cam, out_verts_6f, nverts);
        if (!front && opt_prev_cam)
            front = cam_poly_is_front_facing(opt_prev_cam, out_verts_6f, nverts);
        if (!front)
            return FALSE;
    }

    const void *light_iface = *(const void *const *)(v3d + ngi_vrt_off_light());
    if (tex_ptr && color != -1 && !(flags & 0x10000) && !(flags & 0x1000000) &&
        light_iface && is_readable_mem(light_iface)) {
        const void *const *vtbl = *(const void *const *const *)light_iface;
        if (!game_is_ngi32_jun97() &&
            vtbl && is_readable_mem(vtbl) && vtbl[3] && is_readable_mem(vtbl[3])) {
            typedef struct Light32Mesh {
                const float *verts;
                const float *lums;
                const DWORD *tris;
                int          num_tris;
                int          num_verts;
            } Light32Mesh;
            typedef void (__stdcall *FnLight32GetMesh)(const void *, int, int, Light32Mesh *);
            Light32Mesh lmesh;
            memset(&lmesh, 0, sizeof(lmesh));
            ((FnLight32GetMesh)vtbl[3])(light_iface, color, 1, &lmesh);

            if (lmesh.num_tris > 0 && lmesh.num_tris <= 4096 &&
                lmesh.num_verts >= 3 && lmesh.num_verts <= 8192 &&
                lmesh.num_tris * 3 <= max_verts &&
                lmesh.verts && lmesh.lums && lmesh.tris &&
                is_readable_mem(lmesh.verts) && is_readable_mem(lmesh.lums) && is_readable_mem(lmesh.tris)) {
                const float *p0 = (const float *)verts;
                const float *p1 = (const float *)((const BYTE *)verts + 32u);
                const float *p2 = (const float *)((const BYTE *)verts + 64u);
                double best_area2 = -1.0;
                for (int ia = 1; ia + 1 < nverts; ++ia) {
                    const float *va = (const float *)((const BYTE *)verts + (size_t)ia * 32u);
                    const float *vb = (const float *)((const BYTE *)verts + (size_t)(ia + 1) * 32u);
                    double e1x = (double)va[0] - (double)p0[0];
                    double e1y = (double)va[1] - (double)p0[1];
                    double e1z = (double)va[2] - (double)p0[2];
                    double e2x = (double)vb[0] - (double)p0[0];
                    double e2y = (double)vb[1] - (double)p0[1];
                    double e2z = (double)vb[2] - (double)p0[2];
                    double cxp = e1y * e2z - e1z * e2y;
                    double cyp = e1z * e2x - e1x * e2z;
                    double czp = e1x * e2y - e1y * e2x;
                    double a2 = cxp * cxp + cyp * cyp + czp * czp;
                    if (a2 > best_area2) {
                        best_area2 = a2;
                        p1 = va;
                        p2 = vb;
                    }
                }
                double e1x = (double)p1[0] - (double)p0[0];
                double e1y = (double)p1[1] - (double)p0[1];
                double e1z = (double)p1[2] - (double)p0[2];
                double e2x = (double)p2[0] - (double)p0[0];
                double e2y = (double)p2[1] - (double)p0[1];
                double e2z = (double)p2[2] - (double)p0[2];
                double d11 = e1x * e1x + e1y * e1y + e1z * e1z;
                double d12 = e1x * e2x + e1y * e2y + e1z * e2z;
                double d22 = e2x * e2x + e2y * e2y + e2z * e2z;
                double det = d11 * d22 - d12 * d12;

                if (det > 1e-12) {
                    double inv_det = 1.0 / det;
                    double u0 = (double)p0[3], v0_uv = (double)p0[4];
                    double du1 = (double)p1[3] - u0, dv1 = (double)p1[4] - v0_uv;
                    double du2 = (double)p2[3] - u0, dv2 = (double)p2[4] - v0_uv;

                    int out_v = 0;
                    for (int ti = 0; ti < lmesh.num_tris; ++ti) {
                        const DWORD *tr = lmesh.tris + (size_t)ti * 8u;
                        DWORD vi[3] = { tr[0], tr[1], tr[2] };
                        DWORD li[3] = { tr[4], tr[5], tr[6] };
                        if (vi[0] >= (DWORD)lmesh.num_verts ||
                            vi[1] >= (DWORD)lmesh.num_verts ||
                            vi[2] >= (DWORD)lmesh.num_verts)
                            continue;
                        for (int k = 0; k < 3; ++k) {
                            const float *lv = lmesh.verts + (size_t)vi[k] * 4u;
                            float *dst = out_verts_6f + (size_t)out_v * 6u;
                            double dx = (double)lv[0] - (double)p0[0];
                            double dy = (double)lv[1] - (double)p0[1];
                            double dz = (double)lv[2] - (double)p0[2];
                            double b1 = dx * e1x + dy * e1y + dz * e1z;
                            double b2 = dx * e2x + dy * e2y + dz * e2z;
                            double s = (b1 * d22 - b2 * d12) * inv_det;
                            double t = (d11 * b2 - d12 * b1) * inv_det;
                            float lum = lmesh.lums[(size_t)li[k] * 4u];
                            if (tr[7] != 0u && ((const DWORD *)lv)[3] != 0u)
                                lum += lmesh.lums[(size_t)(li[k] + 1u) * 4u];
                            if (lum < 0.0f) lum = 0.0f;
                            if (lum > 1.0f) lum = 1.0f;
                            dst[0] = lv[0];
                            dst[1] = lv[1];
                            dst[2] = lv[2];
                            dst[3] = (float)(u0 + s * du1 + t * du2);
                            dst[4] = (float)(v0_uv + s * dv1 + t * dv2);
                            dst[5] = lum;
                            out_v++;
                        }
                    }
                    if (out_v >= 3) {
                        out_draw->kind = NGI_REC_TRILIST;
                        out_draw->vert_count = out_v;
                        return TRUE;
                    }
                    return FALSE;
                }
            }
        }
    }

    if (color == -1 && !(flags & 0x10000) && !game_is_ngi32_jun97() &&
        light_iface && is_readable_mem(light_iface)) {
        const void *const *vtbl = *(const void *const *const *)light_iface;
        if (vtbl && is_readable_mem(vtbl) && vtbl[9] && is_readable_mem(vtbl[9])) {
            typedef void (__stdcall *FnLight32EvalVerts)(const void *, const float *, int, float *);
            for (int base = 0; base < nverts; base += 4) {
                int cnt = (nverts - base > 4) ? 4 : (nverts - base);
                float out_lums[32];
                memset(out_lums, 0, sizeof(out_lums));
                ((FnLight32EvalVerts)vtbl[9])(light_iface, &world_pts[base][0], cnt, out_lums);
                for (int i = 0; i < cnt; ++i) {
                    float lum = out_lums[i * 4] + out_lums[16 + i * 4];
                    if (lum < 0.0f) lum = 0.0f;
                    if (lum > 1.0f) lum = 1.0f;
                    out_verts_6f[(size_t)(base + i) * 6u + 5u] = lum;
                }
            }
        }
    }

    out_draw->kind = NGI_REC_POLY;
    out_draw->vert_count = nverts;
    return TRUE;
}

BOOL ngi_3d_extract_space_poly(const void *vrt,
                               const Ngi3dCamSnapshot *cam,
                               const void *verts,
                               int nverts,
                               int color,
                               const void *material,
                               int flags,
                               int defer_alpha,
                               float *out_verts_6f,
                               int max_verts,
                               Ngi3dExtractedDraw *out_draw)
{
    if (!vrt || !cam || !verts || !out_verts_6f || !out_draw || (flags & 0x100))
        return FALSE;
    const BYTE *v3d = (const BYTE *)vrt;
    if (!is_readable_mem(v3d))
        return FALSE;

    if (nverts >= 4) {
        const float *va = (const float *)((const BYTE *)verts + (size_t)(nverts - 2) * 32u);
        const float *vb = (const float *)((const BYTE *)verts + (size_t)(nverts - 1) * 32u);
        if (va[0] == vb[0] && va[1] == vb[1] && va[2] == vb[2])
            --nverts;
    }
    if (nverts < 3 || nverts > 64 || max_verts < nverts)
        return FALSE;

    const DWORD *tdw = (const DWORD *)material;
    const void *tex_ptr = (tdw && is_readable_mem(tdw) && tdw[0] == 0x6D786554u) ? material : NULL;
    int color_key0 = (tex_ptr && (tdw[5] & 0x01000000u)) ? 1 : 0;
    uint32_t flat_col = (color >= 0 && color < 256)
        ? ngi_d3d9_get_palette_bgra((BYTE)color)
        : 0xFFFFFFFFu;

    BOOL any_near = FALSE;
    for (int i = 0; i < nverts; ++i) {
        const float *sv = (const float *)((const BYTE *)verts + (size_t)i * 32u);
        float *dst = out_verts_6f + (size_t)i * 6u;
        world_to_cam(v3d, flags, sv[0], sv[1], sv[2], &dst[0], &dst[1], &dst[2]);
        dst[3] = sv[3];
        dst[4] = sv[4];
        dst[5] = game_is_ngi32_jun97() ? sv[5] : sv[7];
        if (dst[2] >= -150.0f)
            any_near = TRUE;
    }
    if (!any_near)
        return FALSE;

    memset(out_draw, 0, sizeof(*out_draw));
    out_draw->kind = NGI_REC_POLY;
    out_draw->tex_ptr = tex_ptr;
    out_draw->color_key0 = color_key0;
    out_draw->flat_col = flat_col;
    out_draw->flags = flags;
    out_draw->defer_alpha = defer_alpha;
    out_draw->vert_count = nverts;
    return TRUE;
}

void ngi_3d_submit_primitive(const void *vrt,
                             const void *verts,
                             int nverts,
                             int color,
                             const void *material,
                             int flags,
                             int rt_w, int rt_h,
                             int lo_w, int lo_h)
{
    ngi_3d_submit_primitive_ex(vrt, verts, nverts, color, material, flags,
                               rt_w, rt_h, lo_w, lo_h, 1);
}

DWORD ngi_3d_get_rot_tex_dim(const void *buf)
{
    ngi_3d_install_ngi_hooks();
    if (!buf || !p_ngiMsize || !is_readable_mem(buf))
        return 0;
    size_t sz = p_ngiMsize(buf);
    if (sz < 0x20u)
        return 0;
    const BYTE *ftr = (const BYTE *)buf + sz - 0x20u;
    if (!is_readable_mem(ftr))
        return 0;
    DWORD dim = *(const DWORD *)(ftr + 0x0Cu);
    if (dim == 0 || dim > 2048u || (size_t)dim * (size_t)dim > sz - 0x20u)
        return 0;
    return dim;
}

static __inline void rt_px_to_ndc(float px, float py, float inv_w, float inv_h,
                                  float *ox, float *oy)
{
    *ox = (2.0f * (px - 0.5f)) * inv_w - 1.0f;
    *oy = 1.0f - (2.0f * (py - 0.5f)) * inv_h;
}

void ngi_3d_replay_ngb_quad(const Ngi3dCamSnapshot *cam,
                            const void *ngb,
                            DWORD raw_dim,
                            float sx0, float sy0, float sw, float sh,
                            int frame_idx,
                            const float *rot_vec2,
                            int rt_w, int rt_h,
                            int lo_w, int lo_h,
                            int use_fade)
{
    if (!cam || !ngb || !is_readable_mem(ngb) || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;

    sx0 += (float)cam->org_x * (float)rt_w / (float)lo_w;
    sy0 += (float)cam->org_y * (float)rt_h / (float)lo_h;

    RECT scissor;
    ngi_3d_build_scissor_from_cam(cam, rt_w, rt_h, lo_w, lo_h, &scissor);
    ngi_d3d9_set_scissor(&scissor);

    const BYTE *fd = (use_fade && cam->fd && is_readable_mem(cam->fd)) ? (const BYTE *)cam->fd : NULL;
    int fade_mode = (use_fade && fd) ? cam->fade_mode : 0;
    float shade = 0.0f;
    if (use_fade && fd && fade_mode == 0) {
        shade = cam->fade_ratio;
        if (shade < 0.0f) shade = 0.0f;
        if (shade > 1.0f) shade = 1.0f;
    }

    float inv_w = 1.0f / (float)rt_w;
    float inv_h = 1.0f / (float)rt_h;

    if (!rot_vec2 || raw_dim == 0u) {
        float l_nx, r_nx, t_ny, b_ny;
        rt_px_to_ndc(sx0,      sy0,      inv_w, inv_h, &l_nx, &t_ny);
        rt_px_to_ndc(sx0 + sw, sy0 + sh, inv_w, inv_h, &r_nx, &b_ny);
        NgiD3d9Vertex tris[6] = {
            { l_nx, t_ny, 0.0f, 1.0f, 0.0f, 0.0f, shade, 0xFFFFFFFFu },
            { r_nx, t_ny, 0.0f, 1.0f, 1.0f, 0.0f, shade, 0xFFFFFFFFu },
            { l_nx, b_ny, 0.0f, 1.0f, 0.0f, 1.0f, shade, 0xFFFFFFFFu },
            { l_nx, b_ny, 0.0f, 1.0f, 0.0f, 1.0f, shade, 0xFFFFFFFFu },
            { r_nx, t_ny, 0.0f, 1.0f, 1.0f, 0.0f, shade, 0xFFFFFFFFu },
            { r_nx, b_ny, 0.0f, 1.0f, 1.0f, 1.0f, shade, 0xFFFFFFFFu },
        };
        ngi_d3d9_draw_triangles_ex(tris, 6, ngb, 0u, fd, fade_mode, 1, 1,
                                   NGI_D3D9_Z_NONE, 0);
        return;
    }

    enum { ROT_SEGS = 64 };
    NgiD3d9Vertex tris[ROT_SEGS * 3];
    float aw = (sw < 0.0f) ? -sw : sw;
    float ah = (sh < 0.0f) ? -sh : sh;
    float rx = aw * 0.5f;
    float ry = ah * 0.5f;
    float cx = sx0 + rx;
    float cy = sy0 + ry;
    float inv_sw = (sw != 0.0f) ? (1.0f / sw) : 0.0f;
    float inv_sh = (sh != 0.0f) ? (1.0f / sh) : 0.0f;
    float r0 = rot_vec2[0];
    float r1 = rot_vec2[1];
    float u_base = (float)((frame_idx * (int)raw_dim) & 0xFF) / 256.0f;
    float u_scale = (float)raw_dim / 256.0f;

    float c_nx, c_ny;
    rt_px_to_ndc(cx, cy, inv_w, inv_h, &c_nx, &c_ny);
    NgiD3d9Vertex vc = { c_nx, c_ny, 0.0f, 1.0f, u_base + 0.5f * u_scale, 0.5f, shade, 0xFFFFFFFFu };

    const float two_pi = 6.28318530718f;
    for (int i = 0; i < ROT_SEGS; ++i) {
        float a0 = two_pi * (float)i / (float)ROT_SEGS;
        float a1 = two_pi * (float)(i + 1) / (float)ROT_SEGS;
        float px0 = cx + rx * cosf(a0), py0 = cy + ry * sinf(a0);
        float px1 = cx + rx * cosf(a1), py1 = cy + ry * sinf(a1);
        float nx0 = (px0 - cx) * inv_sw, ny0 = (py0 - cy) * inv_sh;
        float nx1 = (px1 - cx) * inv_sw, ny1 = (py1 - cy) * inv_sh;
        float x0_n, y0_n, x1_n, y1_n;
        rt_px_to_ndc(px0, py0, inv_w, inv_h, &x0_n, &y0_n);
        rt_px_to_ndc(px1, py1, inv_w, inv_h, &x1_n, &y1_n);
        float u0_l = 0.5f + nx0 * r1 + ny0 * r0;
        float v0_l = 0.5f + nx0 * r0 - ny0 * r1;
        float u1_l = 0.5f + nx1 * r1 + ny1 * r0;
        float v1_l = 0.5f + nx1 * r0 - ny1 * r1;
        if (u0_l < 0.0f) u0_l = 0.0f; else if (u0_l > 1.0f) u0_l = 1.0f;
        if (v0_l < 0.0f) v0_l = 0.0f; else if (v0_l > 1.0f) v0_l = 1.0f;
        if (u1_l < 0.0f) u1_l = 0.0f; else if (u1_l > 1.0f) u1_l = 1.0f;
        if (v1_l < 0.0f) v1_l = 0.0f; else if (v1_l > 1.0f) v1_l = 1.0f;
        tris[i * 3 + 0] = vc;
        tris[i * 3 + 1] = (NgiD3d9Vertex){
            x0_n, y0_n, 0.0f, 1.0f,
            u_base + u0_l * u_scale,
            v0_l,
            shade, 0xFFFFFFFFu
        };
        tris[i * 3 + 2] = (NgiD3d9Vertex){
            x1_n, y1_n, 0.0f, 1.0f,
            u_base + u1_l * u_scale,
            v1_l,
            shade, 0xFFFFFFFFu
        };
    }
    ngi_d3d9_draw_triangles_ex(tris, ROT_SEGS * 3, ngb, raw_dim, fd, fade_mode, 1, 0,
                               NGI_D3D9_Z_NONE, 0);
}

void ngi_3d_submit_ngb_quad(const void *vrt,
                            const void *ngb,
                            DWORD raw_dim,
                            float sx0, float sy0, float sw, float sh,
                            int frame_idx,
                            const float *rot_vec2,
                            int rt_w, int rt_h,
                            int lo_w, int lo_h,
                            int use_fade)
{
    if (!vrt || !ngb || !is_readable_mem(vrt))
        return;
    Ngi3dCamSnapshot cam;
    const BYTE *v3d = (const BYTE *)vrt;
    memset(&cam, 0, sizeof(cam));
    cam.org_x = *(const int *)(v3d + 0x04u);
    cam.org_y = *(const int *)(v3d + 0x08u);
    cam.fade_ratio = *(const float *)(v3d + 0x0Cu);
    cam.fd = *(const void *const *)(v3d + 0x58u);
    cam.fade_mode = (int)v3d[0x92u];
    memcpy(cam.clip_rect, v3d + 0x6Cu, sizeof(cam.clip_rect));
    ngi_3d_replay_ngb_quad(&cam, ngb, raw_dim, sx0, sy0, sw, sh,
                           frame_idx, rot_vec2, rt_w, rt_h, lo_w, lo_h, use_fade);
}

void ngi_3d_replay_star_point(const Ngi3dCamSnapshot *cam,
                              int color_idx,
                              float fx, float fy,
                              float half_w, float half_h,
                              int rt_w, int rt_h,
                              int lo_w, int lo_h)
{
    if (!cam || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;

    RECT scissor;
    ngi_3d_build_scissor_from_cam(cam, rt_w, rt_h, lo_w, lo_h, &scissor);
    ngi_d3d9_set_scissor(&scissor);

    float px = fx + (float)cam->org_x * (float)rt_w / (float)lo_w;
    float py = fy + (float)cam->org_y * (float)rt_h / (float)lo_h;

    const BYTE *fd = (cam->fd && is_readable_mem(cam->fd)) ? (const BYTE *)cam->fd : NULL;
    int fade_mode = fd ? cam->fade_mode : 0;
    BYTE final_idx = (BYTE)(color_idx & 0xFF);
    if (fade_mode == 0 && fd) {
        DWORD n = *(const DWORD *)fd;
        if (n > 1u && n <= 512u) {
            float ratio = cam->fade_ratio;
            if (ratio < 0.0f) ratio = 0.0f;
            if (ratio > 1.0f) ratio = 1.0f;
            int lvl = (int)(ratio * (float)(n - 1u) + 0.5f);
            if (lvl < 0) lvl = 0;
            if (lvl >= (int)n) lvl = (int)n - 1;
            const BYTE *row = *(const BYTE *const *)(fd + ngi_fd_off_rows() + (size_t)lvl * 8u);
            if (row && is_readable_mem(row))
                final_idx = row[final_idx];
        }
    }
    DWORD bgra = (final_idx == 0) ? 0xFF000000u : ngi_d3d9_get_palette_bgra(final_idx);

    float inv_w = 1.0f / (float)rt_w;
    float inv_h = 1.0f / (float)rt_h;
    float l, t, r, b;
    rt_px_to_ndc(px - half_w, py - half_h, inv_w, inv_h, &l, &t);
    rt_px_to_ndc(px + half_w, py + half_h, inv_w, inv_h, &r, &b);
    NgiD3d9Vertex tris[6] = {
        { l, t, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
        { r, t, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
        { l, b, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
        { l, b, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
        { r, t, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
        { r, b, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
    };
    ngi_d3d9_draw_triangles_ex(tris, 6, NULL, 0u, (fade_mode != 0) ? fd : NULL,
                               fade_mode, 0, 1, NGI_D3D9_Z_NONE, 0);
}

void ngi_3d_submit_star_point(const void *vrt,
                              int color_idx,
                              float fx, float fy,
                              float half_w, float half_h,
                              int rt_w, int rt_h,
                              int lo_w, int lo_h)
{
    if (!vrt || !is_readable_mem(vrt))
        return;
    Ngi3dCamSnapshot cam;
    const BYTE *v3d = (const BYTE *)vrt;
    memset(&cam, 0, sizeof(cam));
    cam.org_x = *(const int *)(v3d + 0x04u);
    cam.org_y = *(const int *)(v3d + 0x08u);
    cam.fade_ratio = *(const float *)(v3d + 0x0Cu);
    cam.fd = *(const void *const *)(v3d + 0x58u);
    cam.fade_mode = (int)v3d[0x92u];
    memcpy(cam.clip_rect, v3d + 0x6Cu, sizeof(cam.clip_rect));
    ngi_3d_replay_star_point(&cam, color_idx, fx, fy, half_w, half_h, rt_w, rt_h, lo_w, lo_h);
}

void ngi_3d_replay_screen_rect(const Ngi3dCamSnapshot *cam,
                               int color_idx,
                               int x0, int y0, int x1, int y1,
                               int rt_w, int rt_h,
                               int lo_w, int lo_h,
                               float depth_z)
{
    if (!cam || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;

    int sx0 = ((x0 < x1) ? x0 : x1) + cam->org_x;
    int sy0 = ((y0 < y1) ? y0 : y1) + cam->org_y;
    int sx1 = ((x0 > x1) ? x0 : x1) + cam->org_x + 1;
    int sy1 = ((y0 > y1) ? y0 : y1) + cam->org_y + 1;

    RECT scissor;
    ngi_3d_build_scissor_from_cam(cam, rt_w, rt_h, lo_w, lo_h, &scissor);
    ngi_d3d9_set_scissor(&scissor);

    float l = (2.0f * ((float)sx0 * rt_w / (float)lo_w - 0.5f)) / (float)rt_w - 1.0f;
    float r = (2.0f * ((float)sx1 * rt_w / (float)lo_w - 0.5f)) / (float)rt_w - 1.0f;
    float t = 1.0f - (2.0f * ((float)sy0 * rt_h / (float)lo_h - 0.5f)) / (float)rt_h;
    float b = 1.0f - (2.0f * ((float)sy1 * rt_h / (float)lo_h - 0.5f)) / (float)rt_h;

    const BYTE *fd = (cam->fd && is_readable_mem(cam->fd)) ? (const BYTE *)cam->fd : NULL;
    int fade_mode = fd ? cam->fade_mode : 0;
    DWORD bgra = (color_idx == 0) ? 0xFF000000u : ngi_d3d9_get_palette_bgra((BYTE)color_idx);
    if (fade_mode != 0)
        bgra = (bgra & 0x00FFFFFFu) | ((fade_mode == 2) ? 0x80000000u : 0x58000000u);

    NgiD3d9Vertex tris[6] = {
        { l, t, depth_z, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
        { r, t, depth_z, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
        { l, b, depth_z, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
        { l, b, depth_z, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
        { r, t, depth_z, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
        { r, b, depth_z, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
    };
    ngi_d3d9_draw_triangles(tris, 6, NULL, fd, fade_mode, 0, 1, 0);
}

static void emit_ndc_solid_quad(NgiD3d9Vertex *out6,
                                float px0, float py0, float px1, float py1,
                                float inv_w, float inv_h, DWORD bgra)
{
    float l, t, r, b;
    rt_px_to_ndc(px0, py0, inv_w, inv_h, &l, &t);
    rt_px_to_ndc(px1, py1, inv_w, inv_h, &r, &b);
    out6[0] = (NgiD3d9Vertex){ l, t, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra };
    out6[1] = (NgiD3d9Vertex){ r, t, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra };
    out6[2] = (NgiD3d9Vertex){ l, b, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra };
    out6[3] = (NgiD3d9Vertex){ l, b, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra };
    out6[4] = (NgiD3d9Vertex){ r, t, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra };
    out6[5] = (NgiD3d9Vertex){ r, b, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra };
}

void ngi_3d_replay_screen_box_outline(const Ngi3dCamSnapshot *cam,
                                      int color_idx,
                                      float x0, float y0, float x1, float y1,
                                      int border_px,
                                      int rt_w, int rt_h,
                                      int lo_w, int lo_h)
{
    if (!cam || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;

    RECT scissor;
    ngi_3d_build_scissor_from_cam(cam, rt_w, rt_h, lo_w, lo_h, &scissor);
    ngi_d3d9_set_scissor(&scissor);

    float fx_min = (x0 < x1) ? x0 : x1;
    float fx_max = (x0 > x1) ? x0 : x1;
    float fy_min = (y0 < y1) ? y0 : y1;
    float fy_max = (y0 > y1) ? y0 : y1;

    float org_x_hi = (float)cam->org_x * (float)rt_w / (float)lo_w;
    float org_y_hi = (float)cam->org_y * (float)rt_h / (float)lo_h;
    int ix0 = (int)floorf(fx_min + org_x_hi + 0.5f);
    int iy0 = (int)floorf(fy_min + org_y_hi + 0.5f);
    int ix1 = (int)floorf(fx_max + org_x_hi + 0.5f);
    int iy1 = (int)floorf(fy_max + org_y_hi + 0.5f);

    if (ix1 < 0 || iy1 < 0 || ix0 >= rt_w || iy0 >= rt_h)
        return;

    int bw = (border_px > 0) ? border_px : 1;
    DWORD bgra = (color_idx == 0) ? 0xFF000000u : (ngi_d3d9_get_palette_bgra((BYTE)color_idx) | 0xFF000000u);
    float inv_w = 1.0f / (float)rt_w;
    float inv_h = 1.0f / (float)rt_h;

    int box_w = ix1 - ix0 + 1;
    int box_h = iy1 - iy0 + 1;
    NgiD3d9Vertex tris[24];
    int nverts = 0;

    if (box_w <= 2 * bw || box_h <= 2 * bw) {
        emit_ndc_solid_quad(tris, (float)ix0, (float)iy0, (float)(ix1 + 1), (float)(iy1 + 1),
                            inv_w, inv_h, bgra);
        nverts = 6;
    } else {
        /* Верхняя и нижняя стороны */
        emit_ndc_solid_quad(tris + 0,  (float)ix0, (float)iy0,            (float)(ix1 + 1), (float)(iy0 + bw),      inv_w, inv_h, bgra);
        emit_ndc_solid_quad(tris + 6,  (float)ix0, (float)(iy1 + 1 - bw), (float)(ix1 + 1), (float)(iy1 + 1),       inv_w, inv_h, bgra);
        /* Левая и правая стороны между ними */
        emit_ndc_solid_quad(tris + 12, (float)ix0,            (float)(iy0 + bw), (float)(ix0 + bw), (float)(iy1 + 1 - bw), inv_w, inv_h, bgra);
        emit_ndc_solid_quad(tris + 18, (float)(ix1 + 1 - bw), (float)(iy0 + bw), (float)(ix1 + 1),  (float)(iy1 + 1 - bw), inv_w, inv_h, bgra);
        nverts = 24;
    }
    ngi_d3d9_draw_triangles_ex(tris, nverts, NULL, 0u, NULL, 0, 0, 0, NGI_D3D9_Z_NONE, 0);
}

BOOL ngi_3d_extract_alf_line_style(const void *vrt, int color, BYTE *out_pal_idx, BYTE *out_alpha)
{
    if (!vrt || (color & 0x10000) != 0 || !is_readable_mem(vrt))
        return FALSE;

    const BYTE *v3d = (const BYTE *)vrt;
    const BYTE *fd = *(const BYTE *const *)(v3d + 0x58u);
    int fade_mode = (int)v3d[0x92u];
    if (!fd || fade_mode == 0 || !is_readable_mem(fd))
        return FALSE;

    int num_levels = *(const int *)fd;
    if (num_levels <= 1 || num_levels > 512)
        return FALSE;

    int lvl = color & 0xFFFF;
    if (lvl < 0) lvl = 0;
    if (lvl >= num_levels) lvl = num_levels - 1;

    const BYTE *top_slot = fd + ngi_fd_off_rows() + (size_t)(num_levels - 1) * 8u;
    if (!is_readable_mem(top_slot))
        return FALSE;
    const BYTE *top_row = *(const BYTE *const *)top_slot;
    if (!top_row || !is_readable_mem(top_row))
        return FALSE;

    BYTE top_idx = top_row[0];
    int qa = (int)floorf(((float)lvl / (float)(num_levels - 1)) * 255.0f + 0.5f);
    if (qa < 0) qa = 0;
    if (qa > 255) qa = 255;

    if (out_pal_idx) *out_pal_idx = top_idx;
    if (out_alpha)   *out_alpha = (BYTE)qa;
    return TRUE;
}

void ngi_3d_replay_shaded_line(const Ngi3dCamSnapshot *cam,
                               BYTE pal_idx, BYTE alpha_u8,
                               int x0, int y0, int x1, int y1,
                               int rt_w, int rt_h,
                               int lo_w, int lo_h)
{
    if (!cam || alpha_u8 == 0u || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;

    RECT scissor;
    ngi_3d_build_scissor_from_cam(cam, rt_w, rt_h, lo_w, lo_h, &scissor);
    ngi_d3d9_set_scissor(&scissor);

    DWORD rgb = (pal_idx == 0u) ? 0x00000000u : (ngi_d3d9_get_palette_bgra(pal_idx) & 0x00FFFFFFu);
    DWORD bgra = ((DWORD)alpha_u8 << 24) | rgb;
    float sx = (float)rt_w / (float)lo_w;
    float sy = (float)rt_h / (float)lo_h;
    float inv_w = 1.0f / (float)rt_w;
    float inv_h = 1.0f / (float)rt_h;
    int bw = (int)floorf(sy * 0.75f + 0.5f);
    if (bw < 1)
        bw = 1;

    NgiD3d9Vertex tris[6];
    if (y0 == y1) {
        int lx0 = ((x0 < x1) ? x0 : x1) + cam->org_x;
        int lx1 = ((x0 > x1) ? x0 : x1) + cam->org_x;
        int ly  = y0 + cam->org_y;
        float px0 = floorf((float)lx0 * sx + 0.5f);
        float px1 = floorf(((float)lx1 + 1.0f) * sx + 0.5f);
        if (px1 < px0 + (float)bw) px1 = px0 + (float)bw;
        float py0 = floorf((float)ly * sy + 0.5f);
        emit_ndc_solid_quad(tris, px0, py0, px1, py0 + (float)bw, inv_w, inv_h, bgra);
    } else if (x0 == x1) {
        int ly0 = ((y0 < y1) ? y0 : y1) + cam->org_y;
        int ly1 = ((y0 > y1) ? y0 : y1) + cam->org_y;
        int lx  = x0 + cam->org_x;
        float py0 = floorf((float)ly0 * sy + 0.5f);
        float py1 = floorf(((float)ly1 + 1.0f) * sy + 0.5f);
        if (py1 < py0 + (float)bw) py1 = py0 + (float)bw;
        float px0 = floorf((float)lx * sx + 0.5f);
        emit_ndc_solid_quad(tris, px0, py0, px0 + (float)bw, py1, inv_w, inv_h, bgra);
    } else {
        float ax = ((float)(x0 + cam->org_x) + 0.5f) * sx;
        float ay = ((float)(y0 + cam->org_y) + 0.5f) * sy;
        float bx = ((float)(x1 + cam->org_x) + 0.5f) * sx;
        float by = ((float)(y1 + cam->org_y) + 0.5f) * sy;
        float dx = bx - ax;
        float dy = by - ay;
        float len = sqrtf(dx * dx + dy * dy);
        if (len < 1e-3f)
            return;
        float hw = 0.5f * (float)bw;
        float nx = -dy * (hw / len);
        float ny =  dx * (hw / len);
        float x0a, y0a, x1a, y1a, x0b, y0b, x1b, y1b;
        rt_px_to_ndc(ax + nx, ay + ny, inv_w, inv_h, &x0a, &y0a);
        rt_px_to_ndc(bx + nx, by + ny, inv_w, inv_h, &x1a, &y1a);
        rt_px_to_ndc(ax - nx, ay - ny, inv_w, inv_h, &x0b, &y0b);
        rt_px_to_ndc(bx - nx, by - ny, inv_w, inv_h, &x1b, &y1b);
        tris[0] = (NgiD3d9Vertex){ x0a, y0a, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra };
        tris[1] = (NgiD3d9Vertex){ x1a, y1a, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra };
        tris[2] = (NgiD3d9Vertex){ x0b, y0b, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra };
        tris[3] = (NgiD3d9Vertex){ x0b, y0b, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra };
        tris[4] = (NgiD3d9Vertex){ x1a, y1a, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra };
        tris[5] = (NgiD3d9Vertex){ x1b, y1b, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra };
    }
    ngi_d3d9_draw_triangles_ex(tris, 6, NULL, 0u, NULL, 1, 0, 0, NGI_D3D9_Z_NONE, 1);
}

void ngi_3d_submit_shaded_line(const void *vrt,
                               BYTE pal_idx, BYTE alpha_u8,
                               int x0, int y0, int x1, int y1,
                               int rt_w, int rt_h,
                               int lo_w, int lo_h)
{
    if (!vrt || !is_readable_mem(vrt))
        return;
    Ngi3dCamSnapshot cam;
    const BYTE *v3d = (const BYTE *)vrt;
    memset(&cam, 0, sizeof(cam));
    cam.org_x = *(const int *)(v3d + 0x04u);
    cam.org_y = *(const int *)(v3d + 0x08u);
    memcpy(cam.clip_rect, v3d + 0x6Cu, sizeof(cam.clip_rect));
    ngi_3d_replay_shaded_line(&cam, pal_idx, alpha_u8, x0, y0, x1, y1, rt_w, rt_h, lo_w, lo_h);
}

void ngi_3d_submit_screen_rect(const void *vrt,
                               int color_idx,
                               int x0, int y0, int x1, int y1,
                               int rt_w, int rt_h,
                               int lo_w, int lo_h,
                               float depth_z)
{
    if (!vrt || !is_readable_mem(vrt))
        return;
    Ngi3dCamSnapshot cam;
    const BYTE *v3d = (const BYTE *)vrt;
    memset(&cam, 0, sizeof(cam));
    cam.org_x = *(const int *)(v3d + 0x04u);
    cam.org_y = *(const int *)(v3d + 0x08u);
    cam.fd = *(const void *const *)(v3d + 0x58u);
    cam.fade_mode = (int)v3d[0x92u];
    memcpy(cam.clip_rect, v3d + 0x6Cu, sizeof(cam.clip_rect));
    ngi_3d_replay_screen_rect(&cam, color_idx, x0, y0, x1, y1, rt_w, rt_h, lo_w, lo_h, depth_z);
}

void ngi_3d_submit_line(const void *vrt,
                        int color_idx,
                        int x0, int y0, int x1, int y1,
                        int rt_w, int rt_h,
                        int lo_w, int lo_h)
{
    if (!vrt || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;

    const BYTE *v3d = (const BYTE *)vrt;
    int org_x = *(const int *)(v3d + 0x04u);
    int org_y = *(const int *)(v3d + 0x08u);

    RECT scissor;
    build_scissor_rect(v3d, rt_w, rt_h, lo_w, lo_h, &scissor);
    ngi_d3d9_set_scissor(&scissor);

    float fx0 = ((float)(x0 + org_x) + 0.5f) * (float)rt_w / (float)lo_w;
    float fy0 = ((float)(y0 + org_y) + 0.5f) * (float)rt_h / (float)lo_h;
    float fx1 = ((float)(x1 + org_x) + 0.5f) * (float)rt_w / (float)lo_w;
    float fy1 = ((float)(y1 + org_y) + 0.5f) * (float)rt_h / (float)lo_h;

    float nx0 = (2.0f * (fx0 - 0.5f)) / (float)rt_w - 1.0f;
    float ny0 = 1.0f - (2.0f * (fy0 - 0.5f)) / (float)rt_h;
    float nx1 = (2.0f * (fx1 - 0.5f)) / (float)rt_w - 1.0f;
    float ny1 = 1.0f - (2.0f * (fy1 - 0.5f)) / (float)rt_h;

    const BYTE *fd = *(const BYTE *const *)(v3d + 0x58u);
    int fade_mode = (int)v3d[0x92u];
    DWORD bgra;
    if (fade_mode != 0 && fd) {
        float ratio = *(const float *)(fd + 0x00u);
        (void)ratio;
        float r = *(const float *)(fd + 0x3Cu);
        float g = *(const float *)(fd + 0x38u);
        float b = *(const float *)(fd + 0x40u);
        float scale = (float)color_idx / ((*(const int *)fd > 0) ? (float)(*(const int *)fd) : 256.0f);
        int ri = (int)(r * scale * 255.0f); if (ri < 0) ri = 0; if (ri > 255) ri = 255;
        int gi = (int)(g * scale * 255.0f); if (gi < 0) gi = 0; if (gi > 255) gi = 255;
        int bi = (int)(b * scale * 255.0f); if (bi < 0) bi = 0; if (bi > 255) bi = 255;
        bgra = 0xFF000000u | ((DWORD)ri << 16) | ((DWORD)gi << 8) | (DWORD)bi;
    } else {
        bgra = (color_idx == 0) ? 0xFF000000u : ngi_d3d9_get_palette_bgra((BYTE)(color_idx & 0xFF));
    }

    NgiD3d9Vertex lv[2] = {
        { nx0, ny0, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
        { nx1, ny1, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, bgra },
    };
    ngi_d3d9_draw_lines(lv, 2, fd, fade_mode);
}
