/* SPDX-License-Identifier: MPL-2.0 */
/* The ENV page, for each target: ATTACK (each hit comes in slowly), RESO (the cuts ring at their edge), HI CUT
 * (a 24 dB low-pass) and LO CUT (a 12 dB high-pass). A cut's value is a step in the tables below; 0: off. The kick starts muffled, as on the records. */
#define NHI 18
#define NLO 16
static const uint16_t HI_HZ[NHI] = {0, 6000, 4000, 2800, 2000, 1400, 1000, 700, 500, 360, 260, 220, 180, 150, 130, 110, 90, 70};
static const uint16_t LO_HZ[NLO] = {0, 30, 40, 55, 70, 90, 120, 160, 220, 300, 420, 600, 850, 1200, 1700, 2400};
static volatile uint8_t cut_hi[NT] = {0, 0, 12, 0}, cut_lo[NT] = {0, 0, 3, 0};
static volatile uint8_t cut_att[NT], cut_res[NT];          /* 0..100 */
static struct { float t, g; } att[NT];
static void att_hit(int i) { att[i].t = 0.0f; }
static void att_process(int i, float *l, float *r)         /* up to 0.3 s; the old tail dips first, no click */
{
    float v = (float)cut_att[i] * 0.01f;
    if (v <= 0.0f) { att[i].g = 1.0f; return; }
    float to = fm_minf(att[i].t / (v * v * 0.3f * SR + 1.0f), 1.0f);
    att[i].g = to < att[i].g ? fm_maxf(to, att[i].g - 1.0f / (0.003f * SR)) : to;
    att[i].t += 1.0f;
    *l *= att[i].g; *r *= att[i].g;
}

typedef struct { float b0, b1, b2, a1, a2; } bq_t;
static struct { bq_t lp[2], hp; float z[2][3][2]; uint8_t hi, lo, res; } cut[NT];

static bq_t bq(float hz, float q, int high)
{
    float w = hz / SR, sn = fm_sin_turns(w), cs = fm_sin_turns(w + 0.25f);
    float al = sn / (2.0f * q), a0 = 1.0f / (1.0f + al), k = high ? 1.0f + cs : 1.0f - cs;
    bq_t f = {k * 0.5f * a0, (high ? -k : k) * a0, k * 0.5f * a0, -2.0f * cs * a0, (1.0f - al) * a0};
    return f;
}
static float bq_run(const bq_t *f, float *z, float x)
{
    float y = f->b0 * x + z[0];
    z[0] = flush(f->b1 * x - f->a1 * y + z[1]);
    z[1] = flush(f->b2 * x - f->a2 * y);
    return y;
}
static void cut_process(int i, float *l, float *r)
{
    uint8_t hi = cut_hi[i], lo = cut_lo[i];
    uint8_t res = cut_res[i];
    float q = (float)res * 0.01f;
    if (hi != cut[i].hi || res != cut[i].res) { cut[i].hi = hi; if (hi) { cut[i].lp[0] = bq(HI_HZ[hi], 0.54f, 0); cut[i].lp[1] = bq(HI_HZ[hi], 1.31f + 7.0f * q * q, 0); } }
    if (lo != cut[i].lo || res != cut[i].res) { cut[i].lo = lo; if (lo) cut[i].hp = bq(LO_HZ[lo], 0.707f + 4.0f * q * q, 1); }
    cut[i].res = res;
    float trim = hi || lo ? 1.0f / (1.0f + 0.6f * q) : 1.0f;      /* the ring is loud */
    float *x[2] = {l, r};
    if (!hi && !lo) return;                                         /* nothing to cut: the sound passes as it is */
    if (*l == *r) {                                                 /* the same on both sides: filter once, the other side's memory follows */
        float y = *l;
        if (hi) y = bq_run(&cut[i].lp[1], cut[i].z[0][1], bq_run(&cut[i].lp[0], cut[i].z[0][0], y));
        if (lo) y = bq_run(&cut[i].hp, cut[i].z[0][2], y);
        y *= trim; *l = *r = y;
        for (int j = 0; j < 3; j++) { cut[i].z[1][j][0] = cut[i].z[0][j][0]; cut[i].z[1][j][1] = cut[i].z[0][j][1]; }
        return;
    }
    for (int c = 0; c < 2; c++) {
        if (hi) *x[c] = bq_run(&cut[i].lp[1], cut[i].z[c][1], bq_run(&cut[i].lp[0], cut[i].z[c][0], *x[c]));
        if (lo) *x[c] = bq_run(&cut[i].hp, cut[i].z[c][2], *x[c]);
        *x[c] *= trim;
    }
}
