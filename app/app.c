/* SPDX-License-Identifier: GPL-3.0-only */
/* Submerged: controls and screen */
#include "engine.h"
#include "jost.h"
#include "intro.h"

#define INK RGB(216, 212, 198)
#define SOFT RGB(125, 131, 133)
#define DIM RGB(34, 40, 42)
#define RUST RGB(168, 85, 63)
#define GROUND RGB(10, 13, 15)
#define DIM2 RGB(70, 78, 82)
#define SONG_MAGIC 0x53425241u           /* "SBR5" */
#define FX_TAP 250u
#define FX_CLEAR NFX
#define FX_ALL NT
enum { PG_HOME, PG_LAYER, PG_SEQ, PG_FX, PG_TIDE, PG_GLO, PG_ENV, PG_ECHO, PG_REC, PG_EDIT };
static const uint8_t DBG_BIT[8] = {0, 1, 3, 12, 13, 4, 10, 11};                 /* the diagnostic page: each row's bit in dbg_off */
#define DBG_ALL 0x3C1Bu
#define NHELP 4u                             /* pages of the guide, before the CPU's */
enum { REC_OFF, REC_ARM, REC_ON };

_Static_assert(sizeof(song_t) <= 3840, "the save must fit a flash sector");

static struct {
    uint8_t page, layer, fx_to, rec, bar, redraw, sel, cursor, type, zoom;
    uint32_t zoom_until;
    int8_t acc;                         /* SEL + OCT: 1 sharp, -1 flat, 0 natural, for the white keys */
    uint8_t help;                       /* GLO: the page of the guide */
    uint8_t cut_to;                     /* ENV: CHORDS, BASS, KICK, HATS or all */
    uint32_t look_until;                /* SEQ: a bar picked with SELECT stays until then */
    uint32_t cpu_peak, cpu_next, peak_at, dbg_cur;
    uint8_t sel_tap;
    uint8_t epage, edit_to;                      /* ECHO: the page of four, 0 or 1 */
    uint8_t rview;                      /* REC: the bar on show */
    uint32_t rman;                      /* REC: a bar picked with SELECT stays until then */
    uint32_t ghost_until;               /* GHOST just switched on: its name in the middle */
    int8_t oct, held;                   /* held: SEQ's step under a finger, -1: none */
    uint8_t held_old, note[2];         /* did it have a note, was it turned; the last chord and bass note */
    uint32_t keys, btn, fx_lat[NT], fx_held, fx_before, fx_t[NFX], msg_until, rec_t;
    char msg[24];
} ui;

static uint8_t intro;                 /* 1: playing */
static uint32_t page_t0;              /* when the page changed: it comes up out of the dark */
static float page_k = 1.0f;           /* 0..1, how far */
static uint32_t intro_t0;
static const char *const GNAME[6] = {"DARK", "NIGHT", "WEAR", "BPM", "DRIFT", "HISS"};
static const char *const LNAME[NI] = {"CHORDS", "BASS", "KICK", "HATS", "HISS", "PAD"};
static const char *const PNAME[NI][4] = {{"TONE", "LENGTH", "THICK", "LEVEL"}, {"TONE", "LENGTH", "HARM", "LEVEL"},
    {"PITCH", "LENGTH", "DRIVE", "LEVEL"}, {"TONE", "LENGTH", "SHAKE", "LEVEL"}, {"TONE", "CRACKLE", "SWAY", "LEVEL"},
    {"TONE", "SWAY", "ECHO", "LEVEL"}};

void app_say(const char *a, const char *b)
{
    int i = 0;
    for (int k = 0; k < 2; k++) {
        const char *s = k ? b : a;
        if (k && s && *s && i < 22) ui.msg[i++] = ' ';
        while (s && *s && i < 23) ui.msg[i++] = *s++;
    }
    ui.msg[i] = 0;
    ui.msg_until = plat_ms() + 1200u;
    if (ann_on()) ann_say(ui.msg, 0, ANN_NOW);
}

/* ------------------------------------------------------------------ audio --- */
static float hold_l, hold_r, prev_l, prev_r;
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    float g = (float)master_q12 / 4096.0f * 8300000.0f;
    for (uint32_t i = 0; i < n; i += 2) {
        prev_l = hold_l; prev_r = hold_r;
        engine_frame(&hold_l, &hold_r);
        lr[2 * i] = (int32_t)((prev_l + hold_l) * 0.5f * g);
        lr[2 * i + 1] = (int32_t)((prev_r + hold_r) * 0.5f * g);
        lr[2 * i + 2] = (int32_t)(hold_l * g);
        lr[2 * i + 3] = (int32_t)(hold_r * g);
        for (int k = 0; k < 4; k++)                  /* the sampled hats, at the full rate */
            lr[2 * i + k] += (int32_t)(hs_out[k / 2] * g);
    }
}

void app_panic(void) { playing = 0; engine_clear(); }

/* ------------------------------------------------------------------- song --- */
static struct { uint32_t at; uint8_t l, note, type; } recent[6];   /* the last hits, for a REC that starts just after the bar line */
static uint8_t recent_i;
static uint8_t back[4][NLOOP], back_t[NLOOP];      /* before the last take, for SEL + REC */
static uint8_t took;

static const char *const TN[NTYPE] = {"m7", "M7", "m9", "M9", "7", "9", "sus2", "sus4", "add9", "m11", "6", "m", "maj"};

/* the factory scenes, around C. Drums: a bar, and the fourth bar; x a hit, o a soft one. Chords: a bar that asks and
 * one that answers (x). Two chords, two bars each */
typedef struct {
    uint8_t bpm, flags;
    const char *kick, *kick4, *hats, *hats4, *ask, *answer, *bass;
    struct { uint8_t note, type, low; } ch[2];
} preset_t;
enum { m7, M7, m9, M9, C7, C9, SUS2, SUS4, ADD9, M11 };
static const preset_t SCENES[NSCENE] = {    /* by tempo: a step of PRESETS is a BPM, a bar */
    {112, 0,
        "x...x...x...x...", "x...x...x...x...", "o...o...o...o...", "o...o...o...o.o.",
        "............x...", "............x...", "..x.......x.....", {{48, m9, 36}, {48, m9, 36}}},
    {113, 0,
        "x...x...x...x...", "x...x...x...x...", "o...o...o.o.o...", "o...o...o.o.o.o.",
        "............x...", "..........x.....", "..x.......x.....", {{48, m7, 36}, {46, M7, 34}}},
    {114, 0,
        "x...x...x...x...", "x...x...x...x..o", "....o.......o...", "....o.......o.o.",
        "............x...", "........x.......", "x.........x.....", {{53, m9, 29}, {44, M7, 32}}},
    {115, 0,
        "x...x...x...x...", "x...x...x...x.o.", "....o.......o...", "..o.o.......o.o.",
        "........x.......", "............x.x.", "x.........x.....", {{44, M7, 32}, {48, M11, 36}}},
    {116, 0,
        "x...x...x...x...", "x...x...x..ox...", "..o...o...o...o.", "..o...o...o...x.",
        "......x.........", "............x...", "..x.....x.......", {{48, M11, 36}, {43, m7, 31}}},
    {117, 0,
        "x...x...x.o.x...", "x...x...x.o.x.o.", "..x...x...x...x.", "..x...x...x...x.",
        "...x........x...", "......x.........", "......x.......x.", {{51, M7, 39}, {48, m7, 36}}},
    {118, 0,
        "x...x.o.x...x...", "x...x.o.x...x.o.", "..x...o...x...o.", "..x...o...x.o.x.",
        "...x.....x......", "...x........x...", "x.....x.....x...", {{48, m7, 36}, {53, m7, 29}}},
    {119, 0,
        "x...x...x...x...", "x...x...x.o.x..o", "..x...x...x...x.", "..x.o.x...x.o.x.",
        "......x.....x...", "...x.....x......", "..x...x...x.....", {{50, m7, 38}, {46, M7, 34}}},
    {120, 0,
        "x...x.o.x...x.o.", "x...x.o.x...x.oo", "..x...x...x...x.", "..x...x...x..xx.",
        "...x...x.....x..", "...x.....x......", "......x.......x.", {{43, m7, 31}, {48, m9, 36}}},
    {121, 0,
        "x...x.o.x...x...", "x...x.o.x..ox...", "..x...x.o.x...x.", "..x.o.x...x.o.x.",
        "...x...x....x...", ".....x.....x....", "...x.......x....", {{48, M11, 36}, {43, SUS4, 31}}},
    {122, 0,
        "x...x...x...x...", "x...x...x..ox...", "..x...x...x...x.", "..x...x.o.x...x.",
        "...x.....x....x.", "......x..x......", "...x......x.....", {{53, m9, 29}, {48, m7, 36}}},
    {123, 0,
        "x...x...x...x...", "x...x...x..ox.o.", "..x...x...x...x.", "o.x.o.x.o.x.o.x.",
        "......x..x......", "...x.....x..x...", "...x...x..x.....", {{53, M11, 29}, {49, M7, 37}}},
    {124, SC_WATER,
        "x...x...x...x...", "x...x...x...x...", "..x...x...x...x.", "..x...x...x.o.xo",
        "x.......x.......", "x.......x.....x.", "..x...x...x...x.", {{44, M7, 32}, {43, m7, 31}}},
    {125, SC_WATER,
        "x...x...x...x...", "x...x...x...x.o.", "..x...x...x...x.", "..x.o.x...x.o.x.",
        "x...............", "x.......x.......", "..x...x...x...x.", {{48, m7, 36}, {44, M9, 32}}},
    {126, SC_WATER,
        "x...x...x...x..o", "x...x...x..ox.o.", "o.x.o.x.o.x.o.x.", "o.x.o.x.o.x.xxx.",
        "x.....x.....x...", "..x.....x.......", "x.....x...x.....", {{48, M11, 36}, {44, M7, 32}}},
    {127, SC_WATER,
        "x...x...x...x...", "x...x...x..ox...", "o.x.o.x.o.x.o.x.", "o.x.o.x.o.x.o.xx",
        "x.....x.....x...", "x.......x.....x.", "x.....x.....x...", {{48, m7, 36}, {53, M11, 29}}},
    {128, SC_SPARKS,
        "x..ox...x..ox...", "x..ox...x..ox.oo", "..x...x...x...x.", "..x...x...x...xx",
        "...x..x...x.....", "...x..x.....x...", "..x....x..x.....", {{48, m7, 36}, {49, M7, 37}}},
    {129, SC_SPARKS,
        "x..ox...x...x...", "x..ox...x..ox.o.", "..x...x...x...x.", "..x...x...x.o.xo",
        "...x..x...x.....", "...x.....x......", "..x....x..x.....", {{48, M11, 36}, {46, m7, 34}}},
    {130, SC_SPARKS,
        "x......o..x.....", "x......o..x..o..", "..x.....x.....x.", "..x.....x...x.x.",
        "......x......x..", "..x.........x...", "x......x..x.....", {{53, m7, 29}, {43, SUS4, 31}}},
    {131, SC_SPARKS,
        "x......o..x..o..", "x..o...o..x..o.o", "..x.....x.....x.", "..x...x.x...x.x.",
        "......x.......x.", "..x......x......", "x......x..x...x.", {{50, m9, 38}, {48, m7, 36}}},
};

static void factory(int n, scene_t *c)
{
    const preset_t *p = &SCENES[n];
    memset(c, 0, sizeof *c);
    c->bpm = p->bpm; c->flags = p->flags;
    for (int l = 0; l < 4; l++) c->bars[l] = 4;
    for (int i = 0; i < SC_STEPS; i++) {
        int bar = i / 16, q = i % 16;
        const char *d[2] = {bar == 3 ? p->kick4 : p->kick, bar == 3 ? p->hats4 : p->hats};
        for (int l = 0; l < 2; l++)
            if (d[l][q] != '.') c->drum[2 * l + (d[l][q] == 'o')][i / 8] |= (uint8_t)(1u << i % 8);
        if ((bar & 1 ? p->answer : p->ask)[q] == 'x') { c->step[0][i] = p->ch[bar / 2].note; c->stype[i] = p->ch[bar / 2].type; }
        if (p->bass[q] == 'x') c->step[1][i] = p->ch[bar / 2].low;
    }
}

static void bank_build(void)          /* the factory scenes, the saved changes over them */
{
    for (int n = 0; n < NSCENE; n++) factory(n, &bank[n]);
    for (int i = 0; i < NSLOT; i++)
        if (song.edited[i]) bank[song.edited[i] - 1] = song.slot[i];
}

static int bank_pack(void)            /* the changed ones into the save; 0: too many */
{
    int k = 0;
    scene_keep();
    memset(song.edited, 0, sizeof song.edited);
    for (int n = 0; n < NSCENE; n++) {
        scene_t f;
        factory(n, &f);
        if (!memcmp(&f, &bank[n], sizeof f)) continue;
        if (k == NSLOT) return 0;
        song.edited[k] = (uint8_t)(n + 1);
        song.slot[k++] = bank[n];
    }
    return 1;
}

static void scenes_default(void)
{
    bank_build();                     /* song was zeroed: nothing changed yet */
    scene_load(0);
    song.bpm = bpm_to;
}

static void pad_defaults(void) { static const uint8_t P[4] = {40, 40, 50, 100}; memcpy(song.pad, P, sizeof P); }

static void song_defaults(void)
{
    static const uint8_t P[NL][4] = {{45, 40, 50, 70}, {30, 45, 30, 70}, {30, 45, 35, 75}, {55, 35, 40, 45},
                                     {50, 45, 30, 0}};                  /* (HISS starts silent) */
    memset(&song, 0, sizeof song);
    song.magic = SONG_MAGIC;
    memcpy(song.p, P, sizeof P);
    static const uint8_t SH[4] = {66, 1, 1, 80};      /* (0 is MUTE) */
    memcpy(song.shape, SH, sizeof SH);
    scenes_default();
    scene_req = -1;
    song.loop_bars = 2; song.ttime = 2; song.murk = 50; song.tail = 60;
    song.dark = 35; song.night = 50; song.wear = 0; song.drift = 0;
    pad_defaults();
}

static int song_ok(void)
{
    for (int i = 0; i < NSTEP; i++)
        if (song.stype[i] >= NTYPE) return 0;
    if (song.scene >= NSCENE) return 0;
    for (int n = 0; n < NSLOT; n++) {
        const scene_t *c = &song.slot[n];
        if (song.edited[n] > NSCENE) return 0;
        if (!song.edited[n]) continue;
        for (int l = 0; l < 4; l++) if (c->bars[l] != 1 && c->bars[l] != 2 && c->bars[l] != 4) return 0;
        if (c->bpm < 70 || c->bpm > 140) return 0;
        for (int i = 0; i < SC_STEPS; i++) if (c->stype[i] >= NTYPE) return 0;
    }
    if (song.ttime > 4 || (song.loop_bars != 2 && song.loop_bars != 4 && song.loop_bars != 8 && song.loop_bars != 16)) return 0;
    if (song.magic != SONG_MAGIC || song.bpm < 70 || song.bpm > 140) return 0;
    for (int l = 0; l < 4; l++)
        if (song.bars[l] != 1 && song.bars[l] != 2 && song.bars[l] != 4 && song.bars[l] != 8) return 0;
    return 1;
}

void app_init(void)
{
    int got = plat_store_load(OBJ_SETTINGS, &song, sizeof song);
    int old = (int)((__builtin_offsetof(song_t, pad) + 3u) & ~3u);        /* a song saved before PAD: the same, without it */
    int old2 = (int)((__builtin_offsetof(song_t, night) + 3u) & ~3u);     /* before NIGHT: without it */
    if ((got != (int)sizeof song && got != old && got != old2) || !song_ok())
        song_defaults();
    else if (got == old) { pad_defaults(); song.night = 50; }
    else if (got == old2) song.night = 50;
    song.p[L_HISS][3] = 0;              /* HISS: off at power-on, whatever was saved */
    for (int l = 0; l < 4; l++) {       /* a shape of 0 is MUTE now: what was 0 before is the first step */
        if (song.shape[l] == 0) song.shape[l] = 1;
        if (song.mute >> l & 1u) song.shape[l] = 0;
    }
    bpm_to = song.bpm;
    bank_build();
    }

/* ------------------------------------------------------------------ intro --- */
void app_splash(void) { lcd_fill(0, 0, 240, 240, C_BLACK); }   /* no name before the intro: the car comes first */

static void intro_start(void)
{
    /* no music of its own: the first scene starts with the intro, and goes on when it ends */
    intro = 1;
    intro_t0 = plat_ms();
    intro_gain = 0.0f;
    step_count = 0; step_left = 0.0f; playing = 1;
    ui.note[0] = 48; ui.note[1] = 36;
    ui.held = -1;
}

static void intro_end(void)
{
    fx_pool_release();
    intro = 0;
    intro_gain = 1.0f;
    ui.keys = plat_keys(); ui.btn = plat_buttons();    /* the key that skipped does nothing else */
    for (int e = 0; e < NE; e++) plat_enc(e);
    lcd_fill(0, 0, 240, 240, GROUND);
    ui.redraw = 1;
}

static void intro_step(void)
{
    uint32_t ms = plat_ms() - intro_t0;
    if (ms >= INTRO_MS || (ms > 300u && (plat_keys() || plat_buttons()))) { intro_end(); return; }
    float t = (float)ms * 0.001f;
    intro_gain = fm_clampf(t / 0.6f, 0.0f, 1.0f);      /* in, and then it stays: the scene plays on */
    static uint32_t last = 0; uint32_t now = plat_ms();
    if (now - last >= 40u || ms < 40u) { last = now; intro_draw(ms); }      /* 25 fps: the 3D logo is the heaviest thing the firmware does */
}

/* --------------------------------------------------------------------- UI --- */
static void fx_send(void)
{
    for (int i = 0; i < NT; i++)
        fx_mask[i] = ui.fx_lat[i] | (ui.fx_to == i || ui.fx_to == FX_ALL ? ui.fx_held : 0u);
}

static uint32_t fx_shown(void)
{
    if (ui.fx_to < NT) return ui.fx_lat[ui.fx_to] | ui.fx_held;
    uint32_t all = ~0u;
    for (int i = 0; i < NT; i++) all &= ui.fx_lat[i];
    return all | ui.fx_held;
}

static void fx_keys(uint32_t keys)           /* MemCard's: a tap latches, a hold is momentary, the last key clears */
{
    uint32_t down = keys & ~ui.keys, up = ui.keys & ~keys;
    for (int k = 0; k < NFX; k++) {
        uint32_t b = 1u << k;
        if (down & b) {
            ui.fx_before = (ui.fx_before & ~b) | (fx_shown() & b);
            ui.fx_t[k] = plat_ms();
            ui.fx_held |= b;
        }
        if (up & ui.fx_held & b) {
            ui.fx_held &= ~b;
            if (plat_ms() - ui.fx_t[k] < FX_TAP)
                for (int i = 0; i < NT; i++)
                    if (ui.fx_to == i || ui.fx_to == FX_ALL)
                        ui.fx_lat[i] = ui.fx_before & b ? ui.fx_lat[i] & ~b : ui.fx_lat[i] | b;
        }
    }
    if (down >> FX_CLEAR & 1u)
        for (int i = 0; i < NT; i++)
            if (ui.fx_to == i || ui.fx_to == FX_ALL) ui.fx_lat[i] = 0;
    fx_send();
}

/* how long a screen takes to draw, in tenths of a millisecond (the average of 16, and the longest), for the SYSTEM page */
static uint32_t glo_dmax, glo_davg, glo_dsum, glo_dn;
static void tenths(char *t, uint32_t v)
{
    uint32_t w = v / 10u; int k = 0;
    if (w >= 100u) t[k++] = (char)('0' + w / 100u % 10u);
    if (w >= 10u) t[k++] = (char)('0' + w / 10u % 10u);
    t[k++] = (char)('0' + w % 10u); t[k++] = '.'; t[k++] = (char)('0' + v % 10u); t[k] = 0;
}
static void page(int p)
{
    if (p != ui.page) page_t0 = plat_ms();
    ui.page = (uint8_t)p;
    ui.fx_held = 0;
    fx_send();
}

/* ALGORITHM: the chord the keys play; stopped, you hear it at once */
static void chord_turn(int32_t d)
{
    if (!d) return;
    ui.type = (uint8_t)((ui.type + NTYPE + (d > 0 ? 1 : -1)) % NTYPE);
    app_say("CHORD", TN[ui.type]);
    if (!playing) { hit_type = ui.type; hit_req[L_CHORDS] = ui.note[L_CHORDS]; }
}

/* a key on a layer's page: it sounds now; while REC records, it goes to the nearest sixteenth of the take */
static void play_key(int k)
{
    int l = ui.layer, note = 1;
    if (l == L_HISS || l == L_PAD) return;
    if (l < 2) note = (l == L_CHORDS ? 41 : 29) + k + 12 * ui.oct;      /* F2 and F1 on the first key */
    static const uint8_t WHITE[16] = PLAT_WHITE_KEYS;
    for (int i = 0; l < 2 && i < 16; i++)
        if (WHITE[i] == k) note += ui.acc;
    if (l < 2) ui.note[l] = (uint8_t)note;
    if (l == L_CHORDS && ghost && playing) {         /* GHOST listens: this is the call */
        float spb = SR * 15.0f / (float)song.bpm;
        if (!call_c) call_root = (uint8_t)(48 + follow);      /* the key it was played over */
        if (call_c == NCALL) {
            for (int i = 1; i < NCALL; i++) { call_n[i - 1] = call_n[i]; call_t[i - 1] = call_t[i]; call_at[i - 1] = call_at[i]; }
            call_c = NCALL - 1;
        }
        ans_c = 0;                                             /* playing on: the ghost waits */
        call_n[call_c] = (uint8_t)note; call_t[call_c] = ui.type;
        call_at[call_c] = step_count - (step_left > spb * 0.5f ? 1u : 0u);
        call_c++;
    }
    if (l == L_CHORDS) { follow = (int8_t)((note - 48 + 126) % 12 - 6); prog = 0; }   /* from C, the shortest way; the player leads */
    hit_type = ui.type;
    hit_req[l] = (int16_t)note;
    if (playing) {
        uint32_t cur = step_count - (step_left > SR * 15.0f / (float)song.bpm * 0.5f ? 1u : 0u);
        recent[recent_i].at = cur; recent[recent_i].l = (uint8_t)l; recent[recent_i].note = (uint8_t)note; recent[recent_i].type = ui.type;
        recent_i = (uint8_t)((recent_i + 1u) % 6u);
    }
    if (ui.rec == REC_ON && playing) {
        float spb = SR * 15.0f / (float)song.bpm;
        uint32_t at = loop_at(step_count - (step_left > spb * 0.5f ? 1u : 0u));
        song.loop[l][at] = (uint8_t)note;
        if (l == L_CHORDS) song.ltype[at] = ui.type;
    }
}

static int loop_any(void);

/* REC, as MemCard's: one bar counted in, then what you play goes into the loop; again stops. SEL + REC: its length.
 * on the REC page, SEL alone: the last take undone, once more the loop emptied */
static void rec_button(int sel)
{
    if (sel) {
        if (ui.rec) { app_say("STOP FIRST", ""); return; }
        song.loop_bars = (uint8_t)(song.loop_bars >= 16 ? 2 : song.loop_bars * 2);
        static const char *const N[5] = {"", "2 BARS", "4 BARS", "8 BARS", "16 BARS"};
        app_say("LOOP", N[song.loop_bars == 2 ? 1 : song.loop_bars == 4 ? 2 : song.loop_bars == 8 ? 3 : 4]);
        return;
    }
    if (ui.rec) { ui.rec = REC_OFF; rec_armed = 0; count_in = 0; app_say("REC", "OFF"); return; }
    memcpy(back, song.loop, sizeof back); memcpy(back_t, song.ltype, sizeof back_t); took = 1;
    rec_armed = 1;
    if (playing) {                       /* pressed within two sixteenths of the bar line: it starts there, with what was just played */
        float spb = SR * 15.0f / (float)song.bpm;
        uint32_t cur = step_count - (step_left > spb * 0.5f ? 1u : 0u), ph = cur % 16u;
        if (ph < 2u) {
            if (!loop_any()) song.loop_org = (uint8_t)(cur - ph);
            for (int i = 0; i < 6; i++)
                if (recent[i].note && recent[i].at >= cur - ph && recent[i].at <= cur && recent[i].l < 4) {
                    uint32_t at = loop_at(recent[i].at);
                    song.loop[recent[i].l][at] = recent[i].note;
                    if (recent[i].l == L_CHORDS) song.ltype[at] = recent[i].type;
                }
            ui.rec = REC_ON; count_in = 0;
            app_say("REC", "NOW");
            return;
        }
    }
    ui.rec = REC_ARM;
    if (!playing) { step_count = 0; step_left = 0.0f; count_in = 17; playing = 1; }
    else count_in = 17 + (int)(15u - (step_count + 15u) % 16u);
}

static void take_undo(void)
{
    ui.rec = REC_OFF; rec_armed = 0; count_in = 0;
    if (took) { memcpy(song.loop, back, sizeof back); memcpy(song.ltype, back_t, sizeof back_t); took = 0; app_say("TAKE", "UNDONE"); }
    else { memset(song.loop, 0, sizeof song.loop); app_say("LOOP", "CLEARED"); }
}

static int loop_any(void)
{
    for (int l = 0; l < 4; l++)
        for (int i = 0; i < NLOOP; i++)
            if (song.loop[l][i]) return 1;
    return 0;
}

static void turn(uint8_t *v, int d, int step, int lo, int hi)
{
    *v = (uint8_t)clamp((int32_t)*v + d * step, lo, hi);
}

/* a shape knob: at 0 the layer is muted, and any other value plays it again */
static void shape_turn(int l, int32_t d)
{
    int was = song.shape[l];
    turn(&song.shape[l], (int)d, 2, 0, 100);
    if (song.shape[l] == 0) song.mute |= (uint8_t)(1u << l);
    else song.mute &= (uint8_t)~(1u << l);
    if ((was == 0) != (song.shape[l] == 0)) app_say(LNAME[l], song.shape[l] ? "ON" : "MUTED");
}

static void input(void)
{
    static const uint8_t WK[16] = PLAT_WHITE_KEYS;
    uint32_t keys = plat_keys(), btn = plat_buttons(), down = btn & ~ui.btn, kdown = keys & ~ui.keys;
    int d[NE];
    for (int e = 0; e < NE; e++) {
        d[e] = plat_enc(e);
        if (d[e]) ui.redraw = 1;
    }
    if (keys != ui.keys || btn != ui.btn) ui.redraw = 1;

    if (down & 1u << B_PLAY) {
        if (playing) playing = 0;
        else { step_count = 0; step_left = 0.0f; playing = 1; }
    }
    if (down & 1u << B_HOME) {         /* HOME on HOME: GHOST on, off */
        if (ui.page == PG_HOME) { ghost = !ghost; ghost_now = ghost; ui.ghost_until = plat_ms() + 2000u; }
        page(PG_HOME);
        ui.sel = 0;
    }
    /* SEL tapped alone: the layer pages, from any page where SEL does nothing else (on the REC page it is the undo) */
    if (down & 1u << B_SEL) ui.sel_tap = ui.page != PG_LAYER;
    if ((down & ~(1u << B_SEL)) || kdown) ui.sel_tap = 0;
    for (int e = 0; e < NE; e++) if (d[e]) ui.sel_tap = 0;
    if (ui.sel_tap && !(btn >> B_SEL & 1u)) {
        if (ui.page == PG_REC) take_undo();                  /* on the REC page, SEL alone: the take undone */
        else { page(PG_LAYER); ui.bar = 0; ui.held = -1; }
        ui.sel_tap = 0;
    }
    if (down & 1u << B_GLO) {           /* the guide, page by page; the last one is the CPU; then out */
        if (ui.page != PG_GLO) { ui.help = 0; page(PG_GLO); }
        else if (ui.help < NHELP + 1u) ui.help++;
        else page(PG_HOME);
    }
    if (down & 1u << B_LFO) {           /* TIDE: the page; again there: down, or back up */
        if (ui.page != PG_TIDE) page(PG_TIDE);
        else tide_dir = (int8_t)(tide_dir > 0 || (!tide_dir && tide > 0.5f) ? -1 : 1);
    }
    if (down & 1u << B_ENV) page(ui.page == PG_ENV ? PG_HOME : PG_ENV);
    if (down & 1u << B_ARP && !(btn >> B_SEL & 1u)) page(ui.page == PG_ECHO ? PG_HOME : PG_ECHO);
    if (down & 1u << B_EDIT) page(ui.page == PG_EDIT ? PG_HOME : PG_EDIT);
    if (down & 1u << B_FX) page(ui.page == PG_FX ? PG_HOME : PG_FX);
    if (down & 1u << B_SEQ) {
        if (ui.layer == L_HISS || ui.layer == L_PAD) ui.layer = L_CHORDS;
        page(ui.page == PG_SEQ ? PG_LAYER : PG_SEQ);
        ui.bar = 0; ui.held = -1;
    }
    if (down & 1u << B_SAVE)
{
        if (!bank_pack()) app_say("NOT SAVED", "8 SCENES MAX");
        else app_say(plat_store_save(OBJ_SETTINGS, &song, sizeof song) ? "SAVE FAILED" : "SAVED", "");
    }
    if (down & 1u << B_REC) {
        if (ui.page == PG_SEQ) {
            memset(song.step[ui.layer], 0, NSTEP);
            app_say(LNAME[ui.layer], "CLEARED");
        } else if (!(btn >> B_SEL & 1u) && !ui.rec && ui.page != PG_REC) {
            page(PG_REC); ui.rman = 0;                 /* the first press: the page; then it starts, and stops */
        } else
            rec_button(btn >> B_SEL & 1u);
    }
    if (ui.rec == REC_ARM && !count_in) ui.rec = REC_ON;
    if (!playing && ui.rec) { ui.rec = REC_OFF; count_in = 0; }
    int oct = (down >> B_OCTUP & 1u) - (down >> B_OCTDN & 1u);
    if (oct && (btn >> B_SEL & 1u)) {    /* SEL + OCT: the chords a semitone up or down; again: natural */
        ui.acc = (int8_t)(oct > 0 ? (ui.acc > 0 ? 0 : 1) : (ui.acc < 0 ? 0 : -1));
        app_say(ui.acc > 0 ? "SHARP #" : ui.acc < 0 ? "FLAT b" : "NATURAL", "");
    } else if (oct) {
        if (ui.page == PG_SEQ) {             /* OCT: the rhythm's length */
            int b = song.bars[ui.layer];
            int top = SC_STEPS / 16;                      /* a scene holds 4 bars */
            b = oct > 0 ? (b < top ? b * 2 : top) : (b > 1 ? b / 2 : 1);
            song.bars[ui.layer] = (uint8_t)b;
            if (ui.bar >= b) ui.bar = 0;
        } else {
            ui.oct = (int8_t)clamp(ui.oct + oct, -1, 1);
            chord_oct = ui.oct;
            app_say("OCTAVE", ui.oct < 0 ? "-1" : ui.oct ? "+1" : "0");
        }
    }

    if (ui.page == PG_GLO && ui.help == NHELP + 1u) {
        if (d[EN_SELECT]) ui.dbg_cur = (ui.dbg_cur + 9u + (d[EN_SELECT] > 0 ? 1u : 8u)) % 9u;
        if (d[EN_K1]) {
            if (ui.dbg_cur == 8u) dbg_off = (dbg_off & DBG_ALL) == DBG_ALL ? (uint16_t)(dbg_off & ~DBG_ALL) : (uint16_t)(dbg_off | DBG_ALL);
            else dbg_off ^= (uint16_t)(1u << DBG_BIT[ui.dbg_cur]);
            ui.cpu_peak = ui.cpu_next = 0; glo_dmax = 0;
        }
    }
    if (ui.page == PG_FX) {
        fx_keys(keys);
        if (d[EN_SELECT]) {
            ui.fx_to = (uint8_t)((ui.fx_to + NT + 1 + (d[EN_SELECT] > 0 ? 1 : -1)) % (NT + 1));
            fx_send();
        }
        for (int k = 0; k < NAM; k++)
            for (int i = 0; i < NT; i++)
                if (d[EN_K1 + k] && (ui.fx_to == i || ui.fx_to == FX_ALL))
                    fx_am[i][k] = (uint8_t)clamp((int32_t)fx_am[i][k] + 2 * d[EN_K1 + k], 0, 100);
    } else {
        int ds = (d[EN_SELECT] > 0) - (d[EN_SELECT] < 0), dp = (d[EN_PRESET] > 0) - (d[EN_PRESET] < 0);
        if (ui.page == PG_GLO || ui.page == PG_ENV || ui.page == PG_ECHO || ui.page == PG_REC || ui.page == PG_EDIT) dp = 0;
        if (ui.page == PG_GLO) ds = 0;  /* the guide: the knobs rest */
        if (dp && ui.page == PG_HOME) {      /* PRESETS on HOME: the scene */
            int n = clamp((scene_req >= 0 ? scene_req : song.scene) + (dp > 0 ? 1 : -1), 0, NSCENE - 1);   /* no wrap */
            scene_req = (int8_t)(n == song.scene ? -1 : n);
            char num[3] = {(char)('0' + (n + 1) / 10), (char)('0' + (n + 1) % 10), 0};
            app_say("SCENE", n < 9 ? num + 1 : num);
            if (!playing) { scene_go(); song.bpm = bpm_to; }
        } else if (dp) {                     /* elsewhere: the layer */
            int n = ui.page == PG_SEQ ? 4 : ui.page == PG_LAYER ? NI : NL;
            ui.layer = (uint8_t)((ui.layer + n + dp) % n);
            ui.bar = 0; ui.held = -1;
        }
        if (ui.page == PG_GLO) {
        } else if (ui.page == PG_REC) {         /* SELECT: the bar on show */
            if (ds) { ui.rview = (uint8_t)((ui.rview + song.loop_bars + ds) % song.loop_bars); ui.rman = plat_ms() + 4000u; }
        } else if (ui.page == PG_ECHO) {       /* SELECT: what feeds the echo; K1 TIME, K2 FEED, K3 TONE, K4 SEND */
            if (ds) bec_src = (uint8_t)((bec_src + NT + 1 + ds) % (NT + 1));
            if (d[EN_PRESET] || d[EN_ALGO]) ui.epage ^= 1u;                 /* PRESETS or ALGORITHM: the other page */
            for (int k = 0; k < 4; k++) turn(&bec[ui.epage * 4 + k], d[EN_K1 + k], 2, 0, 100);
        } else if (ui.page == PG_EDIT) {       /* K1 CHIFF, K2 HAZE, K3 BLOOM, K4 TUNE */
            if (ds) ui.edit_to ^= 1u;                                       /* SELECT: the chords or the bass */
            for (int k = 0; k < 4; k++) turn(&edt[ui.edit_to][k], d[EN_K1 + k], 2, 0, 100);
        } else if (ui.page == PG_ENV) {        /* SELECT the target; K1 ATTACK, K2 RESO, K3 HI CUT, K4 LO CUT */
            if (ds) ui.cut_to = (uint8_t)((ui.cut_to + NT + 1 + ds) % (NT + 1));
            for (int i = 0; i < NT; i++) {
                if (ui.cut_to != i && ui.cut_to != NT) continue;
                turn((uint8_t *)&cut_att[i], d[EN_K1], 4, 0, 100);
                turn((uint8_t *)&cut_res[i], d[EN_K2], 4, 0, 100);
                if (d[EN_K3]) cut_hi[i] = (uint8_t)clamp(cut_hi[i] + (d[EN_K3] > 0 ? 1 : -1), 0, NHI - 1);
                if (d[EN_K4]) cut_lo[i] = (uint8_t)clamp(cut_lo[i] + (d[EN_K4] > 0 ? 1 : -1), 0, NLO - 1);
            }
        } else if (ui.page == PG_TIDE) {
            if (d[EN_K1]) { tide = fm_clampf(tide + 0.02f * (float)d[EN_K1], 0.0f, 1.0f); tide_dir = 0; }
            turn(&song.ttime, (d[EN_K2] > 0) - (d[EN_K2] < 0), 1, 0, 4);
            turn(&song.murk, d[EN_K3], 2, 0, 100);
            turn(&song.tail, d[EN_K4], 2, 0, 100);
        } else if (ui.page == PG_HOME) {            /* K1-K4: the shapes. SELECT picks a global, ALGORITHM turns it */
            for (int k = 0; k < 4; k++) {
                shape_turn(k, d[EN_K1 + k]);
                if (d[EN_K1 + k]) { ui.zoom = (uint8_t)k; ui.zoom_until = plat_ms() + 1500u; }
            }
            ui.sel = (uint8_t)((ui.sel + 7 + ds) % 7);
            if (ui.sel == 1) turn(&song.dark, d[EN_ALGO], 2, 0, 100);
            if (ui.sel == 2) turn(&song.night, d[EN_ALGO], 2, 0, 100);
            if (ui.sel == 3) turn(&song.wear, d[EN_ALGO], 2, 0, 100);
            if (ui.sel == 4) { turn(&song.bpm, d[EN_ALGO], 1, 70, 140); if (d[EN_ALGO]) bpm_to = song.bpm; }
            if (ui.sel == 5) turn(&song.drift, d[EN_ALGO], 5, 0, 100);
            if (ui.sel == 6) turn(&song.p[L_HISS][3], d[EN_ALGO], 2, 0, 100);
            if (ui.sel == 0) chord_turn(d[EN_ALGO]);        /* nothing selected: the chord */
        } else {
            if (ui.page == PG_LAYER && ds) { ui.layer = (uint8_t)((ui.layer + NI + ds) % NI); }   /* SELECT: the instrument */
            for (int k = 0; k < 4; k++)
                turn(ui.layer == L_PAD ? &song.pad[k] : &song.p[ui.layer][k], d[EN_K1 + k], 2, 0, 100);
            if (!(ui.page == PG_SEQ && ui.held >= 0)) {
                if (ui.layer == L_CHORDS) chord_turn(d[EN_ALGO]);
                else if (ui.layer != L_HISS && ui.layer != L_PAD) shape_turn(ui.layer, d[EN_ALGO]);
            }
        }
        if (ui.page == PG_SEQ) {      /* one page: a white key sets or takes a step; held, ALGORITHM its note, SELECT its type */
            int l = ui.layer;
            /* the page follows the bar being played; a step held, or a bar just picked with SELECT, stays */
            if (playing && ui.held < 0 && plat_ms() >= ui.look_until) ui.bar = (uint8_t)(now_step / 16u % song.bars[l]);
            for (int i = 0; i < 16; i++) {
                uint32_t bit = 1u << WK[i];
                int at = 16 * ui.bar + i;
                if (kdown & bit) {
                    ui.held = (int8_t)i;
                    ui.held_old = song.step[l][at] != 0;
                    if (!ui.held_old) {
                        song.step[l][at] = l == L_CHORDS ? clamp(ui.note[l] - 12 * ui.oct, 24, 72) : l < 2 ? ui.note[l] : 1;
                        if (l == L_CHORDS) song.stype[at] = ui.type;
                    }
                    if (!playing) { hit_type = song.stype[at]; hit_req[l] = (int16_t)(song.step[l][at] + (l == L_CHORDS ? 12 * ui.oct : 0)); }
                }
                if (ui.keys & ~keys & bit && ui.held == i) {
                    if (ui.held_old == 1) song.step[l][at] = 0;     /* a tap on a step takes it away */
                    ui.held = -1;
                }
            }
            if (ui.held >= 0 && l < 2) {
                int at = 16 * ui.bar + ui.held, da = (d[EN_ALGO] > 0) - (d[EN_ALGO] < 0);
                if (da) {
                    song.step[l][at] = (uint8_t)clamp(song.step[l][at] + da, 24, 72);
                    ui.note[l] = (uint8_t)(song.step[l][at] + (l == L_CHORDS ? 12 * ui.oct : 0));
                }
                if (ds && l == L_CHORDS) {
                    song.stype[at] = (uint8_t)((song.stype[at] + NTYPE + ds) % NTYPE);
                    ui.type = song.stype[at];
                }
                if (da || (ds && l == L_CHORDS)) {          /* turned: the release keeps it */
                    ui.held_old = 2;
                    hit_type = song.stype[at]; hit_req[l] = (int16_t)(song.step[l][at] + (l == L_CHORDS ? 12 * ui.oct : 0));
                }
            } else if (ds) {
                ui.bar = (uint8_t)clamp(ui.bar + ds, 0, song.bars[l] - 1);
                ui.look_until = plat_ms() + 4000u;
            }
        } else {
            static const uint8_t BK[NSFX] = PLAT_BLACK_KEYS;
            for (int k = 0; k < NKEYS; k++) {
                if (!(kdown >> k & 1u)) continue;
                int f = 0;
                while (f < NSFX && BK[f] != k) f++;
                if (ui.page == PG_HOME && f < NSFX) sfx_req = (int8_t)f;     /* HOME's black keys: the sounds */
                else play_key(k);
            }
        }
    }
    ui.keys = keys;
    ui.btn = btn;

    uint32_t lit = btn | (playing ? 1u << B_PLAY : 0u) | (ui.rec == REC_ON || (ui.rec == REC_ARM && plat_ms() % (count_in <= 4 ? 140u : 300u) < (count_in <= 4 ? 70u : 150u)) ? 1u << B_REC : 0u);
    uint32_t klit = keys;
    for (int i = 0; i < NT; i++)
        if (ui.fx_lat[i]) lit |= 1u << B_FX;
    if (ui.page == PG_FX) klit = fx_shown() | (fx_shown() ? 1u << FX_CLEAR : 0u);
    if (ui.page == PG_SEQ) {
        lit |= 1u << B_SEQ;
        klit = 0;
        for (int i = 0; i < 16; i++)
            if (song.step[ui.layer][16 * ui.bar + i]) klit |= 1u << WK[i];
    }
    if (ui.page == PG_GLO) lit |= 1u << B_GLO;
    if (ui.page == PG_ENV) lit |= 1u << B_ENV;
    if (ui.page == PG_ECHO) lit |= 1u << B_ARP;
    if (ui.page == PG_EDIT) lit |= 1u << B_EDIT;
    if (ui.page == PG_REC && !ui.rec) lit |= 1u << B_REC;
    plat_glow(1);
    plat_leds(lit, klit);
}

void app_input_only(void) { if (!intro) input(); }

/* ----------------------------------------------------------------- screen --- */
static const uint16_t LCOL[NI] = {INK, RGB(79, 138, 139), RUST, RGB(169, 164, 143), RGB(96, 104, 108), RGB(96, 126, 150)};

static int band_o;                       /* the band being drawn: screen y = y + band_o */
static uint16_t fade(uint16_t c, float k);
static uint16_t fc(uint16_t c) { return page_k < 1.0f ? fade(c, page_k) : c; }
static void txt(int x, int y, const felucca_font_t *f, const char *s, uint16_t c) { cv_text(x, y + band_o, f, s, fc(c)); }
static void box(int x, int y, int w, int h, uint16_t c) { cv_rect(x, y + band_o, w, h, fc(c)); }
static void number(int x, int y, const felucca_font_t *f, int v, uint16_t c)
{
    char t[6];
    int n = 0, i = 5;
    t[i] = 0;
    do t[--i] = (char)('0' + v % 10); while ((v /= 10) && ++n < 4);
    txt(x, y, f, t + i, c);
}

static uint16_t fade(uint16_t c, float k)      /* towards the ground: DARK and the shadow */
{
    int r = c >> 11, g = c >> 5 & 63, b = c & 31, R = GROUND >> 11, G = GROUND >> 5 & 63, B = GROUND & 31;
    r = R + (int)((float)(r - R) * k); g = G + (int)((float)(g - G) * k); b = B + (int)((float)(b - B) * k);
    return (uint16_t)(r << 11 | g << 5 | b);
}
#include "pics.h"

/* one point of a layer's line, -1..1: SHAPE and its knobs, and for the drums the steps as written */
static float line_at(int l, int k, float u, int x, float t)
{
    float y;
    if (l == L_CHORDS || l == L_BASS) {
        float f = l == L_CHORDS ? 3.0f + 0.07f * k : 2.0f;
        float p = FRAC(u * f + (l == L_CHORDS ? t * 0.11f + 0.13f * k : 1.0f - FRAC(t * 0.2f)));
        y = morph(p, shape(l));
        if (l == L_BASS) y = (y + fm_sin_turns(FRAC(p * 2.0f)) * knob(l, 2) * 0.5f) / (1.0f + knob(l, 2) * 0.3f);
        y += fm_sin_turns(FRAC(u * 31.0f + t * 0.4f)) * knob(l, 0) * 0.1f;           /* TONE: rougher */
        y *= l == L_CHORDS ? 0.75f + 0.25f * fm_sin_turns(FRAC(u * 1.6f + t * 0.23f)) : 0.85f;
    } else if (l == L_KICK || l == L_HATS) {
        float at = u * 16.0f;
        int i = (int)at;
        if (i > 15) i = 15;
        int bar = playing ? (int)(now_step / 16u % song.bars[l]) : 0;
        if (!song.step[l][16 * bar + i]) return 0.0f;
        float w = (at - (float)i) / (l == L_KICK ? 1.2f + knob(l, 1) * 2.0f - knob(l, 0) : 0.4f + knob(l, 1));
        if (w >= 1.0f) return 0.0f;
        if (l == L_KICK)
            y = fm_clampf(morph(w, shape(l)) * (1.0f + knob(l, 2) * 2.0f), -1.0f, 1.0f);
        else {
            float noisy = (float)((uint32_t)(x * 7919 + (int)(t * 12.0f) * 104729) * 2654435761u >> 24) / 128.0f - 1.0f;
            float metal = (x / 2) & 1 ? 1.0f : -1.0f;
            y = (noisy + (metal - noisy) * shape(l)) * (1.0f - w);
        }
    } else if (l == L_PAD) {                       /* slow, soft: it is not a thing to look at */
        y = 0.5f * fm_sin_turns(FRAC(u * 1.7f + t * 0.06f)) + 0.3f * fm_sin_turns(FRAC(u * 2.9f - t * 0.045f + 0.3f));
    } else {
        uint32_t h = (uint32_t)(x * 7919 + (int)(t * 12.0f) * 104729);
        h ^= h >> 7; h *= 2654435761u;
        y = ((float)(h >> 24) / 128.0f - 1.0f) * (0.4f + 0.6f * knob(l, 0));
    }
    return y;
}

/* a layer's line: its height is the layer's level; DARK dims it, the ghost leaves a shadow behind */
static void wave(int l, int y0, int amp, uint16_t c, float t)
{
    float v = fm_clampf(vu[l], 0.0f, 1.0f), a = (float)amp * (0.7f + 0.3f * v) * (1.0f - 0.45f * tide);
    float dark = (float)song.dark * 0.01f, depth = 0.55f;
    int lines = l == L_CHORDS ? 1 + (int)(knob(L_CHORDS, 2) * 2.99f) : 1;
    for (int k = lines - (depth > 0.15f ? 0 : 1); k >= 0; k--) {
        int ghost = k == lines, px = 8, py = y0;
        uint16_t col = fade(c, (1.0f - 0.55f * dark) * (1.0f - 0.5f * tide) * (ghost ? 0.15f + 0.3f * depth : 1.0f));
        float late = ghost ? 0.012f + 0.03f * depth : 0.0f;
        for (int x = 8; x <= 232; x += 2) {
            float u = fm_clampf((float)(x - 8) / 224.0f - late, 0.0f, 0.999f);
            float y = line_at(l, ghost ? 0 : k, u, x, t);
            int ny = y0 + (int)(y * a);
            int hole = song.wear > 40 && ((x / 2 * 31 + l * 17) % 97) < (song.wear - 40) / 3;
            if (x > 8 && !hole) cv_line(px, py + band_o, x, ny + band_o, fc(col));
            px = x; py = ny;
        }
    }
}

static void bars4(const char *const n[], const uint8_t *v)
{
    for (int k = 0; k < 4; k++) {
        int x = 6 + 59 * k, val = v[k];
        txt(x, 204, &FONT_XS, n[k], INK);
        number(x, 217, &FONT_XS, val, SOFT);
        box(x, 232, 52, 4, DIM);
        box(x, 232, 52 * val / 100, 4, RUST);
    }
}

/* MemCard's shape, in the layers' colours: full the bass's, two steps the hats', one the kick's; ink on USB power;
 * empty: not read */
static void battery(int lv)
{
    int usb = lv == 4, n = usb ? 3 : lv < 0 ? 0 : lv > 3 ? 3 : lv;
    uint16_t c = usb ? INK : LCOL[n == 3 ? L_BASS : n == 2 ? L_HATS : L_KICK];
    int x = 205, y = 9;
    box(x, y, 27, 8, SOFT);
    box(x + 1, y + 1, 25, 6, GROUND);
    for (int i = 0; i < n; i++) box(x + 2 + 8 * i, y + 2, 7, 4, c);        /* three cells of the same size */
}

/* the bar's four beats: four dashes, each fills as its beat goes by; the first is the downbeat */
static void draw_beats(void)
{
    int arm = ui.rec == REC_ARM;
    float spb = SR * 15.0f / (float)song.bpm, f = 0.0f;               /* f: how far in the bar, in beats, 0..4 */
    if (arm) f = 4.0f - (float)count_in * 0.25f;
    else if (playing) f = ((float)(now_step % 16u) + 1.0f - fm_clampf(step_left / spb, 0.0f, 1.0f)) * 0.25f;
    uint16_t on = arm || ui.rec == REC_ON ? RGB(230, 70, 60) : INK;
    for (int b = 0; b < 4; b++) {
        int x = 134 + b * 15, w = (int)(13.0f * fm_clampf(f - (float)b, 0.0f, 1.0f));
        box(x, 10, 13, 3, DIM);
        if (w) box(x, 10, w, 3, b == 0 && on == INK ? RUST : on);
    }
}

static void header(const char *name)
{
    const char *h = plat_ms() < ui.msg_until ? ui.msg : name;
    char cnt[12];
    if (ui.rec == REC_ARM && count_in > 0) {        /* how many beats until REC records */
        int n = (count_in + 3) / 4;
        cnt[0] = 'R'; cnt[1] = 'E'; cnt[2] = 'C'; cnt[3] = ' '; cnt[4] = 'I'; cnt[5] = 'N'; cnt[6] = ' ';
        cnt[7] = (char)(n >= 10 ? '0' + n / 10 : '0' + n); cnt[8] = n >= 10 ? (char)('0' + n % 10) : 0; cnt[9] = 0;
        h = cnt;
    }
    for (int x = 8; *h; h++) {                /* letters apart */
        char ch[2] = {*h, 0};
        txt(x, 4, &FONT_B, ch, INK);
        x += text_w(&FONT_B, ch) + 1;
    }
    draw_beats();                        /* (REC shows in them: red) */
    if (follow && !ui.rec) {             /* how far the sequence has moved; REC has the place */
        txt(112, 6, &FONT_XS, follow > 0 ? "+" : "-", RUST);
        number(118, 6, &FONT_XS, follow > 0 ? follow : -follow, RUST);
    }
    battery(plat_battery());
}

static void draw_loopbar(void)       /* MemCard's: a dash a bar; the one playing fills, the last one blinks */
{
    int n = song.loop_bars, armed = ui.rec == REC_ARM;
    if (!(ui.rec || loop_any())) return;
    uint32_t pos = playing ? loop_at(now_step) : 0;
    int bar = (int)(pos / 16), gap = 2, w = (232 - (n - 1) * gap) / n;
    float spb = SR * 15.0f / (float)song.bpm;
    int in = (int)(((float)(pos % 16) + 1.0f - fm_clampf(step_left / spb, 0.0f, 1.0f)) * 16.0f);
    uint16_t on = ui.rec == REC_ON ? RGB(255, 70, 70) : armed ? RGB(255, 170, 60) : INK;
    int last = playing && bar == n - 1;
    for (int b = 0; b < n; b++) {
        int x = 4 + b * (w + gap), fill = armed || !playing ? 0 : b < bar ? w : b == bar ? w * in / 256 : 0;
        box(x, 20, w, 3, DIM);
        if (fill) box(x, 20, fill, 3, last && b == bar && (in >> 6 & 1) ? RGB(255, 255, 255) : on);
    }
}

static void draw_fx(void)
{
    static const char *const TO[NT + 1] = {"CHORDS", "BASS", "KICK", "HATS", "ALL"};
    static const char *const KEY[12] = {"F", "F#", "G", "Ab", "A", "Bb", "B", "C", "C#", "D", "Eb", "E"};
    static const char *const NAME[NFX] = {"CHORUS", "FLANGER", "DRONE", "DRIVE", "CRUSH", "REVERB", "DELAY",
        "LOWPASS", "HIPASS", "GATE 8", "ERODE", "DUCK", "TREMOLO", "AUTOPAN", "VIBRATO", "HALFTAPE", "SWEEP",
        "BREATHE", "THROW", "ABYSS", "ROLL 8", "ROLL 16", "REVERSE", "TAPESTP", "GATE 3", "MUTE"};
    static const char *const AM[NAM] = {"RUNAWAY", "RISE", "ORBIT", "SWELL"};
    uint16_t col = ui.fx_to < NT ? LCOL[ui.fx_to] : INK;
    uint32_t on = fx_shown();
    for (int i = 0; i <= NT; i++) {
        int x = 2 + 48 * i;
        if (i == ui.fx_to) box(x, 2, 45, 20, col);
        else box(x, 20, 45, 2, DIM);
        txt(x + (45 - text_w(&FONT_XS, TO[i])) / 2, 6, &FONT_XS, TO[i], i == ui.fx_to ? C_BLACK : SOFT);
    }
    for (int i = 0; i < NKEYS; i++) {
        int x = 2 + 80 * (i / 9), y = 26 + 18 * (i % 9), lit = i < NFX && (on >> i & 1u);
        const char *name = i < NFX ? NAME[i] : "CLEAR";
        box(x, y, 77, 16, lit ? col : DIM);
        txt(x + 2, y + 2, &FONT_XS, KEY[i % 12], lit ? C_BLACK : SOFT);
        txt(x + 75 - text_w(&FONT_XS, name), y + 2, &FONT_XS, name, lit ? C_BLACK : i < NFX ? INK : RUST);
    }
    bars4(AM, (const uint8_t *)fx_am[ui.fx_to < NT ? ui.fx_to : 0]);
}

/* ENV: the four values of each target, all in sight */
static void draw_env(void)
{
    static const char *const TO[NT + 1] = {"CHORDS", "BASS", "KICK", "HATS", "ALL"};
    static const char *const COL[4] = {"ATTACK", "RESO", "HI CUT", "LO CUT"};
    static const char *const KN[4] = {"K1", "K2", "K3", "K4"};
    for (int i = 0; i <= NT; i++) {
        int x = 2 + 48 * i;
        if (i == ui.cut_to) box(x, 2, 45, 20, i < NT ? LCOL[i] : INK);
        else box(x, 20, 45, 2, DIM);
        txt(x + (45 - text_w(&FONT_XS, TO[i])) / 2, 6, &FONT_XS, TO[i], i == ui.cut_to ? C_BLACK : SOFT);
    }
    int tg = ui.cut_to < NT ? ui.cut_to : 0;
    float t = (float)plat_ms() * 0.001f, ea = (float)(plat_ms() % 1600u) * 0.001f;
    int hi = cut_hi[tg], lo = cut_lo[tg];
    qframe(26, COL);
    qpic(26, 0, PC_ATT, (float)cut_att[tg] * 0.01f, t, ea, LCOL[tg]);
    qpic(26, 1, PC_RESO, (float)cut_res[tg] * 0.01f, t, ea, LCOL[tg]);
    qpic(26, 2, PC_HI, hi ? 0.9f - 0.75f * (float)(hi - 1) / (float)(NHI - 2) : 1.0f, t, ea, LCOL[tg]);
    qpic(26, 3, PC_LO, lo ? 0.05f + 0.7f * (float)(lo - 1) / (float)(NLO - 2) : 0.0f, t, ea, LCOL[tg]);
    for (int k = 0; k < 4; k++) {            /* the values: HI CUT and LO CUT in Hz */
        int x = 6 + 59 * k, v = k == 0 ? cut_att[tg] : k == 1 ? cut_res[tg] : k == 2 ? hi : lo;
        int n = k < 2 ? 100 : (k == 2 ? NHI : NLO) - 1;
        txt(x, 204, &FONT_XS, COL[k], INK);
        if (k < 2) number(x, 217, &FONT_XS, v, SOFT);
        else if (v) number(x, 217, &FONT_XS, k == 2 ? HI_HZ[v] : LO_HZ[v], SOFT);
        else txt(x, 217, &FONT_XS, "OFF", SOFT);
        box(x, 232, 52, 4, DIM);
        box(x, 232, 52 * v / n, 4, RUST);
    }
    txt(8, 190, &FONT_XS, "SELECT: WHICH", SOFT);
    txt(232 - text_w(&FONT_XS, "ENV OR HOME: EXIT"), 190, &FONT_XS, "ENV OR HOME: EXIT", SOFT);
}

static uint32_t echo_hit[2];            /* when the source last played: the rings start there */

/* ECHO (ARP): one dub echo for what you pick, with its four values */
static void draw_echo(void)
{
    static const char *const TO[NT + 1] = {"CHORDS", "BASS", "KICK", "HATS", "ALL"};
    static const char *const EN[2][4] = {{"TIME", "FEED", "TONE", "SEND"}, {"CROSS", "WOBBLE", "VOICE", "REVERB"}};
    for (int i = 0; i <= NT; i++) {
        int x = 2 + 48 * i;
        if (i == bec_src) box(x, 2, 45, 20, i < NT ? LCOL[i] : INK);
        else box(x, 20, 45, 2, DIM);
        txt(x + (45 - text_w(&FONT_XS, TO[i])) / 2, 6, &FONT_XS, TO[i], i == bec_src ? C_BLACK : SOFT);
    }
    uint16_t base = bec_src < NT ? LCOL[bec_src] : INK;
    float t = (float)plat_ms() * 0.001f, ea = (float)(plat_ms() % 1600u) * 0.001f;
    qframe(26, EN[ui.epage]);
    if (!ui.epage) {
        qpic(26, 0, PC_ETIME, (float)(bec[0] * 4 / 101) / 3.0f, t, ea, base);
        qpic(26, 1, PC_FEED, (float)bec[1] * 0.01f, t, ea, base);
        qpic(26, 2, PC_ETONE, (float)bec[2] * 0.01f, t, ea, base);
        qpic(26, 3, PC_SEND, (float)bec[3] * 0.01f, t, ea, base);
    } else {
        qpic(26, 0, PC_CROSS, (float)bec[4] * 0.01f, t, ea, base);
        qpic(26, 1, PC_WOB, (float)bec[5] * 0.01f, t, ea, base);
        qpic(26, 2, PC_VOICE, (float)bec[6] * 0.01f, t, ea, base);
        qpic(26, 3, PC_REV, (float)bec[7] * 0.01f, t, ea, base);
    }
    bars4(EN[ui.epage], bec + ui.epage * 4);
    txt(8, 188, &FONT_XS, "ARP OR HOME: EXIT", SOFT);
    txt(232 - text_w(&FONT_XS, ui.epage ? "PRESETS: 2/2" : "PRESETS: 1/2"), 188, &FONT_XS, ui.epage ? "PRESETS: 2/2" : "PRESETS: 1/2", INK);
}

/* REC: one bar at a time, four beats of four. The lanes are what already plays; the red one below is the take.
 * SELECT turns the bars over; it follows the playing one on its own */
static uint32_t rec_org(void)
{
    if (loop_any() || ui.rec == REC_ON) return song.loop_org;
    if (ui.rec == REC_ARM) return (now_step + (uint32_t)count_in) & 255u;
    return 0;
}

static int put_num(char *o, int v)
{
    int n = 0;
    if (v >= 10) o[n++] = (char)('0' + v / 10);
    o[n++] = (char)('0' + v % 10);
    return n;
}

static void draw_rec(void)
{
    static const uint16_t RED = RGB(255, 70, 70);
    const int gx = 56, cw = 11;
    int n = song.loop_bars, arm = ui.rec == REC_ARM;
    uint32_t org = rec_org(), pos = playing && !arm ? (now_step + 256u - org) % (16u * (uint32_t)n) : 0;
    int pbar = (int)(pos / 16), vb = ui.rview % n;
    if (arm) vb = 0;
    else if (playing && plat_ms() >= ui.rman) vb = pbar;
    ui.rview = (uint8_t)vb;
    float spb = SR * 15.0f / (float)song.bpm;
    float fpos = (float)(pos % 16) + 1.0f - fm_clampf(step_left / spb, 0.0f, 1.0f);
    int here = playing && !arm && pbar == vb;

    header("REC");
    char t[20]; int k = 0;
    t[k++] = 'B'; t[k++] = 'A'; t[k++] = 'R'; t[k++] = ' ';
    k += put_num(t + k, vb + 1); t[k++] = '/'; k += put_num(t + k, n); t[k] = 0;
    txt(8, 28, &FONT_XS, t, INK);
    const char *st = arm ? "COUNT-IN" : ui.rec ? "RECORDING" : playing ? "PLAYING" : "READY";
    txt(232 - text_w(&FONT_XS, st), 28, &FONT_XS, st, ui.rec ? RED : SOFT);
    int w = (224 - (n - 1) * 2) / n;                       /* the bars, as dashes; the one on show is taller */
    for (int b = 0; b < n; b++) {
        int x = 8 + b * (w + 2), y = b == vb ? 38 : 39, h = b == vb ? 5 : 3;
        box(x, y, w, h, b == vb ? SOFT : DIM);
        if (playing && !arm && b == pbar) box(x, y, w, h, ui.rec ? RED : INK);
    }
    for (int b = 0; b < 4; b++) {                          /* the beats */
        char c[2] = {(char)('1' + b), 0};
        txt(gx + b * 44 + 3, 48, &FONT_XS, c, here && (int)fpos / 4 == b ? INK : SOFT);
    }
    for (int l = 0; l < 4; l++) {
        int y = 60 + l * 18;
        txt(8, y + 4, &FONT_XS, LNAME[l], LCOL[l]);
        for (int b = 0; b < 4; b++) box(gx + b * 44, y, 44, 16, b & 1 ? RGB(12, 36, 35) : RGB(20, 48, 47));
        for (int q = 0; q < 16; q++) {
            int x = gx + q * cw;
            if (q & 3) box(x, y + 13, 1, 3, RGB(40, 80, 80));
            if (song.step[l][(uint32_t)(vb * 16 + q + (int)org) % (16u * song.bars[l])])
                box(x + 1, y + 3, cw - 2, 8, fade(LCOL[l], 0.62f));
        }
        for (int b = 0; b < 5; b++) box(gx + b * 44 - (b == 4), y, 1, 16, RGB(96, 132, 132));
    }
    txt(8, 148, &FONT_XS, "TAKE", RED);
    int ty = 138;
    box(gx, ty, 176, 32, RGB(40, 12, 12));
    for (int b = 0; b < 4; b++) box(gx + b * 44 + (b & 1 ? 0 : 0), ty, 1, 32, RGB(120, 40, 40));
    box(gx + 175, ty, 1, 32, RGB(120, 40, 40));
    for (int l = 0; l < 4; l++)
        for (int q = 0; q < 16; q++)
            if (song.loop[l][vb * 16 + q]) box(gx + q * cw + 1, ty + 2 + l * 7, cw - 2, 5, RED);
    if (here) box(gx + (int)(fpos * (float)cw), 58, 2, 114, RED);
    txt(8, 180, &FONT_XS, "LENGTH", SOFT);
    k = 0; k += put_num(t, n); t[k++] = ' '; t[k++] = 'B'; t[k++] = 'A'; t[k++] = 'R'; t[k++] = 'S'; t[k] = 0;
    txt(56, 180, &FONT_XS, t, INK);
    txt(110, 180, &FONT_XS, "SEL+REC", SOFT);
    box(8, 198, 224, 1, DIM);
    txt(8, 204, &FONT_XS, "SELECT: BAR", SOFT);
    txt(232 - text_w(&FONT_XS, "SEL: UNDO"), 204, &FONT_XS, "SEL: UNDO", SOFT);
    txt(8, 216, &FONT_XS, ui.rec ? "REC: STOP" : "REC: START", INK);
    txt(232 - text_w(&FONT_XS, "HOME: EXIT"), 216, &FONT_XS, "HOME: EXIT", SOFT);
}

/* GLO: a short guide, one page at a time, and last the figures of the machine */
static void draw_glo(void)
{
    static const char *const HELP[NHELP][6][2] = {
        {{"HOME", "LAYERS; AGAIN: GHOST"}, {"PLAY", "START, STOP"}, {"PRESETS", "SCENE (IN HOME)"}, {"K1-K4", "SHAPE; 0 MUTES"},
         {"SELECT", "PICK A VALUE"}, {"ALGO", "SET IT, OR CHORD"}},
        {{"WHITE", "CHORDS"}, {"BLACK", "HOME: SOUNDS"}, {"SEL+OCT+", "SHARP #"}, {"SEL+OCT-", "FLAT b"},
         {"OCT -+", "CHORD OCTAVE"}, {"ARP, EDIT", "ECHO; CHORD LOOK"}},
        {{"SEL", "PAGES"}, {"SEQ", "STEPS"}, {"STEP+ALGO", "ITS NOTE"}, {"STEP+SEL", "CHORD TYPE"},
         {"SEQ+OCT", "1, 2, 4 BARS"}, {"SAVE", "KEEP IT ALL"}},
        {{"REC", "PAGE; START; STOP"}, {"SEL+REC", "LOOP BARS"}, {"REC: SEL", "UNDO, CLEAR"}, {"LFO", "TIDE"},
         {"FX", "EFFECTS"}, {"ENV", "ATTACK, CUTS"}},
    };
    static const char *const TITLE[NHELP + 2] = {"BASICS", "THE KEYS", "PATTERNS", "MORE", "SYSTEM", "DIAGNOSTIC"};
    static const char *const L[6] = {"CPU NOW %", "CPU PEAK %", "DROPOUTS", "VERSION", "DRAW MS", "DRAW MAX MS"};
    uint32_t pg = ui.help;
    char n[4] = {(char)('1' + pg), '/', (char)('2' + NHELP), 0};
    header(TITLE[pg]);
    txt(232 - text_w(&FONT_XS, n), 24, &FONT_XS, n, SOFT);
    box(8, 40, 224, 1, DIM);
    if (pg == NHELP + 1u) {                                  /* diagnostic: switch blocks off to see what each costs */
        static const char *const BN[9] = {"CHORDS", "BASS", "FX", "CUT", "BLOOM", "PAD", "DUBS", "FINAL", "ALL"};
        for (int i = 0; i < 9; i++) {
            int x = i < 5 ? 14 : 134, y = 48 + 24 * (i % 5), off = i == 8 ? (dbg_off & DBG_ALL) == DBG_ALL : dbg_off >> DBG_BIT[i] & 1;
            txt(x, y, &FONT_B, BN[i], i == ui.dbg_cur ? INK : SOFT);
            txt(x + 62, y, &FONT_B, off ? "OFF" : "ON", off ? INK : SOFT);
            if (i == ui.dbg_cur) box(x - 8, y + 8, 5, 5, INK);
        }
        box(8, 176, 224, 1, DIM);                                 /* the load, to read while switching */
        txt(8, 184, &FONT_B, "CPU %", SOFT); number(86, 184, &FONT_B, (int)plat_cpu_pct(), INK);
        txt(124, 184, &FONT_B, "PEAK %", SOFT); number(206, 184, &FONT_B, (int)ui.cpu_peak, INK);
        box(8, 214, 224, 1, DIM);
        txt(8, 220, &FONT_XS, "SEL: BLOCK, K1: ON/OFF", SOFT);
        txt(232 - text_w(&FONT_XS, "GLO: CLOSE"), 220, &FONT_XS, "GLO: CLOSE", INK);
        return;
    }
    for (int i = 0; i < 6; i++) {
        int y = 50 + 27 * i;
        if (pg < NHELP) {
            box(8, y - 2, 78, 18, DIM);
            txt(47 - text_w(&FONT_XS, HELP[pg][i][0]) / 2, y, &FONT_XS, HELP[pg][i][0], INK);
            txt(94, y, &FONT_XS, HELP[pg][i][1], INK);
        } else {
            txt(8, y, &FONT_B, L[i], SOFT);
            if (i < 3) number(190, y, &FONT_B, (int)(i == 0 ? plat_cpu_pct() : i == 1 ? ui.cpu_peak : plat_xruns()), INK);
            else if (i == 3) txt(190, y, &FONT_B, APP_VERSION, INK);
            else { char t[8]; tenths(t, i == 4 ? glo_davg : glo_dmax); txt(190, y, &FONT_B, t, INK); }
        }
    }
    box(8, 214, 224, 1, DIM);
    txt(8, 220, &FONT_XS, "HOME: EXIT", SOFT);
    const char *nx = pg < NHELP + 1u ? "GLO: NEXT" : "GLO: CLOSE";
    txt(232 - text_w(&FONT_XS, nx), 220, &FONT_XS, nx, INK);
}

/* EDIT: four small pictures, one a knob. They start on each chord hit; with none playing they run by themselves */
static uint32_t ed_hit;
static void draw_edit(void)
{
    static const char *const EN[4] = {"CHIFF", "HAZE", "BLOOM", "TUNE"};
    uint32_t now = plat_ms();
    float ea = now - ed_hit < 2500u ? (float)(now - ed_hit) * 0.001f : (float)(now % 1600u) * 0.001f;
    float t = (float)now * 0.001f;
    const uint8_t *ev = edt[ui.edit_to];
    float fch = (float)ev[0] * 0.01f, fhz = (float)ev[1] * 0.01f, fbl = (float)ev[2] * 0.01f, tu = ((float)ev[3] - 50.0f) * 0.02f;
    uint16_t tc = LCOL[ui.edit_to ? L_BASS : L_CHORDS];
    for (int i = 0; i < 2; i++) {          /* SELECT: the chords or the bass */
        int x = 2 + 48 * i;
        if (i == ui.edit_to) box(x, 2, 45, 18, LCOL[i ? L_BASS : L_CHORDS]);
        else box(x, 18, 45, 2, DIM);
        txt(x + (45 - text_w(&FONT_XS, i ? "BASS" : "CHORDS")) / 2, 5, &FONT_XS, i ? "BASS" : "CHORDS", i == ui.edit_to ? C_BLACK : SOFT);
    }
    for (int q = 0; q < 4; q++) {
        int x = q & 1 ? 124 : 8, y = q & 2 ? 108 : 22;
        box(x, y, 108, 1, DIM); box(x, y + 77, 108, 1, DIM); box(x, y, 1, 78, DIM); box(x + 107, y, 1, 78, DIM);
        txt(x + 5, y + 5, &FONT_XS, EN[q], SOFT);
    }
    {   /* CHIFF: the chord's stem, and a little burst of dots off its attack */
        int cx = 62, cy = 70;
        int h = (int)(34.0f * fm_expf(-ea * 2.0f));
        box(cx - 1, cy + 14 - h, 2, h, tc);
        int nd = (int)(fch * 14.0f);
        float life = 1.0f - ea / 0.9f;
        for (int i = 0; i < nd && life > 0.0f; i++) {
            float a = (float)i * 2.399f, rr = 0.45f + 0.55f * FRAC((float)i * 0.618f);
            float rad = (3.0f + ea * 90.0f) * rr * (0.4f + 0.6f * fch);
            int dx = cx + (int)(rad * fm_sin_turns(FRAC(a * 0.1592f + 0.25f))), dy = cy - 20 + (int)(rad * 0.8f * fm_sin_turns(FRAC(a * 0.1592f)));
            box(dx, dy, 2, 2, fade(INK, life * (0.35f + 0.65f * fch)));
        }
    }
    {   /* HAZE: the repeats as rings, the washier the longer and softer they run */
        int cx = 178, cy = 64;
        int nr = 1 + (int)(fhz * 5.0f);
        for (int n = 0; n < nr; n++) {
            float age = (ea - 0.2f * (float)n) / 1.1f;
            if (age < 0.0f || age > 1.0f) continue;
            float k = (1.0f - 0.45f * (1.0f - fhz)) ;
            for (int m = 0; m < n; m++) k *= 0.55f + 0.35f * fhz;
            pic_ring(cx + (n & 1 ? 6 : -6) * (n ? 1 : 0), cy, 4.0f + age * 30.0f, fade(INK, k * (1.0f - age) * (0.35f + 0.65f * fhz)));
        }
        box(cx - 2, cy - 2, 4, 4, INK);
    }
    {   /* BLOOM: one dot that opens into two, apart as far as the knob says */
        int cx = 62, cy = 150;
        float d = fbl * 30.0f * (1.0f - fm_expf(-ea * 2.5f));
        pic_ring(cx - (int)d, cy, 10.0f, tc);
        pic_ring(cx + (int)d, cy, 10.0f, INK);
        box(cx - 1, cy - 1, 3, 3, SOFT);
    }
    {   /* TUNE: the chords' wave against a steady one: flat, level or sharp */
        int cx = 178, cy = 150;
        int py = 0, qy = 0;
        for (int i = 0; i <= 50; i++) {
            float u = (float)i / 50.0f;
            int x = cx - 46 + i * 2;
            int y1 = cy - 8 + (int)(10.0f * fm_sin_turns(FRAC(u * 2.0f + t * 0.25f)));
            int y2 = cy + 14 + (int)(10.0f * fm_sin_turns(FRAC(u * 2.0f * (1.0f + 0.2f * tu) + t * 0.25f)));
            if (i) { cv_line(x - 2, py + band_o, x, y1 + band_o, fc(DIM2)); cv_line(x - 2, qy + band_o, x, y2 + band_o, fc(tc)); }
            py = y1; qy = y2;
        }
        char b[6]; int n = 0, cents = (int)ev[3] - 50;
        b[n++] = cents < 0 ? '-' : '+';
        n += put_num(b + n, cents < 0 ? -cents : cents);
        b[n++] = 'C'; b[n] = 0;
        txt(124 + 103 - text_w(&FONT_XS, b), 108 + 5, &FONT_XS, b, cents ? INK : SOFT);
    }
    bars4(EN, ev);
    txt(8, 190, &FONT_XS, "EDIT OR HOME: EXIT", SOFT);
    txt(232 - text_w(&FONT_XS, "SELECT: VOICE"), 190, &FONT_XS, "SELECT: VOICE", INK);
}

static void draw_page(void)
{
    float t = (float)plat_ms() * 0.001f;
    if (ui.page == PG_FX) { draw_fx(); return; }
    if (ui.page == PG_GLO) { draw_glo(); return; }
    if (ui.page == PG_ENV) { draw_env(); return; }
    if (ui.page == PG_ECHO) { draw_echo(); return; }
    if (ui.page == PG_REC) { draw_rec(); return; }
    if (ui.page == PG_EDIT) { draw_edit(); return; }
    if (ui.page == PG_HOME) {
        uint8_t g[6] = {song.dark, song.night, song.wear, song.bpm, song.drift, song.p[L_HISS][3]};
        header("SUBMERGED");
        if (tide > 0.005f || tide_dir) {
            txt(70, 23, &FONT_XS, "TIDE", INK);
            box(100, 29, 44, 4, DIM);
            box(100, 29, (int)(44.0f * tide), 4, RGB(79, 138, 139));
        }
        for (int l = 0; l < NL; l++) {
            int mute = song.mute >> l & 1u;
            txt(8, 22 + 33 * l, &FONT_XS, LNAME[l], mute ? DIM : SOFT);
            if (mute) {                                  /* off: a dashed flat line, and its word */
                for (int x = 8; x < 232; x += 7) box(x, 44 + 33 * l, 3, 1, RGB(96, 132, 132));
                txt(232 - text_w(&FONT_XS, "MUTE"), 22 + 33 * l, &FONT_XS, "MUTE", RUST);
            } else
                wave(l, 44 + 33 * l, 11, LCOL[l], t);
        }
        if (ui.acc) txt(231, 22, &FONT_XS, ui.acc > 0 ? "#" : "b", RUST);   /* the white keys are shifted */
        txt(72, 22, &FONT_XS, "SCENE", SOFT);
        number(113, 22, &FONT_XS, song.scene + 1, INK);
        if (scene_req >= 0 && plat_ms() % 300u < 200u) {      /* the one coming in */
            txt(128, 22, &FONT_XS, ">", RUST);
            number(136, 22, &FONT_XS, scene_req + 1, RUST);
        }
        char names[6][8];                    /* each box as wide as its words need, the rest shared out */
        int tw[6], used = 0;
        for (int i = 0; i < 6; i++) {
            for (int c = 0; (names[i][c] = GNAME[i][c]); c++) {}     /* (no libc strings on the device) */
            if (i == 3) {                    /* BPM with its value */
                char *q = names[i] + 3;
                *q++ = ' ';
                if (song.bpm >= 100) *q++ = (char)('0' + song.bpm / 100);
                *q++ = (char)('0' + song.bpm / 10 % 10); *q++ = (char)('0' + song.bpm % 10); *q = 0;
            }
            used += tw[i] = text_w(&FONT_XS, names[i]);
        }
        int air = 236 - 5 * 3 - used, x = 2;          /* 3: between two boxes */
        if (air < 0) air = 0;
        for (int i = 0; i < 6; i++, x += tw[i - 1] + 3) {
            int on = ui.sel == i + 1, w = tw[i] + air / 6 + (i < air % 6);
            const char *name = names[i];
            int tx = x + (w - tw[i]) / 2;
            tw[i] = w;                                 /* (from here on: the box) */
            if (!on) {                      /* the others: a thin line under the name, as long as the value */
                box(x, 202, w, 1, DIM);
                box(x, 202, w * (i == 3 ? g[i] - 70 : g[i]) / (i == 3 ? 70 : 100), 1, SOFT);
                txt(tx, 188, &FONT_XS, name, i == 3 && song.bpm != bpm_to ? RUST : SOFT);
                continue;
            }
            /* the one selected fills from the left as far as its value; a letter turns dark once it is under */
            int fill = w * (i == 3 ? g[i] - 70 : g[i]) / (i == 3 ? 70 : 100);
            box(x, 188, w, 1, INK); box(x, 201, w, 1, INK); box(x, 188, 1, 14, INK); box(x + w - 1, 188, 1, 14, INK);
            box(x, 188, fill, 14, INK);
            for (const char *p = name; *p; p++) {
                char ch[2] = {*p, 0};
                int cw = text_w(&FONT_XS, ch);
                txt(tx, 188, &FONT_XS, ch, tx + cw / 2 < x + fill ? C_BLACK : INK);
                tx += cw;
            }
        }
        if (ui.sel) {                        /* the value of the one selected, by the title's right */
            txt(150, 22, &FONT_XS, GNAME[ui.sel - 1], INK);
            number(204, 22, &FONT_XS, g[ui.sel - 1], INK);
        } else {
            txt(150, 22, &FONT_XS, "CHORD", SOFT);
            txt(204, 22, &FONT_XS, TN[ui.type], INK);
        }
        bars4(LNAME, song.shape);
        if (plat_ms() < ui.zoom_until) {     /* a SHAPE just turned: its wave, large */
            int l = ui.zoom;
            box(0, 22, 240, 164, GROUND);
            txt(8, 26, &FONT_B, LNAME[l], LCOL[l]);
            txt(160, 27, &FONT_XS, l == L_HATS ? "DIRT" : "SHAPE", SOFT);
            number(208, 27, &FONT_XS, song.shape[l], INK);
            for (int x = 8, py = 0; x <= 232; x += 2) {   /* two plain cycles of the shape itself */
                float u = (float)(x - 8) / 224.0f, y = l == L_HATS ? line_at(l, 0, u, x, t) : morph(FRAC(u * 2.0f), shape(l));
                int ny = 114 - (int)(y * 56.0f);
                if (x > 8) { cv_line(x - 2, py + band_o, x, ny + band_o, fc(LCOL[l])); cv_line(x - 2, py + 1 + band_o, x, ny + 1 + band_o, fc(LCOL[l])); }
                py = ny;
            }
        }
    } else if (ui.page == PG_LAYER) {
        header(LNAME[ui.layer]);
        static const uint8_t PIC[NI][4] = {
            {PC_WAVE, PC_LEN, PC_THICK, PC_LEVEL}, {PC_LP, PC_LEN, PC_HARM, PC_LEVEL}, {PC_PITCH, PC_LEN, PC_DRIVE, PC_LEVEL},
            {PC_LP, PC_LEN, PC_SHAKE, PC_LEVEL}, {PC_LP, PC_CRK, PC_SWAY, PC_LEVEL}, {PC_LP, PC_SWAY, PC_SEND, PC_LEVEL}};
        const uint8_t *pv = ui.layer == L_PAD ? song.pad : song.p[ui.layer];
        float ea = (float)(plat_ms() % 1600u) * 0.001f;
        qframe(26, PNAME[ui.layer]);
        for (int k = 0; k < 4; k++) qpic(26, k, PIC[ui.layer][k], (float)pv[k] * 0.01f, t, ea, LCOL[ui.layer]);
        txt(8, 190, &FONT_XS, ui.layer >= L_HISS ? "SELECT: LAYER" : "SEL: LAYER  SEQ: STEPS", SOFT);
        if (song.mute >> ui.layer & 1u) txt(232 - text_w(&FONT_XS, "MUTED"), 190, &FONT_XS, "MUTED", RUST);
        else if (ui.layer == L_CHORDS) { txt(232 - text_w(&FONT_XS, TN[ui.type]), 190, &FONT_XS, TN[ui.type], INK); txt(232 - text_w(&FONT_XS, TN[ui.type]) - text_w(&FONT_XS, "CHORD") - 4, 190, &FONT_XS, "CHORD", SOFT); }
        else if (ui.layer < L_HISS) { const char *sh = ui.layer == L_HATS ? "DIRT" : "SHAPE"; number(220, 190, &FONT_XS, song.shape[ui.layer], INK); txt(216 - text_w(&FONT_XS, sh), 190, &FONT_XS, sh, SOFT); }
        bars4(PNAME[ui.layer], pv);
    } else if (ui.page == PG_TIDE) {
        static const char *const TT[5] = {"1 BAR", "2 BARS", "4 BARS", "8 BARS", "16 BARS"};
        static const char *const K[4] = {"TIDE", "TIME", "MURK", "TAIL"};
        uint8_t v[4] = {(uint8_t)(tide * 100.0f + 0.5f), (uint8_t)(song.ttime * 25), song.murk, song.tail};
        header("TIDE");
        float ea = (float)(plat_ms() % 1600u) * 0.001f;
        qframe(26, K);
        qpic(26, 0, PC_TIDE, tide, t, ea, RGB(120, 190, 190));
        qpic(26, 1, PC_TIME, (float)song.ttime * 0.25f, t, ea, INK);
        qpic(26, 2, PC_MURK, (float)song.murk * 0.01f, t, ea, INK);
        qpic(26, 3, PC_TAIL, (float)song.tail * 0.01f, t, ea, RUST);
        txt(8, 190, &FONT_XS, tide_dir > 0 ? "SINKING" : tide_dir < 0 ? "RISING" : "LFO: SINK / RISE", SOFT);
        txt(232 - text_w(&FONT_XS, TT[song.ttime]), 190, &FONT_XS, TT[song.ttime], INK);
        bars4(K, v);
        box(65, 217, 52, 14, GROUND);        /* TIME reads in bars */
        txt(65, 217, &FONT_XS, TT[song.ttime], SOFT);
    } else {
        static const char *const NN[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
        int l = ui.layer, b = song.bars[l];
        header(LNAME[l]);
        txt(8, 28, &FONT_XS, "WHITE KEYS: STEPS   OCT: LENGTH", SOFT);
        txt(8, 42, &FONT_XS, l < 2 ? "HOLD A STEP + ALGORITHM: NOTE" : "SELECT: BAR", SOFT);
        txt(8, 56, &FONT_XS, l == L_CHORDS ? "HOLD A STEP + SELECT: TYPE" : l == L_BASS ? "SELECT: BAR" : "REC: CLEAR", SOFT);
        for (int i = 0; i < b; i++) box(8 + 224 * i / b, 74, 224 / b - 2, 5, i == ui.bar ? INK : DIM);
        for (int i = 0; i < 16; i++) {
            int x = 8 + 28 * (i % 8), y = 86 + 54 * (i / 8), at = 16 * ui.bar + i, n = song.step[l][at];
            int here = playing && now_step % (16u * b) == (uint32_t)at;
            box(x, y, 26, 46, here ? RUST : ui.held == i ? INK : DIM);
            box(x + 2, y + 2, 22, 42, n ? LCOL[l] : GROUND);
            if (n && l < 2) {
                const char *nm = NN[n % 12];
                txt(x + 13 - text_w(&FONT_B, nm) / 2, y + 6, &FONT_B, nm, C_BLACK);
                if (l == L_CHORDS) txt(x + 13 - text_w(&FONT_XS, TN[song.stype[at]]) / 2, y + 26, &FONT_XS, TN[song.stype[at]], C_BLACK);
                else number(x + 9, y + 26, &FONT_XS, n / 12 - 1, C_BLACK);
            }
            if (i % 4 == 0) box(x, y + 48, 26, 2, SOFT);
        }
        bars4(PNAME[l], song.p[l]);
    }
}

static void draw(void)
{
    uint32_t since = plat_ms() - page_t0;
    page_k = since >= 220u ? 1.0f : (float)since / 220.0f;
    for (int band = 0; band < 2; band++) {
        cv_begin(240, 120, GROUND);
        band_o = -120 * band;
        draw_page();
        if (plat_ms() < ui.ghost_until && ui.page == PG_HOME) {
            const char *gm = ghost ? "GHOST ON" : "GHOST OFF";
            int w = text_w(&JOST_B, gm);
            box(120 - w / 2 - 14, 100, w + 28, 36, GROUND);
            box(120 - w / 2 - 14, 100, w + 28, 1, DIM); box(120 - w / 2 - 14, 135, w + 28, 1, DIM);
            txt(120 - w / 2, 106, &JOST_B, gm, INK);
        }
        if (ui.page != PG_FX && ui.page != PG_GLO && ui.page != PG_ENV && ui.page != PG_ECHO && ui.page != PG_REC && ui.page != PG_EDIT) draw_loopbar();
        cv_blit(0, 120u * (uint32_t)band);
    }
}

void app_ui_init(void)
{
    intro_start();
}

void app_frame(void)
{
    static uint32_t last;
    if (intro) { intro_step(); return; }
    input();
    ann_tick(plat_ms());
    /* CPU peak: the worst reading of the last two to four seconds */
    uint32_t cpu = plat_cpu_pct(), now = plat_ms();
    if (cpu > ui.cpu_next) ui.cpu_next = cpu;
    if (cpu > ui.cpu_peak) ui.cpu_peak = cpu;
    if (now - ui.peak_at >= 2000u) { ui.peak_at = now; ui.cpu_peak = ui.cpu_next; ui.cpu_next = 0; }
    {   /* the echo page: the source's hits start the rings */
        static float pv;
        float v = bec_src < NT ? vu[bec_src] : fm_maxf(fm_maxf(vu[0], vu[1]), fm_maxf(vu[2], vu[3]));
        if (v > pv + 0.05f && now - echo_hit[1] > 200u) { echo_hit[0] = echo_hit[1]; echo_hit[1] = now; }
        pv = v;
        static float pe;
        float e = vu[ui.edit_to];
        if (e > pe + 0.05f && now - ed_hit > 200u) ed_hit = now;       /* the EDIT page: a chord starts its pictures */
        pe = e;
    }
    if (page_k < 1.0f) ui.redraw = 1;
    if (ui.redraw || plat_ms() - last >= 50u) {
        ui.redraw = 0;
        last = plat_ms();
        uint32_t t0 = plat_ticks24(); draw();
        uint32_t us10 = (plat_ticks24() - t0) / (PLAT_TICKS_PER_US * 100u);
        if (us10 > glo_dmax) glo_dmax = us10;
        glo_dsum += us10; if (++glo_dn >= 16u) { glo_davg = glo_dsum / glo_dn; glo_dsum = glo_dn = 0; }
    }
}
