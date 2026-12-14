#ifndef PARKAN_COCKPIT_16X9_H
#define PARKAN_COCKPIT_16X9_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define COCKPIT_16X9_W      856
#define COCKPIT_16X9_H      480
#define COCKPIT_16X9_XOFF   108
#define COCKPIT_16X9_LSHIFT 8
#define COCKPIT_16X9_RSHIFT 208

#define COCKPIT_21X9_W      1120
#define COCKPIT_21X9_H      480
#define COCKPIT_21X9_XOFF   240
#define COCKPIT_21X9_LSHIFT 140
#define COCKPIT_21X9_RSHIFT 340

/* Инициализирует хуки VRT/подсказок и таблицы откатов для широких режимов космоса. */
void cockpit_16x9_init(void);

/* Возвращает целевую ширину кокпита (1120 для 21:9, 856 для 16:9, 640 для 4:3). */
int cockpit_16x9_get_surface_w(void);

/* Возвращает горизонтальный отступ центрирования 640px элементов (240 / 108 / 0). */
int cockpit_16x9_get_xoff(void);

/* Возвращает смещение левой шкалы/иконок (140 / 8 / 0). */
int cockpit_16x9_get_lshift(void);

/* Возвращает смещение правой шкалы/иконок (340 / 208 / 0). */
int cockpit_16x9_get_rshift(void);

/* TRUE, когда активен широкий режим (16:9 или 21:9) в космосе (включая без-HUD, гиперпространство и паузу). */
BOOL cockpit_16x9_is_wide_surface(void);

/* TRUE, когда поверх широкого нативного буфера нужно рисовать боковые панели. */
BOOL cockpit_16x9_should_draw_wings(void);

/* Центрирует 2D VRT-буфер (смещение на +xoff при выводе на экран). */
void cockpit_16x9_center_2d_vrt(void *vrt);

/* Синхронизирует патчи PARKAN.EXE, спрайты и области кликов под текущий Aspect. */
void cockpit_16x9_sync_layout(void);

/* Вызывает пересоздание буферов VRT космоса при смене аспекта прямо во время игры. */
void cockpit_16x9_rebind_if_needed(void);

/* Переключает скрытие/возврат интерфейса кабины в First Edition (аналог ToggleHud 0x00434BB0). */
void cockpit_16x9_fe_toggle_hud(void);

/* Рисует симметричные боковые панели в широкий буфер BGRA (856x480 или 1120x480). */
void cockpit_16x9_draw_wings(DWORD *bgra_wide, DWORD pitch_px);

/* Устанавливает флаг полноэкранного 640x480 перехода вне кокпита (loading splash, deathw и т.п.). */
void cockpit_16x9_set_non_cockpit(BOOL active);

/* Устанавливает флаг активного пешего режима Walk3D. */
void cockpit_16x9_set_walk3d(BOOL active);

/* Возвращают состояние полноэкранного некокпитного перехода и пешего режима Walk3D. */
BOOL cockpit_16x9_is_non_cockpit(void);
BOOL cockpit_16x9_is_walk3d(void);

#endif /* PARKAN_COCKPIT_16X9_H */
