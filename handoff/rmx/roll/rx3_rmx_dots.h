/* SPDX-License-Identifier: MPL-2.0 */
/* The X-PAD's window of LEDs: a matrix of RMXD_ROWS x RMXD_COLS dots with a brightness of 0..255 each, the columns
 * grouped in 5 blocks of 7 (the five zones of the pad, for a roll its five lengths). The patterns are bells that follow
 * the finger. rx3_rmx.c paints each dot as a square box whose size and colour step with rmxd_level(). Integer
 * arithmetic only; the caller owns the field. Original work. */
#ifndef RX3_RMX_DOTS_H
#define RX3_RMX_DOTS_H

#define RMXD_ROWS 9u
#define RMXD_COLS 35u
#define RMXD_BLOCK 7u
#define RMXD_BLOCKS 5u
#define RMXD_LEVELS 16u                 /* brightness steps */

struct rmxd_field { uint8_t v[RMXD_ROWS][RMXD_COLS]; };       /* brightness 0..255 */

enum rmxd_pattern {
    RMXD_OFF = 0,
    RMXD_BELLS,     /* the same bell in every block, its peak following the finger */
    RMXD_ZONE,      /* the pad's zone under the finger rings, the others sleep (roll lengths) */
    RMXD_LEVEL      /* a bar from the left, as long as the level (a meter) */
};

static inline uint8_t rmxd_clamp8(unsigned int x) { return (uint8_t)(x > 255u ? 255u : x); }

/* A bell: 255 at distance 0 falling to 0 at `half` (both in sixteenths of a dot),
   smooth at the top and with soft flanks (the square of an inverted parabola). */
static inline unsigned int rmxd_bell(unsigned int distance16, unsigned int half16)
{
    if (!half16 || distance16 >= half16) return 0u;
    unsigned int d2 = distance16 * distance16, h2 = half16 * half16;
    unsigned int u = 255u * (h2 - d2) / h2;                 /* 255 .. 0 */
    return u * u / 255u;
}

static inline unsigned int rmxd_absdiff(unsigned int a, unsigned int b) { return a > b ? a - b : b - a; }

/* Fills the field for an X-PAD at (x, y), each 0..255 (y 255 = top), `level`
   0..255 scaling everything. Block width and row height are in dots. */
static inline void rmxd_field_xpad(struct rmxd_field *f, unsigned int pattern, unsigned int x,
                                   unsigned int y, unsigned int level)
{
    for (unsigned int r = 0; r < RMXD_ROWS; r++)
        for (unsigned int c = 0; c < RMXD_COLS; c++) f->v[r][c] = 0u;
    if (pattern == RMXD_OFF) return;
    if (x > 255u) x = 255u;
    if (y > 255u) y = 255u;
    if (pattern == RMXD_LEVEL) {
        /* Columns lit = level / 255 of 35, the last one partly; every row the same. */
        unsigned int lit16 = level * RMXD_COLS * 16u / 255u;
        for (unsigned int c = 0; c < RMXD_COLS; c++) {
            unsigned int edge = (c + 1u) * 16u;
            unsigned int v = lit16 >= edge ? 255u : lit16 + 16u > edge ? (lit16 + 16u - edge) * 255u / 16u : 0u;
            for (unsigned int r = 0; r < RMXD_ROWS; r++) f->v[r][c] = (uint8_t)v;
        }
        return;
    }
    /* Vertical peak: y = 255 on the top row, 0 on the bottom one (sixteenths of a row). */
    unsigned int peak_row16 = (255u - y) * (RMXD_ROWS - 1u) * 16u / 255u;
    /* The finger's zone, and its place in the zone in sixteenths of a column. */
    unsigned int zone = x * RMXD_BLOCKS / 256u;
    unsigned int in_zone16 = (x * RMXD_BLOCKS * 16u * (RMXD_BLOCK - 1u) / 256u) - zone * 16u * (RMXD_BLOCK - 1u);
    for (unsigned int b = 0; b < RMXD_BLOCKS; b++) {
        unsigned int amplitude = 256u;
        unsigned int peak_col16 = in_zone16;
        if (pattern == RMXD_ZONE && b != zone) { amplitude = 40u; peak_col16 = 16u * (RMXD_BLOCK / 2u); }
        for (unsigned int c = 0; c < RMXD_BLOCK; c++) {
            unsigned int col16 = c * 16u;
            unsigned int bx = rmxd_bell(rmxd_absdiff(col16, peak_col16), 16u * 4u);
            for (unsigned int r = 0; r < RMXD_ROWS; r++) {
                unsigned int by = rmxd_bell(rmxd_absdiff(r * 16u, peak_row16), 16u * 5u);
                unsigned int v = bx * by / 255u * amplitude / 256u * level / 255u;
                f->v[r][b * RMXD_BLOCK + c] = rmxd_clamp8(v);
            }
        }
    }
}

/* The step a brightness is painted at, 0 .. RMXD_LEVELS - 1. */
static inline unsigned int rmxd_level(unsigned int v)
{
    return (v * (RMXD_LEVELS - 1u) + 127u) / 255u;
}

#endif
