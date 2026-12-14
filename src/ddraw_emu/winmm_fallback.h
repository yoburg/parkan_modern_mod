#ifndef PARKAN_WINMM_FALLBACK_H
#define PARKAN_WINMM_FALLBACK_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

void winmm_fallback_ensure(void);
void winmm_fallback_post_loader_init(void);
void winmm_fallback_shutdown(void);

void WINAPI ParkanEnsureWinmmFallbackWithOrig(LPVOID orig_mci_send, LPVOID orig_mci_err, LPVOID orig_dsc);
void WINAPI ParkanAudioGetConfig(int *master, int *music, int *effects, int *video);
void WINAPI ParkanAudioSetConfig(int master, int music, int effects, int video);
int  WINAPI ParkanAudioGetPauseMax(void);
void WINAPI ParkanAudioSetPauseMax(int max_master_pct);
void WINAPI ParkanAudioSetPauseCap(int max_master_pct);
int  WINAPI ParkanAudioGetEffectiveMaster(void);
void WINAPI ParkanAudioSetCreateRole(int role);
LONG WINAPI ParkanAudioGetVideoVolumeDb(void);

#ifdef __cplusplus
}
#endif

#endif /* PARKAN_WINMM_FALLBACK_H */
