/*
 * Аппаратная интерполяция 3D-кадров (60 / 90 / 120 / 144 / 240 FPS) для D3D9.
 *
 * Оригинальные игровые циклы PARKAN.EXE (25 Гц) и WALK3D.DLL (25–35 Гц) содержат
 * десятки жёстких потиковых констант, поэтому ускорение тиков ломает физику, ИИ
 * и кулдауны. Вместо этого данный модуль записывает 3D-сцену каждого симуляционного
 * тика и в паузах главного цикла PeekMessageA повторно рендерит её на GPU
 * с интерполированной камерой/ориентацией корабля и переиспользованием 480p HUD
 * (без повторной загрузки UI-текстуры с CPU), сохраняя 1.0x скорость игры.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "frame_interp.h"
#include "ngi_3d_bridge.h"
#include "ngi_d3d9.h"
#include "video_config.h"
#include "controls_config.h"
#include "cockpit_16x9.h"
#include "walk3d_hires.h"
#include "energy_wheel.h"
#include "game_ver.h"

extern BOOL settings_menu_is_active(void);

/* Глобалы космоса PARKAN.EXE (синхронизированы с space_hires.c) */
#define G_GAME_MODE     (*(const volatile DWORD *)PV(0x0044A7E8u))
#define G_VRT_3D        (*(void *const volatile *)PV(0x004AA494u))
#define G_NUM_STARS     (*(const volatile int   *)PV(0x0044A81Cu))
#define G_CENTER_X      (*(const volatile int   *)PV(0x0049E5C8u))
#define G_CENTER_Y      (*(const volatile int   *)PV(0x0049E5CCu))
#define G_SHAKE_Y       (*(const volatile int   *)PV(0x004AA140u))

#define G_CAM_PTS_ADDR   PV(0x00490618u)
#define G_SPACE_OBJ_ADDR PV(0x00486E4Cu)
#define G_STAR_SIZE_ADDR PV(0x00479A1Cu)
#define G_STAR_NGB_S2_0  PV(0x004A5C78u)
#define G_STAR_NGB_S2_1  PV(0x004A5C7Cu)
#define G_STAR_NGB_S3_0  PV(0x004A5C80u)
#define G_STAR_NGB_S3_1  PV(0x004A5C84u)

#define FI_MAX_SPACE_STARS 1024
#define FI_MAX_SPACE_OBJS  145
#define FI_MAX_W3D_VERTS_PER_CALL (4096 * 3)

typedef enum {
    FI_MODE_NONE = 0,
    FI_MODE_SPACE = 1,
    FI_MODE_WALK3D = 2
} FiMode;

typedef struct {
    float w, x, y, z;
} FiQuat;

typedef struct {
    float m[9]; /* row-major 3x3 */
} FiMat3;

#pragma pack(push, 1)
typedef struct {
    float x, y, z;
} FiVec3Raw;
#pragma pack(pop)

/* --- Команды Walk3D --- */
typedef enum {
    FI_W3D_CMD_CLEAR = 0,
    FI_W3D_CMD_POLY,
    FI_W3D_CMD_TRILIST,
    FI_W3D_CMD_SPRITE,
    FI_W3D_CMD_SCREEN_RECT,
    FI_W3D_CMD_SHADED_LINE
} FiW3dCmdKind;

typedef struct {
    int         kind;
    const void *fd;
    int         fade_mode;
    float       fade_ratio;
    float       f9c;
    float       fa4;
    int         clip_rect[4];
    float       delta[3];
    BOOL        has_delta;
    union {
        struct {
            DWORD clear_flags;
            DWORD clear_bgra;
            float clear_z;
            RECT  scissor;
            BOOL  has_scissor;
        } clear;
        struct {
            int         first_vert;
            int         vert_count;
            int         flags;
            const void *tex_ptr;
            int         color_key0;
            uint32_t    flat_col;
            int         defer_alpha;
            int         vdelta_idx;
        } poly;
        struct {
            Ngi3dExtractedDraw draw;
        } spr;
        struct {
            int              color_idx;
            int              x0, y0, x1, y1;
            float            depth_z;
            Ngi3dCamSnapshot cam;
        } rect;
        struct {
            BYTE             pal_idx;
            BYTE             alpha_u8;
            int              x0, y0, x1, y1;
            Ngi3dCamSnapshot cam;
        } sline;
    } u;
} FiW3dCmd;

/* --- Команды Space --- */
typedef enum {
    FI_SP_CMD_CLEAR = 0,
    FI_SP_CMD_STAR,
    FI_SP_CMD_BILLBOARD,
    FI_SP_CMD_POLY,
    FI_SP_CMD_SCREEN_RECT,
    FI_SP_CMD_TARGET_BOX,
    FI_SP_CMD_TARGET_ICON
} FiSpaceCmdKind;

typedef struct {
    int kind;
    Ngi3dCamSnapshot cam;
    union {
        struct {
            DWORD clear_flags;
            DWORD clear_bgra;
            float clear_z;
            RECT  scissor;
            BOOL  has_scissor;
        } clear;
        struct {
            int         star_idx;
            float       cam_pt[3];
            BOOL        has_cam_pt;
            int         lo_x, lo_y;
            int         color;
            const void *glow_ngb;
            float       half_off, nw, nh;
            int         center_x, center_y, shake_y;
        } star;
        struct {
            int         obj_idx;
            float       cam_pt[3];
            BOOL        has_cam_pt;
            float       radius;
            float       dist_ratio;
            int         lo_x, lo_y, lo_w_box, lo_h_box;
            BOOL        flip_w, flip_h;
            const void *ngb;
            DWORD       raw_dim;
            int         frame_idx;
            float       rot_vec2[2];
            BOOL        has_rot;
            int         use_fade;
            int         center_x, center_y, shake_y;
        } bb;
        struct {
            int         obj_idx;
            int         first_vert;
            int         vert_count;
            int         flags;
            const void *tex_ptr;
            int         color_key0;
            uint32_t    flat_col;
            int         defer_alpha;
        } poly;
        struct {
            int   color_idx;
            int   x0, y0, x1, y1;
            float depth_z;
        } rect;
        struct {
            int   color_idx;
            BOOL  is_star;
            int   target_idx;
            float cam_pt[3];
            BOOL  has_cam_pt;
            float radius;
            float dist_ratio;
            int   lo_x0, lo_y0, lo_x1, lo_y1;
            int   center_x, center_y, shake_y;
            int   lock_anim;
            int   vp_l, vp_t, vp_r, vp_b;
        } tbox;
        struct {
            int         obj_idx;
            const void *ngb;
            float       nw, nh;
            float       cam_pt[3];
            BOOL        has_cam_pt;
            int         lo_x, lo_y;
            int         center_x, center_y, shake_y;
        } ticon;
    } u;
} FiSpaceCmd;

typedef struct {
    BOOL  valid;
    BYTE  otype;
    float pt[3];
    float radius;
} FiSpaceObjSnap;

/* --- Глобальное состояние --- */
static CRITICAL_SECTION g_fi_cs;
static BOOL             g_fi_cs_init = FALSE;
static BOOL             g_reentering = FALSE;

static LARGE_INTEGER    g_qpc_freq = {0};
static double           g_frame_period_qpc = 0.0;
static double           g_sim_period_qpc = 0.0;
static LONGLONG         g_sim_start_qpc = 0;
static LONGLONG         g_next_present_qpc = 0;

typedef UINT (WINAPI *FnTimePeriod)(UINT uPeriod);
static FnTimePeriod     p_timeBeginPeriod = NULL;
static FnTimePeriod     p_timeEndPeriod = NULL;
static BOOL             g_timer_acquired = FALSE;

static int              g_active_mode = FI_MODE_NONE;
static volatile DWORD   g_fi_subframes = 0;
static volatile DWORD   g_fi_last_sub_us = 0;
static volatile DWORD   g_fi_tbox_draws = 0;
static volatile float   g_fi_last_tbox_x = 0.0f;
static volatile DWORD   g_fi_ticon_draws = 0;
static volatile float   g_fi_last_ticon_x = 0.0f;
static volatile DWORD   g_fi_w3d_sline_draws = 0;
static volatile DWORD   g_fi_w3d_last_sline_pa = 0; /* (pal_idx << 8) | alpha_u8 */
static volatile float   g_fi_last_w3d_x = 0.0f;
static volatile DWORD   g_fi_w3d_dyn_draws = 0;
static volatile float   g_fi_last_w3d_z = 0.0f;
static volatile float   g_fi_last_w3d_dyn_z = 0.0f;
static volatile float   g_fi_last_w3d_proj_x = 0.0f;
static volatile DWORD   g_fi_w3d_door_draws = 0;
static volatile float   g_fi_last_w3d_door_pos = 0.0f;
static volatile float   g_fi_last_w3d_door_uv = 0.0f;
static int              g_rt_w = 0, g_rt_h = 0, g_lo_w = 640, g_lo_h = 480;

/* Пул повершинных дельт Walk3D (двери) с двойной буферизацией */
#define FI_MAX_W3D_VDELTAS 256
static FiW3dVertDeltas  g_vdelta_buf[2][FI_MAX_W3D_VDELTAS];
static int              g_vdelta_act_idx = 0;
static int              g_vdelta_cnt = 0;
static int              g_rec_vdelta_cnt = 0;

/* Динамический пул вершин (6 float на вершину) */
static float           *g_vpool = NULL;
static int              g_vpool_cnt = 0;
static int              g_vpool_cap = 0;
static float           *g_rec_vpool = NULL;
static int              g_rec_vpool_cnt = 0;
static int              g_rec_vpool_cap = 0;
static float           *g_extract_scratch = NULL;
static int              g_extract_scratch_verts = 0;

/* Списки команд: активный (для реплея) и записываемый (текущий тик) */
static FiW3dCmd        *g_w3d_cmds = NULL;
static int              g_w3d_cnt = 0, g_w3d_cap = 0;
static FiW3dCmd        *g_w3d_rec_cmds = NULL;
static int              g_w3d_rec_cnt = 0, g_w3d_rec_cap = 0;
static BOOL             g_w3d_rec_open = FALSE;
static BOOL             g_w3d_rec_dirty = FALSE;
static BOOL             g_w3d_rec_has_draw = FALSE;
static Ngi3dCamSnapshot g_w3d_rec_cam;
static Ngi3dCamSnapshot g_w3d_prev_cam, g_w3d_curr_cam;
static FiQuat           g_w3d_q_prev, g_w3d_q_curr;
static float            g_w3d_det_prev = 1.0f, g_w3d_det_curr = 1.0f;
static BOOL             g_w3d_has_prev = FALSE;

static FiSpaceCmd      *g_sp_cmds = NULL;
static int              g_sp_cnt = 0, g_sp_cap = 0;
static FiSpaceCmd      *g_sp_rec_cmds = NULL;
static int              g_sp_rec_cnt = 0, g_sp_rec_cap = 0;
static BOOL             g_sp_rec_open = FALSE;
static BOOL             g_sp_rec_dirty = FALSE;
static int              g_sp_num_stars_prev = 0, g_sp_num_stars_curr = 0;
static FiVec3Raw        g_sp_stars_prev[FI_MAX_SPACE_STARS];
static FiVec3Raw        g_sp_stars_curr[FI_MAX_SPACE_STARS];
static FiSpaceObjSnap   g_sp_objs_prev[FI_MAX_SPACE_OBJS];
static FiSpaceObjSnap   g_sp_objs_curr[FI_MAX_SPACE_OBJS];
static float            g_sp_obj_delta[FI_MAX_SPACE_OBJS][3];
static BOOL             g_sp_obj_delta_valid[FI_MAX_SPACE_OBJS];
static float            g_sp_rot_prev[FI_MAX_SPACE_OBJS][2];
static BOOL             g_sp_rot_prev_valid[FI_MAX_SPACE_OBJS];
static float            g_sp_rot_curr[FI_MAX_SPACE_OBJS][2];
static BOOL             g_sp_rot_curr_valid[FI_MAX_SPACE_OBJS];
static FiQuat           g_sp_q_back = { 1.0f, 0.0f, 0.0f, 0.0f };
static BOOL             g_sp_has_prev = FALSE;

static void ensure_init(void)
{
    if (!g_fi_cs_init) {
        InitializeCriticalSection(&g_fi_cs);
        QueryPerformanceFrequency(&g_qpc_freq);
        g_fi_cs_init = TRUE;
    }
}

static void resolve_winmm_timers(void)
{
    if (p_timeBeginPeriod)
        return;
    HMODULE hm = GetModuleHandleA("winmm.dll");
    if (!hm)
        hm = LoadLibraryA("winmm.dll");
    if (hm) {
        p_timeBeginPeriod = (FnTimePeriod)GetProcAddress(hm, "timeBeginPeriod");
        p_timeEndPeriod = (FnTimePeriod)GetProcAddress(hm, "timeEndPeriod");
    }
}

static void acquire_timer_1ms(void)
{
    if (g_timer_acquired)
        return;
    resolve_winmm_timers();
    if (p_timeBeginPeriod) {
        p_timeBeginPeriod(1);
        g_timer_acquired = TRUE;
    }
}

static void release_timer_1ms(void)
{
    if (!g_timer_acquired)
        return;
    if (p_timeEndPeriod)
        p_timeEndPeriod(1);
    g_timer_acquired = FALSE;
}

static void refresh_target_period_locked(void)
{
    VideoConfig cfg;
    video_config_get(&cfg);
    int eff = video_config_get_effective_fps(&cfg);
    if (eff > 0 && g_qpc_freq.QuadPart > 0) {
        g_frame_period_qpc = (double)g_qpc_freq.QuadPart / (double)eff;
        acquire_timer_1ms();
    } else {
        g_frame_period_qpc = 0.0;
        release_timer_1ms();
    }
}

/* ---------------- Математика векторов и кватернионов ---------------- */

static float vec3_dot(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void vec3_cross(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

static BOOL vec3_normalize(float v[3])
{
    float len2 = vec3_dot(v, v);
    if (len2 < 1e-12f)
        return FALSE;
    float inv = 1.0f / sqrtf(len2);
    v[0] *= inv;
    v[1] *= inv;
    v[2] *= inv;
    return TRUE;
}

static FiQuat mat3_to_quat(const FiMat3 *R)
{
    FiQuat q;
    float trace = R->m[0] + R->m[4] + R->m[8];
    if (trace > 0.0f) {
        float s = sqrtf(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (R->m[7] - R->m[5]) / s;
        q.y = (R->m[2] - R->m[6]) / s;
        q.z = (R->m[3] - R->m[1]) / s;
    } else if (R->m[0] > R->m[4] && R->m[0] > R->m[8]) {
        float s = sqrtf(1.0f + R->m[0] - R->m[4] - R->m[8]) * 2.0f;
        q.w = (R->m[7] - R->m[5]) / s;
        q.x = 0.25f * s;
        q.y = (R->m[1] + R->m[3]) / s;
        q.z = (R->m[2] + R->m[6]) / s;
    } else if (R->m[4] > R->m[8]) {
        float s = sqrtf(1.0f + R->m[4] - R->m[0] - R->m[8]) * 2.0f;
        q.w = (R->m[2] - R->m[6]) / s;
        q.x = (R->m[1] + R->m[3]) / s;
        q.y = 0.25f * s;
        q.z = (R->m[5] + R->m[7]) / s;
    } else {
        float s = sqrtf(1.0f + R->m[8] - R->m[0] - R->m[4]) * 2.0f;
        q.w = (R->m[3] - R->m[1]) / s;
        q.x = (R->m[2] + R->m[6]) / s;
        q.y = (R->m[5] + R->m[7]) / s;
        q.z = 0.25f * s;
    }
    float n = sqrtf(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (n > 1e-8f) {
        float inv = 1.0f / n;
        q.w *= inv; q.x *= inv; q.y *= inv; q.z *= inv;
    } else {
        q.w = 1.0f; q.x = q.y = q.z = 0.0f;
    }
    return q;
}

static void quat_to_mat3(FiQuat q, FiMat3 *R)
{
    float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    R->m[0] = 1.0f - 2.0f * (yy + zz);
    R->m[1] = 2.0f * (xy - wz);
    R->m[2] = 2.0f * (xz + wy);
    R->m[3] = 2.0f * (xy + wz);
    R->m[4] = 1.0f - 2.0f * (xx + zz);
    R->m[5] = 2.0f * (yz - wx);
    R->m[6] = 2.0f * (xz - wy);
    R->m[7] = 2.0f * (yz + wx);
    R->m[8] = 1.0f - 2.0f * (xx + yy);
}

static FiQuat quat_slerp(FiQuat a, FiQuat b, float t)
{
    float dot = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (dot < 0.0f) {
        b.w = -b.w; b.x = -b.x; b.y = -b.y; b.z = -b.z;
        dot = -dot;
    }
    if (dot > 0.9995f) {
        FiQuat r = {
            a.w + t * (b.w - a.w),
            a.x + t * (b.x - a.x),
            a.y + t * (b.y - a.y),
            a.z + t * (b.z - a.z)
        };
        float n = sqrtf(r.w * r.w + r.x * r.x + r.y * r.y + r.z * r.z);
        if (n > 1e-8f) {
            float inv = 1.0f / n;
            r.w *= inv; r.x *= inv; r.y *= inv; r.z *= inv;
        }
        return r;
    }
    if (dot < -1.0f) dot = -1.0f;
    if (dot > 1.0f) dot = 1.0f;
    float theta0 = acosf(dot);
    float theta = theta0 * t;
    float sin_t0 = sinf(theta0);
    float s0 = cosf(theta) - dot * sinf(theta) / sin_t0;
    float s1 = sinf(theta) / sin_t0;
    return (FiQuat){
        s0 * a.w + s1 * b.w,
        s0 * a.x + s1 * b.x,
        s0 * a.y + s1 * b.y,
        s0 * a.z + s1 * b.z
    };
}

static void extract_viewmat_quat(const float vm[9], FiQuat *out_q, float *out_det_sign)
{
    float r0[3] = { vm[0], vm[1], vm[2] };
    float r1[3] = { vm[3], vm[4], vm[5] };
    float r2[3] = { vm[6], vm[7], vm[8] };
    vec3_normalize(r0);
    float d01 = vec3_dot(r0, r1);
    r1[0] -= d01 * r0[0]; r1[1] -= d01 * r0[1]; r1[2] -= d01 * r0[2];
    vec3_normalize(r1);
    float r2c[3];
    vec3_cross(r0, r1, r2c);
    float det = (vec3_dot(r2, r2c) < 0.0f) ? -1.0f : 1.0f;
    FiMat3 R;
    R.m[0] = r0[0];  R.m[1] = r0[1];  R.m[2] = r0[2];
    R.m[3] = r1[0];  R.m[4] = r1[1];  R.m[5] = r1[2];
    R.m[6] = r2c[0]; R.m[7] = r2c[1]; R.m[8] = r2c[2];
    *out_q = mat3_to_quat(&R);
    *out_det_sign = det;
}

/* ---------------- Динамические буферы ---------------- */

static int push_rec_verts(const float *verts_6f, int count)
{
    if (count <= 0)
        return -1;
    int need = g_rec_vpool_cnt + count;
    if (need > g_rec_vpool_cap) {
        int new_cap = (g_rec_vpool_cap > 0) ? g_rec_vpool_cap * 2 : 8192;
        while (new_cap < need)
            new_cap *= 2;
        size_t bytes = (size_t)new_cap * 6u * sizeof(float);
        float *nb = g_rec_vpool
            ? (float *)HeapReAlloc(GetProcessHeap(), 0, g_rec_vpool, bytes)
            : (float *)HeapAlloc(GetProcessHeap(), 0, bytes);
        if (!nb)
            return -1;
        g_rec_vpool = nb;
        g_rec_vpool_cap = new_cap;
    }
    int base = g_rec_vpool_cnt;
    memcpy(g_rec_vpool + (size_t)base * 6u, verts_6f, (size_t)count * 6u * sizeof(float));
    g_rec_vpool_cnt = need;
    return base;
}

static FiW3dCmd *alloc_w3d_rec_cmd(void)
{
    if (g_w3d_rec_cnt >= g_w3d_rec_cap) {
        int new_cap = (g_w3d_rec_cap > 0) ? g_w3d_rec_cap * 2 : 1024;
        size_t bytes = (size_t)new_cap * sizeof(FiW3dCmd);
        FiW3dCmd *nb = g_w3d_rec_cmds
            ? (FiW3dCmd *)HeapReAlloc(GetProcessHeap(), 0, g_w3d_rec_cmds, bytes)
            : (FiW3dCmd *)HeapAlloc(GetProcessHeap(), 0, bytes);
        if (!nb)
            return NULL;
        g_w3d_rec_cmds = nb;
        g_w3d_rec_cap = new_cap;
    }
    FiW3dCmd *c = &g_w3d_rec_cmds[g_w3d_rec_cnt++];
    memset(c, 0, sizeof(*c));
    return c;
}

static FiSpaceCmd *alloc_sp_rec_cmd(void)
{
    if (g_sp_rec_cnt >= g_sp_rec_cap) {
        int new_cap = (g_sp_rec_cap > 0) ? g_sp_rec_cap * 2 : 1024;
        size_t bytes = (size_t)new_cap * sizeof(FiSpaceCmd);
        FiSpaceCmd *nb = g_sp_rec_cmds
            ? (FiSpaceCmd *)HeapReAlloc(GetProcessHeap(), 0, g_sp_rec_cmds, bytes)
            : (FiSpaceCmd *)HeapAlloc(GetProcessHeap(), 0, bytes);
        if (!nb)
            return NULL;
        g_sp_rec_cmds = nb;
        g_sp_rec_cap = new_cap;
    }
    FiSpaceCmd *c = &g_sp_rec_cmds[g_sp_rec_cnt++];
    memset(c, 0, sizeof(*c));
    return c;
}

static float *ensure_extract_scratch(int min_verts)
{
    if (g_extract_scratch && g_extract_scratch_verts >= min_verts)
        return g_extract_scratch;
    int new_cap = (min_verts > FI_MAX_W3D_VERTS_PER_CALL) ? min_verts : FI_MAX_W3D_VERTS_PER_CALL;
    float *nb = g_extract_scratch
        ? (float *)HeapReAlloc(GetProcessHeap(), 0, g_extract_scratch, (size_t)new_cap * 6u * sizeof(float))
        : (float *)HeapAlloc(GetProcessHeap(), 0, (size_t)new_cap * 6u * sizeof(float));
    if (!nb)
        return NULL;
    g_extract_scratch = nb;
    g_extract_scratch_verts = new_cap;
    return g_extract_scratch;
}

static void swap_active_vpool_locked(void)
{
    float *tp = g_vpool;   g_vpool = g_rec_vpool;     g_rec_vpool = tp;
    int tc = g_vpool_cnt;  g_vpool_cnt = g_rec_vpool_cnt; g_rec_vpool_cnt = tc;
    int tcap = g_vpool_cap; g_vpool_cap = g_rec_vpool_cap; g_rec_vpool_cap = tcap;
}

/* ---------------- Публичные функции управления ---------------- */

BOOL frame_interp_is_enabled(void)
{
    VideoConfig cfg;
    video_config_get(&cfg);
    return (video_config_get_effective_fps(&cfg) > 0) && ngi_d3d9_is_supported();
}

void frame_interp_on_config_changed(void)
{
    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    refresh_target_period_locked();
    g_active_mode = FI_MODE_NONE;
    g_w3d_rec_open = FALSE;
    g_w3d_rec_dirty = FALSE;
    g_w3d_rec_has_draw = FALSE;
    g_w3d_has_prev = FALSE;
    g_vdelta_cnt = 0;
    g_rec_vdelta_cnt = 0;
    g_sp_rec_open = FALSE;
    g_sp_rec_dirty = FALSE;
    g_sp_has_prev = FALSE;
    memset(g_sp_rot_prev_valid, 0, sizeof(g_sp_rot_prev_valid));
    memset(g_sp_rot_curr_valid, 0, sizeof(g_sp_rot_curr_valid));
    g_sim_period_qpc = 0.0;
    LeaveCriticalSection(&g_fi_cs);
}

void frame_interp_invalidate(void)
{
    if (!g_fi_cs_init)
        return;
    EnterCriticalSection(&g_fi_cs);
    g_active_mode = FI_MODE_NONE;
    g_w3d_rec_open = FALSE;
    g_w3d_rec_dirty = FALSE;
    g_w3d_rec_has_draw = FALSE;
    g_w3d_has_prev = FALSE;
    g_vdelta_cnt = 0;
    g_rec_vdelta_cnt = 0;
    g_sp_rec_open = FALSE;
    g_sp_rec_dirty = FALSE;
    g_sp_has_prev = FALSE;
    memset(g_sp_rot_prev_valid, 0, sizeof(g_sp_rot_prev_valid));
    memset(g_sp_rot_curr_valid, 0, sizeof(g_sp_rot_curr_valid));
    g_sim_period_qpc = 0.0;
    LeaveCriticalSection(&g_fi_cs);
}

void frame_interp_shutdown(void)
{
    if (!g_fi_cs_init)
        return;
    EnterCriticalSection(&g_fi_cs);
    g_active_mode = FI_MODE_NONE;
    g_w3d_rec_open = FALSE;
    g_sp_rec_open = FALSE;
    release_timer_1ms();

    HANDLE heap = GetProcessHeap();
    if (g_vpool) { HeapFree(heap, 0, g_vpool); g_vpool = NULL; g_vpool_cnt = g_vpool_cap = 0; }
    if (g_rec_vpool) { HeapFree(heap, 0, g_rec_vpool); g_rec_vpool = NULL; g_rec_vpool_cnt = g_rec_vpool_cap = 0; }
    if (g_extract_scratch) { HeapFree(heap, 0, g_extract_scratch); g_extract_scratch = NULL; g_extract_scratch_verts = 0; }
    if (g_w3d_cmds) { HeapFree(heap, 0, g_w3d_cmds); g_w3d_cmds = NULL; g_w3d_cnt = g_w3d_cap = 0; }
    if (g_w3d_rec_cmds) { HeapFree(heap, 0, g_w3d_rec_cmds); g_w3d_rec_cmds = NULL; g_w3d_rec_cnt = g_w3d_rec_cap = 0; }
    if (g_sp_cmds) { HeapFree(heap, 0, g_sp_cmds); g_sp_cmds = NULL; g_sp_cnt = g_sp_cap = 0; }
    if (g_sp_rec_cmds) { HeapFree(heap, 0, g_sp_rec_cmds); g_sp_rec_cmds = NULL; g_sp_rec_cnt = g_sp_rec_cap = 0; }
    LeaveCriticalSection(&g_fi_cs);
}

/* ---------------- Walk3D: запись и рендер ---------------- */

BOOL frame_interp_w3d_is_recording(void)
{
    return g_fi_cs_init && g_w3d_rec_open;
}

BOOL frame_interp_w3d_has_pending_rec(void)
{
    return g_fi_cs_init && g_w3d_rec_dirty && g_w3d_rec_has_draw;
}

void frame_interp_w3d_begin_rec(const void *vrt, int rt_w, int rt_h, int lo_w, int lo_h)
{
    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    g_w3d_rec_cnt = 0;
    g_rec_vpool_cnt = 0;
    g_rec_vdelta_cnt = 0;
    g_w3d_rec_open = TRUE;
    g_w3d_rec_dirty = FALSE;
    g_w3d_rec_has_draw = FALSE;
    ngi_3d_snapshot_cam(vrt, &g_w3d_rec_cam);
    g_rt_w = rt_w;
    g_rt_h = rt_h;
    g_lo_w = lo_w;
    g_lo_h = lo_h;
    LeaveCriticalSection(&g_fi_cs);
}

void frame_interp_w3d_record_clear(const void *vrt, int color_idx, uint32_t z_bits, int flags,
                                   int rt_w, int rt_h, int lo_w, int lo_h)
{
    if (!vrt || !ngi_3d_is_readable(vrt) || lo_w <= 0 || lo_h <= 0)
        return;
    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    if (!g_w3d_rec_open || !g_w3d_rec_has_draw) {
        g_w3d_rec_cnt = 0;
        g_rec_vpool_cnt = 0;
        g_rec_vdelta_cnt = 0;
        g_w3d_rec_open = TRUE;
        g_w3d_rec_has_draw = FALSE;
        ngi_3d_snapshot_cam(vrt, &g_w3d_rec_cam);
    }
    /* Одиночный clear без 3D-примитивов не помечаем как dirty, чтобы при межзонном
       переходе или паузе g_rt3d_tex сохранял предыдущий валидный 3D-кадр. */
    g_rt_w = rt_w;
    g_rt_h = rt_h;
    g_lo_w = lo_w;
    g_lo_h = lo_h;

    FiW3dCmd *cmd = alloc_w3d_rec_cmd();
    if (cmd) {
        const BYTE *v3d = (const BYTE *)vrt;
        cmd->kind = FI_W3D_CMD_CLEAR;
        cmd->u.clear.clear_flags = (DWORD)flags;
        cmd->u.clear.clear_bgra = (color_idx == 0) ? 0xFF000000u : ngi_d3d9_get_palette_bgra((BYTE)color_idx);
        float cz = 1.0f;
        memcpy(&cz, &z_bits, sizeof(float));
        cmd->u.clear.clear_z = cz;

        int vx0 = *(const int *)(v3d + 0x5Cu);
        int vy0 = *(const int *)(v3d + 0x60u);
        int vx1 = *(const int *)(v3d + 0x64u);
        int vy1 = *(const int *)(v3d + 0x68u);
        if (vx0 <= 0 && vy0 <= 0 && vx1 >= lo_w - 1 && vy1 >= lo_h - 1) {
            cmd->u.clear.has_scissor = FALSE;
        } else {
            RECT *rc = &cmd->u.clear.scissor;
            rc->left   = (int)(((LONGLONG)vx0 * rt_w) / lo_w);
            rc->top    = (int)(((LONGLONG)vy0 * rt_h) / lo_h);
            rc->right  = (int)(((LONGLONG)(vx1 + 1) * rt_w + lo_w - 1) / lo_w);
            rc->bottom = (int)(((LONGLONG)(vy1 + 1) * rt_h + lo_h - 1) / lo_h);
            if (rc->left < 0) rc->left = 0;
            if (rc->top < 0) rc->top = 0;
            if (rc->right > rt_w) rc->right = rt_w;
            if (rc->bottom > rt_h) rc->bottom = rt_h;
            cmd->u.clear.has_scissor = TRUE;
        }
    }
    LeaveCriticalSection(&g_fi_cs);
}

void frame_interp_w3d_record_primitive(const void *vrt, const void *verts, int nverts,
                                       int color, const void *material, int flags,
                                       const float *opt_world_delta,
                                       const FiW3dVertDeltas *opt_vert_deltas,
                                       int rt_w, int rt_h, int lo_w, int lo_h)
{
    if (!vrt || !verts || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;
    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    if (!g_w3d_rec_open) {
        g_w3d_rec_cnt = 0;
        g_rec_vpool_cnt = 0;
        g_rec_vdelta_cnt = 0;
        g_w3d_rec_open = TRUE;
        g_w3d_rec_has_draw = FALSE;
        ngi_3d_snapshot_cam(vrt, &g_w3d_rec_cam);
    }
    g_rt_w = rt_w;
    g_rt_h = rt_h;
    g_lo_w = lo_w;
    g_lo_h = lo_h;

    /* Обновляем снимок камеры из vrt (среди прочего clip_rect/f9c) */
    ngi_3d_snapshot_cam(vrt, &g_w3d_rec_cam);

    BOOL has_delta = FALSE;
    float delta[3] = { 0.0f, 0.0f, 0.0f };
    if (opt_world_delta &&
        isfinite(opt_world_delta[0]) && isfinite(opt_world_delta[1]) && isfinite(opt_world_delta[2])) {
        float d2 = opt_world_delta[0] * opt_world_delta[0] +
                   opt_world_delta[1] * opt_world_delta[1] +
                   opt_world_delta[2] * opt_world_delta[2];
        if (d2 > 1e-6f && d2 < 50000.0f * 50000.0f) {
            delta[0] = opt_world_delta[0];
            delta[1] = opt_world_delta[1];
            delta[2] = opt_world_delta[2];
            has_delta = TRUE;
        }
    }

    float *scratch = ensure_extract_scratch(FI_MAX_W3D_VERTS_PER_CALL);
    if (scratch) {
        Ngi3dExtractedDraw draw;
        Ngi3dCamSnapshot prev_cam_adj;
        const Ngi3dCamSnapshot *opt_prev = NULL;
        if (g_active_mode == FI_MODE_WALK3D && g_w3d_has_prev) {
            if (has_delta) {
                prev_cam_adj = g_w3d_curr_cam;
                prev_cam_adj.view_pos[0] += delta[0];
                prev_cam_adj.view_pos[1] += delta[1];
                prev_cam_adj.view_pos[2] += delta[2];
                opt_prev = &prev_cam_adj;
            } else {
                opt_prev = &g_w3d_curr_cam;
            }
        }
        if (ngi_3d_extract_w3d_primitive(vrt, &g_w3d_rec_cam, opt_prev, verts, nverts,
                                         color, material, flags, scratch,
                                         g_extract_scratch_verts, &draw)) {
            if (draw.kind == NGI_REC_SCREEN_BB || draw.kind == NGI_REC_CYL_SPRITE) {
                FiW3dCmd *cmd = alloc_w3d_rec_cmd();
                if (cmd) {
                    cmd->kind       = FI_W3D_CMD_SPRITE;
                    cmd->fd         = g_w3d_rec_cam.fd;
                    cmd->fade_mode  = g_w3d_rec_cam.fade_mode;
                    cmd->fade_ratio = g_w3d_rec_cam.fade_ratio;
                    cmd->f9c        = g_w3d_rec_cam.f9c;
                    cmd->fa4        = g_w3d_rec_cam.fa4;
                    memcpy(cmd->clip_rect, g_w3d_rec_cam.clip_rect, sizeof(cmd->clip_rect));
                    cmd->has_delta  = has_delta;
                    if (has_delta)
                        memcpy(cmd->delta, delta, sizeof(delta));
                    cmd->u.spr.draw = draw;
                    g_w3d_rec_has_draw = TRUE;
                    g_w3d_rec_dirty = TRUE;
                }
            } else if (draw.kind == NGI_REC_POLY || draw.kind == NGI_REC_TRILIST) {
                int first = push_rec_verts(scratch, draw.vert_count);
                if (first >= 0) {
                    FiW3dCmd *cmd = alloc_w3d_rec_cmd();
                    if (cmd) {
                        cmd->kind               = (draw.kind == NGI_REC_TRILIST) ? FI_W3D_CMD_TRILIST : FI_W3D_CMD_POLY;
                        cmd->fd                 = g_w3d_rec_cam.fd;
                        cmd->fade_mode          = g_w3d_rec_cam.fade_mode;
                        cmd->fade_ratio         = g_w3d_rec_cam.fade_ratio;
                        cmd->f9c                = g_w3d_rec_cam.f9c;
                        cmd->fa4                = g_w3d_rec_cam.fa4;
                        memcpy(cmd->clip_rect, g_w3d_rec_cam.clip_rect, sizeof(cmd->clip_rect));
                        cmd->has_delta          = has_delta;
                        if (has_delta)
                            memcpy(cmd->delta, delta, sizeof(delta));
                        cmd->u.poly.first_vert  = first;
                        cmd->u.poly.vert_count  = draw.vert_count;
                        cmd->u.poly.flags       = draw.flags;
                        cmd->u.poly.tex_ptr     = draw.tex_ptr;
                        cmd->u.poly.color_key0  = draw.color_key0;
                        cmd->u.poly.flat_col    = draw.flat_col;
                        cmd->u.poly.defer_alpha = draw.defer_alpha;
                        cmd->u.poly.vdelta_idx  = -1;
                        if (draw.kind == NGI_REC_POLY && opt_vert_deltas &&
                            opt_vert_deltas->vert_count == draw.vert_count &&
                            draw.vert_count >= 3 && draw.vert_count <= 4 &&
                            g_rec_vdelta_cnt < FI_MAX_W3D_VDELTAS) {
                            int vdi = g_rec_vdelta_cnt++;
                            g_vdelta_buf[g_vdelta_act_idx ^ 1][vdi] = *opt_vert_deltas;
                            cmd->u.poly.vdelta_idx = vdi;
                        }
                        g_w3d_rec_has_draw = TRUE;
                        g_w3d_rec_dirty = TRUE;
                    }
                }
            }
        }
    }
    LeaveCriticalSection(&g_fi_cs);
}

void frame_interp_w3d_record_screen_rect(const void *vrt, int color_idx,
                                         int x0, int y0, int x1, int y1,
                                         int rt_w, int rt_h, int lo_w, int lo_h, float depth_z)
{
    if (!vrt || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;
    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    if (g_w3d_rec_open) {
        FiW3dCmd *cmd = alloc_w3d_rec_cmd();
        if (cmd) {
            cmd->kind = FI_W3D_CMD_SCREEN_RECT;
            cmd->u.rect.color_idx = color_idx;
            cmd->u.rect.x0 = x0; cmd->u.rect.y0 = y0;
            cmd->u.rect.x1 = x1; cmd->u.rect.y1 = y1;
            cmd->u.rect.depth_z = depth_z;
            ngi_3d_snapshot_cam(vrt, &cmd->u.rect.cam);
        }
        g_w3d_rec_dirty = TRUE;
    }
    LeaveCriticalSection(&g_fi_cs);
}

void frame_interp_w3d_record_shaded_line(const void *vrt, BYTE pal_idx, BYTE alpha_u8,
                                         int x0, int y0, int x1, int y1,
                                         int rt_w, int rt_h, int lo_w, int lo_h)
{
    if (!vrt || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;
    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    if (g_w3d_rec_open) {
        FiW3dCmd *cmd = alloc_w3d_rec_cmd();
        if (cmd) {
            cmd->kind = FI_W3D_CMD_SHADED_LINE;
            cmd->u.sline.pal_idx  = pal_idx;
            cmd->u.sline.alpha_u8 = alpha_u8;
            cmd->u.sline.x0 = x0;
            cmd->u.sline.y0 = y0;
            cmd->u.sline.x1 = x1;
            cmd->u.sline.y1 = y1;
            ngi_3d_snapshot_cam(vrt, &cmd->u.sline.cam);
        }
        g_w3d_rec_dirty = TRUE;
    }
    LeaveCriticalSection(&g_fi_cs);
}

static void render_w3d_scene_locked(float alpha)
{
    Ngi3dCamSnapshot icam = g_w3d_curr_cam;
    float t = (alpha < 0.0f) ? 0.0f : (alpha > 1.0f ? 1.0f : alpha);
    float back = (g_w3d_has_prev && alpha < 0.9999f) ? (1.0f - t) : 0.0f;
    if (back > 0.0f) {
        for (int i = 0; i < 3; ++i) {
            icam.view_pos[i] = g_w3d_prev_cam.view_pos[i] +
                               t * (g_w3d_curr_cam.view_pos[i] - g_w3d_prev_cam.view_pos[i]);
        }
        FiQuat qi = quat_slerp(g_w3d_q_prev, g_w3d_q_curr, t);
        FiMat3 Rm;
        quat_to_mat3(qi, &Rm);
        icam.view_mat[0] = Rm.m[0]; icam.view_mat[1] = Rm.m[1]; icam.view_mat[2] = Rm.m[2];
        icam.view_mat[3] = Rm.m[3]; icam.view_mat[4] = Rm.m[4]; icam.view_mat[5] = Rm.m[5];
        icam.view_mat[6] = g_w3d_det_curr * Rm.m[6];
        icam.view_mat[7] = g_w3d_det_curr * Rm.m[7];
        icam.view_mat[8] = g_w3d_det_curr * Rm.m[8];
    }
    g_fi_last_w3d_x = icam.view_pos[0];
    g_fi_last_w3d_z = icam.view_pos[2];

    for (int i = 0; i < g_w3d_cnt; ++i) {
        const FiW3dCmd *c = &g_w3d_cmds[i];
        if (c->kind == FI_W3D_CMD_CLEAR) {
            ngi_d3d9_clear_3d(c->u.clear.clear_flags, c->u.clear.clear_bgra,
                              c->u.clear.clear_z, c->u.clear.has_scissor ? &c->u.clear.scissor : NULL);
        } else if (c->kind == FI_W3D_CMD_POLY || c->kind == FI_W3D_CMD_TRILIST) {
            if (c->u.poly.first_vert >= 0 &&
                c->u.poly.first_vert + c->u.poly.vert_count <= g_vpool_cnt) {
                Ngi3dCamSnapshot ccam = icam;
                ccam.fd         = c->fd;
                ccam.fade_mode  = c->fade_mode;
                ccam.fade_ratio = c->fade_ratio;
                ccam.f9c        = c->f9c;
                ccam.fa4        = c->fa4;
                memcpy(ccam.clip_rect, c->clip_rect, sizeof(ccam.clip_rect));
                const float *w0 = g_vpool + (size_t)c->u.poly.first_vert * 6u;
                const float *play_verts = w0;
                float tmp_verts[4 * 6];
                if (c->has_delta) {
                    if (back > 0.0f) {
                        ccam.view_pos[0] += back * c->delta[0];
                        ccam.view_pos[1] += back * c->delta[1];
                        ccam.view_pos[2] += back * c->delta[2];
                    }
                    g_fi_w3d_dyn_draws++;
                    if (c->u.poly.vert_count > 0) {
                        if (fabsf(c->delta[2]) > 0.1f && fabsf(c->delta[0]) < 0.01f && fabsf(c->delta[1]) < 0.01f)
                            g_fi_last_w3d_dyn_z = w0[2] - back * c->delta[2];
                        else if (c->delta[0] * c->delta[0] + c->delta[1] * c->delta[1] > 0.1f)
                            g_fi_last_w3d_proj_x = w0[0] - back * c->delta[0];
                    }
                } else if (c->kind == FI_W3D_CMD_POLY &&
                           c->u.poly.vdelta_idx >= 0 && c->u.poly.vdelta_idx < g_vdelta_cnt &&
                           c->u.poly.vert_count >= 3 && c->u.poly.vert_count <= 4) {
                    const FiW3dVertDeltas *vd = &g_vdelta_buf[g_vdelta_act_idx][c->u.poly.vdelta_idx];
                    float best_pos_d = 0.0f;
                    float best_uv_d = 0.0f;
                    float sample_pos = 0.0f;
                    float sample_uv = 0.0f;
                    for (int k = 0; k < c->u.poly.vert_count; ++k) {
                        const float *src = w0 + (size_t)k * 6u;
                        float *dst = tmp_verts + (size_t)k * 6u;
                        dst[0] = src[0] - back * vd->d[k][0];
                        dst[1] = src[1] - back * vd->d[k][1];
                        dst[2] = src[2] - back * vd->d[k][2];
                        dst[3] = src[3] - back * vd->d[k][3];
                        dst[4] = src[4] - back * vd->d[k][4];
                        dst[5] = src[5];
                        for (int a = 0; a < 3; ++a) {
                            float ad = fabsf(vd->d[k][a]);
                            if (ad > best_pos_d) {
                                best_pos_d = ad;
                                sample_pos = dst[a];
                            }
                        }
                        for (int a = 0; a < 2; ++a) {
                            float ad = fabsf(vd->d[k][3 + a]);
                            if (ad > best_uv_d) {
                                best_uv_d = ad;
                                sample_uv = dst[3 + a];
                            }
                        }
                    }
                    play_verts = tmp_verts;
                    g_fi_w3d_door_draws++;
                    if (best_pos_d > 0.1f)
                        g_fi_last_w3d_door_pos = sample_pos;
                    if (best_uv_d > 1e-4f)
                        g_fi_last_w3d_door_uv = sample_uv;
                }
                ngi_3d_replay_world_verts(&ccam,
                                          play_verts,
                                          c->u.poly.vert_count,
                                          (c->kind == FI_W3D_CMD_TRILIST) ? 1 : 0,
                                          c->u.poly.flags,
                                          c->u.poly.tex_ptr,
                                          c->u.poly.color_key0,
                                          c->u.poly.flat_col,
                                          c->u.poly.defer_alpha,
                                          g_rt_w, g_rt_h, g_lo_w, g_lo_h);
            }
        } else if (c->kind == FI_W3D_CMD_SPRITE) {
            Ngi3dCamSnapshot ccam = icam;
            ccam.fd         = c->fd;
            ccam.fade_mode  = c->fade_mode;
            ccam.fade_ratio = c->fade_ratio;
            ccam.f9c        = c->f9c;
            ccam.fa4        = c->fa4;
            memcpy(ccam.clip_rect, c->clip_rect, sizeof(ccam.clip_rect));
            if (c->has_delta) {
                if (back > 0.0f) {
                    ccam.view_pos[0] += back * c->delta[0];
                    ccam.view_pos[1] += back * c->delta[1];
                    ccam.view_pos[2] += back * c->delta[2];
                }
                g_fi_w3d_dyn_draws++;
            }
            ngi_3d_replay_world_sprite(&ccam, &c->u.spr.draw, g_rt_w, g_rt_h, g_lo_w, g_lo_h);
        } else if (c->kind == FI_W3D_CMD_SCREEN_RECT) {
            ngi_3d_replay_screen_rect(&c->u.rect.cam, c->u.rect.color_idx,
                                      c->u.rect.x0, c->u.rect.y0, c->u.rect.x1, c->u.rect.y1,
                                      g_rt_w, g_rt_h, g_lo_w, g_lo_h, c->u.rect.depth_z);
        } else if (c->kind == FI_W3D_CMD_SHADED_LINE) {
            g_fi_w3d_last_sline_pa = ((DWORD)c->u.sline.pal_idx << 8) | (DWORD)c->u.sline.alpha_u8;
            g_fi_w3d_sline_draws++;
            ngi_3d_replay_shaded_line(&c->u.sline.cam, c->u.sline.pal_idx, c->u.sline.alpha_u8,
                                      c->u.sline.x0, c->u.sline.y0, c->u.sline.x1, c->u.sline.y1,
                                      g_rt_w, g_rt_h, g_lo_w, g_lo_h);
        }
    }
}

BOOL frame_interp_w3d_commit_and_render(HWND hwnd, int rt_w, int rt_h, int lo_w, int lo_h)
{
    if (!hwnd || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return FALSE;

    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    if (!g_w3d_rec_has_draw) {
        g_w3d_rec_open = FALSE;
        g_w3d_rec_dirty = FALSE;
        LeaveCriticalSection(&g_fi_cs);
        return FALSE;
    }
    g_w3d_rec_open = FALSE;
    g_w3d_rec_dirty = FALSE;
    g_w3d_rec_has_draw = FALSE;
    refresh_target_period_locked();

    LARGE_INTEGER now_qpc;
    QueryPerformanceCounter(&now_qpc);

    /* Переключаем записанный буфер в активный без лишнего копирования */
    {
        FiW3dCmd *tc = g_w3d_cmds; g_w3d_cmds = g_w3d_rec_cmds; g_w3d_rec_cmds = tc;
        int tn = g_w3d_cnt;        g_w3d_cnt = g_w3d_rec_cnt;   g_w3d_rec_cnt = tn;
        int tcap = g_w3d_cap;      g_w3d_cap = g_w3d_rec_cap;   g_w3d_rec_cap = tcap;
        swap_active_vpool_locked();
        g_vdelta_act_idx ^= 1;
        g_vdelta_cnt = g_rec_vdelta_cnt;
        g_rec_vdelta_cnt = 0;
    }
    g_rt_w = rt_w;
    g_rt_h = rt_h;
    g_lo_w = lo_w;

    FiQuat q_new;
    float det_new = 1.0f;
    extract_viewmat_quat(g_w3d_rec_cam.view_mat, &q_new, &det_new);

    BOOL was_w3d = (g_active_mode == FI_MODE_WALK3D);
    if (was_w3d) {
        double dt = (double)(now_qpc.QuadPart - g_sim_start_qpc);
        double min_dt = 0.015 * (double)g_qpc_freq.QuadPart;
        double max_dt = 0.060 * (double)g_qpc_freq.QuadPart;
        if (g_sim_period_qpc <= 0.0) {
            ControlsConfig ccfg;
            controls_config_get(&ccfg);
            int wfps = (ccfg.walk3d_fps >= CTRL_WALK3D_FPS_MIN && ccfg.walk3d_fps <= CTRL_WALK3D_FPS_MAX)
                       ? ccfg.walk3d_fps : CTRL_WALK3D_FPS_DEFAULT;
            g_sim_period_qpc = (double)g_qpc_freq.QuadPart / (double)wfps;
        } else if (dt >= min_dt && dt <= max_dt) {
            g_sim_period_qpc = 0.8 * g_sim_period_qpc + 0.2 * dt;
        }
    } else {
        ControlsConfig ccfg;
        controls_config_get(&ccfg);
        int wfps = (ccfg.walk3d_fps >= CTRL_WALK3D_FPS_MIN && ccfg.walk3d_fps <= CTRL_WALK3D_FPS_MAX)
                   ? ccfg.walk3d_fps : CTRL_WALK3D_FPS_DEFAULT;
        g_sim_period_qpc = (double)g_qpc_freq.QuadPart / (double)wfps;
    }

    if (was_w3d && det_new == g_w3d_det_curr) {
        float dx = g_w3d_rec_cam.view_pos[0] - g_w3d_curr_cam.view_pos[0];
        float dy = g_w3d_rec_cam.view_pos[1] - g_w3d_curr_cam.view_pos[1];
        float dz = g_w3d_rec_cam.view_pos[2] - g_w3d_curr_cam.view_pos[2];
        float d2 = dx * dx + dy * dy + dz * dz;
        float qdot = fabsf(g_w3d_q_curr.w * q_new.w + g_w3d_q_curr.x * q_new.x +
                           g_w3d_q_curr.y * q_new.y + g_w3d_q_curr.z * q_new.z);
        if (d2 < 16000.0f * 16000.0f && qdot > 0.70f) {
            g_w3d_prev_cam = g_w3d_curr_cam;
            g_w3d_q_prev   = g_w3d_q_curr;
            g_w3d_det_prev = g_w3d_det_curr;
            g_w3d_has_prev = TRUE;
        } else {
            g_w3d_has_prev = FALSE;
        }
    } else {
        g_w3d_has_prev = FALSE;
    }

    g_w3d_curr_cam = g_w3d_rec_cam;
    g_w3d_q_curr   = q_new;
    g_w3d_det_curr = det_new;
    g_active_mode  = FI_MODE_WALK3D;
    g_sim_start_qpc = now_qpc.QuadPart;
    g_next_present_qpc = now_qpc.QuadPart + (LONGLONG)llround(g_frame_period_qpc);

    ngi_3d_sync_palette();
    BOOL ok = ngi_d3d9_begin_scene_3d(hwnd, (DWORD)rt_w, (DWORD)rt_h);
    if (ok)
        render_w3d_scene_locked(g_w3d_has_prev ? 0.0f : 1.0f);

    LeaveCriticalSection(&g_fi_cs);
    return ok;
}

/* ---------------- Space: запись и рендер ---------------- */

BOOL frame_interp_space_is_recording(void)
{
    return g_fi_cs_init && g_sp_rec_open;
}

BOOL frame_interp_space_has_pending_rec(void)
{
    return g_fi_cs_init && g_sp_rec_dirty;
}

void frame_interp_space_begin_rec(int rt_w, int rt_h, int lo_w, int lo_h)
{
    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    g_sp_rec_cnt = 0;
    g_rec_vpool_cnt = 0;
    g_sp_rec_open = TRUE;
    g_sp_rec_dirty = TRUE;
    g_rt_w = rt_w;
    g_rt_h = rt_h;
    g_lo_w = lo_w;
    g_lo_h = lo_h;
    LeaveCriticalSection(&g_fi_cs);
}

static void snapshot_space_curr_state_locked(void)
{
    g_sp_num_stars_curr = 0;
    if (ngi_3d_is_readable((const void *)PV(0x0044A81Cu)) &&
        ngi_3d_is_readable((const void *)G_CAM_PTS_ADDR)) {
        int nstars = G_NUM_STARS;
        if (nstars < 0) nstars = 0;
        if (nstars > FI_MAX_SPACE_STARS) nstars = FI_MAX_SPACE_STARS;
        const FiVec3Raw *pts = (const FiVec3Raw *)(uintptr_t)G_CAM_PTS_ADDR;
        if (nstars > 0 && ngi_3d_is_readable(pts)) {
            memcpy(g_sp_stars_curr, pts, (size_t)nstars * sizeof(FiVec3Raw));
            g_sp_num_stars_curr = nstars;
        }
    }

    memset(g_sp_objs_curr, 0, sizeof(g_sp_objs_curr));
    if (ngi_3d_is_readable((const void *)PV(0x0044A81Cu)) &&
        ngi_3d_is_readable((const void *)G_CAM_PTS_ADDR) &&
        ngi_3d_is_readable((const void *)G_SPACE_OBJ_ADDR)) {
        const FiVec3Raw *pts = (const FiVec3Raw *)(uintptr_t)G_CAM_PTS_ADDR;
        const BYTE *objs = (const BYTE *)(uintptr_t)G_SPACE_OBJ_ADDR;
        for (int i = 0; i < FI_MAX_SPACE_OBJS; ++i) {
            const BYTE *obj = objs + (size_t)i * 0x10Cu;
            if (!ngi_3d_is_readable(obj))
                break;
            if (obj[0] == 0u)
                continue;
            float radius = *(const float *)(obj + 0x10u);
            int pt_idx   = *(const int   *)(obj + 0x18u);
            float dist   = *(const float *)(obj + 0x40u);
            if (radius > 0.0f && (dist > 1e-4f || obj[1] == 15u) && pt_idx >= 0 && pt_idx < 4096 &&
                ngi_3d_is_readable(pts + pt_idx)) {
                const FiVec3Raw *pt = pts + pt_idx;
                if (fabsf(pt->x) < 1e8f && fabsf(pt->y) < 1e8f && fabsf(pt->z) < 1e8f) {
                    g_sp_objs_curr[i].valid  = TRUE;
                    g_sp_objs_curr[i].otype  = obj[1];
                    g_sp_objs_curr[i].pt[0]  = pt->x;
                    g_sp_objs_curr[i].pt[1]  = pt->y;
                    g_sp_objs_curr[i].pt[2]  = pt->z;
                    g_sp_objs_curr[i].radius = radius;
                }
            }
        }
    }
}

static BOOL solve_space_back_rotation_locked(FiMat3 *out_R_back, FiQuat *out_q_back)
{
    int n = (g_sp_num_stars_curr < g_sp_num_stars_prev) ? g_sp_num_stars_curr : g_sp_num_stars_prev;
    if (n < 2)
        return FALSE;

    typedef struct { float u[3], v[3]; } StarPair;
    StarPair valid[64];
    int vcnt = 0;
    for (int i = 0; i < n && vcnt < 64; ++i) {
        float u[3] = { g_sp_stars_curr[i].x, g_sp_stars_curr[i].y, g_sp_stars_curr[i].z };
        float v[3] = { g_sp_stars_prev[i].x, g_sp_stars_prev[i].y, g_sp_stars_prev[i].z };
        if (!vec3_normalize(u) || !vec3_normalize(v))
            continue;
        memcpy(valid[vcnt].u, u, sizeof(u));
        memcpy(valid[vcnt].v, v, sizeof(v));
        vcnt++;
    }
    if (vcnt < 2)
        return FALSE;

    int best_i = -1, best_j = -1;
    float best_sin = 0.25f;
    for (int i = 0; i < vcnt; ++i) {
        for (int j = i + 1; j < vcnt; ++j) {
            float cu[3];
            vec3_cross(valid[i].u, valid[j].u, cu);
            float su = sqrtf(vec3_dot(cu, cu));
            if (su <= best_sin)
                continue;
            float cv[3];
            vec3_cross(valid[i].v, valid[j].v, cv);
            float sv = sqrtf(vec3_dot(cv, cv));
            if (sv <= 0.20f)
                continue;
            float du = vec3_dot(valid[i].u, valid[j].u);
            float dv = vec3_dot(valid[i].v, valid[j].v);
            if (fabsf(du - dv) > 0.025f)
                continue;
            best_sin = su;
            best_i = i;
            best_j = j;
        }
    }
    if (best_i < 0)
        return FALSE;

    float e0[3], e1[3], e2[3];
    float f0[3], f1[3], f2[3];
    memcpy(e0, valid[best_i].u, sizeof(e0));
    memcpy(f0, valid[best_i].v, sizeof(f0));
    vec3_cross(valid[best_i].u, valid[best_j].u, e1);
    vec3_cross(valid[best_i].v, valid[best_j].v, f1);
    if (!vec3_normalize(e1) || !vec3_normalize(f1))
        return FALSE;
    vec3_cross(e0, e1, e2);
    vec3_cross(f0, f1, f2);

    /* R_back = F * E^T, так чтобы R_back * e_k = f_k */
    FiMat3 R;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            R.m[row * 3 + col] = f0[row] * e0[col] + f1[row] * e1[col] + f2[row] * e2[col];
        }
    }

    /* Кросс-проверка 3-й звездой (если есть >= 3) */
    if (vcnt >= 3) {
        int chk = 0;
        for (int k = 0; k < vcnt; ++k) {
            if (k == best_i || k == best_j)
                continue;
            const float *u = valid[k].u;
            const float *v = valid[k].v;
            float ru[3] = {
                R.m[0] * u[0] + R.m[1] * u[1] + R.m[2] * u[2],
                R.m[3] * u[0] + R.m[4] * u[1] + R.m[5] * u[2],
                R.m[6] * u[0] + R.m[7] * u[1] + R.m[8] * u[2]
            };
            if (vec3_dot(ru, v) < 0.99f)
                return FALSE;
            if (++chk >= 3)
                break;
        }
    }

    *out_R_back = R;
    *out_q_back = mat3_to_quat(&R);
    return TRUE;
}

static int find_matching_space_obj_for_cam_poly(const float *cam_6f, int nverts)
{
    if (!cam_6f || nverts <= 0)
        return -1;
    if (!ngi_3d_is_readable((const void *)PV(0x0044A81Cu)) ||
        !ngi_3d_is_readable((const void *)G_CAM_PTS_ADDR) ||
        !ngi_3d_is_readable((const void *)G_SPACE_OBJ_ADDR))
        return -1;

    float sx = 0.0f, sy = 0.0f, sz = 0.0f;
    for (int i = 0; i < nverts; ++i) {
        const float *c = cam_6f + (size_t)i * 6u;
        sx += c[0];
        sy -= c[1]; /* переводим Y-up camera space в Y-down ParkanCamPt */
        sz += c[2];
    }
    float inv = 1.0f / (float)nverts;
    float cx = sx * inv, cy = sy * inv, cz = sz * inv;

    const FiVec3Raw *pts = (const FiVec3Raw *)(uintptr_t)G_CAM_PTS_ADDR;
    const BYTE *objs = (const BYTE *)(uintptr_t)G_SPACE_OBJ_ADDR;

    int best_idx = -1;
    float best_d2 = 1e30f;
    for (int i = 0; i < FI_MAX_SPACE_OBJS; ++i) {
        const BYTE *obj = objs + (size_t)i * 0x10Cu;
        if (!ngi_3d_is_readable(obj))
            break;
        if (obj[0] == 0u || (obj[1] != 2u && obj[1] != 15u))
            continue;
        float radius = *(const float *)(obj + 0x10u);
        int pt_idx   = *(const int   *)(obj + 0x18u);
        float dist   = *(const float *)(obj + 0x40u);
        if (!(radius > 0.0f && dist > 1e-4f) || pt_idx < 0 || pt_idx >= 4096 ||
            !ngi_3d_is_readable(pts + pt_idx))
            continue;
        const FiVec3Raw *pt = pts + pt_idx;
        float dx = cx - pt->x;
        float dy = cy - pt->y;
        float dz = cz - pt->z;
        float d2 = dx * dx + dy * dy + dz * dz;
        float lim = radius * 3.0f;
        if (lim < 500.0f) lim = 500.0f;
        if (d2 <= lim * lim && d2 < best_d2) {
            best_d2 = d2;
            best_idx = i;
        }
    }
    return best_idx;
}

void frame_interp_space_record_clear(const void *vrt, int color_idx, uint32_t z_bits, int flags,
                                     int rt_w, int rt_h, int lo_w, int lo_h)
{
    if (!vrt || !ngi_3d_is_readable(vrt) || lo_w <= 0 || lo_h <= 0)
        return;
    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    if (!g_sp_rec_open) {
        g_sp_rec_cnt = 0;
        g_rec_vpool_cnt = 0;
        g_sp_rec_open = TRUE;
    }
    g_sp_rec_dirty = TRUE;
    g_rt_w = rt_w;
    g_rt_h = rt_h;
    g_lo_w = lo_w;
    g_lo_h = lo_h;

    FiSpaceCmd *cmd = alloc_sp_rec_cmd();
    if (cmd) {
        const BYTE *v3d = (const BYTE *)vrt;
        cmd->kind = FI_SP_CMD_CLEAR;
        ngi_3d_snapshot_cam(vrt, &cmd->cam);
        cmd->u.clear.clear_flags = (DWORD)flags;
        cmd->u.clear.clear_bgra = (color_idx == 0) ? 0xFF000000u : ngi_d3d9_get_palette_bgra((BYTE)color_idx);
        float cz = 1.0f;
        memcpy(&cz, &z_bits, sizeof(float));
        cmd->u.clear.clear_z = cz;

        int vx0 = *(const int *)(v3d + 0x5Cu);
        int vy0 = *(const int *)(v3d + 0x60u);
        int vx1 = *(const int *)(v3d + 0x64u);
        int vy1 = *(const int *)(v3d + 0x68u);
        if (vx0 <= 0 && vy0 <= 0 && vx1 >= lo_w - 1 && vy1 >= lo_h - 1) {
            cmd->u.clear.has_scissor = FALSE;
        } else {
            RECT *rc = &cmd->u.clear.scissor;
            rc->left   = (int)(((LONGLONG)vx0 * rt_w) / lo_w);
            rc->top    = (int)(((LONGLONG)vy0 * rt_h) / lo_h);
            rc->right  = (int)(((LONGLONG)(vx1 + 1) * rt_w + lo_w - 1) / lo_w);
            rc->bottom = (int)(((LONGLONG)(vy1 + 1) * rt_h + lo_h - 1) / lo_h);
            if (rc->left < 0) rc->left = 0;
            if (rc->top < 0) rc->top = 0;
            if (rc->right > rt_w) rc->right = rt_w;
            if (rc->bottom > rt_h) rc->bottom = rt_h;
            cmd->u.clear.has_scissor = TRUE;
        }
    }
    LeaveCriticalSection(&g_fi_cs);
}

void frame_interp_space_record_primitive(const void *vrt, int obj_idx,
                                         const void *verts, int nverts,
                                         int color, const void *material, int flags,
                                         int defer_alpha,
                                         int rt_w, int rt_h, int lo_w, int lo_h)
{
    if (!vrt || !verts || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;
    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    if (!g_sp_rec_open) {
        g_sp_rec_cnt = 0;
        g_rec_vpool_cnt = 0;
        g_sp_rec_open = TRUE;
    }
    g_sp_rec_dirty = TRUE;
    g_rt_w = rt_w;
    g_rt_h = rt_h;
    g_lo_w = lo_w;
    g_lo_h = lo_h;

    Ngi3dCamSnapshot cam;
    ngi_3d_snapshot_cam(vrt, &cam);
    float cam_pts[64 * 6];
    Ngi3dExtractedDraw draw;
    if (ngi_3d_extract_space_poly(vrt, &cam, verts, nverts, color, material, flags,
                                  defer_alpha, cam_pts, 64, &draw)) {
        int resolved_oid = (obj_idx >= 0 && obj_idx < FI_MAX_SPACE_OBJS)
            ? obj_idx
            : find_matching_space_obj_for_cam_poly(cam_pts, draw.vert_count);
        int first = push_rec_verts(cam_pts, draw.vert_count);
        if (first >= 0) {
            FiSpaceCmd *cmd = alloc_sp_rec_cmd();
            if (cmd) {
                cmd->kind = FI_SP_CMD_POLY;
                cmd->cam = cam;
                cmd->u.poly.obj_idx     = resolved_oid;
                cmd->u.poly.first_vert  = first;
                cmd->u.poly.vert_count  = draw.vert_count;
                cmd->u.poly.flags       = draw.flags;
                cmd->u.poly.tex_ptr     = draw.tex_ptr;
                cmd->u.poly.color_key0  = draw.color_key0;
                cmd->u.poly.flat_col    = draw.flat_col;
                cmd->u.poly.defer_alpha = draw.defer_alpha;
            }
        }
    }
    LeaveCriticalSection(&g_fi_cs);
}

void frame_interp_space_record_billboard(const void *vrt, int obj_idx, const void *ngb, DWORD raw_dim,
                                         int lo_x, int lo_y, int lo_w_box, int lo_h_box,
                                         int flip_w, int flip_h, int frame_idx, const float *rot_vec2,
                                         int use_fade, int rt_w, int rt_h, int lo_w, int lo_h)
{
    if (!vrt || !ngb || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;
    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    if (!g_sp_rec_open) {
        g_sp_rec_cnt = 0;
        g_rec_vpool_cnt = 0;
        g_sp_rec_open = TRUE;
    }
    g_sp_rec_dirty = TRUE;
    g_rt_w = rt_w;
    g_rt_h = rt_h;
    g_lo_w = lo_w;
    g_lo_h = lo_h;

    FiSpaceCmd *cmd = alloc_sp_rec_cmd();
    if (cmd) {
        cmd->kind = FI_SP_CMD_BILLBOARD;
        ngi_3d_snapshot_cam(vrt, &cmd->cam);
        cmd->u.bb.obj_idx  = obj_idx;
        cmd->u.bb.lo_x     = lo_x;
        cmd->u.bb.lo_y     = lo_y;
        cmd->u.bb.lo_w_box = lo_w_box;
        cmd->u.bb.lo_h_box = lo_h_box;
        cmd->u.bb.flip_w   = (flip_w != 0);
        cmd->u.bb.flip_h   = (flip_h != 0);
        cmd->u.bb.ngb      = ngb;
        cmd->u.bb.raw_dim  = raw_dim;
        cmd->u.bb.frame_idx = frame_idx;
        if (rot_vec2 && raw_dim > 0u) {
            cmd->u.bb.rot_vec2[0] = rot_vec2[0];
            cmd->u.bb.rot_vec2[1] = rot_vec2[1];
            cmd->u.bb.has_rot = TRUE;
        }
        cmd->u.bb.use_fade = use_fade;
        cmd->u.bb.center_x = ngi_3d_is_readable((const void *)PV(0x0049E5C8u)) ? G_CENTER_X : 320;
        cmd->u.bb.center_y = ngi_3d_is_readable((const void *)PV(0x0049E5CCu)) ? G_CENTER_Y : 240;
        cmd->u.bb.shake_y  = ngi_3d_is_readable((const void *)PV(0x004AA140u)) ? G_SHAKE_Y : 0;

        if (obj_idx >= 0 && obj_idx < FI_MAX_SPACE_OBJS &&
            ngi_3d_is_readable((const void *)G_CAM_PTS_ADDR) &&
            ngi_3d_is_readable((const void *)G_SPACE_OBJ_ADDR)) {
            const BYTE *obj = (const BYTE *)(uintptr_t)(G_SPACE_OBJ_ADDR + (size_t)obj_idx * 0x10Cu);
            if (obj[0] != 0u) {
                int pt_idx = *(const int *)(obj + 0x18u);
                const FiVec3Raw *pts = (const FiVec3Raw *)(uintptr_t)G_CAM_PTS_ADDR;
                if (pt_idx >= 0 && pt_idx < 4096 && ngi_3d_is_readable(pts + pt_idx)) {
                    const FiVec3Raw *pt = pts + pt_idx;
                    float radius = *(const float *)(obj + 0x10u);
                    float dist   = *(const float *)(obj + 0x40u);
                    if (pt->z > 1e-4f && dist > 1e-4f && radius > 0.0f) {
                        float len_pt = sqrtf(pt->x * pt->x + pt->y * pt->y + pt->z * pt->z);
                        cmd->u.bb.has_cam_pt = TRUE;
                        cmd->u.bb.cam_pt[0]  = pt->x;
                        cmd->u.bb.cam_pt[1]  = pt->y;
                        cmd->u.bb.cam_pt[2]  = pt->z;
                        cmd->u.bb.radius     = radius;
                        cmd->u.bb.dist_ratio = (len_pt > 1e-4f) ? (dist / len_pt) : 1.0f;
                    }
                }
            }
        }
    }
    LeaveCriticalSection(&g_fi_cs);
}

void frame_interp_space_record_star(const void *vrt, int star_idx, int color, int lo_x, int lo_y,
                                    int rt_w, int rt_h, int lo_w, int lo_h)
{
    if (!vrt || color == 0 || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;
    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    if (!g_sp_rec_open) {
        g_sp_rec_cnt = 0;
        g_rec_vpool_cnt = 0;
        g_sp_rec_open = TRUE;
    }
    g_sp_rec_dirty = TRUE;
    g_rt_w = rt_w;
    g_rt_h = rt_h;
    g_lo_w = lo_w;
    g_lo_h = lo_h;

    FiSpaceCmd *cmd = alloc_sp_rec_cmd();
    if (cmd) {
        cmd->kind = FI_SP_CMD_STAR;
        ngi_3d_snapshot_cam(vrt, &cmd->cam);
        cmd->u.star.star_idx = star_idx;
        cmd->u.star.lo_x     = lo_x;
        cmd->u.star.lo_y     = lo_y;
        cmd->u.star.color    = color;
        cmd->u.star.center_x = ngi_3d_is_readable((const void *)PV(0x0049E5C8u)) ? G_CENTER_X : 320;
        cmd->u.star.center_y = ngi_3d_is_readable((const void *)PV(0x0049E5CCu)) ? G_CENTER_Y : 240;
        cmd->u.star.shake_y  = ngi_3d_is_readable((const void *)PV(0x004AA140u)) ? G_SHAKE_Y : 0;

        if (star_idx >= 0 && ngi_3d_is_readable((const void *)PV(0x0044A81Cu)) &&
            star_idx < G_NUM_STARS && ngi_3d_is_readable((const void *)G_CAM_PTS_ADDR)) {
            const FiVec3Raw *pt = (const FiVec3Raw *)(uintptr_t)G_CAM_PTS_ADDR + star_idx;
            if (pt->z > 1e-4f) {
                cmd->u.star.has_cam_pt = TRUE;
                cmd->u.star.cam_pt[0]  = pt->x;
                cmd->u.star.cam_pt[1]  = pt->y;
                cmd->u.star.cam_pt[2]  = pt->z;
            }
        }

        BYTE sz = ngi_3d_is_readable((const void *)G_STAR_SIZE_ADDR)
            ? *(const BYTE *)(uintptr_t)(G_STAR_SIZE_ADDR + (uintptr_t)star_idx)
            : 1u;
        const void *glow_ngb = NULL;
        float half_off = 0.0f;
        if (sz == 3u) {
            glow_ngb = *(void *const *)(uintptr_t)(color < 0x37 ? G_STAR_NGB_S3_0 : G_STAR_NGB_S3_1);
            half_off = 3.0f;
        } else if (sz == 2u) {
            glow_ngb = *(void *const *)(uintptr_t)(color < 0x37 ? G_STAR_NGB_S2_0 : G_STAR_NGB_S2_1);
            half_off = 2.0f;
        }
        if (glow_ngb && ngi_3d_is_readable(glow_ngb)) {
            const int16_t *nbb = (const int16_t *)glow_ngb;
            cmd->u.star.glow_ngb = glow_ngb;
            cmd->u.star.half_off = half_off;
            cmd->u.star.nw = (float)(nbb[2] - nbb[0] + 1);
            cmd->u.star.nh = (float)(nbb[3] - nbb[1] + 1);
        }
    }
    LeaveCriticalSection(&g_fi_cs);
}

void frame_interp_space_record_screen_rect(const void *vrt, int color_idx,
                                           int x0, int y0, int x1, int y1,
                                           int rt_w, int rt_h, int lo_w, int lo_h, float depth_z)
{
    if (!vrt || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;
    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    if (!g_sp_rec_open) {
        g_sp_rec_cnt = 0;
        g_rec_vpool_cnt = 0;
        g_sp_rec_open = TRUE;
    }
    g_sp_rec_dirty = TRUE;
    g_rt_w = rt_w;
    g_rt_h = rt_h;
    g_lo_w = lo_w;
    g_lo_h = lo_h;

    FiSpaceCmd *cmd = alloc_sp_rec_cmd();
    if (cmd) {
        cmd->kind = FI_SP_CMD_SCREEN_RECT;
        ngi_3d_snapshot_cam(vrt, &cmd->cam);
        cmd->u.rect.color_idx = color_idx;
        cmd->u.rect.x0 = x0; cmd->u.rect.y0 = y0;
        cmd->u.rect.x1 = x1; cmd->u.rect.y1 = y1;
        cmd->u.rect.depth_z = depth_z;
    }
    LeaveCriticalSection(&g_fi_cs);
}

void frame_interp_space_record_target_box(const void *vrt, int is_star, int target_idx,
                                          int color_idx,
                                          int lo_x0, int lo_y0, int lo_x1, int lo_y1,
                                          int lock_anim, int rt_w, int rt_h, int lo_w, int lo_h)
{
    if (!vrt || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;
    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    if (!g_sp_rec_open) {
        g_sp_rec_cnt = 0;
        g_rec_vpool_cnt = 0;
        g_sp_rec_open = TRUE;
    }
    g_sp_rec_dirty = TRUE;
    g_rt_w = rt_w;
    g_rt_h = rt_h;
    g_lo_w = lo_w;
    g_lo_h = lo_h;

    FiSpaceCmd *cmd = alloc_sp_rec_cmd();
    if (cmd) {
        cmd->kind = FI_SP_CMD_TARGET_BOX;
        ngi_3d_snapshot_cam(vrt, &cmd->cam);
        cmd->u.tbox.color_idx  = color_idx;
        cmd->u.tbox.is_star    = (is_star != 0);
        cmd->u.tbox.target_idx = target_idx;
        cmd->u.tbox.lo_x0      = lo_x0;
        cmd->u.tbox.lo_y0      = lo_y0;
        cmd->u.tbox.lo_x1      = lo_x1;
        cmd->u.tbox.lo_y1      = lo_y1;
        cmd->u.tbox.lock_anim  = lock_anim;
        cmd->u.tbox.center_x   = ngi_3d_is_readable((const void *)PV(0x0049E5C8u)) ? G_CENTER_X : 320;
        cmd->u.tbox.center_y   = ngi_3d_is_readable((const void *)PV(0x0049E5CCu)) ? G_CENTER_Y : 240;
        cmd->u.tbox.shake_y    = ngi_3d_is_readable((const void *)PV(0x004AA140u)) ? G_SHAKE_Y : 0;

        cmd->u.tbox.vp_l = ngi_3d_is_readable((const void *)PV(0x0049DBB8u))
            ? *(const int *)PV(0x0049DBB8u) : 0;
        cmd->u.tbox.vp_r = ngi_3d_is_readable((const void *)PV(0x0049DBBCu))
            ? *(const int *)PV(0x0049DBBCu) : lo_w;
        cmd->u.tbox.vp_t = ngi_3d_is_readable((const void *)PV(0x0049DBC4u))
            ? *(const int *)PV(0x0049DBC4u) : 0;
        cmd->u.tbox.vp_b = ngi_3d_is_readable((const void *)PV(0x0049DBC8u))
            ? *(const int *)PV(0x0049DBC8u) : lo_h;

        if (is_star) {
            if (target_idx >= 0 && ngi_3d_is_readable((const void *)PV(0x0044A81Cu)) &&
                target_idx < G_NUM_STARS && ngi_3d_is_readable((const void *)G_CAM_PTS_ADDR)) {
                const FiVec3Raw *pt = (const FiVec3Raw *)(uintptr_t)G_CAM_PTS_ADDR + target_idx;
                if (pt->z > 1e-4f) {
                    BYTE sz = ngi_3d_is_readable((const void *)G_STAR_SIZE_ADDR)
                        ? *(const BYTE *)(uintptr_t)(G_STAR_SIZE_ADDR + (uintptr_t)target_idx)
                        : 1u;
                    cmd->u.tbox.has_cam_pt = TRUE;
                    cmd->u.tbox.cam_pt[0]  = pt->x;
                    cmd->u.tbox.cam_pt[1]  = pt->y;
                    cmd->u.tbox.cam_pt[2]  = pt->z;
                    cmd->u.tbox.radius     = (sz >= 1u) ? (float)sz : 1.0f;
                    cmd->u.tbox.dist_ratio = 1.0f;
                }
            }
        } else if (target_idx >= 0 && target_idx < FI_MAX_SPACE_OBJS &&
                   ngi_3d_is_readable((const void *)G_CAM_PTS_ADDR) &&
                   ngi_3d_is_readable((const void *)G_SPACE_OBJ_ADDR)) {
            const BYTE *obj = (const BYTE *)(uintptr_t)(G_SPACE_OBJ_ADDR + (size_t)target_idx * 0x10Cu);
            if (obj[0] != 0u) {
                int pt_idx = *(const int *)(obj + 0x18u);
                const FiVec3Raw *pts = (const FiVec3Raw *)(uintptr_t)G_CAM_PTS_ADDR;
                if (pt_idx >= 0 && pt_idx < 4096 && ngi_3d_is_readable(pts + pt_idx)) {
                    const FiVec3Raw *pt = pts + pt_idx;
                    float radius = *(const float *)(obj + 0x10u);
                    float dist   = *(const float *)(obj + 0x40u);
                    if (pt->z > 1e-4f && dist > 1e-4f && radius > 0.0f) {
                        float len_pt = sqrtf(pt->x * pt->x + pt->y * pt->y + pt->z * pt->z);
                        cmd->u.tbox.has_cam_pt = TRUE;
                        cmd->u.tbox.cam_pt[0]  = pt->x;
                        cmd->u.tbox.cam_pt[1]  = pt->y;
                        cmd->u.tbox.cam_pt[2]  = pt->z;
                        cmd->u.tbox.radius     = radius;
                        cmd->u.tbox.dist_ratio = (len_pt > 1e-4f) ? (dist / len_pt) : 1.0f;
                    }
                }
            }
        }
    }
    LeaveCriticalSection(&g_fi_cs);
}

void frame_interp_space_record_target_icon(const void *vrt, int obj_idx, const void *ngb,
                                           int rt_w, int rt_h, int lo_w, int lo_h)
{
    if (!vrt || !ngb || !ngi_3d_is_readable(ngb) || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return;

    const int16_t *nbb = (const int16_t *)ngb;
    int nw = (int)nbb[2] - (int)nbb[0] + 1;
    int nh = (int)nbb[3] - (int)nbb[1] + 1;
    if (nw <= 0 || nh <= 0 || nw > 256 || nh > 256)
        return;

    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    if (!g_sp_rec_open) {
        g_sp_rec_cnt = 0;
        g_rec_vpool_cnt = 0;
        g_sp_rec_open = TRUE;
    }
    g_sp_rec_dirty = TRUE;
    g_rt_w = rt_w;
    g_rt_h = rt_h;
    g_lo_w = lo_w;
    g_lo_h = lo_h;

    FiSpaceCmd *cmd = alloc_sp_rec_cmd();
    if (cmd) {
        cmd->kind = FI_SP_CMD_TARGET_ICON;
        ngi_3d_snapshot_cam(vrt, &cmd->cam);
        cmd->u.ticon.obj_idx  = obj_idx;
        cmd->u.ticon.ngb      = ngb;
        cmd->u.ticon.nw       = (float)nw;
        cmd->u.ticon.nh       = (float)nh;
        cmd->u.ticon.lo_x     = (int)nbb[0];
        cmd->u.ticon.lo_y     = (int)nbb[1];
        cmd->u.ticon.center_x = ngi_3d_is_readable((const void *)PV(0x0049E5C8u)) ? G_CENTER_X : 320;
        cmd->u.ticon.center_y = ngi_3d_is_readable((const void *)PV(0x0049E5CCu)) ? G_CENTER_Y : 240;
        cmd->u.ticon.shake_y  = ngi_3d_is_readable((const void *)PV(0x004AA140u)) ? G_SHAKE_Y : 0;

        if (obj_idx >= 0 && obj_idx < FI_MAX_SPACE_OBJS &&
            ngi_3d_is_readable((const void *)G_CAM_PTS_ADDR) &&
            ngi_3d_is_readable((const void *)G_SPACE_OBJ_ADDR)) {
            const BYTE *obj = (const BYTE *)(uintptr_t)(G_SPACE_OBJ_ADDR + (size_t)obj_idx * 0x10Cu);
            if (obj[0] != 0u) {
                int pt_idx = *(const int *)(obj + 0x18u);
                const FiVec3Raw *pts = (const FiVec3Raw *)(uintptr_t)G_CAM_PTS_ADDR;
                if (pt_idx >= 0 && pt_idx < 4096 && ngi_3d_is_readable(pts + pt_idx)) {
                    const FiVec3Raw *pt = pts + pt_idx;
                    if (pt->z > 1e-4f) {
                        cmd->u.ticon.has_cam_pt = TRUE;
                        cmd->u.ticon.cam_pt[0]  = pt->x;
                        cmd->u.ticon.cam_pt[1]  = pt->y;
                        cmd->u.ticon.cam_pt[2]  = pt->z;
                    }
                }
            }
        }
    }
    LeaveCriticalSection(&g_fi_cs);
}

static void render_space_scene_locked(float alpha)
{
    FiMat3 R_sub;
    BOOL use_interp = (g_sp_has_prev && alpha < 0.9999f);
    float t_interp = 1.0f;
    float u = 0.0f;
    if (use_interp) {
        t_interp = (alpha < 0.0f) ? 0.0f : (alpha > 1.0f ? 1.0f : alpha);
        u = 1.0f - t_interp;
        FiQuat q_id = { 1.0f, 0.0f, 0.0f, 0.0f };
        FiQuat q_sub = quat_slerp(g_sp_q_back, q_id, t_interp);
        quat_to_mat3(q_sub, &R_sub);
    }

    double sy = (double)g_rt_h / 480.0;
    double sx = (double)g_rt_w / (double)g_lo_w;
    double f_hi = 639.0 * sy;

    for (int i = 0; i < g_sp_cnt; ++i) {
        const FiSpaceCmd *c = &g_sp_cmds[i];
        if (c->kind == FI_SP_CMD_CLEAR) {
            ngi_d3d9_clear_3d(c->u.clear.clear_flags, c->u.clear.clear_bgra,
                              c->u.clear.clear_z, c->u.clear.has_scissor ? &c->u.clear.scissor : NULL);
        } else if (c->kind == FI_SP_CMD_STAR) {
            float fx, fy;
            BOOL ok_pt = FALSE;
            if (c->u.star.has_cam_pt) {
                float px = c->u.star.cam_pt[0], py = c->u.star.cam_pt[1], pz = c->u.star.cam_pt[2];
                if (use_interp) {
                    float rx = R_sub.m[0] * px + R_sub.m[1] * py + R_sub.m[2] * pz;
                    float ry = R_sub.m[3] * px + R_sub.m[4] * py + R_sub.m[5] * pz;
                    float rz = R_sub.m[6] * px + R_sub.m[7] * py + R_sub.m[8] * pz;
                    px = rx; py = ry; pz = rz;
                }
                if (pz <= 1e-4f)
                    continue;
                double cx_hi = ((double)c->u.star.center_x + 0.5) * sx - 0.5;
                double cy_hi = ((double)c->u.star.center_y + 0.5) * sy - 0.5;
                fx = (float)(cx_hi + (double)px * (f_hi / (double)pz));
                fy = (float)(cy_hi + (double)py * (f_hi / (double)pz) + (double)c->u.star.shake_y * sy);
                ok_pt = TRUE;
            }
            if (!ok_pt) {
                fx = (float)(((double)c->u.star.lo_x + 0.5) * sx - 0.5);
                fy = (float)(((double)c->u.star.lo_y + 0.5) * sy - 0.5);
            }

            if (c->u.star.glow_ngb && ngi_3d_is_readable(c->u.star.glow_ngb)) {
                float star_sc = ((float)sy > 1.5f) ? (float)(sy * 0.45) : 1.0f;
                ngi_3d_replay_ngb_quad(&c->cam, c->u.star.glow_ngb, 0u,
                                       fx - c->u.star.half_off * star_sc,
                                       fy - c->u.star.half_off * star_sc,
                                       c->u.star.nw * star_sc, c->u.star.nh * star_sc,
                                       0, NULL, g_rt_w, g_rt_h, g_lo_w, g_lo_h, 1);
            } else {
                float p_half = ((float)sy > 1.5f) ? (float)(sy * 0.28) : 0.65f;
                ngi_3d_replay_star_point(&c->cam, c->u.star.color, fx, fy, p_half, p_half,
                                         g_rt_w, g_rt_h, g_lo_w, g_lo_h);
            }
        } else if (c->kind == FI_SP_CMD_BILLBOARD) {
            if (!c->u.bb.ngb || !ngi_3d_is_readable(c->u.bb.ngb))
                continue;
            float hx, hy, hw, hh;
            BOOL ok_pt = FALSE;
            if (c->u.bb.has_cam_pt) {
                float px = c->u.bb.cam_pt[0], py = c->u.bb.cam_pt[1], pz = c->u.bb.cam_pt[2];
                if (use_interp) {
                    int oid = c->u.bb.obj_idx;
                    if (oid >= 0 && oid < FI_MAX_SPACE_OBJS && g_sp_obj_delta_valid[oid]) {
                        px -= u * g_sp_obj_delta[oid][0];
                        py -= u * g_sp_obj_delta[oid][1];
                        pz -= u * g_sp_obj_delta[oid][2];
                    }
                    float rx = R_sub.m[0] * px + R_sub.m[1] * py + R_sub.m[2] * pz;
                    float ry = R_sub.m[3] * px + R_sub.m[4] * py + R_sub.m[5] * pz;
                    float rz = R_sub.m[6] * px + R_sub.m[7] * py + R_sub.m[8] * pz;
                    px = rx; py = ry; pz = rz;
                }
                if (pz <= 1e-4f)
                    continue;
                float len_p = sqrtf(px * px + py * py + pz * pz);
                float dist = len_p * c->u.bb.dist_ratio;
                if (dist <= 1e-4f)
                    continue;
                double cx_hi = ((double)c->u.bb.center_x + 0.5) * sx - 0.5;
                double cy_hi = ((double)c->u.bb.center_y + 0.5) * sy - 0.5;
                double sx_c = cx_hi + (double)px * (f_hi / (double)pz);
                double sy_c = cy_hi + (double)py * (f_hi / (double)pz) + (double)c->u.bb.shake_y * sy;
                double r_hi_d = (double)c->u.bb.radius * (f_hi / (double)dist);
                if (r_hi_d < 1.0) r_hi_d = 1.0;
                hx = (float)(sx_c - r_hi_d);
                hy = (float)(sy_c - r_hi_d);
                hw = (float)(2.0 * r_hi_d + 1.0);
                hh = (float)(2.0 * r_hi_d + 1.0);
                ok_pt = TRUE;
            }
            if (!ok_pt) {
                int x0 = (int)floor((double)c->u.bb.lo_x * sx + 0.5);
                int y0 = (int)floor((double)c->u.bb.lo_y * sy + 0.5);
                int w0 = (int)floor((double)c->u.bb.lo_w_box * sx + 0.5);
                int h0 = (int)floor((double)c->u.bb.lo_h_box * sy + 0.5);
                if (w0 < 1) w0 = 1;
                if (h0 < 1) h0 = 1;
                hx = (float)x0; hy = (float)y0; hw = (float)w0; hh = (float)h0;
            }
            if (c->u.bb.flip_w) hw = -hw;
            if (c->u.bb.flip_h) hh = -hh;
            const float *rot_use = NULL;
            float rot_interp[2];
            if (c->u.bb.has_rot) {
                rot_interp[0] = c->u.bb.rot_vec2[0];
                rot_interp[1] = c->u.bb.rot_vec2[1];
                if (use_interp) {
                    int oid = c->u.bb.obj_idx;
                    BOOL used_prev = FALSE;
                    if (oid >= 0 && oid < FI_MAX_SPACE_OBJS && g_sp_rot_prev_valid[oid]) {
                        float r0p = g_sp_rot_prev[oid][0];
                        float r1p = g_sp_rot_prev[oid][1];
                        float r0c = rot_interp[0];
                        float r1c = rot_interp[1];
                        float dot = r0p * r0c + r1p * r1c;
                        float crs = r0p * r1c - r1p * r0c;
                        float dth = atan2f(crs, dot);
                        if (fabsf(dth) < 0.7f) {
                            float a = dth * t_interp;
                            float ca = cosf(a), sa = sinf(a);
                            rot_interp[0] = r0p * ca - r1p * sa;
                            rot_interp[1] = r0p * sa + r1p * ca;
                            used_prev = TRUE;
                        }
                    }
                    if (!used_prev) {
                        /* Фолбэк (первый тик видимости или скачок фазы): крутим на угол крена R_sub */
                        float roll_b = atan2f(R_sub.m[3], R_sub.m[0]);
                        float cb = cosf(roll_b), sb = sinf(roll_b);
                        float r0c = rot_interp[0], r1c = rot_interp[1];
                        rot_interp[0] = r0c * cb + r1c * sb;
                        rot_interp[1] = -r0c * sb + r1c * cb;
                    }
                    float rlen = sqrtf(rot_interp[0] * rot_interp[0] + rot_interp[1] * rot_interp[1]);
                    if (rlen > 1e-6f) {
                        rot_interp[0] /= rlen;
                        rot_interp[1] /= rlen;
                    }
                }
                rot_use = rot_interp;
            }
            ngi_3d_replay_ngb_quad(&c->cam, c->u.bb.ngb, c->u.bb.raw_dim,
                                   hx, hy, hw, hh,
                                   c->u.bb.frame_idx,
                                   rot_use,
                                   g_rt_w, g_rt_h, g_lo_w, g_lo_h, c->u.bb.use_fade);
        } else if (c->kind == FI_SP_CMD_POLY) {
            int nv = c->u.poly.vert_count;
            int fv = c->u.poly.first_vert;
            if (nv >= 3 && nv <= 64 && fv >= 0 && fv + nv <= g_vpool_cnt) {
                const float *src_v = g_vpool + (size_t)fv * 6u;
                if (!use_interp) {
                    ngi_3d_replay_cam_poly(&c->cam, src_v, nv,
                                           c->u.poly.flags, c->u.poly.tex_ptr,
                                           c->u.poly.color_key0, c->u.poly.flat_col,
                                           c->u.poly.defer_alpha,
                                           g_rt_w, g_rt_h, g_lo_w, g_lo_h);
                } else {
                    float tmp_v[64 * 6];
                    int oid = c->u.poly.obj_idx;
                    BOOL has_d = (oid >= 0 && oid < FI_MAX_SPACE_OBJS && g_sp_obj_delta_valid[oid]);
                    float dx = has_d ? (u * g_sp_obj_delta[oid][0]) : 0.0f;
                    float dy = has_d ? (u * g_sp_obj_delta[oid][1]) : 0.0f;
                    float dz = has_d ? (u * g_sp_obj_delta[oid][2]) : 0.0f;
                    for (int k = 0; k < nv; ++k) {
                        const float *sv = src_v + (size_t)k * 6u;
                        float *dv = tmp_v + (size_t)k * 6u;
                        /* Camera space (+Y вверх) -> ParkanCamPt (+Y вниз) -> дельта и R_sub -> обратно */
                        float px = sv[0] - dx;
                        float py = (-sv[1]) - dy;
                        float pz = sv[2] - dz;
                        float rx = R_sub.m[0] * px + R_sub.m[1] * py + R_sub.m[2] * pz;
                        float ry = R_sub.m[3] * px + R_sub.m[4] * py + R_sub.m[5] * pz;
                        float rz = R_sub.m[6] * px + R_sub.m[7] * py + R_sub.m[8] * pz;
                        dv[0] = rx;
                        dv[1] = -ry;
                        dv[2] = rz;
                        dv[3] = sv[3];
                        dv[4] = sv[4];
                        dv[5] = sv[5];
                    }
                    ngi_3d_replay_cam_poly(&c->cam, tmp_v, nv,
                                           c->u.poly.flags, c->u.poly.tex_ptr,
                                           c->u.poly.color_key0, c->u.poly.flat_col,
                                           c->u.poly.defer_alpha,
                                           g_rt_w, g_rt_h, g_lo_w, g_lo_h);
                }
            }
        } else if (c->kind == FI_SP_CMD_SCREEN_RECT) {
            ngi_3d_replay_screen_rect(&c->cam, c->u.rect.color_idx,
                                      c->u.rect.x0, c->u.rect.y0, c->u.rect.x1, c->u.rect.y1,
                                      g_rt_w, g_rt_h, g_lo_w, g_lo_h, c->u.rect.depth_z);
        }
    }

    /* Проход 2: рамки целей поверх 3D-геометрии и спрайтов, но под слоем HUD/кабины */
    for (int i = 0; i < g_sp_cnt; ++i) {
        const FiSpaceCmd *c = &g_sp_cmds[i];
        if (c->kind != FI_SP_CMD_TARGET_BOX)
            continue;

        double fx0, fy0, fx1, fy1;
        BOOL ok_pt = FALSE;
        if (c->u.tbox.has_cam_pt) {
            float px = c->u.tbox.cam_pt[0], py = c->u.tbox.cam_pt[1], pz = c->u.tbox.cam_pt[2];
            if (use_interp) {
                if (!c->u.tbox.is_star) {
                    int oid = c->u.tbox.target_idx;
                    if (oid >= 0 && oid < FI_MAX_SPACE_OBJS && g_sp_obj_delta_valid[oid]) {
                        px -= u * g_sp_obj_delta[oid][0];
                        py -= u * g_sp_obj_delta[oid][1];
                        pz -= u * g_sp_obj_delta[oid][2];
                    }
                }
                float rx = R_sub.m[0] * px + R_sub.m[1] * py + R_sub.m[2] * pz;
                float ry = R_sub.m[3] * px + R_sub.m[4] * py + R_sub.m[5] * pz;
                float rz = R_sub.m[6] * px + R_sub.m[7] * py + R_sub.m[8] * pz;
                px = rx; py = ry; pz = rz;
            }
            if (pz <= 1e-4f)
                continue;

            double cx_hi = ((double)c->u.tbox.center_x + 0.5) * sx - 0.5;
            double cy_hi = ((double)c->u.tbox.center_y + 0.5) * sy - 0.5;
            double sx_c = cx_hi + (double)px * (f_hi / (double)pz);
            double sy_c = cy_hi + (double)py * (f_hi / (double)pz) + (double)c->u.tbox.shake_y * sy;
            double r_hi;
            if (c->u.tbox.is_star) {
                r_hi = (double)c->u.tbox.radius * sy;
            } else {
                float len_p = sqrtf(px * px + py * py + pz * pz);
                float dist = len_p * c->u.tbox.dist_ratio;
                if (dist <= 1e-4f)
                    continue;
                r_hi = (double)c->u.tbox.radius * (f_hi / (double)dist);
            }
            if (r_hi < 1.0)
                r_hi = 1.0;

            fx0 = sx_c - r_hi;
            fy0 = sy_c - r_hi;
            fx1 = sx_c + r_hi;
            fy1 = sy_c + r_hi;

            if (!c->u.tbox.is_star && c->u.tbox.lock_anim > 0) {
                double f_anim = ((double)c->u.tbox.lock_anim + (use_interp ? (double)u : 0.0)) / 6.0;
                if (f_anim < 0.0) f_anim = 0.0;
                if (f_anim > 1.0) f_anim = 1.0;
                double vp_l_hi = (double)c->u.tbox.vp_l * sx;
                double vp_t_hi = (double)c->u.tbox.vp_t * sy;
                double vp_r_hi = (double)c->u.tbox.vp_r * sx - 1.0;
                double vp_b_hi = (double)c->u.tbox.vp_b * sy - 1.0;
                fx0 -= (fx0 - vp_l_hi) * f_anim;
                fy0 -= (fy0 - vp_t_hi) * f_anim;
                fx1 += (vp_r_hi - fx1) * f_anim;
                fy1 += (vp_b_hi - fy1) * f_anim;
            }
            ok_pt = TRUE;
        }
        if (!ok_pt) {
            fx0 = (double)c->u.tbox.lo_x0 * sx;
            fy0 = (double)c->u.tbox.lo_y0 * sy;
            fx1 = ((double)c->u.tbox.lo_x1 + 1.0) * sx - 1.0;
            fy1 = ((double)c->u.tbox.lo_y1 + 1.0) * sy - 1.0;
        }

        int bw = (int)floor(sy * 0.75 + 0.5);
        if (bw < 1)
            bw = 1;
        g_fi_last_tbox_x = (float)fx0;
        g_fi_tbox_draws++;
        ngi_3d_replay_screen_box_outline(&c->cam, c->u.tbox.color_idx,
                                         (float)fx0, (float)fy0, (float)fx1, (float)fy1,
                                         bw, g_rt_w, g_rt_h, g_lo_w, g_lo_h);
    }

    /* Прицел упреждения цели (otype == 15): поверх 3D и рамки цели, но под слоем HUD/кабины */
    for (int i = 0; i < g_sp_cnt; ++i) {
        const FiSpaceCmd *c = &g_sp_cmds[i];
        if (c->kind != FI_SP_CMD_TARGET_ICON)
            continue;
        if (!c->u.ticon.ngb || !ngi_3d_is_readable(c->u.ticon.ngb))
            continue;

        int hw_i = (int)floor((double)c->u.ticon.nw * sx + 0.5);
        int hh_i = (int)floor((double)c->u.ticon.nh * sy + 0.5);
        if (hw_i < 1) hw_i = 1;
        if (hh_i < 1) hh_i = 1;

        float hx = 0.0f, hy = 0.0f;
        BOOL ok_pt = FALSE;
        if (c->u.ticon.has_cam_pt) {
            float px = c->u.ticon.cam_pt[0], py = c->u.ticon.cam_pt[1], pz = c->u.ticon.cam_pt[2];
            if (use_interp) {
                int oid = c->u.ticon.obj_idx;
                if (oid >= 0 && oid < FI_MAX_SPACE_OBJS && g_sp_obj_delta_valid[oid]) {
                    px -= u * g_sp_obj_delta[oid][0];
                    py -= u * g_sp_obj_delta[oid][1];
                    pz -= u * g_sp_obj_delta[oid][2];
                }
                float rx = R_sub.m[0] * px + R_sub.m[1] * py + R_sub.m[2] * pz;
                float ry = R_sub.m[3] * px + R_sub.m[4] * py + R_sub.m[5] * pz;
                float rz = R_sub.m[6] * px + R_sub.m[7] * py + R_sub.m[8] * pz;
                px = rx; py = ry; pz = rz;
            }
            if (pz <= 1e-4f)
                continue;

            double cx_hi = ((double)c->u.ticon.center_x + 0.5) * sx - 0.5;
            double cy_hi = ((double)c->u.ticon.center_y + 0.5) * sy - 0.5;
            double sx_c = cx_hi + (double)px * (f_hi / (double)pz);
            double sy_c = cy_hi + (double)py * (f_hi / (double)pz) + (double)c->u.ticon.shake_y * sy;
            double fx = sx_c + 0.5 - (double)hw_i * 0.5;
            double fy = sy_c + 0.5 - (double)hh_i * 0.5;
            hx = (float)(int)floor(fx + 0.5);
            hy = (float)(int)floor(fy + 0.5);
            ok_pt = TRUE;
        }
        if (!ok_pt) {
            hx = (float)(int)floor((double)c->u.ticon.lo_x * sx + 0.5);
            hy = (float)(int)floor((double)c->u.ticon.lo_y * sy + 0.5);
        }

        g_fi_last_ticon_x = hx;
        g_fi_ticon_draws++;
        ngi_3d_replay_ngb_quad(&c->cam, c->u.ticon.ngb, 0u,
                               hx, hy, (float)hw_i, (float)hh_i,
                               0, NULL, g_rt_w, g_rt_h, g_lo_w, g_lo_h, 0);
    }
}

BOOL frame_interp_space_commit_and_render(HWND hwnd, int rt_w, int rt_h, int lo_w, int lo_h)
{
    if (!hwnd || rt_w <= 0 || rt_h <= 0 || lo_w <= 0 || lo_h <= 0)
        return FALSE;

    ensure_init();
    EnterCriticalSection(&g_fi_cs);
    g_sp_rec_open = FALSE;
    g_sp_rec_dirty = FALSE;
    refresh_target_period_locked();

    LARGE_INTEGER now_qpc;
    QueryPerformanceCounter(&now_qpc);

    {
        FiSpaceCmd *tc = g_sp_cmds; g_sp_cmds = g_sp_rec_cmds; g_sp_rec_cmds = tc;
        int tn = g_sp_cnt;          g_sp_cnt = g_sp_rec_cnt;   g_sp_rec_cnt = tn;
        int tcap = g_sp_cap;        g_sp_cap = g_sp_rec_cap;   g_sp_rec_cap = tcap;
        swap_active_vpool_locked();
    }
    g_rt_w = rt_w;
    g_rt_h = rt_h;
    g_lo_w = lo_w;

    BOOL was_space = (g_active_mode == FI_MODE_SPACE);
    if (was_space) {
        memcpy(g_sp_stars_prev, g_sp_stars_curr, sizeof(g_sp_stars_prev));
        g_sp_num_stars_prev = g_sp_num_stars_curr;
        memcpy(g_sp_objs_prev, g_sp_objs_curr, sizeof(g_sp_objs_prev));
        memcpy(g_sp_rot_prev, g_sp_rot_curr, sizeof(g_sp_rot_prev));
        memcpy(g_sp_rot_prev_valid, g_sp_rot_curr_valid, sizeof(g_sp_rot_prev_valid));
    } else {
        memset(g_sp_rot_prev_valid, 0, sizeof(g_sp_rot_prev_valid));
    }

    memset(g_sp_rot_curr_valid, 0, sizeof(g_sp_rot_curr_valid));
    for (int i = 0; i < g_sp_cnt; ++i) {
        const FiSpaceCmd *c = &g_sp_cmds[i];
        if (c->kind == FI_SP_CMD_BILLBOARD && c->u.bb.has_rot) {
            int oid = c->u.bb.obj_idx;
            if (oid >= 0 && oid < FI_MAX_SPACE_OBJS) {
                g_sp_rot_curr[oid][0] = c->u.bb.rot_vec2[0];
                g_sp_rot_curr[oid][1] = c->u.bb.rot_vec2[1];
                g_sp_rot_curr_valid[oid] = TRUE;
            }
        }
    }

    snapshot_space_curr_state_locked();

    if (was_space) {
        double dt = (double)(now_qpc.QuadPart - g_sim_start_qpc);
        double min_dt = 0.020 * (double)g_qpc_freq.QuadPart;
        double max_dt = 0.090 * (double)g_qpc_freq.QuadPart;
        if (g_sim_period_qpc <= 0.0) {
            int sp_fps = controls_get_space_fps();
            g_sim_period_qpc = (double)g_qpc_freq.QuadPart / (double)sp_fps;
        } else if (dt >= min_dt && dt <= max_dt) {
            g_sim_period_qpc = 0.8 * g_sim_period_qpc + 0.2 * dt;
        }
    } else {
        int sp_fps = controls_get_space_fps();
        g_sim_period_qpc = (double)g_qpc_freq.QuadPart / (double)sp_fps;
    }

    memset(g_sp_obj_delta_valid, 0, sizeof(g_sp_obj_delta_valid));
    g_sp_has_prev = FALSE;
    if (was_space) {
        FiMat3 R_back;
        if (solve_space_back_rotation_locked(&R_back, &g_sp_q_back)) {
            g_sp_has_prev = TRUE;
            /* Вычисляем delta_curr[i] = curr_obj - R_back^T * prev_obj */
            for (int i = 0; i < FI_MAX_SPACE_OBJS; ++i) {
                if (!g_sp_objs_prev[i].valid || !g_sp_objs_curr[i].valid ||
                    g_sp_objs_prev[i].otype != g_sp_objs_curr[i].otype)
                    continue;
                float r_diff = fabsf(g_sp_objs_curr[i].radius - g_sp_objs_prev[i].radius);
                float r_tol = 1e-3f * (g_sp_objs_curr[i].radius > 1.0f ? g_sp_objs_curr[i].radius : 1.0f);
                if (r_diff > r_tol)
                    continue;
                const float *p = g_sp_objs_prev[i].pt;
                /* R_back^T * prev */
                float rp0 = R_back.m[0] * p[0] + R_back.m[3] * p[1] + R_back.m[6] * p[2];
                float rp1 = R_back.m[1] * p[0] + R_back.m[4] * p[1] + R_back.m[7] * p[2];
                float rp2 = R_back.m[2] * p[0] + R_back.m[5] * p[1] + R_back.m[8] * p[2];
                float dx = g_sp_objs_curr[i].pt[0] - rp0;
                float dy = g_sp_objs_curr[i].pt[1] - rp1;
                float dz = g_sp_objs_curr[i].pt[2] - rp2;
                float max_d = (g_sp_objs_curr[i].otype == 15u) ? 300.0f : 2500.0f;
                if (dx * dx + dy * dy + dz * dz < max_d * max_d) {
                    g_sp_obj_delta[i][0] = dx;
                    g_sp_obj_delta[i][1] = dy;
                    g_sp_obj_delta[i][2] = dz;
                    g_sp_obj_delta_valid[i] = TRUE;
                }
            }
        }
    }

    g_active_mode = FI_MODE_SPACE;
    g_sim_start_qpc = now_qpc.QuadPart;
    g_next_present_qpc = now_qpc.QuadPart + (LONGLONG)llround(g_frame_period_qpc);

    ngi_3d_sync_palette();
    BOOL ok = ngi_d3d9_begin_scene_3d(hwnd, (DWORD)rt_w, (DWORD)rt_h);
    if (ok)
        render_space_scene_locked(g_sp_has_prev ? 0.0f : 1.0f);

    LeaveCriticalSection(&g_fi_cs);
    return ok;
}

/* ---------------- Главный тик реплея из PeekMessageA ---------------- */

void frame_interp_tick(HWND hwnd)
{
    if (!hwnd || !IsWindow(hwnd) || IsIconic(hwnd) || !IsWindowVisible(hwnd))
        return;
    if (settings_menu_is_active())
        return;

    VideoConfig cfg;
    video_config_get(&cfg);
    int eff_fps = video_config_get_effective_fps(&cfg);
    if (eff_fps <= 0) {
        /* В режиме «Как скорость игры» (D3D9) обновляем подсветку колеса без блокировки WM_MOUSEMOVE */
        if (energy_wheel_is_active() && ngi_d3d9_has_frame_3d() && !ngi_d3d9_in_scene_3d() &&
            energy_wheel_consume_dirty()) {
            static LARGE_INTEGER s_last_wheel_qpc = { 0 };
            LARGE_INTEGER now_w;
            QueryPerformanceCounter(&now_w);
            if (g_qpc_freq.QuadPart == 0)
                QueryPerformanceFrequency(&g_qpc_freq);
            if (g_qpc_freq.QuadPart > 0 &&
                (s_last_wheel_qpc.QuadPart == 0 ||
                 (double)(now_w.QuadPart - s_last_wheel_qpc.QuadPart) >= (double)g_qpc_freq.QuadPart / 60.0)) {
                s_last_wheel_qpc = now_w;
                RECT vp;
                video_config_get_viewport(hwnd, &vp);
                ngi_d3d9_present_3d_reuse_ui(hwnd, &vp);
            } else {
                energy_wheel_mark_dirty();
            }
        }
        return;
    }

    if (!g_fi_cs_init || g_reentering || g_active_mode == FI_MODE_NONE)
        return;

    LARGE_INTEGER now_qpc;
    QueryPerformanceCounter(&now_qpc);
    if (g_frame_period_qpc <= 0.0 || now_qpc.QuadPart < g_next_present_qpc)
        return;

    if (!TryEnterCriticalSection(&g_fi_cs))
        return;

    g_reentering = TRUE;
    if (g_active_mode == FI_MODE_NONE || g_frame_period_qpc <= 0.0 ||
        now_qpc.QuadPart < g_next_present_qpc) {
        goto done;
    }

    /* Таймаут несвежей сцены (0.5 с) — на случай модальных диалогов/паузы */
    if ((double)(now_qpc.QuadPart - g_sim_start_qpc) > 0.5 * (double)g_qpc_freq.QuadPart) {
        g_active_mode = FI_MODE_NONE;
        goto done;
    }

    if (g_active_mode == FI_MODE_SPACE) {
        if (!ngi_3d_is_readable((const void *)PV(0x0044A7E8u)) ||
            !ngi_3d_is_readable((const void *)PV(0x004AA494u)) ||
            G_GAME_MODE != 1u || G_VRT_3D == NULL ||
            cockpit_16x9_is_non_cockpit() || cockpit_16x9_is_walk3d()) {
            goto done;
        }
    } else if (g_active_mode == FI_MODE_WALK3D) {
        if (!walk3d_hires_is_active_3d())
            goto done;
    } else {
        goto done;
    }

    double alpha_d = (g_sim_period_qpc > 1.0)
        ? ((double)(now_qpc.QuadPart - g_sim_start_qpc) / g_sim_period_qpc)
        : 1.0;
    if (alpha_d < 0.0) alpha_d = 0.0;
    if (alpha_d > 1.0) alpha_d = 1.0;
    float alpha = (float)alpha_d;

    ngi_3d_sync_palette();
    if (ngi_d3d9_begin_scene_3d(hwnd, (DWORD)g_rt_w, (DWORD)g_rt_h)) {
        if (g_active_mode == FI_MODE_SPACE)
            render_space_scene_locked(alpha);
        else if (g_active_mode == FI_MODE_WALK3D)
            render_w3d_scene_locked(alpha);

        RECT vp;
        video_config_get_viewport(hwnd, &vp);
        if (ngi_d3d9_present_3d_reuse_ui(hwnd, &vp))
            g_fi_subframes++;
    }

    LARGE_INTEGER after_qpc;
    QueryPerformanceCounter(&after_qpc);
    if (g_qpc_freq.QuadPart > 0)
        g_fi_last_sub_us = (DWORD)((after_qpc.QuadPart - now_qpc.QuadPart) * 1000000LL / g_qpc_freq.QuadPart);

    g_next_present_qpc += (LONGLONG)llround(g_frame_period_qpc);
    if (after_qpc.QuadPart - g_next_present_qpc > (LONGLONG)llround(2.0 * g_frame_period_qpc))
        g_next_present_qpc = after_qpc.QuadPart + (LONGLONG)llround(g_frame_period_qpc);

done:
    g_reentering = FALSE;
    LeaveCriticalSection(&g_fi_cs);
}
