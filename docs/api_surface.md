# API-поверхность модулей «Паркан: Хроники Империи»

Сгенерировано `tools/pe_surface.py`. Не редактировать вручную.

## Сводка

| Модуль | Размер | Дата | Линкер | ImageBase | Reloc | Экспортов |
|---|---|---|---|---|---|---|
| BSP32.DLL | 38912 | 1997-05-11 | 5.0 | 0x10000000 | да | 1 |
| LIGHT32.DLL | 70144 | 1997-12-08 | 5.0 | 0x10000000 | да | 1 |
| MRT32.DLL | 38912 | 1997-06-20 | 5.0 | 0x10000000 | да | 5 |
| NAV32.DLL | 32768 | 1997-06-30 | 5.0 | 0x10000000 | да | 1 |
| NGI32.DLL | 218624 | 1997-12-08 | 5.0 | 0x10000000 | да | 111 |
| NGI32BL.DLL | 46080 | 1997-11-24 | 5.0 | 0x10000000 | да | 1 |
| NGI32CL.DLL | 20480 | 1996-10-22 | 3.0 | 0x10000000 | да | 13 |
| NGI32KL.DLL | 39936 | 1997-11-24 | 5.0 | 0x10000000 | да | 1 |
| NGI32P.DLL | 46080 | 1997-11-24 | 5.0 | 0x10000000 | да | 1 |
| NGI32PM.DLL | 39936 | 1997-11-24 | 5.0 | 0x10000000 | да | 1 |
| NGI32PP.DLL | 48128 | 1997-11-24 | 5.0 | 0x10000000 | да | 1 |
| PARKAN.EXE | 332288 | 2000-08-16 | 5.10 | 0x400000 | нет | 0 |
| PINST.EXE | 98304 | 1997-11-28 | 5.0 | 0x400000 | нет | 0 |
| WALK3D.DLL | 282624 | 1997-12-08 | 5.0 | 0x10000000 | да | 2 |

## Системные API (все модули)

### ADVAPI32.DLL (4)

- `RegCloseKey` — PINST.EXE
- `RegCreateKeyExA` — PINST.EXE
- `RegSetValueA` — PINST.EXE
- `RegSetValueExA` — PINST.EXE

### DSOUND.DLL (1)

- `DirectSoundCreate` — PARKAN.EXE, PINST.EXE, WALK3D.DLL

### GDI32.DLL (16)

- `BitBlt` — NGI32.DLL
- `CreateCompatibleDC` — NGI32.DLL
- `CreateDIBSection` — NGI32.DLL
- `CreatePalette` — NAV32.DLL, NGI32.DLL
- `DeleteDC` — NGI32.DLL
- `DeleteObject` — NAV32.DLL, NGI32.DLL
- `GdiFlush` — NAV32.DLL, NGI32.DLL
- `GetDeviceCaps` — NAV32.DLL, NGI32.DLL
- `GetStockObject` — PARKAN.EXE
- `GetSystemPaletteEntries` — NGI32.DLL
- `GetSystemPaletteUse` — NGI32.DLL
- `RealizePalette` — NGI32.DLL
- `SelectObject` — NGI32.DLL
- `SelectPalette` — NGI32.DLL
- `SetDIBitsToDevice` — NGI32.DLL
- `SetSystemPaletteUse` — NGI32.DLL

### KERNEL32.DLL (118)

- `CloseHandle` — LIGHT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `CompareStringA` — PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `CompareStringW` — PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `CreateDirectoryA` — PARKAN.EXE
- `CreateEventA` — NGI32.DLL
- `CreateFileA` — NAV32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `CreateFileMappingA` — NAV32.DLL, NGI32.DLL
- `CreateThread` — NGI32.DLL
- `DeleteCriticalSection` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE
- `DeleteFileA` — PARKAN.EXE, WALK3D.DLL
- `EnterCriticalSection` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE
- `ExitProcess` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `ExitThread` — NGI32.DLL
- `FileTimeToLocalFileTime` — PARKAN.EXE, PINST.EXE
- `FileTimeToSystemTime` — PARKAN.EXE, PINST.EXE
- `FindClose` — PARKAN.EXE
- `FindFirstFileA` — PARKAN.EXE, PINST.EXE
- `FindNextFileA` — PARKAN.EXE, PINST.EXE
- `FindResourceA` — NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `FlushFileBuffers` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `FreeEnvironmentStringsA` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `FreeEnvironmentStringsW` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `FreeLibrary` — NGI32.DLL
- `FreeResource` — NGI32.DLL
- `GetACP` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetCPInfo` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetCommandLineA` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetCurrentDirectoryA` — PARKAN.EXE, PINST.EXE
- `GetCurrentProcess` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetCurrentThreadId` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE
- `GetDiskFreeSpaceA` — PARKAN.EXE, PINST.EXE
- `GetDriveTypeA` — PINST.EXE
- `GetEnvironmentStrings` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetEnvironmentStringsW` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetFileSize` — NGI32.DLL
- `GetFileType` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetFullPathNameA` — PINST.EXE
- `GetLastError` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetLocalTime` — WALK3D.DLL
- `GetLocaleInfoA` — LIGHT32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE
- `GetLocaleInfoW` — LIGHT32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE
- `GetModuleFileNameA` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetModuleHandleA` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetOEMCP` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetProcAddress` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetShortPathNameA` — PINST.EXE
- `GetStartupInfoA` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetStdHandle` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetStringTypeA` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetStringTypeW` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetSystemInfo` — NGI32.DLL
- `GetSystemTime` — WALK3D.DLL
- `GetTickCount` — PARKAN.EXE, WALK3D.DLL
- `GetTimeZoneInformation` — PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetVersion` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetWindowsDirectoryA` — PARKAN.EXE, PINST.EXE
- `GlobalAlloc` — PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GlobalFree` — PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GlobalMemoryStatus` — NGI32.DLL, PINST.EXE, WALK3D.DLL
- `HeapAlloc` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `HeapCreate` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `HeapDestroy` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `HeapFree` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `HeapReAlloc` — NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `HeapSize` — NGI32.DLL
- `InitializeCriticalSection` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE
- `InterlockedDecrement` — LIGHT32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE
- `InterlockedIncrement` — LIGHT32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE
- `IsBadCodePtr` — LIGHT32.DLL, NAV32.DLL, NGI32.DLL
- `IsBadReadPtr` — LIGHT32.DLL, NAV32.DLL, NGI32.DLL
- `IsBadWritePtr` — LIGHT32.DLL, NAV32.DLL, NGI32.DLL
- `LCMapStringA` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `LCMapStringW` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `LeaveCriticalSection` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE
- `LoadLibraryA` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `LoadResource` — NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `LocalAlloc` — PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `LocalFree` — PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `LockResource` — NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `MapViewOfFile` — NAV32.DLL, NGI32.DLL
- `MultiByteToWideChar` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `QueryPerformanceCounter` — NGI32.DLL
- `RaiseException` — PARKAN.EXE, WALK3D.DLL
- `ReadFile` — NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `ResetEvent` — NGI32.DLL
- `RtlUnwind` — LIGHT32.DLL, NAV32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE
- `SetCurrentDirectoryA` — PARKAN.EXE, PINST.EXE
- `SetEndOfFile` — NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `SetEnvironmentVariableA` — PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `SetEvent` — NGI32.DLL
- `SetFileAttributesA` — PINST.EXE
- `SetFilePointer` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `SetHandleCount` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `SetLastError` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE
- `SetStdHandle` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `SetThreadPriority` — NGI32.DLL
- `SetUnhandledExceptionFilter` — LIGHT32.DLL, NAV32.DLL, NGI32.DLL
- `Sleep` — NAV32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE
- `TerminateProcess` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `TlsAlloc` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE
- `TlsFree` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL
- `TlsGetValue` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE
- `TlsSetValue` — LIGHT32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE
- `UnhandledExceptionFilter` — NGI32.DLL, PARKAN.EXE, PINST.EXE
- `UnmapViewOfFile` — NAV32.DLL, NGI32.DLL
- `VirtualAlloc` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `VirtualFree` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `WaitForSingleObject` — NGI32.DLL
- `WideCharToMultiByte` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `WinExec` — PINST.EXE
- `WriteFile` — BSP32.DLL, LIGHT32.DLL, MRT32.DLL, NAV32.DLL, NGI32.DLL, NGI32BL.DLL, NGI32CL.DLL, NGI32KL.DLL, NGI32P.DLL, NGI32PM.DLL, NGI32PP.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `_lclose` — PINST.EXE
- `_lcreat` — PINST.EXE
- `_lwrite` — PINST.EXE
- `lstrcatA` — PINST.EXE
- `lstrcmpiA` — NGI32.DLL
- `lstrcpyA` — PINST.EXE
- `lstrlenA` — PINST.EXE

### MSVFW32.DLL (9)

- `DrawDibBegin` — NAV32.DLL
- `DrawDibClose` — NAV32.DLL
- `DrawDibDraw` — NAV32.DLL
- `DrawDibEnd` — NAV32.DLL
- `DrawDibOpen` — NAV32.DLL
- `DrawDibRealize` — NAV32.DLL
- `DrawDibSetPalette` — NAV32.DLL
- `DrawDibStart` — NAV32.DLL
- `DrawDibStop` — NAV32.DLL

### SHELL32.DLL (1)

- `SHFileOperationA` — PINST.EXE

### USER32.DLL (51)

- `BeginPaint` — PARKAN.EXE, WALK3D.DLL
- `CharNextA` — PINST.EXE
- `ClientToScreen` — NGI32.DLL
- `ClipCursor` — PARKAN.EXE
- `CreateWindowExA` — PARKAN.EXE
- `DefWindowProcA` — PARKAN.EXE, WALK3D.DLL
- `DialogBoxParamA` — PINST.EXE
- `DispatchMessageA` — PARKAN.EXE, WALK3D.DLL
- `EnableWindow` — PINST.EXE
- `EndDialog` — PINST.EXE
- `EndPaint` — PARKAN.EXE, WALK3D.DLL
- `FindWindowA` — PINST.EXE
- `GetActiveWindow` — NGI32.DLL
- `GetClipCursor` — WALK3D.DLL
- `GetCursor` — WALK3D.DLL
- `GetCursorPos` — PINST.EXE
- `GetDC` — NAV32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `GetDlgItem` — PINST.EXE
- `GetWindowRect` — NGI32.DLL
- `KillTimer` — PARKAN.EXE, PINST.EXE
- `LoadCursorA` — PARKAN.EXE, PINST.EXE
- `LoadCursorFromFileA` — WALK3D.DLL
- `LoadIconA` — PARKAN.EXE
- `LoadKeyboardLayoutA` — NGI32.DLL
- `LoadStringA` — MRT32.DLL, NGI32.DLL
- `MessageBeep` — NGI32.DLL
- `MessageBoxA` — NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `PeekMessageA` — NAV32.DLL, PARKAN.EXE, WALK3D.DLL
- `PostMessageA` — PARKAN.EXE, WALK3D.DLL
- `PostQuitMessage` — PARKAN.EXE
- `PtInRect` — NAV32.DLL
- `RegisterClassA` — PARKAN.EXE
- `ReleaseCapture` — WALK3D.DLL
- `ReleaseDC` — NAV32.DLL, NGI32.DLL
- `ScreenToClient` — NGI32.DLL
- `SetCapture` — WALK3D.DLL
- `SetCursor` — PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `SetCursorPos` — PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `SetDlgItemTextA` — PINST.EXE
- `SetRect` — PARKAN.EXE
- `SetTimer` — PARKAN.EXE, PINST.EXE
- `SetWindowTextA` — PINST.EXE
- `ShowCursor` — PARKAN.EXE, PINST.EXE, WALK3D.DLL
- `ShowWindow` — PARKAN.EXE
- `SystemParametersInfoA` — PARKAN.EXE
- `TranslateMessage` — PARKAN.EXE, WALK3D.DLL
- `UnloadKeyboardLayout` — NGI32.DLL
- `UpdateWindow` — PARKAN.EXE
- `WindowFromDC` — NGI32.DLL
- `wsprintfA` — NGI32.DLL, PARKAN.EXE, PINST.EXE
- `wvsprintfA` — PINST.EXE

### WINMM.DLL (8)

- `joyGetDevCapsA` — PARKAN.EXE
- `joyGetNumDevs` — PARKAN.EXE
- `joyGetPosEx` — PARKAN.EXE
- `mciGetErrorStringA` — PARKAN.EXE
- `mciSendCommandA` — PARKAN.EXE
- `timeBeginPeriod` — NAV32.DLL
- `timeEndPeriod` — NAV32.DLL
- `timeGetTime` — NAV32.DLL, NGI32.DLL, PARKAN.EXE, PINST.EXE, WALK3D.DLL

## Межмодульные зависимости игры

- BSP32.DLL → **NGI32.DLL** (1): `ngiProcessError`
- LIGHT32.DLL → **NGI32.DLL** (2): `ngiIsBackSurface`, `ngiProcessError`
- MRT32.DLL → **NGI32.DLL** (1): `ngiProcessError`
- PARKAN.EXE → **MRT32.DLL** (1): `mrtGetPlane`
- PARKAN.EXE → **NAV32.DLL** (1): `navCreateInstance`
- PARKAN.EXE → **NGI32.DLL** (45): `rsLibNum`, `n3dPrimitive`, `ngiFreeTexture`, `rsLoadMultiTexture`, `rsLoadWave`, `ngiFixedMemMaxBlock`, `vrtPutPixel`, `vrtStretchNgb`, `vrtPutShadedNgb`, `n3dClearBuffers`, `ngiFreeFadeTable`, `rsLoadFadeTable`, `vrtSetBuffer`, `vrtSetFadeRatio`, `ngiTuneDirectDraw`, `ngiPPro`, `ngiMmx`, `ngiSetDebugOutput`, `vrtSetViewPos`, `vrtSetRasterMode`, `vrtSetClipRect`, `vrtRotateImageOld`, `ngiSetNgbOrigin`, `rsGetInfo`, `vrtSetFadeTable`, `vrtLine`, `ngiStrLength`, `rsOpenLib`, `rsLoad`, `rsCloseLib`, `vrtBind`, `vrtRectangle`, `vrtSetOrigin`, `vrtTextOut`, `vrtFlush`, `vrtRedrawRect`, `vrtUnbind`, `ngiFree`, `vrtPutNgb`, `ngiShiftNgbOrigin`, `vrtEllipse`, `vrtSetCameraParam`, `vrtPutDib`, `ngiSetPalette`, `n3dSetSpanNum`
- PARKAN.EXE → **WALK3D.DLL** (2): `Walker_Game`, `WalkerWndProc`
- PINST.EXE → **MRT32.DLL** (1): `mrtGetPlane`
- PINST.EXE → **NGI32.DLL** (30): `ngiStrLength`, `vrtTextOut`, `vrtSetCameraParam`, `vrtSetViewPos`, `n3dSetSpanNum`, `vrtSetRasterMode`, `n3dClearBuffers`, `rsLibNum`, `rsGetInfo`, `n3dPrimitive`, `ngiFreeTexture`, `rsLoadMultiTexture`, `ngiSetPalette`, `vrtSetClipRect`, `ngiFree`, `rsCloseLib`, `vrtPutDib`, `ngiSetNgbOrigin`, `vrtPutNgb`, `ngiFreeFadeTable`, `vrtUnbind`, `ngiTuneDirectDraw`, `vrtBind`, `rsOpenLib`, `rsLoad`, `vrtRectangle`, `vrtFlush`, `rsLoadFadeTable`, `vrtSetFadeTable`, `ngiGetDibInfo`
- WALK3D.DLL → **MRT32.DLL** (5): `mrtPointInPoly`, `mrtCubeIntersectsPoly`, `mrtParaIntersectsPoly`, `mrtGetPlane`, `mrtRayIntersectsPlane`
- WALK3D.DLL → **NGI32.DLL** (54): `n3dGetWaterline`, `vrtGetCameraParam`, `n3dSetMinTexturedArea`, `ngiDeleteBspTree`, `bspInsertDot`, `ngiSetPalette`, `vrtPutShadedNgb`, `vrtSetFadeRatio`, `rsLoadBspTreeEx`, `rsLoadBspTree`, `bspRemoveDot`, `vrtSetViewPos`, `vrtSetBuffer`, `ngiFreeFadeTable`, `vrtUnbind`, `ngiTuneDirectDraw`, `rsLoadFadeTable`, `vrtSetCameraParam`, `n3dSetSpanNum`, `vrtSetRasterMode`, `n3dClearBuffers`, `ngiMmx`, `ngiProfileStart`, `ngiProfileEnd`, `vrtBrowsePvs`, `n3dSetGranularity`, `n3dSetMipmapSelector`, `ngiGetClocks`, `rsLoadTexture`, `rsLoadWave`, `vrtFlush`, `ngiFlipToGDI`, `vrtLine`, `n3dWorldToScreen`, `n3dPrimitive`, `ngiFreeTexture`, `rsLoadMultiTexture`, `rsGetInfo`, `ngiFree`, `ngiGetNgbWidth`, `ngiGetNgbHeight`, `ngiSetNgbOrigin`, `vrtPutNgb`, `vrtSetFadeTable`, `rsOpenLib`, `rsFind`, `rsLoad`, `rsCloseLib`, `ngiStrLength`, `vrtRectangle`, `vrtTextOut`, `vrtPutDib`, `vrtBind`, `n3dSetLighting`
- WALK3D.DLL → **LIGHT32.DLL** (1): `LoadLighting`

## Модули

### BSP32.DLL

Entry: `0x100023c0`; секции: `.text`@0x1000 (21600), `.rdata`@0x7000 (1112), `.data`@0x8000 (11252), `.idata`@0xb000 (942), `.rsrc`@0xc000 (1132), `.reloc`@0xd000 (1312)

Строки DLL в образе: bsp32.dll, kernel32.dll, ngi32.dll, user32.dll

- **NGI32.DLL** (1): `ngiProcessError`
- **KERNEL32.DLL** (33): `GetModuleFileNameA`, `GetCPInfo`, `GetCommandLineA`, `GetProcAddress`, `GetModuleHandleA`, `GetVersion`, `HeapAlloc`, `HeapFree`, `ExitProcess`, `TerminateProcess`, `GetCurrentProcess`, `SetHandleCount`, `GetStdHandle`, `GetFileType`, `GetStartupInfoA`, `HeapDestroy`, `HeapCreate`, `VirtualFree`, `WideCharToMultiByte`, `WriteFile`, `GetACP`, `GetOEMCP`, `FreeEnvironmentStringsA`, `MultiByteToWideChar`, `FreeEnvironmentStringsW`, `GetEnvironmentStrings`, `GetEnvironmentStringsW`, `GetStringTypeA`, `VirtualAlloc`, `LoadLibraryA`, `LCMapStringW`, `GetStringTypeW`, `LCMapStringA`

Экспорты:

- 1: `LoadBspTree` @ 0x10001130

### LIGHT32.DLL

Entry: `0x10003b90`; секции: `.text`@0x1000 (42298), `.rdata`@0xc000 (3275), `.data`@0xd000 (21012), `.idata`@0x13000 (1588), `.rsrc`@0x14000 (1164), `.reloc`@0x15000 (3648)

Строки DLL в образе: kernel32.dll, light32.dll, ngi32.dll, user32.dll

- **NGI32.DLL** (2): `ngiIsBackSurface`, `ngiProcessError`
- **KERNEL32.DLL** (57): `HeapCreate`, `HeapDestroy`, `RtlUnwind`, `GetCommandLineA`, `GetProcAddress`, `GetModuleHandleA`, `GetVersion`, `HeapFree`, `HeapAlloc`, `GetCurrentThreadId`, `TlsSetValue`, `TlsAlloc`, `TlsFree`, `SetLastError`, `TlsGetValue`, `GetLastError`, `ExitProcess`, `TerminateProcess`, `GetCurrentProcess`, `SetHandleCount`, `GetStdHandle`, `GetFileType`, `GetStartupInfoA`, `DeleteCriticalSection`, `GetModuleFileNameA`, `GetCPInfo`, `GetACP`, `GetOEMCP`, `FreeEnvironmentStringsA`, `MultiByteToWideChar`, `FreeEnvironmentStringsW`, `GetEnvironmentStrings`, `GetEnvironmentStringsW`, `WideCharToMultiByte`, `GetStringTypeA`, `VirtualFree`, `WriteFile`, `InterlockedDecrement`, `InterlockedIncrement`, `InitializeCriticalSection`, `EnterCriticalSection`, `LeaveCriticalSection`, `VirtualAlloc`, `SetUnhandledExceptionFilter`, `IsBadReadPtr`, `IsBadWritePtr`, `IsBadCodePtr`, `LoadLibraryA`, `GetLocaleInfoW`, `GetStringTypeW`, `LCMapStringA`, `LCMapStringW`, `GetLocaleInfoA`, `SetStdHandle`, `FlushFileBuffers`, `CloseHandle`, `SetFilePointer`

Экспорты:

- 1: `LoadLighting` @ 0x10001130

### MRT32.DLL

Entry: `0x10002410`; секции: `.text`@0x1000 (21680), `.rdata`@0x7000 (1281), `.data`@0x8000 (11796), `.idata`@0xb000 (1004), `.rsrc`@0xc000 (1424), `.reloc`@0xd000 (1418)

Строки DLL в образе: kernel32.dll, mrt32.dll, ngi32.dll, user32.dll

- **NGI32.DLL** (1): `ngiProcessError`
- **USER32.DLL** (1): `LoadStringA`
- **KERNEL32.DLL** (33): `GetCPInfo`, `GetACP`, `GetModuleFileNameA`, `GetCommandLineA`, `GetProcAddress`, `GetModuleHandleA`, `GetVersion`, `ExitProcess`, `TerminateProcess`, `GetCurrentProcess`, `SetHandleCount`, `GetStdHandle`, `GetFileType`, `GetStartupInfoA`, `HeapDestroy`, `HeapCreate`, `VirtualFree`, `GetStringTypeW`, `LCMapStringA`, `LCMapStringW`, `GetOEMCP`, `FreeEnvironmentStringsA`, `MultiByteToWideChar`, `FreeEnvironmentStringsW`, `GetEnvironmentStrings`, `GetEnvironmentStringsW`, `WideCharToMultiByte`, `WriteFile`, `HeapAlloc`, `HeapFree`, `VirtualAlloc`, `LoadLibraryA`, `GetStringTypeA`

Экспорты:

- 1: `mrtGetPlane` @ 0x10001f10
- 2: `mrtRayIntersectsPlane` @ 0x10001d60
- 3: `mrtPointInPoly` @ 0x10001c00
- 4: `mrtCubeIntersectsPoly` @ 0x100019d0
- 5: `mrtParaIntersectsPoly` @ 0x10001ad0

### NAV32.DLL

Entry: `0x100021e0`; секции: `.text`@0x1000 (15653), `.rdata`@0x5000 (1182), `.data`@0x6000 (10456), `.idata`@0x9000 (1650), `.rsrc`@0xa000 (1036), `.reloc`@0xb000 (1304)

Строки DLL в образе: gdi32.dll, kernel32.dll, msvfw32.dll, nav32.dll, user32.dll, winmm.dll

- **KERNEL32.DLL** (39): `CreateFileMappingA`, `UnmapViewOfFile`, `CloseHandle`, `CreateFileA`, `Sleep`, `GetModuleHandleA`, `GetCurrentProcess`, `ExitProcess`, `IsBadCodePtr`, `TerminateProcess`, `IsBadReadPtr`, `LoadLibraryA`, `IsBadWritePtr`, `VirtualAlloc`, `WriteFile`, `WideCharToMultiByte`, `GetEnvironmentStringsW`, `GetEnvironmentStrings`, `FreeEnvironmentStringsW`, `FreeEnvironmentStringsA`, `GetOEMCP`, `RtlUnwind`, `GetCommandLineA`, `GetProcAddress`, `MapViewOfFile`, `GetVersion`, `HeapFree`, `HeapAlloc`, `SetUnhandledExceptionFilter`, `GetACP`, `HeapDestroy`, `SetHandleCount`, `GetStdHandle`, `GetFileType`, `GetStartupInfoA`, `HeapCreate`, `VirtualFree`, `GetModuleFileNameA`, `GetCPInfo`
- **USER32.DLL** (4): `PtInRect`, `PeekMessageA`, `ReleaseDC`, `GetDC`
- **GDI32.DLL** (4): `GetDeviceCaps`, `DeleteObject`, `CreatePalette`, `GdiFlush`
- **WINMM.DLL** (3): `timeGetTime`, `timeBeginPeriod`, `timeEndPeriod`
- **MSVFW32.DLL** (9): `DrawDibClose`, `DrawDibSetPalette`, `DrawDibRealize`, `DrawDibBegin`, `DrawDibStart`, `DrawDibStop`, `DrawDibEnd`, `DrawDibDraw`, `DrawDibOpen`

Экспорты:

- 1: `navCreateInstance` @ 0x10001010

### NGI32.DLL

Entry: `0x10017b80`; секции: `.text`@0x1000 (135188), `.rdata`@0x23000 (7429), `.data`@0x25000 (38296), `.idata`@0x2f000 (3024), `.rsrc`@0x30000 (45892), `.reloc`@0x3c000 (8042)

Строки DLL в образе: bsp32.dll, gdi32.dll, kernel32.dll, ngi32.dll, user32.dll, winmm.dll

Строки DirectX API: DirectDraw, DirectDrawCreate, DirectDrawEnumerateA, DirectDrawPtrs

- **WINMM.DLL** (1): `timeGetTime`
- **KERNEL32.DLL** (84): `WaitForSingleObject`, `ResetEvent`, `SetThreadPriority`, `Sleep`, `CloseHandle`, `SetEvent`, `FreeResource`, `LockResource`, `LoadResource`, `FindResourceA`, `GetSystemInfo`, `CreateFileA`, `GetFileSize`, `CreateFileMappingA`, `MapViewOfFile`, `GlobalMemoryStatus`, `QueryPerformanceCounter`, `lstrcmpiA`, `LoadLibraryA`, `GetProcAddress`, `FreeLibrary`, `IsBadReadPtr`, `IsBadWritePtr`, `CreateEventA`, `UnmapViewOfFile`, `GetCurrentProcess`, `TlsGetValue`, `SetLastError`, `GetLocaleInfoW`, `GetLocaleInfoA`, `SetEndOfFile`, `SetFilePointer`, `LCMapStringW`, `IsBadCodePtr`, `HeapAlloc`, `HeapFree`, `HeapSize`, `ExitProcess`, `TerminateProcess`, `SetUnhandledExceptionFilter`, `HeapReAlloc`, `GetLastError`, `CreateThread`, `GetCurrentThreadId`, `TlsSetValue`, `ExitThread`, `GetCommandLineA`, `GetModuleHandleA`, `GetVersion`, `HeapDestroy`, `HeapCreate`, `VirtualFree`, `InitializeCriticalSection`, `DeleteCriticalSection`, `EnterCriticalSection`, `LeaveCriticalSection`, `VirtualAlloc`, `TlsAlloc`, `TlsFree`, `LCMapStringA`, `MultiByteToWideChar`, `UnhandledExceptionFilter`, `RtlUnwind`, `SetHandleCount`, `GetStdHandle`, `GetFileType`, `GetStartupInfoA`, `GetModuleFileNameA`, `GetCPInfo`, `GetACP`, `GetOEMCP`, `FreeEnvironmentStringsA`, `InterlockedIncrement`, `FreeEnvironmentStringsW`, `GetEnvironmentStrings`, `GetEnvironmentStringsW`, `WideCharToMultiByte`, `WriteFile`, `InterlockedDecrement`, `SetStdHandle`, `FlushFileBuffers`, `GetStringTypeA`, `GetStringTypeW`, `ReadFile`
- **USER32.DLL** (13): `ReleaseDC`, `GetDC`, `GetActiveWindow`, `LoadStringA`, `MessageBoxA`, `MessageBeep`, `UnloadKeyboardLayout`, `LoadKeyboardLayoutA`, `wsprintfA`, `ScreenToClient`, `GetWindowRect`, `WindowFromDC`, `ClientToScreen`
- **GDI32.DLL** (15): `RealizePalette`, `DeleteObject`, `SelectPalette`, `CreatePalette`, `GetSystemPaletteEntries`, `GetSystemPaletteUse`, `SetSystemPaletteUse`, `GetDeviceCaps`, `SetDIBitsToDevice`, `CreateDIBSection`, `GdiFlush`, `DeleteDC`, `BitBlt`, `SelectObject`, `CreateCompatibleDC`

Экспорты:

- 1: `vrtBind` @ 0x1000f060
- 2: `vrtUnbind` @ 0x1000f4a0
- 3: `vrtSetViewPos` @ 0x100011e0
- 4: `vrtSetFadeTable` @ 0x10014f30
- 5: `vrtSetCameraParam` @ 0x100016b0
- 6: `vrtSetCamera` @ 0x100017a0
- 7: `vrtSetOrigin` @ 0x1000f520
- 8: `vrtGetViewPos` @ 0x100017b0
- 9: `vrtGetCameraParam` @ 0x100017d0
- 10: `vrtSetFadeRatio` @ 0x10010c00
- 11: `vrtSetScan` @ 0x1000f540
- 12: `vrtSetBuffer` @ 0x1000f550
- 13: `vrtSetClipRect` @ 0x1000f5e0
- 14: `vrtFlush` @ 0x10010560
- 15: `vrtPutPixel` @ 0x10010c10
- 16: `vrtPutNgb` @ 0x10010d30
- 17: `vrtLine` @ 0x10012080
- 18: `vrtRectangle` @ 0x100122e0
- 19: `vrtEllipse` @ 0x100127b0
- 20: `vrtPutDib` @ 0x10012ce0
- 21: `vrtTextOut` @ 0x10014230
- 22: `vrtStretchNgb` @ 0x100142b0
- 23: `vrtSetRasterMode` @ 0x1000f9c0
- 24: `vrtRedrawRect` @ 0x10010740
- 25: `vrtRotateImage` @ 0x10014bb0
- 26: `vrtRotateImageOld` @ 0x10014720
- 27: `vrtBrowse` @ 0x10008850
- 28: `vrtGetCmp` @ 0x10014ea0
- 29: `vrtPutShadedNgb` @ 0x10011180
- 30: `vrtPutNgbWithShadow` @ 0x10011670
- 31: `ngiProcessError` @ 0x10009690
- 32: `ngiGetSinCos` @ 0x10016f40
- 33: `ngiSetNgbOrigin` @ 0x10008990
- 34: `ngiShiftNgbOrigin` @ 0x100089c0
- 35: `ngiGetNgbWidth` @ 0x10008a90
- 36: `ngiGetNgbHeight` @ 0x10008ab0
- 37: `ngiGetDibInfo` @ 0x10008ad0
- 38: `ngiStrLength` @ 0x10009260
- 39: `ngiSetPalette` @ 0x10008cc0
- 40: `ngiFreeTexture` @ 0x1000d9d0
- 41: `ngiSetPaletteEx` @ 0x10008d00
- 42: `ngiFreeFadeTable` @ 0x1000daf0
- 43: `ngiDeleteBspTree` @ 0x1000dfd0
- 44: `ngiGetNgbPixel` @ 0x100089e0
- 45: `ngiFree` @ 0x1000dad0
- 46: `ngiGetMemSize` @ 0x1000c7f0
- 47: `ngiFixedMemMaxBlock` @ 0x1000c470
- 48: `ngiMmx` @ 0x10009840
- 49: `ngiTuneDirectDraw` @ 0x1000a040
- 50: `ngiGetDirectDrawPtrs` @ 0x1000c410
- 51: `ngiUnpack` @ 0x1000c800
- 52: `ngiGetClocks` @ 0x1000c430
- 53: `ngiPPro` @ 0x10009960
- 54: `ngiAlloc` @ 0x1000daa0
- 55: `ngiGetPalette` @ 0x10009250
- 56: `ngiFreeBitmap` @ 0x1000da60
- 57: `ngiMulDiv` @ 0x10016f60
- 58: `ngiFastBlt` @ 0x10015000
- 59: `ngiSetDebugOutput` @ 0x10009600
- 60: `n3dClearBuffers` @ 0x10001ff0
- 61: `n3dPutPixel` @ 0x10001800
- 62: `n3dPrimitive` @ 0x10002420
- 63: `n3dSetGranularity` @ 0x10002890
- 64: `n3dSetSpanNum` @ 0x10001070
- 65: `n3dSetMipmapSelector` @ 0x10001160
- 66: `n3dGetWaterline` @ 0x10001c50
- 67: `n3dSetMinTexturedArea` @ 0x100011a0
- 68: `n3dWorldToScreen` @ 0x10002210
- 69: `n3dSetLighting` @ 0x100018c0
- 70: `bspInsertDot` @ 0x1000dfe0
- 71: `bspRemoveDot` @ 0x1000e020
- 72: `bspRemoveAll` @ 0x1000e050
- 73: `bspBrowse` @ 0x10008910
- 80: `rsOpenLib` @ 0x1000c490
- 81: `rsCloseLib` @ 0x1000d990
- 82: `rsLoad` @ 0x1000c940
- 83: `rsLoadTexture` @ 0x1000cde0
- 84: `rsGetInfo` @ 0x1000cd30
- 85: `rsLibNum` @ 0x1000cdd0
- 86: `rsSelect` @ 0x1000d1b0
- 87: `rsThreadLoad` @ 0x1000d380
- 88: `rsNumReady` @ 0x1000d520
- 89: `rsThreadTerminate` @ 0x1000d8c0
- 90: `rsState` @ 0x1000d580
- 91: `rsRetrieve` @ 0x1000d6a0
- 92: `rsModuleState` @ 0x1000d660
- 93: `rsLoadMultiTexture` @ 0x1000d170
- 94: `rsLoadFadeTable` @ 0x10001590
- 95: `rsLoadBspTree` @ 0x1000de50
- 96: `rsEmulateMedia` @ 0x1000d370
- 97: `rsLoadBitmap` @ 0x1000db20
- 98: `rsLoadBspTreeEx` @ 0x1000dd80
- 99: `rsLoadPacked` @ 0x1000c820
- 100: `rsGetPackMethod` @ 0x1000cd90
- 101: `rsLoadFast` @ 0x1000c8b0
- 102: `rsLoadByName` @ 0x1000cd00
- 103: `rsFind` @ 0x1000cbe0
- 104: `rsLoadWave` @ 0x1000dc60
- 110: `vrtBrowsePvs` @ 0x10008890
- 111: `vrtPutShadedDib` @ 0x10013240
- 112: `vrtPutDibWithShadow` @ 0x10013830
- 140: `ngiProfileStart` @ 0x10016fa0
- 141: `ngiProfileEnd` @ 0x10016fa0
- 142: `ngi3DHW` @ 0x10009a90
- 143: `ngiFlipToGDI` @ 0x1000c3e0
- 144: `ngiIsBackSurface` @ 0x1000c3f0
- 160: `n3dGetPortalClipRect` @ 0x100086e0
- 161: `n3dSetObjectPos` @ 0x10001900
- 162: `n3dObjectToWorld` @ 0x10001a60
- 163: `n3dWorldToObject` @ 0x10001b60
- 164: `n3dEndScene` @ 0x10008840

### NGI32BL.DLL

Entry: `0x100058e0`; секции: `.text`@0x1000 (29168), `.rdata`@0x9000 (988), `.data`@0xa000 (15288), `.idata`@0xe000 (1158), `.rsrc`@0xf000 (1152), `.reloc`@0x10000 (1354)

Строки DLL в образе: kernel32.dll, ngi32bl.dll, user32.dll

- **KERNEL32.DLL** (43): `FreeEnvironmentStringsA`, `GetProcAddress`, `GetModuleHandleA`, `GetVersion`, `ExitProcess`, `TerminateProcess`, `GetCurrentProcess`, `GetCurrentThreadId`, `TlsSetValue`, `TlsAlloc`, `TlsFree`, `SetLastError`, `TlsGetValue`, `GetLastError`, `SetHandleCount`, `GetStdHandle`, `GetFileType`, `GetStartupInfoA`, `DeleteCriticalSection`, `GetModuleFileNameA`, `GetCPInfo`, `GetACP`, `GetOEMCP`, `GetCommandLineA`, `FreeEnvironmentStringsW`, `GetEnvironmentStrings`, `GetEnvironmentStringsW`, `WideCharToMultiByte`, `HeapDestroy`, `HeapCreate`, `VirtualFree`, `WriteFile`, `InitializeCriticalSection`, `EnterCriticalSection`, `LeaveCriticalSection`, `HeapAlloc`, `HeapFree`, `VirtualAlloc`, `LoadLibraryA`, `FlushFileBuffers`, `CloseHandle`, `SetStdHandle`, `SetFilePointer`

Экспорты:

- 3: `FillCustomPtr` @ 0x10001010

### NGI32CL.DLL

Entry: `0x10001b30`; секции: `.text`@0x1000 (11339), `.rdata`@0x4000 (501), `.data`@0x5000 (8504), `.idata`@0x8000 (1056), `.reloc`@0x9000 (1242)

Строки DLL в образе: kernel32.dll, ngi32cl.dll, user32.dll

- **KERNEL32.DLL** (39): `GetACP`, `GetProcAddress`, `GetModuleHandleA`, `GetVersion`, `ExitProcess`, `GetCurrentThreadId`, `TlsSetValue`, `TlsAlloc`, `TlsFree`, `SetLastError`, `TlsGetValue`, `GetLastError`, `HeapCreate`, `HeapDestroy`, `SetHandleCount`, `GetFileType`, `GetStdHandle`, `GetStartupInfoA`, `DeleteCriticalSection`, `GetModuleFileNameA`, `GetCPInfo`, `GetCommandLineA`, `GetOEMCP`, `FreeEnvironmentStringsA`, `GetEnvironmentStrings`, `FreeEnvironmentStringsW`, `GetEnvironmentStringsW`, `WideCharToMultiByte`, `WriteFile`, `InitializeCriticalSection`, `EnterCriticalSection`, `LeaveCriticalSection`, `HeapAlloc`, `HeapFree`, `LoadLibraryA`, `FlushFileBuffers`, `CloseHandle`, `SetStdHandle`, `SetFilePointer`

Экспорты:

- 1: `PalIndCopy` @ 0x10001020
- 2: `HiColCopy` @ 0x10001080
- 3: `True24Copy` @ 0x10001170
- 4: `True32Copy` @ 0x100012a0
- 5: `mmxClear` @ 0x10001010
- 6: `MemCopy` @ 0x10001390
- 7: `MemFill` @ 0x100013f0
- 8: `CopyTranspRow` @ 0x10001440
- 9: `ClearBufferRow` @ 0x100014c0
- 10: `LookUpCopy` @ 0x100016b0
- 11: `LookUpCopyTransp` @ 0x100017c0
- 12: `StretchRowCmp___` @ 0x10001900
- 13: `StretchRowCmp_l_` @ 0x100019a0

### NGI32KL.DLL

Entry: `0x10003d40`; секции: `.text`@0x1000 (22096), `.rdata`@0x7000 (1004), `.data`@0x8000 (15320), `.idata`@0xc000 (1158), `.data1`@0xd000 (64), `.rsrc`@0xe000 (1232), `.reloc`@0xf000 (1374)

Строки DLL в образе: kernel32.dll, ngi32kl.dll, user32.dll

- **KERNEL32.DLL** (43): `FreeEnvironmentStringsA`, `GetProcAddress`, `GetModuleHandleA`, `GetVersion`, `ExitProcess`, `TerminateProcess`, `GetCurrentProcess`, `GetCurrentThreadId`, `TlsSetValue`, `TlsAlloc`, `TlsFree`, `SetLastError`, `TlsGetValue`, `GetLastError`, `SetHandleCount`, `GetStdHandle`, `GetFileType`, `GetStartupInfoA`, `DeleteCriticalSection`, `GetModuleFileNameA`, `GetCPInfo`, `GetACP`, `GetOEMCP`, `GetCommandLineA`, `FreeEnvironmentStringsW`, `GetEnvironmentStrings`, `GetEnvironmentStringsW`, `WideCharToMultiByte`, `HeapDestroy`, `HeapCreate`, `VirtualFree`, `WriteFile`, `InitializeCriticalSection`, `EnterCriticalSection`, `LeaveCriticalSection`, `HeapAlloc`, `HeapFree`, `VirtualAlloc`, `LoadLibraryA`, `FlushFileBuffers`, `CloseHandle`, `SetStdHandle`, `SetFilePointer`

Экспорты:

- 3: `FillCustomPtr` @ 0x10001010

### NGI32P.DLL

Entry: `0x100058e0`; секции: `.text`@0x1000 (29168), `.rdata`@0x9000 (1003), `.data`@0xa000 (15288), `.idata`@0xe000 (1158), `.rsrc`@0xf000 (1164), `.reloc`@0x10000 (1354)

Строки DLL в образе: kernel32.dll, ngi32p.dll, user32.dll

- **KERNEL32.DLL** (43): `FreeEnvironmentStringsA`, `GetProcAddress`, `GetModuleHandleA`, `GetVersion`, `ExitProcess`, `TerminateProcess`, `GetCurrentProcess`, `GetCurrentThreadId`, `TlsSetValue`, `TlsAlloc`, `TlsFree`, `SetLastError`, `TlsGetValue`, `GetLastError`, `SetHandleCount`, `GetStdHandle`, `GetFileType`, `GetStartupInfoA`, `DeleteCriticalSection`, `GetModuleFileNameA`, `GetCPInfo`, `GetACP`, `GetOEMCP`, `GetCommandLineA`, `FreeEnvironmentStringsW`, `GetEnvironmentStrings`, `GetEnvironmentStringsW`, `WideCharToMultiByte`, `HeapDestroy`, `HeapCreate`, `VirtualFree`, `WriteFile`, `InitializeCriticalSection`, `EnterCriticalSection`, `LeaveCriticalSection`, `HeapAlloc`, `HeapFree`, `VirtualAlloc`, `LoadLibraryA`, `FlushFileBuffers`, `CloseHandle`, `SetStdHandle`, `SetFilePointer`

Экспорты:

- 3: `FillCustomPtr` @ 0x10001010

### NGI32PM.DLL

Entry: `0x10003e60`; секции: `.text`@0x1000 (22384), `.rdata`@0x7000 (1004), `.data`@0x8000 (15320), `.idata`@0xc000 (1158), `.data1`@0xd000 (64), `.rsrc`@0xe000 (1172), `.reloc`@0xf000 (1364)

Строки DLL в образе: kernel32.dll, ngi32pm.dll, user32.dll

- **KERNEL32.DLL** (43): `FreeEnvironmentStringsA`, `GetProcAddress`, `GetModuleHandleA`, `GetVersion`, `ExitProcess`, `TerminateProcess`, `GetCurrentProcess`, `GetCurrentThreadId`, `TlsSetValue`, `TlsAlloc`, `TlsFree`, `SetLastError`, `TlsGetValue`, `GetLastError`, `SetHandleCount`, `GetStdHandle`, `GetFileType`, `GetStartupInfoA`, `DeleteCriticalSection`, `GetModuleFileNameA`, `GetCPInfo`, `GetACP`, `GetOEMCP`, `GetCommandLineA`, `FreeEnvironmentStringsW`, `GetEnvironmentStrings`, `GetEnvironmentStringsW`, `WideCharToMultiByte`, `HeapDestroy`, `HeapCreate`, `VirtualFree`, `WriteFile`, `InitializeCriticalSection`, `EnterCriticalSection`, `LeaveCriticalSection`, `HeapAlloc`, `HeapFree`, `VirtualAlloc`, `LoadLibraryA`, `FlushFileBuffers`, `CloseHandle`, `SetStdHandle`, `SetFilePointer`

Экспорты:

- 3: `FillCustomPtr` @ 0x10001010

### NGI32PP.DLL

Entry: `0x10005fb0`; секции: `.text`@0x1000 (30912), `.rdata`@0x9000 (1004), `.data`@0xa000 (15288), `.idata`@0xe000 (1158), `.rsrc`@0xf000 (1156), `.reloc`@0x10000 (1354)

Строки DLL в образе: kernel32.dll, ngi32pp.dll, user32.dll

- **KERNEL32.DLL** (43): `FreeEnvironmentStringsA`, `GetProcAddress`, `GetModuleHandleA`, `GetVersion`, `ExitProcess`, `TerminateProcess`, `GetCurrentProcess`, `GetCurrentThreadId`, `TlsSetValue`, `TlsAlloc`, `TlsFree`, `SetLastError`, `TlsGetValue`, `GetLastError`, `SetHandleCount`, `GetStdHandle`, `GetFileType`, `GetStartupInfoA`, `DeleteCriticalSection`, `GetModuleFileNameA`, `GetCPInfo`, `GetACP`, `GetOEMCP`, `GetCommandLineA`, `FreeEnvironmentStringsW`, `GetEnvironmentStrings`, `GetEnvironmentStringsW`, `WideCharToMultiByte`, `HeapDestroy`, `HeapCreate`, `VirtualFree`, `WriteFile`, `InitializeCriticalSection`, `EnterCriticalSection`, `LeaveCriticalSection`, `HeapAlloc`, `HeapFree`, `VirtualAlloc`, `LoadLibraryA`, `FlushFileBuffers`, `CloseHandle`, `SetStdHandle`, `SetFilePointer`

Экспорты:

- 3: `FillCustomPtr` @ 0x10001010

### PARKAN.EXE

Entry: `0x439d50`; секции: `.text`@0x1000 (277592), `.rdata`@0x45000 (7704), `.data`@0x47000 (485132), `.rsrc`@0xbe000 (10800)

Строки DLL в образе: dplay.dll, dsound.dll, gdi32.dll, kernel32.dll, mrt32.dll, nav32.dll, ngi32.dll, user32.dll, walk3d.dll, winmm.dll

Строки DirectX API: DirectSoundCreate

- **WINMM.DLL** (6): `joyGetNumDevs`, `joyGetPosEx`, `joyGetDevCapsA`, `mciGetErrorStringA`, `mciSendCommandA`, `timeGetTime`
- **KERNEL32.DLL** (82): `GetTickCount`, `GetDiskFreeSpaceA`, `Sleep`, `GetWindowsDirectoryA`, `RaiseException`, `LoadLibraryA`, `GetStringTypeW`, `GetStringTypeA`, `GetLocaleInfoA`, `CompareStringA`, `CompareStringW`, `GetLocaleInfoW`, `GetTimeZoneInformation`, `RtlUnwind`, `GetOEMCP`, `GetACP`, `GetCPInfo`, `WideCharToMultiByte`, `GetEnvironmentStringsW`, `GetEnvironmentStrings`, `FreeEnvironmentStringsW`, `MultiByteToWideChar`, `FreeEnvironmentStringsA`, `GetModuleFileNameA`, `UnhandledExceptionFilter`, `InterlockedIncrement`, `InterlockedDecrement`, `GetCurrentProcess`, `TerminateProcess`, `SetEndOfFile`, `HeapReAlloc`, `LCMapStringA`, `FlushFileBuffers`, `LCMapStringW`, `VirtualFree`, `VirtualAlloc`, `WriteFile`, `LeaveCriticalSection`, `EnterCriticalSection`, `DeleteCriticalSection`, `InitializeCriticalSection`, `GetProcAddress`, `TlsGetValue`, `SetLastError`, `TlsAlloc`, `TlsSetValue`, `GetCurrentThreadId`, `ExitProcess`, `GetVersion`, `GetCommandLineA`, `GetStartupInfoA`, `GetModuleHandleA`, `CreateFileA`, `GetFileType`, `HeapAlloc`, `ReadFile`, `HeapCreate`, `SetHandleCount`, `FindFirstFileA`, `CloseHandle`, `HeapFree`, `DeleteFileA`, `CreateDirectoryA`, `SetCurrentDirectoryA`, `GetCurrentDirectoryA`, `SetEnvironmentVariableA`, `FileTimeToLocalFileTime`, `FileTimeToSystemTime`, `FindClose`, `FindNextFileA`, `GlobalAlloc`, `GetLastError`, `LocalFree`, `LocalAlloc`, `FindResourceA`, `GlobalFree`, `LoadResource`, `SetFilePointer`, `LockResource`, `HeapDestroy`, `SetStdHandle`, `GetStdHandle`
- **USER32.DLL** (25): `BeginPaint`, `PostMessageA`, `PostQuitMessage`, `ShowCursor`, `KillTimer`, `SetTimer`, `SetRect`, `SystemParametersInfoA`, `LoadIconA`, `RegisterClassA`, `CreateWindowExA`, `ShowWindow`, `UpdateWindow`, `GetDC`, `TranslateMessage`, `DispatchMessageA`, `LoadCursorA`, `DefWindowProcA`, `ClipCursor`, `EndPaint`, `SetCursorPos`, `MessageBoxA`, `wsprintfA`, `PeekMessageA`, `SetCursor`
- **GDI32.DLL** (1): `GetStockObject`
- **MRT32.DLL** (1): `mrtGetPlane`
- **NAV32.DLL** (1): `navCreateInstance`
- **NGI32.DLL** (45): `rsLibNum`, `n3dPrimitive`, `ngiFreeTexture`, `rsLoadMultiTexture`, `rsLoadWave`, `ngiFixedMemMaxBlock`, `vrtPutPixel`, `vrtStretchNgb`, `vrtPutShadedNgb`, `n3dClearBuffers`, `ngiFreeFadeTable`, `rsLoadFadeTable`, `vrtSetBuffer`, `vrtSetFadeRatio`, `ngiTuneDirectDraw`, `ngiPPro`, `ngiMmx`, `ngiSetDebugOutput`, `vrtSetViewPos`, `vrtSetRasterMode`, `vrtSetClipRect`, `vrtRotateImageOld`, `ngiSetNgbOrigin`, `rsGetInfo`, `vrtSetFadeTable`, `vrtLine`, `ngiStrLength`, `rsOpenLib`, `rsLoad`, `rsCloseLib`, `vrtBind`, `vrtRectangle`, `vrtSetOrigin`, `vrtTextOut`, `vrtFlush`, `vrtRedrawRect`, `vrtUnbind`, `ngiFree`, `vrtPutNgb`, `ngiShiftNgbOrigin`, `vrtEllipse`, `vrtSetCameraParam`, `vrtPutDib`, `ngiSetPalette`, `n3dSetSpanNum`
- **WALK3D.DLL** (2): `Walker_Game`, `WalkerWndProc`
- **DSOUND.DLL** (1): `DirectSoundCreate`

### PINST.EXE

Entry: `0x4074f0`; секции: `.text`@0x1000 (71896), `.rdata`@0x13000 (3019), `.data`@0x14000 (74812), `.idata`@0x27000 (3474), `.rsrc`@0x28000 (1560)

Строки DLL в образе: advapi32.dll, dsound.dll, kernel32.dll, mrt32.dll, ngi32.dll, shell32.dll, user32.dll, winmm.dll

Строки DirectX API: DirectSoundCreate

- **KERNEL32.DLL** (89): `GetWindowsDirectoryA`, `GetModuleFileNameA`, `lstrcpyA`, `_lcreat`, `GetShortPathNameA`, `SetFileAttributesA`, `Sleep`, `_lwrite`, `_lclose`, `WinExec`, `lstrlenA`, `GlobalMemoryStatus`, `GetDiskFreeSpaceA`, `GlobalFree`, `GetDriveTypeA`, `InterlockedIncrement`, `CompareStringA`, `GetFullPathNameA`, `SetEndOfFile`, `GetLocaleInfoW`, `LoadLibraryA`, `GetStringTypeW`, `GetLocaleInfoA`, `GetTimeZoneInformation`, `CreateFileA`, `GetStringTypeA`, `SetStdHandle`, `FlushFileBuffers`, `SetFilePointer`, `RtlUnwind`, `GetStdHandle`, `HeapReAlloc`, `CompareStringW`, `GetFileType`, `MultiByteToWideChar`, `SetHandleCount`, `GetOEMCP`, `GetACP`, `GetCPInfo`, `GetEnvironmentStringsW`, `GetEnvironmentStrings`, `FreeEnvironmentStringsW`, `FreeEnvironmentStringsA`, `UnhandledExceptionFilter`, `GetCurrentProcess`, `TerminateProcess`, `TlsGetValue`, `SetLastError`, `TlsAlloc`, `TlsSetValue`, `GetCurrentThreadId`, `ReadFile`, `VirtualAlloc`, `VirtualFree`, `HeapCreate`, `HeapDestroy`, `WriteFile`, `GetProcAddress`, `CloseHandle`, `LCMapStringW`, `LCMapStringA`, `WideCharToMultiByte`, `DeleteCriticalSection`, `ExitProcess`, `LockResource`, `LoadResource`, `GlobalAlloc`, `lstrcatA`, `FindResourceA`, `LocalAlloc`, `LocalFree`, `GetLastError`, `SetEnvironmentVariableA`, `GetCurrentDirectoryA`, `SetCurrentDirectoryA`, `InterlockedDecrement`, `LeaveCriticalSection`, `EnterCriticalSection`, `FileTimeToSystemTime`, `HeapFree`, `HeapAlloc`, `FindFirstFileA`, `FindNextFileA`, `FileTimeToLocalFileTime`, `GetModuleHandleA`, `GetStartupInfoA`, `GetCommandLineA`, `GetVersion`, `InitializeCriticalSection`
- **USER32.DLL** (19): `wsprintfA`, `SetCursor`, `EnableWindow`, `GetCursorPos`, `SetTimer`, `KillTimer`, `GetDlgItem`, `SetCursorPos`, `EndDialog`, `ShowCursor`, `FindWindowA`, `GetDC`, `MessageBoxA`, `LoadCursorA`, `CharNextA`, `DialogBoxParamA`, `SetWindowTextA`, `wvsprintfA`, `SetDlgItemTextA`
- **ADVAPI32.DLL** (4): `RegSetValueExA`, `RegCloseKey`, `RegSetValueA`, `RegCreateKeyExA`
- **SHELL32.DLL** (1): `SHFileOperationA`
- **WINMM.DLL** (1): `timeGetTime`
- **MRT32.DLL** (1): `mrtGetPlane`
- **NGI32.DLL** (30): `ngiStrLength`, `vrtTextOut`, `vrtSetCameraParam`, `vrtSetViewPos`, `n3dSetSpanNum`, `vrtSetRasterMode`, `n3dClearBuffers`, `rsLibNum`, `rsGetInfo`, `n3dPrimitive`, `ngiFreeTexture`, `rsLoadMultiTexture`, `ngiSetPalette`, `vrtSetClipRect`, `ngiFree`, `rsCloseLib`, `vrtPutDib`, `ngiSetNgbOrigin`, `vrtPutNgb`, `ngiFreeFadeTable`, `vrtUnbind`, `ngiTuneDirectDraw`, `vrtBind`, `rsOpenLib`, `rsLoad`, `vrtRectangle`, `vrtFlush`, `rsLoadFadeTable`, `vrtSetFadeTable`, `ngiGetDibInfo`
- **DSOUND.DLL** (1): `DirectSoundCreate`

### WALK3D.DLL

Entry: `0x1002eb50`; секции: `.text`@0x1000 (226413), `.rdata`@0x39000 (2353), `.data`@0x3a000 (1225068), `.idata`@0x166000 (2756), `.reloc`@0x167000 (28624)

Строки DLL в образе: dsound.dll, gdi32.dll, kernel32.dll, light32.dll, mrt32.dll, ngi32.dll, user32.dll, walk3d.dll, winmm.dll

Строки DirectX API: DirectSoundCreate

- **WINMM.DLL** (1): `timeGetTime`
- **USER32.DLL** (17): `ShowCursor`, `GetClipCursor`, `SetCapture`, `DefWindowProcA`, `BeginPaint`, `EndPaint`, `GetCursor`, `LoadCursorFromFileA`, `SetCursor`, `SetCursorPos`, `ReleaseCapture`, `GetDC`, `MessageBoxA`, `PeekMessageA`, `TranslateMessage`, `DispatchMessageA`, `PostMessageA`
- **GDI32.DLL** (0): 
- **MRT32.DLL** (5): `mrtPointInPoly`, `mrtCubeIntersectsPoly`, `mrtParaIntersectsPoly`, `mrtGetPlane`, `mrtRayIntersectsPlane`
- **NGI32.DLL** (54): `n3dGetWaterline`, `vrtGetCameraParam`, `n3dSetMinTexturedArea`, `ngiDeleteBspTree`, `bspInsertDot`, `ngiSetPalette`, `vrtPutShadedNgb`, `vrtSetFadeRatio`, `rsLoadBspTreeEx`, `rsLoadBspTree`, `bspRemoveDot`, `vrtSetViewPos`, `vrtSetBuffer`, `ngiFreeFadeTable`, `vrtUnbind`, `ngiTuneDirectDraw`, `rsLoadFadeTable`, `vrtSetCameraParam`, `n3dSetSpanNum`, `vrtSetRasterMode`, `n3dClearBuffers`, `ngiMmx`, `ngiProfileStart`, `ngiProfileEnd`, `vrtBrowsePvs`, `n3dSetGranularity`, `n3dSetMipmapSelector`, `ngiGetClocks`, `rsLoadTexture`, `rsLoadWave`, `vrtFlush`, `ngiFlipToGDI`, `vrtLine`, `n3dWorldToScreen`, `n3dPrimitive`, `ngiFreeTexture`, `rsLoadMultiTexture`, `rsGetInfo`, `ngiFree`, `ngiGetNgbWidth`, `ngiGetNgbHeight`, `ngiSetNgbOrigin`, `vrtPutNgb`, `vrtSetFadeTable`, `rsOpenLib`, `rsFind`, `rsLoad`, `rsCloseLib`, `ngiStrLength`, `vrtRectangle`, `vrtTextOut`, `vrtPutDib`, `vrtBind`, `n3dSetLighting`
- **LIGHT32.DLL** (1): `LoadLighting`
- **KERNEL32.DLL** (59): `CompareStringW`, `SetEnvironmentVariableA`, `RaiseException`, `SetEndOfFile`, `LoadLibraryA`, `HeapReAlloc`, `CompareStringA`, `LCMapStringW`, `LCMapStringA`, `CreateFileA`, `FlushFileBuffers`, `SetStdHandle`, `WideCharToMultiByte`, `GetEnvironmentStringsW`, `GetEnvironmentStrings`, `GetStringTypeA`, `GetStringTypeW`, `MultiByteToWideChar`, `FreeEnvironmentStringsW`, `GetCommandLineA`, `GetOEMCP`, `GetLocalTime`, `GetProcAddress`, `GetACP`, `GetCPInfo`, `GetModuleFileNameA`, `GetStartupInfoA`, `GetFileType`, `GetStdHandle`, `SetHandleCount`, `SetFilePointer`, `WriteFile`, `ReadFile`, `CloseHandle`, `VirtualAlloc`, `VirtualFree`, `HeapCreate`, `HeapDestroy`, `GetVersion`, `GetModuleHandleA`, `GlobalMemoryStatus`, `GetTickCount`, `HeapFree`, `GetSystemTime`, `GetTimeZoneInformation`, `GetCurrentProcess`, `TerminateProcess`, `ExitProcess`, `DeleteFileA`, `GetLastError`, `HeapAlloc`, `GlobalFree`, `LocalFree`, `LocalAlloc`, `FindResourceA`, `GlobalAlloc`, `FreeEnvironmentStringsA`, `LoadResource`, `LockResource`
- **DSOUND.DLL** (1): `DirectSoundCreate`

Экспорты:

- 1: `WalkerWndProc` @ 0x10018010
- 2: `Walker_Game` @ 0x10017540
