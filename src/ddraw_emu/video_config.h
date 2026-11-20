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

typedef struct {
    DWORD width;
    DWORD height;
    int   aspect;
    int   mode;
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

void video_config_get_viewport(HWND hwnd, RECT *out_vp);
BOOL WINAPI ParkanGetViewportRect(HWND hwnd, RECT *out_vp);

#endif /* PARKAN_VIDEO_CONFIG_H */
