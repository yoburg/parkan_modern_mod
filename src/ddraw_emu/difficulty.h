#ifndef PARKAN_DIFFICULTY_H
#define PARKAN_DIFFICULTY_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define DIFFICULTY_MIN_PCT     50
#define DIFFICULTY_MAX_PCT     200
#define DIFFICULTY_DEFAULT_PCT 100
#define DIFFICULTY_STEP_PCT    5

#define DIFFICULTY_PIRATE_MIN_PCT     50
#define DIFFICULTY_PIRATE_MAX_PCT     200
#define DIFFICULTY_PIRATE_DEFAULT_PCT 100
#define DIFFICULTY_PIRATE_STEP_PCT    5
#define DIFFICULTY_PIRATE_ARRIVAL_DEFAULT 1

#define DIFFICULTY_DROP_MIN_PCT     50
#define DIFFICULTY_DROP_MAX_PCT     500
#define DIFFICULTY_DROP_DEFAULT_PCT 100
#define DIFFICULTY_DROP_STEP_PCT    10

#define DIFFICULTY_MISSION_MIN_PCT     50
#define DIFFICULTY_MISSION_MAX_PCT     500
#define DIFFICULTY_MISSION_DEFAULT_PCT 100
#define DIFFICULTY_MISSION_STEP_PCT    10

typedef struct {
    int space_incoming; /* Получаемый урон (космос), % (50..200) */
    int space_outgoing; /* Наносимый урон (космос), % (50..200) */
    int walk_incoming;  /* Получаемый урон (пеший),  % (50..200) */
    int walk_outgoing;  /* Наносимый урон (пеший),  % (50..200) */
    int pirate_count;   /* Количество пиратов, % (50..200, шаг 5) */
    int pirate_arrival_enabled; /* Нападения пиратов при входе в систему */
    int resource_drop;  /* Выпадение ресурсов, % (50..500, шаг 10) */
    int mission_reward; /* Награды за миссии, % (50..500, шаг 10) */
} DifficultyConfig;

void difficulty_init(void);
void difficulty_get(DifficultyConfig *out);
void difficulty_set(const DifficultyConfig *cfg);
void difficulty_shutdown(void);
void difficulty_walk3d_on_level_init(void);

void WINAPI ParkanDifficultyGetConfig(int *space_in, int *space_out, int *walk_in, int *walk_out);
void WINAPI ParkanDifficultySetConfig(int space_in, int space_out, int walk_in, int walk_out);
int  WINAPI ParkanDifficultyGetPirateCount(void);
void WINAPI ParkanDifficultySetPirateCount(int pct);
int  WINAPI ParkanDifficultyGetResourceDrop(void);
void WINAPI ParkanDifficultySetResourceDrop(int pct);
int  WINAPI ParkanDifficultyGetMissionReward(void);
void WINAPI ParkanDifficultySetMissionReward(int pct);

#endif /* PARKAN_DIFFICULTY_H */
