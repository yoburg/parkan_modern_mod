#ifndef PARKAN_FRAME_INTERP_H
#define PARKAN_FRAME_INTERP_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "ngi_3d_bridge.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Возвращает TRUE, если в текущих настройках активен D3D9 High-FPS (fps_cap > 0). */
BOOL frame_interp_is_enabled(void);

/* Обновляет внутренний период кадров и высокий таймер при смене видео-настроек. */
void frame_interp_on_config_changed(void);

/* Сбрасывает записанную сцену (при паузе, меню, гиперпространстве, выгрузке текстур, изменении размера). */
void frame_interp_invalidate(void);

/* Освобождает буферы и таймер при выгрузке DLL. */
void frame_interp_shutdown(void);

/* Вызывается из главного цикла PeekMessageA в простое: рендерит и выводит промежуточные кадры до выбранного FPS. */
void frame_interp_tick(HWND hwnd);

/* Дельты вершин (xyz + uv) за один сим-тик для полигонов с деформируемой геометрией (двери) */
typedef struct {
    int   vert_count;  /* 3 или 4 */
    float d[4][5];     /* (dx, dy, dz, du, dv) = curr - prev */
} FiW3dVertDeltas;

/* --- Запись и коммит Walk3D --- */
BOOL frame_interp_w3d_is_recording(void);
BOOL frame_interp_w3d_has_pending_rec(void);
void frame_interp_w3d_begin_rec(const void *vrt, int rt_w, int rt_h, int lo_w, int lo_h);
void frame_interp_w3d_record_clear(const void *vrt, int color_idx, uint32_t z_bits, int flags,
                                   int rt_w, int rt_h, int lo_w, int lo_h);
void frame_interp_w3d_record_primitive(const void *vrt, const void *verts, int nverts,
                                       int color, const void *material, int flags,
                                       const float *opt_world_delta,
                                       const FiW3dVertDeltas *opt_vert_deltas,
                                       int rt_w, int rt_h, int lo_w, int lo_h);
void frame_interp_w3d_record_screen_rect(const void *vrt, int color_idx,
                                         int x0, int y0, int x1, int y1,
                                         int rt_w, int rt_h, int lo_w, int lo_h, float depth_z);
void frame_interp_w3d_record_shaded_line(const void *vrt, BYTE pal_idx, BYTE alpha_u8,
                                         int x0, int y0, int x1, int y1,
                                         int rt_w, int rt_h, int lo_w, int lo_h);
BOOL frame_interp_w3d_commit_and_render(HWND hwnd, int rt_w, int rt_h, int lo_w, int lo_h);

/* --- Запись и коммит Space --- */
BOOL frame_interp_space_is_recording(void);
BOOL frame_interp_space_has_pending_rec(void);
void frame_interp_space_begin_rec(int rt_w, int rt_h, int lo_w, int lo_h);
void frame_interp_space_record_clear(const void *vrt, int color_idx, uint32_t z_bits, int flags,
                                     int rt_w, int rt_h, int lo_w, int lo_h);
void frame_interp_space_record_primitive(const void *vrt, int obj_idx,
                                         const void *verts, int nverts,
                                         int color, const void *material, int flags,
                                         int defer_alpha,
                                         int rt_w, int rt_h, int lo_w, int lo_h);
void frame_interp_space_record_billboard(const void *vrt, int obj_idx, const void *ngb, DWORD raw_dim,
                                         int lo_x, int lo_y, int lo_w_box, int lo_h_box,
                                         int flip_w, int flip_h, int frame_idx, const float *rot_vec2,
                                         int use_fade, int rt_w, int rt_h, int lo_w, int lo_h);
void frame_interp_space_record_star(const void *vrt, int star_idx, int color, int lo_x, int lo_y,
                                    int rt_w, int rt_h, int lo_w, int lo_h);
void frame_interp_space_record_screen_rect(const void *vrt, int color_idx,
                                           int x0, int y0, int x1, int y1,
                                           int rt_w, int rt_h, int lo_w, int lo_h, float depth_z);
void frame_interp_space_record_target_box(const void *vrt, int is_star, int target_idx,
                                          int color_idx,
                                          int lo_x0, int lo_y0, int lo_x1, int lo_y1,
                                          int lock_anim, int rt_w, int rt_h, int lo_w, int lo_h);
void frame_interp_space_record_target_icon(const void *vrt, int obj_idx, const void *ngb,
                                           int rt_w, int rt_h, int lo_w, int lo_h);
BOOL frame_interp_space_commit_and_render(HWND hwnd, int rt_w, int rt_h, int lo_w, int lo_h);

#ifdef __cplusplus
}
#endif

#endif /* PARKAN_FRAME_INTERP_H */
