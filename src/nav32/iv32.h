#ifndef NAV32_IV32_H
#define NAV32_IV32_H

#include <stddef.h>
#include <stdint.h>

typedef struct Iv32Decoder Iv32Decoder;

Iv32Decoder *iv32_create(void);
void iv32_destroy(Iv32Decoder *dec);

/*
 * Декодирует один кадр Indeo 3.2 (IV32) в буфер BGRA (32 bpp, сверху вниз).
 * Возвращает:
 *   1 — кадр декодирован, out_bgra обновлён;
 *   0 — sync/skip кадр (буфер кадра не менялся);
 *  -1 — ошибка формата или нехватка памяти.
 */
int iv32_decode_frame(Iv32Decoder *dec, const uint8_t *data, size_t size,
                      uint32_t *out_bgra, int dst_stride_px,
                      int *out_w, int *out_h);

#endif /* NAV32_IV32_H */
