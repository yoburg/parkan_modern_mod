/*
 * Декодер Microsoft RLE8 (BI_RLE8) для текстовых роликов Паркана (TEXT_1.NAV, TEXT_2.NAV).
 */
#include "rle8.h"

int rle8_decode_frame(const uint8_t *data, size_t size, int w, int h,
                      const uint32_t *palette_bgra, uint8_t *idx_buf,
                      uint32_t *out_bgra, int dst_stride_px)
{
    if (!data || !palette_bgra || !idx_buf || !out_bgra || w <= 0 || h <= 0)
        return -1;

    int x = 0;
    int y = h - 1;
    size_t pos = 0;

    while (pos + 1 < size) {
        uint8_t count = data[pos++];
        uint8_t val = data[pos++];

        if (count == 0) {
            if (val == 0) {
                /* End of line */
                x = 0;
                y--;
            } else if (val == 1) {
                /* End of bitmap */
                break;
            } else if (val == 2) {
                /* Delta move */
                if (pos + 2 > size)
                    break;
                x += data[pos++];
                y -= data[pos++];
            } else {
                /* Absolute mode: val literal bytes, word-aligned */
                int n = val;
                for (int i = 0; i < n && pos < size; ++i) {
                    uint8_t px = data[pos++];
                    if (y >= 0 && y < h && x >= 0 && x < w)
                        idx_buf[y * w + x] = px;
                    x++;
                }
                if ((n & 1) && pos < size)
                    pos++;
            }
        } else {
            for (int i = 0; i < count; ++i) {
                if (y >= 0 && y < h && x >= 0 && x < w)
                    idx_buf[y * w + x] = val;
                x++;
            }
        }
    }

    for (int row = 0; row < h; ++row) {
        const uint8_t *src = idx_buf + row * w;
        uint32_t *dst = out_bgra + row * dst_stride_px;
        for (int col = 0; col < w; ++col)
            dst[col] = palette_bgra[src[col]];
    }
    return 1;
}
