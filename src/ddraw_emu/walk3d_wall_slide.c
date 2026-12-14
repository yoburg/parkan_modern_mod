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
#include "game_ver.h"

typedef int  (__cdecl *FnWalkMove)(void);
typedef void (__cdecl *FnCheckWalls)(void);

typedef struct {
    float x0, y0, x1, y1;
    float ftx, fty;
    float fnx, fny;
    float signed_d;
    float u;
    BOOL  is_vertical;
    BOOL  has_corner;
    float ctx, cty;
    float cnx, cny;
} WallGeom;

static BOOL         g_hooked = FALSE;
static uintptr_t    g_wbase = 0;
static FnWalkMove   real_move_pass1 = NULL;
static FnWalkMove   real_move_pass2 = NULL;
static FnCheckWalls real_check_walls = NULL;

static float        g_move_dx = 0.0f;
static float        g_move_dy = 0.0f;
static float        g_slide_x = 0.0f;
static float        g_slide_y = 0.0f;
static BOOL         g_slide_active = FALSE;

static BOOL         g_prev_slide_valid = FALSE;
static float        g_prev_mx = 0.0f;
static float        g_prev_my = 0.0f;
static float        g_prev_dx = 0.0f;
static float        g_prev_dy = 0.0f;
static int          g_no_hit_frames = 0;
static BOOL         g_hit_this_frame = FALSE;

static BOOL reverses_prev_slide(float dx, float dy)
{
    if (!g_prev_slide_valid)
        return FALSE;

    float len2 = dx * dx + dy * dy;
    float plen2 = g_prev_dx * g_prev_dx + g_prev_dy * g_prev_dy;
    if (len2 <= 1e-4f || plen2 <= 1e-4f)
        return FALSE;

    float dot = dx * g_prev_dx + dy * g_prev_dy;
    return (dot < -0.15f * sqrtf(len2 * plen2));
}

static void record_slide_result(float px, float py, float sx, float sy)
{
    float dx = sx - px;
    float dy = sy - py;
    g_hit_this_frame = TRUE;
    g_no_hit_frames = 0;
    if (dx * dx + dy * dy > 400.0f) {
        g_prev_slide_valid = TRUE;
        g_prev_mx = g_move_dx;
        g_prev_my = g_move_dy;
        g_prev_dx = dx;
        g_prev_dy = dy;
    }
}

static int __cdecl hook_move_pass1(void)
{
    volatile float *p_px = (volatile float *)(g_wbase + WR(0x8C828u));
    volatile float *p_py = (volatile float *)(g_wbase + WR(0x8C82Cu));
    volatile float *p_ox = (volatile float *)(g_wbase + WR(0x7910Cu));
    volatile float *p_oy = (volatile float *)(g_wbase + WR(0x79110u));

    if (!g_hit_this_frame) {
        ++g_no_hit_frames;
        if (g_no_hit_frames >= 3)
            g_prev_slide_valid = FALSE;
    } else {
        g_no_hit_frames = 0;
    }
    g_hit_this_frame = FALSE;

    float px = *p_px;
    float py = *p_py;
    *p_ox = px;
    *p_oy = py;

    g_slide_active = FALSE;
    g_slide_x = px;
    g_slide_y = py;

    int ret = real_move_pass1();

    /*
     * В оригинальном WALK3D (0x100197D1..0x10019902) при активном стрейфе влево/вправо
     * происходит ранний ret, полностью блокирующий обработку Вперёд/Назад (10163B54/10163B58).
     * Если одновременно зажаты стрейф и Вперёд/Назад — объединяем векторы и нормируем на speed.
     */
    {
        volatile BYTE *p_left      = (volatile BYTE *)(g_wbase + WR(0x163B4Cu));
        volatile BYTE *p_right     = (volatile BYTE *)(g_wbase + WR(0x163B50u));
        volatile BYTE *p_fwd       = (volatile BYTE *)(g_wbase + WR(0x163B54u));
        volatile BYTE *p_bwd       = (volatile BYTE *)(g_wbase + WR(0x163B58u));
        volatile BYTE *p_stop_l    = (volatile BYTE *)(g_wbase + WR(0x163B5Cu));
        volatile BYTE *p_stop_r    = (volatile BYTE *)(g_wbase + WR(0x163B60u));
        volatile BYTE *p_stop_fwd  = (volatile BYTE *)(g_wbase + WR(0x163B64u));
        volatile BYTE *p_stop_bwd  = (volatile BYTE *)(g_wbase + WR(0x163B68u));
        int strafe_mode = *(const volatile int *)(g_wbase + WR(0x163B40u));
        int force_left  = *(const volatile int *)(g_wbase + WR(0x154CFCu));

        BOOL did_strafe_l = ((*p_left != 0 && strafe_mode != 0 && *p_stop_l == 0) || force_left != 0);
        BOOL did_strafe_r = (!did_strafe_l && *p_right != 0 && strafe_mode != 0 && *p_stop_r == 0);
        if (did_strafe_l || did_strafe_r) {
            if (*p_fwd != 0 && *p_stop_fwd != 0) {
                *p_fwd = 0;
                *p_stop_fwd = 0;
            }
            if (*p_bwd != 0 && *p_stop_bwd != 0) {
                *p_bwd = 0;
                *p_stop_bwd = 0;
            }
            int fwd_dir = (*p_fwd != 0 ? 1 : 0) - (*p_bwd != 0 ? 1 : 0);
            if (fwd_dir != 0) {
                float sx = *p_px - px;
                float sy = *p_py - py;
                float slen = sqrtf(sx * sx + sy * sy);
                if (slen > 1e-4f) {
                    float cos_yaw = *(const volatile float *)(g_wbase + WR(0x11F81Cu));
                    float sin_yaw = *(const volatile float *)(g_wbase + WR(0x11F8F0u));
                    float fx = (float)fwd_dir * cos_yaw * slen;
                    float fy = (float)fwd_dir * sin_yaw * slen;
                    float cx = sx + fx;
                    float cy = sy + fy;
                    float clen = sqrtf(cx * cx + cy * cy);
                    if (clen > 1e-4f) {
                        float k = slen / clen;
                        *p_px = px + cx * k;
                        *p_py = py + cy * k;
                        *p_ox = px;
                        *p_oy = py;
                    }
                }
            }
        }
    }

    g_move_dx = *p_px - px;
    g_move_dy = *p_py - py;

    if (g_prev_slide_valid) {
        float mlen2 = g_move_dx * g_move_dx + g_move_dy * g_move_dy;
        float pmlen2 = g_prev_mx * g_prev_mx + g_prev_my * g_prev_my;
        if (mlen2 <= 1e-2f || pmlen2 <= 1e-2f ||
            (g_move_dx * g_prev_mx + g_move_dy * g_prev_my) < 0.95f * sqrtf(mlen2 * pmlen2)) {
            g_prev_slide_valid = FALSE;
        }
    }
    return ret;
}

static BOOL probe_pos(float cx, float cy, float radius, float *out_dist, int *out_wall)
{
    volatile float *p_px = (volatile float *)(g_wbase + WR(0x8C828u));
    volatile float *p_py = (volatile float *)(g_wbase + WR(0x8C82Cu));
    volatile float *p_dist = (volatile float *)(g_wbase + WR(0x11F868u));
    volatile int   *p_wall = (volatile int *)(g_wbase + WR(0xF5F58u));
    int cur_sec = *(const volatile int *)(g_wbase + WR(0xF0A28u));

    if (cur_sec < 0 || !real_check_walls) {
        if (out_dist) *out_dist = 0.0f;
        if (out_wall) *out_wall = -1;
        return FALSE;
    }

    float saved_px = *p_px;
    float saved_py = *p_py;
    float saved_dist = *p_dist;
    int saved_wall = *p_wall;

    *p_px = cx;
    *p_py = cy;
    *p_wall = -1;
    real_check_walls();

    float d = *p_dist;
    int w = *p_wall;

    *p_px = saved_px;
    *p_py = saved_py;
    *p_dist = saved_dist;
    *p_wall = saved_wall;

    if (out_dist) *out_dist = d;
    if (out_wall) *out_wall = w;
    return (d >= radius);
}

static BOOL get_wall_geom(const BYTE *walls, const BYTE *verts, int wall_idx,
                          float px, float py, WallGeom *out)
{
    if (wall_idx < 0 || !walls || !verts)
        return FALSE;

    const BYTE *w = walls + (size_t)wall_idx * 0x80u;
    int16_t v0 = *(const int16_t *)(w + 8);
    int16_t v1 = *(const int16_t *)(w + 10);
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
    float ex = 0.0f, ey = 0.0f, len2 = 0.0f;

    if (v0 >= 0 && v1 >= 0) {
        const float *p0 = (const float *)(verts + (size_t)v0 * 32u);
        const float *p1 = (const float *)(verts + (size_t)v1 * 32u);
        x0 = p0[0]; y0 = p0[1];
        x1 = p1[0]; y1 = p1[1];
        ex = x1 - x0; ey = y1 - y0;
        len2 = ex * ex + ey * ey;
    }

    /* Откат к рёбрам полигона (w+0..w+6), если сегмент в w+8..w+10 вырожден в XY. */
    if (len2 < 1e-4f) {
        for (int i = 0; i < 4; ++i) {
            int16_t a = *(const int16_t *)(w + (size_t)i * 2u);
            int16_t b = *(const int16_t *)(w + (size_t)((i + 1) & 3) * 2u);
            if (a < 0 || b < 0)
                continue;
            const float *pa = (const float *)(verts + (size_t)a * 32u);
            const float *pb = (const float *)(verts + (size_t)b * 32u);
            float dx = pb[0] - pa[0];
            float dy = pb[1] - pa[1];
            float d2 = dx * dx + dy * dy;
            if (d2 > len2) {
                x0 = pa[0]; y0 = pa[1];
                x1 = pb[0]; y1 = pb[1];
                ex = dx; ey = dy;
                len2 = d2;
            }
        }
        if (len2 < 1e-4f)
            return FALSE;
    }

    float inv_len = 1.0f / sqrtf(len2);
    float ftx = ex * inv_len;
    float fty = ey * inv_len;
    float fnx = -fty;
    float fny = ftx;
    float signed_d = (px - x0) * fnx + (py - y0) * fny;
    if (signed_d < 0.0f || (fabsf(signed_d) < 1e-2f && (g_move_dx * fnx + g_move_dy * fny) > 0.0f)) {
        fnx = -fnx;
        fny = -fny;
        signed_d = -signed_d;
    }

    out->x0 = x0;
    out->y0 = y0;
    out->x1 = x1;
    out->y1 = y1;
    out->ftx = ftx;
    out->fty = fty;
    out->fnx = fnx;
    out->fny = fny;
    out->signed_d = signed_d;
    out->u = ((px - x0) * ex + (py - y0) * ey) / len2;

    float wnz = *(const float *)(w + 0x18);
    out->is_vertical = (w[0x20] == 0) || (fabsf(wnz) < 0.05f);

    out->has_corner = FALSE;
    out->ctx = 0.0f;
    out->cty = 0.0f;
    out->cnx = 0.0f;
    out->cny = 0.0f;
    if (out->u <= 0.0f || out->u >= 1.0f) {
        float cx = (out->u <= 0.0f) ? x0 : x1;
        float cy = (out->u <= 0.0f) ? y0 : y1;
        float rx = px - cx;
        float ry = py - cy;
        float rlen2 = rx * rx + ry * ry;
        if (rlen2 >= 1e-4f) {
            float inv_r = 1.0f / sqrtf(rlen2);
            out->cnx = rx * inv_r;
            out->cny = ry * inv_r;
            out->ctx = -out->cny;
            out->cty = out->cnx;
            out->has_corner = TRUE;
        }
    }
    return TRUE;
}

static void add_unique_wall(int *list, int *count, int cap, int wall_idx)
{
    if (wall_idx < 0 || *count >= cap)
        return;
    for (int i = 0; i < *count; ++i) {
        if (list[i] == wall_idx)
            return;
    }
    list[(*count)++] = wall_idx;
}

static BOOL solve_phase1_face_slide(const BYTE *walls, const BYTE *verts,
                                    float px, float py, float radius, float move_len,
                                    int *hit_walls, int *num_hit,
                                    float *out_x, float *out_y)
{
    BOOL found = FALSE;
    float best_x = px, best_y = py, best_score = 0.0f;

    for (int iter = 0; iter < 4 && iter < *num_hit; ++iter) {
        WallGeom g;
        if (!get_wall_geom(walls, verts, hit_walls[iter], px, py, &g))
            continue;

        float d_n = g_move_dx * g.fnx + g_move_dy * g.fny;
        float d_t = g_move_dx * g.ftx + g_move_dy * g.fty;
        if (fabsf(d_t) <= 0.05f * move_len)
            continue;

        float tx_pos = px + g.ftx * d_t;
        float ty_pos = py + g.fty * d_t;
        float pd = 0.0f;
        int pw = -1;

        if (probe_pos(tx_pos, ty_pos, radius, &pd, &pw)) {
            float cand_x = tx_pos;
            float cand_y = ty_pos;

            if (d_n < 0.0f && g.is_vertical && g.u > 0.0f && g.u < 1.0f) {
                float gap = g.signed_d - (radius + 4.0f);
                if (gap > 0.0f) {
                    float max_ci = (-d_n < gap) ? -d_n : gap;
                    float cx_full = tx_pos - g.fnx * max_ci;
                    float cy_full = ty_pos - g.fny * max_ci;
                    if (probe_pos(cx_full, cy_full, radius, NULL, NULL)) {
                        cand_x = cx_full;
                        cand_y = cy_full;
                    } else {
                        /* Для диагональных перил AABB шире radius: ищем безопасное сближение. */
                        float lo = 0.0f, hi = max_ci;
                        for (int k = 0; k < 8; ++k) {
                            float mid = 0.5f * (lo + hi);
                            if (probe_pos(tx_pos - g.fnx * mid, ty_pos - g.fny * mid, radius, NULL, NULL))
                                lo = mid;
                            else
                                hi = mid;
                        }
                        float safe_ci = (lo > 4.0f) ? (lo - 4.0f) : 0.0f;
                        float cx_safe = tx_pos - g.fnx * safe_ci;
                        float cy_safe = ty_pos - g.fny * safe_ci;
                        if (safe_ci > 0.0f && probe_pos(cx_safe, cy_safe, radius, NULL, NULL)) {
                            cand_x = cx_safe;
                            cand_y = cy_safe;
                        }
                    }
                }
            }

            float sc = (cand_x - px) * g_move_dx + (cand_y - py) * g_move_dy;
            if (!found || sc > best_score) {
                best_x = cand_x;
                best_y = cand_y;
                best_score = sc;
                found = TRUE;
            }
            if (iter == 0 && g.u > 0.0f && g.u < 1.0f)
                break;
        } else {
            add_unique_wall(hit_walls, num_hit, 8, pw);
        }
    }

    if (found) {
        *out_x = best_x;
        *out_y = best_y;
    }
    return found;
}

static int preload_wall_geoms(const BYTE *walls, const BYTE *verts,
                              const int *hit_walls, int num_hit,
                              float px, float py,
                              WallGeom *geoms, BOOL *valid)
{
    int n = (num_hit < 8) ? num_hit : 8;
    for (int i = 0; i < n; ++i)
        valid[i] = get_wall_geom(walls, verts, hit_walls[i], px, py, &geoms[i]);
    return n;
}

static BOOL has_concave_wedge(const BYTE *walls, const BYTE *verts,
                              float px, float py, float move_len,
                              const int *hit_walls, int num_hit)
{
    if (num_hit < 2)
        return FALSE;

    WallGeom geoms[8];
    BOOL valid[8];
    int n = preload_wall_geoms(walls, verts, hit_walls, num_hit, px, py, geoms, valid);

    for (int i = 0; i < n; ++i) {
        if (!valid[i])
            continue;
        const WallGeom *a = &geoms[i];
        for (int j = i + 1; j < n; ++j) {
            if (!valid[j])
                continue;
            const WallGeom *b = &geoms[j];

            float det = a->fnx * b->fny - a->fny * b->fnx;
            if (fabsf(det) <= 0.15f)
                continue;

            float alpha = (-g_move_dx * b->fny + g_move_dy * b->fnx) / det;
            float beta = (-a->fnx * g_move_dy + a->fny * g_move_dx) / det;
            if (alpha <= 0.05f * move_len || beta <= 0.05f * move_len)
                continue;

            float eb0 = (b->x0 - a->x0) * a->fnx + (b->y0 - a->y0) * a->fny;
            float eb1 = (b->x1 - a->x0) * a->fnx + (b->y1 - a->y0) * a->fny;
            float ext_b = (eb0 > eb1) ? eb0 : eb1;
            if (ext_b <= 100.0f)
                continue;

            float ea0 = (a->x0 - b->x0) * b->fnx + (a->y0 - b->y0) * b->fny;
            float ea1 = (a->x1 - b->x0) * b->fnx + (a->y1 - b->y0) * b->fny;
            float ext_a = (ea0 > ea1) ? ea0 : ea1;
            if (ext_a <= 100.0f)
                continue;

            /* Координаты пересечения относительно P снижают ошибку округления float. */
            float da = (a->x0 - px) * a->fnx + (a->y0 - py) * a->fny;
            float db = (b->x0 - px) * b->fnx + (b->y0 - py) * b->fny;
            float dix = (da * b->fny - a->fny * db) / det;
            float diy = (a->fnx * db - da * b->fnx) / det;

            float tax = a->ftx, tay = a->fty;
            if (tax * b->fnx + tay * b->fny < 0.0f) {
                tax = -tax;
                tay = -tay;
            }
            float sa = -dix * tax - diy * tay;
            float la0 = (a->x0 - px - dix) * tax + (a->y0 - py - diy) * tay;
            float la1 = (a->x1 - px - dix) * tax + (a->y1 - py - diy) * tay;
            float la = (la0 > la1) ? la0 : la1;
            if (la < sa - 500.0f)
                continue;

            float tbx = b->ftx, tby = b->fty;
            if (tbx * a->fnx + tby * a->fny < 0.0f) {
                tbx = -tbx;
                tby = -tby;
            }
            float sb = -dix * tbx - diy * tby;
            float lb0 = (b->x0 - px - dix) * tbx + (b->y0 - py - diy) * tby;
            float lb1 = (b->x1 - px - dix) * tbx + (b->y1 - py - diy) * tby;
            float lb = (lb0 > lb1) ? lb0 : lb1;
            if (lb < sb - 500.0f)
                continue;

            return TRUE;
        }
    }
    return FALSE;
}

static BOOL solve_phase2a_deflected_slide(const BYTE *walls, const BYTE *verts,
                                          float px, float py, float radius, float move_len,
                                          const int *hit_walls, int num_hit,
                                          float *out_x, float *out_y)
{
    BOOL found = FALSE;
    float best_x = px, best_y = py;
    float best_proj = 0.0f;
    float best_push = 0.0f;

    WallGeom geoms[8];
    BOOL valid[8];
    int n = preload_wall_geoms(walls, verts, hit_walls, num_hit, px, py, geoms, valid);

    for (int i = 0; i < n; ++i) {
        if (!valid[i])
            continue;
        const WallGeom *g = &geoms[i];

        BOOL all_coplanar = TRUE;
        for (int j = 0; j < n; ++j) {
            if (j != i && valid[j]) {
                float ndot = g->fnx * geoms[j].fnx + g->fny * geoms[j].fny;
                if (ndot <= 0.90f) {
                    all_coplanar = FALSE;
                    break;
                }
            }
        }

        float d_n = g_move_dx * g->fnx + g_move_dy * g->fny;
        float d_t = g_move_dx * g->ftx + g_move_dy * g->fty;
        if (d_n >= 0.0f || fabsf(d_t) <= 0.05f * move_len || g->signed_d >= radius * 1.10f)
            continue;

        float sdx = g->ftx * d_t;
        float sdy = g->fty * d_t;
        float max_push = (move_len < radius * 0.45f) ? move_len : (radius * 0.45f);
        if (!probe_pos(px + sdx + g->fnx * max_push, py + sdy + g->fny * max_push, radius, NULL, NULL))
            continue;

        float lo = 0.0f, hi = max_push;
        for (int k = 0; k < 8; ++k) {
            float mid = 0.5f * (lo + hi);
            if (probe_pos(px + sdx + g->fnx * mid, py + sdy + g->fny * mid, radius, NULL, NULL))
                hi = mid;
            else
                lo = mid;
        }

        float used_push = hi;
        float padded = (hi + 4.0f < max_push) ? (hi + 4.0f) : hi;
        if (padded > hi && probe_pos(px + sdx + g->fnx * padded, py + sdy + g->fny * padded, radius, NULL, NULL))
            used_push = padded;

        float cand_dx = sdx + g->fnx * used_push;
        float cand_dy = sdy + g->fny * used_push;
        float proj_m = cand_dx * g_move_dx + cand_dy * g_move_dy;
        if (!all_coplanar && proj_m <= 0.25f * d_t * d_t)
            continue;
        if (reverses_prev_slide(cand_dx, cand_dy))
            continue;

        if (!found || proj_m > best_proj + 1e-2f ||
            (fabsf(proj_m - best_proj) <= 1e-2f && used_push < best_push)) {
            best_x = px + cand_dx;
            best_y = py + cand_dy;
            best_proj = proj_m;
            best_push = used_push;
            found = TRUE;
        }
    }

    if (found) {
        *out_x = best_x;
        *out_y = best_y;
    }
    return found;
}

static BOOL solve_phase2b_corner_slide(const BYTE *walls, const BYTE *verts,
                                       float px, float py, float radius, float move_len,
                                       const int *hit_walls, int num_hit,
                                       float *out_x, float *out_y)
{
    BOOL found = FALSE;
    float best_x = px, best_y = py, best_score = 0.0f;

    for (int i = 0; i < num_hit; ++i) {
        WallGeom g;
        if (!get_wall_geom(walls, verts, hit_walls[i], px, py, &g) || !g.has_corner)
            continue;

        float cd_t = g_move_dx * g.ctx + g_move_dy * g.cty;
        if (fabsf(cd_t) <= 0.05f * move_len)
            continue;

        float cdx = g.ctx * cd_t;
        float cdy = g.cty * cd_t;
        if (reverses_prev_slide(cdx, cdy))
            continue;

        float cx_pos = px + cdx;
        float cy_pos = py + cdy;
        if (probe_pos(cx_pos, cy_pos, radius, NULL, NULL)) {
            float sc = cd_t * cd_t;
            if (!found || sc > best_score) {
                best_x = cx_pos;
                best_y = cy_pos;
                best_score = sc;
                found = TRUE;
            }
        }
    }

    if (found) {
        *out_x = best_x;
        *out_y = best_y;
    }
    return found;
}

static BOOL solve_phase3a_angular_fan(float px, float py, float radius,
                                      BOOL has_geom0, const WallGeom *geom0, float wall0_dt,
                                      float move_len, float *out_x, float *out_y)
{
    static const struct { float c; float s; } fan[5] = {
        { 0.965925826f, 0.258819045f }, /* 15 deg */
        { 0.866025404f, 0.500000000f }, /* 30 deg */
        { 0.707106781f, 0.707106781f }, /* 45 deg */
        { 0.500000000f, 0.866025404f }, /* 60 deg */
        { 0.258819045f, 0.965925826f }  /* 75 deg */
    };

    for (int i = 0; i < 5; ++i) {
        float c = fan[i].c;
        float s = fan[i].s;
        float dx_p = c * (g_move_dx * c - g_move_dy * s);
        float dy_p = c * (g_move_dx * s + g_move_dy * c);
        float dx_m = c * (g_move_dx * c + g_move_dy * s);
        float dy_m = c * (-g_move_dx * s + g_move_dy * c);

        BOOL ok_p = !reverses_prev_slide(dx_p, dy_p) &&
                    probe_pos(px + dx_p, py + dy_p, radius, NULL, NULL);
        BOOL ok_m = !reverses_prev_slide(dx_m, dy_m) &&
                    probe_pos(px + dx_m, py + dy_m, radius, NULL, NULL);
        if (ok_p && !ok_m) {
            *out_x = px + dx_p;
            *out_y = py + dy_p;
            return TRUE;
        }
        if (ok_m && !ok_p) {
            *out_x = px + dx_m;
            *out_y = py + dy_m;
            return TRUE;
        }
        if (ok_p && ok_m) {
            if (has_geom0 && fabsf(wall0_dt) > 0.05f * move_len) {
                float dot_p = (dx_p * geom0->ftx + dy_p * geom0->fty) * wall0_dt;
                float dot_m = (dx_m * geom0->ftx + dy_m * geom0->fty) * wall0_dt;
                if (dot_p >= dot_m) {
                    *out_x = px + dx_p;
                    *out_y = py + dy_p;
                } else {
                    *out_x = px + dx_m;
                    *out_y = py + dy_m;
                }
                return TRUE;
            }
            /* Симметричный выбор при отсутствии выделенной касательной нарушил бы симметрию. */
            break;
        }
    }
    return FALSE;
}

static void solve_phase3b_fractional_step(float px, float py, float radius,
                                        BOOL head_on, BOOL has_geom0,
                                        const WallGeom *geom0, float wall0_dt,
                                        float move_len, float *out_x, float *out_y)
{
    BOOL sliding_tangent = (!head_on && has_geom0 && fabsf(wall0_dt) > 0.05f * move_len);
    float vx, vy;
    if (sliding_tangent) {
        vx = geom0->ftx * wall0_dt;
        vy = geom0->fty * wall0_dt;
        if (reverses_prev_slide(vx, vy))
            sliding_tangent = FALSE;
    }
    if (!sliding_tangent) {
        vx = g_move_dx;
        vy = g_move_dy;
    }

    float vlen = sqrtf(vx * vx + vy * vy);
    if (vlen <= 8.0f)
        return;

    float max_alpha = 1.0f;
    if (!sliding_tangent && has_geom0 && geom0->is_vertical &&
        geom0->u > 0.0f && geom0->u < 1.0f) {
        float d_n = vx * geom0->fnx + vy * geom0->fny;
        if (d_n < -1e-4f) {
            float gap = geom0->signed_d - (radius + 4.0f);
            if (gap <= 0.0f)
                return;
            float a_gap = gap / (-d_n);
            if (a_gap < max_alpha)
                max_alpha = a_gap;
        }
    }

    if (max_alpha < 1.0f) {
        float fx = px + vx * max_alpha;
        float fy = py + vy * max_alpha;
        if (probe_pos(fx, fy, radius, NULL, NULL)) {
            *out_x = fx;
            *out_y = fy;
            return;
        }
    }

    float lo = 0.0f, hi = max_alpha;
    for (int k = 0; k < 8; ++k) {
        float mid = 0.5f * (lo + hi);
        if (probe_pos(px + vx * mid, py + vy * mid, radius, NULL, NULL))
            lo = mid;
        else
            hi = mid;
    }

    float dist_keep = lo * vlen - 4.0f;
    if (dist_keep > 1.0f) {
        float s = dist_keep / vlen;
        float fx = px + vx * s;
        float fy = py + vy * s;
        if (probe_pos(fx, fy, radius, NULL, NULL)) {
            *out_x = fx;
            *out_y = fy;
        }
    }
}

static void __cdecl hook_wall_hit1(int wall_idx)
{
    float px = *(const volatile float *)(g_wbase + WR(0x8C828u));
    float py = *(const volatile float *)(g_wbase + WR(0x8C82Cu));

    g_slide_x = px;
    g_slide_y = py;
    g_slide_active = TRUE;

    float move_len2 = g_move_dx * g_move_dx + g_move_dy * g_move_dy;
    if (move_len2 <= 1e-4f || wall_idx < 0)
        return;

    float dist   = *(const volatile float *)(g_wbase + WR(0x11F868u));
    float radius = *(const volatile float *)(g_wbase + WR(0x79104u));
    if (dist >= radius)
        return;

    const BYTE *walls = *(const BYTE *const volatile *)(g_wbase + WR(0x678F0u));
    const BYTE *verts = *(const BYTE *const volatile *)(g_wbase + WR(0x78F70u));
    int cur_sec = *(const volatile int *)(g_wbase + WR(0xF0A28u));
    if (!walls || !verts || cur_sec < 0)
        return;

    float move_len = sqrtf(move_len2);
    int hit_walls[8];
    int num_hit = 1;
    hit_walls[0] = wall_idx;

    WallGeom geom0;
    BOOL has_geom0 = get_wall_geom(walls, verts, wall_idx, px, py, &geom0);
    float wall0_dt = has_geom0 ? (g_move_dx * geom0.ftx + g_move_dy * geom0.fty) : 0.0f;

    if (solve_phase1_face_slide(walls, verts, px, py, radius, move_len,
                                hit_walls, &num_hit, &g_slide_x, &g_slide_y)) {
        record_slide_result(px, py, g_slide_x, g_slide_y);
        return;
    }

    BOOL concave_wedge = has_concave_wedge(walls, verts, px, py, move_len, hit_walls, num_hit);
    if (!concave_wedge) {
        if (solve_phase2a_deflected_slide(walls, verts, px, py, radius, move_len,
                                          hit_walls, num_hit, &g_slide_x, &g_slide_y)) {
            record_slide_result(px, py, g_slide_x, g_slide_y);
            return;
        }

        if (solve_phase2b_corner_slide(walls, verts, px, py, radius, move_len,
                                       hit_walls, num_hit, &g_slide_x, &g_slide_y)) {
            record_slide_result(px, py, g_slide_x, g_slide_y);
            return;
        }
    }

    BOOL head_on = has_geom0 && geom0.u > 0.0f && geom0.u < 1.0f &&
                   fabsf(wall0_dt) <= 0.05f * move_len;
    if (!concave_wedge && !head_on &&
        solve_phase3a_angular_fan(px, py, radius, has_geom0, &geom0, wall0_dt,
                                  move_len, &g_slide_x, &g_slide_y)) {
        record_slide_result(px, py, g_slide_x, g_slide_y);
        return;
    }

    solve_phase3b_fractional_step(px, py, radius, head_on, has_geom0, &geom0, wall0_dt,
                                  move_len, &g_slide_x, &g_slide_y);
    record_slide_result(px, py, g_slide_x, g_slide_y);
}

static int __cdecl hook_move_pass2(void)
{
    if (!g_slide_active) {
        if (*(const volatile BYTE *)(g_wbase + WR(0x163B9Cu)) != 0)
            return real_move_pass2();
        hook_wall_hit1(*(const volatile int *)(g_wbase + WR(0xF5F58u)));
    }

    g_slide_active = FALSE;

    volatile float *p_px = (volatile float *)(g_wbase + WR(0x8C828u));
    volatile float *p_py = (volatile float *)(g_wbase + WR(0x8C82Cu));
    volatile float *p_ox = (volatile float *)(g_wbase + WR(0x7910Cu));
    volatile float *p_oy = (volatile float *)(g_wbase + WR(0x79110u));

    *p_ox = *p_px;
    *p_oy = *p_py;
    *p_px = g_slide_x;
    *p_py = g_slide_y;
    return 0;
}

static void __cdecl hook_wall_hit2(int wall_idx)
{
    (void)wall_idx;
}

typedef struct {
    DWORD       rva;
    DWORD       target_rva;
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
        { 0x1E757u, 0x194B0u, hook_move_pass1 },
        { 0x1E75Eu, 0x19DD0u, hook_move_pass1 },
        { 0x1F141u, 0x20E00u, hook_wall_hit1  },
        { 0x1F299u, 0x19DD0u, hook_move_pass2 },
        { 0x1F5D8u, 0x20E00u, hook_wall_hit2  }
    };

    MEMORY_BASIC_INFORMATION mbi;
    for (int i = 0; i < 5; ++i) {
        const BYTE *p = (const BYTE *)(wbase + WR(sites[i].rva));
        uintptr_t target = wbase + WR(sites[i].target_rva);
        if (!game_verify_e8_call(p, target))
            return;
    }

    const BYTE *p_chk = (const BYTE *)(wbase + WR(0x1CB60u));
    static const BYTE chk_hdr[5] = { 0x83, 0xEC, 0x10, 0x8B, 0x0D };
    uint32_t chk_var = 0;
    if (!VirtualQuery(p_chk, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (memcmp(p_chk, chk_hdr, 5) != 0)
        return;
    memcpy(&chk_var, p_chk + 5, sizeof(chk_var));
    if (chk_var != (uint32_t)(wbase + WR(0x163B30u)))
        return;

    g_wbase = wbase;
    real_move_pass1 = (FnWalkMove)(wbase + WR(0x194B0u));
    real_move_pass2 = (FnWalkMove)(wbase + WR(0x19DD0u));
    real_check_walls = (FnCheckWalls)(wbase + WR(0x1CB60u));

    for (int i = 0; i < 5; ++i) {
        BYTE *p = (BYTE *)(wbase + WR(sites[i].rva));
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
