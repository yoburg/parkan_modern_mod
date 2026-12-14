#ifndef PARKAN_WALK3D_HIRES_H
#define PARKAN_WALK3D_HIRES_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

void walk3d_hires_on_enter(uintptr_t wbase);
void walk3d_hires_on_exit(void);
void walk3d_hires_sync_config(void);
void walk3d_hires_invalidate_frame(void);

/* Коллбэки для перехватчиков NGI32 в walk3d_16x9.c */
void walk3d_hires_on_vrt_unbind(void *vrt);
void walk3d_hires_on_vrt_flush(void *vrt);
BOOL walk3d_hires_is_mid_frame(void);
BOOL walk3d_hires_is_active_3d(void);
void walk3d_hires_mark_opaque_bitmap(int sx0, int sy0, int w, int h, const BYTE *opq, int opq_stride);
void walk3d_hires_on_vrt3d_put_ngb(void *vrt, void *ngb);
BOOL walk3d_hires_on_vrt3d_rectangle(void *vrt, uintptr_t ret_addr, int color, int x0, int y0, int x1, int y1);
BOOL walk3d_hires_begin_vrt3d_text_diff(void *vrt, int bx0, int by0, int bx1, int by1);
void walk3d_hires_end_vrt3d_text_diff(void *vrt, int bx0, int by0, int bx1, int by1);

/* Интеграция с оверлеем меню паузы / настроек в Walk3D */
void walk3d_hires_begin_pause_overlay(void);
void walk3d_hires_set_pause_rect(int x0, int y0, int x1, int y1);
void walk3d_hires_end_pause_overlay(void);

/* D3D9 GPU композитор Walk3D: выводит нативный 3D render-target + 480p HUD/меню */
BOOL walk3d_hires_present_d3d9(HWND hwnd, const DWORD *lo_bgra, DWORD lo_pitch_px,
                               DWORD pres_w, const RECT *vp);

/* Однопроходный композитор Walk3D: hi-res 3D-мир + 480p шлем/HUD/меню в размер вьюпорта */
BOOL walk3d_hires_composite(const DWORD *lo_bgra, DWORD lo_pitch_px, DWORD pres_w,
                            DWORD vp_w, DWORD vp_h,
                            DWORD **out_bgra, DWORD *out_w, DWORD *out_h);

#endif /* PARKAN_WALK3D_HIRES_H */
