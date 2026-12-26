#include "video_config.h"
#include "game_ver.h"
#include <stdio.h>
#include <string.h>

static const VideoResolution g_video_res_classic_eng = { 640, 480, "Classic" };

static const VideoResolution g_video_resolutions[] = {
    {  640,  480, "\xCA\xEB\xE0\xF1\xF1\xE8\xF7\xE5\xF1\xEA\xEE\xE5" }, /* Классическое */
    {  800,  600, NULL },
    { 1024,  768, NULL },
    { 1280,  720, NULL },
    { 1280,  960, NULL },
    { 1366,  768, NULL },
    { 1440, 1080, NULL },
    { 1600,  900, NULL },
    { 1600, 1200, NULL },
    { 1920, 1080, NULL },
    { 2560, 1080, NULL },
    { 2560, 1440, NULL },
    { 3440, 1440, NULL },
    { 3840, 1600, NULL },
    { 3840, 2160, "4K" }
};

static const int g_video_fps_options[] = { 0, 60, 90, 120, 144, 240 };

static VideoConfig g_cfg = { 640, 480, VIDEO_ASPECT_4_3, VIDEO_MODE_WINDOWED, VIDEO_RENDERER_D3D9, 1, 0, VIDEO_GAMMA_DEFAULT };
static BOOL        g_init = FALSE;
static BOOL        g_applying = FALSE;
static BOOL        g_in_exclusive_fs = FALSE;
static char        g_fs_device[32] = {0};
static char        g_ini_path[MAX_PATH] = "setting.ini";

static void ensure_dpi_aware(void)
{
    HMODULE u32 = GetModuleHandleA("user32.dll");
    if (!u32)
        return;
    typedef BOOL (WINAPI *FnSetDpiCtx)(HANDLE);
    typedef BOOL (WINAPI *FnSetDpiAware)(void);
    FnSetDpiCtx pCtx = (FnSetDpiCtx)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
    if (!pCtx || !pCtx((HANDLE)(INT_PTR)-4)) {
        FnSetDpiAware pOld = (FnSetDpiAware)GetProcAddress(u32, "SetProcessDPIAware");
        if (pOld)
            pOld();
    }
}

static void init_ini_path(void)
{
    char exe[MAX_PATH] = {0};
    if (GetModuleFileNameA(NULL, exe, MAX_PATH)) {
        char *slash = strrchr(exe, '\\');
        if (slash) {
            *(slash + 1) = '\0';
            _snprintf_s(g_ini_path, sizeof(g_ini_path), _TRUNCATE, "%ssetting.ini", exe);
        }
    }
}

BOOL video_config_is_aspect_allowed(int renderer, int aspect)
{
    if (aspect < 0 || aspect >= VIDEO_ASPECT_COUNT)
        return FALSE;
    /* Jun97 NGI32.dll в Software ограничен 1024 px по ширине в LUT Гуро (21:9 = 1120 px падает). */
    if ((game_is_first_edition() || game_is_ngi32_jun97()) &&
        renderer == VIDEO_RENDERER_SOFTWARE &&
        aspect == VIDEO_ASPECT_21_9) {
        return FALSE;
    }
    return TRUE;
}

void video_config_clamp_aspect(VideoConfig *cfg)
{
    if (!cfg)
        return;
    if (cfg->aspect < 0 || cfg->aspect >= VIDEO_ASPECT_COUNT)
        cfg->aspect = VIDEO_ASPECT_4_3;
    if (!video_config_is_aspect_allowed(cfg->renderer, cfg->aspect))
        cfg->aspect = VIDEO_ASPECT_16_9;
}

static void normalize_config(VideoConfig *cfg)
{
    if (cfg->width < 320 || cfg->width > 7680 || cfg->height < 240 || cfg->height > 4320) {
        cfg->width = 640;
        cfg->height = 480;
    }
    if (cfg->mode < 0 || cfg->mode >= VIDEO_MODE_COUNT)
        cfg->mode = VIDEO_MODE_WINDOWED;
    if (cfg->renderer < 0 || cfg->renderer >= VIDEO_RENDERER_COUNT)
        cfg->renderer = VIDEO_RENDERER_D3D9;
    video_config_clamp_aspect(cfg);
    if (cfg->ssaa < 1 || cfg->ssaa > 4)
        cfg->ssaa = 1;
    BOOL valid_fps = FALSE;
    for (int i = 0; i < (int)(sizeof(g_video_fps_options) / sizeof(g_video_fps_options[0])); ++i) {
        if (cfg->fps_cap == g_video_fps_options[i]) {
            valid_fps = TRUE;
            break;
        }
    }
    if (!valid_fps)
        cfg->fps_cap = 0;
    if (cfg->gamma < VIDEO_GAMMA_MIN)
        cfg->gamma = VIDEO_GAMMA_MIN;
    else if (cfg->gamma > VIDEO_GAMMA_MAX)
        cfg->gamma = VIDEO_GAMMA_MAX;
}

int video_config_get_fps_option_count(void)
{
    return (int)(sizeof(g_video_fps_options) / sizeof(g_video_fps_options[0]));
}

int video_config_get_fps_option(int idx)
{
    int count = video_config_get_fps_option_count();
    if (idx < 0 || idx >= count)
        return 0;
    return g_video_fps_options[idx];
}

int video_config_find_fps_index(int fps_cap)
{
    int count = video_config_get_fps_option_count();
    for (int i = 0; i < count; ++i) {
        if (g_video_fps_options[i] == fps_cap)
            return i;
    }
    return 0;
}

int video_config_get_effective_fps(const VideoConfig *cfg)
{
    if (!cfg || cfg->renderer == VIDEO_RENDERER_SOFTWARE)
        return 0;
    int idx = video_config_find_fps_index(cfg->fps_cap);
    return g_video_fps_options[idx];
}

int video_config_get_effective_gamma(const VideoConfig *cfg)
{
    if (!cfg || cfg->renderer == VIDEO_RENDERER_SOFTWARE)
        return VIDEO_GAMMA_DEFAULT;
    if (cfg->gamma < VIDEO_GAMMA_MIN)
        return VIDEO_GAMMA_MIN;
    if (cfg->gamma > VIDEO_GAMMA_MAX)
        return VIDEO_GAMMA_MAX;
    return cfg->gamma;
}

static void restore_exclusive_fs(void)
{
    if (g_in_exclusive_fs) {
        LONG res = ChangeDisplaySettingsExA(g_fs_device[0] ? g_fs_device : NULL, NULL, NULL, 0, NULL);
        if (res != DISP_CHANGE_SUCCESSFUL && g_fs_device[0])
            ChangeDisplaySettingsExA(NULL, NULL, NULL, 0, NULL);
        g_in_exclusive_fs = FALSE;
        g_fs_device[0] = '\0';
    }
}

static void refresh_monitor_info(HWND hwnd, MONITORINFOEXA *mi)
{
    ZeroMemory(mi, sizeof(*mi));
    mi->cbSize = sizeof(*mi);
    HMONITOR hmon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (!GetMonitorInfoA(hmon, (LPMONITORINFO)mi) ||
        mi->rcMonitor.right <= mi->rcMonitor.left ||
        mi->rcMonitor.bottom <= mi->rcMonitor.top) {
        mi->rcMonitor.left = 0;
        mi->rcMonitor.top = 0;
        mi->rcMonitor.right = GetSystemMetrics(SM_CXSCREEN);
        mi->rcMonitor.bottom = GetSystemMetrics(SM_CYSCREEN);
        mi->rcWork = mi->rcMonitor;
        mi->szDevice[0] = '\0';
    }
}

void video_config_init(void)
{
    if (g_init)
        return;
    g_init = TRUE;
    ensure_dpi_aware();
    init_ini_path();

    VideoConfig loaded;
    loaded.width  = (DWORD)GetPrivateProfileIntA("Video", "Width",  640, g_ini_path);
    loaded.height = (DWORD)GetPrivateProfileIntA("Video", "Height", 480, g_ini_path);
    loaded.aspect   = (int)GetPrivateProfileIntA("Video",   "Aspect",   VIDEO_ASPECT_4_3,    g_ini_path);
    loaded.mode     = (int)GetPrivateProfileIntA("Video",   "Mode",     VIDEO_MODE_WINDOWED, g_ini_path);
    loaded.renderer = (int)GetPrivateProfileIntA("Video",   "Renderer", VIDEO_RENDERER_D3D9, g_ini_path);
    loaded.ssaa     = (int)GetPrivateProfileIntA("Video",   "SSAA",     1,                   g_ini_path);
    loaded.fps_cap  = (int)GetPrivateProfileIntA("Video",   "FpsCap",   0,                   g_ini_path);
    loaded.gamma    = (int)GetPrivateProfileIntA("Video",   "Gamma",    VIDEO_GAMMA_DEFAULT, g_ini_path);
    normalize_config(&loaded);
    g_cfg = loaded;
}

void video_config_get(VideoConfig *out)
{
    if (!g_init)
        video_config_init();
    if (out)
        *out = g_cfg;
}

void video_config_save(const VideoConfig *cfg)
{
    if (!cfg)
        return;
    if (!g_init)
        video_config_init();

    char buf[32];
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%lu", (unsigned long)cfg->width);
    WritePrivateProfileStringA("Video", "Width", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%lu", (unsigned long)cfg->height);
    WritePrivateProfileStringA("Video", "Height", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->aspect);
    WritePrivateProfileStringA("Video", "Aspect", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->mode);
    WritePrivateProfileStringA("Video", "Mode", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->renderer);
    WritePrivateProfileStringA("Video", "Renderer", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->ssaa);
    WritePrivateProfileStringA("Video", "SSAA", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->fps_cap);
    WritePrivateProfileStringA("Video", "FpsCap", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->gamma);
    WritePrivateProfileStringA("Video", "Gamma", buf, g_ini_path);
}

void video_config_set(const VideoConfig *cfg)
{
    if (!cfg)
        return;
    if (!g_init)
        video_config_init();
    VideoConfig next = *cfg;
    normalize_config(&next);
    g_cfg = next;
    video_config_save(&next);
}

void video_config_apply_ssaa_size(int ssaa, int base_w, int base_h,
                                  int max_w, int max_h,
                                  int *out_w, int *out_h)
{
    int w = base_w;
    int h = base_h;
    if (ssaa > 1 && base_w > 0 && base_h > 0) {
        double s = 1.0;
        if (ssaa == 2)      s = 1.4142135623730951; /* sqrt(2) -> 2x пикселей */
        else if (ssaa == 3) s = 1.7320508075688772; /* sqrt(3) -> 3x пикселей */
        else if (ssaa >= 4) s = 2.0;                /* 2x2     -> 4x пикселей */

        double dw = (double)base_w * s;
        double dh = (double)base_h * s;
        if (max_w > 0 && dw > (double)max_w) {
            double k = (double)max_w / dw;
            dw *= k;
            dh *= k;
        }
        if (max_h > 0 && dh > (double)max_h) {
            double k = (double)max_h / dh;
            dw *= k;
            dh *= k;
        }
        w = (int)(dw + 0.5);
        h = (int)(dh + 0.5);
        if (w < base_w) w = base_w;
        if (h < base_h) h = base_h;
    }
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
}

int video_config_get_res_count(void)
{
    return (int)(sizeof(g_video_resolutions) / sizeof(g_video_resolutions[0]));
}

const VideoResolution *video_config_get_res(int idx)
{
    int count = video_config_get_res_count();
    if (idx < 0 || idx >= count)
        idx = 0;
    if (idx == 0 && G_ENG())
        return &g_video_res_classic_eng;
    return &g_video_resolutions[idx];
}

int video_config_find_res_index(DWORD w, DWORD h)
{
    int count = video_config_get_res_count();
    for (int i = 0; i < count; ++i) {
        if (g_video_resolutions[i].width == w && g_video_resolutions[i].height == h)
            return i;
    }
    return 0;
}

static void clear_window_client(HWND hwnd)
{
    RECT cr;
    if (GetClientRect(hwnd, &cr) && cr.right > 0 && cr.bottom > 0) {
        HDC hdc = GetDC(hwnd);
        if (hdc) {
            PatBlt(hdc, 0, 0, cr.right, cr.bottom, BLACKNESS);
            ReleaseDC(hwnd, hdc);
        }
    }
}

void video_config_apply(HWND hwnd)
{
    if (!g_init)
        video_config_init();
    if (!hwnd || !IsWindow(hwnd) || g_applying)
        return;

    g_applying = TRUE;

    MONITORINFOEXA mi;
    refresh_monitor_info(hwnd, &mi);

    if (g_cfg.mode == VIDEO_MODE_WINDOWED) {
        restore_exclusive_fs();
        refresh_monitor_info(hwnd, &mi);

        LONG style = GetWindowLongA(hwnd, GWL_STYLE);
        style &= ~(WS_POPUP | WS_THICKFRAME | WS_MAXIMIZEBOX);
        style |= WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE;
        SetWindowLongA(hwnd, GWL_STYLE, style);

        LONG exstyle = GetWindowLongA(hwnd, GWL_EXSTYLE);
        exstyle &= ~WS_EX_TOPMOST;
        SetWindowLongA(hwnd, GWL_EXSTYLE, exstyle);

        RECT rc = { 0, 0, (LONG)g_cfg.width, (LONG)g_cfg.height };
        AdjustWindowRectEx(&rc, (DWORD)style, FALSE, (DWORD)exstyle);
        int win_w = rc.right - rc.left;
        int win_h = rc.bottom - rc.top;
        int work_w = mi.rcWork.right - mi.rcWork.left;
        int work_h = mi.rcWork.bottom - mi.rcWork.top;
        int x = mi.rcWork.left + (work_w - win_w) / 2;
        int y = mi.rcWork.top + (work_h - win_h) / 2;
        if (x < mi.rcWork.left) x = mi.rcWork.left;
        if (y < mi.rcWork.top)  y = mi.rcWork.top;

        SetWindowPos(hwnd, HWND_NOTOPMOST, x, y, win_w, win_h, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else if (g_cfg.mode == VIDEO_MODE_BORDERLESS) {
        restore_exclusive_fs();
        refresh_monitor_info(hwnd, &mi);

        LONG style = GetWindowLongA(hwnd, GWL_STYLE);
        style &= ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX |
                   WS_SYSMENU | WS_BORDER | WS_DLGFRAME);
        style |= WS_POPUP | WS_VISIBLE;
        SetWindowLongA(hwnd, GWL_STYLE, style);

        LONG exstyle = GetWindowLongA(hwnd, GWL_EXSTYLE);
        exstyle &= ~(WS_EX_TOPMOST | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE);
        SetWindowLongA(hwnd, GWL_EXSTYLE, exstyle);

        int mon_w = mi.rcMonitor.right - mi.rcMonitor.left;
        int mon_h = mi.rcMonitor.bottom - mi.rcMonitor.top;
        SetWindowPos(hwnd, HWND_NOTOPMOST,
                     mi.rcMonitor.left, mi.rcMonitor.top, mon_w, mon_h,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else { /* VIDEO_MODE_FULLSCREEN */
        const char *dev_name = mi.szDevice[0] ? mi.szDevice : NULL;
        DEVMODEA reg_dm;
        ZeroMemory(&reg_dm, sizeof(reg_dm));
        reg_dm.dmSize = sizeof(reg_dm);
        BOOL have_reg_dm = EnumDisplaySettingsA(dev_name, ENUM_REGISTRY_SETTINGS, &reg_dm);
        BOOL is_native_res = have_reg_dm &&
                             reg_dm.dmPelsWidth == g_cfg.width &&
                             reg_dm.dmPelsHeight == g_cfg.height;
        BOOL avoid_low_mode = (g_cfg.width <= 640 && g_cfg.height <= 480);

        if (is_native_res || avoid_low_mode) {
            /* Не переключаем физический видеорежим в 640x480 и не дёргаем драйвер на родном разрешении:
             * это сохраняет расположение иконок/окон на мультимониторных системах. */
            restore_exclusive_fs();
        } else {
            DEVMODEA best_dm;
            ZeroMemory(&best_dm, sizeof(best_dm));
            BOOL found_mode = FALSE;

            for (DWORD i = 0; ; ++i) {
                DEVMODEA dm;
                ZeroMemory(&dm, sizeof(dm));
                dm.dmSize = sizeof(dm);
                if (!EnumDisplaySettingsA(dev_name, i, &dm))
                    break;
                if (dm.dmPelsWidth == g_cfg.width &&
                    dm.dmPelsHeight == g_cfg.height &&
                    dm.dmBitsPerPel == 32) {
                    if (!found_mode || dm.dmDisplayFrequency > best_dm.dmDisplayFrequency) {
                        best_dm = dm;
                        found_mode = TRUE;
                    }
                }
            }

            if (found_mode) {
                best_dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
                if (best_dm.dmDisplayFrequency > 0)
                    best_dm.dmFields |= DM_DISPLAYFREQUENCY;
                LONG res = ChangeDisplaySettingsExA(dev_name, &best_dm, NULL, CDS_FULLSCREEN, NULL);
                if (res == DISP_CHANGE_SUCCESSFUL) {
                    g_in_exclusive_fs = TRUE;
                    if (dev_name)
                        lstrcpynA(g_fs_device, dev_name, sizeof(g_fs_device));
                    else
                        g_fs_device[0] = '\0';
                } else {
                    restore_exclusive_fs();
                }
            } else {
                /* Запрошенный режим (напр. 4K на 1440p/FullHD мониторе) не поддерживается аппаратно — borderless fallback */
                restore_exclusive_fs();
            }
        }

        refresh_monitor_info(hwnd, &mi);

        LONG style = GetWindowLongA(hwnd, GWL_STYLE);
        style &= ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX |
                   WS_SYSMENU | WS_BORDER | WS_DLGFRAME);
        style |= WS_POPUP | WS_VISIBLE;
        SetWindowLongA(hwnd, GWL_STYLE, style);

        int mon_w = mi.rcMonitor.right - mi.rcMonitor.left;
        int mon_h = mi.rcMonitor.bottom - mi.rcMonitor.top;
        SetWindowPos(hwnd, HWND_TOPMOST,
                     mi.rcMonitor.left, mi.rcMonitor.top, mon_w, mon_h,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }

    clear_window_client(hwnd);
    g_applying = FALSE;
}

void video_config_on_activate(HWND hwnd, BOOL active)
{
    if (!g_init || g_applying || !hwnd || !IsWindow(hwnd))
        return;

    if (!active) {
        if (g_in_exclusive_fs) {
            g_applying = TRUE;
            restore_exclusive_fs();
            SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            ShowWindow(hwnd, SW_MINIMIZE);
            g_applying = FALSE;
        } else if (g_cfg.mode == VIDEO_MODE_FULLSCREEN) {
            g_applying = TRUE;
            SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            g_applying = FALSE;
        }
    } else if (g_cfg.mode == VIDEO_MODE_FULLSCREEN) {
        if (IsIconic(hwnd))
            ShowWindow(hwnd, SW_RESTORE);
        video_config_apply(hwnd);
    }
}

void video_config_shutdown(void)
{
    restore_exclusive_fs();
}

void video_config_get_viewport(HWND hwnd, RECT *out_vp)
{
    if (!out_vp)
        return;
    if (!g_init)
        video_config_init();

    int cw = 640;
    int ch = 480;
    if (hwnd && IsWindow(hwnd)) {
        RECT cr;
        if (GetClientRect(hwnd, &cr) && cr.right > 0 && cr.bottom > 0) {
            cw = cr.right;
            ch = cr.bottom;
        }
    }

    out_vp->left   = 0;
    out_vp->top    = 0;
    out_vp->right  = cw;
    out_vp->bottom = ch;
}

BOOL WINAPI ParkanGetViewportRect(HWND hwnd, RECT *out_vp)
{
    if (!out_vp)
        return FALSE;
    video_config_get_viewport(hwnd, out_vp);
    return TRUE;
}
