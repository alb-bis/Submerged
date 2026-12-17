/* SPDX-License-Identifier: GPL-3.0-only */
/* The black keys on HOME: eleven small sounds, all synthesised. Needs SR, noise() and fastmath.h. */
#define NSFX 11
#define SFX_V 3                          /* how many ring at once */
typedef struct { int type, on; float t, ph[4], a, b, gate; } sfx_t;
static sfx_t sfx[SFX_V];
static int sfx_next;
static volatile int8_t sfx_req = -1;
static const float SFX_LEN[NSFX] = {0.5f, 1.4f, 1.1f, 1.8f, 1.6f, 1.0f, 1.8f, 0.6f, 1.2f, 2.0f, 1.3f};

static float osc(float *p, float hz) { *p += hz / SR; while (*p >= 1.0f) *p -= 1.0f; return fm_sin_turns(*p); }
static float band(sfx_t *v, float x, float lo, float hi)    /* one pole under, one over */
{
    v->a += hi / SR * 6.28f * (x - v->a);
    v->b += lo / SR * 6.28f * (v->a - v->b);
    return v->a - v->b;
}
static float ramp_in(float t, float a) { return t < a ? t / a : 1.0f; }

static float sfx_one(sfx_t *v)
{
    float t = v->t, len = SFX_LEN[v->type], u = t / len, s = 0.0f;
    switch (v->type) {
    case 0:                              /* drop */
        s = osc(&v->ph[0], 380.0f + 600.0f * (1.0f - fm_expf(-t / 0.04f))) * fm_expf(-t / 0.09f) * ramp_in(t, 0.003f);
        break;
    case 1:                              /* sonar */
        s = osc(&v->ph[0], 1180.0f) * fm_expf(-t / 0.3f) * ramp_in(t, 0.004f);
        break;
    case 2: {                            /* bubbles */
        static const float F[7] = {420.0f, 290.0f, 540.0f, 350.0f, 260.0f, 480.0f, 320.0f};
        int i = (int)(t / 0.13f);
        float w = t - 0.13f * (float)i;
        if (i < 7 && w < 0.09f)
            s = osc(&v->ph[0], F[i] * (1.0f + 13.0f * w)) * fm_expf(-w / 0.035f) * ramp_in(w, 0.004f) *
                ramp_in(0.09f - w, 0.006f) * 0.8f;
        break;
    }
    case 3:                              /* the swell, sucked back */
        s = band(v, noise(), 300.0f, 1400.0f) * u * u * u * ramp_in(len - t, 0.04f) * 1.4f;
        break;
    case 4:                              /* a chime in metal */
        s = (osc(&v->ph[0], 523.0f) + osc(&v->ph[1], 787.0f) + osc(&v->ph[2], 1247.0f) + osc(&v->ph[3], 1661.0f)) *
            0.25f * fm_expf(-t / 0.35f) * ramp_in(t, 0.002f);
        break;
    case 5: {                            /* the hull creaking */
        float click = 0.0f;
        v->ph[0] += (18.0f + 30.0f * t) / SR;
        if (v->ph[0] >= 1.0f) { v->ph[0] -= 1.0f; click = 14.0f; }
        s = band(v, click, 500.0f, 1100.0f) * fm_sin_turns(u * 0.5f);
        break;
    }
    case 6:                              /* a buoy calling */
        s = (osc(&v->ph[0], 196.0f * (1.0f + 0.012f * fm_sin_turns(FRAC(t * 4.0f)))) + 0.4f * osc(&v->ph[1], 294.0f)) *
            0.7f * fm_expf(-t / 0.6f) * ramp_in(t, 0.12f);
        break;
    case 7: {                            /* clicks, echoing */
        static const float G[4] = {1.0f, 0.7f, 0.49f, 0.34f};
        int i = (int)(t / 0.139f);
        float w = t - 0.139f * (float)i;
        s = band(v, noise(), 1800.0f, 3200.0f);
        s = i < 4 && w < 0.02f ? s * fm_expf(-w / 0.004f) * G[i] * 1.6f : 0.0f;
        break;
    }
    case 8:                              /* a thud from below */
        s = (osc(&v->ph[0], 48.0f + 40.0f * fm_expf(-t / 0.05f)) + band(v, noise(), 20.0f, 200.0f) * 0.8f) *
            fm_expf(-t / 0.3f) * ramp_in(t, 0.004f);
        break;
    case 9: {                            /* whale */
        float e = fm_sin_turns(u * 0.5f);
        s = osc(&v->ph[0], 220.0f + 130.0f * e * e) * e * e;
        break;
    }
    default: {                           /* radio from far off */
        float e = fm_sin_turns(u * 0.5f);
        float g = fm_sin_turns(FRAC(t * 7.0f + 0.48f * fm_sin_turns(FRAC(t * 1.43f)))) > 0.0f ? 1.0f : 0.0f;
        v->gate += 0.02f * (g - v->gate);
        s = (band(v, noise(), 900.0f, 2200.0f) * 1.4f * v->gate + 0.25f * osc(&v->ph[0], 1400.0f + 200.0f * t)) * e;
        break;
    }
    }
    v->t += 1.0f / SR;
    if (v->t >= len) v->on = 0;
    return s;
}

static float sfx_render(void)
{
    if (sfx_req >= 0 && sfx_req < NSFX) {
        sfx_t *v = &sfx[sfx_next];
        sfx_next = (sfx_next + 1) % SFX_V;
        memset(v, 0, sizeof *v);
        v->type = sfx_req; v->on = 1;
        sfx_req = -1;
    }
    float s = 0.0f;
    for (int i = 0; i < SFX_V; i++)
        if (sfx[i].on) s += sfx_one(&sfx[i]);
    return s * 0.38f;                    /* over the kick: they have to be heard */
}
