/* pcaudio.c -- PC-only helper for running the player under qemu, without a sound card.
 *
 * Loaded after fbshim.so (LD_PRELOAD=/lib/fbshim.so:/tmp/pcaudio.so), so the shim's
 * hooks run first and call into these through RTLD_NEXT. Two things a PC lacks:
 *   - a sound card: the firmware's ALSA control queries fail and JUCE would open its
 *     streams with 0 channels. So: a stand-in control handle, pcm_info that succeeds,
 *     every stream stereo. run.sh swaps the chroot's asound.conf for null PCMs, writes are
 *     paced in real time, and master / headphones are copied to FIFOs that pc/audio-out.py
 *     plays on the DDJ-FLX4 plugged into the PC;
 *   - a guest /proc: the control shim's LED scan reads /hostproc/self/maps, which under qemu is the
 *     x86 emulator's map -- the scan then faults (this was the SIGSEGV). Redirected to
 *     /proc/self/maps, which qemu answers with the guest's map.
 *
 * Built like fbshim.so: -nostdlib, dlsym from the firmware's own libc (run.sh does it when pcaudio.so is missing):
 *   pc/arm-linux-gnueabi-gcc -march=armv7-a -shared -fPIC -O2 -fno-builtin -nostdlib -o pc/pcaudio.so pc/pcaudio.c */
extern void *dlsym(void *, const char *);
#define RTLD_NEXT ((void *)-1)
#define FAKE_CTL ((void *)0x12345)

int snd_ctl_open(void **ctl, const char *name, int mode)
{
    static int (*real)(void **, const char *, int);
    if (!real)
        real = (int (*)(void **, const char *, int))dlsym(RTLD_NEXT, "snd_ctl_open");
    if (real && real(ctl, name, mode) == 0)
        return 0;
    *ctl = FAKE_CTL;
    return 0;
}

int snd_ctl_close(void *ctl)
{
    static int (*real)(void *);
    if (ctl == FAKE_CTL)
        return 0;
    if (!real)
        real = (int (*)(void *))dlsym(RTLD_NEXT, "snd_ctl_close");
    return real(ctl);
}

int snd_ctl_pcm_info(void *ctl, void *info)
{
    static int (*real)(void *, void *);
    if (ctl == FAKE_CTL)
        return 0;
    if (!real)
        real = (int (*)(void *, void *))dlsym(RTLD_NEXT, "snd_ctl_pcm_info");
    return real(ctl, info);
}

int snd_pcm_hw_params_get_channels_min(const void *p, unsigned *v)
{
    (void)p;
    if (v) *v = 2;
    return 0;
}

int snd_pcm_hw_params_get_channels_max(const void *p, unsigned *v)
{
    (void)p;
    if (v) *v = 2;
    return 0;
}

int snd_pcm_hw_params_set_channels(void *pcm, void *p, unsigned c)
{
    static int (*real)(void *, void *, unsigned);
    if (!real)
        real = (int (*)(void *, void *, unsigned))dlsym(RTLD_NEXT, "snd_pcm_hw_params_set_channels");
    return real(pcm, p, c ? c : 2);
}

/* Which output each PCM handle is. fbshim.so opens the firmware's master as "rx3out" and its headphones as "rx3cue";
 * that call reaches this snd_pcm_open through RTLD_NEXT, so the name is the shim's target. */
#define OUT_NONE 0
#define OUT_MASTER 1
#define OUT_CUE 2
static struct { void *pcm; int kind; } outs[8];
static int kind_of(void *pcm)
{
    for (int i = 0; i < 8; i++)
        if (outs[i].pcm == pcm)
            return outs[i].kind;
    return OUT_NONE;
}
int snd_pcm_open(void **pcm, const char *name, int stream, int mode)
{
    static int (*real)(void **, const char *, int, int);
    if (!real)
        real = (int (*)(void **, const char *, int, int))dlsym(RTLD_NEXT, "snd_pcm_open");
    int r = real(pcm, name, stream, mode);
    int kind = OUT_NONE;
    if (r == 0 && stream == 0 && name && name[0] == 'r' && name[1] == 'x' && name[2] == '3')
        kind = name[3] == 'o' ? OUT_MASTER : name[3] == 'c' ? OUT_CUE : OUT_NONE;
    if (kind != OUT_NONE)
        for (int i = 0; i < 8; i++)
            if (!outs[i].pcm) {
                outs[i].pcm = *pcm;
                outs[i].kind = kind;
                break;
            }
    return r;
}
int snd_pcm_close(void *pcm)
{
    static int (*real)(void *);
    if (!real)
        real = (int (*)(void *))dlsym(RTLD_NEXT, "snd_pcm_close");
    for (int i = 0; i < 8; i++)
        if (outs[i].pcm == pcm)
            outs[i].pcm = 0, outs[i].kind = OUT_NONE;
    return real(pcm);
}

/* The sound itself: each block written to master or headphones is also copied, as it is (S24_LE stereo at 44.1 kHz,
 * what the firmware opens), into the FIFO /tmp/rx3pc-master or /tmp/rx3pc-cue that run.sh makes in the chroot.
 * pc/audio-out.py on the PC plays them on the DDJ-FLX4: master on outputs 1/2, headphones on 3/4. Opened read-write
 * and non-blocking, so the player never waits on the PC side and never gets SIGPIPE: with no reader, or a full pipe,
 * the copy is just dropped. Without the FIFOs (run.sh --no-sound) nothing is copied. */
extern int write(int, const void *, unsigned);
int open(const char *, int, int);
static int tap_fd(int kind)
{
    static int fd[3] = {-2, -2, -2};
    if (fd[kind] == -2)
        fd[kind] = open(kind == OUT_MASTER ? "/tmp/rx3pc-master" : "/tmp/rx3pc-cue", 02 | 04000 /* O_RDWR|O_NONBLOCK */, 0);
    return fd[kind];
}

/* The null PCM takes a block at once, so the firmware's audio thread would spin at
 * full speed under qemu (which crashes it). Pace each master block at 44.1 kHz on a
 * running clock, the way a card would; the other outputs just pass through. */
extern int usleep(unsigned);
extern int clock_gettime(int, void *);
static long long now_us(void)
{
    struct { long s, ns; } t;
    clock_gettime(1 /* CLOCK_MONOTONIC */, &t);
    return (long long)t.s * 1000000 + t.ns / 1000;
}
long snd_pcm_writei(void *pcm, const void *buf, unsigned long frames)
{
    static long (*real)(void *, const void *, unsigned long);
    static long long due;
    if (!real)
        real = (long (*)(void *, const void *, unsigned long))dlsym(RTLD_NEXT, "snd_pcm_writei");
    int kind = kind_of(pcm);
    if (kind == OUT_MASTER) {
        long long now = now_us();
        if (due < now - 100000)
            due = now;
        due += (unsigned)frames * 1000000u / 44100u;   /* 32-bit: no libgcc division with -nostdlib */
        if (due > now)
            usleep((unsigned)(due - now));
    }
    long r = real(pcm, buf, frames);
    if (kind != OUT_NONE && r > 0) {
        int fd = tap_fd(kind);
        if (fd >= 0)
            write(fd, buf, (unsigned)r * 8);
    }
    return r;
}

/* Their control-shim finds the firmware's LED table by scanning the regions listed in
 * /hostproc/self/maps (a real procfs, since the chroot's /proc is the firmware's fake
 * one). Under qemu-user that file is the x86 emulator's own map, so the scan walks
 * addresses the ARM guest does not have and the player dies with SIGSEGV. qemu answers
 * the literal path /proc/self/maps with the guest's map, so send the open there. */
static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}
int open(const char *path, int flags, int mode)
{
    static int (*real)(const char *, int, int);
    if (!real)
        real = (int (*)(const char *, int, int))dlsym(RTLD_NEXT, "open");
    if (path && same(path, "/hostproc/self/maps"))
        path = "/proc/self/maps";
    return real(path, flags, mode);
}
