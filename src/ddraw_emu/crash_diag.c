/*
 * Диагностика падений и неожиданных выходов для «Паркан: Хроники Империи».
 *
 * Перехватывает фатальные исключения (VEH + UnhandledExceptionFilter),
 * а также вызовы ExitProcess / TerminateProcess / PostQuitMessage / MessageBoxA
 * из PARKAN.EXE, WALK3D.DLL и NGI32.DLL, записывая стек и модули в ddraw_crash.log.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <string.h>

static BOOL g_diag_init = FALSE;
static LONG g_in_log = 0;
static char g_log_path[MAX_PATH] = "ddraw_crash.log";

static void (WINAPI *real_ExitProcess)(UINT uExitCode) = NULL;
static BOOL (WINAPI *real_TerminateProcess)(HANDLE hProcess, UINT uExitCode) = NULL;
static VOID (WINAPI *real_PostQuitMessage)(int nExitCode) = NULL;
static int  (WINAPI *real_MessageBoxA)(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType) = NULL;
static LPTOP_LEVEL_EXCEPTION_FILTER g_prev_uef = NULL;

static void init_log_path(void)
{
    char exe[MAX_PATH] = {0};
    if (GetModuleFileNameA(NULL, exe, MAX_PATH)) {
        char *slash = strrchr(exe, '\\');
        if (slash) {
            *(slash + 1) = '\0';
            _snprintf_s(g_log_path, sizeof(g_log_path), _TRUNCATE, "%sddraw_crash.log", exe);
        }
    }
}

static void format_addr(DWORD addr, char *buf, size_t cap)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery((LPCVOID)(DWORD_PTR)addr, &mbi, sizeof(mbi)) && mbi.AllocationBase) {
        char path[MAX_PATH] = {0};
        if (GetModuleFileNameA((HMODULE)mbi.AllocationBase, path, MAX_PATH)) {
            const char *bn = strrchr(path, '\\');
            _snprintf_s(buf, cap, _TRUNCATE, "%s+0x%lX",
                        bn ? bn + 1 : path, (unsigned long)(addr - (DWORD)(DWORD_PTR)mbi.AllocationBase));
            return;
        }
    }
    _snprintf_s(buf, cap, _TRUNCATE, "0x%08lX", (unsigned long)addr);
}

static BOOL is_code_addr(DWORD addr)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((LPCVOID)(DWORD_PTR)addr, &mbi, sizeof(mbi)))
        return FALSE;
    if (mbi.State != MEM_COMMIT || !mbi.AllocationBase)
        return FALSE;
    DWORD p = mbi.Protect & 0xFF;
    return (p == PAGE_EXECUTE || p == PAGE_EXECUTE_READ ||
            p == PAGE_EXECUTE_READWRITE || p == PAGE_EXECUTE_WRITECOPY);
}

static void write_log_line(const char *msg)
{
    HANDLE hf = CreateFileA(g_log_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(hf, msg, (DWORD)strlen(msg), &written, NULL);
        CloseHandle(hf);
    }
}

static void dump_stack_words(DWORD esp_val, char *out, size_t cap)
{
    size_t pos = 0;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((LPCVOID)(DWORD_PTR)esp_val, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;

    DWORD limit = (DWORD)(DWORD_PTR)mbi.BaseAddress + (DWORD)mbi.RegionSize;
    int found = 0;
    for (DWORD p = esp_val; p + 4 <= limit && p - esp_val < 0x500 && found < 24; p += 4) {
        DWORD val = *(const DWORD *)(DWORD_PTR)p;
        if (is_code_addr(val)) {
            char loc[96];
            format_addr(val, loc, sizeof(loc));
            int n = _snprintf_s(out + pos, cap - pos, _TRUNCATE,
                                "  [esp+0x%03lX] = 0x%08lX (%s)\r\n",
                                (unsigned long)(p - esp_val), (unsigned long)val, loc);
            if (n > 0) pos += (size_t)n;
            found++;
        }
    }
}

static void log_exception(const char *tag, EXCEPTION_POINTERS *ep)
{
    if (!ep || !ep->ExceptionRecord)
        return;
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code == 0xE06D7363u || code == 0x406D1388u || code == 0x40010006u ||
        code == 0x4001000Au || code == EXCEPTION_BREAKPOINT || code == EXCEPTION_SINGLE_STEP)
        return;

    if (InterlockedCompareExchange(&g_in_log, 1, 0) != 0)
        return;

    SYSTEMTIME st;
    GetLocalTime(&st);
    char loc[96];
    format_addr((DWORD)(DWORD_PTR)ep->ExceptionRecord->ExceptionAddress, loc, sizeof(loc));

    char buf[4096];
    int pos = _snprintf_s(buf, sizeof(buf), _TRUNCATE,
        "[%02u:%02u:%02u.%03u] %s code=0x%08lX addr=%p (%s) tid=%lu\r\n",
        st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, tag,
        (unsigned long)code, ep->ExceptionRecord->ExceptionAddress, loc,
        (unsigned long)GetCurrentThreadId());

    if (ep->ExceptionRecord->NumberParameters >= 2 && pos > 0) {
        int n = _snprintf_s(buf + pos, sizeof(buf) - (size_t)pos, _TRUNCATE,
            "  rw=%lu target=0x%08lX\r\n",
            (unsigned long)ep->ExceptionRecord->ExceptionInformation[0],
            (unsigned long)ep->ExceptionRecord->ExceptionInformation[1]);
        if (n > 0) pos += n;
    }

    if (ep->ContextRecord && pos > 0) {
        CONTEXT *c = ep->ContextRecord;
        int n = _snprintf_s(buf + pos, sizeof(buf) - (size_t)pos, _TRUNCATE,
            "  EAX=0x%08lX EBX=0x%08lX ECX=0x%08lX EDX=0x%08lX\r\n"
            "  ESI=0x%08lX EDI=0x%08lX EBP=0x%08lX ESP=0x%08lX EIP=0x%08lX\r\n",
            (unsigned long)c->Eax, (unsigned long)c->Ebx, (unsigned long)c->Ecx, (unsigned long)c->Edx,
            (unsigned long)c->Esi, (unsigned long)c->Edi, (unsigned long)c->Ebp, (unsigned long)c->Esp,
            (unsigned long)c->Eip);
        if (n > 0) pos += n;
        dump_stack_words(c->Esp, buf + pos, sizeof(buf) - (size_t)pos);
    }

    write_log_line(buf);
    InterlockedExchange(&g_in_log, 0);
}

static LONG CALLBACK veh_handler(EXCEPTION_POINTERS *ep)
{
    log_exception("VEH", ep);
    return EXCEPTION_CONTINUE_SEARCH;
}

static LONG WINAPI uef_handler(EXCEPTION_POINTERS *ep)
{
    log_exception("UEF", ep);
    if (g_prev_uef)
        return g_prev_uef(ep);
    return EXCEPTION_CONTINUE_SEARCH;
}

static void log_api_call(const char *fn, DWORD ret_addr, DWORD arg1, DWORD arg2, const char *extra)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    char loc[96];
    format_addr(ret_addr, loc, sizeof(loc));
    char buf[512];
    _snprintf_s(buf, sizeof(buf), _TRUNCATE,
        "[%02u:%02u:%02u.%03u] CALL %s from 0x%08lX (%s) a1=0x%lX a2=0x%lX%s\r\n",
        st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        fn, (unsigned long)ret_addr, loc, (unsigned long)arg1, (unsigned long)arg2,
        extra ? extra : "");
    write_log_line(buf);
}

static void WINAPI hook_ExitProcess(UINT code)
{
    log_api_call("ExitProcess", (DWORD)(DWORD_PTR)_ReturnAddress(), code, 0, NULL);
    real_ExitProcess(code);
}

static BOOL WINAPI hook_TerminateProcess(HANDLE hp, UINT code)
{
    if (hp == GetCurrentProcess())
        log_api_call("TerminateProcess(self)", (DWORD)(DWORD_PTR)_ReturnAddress(), code, 0, NULL);
    return real_TerminateProcess(hp, code);
}

static VOID WINAPI hook_PostQuitMessage(int code)
{
    log_api_call("PostQuitMessage", (DWORD)(DWORD_PTR)_ReturnAddress(), (DWORD)code, 0, NULL);
    real_PostQuitMessage(code);
}

static int WINAPI hook_MessageBoxA(HWND hwnd, LPCSTR text, LPCSTR cap, UINT type)
{
    char extra[256] = {0};
    _snprintf_s(extra, sizeof(extra), _TRUNCATE, " cap=\"%s\" text=\"%s\"",
                cap ? cap : "", text ? text : "");
    log_api_call("MessageBoxA", (DWORD)(DWORD_PTR)_ReturnAddress(), (DWORD)(DWORD_PTR)hwnd, type, extra);
    return real_MessageBoxA(hwnd, text, cap, type);
}

static void patch_diag_iat(HMODULE mod)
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
        BOOL is_k32 = (_stricmp(dll, "KERNEL32.dll") == 0);
        BOOL is_u32 = (_stricmp(dll, "USER32.dll") == 0);
        if (!is_k32 && !is_u32)
            continue;

        IMAGE_THUNK_DATA *iat = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk);
        IMAGE_THUNK_DATA *orig = imp->OriginalFirstThunk
                                 ? (IMAGE_THUNK_DATA *)(base + imp->OriginalFirstThunk)
                                 : iat;

        for (; iat->u1.Function; ++iat, ++orig) {
            void *target = NULL;
            if (!(orig->u1.Ordinal & IMAGE_ORDINAL_FLAG)) {
                IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + orig->u1.AddressOfData);
                if (is_k32) {
                    if (strcmp((const char *)ibn->Name, "ExitProcess") == 0 && real_ExitProcess)
                        target = (void *)hook_ExitProcess;
                    else if (strcmp((const char *)ibn->Name, "TerminateProcess") == 0 && real_TerminateProcess)
                        target = (void *)hook_TerminateProcess;
                } else {
                    if (strcmp((const char *)ibn->Name, "PostQuitMessage") == 0 && real_PostQuitMessage)
                        target = (void *)hook_PostQuitMessage;
                    else if (strcmp((const char *)ibn->Name, "MessageBoxA") == 0 && real_MessageBoxA)
                        target = (void *)hook_MessageBoxA;
                }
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

void crash_diag_init(void)
{
    if (g_diag_init)
        return;
    g_diag_init = TRUE;
    init_log_path();

    HMODULE k32 = GetModuleHandleA("KERNEL32.dll");
    HMODULE u32 = GetModuleHandleA("USER32.dll");
    if (k32) {
        real_ExitProcess = (void *)GetProcAddress(k32, "ExitProcess");
        real_TerminateProcess = (void *)GetProcAddress(k32, "TerminateProcess");
    }
    if (u32) {
        real_PostQuitMessage = (void *)GetProcAddress(u32, "PostQuitMessage");
        real_MessageBoxA = (void *)GetProcAddress(u32, "MessageBoxA");
    }

    AddVectoredExceptionHandler(1, veh_handler);
    g_prev_uef = SetUnhandledExceptionFilter(uef_handler);

    patch_diag_iat(GetModuleHandleA(NULL));
    patch_diag_iat(GetModuleHandleA("walk3d.dll"));
    patch_diag_iat(GetModuleHandleA("ngi32.dll"));
}
