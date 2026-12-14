#ifndef NGI_3D_BRIDGE_H
#define NGI_3D_BRIDGE_H

#include <windows.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Устанавливает хуки на освобождение текстур/fade-таблиц в NGI32.DLL. */
void ngi_3d_install_ngi_hooks(void);

/* Синхронизирует 256-цветную палитру из NGI32.DLL в D3D9. */
void ngi_3d_sync_palette(void);

/* Очистка 3D-буфера (n3dClearBuffers). */
void ngi_3d_submit_clear(const void *vrt,
                         int color_idx,
                         uint32_t z_bits,
                         int flags,
                         int rt_w, int rt_h,
                         int lo_w, int lo_h);

/* Возвращает размер квадратной текстуры vrtRotateImageOld через NGI32 _msize. */
DWORD ngi_3d_get_rot_tex_dim(const void *buf);

/* Отправка 3D-примитива NGI32 (n3dPrimitive) в D3D9. */
void ngi_3d_submit_primitive(const void *vrt,
                             const void *verts,
                             int nverts,
                             int color,
                             const void *material,
                             int flags,
                             int rt_w, int rt_h,
                             int lo_w, int lo_h);

void ngi_3d_submit_primitive_ex(const void *vrt,
                                const void *verts,
                                int nverts,
                                int color,
                                const void *material,
                                int flags,
                                int rt_w, int rt_h,
                                int lo_w, int lo_h,
                                int defer_alpha);

/* Отправка NGB-спрайта (vrtStretchNgb/draw_star) или эллипса (vrtRotateImageOld). */
void ngi_3d_submit_ngb_quad(const void *vrt,
                            const void *ngb,
                            DWORD raw_dim,
                            float sx0, float sy0, float sw, float sh,
                            int frame_idx,
                            const float *rot_vec2,
                            int rt_w, int rt_h,
                            int lo_w, int lo_h,
                            int use_fade);

/* Отправка одиночной звёздной точки в экранных координатах RT. */
void ngi_3d_submit_star_point(const void *vrt,
                              int color_idx,
                              float fx, float fy,
                              float half_w, float half_h,
                              int rt_w, int rt_h,
                              int lo_w, int lo_h);

/* Отправка 2D/экранного прямоугольника в 3D-сцену (вода/подводный фильтр). */
void ngi_3d_submit_screen_rect(const void *vrt,
                               int color_idx,
                               int x0, int y0, int x1, int y1,
                               int rt_w, int rt_h,
                               int lo_w, int lo_h,
                               float depth_z);

/* Отправка 2D/3D линии (vrtLine) в 3D-сцену. */
void ngi_3d_submit_line(const void *vrt,
                        int color_idx,
                        int x0, int y0, int x1, int y1,
                        int rt_w, int rt_h,
                        int lo_w, int lo_h);

/* Снимок параметров камеры и затенения из NGI32 VRT для записи/повтора 3D-сцен. */
typedef struct Ngi3dCamSnapshot {
    int         org_x;
    int         org_y;
    float       cam_cx;
    float       cam_cy;
    float       near_z;
    float       far_z;
    float       focal;
    float       view_pos[3];
    float       view_mat[9];
    float       fade_ratio;
    const void *fd;
    int         fade_mode;
    float       f9c;
    float       fa4;
    int         clip_rect[4]; /* x0, y0, x1, y1 в координатах lo */
} Ngi3dCamSnapshot;

/* Извлечённые данные примитива (полигон/список треугольников/спрайт) для записи сцены. */
enum {
    NGI_REC_NONE = 0,
    NGI_REC_POLY = 1,
    NGI_REC_TRILIST = 2,
    NGI_REC_CYL_SPRITE = 3,
    NGI_REC_SCREEN_BB = 4
};

typedef struct Ngi3dExtractedDraw {
    int         kind; /* NGI_REC_* */
    const void *tex_ptr;
    int         color_key0;
    uint32_t    flat_col;
    int         flags;
    int         defer_alpha;
    int         vert_count; /* число вершин (по 6 float: x, y, z, u, v, l) */
    float       spr_pos[3];
    float       spr_half_w;
    float       spr_half_h;
    float       spr_uv[4];  /* u_l, u_r, v_t, v_b */
    float       spr_lum;
} Ngi3dExtractedDraw;

/* Снимает параметры камеры/затенения из VRT (с актуализацией таблиц затухания). */
void ngi_3d_snapshot_cam(const void *vrt, Ngi3dCamSnapshot *out_cam);

/* Расчёт scissor-прямоугольника из клип-области Ngi3dCamSnapshot. */
void ngi_3d_build_scissor_from_cam(const Ngi3dCamSnapshot *cam,
                                   int rt_w, int rt_h, int lo_w, int lo_h,
                                   RECT *out_rc);

/* Проверка, читается ли область памяти (используется при реплее указателей). */
BOOL ngi_3d_is_readable(const void *ptr);

/* Извлечение 3D-примитива Walk3D в мировых координатах (с LIGHT32). */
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
                                  Ngi3dExtractedDraw *out_draw);

/* Извлечение 3D-полигона Space в координатах камеры (cx, cy, cz, u, v, l). */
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
                               Ngi3dExtractedDraw *out_draw);

/* Повторный рендер мирового полигона или списка треугольников с новой камерой. */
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
                               int lo_w, int lo_h);

/* Повторный рендер экранного или цилиндрического спрайта Walk3D с новой камерой. */
void ngi_3d_replay_world_sprite(const Ngi3dCamSnapshot *cam,
                                const Ngi3dExtractedDraw *spr,
                                int rt_w, int rt_h,
                                int lo_w, int lo_h);

/* Повторный рендер полигона в координатах камеры (для Space после преобразования). */
void ngi_3d_replay_cam_poly(const Ngi3dCamSnapshot *cam,
                            const float *cam_6f,
                            int nverts,
                            int flags,
                            const void *tex_ptr,
                            int color_key0,
                            uint32_t flat_col,
                            int defer_alpha,
                            int rt_w, int rt_h,
                            int lo_w, int lo_h);

/* Повтор NGB-квада/звезды/прямоугольника напрямую по сохранённому снимку камеры. */
void ngi_3d_replay_ngb_quad(const Ngi3dCamSnapshot *cam,
                            const void *ngb,
                            DWORD raw_dim,
                            float sx0, float sy0, float sw, float sh,
                            int frame_idx,
                            const float *rot_vec2,
                            int rt_w, int rt_h,
                            int lo_w, int lo_h,
                            int use_fade);

void ngi_3d_replay_star_point(const Ngi3dCamSnapshot *cam,
                              int color_idx,
                              float fx, float fy,
                              float half_w, float half_h,
                              int rt_w, int rt_h,
                              int lo_w, int lo_h);

void ngi_3d_replay_screen_rect(const Ngi3dCamSnapshot *cam,
                               int color_idx,
                               int x0, int y0, int x1, int y1,
                               int rt_w, int rt_h,
                               int lo_w, int lo_h,
                               float depth_z);

/* Контур рамки цели в нативном разрешении RT (без 480p-квантования). */
void ngi_3d_replay_screen_box_outline(const Ngi3dCamSnapshot *cam,
                                      int color_idx,
                                      float x0, float y0, float x1, float y1,
                                      int border_px,
                                      int rt_w, int rt_h,
                                      int lo_w, int lo_h);

/* Извлекает индекс целевого цвета палитры и альфу (0..255) для ALF-линии vrtLine. Возвращает FALSE, если линия не ALF. */
BOOL ngi_3d_extract_alf_line_style(const void *vrt, int color, BYTE *out_pal_idx, BYTE *out_alpha);

/* Отрисовка полупрозрачной экранной линии (квадраты выделения объектов/бинокль Walk3D) в нативном RT поверх 3D. */
void ngi_3d_replay_shaded_line(const Ngi3dCamSnapshot *cam,
                               BYTE pal_idx, BYTE alpha_u8,
                               int x0, int y0, int x1, int y1,
                               int rt_w, int rt_h,
                               int lo_w, int lo_h);

void ngi_3d_submit_shaded_line(const void *vrt,
                               BYTE pal_idx, BYTE alpha_u8,
                               int x0, int y0, int x1, int y1,
                               int rt_w, int rt_h,
                               int lo_w, int lo_h);

#ifdef __cplusplus
}
#endif

#endif /* NGI_3D_BRIDGE_H */
