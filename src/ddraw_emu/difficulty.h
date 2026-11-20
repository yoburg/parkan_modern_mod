#ifndef PARKAN_DIFFICULTY_H
#define PARKAN_DIFFICULTY_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define DIFFICULTY_MIN_PCT     50
#define DIFFICULTY_MAX_PCT     200
#define DIFFICULTY_DEFAULT_PCT 100
#define DIFFICULTY_STEP_PCT    5

typedef struct {
    int space_incoming; /* Получаемый урон (космос), % (50..200) */
    int space_outgoing; /* Наносимый урон (космос), % (50..200) */
    int walk_incoming;  /* Получаемый урон (пеший),  % (50..200) */
    int walk_outgoing;  /* Наносимый урон (пеший),  % (50..200) */
} DifficultyConfig;

void difficulty_init(void);
void difficulty_get(DifficultyConfig *out);
void difficulty_set(const DifficultyConfig *cfg);
void difficulty_shutdown(void);

void WINAPI ParkanDifficultyGetConfig(int *space_in, int *space_out, int *walk_in, int *walk_out);
void WINAPI ParkanDifficultySetConfig(int space_in, int space_out, int walk_in, int walk_out);

#endif /* PARKAN_DIFFICULTY_H */
