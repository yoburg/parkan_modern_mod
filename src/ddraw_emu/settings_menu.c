/*
 * Расширение системного Escape-меню PARKAN.EXE и нативное сабменю «Настройки».
 *
 * Патчит вход в функцию Escape-меню (0x004058D0), добавляет кнопку «Настройки»
 * с категориями (Видео, Аудио, Управление, Геймплей) и реализует в разделе «Видео»
 * выбор разрешения экрана (от 640x480 до 4K), соотношения сторон (4:3, 16:9, 21:9)
 * и режима отображения (Оконный, Оконный без рамок, Полноэкранный) с сохранением
 * в setting.ini и немедленным применением через NGI32.DLL / ddraw_emu.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "video_config.h"
#include "difficulty.h"
#include "controls_config.h"
#include "controls_hints.h"
#include "autosave.h"
#include "walk3d_wall_slide.h"
#include "walk3d_door_fix.h"
#include "ngi_fade_fix.h"
#include "cockpit_16x9.h"
#include "walk3d_16x9.h"
#include "walk3d_hires.h"
#include "space_hires.h"
#include "ngi_d3d9.h"
#include "winmm_fallback.h"
#include "game_ver.h"

#ifndef WM_XBUTTONDOWN
#define WM_XBUTTONDOWN   0x020Bu
#endif
#ifndef WM_XBUTTONUP
#define WM_XBUTTONUP     0x020Cu
#endif
#ifndef WM_XBUTTONDBLCLK
#define WM_XBUTTONDBLCLK 0x020Du
#endif

extern void   frame_interp_on_config_changed(void);

extern LPARAM cursor_fix_phys_to_game(HWND hwnd, LPARAM lParam);
extern BOOL   cursor_fix_clip_game_rect(const RECT *lpRect);
extern void   cursor_fix_patch_walk3d_iat(void);
extern void   cursor_fix_clear_focus_pause_pending(void);
extern void   ddraw_emu_refresh_present(void);
extern BOOL   ddraw_emu_capture_primary_rect(int x, int y, int w, int h, BYTE *out_buf, size_t cap);
extern void   ddraw_emu_restore_primary_rect(int x, int y, int w, int h, const BYTE *in_buf);
extern void   ddraw_emu_shift_primary_x(int dx);
extern void   ddraw_emu_shift_walk3d_overlay_bg_x(int dx);
extern void   ddraw_emu_clear_primary_wings(void);
extern BOOL   ddraw_emu_begin_walk3d_menu_overlay(void);
extern void   ddraw_emu_set_walk3d_overlay_rect(int x0, int y0, int x1, int y1);
extern void   ddraw_emu_set_walk3d_dim_save(BOOL dim);
extern void   ddraw_emu_set_in_credits(BOOL active);
extern void   ddraw_emu_end_walk3d_menu_overlay(BOOL restore_raw_and_present);
void          settings_menu_sync_audio_pause_cap(void);
void          settings_menu_patch_fonts(void);
void          settings_menu_patch_font_glyph_color(void *font_ptr, BYTE ch, BYTE bad_color);

/* --- Строки меню (Windows-1251 для RU, ASCII для ENG через LSTR) --- */
#define S_CANCEL         LSTR("\xCE\xF2\xEC\xE5\xED\xE8\xF2\xFC", "Cancel")
#define S_SAVE_GAME      LSTR("\xD1\xEE\xF5\xF0\xE0\xED\xE8\xF2\xFC \xC8\xE3\xF0\xF3", "Save Game")
#define S_NEW_GAME       LSTR("\xCD\xE0\xF7\xE0\xF2\xFC \xCD\xEE\xE2\xF3\xFE \xC8\xE3\xF0\xF3", "New Game")
#define S_LOAD_GAME      LSTR("\xC7\xE0\xE3\xF0\xF3\xE7\xE8\xF2\xFC \xC8\xE3\xF0\xF3", "Load Game")
#define S_CREDITS        LSTR("\xCE\xE1 \xC0\xE2\xF2\xEE\xF0\xE0\xF5", "Credits")
#define S_SETTINGS       LSTR("\xCD\xE0\xF1\xF2\xF0\xEE\xE9\xEA\xE8", "Settings")
#define S_QUIT_GAME      LSTR("\xC7\xE0\xEA\xEE\xED\xF7\xE8\xF2\xFC \xC8\xE3\xF0\xF3", "Quit Game")
#define S_RETRY          LSTR("\xCF\xEE\xE2\xF2\xEE\xF0\xE8\xF2\xFC \xD1\xED\xE0\xF7\xE0\xEB\xE0", "Retry")
#define S_SLOT_GAME_FMT  LSTR("\xC8\xC3\xD0\xC0 %d: %s", "GAME %d: %s")
#define S_SLOT_AUTO_FMT  LSTR("\xC0\xC2\xD2\xCE\xD1\xCE\xD5\xD0\xC0\xCD\xC5\xCD\xC8\xC5: %s", "AUTOSAVE: %s")

#define S_RESOLUTION     LSTR("\xD0\xE0\xE7\xF0\xE5\xF8\xE5\xED\xE8\xE5", "Resolution")
#define S_ASPECT         LSTR("\xD1\xEE\xEE\xF2\xED\xEE\xF8\xE5\xED\xE8\xE5 \xF1\xF2\xEE\xF0\xEE\xED", "Aspect Ratio")
#define S_MODE           LSTR("\xD0\xE5\xE6\xE8\xEC", "Display Mode")
#define S_MODE_WINDOWED  LSTR("\xCE\xEA\xEE\xED\xED\xFB\xE9", "Windowed")
#define S_MODE_BORDERLESS LSTR("\xCE\xEA\xEE\xED\xED\xFB\xE9 \xE1\xE5\xE7 \xF0\xE0\xEC\xEE\xEA", "Borderless")
#define S_MODE_FULLSCREEN LSTR("\xCF\xEE\xEB\xED\xEE\xFD\xEA\xF0\xE0\xED\xED\xFB\xE9", "Fullscreen")
#define S_RENDER         LSTR("\xD0\xE5\xED\xE4\xE5\xF0", "Renderer")
#define S_RENDER_SW      "Software (Nikita)"
#define S_RENDER_D3D9    "Hardware (D3D9)"
#define S_SSAA           "SSAA"
#define S_FPS_CAP        LSTR("\xD7\xE0\xF1\xF2\xEE\xF2\xE0 \xEA\xE0\xE4\xF0\xEE\xE2", "Frame Rate")
#define S_FPS_GAME_SPEED LSTR("\xCA\xE0\xEA \xF1\xEA\xEE\xF0\xEE\xF1\xF2\xFC \xE8\xE3\xF0\xFB", "Match Game Speed")
#define S_GAMMA          LSTR("\xC3\xE0\xEC\xEC\xE0", "Gamma")
#define S_APPLY          LSTR("\xCF\xF0\xE8\xEC\xE5\xED\xE8\xF2\xFC", "Apply")
#define S_BACK           LSTR("\xCD\xE0\xE7\xE0\xE4", "Back")
#define S_CAT_VIDEO      LSTR("\xC2\xE8\xE4\xE5\xEE", "Video")
#define S_CAT_AUDIO      LSTR("\xC0\xF3\xE4\xE8\xEE", "Audio")
#define S_CAT_CONTROLS   LSTR("\xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5", "Controls")
#define S_CAT_DIFFICULTY LSTR("\xD1\xEB\xEE\xE6\xED\xEE\xF1\xF2\xFC", "Difficulty")
#define S_CAT_GAMEPLAY   LSTR("\xC3\xE5\xE9\xEC\xEF\xEB\xE5\xE9", "Gameplay")
#define S_VOL_MASTER     LSTR("\xCE\xE1\xF9\xE0\xFF \xE3\xF0\xEE\xEC\xEA\xEE\xF1\xF2\xFC", "Master Volume")
#define S_VOL_PAUSE      LSTR("\xCE\xE1\xF9\xE0\xFF \xE3\xF0\xEE\xEC\xEA\xEE\xF1\xF2\xFC (\xEF\xE0\xF3\xE7\xE0)", "Master Volume (Pause)")
#define S_VOL_MUSIC      LSTR("\xC3\xF0\xEE\xEC\xEA\xEE\xF1\xF2\xFC \xEC\xF3\xE7\xFB\xEA\xE8", "Music Volume")
#define S_VOL_EFFECTS    LSTR("\xC3\xF0\xEE\xEC\xEA\xEE\xF1\xF2\xFC \xFD\xF4\xF4\xE5\xEA\xF2\xEE\xE2", "Effects Volume")
#define S_VOL_VIDEO      LSTR("\xC3\xF0\xEE\xEC\xEA\xEE\xF1\xF2\xFC \xE2\xE8\xE4\xE5\xEE\xF0\xEE\xEB\xE8\xEA\xEE\xE2", "Video Volume")
#define S_DIFF_SPACE_IN  LSTR("\xCF\xEE\xEB\xF3\xF7\xE0\xE5\xEC\xFB\xE9 \xF3\xF0\xEE\xED (\xEA\xEE\xF1\xEC\xEE\xF1)", "Incoming Damage (Space)")
#define S_DIFF_SPACE_OUT LSTR("\xCD\xE0\xED\xEE\xF1\xE8\xEC\xFB\xE9 \xF3\xF0\xEE\xED (\xEA\xEE\xF1\xEC\xEE\xF1)", "Outgoing Damage (Space)")
#define S_DIFF_WALK_IN   LSTR("\xCF\xEE\xEB\xF3\xF7\xE0\xE5\xEC\xFB\xE9 \xF3\xF0\xEE\xED (\xEF\xE5\xF8\xE8\xE9)", "Incoming Damage (On Foot)")
#define S_DIFF_WALK_OUT  LSTR("\xCD\xE0\xED\xEE\xF1\xE8\xEC\xFB\xE9 \xF3\xF0\xEE\xED (\xEF\xE5\xF8\xE8\xE9)", "Outgoing Damage (On Foot)")
#define S_DIFF_PIRATE_COUNT   LSTR("\xCA\xEE\xEB\xE8\xF7\xE5\xF1\xF2\xE2\xEE \xEF\xE8\xF0\xE0\xF2\xEE\xE2", "Pirate Count")
#define S_DIFF_PIRATE_ARRIVAL LSTR("\xC7\xE0\xF1\xE0\xE4\xE0 \xEF\xE8\xF0\xE0\xF2\xEE\xE2 \xE2 \xED\xEE\xE2\xEE\xE9 \xF1\xE8\xF1\xF2\xE5\xEC\xE5", "Pirate Ambush in New System")
#define S_TOGGLE_OFF          LSTR("\xC2\xFB\xEA\xEB", "Off")
#define S_TOGGLE_ON           LSTR("\xC2\xEA\xEB", "On")
#define S_DIFF_RES_DROP       LSTR("\xC2\xFB\xEF\xE0\xE4\xE5\xED\xE8\xE5 \xF0\xE5\xF1\xF3\xF0\xF1\xEE\xE2", "Resource Drops")
#define S_DIFF_MISSION_REWARD LSTR("\xCD\xE0\xE3\xF0\xE0\xE4\xFB \xE7\xE0 \xEC\xE8\xF1\xF1\xE8\xE8", "Mission Rewards")
#define S_CTRL_SPACE        LSTR("\xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xE2 \xEA\xEE\xF1\xEC\xEE\xF1\xE5", "Space Controls")
#define S_CTRL_FIRST_PERSON LSTR("\xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xEE\xF2 1 \xEB\xE8\xF6\xE0", "First-Person Controls")
#define S_CTRL_TAB_CLASSIC  LSTR("\xCA\xEB\xE0\xF1\xF1\xE8\xF7\xE5\xF1\xEA\xEE\xE5", "Classic")
#define S_CTRL_TAB_MODERN   LSTR("\xD1\xEE\xE2\xF0\xE5\xEC\xE5\xED\xED\xEE\xE5", "Modern")
#define S_CTRL_TAB_CUSTOM   LSTR("\xCF\xEE\xEB\xFC\xE7\xEE\xE2\xE0\xF2\xE5\xEB\xFC\xF1\xEA\xEE\xE5", "Custom")
#define S_CTRL_RESET_DEFAULTS LSTR("\xC2\xE5\xF0\xED\xF3\xF2\xFC \xF3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5 \xEF\xEE \xF3\xEC\xEE\xEB\xF7\xE0\xED\xE8\xFE", "Reset Controls to Defaults")
#define S_SEC_FLIGHT_RU     "\xCF\xEE\xEB\xE5\xF2"
#define S_SEC_INFO_RU       "\xC8\xED\xF4\xEE\xF0\xEC\xE0\xF6\xE8\xFF"
#define S_SEC_ENERGY_RU     "\xD0\xE0\xF1\xEF\xF0\xE5\xE4\xE5\xEB\xE5\xED\xE8\xE5 \xFD\xED\xE5\xF0\xE3\xE8\xE8"
#define S_TOGGLE_HUD        LSTR("\xD1\xEA\xF0\xFB\xF2\xFC \xE8\xED\xF2\xE5\xF0\xF4\xE5\xE9\xF1", "Toggle HUD")
#define S_ENG_WHEEL         LSTR("\xCA\xEE\xEB\xE5\xF1\xEE \xF0\xE0\xF1\xEF\xF0\xE5\xE4\xE5\xEB\xE5\xED\xE8\xFF", "Energy Wheel")
#define S_MANUAL_FLIGHT     LSTR("\xD0\xF3\xF7\xED\xEE\xE5 \xF3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5", "Manual Flight")
#define S_BIND_PRESS_KEY    LSTR("\xCD\xE0\xE6\xEC\xE8\xF2\xE5 \xEA\xEB\xE0\xE2\xE8\xF8\xF3...", "Press a key...")

#define S_SENS_FP           LSTR("\xD7\xF3\xE2\xF1\xF2\xE2\xE8\xF2\xE5\xEB\xFC\xED\xEE\xF1\xF2\xFC \xEC\xFB\xF8\xE8 \xEE\xF2 1 \xEB\xE8\xF6\xE0", "First-Person Mouse Sensitivity")
#define S_SPACE_FPS         LSTR("\xD1\xEA\xEE\xF0\xEE\xF1\xF2\xFC \xE8\xE3\xF0\xFB \xE2 \xEA\xEE\xF1\xEC\xEE\xF1\xE5", "Space Game Speed")
#define S_WALK3D_FPS        LSTR("\xD1\xEA\xEE\xF0\xEE\xF1\xF2\xFC \xE8\xE3\xF0\xFB \xEE\xF2 1 \xEB\xE8\xF6\xE0", "First-Person Speed")
#define S_TICKS_FMT         LSTR("%2d \xF2\xE8\xEA/\xF1", "%2d t/s")
#define S_INFO_SPACE_FPS    LSTR("\xCA\xEE\xF1\xEC\xE8\xF7\xE5\xF1\xEA\xE8\xE9 \xF0\xE5\xE6\xE8\xEC \xE2 \xEF\xE5\xF0\xE2\xEE\xEC \xE8\xE7\xE4\xE0\xED\xE8\xE8 \xF0\xE0\xE1\xEE\xF2\xE0\xEB \xED\xE0 16 \xF2\xE8\xEA\xE0\xF5 \xE2 \xF1\xE5\xEA\xF3\xED\xE4\xF3, \xE2 \xEE\xF1\xF2\xE0\xEB\xFC\xED\xFB\xF5 \xED\xE0 22 \xF2\xE8\xEA\xE0\xF5 \xE2 \xF1\xE5\xEA\xF3\xED\xE4\xF3.", "Space mode ran at 16 ticks per second in the First Edition, and at 22 ticks per second in other editions.")
#define S_INFO_WALK3D_FPS   LSTR("\xD0\xE5\xE6\xE8\xEC \xEE\xF2 \xEF\xE5\xF0\xE2\xEE\xE3\xEE \xEB\xE8\xF6\xE0 \xF0\xE0\xE1\xEE\xF2\xE0\xEB \xED\xE0 35 \xF2\xE8\xEA\xE0\xF5 \xE2 \xF1\xE5\xEA\xF3\xED\xE4\xF3 \xE2 \xEF\xE5\xF0\xE2\xEE\xEC, \xE2\xF2\xEE\xF0\xEE\xEC, \xE7\xEE\xEB\xEE\xF2\xEE\xEC \xE8\xE7\xE4\xE0\xED\xE8\xFF\xF5 \xE8 GOG (ENG), \xE2 GOG (RU) \xE8 Steam - \xED\xE0 25 \xF2\xE8\xEA\xE0\xF5 \xE2 \xF1\xE5\xEA\xF3\xED\xE4\xF3.", "First-person mode ran at 35 ticks per second in the First, Second, Gold, and GOG (ENG) editions, and at 25 ticks per second in GOG (RU) and Steam.")
#define S_INFO_OK           LSTR("\xCE\xCA", "OK")
#define S_FP_FORWARD_RU        "\xC2\xEF\xE5\xF0\xE5\xE4"
#define S_FP_BACKWARD_RU       "\xCD\xE0\xE7\xE0\xE4"
#define S_FP_LEFT_RU           "\xC2\xEB\xE5\xE2\xEE"
#define S_FP_RIGHT_RU          "\xC2\xEF\xF0\xE0\xE2\xEE"
#define S_FP_CROUCH_RU         "\xC2\xF1\xF2\xE0\xF2\xFC/\xCB\xE5\xF7\xFC"
#define S_FP_CLIMB_RU          "\xCF\xEE\xE4\xED\xE8\xEC\xE0\xF2\xFC\xF1\xFF \xEF\xEE \xF1\xF2\xE5\xED\xE5"
#define S_FP_FIRE_PRIMARY_RU   "\xC1\xE0\xE7\xEE\xE2\xEE\xE5 \xEE\xF0\xF3\xE6\xE8\xE5 (\xEB\xE0\xE7\xE5\xF0)"
#define S_FP_FIRE_SECONDARY_RU "\xC4\xEE\xEF\xEE\xEB\xED\xE8\xF2\xE5\xEB\xFC\xED\xEE\xE5 \xEE\xF0\xF3\xE6\xE8\xE5"
#define S_FP_WEAPON_1_RU       "\xC0\xE2\xF2\xEE\xEC\xE0\xF2\xE8\xF7\xE5\xF1\xEA\xE0\xFF \xEF\xF3\xF8\xEA\xE0"
#define S_FP_WEAPON_2_RU       "\xD0\xE0\xEA\xE5\xF2\xED\xE0\xFF \xF3\xF1\xF2\xE0\xED\xEE\xE2\xEA\xE0"
#define S_FP_WEAPON_3_RU       "\xD1\xEF\xE5\xF6. \xD0\xE0\xEA\xE5\xF2\xED\xE0\xFF \xF3\xF1\xF2\xE0\xED\xEE\xE2\xEA\xE0"
#define S_FP_WEAPON_WHEEL_RU   "\xCF\xF0\xEE\xEA\xF0\xF3\xF2\xEA\xE0 \xE4\xEE\xEF\xEE\xEB\xED\xE8\xF2\xE5\xEB\xFC\xED\xEE\xE3\xEE \xEE\xF0\xF3\xE6\xE8\xFF"
#define S_FP_CROSSHAIR_RU      "\xC2\xEA\xEB/\xC2\xFB\xEA\xEB \xEF\xF0\xE8\xF6\xE5\xEB"
#define S_FP_BINOCULARS_RU     "\xC1\xE8\xED\xEE\xEA\xEB\xFC"
#define S_FP_HELMET_OFF_RU     "\xD0\xE5\xE6\xE8\xEC \xE1\xE5\xE7 \xF8\xEB\xE5\xEC\xE0"
#define S_FP_HELMET_ON_RU      "\xD0\xE5\xE6\xE8\xEC \xE2 \xF8\xEB\xE5\xEC\xE5"
#define S_FP_HELMET_TOGGLE_RU  "\xCF\xE5\xF0\xE5\xEA\xEB\xFE\xF7\xE5\xED\xE8\xE5 \xF0\xE5\xE6\xE8\xEC\xE0 \xE2 \xF8\xEB\xE5\xEC\xE5/\xE1\xE5\xE7 \xF8\xEB\xE5\xEC\xE0"
#define S_FP_PAUSE_RU          "\xCF\xE0\xF3\xE7\xE0"
#define S_KEY_LMB_RU           "\xCB\xCA\xCC"
#define S_KEY_RMB_RU           "\xCF\xCA\xCC"
#define S_KEY_WHEEL_BOTH       LSTR("\xCA\xEE\xEB\xE5\xF1\xE8\xEA\xEE \xEC\xFB\xF8\xE8", "Mouse Wheel")

/* --- Адреса глобальных переменных и внутренних функций PARKAN.EXE --- */
#define G_SPRITES        ((void **)PV(0x0044F460u))
#define G_FONT_HI        (*(void **)PV(0x0049E440u))
#define G_FONT_NORM      (*(void **)PV(0x004AA408u))
#define G_MAIN_HDC       (*(HDC *)PV(0x00469B58u))
#define G_MAIN_HWND      (*(HWND *)PV(0x004A6A94u))
#define G_HCURSOR        (*(HCURSOR *)PV(0x004A6B0Cu))

#define G_DEAD_FLAG      (*(volatile BYTE *)PV(0x004A6A90u))
#define G_QUIT_FLAG      (*(volatile BYTE *)PV(0x004AA4B4u))
#define G_IN_WALK3D      (*(volatile DWORD *)PV(0x004AA484u))
#define G_MANUAL_FLIGHT  (*(volatile DWORD *)PV(0x004AA520u))
#define G_WALK3D_FLAG2   (*(volatile DWORD *)PV(0x004A7A04u))
#define G_FLAG_AA44C     (*(volatile DWORD *)PV(0x004AA44Cu))
#define G_MENU_HOVER     (*(volatile DWORD *)PV(0x004AA504u))
#define G_CD_ENABLED     (*(volatile DWORD *)PV(0x0044A77Cu))
#define G_ACTIVE_SND     (*(volatile DWORD *)PV(0x004AA460u))
#define G_SND_HANDLES    ((DWORD *)PV(0x004AA170u))
#define G_IDLE_SND       (*(volatile DWORD *)PV(0x004AA190u))
#define G_ENG_SND_A      (*(volatile DWORD *)PV(0x004AA4D0u))
#define G_ENG_SND_B      (*(volatile DWORD *)PV(0x0049E014u))
#define G_ENG_SPEED_FLAG (*(volatile DWORD *)PV(0x0049D9A4u))
#define G_GAME_SPEED     (*(volatile DWORD *)PV(0x004A5D48u))
#define G_PAUSE_DATA_PTR (*(volatile DWORD *)PV(0x004AA194u))
#define G_USE_49E420     (*(volatile BYTE *)PV(0x0049E420u))
#define G_PAUSE_SAVE_S   (*(volatile DWORD *)PV(0x00498180u))
#define G_PAUSE_VAL_DB90 (*(volatile DWORD *)PV(0x0049DB90u))
#define G_PAUSE_VAL_A550 (*(volatile DWORD *)PV(0x004AA550u))
#define G_SAVING_AA540   (*(volatile DWORD *)PV(0x004AA540u))
#define G_FLAG_AA4C4     (*(volatile DWORD *)PV(0x004AA4C4u))
#define G_FLAG_AA4B0     (*(volatile DWORD *)PV(0x004AA4B0u))
#define G_FLAG_AA4F4     (*(volatile DWORD *)PV(0x004AA4F4u))
#define G_FLAG_AA4DC     (*(volatile DWORD *)PV(0x004AA4DCu))
#define G_FLAG_A6558     (*(volatile DWORD *)PV(0x004A6558u))
#define G_HUD_VRT1       (*(void **)PV(0x004AA4A8u))
#define G_HUD_SPR1       (*(void **)PV(0x0049E13Cu))
#define G_HUD_VRT2       (*(void **)PV(0x004AA4ACu))
#define G_HUD_SPR2       (*(void **)PV(0x0049E140u))
#define G_CLR_VRT        (*(void **)PV(0x004AA494u))
#define G_CLR_X0         (*(int *)PV(0x0049DBB8u))
#define G_CLR_Y0         (*(int *)PV(0x0049DBC4u))
#define G_CLR_X1         (*(int *)PV(0x00469BC0u))
#define G_CLR_Y1         (*(int *)PV(0x00469BC4u))
#define G_FLAG_AA564     (*(volatile DWORD *)PV(0x004AA564u))
#define G_MOUSE_X        (*(volatile DWORD *)PV(0x0049E028u))
#define G_MOUSE_Y        (*(volatile DWORD *)PV(0x0049E02Cu))
#define G_MOUSE_X2       (*(volatile DWORD *)PV(0x004AA524u))
#define G_MOUSE_Y2       (*(volatile DWORD *)PV(0x004AA528u))
#define G_SYS_CUR        (*(volatile DWORD *)PV(0x0049D998u))
#define G_CD_TRACKS      ((BYTE *)PV(0x00471D1Cu))
#define G_CD_REMAP       ((DWORD *)PV(0x0044A7F8u))
#define G_CD_MSG         (*(volatile DWORD *)PV(0x0044AE58u))
#define G_RES_LIB_49E434 (*(void **)PV(0x0049E434u))
#define G_MODE_44A7E8    (*(volatile DWORD *)PV(0x0044A7E8u))
#define G_FLAG_44A810    (*(volatile DWORD *)PV(0x0044A810u))
#define G_FLAG_44A7F0    (*(volatile DWORD *)PV(0x0044A7F0u))
#define G_SPACE_AMB_SND  (*(volatile DWORD *)PV(0x004AA1E8u))
#define G_FLAG_AA448     (*(volatile DWORD *)PV(0x004AA448u))
#define G_FLAG_AA470     (*(volatile DWORD *)PV(0x004AA470u))
#define G_UNIV_TIME      (*(volatile DWORD *)PV(0x00498164u))

typedef void  (__cdecl *FnStopSound)(DWORD h);
typedef void  (__cdecl *FnPlaySoundLoop)(DWORD h, DWORD loop);
typedef void  (__cdecl *FnFreeWorld)(DWORD p);
typedef void  (__cdecl *FnCleanupState)(void);
typedef void  (__cdecl *FnLoadSector)(const char *name);
typedef void  (__cdecl *FnSetSpeed)(DWORD s);
typedef void  (__cdecl *FnSaveMenu)(void);
typedef int   (__cdecl *FnLoadMenu)(void);
typedef int   (__cdecl *FnPickSaveSlot)(int mode);
typedef int   (__cdecl *FnParkanChdir)(const char *path);
typedef void  (__cdecl *FnCopyInvFiles)(const char *dst);
typedef void  (__cdecl *FnDelInvFiles)(void);
typedef void  (__cdecl *FnPostLoad)(void);
typedef void  (__cdecl *FnPlayCdTrack)(int cmd, DWORD p1, DWORD p2, int p3);
typedef void  (__cdecl *FnAfterLoad)(void);
typedef void  (__cdecl *FnShowCredits)(void);
typedef void  (__cdecl *FnRedraw3D)(int flag);
typedef void  (__cdecl *FnClear3dVrt)(DWORD val);
typedef int   (__cdecl *FnPollMusic)(void);
typedef void  (__cdecl *FnHandleMci)(HWND hwnd, DWORD msg);
typedef void  (__cdecl *FnFlushInput)(void);

#define fn_stop_sound     ((FnStopSound)PV(0x00437890u))
#define fn_play_sound_loop ((FnPlaySoundLoop)PV(0x00437830u))
#define fn_free_world     ((FnFreeWorld)PV(0x004378A0u))
#define fn_cleanup_state  ((FnCleanupState)PV(0x00424E00u))
#define fn_load_sector    ((FnLoadSector)PV(0x004067B0u))
#define fn_set_speed      ((FnSetSpeed)PV(0x00432D10u))
#define fn_save_menu      ((FnSaveMenu)PV(0x00406440u))
#define fn_load_menu      ((FnLoadMenu)PV(0x00406A70u))
#define fn_pick_save_slot ((FnPickSaveSlot)PV(0x00406E20u))
#define fn_parkan_chdir   ((FnParkanChdir)PV(0x00438580u))
#define fn_copy_inv_files ((FnCopyInvFiles)PV(0x00406D60u))
#define fn_del_inv_files  ((FnDelInvFiles)PV(0x00406B50u))
#define fn_post_load      ((FnPostLoad)PV(0x00424660u))
#define fn_play_cd_track  ((FnPlayCdTrack)PV(0x00434B60u))
#define fn_after_load     ((FnAfterLoad)PV(0x004068B0u))
#define fn_show_credits   ((FnShowCredits)PV(0x00434FD0u))
#define fn_redraw_3d      ((FnRedraw3D)PV(0x004342B0u))
#define fn_clear_3d_vrt   ((FnClear3dVrt)PV(0x00434700u))
#define fn_poll_music     ((FnPollMusic)PV(0x0041F070u))
#define fn_handle_mci     ((FnHandleMci)PV(0x0041EF10u))
#define fn_flush_input    ((FnFlushInput)PV(0x00405880u))

/* --- Функции NGI32.DLL --- */
typedef struct {
    void * (__stdcall *rsOpenLib)(const char *path, int flags);
    void * (__stdcall *rsLoad)(void *lib, int idx);
    void   (__stdcall *rsCloseLib)(void *lib);
    void * (__stdcall *vrtBind)(HDC hdc, int x, int y, int w, int h, int flags);
    void   (__stdcall *vrtRectangle)(void *vrt, int color, int x0, int y0, int x1, int y1);
    void   (__stdcall *vrtSetOrigin)(void *vrt, int ox, int oy);
    void   (__stdcall *vrtPutNgb)(void *vrt, void *ngb);
    void   (__stdcall *vrtTextOut)(void *vrt, void *font, const char *str, int len, int x, int y);
    void   (__stdcall *vrtFlush)(void *vrt);
    void   (__stdcall *vrtUnbind)(void *vrt);
    void   (__stdcall *ngiFree)(void *ptr);
    void   (__stdcall *ngiShiftNgbOrigin)(void *ngb, int dx, int dy);
    void   (__stdcall *ngiSetPalette)(int start, int count_or_flags, const void *pal);
    const PALETTEENTRY *(__stdcall *ngiGetPalette)(void);
    int    (__stdcall *ngiStrLength)(void *font, const char *str, int len);
} NgiApi;

static BOOL load_ngi_api(NgiApi *api)
{
    HMODULE ngi = GetModuleHandleA("NGI32.DLL");
    if (!ngi)
        ngi = GetModuleHandleA("ngi32.dll");
    if (!ngi)
        return FALSE;

    api->rsOpenLib         = (void *(__stdcall *)(const char *, int))GetProcAddress(ngi, "rsOpenLib");
    api->rsLoad            = (void *(__stdcall *)(void *, int))GetProcAddress(ngi, "rsLoad");
    api->rsCloseLib        = (void  (__stdcall *)(void *))GetProcAddress(ngi, "rsCloseLib");
    api->vrtBind           = (void *(__stdcall *)(HDC, int, int, int, int, int))GetProcAddress(ngi, "vrtBind");
    api->vrtRectangle      = (void  (__stdcall *)(void *, int, int, int, int, int))GetProcAddress(ngi, "vrtRectangle");
    api->vrtSetOrigin      = (void  (__stdcall *)(void *, int, int))GetProcAddress(ngi, "vrtSetOrigin");
    api->vrtPutNgb         = (void  (__stdcall *)(void *, void *))GetProcAddress(ngi, "vrtPutNgb");
    api->vrtTextOut        = (void  (__stdcall *)(void *, void *, const char *, int, int, int))GetProcAddress(ngi, "vrtTextOut");
    api->vrtFlush          = (void  (__stdcall *)(void *))GetProcAddress(ngi, "vrtFlush");
    api->vrtUnbind         = (void  (__stdcall *)(void *))GetProcAddress(ngi, "vrtUnbind");
    api->ngiFree           = (void  (__stdcall *)(void *))GetProcAddress(ngi, "ngiFree");
    api->ngiShiftNgbOrigin = (void  (__stdcall *)(void *, int, int))GetProcAddress(ngi, "ngiShiftNgbOrigin");
    api->ngiSetPalette     = (void  (__stdcall *)(int, int, const void *))GetProcAddress(ngi, "ngiSetPalette");
    api->ngiGetPalette     = (const PALETTEENTRY *(__stdcall *)(void))GetProcAddress(ngi, "ngiGetPalette");
    api->ngiStrLength      = (int   (__stdcall *)(void *, const char *, int))GetProcAddress(ngi, "ngiStrLength");

    return api->rsOpenLib && api->rsLoad && api->rsCloseLib &&
           api->vrtBind && api->vrtRectangle && api->vrtSetOrigin &&
           api->vrtPutNgb && api->vrtTextOut && api->vrtFlush &&
           api->vrtUnbind && api->ngiFree && api->ngiShiftNgbOrigin &&
           api->ngiGetPalette;
}

static int measure_ngi_text(const NgiApi *ngi, void *font, const char *str, int len)
{
    if (ngi->ngiStrLength && font && str && len > 0)
        return ngi->ngiStrLength(font, str, len);
    return len * 6;
}

typedef enum {
    WALK3D_ACT_NONE = 0,
    WALK3D_ACT_LOAD_SLOT = 1,
    WALK3D_ACT_NEW_GAME = 2,
    WALK3D_ACT_QUIT = 3
} Walk3dPendingAction;

static BOOL                g_menu_active = FALSE;
static BOOL                g_menu_in_walk3d = FALSE;
static int                 g_menu_xoff = 0;
static BOOL                g_walk3d_aspect_changed = FALSE;
static void               *g_menu_pause_vrt = NULL;
static BOOL                g_in_walker_game = FALSE;
static Walk3dPendingAction g_walk3d_pending_action = WALK3D_ACT_NONE;
static int                 g_walk3d_pending_slot = -1;
static DWORD               g_walk3d_paused_ms = 0;

static int get_menu_xoff(BOOL in_walk3d)
{
    if (in_walk3d)
        return walk3d_16x9_get_xoff();
    return cockpit_16x9_is_wide_surface() ? cockpit_16x9_get_xoff() : 0;
}

static void center_vrt_for_menu(void *vrt, int xoff)
{
    if (vrt && xoff != 0)
        *(int *)((BYTE *)vrt + ngi_vrt_off_x()) -= xoff;
}

static int hit_test_rects(int x, int y, const RECT *rects)
{
    for (int i = 0; rects[i].left >= 0; ++i) {
        if (x >= rects[i].left && x <= rects[i].right &&
            y >= rects[i].top  && y <= rects[i].bottom)
            return i;
    }
    return -1;
}

static void poll_non_input_messages(void)
{
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0x00FFu, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            PostQuitMessage((int)msg.wParam);
            break;
        }
        DispatchMessageA(&msg);
    }
    PeekMessageA(&msg, NULL, 0, 0, PM_NOREMOVE);
}

static void poll_cd_music(HWND hwnd)
{
    if (g_menu_in_walk3d)
        return;
    if (fn_poll_music() == -1 && G_CD_ENABLED != 0)
        fn_handle_mci(hwnd, G_CD_MSG);
}

static void format_resolution_row(const VideoConfig *cfg, char *out, size_t cap)
{
    int idx = video_config_find_res_index(cfg->width, cfg->height);
    const VideoResolution *r = video_config_get_res(idx);
    if (r->width == cfg->width && r->height == cfg->height && r->tag_cp1251) {
        _snprintf_s(out, cap, _TRUNCATE, "%s: %lux%lu (%s)", S_RESOLUTION,
                    (unsigned long)cfg->width, (unsigned long)cfg->height, r->tag_cp1251);
    } else {
        _snprintf_s(out, cap, _TRUNCATE, "%s: %lux%lu", S_RESOLUTION,
                    (unsigned long)cfg->width, (unsigned long)cfg->height);
    }
}

static void format_aspect_row(const VideoConfig *cfg, char *out, size_t cap)
{
    const char *as = "4:3";
    if (cfg->aspect == VIDEO_ASPECT_16_9) as = "16:9";
    else if (cfg->aspect == VIDEO_ASPECT_21_9) as = "21:9";
    _snprintf_s(out, cap, _TRUNCATE, "%s: %s", S_ASPECT, as);
}

static void format_mode_row(const VideoConfig *cfg, char *out, size_t cap)
{
    const char *ms = S_MODE_WINDOWED;
    if (cfg->mode == VIDEO_MODE_BORDERLESS) ms = S_MODE_BORDERLESS;
    else if (cfg->mode == VIDEO_MODE_FULLSCREEN) ms = S_MODE_FULLSCREEN;
    _snprintf_s(out, cap, _TRUNCATE, "%s: %s", S_MODE, ms);
}

static void format_renderer_row(const VideoConfig *cfg, char *out, size_t cap)
{
    const char *rs = (cfg->renderer == VIDEO_RENDERER_SOFTWARE) ? S_RENDER_SW : S_RENDER_D3D9;
    _snprintf_s(out, cap, _TRUNCATE, "%s: %s", S_RENDER, rs);
}

static void format_ssaa_row(const VideoConfig *cfg, char *out, size_t cap)
{
    int shown = (cfg->renderer == VIDEO_RENDERER_SOFTWARE) ? 1 : cfg->ssaa;
    if (shown < 1 || shown > 4)
        shown = 1;
    _snprintf_s(out, cap, _TRUNCATE, "%s: %dx", S_SSAA, shown);
}

static void format_fps_row(const VideoConfig *cfg, char *out, size_t cap)
{
    int shown = video_config_get_effective_fps(cfg);
    if (shown <= 0)
        _snprintf_s(out, cap, _TRUNCATE, "%s: %s", S_FPS_CAP, S_FPS_GAME_SPEED);
    else
        _snprintf_s(out, cap, _TRUNCATE, "%s: %d", S_FPS_CAP, shown);
}

static void format_gamma_row(const VideoConfig *cfg, char *out, size_t cap)
{
    int shown = video_config_get_effective_gamma(cfg);
    _snprintf_s(out, cap, _TRUNCATE, "%s: %d.%02d", S_GAMMA, shown / 100, shown % 100);
}

static void step_settings_row(VideoConfig *staged, int row_1based, int dir)
{
    if (row_1based == 1) {
        int cnt = video_config_get_res_count();
        int idx = video_config_find_res_index(staged->width, staged->height);
        idx = (idx + dir + cnt) % cnt;
        const VideoResolution *r = video_config_get_res(idx);
        staged->width = r->width;
        staged->height = r->height;
    } else if (row_1based == 2) {
        int next = staged->aspect;
        for (int i = 0; i < VIDEO_ASPECT_COUNT; ++i) {
            next = (next + dir + VIDEO_ASPECT_COUNT) % VIDEO_ASPECT_COUNT;
            if (video_config_is_aspect_allowed(staged->renderer, next)) {
                staged->aspect = next;
                break;
            }
        }
    } else if (row_1based == 3) {
        staged->mode = (staged->mode + dir + VIDEO_MODE_COUNT) % VIDEO_MODE_COUNT;
    } else if (row_1based == 4) {
        staged->renderer = (staged->renderer + dir + VIDEO_RENDERER_COUNT) % VIDEO_RENDERER_COUNT;
        video_config_clamp_aspect(staged);
    } else if (row_1based == 5) {
        if (staged->renderer == VIDEO_RENDERER_D3D9) {
            int cur = (staged->ssaa >= 1 && staged->ssaa <= 4) ? staged->ssaa : 1;
            staged->ssaa = ((cur - 1 + dir + 4) % 4) + 1;
        }
    } else if (row_1based == 6) {
        if (staged->renderer == VIDEO_RENDERER_D3D9) {
            int cnt = video_config_get_fps_option_count();
            int idx = video_config_find_fps_index(staged->fps_cap);
            idx = (idx + dir + cnt) % cnt;
            staged->fps_cap = video_config_get_fps_option(idx);
        }
    } else if (row_1based == 7) {
        if (staged->renderer == VIDEO_RENDERER_D3D9) {
            int g = staged->gamma + dir * VIDEO_GAMMA_STEP;
            if (g > VIDEO_GAMMA_MAX)
                g = VIDEO_GAMMA_MIN;
            else if (g < VIDEO_GAMMA_MIN)
                g = VIDEO_GAMMA_MAX;
            staged->gamma = g;
        }
    }
}

static int hit_test_wide_panel(int mx, int my, int row_count)
{
    if (mx >= 465 && mx <= 560 && my >= 79 && my <= 93)
        return 11; /* Назад */
    for (int r = 1; r <= row_count; ++r) {
        int top = 113 + (r - 1) * 17;
        int bottom = 127 + (r - 1) * 17;
        if (mx >= 71 && mx <= 568 && my >= top && my <= bottom)
            return r;
    }
    return 0;
}

static void draw_panel_top_right_btn(const NgiApi *ngi, void *svrt, void **spr,
                                     int anim, BOOL hovered, const char *label)
{
    void *font = hovered ? G_FONT_HI : G_FONT_NORM;
    int len = (int)strlen(label);
    int w = measure_ngi_text(ngi, font, label, len);
    int tx = 465 + ((560 - 465 + 1) - w) / 2;
    if (!hovered)
        ngi->vrtPutNgb(svrt, spr[29 + anim]);
    ngi->vrtTextOut(svrt, font, label, len, tx, 82);
}

static void draw_panel_top_right_back(const NgiApi *ngi, void *svrt, void **spr,
                                      int anim, BOOL hovered)
{
    draw_panel_top_right_btn(ngi, svrt, spr, anim, hovered, S_BACK);
}

static int find_ngi_palette_color(const NgiApi *ngi, BYTE r, BYTE g, BYTE b);

static void draw_ngi_text_grayed(const NgiApi *ngi, void *svrt, void *font,
                                 const char *str, int len, int x, int y)
{
    if (!ngi || !svrt || !font || !str || len <= 0)
        return;

    int tw = measure_ngi_text(ngi, font, str, len);
    int x0 = (x > 2) ? (x - 2) : 0;
    int y0 = (y > 1) ? (y - 1) : 0;
    int w  = tw + 8;
    int h  = 14;
    if (w > 512) w = 512;
    if (x0 + w > 640) w = 640 - x0;
    if (y0 + h > 480) h = 480 - y0;
    if (w <= 0 || h <= 0) {
        ngi->vrtTextOut(svrt, font, str, len, x, y);
        return;
    }

    size_t rows_off = ngi_vrt_off_rows();
    BYTE saved[14][512];
    for (int ry = 0; ry < h; ++ry) {
        BYTE *rptr = *(BYTE *const *)((const BYTE *)svrt + rows_off + (size_t)(y0 + ry) * 16u);
        if (rptr)
            memcpy(saved[ry], rptr + x0, (size_t)w);
        else
            memset(saved[ry], 0, (size_t)w);
    }

    ngi->vrtTextOut(svrt, font, str, len, x, y);

    const PALETTEENTRY *pal = ngi->ngiGetPalette ? ngi->ngiGetPalette() : NULL;
    if (!pal)
        return;

    BYTE remap[256];
    BOOL remap_valid[256];
    memset(remap_valid, 0, sizeof(remap_valid));

    for (int ry = 0; ry < h; ++ry) {
        BYTE *rptr = *(BYTE *const *)((const BYTE *)svrt + rows_off + (size_t)(y0 + ry) * 16u);
        if (!rptr)
            continue;
        for (int rx = 0; rx < w; ++rx) {
            BYTE cur = rptr[x0 + rx];
            if (cur != saved[ry][rx]) {
                if (!remap_valid[cur]) {
                    int luma = ((int)pal[cur].peRed * 30 +
                                (int)pal[cur].peGreen * 59 +
                                (int)pal[cur].peBlue * 11) / 100;
                    int gray = (luma * 58) / 100;
                    if (gray > 255) gray = 255;
                    remap[cur] = (BYTE)(find_ngi_palette_color(ngi, (BYTE)gray, (BYTE)gray, (BYTE)gray) & 0xFF);
                    remap_valid[cur] = TRUE;
                }
                rptr[x0 + rx] = remap[cur];
            }
        }
    }
}

static void draw_wide_panel_base_ex(const NgiApi *ngi, void *svrt, void **spr,
                                    int anim, int hover, const char *title,
                                    const char *const *rows, int row_count,
                                    DWORD disabled_mask)
{
    ngi->vrtPutNgb(svrt, spr[28]);
    draw_panel_top_right_back(ngi, svrt, spr, anim, hover == 11);

    int title_len = (int)strlen(title);
    ngi->vrtTextOut(svrt, G_FONT_HI, title, title_len, 210 - title_len * 3, 82);

    for (int r = 1; r <= row_count; ++r) {
        int y = 116 + (r - 1) * 17;
        int len = (int)strlen(rows[r - 1]);
        BOOL is_disabled = ((disabled_mask & (1u << (r - 1))) != 0u);
        if (!is_disabled && hover == r) {
            ngi->vrtPutNgb(svrt, spr[62 + (r - 1) * 3 + anim]);
            ngi->vrtTextOut(svrt, G_FONT_HI, rows[r - 1], len, 110, y);
        } else {
            ngi->vrtPutNgb(svrt, spr[32 + (r - 1) * 3 + anim]);
            if (is_disabled)
                draw_ngi_text_grayed(ngi, svrt, G_FONT_NORM, rows[r - 1], len, 110, y);
            else
                ngi->vrtTextOut(svrt, G_FONT_NORM, rows[r - 1], len, 110, y);
        }
    }
}

static void draw_wide_panel_base(const NgiApi *ngi, void *svrt, void **spr,
                                 int anim, int hover, const char *title,
                                 const char *const *rows, int row_count)
{
    draw_wide_panel_base_ex(ngi, svrt, spr, anim, hover, title, rows, row_count, 0u);
}

static void draw_wide_panel_frame_ex(const NgiApi *ngi, void *svrt, void **spr,
                                     int anim, int hover, const char *title,
                                     const char *const *rows, int row_count,
                                     DWORD disabled_mask)
{
    draw_wide_panel_base_ex(ngi, svrt, spr, anim, hover, title, rows, row_count, disabled_mask);
    ngi->vrtFlush(svrt);
}

static void draw_wide_panel_frame(const NgiApi *ngi, void *svrt, void **spr,
                                  int anim, int hover, const char *title,
                                  const char *const *rows, int row_count)
{
    draw_wide_panel_frame_ex(ngi, svrt, spr, anim, hover, title, rows, row_count, 0u);
}

static void poll_submenu_mousemove(HWND hwnd, int *pmx, int *pmy)
{
    MSG msg;
    while (PeekMessageA(&msg, NULL, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE)) {
        LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
        *pmx = (int)(short)LOWORD(glp);
        *pmy = (int)(short)HIWORD(glp);
    }
}

static void apply_staged_video(const VideoConfig *cfg, const NgiApi *ngi, void *svrt, HWND *phwnd)
{
    VideoConfig prev_cfg;
    video_config_get(&prev_cfg);
    int prev_xoff = g_menu_xoff;
    video_config_set(cfg);
    cockpit_16x9_sync_layout();
    space_hires_sync_config();
    walk3d_hires_sync_config();
    frame_interp_on_config_changed();
    int now_xoff = get_menu_xoff(g_menu_in_walk3d);
    if (now_xoff != prev_xoff) {
        int dx = now_xoff - prev_xoff;
        if (svrt)
            *(int *)((BYTE *)svrt + ngi_vrt_off_x()) -= dx;
        if (g_menu_pause_vrt)
            *(int *)((BYTE *)g_menu_pause_vrt + ngi_vrt_off_x()) -= dx;
        ddraw_emu_shift_primary_x(dx);
        if (g_menu_in_walk3d) {
            ddraw_emu_shift_walk3d_overlay_bg_x(dx);
            g_walk3d_aspect_changed = TRUE;
        }
        g_menu_xoff = now_xoff;
    } else if (g_menu_in_walk3d &&
               (prev_cfg.renderer != cfg->renderer ||
                prev_cfg.width != cfg->width ||
                prev_cfg.height != cfg->height ||
                prev_cfg.fps_cap != cfg->fps_cap)) {
        g_walk3d_aspect_changed = TRUE;
    }
    video_config_apply(*phwnd);
    *phwnd = G_MAIN_HWND;
    ddraw_emu_refresh_present();
    ngi->vrtFlush(svrt);
}

static void run_video_submenu(const NgiApi *ngi, HWND hwnd, void **spr, void *svrt,
                              int *pmx, int *pmy, int *panim)
{
    VideoConfig staged;
    video_config_get(&staged);

    int anim = *panim;
    int mx = *pmx, my = *pmy;
    BOOL running = TRUE;

    while (running) {
        poll_non_input_messages();
        poll_submenu_mousemove(hwnd, &mx, &my);

        ngi_d3d9_set_gamma_preview(video_config_get_effective_gamma(&staged));

        int hover = hit_test_wide_panel(mx, my, 8);
        if ((hover == 5 || hover == 6 || hover == 7) && staged.renderer == VIDEO_RENDERER_SOFTWARE)
            hover = 0;
        G_MENU_HOVER = (DWORD)hover;

        char rows[8][96];
        format_resolution_row(&staged, rows[0], sizeof(rows[0]));
        format_aspect_row(&staged, rows[1], sizeof(rows[1]));
        format_mode_row(&staged, rows[2], sizeof(rows[2]));
        format_renderer_row(&staged, rows[3], sizeof(rows[3]));
        format_ssaa_row(&staged, rows[4], sizeof(rows[4]));
        format_fps_row(&staged, rows[5], sizeof(rows[5]));
        format_gamma_row(&staged, rows[6], sizeof(rows[6]));
        lstrcpynA(rows[7], S_APPLY, sizeof(rows[7]));
        const char *row_ptrs[8] = {
            rows[0], rows[1], rows[2], rows[3], rows[4], rows[5], rows[6], rows[7]
        };

        DWORD disabled_mask = (staged.renderer == VIDEO_RENDERER_SOFTWARE)
            ? ((1u << 4) | (1u << 5) | (1u << 6))
            : 0u;
        draw_wide_panel_frame_ex(ngi, svrt, spr, anim, hover, S_CAT_VIDEO, row_ptrs, 8, disabled_mask);
        anim = (anim + 1) % 3;
        Sleep(80);

        MSG msg;
        if (PeekMessageA(&msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
            int crow = hit_test_wide_panel(mx, my, 8);
            if (crow == 11) {
                running = FALSE;
            } else if (crow >= 1 && crow <= 7) {
                step_settings_row(&staged, crow, +1);
            } else if (crow == 8) {
                apply_staged_video(&staged, ngi, svrt, &hwnd);
            }
        } else if (PeekMessageA(&msg, NULL, WM_RBUTTONDOWN, WM_RBUTTONDOWN, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
            int crow = hit_test_wide_panel(mx, my, 8);
            if (crow >= 1 && crow <= 7)
                step_settings_row(&staged, crow, -1);
            else
                running = FALSE;
        } else {
            MSG kmsg;
            while (PeekMessageA(&kmsg, NULL, WM_KEYDOWN, WM_DEADCHAR, PM_REMOVE)) {
                if (kmsg.message == WM_KEYUP && kmsg.wParam == VK_ESCAPE) {
                    running = FALSE;
                    break;
                } else if (kmsg.message == WM_KEYDOWN && (kmsg.wParam == VK_LEFT || kmsg.wParam == VK_RIGHT)) {
                    int dir = (kmsg.wParam == VK_RIGHT) ? +1 : -1;
                    if (hover >= 1 && hover <= 7)
                        step_settings_row(&staged, hover, dir);
                }
            }
        }

        poll_cd_music(hwnd);
    }

    ngi_d3d9_set_gamma_preview(0);

    *pmx = mx;
    *pmy = my;
    *panim = anim;
}

typedef struct {
    int border;
    int bg;
    int seg_inactive;
    int fill_norm;
    int fill_hov;
    int thumb_norm;
    int thumb_hov;
} SliderColors;

typedef struct {
    int x0;
    int x1;
    int hit_x0;
    int hit_x1;
    int pct_x;
    int min_pct;
    int max_pct;
    int step_pct;
    int step_px;
    int seg_w;
    const char *unit_fmt;
    const char *off_text;
    const char *on_text;
} SliderSpec;

typedef void (*FnSliderCommit)(const int *vals, int count);

typedef void (WINAPI *FnAudioGetConfig)(int *, int *, int *, int *);
typedef void (WINAPI *FnAudioSetConfig)(int, int, int, int);
typedef int  (WINAPI *FnAudioGetPauseMax)(void);
typedef void (WINAPI *FnAudioSetPauseMax)(int);
typedef void (WINAPI *FnAudioSetPauseCap)(int);

static void resolve_audio_bridge(FnAudioGetConfig *out_get, FnAudioSetConfig *out_set,
                                 FnAudioGetPauseMax *out_get_pmax,
                                 FnAudioSetPauseMax *out_set_pmax,
                                 FnAudioSetPauseCap *out_cap)
{
    static BOOL s_checked = FALSE;
    static FnAudioGetConfig s_get = NULL;
    static FnAudioSetConfig s_set = NULL;
    static FnAudioGetPauseMax s_get_pmax = NULL;
    static FnAudioSetPauseMax s_set_pmax = NULL;
    static FnAudioSetPauseCap s_cap = NULL;
    if (!s_checked) {
        HMODULE wm = GetModuleHandleA("winmm.dll");
        if (!wm)
            wm = GetModuleHandleA("WINMM.DLL");
        if (wm) {
            s_get = (FnAudioGetConfig)GetProcAddress(wm, "ParkanAudioGetConfig");
            s_set = (FnAudioSetConfig)GetProcAddress(wm, "ParkanAudioSetConfig");
            s_get_pmax = (FnAudioGetPauseMax)GetProcAddress(wm, "ParkanAudioGetPauseMax");
            s_set_pmax = (FnAudioSetPauseMax)GetProcAddress(wm, "ParkanAudioSetPauseMax");
            s_cap = (FnAudioSetPauseCap)GetProcAddress(wm, "ParkanAudioSetPauseCap");
            s_checked = TRUE;
        }
    }
    if (out_get) *out_get = s_get;
    if (out_set) *out_set = s_set;
    if (out_get_pmax) *out_get_pmax = s_get_pmax;
    if (out_set_pmax) *out_set_pmax = s_set_pmax;
    if (out_cap) *out_cap = s_cap;
}

static void audio_bridge_get(int *master, int *music, int *effects, int *video)
{
    FnAudioGetConfig pget = NULL;
    resolve_audio_bridge(&pget, NULL, NULL, NULL, NULL);
    if (pget) {
        pget(master, music, effects, video);
    } else {
        ParkanAudioGetConfig(master, music, effects, video);
    }
}

static void audio_bridge_set(int master, int music, int effects, int video)
{
    FnAudioSetConfig pset = NULL;
    resolve_audio_bridge(NULL, &pset, NULL, NULL, NULL);
    if (pset)
        pset(master, music, effects, video);
    else
        ParkanAudioSetConfig(master, music, effects, video);
}

static int audio_bridge_get_pause_max(void)
{
    FnAudioGetPauseMax pget = NULL;
    resolve_audio_bridge(NULL, NULL, &pget, NULL, NULL);
    if (pget)
        return pget();
    return ParkanAudioGetPauseMax();
}

static void audio_bridge_set_pause_max(int max_master_pct)
{
    FnAudioSetPauseMax pset = NULL;
    resolve_audio_bridge(NULL, NULL, NULL, &pset, NULL);
    if (pset)
        pset(max_master_pct);
    else
        ParkanAudioSetPauseMax(max_master_pct);
}

static void audio_bridge_set_pause_cap(int max_master_pct)
{
    FnAudioSetPauseCap pcap = NULL;
    resolve_audio_bridge(NULL, NULL, NULL, NULL, &pcap);
    if (pcap)
        pcap(max_master_pct);
    else
        ParkanAudioSetPauseCap(max_master_pct);
}

static int find_ngi_palette_color(const NgiApi *ngi, BYTE r, BYTE g, BYTE b)
{
    const PALETTEENTRY *pal = ngi->ngiGetPalette ? ngi->ngiGetPalette() : NULL;
    if (!pal)
        return 0x10000 | 15;
    int best_idx = 15;
    DWORD best_dist = 0xFFFFFFFFu;
    for (int i = 0; i < 256; ++i) {
        int dr = (int)pal[i].peRed - (int)r;
        int dg = (int)pal[i].peGreen - (int)g;
        int db = (int)pal[i].peBlue - (int)b;
        DWORD d = (DWORD)(dr * dr + dg * dg + db * db);
        if (d < best_dist) {
            best_dist = d;
            best_idx = i;
            if (d == 0)
                break;
        }
    }
    return 0x10000 | best_idx;
}

static int slider_clamp_step(const SliderSpec *spec, int val)
{
    if (val < spec->min_pct) val = spec->min_pct;
    if (val > spec->max_pct) val = spec->max_pct;
    int off = val - spec->min_pct;
    int st = (off + spec->step_pct / 2) / spec->step_pct;
    int max_st = (spec->max_pct - spec->min_pct) / spec->step_pct;
    if (st > max_st) st = max_st;
    return spec->min_pct + st * spec->step_pct;
}

static int slider_x_to_pct(const SliderSpec *spec, int mx)
{
    if (mx <= spec->x0)
        return spec->min_pct;
    int total_segs = (spec->max_pct - spec->min_pct) / spec->step_pct;
    int step = (mx - spec->x0 + spec->step_px / 2) / spec->step_px;
    if (step > total_segs)
        step = total_segs;
    return spec->min_pct + step * spec->step_pct;
}

static void update_slider_val(int *vals, int count, int idx, int next_val,
                              const SliderSpec *spec, FnSliderCommit commit)
{
    if (idx < 0 || idx >= count)
        return;
    next_val = slider_clamp_step(spec, next_val);
    if (vals[idx] != next_val) {
        vals[idx] = next_val;
        if (commit)
            commit(vals, count);
    }
}

static BOOL is_toggle_spec(const SliderSpec *spec)
{
    return spec->off_text && spec->on_text;
}

static void draw_slider_row(const NgiApi *ngi, void *svrt, int row_1based, int pct,
                            BOOL is_hovered, const SliderSpec *spec,
                            const SliderColors *cols)
{
    int row_top = 113 + (row_1based - 1) * 17;
    if (is_toggle_spec(spec)) {
        int x0 = spec->x0;
        int y0 = row_top + 2;
        ngi->vrtRectangle(svrt, cols->border, x0, y0, x0 + 13, y0 + 11);
        ngi->vrtRectangle(svrt, cols->bg, x0 + 1, y0 + 1, x0 + 12, y0 + 10);
        if (pct)
            ngi->vrtRectangle(svrt, is_hovered ? cols->fill_hov : cols->fill_norm,
                              x0 + 3, y0 + 3, x0 + 10, y0 + 8);

        const char *label = pct ? spec->on_text : spec->off_text;
        int label_len = (int)strlen(label);
        int label_width = measure_ngi_text(ngi,
                                           is_hovered ? G_FONT_HI : G_FONT_NORM,
                                           label, label_len);
        ngi->vrtTextOut(svrt, is_hovered ? G_FONT_HI : G_FONT_NORM,
                        label, label_len, x0 - label_width - 8,
                        116 + (row_1based - 1) * 17);
        return;
    }

    ngi->vrtRectangle(svrt, cols->border, spec->x0 - 2, row_top + 2, spec->x1 + 2, row_top + 12);
    ngi->vrtRectangle(svrt, cols->bg,     spec->x0 - 1, row_top + 3, spec->x1 + 1, row_top + 11);

    int total_segs  = (spec->max_pct - spec->min_pct) / spec->step_pct;
    int active_segs = (pct - spec->min_pct) / spec->step_pct;
    int fill_col    = is_hovered ? cols->fill_hov : cols->fill_norm;
    for (int i = 0; i < total_segs; ++i) {
        int sx0 = spec->x0 + 1 + i * spec->step_px;
        int sx1 = sx0 + spec->seg_w;
        if (i < active_segs)
            ngi->vrtRectangle(svrt, fill_col, sx0, row_top + 4, sx1, row_top + 10);
        else
            ngi->vrtRectangle(svrt, cols->seg_inactive, sx0, row_top + 5, sx1, row_top + 9);
    }

    int thumb_x = spec->x0 + active_segs * spec->step_px;
    int thumb_col = is_hovered ? cols->thumb_hov : cols->thumb_norm;
    ngi->vrtRectangle(svrt, thumb_col, thumb_x - 2, row_top + 1, thumb_x + 2, row_top + 13);

    char pct_text[32];
    const char *fmt = (spec->unit_fmt && spec->unit_fmt[0]) ? spec->unit_fmt : "%3d%%";
    _snprintf_s(pct_text, sizeof(pct_text), _TRUNCATE, fmt, pct);
    ngi->vrtTextOut(svrt, is_hovered ? G_FONT_HI : G_FONT_NORM,
                    pct_text, (int)strlen(pct_text),
                    spec->pct_x, 116 + (row_1based - 1) * 17);
}

static void run_slider_submenu(const NgiApi *ngi, HWND hwnd, void **spr, void *svrt,
                               const char *title, const char *const *rows,
                               int slider_count, int *vals,
                               const SliderSpec *const *row_specs,
                               FnSliderCommit commit,
                               int *pmx, int *pmy, int *panim)
{
    SliderColors cols;
    cols.border       = find_ngi_palette_color(ngi, 125, 110, 150);
    cols.bg           = find_ngi_palette_color(ngi, 0, 0, 0);
    cols.seg_inactive = find_ngi_palette_color(ngi, 35, 75, 40);
    cols.fill_norm    = find_ngi_palette_color(ngi, 40, 220, 40);
    cols.fill_hov     = find_ngi_palette_color(ngi, 245, 220, 30);
    cols.thumb_norm   = find_ngi_palette_color(ngi, 200, 255, 200);
    cols.thumb_hov    = find_ngi_palette_color(ngi, 255, 255, 255);

    int total_rows = slider_count;
    int anim = *panim;
    DWORD last_anim_tick = GetTickCount();
    int mx = *pmx, my = *pmy;
    int dragging_row = 0;
    BOOL running = TRUE;

    while (running) {
        poll_non_input_messages();

        MSG msg;
        if (PeekMessageA(&msg, NULL, WM_CAPTURECHANGED, WM_CAPTURECHANGED, PM_REMOVE)) {
            if ((HWND)msg.lParam != hwnd)
                dragging_row = 0;
        }

        if (PeekMessageA(&msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
            int crow = hit_test_wide_panel(mx, my, total_rows);
            if (crow >= 1 && crow <= slider_count) {
                const SliderSpec *rs = row_specs[crow - 1];
                if (is_toggle_spec(rs)) {
                    update_slider_val(vals, slider_count, crow - 1,
                                      vals[crow - 1] ? 0 : 100, rs, commit);
                } else if (mx >= rs->hit_x0 && mx <= rs->hit_x1) {
                    dragging_row = crow;
                    SetCapture(hwnd);
                    update_slider_val(vals, slider_count, crow - 1,
                                      slider_x_to_pct(rs, mx), rs, commit);
                } else {
                    update_slider_val(vals, slider_count, crow - 1,
                                      vals[crow - 1] + rs->step_pct, rs, commit);
                }
            } else if (crow == 11) {
                running = FALSE;
            }
        }

        poll_submenu_mousemove(hwnd, &mx, &my);
        if (running && dragging_row >= 1 && dragging_row <= slider_count) {
            const SliderSpec *rs = row_specs[dragging_row - 1];
            update_slider_val(vals, slider_count, dragging_row - 1,
                              slider_x_to_pct(rs, mx), rs, commit);
        }

        if (PeekMessageA(&msg, NULL, WM_LBUTTONUP, WM_LBUTTONUP, PM_REMOVE)) {
            if (dragging_row >= 1 && dragging_row <= slider_count) {
                const SliderSpec *rs = row_specs[dragging_row - 1];
                LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
                mx = (int)(short)LOWORD(glp);
                my = (int)(short)HIWORD(glp);
                update_slider_val(vals, slider_count, dragging_row - 1,
                                  slider_x_to_pct(rs, mx), rs, commit);
                dragging_row = 0;
                ReleaseCapture();
            }
        }

        int hover = (dragging_row >= 1 && dragging_row <= slider_count)
                    ? dragging_row
                    : hit_test_wide_panel(mx, my, total_rows);
        G_MENU_HOVER = (DWORD)hover;

        if (running && !dragging_row) {
            if (PeekMessageA(&msg, NULL, WM_RBUTTONDOWN, WM_RBUTTONDOWN, PM_REMOVE)) {
                LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
                mx = (int)(short)LOWORD(glp);
                my = (int)(short)HIWORD(glp);
                int crow = hit_test_wide_panel(mx, my, total_rows);
                if (crow >= 1 && crow <= slider_count) {
                    const SliderSpec *rs = row_specs[crow - 1];
                    if (is_toggle_spec(rs))
                        update_slider_val(vals, slider_count, crow - 1,
                                          vals[crow - 1] ? 0 : 100, rs, commit);
                    else
                        update_slider_val(vals, slider_count, crow - 1,
                                          vals[crow - 1] - rs->step_pct, rs, commit);
                } else {
                    running = FALSE;
                }
            }
            if (running && PeekMessageA(&msg, NULL, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_REMOVE)) {
                int wdelta = (int)(short)HIWORD(msg.wParam);
                if (hover >= 1 && hover <= slider_count && wdelta != 0) {
                    const SliderSpec *rs = row_specs[hover - 1];
                    int next = is_toggle_spec(rs)
                               ? (wdelta > 0 ? 100 : 0)
                               : vals[hover - 1] + (wdelta > 0 ? rs->step_pct : -rs->step_pct);
                    update_slider_val(vals, slider_count, hover - 1, next, rs, commit);
                }
            }
        }

        if (running) {
            MSG kmsg;
            while (PeekMessageA(&kmsg, NULL, WM_KEYDOWN, WM_DEADCHAR, PM_REMOVE)) {
                if (kmsg.message == WM_KEYUP && kmsg.wParam == VK_ESCAPE) {
                    running = FALSE;
                    break;
                } else if (kmsg.message == WM_KEYDOWN &&
                           (kmsg.wParam == VK_LEFT || kmsg.wParam == VK_RIGHT ||
                            kmsg.wParam == VK_SPACE || kmsg.wParam == VK_RETURN)) {
                    if (hover >= 1 && hover <= slider_count) {
                        const SliderSpec *rs = row_specs[hover - 1];
                        int next;
                        if (is_toggle_spec(rs)) {
                            next = (kmsg.wParam == VK_LEFT) ? 0 :
                                   (kmsg.wParam == VK_RIGHT) ? 100 :
                                   vals[hover - 1] ? 0 : 100;
                        } else {
                            int delta = (kmsg.wParam == VK_RIGHT) ? rs->step_pct : -rs->step_pct;
                            next = vals[hover - 1] + delta;
                        }
                        update_slider_val(vals, slider_count, hover - 1, next, rs, commit);
                    }
                }
            }
        }

        draw_wide_panel_base(ngi, svrt, spr, anim, hover, title, rows, total_rows);
        for (int r = 1; r <= slider_count; ++r)
            draw_slider_row(ngi, svrt, r, vals[r - 1], hover == r, row_specs[r - 1], &cols);
        ngi->vrtFlush(svrt);

        DWORD now = GetTickCount();
        if (now - last_anim_tick >= 80u) {
            anim = (anim + 1) % 3;
            last_anim_tick = now;
        }
        Sleep(16);
        poll_cd_music(hwnd);
    }

    if (dragging_row != 0)
        ReleaseCapture();

    *pmx = mx;
    *pmy = my;
    *panim = anim;
}

static void commit_audio_vols(const int *vals, int count)
{
    if (count < 5)
        return;
    audio_bridge_set(vals[0], vals[2], vals[3], vals[4]);
    audio_bridge_set_pause_max(vals[1]);
    settings_menu_sync_audio_pause_cap();
}

static void run_audio_submenu(const NgiApi *ngi, HWND hwnd, void **spr, void *svrt,
                              int *pmx, int *pmy, int *panim)
{
    static const SliderSpec spec = {
        296, 476, 288, 484, 488, 0, 100, 5, 9, 6
    };
    static const SliderSpec *const row_specs[5] = {
        &spec, &spec, &spec, &spec, &spec
    };
    const char *rows[5] = {
        S_VOL_MASTER,
        S_VOL_PAUSE,
        S_VOL_MUSIC,
        S_VOL_EFFECTS,
        S_VOL_VIDEO
    };
    int vols[5] = { 100, 20, 100, 100, 100 };
    audio_bridge_get(&vols[0], &vols[2], &vols[3], &vols[4]);
    vols[1] = audio_bridge_get_pause_max();
    run_slider_submenu(ngi, hwnd, spr, svrt, S_CAT_AUDIO, rows, 5,
                       vols, row_specs, commit_audio_vols, pmx, pmy, panim);
}

static void commit_difficulty_vals(const int *vals, int count)
{
    if (count < 8)
        return;
    DifficultyConfig cfg;
    cfg.space_incoming = vals[0];
    cfg.space_outgoing = vals[1];
    cfg.walk_incoming  = vals[2];
    cfg.walk_outgoing  = vals[3];
    cfg.pirate_count   = vals[4];
    cfg.pirate_arrival_enabled = vals[5] != 0;
    cfg.resource_drop  = vals[6];
    cfg.mission_reward = vals[7];
    difficulty_set(&cfg);
}

static void run_difficulty_submenu(const NgiApi *ngi, HWND hwnd, void **spr, void *svrt,
                                   int *pmx, int *pmy, int *panim)
{
    static const SliderSpec dmg_spec = {
        296, 476, 288, 484, 488,
        DIFFICULTY_MIN_PCT, DIFFICULTY_MAX_PCT, DIFFICULTY_STEP_PCT, 6, 3
    };
    static const SliderSpec pirate_spec = {
        296, 476, 288, 484, 488,
        DIFFICULTY_PIRATE_MIN_PCT, DIFFICULTY_PIRATE_MAX_PCT, DIFFICULTY_PIRATE_STEP_PCT, 6, 3
    };
    static const SliderSpec drop_spec = {
        296, 476, 288, 484, 488,
        DIFFICULTY_DROP_MIN_PCT, DIFFICULTY_DROP_MAX_PCT, DIFFICULTY_DROP_STEP_PCT, 4, 2
    };
    static const SliderSpec mission_spec = {
        296, 476, 288, 484, 488,
        DIFFICULTY_MISSION_MIN_PCT, DIFFICULTY_MISSION_MAX_PCT, DIFFICULTY_MISSION_STEP_PCT, 4, 2
    };
    const SliderSpec pirate_arrival_spec = {
        494, 514, 484, 544, 488,
        0, 100, 100, 36, 30, NULL, S_TOGGLE_OFF, S_TOGGLE_ON
    };
    const SliderSpec *const row_specs[8] = {
        &dmg_spec, &dmg_spec, &dmg_spec, &dmg_spec, &pirate_spec,
        &pirate_arrival_spec, &drop_spec, &mission_spec
    };
    const char *rows[8] = {
        S_DIFF_SPACE_IN,
        S_DIFF_SPACE_OUT,
        S_DIFF_WALK_IN,
        S_DIFF_WALK_OUT,
        S_DIFF_PIRATE_COUNT,
        S_DIFF_PIRATE_ARRIVAL,
        S_DIFF_RES_DROP,
        S_DIFF_MISSION_REWARD
    };
    DifficultyConfig cur;
    difficulty_get(&cur);
    int vals[8] = {
        cur.space_incoming,
        cur.space_outgoing,
        cur.walk_incoming,
        cur.walk_outgoing,
        cur.pirate_count,
        cur.pirate_arrival_enabled ? 100 : 0,
        cur.resource_drop,
        cur.mission_reward
    };
    run_slider_submenu(ngi, hwnd, spr, svrt, S_CAT_DIFFICULTY, rows, 8,
                       vals, row_specs, commit_difficulty_vals, pmx, pmy, panim);
}

static void commit_gameplay_fps(const int *vals, int count)
{
    if (count < 2)
        return;
    ControlsConfig cfg;
    controls_config_get(&cfg);
    cfg.space_fps  = vals[0];
    cfg.walk3d_fps = vals[1];
    controls_config_set(&cfg);
}

typedef struct {
    int border;
    int bg;
    int seg_inactive;
    int fill_norm;
    int fill_hov;
    int yellow_active;
    int yellow_inactive;
    int cyan_active;
    int cyan_inactive;
    int sel_frame_norm;
    int sel_frame_hov;
    int info_ring;
    int info_ring_hov;
    int info_bg;
    int info_bg_hov;
    int info_fg;
    int info_fg_hov;
} GameplaySliderColors;

typedef struct {
    int x0;
    int x1;
    int hit_x0;
    int hit_x1;
    int pct_x;
    int min_val;
    int max_val;
    int step_val;
    int step_px;
    int seg_w;
    int mark_yellow_val;
    int mark_cyan_val;
    const char *unit_fmt;
} DiscreteSliderSpec;

static int discrete_slider_clamp(const DiscreteSliderSpec *spec, int val)
{
    if (val < spec->min_val) val = spec->min_val;
    if (val > spec->max_val) val = spec->max_val;
    int off = val - spec->min_val;
    int st = (off + spec->step_val / 2) / spec->step_val;
    int max_st = (spec->max_val - spec->min_val) / spec->step_val;
    if (st > max_st) st = max_st;
    return spec->min_val + st * spec->step_val;
}

static int discrete_slider_x_to_val(const DiscreteSliderSpec *spec, int mx)
{
    int cell_count = (spec->max_val - spec->min_val) / spec->step_val + 1;
    int idx;
    if (mx <= spec->x0 + 1)
        idx = 0;
    else
        idx = (mx - (spec->x0 + 1)) / spec->step_px;
    if (idx < 0) idx = 0;
    if (idx >= cell_count) idx = cell_count - 1;
    return spec->min_val + idx * spec->step_val;
}

static void update_discrete_val(int *vals, int count, int idx, int next_val,
                                const DiscreteSliderSpec *spec)
{
    if (idx < 0 || idx >= count)
        return;
    next_val = discrete_slider_clamp(spec, next_val);
    if (vals[idx] != next_val) {
        vals[idx] = next_val;
        commit_gameplay_fps(vals, count);
    }
}

static void draw_discrete_slider_row(const NgiApi *ngi, void *svrt, int row_1based, int val,
                                     BOOL is_hovered, const DiscreteSliderSpec *spec,
                                     const GameplaySliderColors *cols)
{
    int row_top = 113 + (row_1based - 1) * 17;
    ngi->vrtRectangle(svrt, cols->border, spec->x0 - 2, row_top + 2, spec->x1 + 2, row_top + 12);
    ngi->vrtRectangle(svrt, cols->bg,     spec->x0 - 1, row_top + 3, spec->x1 + 1, row_top + 11);

    int cell_count = (spec->max_val - spec->min_val) / spec->step_val + 1;
    BOOL in_range = (val >= spec->min_val && val <= spec->max_val);
    int active_idx;
    if (val < spec->min_val)
        active_idx = -1;
    else if (val > spec->max_val)
        active_idx = cell_count - 1;
    else
        active_idx = (val - spec->min_val) / spec->step_val;

    int fill_col = is_hovered ? cols->fill_hov : cols->fill_norm;
    for (int i = 0; i < cell_count; ++i) {
        int cval = spec->min_val + i * spec->step_val;
        int sx0  = spec->x0 + 1 + i * spec->step_px;
        int sx1  = sx0 + spec->seg_w;
        BOOL is_filled = (i <= active_idx);

        if (cval == spec->mark_yellow_val) {
            int yc = is_filled ? cols->yellow_active : cols->yellow_inactive;
            ngi->vrtRectangle(svrt, yc, sx0, row_top + 4, sx1, row_top + 10);
        } else if (cval == spec->mark_cyan_val) {
            int cc = is_filled ? cols->cyan_active : cols->cyan_inactive;
            ngi->vrtRectangle(svrt, cc, sx0, row_top + 4, sx1, row_top + 10);
        } else if (is_filled) {
            ngi->vrtRectangle(svrt, fill_col, sx0, row_top + 4, sx1, row_top + 10);
        } else {
            ngi->vrtRectangle(svrt, cols->seg_inactive, sx0, row_top + 5, sx1, row_top + 9);
        }
    }

    if (in_range) {
        int ax0 = spec->x0 + 1 + active_idx * spec->step_px;
        int ax1 = ax0 + spec->seg_w;
        int fcol = is_hovered ? cols->sel_frame_hov : cols->sel_frame_norm;
        ngi->vrtRectangle(svrt, fcol, ax0 - 1, row_top + 1,  ax1 + 1, row_top + 2);
        ngi->vrtRectangle(svrt, fcol, ax0 - 1, row_top + 12, ax1 + 1, row_top + 13);
        ngi->vrtRectangle(svrt, fcol, ax0 - 1, row_top + 2,  ax0 - 1, row_top + 12);
        ngi->vrtRectangle(svrt, fcol, ax1 + 1, row_top + 2,  ax1 + 1, row_top + 12);
    }

    const char *fmt = (spec->unit_fmt && spec->unit_fmt[0]) ? spec->unit_fmt : S_TICKS_FMT;
    char pct_text[16];
    _snprintf_s(pct_text, sizeof(pct_text), _TRUNCATE, fmt, val);
    ngi->vrtTextOut(svrt, is_hovered ? G_FONT_HI : G_FONT_NORM,
                    pct_text, (int)strlen(pct_text),
                    spec->pct_x, 116 + (row_1based - 1) * 17);
}

#define GAMEPLAY_INFO_BTN_CX 524

static BOOL hit_test_gameplay_info_btn(int mx, int my, int row_1based)
{
    int row_top = 113 + (row_1based - 1) * 17;
    return (mx >= GAMEPLAY_INFO_BTN_CX - 9 && mx <= GAMEPLAY_INFO_BTN_CX + 10 &&
            my >= row_top && my <= row_top + 14);
}

static void draw_info_icon_button(const NgiApi *ngi, void *svrt, int row_1based,
                                  BOOL is_hovered, const GameplaySliderColors *cols)
{
    int cx = GAMEPLAY_INFO_BTN_CX;
    int cy = 113 + (row_1based - 1) * 17 + 7;
    int ring = is_hovered ? cols->info_ring_hov : cols->info_ring;
    int bg   = is_hovered ? cols->info_bg_hov   : cols->info_bg;
    int fg   = is_hovered ? cols->info_fg_hov   : cols->info_fg;

    /* Заливка внутри круга (радиус 6px, диаметр 13x13) */
    ngi->vrtRectangle(svrt, bg, cx - 2, cy - 5, cx + 2, cy + 5);
    ngi->vrtRectangle(svrt, bg, cx - 4, cy - 4, cx + 4, cy + 4);
    ngi->vrtRectangle(svrt, bg, cx - 5, cy - 2, cx + 5, cy + 2);

    /* Пиксельный контур окружности */
    ngi->vrtRectangle(svrt, ring, cx - 2, cy - 6, cx + 2, cy - 6);
    ngi->vrtRectangle(svrt, ring, cx - 2, cy + 6, cx + 2, cy + 6);
    ngi->vrtRectangle(svrt, ring, cx - 4, cy - 5, cx - 3, cy - 5);
    ngi->vrtRectangle(svrt, ring, cx + 3, cy - 5, cx + 4, cy - 5);
    ngi->vrtRectangle(svrt, ring, cx - 4, cy + 5, cx - 3, cy + 5);
    ngi->vrtRectangle(svrt, ring, cx + 3, cy + 5, cx + 4, cy + 5);
    ngi->vrtRectangle(svrt, ring, cx - 5, cy - 4, cx - 5, cy - 3);
    ngi->vrtRectangle(svrt, ring, cx + 5, cy - 4, cx + 5, cy - 3);
    ngi->vrtRectangle(svrt, ring, cx - 5, cy + 3, cx - 5, cy + 4);
    ngi->vrtRectangle(svrt, ring, cx + 5, cy + 3, cx + 5, cy + 4);
    ngi->vrtRectangle(svrt, ring, cx - 6, cy - 2, cx - 6, cy + 2);
    ngi->vrtRectangle(svrt, ring, cx + 6, cy - 2, cx + 6, cy + 2);

    /* Пиксельная буква "i" в центре */
    ngi->vrtRectangle(svrt, fg, cx,     cy - 3, cx,     cy - 3); /* точка */
    ngi->vrtRectangle(svrt, fg, cx - 1, cy - 1, cx,     cy - 1); /* верхняя засечка */
    ngi->vrtRectangle(svrt, fg, cx,     cy,     cx,     cy + 2); /* ножка */
    ngi->vrtRectangle(svrt, fg, cx - 1, cy + 3, cx + 1, cy + 3); /* нижняя засечка */
}

static int wrap_info_lines(const NgiApi *ngi, void *font, const char *text, int max_w,
                           char lines[][160], int max_lines)
{
    if (!text || !text[0] || max_lines <= 0)
        return 0;

    int count = 0;
    const char *p = text;
    while (*p && count < max_lines) {
        while (*p == ' ')
            ++p;
        if (!*p)
            break;

        char cur[160] = {0};
        int cur_len = 0;
        while (*p) {
            const char *ws = p;
            while (*ws && *ws != ' ')
                ++ws;
            int wlen = (int)(ws - p);
            if (wlen <= 0)
                break;

            char cand[160];
            if (cur_len > 0)
                _snprintf_s(cand, sizeof(cand), _TRUNCATE, "%s %.*s", cur, wlen, p);
            else
                _snprintf_s(cand, sizeof(cand), _TRUNCATE, "%.*s", wlen, p);

            int cand_len = (int)strlen(cand);
            if (cur_len > 0 && measure_ngi_text(ngi, font, cand, cand_len) > max_w)
                break;

            lstrcpynA(cur, cand, (int)sizeof(cur));
            cur_len = cand_len;
            p = ws;
            while (*p == ' ')
                ++p;
        }
        lstrcpynA(lines[count], cur, 160);
        count++;
    }
    return count;
}

static void run_info_popup(const NgiApi *ngi, HWND hwnd, void *svrt,
                           const char *title, const char *body,
                           const GameplaySliderColors *cols,
                           int *pmx, int *pmy)
{
    const int px0 = 104, py0 = 112, px1 = 536, py1 = 244;
    const int bx0 = 280, by0 = 216, bx1 = 360, by1 = 234;
    int col_fill   = find_ngi_palette_color(ngi, 14, 12, 24);
    int col_btn_bg = find_ngi_palette_color(ngi, 28, 22, 46);

    char lines[5][160];
    ZeroMemory(lines, sizeof(lines));
    int line_cnt = wrap_info_lines(ngi, G_FONT_NORM, body, (px1 - px0) - 32, lines, 5);

    int mx = *pmx, my = *pmy;
    BOOL running = TRUE;
    while (running) {
        poll_non_input_messages();
        poll_submenu_mousemove(hwnd, &mx, &my);

        BOOL ok_hov = (mx >= bx0 && mx <= bx1 && my >= by0 && my <= by1);

        ngi->vrtRectangle(svrt, cols->border, px0, py0, px1, py1);
        ngi->vrtRectangle(svrt, cols->info_ring, px0 + 2, py0 + 2, px1 - 2, py1 - 2);
        ngi->vrtRectangle(svrt, col_fill, px0 + 3, py0 + 3, px1 - 3, py1 - 3);

        int tlen = (int)strlen(title);
        int tw = measure_ngi_text(ngi, G_FONT_HI, title, tlen);
        ngi->vrtTextOut(svrt, G_FONT_HI, title, tlen, (px0 + px1 + 1 - tw) / 2, py0 + 10);
        ngi->vrtRectangle(svrt, cols->border, px0 + 12, py0 + 25, px1 - 12, py0 + 25);

        int text_y0 = py0 + 34;
        for (int i = 0; i < line_cnt; ++i) {
            int llen = (int)strlen(lines[i]);
            ngi->vrtTextOut(svrt, G_FONT_NORM, lines[i], llen, px0 + 16, text_y0 + i * 15);
        }

        ngi->vrtRectangle(svrt, ok_hov ? cols->info_ring_hov : cols->info_ring, bx0, by0, bx1, by1);
        ngi->vrtRectangle(svrt, ok_hov ? cols->info_bg_hov : col_btn_bg, bx0 + 1, by0 + 1, bx1 - 1, by1 - 1);
        int olen = (int)strlen(S_INFO_OK);
        int ow = measure_ngi_text(ngi, ok_hov ? G_FONT_HI : G_FONT_NORM, S_INFO_OK, olen);
        ngi->vrtTextOut(svrt, ok_hov ? G_FONT_HI : G_FONT_NORM, S_INFO_OK, olen,
                        (bx0 + bx1 + 1 - ow) / 2, by0 + 4);

        ngi->vrtFlush(svrt);
        Sleep(16);

        MSG msg;
        if (PeekMessageA(&msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
            if ((mx >= bx0 && mx <= bx1 && my >= by0 && my <= by1) ||
                (mx < px0 || mx > px1 || my < py0 || my > py1)) {
                running = FALSE;
            }
        } else if (PeekMessageA(&msg, NULL, WM_RBUTTONDOWN, WM_RBUTTONDOWN, PM_REMOVE)) {
            running = FALSE;
        } else {
            MSG kmsg;
            while (PeekMessageA(&kmsg, NULL, WM_KEYDOWN, WM_DEADCHAR, PM_REMOVE)) {
                if (kmsg.message == WM_KEYUP && kmsg.wParam == VK_ESCAPE) {
                    running = FALSE;
                    break;
                } else if (kmsg.message == WM_KEYDOWN &&
                           (kmsg.wParam == VK_RETURN || kmsg.wParam == VK_SPACE)) {
                    running = FALSE;
                    break;
                }
            }
        }

        poll_cd_music(hwnd);
    }

    *pmx = mx;
    *pmy = my;
}

static void run_gameplay_submenu(const NgiApi *ngi, HWND hwnd, void **spr, void *svrt,
                                 int *pmx, int *pmy, int *panim)
{
    static const DiscreteSliderSpec space_spec = {
        282, 410, 276, 416, 460,
        CTRL_SPACE_FPS_MIN, CTRL_SPACE_FPS_MAX, CTRL_SPACE_FPS_STEP, 8, 5,
        16, 22, NULL
    };
    static const DiscreteSliderSpec walk3d_spec = {
        282, 410, 276, 416, 460,
        CTRL_WALK3D_FPS_MIN, CTRL_WALK3D_FPS_MAX, CTRL_WALK3D_FPS_STEP, 8, 5,
        25, 35, NULL
    };
    static const DiscreteSliderSpec *const row_specs[2] = {
        &space_spec,
        &walk3d_spec
    };
    const char *rows[3] = {
        S_CAT_DIFFICULTY,
        S_SPACE_FPS,
        S_WALK3D_FPS
    };

    GameplaySliderColors cols;
    cols.border          = find_ngi_palette_color(ngi, 125, 110, 150);
    cols.bg              = find_ngi_palette_color(ngi, 0, 0, 0);
    cols.seg_inactive    = find_ngi_palette_color(ngi, 35, 75, 40);
    cols.fill_norm       = find_ngi_palette_color(ngi, 40, 210, 45);
    cols.fill_hov        = find_ngi_palette_color(ngi, 95, 250, 95);
    cols.yellow_active   = find_ngi_palette_color(ngi, 250, 225, 30);
    cols.yellow_inactive = find_ngi_palette_color(ngi, 185, 165, 25);
    cols.cyan_active     = find_ngi_palette_color(ngi, 55, 225, 255);
    cols.cyan_inactive   = find_ngi_palette_color(ngi, 35, 155, 195);
    cols.sel_frame_norm  = find_ngi_palette_color(ngi, 210, 255, 210);
    cols.sel_frame_hov   = find_ngi_palette_color(ngi, 255, 255, 255);
    cols.info_ring       = find_ngi_palette_color(ngi, 100, 200, 230);
    cols.info_ring_hov   = find_ngi_palette_color(ngi, 250, 225, 30);
    cols.info_bg         = find_ngi_palette_color(ngi, 12, 16, 28);
    cols.info_bg_hov     = find_ngi_palette_color(ngi, 25, 25, 45);
    cols.info_fg         = find_ngi_palette_color(ngi, 190, 245, 255);
    cols.info_fg_hov     = find_ngi_palette_color(ngi, 255, 255, 255);

    ControlsConfig cur_ctrl;
    controls_config_get(&cur_ctrl);
    int vals[2] = { cur_ctrl.space_fps, cur_ctrl.walk3d_fps };

    int anim = *panim;
    DWORD last_anim_tick = GetTickCount();
    int mx = *pmx, my = *pmy;
    int dragging_row = 0;
    BOOL running = TRUE;

    while (running) {
        poll_non_input_messages();

        MSG msg;
        if (PeekMessageA(&msg, NULL, WM_CAPTURECHANGED, WM_CAPTURECHANGED, PM_REMOVE)) {
            if ((HWND)msg.lParam != hwnd)
                dragging_row = 0;
        }

        if (PeekMessageA(&msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
            int crow = hit_test_wide_panel(mx, my, 3);
            if (crow == 1) {
                run_difficulty_submenu(ngi, hwnd, spr, svrt, &mx, &my, &anim);
                last_anim_tick = GetTickCount();
            } else if (crow == 2 || crow == 3) {
                if (hit_test_gameplay_info_btn(mx, my, crow)) {
                    const char *pt = (crow == 2) ? S_SPACE_FPS : S_WALK3D_FPS;
                    const char *pb = (crow == 2) ? S_INFO_SPACE_FPS : S_INFO_WALK3D_FPS;
                    run_info_popup(ngi, hwnd, svrt, pt, pb, &cols, &mx, &my);
                    last_anim_tick = GetTickCount();
                } else {
                    int sidx = crow - 2;
                    const DiscreteSliderSpec *rs = row_specs[sidx];
                    if (mx >= rs->hit_x0 && mx <= rs->hit_x1) {
                        dragging_row = crow;
                        SetCapture(hwnd);
                        update_discrete_val(vals, 2, sidx, discrete_slider_x_to_val(rs, mx), rs);
                    } else {
                        update_discrete_val(vals, 2, sidx, vals[sidx] + rs->step_val, rs);
                    }
                }
            } else if (crow == 11) {
                running = FALSE;
            }
        }

        poll_submenu_mousemove(hwnd, &mx, &my);
        if (running && (dragging_row == 2 || dragging_row == 3)) {
            int sidx = dragging_row - 2;
            const DiscreteSliderSpec *rs = row_specs[sidx];
            update_discrete_val(vals, 2, sidx, discrete_slider_x_to_val(rs, mx), rs);
        }

        if (PeekMessageA(&msg, NULL, WM_LBUTTONUP, WM_LBUTTONUP, PM_REMOVE)) {
            if (dragging_row == 2 || dragging_row == 3) {
                int sidx = dragging_row - 2;
                const DiscreteSliderSpec *rs = row_specs[sidx];
                LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
                mx = (int)(short)LOWORD(glp);
                my = (int)(short)HIWORD(glp);
                update_discrete_val(vals, 2, sidx, discrete_slider_x_to_val(rs, mx), rs);
                dragging_row = 0;
                ReleaseCapture();
            }
        }

        int hover = (dragging_row >= 2 && dragging_row <= 3) ? dragging_row : hit_test_wide_panel(mx, my, 3);
        int info_hov = (!dragging_row && (hover == 2 || hover == 3) &&
                        hit_test_gameplay_info_btn(mx, my, hover))
                       ? hover : 0;
        G_MENU_HOVER = (DWORD)hover;

        if (running && !dragging_row) {
            if (PeekMessageA(&msg, NULL, WM_RBUTTONDOWN, WM_RBUTTONDOWN, PM_REMOVE)) {
                LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
                mx = (int)(short)LOWORD(glp);
                my = (int)(short)HIWORD(glp);
                int rrow = hit_test_wide_panel(mx, my, 3);
                if ((rrow == 2 || rrow == 3) && !hit_test_gameplay_info_btn(mx, my, rrow)) {
                    int sidx = rrow - 2;
                    const DiscreteSliderSpec *rs = row_specs[sidx];
                    update_discrete_val(vals, 2, sidx, vals[sidx] - rs->step_val, rs);
                } else {
                    running = FALSE;
                }
            } else if (PeekMessageA(&msg, NULL, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_REMOVE)) {
                int wdelta = (int)(short)HIWORD(msg.wParam);
                if ((hover == 2 || hover == 3) && wdelta != 0) {
                    int sidx = hover - 2;
                    const DiscreteSliderSpec *rs = row_specs[sidx];
                    int delta = (wdelta > 0) ? rs->step_val : -rs->step_val;
                    update_discrete_val(vals, 2, sidx, vals[sidx] + delta, rs);
                }
            }
        }

        if (running) {
            MSG kmsg;
            while (PeekMessageA(&kmsg, NULL, WM_KEYDOWN, WM_DEADCHAR, PM_REMOVE)) {
                if (kmsg.message == WM_KEYUP && kmsg.wParam == VK_ESCAPE) {
                    running = FALSE;
                    break;
                } else if (kmsg.message == WM_KEYDOWN &&
                           (kmsg.wParam == VK_LEFT || kmsg.wParam == VK_RIGHT)) {
                    if (hover == 2 || hover == 3) {
                        int sidx = hover - 2;
                        const DiscreteSliderSpec *rs = row_specs[sidx];
                        int delta = (kmsg.wParam == VK_RIGHT) ? rs->step_val : -rs->step_val;
                        update_discrete_val(vals, 2, sidx, vals[sidx] + delta, rs);
                    }
                }
            }
        }

        draw_wide_panel_base(ngi, svrt, spr, anim, hover, S_CAT_GAMEPLAY, rows, 3);
        draw_discrete_slider_row(ngi, svrt, 2, vals[0], hover == 2 && info_hov != 2, &space_spec, &cols);
        draw_discrete_slider_row(ngi, svrt, 3, vals[1], hover == 3 && info_hov != 3, &walk3d_spec, &cols);
        draw_info_icon_button(ngi, svrt, 2, info_hov == 2, &cols);
        draw_info_icon_button(ngi, svrt, 3, info_hov == 3, &cols);
        ngi->vrtFlush(svrt);

        DWORD now = GetTickCount();
        if (now - last_anim_tick >= 80u) {
            anim = (anim + 1) % 3;
            last_anim_tick = now;
        }
        Sleep(16);
        poll_cd_music(hwnd);
    }

    if (dragging_row != 0)
        ReleaseCapture();

    *pmx = mx;
    *pmy = my;
    *panim = anim;
}

#define CTRL_SPACE_VIS_ROWS    8
#define CTRL_FP_VIS_ROWS       9
#define CTRL_SB_X0             521
#define CTRL_SB_X1             536
#define CTRL_SB_TRK_Y1         264
#define CTRL_SB_THUMB_Y1       262
#define CTRL_SB_DN_Y0          266
#define CTRL_SB_DN_Y1          280

typedef struct {
    uint16_t    code;
    const char *key_ru;
    const char *key_en;
    const char *action_ru;
    const char *action_en;
} FpClassicBindEntry;

static const FpClassicBindEntry k_fp_classic_entries[16] = {
    { 0x148u,        "",           "",           S_FP_FORWARD_RU,        "Forward"                 },
    { 0x150u,        "",           "",           S_FP_BACKWARD_RU,       "Backward"                },
    { 0x14Bu,        "",           "",           S_FP_LEFT_RU,           "Strafe Left"             },
    { 0x14Du,        "",           "",           S_FP_RIGHT_RU,          "Strafe Right"            },
    { 0x11Du,        "Right Ctrl", "Right Ctrl", S_FP_CROUCH_RU,         "Stand / Crouch"          },
    { 0x052u,        "Num0",       "Num0",       S_FP_CLIMB_RU,          "Climb Wall"              },
    { CTRL_BIND_LMB, S_KEY_LMB_RU, "LMB",        S_FP_FIRE_PRIMARY_RU,   "Primary Weapon (Laser)"  },
    { CTRL_BIND_RMB, S_KEY_RMB_RU, "RMB",        S_FP_FIRE_SECONDARY_RU, "Secondary Weapon"        },
    { 0x002u,        "1",          "1",          S_FP_WEAPON_1_RU,       "Autocannon"              },
    { 0x003u,        "2",          "2",          S_FP_WEAPON_2_RU,       "Rocket Launcher"         },
    { 0x004u,        "3",          "3",          S_FP_WEAPON_3_RU,       "Special Rocket Launcher" },
    { 0x005u,        "4",          "4",          S_FP_CROSSHAIR_RU,      "Toggle Crosshair"        },
    { 0x036u,        "Shift",      "Shift",      S_FP_BINOCULARS_RU,     "Binoculars"              },
    { 0x04Eu,        "+",          "+",          S_FP_HELMET_OFF_RU,     "Helmet Off"              },
    { 0x04Au,        "-",          "-",          S_FP_HELMET_ON_RU,      "Helmet On"               },
    { 0x019u,        "P",          "P",          S_FP_PAUSE_RU,          "Pause"                   }
};

static const char *const k_fp_modern_labels_ru[FP_ACT_COUNT] = {
    S_FP_FORWARD_RU,
    S_FP_BACKWARD_RU,
    S_FP_LEFT_RU,
    S_FP_RIGHT_RU,
    S_FP_CROUCH_RU,
    S_FP_CLIMB_RU,
    S_FP_FIRE_PRIMARY_RU,
    S_FP_FIRE_SECONDARY_RU,
    S_FP_WEAPON_1_RU,
    S_FP_WEAPON_2_RU,
    S_FP_WEAPON_3_RU,
    S_FP_WEAPON_WHEEL_RU,
    S_FP_CROSSHAIR_RU,
    S_FP_BINOCULARS_RU,
    S_FP_HELMET_TOGGLE_RU
};

static const char *const k_fp_modern_labels_en[FP_ACT_COUNT] = {
    "Forward",
    "Backward",
    "Strafe Left",
    "Strafe Right",
    "Stand / Crouch",
    "Climb Wall",
    "Primary Weapon (Laser)",
    "Secondary Weapon",
    "Autocannon",
    "Rocket Launcher",
    "Special Rocket Launcher",
    "Cycle Secondary Weapon",
    "Toggle Crosshair",
    "Binoculars",
    "Toggle Helmet On/Off"
};

typedef struct {
    const char *key;
    const char *action_ru;
    const char *action_en;
} ControlBindEntry;

typedef struct {
    const char             *title_ru;
    const char             *title_en;
    const ControlBindEntry *items;
    int                     count;
} ControlBindSection;

static const ControlBindEntry k_space_classic_ship[] = {
    { "Num8",      "\xCF\xEE\xE2\xEE\xF0\xEE\xF2 \xE2\xED\xE8\xE7", "Pitch Down" },
    { "Num2",      "\xCF\xEE\xE2\xEE\xF0\xEE\xF2 \xE2\xE2\xE5\xF0\xF5", "Pitch Up" },
    { "Num4",      "\xCF\xEE\xE2\xEE\xF0\xEE\xF2 \xE2\xEB\xE5\xE2\xEE", "Turn Left" },
    { "Num6",      "\xCF\xEE\xE2\xEE\xF0\xEE\xF2 \xE2\xEF\xF0\xE0\xE2\xEE", "Turn Right" },
    { "Num9",      "\xC2\xF0\xE0\xF9\xE5\xED\xE8\xE5 \xEF\xEE \xF7\xE0\xF1\xEE\xE2\xEE\xE9 \xF1\xF2\xF0\xE5\xEB\xEA\xE5", "Roll Clockwise" },
    { "Num7",      "\xC2\xF0\xE0\xF9\xE5\xED\xE8\xE5 \xEF\xF0\xEE\xF2\xE8\xE2 \xF7\xE0\xF1\xEE\xE2\xEE\xE9 \xF1\xF2\xF0\xE5\xEB\xEA\xE8", "Roll Counter-Clockwise" },
    { "Num+",      "\xD3\xE2\xE5\xEB\xE8\xF7\xE5\xED\xE8\xE5 \xF1\xEA\xEE\xF0\xEE\xF1\xF2\xE8", "Increase Speed" },
    { "Num-",      "\xD3\xEC\xE5\xED\xFC\xF8\xE5\xED\xE8\xE5 \xF1\xEA\xEE\xF0\xEE\xF1\xF2\xE8", "Decrease Speed" },
    { "Num*",      "\xD4\xEE\xF0\xF1\xE0\xE6", "Afterburner" },
    { "Space",     "\xCE\xF1\xED\xEE\xE2\xED\xEE\xE5 \xEE\xF0\xF3\xE6\xE8\xE5", "Primary Weapon" },
    { "Enter",     "\xC7\xE0\xEF\xF3\xF1\xEA \xF0\xE0\xEA\xE5\xF2\xFB", "Launch Missile" },
    { "W",         "\xD1\xEC\xE5\xED\xE0 \xF2\xE8\xEF\xE0 \xF0\xE0\xEA\xE5\xF2\xFB", "Switch Missile Type" },
    { "Shift",     "\xD1\xE1\xF0\xEE\xF1 \xEC\xE8\xED-\xEE\xE1\xEC\xE0\xED\xEE\xEA", "Drop Decoy Mine" },
    { "Num0",      "\xC7\xE0\xEF\xF3\xF1\xEA \xE4\xF0\xEE\xED\xE0", "Launch Drone" },
    { "Num.",      "\xC2\xEE\xE7\xE2\xF0\xE0\xF2 \xE2\xFB\xE1\xF0\xE0\xED\xED\xEE\xE3\xEE \xE4\xF0\xEE\xED\xE0", "Recall Selected Drone" },
    { "A",         "\xCF\xE5\xF0\xE5\xEA\xEB\xFE\xF7\xE5\xED\xE8\xE5 \xE0\xE2\xF2\xEE\xEF\xE8\xEB\xEE\xF2\xE0", "Toggle Autopilot" },
    { "Backspace", "\xC7\xE0\xE4\xED\xE8\xE9 \xE2\xE8\xE4", "Rear View" },
    { "Ctrl",      "\xC2\xFB\xE1\xEE\xF0 \xF6\xE5\xEB\xE8 \xEF\xE5\xF0\xE5\xE4 \xEF\xF0\xE8\xF6\xE5\xEB\xEE\xEC", "Target in Crosshair" },
    { "Z",         "\xC2\xFB\xE1\xEE\xF0 \xF1\xEB\xE5\xE4\xF3\xFE\xF9\xE5\xE9 \xF6\xE5\xEB\xE8", "Select Next Target" },
    { "Num/",      "\xC0\xEA\xF2\xE8\xE2\xE0\xF6\xE8\xFF \xF0\xE5\xE6\xE8\xEC\xE0 \xF1\xF2\xFB\xEA\xEE\xE2\xEA\xE8", "Activate Docking Mode" }
};

static const ControlBindEntry k_space_classic_info[] = {
    { "Tab", "\xCF\xE5\xF0\xE5\xEA\xEB\xFE\xF7\xE5\xED\xE8\xE5 \xE0\xEA\xF2\xE8\xE2\xED\xEE\xE9 \xEF\xE0\xED\xE5\xEB\xE8", "Switch Active Panel" },
    { "F1",  "\xD0\xE5\xE6\xE8\xEC \xF1\xE2\xFF\xE7\xE8 \xF1 \xEA\xEE\xF0\xE0\xE1\xEB\xFF\xEC\xE8", "Ship Communications" },
    { "F2",  "\xD1\xEE\xE4\xE5\xF0\xE6\xE8\xEC\xEE\xE5 \xF2\xF0\xFE\xEC\xE0", "Cargo Hold" },
    { "F3",  "\xC7\xE2\xE5\xE7\xE4\xED\xE0\xFF \xEA\xE0\xF0\xF2\xE0", "Star Map" },
    { "F4",  "\xC8\xED\xF4\xEE\xF0\xEC\xE0\xF6\xE8\xFF \xEE \xEF\xEB\xE0\xED\xE5\xF2\xE0\xF5 \xE2 \xF1\xE8\xF1\xF2\xE5\xEC\xE5", "System Planets Info" },
    { "F5",  "\xD1\xEE\xF1\xF2\xEE\xFF\xED\xE8\xE5 \xF1\xE8\xF1\xF2\xE5\xEC Parkan", "Parkan Systems Status" },
    { "F6",  "\xD1\xEE\xF1\xF2\xEE\xFF\xED\xE8\xE5 \xEF\xEE\xEC\xE5\xF7\xE5\xED\xED\xEE\xE3\xEE \xEA\xEE\xF0\xE0\xE1\xEB\xFF", "Targeted Ship Status" },
    { "F7",  "\xC3\xEB\xE0\xE2\xED\xFB\xE9 \xFD\xEA\xF0\xE0\xED", "Main Screen" }
};

static const ControlBindEntry k_space_classic_energy[] = {
    { "S", "\xC7\xE0\xF9\xE8\xF2\xE0", "Shield" },
    { "B", "\xC1\xEE\xE9", "Battle" },
    { "G", "\xCE\xF0\xF3\xE6\xE8\xE5", "Gun" },
    { "F", "\xCF\xEE\xEB\xE5\xF2", "Flight" },
    { "H", "\xCE\xF5\xEE\xF2\xE0", "Hunting" },
    { "E", "\xC4\xE2\xE8\xE3\xE0\xF2\xE5\xEB\xFC", "Engine" },
    { "P", "\xCF\xEE\xE3\xEE\xED\xFF", "Pursuit" },
    { "R", "\xD0\xE0\xE4\xE0\xF0", "Radar" },
    { "D", "\xC1\xE0\xEB\xE0\xED\xF1", "Balance" }
};

static const ControlBindSection k_space_classic_sections[3] = {
    { S_SEC_FLIGHT_RU, "Flight",              k_space_classic_ship,   (int)(sizeof(k_space_classic_ship) / sizeof(k_space_classic_ship[0])) },
    { S_SEC_INFO_RU,   "Information",         k_space_classic_info,   (int)(sizeof(k_space_classic_info) / sizeof(k_space_classic_info[0])) },
    { S_SEC_ENERGY_RU, "Energy Distribution", k_space_classic_energy, (int)(sizeof(k_space_classic_energy) / sizeof(k_space_classic_energy[0])) }
};

typedef struct {
    const char *title_ru;
    const char *title_en;
    const int  *acts;
    int         count;
} SpaceDynamicSection;

static const int k_space_modern_flight_acts[] = {
    SP_ACT_PITCH_DOWN, SP_ACT_PITCH_UP, SP_ACT_YAW_LEFT, SP_ACT_YAW_RIGHT,
    SP_ACT_ROLL_CW, SP_ACT_ROLL_CCW, SP_ACT_ACCEL, SP_ACT_DECEL, SP_ACT_AFTERBURN,
    SP_ACT_FIRE_MAIN, SP_ACT_FIRE_MISSILE, SP_ACT_NEXT_MISSILE, SP_ACT_DROP_MINE,
    SP_ACT_LAUNCH_DRONE, SP_ACT_RECALL_DRONE, SP_ACT_AUTOPILOT, SP_ACT_REAR_VIEW,
    SP_ACT_TARGET_CENTER, SP_ACT_TARGET_NEXT, SP_ACT_DOCK, SP_ACT_MANUAL_FLIGHT
};

static const int k_space_modern_info_acts[] = {
    SP_ACT_PANEL_SWAP, SP_ACT_MFD_COMM, SP_ACT_MFD_CARGO, SP_ACT_MFD_MAP,
    SP_ACT_MFD_PLANETS, SP_ACT_MFD_STATUS, SP_ACT_MFD_TARGET, SP_ACT_MFD_MAIN,
    SP_ACT_TOGGLE_HUD
};

static const int k_space_modern_energy_acts[] = {
    SP_ACT_ENG_WHEEL
};

static const SpaceDynamicSection k_space_modern_sections[3] = {
    { S_SEC_FLIGHT_RU, "Flight",              k_space_modern_flight_acts, (int)(sizeof(k_space_modern_flight_acts) / sizeof(k_space_modern_flight_acts[0])) },
    { S_SEC_INFO_RU,   "Information",         k_space_modern_info_acts,   (int)(sizeof(k_space_modern_info_acts)   / sizeof(k_space_modern_info_acts[0]))   },
    { S_SEC_ENERGY_RU, "Energy Distribution", k_space_modern_energy_acts, (int)(sizeof(k_space_modern_energy_acts) / sizeof(k_space_modern_energy_acts[0])) }
};

typedef struct {
    int gap;
    int inact_border;
    int inact_bg;
    int hov_border;
    int hov_bg;
    int act_border;
    int act_bg;
    int sec_act_border;
    int sec_act_bg;
    int sb_fill;
    int sb_fill_hov;
    int sb_dim;
} TabColors;

static int g_ctrl_space_classic_sec = 0;

static const int k_ctrl_tab_x0[3] = { 103, 249, 395 };
static const int k_ctrl_tab_x1[3] = { 244, 390, 536 };

static void calc_controls_sb_thumb(int count, int scroll, int vis_rows_max, int thumb_y0,
                                   int *out_y0, int *out_y1)
{
    int track_h = CTRL_SB_THUMB_Y1 - thumb_y0 + 1;
    int max_scroll = (count > vis_rows_max) ? (count - vis_rows_max) : 1;
    int thumb_h = (count > 0) ? (track_h * vis_rows_max) / count : track_h;
    if (thumb_h < 14)
        thumb_h = 14;
    if (thumb_h > track_h - 4)
        thumb_h = track_h - 4;
    int travel = track_h - thumb_h;
    int y0 = thumb_y0 + (scroll * travel + max_scroll / 2) / max_scroll;
    if (y0 < thumb_y0)
        y0 = thumb_y0;
    if (y0 > CTRL_SB_THUMB_Y1 - thumb_h + 1)
        y0 = CTRL_SB_THUMB_Y1 - thumb_h + 1;
    *out_y0 = y0;
    *out_y1 = y0 + thumb_h - 1;
}

static BOOL is_controls_reset_row(BOOL is_space, int active_tab, int active_sec, int idx)
{
    if (active_tab != CTRL_PROFILE_CUSTOM)
        return FALSE;
    if (is_space) {
        if (active_sec < 0 || active_sec >= 3)
            return FALSE;
        return (idx == k_space_modern_sections[active_sec].count);
    }
    return (idx == FP_ACT_COUNT);
}

static void get_controls_list_state(BOOL is_space, int active_tab, int active_sec,
                                    BOOL *out_has_sections, int *out_item_count,
                                    int *out_max_scroll, BOOL *out_has_sb)
{
    BOOL has_sec = is_space;
    int vis_max = is_space ? CTRL_SPACE_VIS_ROWS : CTRL_FP_VIS_ROWS;
    int cnt = 0;
    if (has_sec) {
        cnt = (active_tab == CTRL_PROFILE_CLASSIC)
              ? k_space_classic_sections[active_sec].count
              : k_space_modern_sections[active_sec].count;
        if (active_tab == CTRL_PROFILE_CUSTOM)
            cnt += 1;
    } else {
        cnt = (active_tab == CTRL_PROFILE_CLASSIC)
              ? (int)(sizeof(k_fp_classic_entries) / sizeof(k_fp_classic_entries[0]))
              : FP_ACT_COUNT;
        if (active_tab == CTRL_PROFILE_CUSTOM)
            cnt += 1;
    }
    int ms = (cnt > vis_max) ? (cnt - vis_max) : 0;
    if (out_has_sections) *out_has_sections = has_sec;
    if (out_item_count)   *out_item_count   = cnt;
    if (out_max_scroll)   *out_max_scroll   = ms;
    if (out_has_sb)       *out_has_sb       = (ms > 0);
}

static int get_controls_action_id(BOOL is_space, int active_tab, int active_sec, int idx)
{
    if (active_tab == CTRL_PROFILE_CLASSIC)
        return -1;
    if (is_space) {
        if (active_sec < 0 || active_sec >= 3)
            return -1;
        if (idx < 0 || idx >= k_space_modern_sections[active_sec].count)
            return -1;
        return k_space_modern_sections[active_sec].acts[idx];
    }
    if (idx < 0 || idx >= FP_ACT_COUNT)
        return -1;
    return idx;
}

static const char *get_space_action_label(int act_id)
{
    if (act_id >= 0 && act_id < 20)
        return G_ENG() ? k_space_classic_ship[act_id].action_en : k_space_classic_ship[act_id].action_ru;
    if (act_id >= 20 && act_id < 28)
        return G_ENG() ? k_space_classic_info[act_id - 20].action_en : k_space_classic_info[act_id - 20].action_ru;
    if (act_id == SP_ACT_TOGGLE_HUD)
        return S_TOGGLE_HUD;
    if (act_id == SP_ACT_ENG_WHEEL)
        return S_ENG_WHEEL;
    if (act_id == SP_ACT_MANUAL_FLIGHT)
        return S_MANUAL_FLIGHT;
    return "";
}

static void format_fp_bind_name(uint16_t code, char *out, size_t cap)
{
    if (code == CTRL_BIND_WHEEL_BOTH) {
        lstrcpynA(out, S_KEY_WHEEL_BOTH, (int)cap);
        return;
    }
    controls_format_bind_name(code, FALSE, out, cap);
}

static void get_controls_row_data(BOOL is_space, int active_tab, int active_sec, int idx,
                                  const ControlsConfig *staged,
                                  const char **out_action, char *out_key, size_t key_cap,
                                  int *out_act_id, uint16_t *out_code)
{
    if (!is_space) {
        if (active_tab == CTRL_PROFILE_CLASSIC) {
            *out_action = G_ENG() ? k_fp_classic_entries[idx].action_en : k_fp_classic_entries[idx].action_ru;
            lstrcpynA(out_key, G_ENG() ? k_fp_classic_entries[idx].key_en : k_fp_classic_entries[idx].key_ru, (int)key_cap);
            *out_act_id = -1;
            if (out_code) *out_code = k_fp_classic_entries[idx].code;
            return;
        }
        int act_id = get_controls_action_id(FALSE, active_tab, active_sec, idx);
        *out_act_id = act_id;
        *out_action = (act_id >= 0 && act_id < FP_ACT_COUNT)
                      ? (G_ENG() ? k_fp_modern_labels_en[act_id] : k_fp_modern_labels_ru[act_id])
                      : "";
        uint16_t code = (active_tab == CTRL_PROFILE_MODERN)
                        ? controls_get_fp_modern_default(act_id)
                        : staged->fp_custom[act_id];
        if (out_code) *out_code = code;
        format_fp_bind_name(code, out_key, key_cap);
        return;
    }

    if (active_tab == CTRL_PROFILE_CLASSIC) {
        *out_action = G_ENG() ? k_space_classic_sections[active_sec].items[idx].action_en
                              : k_space_classic_sections[active_sec].items[idx].action_ru;
        lstrcpynA(out_key, k_space_classic_sections[active_sec].items[idx].key, (int)key_cap);
        *out_act_id = -1;
        if (out_code) *out_code = CTRL_BIND_NONE;
        return;
    }

    int act_id = get_controls_action_id(TRUE, active_tab, active_sec, idx);
    *out_act_id = act_id;
    *out_action = get_space_action_label(act_id);
    uint16_t code = (active_tab == CTRL_PROFILE_MODERN)
                    ? controls_get_modern_default(act_id)
                    : staged->space_custom[act_id];
    if (out_code) *out_code = code;
    controls_format_bind_name(code, FALSE, out_key, key_cap);
}

static BOOL is_arrow_scancode(uint16_t sc)
{
    return (sc == 0x148u || sc == 0x150u || sc == 0x14Bu || sc == 0x14Du);
}

static void draw_arrow_icon(const NgiApi *ngi, void *svrt, int col, int cx, int cy, uint16_t sc)
{
    if (sc == 0x148u) { /* Вверх */
        for (int k = 0; k < 4; ++k)
            ngi->vrtRectangle(svrt, col, cx - k, cy - 4 + k, cx + k, cy - 4 + k);
        ngi->vrtRectangle(svrt, col, cx - 1, cy, cx + 1, cy + 4);
    } else if (sc == 0x150u) { /* Вниз */
        ngi->vrtRectangle(svrt, col, cx - 1, cy - 4, cx + 1, cy);
        for (int k = 0; k < 4; ++k)
            ngi->vrtRectangle(svrt, col, cx - (3 - k), cy + 1 + k, cx + (3 - k), cy + 1 + k);
    } else if (sc == 0x14Bu) { /* Влево */
        for (int k = 0; k < 4; ++k)
            ngi->vrtRectangle(svrt, col, cx - 4 + k, cy - k, cx - 4 + k, cy + k);
        ngi->vrtRectangle(svrt, col, cx, cy - 1, cx + 4, cy + 1);
    } else if (sc == 0x14Du) { /* Вправо */
        ngi->vrtRectangle(svrt, col, cx - 4, cy - 1, cx, cy + 1);
        for (int k = 0; k < 4; ++k)
            ngi->vrtRectangle(svrt, col, cx + 1 + k, cy - (3 - k), cx + 1 + k, cy + (3 - k));
    }
}

static int clamp_scroll(int scroll, int max_scroll)
{
    if (scroll < 0)
        return 0;
    if (scroll > max_scroll)
        return max_scroll;
    return scroll;
}

static int hit_test_controls_profile(int mx, int my, BOOL has_sections, BOOL has_scrollbar,
                                       BOOL editable, int visible_rows)
{
    int list_top = has_sections ? 147 : 130;
    int sb_up_y0 = list_top;
    int sb_up_y1 = list_top + 14;
    int sb_trk_y0 = list_top + 16;

    if (mx >= 465 && mx <= 560 && my >= 79 && my <= 93)
        return 11; /* Назад */
    if (my >= 113 && my <= 127) {
        for (int t = 0; t < 3; ++t) {
            if (mx >= k_ctrl_tab_x0[t] && mx <= k_ctrl_tab_x1[t])
                return t + 1;
        }
    }
    if (has_sections && my >= 130 && my <= 144) {
        for (int s = 0; s < 3; ++s) {
            if (mx >= k_ctrl_tab_x0[s] && mx <= k_ctrl_tab_x1[s])
                return 21 + s;
        }
    }
    if (has_scrollbar && mx >= CTRL_SB_X0 && mx <= CTRL_SB_X1) {
        if (my >= sb_up_y0 && my <= sb_up_y1)
            return 31;
        if (my >= sb_trk_y0 && my <= CTRL_SB_TRK_Y1)
            return 32;
        if (my >= CTRL_SB_DN_Y0 && my <= CTRL_SB_DN_Y1)
            return 33;
    }
    if (editable) {
        int max_x = has_scrollbar ? 518 : 536;
        for (int i = 0; i < visible_rows; ++i) {
            int rtop = list_top + i * 17;
            int rbot = rtop + 14;
            if (mx >= 103 && mx <= max_x && my >= rtop && my <= rbot)
                return 40 + i;
        }
    }
    return 0;
}

static void draw_controls_profile_panel(const NgiApi *ngi, void *svrt, void **spr,
                                        int anim, int hover, const char *title,
                                        BOOL is_space, int active_tab, BOOL has_sections,
                                        int active_sec, int scroll, BOOL dragging_sb,
                                        int capturing_act, const ControlsConfig *staged,
                                        const TabColors *cols)
{
    const char *tab_labels[3] = {
        S_CTRL_TAB_CLASSIC,
        S_CTRL_TAB_MODERN,
        S_CTRL_TAB_CUSTOM
    };

    ngi->vrtPutNgb(svrt, spr[28]);
    draw_panel_top_right_back(ngi, svrt, spr, anim, hover == 11);

    int title_len = (int)strlen(title);
    int title_w = measure_ngi_text(ngi, G_FONT_HI, title, title_len);
    ngi->vrtTextOut(svrt, G_FONT_HI, title, title_len, 211 - title_w / 2, 82);

    /* Индикаторы верхней строки (ряд 1) */
    ngi->vrtPutNgb(svrt, spr[(hover >= 1 && hover <= 3 ? 62 : 32) + anim]);

    /* Закрашиваем рамку первой строки под фон панели, затем рисуем 3 вкладки */
    ngi->vrtRectangle(svrt, cols->gap, 103, 113, 536, 127);

    for (int t = 0; t < 3; ++t) {
        int x0 = k_ctrl_tab_x0[t];
        int x1 = k_ctrl_tab_x1[t];
        int border = cols->inact_border;
        int bg     = cols->inact_bg;
        void *font = G_FONT_NORM;

        if (active_tab == t) {
            border = cols->act_border;
            bg     = cols->act_bg;
            font   = G_FONT_HI;
        } else if (hover == t + 1) {
            border = cols->hov_border;
            bg     = cols->hov_bg;
            font   = G_FONT_HI;
        }

        ngi->vrtRectangle(svrt, border, x0, 113, x1, 127);
        ngi->vrtRectangle(svrt, bg, x0 + 1, 114, x1 - 1, 126);

        int len = (int)strlen(tab_labels[t]);
        int tw  = measure_ngi_text(ngi, font, tab_labels[t], len);
        int tx  = x0 + ((x1 - x0 + 1) - tw) / 2;
        ngi->vrtTextOut(svrt, font, tab_labels[t], len, tx, 116);
    }

    if (has_sections) {
        /* Подразделы в первой строке контента (ряд 2, y = 130..144) */
        ngi->vrtPutNgb(svrt, spr[(hover >= 21 && hover <= 23 ? 65 : 35) + anim]);
        ngi->vrtRectangle(svrt, cols->gap, 103, 130, 536, 144);

        for (int s = 0; s < 3; ++s) {
            int x0 = k_ctrl_tab_x0[s];
            int x1 = k_ctrl_tab_x1[s];
            int border = cols->inact_border;
            int bg     = cols->inact_bg;
            void *font = G_FONT_NORM;

            if (active_sec == s) {
                border = cols->sec_act_border;
                bg     = cols->sec_act_bg;
                font   = G_FONT_HI;
            } else if (hover == 21 + s) {
                border = cols->hov_border;
                bg     = cols->hov_bg;
                font   = G_FONT_HI;
            }

            ngi->vrtRectangle(svrt, border, x0, 130, x1, 144);
            ngi->vrtRectangle(svrt, bg, x0 + 1, 131, x1 - 1, 143);

            const char *stitle = (active_tab == CTRL_PROFILE_CLASSIC)
                                 ? (G_ENG() ? k_space_classic_sections[s].title_en : k_space_classic_sections[s].title_ru)
                                 : (G_ENG() ? k_space_modern_sections[s].title_en  : k_space_modern_sections[s].title_ru);
            int len = (int)strlen(stitle);
            int tw  = measure_ngi_text(ngi, font, stitle, len);
            int tx  = x0 + ((x1 - x0 + 1) - tw) / 2;
            ngi->vrtTextOut(svrt, font, stitle, len, tx, 133);
        }
    }

    int list_top    = has_sections ? 147 : 130;
    int vis_max     = is_space ? CTRL_SPACE_VIS_ROWS : CTRL_FP_VIS_ROWS;
    int row_spr_off = has_sections ? 2 : 1;
    int item_count  = 0;
    BOOL has_sb     = FALSE;
    get_controls_list_state(is_space, active_tab, active_sec, NULL, &item_count, NULL, &has_sb);

    if (has_sb) {
        ngi->vrtRectangle(svrt, cols->gap, 519, list_top, 536, 280);
        for (int i = 0; i < vis_max; ++i) {
            int rtop = list_top + i * 17;
            int rbot = rtop + 14;
            ngi->vrtRectangle(svrt, cols->inact_border, 518, rtop, 518, rbot);
        }
    }

    for (int i = 0; i < vis_max; ++i) {
        int idx = scroll + i;
        if (idx >= item_count)
            break;

        int rtop = list_top + i * 17;
        int rbot = rtop + 14;

        if (is_controls_reset_row(is_space, active_tab, active_sec, idx)) {
            BOOL is_row_hov = (hover == 40 + i);
            BOOL highlight  = (capturing_act < 0 && is_row_hov);
            ngi->vrtPutNgb(svrt, spr[(highlight ? 62 : 32) + (i + row_spr_off) * 3 + anim]);
            void *row_font = highlight ? G_FONT_HI : G_FONT_NORM;
            ngi->vrtTextOut(svrt, row_font, S_CTRL_RESET_DEFAULTS,
                            (int)strlen(S_CTRL_RESET_DEFAULTS), 110, rtop + 3);
            continue;
        }

        const char *act_text = "";
        char key_text[48] = {0};
        int act_id = -1;
        uint16_t key_code = CTRL_BIND_NONE;
        get_controls_row_data(is_space, active_tab, active_sec, idx, staged,
                              &act_text, key_text, sizeof(key_text), &act_id, &key_code);

        BOOL is_capturing = (active_tab == CTRL_PROFILE_CUSTOM && act_id >= 0 && act_id == capturing_act);
        BOOL is_row_hov   = (active_tab == CTRL_PROFILE_CUSTOM && hover == 40 + i);
        BOOL highlight    = (is_capturing || (capturing_act < 0 && is_row_hov));

        ngi->vrtPutNgb(svrt, spr[(highlight ? 62 : 32) + (i + row_spr_off) * 3 + anim]);

        void *row_font = highlight ? G_FONT_HI : G_FONT_NORM;
        ngi->vrtTextOut(svrt, row_font, act_text, (int)strlen(act_text), 110, rtop + 3);

        int kborder = cols->inact_border;
        int kbg     = cols->inact_bg;
        void *kfont = G_FONT_NORM;
        const char *kdisp = key_text;

        if (is_capturing) {
            kborder = cols->act_border;
            kbg     = cols->act_bg;
            kfont   = G_FONT_HI;
            kdisp   = S_BIND_PRESS_KEY;
        } else if (highlight) {
            kborder = cols->hov_border;
            kbg     = cols->hov_bg;
            kfont   = G_FONT_HI;
        }

        ngi->vrtRectangle(svrt, kborder, 388, rtop + 1, 512, rbot - 1);
        ngi->vrtRectangle(svrt, kbg,     389, rtop + 2, 511, rbot - 2);

        if (!is_capturing && is_arrow_scancode(key_code)) {
            draw_arrow_icon(ngi, svrt, highlight ? cols->sb_fill_hov : cols->sb_fill,
                            450, rtop + 7, key_code);
        } else {
            int klen = (int)strlen(kdisp);
            int kw   = measure_ngi_text(ngi, kfont, kdisp, klen);
            int kx   = 388 + ((512 - 388 + 1) - kw) / 2;
            ngi->vrtTextOut(svrt, kfont, kdisp, klen, kx, rtop + 3);
        }
    }

    if (has_sb) {
        int sb_up_y0    = list_top;
        int sb_up_y1    = list_top + 14;
        int sb_trk_y0   = list_top + 16;
        int sb_thumb_y0 = list_top + 18;
        int max_scroll  = item_count - vis_max;

        /* Кнопка вверх (521..536, sb_up_y0..sb_up_y1) */
        ngi->vrtRectangle(svrt, (hover == 31) ? cols->hov_border : cols->inact_border,
                          CTRL_SB_X0, sb_up_y0, CTRL_SB_X1, sb_up_y1);
        ngi->vrtRectangle(svrt, (hover == 31) ? cols->hov_bg : cols->inact_bg,
                          CTRL_SB_X0 + 1, sb_up_y0 + 1, CTRL_SB_X1 - 1, sb_up_y1 - 1);
        int up_col = (hover == 31) ? cols->sb_fill_hov : ((scroll > 0) ? cols->sb_fill : cols->sb_dim);
        for (int k = 0; k < 5; ++k)
            ngi->vrtRectangle(svrt, up_col, 528 - k, sb_up_y0 + 5 + k, 529 + k, sb_up_y0 + 5 + k);

        /* Дорожка полосы прокрутки (521..536, sb_trk_y0..264) */
        ngi->vrtRectangle(svrt, cols->inact_border,
                          CTRL_SB_X0, sb_trk_y0, CTRL_SB_X1, CTRL_SB_TRK_Y1);
        ngi->vrtRectangle(svrt, cols->inact_bg,
                          CTRL_SB_X0 + 1, sb_trk_y0 + 1, CTRL_SB_X1 - 1, CTRL_SB_TRK_Y1 - 1);

        int ty0 = 0, ty1 = 0;
        calc_controls_sb_thumb(item_count, scroll, vis_max, sb_thumb_y0, &ty0, &ty1);
        ngi->vrtRectangle(svrt, (dragging_sb || hover == 32) ? cols->sb_fill_hov : cols->sb_fill,
                          523, ty0, 534, ty1);

        /* Кнопка вниз (521..536, 266..280) */
        ngi->vrtRectangle(svrt, (hover == 33) ? cols->hov_border : cols->inact_border,
                          CTRL_SB_X0, CTRL_SB_DN_Y0, CTRL_SB_X1, CTRL_SB_DN_Y1);
        ngi->vrtRectangle(svrt, (hover == 33) ? cols->hov_bg : cols->inact_bg,
                          CTRL_SB_X0 + 1, CTRL_SB_DN_Y0 + 1, CTRL_SB_X1 - 1, CTRL_SB_DN_Y1 - 1);
        int dn_col = (hover == 33) ? cols->sb_fill_hov : ((scroll < max_scroll) ? cols->sb_fill : cols->sb_dim);
        for (int k = 0; k < 5; ++k)
            ngi->vrtRectangle(svrt, dn_col, 524 + k, 271 + k, 533 - k, 271 + k);
    }

    ngi->vrtFlush(svrt);
}

static void commit_captured_bind(ControlsConfig *staged, BOOL is_space, int *pcapturing_act, uint16_t bind)
{
    int act = *pcapturing_act;
    if (is_space) {
        if (act >= 0 && act < SP_ACT_COUNT) {
            for (int j = 0; j < SP_ACT_COUNT; ++j) {
                if (j != act && staged->space_custom[j] == bind)
                    staged->space_custom[j] = CTRL_BIND_NONE;
            }
            staged->space_custom[act] = bind;
        }
    } else if (act >= 0 && act < FP_ACT_COUNT && act != FP_ACT_WEAPON_WHEEL) {
        for (int j = 0; j < FP_ACT_COUNT; ++j) {
            if (j != act && staged->fp_custom[j] == bind)
                staged->fp_custom[j] = CTRL_BIND_NONE;
        }
        if ((bind == CTRL_BIND_WHEEL_UP || bind == CTRL_BIND_WHEEL_DOWN) &&
            staged->fp_custom[FP_ACT_WEAPON_WHEEL] == CTRL_BIND_WHEEL_BOTH)
            staged->fp_custom[FP_ACT_WEAPON_WHEEL] = CTRL_BIND_NONE;
        staged->fp_custom[act] = bind;
    }
    *pcapturing_act = -1;
}

static void run_controls_profile_submenu(const NgiApi *ngi, HWND hwnd, void **spr, void *svrt,
                                         const char *title, BOOL is_space, int *pactive_tab,
                                         int *pmx, int *pmy, int *panim)
{
    TabColors cols;
    cols.gap            = find_ngi_palette_color(ngi, 24, 16, 32);
    cols.inact_border   = find_ngi_palette_color(ngi, 98, 85, 106);
    cols.inact_bg       = find_ngi_palette_color(ngi, 16, 12, 16);
    cols.hov_border     = find_ngi_palette_color(ngi, 165, 150, 185);
    cols.hov_bg         = find_ngi_palette_color(ngi, 49, 28, 49);
    cols.act_border     = find_ngi_palette_color(ngi, 245, 220, 30);
    cols.act_bg         = find_ngi_palette_color(ngi, 57, 40, 65);
    cols.sec_act_border = find_ngi_palette_color(ngi, 40, 220, 40);
    cols.sec_act_bg     = find_ngi_palette_color(ngi, 25, 65, 25);
    cols.sb_fill        = find_ngi_palette_color(ngi, 40, 220, 40);
    cols.sb_fill_hov    = find_ngi_palette_color(ngi, 245, 220, 30);
    cols.sb_dim         = find_ngi_palette_color(ngi, 70, 60, 82);

    ControlsConfig staged;
    controls_config_get(&staged);
    *pactive_tab = is_space ? staged.space_profile : staged.fp_profile;

    int vis_max = is_space ? CTRL_SPACE_VIS_ROWS : CTRL_FP_VIS_ROWS;
    int thumb_y0 = (is_space ? 147 : 130) + 18;
    int anim = *panim;
    DWORD last_anim_tick = GetTickCount();
    int mx = *pmx, my = *pmy;
    int scroll = 0;
    BOOL dragging_sb = FALSE;
    int drag_grab_off = 0;
    int capturing_act = -1;
    BOOL eat_esc_up = FALSE;
    BOOL running = TRUE;

    while (running) {
        poll_non_input_messages();

        BOOL has_sections = FALSE;
        int item_count = 0;
        int max_scroll = 0;
        BOOL has_sb = FALSE;
        get_controls_list_state(is_space, *pactive_tab, g_ctrl_space_classic_sec,
                                &has_sections, &item_count, &max_scroll, &has_sb);

        int vis_rows = item_count - scroll;
        if (vis_rows < 0) vis_rows = 0;
        if (vis_rows > vis_max) vis_rows = vis_max;
        BOOL editable = (*pactive_tab == CTRL_PROFILE_CUSTOM);

        MSG msg;
        if (capturing_act >= 0) {
            poll_submenu_mousemove(hwnd, &mx, &my);
            while (PeekMessageA(&msg, NULL, WM_LBUTTONUP, WM_LBUTTONUP, PM_REMOVE)) {}
            while (PeekMessageA(&msg, NULL, WM_RBUTTONUP, WM_RBUTTONUP, PM_REMOVE)) {}
            while (PeekMessageA(&msg, NULL, WM_MBUTTONUP, WM_MBUTTONUP, PM_REMOVE)) {}
            while (PeekMessageA(&msg, NULL, WM_XBUTTONUP, WM_XBUTTONUP, PM_REMOVE)) {}

            uint16_t extra_mouse_bind = controls_capture_extra_mouse_poll(hwnd);
            if (extra_mouse_bind != CTRL_BIND_NONE) {
                commit_captured_bind(&staged, is_space, &capturing_act, extra_mouse_bind);
            } else if (PeekMessageA(&msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
                commit_captured_bind(&staged, is_space, &capturing_act, CTRL_BIND_LMB);
            } else if (PeekMessageA(&msg, NULL, WM_RBUTTONDOWN, WM_RBUTTONDOWN, PM_REMOVE)) {
                commit_captured_bind(&staged, is_space, &capturing_act, CTRL_BIND_RMB);
            } else if (PeekMessageA(&msg, NULL, WM_MBUTTONDOWN, WM_MBUTTONDOWN, PM_REMOVE)) {
                commit_captured_bind(&staged, is_space, &capturing_act, CTRL_BIND_MMB);
            } else if (PeekMessageA(&msg, NULL, WM_XBUTTONDOWN, WM_XBUTTONDOWN, PM_REMOVE) ||
                       PeekMessageA(&msg, NULL, WM_XBUTTONDBLCLK, WM_XBUTTONDBLCLK, PM_REMOVE)) {
                uint16_t xb = controls_extract_xbutton_bind(msg.wParam);
                if (xb != CTRL_BIND_NONE)
                    commit_captured_bind(&staged, is_space, &capturing_act, xb);
            } else if (PeekMessageA(&msg, NULL, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_REMOVE)) {
                int wdelta = (int)(short)HIWORD(msg.wParam);
                if (wdelta != 0)
                    commit_captured_bind(&staged, is_space, &capturing_act,
                                         (wdelta > 0) ? CTRL_BIND_WHEEL_UP : CTRL_BIND_WHEEL_DOWN);
            } else {
                MSG kmsg;
                while (PeekMessageA(&kmsg, NULL, WM_KEYDOWN, WM_SYSKEYUP, PM_REMOVE)) {
                    if (kmsg.message == WM_KEYDOWN || kmsg.message == WM_SYSKEYDOWN) {
                        if (kmsg.wParam == VK_ESCAPE) {
                            capturing_act = -1;
                            eat_esc_up = TRUE;
                            break;
                        }
                        if (kmsg.wParam == VK_F4 && (kmsg.lParam & 0x20000000) != 0)
                            continue;
                        uint16_t sc = controls_extract_key_scancode(kmsg.wParam, kmsg.lParam);
                        if (sc != 0u) {
                            commit_captured_bind(&staged, is_space, &capturing_act, sc);
                            break;
                        }
                    }
                }
            }
        } else {
            while (PeekMessageA(&msg, NULL, WM_XBUTTONDOWN, WM_XBUTTONDBLCLK, PM_REMOVE)) {}
            if (PeekMessageA(&msg, NULL, WM_CAPTURECHANGED, WM_CAPTURECHANGED, PM_REMOVE)) {
                if ((HWND)msg.lParam != hwnd)
                    dragging_sb = FALSE;
            }

            if (PeekMessageA(&msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
                LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
                mx = (int)(short)LOWORD(glp);
                my = (int)(short)HIWORD(glp);
                int crow = hit_test_controls_profile(mx, my, has_sections, has_sb, editable, vis_rows);
                if (crow >= 1 && crow <= 3) {
                    if (*pactive_tab != crow - 1) {
                        *pactive_tab = crow - 1;
                        if (is_space)
                            staged.space_profile = *pactive_tab;
                        else
                            staged.fp_profile = *pactive_tab;
                        scroll = 0;
                    }
                } else if (crow >= 21 && crow <= 23) {
                    if (g_ctrl_space_classic_sec != crow - 21) {
                        g_ctrl_space_classic_sec = crow - 21;
                        scroll = 0;
                    }
                } else if (crow == 31) {
                    scroll = clamp_scroll(scroll - 1, max_scroll);
                } else if (crow == 33) {
                    scroll = clamp_scroll(scroll + 1, max_scroll);
                } else if (crow == 32 && has_sb) {
                    int ty0 = 0, ty1 = 0;
                    calc_controls_sb_thumb(item_count, scroll, vis_max, thumb_y0, &ty0, &ty1);
                    if (my >= ty0 && my <= ty1) {
                        dragging_sb = TRUE;
                        drag_grab_off = my - ty0;
                        SetCapture(hwnd);
                    } else if (my < ty0) {
                        scroll = clamp_scroll(scroll - vis_max, max_scroll);
                    } else {
                        scroll = clamp_scroll(scroll + vis_max, max_scroll);
                    }
                } else if (crow >= 40 && crow < 40 + vis_max && editable) {
                    int row_idx = scroll + (crow - 40);
                    if (is_controls_reset_row(is_space, *pactive_tab, g_ctrl_space_classic_sec, row_idx)) {
                        if (is_space) {
                            for (int a = 0; a < SP_ACT_COUNT; ++a)
                                staged.space_custom[a] = controls_get_modern_default(a);
                        } else {
                            for (int a = 0; a < FP_ACT_COUNT; ++a)
                                staged.fp_custom[a] = controls_get_fp_modern_default(a);
                        }
                    } else {
                        int act_id = get_controls_action_id(is_space, *pactive_tab, g_ctrl_space_classic_sec, row_idx);
                        if (!is_space && act_id == FP_ACT_WEAPON_WHEEL) {
                            if (staged.fp_custom[FP_ACT_WEAPON_WHEEL] == CTRL_BIND_WHEEL_BOTH) {
                                staged.fp_custom[FP_ACT_WEAPON_WHEEL] = CTRL_BIND_NONE;
                            } else {
                                for (int a = 0; a < FP_ACT_COUNT; ++a) {
                                    if (staged.fp_custom[a] == CTRL_BIND_WHEEL_UP ||
                                        staged.fp_custom[a] == CTRL_BIND_WHEEL_DOWN)
                                        staged.fp_custom[a] = CTRL_BIND_NONE;
                                }
                                staged.fp_custom[FP_ACT_WEAPON_WHEEL] = CTRL_BIND_WHEEL_BOTH;
                            }
                        } else if (act_id >= 0) {
                            MSG flush_msg;
                            while (PeekMessageA(&flush_msg, NULL, WM_XBUTTONDOWN, WM_XBUTTONDBLCLK, PM_REMOVE)) {}
                            while (PeekMessageA(&flush_msg, NULL, WM_MBUTTONDOWN, WM_MBUTTONDBLCLK, PM_REMOVE)) {}
                            while (PeekMessageA(&flush_msg, NULL, WM_RBUTTONDOWN, WM_RBUTTONDBLCLK, PM_REMOVE)) {}
                            while (PeekMessageA(&flush_msg, NULL, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_REMOVE)) {}
                            controls_capture_extra_mouse_begin(hwnd);
                            capturing_act = act_id;
                        }
                    }
                } else if (crow == 11) {
                    running = FALSE;
                }
            }

            poll_submenu_mousemove(hwnd, &mx, &my);
            if (running && dragging_sb && has_sb) {
                int ty0 = 0, ty1 = 0;
                calc_controls_sb_thumb(item_count, scroll, vis_max, thumb_y0, &ty0, &ty1);
                int thumb_h = ty1 - ty0 + 1;
                int track_h = CTRL_SB_THUMB_Y1 - thumb_y0 + 1;
                int travel = track_h - thumb_h;
                if (travel > 0) {
                    int want_y0 = my - drag_grab_off;
                    if (want_y0 < thumb_y0)
                        want_y0 = thumb_y0;
                    if (want_y0 > thumb_y0 + travel)
                        want_y0 = thumb_y0 + travel;
                    scroll = ((want_y0 - thumb_y0) * max_scroll + travel / 2) / travel;
                }
            }

            if (PeekMessageA(&msg, NULL, WM_LBUTTONUP, WM_LBUTTONUP, PM_REMOVE)) {
                if (dragging_sb) {
                    dragging_sb = FALSE;
                    ReleaseCapture();
                }
            }

            get_controls_list_state(is_space, *pactive_tab, g_ctrl_space_classic_sec,
                                    &has_sections, &item_count, &max_scroll, &has_sb);
            scroll = clamp_scroll(scroll, max_scroll);
            vis_rows = item_count - scroll;
            if (vis_rows < 0) vis_rows = 0;
            if (vis_rows > vis_max) vis_rows = vis_max;
            editable = (*pactive_tab == CTRL_PROFILE_CUSTOM);

            int hover = dragging_sb
                        ? 32
                        : hit_test_controls_profile(mx, my, has_sections, has_sb, editable, vis_rows);

            if (running && !dragging_sb) {
                if (PeekMessageA(&msg, NULL, WM_RBUTTONDOWN, WM_RBUTTONDOWN, PM_REMOVE)) {
                    running = FALSE;
                } else if (PeekMessageA(&msg, NULL, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_REMOVE)) {
                    int wdelta = (int)(short)HIWORD(msg.wParam);
                    if (has_sb && wdelta != 0)
                        scroll = clamp_scroll(scroll + (wdelta > 0 ? -1 : 1), max_scroll);
                }
            }

            if (running) {
                MSG kmsg;
                while (PeekMessageA(&kmsg, NULL, WM_KEYDOWN, WM_SYSKEYUP, PM_REMOVE)) {
                    if (kmsg.message == WM_SYSKEYDOWN || kmsg.message == WM_SYSKEYUP) {
                        if (kmsg.message == WM_SYSKEYDOWN && kmsg.wParam == VK_F4)
                            DefWindowProcA(hwnd, kmsg.message, kmsg.wParam, kmsg.lParam);
                        continue;
                    }
                    if (kmsg.message == WM_KEYDOWN && kmsg.wParam == VK_ESCAPE) {
                        eat_esc_up = FALSE;
                    } else if (kmsg.message == WM_KEYUP && kmsg.wParam == VK_ESCAPE) {
                        if (eat_esc_up) {
                            eat_esc_up = FALSE;
                        } else {
                            running = FALSE;
                            break;
                        }
                    } else if (kmsg.message == WM_KEYDOWN &&
                               (kmsg.wParam == VK_LEFT || kmsg.wParam == VK_RIGHT)) {
                        int dir = (kmsg.wParam == VK_RIGHT) ? 1 : 2;
                        if (has_sections && hover >= 21 && hover <= 23) {
                            g_ctrl_space_classic_sec = (g_ctrl_space_classic_sec + dir) % 3;
                        } else {
                            *pactive_tab = (*pactive_tab + dir) % 3;
                            if (is_space)
                                staged.space_profile = *pactive_tab;
                            else
                                staged.fp_profile = *pactive_tab;
                        }
                        scroll = 0;
                        get_controls_list_state(is_space, *pactive_tab, g_ctrl_space_classic_sec,
                                                &has_sections, &item_count, &max_scroll, &has_sb);
                    } else if (kmsg.message == WM_KEYDOWN && has_sb) {
                        if (kmsg.wParam == VK_UP)
                            scroll = clamp_scroll(scroll - 1, max_scroll);
                        else if (kmsg.wParam == VK_DOWN)
                            scroll = clamp_scroll(scroll + 1, max_scroll);
                        else if (kmsg.wParam == VK_PRIOR)
                            scroll = clamp_scroll(scroll - vis_max, max_scroll);
                        else if (kmsg.wParam == VK_NEXT)
                            scroll = clamp_scroll(scroll + vis_max, max_scroll);
                        else if (kmsg.wParam == VK_HOME)
                            scroll = 0;
                        else if (kmsg.wParam == VK_END)
                            scroll = max_scroll;
                    }
                }
            }
        }

        get_controls_list_state(is_space, *pactive_tab, g_ctrl_space_classic_sec,
                                &has_sections, &item_count, &max_scroll, &has_sb);
        scroll = clamp_scroll(scroll, max_scroll);
        vis_rows = item_count - scroll;
        if (vis_rows < 0) vis_rows = 0;
        if (vis_rows > vis_max) vis_rows = vis_max;
        editable = (*pactive_tab == CTRL_PROFILE_CUSTOM);

        int hover = (capturing_act >= 0)
                    ? 0
                    : (dragging_sb ? 32
                                   : hit_test_controls_profile(mx, my, has_sections, has_sb, editable, vis_rows));
        G_MENU_HOVER = (DWORD)hover;

        draw_controls_profile_panel(ngi, svrt, spr, anim, hover, title, is_space, *pactive_tab,
                                    has_sections, g_ctrl_space_classic_sec,
                                    scroll, dragging_sb, capturing_act, &staged, &cols);

        DWORD now = GetTickCount();
        if (now - last_anim_tick >= 80u) {
            anim = (anim + 1) % 3;
            last_anim_tick = now;
        }
        Sleep(16);
        poll_cd_music(hwnd);
    }

    if (dragging_sb)
        ReleaseCapture();

    if (is_space)
        staged.space_profile = *pactive_tab;
    else
        staged.fp_profile = *pactive_tab;
    controls_config_set(&staged);

    *pmx = mx;
    *pmy = my;
    *panim = anim;
}

static void commit_controls_settings(const int *vals, int count)
{
    if (count < 1)
        return;
    ControlsConfig cfg;
    controls_config_get(&cfg);
    cfg.mouse_sens_fp = vals[0];
    controls_config_set(&cfg);
}

static void run_controls_submenu(const NgiApi *ngi, HWND hwnd, void **spr, void *svrt,
                                 int *pmx, int *pmy, int *panim)
{
    static const SliderSpec sens_spec = {
        338, 490, 330, 498, 498,
        CTRL_SENS_MIN_PCT, CTRL_SENS_MAX_PCT, CTRL_SENS_STEP_PCT, 8, 6,
        NULL
    };
    const char *rows[3] = {
        S_CTRL_SPACE,
        S_CTRL_FIRST_PERSON,
        S_SENS_FP
    };

    SliderColors cols;
    cols.border       = find_ngi_palette_color(ngi, 125, 110, 150);
    cols.bg           = find_ngi_palette_color(ngi, 0, 0, 0);
    cols.seg_inactive = find_ngi_palette_color(ngi, 35, 75, 40);
    cols.fill_norm    = find_ngi_palette_color(ngi, 40, 220, 40);
    cols.fill_hov     = find_ngi_palette_color(ngi, 245, 220, 30);
    cols.thumb_norm   = find_ngi_palette_color(ngi, 200, 255, 200);
    cols.thumb_hov    = find_ngi_palette_color(ngi, 255, 255, 255);

    ControlsConfig cur_ctrl;
    controls_config_get(&cur_ctrl);
    int vals[1] = { cur_ctrl.mouse_sens_fp };

    int anim = *panim;
    DWORD last_anim_tick = GetTickCount();
    int mx = *pmx, my = *pmy;
    int dragging_row = 0;
    BOOL running = TRUE;

    while (running) {
        poll_non_input_messages();

        MSG msg;
        if (PeekMessageA(&msg, NULL, WM_CAPTURECHANGED, WM_CAPTURECHANGED, PM_REMOVE)) {
            if ((HWND)msg.lParam != hwnd)
                dragging_row = 0;
        }

        if (PeekMessageA(&msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
            int crow = hit_test_wide_panel(mx, my, 3);
            if (crow == 1 || crow == 2) {
                BOOL is_space = (crow == 1);
                controls_config_get(&cur_ctrl);
                int tab = is_space ? cur_ctrl.space_profile : cur_ctrl.fp_profile;
                run_controls_profile_submenu(ngi, hwnd, spr, svrt,
                                             is_space ? S_CTRL_SPACE : S_CTRL_FIRST_PERSON,
                                             is_space, &tab, &mx, &my, &anim);
                controls_config_get(&cur_ctrl);
                vals[0] = cur_ctrl.mouse_sens_fp;
                last_anim_tick = GetTickCount();
            } else if (crow == 3) {
                if (mx >= sens_spec.hit_x0 && mx <= sens_spec.hit_x1) {
                    dragging_row = 3;
                    SetCapture(hwnd);
                    update_slider_val(vals, 1, 0, slider_x_to_pct(&sens_spec, mx),
                                      &sens_spec, commit_controls_settings);
                } else {
                    update_slider_val(vals, 1, 0, vals[0] + sens_spec.step_pct,
                                      &sens_spec, commit_controls_settings);
                }
            } else if (crow == 11) {
                running = FALSE;
            }
        }

        poll_submenu_mousemove(hwnd, &mx, &my);
        if (running && dragging_row == 3) {
            update_slider_val(vals, 1, 0, slider_x_to_pct(&sens_spec, mx),
                              &sens_spec, commit_controls_settings);
        }

        if (PeekMessageA(&msg, NULL, WM_LBUTTONUP, WM_LBUTTONUP, PM_REMOVE)) {
            if (dragging_row == 3) {
                LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
                mx = (int)(short)LOWORD(glp);
                my = (int)(short)HIWORD(glp);
                update_slider_val(vals, 1, 0, slider_x_to_pct(&sens_spec, mx),
                                  &sens_spec, commit_controls_settings);
                dragging_row = 0;
                ReleaseCapture();
            }
        }

        int hover = (dragging_row == 3) ? 3 : hit_test_wide_panel(mx, my, 3);
        G_MENU_HOVER = (DWORD)hover;

        if (running && !dragging_row) {
            if (PeekMessageA(&msg, NULL, WM_RBUTTONDOWN, WM_RBUTTONDOWN, PM_REMOVE)) {
                LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
                mx = (int)(short)LOWORD(glp);
                my = (int)(short)HIWORD(glp);
                if (hit_test_wide_panel(mx, my, 3) == 3) {
                    update_slider_val(vals, 1, 0, vals[0] - sens_spec.step_pct,
                                      &sens_spec, commit_controls_settings);
                } else {
                    running = FALSE;
                }
            } else if (PeekMessageA(&msg, NULL, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_REMOVE)) {
                int wdelta = (int)(short)HIWORD(msg.wParam);
                if (hover == 3 && wdelta != 0) {
                    int delta = (wdelta > 0) ? sens_spec.step_pct : -sens_spec.step_pct;
                    update_slider_val(vals, 1, 0, vals[0] + delta,
                                      &sens_spec, commit_controls_settings);
                }
            }
        }

        if (running) {
            MSG kmsg;
            while (PeekMessageA(&kmsg, NULL, WM_KEYDOWN, WM_DEADCHAR, PM_REMOVE)) {
                if (kmsg.message == WM_KEYUP && kmsg.wParam == VK_ESCAPE) {
                    running = FALSE;
                    break;
                } else if (kmsg.message == WM_KEYDOWN &&
                           (kmsg.wParam == VK_LEFT || kmsg.wParam == VK_RIGHT)) {
                    if (hover == 3) {
                        int delta = (kmsg.wParam == VK_RIGHT) ? sens_spec.step_pct : -sens_spec.step_pct;
                        update_slider_val(vals, 1, 0, vals[0] + delta,
                                          &sens_spec, commit_controls_settings);
                    }
                }
            }
        }

        draw_wide_panel_base(ngi, svrt, spr, anim, hover, S_CAT_CONTROLS, rows, 3);
        draw_slider_row(ngi, svrt, 3, vals[0], hover == 3, &sens_spec, &cols);
        ngi->vrtFlush(svrt);

        DWORD now = GetTickCount();
        if (now - last_anim_tick >= 80u) {
            anim = (anim + 1) % 3;
            last_anim_tick = now;
        }
        Sleep(16);
        poll_cd_music(hwnd);
    }

    if (dragging_row != 0)
        ReleaseCapture();

    *pmx = mx;
    *pmy = my;
    *panim = anim;
}

static void fit_panel_text_width(const NgiApi *ngi, void *font, char *buf, int max_w)
{
    if (!ngi || !buf)
        return;
    int len = (int)strlen(buf);
    while (len > 0 && measure_ngi_text(ngi, font, buf, len) > max_w) {
        buf[--len] = '\0';
    }
}

static int run_save_load_slot_picker(const NgiApi *ngi, HWND hwnd, void **spr,
                                     BOOL is_load, int *pmx, int *pmy)
{
    const int cap_x = 68, cap_y = 68, cap_w = 504, cap_h = 224;
    int cap_xoff = get_menu_xoff(g_menu_in_walk3d);
    int phys_cap_x = cap_x + cap_xoff;
    size_t bg_cap = (size_t)cap_w * (size_t)cap_h * 4u;
    BYTE *saved_bg = (BYTE *)HeapAlloc(GetProcessHeap(), 0, bg_cap);
    BOOL has_bg = saved_bg ? ddraw_emu_capture_primary_rect(phys_cap_x, cap_y, cap_w, cap_h, saved_bg, bg_cap) : FALSE;

    if (g_menu_in_walk3d) {
        ddraw_emu_set_walk3d_dim_save(FALSE);
        ddraw_emu_set_walk3d_overlay_rect(68, 68, 572, 292);
    }

    void *svrt = ngi->vrtBind(G_MAIN_HDC, cap_x, cap_y, cap_w, cap_h, 0);
    if (svrt) {
        center_vrt_for_menu(svrt, cap_xoff);
        if (!g_menu_in_walk3d && !has_bg)
            space_hires_mark_2d_vrt_opaque(svrt);
    }
    if (!svrt) {
        if (g_menu_in_walk3d) {
            ddraw_emu_set_walk3d_overlay_rect(200, 92, 440, 296);
            ddraw_emu_set_walk3d_dim_save(TRUE);
        }
        if (has_bg)
            ddraw_emu_restore_primary_rect(phys_cap_x, cap_y, cap_w, cap_h, saved_bg);
        if (saved_bg)
            HeapFree(GetProcessHeap(), 0, saved_bg);
        return -1;
    }

    char row_texts[10][128];
    BOOL visible[10];
    BOOL selectable[10];
    ZeroMemory(row_texts, sizeof(row_texts));
    ZeroMemory(visible, sizeof(visible));
    ZeroMemory(selectable, sizeof(selectable));

    int first_free = -1;
    if (!is_load) {
        for (int i = 0; i < SAVE_MANUAL_SLOT_COUNT; ++i) {
            if (!autosave_slot_exists(i)) {
                first_free = i;
                break;
            }
        }
    }

    for (int i = 0; i < SAVE_MANUAL_SLOT_COUNT; ++i) {
        BOOL ex = autosave_slot_exists(i);
        if (ex) {
            char desc[96];
            if (!autosave_read_slot_desc(i, desc, sizeof(desc)))
                desc[0] = '\0';
            _snprintf_s(row_texts[i], sizeof(row_texts[i]), _TRUNCATE, S_SLOT_GAME_FMT, i, desc);
            visible[i] = TRUE;
            selectable[i] = TRUE;
        } else if (!is_load && i == first_free) {
            _snprintf_s(row_texts[i], sizeof(row_texts[i]), _TRUNCATE, S_SLOT_GAME_FMT, i, "");
            visible[i] = TRUE;
            selectable[i] = TRUE;
        }
    }

    if (autosave_slot_exists(SAVE_SLOT_AUTO)) {
        char auto_desc[96];
        if (!autosave_read_slot_desc(SAVE_SLOT_AUTO, auto_desc, sizeof(auto_desc)))
            auto_desc[0] = '\0';
        _snprintf_s(row_texts[SAVE_SLOT_AUTO], sizeof(row_texts[SAVE_SLOT_AUTO]),
                    _TRUNCATE, S_SLOT_AUTO_FMT, auto_desc);
        visible[SAVE_SLOT_AUTO] = TRUE;
        selectable[SAVE_SLOT_AUTO] = is_load ? TRUE : FALSE;
    }

    ngi->vrtRectangle(svrt, 0, cap_x, cap_y, cap_x + cap_w, cap_y + cap_h);

    const char *title = is_load ? S_LOAD_GAME : S_SAVE_GAME;
    int title_len = (int)strlen(title);
    int anim = 0;
    int mx = *pmx, my = *pmy;
    int chosen = -1;
    BOOL running = TRUE;

    while (running) {
        poll_non_input_messages();
        poll_submenu_mousemove(hwnd, &mx, &my);

        int hover = hit_test_wide_panel(mx, my, 10);
        if (hover >= 1 && hover <= 10 && !selectable[hover - 1])
            hover = 0;
        G_MENU_HOVER = (DWORD)hover;

        ngi->vrtPutNgb(svrt, spr[28]);
        draw_panel_top_right_btn(ngi, svrt, spr, anim, hover == 11, S_CANCEL);
        ngi->vrtTextOut(svrt, G_FONT_HI, title, title_len, 210 - title_len * 3, 82);

        for (int r = 0; r < 10; ++r) {
            if (!visible[r])
                continue;
            int y = 116 + r * 17;
            int row_id = r + 1;
            BOOL hov = (hover == row_id && selectable[r]);
            void *font = hov ? G_FONT_HI : G_FONT_NORM;
            if (selectable[r])
                ngi->vrtPutNgb(svrt, spr[(hov ? 62 : 32) + r * 3 + anim]);

            char draw_txt[128];
            lstrcpynA(draw_txt, row_texts[r], (int)sizeof(draw_txt));
            fit_panel_text_width(ngi, font, draw_txt, 420);
            ngi->vrtTextOut(svrt, font, draw_txt, (int)strlen(draw_txt), 110, y);
        }
        ngi->vrtFlush(svrt);

        anim = (anim + 1) % 3;
        Sleep(80);

        MSG msg;
        if (PeekMessageA(&msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
            int crow = hit_test_wide_panel(mx, my, 10);
            if (crow == 11) {
                chosen = -1;
                running = FALSE;
            } else if (crow >= 1 && crow <= 10 && selectable[crow - 1]) {
                chosen = crow - 1;
                running = FALSE;
            }
        } else if (PeekMessageA(&msg, NULL, WM_RBUTTONDOWN, WM_RBUTTONDOWN, PM_REMOVE)) {
            chosen = -1;
            running = FALSE;
        } else {
            MSG kmsg;
            while (PeekMessageA(&kmsg, NULL, WM_KEYDOWN, WM_DEADCHAR, PM_REMOVE)) {
                if (kmsg.message == WM_KEYUP && kmsg.wParam == VK_ESCAPE) {
                    chosen = -1;
                    running = FALSE;
                    break;
                }
            }
        }

        poll_cd_music(hwnd);
    }

    *pmx = mx;
    *pmy = my;

    ngi->vrtUnbind(svrt);
    if (g_menu_in_walk3d && chosen < 0) {
        ddraw_emu_set_walk3d_overlay_rect(200, 92, 440, 296);
        ddraw_emu_set_walk3d_dim_save(TRUE);
    }
    if (has_bg && (!g_menu_in_walk3d || chosen < 0))
        ddraw_emu_restore_primary_rect(phys_cap_x, cap_y, cap_w, cap_h, saved_bg);
    if (saved_bg)
        HeapFree(GetProcessHeap(), 0, saved_bg);

    return chosen;
}

static void run_settings_submenu(const NgiApi *ngi, HWND hwnd, void **spr, int *pmx, int *pmy)
{
    /* Захватываем фон первичной поверхности под широкое сабменю (68, 68, 504, 224) */
    const int cap_x = 68, cap_y = 68, cap_w = 504, cap_h = 224;
    int cap_xoff = get_menu_xoff(g_menu_in_walk3d);
    int phys_cap_x = cap_x + cap_xoff;
    size_t bg_cap = (size_t)cap_w * (size_t)cap_h * 4u;
    BYTE *saved_bg = (BYTE *)HeapAlloc(GetProcessHeap(), 0, bg_cap);
    BOOL has_bg = saved_bg ? ddraw_emu_capture_primary_rect(phys_cap_x, cap_y, cap_w, cap_h, saved_bg, bg_cap) : FALSE;

    void *svrt = ngi->vrtBind(G_MAIN_HDC, cap_x, cap_y, cap_w, cap_h, 0);
    if (!svrt) {
        if (has_bg)
            ddraw_emu_restore_primary_rect(phys_cap_x, cap_y, cap_w, cap_h, saved_bg);
        if (saved_bg) HeapFree(GetProcessHeap(), 0, saved_bg);
        return;
    }
    center_vrt_for_menu(svrt, cap_xoff);
    if (!g_menu_in_walk3d && !has_bg)
        space_hires_mark_2d_vrt_opaque(svrt);
    ngi->vrtRectangle(svrt, 0, cap_x, cap_y, cap_x + cap_w, cap_y + cap_h);
    ngi->vrtPutNgb(svrt, spr[28]);

    const char *hub_rows[4] = {
        S_CAT_VIDEO,
        S_CAT_AUDIO,
        S_CAT_CONTROLS,
        S_CAT_GAMEPLAY
    };

    int anim = 0;
    int mx = *pmx, my = *pmy;
    BOOL running = TRUE;

    while (running) {
        poll_non_input_messages();
        poll_submenu_mousemove(hwnd, &mx, &my);

        int hover = hit_test_wide_panel(mx, my, 4);
        G_MENU_HOVER = (DWORD)hover;

        draw_wide_panel_frame(ngi, svrt, spr, anim, hover, S_SETTINGS, hub_rows, 4);
        anim = (anim + 1) % 3;
        Sleep(80);

        MSG msg;
        if (PeekMessageA(&msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
            int crow = hit_test_wide_panel(mx, my, 4);
            if (crow == 1) {
                run_video_submenu(ngi, hwnd, spr, svrt, &mx, &my, &anim);
                hwnd = G_MAIN_HWND;
            } else if (crow == 2) {
                run_audio_submenu(ngi, hwnd, spr, svrt, &mx, &my, &anim);
            } else if (crow == 3) {
                run_controls_submenu(ngi, hwnd, spr, svrt, &mx, &my, &anim);
            } else if (crow == 4) {
                run_gameplay_submenu(ngi, hwnd, spr, svrt, &mx, &my, &anim);
            } else if (crow == 11) {
                running = FALSE;
            }
        } else if (PeekMessageA(&msg, NULL, WM_RBUTTONDOWN, WM_RBUTTONDOWN, PM_REMOVE)) {
            running = FALSE;
        } else {
            MSG kmsg;
            while (PeekMessageA(&kmsg, NULL, WM_KEYDOWN, WM_DEADCHAR, PM_REMOVE)) {
                if (kmsg.message == WM_KEYUP && kmsg.wParam == VK_ESCAPE) {
                    running = FALSE;
                    break;
                }
            }
        }

        poll_cd_music(hwnd);
    }

    *pmx = mx;
    *pmy = my;

    ngi->vrtUnbind(svrt);
    if (g_menu_in_walk3d) {
        ddraw_emu_set_walk3d_overlay_rect(200, 92, 440, 296);
        ddraw_emu_set_walk3d_dim_save(TRUE);
    }
    if (has_bg) {
        int cur_phys_x = cap_x + g_menu_xoff;
        ddraw_emu_restore_primary_rect(cur_phys_x, cap_y, cap_w, cap_h, saved_bg);
    }
    if (saved_bg)
        HeapFree(GetProcessHeap(), 0, saved_bg);
}

BOOL settings_menu_is_active(void)
{
    return g_menu_active;
}

BOOL settings_menu_is_paused(void)
{
    if (g_menu_active)
        return TRUE;
    if (g_in_walker_game) {
        uintptr_t wbase = (uintptr_t)GetModuleHandleA("walk3d.dll");
        if (wbase) {
            const volatile DWORD *p_pause = (const volatile DWORD *)(wbase + WR(0x163A78u));
            MEMORY_BASIC_INFORMATION mbi;
            if (VirtualQuery((const void *)p_pause, &mbi, sizeof(mbi)) &&
                mbi.State == MEM_COMMIT && *p_pause != 0u) {
                return TRUE;
            }
        }
    }
    return FALSE;
}

void settings_menu_sync_audio_pause_cap(void)
{
    audio_bridge_set_pause_cap(settings_menu_is_paused() ? audio_bridge_get_pause_max() : 100);
}

static void drain_input_messages(void)
{
    MSG msg;
    while (PeekMessageA(&msg, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE)) {}
    while (PeekMessageA(&msg, NULL, WM_MOUSEFIRST, WM_MOUSELAST, PM_REMOVE)) {}
}

static DWORD query_walk3d_ms(void)
{
    typedef DWORD (WINAPI *FnTimeGetTime)(void);
    static FnTimeGetTime s_tgt = NULL;
    static BOOL s_checked = FALSE;
    if (!s_checked) {
        s_checked = TRUE;
        HMODULE wm = GetModuleHandleA("winmm.dll");
        if (!wm)
            wm = GetModuleHandleA("WINMM.DLL");
        if (wm)
            s_tgt = (FnTimeGetTime)GetProcAddress(wm, "timeGetTime");
    }
    return s_tgt ? s_tgt() : GetTickCount();
}

static void run_escape_menu_common(BOOL in_walk3d)
{
    NgiApi ngi;
    if (!load_ngi_api(&ngi))
        return;
    if (!G_FONT_HI && !G_FONT_NORM)
        return;

    settings_menu_patch_fonts();

    g_menu_active = TRUE;
    g_menu_in_walk3d = in_walk3d;
    cursor_fix_clear_focus_pause_pending();
    settings_menu_sync_audio_pause_cap();

    HWND hwnd = G_MAIN_HWND;

    if (!in_walk3d) {
        controls_on_focus_lost(hwnd);
        if (G_CD_ENABLED != 0 && G_ACTIVE_SND != 0) {
            fn_stop_sound(G_SND_HANDLES[G_ACTIVE_SND]);
            G_ACTIVE_SND = 0;
        }
        if (G_ENG_SND_A == G_ENG_SND_B || G_ENG_SND_A == (DWORD)(-(LONG)G_ENG_SND_B)) {
            G_ENG_SND_A = (G_ENG_SPEED_FLAG == 0) ? G_GAME_SPEED : (DWORD)(-(LONG)G_GAME_SPEED);
            fn_stop_sound(G_IDLE_SND);
        }
        SetCursor(G_HCURSOR);
        if (!game_is_first_edition() && G_WALK3D_FLAG2 != 0 && G_MANUAL_FLIGHT != 0) {
            ShowCursor(TRUE);
            if (G_FLAG_AA44C != 0) {
                G_ENG_SND_A = (G_ENG_SPEED_FLAG != 0) ? (DWORD)(-(LONG)G_GAME_SPEED) : G_GAME_SPEED;
                G_FLAG_AA44C = 0;
                fn_stop_sound(G_IDLE_SND);
            }
        }

        G_SAVING_AA540 = 0;
        G_FLAG_AA4C4 = 0;
        G_FLAG_AA4B0 = 0;
        G_FLAG_AA4F4 = 0;
        G_FLAG_AA4DC = 0;
        G_FLAG_A6558 = 0;

        if (G_IN_WALK3D == 0 && G_MANUAL_FLIGHT != 0) {
            ngi.vrtPutNgb(G_HUD_VRT1, G_HUD_SPR1);
            ngi.vrtPutNgb(G_HUD_VRT2, G_HUD_SPR2);
            G_MANUAL_FLIGHT = 0;
            cursor_fix_clip_game_rect(NULL);
        }
    } else {
        ddraw_emu_set_walk3d_overlay_rect(200, 92, 440, 296);
        ddraw_emu_set_walk3d_dim_save(TRUE);
        /* Сбрасываем возможный уже стоящий в очереди WM_KEYUP открытия меню */
        MSG dummy;
        while (PeekMessageA(&dummy, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE)) {}
    }

    int no_saves = autosave_has_any_save() ? 0 : 1;

    void *lib = ngi.rsOpenLib("mmenu.lib", 0);
    if (!lib) {
        g_menu_in_walk3d = FALSE;
        g_menu_active = FALSE;
        settings_menu_sync_audio_pause_cap();
        return;
    }
    for (int i = 0; i < 92; ++i)
        G_SPRITES[i] = ngi.rsLoad(lib, i);
    ngi.rsCloseLib(lib);

    void *vrt = ngi.vrtBind(G_MAIN_HDC, 200, 92, 240, 204, 0);
    if (!vrt) {
        for (int i = 0; i < 92; ++i) {
            if (G_SPRITES[i]) ngi.ngiFree(G_SPRITES[i]);
        }
        g_menu_in_walk3d = FALSE;
        g_menu_active = FALSE;
        settings_menu_sync_audio_pause_cap();
        return;
    }

    g_menu_xoff = get_menu_xoff(in_walk3d);
    g_menu_pause_vrt = vrt;
    center_vrt_for_menu(vrt, g_menu_xoff);
    if (!in_walk3d)
        space_hires_mask_push_opaque_rect(200 + g_menu_xoff, 92, 240, 204);

    ngi.vrtRectangle(vrt, 0, 200, 92, 440, 296);
    ngi.vrtSetOrigin(vrt, 0, 16);
    ngi.vrtPutNgb(vrt, G_SPRITES[0]);

    char btn_texts[6][64];
    lstrcpynA(btn_texts[0], S_CANCEL, sizeof(btn_texts[0]));
    lstrcpynA(btn_texts[1], (!in_walk3d && G_DEAD_FLAG) ? S_RETRY : S_SAVE_GAME, sizeof(btn_texts[1]));
    lstrcpynA(btn_texts[2], no_saves ? S_NEW_GAME : S_LOAD_GAME, sizeof(btn_texts[2]));
    lstrcpynA(btn_texts[3], S_CREDITS, sizeof(btn_texts[3]));
    lstrcpynA(btn_texts[4], S_SETTINGS, sizeof(btn_texts[4]));
    lstrcpynA(btn_texts[5], S_QUIT_GAME, sizeof(btn_texts[5]));

    static const RECT m_rects[] = {
        { 334, 106, 427, 120 }, /* 1: Отменить */
        { 202, 140, 437, 154 }, /* 2: Сохранить Игру / Повторить Сначала */
        { 202, 174, 437, 188 }, /* 3: Загрузить Игру / Начать Новую Игру */
        { 202, 208, 437, 222 }, /* 4: Об Авторах */
        { 202, 234, 437, 248 }, /* 5: Настройки */
        { 202, 259, 437, 273 }, /* 6: Закончить Игру */
        { -1, -1, -1, -1 }
    };
    static const int m_cx[6] = { 382, 313, 313, 313, 313, 313 };
    static const int m_ty[6] = {  93, 127, 161, 195, 221, 246 };

    int anim = 0;
    int mx = in_walk3d ? 320 : ((int)G_MOUSE_X - g_menu_xoff);
    int my = in_walk3d ? 240 : (int)G_MOUSE_Y;
    BOOL esc_can_close = in_walk3d ? FALSE : TRUE;
    BOOL running = TRUE;

    while (running) {
        poll_non_input_messages();

        MSG msg;
        while (PeekMessageA(&msg, NULL, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
        }

        int hover = hit_test_rects(mx, my, m_rects) + 1; /* 0 = нет, 1..6 = кнопка */
        if (in_walk3d && hover == 2)
            hover = 0;
        G_MENU_HOVER = (DWORD)hover;

        /* Рисуем фон панели, затем плашки всех 6 кнопок, затем тексты поверх */
        ngi.vrtPutNgb(vrt, G_SPRITES[0]);
        for (int b = 1; b <= 6; ++b) {
            BOOL is_hov = (hover == b);
            void *s = NULL;
            int dy_shift = 0;

            if (b == 1) {
                s = is_hov ? NULL : G_SPRITES[1 + anim];
            } else if (b == 2) {
                s = in_walk3d ? NULL : G_SPRITES[(is_hov ? 16 : 4) + anim];
            } else if (b == 3) {
                s = G_SPRITES[(is_hov ? 19 : 7) + anim];
            } else if (b == 4) {
                s = G_SPRITES[(is_hov ? 22 : 10) + anim];
            } else if (b == 5) {
                s = G_SPRITES[(is_hov ? 22 : 10) + anim];
                dy_shift = 26;
            } else {
                s = G_SPRITES[(is_hov ? 25 : 13) + anim];
            }

            if (s) {
                if (dy_shift)
                    ngi.ngiShiftNgbOrigin(s, 0, dy_shift);
                ngi.vrtPutNgb(vrt, s);
                if (dy_shift)
                    ngi.ngiShiftNgbOrigin(s, 0, -dy_shift);
            }
        }

        for (int b = 1; b <= 6; ++b) {
            void *font = (hover == b) ? G_FONT_HI : G_FONT_NORM;
            if (!font)
                font = G_FONT_NORM ? G_FONT_NORM : G_FONT_HI;
            int len = (int)strlen(btn_texts[b - 1]);
            if (font)
                ngi.vrtTextOut(vrt, font, btn_texts[b - 1], len, m_cx[b - 1] - len * 3, m_ty[b - 1]);
        }

        ngi.vrtFlush(vrt);
        anim = (anim + 1) % 3;
        Sleep(80);

        if (PeekMessageA(&msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
            int btn = hit_test_rects(mx, my, m_rects) + 1;
            G_MENU_HOVER = (DWORD)btn;

            switch (btn) {
            case 1: /* Отменить */
                if (!in_walk3d && G_DEAD_FLAG) {
                    fn_free_world(G_PAUSE_DATA_PTR);
                    fn_cleanup_state();
                    fn_load_sector("starsec0.dbn");
                }
                running = FALSE;
                break;

            case 2: /* Сохранить Игру / Повторить Сначала */
                if (in_walk3d)
                    break;
                if (G_DEAD_FLAG) {
                    fn_free_world(G_PAUSE_DATA_PTR);
                    fn_cleanup_state();
                    fn_load_sector("starsec0.dbn");
                    running = FALSE;
                } else {
                    int slot = run_save_load_slot_picker(&ngi, hwnd, G_SPRITES, FALSE, &mx, &my);
                    if (slot >= 0 && slot < SAVE_MANUAL_SLOT_COUNT) {
                        if (G_USE_49E420) {
                            fn_set_speed(G_GAME_SPEED);
                            G_PAUSE_SAVE_S = G_GAME_SPEED;
                        }
                        if (G_PAUSE_VAL_DB90 == 0x64u) {
                            G_PAUSE_VAL_A550 = 0;
                            G_PAUSE_VAL_DB90 = 5;
                        }
                        autosave_save_manual_slot(slot);
                        running = FALSE;
                    } else {
                        ngi.vrtRectangle(vrt, 0, 200, 92, 440, 296);
                        ngi.vrtPutNgb(vrt, G_SPRITES[0]);
                    }
                }
                break;

            case 3: /* Загрузить Игру / Начать Новую Игру */
                if (in_walk3d) {
                    if (no_saves) {
                        g_walk3d_pending_action = WALK3D_ACT_NEW_GAME;
                        running = FALSE;
                    } else {
                        int slot = run_save_load_slot_picker(&ngi, hwnd, G_SPRITES, TRUE, &mx, &my);
                        hwnd = G_MAIN_HWND;

                        if (slot >= 0) {
                            g_walk3d_pending_action = WALK3D_ACT_LOAD_SLOT;
                            g_walk3d_pending_slot = slot;
                            running = FALSE;
                        } else {
                            ngi.vrtRectangle(vrt, 0, 200, 92, 440, 296);
                            ngi.vrtPutNgb(vrt, G_SPRITES[0]);
                            esc_can_close = TRUE;
                        }
                    }
                } else {
                    if (no_saves) {
                        fn_free_world(G_PAUSE_DATA_PTR);
                        fn_cleanup_state();
                        fn_load_sector("starsec0.dbn");
                        running = FALSE;
                    } else {
                        int slot = run_save_load_slot_picker(&ngi, hwnd, G_SPRITES, TRUE, &mx, &my);
                        if (slot >= 0) {
                            if (G_USE_49E420)
                                fn_set_speed(G_GAME_SPEED);
                            fn_free_world(G_PAUSE_DATA_PTR);
                            fn_cleanup_state();
                            if (!autosave_load_slot(slot)) {
                                if (G_DEAD_FLAG)
                                    fn_load_sector("starsec0.dbn");
                            } else {
                                fn_post_load();
                                DWORD trk_idx = (DWORD)G_CD_TRACKS[G_SYS_CUR * 64];
                                DWORD cd_trk = G_CD_REMAP[trk_idx];
                                fn_play_cd_track(9, *(DWORD *)PV(0x00469B50u), cd_trk + 7, 1);
                                fn_after_load();
                            }
                            running = FALSE;
                        } else {
                            ngi.vrtRectangle(vrt, 0, 200, 92, 440, 296);
                            ngi.vrtPutNgb(vrt, G_SPRITES[0]);
                        }
                    }
                }
                break;

            case 4: /* Об Авторах */
                if (in_walk3d) {
                    ddraw_emu_set_walk3d_dim_save(FALSE);
                    ddraw_emu_set_walk3d_overlay_rect(0, 0, 640, 480);
                    walk3d_hires_invalidate_frame();
                    ddraw_emu_set_in_credits(TRUE);
                    fn_show_credits();
                    ddraw_emu_set_in_credits(FALSE);
                    cockpit_16x9_set_non_cockpit(FALSE);
                    running = FALSE;
                } else {
                    space_hires_invalidate_frame();
                    ddraw_emu_set_in_credits(TRUE);
                    fn_show_credits();
                    ddraw_emu_set_in_credits(FALSE);
                    if (G_DEAD_FLAG) {
                        ngi.vrtPutNgb(vrt, G_SPRITES[0]);
                    } else {
                        fn_redraw_3d(0);
                        running = FALSE;
                    }
                }
                break;

            case 5: /* Настройки */
                if (in_walk3d) {
                    ddraw_emu_set_walk3d_dim_save(FALSE);
                    ddraw_emu_set_walk3d_overlay_rect(68, 68, 572, 292);
                }
                run_settings_submenu(&ngi, hwnd, G_SPRITES, &mx, &my);
                hwnd = G_MAIN_HWND;
                if (in_walk3d) {
                    ddraw_emu_set_walk3d_overlay_rect(200, 92, 440, 296);
                    ddraw_emu_set_walk3d_dim_save(TRUE);
                    esc_can_close = TRUE;
                }
                ngi.vrtRectangle(vrt, 0, 200, 92, 440, 296);
                ngi.vrtPutNgb(vrt, G_SPRITES[0]);
                break;

            case 6: /* Закончить Игру */
                if (in_walk3d) {
                    g_walk3d_pending_action = WALK3D_ACT_QUIT;
                } else {
                    G_QUIT_FLAG = 1;
                    if (G_MANUAL_FLIGHT != 0)
                        ClipCursor(NULL);
                }
                running = FALSE;
                break;

            default:
                break;
            }
        } else if (PeekMessageA(&msg, NULL, WM_RBUTTONDOWN, WM_RBUTTONDOWN, PM_REMOVE)) {
            if (!in_walk3d && G_DEAD_FLAG) {
                fn_free_world(G_PAUSE_DATA_PTR);
                fn_cleanup_state();
                fn_load_sector("starsec0.dbn");
            }
            running = FALSE;
        } else {
            MSG kmsg;
            while (PeekMessageA(&kmsg, NULL, WM_KEYDOWN, WM_DEADCHAR, PM_REMOVE)) {
                if (kmsg.message == WM_KEYDOWN && kmsg.wParam == VK_ESCAPE &&
                    (kmsg.lParam & 0x40000000) == 0) {
                    esc_can_close = TRUE;
                } else if (kmsg.message == WM_KEYUP && kmsg.wParam == VK_ESCAPE) {
                    if (!in_walk3d || esc_can_close) {
                        if (!in_walk3d && G_DEAD_FLAG) {
                            fn_free_world(G_PAUSE_DATA_PTR);
                            fn_cleanup_state();
                            fn_load_sector("starsec0.dbn");
                        }
                        running = FALSE;
                        break;
                    }
                    /* Поглощаем отпускание Esc, которым открыли меню в WALK3D */
                    esc_can_close = TRUE;
                }
            }
        }

        poll_cd_music(hwnd);
    }

    if (!in_walk3d)
        space_hires_mask_pop_rect(200 + g_menu_xoff, 92, 240, 204);
    ngi.vrtUnbind(vrt);
    for (int i = 0; i < 92; ++i) {
        if (G_SPRITES[i])
            ngi.ngiFree(G_SPRITES[i]);
    }

    g_menu_pause_vrt = NULL;
    g_menu_xoff = 0;
    g_menu_in_walk3d = FALSE;
    g_menu_active = FALSE;
    settings_menu_sync_audio_pause_cap();

    if (!in_walk3d) {
        cockpit_16x9_rebind_if_needed();
        ngi.vrtRectangle(G_CLR_VRT, 0, G_CLR_X0, G_CLR_Y0, G_CLR_X1, G_CLR_Y1);
        G_FLAG_AA564 = 1;
        fn_flush_input();
        G_MOUSE_X = 0;
        G_MOUSE_X2 = 0;
        G_MOUSE_Y = 0;
        G_MOUSE_Y2 = 0;
    } else {
        drain_input_messages();
    }
}

static void __cdecl parkan_escape_menu(void)
{
    run_escape_menu_common(FALSE);
}

static void apply_parkan_menu_palette(const NgiApi *ngi)
{
    if (!G_RES_LIB_49E434 || !ngi->ngiSetPalette)
        return;
    void *pal = ngi->rsLoad(G_RES_LIB_49E434, 0x37A);
    if (pal) {
        ngi->ngiSetPalette(0, (int)0xFFFFFF00u, pal);
        ngi->ngiFree(pal);
    }
}

static void normalize_show_cursor(BOOL visible)
{
    if (visible) {
        int c = ShowCursor(TRUE);
        while (c > 0)
            c = ShowCursor(FALSE);
        while (c < 0)
            c = ShowCursor(TRUE);
    } else {
        int c = ShowCursor(FALSE);
        while (c >= 0)
            c = ShowCursor(FALSE);
    }
}

static void __cdecl c_walk3d_escape_menu(void)
{
    if (g_menu_active)
        return;

    uintptr_t wbase = (uintptr_t)GetModuleHandleA("walk3d.dll");
    if (!wbase)
        return;

    NgiApi ngi;
    if (!load_ngi_api(&ngi))
        return;
    if (!G_FONT_HI && !G_FONT_NORM)
        return;

    typedef BOOL (WINAPI *FnSetCursorPos)(int, int);
    FnSetCursorPos walk3d_set_cur_pos = *(FnSetCursorPos *)(wbase + WR(0x16652Cu));

    DWORD t_start = query_walk3d_ms();

    DWORD old_pause = *(volatile DWORD *)(wbase + WR(0x163A78u));
    *(volatile DWORD *)(wbase + WR(0x163A78u)) = 1;
    memset((void *)(wbase + WR(0x15F700u)), 0, 0x104u);

    HCURSOR old_cur = GetCursor();
    cursor_fix_clip_game_rect(NULL);
    SetCursor(G_HCURSOR);
    normalize_show_cursor(TRUE);
    if (walk3d_set_cur_pos)
        walk3d_set_cur_pos(walk3d_16x9_get_surface_w() / 2, 240);

    ddraw_emu_begin_walk3d_menu_overlay();
    apply_parkan_menu_palette(&ngi);

    g_walk3d_pending_action = WALK3D_ACT_NONE;
    g_walk3d_pending_slot = -1;
    g_walk3d_aspect_changed = FALSE;

    run_escape_menu_common(TRUE);

    DWORD t_end = query_walk3d_ms();
    DWORD paused_ms = t_end - t_start;

    void *wpal = *(void **)(wbase + WR(0x155CA4u));
    if (wpal && ngi.ngiSetPalette)
        ngi.ngiSetPalette(0, 0x100, wpal);

    if (g_walk3d_pending_action == WALK3D_ACT_NONE) {
        ddraw_emu_end_walk3d_menu_overlay(!g_walk3d_aspect_changed);

        *(volatile BYTE *)(wbase + WR(0x163B6Cu)) = 0;
        memset((void *)(wbase + WR(0x15F700u)), 0, 0x104u);

        *(volatile DWORD *)(wbase + WR(0x159BB4u)) += paused_ms;
        *(volatile DWORD *)(wbase + WR(0x8C438u))  += paused_ms;
        *(volatile DWORD *)(wbase + WR(0x163BD4u)) += paused_ms;
        g_walk3d_paused_ms += paused_ms;

        ControlsConfig cur_ctrl;
        controls_config_get(&cur_ctrl);
        if (cur_ctrl.fp_profile != CTRL_PROFILE_CLASSIC)
            old_pause = 0;
        if (g_walk3d_aspect_changed) {
            *(volatile DWORD *)(wbase + WR(0x163A78u)) = 0;
            walk3d_16x9_rebind_if_needed();
        }
        *(volatile DWORD *)(wbase + WR(0x163A78u)) = old_pause;
        SetCursor(old_cur);
        normalize_show_cursor(FALSE);

        int max_w = walk3d_16x9_get_surface_w();
        int cx = *(const int *)(wbase + WR(0xF4108u));
        int cy = *(const int *)(wbase + WR(0xF4134u));
        if (cx <= 0 || cx >= max_w) cx = max_w / 2;
        if (cy <= 0 || cy >= 480)   cy = 240;
        if (walk3d_set_cur_pos)
            walk3d_set_cur_pos(cx, cy);
    } else {
        ddraw_emu_end_walk3d_menu_overlay(FALSE);

        *(volatile BYTE  *)(wbase + WR(0x163B6Cu)) = 1;
        *(volatile DWORD *)(wbase + WR(0x1639ACu)) = 0xFFFFFFFFu;
        *(volatile DWORD *)(wbase + WR(0x163A5Cu)) = 0;
        *(volatile DWORD *)(wbase + WR(0x163A78u)) = 0;
        *(volatile DWORD *)(wbase + WR(0x163BC8u)) = 0;
        if (g_walk3d_pending_action == WALK3D_ACT_QUIT) {
            *(volatile DWORD *)(wbase + WR(0x163A44u)) = 1;
            *(volatile DWORD *)(wbase + WR(0x163AB0u)) = 0;
        }
    }

    settings_menu_sync_audio_pause_cap();
}

static uintptr_t g_walk3d_esc_epilogue = 0;
static BOOL      g_walk3d_esc_hooked = FALSE;

static __declspec(naked) void walk3d_escape_bridge(void)
{
    __asm {
        pushad
        pushfd
        call c_walk3d_escape_menu
        popfd
        popad
        jmp dword ptr [g_walk3d_esc_epilogue]
    }
}

static void walk3d_install_escape_hook(void)
{
    if (g_walk3d_esc_hooked)
        return;

    uintptr_t wbase = (uintptr_t)GetModuleHandleA("walk3d.dll");
    if (!wbase)
        return;

    BYTE *p = (BYTE *)(wbase + WR(0x18439u));
    BYTE *epilogue = (BYTE *)(wbase + WR(0x18605u));
    static const BYTE exp_epilogue_std[15] = {
        0x33, 0xC0, 0x5F, 0x5E, 0x5D, 0x5B, 0x81, 0xC4, 0x8C, 0x00, 0x00, 0x00, 0xC2, 0x10, 0x00
    };
    static const BYTE exp_epilogue_jul97[15] = {
        0x33, 0xC0, 0x5F, 0x5E, 0x5D, 0x5B, 0x81, 0xC4, 0x9C, 0x00, 0x00, 0x00, 0xC2, 0x10, 0x00
    };
    const BYTE *exp_epilogue = game_is_walk3d_jul97() ? exp_epilogue_jul97 : exp_epilogue_std;

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (p[0] != 0x68 || *(const DWORD *)(p + 1) != (DWORD)(wbase + WR(0x3B90Cu)) ||
        p[5] != 0x68 || *(const DWORD *)(p + 6) != (DWORD)(wbase + WR(0x3B904u)) ||
        p[10] != 0xE8)
        return;
    if (!VirtualQuery(epilogue, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (memcmp(epilogue, exp_epilogue, sizeof(exp_epilogue_std)) != 0)
        return;

    g_walk3d_esc_epilogue = (uintptr_t)epilogue;

    DWORD old_prot = 0;
    if (VirtualProtect(p, 8, PAGE_EXECUTE_READWRITE, &old_prot)) {
        int32_t rel = (int32_t)((uintptr_t)walk3d_escape_bridge - ((uintptr_t)p + 5u));
        p[0] = 0xE9;
        memcpy(p + 1, &rel, sizeof(rel));
        VirtualProtect(p, 8, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p, 8);
        g_walk3d_esc_hooked = TRUE;
    }
}

typedef int (__stdcall *FnWalkerGame)(HWND hwnd, void *shared);
static FnWalkerGame real_Walker_Game = NULL;

static int __stdcall hook_Walker_Game(HWND hwnd, void *shared)
{
    cursor_fix_patch_walk3d_iat();
    difficulty_init();
    walk3d_install_escape_hook();
    walk3d_16x9_on_enter();
    walk3d_wall_slide_init();
    walk3d_door_fix_init();
    ngi_fade_fix_init();
    controls_init_walk3d();
    controls_hints_init_walk3d();

    g_walk3d_pending_action = WALK3D_ACT_NONE;
    g_walk3d_pending_slot = -1;
    g_walk3d_paused_ms = 0;
    g_in_walker_game = TRUE;

    int ret = real_Walker_Game(hwnd, shared);

    g_in_walker_game = FALSE;
    settings_menu_sync_audio_pause_cap();
    walk3d_16x9_on_exit();

    if (g_walk3d_pending_action != WALK3D_ACT_NONE) {
        /* Пропускаем запись инвентаря WALK3D обратно в мир в 0x00416320 */
        *(uintptr_t *)_AddressOfReturnAddress() = PV(0x004165A4u);
    }

    return ret;
}

static void complete_walk3d_load_to_space(Walk3dPendingAction action, int slot)
{
    NgiApi ngi;
    BOOL has_ngi = load_ngi_api(&ngi);

    G_MODE_44A7E8 = 1;
    G_DEAD_FLAG = 0;
    G_QUIT_FLAG = 0;
    G_FLAG_AA448 = 0;
    G_FLAG_AA44C = 0;
    G_FLAG_AA4B0 = 0;
    G_FLAG_44A7F0 = 0;
    G_FLAG_44A810 = 0xFFFFFFFFu;
    G_FLAG_AA470 = 0;
    fn_clear_3d_vrt(0);

    cursor_fix_clip_game_rect(NULL);
    SetCursor(G_HCURSOR);
    normalize_show_cursor(TRUE);
    if (has_ngi)
        apply_parkan_menu_palette(&ngi);

    if (action == WALK3D_ACT_LOAD_SLOT && slot >= 0 && autosave_slot_exists(slot)) {
        if (G_USE_49E420)
            fn_set_speed(G_GAME_SPEED);
        fn_free_world(G_PAUSE_DATA_PTR);
        fn_cleanup_state();

        if (autosave_load_slot(slot)) {
            fn_post_load();
            DWORD trk_idx = (DWORD)G_CD_TRACKS[G_SYS_CUR * 64];
            DWORD cd_trk = G_CD_REMAP[trk_idx];
            fn_play_cd_track(9, *(DWORD *)PV(0x00469B50u), cd_trk + 7, 1);
            fn_after_load();
        } else {
            fn_load_sector("starsec0.dbn");
        }
    } else {
        if (G_USE_49E420)
            fn_set_speed(G_GAME_SPEED);
        fn_free_world(G_PAUSE_DATA_PTR);
        fn_cleanup_state();
        fn_load_sector("starsec0.dbn");
    }

    G_DEAD_FLAG = 0;
    cockpit_16x9_set_non_cockpit(FALSE);
    cockpit_16x9_sync_layout();
    cockpit_16x9_rebind_if_needed();
    if (cockpit_16x9_is_wide_surface())
        ddraw_emu_clear_primary_wings();
    fn_redraw_3d(1);
    if (!game_is_first_edition() && G_CD_ENABLED == 0 && G_SPACE_AMB_SND != 0)
        fn_play_sound_loop(G_SPACE_AMB_SND, 1);
    fn_flush_input();
    G_MOUSE_X = 0;
    G_MOUSE_X2 = 0;
    G_MOUSE_Y = 0;
    G_MOUSE_Y2 = 0;
    ddraw_emu_refresh_present();
}

static void __cdecl hook_walk3d_dispatch(void)
{
    cockpit_16x9_set_walk3d(TRUE);
    ((void (__cdecl *)(void))PV(0x00416320u))();
    cockpit_16x9_set_walk3d(FALSE);

    if (g_walk3d_pending_action == WALK3D_ACT_NONE) {
        DWORD *p_exit = (DWORD *)PV(0x00469978u);
        if (g_walk3d_paused_ms >= 1000u && *p_exit == 0) {
            DWORD sub_sec = g_walk3d_paused_ms / 1000u;
            DWORD cur_t = G_UNIV_TIME;
            G_UNIV_TIME = (cur_t > sub_sec) ? (cur_t - sub_sec) : 0u;
        }
        g_walk3d_paused_ms = 0;
        return;
    }

    if (g_walk3d_pending_action == WALK3D_ACT_QUIT) {
        *(volatile DWORD *)PV(0x00469978u) = 2;
        g_walk3d_pending_action = WALK3D_ACT_NONE;
        g_walk3d_pending_slot = -1;
        g_walk3d_paused_ms = 0;
        return;
    }

    Walk3dPendingAction act = g_walk3d_pending_action;
    int slot = g_walk3d_pending_slot;
    g_walk3d_pending_action = WALK3D_ACT_NONE;
    g_walk3d_pending_slot = -1;
    g_walk3d_paused_ms = 0;

    complete_walk3d_load_to_space(act, slot);

    *(uintptr_t *)_AddressOfReturnAddress() = PV(0x00415E8Fu);
}

static BOOL g_menu_hooked = FALSE;

void settings_menu_install_hook(void)
{
    if (g_menu_hooked)
        return;

    BOOL is_fe = game_is_first_edition();
    BYTE *target = (BYTE *)PV(0x004058D0u);
    static const BYTE expected_std[8] = { 0x55, 0x8B, 0xEC, 0xB8, 0x70, 0x15, 0x00, 0x00 };
    static const BYTE expected_fe[8]  = { 0xB8, 0x58, 0x15, 0x00, 0x00, 0xE8, 0x36, 0x3F };
    const BYTE *expected = is_fe ? expected_fe : expected_std;

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(target, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (memcmp(target, expected, 8) != 0)
        return;

    DWORD old_prot = 0;
    if (VirtualProtect(target, 8, PAGE_EXECUTE_READWRITE, &old_prot)) {
        int32_t rel = (int32_t)((uintptr_t)parkan_escape_menu - ((uintptr_t)target + 5u));
        target[0] = 0xE9;
        memcpy(target + 1, &rel, sizeof(rel));
        VirtualProtect(target, 8, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), target, 8);
        g_menu_hooked = TRUE;
    }

    /* Хук на walk3d.dll!Walker_Game в IAT PARKAN.EXE (0x004452A8) и вызов 0x00416320 в 0x00415C9B */
    FnWalkerGame *p_iat = (FnWalkerGame *)PV(0x004452A8u);
    BYTE *p_call = (BYTE *)PV(0x00415C9Bu);
    BYTE *p_epi_disp = (BYTE *)PV(0x004165A4u);
    BYTE *p_epi_orch = (BYTE *)PV(0x00415E8Fu);
    static const BYTE exp_epi_std[6]       = { 0x5F, 0x5E, 0x8B, 0xE5, 0x5D, 0xC3 };
    static const BYTE exp_epi_disp_fe[5]   = { 0x5E, 0x83, 0xC4, 0x0C, 0xC3 };
    static const BYTE exp_epi_orch_fe[7]   = { 0x5F, 0x5E, 0x5B, 0x83, 0xC4, 0x10, 0xC3 };

    BOOL epi_ok = is_fe
        ? (memcmp(p_epi_disp, exp_epi_disp_fe, sizeof(exp_epi_disp_fe)) == 0 &&
           memcmp(p_epi_orch, exp_epi_orch_fe, sizeof(exp_epi_orch_fe)) == 0)
        : (memcmp(p_epi_disp, exp_epi_std, sizeof(exp_epi_std)) == 0 &&
           memcmp(p_epi_orch, exp_epi_std, sizeof(exp_epi_std)) == 0);

    if (VirtualQuery(p_iat, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
        VirtualQuery(p_call, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
        VirtualQuery(p_epi_disp, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
        VirtualQuery(p_epi_orch, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
        game_verify_e8_call(p_call, PV(0x00416320u)) &&
        epi_ok) {
        if (*p_iat && *p_iat != hook_Walker_Game) {
            real_Walker_Game = *p_iat;
            if (VirtualProtect(p_iat, sizeof(*p_iat), PAGE_READWRITE, &old_prot)) {
                *p_iat = hook_Walker_Game;
                VirtualProtect(p_iat, sizeof(*p_iat), old_prot, &old_prot);
            }
            if (VirtualProtect(p_call, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
                int32_t rel = (int32_t)((uintptr_t)hook_walk3d_dispatch - ((uintptr_t)p_call + 5u));
                p_call[0] = 0xE8;
                memcpy(p_call + 1, &rel, sizeof(rel));
                VirtualProtect(p_call, 5, old_prot, &old_prot);
                FlushInstructionCache(GetCurrentProcess(), p_call, 5);
            }
        }
    }
}

/* Удаляет ошибочный индекс цвета (0xF8) из заданного глифа (BI_RLE8, NGI) в памяти шрифта. */
static void patch_ngi_font_strip_color(void *font_ptr, BYTE ch, BYTE bad_color)
{
    if (!font_ptr)
        return;

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(font_ptr, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;

    const BYTE *base = (const BYTE *)font_ptr;
    DWORD w = *(const DWORD *)(base + 0x08u);
    DWORD h = *(const DWORD *)(base + 0x0Cu);
    DWORD magic = *(const DWORD *)(base + 0x14u);
    if (magic != 0x52420000u || w == 0 || h == 0 || w > 32 || h > 32)
        return;

    DWORD off  = *(const DWORD *)(base + 0x20u + (size_t)ch * 8u);
    DWORD off2 = *(const DWORD *)(base + 0x20u + ((size_t)ch + 1u) * 8u);
    if (off < 0x820u || off2 <= off)
        return;

    size_t orig_len = (size_t)(off2 - off);
    if (orig_len > 512u)
        return;

    uint16_t grid[32][32];
    for (DWORD ry = 0; ry < h; ++ry) {
        for (DWORD rx = 0; rx < w; ++rx)
            grid[ry][rx] = 0xFFFFu;
    }

    const BYTE *src = base + off;
    int x = 0;
    int y = (int)h - 1;
    size_t i = 0;
    while (i + 2u <= orig_len) {
        BYTE b0 = src[i];
        BYTE b1 = src[i + 1u];
        if (b0 == 0) {
            if (b1 == 0) {
                x = 0;
                --y;
                i += 2u;
            } else if (b1 == 1) {
                break;
            } else if (b1 == 2) {
                if (i + 4u > orig_len)
                    return;
                x += (int)src[i + 2u];
                y -= (int)src[i + 3u];
                i += 4u;
            } else {
                size_t cnt = (size_t)b1;
                size_t step = 2u + ((cnt + 1u) & ~1u);
                if (i + step > orig_len)
                    return;
                for (size_t k = 0; k < cnt; ++k) {
                    if (y >= 0 && y < (int)h && x >= 0 && x < (int)w)
                        grid[y][x] = src[i + 2u + k];
                    ++x;
                }
                i += step;
            }
        } else {
            for (BYTE k = 0; k < b0; ++k) {
                if (y >= 0 && y < (int)h && x >= 0 && x < (int)w)
                    grid[y][x] = b1;
                ++x;
            }
            i += 2u;
        }
    }

    int removed = 0;
    int top_y = (int)h;
    int bot_y = -1;
    for (int ry = 0; ry < (int)h; ++ry) {
        for (int rx = 0; rx < (int)w; ++rx) {
            if (grid[ry][rx] == bad_color) {
                grid[ry][rx] = 0xFFFFu;
                ++removed;
            } else if (grid[ry][rx] != 0xFFFFu) {
                if (ry < top_y) top_y = ry;
                if (ry > bot_y) bot_y = ry;
            }
        }
    }
    if (removed == 0)
        return;

    BYTE out[512];
    size_t out_len = 0;
    if (bot_y < 0) {
        out[out_len++] = 0x00;
        out[out_len++] = 0x01;
    } else {
        int dy = ((int)h - 1) - bot_y;
        for (int ry = bot_y; ry >= top_y; --ry) {
            int cur_x = 0;
            while (cur_x < (int)w) {
                int nx = cur_x;
                while (nx < (int)w && grid[ry][nx] == 0xFFFFu)
                    ++nx;
                if (nx >= (int)w)
                    break;

                int dx = nx - cur_x;
                if (dx > 0 || dy > 0) {
                    if (out_len + 4u > orig_len)
                        return;
                    out[out_len++] = 0x00;
                    out[out_len++] = 0x02;
                    out[out_len++] = (BYTE)dx;
                    out[out_len++] = (BYTE)dy;
                    dy = 0;
                    cur_x = nx;
                }

                uint16_t col = grid[ry][cur_x];
                int run = 0;
                while (cur_x + run < (int)w && grid[ry][cur_x + run] == col && run < 255)
                    ++run;
                if (out_len + 2u > orig_len)
                    return;
                out[out_len++] = (BYTE)run;
                out[out_len++] = (BYTE)col;
                cur_x += run;
            }
            if (out_len + 2u > orig_len)
                return;
            out[out_len++] = 0x00;
            out[out_len++] = (ry == top_y) ? 0x01 : 0x00;
        }
    }

    BYTE *dst = (BYTE *)font_ptr + off;
    DWORD old_prot = 0;
    BOOL changed_prot = VirtualProtect(dst, orig_len, PAGE_READWRITE, &old_prot);
    memcpy(dst, out, out_len);
    if (out_len < orig_len)
        memset(dst + out_len, 0, orig_len - out_len);
    if (changed_prot)
        VirtualProtect(dst, orig_len, old_prot, &old_prot);
}

void settings_menu_patch_font_glyph_color(void *font_ptr, BYTE ch, BYTE bad_color)
{
    patch_ngi_font_strip_color(font_ptr, ch, bad_color);
}

void settings_menu_patch_fonts(void)
{
    if (!g_menu_hooked || G_ENG())
        return;

    static const uintptr_t font_addrs[4] = {
        0x004AA408u, /* G_FONT_NORM (376) */
        0x0049E440u, /* G_FONT_HI   (377) */
        0x004AA40Cu, /* G_FONT_378  (378) */
        0x004AA410u  /* G_FONT_379  (379) */
    };
    static void *s_patched_fonts[4] = { NULL, NULL, NULL, NULL };

    MEMORY_BASIC_INFORMATION mbi;
    for (int i = 0; i < 4; ++i) {
        void *volatile *slot = (void *volatile *)PV(font_addrs[i]);
        if (!VirtualQuery((const void *)slot, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
            continue;
        void *fp = *slot;
        if (fp && fp != s_patched_fonts[i]) {
            patch_ngi_font_strip_color(fp, 0xE0u, 0xF8u);
            s_patched_fonts[i] = fp;
        }
    }
}
