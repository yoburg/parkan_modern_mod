#ifndef PARKAN_WALK3D_16X9_H
#define PARKAN_WALK3D_16X9_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define WALK3D_21X9_W     1120
#define WALK3D_21X9_H     480
#define WALK3D_21X9_XOFF  240
#define WIDE_MAX_W        1120

/* Вызывается на входе в Walker_Game: устанавливает хуки широкого формата в WALK3D.DLL. */
void walk3d_16x9_on_enter(void);

/* Вызывается сразу после выхода из Walker_Game. */
void walk3d_16x9_on_exit(void);

/* Возвращает активную ширину поверхности Walk3D: 1120 (21:9), 856 (16:9) или 640. */
int walk3d_16x9_get_surface_w(void);

/* Возвращает горизонтальный отступ для центрирования 640px элементов (240, 108 или 0). */
int walk3d_16x9_get_xoff(void);

/* TRUE, пока активен пеший режим Walk3D и выбрано широкое соотношение сторон (16:9 или 21:9). */
BOOL walk3d_16x9_is_wide_surface(void);

/* TRUE, пока в Walk3D открыт компьютер/терминал (центрированный или широкий режим). */
BOOL walk3d_16x9_is_terminal_active(void);

/* TRUE, пока компьютер/терминал открыт в нативном широком режиме (1040x273 в 21:9, 776x273 в 16:9). */
BOOL walk3d_16x9_is_wide_terminal(void);

/* Пересоздаёт VRT-буферы, FOV и спрайты шлема при живой смене аспекта из меню Walk3D. */
void walk3d_16x9_rebind_if_needed(void);

#endif /* PARKAN_WALK3D_16X9_H */
