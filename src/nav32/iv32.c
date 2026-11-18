/*
 * Автономный программный декодер Intel Indeo Video 3.2 (IV32).
 *
 * Реализует разбор заголовка кадра FRMH, двоичного дерева разбиения ячеек
 * (MC/VQ), векторную квантизацию (все 24 таблицы дельт 4x4 и 8x8), RLE-коды
 * (0xF9..0xFF), переквантование границ и преобразование YUV 4:1:0 (7->8 бит) -> BGRA.
 */
#include "iv32.h"
#include <stdlib.h>
#include <string.h>

#define IV32_MAX_W       640
#define IV32_MAX_H       480
#define CELL_STACK_MAX   20

#define BS_8BIT_PEL      (1u << 1)
#define BS_KEYFRAME      (1u << 2)
#define BS_MV_Y_HALF     (1u << 4)
#define BS_MV_X_HALF     (1u << 5)
#define BS_BUFFER_SHIFT  9

enum {
    H_SPLIT    = 0,
    V_SPLIT    = 1,
    INTRA_NULL = 2,
    INTER_DATA = 3
};

enum {
    RLE_F9 = 249,
    RLE_FA = 250,
    RLE_FB = 251,
    RLE_FC = 252,
    RLE_FD = 253,
    RLE_FE = 254,
    RLE_FF = 255
};

/* --- Упакованные дельта-таблицы VQ стандарта Indeo 3.2 (little-endian) --- */

#define PD16(a, b) ((uint16_t)(((uint16_t)(uint8_t)(b) << 8) | (uint8_t)(a)))
#define E2_16(a, b) PD16(a, b), PD16(-(a), -(b))
#define E4_16(a, b) PD16(a, b), PD16(-(a), -(b)), PD16(b, a), PD16(-(b), -(a))

#define PD32(a, b) ((int32_t)(((uint32_t)(uint8_t)(b) << 24) | ((uint32_t)(uint8_t)(b) << 16) | \
                              ((uint32_t)(uint8_t)(a) << 8)  | (uint8_t)(a)))
#define E2_32(a, b) PD32(a, b), PD32(-(a), -(b))
#define E4_32(a, b) PD32(a, b), PD32(-(a), -(b)), PD32(b, a), PD32(-(b), -(a))

#define TAB_1_1(PD, E2, E4) \
    PD(  0,   0), E2(  2,   2), E4( -1,   3), E2(  4,   4), E4(  1,   5),\
    E2( -4,   4), E4( -2,   6), E4(  4,   9), E2(  9,   9), E4(  1,  10),\
    E4( -5,   8), E4(  9,  15), E4( -3,  12), E4(  4,  16), E2( 16,  16),\
    E4(  0,  18), E2(-12,  12), E4( -9,  16), E4( 11,  27), E4( 19,  28),\
    E4( -6,  22), E4(  4,  29), E2( 30,  30), E4( -2,  33), E4(-18,  23),\
    E4(-15,  30), E4( 22,  46), E4( 13,  47), E4( 35,  49), E4(-11,  41),\
    E4(  4,  51), E2( 54,  54), E2(-34,  34), E4(-29,  42), E4( -6,  60),\
    E4( 27,  76), E4( 43,  77), E4(-24,  55), E4( 14,  79), E4( 63,  83),\
    E4(-20,  74), E4(  2,  88), E2( 93,  93), E4(-52,  61), E4( 52, 120),\
    E4(-45,  75), E4( 75, 125), E4( 33, 122), E4(-13, 103), E4(-40,  96),\
    E4(-34, 127), E2(-89,  89), E4(-78, 105), E2( 12,  12), E2( 23,  23),\
    E2( 42,  42), E2( 73,  73)

#define TAB_1_2(PD, E2, E4) \
    PD(  0,   0), E2(  3,   3), E4( -1,   4), E2(  7,   7), E4(  2,   8),\
    E4( -2,   9), E2( -6,   6), E4(  6,  13), E2( 13,  13), E4(  1,  14),\
    E4( -8,  12), E4( 14,  23), E4( -5,  18), E4(  6,  24), E2( 24,  24),\
    E4( -1,  27), E2(-17,  17), E4(-13,  23), E4( 16,  40), E4( 28,  41),\
    E4( -9,  33), E4(  6,  43), E2( 46,  46), E4( -4,  50), E4(-27,  34),\
    E4(-22,  45), E4( 34,  69), E4( 19,  70), E4( 53,  73), E4(-17,  62),\
    E4(  5,  77), E2( 82,  82), E2(-51,  51), E4(-43,  64), E4(-10,  90),\
    E4( 41, 114), E4( 64, 116), E4(-37,  82), E4( 22, 119), E4( 95, 124),\
    E4(-30, 111), E4(-78,  92), E4(-68, 113), E2( 18,  18), E2( 34,  34),\
    E2( 63,  63), E2(109, 109)

#define TAB_1_3(PD, E2, E4) \
    PD(  0,   0), E2(  4,   4), E4( -1,   5), E4(  3,  10), E2(  9,   9),\
    E2( -7,   7), E4( -3,  12), E4(  8,  17), E2( 17,  17), E4(  1,  19),\
    E4(-11,  16), E4( -6,  23), E4( 18,  31), E4(  8,  32), E2( 33,  33),\
    E4( -1,  36), E2(-23,  23), E4(-17,  31), E4( 21,  54), E4( 37,  55),\
    E4(-12,  44), E4(  8,  57), E2( 61,  61), E4( -5,  66), E4(-36,  45),\
    E4(-29,  60), E4( 45,  92), E4( 25,  93), E4( 71,  97), E4(-22,  83),\
    E4(  7, 102), E2(109, 109), E2(-68,  68), E4(-57,  85), E4(-13, 120),\
    E4(-49, 110), E4(-104, 123), E2( 24, 24), E2( 46,  46), E2( 84,  84)

#define TAB_1_4(PD, E2, E4) \
    PD(  0,   0), E2(  5,   5), E4( -2,   7), E2( 11,  11), E4(  3,  13),\
    E2( -9,   9), E4( -4,  15), E4( 11,  22), E2( 21,  21), E4(  2,  24),\
    E4(-14,  20), E4( 23,  38), E4( -8,  29), E4( 11,  39), E2( 41,  41),\
    E4( -1,  45), E2(-29,  29), E4(-22,  39), E4( 27,  67), E4( 47,  69),\
    E4(-15,  56), E4( 11,  71), E2( 76,  76), E4( -6,  83), E4(-45,  57),\
    E4(-36,  75), E4( 56, 115), E4( 31, 117), E4( 88, 122), E4(-28, 104),\
    E2(-85,  85), E4(-72, 106), E2( 30,  30), E2( 58,  58), E2(105, 105)

#define TAB_1_5(PD, E2, E4) \
    PD(  0,   0), E2(  6,   6), E4( -2,   8), E2( 13,  13), E4(  4,  15),\
    E2(-11,  11), E4( -5,  18), E4( 13,  26), E2( 26,  26), E4(  2,  29),\
    E4(-16,  24), E4( 28,  46), E4( -9,  35), E4( 13,  47), E2( 49,  49),\
    E4( -1,  54), E2(-35,  35), E4(-26,  47), E4( 32,  81), E4( 56,  83),\
    E4(-18,  67), E4( 13,  86), E2( 91,  91), E4( -7,  99), E4(-54,  68),\
    E4(-44,  90), E4(-33, 124), E2(-103, 103), E4(-86, 127), E2( 37, 37),\
    E2( 69,  69)

#define TAB_1_6(PD, E2, E4) \
    PD(  0,   0), E2(  7,   7), E4( -3,  10), E2( 16,  16), E4(  5,  18),\
    E2(-13,  13), E4( -6,  21), E4( 15,  30), E2( 30,  30), E4(  2,  34),\
    E4(-19,  28), E4( 32,  54), E4(-11,  41), E4( 15,  55), E2( 57,  57),\
    E4( -1,  63), E2(-40,  40), E4(-30,  55), E4( 37,  94), E4( 65,  96),\
    E4(-21,  78), E4( 15, 100), E2(106, 106), E4( -8, 116), E4(-63,  79),\
    E4(-51, 105), E2(-120, 120), E2( 43, 43), E2( 80,  80)

#define TAB_1_7(PD, E2, E4) \
    PD(  0,   0), E2(  8,   8), E4( -3,  11), E2( 18,  18), E4(  5,  20),\
    E2(-15,  15), E4( -7,  24), E4( 17,  35), E2( 34,  34), E4(  3,  38),\
    E4(-22,  32), E4( 37,  61), E4(-13,  47), E4( 17,  63), E2( 65,  65),\
    E4( -1,  72), E2(-46,  46), E4(-35,  63), E4( 43, 107), E4( 75, 110),\
    E4(-24,  89), E4( 17, 114), E2(121, 121), E4(-72,  91), E4(-58, 120),\
    E2( 49,  49), E2( 92,  92)

#define TAB_1_8(PD, E2, E4) \
    PD(  0,   0), E2(  9,   9), E4( -3,  12), E2( 20,  20), E4(  6,  23),\
    E2(-17,  17), E4( -7,  27), E4( 19,  39), E2( 39,  39), E4(  3,  43),\
    E4(-24,  36), E4( 42,  69), E4(-14,  53), E4( 19,  71), E2( 73,  73),\
    E4( -2,  80), E2(-52,  52), E4(-39,  70), E4( 48, 121), E4( 84, 124),\
    E4(-27, 100), E4(-81, 102), E2( 55,  55), E2(104, 104)

#define TAB_2_1(PD, E2, E4) \
    PD(  0,   0), E2(  2,   2), E4(  0,   2), E2(  4,   4), E4(  0,   4),\
    E2( -4,   4), E4( -2,   6), E4(  4,   8), E2(  8,   8), E4(  0,  10),\
    E4( -4,   8), E4(  8,  14), E4( -2,  12), E4(  4,  16), E2( 16,  16),\
    E4(  0,  18), E2(-12,  12), E4( -8,  16), E4( 10,  26), E4( 18,  28),\
    E4( -6,  22), E4(  4,  28), E2( 30,  30), E4( -2,  32), E4(-18,  22),\
    E4(-14,  30), E4( 22,  46), E4( 12,  46), E4( 34,  48), E4(-10,  40),\
    E4(  4,  50), E2( 54,  54), E2(-34,  34), E4(-28,  42), E4( -6,  60),\
    E4( 26,  76), E4( 42,  76), E4(-24,  54), E4( 14,  78), E4( 62,  82),\
    E4(-20,  74), E4(  2,  88), E2( 92,  92), E4(-52,  60), E4( 52, 118),\
    E4(-44,  74), E4( 74, 118), E4( 32, 118), E4(-12, 102), E4(-40,  96),\
    E4(-34, 118), E2(-88,  88), E4(-78, 104), E2( 12,  12), E2( 22,  22),\
    E2( 42,  42), E2( 72,  72)

#define TAB_2_2(PD, E2, E4) \
    PD(  0,   0), E2(  3,   3), E4(  0,   3), E2(  6,   6), E4(  3,   9),\
    E4( -3,   9), E2( -6,   6), E4(  6,  12), E2( 12,  12), E4(  0,  15),\
    E4( -9,  12), E4( 15,  24), E4( -6,  18), E4(  6,  24), E2( 24,  24),\
    E4(  0,  27), E2(-18,  18), E4(-12,  24), E4( 15,  39), E4( 27,  42),\
    E4( -9,  33), E4(  6,  42), E2( 45,  45), E4( -3,  51), E4(-27,  33),\
    E4(-21,  45), E4( 33,  69), E4( 18,  69), E4( 54,  72), E4(-18,  63),\
    E4(  6,  78), E2( 81,  81), E2(-51,  51), E4(-42,  63), E4( -9,  90),\
    E4( 42, 114), E4( 63, 117), E4(-36,  81), E4( 21, 120), E4( 96, 123),\
    E4(-30, 111), E4(-78,  93), E4(-69, 114), E2( 18,  18), E2( 33,  33),\
    E2( 63,  63), E2(108, 108)

#define TAB_2_3(PD, E2, E4) \
    PD(  0,   0), E2(  4,   4), E4(  0,   4), E4(  4,   8), E2(  8,   8),\
    E2( -8,   8), E4( -4,  12), E4(  8,  16), E2( 16,  16), E4(  0,  20),\
    E4(-12,  16), E4( -4,  24), E4( 16,  32), E4(  8,  32), E2( 32,  32),\
    E4(  0,  36), E2(-24,  24), E4(-16,  32), E4( 20,  52), E4( 36,  56),\
    E4(-12,  44), E4(  8,  56), E2( 60,  60), E4( -4,  64), E4(-36,  44),\
    E4(-28,  60), E4( 44,  92), E4( 24,  92), E4( 72,  96), E4(-20,  84),\
    E4(  8, 100), E2(108, 108), E2(-68,  68), E4(-56,  84), E4(-12, 120),\
    E4(-48, 108), E4(-104, 124), E2( 24, 24), E2( 44,  44), E2( 84,  84)

#define TAB_2_4(PD, E2, E4) \
    PD(  0,   0), E2(  5,   5), E4(  0,   5), E2( 10,  10), E4(  5,  15),\
    E2(-10,  10), E4( -5,  15), E4( 10,  20), E2( 20,  20), E4(  0,  25),\
    E4(-15,  20), E4( 25,  40), E4(-10,  30), E4( 10,  40), E2( 40,  40),\
    E4(  0,  45), E2(-30,  30), E4(-20,  40), E4( 25,  65), E4( 45,  70),\
    E4(-15,  55), E4( 10,  70), E2( 75,  75), E4( -5,  85), E4(-45,  55),\
    E4(-35,  75), E4( 55, 115), E4( 30, 115), E4( 90, 120), E4(-30, 105),\
    E2(-85,  85), E4(-70, 105), E2( 30,  30), E2( 60,  60), E2(105, 105)

#define TAB_2_5(PD, E2, E4) \
    PD(  0,   0), E2(  6,   6), E4(  0,   6), E2( 12,  12), E4(  6,  12),\
    E2(-12,  12), E4( -6,  18), E4( 12,  24), E2( 24,  24), E4(  0,  30),\
    E4(-18,  24), E4( 30,  48), E4( -6,  36), E4( 12,  48), E2( 48,  48),\
    E4(  0,  54), E2(-36,  36), E4(-24,  48), E4( 30,  78), E4( 54,  84),\
    E4(-18,  66), E4( 12,  84), E2( 90,  90), E4( -6,  96), E4(-54,  66),\
    E4(-42,  90), E4(-30, 126), E2(-102, 102), E4(-84, 126), E2( 36, 36),\
    E2( 66,  66)

#define TAB_2_6(PD, E2, E4) \
    PD(  0,   0), E2(  7,   7), E4(  0,   7), E2( 14,  14), E4(  7,  21),\
    E2(-14,  14), E4( -7,  21), E4( 14,  28), E2( 28,  28), E4(  0,  35),\
    E4(-21,  28), E4( 35,  56), E4(-14,  42), E4( 14,  56), E2( 56,  56),\
    E4(  0,  63), E2(-42,  42), E4(-28,  56), E4( 35,  91), E4( 63,  98),\
    E4(-21,  77), E4( 14,  98), E2(105, 105), E4( -7, 119), E4(-63,  77),\
    E4(-49, 105), E2(-119, 119), E2( 42, 42), E2( 77,  77)

#define TAB_2_7(PD, E2, E4) \
    PD(  0,   0), E2(  8,   8), E4(  0,   8), E2( 16,  16), E4(  8,  16),\
    E2(-16,  16), E4( -8,  24), E4( 16,  32), E2( 32,  32), E4(  0,  40),\
    E4(-24,  32), E4( 40,  64), E4(-16,  48), E4( 16,  64), E2( 64,  64),\
    E4(  0,  72), E2(-48,  48), E4(-32,  64), E4( 40, 104), E4( 72, 112),\
    E4(-24,  88), E4( 16, 112), E2(120, 120), E4(-72,  88), E4(-56, 120),\
    E2( 48,  48), E2( 88,  88)

#define TAB_2_8(PD, E2, E4) \
    PD(  0,   0), E2(  9,   9), E4(  0,   9), E2( 18,  18), E4(  9,  27),\
    E2(-18,  18), E4( -9,  27), E4( 18,  36), E2( 36,  36), E4(  0,  45),\
    E4(-27,  36), E4( 45,  72), E4(-18,  54), E4( 18,  72), E2( 72,  72),\
    E4(  0,  81), E2(-54,  54), E4(-36,  72), E4( 45, 117), E4( 81, 126),\
    E4(-27,  99), E4(-81,  99), E2( 54,  54), E2(108, 108)

#define TAB_3_1(PD, E2, E4) \
    PD(  0,   0), E2(  2,   2), E4(  0,   3), E2(  6,   6), E4(  0,   7),\
    E2( -5,   5), E2(  5,  -5), E4(  6,  11), E4(  0,   8), E2( 11,  11),\
    E4(  0,  12), E4( 12,  17), E2( 17,  17), E4(  6,  18), E4( -8,  11),\
    E4(  0,  15), E4(  0,  20), E4( 18,  25), E4( 11,  25), E2( 25,  25),\
    E2(-14,  14), E2( 14, -14), E4(  0,  26), E4(-11,  18), E4( -7,  22),\
    E4( 26,  34), E4( 18,  34), E2( 34,  34), E4( 11,  35), E4(  0,  29),\
    E4(-19,  22), E4(-15,  26), E4(  0,  37), E4( 27,  44), E4( 36,  44),\
    E4( 18,  44), E4(-10,  33), E2( 45,  45)

#define TAB_3_2(PD, E2, E4) \
    PD(  0,   0), E4(  0,   2), E2(  2,   2), E2(  6,   6), E4(  0,   6),\
    E2( -4,   4), E2( 10,  -6), E2(  0, -12), PD( -6, -12), E2(  6, -12),\
    PD(  6,  12), E2(-14,   0), E2( 12,  12), E2(  0, -18), E2( 14, -12),\
    PD(-18,  -6), E2( 18,  -6), PD( 18,   6), PD(-10, -18), E2( 10, -18),\
    PD( 10,  18), E2(-22,   0), E2(  0, -24), PD(-22, -12), E2( 22, -12),\
    PD( 22,  12), PD( -8, -24), E2(  8, -24), PD(  8,  24), PD(-26,  -6),\
    E2( 26,  -6), PD( 26,   6), E2(-28,   0), E2( 20,  20), E2(-14, -26),\
    E2(-30, -12), E2(-10, -32), E2(-18, -32), E2(-26, -26), E2(-34, -20),\
    E2(-38, -12), E2(-32, -32), PD( 32,  32), PD(-22, -40), E2(-34, -34)

#define TAB_3_3(PD, E2, E4) \
    PD(  0,   0), E4(  0,   2), E2(  4,   4), E2( 10,  10), E4(  0,  10),\
    E2( -6,   6), E2( 14,  -8), E2(-18,   0), E2( 10, -16), E2(  0, -24),\
    PD(-24,  -8), E2( 24,  -8), PD( 24,   8), E2( 18,  18), E2( 20, -16),\
    PD(-14, -26), E2( 14, -26), PD( 14,  26), E2(-30,   0), E2(  0, -34),\
    PD(-34,  -8), E2( 34,  -8), PD( 34,   8), PD(-30, -18), E2( 30, -18),\
    PD( 30,  18), PD(-10, -34), E2( 10, -34), PD( 10,  34), E2(-20, -34),\
    E2(-40,   0), E2( 30,  30), E2(-40, -18), E2(  0, -44), E2(-16, -44),\
    PD(-36, -36), E2(-36, -36), E2(-26, -44), E2(-46, -26), E2(-52, -18),\
    PD(-20, -54), E2(-44, -44), PD(-32, -54), PD(-46, -46), E2(-46, -46)

#define TAB_3_4(PD, E2, E4) \
    PD(  0,   0), E4(  0,   4), E2(  4,   4), E2( 12,  12), E4(  0,  12),\
    E2( -8,   8), E2(  8, -16), E2(  0, -24), PD(-24,  -8), E2( 24,  -8),\
    PD( 24,   8), E2( 20, -16), E2(-28,   0), PD(-16, -24), E2( 16, -24),\
    PD( 16,  24), E2(  0, -32), PD(-28, -16), E2( 28, -16), PD( 28,  16),\
    PD( -8, -32), PD(  8, -32), PD(-32,  -8), E2( 32,  -8), PD( 32,   8),\
    PD( -8,  32), PD(  8,  32), E2( 24,  24), E2( 24, -24), E2(-20, -32),\
    E2(-40,   0), E2(-40, -16), PD(  0, -44), PD(  0, -44), E2(-44,   0),\
    PD(  0,  44), PD(  0,  44), E2(-32, -32), E2(-16, -44), PD(-24, -44),\
    E2(-44, -24), PD( 24,  44), E2(-48, -16), PD(-36, -36), E2(-36, -36),\
    PD( 36,  36), PD(-20, -52), E2( 40,  40), PD(-32, -52)

#define TAB_3_5(PD, E2, E4) \
    PD(  0,   0), E2(  2,   2), E2(  6,   6), E2( 12,  12), E2( 20,  20),\
    E2( 32,  32), E2( 46,  46)

static const uint16_t dtab_1_1[195] = { TAB_1_1(PD16, E2_16, E4_16) };
static const uint16_t dtab_1_2[159] = { TAB_1_2(PD16, E2_16, E4_16) };
static const uint16_t dtab_1_3[133] = { TAB_1_3(PD16, E2_16, E4_16) };
static const uint16_t dtab_1_4[115] = { TAB_1_4(PD16, E2_16, E4_16) };
static const uint16_t dtab_1_5[101] = { TAB_1_5(PD16, E2_16, E4_16) };
static const uint16_t dtab_1_6[93]  = { TAB_1_6(PD16, E2_16, E4_16) };
static const uint16_t dtab_1_7[87]  = { TAB_1_7(PD16, E2_16, E4_16) };
static const uint16_t dtab_1_8[77]  = { TAB_1_8(PD16, E2_16, E4_16) };

static const uint16_t dtab_2_1[195] = { TAB_2_1(PD16, E2_16, E4_16) };
static const uint16_t dtab_2_2[159] = { TAB_2_2(PD16, E2_16, E4_16) };
static const uint16_t dtab_2_3[133] = { TAB_2_3(PD16, E2_16, E4_16) };
static const uint16_t dtab_2_4[115] = { TAB_2_4(PD16, E2_16, E4_16) };
static const uint16_t dtab_2_5[101] = { TAB_2_5(PD16, E2_16, E4_16) };
static const uint16_t dtab_2_6[93]  = { TAB_2_6(PD16, E2_16, E4_16) };
static const uint16_t dtab_2_7[87]  = { TAB_2_7(PD16, E2_16, E4_16) };
static const uint16_t dtab_2_8[77]  = { TAB_2_8(PD16, E2_16, E4_16) };

static const uint16_t dtab_3_1[128] = { TAB_3_1(PD16, E2_16, E4_16) };
static const uint16_t dtab_3_2[79]  = { TAB_3_2(PD16, E2_16, E4_16) };
static const uint16_t dtab_3_3[79]  = { TAB_3_3(PD16, E2_16, E4_16) };
static const uint16_t dtab_3_4[79]  = { TAB_3_4(PD16, E2_16, E4_16) };
static const uint16_t dtab_3_5[79]  = { TAB_3_5(PD16, E2_16, E4_16) };

static const int32_t dtab_1_1_m10[195] = { TAB_1_1(PD32, E2_32, E4_32) };
static const int32_t dtab_1_2_m10[159] = { TAB_1_2(PD32, E2_32, E4_32) };
static const int32_t dtab_1_3_m10[133] = { TAB_1_3(PD32, E2_32, E4_32) };
static const int32_t dtab_1_4_m10[115] = { TAB_1_4(PD32, E2_32, E4_32) };
static const int32_t dtab_1_5_m10[101] = { TAB_1_5(PD32, E2_32, E4_32) };
static const int32_t dtab_1_6_m10[93]  = { TAB_1_6(PD32, E2_32, E4_32) };
static const int32_t dtab_1_7_m10[87]  = { TAB_1_7(PD32, E2_32, E4_32) };
static const int32_t dtab_1_8_m10[77]  = { TAB_1_8(PD32, E2_32, E4_32) };

static const int32_t dtab_2_1_m10[195] = { TAB_2_1(PD32, E2_32, E4_32) };
static const int32_t dtab_2_2_m10[159] = { TAB_2_2(PD32, E2_32, E4_32) };
static const int32_t dtab_2_3_m10[133] = { TAB_2_3(PD32, E2_32, E4_32) };
static const int32_t dtab_2_4_m10[115] = { TAB_2_4(PD32, E2_32, E4_32) };
static const int32_t dtab_2_5_m10[101] = { TAB_2_5(PD32, E2_32, E4_32) };
static const int32_t dtab_2_6_m10[93]  = { TAB_2_6(PD32, E2_32, E4_32) };
static const int32_t dtab_2_7_m10[87]  = { TAB_2_7(PD32, E2_32, E4_32) };
static const int32_t dtab_2_8_m10[77]  = { TAB_2_8(PD32, E2_32, E4_32) };

static const int32_t dtab_3_1_m10[128] = { TAB_3_1(PD32, E2_32, E4_32) };
static const int32_t dtab_3_2_m10[79]  = { TAB_3_2(PD32, E2_32, E4_32) };
static const int32_t dtab_3_3_m10[79]  = { TAB_3_3(PD32, E2_32, E4_32) };
static const int32_t dtab_3_4_m10[79]  = { TAB_3_4(PD32, E2_32, E4_32) };
static const int32_t dtab_3_5_m10[79]  = { TAB_3_5(PD32, E2_32, E4_32) };

typedef struct {
    const uint16_t *deltas;
    const int32_t  *deltas_m10;
    uint8_t         num_dyads;
    uint8_t         quad_exp;
} VqTable;

static const VqTable g_vq[24] = {
    { dtab_1_1, dtab_1_1_m10, 195,  7 },
    { dtab_1_2, dtab_1_2_m10, 159,  9 },
    { dtab_1_3, dtab_1_3_m10, 133, 10 },
    { dtab_1_4, dtab_1_4_m10, 115, 11 },
    { dtab_1_5, dtab_1_5_m10, 101, 12 },
    { dtab_1_6, dtab_1_6_m10,  93, 12 },
    { dtab_1_7, dtab_1_7_m10,  87, 12 },
    { dtab_1_8, dtab_1_8_m10,  77, 13 },

    { dtab_2_1, dtab_2_1_m10, 195,  7 },
    { dtab_2_2, dtab_2_2_m10, 159,  9 },
    { dtab_2_3, dtab_2_3_m10, 133, 10 },
    { dtab_2_4, dtab_2_4_m10, 115, 11 },
    { dtab_2_5, dtab_2_5_m10, 101, 12 },
    { dtab_2_6, dtab_2_6_m10,  93, 12 },
    { dtab_2_7, dtab_2_7_m10,  87, 12 },
    { dtab_2_8, dtab_2_8_m10,  77, 13 },

    { dtab_3_1, dtab_3_1_m10, 128, 11 },
    { dtab_3_2, dtab_3_2_m10,  79, 13 },
    { dtab_3_3, dtab_3_3_m10,  79, 13 },
    { dtab_3_4, dtab_3_4_m10,  79, 13 },
    { dtab_3_5, dtab_3_5_m10,  79, 13 },
    { dtab_3_5, dtab_3_5_m10,  79, 13 },
    { dtab_3_5, dtab_3_5_m10,  79, 13 },
    { dtab_3_5, dtab_3_5_m10,  79, 13 }
};

static uint8_t g_requant[8][128];
static int     g_requant_init = 0;

static void init_requant_table(void)
{
    static const int8_t offsets[8] = { 1, 1, 2, -3, -3, 3, 4, 4 };
    static const int8_t deltas[8]  = { 0, 1, 0,  4,  4, 1, 0, 1 };
    if (g_requant_init)
        return;

    for (int i = 0; i < 8; ++i) {
        int step = i + 2;
        for (int j = 0; j < 128; ++j)
            g_requant[i][j] = (uint8_t)(((j + offsets[i]) / step) * step + deltas[i]);
    }
    g_requant[0][127] = 126;
    g_requant[1][119] = 118;
    g_requant[1][120] = 118;
    g_requant[2][126] = 124;
    g_requant[2][127] = 124;
    g_requant[6][124] = 120;
    g_requant[6][125] = 120;
    g_requant[6][126] = 120;
    g_requant[6][127] = 120;
    g_requant[1][7]   = 10;
    g_requant[4][8]   = 10;
    g_requant_init = 1;
}

/* --- Вспомогательные чтения без UB выравнивания --- */

static inline uint16_t rd16(const void *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline uint32_t rd32(const void *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint64_t rd64(const void *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static inline void     wr16(void *p, uint16_t v) { memcpy(p, &v, 2); }
static inline void     wr32(void *p, uint32_t v) { memcpy(p, &v, 4); }
static inline void     wr64(void *p, uint64_t v) { memcpy(p, &v, 8); }

static inline uint32_t replicate32(uint32_t a)
{
    a &= 0x00FF00FFu;
    return a | (a << 8);
}

static inline uint64_t replicate64(uint64_t a)
{
    a &= 0x00FF00FF00FF00FFull;
    return a | (a << 8);
}

static inline void avg_32(uint8_t *dst, const uint8_t *src, const uint8_t *ref)
{
    wr32(dst, ((rd32(src) + rd32(ref)) >> 1) & 0x7F7F7F7Fu);
}

static inline void avg_64(uint8_t *dst, const uint8_t *src, const uint8_t *ref)
{
    wr64(dst, ((rd64(src) + rd64(ref)) >> 1) & 0x7F7F7F7F7F7F7F7Full);
}

static inline void copy_block4(uint8_t *dst, const uint8_t *src, int pitch, int h)
{
    for (int i = 0; i < h; ++i, dst += pitch, src += pitch)
        memcpy(dst, src, 4);
}

static inline void fill_64(uint8_t *dst, uint64_t pix, int n, int pitch)
{
    for (int i = 0; i < n; ++i, dst += pitch)
        wr64(dst, pix);
}

/* --- BitReader (MSB-first для дерева разбиения) --- */

typedef struct {
    const uint8_t *buf;
    int            size_bits;
    int            pos;
} BitReader;

static inline void br_init(BitReader *br, const uint8_t *buf, int size_bytes)
{
    br->buf = buf;
    br->size_bits = size_bytes * 8;
    br->pos = 0;
}

static inline int br_left(const BitReader *br)
{
    return br->size_bits - br->pos;
}

static inline uint32_t br_get2(BitReader *br)
{
    if (br->pos + 2 > br->size_bits)
        return 0;
    int byte_idx = br->pos >> 3;
    int bit_off = br->pos & 7;
    uint16_t w = (uint16_t)(br->buf[byte_idx] << 8);
    if (byte_idx + 1 < (br->size_bits >> 3))
        w |= br->buf[byte_idx + 1];
    uint32_t v = (w >> (14 - bit_off)) & 3u;
    br->pos += 2;
    return v;
}

/* --- Структуры декодера --- */

typedef struct {
    uint8_t *buffers[2];
    uint8_t *pixels[2];
    int      width;
    int      height;
    int      pitch;
} Iv32Plane;

typedef struct {
    int            xpos;
    int            ypos;
    int            width;
    int            height;
    int            tree;
    const int8_t  *mv_ptr;
} Iv32Cell;

struct Iv32Decoder {
    int            width;
    int            height;
    uint16_t       frame_flags;
    uint8_t        cb_offset;
    uint8_t        buf_sel;
    uint32_t       data_size;
    const uint8_t *y_ptr;
    const uint8_t *u_ptr;
    const uint8_t *v_ptr;
    int32_t        y_size;
    int32_t        u_size;
    int32_t        v_size;
    const uint8_t *alt_quant;

    BitReader      br;
    int            need_resync;
    int            skip_bits;
    const uint8_t *next_cell_data;
    const uint8_t *last_byte;
    const int8_t  *mc_vectors;
    uint32_t       num_vectors;

    Iv32Plane      planes[3];
};

static int align_up(int v, int a)
{
    return (v + a - 1) & ~(a - 1);
}

static void free_planes(Iv32Decoder *ctx)
{
    for (int p = 0; p < 3; ++p) {
        free(ctx->planes[p].buffers[0]);
        free(ctx->planes[p].buffers[1]);
        ctx->planes[p].buffers[0] = NULL;
        ctx->planes[p].buffers[1] = NULL;
        ctx->planes[p].pixels[0]  = NULL;
        ctx->planes[p].pixels[1]  = NULL;
    }
    ctx->width = 0;
    ctx->height = 0;
}

static int alloc_planes(Iv32Decoder *ctx, int w, int h)
{
    free_planes(ctx);
    int cw = align_up(w >> 2, 4);
    int ch = align_up(h >> 2, 4);
    int lp = align_up(w, 16);
    int cp = align_up(cw, 16);

    for (int p = 0; p < 3; ++p) {
        int pw = (p == 0) ? w : cw;
        int ph = (p == 0) ? h : ch;
        int pp = (p == 0) ? lp : cp;
        size_t sz = (size_t)pp * (size_t)(ph + 1);
        ctx->planes[p].width  = pw;
        ctx->planes[p].height = ph;
        ctx->planes[p].pitch  = pp;
        ctx->planes[p].buffers[0] = (uint8_t *)malloc(sz);
        ctx->planes[p].buffers[1] = (uint8_t *)malloc(sz);
        if (!ctx->planes[p].buffers[0] || !ctx->planes[p].buffers[1]) {
            free_planes(ctx);
            return -1;
        }
        memset(ctx->planes[p].buffers[0], 0x40, (size_t)pp);
        memset(ctx->planes[p].buffers[1], 0x40, (size_t)pp);
        ctx->planes[p].pixels[0] = ctx->planes[p].buffers[0] + pp;
        ctx->planes[p].pixels[1] = ctx->planes[p].buffers[1] + pp;
        memset(ctx->planes[p].pixels[0], 0, (size_t)pp * (size_t)ph);
        memset(ctx->planes[p].pixels[1], 0, (size_t)pp * (size_t)ph);
    }
    ctx->width = w;
    ctx->height = h;
    return 0;
}

static int copy_cell(Iv32Decoder *ctx, Iv32Plane *plane, const Iv32Cell *cell)
{
    int mv_y = cell->mv_ptr ? cell->mv_ptr[0] : 0;
    int mv_x = cell->mv_ptr ? cell->mv_ptr[1] : 0;

    if ((cell->ypos << 2) + mv_y < -1 || (cell->xpos << 2) + mv_x < 0 ||
        ((cell->ypos + cell->height) << 2) + mv_y > plane->height ||
        ((cell->xpos + cell->width) << 2) + mv_x > plane->width)
        return -1;

    int dst_off = (cell->ypos << 2) * plane->pitch + (cell->xpos << 2);
    int src_off = dst_off + mv_y * plane->pitch + mv_x;
    uint8_t       *dst = plane->pixels[ctx->buf_sel] + dst_off;
    const uint8_t *src = plane->pixels[ctx->buf_sel ^ 1] + src_off;
    int h = cell->height << 2;
    int row_bytes = cell->width << 2;

    for (int i = 0; i < h; ++i)
        memcpy(dst + i * plane->pitch, src + i * plane->pitch, (size_t)row_bytes);
    return 0;
}

static int decode_cell_data(Iv32Cell *cell, uint8_t *block, const uint8_t *ref_block,
                            int pitch, int h_zoom, int v_zoom, int mode,
                            const VqTable *delta[2], const int swap_quads[2],
                            const uint8_t **data_ptr, const uint8_t *last_ptr)
{
    int rle_blocks = 0;
    int skip_flag = 0;
    int is_first_row = 1;
    int blk_row_offset = (pitch << (2 + v_zoom)) - (cell->width << 2);
    int line_offset = v_zoom ? pitch : 0;

    if ((cell->height & v_zoom) || (cell->width & h_zoom))
        return -1;

    for (int y = 0; y < cell->height; is_first_row = 0, y += 1 + v_zoom) {
        for (int x = 0; x < cell->width; x += 1 + h_zoom) {
            const uint8_t *ref = ref_block;
            uint8_t *dst = block;

            if (rle_blocks > 0) {
                if (mode <= 4) {
                    if (cell->mv_ptr || !skip_flag)
                        copy_block4(dst, ref, pitch, 4 << v_zoom);
                } else if (mode == 10 && !cell->mv_ptr) {
                    uint64_t pix64 = rd64(ref);
                    if (is_first_row) {
                        pix64 = replicate64(pix64);
                        fill_64(dst + pitch, pix64, 7, pitch);
                        avg_64(dst, ref, dst + pitch);
                    } else {
                        fill_64(dst, pix64, 8, pitch);
                    }
                }
                rle_blocks--;
            } else {
                for (int line = 0; line < 4;) {
                    int num_lines = 1;
                    int is_top = is_first_row && (line == 0);
                    const VqTable *dtab = (mode <= 4) ? delta[line & 1] : delta[1];

                    if (*data_ptr >= last_ptr)
                        return -1;
                    uint8_t code = *(*data_ptr)++;

                    if (code < 248) {
                        uint32_t dyad1, dyad2;
                        if (code < dtab->num_dyads) {
                            if (*data_ptr >= last_ptr)
                                return -1;
                            dyad1 = *(*data_ptr)++;
                            dyad2 = code;
                            if (dyad1 >= dtab->num_dyads || dyad1 >= 248)
                                return -1;
                        } else {
                            uint32_t q = code - dtab->num_dyads;
                            dyad1 = q / dtab->quad_exp;
                            dyad2 = q % dtab->quad_exp;
                            if (swap_quads[line & 1]) {
                                uint32_t tmp = dyad1;
                                dyad1 = dyad2;
                                dyad2 = tmp;
                            }
                        }

                        if (mode <= 4) {
                            wr16(dst + line_offset,
                                 (uint16_t)((rd16(ref) + (uint16_t)dtab->deltas[dyad1]) & 0x7F7Fu));
                            wr16(dst + line_offset + 2,
                                 (uint16_t)((rd16(ref + 2) + (uint16_t)dtab->deltas[dyad2]) & 0x7F7Fu));
                            if (mode >= 3) {
                                if (is_top && !cell->ypos)
                                    memcpy(dst, dst + pitch, 4);
                                else
                                    avg_32(dst, ref, dst + pitch);
                            }
                        } else if (mode == 10 && !cell->mv_ptr) {
                            if (is_top) {
                                wr32(dst + pitch,
                                     (replicate32(rd32(ref)) + (uint32_t)dtab->deltas_m10[dyad1]) & 0x7F7F7F7Fu);
                                wr32(dst + pitch + 4,
                                     (replicate32(rd32(ref + 4)) + (uint32_t)dtab->deltas_m10[dyad2]) & 0x7F7F7F7Fu);
                            } else {
                                wr32(dst + pitch,
                                     (rd32(ref) + (uint32_t)dtab->deltas_m10[dyad1]) & 0x7F7F7F7Fu);
                                wr32(dst + pitch + 4,
                                     (rd32(ref + 4) + (uint32_t)dtab->deltas_m10[dyad2]) & 0x7F7F7F7Fu);
                            }
                            if (is_top && !cell->ypos)
                                memcpy(dst, dst + pitch, 8);
                            else
                                avg_64(dst, ref, dst + pitch);
                        } else if (mode == 10) {
                            wr32(dst,
                                 (rd32(dst) + (uint32_t)dtab->deltas_m10[dyad1]) & 0x7F7F7F7Fu);
                            wr32(dst + 4,
                                 (rd32(dst + 4) + (uint32_t)dtab->deltas_m10[dyad2]) & 0x7F7F7F7Fu);
                            wr32(dst + pitch,
                                 (rd32(dst + pitch) + (uint32_t)dtab->deltas_m10[dyad1]) & 0x7F7F7F7Fu);
                            wr32(dst + pitch + 4,
                                 (rd32(dst + pitch + 4) + (uint32_t)dtab->deltas_m10[dyad2]) & 0x7F7F7F7Fu);
                        } else {
                            wr16(dst,
                                 (uint16_t)((rd16(dst) + (uint16_t)dtab->deltas[dyad1]) & 0x7F7Fu));
                            wr16(dst + 2,
                                 (uint16_t)((rd16(dst + 2) + (uint16_t)dtab->deltas[dyad2]) & 0x7F7Fu));
                            wr16(dst + pitch,
                                 (uint16_t)((rd16(dst + pitch) + (uint16_t)dtab->deltas[dyad1]) & 0x7F7Fu));
                            wr16(dst + pitch + 2,
                                 (uint16_t)((rd16(dst + pitch + 2) + (uint16_t)dtab->deltas[dyad2]) & 0x7F7Fu));
                        }
                    } else {
                        int do_copy = 0;
                        switch (code) {
                        case RLE_FC:
                            skip_flag = 0;
                            rle_blocks = 1;
                            code = RLE_FD;
                            /* fallthrough */
                        case RLE_FF:
                        case RLE_FE:
                        case RLE_FD:
                            num_lines = 257 - code - line;
                            if (num_lines <= 0)
                                return -1;
                            do_copy = 1;
                            break;
                        case RLE_FB:
                            if (*data_ptr >= last_ptr)
                                return -1;
                            code = *(*data_ptr)++;
                            rle_blocks = (code & 0x1F) - 1;
                            if (code >= 64 || rle_blocks < 0)
                                return -1;
                            skip_flag = code & 0x20;
                            num_lines = 4 - line;
                            if (mode >= 10 || cell->mv_ptr || !skip_flag)
                                do_copy = 1;
                            break;
                        case RLE_F9:
                            skip_flag = 1;
                            rle_blocks = 1;
                            /* fallthrough */
                        case RLE_FA:
                            if (line != 0)
                                return -1;
                            num_lines = 4;
                            if (cell->mv_ptr)
                                do_copy = 1;
                            break;
                        default:
                            return -1;
                        }

                        if (do_copy) {
                            if (mode <= 4) {
                                copy_block4(dst, ref, pitch, num_lines << v_zoom);
                            } else if (mode == 10 && !cell->mv_ptr) {
                                uint64_t pix64 = rd64(ref);
                                if (is_top) {
                                    pix64 = replicate64(pix64);
                                    fill_64(dst + pitch, pix64, (num_lines << 1) - 1, pitch);
                                    avg_64(dst, ref, dst + pitch);
                                } else {
                                    fill_64(dst, pix64, num_lines << 1, pitch);
                                }
                            }
                        }
                    }

                    line += num_lines;
                    ref  += pitch * (num_lines << v_zoom);
                    dst  += pitch * (num_lines << v_zoom);
                }
            }

            block     += 4 << h_zoom;
            ref_block += 4 << h_zoom;
        }
        ref_block += blk_row_offset;
        block     += blk_row_offset;
    }
    return 0;
}

static int decode_cell(Iv32Decoder *ctx, Iv32Plane *plane, Iv32Cell *cell,
                       const uint8_t *data_ptr, const uint8_t *last_ptr)
{
    if (data_ptr >= last_ptr)
        return -1;

    const uint8_t *data_start = data_ptr;
    uint8_t code = *data_ptr++;
    int mode = code >> 4;
    int vq_index = code & 0x0F;

    int offset = (cell->ypos << 2) * plane->pitch + (cell->xpos << 2);
    uint8_t *block = plane->pixels[ctx->buf_sel] + offset;
    uint8_t *ref_block = NULL;

    if (!cell->mv_ptr) {
        ref_block = block - plane->pitch;
    } else if (mode >= 10) {
        if (copy_cell(ctx, plane, cell) < 0)
            return -1;
    } else {
        int mv_y = cell->mv_ptr[0];
        int mv_x = cell->mv_ptr[1];
        if ((cell->ypos << 2) + mv_y < -1 || (cell->xpos << 2) + mv_x < 0 ||
            ((cell->ypos + cell->height) << 2) + mv_y > plane->height ||
            ((cell->xpos + cell->width) << 2) + mv_x > plane->width)
            return -1;
        ref_block = plane->pixels[ctx->buf_sel ^ 1] + offset + mv_y * plane->pitch + mv_x;
    }

    int prim_idx, sec_idx;
    if (mode == 1 || mode == 4) {
        uint8_t ac = ctx->alt_quant[vq_index];
        prim_idx = (ac >> 4) + ctx->cb_offset;
        sec_idx  = (ac & 0x0F) + ctx->cb_offset;
    } else {
        vq_index += ctx->cb_offset;
        prim_idx = sec_idx = vq_index;
    }

    if (prim_idx >= 24 || sec_idx >= 24)
        return -1;

    const VqTable *delta[2] = { &g_vq[sec_idx], &g_vq[prim_idx] };
    int swap_quads[2] = { sec_idx >= 16, prim_idx >= 16 };

    if (vq_index >= 8 && ref_block) {
        int row_w = cell->width << 2;
        for (int x = 0; x < row_w; ++x)
            ref_block[x] = g_requant[vq_index & 7][ref_block[x] & 127];
    }

    int err = -1;
    switch (mode) {
    case 0:
    case 1:
    case 3:
    case 4:
        if (mode >= 3 && cell->mv_ptr)
            return -1;
        err = decode_cell_data(cell, block, ref_block, plane->pitch,
                               0, mode >= 3, mode, delta, swap_quads,
                               &data_ptr, last_ptr);
        break;
    case 10:
    case 11:
        if (mode == 10 && !cell->mv_ptr) {
            err = decode_cell_data(cell, block, ref_block, plane->pitch,
                                   1, 1, mode, delta, swap_quads,
                                   &data_ptr, last_ptr);
        } else {
            if (mode == 11 && !cell->mv_ptr)
                return -1;
            err = decode_cell_data(cell, block, block, plane->pitch,
                                   mode == 10, 1, mode, delta, swap_quads,
                                   &data_ptr, last_ptr);
        }
        break;
    default:
        return -1;
    }

    if (err < 0)
        return -1;
    return (int)(data_ptr - data_start);
}

static inline int split_dim(int size)
{
    return (size > 2) ? (((size + 2) >> 2) << 1) : 1;
}

static void resync_bits(Iv32Decoder *ctx)
{
    if (ctx->need_resync && !(ctx->br.pos & 7)) {
        ctx->br.pos += ctx->skip_bits;
        ctx->skip_bits = 0;
        ctx->need_resync = 0;
    }
}

static int parse_bintree(Iv32Decoder *ctx, Iv32Plane *plane, int code,
                         Iv32Cell *ref_cell, int depth, int strip_width)
{
    if (depth <= 0)
        return -1;

    Iv32Cell cur = *ref_cell;
    if (code == H_SPLIT) {
        cur.height = split_dim(ref_cell->height);
        ref_cell->ypos   += cur.height;
        ref_cell->height -= cur.height;
        if (ref_cell->height <= 0 || cur.height <= 0)
            return -1;
    } else if (code == V_SPLIT) {
        if (cur.width > strip_width)
            cur.width = ((cur.width <= (strip_width << 1)) ? 1 : 2) * strip_width;
        else
            cur.width = split_dim(ref_cell->width);
        ref_cell->xpos  += cur.width;
        ref_cell->width -= cur.width;
        if (ref_cell->width <= 0 || cur.width <= 0)
            return -1;
    }

    while (br_left(&ctx->br) >= 2) {
        resync_bits(ctx);
        code = (int)br_get2(&ctx->br);
        if (code == H_SPLIT || code == V_SPLIT) {
            if (parse_bintree(ctx, plane, code, &cur, depth - 1, strip_width) < 0)
                return -1;
        } else if (code == INTRA_NULL) {
            if (!cur.tree) {
                cur.mv_ptr = NULL;
                cur.tree   = 1;
            } else {
                resync_bits(ctx);
                int q = (int)br_get2(&ctx->br);
                if (q >= 2)
                    return -1;
                if (cur.xpos + cur.width > (plane->width >> 2) ||
                    cur.ypos + cur.height > (plane->height >> 2))
                    return -1;
                if (!cur.mv_ptr)
                    return -1;
                return copy_cell(ctx, plane, &cur);
            }
        } else { /* INTER_DATA */
            if (!cur.tree) {
                if (!ctx->need_resync)
                    ctx->next_cell_data = &ctx->br.buf[(ctx->br.pos + 7) >> 3];
                if (ctx->next_cell_data >= ctx->last_byte)
                    return -1;
                uint32_t mv_idx = *ctx->next_cell_data++;
                if (mv_idx >= ctx->num_vectors)
                    return -1;
                cur.mv_ptr = &ctx->mc_vectors[mv_idx << 1];
                cur.tree   = 1;
                ctx->skip_bits  += 8;
                ctx->need_resync = 1;
            } else {
                if (!ctx->need_resync)
                    ctx->next_cell_data = &ctx->br.buf[(ctx->br.pos + 7) >> 3];
                if (cur.xpos + cur.width > (plane->width >> 2) ||
                    cur.ypos + cur.height > (plane->height >> 2))
                    return -1;
                int used = decode_cell(ctx, plane, &cur, ctx->next_cell_data, ctx->last_byte);
                if (used < 0)
                    return -1;
                ctx->skip_bits  += used << 3;
                ctx->need_resync = 1;
                ctx->next_cell_data += used;
                return 0;
            }
        }
    }
    return -1;
}

static int decode_plane(Iv32Decoder *ctx, Iv32Plane *plane,
                        const uint8_t *data, int32_t data_size, int strip_width)
{
    if (data_size < 4)
        return -1;
    uint32_t nvecs = rd32(data);
    data += 4;
    data_size -= 4;
    if (nvecs > 256 || (int32_t)(nvecs * 2) > data_size)
        return -1;

    ctx->num_vectors = nvecs;
    ctx->mc_vectors  = nvecs ? (const int8_t *)data : NULL;
    br_init(&ctx->br, data + nvecs * 2, data_size - (int)(nvecs * 2));
    ctx->skip_bits   = 0;
    ctx->need_resync = 0;
    ctx->last_byte   = data + data_size;

    Iv32Cell root = { 0, 0, plane->width >> 2, plane->height >> 2, 0, NULL };
    return parse_bintree(ctx, plane, INTRA_NULL, &root, CELL_STACK_MAX, strip_width);
}

static int parse_headers(Iv32Decoder *ctx, const uint8_t *buf, size_t size)
{
    if (size < 32)
        return -1;

    uint32_t frame_num  = rd32(buf + 0);
    uint32_t word2      = rd32(buf + 4);
    uint32_t checksum   = rd32(buf + 8);
    uint32_t data_size  = rd32(buf + 12);
    if ((frame_num ^ word2 ^ data_size ^ 0x46524D48u) != checksum)
        return -1;

    const uint8_t *bs = buf + 16;
    if (rd16(bs + 0) != 32)
        return -1;

    ctx->frame_flags = rd16(bs + 2);
    uint32_t bs_bytes = (rd32(bs + 4) + 7u) >> 3;
    ctx->cb_offset = bs[8];
    if (bs_bytes == 16)
        return 1; /* sync frame */

    if (size < 64)
        return -1;

    if (bs_bytes > size - 16)
        bs_bytes = (uint32_t)(size - 16);
    ctx->data_size = bs_bytes;

    int height = (int)rd16(bs + 12);
    int width  = (int)rd16(bs + 14);
    if (width < 16 || width > IV32_MAX_W || height < 16 || height > IV32_MAX_H ||
        (width & 3) || (height & 3))
        return -1;

    if (width != ctx->width || height != ctx->height) {
        if (alloc_planes(ctx, width, height) < 0)
            return -1;
    }

    int32_t y_off = (int32_t)rd32(bs + 16);
    int32_t v_off = (int32_t)rd32(bs + 20);
    int32_t u_off = (int32_t)rd32(bs + 24);
    int32_t starts[3] = { y_off, v_off, u_off };
    int32_t ends[3];
    for (int j = 0; j < 3; ++j) {
        ends[j] = (int32_t)ctx->data_size;
        for (int i = 0; i < 3; ++i) {
            if (starts[i] < ends[j] && starts[i] > starts[j])
                ends[j] = starts[i];
        }
    }

    ctx->y_size = ends[0] - starts[0];
    ctx->v_size = ends[1] - starts[1];
    ctx->u_size = ends[2] - starts[2];

    if (y_off < 48 || v_off < 48 || u_off < 48 ||
        y_off >= (int32_t)ctx->data_size ||
        v_off >= (int32_t)ctx->data_size ||
        u_off >= (int32_t)ctx->data_size ||
        ctx->y_size <= 0 || ctx->v_size <= 0 || ctx->u_size <= 0)
        return -1;

    ctx->y_ptr = bs + y_off;
    ctx->v_ptr = bs + v_off;
    ctx->u_ptr = bs + u_off;
    ctx->alt_quant = bs + 32;

    if (ctx->frame_flags & (BS_8BIT_PEL | BS_MV_X_HALF | BS_MV_Y_HALF))
        return -1;

    return 0;
}

static inline uint8_t clamp_u8(int v)
{
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t)v;
}

static void convert_yuv410_to_bgra(const Iv32Decoder *ctx, uint32_t *dst, int stride_px)
{
    int w = ctx->width;
    int h = ctx->height;
    const uint8_t *yp = ctx->planes[0].pixels[ctx->buf_sel];
    const uint8_t *up = ctx->planes[1].pixels[ctx->buf_sel];
    const uint8_t *vp = ctx->planes[2].pixels[ctx->buf_sel];
    int y_pitch = ctx->planes[0].pitch;
    int u_pitch = ctx->planes[1].pitch;
    int v_pitch = ctx->planes[2].pitch;

    for (int y = 0; y < h; ++y) {
        const uint8_t *y_row = yp + y * y_pitch;
        const uint8_t *u_row = up + (y >> 2) * u_pitch;
        const uint8_t *v_row = vp + (y >> 2) * v_pitch;
        uint32_t *out = dst + y * stride_px;
        for (int x = 0; x < w; ++x) {
            int Y = ((y_row[x] & 0x7F) << 1);
            int U = ((u_row[x >> 2] & 0x7F) << 1);
            int V = ((v_row[x >> 2] & 0x7F) << 1);

            /* BT.601 limited-range -> RGB (совпадает с YUV410P -> BGRA в Indeo 3) */
            int c = Y - 16;
            int d = U - 128;
            int e = V - 128;
            uint32_t r = clamp_u8((298 * c + 409 * e + 128) >> 8);
            uint32_t g = clamp_u8((298 * c - 100 * d - 208 * e + 128) >> 8);
            uint32_t b = clamp_u8((298 * c + 516 * d + 128) >> 8);
            out[x] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
    }
}

Iv32Decoder *iv32_create(void)
{
    init_requant_table();
    return (Iv32Decoder *)calloc(1, sizeof(Iv32Decoder));
}

void iv32_destroy(Iv32Decoder *dec)
{
    if (!dec)
        return;
    free_planes(dec);
    free(dec);
}

int iv32_decode_frame(Iv32Decoder *dec, const uint8_t *data, size_t size,
                      uint32_t *out_bgra, int dst_stride_px,
                      int *out_w, int *out_h)
{
    if (!dec || !data || !out_bgra)
        return -1;

    int hdr = parse_headers(dec, data, size);
    if (hdr < 0)
        return -1;
    if (hdr > 0) {
        if (out_w) *out_w = dec->width;
        if (out_h) *out_h = dec->height;
        return 0;
    }

    dec->buf_sel = (uint8_t)((dec->frame_flags >> BS_BUFFER_SHIFT) & 1u);

    if (decode_plane(dec, &dec->planes[0], dec->y_ptr, dec->y_size, 40) < 0)
        return -1;
    if (decode_plane(dec, &dec->planes[1], dec->u_ptr, dec->u_size, 10) < 0)
        return -1;
    if (decode_plane(dec, &dec->planes[2], dec->v_ptr, dec->v_size, 10) < 0)
        return -1;

    convert_yuv410_to_bgra(dec, out_bgra, dst_stride_px);
    if (out_w) *out_w = dec->width;
    if (out_h) *out_h = dec->height;
    return 1;
}
