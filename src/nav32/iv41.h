#ifndef NAV32_IV41_H
#define NAV32_IV41_H

#include <stddef.h>
#include <stdint.h>

typedef struct Iv41Decoder Iv41Decoder;

Iv41Decoder *iv41_create(void);
void iv41_destroy(Iv41Decoder *dec);

/*
 * Декодирует один кадр Intel Indeo Video Interactive 4.1 (IV41)
 * в буфер BGRA (32 bpp, сверху вниз).
 * Возвращает:
 *   1 — кадр декодирован, out_bgra обновлён;
 *   0 — null/sync кадр без нового изображения (буфер кадра не менялся);
 *  -1 — ошибка формата или нехватка памяти.
 */
int iv41_decode_frame(Iv41Decoder *dec, const uint8_t *data, size_t size,
                      uint32_t *out_bgra, int dst_stride_px,
                      int *out_w, int *out_h);

#endif /* NAV32_IV41_H */
