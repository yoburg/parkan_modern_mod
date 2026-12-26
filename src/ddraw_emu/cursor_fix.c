/*
 * Перехват пользовательских координат и защита NGI32 для масштабирования экрана.
 *
 * Логический буфер PARKAN.EXE, NGI32.DLL и WALK3D.DLL фиксирован (640x480).
 * Модуль:
 * 1. Масштабирует SetCursorPos / ClipCursor в активный viewport (с учётом аспекта).
 * 2. Преобразует физические координаты мыши в логические (640x480) в PeekMessageA /
 *    DispatchMessageA и в сабклассе WndProc (WM_MOUSEMOVE..WM_MBUTTONDBLCLK).
 * 3. Подменяет USER32!GetWindowRect в IAT NGI32.DLL на логический rect (640x480),
 *    чтобы смена Windowed <-> Borderless <-> Fullscreen не сбивала рамки NGI32.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include "video_config.h"
#include "controls_config.h"
#include "energy_wheel.h"
#include "cockpit_16x9.h"
#include "walk3d_16x9.h"
#include "frame_interp.h"
#include "game_ver.h"

#define PARKAN_WINDOW_TITLE   "Parkan: Modern Mod"
#define PARKAN_WINDOW_TITLE_W L"Parkan: Modern Mod"

extern void ddraw_emu_refresh_present(void);
extern BOOL settings_menu_is_active(void);
extern BOOL settings_menu_is_paused(void);
extern void settings_menu_sync_audio_pause_cap(void);

static HWND    g_hwnd = NULL;
static HWND    g_subclassed_hwnd = NULL;
static WNDPROC g_orig_wndproc = NULL;
static DWORD   g_game_w = 640;
static DWORD   g_game_h = 480;
static BOOL    g_hooked = FALSE;
static BOOL    g_ngi_hooked = FALSE;
static BOOL    g_clipped = FALSE;
static BOOL    g_has_game_clip = FALSE;
static RECT    g_game_clip_rect = { 0, 0, 0, 0 };
static BOOL    g_in_sizemove = FALSE;
static BOOL    g_in_menuloop = FALSE;
static BOOL    g_dispatch_scaled = FALSE;
static BOOL    g_focus_pause_pending = FALSE;

void cursor_fix_clear_focus_pause_pending(void)
{
    g_focus_pause_pending = FALSE;
}

static void clear_space_inactive_flag(void)
{
    volatile DWORD *p = (volatile DWORD *)PV(0x004AA45Cu);
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery((const void *)p, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT)
        *p = 0u;
}

static BOOL is_game_loop_running(void)
{
    const volatile DWORD *p_init = (const volatile DWORD *)PV(0x004AA48Cu);
    const volatile BYTE  *p_quit = (const volatile BYTE  *)PV(0x004AA4B4u);
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((const void *)p_init, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;
    if (!VirtualQuery((const void *)p_quit, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;
    return (*p_init != 0u && *p_quit == 0u);
}

static __inline int get_active_wide_w(void)
{
    if (g_game_w != 640 || g_game_h != 480)
        return (int)g_game_w;
    if (walk3d_16x9_is_wide_surface())
        return walk3d_16x9_get_surface_w();
    if (cockpit_16x9_is_wide_surface())
        return cockpit_16x9_get_surface_w();
    return 640;
}

static __inline BOOL is_centered_640_overlay(void)
{
    return settings_menu_is_active() ||
           (walk3d_16x9_is_terminal_active() && !walk3d_16x9_is_wide_terminal());
}

typedef UINT_PTR (WINAPI *FnSetTimer)(HWND, UINT_PTR, UINT, TIMERPROC);
typedef BOOL     (WINAPI *FnKillTimer)(HWND, UINT_PTR);
typedef UINT     (WINAPI *FnTimePeriodCF)(UINT);

static BOOL    (WINAPI *real_SetCursorPos)(int X, int Y) = NULL;
static BOOL    (WINAPI *real_ClipCursor)(const RECT *lpRect) = NULL;
static BOOL    (WINAPI *real_PeekMessageA)(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg) = NULL;
static LRESULT (WINAPI *real_DispatchMessageA)(const MSG *lpMsg) = NULL;
static BOOL    (WINAPI *real_GetWindowRect)(HWND hWnd, LPRECT lpRect) = NULL;
static FnSetTimer  real_SetTimer  = NULL;
static FnKillTimer real_KillTimer = NULL;

static BOOL     g_space_timer_active = FALSE;
static HWND     g_space_timer_hwnd   = NULL;
static LONGLONG g_space_qpc_freq     = 0;
static LONGLONG g_space_next_tick    = 0;
static BOOL     g_timer_period_set   = FALSE;
static FnTimePeriodCF p_cf_timeBeginPeriod = NULL;
static FnTimePeriodCF p_cf_timeEndPeriod   = NULL;

static void space_timer_acquire_1ms(void)
{
    if (g_timer_period_set)
        return;
    if (!p_cf_timeBeginPeriod) {
        HMODULE hm = GetModuleHandleA("winmm.dll");
        if (!hm)
            hm = LoadLibraryA("winmm.dll");
        if (hm) {
            p_cf_timeBeginPeriod = (FnTimePeriodCF)GetProcAddress(hm, "timeBeginPeriod");
            p_cf_timeEndPeriod   = (FnTimePeriodCF)GetProcAddress(hm, "timeEndPeriod");
        }
    }
    if (p_cf_timeBeginPeriod) {
        p_cf_timeBeginPeriod(1);
        g_timer_period_set = TRUE;
    }
}

static void space_timer_release_1ms(void)
{
    if (!g_timer_period_set)
        return;
    if (p_cf_timeEndPeriod)
        p_cf_timeEndPeriod(1);
    g_timer_period_set = FALSE;
}

static void space_timer_activate(HWND hWnd)
{
    if (g_space_qpc_freq <= 0) {
        LARGE_INTEGER fq;
        if (QueryPerformanceFrequency(&fq) && fq.QuadPart > 0)
            g_space_qpc_freq = fq.QuadPart;
    }
    g_space_timer_active = TRUE;
    g_space_timer_hwnd   = hWnd;
    space_timer_acquire_1ms();
    if (g_space_qpc_freq > 0) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        int sp_fps = controls_get_space_fps();
        g_space_next_tick = now.QuadPart + g_space_qpc_freq / (LONGLONG)sp_fps;
    }
}

LPARAM cursor_fix_phys_to_game(HWND hwnd, LPARAM lParam)
{
    if (!hwnd || !IsWindow(hwnd) || g_game_w == 0 || g_game_h == 0)
        return lParam;

    RECT vp;
    video_config_get_viewport(hwnd, &vp);
    int vp_w = vp.right - vp.left;
    int vp_h = vp.bottom - vp.top;
    if (vp_w <= 0 || vp_h <= 0)
        return lParam;

    int px = (int)(short)LOWORD(lParam);
    int py = (int)(short)HIWORD(lParam);

    int gx, gy;
    int wide_w = get_active_wide_w();
    if (wide_w > 640) {
        int xoff = (wide_w - 640) / 2;
        int wx = MulDiv(px - vp.left, wide_w, vp_w);
        gy = MulDiv(py - vp.top, COCKPIT_16X9_H, vp_h);
        if (is_centered_640_overlay()) {
            gx = wx - xoff;
            if (gx < 0) gx = 0;
            if (gx >= (int)g_game_w) gx = (int)g_game_w - 1;
        } else {
            gx = wx;
            if (gx < 0) gx = 0;
            if (gx >= wide_w) gx = wide_w - 1;
        }
    } else {
        gx = MulDiv(px - vp.left, (int)g_game_w, vp_w);
        gy = MulDiv(py - vp.top,  (int)g_game_h, vp_h);
        if (gx < 0) gx = 0;
        if (gx >= (int)g_game_w) gx = (int)g_game_w - 1;
    }

    if (gy < 0) gy = 0;
    if (gy >= (int)g_game_h) gy = (int)g_game_h - 1;

    return MAKELPARAM((WORD)gx, (WORD)gy);
}

static void client_to_screen_pt(int x, int y, POINT *out)
{
    RECT vp;
    video_config_get_viewport(g_hwnd, &vp);
    int vp_w = vp.right - vp.left;
    int vp_h = vp.bottom - vp.top;

    if (vp_w > 0 && vp_h > 0 && g_game_w > 0 && g_game_h > 0) {
        int wide_w = get_active_wide_w();
        if (wide_w > 640) {
            int xoff = (wide_w - 640) / 2;
            int cx_wide = is_centered_640_overlay() ? (x + xoff) : x;
            x = vp.left + MulDiv(cx_wide, vp_w, wide_w);
            y = vp.top  + MulDiv(y, vp_h, COCKPIT_16X9_H);
        } else {
            x = vp.left + MulDiv(x, vp_w, (int)g_game_w);
            y = vp.top  + MulDiv(y, vp_h, (int)g_game_h);
        }
    }
    if (x < vp.left) x = vp.left;
    if (x >= vp.right) x = vp.right - 1;
    if (y < vp.top) y = vp.top;
    if (y >= vp.bottom) y = vp.bottom - 1;

    out->x = x;
    out->y = y;
    ClientToScreen(g_hwnd, out);
}

void cursor_fix_set_game_pos(int gx, int gy)
{
    if (!g_hwnd || !IsWindow(g_hwnd) || !real_SetCursorPos)
        return;
    if (GetForegroundWindow() != g_hwnd || IsIconic(g_hwnd))
        return;

    POINT pt;
    client_to_screen_pt(gx, gy, &pt);
    real_SetCursorPos(pt.x, pt.y);
}

BOOL cursor_fix_get_game_pos_unclamped(HWND hwnd, int *out_gx, int *out_gy)
{
    if (!hwnd || !IsWindow(hwnd) || !out_gx || !out_gy || g_game_w == 0 || g_game_h == 0)
        return FALSE;

    POINT pt;
    if (!GetCursorPos(&pt))
        return FALSE;
    if (!ScreenToClient(hwnd, &pt))
        return FALSE;

    RECT vp;
    video_config_get_viewport(hwnd, &vp);
    int vp_w = vp.right - vp.left;
    int vp_h = vp.bottom - vp.top;
    if (vp_w <= 0 || vp_h <= 0)
        return FALSE;

    int wide_w = get_active_wide_w();
    if (wide_w > 640) {
        int xoff = (wide_w - 640) / 2;
        int wx = MulDiv(pt.x - vp.left, wide_w, vp_w);
        *out_gx = is_centered_640_overlay() ? (wx - xoff) : wx;
        *out_gy = MulDiv(pt.y - vp.top, COCKPIT_16X9_H, vp_h);
    } else {
        *out_gx = MulDiv(pt.x - vp.left, (int)g_game_w, vp_w);
        *out_gy = MulDiv(pt.y - vp.top,  (int)g_game_h, vp_h);
    }
    return TRUE;
}

static BOOL WINAPI hook_SetCursorPos(int X, int Y)
{
    if (!g_hwnd || !IsWindow(g_hwnd))
        return real_SetCursorPos ? real_SetCursorPos(X, Y) : TRUE;
    if (GetForegroundWindow() != g_hwnd || IsIconic(g_hwnd))
        return TRUE;

    POINT pt;
    client_to_screen_pt(X, Y, &pt);
    return real_SetCursorPos(pt.x, pt.y);
}

static BOOL get_visible_window_rect(HWND hwnd, RECT *out_rc)
{
    if (!hwnd || !out_rc)
        return FALSE;

    typedef HRESULT (WINAPI *FnDwmGetWindowAttribute)(HWND, DWORD, PVOID, DWORD);
    static BOOL s_dwm_checked = FALSE;
    static FnDwmGetWindowAttribute s_dwm_get_attr = NULL;
    if (!s_dwm_checked) {
        s_dwm_checked = TRUE;
        HMODULE dwm = GetModuleHandleA("dwmapi.dll");
        if (!dwm)
            dwm = LoadLibraryA("dwmapi.dll");
        if (dwm)
            s_dwm_get_attr = (FnDwmGetWindowAttribute)GetProcAddress(dwm, "DwmGetWindowAttribute");
    }

    if (s_dwm_get_attr) {
        RECT ext_rc;
        if (SUCCEEDED(s_dwm_get_attr(hwnd, 9u /* DWMWA_EXTENDED_FRAME_BOUNDS */, &ext_rc, sizeof(ext_rc))) &&
            ext_rc.right > ext_rc.left && ext_rc.bottom > ext_rc.top) {
            *out_rc = ext_rc;
            return TRUE;
        }
    }

    if (real_GetWindowRect ? real_GetWindowRect(hwnd, out_rc) : GetWindowRect(hwnd, out_rc))
        return (out_rc->right > out_rc->left && out_rc->bottom > out_rc->top);
    return FALSE;
}

static BOOL compute_desired_clip_rect(RECT *out_rc)
{
    if (!out_rc || !g_hwnd || !IsWindow(g_hwnd) || !IsWindowVisible(g_hwnd) || IsIconic(g_hwnd))
        return FALSE;
    if (GetForegroundWindow() != g_hwnd)
        return FALSE;
    if (g_in_sizemove || g_in_menuloop)
        return FALSE;

    RECT cr;
    if (!GetClientRect(g_hwnd, &cr) || cr.right <= cr.left || cr.bottom <= cr.top)
        return FALSE;
    POINT ctl = { cr.left, cr.top }, cbr = { cr.right, cr.bottom };
    ClientToScreen(g_hwnd, &ctl);
    ClientToScreen(g_hwnd, &cbr);
    RECT client_rc = { ctl.x, ctl.y, cbr.x, cbr.y };
    if (client_rc.right <= client_rc.left || client_rc.bottom <= client_rc.top)
        return FALSE;

    if (g_has_game_clip) {
        RECT vp;
        video_config_get_viewport(g_hwnd, &vp);
        int vp_w = vp.right - vp.left;
        int vp_h = vp.bottom - vp.top;

        LONG l = g_game_clip_rect.left, t = g_game_clip_rect.top;
        LONG r = g_game_clip_rect.right, b = g_game_clip_rect.bottom;
        if (vp_w > 0 && vp_h > 0 && g_game_w > 0 && g_game_h > 0) {
            int wide_w = get_active_wide_w();
            if (wide_w > 640) {
                int xoff = (wide_w - 640) / 2;
                int target_w = is_centered_640_overlay() ? (int)g_game_w : wide_w;
                if (l <= 0 && r >= target_w && t <= 0 && b >= (LONG)g_game_h) {
                    l = vp.left; t = vp.top; r = vp.right; b = vp.bottom;
                } else if (is_centered_640_overlay()) {
                    l = vp.left + MulDiv(l + xoff, vp_w, wide_w);
                    t = vp.top  + MulDiv(t, vp_h, COCKPIT_16X9_H);
                    r = vp.left + MulDiv(r + xoff, vp_w, wide_w);
                    b = vp.top  + MulDiv(b, vp_h, COCKPIT_16X9_H);
                } else {
                    l = vp.left + MulDiv(l, vp_w, wide_w);
                    t = vp.top  + MulDiv(t, vp_h, COCKPIT_16X9_H);
                    r = vp.left + MulDiv(r, vp_w, wide_w);
                    b = vp.top  + MulDiv(b, vp_h, COCKPIT_16X9_H);
                }
            } else {
                l = vp.left + MulDiv(l, vp_w, (int)g_game_w);
                t = vp.top  + MulDiv(t, vp_h, (int)g_game_h);
                r = vp.left + MulDiv(r, vp_w, (int)g_game_w);
                b = vp.top  + MulDiv(b, vp_h, (int)g_game_h);
            }
        }
        if (l < vp.left)   l = vp.left;
        if (t < vp.top)    t = vp.top;
        if (r > vp.right)  r = vp.right;
        if (b > vp.bottom) b = vp.bottom;
        if (r > l && b > t) {
            vp.left = l; vp.top = t; vp.right = r; vp.bottom = b;
        }

        POINT tl = { vp.left, vp.top }, br = { vp.right, vp.bottom };
        ClientToScreen(g_hwnd, &tl);
        ClientToScreen(g_hwnd, &br);
        RECT screen_rc = { tl.x, tl.y, br.x, br.y };
        RECT clipped_rc;
        if (IntersectRect(&clipped_rc, &screen_rc, &client_rc)) {
            *out_rc = clipped_rc;
            return TRUE;
        }
        *out_rc = client_rc;
        return TRUE;
    }

    VideoConfig vcfg;
    video_config_get(&vcfg);
    if (vcfg.mode == VIDEO_MODE_WINDOWED && !controls_is_walk3d_mouselook_active(g_hwnd)) {
        RECT win_rc;
        if (get_visible_window_rect(g_hwnd, &win_rc)) {
            *out_rc = win_rc;
            return TRUE;
        }
    }

    *out_rc = client_rc;
    return TRUE;
}

static void release_cursor_clip(BOOL clear_game_clip)
{
    if (clear_game_clip)
        g_has_game_clip = FALSE;
    if (g_clipped && real_ClipCursor) {
        g_clipped = FALSE;
        real_ClipCursor(NULL);
    }
}

static void sync_cursor_clip(void)
{
    if (!real_ClipCursor)
        return;

    RECT want_rc;
    if (compute_desired_clip_rect(&want_rc)) {
        RECT cur_rc;
        if (!g_clipped || !GetClipCursor(&cur_rc) || !EqualRect(&cur_rc, &want_rc)) {
            if (real_ClipCursor(&want_rc))
                g_clipped = TRUE;
        }
    } else {
        release_cursor_clip(FALSE);
    }
}

static BOOL WINAPI hook_ClipCursor(const RECT *lpRect)
{
    if (!real_ClipCursor)
        return TRUE;
    if (!lpRect) {
        g_has_game_clip = FALSE;
        sync_cursor_clip();
        return TRUE;
    }
    g_has_game_clip = TRUE;
    g_game_clip_rect = *lpRect;
    sync_cursor_clip();
    return TRUE;
}

BOOL cursor_fix_clip_game_rect(const RECT *lpRect)
{
    return hook_ClipCursor(lpRect);
}

static UINT_PTR WINAPI hook_SetTimer(HWND hWnd, UINT_PTR nIDEvent, UINT uElapse, TIMERPROC lpTimerFunc)
{
    if (nIDEvent == 123u && lpTimerFunc == NULL) {
        space_timer_activate(hWnd);
        return real_SetTimer ? real_SetTimer(hWnd, nIDEvent, 250u, NULL) : 123u;
    }
    return real_SetTimer ? real_SetTimer(hWnd, nIDEvent, uElapse, lpTimerFunc) : 0;
}

static BOOL WINAPI hook_KillTimer(HWND hWnd, UINT_PTR uIDEvent)
{
    if (uIDEvent == 123u && (!g_space_timer_hwnd || hWnd == g_space_timer_hwnd)) {
        g_space_timer_active = FALSE;
        g_space_timer_hwnd   = NULL;
        space_timer_release_1ms();
    }
    return real_KillTimer ? real_KillTimer(hWnd, uIDEvent) : FALSE;
}

static BOOL WINAPI hook_PeekMessageA(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg)
{
    if ((wRemoveMsg & PM_REMOVE) && wMsgFilterMin == 0u && wMsgFilterMax == 0u && lpMsg != NULL) {
        if (g_hwnd)
            controls_poll_extra_mouse(g_hwnd);
        for (;;) {
            BOOL ok = real_PeekMessageA(lpMsg, hWnd, 0u, 0u, wRemoveMsg);
            if (!ok)
                break;
            if (lpMsg->message == WM_TIMER && lpMsg->wParam == 123u &&
                lpMsg->hwnd != NULL &&
                (lpMsg->hwnd == g_space_timer_hwnd || (!g_space_timer_active && lpMsg->hwnd == g_hwnd))) {
                if (!g_space_timer_active) {
                    space_timer_activate(lpMsg->hwnd);
                    if (real_SetTimer)
                        real_SetTimer(lpMsg->hwnd, 123u, 250u, NULL);
                }
                continue;
            }
            if (g_hwnd && lpMsg->hwnd == g_hwnd &&
                lpMsg->message >= 0x0200u && lpMsg->message <= 0x0209u) {
                lpMsg->lParam = cursor_fix_phys_to_game(g_hwnd, lpMsg->lParam);
            }
            return TRUE;
        }

        if (g_space_timer_active && g_space_timer_hwnd &&
            (hWnd == NULL || hWnd == g_space_timer_hwnd) &&
            !settings_menu_is_active() && !cockpit_16x9_is_walk3d() &&
            g_space_qpc_freq > 0) {
            LARGE_INTEGER now_qpc;
            QueryPerformanceCounter(&now_qpc);
            int sp_fps = controls_get_space_fps();
            LONGLONG period = g_space_qpc_freq / (LONGLONG)sp_fps;
            if (now_qpc.QuadPart >= g_space_next_tick) {
                g_space_next_tick += period;
                if (now_qpc.QuadPart - g_space_next_tick > period * 2)
                    g_space_next_tick = now_qpc.QuadPart + period;
                lpMsg->hwnd    = g_space_timer_hwnd;
                lpMsg->message = WM_TIMER;
                lpMsg->wParam  = 123u;
                lpMsg->lParam  = 0;
                lpMsg->time    = GetTickCount();
                GetCursorPos(&lpMsg->pt);
                return TRUE;
            }

            frame_interp_tick(g_hwnd);
            VideoConfig vcfg;
            video_config_get(&vcfg);
            if (video_config_get_effective_fps(&vcfg) <= 0) {
                LONGLONG rem = g_space_next_tick - now_qpc.QuadPart;
                if (rem > (g_space_qpc_freq * 2LL) / 1000LL)
                    Sleep(1);
            }
            return FALSE;
        }

        frame_interp_tick(g_hwnd);
        return FALSE;
    }

    BOOL ok = real_PeekMessageA(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, wRemoveMsg);
    if (ok && lpMsg && g_hwnd && lpMsg->hwnd == g_hwnd &&
        lpMsg->message >= 0x0200u && lpMsg->message <= 0x0209u) {
        lpMsg->lParam = cursor_fix_phys_to_game(g_hwnd, lpMsg->lParam);
    } else if (!ok && (wRemoveMsg & PM_REMOVE)) {
        frame_interp_tick(g_hwnd);
    }
    return ok;
}

static LRESULT WINAPI hook_DispatchMessageA(const MSG *lpMsg)
{
    if (lpMsg && g_hwnd && lpMsg->hwnd == g_hwnd &&
        lpMsg->message >= 0x0200u && lpMsg->message <= 0x0209u) {
        BOOL prev = g_dispatch_scaled;
        g_dispatch_scaled = TRUE;
        LRESULT res = real_DispatchMessageA(lpMsg);
        g_dispatch_scaled = prev;
        return res;
    }
    return real_DispatchMessageA(lpMsg);
}

static BOOL WINAPI hook_ngi_GetWindowRect(HWND hWnd, LPRECT lpRect)
{
    if (lpRect && g_hwnd && hWnd == g_hwnd && IsWindow(hWnd)) {
        POINT tl = { 0, 0 };
        ClientToScreen(hWnd, &tl);
        int wide_w = get_active_wide_w();
        lpRect->left   = tl.x;
        lpRect->top    = tl.y;
        lpRect->right  = tl.x + (LONG)((wide_w > 640) ? wide_w : (int)(g_game_w ? g_game_w : 640));
        lpRect->bottom = tl.y + (LONG)(g_game_h ? g_game_h : 480);
        return TRUE;
    }
    return real_GetWindowRect ? real_GetWindowRect(hWnd, lpRect) : FALSE;
}

static LRESULT CALLBACK subclass_wndproc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_SETTEXT) {
        lParam = IsWindowUnicode(hwnd) ? (LPARAM)PARKAN_WINDOW_TITLE_W : (LPARAM)PARKAN_WINDOW_TITLE;
    }

    if (msg == WM_ERASEBKGND) {
        HDC hdc = (HDC)wParam;
        RECT cr;
        if (hdc && GetClientRect(hwnd, &cr))
            PatBlt(hdc, 0, 0, cr.right, cr.bottom, BLACKNESS);
        return 1;
    }

    if (msg == WM_GETMINMAXINFO) {
        LPMINMAXINFO mmi = (LPMINMAXINFO)lParam;
        LRESULT r = g_orig_wndproc ? CallWindowProcA(g_orig_wndproc, hwnd, msg, wParam, lParam)
                                   : DefWindowProcA(hwnd, msg, wParam, lParam);
        VideoConfig cfg;
        video_config_get(&cfg);
        LONG min_w = (cfg.width + 64 > 4096) ? (LONG)(cfg.width + 64) : 4096;
        LONG min_h = (cfg.height + 128 > 2400) ? (LONG)(cfg.height + 128) : 2400;
        if (mmi->ptMaxTrackSize.x < min_w) mmi->ptMaxTrackSize.x = min_w;
        if (mmi->ptMaxTrackSize.y < min_h) mmi->ptMaxTrackSize.y = min_h;
        return r;
    }

    if (msg == WM_PAINT && (settings_menu_is_active() || energy_wheel_is_active())) {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        ddraw_emu_refresh_present();
        return 0;
    }

    if (msg == WM_SETCURSOR && (settings_menu_is_active() || energy_wheel_is_active()) &&
        LOWORD(lParam) == HTCLIENT) {
        HCURSOR hc = *(HCURSOR *)PV(0x004A6B0Cu);
        if (hc)
            SetCursor(hc);
        return TRUE;
    }

    if (msg == WM_SYSCOMMAND && energy_wheel_is_active() && (wParam & 0xFFF0u) == SC_KEYMENU)
        return 0;

    if (msg == WM_ACTIVATEAPP) {
        VideoConfig vcfg;
        video_config_get(&vcfg);

        if (!wParam) {
            controls_on_focus_lost(hwnd);
            g_in_sizemove = FALSE;
            g_in_menuloop = FALSE;
            release_cursor_clip(TRUE);
            video_config_on_activate(hwnd, FALSE);

            if (vcfg.mode == VIDEO_MODE_FULLSCREEN) {
                if (!settings_menu_is_paused() && !g_focus_pause_pending && is_game_loop_running()) {
                    g_focus_pause_pending = TRUE;
                    PostMessageA(hwnd, WM_KEYDOWN, VK_ESCAPE, (LPARAM)0x00010001u);
                    PostMessageA(hwnd, WM_KEYUP,   VK_ESCAPE, (LPARAM)0xC0010001u);
                }
            } else {
                clear_space_inactive_flag();
            }
        } else {
            g_focus_pause_pending = FALSE;
            clear_space_inactive_flag();
            video_config_on_activate(hwnd, TRUE);
            ddraw_emu_refresh_present();
            sync_cursor_clip();
        }
        return 0;
    } else if (msg == WM_ACTIVATE) {
        if (LOWORD(wParam) == WA_INACTIVE)
            release_cursor_clip(TRUE);
    } else if (msg == WM_KILLFOCUS) {
        release_cursor_clip(TRUE);
    } else if (msg == WM_ENTERSIZEMOVE) {
        g_in_sizemove = TRUE;
        release_cursor_clip(FALSE);
    } else if (msg == WM_EXITSIZEMOVE) {
        g_in_sizemove = FALSE;
        sync_cursor_clip();
    } else if (msg == WM_ENTERMENULOOP) {
        g_in_menuloop = TRUE;
        release_cursor_clip(FALSE);
    } else if (msg == WM_EXITMENULOOP) {
        g_in_menuloop = FALSE;
        sync_cursor_clip();
    } else if (msg == WM_NCLBUTTONDOWN) {
        if (wParam == HTCAPTION || wParam == HTSYSMENU ||
            (wParam >= HTLEFT && wParam <= HTBOTTOMRIGHT)) {
            g_in_sizemove = TRUE;
            release_cursor_clip(FALSE);
            LRESULT nc_res = g_orig_wndproc ? CallWindowProcA(g_orig_wndproc, hwnd, msg, wParam, lParam)
                                            : DefWindowProcA(hwnd, msg, wParam, lParam);
            g_in_sizemove = FALSE;
            sync_cursor_clip();
            return nc_res;
        }
    } else if (msg == WM_DESTROY) {
        g_focus_pause_pending = FALSE;
        g_in_sizemove = FALSE;
        g_in_menuloop = FALSE;
        g_space_timer_active = FALSE;
        g_space_timer_hwnd = NULL;
        space_timer_release_1ms();
        release_cursor_clip(TRUE);
        controls_on_focus_lost(hwnd);
        controls_shutdown();
        video_config_shutdown();
    } else if (msg >= 0x0200u && msg <= 0x0209u && !g_dispatch_scaled) {
        lParam = cursor_fix_phys_to_game(hwnd, lParam);
    }

    LRESULT ctrl_res = 0;
    if (controls_handle_wndproc_msg(hwnd, &msg, &wParam, &lParam, &ctrl_res))
        return ctrl_res;

    LRESULT res = g_orig_wndproc ? CallWindowProcA(g_orig_wndproc, hwnd, msg, wParam, lParam)
                                 : DefWindowProcA(hwnd, msg, wParam, lParam);
    if (msg == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE)
        sync_cursor_clip();
    else if (msg == WM_SETFOCUS || msg == WM_MOVE || msg == WM_SIZE || msg == WM_DISPLAYCHANGE)
        sync_cursor_clip();
    if (msg == WM_KEYDOWN || msg == WM_KEYUP)
        settings_menu_sync_audio_pause_cap();
    if (msg == WM_PAINT)
        ddraw_emu_refresh_present();
    return res;
}

static void patch_module_iat(HMODULE mod, BOOL is_ngi)
{
    if (!mod)
        return;
    BYTE *base = (BYTE *)mod;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE)
        return;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE)
        return;

    DWORD dir_rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!dir_rva)
        return;

    IMAGE_IMPORT_DESCRIPTOR *imp = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir_rva);
    for (; imp->Name; ++imp) {
        const char *dll = (const char *)(base + imp->Name);
        if (_stricmp(dll, "USER32.dll") != 0)
            continue;

        IMAGE_THUNK_DATA *iat = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk);
        IMAGE_THUNK_DATA *orig = imp->OriginalFirstThunk
                                 ? (IMAGE_THUNK_DATA *)(base + imp->OriginalFirstThunk)
                                 : iat;

        for (; iat->u1.Function; ++iat, ++orig) {
            void *target = NULL;
            const char *name = NULL;
            if (!(orig->u1.Ordinal & IMAGE_ORDINAL_FLAG)) {
                IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + orig->u1.AddressOfData);
                name = (const char *)ibn->Name;
            }

            if (is_ngi) {
                if ((name && strcmp(name, "GetWindowRect") == 0) ||
                    (real_GetWindowRect && (void *)(DWORD_PTR)iat->u1.Function == (void *)real_GetWindowRect))
                    target = (void *)hook_ngi_GetWindowRect;
            } else {
                if ((name && strcmp(name, "SetCursorPos") == 0) ||
                    (real_SetCursorPos && (void *)(DWORD_PTR)iat->u1.Function == (void *)real_SetCursorPos))
                    target = (void *)hook_SetCursorPos;
                else if ((name && strcmp(name, "ClipCursor") == 0) ||
                         (real_ClipCursor && (void *)(DWORD_PTR)iat->u1.Function == (void *)real_ClipCursor))
                    target = (void *)hook_ClipCursor;
                else if ((name && strcmp(name, "PeekMessageA") == 0) ||
                         (real_PeekMessageA && (void *)(DWORD_PTR)iat->u1.Function == (void *)real_PeekMessageA))
                    target = (void *)hook_PeekMessageA;
                else if ((name && strcmp(name, "DispatchMessageA") == 0) ||
                         (real_DispatchMessageA && (void *)(DWORD_PTR)iat->u1.Function == (void *)real_DispatchMessageA))
                    target = (void *)hook_DispatchMessageA;
                else if ((name && strcmp(name, "SetTimer") == 0) ||
                         (real_SetTimer && (void *)(DWORD_PTR)iat->u1.Function == (void *)real_SetTimer))
                    target = (void *)hook_SetTimer;
                else if ((name && strcmp(name, "KillTimer") == 0) ||
                         (real_KillTimer && (void *)(DWORD_PTR)iat->u1.Function == (void *)real_KillTimer))
                    target = (void *)hook_KillTimer;
            }

            if (target) {
                DWORD old_prot = 0;
                if (VirtualProtect(&iat->u1.Function, sizeof(DWORD_PTR), PAGE_READWRITE, &old_prot)) {
                    iat->u1.Function = (DWORD_PTR)target;
                    VirtualProtect(&iat->u1.Function, sizeof(DWORD_PTR), old_prot, &old_prot);
                }
            }
        }
    }
}

void cursor_fix_attach(HWND hwnd, DWORD width, DWORD height)
{
    if (hwnd && IsWindow(hwnd)) {
        g_hwnd = hwnd;
        if (g_subclassed_hwnd != hwnd) {
            WNDPROC cur = (WNDPROC)(DWORD_PTR)GetWindowLongA(hwnd, GWL_WNDPROC);
            if (cur != subclass_wndproc) {
                g_orig_wndproc = (WNDPROC)(DWORD_PTR)SetWindowLongA(hwnd, GWL_WNDPROC, (LONG)(DWORD_PTR)subclass_wndproc);
                g_subclassed_hwnd = hwnd;
            }
            SetWindowTextA(hwnd, PARKAN_WINDOW_TITLE);
        } else {
            char cur_title[64] = {0};
            if (GetWindowTextA(hwnd, cur_title, (int)sizeof(cur_title)) <= 0 ||
                strcmp(cur_title, PARKAN_WINDOW_TITLE) != 0) {
                SetWindowTextA(hwnd, PARKAN_WINDOW_TITLE);
            }
        }
    }
    if (width > 0 && height > 0) {
        g_game_w = width;
        g_game_h = height;
    }

    if (!g_hooked) {
        HMODULE u32 = GetModuleHandleA("USER32.dll");
        if (u32) {
            real_SetCursorPos     = (void *)GetProcAddress(u32, "SetCursorPos");
            real_ClipCursor       = (void *)GetProcAddress(u32, "ClipCursor");
            real_PeekMessageA     = (void *)GetProcAddress(u32, "PeekMessageA");
            real_DispatchMessageA = (void *)GetProcAddress(u32, "DispatchMessageA");
            real_GetWindowRect    = (void *)GetProcAddress(u32, "GetWindowRect");
            real_SetTimer         = (FnSetTimer)GetProcAddress(u32, "SetTimer");
            real_KillTimer        = (FnKillTimer)GetProcAddress(u32, "KillTimer");
        }
        patch_module_iat(GetModuleHandleA(NULL), FALSE);
        patch_module_iat(GetModuleHandleA("walk3d.dll"), FALSE);
        g_hooked = TRUE;
    }
    if (!g_ngi_hooked) {
        HMODULE ngi = GetModuleHandleA("ngi32.dll");
        if (ngi) {
            patch_module_iat(ngi, TRUE);
            g_ngi_hooked = TRUE;
        }
    }
    sync_cursor_clip();
}

void cursor_fix_patch_walk3d_iat(void)
{
    if (!g_hooked)
        return;
    HMODULE wmod = GetModuleHandleA("walk3d.dll");
    if (wmod)
        patch_module_iat(wmod, FALSE);
}

void cursor_fix_on_present(void)
{
    sync_cursor_clip();
}
