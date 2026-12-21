/* SPDX-License-Identifier: GPL-3.0-only */
/* Submerged's intro, seven seconds: a car goes down to the sea by night. 120x120 doubled, few polygons, snapped
 * vertices, dithered. The street lamps are the only white light. The sound is the synth's own. Any key skips it. */
#ifndef IW
#define IW 80
#endif
#define W IW
#define BH (W / 2)                       /* rows drawn at a time */
#define IK (120.0f / (float)W)           /* a pixel's size in the old 120 scale */
#define IZ (240 / W)                     /* output pixels to a scene pixel */
#define SP 17.0f
#define INTRO_MS 5000u                   /* the road scene is gone: the name, the wheel and the credits, from the title's own moment (4.45 s of the old timeline) to its end (7 s) */
typedef struct { float x, y, z; } v3;
static v3 sub(v3 a, v3 b) { return (v3){a.x - b.x, a.y - b.y, a.z - b.z}; }
static v3 add(v3 a, v3 b) { return (v3){a.x + b.x, a.y + b.y, a.z + b.z}; }
static v3 mul(v3 a, float k) { return (v3){a.x * k, a.y * k, a.z * k}; }
static float dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static v3 cross(v3 a, v3 b) { return (v3){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static v3 norm(v3 a) { return mul(a, 1.0f / (fm_sqrtf(dot(a, a)) + 1e-9f)); }
#define clampf fm_clampf
#define sinf fm_sinf
#define expf fm_expf
#define exp fm_expf
#define sqrtf fm_sqrtf
#define fabsf fm_fabsf
#define fminf fm_minf
#define fmaxf fm_maxf
static float ffloor(float x) { float i = (float)(int)x; return i > x ? i - 1.0f : i; }
static float fwrap(float x, float m) { return x - ffloor(x / m) * m; }
#define floorf ffloor
#define fmodf fwrap
static float ease(float x) { x = clampf(x, 0, 1); return x * x * (3 - 2 * x); }

static uint8_t (*const ipx)[W][3] = (uint8_t (*)[W][3])fxu.raw;                  /* the dub effects' buffers: see fx.h */
static float (*const izb)[W] = (float (*)[W])(fxu.raw + BH * W * 3);
static int by0;                          /* the band's first row */
static v3 cam, cr, cu, cf;
static float foc, travel;

static void set_px(int x, int y, const float c[3])
{
    for (int k = 0; k < 3; k++) ipx[y - by0][x][k] = (uint8_t)(clampf(c[k], 0, 1) * 255.0f);
}
static void add_px(int x, int y, int k, float v)
{
    int n = ipx[y - by0][x][k] + (int)(v * 255.0f);
    ipx[y - by0][x][k] = (uint8_t)(n > 255 ? 255 : n);
}
static v3 bend(v3 p)
{
    float z = p.z > 0 ? p.z : 0;
    p.x -= 0.0095f * z * z / (1 + z / 60.0f);
    p.y -= p.z < 0 ? 0.095f * p.z : 11.0f * (1 - expf(-(0.095f * z + 0.0011f * z * z) / 11.0f));
    return p;
}
/* light reaching point p with normal n: only the street lamps, and a breath of sky */
static void light(v3 p, v3 n, float out[3], float gloss)
{
    float s = 0, spec = 0;
    float base = floorf((p.z + travel) / SP);
    v3 view = norm(sub(cam, p));
    for (int i = -1; i <= 2; i++) {
        v3 L = bend((v3){3.6f, 6.5f, (base + (float)i) * SP - travel});
        v3 d = sub(L, p);
        float r2 = dot(d, d), r = sqrtf(r2);
        v3 l = mul(d, 1.0f / r);
        float cone = clampf(l.y, 0, 1);
        cone *= cone * cone;
        float nd = clampf(dot(n, l), 0, 1);
        s += nd * cone * 80.0f / (8.0f + r2);
        if (gloss > 0) {
            v3 h = norm(add(l, view));
            float a = clampf(dot(n, h), 0, 1);
            a *= a; a *= a; a *= a; a *= a;
            spec += a * gloss * 34.0f / (20.0f + r2);
        }
    }
    out[0] = 0.006f + s * 0.92f + spec;
    out[1] = 0.009f + s * 0.95f + spec;
    out[2] = 0.022f + s * 1.00f + spec * 1.1f;
}

typedef struct { float x, y, iz; v3 p; } sv_t;
static int proj(v3 p, sv_t *o)
{
    v3 d = sub(p, cam);
    float z = dot(d, cf);
    o->x = floorf(W / 2 + dot(d, cr) * foc / z); o->y = floorf(W / 2 - dot(d, cu) * foc / z);
    o->iz = 1.0f / z; o->p = p;
    return 1;
}

/* kind: 0 lit, 1 glowing (its own colour) */
static void raster(sv_t a, sv_t b, sv_t c, v3 n, const float col[3], int kind, float gloss)
{
    float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (fabsf(area) < 0.5f) return;
    int x0 = (int)clampf(fminf(a.x, fminf(b.x, c.x)), 0, W - 1), x1 = (int)clampf(fmaxf(a.x, fmaxf(b.x, c.x)), 0, W - 1);
    int y0 = (int)clampf(fminf(a.y, fminf(b.y, c.y)), by0, by0 + BH), y1 = (int)clampf(fmaxf(a.y, fmaxf(b.y, c.y)), -1, by0 + BH - 1);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float fx = x + 0.5f, fy = y + 0.5f;
            float w0 = ((b.x - fx) * (c.y - fy) - (b.y - fy) * (c.x - fx)) / area;
            float w1 = ((c.x - fx) * (a.y - fy) - (c.y - fy) * (a.x - fx)) / area;
            float w2 = 1 - w0 - w1;
            if (w0 < -0.001f || w1 < -0.001f || w2 < -0.001f) continue;
            float iz = w0 * a.iz + w1 * b.iz + w2 * c.iz;
            if (iz <= izb[y - by0][x]) continue;
            izb[y - by0][x] = iz;
            v3 p = mul(add(add(mul(a.p, w0 * a.iz), mul(b.p, w1 * b.iz)), mul(c.p, w2 * c.iz)), 1.0f / iz);
            float l[3] = {1, 1, 1};
            if (!kind) light(p, n, l, gloss);
            float fog = exp(-1.0f / iz / 75.0f);
            float o[3];
            for (int k = 0; k < 3; k++) o[k] = col[k] * l[k] * fog + (k == 2 ? 0.02f : 0.008f) * (1 - fog);
            set_px(x, y, o);
        }
}

static void tri(v3 a, v3 b, v3 c, const float col[3], int kind, float gloss)
{
    v3 in[3] = {bend(a), bend(b), bend(c)}, out[4];
    a = in[0]; b = in[1]; c = in[2];
    v3 n = norm(cross(sub(b, a), sub(c, a)));
    if (dot(n, sub(cam, a)) < 0) n = mul(n, -1);
    int m = 0;
    for (int i = 0; i < 3; i++) {
        v3 p = in[i], q = in[(i + 1) % 3];
        float dp = dot(sub(p, cam), cf) - 0.3f, dq = dot(sub(q, cam), cf) - 0.3f;
        if (dp >= 0) out[m++] = p;
        if ((dp >= 0) != (dq >= 0)) out[m++] = add(p, mul(sub(q, p), dp / (dp - dq)));
    }
    sv_t s[4];
    for (int i = 0; i < m; i++) proj(out[i], &s[i]);
    for (int i = 2; i < m; i++) raster(s[0], s[i - 1], s[i], n, col, kind, gloss);
}
static void quad(v3 a, v3 b, v3 c, v3 d, const float col[3], int kind, float gloss)
{ tri(a, b, c, col, kind, gloss); tri(a, c, d, col, kind, gloss); }

/* a side profile {z, y} pushed across from -hw to hw; the top may be narrower */
static void extrude(const float (*pf)[2], int n, float hw, float htop, float ymid, const float col[3], float gloss)
{
    v3 L[12], R[12];
    for (int i = 0; i < n; i++) {
        float w = pf[i][1] > ymid ? htop : hw;
        L[i] = (v3){-w, pf[i][1], pf[i][0]}; R[i] = (v3){w, pf[i][1], pf[i][0]};
    }
    for (int i = 0; i < n; i++) { int j = (i + 1) % n; quad(L[i], L[j], R[j], R[i], col, 0, gloss); }
    for (int i = 2; i < n; i++) { tri(L[0], L[i - 1], L[i], col, 0, gloss); tri(R[0], R[i - 1], R[i], col, 0, gloss); }
}

static void wheel(float x, float z, float side)
{
    static const float tyre[3] = {0.05f, 0.05f, 0.06f}, hub[3] = {0.35f, 0.36f, 0.4f};
    for (int i = 0; i < 9; i++) {
        float a = i * 6.2832f / 9 + travel / 0.34f, b = (i + 1) * 6.2832f / 9 + travel / 0.34f;
        v3 p = {x, 0.34f + 0.34f * sinf(a), z + 0.34f * sinf(a + 1.5708f)}, q = {x, 0.34f + 0.34f * sinf(b), z + 0.34f * sinf(b + 1.5708f)};
        v3 p2 = p, q2 = q; p2.x = q2.x = x - side * 0.24f;
        quad(p, q, q2, p2, tyre, 0, 0);
        tri((v3){x, 0.34f, z}, p, q, tyre, 0, 0);
        tri((v3){x + side * 0.01f, 0.34f, z}, (v3){x + side * 0.01f, 0.34f + 0.2f * sinf(a), z + 0.2f * sinf(a + 1.5708f)},
            (v3){x + side * 0.01f, 0.34f + 0.2f * sinf(b), z + 0.2f * sinf(b + 1.5708f)}, hub, i % 3 == 0, 0);
    }
}

static void car(void)
{
    static const float paint[3] = {0.30f, 0.33f, 0.38f}, glass[3] = {0.04f, 0.06f, 0.09f}, red[3] = {0.55f, 0.02f, 0.02f},
                       dark[3] = {0.07f, 0.07f, 0.08f};
    static const float body[8][2] = {{-2.15f, 0.38f}, {2.1f, 0.38f}, {2.25f, 0.55f}, {2.15f, 0.74f}, {0.95f, 0.92f},
                                     {-1.75f, 0.98f}, {-2.2f, 0.9f}, {-2.25f, 0.55f}};
    static const float cabin[4][2] = {{-1.55f, 0.97f}, {0.95f, 0.91f}, {0.15f, 1.43f}, {-0.95f, 1.45f}};
    extrude(body, 8, 0.90f, 0.86f, 0.8f, paint, 1.0f);
    extrude(cabin, 4, 0.82f, 0.66f, 1.2f, paint, 1.0f);
    for (int s = -1; s <= 1; s += 2) {             /* side windows */
        float a = s * 0.825f, b = s * 0.685f;
        quad((v3){a, 1.02f, -1.3f}, (v3){a, 0.99f, 0.72f}, (v3){b, 1.36f, 0.14f}, (v3){b, 1.37f, -0.9f}, glass, 0, 2.0f);
    }
    quad((v3){-0.74f, 1.02f, -1.53f}, (v3){0.74f, 1.02f, -1.53f}, (v3){0.6f, 1.40f, -1.06f}, (v3){-0.6f, 1.40f, -1.06f}, glass, 0, 2.0f);
    quad((v3){-0.74f, 0.98f, 0.92f}, (v3){0.74f, 0.98f, 0.92f}, (v3){0.6f, 1.41f, 0.24f}, (v3){-0.6f, 1.41f, 0.24f}, glass, 0, 2.0f);
    for (int s = -1; s <= 1; s += 2)               /* tail lights, faint */
        quad((v3){s * 0.45f, 0.72f, -2.262f}, (v3){s * 0.82f, 0.72f, -2.262f}, (v3){s * 0.82f, 0.82f, -2.252f}, (v3){s * 0.45f, 0.82f, -2.252f}, red, 1, 0);
    quad((v3){-0.9f, 0.4f, -2.265f}, (v3){0.9f, 0.4f, -2.265f}, (v3){0.9f, 0.52f, -2.265f}, (v3){-0.9f, 0.52f, -2.265f}, dark, 0, 0);
    for (int s = -1; s <= 1; s += 2) { wheel(s * 0.93f, 1.38f, s); wheel(s * 0.93f, -1.38f, s); }
}

static void world(void)
{
    static const float tar[3] = {0.13f, 0.14f, 0.16f}, paint[3] = {0.95f, 0.95f, 0.92f}, verge[3] = {0.035f, 0.05f, 0.045f},
                       rail[3] = {0.28f, 0.3f, 0.33f}, post[3] = {0.16f, 0.17f, 0.19f}, lamp[3] = {1.0f, 0.97f, 0.9f};
    float off = fmodf(travel, 3.0f);
    for (float z = -15 - off; z < 120; z += 3.0f) {
        quad((v3){-7, 0, z}, (v3){3, 0, z}, (v3){3, 0, z + 3}, (v3){-7, 0, z + 3}, tar, 0, 0.25f);
        quad((v3){-9, -1.2f, z}, (v3){-7, -0.01f, z}, (v3){-7, -0.01f, z + 3}, (v3){-9, -1.2f, z + 3}, verge, 0, 0);
        quad((v3){3, -0.01f, z}, (v3){6, -0.8f, z}, (v3){6, -0.8f, z + 3}, (v3){3, -0.01f, z + 3}, verge, 0, 0);
    }
    float od = fmodf(travel, 6.0f);
    for (float z = -18 - od; z < 110; z += 6.0f)
        quad((v3){-2.07f, 0.01f, z}, (v3){-1.93f, 0.01f, z}, (v3){-1.93f, 0.01f, z + 2.5f}, (v3){-2.07f, 0.01f, z + 2.5f}, paint, 0, 0);
    for (float z = -15 - off; z < 120; z += 3.0f) {
        for (int s = 0; s < 2; s++) {
            float x = s ? 2.3f : -6.3f;
            quad((v3){x, 0.01f, z}, (v3){x + 0.13f, 0.01f, z}, (v3){x + 0.13f, 0.01f, z + 3}, (v3){x, 0.01f, z + 3}, paint, 0, 0);
            float rx = s ? 3.1f : -7.1f;
            quad((v3){rx, 0.5f, z}, (v3){rx, 0.5f, z + 3}, (v3){rx, 0.78f, z + 3}, (v3){rx, 0.78f, z}, rail, 0, 0.8f);
            quad((v3){rx, 0, z}, (v3){rx, 0, z + 0.12f}, (v3){rx, 0.6f, z + 0.12f}, (v3){rx, 0.6f, z}, post, 0, 0);
        }
    }
    float ol = fmodf(travel, SP);
    for (float z = -ol - SP; z < 100; z += SP) {
        quad((v3){4.6f, 0, z}, (v3){4.78f, 0, z}, (v3){4.78f, 6.6f, z}, (v3){4.6f, 6.6f, z}, post, 0, 0);
        quad((v3){3.5f, 6.55f, z}, (v3){4.78f, 6.55f, z}, (v3){4.78f, 6.7f, z}, (v3){3.5f, 6.7f, z}, post, 0, 0);
        quad((v3){3.3f, 6.45f, z - 0.25f}, (v3){3.9f, 6.45f, z - 0.25f}, (v3){3.9f, 6.45f, z + 0.25f}, (v3){3.3f, 6.45f, z + 0.25f}, lamp, 1, 0);
    }
}

static void glows(void)               /* a halo round each lamp head, hidden by what is nearer */
{
    float ol = fmodf(travel, SP);
    for (float z = -ol - SP; z < 100; z += SP) {
        v3 p = bend((v3){3.6f, 6.45f, z}), d = sub(p, cam);
        float dz = dot(d, cf);
        if (dz < 1) continue;
        float sx = W / 2 + dot(d, cr) * foc / dz, sy = W / 2 - dot(d, cu) * foc / dz, r = foc * 1.3f / dz + 1.2f;
        float fog = exp(-dz / 90.0f);
        for (int y = (int)clampf(sy - 3 * r, by0, by0 + BH); y < (int)clampf(sy + 3 * r, by0, by0 + BH); y++)
            for (int x = (int)clampf(sx - 3 * r, 0, W); x < (int)clampf(sx + 3 * r, 0, W); x++) {
                if (izb[y - by0][x] > 1.0f / (dz - 0.8f)) continue;
                float q = ((x - sx) * (x - sx) + (y - sy) * (y - sy)) / (r * r);
                float g = (q < 0.12f ? 1.0f : 0.0f) + 0.14f * exp(-q) * fog;
                for (int k = 0; k < 3; k++) add_px(x, y, k, g * (k == 2 ? 1.0f : 0.95f));
            }
        v3 gp = bend((v3){3.6f, 0, z}), gd = sub(gp, cam);
        float gz = dot(gd, cf);
        if (gz < 1) continue;
        float bx = W / 2 + dot(gd, cr) * foc / gz, gy = W / 2 - dot(gd, cu) * foc / gz, bw = foc * 3.2f / gz;
        for (int y = by0; y < by0 + BH; y++) {        /* the cone of damp air */
            float u = (y - sy) / (gy - sy + 0.001f);
            if (u <= 0.02f || u >= 1) continue;
            float mid = sx + (bx - sx) * u, half = 1 + bw * u;
            for (int x = (int)clampf(mid - half, 0, W); x < (int)clampf(mid + half, 0, W); x++) {
                if (izb[y - by0][x] > 1.0f / (dz - 2.0f)) continue;
                float e = 1 - fabsf(x + 0.5f - mid) / half;
                float g = 0.035f * e * (1 - u) * fog;
                add_px(x, y, 0, g * 0.92f); add_px(x, y, 1, g * 0.96f); add_px(x, y, 2, g);
            }
        }
    }
}

static uint16_t tint(int r, int g, int b, float a) { return RGB((int)((float)r * a), (int)((float)g * a), (int)((float)b * a)); }

static void title(int y, int dx, int dy, int oy, uint16_t c)
{
    const char *s = "SUBMERGED";
    int x = 12 + dx, sp = (216 - text_w(&JOST_L, s)) / 8;
    for (; *s; s++) {
        char ch[2] = {*s, 0};
        cv_text(x, y + dy - oy, &JOST_L, ch, c);
        x += text_w(&JOST_L, ch) + sp;
    }
}

/* The record label over the title, as on a 90s dub pressing: a halftone disc, a spindle hole and strokes of light
 * turning slowly. Six pressings were tried (intro_tone). */
#define NTONE 6
#ifndef intro_tone
#define intro_tone 1      /* night blue */
#endif
/* back, paper, dot, stroke, inner stroke, type */
static const uint8_t PAL[6][6][3] = {
    {{14, 30, 40}, {156, 178, 180}, {36, 62, 74}, {232, 240, 236}, {70, 100, 110}, {206, 224, 224}},   /* deep teal */
    {{8, 12, 22}, {112, 132, 156}, {26, 38, 58}, {222, 232, 244}, {52, 68, 92}, {200, 214, 232}},      /* night blue */
    {{198, 188, 166}, {232, 224, 204}, {74, 66, 56}, {255, 250, 236}, {124, 114, 98}, {30, 26, 22}},   /* old paper */
    {{0, 0, 0}, {168, 170, 172}, {44, 46, 50}, {240, 240, 236}, {86, 88, 92}, {224, 226, 226}},        /* black, silver */
    {{40, 46, 34}, {170, 174, 140}, {62, 68, 48}, {238, 238, 214}, {98, 104, 76}, {218, 220, 188}},    /* moss */
    {{38, 12, 14}, {190, 140, 118}, {78, 30, 28}, {246, 228, 210}, {120, 66, 56}, {236, 208, 190}},    /* oxblood */
};
#define P(i, a) tint(PAL[intro_tone][i][0], PAL[intro_tone][i][1], PAL[intro_tone][i][2], a)

static uint16_t ink(float a)       /* the type, fading in over the paper */
{
    const uint8_t *b = PAL[intro_tone][0], *f = PAL[intro_tone][5];
    return RGB(b[0] + (int)((float)(f[0] - b[0]) * a), b[1] + (int)((float)(f[1] - b[1]) * a), b[2] + (int)((float)(f[2] - b[2]) * a));
}

static void stroke(int oy, float ph, int in, int out, int wmax, uint16_t col)
{
    float c = fm_sin_turns(ph + 0.25f), s = fm_sin_turns(ph);
    for (int r = in; r < out; r++) {
        float u = (float)(r - in) / (float)(out - in);
        int w = 1 + (int)((float)(wmax - 1) * (u < 0.75f ? u / 0.75f : (1 - u) * 4));
        for (int k = 0; k < w; k++) {
            float o = (float)k - 0.5f * (float)w;
            if (u > 0.35f && u < 0.85f && w > 2 && k == w / 2) continue;     /* the slit, as on the old sleeves */
            int x = 120 + (int)(c * (float)r - s * o + 200.5f) - 200, y = 90 + (int)(s * (float)r + c * o + 200.5f) - 200;
            if (x >= 0 && x < 240 && y >= oy && y < oy + 120) cv_pset(x, y - oy, col);
        }
    }
}

static void label(int oy, float turn, float a)
{
    static const uint8_t B[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    for (int y = oy; y < oy + 120; y++)
        for (int x = 0; x < 240; x++) {
            int dx = x - 120, dy = y - 90, q = dx * dx + dy * dy;
            uint16_t c = P(0, a);
            if (q <= 84 * 84) {
                int lv = q < 34 * 34 ? 2 : q < 56 * 56 ? 4 : q < 70 * 70 ? 7 : 11;
                c = q < 7 * 7 ? tint(4, 6, 10, a) : B[y & 3][x & 3] < lv ? P(2, a) : P(1, a);
            }
            cv_pset(x, y - oy, c);
        }
    for (int i = 0; i < 12; i++) stroke(oy, turn + (float)i / 12.0f, 46 + (i * 7) % 12, 82, 5, P(3, a));
    for (int i = 0; i < 14; i++) stroke(oy, -0.7f * turn + (float)i / 14.0f, 11, 34 + (i * 5) % 9, 3, P(4, a));
}

static void intro_draw(uint32_t ms)
{
    static const uint8_t B[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    float t = 4.45f + (float)ms * 0.00051f;
    float in = t < 4.4f, words = 1 - ease((t - 6.6f) / 0.4f);
    float name = ease((t - 4.4f) / 0.6f) * words;
    int gain = in ? (int)(256.0f * (1 - ease((t - 3.4f) / 1.0f))) : 0;    /* the scene goes down to black */
    travel = 5.2f * t + 2.0f;
    cam = (v3){-0.9f + 0.15f * fm_sinf(t * 0.4f), 4.9f, -12.6f + 0.2f * t};
    cf = norm(sub(bend((v3){-0.2f, 2.2f, 12}), cam));
    cr = norm(cross((v3){0, 1, 0}, cf));
    cu = cross(cf, cr);
    foc = (float)W * 0.83217f;           /* 62 degrees */
    for (int band = 0; band < 2; band++) {
        by0 = band * BH;
        if (gain) {
        for (int y = by0; y < by0 + BH; y++) for (int x = 0; x < W; x++) {
            float xv = ((float)x + 0.5f) * IK - 0.5f, yv = ((float)y + 0.5f) * IK - 0.5f;     /* where this pixel stood at 120 */
            v3 d = add(cf, add(mul(cr, (x + 0.5f - W / 2) / foc), mul(cu, (W / 2 - y - 0.5f) / foc)));
            float dy = d.y / sqrtf(dot(d, d));
            float haze = expf(-fabsf(dy) * 22.0f);
            float c[3] = {0.006f + 0.022f * haze, 0.010f + 0.034f * haze, 0.026f + 0.056f * haze};
            if (dy < 0) {
                float k = (-15.0f - cam.y) / d.y, wx = cam.x + d.x * k, wz = cam.z + d.z * k + travel * 0.15f;
                float near = clampf(-dy * 7.0f, 0, 1);
                c[0] = 0.016f + 0.012f * (1 - near); c[1] = 0.034f + 0.022f * (1 - near); c[2] = 0.062f + 0.030f * (1 - near);
                float w = sinf(wz * 0.21f + 1.7f * sinf(wx * 0.047f) - t * 1.1f) * sinf(wx * 0.083f + wz * 0.031f + t * 0.6f);
                if (w > 0.52f) { float q = (w - 0.52f) * 0.5f * (1 - 0.6f * near); c[0] += q * 0.5f; c[1] += q * 0.75f; c[2] += q; }
                if (dy > -0.006f) { c[0] += 0.020f; c[1] += 0.034f; c[2] += 0.048f; }   /* the line of the horizon */
            }
            if (dy >= 0) {
                float mx = xv + 0.5f - 96.0f, my = yv + 0.5f - 11.0f;
                float m1 = sqrtf(mx * mx + my * my), m2 = sqrtf((mx + 3.4f) * (mx + 3.4f) + (my + 2.0f) * (my + 2.0f));
                float moon = clampf(7.0f - m1, 0, 1) * clampf(m2 - 6.3f, 0, 1);
                float glow = expf(-m1 * m1 / 260.0f);
                c[0] += 0.030f * glow; c[1] += 0.040f * glow; c[2] += 0.058f * glow;
                c[0] += (0.50f - c[0]) * moon; c[1] += (0.55f - c[1]) * moon; c[2] += (0.62f - c[2]) * moon;
                float u = xv + t * 2.2f;                    /* long ragged clouds, drifting */
                float n = sinf(u * 0.071f + 1.3f * sinf(yv * 0.21f)) + 0.7f * sinf(u * 0.163f - yv * 0.34f + 2.0f) +
                          0.5f * sinf(u * 0.31f + yv * 0.55f) + 1.6f * sinf(yv * 0.42f - 0.035f * u + 0.4f);
                float cl = ease((n - 0.2f) / 1.6f);
                float lit = glow * glow;
                float cc[3] = {0.010f + 0.075f * lit, 0.015f + 0.092f * lit, 0.032f + 0.125f * lit};
                for (int q = 0; q < 3; q++) c[q] += (cc[q] - c[q]) * cl * 0.88f;
            }
            set_px(x, y, c);
            izb[y - by0][x] = 0;
        }
            world(); car(); glows();
        }
        cv_begin(240, 120, C_BLACK);
        if (gain)
            for (int y = 0; y < 120; y++)
                for (int x = 0; x < 240; x++) {
                    const uint8_t *p = ipx[y * W / 240][x / IZ];
                    int d = (B[y / 2 & 3][x / 2 & 3] - 8) / 2;
                    int r = clamp((p[0] * gain >> 8) + d, 0, 255) & 0xF8, g = clamp((p[1] * gain >> 8) + d, 0, 255) & 0xF8,
                        b = clamp((p[2] * gain >> 8) + d, 0, 255) & 0xF8;
                    if (r | g | b) cv_pset(x, y, RGB(r, g, b));
                }
        int oy = band * 120;
        if (name > 0.02f) {                     /* the title, letters wide apart */
            label(oy, 0.03f * t, name);
            title(172, 0, 0, oy, P(5, name));
            for (int y = 190; y < 206; y += 3)      /* half under water: the lower part cut into ripples */
                for (int j = y; j < y + (y > 197 ? 2 : 1); j++)
                    if (j >= oy && j < oy + 120) cv_rect(0, j - oy, 240, 1, P(0, name));
            float rise = ease((t - 4.6f) / 1.2f);     /* the title surfaces from its foot upward */
            for (int y = 175, top = 207 - (int)(32.0f * rise); y < top; y++)
                if (y >= oy && y < oy + 120) cv_rect(0, y - oy, 240, 1, P(0, name));
            float fade = rise * words;                /* the credits come in as it does */
            if (fade > 0.02f) {
                cv_text((240 - text_w(&JOST_S, "by alb:bis")) / 2, 206 - oy, &JOST_S, "by alb:bis", ink(fade));
                cv_text((240 - text_w(&JOST_XS, "ver. " APP_VERSION)) / 2, 225 - oy, &JOST_XS, "ver. " APP_VERSION, ink(fade));
            }
        }
        cv_blit(0, (uint32_t)oy);
    }
}
#undef W
#undef clampf
#undef sinf
#undef expf
#undef exp
#undef sqrtf
#undef fabsf
#undef fminf
#undef fmaxf
#undef floorf
#undef fmodf
