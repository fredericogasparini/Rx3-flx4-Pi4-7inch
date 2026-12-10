/* SPDX-License-Identifier: MPL-2.0 */
/* The second tempo engine of the Roll, "RMX-1000 style": it works on the ATTACKS of the music and not on a
 * periodicity of the whole signal. It is chosen at run time with the key `engine=rmx|ours` (default rmx);
 * the other engine is rx3_rmx_tempo.h, left exactly as it was. No allocation, no I/O, no libm, no integer
 * division in the audio path; the caller owns the state. Original code, written from a description of the
 * method; the numbers it shares with it are constants measured by the analysis, not code. Not tried on a
 * console, nor on real music.
 *
 * From the method of the RMX-1000 (as analysed):
 *   - the mono signal (L+R)/2 goes through three bands (kick, body and snare, hats), is rectified and
 *     followed by peak followers; a rise of a band over its own level is a candidate attack, confirmed after
 *     a short window; the time of the attack is the time of the rise (the decision is late, the instant is not);
 *   - every new attack is paired with the 7 before it; each interval becomes a BPM and goes, with a +-7 ms
 *     tolerance, into a HISTOGRAM of 40..199 BPM that slowly forgets; a candidate tempo is scored with the
 *     harmonic sum of the bins at c, 2c/3 (c >= 60) and c/2 (c >= 80), each a sum of three bins;
 *   - a beat GRID is hooked to the attacks.
 * OUR OWN CHOICES (the analysis did not find how the RMX-1000 picks the tempo it shows, so none of this is
 * "as the original"):
 *   - the weight of a pair is the PRODUCT of the two strengths (a sum gives every lag of an evenly spaced hat
 *     pattern the same total; a product rewards kick after kick); the strength of an attack is its rise over
 *     the level before it times a weight per band (low 1, mid 0.35, high 0.2: a hat shows in two bands); a
 *     low-band rise counts only when it is at least half of the rise of the other two (a hat has a little
 *     low end too);
 *   - the tempo shown is the best harmonic score, moved up by octaves while the double has at least 0.6 of its
 *     support, refined by the centroid of the histogram around it, and kept in 90..180 BPM by halving or
 *     doubling (1.5 % margin, so a tempo near an edge does not jump between octaves);
 *   - the lock needs enough weight in the histogram, a peak that stands clear of the rest and the same tempo
 *     (within 4 %, octaves ignored) in three evaluations (every 0.2 s); another tempo takes over when it beats
 *     the held one by 25 % in three in a row; a held lock lets go after ~12 s of nothing usable; ~1.5 s of
 *     silence forgets everything; the histogram's half-life is 3.5 s;
 *   - the grid: the attacks of the last ~3 beats (at least 1.6 s) vote, with the square of their strength less
 *     their age, for the phase of a beat; the best phase nudges the grid when it is near it and replaces it
 *     when another phase is 1.3 times stronger in two votes in a row (the kick coming back off the old grid
 *     after a break).
 * The result goes to the same published fields of struct rmxt_state that the other engine fills (pub_bpm100,
 * pub_locked, pub_conf100, pub_since, pub_period_frames), so rmxt_pick, the loop bar and the retime work
 * unchanged; the onset curve of rmxt_state stays empty. The player's BPM is not used by this engine (rmxt_pick
 * still falls back to it, then to TAP, while this engine is not locked).
 * Delay: about 2 to 5 s of music to lock; once locked the grid is within a few ms of the attacks.
 */
#ifndef RX3_RMX_ONSET_H
#define RX3_RMX_ONSET_H

#include "rx3_rmx_tempo.h"

#define RMXN_HOP 32u                    /* frames per detection step (the block of the DSP side) */
#define RMXN_RING 32u                   /* attacks kept; a power of two */
#define RMXN_RING_MASK (RMXN_RING - 1u)
#define RMXN_PAIRS 7u                   /* a new attack is paired with the 7 before it */
#define RMXN_BPM_LO 40u
#define RMXN_BPM_HI 199u
#define RMXN_BINS (RMXN_BPM_HI - RMXN_BPM_LO + 1u)
#define RMXN_MIN_MASS 1.5f              /* histogram weight needed before a tempo counts */
#define RMXN_CONF_MIN 3.5f              /* best score over the mean score */
#define RMXN_WEAK_EVALS 60u             /* evaluations (~0.2 s) without a usable histogram before a lock is let go */
#define RMXN_MIN_EVENTS 6u              /* attacks heard before the first lock */

enum { RMXN_ST_IDLE = 0, RMXN_ST_CAND = 1, RMXN_ST_COOL = 2 };

struct rmxn_state {
    /* fixed at reset */
    float a_lo, a_mid, a_hi;            /* one-pole coefficients: ~250 Hz, ~5 kHz, ~6 kHz */
    float dec[3], ref_k[3];             /* peak-follower decay per frame, level smoothing per step */
    float ratio[3], weight[3];
    unsigned int conf_steps[3], cool_steps[3], lat[3];
    float k_bpm, tol, frames_per_ms, hist_decay;
    unsigned int merge_frames, flush_frames, silence_frames, eval_steps;
    /* audio thread only */
    float l1, l2, l3, l4, l6;           /* filter states */
    float env[3], ref[3], peak[3], ref_at[3];
    float mx1, mx2, r1, r2;             /* the mid and high peaks while a low-band attack is confirmed, and their levels before it */
    float mpeak;                        /* largest |mono| in this step */
    unsigned int fill, clock;           /* frames in this step; frames at the last step edge */
    unsigned int st[3], left[3], t0[3];
    unsigned int pend, pend_t;          /* an attack waiting to be merged with the other bands */
    float pend_f;
    unsigned int silent, eval_count;
    float hist[RMXN_BINS], sm[RMXN_BINS], score[RMXN_BINS];
    unsigned int ev_t[RMXN_RING];
    float ev_f[RMXN_RING];
    unsigned int ev_head, ev_n, events_total;
    /* tracker */
    float c0, scale;                    /* held tempo (raw, 40..199) and the factor to the 90..180 window */
    unsigned int have, agree, disagree, weak, locked;
    /* grid */
    float period, inv_period, since;
    unsigned int beat_valid, off_votes;
    unsigned int assist1, assist2;      /* the player's tempo x 100: the master deck and the other one, 0 = none (set by the caller) */
    unsigned int grid_bpm100;           /* the tempo the grid's period was made from, 0 = none */
    float level;                        /* the loudness of the music lately (a slow peak follower): the thresholds follow it, so the volume does not matter */
    float level_decay;                  /* per step: half-life of about 4 s */
    unsigned int force_bpm100;          /* a tempo chosen by hand, x 100 (0 = none): the grid's period is this one, whatever is heard (set by the caller) */
    unsigned int grid_steps, grid_count; /* the grid's period is checked every grid_steps steps (10 ms), not only at each tempo evaluation */
};

/* The player's tempo of the two decks (x 100, 0 = none): with it the grid needs only its phase from the audio, which
   three attacks give, instead of a lock of the tempo. The caller's thread is the audio thread. */
static inline void rmxn_assist(struct rmxn_state *s, unsigned int deck_bpm100, unsigned int other_bpm100)
{
    s->assist1 = deck_bpm100; s->assist2 = other_bpm100;
}

/* A tempo chosen by hand (x 100, 0 = none, back to what is heard). The caller's thread is the audio thread. */
static inline void rmxn_force(struct rmxn_state *s, unsigned int bpm100) { s->force_bpm100 = bpm100; }

static inline void rmxn_forget(struct rmxn_state *s, struct rmxt_state *out)
{
    for (unsigned int i = 0; i < RMXN_BINS; i++) s->hist[i] = 0.0f;
    for (unsigned int i = 0; i < RMXN_RING; i++) { s->ev_t[i] = 0u; s->ev_f[i] = 0.0f; }
    for (unsigned int b = 0; b < 3u; b++) { s->st[b] = RMXN_ST_IDLE; s->ref[b] = 0.0f; s->env[b] = 0.0f; }
    s->ev_head = s->ev_n = s->events_total = 0u;
    s->pend = 0u;
    s->have = s->agree = s->disagree = s->weak = s->locked = 0u;
    s->c0 = 0.0f; s->scale = 0.0f;
    s->period = s->inv_period = s->since = 0.0f;
    s->beat_valid = s->off_votes = 0u; s->grid_bpm100 = 0u;
    out->pub_locked = 0u; out->pub_conf100 = 0u; out->pub_period_frames = 0u; out->pub_grid_bpm100 = 0u;
}

static inline void rmxn_reset(struct rmxn_state *s, unsigned int rate)
{
    unsigned char *b = (unsigned char *)s;
    for (unsigned long i = 0; i < sizeof *s; i++) b[i] = 0;
    if (rate < 8000u) rate = 44100u;
    const float r = (float)rate;
    float w = 6.2832f * 250.0f / r;  s->a_lo = w / (1.0f + w);      /* w/(1+w): a one-pole without exp() */
    w = 6.2832f * 5000.0f / r;       s->a_mid = w / (1.0f + w);
    w = 6.2832f * 6000.0f / r;       s->a_hi = w / (1.0f + w);
    s->dec[0] = 1.0f - 1.0f / (0.040f * r);   /* peak followers: 40, 8 and 4 ms */
    s->dec[1] = 1.0f - 1.0f / (0.008f * r);
    s->dec[2] = 1.0f - 1.0f / (0.004f * r);
    s->ref_k[0] = (float)RMXN_HOP / (0.100f * r);   /* the level an attack must rise over: 100, 30 and 10 ms */
    s->ref_k[1] = (float)RMXN_HOP / (0.030f * r);
    s->ref_k[2] = (float)RMXN_HOP / (0.010f * r);
    s->ratio[0] = 1.5f; s->ratio[1] = 1.8f; s->ratio[2] = 2.0f;
    s->weight[0] = 1.0f; s->weight[1] = 0.35f; s->weight[2] = 0.2f;
    s->frames_per_ms = r * 0.001f;
    s->conf_steps[0] = (unsigned int)(0.012f * r / (float)RMXN_HOP);   /* confirmation: 12, 8 and 6 ms */
    s->conf_steps[1] = (unsigned int)(0.008f * r / (float)RMXN_HOP);
    s->conf_steps[2] = (unsigned int)(0.006f * r / (float)RMXN_HOP);
    s->cool_steps[0] = (unsigned int)(0.030f * r / (float)RMXN_HOP);
    s->cool_steps[1] = (unsigned int)(0.020f * r / (float)RMXN_HOP);
    s->cool_steps[2] = (unsigned int)(0.020f * r / (float)RMXN_HOP);
    s->lat[0] = 0u; s->lat[1] = 0u; s->lat[2] = 0u;                     /* frames from the real attack to its detection */
    s->k_bpm = 60.0f * r;
    s->tol = 0.007f * r;
    s->merge_frames = (unsigned int)(0.020f * r);
    s->flush_frames = (unsigned int)(0.040f * r);
    s->silence_frames = (unsigned int)(1.5f * r);
    s->eval_steps = (unsigned int)(0.2f * r / (float)RMXN_HOP);
    s->level = 0.0f;
    {   /* 0.5 ^ (step / 4 s), to the second order: no libm */
        float x = 0.693147f * (float)RMXN_HOP / (4.0f * r);
        s->level_decay = 1.0f - x + 0.5f * x * x;
    }
    s->grid_steps = (unsigned int)(0.010f * r / (float)RMXN_HOP);     /* a hundredth of a second */
    if (!s->grid_steps) s->grid_steps = 1u;
    {   /* half-life of the histogram: 3.5 s; exp(-x) to the second order for one evaluation step */
        float x = 0.693147f * ((float)s->eval_steps * (float)RMXN_HOP / r) * (1.0f / 3.5f);
        s->hist_decay = 1.0f - x + 0.5f * x * x;
    }
}

/* A weight put at a fractional BPM, split linearly between the two bins around it. */
static inline void rmxn_splat(float *h, float bpm, float w)
{
    float p = bpm - (float)RMXN_BPM_LO;
    if (p < 0.0f || p >= (float)(RMXN_BINS - 1u)) return;
    unsigned int i = (unsigned int)p;
    float fr = p - (float)i;
    h[i] += w * (1.0f - fr);
    h[i + 1u] += w * fr;
}

/* The beat phase: every attack of the last ~3 beats votes, with its strength, for the instants at which a
   beat could have been. The best one is a candidate grid; it nudges the grid when it is near it and
   replaces it when it is much stronger twice in a row. Times are "frames ago" (ages). */
static inline void rmxn_vote(struct rmxn_state *s)
{
    const float P = s->period, inv = s->inv_period;
    if (!(P > 0.0f)) return;
    float age[RMXN_RING], f[RMXN_RING];
    unsigned int n = 0u;
    float horizon = 3.2f * P;                             /* the last ~3 beats, and at least 1.6 s */
    if (horizon < 1600.0f * s->frames_per_ms) horizon = 1600.0f * s->frames_per_ms;
    const float inv_horizon = 1.0f / horizon;
    for (unsigned int k = 0; k < s->ev_n; k++) {
        unsigned int idx = (s->ev_head - 1u - k) & RMXN_RING_MASK;
        float a = (float)(s->clock - s->ev_t[idx]);
        if (a > horizon) break;
        age[n] = a; f[n] = s->ev_f[idx] * s->ev_f[idx] * (1.0f - 0.5f * a * inv_horizon); n++;
    }
    if (n < (s->beat_valid ? 2u : 3u)) return;
    float w = 0.07f * P;                                 /* the width of a beat: 7 % of the period, at least 2 ms */
    if (w < 2.0f * s->frames_per_ms) w = 2.0f * s->frames_per_ms;
    const float inv_w = 1.0f / w;
    float best_sc = -1.0f, best_since = 0.0f;
    for (unsigned int j = 0; j < n; j++) {
        float sc = 0.0f, num = 0.0f;
        for (unsigned int i = 0; i < n; i++) {
            float x = age[j] - age[i];                   /* attack i is x frames after the beat at attack j */
            int m = (int)(x * inv + 16.5f);
            float d = x - ((float)m - 16.0f) * P;
            float ad = d < 0.0f ? -d : d;
            if (ad < w) { float wt = f[i] * (1.0f - ad * inv_w); sc += wt; num += wt * d; }
        }
        if (sc > best_sc && sc > 1e-6f) {
            best_sc = sc;
            float cs = age[j] - num / sc;               /* the beat, refined by the attacks around it */
            int m = (int)(cs * inv);
            cs -= (float)m * P;
            if (cs < 0.0f) cs += P;
            best_since = cs;
        }
    }
    if (best_sc <= 0.0f) return;
    if (!s->beat_valid) { s->since = best_since; s->beat_valid = 1u; s->off_votes = 0u; return; }
    float cur = 0.0f;
    for (unsigned int i = 0; i < n; i++) {
        float x = s->since - age[i];
        int m = (int)(x * inv + 16.5f);
        float d = x - ((float)m - 16.0f) * P;
        float ad = d < 0.0f ? -d : d;
        if (ad < w) cur += f[i] * (1.0f - ad * inv_w);
    }
    float dd = best_since - s->since;
    { int m = (int)(dd * inv + 16.5f); dd -= ((float)m - 16.0f) * P; }
    float add = dd < 0.0f ? -dd : dd;
    if (add < 0.10f * P) {
        s->since += 0.3f * dd; s->off_votes = 0u;
    } else if (best_sc > 1.3f * cur && best_sc > 0.5f) {
        if (++s->off_votes >= 2u) { s->since = best_since; s->off_votes = 0u; }
    } else s->off_votes = 0u;
    if (s->since < 0.0f) s->since += P;
    if (s->since >= P) s->since -= P;
}

/* An attack, in time order: pair it with the 7 before it into the histogram, keep it for the grid. */
static inline void rmxn_commit(struct rmxn_state *s, unsigned int t, float f)
{
    const unsigned int pairs = s->ev_n < RMXN_PAIRS ? s->ev_n : RMXN_PAIRS;
    const float dt_min = s->k_bpm * (1.0f / 201.0f), dt_max = s->k_bpm * (1.0f / 39.0f);
    for (unsigned int k = 1; k <= pairs; k++) {
        unsigned int idx = (s->ev_head - k) & RMXN_RING_MASK;
        float dt = (float)(t - s->ev_t[idx]);
        if (!(dt >= dt_min && dt <= dt_max)) continue;          /* also skips a negative gap (a huge unsigned) */
        float w = f * s->ev_f[idx];
        if (w < 0.01f) continue;
        rmxn_splat(s->hist, s->k_bpm / dt, 0.5f * w);
        rmxn_splat(s->hist, s->k_bpm / (dt + s->tol), 0.25f * w);
        rmxn_splat(s->hist, s->k_bpm / (dt - s->tol), 0.25f * w);
    }
    s->ev_t[s->ev_head & RMXN_RING_MASK] = t;
    s->ev_f[s->ev_head & RMXN_RING_MASK] = f;
    s->ev_head = (s->ev_head + 1u) & RMXN_RING_MASK;
    if (s->ev_n < RMXN_RING) s->ev_n++;
    s->events_total++;
    if (s->period > 0.0f) rmxn_vote(s);
}

/* A detected attack of one band: the attacks of the three bands that fall within 20 ms are one attack. */
static inline void rmxn_push(struct rmxn_state *s, unsigned int t, float f)
{
    if (s->pend) {
        int d = (int)(t - s->pend_t);
        if (d < 0) d = -d;
        if ((unsigned int)d <= s->merge_frames) {
            float hi = f > s->pend_f ? f : s->pend_f, lo = f > s->pend_f ? s->pend_f : f;
            s->pend_f = hi + 0.5f * lo;
            if (s->pend_f > 1.0f) s->pend_f = 1.0f;
            if ((int)(t - s->pend_t) < 0) s->pend_t = t;
            return;
        }
        rmxn_commit(s, s->pend_t, s->pend_f);
    }
    s->pend = 1u; s->pend_t = t; s->pend_f = f;
}

/* Is `b` the tempo `a`, or its half or double? */
static inline int rmxn_same(float a, float b)
{
    float r = b / a;
    return (r > 0.96f && r < 1.04f) || (r > 1.92f && r < 2.08f) || (r > 0.48f && r < 0.52f);
}

static inline void rmxn_window(struct rmxn_state *s, float *tempo, float *scale)
{
    float v = s->c0, k = 1.0f;
    while (v < 88.65f) { v *= 2.0f; k *= 2.0f; }                /* 90 less 1.5 % */
    while (v > 182.7f) { v *= 0.5f; k *= 0.5f; }                /* 180 plus 1.5 % */
    *tempo = v; *scale = k;
}

/* Every ~0.2 s: score the histogram, choose the tempo, follow or change the held one, publish. */
static inline void rmxn_evaluate_tempo(struct rmxn_state *s, struct rmxt_state *out)
{
    float *h = s->hist, mass = 0.0f;
    for (unsigned int i = 0; i < RMXN_BINS; i++) {
        s->sm[i] = h[i] + (i > 0u ? h[i - 1u] : 0.0f) + (i + 1u < RMXN_BINS ? h[i + 1u] : 0.0f);
        mass += h[i];
    }
    float total = 0.0f, best = -1.0f;
    unsigned int best_i = 0u;
    for (unsigned int i = 0; i < RMXN_BINS; i++) {
        unsigned int c = RMXN_BPM_LO + i;
        float v = s->sm[i];
        if (c >= 60u) v += s->sm[(unsigned int)((float)c * 0.6666667f + 0.5f) - RMXN_BPM_LO];   /* 1.5 beats */
        if (c >= 80u) v += s->sm[(c >> 1) - RMXN_BPM_LO];                                        /* 2 beats */
        s->score[i] = v;
        total += v;
        if (v > best) { best = v; best_i = i; }
    }
    float conf = best / (total * (1.0f / (float)RMXN_BINS) + 1e-12f);
    out->pub_conf100 = (unsigned int)(conf * 100.0f > 60000.0f ? 60000.0f : conf * 100.0f);
    /* the double is the beat when it has most of the support of the half */
    unsigned int c = RMXN_BPM_LO + best_i;
    while (2u * c <= RMXN_BPM_HI && s->sm[2u * c - RMXN_BPM_LO] >= 0.6f * s->sm[c - RMXN_BPM_LO]) c *= 2u;
    /* the tempo between the bins: the centroid of the histogram around the bin, centred again twice (the best
       bin can sit a little to one side of the true tempo) */
    float fine = (float)c;
    for (unsigned int pass = 0; pass < 3u; pass++) {
        int mid = (int)(fine + 0.5f) - (int)RMXN_BPM_LO;
        float num = 0.0f, den = 0.0f;
        for (int j = mid - 3; j <= mid + 3; j++) {
            if (j < 0 || j >= (int)RMXN_BINS) continue;
            num += (float)(RMXN_BPM_LO + (unsigned int)j) * h[j]; den += h[j];
        }
        if (den <= 0.0f) break;
        fine = num / den;
    }
    /* the histogram forgets: half-life ~3.5 s */
    for (unsigned int i = 0; i < RMXN_BINS; i++) { h[i] *= s->hist_decay; if (h[i] < 1e-9f) h[i] = 0.0f; }

    if (mass < RMXN_MIN_MASS || conf < RMXN_CONF_MIN) {
        s->weak++; if (!s->locked) s->agree = 0u;
        if (s->weak >= RMXN_WEAK_EVALS && s->locked) {
            s->locked = 0u; s->have = 0u; s->beat_valid = 0u; s->agree = 0u;
            out->pub_locked = 0u; out->pub_period_frames = 0u;
        }
        return;
    }
    s->weak = 0u;
    if (!s->have) { s->c0 = fine; s->have = 1u; s->agree = 1u; s->disagree = 0u; }
    else if (rmxn_same(s->c0, fine)) {
        float r = fine / s->c0, t = r > 1.5f ? fine * 0.5f : r < 0.75f ? fine * 2.0f : fine;
        s->c0 += 0.35f * (t - s->c0);
        s->agree++; s->disagree = 0u;
    } else if (!s->locked) {
        s->c0 = fine; s->agree = 1u; s->disagree = 0u;
    } else {
        float s0 = 0.0f;                                          /* the held tempo's own support, in any octave */
        for (unsigned int k = 0; k < 3u; k++) {
            float v = k == 0u ? s->c0 : k == 1u ? 2.0f * s->c0 : 0.5f * s->c0;
            if (v < (float)RMXN_BPM_LO || v > (float)RMXN_BPM_HI - 1.0f) continue;
            int lo = (int)(v * 0.97f) - (int)RMXN_BPM_LO, hi = (int)(v * 1.03f + 1.0f) - (int)RMXN_BPM_LO;
            if (lo < 0) lo = 0;
            if (hi >= (int)RMXN_BINS) hi = (int)RMXN_BINS - 1;
            for (int j = lo; j <= hi; j++) if (s->score[j] > s0) s0 = s->score[j];
        }
        if (best > 1.25f * s0) {
            if (++s->disagree >= 3u) { s->c0 = fine; s->agree = 1u; s->disagree = 0u; s->beat_valid = 0u; s->off_votes = 0u; }
        } else s->disagree = 0u;
    }
    if (!s->locked && s->agree >= 3u && s->events_total >= RMXN_MIN_EVENTS) { s->locked = 1u; s->scale = 0.0f; s->beat_valid = 0u; }
    if (s->locked) {
        float v = s->c0 * s->scale;
        if (s->scale <= 0.0f || v < 88.65f || v > 182.7f) rmxn_window(s, &v, &s->scale);
        float shown = v < 90.0f ? 90.0f : v > 180.0f ? 180.0f : v;
        out->pub_bpm100 = (unsigned int)(shown * 100.0f + 0.5f);
        out->pub_locked = 1u;
    }
}

/* The period of the beat grid. Locked on the audio: the tempo heard, with the exact number of the deck that is within
   3 % of it (the nearest of the two; half and double count). Not locked: the master deck's tempo, in 90..180, so the
   grid is there after three attacks instead of after the seconds a lock takes. Neither: no grid. A period that moves by
   less than 0.5 % keeps the phase; another one starts a new vote. */
static inline void rmxn_grid_period(struct rmxn_state *s, struct rmxt_state *out)
{
    unsigned int bpm100 = 0u;
    if (s->force_bpm100 >= 4000u && s->force_bpm100 <= 30000u) bpm100 = s->force_bpm100;      /* chosen by hand: as it is */
    else if (s->locked && out->pub_bpm100 >= 4000u && out->pub_bpm100 <= 30000u) {
        bpm100 = rmxt_fold(out->pub_bpm100);
        unsigned int gap = 300u, exact = rmxt_snap(bpm100, s->assist1, &gap), other = rmxt_snap(bpm100, s->assist2, &gap);
        if (other) exact = other;
        if (exact) bpm100 = exact;
    } else if (s->assist1 >= 4000u && s->assist1 <= 30000u) bpm100 = rmxt_fold(s->assist1);
    if (bpm100 != s->grid_bpm100) {
        float P = bpm100 ? s->k_bpm * 100.0f / (float)bpm100 : 0.0f;
        float r = s->period > 0.0f && P > 0.0f ? P / s->period : 0.0f;
        if (!(r > 0.995f && r < 1.005f)) { s->beat_valid = 0u; s->off_votes = 0u; s->since = 0.0f; }
        s->period = P;
        s->inv_period = P > 0.0f ? 1.0f / P : 0.0f;
        if (s->since >= P) s->since = 0.0f;
        s->grid_bpm100 = bpm100;
    }
    if (s->period > 0.0f && !s->beat_valid) rmxn_vote(s);
}

static inline void rmxn_evaluate(struct rmxn_state *s, struct rmxt_state *out)
{
    rmxn_evaluate_tempo(s, out);
    rmxn_grid_period(s, out);
}

static inline void rmxn_step(struct rmxn_state *s, struct rmxt_state *out)
{
    s->clock += RMXN_HOP;
    /* The thresholds follow the loudness of the music, so a master turned down (or a quiet bus) is heard the same way. */
    s->level *= s->level_decay;
    if (s->mpeak > s->level) s->level = s->mpeak;
    const float lvl = s->level > 1e-6f ? s->level : 1e-6f;
    if (s->mpeak < 1e-3f * lvl || s->mpeak < 1e-7f) {
        if (s->silent < 0x40000000u) {
            s->silent += RMXN_HOP;
            if (s->silent >= s->silence_frames && s->silent - RMXN_HOP < s->silence_frames) rmxn_forget(s, out);
        }
    } else s->silent = 0u;
    s->mpeak = 0.0f;
    /* no denormals when the signal stops */
    if (s->l1 < 1e-15f && s->l1 > -1e-15f) s->l1 = 0.0f;
    if (s->l2 < 1e-15f && s->l2 > -1e-15f) s->l2 = 0.0f;
    if (s->l3 < 1e-15f && s->l3 > -1e-15f) s->l3 = 0.0f;
    if (s->l4 < 1e-15f && s->l4 > -1e-15f) s->l4 = 0.0f;
    if (s->l6 < 1e-15f && s->l6 > -1e-15f) s->l6 = 0.0f;
    for (unsigned int b = 0; b < 3u; b++) {
        float e = s->env[b];
        if (e < 1e-15f) { e = 0.0f; s->env[b] = 0.0f; }
        float r = s->ref[b];
        const float floor_level = 0.004f * lvl;   /* was 0.003 of full scale: now 0.4 % of the recent loudness */
        if (s->st[b] == RMXN_ST_IDLE) {
            if (e > floor_level && e > s->ratio[b] * r) {
                s->st[b] = RMXN_ST_CAND; s->left[b] = s->conf_steps[b];
                s->peak[b] = e; s->ref_at[b] = r; s->t0[b] = s->clock - RMXN_HOP / 2u;
                if (b == 0u) { s->mx1 = s->env[1]; s->mx2 = s->env[2]; s->r1 = s->ref[1]; s->r2 = s->ref[2]; }
            }
        } else if (s->st[b] == RMXN_ST_CAND) {
            if (e > s->peak[b]) s->peak[b] = e;
            if (b == 0u) { if (s->env[1] > s->mx1) s->mx1 = s->env[1]; if (s->env[2] > s->mx2) s->mx2 = s->env[2]; }
            if (s->left[b] == 0u || --s->left[b] == 0u) {
                float f = s->weight[b] * (s->peak[b] - s->ref_at[b]) / s->peak[b];
                /* A low-band rise counts only when it is at least half of the rise of the mid and high bands: the
                   broadband burst of a hat has a little low end too (about a quarter), a kick has far more. */
                if (b == 0u) {
                    float up1 = s->mx1 - s->r1, up2 = s->mx2 - s->r2;
                    if (up1 < 0.0f) up1 = 0.0f;
                    if (up2 < 0.0f) up2 = 0.0f;
                    if (s->peak[0] - s->ref_at[0] < 0.5f * (up1 + up2)) f = 0.0f;
                }
                if (f > 0.0f) rmxn_push(s, s->t0[b] - s->lat[b], f > 1.0f ? 1.0f : f);
                s->st[b] = RMXN_ST_COOL; s->left[b] = s->cool_steps[b];
            }
        } else {
            if (s->left[b]) s->left[b]--;
            else if (e < 1.25f * r + floor_level) s->st[b] = RMXN_ST_IDLE;
        }
        s->ref[b] = r + s->ref_k[b] * (e - r);
    }
    if (s->pend && s->clock - s->pend_t >= s->flush_frames) { s->pend = 0u; rmxn_commit(s, s->pend_t, s->pend_f); }
    if (s->beat_valid && s->period > 0.0f) {
        s->since += (float)RMXN_HOP;
        if (s->since >= s->period) s->since -= s->period;
    }
    if (++s->eval_count >= s->eval_steps) { s->eval_count = 0u; s->grid_count = 0u; rmxn_evaluate(s, out); }
    /* Between two evaluations of the tempo the grid's period is checked every 10 ms (audio thread: no reading of the console). */
    else if (++s->grid_count >= s->grid_steps) { s->grid_count = 0u; rmxn_grid_period(s, out); }
}

/* Listen to `frames` interleaved stereo frames; the audio is not changed. The result goes to `out`. */
static inline void rmxn_process(struct rmxn_state *s, struct rmxt_state *out, const float *io, unsigned int frames)
{
    float l1 = s->l1, l2 = s->l2, l3 = s->l3, l4 = s->l4, l6 = s->l6;
    float e0 = s->env[0], e1 = s->env[1], e2 = s->env[2], mp = s->mpeak;
    const float a_lo = s->a_lo, a_mid = s->a_mid, a_hi = s->a_hi;
    const float d0 = s->dec[0], d1 = s->dec[1], d2 = s->dec[2];
    for (unsigned int i = 0; i < frames; i++) {
        float m = 0.5f * (io[i * 2u] + io[i * 2u + 1u]);
        l1 += a_lo * (m - l1);                 /* low: two one-poles at ~250 Hz */
        l2 += a_lo * (l1 - l2);
        float h1 = m - l1;                     /* mid: high-passed twice at ~250 Hz, then low-passed at ~5 kHz */
        l3 += a_lo * (h1 - l3);
        float h2 = h1 - l3;
        l4 += a_mid * (h2 - l4);
        l6 += a_hi * (m - l6);                 /* high: above ~6 kHz */
        float hi = m - l6;
        float x0 = l2 < 0.0f ? -l2 : l2, x1 = l4 < 0.0f ? -l4 : l4, x2 = hi < 0.0f ? -hi : hi;
        e0 *= d0; if (x0 > e0) e0 = x0;
        e1 *= d1; if (x1 > e1) e1 = x1;
        e2 *= d2; if (x2 > e2) e2 = x2;
        float am = m < 0.0f ? -m : m;
        if (am > mp) mp = am;
        if (++s->fill == RMXN_HOP) {
            s->l1 = l1; s->l2 = l2; s->l3 = l3; s->l4 = l4; s->l6 = l6;
            s->env[0] = e0; s->env[1] = e1; s->env[2] = e2; s->mpeak = mp; s->fill = 0u;
            rmxn_step(s, out);
            l1 = s->l1; l2 = s->l2; l3 = s->l3; l4 = s->l4; l6 = s->l6;     /* the step may clear them */
            e0 = s->env[0]; e1 = s->env[1]; e2 = s->env[2]; mp = s->mpeak;
        }
    }
    s->l1 = l1; s->l2 = l2; s->l3 = l3; s->l4 = l4; s->l6 = l6;
    s->env[0] = e0; s->env[1] = e1; s->env[2] = e2; s->mpeak = mp;
    if (s->beat_valid && s->period > 0.0f) {
        float x = s->since + (float)s->fill;
        if (x >= s->period) x -= s->period;
        out->pub_since = (unsigned int)x;
        out->pub_period_frames = (unsigned int)(s->period + 0.5f);
        out->pub_grid_bpm100 = s->grid_bpm100;
    } else { out->pub_period_frames = 0u; out->pub_grid_bpm100 = 0u; }
}

#endif
