/* SPDX-License-Identifier: MPL-2.0 */
/* Tempo and beat phase from the audio itself, for the Roll: it listens to what
 * the Roll already sees on the MASTER and works out how fast the music goes and
 * where the beats fall, so the Roll follows the track that is playing and not
 * only a number that the player reports. No allocation, no I/O, no libm, no
 * integer division in the audio path. The caller owns the state.
 *
 * Original work, standard methods only: an onset curve from the energy rise of
 * two bands (low for the kick, the rest for hats and snares), its
 * autocorrelation over the last ~4.5 s with a comb on the double lag, a
 * soft-locked tracker, and a pulse-train correlation for the phase. Nothing is
 * taken from any firmware or other product. Not tried on a console.
 *
 * How it follows the track:
 *   - every RMXT_HOP (256) frames the two band energies are turned into one
 *     onset value (relative rise over a short average, so the level does not
 *     matter), kept in a ring of RMXT_HIST hops (172 hops/s at 44.1 kHz);
 *   - a sweep over the lags (a few per hop, so the cost is spread) gives the
 *     autocorrelation of the last RMXT_WIN hops; the best comb score between
 *     ~62 and ~172 BPM, lightly biased to 125 BPM (or to the player's tempo and
 *     its half and double, when it gives one), is the candidate;
 *   - the candidate is trusted once it is strong enough (`confidence`) and the
 *     same (within 4 %) for three sweeps in a row: it is then LOCKED. A locked
 *     tempo follows a slow change softly; a candidate that stays elsewhere for
 *     five sweeps means a new track, and the lock restarts;
 *   - about 1.5 s of silence forgets everything, so the next track starts clean;
 *   - while it is not locked the caller falls back to the player's BPM, then to
 *     the TAP tempo, then to its fixed tempo (rmxt_pick).
 * Delay: the tempo needs about 3 s of music to lock; the phase has the onset
 * curve's half-hop (3 ms) of error plus the tracker's own smoothing.
 */
#ifndef RX3_RMX_TEMPO_H
#define RX3_RMX_TEMPO_H

#define RMXT_HOP 256u
#define RMXT_HIST 2048u                 /* power of two */
#define RMXT_MASK (RMXT_HIST - 1u)
#define RMXT_WIN 768u                   /* hops in the autocorrelation window */
#define RMXT_LAG_MIN 40u                /* the sweep covers these lags ... */
#define RMXT_LAG_MAX 336u               /* ... and the comb reaches 2 x 167 */
#define RMXT_PICK_MIN 60u               /* candidate lags: ~172 BPM */
#define RMXT_PICK_MAX 167u              /* ~62 BPM */
#define RMXT_LAGS_PER_HOP 4u
#define RMXT_MIN_VALID 300u             /* hops of music before a first sweep (~1.7 s) */
#define RMXT_SILENCE_HOPS 260u          /* ~1.5 s */
#define RMXT_CONF_MIN 3.0f
#define RMXT_WEAK_SWEEPS 40u            /* weak sweeps (~17 s) before a lock is let go: a break keeps the tempo */
#define RMXT_PHASE_EVERY 16u            /* hops between phase updates (~93 ms) */
#define RMXT_PHASE_BEATS 3u             /* beats in the phase window */
#define RMXT_LATENCY 256u               /* frames from the attack to the energy peak that the onset sees */

enum rmxt_source { RMXT_NONE = 0, RMXT_AUTO = 1, RMXT_DECK = 2, RMXT_TAP = 3 };

struct rmxt_state {
    /* audio thread only */
    float a_lp;                         /* one-pole coefficient of the low band (~200 Hz) */
    float hop_rate_60;                  /* 60 * rate / RMXT_HOP, BPM = this / lag */
    float lp, e_lo, e_hi;               /* running low-pass and the band energies of this hop */
    unsigned int fill;                  /* frames in this hop so far */
    float avg_lo, avg_hi, slow;         /* short band averages, long mean of the onset curve */
    float odf[RMXT_HIST];
    unsigned int hops;            /* hops written */
    unsigned int valid;                 /* hops with signal since the last reset */
    unsigned int silent;                /* hops of silence in a row */
    float ac[RMXT_LAG_MAX + 1u];
    unsigned int sweeping, sweep_lag;
    unsigned int sweep_end;       /* hops written when the sweep began */
    float period;                       /* tracked period, hops (0 = none) */
    unsigned int locked, agree, disagree, weak;
    float conf;
    unsigned int beat_valid, phase_off, phase_at;
    float since;                        /* frames since the last beat of the tracked grid */
    /* published, read from any thread */
    volatile unsigned int pub_bpm100, pub_conf100, pub_locked, pub_since, pub_period_frames;
    volatile unsigned int pub_grid_bpm100;   /* the tempo of the beat grid in pub_since / pub_period_frames, x 100 and exact when a deck gave it; 0 = no grid (filled by rx3_rmx_onset.h) */
    /* written from the control thread */
    volatile unsigned int hint_bpm100;  /* the player's tempo, 0 = none */
    volatile unsigned int hint2_bpm100; /* the tempo of the other deck, 0 = none */
    volatile unsigned int tap_bpm100;   /* the TAP tempo, 0 = none */
    unsigned int taps, tap_ms[5];
    unsigned int last_pick;             /* control thread: the last answer of rmxt_pick */
};

static inline void rmxt_reset(struct rmxt_state *s, unsigned int rate)
{
    unsigned char *b = (unsigned char *)s;
    for (unsigned long i = 0; i < sizeof *s; i++) b[i] = 0;
    if (rate < 8000u) rate = 44100u;
    s->a_lp = 6.2832f * 200.0f / (float)rate;
    s->hop_rate_60 = 60.0f * (float)rate / (float)RMXT_HOP;
}

/* Forget the track (silence, or the caller knows it changed). Keeps the hint and the taps. */
static inline void rmxt_forget(struct rmxt_state *s)
{
    for (unsigned int i = 0; i < RMXT_HIST; i++) s->odf[i] = 0.0f;
    s->valid = 0u; s->sweeping = 0u; s->period = 0.0f;
    s->locked = s->agree = s->disagree = s->weak = 0u;
    s->conf = 0.0f; s->beat_valid = 0u;
    s->pub_locked = 0u; s->pub_conf100 = 0u;
}

static inline void rmxt_hint(struct rmxt_state *s, unsigned int bpm100) { s->hint_bpm100 = bpm100; }
static inline void rmxt_hint2(struct rmxt_state *s, unsigned int bpm100) { s->hint2_bpm100 = bpm100; }

/* A tap of the TAP key; `now_ms` any monotonic millisecond clock. Four steady taps give a tempo. */
static inline void rmxt_tap(struct rmxt_state *s, unsigned int now_ms)
{
    if (s->taps && now_ms - s->tap_ms[s->taps - 1u] > 2000u) s->taps = 0u;
    if (s->taps == 5u) { for (unsigned int i = 1; i < 5u; i++) s->tap_ms[i - 1u] = s->tap_ms[i]; s->taps = 4u; }
    s->tap_ms[s->taps++] = now_ms;
    if (s->taps >= 2u) {
        unsigned int span = s->tap_ms[s->taps - 1u] - s->tap_ms[0];
        if (span) {
            float bpm = 60000.0f * (float)(s->taps - 1u) / (float)span;
            while (bpm < 70.0f) bpm *= 2.0f;
            while (bpm > 180.0f) bpm *= 0.5f;
            s->tap_bpm100 = (unsigned int)(bpm * 100.0f + 0.5f);
        }
    }
}

static inline float rmxt_at(const struct rmxt_state *s, unsigned int end, unsigned int back)
{
    return s->odf[(unsigned int)(end - 1u - back) & RMXT_MASK];
}

static inline float rmxt_ac(const struct rmxt_state *s, unsigned int end, unsigned int lag)
{
    float sum = 0.0f;
    for (unsigned int i = 0; i < RMXT_WIN; i++) sum += rmxt_at(s, end, i) * rmxt_at(s, end, i + lag);
    return sum;
}

/* Where the last beat fell, in hops back from `end`, for a period in hops, from a pulse-train
   correlation over the last `beats` beats. *strong is 1 when that pulse stands clear of the rest
   (a break of hats and pads does not, so it cannot drag the phase). */
static inline unsigned int rmxt_phase_back(const struct rmxt_state *s, unsigned int end, float period,
                                           unsigned int beats, unsigned int *strong)
{
    unsigned int width = (unsigned int)period;
    unsigned int best = 0u;
    float best_sum = -1e30f, mean = 0.0f;
    for (unsigned int k = 0; k < width; k++) {
        float sum = 0.0f;
        for (unsigned int j = 0; j < beats; j++) {
            unsigned int back = k + (unsigned int)((float)j * period + 0.5f);
            sum += rmxt_at(s, end, back) + 0.5f * (rmxt_at(s, end, back + 1u) + (back ? rmxt_at(s, end, back - 1u) : 0.0f));
        }
        if (sum > 0.0f) mean += sum;
        if (sum > best_sum) { best_sum = sum; best = k; }
    }
    mean *= 1.0f / (float)width;
    *strong = best_sum > 2.5f * mean && best_sum > 0.0f;
    return best;
}

/* The grid follows the transients: every RMXT_PHASE_EVERY hops the last RMXT_PHASE_BEATS beats are
   correlated with a pulse train. A small error is smoothed in; one that stays (a drift the period
   has not caught up with, or the kick coming back after a break, off the old grid) is taken at once. */
static inline void rmxt_phase_update(struct rmxt_state *s)
{
    unsigned int strong = 0u;
    float pf = s->period * (float)RMXT_HOP;
    unsigned int back = rmxt_phase_back(s, s->hops, s->period, RMXT_PHASE_BEATS, &strong);
    if (!strong) return;
    float measured = ((float)back + 0.5f) * (float)RMXT_HOP + (float)RMXT_LATENCY;
    while (measured >= pf) measured -= pf;
    if (!s->beat_valid) { s->since = measured; s->beat_valid = 1u; s->phase_off = 0u; return; }
    float d = measured - s->since;
    if (d > 0.5f * pf) d -= pf; else if (d < -0.5f * pf) d += pf;
    float ad = d < 0.0f ? -d : d;
    if (ad > 1760.0f) {                         /* > 40 ms */
        if (++s->phase_off >= 3u) { s->since = measured; s->phase_off = 0u; return; }
    } else s->phase_off = 0u;
    s->since += 0.3f * d;
    if (s->since < 0.0f) s->since += pf;
    if (s->since >= pf) s->since -= pf;
}

static inline void rmxt_evaluate(struct rmxt_state *s)
{
    const unsigned int hint = s->hint_bpm100;
    float best = -1e30f, mean = 0.0f;
    unsigned int best_lag = 0u;
    for (unsigned int lag = RMXT_PICK_MIN; lag <= RMXT_PICK_MAX; lag++) {
        float v = s->ac[lag] + 0.5f * s->ac[2u * lag];
        mean += v < 0.0f ? -v : v;
        float bpm = s->hop_rate_60 / (float)lag;
        float w;
        if (hint >= 4000u) {
            float h = (float)hint * 0.01f, r = bpm / h;
            w = (r > 0.95f && r < 1.05f) || (r > 1.9f && r < 2.1f) || (r > 0.475f && r < 0.525f) ? 1.6f : 0.7f;
        } else {
            float d = bpm > 125.0f ? bpm - 125.0f : 125.0f - bpm;
            w = 1.0f - 0.5f * d * (1.0f / 75.0f);
            if (w < 0.5f) w = 0.5f;
        }
        v *= w;
        if (v > best && v >= s->ac[lag - 1u] * w + 0.5f * s->ac[2u * (lag - 1u)] * w - 1e-9f &&
            (lag == RMXT_PICK_MAX || v >= (s->ac[lag + 1u] + 0.5f * s->ac[2u * (lag + 1u)]) * w - 1e-9f)) {
            best = v; best_lag = lag;
        }
    }
    mean *= 1.0f / (float)(RMXT_PICK_MAX - RMXT_PICK_MIN + 1u);
    if (!best_lag || best <= 0.0f) { s->weak++; s->conf = 0.0f; if (s->weak >= RMXT_WEAK_SWEEPS) { s->locked = 0u; s->pub_locked = 0u; } s->pub_conf100 = 0u; return; }
    /* Parabolic refinement on the comb score. */
    float sm = s->ac[best_lag - 1u] + 0.5f * s->ac[2u * (best_lag - 1u)];
    float s0 = s->ac[best_lag] + 0.5f * s->ac[2u * best_lag];
    float sp = s->ac[best_lag + 1u] + 0.5f * s->ac[2u * (best_lag + 1u)];
    float den = sm - 2.0f * s0 + sp, cand = (float)best_lag;
    if (den < -1e-12f) {
        float delta = 0.5f * (sm - sp) / den;
        if (delta > 0.5f) delta = 0.5f;
        if (delta < -0.5f) delta = -0.5f;
        cand += delta;
    }
    s->conf = best / (mean + 1e-12f);
    s->pub_conf100 = (unsigned int)(s->conf * 100.0f > 60000.0f ? 60000.0f : s->conf * 100.0f);
    if (s->conf < RMXT_CONF_MIN) {
        s->weak++; s->agree = 0u;
        if (s->weak >= RMXT_WEAK_SWEEPS) { s->locked = 0u; s->pub_locked = 0u; }
        return;
    }
    s->weak = 0u;
    if (s->period <= 0.0f) { s->period = cand; s->agree = 1u; }
    else {
        float r = cand / s->period;
        if (r > 0.96f && r < 1.04f) {
            s->agree++; s->disagree = 0u;
            s->period += 0.35f * (cand - s->period);
        } else if (++s->disagree >= 5u) {
            s->period = cand; s->agree = 1u; s->disagree = 0u; s->locked = 0u; s->beat_valid = 0u;
        }
    }
    if (s->agree >= 3u) s->locked = 1u;
    s->pub_locked = s->locked;
    if (s->period > 0.0f) s->pub_bpm100 = (unsigned int)(s->hop_rate_60 / s->period * 100.0f + 0.5f);
}

/* One hop of band energies -> one onset value, and a few lags of the sweep. */
static inline void rmxt_hop(struct rmxt_state *s)
{
    const float k = 1.0f / (float)RMXT_HOP;
    float lo = s->e_lo * k, hi = s->e_hi * k;
    s->e_lo = s->e_hi = 0.0f;
    float total = lo + hi;
    if (total < 1e-6f) {
        if (++s->silent == RMXT_SILENCE_HOPS) rmxt_forget(s);
    } else {
        s->silent = 0u;
        s->valid++;
    }
    float d_lo = (lo - s->avg_lo) / (s->avg_lo + 1e-6f);
    float d_hi = (hi - s->avg_hi) / (s->avg_hi + 1e-7f);
    s->avg_lo += (lo - s->avg_lo) * 0.08f;
    s->avg_hi += (hi - s->avg_hi) * 0.08f;
    if (d_lo < 0.0f) d_lo = 0.0f; else if (d_lo > 8.0f) d_lo = 8.0f;
    if (d_hi < 0.0f) d_hi = 0.0f; else if (d_hi > 8.0f) d_hi = 8.0f;
    float d = d_lo + 0.35f * d_hi;
    s->slow += (d - s->slow) * 0.02f;
    s->odf[(unsigned int)s->hops & RMXT_MASK] = d - s->slow;
    s->hops++;
    if (s->beat_valid && s->period > 0.0f) {      /* the grid advances one hop */
        float pf = s->period * (float)RMXT_HOP;
        s->since += (float)RMXT_HOP;
        while (s->since >= pf) s->since -= pf;
    }
    if (s->locked && s->period > 0.0f && s->hops - s->phase_at >= RMXT_PHASE_EVERY) {
        s->phase_at = s->hops;
        rmxt_phase_update(s);
    }
    if (!s->sweeping && s->valid >= RMXT_MIN_VALID && s->silent == 0u) {
        s->sweeping = 1u; s->sweep_lag = RMXT_LAG_MIN; s->sweep_end = s->hops;
    }
    if (s->sweeping) {
        for (unsigned int n = 0; n < RMXT_LAGS_PER_HOP && s->sweep_lag <= RMXT_LAG_MAX; n++)
            s->ac[s->sweep_lag] = rmxt_ac(s, s->sweep_end, s->sweep_lag), s->sweep_lag++;
        if (s->sweep_lag > RMXT_LAG_MAX) { s->sweeping = 0u; rmxt_evaluate(s); }
    }
}

/* Listen to `frames` interleaved stereo frames; the audio is not changed. */
static inline void rmxt_process(struct rmxt_state *s, const float *io, unsigned int frames)
{
    float lp = s->lp, e_lo = s->e_lo, e_hi = s->e_hi;
    const float a = s->a_lp;
    for (unsigned int i = 0; i < frames; i++) {
        float m = 0.5f * (io[i * 2u] + io[i * 2u + 1u]);
        lp += a * (m - lp);
        float hi = m - lp;
        e_lo += lp * lp;
        e_hi += hi * hi;
        if (++s->fill == RMXT_HOP) {
            s->lp = lp; s->e_lo = e_lo; s->e_hi = e_hi; s->fill = 0u;
            rmxt_hop(s);
            e_lo = s->e_lo; e_hi = s->e_hi;       /* rmxt_hop clears them */
        }
    }
    s->lp = lp; s->e_lo = e_lo; s->e_hi = e_hi;
    if (s->beat_valid && s->period > 0.0f) {
        float pf = s->period * (float)RMXT_HOP, x = s->since + (float)s->fill;
        if (x >= pf) x -= pf;
        s->pub_since = (unsigned int)x;
        s->pub_period_frames = (unsigned int)(pf + 0.5f);
    }
}

/* The tempo in the 90..180 BPM window, by halving or doubling (a player's analysis, or the audio's,
   can be an octave off). 90.00 .. 180.00 inclusive. */
static inline unsigned int rmxt_fold(unsigned int bpm100)
{
    while (bpm100 < 9000u) bpm100 <<= 1;
    while (bpm100 > 18000u) bpm100 >>= 1;
    return bpm100;
}

/* The player's tempo (half, as it is or double) when it is within 3 % of the tempo heard, else 0; *gap is how
   far it is, x 10000. The audio estimate is good to a fraction of a percent, which is enough to tell the song
   and the octave but makes a roll or a loop drift off the beat after a few rounds; the player's number is exact. */
static inline unsigned int rmxt_snap(unsigned int heard, unsigned int deck_bpm100, unsigned int *gap)
{
    unsigned int best = 0u;
    if (deck_bpm100 < 4000u || deck_bpm100 > 30000u || !heard) return 0u;
    unsigned int c[3] = {deck_bpm100 >> 1, deck_bpm100, deck_bpm100 << 1};
    for (unsigned int k = 0; k < 3u; k++) {
        unsigned int d = c[k] > heard ? c[k] - heard : heard - c[k];
        unsigned int g = d * 10000u / heard;
        if (g < 300u && g < *gap) { *gap = g; best = c[k]; }
    }
    return best;
}

/* Which tempo to use now, x 100, and where it came from; 0 and RMXT_NONE when nothing is known (the
   caller then uses its fixed tempo). `deck_bpm100` is the player's, 0 if none.
   - the audio wins as soon as it is locked, whatever the player says (a player's half-time analysis,
     63 for a 126 track, is overruled);
   - the number is the player's whenever a deck (this one or the other, the nearest) is within 3 % of the
     tempo heard: the audio chooses the song and the octave, the player gives the exact figure;
   - else the player's tempo, taken in the 90..180 window by halving/doubling it;
   - the octave is steady: while the last answer is within 6 % of the player's tempo, half or double,
     that octave is kept, so a tempo near a window edge does not jump between octaves;
   - else TAP, else nothing.
   Called from the control thread (it keeps `last_pick`). */
static inline unsigned int rmxt_pick(struct rmxt_state *s, unsigned int deck_bpm100, unsigned int *source)
{
    unsigned int out = 0u;
    *source = RMXT_NONE;
    if (s->pub_locked && s->pub_bpm100 >= 4000u && s->pub_bpm100 <= 30000u) {
        out = rmxt_fold(s->pub_bpm100); *source = RMXT_AUTO;
        unsigned int gap = 300u, exact = rmxt_snap(out, deck_bpm100, &gap);       /* the nearest deck wins */
        unsigned int other = rmxt_snap(out, s->hint2_bpm100, &gap);
        if (other) exact = other;
        if (exact) out = exact;
    } else if (deck_bpm100 >= 4000u && deck_bpm100 <= 30000u) {
        out = rmxt_fold(deck_bpm100); *source = RMXT_DECK;
        unsigned int last = s->last_pick;
        if (last) {
            unsigned int c[3] = {deck_bpm100 >> 1, deck_bpm100, deck_bpm100 << 1};
            for (unsigned int k = 0; k < 3u; k++) {
                unsigned int d = c[k] > last ? c[k] - last : last - c[k];
                if (d * 100u < last * 6u && c[k] >= 4000u && c[k] <= 30000u) { out = c[k]; break; }
            }
        }
    } else if (s->tap_bpm100 >= 4000u && s->tap_bpm100 <= 30000u) {
        out = s->tap_bpm100; *source = RMXT_TAP;
    }
    s->last_pick = out;
    return out;
}

#endif
