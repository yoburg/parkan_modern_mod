#ifndef PARKAN_WALK3D_DOOR_FIX_H
#define PARKAN_WALK3D_DOOR_FIX_H

#include <windows.h>

/* Исправление выбора ближайшей двери, дистанции открытия и закрытия в WALK3D. */
void walk3d_door_fix_init(void);

/* Однократно пропускает пустой vrtFlush(vrt_3d) на тике запуска межзонного перехода,
   чтобы очищенный буфер без 3D-рендера не давал чёрную вспышку. */
BOOL walk3d_door_fix_consume_skip_empty_flush(void);

#endif /* PARKAN_WALK3D_DOOR_FIX_H */
