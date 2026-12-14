#ifndef PARKAN_MCI_CD_EMU_H
#define PARKAN_MCI_CD_EMU_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef MCIERROR (WINAPI *FnMciSendCommandA)(MCIDEVICEID, UINT, DWORD_PTR, DWORD_PTR);
typedef BOOL     (WINAPI *FnMciGetErrorStringA)(MCIERROR, LPSTR, UINT);

void mci_cd_init(const char *exe_dir, HMODULE sys_winmm);
void mci_cd_set_sys_winmm(HMODULE sys_winmm);
void mci_cd_set_passthrough(FnMciSendCommandA orig_send, FnMciGetErrorStringA orig_err);
void mci_cd_shutdown(void);

MCIERROR WINAPI mci_cd_send_command_a(MCIDEVICEID id, UINT msg, DWORD_PTR flags, DWORD_PTR param);
BOOL     WINAPI mci_cd_get_error_string_a(MCIERROR err, LPSTR buf, UINT len);

#ifdef __cplusplus
}
#endif

#endif /* PARKAN_MCI_CD_EMU_H */
