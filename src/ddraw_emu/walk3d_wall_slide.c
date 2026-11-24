/*
 * Исправление физики столкновений со стенами в WALK3D.DLL.
 *
 * В оригинальном WALK3D при касании стены вызывается поворот угла камеры
 * (функция 0x10020E00, меняющая yaw 0x10163AC4). Данный модуль перехватывает
 * шаги движения и отклика на столкновение в основном кадре (0x1001E020):
 * сохраняет желаемый вектор перемещения за кадр, отменяет поворот камеры и
 * проецирует движение на касательную к стене (скорость плавно масштабируется
 * пропорционально косинусу угла к стене / синусу угла между камерой и стеной).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "walk3d_wall_slide.h"

typedef int (__cdecl *FnWalkMove)(void);

static BOOL       g_hooked = FALSE;
static uintptr_t  g_wbase = 0;
static FnWalkMove real_move_pass1 = NULL;
static FnWalkMove real_move_pass2 = NULL;

static float      g_move_dx = 0.0f;
static float      g_move_dy = 0.0f;
static float      g_slide_dx = 0.0f;
static float      g_slide_dy = 0.0f;
static BOOL       g_slide_active = FALSE;

static int __cdecl hook_move_pass1(void)
{
    volatile float *p_px = (volatile float *)(g_wbase + 0x8C828u);
    volatile float *p_py = (volatile float *)(g_wbase + 0x8C82Cu);
    volatile float *p_ox = (volatile float *)(g_wbase + 0x7910Cu);
    volatile float *p_oy = (volatile float *)(g_wbase + 0x79110u);

    float px = *p_px;
    float py = *p_py;
    *p_ox = px;
    *p_oy = py;

    g_slide_active = FALSE;
    g_slide_dx = 0.0f;
    g_slide_dy = 0.0f;

    int ret = real_move_pass1();

    g_move_dx = *p_px - px;
    g_move_dy = *p_py - py;
    return ret;
}

static void __cdecl hook_wall_hit1(int wall_idx)
{
    g_slide_dx = 0.0f;
    g_slide_dy = 0.0f;
    g_slide_active = TRUE;

    if ((g_move_dx * g_move_dx + g_move_dy * g_move_dy) <= 1e-4f)
        return;
    if (wall_idx < 0)
        return;

    float dist   = *(const volatile float *)(g_wbase + 0x11F868u);
    float radius = *(const volatile float *)(g_wbase + 0x79104u);
    if (dist >= radius)
        return;

    const BYTE *walls = *(const BYTE *const volatile *)(g_wbase + 0x678F0u);
    const BYTE *verts = *(const BYTE *const volatile *)(g_wbase + 0x78F70u);
    if (!walls || !verts)
        return;

    const BYTE *w = walls + (size_t)wall_idx * 0x80u;
    int16_t v0 = *(const int16_t *)(w + 8);
    int16_t v1 = *(const int16_t *)(w + 10);
    float wnz = *(const float *)(w + 0x18);
    if (v0 < 0 || v1 < 0)
        return;

    const float *p0 = (const float *)(verts + (size_t)v0 * 32u);
    const float *p1 = (const float *)(verts + (size_t)v1 * 32u);
    float x0 = p0[0], y0 = p0[1];
    float x1 = p1[0], y1 = p1[1];

    float px = *(const volatile float *)(g_wbase + 0x8C828u);
    float py = *(const volatile float *)(g_wbase + 0x8C82Cu);

    float ex = x1 - x0;
    float ey = y1 - y0;
    float len2 = ex * ex + ey * ey;
    if (len2 < 1e-4f)
        return;

    float u = ((px - x0) * ex + (py - y0) * ey) / len2;

    float nx, ny, tx, ty, dist0;
    if (u > 0.0f && u < 1.0f) {
        float inv_len = 1.0f / sqrtf(len2);
        tx = ex * inv_len;
        ty = ey * inv_len;
        nx = -ty;
        ny = tx;

        float cx = x0 + u * ex;
        float cy = y0 + u * ey;
        float rx = px - cx;
        float ry = py - cy;
        dist0 = sqrtf(rx * rx + ry * ry);
        if (rx * nx + ry * ny < 0.0f) {
            nx = -nx;
            ny = -ny;
        }
    } else {
        float cx = (u <= 0.0f) ? x0 : x1;
        float cy = (u <= 0.0f) ? y0 : y1;
        float rx = px - cx;
        float ry = py - cy;
        dist0 = sqrtf(rx * rx + ry * ry);
        if (dist0 < 1e-4f)
            return;
        nx = rx / dist0;
        ny = ry / dist0;
        tx = -ny;
        ty = nx;
    }

    float d_n = g_move_dx * nx + g_move_dy * ny;
    float d_t = g_move_dx * tx + g_move_dy * ty;
    if (d_n < 0.0f) {
        float close_in = 0.0f;
        if (fabsf(wnz) < 0.05f) {
            float gap = dist0 - (radius + 4.0f);
            if (gap > 0.0f)
                close_in = (-d_n < gap) ? -d_n : gap;
        }
        g_slide_dx = tx * d_t - nx * close_in;
        g_slide_dy = ty * d_t - ny * close_in;
    }
}

static int __cdecl hook_move_pass2(void)
{
    if (!g_slide_active)
        return real_move_pass2();

    g_slide_active = FALSE;

    volatile float *p_px = (volatile float *)(g_wbase + 0x8C828u);
    volatile float *p_py = (volatile float *)(g_wbase + 0x8C82Cu);
    volatile float *p_ox = (volatile float *)(g_wbase + 0x7910Cu);
    volatile float *p_oy = (volatile float *)(g_wbase + 0x79110u);

    float px = *p_px;
    float py = *p_py;
    *p_ox = px;
    *p_oy = py;
    *p_px = px + g_slide_dx;
    *p_py = py + g_slide_dy;
    return 0;
}

static void __cdecl hook_wall_hit2(int wall_idx)
{
    (void)wall_idx;
}

typedef struct {
    DWORD       rva;
    BYTE        expected[5];
    const void *hook_fn;
} WallCallSite;

void walk3d_wall_slide_init(void)
{
    if (g_hooked)
        return;

    uintptr_t wbase = (uintptr_t)GetModuleHandleA("walk3d.dll");
    if (!wbase)
        return;

    static const WallCallSite sites[5] = {
        { 0x1E757u, { 0xE8, 0x54, 0xAD, 0xFF, 0xFF }, hook_move_pass1 },
        { 0x1E75Eu, { 0xE8, 0x6D, 0xB6, 0xFF, 0xFF }, hook_move_pass1 },
        { 0x1F141u, { 0xE8, 0xBA, 0x1C, 0x00, 0x00 }, hook_wall_hit1  },
        { 0x1F299u, { 0xE8, 0x32, 0xAB, 0xFF, 0xFF }, hook_move_pass2 },
        { 0x1F5D8u, { 0xE8, 0x23, 0x18, 0x00, 0x00 }, hook_wall_hit2  }
    };

    MEMORY_BASIC_INFORMATION mbi;
    for (int i = 0; i < 5; ++i) {
        const BYTE *p = (const BYTE *)(wbase + sites[i].rva);
        if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
            return;
        if (memcmp(p, sites[i].expected, 5) != 0)
            return;
    }

    g_wbase = wbase;
    real_move_pass1 = (FnWalkMove)(wbase + 0x194B0u);
    real_move_pass2 = (FnWalkMove)(wbase + 0x19DD0u);

    for (int i = 0; i < 5; ++i) {
        BYTE *p = (BYTE *)(wbase + sites[i].rva);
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
