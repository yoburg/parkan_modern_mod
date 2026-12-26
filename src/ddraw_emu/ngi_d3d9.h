#ifndef NGI_D3D9_H
#define NGI_D3D9_H

#include <windows.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Direct3D 9 / D3D9Ex аппаратный презентер и 3D-бэкенд для NGI32 / ddraw.dll.
 */

typedef struct NgiD3d9Vertex {
    float    x, y, z, w;
    float    u, v;
    float    shade;
    uint32_t color; /* D3DCOLOR_ARGB */
} NgiD3d9Vertex;

BOOL ngi_d3d9_is_supported(void);
void ngi_d3d9_get_max_rt_size(DWORD *out_w, DWORD *out_h);
void ngi_d3d9_shutdown(void);
void ngi_d3d9_on_window_resize(HWND hwnd);
void ngi_d3d9_set_gamma_preview(int gamma_pct);

/* Вывод готового 32-битного кадра BGRA через D3D9Ex swapchain (меню, заставки, fallback). */
BOOL ngi_d3d9_present_bgra(HWND hwnd,
                           const DWORD *bgra,
                           DWORD buf_stride_px,
                           DWORD pres_w,
                           DWORD pres_h,
                           const RECT *viewport);

/* Управление палитрой и кэшем ресурсов NGI32 на GPU. */
void  ngi_d3d9_set_palette_entries(const PALETTEENTRY *entries_256);
void  ngi_d3d9_set_palette_bgra(const DWORD *bgra_256);
DWORD ngi_d3d9_get_palette_bgra(BYTE idx);
void  ngi_d3d9_invalidate_texture(const void *tex_ptr);
void  ngi_d3d9_invalidate_fade(const void *fade_data_ptr);

/* Управление 3D-проходом в оффскрин-рендер-таргет разрешения rt_w x rt_h. */
BOOL ngi_d3d9_begin_scene_3d(HWND hwnd, DWORD rt_w, DWORD rt_h);
BOOL ngi_d3d9_in_scene_3d(void);
BOOL ngi_d3d9_has_frame_3d(void);
DWORD ngi_d3d9_get_frame_idx(void);
void ngi_d3d9_discard_scene_3d(void);
void ngi_d3d9_clear_3d(DWORD clear_flags, DWORD clear_bgra, float clear_z, const RECT *scissor_rc);
void ngi_d3d9_set_scissor(const RECT *scissor_rc);

/*
 * Отправка примитивов NGI32 в активный 3D-проход:
 * - tex_ptr: указатель на Texm-структуру NGI32 или NULL (тогда плоский color)
 * - fade_ptr: указатель на FadeData (vrt+0x58) или NULL
 * - fade_mode: 0 = обычное затенение, 1/2 = .ALF полупрозрачность
 * - color_key0: 1 = индекс 0 прозрачный
 * - uv_clamp: 1 = D3DTADDRESS_CLAMP (спрайты), 0 = WRAP (геометрия)
 * - two_sided / z_write / lines
 */
#define NGI_D3D9_Z_NONE 2

void ngi_d3d9_draw_triangles_ex(const NgiD3d9Vertex *verts,
                                int nverts,
                                const void *tex_ptr,
                                DWORD raw_dim,
                                const void *fade_ptr,
                                int fade_mode,
                                int color_key0,
                                int uv_clamp,
                                int z_mode,
                                int defer_alpha);

void ngi_d3d9_draw_triangles(const NgiD3d9Vertex *verts,
                             int nverts,
                             const void *tex_ptr,
                             const void *fade_ptr,
                             int fade_mode,
                             int color_key0,
                             int uv_clamp,
                             int z_write);

void ngi_d3d9_draw_lines(const NgiD3d9Vertex *verts,
                         int nverts,
                         const void *fade_ptr,
                         int fade_mode);

/*
 * Завершает 3D-сцену (с проходом полупрозрачности), выводит 3D-буфер в viewport
 * и накладывает 480p-слой интерфейса (AARRGGBB: alpha=0 прозрачен для 3D, alpha>0 смешивается).
 */
BOOL ngi_d3d9_present_3d_with_ui(HWND hwnd,
                                 const DWORD *ui_bgra,
                                 DWORD ui_stride_px,
                                 DWORD ui_w,
                                 DWORD ui_h,
                                 const RECT *viewport);

/*
 * Повторно выводит текущий 3D-буфер поверх уже загруженного слоя HUD (g_upload_tex)
 * без повторной загрузки UI с CPU (используется для промежуточных кадров высокого FPS).
 */
BOOL ngi_d3d9_present_3d_reuse_ui(HWND hwnd, const RECT *viewport);

#ifdef __cplusplus
}
#endif

#endif /* NGI_D3D9_H */
