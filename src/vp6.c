/* VP6 decoder and tables from On2, VP6 Bitstream & Decoder Specification v1.02:
 * http://multimedia.cx/mirror/vp6_format.pdf
 * Ambiguities were resolved using synthetic streams and black-box decoder comparisons. */
#include "vp6.h"

#include <stdlib.h>
#include <string.h>

enum { M_NO_MV = 0, M_INTRA, M_PLUS_MV, M_NEAREST, M_NEAR, M_GOLDEN, M_GOLD_MV, M_4MV, M_GOLD_NEAREST, M_GOLD_NEAR };
enum { REF_INTRA = 0, REF_PREV = 1, REF_GOLD = 2 };

/* ------------------------------------------------------------------ tables (spec) */
static const uint8_t baseline_xmit[3][20] = {
    { 42, 69, 2, 1, 7, 1, 42, 44, 22, 6, 3, 1, 2, 0, 5, 1, 1, 0, 0, 0 },
    { 8, 229, 1, 1, 8, 0, 0, 0, 0, 0, 2, 1, 1, 0, 0, 0, 1, 1, 0, 0 },
    { 35, 122, 1, 1, 6, 1, 34, 46, 0, 0, 2, 1, 1, 0, 1, 0, 1, 1, 0, 0 }
};

static const uint8_t mode_vq[3][16][20] = {
    {
        { 9, 15, 32, 25, 7, 19, 9, 21, 1, 12, 14, 12, 3, 18, 14, 23, 3, 10, 0, 4 },
        { 48, 39, 1, 2, 11, 27, 29, 44, 7, 27, 1, 4, 0, 3, 1, 6, 1, 2, 0, 0 },
        { 21, 32, 1, 2, 4, 10, 32, 43, 6, 23, 2, 3, 1, 19, 1, 6, 12, 21, 0, 7 },
        { 69, 83, 0, 0, 0, 2, 10, 29, 3, 12, 0, 1, 0, 3, 0, 3, 2, 2, 0, 0 },
        { 11, 20, 1, 4, 18, 36, 43, 48, 13, 35, 0, 2, 0, 5, 3, 12, 1, 2, 0, 0 },
        { 70, 44, 0, 1, 2, 10, 37, 46, 8, 26, 0, 2, 0, 2, 0, 2, 0, 1, 0, 0 },
        { 8, 15, 0, 1, 8, 21, 74, 53, 22, 42, 0, 1, 0, 2, 0, 3, 1, 2, 0, 0 },
        { 141, 42, 0, 0, 1, 4, 11, 24, 1, 11, 0, 1, 0, 1, 0, 2, 0, 0, 0, 0 },
        { 8, 19, 4, 10, 24, 45, 21, 37, 9, 29, 0, 3, 1, 7, 11, 25, 0, 2, 0, 1 },
        { 46, 42, 0, 1, 2, 10, 54, 51, 10, 30, 0, 2, 0, 2, 0, 1, 0, 1, 0, 0 },
        { 28, 32, 0, 0, 3, 10, 75, 51, 14, 33, 0, 1, 0, 2, 0, 1, 1, 2, 0, 0 },
        { 100, 46, 0, 1, 3, 9, 21, 37, 5, 20, 0, 1, 0, 2, 1, 2, 0, 1, 0, 0 },
        { 27, 29, 0, 1, 9, 25, 53, 51, 12, 34, 0, 1, 0, 3, 1, 5, 0, 2, 0, 0 },
        { 80, 38, 0, 0, 1, 4, 69, 33, 5, 16, 0, 1, 0, 1, 0, 0, 0, 1, 0, 0 },
        { 16, 20, 0, 0, 2, 8, 104, 49, 15, 33, 0, 1, 0, 1, 0, 1, 1, 1, 0, 0 },
        { 194, 16, 0, 0, 1, 1, 1, 9, 1, 3, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0 }
    },
    {
        { 41, 22, 1, 0, 1, 31, 0, 0, 0, 0, 0, 1, 1, 7, 0, 1, 98, 25, 4, 10 },
        { 123, 37, 6, 4, 1, 27, 0, 0, 0, 0, 5, 8, 1, 7, 0, 1, 12, 10, 0, 2 },
        { 26, 14, 14, 12, 0, 24, 0, 0, 0, 0, 55, 17, 1, 9, 0, 36, 5, 7, 1, 3 },
        { 209, 5, 0, 0, 0, 27, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0, 0, 0 },
        { 2, 5, 4, 5, 0, 121, 0, 0, 0, 0, 0, 3, 2, 4, 1, 4, 2, 2, 0, 1 },
        { 175, 5, 0, 1, 0, 48, 0, 0, 0, 0, 0, 2, 0, 1, 0, 2, 0, 1, 0, 0 },
        { 83, 5, 2, 3, 0, 102, 0, 0, 0, 0, 1, 3, 0, 2, 0, 1, 0, 0, 0, 0 },
        { 233, 6, 0, 0, 0, 8, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 1, 0, 0 },
        { 34, 16, 112, 21, 1, 28, 0, 0, 0, 0, 6, 8, 1, 7, 0, 3, 2, 5, 0, 2 },
        { 159, 35, 2, 2, 0, 25, 0, 0, 0, 0, 3, 6, 0, 5, 0, 1, 4, 4, 0, 1 },
        { 75, 39, 5, 7, 2, 48, 0, 0, 0, 0, 3, 11, 2, 16, 1, 4, 7, 10, 0, 2 },
        { 212, 21, 0, 1, 0, 9, 0, 0, 0, 0, 1, 2, 0, 2, 0, 0, 2, 2, 0, 0 },
        { 4, 2, 0, 0, 0, 172, 0, 0, 0, 0, 0, 1, 0, 2, 0, 0, 2, 0, 0, 0 },
        { 187, 22, 1, 1, 0, 17, 0, 0, 0, 0, 3, 6, 0, 4, 0, 1, 4, 4, 0, 1 },
        { 133, 6, 1, 2, 1, 70, 0, 0, 0, 0, 0, 2, 0, 4, 0, 3, 1, 1, 0, 0 },
        { 251, 1, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }
    },
    {
        { 2, 3, 2, 3, 0, 2, 0, 2, 0, 0, 11, 4, 1, 4, 0, 2, 3, 2, 0, 4 },
        { 49, 46, 3, 4, 7, 31, 42, 41, 0, 0, 2, 6, 1, 7, 1, 4, 2, 4, 0, 1 },
        { 26, 25, 1, 1, 2, 10, 67, 39, 0, 0, 1, 1, 0, 14, 0, 2, 31, 26, 1, 6 },
        { 103, 46, 1, 2, 2, 10, 33, 42, 0, 0, 1, 4, 0, 3, 0, 1, 1, 3, 0, 0 },
        { 14, 31, 9, 13, 14, 54, 22, 29, 0, 0, 2, 6, 4, 18, 6, 13, 1, 5, 0, 1 },
        { 85, 39, 0, 0, 1, 9, 69, 40, 0, 0, 0, 1, 0, 3, 0, 1, 2, 3, 0, 0 },
        { 31, 28, 0, 0, 3, 14, 130, 34, 0, 0, 0, 1, 0, 3, 0, 1, 3, 3, 0, 1 },
        { 171, 25, 0, 0, 1, 5, 25, 21, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0 },
        { 17, 21, 68, 29, 6, 15, 13, 22, 0, 0, 6, 12, 3, 14, 4, 10, 1, 7, 0, 3 },
        { 51, 39, 0, 1, 2, 12, 91, 44, 0, 0, 0, 2, 0, 3, 0, 1, 2, 3, 0, 1 },
        { 81, 25, 0, 0, 2, 9, 106, 26, 0, 0, 0, 1, 0, 1, 0, 1, 1, 1, 0, 0 },
        { 140, 37, 0, 1, 1, 8, 24, 33, 0, 0, 1, 2, 0, 2, 0, 1, 1, 2, 0, 0 },
        { 14, 23, 1, 3, 11, 53, 90, 31, 0, 0, 0, 3, 1, 5, 2, 6, 1, 2, 0, 0 },
        { 123, 29, 0, 0, 1, 7, 57, 30, 0, 0, 0, 1, 0, 1, 0, 1, 0, 1, 0, 0 },
        { 13, 14, 0, 0, 4, 20, 175, 20, 0, 0, 0, 1, 0, 1, 0, 1, 1, 1, 0, 0 },
        { 202, 23, 0, 0, 1, 3, 2, 9, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0, 0, 0 }
    }
};

static const uint8_t zigzag_raster[64] = { 0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };

static const uint8_t coeff_band_upd_prob[64] = { 0, 132, 132, 159, 153, 151, 161, 170, 164, 162, 136, 110, 103, 114, 129, 118, 124, 125, 132, 136, 114, 110, 142, 135, 134, 123, 143, 126, 153, 183, 166, 161, 171, 180, 179, 164, 203, 218, 225, 217, 215, 206, 203, 217, 229, 241, 248, 243, 253, 255, 253, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 };

static const uint8_t dc_upd_prob[2][11] = {
    { 146, 255, 181, 207, 232, 243, 238, 251, 244, 250, 249 },
    { 179, 255, 214, 240, 250, 255, 244, 255, 255, 255, 255 }
};

static const int16_t dc_node_eq[5][3][2] = {
    {
        { 122, 133 },
        { 133, 51 },
        { 142, -16 }
    },
    {
        { 0, 1 },
        { 0, 1 },
        { 0, 1 }
    },
    {
        { 78, 171 },
        { 169, 71 },
        { 221, -30 }
    },
    {
        { 139, 117 },
        { 214, 44 },
        { 246, -3 }
    },
    {
        { 168, 79 },
        { 210, 38 },
        { 203, 17 }
    }
};

static const uint8_t ac_upd_prob[3][2][6][11] = {
    {
        {
            { 227, 246, 230, 247, 244, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 209, 231, 231, 249, 249, 253, 255, 255, 255 },
            { 255, 255, 225, 242, 241, 251, 253, 255, 255, 255, 255 },
            { 255, 255, 241, 253, 252, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 248, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 }
        },
        {
            { 240, 255, 248, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 240, 253, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 }
        }
    },
    {
        {
            { 206, 203, 227, 239, 247, 255, 253, 255, 255, 255, 255 },
            { 207, 199, 220, 236, 243, 252, 252, 255, 255, 255, 255 },
            { 212, 219, 230, 243, 244, 253, 252, 255, 255, 255, 255 },
            { 236, 237, 247, 252, 253, 255, 255, 255, 255, 255, 255 },
            { 240, 240, 248, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 }
        },
        {
            { 230, 233, 249, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 238, 238, 250, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 248, 251, 255, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 }
        }
    },
    {
        {
            { 225, 239, 227, 231, 244, 253, 243, 255, 255, 253, 255 },
            { 232, 234, 224, 228, 242, 249, 242, 252, 251, 251, 255 },
            { 235, 249, 238, 240, 251, 255, 249, 255, 253, 253, 255 },
            { 249, 253, 251, 250, 255, 255, 255, 255, 255, 255, 255 },
            { 251, 250, 249, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 }
        },
        {
            { 243, 244, 250, 250, 255, 255, 255, 255, 255, 255, 255 },
            { 249, 248, 250, 253, 255, 255, 255, 255, 255, 255, 255 },
            { 253, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 },
            { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 }
        }
    }
};

static const uint8_t zrl_upd_prob[2][14] = {
    { 219, 246, 238, 249, 232, 239, 249, 255, 248, 253, 239, 244, 241, 248 },
    { 198, 232, 251, 253, 219, 241, 253, 255, 248, 249, 244, 238, 251, 255 }
};

static const uint8_t zrl_default[2][14] = {
    { 198, 197, 196, 146, 198, 204, 169, 142, 130, 136, 149, 149, 191, 249 },
    { 135, 201, 181, 154, 98, 117, 132, 126, 146, 169, 184, 240, 246, 254 }
};

static const uint16_t dc_quant[64] = { 188, 188, 188, 188, 180, 172, 172, 172, 172, 172, 168, 164, 164, 160, 160, 160, 160, 140, 140, 140, 140, 132, 132, 132, 132, 128, 128, 128, 108, 108, 104, 104, 100, 100, 96, 96, 92, 92, 76, 76, 76, 76, 72, 72, 68, 64, 64, 64, 64, 64, 60, 44, 44, 44, 40, 40, 36, 32, 28, 20, 12, 12, 8, 8 };

static const uint16_t ac_quant[64] = { 376, 368, 360, 352, 344, 328, 312, 296, 280, 264, 248, 232, 216, 212, 208, 204, 200, 196, 192, 188, 184, 180, 176, 172, 168, 160, 156, 148, 144, 140, 136, 132, 128, 124, 120, 116, 112, 108, 104, 100, 96, 92, 88, 84, 80, 76, 72, 68, 64, 60, 56, 52, 48, 44, 40, 36, 32, 28, 24, 20, 16, 12, 8, 4 };

static const uint8_t lf_limit[64] __attribute__((unused)) = { 30, 25, 20, 20, 15, 15, 14, 14, 13, 13, 12, 12, 11, 11, 10, 10, 9, 9, 8, 8, 7, 7, 7, 7, 6, 6, 6, 6, 5, 5, 5, 5, 4, 4, 4, 4, 3, 3, 3, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1 };

static const int16_t bicubic_set[17][8][4] = {
    {
        { 0, 128, 0, 0 },
        { -3, 122, 9, 0 },
        { -4, 109, 24, -1 },
        { -5, 91, 45, -3 },
        { -4, 68, 68, -4 },
        { -3, 45, 91, -5 },
        { -1, 24, 109, -4 },
        { 0, 9, 122, -3 }
    },
    {
        { 0, 128, 0, 0 },
        { -4, 124, 9, -1 },
        { -5, 110, 25, -2 },
        { -6, 91, 46, -3 },
        { -5, 69, 69, -5 },
        { -3, 46, 91, -6 },
        { -2, 25, 110, -5 },
        { -1, 9, 124, -4 }
    },
    {
        { 0, 128, 0, 0 },
        { -4, 123, 10, -1 },
        { -6, 110, 26, -2 },
        { -7, 92, 47, -4 },
        { -6, 70, 70, -6 },
        { -4, 47, 92, -7 },
        { -2, 26, 110, -6 },
        { -1, 10, 123, -4 }
    },
    {
        { 0, 128, 0, 0 },
        { -5, 124, 10, -1 },
        { -7, 110, 27, -2 },
        { -7, 91, 48, -4 },
        { -6, 70, 70, -6 },
        { -4, 48, 92, -8 },
        { -2, 27, 110, -7 },
        { -1, 10, 124, -5 }
    },
    {
        { 0, 128, 0, 0 },
        { -6, 124, 11, -1 },
        { -8, 111, 28, -3 },
        { -8, 92, 49, -5 },
        { -7, 71, 71, -7 },
        { -5, 49, 92, -8 },
        { -3, 28, 111, -8 },
        { -1, 11, 124, -6 }
    },
    {
        { 0, 128, 0, 0 },
        { -6, 123, 12, -1 },
        { -9, 111, 29, -3 },
        { -9, 93, 50, -6 },
        { -8, 72, 72, -8 },
        { -6, 50, 93, -9 },
        { -3, 29, 111, -9 },
        { -1, 12, 123, -6 }
    },
    {
        { 0, 128, 0, 0 },
        { -7, 124, 12, -1 },
        { -10, 111, 30, -3 },
        { -10, 93, 51, -6 },
        { -9, 73, 73, -9 },
        { -6, 51, 93, -10 },
        { -3, 30, 111, -10 },
        { -1, 12, 124, -7 }
    },
    {
        { 0, 128, 0, 0 },
        { -7, 123, 13, -1 },
        { -11, 112, 31, -4 },
        { -11, 94, 52, -7 },
        { -10, 74, 74, -10 },
        { -7, 52, 94, -11 },
        { -4, 31, 112, -11 },
        { -1, 13, 123, -7 }
    },
    {
        { 0, 128, 0, 0 },
        { -8, 124, 13, -1 },
        { -12, 112, 32, -4 },
        { -12, 94, 53, -7 },
        { -10, 74, 74, -10 },
        { -7, 53, 94, -12 },
        { -4, 32, 112, -12 },
        { -1, 13, 124, -8 }
    },
    {
        { 0, 128, 0, 0 },
        { -9, 124, 14, -1 },
        { -13, 112, 33, -4 },
        { -13, 95, 54, -8 },
        { -11, 75, 75, -11 },
        { -8, 54, 95, -13 },
        { -4, 33, 112, -13 },
        { -1, 14, 124, -9 }
    },
    {
        { 0, 128, 0, 0 },
        { -9, 123, 15, -1 },
        { -14, 113, 34, -5 },
        { -14, 95, 55, -8 },
        { -12, 76, 76, -12 },
        { -8, 55, 95, -14 },
        { -5, 34, 112, -13 },
        { -1, 15, 123, -9 }
    },
    {
        { 0, 128, 0, 0 },
        { -10, 124, 15, -1 },
        { -14, 113, 34, -5 },
        { -15, 96, 56, -9 },
        { -13, 77, 77, -13 },
        { -9, 56, 96, -15 },
        { -5, 34, 113, -14 },
        { -1, 15, 124, -10 }
    },
    {
        { 0, 128, 0, 0 },
        { -10, 123, 16, -1 },
        { -15, 113, 35, -5 },
        { -16, 98, 56, -10 },
        { -14, 78, 78, -14 },
        { -10, 56, 98, -16 },
        { -5, 35, 113, -15 },
        { -1, 16, 123, -10 }
    },
    {
        { 0, 128, 0, 0 },
        { -11, 124, 17, -2 },
        { -16, 113, 36, -5 },
        { -17, 98, 57, -10 },
        { -14, 78, 78, -14 },
        { -10, 57, 98, -17 },
        { -5, 36, 113, -16 },
        { -2, 17, 124, -11 }
    },
    {
        { 0, 128, 0, 0 },
        { -12, 125, 17, -2 },
        { -17, 114, 37, -6 },
        { -18, 99, 58, -11 },
        { -15, 79, 79, -15 },
        { -11, 58, 99, -18 },
        { -6, 37, 114, -17 },
        { -2, 17, 125, -12 }
    },
    {
        { 0, 128, 0, 0 },
        { -12, 124, 18, -2 },
        { -18, 114, 38, -6 },
        { -19, 99, 59, -11 },
        { -16, 80, 80, -16 },
        { -11, 59, 99, -19 },
        { -6, 38, 114, -18 },
        { -2, 18, 124, -12 }
    },
    {
        { 0, 128, 0, 0 },
        { -4, 118, 16, -2 },
        { -7, 106, 34, -5 },
        { -8, 90, 53, -7 },
        { -8, 72, 72, -8 },
        { -7, 53, 90, -8 },
        { -5, 34, 106, -7 },
        { -2, 16, 118, -4 }
    }
};

static const uint8_t mv_short_default[2][7] = {
    { 225, 146, 172, 147, 214, 39, 156 },
    { 204, 170, 119, 235, 140, 230, 228 }
};

static const uint8_t mv_size_default[2][8] = {
    { 247, 210, 135, 68, 138, 220, 239, 246 },
    { 244, 184, 201, 44, 173, 221, 239, 253 }
};

static const uint8_t mv_is_short_upd[2] = { 237, 231 };

static const uint8_t mv_sign_upd[2] = { 246, 243 };

static const uint8_t mv_short_node_upd[2][7] = {
    { 253, 253, 254, 254, 254, 254, 254 },
    { 245, 253, 254, 254, 254, 254, 254 }
};

static const uint8_t mv_long_bit_upd[2][8] = {
    { 254, 254, 254, 254, 254, 250, 250, 252 },
    { 254, 254, 254, 254, 254, 251, 251, 254 }
};

static const uint8_t default_is_short[2] = { 162, 164 };
static const uint8_t default_sign[2] = { 128, 128 };

/* {row, col} macroblock offsets of the spatial neighbours searched for the Nearest / Near vectors */
static const int8_t near_off[12][2] = {
    { -1, 0 }, { 0, -1 }, { -1, -1 }, { -1, 1 }, { -2, 0 }, { 0, -2 },
    { -1, -2 }, { -2, -1 }, { -2, 1 }, { -1, 2 }, { -2, -2 }, { -2, 2 }
};

/* extra-bit probabilities (MSB first, sign handled separately with probability 128) */
static const uint8_t cat_prob[6][11] = {
    { 159 },
    { 165, 145 },
    { 173, 148, 140 },
    { 176, 155, 140, 135 },
    { 180, 157, 141, 134, 130 },
    { 254, 254, 243, 230, 196, 177, 153, 140, 133, 130, 129 }
};
static const uint8_t cat_bits[6] = { 1, 2, 3, 4, 5, 11 };
static const int cat_min[6] = { 5, 7, 11, 19, 35, 67 };

/* zig-zag position band (Table 16) of the default scan order */
static const uint8_t default_band_start[17] = { 1, 2, 5, 11, 13, 16, 20, 22, 27, 29, 35, 37, 43, 49, 54, 58, 64 };

/* AC probability band (Table 30) by position */
static uint8_t ac_band_of[64];
static int tables_ready;

static void init_tables(void)
{
    int i;
    if (tables_ready)
        return;
    for (i = 0; i < 64; i++)
        ac_band_of[i] = (uint8_t)(i <= 1 ? 0 : i <= 4 ? 1 : i <= 10 ? 2 : i <= 21 ? 3 : i <= 36 ? 4 : 5);
    tables_ready = 1;
}

/* ------------------------------------------------------------------ entropy decoders */
typedef struct {
    const uint8_t *p, *end;
    uint32_t value, range;
    int count;
    int over; /* bytes requested past the end of the partition */
} boolcoder;

static void bc_init(boolcoder *b, const uint8_t *p, const uint8_t *end)
{
    uint32_t v = 0;
    int i;
    for (i = 0; i < 4; i++)
        v = (v << 8) | (p < end ? *p++ : 0);
    b->value = v;
    b->range = 255;
    b->count = 8;
    b->p = p;
    b->end = end;
    b->over = 0;
}

static inline int bc_get(boolcoder *b, int prob)
{
    uint32_t split = 1 + (((b->range - 1) * (uint32_t)prob) >> 8);
    uint32_t big = split << 24;
    int bit;
    if (b->value < big) {
        b->range = split;
        bit = 0;
    } else {
        b->range -= split;
        b->value -= big;
        bit = 1;
    }
    if (b->range < 128) {
        int s = __builtin_clz(b->range) - 24;
        b->range <<= s;
        b->value <<= s;
        b->count -= s;
        if (b->count <= 0) {
            uint32_t by = 0;
            if (b->p < b->end)
                by = *b->p++;
            else
                b->over++;
            b->value |= by << (-b->count);
            b->count += 8;
        }
    }
    return bit;
}

static int bc_bits(boolcoder *b, int n)
{
    int v = 0;
    while (n-- > 0)
        v = (v << 1) | bc_get(b, 128);
    return v;
}

typedef struct {
    const uint8_t *p, *end;
    uint32_t bitpos;
} bitreader;

static int br_bit(bitreader *r)
{
    uint32_t byte = r->bitpos >> 3;
    int bit = 0;
    if (byte < (size_t)(r->end - r->p))
        bit = (r->p[byte] >> (7 - (r->bitpos & 7))) & 1;
    r->bitpos++;
    return bit;
}

static int br_bits(bitreader *r, int n)
{
    int v = 0;
    while (n-- > 0)
        v = (v << 1) | br_bit(r);
    return v;
}

/* ------------------------------------------------------------------ huffman trees (spec 7.2) */
typedef struct {
    int16_t sym[2 * 16];
    int16_t left[2 * 16], right[2 * 16];
    int root;
} hufftree;

static void huff_build(hufftree *t, const int *prob, int n)
{
    int order[32], nodes, i, k;
    int p[32];
    for (i = 0; i < n; i++) {
        p[i] = prob[i];
        order[i] = i;
        t->sym[i] = (int16_t)i;
        t->left[i] = t->right[i] = -1;
    }
    /* stable sort ascending by probability */
    for (i = 1; i < n; i++) {
        int o = order[i], j = i - 1;
        while (j >= 0 && (p[order[j]] > p[o] || p[order[j]] == p[o])) {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = o;
    }
    nodes = n;
    /* list holds node ids sorted ascending; repeatedly merge the two smallest */
    {
        int list[32], cnt = n;
        for (i = 0; i < n; i++)
            list[i] = order[i];
        while (cnt > 1) {
            int a = list[0], b = list[1], pos;
            t->sym[nodes] = -1;
            t->left[nodes] = (int16_t)a;
            t->right[nodes] = (int16_t)b;
            p[nodes] = p[a] + p[b];
            /* remove two, insert new before first node with prob >= new */
            for (i = 2; i < cnt; i++)
                list[i - 2] = list[i];
            cnt -= 2;
            pos = 0;
            while (pos < cnt && p[list[pos]] < p[nodes])
                pos++;
            for (k = cnt; k > pos; k--)
                list[k] = list[k - 1];
            list[pos] = nodes;
            cnt++;
            nodes++;
        }
        t->root = list[0];
    }
}

static int huff_decode(const hufftree *t, bitreader *r)
{
    int n = t->root;
    while (t->sym[n] < 0)
        n = br_bit(r) ? t->right[n] : t->left[n];
    return t->sym[n];
}

/* ------------------------------------------------------------------ decoder state */
typedef struct {
    int16_t x, y;
} mv_t;

typedef struct {
    uint8_t mode, ref;
    mv_t mv[4];
    mv_t mvmb; /* vector other macroblocks see */
} mbinfo;

struct vp6 {
    int mbw, mbh, w, h, cw, ch;
    uint8_t *fb[3][3]; /* frames: [cur/prev/gold slot][plane] */
    int cur, prev, gold;
    int have_key;
    int version, profile;

    uint8_t xmit[3][20];
    uint8_t mode_same[3][10];
    uint8_t mode_tree[3][10][9];
    uint8_t mv_is_short[2], mv_sign[2], mv_short[2][7], mv_size[2][8];
    uint8_t dc_prob[2][11];
    uint8_t dc_ctx[2][3][11];
    uint8_t ac_prob[2][3][6][11];
    uint8_t zrl[2][14];
    uint8_t band_of[64];
    uint8_t scan[64]; /* position -> raster index */
    hufftree dc_huff[2], ac_huff[3][2][4], zrl_huff[2];

    mbinfo *mbi;
    int16_t *dcv[3];
    uint8_t *dcref[3];
    uint8_t *dcnz[3];
    int dcstride[3], dcrows[3];
    int last_dc[3][3];
    int dc_run[2], ac1_run[2];

    int q, dcq, acq;
    int key, multistream, use_huffman;
    int refresh_golden, loop_filter, auto_select, bicubic, filt_var, filt_mvsize, alpha;
    boolcoder bc1, bc2;
    bitreader hr;
    vp6_frame_info info;
};

static void free_buffers(vp6 *d)
{
    int i, j;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            free(d->fb[i][j]);
            d->fb[i][j] = NULL;
        }
        free(d->dcv[i]);
        free(d->dcref[i]);
        free(d->dcnz[i]);
        d->dcv[i] = NULL;
        d->dcref[i] = d->dcnz[i] = NULL;
    }
    free(d->mbi);
    d->mbi = NULL;
}

static int alloc_buffers(vp6 *d, int mbw, int mbh)
{
    int i, j;
    free_buffers(d);
    d->mbw = mbw;
    d->mbh = mbh;
    d->w = mbw * 16;
    d->h = mbh * 16;
    d->cw = d->w / 2;
    d->ch = d->h / 2;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            size_t sz = j == 0 ? (size_t)d->w * d->h : (size_t)d->cw * d->ch;
            d->fb[i][j] = (uint8_t *)malloc(sz);
            if (!d->fb[i][j])
                return -1;
            memset(d->fb[i][j], j == 0 ? 0 : 128, sz);
        }
    }
    for (j = 0; j < 3; j++) {
        int bw = j == 0 ? mbw * 2 : mbw, bh = j == 0 ? mbh * 2 : mbh;
        d->dcstride[j] = bw + 1;
        d->dcrows[j] = bh + 1;
        d->dcv[j] = (int16_t *)calloc((size_t)(bw + 1) * (bh + 1), sizeof(int16_t));
        d->dcref[j] = (uint8_t *)calloc((size_t)(bw + 1) * (bh + 1), 1);
        d->dcnz[j] = (uint8_t *)calloc((size_t)(bw + 1) * (bh + 1), 1);
        if (!d->dcv[j] || !d->dcref[j] || !d->dcnz[j])
            return -1;
    }
    d->mbi = (mbinfo *)calloc((size_t)mbw * mbh, sizeof(mbinfo));
    if (!d->mbi)
        return -1;
    d->cur = 0;
    d->prev = 1;
    d->gold = 2;
    return 0;
}

vp6 *vp6_create(void)
{
    vp6 *d = (vp6 *)calloc(1, sizeof(*d));
    init_tables();
    return d;
}

void vp6_destroy(vp6 *d)
{
    if (!d)
        return;
    free_buffers(d);
    free(d);
}

int vp6_width(const vp6 *d) { return d->w; }
int vp6_height(const vp6 *d) { return d->h; }
void vp6_get_info(const vp6 *d, vp6_frame_info *info) { *info = d->info; }

const uint8_t *vp6_plane(const vp6 *d, int plane, int *stride)
{
    if (!d || plane < 0 || plane > 2 || !d->mbi)
        return NULL;
    if (stride)
        *stride = plane == 0 ? d->w : d->cw;
    /* the most recently decoded frame lives in the "prev" slot after a decode completes */
    return d->fb[d->prev][plane];
}

/* ------------------------------------------------------------------ probability setup */
static void rebuild_scan(vp6 *d)
{
    int band, i, k = 1;
    d->scan[0] = 0;
    for (band = 0; band < 16; band++)
        for (i = 1; i < 64; i++)
            if (d->band_of[i] == band && k < 64)
                d->scan[k++] = zigzag_raster[i];
    while (k < 64) /* corrupt band table: keep a valid permutation tail */
        d->scan[k] = zigzag_raster[k], k++;
}

static void default_scan(vp6 *d)
{
    int band, i;
    d->band_of[0] = 0;
    for (band = 0; band < 16; band++)
        for (i = default_band_start[band]; i < default_band_start[band + 1]; i++)
            d->band_of[i] = (uint8_t)band;
    rebuild_scan(d);
}

static void reset_probs(vp6 *d)
{
    memcpy(d->xmit, baseline_xmit, sizeof(d->xmit));
    memcpy(d->mv_is_short, default_is_short, 2);
    memcpy(d->mv_sign, default_sign, 2);
    memcpy(d->mv_short, mv_short_default, sizeof(d->mv_short));
    memcpy(d->mv_size, mv_size_default, sizeof(d->mv_size));
    memset(d->dc_prob, 128, sizeof(d->dc_prob));
    memset(d->ac_prob, 128, sizeof(d->ac_prob));
    memcpy(d->zrl, zrl_default, sizeof(d->zrl));
    default_scan(d);
}

static void build_mode_trees(vp6 *d)
{
    int k, i, j;
    for (k = 0; k < 3; k++) {
        for (i = 0; i < 10; i++) {
            uint32_t C[10], total = 0;
            uint8_t *t = d->mode_tree[k][i];
            for (j = 0; j < 10; j++) {
                C[j] = (i == j) ? 0 : 100u * d->xmit[k][j * 2];
                total += C[j];
            }

            {
                unsigned sa = d->xmit[k][i * 2 + 1], sb = d->xmit[k][i * 2];
                d->mode_same[k][i] = (uint8_t)(255 - 255u * sa / (1u + sa + sb));
            }
            t[0] = (uint8_t)(1 + 255u * (C[M_NO_MV] + C[M_PLUS_MV] + C[M_NEAREST] + C[M_NEAR]) / (1 + total));
            t[1] = (uint8_t)(1 + 255u * (C[M_NO_MV] + C[M_PLUS_MV]) /
                                     (1 + C[M_NO_MV] + C[M_PLUS_MV] + C[M_NEAREST] + C[M_NEAR]));
            t[2] = (uint8_t)(1 + 255u * (C[M_INTRA] + C[M_4MV]) /
                                     (1 + C[M_INTRA] + C[M_4MV] + C[M_GOLDEN] + C[M_GOLD_MV] + C[M_GOLD_NEAREST] +
                                      C[M_GOLD_NEAR]));
            t[3] = (uint8_t)(1 + 255u * C[M_NO_MV] / (1 + C[M_NO_MV] + C[M_PLUS_MV]));
            t[4] = (uint8_t)(1 + 255u * C[M_NEAREST] / (1 + C[M_NEAREST] + C[M_NEAR]));
            t[5] = (uint8_t)(1 + 255u * C[M_INTRA] / (1 + C[M_INTRA] + C[M_4MV]));
            t[6] = (uint8_t)(1 + 255u * (C[M_GOLDEN] + C[M_GOLD_MV]) /
                                     (1 + C[M_GOLDEN] + C[M_GOLD_MV] + C[M_GOLD_NEAREST] + C[M_GOLD_NEAR]));
            t[7] = (uint8_t)(1 + 255u * C[M_GOLDEN] / (1 + C[M_GOLDEN] + C[M_GOLD_MV]));
            t[8] = (uint8_t)(1 + 255u * C[M_GOLD_NEAREST] / (1 + C[M_GOLD_NEAREST] + C[M_GOLD_NEAR]));
        }
    }
}

static void build_dc_ctx(vp6 *d)
{
    int plane, i, node;
    for (plane = 0; plane < 2; plane++) {
        for (i = 0; i < 3; i++) {
            for (node = 0; node < 5; node++) {
                int t = ((d->dc_prob[plane][node] * dc_node_eq[node][i][0] + 128) >> 8) + dc_node_eq[node][i][1];
                d->dc_ctx[plane][i][node] = (uint8_t)(t > 255 ? 255 : t < 1 ? 1 : t);
            }
            for (node = 5; node < 11; node++)
                d->dc_ctx[plane][i][node] = d->dc_prob[plane][node];
        }
    }
}

/* Huffman leaf weights from a bool-coder node-probability tree.  Nodes are numbered in depth-first order;
 * child >= 0 is a node, child < 0 is leaf ~child.  The root weighs 256; each node splits its weight by its
 * probability (left share = w*p>>8), every share is at least 1. */
typedef struct {
    int8_t child[2];
} treenode;

/* token numbering: 0 ZERO, 1..4 ONE..FOUR, 5..10 CAT1..CAT6, 11 EOB */
static const treenode token_tree[11] = {
    { { 1, 2 } },       /* 0 ZERO_CONTEXT */
    { { ~11, ~0 } },    /* 1 EOB_CONTEXT */
    { { ~1, 3 } },      /* 2 ONE_CONTEXT */
    { { 4, 6 } },       /* 3 LOW_VALUE */
    { { ~2, 5 } },      /* 4 TWO */
    { { ~3, ~4 } },     /* 5 THREE */
    { { 7, 8 } },       /* 6 HIGH_LOW */
    { { ~5, ~6 } },     /* 7 CAT_ONE */
    { { 9, 10 } },      /* 8 CAT_THREEFOUR */
    { { ~7, ~8 } },     /* 9 CAT_THREE */
    { { ~9, ~10 } }     /* 10 CAT_FIVE */
};

/* zero run tree: leaves 0..7 = run 1..8, 8 = escape (run > 8) */
static const treenode zrl_tree[8] = {
    { { 1, 4 } },    /* 0 run>4 */
    { { 2, 3 } },    /* 1 run>2 */
    { { ~0, ~1 } },  /* 2 run>1 */
    { { ~2, ~3 } },  /* 3 run>3 */
    { { 5, ~8 } },   /* 4 run>8 */
    { { 6, 7 } },    /* 5 run>6 */
    { { ~4, ~5 } },  /* 6 run>5 */
    { { ~6, ~7 } }   /* 7 run>7 */
};

static void tree_weights(const treenode *t, int nnodes, const uint8_t *prob, int *leaf)
{
    int w[16], i, c;
    w[0] = 256;
    for (i = 0; i < nnodes; i++) {
        int a = (w[i] * prob[i]) >> 8, b = (w[i] * (255 - prob[i])) >> 8;
        int sh[2];
        sh[0] = a + !a;
        sh[1] = b + !b;
        for (c = 0; c < 2; c++) {
            int ch = t[i].child[c];
            if (ch >= 0)
                w[ch] = sh[c];
            else
                leaf[~ch] = sh[c];
        }
    }
}

static void build_huffman(vp6 *d)
{
    int plane, prec, band, h[12], i;
    for (plane = 0; plane < 2; plane++) {
        tree_weights(token_tree, 11, d->dc_prob[plane], h);
        huff_build(&d->dc_huff[plane], h, 12);
        for (prec = 0; prec < 3; prec++)
            for (band = 0; band < 4; band++) {
                tree_weights(token_tree, 11, d->ac_prob[plane][prec][band], h);
                huff_build(&d->ac_huff[prec][plane][band], h, 12);
            }
    }
    for (i = 0; i < 2; i++) {
        int z[9];
        tree_weights(zrl_tree, 8, d->zrl[i], z);
        huff_build(&d->zrl_huff[i], z, 9);
    }
}

static int prob7(boolcoder *b)
{
    int v = bc_bits(b, 7) << 1;
    return v ? v : 1;
}

/* mode probability and motion vector probability updates (inter frames only) */
static void parse_mode_updates(vp6 *d, boolcoder *b)
{
    int k, i;
    for (k = 0; k < 3; k++) {
        if (bc_get(b, 174)) {
            int which = bc_bits(b, 4);
            {
                int jj;
                for (jj = 0; jj < 20; jj++) /* vq pairs are stored the other way round than the baseline table */
                    d->xmit[k][jj] = mode_vq[k][which][jj ^ 1];
            }
        }
        if (bc_get(b, 254)) {
            for (i = 0; i < 20; i++) {
                if (bc_get(b, 205)) {
                    int sign = bc_get(b, 128), diff, v;
                    if (!bc_get(b, 171)) {
                        diff = bc_get(b, 83) ? 4 : 8;
                    } else if (!bc_get(b, 199)) {
                        if (bc_get(b, 140))
                            diff = 12;
                        else if (bc_get(b, 125))
                            diff = 16;
                        else if (bc_get(b, 104))
                            diff = 20;
                        else
                            diff = 24;
                    } else {
                        diff = bc_bits(b, 7) * 4;
                    }
                    /* set i adjusts the entry of the baseline pair order that is stored at i ^ 1 */
                    v = d->xmit[k][i ^ 1] + (sign ? -diff : diff);
                    d->xmit[k][i ^ 1] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
                }
            }
        }
    }
    build_mode_trees(d);
}

static void parse_mv_updates(vp6 *d, boolcoder *b)
{
    int c, i;
    for (c = 0; c < 2; c++) {
        if (bc_get(b, mv_is_short_upd[c]))
            { d->mv_is_short[c] = (uint8_t)prob7(b);  }
        if (bc_get(b, mv_sign_upd[c]))
            { d->mv_sign[c] = (uint8_t)prob7(b);  }
    }
    for (c = 0; c < 2; c++)
        for (i = 0; i < 7; i++)
            if (bc_get(b, mv_short_node_upd[c][i]))
                { d->mv_short[c][i] = (uint8_t)prob7(b);  }
    for (c = 0; c < 2; c++)
        for (i = 0; i < 8; i++)
            if (bc_get(b, mv_long_bit_upd[c][i]))
                { d->mv_size[c][i] = (uint8_t)prob7(b);  }
}

static void parse_coeff_updates(vp6 *d, boolcoder *b)
{
    int plane, node, prec, band, i;
    uint8_t def[11]; /* on intra frames a probability that is not updated takes the last updated value of the
                        same node index seen earlier in the scan of contexts (starts at 128) */
    int intra = d->key;

    memset(def, 128, sizeof(def));
    for (plane = 0; plane < 2; plane++)
        for (node = 0; node < 11; node++) {
            if (bc_get(b, dc_upd_prob[plane][node])) {
                def[node] = (uint8_t)prob7(b);
                d->dc_prob[plane][node] = def[node];
            } else if (intra) {
                d->dc_prob[plane][node] = def[node];
            }
        }
    if (bc_get(b, 128)) {
        for (i = 1; i < 64; i++)
            if (bc_get(b, coeff_band_upd_prob[i])) {
                d->band_of[i] = (uint8_t)bc_bits(b, 4);
            }
        rebuild_scan(d);
    } else {
        default_scan(d);
    }
    for (band = 0; band < 2; band++)
        for (node = 0; node < 14; node++)
            if (bc_get(b, zrl_upd_prob[band][node])) {
                d->zrl[band][node] = (uint8_t)prob7(b);
            }
    for (prec = 0; prec < 3; prec++)
        for (plane = 0; plane < 2; plane++)
            for (band = 0; band < 6; band++)
                for (node = 0; node < 11; node++) {
                    if (bc_get(b, ac_upd_prob[prec][plane][band][node])) {
                        def[node] = (uint8_t)prob7(b);
                        d->ac_prob[plane][prec][band][node] = def[node];
                    } else if (intra) {
                        d->ac_prob[plane][prec][band][node] = def[node];
                    }
                }
    build_dc_ctx(d);
    if (d->use_huffman)
        build_huffman(d);
}

/* ------------------------------------------------------------------ coefficient decoding */
static inline int clamp16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

/* Extra-bit value of a category token, then the sign. */
static int read_cat(boolcoder *b, int cat)
{
    int v = cat_min[cat], i, n = cat_bits[cat];
    for (i = 0; i < n; i++)
        v += bc_get(b, cat_prob[cat][i]) << (n - 1 - i);
    return v;
}

/* Walks the token tree below the "non zero" decision; returns the magnitude (>=1). */
static int read_value_bool(boolcoder *b, const uint8_t *p)
{
    if (!bc_get(b, p[2]))
        return 1;
    if (!bc_get(b, p[3])) {
        if (!bc_get(b, p[4]))
            return 2;
        return 3 + bc_get(b, p[5]);
    }
    if (!bc_get(b, p[6]))
        return read_cat(b, bc_get(b, p[7]));
    if (bc_get(b, p[8]))
        return read_cat(b, 4 + bc_get(b, p[10]));
    return read_cat(b, 2 + bc_get(b, p[9]));
}

static int read_zero_run_bool(boolcoder *b, const uint8_t *z)
{
    if (!bc_get(b, z[0])) {
        if (!bc_get(b, z[1]))
            return 1 + bc_get(b, z[2]);
        return 3 + bc_get(b, z[3]);
    }
    if (!bc_get(b, z[4])) {
        if (!bc_get(b, z[5]))
            return 5 + bc_get(b, z[6]);
        return 7 + bc_get(b, z[7]);
    }
    {
        int v = 0, i;
        for (i = 0; i < 6; i++)
            v += bc_get(b, z[8 + i]) << i;
        return v + 9;
    }
}

/* Decode one block's tokens with the arithmetic coder.  AC coefficients are stored dequantised in raster
 * order into coef[] (which must be zeroed); *dcres receives the DC residual (quantised units).
 * Returns the number of coded positions (1 = DC only). */
static int block_bool(vp6 *d, boolcoder *b, int plane, int ctx, int16_t *coef, int *dcres)
{
    const uint8_t *dp = d->dc_ctx[plane][ctx];
    int dc = 0, prec, pos;

    if (bc_get(b, dp[0])) {
        int v;
        if (!bc_get(b, dp[2])) {
            v = 1;
        } else if (!bc_get(b, dp[3])) {
            if (!bc_get(b, dp[4]))
                v = 2;
            else
                v = 3 + bc_get(b, dp[5]);
        } else if (!bc_get(b, dp[6])) {
            v = read_cat(b, bc_get(b, dp[7]));
        } else if (bc_get(b, dp[8])) {
            v = read_cat(b, 4 + bc_get(b, dp[10]));
        } else {
            v = read_cat(b, 2 + bc_get(b, dp[9]));
        }
        dc = bc_get(b, 128) ? -v : v;
    }
    *dcres = dc;
    prec = dc == 0 ? 0 : (dc == 1 || dc == -1) ? 1 : 2;
    pos = 1;
    while (pos < 64) {
        const uint8_t *pp = d->ac_prob[plane][prec][ac_band_of[pos]];
        int nonzero;
        nonzero = (pos > 1 && prec == 0) ? 1 : bc_get(b, pp[0]);
        if (!nonzero) {
            if (!bc_get(b, pp[1]))
                break; /* EOB */
            prec = 0;
            pos += read_zero_run_bool(b, d->zrl[pos > 5]);
        } else {
            int v = read_value_bool(b, pp);
            prec = v == 1 ? 1 : 2;
            if (bc_get(b, 128))
                v = -v;
            coef[d->scan[pos]] = (int16_t)clamp16(v * d->acq);
            pos++;
        }
    }
    return pos > 64 ? 64 : pos;
}

/* huffman partition: run lengths of "all zero" blocks (spec 13.4) */
static int read_eob_run(bitreader *r)
{
    int n = 1 + br_bits(r, 2);
    if (n == 3)
        n += br_bits(r, 2);
    else if (n == 4) {
        if (br_bit(r))
            n = 11 + br_bits(r, 6);
        else
            n = 7 + br_bits(r, 2);
    }
    return n;
}

static int read_value_huff(bitreader *r, int tok)
{
    int v = tok; /* ONE..FOUR */
    if (tok >= 5) {
        int cat = tok - 5;
        v = cat_min[cat] + br_bits(r, cat < 5 ? cat + 1 : 11);
    }
    return br_bit(r) ? -v : v;
}

static int block_huff(vp6 *d, bitreader *r, int plane, int dcctx_unused, int16_t *coef, int *dcres)
{
    int dc = 0, prec, pos;
    (void)dcctx_unused;
    if (d->dc_run[plane] > 0) {
        d->dc_run[plane]--;
    } else {
        int tok = huff_decode(&d->dc_huff[plane], r);
        if (tok == 0) {
            d->dc_run[plane] = read_eob_run(r) - 1;
        } else if (tok < 11) {
            dc = read_value_huff(r, tok);
        }
    }
    *dcres = dc;
    prec = dc == 0 ? 0 : (dc == 1 || dc == -1) ? 1 : 2;
    pos = 1;
    if (d->ac1_run[plane] > 0) {
        d->ac1_run[plane]--;
        return 1;
    }
    while (pos < 64) {
        int band = pos == 1 ? 0 : pos <= 4 ? 1 : pos <= 10 ? 2 : 3;
        int tok = huff_decode(&d->ac_huff[prec][plane][band], r);
        if (tok == 0) {
            int sym = huff_decode(&d->zrl_huff[pos > 5], r);
            prec = 0;
            pos += sym < 8 ? sym + 1 : 9 + br_bits(r, 6);
            continue;
        }
        if (tok == 11) {
            if (pos == 1)
                d->ac1_run[plane] = read_eob_run(r) - 1;
            break;
        }
        {
            int v = read_value_huff(r, tok);
            prec = (v > 1 || v < -1) ? 2 : 1;
            coef[d->scan[pos]] = (int16_t)clamp16(v * d->acq);
            pos++;
        }
    }
    return pos > 64 ? 64 : pos;
}

/* ------------------------------------------------------------------ inverse DCT (spec section 16) */
#define xC1S7 64277
#define xC2S6 60547
#define xC3S5 54491
#define xC4S4 46341
#define xC5S3 36410
#define xC6S2 25080
#define xC7S1 12785
#define MUL(c, x) ((int)(((int64_t)(c) * (int64_t)(x)) >> 16))

static void idct8(const int *ip, int step_in, int *op, int step_out, int shift)
{
    int rnd = shift ? 8 : 0;
    int A = MUL(xC1S7, ip[1 * step_in]) + MUL(xC7S1, ip[7 * step_in]);
    int B = MUL(xC7S1, ip[1 * step_in]) - MUL(xC1S7, ip[7 * step_in]);
    int C = MUL(xC3S5, ip[3 * step_in]) + MUL(xC5S3, ip[5 * step_in]);
    int D = MUL(xC3S5, ip[5 * step_in]) - MUL(xC5S3, ip[3 * step_in]);
    int Ad = MUL(xC4S4, A - C);
    int Bd = MUL(xC4S4, B - D);
    int Cd = A + C;
    int Dd = B + D;
    int E = MUL(xC4S4, ip[0] + ip[4 * step_in]);
    int F = MUL(xC4S4, ip[0] - ip[4 * step_in]);
    int G = MUL(xC2S6, ip[2 * step_in]) + MUL(xC6S2, ip[6 * step_in]);
    int H = MUL(xC6S2, ip[2 * step_in]) - MUL(xC2S6, ip[6 * step_in]);
    int Ed = E - G;
    int Gd = E + G;
    int Add = F + Ad;
    int Bdd = Bd - H;
    int Fd = F - Ad;
    int Hd = Bd + H;
    op[0 * step_out] = (Gd + Cd + rnd) >> shift;
    op[7 * step_out] = (Gd - Cd + rnd) >> shift;
    op[1 * step_out] = (Add + Hd + rnd) >> shift;
    op[2 * step_out] = (Add - Hd + rnd) >> shift;
    op[3 * step_out] = (Ed + Dd + rnd) >> shift;
    op[4 * step_out] = (Ed - Dd + rnd) >> shift;
    op[5 * step_out] = (Fd + Bdd + rnd) >> shift;
    op[6 * step_out] = (Fd - Bdd + rnd) >> shift;
}

static inline uint8_t clip8(int v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }

/* intra: out = clip(128 + idct), inter: out = clip(pred + idct); dst already holds the prediction */
static void idct_store(uint8_t *dst, int stride, const int16_t *coef, int ncoef, int intra)
{
    int x, y;
    if (ncoef <= 1) {
        int v = (MUL(xC4S4, MUL(xC4S4, coef[0])) + 8) >> 4;
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++)
                dst[y * stride + x] = clip8((intra ? 128 : dst[y * stride + x]) + v);
        return;
    }
    {
        int in[64], tmp[64], out[64];
        for (x = 0; x < 64; x++)
            in[x] = coef[x];
        for (y = 0; y < 8; y++)
            idct8(in + y * 8, 1, tmp + y * 8, 1, 0);
        for (x = 0; x < 8; x++)
            idct8(tmp + x, 8, out + x, 8, 4);
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++)
                dst[y * stride + x] = clip8((intra ? 128 : dst[y * stride + x]) + out[y * 8 + x]);
    }
}

/* ------------------------------------------------------------------ motion compensation */
/* Build the 8x8 prediction for a block at pixel (bx,by) from plane `ref` displaced by the vector
 * (mvx,mvy) given in 1/(1<<shift) pixel units.  Reference pixels outside the picture replicate the edge. */
static void mc_block(const vp6 *d, uint8_t *dst, int dstride, const uint8_t *ref, int pw, int ph, int bx, int by,
                     int mvx, int mvy, int shift)
{
    int mask = (1 << shift) - 1;
    int fx = mvx & mask, fy = mvy & mask;
    int ix = bx + (mvx >> shift), iy = by + (mvy >> shift);
    uint8_t tmp[16 * 16];
    const uint8_t *s;
    int sstride, x, y;
    int bicubic = 0;

    if (fx || fy) {
        if (d->profile == 3) {
            if (!d->auto_select) {
                bicubic = d->bicubic;
            } else {
                int mvthr = d->filt_mvsize > 0 ? (1 << (d->filt_mvsize - 1)) << 2 : ((127 >> 1) + 1) << 2;
                int ax = mvx < 0 ? -mvx : mvx, ay = mvy < 0 ? -mvy : mvy;
                /* chroma vectors are in 1/8 units: compare in quarter-pel luma terms */
                if (shift == 3) {
                    ax >>= 1;
                    ay >>= 1;
                }
                if (ax <= mvthr && ay <= mvthr) {
                    if (d->filt_var == 0) {
                        bicubic = 1;
                    } else {
                        int xs = 0, xxs = 0, row, col;
                        int cx = ix < 0 ? 0 : ix > pw - 8 ? pw - 8 : ix, cy = iy < 0 ? 0 : iy > ph - 8 ? ph - 8 : iy;
                        for (row = 0; row < 8; row += 2)
                            for (col = 0; col < 8; col += 2) {
                                int v = ref[(cy + row) * pw + cx + col];
                                xs += v;
                                xxs += v * v;
                            }
                        bicubic = (((xxs << 4) - xs * xs) >> 8) >= (d->filt_mvsize << 5) ? 1 : 0;
                    }
                }
            }
        }
    }

    /* source window: columns ix-1 .. ix+9, rows iy-1 .. iy+9 */
    if (ix - 1 >= 0 && iy - 1 >= 0 && ix + 10 <= pw && iy + 10 <= ph) {
        s = ref + iy * pw + ix;
        sstride = pw;
    } else {
        for (y = 0; y < 11; y++) {
            int sy = iy - 1 + y;
            sy = sy < 0 ? 0 : sy >= ph ? ph - 1 : sy;
            for (x = 0; x < 11; x++) {
                int sx = ix - 1 + x;
                sx = sx < 0 ? 0 : sx >= pw ? pw - 1 : sx;
                tmp[y * 16 + x] = ref[sy * pw + sx];
            }
        }
        s = tmp + 16 + 1;
        sstride = 16;
    }

    if (!fx && !fy) {
        for (y = 0; y < 8; y++)
            memcpy(dst + y * dstride, s + y * sstride, 8);
        return;
    }
    if (!bicubic) {
        int w1x = fx << (7 - shift), w0x = 128 - w1x, w1y = fy << (7 - shift), w0y = 128 - w1y;
        int mid[9 * 8];
        for (y = 0; y < 9; y++)
            for (x = 0; x < 8; x++)
                mid[y * 8 + x] = (s[y * sstride + x] * w0x + s[y * sstride + x + 1] * w1x + 64) >> 7;
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++)
                dst[y * dstride + x] = (uint8_t)((mid[y * 8 + x] * w0y + mid[(y + 1) * 8 + x] * w1y + 64) >> 7);
    } else {
        int ai = d->version == 8 ? d->alpha : 16;
        const int16_t *hx = bicubic_set[ai][fx << (3 - shift)];
        const int16_t *hy = bicubic_set[ai][fy << (3 - shift)];
        int mid[11 * 8];
        for (y = 0; y < 11; y++)
            for (x = 0; x < 8; x++) {
                const uint8_t *q = s + (y - 1) * sstride + x;
                mid[y * 8 + x] = clip8((q[-1] * hx[0] + q[0] * hx[1] + q[1] * hx[2] + q[2] * hx[3] + 64) >> 7);
            }
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++) {
                const int *q = mid + (y + 1) * 8 + x;
                dst[y * dstride + x] = clip8((q[-8] * hy[0] + q[0] * hy[1] + q[8] * hy[2] + q[16] * hy[3] + 64) >> 7);
            }
    }
}

/* ------------------------------------------------------------------ macroblock prediction info */
static int read_mv_comp(vp6 *d, boolcoder *b, int c)
{
    int v = 0;
    int flag = bc_get(b, d->mv_is_short[c]);
    int is_short = !flag;
    if (is_short) {
        const uint8_t *p = d->mv_short[c];
        if (bc_get(b, p[0])) {
            v += 4;
            if (bc_get(b, p[4])) {
                v += 2;
                v += bc_get(b, p[6]);
            } else {
                v += bc_get(b, p[5]);
            }
        } else if (bc_get(b, p[1])) {
            v += 2;
            v += bc_get(b, p[3]);
        } else {
            v = bc_get(b, p[2]);
        }
    } else {
        const uint8_t *p = d->mv_size[c];
        v = bc_get(b, p[0]);
        v += bc_get(b, p[1]) << 1;
        v += bc_get(b, p[2]) << 2;
        v += bc_get(b, p[7]) << 7;
        v += bc_get(b, p[6]) << 6;
        v += bc_get(b, p[5]) << 5;
        v += bc_get(b, p[4]) << 4;
        if (v & 0xf0)
            v += bc_get(b, p[3]) << 3;
        else
            v += 8;
    }
    if (v && bc_get(b, d->mv_sign[c])) /* the sign bit is only present for non-zero components */
        v = -v;
    return v;
}

/* Scan the 12 neighbours for the first two non-zero vectors that use reference `ref`.
 * Returns how many were found; *pos is the list position of the first one. */
static int find_near(const vp6 *d, int mbx, int mby, int ref, mv_t *nearest, mv_t *near, int *pos)
{
    int i, n = 0;
    nearest->x = nearest->y = near->x = near->y = 0;
    *pos = 99;
    for (i = 0; i < 12; i++) {
        int r = mby + near_off[i][0], c = mbx + near_off[i][1];
        const mbinfo *m;
        if (r < 0 || c < 0 || c >= d->mbw)
            continue;
        m = &d->mbi[r * d->mbw + c];
        if (m->ref != ref || (m->mvmb.x == 0 && m->mvmb.y == 0))
            continue;
        if (n == 0) {
            *nearest = m->mvmb;
            *pos = i;
            n = 1;
        } else if (m->mvmb.x != nearest->x || m->mvmb.y != nearest->y) {
            *near = m->mvmb;
            n = 2;
            break;
        }
    }
    return n;
}

static int decode_mode(const vp6 *d, boolcoder *b, int k, int last)
{
    const uint8_t *s;
    if (bc_get(b, d->mode_same[k][last]))
        return last;
    s = d->mode_tree[k][last];
    if (bc_get(b, s[0])) {
        if (bc_get(b, s[2])) {
            if (bc_get(b, s[6]))
                return bc_get(b, s[8]) ? M_GOLD_NEAR : M_GOLD_NEAREST;
            return bc_get(b, s[7]) ? M_GOLD_MV : M_GOLDEN;
        }
        return bc_get(b, s[5]) ? M_4MV : M_INTRA;
    }
    if (bc_get(b, s[1]))
        return bc_get(b, s[4]) ? M_NEAR : M_NEAREST;
    return bc_get(b, s[3]) ? M_PLUS_MV : M_NO_MV;
}

static void read_new_mv(vp6 *d, boolcoder *b, mv_t base, mv_t *out)
{
    int dx = read_mv_comp(d, b, 0);
    int dy = read_mv_comp(d, b, 1);
    out->x = (int16_t)(base.x + dx);
    out->y = (int16_t)(base.y + dy);
}

static void parse_mb_pred(vp6 *d, boolcoder *b, int mbx, int mby, int *last)
{
    mbinfo *mb = &d->mbi[mby * d->mbw + mbx];
    mv_t nearest, near, gn, gnr, base, zero = { 0, 0 };
    int pos, gpos, n, gcount, k, mode, i;

    n = find_near(d, mbx, mby, REF_PREV, &nearest, &near, &pos);
    k = n == 0 ? 1 : n == 1 ? 2 : 0; /* row order validated against reference output */
    mode = decode_mode(d, b, k, *last);
    *last = mode;
    mb->mode = (uint8_t)mode;
    mb->ref = REF_PREV;
    for (i = 0; i < 4; i++)
        mb->mv[i] = zero;
    mb->mvmb = zero;
    base = pos < 2 ? nearest : zero;
    switch (mode) {
    case M_NO_MV:
        break;
    case M_INTRA:
        mb->ref = REF_INTRA;
        break;
    case M_PLUS_MV:
        read_new_mv(d, b, base, &mb->mv[0]);
        mb->mvmb = mb->mv[0];
        break;
    case M_NEAREST:
        mb->mv[0] = mb->mvmb = nearest;
        break;
    case M_NEAR:
        mb->mv[0] = mb->mvmb = near;
        break;
    case M_GOLDEN:
        mb->ref = REF_GOLD;
        break;
    case M_GOLD_MV:
    case M_GOLD_NEAREST:
    case M_GOLD_NEAR:
        mb->ref = REF_GOLD;
        gcount = find_near(d, mbx, mby, REF_GOLD, &gn, &gnr, &gpos);
        (void)gcount;
        if (mode == M_GOLD_NEAREST) {
            mb->mv[0] = gn;
        } else if (mode == M_GOLD_NEAR) {
            mb->mv[0] = gnr;
        } else {
            mv_t gbase = gpos < 2 ? gn : zero;
            read_new_mv(d, b, gbase, &mb->mv[0]);
        }
        mb->mvmb = mb->mv[0];
        break;
    case M_4MV: {
        int bm[4];
        for (i = 0; i < 4; i++)
            bm[i] = bc_bits(b, 2);
        for (i = 0; i < 4; i++) {
            switch (bm[i]) {
            case 0:
                mb->mv[i] = zero;
                break;
            case 1:
                read_new_mv(d, b, base, &mb->mv[i]);
                break;
            case 2:
                mb->mv[i] = nearest;
                break;
            default:
                mb->mv[i] = near;
                break;
            }
        }
        mb->mvmb = mb->mv[3];
        break;
    }
    }
}

/* ------------------------------------------------------------------ frame decode */
static int dc_predict(vp6 *d, int plane, int idx, int ref, int dcres, int *nzflag)
{
    int stride = d->dcstride[plane];
    int pr = ref + 1;
    int la = d->dcref[plane][idx - 1] == pr, aa = d->dcref[plane][idx - stride] == pr;
    int pred;
    if (la && aa) {
        int s = d->dcv[plane][idx - 1] + d->dcv[plane][idx - stride];
        pred = s / 2; /* average truncated towards zero */
    } else if (la) {
        pred = d->dcv[plane][idx - 1];
    } else if (aa) {
        pred = d->dcv[plane][idx - stride];
    } else {
        pred = d->last_dc[plane][ref];
    }
    pred += dcres;
    d->last_dc[plane][ref] = pred;
    d->dcv[plane][idx] = (int16_t)pred;
    d->dcref[plane][idx] = (uint8_t)pr;
    *nzflag = dcres != 0;
    return pred;
}

static void decode_mb_coeffs(vp6 *d, int mbx, int mby, mbinfo *mb)
{
    int b;
    int intra = mb->ref == REF_INTRA;
    mv_t cmv = mb->mvmb;
    uint8_t *planes[3];
    int strides[3] = { d->w, d->cw, d->cw };
    const uint8_t *refp[3] = { NULL, NULL, NULL };
    int ch_x = 0, ch_y = 0;

    planes[0] = d->fb[d->cur][0];
    planes[1] = d->fb[d->cur][1];
    planes[2] = d->fb[d->cur][2];
    if (!intra) {
        int slot = mb->ref == REF_GOLD ? d->gold : d->prev;
        refp[0] = d->fb[slot][0];
        refp[1] = d->fb[slot][1];
        refp[2] = d->fb[slot][2];
        if (mb->mode == M_4MV) {
            int sx = 0, sy = 0, i;
            for (i = 0; i < 4; i++) {
                sx += mb->mv[i].x;
                sy += mb->mv[i].y;
            }
            ch_x = sx < 0 ? -((-sx + 2) >> 2) : (sx + 2) >> 2;
            ch_y = sy < 0 ? -((-sy + 2) >> 2) : (sy + 2) >> 2;
        } else {
            ch_x = cmv.x;
            ch_y = cmv.y;
        }
    }

    for (b = 0; b < 6; b++) {
        int16_t coef[64];
        int plane = b < 4 ? 0 : b - 3; /* 0 Y, 1 U, 2 V */
        int cplane = plane ? 1 : 0;
        int bx = plane == 0 ? mbx * 2 + (b & 1) : mbx;
        int by = plane == 0 ? mby * 2 + (b >> 1) : mby;
        int idx = (by + 1) * d->dcstride[plane] + (bx + 1);
        int ctx = d->dcnz[plane][idx - 1] + d->dcnz[plane][idx - d->dcstride[plane]];
        int dcres, ncoef, nz, dc;
        uint8_t *dst = planes[plane] + (size_t)by * 8 * strides[plane] + bx * 8;

        memset(coef, 0, sizeof(coef));
        if (d->use_huffman)
            ncoef = block_huff(d, &d->hr, cplane, ctx, coef, &dcres);
        else
            ncoef = block_bool(d, d->multistream ? &d->bc2 : &d->bc1, cplane, ctx, coef, &dcres);
        dc = dc_predict(d, plane, idx, mb->ref, dcres, &nz);
        d->dcnz[plane][idx] = (uint8_t)nz;
        coef[0] = (int16_t)clamp16(dc * d->dcq);
        if (!intra) {
            if (plane == 0) {
                mv_t m = mb->mode == M_4MV ? mb->mv[b] : mb->mvmb;
                mc_block(d, dst, strides[0], refp[0], d->w, d->h, bx * 8, by * 8, m.x, m.y, 2);
            } else {
                mc_block(d, dst, strides[plane], refp[plane], d->cw, d->ch, bx * 8, by * 8, ch_x, ch_y, 3);
            }
        }
        idct_store(dst, strides[plane], coef, ncoef, intra);
    }
}

int vp6_decode(vp6 *d, const uint8_t *buf, size_t len)
{
    int pos, key, b2off = 0, mbw, mbh, mbx, mby, last = M_NO_MV;
    const uint8_t *p2start = NULL;
    boolcoder *bc;

    if (!d || !buf || len < 4)
        return -1;
    key = !(buf[0] & 0x80);
    d->q = (buf[0] >> 1) & 63;
    d->multistream = buf[0] & 1;
    pos = 1;
    if (key) {
        d->version = buf[1] >> 3;
        d->profile = (buf[1] >> 1) & 3;
        pos = 2;
        if (d->version < 6 || d->version > 8 || (d->profile != 0 && d->profile != 3))
            return -2;
    } else if (!d->have_key) {
        return -3;
    }
    if (d->multistream || d->profile == 0) {
        b2off = (buf[pos] << 8) | buf[pos + 1];
        pos += 2;
        if (b2off < pos || (size_t)b2off > len)
            return -4;
    }
    d->key = key;
    bc = &d->bc1;
    bc_init(bc, buf + pos, (d->multistream && b2off) ? buf + b2off : buf + len);
    if (key) {
        int vm = bc_bits(bc, 8), hm = bc_bits(bc, 8);
        (void)bc_bits(bc, 16); /* output dimensions */
        (void)bc_bits(bc, 2);  /* scaling mode */
        mbh = vm;
        mbw = hm;
        if (bc->over || mbw < 1 || mbh < 1 || mbw > 64 || mbh > 64)
            return -5;
        if (mbw != d->mbw || mbh != d->mbh || !d->mbi) {
            if (alloc_buffers(d, mbw, mbh) < 0) {
                free_buffers(d);
                d->have_key = 0;
                return -6;
            }
        }
        d->auto_select = d->bicubic = d->filt_var = d->filt_mvsize = d->alpha = 0;
        if (d->profile == 3) {
            d->auto_select = bc_get(bc, 128);
            if (d->auto_select) {
                d->filt_var = bc_bits(bc, 5);
                d->filt_mvsize = bc_bits(bc, 3);
            } else {
                d->bicubic = bc_get(bc, 128);
            }
        }
        if (d->version == 8)
            d->alpha = bc_bits(bc, 4);
        d->refresh_golden = 1;
        d->loop_filter = 0;
    } else {
        d->refresh_golden = bc_get(bc, 128);
        d->loop_filter = 0;
        if (d->profile == 3) {
            d->loop_filter = bc_get(bc, 128);
            if (d->loop_filter)
                return -7; /* Loop filtering is unsupported. */
            if (d->version == 8) {
                d->auto_select = bc_get(bc, 128);
                if (d->auto_select) {
                    d->filt_var = bc_bits(bc, 5);
                    d->filt_mvsize = bc_bits(bc, 3);
                } else {
                    d->bicubic = bc_get(bc, 128);
                }
            }
        }
        if (d->version == 8)
            d->alpha = bc_bits(bc, 4);
    }
    d->use_huffman = bc_get(bc, 128);
    d->dcq = dc_quant[d->q];
    d->acq = ac_quant[d->q];

    if (key) {
        reset_probs(d);
        build_mode_trees(d);
        d->have_key = 1;
    } else {
        parse_mode_updates(d, bc);
        parse_mv_updates(d, bc);
    }
    parse_coeff_updates(d, bc);

    if (d->multistream) {
        p2start = buf + b2off;
        if (d->use_huffman) {
            d->hr.p = p2start;
            d->hr.end = buf + len;
            d->hr.bitpos = 0;
        } else {
            bc_init(&d->bc2, p2start, buf + len);
        }
    } else if (d->use_huffman) {
        return -7;
    }

    mbw = d->mbw;
    mbh = d->mbh;
    memset(d->last_dc, 0, sizeof(d->last_dc));
    d->last_dc[1][REF_INTRA] = d->last_dc[2][REF_INTRA] = 128; /* chroma intra DC predictor starts at 128 */
    d->dc_run[0] = d->dc_run[1] = d->ac1_run[0] = d->ac1_run[1] = 0;
    memset(&d->info, 0, sizeof(d->info));

    if (key) {
        for (mby = 0; mby < mbh; mby++)
            for (mbx = 0; mbx < mbw; mbx++) {
                mbinfo *mb = &d->mbi[mby * mbw + mbx];
                memset(mb, 0, sizeof(*mb));
                mb->mode = M_INTRA;
                mb->ref = REF_INTRA;
            }
    } else if (d->multistream) {
        for (mby = 0; mby < mbh; mby++) {
            for (mbx = 0; mbx < mbw; mbx++)
                parse_mb_pred(d, &d->bc1, mbx, mby, &last);
        }
    }
    for (mby = 0; mby < mbh; mby++) {
        for (mbx = 0; mbx < mbw; mbx++) {
            mbinfo *mb = &d->mbi[mby * mbw + mbx];
            if (!key && !d->multistream)
                parse_mb_pred(d, &d->bc1, mbx, mby, &last);
            decode_mb_coeffs(d, mbx, mby, mb);
            if (mb->ref == REF_INTRA)
                d->info.mb_intra++;
            else if (mb->mode == M_4MV)
                d->info.mb_4mv++;
            else if (mb->ref == REF_GOLD)
                d->info.mb_golden++;
            else
                d->info.mb_inter++;
        }
    }
    if (d->bc1.over > 4 || (d->multistream && !d->use_huffman && d->bc2.over > 4) ||
        (d->multistream && d->use_huffman && d->hr.bitpos / 8 > (size_t)(d->hr.end - d->hr.p) + 4)) {
        d->have_key = 0;
        return -8;
    }
    /* the decoded frame becomes the previous-frame reference */
    {
        int t = d->cur;
        d->cur = d->prev;
        d->prev = t;
    }
    if (key || d->refresh_golden) {
        int j;
        for (j = 0; j < 3; j++)
            memcpy(d->fb[d->gold][j], d->fb[d->prev][j], j == 0 ? (size_t)d->w * d->h : (size_t)d->cw * d->ch);
    }
    d->info.key = key;
    d->info.q = d->q;
    d->info.multistream = d->multistream;
    d->info.use_huffman = d->use_huffman;
    d->info.version = d->version;
    d->info.profile = d->profile;
    d->info.refresh_golden = d->refresh_golden;
    d->info.loop_filter = d->loop_filter;
    d->info.auto_select = d->auto_select;
    d->info.bicubic = d->bicubic;
    d->info.mb_w = mbw;
    d->info.mb_h = mbh;
    return 0;
}
