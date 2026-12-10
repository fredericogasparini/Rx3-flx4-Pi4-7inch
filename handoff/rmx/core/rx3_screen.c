/* SPDX-License-Identifier: MPL-2.0 */
/* The RMX window on the player's screen (firmware 1.19), and the library's start-up.
 *
 * The BEAT FX tab becomes RMX: a tap shows the RMX row in the BEAT FX / X-PAD strip, STATUS (or a pad-mode key)
 * brings the player's own panels back. Everything is drawn by the player's renderer: the tab artwork and the row's
 * lettering are private images appended to its image table (ids past the stock 0x15cd, admitted by the lookup bound
 * that patch-player.py raises to 0x16a5), and the row's boxes are native rectangle fills in the strip's windows.
 *
 * Threads: draw hooks run on the render thread, the touch hook on the touch thread, the pad-mode keys on the input
 * thread, and a watcher thread installs the image table and asks for repaints while the row animates. */
#include "rx3_core.h"
#include "rx3_pad_layout.h"

extern char *program_invocation_short_name;

/* ---- firmware 1.19 addresses ---- */
#define ON_KEY_HOT_CUE     ((unsigned long)0x003030ec)
#define ON_KEY_BEAT_LOOP   ((unsigned long)0x003031cc)
#define ON_KEY_SLIP_LOOP   ((unsigned long)0x00303238)
#define ON_KEY_BEAT_JUMP   ((unsigned long)0x00303294)
#define PAL_DRAW_TEXT      ((unsigned long)0x001d23e4)   /* NS_PALRender_DrawText */
#define PAL_DRAW_IMAGE     ((unsigned long)0x001d3284)   /* NS_PALRender_DrawImage */
#define IMAGE_INFO         ((unsigned long)0x001d192c)   /* the image lookup, whose bound patch-player.py raises */
#define SOLVE_TOUCH        ((unsigned long)0x002dc104)   /* solveCoordToKey */
#define BEATFX_XPAD_CTOR   ((unsigned long)0x0035b0f8)   /* BeatFxAndXPad's constructor: its six touch areas */
#define SET_BEATFX         ((unsigned long)0x001331fc)   /* the STATUS / BEAT FX selection */
#define GET_HMI_MANAGER    ((unsigned long)0x001d09b4)
#define REFRESH_GLYPH      ((unsigned long)0x001d07b0)
#define FILL_RECT          ((unsigned long)0x001a245c)   /* DS_HW_Core_Surface_FillRectangle */
#define FILL_COLOUR        ((unsigned long)0x001a0680)
#define DRAW_ORIGIN        ((unsigned long)0x001d46f0)   /* where the draw in progress places its object */
#define WINDOWS            ((void **)0x05a15f68u)        /* the native windows, by (window << 8) | subtree */
#define IMAGE_TABLE        ((uint8_t **)0x05a14f60u)
#define VIEW               ((const uint8_t *const *)0x0114c2d0u)   /* +4: the screen shown (1, 2 the player, 3 browse) */

static const uint8_t hot_cue_guard[8]  = {0x10,0x40,0x2d,0xe9,0x00,0x40,0xa0,0xe1};
static const uint8_t pad_mode_guard[8] = {0x0b,0x30,0xd1,0xe5,0x00,0x20,0xa0,0xe1};
static const uint8_t draw_text_guard[8]  = {0xf0,0x4f,0x2d,0xe9,0x4d,0xdf,0x4d,0xe2};
static const uint8_t draw_image_guard[8] = {0xf0,0x4f,0x2d,0xe9,0xcc,0xd0,0x4d,0xe2};
static const uint8_t image_info_guard[8] = {0xa5,0x36,0x01,0xe3,0x03,0x00,0x50,0xe1};   /* movw r3,#0x16a5 (patched) */
static const uint8_t touch_guard[8]  = {0xf0,0x45,0x2d,0xe9,0x02,0x60,0xa0,0xe1};
static const uint8_t ctor_guard[8]   = {0xf0,0x4f,0x2d,0xe9,0x7c,0xd0,0x4d,0xe2};
static const uint8_t set_beatfx_guard[8] = {0x98,0x33,0x0b,0xe3,0x16,0x32,0x40,0xe3};
static const uint32_t fill_guard[2]   = {0xe92d4030u, 0xe24dd014u};
static const uint32_t colour_guard[2] = {0xe59f3140u, 0xe92d4030u};
static const uint32_t origin_guard[2] = {0xe30831d0u, 0xe3403249u};

/* The image ids: the stock table has 0x15cd; the bound admits up to 0x16a5. */
#define STOCK_IMAGES   0x15cdu
#define TABLE_IMAGES   0x16a6u
#define RECORD         44u
#define TAB_STATUS     0x1600u        /* the tab strip with STATUS selected: STATUS | RMX */
#define TAB_RMX        0x1601u        /* RMX selected */
#define TAB_BYTES      (180u * 50u * 2u)
#define GLYPH_BASE     0x1610u
#define GLYPH_IDS      (TABLE_IMAGES - GLYPH_BASE)

#define ASSETS "/root/pdj/rmx/"
#define TAB_STATUS_FILE ASSETS "tab-status.rgb565"
#define TAB_RMX_FILE    ASSETS "tab-rmx.rgb565"
#define GLYPH_FILE      ASSETS "glyphs.rgb565"

/* Layers (window-layer words) and images the screen is recognised by. */
#define TAB_LAYER      0x0e01u        /* the STATUS / BEAT FX tabs: 0x1598 BEAT FX selected, 0x1599 STATUS selected */
#define BEATFX_LAYER   0x1701u        /* deck 1's half of the strip, backdrop 0x14e9 */
#define XPAD_LAYER     0x1801u        /* deck 2's half, backdrop 0x14ea */

typedef int (*on_key_fn)(void *, const void *);
typedef void (*draw_fn)(void *, void *);
typedef void *(*image_info_fn)(unsigned int);
typedef void (*solve_touch_fn)(void *, const void *, const void *);
typedef void *(*ctor_fn)(void *, void *);
typedef void (*set_beatfx_fn)(int);

static struct rx3_hook hot_cue_hook, beat_loop_hook, slip_loop_hook, beat_jump_hook, draw_text_hook,
                       draw_image_hook, image_info_hook, touch_hook, ctor_hook, set_beatfx_hook;
static on_key_fn original_hot_cue, original_beat_loop, original_slip_loop, original_beat_jump;
static draw_fn original_draw_text, original_draw_image;
static image_info_fn original_image_info;
static solve_touch_fn original_solve_touch;
static ctor_fn original_ctor;
static set_beatfx_fn original_set_beatfx;

static const struct rx3_pad_row *row;
static volatile unsigned int shown;                  /* the RMX row is on screen */
static volatile unsigned int open_requested;
static volatile unsigned int native_beatfx;          /* the player's own BEAT FX panel is selected */
static volatile unsigned int reselect_pending;
static volatile unsigned int window_ready;
static void *left_glyph, *right_glyph, *tab_glyph;   /* what a refresh repaints */
static int fills_supported;

/* ---- the private image table ---- */

static uint8_t tab_pixels[2][TAB_BYTES];
static volatile unsigned int table_ready, table_installing;
static unsigned int table_attempts;

struct __attribute__((packed)) glyph_header {
    char magic[8];                                   /* "RX3GLYF1" */
    uint16_t cell_height, glyph_count, state_count, colour_key, space_advance, ink_left;
};
struct __attribute__((packed)) glyph_entry { uint16_t codepoint, width, advance, reserved; uint32_t offset; };

static uint8_t *atlas;
static struct glyph_header glyphs;
static const struct glyph_entry *glyph_dir;
static signed char glyph_slot[128];
static uint32_t ground[4];                           /* the colour each set of glyphs was drawn on, RGB888 */

static int read_file(const char *path, void *into, unsigned int length)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    uint8_t *at = into;
    while (length) {
        ssize_t got = read(fd, at, length);
        if (got <= 0) break;
        at += got;
        length -= (unsigned int)got;
    }
    close(fd);
    return !length;
}

/* The glyph atlas (make-assets.py): a header, the grounds, a directory, then RGB565 cells, one set per ground. */
static void load_atlas(void)
{
    int fd = open(GLYPH_FILE, O_RDONLY);
    long size = fd < 0 ? 0 : lseek(fd, 0, SEEK_END);
    if (fd >= 0) close(fd);
    if (size <= (long)sizeof(glyphs) || size > 512 * 1024) { rx3_log_line("glyph atlas missing: the row has no lettering"); return; }
    uint8_t *blob = mmap(0, (size_t)size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (blob == MAP_FAILED) return;
    const struct glyph_header *h = (const void *)blob;
    unsigned int ok = read_file(GLYPH_FILE, blob, (unsigned int)size) && !memcmp(h->magic, "RX3GLYF1", 8) &&
                      h->cell_height && h->glyph_count && h->state_count && h->state_count <= 4u &&
                      (unsigned int)h->glyph_count * h->state_count <= GLYPH_IDS;
    unsigned int directory = (unsigned int)sizeof(*h) + h->state_count * 4u;
    ok = ok && (unsigned long)size >= directory + h->glyph_count * sizeof(struct glyph_entry);
    for (unsigned int i = 0; ok && i < h->glyph_count; i++) {
        const struct glyph_entry *g = (const void *)(blob + directory + i * sizeof(*g));
        unsigned int cells = (unsigned int)g->width * h->cell_height * 2u * h->state_count;
        ok = g->width && g->codepoint < 128u && g->offset <= (unsigned long)size && cells <= (unsigned long)size - g->offset;
    }
    if (!ok) { rx3_log_line("glyph atlas unreadable: the row has no lettering"); munmap(blob, (size_t)size); return; }
    memcpy(&glyphs, blob, sizeof(glyphs));
    memcpy(ground, blob + sizeof(glyphs), glyphs.state_count * 4u);
    glyph_dir = (const void *)(blob + directory);
    for (unsigned int i = 0; i < 128u; i++) glyph_slot[i] = -1;
    for (unsigned int i = 0; i < glyphs.glyph_count; i++) glyph_slot[glyph_dir[i].codepoint] = (signed char)i;
    atlas = blob;
}

/* A private record, cloned from a stock tab's so every field not written here is one the renderer accepts. */
static void private_record(uint8_t *table, unsigned int id, unsigned int width, unsigned int height,
                           const void *pixels, unsigned int keyed)
{
    uint8_t *record = table + id * RECORD;
    uint16_t w = (uint16_t)width, h = (uint16_t)height;
    uint32_t at = (uint32_t)(unsigned long)pixels - (uint32_t)(unsigned long)table, no_palette = 0;
    memcpy(record, table + 0x1598u * RECORD, RECORD);
    memcpy(record + 4u, &w, 2);
    memcpy(record + 6u, &h, 2);
    record[0x18u] = keyed ? 2u : 1u;                 /* 1 RGB565, 2 RGB565 with the colour key */
    record[0x19u] = 0u;
    memcpy(record + 0x20u, &at, 4);
    memcpy(record + 0x24u, &no_palette, 4);
}

/* A copy of the stock table, longer, with the tabs and the glyphs after it; the player's pointer then moves to the
   copy. Stock records keep their pixels where they are: their offsets are rebased onto the copy. */
static void install_table(void)
{
    if (table_ready || !__sync_bool_compare_and_swap(&table_installing, 0u, 1u)) return;
    uint8_t *stock = *IMAGE_TABLE;
    if (!stock || !read_file(TAB_STATUS_FILE, tab_pixels[0], TAB_BYTES) || !read_file(TAB_RMX_FILE, tab_pixels[1], TAB_BYTES)) {
        if (stock) { rx3_log_line("tab artwork missing: the tabs stay STATUS | BEAT FX"); table_ready = 2u; }
        table_installing = 0u;
        return;
    }
    load_atlas();
    uint8_t *table = mmap(0, TABLE_IMAGES * RECORD, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (table == MAP_FAILED) { table_installing = 0u; return; }
    memcpy(table, stock, STOCK_IMAGES * RECORD);
    uint32_t rebase = (uint32_t)(unsigned long)stock - (uint32_t)(unsigned long)table;
    for (unsigned int image = 0; image < STOCK_IMAGES; image++) {
        uint8_t *record = table + image * RECORD;
        uint32_t offset;
        memcpy(&offset, record + 0x20u, 4); offset += rebase; memcpy(record + 0x20u, &offset, 4);
        if (record[0x19u]) { memcpy(&offset, record + 0x24u, 4); offset += rebase; memcpy(record + 0x24u, &offset, 4); }
    }
    private_record(table, TAB_STATUS, 180u, 50u, tab_pixels[0], 0);
    private_record(table, TAB_RMX, 180u, 50u, tab_pixels[1], 0);
    for (unsigned int i = 0; atlas && i < glyphs.glyph_count; i++) {
        unsigned int cell = (unsigned int)glyph_dir[i].width * glyphs.cell_height * 2u;
        for (unsigned int state = 0; state < glyphs.state_count; state++)
            private_record(table, GLYPH_BASE + i * glyphs.state_count + state, glyph_dir[i].width, glyphs.cell_height,
                           atlas + glyph_dir[i].offset + state * cell, glyphs.colour_key != 0u);
    }
    __sync_synchronize();
    *IMAGE_TABLE = table;
    __sync_synchronize();
    table_ready = 1u;
    table_installing = 0u;
    rx3_log_line(atlas ? "image table installed: tabs and lettering" : "image table installed: tabs only");
}

static void *hooked_image_info(unsigned int id)
{
    if (!table_ready && *IMAGE_TABLE && table_attempts < 8u) { table_attempts++; install_table(); }
    return original_image_info(id);
}

/* ---- drawing into the strip ---- */

static void set_u16(uint8_t *object, unsigned int offset, uint16_t value) { memcpy(object + offset, &value, 2); }

/* A filled box in the window of `model` (a backdrop image being drawn), in that window's coordinates. The player's
   own text fill packs the colour into 16 bits and loses blue, so the surface fill is called directly. */
static void native_box(const uint8_t *model, int x1, int y1, int x2, int y2, uint32_t rgb)
{
    uint16_t layer;
    memcpy(&layer, model + 0x10u, 2);
    void *window = WINDOWS[((layer & 0xffu) << 8) | (layer >> 8)];
    if (!fills_supported || !window || x2 < x1 || y2 < y1) return;
    int x = 0, y = 0;
    ((void (*)(int *, int *))DRAW_ORIGIN)(&x, &y);
    uint32_t colour = ((rgb >> 19) & 31u) | (((rgb >> 10) & 63u) << 8) | (((rgb >> 3) & 31u) << 16);
    ((int (*)(void *, unsigned int, uint32_t))FILL_COLOUR)(window, 1u, colour);
    ((int (*)(void *, int, int, uint32_t))FILL_RECT)(window, x + x1, y + y1,
                                                       (uint32_t)(x2 - x1 + 1) | ((uint32_t)(y2 - y1 + 1) << 16));
}

/* An image, cloned from the backdrop model so it carries the right renderer, window and subtree. */
static void native_image(void *render, const uint8_t *model, int x1, int y1, int x2, int y2, uint32_t id)
{
    uint8_t box[0x54];
    memcpy(box, model, sizeof(box));
    set_u16(box, 0x18, (uint16_t)x1);
    set_u16(box, 0x1a, (uint16_t)y1);
    set_u16(box, 0x1c, (uint16_t)x2);
    set_u16(box, 0x1e, (uint16_t)y2);
    memcpy(box + 0x44, &id, 4);
    original_draw_image(render, box);
}

/* The brush draws one deck's half at a time: each half is its own 640 px window, so a box is clipped to the half and
   moved into its coordinates. */
static void *brush_render;
static const uint8_t *brush_model;
static int brush_base;

static int clip_to_half(int *x1, int *x2)
{
    int left = *x1 - brush_base, right = *x2 - brush_base;
    if (right < 0 || left > RX3_PAD_DECK_STRIDE - 1) return 0;
    *x1 = left < 0 ? 0 : left;
    *x2 = right > RX3_PAD_DECK_STRIDE - 1 ? RX3_PAD_DECK_STRIDE - 1 : right;
    return 1;
}

static void brush_box(int x1, int y1, int x2, int y2, uint32_t rgb)
{
    if (clip_to_half(&x1, &x2)) native_box(brush_model, x1, y1, x2, y2, rgb);
}

static unsigned int glyph_advance(unsigned int c)
{
    if (c == ' ') return glyphs.space_advance;
    if (c >= 'a' && c <= 'z') c -= 32u;
    return c < 128u && glyph_slot[c] >= 0 ? glyph_dir[glyph_slot[c]].advance : 0u;
}

/* Centred in x1..x2, a letter at a time; a letter is drawn whole or not at all. */
static void brush_text(int x1, int x2, const char *text, unsigned int ink)
{
    if (!atlas || !text) return;
    unsigned int width = 0, n = 0;
    while (text[n] && n < 16u) width += glyph_advance((unsigned char)text[n++]);
    int slack = x2 - x1 + 1 - (int)width, pen = x1 + (slack > 0 ? slack >> 1 : 0);
    int top = RX3_PAD_CTRL_TOP + ((RX3_PAD_CTRL_BOTTOM - RX3_PAD_CTRL_TOP + 1 - (int)glyphs.cell_height) >> 1);
    ink = ink && glyphs.state_count > 1u ? 1u : 0u;
    for (unsigned int i = 0; i < n; i++) {
        unsigned int c = (unsigned char)text[i];
        if (c >= 'a' && c <= 'z') c -= 32u;
        if (c < 128u && glyph_slot[c] >= 0) {
            unsigned int slot = (unsigned int)glyph_slot[c];
            int left = pen - (int)glyphs.ink_left, right = left + (int)glyph_dir[slot].width - 1;
            if (clip_to_half(&left, &right) && right - left == (int)glyph_dir[slot].width - 1)
                native_image(brush_render, brush_model, left, top, right, top + (int)glyphs.cell_height - 1,
                             GLYPH_BASE + slot * glyphs.state_count + ink);
        }
        pen += (int)glyph_advance(c);
    }
}

#define FRAME_RGB 0x41474du
static struct rx3_pad_brush brush = { brush_box, brush_text, FRAME_RGB, 0 };

/* The row's cells in screen x: from deck 1's first hot cue cell to deck 2's last. */
static int row_cells(struct rx3_pad_cell *cells)
{
    unsigned int count = row->count < RX3_PAD_CELL_MAX ? row->count : RX3_PAD_CELL_MAX;
    return rx3_pad_solve(row->weights, (int)count, RX3_PAD_SCREEN_ORIGIN, RX3_PAD_SCREEN_SPAN, cells);
}

static void paint_half(void *render, const uint8_t *backdrop, unsigned int deck)
{
    struct rx3_pad_cell cells[RX3_PAD_CELL_MAX];
    int count = row_cells(cells);
    if (count <= 0) return;
    brush_render = render;
    brush_model = backdrop;
    brush_base = (int)deck * RX3_PAD_DECK_STRIDE;
    brush.face = ground[0];
    brush_box(cells[0].x1 - RX3_PAD_GROUND_BLEED, RX3_PAD_GROUND_TOP, cells[count - 1].x2 + RX3_PAD_GROUND_BLEED,
              RX3_PAD_GROUND_BOTTOM, ground[0]);
    for (int i = 0; i < count; i++) row->paint((unsigned int)i, cells[i].x1, cells[i].x2, &brush);
}

/* ---- showing and leaving the row ---- */

/* Refreshing only a backdrop repaints only the backdrop: leaving the row, the whole window goes (glyph type 0x14),
   since the row reaches past the pad layer. */
static void *whole_window(void *glyph)
{
    void *cursor = glyph;
    for (unsigned int depth = 0; cursor && depth < 16u; depth++) {
        if (((uint8_t *)cursor)[4] == 0x14u) return cursor;
        void *parent;
        memcpy(&parent, (uint8_t *)cursor + 8u, sizeof(parent));
        if (parent == cursor) break;
        cursor = parent;
    }
    return glyph;
}

static void refresh(void)
{
    void *manager = ((void *(*)(void))GET_HMI_MANAGER)();
    void *glyph[3] = { left_glyph, right_glyph, tab_glyph };
    if (!shown) { glyph[0] = whole_window(glyph[0]); glyph[1] = whole_window(glyph[1]); }
    for (unsigned int i = 0; i < 3u; i++)
        if (glyph[i]) ((void (*)(void *, int, void *))REFRESH_GLYPH)(manager, -1, glyph[i]);
}

/* The six BEAT FX / X-PAD touch areas: parked off screen while the row is up, so no native control fires under it. */
struct area { int x, y; unsigned int width, height; };
static void *touch_area[6];
static struct area stock_area[6];

static void park_areas(int parked)
{
    for (unsigned int i = 0; i < 6u; i++) {
        uint8_t *a = touch_area[i];
        if (!a) continue;
        struct area v = parked ? (struct area){-4096, -4096, 1u, 1u} : stock_area[i];
        memcpy(a + 8u, &v, sizeof(v));
    }
}

static void *hooked_ctor(void *object, void *notification)
{
    void *result = original_ctor(object, notification);
    for (unsigned int i = 0; i < 6u; i++) {
        uint8_t *a = *(uint8_t **)((uint8_t *)object + 4u + i * 4u);
        touch_area[i] = a;
        if (a) memcpy(&stock_area[i], a + 8u, sizeof(stock_area[i]));
    }
    park_areas(shown != 0u);
    return result;
}

/* The touch machine's state (row_touch below). */
static volatile int press_widget = -1;
static int press_y, last_x;

static void show_row(void)
{
    if (!row) return;
    reselect_pending = 0u;
    shown = 1u;
    if (row->activate) row->activate(1u);
    original_set_beatfx(1);                          /* the strip is drawn only while BEAT FX is selected */
    park_areas(1);
    refresh();
}

/* The player's own STATUS, as a tap on STATUS or a pad-mode key asks. */
static void show_status(void)
{
    reselect_pending = 0u;
    if (row && row->activate) row->activate(0u);
    shown = 0u;
    native_beatfx = 0u;
    press_widget = -1;
    park_areas(0);
    original_set_beatfx(0);
    refresh();
}

/* The player selects STATUS or BEAT FX itself (its own touch areas, the hardware). */
static void hooked_set_beatfx(int selected)
{
    unsigned int leaving = shown != 0u, changed = (unsigned int)(selected != 0) != native_beatfx;
    if (row && row->activate) row->activate(0u);
    shown = 0u;
    press_widget = -1;
    park_areas(0);
    native_beatfx = selected != 0;
    reselect_pending = 0u;
    original_set_beatfx(selected);
    if (leaving && selected) reselect_pending = 1u;  /* repainted from the render thread, once */
    else if (leaving || changed) refresh();
}

static int pad_mode_pressed(const void *input) { return (((const uint8_t *)input)[0x0b] & 0x0fu) == 0u; }

static void pad_mode_key(const void *input)
{
    if (!pad_mode_pressed(input)) return;
    if (shown || native_beatfx || reselect_pending) show_status();
    else if (row && row->activate) row->activate(0u);
}
static int hooked_hot_cue(void *p, const void *i)   { pad_mode_key(i); return original_hot_cue(p, i); }
static int hooked_beat_loop(void *p, const void *i) { pad_mode_key(i); return original_beat_loop(p, i); }
static int hooked_slip_loop(void *p, const void *i) { pad_mode_key(i); return original_slip_loop(p, i); }
static int hooked_beat_jump(void *p, const void *i) { pad_mode_key(i); return original_beat_jump(p, i); }

/* Repaints asked for from other threads, run here on the render thread. One refresh can lose a race with a repaint
   the player starts on its own, so a request holds a 1 s window with a refresh every 100 ms. */
static volatile unsigned int refresh_pending;
static uint64_t refresh_until_us, refresh_next_us;

static void run_pending(void)
{
    if (reselect_pending && !shown) { reselect_pending = 0u; refresh(); }
    if (__atomic_exchange_n(&open_requested, 0u, __ATOMIC_SEQ_CST) && !shown) show_row();
    unsigned int asked = __atomic_exchange_n(&refresh_pending, 0u, __ATOMIC_SEQ_CST);
    if (!shown) { refresh_until_us = 0; return; }
    uint64_t now = rx3_now_us();
    if (asked) { refresh_until_us = now + 1000000u; refresh_next_us = now + 100000u; refresh(); }
    else if (refresh_until_us && now > refresh_until_us) refresh_until_us = 0;
    else if (refresh_until_us && now >= refresh_next_us) { refresh_next_us = now + 100000u; refresh(); }
}

static int pad_subtree(uint16_t layer) { return (layer >> 8) == 0x17u || (layer >> 8) == 0x18u; }

static void hooked_draw_image(void *render, void *image)
{
    run_pending();
    if (!table_ready) install_table();
    uint16_t layer;
    uint32_t id;
    memcpy(&layer, (const uint8_t *)image + 0x10u, 2);
    memcpy(&id, (const uint8_t *)image + 0x44u, 4);

    /* The tabs: STATUS | RMX, the selected one as the screen shows it. */
    if (layer == TAB_LAYER && (id == 0x1598u || id == 0x1599u)) {
        tab_glyph = image;
        if (table_ready == 1u) {
            uint8_t tab[0x54];
            uint32_t mine = shown || native_beatfx ? TAB_RMX : TAB_STATUS;
            memcpy(tab, image, sizeof(tab));
            memcpy(tab + 0x44, &mine, 4);
            original_draw_image(render, tab);
            return;
        }
    }
    if (layer == BEATFX_LAYER && id == 0x14e9u) left_glyph = image;
    if (layer == XPAD_LAYER && id == 0x14eau) right_glyph = image;
    if (shown && id == 0x159au) window_ready = 1u;

    /* With the row up, the strip draws its backdrop and then the row; the player's own pad furniture is dropped. */
    if (shown && pad_subtree(layer)) {
        if (id == 0x14e9u || id == 0x14eau) {
            original_draw_image(render, image);
            if (row) paint_half(render, image, (layer >> 8) == 0x17u ? 0u : 1u);
        }
        return;
    }
    original_draw_image(render, image);
}

static void hooked_draw_text(void *render, void *text)
{
    const uint8_t *glyph = text;
    struct rx3_text_observation seen;
    uint16_t layer;
    memcpy(&layer, glyph + 0x10u, 2);
    seen.layer = layer;
    memcpy(seen.box, glyph + 0x18u, sizeof(seen.box));
    memcpy(&seen.text, glyph + 0x34u, sizeof(seen.text));
    seen.length = glyph[0x38u];
    rmx_text_observed(&seen);
    run_pending();
    if (shown && pad_subtree(layer)) return;
    original_draw_text(render, text);
}

/* ---- touch ---- */

/* The row as one touch machine: a landing on a control holds the gesture; every move reaches slider_set (its x as
   0..RX3_PAD_SLIDER_MAX of the control) and vertical; the lift commits at the last x seen down (a release may carry no
   coordinates). A landing in a gap is left to the player. */
static int row_touch(int x, int y, unsigned int phase)
{
    struct rx3_pad_cell cells[RX3_PAD_CELL_MAX];
    int count = row_cells(cells);
    if (phase == 1u) {
        int hit = rx3_pad_hit(cells, count, x);
        if (hit < 0) return 0;
        press_widget = hit;
        press_y = y;
        last_x = x;
        row->slider_set((unsigned int)hit, (unsigned int)rx3_pad_slider_value(cells[hit], x, RX3_PAD_SLIDER_MAX), 0u);
    } else {
        int w = press_widget;
        if (w < 0 || w >= count) return 1;
        if (row->vertical) row->vertical((unsigned int)w, phase == 2u ? y - press_y : 0);
        if (phase == 2u) last_x = x;
        row->slider_set((unsigned int)w, (unsigned int)rx3_pad_slider_value(cells[w], last_x, RX3_PAD_SLIDER_MAX),
                        phase == 0u);
        if (phase == 0u) press_widget = -1;
    }
    __atomic_store_n(&refresh_pending, 1u, __ATOMIC_SEQ_CST);
    return 1;
}

static int in_rect(int x, int y, int x1, int y1, int x2, int y2) { return x >= x1 && x <= x2 && y >= y1 && y <= y2; }

static int player_screen(void)
{
    const uint8_t *view = *VIEW;
    unsigned int primary = 0;
    if (view) memcpy(&primary, view + 4u, sizeof(primary));
    return primary == 1u || primary == 2u;
}

/* STATUS (x 1090..1179) and BEAT FX, now RMX (1181..1270), at y 432..482 in the player's 1280x800. */
static int tab_touch(int x, int y)
{
    if (in_rect(x, y, 1090, 432, 1179, 482)) { show_status(); return 1; }
    if (row && in_rect(x, y, 1181, 432, 1270, 482)) {
        if (shown) show_status(); else show_row();
        return 1;
    }
    return 0;
}

enum { FREE, HELD, HELD_BY_ROW };
static unsigned int captured;

static void hooked_solve_touch(void *handler, const void *status, const void *mode)
{
    const uint8_t *event = status;
    uint8_t *state = handler;                        /* +4 pressed, +8 x, +0xc y: what the player last saw */
    int pressed = event[0] != 0, x = *(const int *)(event + 4u), y = *(const int *)(event + 8u);
    if (!captured && pressed && !state[4]) {
        if (!shown && rmx_native_touch(x, y)) captured = HELD;
        else if (player_screen() && tab_touch(x, y)) captured = HELD;
        else if (player_screen() && shown && row && y >= RX3_PAD_TOUCH_TOP && y <= RX3_PAD_TOUCH_BOTTOM &&
                 row_touch(x, y, 1u)) captured = HELD_BY_ROW;
        if (!captured) { original_solve_touch(handler, status, mode); return; }
    } else if (captured == HELD_BY_ROW) {
        row_touch(x, y, pressed ? 2u : 0u);
    } else if (!captured) {
        original_solve_touch(handler, status, mode);
        return;
    }
    /* A held gesture never reaches the player: only what it last saw is kept up to date. */
    state[4] = (uint8_t)pressed;
    memcpy(state + 8u, &x, 4);
    memcpy(state + 0xcu, &y, 4);
    if (!pressed) captured = FREE;
}

/* ---- the module's side ---- */

void rx3_screen_row(const struct rx3_pad_row *r) { row = r; }
void rx3_screen_open(void) { __atomic_store_n(&open_requested, 1u, __ATOMIC_SEQ_CST); }

static volatile unsigned int watcher_running;

static void *watcher(void *unused)
{
    (void)unused;
    for (unsigned int ticks = 1; watcher_running; ticks++) {
        usleep(50000u);
        if (!table_ready) install_table();
        if (shown && window_ready && row && row->needs_refresh && row->needs_refresh())
            __atomic_store_n(&refresh_pending, 1u, __ATOMIC_SEQ_CST);
        if (ticks % 100u == 0u) rmx_report();
    }
    return 0;
}

/* ---- start-up ---- */

static struct { struct rx3_hook *hook; unsigned long address; const uint8_t *guard; void *replacement; void **original; }
const hooks[] = {
    {&set_beatfx_hook, SET_BEATFX, set_beatfx_guard, (void *)hooked_set_beatfx, (void **)&original_set_beatfx},
    {&hot_cue_hook, ON_KEY_HOT_CUE, hot_cue_guard, (void *)hooked_hot_cue, (void **)&original_hot_cue},
    {&beat_loop_hook, ON_KEY_BEAT_LOOP, pad_mode_guard, (void *)hooked_beat_loop, (void **)&original_beat_loop},
    {&slip_loop_hook, ON_KEY_SLIP_LOOP, pad_mode_guard, (void *)hooked_slip_loop, (void **)&original_slip_loop},
    {&beat_jump_hook, ON_KEY_BEAT_JUMP, pad_mode_guard, (void *)hooked_beat_jump, (void **)&original_beat_jump},
    {&ctor_hook, BEATFX_XPAD_CTOR, ctor_guard, (void *)hooked_ctor, (void **)&original_ctor},
    {&image_info_hook, IMAGE_INFO, image_info_guard, (void *)hooked_image_info, (void **)&original_image_info},
    {&draw_text_hook, PAL_DRAW_TEXT, draw_text_guard, (void *)hooked_draw_text, (void **)&original_draw_text},
    {&draw_image_hook, PAL_DRAW_IMAGE, draw_image_guard, (void *)hooked_draw_image, (void **)&original_draw_image},
    {&touch_hook, SOLVE_TOUCH, touch_guard, (void *)hooked_solve_touch, (void **)&original_solve_touch},
};
#define HOOKS (sizeof(hooks) / sizeof(hooks[0]))

/* LD_PRELOAD reaches every program the player starts: only the player itself is touched. */
__attribute__((constructor)) static void start(void)
{
    const char *self = program_invocation_short_name;
    if (!self || strlen(self) != 6u || memcmp(self, "rbp-pi", 6)) return;
    fills_supported = !memcmp((const void *)FILL_RECT, fill_guard, 8) && !memcmp((const void *)FILL_COLOUR, colour_guard, 8) &&
                      !memcmp((const void *)DRAW_ORIGIN, origin_guard, 8);
    unsigned int n = 0;
    while (n < HOOKS && (*hooks[n].original = rx3_hook_install(hooks[n].hook, hooks[n].address, hooks[n].guard,
                                                               hooks[n].replacement)))
        n++;
    if (n < HOOKS) {
        rx3_log_number("firmware differs (not 1.19, or the player not patched), hook ", n);
        while (n--) rx3_hook_remove(hooks[n].hook);
        return;
    }
    if (!fills_supported) rx3_log_line("firmware fills differ: the row has no boxes");
    if (!rmx_start()) {
        for (n = HOOKS; n--; ) rx3_hook_remove(hooks[n].hook);
        return;
    }
    pthread_t thread;
    watcher_running = 1u;
    if (pthread_create(&thread, 0, watcher, 0)) watcher_running = 0u;
    rx3_log_line("RMX ready: the BEAT FX tab is RMX");
}
