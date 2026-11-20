#ifndef PARKAN_AUDIO_ENGINE_H
#define PARKAN_AUDIO_ENGINE_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define AUDIO_ROLE_SFX   0
#define AUDIO_ROLE_VIDEO 1

/* Внутренний интерфейс для winmm_proxy.c (потокобезопасный вызов из DllMain допустим для init/shutdown) */
void audio_engine_init(const char *exe_dir);
void audio_engine_shutdown(void);
LONG audio_engine_get_music_gain_q16(void);

/* Экспортируемое API winmm.dll для меню настроек и NAV32.DLL */
void WINAPI ParkanAudioGetConfig(int *master, int *music, int *effects, int *video);
void WINAPI ParkanAudioSetConfig(int master, int music, int effects, int video);
void WINAPI ParkanAudioSetCreateRole(int role);
LONG WINAPI ParkanAudioGetVideoVolumeDb(void);

#endif /* PARKAN_AUDIO_ENGINE_H */
