#ifndef PARKAN_SPACE_HIRES_H
#define PARKAN_SPACE_HIRES_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* Патчит NGI32.DLL под буферы >1020 px / >640 строк и ставит IAT/call-хуки 3D космоса. */
void space_hires_init(void);

/* Гарантирует, что патчи растеризатора и таблицы 1/dx в NGI32.DLL применены (в т.ч. для Walk3D). */
void space_hires_ensure_ngi32_patched(void);

/* Синхронизирует параметры целевого 3D-разрешения при смене настроек. */
void space_hires_sync_config(void);

/* Сбрасывает текущий hi-res 3D кадр (при переходе в гиперпространство, меню, Walk3D, видео). */
void space_hires_invalidate_frame(void);

/* Снимает снимок готового hi-res 3D кадра перед выводом G_VRT_3D на первичный буфер. */
void space_hires_on_vrt3d_flush(uintptr_t ret_addr);

/* Обновляет 480p маску прозрачности (0=HUD, 1=космос, 2=полупрозрачный прицел) по области G_VRT_3D. */
void space_hires_mark_vrt3d_rect(void *vrt, int x0, int y0, int x1, int y1);

/* Помечает экранный прямоугольник 2D VRT (панели кабины, меню паузы, диалоги) полностью непрозрачным. */
void space_hires_mark_2d_vrt_opaque(void *vrt);

/* Сбрасывает флаг полупрозрачности (g_vrt3d_shaded) для пикселей, изменённых непрозрачным выводом на G_VRT_3D. */
BOOL space_hires_begin_opaque_diff(void *vrt, int bx0, int by0, int bx1, int by1);
void space_hires_end_opaque_diff(void *vrt, int bx0, int by0, int bx1, int by1);

/* Стек сохранения/восстановления маски прозрачности для оверлейного меню настроек / Save-Load. */
void space_hires_mask_push_opaque_rect(int x, int y, int w, int h);
void space_hires_mask_pop_rect(int x, int y, int w, int h);
void space_hires_mask_shift_x(int dx);

/* Аппаратная D3D9-презентация 3D-космоса с 480p HUD/кабиной поверх hi-res 3D сцены. */
BOOL space_hires_present_d3d9(HWND hwnd,
                              const DWORD *lo_bgra,
                              DWORD lo_pitch_px,
                              DWORD pres_w,
                              const RECT *viewport);

/* Сливает hi-res 3D фон с 480p HUD/кабиной/кокпитом и колесом энергии в выходной буфер вьюпорта. */
BOOL space_hires_composite(const DWORD *lo_bgra, DWORD lo_pitch_px, DWORD pres_w,
                           DWORD vp_w, DWORD vp_h,
                           DWORD **out_bgra, DWORD *out_w, DWORD *out_h);

#endif /* PARKAN_SPACE_HIRES_H */
