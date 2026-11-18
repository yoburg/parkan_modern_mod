/*
 * Перехват IAT для USER32!SetCursorPos и USER32!ClipCursor.
 *
 * В 1997 году PARKAN.EXE и WALK3D.DLL передавали в SetCursorPos и ClipCursor
 * клиентские координаты (0..640, 0..480), считая, что полноэкранное окно
 * начинается в (0, 0) экрана. В оконном режиме на Windows 11 это уводило
 * курсор за пределы окна игры, ломало правый клик в космосе и управление в 3DWalk.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

static HWND  g_hwnd = NULL;
static DWORD g_game_w = 640;
static DWORD g_game_h = 480;
static BOOL  g_hooked = FALSE;
static BOOL  g_clipped = FALSE;

static BOOL (WINAPI *real_SetCursorPos)(int X, int Y) = NULL;
static BOOL (WINAPI *real_ClipCursor)(const RECT *lpRect) = NULL;

static void client_to_screen_pt(int x, int y, POINT *out)
{
    RECT cr = {0};
    GetClientRect(g_hwnd, &cr);
    int cw = cr.right - cr.left;
    int ch = cr.bottom - cr.top;
    if (cw > 0 && ch > 0 && g_game_w > 0 && g_game_h > 0) {
        x = MulDiv(x, cw, (int)g_game_w);
        y = MulDiv(y, ch, (int)g_game_h);
    }
    if (cw > 0) {
        if (x < 0) x = 0;
        if (x >= cw) x = cw - 1;
    }
    if (ch > 0) {
        if (y < 0) y = 0;
        if (y >= ch) y = ch - 1;
    }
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

    RECT cr = {0};
    GetClientRect(g_hwnd, &cr);
    int cw = cr.right - cr.left;
    int ch = cr.bottom - cr.top;

    LONG l = lpRect->left, t = lpRect->top, r = lpRect->right, b = lpRect->bottom;
    if (cw > 0 && ch > 0 && g_game_w > 0 && g_game_h > 0) {
        l = MulDiv(l, cw, (int)g_game_w);
        t = MulDiv(t, ch, (int)g_game_h);
        r = MulDiv(r, cw, (int)g_game_w);
        b = MulDiv(b, ch, (int)g_game_h);
    }
    if (l < 0) l = 0;
    if (t < 0) t = 0;
    if (r > cw) r = cw;
    if (b > ch) b = ch;
    if (r <= l || b <= t) {
        l = 0; t = 0; r = cw; b = ch;
    }

    POINT tl = { l, t }, br = { r, b };
    ClientToScreen(g_hwnd, &tl);
    ClientToScreen(g_hwnd, &br);
    RECT screen_rc = { tl.x, tl.y, br.x, br.y };
    g_clipped = TRUE;
    return real_ClipCursor(&screen_rc);
}

static void patch_module_iat(HMODULE mod)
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
            if (!(orig->u1.Ordinal & IMAGE_ORDINAL_FLAG)) {
                IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + orig->u1.AddressOfData);
                if (strcmp((const char *)ibn->Name, "SetCursorPos") == 0)
                    target = (void *)hook_SetCursorPos;
                else if (strcmp((const char *)ibn->Name, "ClipCursor") == 0)
                    target = (void *)hook_ClipCursor;
            } else {
                if ((void *)(DWORD_PTR)iat->u1.Function == (void *)real_SetCursorPos)
                    target = (void *)hook_SetCursorPos;
                else if ((void *)(DWORD_PTR)iat->u1.Function == (void *)real_ClipCursor)
                    target = (void *)hook_ClipCursor;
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
    if (hwnd && IsWindow(hwnd))
        g_hwnd = hwnd;
    if (width > 0 && height > 0) {
        g_game_w = width;
        g_game_h = height;
    }

    if (!g_hooked) {
        HMODULE u32 = GetModuleHandleA("USER32.dll");
        if (u32) {
            real_SetCursorPos = (void *)GetProcAddress(u32, "SetCursorPos");
            real_ClipCursor = (void *)GetProcAddress(u32, "ClipCursor");
        }
        patch_module_iat(GetModuleHandleA(NULL));
        patch_module_iat(GetModuleHandleA("walk3d.dll"));
        patch_module_iat(GetModuleHandleA("ngi32.dll"));
        g_hooked = TRUE;
    }
}

void cursor_fix_on_present(void)
{
    if (g_clipped && g_hwnd && GetForegroundWindow() != g_hwnd && real_ClipCursor) {
        g_clipped = FALSE;
        real_ClipCursor(NULL);
    }
}
