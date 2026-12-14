#ifndef ENERGY_WHEEL_H
#define ENERGY_WHEEL_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

void energy_wheel_init(void);
BOOL energy_wheel_is_active(void);

void energy_wheel_open(HWND hwnd);
void energy_wheel_commit_and_close(HWND hwnd);
void energy_wheel_cancel(void);
void energy_wheel_on_mouse_move(int gx, int gy);

void energy_wheel_render(DWORD *bgra, DWORD width, DWORD height, HWND hwnd);
void energy_wheel_draw_fe_fs_hud(void *vrt3d);

#ifdef __cplusplus
}
#endif

#endif /* ENERGY_WHEEL_H */
