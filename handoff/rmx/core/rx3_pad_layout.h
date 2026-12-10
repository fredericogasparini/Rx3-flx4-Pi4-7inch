/* SPDX-License-Identifier: MPL-2.0 */
/* Where the row's controls sit across the strip, and which one an x lands on: the painter and the touch use the same
 * cells. Integer arithmetic only, unsigned divisions (no __aeabi_idiv). */
#ifndef RX3_PAD_LAYOUT_H
#define RX3_PAD_LAYOUT_H

/* In the strip's window: the ground drawn under the row, and the 39 px control band. */
#define RX3_PAD_GROUND_TOP     17
#define RX3_PAD_GROUND_BOTTOM  63
#define RX3_PAD_CTRL_TOP       21
#define RX3_PAD_CTRL_BOTTOM    59
#define RX3_PAD_GROUND_BLEED    4

/* The row spans the hot cue cells under it, from deck 1's first (x 11, 148 wide, 9 apart) to deck 2's last; each
   deck's half is a 640 px window. */
#define RX3_PAD_DECK_STRIDE   640
#define RX3_PAD_SCREEN_ORIGIN 11
#define RX3_PAD_SCREEN_SPAN   (RX3_PAD_DECK_STRIDE + 4 * 148 + 3 * 9)

/* The control band on the player's 1280x800 screen (the strip's window starts at y 500). */
#define RX3_PAD_TOUCH_TOP    (RX3_PAD_CTRL_TOP + 500)
#define RX3_PAD_TOUCH_BOTTOM (RX3_PAD_CTRL_BOTTOM + 500)

#define RX3_PAD_CELL_MAX 8
struct rx3_pad_cell { int x1, x2; };

/* The gap between controls, by how many there are (four land exactly on the hot cue cells). */
static const int rx3_pad_gap[RX3_PAD_CELL_MAX + 1] = { 0, 0, 19, 17, 9, 11, 11, 9, 9 };

/* `count` cells across `span` from `origin`, in proportion to their weights (0 counts as 1). The pixels that do not
   divide go to the last cells, so the row always ends at origin + span - 1. */
static int rx3_pad_solve(const unsigned char *weights, int count, int origin, int span, struct rx3_pad_cell *out)
{
    if (count <= 0 || count > RX3_PAD_CELL_MAX) return 0;
    int gap = rx3_pad_gap[count], free_width = span - gap * (count - 1), shares = 0;
    if (free_width < count) return 0;
    for (int i = 0; i < count; i++) shares += weights[i] ? (int)weights[i] : 1;
    unsigned int unit = (unsigned int)free_width / (unsigned int)shares;
    int spare = free_width - (int)unit * shares, remaining = shares, x = origin;
    for (int i = 0; i < count; i++) {
        int weight = weights[i] ? (int)weights[i] : 1, width = (int)unit * weight;
        remaining -= weight;
        int extra = spare - remaining;
        if (extra > weight) extra = weight;
        if (extra > 0) width += extra;
        out[i].x1 = x;
        out[i].x2 = x + width - 1;
        x += width + gap;
    }
    return count;
}

/* The cell under x, or -1 for a gap. */
static int rx3_pad_hit(const struct rx3_pad_cell *cells, int count, int x)
{
    for (int i = 0; i < count; i++)
        if (x >= cells[i].x1 && x <= cells[i].x2) return i;
    return -1;
}

/* x inside a cell as 0..max, rounded to nearest. */
static int rx3_pad_slider_value(struct rx3_pad_cell cell, int x, int max)
{
    int width = cell.x2 - cell.x1 + 1;
    if (max <= 0 || width <= 1 || x <= cell.x1) return 0;
    if (x >= cell.x2) return max;
    unsigned int travel = (unsigned int)(width - 1);
    return (int)(((unsigned int)(x - cell.x1) * (unsigned int)max + travel / 2u) / travel);
}

#endif
