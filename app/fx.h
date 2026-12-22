/* SPDX-License-Identifier: MPL-2.0 */
/* Submerged FX page, from MemCard's: 26 effects and 4 amounts (RUNAWAY, RISE, ORBIT, SWELL), separately for each layer. Runs at 22050 Hz.
 * The layout follows Nightporter's FX menu. THROW, HALF TAPE, ERODE and ABYSS replace CYMBAL, WAH, GATE 16
 * and RADIO. Inserts in series on each target; reverb and delay are sends.
 * With everything off the sound goes through unchanged. */

enum { T_CHORDS, T_BASS, T_KICK, T_HATS, NT };
enum { FX_CHORUS, FX_FLANGER, FX_DRONE, FX_DRIVE, FX_CRUSH, FX_REVERB, FX_DELAY, FX_LOWPASS, FX_HIPASS,
       FX_GATE8, FX_ERODE, FX_PUMP, FX_TREMOLO, FX_AUTOPAN, FX_VIBRATO, FX_HALF, FX_SWEEP, FX_BREATHE, FX_THROW,
       FX_ABYSS, FX_ROLL8, FX_ROLL16, FX_REVERSE, FX_TAPESTOP, FX_GATE3, FX_MUTE, NFX };
enum { AM_RUNAWAY, AM_RISE, AM_ORBIT, AM_SWELL, NAM };     /* K1-K4 */
enum { BC_CHORUS, BC_REVERB, BC_DELAY, BC_DRIVE };        /* the layers' own sound, fixed (the keys add to it) */

static volatile uint32_t fx_mask[NT];
static volatile uint8_t fx_am[NT][NAM];
static const uint8_t FX_BASE[NT][4] = {{0, 50, 35, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 40, 25, 0}};   /* reverb 50 = the normal send */
static float fxg[NT][NFX];                  /* each effect fades in and out (no clicks) */
static float fx_rv[NT] = {1.0f, 0.0f, 0.0f, 0.8f}, fx_dl[NT], fx_dr[NT], fx_act[NT];   /* fx_act: what fx_process needs to know to stand aside */

#define CH_N 1024                           /* chorus and vibrato */
#define FL_N 256                            /* flanger */
#define RB_N 4096                           /* rolls, reverse, tape stop: 0.37 s at 11025 Hz */
#define RB_MAX (2 * RB_N - 4)               /* the same, in 22050 Hz samples */
/* the pool holds two targets' buffers; the other two live in ordinary RAM */
static int16_t ch_a[2][CH_N] PLAT_POOL, ch_b[NT - 2][CH_N];
static float fl_a[2][FL_N] PLAT_POOL, fl_b[NT - 2][FL_N];
static int16_t rb_a[2][RB_N] PLAT_POOL, rb_b[NT - 2][RB_N];
static int16_t *const fx_ch[NT] = {ch_a[0], ch_a[1], ch_b[0], ch_b[1]};
static float *const fx_fl[NT] = {fl_a[0], fl_a[1], fl_b[0], fl_b[1]};
static int16_t *const fx_rb[NT] = {rb_a[0], rb_a[1], rb_b[0], rb_b[1]};

static float fx_pos2;                       /* 0..1 through two bars (BREATHE) */
typedef struct {
    float br[2], lp[2], lp2[2], hp[2], hp2[2], hold[2], svl[2], svb[2], sw[2], sw2[2], ra[2], ra2[2];
    float ph, fl_ph, ch_ph, vib, trem, lag, vel, keep, half_lag, hole, smooth;
    uint32_t seed;
    int slot;
    int cnt, chw, flw, rbw, pos, half;
} fxs_t;
static fxs_t fxs[NT];

#define FRAC(x) ((x) - (float)(int)(x))
static float flush(float x) { return x > -1e-15f && x < 1e-15f ? 0.0f : x; }
static void wrap1(float *p, float d) { *p += d; if (*p >= 1.0f) *p -= 1.0f; }

static void fx_ramp(void)
{
    static uint32_t n;
    if (n++ & 31u) return;                   /* every 32 samples is enough (the coefficients below are four times those of every 8) */
    for (int i = 0; i < NT; i++) {
        uint32_t m = fx_mask[i];
        for (int e = 0; e < NFX; e++)
            fxg[i][e] = flush(fxg[i][e] + ((float)(m >> e & 1u) - fxg[i][e]) * 0.092f);
        float rv = (float)FX_BASE[i][BC_REVERB] * 0.02f, dl = (float)FX_BASE[i][BC_DELAY] * 0.007f;
        float dr = (float)FX_BASE[i][BC_DRIVE] * 0.01f;
        rv += (3.0f - rv) * fxg[i][FX_REVERB];
        if (dl < 0.7f * fxg[i][FX_DELAY]) dl = 0.7f * fxg[i][FX_DELAY];
        if (dr < 0.7f * fxg[i][FX_DRIVE]) dr = 0.7f * fxg[i][FX_DRIVE];
        rv += (3.0f - rv) * fxg[i][FX_ABYSS];
        if (dl < 1.0f * fxg[i][FX_THROW]) dl = 1.0f * fxg[i][FX_THROW];
        fx_rv[i] += (rv - fx_rv[i]) * 0.063f;
        fx_dl[i] = flush(fx_dl[i] + (dl - fx_dl[i]) * 0.092f);
        fx_dr[i] = flush(fx_dr[i] + (dr - fx_dr[i]) * 0.092f);
        float act = fx_dr[i];
        for (int e = 0; e < NFX; e++)
            if (e != FX_REVERB && e != FX_DELAY && e != FX_THROW && e != FX_ABYSS) act += fxg[i][e];
        fx_act[i] = act;
    }
}

static float ch_read(int i, float back)      /* "back" samples ago, from the chorus buffer */
{
    float p = (float)fxs[i].chw - back + (float)CH_N;
    int k = (int)p;
    float f = p - (float)k, a = (float)fx_ch[i][k & (CH_N - 1)], b = (float)fx_ch[i][(k + 1) & (CH_N - 1)];
    return (a + (b - a) * f) * (1.0f / 16000.0f);
}

static float rb_read(int i, float back)      /* "back" 22050 Hz samples ago, from the half-rate buffer */
{
    float p = (float)fxs[i].rbw - back * 0.5f + (float)(2 * RB_N);
    int k = (int)p;
    float f = p - (float)k, a = (float)fx_rb[i][(k - 1) & (RB_N - 1)], b = (float)fx_rb[i][k & (RB_N - 1)];
    return (a + (b - a) * f) * (1.0f / 16000.0f);
}

/* one stereo sample of target i; t16 = position in sixteenths (0..16, with fraction), spb = samples per sixteenth */
static void fx_process_full(int i, float *l, float *r, float t16, float spb)
{
    float *g = fxg[i], x[2], y, mono = 0.5f * (*l + *r);
    fxs_t *s = &fxs[i];
    int roll = g[FX_ROLL8] > 0.5f || g[FX_ROLL16] > 0.5f || g[FX_REVERSE] > 0.5f;

    /* always record, so that rolls and the rest already have sound behind them */
    if (g[FX_VIBRATO] > 0.001f || fx_act[i] > 0.001f || FX_BASE[i][BC_CHORUS] || g[FX_CHORUS] > 0.001f) {          /* the short history only when something reads it */
        fx_ch[i][s->chw] = (int16_t)(clamp((int32_t)(mono * 16000.0f), -32767, 32767));
        s->chw = (s->chw + 1) & (CH_N - 1);
    }
    if (!roll) {
        if (s->half ^= 1) s->keep = mono;
        else {
            fx_rb[i][s->rbw] = (int16_t)(clamp((int32_t)((mono + s->keep) * 8000.0f), -32767, 32767));
            s->rbw = (s->rbw + 1) & (RB_N - 1);
        }
    }

    float active = fx_act[i];
    float chorus = (float)FX_BASE[i][BC_CHORUS] * 0.01f;
    chorus += (1.0f - chorus) * g[FX_CHORUS];
    if (active + chorus < 0.001f) {
        s->lag = 0.0f; s->vel = 1.0f; s->pos = 0;
        return;
    }
    x[0] = *l; x[1] = *r;

    if (g[FX_VIBRATO] > 0.001f) {
        wrap1(&s->vib, 5.5f / SR);
        y = ch_read(i, 70.0f + 55.0f * fm_sin_turns(s->vib));
        for (int c = 0; c < 2; c++) x[c] += g[FX_VIBRATO] * (y - x[c]);
    }
    if (roll) {                              /* rolls and reverse: the last piece, repeated in time */
        int n = (int)(g[FX_ROLL16] > 0.5f ? spb : 2.0f * spb);
        if (n > RB_MAX) n = RB_MAX;
        if (s->pos >= n) s->pos = 0;
        float e = fm_clampf((float)s->pos * (1.0f / 64.0f), 0.0f, 1.0f) *
                  fm_clampf((float)(n - s->pos) * (1.0f / 64.0f), 0.0f, 1.0f);
        x[0] = x[1] = rb_read(i, g[FX_REVERSE] > 0.5f ? (float)(s->pos + 1) : (float)(n - s->pos)) * e;
        s->pos++;
    } else
        s->pos = 0;
    if (g[FX_TAPESTOP] > 0.001f) {           /* the tape slows down and stops in 0.7 s */
        s->vel = fm_clampf(s->vel - 1.0f / (0.7f * SR), 0.0f, 1.0f);
        s->lag = fm_clampf(s->lag + 1.0f - s->vel, 0.0f, (float)RB_MAX);
        y = rb_read(i, s->lag + 2.0f) * fm_clampf(s->vel * 6.0f, 0.0f, 1.0f);
        for (int c = 0; c < 2; c++) x[c] += g[FX_TAPESTOP] * (y - x[c]);
    } else {
        s->lag = 0.0f; s->vel = 1.0f;
    }

    if (g[FX_HALF] > 0.001f) {               /* half speed, an octave down: two heads, crossfaded */
        float n = 2.0f * spb, a, b, w;
        s->half_lag += 0.5f;
        if (s->half_lag >= n) s->half_lag -= n;
        a = rb_read(i, fm_minf(s->half_lag + 2.0f, (float)RB_MAX));
        b = rb_read(i, fm_minf((s->half_lag < n * 0.5f ? s->half_lag + n * 0.5f : s->half_lag - n * 0.5f) + 2.0f, (float)RB_MAX));
        w = 1.0f - fm_fabsf(s->half_lag / n * 2.0f - 1.0f);
        y = a * w + b * (1.0f - w);
        for (int c = 0; c < 2; c++) x[c] += g[FX_HALF] * (y - x[c]);
    } else
        s->half_lag = 0.0f;
    if (g[FX_ERODE] > 0.001f) {              /* worn tape: holes on the thirty-seconds, fewer bits */
        int slot = (int)(t16 * 2.0f);
        if (slot != s->slot) {
            s->slot = slot;
            s->seed = s->seed * 1664525u + 1013904223u;
            s->hole = (s->seed >> 24) < 90u ? 0.08f : 1.0f;
        }
        s->smooth += (s->hole - s->smooth) * 0.02f;
        for (int c = 0; c < 2; c++) {
            y = (float)(int)(x[c] * 24.0f) * (1.0f / 24.0f) * s->smooth;
            x[c] += g[FX_ERODE] * (y - x[c]);
        }
    }
    for (int c = 0; c < 2; c++) {
        if (fx_dr[i] > 0.001f) x[c] += fx_dr[i] * (fm_tanhf(x[c] * 9.0f) * 0.3f - x[c]);
        if (g[FX_CRUSH] > 0.001f) {          /* fewer bits, fewer samples */
            if (s->cnt == 0) s->hold[c] = (float)(int)(x[c] * 20.0f) * 0.05f;
            x[c] += g[FX_CRUSH] * (s->hold[c] - x[c]);
        }
    }
    s->cnt = s->cnt >= 4 ? 0 : s->cnt + 1;
    wrap1(&s->ph, 0.35f / SR);
    if (g[FX_FLANGER] > 0.001f) {
        float p = (float)s->flw - (45.0f + 38.0f * fm_sin_turns(s->fl_ph)) + (float)FL_N;
        int k = (int)p;
        float f = p - (float)k, a = fx_fl[i][k & (FL_N - 1)], z = a + (fx_fl[i][(k + 1) & (FL_N - 1)] - a) * f;
        fx_fl[i][s->flw] = flush(0.5f * (x[0] + x[1]) + 0.65f * z);
        s->flw = (s->flw + 1) & (FL_N - 1);
        for (int c = 0; c < 2; c++) x[c] += g[FX_FLANGER] * ((x[c] + z) * 0.65f - x[c]);
        wrap1(&s->fl_ph, 0.22f / SR);
    }
    for (int c = 0; c < 2; c++) {
        s->lp[c] = flush(s->lp[c] + (x[c] - s->lp[c]) * 0.11f);
        s->lp2[c] = flush(s->lp2[c] + (s->lp[c] - s->lp2[c]) * 0.11f);
        x[c] += g[FX_LOWPASS] * (s->lp2[c] - x[c]);
        s->hp[c] = flush(s->hp[c] + (x[c] - s->hp[c]) * 0.11f);
        y = x[c] - s->hp[c];
        s->hp2[c] = flush(s->hp2[c] + (y - s->hp2[c]) * 0.11f);
        x[c] += g[FX_HIPASS] * (2.6f * (y - s->hp2[c]) - x[c]);
        if (g[FX_SWEEP] > 0.001f) {          /* a filter closing and opening over one bar */
            float tr = fm_fabsf(t16 * 0.125f - 1.0f), f = 0.02f + 0.55f * tr * tr;
            s->sw[c] = flush(s->sw[c] + (x[c] - s->sw[c]) * f);
            s->sw2[c] = flush(s->sw2[c] + (s->sw[c] - s->sw2[c]) * f);
            x[c] += g[FX_SWEEP] * (s->sw2[c] - x[c]);
        }
    }

    float gate = 1.0f, e;
    {   /* in time: gates open on the first half, DUCK (FX_PUMP) ducks on every beat and comes back */
        float f8 = FRAC(t16 * 0.5f), fb = FRAC(t16 * 0.25f), f3 = FRAC(t16 * (1.0f / 3.0f));
        e = fm_clampf((0.5f - f8) * 30.0f, 0.0f, 1.0f) * fm_clampf(f8 * 60.0f, 0.0f, 1.0f);
        gate *= 1.0f + g[FX_GATE8] * (e - 1.0f);
        e = fm_clampf(fb * 1.6f, 0.0f, 1.0f);
        gate *= 1.0f + g[FX_PUMP] * (0.1f + 0.9f * e * e - 1.0f);
        e = fm_clampf((0.45f - f3) * 30.0f, 0.0f, 1.0f) * fm_clampf(f3 * 60.0f, 0.0f, 1.0f);
        gate *= 1.0f + g[FX_GATE3] * (e - 1.0f);
        gate *= 1.0f - g[FX_MUTE];
    }
    wrap1(&s->trem, 6.0f / SR);
    gate *= 1.0f - g[FX_TREMOLO] * (0.45f + 0.45f * fm_sin_turns(s->trem));
    y = g[FX_AUTOPAN] * 0.9f * fm_sin_turns(FRAC(t16 * 0.25f));
    x[0] *= gate * (1.0f + y);
    x[1] *= gate * (1.0f - y);
    if (g[FX_BREATHE] > 0.001f) {          /* the sound goes under and comes up again, every two bars */
        float w = 0.5f - 0.5f * fm_sin_turns(fx_pos2 + 0.25f);
        for (int c = 0; c < 2; c++) {
            s->br[c] = flush(s->br[c] + (x[c] - s->br[c]) * 0.12f);
            y = (s->br[c] + (x[c] - s->br[c]) * w) * (0.4f + 0.7f * w);
            x[c] += g[FX_BREATHE] * (y - x[c]);
        }
    }

    if (chorus > 0.001f) {
        wrap1(&s->ch_ph, 0.6f / SR);
        for (int c = 0; c < 2; c++) {
            float d = (9.0f + 3.0f * fm_sin_turns(s->ch_ph + (c ? 0.25f : 0.0f))) * (SR / 1000.0f);
            x[c] = (x[c] + chorus * ch_read(i, d) * gate) / (1.0f + chorus * 0.5f);
        }
    }
    *l = x[0]; *r = x[1];
}

/* the common case, a track with nothing on it, costs only the half-rate record that rolls and the rest read later */
static void fx_process(int i, float *l, float *r, float t16, float spb)
{
    float *g = fxg[i];
    float chorus = (float)FX_BASE[i][BC_CHORUS] * 0.01f;
    chorus += (1.0f - chorus) * g[FX_CHORUS];
    if (fx_act[i] + chorus < 0.001f && g[FX_VIBRATO] <= 0.001f && !(g[FX_ROLL8] > 0.5f || g[FX_ROLL16] > 0.5f || g[FX_REVERSE] > 0.5f)) {
        fxs_t *s = &fxs[i]; float mono = 0.5f * (*l + *r);
        if (s->half ^= 1) s->keep = mono;
        else { fx_rb[i][s->rbw] = (int16_t)(clamp((int32_t)((mono + s->keep) * 8000.0f), -32767, 32767)); s->rbw = (s->rbw + 1) & (RB_N - 1); }
        s->lag = 0.0f; s->vel = 1.0f; s->pos = 0;
        return;
    }
    fx_process_full(i, l, r, t16, spb);
}

/* ---- K1-K4: four dub effects, one of each, shared; every layer sends by its own amounts. 11025 Hz. ---- */
#define DL_N 8192                           /* three sixteenths at 70 BPM and more */
#define SW_N 12288                          /* SWELL: half a bar (at most 1.1 s) */
/* RUNAWAY, ORBIT and SWELL's buffers are also the intro's picture (intro.h): it only lasts seven seconds, and nothing
 * else needs them until it ends. pool_hold: the intro has them, the dub effects stay out; fx_pool_release() hands them over */
static union {
    struct { int16_t sw[2 * SW_N], run[DL_N], ol[DL_N], orr[DL_N]; } f;
    float align_;
    uint8_t raw[1];
} fxu PLAT_POOL;
#define sw_b fxu.f.sw
#define run_b fxu.f.run
#define orb_l fxu.f.ol
#define orb_r fxu.f.orr
static volatile uint8_t pool_hold = 1;
static struct {
    float in[3], out[2], run_lp, run_hp, lo, bd, last[2], sw_lp, rise_lo[NT][2], rise_bd[NT][2], rise_g[NT];
    int w, odd, sw_w, sw_i, sw_half;
} nf;

/* RISE: a resonant filter that opens from the bottom over two bars; the amount is how much of it there is.
 * pos: 0..1 through the two bars */
static void rise_process(int i, float *l, float *r, float pos)
{
    if (nf.rise_g[i] == 0.0f && fx_am[i][AM_RISE] == 0) return;                 /* nothing to do */
    nf.rise_g[i] = flush(nf.rise_g[i] + ((float)fx_am[i][AM_RISE] * 0.01f - nf.rise_g[i]) * 0.002f);
    if (nf.rise_g[i] < 0.001f) return;
    float f = 110.0f * fm_exp2f(5.6f * pos);
    float k = 2.0f * fm_sin_turns(fm_minf(f, SR / 6.0f) * 0.5f / SR);
    float *x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
        float hi = *x[c] - nf.rise_lo[i][c] - 0.11f * nf.rise_bd[i][c];
        nf.rise_bd[i][c] = flush(nf.rise_bd[i][c] + k * hi);
        nf.rise_lo[i][c] = flush(nf.rise_lo[i][c] + k * nf.rise_bd[i][c]);
        float y = fm_tanhf((nf.rise_lo[i][c] + nf.rise_bd[i][c] * 0.9f) * 4.0f) * 0.55f;
        *x[c] += nf.rise_g[i] * (y - *x[c]);
    }
}

static float dl_read(const int16_t *b, int d) { return (float)b[(nf.w - d) & (DL_N - 1)] * (1.0f / 16000.0f); }
static int16_t pack(float x) { return (int16_t)clamp((int32_t)(x * 16000.0f), -32767, 32767); }

/* run, orb, sw: what the layers send; spb: samples a sixteenth; pos: 0..1 through two bars; half: which half bar */
static void dub_process(float run, float orb, float sw, float spb, float pos, int half, float *outl, float *outr)
{
    if (pool_hold) { *outl = *outr = 0.0f; return; }
    { static uint32_t idle;                                              /* no sends and no tail left: nothing to compute */
      if (run * run + orb * orb + sw * sw < 1e-12f && fm_fabsf(nf.out[0]) + fm_fabsf(nf.out[1]) < 1e-5f) { if (idle < 1000000u) idle++; } else idle = 0;
      if (idle > 3u * DL_N) { *outl = *outr = 0.0f; return; } }
    nf.in[0] += run * 0.5f; nf.in[1] += orb * 0.5f; nf.in[2] += sw * 0.5f;
    if (nf.odd ^= 1) { *outl = nf.out[0]; *outr = nf.out[1]; return; }
    float ra = 0.0f, amo = 0.0f;
    for (int i = 0; i < NT; i++) {
        ra = fm_maxf(ra, (float)fx_am[i][AM_RUNAWAY] * 0.01f);
        amo = fm_maxf(amo, (float)fx_am[i][AM_ORBIT] * 0.01f);
    }
    int d = (int)(spb * 1.5f);                       /* three sixteenths */
    if (d > DL_N - 1) d = DL_N - 1;

    /* RUNAWAY: band-passed, then pushed into a ceiling: it gets dirtier and darker, not louder */
    float back = dl_read(run_b, d);
    nf.run_lp = flush(nf.run_lp + (back - nf.run_lp) * 0.7f);
    nf.run_hp = flush(nf.run_hp + (nf.run_lp - nf.run_hp) * 0.14f);
    float e = nf.in[0] + (nf.run_lp - nf.run_hp) * (0.45f + 0.85f * ra);
    run_b[nf.w] = pack(fm_tanhf(e * 7.0f) * 0.15f);

    /* ORBIT: side to side, through a band that wanders up and down over two bars */
    float k = 2.0f * fm_sin_turns(750.0f * fm_exp2f(1.3f * fm_sin_turns(pos - 0.25f + 1.0f)) * 0.5f / (SR * 0.5f));
    float bl = dl_read(orb_l, d), br = dl_read(orb_r, d);
    float hi = bl - nf.lo - 0.6f * nf.bd;
    nf.bd = flush(nf.bd + k * hi); nf.lo = flush(nf.lo + k * nf.bd);
    orb_l[nf.w] = pack(fm_tanhf(nf.in[1] + br * 0.75f));
    orb_r[nf.w] = pack(fm_tanhf((nf.bd * 0.6f + bl * 0.3f) * 0.9f));
    nf.w = (nf.w + 1) & (DL_N - 1);

    /* SWELL: the half bar before, played backwards, rising into the next one */
    int n = (int)(spb * 4.0f);                       /* eight sixteenths at half rate */
    if (n > SW_N) n = SW_N;
    if (half != nf.sw_half) { nf.sw_half = half; nf.sw_i = 0; }
    float s = 0.0f;
    if (nf.sw_i < n) {
        float u = (float)nf.sw_i / (float)n;
        s = (float)sw_b[(nf.sw_w - 2 * nf.sw_i - 1 + 4 * SW_N) % (2 * SW_N)] * (1.0f / 16000.0f) * u * fm_sqrtf(u)
            * (u > 0.97f ? (1.0f - u) * 33.3f : 1.0f);
        nf.sw_i++;
    }
    nf.sw_lp = flush(nf.sw_lp + (nf.in[2] - nf.sw_lp) * 0.5f);
    sw_b[nf.sw_w] = pack(nf.sw_lp);
    nf.sw_w = (nf.sw_w + 1) % (2 * SW_N);
    nf.in[0] = nf.in[1] = nf.in[2] = 0.0f;

    nf.out[0] = back * 3.2f + bl * 1.4f + s * 4.5f;
    nf.out[1] = back * 3.2f + br * 1.4f + s * 4.5f;
    *outl = nf.out[0]; *outr = nf.out[1];
}

/* ECHO (the ARP page): a dub echo of its own, after the one on Basic Channel's Radiance II (measured: about 3.06 sixteenths,
 * each repeat 6-8 dB down, a band between 150 Hz and 2.5 kHz with a bump in the middle, the repeats crossing from one side to
 * the other). Two pages of four: TIME, FEED, TONE, SEND; CROSS, WOBBLE, VOICE, REVERB. Full rate, held in 8 bits (mu-law: the
 * noise follows the level, so it is not a crush), two lines of 0.74 s */
#define BD_N 16384
static int8_t bd_l[BD_N] PLAT_POOL, bd_r[BD_N] PLAT_POOL;
static uint8_t bec[8] = {60, 45, 60, 50, 55, 20, 50, 30};
static const float BEC_G[5] = {2.4f, 0.65f, 1.0f, 3.0f, 0.5f};   /* what each source needs to be the same size */
static uint8_t bec_src = 0;                 /* what feeds it: CHORDS, BASS, KICK, HATS, or all (4) */
static int bd_w;
static float bd_d, bd_wob, bd_wob2, bd_f[2][7], echo_rv;      /* per side: lp1, lp2, hp, bandA, bandB; echo_rv: what the reverb is given */
static float bd_tab[256];
static uint8_t bd_tab_ok;

static inline int8_t bd_enc(float x)
{
    float a = fm_clampf(fm_fabsf(x), 0.0f, 1.0f);
    int c = (int)(fm_log2f(1.0f + 255.0f * a) * (127.0f / 8.0f) + 0.5f);
    return (int8_t)(x < 0.0f ? -c : c);
}

static inline float bd_dec(int8_t c)
{
    return bd_tab[(uint8_t)(c + 128)];
}

static void bd_tab_make(void)
{
    for (int i = 0; i < 256; i++) {
        int c = i - 128;
        float a = (fm_exp2f((float)(c < 0 ? -c : c) * (8.0f / 127.0f)) - 1.0f) * (1.0f / 255.0f);
        bd_tab[i] = c < 0 ? -a : a;
    }
    bd_tab_ok = 1;
}

static void bdub_process(float in, float spb, float *outl, float *outr)
{
    static const float ST[4] = {1.0f, 2.0f, 3.06f, 4.08f};              /* sixteenths: the third is Radiance's, a little long */
    if (!bd_tab_ok) bd_tab_make();
    static uint32_t bidle; static float blast;                       /* no input and the tail gone: nothing to compute */
    if ((in * in < 1e-12f || bec[3] == 0) && blast < 1e-5f) { if (bidle < 1000000u) bidle++; } else bidle = 0;
    if (bidle > 3u * BD_N) { *outl = *outr = 0.0f; echo_rv = 0.0f; blast = 0.0f; return; }
    /* the loop runs at half the rate (it is dark: every repeat is darker): a step on every second call, the buffer written two samples a step */
    static uint8_t bodd; static float ain, hold[2], prev[2];
    if (bodd ^= 1u) { ain = in; *outl = hold[0]; *outr = hold[1]; return; }
    in = 0.5f * (ain + in);
    float want = fm_clampf(ST[bec[0] * 4 / 101] * spb, 16.0f, (float)(BD_N - 8));
    if (bd_d == 0.0f) bd_d = want;
    bd_d += fm_clampf(want - bd_d, -0.08f, 0.08f);
    bd_wob += 0.34f / SR; if (bd_wob >= 1.0f) bd_wob -= 1.0f;
    bd_wob2 += 0.86f / SR; if (bd_wob2 >= 1.0f) bd_wob2 -= 1.0f;
    float wob = (float)bec[5] * 0.14f * (fm_sin_turns(bd_wob) + 0.4f * fm_sin_turns(bd_wob2));     /* WOBBLE: up to 20 samples */
    float dd = fm_clampf(bd_d + wob, 8.0f, (float)(BD_N - 8));
    int k = (int)dd; float fr = dd - (float)k;
    int i0 = bd_w - k, i1 = i0 - 1;
    if (i0 < 0) i0 += BD_N;
    if (i1 < 0) i1 += BD_N;
    float back[2] = {bd_dec(bd_l[i0]) * (1.0f - fr) + bd_dec(bd_l[i1]) * fr, bd_dec(bd_r[i0]) * (1.0f - fr) + bd_dec(bd_r[i1]) * fr};
    /* the voice of the loop: TONE is the top (0.8 to 3.5 kHz), a high-pass at 150 Hz, and VOICE a band in the middle given back */
    float v = (float)bec[2] * 0.01f, voice = (float)bec[6] * 0.01f * 0.8f;
    float top = 0.3f + 0.55f * v * v; top = 1.0f - (1.0f - top) * (1.0f - top);           /* the same corners at half the rate */
    float fb = 0.1f + 0.78f * (float)bec[1] * 0.01f, cr = (float)bec[4] * 0.01f;
    float x[2], w[2];
    for (int c = 0; c < 2; c++) {
        float *f = bd_f[c], y = back[c];
        f[0] += top * (y - f[0]);                          /* every repeat darker */
        f[1] += top * (f[0] - f[1]);
        f[2] += 0.0784f * (f[1] - f[2]);                   /* the high-pass: about 140 Hz */
        f[3] += 0.407f * (y - f[3]);                       /* the band: a low-pass at 900 Hz and one at 2.2 kHz, the difference */
        f[4] += 0.719f * (y - f[4]);
        x[c] = (f[1] - f[2]) + voice * (f[4] - f[3]);
    }
    float inl = in * (float)bec[3] * 0.012f;
    w[0] = inl * 0.7f + fb * (x[0] * (1.0f - cr) + x[1] * cr);
    w[1] = inl * 0.3f + fb * (x[1] * (1.0f - cr) + x[0] * cr);
    int8_t e0 = bd_enc(fm_tanhf(w[0] * 0.7f) * (1.0f / 0.7f)), e1 = bd_enc(fm_tanhf(w[1] * 0.7f) * (1.0f / 0.7f));   /* a soft ceiling, far above the usual level */
    bd_l[bd_w] = e0; bd_r[bd_w] = e1;
    int n2 = bd_w + 1 >= BD_N ? 0 : bd_w + 1;
    bd_l[n2] = e0; bd_r[n2] = e1;
    bd_w = n2 + 1 >= BD_N ? 0 : n2 + 1;
    *outl = 0.5f * (prev[0] + back[0]); *outr = 0.5f * (prev[1] + back[1]);
    prev[0] = hold[0] = back[0]; prev[1] = hold[1] = back[1];
    blast = fm_fabsf(back[0]) + fm_fabsf(back[1]);
    echo_rv = 0.5f * (back[0] + back[1]) * (float)bec[7] * 0.01f * 1.2f;
}

static void fx_pool_release(void)
{
    for (int i = 0; i < DL_N; i++) run_b[i] = orb_l[i] = orb_r[i] = 0;
    for (int i = 0; i < 2 * SW_N; i++) sw_b[i] = 0;
    memset(&nf, 0, sizeof nf);
    pool_hold = 0;
}

static void dub_clear(void)
{
    for (int i = 0; i < BD_N; i++) bd_l[i] = bd_r[i] = 0;
    for (int c = 0; c < 2; c++) for (int j = 0; j < 7; j++) bd_f[c][j] = 0.0f;
    echo_rv = 0.0f;
    for (int i = 0; i < DL_N; i++) run_b[i] = orb_l[i] = orb_r[i] = 0;
    for (int i = 0; i < 2 * SW_N; i++) sw_b[i] = 0;
    memset(&nf, 0, sizeof nf);
}
