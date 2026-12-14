/*
 * Исправление открытия и закрытия дверей в WALK3D.DLL.
 *
 * В оригинальном WALK3D вертикальные двери (wall[+0x20] == 0, типы 1, 2, 0x3C,
 * 0x3D, 0x3E) отбираются в проходе видимости 0x1001B2E6..0x1001B5E8 только
 * после проверки попадания в горизонтальный фрустум камеры (и только по первой
 * створке для двустворчатых дверей типа 2), а расстояние до них и при открытии
 * (0x1001B545), и при закрытии (0x1001AF85) считается как 3D-расстояние до
 * одной точки door_center[d] вместо 3D-расстояния до полного проёма двери.
 *
 * Данный модуль:
 *   1. Перехватывает точку выбора двери 0x1ADFD, дополняя поиск сканированием
 *      всех разблокированных вертикальных дверей в текущем (и смежном) секторе
 *      с сохранением исходных проверок высоты и замеряет дистанцию до полного
 *      прямоугольного объёма проёма (включая обе створки для типа 2 и толщину).
 *   2. Кэширует геометрию закрытого проёма (поскольку во время/после открытия
 *      вершины створки сдвигаются в косяк) и использует её в перехвате 0x1AF85
 *      при проверке закрытия двери.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "walk3d_door_fix.h"
#include "game_ver.h"

#define W3D_RVA_FORCED_DOOR       WR(0x03B244u)
#define W3D_RVA_LOCK_3D           WR(0x03B264u)
#define W3D_RVA_LOCK_3E           WR(0x03B268u)
#define W3D_RVA_PLAYER_HEIGHT     WR(0x03B314u)
#define W3D_RVA_DOOR_CLOSING      WR(0x066878u)
#define W3D_RVA_WALLS_PTR         WR(0x0678F0u)
#define W3D_RVA_VERTS_PTR         WR(0x078F70u)
#define W3D_RVA_PLAYER_HEAD_Z     WR(0x08C4ECu)
#define W3D_RVA_PLAYER_FOOT_Z     WR(0x08C804u)
#define W3D_RVA_PLAYER_POS        WR(0x08C828u)
#define W3D_RVA_SEC_WALL_LISTS    WR(0x08C870u)
#define W3D_RVA_SEC_WALL_COUNTS   WR(0x08D310u)
#define W3D_RVA_OTHER_SEC         WR(0x0F0A18u)
#define W3D_RVA_CUR_SEC           WR(0x0F0A28u)
#define W3D_RVA_OPEN_DOOR         WR(0x0F410Cu)
#define W3D_RVA_PORTAL_A          WR(0x0F4110u)
#define W3D_RVA_PORTAL_B          WR(0x0F4138u)
#define W3D_RVA_BEST_DOOR_WALL    WR(0x0F5F60u)
#define W3D_RVA_BEST_DOOR_DIST    WR(0x155718u)
#define W3D_RVA_DOOR_OPEN_DONE    WR(0x155CA0u)
#define W3D_RVA_DOOR_OPENING      WR(0x15AD04u)
#define W3D_RVA_NUM_VERTS         WR(0x163B08u)
#define W3D_RVA_NUM_WALLS         WR(0x163B30u)
#define W3D_RVA_IN_TERMINAL       WR(0x163BC0u)

#define W3D_RVA_DIST3D_FN         WR(0x010140u)
#define W3D_RVA_DOOR_SELECT_DETOUR WR(0x01ADFDu)
#define W3D_RVA_DOOR_SELECT_CONT   WR(0x01AE03u)
#define W3D_RVA_DOOR_CLOSE_CALL    WR(0x01AF85u)

#define W3D_SEC_STRIDE            0x2000u
#define W3D_MAX_SEC_ID            64
#define W3D_MAX_SEC_WALLS         1360

typedef float (__cdecl *FnDist3d)(const float *a, const float *b);

typedef struct {
    float j0x, j0y;
    float ux, uy;
    float nx, ny;
    float len;
    float t_min, t_max;
    float z_bot, z_top;
} DoorSlab;

static BOOL         g_hooked              = FALSE;
static uintptr_t    g_wbase               = 0;
static uintptr_t    g_door_select_cont_addr = 0;
static FnDist3d     real_dist3d           = NULL;

static BOOL         g_cached_valid        = FALSE;
static int          g_cached_door         = -1;
static const BYTE  *g_cached_walls        = NULL;
static int          g_cached_num_walls    = 0;
static DoorSlab     g_cached_slab;

static BOOL is_readable_ptr(const void *p, size_t size)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!p || size == 0)
        return FALSE;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))
        return FALSE;
    uintptr_t start = (uintptr_t)p;
    uintptr_t end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    return (start + size >= start) && (start + size <= end);
}

static BOOL is_door_unlocked(uintptr_t wbase, uint16_t wtype)
{
    if (wtype == 1u || wtype == 2u || wtype == 0x3Cu)
        return TRUE;
    if (wtype == 0x3Du)
        return (*(const volatile int *)(wbase + W3D_RVA_LOCK_3D) == 0);
    if (wtype == 0x3Eu)
        return (*(const volatile int *)(wbase + W3D_RVA_LOCK_3E) == 0);
    return FALSE;
}

static void get_vert_xy(const BYTE *verts, int vi, float *out_x, float *out_y)
{
    const float *v = (const float *)(verts + (size_t)vi * 0x20u);
    *out_x = v[0];
    *out_y = v[1];
}

static float dist2_xy(float ax, float ay, float bx, float by)
{
    float dx = ax - bx;
    float dy = ay - by;
    return dx * dx + dy * dy;
}

static BOOL build_door_slab(const BYTE *walls, const BYTE *verts,
                            int num_walls, int num_verts,
                            int wi, DoorSlab *out)
{
    if (!walls || !verts || wi < 0 || wi >= num_walls || !out)
        return FALSE;

    const BYTE *w = walls + (size_t)wi * 0x80u;
    if (w[0x20] != 0)
        return FALSE;

    int16_t v4 = *(const int16_t *)(w + 8);
    int16_t v5 = *(const int16_t *)(w + 10);
    int16_t v6 = *(const int16_t *)(w + 12);
    int16_t v7 = *(const int16_t *)(w + 14);
    if (v4 < 0 || v4 >= num_verts || v5 < 0 || v5 >= num_verts ||
        v6 < 0 || v6 >= num_verts || v7 < 0 || v7 >= num_verts)
        return FALSE;

    float j0x, j0y, j1x, j1y;
    get_vert_xy(verts, v4, &j0x, &j0y);
    get_vert_xy(verts, v5, &j1x, &j1y);

    /*
     * Двустворчатая дверь типа 2 хранит первую створку в wall[wi],
     * а вторую — в wall[wi+3] (тип 5), стыкующуюся с ней в одной вершине.
     * Объединяем оба отрезка в полный проём [J0, J1].
     */
    uint16_t wtype = *(const uint16_t *)(w + 0x24);
    if (wtype == 2u && wi + 3 < num_walls) {
        const BYTE *w3 = walls + (size_t)(wi + 3) * 0x80u;
        uint16_t t3 = *(const uint16_t *)(w3 + 0x24);
        int16_t v4b = *(const int16_t *)(w3 + 8);
        int16_t v5b = *(const int16_t *)(w3 + 10);
        if (t3 == 5u && w3[0x20] == 0 &&
            v4b >= 0 && v4b < num_verts && v5b >= 0 && v5b < num_verts) {
            float px, py, qx, qy;
            get_vert_xy(verts, v4b, &px, &py);
            get_vert_xy(verts, v5b, &qx, &qy);

            float seam2 = dist2_xy(j0x, j0y, px, py);
            float d2;
            d2 = dist2_xy(j0x, j0y, qx, qy); if (d2 < seam2) seam2 = d2;
            d2 = dist2_xy(j1x, j1y, px, py); if (d2 < seam2) seam2 = d2;
            d2 = dist2_xy(j1x, j1y, qx, qy); if (d2 < seam2) seam2 = d2;

            if (seam2 < 256.0f * 256.0f) {
                float pts_x[4] = { j0x, j1x, px, qx };
                float pts_y[4] = { j0y, j1y, py, qy };
                float best2 = dist2_xy(j0x, j0y, j1x, j1y);
                int best_a = 0, best_b = 1;
                for (int a = 0; a < 4; ++a) {
                    for (int b = a + 1; b < 4; ++b) {
                        float ab2 = dist2_xy(pts_x[a], pts_y[a], pts_x[b], pts_y[b]);
                        if (ab2 > best2) {
                            best2 = ab2;
                            best_a = a;
                            best_b = b;
                        }
                    }
                }
                j0x = pts_x[best_a];
                j0y = pts_y[best_a];
                j1x = pts_x[best_b];
                j1y = pts_y[best_b];
            }
        }
    }

    float ex = j1x - j0x;
    float ey = j1y - j0y;
    float len = sqrtf(ex * ex + ey * ey);
    if (len < 100.0f || len > 100000.0f)
        return FALSE;

    float ux = ex / len;
    float uy = ey / len;
    float nx = -uy;
    float ny = ux;

    float t_min = 0.0f;
    float t_max = 0.0f;
    if (wi + 1 < num_walls) {
        const BYTE *w1 = walls + (size_t)(wi + 1) * 0x80u;
        uint16_t t1 = *(const uint16_t *)(w1 + 0x24);
        int16_t v4_1 = *(const int16_t *)(w1 + 8);
        if (t1 == 5u && w1[0x20] == 0 && v4_1 >= 0 && v4_1 < num_verts) {
            float bx, by;
            get_vert_xy(verts, v4_1, &bx, &by);
            float t_back = (bx - j0x) * nx + (by - j0y) * ny;
            if (fabsf(t_back) <= 6000.0f) {
                if (t_back < t_min) t_min = t_back;
                if (t_back > t_max) t_max = t_back;
            }
        }
    }

    const float *p6 = (const float *)(verts + (size_t)v6 * 0x20u);
    const float *p7 = (const float *)(verts + (size_t)v7 * 0x20u);
    float z_bot = (p6[2] < p7[2]) ? p6[2] : p7[2];
    float z_top = (p6[2] > p7[2]) ? p6[2] : p7[2];

    out->j0x = j0x;
    out->j0y = j0y;
    out->ux = ux;
    out->uy = uy;
    out->nx = nx;
    out->ny = ny;
    out->len = len;
    out->t_min = t_min;
    out->t_max = t_max;
    out->z_bot = z_bot;
    out->z_top = z_top;
    return TRUE;
}

static float door_slab_dist(const DoorSlab *s, float px, float py, float pz)
{
    float dx = px - s->j0x;
    float dy = py - s->j0y;
    float along = dx * s->ux + dy * s->uy;
    float perp  = dx * s->nx + dy * s->ny;

    float ds = 0.0f;
    if (along < 0.0f)
        ds = -along;
    else if (along > s->len)
        ds = along - s->len;

    float dt = 0.0f;
    if (perp < s->t_min)
        dt = s->t_min - perp;
    else if (perp > s->t_max)
        dt = perp - s->t_max;

    float dz = 0.0f;
    if (pz < s->z_bot)
        dz = s->z_bot - pz;
    else if (pz > s->z_top)
        dz = pz - s->z_top;

    return sqrtf(ds * ds + dt * dt + dz * dz);
}

static void cache_slab_if_valid(const BYTE *walls, const BYTE *verts,
                                int num_walls, int num_verts, int door_idx)
{
    DoorSlab slab;
    if (build_door_slab(walls, verts, num_walls, num_verts, door_idx, &slab)) {
        g_cached_slab = slab;
        g_cached_door = door_idx;
        g_cached_walls = walls;
        g_cached_num_walls = num_walls;
        g_cached_valid = TRUE;
    }
}

static void __cdecl walk3d_door_select_best(void)
{
    uintptr_t wbase = g_wbase;
    if (!wbase)
        return;

    const BYTE *walls = *(const BYTE *const volatile *)(wbase + W3D_RVA_WALLS_PTR);
    const BYTE *verts = *(const BYTE *const volatile *)(wbase + W3D_RVA_VERTS_PTR);
    int num_walls = *(const volatile int *)(wbase + W3D_RVA_NUM_WALLS);
    int num_verts = *(const volatile int *)(wbase + W3D_RVA_NUM_VERTS);

    int forced = *(const volatile int *)(wbase + W3D_RVA_FORCED_DOOR);
    if (forced >= 0) {
        if (num_walls > 0 && num_verts > 0 &&
            is_readable_ptr(walls, (size_t)num_walls * 0x80u) &&
            is_readable_ptr(verts, (size_t)num_verts * 0x20u)) {
            cache_slab_if_valid(walls, verts, num_walls, num_verts, forced);
        }
        return;
    }

    if (*(const volatile int *)(wbase + W3D_RVA_IN_TERMINAL) != 0 ||
        *(const volatile int *)(wbase + W3D_RVA_DOOR_CLOSING) != 0 ||
        *(const volatile int *)(wbase + W3D_RVA_DOOR_OPENING) != 0 ||
        *(const volatile int *)(wbase + W3D_RVA_DOOR_OPEN_DONE) != -1) {
        return;
    }

    if (num_walls <= 0 || num_verts <= 0 ||
        !is_readable_ptr(walls, (size_t)num_walls * 0x80u) ||
        !is_readable_ptr(verts, (size_t)num_verts * 0x20u)) {
        return;
    }

    int orig_best_w = *(const volatile int *)(wbase + W3D_RVA_BEST_DOOR_WALL);
    float orig_best_d = *(const volatile float *)(wbase + W3D_RVA_BEST_DOOR_DIST);

    int best_w = -1;
    float best_d = 1000000.0f;
    if (orig_best_w >= 0 && orig_best_w < num_walls) {
        const BYTE *ow = walls + (size_t)orig_best_w * 0x80u;
        uint16_t otype = *(const uint16_t *)(ow + 0x24);
        if (ow[0x20] != 0 && is_door_unlocked(wbase, otype)) {
            best_w = orig_best_w;
            best_d = orig_best_d;
        }
    }

    const volatile float *ppos = (const volatile float *)(wbase + W3D_RVA_PLAYER_POS);
    float px = ppos[0];
    float py = ppos[1];
    float pz = ppos[2];
    int foot_z = *(const volatile int *)(wbase + W3D_RVA_PLAYER_FOOT_Z);
    float head_z = *(const volatile float *)(wbase + W3D_RVA_PLAYER_HEAD_Z);
    int player_height = *(const volatile int *)(wbase + W3D_RVA_PLAYER_HEIGHT);
    float min_top_rel = (float)(player_height / 3);

    int secs[2];
    secs[0] = *(const volatile int *)(wbase + W3D_RVA_CUR_SEC);
    secs[1] = *(const volatile int *)(wbase + W3D_RVA_OTHER_SEC);

    DoorSlab best_slab;
    BOOL best_has_slab = FALSE;
    memset(&best_slab, 0, sizeof(best_slab));

    for (int s_idx = 0; s_idx < 2; ++s_idx) {
        int sec = secs[s_idx];
        if (sec < 0 || sec >= W3D_MAX_SEC_ID)
            continue;
        if (s_idx == 1 && sec == secs[0])
            continue;

        int cnt = *(const volatile int16_t *)(wbase + W3D_RVA_SEC_WALL_COUNTS + (size_t)sec * W3D_SEC_STRIDE);
        if (cnt <= 0 || cnt > W3D_MAX_SEC_WALLS)
            continue;

        const int16_t *wlist = (const int16_t *)(wbase + W3D_RVA_SEC_WALL_LISTS + (size_t)sec * W3D_SEC_STRIDE);
        for (int k = 0; k < cnt; ++k) {
            int wi = wlist[k];
            if (wi < 0 || wi >= num_walls)
                continue;

            const BYTE *w = walls + (size_t)wi * 0x80u;
            uint16_t wtype = *(const uint16_t *)(w + 0x24);
            if (!is_door_unlocked(wbase, wtype))
                continue;

            DoorSlab slab;
            if (!build_door_slab(walls, verts, num_walls, num_verts, wi, &slab))
                continue;

            /* Точная высотная проверка этажа из 0x1001B584..0x1001B5D6. */
            if (!((slab.z_top - (float)foot_z) > min_top_rel && slab.z_bot <= head_z))
                continue;

            float d = door_slab_dist(&slab, px, py, pz);
            if (d < best_d) {
                best_d = d;
                best_w = wi;
                best_slab = slab;
                best_has_slab = TRUE;
            }
        }
    }

    *(volatile int *)(wbase + W3D_RVA_BEST_DOOR_WALL) = best_w;
    *(volatile float *)(wbase + W3D_RVA_BEST_DOOR_DIST) = best_d;

    if (best_has_slab && best_w >= 0 && best_w < num_walls) {
        BYTE *bw = (BYTE *)(walls + (size_t)best_w * 0x80u);
        *(volatile float *)(bw + 0x58) = best_d;
        g_cached_slab = best_slab;
        g_cached_door = best_w;
        g_cached_walls = walls;
        g_cached_num_walls = num_walls;
        g_cached_valid = TRUE;
    }
}

static uintptr_t g_best_door_wall_addr = 0;

static __declspec(naked) void bridge_door_select(void)
{
    __asm {
        pushad
        pushfd
        call walk3d_door_select_best
        popfd
        popad
        mov esi, dword ptr [g_best_door_wall_addr]
        mov esi, dword ptr [esi]
        jmp dword ptr [g_door_select_cont_addr]
    }
}

static float __cdecl hook_open_door_dist(const float *door_center, const float *player_pos)
{
    uintptr_t wbase = g_wbase;
    if (wbase && player_pos) {
        int open_d = *(const volatile int *)(wbase + W3D_RVA_OPEN_DOOR);
        const BYTE *walls = *(const BYTE *const volatile *)(wbase + W3D_RVA_WALLS_PTR);
        int num_walls = *(const volatile int *)(wbase + W3D_RVA_NUM_WALLS);

        if (g_cached_valid && g_cached_door == open_d &&
            g_cached_walls == walls && g_cached_num_walls == num_walls) {
            return door_slab_dist(&g_cached_slab, player_pos[0], player_pos[1], player_pos[2]);
        }

        /* Резервный расчёт по портальному отрезку 100F4110..100F4138, если дверь была открыта при входе в зону. */
        const volatile float *pa = (const volatile float *)(wbase + W3D_RVA_PORTAL_A);
        const volatile float *pb = (const volatile float *)(wbase + W3D_RVA_PORTAL_B);
        float ax = pa[0], ay = pa[1], az = pa[2];
        float bx = pb[0], by = pb[1], bz = pb[2];
        float ex = bx - ax;
        float ey = by - ay;
        float len = sqrtf(ex * ex + ey * ey);
        BOOL portal_matches_center = TRUE;
        if (door_center) {
            float mx = 0.5f * (ax + bx);
            float my = 0.5f * (ay + by);
            portal_matches_center = (dist2_xy(mx, my, door_center[0], door_center[1]) <= 30000.0f * 30000.0f);
        }
        if (len >= 100.0f && len <= 100000.0f && portal_matches_center) {
            float ux = ex / len;
            float uy = ey / len;
            float nx = -uy;
            float ny = ux;
            float dx = player_pos[0] - ax;
            float dy = player_pos[1] - ay;
            float along = dx * ux + dy * uy;
            float perp = fabsf(dx * nx + dy * ny) - 1120.0f;
            if (perp < 0.0f)
                perp = 0.0f;

            float ds = 0.0f;
            if (along < 0.0f)
                ds = -along;
            else if (along > len)
                ds = along - len;

            float zmin = (az < bz) ? az : bz;
            float zmax = (az > bz) ? az : bz;
            float dz = 0.0f;
            if (player_pos[2] < zmin)
                dz = zmin - player_pos[2];
            else if (player_pos[2] > zmax)
                dz = player_pos[2] - zmax;

            return sqrtf(ds * ds + perp * perp + dz * dz);
        }
    }

    if (real_dist3d)
        return real_dist3d(door_center, player_pos);
    return 0.0f;
}

void walk3d_door_fix_init(void)
{
    g_cached_valid = FALSE;
    g_cached_door = -1;
    g_cached_walls = NULL;
    g_cached_num_walls = 0;

    uintptr_t wbase = (uintptr_t)GetModuleHandleA("walk3d.dll");
    if (!wbase)
        return;

    if (g_hooked && g_wbase == wbase)
        return;

    BYTE *p_sel = (BYTE *)(wbase + W3D_RVA_DOOR_SELECT_DETOUR);
    BYTE *p_cls = (BYTE *)(wbase + W3D_RVA_DOOR_CLOSE_CALL);
    if (!is_readable_ptr(p_sel, 6) || !is_readable_ptr(p_cls, 5))
        return;

    /* Проверка сигнатур перед установкой патчей: mov esi, [wbase+0xF5F60] и call 0x10010140. */
    if (p_sel[0] != 0x8Bu || p_sel[1] != 0x35u)
        return;
    uint32_t sel_target = 0;
    memcpy(&sel_target, p_sel + 2, sizeof(sel_target));
    if (sel_target != (uint32_t)(wbase + W3D_RVA_BEST_DOOR_WALL))
        return;

    if (!game_verify_e8_call(p_cls, wbase + W3D_RVA_DIST3D_FN))
        return;

    g_wbase = wbase;
    g_best_door_wall_addr = wbase + W3D_RVA_BEST_DOOR_WALL;
    g_door_select_cont_addr = wbase + W3D_RVA_DOOR_SELECT_CONT;
    real_dist3d = (FnDist3d)(wbase + W3D_RVA_DIST3D_FN);

    DWORD old_prot = 0;
    if (VirtualProtect(p_sel, 6, PAGE_EXECUTE_READWRITE, &old_prot)) {
        int32_t rel = (int32_t)((uintptr_t)bridge_door_select - ((uintptr_t)p_sel + 5u));
        p_sel[0] = 0xE9u;
        memcpy(p_sel + 1, &rel, sizeof(rel));
        p_sel[5] = 0x90u;
        VirtualProtect(p_sel, 6, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p_sel, 6);
    }

    if (VirtualProtect(p_cls, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
        int32_t rel = (int32_t)((uintptr_t)hook_open_door_dist - ((uintptr_t)p_cls + 5u));
        p_cls[0] = 0xE8u;
        memcpy(p_cls + 1, &rel, sizeof(rel));
        VirtualProtect(p_cls, 5, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p_cls, 5);
    }

    g_hooked = TRUE;
}
