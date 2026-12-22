/* SPDX-License-Identifier: GPL-3.0-only */
/* Submerged's five layers, the echo and the plate. All synthesised, 22050 Hz. The voicing (saw chords into a dark
 * low-pass and an echo, a ducking kick, a sub, a shaker and hiss) follows the dub techno of DUB-1 (sbegueria). */
#include "fastmath.h"

#define SR 22050.0f
#define NSTEP 128                        /* 8 bars */
#define NLOOP 256                        /* REC's loop: 16 bars at most */
enum { L_CHORDS, L_BASS, L_KICK, L_HATS, L_HISS, NL, L_PAD = NL, NI };   /* NI: what SEL pages through; PAD has no row in HOME */
#include "fx.h"
#include "cut.h"

#define NTYPE 13
static const uint8_t CHORD[NTYPE][4] = {   /* MemCard's list */
    {0, 3, 7, 10}, {0, 4, 7, 11}, {0, 3, 10, 14}, {0, 4, 11, 14}, {0, 4, 7, 10}, {0, 4, 10, 14}, {0, 2, 7, 12},
    {0, 5, 7, 12}, {0, 4, 7, 14}, {0, 3, 10, 17}, {0, 4, 7, 9}, {0, 3, 7, 12}, {0, 4, 7, 12}};

#define NSCENE 20
#define NSLOT 8                              /* how many of them the save can keep changed */
#define SC_STEPS 64                           /* a scene's chords and bass: 4 bars at most */
enum { SC_WATER = 1, SC_SPARKS = 2 };         /* drums clean over a drowned mix; stray hits */
typedef struct { uint8_t step[2][SC_STEPS], stype[SC_STEPS], drum[4][SC_STEPS / 8], bars[4], bpm, flags; } scene_t;

typedef struct {
    uint32_t magic;
    uint8_t step[4][NSTEP];              /* chords, bass: the step's MIDI note; kick, hats: 1; 0: empty */
    uint8_t stype[NSTEP];                /* chords: each step's type */
    uint8_t loop[4][NLOOP], ltype[NLOOP];  /* what REC played: MIDI note or 1 */
    uint8_t loop_bars, loop_org;         /* 2, 4, 8, 16 bars; the take's first sixteenth (mod 256) */
    uint8_t ttime, murk, tail;           /* TIDE: bars to sink (1 << ttime), and how the bottom sounds */
    uint8_t bars[4];                     /* 1, 2 or 4 */
    uint8_t p[NL][4];                    /* each layer's four knobs, 0..100 */
    uint8_t shape[4];                    /* SHAPE, 0..100: sine, triangle, saw, square; hats: soft to metal */
    uint8_t dark, depth, wear, bpm, drift, mute;
    uint8_t scene, flags;                /* the one in step, stype and bars; its flags */
    uint8_t edited[NSLOT];               /* the save's changed scenes: number + 1; 0: free */
    scene_t slot[NSLOT];
    uint8_t pad[4];                      /* PAD: TONE, SWAY, ECHO, LEVEL (kept after everything: a saved song from before still loads) */
    uint8_t night;                       /* NIGHT: the room next door, 0..100 (in its place DEPTH, now unused, was kept: the sizes before still load) */
} song_t;
static song_t song;

/* what the screen reads */
static volatile float vu[NI];
static volatile uint32_t now_step;
static volatile uint8_t playing;
/* what the UI asks: a note to sound now */
static volatile int16_t hit_req[4] = {-1, -1, -1, -1};
static volatile uint8_t ghost, ghost_now, hit_type, rec_armed;
static uint8_t last_n = 48, last_t;
static float kgate;                      /* the kick sends the echo only its attack: its tail would hide the repeats */
static volatile uint8_t prog;            /* where the progression is (PDEG) */
static volatile int8_t follow;                /* semitones the sequence's bass and chords move: the last chord played */
static volatile int8_t chord_oct;             /* OCT: the sequenced chords an octave down or up, with the keys */
static volatile float tide;               /* 0: the surface, 1: the bottom */
static volatile int8_t tide_dir;
static uint8_t mem_n[32], mem_t[32], old_n[32], old_t[32];    /* the chords played: these two bars, the two before */
static struct { float ph[8], inc[8], t, len, lp; int on, fwd; } gv;
/* GHOST answering the player (after Wirfahrn's Lead): the chords played are the call (their sixteenth, note, type) */
#define NCALL 8
static volatile uint8_t call_n[NCALL], call_t[NCALL], call_c, call_root = 48;
static volatile uint32_t call_at[NCALL];
static uint8_t ans_n[NCALL], ans_t[NCALL];
static uint32_t ans_at[NCALL], ans_quiet;          /* (until then: no reversed echo) */
static volatile uint8_t ans_c;
static volatile float intro_gain = 1.0f;              /* the chord type of a key's hit */
static volatile int count_in;                  /* sixteenths still to count before REC records */

typedef struct { float ph[12], inc[12], env, dec, lp, lp2, t, f; int on; } voice_t;
static voice_t vc, vb, vk, vh;
static uint32_t rnd = 22222u;
static float noise(void) { rnd = rnd * 1664525u + 1013904223u; return (float)(int32_t)rnd * (1.0f / 2147483648.0f); }
/* SHAPE: one third each from sine to triangle, to saw, to square (p in 0..1, m in 0..1) */
static float morph(float p, float m)
{
    float tri = p < 0.25f ? 4.0f * p : p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f;
    float saw = p < 0.5f ? 2.0f * p : 2.0f * p - 2.0f;
    float x = m * 3.0f;
    if (x <= 1.0f) { float s = fm_sin_turns(p); return s + (tri - s) * x; }
    if (x <= 2.0f) return tri + (saw - tri) * (x - 1.0f);
    return saw + ((p < 0.5f ? 0.7f : -0.7f) - saw) * (x - 2.0f);
}
static float shape(int l) { return (float)song.shape[l] * 0.01f * (1.0f - 0.85f * tide); }   /* to the sine, sinking */
static float midi_hz(int n) { return 440.0f * fm_exp2f((float)(n - 69) / 12.0f); }
static float knob(int l, int k) { return (float)(l == L_PAD ? song.pad[k] : song.p[l][k]) * 0.01f; }
static uint32_t loop_at(uint32_t s) { return (s + 256u - song.loop_org) % (16u * song.loop_bars); }

#define ECHO_N 16384                     /* 0.74 s: three sixteenths at 70 BPM and more */
static int16_t echo_b[ECHO_N] PLAT_POOL;
static int echo_w;
static float echo_lp, echo_hp, echo_wob;
static const uint16_t CL[6] = {1557, 1867, 2053, 2399, 341, 113};   /* four combs, two all-passes */
static float cmb[4][2400] PLAT_POOL, apb[2][342] PLAT_POOL;
static float cmb_lp[4];
static int ci[6];
static float duck, step_left, hiss_g, water, dry_lp[2], echo_d, drift_ph, wow_ph, master_lp[2], hiss_lp, hiss_lp2, crack;
static uint32_t step_count;

/* the hats: a sample at the output's rate */
#include "hat_smp.h"
static float hs_pos = (float)HAT_N, hs_env, hs_out[2];

/* EDIT, for the chords (0) and the bass (1): CHIFF (a rimshot on each hit), HAZE (how washed and echoed it is), BLOOM (the tail opens wide),
 * TUNE (sharp or flat, in cents) */
#include "chiff_smp.h"
static uint8_t edt[2][4] = {{0, 100, 80, 70}, {0, 100, 0, 50}};
#define CHIFF_G 1.5f
#define CHIFF_E 3.0f
static float tune_c[2] = {1.0f, 1.0f};
typedef struct { float pos, t, lv, lp[2]; } chiff_t;
static chiff_t chf[2] = {{(float)CHIFF_N, 0, 0, {0, 0}}, {(float)CHIFF_N, 0, 0, {0, 0}}};
static void chiff_start(int g) { chf[g].pos = 0.0f; chf[g].t = 0.0f; chf[g].lv = 0.6f + 0.2f * (noise() + 1.0f); }
static void chiff_process(int g, float *l, float *r)
{
    chiff_t *c = &chf[g];
    *l = *r = 0.0f;
    if (c->pos >= (float)CHIFF_N) return;
    float h = (float)edt[g][1] * 0.01f;
    float rise = (0.001f + 0.011f * h) * SR, tail = (0.03f + 0.11f * h) * SR;
    int i = (int)c->pos, j = i >= 11 ? i - 11 : 0;
    float env = (1.0f - fm_expf(-c->t / rise)) * fm_expf(-c->t / tail);
    float k = 0.85f - 0.5f * h, gn = (float)edt[g][0] * 0.02f * CHIFF_G * c->lv * env * (1.0f / 127.0f);
    c->lp[0] += k * ((float)CHIFF_SMP[i] * gn - c->lp[0]);
    c->lp[1] += k * ((float)CHIFF_SMP[j] * gn - c->lp[1]);
    *l = c->lp[0]; *r = c->lp[1];
    c->pos += 1.0f; c->t += 1.0f;
}
/* BLOOM: the hit starts in the middle; its tail splits in two allpass chains, and each side leans into the other */
static float bl_l1[2][165] PLAT_POOL, bl_l2[2][69] PLAT_POOL, bl_l3[2][48] PLAT_POOL, bl_r1[2][209] PLAT_POOL, bl_r2[2][90] PLAT_POOL, bl_r3[2][56] PLAT_POOL;
static float bl_xl[2][949] PLAT_POOL, bl_xr[2][1257] PLAT_POOL;
static int bl_i[2][8];
static float apf(float *b, int n, int *i, float g, float x)
{
    float w = x + g * b[*i], y = b[*i] - g * w;
    b[*i] = w; if (++*i >= n) *i = 0;
    return y;
}
static float bl_dly(float *b, int n, int *i, float x) { float y = b[*i]; b[*i] = x; if (++*i >= n) *i = 0; return y; }
static void bloom_process(int g, float since, float *a, float *b)
{
    float k = (float)edt[g][2] * 0.01f;
    if (k < 0.005f) return;
    /* the wet half runs at half the rate (every line half as long): a step on every second call, the output ramped between the steps */
    static uint8_t odd[2]; static float cl[2], cr[2], pl[2], pr[2], gw[2], acc[2];
    int *q = bl_i[g];
    float m = 0.5f * (*a + *b);
    if (odd[g] ^= 1u) { acc[g] = m; }
    else {
        float mi = 0.5f * (acc[g] + m);
        pl[g] = cl[g]; pr[g] = cr[g];
        float l = apf(bl_l3[g], 24, &q[2], 0.5f, apf(bl_l2[g], 34, &q[1], 0.55f, apf(bl_l1[g], 82, &q[0], 0.6f, mi)));
        float r = apf(bl_r3[g], 28, &q[5], -0.5f, apf(bl_r2[g], 45, &q[4], -0.55f, apf(bl_r1[g], 104, &q[3], -0.6f, mi)));
        float xl = bl_dly(bl_xl[g], 474, &q[6], l), xr = bl_dly(bl_xr[g], 628, &q[7], r);
        cl[g] = l + 0.35f * xr; cr[g] = r + 0.35f * xl;
        gw[g] = k * (1.0f - fm_expf(-fm_maxf(since - 0.02f * SR, 0.0f) / (0.35f * SR)));
    }
    float wl = odd[g] ? cl[g] : 0.5f * (pl[g] + cl[g]), wr = odd[g] ? cr[g] : 0.5f * (pr[g] + cr[g]), w = gw[g];
    *a = m * (1.0f - w) + wl * w;
    *b = m * (1.0f - w) + wr * w;
}

static void trigger(int l, int note, int type)
{
    if (l < NT) att_hit(l);
    if (l == L_KICK) kgate = 1.0f;
    if (l == L_CHORDS) { last_n = (uint8_t)note; last_t = (uint8_t)type; tune_c[0] = fm_exp2f(((float)edt[0][3] - 50.0f) / 1200.0f); chiff_start(0); }
    if (l == L_CHORDS && playing) { mem_n[now_step % 32u] = (uint8_t)(note - follow); mem_t[now_step % 32u] = (uint8_t)type; }
    float len = knob(l, 1);
    if (l == L_CHORDS) len += (1.0f - len) * tide * (float)song.tail * 0.006f;
    if (l == L_CHORDS) {
        const uint8_t *IV = CHORD[type];
        static const float DT[3] = {1.0f, 1.0083f, 0.9921f};
        for (int n = 0; n < 4; n++)
            for (int k = 0; k < 3; k++)
                vc.inc[n * 3 + k] = midi_hz(note + IV[n]) * DT[k] * tune_c[0] / SR;
        vc.dec = 1.0f - 1.0f / (SR * (0.05f + len * len * 2.0f));
        vc.env = 1.0f; vc.t = 0.0f;
        vc.f = fm_exp2f((float)(note - 46) / 12.0f * 0.8f + noise() * 0.22f);   /* never twice the same */    /* the filter follows the keys */
    } else if (l == L_BASS) {
        tune_c[1] = fm_exp2f(((float)edt[1][3] - 50.0f) / 1200.0f); chiff_start(1);
        vb.inc[0] = midi_hz(note) * tune_c[1] / SR;
        vb.dec = 1.0f - 1.0f / (SR * (0.08f + len * len * 3.0f));
        vb.env = 1.0f; vb.t = 0.0f;
    } else if (l == L_KICK) {
        vk.ph[0] = 0.0f; vk.env = note == 2 ? 0.4f : 1.0f; vk.t = 0.0f; vk.f = 36.0f + knob(l, 0) * 30.0f;
        vk.dec = 1.0f - 1.0f / (SR * (0.04f + len * len * 0.7f));
        duck = note == 2 ? 0.3f : 1.0f;
    } else {
        hs_pos = 0.0f;
        hs_env = note == 2 ? 0.35f : 1.0f;
    }
}

static void ghost_start(int note, int type)
{
    const uint8_t *IV = CHORD[type];
    for (int n = 0; n < 4; n++)
        for (int k = 0; k < 2; k++)
            gv.inc[n * 2 + k] = midi_hz(note - 12 + IV[n]) * (k ? 1.008f : 1.0f) / SR;
    gv.t = 0.0f; gv.len = SR * 2.0f; gv.on = 1; gv.fwd = 0;
}

static const uint8_t KEY[7] = {0, 2, 3, 5, 7, 8, 10};       /* natural minor */
static int to_deg(int d)                                   /* semitones from the root -> scale degree */
{
    int oct = (d + 120) / 12 - 10, pc = d - 12 * oct, best = 0;
    for (int i = 1; i < 7; i++)
        if ((KEY[i] - pc) * (KEY[i] - pc) < (KEY[best] - pc) * (KEY[best] - pc)) best = i;
    return 7 * oct + best;
}
static int of_deg(int g) { int oct = (g + 70) / 7 - 10; return 12 * oct + KEY[g - 7 * oct]; }
static int near_tone(int g, int tones)                     /* the nearest other degree among tones (bits 0..6) */
{
    for (int k = 1; k < 7; k++) {
        int up = noise() > 0.0f ? k : -k;
        if (tones >> ((g + up + 70) % 7) & 1) return g + up;
        if (tones >> ((g - up + 70) % 7) & 1) return g - up;
    }
    return g;
}
/* the answer: the call's rhythm, related notes (not a copy), starting by where the player stopped, strong beats on
 * chord tones, closing on the root or the fifth. It starts on the next bar, in the key that is sounding then, with
 * that key's own chords (natural minor; never the diminished second), so it cannot clash with the sequence */
static void answer_make(uint32_t s)
{
    static const uint8_t OWN[7] = {0, 1, 1, 0, 0, 1, 4};     /* m7, -, M7, m7, m7, M7, 7 */
    int n = call_c, root = call_root, last = to_deg(call_n[n - 1] - root);
    uint32_t go = (s + 19u) & ~15u;                           /* a bar line, at least a beat away */
    for (int i = 0; i < n; i++) {
        int g = to_deg(call_n[i] - root), a;
        uint32_t off = call_at[i] - call_at[0];
        if (i == 0) a = last + (noise() > 0.0f ? 1 : -1) * (noise() > 0.0f ? 2 : 1);
        else if (i == n - 1) a = near_tone(g, 1 << 0 | 1 << 4);
        else if (off % 8u == 0u) a = near_tone(g, 1 << 0 | 1 << 2 | 1 << 4 | 1 << 6);
        else a = g + (noise() > 0.0f ? 1 : -1);
        int m = (a + 70) % 7;
        if (m == 1) { a++; m = 2; }
        int note = 48 + follow + of_deg(a);
        while (note - (int)call_n[i] > 6) note -= 12;                        /* by where it was played */
        while ((int)call_n[i] - note > 6) note += 12;
        ans_n[i] = (uint8_t)(note < 29 ? note + 12 : note > 84 ? note - 12 : note);
        ans_t[i] = OWN[m];
        ans_at[i] = go + off;
    }
    ans_c = (uint8_t)n;
    ans_quiet = ans_at[n - 1] + 32u;
    call_c = 0;
}
/* The progression: each time the chords' loop is done (four bars at least) the sequence moves to a neighbour of the
 * same minor key, one that shares notes with where it is, and often home. Chords and bass move by scale degrees, so
 * whatever was written stays in the key */
enum { P_I, P_III, P_IV, P_V, P_VI, P_VII, NPROG };
static const int8_t PDEG[NPROG] = {0, 2, 3, 4, -2, -1};
static void prog_next(void)
{
    static const uint8_t TO[NPROG][4] = {
        {P_VI, P_IV, P_III, P_V}, {P_I, P_VI, P_V, P_I}, {P_I, P_VI, P_I, P_VI},
        {P_I, P_III, P_VII, P_I}, {P_I, P_IV, P_III, P_I}, {P_I, P_V, P_I, P_V}};
    prog = TO[prog][(int)((noise() + 1.0f) * 2.0f) & 3];
}
/* a written note (in C) where the progression is now; *type: its chord, made to fit the degree */
static int prog_note(int note, int *type)
{
    if (!prog) return note;
    int g = to_deg(note - 48) + PDEG[prog], m = (g + 70) % 7;
    if (m == 1) { g++; m = 2; }                              /* never the diminished second */
    if (type) {
        static const uint8_t SIZE[13] = {1, 1, 2, 2, 1, 2, 3, 4, 2, 2, 1, 0, 0};   /* triad, 7th, 9th, sus2, sus4 */
        int z = SIZE[*type];
        int major = m == 2 || m == 5, dom = m == 6;
        if (z == 3 || z == 4) *type = m == 0 || m == 3 ? *type : dom || m == 4 ? 7 : 6;
        else if (major) *type = z == 0 ? 12 : z == 1 ? 1 : 3;
        else if (dom) *type = z == 0 ? 12 : z == 1 ? 4 : 5;
        else *type = z == 0 ? 11 : z == 1 || m == 4 ? 0 : 2;  /* the fifth takes no ninth */
    }
    return 48 + of_deg(g);
}

static void answer_note(int note, int type)                /* the ghost's voice, forwards: a soft stab */
{
    const uint8_t *IV = CHORD[type];
    for (int n = 0; n < 4; n++)
        for (int k = 0; k < 2; k++)
            gv.inc[n * 2 + k] = midi_hz(note + IV[n]) * (k ? 1.008f : 1.0f) / SR;
    gv.t = 0.0f; gv.len = SR * 1.1f; gv.on = 1; gv.fwd = 1;
}

static volatile int8_t scene_req = -1;        /* comes in at the next bar line */

static volatile uint8_t bpm_to = 108;         /* the scene's tempo: the current one glides to it, 1 BPM a bar */

static scene_t bank[NSCENE];                 /* all of them; the current one's is brought up to date when it is left */

static void scene_keep(void)                 /* the current one back into the bank */
{
    scene_t *c = &bank[song.scene];
    for (int l = 0; l < 2; l++) memcpy(c->step[l], song.step[l], SC_STEPS);
    memcpy(c->stype, song.stype, SC_STEPS);
    memset(c->drum, 0, sizeof c->drum);
    for (int l = 0; l < 2; l++)
        for (int i = 0; i < SC_STEPS; i++)
            if (song.step[2 + l][i]) c->drum[2 * l + (song.step[2 + l][i] == 2)][i / 8] |= (uint8_t)(1u << i % 8);
    memcpy(c->bars, song.bars, 4);
    c->bpm = bpm_to;
}

static void scene_load(int n)
{
    const scene_t *c = &bank[n];
    for (int l = 0; l < 2; l++) memcpy(song.step[l], c->step[l], SC_STEPS);
    memcpy(song.stype, c->stype, SC_STEPS);
    for (int l = 0; l < 2; l++)
        for (int i = 0; i < SC_STEPS; i++)
            song.step[2 + l][i] = (uint8_t)(c->drum[2 * l][i / 8] >> i % 8 & 1 ? 1 : c->drum[2 * l + 1][i / 8] >> i % 8 & 1 ? 2 : 0);
    memcpy(song.bars, c->bars, 4);
    song.flags = c->flags;
    bpm_to = c->bpm;
    prog = 0;                                 /* a new scene starts at home */
    song.p[L_HISS][3] = 0;                   /* each scene begins without HISS */
    song.scene = (uint8_t)n;
}

static void scene_go(void)
{
    if (scene_req < 0) return;
    scene_keep();
    scene_load(scene_req);
    scene_req = -1;
}

static void on_step(uint32_t s)
{
    if (s % 16u == 0) {
        scene_go();
        if (song.bpm != bpm_to) song.bpm = (uint8_t)(song.bpm + (bpm_to > song.bpm ? 1 : -1));
    }
    now_step = s;
    uint32_t cyc = 16u * (song.bars[L_CHORDS] > 4 ? song.bars[L_CHORDS] : 4);
    if (s && s % cyc == 0) prog_next();
    if (count_in && !--count_in && rec_armed) {
        int l, i;
        for (l = 0; l < 4; l++) { for (i = 0; i < NLOOP && !song.loop[l][i]; i++) {} if (i < NLOOP) break; }
        if (l == 4) song.loop_org = (uint8_t)s;       /* a first take starts where it starts */
    }
    if (s % 32u == 0) {
        memcpy(old_n, mem_n, sizeof old_n); memcpy(old_t, mem_t, sizeof old_t);
        memset(mem_n, 0, sizeof mem_n);
    }
    int back = 31 - (int)(s % 32u);
    if (ghost_now) { ghost_now = 0; ans_quiet = s + 32u; }               /* just on: it listens first */
    if (!ghost) call_c = ans_c = 0;
    if (call_c && s >= call_at[call_c - 1] + 8u) answer_make(s);          /* two beats of rest: the ghost's turn */
    for (int i = 0; i < ans_c; i++)
        if (ans_at[i] == s) answer_note(ans_n[i], ans_t[i]);
    if (ghost && old_n[back] && !call_c && s >= ans_quiet) ghost_start(old_n[back] + follow, old_t[back]);
    for (int l = 0; l < 4; l++) {
        uint32_t i = s % (16u * song.bars[l]);
        if (song.mute >> l & 1u) continue;
        uint32_t at = loop_at(s);
        if (song.loop[l][at])                            /* the take goes over the sequence */
            trigger(l, song.loop[l][at], song.ltype[at]);
        else if (song.step[l][i]) {
            int ty = l == L_CHORDS ? song.stype[i] : 0, nt = song.step[l][i];
            if (l < 2) nt = prog_note(nt, l == L_CHORDS ? &ty : 0) + follow;
            trigger(l, nt + (l == L_CHORDS ? 12 * chord_oct : 0), ty);
        }
        else if (l == L_HATS && song.flags & SC_SPARKS && fm_fabsf(noise()) < 0.16f)
            trigger(l, 2, 0);                            /* a stray hit */
    }
    if (s % 64u == 63u && !(song.mute >> L_KICK & 1u)) trigger(L_KICK, 2, 0);   /* a nudge into the next four bars */

}

#include "sfx.h"

#define WOW_N 1024
static int16_t wow_b[2][WOW_N] PLAT_POOL;
static int wow_w, grain_left;
static float wp1, wp2, grain = 1.0f, grain_to = 1.0f, worn_lp[2];

/* NIGHT: the room next door. Four poles down to 3500 .. 600 Hz, a dip in the middle, the level made up */
static float nt_lp[2][4], nt_lo[2], nt_bd[2];
static void next_room(float a, float *x)
{
    float c = 1.0f - fm_exp2f(-(3500.0f - 2900.0f * a) * (6.2832f / SR) * 1.4427f);
    for (int ch = 0; ch < 2; ch++) {
        float y = x[ch];
        for (int k = 0; k < 4; k++) { nt_lp[ch][k] += c * (y - nt_lp[ch][k]); y = nt_lp[ch][k]; }
        float hi = y - nt_lo[ch] - 1.43f * nt_bd[ch];                 /* a state-variable filter round 1600 Hz: the notch is low + high */
        nt_bd[ch] += 0.456f * hi; nt_lo[ch] += 0.456f * nt_bd[ch];
        float notch = hi + nt_lo[ch];
        x[ch] = (y * (1.0f - 0.35f * a) + notch * 0.35f * a) * (1.0f - 0.3f * a) * (1.0f + 0.43f * a);
    }
}

static void worn(float wear, float *x)            /* x: left, right */
{
    for (int c = 0; c < 2; c++) wow_b[c][wow_w] = (int16_t)(fm_clampf(x[c], -1.9f, 1.9f) * 16000.0f);
    wp1 += 0.8f / SR; if (wp1 >= 1.0f) wp1 -= 1.0f;
    wp2 += 6.7f / SR; if (wp2 >= 1.0f) wp2 -= 1.0f;
    float d = 2.0f + wear * (150.0f * (1.0f + fm_sin_turns(wp1)) + 7.0f * (1.0f + fm_sin_turns(wp2)));
    int di = (int)d;
    float fr = d - (float)di;
    if (--grain_left <= 0) {                      /* a new grain of tape: sometimes there is less of it */
        grain_left = 500 + (int)(fm_fabsf(noise()) * 1800.0f);
        grain_to = fm_fabsf(noise()) < wear * 0.55f ? 1.0f - wear * (0.55f + 0.4f * fm_fabsf(noise())) : 1.0f;
    }
    grain += (grain_to - grain) * 0.012f;
    float dirt = wear * wear * (noise() * 0.012f + ((rnd >> 9) % 900u == 0u ? noise() * 0.22f : 0.0f));
    for (int c = 0; c < 2; c++) {
        float a = (float)wow_b[c][(wow_w - di) & (WOW_N - 1)], b = (float)wow_b[c][(wow_w - di - 1) & (WOW_N - 1)];
        float y = (a + (b - a) * fr) * (1.0f / 16000.0f);
        worn_lp[c] += (1.0f - 0.78f * wear) * (y - worn_lp[c]);
        x[c] = fm_tanhf(worn_lp[c] * (1.0f + 1.6f * wear)) / (1.0f + 0.5f * wear) * grain + dirt;
    }
    wow_w = (wow_w + 1) & (WOW_N - 1);
}

/* DEPTH: from the bottom of the knob, through the sound at its starting place (55), to the top */
static float deep(float d, float lo, float mid, float hi)
{
    return d < 0.55f ? lo + (mid - lo) * d / 0.55f : mid + (hi - mid) * (d - 0.55f) / 0.45f;
}

/* one stereo sample at 22050 Hz */
/* PAD: a bed under everything. The playing chord's own notes, folded into one octave (130-247 Hz), pure sines, two a
 * cent apart for each, dark, with a slow breath. On a new chord it dips, retunes and comes back. TONE, SWAY, ECHO (how much
 * goes to the echo's input), LEVEL. After the song's ears: it is never loud */
#define PAD_G 0.0173f
static float pad_ph[8], pad_inc[4], pad_g, pad_a, pad_lfo[4], pad_lg[4] = {1.0f, 1.0f, 1.0f, 1.0f}, pad_hp[2], pad_lp[2][4], pad_c = 0.3f;
static uint8_t pad_pc[4] = {255, 255, 255, 255};
static uint32_t pad_n;
static void pad_core(float *outl, float *outr)         /* at half the rate: sines under a low corner, nothing up there to lose */
{
    float pv = knob(L_PAD, 3);
    pad_g += (pv * pv * PAD_G * (playing ? 1.0f : 0.0f) * intro_gain - pad_g) * 0.0003f;
    *outl = *outr = 0.0f;
    if (pad_g < 1e-6f) return;
    if (!(pad_n++ & 15u)) {                                   /* the slow things, every 32 samples */
        static const float RATE[4] = {0.031f, 0.047f, 0.062f, 0.079f};
        for (int n = 0; n < 4; n++) {
            pad_lfo[n] = FRAC(pad_lfo[n] + 32.0f * RATE[n] / SR);
            pad_lg[n] = 1.0f + knob(L_PAD, 1) * 0.3f * fm_sin_turns(pad_lfo[n]);
        }
        float x = 6.2832f * (450.0f + knob(L_PAD, 0) * 1000.0f) * 2.3f * 2.0f / SR;
        pad_c = x / (1.0f + x);                               /* four poles in a row: the corner is lower than each */
    }
    uint8_t want[4];
    int same = 1;
    for (int n = 0; n < 4; n++) { want[n] = (uint8_t)((last_n + CHORD[last_t][n]) % 12); same &= want[n] == pad_pc[n]; }
    if (!same) {
        pad_a -= 2.0f / (0.5f * SR);
        if (pad_a <= 0.0f) {
            pad_a = 0.0f;
            for (int n = 0; n < 4; n++) { pad_pc[n] = want[n]; pad_inc[n] = midi_hz(48 + want[n]) * tune_c[0] * 2.0f / SR; }
        }
    } else if (pad_a < 1.0f) pad_a = fm_minf(1.0f, pad_a + 2.0f / (1.0f * SR));
    float l = 0.0f, r = 0.0f;
    for (int n = 0; n < 4; n++) {
        pad_ph[2 * n] = FRAC(pad_ph[2 * n] + pad_inc[n] * 0.99942f);
        pad_ph[2 * n + 1] = FRAC(pad_ph[2 * n + 1] + pad_inc[n] * 1.00058f);
        float a = fm_sin_turns(pad_ph[2 * n]), b = fm_sin_turns(pad_ph[2 * n + 1]);
        l += pad_lg[n] * (a + 0.4f * b); r += pad_lg[n] * (b + 0.4f * a);
    }
    pad_hp[0] += 0.0591f * (l - pad_hp[0]); pad_hp[1] += 0.0591f * (r - pad_hp[1]);
    l -= pad_hp[0]; r -= pad_hp[1];
    for (int k = 0; k < 4; k++) {
        pad_lp[0][k] += pad_c * (l - pad_lp[0][k]); l = pad_lp[0][k];
        pad_lp[1][k] += pad_c * (r - pad_lp[1][k]); r = pad_lp[1][k];
    }
    *outl = l * pad_g * pad_a; *outr = r * pad_g * pad_a;
}
static void pad_process(float *outl, float *outr)
{
    static float pl, pr, cl, cr; static uint8_t odd;
    if (odd ^= 1u) { pl = cl; pr = cr; pad_core(&cl, &cr); *outl = 0.5f * (pl + cl); *outr = 0.5f * (pr + cr); }
    else { *outl = cl; *outr = cr; }
}

static uint16_t dbg_off;                                 /* diagnostic: blocks switched off from the SYSTEM pages (bit set = off) */
static void engine_frame(float *outl, float *outr)
{
    float spb = SR * 15.0f / (float)song.bpm;            /* samples a sixteenth */
    float wear = (float)song.wear * 0.01f, dark = (float)song.dark * 0.01f, depth = 0.55f;              /* the space the sound had at DEPTH 55 */
    float x[NT], s;
    if (tide_dir) {                                      /* TIDE moving by itself, in bars */
        float t = tide + (float)tide_dir / ((float)(16 << song.ttime) * spb);
        if (t >= 1.0f) { t = 1.0f; tide_dir = 0; }
        if (t <= 0.0f) { t = 0.0f; tide_dir = 0; }
        tide = t;
    }
    float tail = (float)song.tail * 0.01f * tide, murk = (float)song.murk * 0.01f;
    depth += (1.0f - depth) * tail;
    for (int l = 0; l < 4; l++)
        if (hit_req[l] >= 0) { trigger(l, hit_req[l], hit_type); hit_req[l] = -1; }
    if (playing) {
        if (step_left <= 0.0f) { step_left += spb; on_step(step_count++); }
        step_left -= 1.0f;
    }
    float t16 = playing ? fm_clampf((float)((step_count + 15u) % 16u) + 1.0f - step_left / spb, 0.0f, 15.999f) : 0.0f;

    /* DRIFT: a slow tide on the chords' filter; WEAR: the pitch unsteady */
    drift_ph += 0.085f / SR; if (drift_ph >= 1.0f) drift_ph -= 1.0f;
    wow_ph += 1.7f / SR; if (wow_ph >= 1.0f) wow_ph -= 1.0f;
    float da = (float)song.drift * 0.01f;
    float drift = da * fm_sin_turns(drift_ph), drift2 = da * fm_sin_turns(FRAC(drift_ph * 1.618f + 0.25f));
    float wob = 1.0f;

    s = 0.0f;
    if (vc.env > 0.0005f && !(dbg_off & 1u)) {
        int voices = 1 + (int)(knob(L_CHORDS, 2) * 2.99f);
        float mm = fm_clampf(shape(L_CHORDS) + 0.45f * drift2, 0.0f, 1.0f), mx = mm * 3.0f;     /* the shape is the same for every voice: worked out once */
        float k1 = mx <= 1.0f ? mx : 0.0f, k2 = mx <= 1.0f ? 0.0f : mx <= 2.0f ? mx - 1.0f : 1.0f, k3 = mx <= 2.0f ? 0.0f : mx - 2.0f;
        for (int n = 0; n < 4; n++)
            for (int k = 0; k < voices; k++) {
                float *p = &vc.ph[n * 3 + k];
                *p += vc.inc[n * 3 + k] * wob; if (*p >= 1.0f) *p -= 1.0f;
                float ph = *p;
                float tri = ph < 0.25f ? 4.0f * ph : ph < 0.75f ? 2.0f - 4.0f * ph : 4.0f * ph - 4.0f;
                if (mx <= 1.0f) { float sn = fm_sin_turns(ph); s += sn + (tri - sn) * k1; }
                else {
                    float saw = ph < 0.5f ? 2.0f * ph : 2.0f * ph - 2.0f;
                    float w2 = tri + (saw - tri) * k2;
                    s += mx <= 2.0f ? w2 : saw + ((ph < 0.5f ? 0.7f : -0.7f) - saw) * k3;
                }
            }
        s *= 0.11f / (float)(voices + 1);
        float att = fm_clampf(vc.t / (0.012f * SR), 0.0f, 1.0f);
        float cut = fm_clampf(0.015f + knob(L_CHORDS, 0) * knob(L_CHORDS, 0) * 0.45f, 0.01f, 0.6f);
        cut *= fm_exp2f(drift * 2.6f);
        cut = fm_clampf(cut * (0.6f + 0.6f * shape(L_CHORDS)) * vc.f * (0.55f + 0.45f * vc.env), 0.01f, 0.7f);
        vc.lp += cut * (s - vc.lp); vc.lp2 += cut * (vc.lp - vc.lp2);
        s = vc.lp2 * vc.env * att * 7.0f;
        vc.env *= vc.dec; vc.t += 1.0f;
    }
    x[T_CHORDS] = s;

    s = 0.0f;
    if (vb.env > 0.0005f && !(dbg_off & 2u)) {
        vb.ph[0] += vb.inc[0]; if (vb.ph[0] >= 1.0f) vb.ph[0] -= 1.0f;
        float a = morph(vb.ph[0], shape(L_BASS)) * (1.0f - 0.3f * shape(L_BASS));
        float h = fm_sin_turns(FRAC(vb.ph[0] * 2.0f)) * knob(L_BASS, 2) * 0.5f;
        float c = 0.02f + knob(L_BASS, 0) * 0.3f + shape(L_BASS) * shape(L_BASS) * 0.3f;
        vb.lp += fm_clampf(c * fm_exp2f(drift2 * 1.6f), 0.005f, 0.9f) * (fm_tanhf((a + h) * 1.4f) - vb.lp);
        s = vb.lp * vb.env * fm_clampf(vb.t / (0.008f * SR), 0.0f, 1.0f);
        vb.env *= vb.dec; vb.t += 1.0f;
    }
    x[T_BASS] = s;

    s = 0.0f;
    if (vk.env > 0.0005f && !(dbg_off & 4u)) {
        float f = vk.f * (1.0f + 3.0f * fm_expf(-vk.t / (0.025f * SR)));
        vk.ph[0] += f / SR; if (vk.ph[0] >= 1.0f) vk.ph[0] -= 1.0f;
        s = fm_tanhf(morph(vk.ph[0], shape(L_KICK)) * vk.env * (1.0f + knob(L_KICK, 2) * 5.0f));
        vk.lp += (0.2f + 0.5f * shape(L_KICK)) * (s - vk.lp);
        s = vk.lp;
        vk.env *= vk.dec; vk.t += 1.0f;
    }
    x[T_KICK] = s;

    s = 0.0f;
    /* the hats: TONE their pitch, LENGTH shortens, SHAKE softens the attack */
    hs_out[0] = hs_out[1] = 0.0f;
    if (hs_pos < (float)(HAT_N - 1) && !(dbg_off & 4u)) {
        float step = fm_exp2f(knob(L_HATS, 0) - 0.55f);
        float dec = 1.0f - fm_maxf(0.35f - knob(L_HATS, 1), 0.0f) * 0.006f;
        for (int k = 0; k < 2 && hs_pos < (float)(HAT_N - 1); k++) {
            int at = (int)hs_pos;
            float fr = hs_pos - (float)at, a = (float)HAT_SMP[at], b = (float)HAT_SMP[at + 1];
            float soft = fm_maxf(knob(L_HATS, 2) - 0.4f, 0.0f) * 2000.0f;
            float att = soft > 0.0f ? fm_clampf(hs_pos / soft, 0.0f, 1.0f) : 1.0f;
            hs_out[k] = (a + (b - a) * fr) * (1.0f / 32000.0f) * hs_env * att;
            hs_env *= dec;
            hs_pos += step;
        }
    }
    if (!(song.flags & SC_WATER)) {              /* the other scenes: part dry on top, part through DARK and the rest */
        float w = (float)song.shape[L_HATS] * 0.01f, lv = 0.48f + 0.8f * w * w;   /* DIRT: as loud all the way */
        float d = (1.0f - w) * lv * knob(L_HATS, 3) * (1.0f - 0.65f * tide) * 0.4f * intro_gain;
        float x2 = hs_out[0] + hs_out[1], grit = fm_maxf(w - 0.8f, 0.0f) * 5.0f;   /* the last fifth: driven */
        s += (x2 + grit * (fm_tanhf(x2 * 2.0f) - x2)) * w * 0.3f * lv;
        hs_out[0] *= d; hs_out[1] *= d;
        vu[T_HATS] = fm_maxf(fm_fabsf(hs_out[0]) * 4.0f, vu[T_HATS]);
    } else if (cut_hi[T_HATS] || cut_lo[T_HATS] || cut_att[T_HATS] || fx_mask[T_HATS] || fx_am[T_HATS][0] || fx_am[T_HATS][1] || fx_am[T_HATS][2] || fx_am[T_HATS][3]) {                /* an effect on the clean hats: through their bus */
        s += hs_out[1] * 0.3f;
        hs_out[0] = hs_out[1] = 0.0f;
    } else {
        float g = knob(L_HATS, 3) * (1.0f - 0.65f * tide) * 0.4f * intro_gain;
        hs_out[0] *= g; hs_out[1] *= g;
        vu[T_HATS] = fm_maxf(fm_fabsf(hs_out[0]) * 4.0f, vu[T_HATS]);
    }
    x[T_HATS] = s;

    float l = 0.0f, r = 0.0f, send_d = 0.0f, send_r = 0.0f, dl = 0.0f, dr = 0.0f;   /* dl, dr: drums past DARK */
    water += ((song.flags & SC_WATER ? 1.0f : 0.0f) - water) * 0.0002f;
    float pump = 1.0f - 0.65f * duck;
    float room = 1.0f;                                /* the kick steps back while a black key's sound rings */
    for (int i = 0; i < SFX_V; i++) if (sfx[i].on) room = 0.6f;
    duck *= 1.0f - 9.0f / SR;
    fx_ramp();
    float pos = ((float)(now_step % 32u) + (t16 - (float)(int)t16)) * (1.0f / 32.0f);
    kgate = fm_maxf(kgate - 1.0f / (0.11f * SR), 0.0f);
    float snd_run = 0.0f, snd_orb = 0.0f, snd_sw = 0.0f, snd_bass = 0.0f;
    fx_pos2 = pos;
    for (int i = 0; i < NT; i++) {
        float a = x[i], b = x[i], level = knob(i, 3) * (i == T_KICK ? 1.1f : 1.0f);
        if (i == T_KICK) level *= 1.0f - 0.7f * tide;     /* the drums go far */
        if (i == T_KICK) level *= room;
        if (i == T_HATS) level *= 1.0f - 0.65f * tide;
        if (!(dbg_off & 8u)) fx_process(i, &a, &b, t16, spb);
        if (!(dbg_off & 4096u)) { att_process(i, &a, &b); cut_process(i, &a, &b); }
        if (i == T_KICK && cut_hi[i]) { a *= 1.35f; b *= 1.35f; }     /* what the cut takes, given back */
        float g = level * (i == T_KICK ? 1.0f : pump);
        a *= g; b *= g;
        if (!(dbg_off & 8u)) rise_process(i, &a, &b, pos);
        if (!(dbg_off & 8192u)) {
            if (i == T_CHORDS) bloom_process(0, vc.t, &a, &b);
            if (i == T_BASS) bloom_process(1, vb.t, &a, &b);
        }
        float m = 0.5f * (a + b);
        if (bec_src == NT || bec_src == i) snd_bass += i == T_KICK ? m * kgate : m;
        snd_run += m * (float)fx_am[i][AM_RUNAWAY] * 0.03f;
        snd_orb += m * (float)fx_am[i][AM_ORBIT] * 0.05f;
        snd_sw += m * (float)fx_am[i][AM_SWELL] * 0.06f;
        float past = i >= T_KICK ? water : 0.0f;
        l += a * (1.0f - past); r += b * (1.0f - past);
        dl += a * past; dr += b * past;
        send_d += 0.5f * (a + b) * fx_dl[i];
        send_r += 0.5f * (a + b) * fx_rv[i];
        vu[i] = fm_maxf(fm_fabsf(a) * 1.6f, vu[i] * 0.99975f);
    }

    if (bec_src == T_HATS || bec_src == NT) snd_bass += 0.5f * (hs_out[0] + hs_out[1]);   /* the sampled hats do not use the bus */
    snd_bass *= BEC_G[bec_src];

    float spirit = 0.0f;
    if (gv.on && !(dbg_off & 256u)) {                                     /* GHOST */
        float u = gv.t / gv.len, g = 0.0f;
        for (int k = 0; k < 8; k++) {
            gv.ph[k] += gv.inc[k]; if (gv.ph[k] >= 1.0f) gv.ph[k] -= 1.0f;
            g += morph(gv.ph[k], 0.6f);
        }
        gv.lp += 0.2f * (g * 0.11f - gv.lp);
        float r = 1.0f - u;
        spirit = gv.fwd ? gv.lp * r * r * (u < 0.01f ? u * 100.0f : 1.0f) * 1.3f
                        : gv.lp * u * fm_sqrtf(u) * (u > 0.93f ? (1.0f - u) / 0.07f : 1.0f);
        send_d += spirit * 0.8f;
        send_r += spirit * 2.0f;
        if ((gv.t += 1.0f) >= gv.len || !ghost) gv.on = 0;
    }

    /* DRONE (FX, on any target): the chord's root and fifth, low, detuned, its tone slowly opening and closing */
    static float drn_ph[6], drn_f = 65.4f, drn_g, drn_lp[2][2], drn_lfo;
    float drl = 0.0f, drr = 0.0f;
    int drone = 0;
    for (int i = 0; i < NT; i++) drone |= fx_mask[i] >> FX_DRONE & 1u;
    drn_g = flush(drn_g + ((drone && intro_gain >= 1.0f ? 1.0f : 0.0f) - drn_g) * 0.00006f);
    if (drn_g > 0.0005f && !(dbg_off & 256u)) {
        static const float MUL[6] = {1.0f, 1.004f, 1.4983f * 0.997f, 0.996f, 1.002f, 1.4983f * 1.003f};
        drn_f += (midi_hz(36 + last_n % 12) - drn_f) * 0.0002f;          /* glides to the new chord */
        drn_lfo += 0.117f / SR; if (drn_lfo >= 1.0f) drn_lfo -= 1.0f;
        float c = 0.072f + 0.07f * (0.5f - 0.5f * fm_sin_turns(drn_lfo + 0.25f));
        for (int k = 0; k < 6; k++) {
            drn_ph[k] += drn_f * MUL[k] / SR; if (drn_ph[k] >= 1.0f) drn_ph[k] -= 1.0f;
            float y = (2.0f * drn_ph[k] - 1.0f) * (k % 3 == 2 ? 0.6f : 1.0f);
            if (k < 3) drl += y; else drr += y;
        }
        float *in[2] = {&drl, &drr};
        for (int n = 0; n < 2; n++) {
            drn_lp[n][0] = flush(drn_lp[n][0] + (*in[n] - drn_lp[n][0]) * c);
            drn_lp[n][1] = flush(drn_lp[n][1] + (drn_lp[n][0] - drn_lp[n][1]) * c);
            *in[n] = drn_lp[n][1] * 0.26f * drn_g * pump;
        }
    } else
        drl = drr = 0.0f;

    /* the black keys' sounds, into the echo and the plate */
    float fx = dbg_off & 512u ? 0.0f : sfx_render();
    send_d += fx * 0.8f;
    send_r += fx * 1.6f;
    send_r += echo_rv;                                          /* the echo's own reverb: last frame's */

    /* the tape echo: three sixteenths, band-passed round the loop */
    if (echo_d == 0.0f) echo_d = 3.0f * spb;
    echo_d += fm_clampf(3.0f * spb - echo_d, -0.02f, 0.02f);   /* a tempo change bends it, no clicks */
    float dub = 0.0f;                    /* DELAY on any target: the echo becomes a dub echo */
    for (int i = 0; i < NT; i++) dub = fm_maxf(dub, fxg[i][FX_DELAY]);
    echo_wob += 0.23f / SR; if (echo_wob >= 1.0f) echo_wob -= 1.0f;
    float ed = echo_d + dub * 7.0f * fm_sin_turns(echo_wob);          /* the tape wanders a little */
    if (ed > (float)(ECHO_N - 3)) ed = (float)(ECHO_N - 3);
    int d = (int)ed; float fr = ed - (float)d;
    float back = dbg_off & 64u ? 0.0f : ((float)echo_b[(echo_w - d) & (ECHO_N - 1)] * (1.0f - fr)
                + (float)echo_b[(echo_w - d - 1) & (ECHO_N - 1)] * fr) * (1.0f / 16000.0f);
    int abyss = 0;
    for (int i = 0; i < NT; i++) {
        abyss |= fx_mask[i] >> FX_ABYSS & 1u;
    }
    echo_lp += (0.3f - 0.17f * dub) * (back - echo_lp);       /* every repeat darker */
    echo_hp += 0.03f * (echo_lp - echo_hp);
    float fb = deep(depth, 0.2f, 0.6425f, 0.84f);
    fb += dub * (0.8f - fb > 0.0f ? (0.8f - fb) : 0.0f) * 0.7f;
    echo_b[echo_w] = (int16_t)(fm_tanhf(send_d + (echo_lp - echo_hp) * fb * 1.15f) * 16000.0f);
    echo_w = (echo_w + 1) & (ECHO_N - 1);
    float wet = back * deep(depth, 0.08f, 0.73f, 1.4f) * (1.0f + 0.7f * dub);

    /* the plate, dark and long */
    float in = (send_r * 0.35f + wet * 0.3f);
    float g = abyss ? 0.95f : deep(depth, 0.66f, 0.837f, 0.95f), rv = 0.0f;
    float over = fm_maxf(depth - 0.55f, 0.0f);
    in += (l + r) * 1.3f * over * over;
    if (!(dbg_off & 128u)) for (int k = 0; k < 4; k++) {
        float y = cmb[k][ci[k]];
        cmb_lp[k] = flush(cmb_lp[k] + 0.35f * (y - cmb_lp[k]));
        cmb[k][ci[k]] = in + cmb_lp[k] * g;
        if (++ci[k] >= CL[k]) ci[k] = 0;
        rv += y;
    }
    rv *= 0.25f;
    if (!(dbg_off & 128u)) for (int k = 0; k < 2; k++) {
        float y = apb[k][ci[4 + k]], v = rv + y * 0.6f;
        apb[k][ci[4 + k]] = flush(v);
        rv = y - v * 0.6f;
        if (++ci[4 + k] >= CL[4 + k]) ci[4 + k] = 0;
    }
    rv *= (deep(depth, 0.04f, 0.695f, 1.74f) + 0.4f * tail) * pump;

    /* HISS with crackle: comes and goes with PLAY */
    hiss_g += ((playing ? 1.0f : 0.0f) - hiss_g) * 0.00015f;
    float hs = 0.0f;
    if (!(song.mute >> L_HISS & 1u) && !(dbg_off & 512u)) {
        float n = noise(), c = 0.05f + knob(L_HISS, 0) * 0.4f;
        hiss_lp += c * (n - hiss_lp);
        hiss_lp2 += 0.04f * (hiss_lp - hiss_lp2);
        if ((rnd >> 7) % 5000u < 1u + (uint32_t)(knob(L_HISS, 1) * 6.0f)) crack = noise() * knob(L_HISS, 1);
        crack *= 0.9f;
        float sway = 1.0f + knob(L_HISS, 2) * 0.6f * fm_sin_turns(wow_ph);
        hs = ((hiss_lp - hiss_lp2) * 0.08f * sway + crack * 0.12f) * knob(L_HISS, 3) * 1.6f * (pump * 0.6f + 0.4f) * hiss_g;
    }
    vu[L_HISS] = fm_maxf(fm_fabsf(hs) * 8.0f, vu[L_HISS] * 0.99975f);
    float padl, padr;
    padl = padr = 0.0f; if (!(dbg_off & 16u)) pad_process(&padl, &padr);
    vu[L_PAD] = pad_g * (1.0f / PAD_G);
    float chl, chr, c1l, c1r;
    chl = chr = c1l = c1r = 0.0f; if (!(dbg_off & 32u)) { chiff_process(0, &chl, &chr); chiff_process(1, &c1l, &c1r); }
    chl += c1l; chr += c1r;
    snd_bass += 0.5f * (chf[0].lp[0] + chf[0].lp[1]) * (float)edt[0][1] * 0.01f * CHIFF_E + 0.5f * (c1l + c1r) * (float)edt[1][1] * 0.01f * CHIFF_E;       /* the rimshot into the echo: the more washed, the more */
    snd_bass += 0.5f * (padl + padr) * knob(L_PAD, 2) * 2.0f;           /* the bed into the echo: its own amount */

    float side = wet * 0.55f, dubl, dubr;
    float bdel = 0.0f, bder = 0.0f; dubl = dubr = 0.0f;
    if (!(dbg_off & 1024u)) { dub_process(snd_run, snd_orb, snd_sw, spb, pos, (int)(now_step / 8u), &dubl, &dubr);
    bdub_process(snd_bass, spb, &bdel, &bder); }
    /* the echo adds to a mix that is already near the ceiling: the rest gives way a little as it is turned up */
    float cmp = 1.0f - 0.0030f * (float)bec[3];
    float ml = (l + side + rv + hs + fx + spirit + dubl + drl) * cmp + bdel + padl + chl, mr = (r + side * 0.7f + rv + hs + fx + spirit + dubr + drr) * cmp + bder + padr + chr;
    /* DARK: the whole mix under water (two poles) */
    float c = (0.95f - 0.88f * fm_sqrtf(fm_maxf(dark, 0.65f * water))) * (1.0f - tide * (0.45f + 0.5f * murk));
    master_lp[0] += c * (ml - master_lp[0]);
    master_lp[1] += c * (mr - master_lp[1]);
    float c2 = 0.95f - tide * 0.8f;
    dry_lp[0] += c2 * (dl - dry_lp[0]);
    dry_lp[1] += c2 * (dr - dry_lp[1]);
    float mx[2] = {master_lp[0] + dry_lp[0], master_lp[1] + dry_lp[1]};
    float o[2];
    if (dbg_off & 2048u) { o[0] = mx[0] * 0.6f; o[1] = mx[1] * 0.6f; }
    else {
        if (song.night) next_room((float)song.night * 0.01f, mx);
        o[0] = fm_tanhf(mx[0] * 1.6f); o[1] = fm_tanhf(mx[1] * 1.6f);
        if (wear > 0.0f) worn(wear, o);
    }
    *outl = o[0] * intro_gain;
    *outr = o[1] * intro_gain;
}

static void engine_clear(void)
{
    vc.env = vb.env = vk.env = vh.env = 0.0f;
    hs_pos = (float)HAT_N;
    dub_clear();
    pad_g = 0.0f;
    for (int g = 0; g < 2; g++) { chf[g].pos = (float)CHIFF_N; chf[g].lp[0] = chf[g].lp[1] = 0.0f; }
    memset(bl_l1, 0, sizeof bl_l1); memset(bl_l2, 0, sizeof bl_l2); memset(bl_l3, 0, sizeof bl_l3);
    memset(bl_r1, 0, sizeof bl_r1); memset(bl_r2, 0, sizeof bl_r2); memset(bl_r3, 0, sizeof bl_r3);
    memset(bl_xl, 0, sizeof bl_xl); memset(bl_xr, 0, sizeof bl_xr);
    gv.on = 0;
    call_c = ans_c = 0; ans_quiet = 0; prog = 0;
    memset(mem_n, 0, sizeof mem_n); memset(old_n, 0, sizeof old_n);
    for (int i = 0; i < SFX_V; i++) sfx[i].on = 0;
    for (int i = 0; i < ECHO_N; i++) echo_b[i] = 0;
    for (int k = 0; k < 4; k++) for (int i = 0; i < CL[k]; i++) cmb[k][i] = 0.0f;
    for (int k = 0; k < 2; k++) for (int i = 0; i < CL[4 + k]; i++) apb[k][i] = 0.0f;
}
