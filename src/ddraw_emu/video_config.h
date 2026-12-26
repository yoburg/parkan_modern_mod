#ifndef PARKAN_VIDEO_CONFIG_H
#define PARKAN_VIDEO_CONFIG_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef enum {
    VIDEO_ASPECT_4_3 = 0,
    VIDEO_ASPECT_16_9 = 1,
    VIDEO_ASPECT_21_9 = 2,
    VIDEO_ASPECT_COUNT = 3
} VideoAspect;

typedef enum {
    VIDEO_MODE_WINDOWED = 0,
    VIDEO_MODE_BORDERLESS = 1,
    VIDEO_MODE_FULLSCREEN = 2,
    VIDEO_MODE_COUNT = 3
} VideoMode;

typedef enum {
    VIDEO_RENDERER_SOFTWARE = 0,
    VIDEO_RENDERER_D3D9 = 1,
    VIDEO_RENDERER_COUNT = 2
} VideoRenderer;

#define VIDEO_GAMMA_MIN     50
#define VIDEO_GAMMA_MAX     200
#define VIDEO_GAMMA_STEP    5
#define VIDEO_GAMMA_DEFAULT 100

typedef struct {
    DWORD width;
    DWORD height;
    int   aspect;
    int   mode;
    int   renderer;
    int   ssaa;    /* 1, 2, 3, 4 (активно только для D3D9) */
    int   fps_cap; /* 0 = как скорость игры, либо 60, 90, 120, 144, 240 */
    int   gamma;   /* 50..200 (0.50..2.00, шаг 5, 100 = 1.00; активно только для D3D9) */
} VideoConfig;

typedef struct {
    DWORD       width;
    DWORD       height;
    const char *tag_cp1251;
} VideoResolution;

void video_config_init(void);
void video_config_get(VideoConfig *out);
void video_config_set(const VideoConfig *cfg);
void video_config_save(const VideoConfig *cfg);
void video_config_apply(HWND hwnd);
void video_config_on_activate(HWND hwnd, BOOL active);
void video_config_shutdown(void);

int  video_config_get_res_count(void);
const VideoResolution *video_config_get_res(int idx);
int  video_config_find_res_index(DWORD w, DWORD h);
BOOL video_config_is_aspect_allowed(int renderer, int aspect);
void video_config_clamp_aspect(VideoConfig *cfg);

int  video_config_get_fps_option_count(void);
int  video_config_get_fps_option(int idx);
int  video_config_find_fps_index(int fps_cap);
int  video_config_get_effective_fps(const VideoConfig *cfg);
int  video_config_get_effective_gamma(const VideoConfig *cfg);

void video_config_get_viewport(HWND hwnd, RECT *out_vp);
BOOL WINAPI ParkanGetViewportRect(HWND hwnd, RECT *out_vp);
void video_config_apply_ssaa_size(int ssaa, int base_w, int base_h,
                                  int max_w, int max_h,
                                  int *out_w, int *out_h);

#endif /* PARKAN_VIDEO_CONFIG_H */
