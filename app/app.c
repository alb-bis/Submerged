/* SPDX-License-Identifier: GPL-3.0-only */
/* Submerged: controls and screen */
#include "engine.h"

#define SONG_MAGIC 0x53425231u           /* "SBR1" */
#define FX_TAP 250u
#define FX_CLEAR NFX
#define FX_ALL NT
enum { PG_HOME, PG_LAYER, PG_SEQ, PG_FX };

static struct {
    uint8_t page, layer, fx_to, rec, bar, redraw;
    int8_t oct;
    uint8_t note[2];                     /* the last chord root and bass note played */
    uint32_t keys, btn, fx_lat[NT], fx_held, fx_before, fx_t[NFX], msg_until, rec_t;
    char msg[24];
} ui;

static const char *const LNAME[NL] = {"CHORDS", "BASS", "KICK", "HATS", "HISS"};
static const char *const PNAME[NL][4] = {{"TONE", "LENGTH", "THICK", "LEVEL"}, {"TONE", "LENGTH", "HARM", "LEVEL"},
    {"PITCH", "LENGTH", "DRIVE", "LEVEL"}, {"TONE", "LENGTH", "SHAKE", "LEVEL"}, {"TONE", "CRACKLE", "SWAY", "LEVEL"}};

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
    }
}

void app_panic(void) { playing = 0; engine_clear(); }

/* ------------------------------------------------------------------- song --- */
static void song_defaults(void)
{
    static const uint8_t P[NL][4] = {{45, 40, 50, 70}, {30, 45, 30, 70}, {30, 45, 35, 75}, {55, 35, 40, 45},
                                     {50, 45, 30, 50}};
    memset(&song, 0, sizeof song);
    song.magic = SONG_MAGIC;
    memcpy(song.p, P, sizeof P);
    for (int l = 0; l < 4; l++) song.bars[l] = 1;
    song.bars[L_CHORDS] = 2; song.bars[L_BASS] = 2;
    song.step[L_CHORDS][6] = 48; song.step[L_CHORDS][22] = 48; song.step[L_CHORDS][27] = 46;
    song.step[L_BASS][2] = 36; song.step[L_BASS][11] = 36; song.step[L_BASS][18] = 34;
    for (int i = 0; i < 16; i += 4) song.step[L_KICK][i] = 1;
    for (int i = 2; i < 16; i += 4) song.step[L_HATS][i] = 1;
    song.dark = 35; song.depth = 55; song.wear = 20; song.bpm = 108; song.drift = 0;
}

static int song_ok(void)
{
    if (song.magic != SONG_MAGIC || song.bpm < 70 || song.bpm > 140) return 0;
    for (int l = 0; l < 4; l++)
        if (song.bars[l] != 1 && song.bars[l] != 2 && song.bars[l] != 4) return 0;
    return 1;
}

void app_init(void)
{
    if (plat_store_load(OBJ_SETTINGS, &song, sizeof song) != (int)sizeof song || !song_ok())
        song_defaults();
    ui.note[0] = 48; ui.note[1] = 36;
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

static void page(int p)
{
    ui.page = (uint8_t)p;
    ui.fx_held = 0;
    fx_send();
}

static void put(int l, uint32_t i, int note) { song.step[l][i] = (uint8_t)(l < 2 ? note : 1); }

/* a key on a layer's page: it sounds now; with REC, while playing, it goes to the nearest step */
static void play_key(int k)
{
    int l = ui.layer, note = 1;
    if (l == L_HISS) return;
    if (l < 2) {
        note = (l == L_CHORDS ? 41 : 29) + k + 12 * ui.oct;      /* F2 and F1 on the first key */
        ui.note[l] = (uint8_t)note;
    }
    hit_req[l] = (int16_t)note;
    if (ui.rec && playing) {
        float spb = SR * 15.0f / (float)song.bpm;
        uint32_t s = step_count - (step_left > spb * 0.5f ? 1u : 0u);
        put(l, s % (16u * song.bars[l]), note);
    }
}

static void turn(uint8_t *v, int d, int step, int lo, int hi)
{
    *v = (uint8_t)clamp((int32_t)*v + d * step, lo, hi);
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
    if (down & 1u << B_HOME) page(PG_HOME);
    if (down & 1u << B_FX) page(ui.page == PG_FX ? PG_HOME : PG_FX);
    if (down & 1u << B_SEQ) {
        if (ui.layer == L_HISS) ui.layer = L_CHORDS;
        page(ui.page == PG_SEQ ? PG_LAYER : PG_SEQ);
    }
    if (down & 1u << B_SAVE)
        app_say(plat_store_save(OBJ_SETTINGS, &song, sizeof song) ? "SAVE FAILED" : "SAVED", "");
    if (down & 1u << B_REC) {
        if (ui.page == PG_SEQ) {
            memset(song.step[ui.layer], 0, NSTEP);
            app_say(LNAME[ui.layer], "CLEARED");
        } else {
            ui.rec = !ui.rec;
            app_say("REC", ui.rec ? "ON" : "OFF");
        }
    }
    if (down & 1u << B_ARP && ui.page != PG_HOME) {
        song.mute ^= (uint8_t)(1u << ui.layer);
        app_say(LNAME[ui.layer], song.mute >> ui.layer & 1u ? "MUTED" : "ON");
    }
    int oct = (down >> B_OCTUP & 1u) - (down >> B_OCTDN & 1u);
    if (oct) {
        if (ui.page == PG_SEQ) {             /* OCT: the loop's length */
            int b = song.bars[ui.layer];
            b = oct > 0 ? (b < 4 ? b * 2 : 4) : (b > 1 ? b / 2 : 1);
            song.bars[ui.layer] = (uint8_t)b;
            if (ui.bar >= b) ui.bar = 0;
        } else {
            ui.oct = (int8_t)clamp(ui.oct + oct, -1, 1);
            app_say("OCTAVE", ui.oct < 0 ? "-1" : ui.oct ? "+1" : "0");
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
        if (d[EN_SELECT]) {                  /* SELECT: the layer; from HOME it opens its page */
            int n = ui.page == PG_SEQ ? 4 : NL;
            if (ui.page == PG_HOME) page(PG_LAYER);
            else ui.layer = (uint8_t)((ui.layer + n + (d[EN_SELECT] > 0 ? 1 : -1)) % n);
            ui.bar = 0;
        }
        if (ui.page == PG_HOME) {
            turn(&song.dark, d[EN_K1], 2, 0, 100);
            turn(&song.depth, d[EN_K2], 2, 0, 100);
            turn(&song.wear, d[EN_K3], 2, 0, 100);
            turn(&song.bpm, d[EN_K4], 1, 70, 140);
            turn(&song.drift, d[EN_ALGO], 5, 0, 100);
            if (d[EN_ALGO]) app_say("DRIFT", "");
        } else {
            for (int k = 0; k < 4; k++)
                turn(&song.p[ui.layer][k], d[EN_K1 + k], 2, 0, 100);
        }
        if (ui.page == PG_SEQ) {
            if (d[EN_PRESET]) ui.bar = (uint8_t)clamp(ui.bar + (d[EN_PRESET] > 0 ? 1 : -1), 0, song.bars[ui.layer] - 1);
            for (int i = 0; i < 16; i++)
                if (kdown >> WK[i] & 1u) {
                    uint32_t at = 16u * ui.bar + (uint32_t)i;
                    if (song.step[ui.layer][at]) song.step[ui.layer][at] = 0;
                    else put(ui.layer, at, ui.layer < 2 ? ui.note[ui.layer] : 1);
                }
        } else {
            for (int k = 0; k < NKEYS; k++)
                if (kdown >> k & 1u) play_key(k);
        }
    }
    ui.keys = keys;
    ui.btn = btn;

    uint32_t lit = btn | (playing ? 1u << B_PLAY : 0u) | (ui.rec ? 1u << B_REC : 0u);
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
    plat_glow(1);
    plat_leds(lit, klit);
}

void app_input_only(void) { input(); }

/* ----------------------------------------------------------------- screen --- */
#define INK RGB(216, 212, 198)
#define SOFT RGB(125, 131, 133)
#define DIM RGB(34, 40, 42)
#define RUST RGB(168, 85, 63)
#define GROUND RGB(10, 13, 15)
static const uint16_t LCOL[NL] = {INK, RGB(79, 138, 139), RUST, RGB(169, 164, 143), RGB(96, 104, 108)};

static int band_o;                       /* the band being drawn: screen y = y + band_o */
static void txt(int x, int y, const felucca_font_t *f, const char *s, uint16_t c) { cv_text(x, y + band_o, f, s, c); }
static void box(int x, int y, int w, int h, uint16_t c) { cv_rect(x, y + band_o, w, h, c); }
static void number(int x, int y, const felucca_font_t *f, int v, uint16_t c)
{
    char t[6];
    int n = 0, i = 5;
    t[i] = 0;
    do t[--i] = (char)('0' + v % 10); while ((v /= 10) && ++n < 4);
    txt(x, y, f, t + i, c);
}

/* a layer's line: its shape moving with its level */
static void wave(int l, int y0, int amp, uint16_t c, float t)
{
    float v = fm_clampf(vu[l], 0.0f, 1.0f), a = (float)amp * (0.15f + 0.85f * v);
    int lines = l == L_CHORDS ? 1 + (int)(knob(L_CHORDS, 2) * 2.99f) : 1;
    for (int k = 0; k < lines; k++) {
        int px = 8, py = y0;
        for (int x = 8; x <= 232; x += 4) {
            float u = (float)(x - 8) / 224.0f, y;
            if (l == L_CHORDS) y = fm_sin_turns(FRAC(u * (3.0f + 0.07f * k) + t * 0.11f + 0.13f * k)) *
                                   (0.6f + 0.4f * fm_sin_turns(FRAC(u * 7.0f + t * 0.23f)));
            else if (l == L_BASS) y = fm_sin_turns(FRAC(u * 2.0f - t * 0.2f));
            else if (l == L_KICK) { float w = FRAC(u * 4.0f); y = w < 0.25f ? fm_sin_turns(w * 4.0f) : 0.0f; }
            else {
                uint32_t h = (uint32_t)(x * 7919 + (int)(t * 12.0f) * 104729);
                h ^= h >> 7; h *= 2654435761u;
                y = (float)(h >> 24) / 128.0f - 1.0f;
                if (l == L_HATS) y = (x / 4) % 7 ? 0.0f : y;
            }
            if (song.wear > 40 && ((x * 31 + l * 17) % 97) < (song.wear - 40) / 3) { px = x; py = y0; continue; }
            int ny = y0 + (int)(y * a);
            cv_line(px, py + band_o, x, ny + band_o, c);
            px = x; py = ny;
        }
    }
}

static void bars4(const char *const n[4], const uint8_t *v, int bpm)
{
    for (int k = 0; k < 4; k++) {
        int x = 6 + 59 * k, val = v[k];
        txt(x, 204, &FONT_XS, n[k], INK);
        number(x, 217, &FONT_XS, val, SOFT);
        box(x, 232, 52, 4, DIM);
        box(x, 232, bpm && k == 3 ? 52 * (val - 70) / 70 : 52 * val / 100, 4, RUST);
    }
}

static void header(const char *name)
{
    txt(8, 4, &FONT_B, plat_ms() < ui.msg_until ? ui.msg : name, INK);
    if (ui.rec) box(186, 9, 8, 8, RGB(230, 70, 60));
    number(204, 6, &FONT_XS, song.bpm, playing ? INK : SOFT);
}

static void draw_fx(void)
{
    static const char *const TO[NT + 1] = {"CHORDS", "BASS", "KICK", "HATS", "ALL"};
    static const char *const KEY[12] = {"F", "F#", "G", "Ab", "A", "Bb", "B", "C", "C#", "D", "Eb", "E"};
    static const char *const NAME[NFX] = {"CHORUS", "FLANGER", "PHASER", "DRIVE", "CRUSH", "REVERB", "DELAY",
        "LOWPASS", "HIPASS", "GATE 8", "ERODE", "PUMP", "TREMOLO", "AUTOPAN", "VIBRATO", "HALFTAPE", "SWEEP",
        "FREEZE", "THROW", "ABYSS", "ROLL 8", "ROLL 16", "REVERSE", "TAPESTP", "GATE 3", "MUTE"};
    static const char *const AM[NAM] = {"CHORUS", "REVERB", "DELAY", "DRIVE"};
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
    bars4(AM, (const uint8_t *)fx_am[ui.fx_to < NT ? ui.fx_to : 0], 0);
}

static void draw_page(void)
{
    float t = (float)plat_ms() * 0.001f;
    if (ui.page == PG_FX) { draw_fx(); return; }
    if (ui.page == PG_HOME) {
        static const char *const H[4] = {"DARK", "DEPTH", "WEAR", "BPM"};
        uint8_t v[4] = {song.dark, song.depth, song.wear, song.bpm};
        header("SUBMERGED");
        for (int l = 0; l < NL; l++) {
            txt(8, 24 + 36 * l, &FONT_XS, LNAME[l], song.mute >> l & 1u ? DIM : SOFT);
            wave(l, 48 + 36 * l, 11, song.mute >> l & 1u ? DIM : LCOL[l], t);
        }
        bars4(H, v, 1);
    } else if (ui.page == PG_LAYER) {
        header(LNAME[ui.layer]);
        if (song.mute >> ui.layer & 1u) txt(8, 28, &FONT_XS, "MUTED  (ARP)", RUST);
        wave(ui.layer, 114, 70, LCOL[ui.layer], t);
        txt(8, 190, &FONT_XS, ui.layer == L_HISS ? "SELECT: LAYER" : "KEYS: PLAY   SEQ: STEPS", SOFT);
        bars4(PNAME[ui.layer], song.p[ui.layer], 0);
    } else {
        int b = song.bars[ui.layer];
        header(LNAME[ui.layer]);
        txt(8, 30, &FONT_XS, "WHITE KEYS: STEPS  REC: CLEAR", SOFT);
        txt(8, 44, &FONT_XS, "OCT: LENGTH  PRESETS: BAR", SOFT);
        for (int i = 0; i < b; i++) box(8 + 56 * i, 62, 52, 6, i == ui.bar ? INK : DIM);
        for (int i = 0; i < 16; i++) {
            int x = 8 + 28 * (i % 8), y = 80 + 52 * (i / 8);
            int here = playing && now_step % (16u * b) == 16u * ui.bar + (uint32_t)i;
            box(x, y, 26, 44, here ? RUST : DIM);
            box(x + 2, y + 2, 22, 40, song.step[ui.layer][16 * ui.bar + i] ? LCOL[ui.layer] : GROUND);
            if (i % 4 == 0) box(x, y + 46, 26, 2, SOFT);
        }
        bars4(PNAME[ui.layer], song.p[ui.layer], 0);
    }
}

static void draw(void)
{
    for (int band = 0; band < 2; band++) {
        cv_begin(240, 120, GROUND);
        band_o = -120 * band;
        draw_page();
        cv_blit(0, 120u * (uint32_t)band);
    }
}

void app_ui_init(void)
{
    lcd_fill(0, 0, 240, 240, GROUND);
    ui.redraw = 1;
}

void app_frame(void)
{
    static uint32_t last;
    input();
    ann_tick(plat_ms());
    if (ui.redraw || plat_ms() - last >= 50u) {
        ui.redraw = 0;
        last = plat_ms();
        draw();
    }
}
