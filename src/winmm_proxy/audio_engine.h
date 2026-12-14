#ifndef PARKAN_AUDIO_ENGINE_H
#define PARKAN_AUDIO_ENGINE_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>

#define AUDIO_ROLE_SFX   0
#define AUDIO_ROLE_VIDEO 1

struct IDirectSound;
struct IUnknown;

/* Внутренний интерфейс для winmm_proxy.c и резервного режима ddraw.dll */
void audio_engine_init(const char *exe_dir);
void audio_engine_shutdown(void);
LONG audio_engine_get_music_gain_q16(void);
LONG audio_engine_get_music_volume_db(void);
void audio_engine_set_real_direct_sound_create(HRESULT (WINAPI *real_fn)(const GUID *, struct IDirectSound **, struct IUnknown *));
HRESULT WINAPI audio_engine_direct_sound_create(const GUID *pcGuidDevice, struct IDirectSound **ppDS, struct IUnknown *pUnkOuter);

void audio_engine_get_config(int *master, int *music, int *effects, int *video);
void audio_engine_set_config(int master, int music, int effects, int video);
int  audio_engine_get_pause_max(void);
void audio_engine_set_pause_max(int max_master_pct);
void audio_engine_set_pause_cap(int max_master_pct);
int  audio_engine_get_effective_master(void);
void audio_engine_set_create_role(int role);
LONG audio_engine_get_video_volume_db(void);

#endif /* PARKAN_AUDIO_ENGINE_H */
