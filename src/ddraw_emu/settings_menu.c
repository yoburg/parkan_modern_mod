/*
 * Расширение системного Escape-меню PARKAN.EXE и нативное сабменю «Настройки».
 *
 * Патчит вход в функцию Escape-меню (0x004058D0), добавляет кнопку «Настройки»
 * с категориями (Видео, Аудио, Управление, Сложность) и реализует в разделе «Видео»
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
#include "walk3d_wall_slide.h"
#include "ngi_fade_fix.h"

extern LPARAM cursor_fix_phys_to_game(HWND hwnd, LPARAM lParam);
extern void   cursor_fix_patch_walk3d_iat(void);
extern void   ddraw_emu_refresh_present(void);
extern BOOL   ddraw_emu_capture_primary_rect(int x, int y, int w, int h, BYTE *out_buf, size_t cap);
extern void   ddraw_emu_restore_primary_rect(int x, int y, int w, int h, const BYTE *in_buf);
extern BOOL   ddraw_emu_begin_walk3d_menu_overlay(void);
extern void   ddraw_emu_set_walk3d_overlay_rect(int x0, int y0, int x1, int y1);
extern void   ddraw_emu_set_walk3d_dim_save(BOOL dim);
extern void   ddraw_emu_end_walk3d_menu_overlay(BOOL restore_raw_and_present);
void          settings_menu_patch_fonts(void);

/* --- Строки меню в кодировке Windows-1251 (родной шрифт Паркана) --- */
#define S_CANCEL         "\xCE\xF2\xEC\xE5\xED\xE8\xF2\xFC" /* Отменить */
#define S_SAVE_GAME      "\xD1\xEE\xF5\xF0\xE0\xED\xE8\xF2\xFC \xC8\xE3\xF0\xF3" /* Сохранить Игру */
#define S_NEW_GAME       "\xCD\xE0\xF7\xE0\xF2\xFC \xCD\xEE\xE2\xF3\xFE \xC8\xE3\xF0\xF3" /* Начать Новую Игру */
#define S_LOAD_GAME      "\xC7\xE0\xE3\xF0\xF3\xE7\xE8\xF2\xFC \xC8\xE3\xF0\xF3" /* Загрузить Игру */
#define S_CREDITS        "\xCE\xE1 \xC0\xE2\xF2\xEE\xF0\xE0\xF5" /* Об Авторах */
#define S_SETTINGS       "\xCD\xE0\xF1\xF2\xF0\xEE\xE9\xEA\xE8" /* Настройки */
#define S_QUIT_GAME      "\xC7\xE0\xEA\xEE\xED\xF7\xE8\xF2\xFC \xC8\xE3\xF0\xF3" /* Закончить Игру */
#define S_RETRY          "\xCF\xEE\xE2\xF2\xEE\xF0\xE8\xF2\xFC \xD1\xED\xE0\xF7\xE0\xEB\xE0" /* Повторить Сначала */

#define S_RESOLUTION     "\xD0\xE0\xE7\xF0\xE5\xF8\xE5\xED\xE8\xE5" /* Разрешение */
#define S_ASPECT         "\xD1\xEE\xEE\xF2\xED\xEE\xF8\xE5\xED\xE8\xE5 \xF1\xF2\xEE\xF0\xEE\xED" /* Соотношение сторон */
#define S_MODE           "\xD0\xE5\xE6\xE8\xEC" /* Режим */
#define S_MODE_WINDOWED  "\xCE\xEA\xEE\xED\xED\xFB\xE9" /* Оконный */
#define S_MODE_BORDERLESS "\xCE\xEA\xEE\xED\xED\xFB\xE9 \xE1\xE5\xE7 \xF0\xE0\xEC\xEE\xEA" /* Оконный без рамок */
#define S_MODE_FULLSCREEN "\xCF\xEE\xEB\xED\xEE\xFD\xEA\xF0\xE0\xED\xED\xFB\xE9" /* Полноэкранный */
#define S_APPLY          "\xCF\xF0\xE8\xEC\xE5\xED\xE8\xF2\xFC" /* Применить */
#define S_DEFAULTS       "\xCF\xEE \xF3\xEC\xEE\xEB\xF7\xE0\xED\xE8\xFE" /* По умолчанию */
#define S_BACK           "\xCD\xE0\xE7\xE0\xE4" /* Назад */
#define S_CAT_VIDEO      "\xC2\xE8\xE4\xE5\xEE" /* Видео */
#define S_CAT_AUDIO      "\xC0\xF3\xE4\xE8\xEE" /* Аудио */
#define S_CAT_CONTROLS   "\xD3\xEF\xF0\xE0\xE2\xEB\xE5\xED\xE8\xE5" /* Управление */
#define S_CAT_DIFFICULTY "\xD1\xEB\xEE\xE6\xED\xEE\xF1\xF2\xFC" /* Сложность */
#define S_VOL_MASTER     "\xCE\xE1\xF9\xE0\xFF \xE3\xF0\xEE\xEC\xEA\xEE\xF1\xF2\xFC" /* Общая громкость */
#define S_VOL_MUSIC      "\xC3\xF0\xEE\xEC\xEA\xEE\xF1\xF2\xFC \xEC\xF3\xE7\xFB\xEA\xE8" /* Громкость музыки */
#define S_VOL_EFFECTS    "\xC3\xF0\xEE\xEC\xEA\xEE\xF1\xF2\xFC \xFD\xF4\xF4\xE5\xEA\xF2\xEE\xE2" /* Громкость эффектов */
#define S_VOL_VIDEO      "\xC3\xF0\xEE\xEC\xEA\xEE\xF1\xF2\xFC \xE2\xE8\xE4\xE5\xEE\xF0\xEE\xEB\xE8\xEA\xEE\xE2" /* Громкость видеороликов */
#define S_DIFF_SPACE_IN  "\xCF\xEE\xEB\xF3\xF7\xE0\xE5\xEC\xFB\xE9 \xF3\xF0\xEE\xED (\xEA\xEE\xF1\xEC\xEE\xF1)" /* Получаемый урон (космос) */
#define S_DIFF_SPACE_OUT "\xCD\xE0\xED\xEE\xF1\xE8\xEC\xFB\xE9 \xF3\xF0\xEE\xED (\xEA\xEE\xF1\xEC\xEE\xF1)" /* Наносимый урон (космос) */
#define S_DIFF_WALK_IN   "\xCF\xEE\xEB\xF3\xF7\xE0\xE5\xEC\xFB\xE9 \xF3\xF0\xEE\xED (\xEF\xE5\xF8\xE8\xE9)" /* Получаемый урон (пеший) */
#define S_DIFF_WALK_OUT  "\xCD\xE0\xED\xEE\xF1\xE8\xEC\xFB\xE9 \xF3\xF0\xEE\xED (\xEF\xE5\xF8\xE8\xE9)" /* Наносимый урон (пеший) */
#define S_DIFF_RES_DROP  "\xC2\xFB\xEF\xE0\xE4\xE5\xED\xE8\xE5 \xF0\xE5\xF1\xF3\xF0\xF1\xEE\xE2" /* Выпадение ресурсов */

/* --- Адреса глобальных переменных и внутренних функций PARKAN.EXE --- */
#define G_SPRITES        ((void **)0x0044F460u)
#define G_FONT_HI        (*(void **)0x0049E440u)
#define G_FONT_NORM      (*(void **)0x004AA408u)
#define G_MAIN_HDC       (*(HDC *)0x00469B58u)
#define G_MAIN_HWND      (*(HWND *)0x004A6A94u)
#define G_HCURSOR        (*(HCURSOR *)0x004A6B0Cu)

#define G_DEAD_FLAG      (*(volatile BYTE *)0x004A6A90u)
#define G_QUIT_FLAG      (*(volatile BYTE *)0x004AA4B4u)
#define G_IN_WALK3D      (*(volatile DWORD *)0x004AA484u)
#define G_MANUAL_FLIGHT  (*(volatile DWORD *)0x004AA520u)
#define G_WALK3D_FLAG2   (*(volatile DWORD *)0x004A7A04u)
#define G_FLAG_AA44C     (*(volatile DWORD *)0x004AA44Cu)
#define G_MENU_HOVER     (*(volatile DWORD *)0x004AA504u)
#define G_CD_ENABLED     (*(volatile DWORD *)0x0044A77Cu)
#define G_ACTIVE_SND     (*(volatile DWORD *)0x004AA460u)
#define G_SND_HANDLES    ((DWORD *)0x004AA170u)
#define G_IDLE_SND       (*(volatile DWORD *)0x004AA190u)
#define G_ENG_SND_A      (*(volatile DWORD *)0x004AA4D0u)
#define G_ENG_SND_B      (*(volatile DWORD *)0x0049E014u)
#define G_ENG_SPEED_FLAG (*(volatile DWORD *)0x0049D9A4u)
#define G_GAME_SPEED     (*(volatile DWORD *)0x004A5D48u)
#define G_PAUSE_DATA_PTR (*(volatile DWORD *)0x004AA194u)
#define G_USE_49E420     (*(volatile BYTE *)0x0049E420u)
#define G_PAUSE_SAVE_S   (*(volatile DWORD *)0x00498180u)
#define G_PAUSE_VAL_DB90 (*(volatile DWORD *)0x0049DB90u)
#define G_PAUSE_VAL_A550 (*(volatile DWORD *)0x004AA550u)
#define G_SAVING_AA540   (*(volatile DWORD *)0x004AA540u)
#define G_FLAG_AA4C4     (*(volatile DWORD *)0x004AA4C4u)
#define G_FLAG_AA4B0     (*(volatile DWORD *)0x004AA4B0u)
#define G_FLAG_AA4F4     (*(volatile DWORD *)0x004AA4F4u)
#define G_FLAG_AA4DC     (*(volatile DWORD *)0x004AA4DCu)
#define G_FLAG_A6558     (*(volatile DWORD *)0x004A6558u)
#define G_HUD_VRT1       (*(void **)0x004AA4A8u)
#define G_HUD_SPR1       (*(void **)0x0049E13Cu)
#define G_HUD_VRT2       (*(void **)0x004AA4ACu)
#define G_HUD_SPR2       (*(void **)0x0049E140u)
#define G_CLR_VRT        (*(void **)0x004AA494u)
#define G_CLR_X0         (*(int *)0x0049DBB8u)
#define G_CLR_Y0         (*(int *)0x0049DBC4u)
#define G_CLR_X1         (*(int *)0x00469BC0u)
#define G_CLR_Y1         (*(int *)0x00469BC4u)
#define G_FLAG_AA564     (*(volatile DWORD *)0x004AA564u)
#define G_MOUSE_X        (*(volatile DWORD *)0x0049E028u)
#define G_MOUSE_Y        (*(volatile DWORD *)0x0049E02Cu)
#define G_MOUSE_X2       (*(volatile DWORD *)0x004AA524u)
#define G_MOUSE_Y2       (*(volatile DWORD *)0x004AA528u)
#define G_SYS_CUR        (*(volatile DWORD *)0x0049D998u)
#define G_CD_TRACKS      ((BYTE *)0x00471D1Cu)
#define G_CD_REMAP       ((DWORD *)0x0044A7F8u)
#define G_CD_MSG         (*(volatile DWORD *)0x0044AE58u)
#define G_RES_LIB_49E434 (*(void **)0x0049E434u)
#define G_MODE_44A7E8    (*(volatile DWORD *)0x0044A7E8u)
#define G_FLAG_44A810    (*(volatile DWORD *)0x0044A810u)
#define G_FLAG_44A7F0    (*(volatile DWORD *)0x0044A7F0u)
#define G_SPACE_AMB_SND  (*(volatile DWORD *)0x004AA1E8u)
#define G_FLAG_AA448     (*(volatile DWORD *)0x004AA448u)
#define G_FLAG_AA470     (*(volatile DWORD *)0x004AA470u)
#define G_UNIV_TIME      (*(volatile DWORD *)0x00498164u)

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

#define fn_stop_sound     ((FnStopSound)0x00437890u)
#define fn_play_sound_loop ((FnPlaySoundLoop)0x00437830u)
#define fn_free_world     ((FnFreeWorld)0x004378A0u)
#define fn_cleanup_state  ((FnCleanupState)0x00424E00u)
#define fn_load_sector    ((FnLoadSector)0x004067B0u)
#define fn_set_speed      ((FnSetSpeed)0x00432D10u)
#define fn_save_menu      ((FnSaveMenu)0x00406440u)
#define fn_load_menu      ((FnLoadMenu)0x00406A70u)
#define fn_pick_save_slot ((FnPickSaveSlot)0x00406E20u)
#define fn_parkan_chdir   ((FnParkanChdir)0x00438580u)
#define fn_copy_inv_files ((FnCopyInvFiles)0x00406D60u)
#define fn_del_inv_files  ((FnDelInvFiles)0x00406B50u)
#define fn_post_load      ((FnPostLoad)0x00424660u)
#define fn_play_cd_track  ((FnPlayCdTrack)0x00434B60u)
#define fn_after_load     ((FnAfterLoad)0x004068B0u)
#define fn_show_credits   ((FnShowCredits)0x00434FD0u)
#define fn_redraw_3d      ((FnRedraw3D)0x004342B0u)
#define fn_clear_3d_vrt   ((FnClear3dVrt)0x00434700u)
#define fn_poll_music     ((FnPollMusic)0x0041F070u)
#define fn_handle_mci     ((FnHandleMci)0x0041EF10u)
#define fn_flush_input    ((FnFlushInput)0x00405880u)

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
} NgiApi;

static BOOL load_ngi_api(NgiApi *api)
{
    HMODULE ngi = GetModuleHandleA("NGI32.DLL");
    if (!ngi)
        ngi = GetModuleHandleA("ngi32.dll");
    if (!ngi)
        return FALSE;

    api->rsOpenLib         = (void *(__stdcall *)(const char *, int))GetProcAddress(ngi, (LPCSTR)80);
    api->rsLoad            = (void *(__stdcall *)(void *, int))GetProcAddress(ngi, (LPCSTR)82);
    api->rsCloseLib        = (void  (__stdcall *)(void *))GetProcAddress(ngi, (LPCSTR)81);
    api->vrtBind           = (void *(__stdcall *)(HDC, int, int, int, int, int))GetProcAddress(ngi, (LPCSTR)1);
    api->vrtRectangle      = (void  (__stdcall *)(void *, int, int, int, int, int))GetProcAddress(ngi, (LPCSTR)18);
    api->vrtSetOrigin      = (void  (__stdcall *)(void *, int, int))GetProcAddress(ngi, (LPCSTR)7);
    api->vrtPutNgb         = (void  (__stdcall *)(void *, void *))GetProcAddress(ngi, (LPCSTR)16);
    api->vrtTextOut        = (void  (__stdcall *)(void *, void *, const char *, int, int, int))GetProcAddress(ngi, (LPCSTR)21);
    api->vrtFlush          = (void  (__stdcall *)(void *))GetProcAddress(ngi, (LPCSTR)14);
    api->vrtUnbind         = (void  (__stdcall *)(void *))GetProcAddress(ngi, (LPCSTR)2);
    api->ngiFree           = (void  (__stdcall *)(void *))GetProcAddress(ngi, (LPCSTR)45);
    api->ngiShiftNgbOrigin = (void  (__stdcall *)(void *, int, int))GetProcAddress(ngi, (LPCSTR)34);
    api->ngiSetPalette     = (void  (__stdcall *)(int, int, const void *))GetProcAddress(ngi, (LPCSTR)39);
    api->ngiGetPalette     = (const PALETTEENTRY *(__stdcall *)(void))GetProcAddress(ngi, (LPCSTR)55);

    return api->rsOpenLib && api->rsLoad && api->rsCloseLib &&
           api->vrtBind && api->vrtRectangle && api->vrtSetOrigin &&
           api->vrtPutNgb && api->vrtTextOut && api->vrtFlush &&
           api->vrtUnbind && api->ngiFree && api->ngiShiftNgbOrigin &&
           api->ngiGetPalette;
}

typedef enum {
    WALK3D_ACT_NONE = 0,
    WALK3D_ACT_LOAD_SLOT = 1,
    WALK3D_ACT_NEW_GAME = 2,
    WALK3D_ACT_QUIT = 3
} Walk3dPendingAction;

static BOOL                g_menu_active = FALSE;
static BOOL                g_menu_in_walk3d = FALSE;
static BOOL                g_in_walker_game = FALSE;
static Walk3dPendingAction g_walk3d_pending_action = WALK3D_ACT_NONE;
static int                 g_walk3d_pending_slot = -1;
static DWORD               g_walk3d_paused_ms = 0;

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
        _snprintf_s(out, cap, _TRUNCATE, S_RESOLUTION ": %lux%lu (%s)",
                    (unsigned long)cfg->width, (unsigned long)cfg->height, r->tag_cp1251);
    } else {
        _snprintf_s(out, cap, _TRUNCATE, S_RESOLUTION ": %lux%lu",
                    (unsigned long)cfg->width, (unsigned long)cfg->height);
    }
}

static void format_aspect_row(const VideoConfig *cfg, char *out, size_t cap)
{
    const char *as = "4:3";
    if (cfg->aspect == VIDEO_ASPECT_16_9) as = "16:9";
    else if (cfg->aspect == VIDEO_ASPECT_21_9) as = "21:9";
    _snprintf_s(out, cap, _TRUNCATE, S_ASPECT ": %s", as);
}

static void format_mode_row(const VideoConfig *cfg, char *out, size_t cap)
{
    const char *ms = S_MODE_WINDOWED;
    if (cfg->mode == VIDEO_MODE_BORDERLESS) ms = S_MODE_BORDERLESS;
    else if (cfg->mode == VIDEO_MODE_FULLSCREEN) ms = S_MODE_FULLSCREEN;
    _snprintf_s(out, cap, _TRUNCATE, S_MODE ": %s", ms);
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
        staged->aspect = (staged->aspect + dir + VIDEO_ASPECT_COUNT) % VIDEO_ASPECT_COUNT;
    } else if (row_1based == 3) {
        staged->mode = (staged->mode + dir + VIDEO_MODE_COUNT) % VIDEO_MODE_COUNT;
    }
}

static int hit_test_wide_panel(int mx, int my, int row_count)
{
    if (mx >= 465 && mx <= 560 && my >= 79 && my <= 93)
        return 11; /* Отменить */
    for (int r = 1; r <= row_count; ++r) {
        int top = 113 + (r - 1) * 17;
        int bottom = 127 + (r - 1) * 17;
        if (mx >= 71 && mx <= 568 && my >= top && my <= bottom)
            return r;
    }
    return 0;
}

static void draw_wide_panel_base(const NgiApi *ngi, void *svrt, void **spr,
                                 int anim, int hover, const char *title,
                                 const char *const *rows, int row_count)
{
    ngi->vrtPutNgb(svrt, spr[28]);

    if (hover == 11) {
        ngi->vrtTextOut(svrt, G_FONT_HI, S_CANCEL, (int)strlen(S_CANCEL), 492, 82);
    } else {
        ngi->vrtPutNgb(svrt, spr[29 + anim]);
        ngi->vrtTextOut(svrt, G_FONT_NORM, S_CANCEL, (int)strlen(S_CANCEL), 492, 82);
    }

    int title_len = (int)strlen(title);
    ngi->vrtTextOut(svrt, G_FONT_HI, title, title_len, 210 - title_len * 3, 82);

    for (int r = 1; r <= row_count; ++r) {
        int y = 116 + (r - 1) * 17;
        int len = (int)strlen(rows[r - 1]);
        if (hover == r) {
            ngi->vrtPutNgb(svrt, spr[62 + (r - 1) * 3 + anim]);
            ngi->vrtTextOut(svrt, G_FONT_HI, rows[r - 1], len, 110, y);
        } else {
            ngi->vrtPutNgb(svrt, spr[32 + (r - 1) * 3 + anim]);
            ngi->vrtTextOut(svrt, G_FONT_NORM, rows[r - 1], len, 110, y);
        }
    }
}

static void draw_wide_panel_frame(const NgiApi *ngi, void *svrt, void **spr,
                                  int anim, int hover, const char *title,
                                  const char *const *rows, int row_count)
{
    draw_wide_panel_base(ngi, svrt, spr, anim, hover, title, rows, row_count);
    ngi->vrtFlush(svrt);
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
    video_config_set(cfg);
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

        int hover = hit_test_wide_panel(mx, my, 6);
        G_MENU_HOVER = (DWORD)hover;

        char rows[6][96];
        format_resolution_row(&staged, rows[0], sizeof(rows[0]));
        format_aspect_row(&staged, rows[1], sizeof(rows[1]));
        format_mode_row(&staged, rows[2], sizeof(rows[2]));
        lstrcpynA(rows[3], S_APPLY, sizeof(rows[3]));
        lstrcpynA(rows[4], S_DEFAULTS, sizeof(rows[4]));
        lstrcpynA(rows[5], S_BACK, sizeof(rows[5]));
        const char *row_ptrs[6] = { rows[0], rows[1], rows[2], rows[3], rows[4], rows[5] };

        draw_wide_panel_frame(ngi, svrt, spr, anim, hover, S_CAT_VIDEO, row_ptrs, 6);
        anim = (anim + 1) % 3;
        Sleep(80);

        MSG msg;
        if (PeekMessageA(&msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
            int crow = hit_test_wide_panel(mx, my, 6);
            if (crow == 11 || crow == 6) {
                running = FALSE;
            } else if (crow >= 1 && crow <= 3) {
                step_settings_row(&staged, crow, +1);
            } else if (crow == 4) {
                apply_staged_video(&staged, ngi, svrt, &hwnd);
            } else if (crow == 5) {
                staged.width = 640;
                staged.height = 480;
                staged.aspect = VIDEO_ASPECT_4_3;
                staged.mode = VIDEO_MODE_WINDOWED;
                apply_staged_video(&staged, ngi, svrt, &hwnd);
            }
        } else if (PeekMessageA(&msg, NULL, WM_RBUTTONDOWN, WM_RBUTTONDOWN, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
            int crow = hit_test_wide_panel(mx, my, 6);
            if (crow >= 1 && crow <= 3)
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
                    if (hover >= 1 && hover <= 3)
                        step_settings_row(&staged, hover, dir);
                }
            }
        }

        poll_cd_music(hwnd);
    }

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
} SliderSpec;

typedef void (*FnSliderCommit)(const int *vals, int count);

typedef void (WINAPI *FnAudioGetConfig)(int *, int *, int *, int *);
typedef void (WINAPI *FnAudioSetConfig)(int, int, int, int);

static void resolve_audio_bridge(FnAudioGetConfig *out_get, FnAudioSetConfig *out_set)
{
    static BOOL s_checked = FALSE;
    static FnAudioGetConfig s_get = NULL;
    static FnAudioSetConfig s_set = NULL;
    if (!s_checked) {
        HMODULE wm = GetModuleHandleA("winmm.dll");
        if (!wm)
            wm = GetModuleHandleA("WINMM.DLL");
        if (wm) {
            s_get = (FnAudioGetConfig)GetProcAddress(wm, "ParkanAudioGetConfig");
            s_set = (FnAudioSetConfig)GetProcAddress(wm, "ParkanAudioSetConfig");
            s_checked = TRUE;
        }
    }
    if (out_get) *out_get = s_get;
    if (out_set) *out_set = s_set;
}

static void audio_bridge_get(int *master, int *music, int *effects, int *video)
{
    FnAudioGetConfig pget = NULL;
    resolve_audio_bridge(&pget, NULL);
    if (pget) {
        pget(master, music, effects, video);
    } else {
        if (master)  *master  = 100;
        if (music)   *music   = 100;
        if (effects) *effects = 100;
        if (video)   *video   = 100;
    }
}

static void audio_bridge_set(int master, int music, int effects, int video)
{
    FnAudioSetConfig pset = NULL;
    resolve_audio_bridge(NULL, &pset);
    if (pset)
        pset(master, music, effects, video);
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

static void draw_slider_row(const NgiApi *ngi, void *svrt, int row_1based, int pct,
                            BOOL is_hovered, const SliderSpec *spec,
                            const SliderColors *cols)
{
    int row_top = 113 + (row_1based - 1) * 17;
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

    char pct_text[16];
    _snprintf_s(pct_text, sizeof(pct_text), _TRUNCATE, "%3d%%", pct);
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

    int total_rows = slider_count + 1;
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
                if (mx >= rs->hit_x0 && mx <= rs->hit_x1) {
                    dragging_row = crow;
                    SetCapture(hwnd);
                    update_slider_val(vals, slider_count, crow - 1,
                                      slider_x_to_pct(rs, mx), rs, commit);
                } else {
                    update_slider_val(vals, slider_count, crow - 1,
                                      vals[crow - 1] + rs->step_pct, rs, commit);
                }
            } else if (crow == total_rows || crow == 11) {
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
                    update_slider_val(vals, slider_count, hover - 1,
                                      vals[hover - 1] + (wdelta > 0 ? rs->step_pct : -rs->step_pct),
                                      rs, commit);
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
                    if (hover >= 1 && hover <= slider_count) {
                        const SliderSpec *rs = row_specs[hover - 1];
                        int delta = (kmsg.wParam == VK_RIGHT) ? rs->step_pct : -rs->step_pct;
                        update_slider_val(vals, slider_count, hover - 1,
                                          vals[hover - 1] + delta, rs, commit);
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
    if (count < 4)
        return;
    audio_bridge_set(vals[0], vals[1], vals[2], vals[3]);
}

static void run_audio_submenu(const NgiApi *ngi, HWND hwnd, void **spr, void *svrt,
                              int *pmx, int *pmy, int *panim)
{
    static const SliderSpec spec = {
        280, 480, 272, 488, 492, 0, 100, 5, 10, 7
    };
    static const SliderSpec *const row_specs[4] = {
        &spec, &spec, &spec, &spec
    };
    static const char *const rows[5] = {
        S_VOL_MASTER,
        S_VOL_MUSIC,
        S_VOL_EFFECTS,
        S_VOL_VIDEO,
        S_BACK
    };
    int vols[4] = { 100, 100, 100, 100 };
    audio_bridge_get(&vols[0], &vols[1], &vols[2], &vols[3]);
    run_slider_submenu(ngi, hwnd, spr, svrt, S_CAT_AUDIO, rows, 4,
                       vols, row_specs, commit_audio_vols, pmx, pmy, panim);
}

static void commit_difficulty_vals(const int *vals, int count)
{
    if (count < 5)
        return;
    DifficultyConfig cfg;
    cfg.space_incoming = vals[0];
    cfg.space_outgoing = vals[1];
    cfg.walk_incoming  = vals[2];
    cfg.walk_outgoing  = vals[3];
    cfg.resource_drop  = vals[4];
    difficulty_set(&cfg);
}

static void run_difficulty_submenu(const NgiApi *ngi, HWND hwnd, void **spr, void *svrt,
                                   int *pmx, int *pmy, int *panim)
{
    static const SliderSpec dmg_spec = {
        296, 476, 288, 484, 488,
        DIFFICULTY_MIN_PCT, DIFFICULTY_MAX_PCT, DIFFICULTY_STEP_PCT, 6, 3
    };
    static const SliderSpec drop_spec = {
        296, 476, 288, 484, 488,
        DIFFICULTY_DROP_MIN_PCT, DIFFICULTY_DROP_MAX_PCT, DIFFICULTY_DROP_STEP_PCT, 4, 2
    };
    static const SliderSpec *const row_specs[5] = {
        &dmg_spec, &dmg_spec, &dmg_spec, &dmg_spec, &drop_spec
    };
    static const char *const rows[6] = {
        S_DIFF_SPACE_IN,
        S_DIFF_SPACE_OUT,
        S_DIFF_WALK_IN,
        S_DIFF_WALK_OUT,
        S_DIFF_RES_DROP,
        S_BACK
    };
    DifficultyConfig cur;
    difficulty_get(&cur);
    int vals[5] = {
        cur.space_incoming,
        cur.space_outgoing,
        cur.walk_incoming,
        cur.walk_outgoing,
        cur.resource_drop
    };
    run_slider_submenu(ngi, hwnd, spr, svrt, S_CAT_DIFFICULTY, rows, 5,
                       vals, row_specs, commit_difficulty_vals, pmx, pmy, panim);
}

static void run_placeholder_submenu(const NgiApi *ngi, HWND hwnd, void **spr, void *svrt,
                                    const char *title, int *pmx, int *pmy, int *panim)
{
    const char *rows[1] = { S_BACK };
    int anim = *panim;
    int mx = *pmx, my = *pmy;
    BOOL running = TRUE;

    while (running) {
        poll_non_input_messages();
        poll_submenu_mousemove(hwnd, &mx, &my);

        int hover = hit_test_wide_panel(mx, my, 1);
        G_MENU_HOVER = (DWORD)hover;

        draw_wide_panel_frame(ngi, svrt, spr, anim, hover, title, rows, 1);
        anim = (anim + 1) % 3;
        Sleep(80);

        MSG msg;
        if (PeekMessageA(&msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
            int crow = hit_test_wide_panel(mx, my, 1);
            if (crow == 1 || crow == 11)
                running = FALSE;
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
    *panim = anim;
}

static void run_settings_submenu(const NgiApi *ngi, HWND hwnd, void **spr, int *pmx, int *pmy)
{
    /* Захватываем фон первичной поверхности под широкое сабменю (68, 68, 504, 224) */
    const int cap_x = 68, cap_y = 68, cap_w = 504, cap_h = 224;
    size_t bg_cap = (size_t)cap_w * (size_t)cap_h * 4u;
    BYTE *saved_bg = (BYTE *)HeapAlloc(GetProcessHeap(), 0, bg_cap);
    BOOL has_bg = saved_bg ? ddraw_emu_capture_primary_rect(cap_x, cap_y, cap_w, cap_h, saved_bg, bg_cap) : FALSE;

    void *svrt = ngi->vrtBind(G_MAIN_HDC, cap_x, cap_y, cap_w, cap_h, 0);
    if (!svrt) {
        if (saved_bg) HeapFree(GetProcessHeap(), 0, saved_bg);
        return;
    }
    ngi->vrtRectangle(svrt, 0, cap_x, cap_y, cap_x + cap_w, cap_y + cap_h);
    ngi->vrtPutNgb(svrt, spr[28]);

    const char *hub_rows[5] = {
        S_CAT_VIDEO,
        S_CAT_AUDIO,
        S_CAT_CONTROLS,
        S_CAT_DIFFICULTY,
        S_BACK
    };

    int anim = 0;
    int mx = *pmx, my = *pmy;
    BOOL running = TRUE;

    while (running) {
        poll_non_input_messages();
        poll_submenu_mousemove(hwnd, &mx, &my);

        int hover = hit_test_wide_panel(mx, my, 5);
        G_MENU_HOVER = (DWORD)hover;

        draw_wide_panel_frame(ngi, svrt, spr, anim, hover, S_SETTINGS, hub_rows, 5);
        anim = (anim + 1) % 3;
        Sleep(80);

        MSG msg;
        if (PeekMessageA(&msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
            LPARAM glp = cursor_fix_phys_to_game(hwnd, msg.lParam);
            mx = (int)(short)LOWORD(glp);
            my = (int)(short)HIWORD(glp);
            int crow = hit_test_wide_panel(mx, my, 5);
            if (crow == 1) {
                run_video_submenu(ngi, hwnd, spr, svrt, &mx, &my, &anim);
                hwnd = G_MAIN_HWND;
            } else if (crow == 2) {
                run_audio_submenu(ngi, hwnd, spr, svrt, &mx, &my, &anim);
            } else if (crow == 3) {
                run_placeholder_submenu(ngi, hwnd, spr, svrt, S_CAT_CONTROLS, &mx, &my, &anim);
            } else if (crow == 4) {
                run_difficulty_submenu(ngi, hwnd, spr, svrt, &mx, &my, &anim);
            } else if (crow == 5 || crow == 11) {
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
    if (has_bg)
        ddraw_emu_restore_primary_rect(cap_x, cap_y, cap_w, cap_h, saved_bg);
    if (saved_bg)
        HeapFree(GetProcessHeap(), 0, saved_bg);
}

BOOL settings_menu_is_active(void)
{
    return g_menu_active;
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

    settings_menu_patch_fonts();

    g_menu_active = TRUE;
    g_menu_in_walk3d = in_walk3d;

    HWND hwnd = G_MAIN_HWND;

    if (!in_walk3d) {
        if (G_CD_ENABLED != 0 && G_ACTIVE_SND != 0) {
            fn_stop_sound(G_SND_HANDLES[G_ACTIVE_SND]);
            G_ACTIVE_SND = 0;
        }
        if (G_ENG_SND_A == G_ENG_SND_B || G_ENG_SND_A == (DWORD)(-(LONG)G_ENG_SND_B)) {
            G_ENG_SND_A = (G_ENG_SPEED_FLAG == 0) ? G_GAME_SPEED : (DWORD)(-(LONG)G_GAME_SPEED);
            fn_stop_sound(G_IDLE_SND);
        }
        SetCursor(G_HCURSOR);
        if (G_WALK3D_FLAG2 != 0 && G_MANUAL_FLIGHT != 0) {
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
            ClipCursor(NULL);
        }
    } else {
        ddraw_emu_set_walk3d_overlay_rect(200, 92, 440, 296);
        ddraw_emu_set_walk3d_dim_save(TRUE);
        /* Сбрасываем возможный уже стоящий в очереди WM_KEYUP открытия меню */
        MSG dummy;
        while (PeekMessageA(&dummy, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE)) {}
    }

    int no_saves = 0;
    WIN32_FIND_DATAA wfd;
    HANDLE hfind = FindFirstFileA("*.SAV", &wfd);
    if (hfind == INVALID_HANDLE_VALUE)
        no_saves = 1;
    else
        FindClose(hfind);

    void *lib = ngi.rsOpenLib("mmenu.lib", 0);
    if (!lib) {
        g_menu_in_walk3d = FALSE;
        g_menu_active = FALSE;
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
        return;
    }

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
    int mx = in_walk3d ? 320 : (int)G_MOUSE_X;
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
            int len = (int)strlen(btn_texts[b - 1]);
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
                } else {
                    if (G_USE_49E420) {
                        fn_set_speed(G_GAME_SPEED);
                        G_PAUSE_SAVE_S = G_GAME_SPEED;
                    }
                    if (G_PAUSE_VAL_DB90 == 0x64u) {
                        G_PAUSE_VAL_A550 = 0;
                        G_PAUSE_VAL_DB90 = 5;
                    }
                    fn_save_menu();
                }
                running = FALSE;
                break;

            case 3: /* Загрузить Игру / Начать Новую Игру */
                if (in_walk3d) {
                    if (no_saves) {
                        g_walk3d_pending_action = WALK3D_ACT_NEW_GAME;
                        running = FALSE;
                    } else {
                        const int cap_x = 68, cap_y = 68, cap_w = 504, cap_h = 224;
                        size_t bg_cap = (size_t)cap_w * (size_t)cap_h * 4u;
                        BYTE *saved_bg = (BYTE *)HeapAlloc(GetProcessHeap(), 0, bg_cap);
                        BOOL has_bg = saved_bg ? ddraw_emu_capture_primary_rect(cap_x, cap_y, cap_w, cap_h, saved_bg, bg_cap) : FALSE;

                        ddraw_emu_set_walk3d_dim_save(FALSE);
                        ddraw_emu_set_walk3d_overlay_rect(68, 68, 572, 292);
                        int slot = fn_pick_save_slot(1);
                        hwnd = G_MAIN_HWND;

                        if (slot >= 0) {
                            g_walk3d_pending_action = WALK3D_ACT_LOAD_SLOT;
                            g_walk3d_pending_slot = slot;
                            running = FALSE;
                        } else {
                            ddraw_emu_set_walk3d_overlay_rect(200, 92, 440, 296);
                            ddraw_emu_set_walk3d_dim_save(TRUE);
                            if (has_bg)
                                ddraw_emu_restore_primary_rect(cap_x, cap_y, cap_w, cap_h, saved_bg);
                            ngi.vrtRectangle(vrt, 0, 200, 92, 440, 296);
                            ngi.vrtPutNgb(vrt, G_SPRITES[0]);
                            esc_can_close = TRUE;
                        }
                        if (saved_bg)
                            HeapFree(GetProcessHeap(), 0, saved_bg);
                    }
                } else {
                    if (no_saves) {
                        fn_free_world(G_PAUSE_DATA_PTR);
                        fn_cleanup_state();
                        fn_load_sector("starsec0.dbn");
                    } else {
                        if (G_USE_49E420)
                            fn_set_speed(G_GAME_SPEED);
                        fn_free_world(G_PAUSE_DATA_PTR);
                        fn_cleanup_state();
                        if (fn_load_menu() == 0 && G_DEAD_FLAG) {
                            fn_load_sector("starsec0.dbn");
                        } else {
                            fn_post_load();
                            DWORD trk_idx = (DWORD)G_CD_TRACKS[G_SYS_CUR * 64];
                            DWORD cd_trk = G_CD_REMAP[trk_idx];
                            fn_play_cd_track(9, *(DWORD *)0x00469B50u, cd_trk + 7, 1);
                            fn_after_load();
                        }
                    }
                    running = FALSE;
                }
                break;

            case 4: /* Об Авторах */
                if (in_walk3d) {
                    ddraw_emu_set_walk3d_dim_save(FALSE);
                    ddraw_emu_set_walk3d_overlay_rect(0, 0, 640, 480);
                    fn_show_credits();
                    running = FALSE;
                } else {
                    fn_show_credits();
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

    ngi.vrtUnbind(vrt);
    for (int i = 0; i < 92; ++i) {
        if (G_SPRITES[i])
            ngi.ngiFree(G_SPRITES[i]);
    }

    if (!in_walk3d) {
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
    g_menu_in_walk3d = FALSE;
    g_menu_active = FALSE;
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

    typedef BOOL (WINAPI *FnSetCursorPos)(int, int);
    FnSetCursorPos walk3d_set_cur_pos = *(FnSetCursorPos *)(wbase + 0x16652Cu);

    DWORD t_start = query_walk3d_ms();

    DWORD old_pause = *(volatile DWORD *)(wbase + 0x163A78u);
    *(volatile DWORD *)(wbase + 0x163A78u) = 1;
    memset((void *)(wbase + 0x15F700u), 0, 0x104u);

    HCURSOR old_cur = GetCursor();
    ClipCursor(NULL);
    SetCursor(G_HCURSOR);
    normalize_show_cursor(TRUE);
    if (walk3d_set_cur_pos)
        walk3d_set_cur_pos(320, 240);

    ddraw_emu_begin_walk3d_menu_overlay();
    apply_parkan_menu_palette(&ngi);

    g_walk3d_pending_action = WALK3D_ACT_NONE;
    g_walk3d_pending_slot = -1;

    run_escape_menu_common(TRUE);

    DWORD t_end = query_walk3d_ms();
    DWORD paused_ms = t_end - t_start;

    void *wpal = *(void **)(wbase + 0x155CA4u);
    if (wpal && ngi.ngiSetPalette)
        ngi.ngiSetPalette(0, 0x100, wpal);

    if (g_walk3d_pending_action == WALK3D_ACT_NONE) {
        ddraw_emu_end_walk3d_menu_overlay(TRUE);

        *(volatile BYTE *)(wbase + 0x163B6Cu) = 0;
        memset((void *)(wbase + 0x15F700u), 0, 0x104u);

        *(volatile DWORD *)(wbase + 0x159BB4u) += paused_ms;
        *(volatile DWORD *)(wbase + 0x8C438u)  += paused_ms;
        *(volatile DWORD *)(wbase + 0x163BD4u) += paused_ms;
        g_walk3d_paused_ms += paused_ms;

        *(volatile DWORD *)(wbase + 0x163A78u) = old_pause;
        SetCursor(old_cur);
        normalize_show_cursor(FALSE);

        int cx = *(const int *)(wbase + 0xF4108u);
        int cy = *(const int *)(wbase + 0xF4134u);
        if (cx <= 0 || cx >= 640) cx = 320;
        if (cy <= 0 || cy >= 480) cy = 240;
        if (walk3d_set_cur_pos)
            walk3d_set_cur_pos(cx, cy);
    } else {
        ddraw_emu_end_walk3d_menu_overlay(FALSE);

        *(volatile BYTE  *)(wbase + 0x163B6Cu) = 1;
        *(volatile DWORD *)(wbase + 0x1639ACu) = 0xFFFFFFFFu;
        *(volatile DWORD *)(wbase + 0x163A5Cu) = 0;
        *(volatile DWORD *)(wbase + 0x163A78u) = 0;
        *(volatile DWORD *)(wbase + 0x163BC8u) = 0;
        if (g_walk3d_pending_action == WALK3D_ACT_QUIT) {
            *(volatile DWORD *)(wbase + 0x163A44u) = 1;
            *(volatile DWORD *)(wbase + 0x163AB0u) = 0;
        }
    }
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

    BYTE *p = (BYTE *)(wbase + 0x18439u);
    BYTE *epilogue = (BYTE *)(wbase + 0x18605u);
    static const BYTE exp_epilogue[15] = {
        0x33, 0xC0, 0x5F, 0x5E, 0x5D, 0x5B, 0x81, 0xC4, 0x8C, 0x00, 0x00, 0x00, 0xC2, 0x10, 0x00
    };

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (p[0] != 0x68 || *(const DWORD *)(p + 1) != (DWORD)(wbase + 0x3B90Cu) ||
        p[5] != 0x68 || *(const DWORD *)(p + 6) != (DWORD)(wbase + 0x3B904u) ||
        p[10] != 0xE8)
        return;
    if (!VirtualQuery(epilogue, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (memcmp(epilogue, exp_epilogue, sizeof(exp_epilogue)) != 0)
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
    walk3d_wall_slide_init();
    ngi_fade_fix_init();

    g_walk3d_pending_action = WALK3D_ACT_NONE;
    g_walk3d_pending_slot = -1;
    g_walk3d_paused_ms = 0;
    g_in_walker_game = TRUE;

    int ret = real_Walker_Game(hwnd, shared);

    g_in_walker_game = FALSE;

    if (g_walk3d_pending_action != WALK3D_ACT_NONE) {
        /* Пропускаем запись инвентаря WALK3D обратно в мир в 0x00416320 */
        *(uintptr_t *)_AddressOfReturnAddress() = 0x004165A4u;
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

    ClipCursor(NULL);
    SetCursor(G_HCURSOR);
    normalize_show_cursor(TRUE);
    if (has_ngi)
        apply_parkan_menu_palette(&ngi);

    if (action == WALK3D_ACT_LOAD_SLOT && slot >= 0) {
        char sav_dir[64];
        char sav_file[MAX_PATH];
        _snprintf_s(sav_dir, sizeof(sav_dir), _TRUNCATE, "GAME%d.SAV", slot);
        _snprintf_s(sav_file, sizeof(sav_file), _TRUNCATE, "GAME%d.SAV\\starsec.dbn", slot);

        const size_t dbn_size = 0x33FACu;
        BYTE *sav_buf = (BYTE *)HeapAlloc(GetProcessHeap(), 0, dbn_size);
        BOOL loaded_ok = FALSE;

        if (sav_buf) {
            HANDLE hf = CreateFileA(sav_file, GENERIC_READ, FILE_SHARE_READ, NULL,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            if (hf != INVALID_HANDLE_VALUE) {
                DWORD got = 0;
                if (ReadFile(hf, sav_buf, (DWORD)dbn_size, &got, NULL) && got == (DWORD)dbn_size)
                    loaded_ok = TRUE;
                CloseHandle(hf);
            }
        }

        if (loaded_ok) {
            if (G_USE_49E420)
                fn_set_speed(G_GAME_SPEED);
            fn_free_world(G_PAUSE_DATA_PTR);
            fn_cleanup_state();
            fn_del_inv_files();

            memcpy((void *)0x00469C00u, sav_buf, dbn_size);
            if (fn_parkan_chdir(sav_dir) == 0) {
                fn_copy_inv_files("..");
                fn_parkan_chdir("..");
            }

            fn_post_load();
            DWORD trk_idx = (DWORD)G_CD_TRACKS[G_SYS_CUR * 64];
            DWORD cd_trk = G_CD_REMAP[trk_idx];
            fn_play_cd_track(9, *(DWORD *)0x00469B50u, cd_trk + 7, 1);
            fn_after_load();
        } else {
            if (G_USE_49E420)
                fn_set_speed(G_GAME_SPEED);
            fn_free_world(G_PAUSE_DATA_PTR);
            fn_cleanup_state();
            fn_load_sector("starsec0.dbn");
        }

        if (sav_buf)
            HeapFree(GetProcessHeap(), 0, sav_buf);
    } else {
        if (G_USE_49E420)
            fn_set_speed(G_GAME_SPEED);
        fn_free_world(G_PAUSE_DATA_PTR);
        fn_cleanup_state();
        fn_load_sector("starsec0.dbn");
    }

    G_DEAD_FLAG = 0;
    fn_redraw_3d(1);
    if (G_CD_ENABLED == 0 && G_SPACE_AMB_SND != 0)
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
    ((void (__cdecl *)(void))0x00416320u)();

    if (g_walk3d_pending_action == WALK3D_ACT_NONE) {
        DWORD *p_exit = (DWORD *)0x00469978u;
        if (g_walk3d_paused_ms >= 1000u && *p_exit == 0) {
            DWORD sub_sec = g_walk3d_paused_ms / 1000u;
            DWORD cur_t = G_UNIV_TIME;
            G_UNIV_TIME = (cur_t > sub_sec) ? (cur_t - sub_sec) : 0u;
        }
        g_walk3d_paused_ms = 0;
        return;
    }

    if (g_walk3d_pending_action == WALK3D_ACT_QUIT) {
        *(volatile DWORD *)0x00469978u = 2;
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

    *(uintptr_t *)_AddressOfReturnAddress() = 0x00415E8Fu;
}

static BOOL g_menu_hooked = FALSE;

void settings_menu_install_hook(void)
{
    if (g_menu_hooked)
        return;

    BYTE *target = (BYTE *)0x004058D0u;
    static const BYTE expected[8] = { 0x55, 0x8B, 0xEC, 0xB8, 0x70, 0x15, 0x00, 0x00 };

    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(target, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return;
    if (memcmp(target, expected, sizeof(expected)) != 0)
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
    FnWalkerGame *p_iat = (FnWalkerGame *)0x004452A8u;
    BYTE *p_call = (BYTE *)0x00415C9Bu;
    BYTE *p_epi_disp = (BYTE *)0x004165A4u;
    BYTE *p_epi_orch = (BYTE *)0x00415E8Fu;
    static const BYTE exp_call[5] = { 0xE8, 0x80, 0x06, 0x00, 0x00 };
    static const BYTE exp_epi[6]  = { 0x5F, 0x5E, 0x8B, 0xE5, 0x5D, 0xC3 };

    if (VirtualQuery(p_iat, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
        VirtualQuery(p_call, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
        VirtualQuery(p_epi_disp, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
        VirtualQuery(p_epi_orch, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
        memcmp(p_call, exp_call, sizeof(exp_call)) == 0 &&
        memcmp(p_epi_disp, exp_epi, sizeof(exp_epi)) == 0 &&
        memcmp(p_epi_orch, exp_epi, sizeof(exp_epi)) == 0) {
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

void settings_menu_patch_fonts(void)
{
    if (!g_menu_hooked)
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
        void *volatile *slot = (void *volatile *)font_addrs[i];
        if (!VirtualQuery((const void *)slot, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
            continue;
        void *fp = *slot;
        if (fp && fp != s_patched_fonts[i]) {
            patch_ngi_font_strip_color(fp, 0xE0u, 0xF8u);
            s_patched_fonts[i] = fp;
        }
    }
}
