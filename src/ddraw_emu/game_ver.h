#ifndef PARKAN_GAME_VER_H
#define PARKAN_GAME_VER_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void      game_ver_init(void);
BOOL      game_is_english(void);
BOOL      game_is_first_edition(void);
BOOL      game_is_walk3d_nov97(void);
BOOL      game_is_walk3d_jul97(void);
BOOL      game_is_ngi32_nov97(void);
BOOL      game_is_ngi32_jun97(void);

uintptr_t parkan_va(uint32_t ru_va);
uint32_t  walk3d_rva(uint32_t ru_rva);
uint32_t  ngi32_rva(uint32_t ru_rva);

/* Вспомогательные проверки инструкций call rel32 / call [abs32] */
BOOL      game_verify_e8_call(const BYTE *p, uintptr_t expected_target);
BOOL      game_verify_ff15_call(const BYTE *p, uintptr_t expected_iat);

#define PV(ru_va)       parkan_va((uint32_t)(ru_va))
#define WR(ru_rva)      walk3d_rva((uint32_t)(ru_rva))
#define NR(ru_rva)      ngi32_rva((uint32_t)(ru_rva))
#define G_ENG()         game_is_english()
#define LSTR(ru, en)    (game_is_english() ? (en) : (ru))

/*
 * Смещения полей структуры NGI32 Vrt, сдвинутых в июньской сборке NGI32.DLL (First Edition)
 * относительно декабрьской/ноябрьской сборки (в Jun97 нет 48-байтной объектной матрицы +0xD0..+0xFF).
 */
static __inline size_t ngi_vrt_off_mip_sel(void)  { return game_is_ngi32_jun97() ? 0xD0u : 0x100u; }
static __inline size_t ngi_vrt_off_min_area(void) { return game_is_ngi32_jun97() ? 0xD4u : 0x104u; }
static __inline size_t ngi_vrt_off_d110(void)     { return game_is_ngi32_jun97() ? 0xE0u : 0x110u; }
static __inline size_t ngi_vrt_off_hdc(void)      { return game_is_ngi32_jun97() ? 0xE4u : 0x114u; }
static __inline size_t ngi_vrt_off_light(void)    { return game_is_ngi32_jun97() ? 0xF0u : 0x120u; }
static __inline size_t ngi_vrt_off_x(void)        { return game_is_ngi32_jun97() ? 0xF4u : 0x124u; }
static __inline size_t ngi_vrt_off_y(void)        { return game_is_ngi32_jun97() ? 0xF8u : 0x128u; }
static __inline size_t ngi_vrt_off_rows(void)     { return game_is_ngi32_jun97() ? 0x104u : 0x138u; }

/* Смещения полей таблицы затенения/ALF (v3d + 0x58) в Jun97 vs Nov97/Dec97 */
static __inline size_t ngi_fd_off_f9c(void)       { return game_is_ngi32_jun97() ? 0x18u : 0x1Cu; }
static __inline size_t ngi_fd_off_fa4(void)       { return game_is_ngi32_jun97() ? 0x1Cu : 0x20u; }
static __inline size_t ngi_fd_off_thresh(void)    { return game_is_ngi32_jun97() ? 0x20u : 0x44u; }
static __inline size_t ngi_fd_off_rows(void)      { return game_is_ngi32_jun97() ? 0x24u : 0x48u; }

#ifdef __cplusplus
}
#endif

#endif /* PARKAN_GAME_VER_H */
