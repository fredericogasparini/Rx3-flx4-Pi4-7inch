/* SPDX-License-Identifier: MPL-2.0 */
/* The RMX core: what librx3_rmx.so needs from the player (firmware 1.19 only), for the RMX module in ../roll/.
 *
 * Derived from the core of the XDJ-RX3 Toolkit 1.42 (MPL-2.0), cut down to one module. The library is built
 * -nostdlib -fno-builtin (call-compatible with the player's soft-float ABI), so the few libc functions it uses are
 * declared here and resolved from the player's own libc. */
#ifndef RX3_CORE_H
#define RX3_CORE_H

/* ---- types and libc ---- */
typedef unsigned int   size_t;
typedef int            ssize_t;
typedef long           off_t;
typedef unsigned char  uint8_t;
typedef unsigned short uint16_t;
typedef short          int16_t;
typedef unsigned int   uint32_t;
typedef unsigned long long uint64_t;
typedef unsigned long  pthread_t;

extern int      open(const char *, int, ...);
extern ssize_t  read(int, void *, size_t);
extern ssize_t  write(int, const void *, size_t);
extern int      close(int);
extern off_t    lseek(int, off_t, int);
extern void    *mmap(void *, size_t, int, int, int, off_t);
extern int      munmap(void *, size_t);
extern int      mprotect(void *, size_t, int);
extern void    *memcpy(void *, const void *, size_t);
extern void    *memset(void *, int, size_t);
extern int      memcmp(const void *, const void *, size_t);
extern size_t   strlen(const char *);
extern char    *getenv(const char *);
extern int      pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
extern int      usleep(unsigned int);
extern int      gettimeofday(void *, void *);

#define O_RDONLY 0
#define SEEK_SET 0
#define SEEK_END 2
#define PROT_READ  1
#define PROT_WRITE 2
#define PROT_EXEC  4
#define MAP_PRIVATE   2
#define MAP_ANONYMOUS 0x20
#define MAP_FAILED ((void *)-1)

/* Microseconds of gettimeofday, the clock juce::Time (and so the panel) uses. */
uint64_t rx3_now_us(void);

/* ---- log: one line on stderr ("RX3 rmx: ..."), which lands in rx3-player.log ---- */
void rx3_log_line(const char *message);
void rx3_log_number(const char *label, unsigned long value);

/* ---- hooks: a detour at a firmware function whose first eight bytes are `guard` ----
 * install returns a trampoline that runs the original function, or 0 (bytes differ, or the write failed). remove puts
 * the original bytes back; the trampoline stays mapped, so a thread still inside it finishes safely. */
struct rx3_hook { unsigned long address; uint8_t original[8]; void *trampoline; };
void *rx3_hook_install(struct rx3_hook *, unsigned long address, const uint8_t guard[8], void *replacement);
void rx3_hook_remove(struct rx3_hook *);

/* ---- input (rx3_input.c): pads, panel keys and the pad lights. Handlers run on the player's input thread: no
 * allocation, I/O or waiting. ---- */
#define RX3_NO_DECK 0xffffffffu
#define RX3_PAD_HOT_CUE   0u
#define RX3_PAD_BEAT_LOOP 1u
#define RX3_PAD_SLIP_LOOP 2u
#define RX3_PAD_BEAT_JUMP 3u
/* A pad: `operation` is 0 press, 2 or 3 release; `pad_mode` one of RX3_PAD_*, `pad_page` its SHIFT page (0 or 1). */
struct rx3_pad_event { unsigned int code, operation, channel, deck, pad_mode, pad_page; };
/* A panel key (uif::IKeyManager::sendKey): operation 0 press, 2 or 3 release, 4 a step of an endless knob, 5 an
 * analogue value with `raw` 0..1023 and `value` raw / 1023; channel 1 or 2 a mixer channel, 0 the master section. */
struct rx3_key_event { unsigned int key, operation, channel, raw; float value; };
/* Return nonzero to take the event from the player. */
typedef int (*rx3_pad_handler)(const struct rx3_pad_event *);
typedef int (*rx3_key_handler)(const struct rx3_key_event *);
/* Pad lights: after each LED refresh the handler says what a pad (0..7) or SHIFT shows; NATIVE leaves it alone. */
#define RX3_LIGHT_NATIVE 0u
#define RX3_LIGHT_ON     1u
#define RX3_LIGHT_DIM    2u
#define RX3_LIGHT_BLINK  3u
#define RX3_LIGHT_SHIFT  8u
struct rx3_light { unsigned int state; uint32_t rgb; };
typedef void (*rx3_light_fn)(unsigned int deck, unsigned int control, struct rx3_light *);
int rx3_input_keys(rx3_key_handler);
int rx3_input_pads(rx3_pad_handler);
int rx3_input_lights(rx3_light_fn);
void rx3_input_stop(void);
/* One key straight to the player, as the panel would send it (no handler sees it). 0 until the panel has sent one. */
int rx3_send_key(unsigned int key, unsigned int operation, unsigned int channel, unsigned int raw, float value);

/* ---- audio (rx3_audio.c): the master bus just before the microphone talkover attenuator, on the audio thread ---- */
struct rx3_stereo { float left, right; };
typedef void (*rx3_master_fn)(struct rx3_stereo *output, unsigned int frames);
int rx3_audio_master(rx3_master_fn);
void rx3_audio_stop(void);

/* ---- the screen (rx3_screen.c): one row of controls across the BEAT FX / X-PAD strip, shown by the BEAT FX tab ----
 * Every widget is touched as a slider (landing, moves and lift reach slider_set) and painted by `paint` with the brush.
 * Brush coordinates: x in screen pixels, y in the strip's window (control band RX3_PAD_BRUSH_TOP .. _BOTTOM; a box may
 * reach the strip's margins, 0 .. 80). box fills a rectangle (RGB888); text draws printable ASCII centred in x1..x2,
 * each letter whole or not at all: ink 0 light lettering for a dark face, 1 dark lettering for a bright face. */
#define RX3_PAD_BRUSH_TOP 21
#define RX3_PAD_BRUSH_BOTTOM 59
struct rx3_pad_brush {
    void (*box)(int x1, int y1, int x2, int y2, uint32_t rgb888);
    void (*text)(int x1, int x2, const char *ascii, unsigned int ink);
    uint32_t frame, face;
};
struct rx3_pad_row {
    unsigned char count;
    const unsigned char *weights;           /* each widget's share of the row's width */
    /* Touch thread: the finger's x as 0..RX3_PAD_SLIDER_MAX of the widget; `committed` on the lift. */
    void (*slider_set)(unsigned int widget, unsigned int value, unsigned int committed);
    /* Touch thread, while a finger is held: pixels above (negative) or below where it landed; 0 on the lift. */
    void (*vertical)(unsigned int widget, int offset);
    /* Watcher thread: nonzero when the row wants repainting. */
    int (*needs_refresh)(void);
    /* 1 when the row comes on screen, 0 when it goes. */
    void (*activate)(unsigned int active);
    /* Render thread. */
    void (*paint)(unsigned int widget, int x1, int x2, const struct rx3_pad_brush *);
};
#define RX3_PAD_SLIDER_MAX 1000u
void rx3_screen_row(const struct rx3_pad_row *);
/* Ask for the row to be shown (applied on the render thread). */
void rx3_screen_open(void);

/* ---- the module (../roll/rx3_rmx.c), called by the core ---- */
/* A native text the player draws, for this call only. */
struct rx3_text_observation { unsigned int layer; uint16_t box[4]; const uint16_t *text; unsigned int length; };
int rmx_start(void);                                     /* constructor; 0 = failed, everything native */
void rmx_text_observed(const struct rx3_text_observation *);   /* render thread */
int rmx_native_touch(int x, int y);                      /* touch thread, a new press: nonzero takes the gesture */
void rmx_report(void);                                   /* watcher thread, every 5 s */

#endif
