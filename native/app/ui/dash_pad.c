/*
 * xbased front end — a player's controls on a picture of the Duke, the
 * console's own controller (#455): its silhouette (duke_art.h) in the
 * interface's colours, its parts drawn on it where the Duke has them (the
 * left stick over the d-pad, the face buttons with White and Black over
 * them, Back and Start under the middle, the triggers behind), each input
 * named beside it with a line to its place. The selected one lights up, and
 * so does whatever the player's own controller or keys press now, as the
 * game would get it. A sets one (a stick: its four ways in turn), X clears
 * it, Y sets them all in turn, View puts the defaults back; LB and RB change
 * the player.
 */
#include "native/app/ui/dash_int.h"
#include "native/app/ui/input_map.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#include "stb_image.h"

#include "native/app/ui/duke_art.h"

/* ------------------------------------------------------------ the picture */

/* The picture's units are its source's pixels: 1500 wide, the rows from
 * 130 (the triggers' tops) to 1370 (the handles' ends) */
#define DK_X0 0.0f
#define DK_Y0 130.0f
#define DK_CW 1500.0f
#define DK_CH 1240.0f

/* The parts: where they are (units) and how big */
static const float k_jewel[3] = {749, 593, 176};
static const float k_lstick[3] = {300, 556, 78}, k_rstick[3] = {1091, 873, 78};
static const float k_dpad[2] = {407, 870};
/* the buttons: ovals as the Duke's, their semi-axes across and along and
 * how far they lean (degrees, the top to the left: the face buttons and
 * White and Black lean as the Duke's do) */
static const struct { int input; float x, y, rx, ry, lean; UiColor c; const char *t; } k_btn[] = {
    {IM_Y, 1103, 487, 40, 56, 22.4f, {0xF0, 0xC0, 0x20, 0xFF}, "Y"},
    {IM_B, 1222, 546, 40, 56, 22.4f, {0xE0, 0x3A, 0x30, 0xFF}, "B"},
    {IM_X, 1099, 622, 40, 56, 22.4f, {0x30, 0x7C, 0xE8, 0xFF}, "X"},
    {IM_A, 1219, 683, 40, 56, 22.4f, {0x5E, 0xC8, 0x2C, 0xFF}, "A"},
    {IM_WHITE, 1157, 363, 28, 41, 20.4f, {0xE8, 0xEE, 0xE2, 0xFF}, NULL},
    {IM_BLACK, 1277, 425, 28, 41, 20.4f, {0x14, 0x16, 0x12, 0xFF}, NULL},
    {IM_BACK, 652, 996, 49, 34, 0, {0x16, 0x1E, 0x12, 0xFF}, "BACK"},
    {IM_START, 844, 996, 49, 34, 0, {0x16, 0x1E, 0x12, 0xFF}, "START"},
};
#define NBTN (int)(sizeof(k_btn) / sizeof(k_btn[0]))
static const float k_trig[2][4] = {{335, 140, 180, 90}, {985, 140, 180, 90}};   /* x, y, w, h */

/* ------------------------------------------------------------ the pictures, smooth */

static float clamp1(float v)
{
    return v < 0 ? 0 : v > 1 ? 1 : v;
}

static float sd_box(float px, float py, float cx, float cy, float hx, float hy, float r)
{
    const float qx = fabsf(px - cx) - hx + r, qy = fabsf(py - cy) - hy + r;
    const float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    return sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - r;
}

/* a point's distance to a triangle's inside (negative in it), roughly: its edges' */
static float sd_tri(float px, float py, const float *t)
{
    float d = -1e9f;
    for (int i = 0; i < 3; i++) {
        const float ax = t[i * 2], ay = t[i * 2 + 1], bx = t[(i + 1) % 3 * 2], by = t[(i + 1) % 3 * 2 + 1];
        const float ex = bx - ax, ey = by - ay, l = sqrtf(ex * ex + ey * ey);
        /* the outward normal of a clockwise triangle (y down) */
        d = fmaxf(d, ((px - ax) * ey - (py - ay) * ex) / l);
    }
    return d;
}

static UiColor mixc(UiColor a, UiColor b, float t)
{
    return ui_mix(a, b, clamp1(t));
}

/* A part's picture, smooth at its own pixels: a rounded box w x h (r its
 * corners: w/2 a capsule or a circle) or the d-pad's cross (arm: its arms'
 * width, arrows on them), filled from top to bottom, a light near its top
 * left (shine), a rim of rim_px; a margin of 2 pixels round it */
enum { SP_BOX, SP_CROSS, SP_STICK, SP_OVAL };
static UiTex *sprite_at(int kind, float w, float h, float r, float arm, float lean, UiColor top, UiColor bot,
                        UiColor rim, float rim_px, float shine)
{
    /* an oval w x h leaning by `lean` degrees (its top to the left): its
     * canvas the box round it leaning */
    const float th = -lean * 3.14159265f / 180, ct = cosf(th), st = sinf(th);
    const float a = w / 2, b = h / 2;
    const float bw = kind == SP_OVAL ? 2 * sqrtf(a * a * ct * ct + b * b * st * st) : w;
    const float bh = kind == SP_OVAL ? 2 * sqrtf(a * a * st * st + b * b * ct * ct) : h;
    const int m = 2, W = (int)ceilf(bw) + 2 * m, H = (int)ceilf(bh) + 2 * m;
    uint8_t *px = calloc((size_t)W * H, 4);
    if (!px || W <= 0 || H <= 0) {
        free(px);
        return NULL;
    }
    const float cx = W / 2.0f, cy = H / 2.0f;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            const float fx = x + 0.5f, fy = y + 0.5f;
            float d;
            /* the point in the shape's own frame (an oval's leaning) */
            float lx = fx - cx, ly = fy - cy;
            if (kind == SP_OVAL) {
                const float rx = lx * ct + ly * st, ry = -lx * st + ly * ct;
                lx = rx;
                ly = ry;
                const float u = lx / a, v = ly / b, k = sqrtf(u * u + v * v);
                const float g = sqrtf((u / a) * (u / a) + (v / b) * (v / b));
                d = k > 1e-6f && g > 1e-9f ? (k - 1) * k / g : -fminf(a, b);
            } else if (kind == SP_CROSS) {
                d = fminf(sd_box(fx, fy, cx, cy, w / 2, arm / 2, r), sd_box(fx, fy, cx, cy, arm / 2, h / 2, r));
            } else {
                d = sd_box(fx, fy, cx, cy, w / 2, h / 2, r);
            }
            const float cov = clamp1(0.5f - d);
            if (cov <= 0) {
                continue;
            }
            UiColor c = mixc(top, bot, (fy - (cy - bh / 2)) / bh);
            const float sx = (lx + w * 0.16f) / (w * 0.42f), sy = (ly + h * 0.2f) / (h * 0.36f);
            const float s = clamp1(1 - sqrtf(sx * sx + sy * sy)) * shine;
            c = mixc(c, (UiColor){0xFF, 0xFF, 0xFF, 0xFF}, s * s);
            if (kind == SP_STICK) {
                /* its top: a darker hollow with a ring */
                const float dd = sqrtf((fx - cx) * (fx - cx) + (fy - cy) * (fy - cy)) - w * 0.31f;
                c = mixc(c, mixc(bot, (UiColor){0, 0, 0, 0xFF}, 0.45f), clamp1(0.5f - dd));
                c = mixc(c, rim, clamp1(1.0f - fabsf(dd)) * 0.7f);
            }
            if (kind == SP_CROSS) {
                /* the four arrows near the arms' ends */
                const float k = arm * 0.30f, o = w / 2 - arm * 0.45f;
                const float tr[4][6] = {
                    {cx - k, cy - o + k * 0.6f, cx, cy - o - k * 0.4f, cx + k, cy - o + k * 0.6f},
                    {cx + k, cy + o - k * 0.6f, cx, cy + o + k * 0.4f, cx - k, cy + o - k * 0.6f},
                    {cx - o + k * 0.6f, cy + k, cx - o - k * 0.4f, cy, cx - o + k * 0.6f, cy - k},
                    {cx + o - k * 0.6f, cy - k, cx + o + k * 0.4f, cy, cx + o - k * 0.6f, cy + k},
                };
                for (int i = 0; i < 4; i++) {
                    c = mixc(c, rim, clamp1(0.5f - sd_tri(fx, fy, tr[i])) * 0.9f);
                }
            }
            c = mixc(c, rim, clamp1(d + rim_px + 0.5f));
            uint8_t *o = px + ((size_t)y * W + x) * 4;
            o[0] = c.r;
            o[1] = c.g;
            o[2] = c.b;
            o[3] = (uint8_t)lrintf(cov * c.a);
        }
    }
    UiTex *t = ui_texture_rgba(px, W, H);
    free(px);
    return t;
}

static UiTex *sprite(int kind, float w, float h, float r, float arm, UiColor top, UiColor bot, UiColor rim,
                     float rim_px, float shine)
{
    return sprite_at(kind, w, h, r, arm, 0, top, bot, rim, rim_px, shine);
}

/* n values (stride sn apart) averaged down to m (stride dm apart): each
 * one the mean of the span of the source it covers */
static void area_1d(const float *s, int n, int sn, float *d, int m, int dm)
{
    const double k = (double)n / m;
    for (int i = 0; i < m; i++) {
        const double a = i * k, b = (i + 1) * k;
        int j = (int)a;
        double acc = 0;
        for (double x = a; x < b - 1e-9 && j < n; j++) {
            const double e = fmin(b, j + 1.0);
            acc += s[(size_t)j * sn] * (e - x);
            x = e;
        }
        d[(size_t)i * dm] = (float)(acc / k);
    }
}

/* a box blur of radius r over a w x h plane, in place (three of them: near a Gaussian's) */
static void blur(float *p, int w, int h, int r)
{
    float *t = malloc(sizeof(float) * (size_t)(w > h ? w : h));
    if (!t) {
        return;
    }
    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < h; y++) {
            float acc = 0;
            for (int x = -r; x <= r; x++) {
                acc += p[(size_t)y * w + (x < 0 ? 0 : x >= w ? w - 1 : x)];
            }
            for (int x = 0; x < w; x++) {
                t[x] = acc / (2 * r + 1);
                const int xo = x - r < 0 ? 0 : x - r, xi = x + r + 1 >= w ? w - 1 : x + r + 1;
                acc += p[(size_t)y * w + xi] - p[(size_t)y * w + xo];
            }
            memcpy(p + (size_t)y * w, t, sizeof(float) * (size_t)w);
        }
        for (int x = 0; x < w; x++) {
            float acc = 0;
            for (int y = -r; y <= r; y++) {
                acc += p[(size_t)(y < 0 ? 0 : y >= h ? h - 1 : y) * w + x];
            }
            for (int y = 0; y < h; y++) {
                t[y] = acc / (2 * r + 1);
                const int yo = y - r < 0 ? 0 : y - r, yi = y + r + 1 >= h ? h - 1 : y + r + 1;
                acc += p[(size_t)yi * w + x] - p[(size_t)yo * w + x];
            }
            for (int y = 0; y < h; y++) {
                p[(size_t)y * w + x] = t[y];
            }
        }
    }
    free(t);
}

/* the body's picture, w pixels wide: the silhouette's masks averaged down
 * to it, coloured as the interface (a dark green body lit at its rim, its
 * outline, seams and rings green, its hollows darker, a glow round it) */
static UiTex *make_body(int w)
{
    int sw, sh, sc;
    uint8_t *src = stbi_load_from_memory(k_duke_png, (int)sizeof(k_duke_png), &sw, &sh, &sc, 3);
    if (!src) {
        return NULL;
    }
    if (w > sw) {
        w = sw;
    }
    const int h = (int)((double)w * sh / sw + 0.5);
    /* the three masks (lines, hollows, body) as floats, across then down */
    float *plane = malloc(sizeof(float) * (size_t)sw * sh);
    float *across = malloc(sizeof(float) * (size_t)w * sh);
    float *m[3];
    for (int c = 0; c < 3; c++) {
        m[c] = malloc(sizeof(float) * (size_t)w * h);
    }
    uint8_t *px = malloc((size_t)w * h * 4);
    if (!plane || !across || !m[0] || !m[1] || !m[2] || !px) {
        free(plane);
        free(across);
        for (int c = 0; c < 3; c++) {
            free(m[c]);
        }
        free(px);
        stbi_image_free(src);
        return NULL;
    }
    for (int c = 0; c < 3; c++) {
        for (size_t i = 0; i < (size_t)sw * sh; i++) {
            plane[i] = src[i * 3 + c] / 255.0f;
        }
        for (int y = 0; y < sh; y++) {
            area_1d(plane + (size_t)y * sw, sw, 1, across + (size_t)y * w, w, 1);
        }
        for (int x = 0; x < w; x++) {
            area_1d(across + x, sh, w, m[c] + x, h, w);
        }
    }
    stbi_image_free(src);
    free(plane);
    free(across);
    /* the glow: the body blurred, outside it; the rim: inside its edge */
    float *glow = malloc(sizeof(float) * (size_t)w * h);
    if (glow) {
        memcpy(glow, m[2], sizeof(float) * (size_t)w * h);
        blur(glow, w, h, w / 160 + 2);
    }
    for (int y = 0; y < h; y++) {
        const float t = (float)y / h;
        const float fr = (0x19 + (0x08 - 0x19) * t) / 255.0f, fg = (0x2E + (0x13 - 0x2E) * t) / 255.0f,
                    fb = (0x13 + (0x06 - 0x13) * t) / 255.0f;
        for (int x = 0; x < w; x++) {
            const size_t i = (size_t)y * w + x;
            const float l = m[0][i], ho = m[1][i], b = m[2][i], g = glow ? glow[i] : b;
            float r = fr, gg = fg, bb = fb;
            const float rim = clamp1((b - g) * 2.2f) * 0.20f;
            r += (0x8C / 255.0f - r) * rim;
            gg += (0xF0 / 255.0f - gg) * rim;
            bb += (0x2A / 255.0f - bb) * rim;
            r += (0x03 / 255.0f - r) * ho * 0.9f;
            gg += (0x08 / 255.0f - gg) * ho * 0.9f;
            bb += (0x02 / 255.0f - bb) * ho * 0.9f;
            const float la = clamp1(l) * 0.95f;
            r += (0x8C / 255.0f - r) * la;
            gg += (0xF0 / 255.0f - gg) * la;
            bb += (0x2A / 255.0f - bb) * la;
            /* over the glow (green, outside the body) */
            const float ga = clamp1(g * 1.6f) * 0.32f * (1 - b);
            const float a = b + ga * (1 - b);
            if (a > 0) {
                r = (r * b + (0x8C / 255.0f) * ga * (1 - b)) / a;
                gg = (gg * b + (0xF0 / 255.0f) * ga * (1 - b)) / a;
                bb = (bb * b + (0x2A / 255.0f) * ga * (1 - b)) / a;
            }
            uint8_t *o = px + i * 4;
            o[0] = (uint8_t)lrintf(clamp1(r) * 255);
            o[1] = (uint8_t)lrintf(clamp1(gg) * 255);
            o[2] = (uint8_t)lrintf(clamp1(bb) * 255);
            o[3] = (uint8_t)lrintf(clamp1(a) * 255);
        }
    }
    free(glow);
    for (int c = 0; c < 3; c++) {
        free(m[c]);
    }
    UiTex *tex = ui_texture_rgba(px, w, h);
    free(px);
    return tex;
}

/* The pictures at one size (this screen's, the remapping's): the body and
 * its parts, each made smooth at its own pixels, idle and lit */
typedef struct {
    int w;                          /* the picture's width in pixels: 0 none */
    UiTex *body, *jewel;
    UiTex *btn[NBTN][2], *stick[2], *trig[2];
    UiTex *cross, *arm_v, *arm_h;   /* the d-pad, an arm of it lit */
} Pics;
static Pics g_pics[2];
static int g_pics_next;

static void pics_free(Pics *p)
{
    UiTex **all[] = {&p->body, &p->jewel, &p->stick[0], &p->stick[1], &p->trig[0], &p->trig[1], &p->cross,
                     &p->arm_v, &p->arm_h};
    for (unsigned i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
        ui_texture_free(*all[i]);
        *all[i] = NULL;
    }
    for (int i = 0; i < NBTN; i++) {
        for (int k = 0; k < 2; k++) {
            ui_texture_free(p->btn[i][k]);
            p->btn[i][k] = NULL;
        }
    }
    p->w = 0;
}

void pad_forget(void)
{
    for (int i = 0; i < 2; i++) {
        pics_free(&g_pics[i]);
    }
}

static UiColor dim(UiColor c, float k)
{
    return (UiColor){(uint8_t)(c.r * k), (uint8_t)(c.g * k), (uint8_t)(c.b * k), c.a};
}

/* the pictures for a picture w pixels wide: made the first time a size is shown */
static const Pics *pics(int w)
{
    for (int k = 0; k < 2; k++) {
        if (g_pics[k].w == w) {
            return &g_pics[k];
        }
    }
    Pics *p = &g_pics[g_pics_next];
    g_pics_next ^= 1;
    pics_free(p);
    p->w = w;
    const float s = w / DK_CW;     /* pixels a unit */
    p->body = make_body(w);
    const float jr = k_jewel[2] * s * 2;
    p->jewel = sprite(SP_BOX, jr, jr, jr / 2, 0, (UiColor){0x18, 0x4C, 0x06, 0xFF}, (UiColor){0x08, 0x22, 0x02, 0xFF},
                      ui_alpha(UI_GREEN, 0.8f), 1.5f, 0.35f);
    for (int i = 0; i < NBTN; i++) {
        const UiColor c = k_btn[i].c;
        const float bw = k_btn[i].rx * s * 2, bh = k_btn[i].ry * s * 2, r = fminf(bw, bh) / 2;
        const int in = k_btn[i].input;
        if (in <= IM_Y) {
            p->btn[i][0] = sprite_at(SP_OVAL, bw, bh, r, 0, k_btn[i].lean, dim(c, 0.62f), dim(c, 0.40f), dim(c, 0.30f), 1.6f, 0.35f);
            p->btn[i][1] = sprite_at(SP_OVAL, bw, bh, r, 0, k_btn[i].lean, ui_mix(c, UI_WHITE, 0.18f), dim(c, 0.85f),
                                  ui_mix(c, UI_WHITE, 0.55f), 2.0f, 0.55f);
        } else if (in == IM_WHITE) {
            p->btn[i][0] = sprite_at(SP_OVAL, bw, bh, r, 0, k_btn[i].lean, (UiColor){0xEE, 0xF2, 0xE8, 0xFF},
                                  (UiColor){0xA8, 0xB0, 0xA2, 0xFF}, (UiColor){0x5A, 0x62, 0x56, 0xFF}, 1.4f, 0.3f);
            p->btn[i][1] = sprite_at(SP_OVAL, bw, bh, r, 0, k_btn[i].lean, (UiColor){0xFF, 0xFF, 0xFF, 0xFF},
                                  (UiColor){0xD8, 0xFF, 0xB0, 0xFF}, UI_GREEN_HI, 2.0f, 0.4f);
        } else if (in == IM_BLACK) {
            p->btn[i][0] = sprite_at(SP_OVAL, bw, bh, r, 0, k_btn[i].lean, (UiColor){0x2C, 0x30, 0x2A, 0xFF},
                                  (UiColor){0x0C, 0x0E, 0x0A, 0xFF}, (UiColor){0x3E, 0x7A, 0x12, 0xFF}, 1.4f, 0.3f);
            p->btn[i][1] = sprite_at(SP_OVAL, bw, bh, r, 0, k_btn[i].lean, (UiColor){0x3A, 0x52, 0x30, 0xFF},
                                  (UiColor){0x16, 0x24, 0x10, 0xFF}, UI_GREEN_HI, 2.0f, 0.4f);
        } else {
            p->btn[i][0] = sprite_at(SP_OVAL, bw, bh, r, 0, k_btn[i].lean, (UiColor){0x24, 0x32, 0x1C, 0xFF},
                                  (UiColor){0x0E, 0x16, 0x0A, 0xFF}, UI_GREEN_DIM, 1.4f, 0.25f);
            p->btn[i][1] = sprite_at(SP_OVAL, bw, bh, r, 0, k_btn[i].lean, (UiColor){0x4C, 0xB0, 0x18, 0xFF},
                                  (UiColor){0x2A, 0x70, 0x0C, 0xFF}, UI_GREEN_HI, 2.0f, 0.35f);
        }
    }
    const float sd = k_lstick[2] * s * 2;
    p->stick[0] = sprite(SP_STICK, sd, sd, sd / 2, 0, (UiColor){0x1C, 0x2C, 0x16, 0xFF},
                         (UiColor){0x0C, 0x14, 0x0A, 0xFF}, UI_GREEN_DIM, 1.8f, 0.18f);
    p->stick[1] = sprite(SP_STICK, sd, sd, sd / 2, 0, (UiColor){0x2A, 0x5C, 0x12, 0xFF},
                         (UiColor){0x12, 0x30, 0x08, 0xFF}, UI_GREEN_HI, 2.2f, 0.25f);
    const float tw = k_trig[0][2] * s, th = k_trig[0][3] * s;
    p->trig[0] = sprite(SP_BOX, tw, th, 24 * s, 0, (UiColor){0x18, 0x26, 0x12, 0xFF}, (UiColor){0x0C, 0x14, 0x08, 0xFF},
                        UI_GREEN_DIM, 1.6f, 0.15f);
    p->trig[1] = sprite(SP_BOX, tw, th, 24 * s, 0, (UiColor){0x4C, 0xB0, 0x18, 0xFF}, (UiColor){0x2A, 0x70, 0x0C, 0xFF},
                        UI_GREEN_HI, 2.0f, 0.25f);
    const float ca = 200 * s, cw = 66 * s;
    p->cross = sprite(SP_CROSS, ca, ca, 8 * s, cw, (UiColor){0x20, 0x2E, 0x1A, 0xFF}, (UiColor){0x0E, 0x16, 0x0A, 0xFF},
                      UI_GREEN_DIM, 1.4f, 0.15f);
    p->arm_v = sprite(SP_BOX, cw, ca * 0.42f, 8 * s, 0, ui_alpha(UI_GREEN, 0.75f), ui_alpha(UI_GREEN_DIM, 0.75f),
                      UI_GREEN_HI, 1.6f, 0.0f);
    p->arm_h = sprite(SP_BOX, ca * 0.42f, cw, 8 * s, 0, ui_alpha(UI_GREEN, 0.75f), ui_alpha(UI_GREEN_DIM, 0.75f),
                      UI_GREEN_HI, 1.6f, 0.0f);
    return p;
}

/* a part's picture centred at (cx, cy), at its own pixels */
static void put(UiTex *t, float cx, float cy, float alpha)
{
    if (!t || alpha <= 0) {
        return;
    }
    float tw, th;
    ui_texture_size(t, &tw, &th);
    const float k = 1.0f / ui_scale();
    ui_image(t, cx - tw * k / 2, cy - th * k / 2, tw * k, th * k, alpha);
}

/* the picture's place on the screen: its left and top (the canvas's), its scale */
typedef struct {
    float x, y, s;
} Place;

static float PX(const Place *p, float ux)
{
    return p->x + (ux - DK_X0) * p->s;
}

static float PY(const Place *p, float uy)
{
    return p->y + (uy - DK_Y0) * p->s;
}

/* how lit each input is (0..1): the selected ones and those pressed now */
typedef struct {
    float on[IM_INPUTS];
    float lx, ly, rx, ry;   /* the sticks as the game gets them, -1..1, up positive */
} Lit;

static float lit_max(const Lit *l, int a, int n)
{
    float m = 0;
    for (int i = a; i < a + n; i++) {
        m = fmaxf(m, l->on[i]);
    }
    return m;
}

/* The Duke at p, w pixels wide: its back (the triggers, the body, the
 * middle's orb), under the lines to its parts */
static void duke_back(const Place *p, const Lit *l, int w)
{
    const Pics *pc = pics(w);
    for (int t = 0; t < 2; t++) {
        const float on = l->on[t ? IM_RT : IM_LT];
        const float *k = k_trig[t];
        const float cx = PX(p, k[0] + k[2] / 2), cy = PY(p, k[1] + k[3] / 2);
        if (on > 0) {
            ui_glow(cx, cy - k[3] * p->s * 0.2f, k[2] * p->s * 0.8f, ui_alpha(UI_GREEN, 0.5f * on));
        }
        put(pc->trig[0], cx, cy, 1);
        put(pc->trig[1], cx, cy, on);
    }
    if (pc->body) {
        ui_image(pc->body, p->x, p->y, DK_CW * p->s, DK_CH * p->s, 1);
    }
    const float cx = PX(p, k_jewel[0]), cy = PY(p, k_jewel[1]), r = k_jewel[2] * p->s;
    ui_glow(cx, cy, r * 1.15f, ui_alpha((UiColor){0x50, 0xD0, 0x10, 0xFF}, 0.28f));
    put(pc->jewel, cx, cy, 1);
    const double t = ui_time();
    for (int i = 0; i < 3; i++) {
        const float rot = (float)(t * (0.4 + i * 0.25) + i * 1.1);
        ui_ring(cx, cy, r * (0.62f + i * 0.12f), r * (0.22f + i * 0.05f), rot, 1.5f,
                ui_alpha(UI_GREEN_HI, 0.55f - i * 0.12f));
    }
}

/* ... and its parts over them: the sticks moved as the game would get
 * them, the d-pad, the buttons; lit as l says */
static void duke_parts(const Place *p, const Lit *l, int w)
{
    const Pics *pc = pics(w);
    for (int s = 0; s < 2; s++) {
        const float *st = s ? k_rstick : k_lstick;
        const float on = fmaxf(lit_max(l, s ? IM_RUP : IM_LUP, 4), l->on[s ? IM_RS : IM_LS]);
        const float cx = PX(p, st[0] + (s ? l->rx : l->lx) * 16), cy = PY(p, st[1] - (s ? l->ry : l->ly) * 16);
        if (on > 0) {
            ui_glow(cx, cy, st[2] * p->s * 2.4f, ui_alpha(UI_GREEN, 0.45f * on));
        }
        put(pc->stick[0], cx, cy, 1);
        put(pc->stick[1], cx, cy, on);
    }
    {
        const float cx = PX(p, k_dpad[0]), cy = PY(p, k_dpad[1]), a = 100 * p->s;
        put(pc->cross, cx, cy, 1);
        static const float dir[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
        for (int i = 0; i < 4; i++) {
            const float on = l->on[IM_DUP + i];
            if (on <= 0) {
                continue;
            }
            const float ax = cx + dir[i][0] * a * 0.62f, ay = cy + dir[i][1] * a * 0.62f;
            ui_glow(ax, ay, a * 0.9f, ui_alpha(UI_GREEN, 0.5f * on));
            put(dir[i][0] ? pc->arm_h : pc->arm_v, ax, ay, on);
        }
    }
    const float pxs = p->s * ui_scale();     /* pixels a unit */
    for (int i = 0; i < NBTN; i++) {
        const float on = l->on[k_btn[i].input];
        const float cx = PX(p, k_btn[i].x), cy = PY(p, k_btn[i].y);
        const bool face = k_btn[i].input <= IM_Y;
        if (on > 0) {
            ui_glow(cx, cy, fmaxf(k_btn[i].rx, k_btn[i].ry) * p->s * 2.4f,
                    ui_alpha(face ? k_btn[i].c : UI_GREEN, 0.55f * on));
        }
        put(pc->btn[i][0], cx, cy, 1);
        put(pc->btn[i][1], cx, cy, on);
        const float fs = fminf(k_btn[i].rx, k_btn[i].ry) * p->s * 1.15f;
        if (face && k_btn[i].t) {
            ui_text(cx, cy - fs * 0.62f, k_btn[i].t, fs, UI_FONT_BOLD, ui_alpha(UI_WHITE, 0.8f + 0.2f * on),
                    UI_ALIGN_CENTER);
        } else if (k_btn[i].t && 30 * pxs >= 12) {
            /* BACK and START, printed over them (when big enough to read) */
            const float ls = 30 * p->s;
            ui_text(cx, cy - k_btn[i].ry * p->s - ls - 6 * p->s, k_btn[i].t, ls, UI_FONT_BOLD,
                    ui_alpha(UI_GREY, 0.85f), UI_ALIGN_CENTER);
        }
    }
}

/* ------------------------------------------------------------ the names */

/* An input's name beside the picture: one input, or a stick's four ways */
typedef struct {
    int input;
    int ways;           /* 4: input's up, down, left, right */
    float x, y;         /* where its line ends (units); x < 0: none */
} Item;

/* the columns, top to bottom as their parts are on the Duke */
static const Item k_left[] = {
    {IM_LT, 1, 425, 180}, {IM_LUP, 4, 300, 556}, {IM_LS, 1, 300, 556}, {IM_DUP, 1, 407, 800},
    {IM_DLEFT, 1, 337, 870}, {IM_DRIGHT, 1, 477, 870}, {IM_DDOWN, 1, 407, 940}, {IM_BACK, 1, 652, 996},
    {IM_PRESS, 1, -1, 0},
};
static const Item k_right[] = {
    {IM_RT, 1, 1075, 180}, {IM_WHITE, 1, 1157, 363}, {IM_BLACK, 1, 1277, 425}, {IM_Y, 1, 1103, 487},
    {IM_B, 1, 1222, 546}, {IM_X, 1, 1099, 622}, {IM_A, 1, 1219, 683}, {IM_RUP, 4, 1091, 873},
    {IM_RS, 1, 1091, 873}, {IM_START, 1, 844, 996},
};
#define NL (int)(sizeof(k_left) / sizeof(k_left[0]))
#define NR (int)(sizeof(k_right) / sizeof(k_right[0]))

static const char *item_label(const Item *it)
{
    if (it->ways == 4) {
        return T(it->input == IM_LUP ? S_IN_LSTICK : S_IN_RSTICK);
    }
    return im_input_label(it->input);
}

/* "key  ·  element": a stick's four keys (up, left, down, right: WASD) and
 * its stick's name when its four ways are that stick's own */
static void item_value(const Config *c, const Item *it, char *out, size_t n)
{
    char k[48], pd[48];
    if (it->ways == 1) {
        im_binding_parts(c, D.player, it->input, k, sizeof(k), pd, sizeof(pd));
        snprintf(out, n, "%s  ·  %s", k, pd);
        return;
    }
    static const int k_order[4] = {0, 2, 1, 3};     /* up left down right */
    char keys[96] = "", pads[160] = "";
    for (int i = 0; i < 4; i++) {
        im_binding_parts(c, D.player, it->input + k_order[i], k, sizeof(k), pd, sizeof(pd));
        snprintf(keys + strlen(keys), sizeof(keys) - strlen(keys), "%s%s", i ? " " : "", k);
        snprintf(pads + strlen(pads), sizeof(pads) - strlen(pads), "%s%s", i ? " " : "", pd);
    }
    /* the axes of one stick each way as a stick's own: its name */
    int pe[4];
    for (int i = 0; i < 4; i++) {
        pe[i] = im_binding_pad(c, D.player, it->input + i);
    }
    for (int s = 0; s < 2; s++) {
        const int ax = 1000 + s * 4;    /* the stick's X axis, Y the next: up Y-, down Y+, left X-, right X+ */
        if (pe[0] == ax + 3 && pe[1] == ax + 2 && pe[2] == ax + 1 && pe[3] == ax) {
            snprintf(pads, sizeof(pads), "%s", T(s ? S_IN_RSTICK : S_IN_LSTICK));
        }
    }
    snprintf(out, n, "%s  ·  %s", keys, pads);
}

/* ------------------------------------------------------------ the live input */

static void read_lit(const Config *c, Lit *l)
{
    memset(l, 0, sizeof(*l));
    ImMap m;
    im_resolve(&m, &D.global, D.editing_game ? &D.game : NULL);
    (void)c;
    const int p = D.player, dev = m.device[p];
    const bool kb = dev == -1 || (p == 0 && dev == 0);
    SDL_Gamepad *pad = dash_player_pad(p, dev);
    const bool *keys = kb ? SDL_GetKeyboardState(NULL) : NULL;
    if (!keys && !pad) {
        return;
    }
    ImPad o;
    im_read_mouse(&m, p, keys, pad, false, &o);
    for (int i = 0; i < 8; i++) {
        l->on[IM_A + i] = o.analog[i] / 255.0f;
    }
    static const int k_bits[8] = {IM_DUP, IM_DDOWN, IM_DLEFT, IM_DRIGHT, IM_START, IM_BACK, IM_LS, IM_RS};
    for (int b = 0; b < 8; b++) {
        l->on[k_bits[b]] = (o.buttons >> b) & 1 ? 1.0f : 0.0f;
    }
    l->lx = o.lx / 32767.0f;
    l->ly = o.ly / 32767.0f;
    l->rx = o.rx / 32767.0f;
    l->ry = o.ry / 32767.0f;
    const float dz = 0.25f;
    l->on[IM_LUP] = l->ly > dz;
    l->on[IM_LDOWN] = l->ly < -dz;
    l->on[IM_LLEFT] = l->lx < -dz;
    l->on[IM_LRIGHT] = l->lx > dz;
    l->on[IM_RUP] = l->ry > dz;
    l->on[IM_RDOWN] = l->ry < -dz;
    l->on[IM_RLEFT] = l->rx < -dz;
    l->on[IM_RRIGHT] = l->rx > dz;
}

/* ------------------------------------------------------------ the screen */

/* the layout for this screen size: the picture between two columns */
typedef struct {
    Place pic;
    float colw, lx, rx, top, row_h;
    int tex_w;
} Layout;

static void layout(Layout *L, bool device_row)
{
    const float W = ui_w(), H = ui_h();
    const float margin = W < 1100 ? 36 : 56, gap = 22;
    L->top = device_row ? 186 : 150;
    const float bottom = H - 86;
    /* the picture as wide as the columns leave, as tall as the rows */
    float pw = W - 2 * margin - 2 * gap - 2 * 250;
    pw = fminf(pw, (bottom - L->top + 10) * DK_CW / DK_CH);
    pw = pw > 560 ? 560 : pw < 280 ? 280 : pw;
    L->colw = (W - 2 * margin - 2 * gap - pw) / 2;
    L->lx = margin;
    L->rx = W - margin - L->colw;
    L->row_h = fminf(48, (bottom - L->top) / (float)NR);
    const float s = pw / DK_CW;
    const float ph = DK_CH * s;
    L->pic.s = s;
    L->pic.x = margin + L->colw + gap;
    L->pic.y = L->top + ((bottom - L->top) - ph) / 2;
    L->tex_w = (int)(pw * ui_scale() + 0.5f);
}

static float item_on(const Item *it, const Lit *lit)
{
    float on = 0;
    for (int i = 0; i < it->ways; i++) {
        on = fmaxf(on, lit->on[it->input + i]);
    }
    return on;
}

/* a name's line: out of its row, along to the picture's edge, to its part
 * (under the parts) */
static void draw_line(const Layout *L, const Item *it, bool right, int row, bool sel, const Lit *lit)
{
    if (it->x < 0) {
        return;
    }
    const float x = right ? L->rx : L->lx, y = L->top + row * L->row_h, w = L->colw, h = L->row_h - 4;
    const float on = item_on(it, lit);
    const float ly = y + h / 2, sx = right ? x - 10 : x + w + 10;
    const float ex = PX(&L->pic, it->x), ey = PY(&L->pic, it->y);
    const float bx = right ? fmaxf(ex + 26, PX(&L->pic, 1500) - 6) : fminf(ex - 26, PX(&L->pic, 0) + 6);
    const float a = sel ? 0.95f : on > 0 ? 0.7f : 0.13f;
    const UiColor lc = ui_alpha(sel || on > 0 ? UI_GREEN_HI : UI_GREEN, a);
    ui_line(sx, ly, bx, ly, sel ? 2.0f : 1.2f, lc);
    ui_line(bx, ly, ex, ey, sel ? 2.0f : 1.2f, lc);
}

/* one name: its row (selected: the list's highlight) */
static bool draw_item(const Layout *L, const Config *c, const Item *it, bool right, int row, bool sel, const Lit *lit)
{
    const float x = right ? L->rx : L->lx, y = L->top + row * L->row_h, w = L->colw, h = L->row_h - 2;
    const bool over = D.in.mx >= x && D.in.mx < x + w && D.in.my >= y && D.in.my < y + h;
    const float on = item_on(it, lit);
    if (sel) {
        const float pulse = 0.75f + 0.25f * sinf((float)ui_time() * 4);
        ui_round(x - 6, y - 1, w + 12, h, 8, ui_alpha(UI_GREEN, 0.22f * pulse));
        ui_round_outline(x - 6, y - 1, w + 12, h, 8, 2, ui_alpha(UI_GREEN_HI, 0.8f * pulse));
        ui_rect(right ? x + w + 2 : x - 6, y + 6, 4, h - 12, UI_GREEN_HI);
    } else if (on > 0) {
        ui_round(x - 6, y - 1, w + 12, h, 8, ui_alpha(UI_GREEN, 0.12f * on));
    }
    char val[200];
    item_value(c, it, val, sizeof(val));
    const int align = right ? UI_ALIGN_LEFT : UI_ALIGN_RIGHT;
    const float tx = right ? x + 8 : x + w - 8, fs1 = L->row_h >= 44 ? 17 : 15, fs2 = L->row_h >= 44 ? 21 : 19;
    ui_text_fit(tx, y + 1, item_label(it), fs1, sel ? UI_FONT_BOLD : UI_FONT_REGULAR, sel ? UI_WHITE : UI_GREY, align,
                w - 16);
    ui_text_fit(tx, y + fs1 + 2, val, fs2, sel ? UI_FONT_BOLD : UI_FONT_REGULAR,
                sel || on > 0 ? UI_GREEN_HI : UI_GREEN, align, w - 16);
    return over;
}

/* the remapping: these inputs one after another (scr_remap goes through them) */
static void remap_queue(const int *inputs, int n)
{
    D.remap_qn = n < (int)(sizeof(D.remap_queue) / sizeof(D.remap_queue[0])) ? n
                                                                                 : (int)(sizeof(D.remap_queue) /
                                                                                         sizeof(D.remap_queue[0]));
    memcpy(D.remap_queue, inputs, sizeof(int) * (size_t)D.remap_qn);
    D.remap_qi = 0;
    D.remap_last_key = 0;
    D.remap_last_pad = -1;
    D.remap_target = D.remap_queue[0];
    D.remap_since = ui_time();
    dash_push(SCR_REMAP);
}

static void reset_yes(Dash *d)
{
    (void)d;
    im_clear_map(D.editing_game ? &D.game : &D.global, D.player);
    dash_save_cfg();
}

void scr_padmap(void)
{
    const float W = ui_w();
    Config *c = D.editing_game ? &D.game : &D.global;
    char title[96];
    snprintf(title, sizeof(title), "%s — %s %d", T(D.editing_game ? S_GAME_CONTROLS : S_CONTROLS), T(S_PLAYER),
             D.player + 1);
    draw_header(title, D.editing_game && D.cur ? D.cur->g.title : NULL);
    const bool dev_row = !D.editing_game;
    Layout L;
    layout(&L, dev_row);
    /* the selection: 0 the device, 100 + row the left column, 200 + row the right */
    int *sel = &D.sel[SCR_PADMAP];
    if ((*sel == 0 && !dev_row) || (*sel != 0 && *sel / 100 != 1 && *sel / 100 != 2) ||
        (*sel / 100 == 1 && *sel % 100 >= NL) || (*sel / 100 == 2 && *sel % 100 >= NR)) {
        *sel = dev_row ? 0 : 100;
    }
    const bool focused = !D.ask;
    Lit lit;
    read_lit(c, &lit);
    int col = *sel / 100, row = *sel % 100;
    /* the selected one lit on the picture */
    Lit shown = lit;
    if (col) {
        const Item *it = col == 1 ? &k_left[row] : &k_right[row];
        for (int i = 0; i < it->ways; i++) {
            const float pulse = 0.65f + 0.35f * sinf((float)ui_time() * 4);
            shown.on[it->input + i] = fmaxf(shown.on[it->input + i], pulse);
        }
    }
    /* the device, over the picture (the global controls only) */
    if (dev_row) {
        char val[128], line[200];
        im_device_name(c, D.player, val, sizeof(val));
        snprintf(line, sizeof(line), "%s   %s%s%s", T(S_DEVICE), col == 0 ? "<  " : "", val, col == 0 ? "  >" : "");
        const float tw = ui_text_width(line, 22, UI_FONT_BOLD) + 48, bx = (W - tw) / 2, by = 128;
        const bool s0 = col == 0;
        ui_round(bx, by, tw, 42, 21, s0 ? ui_alpha(UI_GREEN, 0.22f) : ui_alpha(UI_GREEN_DARK, 0.9f));
        ui_round_outline(bx, by, tw, 42, 21, s0 ? 2.0f : 1.2f, s0 ? UI_GREEN_HI : ui_alpha(UI_GREEN, 0.4f));
        ui_text(W / 2, by + 9, line, 22, s0 ? UI_FONT_BOLD : UI_FONT_REGULAR, s0 ? UI_GREEN_HI : UI_GREEN,
                UI_ALIGN_CENTER);
        if (focused && D.in.mx >= bx && D.in.mx < bx + tw && D.in.my >= by && D.in.my < by + 42) {
            if (D.in.moved) {
                *sel = 0;
            }
            if (D.in.click) {
                im_cycle_device(c, D.player, D.in.mx > W / 2 ? 1 : -1);
            }
        }
    }
    duke_back(&L.pic, &shown, L.tex_w);
    for (int i = 0; i < NL; i++) {
        draw_line(&L, &k_left[i], false, i, col == 1 && row == i, &lit);
    }
    for (int i = 0; i < NR; i++) {
        draw_line(&L, &k_right[i], true, i, col == 2 && row == i, &lit);
    }
    duke_parts(&L.pic, &shown, L.tex_w);
    int hover = -1;
    for (int i = 0; i < NL; i++) {
        if (draw_item(&L, c, &k_left[i], false, i, col == 1 && row == i, &lit)) {
            hover = 100 + i;
        }
    }
    for (int i = 0; i < NR; i++) {
        if (draw_item(&L, c, &k_right[i], true, i, col == 2 && row == i, &lit)) {
            hover = 200 + i;
        }
    }
    if (focused) {
        if (hover >= 0 && D.in.moved) {
            *sel = hover;
        }
        col = *sel / 100;
        row = *sel % 100;
        const int n = col == 1 ? NL : NR;
        if (D.in.up) {
            if (col == 0) {
            } else if (row > 0) {
                row--;
            } else if (dev_row) {
                col = 0;
            } else {
                row = n - 1;
            }
        } else if (D.in.down) {
            if (col == 0) {
                col = 1;
                row = 0;
            } else if (row < n - 1) {
                row++;
            } else if (dev_row) {
                col = 0;
            } else {
                row = 0;
            }
        } else if ((D.in.left || D.in.right) && col == 0) {
            im_cycle_device(c, D.player, D.in.right ? 1 : -1);
        } else if (D.in.left && col == 2) {
            col = 1;
            row = (int)lrintf(row * (NL - 1) / (float)(NR - 1));
        } else if (D.in.right && col == 1) {
            col = 2;
            row = (int)lrintf(row * (NR - 1) / (float)(NL - 1));
        }
        *sel = col ? col * 100 + row : 0;
        const Item *it = col == 1 ? &k_left[row] : col == 2 ? &k_right[row] : NULL;
        if (it && (D.in.ok || (D.in.click && hover == *sel))) {
            int q[4];
            for (int i = 0; i < it->ways; i++) {
                q[i] = it->input + i;
            }
            remap_queue(q, it->ways);
        } else if (it && D.in.x) {
            for (int i = 0; i < it->ways; i++) {
                im_unbind(c, D.player, it->input + i);
            }
            dash_save_cfg();
        } else if (D.in.y) {
            /* all of them, in the console's order (the pressure modifier left as it is) */
            int q[IM_INPUTS], nq = 0;
            for (int i = 0; i < IM_INPUTS; i++) {
                if (i != IM_PRESS) {
                    q[nq++] = i;
                }
            }
            remap_queue(q, nq);
        } else if (D.in.view) {
            dash_ask(T(S_RESET_CONTROLS_Q), reset_yes);
        } else if (D.in.lb || D.in.rb) {
            D.player = (D.player + (D.in.rb ? 1 : 3)) % 4;
        } else if (D.in.back) {
            dash_save_cfg();
            dash_pop();
        }
    }
    const float px = draw_hints(col ? T(S_CHANGE) : NULL, T(S_BACK), col ? T(S_CLEAR) : NULL, T(S_MAP_ALL));
    draw_hint_at(px, 5, T(S_RESET_DEFAULTS));
}

/* The remapping screen's picture: the Duke, the input being set lit */
void pad_draw_target(float cx, float top, float w, int input)
{
    Place p;
    p.s = w / DK_CW;
    p.x = cx - w / 2;
    p.y = top;
    Lit l;
    memset(&l, 0, sizeof(l));
    const float pulse = 0.6f + 0.4f * sinf((float)ui_time() * 5);
    if (input >= 0 && input < IM_INPUTS) {
        l.on[input] = pulse;
        /* a stick's way: the stick shown pushed that way */
        static const float k_way[4][2] = {{0, 1}, {0, -1}, {-1, 0}, {1, 0}};
        if (input >= IM_LUP && input <= IM_LRIGHT) {
            l.lx = k_way[input - IM_LUP][0] * pulse;
            l.ly = k_way[input - IM_LUP][1] * pulse;
        } else if (input >= IM_RUP && input <= IM_RRIGHT) {
            l.rx = k_way[input - IM_RUP][0] * pulse;
            l.ry = k_way[input - IM_RUP][1] * pulse;
        }
    }
    duke_back(&p, &l, (int)(w * ui_scale() + 0.5f));
    duke_parts(&p, &l, (int)(w * ui_scale() + 0.5f));
}
