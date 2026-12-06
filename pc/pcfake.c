/* pcfake.c -- a fake panel and touchscreen for the host helpers (rx3-fb-present, rx3-touch-bridge) on a PC.
 *
 * Native (x86-64) LD_PRELOAD for rx3-fb-present and rx3-touch-bridge, which on the
 * Pi talk to a real /dev/fbN (the DSI panel) and a real /dev/input/eventN:
 *
 *   FAKEFB_PATH   a regular file that answers the fb ioctls as a PANEL_W x PANEL_H,
 *                 32 bpp XRGB panel (one page); viewer.py shows it.
 *   FAKETOUCH_DEV a FIFO that answers the evdev ioctls as a touchscreen; viewer.py
 *                 writes native struct input_event records into it. PCFAKE_TOUCH
 *                 picks which kind (viewer.py must be told the same):
 *                   st (default) single touch, ABS_X 0..PANEL_W-1, ABS_Y 0..PANEL_H-1,
 *                                BTN_TOUCH (like the old resistive panels);
 *                   mt           type-B multitouch, ABS_MT_POSITION_X/Y 0..4095
 *                                (what hid-multitouch makes of a USB touch panel);
 *                   mt-swap      the same with the touch axes swapped, as on a
 *                                panel mounted the other way (RX3_TOUCH_SWAP_XY=1 fixes it).
 *
 * Every other fd goes to the real ioctl. Build:
 *   gcc -O2 -shared -fPIC -DPANEL_W=800 -DPANEL_H=480 -o pcfake.so pcfake.c -ldl
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <linux/fb.h>
#include <linux/input.h>

#ifndef PANEL_W
#define PANEL_W 800
#endif
#ifndef PANEL_H
#define PANEL_H 480
#endif
#define MAXFD 4096

static unsigned char kind[MAXFD];   /* 0 real, 1 fake fb, 2 fake touch */
static int multitouch(void)
{
    const char *p = getenv("PCFAKE_TOUCH");
    return p && !strncmp(p, "mt", 2);
}

static const char *env(const char *n, const char *d)
{
    const char *p = getenv(n);
    return (p && *p) ? p : d;
}

static void mark(int fd, const char *path)
{
    if (fd < 0 || fd >= MAXFD || !path)
        return;
    kind[fd] = 0;
    if (strcmp(path, env("FAKEFB_PATH", "/nonexistent")) == 0)
        kind[fd] = 1;
    else if (strcmp(path, env("FAKETOUCH_DEV", "/nonexistent")) == 0)
        kind[fd] = 2;
}

#define OPENW(name)                                                           \
    int name(const char *path, int flags, ...)                                \
    {                                                                         \
        static int (*real)(const char *, int, ...);                           \
        mode_t mode = 0;                                                      \
        int fd;                                                               \
        if (flags & (O_CREAT | __O_TMPFILE)) {                                \
            va_list ap;                                                       \
            va_start(ap, flags);                                              \
            mode = va_arg(ap, mode_t);                                        \
            va_end(ap);                                                       \
        }                                                                     \
        if (!real)                                                            \
            real = (int (*)(const char *, int, ...))dlsym(RTLD_NEXT, #name);  \
        fd = real(path, flags, mode);                                         \
        mark(fd, path);                                                       \
        return fd;                                                            \
    }
OPENW(open)
OPENW(open64)

#define OPENATW(name)                                                         \
    int name(int dirfd, const char *path, int flags, ...)                     \
    {                                                                         \
        static int (*real)(int, const char *, int, ...);                      \
        mode_t mode = 0;                                                      \
        int fd;                                                               \
        if (flags & (O_CREAT | __O_TMPFILE)) {                                \
            va_list ap;                                                       \
            va_start(ap, flags);                                              \
            mode = va_arg(ap, mode_t);                                        \
            va_end(ap);                                                       \
        }                                                                     \
        if (!real)                                                            \
            real = (int (*)(int, const char *, int, ...))dlsym(RTLD_NEXT, #name); \
        fd = real(dirfd, path, flags, mode);                                  \
        mark(fd, path);                                                       \
        return fd;                                                            \
    }
OPENATW(openat)
OPENATW(openat64)

int close(int fd)
{
    static int (*real)(int);
    if (!real)
        real = (int (*)(int))dlsym(RTLD_NEXT, "close");
    if (fd >= 0 && fd < MAXFD)
        kind[fd] = 0;
    return real(fd);
}

static int fb_ioctl(unsigned long req, void *arg)
{
    if (req == FBIOGET_VSCREENINFO && arg) {
        struct fb_var_screeninfo *v = arg;
        memset(v, 0, sizeof *v);
        v->xres = v->xres_virtual = PANEL_W;
        v->yres = v->yres_virtual = PANEL_H;
        v->bits_per_pixel = 32;
        v->red.offset = 16;  v->red.length = 8;
        v->green.offset = 8; v->green.length = 8;
        v->blue.offset = 0;  v->blue.length = 8;
        v->height = v->width = (unsigned)-1;
        return 0;
    }
    if (req == FBIOGET_FSCREENINFO && arg) {
        struct fb_fix_screeninfo *f = arg;
        memset(f, 0, sizeof *f);
        strcpy(f->id, "pcfake panel");
        f->smem_len = PANEL_W * PANEL_H * 4;
        f->type = FB_TYPE_PACKED_PIXELS;
        f->visual = FB_VISUAL_TRUECOLOR;
        f->line_length = PANEL_W * 4;
        return 0;
    }
    return 0;   /* PUT/PAN/BLANK/WAITFORVSYNC: accepted, nothing to do */
}

static void setbit(void *bits, unsigned long len, unsigned bit)
{
    if (bit / 8 < len)
        ((unsigned char *)bits)[bit / 8] |= (unsigned char)(1u << (bit % 8));
}

static int touch_ioctl(unsigned long req, void *arg)
{
    unsigned long len = _IOC_SIZE(req);
    unsigned nr = _IOC_NR(req);

    if (_IOC_TYPE(req) != 'E' || !arg) {
        errno = ENOTTY;
        return -1;
    }
    if (nr == _IOC_NR(EVIOCGNAME(0))) {
        const char *n = "pcfake touch";
        size_t k = strlen(n) + 1;
        if (k > len) k = len;
        memcpy(arg, n, k);
        return (int)k;
    }
    if (nr >= 0x20 && nr < 0x40) {               /* EVIOCGBIT(ev, len) */
        unsigned ev = nr - 0x20;
        memset(arg, 0, len);
        if (ev == 0) {
            setbit(arg, len, EV_SYN); setbit(arg, len, EV_KEY); setbit(arg, len, EV_ABS);
        } else if (ev == EV_KEY) {
            setbit(arg, len, BTN_TOUCH);
        } else if (ev == EV_ABS) {
            setbit(arg, len, ABS_X); setbit(arg, len, ABS_Y);
            if (multitouch()) {
                setbit(arg, len, ABS_MT_SLOT); setbit(arg, len, ABS_MT_TRACKING_ID);
                setbit(arg, len, ABS_MT_POSITION_X); setbit(arg, len, ABS_MT_POSITION_Y);
            }
        }
        return (int)len;
    }
    if (nr >= 0x40 && nr < 0x80) {               /* EVIOCGABS(abs) */
        unsigned code = nr - 0x40;
        struct input_absinfo *ai = arg;
        memset(ai, 0, sizeof *ai);
        if (multitouch()) {                      /* hid-multitouch: device units, not pixels */
            if (code == ABS_MT_SLOT) { ai->maximum = 9; return 0; }
            if (code == ABS_MT_TRACKING_ID) { ai->maximum = 65535; return 0; }
            if (code == ABS_X || code == ABS_Y || code == ABS_MT_POSITION_X || code == ABS_MT_POSITION_Y) {
                ai->maximum = 4095;
                return 0;
            }
        } else if (code == ABS_X || code == ABS_Y) {
            ai->maximum = (code == ABS_X ? PANEL_W : PANEL_H) - 1;
            return 0;
        }
        errno = EINVAL;                          /* single touch: no ABS_MT_* */
        return -1;
    }
    return 0;
}

int ioctl(int fd, unsigned long req, ...)
{
    static int (*real)(int, unsigned long, ...);
    void *arg;
    va_list ap;

    va_start(ap, req);
    arg = va_arg(ap, void *);
    va_end(ap);
    if (!real)
        real = (int (*)(int, unsigned long, ...))dlsym(RTLD_NEXT, "ioctl");
    if (fd >= 0 && fd < MAXFD && kind[fd] == 1)
        return fb_ioctl(req, arg);
    if (fd >= 0 && fd < MAXFD && kind[fd] == 2)
        return touch_ioctl(req, arg);
    return real(fd, req, arg);
}
