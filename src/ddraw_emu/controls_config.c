/*
 * Конфигурация и переназначение управления для режима «Космос» («Паркан: Хроники Империи»).
 *
 * Поддерживает 3 профиля:
 *   0 — Классическое (оригинальные привязки CTRL_R.SET)
 *   1 — Современное (WASD + Q/E + Shift/Ctrl/Space + мышь/колесо, без ручного полёта)
 *   2 — Пользовательское (редактируемая копия Современного)
 *
 * Сохраняет настройки в секцию [Controls] файла setting.ini и патчит вызов
 * загрузчика CTRL_R.SET (0x00423C8F -> call 0x004087F0), а также маршрутизирует
 * клавиши/мышь/колесо в subclass_wndproc через controls_handle_wndproc_msg.
 */
#if !defined(_WIN32_WINNT) || (_WIN32_WINNT < 0x0501)
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "controls_config.h"
#include "controls_hints.h"
#include "cockpit_16x9.h"
#include "energy_wheel.h"
#include "game_ver.h"

extern BOOL settings_menu_is_active(void);
extern void frame_interp_on_config_changed(void);
extern void cursor_fix_set_game_pos(int gx, int gy);
extern BOOL cursor_fix_clip_game_rect(const RECT *lpRect);

#define PARKAN_ADDR_LOAD_CTRL_CALL PV(0x00423C8Fu)
#define PARKAN_ADDR_LOAD_CTRL_FN   PV(0x004087F0u)
#define PARKAN_ADDR_SPACE_INPUT    PV(0x00402400u)
#define PARKAN_ADDR_FIRE_MISSILE   PV(0x0042A3E0u)
#define PARKAN_ADDR_FIRE_MAIN      PV(0x0042A510u)
#define PARKAN_ADDR_DROP_MINE      PV(0x0042A7C0u)
#define PARKAN_ADDR_STOP_AUTOPILOT PV(0x00432D10u)
#define PARKAN_ADDR_TOGGLE_HUD      PV(0x00434BB0u)
#define PARKAN_ADDR_VRT_PUT_NGB     PV(0x00437F86u)
#define PARKAN_ADDR_FS_FORCE_MANUAL PV(0x00428124u)
#define PARKAN_ADDR_COCKPIT_RECTS   PV(0x00447030u)

#define G_GAME_MODE      (*(volatile DWORD *)PV(0x0044A7E8u))
#define G_SPACE_READY    (*(volatile DWORD *)PV(0x0044ABF4u))
#define G_DEAD_FLAG      (*(volatile BYTE  *)PV(0x004A6A90u))
#define G_PAUSE_MENU     (*(volatile DWORD *)PV(0x004AA548u))
#define G_DIALOG_FLAG    (*(volatile DWORD *)PV(0x00498238u))
#define G_FULLSCREEN_3D  (*(volatile DWORD *)PV(0x004AA484u))
#define G_MANUAL_FLIGHT  (*(volatile DWORD *)PV(0x004AA520u))
#define G_JOYSTICK_ON    (*(volatile DWORD *)PV(0x004A7A04u))
#define G_LMB_HELD       (*(volatile DWORD *)PV(0x004AA518u))
#define G_REAR_VIEW      (*(volatile DWORD *)PV(0x0049D9A4u))
#define G_MISSILE_TYPE   (*(volatile int   *)PV(0x00498184u))
#define G_AUTOPILOT_ON   (*(volatile BYTE  *)PV(0x0049E420u))
#define G_GAME_SPEED     (*(volatile DWORD *)PV(0x004A5D48u))
#define G_CENTER_X       (*(volatile int   *)PV(0x0049E5C8u))
#define G_CENTER_Y       (*(volatile int   *)PV(0x0049E5CCu))
#define G_MOUSE_X        (*(volatile int   *)PV(0x0049E028u))
#define G_MOUSE_Y        (*(volatile int   *)PV(0x0049E02Cu))
#define G_SAVED_MOUSE_X  (*(volatile int   *)PV(0x004AA524u))
#define G_SAVED_MOUSE_Y  (*(volatile int   *)PV(0x004AA528u))
#define G_CURSOR_MANUAL  (*(HCURSOR volatile *)PV(0x0049E01Cu))
#define G_CURSOR_NORMAL  (*(HCURSOR volatile *)PV(0x004A6B0Cu))
#define G_HUD_VRT1       (*(void *volatile *)PV(0x004AA4A8u))
#define G_HUD_VRT2       (*(void *volatile *)PV(0x004AA4ACu))
#define G_HUD_SPR_OFF1   (*(void *volatile *)PV(0x0049E13Cu))
#define G_HUD_SPR_OFF2   (*(void *volatile *)PV(0x0049E140u))
#define G_HUD_SPR_ON1    (*(void *volatile *)PV(0x0049E144u))
#define G_HUD_SPR_ON2    (*(void *volatile *)PV(0x0049E148u))
#define G_HOVER_TIMER    (*(volatile DWORD *)PV(0x004A78D8u))
#define G_SOUND_EVENT    (*(volatile DWORD *)PV(0x0044A810u))

typedef void (__cdecl   *FnLoadCtrlSet)(void);
typedef void (__cdecl   *FnParkanInput)(HWND hwnd, WPARAM wParam, LPARAM lParam);
typedef void (__cdecl   *FnFireMissile)(int side);
typedef void (__cdecl   *FnFireMain)(void);
typedef void (__cdecl   *FnDropMine)(void);
typedef void (__cdecl   *FnStopAutopilot)(DWORD speed);
typedef void (__cdecl   *FnToggleHud)(void);
typedef void (__stdcall *FnVrtPutNgb)(void *vrt, void *ngb);

#define CLASSIC_ENERGY_COUNT 9
#define SYNTH_KEY_BASE       0x01D0u
#define SYNTH_ENERGY_BASE    0x01F0u

#define WALK3D_RVA_LOAD_CFG_CALL   WR(0x000175CDu)
#define WALK3D_RVA_LOAD_CFG_FN     WR(0x00028930u)
#define WALK3D_RVA_FPS_CAP_PATCH   WR(0x000299CCu)
#define WALK3D_RVA_KEYDOWN_FN      WR(0x0002C5D0u)
#define WALK3D_RVA_KEYUP_FN        WR(0x0002CC70u)

#define WALK3D_RVA_SC_FORWARD      WR(0x0003B150u)
#define WALK3D_RVA_SC_BACKWARD     WR(0x0003B154u)
#define WALK3D_RVA_SC_RIGHT        WR(0x0003B158u)
#define WALK3D_RVA_SC_LEFT         WR(0x0003B15Cu)
#define WALK3D_RVA_SC_TURN_LEFT    WR(0x0003B160u)
#define WALK3D_RVA_SC_TURN_RIGHT   WR(0x0003B164u)
#define WALK3D_RVA_SC_LOOK_UP      WR(0x0003B168u)
#define WALK3D_RVA_SC_LOOK_DOWN    WR(0x0003B16Cu)
#define WALK3D_RVA_SC_FIRE_PRI     WR(0x0003B170u)
#define WALK3D_RVA_SC_FIRE_SEC     WR(0x0003B174u)
#define WALK3D_RVA_SC_CROUCH_A     WR(0x0003B178u)
#define WALK3D_RVA_SC_CROUCH_B     WR(0x0003B17Cu)
#define WALK3D_RVA_SC_CLIMB        WR(0x0003B180u)
#define WALK3D_RVA_SC_WEAPON_1     WR(0x0003B184u)
#define WALK3D_RVA_SC_WEAPON_2     WR(0x0003B188u)
#define WALK3D_RVA_SC_WEAPON_3     WR(0x0003B18Cu)
#define WALK3D_RVA_SC_CROSSHAIR    WR(0x0003B190u)
#define WALK3D_RVA_SC_HELMET_ON    WR(0x0003B194u)
#define WALK3D_RVA_SC_HELMET_OFF   WR(0x0003B198u)
#define WALK3D_RVA_SC_BINOCULARS   WR(0x0003B19Cu)

#define WALK3D_RVA_FPS_LIMIT       WR(0x0003B284u)
#define WALK3D_RVA_HELMET_MODE     WR(0x0003B2B4u)
#define WALK3D_RVA_SENS_X          WR(0x0003B35Cu)
#define WALK3D_RVA_SENS_Y          WR(0x0003B360u)
#define WALK3D_RVA_FRAME_MS        WR(0x0003B3C0u)
#define WALK3D_RVA_CUR_WEAPON      WR(0x0015ACD4u)
#define WALK3D_RVA_BINOC_ACTIVE    WR(0x001639E0u)
#define WALK3D_RVA_BINOC_OUT       WR(0x001639E4u)
#define WALK3D_RVA_MODAL_FLAG      WR(0x00163A54u)
#define WALK3D_RVA_PAUSE_FLAG      WR(0x00163A78u)
#define WALK3D_RVA_TERMINAL_ACTIVE WR(0x00163BC0u)
#define WALK3D_RVA_GAME_ACTIVE     WR(0x00163BC8u)
#define WALK3D_RVA_RAD_PER_PX      WR(0x000391D4u)
#define WALK3D_RVA_PREV_YAW        WR(0x0008C2C8u)
#define WALK3D_RVA_CENTER_X        WR(0x000F4108u)
#define WALK3D_RVA_CENTER_Y        WR(0x000F4134u)
#define WALK3D_RVA_COS_YAW         WR(0x0011F81Cu)
#define WALK3D_RVA_SIN_YAW         WR(0x0011F8F0u)
#define WALK3D_RVA_PITCH           WR(0x00155700u)
#define WALK3D_RVA_INVERT_Y        WR(0x001639A8u)
#define WALK3D_RVA_YAW             WR(0x00163AC4u)
#define WALK3D_RVA_LAST_MX         WR(0x00163AE4u)
#define WALK3D_RVA_LAST_MY         WR(0x00163AE8u)

#define WALK3D_SYNTH_BASE          0x0300u
#define WALK3D_SYNTH_HELMET_ON     0x0310u
#define WALK3D_SYNTH_HELMET_OFF    0x0311u

typedef void (__cdecl *FnWalk3dVoid)(void);
typedef int  (__cdecl *FnWalk3dKey)(DWORD sc);

static const uint16_t k_space_modern_defaults[SP_ACT_COUNT] = {
    0x011u,               /* SP_ACT_PITCH_DOWN:    W */
    0x01Fu,               /* SP_ACT_PITCH_UP:      S */
    0x01Eu,               /* SP_ACT_YAW_LEFT:      A */
    0x020u,               /* SP_ACT_YAW_RIGHT:     D */
    0x012u,               /* SP_ACT_ROLL_CW:       E */
    0x010u,               /* SP_ACT_ROLL_CCW:      Q */
    0x02Au,               /* SP_ACT_ACCEL:         Shift */
    0x01Du,               /* SP_ACT_DECEL:         Ctrl */
    0x039u,               /* SP_ACT_AFTERBURN:     Space */
    CTRL_BIND_LMB,        /* SP_ACT_FIRE_MAIN:     ЛКМ */
    CTRL_BIND_RMB,        /* SP_ACT_FIRE_MISSILE:  ПКМ */
    CTRL_BIND_WHEEL_UP,   /* SP_ACT_NEXT_MISSILE:  Колесо вверх */
    CTRL_BIND_WHEEL_DOWN, /* SP_ACT_DROP_MINE:     Колесо вниз */
    0x021u,               /* SP_ACT_LAUNCH_DRONE:  F */
    0x013u,               /* SP_ACT_RECALL_DRONE:  R */
    0x029u,               /* SP_ACT_AUTOPILOT:     ~ */
    0x03Au,               /* SP_ACT_REAR_VIEW:     CapsLock */
    CTRL_BIND_MMB,        /* SP_ACT_TARGET_CENTER: СКМ */
    0x02Eu,               /* SP_ACT_TARGET_NEXT:   C */
    0x01Cu,               /* SP_ACT_DOCK:          Enter */
    0x00Fu,               /* SP_ACT_PANEL_SWAP:    Tab */
    0x03Bu,               /* SP_ACT_MFD_COMM:      F1 */
    0x03Cu,               /* SP_ACT_MFD_CARGO:     F2 */
    0x03Du,               /* SP_ACT_MFD_MAP:       F3 */
    0x03Eu,               /* SP_ACT_MFD_PLANETS:   F4 */
    0x03Fu,               /* SP_ACT_MFD_STATUS:    F5 */
    0x040u,               /* SP_ACT_MFD_TARGET:    F6 */
    0x041u,               /* SP_ACT_MFD_MAIN:      F7 */
    0x02Du,               /* SP_ACT_TOGGLE_HUD:    X */
    0x038u,               /* SP_ACT_ENG_WHEEL:     Alt */
    0x02Fu                /* SP_ACT_MANUAL_FLIGHT: V */
};

static const uintptr_t k_parkan_addrs[28] = {
    0x004A7954u, /* SP_ACT_PITCH_DOWN */
    0x0049DBC0u, /* SP_ACT_PITCH_UP */
    0x004A6604u, /* SP_ACT_YAW_LEFT */
    0x0049E430u, /* SP_ACT_YAW_RIGHT */
    0x00469BA4u, /* SP_ACT_ROLL_CW */
    0x004AA444u, /* SP_ACT_ROLL_CCW */
    0x004A6A44u, /* SP_ACT_ACCEL */
    0x004A7928u, /* SP_ACT_DECEL */
    0x004AA404u, /* SP_ACT_AFTERBURN */
    0x004A7924u, /* SP_ACT_FIRE_MAIN */
    0x004A6118u, /* SP_ACT_FIRE_MISSILE */
    0x0049E43Cu, /* SP_ACT_NEXT_MISSILE */
    0x0049E384u, /* SP_ACT_DROP_MINE */
    0x004A6B04u, /* SP_ACT_LAUNCH_DRONE */
    0x004A63C4u, /* SP_ACT_RECALL_DRONE */
    0x004A6A40u, /* SP_ACT_AUTOPILOT */
    0x004A6B08u, /* SP_ACT_REAR_VIEW */
    0x0049DFF8u, /* SP_ACT_TARGET_CENTER */
    0x004A78E0u, /* SP_ACT_TARGET_NEXT */
    0x0049E008u, /* SP_ACT_DOCK */
    0x0049E310u, /* SP_ACT_PANEL_SWAP */
    0x004A5D58u, /* SP_ACT_MFD_COMM */
    0x004A5CD4u, /* SP_ACT_MFD_CARGO */
    0x0049E020u, /* SP_ACT_MFD_MAP */
    0x004AA1F4u, /* SP_ACT_MFD_PLANETS */
    0x0049E004u, /* SP_ACT_MFD_STATUS */
    0x004A6110u, /* SP_ACT_MFD_TARGET */
    0x004A6B00u  /* SP_ACT_MFD_MAIN */
};

static const DWORD k_classic_defaults[28] = {
    72u, 80u, 75u, 77u, 73u, 71u, 78u, 74u, 55u, 57u,
    28u, 17u, 54u, 82u, 83u, 30u, 14u, 29u, 44u, 309u,
    15u, 59u, 60u, 61u, 62u, 63u, 64u, 65u
};

static const uintptr_t k_classic_energy_addrs[CLASSIC_ENERGY_COUNT] = {
    0x004A5D14u, /* Защита (S) */
    0x00469B54u, /* Бой (B) */
    0x0049E5E8u, /* Оружие (G) */
    0x0049E14Cu, /* Полет (F) */
    0x0049E110u, /* Охота (H) */
    0x0049E5D4u, /* Двигатель (E) */
    0x00469B60u, /* Погоня (P) */
    0x004A5D18u, /* Радар (R) */
    0x004A6608u  /* Баланс (D) */
};

static const DWORD k_classic_energy_defaults[CLASSIC_ENERGY_COUNT] = {
    31u, 48u, 34u, 33u, 35u, 18u, 25u, 19u, 32u
};

static const char *const k_ini_key_names[SP_ACT_COUNT] = {
    "SpaceCustom_PitchDown",
    "SpaceCustom_PitchUp",
    "SpaceCustom_YawLeft",
    "SpaceCustom_YawRight",
    "SpaceCustom_RollCW",
    "SpaceCustom_RollCCW",
    "SpaceCustom_Accel",
    "SpaceCustom_Decel",
    "SpaceCustom_Afterburn",
    "SpaceCustom_FireMain",
    "SpaceCustom_FireMissile",
    "SpaceCustom_NextMissile",
    "SpaceCustom_DropMine",
    "SpaceCustom_LaunchDrone",
    "SpaceCustom_RecallDrone",
    "SpaceCustom_Autopilot",
    "SpaceCustom_RearView",
    "SpaceCustom_TargetCenter",
    "SpaceCustom_TargetNext",
    "SpaceCustom_Dock",
    "SpaceCustom_PanelSwap",
    "SpaceCustom_MfdComm",
    "SpaceCustom_MfdCargo",
    "SpaceCustom_MfdMap",
    "SpaceCustom_MfdPlanets",
    "SpaceCustom_MfdStatus",
    "SpaceCustom_MfdTarget",
    "SpaceCustom_MfdMain",
    "SpaceCustom_ToggleHud",
    "SpaceCustom_EngWheel",
    "SpaceCustom_ManualFlight"
};

static const uint16_t k_fp_modern_defaults[FP_ACT_COUNT] = {
    0x011u,               /* FP_ACT_FORWARD:        W */
    0x01Fu,               /* FP_ACT_BACKWARD:       S */
    0x01Eu,               /* FP_ACT_LEFT:           A */
    0x020u,               /* FP_ACT_RIGHT:          D */
    0x01Du,               /* FP_ACT_CROUCH:         Ctrl */
    0x039u,               /* FP_ACT_CLIMB:          Space */
    CTRL_BIND_LMB,        /* FP_ACT_FIRE_PRIMARY:   Левая кнопка мыши */
    CTRL_BIND_RMB,        /* FP_ACT_FIRE_SECONDARY: Правая кнопка мыши */
    0x002u,               /* FP_ACT_WEAPON_1:       1 */
    0x003u,               /* FP_ACT_WEAPON_2:       2 */
    0x004u,               /* FP_ACT_WEAPON_3:       3 */
    CTRL_BIND_WHEEL_BOTH, /* FP_ACT_WEAPON_WHEEL:   Колесико мыши */
    0x029u,               /* FP_ACT_CROSSHAIR:      ~ */
    0x021u,               /* FP_ACT_BINOCULARS:     F */
    0x00Fu                /* FP_ACT_HELMET_TOGGLE:  Tab */
};

static const char *const k_fp_ini_key_names[FP_ACT_COUNT] = {
    "FpCustom_Forward",
    "FpCustom_Backward",
    "FpCustom_Left",
    "FpCustom_Right",
    "FpCustom_Crouch",
    "FpCustom_Climb",
    "FpCustom_FirePrimary",
    "FpCustom_FireSecondary",
    "FpCustom_Weapon1",
    "FpCustom_Weapon2",
    "FpCustom_Weapon3",
    "FpCustom_WeaponWheel",
    "FpCustom_Crosshair",
    "FpCustom_Binoculars",
    "FpCustom_HelmetToggle"
};

#ifndef WM_XBUTTONDOWN
#define WM_XBUTTONDOWN   0x020Bu
#endif
#ifndef WM_XBUTTONUP
#define WM_XBUTTONUP     0x020Cu
#endif
#ifndef WM_XBUTTONDBLCLK
#define WM_XBUTTONDBLCLK 0x020Du
#endif

#define CTRL_EXTRA_MOUSE_COUNT 10
#define CTRL_MOUSE_BTN_COUNT   (3 + CTRL_EXTRA_MOUSE_COUNT) /* 0=LMB,1=RMB,2=MMB,3=Mouse4..12=Mouse13 */
#define CTRL_RAW_EXTRA_MASK    0x1FE0u                      /* биты 5..12 (Mouse6..Mouse13) */

static ControlsConfig g_cfg;
static BOOL           g_init            = FALSE;
static BOOL           g_hooked          = FALSE;
static BOOL           g_ctrl_set_loaded = FALSE;
static char           g_ini_path[MAX_PATH] = "setting.ini";
static DWORD          g_classic_scancodes[28];
static DWORD          g_classic_energy_scancodes[CLASSIC_ENERGY_COUNT];
static int            g_mouse_btn_active[CTRL_MOUSE_BTN_COUNT] = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1
};
static BOOL           g_manual_paused_by_wheel = FALSE;
static uint32_t       g_space_accel_mask = 0u; /* bit0=осн.кл., bit1=правый аналог, bit2..14=мышь */
static uint32_t       g_space_decel_mask = 0u;
static int            g_space_throttle_dir = 0; /* +1=ускорение, -1=замедление, 0=нет */
static DWORD          g_space_throttle_next_ms = 0u;

static uintptr_t      g_walk3d_base        = 0;
static BOOL           g_walk3d_cfg_loaded  = FALSE;
static float          g_walk3d_base_sens_x = 1.0f;
static float          g_walk3d_base_sens_y = 1.0f;
static int            g_fp_mouse_btn_active[CTRL_MOUSE_BTN_COUNT] = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1
};
static HWND           g_w3d_raw_hwnd         = NULL;
static BOOL           g_w3d_raw_registered   = FALSE;
static DWORD          g_w3d_abs_fallback_ms  = 0;

typedef struct {
    HANDLE   hDevice;
    uint32_t prev_extra_mask;
} RawExtraMouseDev;

#define RAW_EXTRA_MAX_DEVS 8
static RawExtraMouseDev g_raw_extra_devs[RAW_EXTRA_MAX_DEVS];
static uint32_t         g_raw_extra_seen_mask  = 0u;
static BOOL             g_extra_capture_armed  = FALSE;
static uint16_t         g_extra_capture_bind   = CTRL_BIND_NONE;

/* Минимальные объявления DirectInput8 (без зависимости от dinput8.lib/dxguid.lib) */
typedef struct {
    const GUID *pguid;
    DWORD       dwOfs;
    DWORD       dwType;
    DWORD       dwFlags;
} MiniDiObjFmt;

typedef struct {
    DWORD               dwSize;
    DWORD               dwObjSize;
    DWORD               dwFlags;
    DWORD               dwDataSize;
    DWORD               dwNumObjs;
    const MiniDiObjFmt *rgodf;
} MiniDiDataFmt;

typedef struct {
    LONG lX;
    LONG lY;
    LONG lZ;
    BYTE rgbButtons[16];
} MiniDiMouseState16;

typedef HRESULT (WINAPI *FnDirectInput8Create)(HINSTANCE, DWORD, const GUID *, void **, void *);

static HMODULE  g_di8_mod             = NULL;
static void    *g_di8_iface           = NULL;
static void    *g_di8_mouse           = NULL;
static HWND     g_di8_hwnd            = NULL;
static BOOL     g_di8_init_failed     = FALSE;
static uint32_t g_di8_prev_extra_mask = 0u;

static uint16_t mouse_btn_index_to_bind(int btn)
{
    if (btn == 0) return CTRL_BIND_LMB;
    if (btn == 1) return CTRL_BIND_RMB;
    if (btn == 2) return CTRL_BIND_MMB;
    if (btn >= 3 && btn < CTRL_MOUSE_BTN_COUNT)
        return (uint16_t)(CTRL_BIND_MOUSE4 + (btn - 3));
    return CTRL_BIND_NONE;
}

static int xbutton_wparam_to_btn(WPARAM wParam)
{
    WORD xb = HIWORD(wParam);
    for (int i = 0; i < CTRL_EXTRA_MOUSE_COUNT; ++i) {
        if (xb & (WORD)(1u << i))
            return 3 + i;
    }
    return -1;
}

uint16_t controls_extract_xbutton_bind(WPARAM wParam)
{
    int btn = xbutton_wparam_to_btn(wParam);
    return (btn >= 3) ? mouse_btn_index_to_bind(btn) : CTRL_BIND_NONE;
}

static const uint16_t k_f13_f24_scancodes[12] = {
    0x064u, 0x065u, 0x066u, 0x067u, 0x068u, 0x069u,
    0x06Au, 0x06Bu, 0x06Cu, 0x06Du, 0x06Eu, 0x076u
};

uint16_t controls_extract_key_scancode(WPARAM wParam, LPARAM lParam)
{
    if (wParam >= VK_F13 && wParam <= VK_F24)
        return k_f13_f24_scancodes[wParam - VK_F13];
    uint16_t sc = (uint16_t)(((DWORD)lParam >> 16) & 0x1FFu);
    if (sc != 0u)
        return sc;
    UINT mapped = MapVirtualKeyA((UINT)wParam, 0u);
    return (uint16_t)(mapped & 0x1FFu);
}

enum {
    W3D_MOVE_FWD   = 0,
    W3D_MOVE_BACK  = 1,
    W3D_MOVE_LEFT  = 2,
    W3D_MOVE_RIGHT = 3,
    W3D_MOVE_COUNT = 4
};
static BOOL           g_w3d_move_held[W3D_MOVE_COUNT] = { FALSE, FALSE, FALSE, FALSE };

static void walk3d_reset_move_held(void)
{
    for (int i = 0; i < W3D_MOVE_COUNT; ++i)
        g_w3d_move_held[i] = FALSE;
}

static void init_ini_path(void)
{
    char exe[MAX_PATH] = {0};
    if (GetModuleFileNameA(NULL, exe, MAX_PATH)) {
        char *slash = strrchr(exe, '\\');
        if (slash) {
            *(slash + 1) = '\0';
            _snprintf_s(g_ini_path, sizeof(g_ini_path), _TRUNCATE, "%ssetting.ini", exe);
        }
    }
}

static int clamp_sens_pct(int v)
{
    if (v < CTRL_SENS_MIN_PCT)
        return CTRL_SENS_MIN_PCT;
    if (v > CTRL_SENS_MAX_PCT)
        return CTRL_SENS_MAX_PCT;
    int off = v - CTRL_SENS_MIN_PCT;
    int st = (off + CTRL_SENS_STEP_PCT / 2) / CTRL_SENS_STEP_PCT;
    int max_st = (CTRL_SENS_MAX_PCT - CTRL_SENS_MIN_PCT) / CTRL_SENS_STEP_PCT;
    if (st > max_st)
        st = max_st;
    return CTRL_SENS_MIN_PCT + st * CTRL_SENS_STEP_PCT;
}

static int clamp_walk3d_fps(int v)
{
    if (v < CTRL_FPS_INI_MIN)
        return CTRL_FPS_INI_MIN;
    if (v > CTRL_FPS_INI_MAX)
        return CTRL_FPS_INI_MAX;
    return v;
}

static int clamp_space_fps(int v)
{
    if (v < CTRL_FPS_INI_MIN)
        return CTRL_FPS_INI_MIN;
    if (v > CTRL_FPS_INI_MAX)
        return CTRL_FPS_INI_MAX;
    return v;
}

static BOOL is_valid_bind(uint16_t code)
{
    if (code == CTRL_BIND_NONE)
        return TRUE;
    if (code >= 1u && code <= 0x01FFu)
        return TRUE;
    if (code >= CTRL_BIND_LMB && code <= CTRL_BIND_WHEEL_DOWN)
        return TRUE;
    if (code >= CTRL_BIND_MOUSE4 && code <= CTRL_BIND_MOUSE13)
        return TRUE;
    return FALSE;
}

static void normalize_config(ControlsConfig *cfg)
{
    if (cfg->space_profile < 0 || cfg->space_profile >= CTRL_PROFILE_COUNT)
        cfg->space_profile = CTRL_PROFILE_CLASSIC;
    for (int i = 0; i < SP_ACT_COUNT; ++i) {
        if (!is_valid_bind(cfg->space_custom[i]))
            cfg->space_custom[i] = k_space_modern_defaults[i];
    }
    if (cfg->fp_profile < 0 || cfg->fp_profile >= CTRL_PROFILE_COUNT)
        cfg->fp_profile = CTRL_PROFILE_CLASSIC;
    for (int i = 0; i < FP_ACT_COUNT; ++i) {
        if (i == FP_ACT_WEAPON_WHEEL) {
            if (cfg->fp_custom[i] != CTRL_BIND_WHEEL_BOTH && cfg->fp_custom[i] != CTRL_BIND_NONE)
                cfg->fp_custom[i] = k_fp_modern_defaults[i];
        } else if (!is_valid_bind(cfg->fp_custom[i])) {
            cfg->fp_custom[i] = k_fp_modern_defaults[i];
        }
    }
    cfg->mouse_sens_fp    = clamp_sens_pct(cfg->mouse_sens_fp);
    cfg->walk3d_fps       = clamp_walk3d_fps(cfg->walk3d_fps);
    cfg->space_fps        = clamp_space_fps(cfg->space_fps);
}

static void save_config_ini(const ControlsConfig *cfg)
{
    char buf[32];
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->space_profile);
    WritePrivateProfileStringA("Controls", "SpaceProfile", buf, g_ini_path);
    for (int i = 0; i < SP_ACT_COUNT; ++i) {
        _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%u", (unsigned)cfg->space_custom[i]);
        WritePrivateProfileStringA("Controls", k_ini_key_names[i], buf, g_ini_path);
    }
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->fp_profile);
    WritePrivateProfileStringA("Controls", "FirstPersonProfile", buf, g_ini_path);
    WritePrivateProfileStringA("Controls", "MouseSensSpace", NULL, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->mouse_sens_fp);
    WritePrivateProfileStringA("Controls", "MouseSensFirstPerson", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->walk3d_fps);
    WritePrivateProfileStringA("Controls", "FirstPersonFps", buf, g_ini_path);
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%d", cfg->space_fps);
    WritePrivateProfileStringA("Controls", "SpaceFps", buf, g_ini_path);
    for (int i = 0; i < FP_ACT_COUNT; ++i) {
        _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%u", (unsigned)cfg->fp_custom[i]);
        WritePrivateProfileStringA("Controls", k_fp_ini_key_names[i], buf, g_ini_path);
    }
}

static void __cdecl hook_load_ctrl_set(void)
{
    ((FnLoadCtrlSet)PARKAN_ADDR_LOAD_CTRL_FN)();

    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery((const void *)PV(0x004A7954u), &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT) {
        for (int i = 0; i < 28; ++i) {
            DWORD v = *(const volatile DWORD *)PV(k_parkan_addrs[i]);
            g_classic_scancodes[i] = v ? v : k_classic_defaults[i];
        }
        for (int i = 0; i < CLASSIC_ENERGY_COUNT; ++i) {
            DWORD v = *(const volatile DWORD *)PV(k_classic_energy_addrs[i]);
            g_classic_energy_scancodes[i] = v ? v : k_classic_energy_defaults[i];
        }
        g_ctrl_set_loaded = TRUE;
    }

    controls_apply_to_parkan();
}

static void install_load_ctrl_hook(void)
{
    if (g_hooked)
        return;

    BYTE *p_call = (BYTE *)PARKAN_ADDR_LOAD_CTRL_CALL;

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p_call, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (!game_verify_e8_call(p_call, PARKAN_ADDR_LOAD_CTRL_FN))
        return;

    DWORD old_prot = 0;
    if (VirtualProtect(p_call, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
        int32_t rel = (int32_t)((uintptr_t)hook_load_ctrl_set - ((uintptr_t)p_call + 5u));
        p_call[0] = 0xE8;
        memcpy(p_call + 1, &rel, sizeof(rel));
        VirtualProtect(p_call, 5, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p_call, 5);
        g_hooked = TRUE;
    }
}

static void patch_fs_force_manual(BOOL disable)
{
    if (game_is_first_edition())
        return;
    BYTE orig[10] = {
        0xC7, 0x05, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00
    };
    DWORD mf_va = (DWORD)PV(0x004AA520u);
    memcpy(orig + 2, &mf_va, sizeof(mf_va));
    static const BYTE nops[10] = {
        0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90
    };
    BYTE *p = (BYTE *)PARKAN_ADDR_FS_FORCE_MANUAL;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;

    const BYTE *want = disable ? nops : orig;
    const BYTE *other = disable ? orig : nops;
    if (memcmp(p, want, sizeof(orig)) == 0)
        return;
    if (memcmp(p, other, sizeof(orig)) != 0)
        return;

    DWORD old_prot = 0;
    if (VirtualProtect(p, sizeof(orig), PAGE_EXECUTE_READWRITE, &old_prot)) {
        memcpy(p, want, sizeof(orig));
        VirtualProtect(p, sizeof(orig), old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p, sizeof(orig));
    }
}

static void walk3d_unify_fps_cap(uintptr_t wbase);

void controls_config_init(void)
{
    if (!g_init) {
        g_init = TRUE;
        init_ini_path();

        for (int i = 0; i < 28; ++i)
            g_classic_scancodes[i] = k_classic_defaults[i];
        for (int i = 0; i < CLASSIC_ENERGY_COUNT; ++i)
            g_classic_energy_scancodes[i] = k_classic_energy_defaults[i];

        ControlsConfig loaded;
        loaded.space_profile = (int)GetPrivateProfileIntA("Controls", "SpaceProfile",
                                                          CTRL_PROFILE_CLASSIC, g_ini_path);
        for (int i = 0; i < SP_ACT_COUNT; ++i) {
            UINT def_v = (UINT)k_space_modern_defaults[i];
            UINT v = GetPrivateProfileIntA("Controls", k_ini_key_names[i], (INT)def_v, g_ini_path);
            loaded.space_custom[i] = (uint16_t)v;
        }
        loaded.fp_profile = (int)GetPrivateProfileIntA("Controls", "FirstPersonProfile",
                                                       CTRL_PROFILE_CLASSIC, g_ini_path);
        loaded.mouse_sens_fp    = (int)GetPrivateProfileIntA("Controls", "MouseSensFirstPerson",
                                                             CTRL_SENS_DEFAULT_PCT, g_ini_path);
        loaded.walk3d_fps       = (int)GetPrivateProfileIntA("Controls", "FirstPersonFps",
                                                             CTRL_WALK3D_FPS_DEFAULT, g_ini_path);
        loaded.space_fps        = (int)GetPrivateProfileIntA("Controls", "SpaceFps",
                                                             CTRL_SPACE_FPS_DEFAULT, g_ini_path);
        for (int i = 0; i < FP_ACT_COUNT; ++i) {
            UINT def_v = (UINT)k_fp_modern_defaults[i];
            UINT v = GetPrivateProfileIntA("Controls", k_fp_ini_key_names[i], (INT)def_v, g_ini_path);
            loaded.fp_custom[i] = (uint16_t)v;
        }
        normalize_config(&loaded);
        g_cfg = loaded;
    }

    install_load_ctrl_hook();
    controls_hints_init_parkan();
    patch_fs_force_manual(g_cfg.space_profile != CTRL_PROFILE_CLASSIC);

    if (!game_is_first_edition()) {
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery((const void *)PV(0x004A7A04u), &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT)
            G_JOYSTICK_ON = 0u;
    }

    {
        HMODULE h_walk = GetModuleHandleA("walk3d.dll");
        if (!h_walk)
            h_walk = GetModuleHandleA("WALK3D.DLL");
        if (h_walk)
            walk3d_unify_fps_cap((uintptr_t)h_walk);
    }
}

void controls_config_get(ControlsConfig *out)
{
    if (!g_init)
        controls_config_init();
    if (out)
        *out = g_cfg;
}

int controls_get_space_fps(void)
{
    if (!g_init)
        controls_config_init();
    return clamp_space_fps(g_cfg.space_fps);
}

int controls_get_walk3d_fps(void)
{
    if (!g_init)
        controls_config_init();
    return clamp_walk3d_fps(g_cfg.walk3d_fps);
}

void controls_config_set(const ControlsConfig *cfg)
{
    if (!cfg)
        return;
    if (!g_init)
        controls_config_init();

    ControlsConfig next = *cfg;
    normalize_config(&next);
    BOOL speed_changed = (g_cfg.space_fps != next.space_fps || g_cfg.walk3d_fps != next.walk3d_fps);
    g_cfg = next;
    save_config_ini(&next);
    controls_apply_to_parkan();
    controls_apply_to_walk3d();
    if (speed_changed)
        frame_interp_on_config_changed();
}

void controls_apply_to_parkan(void)
{
    if (!g_init)
        controls_config_init();

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((const void *)PV(0x004A7954u), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;

    /* Сбрасываем удержанные состояния управления при смене профиля */
    *(volatile DWORD *)PV(0x004AA4B0u) = 0;
    *(volatile DWORD *)PV(0x004AA4DCu) = 0;
    *(volatile DWORD *)PV(0x004AA4F4u) = 0;
    *(volatile DWORD *)PV(0x004A6558u) = 0;
    *(volatile DWORD *)PV(0x004AA448u) = 0;
    *(volatile DWORD *)PV(0x004AA44Cu) = 0;
    if (!game_is_first_edition())
        *(volatile DWORD *)PV(0x004AA4D8u) = 0;
    for (int b = 0; b < CTRL_MOUSE_BTN_COUNT; ++b)
        g_mouse_btn_active[b] = -1;
    g_manual_paused_by_wheel = FALSE;
    g_space_accel_mask = 0u;
    g_space_decel_mask = 0u;
    g_space_throttle_dir = 0;
    g_space_throttle_next_ms = 0u;
    energy_wheel_cancel();
    if (!game_is_first_edition())
        G_JOYSTICK_ON = 0u;
    patch_fs_force_manual(g_cfg.space_profile != CTRL_PROFILE_CLASSIC);

    if (g_cfg.space_profile == CTRL_PROFILE_CLASSIC) {
        for (int i = 0; i < 28; ++i)
            *(volatile DWORD *)PV(k_parkan_addrs[i]) = g_classic_scancodes[i];
        for (int i = 0; i < CLASSIC_ENERGY_COUNT; ++i)
            *(volatile DWORD *)PV(k_classic_energy_addrs[i]) = g_classic_energy_scancodes[i];
        controls_hints_refresh();
        return;
    }

    if (G_MANUAL_FLIGHT != 0) {
        G_MANUAL_FLIGHT = 0;
        cursor_fix_clip_game_rect(NULL);
        if (G_CURSOR_NORMAL)
            SetCursor(G_CURSOR_NORMAL);
    }

    const uint16_t *binds = (g_cfg.space_profile == CTRL_PROFILE_MODERN)
                            ? k_space_modern_defaults
                            : g_cfg.space_custom;

    for (int i = 0; i < 28; ++i) {
        uint16_t b = binds[i];
        if (b >= 1u && b <= 0x01FFu)
            *(volatile DWORD *)PV(k_parkan_addrs[i]) = (DWORD)b;
        else
            *(volatile DWORD *)PV(k_parkan_addrs[i]) = SYNTH_KEY_BASE + (DWORD)i;
    }
    for (int i = 0; i < CLASSIC_ENERGY_COUNT; ++i)
        *(volatile DWORD *)PV(k_classic_energy_addrs[i]) = SYNTH_ENERGY_BASE + (DWORD)i;

    controls_hints_refresh();
}

uint16_t controls_get_modern_default(int act)
{
    if (act < 0 || act >= SP_ACT_COUNT)
        return CTRL_BIND_NONE;
    return k_space_modern_defaults[act];
}

uint16_t controls_get_fp_modern_default(int act)
{
    if (act < 0 || act >= FP_ACT_COUNT)
        return CTRL_BIND_NONE;
    return k_fp_modern_defaults[act];
}

static DWORD fp_bind_to_walk3d_slot(uint16_t bind, int act_idx)
{
    if (bind >= 1u && bind <= 0x01FFu)
        return (DWORD)bind;
    if (bind == CTRL_BIND_LMB)
        return 0x201u;
    if (bind == CTRL_BIND_RMB)
        return 0x204u;
    return WALK3D_SYNTH_BASE + (DWORD)act_idx;
}

static void walk3d_apply_fps_cap(uintptr_t wbase, int fps)
{
    int clamped = clamp_walk3d_fps(fps);
    MEMORY_BASIC_INFORMATION mbi_fps, mbi_ms;
    if (VirtualQuery((const void *)(wbase + WALK3D_RVA_FPS_LIMIT), &mbi_fps, sizeof(mbi_fps)) &&
        mbi_fps.State == MEM_COMMIT &&
        VirtualQuery((const void *)(wbase + WALK3D_RVA_FRAME_MS), &mbi_ms, sizeof(mbi_ms)) &&
        mbi_ms.State == MEM_COMMIT) {
        volatile DWORD *p_fps = (volatile DWORD *)(wbase + WALK3D_RVA_FPS_LIMIT);
        volatile DWORD *p_ms  = (volatile DWORD *)(wbase + WALK3D_RVA_FRAME_MS);
        if (*p_fps != 0u) {
            *p_fps = (DWORD)clamped;
            *p_ms  = 1000u / (DWORD)clamped; /* соответствует fdivr 1000.0 / fps + _ftol в WALK3D */
        }
    }
}

void controls_apply_to_walk3d(void)
{
    if (!g_init)
        controls_config_init();
    if (!g_walk3d_base)
        return;

    HMODULE h_walk = GetModuleHandleA("walk3d.dll");
    if (!h_walk)
        h_walk = GetModuleHandleA("WALK3D.DLL");
    if ((uintptr_t)h_walk != g_walk3d_base)
        return;

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((const void *)(g_walk3d_base + WALK3D_RVA_SC_FORWARD), &mbi, sizeof(mbi)) ||
        mbi.State != MEM_COMMIT)
        return;

    walk3d_apply_fps_cap(g_walk3d_base, g_cfg.walk3d_fps);

    if (g_walk3d_cfg_loaded) {
        float scale = (float)g_cfg.mouse_sens_fp / 100.0f;
        *(volatile float *)(g_walk3d_base + WALK3D_RVA_SENS_X) = g_walk3d_base_sens_x * scale;
        *(volatile float *)(g_walk3d_base + WALK3D_RVA_SENS_Y) = g_walk3d_base_sens_y * scale;
    }

    /* Сбрасываем удержанные состояния управления WALK3D при смене профиля */
    *(volatile DWORD *)(g_walk3d_base + WR(0x163B40u)) = 0;
    *(volatile BYTE  *)(g_walk3d_base + WR(0x163B4Cu)) = 0;
    *(volatile BYTE  *)(g_walk3d_base + WR(0x163B50u)) = 0;
    *(volatile BYTE  *)(g_walk3d_base + WR(0x163B54u)) = 0;
    *(volatile BYTE  *)(g_walk3d_base + WR(0x163B58u)) = 0;
    *(volatile BYTE  *)(g_walk3d_base + WR(0x163B7Cu)) = 0;
    *(volatile BYTE  *)(g_walk3d_base + WR(0x163B80u)) = 0;
    *(volatile BYTE  *)(g_walk3d_base + WR(0x163B9Cu)) = 0;
    for (int b = 0; b < CTRL_MOUSE_BTN_COUNT; ++b)
        g_fp_mouse_btn_active[b] = -1;
    walk3d_reset_move_held();

    /* Всегда убираем старые бинды поворота/наклона головы клавишами */
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_TURN_LEFT)  = 0xFFFFFFFFu;
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_TURN_RIGHT) = 0xFFFFFFFFu;
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_LOOK_UP)    = 0xFFFFFFFFu;
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_LOOK_DOWN)  = 0xFFFFFFFFu;

    if (g_cfg.fp_profile == CTRL_PROFILE_CLASSIC) {
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_FORWARD)    = 0x0148u;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_BACKWARD)   = 0x0150u;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_RIGHT)      = 0x014Du;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_LEFT)       = 0x014Bu;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_FIRE_PRI)   = 0x0201u;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_FIRE_SEC)   = 0x0204u;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_CROUCH_A)   = 0x011Du;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_CROUCH_B)   = 0x011Du;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_CLIMB)      = 0x0052u;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_WEAPON_1)   = 0x0002u;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_WEAPON_2)   = 0x0003u;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_WEAPON_3)   = 0x0004u;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_CROSSHAIR)  = 0x0005u;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_HELMET_ON)  = 0x004Au;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_HELMET_OFF) = 0x004Eu;
        *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_BINOCULARS) = 0x0036u;
        return;
    }

    const uint16_t *binds = (g_cfg.fp_profile == CTRL_PROFILE_MODERN)
                            ? k_fp_modern_defaults
                            : g_cfg.fp_custom;

    DWORD crouch_sc = fp_bind_to_walk3d_slot(binds[FP_ACT_CROUCH], FP_ACT_CROUCH);
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_FORWARD)    = fp_bind_to_walk3d_slot(binds[FP_ACT_FORWARD],        FP_ACT_FORWARD);
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_BACKWARD)   = fp_bind_to_walk3d_slot(binds[FP_ACT_BACKWARD],       FP_ACT_BACKWARD);
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_LEFT)       = fp_bind_to_walk3d_slot(binds[FP_ACT_LEFT],           FP_ACT_LEFT);
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_RIGHT)      = fp_bind_to_walk3d_slot(binds[FP_ACT_RIGHT],          FP_ACT_RIGHT);
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_CROUCH_A)   = crouch_sc;
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_CROUCH_B)   = crouch_sc;
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_CLIMB)      = fp_bind_to_walk3d_slot(binds[FP_ACT_CLIMB],          FP_ACT_CLIMB);
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_FIRE_PRI)   = fp_bind_to_walk3d_slot(binds[FP_ACT_FIRE_PRIMARY],   FP_ACT_FIRE_PRIMARY);
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_FIRE_SEC)   = fp_bind_to_walk3d_slot(binds[FP_ACT_FIRE_SECONDARY], FP_ACT_FIRE_SECONDARY);
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_WEAPON_1)   = fp_bind_to_walk3d_slot(binds[FP_ACT_WEAPON_1],       FP_ACT_WEAPON_1);
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_WEAPON_2)   = fp_bind_to_walk3d_slot(binds[FP_ACT_WEAPON_2],       FP_ACT_WEAPON_2);
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_WEAPON_3)   = fp_bind_to_walk3d_slot(binds[FP_ACT_WEAPON_3],       FP_ACT_WEAPON_3);
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_CROSSHAIR)  = fp_bind_to_walk3d_slot(binds[FP_ACT_CROSSHAIR],      FP_ACT_CROSSHAIR);
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_BINOCULARS) = fp_bind_to_walk3d_slot(binds[FP_ACT_BINOCULARS],     FP_ACT_BINOCULARS);
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_HELMET_ON)  = WALK3D_SYNTH_HELMET_ON;
    *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_HELMET_OFF) = WALK3D_SYNTH_HELMET_OFF;

    if (!settings_menu_is_active()) {
        volatile DWORD *p_pause = (volatile DWORD *)(g_walk3d_base + WALK3D_RVA_PAUSE_FLAG);
        if (*p_pause != 0u)
            *p_pause = 0u;
    }
}

static void walk3d_unify_fps_cap(uintptr_t wbase)
{
    /*
     * В WALK3D.DLL из GOG/Steam (2005) байт +0x299D2 пропатчен с 7E (jle) на EB (jmp),
     * из-за чего пропускается расчёт frame_ms = 1000 / max_fps и остаётся статическое
     * значение 40 мс (~25 FPS) вместо оригинальных 28 мс (~35 FPS, WALKER.CFG 25=35).
     * Восстанавливаем исходный jle по точной сигнатуре.
     */
    BYTE *p = (BYTE *)(wbase + WALK3D_RVA_FPS_CAP_PATCH);
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if ((uintptr_t)p + 14u > (uintptr_t)mbi.BaseAddress + mbi.RegionSize)
        return;

    DWORD expected_addr = (DWORD)(wbase + WALK3D_RVA_FPS_LIMIT);
    if (p[0] == 0x39u && p[1] == 0x2Du &&
        *(const DWORD *)(p + 2) == expected_addr &&
        p[6] == 0xEBu && p[7] == 0x16u &&
        p[8] == 0xDBu && p[9] == 0x05u &&
        *(const DWORD *)(p + 10) == expected_addr) {
        DWORD old_prot = 0;
        if (VirtualProtect(p + 6, 1, PAGE_EXECUTE_READWRITE, &old_prot)) {
            p[6] = 0x7Eu; /* jmp -> jle */
            VirtualProtect(p + 6, 1, old_prot, &old_prot);
            FlushInstructionCache(GetCurrentProcess(), p + 6, 1);
        }
    }
}

static void __cdecl hook_walk3d_load_cfg(void)
{
    if (!g_walk3d_base)
        return;

    ((FnWalk3dVoid)(g_walk3d_base + WALK3D_RVA_LOAD_CFG_FN))();

    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery((const void *)(g_walk3d_base + WALK3D_RVA_SENS_X), &mbi, sizeof(mbi)) &&
        mbi.State == MEM_COMMIT) {
        g_walk3d_base_sens_x = *(const volatile float *)(g_walk3d_base + WALK3D_RVA_SENS_X);
        g_walk3d_base_sens_y = *(const volatile float *)(g_walk3d_base + WALK3D_RVA_SENS_Y);
        g_walk3d_cfg_loaded = TRUE;
    }

    controls_apply_to_walk3d();
}

void controls_init_walk3d(void)
{
    HMODULE h_walk = GetModuleHandleA("walk3d.dll");
    if (!h_walk)
        h_walk = GetModuleHandleA("WALK3D.DLL");
    if (!h_walk)
        return;

    uintptr_t wbase = (uintptr_t)h_walk;
    walk3d_reset_move_held();
    if (wbase != g_walk3d_base) {
        g_walk3d_base = wbase;
        g_walk3d_cfg_loaded = FALSE;
    }

    walk3d_unify_fps_cap(wbase);

    BYTE *p_call = (BYTE *)(wbase + WALK3D_RVA_LOAD_CFG_CALL);

    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery(p_call, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT) {
        int32_t want_rel = (int32_t)((uintptr_t)hook_walk3d_load_cfg - ((uintptr_t)p_call + 5u));
        BOOL already_ours = (p_call[0] == 0xE8 && memcmp(p_call + 1, &want_rel, sizeof(want_rel)) == 0);
        if (!already_ours && game_verify_e8_call(p_call, wbase + WALK3D_RVA_LOAD_CFG_FN)) {
            DWORD old_prot = 0;
            if (VirtualProtect(p_call, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
                p_call[0] = 0xE8;
                memcpy(p_call + 1, &want_rel, sizeof(want_rel));
                VirtualProtect(p_call, 5, old_prot, &old_prot);
                FlushInstructionCache(GetCurrentProcess(), p_call, 5);
            }
        }
    }

    if (g_walk3d_cfg_loaded)
        controls_apply_to_walk3d();
}

typedef struct {
    uint16_t    code;
    const char *name;
} KeyNameEntry;

static const KeyNameEntry k_key_names[] = {
    { CTRL_BIND_NONE,       "-" },
    { CTRL_BIND_LMB,        "\xCB\xCA\xCC" },                                   /* ЛКМ */
    { CTRL_BIND_RMB,        "\xCF\xCA\xCC" },                                   /* ПКМ */
    { CTRL_BIND_MMB,        "\xD1\xCA\xCC" },                                   /* СКМ */
    { CTRL_BIND_WHEEL_UP,   "\xCA\xEE\xEB\xE5\xF1\xEE \xE2\xE2\xE5\xF0\xF5" }, /* Колесо вверх */
    { CTRL_BIND_WHEEL_DOWN, "\xCA\xEE\xEB\xE5\xF1\xEE \xE2\xED\xE8\xE7" },     /* Колесо вниз */
    { CTRL_BIND_WHEEL_BOTH, "\xCA\xEE\xEB\xE5\xF1\xE8\xEA\xEE \xEC\xFB\xF8\xE8" }, /* Колесико мыши */
    { 0x001u, "Esc" },
    { 0x002u, "1" }, { 0x003u, "2" }, { 0x004u, "3" }, { 0x005u, "4" }, { 0x006u, "5" },
    { 0x007u, "6" }, { 0x008u, "7" }, { 0x009u, "8" }, { 0x00Au, "9" }, { 0x00Bu, "0" },
    { 0x00Cu, "-" }, { 0x00Du, "=" },
    { 0x00Eu, "Backspace" },
    { 0x00Fu, "Tab" },
    { 0x010u, "Q" }, { 0x011u, "W" }, { 0x012u, "E" }, { 0x013u, "R" }, { 0x014u, "T" },
    { 0x015u, "Y" }, { 0x016u, "U" }, { 0x017u, "I" }, { 0x018u, "O" }, { 0x019u, "P" },
    { 0x01Au, "[" }, { 0x01Bu, "]" },
    { 0x01Cu, "Enter" },
    { 0x01Du, "Ctrl" },
    { 0x01Eu, "A" }, { 0x01Fu, "S" }, { 0x020u, "D" }, { 0x021u, "F" }, { 0x022u, "G" },
    { 0x023u, "H" }, { 0x024u, "J" }, { 0x025u, "K" }, { 0x026u, "L" }, { 0x027u, ";" },
    { 0x028u, "'" }, { 0x029u, "~" },
    { 0x02Au, "Shift" },
    { 0x02Bu, "\\" },
    { 0x02Cu, "Z" }, { 0x02Du, "X" }, { 0x02Eu, "C" }, { 0x02Fu, "V" }, { 0x030u, "B" },
    { 0x031u, "N" }, { 0x032u, "M" }, { 0x033u, "," }, { 0x034u, "." }, { 0x035u, "/" },
    { 0x036u, "RShift" },
    { 0x037u, "Num*" },
    { 0x038u, "Alt" },
    { 0x039u, "Space" },
    { 0x03Au, "CapsLock" },
    { 0x03Bu, "F1" }, { 0x03Cu, "F2" }, { 0x03Du, "F3" }, { 0x03Eu, "F4" },
    { 0x03Fu, "F5" }, { 0x040u, "F6" }, { 0x041u, "F7" }, { 0x042u, "F8" },
    { 0x043u, "F9" }, { 0x044u, "F10" },
    { 0x045u, "Pause" },
    { 0x046u, "ScrollLock" },
    { 0x047u, "Num7" }, { 0x048u, "Num8" }, { 0x049u, "Num9" }, { 0x04Au, "Num-" },
    { 0x04Bu, "Num4" }, { 0x04Cu, "Num5" }, { 0x04Du, "Num6" }, { 0x04Eu, "Num+" },
    { 0x04Fu, "Num1" }, { 0x050u, "Num2" }, { 0x051u, "Num3" },
    { 0x052u, "Num0" }, { 0x053u, "Num." },
    { 0x057u, "F11" }, { 0x058u, "F12" },
    { 0x064u, "F13" }, { 0x065u, "F14" }, { 0x066u, "F15" }, { 0x067u, "F16" },
    { 0x068u, "F17" }, { 0x069u, "F18" }, { 0x06Au, "F19" }, { 0x06Bu, "F20" },
    { 0x06Cu, "F21" }, { 0x06Du, "F22" }, { 0x06Eu, "F23" }, { 0x076u, "F24" },
    { 0x11Cu, "NumEnter" },
    { 0x11Du, "RCtrl" },
    { 0x135u, "Num/" },
    { 0x138u, "RAlt" },
    { 0x145u, "NumLock" },
    { 0x147u, "Home" }, { 0x148u, "Up" }, { 0x149u, "PgUp" },
    { 0x14Bu, "Left" }, { 0x14Du, "Right" },
    { 0x14Fu, "End" }, { 0x150u, "Down" }, { 0x151u, "PgDn" },
    { 0x152u, "Insert" }, { 0x153u, "Delete" }
};

void controls_format_bind_name(uint16_t code, BOOL classic_shift_alias, char *out, size_t cap)
{
    if (!out || cap == 0)
        return;

    if (classic_shift_alias && code == 0x036u) {
        lstrcpynA(out, "Shift", (int)cap);
        return;
    }

    switch (code) {
    case CTRL_BIND_LMB:
        lstrcpynA(out, LSTR("\xCB\xCA\xCC", "LMB"), (int)cap);
        return;
    case CTRL_BIND_RMB:
        lstrcpynA(out, LSTR("\xCF\xCA\xCC", "RMB"), (int)cap);
        return;
    case CTRL_BIND_MMB:
        lstrcpynA(out, LSTR("\xD1\xCA\xCC", "MMB"), (int)cap);
        return;
    case CTRL_BIND_WHEEL_UP:
        lstrcpynA(out, LSTR("\xCA\xEE\xEB\xE5\xF1\xEE \xE2\xE2\xE5\xF0\xF5", "Wheel Up"), (int)cap);
        return;
    case CTRL_BIND_WHEEL_DOWN:
        lstrcpynA(out, LSTR("\xCA\xEE\xEB\xE5\xF1\xEE \xE2\xED\xE8\xE7", "Wheel Down"), (int)cap);
        return;
    case CTRL_BIND_WHEEL_BOTH:
        lstrcpynA(out, LSTR("\xCA\xEE\xEB\xE5\xF1\xE8\xEA\xEE \xEC\xFB\xF8\xE8", "Mouse Wheel"), (int)cap);
        return;
    default:
        break;
    }

    if (code >= CTRL_BIND_MOUSE4 && code <= CTRL_BIND_MOUSE13) {
        _snprintf_s(out, cap, _TRUNCATE, "Mouse%u", (unsigned)(4u + (code - CTRL_BIND_MOUSE4)));
        return;
    }

    int count = (int)(sizeof(k_key_names) / sizeof(k_key_names[0]));
    for (int i = 0; i < count; ++i) {
        if (k_key_names[i].code == code) {
            lstrcpynA(out, k_key_names[i].name, (int)cap);
            return;
        }
    }

    _snprintf_s(out, cap, _TRUNCATE, "Key %03X", (unsigned)code);
}

static BOOL is_space_gameplay_active(void)
{
    if (settings_menu_is_active())
        return FALSE;
    if (G_GAME_MODE != 1u || G_PAUSE_MENU != 0u || G_DEAD_FLAG != 0u || G_DIALOG_FLAG != 0u)
        return FALSE;
    return TRUE;
}

static const uint16_t *active_space_binds(void)
{
    return (g_cfg.space_profile == CTRL_PROFILE_MODERN)
           ? k_space_modern_defaults
           : g_cfg.space_custom;
}

static int find_action_for_bind(uint16_t bind)
{
    if (bind == CTRL_BIND_NONE)
        return -1;
    const uint16_t *binds = active_space_binds();
    for (int i = 0; i < SP_ACT_COUNT; ++i) {
        if (binds[i] == bind)
            return i;
    }
    return -1;
}

static int hit_test_cockpit_zone(int gx, int gy)
{
    const RECT *rects = (const RECT *)PARKAN_ADDR_COCKPIT_RECTS;
    for (int i = 0; rects[i].left >= 0; ++i) {
        if (gx >= rects[i].left && gx <= rects[i].right &&
            gy >= rects[i].top  && gy <= rects[i].bottom)
            return i;
    }
    return -1;
}

static BOOL is_keyup_triggered_action(int act)
{
    switch (act) {
    case SP_ACT_NEXT_MISSILE:
    case SP_ACT_LAUNCH_DRONE:
    case SP_ACT_RECALL_DRONE:
    case SP_ACT_AUTOPILOT:
    case SP_ACT_REAR_VIEW:
    case SP_ACT_TARGET_CENTER:
    case SP_ACT_TARGET_NEXT:
    case SP_ACT_PANEL_SWAP:
        return TRUE;
    default:
        return (act >= SP_ACT_MFD_COMM && act <= SP_ACT_MFD_MAIN);
    }
}

static void dispatch_space_action(HWND hwnd, int act, BOOL is_up, BOOL is_impulse)
{
    if (act < 0 || act >= 28)
        return;

    DWORD sc = *(const volatile DWORD *)PV(k_parkan_addrs[act]);
    FnParkanInput fn_in = (FnParkanInput)PARKAN_ADDR_SPACE_INPUT;

    if (act == SP_ACT_TARGET_CENTER) {
        if (is_up && !is_impulse)
            return;
        DWORD old_lmb = G_LMB_HELD;
        G_LMB_HELD = 0;
        fn_in(hwnd, 0, (LPARAM)((sc << 16) | 0x80000000u));
        G_LMB_HELD = old_lmb;
        return;
    }

    if (is_impulse) {
        if (act == SP_ACT_DROP_MINE) {
            ((FnDropMine)PARKAN_ADDR_DROP_MINE)();
            return;
        }
        if (act == SP_ACT_FIRE_MISSILE) {
            if (G_REAR_VIEW == 0u)
                ((FnFireMissile)PARKAN_ADDR_FIRE_MISSILE)(G_MISSILE_TYPE);
            return;
        }
        if (act == SP_ACT_FIRE_MAIN) {
            if (G_REAR_VIEW == 0u)
                ((FnFireMain)PARKAN_ADDR_FIRE_MAIN)();
            return;
        }
        if (is_keyup_triggered_action(act)) {
            fn_in(hwnd, 0, (LPARAM)((sc << 16) | 0x80000000u));
            return;
        }
        fn_in(hwnd, 0, (LPARAM)(sc << 16));
        fn_in(hwnd, 0, (LPARAM)((sc << 16) | 0x80000000u));
        return;
    }

    if (is_keyup_triggered_action(act)) {
        if (!is_up)
            fn_in(hwnd, 0, (LPARAM)((sc << 16) | 0x80000000u));
        return;
    }

    LPARAM lp = (LPARAM)((sc << 16) | (is_up ? 0x80000000u : 0u));
    fn_in(hwnd, 0, lp);
}

static void get_win_key_repeat_timing(DWORD *out_delay_ms, DWORD *out_period_ms)
{
    DWORD delay_idx = 1u;  /* 500 ms по умолчанию в Windows */
    DWORD speed_idx = 31u; /* ~30 Гц (~33 ms) по умолчанию в Windows */
    SystemParametersInfoA(SPI_GETKEYBOARDDELAY, 0, &delay_idx, 0);
    SystemParametersInfoA(SPI_GETKEYBOARDSPEED, 0, &speed_idx, 0);
    if (delay_idx > 3u)
        delay_idx = 3u;
    if (speed_idx > 31u)
        speed_idx = 31u;

    if (out_delay_ms)
        *out_delay_ms = (delay_idx + 1u) * 250u;
    if (out_period_ms) {
        double hz = 2.5 + ((double)speed_idx * 27.5) / 31.0;
        DWORD period = (DWORD)(1000.0 / hz + 0.5);
        if (period < 15u)
            period = 15u;
        *out_period_ms = period;
    }
}

static void space_throttle_reset(HWND hwnd, BOOL send_keyup)
{
    BOOL had_accel = (g_space_accel_mask != 0u);
    BOOL had_decel = (g_space_decel_mask != 0u);
    g_space_accel_mask = 0u;
    g_space_decel_mask = 0u;
    g_space_throttle_dir = 0;
    g_space_throttle_next_ms = 0u;
    if (send_keyup && g_ctrl_set_loaded && G_GAME_MODE == 1u) {
        if (had_accel)
            dispatch_space_action(hwnd, SP_ACT_ACCEL, TRUE, FALSE);
        if (had_decel)
            dispatch_space_action(hwnd, SP_ACT_DECEL, TRUE, FALSE);
    }
}

static void space_throttle_set_bit(BOOL is_accel, uint32_t bit, BOOL down)
{
    uint32_t *mask = is_accel ? &g_space_accel_mask : &g_space_decel_mask;
    if (down) {
        BOOL was_down = ((*mask & bit) != 0u);
        *mask |= bit;
        if (!was_down) {
            DWORD delay_ms = 500u;
            get_win_key_repeat_timing(&delay_ms, NULL);
            g_space_throttle_dir = is_accel ? 1 : -1;
            g_space_throttle_next_ms = GetTickCount() + delay_ms;
        }
    } else {
        *mask &= (uint32_t)(~bit);
        if (*mask == 0u) {
            DWORD period_ms = 33u;
            get_win_key_repeat_timing(NULL, &period_ms);
            if (is_accel && g_space_decel_mask != 0u) {
                g_space_throttle_dir = -1;
                g_space_throttle_next_ms = GetTickCount() + period_ms;
            } else if (!is_accel && g_space_accel_mask != 0u) {
                g_space_throttle_dir = 1;
                g_space_throttle_next_ms = GetTickCount() + period_ms;
            } else {
                g_space_throttle_dir = 0;
                g_space_throttle_next_ms = 0u;
            }
        }
    }
}

static void space_throttle_on_timer(HWND hwnd)
{
    if (!g_ctrl_set_loaded || !is_space_gameplay_active() || energy_wheel_is_active()) {
        if (g_space_accel_mask != 0u || g_space_decel_mask != 0u)
            space_throttle_reset(hwnd, FALSE);
        return;
    }
    if (g_space_throttle_dir == 0)
        return;

    DWORD now = GetTickCount();
    if ((LONG)(now - g_space_throttle_next_ms) < 0)
        return;

    DWORD period_ms = 33u;
    get_win_key_repeat_timing(NULL, &period_ms);

    int act = (g_space_throttle_dir > 0) ? SP_ACT_ACCEL : SP_ACT_DECEL;
    int steps = 0;
    while ((LONG)(now - g_space_throttle_next_ms) >= 0 && steps < 2) {
        dispatch_space_action(hwnd, act, FALSE, FALSE);
        g_space_throttle_next_ms += period_ms;
        ++steps;
    }
    if ((LONG)(now - g_space_throttle_next_ms) > (LONG)(period_ms * 2u))
        g_space_throttle_next_ms = now + period_ms;
}

static uint16_t alias_right_key_scancode(uint16_t sc)
{
    uint16_t alt = CTRL_BIND_NONE;
    switch (sc) {
    case 0x036u: alt = 0x02Au; break; /* RShift -> LShift */
    case 0x11Du: alt = 0x01Du; break; /* RCtrl -> LCtrl */
    case 0x138u: alt = 0x038u; break; /* RAlt -> LAlt */
    case 0x11Cu: alt = 0x01Cu; break; /* NumEnter -> Enter */
    default: return sc;
    }
    if (find_action_for_bind(sc) >= 0)
        return sc;
    if (find_action_for_bind(alt) >= 0)
        return alt;
    return sc;
}

static void apply_manual_flight_clip(void)
{
    RECT rc = *(const RECT *)PV(0x0049E5D8u);
    if (G_FULLSCREEN_3D != 0u) {
        int cy = G_CENTER_Y;
        rc.top    = cy - 101;
        rc.bottom = cy + 101;
        if (rc.top < 10)
            rc.top = 10;
        if (rc.bottom > 470)
            rc.bottom = 470;
    }
    cursor_fix_clip_game_rect(&rc);
}

static void redraw_manual_cockpit_buttons(BOOL on)
{
    if (G_FULLSCREEN_3D != 0u)
        return;
    FnVrtPutNgb put_ngb = (FnVrtPutNgb)PARKAN_ADDR_VRT_PUT_NGB;
    void *spr1 = on ? G_HUD_SPR_ON1 : G_HUD_SPR_OFF1;
    void *spr2 = on ? G_HUD_SPR_ON2 : G_HUD_SPR_OFF2;
    if (G_HUD_VRT1 && spr1)
        put_ngb(G_HUD_VRT1, spr1);
    if (G_HUD_VRT2 && spr2)
        put_ngb(G_HUD_VRT2, spr2);
}

static void set_space_manual_flight(BOOL enable, BOOL play_sound)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((const void *)PV(0x004AA520u), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;

    if (enable) {
        if (!is_space_gameplay_active() || G_SPACE_READY == 0u || energy_wheel_is_active())
            return;
        if (G_AUTOPILOT_ON != 0u)
            ((FnStopAutopilot)PARKAN_ADDR_STOP_AUTOPILOT)(G_GAME_SPEED);

        G_SAVED_MOUSE_X = G_MOUSE_X;
        G_SAVED_MOUSE_Y = G_MOUSE_Y;

        int cx = G_CENTER_X - 1;
        int cy = G_CENTER_Y - 1;
        G_MOUSE_X = cx;
        G_MOUSE_Y = cy;
        cursor_fix_set_game_pos(cx, cy);
        apply_manual_flight_clip();

        if (!game_is_first_edition())
            G_JOYSTICK_ON = 0u;
        if (G_CURSOR_MANUAL)
            SetCursor(G_CURSOR_MANUAL);
        G_MANUAL_FLIGHT = 1u;
        G_HOVER_TIMER = 0u;
        redraw_manual_cockpit_buttons(TRUE);
        if (play_sound)
            G_SOUND_EVENT = 4u;
    } else {
        cursor_fix_clip_game_rect(NULL);
        if (G_MANUAL_FLIGHT != 0u) {
            int sx = G_SAVED_MOUSE_X;
            int sy = G_SAVED_MOUSE_Y + 0x13;
            if (sx <= 0 || sx > 1100 || sy <= 0 || sy > 475) {
                sx = G_CENTER_X - 1;
                sy = G_CENTER_Y - 1;
            }
            G_MOUSE_X = sx;
            G_MOUSE_Y = sy;
            cursor_fix_set_game_pos(sx, sy);
            if (G_CURSOR_NORMAL)
                SetCursor(G_CURSOR_NORMAL);

            *(volatile DWORD *)PV(0x004AA4DCu) = 0u;
            *(volatile DWORD *)PV(0x004A6558u) = 0u;
            *(volatile DWORD *)PV(0x004AA4F4u) = 0u;
            *(volatile DWORD *)PV(0x004AA4B0u) = 0u;
            G_MANUAL_FLIGHT = 0u;
            redraw_manual_cockpit_buttons(FALSE);
            if (play_sound)
                G_SOUND_EVENT = 5u;
        }
    }
}

static void activate_manual_flight_from_cockpit(void)
{
    if (!is_space_gameplay_active() || G_SPACE_READY == 0u || energy_wheel_is_active())
        return;
    if (*(const volatile DWORD *)PV(0x0044A7F0u) != 0u)
        return;

    int saved_x = G_MOUSE_X;
    int saved_y = G_MOUSE_Y;

    if (G_AUTOPILOT_ON != 0u)
        ((FnStopAutopilot)PARKAN_ADDR_STOP_AUTOPILOT)(G_GAME_SPEED);

    if (G_FULLSCREEN_3D == 0u && *(const volatile DWORD *)PV(0x004AA494u) != 0u) {
        if (game_is_first_edition())
            cockpit_16x9_fe_toggle_hud();
        else
            ((FnToggleHud)PARKAN_ADDR_TOGGLE_HUD)();
    }

    set_space_manual_flight(TRUE, TRUE);
    G_SAVED_MOUSE_X = saved_x;
    G_SAVED_MOUSE_Y = saved_y;
}

static void toggle_space_manual_flight(void)
{
    if (!is_space_gameplay_active() || energy_wheel_is_active())
        return;
    set_space_manual_flight(G_MANUAL_FLIGHT == 0u, TRUE);
}

static void open_energy_wheel_with_manual(HWND hwnd)
{
    if (energy_wheel_is_active())
        return;
    space_throttle_reset(hwnd, TRUE);
    BOOL was_manual = (G_MANUAL_FLIGHT != 0u);
    if (was_manual) {
        g_manual_paused_by_wheel = TRUE;
        G_MANUAL_FLIGHT = 0u;
        *(volatile DWORD *)PV(0x004AA4B0u) = 0u;
        cursor_fix_clip_game_rect(NULL);
    }
    energy_wheel_open(hwnd);
    if (was_manual && !energy_wheel_is_active()) {
        g_manual_paused_by_wheel = FALSE;
        set_space_manual_flight(TRUE, FALSE);
    }
}

static void close_energy_wheel_with_manual(HWND hwnd, BOOL commit)
{
    if (commit)
        energy_wheel_commit_and_close(hwnd);
    else
        energy_wheel_cancel();

    if (g_manual_paused_by_wheel) {
        g_manual_paused_by_wheel = FALSE;
        if (is_space_gameplay_active())
            set_space_manual_flight(TRUE, FALSE);
    }
}

static void toggle_space_hud(void)
{
    if (!is_space_gameplay_active() || energy_wheel_is_active())
        return;
    if (G_AUTOPILOT_ON != 0u)
        return;
    if (*(const volatile DWORD *)PV(0x004AA494u) == 0u)
        return;
    BOOL was_manual = (G_MANUAL_FLIGHT != 0u);
    if (game_is_first_edition())
        cockpit_16x9_fe_toggle_hud();
    else
        ((FnToggleHud)PARKAN_ADDR_TOGGLE_HUD)();
    if (was_manual && G_MANUAL_FLIGHT != 0u) {
        int cx = G_CENTER_X - 1;
        int cy = G_CENTER_Y - 1;
        G_MOUSE_X = cx;
        G_MOUSE_Y = cy;
        cursor_fix_set_game_pos(cx, cy);
        apply_manual_flight_clip();
        if (G_CURSOR_MANUAL)
            SetCursor(G_CURSOR_MANUAL);
        redraw_manual_cockpit_buttons(TRUE);
    }
}

static BOOL handle_mouse_button_up(HWND hwnd, int btn, LRESULT *out_res)
{
    if (btn < 0 || btn >= CTRL_MOUSE_BTN_COUNT)
        return FALSE;
    if (g_mouse_btn_active[btn] >= 0) {
        int act = g_mouse_btn_active[btn];
        g_mouse_btn_active[btn] = -1;
        if (act == SP_ACT_ENG_WHEEL) {
            close_energy_wheel_with_manual(hwnd, TRUE);
        } else if (act == SP_ACT_ACCEL || act == SP_ACT_DECEL) {
            BOOL is_accel = (act == SP_ACT_ACCEL);
            space_throttle_set_bit(is_accel, (uint32_t)(1u << (2 + btn)), FALSE);
            if ((is_accel ? g_space_accel_mask : g_space_decel_mask) == 0u)
                dispatch_space_action(hwnd, act, TRUE, FALSE);
        } else if (act != SP_ACT_TOGGLE_HUD && act != SP_ACT_MANUAL_FLIGHT) {
            dispatch_space_action(hwnd, act, TRUE, FALSE);
        }
        *out_res = 0;
        return TRUE;
    }
    if (energy_wheel_is_active()) {
        *out_res = 0;
        return TRUE;
    }
    return FALSE;
}

static BOOL activate_mouse_button_down(HWND hwnd, int btn, int act, LRESULT *out_res)
{
    if (act < 0 || btn < 0 || btn >= CTRL_MOUSE_BTN_COUNT)
        return FALSE;
    if (act == SP_ACT_ENG_WHEEL) {
        g_mouse_btn_active[btn] = SP_ACT_ENG_WHEEL;
        open_energy_wheel_with_manual(hwnd);
        *out_res = 0;
        return TRUE;
    }
    if (act == SP_ACT_TOGGLE_HUD) {
        g_mouse_btn_active[btn] = SP_ACT_TOGGLE_HUD;
        toggle_space_hud();
        *out_res = 0;
        return TRUE;
    }
    if (act == SP_ACT_MANUAL_FLIGHT) {
        g_mouse_btn_active[btn] = SP_ACT_MANUAL_FLIGHT;
        toggle_space_manual_flight();
        *out_res = 0;
        return TRUE;
    }
    g_mouse_btn_active[btn] = act;
    if (act == SP_ACT_ACCEL || act == SP_ACT_DECEL)
        space_throttle_set_bit(act == SP_ACT_ACCEL, (uint32_t)(1u << (2 + btn)), TRUE);
    dispatch_space_action(hwnd, act, FALSE, FALSE);
    *out_res = 0;
    return TRUE;
}

static BOOL is_walk3d_gameplay_active(void)
{
    if (settings_menu_is_active())
        return FALSE;
    if (G_GAME_MODE != 0u || !g_walk3d_base || !g_walk3d_cfg_loaded)
        return FALSE;

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((const void *)(g_walk3d_base + WALK3D_RVA_GAME_ACTIVE), &mbi, sizeof(mbi)) ||
        mbi.State != MEM_COMMIT)
        return FALSE;

    if (*(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_GAME_ACTIVE) == 0u)
        return FALSE;
    if (*(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_TERMINAL_ACTIVE) != 0u)
        return FALSE;
    if (*(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_MODAL_FLAG) != 0u)
        return FALSE;
    return TRUE;
}

static void ensure_walk3d_raw_input(HWND hwnd)
{
    if (!hwnd || !IsWindow(hwnd))
        return;
    if (g_w3d_raw_registered && g_w3d_raw_hwnd == hwnd && IsWindow(g_w3d_raw_hwnd))
        return;

    RAWINPUTDEVICE rid;
    rid.usUsagePage = 0x01u;
    rid.usUsage     = 0x02u;
    rid.dwFlags     = 0u;
    rid.hwndTarget  = hwnd;
    if (RegisterRawInputDevices(&rid, 1u, (UINT)sizeof(rid))) {
        g_w3d_raw_hwnd = hwnd;
        g_w3d_raw_registered = TRUE;
        g_w3d_abs_fallback_ms = 0u;
    }
}

static BOOL is_walk3d_mouselook_active(HWND hwnd)
{
    if (!hwnd || GetForegroundWindow() != hwnd || IsIconic(hwnd))
        return FALSE;
    if (!is_walk3d_gameplay_active())
        return FALSE;
    if (*(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_PAUSE_FLAG) != 0u)
        return FALSE;
    return TRUE;
}

BOOL controls_is_walk3d_mouselook_active(HWND hwnd)
{
    return is_walk3d_mouselook_active(hwnd);
}

static void apply_walk3d_raw_delta(LONG dx, LONG dy)
{
    if ((dx == 0 && dy == 0) || !g_walk3d_base)
        return;

    if (*(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_INVERT_Y) != 0u)
        dy = -dy;

    float sens_x = *(const volatile float *)(g_walk3d_base + WALK3D_RVA_SENS_X);
    float sens_y = *(const volatile float *)(g_walk3d_base + WALK3D_RVA_SENS_Y);
    float rad_per_px = *(const volatile float *)(g_walk3d_base + WALK3D_RVA_RAD_PER_PX);
    if (rad_per_px <= 0.0f)
        rad_per_px = 0.004f;

    float old_yaw = *(const volatile float *)(g_walk3d_base + WALK3D_RVA_YAW);
    float new_yaw = old_yaw - (float)dx * sens_x * rad_per_px;
    float pitch   = *(const volatile float *)(g_walk3d_base + WALK3D_RVA_PITCH) -
                    (float)dy * sens_y * rad_per_px;
    const float k_max_pitch = 1.0471973f;
    if (pitch > k_max_pitch)
        pitch = k_max_pitch;
    else if (pitch < -k_max_pitch)
        pitch = -k_max_pitch;

    *(volatile float *)(g_walk3d_base + WALK3D_RVA_PREV_YAW) = old_yaw;
    *(volatile float *)(g_walk3d_base + WALK3D_RVA_YAW)      = new_yaw;
    *(volatile float *)(g_walk3d_base + WALK3D_RVA_SIN_YAW)  = sinf(new_yaw);
    *(volatile float *)(g_walk3d_base + WALK3D_RVA_COS_YAW)  = cosf(new_yaw);
    *(volatile float *)(g_walk3d_base + WALK3D_RVA_PITCH)    = pitch;
}

static void dispatch_extra_mouse_btn(HWND hwnd, int btn, BOOL is_up);
static const uint16_t *active_fp_binds(void);

static uint32_t *raw_extra_dev_slot(HANDLE hDevice)
{
    for (int i = 0; i < RAW_EXTRA_MAX_DEVS; ++i) {
        if (g_raw_extra_devs[i].hDevice == hDevice)
            return &g_raw_extra_devs[i].prev_extra_mask;
    }
    for (int i = 0; i < RAW_EXTRA_MAX_DEVS; ++i) {
        if (g_raw_extra_devs[i].hDevice == NULL) {
            g_raw_extra_devs[i].hDevice = hDevice;
            g_raw_extra_devs[i].prev_extra_mask = 0u;
            return &g_raw_extra_devs[i].prev_extra_mask;
        }
    }
    g_raw_extra_devs[0].hDevice = hDevice;
    g_raw_extra_devs[0].prev_extra_mask = 0u;
    return &g_raw_extra_devs[0].prev_extra_mask;
}

static void process_raw_extra_mouse_buttons(HWND hwnd, HANDLE hDevice, DWORD ulRawButtons)
{
    uint32_t cur = (uint32_t)(ulRawButtons & CTRL_RAW_EXTRA_MASK);
    uint32_t *pprev = raw_extra_dev_slot(hDevice);
    uint32_t prev = *pprev;
    if (cur == prev)
        return;
    *pprev = cur;

    uint32_t pressed  = cur & ~prev;
    uint32_t released = prev & ~cur;
    g_raw_extra_seen_mask |= (pressed | released);

    if (settings_menu_is_active()) {
        if (g_extra_capture_armed && pressed != 0u && g_extra_capture_bind == CTRL_BIND_NONE) {
            for (int b = 5; b < CTRL_MOUSE_BTN_COUNT; ++b) {
                if (pressed & (1u << b)) {
                    g_extra_capture_bind = mouse_btn_index_to_bind(b);
                    break;
                }
            }
        }
        return;
    }

    for (int b = 5; b < CTRL_MOUSE_BTN_COUNT; ++b) {
        if (pressed & (1u << b))
            dispatch_extra_mouse_btn(hwnd, b, FALSE);
        if (released & (1u << b))
            dispatch_extra_mouse_btn(hwnd, b, TRUE);
    }
}

static BOOL handle_walk3d_raw_input(HWND hwnd, WPARAM wParam, LPARAM lParam, LRESULT *out_res)
{
    RAWINPUT ri;
    UINT sz = (UINT)sizeof(ri);
    if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, &ri, &sz, (UINT)sizeof(RAWINPUTHEADER)) != (UINT)-1 &&
        ri.header.dwType == RIM_TYPEMOUSE) {
        if (is_walk3d_mouselook_active(hwnd)) {
            if ((ri.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) != 0u) {
                g_w3d_abs_fallback_ms = GetTickCount() | 1u;
            } else if (ri.data.mouse.lLastX != 0 || ri.data.mouse.lLastY != 0) {
                g_w3d_abs_fallback_ms = 0u;
                apply_walk3d_raw_delta(ri.data.mouse.lLastX, ri.data.mouse.lLastY);
            }
        }
        process_raw_extra_mouse_buttons(hwnd, ri.header.hDevice, ri.data.mouse.ulRawButtons);
    }

    *out_res = DefWindowProcA(hwnd, WM_INPUT, wParam, lParam);
    return TRUE;
}

static void di8_release(void)
{
    if (g_di8_mouse) {
        void **vt = *(void ***)g_di8_mouse;
        ((HRESULT (WINAPI *)(void *))vt[8])(g_di8_mouse);  /* Unacquire */
        ((ULONG   (WINAPI *)(void *))vt[2])(g_di8_mouse);  /* Release */
        g_di8_mouse = NULL;
    }
    if (g_di8_iface) {
        void **vt = *(void ***)g_di8_iface;
        ((ULONG (WINAPI *)(void *))vt[2])(g_di8_iface);    /* Release */
        g_di8_iface = NULL;
    }
    if (g_di8_mod) {
        FreeLibrary(g_di8_mod);
        g_di8_mod = NULL;
    }
    g_di8_hwnd = NULL;
    g_di8_prev_extra_mask = 0u;
}

static BOOL di8_ensure_init(HWND hwnd)
{
    if (!hwnd || !IsWindow(hwnd))
        return FALSE;
    if (g_di8_mouse && g_di8_hwnd == hwnd)
        return TRUE;
    if (g_di8_mouse && g_di8_hwnd != hwnd) {
        di8_release();
        g_di8_init_failed = FALSE;
    }
    if (g_di8_init_failed)
        return FALSE;

    static const GUID k_iid_di8a = {
        0xBF798030u, 0x483Au, 0x4DA2u,
        { 0xAAu, 0x99u, 0x5Du, 0x64u, 0xEDu, 0x36u, 0x97u, 0x00u }
    };
    static const GUID k_guid_sysmouse = {
        0x6F1D2B60u, 0xD5A0u, 0x11CFu,
        { 0xBFu, 0xC7u, 0x44u, 0x45u, 0x53u, 0x54u, 0x00u, 0x00u }
    };
    static const GUID k_guid_xaxis = {
        0xA36D02E0u, 0xC9F3u, 0x11CFu,
        { 0xBFu, 0xC7u, 0x44u, 0x45u, 0x53u, 0x54u, 0x00u, 0x00u }
    };
    static const GUID k_guid_yaxis = {
        0xA36D02E1u, 0xC9F3u, 0x11CFu,
        { 0xBFu, 0xC7u, 0x44u, 0x45u, 0x53u, 0x54u, 0x00u, 0x00u }
    };
    static const GUID k_guid_zaxis = {
        0xA36D02E2u, 0xC9F3u, 0x11CFu,
        { 0xBFu, 0xC7u, 0x44u, 0x45u, 0x53u, 0x54u, 0x00u, 0x00u }
    };
    enum {
        DI8_DIDFT_AXIS        = 0x00000003u,
        DI8_DIDFT_BUTTON      = 0x0000000Cu,
        DI8_DIDFT_ANYINSTANCE = 0x00FFFF00u,
        DI8_DIDFT_OPTIONAL    = 0x80000000u,
        DI8_DIDF_RELAXIS      = 0x00000002u,
        DI8_DISCL_NONEXCL_FG  = 0x00000006u
    };
    static const MiniDiObjFmt k_objs[16] = {
        { &k_guid_xaxis,  0u, DI8_DIDFT_AXIS   | DI8_DIDFT_ANYINSTANCE, 0u },
        { &k_guid_yaxis,  4u, DI8_DIDFT_AXIS   | DI8_DIDFT_ANYINSTANCE, 0u },
        { &k_guid_zaxis,  8u, DI8_DIDFT_AXIS   | DI8_DIDFT_ANYINSTANCE | DI8_DIDFT_OPTIONAL, 0u },
        { NULL,          12u, DI8_DIDFT_BUTTON | DI8_DIDFT_ANYINSTANCE, 0u },
        { NULL,          13u, DI8_DIDFT_BUTTON | DI8_DIDFT_ANYINSTANCE, 0u },
        { NULL,          14u, DI8_DIDFT_BUTTON | DI8_DIDFT_ANYINSTANCE | DI8_DIDFT_OPTIONAL, 0u },
        { NULL,          15u, DI8_DIDFT_BUTTON | DI8_DIDFT_ANYINSTANCE | DI8_DIDFT_OPTIONAL, 0u },
        { NULL,          16u, DI8_DIDFT_BUTTON | DI8_DIDFT_ANYINSTANCE | DI8_DIDFT_OPTIONAL, 0u },
        { NULL,          17u, DI8_DIDFT_BUTTON | DI8_DIDFT_ANYINSTANCE | DI8_DIDFT_OPTIONAL, 0u },
        { NULL,          18u, DI8_DIDFT_BUTTON | DI8_DIDFT_ANYINSTANCE | DI8_DIDFT_OPTIONAL, 0u },
        { NULL,          19u, DI8_DIDFT_BUTTON | DI8_DIDFT_ANYINSTANCE | DI8_DIDFT_OPTIONAL, 0u },
        { NULL,          20u, DI8_DIDFT_BUTTON | DI8_DIDFT_ANYINSTANCE | DI8_DIDFT_OPTIONAL, 0u },
        { NULL,          21u, DI8_DIDFT_BUTTON | DI8_DIDFT_ANYINSTANCE | DI8_DIDFT_OPTIONAL, 0u },
        { NULL,          22u, DI8_DIDFT_BUTTON | DI8_DIDFT_ANYINSTANCE | DI8_DIDFT_OPTIONAL, 0u },
        { NULL,          23u, DI8_DIDFT_BUTTON | DI8_DIDFT_ANYINSTANCE | DI8_DIDFT_OPTIONAL, 0u },
        { NULL,          24u, DI8_DIDFT_BUTTON | DI8_DIDFT_ANYINSTANCE | DI8_DIDFT_OPTIONAL, 0u }
    };
    static const MiniDiDataFmt k_fmt = {
        sizeof(MiniDiDataFmt),
        sizeof(MiniDiObjFmt),
        DI8_DIDF_RELAXIS,
        sizeof(MiniDiMouseState16),
        16u,
        k_objs
    };

    HMODULE mod = LoadLibraryA("dinput8.dll");
    if (!mod) {
        g_di8_init_failed = TRUE;
        return FALSE;
    }
    FnDirectInput8Create fn_create = (FnDirectInput8Create)GetProcAddress(mod, "DirectInput8Create");
    if (!fn_create) {
        FreeLibrary(mod);
        g_di8_init_failed = TRUE;
        return FALSE;
    }

    void *pdi = NULL;
    if (FAILED(fn_create(GetModuleHandleA(NULL), 0x0800u, &k_iid_di8a, &pdi, NULL)) || !pdi) {
        FreeLibrary(mod);
        g_di8_init_failed = TRUE;
        return FALSE;
    }

    void **di_vt = *(void ***)pdi;
    void *pdev = NULL;
    HRESULT hr = ((HRESULT (WINAPI *)(void *, const GUID *, void **, void *))di_vt[3])(
        pdi, &k_guid_sysmouse, &pdev, NULL);
    if (FAILED(hr) || !pdev) {
        ((ULONG (WINAPI *)(void *))di_vt[2])(pdi);
        FreeLibrary(mod);
        g_di8_init_failed = TRUE;
        return FALSE;
    }

    void **dev_vt = *(void ***)pdev;
    hr = ((HRESULT (WINAPI *)(void *, const MiniDiDataFmt *))dev_vt[11])(pdev, &k_fmt);
    if (SUCCEEDED(hr))
        hr = ((HRESULT (WINAPI *)(void *, HWND, DWORD))dev_vt[13])(pdev, hwnd, DI8_DISCL_NONEXCL_FG);
    if (FAILED(hr)) {
        ((ULONG (WINAPI *)(void *))dev_vt[2])(pdev);
        ((ULONG (WINAPI *)(void *))di_vt[2])(pdi);
        FreeLibrary(mod);
        g_di8_init_failed = TRUE;
        return FALSE;
    }

    g_di8_mod   = mod;
    g_di8_iface = pdi;
    g_di8_mouse = pdev;
    g_di8_hwnd  = hwnd;
    g_di8_prev_extra_mask = 0u;
    return TRUE;
}

static BOOL di8_read_extra_mask(HWND hwnd, uint32_t *out_mask)
{
    if (!out_mask)
        return FALSE;
    *out_mask = 0u;
    if (!hwnd || GetForegroundWindow() != hwnd || IsIconic(hwnd))
        return FALSE;
    if (!di8_ensure_init(hwnd))
        return FALSE;

    void **dev_vt = *(void ***)g_di8_mouse;
    MiniDiMouseState16 st;
    memset(&st, 0, sizeof(st));
    HRESULT hr = ((HRESULT (WINAPI *)(void *, DWORD, void *))dev_vt[9])(
        g_di8_mouse, (DWORD)sizeof(st), &st);
    if (FAILED(hr)) {
        hr = ((HRESULT (WINAPI *)(void *))dev_vt[7])(g_di8_mouse); /* Acquire */
        if (FAILED(hr))
            return FALSE;
        hr = ((HRESULT (WINAPI *)(void *, DWORD, void *))dev_vt[9])(
            g_di8_mouse, (DWORD)sizeof(st), &st);
        if (FAILED(hr))
            return FALSE;
    }

    uint32_t mask = 0u;
    for (int b = 5; b < CTRL_MOUSE_BTN_COUNT; ++b) {
        if ((st.rgbButtons[b] & 0x80u) != 0u)
            mask |= (1u << b);
    }
    *out_mask = mask & ~g_raw_extra_seen_mask;
    return TRUE;
}

void controls_capture_extra_mouse_begin(HWND hwnd)
{
    g_extra_capture_armed = TRUE;
    g_extra_capture_bind  = CTRL_BIND_NONE;
    uint32_t cur = 0u;
    if (di8_read_extra_mask(hwnd, &cur))
        g_di8_prev_extra_mask = cur;
}

uint16_t controls_capture_extra_mouse_poll(HWND hwnd)
{
    if (g_extra_capture_bind != CTRL_BIND_NONE) {
        uint16_t b = g_extra_capture_bind;
        g_extra_capture_bind  = CTRL_BIND_NONE;
        g_extra_capture_armed = FALSE;
        return b;
    }

    uint32_t cur = 0u;
    if (di8_read_extra_mask(hwnd, &cur)) {
        uint32_t pressed = cur & ~g_di8_prev_extra_mask;
        g_di8_prev_extra_mask = cur;
        if (g_extra_capture_armed && pressed != 0u) {
            for (int b = 5; b < CTRL_MOUSE_BTN_COUNT; ++b) {
                if (pressed & (1u << b)) {
                    g_extra_capture_armed = FALSE;
                    return mouse_btn_index_to_bind(b);
                }
            }
        }
    }
    return CTRL_BIND_NONE;
}

static BOOL active_profile_uses_mouse6_plus(void)
{
    if (G_GAME_MODE == 0u) {
        if (g_cfg.fp_profile == CTRL_PROFILE_CLASSIC)
            return FALSE;
        const uint16_t *binds = active_fp_binds();
        for (int i = 0; i < FP_ACT_COUNT; ++i) {
            if (binds[i] >= CTRL_BIND_MOUSE6 && binds[i] <= CTRL_BIND_MOUSE13)
                return TRUE;
        }
        return FALSE;
    }
    if (g_cfg.space_profile == CTRL_PROFILE_CLASSIC)
        return FALSE;
    const uint16_t *binds = active_space_binds();
    for (int i = 0; i < SP_ACT_COUNT; ++i) {
        if (binds[i] >= CTRL_BIND_MOUSE6 && binds[i] <= CTRL_BIND_MOUSE13)
            return TRUE;
    }
    return FALSE;
}

void controls_poll_extra_mouse(HWND hwnd)
{
    if (!g_init || settings_menu_is_active())
        return;
    if (!active_profile_uses_mouse6_plus())
        return;

    static DWORD s_last_poll_ms = 0u;
    DWORD now = GetTickCount();
    if ((DWORD)(now - s_last_poll_ms) < 4u)
        return;
    s_last_poll_ms = now;

    uint32_t cur = 0u;
    if (!di8_read_extra_mask(hwnd, &cur)) {
        g_di8_prev_extra_mask = 0u;
        return;
    }
    uint32_t prev = g_di8_prev_extra_mask;
    if (cur == prev)
        return;
    g_di8_prev_extra_mask = cur;

    uint32_t pressed  = cur & ~prev;
    uint32_t released = prev & ~cur;
    for (int b = 5; b < CTRL_MOUSE_BTN_COUNT; ++b) {
        if (pressed & (1u << b))
            dispatch_extra_mouse_btn(hwnd, b, FALSE);
        if (released & (1u << b))
            dispatch_extra_mouse_btn(hwnd, b, TRUE);
    }
}

void controls_shutdown(void)
{
    di8_release();
}

static const uint16_t *active_fp_binds(void)
{
    return (g_cfg.fp_profile == CTRL_PROFILE_MODERN)
           ? k_fp_modern_defaults
           : g_cfg.fp_custom;
}

static int find_fp_action_for_bind(uint16_t bind)
{
    if (bind == CTRL_BIND_NONE || bind == CTRL_BIND_WHEEL_BOTH)
        return -1;
    const uint16_t *binds = active_fp_binds();
    for (int i = 0; i < FP_ACT_COUNT; ++i) {
        if (binds[i] == bind)
            return i;
    }
    return -1;
}

static DWORD fp_act_slot_rva(int act)
{
    switch (act) {
    case FP_ACT_FORWARD:        return WALK3D_RVA_SC_FORWARD;
    case FP_ACT_BACKWARD:       return WALK3D_RVA_SC_BACKWARD;
    case FP_ACT_LEFT:           return WALK3D_RVA_SC_LEFT;
    case FP_ACT_RIGHT:          return WALK3D_RVA_SC_RIGHT;
    case FP_ACT_CROUCH:         return WALK3D_RVA_SC_CROUCH_A;
    case FP_ACT_CLIMB:          return WALK3D_RVA_SC_CLIMB;
    case FP_ACT_FIRE_PRIMARY:   return WALK3D_RVA_SC_FIRE_PRI;
    case FP_ACT_FIRE_SECONDARY: return WALK3D_RVA_SC_FIRE_SEC;
    case FP_ACT_WEAPON_1:       return WALK3D_RVA_SC_WEAPON_1;
    case FP_ACT_WEAPON_2:       return WALK3D_RVA_SC_WEAPON_2;
    case FP_ACT_WEAPON_3:       return WALK3D_RVA_SC_WEAPON_3;
    case FP_ACT_CROSSHAIR:      return WALK3D_RVA_SC_CROSSHAIR;
    case FP_ACT_BINOCULARS:     return WALK3D_RVA_SC_BINOCULARS;
    default:                    return 0u;
    }
}

static DWORD fp_act_slot_sc(int act)
{
    DWORD rva = fp_act_slot_rva(act);
    if (!rva || !g_walk3d_base)
        return 0u;
    return *(const volatile DWORD *)(g_walk3d_base + rva);
}

static void walk3d_dispatch_sc(DWORD sc, BOOL is_up)
{
    if (!g_walk3d_base || sc == 0u)
        return;
    FnWalk3dKey fn = (FnWalk3dKey)(g_walk3d_base + (is_up ? WALK3D_RVA_KEYUP_FN : WALK3D_RVA_KEYDOWN_FN));
    fn(sc);
}

static DWORD walk3d_move_slot_sc(int dir)
{
    if (!g_walk3d_base)
        return 0u;
    switch (dir) {
    case W3D_MOVE_FWD:   return *(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_FORWARD);
    case W3D_MOVE_BACK:  return *(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_BACKWARD);
    case W3D_MOVE_LEFT:  return *(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_LEFT);
    case W3D_MOVE_RIGHT: return *(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_RIGHT);
    default:             return 0u;
    }
}

static int walk3d_move_dir_for_fp_act(int act)
{
    switch (act) {
    case FP_ACT_FORWARD:  return W3D_MOVE_FWD;
    case FP_ACT_BACKWARD: return W3D_MOVE_BACK;
    case FP_ACT_LEFT:     return W3D_MOVE_LEFT;
    case FP_ACT_RIGHT:    return W3D_MOVE_RIGHT;
    default:              return -1;
    }
}

static int walk3d_move_dir_for_classic_sc(uint16_t sc)
{
    switch (sc) {
    case 0x148u: return W3D_MOVE_FWD;
    case 0x150u: return W3D_MOVE_BACK;
    case 0x14Bu: return W3D_MOVE_LEFT;
    case 0x14Du: return W3D_MOVE_RIGHT;
    default:     return -1;
    }
}

static BOOL walk3d_on_move_key_up(int dir, LRESULT *out_res)
{
    if (dir < 0 || dir >= W3D_MOVE_COUNT)
        return FALSE;

    g_w3d_move_held[dir] = FALSE;
    int opp = dir ^ 1;
    if (g_w3d_move_held[opp]) {
        /* Восстанавливаем удерживаемое противоположное направление и не даём KEYUP выставить stop-флаги */
        walk3d_dispatch_sc(walk3d_move_slot_sc(opp), FALSE);
        *out_res = 0;
        return TRUE;
    }
    return FALSE;
}

static BOOL walk3d_on_climb_key_up(LRESULT *out_res)
{
    if (g_w3d_move_held[W3D_MOVE_FWD] && !g_w3d_move_held[W3D_MOVE_BACK]) {
        walk3d_dispatch_sc(*(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_SC_CLIMB), TRUE);
        walk3d_dispatch_sc(walk3d_move_slot_sc(W3D_MOVE_FWD), FALSE);
        *out_res = 0;
        return TRUE;
    }
    return FALSE;
}

static void walk3d_toggle_helmet(void)
{
    if (!g_walk3d_base)
        return;
    if (*(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_PAUSE_FLAG) != 0u ||
        *(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_BINOC_ACTIVE) != 0u ||
        *(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_BINOC_OUT) != 0u)
        return;

    DWORD mode = *(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_HELMET_MODE);
    if (mode == 2u)
        walk3d_dispatch_sc(WALK3D_SYNTH_HELMET_ON, FALSE);
    else
        walk3d_dispatch_sc(WALK3D_SYNTH_HELMET_OFF, FALSE);
}

static void walk3d_cycle_weapon(int dir)
{
    if (!g_walk3d_base || *(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_PAUSE_FLAG) != 0u)
        return;

    int cur = *(const volatile int *)(g_walk3d_base + WALK3D_RVA_CUR_WEAPON);
    if (cur < 1 || cur > 3)
        cur = 1;
    int next = ((cur - 1 + dir + 3) % 3) + 1;
    DWORD rva = (next == 1) ? WALK3D_RVA_SC_WEAPON_1
              : ((next == 2) ? WALK3D_RVA_SC_WEAPON_2 : WALK3D_RVA_SC_WEAPON_3);
    walk3d_dispatch_sc(*(const volatile DWORD *)(g_walk3d_base + rva), FALSE);
}

static BOOL is_walk3d_classic_allowed_sc(uint16_t sc)
{
    switch (sc) {
    case 0x148u: /* Вперед (Up) */
    case 0x150u: /* Назад (Down) */
    case 0x14Bu: /* Влево (Left) */
    case 0x14Du: /* Вправо (Right) */
    case 0x11Du: /* Right Ctrl */
    case 0x052u: /* Num0 */
    case 0x002u: /* 1 */
    case 0x003u: /* 2 */
    case 0x004u: /* 3 */
    case 0x005u: /* 4 */
    case 0x036u: /* Shift (RShift / aliased LShift) */
    case 0x04Eu: /* + */
    case 0x04Au: /* - */
        return TRUE;
    default:
        return FALSE;
    }
}

static uint16_t alias_right_key_scancode_fp(uint16_t sc)
{
    uint16_t alt = CTRL_BIND_NONE;
    switch (sc) {
    case 0x036u: alt = 0x02Au; break; /* RShift -> LShift */
    case 0x11Du: alt = 0x01Du; break; /* RCtrl -> LCtrl */
    case 0x138u: alt = 0x038u; break; /* RAlt -> LAlt */
    case 0x11Cu: alt = 0x01Cu; break; /* NumEnter -> Enter */
    default: return sc;
    }
    if (find_fp_action_for_bind(sc) >= 0)
        return sc;
    if (find_fp_action_for_bind(alt) >= 0)
        return alt;
    return sc;
}

static BOOL handle_walk3d_wndproc_msg(HWND hwnd, UINT *pmsg, WPARAM *pwParam, LPARAM *plParam, LRESULT *out_res)
{
    if (!is_walk3d_gameplay_active()) {
        walk3d_reset_move_held();
        return FALSE;
    }

    UINT msg = *pmsg;
    BOOL unpaused = (*(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_PAUSE_FLAG) == 0u);
    if (!unpaused)
        walk3d_reset_move_held();

    if (msg == WM_MOUSEMOVE && unpaused) {
        BOOL fg = (hwnd && GetForegroundWindow() == hwnd && !IsIconic(hwnd));
        BOOL abs_fallback = (g_w3d_abs_fallback_ms != 0u &&
                             (DWORD)(GetTickCount() - g_w3d_abs_fallback_ms) < 2000u);
        if (!fg || (g_w3d_raw_registered && !abs_fallback)) {
            *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_LAST_MX) =
                *(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_CENTER_X);
            *(volatile DWORD *)(g_walk3d_base + WALK3D_RVA_LAST_MY) =
                *(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_CENTER_Y);
            *out_res = 0;
            return TRUE;
        }
    }

    if (g_cfg.fp_profile == CTRL_PROFILE_CLASSIC) {
        if (msg == WM_MOUSEWHEEL || msg == WM_MBUTTONDOWN || msg == WM_MBUTTONUP || msg == WM_MBUTTONDBLCLK) {
            *out_res = 0;
            return TRUE;
        }
        if (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP || msg == WM_XBUTTONDBLCLK) {
            *out_res = TRUE;
            return TRUE;
        }
        if (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) {
            BOOL is_sys = (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP);
            BOOL is_up  = (msg == WM_KEYUP     || msg == WM_SYSKEYUP);
            if (is_sys && *pwParam == VK_F4)
                return FALSE;

            uint16_t orig_sc = (uint16_t)(((DWORD)*plParam >> 16) & 0x1FFu);
            uint16_t raw_sc  = controls_extract_key_scancode(*pwParam, *plParam);
            if (*pwParam == VK_ESCAPE || raw_sc == 0x001u)
                return FALSE;

            uint16_t sc = raw_sc;
            if (raw_sc == 0x02Au)
                sc = 0x036u;      /* Shift (левый) -> бинокль */
            else if (raw_sc == 0x00Du)
                sc = 0x04Eu;      /* '+' основной клавиатуры */
            else if (raw_sc == 0x00Cu)
                sc = 0x04Au;      /* '-' основной клавиатуры */
            if (sc != orig_sc)
                *plParam = (LPARAM)(((DWORD)*plParam & ~0x01FF0000u) | ((DWORD)sc << 16));

            if (!is_sys && (*pwParam == 'P' || sc == 0x019u)) {
                *pwParam = 'P';
                return FALSE;
            }

            if (!is_up && sc == 0x04Au &&
                *(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_HELMET_MODE) <= 1u) {
                *out_res = 0;
                return TRUE;
            }

            if (!is_walk3d_classic_allowed_sc(sc)) {
                *out_res = 0;
                return TRUE;
            }

            if (unpaused) {
                int move_dir = walk3d_move_dir_for_classic_sc(sc);
                if (move_dir >= 0) {
                    if (!is_up)
                        g_w3d_move_held[move_dir] = TRUE;
                    else if (walk3d_on_move_key_up(move_dir, out_res))
                        return TRUE;
                } else if (sc == 0x052u && is_up && walk3d_on_climb_key_up(out_res)) {
                    return TRUE;
                }
            }

            if (is_sys) {
                walk3d_dispatch_sc((DWORD)sc, is_up);
                *out_res = 0;
                return TRUE;
            }
        }
        return FALSE;
    }

    const uint16_t *binds = active_fp_binds();

    if (msg == WM_LBUTTONUP || msg == WM_RBUTTONUP || msg == WM_MBUTTONUP || msg == WM_XBUTTONUP) {
        int btn = (msg == WM_LBUTTONUP) ? 0
                : ((msg == WM_RBUTTONUP) ? 1
                : ((msg == WM_MBUTTONUP) ? 2 : xbutton_wparam_to_btn(*pwParam)));
        LRESULT handled_res = (msg == WM_XBUTTONUP) ? (LRESULT)TRUE : 0;
        if (btn < 0 || btn >= CTRL_MOUSE_BTN_COUNT) {
            *out_res = handled_res;
            return TRUE;
        }
        if (g_fp_mouse_btn_active[btn] >= 0) {
            int act = g_fp_mouse_btn_active[btn];
            g_fp_mouse_btn_active[btn] = -1;
            if (unpaused) {
                int move_dir = walk3d_move_dir_for_fp_act(act);
                if (move_dir >= 0 && walk3d_on_move_key_up(move_dir, out_res)) {
                    *out_res = handled_res;
                    return TRUE;
                }
                if (act == FP_ACT_CLIMB && walk3d_on_climb_key_up(out_res)) {
                    *out_res = handled_res;
                    return TRUE;
                }
            }
            if (btn >= 2 && act != FP_ACT_HELMET_TOGGLE && act != FP_ACT_WEAPON_WHEEL)
                walk3d_dispatch_sc(fp_act_slot_sc(act), TRUE);
            *out_res = handled_res;
            return TRUE;
        }
        if (btn >= 2) {
            *out_res = handled_res;
            return TRUE;
        }
        uint16_t mb = (btn == 0) ? CTRL_BIND_LMB : CTRL_BIND_RMB;
        int act = find_fp_action_for_bind(mb);
        if (act < 0) {
            *out_res = 0;
            return TRUE;
        }
        if (unpaused) {
            int move_dir = walk3d_move_dir_for_fp_act(act);
            if (move_dir >= 0 && walk3d_on_move_key_up(move_dir, out_res))
                return TRUE;
            if (act == FP_ACT_CLIMB && walk3d_on_climb_key_up(out_res))
                return TRUE;
        }
        return FALSE;
    }

    if (msg == WM_MBUTTONDOWN || msg == WM_MBUTTONDBLCLK ||
        msg == WM_XBUTTONDOWN || msg == WM_XBUTTONDBLCLK) {
        BOOL is_xbtn = (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONDBLCLK);
        int btn = is_xbtn ? xbutton_wparam_to_btn(*pwParam) : 2;
        if (btn >= 2 && btn < CTRL_MOUSE_BTN_COUNT) {
            int act = find_fp_action_for_bind(mouse_btn_index_to_bind(btn));
            if (act >= 0) {
                g_fp_mouse_btn_active[btn] = act;
                if (act == FP_ACT_HELMET_TOGGLE) {
                    walk3d_toggle_helmet();
                } else if (act != FP_ACT_WEAPON_WHEEL) {
                    if (unpaused) {
                        int move_dir = walk3d_move_dir_for_fp_act(act);
                        if (move_dir >= 0)
                            g_w3d_move_held[move_dir] = TRUE;
                    }
                    walk3d_dispatch_sc(fp_act_slot_sc(act), FALSE);
                }
            }
        }
        *out_res = is_xbtn ? (LRESULT)TRUE : 0;
        return TRUE;
    }

    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK ||
        msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK) {
        int btn = (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) ? 0 : 1;
        uint16_t mb = (btn == 0) ? CTRL_BIND_LMB : CTRL_BIND_RMB;
        int act = find_fp_action_for_bind(mb);
        if (act == FP_ACT_HELMET_TOGGLE) {
            g_fp_mouse_btn_active[btn] = act;
            walk3d_toggle_helmet();
            *out_res = 0;
            return TRUE;
        }
        if (act < 0) {
            *out_res = 0;
            return TRUE;
        }
        if (unpaused) {
            int move_dir = walk3d_move_dir_for_fp_act(act);
            if (move_dir >= 0)
                g_w3d_move_held[move_dir] = TRUE;
        }
        return FALSE;
    }

    if (msg == WM_MOUSEWHEEL) {
        int delta = (int)(short)HIWORD(*pwParam);
        if (delta != 0 && *(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_PAUSE_FLAG) == 0u) {
            uint16_t wb = (delta > 0) ? CTRL_BIND_WHEEL_UP : CTRL_BIND_WHEEL_DOWN;
            int act = find_fp_action_for_bind(wb);
            if (act >= 0) {
                if (act == FP_ACT_HELMET_TOGGLE) {
                    walk3d_toggle_helmet();
                } else if (act != FP_ACT_WEAPON_WHEEL) {
                    DWORD sc = fp_act_slot_sc(act);
                    walk3d_dispatch_sc(sc, FALSE);
                    walk3d_dispatch_sc(sc, TRUE);
                }
            } else if (binds[FP_ACT_WEAPON_WHEEL] == CTRL_BIND_WHEEL_BOTH) {
                walk3d_cycle_weapon((delta > 0) ? -1 : +1);
            }
        }
        *out_res = 0;
        return TRUE;
    }

    if (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) {
        BOOL is_sys = (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP);
        BOOL is_up  = (msg == WM_KEYUP     || msg == WM_SYSKEYUP);
        if (is_sys && *pwParam == VK_F4)
            return FALSE;

        uint16_t orig_sc = (uint16_t)(((DWORD)*plParam >> 16) & 0x1FFu);
        uint16_t raw_sc  = controls_extract_key_scancode(*pwParam, *plParam);
        if (raw_sc == 0x001u || *pwParam == VK_ESCAPE)
            return FALSE;

        uint16_t sc = alias_right_key_scancode_fp(raw_sc);
        if (sc != orig_sc)
            *plParam = (LPARAM)(((DWORD)*plParam & ~0x01FF0000u) | ((DWORD)sc << 16));

        int act = find_fp_action_for_bind(sc);
        if (act == FP_ACT_HELMET_TOGGLE) {
            if (!is_up && (((DWORD)*plParam & 0x40000000u) == 0u))
                walk3d_toggle_helmet();
            *out_res = 0;
            return TRUE;
        }
        if (act < 0) {
            *out_res = 0;
            return TRUE;
        }
        if (unpaused) {
            int move_dir = walk3d_move_dir_for_fp_act(act);
            if (move_dir >= 0) {
                if (!is_up)
                    g_w3d_move_held[move_dir] = TRUE;
                else if (walk3d_on_move_key_up(move_dir, out_res))
                    return TRUE;
            } else if (act == FP_ACT_CLIMB && is_up && walk3d_on_climb_key_up(out_res)) {
                return TRUE;
            }
        }
        if (is_sys) {
            walk3d_dispatch_sc((DWORD)sc, is_up);
            *out_res = 0;
            return TRUE;
        }
    }

    return FALSE;
}

static void dispatch_extra_mouse_btn(HWND hwnd, int btn, BOOL is_up)
{
    if (btn < 3 || btn >= CTRL_MOUSE_BTN_COUNT)
        return;

    if (G_GAME_MODE == 0u) {
        if (!is_walk3d_gameplay_active() || g_cfg.fp_profile == CTRL_PROFILE_CLASSIC)
            return;
        BOOL unpaused = (*(const volatile DWORD *)(g_walk3d_base + WALK3D_RVA_PAUSE_FLAG) == 0u);
        LRESULT dummy = 0;
        if (is_up) {
            if (g_fp_mouse_btn_active[btn] >= 0) {
                int act = g_fp_mouse_btn_active[btn];
                g_fp_mouse_btn_active[btn] = -1;
                if (unpaused) {
                    int move_dir = walk3d_move_dir_for_fp_act(act);
                    if (move_dir >= 0 && walk3d_on_move_key_up(move_dir, &dummy))
                        return;
                    if (act == FP_ACT_CLIMB && walk3d_on_climb_key_up(&dummy))
                        return;
                }
                if (act != FP_ACT_HELMET_TOGGLE && act != FP_ACT_WEAPON_WHEEL)
                    walk3d_dispatch_sc(fp_act_slot_sc(act), TRUE);
            }
        } else {
            int act = find_fp_action_for_bind(mouse_btn_index_to_bind(btn));
            if (act >= 0) {
                g_fp_mouse_btn_active[btn] = act;
                if (act == FP_ACT_HELMET_TOGGLE) {
                    walk3d_toggle_helmet();
                } else if (act != FP_ACT_WEAPON_WHEEL) {
                    if (unpaused) {
                        int move_dir = walk3d_move_dir_for_fp_act(act);
                        if (move_dir >= 0)
                            g_w3d_move_held[move_dir] = TRUE;
                    }
                    walk3d_dispatch_sc(fp_act_slot_sc(act), FALSE);
                }
            }
        }
        return;
    }

    if (!g_ctrl_set_loaded || !is_space_gameplay_active() || g_cfg.space_profile == CTRL_PROFILE_CLASSIC)
        return;

    LRESULT dummy = 0;
    if (is_up) {
        handle_mouse_button_up(hwnd, btn, &dummy);
    } else if (!energy_wheel_is_active()) {
        int act = find_action_for_bind(mouse_btn_index_to_bind(btn));
        activate_mouse_button_down(hwnd, btn, act, &dummy);
    }
}

BOOL controls_handle_wndproc_msg(HWND hwnd, UINT *pmsg, WPARAM *pwParam, LPARAM *plParam, LRESULT *out_res)
{
    if (!g_init)
        controls_config_init();
    if (!pmsg || !pwParam || !plParam || !out_res)
        return FALSE;
    ensure_walk3d_raw_input(hwnd);
    if (*pmsg == WM_INPUT)
        return handle_walk3d_raw_input(hwnd, *pwParam, *plParam, out_res);
    if (G_GAME_MODE == 0u) {
        g_manual_paused_by_wheel = FALSE;
        space_throttle_reset(hwnd, FALSE);
        if (energy_wheel_is_active())
            energy_wheel_cancel();
        return handle_walk3d_wndproc_msg(hwnd, pmsg, pwParam, plParam, out_res);
    }
    walk3d_reset_move_held();

    UINT msg = *pmsg;

    if (!g_ctrl_set_loaded || !is_space_gameplay_active()) {
        g_manual_paused_by_wheel = FALSE;
        space_throttle_reset(hwnd, FALSE);
        if (energy_wheel_is_active())
            energy_wheel_cancel();
        return FALSE;
    }

    if (msg == WM_TIMER) {
        space_throttle_on_timer(hwnd);
        return FALSE;
    }

    if (g_cfg.space_profile == CTRL_PROFILE_CLASSIC) {
        g_manual_paused_by_wheel = FALSE;
        if (energy_wheel_is_active())
            energy_wheel_cancel();
        if (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP || msg == WM_XBUTTONDBLCLK) {
            *out_res = TRUE;
            return TRUE;
        }
        if (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) {
            uint16_t orig_sc = (uint16_t)(((DWORD)*plParam >> 16) & 0x1FFu);
            uint16_t sc = controls_extract_key_scancode(*pwParam, *plParam);
            if (sc != orig_sc)
                *plParam = (LPARAM)(((DWORD)*plParam & ~0x01FF0000u) | ((DWORD)sc << 16));
            DWORD accel_sc = *(const volatile DWORD *)PV(k_parkan_addrs[SP_ACT_ACCEL]);
            DWORD decel_sc = *(const volatile DWORD *)PV(k_parkan_addrs[SP_ACT_DECEL]);
            if (sc == accel_sc || sc == decel_sc) {
                BOOL is_accel = (sc == accel_sc);
                BOOL is_up    = (msg == WM_KEYUP || msg == WM_SYSKEYUP);
                BOOL is_sys   = (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP);
                if (!is_up) {
                    BOOL is_repeat = (((DWORD)*plParam & 0x40000000u) != 0u);
                    space_throttle_set_bit(is_accel, 0x01u, TRUE);
                    if (is_repeat) {
                        *out_res = 0;
                        return TRUE;
                    }
                } else {
                    space_throttle_set_bit(is_accel, 0x01u, FALSE);
                }
                if (is_sys) {
                    dispatch_space_action(hwnd, is_accel ? SP_ACT_ACCEL : SP_ACT_DECEL, is_up, FALSE);
                    *out_res = 0;
                    return TRUE;
                }
            }
        }
        return FALSE;
    }

    if (msg == WM_MOUSEMOVE) {
        if (energy_wheel_is_active()) {
            energy_wheel_on_mouse_move((int)(short)LOWORD(*plParam), (int)(short)HIWORD(*plParam));
            *out_res = 0;
            return TRUE;
        }
        return FALSE;
    }

    if (msg == WM_LBUTTONUP)
        return handle_mouse_button_up(hwnd, 0, out_res);
    if (msg == WM_RBUTTONUP)
        return handle_mouse_button_up(hwnd, 1, out_res);
    if (msg == WM_MBUTTONUP)
        return handle_mouse_button_up(hwnd, 2, out_res);
    if (msg == WM_XBUTTONUP) {
        int btn = xbutton_wparam_to_btn(*pwParam);
        if (btn >= 3)
            handle_mouse_button_up(hwnd, btn, out_res);
        *out_res = TRUE;
        return TRUE;
    }

    if (energy_wheel_is_active() &&
        (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN ||
         msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDBLCLK || msg == WM_MBUTTONDBLCLK ||
         msg == WM_XBUTTONDOWN || msg == WM_XBUTTONDBLCLK ||
         msg == WM_MOUSEWHEEL)) {
        *out_res = (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONDBLCLK) ? (LRESULT)TRUE : 0;
        return TRUE;
    }

    if (msg == WM_LBUTTONDOWN) {
        int gx = (int)(short)LOWORD(*plParam);
        int gy = (int)(short)HIWORD(*plParam);
        BOOL manual_or_fs = (G_MANUAL_FLIGHT != 0u || G_FULLSCREEN_3D != 0u);
        int zone = manual_or_fs ? 19 : hit_test_cockpit_zone(gx, gy);
        if (!manual_or_fs && (zone == 21 || zone == 23)) {
            g_mouse_btn_active[0] = SP_ACT_MANUAL_FLIGHT;
            activate_manual_flight_from_cockpit();
            *out_res = 0;
            return TRUE;
        }
        if (zone == 19 || zone == -1) {
            int act = find_action_for_bind(CTRL_BIND_LMB);
            if (activate_mouse_button_down(hwnd, 0, act, out_res))
                return TRUE;
        }
        return FALSE;
    }

    if (msg == WM_RBUTTONDOWN) {
        int gx = (int)(short)LOWORD(*plParam);
        int gy = (int)(short)HIWORD(*plParam);
        BOOL manual_or_fs = (G_MANUAL_FLIGHT != 0u || G_FULLSCREEN_3D != 0u);
        int zone = manual_or_fs ? 19 : hit_test_cockpit_zone(gx, gy);
        if (!manual_or_fs && (zone == 20 || zone == 24))
            return FALSE;

        int act = find_action_for_bind(CTRL_BIND_RMB);
        if (activate_mouse_button_down(hwnd, 1, act, out_res))
            return TRUE;
        if (zone == 19) {
            *out_res = 0;
            return TRUE;
        }
        return FALSE;
    }

    if (msg == WM_MBUTTONDOWN || msg == WM_MBUTTONDBLCLK) {
        int act = find_action_for_bind(CTRL_BIND_MMB);
        return activate_mouse_button_down(hwnd, 2, act, out_res);
    }

    if (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONDBLCLK) {
        int btn = xbutton_wparam_to_btn(*pwParam);
        if (btn >= 3) {
            int act = find_action_for_bind(mouse_btn_index_to_bind(btn));
            activate_mouse_button_down(hwnd, btn, act, out_res);
        }
        *out_res = TRUE;
        return TRUE;
    }

    if (msg == WM_MOUSEWHEEL) {
        int delta = (int)(short)HIWORD(*pwParam);
        if (delta != 0) {
            uint16_t wb = (delta > 0) ? CTRL_BIND_WHEEL_UP : CTRL_BIND_WHEEL_DOWN;
            int act = find_action_for_bind(wb);
            if (act == SP_ACT_TOGGLE_HUD) {
                toggle_space_hud();
                *out_res = 0;
                return TRUE;
            }
            if (act == SP_ACT_MANUAL_FLIGHT) {
                toggle_space_manual_flight();
                *out_res = 0;
                return TRUE;
            }
            if (act >= 0 && act < 28) {
                dispatch_space_action(hwnd, act, FALSE, TRUE);
                *out_res = 0;
                return TRUE;
            }
        }
        return FALSE;
    }

    if (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) {
        uint16_t orig_sc = (uint16_t)(((DWORD)*plParam >> 16) & 0x1FFu);
        uint16_t raw_sc  = controls_extract_key_scancode(*pwParam, *plParam);
        uint16_t sc = alias_right_key_scancode(raw_sc);
        if (sc != orig_sc) {
            DWORD next_lp = ((DWORD)*plParam & ~0x01FF0000u) | ((DWORD)sc << 16);
            *plParam = (LPARAM)next_lp;
        }

        BOOL is_sys = (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP);
        BOOL is_up  = (msg == WM_KEYUP     || msg == WM_SYSKEYUP);

        if (is_sys && *pwParam == VK_F4) {
            g_manual_paused_by_wheel = FALSE;
            if (energy_wheel_is_active())
                energy_wheel_cancel();
            return FALSE;
        }

        if (energy_wheel_is_active() && !is_up && sc == 0x01u) {
            close_energy_wheel_with_manual(hwnd, FALSE);
            *out_res = 0;
            return TRUE;
        }

        int act = find_action_for_bind(sc);
        if (act == SP_ACT_ENG_WHEEL) {
            if (!is_up) {
                if ((((DWORD)*plParam & 0x40000000u) == 0u) && !energy_wheel_is_active())
                    open_energy_wheel_with_manual(hwnd);
            } else {
                if (energy_wheel_is_active())
                    close_energy_wheel_with_manual(hwnd, TRUE);
            }
            *out_res = 0;
            return TRUE;
        }
        if (act == SP_ACT_TOGGLE_HUD) {
            if (!is_up && (((DWORD)*plParam & 0x40000000u) == 0u))
                toggle_space_hud();
            *out_res = 0;
            return TRUE;
        }
        if (act == SP_ACT_MANUAL_FLIGHT) {
            if (!is_up && (((DWORD)*plParam & 0x40000000u) == 0u))
                toggle_space_manual_flight();
            *out_res = 0;
            return TRUE;
        }
        if (act == SP_ACT_ACCEL || act == SP_ACT_DECEL) {
            BOOL is_accel = (act == SP_ACT_ACCEL);
            uint8_t bit = (sc != raw_sc) ? 0x02u : 0x01u;
            if (!is_up) {
                BOOL is_repeat = (((DWORD)*plParam & 0x40000000u) != 0u);
                space_throttle_set_bit(is_accel, bit, TRUE);
                if (is_repeat) {
                    *out_res = 0;
                    return TRUE;
                }
            } else {
                space_throttle_set_bit(is_accel, bit, FALSE);
                if ((is_accel ? g_space_accel_mask : g_space_decel_mask) != 0u) {
                    *out_res = 0;
                    return TRUE;
                }
            }
        }

        if (is_sys && act >= 0) {
            if (act < 28)
                dispatch_space_action(hwnd, act, is_up, FALSE);
            *out_res = 0;
            return TRUE;
        }
    }

    return FALSE;
}

void controls_on_focus_lost(HWND hwnd)
{
    g_manual_paused_by_wheel = FALSE;
    space_throttle_reset(hwnd, TRUE);
    energy_wheel_cancel();
    if (g_cfg.space_profile != CTRL_PROFILE_CLASSIC)
        set_space_manual_flight(FALSE, FALSE);
    g_extra_capture_armed = FALSE;
    g_extra_capture_bind  = CTRL_BIND_NONE;
    g_di8_prev_extra_mask = 0u;
    for (int i = 0; i < RAW_EXTRA_MAX_DEVS; ++i)
        g_raw_extra_devs[i].prev_extra_mask = 0u;
    if (g_di8_mouse) {
        void **vt = *(void ***)g_di8_mouse;
        ((HRESULT (WINAPI *)(void *))vt[8])(g_di8_mouse); /* Unacquire */
    }
    for (int b = 0; b < CTRL_MOUSE_BTN_COUNT; ++b) {
        if (g_mouse_btn_active[b] >= 0) {
            int act = g_mouse_btn_active[b];
            g_mouse_btn_active[b] = -1;
            if (act != SP_ACT_ENG_WHEEL && act != SP_ACT_TOGGLE_HUD &&
                act != SP_ACT_MANUAL_FLIGHT && g_ctrl_set_loaded)
                dispatch_space_action(hwnd, act, TRUE, FALSE);
        }
    }
    for (int b = 0; b < CTRL_MOUSE_BTN_COUNT; ++b) {
        if (g_fp_mouse_btn_active[b] >= 0) {
            int act = g_fp_mouse_btn_active[b];
            g_fp_mouse_btn_active[b] = -1;
            if (act != FP_ACT_HELMET_TOGGLE && act != FP_ACT_WEAPON_WHEEL &&
                g_walk3d_base && g_walk3d_cfg_loaded) {
                walk3d_dispatch_sc(fp_act_slot_sc(act), TRUE);
            }
        }
    }
    if (g_walk3d_base && g_walk3d_cfg_loaded) {
        walk3d_reset_move_held();
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery((const void *)(g_walk3d_base + WR(0x163B40u)), &mbi, sizeof(mbi)) &&
            mbi.State == MEM_COMMIT) {
            *(volatile DWORD *)(g_walk3d_base + WR(0x163B40u)) = 0;
            *(volatile BYTE  *)(g_walk3d_base + WR(0x163B4Cu)) = 0;
            *(volatile BYTE  *)(g_walk3d_base + WR(0x163B50u)) = 0;
            *(volatile BYTE  *)(g_walk3d_base + WR(0x163B54u)) = 0;
            *(volatile BYTE  *)(g_walk3d_base + WR(0x163B58u)) = 0;
            *(volatile BYTE  *)(g_walk3d_base + WR(0x163B7Cu)) = 0;
            *(volatile BYTE  *)(g_walk3d_base + WR(0x163B80u)) = 0;
            *(volatile BYTE  *)(g_walk3d_base + WR(0x163B9Cu)) = 0;
        }
    }
}

void controls_apply_energy_mode(HWND hwnd, int mode_idx)
{
    if (!g_init)
        controls_config_init();
    if (mode_idx < 0 || mode_idx >= CLASSIC_ENERGY_COUNT)
        return;
    if (!g_ctrl_set_loaded || !is_space_gameplay_active())
        return;

    DWORD sc = *(const volatile DWORD *)PV(k_classic_energy_addrs[mode_idx]);
    ((FnParkanInput)PARKAN_ADDR_SPACE_INPUT)(hwnd, 0, (LPARAM)((sc << 16) | 0x80000000u));
}
