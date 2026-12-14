#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <wchar.h>
#include "compat_fix.h"

#ifndef KEY_WOW64_64KEY
#define KEY_WOW64_64KEY 0x0100
#endif
#ifndef KEY_WOW64_32KEY
#define KEY_WOW64_32KEY 0x0200
#endif

static const wchar_t k_layers_subkey[] =
    L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers";

static const wchar_t k_alias_name[] = L"_PARKAN_RUN.EXE";

typedef struct {
    HKEY    root;
    REGSAM  wow_flag;
    BOOL    found;
    wchar_t value_name[MAX_PATH];
    wchar_t raw_val[1024];
    wchar_t clean_val[1024];
} CompatSlot;

static BOOL is_conflicting_token(const wchar_t *tok)
{
    static const wchar_t *const k_bad[] = {
        L"640X480",
        L"256COLOR",
        L"16BITCOLOR",
        L"DWM8And16BitMitigation",
        L"DISABLEDXMAXIMIZEDWINDOWEDMODE",
        L"WIN95",
        L"WIN98",
        L"WIN98SE",
        L"WINME",
        L"NT4SP5",
        L"WIN2000",
        L"WINXPSP2",
        L"WINXPSP3",
        L"DPIUNAWARE",
        L"GDIDPISCALING"
    };
    if (!tok || !tok[0])
        return FALSE;
    for (size_t i = 0; i < sizeof(k_bad) / sizeof(k_bad[0]); ++i) {
        if (_wcsicmp(tok, k_bad[i]) == 0)
            return TRUE;
    }
    return FALSE;
}

static void append_token(wchar_t *dst, size_t dst_cap, const wchar_t *tok)
{
    size_t cur = wcslen(dst);
    size_t tlen = wcslen(tok);
    size_t need = (cur > 0 ? 1u : 0u) + tlen + 1u;
    if (cur + need > dst_cap)
        return;
    if (cur > 0)
        dst[cur++] = L' ';
    memcpy(dst + cur, tok, (tlen + 1u) * sizeof(wchar_t));
}

static BOOL parse_layer_value(const wchar_t *raw, wchar_t *out_clean, size_t clean_cap)
{
    out_clean[0] = L'\0';
    if (!raw || !raw[0])
        return FALSE;

    BOOL has_bad = FALSE;
    BOOL has_tilde = FALSE;
    BOOL has_safe_non_tilde = FALSE;
    wchar_t safe_only[1024];
    safe_only[0] = L'\0';

    const wchar_t *p = raw;
    while (*p) {
        while (*p == L' ' || *p == L'\t' || *p == L'\r' || *p == L'\n')
            ++p;
        if (!*p)
            break;
        const wchar_t *start = p;
        while (*p && *p != L' ' && *p != L'\t' && *p != L'\r' && *p != L'\n')
            ++p;
        size_t len = (size_t)(p - start);
        if (len == 0 || len >= 128)
            continue;

        wchar_t tok[128];
        memcpy(tok, start, len * sizeof(wchar_t));
        tok[len] = L'\0';

        if (wcscmp(tok, L"~") == 0) {
            has_tilde = TRUE;
        } else if (is_conflicting_token(tok)) {
            has_bad = TRUE;
        } else {
            has_safe_non_tilde = TRUE;
            append_token(safe_only, sizeof(safe_only) / sizeof(safe_only[0]), tok);
        }
    }

    if (has_safe_non_tilde) {
        if (has_tilde)
            append_token(out_clean, clean_cap, L"~");
        append_token(out_clean, clean_cap, safe_only);
    }
    return has_bad;
}

static void scan_slot(const wchar_t *exe_path, CompatSlot *slot)
{
    slot->found = FALSE;
    slot->value_name[0] = L'\0';
    slot->raw_val[0] = L'\0';
    slot->clean_val[0] = L'\0';

    HKEY hkey = NULL;
    if (RegOpenKeyExW(slot->root, k_layers_subkey, 0, KEY_READ | slot->wow_flag, &hkey) != ERROR_SUCCESS)
        return;

    for (DWORD idx = 0; ; ++idx) {
        wchar_t name[MAX_PATH];
        DWORD name_len = MAX_PATH;
        DWORD type = 0;
        BYTE data[2048];
        DWORD data_sz = sizeof(data) - sizeof(wchar_t);
        LONG rc = RegEnumValueW(hkey, idx, name, &name_len, NULL, &type, data, &data_sz);
        if (rc == ERROR_NO_MORE_ITEMS)
            break;
        if (rc != ERROR_SUCCESS)
            continue;
        if (type != REG_SZ && type != REG_EXPAND_SZ)
            continue;
        name[name_len < MAX_PATH ? name_len : (MAX_PATH - 1)] = L'\0';
        if (_wcsicmp(name, exe_path) != 0)
            continue;

        DWORD chars = data_sz / sizeof(wchar_t);
        if (chars >= 1024)
            chars = 1023;
        memcpy(slot->raw_val, data, chars * sizeof(wchar_t));
        slot->raw_val[chars] = L'\0';
        wcsncpy_s(slot->value_name, MAX_PATH, name, _TRUNCATE);

        if (parse_layer_value(slot->raw_val,
                              slot->clean_val, sizeof(slot->clean_val) / sizeof(slot->clean_val[0]))) {
            slot->found = TRUE;
        }
        break;
    }

    RegCloseKey(hkey);
}

static BOOL try_fix_slot_direct(const CompatSlot *slot)
{
    HKEY hkey = NULL;
    if (RegOpenKeyExW(slot->root, k_layers_subkey, 0, KEY_SET_VALUE | slot->wow_flag, &hkey) != ERROR_SUCCESS)
        return FALSE;

    LONG rc;
    if (slot->clean_val[0] == L'\0') {
        rc = RegDeleteValueW(hkey, slot->value_name);
    } else {
        DWORD bytes = (DWORD)((wcslen(slot->clean_val) + 1u) * sizeof(wchar_t));
        rc = RegSetValueExW(hkey, slot->value_name, 0, REG_SZ,
                            (const BYTE *)slot->clean_val, bytes);
    }
    RegCloseKey(hkey);
    return (rc == ERROR_SUCCESS);
}

static BOOL files_match_size_and_mtime(const wchar_t *a, const wchar_t *b)
{
    WIN32_FILE_ATTRIBUTE_DATA fa, fb;
    if (!GetFileAttributesExW(a, GetFileExInfoStandard, &fa))
        return FALSE;
    if (!GetFileAttributesExW(b, GetFileExInfoStandard, &fb))
        return FALSE;
    return (fa.nFileSizeHigh == fb.nFileSizeHigh &&
            fa.nFileSizeLow == fb.nFileSizeLow &&
            fa.ftLastWriteTime.dwHighDateTime == fb.ftLastWriteTime.dwHighDateTime &&
            fa.ftLastWriteTime.dwLowDateTime == fb.ftLastWriteTime.dwLowDateTime);
}

static BOOL prepare_clean_alias_exe(const wchar_t *orig_exe, wchar_t *out_alias, size_t cap)
{
    wcsncpy_s(out_alias, cap, orig_exe, _TRUNCATE);
    wchar_t *slash = wcsrchr(out_alias, L'\\');
    if (!slash)
        return FALSE;
    *(slash + 1) = L'\0';
    if (wcslen(out_alias) + wcslen(k_alias_name) + 1u > cap)
        return FALSE;
    wcscat_s(out_alias, cap, k_alias_name);

    if (files_match_size_and_mtime(orig_exe, out_alias)) {
        DWORD attrs = GetFileAttributesW(out_alias);
        if (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_HIDDEN))
            SetFileAttributesW(out_alias, attrs | FILE_ATTRIBUTE_HIDDEN);
        return TRUE;
    }

    if (GetFileAttributesW(out_alias) != INVALID_FILE_ATTRIBUTES) {
        SetFileAttributesW(out_alias, FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(out_alias);
    }

    BOOL created = CreateHardLinkW(out_alias, orig_exe, NULL);
    if (!created)
        created = CopyFileW(orig_exe, out_alias, FALSE);

    if (created) {
        DWORD attrs = GetFileAttributesW(out_alias);
        if (attrs != INVALID_FILE_ATTRIBUTES)
            SetFileAttributesW(out_alias, attrs | FILE_ATTRIBUTE_HIDDEN);
    }
    return created;
}

static void build_cmd_with_exe(const wchar_t *target_exe, const wchar_t *orig_cmd,
                               wchar_t *out_cmd, size_t out_cap)
{
    const wchar_t *tail = L"";
    if (orig_cmd && orig_cmd[0]) {
        const wchar_t *p = orig_cmd;
        while (*p == L' ' || *p == L'\t')
            ++p;
        if (*p == L'"') {
            ++p;
            while (*p && *p != L'"')
                ++p;
            if (*p == L'"')
                ++p;
        } else {
            while (*p && *p != L' ' && *p != L'\t')
                ++p;
        }
        tail = p;
    }
    _snwprintf_s(out_cmd, out_cap, _TRUNCATE, L"\"%s\"%s", target_exe, tail);
}

static void launch_clean_process_internal(BOOL allow_alias)
{
    wchar_t pid_buf[32] = {0};
    wchar_t exe_path[MAX_PATH] = {0};
    wchar_t cwd[MAX_PATH] = {0};
    wchar_t cmd_copy[2048] = {0};

    DWORD old_pid = 0;
    if (GetEnvironmentVariableW(L"PARKAN_RESTART_PID", pid_buf, 32) > 0)
        old_pid = (DWORD)_wtoi(pid_buf);
    if (GetEnvironmentVariableW(L"PARKAN_RESTART_EXE", exe_path, MAX_PATH) == 0)
        return;
    GetEnvironmentVariableW(L"PARKAN_RESTART_CWD", cwd, MAX_PATH);
    GetEnvironmentVariableW(L"PARKAN_RESTART_CMD", cmd_copy, 2048);

    SetEnvironmentVariableW(L"PARKAN_RESTART_PID", NULL);
    SetEnvironmentVariableW(L"PARKAN_RESTART_EXE", NULL);
    SetEnvironmentVariableW(L"PARKAN_RESTART_CWD", NULL);
    SetEnvironmentVariableW(L"PARKAN_RESTART_CMD", NULL);
    SetEnvironmentVariableW(L"PARKAN_RESTART_ALIAS", NULL);
    SetEnvironmentVariableW(L"__COMPAT_LAYER", NULL);
    SetEnvironmentVariableW(L"PARKAN_COMPAT_FIXED", L"1");

    if (old_pid != 0) {
        HANDLE hOld = OpenProcess(SYNCHRONIZE, FALSE, old_pid);
        if (hOld) {
            WaitForSingleObject(hOld, 5000);
            CloseHandle(hOld);
        }
    }
    Sleep(200);
    ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);

    wchar_t target_exe[MAX_PATH];
    wcsncpy_s(target_exe, MAX_PATH, exe_path, _TRUNCATE);
    if (allow_alias) {
        wchar_t alias_exe[MAX_PATH];
        if (prepare_clean_alias_exe(exe_path, alias_exe, MAX_PATH))
            wcsncpy_s(target_exe, MAX_PATH, alias_exe, _TRUNCATE);
    }

    wchar_t final_cmd[2048];
    build_cmd_with_exe(target_exe, cmd_copy, final_cmd, sizeof(final_cmd) / sizeof(final_cmd[0]));

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);

    if (CreateProcessW(target_exe, final_cmd, NULL, NULL, FALSE, 0, NULL,
                       cwd[0] ? cwd : NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

void CALLBACK ParkanDeferredRestartW(HWND hwnd, HINSTANCE hinst, LPWSTR lpszCmdLine, int nCmdShow)
{
    (void)hwnd; (void)hinst; (void)lpszCmdLine; (void)nCmdShow;
    wchar_t alias_buf[8] = {0};
    GetEnvironmentVariableW(L"PARKAN_RESTART_ALIAS", alias_buf, 8);
    launch_clean_process_internal(alias_buf[0] == L'1');
}

void CALLBACK ParkanFixCompatAndRestartW(HWND hwnd, HINSTANCE hinst, LPWSTR lpszCmdLine, int nCmdShow)
{
    (void)hwnd; (void)hinst; (void)lpszCmdLine; (void)nCmdShow;
    launch_clean_process_internal(TRUE);
}

void compat_fix_check_and_prompt(void)
{
    static BOOL s_checked = FALSE;
    if (s_checked)
        return;
    s_checked = TRUE;

    wchar_t env_buf[16];
    if (GetEnvironmentVariableW(L"PARKAN_SKIP_COMPAT_CHECK", env_buf, 16) > 0 && env_buf[0] == L'1')
        return;

    if (GetEnvironmentVariableW(L"PARKAN_COMPAT_FIXED", env_buf, 16) > 0 && env_buf[0] == L'1') {
        Sleep(250);
        return;
    }

    wchar_t exe_path[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, exe_path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return;

    const wchar_t *base = wcsrchr(exe_path, L'\\');
    base = base ? (base + 1) : exe_path;
    if (_wcsicmp(base, k_alias_name) == 0)
        return;

    CompatSlot slots[4] = {
        { HKEY_CURRENT_USER,  KEY_WOW64_64KEY, FALSE, {0}, {0}, {0} },
        { HKEY_CURRENT_USER,  KEY_WOW64_32KEY, FALSE, {0}, {0}, {0} },
        { HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, FALSE, {0}, {0}, {0} },
        { HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, FALSE, {0}, {0}, {0} }
    };

    BOOL any_found = FALSE;
    for (int i = 0; i < 4; ++i) {
        scan_slot(exe_path, &slots[i]);
        if (slots[i].found)
            any_found = TRUE;
    }

    if (!any_found)
        return;

    /* Сначала тихо удаляем все доступные записи (HKCU и HKLM при наличии прав). */
    for (int i = 0; i < 4; ++i) {
        if (slots[i].found)
            try_fix_slot_direct(&slots[i]);
    }

    BOOL still_bad = FALSE;
    for (int i = 0; i < 4; ++i) {
        scan_slot(exe_path, &slots[i]);
        if (slots[i].found)
            still_bad = TRUE;
    }

    ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    SetEnvironmentVariableW(L"__COMPAT_LAYER", NULL);
    SetEnvironmentVariableW(L"PARKAN_COMPAT_FIXED", L"1");

    wchar_t cwd[MAX_PATH];
    if (!GetCurrentDirectoryW(MAX_PATH, cwd))
        cwd[0] = L'\0';

    const wchar_t *orig_cmd = GetCommandLineW();
    wchar_t cmd_copy[2048];
    if (orig_cmd && orig_cmd[0])
        wcsncpy_s(cmd_copy, sizeof(cmd_copy) / sizeof(cmd_copy[0]), orig_cmd, _TRUNCATE);
    else
        _snwprintf_s(cmd_copy, sizeof(cmd_copy) / sizeof(cmd_copy[0]), _TRUNCATE, L"\"%s\"", exe_path);

    HMODULE hSelf = NULL;
    wchar_t dll_path[MAX_PATH] = {0};
    wchar_t sys_dir[MAX_PATH] = {0};
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)(uintptr_t)&compat_fix_check_and_prompt, &hSelf) &&
        GetModuleFileNameW(hSelf, dll_path, MAX_PATH) > 0 &&
        GetSystemDirectoryW(sys_dir, MAX_PATH) > 0) {
        wchar_t pid_buf[32];
        _snwprintf_s(pid_buf, 32, _TRUNCATE, L"%lu", (unsigned long)GetCurrentProcessId());
        SetEnvironmentVariableW(L"PARKAN_RESTART_PID", pid_buf);
        SetEnvironmentVariableW(L"PARKAN_RESTART_EXE", exe_path);
        SetEnvironmentVariableW(L"PARKAN_RESTART_CWD", cwd);
        SetEnvironmentVariableW(L"PARKAN_RESTART_CMD", cmd_copy);
        SetEnvironmentVariableW(L"PARKAN_RESTART_ALIAS", still_bad ? L"1" : L"0");

        wchar_t rundll_exe[MAX_PATH];
        wchar_t rundll_cmd[2048];
        _snwprintf_s(rundll_exe, MAX_PATH, _TRUNCATE, L"%s\\rundll32.exe", sys_dir);
        _snwprintf_s(rundll_cmd, 2048, _TRUNCATE, L"\"%s\" \"%s\",ParkanDeferredRestartW",
                     rundll_exe, dll_path);

        STARTUPINFOW si;
        PROCESS_INFORMATION pi;
        ZeroMemory(&si, sizeof(si));
        ZeroMemory(&pi, sizeof(pi));
        si.cb = sizeof(si);
        if (CreateProcessW(rundll_exe, rundll_cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL,
                           cwd[0] ? cwd : NULL, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            ExitProcess(0);
        }
        SetEnvironmentVariableW(L"PARKAN_RESTART_PID", NULL);
        SetEnvironmentVariableW(L"PARKAN_RESTART_EXE", NULL);
        SetEnvironmentVariableW(L"PARKAN_RESTART_CWD", NULL);
        SetEnvironmentVariableW(L"PARKAN_RESTART_CMD", NULL);
        SetEnvironmentVariableW(L"PARKAN_RESTART_ALIAS", NULL);
    }

    if (still_bad) {
        wchar_t alias_exe[MAX_PATH];
        if (prepare_clean_alias_exe(exe_path, alias_exe, MAX_PATH)) {
            wchar_t final_cmd[2048];
            build_cmd_with_exe(alias_exe, cmd_copy, final_cmd, sizeof(final_cmd) / sizeof(final_cmd[0]));
            STARTUPINFOW si;
            PROCESS_INFORMATION pi;
            ZeroMemory(&si, sizeof(si));
            ZeroMemory(&pi, sizeof(pi));
            si.cb = sizeof(si);
            if (CreateProcessW(alias_exe, final_cmd, NULL, NULL, FALSE, 0, NULL,
                               cwd[0] ? cwd : NULL, &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                ExitProcess(0);
            }
        }
    }
}
