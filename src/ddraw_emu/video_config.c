#include "video_config.h"
#include <stdio.h>
#include <string.h>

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

static VideoConfig g_cfg = { 640, 480, VIDEO_ASPECT_4_3, VIDEO_MODE_WINDOWED };
static BOOL        g_init = FALSE;
static BOOL        g_applying = FALSE;
static BOOL        g_in_exclusive_fs = FALSE;
static char        g_fs_device[32] = {0};
static char        g_ini_path[MAX_PATH] = "parkan_video.ini";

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
            _snprintf_s(g_ini_path, sizeof(g_ini_path), _TRUNCATE, "%sparkan_video.ini", exe);
        }
    }
}

static void normalize_config(VideoConfig *cfg)
{
    if (cfg->width < 320 || cfg->width > 7680 || cfg->height < 240 || cfg->height > 4320) {
        cfg->width = 640;
        cfg->height = 480;
    }
    if (cfg->aspect < 0 || cfg->aspect >= VIDEO_ASPECT_COUNT)
        cfg->aspect = VIDEO_ASPECT_4_3;
    if (cfg->mode < 0 || cfg->mode >= VIDEO_MODE_COUNT)
        cfg->mode = VIDEO_MODE_WINDOWED;
}

static void restore_exclusive_fs(void)
{
    if (g_in_exclusive_fs) {
        ChangeDisplaySettingsExA(g_fs_device[0] ? g_fs_device : NULL, NULL, NULL, 0, NULL);
        g_in_exclusive_fs = FALSE;
        g_fs_device[0] = '\0';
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
    loaded.aspect = (int)GetPrivateProfileIntA("Video",   "Aspect", VIDEO_ASPECT_4_3, g_ini_path);
    loaded.mode   = (int)GetPrivateProfileIntA("Video",   "Mode",   VIDEO_MODE_WINDOWED, g_ini_path);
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

int video_config_get_res_count(void)
{
    return (int)(sizeof(g_video_resolutions) / sizeof(g_video_resolutions[0]));
}

const VideoResolution *video_config_get_res(int idx)
{
    int count = video_config_get_res_count();
    if (idx < 0 || idx >= count)
        return &g_video_resolutions[0];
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

    HMONITOR hmon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXA mi;
    ZeroMemory(&mi, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoA(hmon, (LPMONITORINFO)&mi)) {
        mi.rcMonitor.left = 0;
        mi.rcMonitor.top = 0;
        mi.rcMonitor.right = GetSystemMetrics(SM_CXSCREEN);
        mi.rcMonitor.bottom = GetSystemMetrics(SM_CYSCREEN);
        mi.rcWork = mi.rcMonitor;
        mi.szDevice[0] = '\0';
    }

    if (g_cfg.mode == VIDEO_MODE_WINDOWED) {
        restore_exclusive_fs();
        if (!GetMonitorInfoA(hmon, (LPMONITORINFO)&mi)) {
            mi.rcWork.left = 0;
            mi.rcWork.top = 0;
            mi.rcWork.right = GetSystemMetrics(SM_CXSCREEN);
            mi.rcWork.bottom = GetSystemMetrics(SM_CYSCREEN);
        }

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
        GetMonitorInfoA(hmon, (LPMONITORINFO)&mi);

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
        DEVMODEA best_dm;
        ZeroMemory(&best_dm, sizeof(best_dm));
        BOOL found_mode = FALSE;
        const char *dev_name = mi.szDevice[0] ? mi.szDevice : NULL;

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
            /* Запрошенный режим (напр. 4K на FullHD мониторе) не поддерживается аппаратно — borderless fallback */
            restore_exclusive_fs();
        }

        GetMonitorInfoA(hmon, (LPMONITORINFO)&mi);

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

    int num = 4, den = 3;
    if (g_cfg.aspect == VIDEO_ASPECT_16_9) {
        num = 16;
        den = 9;
    } else if (g_cfg.aspect == VIDEO_ASPECT_21_9) {
        num = 21;
        den = 9;
    }

    int vp_w, vp_h;
    if ((LONGLONG)cw * den >= (LONGLONG)ch * num) {
        vp_h = ch;
        vp_w = MulDiv(ch, num, den);
        if (vp_w > cw) vp_w = cw;
    } else {
        vp_w = cw;
        vp_h = MulDiv(cw, den, num);
        if (vp_h > ch) vp_h = ch;
    }
    if (vp_w < 1) vp_w = 1;
    if (vp_h < 1) vp_h = 1;

    int vp_x = (cw - vp_w) / 2;
    int vp_y = (ch - vp_h) / 2;
    out_vp->left   = vp_x;
    out_vp->top    = vp_y;
    out_vp->right  = vp_x + vp_w;
    out_vp->bottom = vp_y + vp_h;
}

BOOL WINAPI ParkanGetViewportRect(HWND hwnd, RECT *out_vp)
{
    if (!out_vp)
        return FALSE;
    video_config_get_viewport(hwnd, out_vp);
    return TRUE;
}
