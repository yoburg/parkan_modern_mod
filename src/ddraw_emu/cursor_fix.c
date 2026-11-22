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

extern void ddraw_emu_refresh_present(void);
extern BOOL settings_menu_is_active(void);

static HWND    g_hwnd = NULL;
static HWND    g_subclassed_hwnd = NULL;
static WNDPROC g_orig_wndproc = NULL;
static DWORD   g_game_w = 640;
static DWORD   g_game_h = 480;
static BOOL    g_hooked = FALSE;
static BOOL    g_ngi_hooked = FALSE;
static BOOL    g_clipped = FALSE;
static BOOL    g_dispatch_scaled = FALSE;

static BOOL    (WINAPI *real_SetCursorPos)(int X, int Y) = NULL;
static BOOL    (WINAPI *real_ClipCursor)(const RECT *lpRect) = NULL;
static BOOL    (WINAPI *real_PeekMessageA)(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg) = NULL;
static LRESULT (WINAPI *real_DispatchMessageA)(const MSG *lpMsg) = NULL;
static BOOL    (WINAPI *real_GetWindowRect)(HWND hWnd, LPRECT lpRect) = NULL;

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

    int gx = MulDiv(px - vp.left, (int)g_game_w, vp_w);
    int gy = MulDiv(py - vp.top,  (int)g_game_h, vp_h);

    if (gx < 0) gx = 0;
    if (gx >= (int)g_game_w) gx = (int)g_game_w - 1;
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
        x = vp.left + MulDiv(x, vp_w, (int)g_game_w);
        y = vp.top  + MulDiv(y, vp_h, (int)g_game_h);
    }
    if (x < vp.left) x = vp.left;
    if (x >= vp.right) x = vp.right - 1;
    if (y < vp.top) y = vp.top;
    if (y >= vp.bottom) y = vp.bottom - 1;

    out->x = x;
    out->y = y;
    ClientToScreen(g_hwnd, out);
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

static BOOL WINAPI hook_ClipCursor(const RECT *lpRect)
{
    if (!real_ClipCursor)
        return TRUE;
    if (!lpRect) {
        g_clipped = FALSE;
        return real_ClipCursor(NULL);
    }
    if (!g_hwnd || !IsWindow(g_hwnd) || GetForegroundWindow() != g_hwnd || IsIconic(g_hwnd)) {
        g_clipped = FALSE;
        return real_ClipCursor(NULL);
    }

    RECT vp;
    video_config_get_viewport(g_hwnd, &vp);
    int vp_w = vp.right - vp.left;
    int vp_h = vp.bottom - vp.top;

    LONG l = lpRect->left, t = lpRect->top, r = lpRect->right, b = lpRect->bottom;
    if (vp_w > 0 && vp_h > 0 && g_game_w > 0 && g_game_h > 0) {
        l = vp.left + MulDiv(l, vp_w, (int)g_game_w);
        t = vp.top  + MulDiv(t, vp_h, (int)g_game_h);
        r = vp.left + MulDiv(r, vp_w, (int)g_game_w);
        b = vp.top  + MulDiv(b, vp_h, (int)g_game_h);
    }
    if (l < vp.left)   l = vp.left;
    if (t < vp.top)    t = vp.top;
    if (r > vp.right)  r = vp.right;
    if (b > vp.bottom) b = vp.bottom;
    if (r <= l || b <= t) {
        /* пустой прямоугольник заменяем на полный viewport */
    } else {
        vp.left = l; vp.top = t; vp.right = r; vp.bottom = b;
    }

    POINT tl = { vp.left, vp.top }, br = { vp.right, vp.bottom };
    ClientToScreen(g_hwnd, &tl);
    ClientToScreen(g_hwnd, &br);
    RECT screen_rc = { tl.x, tl.y, br.x, br.y };
    g_clipped = TRUE;
    return real_ClipCursor(&screen_rc);
}

static BOOL WINAPI hook_PeekMessageA(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg)
{
    BOOL ok = real_PeekMessageA(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, wRemoveMsg);
    if (ok && lpMsg && g_hwnd && lpMsg->hwnd == g_hwnd &&
        lpMsg->message >= 0x0200u && lpMsg->message <= 0x0209u) {
        lpMsg->lParam = cursor_fix_phys_to_game(g_hwnd, lpMsg->lParam);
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
        lpRect->left   = tl.x;
        lpRect->top    = tl.y;
        lpRect->right  = tl.x + (LONG)(g_game_w ? g_game_w : 640);
        lpRect->bottom = tl.y + (LONG)(g_game_h ? g_game_h : 480);
        return TRUE;
    }
    return real_GetWindowRect ? real_GetWindowRect(hWnd, lpRect) : FALSE;
}

static LRESULT CALLBACK subclass_wndproc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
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

    if (msg == WM_PAINT && settings_menu_is_active()) {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        ddraw_emu_refresh_present();
        return 0;
    }

    if (msg == WM_SETCURSOR && settings_menu_is_active() && LOWORD(lParam) == HTCLIENT) {
        HCURSOR hc = *(HCURSOR *)0x004A6B0Cu;
        if (hc)
            SetCursor(hc);
        return TRUE;
    }

    if (msg == WM_ACTIVATEAPP) {
        if (!wParam && g_clipped && real_ClipCursor) {
            g_clipped = FALSE;
            real_ClipCursor(NULL);
        }
        video_config_on_activate(hwnd, wParam != 0);
        if (settings_menu_is_active())
            return 0;
    } else if (msg == WM_DESTROY) {
        video_config_shutdown();
    } else if (msg >= 0x0200u && msg <= 0x0209u && !g_dispatch_scaled) {
        lParam = cursor_fix_phys_to_game(hwnd, lParam);
    }

    LRESULT res = g_orig_wndproc ? CallWindowProcA(g_orig_wndproc, hwnd, msg, wParam, lParam)
                                 : DefWindowProcA(hwnd, msg, wParam, lParam);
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
    if (g_clipped && g_hwnd && GetForegroundWindow() != g_hwnd && real_ClipCursor) {
        g_clipped = FALSE;
        real_ClipCursor(NULL);
    }
}
