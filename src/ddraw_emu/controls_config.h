#ifndef CONTROLS_CONFIG_H
#define CONTROLS_CONFIG_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Коды привязки ввода (0x0001..0x01FF — 9-битный скан-код клавиатуры AT) */
#define CTRL_BIND_NONE       0x0000u
#define CTRL_BIND_LMB        0x1001u /* ЛКМ */
#define CTRL_BIND_RMB        0x1002u /* ПКМ */
#define CTRL_BIND_MMB        0x1003u /* СКМ */
#define CTRL_BIND_WHEEL_UP   0x1004u /* Колесо вверх */
#define CTRL_BIND_WHEEL_DOWN 0x1005u /* Колесо вниз */
#define CTRL_BIND_WHEEL_BOTH 0x1006u /* Колесико мыши (вверх/вниз) */

#define CTRL_SENS_MIN_PCT     10
#define CTRL_SENS_MAX_PCT     200
#define CTRL_SENS_DEFAULT_PCT 100
#define CTRL_SENS_STEP_PCT    10

#define CTRL_WALK3D_FPS_MIN     25
#define CTRL_WALK3D_FPS_MAX     45
#define CTRL_WALK3D_FPS_DEFAULT 35
#define CTRL_WALK3D_FPS_STEP    1

#define CTRL_SPACE_FPS_MIN      15
#define CTRL_SPACE_FPS_MAX      30
#define CTRL_SPACE_FPS_DEFAULT  22
#define CTRL_SPACE_FPS_STEP     1

typedef enum {
    CTRL_PROFILE_CLASSIC = 0,
    CTRL_PROFILE_MODERN  = 1,
    CTRL_PROFILE_CUSTOM  = 2,
    CTRL_PROFILE_COUNT   = 3
} ControlProfile;

typedef enum {
    /* Секция 0: Полет (0..19) */
    SP_ACT_PITCH_DOWN = 0,
    SP_ACT_PITCH_UP,
    SP_ACT_YAW_LEFT,
    SP_ACT_YAW_RIGHT,
    SP_ACT_ROLL_CW,
    SP_ACT_ROLL_CCW,
    SP_ACT_ACCEL,
    SP_ACT_DECEL,
    SP_ACT_AFTERBURN,
    SP_ACT_FIRE_MAIN,
    SP_ACT_FIRE_MISSILE,
    SP_ACT_NEXT_MISSILE,
    SP_ACT_DROP_MINE,
    SP_ACT_LAUNCH_DRONE,
    SP_ACT_RECALL_DRONE,
    SP_ACT_AUTOPILOT,
    SP_ACT_REAR_VIEW,
    SP_ACT_TARGET_CENTER,
    SP_ACT_TARGET_NEXT,
    SP_ACT_DOCK,
    /* Секция 1: Информация (20..27) */
    SP_ACT_PANEL_SWAP,
    SP_ACT_MFD_COMM,
    SP_ACT_MFD_CARGO,
    SP_ACT_MFD_MAP,
    SP_ACT_MFD_PLANETS,
    SP_ACT_MFD_STATUS,
    SP_ACT_MFD_TARGET,
    SP_ACT_MFD_MAIN,
    SP_ACT_TOGGLE_HUD,
    /* Секция 2: Распределение энергии (29, Современное / Пользовательское) */
    SP_ACT_ENG_WHEEL,
    /* Секция 0 (Полет): Ручное управление мышью (30, Современное / Пользовательское) */
    SP_ACT_MANUAL_FLIGHT,
    SP_ACT_COUNT
} SpaceControlAction;

typedef enum {
    FP_ACT_FORWARD = 0,
    FP_ACT_BACKWARD,
    FP_ACT_LEFT,
    FP_ACT_RIGHT,
    FP_ACT_CROUCH,
    FP_ACT_CLIMB,
    FP_ACT_FIRE_PRIMARY,
    FP_ACT_FIRE_SECONDARY,
    FP_ACT_WEAPON_1,
    FP_ACT_WEAPON_2,
    FP_ACT_WEAPON_3,
    FP_ACT_WEAPON_WHEEL,
    FP_ACT_CROSSHAIR,
    FP_ACT_BINOCULARS,
    FP_ACT_HELMET_TOGGLE,
    FP_ACT_COUNT
} FirstPersonControlAction;

typedef struct {
    int      space_profile;
    uint16_t space_custom[SP_ACT_COUNT];
    int      fp_profile;
    uint16_t fp_custom[FP_ACT_COUNT];
    int      mouse_sens_fp;
    int      walk3d_fps;
    int      space_fps;
} ControlsConfig;

void     controls_config_init(void);
void     controls_config_get(ControlsConfig *out);
void     controls_config_set(const ControlsConfig *cfg);
int      controls_get_space_fps(void);
void     controls_apply_to_parkan(void);
void     controls_init_walk3d(void);
void     controls_apply_to_walk3d(void);

uint16_t controls_get_modern_default(int act);
uint16_t controls_get_fp_modern_default(int act);
void     controls_format_bind_name(uint16_t code, BOOL classic_shift_alias, char *out, size_t cap);

BOOL     controls_handle_wndproc_msg(HWND hwnd, UINT *pmsg, WPARAM *pwParam, LPARAM *plParam, LRESULT *out_res);
void     controls_on_focus_lost(HWND hwnd);
void     controls_apply_energy_mode(HWND hwnd, int mode_idx);
BOOL     controls_is_walk3d_mouselook_active(HWND hwnd);

#ifdef __cplusplus
}
#endif

#endif /* CONTROLS_CONFIG_H */
