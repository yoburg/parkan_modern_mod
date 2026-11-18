#ifndef NAV32_RLE8_H
#define NAV32_RLE8_H

#include <stddef.h>
#include <stdint.h>

/*
 * Декодирует кадр Microsoft RLE8 (BI_RLE8, bottom-up DIB) с сохранением
 * состояния индексного буфера idx_buf (размером w * h) для дельта-кадров
 * и выводит результат в 32-битный BGRA (сверху вниз).
 */
int rle8_decode_frame(const uint8_t *data, size_t size, int w, int h,
                      const uint32_t *palette_bgra, uint8_t *idx_buf,
                      uint32_t *out_bgra, int dst_stride_px);

#endif /* NAV32_RLE8_H */
