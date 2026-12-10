/* SPDX-License-Identifier: MPL-2.0 */
/* The roll's note values, the length of one roll in frames, and the soft limiter on the RMX's output. */
#ifndef RX3_RMX_ROLL_H
#define RX3_RMX_ROLL_H

#define RMXR_MAX_LOOP 262016u           /* the longest roll, frames (5.9 s at 44.1 kHz) */
#define RMXR_MIN_LOOP 16u
#define RMXR_LENGTHS 10u

/* Note values in sixteenths of a beat: 1/16 1/8 1/4 1/2 3/4 1 2 4 8 16 beats. */
static const unsigned int rmxr_sixteenths[RMXR_LENGTHS] = {1u, 2u, 4u, 8u, 12u, 16u, 32u, 64u, 128u, 256u};

/* Frames in `sixteenths`/16 of a beat at bpm100 / 100 beats per minute, at the
   sample rate, rounded to the nearest frame, and halved while it is over
   RMXR_MAX_LOOP. 0 for a tempo or rate that makes no sense. */
static inline unsigned int rmxr_loop_frames(unsigned int bpm100, unsigned int sixteenths,
                                            unsigned int rate)
{
    if (bpm100 < 2000u || bpm100 > 40000u || !sixteenths || rate < 8000u || rate > 192000u) return 0u;
    double frames = (double)rate * 6000.0 * (double)sixteenths / ((double)bpm100 * 16.0);
    while (frames > (double)RMXR_MAX_LOOP) frames *= 0.5;
    unsigned int whole = (unsigned int)(frames + 0.5);
    return whole < RMXR_MIN_LOOP ? RMXR_MIN_LOOP : whole;
}

/* Safety: a soft limiter for the module's output, and a ceiling for the roll's own level.
   Below RMXR_KNEE the signal is untouched; above it the excess is bent smoothly toward
   RMXR_CEIL (a rational curve, no libm), so nothing the roll or the layers add can leave
   +-RMXR_CEIL. NaN is taken to silence. */
#define RMXR_KNEE 0.90f
#define RMXR_CEIL 1.0f      /* 0 dBFS: transparent below the knee, never above full scale */

static inline float rmxr_soft(float x)
{
    if (!(x == x)) return 0.0f;
    float a = x < 0.0f ? -x : x;
    if (a <= RMXR_KNEE) return x;
    float over = (a - RMXR_KNEE) * (1.0f / (RMXR_CEIL - RMXR_KNEE));
    if (over > 1.0e6f) over = 1.0e6f;
    float y = RMXR_KNEE + (RMXR_CEIL - RMXR_KNEE) * over / (1.0f + over);
    return x < 0.0f ? -y : y;
}

static inline void rmxr_limit(float *io, unsigned int frames)
{
    for (unsigned int i = 0; i < frames * 2u; i++) io[i] = rmxr_soft(io[i]);
}

#endif
