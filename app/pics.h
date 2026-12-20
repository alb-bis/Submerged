/* SPDX-License-Identifier: GPL-3.0-only */
/* Submerged: the small pictures, one a knob. A page of four draws them in four boxes; each is told its value (0 to 1),
 * the clock, and ea: seconds since the last hit (or a loop of its own while nothing plays). Included by app.c after box(), txt() and fc(). */
#pragma once

enum {
    PC_ATT, PC_RESO, PC_HI, PC_LO,                       /* ENV */
    PC_TIDE, PC_TIME, PC_MURK, PC_TAIL,                  /* TIDE */
    PC_ETIME, PC_FEED, PC_ETONE, PC_SEND, PC_CROSS, PC_WOB, PC_VOICE, PC_REV,   /* ECHO */
    PC_WAVE, PC_LP, PC_LEN, PC_THICK, PC_HARM, PC_PITCH, PC_DRIVE, PC_SHAKE, PC_CRK, PC_SWAY, PC_LEVEL   /* the instruments */
};

static void ln(int x0, int y0, int x1, int y1, uint16_t c) { cv_line(x0, y0 + band_o, x1, y1 + band_o, fc(c)); }
static void pic_ring(int cx, int cy, float r, uint16_t c)
{
    int px = 0, py = 0;
    for (int s = 0; s <= 24; s++) {
        float u = (float)s / 24.0f;
        int x = cx + (int)(r * fm_sin_turns(FRAC(u + 0.25f))), y = cy + (int)(r * fm_sin_turns(u));
        if (s) ln(px, py, x, y, c);
        px = x; py = y;
    }
}
static float sn(float turns) { return fm_sin_turns(FRAC(turns)); }
/* a curve of 41 points, two pixels apart, from x0 */
static void poly(int x0, const int *y, uint16_t c)
{
    for (int i = 1; i <= 40; i++) ln(x0 + 2 * (i - 1), y[i - 1], x0 + 2 * i, y[i], c);
}

static void pic(int id, float f, int cx, int cy, float t, float ea, uint16_t col)
{
    int y[41];
    const int x0 = cx - 40, b = cy + 26;         /* b: the baseline */
    float cyc = FRAC(ea * 0.625f);               /* 0 to 1 over 1.6 s */
    switch (id) {
    case PC_ATT: {                               /* the rise, then the fall */
        float a = 0.08f + f * 0.62f;
        for (int i = 0; i <= 40; i++) { float s = (float)i / 40.0f; y[i] = b - (int)(44.0f * (s < a ? s / a : fm_expf(-(s - a) * 4.0f))); }
        poly(x0, y, col);
        int k = (int)(cyc * 40.0f); box(x0 + 2 * k - 1, y[k] - 1, 3, 3, INK);
    } break;
    case PC_RESO: {                              /* a bump on the filter's edge */
        float e = 0.5f + 0.2f * sn(t * 0.2f);
        for (int i = 0; i <= 40; i++) {
            float s = (float)i / 40.0f, d = (s - e) * 9.0f;
            float h = 0.6f - (s > e ? (s - e) * 0.9f : 0.0f) + f * 0.3f * fm_expf(-d * d);
            y[i] = b - (int)(44.0f * h);
        }
        poly(x0, y, INK);
    } break;
    case PC_HI: case PC_LO: {                    /* what a cut takes away is shaded: f is where its edge stands (0 to 1) */
        int hi = id == PC_HI, e = (int)(f * 40.0f);
        for (int i = 0; i <= 40; i++) {
            float d = hi ? (float)(i - e) : (float)(e - i);
            y[i] = b - (int)(44.0f * (d > 0.0f ? fm_maxf(0.75f - d * 0.065f, 0.02f) : 0.75f));
        }
        poly(x0, y, hi ? SOFT : col);
        if (hi) for (int i = e; i < 40; i += 2) ln(x0 + 2 * i, cy - 18, x0 + 2 * i, b, DIM);
        else for (int i = 0; i < e; i += 2) ln(x0 + 2 * i, cy - 18, x0 + 2 * i, b, DIM);
    } break;
    case PC_TIDE: {                              /* the water */
        float lv = fm_maxf(f * 0.7f + 0.12f * sn(t * 0.13f), 0.0f);
        int top = b + 2 - (int)(lv * 58.0f);
        if (top > b - 4) top = b - 4;                       /* at 0 the water stays inside its frame */
        box(cx - 44, top, 88, b + 2 - top, RGB(18, 52, 58));
        for (int i = 0; i <= 40; i++) { y[i] = top + (int)(2.0f * sn(t * 0.3f + (float)i * 0.03f)); if (y[i] > b - 1) y[i] = b - 1; }
        poly(x0 - 4, y, col);
    } break;
    case PC_TIME: {                              /* a hand round a clock: one turn takes the bars the knob says */
        int bars = 1 << (int)(f * 4.0f + 0.5f);
        pic_ring(cx, cy + 4, 26.0f, DIM);
        float a = t / (float)bars * 0.4f;
        ln(cx, cy + 4, cx + (int)(24.0f * sn(a)), cy + 4 - (int)(24.0f * sn(a + 0.25f)), INK);
        for (int k = 0; k < bars && bars < 17; k++) box(cx + (int)(26.0f * sn((float)k / (float)bars)) - 1, cy + 3 - (int)(26.0f * sn((float)k / (float)bars + 0.25f)), 3, 3, SOFT);
    } break;
    case PC_MURK: {                              /* the more murk, the less you see of the bars */
        for (int i = 0; i < 14; i++) { int h = 10 + (i * 37) % 17; box(x0 + i * 6, b - h, 4, h, fade(INK, 0.9f - 0.75f * f)); }
        for (int k = 0; k < 5; k++) box(cx - 36 + k * 16 + (int)(6.0f * sn(t * 0.15f + (float)k * 0.2f)), cy - 10 + (int)(f * 4.0f), 14, 28, fade(RGB(24, 44, 50), 0.2f + 0.7f * f));
    } break;
    case PC_TAIL: {                              /* the chords' tails left behind */
        for (int i = 0; i < 9; i++) {
            float u = FRAC(t * 0.8f + (float)i * 0.11f), k = 1.0f - u / (0.3f + f * 0.9f);
            if (k > 0.0f) box(x0 + (int)(u * 80.0f), cy - 6 + (i % 3) * 8, 3, 3, fade(col, k));
        }
    } break;
    case PC_ETIME: {                             /* the repeats, nearer or further apart: f is the notch 0 to 3 over 3 */
        int gap = 6 + (int)(f * 3.0f * 3.6f + 0.5f);
        for (int n = 0; n < 5; n++) box(x0 + n * gap, cy + 6, 4, 4, fade(INK, fm_expf(-0.35f * (float)n)));
        int p = (int)(cyc * 1.6f * (float)gap * 3.0f); if (p > 4 * gap) p = 4 * gap;
        box(x0 + p, cy - 12, 2, 10, col);
    } break;
    case PC_FEED: {                              /* how fast the repeats fall */
        float fb = 0.2f + f * 0.7f, h = 40.0f;
        for (int n = 0; n < 6; n++, h *= fb) box(x0 + n * 14, b - (int)h, 8, (int)h + 1, col);
    } break;
    case PC_ETONE: {                             /* the repeats darker, and narrower in the highs */
        for (int n = 0; n < 6; n++) {
            float k = (1.0f - 0.12f * (float)n) * (0.3f + 0.7f * f) * fm_expf(-0.16f * (float)n);
            box(x0 + n * 14, cy - 16, 10, 10 + (n * 13) % 9, fade(INK, k));
            int hh = 2 + (int)(10.0f * (1.0f - 0.12f * (float)n) * f);
            box(x0 + n * 14, cy + 20 - hh, 10, hh, fade(INK, k));
        }
    } break;
    case PC_SEND: {                              /* what goes to the echo: more of it, and wider */
        ln(x0, cy + 4, x0 + 32, cy + 4, SOFT);
        for (int n = 0; n < 3; n++) { float u = FRAC(t * 1.1f + (float)n / 3.0f); box(x0 + (int)(u * 32.0f), cy + 2, 3, 4, fade(INK, f * (1.0f - u))); }
        pic_ring(cx + 22, cy + 4, 10.0f + f * 16.0f, fade(col, 0.35f + 0.6f * f));
        pic_ring(cx + 22, cy + 4, 5.0f + f * 8.0f, fade(col, 0.6f));
    } break;
    case PC_CROSS: {                             /* the repeats leaning from one side to the other */
        ln(cx, cy - 16, cx, b, DIM);
        for (int n = 0; n < 6; n++) box(cx + (n & 1 ? 1 : -1) * (int)(f * 22.0f * (n ? 1.0f : 0.0f)) - 2, cy - 14 + n * 8, 5, 5, fade(INK, fm_expf(-0.3f * (float)n)));
    } break;
    case PC_WOB: {                               /* the tape wandering */
        for (int i = 0; i <= 40; i++) y[i] = cy + 4 + (int)(f * 10.0f * sn((float)i * 0.045f + t * 0.4f) + f * 4.0f * sn((float)i * 0.11f - t * 0.9f));
        poly(x0, y, INK);
        ln(x0, cy + 4, x0 + 80, cy + 4, DIM);
    } break;
    case PC_VOICE: {                             /* the band the repeats keep */
        for (int i = 0; i <= 40; i++) {
            float d = ((float)i - 20.0f) / 9.0f;
            y[i] = b - (int)(44.0f * (0.12f + (0.2f + 0.55f * f) * fm_expf(-d * d)));
        }
        poly(x0, y, col);
    } break;
    case PC_REV: {                               /* what the echo gives the reverb */
        for (int n = 0; n < 4; n++) {
            float u = FRAC(t * 0.5f + (float)n * 0.25f);
            pic_ring(cx, cy + 4, 4.0f + u * 30.0f, fade(col, f * (1.0f - u)));
        }
        box(cx - 2, cy + 2, 4, 4, INK);
    } break;
    case PC_WAVE: {                              /* the tone: the wave from soft to sharp */
        ln(x0, b - 22, x0 + 80, b - 22, DIM);
        for (int i = 0; i <= 40; i++) {
            float s = (float)i / 40.0f, saw = FRAC(s * 3.0f + t * 0.3f) * 2.0f - 1.0f;
            y[i] = b - 22 - (int)((sn(s * 3.0f + t * 0.15f) * (1.0f - f) + saw * f) * 14.0f);
        }
        poly(x0, y, INK);
    } break;
    case PC_LP: {                                /* the tone: the filter's corner */
        float e = 0.15f + f * 0.7f;
        for (int i = 0; i <= 40; i++) { float s = (float)i / 40.0f; y[i] = b - (int)(44.0f * (s < e ? 0.7f : fm_maxf(0.7f - (s - e) * 2.4f, 0.03f))); }
        poly(x0, y, INK);
    } break;
    case PC_LEN: {                               /* the length: how long a hit rings */
        float k = 7.0f - f * 5.5f;
        for (int i = 0; i < 80; i++) { int h = (int)(44.0f * fm_expf(-(float)i / 80.0f * k)); ln(x0 + i, b, x0 + i, b - h, col); }
        box(x0 + (int)(cyc * 78.0f), b - 2, 2, 4, INK);
    } break;
    case PC_THICK: {                             /* the voices piled, apart a little more each */
        int nv = 1 + (int)(f * 2.99f);
        for (int k = 0; k < 3; k++) {
            float dd = (float)(k - 1) * f * 6.0f;
            for (int i = 0; i <= 40; i++) y[i] = cy + 4 + (int)(9.0f * sn((float)i * 0.047f + t * 0.3f + dd * 0.03f) + dd * 1.5f);
            poly(x0, y, k == 1 ? INK : (k < nv ? col : DIM));
        }
    } break;
    case PC_HARM: {                              /* the bass and its octave */
        for (int i = 0; i <= 40; i++) { float s = (float)i / 40.0f; y[i] = cy + 4 - (int)(12.0f * (sn(s * 2.0f + t * 0.2f) + f * 0.8f * sn(s * 4.0f + t * 0.4f)) * 0.7f); }
        poly(x0, y, INK);
    } break;
    case PC_PITCH: {                             /* the kick's pitch: its sweep, high or low */
        float ph = 0.0f;
        for (int i = 0; i <= 40; i++) {
            float s = (float)i / 40.0f;
            ph += (0.05f + f * 0.1f) * (1.0f + 3.0f * fm_expf(-s * 8.0f));
            y[i] = cy + 4 - (int)(16.0f * sn(ph) * fm_expf(-s * 1.6f));
        }
        poly(x0, y, INK);
    } break;
    case PC_DRIVE: {                             /* the drive: the wave pushed flat */
        float g = 1.0f + f * 5.0f;
        for (int i = 0; i <= 40; i++) y[i] = cy + 4 - (int)(15.0f * fm_tanhf(g * sn((float)i * 0.04f + t * 0.2f)) / fm_tanhf(g));
        poly(x0, y, INK);
    } break;
    case PC_SHAKE: {                             /* the attack softened */
        float a = 0.03f + f * 0.4f;
        for (int i = 0; i <= 40; i++) { float s = (float)i / 40.0f; y[i] = b - (int)(40.0f * (s < a ? s / a : fm_expf(-(s - a) * 5.0f))); }
        poly(x0, y, INK);
    } break;
    case PC_CRK: {                               /* the crackle: specks */
        int n = (int)(f * 18.0f);
        uint32_t sd = (uint32_t)(t * 6.0f) * 2654435761u + 7u;
        for (int i = 0; i < n; i++) { sd = sd * 1664525u + 1013904223u; box(x0 + (int)((sd >> 8) % 80u), cy - 14 + (int)((sd >> 18) % 36u), 2, 2, INK); }
    } break;
    case PC_SWAY: {                              /* the sway: a slow swell */
        for (int i = 0; i <= 40; i++) y[i] = cy + 4 + (int)((6.0f + f * 12.0f * sn(t * 0.3f)) * sn((float)i * 0.08f + t * 0.5f));
        poly(x0, y, INK);
    } break;
    case PC_LEVEL: {                             /* the level: a meter */
        for (int i = 0; i < 12; i++) {
            int on = (float)i / 12.0f < f, h = 8 + (int)((float)i * 2.6f);
            box(x0 + i * 7, b - h, 5, h, on ? (i > 9 ? RUST : col) : DIM);
        }
    } break;
    }
}

/* the frame of a page of four: boxes, and each knob's name in the corner */
static void qframe(int y0, const char *const n[4])
{
    for (int q = 0; q < 4; q++) {
        int x = q & 1 ? 124 : 8, y = y0 + (q & 2 ? 80 : 0);
        box(x, y, 108, 1, DIM); box(x, y + 76, 108, 1, DIM); box(x, y, 1, 77, DIM); box(x + 107, y, 1, 77, DIM);
        txt(x + 5, y + 5, &FONT_XS, n[q], SOFT);
    }
}
static void qpic(int y0, int q, int id, float f, float t, float ea, uint16_t col)
{
    pic(id, f, q & 1 ? 178 : 62, y0 + (q & 2 ? 80 : 0) + 46, t, ea, col);
}
