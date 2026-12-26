/*
 * Независимое многодверное управление дверями и многосекторный рендер/коллизии
 * в WALK3D.DLL.
 *
 * В оригинальном WALK3D.DLL вся система дверей и видимости смежных комнат
 * рассчитана строго на ОДНУ открытую дверь (open_door, other_sec, door_opening,
 * door_closing, door_open_done, portal_a/b). Из-за этого:
 *   - нельзя открыть вторую дверь, пока открыта или закрывается первая;
 *   - если робот открывает дверь в другой части комнаты, игрок вынужден ждать,
 *     пока робот пройдёт и его дверь закроется;
 *   - при срабатывании двери скорость игрока принудительно сбрасывается до 10.0f.
 *
 * В Dec97-сборке WALK3D.DLL (STEAM_RU/ENG, GOG_RU, Second/Gold Edition) данный
 * модуль полностью заменяет однодверную машину состояний для вертикальных дверей
 * (wall[+0x20] == 0, типы 1, 2, 0x3C, 0x3D, 0x3E) на массив независимых слотов
 * (до 16 одновременно открытых/анимируемых дверей) и расширяет проверки сектора
 * (рендер стен/полов/объектов/снарядов/эффектов, коллизии, высота пола, видимость,
 * активация и контекст ИИ роботов) с пары (cur_sec, other_sec) на 64-битную
 * битовую маску всех активных секторов g_active_sec_mask.
 *
 * На сборках Nov97 (GOG_ENG) и Jul97 (First Edition) сохраняется безопасный
 * базовый перехват выбора и закрытия двери.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "walk3d_door_fix.h"
#include "game_ver.h"

/* ---------- Общие RVA (через WR для совместимости всех версий) ---------- */
#define W3D_RVA_FORCED_DOOR        WR(0x03B244u)
#define W3D_RVA_LOCK_3D            WR(0x03B264u)
#define W3D_RVA_LOCK_3E            WR(0x03B268u)
#define W3D_RVA_PLAYER_HEIGHT      WR(0x03B314u)
#define W3D_RVA_DOOR_CLOSING       WR(0x066878u)
#define W3D_RVA_WALLS_PTR          WR(0x0678F0u)
#define W3D_RVA_VERTS_PTR          WR(0x078F70u)
#define W3D_RVA_PLAYER_HEAD_Z      WR(0x08C4ECu)
#define W3D_RVA_PLAYER_FOOT_Z      WR(0x08C804u)
#define W3D_RVA_PLAYER_POS         WR(0x08C828u)
#define W3D_RVA_SEC_WALL_LISTS     WR(0x08C870u)
#define W3D_RVA_SEC_WALL_COUNTS    WR(0x08D310u)
#define W3D_RVA_OTHER_SEC          WR(0x0F0A18u)
#define W3D_RVA_CUR_SEC            WR(0x0F0A28u)
#define W3D_RVA_OPEN_DOOR          WR(0x0F410Cu)
#define W3D_RVA_PORTAL_A           WR(0x0F4110u)
#define W3D_RVA_PORTAL_B           WR(0x0F4138u)
#define W3D_RVA_BEST_DOOR_WALL     WR(0x0F5F60u)
#define W3D_RVA_BEST_DOOR_DIST     WR(0x155718u)
#define W3D_RVA_DOOR_OPEN_DONE     WR(0x155CA0u)
#define W3D_RVA_DOOR_OPENING       WR(0x15AD04u)
#define W3D_RVA_NUM_VERTS          WR(0x163B08u)
#define W3D_RVA_NUM_WALLS          WR(0x163B30u)
#define W3D_RVA_IN_TERMINAL        WR(0x163BC0u)

#define W3D_RVA_DIST3D_FN          WR(0x010140u)
#define W3D_RVA_DOOR_SELECT_DETOUR WR(0x01ADFDu)
#define W3D_RVA_DOOR_SELECT_CONT   WR(0x01AE03u)
#define W3D_RVA_DOOR_CLOSE_CALL    WR(0x01AF85u)

/* ---------- Таблица RVA многодверного/многосекторного и межзонного режимов (Dec97 / Nov97 / Jul97) ---------- */
typedef struct {
    DWORD rva_mission_ptr;
    DWORD rva_objs_ptr;
    DWORD rva_prev_yaw;
    DWORD rva_sec_obj_lists;
    DWORD rva_sec_obj_counts;
    DWORD rva_sec_visited;
    DWORD rva_sec_room_type;
    DWORD rva_cos_yaw;
    DWORD rva_sin_yaw;
    DWORD rva_wall_angles_ptr;
    DWORD rva_robot_door_ready;
    DWORD rva_pitch;
    DWORD rva_num_objs;
    DWORD rva_player_speed;
    DWORD rva_snd_door_open;
    DWORD rva_snd_door_close;
    DWORD rva_zone_id;
    DWORD rva_room_banner_id;
    DWORD rva_tick_count;
    DWORD rva_yaw;

    DWORD fn_play_sound3d;
    DWORD fn_zone_spawn;
    DWORD fn_zone_center;
    DWORD fn_alert_sec;
    DWORD fn_update_banner;

    DWORD hook_proj_sec,       dst_proj_keep,       dst_proj_skip;
    DWORD hook_robot_wake1,    dst_rwake1_ok,       dst_rwake1_skip;
    DWORD hook_robot_wake2,    dst_rwake2_ok,       dst_rwake2_skip;
    DWORD hook_robot_ai_call,  dst_rai_cont;
    DWORD hook_vis_next_sec,   dst_vis_loop,        dst_vis_done;
    DWORD hook_zone_door_enter, dst_zone_door_switch;
    DWORD hook_render_wall,    dst_rwall_draw,      dst_rwall_skip;
    DWORD hook_render_floor,   dst_rfloor_draw,     dst_rfloor_skip;
    DWORD hook_fx1_sec,        dst_fx1_ok,          dst_fx1_miss;
    DWORD hook_fx2_sec,        dst_fx2_ok,          dst_fx2_skip;
    DWORD hook_coll1_door,     dst_coll1_skip_wall, dst_coll1_keep_wall;
    DWORD hook_coll1_next,     dst_coll1_next,      dst_coll1_done;
    DWORD hook_coll2_door,     dst_coll2_skip_wall, dst_coll2_keep_wall;
    DWORD hook_coll2_next,     dst_coll2_next,      dst_coll2_done;
    DWORD hook_zone_spawn_call;
    DWORD hook_spr_sort_sec,   dst_spr_sort_keep,   dst_spr_sort_skip;
    DWORD hook_spr_draw_sec,   dst_spr_draw_keep,   dst_spr_draw_skip;
    DWORD hook_floor_z_next,   dst_flz_next,        dst_flz_done;

    /* Многосекторный рендер дверей/динамических стен, спецполов и wtype==4 (без дублирования) */
    DWORD rva_floors_ptr;
    DWORD rva_sec_floor_lists;
    DWORD rva_sec_floor_counts;
    DWORD rva_wall_anim_tbl;
    DWORD rva_floor_anim_tbl;
    DWORD rva_vrt_3d;
    DWORD rva_water_z;
    DWORD rva_water_div;
    DWORD fn_render_wall;
    DWORD fn_render_floor;
    DWORD call_door_wall_1;
    DWORD call_elev_floor_1;
    DWORD call_elev_wall_1;
    DWORD hook_call_render_doors,       fn_render_doors;
    DWORD hook_call_render_wt4,         fn_render_wt4;
    DWORD hook_call_render_translucent, fn_render_translucent;

    /* Снятие неуязвимости роботов в дверных проёмах (mov byte ptr [edx+ebp+7Dh], 0 -> 1) */
    DWORD rva_robot_door_invuln1;
    DWORD rva_robot_door_invuln2;

    /* Защита от повторной телепортации роботов между дверями (100113F0 -> 10011590 -> 10011620) */
    DWORD rva_ambush_timer;
    DWORD hook_ambush_try_door;
    DWORD fn_ambush_try_door;
} Walk3dMultiLayout;

static const Walk3dMultiLayout k_lay_dec97 = {
    0x04C608u, 0x0678F4u, 0x08C2C8u, 0x08DDB4u, 0x08E854u, 0x08E856u, 0x08E858u,
    0x11F81Cu, 0x11F8F0u, 0x11F9C8u, 0x15451Cu, 0x155700u, 0x159BBCu, 0x159BC0u,
    0x15AD24u, 0x15AD28u, 0x1639ACu, 0x1639B8u, 0x163A9Cu, 0x163AC4u,
    0x0146D0u, 0x028580u, 0x0287B0u, 0x02AEE0u, 0x02BBB0u,
    0x00EACEu, 0x00EAE4u, 0x00ED42u,
    0x011D2Au, 0x011D3Au, 0x011D51u,
    0x011D64u, 0x011D74u, 0x011D84u,
    0x011F2Du, 0x011F3Du,
    0x01A96Au, 0x01B288u, 0x01A983u,
    0x01B8D3u, 0x01BB00u,
    0x01BCB1u, 0x01BCECu, 0x01BEA8u,
    0x01BDB4u, 0x01BDE0u, 0x01BEA8u,
    0x01C381u, 0x01C3CEu, 0x01C393u,
    0x01C5DAu, 0x01C5F0u, 0x01C687u,
    0x01CC39u, 0x01CD45u, 0x01CC45u,
    0x01CD6Cu, 0x01CBD6u, 0x01CD87u,
    0x01CE3Fu, 0x01CF08u, 0x01CE4Bu,
    0x01CF2Bu, 0x01CDE1u, 0x01CF46u,
    0x01DAE0u,
    0x01F8A6u, 0x01F8C2u, 0x01FA58u,
    0x01FBF1u, 0x01FC12u, 0x01FE36u,
    0x026A7Au, 0x0264B0u, 0x026484u,
    0x0678F8u, 0x08D312u, 0x08DDB2u, 0x067100u, 0x066890u, 0x11F85Cu, 0x03B324u, 0x03B24Cu,
    0x024500u, 0x0248D0u, 0x026AFAu, 0x027390u, 0x027430u,
    0x01C32Fu, 0x026AB0u,
    0x01C334u, 0x027340u,
    0x01C59Du, 0x026CF0u,
    0x014BE9u, 0x014BF8u,
    0x1639E8u, 0x011544u, 0x011590u
};

static const Walk3dMultiLayout k_lay_nov97 = {
    0x04D470u, 0x06A104u, 0x08EAD8u, 0x0905C4u, 0x091064u, 0x091066u, 0x091068u,
    0x12202Cu, 0x122100u, 0x1221D8u, 0x156D2Cu, 0x157F10u, 0x15C3CCu, 0x15C3D0u,
    0x15D534u, 0x15D538u, 0x1661BCu, 0x1661C8u, 0x1662ACu, 0x1662D4u,
    0x014DF0u, 0x028E10u, 0x029040u, 0x02B780u, 0x02C450u,
    0x00F1EEu, 0x00F204u, 0x00F462u,
    0x01244Au, 0x01245Au, 0x012471u,
    0x012484u, 0x012494u, 0x0124A4u,
    0x01264Du, 0x01265Du,
    0x01AFC3u, 0x01BA01u, 0x01AFDCu,
    0x01C04Cu, 0x01C282u,
    0x01C410u, 0x01C44Bu, 0x01C60Cu,
    0x01C51Eu, 0x01C54Au, 0x01C60Cu,
    0x01CAEFu, 0x01CB3Cu, 0x01CB01u,
    0x01CD48u, 0x01CD5Eu, 0x01CDF5u,
    0x01D3C9u, 0x01D4D5u, 0x01D3D5u,
    0x01D4FCu, 0x01D366u, 0x01D517u,
    0x01D5CFu, 0x01D698u, 0x01D5DBu,
    0x01D6BBu, 0x01D571u, 0x01D6D6u,
    0x01E27Bu,
    0x0200D6u, 0x0200F2u, 0x020288u,
    0x020428u, 0x02043Cu, 0x020660u,
    0x02730Au, 0x026D40u, 0x026D14u,
    0x06A108u, 0x08FB22u, 0x0905C2u, 0x069910u, 0x0690A0u, 0x12206Cu, 0x03B334u, 0x03B25Cu,
    0x024D90u, 0x025160u, 0x02738Au, 0x027C20u, 0x027CC0u,
    0x01CAA2u, 0x027340u,
    0x01CAA7u, 0x027BD0u,
    0x01CD0Bu, 0x027580u,
    0x015309u, 0x015318u,
    0x1661F8u, 0x011C64u, 0x011CB0u
};

static const Walk3dMultiLayout k_lay_jul97 = {
    0x04DF90u, 0x06A754u, 0x08F148u, 0x090C0Cu, 0x0916ACu, 0x0916AEu, 0x0916B0u,
    0x122674u, 0x122748u, 0x122820u, 0x157374u, 0x158558u, 0x15CA14u, 0x15CA18u,
    0x15DB7Cu, 0x15DB80u, 0x166804u, 0x166810u, 0x1668E8u, 0x166910u,
    0x014610u, 0x02A600u, 0x02A820u, 0x02D880u, 0x02EAC0u,
    0x00EA1Eu, 0x00EA34u, 0x00EC92u,
    0x011BD1u, 0x011BE1u, 0x011C00u,
    0x011C13u, 0x011C23u, 0x011C33u,
    0x011DCAu, 0x011E1Cu,
    0x01AA73u, 0x01B4EEu, 0x01AA8Cu,
    0x01BB39u, 0x01BE6Fu,
    0x01C01Du, 0x01C058u, 0x01C286u,
    0x01C104u, 0x01C13Fu, 0x01C286u,
    0x01C764u, 0x01C77Au, 0x01C838u,
    0x01C98Du, 0x01C9A3u, 0x01CA37u,
    0x01D039u, 0x01D145u, 0x01D045u,
    0x01D16Cu, 0x01CFD6u, 0x01D187u,
    0x01D23Fu, 0x01D308u, 0x01D24Bu,
    0x01D32Bu, 0x01D1E1u, 0x01D346u,
    0x01DE68u,
    0x020246u, 0x020262u, 0x0203F8u,
    0x020598u, 0x0205ACu, 0x02080Cu,
    0x0289BAu, 0x0283F0u, 0x0283C4u,
    0x06A758u, 0x09016Au, 0x090C0Au, 0x069F60u, 0x0696F0u, 0x1226B4u, 0x03E318u, 0x03E240u,
    0x025060u, 0x025650u, 0x028A38u, 0x0294E6u, 0x02954Bu,
    0x01C711u, 0x0289F0u,
    0x01C716u, 0x0294A0u,
    0x01C950u, 0x028C30u,
    0x014B0Cu, 0x014B1Bu,
    0x166838u, 0x011404u, 0x011450u
};

static const Walk3dMultiLayout *g_lay = &k_lay_dec97;

#define D97_RVA_MISSION_PTR        (g_lay->rva_mission_ptr)
#define D97_RVA_OBJS_PTR           (g_lay->rva_objs_ptr)
#define D97_RVA_PREV_YAW           (g_lay->rva_prev_yaw)
#define D97_RVA_SEC_OBJ_LISTS      (g_lay->rva_sec_obj_lists)
#define D97_RVA_SEC_OBJ_COUNTS     (g_lay->rva_sec_obj_counts)
#define D97_RVA_SEC_VISITED        (g_lay->rva_sec_visited)
#define D97_RVA_SEC_ROOM_TYPE      (g_lay->rva_sec_room_type)
#define D97_RVA_COS_YAW            (g_lay->rva_cos_yaw)
#define D97_RVA_SIN_YAW            (g_lay->rva_sin_yaw)
#define D97_RVA_WALL_ANGLES_PTR    (g_lay->rva_wall_angles_ptr)
#define D97_RVA_ROBOT_DOOR_READY   (g_lay->rva_robot_door_ready)
#define D97_RVA_PITCH              (g_lay->rva_pitch)
#define D97_RVA_NUM_OBJS           (g_lay->rva_num_objs)
#define D97_RVA_PLAYER_SPEED       (g_lay->rva_player_speed)
#define D97_RVA_SND_DOOR_OPEN      (g_lay->rva_snd_door_open)
#define D97_RVA_SND_DOOR_CLOSE     (g_lay->rva_snd_door_close)
#define D97_RVA_ZONE_ID            (g_lay->rva_zone_id)
#define D97_RVA_ROOM_BANNER_ID     (g_lay->rva_room_banner_id)
#define D97_RVA_TICK_COUNT         (g_lay->rva_tick_count)
#define D97_RVA_YAW                (g_lay->rva_yaw)

#define D97_RVA_FN_PLAY_SOUND3D    (g_lay->fn_play_sound3d)
#define D97_RVA_FN_ZONE_SPAWN      (g_lay->fn_zone_spawn)
#define D97_RVA_FN_ZONE_CENTER     (g_lay->fn_zone_center)
#define D97_RVA_FN_ALERT_SEC       (g_lay->fn_alert_sec)
#define D97_RVA_FN_UPDATE_BANNER   (g_lay->fn_update_banner)

#define D97_HOOK_PROJ_SEC          (g_lay->hook_proj_sec)
#define D97_HOOK_ROBOT_WAKE1       (g_lay->hook_robot_wake1)
#define D97_HOOK_ROBOT_WAKE2       (g_lay->hook_robot_wake2)
#define D97_HOOK_ROBOT_AI_CALL     (g_lay->hook_robot_ai_call)
#define D97_HOOK_VIS_NEXT_SEC      (g_lay->hook_vis_next_sec)
#define D97_HOOK_ZONE_DOOR_ENTER   (g_lay->hook_zone_door_enter)
#define D97_RVA_ZONE_DOOR_SWITCH   (g_lay->dst_zone_door_switch)
#define D97_HOOK_RENDER_WALL_SEC   (g_lay->hook_render_wall)
#define D97_HOOK_RENDER_FLOOR_SEC  (g_lay->hook_render_floor)
#define D97_HOOK_FX1_SEC           (g_lay->hook_fx1_sec)
#define D97_HOOK_FX2_SEC           (g_lay->hook_fx2_sec)
#define D97_HOOK_COLL1_DOOR_SKIP   (g_lay->hook_coll1_door)
#define D97_HOOK_COLL1_NEXT_SEC    (g_lay->hook_coll1_next)
#define D97_HOOK_COLL2_DOOR_SKIP   (g_lay->hook_coll2_door)
#define D97_HOOK_COLL2_NEXT_SEC    (g_lay->hook_coll2_next)
#define D97_HOOK_ZONE_SPAWN_CALL   (g_lay->hook_zone_spawn_call)
#define D97_HOOK_SPR_SORT_SEC      (g_lay->hook_spr_sort_sec)
#define D97_HOOK_SPR_DRAW_SEC      (g_lay->hook_spr_draw_sec)
#define D97_HOOK_FLOOR_Z_NEXT_SEC  (g_lay->hook_floor_z_next)

#define W3D_SEC_STRIDE             0x2000u
#define W3D_MAX_SEC_ID             64
#define W3D_MAX_SEC_WALLS          1360
#define W3D_MAX_SEC_OBJS           1360
#define W3D_MAX_ACTIVE_DOORS       16
#define W3D_MAX_TRACKED_OBJS       512

/* Параметры открытия/закрытия дверей:
 * порог закрытия строго превышает максимальную дистанцию открытия с учётом
 * упреждения (OPEN_STATIC + LEAD_MAX), чтобы при подходе к двери и остановке
 * она никогда не открывалась и сразу не захлопывалась. */
#define W3D_DOOR_OPEN_STATIC_DIST  13500.0f
#define W3D_DOOR_LEAD_HORIZ_TICKS  4.5f
#define W3D_DOOR_LEAD_VERT_TICKS   8.5f
#define W3D_DOOR_LEAD_HORIZ_MAX    11000.0f
#define W3D_DOOR_LEAD_VERT_MAX     19500.0f
#define W3D_DOOR_CLOSE_HORIZ_DIST  28500.0f
#define W3D_DOOR_CLOSE_VERT_DIST   37000.0f
#define W3D_DOOR_MAX_STEP_SPEED    4500.0f
#define W3D_ROBOT_DOOR_HOLD_DIST   15400.0f
#define W3D_ROBOT_DOOR_HOLD_TICKS  25

#define W3D_FRAC_SINGLE            0.19607843458652496f
#define W3D_FRAC_DOUBLE            0.09803921729326248f
#define W3D_FRAC_VERT              0.09900989383459091f

typedef float (__cdecl *FnDist3d)(const float *a, const float *b);
typedef void  (__cdecl *FnAlertSec)(int sec);
typedef void  (__cdecl *FnPlaySound3d)(int snd_id, float x, float y, float z);
typedef void  (__cdecl *FnUpdateBanner)(void);
typedef void  (__cdecl *FnRobotAi)(int obj_idx);
typedef int   (__cdecl *FnZoneSpawn)(void);
typedef void  (__stdcall *FnRenderWallStd)(void *vrt, int wall_idx, int use_lm, int flags);
typedef void  (__stdcall *FnRenderWallJ97)(void *vrt, int wall_idx, int flags);
typedef void  (__stdcall *FnRenderFloorStd)(int floor_idx, int use_lm, int flags);
typedef void  (__stdcall *FnRenderFloorJ97)(int floor_idx, int flags);

typedef struct {
    float j0x, j0y;
    float ux, uy;
    float nx, ny;
    float len;
    float t_min, t_max;
    float z_bot, z_top;
} DoorSlab;

enum {
    DOOR_STATE_OPENING = 1,
    DOOR_STATE_OPEN    = 2,
    DOOR_STATE_CLOSING = 3
};

typedef struct {
    BOOL     active;
    int      wall_idx;
    uint16_t wtype;
    int      sec_a;
    int      sec_b;
    int      state;
    int      step;
    int      max_steps;
    int      open_hold_ticks;
    BOOL     opened_by_robot;
    BOOL     opened_by_player;
    BOOL     alerted_sec;
    BOOL     played_open_snd;
    BOOL     played_close_snd;

    DoorSlab slab;
    float    pa[3];
    float    pb[3];

    /* Сохранённая исходная геометрия закрытой двери для точного восстановления без дрейфа */
    int      num_v;
    int      v_idx[8];
    float    orig_v[8][3];
    float    step_dx;
    float    step_dy;
    float    step_dz;

    int      orig_w60[4];
    int      step_w60;
    int      vert_height;
    float    vert_uv_scale;
    float    orig_uv[8];
} DoorSlot;

static BOOL         g_hooked                = FALSE;
static BOOL         g_multi_mode            = FALSE;
static uintptr_t    g_wbase                 = 0;
static uintptr_t    g_door_select_cont_addr = 0;
static uintptr_t    g_best_door_wall_addr   = 0;
static FnDist3d     real_dist3d             = NULL;

/* Кэш для базового (fallback) режима Nov97/Jul97 */
static BOOL         g_cached_valid          = FALSE;
static int          g_cached_door           = -1;
static const BYTE  *g_cached_walls          = NULL;
static int          g_cached_num_walls      = 0;
static DoorSlab     g_cached_slab;

/* Многодверное состояние (Dec97) */
static DoorSlot     g_doors[W3D_MAX_ACTIVE_DOORS];
static uint64_t     g_active_sec_mask       = 0;

static const BYTE  *g_lvl_walls             = NULL;
static const BYTE  *g_lvl_verts             = NULL;
static int          g_lvl_num_walls         = 0;
static int          g_lvl_num_verts         = 0;
static uint32_t     g_lvl_last_tick         = 0;

static BOOL         g_have_prev_pos         = FALSE;
static float        g_prev_px               = 0.0f;
static float        g_prev_py               = 0.0f;
static float        g_prev_pz               = 0.0f;
static float        g_vel_x                 = 0.0f;
static float        g_vel_y                 = 0.0f;

static BOOL         g_prev_obj_valid[W3D_MAX_TRACKED_OBJS];
static float        g_prev_obj_x[W3D_MAX_TRACKED_OBJS];
static float        g_prev_obj_y[W3D_MAX_TRACKED_OBJS];

/* Адреса возврата для naked-переходников (Dec97) */
static uintptr_t g_addr_proj_keep        = 0;
static uintptr_t g_addr_proj_skip        = 0;
static uintptr_t g_addr_rwake1_ok        = 0;
static uintptr_t g_addr_rwake1_skip      = 0;
static uintptr_t g_addr_rwake2_ok        = 0;
static uintptr_t g_addr_rwake2_skip      = 0;
static uintptr_t g_addr_rai_cont         = 0;
static uintptr_t g_addr_vis_loop         = 0;
static uintptr_t g_addr_vis_done         = 0;
static uintptr_t g_addr_rwall_draw       = 0;
static uintptr_t g_addr_rwall_skip       = 0;
static uintptr_t g_addr_rfloor_draw      = 0;
static uintptr_t g_addr_rfloor_skip      = 0;
static uintptr_t g_addr_fx1_ok           = 0;
static uintptr_t g_addr_fx1_miss         = 0;
static uintptr_t g_addr_fx2_ok           = 0;
static uintptr_t g_addr_fx2_skip         = 0;
static uintptr_t g_addr_coll1_skip_wall  = 0;
static uintptr_t g_addr_coll1_keep_wall  = 0;
static uintptr_t g_addr_coll1_next       = 0;
static uintptr_t g_addr_coll1_done       = 0;
static uintptr_t g_addr_coll2_skip_wall  = 0;
static uintptr_t g_addr_coll2_keep_wall  = 0;
static uintptr_t g_addr_coll2_next       = 0;
static uintptr_t g_addr_coll2_done       = 0;
static uintptr_t g_addr_spr_sort_keep    = 0;
static uintptr_t g_addr_spr_sort_skip    = 0;
static uintptr_t g_addr_spr_draw_keep    = 0;
static uintptr_t g_addr_spr_draw_skip    = 0;
static uintptr_t g_addr_flz_next         = 0;
static uintptr_t g_addr_flz_done         = 0;
static uintptr_t g_addr_objs_ptr_var     = 0;
static uintptr_t g_addr_cur_sec_var      = 0;
static uintptr_t g_addr_zone_door_switch = 0;

/* Состояние плавного перехода через межзонные двери (wtype 0x32..0x3B) без автоцентрирования и остановки */
static FnZoneSpawn real_zone_spawn_at_door = NULL;
static BOOL        g_zone_trans_pending    = FALSE;
static BOOL        g_zone_skip_empty_flush = FALSE;
static float       g_zone_trans_delta_yaw  = 0.0f;
static float       g_zone_trans_pitch      = 0.0f;
static float       g_zone_trans_speed      = 0.0f;

static BOOL is_readable_ptr(const void *p, size_t size)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!p || size == 0)
        return FALSE;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
        return FALSE;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))
        return FALSE;
    uintptr_t start = (uintptr_t)p;
    uintptr_t end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    return (start + size >= start) && (start + size <= end);
}

static BOOL is_door_unlocked(uintptr_t wbase, uint16_t wtype)
{
    if (wtype == 1u || wtype == 2u || wtype == 0x3Cu)
        return TRUE;
    if (wtype == 0x3Du)
        return (*(const volatile int *)(wbase + W3D_RVA_LOCK_3D) == 0);
    if (wtype == 0x3Eu)
        return (*(const volatile int *)(wbase + W3D_RVA_LOCK_3E) == 0);
    return FALSE;
}

static void get_vert_xy(const BYTE *verts, int vi, float *out_x, float *out_y)
{
    const float *v = (const float *)(verts + (size_t)vi * 0x20u);
    *out_x = v[0];
    *out_y = v[1];
}

static float dist2_xy(float ax, float ay, float bx, float by)
{
    float dx = ax - bx;
    float dy = ay - by;
    return dx * dx + dy * dy;
}

static BOOL build_door_slab(const BYTE *walls, const BYTE *verts,
                            int num_walls, int num_verts,
                            int wi, DoorSlab *out)
{
    if (!walls || !verts || wi < 0 || wi >= num_walls || !out)
        return FALSE;

    const BYTE *w = walls + (size_t)wi * 0x80u;
    if (w[0x20] != 0)
        return FALSE;

    int16_t v4 = *(const int16_t *)(w + 8);
    int16_t v5 = *(const int16_t *)(w + 10);
    int16_t v6 = *(const int16_t *)(w + 12);
    int16_t v7 = *(const int16_t *)(w + 14);
    if (v4 < 0 || v4 >= num_verts || v5 < 0 || v5 >= num_verts ||
        v6 < 0 || v6 >= num_verts || v7 < 0 || v7 >= num_verts)
        return FALSE;

    float j0x, j0y, j1x, j1y;
    get_vert_xy(verts, v4, &j0x, &j0y);
    get_vert_xy(verts, v5, &j1x, &j1y);

    uint16_t wtype = *(const uint16_t *)(w + 0x24);
    if (wtype == 2u && wi + 3 < num_walls) {
        const BYTE *w3 = walls + (size_t)(wi + 3) * 0x80u;
        uint16_t t3 = *(const uint16_t *)(w3 + 0x24);
        int16_t v4b = *(const int16_t *)(w3 + 8);
        int16_t v5b = *(const int16_t *)(w3 + 10);
        if (t3 == 5u && w3[0x20] == 0 &&
            v4b >= 0 && v4b < num_verts && v5b >= 0 && v5b < num_verts) {
            float px, py, qx, qy;
            get_vert_xy(verts, v4b, &px, &py);
            get_vert_xy(verts, v5b, &qx, &qy);

            float seam2 = dist2_xy(j0x, j0y, px, py);
            float d2;
            d2 = dist2_xy(j0x, j0y, qx, qy); if (d2 < seam2) seam2 = d2;
            d2 = dist2_xy(j1x, j1y, px, py); if (d2 < seam2) seam2 = d2;
            d2 = dist2_xy(j1x, j1y, qx, qy); if (d2 < seam2) seam2 = d2;

            if (seam2 < 256.0f * 256.0f) {
                float pts_x[4] = { j0x, j1x, px, qx };
                float pts_y[4] = { j0y, j1y, py, qy };
                float best2 = dist2_xy(j0x, j0y, j1x, j1y);
                int best_a = 0, best_b = 1;
                for (int a = 0; a < 4; ++a) {
                    for (int b = a + 1; b < 4; ++b) {
                        float ab2 = dist2_xy(pts_x[a], pts_y[a], pts_x[b], pts_y[b]);
                        if (ab2 > best2) {
                            best2 = ab2;
                            best_a = a;
                            best_b = b;
                        }
                    }
                }
                j0x = pts_x[best_a];
                j0y = pts_y[best_a];
                j1x = pts_x[best_b];
                j1y = pts_y[best_b];
            }
        }
    }

    float ex = j1x - j0x;
    float ey = j1y - j0y;
    float len = sqrtf(ex * ex + ey * ey);
    if (len < 100.0f || len > 100000.0f)
        return FALSE;

    float ux = ex / len;
    float uy = ey / len;
    float nx = -uy;
    float ny = ux;

    float t_min = 0.0f;
    float t_max = 0.0f;
    if (wi + 1 < num_walls) {
        const BYTE *w1 = walls + (size_t)(wi + 1) * 0x80u;
        uint16_t t1 = *(const uint16_t *)(w1 + 0x24);
        int16_t v4_1 = *(const int16_t *)(w1 + 8);
        if (t1 == 5u && w1[0x20] == 0 && v4_1 >= 0 && v4_1 < num_verts) {
            float bx, by;
            get_vert_xy(verts, v4_1, &bx, &by);
            float t_back = (bx - j0x) * nx + (by - j0y) * ny;
            if (fabsf(t_back) <= 6000.0f) {
                if (t_back < t_min) t_min = t_back;
                if (t_back > t_max) t_max = t_back;
            }
        }
    }

    const float *p6 = (const float *)(verts + (size_t)v6 * 0x20u);
    const float *p7 = (const float *)(verts + (size_t)v7 * 0x20u);
    float z_bot = (p6[2] < p7[2]) ? p6[2] : p7[2];
    float z_top = (p6[2] > p7[2]) ? p6[2] : p7[2];

    out->j0x = j0x;
    out->j0y = j0y;
    out->ux = ux;
    out->uy = uy;
    out->nx = nx;
    out->ny = ny;
    out->len = len;
    out->t_min = t_min;
    out->t_max = t_max;
    out->z_bot = z_bot;
    out->z_top = z_top;
    return TRUE;
}

static float door_slab_dist(const DoorSlab *s, float px, float py, float pz)
{
    float dx = px - s->j0x;
    float dy = py - s->j0y;
    float along = dx * s->ux + dy * s->uy;
    float perp  = dx * s->nx + dy * s->ny;

    float ds = 0.0f;
    if (along < 0.0f)
        ds = -along;
    else if (along > s->len)
        ds = along - s->len;

    float dt = 0.0f;
    if (perp < s->t_min)
        dt = s->t_min - perp;
    else if (perp > s->t_max)
        dt = perp - s->t_max;

    float dz = 0.0f;
    if (pz < s->z_bot)
        dz = s->z_bot - pz;
    else if (pz > s->z_top)
        dz = pz - s->z_top;

    return sqrtf(ds * ds + dt * dt + dz * dz);
}

static float door_slab_effective_dist(const DoorSlab *s, uint16_t wtype,
                                      float px, float py, float pz,
                                      float vx, float vy, float *out_raw_d)
{
    float raw_d = door_slab_dist(s, px, py, pz);
    if (out_raw_d)
        *out_raw_d = raw_d;

    float dx = px - s->j0x;
    float dy = py - s->j0y;
    float along = dx * s->ux + dy * s->uy;
    float perp  = dx * s->nx + dy * s->ny;

    float c_along = along;
    if (c_along < 0.0f)
        c_along = 0.0f;
    else if (c_along > s->len)
        c_along = s->len;

    float c_perp = perp;
    if (c_perp < s->t_min)
        c_perp = s->t_min;
    else if (c_perp > s->t_max)
        c_perp = s->t_max;

    float qx = (s->j0x + c_along * s->ux + c_perp * s->nx) - px;
    float qy = (s->j0y + c_along * s->uy + c_perp * s->ny) - py;
    float qlen = sqrtf(qx * qx + qy * qy);
    float approach = (qlen > 1.0f) ? ((vx * qx + vy * qy) / qlen) : 0.0f;
    if (approach < 0.0f)
        approach = 0.0f;

    float lead;
    if (wtype == 0x3Cu || wtype == 0x3Eu) {
        lead = approach * W3D_DOOR_LEAD_VERT_TICKS;
        if (lead > W3D_DOOR_LEAD_VERT_MAX)
            lead = W3D_DOOR_LEAD_VERT_MAX;
    } else {
        lead = approach * W3D_DOOR_LEAD_HORIZ_TICKS;
        if (lead > W3D_DOOR_LEAD_HORIZ_MAX)
            lead = W3D_DOOR_LEAD_HORIZ_MAX;
    }

    float eff = raw_d - lead;
    if (eff < 0.0f)
        eff = 0.0f;
    return eff;
}

static void reset_multi_door_state(void)
{
    memset(g_doors, 0, sizeof(g_doors));
    g_active_sec_mask = 0;
    g_have_prev_pos = FALSE;
    g_vel_x = 0.0f;
    g_vel_y = 0.0f;
    memset(g_prev_obj_valid, 0, sizeof(g_prev_obj_valid));
}

/* ---------- Вспомогательные функции многосекторных хуков ---------- */

static int __cdecl is_sec_active(int sec)
{
    if (sec < 0 || sec >= W3D_MAX_SEC_ID)
        return 0;
    if (g_active_sec_mask & (1ULL << (unsigned)sec))
        return 1;
    uintptr_t wbase = g_wbase;
    if (wbase) {
        if (sec == *(const volatile int *)(wbase + W3D_RVA_CUR_SEC))
            return 1;
        int other = *(const volatile int *)(wbase + W3D_RVA_OTHER_SEC);
        if (other >= 0 && sec == other)
            return 1;
    }
    return 0;
}

static int __cdecl is_sec_pair_active(int sec1, int sec2)
{
    return (is_sec_active(sec1) || is_sec_active(sec2)) ? 1 : 0;
}

static int __cdecl next_active_sec(int prev_sec)
{
    uintptr_t wbase = g_wbase;
    int cur = wbase ? *(const volatile int *)(wbase + W3D_RVA_CUR_SEC) : -1;
    uint64_t mask = g_active_sec_mask;
    if (wbase) {
        int other = *(const volatile int *)(wbase + W3D_RVA_OTHER_SEC);
        if (other >= 0 && other < W3D_MAX_SEC_ID)
            mask |= (1ULL << (unsigned)other);
    }
    if (cur >= 0 && cur < W3D_MAX_SEC_ID)
        mask &= ~(1ULL << (unsigned)cur);

    int start = (prev_sec == cur || prev_sec < 0) ? 0 : (prev_sec + 1);
    for (int s = start; s < W3D_MAX_SEC_ID; ++s) {
        if (mask & (1ULL << (unsigned)s))
            return s;
    }
    return -1;
}

static int __cdecl is_wall_open_door(int wi)
{
    uintptr_t wbase = g_wbase;
    if (wbase && wi == *(const volatile int *)(wbase + W3D_RVA_OPEN_DOOR))
        return 1;
    for (int i = 0; i < W3D_MAX_ACTIVE_DOORS; ++i) {
        if (g_doors[i].active && g_doors[i].wall_idx == wi)
            return 1;
    }
    return 0;
}

static void __cdecl call_robot_ai_with_door_ctx(FnRobotAi ai_fn, int obj_idx)
{
    if (!ai_fn)
        return;

    uintptr_t wbase = g_wbase;
    if (!wbase) {
        ai_fn(obj_idx);
        return;
    }

    int saved_other   = *(volatile int *)(wbase + W3D_RVA_OTHER_SEC);
    int saved_open    = *(volatile int *)(wbase + W3D_RVA_OPEN_DOOR);
    int saved_opening = *(volatile int *)(wbase + W3D_RVA_DOOR_OPENING);

    const BYTE *objs = *(const BYTE *const volatile *)(wbase + D97_RVA_OBJS_PTR);
    int cur_sec = *(const volatile int *)(wbase + W3D_RVA_CUR_SEC);
    if (objs && obj_idx >= 0) {
        const BYTE *obj = objs + (size_t)obj_idx * 0x80u;
        int rsec = (int)(uint8_t)obj[0x29];
        float rx = *(const float *)(obj + 0x00);
        float ry = *(const float *)(obj + 0x04);
        float rz = *(const float *)(obj + 0x14);

        int best_i = -1;
        float best_d = 1e9f;
        for (int i = 0; i < W3D_MAX_ACTIVE_DOORS; ++i) {
            if (!g_doors[i].active)
                continue;
            if (g_doors[i].sec_a != rsec && g_doors[i].sec_b != rsec)
                continue;
            float d = door_slab_dist(&g_doors[i].slab, rx, ry, rz);
            if (d < best_d) {
                best_d = d;
                best_i = i;
            }
        }
        if (best_i >= 0) {
            const DoorSlot *ds = &g_doors[best_i];
            int other = -1;
            if (ds->sec_a == cur_sec && ds->sec_b >= 0)
                other = ds->sec_b;
            else if (ds->sec_b == cur_sec && ds->sec_a >= 0)
                other = ds->sec_a;
            else
                other = (ds->sec_a == rsec) ? ds->sec_b : ds->sec_a;

            *(volatile int *)(wbase + W3D_RVA_OTHER_SEC)    = other;
            *(volatile int *)(wbase + W3D_RVA_OPEN_DOOR)    = ds->wall_idx;
            *(volatile int *)(wbase + W3D_RVA_DOOR_OPENING) = (ds->state == DOOR_STATE_OPENING) ? 1 : 0;
        }
    }

    ai_fn(obj_idx);

    *(volatile int *)(wbase + W3D_RVA_OTHER_SEC)    = saved_other;
    *(volatile int *)(wbase + W3D_RVA_OPEN_DOOR)    = saved_open;
    *(volatile int *)(wbase + W3D_RVA_DOOR_OPENING) = saved_opening;
}

/* ---------- Геометрия, анимация и переходы через портал двери ---------- */

static DoorSlot *find_door_slot(int wi)
{
    for (int i = 0; i < W3D_MAX_ACTIVE_DOORS; ++i) {
        if (g_doors[i].active && g_doors[i].wall_idx == wi)
            return &g_doors[i];
    }
    return NULL;
}

static DoorSlot *alloc_door_slot(void)
{
    for (int i = 0; i < W3D_MAX_ACTIVE_DOORS; ++i) {
        if (!g_doors[i].active)
            return &g_doors[i];
    }
    return NULL;
}

static BOOL init_door_slot(DoorSlot *s, BYTE *walls, BYTE *verts,
                           int num_walls, int num_verts, int wi)
{
    if (!s || !walls || !verts || wi < 0 || wi >= num_walls)
        return FALSE;

    const BYTE *w = walls + (size_t)wi * 0x80u;
    if (w[0x20] != 0)
        return FALSE;

    uint16_t wtype = *(const uint16_t *)(w + 0x24);
    if (wtype != 1u && wtype != 2u && wtype != 0x3Cu && wtype != 0x3Du && wtype != 0x3Eu)
        return FALSE;

    DoorSlab slab;
    if (!build_door_slab(walls, verts, num_walls, num_verts, wi, &slab))
        return FALSE;

    memset(s, 0, sizeof(*s));
    s->wall_idx = wi;
    s->wtype = wtype;
    s->sec_a = (int)(int8_t)w[0x21];
    s->sec_b = (int)(int8_t)w[0x22];
    if (s->sec_a < 0 || s->sec_a >= W3D_MAX_SEC_ID)
        s->sec_a = -1;
    if (s->sec_b < 0 || s->sec_b >= W3D_MAX_SEC_ID)
        s->sec_b = -1;
    s->slab = slab;

    if (wtype == 1u || wtype == 0x3Du) {
        if (wi + 2 >= num_walls)
            return FALSE;
        const BYTE *w1 = walls + (size_t)(wi + 1) * 0x80u;
        const BYTE *w2 = walls + (size_t)(wi + 2) * 0x80u;
        int v0 = *(const int16_t *)(w2 + 0x00);
        int v1 = *(const int16_t *)(w  + 0x00);
        int v2 = *(const int16_t *)(w2 + 0x04);
        int v3 = *(const int16_t *)(w1 + 0x04);
        int vp = *(const int16_t *)(w  + 0x04);
        if (v0 < 0 || v0 >= num_verts || v1 < 0 || v1 >= num_verts ||
            v2 < 0 || v2 >= num_verts || v3 < 0 || v3 >= num_verts ||
            vp < 0 || vp >= num_verts)
            return FALSE;

        s->max_steps = 5;
        s->num_v = 4;
        s->v_idx[0] = v0; s->v_idx[1] = v1; s->v_idx[2] = v2; s->v_idx[3] = v3;
        for (int k = 0; k < 4; ++k) {
            const float *p = (const float *)(verts + (size_t)s->v_idx[k] * 0x20u);
            s->orig_v[k][0] = p[0];
            s->orig_v[k][1] = p[1];
            s->orig_v[k][2] = p[2];
        }

        const float *pa_xy = (const float *)(verts + (size_t)v2 * 0x20u);
        const float *pa_z  = (const float *)(verts + (size_t)v1 * 0x20u);
        const float *pb_p  = (const float *)(verts + (size_t)vp * 0x20u);
        s->pa[0] = pa_xy[0]; s->pa[1] = pa_xy[1]; s->pa[2] = pa_z[2];
        s->pb[0] = pb_p[0];  s->pb[1] = pb_p[1];  s->pb[2] = pb_p[2];

        s->step_dx = (s->pb[0] - s->pa[0]) * W3D_FRAC_SINGLE;
        s->step_dy = (s->pb[1] - s->pa[1]) * W3D_FRAC_SINGLE;

        s->orig_w60[0] = *(const int32_t *)(w  + 0x60);
        s->orig_w60[1] = *(const int32_t *)(w1 + 0x60);
        s->step_w60    = (int)((float)s->orig_w60[0] * W3D_FRAC_SINGLE);

        s->orig_uv[0] = *(const float *)(w  + 0x38);
        s->orig_uv[1] = *(const float *)(w  + 0x40);
        s->orig_uv[2] = *(const float *)(w1 + 0x28);
        s->orig_uv[3] = *(const float *)(w1 + 0x30);
    } else if (wtype == 2u) {
        if (wi + 5 >= num_walls)
            return FALSE;
        const BYTE *w1 = walls + (size_t)(wi + 1) * 0x80u;
        const BYTE *w2 = walls + (size_t)(wi + 2) * 0x80u;
        const BYTE *w3 = walls + (size_t)(wi + 3) * 0x80u;
        const BYTE *w4 = walls + (size_t)(wi + 4) * 0x80u;
        const BYTE *w5 = walls + (size_t)(wi + 5) * 0x80u;
        int v[8] = {
            *(const int16_t *)(w2 + 0x00),
            *(const int16_t *)(w  + 0x00),
            *(const int16_t *)(w2 + 0x04),
            *(const int16_t *)(w1 + 0x04),
            *(const int16_t *)(w5 + 0x00),
            *(const int16_t *)(w4 + 0x00),
            *(const int16_t *)(w5 + 0x04),
            *(const int16_t *)(w3 + 0x04),
        };
        int va = *(const int16_t *)(w3 + 0x00);
        int vb = *(const int16_t *)(w  + 0x04);
        if (va < 0 || va >= num_verts || vb < 0 || vb >= num_verts)
            return FALSE;
        for (int k = 0; k < 8; ++k) {
            if (v[k] < 0 || v[k] >= num_verts)
                return FALSE;
            s->v_idx[k] = v[k];
            const float *p = (const float *)(verts + (size_t)v[k] * 0x20u);
            s->orig_v[k][0] = p[0];
            s->orig_v[k][1] = p[1];
            s->orig_v[k][2] = p[2];
        }

        s->max_steps = 5;
        s->num_v = 8;
        const float *pa_xy = (const float *)(verts + (size_t)va * 0x20u);
        const float *pa_z  = (const float *)(verts + (size_t)v[1] * 0x20u);
        const float *pb_p  = (const float *)(verts + (size_t)vb * 0x20u);
        s->pa[0] = pa_xy[0]; s->pa[1] = pa_xy[1]; s->pa[2] = pa_z[2];
        s->pb[0] = pb_p[0];  s->pb[1] = pb_p[1];  s->pb[2] = pb_p[2];

        s->step_dx = (s->pb[0] - s->pa[0]) * W3D_FRAC_DOUBLE;
        s->step_dy = (s->pb[1] - s->pa[1]) * W3D_FRAC_DOUBLE;

        s->orig_w60[0] = *(const int32_t *)(w  + 0x60);
        s->orig_w60[1] = *(const int32_t *)(w1 + 0x60);
        s->orig_w60[2] = *(const int32_t *)(w3 + 0x60);
        s->orig_w60[3] = *(const int32_t *)(w4 + 0x60);
        s->step_w60    = (int)((float)s->orig_w60[0] * W3D_FRAC_SINGLE);

        s->orig_uv[0] = *(const float *)(w  + 0x38);
        s->orig_uv[1] = *(const float *)(w  + 0x40);
        s->orig_uv[2] = *(const float *)(w1 + 0x28);
        s->orig_uv[3] = *(const float *)(w1 + 0x30);
        s->orig_uv[4] = *(const float *)(w3 + 0x28);
        s->orig_uv[5] = *(const float *)(w3 + 0x30);
        s->orig_uv[6] = *(const float *)(w4 + 0x38);
        s->orig_uv[7] = *(const float *)(w4 + 0x40);
    } else {
        /* Вертикальная подъёмная дверь 0x3C / 0x3E */
        if (wi + 1 >= num_walls)
            return FALSE;
        const BYTE *w1 = walls + (size_t)(wi + 1) * 0x80u;
        int v_top = *(const int16_t *)(w  + 0x00);
        int v0    = *(const int16_t *)(w  + 0x02);
        int v1    = *(const int16_t *)(w  + 0x04);
        int v2    = *(const int16_t *)(w1 + 0x02);
        int v3    = *(const int16_t *)(w1 + 0x04);
        if (v_top < 0 || v_top >= num_verts ||
            v0 < 0 || v0 >= num_verts || v1 < 0 || v1 >= num_verts ||
            v2 < 0 || v2 >= num_verts || v3 < 0 || v3 >= num_verts)
            return FALSE;

        s->max_steps = 10;
        s->num_v = 4;
        s->v_idx[0] = v0; s->v_idx[1] = v1; s->v_idx[2] = v2; s->v_idx[3] = v3;
        for (int k = 0; k < 4; ++k) {
            const float *p = (const float *)(verts + (size_t)s->v_idx[k] * 0x20u);
            s->orig_v[k][0] = p[0];
            s->orig_v[k][1] = p[1];
            s->orig_v[k][2] = p[2];
        }

        const float *p_top = (const float *)(verts + (size_t)v_top * 0x20u);
        const float *p_v0  = (const float *)(verts + (size_t)v0 * 0x20u);
        const float *p_v1  = (const float *)(verts + (size_t)v1 * 0x20u);
        s->pa[0] = p_v0[0]; s->pa[1] = p_v0[1]; s->pa[2] = p_top[2];
        s->pb[0] = p_v1[0]; s->pb[1] = p_v1[1]; s->pb[2] = p_v1[2];

        s->vert_height   = (int)(p_top[2] - p_v0[2]);
        s->step_dz       = (float)s->vert_height * W3D_FRAC_VERT;
        s->vert_uv_scale = *(const float *)(w + 0x34);

        s->orig_uv[0] = *(const float *)(w  + 0x2C);
        s->orig_uv[1] = *(const float *)(w  + 0x44);
        s->orig_uv[2] = *(const float *)(w1 + 0x2C);
        s->orig_uv[3] = *(const float *)(w1 + 0x44);
    }

    s->active = TRUE;
    s->state = DOOR_STATE_OPENING;
    s->step = 0;
    return TRUE;
}

static void apply_door_step(const DoorSlot *s, BYTE *walls, BYTE *verts, int step)
{
    if (!s || !walls || !verts)
        return;

    int wi = s->wall_idx;
    BYTE *w0 = walls + (size_t)wi * 0x80u;
    BYTE *w1 = walls + (size_t)(wi + 1) * 0x80u;
    BYTE open_flag = (step > 0) ? 1u : 0u;
    float fstep = (float)step;

    if (s->wtype == 1u || s->wtype == 0x3Du) {
        for (int k = 0; k < 4; ++k) {
            float *p = (float *)(verts + (size_t)s->v_idx[k] * 0x20u);
            p[0] = s->orig_v[k][0] + fstep * s->step_dx;
            p[1] = s->orig_v[k][1] + fstep * s->step_dy;
        }
        w0[0x5C] = open_flag;
        w1[0x5C] = open_flag;
        if (step == 0) {
            *(int32_t *)(w0 + 0x60) = s->orig_w60[0];
            *(int32_t *)(w1 + 0x60) = s->orig_w60[1];
            *(float *)(w0 + 0x38) = s->orig_uv[0];
            *(float *)(w0 + 0x40) = s->orig_uv[1];
            *(float *)(w1 + 0x28) = s->orig_uv[2];
            *(float *)(w1 + 0x30) = s->orig_uv[3];
        } else {
            int cur_w0 = s->orig_w60[0] - step * s->step_w60;
            int cur_w1 = s->orig_w60[1] - step * s->step_w60;
            *(int32_t *)(w0 + 0x60) = cur_w0;
            *(int32_t *)(w1 + 0x60) = cur_w1;
            float u = (s->orig_w60[0] != 0) ? ((float)cur_w0 / (float)s->orig_w60[0]) : 1.0f;
            *(float *)(w0 + 0x38) = u;
            *(float *)(w0 + 0x40) = u;
            *(float *)(w1 + 0x28) = u;
            *(float *)(w1 + 0x30) = u;
        }
    } else if (s->wtype == 2u) {
        BYTE *w3 = walls + (size_t)(wi + 3) * 0x80u;
        BYTE *w4 = walls + (size_t)(wi + 4) * 0x80u;
        for (int k = 0; k < 4; ++k) {
            float *p = (float *)(verts + (size_t)s->v_idx[k] * 0x20u);
            p[0] = s->orig_v[k][0] + fstep * s->step_dx;
            p[1] = s->orig_v[k][1] + fstep * s->step_dy;
        }
        for (int k = 4; k < 8; ++k) {
            float *p = (float *)(verts + (size_t)s->v_idx[k] * 0x20u);
            p[0] = s->orig_v[k][0] - fstep * s->step_dx;
            p[1] = s->orig_v[k][1] - fstep * s->step_dy;
        }
        w0[0x5C] = open_flag;
        w1[0x5C] = open_flag;
        w3[0x5C] = open_flag;
        w4[0x5C] = open_flag;
        if (step == 0) {
            *(int32_t *)(w0 + 0x60) = s->orig_w60[0];
            *(int32_t *)(w1 + 0x60) = s->orig_w60[1];
            *(int32_t *)(w3 + 0x60) = s->orig_w60[2];
            *(int32_t *)(w4 + 0x60) = s->orig_w60[3];
            *(float *)(w0 + 0x38) = s->orig_uv[0];
            *(float *)(w0 + 0x40) = s->orig_uv[1];
            *(float *)(w1 + 0x28) = s->orig_uv[2];
            *(float *)(w1 + 0x30) = s->orig_uv[3];
            *(float *)(w3 + 0x28) = s->orig_uv[4];
            *(float *)(w3 + 0x30) = s->orig_uv[5];
            *(float *)(w4 + 0x38) = s->orig_uv[6];
            *(float *)(w4 + 0x40) = s->orig_uv[7];
        } else {
            int c0 = s->orig_w60[0] - step * s->step_w60;
            int c1 = s->orig_w60[1] - step * s->step_w60;
            int c2 = s->orig_w60[2] - step * s->step_w60;
            int c3 = s->orig_w60[3] - step * s->step_w60;
            *(int32_t *)(w0 + 0x60) = c0;
            *(int32_t *)(w1 + 0x60) = c1;
            *(int32_t *)(w3 + 0x60) = c2;
            *(int32_t *)(w4 + 0x60) = c3;
            float r = (s->orig_w60[0] != 0) ? ((float)c0 / (float)s->orig_w60[0]) : 1.0f;
            float inv = 1.0f - r;
            *(float *)(w0 + 0x38) = r;
            *(float *)(w0 + 0x40) = r;
            *(float *)(w1 + 0x28) = inv;
            *(float *)(w1 + 0x30) = inv;
            *(float *)(w3 + 0x28) = inv;
            *(float *)(w3 + 0x30) = inv;
            *(float *)(w4 + 0x38) = r;
            *(float *)(w4 + 0x40) = r;
        }
    } else {
        /* 0x3C / 0x3E */
        for (int k = 0; k < 4; ++k) {
            float *p = (float *)(verts + (size_t)s->v_idx[k] * 0x20u);
            p[2] = s->orig_v[k][2] + fstep * s->step_dz;
        }
        w0[0x5C] = open_flag;
        w1[0x5C] = open_flag;
        if (step == 0) {
            *(float *)(w0 + 0x2C) = s->orig_uv[0];
            *(float *)(w0 + 0x44) = s->orig_uv[1];
            *(float *)(w1 + 0x2C) = s->orig_uv[2];
            *(float *)(w1 + 0x44) = s->orig_uv[3];
        } else {
            float v_uv = (s->vert_height != 0)
                       ? (((fstep * s->step_dz) / (float)s->vert_height) * s->vert_uv_scale)
                       : 0.0f;
            *(float *)(w0 + 0x2C) = v_uv;
            *(float *)(w0 + 0x44) = v_uv;
            *(float *)(w1 + 0x2C) = v_uv;
            *(float *)(w1 + 0x44) = v_uv;
        }
    }
}

static BOOL segment_crossed_door_portal(const DoorSlot *s,
                                        float x0, float y0,
                                        float x1, float y1,
                                        float z_mid)
{
    if (z_mid < s->slab.z_bot - 3000.0f || z_mid > s->slab.z_top + 3000.0f)
        return FALSE;

    float ax = s->pa[0], ay = s->pa[1];
    float bx = s->pb[0], by = s->pb[1];
    float ex = bx - ax, ey = by - ay;
    float elen2 = ex * ex + ey * ey;
    if (elen2 < 100.0f)
        return FALSE;

    float s0 = (x0 - ax) * ey - (y0 - ay) * ex;
    float s1 = (x1 - ax) * ey - (y1 - ay) * ex;
    BOOL crossed = ((s0 < 0.0f && s1 >= 0.0f) || (s0 >= 0.0f && s1 < 0.0f));
    if (!crossed)
        return FALSE;

    float denom = s0 - s1;
    float frac = (fabsf(denom) > 1e-4f) ? (s0 / denom) : 0.5f;
    float ix = x0 + frac * (x1 - x0);
    float iy = y0 + frac * (y1 - y0);
    float t = ((ix - ax) * ex + (iy - ay) * ey) / elen2;
    return (t >= -0.08f && t <= 1.08f);
}

static void move_obj_sector(uintptr_t wbase, BYTE *objs, int obj_idx, int old_sec, int new_sec)
{
    if (old_sec == new_sec || old_sec < 0 || old_sec >= W3D_MAX_SEC_ID ||
        new_sec < 0 || new_sec >= W3D_MAX_SEC_ID)
        return;

    /* Удаляем obj_idx из списка объектов old_sec */
    volatile int16_t *old_cnt_p = (volatile int16_t *)(wbase + D97_RVA_SEC_OBJ_COUNTS + (size_t)old_sec * W3D_SEC_STRIDE);
    int16_t *old_list = (int16_t *)(wbase + D97_RVA_SEC_OBJ_LISTS + (size_t)old_sec * W3D_SEC_STRIDE);
    int old_cnt = *old_cnt_p;
    if (old_cnt > 0 && old_cnt <= W3D_MAX_SEC_OBJS) {
        for (int i = 0; i < old_cnt; ++i) {
            if (old_list[i] == (int16_t)obj_idx) {
                for (int j = i; j < old_cnt - 1; ++j)
                    old_list[j] = old_list[j + 1];
                *old_cnt_p = (int16_t)(old_cnt - 1);
                break;
            }
        }
    }

    /* Записываем новый сектор и добавляем в список объектов new_sec */
    objs[(size_t)obj_idx * 0x80u + 0x29u] = (BYTE)new_sec;
    volatile int16_t *new_cnt_p = (volatile int16_t *)(wbase + D97_RVA_SEC_OBJ_COUNTS + (size_t)new_sec * W3D_SEC_STRIDE);
    int16_t *new_list = (int16_t *)(wbase + D97_RVA_SEC_OBJ_LISTS + (size_t)new_sec * W3D_SEC_STRIDE);
    int new_cnt = *new_cnt_p;
    if (new_cnt >= 0 && new_cnt < W3D_MAX_SEC_OBJS) {
        BOOL exists = FALSE;
        for (int i = 0; i < new_cnt; ++i) {
            if (new_list[i] == (int16_t)obj_idx) {
                exists = TRUE;
                break;
            }
        }
        if (!exists) {
            new_list[new_cnt] = (int16_t)obj_idx;
            *new_cnt_p = (int16_t)(new_cnt + 1);
        }
    }
}

static BOOL is_robot_near_door(uintptr_t wbase, const DoorSlot *s)
{
    const BYTE *objs = *(const BYTE *const volatile *)(wbase + D97_RVA_OBJS_PTR);
    int num_objs = *(const volatile int *)(wbase + D97_RVA_NUM_OBJS);
    if (!objs || num_objs <= 0 || num_objs > 2048 ||
        !is_readable_ptr(objs, (size_t)num_objs * 0x80u))
        return FALSE;

    int cur_zone = *(const volatile int *)(wbase + D97_RVA_ZONE_ID);
    for (int i = 0; i < num_objs; ++i) {
        const BYTE *o = objs + (size_t)i * 0x80u;
        if (o[0x57] != 1u || o[0x61] != 0u)
            continue;
        if ((int)(uint8_t)o[0x28] != cur_zone)
            continue;
        int otype = *(const int32_t *)(o + 0x64);
        if (otype < 0x65 || otype > 0x6E)
            continue;
        int rsec = (int)(uint8_t)o[0x29];
        if (rsec != s->sec_a && rsec != s->sec_b)
            continue;

        float rx = *(const float *)(o + 0x00);
        float ry = *(const float *)(o + 0x04);
        float rh = (float)(*(const uint16_t *)(o + 0x1A));
        float rz = *(const float *)(o + 0x14) - 0.5f * rh;
        if (rz < s->slab.z_bot - 4000.0f || rz > s->slab.z_top + 4000.0f)
            continue;

        if (door_slab_dist(&s->slab, rx, ry, rz) < W3D_ROBOT_DOOR_HOLD_DIST)
            return TRUE;
    }
    return FALSE;
}

static BOOL is_mission2_trap_door(uintptr_t wbase, int cur_sec, int sec_a, int sec_b)
{
    if (cur_sec != 0)
        return FALSE;
    if (*(const volatile int *)(wbase + D97_RVA_ZONE_ID) != 1)
        return FALSE;
    int other = (sec_a == cur_sec) ? sec_b : sec_a;
    if (other != 1)
        return FALSE;
    const BYTE *mptr = *(const BYTE *const volatile *)(wbase + D97_RVA_MISSION_PTR);
    if (!mptr || !is_readable_ptr(mptr + 0x2758u, 4))
        return FALSE;
    return (*(const int32_t *)(mptr + 0x2758u) == 2);
}

static void open_or_reopen_vertical_door(uintptr_t wbase, BYTE *walls, BYTE *verts,
                                         int num_walls, int num_verts,
                                         int wi, BOOL by_robot)
{
    DoorSlot *s = find_door_slot(wi);
    if (s) {
        if (s->state == DOOR_STATE_CLOSING) {
            s->state = DOOR_STATE_OPENING;
            s->played_open_snd = FALSE;
        }
        if (by_robot) {
            s->opened_by_robot = TRUE;
            if (s->open_hold_ticks < W3D_ROBOT_DOOR_HOLD_TICKS)
                s->open_hold_ticks = W3D_ROBOT_DOOR_HOLD_TICKS;
        } else {
            s->opened_by_player = TRUE;
        }
        return;
    }

    s = alloc_door_slot();
    if (!s)
        return;

    if (!init_door_slot(s, walls, verts, num_walls, num_verts, wi))
        return;

    s->opened_by_robot = by_robot;
    s->opened_by_player = !by_robot;
    s->open_hold_ticks = by_robot ? W3D_ROBOT_DOOR_HOLD_TICKS : 0;

    /* Отмечаем соседний сектор посещённым для миникарты, как в оригинале 1001AEA2 */
    int cur_sec = *(const volatile int *)(wbase + W3D_RVA_CUR_SEC);
    int neighbor = (s->sec_a == cur_sec) ? s->sec_b : s->sec_a;
    if (neighbor >= 0 && neighbor < W3D_MAX_SEC_ID) {
        *(volatile BYTE *)(wbase + D97_RVA_SEC_VISITED + (size_t)neighbor * W3D_SEC_STRIDE) = 1u;
    }
}

static void rebuild_active_sec_mask(uintptr_t wbase, int cur_sec, float px, float py, float pz,
                                    BOOL horiz_active)
{
    uint64_t mask = 0;
    if (cur_sec >= 0 && cur_sec < W3D_MAX_SEC_ID)
        mask |= (1ULL << (unsigned)cur_sec);

    int nearest_other = -1;
    float nearest_d = 1e9f;

    for (int i = 0; i < W3D_MAX_ACTIVE_DOORS; ++i) {
        if (!g_doors[i].active)
            continue;
        if (g_doors[i].sec_a >= 0 && g_doors[i].sec_a < W3D_MAX_SEC_ID)
            mask |= (1ULL << (unsigned)g_doors[i].sec_a);
        if (g_doors[i].sec_b >= 0 && g_doors[i].sec_b < W3D_MAX_SEC_ID)
            mask |= (1ULL << (unsigned)g_doors[i].sec_b);

        int nb = (g_doors[i].sec_a == cur_sec) ? g_doors[i].sec_b :
                 (g_doors[i].sec_b == cur_sec) ? g_doors[i].sec_a : g_doors[i].sec_b;
        if (nb >= 0 && nb != cur_sec) {
            float d = door_slab_dist(&g_doors[i].slab, px, py, pz);
            if (d < nearest_d) {
                nearest_d = d;
                nearest_other = nb;
            }
        }
    }

    if (horiz_active) {
        int h_other = *(const volatile int *)(wbase + W3D_RVA_OTHER_SEC);
        if (h_other >= 0 && h_other < W3D_MAX_SEC_ID)
            mask |= (1ULL << (unsigned)h_other);
    } else {
        *(volatile int *)(wbase + W3D_RVA_OTHER_SEC) = nearest_other;
    }

    g_active_sec_mask = mask;
}

static void __cdecl walk3d_multi_door_tick(void)
{
    uintptr_t wbase = g_wbase;
    if (!wbase)
        return;

    BYTE *walls = *(BYTE *const volatile *)(wbase + W3D_RVA_WALLS_PTR);
    BYTE *verts = *(BYTE *const volatile *)(wbase + W3D_RVA_VERTS_PTR);
    int num_walls = *(const volatile int *)(wbase + W3D_RVA_NUM_WALLS);
    int num_verts = *(const volatile int *)(wbase + W3D_RVA_NUM_VERTS);
    uint32_t tick = *(const volatile uint32_t *)(wbase + D97_RVA_TICK_COUNT);

    if (walls != g_lvl_walls || verts != g_lvl_verts ||
        num_walls != g_lvl_num_walls || num_verts != g_lvl_num_verts ||
        tick < g_lvl_last_tick) {
        reset_multi_door_state();
        g_lvl_walls = walls;
        g_lvl_verts = verts;
        g_lvl_num_walls = num_walls;
        g_lvl_num_verts = num_verts;
    }
    g_lvl_last_tick = tick;

    if (num_walls <= 0 || num_verts <= 0 ||
        !is_readable_ptr(walls, (size_t)num_walls * 0x80u) ||
        !is_readable_ptr(verts, (size_t)num_verts * 0x20u)) {
        return;
    }

    const volatile float *ppos = (const volatile float *)(wbase + W3D_RVA_PLAYER_POS);
    float px = ppos[0];
    float py = ppos[1];
    float pz = ppos[2];

    if (g_have_prev_pos) {
        float dx = px - g_prev_px;
        float dy = py - g_prev_py;
        if (dx * dx + dy * dy <= W3D_DOOR_MAX_STEP_SPEED * W3D_DOOR_MAX_STEP_SPEED) {
            g_vel_x = dx;
            g_vel_y = dy;
        } else {
            g_vel_x = 0.0f;
            g_vel_y = 0.0f;
        }
    } else {
        g_vel_x = 0.0f;
        g_vel_y = 0.0f;
    }

    int cur_sec = *(volatile int *)(wbase + W3D_RVA_CUR_SEC);

    /* 1. Мгновенный переход игрока между секторами при пересечении портала любой открытой двери */
    if (g_have_prev_pos &&
        dist2_xy(px, py, g_prev_px, g_prev_py) <= W3D_DOOR_MAX_STEP_SPEED * W3D_DOOR_MAX_STEP_SPEED) {
        for (int i = 0; i < W3D_MAX_ACTIVE_DOORS; ++i) {
            DoorSlot *s = &g_doors[i];
            if (!s->active || s->sec_a == s->sec_b)
                continue;
            if (cur_sec != s->sec_a && cur_sec != s->sec_b)
                continue;
            float z_mid = 0.5f * (pz + g_prev_pz) - 0.5f * (float)(*(const volatile int *)(wbase + W3D_RVA_PLAYER_HEIGHT));
            if (segment_crossed_door_portal(s, g_prev_px, g_prev_py, px, py, z_mid)) {
                int new_sec = (cur_sec == s->sec_a) ? s->sec_b : s->sec_a;
                if (new_sec >= 0 && new_sec < W3D_MAX_SEC_ID) {
                    cur_sec = new_sec;
                    *(volatile int *)(wbase + W3D_RVA_CUR_SEC) = cur_sec;
                    if (g_lay->rva_ambush_timer)
                        *(volatile int *)(wbase + g_lay->rva_ambush_timer) = 0;
                    *(volatile BYTE *)(wbase + D97_RVA_SEC_VISITED + (size_t)cur_sec * W3D_SEC_STRIDE) = 1u;
                    BYTE room_id = *(const volatile BYTE *)(wbase + D97_RVA_SEC_ROOM_TYPE + (size_t)cur_sec * W3D_SEC_STRIDE);
                    *(volatile int *)(wbase + D97_RVA_ROOM_BANNER_ID) = (int)room_id;
                    ((FnUpdateBanner)(wbase + D97_RVA_FN_UPDATE_BANNER))();
                    break;
                }
            }
        }
    }

    /* 2. Переходы роботов через порталы всех открытых дверей */
    BYTE *objs = *(BYTE *const volatile *)(wbase + D97_RVA_OBJS_PTR);
    int num_objs = *(const volatile int *)(wbase + D97_RVA_NUM_OBJS);
    if (objs && num_objs > 0 && num_objs <= W3D_MAX_TRACKED_OBJS &&
        is_readable_ptr(objs, (size_t)num_objs * 0x80u)) {
        for (int r = 0; r < num_objs; ++r) {
            BYTE *o = objs + (size_t)r * 0x80u;
            if (o[0x57] != 1u) {
                g_prev_obj_valid[r] = FALSE;
                continue;
            }
            float rx = *(const float *)(o + 0x00);
            float ry = *(const float *)(o + 0x04);
            float rh = (float)(*(const uint16_t *)(o + 0x1A));
            float rz = *(const float *)(o + 0x14) - 0.5f * rh;

            if (g_prev_obj_valid[r] && dist2_xy(rx, ry, g_prev_obj_x[r], g_prev_obj_y[r]) <= 6000.0f * 6000.0f) {
                int rsec = (int)(uint8_t)o[0x29];
                for (int i = 0; i < W3D_MAX_ACTIVE_DOORS; ++i) {
                    DoorSlot *s = &g_doors[i];
                    if (!s->active || s->sec_a == s->sec_b)
                        continue;
                    if (rsec != s->sec_a && rsec != s->sec_b)
                        continue;
                    if (segment_crossed_door_portal(s, g_prev_obj_x[r], g_prev_obj_y[r], rx, ry, rz)) {
                        int dst = (rsec == s->sec_a) ? s->sec_b : s->sec_a;
                        if (dst >= 0 && dst < W3D_MAX_SEC_ID) {
                            move_obj_sector(wbase, objs, r, rsec, dst);
                            break;
                        }
                    }
                }
            }
            g_prev_obj_x[r] = rx;
            g_prev_obj_y[r] = ry;
            g_prev_obj_valid[r] = TRUE;
        }
    }

    g_prev_px = px;
    g_prev_py = py;
    g_prev_pz = pz;
    g_have_prev_pos = TRUE;

    /* Проверяем, занят ли ванильный слот горизонтальным люком (wall[+0x20] != 0) или скриптовой дверью миссии 2 */
    int v_open_d = *(const volatile int *)(wbase + W3D_RVA_OPEN_DOOR);
    BOOL vanilla_busy = (v_open_d >= 0 ||
                         *(const volatile int *)(wbase + W3D_RVA_DOOR_OPENING) != 0 ||
                         *(const volatile int *)(wbase + W3D_RVA_DOOR_CLOSING) != 0 ||
                         *(const volatile int *)(wbase + W3D_RVA_DOOR_OPEN_DONE) != -1);

    /* 3. Перехватываем принудительное открытие двери роботом (FORCED_DOOR) в отдельный слот */
    int forced = *(volatile int *)(wbase + W3D_RVA_FORCED_DOOR);
    if (forced >= 0 && forced < num_walls) {
        const BYTE *fw = walls + (size_t)forced * 0x80u;
        if (fw[0x20] == 0) {
            *(volatile int *)(wbase + W3D_RVA_FORCED_DOOR) = -1;
            if (g_lay->rva_ambush_timer)
                *(volatile int *)(wbase + g_lay->rva_ambush_timer) = 0;
            open_or_reopen_vertical_door(wbase, walls, verts, num_walls, num_verts, forced, TRUE);
        }
    }

    /* 4. Сканируем все разблокированные вертикальные двери во всех активных секторах для игрока */
    int in_term = *(const volatile int *)(wbase + W3D_RVA_IN_TERMINAL);
    int foot_z = *(const volatile int *)(wbase + W3D_RVA_PLAYER_FOOT_Z);
    float head_z = *(const volatile float *)(wbase + W3D_RVA_PLAYER_HEAD_Z);
    int player_height = *(const volatile int *)(wbase + W3D_RVA_PLAYER_HEIGHT);
    float min_top_rel = (float)(player_height / 3);

    /* Сохраняем горизонтальную дверь (люк), если ванильный проход видимости выбрал именно её */
    int orig_best_w = *(const volatile int *)(wbase + W3D_RVA_BEST_DOOR_WALL);
    BOOL keep_vanilla_best = FALSE;
    if (orig_best_w >= 0 && orig_best_w < num_walls) {
        const BYTE *ow = walls + (size_t)orig_best_w * 0x80u;
        uint16_t otype = *(const uint16_t *)(ow + 0x24);
        if (ow[0x20] != 0 && is_door_unlocked(wbase, otype))
            keep_vanilla_best = TRUE;
    }

    uint64_t scan_mask = g_active_sec_mask;
    if (cur_sec >= 0 && cur_sec < W3D_MAX_SEC_ID)
        scan_mask |= (1ULL << (unsigned)cur_sec);

    int script_trap_w = -1;
    float script_trap_d = 1000000.0f;

    if (in_term == 0) {
        for (int sec = 0; sec < W3D_MAX_SEC_ID; ++sec) {
            if (!(scan_mask & (1ULL << (unsigned)sec)))
                continue;
            int cnt = *(const volatile int16_t *)(wbase + W3D_RVA_SEC_WALL_COUNTS + (size_t)sec * W3D_SEC_STRIDE);
            if (cnt <= 0 || cnt > W3D_MAX_SEC_WALLS)
                continue;
            const int16_t *wlist = (const int16_t *)(wbase + W3D_RVA_SEC_WALL_LISTS + (size_t)sec * W3D_SEC_STRIDE);
            for (int k = 0; k < cnt; ++k) {
                int wi = wlist[k];
                if (wi < 0 || wi >= num_walls)
                    continue;
                const BYTE *w = walls + (size_t)wi * 0x80u;
                if (w[0x20] != 0)
                    continue;
                uint16_t wtype = *(const uint16_t *)(w + 0x24);
                if (!is_door_unlocked(wbase, wtype))
                    continue;

                /* Если дверь уже в нашем слоте, используем её сохранённый проём (вершины могли сдвинуться) */
                DoorSlot *existing = find_door_slot(wi);
                DoorSlab slab;
                if (existing) {
                    slab = existing->slab;
                } else {
                    if (!build_door_slab(walls, verts, num_walls, num_verts, wi, &slab))
                        continue;
                }

                if (!((slab.z_top - (float)foot_z) > min_top_rel && slab.z_bot <= head_z))
                    continue;

                float raw_d = 0.0f;
                float eff_d = door_slab_effective_dist(&slab, wtype, px, py, pz,
                                                       g_vel_x, g_vel_y, &raw_d);
                if (eff_d < W3D_DOOR_OPEN_STATIC_DIST) {
                    int sa = (int)(int8_t)w[0x21];
                    int sb = (int)(int8_t)w[0x22];
                    if (!existing && is_mission2_trap_door(wbase, cur_sec, sa, sb) && !vanilla_busy) {
                        if (raw_d < script_trap_d) {
                            script_trap_d = raw_d;
                            script_trap_w = wi;
                        }
                    } else {
                        open_or_reopen_vertical_door(wbase, walls, verts, num_walls, num_verts, wi, FALSE);
                    }
                }
            }
        }
    }

    /* 5. Обновляем анимацию и закрытие каждого активного слота двери независимо */
    FnAlertSec    fn_alert = (FnAlertSec)(wbase + D97_RVA_FN_ALERT_SEC);
    FnPlaySound3d fn_sound = (FnPlaySound3d)(wbase + D97_RVA_FN_PLAY_SOUND3D);
    int snd_open  = *(const volatile int *)(wbase + D97_RVA_SND_DOOR_OPEN);
    int snd_close = *(const volatile int *)(wbase + D97_RVA_SND_DOOR_CLOSE);

    for (int i = 0; i < W3D_MAX_ACTIVE_DOORS; ++i) {
        DoorSlot *s = &g_doors[i];
        if (!s->active)
            continue;

        if (s->open_hold_ticks > 0)
            s->open_hold_ticks--;

        float raw_d = 0.0f;
        float eff_d = door_slab_effective_dist(&s->slab, s->wtype, px, py, pz,
                                               g_vel_x, g_vel_y, &raw_d);
        float close_dist = W3D_DOOR_OPEN_STATIC_DIST;
        if (s->opened_by_player) {
            close_dist = (s->wtype == 0x3Cu || s->wtype == 0x3Eu)
                       ? W3D_DOOR_CLOSE_VERT_DIST
                       : W3D_DOOR_CLOSE_HORIZ_DIST;
        }
        BOOL player_wants_open = (raw_d <= close_dist || eff_d < W3D_DOOR_OPEN_STATIC_DIST);
        BOOL robot_near = is_robot_near_door(wbase, s);

        if (s->state == DOOR_STATE_OPENING) {
            if (s->step == 0) {
                if (!s->alerted_sec) {
                    int nb = (s->sec_a == cur_sec) ? s->sec_b : s->sec_a;
                    if (nb >= 0 && nb < W3D_MAX_SEC_ID)
                        fn_alert(nb);
                    s->alerted_sec = TRUE;
                }
                if (!s->played_open_snd) {
                    float sx = 0.5f * (s->pa[0] + s->pb[0]);
                    float sy = 0.5f * (s->pa[1] + s->pb[1]);
                    float sz = 0.5f * (s->slab.z_bot + s->slab.z_top);
                    fn_sound(snd_open, sx, sy, sz);
                    s->played_open_snd = TRUE;
                }
            }
            s->step++;
            if (s->step >= s->max_steps) {
                s->step = s->max_steps;
                s->state = DOOR_STATE_OPEN;
            }
            apply_door_step(s, walls, verts, s->step);
        } else if (s->state == DOOR_STATE_OPEN) {
            if (!player_wants_open && !robot_near && s->open_hold_ticks <= 0) {
                s->state = DOOR_STATE_CLOSING;
                s->played_close_snd = FALSE;
            }
        } else if (s->state == DOOR_STATE_CLOSING) {
            if (eff_d < W3D_DOOR_OPEN_STATIC_DIST || robot_near || s->open_hold_ticks > 0) {
                if (eff_d < W3D_DOOR_OPEN_STATIC_DIST)
                    s->opened_by_player = TRUE;
                s->state = DOOR_STATE_OPENING;
                s->played_open_snd = FALSE;
                s->step++;
                if (s->step >= s->max_steps) {
                    s->step = s->max_steps;
                    s->state = DOOR_STATE_OPEN;
                }
                apply_door_step(s, walls, verts, s->step);
            } else {
                if (!s->played_close_snd) {
                    float sx = 0.5f * (s->pa[0] + s->pb[0]);
                    float sy = 0.5f * (s->pa[1] + s->pb[1]);
                    float sz = 0.5f * (s->slab.z_bot + s->slab.z_top);
                    fn_sound(snd_close, sx, sy, sz);
                    s->played_close_snd = TRUE;
                }
                s->step--;
                if (s->step <= 0) {
                    s->step = 0;
                    apply_door_step(s, walls, verts, 0);
                    s->active = FALSE;
                    if (g_lay->rva_ambush_timer)
                        *(volatile int *)(wbase + g_lay->rva_ambush_timer) = 0;
                } else {
                    apply_door_step(s, walls, verts, s->step);
                }
            }
        }
    }

    /* 6. Держим ванильный однодверный слот свободным (если нет люка или скриптовой ловушки миссии 2) */
    if (!vanilla_busy) {
        if (script_trap_w >= 0) {
            *(volatile int *)(wbase + W3D_RVA_BEST_DOOR_WALL) = script_trap_w;
            *(volatile float *)(wbase + W3D_RVA_BEST_DOOR_DIST) = script_trap_d;
        } else if (!keep_vanilla_best) {
            *(volatile int *)(wbase + W3D_RVA_BEST_DOOR_WALL) = -1;
            *(volatile float *)(wbase + W3D_RVA_BEST_DOOR_DIST) = 1000000.0f;
        }
        /* Чтобы ИИ роботов (10011430) мог всегда вызывать FORCED_DOOR независимо от открытых дверей игрока */
        *(volatile int *)(wbase + D97_RVA_ROBOT_DOOR_READY) = 10000;
    }

    rebuild_active_sec_mask(wbase, cur_sec, px, py, pz, vanilla_busy);
}

/* ---------- Базовый (fallback) режим для Nov97 / Jul97 ---------- */

static void cache_slab_if_valid(const BYTE *walls, const BYTE *verts,
                                int num_walls, int num_verts, int door_idx)
{
    DoorSlab slab;
    if (build_door_slab(walls, verts, num_walls, num_verts, door_idx, &slab)) {
        g_cached_slab = slab;
        g_cached_door = door_idx;
        g_cached_walls = walls;
        g_cached_num_walls = num_walls;
        g_cached_valid = TRUE;
    }
}

static void __cdecl walk3d_door_select_fallback(void)
{
    uintptr_t wbase = g_wbase;
    if (!wbase)
        return;

    const BYTE *walls = *(const BYTE *const volatile *)(wbase + W3D_RVA_WALLS_PTR);
    const BYTE *verts = *(const BYTE *const volatile *)(wbase + W3D_RVA_VERTS_PTR);
    int num_walls = *(const volatile int *)(wbase + W3D_RVA_NUM_WALLS);
    int num_verts = *(const volatile int *)(wbase + W3D_RVA_NUM_VERTS);

    int forced = *(const volatile int *)(wbase + W3D_RVA_FORCED_DOOR);
    if (forced >= 0) {
        if (num_walls > 0 && num_verts > 0 &&
            is_readable_ptr(walls, (size_t)num_walls * 0x80u) &&
            is_readable_ptr(verts, (size_t)num_verts * 0x20u)) {
            cache_slab_if_valid(walls, verts, num_walls, num_verts, forced);
        }
        return;
    }

    if (*(const volatile int *)(wbase + W3D_RVA_IN_TERMINAL) != 0 ||
        *(const volatile int *)(wbase + W3D_RVA_DOOR_CLOSING) != 0 ||
        *(const volatile int *)(wbase + W3D_RVA_DOOR_OPENING) != 0 ||
        *(const volatile int *)(wbase + W3D_RVA_DOOR_OPEN_DONE) != -1) {
        return;
    }

    if (num_walls <= 0 || num_verts <= 0 ||
        !is_readable_ptr(walls, (size_t)num_walls * 0x80u) ||
        !is_readable_ptr(verts, (size_t)num_verts * 0x20u)) {
        return;
    }

    int orig_best_w = *(const volatile int *)(wbase + W3D_RVA_BEST_DOOR_WALL);
    float orig_best_d = *(const volatile float *)(wbase + W3D_RVA_BEST_DOOR_DIST);

    int best_w = -1;
    float best_d = 1000000.0f;
    if (orig_best_w >= 0 && orig_best_w < num_walls) {
        const BYTE *ow = walls + (size_t)orig_best_w * 0x80u;
        uint16_t otype = *(const uint16_t *)(ow + 0x24);
        if (ow[0x20] != 0 && is_door_unlocked(wbase, otype)) {
            best_w = orig_best_w;
            best_d = orig_best_d;
        }
    }

    const volatile float *ppos = (const volatile float *)(wbase + W3D_RVA_PLAYER_POS);
    float px = ppos[0], py = ppos[1], pz = ppos[2];
    int foot_z = *(const volatile int *)(wbase + W3D_RVA_PLAYER_FOOT_Z);
    float head_z = *(const volatile float *)(wbase + W3D_RVA_PLAYER_HEAD_Z);
    int player_height = *(const volatile int *)(wbase + W3D_RVA_PLAYER_HEIGHT);
    float min_top_rel = (float)(player_height / 3);

    int secs[2];
    secs[0] = *(const volatile int *)(wbase + W3D_RVA_CUR_SEC);
    secs[1] = *(const volatile int *)(wbase + W3D_RVA_OTHER_SEC);

    DoorSlab best_slab;
    BOOL best_has_slab = FALSE;
    memset(&best_slab, 0, sizeof(best_slab));

    for (int s_idx = 0; s_idx < 2; ++s_idx) {
        int sec = secs[s_idx];
        if (sec < 0 || sec >= W3D_MAX_SEC_ID)
            continue;
        if (s_idx == 1 && sec == secs[0])
            continue;
        int cnt = *(const volatile int16_t *)(wbase + W3D_RVA_SEC_WALL_COUNTS + (size_t)sec * W3D_SEC_STRIDE);
        if (cnt <= 0 || cnt > W3D_MAX_SEC_WALLS)
            continue;
        const int16_t *wlist = (const int16_t *)(wbase + W3D_RVA_SEC_WALL_LISTS + (size_t)sec * W3D_SEC_STRIDE);
        for (int k = 0; k < cnt; ++k) {
            int wi = wlist[k];
            if (wi < 0 || wi >= num_walls)
                continue;
            const BYTE *w = walls + (size_t)wi * 0x80u;
            uint16_t wtype = *(const uint16_t *)(w + 0x24);
            if (!is_door_unlocked(wbase, wtype))
                continue;
            DoorSlab slab;
            if (!build_door_slab(walls, verts, num_walls, num_verts, wi, &slab))
                continue;
            if (!((slab.z_top - (float)foot_z) > min_top_rel && slab.z_bot <= head_z))
                continue;
            float d = door_slab_dist(&slab, px, py, pz);
            if (d < best_d) {
                best_d = d;
                best_w = wi;
                best_slab = slab;
                best_has_slab = TRUE;
            }
        }
    }

    *(volatile int *)(wbase + W3D_RVA_BEST_DOOR_WALL) = best_w;
    *(volatile float *)(wbase + W3D_RVA_BEST_DOOR_DIST) = best_d;

    if (best_has_slab && best_w >= 0 && best_w < num_walls) {
        BYTE *bw = (BYTE *)(walls + (size_t)best_w * 0x80u);
        *(volatile float *)(bw + 0x58) = best_d;
        g_cached_slab = best_slab;
        g_cached_door = best_w;
        g_cached_walls = walls;
        g_cached_num_walls = num_walls;
        g_cached_valid = TRUE;
    }
}

static void __cdecl walk3d_door_select_entry(void)
{
    if (g_multi_mode)
        walk3d_multi_door_tick();
    else
        walk3d_door_select_fallback();
}

static float __cdecl hook_open_door_dist(const float *door_center, const float *player_pos)
{
    uintptr_t wbase = g_wbase;
    if (wbase && player_pos) {
        int open_d = *(const volatile int *)(wbase + W3D_RVA_OPEN_DOOR);
        const BYTE *walls = *(const BYTE *const volatile *)(wbase + W3D_RVA_WALLS_PTR);
        int num_walls = *(const volatile int *)(wbase + W3D_RVA_NUM_WALLS);

        if (g_cached_valid && g_cached_door == open_d &&
            g_cached_walls == walls && g_cached_num_walls == num_walls) {
            return door_slab_dist(&g_cached_slab, player_pos[0], player_pos[1], player_pos[2]);
        }

        const volatile float *pa = (const volatile float *)(wbase + W3D_RVA_PORTAL_A);
        const volatile float *pb = (const volatile float *)(wbase + W3D_RVA_PORTAL_B);
        float ax = pa[0], ay = pa[1], az = pa[2];
        float bx = pb[0], by = pb[1], bz = pb[2];
        float ex = bx - ax, ey = by - ay;
        float len = sqrtf(ex * ex + ey * ey);
        BOOL portal_matches_center = TRUE;
        if (door_center) {
            float mx = 0.5f * (ax + bx), my = 0.5f * (ay + by);
            portal_matches_center = (dist2_xy(mx, my, door_center[0], door_center[1]) <= 30000.0f * 30000.0f);
        }
        if (len >= 100.0f && len <= 100000.0f && portal_matches_center) {
            float ux = ex / len, uy = ey / len;
            float nx = -uy, ny = ux;
            float dx = player_pos[0] - ax, dy = player_pos[1] - ay;
            float along = dx * ux + dy * uy;
            float perp = fabsf(dx * nx + dy * ny) - 1120.0f;
            if (perp < 0.0f) perp = 0.0f;
            float ds = (along < 0.0f) ? -along : ((along > len) ? (along - len) : 0.0f);
            float zmin = (az < bz) ? az : bz;
            float zmax = (az > bz) ? az : bz;
            float dz = (player_pos[2] < zmin) ? (zmin - player_pos[2]) :
                       ((player_pos[2] > zmax) ? (player_pos[2] - zmax) : 0.0f);
            return sqrtf(ds * ds + perp * perp + dz * dz);
        }
    }
    return real_dist3d ? real_dist3d(door_center, player_pos) : 0.0f;
}

/* ---------- Naked-переходники (x86) ---------- */

static __declspec(naked) void bridge_door_select(void)
{
    __asm {
        pushad
        pushfd
        call walk3d_door_select_entry
        popfd
        popad
        mov esi, dword ptr [g_best_door_wall_addr]
        mov esi, dword ptr [esi]
        jmp dword ptr [g_door_select_cont_addr]
    }
}

/* 1000EACE: eax = proj.sec; keep -> 1000EAE4, skip -> 1000ED42 */
static __declspec(naked) void bridge_proj_sec(void)
{
    __asm {
        push ecx
        push edx
        push eax
        call is_sec_active
        add esp, 4
        test eax, eax
        pop edx
        pop ecx
        jnz proj_keep
        jmp dword ptr [g_addr_proj_skip]
    proj_keep:
        jmp dword ptr [g_addr_proj_keep]
    }
}

/* 10011D2A: edi = robot.sec; ok -> 10011D3A, skip -> 10011D51 */
static __declspec(naked) void bridge_robot_wake1(void)
{
    __asm {
        push eax
        push ecx
        push edx
        push edi
        call is_sec_active
        add esp, 4
        test eax, eax
        pop edx
        pop ecx
        pop eax
        jnz rw1_ok
        jmp dword ptr [g_addr_rwake1_skip]
    rw1_ok:
        jmp dword ptr [g_addr_rwake1_ok]
    }
}

/* 10011D64: edi = robot.sec; ok -> 10011D74, skip -> 10011D84 */
static __declspec(naked) void bridge_robot_wake2(void)
{
    __asm {
        push eax
        push ecx
        push edx
        push edi
        call is_sec_active
        add esp, 4
        test eax, eax
        pop edx
        pop ecx
        pop eax
        jnz rw2_ok
        jmp dword ptr [g_addr_rwake2_skip]
    rw2_ok:
        jmp dword ptr [g_addr_rwake2_ok]
    }
}

/* 10011F2D (Dec97) / 1001264D (Nov97): eax = ai_fn, [esp+14h] = obj_idx; cont -> +10h */
static __declspec(naked) void bridge_robot_ai_call(void)
{
    __asm {
        mov ecx, dword ptr [esp + 14h]
        push ecx
        push eax
        call call_robot_ai_with_door_ctx
        add esp, 8
        mov ecx, dword ptr [g_addr_objs_ptr_var]
        mov ecx, dword ptr [ecx]
        jmp dword ptr [g_addr_rai_cont]
    }
}

/* 10011DCA (Jul97): eax = ai_fn, ebx = obj_idx; cont -> 10011E1C (after add esp, 4) */
static __declspec(naked) void bridge_robot_ai_call_j97(void)
{
    __asm {
        push ebx
        push eax
        call call_robot_ai_with_door_ctx
        add esp, 8
        mov ecx, dword ptr [g_addr_objs_ptr_var]
        mov ecx, dword ptr [ecx]
        jmp dword ptr [g_addr_rai_cont]
    }
}

/* 1001A96A: edx = finished_sec, [esp+28h] = cur_loop_sec; next -> 1001B288 (edx=next), done -> 1001A983 */
static __declspec(naked) void bridge_vis_next_sec(void)
{
    __asm {
        push ecx
        push edx
        call next_active_sec
        add esp, 4
        pop ecx
        cmp eax, 0FFFFFFFFh
        je vis_done
        mov edx, eax
        mov dword ptr [esp + 28h], edx
        jmp dword ptr [g_addr_vis_loop]
    vis_done:
        jmp dword ptr [g_addr_vis_done]
    }
}

/* 1001BCB1 (Dec97): ecx = walls_ptr, esi = wall_off; sets edx=sec1, edi=sec2 */
static __declspec(naked) void bridge_render_wall_sec(void)
{
    __asm {
        movsx edx, byte ptr [ecx + esi + 21h]
        movsx edi, byte ptr [ecx + esi + 22h]
        push eax
        push ecx
        push edx
        push edi
        push edx
        call is_sec_pair_active
        add esp, 8
        test eax, eax
        pop edx
        pop ecx
        pop eax
        jnz rw_draw
        jmp dword ptr [g_addr_rwall_skip]
    rw_draw:
        jmp dword ptr [g_addr_rwall_draw]
    }
}

/* 1001C410 (Nov97) / 1001C01D (Jul97): ecx = walls_ptr, edi = wall_off; sets eax=sec1, edx=sec2 */
static __declspec(naked) void bridge_render_wall_sec_n97_j97(void)
{
    __asm {
        movsx eax, byte ptr [ecx + edi + 21h]
        movsx edx, byte ptr [ecx + edi + 22h]
        push ecx
        push edx
        push eax
        push edx
        push eax
        call is_sec_pair_active
        add esp, 8
        test eax, eax
        pop eax
        pop edx
        pop ecx
        jnz rw_nj_draw
        jmp dword ptr [g_addr_rwall_skip]
    rw_nj_draw:
        jmp dword ptr [g_addr_rwall_draw]
    }
}

/* 1001BDB4 (Dec97): ebp = floors_ptr, esi = floor_off; sets edx=sec1, ebx=sec2 */
static __declspec(naked) void bridge_render_floor_sec(void)
{
    __asm {
        movsx edx, byte ptr [ebp + esi + 5Ch]
        movsx ebx, byte ptr [ebp + esi + 5Dh]
        push eax
        push ecx
        push edx
        push ebx
        push edx
        call is_sec_pair_active
        add esp, 8
        test eax, eax
        pop edx
        pop ecx
        pop eax
        jnz rf_draw
        jmp dword ptr [g_addr_rfloor_skip]
    rf_draw:
        jmp dword ptr [g_addr_rfloor_draw]
    }
}

/* 1001C51E (Nov97): ebp = floors_ptr, edi = floor_off; sets eax=sec1, ebx=sec2 */
static __declspec(naked) void bridge_render_floor_sec_n97(void)
{
    __asm {
        movsx eax, byte ptr [ebp + edi + 5Ch]
        movsx ebx, byte ptr [ebp + edi + 5Dh]
        push ecx
        push edx
        push eax
        push ebx
        push eax
        call is_sec_pair_active
        add esp, 8
        test eax, eax
        pop eax
        pop edx
        pop ecx
        jnz rf_n_draw
        jmp dword ptr [g_addr_rfloor_skip]
    rf_n_draw:
        jmp dword ptr [g_addr_rfloor_draw]
    }
}

/* 1001C104 (Jul97): edx = floors_ptr, edi = floor_off; sets eax=sec1, edx=sec2 */
static __declspec(naked) void bridge_render_floor_sec_j97(void)
{
    __asm {
        movsx eax, byte ptr [edx + edi + 5Ch]
        movsx edx, byte ptr [edx + edi + 5Dh]
        push ecx
        push edx
        push eax
        push edx
        push eax
        call is_sec_pair_active
        add esp, 8
        test eax, eax
        pop eax
        pop edx
        pop ecx
        jnz rf_j_draw
        jmp dword ptr [g_addr_rfloor_skip]
    rf_j_draw:
        jmp dword ptr [g_addr_rfloor_draw]
    }
}

/* 1001C381: eax = fx.sec; ok -> 1001C3CE, miss -> 1001C393 */
static __declspec(naked) void bridge_fx1_sec(void)
{
    __asm {
        push ecx
        push edx
        push eax
        call is_sec_active
        add esp, 4
        test eax, eax
        pop edx
        pop ecx
        jnz fx1_ok
        jmp dword ptr [g_addr_fx1_miss]
    fx1_ok:
        jmp dword ptr [g_addr_fx1_ok]
    }
}

/* 1001C5DA: eax = fx.sec; ok -> 1001C5F0, skip -> 1001C687 */
static __declspec(naked) void bridge_fx2_sec(void)
{
    __asm {
        push ecx
        push edx
        push eax
        call is_sec_active
        add esp, 4
        test eax, eax
        pop edx
        pop ecx
        jnz fx2_ok
        jmp dword ptr [g_addr_fx2_skip]
    fx2_ok:
        jmp dword ptr [g_addr_fx2_ok]
    }
}

/* 1001CC39: edi = wall_idx; open -> 1001CD45, closed -> 1001CC45 */
static __declspec(naked) void bridge_coll1_door_skip(void)
{
    __asm {
        push eax
        push ecx
        push edx
        push edi
        call is_wall_open_door
        add esp, 4
        test eax, eax
        pop edx
        pop ecx
        pop eax
        jnz c1_skip
        jmp dword ptr [g_addr_coll1_keep_wall]
    c1_skip:
        jmp dword ptr [g_addr_coll1_skip_wall]
    }
}

/* 1001CD6C: [esp+10h] = finished_sec; next -> 1001CBD6, done -> 1001CD87 */
static __declspec(naked) void bridge_coll1_next_sec(void)
{
    __asm {
        mov ecx, dword ptr [esp + 10h]
        push ecx
        call next_active_sec
        add esp, 4
        cmp eax, 0FFFFFFFFh
        je c1_done
        mov dword ptr [esp + 10h], eax
        jmp dword ptr [g_addr_coll1_next]
    c1_done:
        jmp dword ptr [g_addr_coll1_done]
    }
}

/* 1001CE3F: ecx = wall_idx; open -> 1001CF08, closed -> 1001CE4B */
static __declspec(naked) void bridge_coll2_door_skip(void)
{
    __asm {
        push eax
        push ecx
        push edx
        push ecx
        call is_wall_open_door
        add esp, 4
        test eax, eax
        pop edx
        pop ecx
        pop eax
        jnz c2_skip
        jmp dword ptr [g_addr_coll2_keep_wall]
    c2_skip:
        jmp dword ptr [g_addr_coll2_skip_wall]
    }
}

/* 1001CF2B: [esp+10h] = finished_sec; next -> 1001CDE1, done -> 1001CF46 */
static __declspec(naked) void bridge_coll2_next_sec(void)
{
    __asm {
        mov ecx, dword ptr [esp + 10h]
        push ecx
        call next_active_sec
        add esp, 4
        cmp eax, 0FFFFFFFFh
        je c2_done
        mov dword ptr [esp + 10h], eax
        jmp dword ptr [g_addr_coll2_next]
    c2_done:
        jmp dword ptr [g_addr_coll2_done]
    }
}

/* 1001F8A6: eax = objs_ptr, esi = obj_off; sets ecx = obj.sec; keep -> 1001F8C2, skip -> 1001FA58 */
static __declspec(naked) void bridge_spr_sort_sec(void)
{
    __asm {
        xor ecx, ecx
        mov cl, byte ptr [eax + esi + 29h]
        push eax
        push ecx
        push edx
        push ecx
        call is_sec_active
        add esp, 4
        test eax, eax
        pop edx
        pop ecx
        pop eax
        jnz ss_keep
        jmp dword ptr [g_addr_spr_sort_skip]
    ss_keep:
        jmp dword ptr [g_addr_spr_sort_keep]
    }
}

/* 1001FBF1 (Dec97): eax = objs_ptr, esi = obj_idx; sets edi=[cur_sec], esi<<=7, ecx=obj.sec, edx=&obj.sec */
static __declspec(naked) void bridge_spr_draw_sec(void)
{
    __asm {
        mov edi, dword ptr [g_addr_cur_sec_var]
        mov edi, dword ptr [edi]
        shl esi, 7
        xor ecx, ecx
        mov cl, byte ptr [eax + esi + 29h]
        lea edx, dword ptr [eax + esi + 29h]
        push eax
        push ecx
        push edx
        push ecx
        call is_sec_active
        add esp, 4
        test eax, eax
        pop edx
        pop ecx
        pop eax
        jnz sd_keep
        jmp dword ptr [g_addr_spr_draw_skip]
    sd_keep:
        jmp dword ptr [g_addr_spr_draw_keep]
    }
}

/* 10020428 (Nov97) / 10020598 (Jul97): eax = objs_ptr, esi = obj_idx<<7, ecx = 0, edx = cur_sec */
static __declspec(naked) void bridge_spr_draw_sec_n97_j97(void)
{
    __asm {
        mov cl, byte ptr [eax + esi + 29h]
        push eax
        push ecx
        push edx
        push ecx
        call is_sec_active
        add esp, 4
        test eax, eax
        pop edx
        pop ecx
        pop eax
        jnz sd_nj_keep
        jmp dword ptr [g_addr_spr_draw_skip]
    sd_nj_keep:
        jmp dword ptr [g_addr_spr_draw_keep]
    }
}

/* 10026A7A: eax = [esp+28h] = finished_sec; next -> 100264B0 (eax=next, edi=0, [esp+28h]=eax), done -> 10026484 */
static __declspec(naked) void bridge_floor_z_next_sec(void)
{
    __asm {
        push edx
        push eax
        call next_active_sec
        add esp, 4
        pop edx
        cmp eax, 0FFFFFFFFh
        je flz_done
        xor edi, edi
        mov dword ptr [esp + 28h], eax
        jmp dword ptr [g_addr_flz_next]
    flz_done:
        jmp dword ptr [g_addr_flz_done]
    }
}

/* ---------- Межзонные двери (wtype 0x32..0x3B): отмена автоцентрирования камеры и остановки ---------- */

static float wrap_angle_pi(float a)
{
    const float pi = 3.14159265358979323846f;
    const float two_pi = 6.28318530717958647692f;
    while (a > pi)
        a -= two_pi;
    while (a < -pi)
        a += two_pi;
    return a;
}

/*
 * Вызывается в 0x1001B8D3 вместо вызова 0x100287B0 (который телепортирует игрока
 * строго перед центром межзонной двери, обнуляет pitch/roll и разворачивает yaw
 * перпендикулярно двери, затем рендерит 1-2 лишних кадра).
 * Сохраняем относительный угол взгляда, наклон и скорость игрока, чтобы
 * применить их после спавна в новой зоне (0x10028580).
 */
static void __cdecl on_zone_door_trigger(int wall_idx)
{
    float cur_yaw   = *(const volatile float *)(g_wbase + D97_RVA_YAW);
    float cur_pitch = *(const volatile float *)(g_wbase + D97_RVA_PITCH);
    float cur_speed = *(const volatile float *)(g_wbase + D97_RVA_PLAYER_SPEED);
    float delta_yaw = 0.0f;

    const float *wall_angles = *(const float *const volatile *)(g_wbase + D97_RVA_WALL_ANGLES_PTR);
    int num_walls = *(const volatile int *)(g_wbase + W3D_RVA_NUM_WALLS);
    if (wall_angles && wall_idx >= 0 && wall_idx < num_walls &&
        is_readable_ptr(wall_angles + wall_idx, sizeof(float))) {
        /* В оригинале 100287B0: straight_in_yaw = wall_angles[wall_idx] - (-PI/2) */
        float straight_in = wall_angles[wall_idx] + 1.57079632679f;
        delta_yaw = wrap_angle_pi(cur_yaw - straight_in);
        /* Ограничиваем угол, чтобы при выходе в новую зону не смотреть назад в дверь */
        if (delta_yaw > 1.25f)
            delta_yaw = 1.25f;
        else if (delta_yaw < -1.25f)
            delta_yaw = -1.25f;
    }

    g_zone_trans_delta_yaw  = delta_yaw;
    g_zone_trans_pitch      = cur_pitch;
    g_zone_trans_speed      = cur_speed;
    g_zone_trans_pending    = TRUE;
    g_zone_skip_empty_flush = TRUE;
}

BOOL walk3d_door_fix_consume_skip_empty_flush(void)
{
    if (!g_zone_skip_empty_flush)
        return FALSE;
    g_zone_skip_empty_flush = FALSE;
    return TRUE;
}

/* 1001B8D3 (Dec97) / 1001C04C (Nov97): edi = wall_idx; пропускаем 100287B0, выставляем esi = 0 и идём на switch */
static __declspec(naked) void bridge_zone_door_enter(void)
{
    __asm {
        pushfd
        pushad
        push edi
        call on_zone_door_trigger
        add esp, 4
        popad
        popfd
        xor esi, esi
        jmp dword ptr [g_addr_zone_door_switch]
    }
}

/* 1001BB39 (Jul97): ebp = wall_idx; пропускаем 1002A820, выставляем esi = 0 и идём на 1001BE6F */
static __declspec(naked) void bridge_zone_door_enter_j97(void)
{
    __asm {
        pushfd
        pushad
        push ebp
        call on_zone_door_trigger
        add esp, 4
        popad
        popfd
        xor esi, esi
        jmp dword ptr [g_addr_zone_door_switch]
    }
}

/* Перехват 0x1001DAE0 (call 10028580): сохраняет угол взгляда и скорость после перехода в новую зону */
static int __cdecl hook_zone_spawn_at_door(void)
{
    int ret = real_zone_spawn_at_door ? real_zone_spawn_at_door() : 0;
    g_zone_skip_empty_flush = FALSE;
    if (g_zone_trans_pending) {
        g_zone_trans_pending = FALSE;

        volatile float *p_yaw      = (volatile float *)(g_wbase + D97_RVA_YAW);
        volatile float *p_prev_yaw = (volatile float *)(g_wbase + D97_RVA_PREV_YAW);
        volatile float *p_cos_yaw  = (volatile float *)(g_wbase + D97_RVA_COS_YAW);
        volatile float *p_sin_yaw  = (volatile float *)(g_wbase + D97_RVA_SIN_YAW);
        volatile float *p_pitch    = (volatile float *)(g_wbase + D97_RVA_PITCH);
        volatile float *p_speed    = (volatile float *)(g_wbase + D97_RVA_PLAYER_SPEED);

        float new_yaw = *p_yaw + g_zone_trans_delta_yaw;
        *p_yaw      = new_yaw;
        *p_prev_yaw = new_yaw;
        *p_cos_yaw  = cosf(new_yaw);
        *p_sin_yaw  = sinf(new_yaw);
        *p_pitch    = g_zone_trans_pitch;

        if (g_zone_trans_speed > *p_speed)
            *p_speed = g_zone_trans_speed;
    }
    return ret;
}

/* ---------- Утилита установки JMP-перехвата ---------- */

static BOOL patch_jmp(uintptr_t addr, uintptr_t target, size_t len)
{
    BYTE *p = (BYTE *)addr;
    if (len < 5u || !is_readable_ptr(p, len))
        return FALSE;
    DWORD old_prot = 0;
    if (!VirtualProtect(p, len, PAGE_EXECUTE_READWRITE, &old_prot))
        return FALSE;
    int32_t rel = (int32_t)(target - (addr + 5u));
    p[0] = 0xE9u;
    memcpy(p + 1, &rel, sizeof(rel));
    for (size_t i = 5u; i < len; ++i)
        p[i] = 0x90u;
    VirtualProtect(p, len, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), p, len);
    return TRUE;
}

static BOOL verify_u32_at(uintptr_t addr, uint32_t expected)
{
    const BYTE *p = (const BYTE *)addr;
    if (!is_readable_ptr(p, 4u))
        return FALSE;
    uint32_t v = 0;
    memcpy(&v, p, sizeof(v));
    return (v == expected);
}

static BOOL install_multi_sector_hooks(uintptr_t wbase)
{
    BOOL is_n97 = game_is_walk3d_nov97();
    BOOL is_j97 = game_is_walk3d_jul97();

    uint32_t va_cur   = (uint32_t)(wbase + W3D_RVA_CUR_SEC);
    uint32_t va_other = (uint32_t)(wbase + W3D_RVA_OTHER_SEC);
    uint32_t va_open  = (uint32_t)(wbase + W3D_RVA_OPEN_DOOR);

    /* Строгая проверка сигнатур всех точек перехвата перед патчингом */
    const BYTE *p_proj   = (const BYTE *)(wbase + D97_HOOK_PROJ_SEC);
    const BYTE *p_rw1    = (const BYTE *)(wbase + D97_HOOK_ROBOT_WAKE1);
    const BYTE *p_rw2    = (const BYTE *)(wbase + D97_HOOK_ROBOT_WAKE2);
    const BYTE *p_rai    = (const BYTE *)(wbase + D97_HOOK_ROBOT_AI_CALL);
    const BYTE *p_vis    = (const BYTE *)(wbase + D97_HOOK_VIS_NEXT_SEC);
    const BYTE *p_rwall  = (const BYTE *)(wbase + D97_HOOK_RENDER_WALL_SEC);
    const BYTE *p_rfloor = (const BYTE *)(wbase + D97_HOOK_RENDER_FLOOR_SEC);
    const BYTE *p_fx1    = (const BYTE *)(wbase + D97_HOOK_FX1_SEC);
    const BYTE *p_fx2    = (const BYTE *)(wbase + D97_HOOK_FX2_SEC);
    const BYTE *p_c1d    = (const BYTE *)(wbase + D97_HOOK_COLL1_DOOR_SKIP);
    const BYTE *p_c1n    = (const BYTE *)(wbase + D97_HOOK_COLL1_NEXT_SEC);
    const BYTE *p_c2d    = (const BYTE *)(wbase + D97_HOOK_COLL2_DOOR_SKIP);
    const BYTE *p_c2n    = (const BYTE *)(wbase + D97_HOOK_COLL2_NEXT_SEC);
    const BYTE *p_ss     = (const BYTE *)(wbase + D97_HOOK_SPR_SORT_SEC);
    const BYTE *p_sd     = (const BYTE *)(wbase + D97_HOOK_SPR_DRAW_SEC);
    const BYTE *p_flz    = (const BYTE *)(wbase + D97_HOOK_FLOOR_Z_NEXT_SEC);

    if (!is_readable_ptr(p_proj, 6)   || p_proj[0] != 0x8Bu   || p_proj[1] != 0x0Du   || !verify_u32_at((uintptr_t)p_proj + 2, va_cur))   return FALSE;
    if (!is_readable_ptr(p_rw1, 6)    || p_rw1[0] != 0x3Bu    || p_rw1[1] != 0x3Du    || !verify_u32_at((uintptr_t)p_rw1 + 2, va_cur))    return FALSE;
    if (!is_readable_ptr(p_rw2, 6)    || p_rw2[0] != 0x3Bu    || p_rw2[1] != 0x3Du    || !verify_u32_at((uintptr_t)p_rw2 + 2, va_cur))    return FALSE;
    if (is_j97) {
        if (!is_readable_ptr(p_rai, 5) || p_rai[0] != 0x53u || p_rai[1] != 0xFFu || p_rai[2] != 0xD0u || p_rai[3] != 0xEBu) return FALSE;
    } else {
        if (!is_readable_ptr(p_rai, 7) || p_rai[0] != 0x8Bu || p_rai[1] != 0x4Cu || p_rai[4] != 0x51u || p_rai[5] != 0xFFu || p_rai[6] != 0xD0u) return FALSE;
    }
    if (!is_readable_ptr(p_vis, 5)    || p_vis[0] != 0xA1u    || !verify_u32_at((uintptr_t)p_vis + 1, va_other))                          return FALSE;
    if (is_n97 || is_j97) {
        if (!is_readable_ptr(p_rwall, 11) || p_rwall[0] != 0x0Fu || p_rwall[1] != 0xBEu || p_rwall[5] != 0x3Bu || !verify_u32_at((uintptr_t)p_rwall + 7, va_cur)) return FALSE;
    } else {
        if (!is_readable_ptr(p_rwall, 11) || p_rwall[0] != 0x0Fu || p_rwall[1] != 0xBEu || !verify_u32_at((uintptr_t)p_rwall + 7, va_cur)) return FALSE;
    }
    if (is_j97) {
        if (!is_readable_ptr(p_rfloor, 11) || p_rfloor[0] != 0x0Fu || p_rfloor[1] != 0xBEu || p_rfloor[5] != 0x3Bu || !verify_u32_at((uintptr_t)p_rfloor + 7, va_cur)) return FALSE;
    } else {
        if (!is_readable_ptr(p_rfloor, 10) || p_rfloor[0] != 0x0Fu || p_rfloor[1] != 0xBEu || p_rfloor[5] != 0x0Fu || p_rfloor[6] != 0xBEu) return FALSE;
    }
    if (!is_readable_ptr(p_fx1, 6)    || p_fx1[0] != 0x8Bu    || p_fx1[1] != 0x0Du    || !verify_u32_at((uintptr_t)p_fx1 + 2, va_cur))    return FALSE;
    if (!is_readable_ptr(p_fx2, 6)    || p_fx2[0] != 0x8Bu    || p_fx2[1] != 0x15u    || !verify_u32_at((uintptr_t)p_fx2 + 2, va_cur))    return FALSE;
    if (!is_readable_ptr(p_c1d, 6)    || p_c1d[0] != 0x39u    || p_c1d[1] != 0x3Du    || !verify_u32_at((uintptr_t)p_c1d + 2, va_open))   return FALSE;
    if (!is_readable_ptr(p_c1n, 5)    || p_c1n[0] != 0xA1u    || !verify_u32_at((uintptr_t)p_c1n + 1, va_other))                          return FALSE;
    if (!is_readable_ptr(p_c2d, 6)    || p_c2d[0] != 0x39u    || p_c2d[1] != 0x0Du    || !verify_u32_at((uintptr_t)p_c2d + 2, va_open))   return FALSE;
    if (!is_readable_ptr(p_c2n, 5)    || p_c2n[0] != 0xA1u    || !verify_u32_at((uintptr_t)p_c2n + 1, va_other))                          return FALSE;
    if (!is_readable_ptr(p_ss, 6)     || p_ss[0] != 0x8Bu     || p_ss[1] != 0x15u     || !verify_u32_at((uintptr_t)p_ss + 2, va_cur))     return FALSE;
    if (is_n97 || is_j97) {
        if (!is_readable_ptr(p_sd, 6) || p_sd[0] != 0x8Au || p_sd[1] != 0x4Cu || p_sd[2] != 0x30u || p_sd[3] != 0x29u || p_sd[4] != 0x3Bu || p_sd[5] != 0xCAu) return FALSE;
    } else {
        if (!is_readable_ptr(p_sd, 6) || p_sd[0] != 0x8Bu || p_sd[1] != 0x3Du || !verify_u32_at((uintptr_t)p_sd + 2, va_cur)) return FALSE;
    }
    if (!is_readable_ptr(p_flz, 6)    || p_flz[0] != 0x8Bu    || p_flz[1] != 0x0Du    || !verify_u32_at((uintptr_t)p_flz + 2, va_other))  return FALSE;

    g_addr_objs_ptr_var    = wbase + D97_RVA_OBJS_PTR;
    g_addr_cur_sec_var     = wbase + W3D_RVA_CUR_SEC;

    g_addr_proj_keep       = wbase + g_lay->dst_proj_keep;
    g_addr_proj_skip       = wbase + g_lay->dst_proj_skip;
    g_addr_rwake1_ok       = wbase + g_lay->dst_rwake1_ok;
    g_addr_rwake1_skip     = wbase + g_lay->dst_rwake1_skip;
    g_addr_rwake2_ok       = wbase + g_lay->dst_rwake2_ok;
    g_addr_rwake2_skip     = wbase + g_lay->dst_rwake2_skip;
    g_addr_rai_cont        = wbase + g_lay->dst_rai_cont;
    g_addr_vis_loop        = wbase + g_lay->dst_vis_loop;
    g_addr_vis_done        = wbase + g_lay->dst_vis_done;
    g_addr_rwall_draw      = wbase + g_lay->dst_rwall_draw;
    g_addr_rwall_skip      = wbase + g_lay->dst_rwall_skip;
    g_addr_rfloor_draw     = wbase + g_lay->dst_rfloor_draw;
    g_addr_rfloor_skip     = wbase + g_lay->dst_rfloor_skip;
    g_addr_fx1_ok          = wbase + g_lay->dst_fx1_ok;
    g_addr_fx1_miss        = wbase + g_lay->dst_fx1_miss;
    g_addr_fx2_ok          = wbase + g_lay->dst_fx2_ok;
    g_addr_fx2_skip        = wbase + g_lay->dst_fx2_skip;
    g_addr_coll1_skip_wall = wbase + g_lay->dst_coll1_skip_wall;
    g_addr_coll1_keep_wall = wbase + g_lay->dst_coll1_keep_wall;
    g_addr_coll1_next      = wbase + g_lay->dst_coll1_next;
    g_addr_coll1_done      = wbase + g_lay->dst_coll1_done;
    g_addr_coll2_skip_wall = wbase + g_lay->dst_coll2_skip_wall;
    g_addr_coll2_keep_wall = wbase + g_lay->dst_coll2_keep_wall;
    g_addr_coll2_next      = wbase + g_lay->dst_coll2_next;
    g_addr_coll2_done      = wbase + g_lay->dst_coll2_done;
    g_addr_spr_sort_keep   = wbase + g_lay->dst_spr_sort_keep;
    g_addr_spr_sort_skip   = wbase + g_lay->dst_spr_sort_skip;
    g_addr_spr_draw_keep   = wbase + g_lay->dst_spr_draw_keep;
    g_addr_spr_draw_skip   = wbase + g_lay->dst_spr_draw_skip;
    g_addr_flz_next        = wbase + g_lay->dst_flz_next;
    g_addr_flz_done        = wbase + g_lay->dst_flz_done;

    patch_jmp(wbase + D97_HOOK_PROJ_SEC,         (uintptr_t)bridge_proj_sec,         6);
    patch_jmp(wbase + D97_HOOK_ROBOT_WAKE1,      (uintptr_t)bridge_robot_wake1,      6);
    patch_jmp(wbase + D97_HOOK_ROBOT_WAKE2,      (uintptr_t)bridge_robot_wake2,      6);
    patch_jmp(wbase + D97_HOOK_ROBOT_AI_CALL,
              (uintptr_t)(is_j97 ? bridge_robot_ai_call_j97 : bridge_robot_ai_call),
              is_j97 ? 5u : 7u);
    patch_jmp(wbase + D97_HOOK_VIS_NEXT_SEC,     (uintptr_t)bridge_vis_next_sec,     5);
    patch_jmp(wbase + D97_HOOK_RENDER_WALL_SEC,
              (uintptr_t)((is_n97 || is_j97) ? bridge_render_wall_sec_n97_j97 : bridge_render_wall_sec),
              5);
    patch_jmp(wbase + D97_HOOK_RENDER_FLOOR_SEC,
              (uintptr_t)(is_j97 ? bridge_render_floor_sec_j97 :
                          (is_n97 ? bridge_render_floor_sec_n97 : bridge_render_floor_sec)),
              5);
    patch_jmp(wbase + D97_HOOK_FX1_SEC,          (uintptr_t)bridge_fx1_sec,          6);
    patch_jmp(wbase + D97_HOOK_FX2_SEC,          (uintptr_t)bridge_fx2_sec,          6);
    patch_jmp(wbase + D97_HOOK_COLL1_DOOR_SKIP,  (uintptr_t)bridge_coll1_door_skip,  6);
    patch_jmp(wbase + D97_HOOK_COLL1_NEXT_SEC,   (uintptr_t)bridge_coll1_next_sec,   5);
    patch_jmp(wbase + D97_HOOK_COLL2_DOOR_SKIP,  (uintptr_t)bridge_coll2_door_skip,  6);
    patch_jmp(wbase + D97_HOOK_COLL2_NEXT_SEC,   (uintptr_t)bridge_coll2_next_sec,   5);
    patch_jmp(wbase + D97_HOOK_SPR_SORT_SEC,     (uintptr_t)bridge_spr_sort_sec,     6);
    patch_jmp(wbase + D97_HOOK_SPR_DRAW_SEC,
              (uintptr_t)((is_n97 || is_j97) ? bridge_spr_draw_sec_n97_j97 : bridge_spr_draw_sec),
              6);
    patch_jmp(wbase + D97_HOOK_FLOOR_Z_NEXT_SEC, (uintptr_t)bridge_floor_z_next_sec, 6);
    return TRUE;
}

/* ---------- Многосекторный рендер дверей/динамических стен, wtype==4 и спецполов (без дублирования) ---------- */

#define W3D_SEEN_MAX 32768
static uint32_t g_seen_wall_stamp[W3D_SEEN_MAX];
static uint32_t g_seen_floor_stamp[W3D_SEEN_MAX];
static uint32_t g_render_pass_stamp = 1u;

static uint32_t next_render_stamp(void)
{
    g_render_pass_stamp++;
    if (g_render_pass_stamp == 0u) {
        memset(g_seen_wall_stamp, 0, sizeof(g_seen_wall_stamp));
        memset(g_seen_floor_stamp, 0, sizeof(g_seen_floor_stamp));
        g_render_pass_stamp = 1u;
    }
    return g_render_pass_stamp;
}

static uintptr_t read_e8_target(uintptr_t call_addr, uintptr_t fallback)
{
    const BYTE *p = (const BYTE *)call_addr;
    if (is_readable_ptr(p, 5) && p[0] == 0xE8u) {
        int32_t rel = 0;
        memcpy(&rel, p + 1, sizeof(rel));
        return (uintptr_t)((intptr_t)(call_addr + 5u) + (intptr_t)rel);
    }
    return fallback;
}

static int collect_render_sectors(uintptr_t wbase, int out_secs[W3D_MAX_SEC_ID])
{
    int n = 0;
    int cur = *(const volatile int *)(wbase + W3D_RVA_CUR_SEC);
    if (cur >= 0 && cur < W3D_MAX_SEC_ID)
        out_secs[n++] = cur;
    for (int s = next_active_sec(-1); s >= 0 && n < W3D_MAX_SEC_ID; s = next_active_sec(s)) {
        if (s != cur)
            out_secs[n++] = s;
    }
    return n;
}

static int __cdecl hook_render_doors_and_dyn_walls(void)
{
    uintptr_t wbase = g_wbase;
    if (!wbase)
        return 0;

    int secs[W3D_MAX_SEC_ID];
    int nsecs = collect_render_sectors(wbase, secs);
    if (nsecs <= 0)
        return 0;

    BOOL is_j97 = game_is_walk3d_jul97();
    uintptr_t wall_fn = read_e8_target(wbase + g_lay->call_door_wall_1, wbase + g_lay->fn_render_wall);
    uintptr_t floor_fn = wbase + g_lay->fn_render_floor;
    const uint16_t *wall_anim  = (const uint16_t *)(wbase + g_lay->rva_wall_anim_tbl);
    const uint16_t *floor_anim = (const uint16_t *)(wbase + g_lay->rva_floor_anim_tbl);

    uint32_t stamp = next_render_stamp();

    for (int si = 0; si < nsecs; ++si) {
        int sec = secs[si];
        size_t soff = (size_t)sec * W3D_SEC_STRIDE;

        int wcnt = *(const volatile int16_t *)(wbase + W3D_RVA_SEC_WALL_COUNTS + soff);
        if (wcnt > 0 && wcnt <= W3D_MAX_SEC_WALLS) {
            const int16_t *wlist = (const int16_t *)(wbase + W3D_RVA_SEC_WALL_LISTS + soff);
            for (int k = 0; k < wcnt; ++k) {
                int wi = (int)wlist[k];
                if (wi < 0 || wi >= W3D_SEEN_MAX)
                    continue;
                if (g_seen_wall_stamp[wi] == stamp)
                    continue;
                g_seen_wall_stamp[wi] = stamp;

                BYTE *walls = *(BYTE *const volatile *)(wbase + W3D_RVA_WALLS_PTR);
                if (!walls)
                    continue;
                BYTE *w = walls + ((size_t)wi << 7);

                if ((int8_t)w[0x68] >= 0) {
                    void *vrt = *(void *const volatile *)(wbase + g_lay->rva_vrt_3d);
                    if (is_j97)
                        ((FnRenderWallJ97)wall_fn)(vrt, wi, 2);
                    else
                        ((FnRenderWallStd)wall_fn)(vrt, wi, 0, 2);
                    walls = *(BYTE *const volatile *)(wbase + W3D_RVA_WALLS_PTR);
                    w = walls + ((size_t)wi << 7);
                    int16_t tex = *(const int16_t *)(w + 0x5E);
                    if (tex >= 0)
                        *(int16_t *)(w + 0x5E) = (int16_t)wall_anim[(size_t)tex * 2u];
                }

                uint16_t wt = *(const uint16_t *)(w + 0x24);
                if (wt >= 0x1Fu && wt <= 0x27u) {
                    int8_t v6e = (int8_t)w[0x6E];
                    int8_t v6f = (int8_t)w[0x6F];
                    v6e = (int8_t)(v6e + 1);
                    w[0x6E] = (BYTE)v6e;
                    if ((int)v6e > (int)v6f - 1)
                        w[0x6E] = (BYTE)(-(int)v6f);
                }
            }
        }

        int fcnt = *(const volatile int16_t *)(wbase + g_lay->rva_sec_floor_counts + soff);
        if (fcnt > 0 && fcnt <= W3D_MAX_SEC_WALLS) {
            const int16_t *flist = (const int16_t *)(wbase + g_lay->rva_sec_floor_lists + soff);
            for (int k = 0; k < fcnt; ++k) {
                int fi = (int)flist[k];
                if (fi < 0 || fi >= W3D_SEEN_MAX)
                    continue;
                if (g_seen_floor_stamp[fi] == stamp)
                    continue;
                g_seen_floor_stamp[fi] = stamp;

                BYTE *floors = *(BYTE *const volatile *)(wbase + g_lay->rva_floors_ptr);
                if (!floors)
                    continue;
                BYTE *fl = floors + ((size_t)fi << 7);
                if (*(const uint16_t *)(fl + 0x5A) == 0x46u) {
                    if (is_j97)
                        ((FnRenderFloorJ97)floor_fn)(fi, 2);
                    else
                        ((FnRenderFloorStd)floor_fn)(fi, 0, 2);
                    floors = *(BYTE *const volatile *)(wbase + g_lay->rva_floors_ptr);
                    fl = floors + ((size_t)fi << 7);
                    int16_t ftex = *(const int16_t *)(fl + 0x58);
                    if (ftex >= 0)
                        *(int16_t *)(fl + 0x58) = (int16_t)floor_anim[(size_t)ftex * 2u];
                }
            }
        }
    }
    return 0;
}

static int __cdecl hook_render_wt4_and_anim_floors(void)
{
    uintptr_t wbase = g_wbase;
    if (!wbase)
        return 0;

    int secs[W3D_MAX_SEC_ID];
    int nsecs = collect_render_sectors(wbase, secs);
    if (nsecs <= 0)
        return 0;

    BOOL is_j97 = game_is_walk3d_jul97();
    uintptr_t elev_floor_fn = read_e8_target(wbase + g_lay->call_elev_floor_1, wbase + g_lay->fn_render_floor);
    uintptr_t elev_wall_fn  = read_e8_target(wbase + g_lay->call_elev_wall_1,  wbase + g_lay->fn_render_wall);
    const uint16_t *wall_anim  = (const uint16_t *)(wbase + g_lay->rva_wall_anim_tbl);
    const uint16_t *floor_anim = (const uint16_t *)(wbase + g_lay->rva_floor_anim_tbl);
    uint32_t tick = *(const volatile uint32_t *)(wbase + D97_RVA_TICK_COUNT);
    BOOL even_tick = ((tick & 1u) == 0u);

    uint32_t stamp = next_render_stamp();

    for (int si = 0; si < nsecs; ++si) {
        int sec = secs[si];
        size_t soff = (size_t)sec * W3D_SEC_STRIDE;

        int fcnt = *(const volatile int16_t *)(wbase + g_lay->rva_sec_floor_counts + soff);
        if (fcnt > 0 && fcnt <= W3D_MAX_SEC_WALLS) {
            const int16_t *flist = (const int16_t *)(wbase + g_lay->rva_sec_floor_lists + soff);
            for (int k = 0; k < fcnt; ++k) {
                int fi = (int)flist[k];
                if (fi < 0 || fi >= W3D_SEEN_MAX)
                    continue;
                if (g_seen_floor_stamp[fi] == stamp)
                    continue;
                g_seen_floor_stamp[fi] = stamp;

                BYTE *floors = *(BYTE *const volatile *)(wbase + g_lay->rva_floors_ptr);
                if (!floors)
                    continue;
                BYTE *fl = floors + ((size_t)fi << 7);
                uint16_t ft = *(const uint16_t *)(fl + 0x5A);
                if ((ft >= 0x0Au && ft <= 0x1Du) || ft == 0x3E7u) {
                    if (is_j97) {
                        ((FnRenderFloorJ97)elev_floor_fn)(fi, 2);
                        if (even_tick) {
                            floors = *(BYTE *const volatile *)(wbase + g_lay->rva_floors_ptr);
                            fl = floors + ((size_t)fi << 7);
                            int16_t ftex = *(const int16_t *)(fl + 0x58);
                            if (ftex >= 0)
                                *(int16_t *)(fl + 0x58) = (int16_t)floor_anim[(size_t)ftex * 2u];
                        }
                    } else {
                        ((FnRenderFloorStd)elev_floor_fn)(fi, 0, 2);
                        if (even_tick) {
                            floors = *(BYTE *const volatile *)(wbase + g_lay->rva_floors_ptr);
                            fl = floors + ((size_t)fi << 7);
                            int16_t ftex = *(const int16_t *)(fl + 0x58);
                            if (ftex >= 0)
                                *(int16_t *)(fl + 0x58) = (int16_t)floor_anim[(size_t)ftex * 2u];
                        }
                        int fi2 = fi + 2;
                        ((FnRenderFloorStd)elev_floor_fn)(fi2, 0, 2);
                        if (even_tick) {
                            floors = *(BYTE *const volatile *)(wbase + g_lay->rva_floors_ptr);
                            BYTE *fl2 = floors + ((size_t)fi2 << 7);
                            int16_t ftex2 = *(const int16_t *)(fl2 + 0x58);
                            if (ftex2 >= 0)
                                *(int16_t *)(fl2 + 0x58) = (int16_t)floor_anim[(size_t)ftex2 * 2u];
                        }
                    }
                }
            }
        }

        int wcnt = *(const volatile int16_t *)(wbase + W3D_RVA_SEC_WALL_COUNTS + soff);
        if (wcnt > 0 && wcnt <= W3D_MAX_SEC_WALLS) {
            const int16_t *wlist = (const int16_t *)(wbase + W3D_RVA_SEC_WALL_LISTS + soff);
            for (int k = 0; k < wcnt; ++k) {
                int wi = (int)wlist[k];
                if (wi < 0 || wi >= W3D_SEEN_MAX)
                    continue;
                if (g_seen_wall_stamp[wi] == stamp)
                    continue;
                g_seen_wall_stamp[wi] = stamp;

                BYTE *walls = *(BYTE *const volatile *)(wbase + W3D_RVA_WALLS_PTR);
                if (!walls)
                    continue;
                BYTE *w = walls + ((size_t)wi << 7);
                if (*(const uint16_t *)(w + 0x24) == 4u) {
                    void *vrt = *(void *const volatile *)(wbase + g_lay->rva_vrt_3d);
                    if (is_j97)
                        ((FnRenderWallJ97)elev_wall_fn)(vrt, wi, 2);
                    else
                        ((FnRenderWallStd)elev_wall_fn)(vrt, wi, 0, 2);
                    if (even_tick) {
                        walls = *(BYTE *const volatile *)(wbase + W3D_RVA_WALLS_PTR);
                        w = walls + ((size_t)wi << 7);
                        int16_t tex = *(const int16_t *)(w + 0x5E);
                        if (tex >= 0)
                            *(int16_t *)(w + 0x5E) = (int16_t)wall_anim[(size_t)tex * 2u];
                    }
                }
            }
        }
    }
    return 0;
}

static int __cdecl hook_render_translucent_floors(void)
{
    uintptr_t wbase = g_wbase;
    if (!wbase)
        return 0;

    int secs[W3D_MAX_SEC_ID];
    int nsecs = collect_render_sectors(wbase, secs);
    if (nsecs <= 0)
        return 0;

    BOOL is_j97 = game_is_walk3d_jul97();
    uintptr_t floor_fn = wbase + g_lay->fn_render_floor;
    const uint16_t *floor_anim = (const uint16_t *)(wbase + g_lay->rva_floor_anim_tbl);
    uint32_t tick = *(const volatile uint32_t *)(wbase + D97_RVA_TICK_COUNT);
    float wz = *(const volatile float *)(wbase + g_lay->rva_water_z);
    uint32_t wdiv = *(const volatile uint32_t *)(wbase + g_lay->rva_water_div);

    uint32_t stamp = next_render_stamp();

    for (int si = 0; si < nsecs; ++si) {
        int sec = secs[si];
        size_t soff = (size_t)sec * W3D_SEC_STRIDE;

        int fcnt = *(const volatile int16_t *)(wbase + g_lay->rva_sec_floor_counts + soff);
        if (fcnt <= 0 || fcnt > W3D_MAX_SEC_WALLS)
            continue;
        const int16_t *flist = (const int16_t *)(wbase + g_lay->rva_sec_floor_lists + soff);
        for (int k = 0; k < fcnt; ++k) {
            int fi = (int)flist[k];
            if (fi < 0 || fi >= W3D_SEEN_MAX)
                continue;
            if (g_seen_floor_stamp[fi] == stamp)
                continue;
            g_seen_floor_stamp[fi] = stamp;

            BYTE *floors = *(BYTE *const volatile *)(wbase + g_lay->rva_floors_ptr);
            if (!floors)
                continue;
            BYTE *fl = floors + ((size_t)fi << 7);
            if (*(const uint16_t *)(fl + 0x5A) == 0xC8u) {
                if (is_j97)
                    ((FnRenderFloorJ97)floor_fn)(fi, 0x100002);
                else
                    ((FnRenderFloorStd)floor_fn)(fi, 0, 0x100002);

                floors = *(BYTE *const volatile *)(wbase + g_lay->rva_floors_ptr);
                const BYTE *verts = *(const BYTE *const volatile *)(wbase + W3D_RVA_VERTS_PTR);
                fl = floors + ((size_t)fi << 7);
                int16_t v0 = *(const int16_t *)(fl + 0x00);
                BOOL adv = FALSE;
                if (verts && v0 >= 0) {
                    float z0 = *(const float *)(verts + ((size_t)v0 << 5) + 8u);
                    if (z0 <= wz)
                        adv = (wdiv != 0u) ? ((tick % wdiv) == 0u) : FALSE;
                    else
                        adv = ((tick & 1u) == 0u);
                }
                if (adv) {
                    int16_t ftex = *(const int16_t *)(fl + 0x58);
                    if (ftex >= 0)
                        *(int16_t *)(fl + 0x58) = (int16_t)floor_anim[(size_t)ftex * 2u];
                }
            }
        }
    }
    return 0;
}

static void patch_e8_call_verified(uintptr_t call_addr, uintptr_t expected_target, uintptr_t new_target)
{
    BYTE *p = (BYTE *)call_addr;
    if (!is_readable_ptr(p, 5) || !game_verify_e8_call(p, expected_target))
        return;
    DWORD old_prot = 0;
    if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old_prot))
        return;
    int32_t rel = (int32_t)(new_target - (call_addr + 5u));
    p[0] = 0xE8u;
    memcpy(p + 1, &rel, sizeof(rel));
    VirtualProtect(p, 5, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
}

typedef int (__cdecl *FnAmbushTryDoor)(int neighbor_sec, int door_wall_idx);

/*
 * В оригинальном WALK3D функция засады (100113F0 -> 10011590 -> 10011620)
 * телепортирует робота из соседнего сектора прямо к закрытой двери и задаёт
 * FORCED_DOOR, чтобы дверь открылась. В ванильной игре она блокировалась
 * занятостью единственного слота двери (DOOR_OPEN_DONE != -1).
 * В многодверном режиме ванильный слот свободен, из-за чего засада могла
 * срабатывать повторно и телепортировать видимого робота между соседними
 * дверями одной комнаты. Блокируем засаду, если:
 *   - эта дверь уже открыта/анимируется в g_doors[];
 *   - соседний сектор уже открыт и виден игроку (в g_active_sec_mask);
 *   - уже активна дверь, открытая роботом, либо ожидает FORCED_DOOR.
 * Также сохраняем OTHER_SEC (10011620 затирает его в -1) и сбрасываем таймер
 * засады при успешном срабатывании.
 */
static int __cdecl hook_ambush_try_door(int neighbor_sec, int door_wall_idx)
{
    uintptr_t wbase = g_wbase;
    if (!wbase || !g_lay || !g_lay->fn_ambush_try_door)
        return 0;

    if (*(const volatile int *)(wbase + W3D_RVA_FORCED_DOOR) >= 0)
        return 0;

    if (find_door_slot(door_wall_idx) != NULL)
        return 0;

    if (neighbor_sec >= 0 && neighbor_sec < W3D_MAX_SEC_ID &&
        (g_active_sec_mask & (1ULL << (unsigned)neighbor_sec)))
        return 0;

    for (int i = 0; i < W3D_MAX_ACTIVE_DOORS; ++i) {
        if (g_doors[i].active && g_doors[i].opened_by_robot)
            return 0;
    }

    int saved_other = *(volatile int *)(wbase + W3D_RVA_OTHER_SEC);
    int res = ((FnAmbushTryDoor)(wbase + g_lay->fn_ambush_try_door))(neighbor_sec, door_wall_idx);
    *(volatile int *)(wbase + W3D_RVA_OTHER_SEC) = saved_other;
    if (res != 0 && g_lay->rva_ambush_timer)
        *(volatile int *)(wbase + g_lay->rva_ambush_timer) = 0;
    return res;
}

static void install_multi_sector_dyn_render_hooks(uintptr_t wbase)
{
    patch_e8_call_verified(wbase + g_lay->hook_call_render_doors,
                           wbase + g_lay->fn_render_doors,
                           (uintptr_t)hook_render_doors_and_dyn_walls);
    patch_e8_call_verified(wbase + g_lay->hook_call_render_wt4,
                           wbase + g_lay->fn_render_wt4,
                           (uintptr_t)hook_render_wt4_and_anim_floors);
    patch_e8_call_verified(wbase + g_lay->hook_call_render_translucent,
                           wbase + g_lay->fn_render_translucent,
                           (uintptr_t)hook_render_translucent_floors);
    if (g_lay->hook_ambush_try_door && g_lay->fn_ambush_try_door) {
        patch_e8_call_verified(wbase + g_lay->hook_ambush_try_door,
                               wbase + g_lay->fn_ambush_try_door,
                               (uintptr_t)hook_ambush_try_door);
    }
}

static void install_zone_door_hooks(uintptr_t wbase)
{
    BOOL is_j97 = game_is_walk3d_jul97();
    BYTE exp_push = is_j97 ? 0x55u : 0x57u; /* push ebp (Jul97) / push edi (Dec97/Nov97) */

    const BYTE *p_enter = (const BYTE *)(wbase + D97_HOOK_ZONE_DOOR_ENTER);
    BYTE *p_spawn = (BYTE *)(wbase + D97_HOOK_ZONE_SPAWN_CALL);
    if (!is_readable_ptr(p_enter, 6) || !is_readable_ptr(p_spawn, 5))
        return;
    if (p_enter[0] != exp_push)
        return;
    if (!game_verify_e8_call(p_enter + 1, wbase + D97_RVA_FN_ZONE_CENTER))
        return;
    if (!game_verify_e8_call(p_spawn, wbase + D97_RVA_FN_ZONE_SPAWN))
        return;

    g_addr_zone_door_switch = wbase + D97_RVA_ZONE_DOOR_SWITCH;
    real_zone_spawn_at_door = (FnZoneSpawn)(wbase + D97_RVA_FN_ZONE_SPAWN);

    patch_jmp((uintptr_t)p_enter,
              (uintptr_t)(is_j97 ? bridge_zone_door_enter_j97 : bridge_zone_door_enter), 6);

    DWORD old_prot = 0;
    if (VirtualProtect(p_spawn, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
        int32_t rel = (int32_t)((uintptr_t)hook_zone_spawn_at_door - ((uintptr_t)p_spawn + 5u));
        p_spawn[0] = 0xE8u;
        memcpy(p_spawn + 1, &rel, sizeof(rel));
        VirtualProtect(p_spawn, 5, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p_spawn, 5);
    }
}

static void install_robot_door_damage_fix(uintptr_t wbase)
{
    /*
     * В ИИ роботов (10014A40 в Dec97, 10015160 в Nov97, 10014990 в Jul97) при
     * расстоянии до открытой двери < 17920.0:
     *   1) сбрасывается флаг атаки esi = 0 (xor esi, esi по rva_robot_door_invuln1 - 6),
     *      из-за чего робот вообще не может атаковать, находясь в дверном проёме;
     *   2) сбрасывается флаг уязвимости obj[+0x7D] = 0, из-за чего урон по роботу
     *      полностью пропускается.
     * Убираем сброс флага атаки (xor esi, esi -> nop; nop; проверка линии видимости
     * 10016F70 по-прежнему не даёт стрелять сквозь закрытую дверь) и заменяем обе
     * записи obj[+0x7D] = 0 -> 1, сохраняя xor edi, edi и паузу шага при door_opening.
     */
    const DWORD rvas[2] = {
        g_lay->rva_robot_door_invuln1,
        g_lay->rva_robot_door_invuln2
    };
    static const BYTE exp_invuln[5] = { 0xC6u, 0x44u, 0x2Au, 0x7Du, 0x00u };
    static const BYTE exp_noatk[6]  = { 0x33u, 0xF6u, 0x33u, 0xFFu, 0x85u, 0xC0u };

    if (rvas[0] >= 6u) {
        BYTE *p_atk = (BYTE *)(wbase + rvas[0] - 6u);
        if (is_readable_ptr(p_atk, sizeof(exp_noatk)) &&
            memcmp(p_atk, exp_noatk, sizeof(exp_noatk)) == 0) {
            DWORD old_prot = 0;
            if (VirtualProtect(p_atk, 2, PAGE_EXECUTE_READWRITE, &old_prot)) {
                p_atk[0] = 0x90u;
                p_atk[1] = 0x90u;
                VirtualProtect(p_atk, 2, old_prot, &old_prot);
                FlushInstructionCache(GetCurrentProcess(), p_atk, 2);
            }
        }
    }

    for (int i = 0; i < 2; ++i) {
        if (!rvas[i])
            continue;
        BYTE *p = (BYTE *)(wbase + rvas[i]);
        if (!is_readable_ptr(p, 5u) || memcmp(p, exp_invuln, sizeof(exp_invuln)) != 0)
            continue;
        DWORD old_prot = 0;
        if (VirtualProtect(p + 4, 1, PAGE_EXECUTE_READWRITE, &old_prot)) {
            p[4] = 0x01u;
            VirtualProtect(p + 4, 1, old_prot, &old_prot);
            FlushInstructionCache(GetCurrentProcess(), p + 4, 1);
        }
    }
}

void walk3d_door_fix_init(void)
{
    g_cached_valid = FALSE;
    g_cached_door = -1;
    g_cached_walls = NULL;
    g_cached_num_walls = 0;
    g_zone_trans_pending = FALSE;
    g_zone_skip_empty_flush = FALSE;

    reset_multi_door_state();
    g_lvl_walls = NULL;
    g_lvl_verts = NULL;
    g_lvl_num_walls = 0;
    g_lvl_num_verts = 0;
    g_lvl_last_tick = 0;

    uintptr_t wbase = (uintptr_t)GetModuleHandleA("walk3d.dll");
    if (!wbase)
        return;

    if (g_hooked && g_wbase == wbase)
        return;

    BYTE *p_sel = (BYTE *)(wbase + W3D_RVA_DOOR_SELECT_DETOUR);
    BYTE *p_cls = (BYTE *)(wbase + W3D_RVA_DOOR_CLOSE_CALL);
    if (!is_readable_ptr(p_sel, 6) || !is_readable_ptr(p_cls, 5))
        return;

    if (p_sel[0] != 0x8Bu || p_sel[1] != 0x35u)
        return;
    uint32_t sel_target = 0;
    memcpy(&sel_target, p_sel + 2, sizeof(sel_target));
    if (sel_target != (uint32_t)(wbase + W3D_RVA_BEST_DOOR_WALL))
        return;

    if (!game_verify_e8_call(p_cls, wbase + W3D_RVA_DIST3D_FN))
        return;

    g_lay = game_is_walk3d_jul97() ? &k_lay_jul97 :
            (game_is_walk3d_nov97() ? &k_lay_nov97 : &k_lay_dec97);

    g_wbase = wbase;
    g_best_door_wall_addr = wbase + W3D_RVA_BEST_DOOR_WALL;
    g_door_select_cont_addr = wbase + W3D_RVA_DOOR_SELECT_CONT;
    real_dist3d = (FnDist3d)(wbase + W3D_RVA_DIST3D_FN);

    g_multi_mode = install_multi_sector_hooks(wbase);
    if (g_multi_mode)
        install_multi_sector_dyn_render_hooks(wbase);
    install_zone_door_hooks(wbase);
    install_robot_door_damage_fix(wbase);

    patch_jmp((uintptr_t)p_sel, (uintptr_t)bridge_door_select, 6);

    DWORD old_prot = 0;
    if (VirtualProtect(p_cls, 5, PAGE_EXECUTE_READWRITE, &old_prot)) {
        int32_t rel = (int32_t)((uintptr_t)hook_open_door_dist - ((uintptr_t)p_cls + 5u));
        p_cls[0] = 0xE8u;
        memcpy(p_cls + 1, &rel, sizeof(rel));
        VirtualProtect(p_cls, 5, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p_cls, 5);
    }

    g_hooked = TRUE;
}
