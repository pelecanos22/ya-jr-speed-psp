/*  YA JR SPEED GAROTOS 2  -  versao PSP (PSP-3000 / CFW)
 *  Port em C (pspsdk + GU) do jogo web. Tudo procedural: sem texturas, EBOOT pequeno.
 *  Controles: X acelera | QUADRADO freia | O nitro | analogico/direcional dirige
 *             SELECT camera | START pausa | L/R olhar pra tras (garagem: troca piloto)
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psprtc.h>
#include <psppower.h>
#include <math.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include "tracks.h"
#include "net.h"

#ifndef GH_REPO
#define GH_REPO "USUARIO/REPOSITORIO"
#endif
#ifndef BUILD_ID
#define BUILD_ID "dev"
#endif

PSP_MODULE_INFO("YAJR Speed Garotos 2", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-2048);

#define SW 480
#define SH 272
#define PI 3.14159265f
#define STEP 6.0f
#define HALFW 10.95f          /* 6 faixas x 3.65 m / 2 */
#define RACE_FRAC 0.72f

/* ============================ utilidades ============================ */
static unsigned int __attribute__((aligned(16))) dlist[524288];
typedef struct { unsigned int c; float x, y, z; } V;
typedef struct { float x, y, z; } F3;

static inline unsigned RGB(int r, int g, int b) { return 0xFF000000u | (b << 16) | (g << 8) | r; }
static inline unsigned RGBA(int r, int g, int b, int a) { return (a << 24) | (b << 16) | (g << 8) | r; }
static inline unsigned HEX(unsigned h) { return RGB((h >> 16) & 255, (h >> 8) & 255, h & 255); }
static inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static unsigned shade(unsigned c, float k) {
    int r = (c & 255) * k, g = ((c >> 8) & 255) * k, b = ((c >> 16) & 255) * k;
    if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255;
    return (c & 0xFF000000u) | (b << 16) | (g << 8) | r;
}
static unsigned mix(unsigned a, unsigned b, float t) {
    int r = lerpf(a & 255, b & 255, t), g = lerpf((a >> 8) & 255, (b >> 8) & 255, t), bl = lerpf((a >> 16) & 255, (b >> 16) & 255, t);
    return RGB(r, g, bl);
}
static unsigned hash(unsigned x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }
static float frand(unsigned s) { return (hash(s) & 0xFFFF) / 65535.0f; }

/* ---------------- batch de vertices (3D) ---------------- */
static V *bv; static int bn, bcap;
static float xo, xy, xz, xc = 1, xs = 0;   /* transformacao do objeto: origem + yaw */
static void bstart(int cap) { bv = (V *)sceGuGetMemory(cap * sizeof(V)); bn = 0; bcap = cap; }
static void bflush(void) {
    if (bn) sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, bn, 0, bv);
    bn = 0;
}
static void setxf(float ox, float oy, float oz, float yaw) { xo = ox; xy = oy; xz = oz; xc = cosf(yaw); xs = sinf(yaw); }
static inline void pv(unsigned c, float x, float y, float z) {
    if (bn >= bcap) return;
    V *v = &bv[bn++]; v->c = c;
    v->x = xo + x * xc + z * xs; v->y = xy + y; v->z = xz + z * xc - x * xs;
}
static void tri(unsigned c, F3 a, F3 b, F3 d) { pv(c, a.x, a.y, a.z); pv(c, b.x, b.y, b.z); pv(c, d.x, d.y, d.z); }
static void quadc(unsigned c, F3 a, F3 b, F3 d, F3 e) { tri(c, a, b, d); tri(c, a, d, e); }
static void quad4(unsigned c0, F3 a, unsigned c1, F3 b, unsigned c2, F3 d, unsigned c3, F3 e) {
    pv(c0, a.x, a.y, a.z); pv(c1, b.x, b.y, b.z); pv(c2, d.x, d.y, d.z);
    pv(c0, a.x, a.y, a.z); pv(c2, d.x, d.y, d.z); pv(c3, e.x, e.y, e.z);
}
/* hexaedro generico: p[8] (i = x + 2y + 4z), cores das faces -x +x -y +y -z +z */
static void hexa(const F3 *p, const unsigned *c) {
    quadc(c[0], p[0], p[2], p[6], p[4]);
    quadc(c[1], p[1], p[5], p[7], p[3]);
    quadc(c[3], p[2], p[3], p[7], p[6]);
    quadc(c[4], p[0], p[1], p[3], p[2]);
    quadc(c[5], p[4], p[6], p[7], p[5]);
}
static void box(float cx, float cy, float cz, float sx, float sy, float sz, unsigned col) {
    F3 p[8]; float hx = sx / 2, hz = sz / 2;
    for (int i = 0; i < 8; i++) { p[i].x = cx + ((i & 1) ? hx : -hx); p[i].y = cy + ((i & 2) ? sy : 0); p[i].z = cz + ((i & 4) ? hz : -hz); }
    unsigned c[6] = { shade(col, .70f), shade(col, .55f), 0, col, shade(col, .62f), shade(col, .80f) };
    hexa(p, c);
}
static void cone(float cx, float cy, float cz, float r, float h, int n, unsigned col) {
    for (int i = 0; i < n; i++) {
        float a0 = i * 2 * PI / n, a1 = (i + 1) * 2 * PI / n;
        F3 t = { cx, cy + h, cz }, b0 = { cx + cosf(a0) * r, cy, cz + sinf(a0) * r }, b1 = { cx + cosf(a1) * r, cy, cz + sinf(a1) * r };
        tri(shade(col, .55f + .45f * (0.5f + 0.5f * cosf(a0 + 1.2f))), b0, t, b1);
    }
}

/* ---------------- 2D ---------------- */
static void rect(float x, float y, float w, float h, unsigned c) {
    V *v = (V *)sceGuGetMemory(2 * sizeof(V));
    v[0].c = c; v[0].x = x; v[0].y = y; v[0].z = 0; v[1].c = c; v[1].x = x + w; v[1].y = y + h; v[1].z = 0;
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
}
static void grad(float x, float y, float w, float h, unsigned top, unsigned bot) {
    V *v = (V *)sceGuGetMemory(6 * sizeof(V));
    float X[6] = { x, x + w, x + w, x, x + w, x }, Y[6] = { y, y, y + h, y, y + h, y + h };
    for (int i = 0; i < 6; i++) { v[i].c = (Y[i] == y) ? top : bot; v[i].x = X[i]; v[i].y = Y[i]; v[i].z = 0; }
    sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 6, 0, v);
}
static void gradh(float x, float y, float w, float h, unsigned l, unsigned r) {
    V *v = (V *)sceGuGetMemory(6 * sizeof(V));
    float X[6] = { x, x + w, x + w, x, x + w, x }, Y[6] = { y, y, y + h, y, y + h, y + h };
    for (int i = 0; i < 6; i++) { v[i].c = (X[i] == x) ? l : r; v[i].x = X[i]; v[i].y = Y[i]; v[i].z = 0; }
    sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 6, 0, v);
}
static void frame(float x, float y, float w, float h, unsigned c) {
    rect(x, y, w, 1, c); rect(x, y + h - 1, w, 1, c); rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c);
}
static void panel(float x, float y, float w, float h) {
    rect(x, y, w, h, RGBA(13, 20, 34, 228));
    rect(x, y, w, 2, RGB(230, 32, 50));
    frame(x, y, w, h, RGBA(52, 64, 88, 220));
}
/* ---------------- texto: atlas Inter Bold em 3 tamanhos (S/M/L) ---------------- */
#include "font_glyphs.h"
extern const unsigned char font_s[], font_m[], font_l[];
#define AL 0
#define AC 1
#define AR 2
typedef struct { const Glyph *g; int n; float size; const unsigned char *tex; int w, h; } Font;
static const Font FONTS[3] = {
    { GLY_S, NGLY_S, FS_S, font_s, 256, 128 },
    { GLY_M, NGLY_M, FS_M, font_m, 512, 128 },
    { GLY_L, NGLY_L, FS_L, font_l, 512, 512 },
};
static const Font *fnt_for(float px) { return px < 10.8f ? &FONTS[0] : px < 26.f ? &FONTS[1] : &FONTS[2]; }
static float g_ls = 0;   /* espacamento extra entre letras (px) */
/* modo 2D (through): UV em TEXELS inteiros de 16 bits (formato usado pelo exemplo oficial blit do pspsdk) */
typedef struct { unsigned short u, v; unsigned c; float x, y, z; } TV;
static const Glyph *gfind(const Font *f, unsigned cp) {
    int lo = 0, hi = f->n - 1;
    while (lo <= hi) { int m = (lo + hi) / 2; if (f->g[m].cp == cp) return &f->g[m]; if (f->g[m].cp < cp) lo = m + 1; else hi = m - 1; }
    if (cp != '?') return gfind(f, '?');
    return 0;
}
static unsigned u8next(const unsigned char **p) {
    unsigned c = *(*p)++;
    if (c < 0x80) return c;
    if ((c & 0xE0) == 0xC0) { unsigned d = *(*p) ? *(*p)++ : 0; return ((c & 31) << 6) | (d & 63); }
    if ((c & 0xF0) == 0xE0) { unsigned d = *(*p) ? *(*p)++ : 0, e = (d && *(*p)) ? *(*p)++ : 0; return ((c & 15) << 12) | ((d & 63) << 6) | (e & 63); }
    for (int i = 0; i < 3 && **p; i++) (*p)++;
    return '?';
}
static float tw(const char *s, float px) {
    const Font *f = fnt_for(px); float sc = px / f->size, w = 0; const unsigned char *p = (const unsigned char *)s; int n = 0;
    while (*p) { const Glyph *g = gfind(f, u8next(&p)); if (g) { w += g->adv * sc + g_ls; n++; } }
    return w - (n ? g_ls : 0);
}
static void txt_pass(const Font *f, float x, float y, float px, unsigned col, int it, const char *s) {
    float sc = px / f->size; int n = strlen(s); if (!n) return;
    TV *v = (TV *)sceGuGetMemory(6 * n * sizeof(TV)); int k = 0; const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        const Glyph *g = gfind(f, u8next(&p)); if (!g) continue;
        if (g->w > 1) {
            float x0 = x + g->xo * sc, y0 = y + g->yo * sc, x1 = x0 + g->w * sc, y1 = y0 + g->h * sc;
            unsigned short u0 = g->x, v0 = g->y, u1 = g->x + g->w, v1 = g->y + g->h;
            float st = it ? (y - y0) * .2f : 0, sb = it ? (y - y1) * .2f : 0;
            TV a = { u0, v0, col, x0 + st, y0, 0 }, b = { u1, v0, col, x1 + st, y0, 0 }, c = { u1, v1, col, x1 + sb, y1, 0 }, d = { u0, v1, col, x0 + sb, y1, 0 };
            v[k++] = a; v[k++] = b; v[k++] = c; v[k++] = a; v[k++] = c; v[k++] = d;
        }
        x += g->adv * sc + g_ls;
    }
    if (k) sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, k, 0, v);
}
/* flags: 1 = italico, 2 = sem sombra */
static void T(float x, float y, float px, unsigned col, int align, int fl, const char *s) {
    const Font *f = fnt_for(px);
    float w = tw(s, px); if (align == AC) x -= w / 2; else if (align == AR) x -= w;
    sceGuEnable(GU_TEXTURE_2D); sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexMode(GU_PSM_4444, 0, 0, 0); sceGuTexImage(0, f->w, f->h, f->w, f->tex);
    sceGuTexScale(1.0f, 1.0f); sceGuTexOffset(0.0f, 0.0f);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA); sceGuTexFilter(GU_LINEAR, GU_LINEAR); sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    if (!(fl & 2) && px >= 9) { unsigned a = (col >> 24) * 150 / 255; txt_pass(f, x + 1, y + 1, px, (a << 24), fl & 1, s); }
    txt_pass(f, x, y, px, col, fl & 1, s);
    sceGuDisable(GU_TEXTURE_2D);
}
static void txt(float x, float y, float sz, unsigned col, int align, const char *s) { T(x, y, sz * 14.f, col, align, 0, s); }
static void txtf(float x, float y, float sz, unsigned col, int align, const char *fmt, ...) {
    char b[160]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); txt(x, y, sz, col, align, b);
}
static void Tf(float x, float y, float px, unsigned col, int align, int fl, const char *fmt, ...) {
    char b[160]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); T(x, y, px, col, align, fl, b);
}
static void T_fit(float x, float y, float px, unsigned col, int fl, float maxw, const char *s) {
    char b[200]; strncpy(b, s, 199); b[199] = 0;
    while (tw(b, px) > maxw && strlen(b) > 3) { int n = strlen(b) - 1; while (n > 0 && (b[n] & 0xC0) == 0x80) n--; b[n] = 0; }
    if (strcmp(b, s) && strlen(b) > 3) { b[strlen(b) - 3] = 0; strcat(b, "..."); }
    T(x, y, px, col, AL, fl, b);
}
#define RED RGB(230, 32, 50)
#define A_(c, a) (((c) & 0x00FFFFFFu) | ((unsigned)(a) << 24))
static void tri2d(float x, float y, float s, unsigned c) {
    V *v = (V *)sceGuGetMemory(3 * sizeof(V));
    v[0].c = v[1].c = v[2].c = c; v[0].x = x; v[0].y = y - s; v[1].x = x; v[1].y = y + s; v[2].x = x + s * 1.5f; v[2].y = y; v[0].z = v[1].z = v[2].z = 0;
    sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 3, 0, v);
}
static void ring2d(float cx, float cy, float r, unsigned c) {
    V *v = (V *)sceGuGetMemory(25 * sizeof(V));
    for (int i = 0; i < 25; i++) { v[i].c = c; v[i].z = 0; v[i].x = cx + cosf(i * PI / 12) * r; v[i].y = cy + sinf(i * PI / 12) * r; }
    sceGuDrawArray(GU_LINE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 25, 0, v);
}
/* botao no estilo do jogo: vermelho degrade quando selecionado */
static void btn(float x, float y, float w, float h, int sel, int focus) {
    if (sel) { grad(x, y, w, h, RGB(255, 70, 86), RGB(184, 16, 36)); frame(x, y, w, h, focus ? RGB(255, 190, 196) : RGB(255, 120, 130)); }
    else { rect(x, y, w, h, RGB(31, 42, 61)); frame(x, y, w, h, focus ? RGB(200, 70, 84) : RGB(112, 28, 40)); }
}
static void mode2d(void) {
    sceGuDisable(GU_DEPTH_TEST); sceGuDisable(GU_FOG); sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}
static void mode3d(void) {
    sceGuEnable(GU_DEPTH_TEST); sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_BLEND);
}

/* ============================ dados do jogo ============================ */
typedef struct { const char *id, *name; int price; unsigned c1, c2; float top, acc, grip, drag; const char *desc; int kind; } Car;
static const Car CARS[8] = {
    { "gtr", "NISSAN SKYLINE GT-R", 0, 0x00e5ff, 0xff2a85, 54, 2.35f, .935f, .985f, "TURBO AWD · DRIFT EQUILIBRADO", 0 },
    { "hachi", "AUDI R8", 500, 0xf8fafc, 0xef4444, 56, 2.55f, .925f, .982f, "LEVE RWD · CURVAS ÁGEIS", 0 },
    { "jeep", "JEEP RENEGADE", 900, 0xf4f4f4, 0x111827, 62, 2.22f, .942f, .986f, "SUV 4X4 · TORQUE FORTE", 1 },
    { "supra", "SUPRA MK4", 1400, 0xff2a85, 0x00f0ff, 65, 2.38f, .932f, .984f, "MOTOR BI-TURBO", 0 },
    { "evo", "MERCEDES 560 SEL", 2000, 0xb4b9c0, 0xfacc15, 68, 2.48f, .930f, .985f, "SEDAN DE LUXO · V8 · ESTÁVEL", 3 },
    { "van", "VAN EXPRESS", 1100, 0x975fff, 0xf9d675, 55, 2.18f, .94f, .986f, "VAN ESPORTIVA · CABINE ALTA", 2 },
    { "moto", "KAWASAKI NINJA H2", 1600, 0xff573b, 0xf0faff, 66, 2.6f, .926f, .984f, "MOTO ESPORTIVA · DUAS RODAS", 4 },
    { "ferrari", "FERRARI F12", 1800, 0xe0121b, 0xffd23f, 67, 2.5f, .93f, .985f, "V12 ASPIRADO · 740 CV", 5 },
};
typedef struct { const char *name, *desc; float steer, acc, nitro, rech; } Pilot;
static const Pilot PILOTS[3] = {
    { "YA JR", "+10% esterço e +35% recarga de nitro", 1.10f, 1.03f, 1.06f, 1.35f },
    { "Lamão", "+12% aceleração e +10% impulso de nitro", .98f, 1.12f, 1.10f, 1.00f },
    { "Adelmo", "+7% esterço, +6% aceleração, +12% recarga", 1.07f, 1.06f, 1.04f, 1.12f },
};
typedef struct { const char *n; float pow, acc, top, hand; int cost; } Part;
static const Part PARTS[9] = {
    { "TURBINA", .035f, .016f, .016f, 0, 80 }, { "CHIP TUNING", .025f, .012f, 0, 0, 65 },
    { "PISTÕES", .030f, .013f, .012f, 0, 70 }, { "ESCAPAMENTO", .020f, .010f, .010f, 0, 55 },
    { "VIRABREQUIM", .025f, .014f, .012f, 0, 75 }, { "EMBREAGEM", 0, .022f, 0, 0, 60 },
    { "DIFERENCIAL", 0, .008f, 0, .025f, 65 }, { "CAIXA DE CÂMBIO", 0, .020f, .0167f, 0, 90 },
    { "AMORTECEDORES", 0, 0, 0, .030f, 60 },
};
static const unsigned PAINTS[18] = { 0x9a9a9a, 0x6fa04a, 0xb8412b, 0x5a0a12, 0x6a4a36, 0x59606f, 0xff9810, 0xd9d9d0, 0xf2d45c, 0x16161a, 0xe0121b, 0x8a857c, 0x5a2db0, 0xa8d815, 0x157b8c, 0xe8691c, 0x1d4ed8, 0xec4899 };

typedef struct { const char *name, *desc; int theme; } TrackInfo;
static const TrackInfo TRI[7] = {
    { "BR-116 Noturna", "Rodovia sem fim sob as luzes da cidade: retas enormes e curvas abertas.", 0 },
    { "BR-101 Litoral", "A estrada da costa, com retas intermináveis e curvas largas à beira-mar.", 1 },
    { "BR-381 Distrito Industrial", "Rodovia de carga entre fábricas e galpões, curvas suaves.", 2 },
    { "BR-040 Cânion do Sol", "Retas imensas entre paredões e curvas longas sob o sol do deserto.", 3 },
    { "BR-277 Serra Glacial", "Uma serra longa e gelada, com curvas amplas junto a picos nevados.", 4 },
    { "BR-376 Mata Esmeralda", "A rodovia corta a floresta em retas e curvas suaves.", 5 },
    { "BR-232 Serra da Ferradura", "Circuito de montanha com ferraduras e curvas encadeadas.", 4 },
};
/* tema: topo do ceu, horizonte/neblina, chao, rocha, destaque, nome */
typedef struct { unsigned sky, hor, gnd, rock, acc; float sunx; } Theme;
static const Theme TH[6] = {
    { 0x151e3f, 0x2a3a66, 0x1a2338, 0x303d57, 0x65e4ff, .2f },   /* urbano noturno */
    { 0x5aa0d8, 0xf2b58a, 0xd9c38a, 0x536871, 0xf9cc79, .6f },   /* litoral */
    { 0x493657, 0xb07a6a, 0x4b4449, 0x554658, 0xffa46b, .4f },   /* industrial */
    { 0xc2704a, 0xe8a06e, 0xb98050, 0xa65f43, 0xffbd63, .7f },   /* deserto */
    { 0x5f86b0, 0xc79c8e, 0x8b9db2, 0x526980, 0xbceeff, .3f },   /* montanhas */
    { 0x2e6a60, 0x8a9a70, 0x2f5a35, 0x1d4e3b, 0xb2f4ad, .5f },   /* floresta */
};

/* ============================ save ============================ */
typedef struct {
    unsigned magic; int coins, sel, unlocked, pilot, autoupd, camfp;
    unsigned ups[8]; int paint[8]; float best[7]; int races;
} Save;
static Save sv;
static char gdir[256];
static void save_defaults(void) {
    memset(&sv, 0, sizeof sv);
    sv.magic = 0x59414A52; sv.coins = 500; sv.sel = 4; sv.unlocked = 1 << 4; sv.autoupd = 1;
    for (int i = 0; i < 8; i++) sv.paint[i] = -1;
}
static void save_load(void) {
    char p[300]; snprintf(p, sizeof p, "%ssave.dat", gdir);
    SceUID f = sceIoOpen(p, PSP_O_RDONLY, 0); Save t;
    save_defaults();
    if (f >= 0) { if (sceIoRead(f, &t, sizeof t) == sizeof t && t.magic == 0x59414A52) sv = t; sceIoClose(f); }
}
static void save_write(void) {
    char p[300]; snprintf(p, sizeof p, "%ssave.dat", gdir);
    SceUID f = sceIoOpen(p, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (f >= 0) { sceIoWrite(f, &sv, sizeof sv); sceIoClose(f); }
}

/* efetivos do carro (upgrades + piloto) */
typedef struct { float top, acc, steer, grip, nitro, rech; } Eff;
static Eff eff(int car) {
    float p = 0, a = 0, t = 0, h = 0;
    for (int i = 0; i < 9; i++) if (sv.ups[car] & (1u << i)) { p += PARTS[i].pow; a += PARTS[i].acc; t += PARTS[i].top; h += PARTS[i].hand; }
    const Car *c = &CARS[car]; const Pilot *pl = &PILOTS[sv.pilot];
    Eff e = { c->top * (1 + t + p * .5f), c->acc * (1 + a + p) * pl->acc, pl->steer * (1 + h), c->grip, pl->nitro, pl->rech };
    return e;
}

/* ============================ pista ============================ */
typedef struct { float x, z, tx, tz; } Pt;
static Pt TP[1500]; static int TN; static float TLEN; static int curTrack = 0;
static void track_load(int t) {
    curTrack = t; TN = TRACKDATA[t].n; TLEN = TN * STEP;
    const float *p = TRACKDATA[t].p;
    for (int i = 0; i < TN; i++) { TP[i].x = p[i * 2]; TP[i].z = p[i * 2 + 1]; }
    for (int i = 0; i < TN; i++) {
        float dx = TP[(i + 1) % TN].x - TP[(i + TN - 1) % TN].x, dz = TP[(i + 1) % TN].z - TP[(i + TN - 1) % TN].z, l = sqrtf(dx * dx + dz * dz);
        TP[i].tx = dx / l; TP[i].tz = dz / l;
    }
}
static inline int wrapi(int i) { i %= TN; return i < 0 ? i + TN : i; }
static void track_at(float s, float lat, float *x, float *z, float *tx, float *tz) {
    float f = s / STEP; int i = (int)floorf(f); float u = f - i; i = wrapi(i);
    Pt *a = &TP[i], *b = &TP[wrapi(i + 1)];
    float cx = lerpf(a->x, b->x, u), cz = lerpf(a->z, b->z, u);
    float ttx = lerpf(a->tx, b->tx, u), ttz = lerpf(a->tz, b->tz, u), l = sqrtf(ttx * ttx + ttz * ttz);
    ttx /= l; ttz /= l;
    *x = cx + ttz * lat; *z = cz - ttx * lat;   /* direita = (tz,-tx) */
    if (tx) { *tx = ttx; *tz = ttz; }
}
/* localiza posicao (s continuo perto de hint) e lateral */
static float track_loc(float px, float pz, int hint, float *lat, int *idx) {
    int best = hint; float bd = 1e18f;
    for (int k = -5; k <= 14; k++) {
        int i = wrapi(hint + k); float dx = px - TP[i].x, dz = pz - TP[i].z, d = dx * dx + dz * dz;
        if (d < bd) { bd = d; best = i; }
    }
    Pt *a = &TP[best]; float dx = px - a->x, dz = pz - a->z;
    float along = dx * a->tx + dz * a->tz;
    *lat = dx * a->tz - dz * a->tx; *idx = best;
    return best * STEP + along;
}


/* ============================ modelos 3D reais (assets_cars.bin) ============================ */
extern const unsigned char assets_cars[]; extern const unsigned char assets_cars_end[];
typedef struct { int nv, ni; const void *v; const unsigned short *idx; } Mesh;
typedef struct { int ok; float wr, wc[4][3]; int nw, rim; Mesh m[2][5]; Mesh wh[2]; } CarAsset;
static CarAsset CA[8];
enum { C_PAINT, C_SOLID, C_GLASS, C_LIGHT, C_TAIL };
static const float REARZ[8] = { -2.25f, -2.22f, -2.15f, -2.15f, -2.6f, -2.3f, -1.56f, -2.3f };
static const unsigned char *rd_mesh(const unsigned char *p, Mesh *m) {
    unsigned nv = *(const unsigned *)p, ni = *(const unsigned *)(p + 4); p += 8;
    m->nv = nv; m->ni = ni; m->v = p; p += nv * 20; m->idx = (const unsigned short *)p; p += ni * 2; if ((ni * 2) & 3) p += 2; return p;
}
static void assets_init(void) {
    const unsigned char *d = assets_cars; unsigned n = *(const unsigned *)(d + 4); const unsigned char *base = d + 8 + n * 16;
    if (memcmp(d, "YJC1", 4) != 0) return;
    for (unsigned i = 0; i < n; i++) {
        const unsigned char *e = d + 8 + i * 16; char nm[9] = { 0 }; memcpy(nm, e, 8); unsigned off = *(const unsigned *)(e + 8);
        int ci = -1; for (int k = 0; k < 8; k++) if (strcmp(nm, CARS[k].id) == 0) ci = k;
        if (ci < 0) continue;
        const unsigned char *p = base + off; CarAsset *a = &CA[ci];
        memcpy(&a->wr, p + 8, 4); memcpy(a->wc, p + 12, 48); a->nw = p[60]; a->rim = (signed char)p[61]; p += 64;
        for (int lod = 0; lod < 2; lod++) for (int k = 0; k < 5; k++) p = rd_mesh(p, &a->m[lod][k]);
        p = rd_mesh(p, &a->wh[0]); p = rd_mesh(p, &a->wh[1]); a->ok = 1;
    }
    sceKernelDcacheWritebackAll();
}
static void light_set(unsigned amb, unsigned dif) {
    ScePspFVector3 d = { .35f, .85f, .4f };
    sceGuEnable(GU_LIGHTING); sceGuEnable(GU_LIGHT0); sceGuLight(0, GU_DIRECTIONAL, GU_DIFFUSE, &d);
    sceGuLightColor(0, GU_DIFFUSE, dif); sceGuColorMaterial(GU_AMBIENT | GU_DIFFUSE); sceGuAmbient(amb);
}
static void gmesh(const Mesh *m) {
    if (m->ni) sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_NORMAL_8BIT | GU_VERTEX_32BITF | GU_INDEX_16BIT | GU_TRANSFORM_3D, m->ni, m->idx, m->v);
}
static void model_xf(float x, float z, float yaw) {
    ScePspFVector3 v = { x, 0, z };
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity(); sceGumTranslate(&v); sceGumRotateY(yaw);
}
static void model_reset(void) { sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity(); sceGumUpdateMatrix(); sceGuDisable(GU_LIGHTING); sceGuDisable(GU_LIGHT0); }
static unsigned scl(unsigned c, float k) { int r = (c & 255) * k, g = ((c >> 8) & 255) * k, b = ((c >> 16) & 255) * k; if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255; return 0xFF000000u | (b << 16) | (g << 8) | r; }
static void draw_car_asset(int ci, float x, float z, float yaw, int lod, unsigned paint, int brake, int boost, float wang, float steer, float t) {
    CarAsset *a = &CA[ci];
    /* corpo */
    model_xf(x, z, yaw);
    light_set(RGB(100, 102, 112), RGB(235, 228, 215)); gmesh(&a->m[lod][C_SOLID]);
    light_set(scl(paint, .42f), scl(paint, 1.05f)); gmesh(&a->m[lod][C_PAINT]);
    /* rodas */
    light_set(RGB(100, 102, 112), RGB(235, 228, 215));
    for (int i = 0; i < a->nw; i++) {
        float *c = a->wc[i]; ScePspFVector3 tv = { c[0], c[1], c[2] }, mv = { -1, 1, 1 };
        model_xf(x, z, yaw); sceGumTranslate(&tv);
        if (c[2] > 0 && a->nw == 4) sceGumRotateY(steer * .5f);
        sceGumRotateX(wang);
        if (a->rim && ((c[0] > 0) != (a->rim > 0)) && c[0] != 0) sceGumScale(&mv);
        gmesh(&a->wh[lod]);
    }
    /* luzes proprias */
    model_xf(x, z, yaw);
    light_set(RGB(255, 246, 205), 0xFF000000); gmesh(&a->m[lod][C_LIGHT]);
    light_set(brake ? RGB(255, 36, 36) : RGB(128, 8, 12), 0xFF000000); gmesh(&a->m[lod][C_TAIL]);
    /* vidros translucidos */
    sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0x909090, 0x6f6f6f);
    light_set(RGB(26, 38, 58), RGB(70, 80, 100)); gmesh(&a->m[lod][C_GLASS]);
    sceGuDisable(GU_BLEND);
    model_reset();
    /* chama do nitro */
    if (boost) {
        float fl = 1.5f + .6f * sinf(t * 70), rz = REARZ[ci]; float sx = (ci == 6) ? 0 : .5f;
        mode3d(); bstart(40); setxf(x, 0, z, yaw);
        for (int s = -1; s <= 1; s += 2) {
            if (ci == 6 && s == 1) continue;
            float cx = s * sx; F3 a0 = { cx - .13f, .5f, rz }, a1 = { cx + .13f, .5f, rz }, tp = { cx, .5f, rz - fl }, a2 = { cx, .62f, rz }, a3 = { cx, .38f, rz };
            tri(RGB(120, 190, 255), a0, tp, a1); tri(RGB(255, 190, 70), a2, tp, a3);
        }
        bflush();
    }
}

/* ============================ carro (modelo) ============================ */
static void car_model(int ci, unsigned body, unsigned acc, int braking, int boost, float wheel, float t) {
    const Car *c = &CARS[ci]; int k = c->kind;
    unsigned glass = RGB(18, 28, 48), dark = RGB(22, 22, 26), tire = RGB(14, 14, 16);
    float w = 1.9f, l = 4.5f, bh = .55f, by = .32f, cb = .5f, cl = 2.0f, cz = -.25f, cw = .74f;
    switch (k) {
    case 0: w = 1.95f; l = 4.55f; bh = .5f; cb = .46f; cl = 1.9f; cz = -.2f; break;
    case 1: w = 1.9f; l = 4.2f; bh = .75f; by = .5f; cb = .78f; cl = 2.5f; cz = -.35f; cw = .86f; break;
    case 2: w = 1.95f; l = 4.8f; bh = .7f; by = .45f; cb = 1.0f; cl = 3.4f; cz = -.3f; cw = .92f; break;
    case 3: w = 1.9f; l = 5.0f; bh = .6f; cb = .5f; cl = 2.5f; cz = -.5f; break;
    case 4: w = .5f; l = 2.1f; bh = .5f; cb = .35f; cl = .9f; cz = -.2f; cw = .22f; break;
    case 5: w = 2.0f; l = 4.75f; bh = .46f; cb = .42f; cl = 1.7f; cz = -.55f; break;
    }
    float hl = l / 2, hw = w / 2, y0 = by, y1 = by + bh;
    /* sombra */
    setxf(xo, xy, xz, atan2f(xs, xc));
    float R = (k == 4) ? .34f : .34f; (void)R;
    /* chassi (afunilado na frente) */
    { F3 p[8] = { {-hw, y0, -hl}, {hw, y0, -hl}, {-hw, y1, -hl}, {hw, y1, -hl}, {-hw * .86f, y0, hl}, {hw * .86f, y0, hl}, {-hw * .86f, y1 - .12f, hl}, {hw * .86f, y1 - .12f, hl} };
      unsigned cc[6] = { shade(body, .65f), shade(body, .5f), 0, shade(body, 1.05f), shade(body, .6f), shade(body, .8f) };
      hexa(p, cc); }
    /* cabine */
    { float x0 = hw * cw, x1 = hw * cw * .78f; float zb0 = cz - cl / 2, zb1 = cz + cl / 2, zt0 = zb0 + cl * .22f, zt1 = zb1 - cl * .30f;
      if (k == 1 || k == 2) { zt0 = zb0 + .12f; zt1 = zb1 - .22f; x1 = x0 * .92f; }
      F3 p[8] = { {-x0, y1, zb0}, {x0, y1, zb0}, {-x1, y1 + cb, zt0}, {x1, y1 + cb, zt0}, {-x0, y1, zb1}, {x0, y1, zb1}, {-x1, y1 + cb, zt1}, {x1, y1 + cb, zt1} };
      unsigned cc[6] = { glass, glass, 0, (k == 2 ? body : shade(body, .98f)), glass, glass };
      hexa(p, cc); }
    /* faixa de acento no capô / teto */
    if (k != 4) { box(0, y1 + .005f, hl * .55f, .34f, .01f, hl * .8f, acc); }
    /* rodas */
    float wr = (k == 4) ? .36f : (k == 1 || k == 2) ? .4f : .34f, wx = (k == 4) ? 0 : hw - .12f, wz = hl - .75f;
    for (int s = -1; s <= 1; s += 2) for (int e = -1; e <= 1; e += 2) {
        if (k == 4 && s == 1) continue;
        float a = wheel, cy = wr, cz2 = e * wz;
        if (k == 4) wx = 0;
        float ww = (k == 4) ? .22f : .3f;
        /* pneu girando: 6 aros */
        for (int q = 0; q < 3; q++) {
            float aa = a + q * PI / 3, ca = cosf(aa), sa = sinf(aa);
            float ey = ca * wr, ez = sa * wr;
            F3 p[8]; int i2 = 0;
            for (int z = 0; z < 2; z++) for (int y = 0; y < 2; y++) for (int x = 0; x < 2; x++, i2++) {
                float lx = (x ? ww / 2 : -ww / 2), ly = (y ? 1 : -1) * wr * .35f, lz = (z ? 1 : -1) * wr;
                (void)ey; (void)ez;
                p[(x) + 2 * y + 4 * z].x = s * wx + lx; p[(x) + 2 * y + 4 * z].y = cy + ca * ly - sa * lz; p[(x) + 2 * y + 4 * z].z = cz2 + sa * ly + ca * lz;
            }
            unsigned tc[6] = { tire, tire, tire, shade(tire, 1.8f), tire, tire };
            hexa(p, tc);
        }
        if (k != 4) box(s * (wx + .16f), cy, cz2, .02f, wr * .9f, wr * .9f, RGB(170, 175, 185));
    }
    /* lanternas e faróis */
    unsigned tl = braking ? RGB(255, 40, 40) : RGB(150, 12, 18);
    if (k == 4) { box(0, y0 + .25f, -hl + .02f, .22f, .08f, .04f, tl); box(0, y0 + .3f, hl - .02f, .2f, .1f, .05f, RGB(255, 245, 200)); }
    else {
        box(-hw * .6f, y0 + bh * .55f, -hl - .01f, .55f, .1f, .04f, tl); box(hw * .6f, y0 + bh * .55f, -hl - .01f, .55f, .1f, .04f, tl);
        box(-hw * .6f, y0 + bh * .6f, hl * .98f, .45f, .09f, .04f, RGB(255, 250, 215)); box(hw * .6f, y0 + bh * .6f, hl * .98f, .45f, .09f, .04f, RGB(255, 250, 215));
    }
    /* aerofólio */
    if (k == 0 || k == 5) {
        box(-hw * .75f, y1 + .02f, -hl + .35f, .06f, .3f, .1f, dark); box(hw * .75f, y1 + .02f, -hl + .35f, .06f, .3f, .1f, dark);
        box(0, y1 + .32f, -hl + .35f, w * .98f, .06f, .5f, acc);
    }
    /* neon sob o carro */
    if (k != 4) box(0, .06f, 0, w * .9f, .02f, l * .85f, shade(acc, .9f));
    /* chama do nitro */
    if (boost) {
        float fl = 1.4f + .5f * sinf(t * 70);
        for (int s = -1; s <= 1; s += 2) {
            if (k == 4 && s == 1) continue;
            F3 a0 = { s * hw * .45f * (k == 4 ? 0 : 1) - .12f, y0 + .3f, -hl }, a1 = { s * hw * .45f * (k == 4 ? 0 : 1) + .12f, y0 + .3f, -hl }, tp = { s * hw * .45f * (k == 4 ? 0 : 1), y0 + .3f, -hl - fl };
            F3 a2 = { a0.x + .12f, y0 + .42f, -hl }, a3 = { a0.x + .12f, y0 + .18f, -hl };
            tri(RGB(120, 190, 255), a0, tp, a1);
            tri(RGB(255, 190, 70), a2, tp, a3);
        }
    }
}

/* ============================ estado da corrida ============================ */
typedef struct { float s, lat, v, tlat; int car; float skill; float wheel; int fin; } Rival;
#define NR 5
static Rival rv[NR];
static int theme = 0;
static float px, pz, pyaw, pspd, pvlat, plat, pdist, psS0, pwheel, pbest, psExact;
static int pidx, pcar;
static float nitroAmt, steerS, camShake, spark;
static int boosting, braking, camfp, rank_now, paused;
static float raceT, cdown, raceLen;
static int raceState; /* 0 contagem, 1 correndo, 2 fim */
static int resRank; static float resTime; static int resCoins, resNew;
static float sceneT;

static int diffSel = 1;
static void race_init(void) {
    track_load(curTrack); theme = TRI[curTrack].theme;
    raceLen = TLEN * RACE_FRAC; pcar = sv.sel;
    pdist = 0; psS0 = 3 * STEP; pidx = 3; pspd = 0; pvlat = 0; pwheel = 0;
    float tx, tz; track_at(psS0, 3.65f * .5f, &px, &pz, &tx, &tz);
    pyaw = atan2f(tx, tz); { float l0; int i0; psExact = track_loc(px, pz, pidx, &l0, &i0); plat = l0; pidx = i0; }
    nitroAmt = 100; boosting = braking = 0; steerS = 0; camShake = spark = 0;
    raceT = 0; cdown = 3.9f; raceState = 0; paused = 0; rank_now = 6;
    int pick = 0;
    for (int i = 0; i < NR; i++) {
        { unsigned h0 = hash(i * 977 + curTrack * 31 + sv.races * 13); int tries = 0, ok;
          do { pick = (int)((h0 + tries++) % 8); ok = (pick != pcar); for (int j = 0; j < i; j++) if (rv[j].car == pick) ok = 0; } while (!ok && tries < 32);
          if (!ok) pick = (pcar + 1 + i) % 8; }
        rv[i].car = pick; rv[i].fin = 0;
        int row = i / 2 + 1; rv[i].s = psS0 + (i % 2 ? -1 : 1) * 0 + 5.0f * (row) * ((i & 1) ? -1 : 1) + 8.0f;
        rv[i].s = psS0 + 6.0f + 7.0f * (i + 1) * 0.0f + (i - 2) * 7.0f;
        rv[i].lat = -3.65f * 2.5f + 3.65f * (i % 6) + 0.0f; rv[i].tlat = rv[i].lat; rv[i].v = 0;
        rv[i].skill = (.89f + .15f * frand(i * 71 + sv.races * 5 + curTrack)) * ((const float[4]){ .88f, 1.f, 1.06f, 1.12f })[diffSel]; rv[i].wheel = 0;
    }
    rv[0].lat = rv[0].tlat = -3.65f * 2.5f; rv[1].lat = rv[1].tlat = -3.65f * 1.5f; rv[2].lat = rv[2].tlat = -3.65f * .5f;
    rv[3].lat = rv[3].tlat = 3.65f * 1.5f; rv[4].lat = rv[4].tlat = 3.65f * 2.5f;
    rv[0].s = psS0 + 12; rv[1].s = psS0 + 6; rv[2].s = psS0 + 12; rv[3].s = psS0 + 6; rv[4].s = psS0 + 12;
    pbest = sv.best[curTrack];
    sceneT = 0;
}

static float curvature(float s) {
    float a, b, c, d; track_at(s, 0, &a, &b, &c, &d);
    float e, f, g, h; track_at(s + 60, 0, &e, &f, &g, &h);
    return fabsf(c * h - d * g);
}

static void car_to_road(float keep) {
    float tx, tz; track_at(psExact, 0, &px, &pz, &tx, &tz); pyaw = atan2f(tx, tz); pspd *= keep; pvlat = 0; plat = 0; steerS = 0;
}
static void race_update(float dt, SceCtrlData *pd, int *quit) {
    if (!(isfinite(px) && isfinite(pz) && isfinite(pspd) && isfinite(pyaw) && isfinite(pvlat))) { px = pz = pyaw = pspd = pvlat = 0; car_to_road(0); }
    if ((pd->Buttons & PSP_CTRL_TRIANGLE) && raceState == 1) car_to_road(.4f);
    float ax = (pd->Lx - 128) / 128.0f; if (fabsf(ax) < .12f) ax = 0;
    float st = ax;
    if (pd->Buttons & PSP_CTRL_LEFT) st = -1; if (pd->Buttons & PSP_CTRL_RIGHT) st = 1;
    steerS += (st - steerS) * clampf(dt * 9, 0, 1);
    int gas = (pd->Buttons & PSP_CTRL_CROSS) != 0, brk = (pd->Buttons & PSP_CTRL_SQUARE) != 0, nit = (pd->Buttons & PSP_CTRL_CIRCLE) != 0;
    Eff e = eff(pcar);
    sceneT += dt;
    if (raceState == 0) {
        cdown -= dt; gas = brk = nit = 0; if (cdown <= 0) { raceState = 1; cdown = 0; }
    }
    if (raceState == 2) { gas = 0; brk = 1; nit = 0; }
    /* nitro */
    boosting = nit && nitroAmt > 1 && pspd > 8 && !brk;
    if (boosting) nitroAmt -= 28 * dt; else nitroAmt = fminf(100, nitroAmt + (pspd > 5 ? 5.5f : 2) * e.rech * dt);
    if (nitroAmt < 0) nitroAmt = 0;
    float topE = e.top * (boosting ? 1.22f * e.nitro : 1.0f);
    int off = fabsf(plat) > HALFW + 1.2f;
    if (off) topE *= .55f;
    /* motor */
    float a0 = e.acc * 11.0f * (boosting ? 1.9f * e.nitro : 1.0f);
    if (gas) { float r = pspd / topE; if (r < 1) pspd += a0 * (1 - powf(r, 2.4f)) * dt; else pspd -= (pspd - topE) * 1.5f * dt; }
    else pspd -= (2.0f + pspd * .028f) * dt;
    braking = brk && pspd > 1;
    if (brk) { pspd -= 46 * dt; if (pspd < -9) pspd = -9; }
    if (!gas && pspd < 0 && !brk) pspd = fminf(0, pspd + 14 * dt);
    pspd -= pspd * pspd * .00016f * dt;
    if (off) pspd -= pspd * .6f * dt;
    /* direcao */
    float sp = fabsf(pspd);
    float yawRate = steerS * 1.75f * e.steer * clampf(sp / 9, 0, 1) * (1 - .62f * clampf((sp - 22) / 55, 0, 1)) * (pspd < 0 ? -1 : 1);
    pyaw += yawRate * dt;
    pvlat += -yawRate * pspd * .42f * dt;
    pvlat *= expf(-dt * (3.6f + (e.grip - .92f) * 90) * (brk ? .6f : 1));
    float fx = sinf(pyaw), fz = cosf(pyaw), rx = fz, rz = -fx;
    px += (fx * pspd + rx * pvlat) * dt; pz += (fz * pspd + rz * pvlat) * dt;
    pwheel += pspd * dt * 3.0f;
    /* posicao na pista */
    float lat; int idx; float s = track_loc(px, pz, pidx, &lat, &idx);
    float d = s - psExact; if (d > TLEN / 2) d -= TLEN; if (d < -TLEN / 2) d += TLEN;
    pdist += d; psExact = s; pidx = idx; plat = lat;
    /* mureta */
    float rail = HALFW + 3.4f;
    spark = fmaxf(0, spark - dt * 4);
    if (fabsf(plat) > rail) {
        float over = fabsf(plat) - rail, sg = plat > 0 ? 1.f : -1.f;
        px -= rx * sg * over; pz -= rz * sg * over; pvlat = -pvlat * .3f - sg * 1.5f * 0;
        pspd *= (1 - dt * 1.6f); camShake = fminf(1, camShake + .3f); spark = 1;
        float tx = TP[idx].tx, tz = TP[idx].tz, hd = atan2f(tx, tz), df = hd - pyaw;
        df = atan2f(sinf(df), cosf(df)); pyaw += df * clampf(dt * 3, 0, 1);
    }
    camShake = fmaxf(0, camShake - dt * 2.2f);
    /* rivais */
    int ahead = 0;
    for (int i = 0; i < NR; i++) {
        Rival *r = &rv[i];
        if (raceState == 0) { r->v = 0; continue; }
        const Car *c = &CARS[r->car];
        float cv = curvature(r->s + 20), vt = c->top * r->skill * (1 - clampf(cv * 9, 0, .32f));
        float rel = (r->s - psS0) - pdist; /* + : rival na frente */
        if (rel > 260) vt *= .93f; else if (rel < -220) vt *= 1.06f;
        if (r->fin) vt *= .6f;
        r->v += (vt - r->v) * clampf(dt * (.55f + .12f * c->acc), 0, 1);
        r->s += r->v * dt;
        if (frand((unsigned)(r->s / 90) * 7 + i * 131) > .62f) r->tlat = ((int)(frand((unsigned)(r->s / 90) * 13 + i) * 6) - 2.5f) * 3.65f;
        r->lat += clampf(r->tlat - r->lat, -3.2f * dt, 3.2f * dt);
        r->wheel += r->v * dt * 3;
        if (!r->fin && r->s - psS0 >= raceLen) r->fin = 1;
        /* colisao com jogador */
        float rx2, rz2; track_at(r->s, r->lat, &rx2, &rz2, NULL, NULL);
        float dx = rx2 - px, dz = rz2 - pz;
        float lon = dx * fx + dz * fz, lt = dx * rx + dz * rz;
        if (fabsf(lon) < 4.2f && fabsf(lt) < 2.05f && raceState != 2) {
            if (lon > 0) { pspd = fminf(pspd, r->v * .96f); pdist -= 0; px -= fx * (4.2f - lon) * .5f; pz -= fz * (4.2f - lon) * .5f; }
            else { pspd = fminf(topE, pspd + 1.5f); }
            float pushd = lt > 0 ? -1.f : 1.f; pvlat += pushd * 4.0f; camShake = fminf(1, camShake + .4f);
            r->lat -= pushd * .3f;
        }
        if ((r->s - psS0) > pdist) ahead++;
    }
    rank_now = 1 + ahead;
    if (raceState == 1) raceT += dt;
    if (raceState == 1 && pdist >= raceLen) {
        raceState = 2; resRank = rank_now; resTime = raceT;
        static const int pay[6] = { 400, 260, 180, 120, 80, 50 };
        resCoins = pay[resRank - 1] + (int)(raceLen / 100);
        resNew = (sv.best[curTrack] == 0 || resTime < sv.best[curTrack]);
        if (resNew) sv.best[curTrack] = resTime;
        sv.coins += resCoins; sv.races++; save_write();
        cdown = 2.0f;
    }
    if (raceState == 2) { cdown -= dt; if (cdown < 0 && pd->Buttons) *quit = 1; }
}

/* ============================ renderizacao ============================ */
static float camx, camy, camz, camyaw, camFov;
static void backdrop(float heading) {
    const Theme *t = &TH[theme];
    mode2d();
    sceGuDisable(GU_BLEND);
    grad(0, 0, SW, 120, HEX(t->sky), HEX(t->hor));
    rect(0, 119, SW, SH - 119, HEX(t->hor));
    sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    /* sol / lua */
    float sa = t->sunx * 2 * PI - heading; sa = atan2f(sinf(sa), cosf(sa));
    float sx = SW / 2 + sa / (camFov * PI / 180 * 1.78f) * SW;
    if (fabsf(sx - SW / 2) < SW) {
        unsigned sc = theme == 0 ? RGBA(210, 225, 255, 255) : RGBA(255, 235, 170, 255);
        for (int r = 3; r >= 0; r--) {
            float rad = 16 + r * 14; unsigned c = (sc & 0x00FFFFFF) | ((r == 0 ? 255 : 40 - r * 8) << 24);
            V *v = (V *)sceGuGetMemory(26 * sizeof(V));
            for (int i = 0; i < 26; i++) { v[i].c = c; v[i].z = 0; if (i == 0) { v[i].x = sx; v[i].y = 112; } else { float a = (i - 1) / 24.0f * 2 * PI; v[i].x = sx + cosf(a) * rad; v[i].y = 112 + sinf(a) * rad; } }
            sceGuDrawArray(GU_TRIANGLE_FAN, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 26, 0, v);
        }
    }
    /* silhueta do horizonte */
    unsigned far1 = mix(HEX(t->hor), HEX(t->rock), .55f), far2 = mix(HEX(t->hor), HEX(t->rock), .85f);
    for (int layer = 0; layer < 2; layer++) {
        unsigned col = layer ? far2 : far1; float amp = layer ? 15 : 24, par = layer ? 1.0f : .7f;
        V *v = (V *)sceGuGetMemory(((SW / 8) + 1) * 6 * sizeof(V)); int n = 0;
        for (int x = 0; x < SW; x += 8) {
            float h[2];
            for (int k = 0; k < 2; k++) {
                float a = heading * par * 6 + (x + k * 8) * .035f * (layer ? 1.6f : 1.0f);
                float hh;
                if (theme == 0) hh = (hash((unsigned)((int)((x + k * 8) + heading * 140 * par) / 14) + layer * 99) % 100) / 100.0f * amp * 1.8f + 6;
                else if (theme == 4) hh = (sinf(a * 1.3f) * .5f + .5f) * amp * 1.6f + fabsf(sinf(a * 3.1f)) * amp * .7f;
                else if (theme == 5 || theme == 1) hh = (sinf(a) * .5f + .5f) * amp * .9f + 3;
                else hh = (sinf(a * 1.7f) * .5f + .5f) * amp + (sinf(a * 5) * .5f + .5f) * amp * .4f;
                h[k] = hh;
            }
            float x0 = x, x1 = x + 8, y1 = 121;
            V *q = &v[n]; n += 6;
            q[0].x = x0; q[0].y = y1 - h[0]; q[1].x = x1; q[1].y = y1 - h[1]; q[2].x = x1; q[2].y = y1;
            q[3].x = x0; q[3].y = y1 - h[0]; q[4].x = x1; q[4].y = y1; q[5].x = x0; q[5].y = y1;
            for (int i = 0; i < 6; i++) { q[i].c = col; q[i].z = 0; }
        }
        sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, n, 0, v);
    }
}

static void setup_cam3d(float fov) {
    sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity(); sceGumPerspective(fov, 16.0f / 9.0f, .5f, 560.f);
    sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
    ScePspFVector3 eye = { camx, camy, camz };
    float lx = camx + sinf(camyaw) * 30, lz = camz + cosf(camyaw) * 30;
    ScePspFVector3 ctr = { lx, camy - 1.6f, lz }, up = { 0, 1, 0 };
    sceGumLookAt(&eye, &ctr, &up);
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
    sceGumUpdateMatrix();
}

static void world_fog(void) {
    const Theme *t = &TH[theme];
    sceGuFog(110.0f, 520.0f, HEX(t->hor)); sceGuEnable(GU_FOG);
}

static void scenery_obj(int th, unsigned seed, int side, float lat0, float spd) {
    (void)spd;
    const Theme *t = &TH[th]; float r1 = frand(seed), r2 = frand(seed + 17), r3 = frand(seed + 91);
    float L = side * lat0;
    switch (th) {
    case 0: { /* predios + neon */
        float w = 12 + r1 * 18, h = 25 + r2 * 85, d = 12 + r3 * 14;
        unsigned c = mix(RGB(20, 28, 52), RGB(46, 60, 96), r3);
        box(L + side * w / 2, 0, 0, w, h, d, c);
        float fx = L + side * .05f * 0;
        for (int k = 1; k < (int)(h / 7) && k < 7; k++) box(fx + (side > 0 ? -.02f : .02f) * 0 + (side > 0 ? 0.01f : -0.01f), k * 7.f, 0, .1f, 1.4f, d * .8f, (hash(seed + k * 31) & 3) ? mix(HEX(t->acc), RGB(255, 240, 180), r1) : RGB(30, 40, 70));
        box(L + side * w * .5f, h + .1f, 0, w * .55f, .6f, d * .55f, (r1 > .5f) ? RGB(255, 60, 140) : HEX(t->acc));
    } break;
    case 1: { /* palmeiras / coqueiros */
        float h = 8 + r1 * 4; float lean = (r2 - .5f) * 1.6f;
        F3 a = { L - .3f, 0, -.3f }, b = { L + .3f + lean, h, .3f }, c = { L + .3f, 0, .3f }, d = { L - .3f + lean, h, -.3f };
        quadc(RGB(120, 84, 48), a, d, b, c);
        for (int k = 0; k < 6; k++) { float an = k * PI / 3 + r3 * 3; F3 tip = { L + lean + cosf(an) * 4.2f, h - 1.6f, sinf(an) * 4.2f }, m0 = { L + lean - .35f, h, -.35f }, m1 = { L + lean + .35f, h, .35f };
            tri(k & 1 ? RGB(40, 140, 60) : RGB(60, 170, 70), m0, tip, m1); }
    } break;
    case 2: { /* galpoes e chamines */
        float w = 18 + r1 * 22, h = 7 + r2 * 9, d = 20 + r3 * 20;
        box(L + side * w / 2, 0, 0, w, h, d, mix(RGB(88, 80, 90), RGB(130, 115, 105), r3));
        box(L + side * w / 2, h, 0, w * 1.02f, .5f, d * 1.02f, RGB(60, 55, 70));
        if (r2 > .6f) { box(L + side * (w + 3), 0, 0, 3.2f, 30 + r1 * 14, 3.2f, RGB(110, 100, 95)); box(L + side * (w + 3), 28 + r1 * 14, 0, 3.4f, 2.5f, 3.4f, RGB(190, 60, 55)); }
    } break;
    case 3: { /* mesas e rochas do deserto */
        float w = 8 + r1 * 18, h = 6 + r2 * 28;
        unsigned c = mix(HEX(t->rock), RGB(215, 120, 70), r3);
        F3 p[8] = { {L, 0, -w / 2}, {L + side * w, 0, -w / 2}, {L + side * w * .15f, h, -w * .3f}, {L + side * w * .8f, h, -w * .3f}, {L, 0, w / 2}, {L + side * w, 0, w / 2}, {L + side * w * .15f, h, w * .3f}, {L + side * w * .8f, h, w * .3f} };
        unsigned cc[6] = { shade(c, .7f), shade(c, .55f), 0, shade(c, 1.1f), shade(c, .6f), shade(c, .85f) }; hexa(p, cc);
        if (r3 > .5f) { box(L + side * (w + 3), 0, 3, .8f, 3.6f, .8f, RGB(70, 130, 60)); box(L + side * (w + 3) + .8f, 1.6f, 3, 1.2f, .5f, .5f, RGB(70, 130, 60)); }
    } break;
    case 4: { /* pinheiros e picos nevados */
        if (r1 > .82f) { float h = 30 + r2 * 60, rr = 18 + r3 * 20; cone(L + side * (rr + 8), 0, 0, rr, h, 5, mix(HEX(t->rock), RGB(240, 245, 255), .15f)); cone(L + side * (rr + 8), h * .72f, 0, rr * .3f, h * .28f, 5, RGB(245, 248, 255)); }
        else { float h = 7 + r2 * 7; box(L, 0, 0, .7f, 2.2f, .7f, RGB(80, 56, 38)); cone(L, 1.6f, 0, 2.4f + r3, h * .5f, 6, RGB(26, 78, 52)); cone(L, 1.6f + h * .35f, 0, 1.8f + r3, h * .5f, 6, RGB(38, 98, 64)); cone(L, 1.6f + h * .65f, 0, 1.1f, h * .4f, 6, RGB(236, 244, 250)); }
    } break;
    case 5: { /* floresta */
        float h = 9 + r2 * 9;
        box(L, 0, 0, .9f, 3.5f, .9f, RGB(84, 58, 38));
        cone(L, 2.6f, 0, 3.6f + r3 * 1.5f, h * .6f, 7, mix(RGB(28, 96, 58), RGB(58, 132, 72), r1));
        cone(L, 2.6f + h * .4f, 0, 2.6f + r3, h * .6f, 7, mix(RGB(36, 110, 66), RGB(70, 150, 80), r1));
    } break;
    }
}

static void draw_world(float viewS) {
    const Theme *t = &TH[theme];
    int base = (int)floorf(viewS / STEP);
    int back = 10, fwd = 92;
    /* chao enorme */
    mode3d(); world_fog();
    bstart(6); setxf(0, 0, 0, 0);
    { float cx = camx, cz = camz, R = 900; unsigned g = HEX(t->gnd); F3 a = { cx - R, -.05f, cz - R }, b = { cx + R, -.05f, cz - R }, c = { cx + R, -.05f, cz + R }, d = { cx - R, -.05f, cz + R }; quadc(g, a, b, c, d); }
    bflush();
    /* estrada em tiras */
    bstart((fwd + back) * 115);
    setxf(0, 0, 0, 0);
    unsigned asphalt = theme == 0 ? RGB(40, 44, 56) : theme == 3 ? RGB(82, 74, 70) : RGB(58, 60, 66);
    unsigned verge = mix(HEX(t->gnd), RGB(0, 0, 0), .12f);
    for (int k = -back; k < fwd; k++) {
        int i = base + k; int a = wrapi(i), b = wrapi(i + 1);
        Pt *A = &TP[a], *B = &TP[b];
        float ax = A->tz, az = -A->tx, bx = B->tz, bz = -B->tx; /* direita */
        unsigned asp = shade(asphalt, ((i & 7) < 4) ? 1.0f : .93f);
        #define PT(P, rx, rz, l, y) { P->x + rx * (l), y, P->z + rz * (l) }
        #define SEG(col, l0, l1, y) { F3 q0 = PT(A, ax, az, l0, y), q1 = PT(A, ax, az, l1, y), q2 = PT(B, bx, bz, l1, y), q3 = PT(B, bx, bz, l0, y); quadc(col, q0, q1, q2, q3); }
        SEG(asp, -HALFW, HALFW, 0.0f);
        SEG(verge, -HALFW - 14, -HALFW - 1.3f, .005f); SEG(verge, HALFW + 1.3f, HALFW + 14, .005f);
        if (theme == 1) { /* mar de um lado */ SEG(RGB(40, 120, 175), HALFW + 34, HALFW + 300, -.03f); }
        /* zebras */
        unsigned cur = ((i / 2) & 1) ? RGB(230, 40, 48) : RGB(240, 240, 240);
        SEG(cur, -HALFW - 1.2f, -HALFW, .01f); SEG(cur, HALFW, HALFW + 1.2f, .01f);
        /* linhas */
        SEG(RGB(250, 205, 60), -HALFW + .25f, -HALFW + .45f, .012f); SEG(RGB(250, 205, 60), HALFW - .45f, HALFW - .25f, .012f);
        if ((i & 3) < 2) for (int ln = -2; ln <= 2; ln++) { float l = ln * 3.65f; SEG(RGB(235, 235, 235), l - .1f, l + .1f, .012f); }
        /* muretas */
        for (int sd = -1; sd <= 1; sd += 2) {
            float l = sd * (HALFW + 3.4f); unsigned gr = ((i / 3) & 1) ? RGB(165, 170, 178) : RGB(120, 125, 135);
            F3 q0 = PT(A, ax, az, l, 0.0f), q1 = PT(B, bx, bz, l, 0.0f), q2 = PT(B, bx, bz, l, 1.05f), q3 = PT(A, ax, az, l, 1.05f);
            quadc(gr, q0, q1, q2, q3);
            F3 r0 = PT(A, ax, az, l, 1.05f), r1 = PT(B, bx, bz, l, 1.05f), r2 = PT(B, bx, bz, l + sd * .35f, 1.05f), r3 = PT(A, ax, az, l + sd * .35f, 1.05f);
            quadc(RGB(205, 208, 214), r0, r1, r2, r3);
        }
    }
    bflush();
    /* cenario */
    bstart(20000);
    for (int k = -back; k < fwd; k++) {
        int i = base + k; if (i & 1) continue;
        Pt *A = &TP[wrapi(i)]; float ang = atan2f(A->tx, A->tz);
        float spacing = (theme == 0 || theme == 2 || theme == 3) ? 2 : 1;
        if (((i / 2) % (int)spacing) != 0 && theme != 5 && theme != 4) continue;
        for (int sd = -1; sd <= 1; sd += 2) {
            unsigned seed = (unsigned)(i + 5000) * 2 + (sd > 0) + curTrack * 9973;
            float r = frand(seed * 3);
            float off = HALFW + 9 + r * ((theme == 0 || theme == 2) ? 6 : 38);
            if (theme == 1 && sd > 0) off += 6;
            /* yaw: x local = direita da pista */
            setxf(A->x, 0, A->z, atan2f(A->tx, A->tz));
            (void)ang;
            if (hash(seed) % 100 < ((theme == 4 || theme == 5) ? 100 : (theme == 1 ? 55 : 80))) scenery_obj(theme, seed, sd, off, 0);
        }
    }
    /* postes de luz */
    for (int k = -back; k < fwd; k++) {
        int i = base + k; if (i % 4) continue; Pt *A = &TP[wrapi(i)];
        setxf(A->x, 0, A->z, atan2f(A->tx, A->tz));
        for (int sd = -1; sd <= 1; sd += 2) {
            float l = sd * (HALFW + 5.2f);
            box(l, 0, 0, .25f, 8.5f, .25f, RGB(120, 122, 130));
            box(l - sd * 1.6f, 8.4f, 0, 3.4f, .22f, .3f, RGB(120, 122, 130));
            box(l - sd * 3.2f, 8.1f, 0, 1.0f, .18f, .5f, theme == 0 ? HEX(t->acc) : RGB(255, 236, 190));
        }
    }
    /* arco de largada / chegada */
    {
        float sf[2] = { psS0 - 2 * STEP, psS0 + raceLen };
        for (int q = 0; q < 2; q++) {
            float x, z, tx, tz; track_at(sf[q], 0, &x, &z, &tx, &tz);
            float rel = sf[q] - viewS; if (rel < -30 || rel > fwd * STEP) continue;
            setxf(x, 0, z, atan2f(tx, tz));
            box(-HALFW - 1.5f, 0, 0, 1.2f, 9, 1.2f, RGB(40, 40, 46)); box(HALFW + 1.5f, 0, 0, 1.2f, 9, 1.2f, RGB(40, 40, 46));
            for (int c = 0; c < 22; c++) for (int rr = 0; rr < 2; rr++) box(-HALFW - 1.5f + c * ((2 * HALFW + 3) / 22.f) + .5f, 7.2f + rr * 1.0f, 0, (2 * HALFW + 3) / 22.f, 1.0f, .5f, ((c + rr) & 1) ? RGB(245, 245, 245) : RGB(20, 20, 20));
            if (q == 1) { /* faixa quadriculada no chao */ }
        }
    }
    bflush();
}

static void draw_cars(float t, int showPlayer) {
    mode3d(); world_fog();
    bstart(1200);
    for (int i = 0; i < NR; i++) {
        Rival *r = &rv[i]; float x, z, tx, tz; track_at(r->s, r->lat, &x, &z, &tx, &tz);
        float dx = x - camx, dz = z - camz; if (dx * dx + dz * dz > 420 * 420) continue;
        float fy = atan2f(tx, tz);
        setxf(x, 0, z, fy);
        unsigned bc = HEX(CARS[r->car].c1), ac = HEX(CARS[r->car].c2);
        if (CA[r->car].ok) { bflush(); draw_car_asset(r->car, x, z, fy, (dx * dx + dz * dz < 38 * 38) ? 0 : 1, bc, 0, 0, r->wheel, 0, t); mode3d(); world_fog(); bstart(1200); }
        else car_model(r->car, bc, ac, 0, 0, r->wheel, t);
        /* sombra */
        setxf(x, 0, z, fy); box(0, .02f, 0, 2.3f, .01f, 5.0f, RGB(8, 8, 10));
    }
    if (showPlayer) {
        setxf(px, 0, pz, pyaw);
        unsigned bc = sv.paint[pcar] >= 0 ? HEX(PAINTS[sv.paint[pcar]]) : HEX(CARS[pcar].c1);
        if (CA[pcar].ok) { bflush(); draw_car_asset(pcar, px, pz, pyaw, 0, bc, braking, boosting, pwheel, steerS, t); mode3d(); world_fog(); bstart(1200); }
        else car_model(pcar, bc, HEX(CARS[pcar].c2), braking, boosting, pwheel, t);
        setxf(px, 0, pz, pyaw); box(0, .02f, 0, 2.3f, .01f, 5.0f, RGB(8, 8, 10));
        if (spark > .1f) for (int i = 0; i < 8; i++) { float a = frand(i + (int)(t * 30)); float sx = (plat > 0 ? 1 : -1) * (1.1f + a * .5f); box(sx, .3f + a * .6f, -1.5f + a * 3, .12f, .12f, .12f, RGB(255, 190, 60)); }
    }
    bflush();
}

static void hud(void) {
    mode2d();
    float kmh = fabsf(pspd) * 3.6f;
    /* vinhetas de velocidade */
    float k = clampf((kmh - 120) / 140, 0, 1) + (boosting ? .3f : 0);
    if (k > 0) for (int i = 0; i < 26; i++) {
        float a = frand(i * 7 + (int)(sceneT * 40)) * 2 * PI, r1 = 120 + frand(i * 3 + (int)(sceneT * 40)) * 150, r2 = r1 + 40 * k + 20;
        V *v = (V *)sceGuGetMemory(2 * sizeof(V));
        v[0].c = v[1].c = RGBA(255, 255, 255, (int)(70 * k)); v[0].z = v[1].z = 0;
        v[0].x = SW / 2 + cosf(a) * r1 * 1.7f; v[0].y = SH / 2 + sinf(a) * r1; v[1].x = SW / 2 + cosf(a) * r2 * 1.7f; v[1].y = SH / 2 + sinf(a) * r2;
        sceGuDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
    }
    if (boosting) { gradh(0, 0, 40, SH, RGBA(80, 160, 255, 70), RGBA(80, 160, 255, 0)); gradh(SW - 40, 0, 40, SH, RGBA(80, 160, 255, 0), RGBA(80, 160, 255, 70)); }
    /* velocimetro */
    panel(SW - 150, SH - 70, 142, 62);
    txtf(SW - 44, SH - 26, 2.0f, RGB(255, 255, 255), AR, "%d", (int)kmh);
    txt(SW - 14, SH - 49, .8f, RGB(160, 175, 200), AR, "KM/H");
    int gear = pspd < 0 ? -1 : 1 + (int)clampf(kmh / 42, 0, 5);
    if (gear < 0) txt(SW - 30, SH - 49, .9f, RGB(255, 80, 80), AL, "R"); else txtf(SW - 30, SH - 49, .9f, RGB(255, 200, 70), AL, "%d", gear);
    /* nitro */
    rect(SW - 142, SH - 18, 126, 5, RGBA(255, 255, 255, 40));
    gradh(SW - 142, SH - 18, 126 * nitroAmt / 100.f, 5, RGB(255, 120, 30), RGB(90, 190, 255));
    txt(SW - 142, SH - 21, .6f, RGB(160, 175, 200), AL, "NITRO");
    /* posicao e tempo */
    panel(8, 8, 86, 40);
    txtf(22, 38, 1.7f, RGB(255, 255, 255), AL, "%d", rank_now); txt(40, 38, .9f, RGB(255, 80, 96), AL, "º / 6");
    panel(SW / 2 - 56, 8, 112, 24);
    { int m = (int)(raceT / 60); float s = raceT - m * 60; txtf(SW / 2, 27, 1.0f, RGB(255, 255, 255), AC, "%d:%05.2f", m, s); }
    /* progresso */
    float pr = clampf(pdist / raceLen, 0, 1);
    rect(SW / 2 - 100, 38, 200, 4, RGBA(255, 255, 255, 50)); rect(SW / 2 - 100, 38, 200 * pr, 4, RGB(255, 38, 56));
    for (int i = 0; i < NR; i++) { float rp = clampf((rv[i].s - psS0) / raceLen, 0, 1); rect(SW / 2 - 100 + 200 * rp - 1, 36, 3, 8, RGBA(255, 255, 255, 160)); }
    rect(SW / 2 - 100 + 200 * pr - 2, 34, 5, 12, RGB(255, 220, 60));
    /* minimapa */
    {
        float minx = 1e9f, maxx = -1e9f, minz = 1e9f, maxz = -1e9f;
        for (int i = 0; i < TN; i += 8) { minx = fminf(minx, TP[i].x); maxx = fmaxf(maxx, TP[i].x); minz = fminf(minz, TP[i].z); maxz = fmaxf(maxz, TP[i].z); }
        float sc = fminf(76 / (maxx - minx + 1), 54 / (maxz - minz + 1)), cx = (maxx + minx) / 2, cz = (maxz + minz) / 2, ox = SW - 50, oy = 52;
        rect(SW - 94, 8, 88, 88, RGBA(10, 14, 24, 170)); frame(SW - 94, 8, 88, 88, RGBA(90, 105, 130, 200));
        int n = TN / 6 + 1; V *v = (V *)sceGuGetMemory((n + 1) * sizeof(V));
        for (int i = 0; i <= n; i++) { Pt *p = &TP[wrapi(i * 6)]; v[i].c = RGB(200, 210, 230); v[i].z = 0; v[i].x = ox + (p->x - cx) * sc; v[i].y = oy + (p->z - cz) * sc * -1.0f; }
        sceGuDrawArray(GU_LINE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, n + 1, 0, v);
        for (int i = 0; i < NR; i++) { float x, z; track_at(rv[i].s, 0, &x, &z, NULL, NULL); rect(ox + (x - cx) * sc - 1.5f, oy - (z - cz) * sc - 1.5f, 3, 3, RGB(255, 140, 40)); }
        rect(ox + (px - cx) * sc - 2.5f, oy - (pz - cz) * sc - 2.5f, 5, 5, RGB(60, 255, 130));
    }
    /* contagem */
    if (raceState == 0) {
        int n = (int)ceilf(cdown - .9f);
        if (n >= 1 && n <= 3) { float f = fmodf(cdown - .9f, 1.0f); txtf(SW / 2, 140, 3.6f - f * .6f, n == 1 ? RGB(80, 255, 120) : RGB(255, 60, 70), AC, "%d", n); }
        else if (cdown <= .9f) txt(SW / 2, 140, 3.4f, RGB(80, 255, 120), AC, "VAI!");
        else txt(SW / 2, 140, 1.3f, RGB(255, 255, 255), AC, "PREPARE-SE");
    } else if (raceT < 1.2f) txt(SW / 2, 140, 3.0f, RGB(80, 255, 120), AC, "VAI!");
    if (raceState == 2) {
        rect(0, 0, SW, SH, RGBA(0, 0, 0, 90));
        panel(SW / 2 - 130, 60, 260, 150);
        txt(SW / 2, 96, 1.8f, resRank == 1 ? RGB(255, 220, 60) : RGB(255, 255, 255), AC, resRank == 1 ? "VITÓRIA!" : "CHEGADA!");
        txtf(SW / 2, 122, 1.0f, RGB(230, 236, 248), AC, "Posição: %dº de 6", resRank);
        { int m = (int)(resTime / 60); txtf(SW / 2, 144, 1.0f, RGB(230, 236, 248), AC, "Tempo: %d:%05.2f%s", m, resTime - m * 60, resNew ? "  NOVO RECORDE!" : ""); }
        txtf(SW / 2, 166, 1.0f, RGB(167, 247, 197), AC, "+ $ %d", resCoins);
        if (cdown < 0) txt(SW / 2, 196, .85f, RGB(160, 175, 200), AC, "aperte qualquer botão");
    }
    if (paused) {
        rect(0, 0, SW, SH, RGBA(0, 0, 0, 150)); panel(SW / 2 - 110, 70, 220, 130);
        txt(SW / 2, 105, 1.5f, RGB(255, 255, 255), AC, "PAUSADO");
        txt(SW / 2, 140, 1.0f, RGB(210, 220, 235), AC, "START  continuar");
        txt(SW / 2, 165, 1.0f, RGB(210, 220, 235), AC, "TRIÂNGULO  sair da corrida");
    }
}

static void render_race(void) {
    float x, z, tx, tz, fx = sinf(pyaw), fz = cosf(pyaw);
    float kmh = fabsf(pspd) * 3.6f;
    float fov = lerpf(56, 82, clampf(kmh / 220, 0, 1)) + (boosting ? 12 : 0);
    float back = camfp ? -.3f : lerpf(6.2f, 7.6f, clampf(kmh / 250, 0, 1)), hh = camfp ? 1.25f : 2.3f;
    float shake = camShake * .3f + (kmh > 150 ? .008f * (kmh - 150) / 100 : 0);
    camx = px - fx * back + (frand((unsigned)(sceneT * 90)) - .5f) * shake; camz = pz - fz * back + (frand((unsigned)(sceneT * 70) + 9) - .5f) * shake; camy = hh + (frand((unsigned)(sceneT * 60) + 4) - .5f) * shake;
    camyaw = pyaw - pvlat * .008f; camFov = fov;
    (void)x; (void)z; (void)tx; (void)tz;
    sceGuStart(GU_DIRECT, dlist);
    sceGuClearColor(HEX(TH[theme].hor)); sceGuClearDepth(0); sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
    backdrop(camyaw);
    setup_cam3d(fov);
    draw_world(pidx * STEP);
    draw_cars(sceneT, !camfp);
    hud();
    sceGuFinish(); sceGuSync(0, 0);
}

/* ============================ telas de menu ============================ */
typedef enum { ST_UPDATE, ST_TITLE, ST_MENU, ST_GARAGE, ST_TRACKS, ST_RACE, ST_ABOUT } State;
static State state = ST_TITLE;
static int menuSel, garPage, garPart, trkSel, garCarSel;
static char msg[160]; static float msgT;
static char updText[160]; static float updPct; static char remoteVer[64];

static void showroom(int ci, float y0, float dist, unsigned floorAcc, float t, int tr) {
    theme = tr; camx = sinf(t * .0f) * 0; (void)y0;
    sceGuClearColor(RGB(8, 10, 16)); sceGuClearDepth(0); sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
    mode2d(); sceGuDisable(GU_BLEND); grad(0, 0, SW, SH, RGB(10, 14, 28), RGB(26, 10, 22));
    camx = sinf(t * .4f) * dist; camz = -cosf(t * .4f) * dist; camy = 1.7f; camyaw = atan2f(-camx, -camz); camFov = 50;
    float cx = camx;
    (void)cx;
    sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity(); sceGumPerspective(50, 16.0f / 9.0f, .5f, 200.f);
    sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
    ScePspFVector3 eye = { camx, camy, camz }, ctr = { 0, .7f, 0 }, up = { 0, 1, 0 }; sceGumLookAt(&eye, &ctr, &up);
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity(); sceGumUpdateMatrix();
    mode3d(); sceGuDisable(GU_FOG);
    bstart(4000); setxf(0, 0, 0, 0);
    for (int i = 0; i < 48; i++) {
        float a0 = i * 2 * PI / 48, a1 = (i + 1) * 2 * PI / 48;
        F3 o = { 0, 0, 0 }, p0 = { cosf(a0) * 7, 0, sinf(a0) * 7 }, p1 = { cosf(a1) * 7, 0, sinf(a1) * 7 };
        pv(RGB(60, 64, 76), o.x, 0, o.z); pv(RGB(24, 26, 34), p0.x, 0, p0.z); pv(RGB(24, 26, 34), p1.x, 0, p1.z);
        F3 q0 = { cosf(a0) * 6.2f, .01f, sinf(a0) * 6.2f }, q1 = { cosf(a1) * 6.2f, .01f, sinf(a1) * 6.2f }, q2 = { cosf(a1) * 6.5f, .01f, sinf(a1) * 6.5f }, q3 = { cosf(a0) * 6.5f, .01f, sinf(a0) * 6.5f };
        quadc(floorAcc, q0, q1, q2, q3);
    }
    unsigned bc = sv.paint[ci] >= 0 ? HEX(PAINTS[sv.paint[ci]]) : HEX(CARS[ci].c1);
    if (CA[ci].ok) { bflush(); draw_car_asset(ci, 0, 0, 0.7f, 0, bc, 0, 0, t * 2, 0, t); }
    else { setxf(0, 0, 0, 0.7f); car_model(ci, bc, HEX(CARS[ci].c2), 0, 0, t * 2, t); bflush(); }
}

static void menu_bg(float t) {
    sceGuViewport(2048 + 96, 2048, SW, SH);
    showroom(sv.sel, 0, 8.5f, HEX(CARS[sv.sel].c2), t, 0);
    sceGuViewport(2048, 2048, SW, SH);
    mode2d();
}

static void button_list(int n, const char **items, int sel, float x, float y, float w) {
    for (int i = 0; i < n; i++) {
        float yy = y + i * 30;
        if (i == sel) { gradh(x, yy, w, 26, RGB(255, 38, 56), RGB(150, 16, 34)); frame(x, yy, w, 26, RGBA(255, 190, 196, 220)); }
        else { rect(x, yy, w, 26, RGBA(18, 24, 38, 215)); frame(x, yy, w, 26, RGBA(90, 105, 130, 160)); }
        txt(x + 12, yy + 19, 1.05f, i == sel ? RGB(255, 255, 255) : RGB(190, 202, 222), AL, items[i]);
    }
}
static void bar(float x, float y, float w, float v, float v2, unsigned col) {
    rect(x, y, w, 5, RGBA(255, 255, 255, 40)); rect(x, y, w * clampf(v, 0, 1), 5, col);
    if (v2 > v) rect(x + w * v, y, w * clampf(v2 - v, 0, 1), 5, RGB(61, 224, 124));
}


static int setupRow = 0, setRow = 0;
static const char *DIFFN[4] = { "Fácil", "Normal", "Difícil", "Insano" };
static const char *MENUIT[5] = { "CAMPANHA", "GARAGEM", "LOJA", "MODO HISTÓRIA", "CONFIGURAÇÕES" };

static void draw_splash(float t) {
    sceGuClearColor(RGB(5, 6, 9)); sceGuClearDepth(0); sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
    mode2d(); sceGuDisable(GU_BLEND);
    grad(0, 0, SW, SH / 2, RGB(5, 6, 9), RGB(15, 17, 21)); grad(0, SH / 2, SW, SH / 2, RGB(15, 17, 21), RGB(4, 5, 8));
    sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    float a = clampf(t / .7f, 0, 1) * clampf((3.3f - t) / .5f, 0, 1); int al = (int)(a * 255);
    float w1 = tw("MAGO", 50), w2 = tw("COMPANY", 50), x0 = SW / 2 - (w1 + w2 + 8) / 2;
    rect(SW / 2 - 36, 104, 56, 4, A_(RED, al)); rect(SW / 2 + 22, 104, 10, 4, A_(RGB(255, 255, 255), al));
    T(x0, 150, 50, A_(RGB(255, 255, 255), al), AL, 1 | 2, "MAGO"); T(x0 + w1 + 8, 150, 50, A_(RGB(228, 32, 48), al), AL, 1 | 2, "COMPANY");
    g_ls = 4; T(SW / 2 + 2, 172, 8, A_(RGB(150, 152, 160), al), AC, 2, "APRESENTA"); g_ls = 0;
}

static void draw_menu(float t) {
    menu_bg(t);
    gradh(0, 0, 330, SH, RGBA(3, 5, 10, 235), RGBA(3, 5, 10, 0));
    grad(0, SH - 70, SW, 70, RGBA(0, 0, 0, 0), RGBA(0, 0, 0, 150));
    /* barra superior */
    rect(0, 0, SW, 22, RGBA(7, 10, 16, 240)); rect(0, 22, SW, 1, RGBA(70, 78, 96, 210));
    ring2d(19, 11, 8, RGB(235, 238, 245)); T(19, 14, 7.5f, RGB(255, 255, 255), AC, 2, "YR");
    const float cx[5] = { 33, 93, 205, 316, 427 };
    const char *lab[5] = { "PILOTO", "ÚLTIMO EVENTO", "MELHOR RESULTADO", "CARREIRA", "CRÉDITOS" };
    char v1[64], v2[48]; snprintf(v1, sizeof v1, "%s", TRI[curTrack].name);
    if (sv.best[curTrack] > 0) { int m = (int)(sv.best[curTrack] / 60); snprintf(v2, sizeof v2, "%d:%05.2f", m, sv.best[curTrack] - m * 60); } else snprintf(v2, sizeof v2, "SEU RECORDE PESSOAL");
    char v0[48]; snprintf(v0, sizeof v0, "%s", PILOTS[sv.pilot].name);
    char v4[24]; snprintf(v4, sizeof v4, "$%d", sv.coins);
    const char *val[5] = { v0, v1, v2, "UNDERGROUND EDITION", v4 };
    for (int i = 0; i < 5; i++) {
        if (i > 0 && i < 5) rect(cx[i] - 10 + (i == 1 ? 0 : 0), 3, 1, 17, RGBA(60, 68, 88, 180));
        T(cx[i], 10, 6.5f, RED, AL, 2, lab[i]); T_fit(cx[i], 19, 7.5f, i == 4 ? RGB(255, 255, 255) : RGB(225, 230, 240), 2, 100, val[i]);
    }
    /* marca */
    T(36, 80, 31, RGB(255, 255, 255), AL, 1, "YR"); float wy = tw("YR", 31);
    T(36 + wy + 1, 80, 31, RED, AL, 1, "//");
    float bx = 36 + wy + tw("//", 31) + 6;
    float wa = tw("YA JR ", 17); T(bx, 69, 17, RGB(255, 255, 255), AL, 1, "YA JR "); T(bx + wa, 69, 17, RED, AL, 1, "SPEED 2");
    g_ls = 1.6f; T(bx + 1, 79, 7, RGB(205, 210, 222), AL, 2, "GAROTOS · UNDERGROUND RACING"); g_ls = 0;
    /* lista */
    g_ls = 1.6f; T(44, 166, 7, RED, AL, 2, "DRIVE"); g_ls = 0; T(73, 166, 7, RGB(150, 156, 172), AL, 2, "CAMPANHA  /  CORRIDAS  /  DESAFIOS");
    for (int i = 0; i < 5; i++) {
        float y = 172 + i * 17.5f;
        if (i == menuSel) { gradh(41, y, 196, 17, RGB(255, 60, 78), RGB(176, 14, 34)); rect(41, y, 2, 17, RGB(255, 150, 160)); tri2d(50, y + 8.5f, 3, RGB(255, 150, 160)); }
        T(i == menuSel ? 61 : 50, y + 13.5f, 13.5f, RGB(255, 255, 255), AL, 1, MENUIT[i]);
    }
    /* legenda do veiculo */
    rect(386, 214, 70, 40, RGBA(0, 0, 0, 120)); rect(458, 214, 2, 40, RED);
    g_ls = 1.2f; T(452, 224, 6.5f, RGB(190, 195, 208), AR, 2, "VEÍCULO ATUAL"); g_ls = 0;
    T(452, 238, 12, RGB(255, 255, 255), AR, 1, CARS[sv.sel].name);
    g_ls = .6f; T(452, 249, 6.5f, RED, AR, 2, "PRONTO PARA CORRER"); g_ls = 0;
    T(14, SH - 8, 7.5f, RGB(150, 156, 172), AL, 2, "CIMA/BAIXO escolher    X confirmar");
    if (msgT > 0) { rect(110, 120, 260, 24, RGBA(13, 20, 34, 235)); rect(110, 120, 260, 2, RED); T(240, 136, 8.5f, RGB(255, 255, 255), AC, 2, msg); }
}

static void draw_setup(float t) {
    menu_bg(t);
    gradh(0, 0, 400, SH, RGBA(3, 5, 10, 160), RGBA(3, 5, 10, 0));
    rect(8, 6, 348, 260, RGBA(13, 20, 34, 238)); rect(8, 6, 348, 2, RGB(230, 32, 50)); frame(8, 6, 348, 260, RGBA(52, 64, 88, 230));
    g_ls = 1.2f; T(20, 23, 7, RED, AL, 2, "PREPARAÇÃO · RODOVIA LONGA · 6 CARROS"); g_ls = 0;
    T(20, 46, 22, RGB(240, 244, 250), AL, 1, "PISTA E PILOTO");
    /* 01 rodovia */
    g_ls = 1.2f; T(20, 62, 7, setupRow == 0 ? RGB(255, 120, 130) : RED, AL, 2, "01 / ESCOLHA A RODOVIA"); g_ls = 0;
    for (int i = 0; i < 7; i++) {
        float x = 20 + (i % 3) * 110, y = 67 + (i / 3) * 24;
        btn(x, y, 106, 22, i == trkSel, setupRow == 0 && i == trkSel);
        Tf(x + 7, y + 9, 6.5f, i == trkSel ? RGB(255, 235, 238) : RGB(200, 208, 222), AL, 2, "RODOVIA 0%d", i + 1);
        T_fit(x + 7, y + 18, 8.5f, RGB(255, 255, 255), 2, 94, TRI[i].name);
    }
    T_fit(20, 147 + 14, 7.5f, RGB(188, 196, 212), 2, 330, TRI[trkSel].desc);
    /* 02 piloto */
    g_ls = 1.2f; T(20, 177, 7, setupRow == 1 ? RGB(255, 120, 130) : RED, AL, 2, "02 / ESCOLHA O PILOTO"); g_ls = 0;
    for (int i = 0; i < 3; i++) { float x = 20 + i * 110; btn(x, 182, 106, 18, i == sv.pilot, setupRow == 1 && i == sv.pilot); T(x + 8, 194, 9, RGB(255, 255, 255), AL, 2, PILOTS[i].name); }
    T_fit(20, 212, 7.5f, RGB(188, 196, 212), 2, 330, PILOTS[sv.pilot].desc);
    /* 03 dificuldade */
    g_ls = 1.2f; T(20, 226, 7, setupRow == 2 ? RGB(255, 120, 130) : RED, AL, 2, "03 / DIFICULDADE"); g_ls = 0;
    for (int i = 0; i < 4; i++) { float x = 20 + i * 83; btn(x, 231, 79, 17, i == diffSel, setupRow == 2 && i == diffSel); T(x + 8, 243, 9, RGB(255, 255, 255), AL, 2, DIFFN[i]); }
    T(20, 260, 7.5f, RGB(150, 156, 172), AL, 2, "CIMA/BAIXO seção   ESQ/DIR escolher   X INICIAR CORRIDA   O voltar");
    /* mini mapa da pista */
    {
        const float *p = TRACKDATA[trkSel].p; int n = TRACKDATA[trkSel].n;
        float minx = 1e9f, maxx = -1e9f, minz = 1e9f, maxz = -1e9f;
        for (int i = 0; i < n; i += 4) { minx = fminf(minx, p[i * 2]); maxx = fmaxf(maxx, p[i * 2]); minz = fminf(minz, p[i * 2 + 1]); maxz = fmaxf(maxz, p[i * 2 + 1]); }
        float sc = fminf(100 / (maxx - minx + 1), 70 / (maxz - minz + 1)), cx = (maxx + minx) / 2, cz = (maxz + minz) / 2, ox = 420, oy = 70;
        rect(366, 20, 108, 100, RGBA(7, 10, 16, 200)); frame(366, 20, 108, 100, RGBA(70, 78, 96, 200));
        int m = n / 4 + 1; V *v = (V *)sceGuGetMemory((m + 1) * sizeof(V));
        for (int i = 0; i <= m; i++) { int k = (i * 4) % n; v[i].c = RGB(235, 240, 250); v[i].z = 0; v[i].x = ox + (p[k * 2] - cx) * sc; v[i].y = oy - (p[k * 2 + 1] - cz) * sc; }
        sceGuDrawArray(GU_LINE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, m + 1, 0, v);
        Tf(420, 113, 7, RGB(180, 188, 204), AC, 2, "%.1f km", TRACKDATA[trkSel].len * RACE_FRAC / 1000);
    }
}

static void draw_settings(float t) {
    menu_bg(t);
    gradh(0, 0, 400, SH, RGBA(3, 5, 10, 160), RGBA(3, 5, 10, 0));
    rect(8, 6, 348, 260, RGBA(13, 20, 34, 238)); rect(8, 6, 348, 2, RGB(230, 32, 50)); frame(8, 6, 348, 260, RGBA(52, 64, 88, 230));
    g_ls = 1.2f; T(20, 23, 7, RED, AL, 2, "YA JR SPEED GAROTOS 2 · PSP"); g_ls = 0;
    T(20, 46, 22, RGB(240, 244, 250), AL, 1, "CONFIGURAÇÕES");
    const char *rows[3] = { "Atualização automática ao abrir", "Atualizar o jogo agora", "Câmera" };
    const char *vals[3] = { sv.autoupd ? "LIGADA" : "DESLIGADA", "GitHub", sv.camfp ? "1ª PESSOA" : "3ª PESSOA" };
    for (int i = 0; i < 3; i++) { float y = 58 + i * 26; btn(20, y, 326, 22, i == setRow, i == setRow); T(30, y + 15, 10, RGB(255, 255, 255), AL, 2, rows[i]); T(336, y + 15, 10, i == setRow ? RGB(255, 255, 255) : RGB(255, 120, 130), AR, 2, vals[i]); }
    g_ls = 1.2f; T(20, 156, 7, RED, AL, 2, "CONTROLES"); g_ls = 0;
    T(20, 171, 8.5f, RGB(210, 216, 228), AL, 2, "X acelera  ·  QUADRADO freia / ré  ·  O nitro");
    T(20, 185, 8.5f, RGB(210, 216, 228), AL, 2, "Analógico ou direcional: virar");
    T(20, 199, 8.5f, RGB(210, 216, 228), AL, 2, "SELECT: câmera  ·  START: pausa  ·  TRIÂNGULO: voltar à pista");
    Tf(20, 222, 8, RGB(150, 156, 172), AL, 2, "Versão do jogo: %.10s", BUILD_ID);
    T(20, 236, 8, RGB(150, 156, 172), AL, 2, "Ligue a chave WLAN e salve uma conexão no XMB (perfil 1 a 3).");
    T(20, 260, 7.5f, RGB(150, 156, 172), AL, 2, "CIMA/BAIXO escolher   X alterar   O voltar");
    if (msgT > 0) { rect(110, 120, 260, 24, RGBA(13, 20, 34, 240)); rect(110, 120, 260, 2, RED); T(240, 136, 8.5f, RGB(255, 255, 255), AC, 2, msg); }
}

static void draw_garage(float t) {
    showroom(garCarSel, 0, 8.6f, HEX(CARS[garCarSel].c2), t, 0);
    mode2d();
    const Car *c = &CARS[garCarSel]; Eff e = eff(garCarSel);
    int own = (sv.unlocked >> garCarSel) & 1;
    grad(0, 0, SW, 40, RGBA(0, 0, 0, 200), RGBA(0, 0, 0, 0));
    txt(14, 24, 1.3f, RGB(255, 255, 255), AL, garPage ? "GARAGEM · UPGRADES" : "GARAGEM");
    txtf(SW - 14, 24, 1.1f, RGB(167, 247, 197), AR, "$ %d", sv.coins);
    panel(8, 44, 176, 116);
    txt(18, 64, .95f, RGB(255, 255, 255), AL, c->name);
    float vmax = 70, amax = 3.2f;
    txt(18, 86, .7f, RGB(160, 175, 200), AL, "VELOCIDADE"); txtf(176, 86, .7f, RGB(255, 255, 255), AR, "%d km/h", (int)(e.top * 3.6f));
    bar(18, 90, 158, e.top / vmax, CARS[garCarSel].top / vmax, RGB(255, 42, 64));
    txt(18, 112, .7f, RGB(160, 175, 200), AL, "ACELERAÇÃO"); txtf(176, 112, .7f, RGB(255, 255, 255), AR, "%d", (int)(e.acc / amax * 100));
    bar(18, 116, 158, e.acc / amax, c->acc / amax, RGB(255, 42, 64));
    txt(18, 138, .7f, RGB(160, 175, 200), AL, "CONTROLE"); txtf(176, 138, .7f, RGB(255, 255, 255), AR, "%d", (int)(e.steer * 70));
    bar(18, 142, 158, e.steer * .7f, e.steer * .7f, RGB(255, 42, 64));
    panel(SW - 230, 44, 222, 24);
    txt(SW - 18, 61, .72f, RGB(230, 235, 245), AR, c->desc);
    if (garPage == 0) {
        gradh(SW / 2 - 110, SH - 78, 220, 28, own ? RGB(30, 130, 80) : (sv.coins >= c->price ? RGB(255, 38, 56) : RGB(70, 78, 92)), own ? RGB(20, 90, 60) : RGB(150, 16, 34));
        if (own) txt(SW / 2, SH - 58, 1.0f, RGB(255, 255, 255), AC, garCarSel == sv.sel ? "EQUIPADO" : "X  EQUIPAR");
        else txtf(SW / 2, SH - 58, 1.0f, RGB(255, 255, 255), AC, "X  COMPRAR  $ %d", c->price);
        txt(14, SH - 34, .72f, RGB(200, 210, 230), AL, "ESQ/DIR carro  QUADRADO tinta  L/R piloto  TRIÂNGULO upgrades  O voltar");
        txtf(14, SH - 16, .72f, RGB(255, 200, 70), AL, "Piloto: %s — %s", PILOTS[sv.pilot].name, PILOTS[sv.pilot].desc);
        txt(SW - 14, 90, .7f, RGB(160, 175, 200), AR, sv.paint[garCarSel] >= 0 ? "TINTA PERSONALIZADA" : "COR DE FÁBRICA");
        { unsigned pc = sv.paint[garCarSel] >= 0 ? HEX(PAINTS[sv.paint[garCarSel]]) : HEX(CARS[garCarSel].c1); rect(SW - 40, 96, 26, 12, pc); frame(SW - 40, 96, 26, 12, RGB(255, 255, 255)); }
    } else {
        panel(SW - 232, 74, 224, 168);
        for (int i = 0; i < 9; i++) {
            float yy = 82 + i * 17.5f; int has = (sv.ups[garCarSel] >> i) & 1;
            if (i == garPart) rect(SW - 228, yy - 1, 216, 17, RGBA(255, 38, 56, 190));
            txt(SW - 222, yy + 12, .74f, has ? RGB(120, 255, 170) : RGB(235, 240, 250), AL, PARTS[i].n);
            if (has) txt(SW - 18, yy + 12, .74f, RGB(120, 255, 170), AR, "INSTALADO"); else txtf(SW - 18, yy + 12, .74f, RGB(255, 205, 80), AR, "$ %d", PARTS[i].cost);
        }
        txt(14, SH - 16, .72f, RGB(200, 210, 230), AL, "CIMA/BAIXO peça  X instalar  TRIÂNGULO carros  O voltar");
    }
    if (msgT > 0) { panel(SW / 2 - 150, SH - 118, 300, 26); txt(SW / 2, SH - 100, .85f, RGB(255, 255, 255), AC, msg); }
}

static void draw_update(void) {
    sceGuClearColor(RGB(8, 10, 16)); sceGuClearDepth(0); sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
    mode2d(); grad(0, 0, SW, SH, RGB(10, 14, 28), RGB(26, 10, 22));
    txt(SW / 2, 70, 1.6f, RGB(255, 255, 255), AC, "ATUALIZAÇÃO");
    panel(60, 100, SW - 120, 80);
    txt(SW / 2, 130, .95f, RGB(230, 236, 248), AC, updText);
    rect(80, 150, SW - 160, 10, RGBA(255, 255, 255, 40));
    gradh(80, 150, (SW - 160) * clampf(updPct, 0, 1), 10, RGB(255, 38, 56), RGB(255, 140, 60));
    txt(SW / 2, SH - 40, .8f, RGB(160, 175, 200), AC, "O  cancelar");
}

/* ============================ loop principal ============================ */
static int running = 1; static float splashT = 0;
static int exit_cb(int a, int b, void *c) { (void)a; (void)b; (void)c; running = 0; sceKernelExitGame(); return 0; }
static int cb_thread(SceSize s, void *p) { (void)s; (void)p; int id = sceKernelCreateCallback("exit", exit_cb, NULL); sceKernelRegisterExitCallback(id); sceKernelSleepThreadCB(); return 0; }

static SceCtrlData pad, oldpad;
static int pressed(unsigned b) { return (pad.Buttons & b) && !(oldpad.Buttons & b); }

static void present(void) { sceDisplayWaitVblankStart(); sceGuSwapBuffers(); }

/* ============================ tela de carregamento ============================ */
static const char *TIPS[6] = {
    "Use o NITRO (O) nas retas longas para ganhar posições.",
    "Compre peças na GARAGEM para deixar seu carro mais rápido.",
    "QUADRADO freia e dá ré. Alivie o acelerador nas curvas fechadas.",
    "TRIÂNGULO recoloca o carro na pista durante a corrida.",
    "Na garagem, L e R trocam o piloto: cada um tem um bônus diferente.",
    "SELECT alterna entre a câmera de 1ª e de 3ª pessoa.",
};
static float ld_shown, ld_t; static int ld_tip;
static void draw_loading(float pct, const char *msg, const char *sub, int tip, float t) {
    sceGuClearColor(RGB(8, 10, 16)); sceGuClearDepth(0); sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
    mode2d(); grad(0, 0, SW, SH, RGB(10, 14, 28), RGB(30, 10, 22));
    /* linhas de velocidade */
    for (int i = 0; i < 14; i++) {
        float sp = 150 + (i * 37 % 110), len = 60 + (i * 29 % 90), x = fmodf(t * sp + i * 61, SW + 260) - 260;
        rect(x, 14 + i * 18.f, len, 2, RGBA(230, 32, 50, 36 + (i * 13) % 70));
    }
    grad(0, 0, SW, 52, RGBA(0, 0, 0, 170), RGBA(0, 0, 0, 0)); grad(0, SH - 70, SW, 70, RGBA(0, 0, 0, 0), RGBA(0, 0, 0, 190));
    /* marca */
    rect(SW / 2 - 36, 52, 56, 4, RED); rect(SW / 2 + 22, 52, 10, 4, RGB(255, 255, 255));
    T(SW / 2, 96, 28, RGB(255, 255, 255), AC, 1, "YA JR SPEED GAROTOS 2");
    g_ls = 2; T(SW / 2, 114, 8, RGB(170, 176, 190), AC, 2, "UNDERGROUND RACING"); g_ls = 0;
    /* titulo animado */
    int dots = (int)(t * 3) % 4; char head[32]; snprintf(head, sizeof head, "CARREGANDO%.*s", dots, "...");
    T(60, 158, 12, RGB(255, 255, 255), AL, 1, head);
    Tf(SW - 60, 158, 12, RED, AR, 1, "%d%%", (int)(clampf(pct, 0, 1) * 100 + .5f));
    /* barra */
    rect(60, 164, SW - 120, 12, RGBA(255, 255, 255, 40)); frame(60, 164, SW - 120, 12, RGBA(110, 120, 145, 200));
    if (pct > 0) gradh(61, 165, (SW - 122) * clampf(pct, 0, 1), 10, RGB(255, 38, 56), RGB(255, 150, 60));
    { float sx = 61 + (SW - 122) * clampf(pct, 0, 1); rect(sx - 3, 165, 3, 10, RGBA(255, 255, 255, 190)); }
    T(60, 194, 9, RGB(225, 230, 240), AL, 2, msg);
    if (sub && sub[0]) T(SW - 60, 194, 9, RGB(150, 156, 172), AR, 2, sub);
    T(SW / 2, SH - 24, 8.5f, RGB(190, 198, 214), AC, 2, TIPS[tip % 6]);
}
static void ld_begin(void) { ld_shown = 0; ld_tip = (ld_tip + 1) % 6; }
/* avanca a barra ate "target" desenhando quadros (a barra sobe de forma suave) */
static void ld_to(float target, const char *msg, const char *sub) {
    u64 last, now; sceRtcGetCurrentTick(&last); u32 res = sceRtcGetTickResolution();
    do {
        sceRtcGetCurrentTick(&now); float dt = (float)(now - last) / res; last = now; if (dt > .05f) dt = .05f;
        ld_t += dt; if (ld_shown < target) { ld_shown += dt * .9f; if (ld_shown > target) ld_shown = target; }
        sceGuStart(GU_DIRECT, dlist); draw_loading(ld_shown, msg, sub, ld_tip, ld_t); sceGuFinish(); sceGuSync(0, 0); present();
    } while (ld_shown < target);
}

static void progress_cb(const char *m, float p) {
    snprintf(updText, sizeof updText, "%s", m); updPct = p;
    sceGuStart(GU_DIRECT, dlist); draw_update(); sceGuFinish(); sceGuSync(0, 0); present();
}

static void do_update(int manual) {
    float t0 = 0; (void)t0;
    updPct = 0; strcpy(updText, "Preparando..."); progress_cb(updText, 0);
    int r = net_latest(remoteVer, sizeof remoteVer, progress_cb);
    if (r == NET_OK) {
        if (strncmp(remoteVer, BUILD_ID, strlen(remoteVer)) == 0 || strncmp(BUILD_ID, remoteVer, strlen(BUILD_ID)) == 0) {
            snprintf(msg, sizeof msg, "Você já está na versão mais recente!"); msgT = 3;
            if (manual) { snprintf(updText, sizeof updText, "Já atualizado (%.7s)", BUILD_ID); progress_cb(updText, 1); sceKernelDelayThread(1200 * 1000); }
            net_shutdown(); return;
        }
        snprintf(updText, sizeof updText, "Nova versão %.7s encontrada!", remoteVer); progress_cb(updText, 0); sceKernelDelayThread(700 * 1000);
        r = net_update(gdir, progress_cb);
        if (r == NET_OK) {
            snprintf(updText, sizeof updText, "Atualizado! Reabra o jogo pelo XMB."); progress_cb(updText, 1);
            net_shutdown(); sceKernelDelayThread(2800 * 1000); sceKernelExitGame(); return;
        }
    }
    net_shutdown();
    if (r != NET_NO_WIFI || manual) { snprintf(msg, sizeof msg, "%s", net_errstr(r)); msgT = 4; if (manual) { snprintf(updText, sizeof updText, "%s", net_errstr(r)); progress_cb(updText, 0); sceKernelDelayThread(2200 * 1000); } }
}

static void gu_setup(void) {
    sceGuInit(); sceGuStart(GU_DIRECT, dlist);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, 512); sceGuDispBuffer(SW, SH, (void *)0x88000, 512); sceGuDepthBuffer((void *)0x110000, 512);
    sceGuOffset(2048 - SW / 2, 2048 - SH / 2); sceGuViewport(2048, 2048, SW, SH);
    sceGuDepthRange(0xc350, 0x2710); sceGuScissor(0, 0, SW, SH); sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL); sceGuEnable(GU_DEPTH_TEST); sceGuDisable(GU_CULL_FACE);
    sceGuShadeModel(GU_SMOOTH); sceGuEnable(GU_CLIP_PLANES); sceGuDisable(GU_TEXTURE_2D);
    sceGuFinish(); sceGuSync(0, 0); sceDisplayWaitVblankStart(); sceGuDisplay(GU_TRUE);
}

int main(int argc, char *argv[]) {
    scePowerSetClockFrequency(333, 333, 166);
    int th = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, NULL); if (th >= 0) sceKernelStartThread(th, 0, NULL);
    strncpy(gdir, argc > 0 ? argv[0] : "ms0:/PSP/GAME/YAJR/EBOOT.PBP", sizeof gdir - 1);
    { char *sl = strrchr(gdir, '/'); if (sl) sl[1] = 0; else strcpy(gdir, "ms0:/PSP/GAME/YAJR/"); }
    sceCtrlSetSamplingCycle(0); sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    gu_setup(); sceKernelDcacheWritebackAll();
    ld_begin(); ld_to(.12, "Iniciando gráficos", "");
    assets_init(); ld_to(.55, "Carregando modelos 3D dos carros", "");
    save_load(); ld_to(.78, "Lendo seu progresso salvo", "");
    track_load(0); ld_to(1.0f, "Tudo pronto!", "");
    if (strncmp(GH_REPO, "USUARIO", 7) == 0) sv.autoupd = 0; /* build local sem repositorio: sem auto-update */
    u64 last; sceRtcGetCurrentTick(&last); u32 res = sceRtcGetTickResolution();
    float t = 0; int bootCheck = sv.autoupd; garCarSel = sv.sel; state = ST_TITLE;

    while (running) {
        u64 now; sceRtcGetCurrentTick(&now); float dt = (float)(now - last) / res; last = now; if (dt > .05f) dt = .05f; t += dt;
        oldpad = pad; sceCtrlPeekBufferPositive(&pad, 1);
        if (msgT > 0) msgT -= dt;
        switch (state) {
        case ST_TITLE:
            splashT += dt;
            if (splashT > 3.4f || (splashT > .5f && (pressed(PSP_CTRL_START) || pressed(PSP_CTRL_CROSS)))) {
                state = ST_MENU;
                if (bootCheck) { bootCheck = 0; do_update(0); oldpad = pad; }
            }
            sceGuStart(GU_DIRECT, dlist); draw_splash(splashT); sceGuFinish(); sceGuSync(0, 0); present(); break;
        case ST_MENU:
            if (pressed(PSP_CTRL_UP)) menuSel = (menuSel + 4) % 5;
            if (pressed(PSP_CTRL_DOWN)) menuSel = (menuSel + 1) % 5;
            if (pressed(PSP_CTRL_CROSS)) {
                if (menuSel == 0) { state = ST_TRACKS; trkSel = curTrack; setupRow = 0; }
                else if (menuSel == 1) { state = ST_GARAGE; garCarSel = sv.sel; garPage = 0; }
                else if (menuSel == 2) { snprintf(msg, sizeof msg, "Em breve: use suas moedas na garagem"); msgT = 2.5f; }
                else if (menuSel == 3) { snprintf(msg, sizeof msg, "Modo história: apenas na versão PC por enquanto"); msgT = 3; }
                else { state = ST_ABOUT; setRow = 0; }
            }
            sceGuStart(GU_DIRECT, dlist); draw_menu(t); sceGuFinish(); sceGuSync(0, 0); present(); break;
        case ST_GARAGE: {
            if (garPage == 0) {
                if (pressed(PSP_CTRL_LEFT)) garCarSel = (garCarSel + 7) % 8;
                if (pressed(PSP_CTRL_RIGHT)) garCarSel = (garCarSel + 1) % 8;
                if (pressed(PSP_CTRL_LTRIGGER)) sv.pilot = (sv.pilot + 2) % 3;
                if (pressed(PSP_CTRL_RTRIGGER)) sv.pilot = (sv.pilot + 1) % 3;
                if (pressed(PSP_CTRL_SQUARE)) { sv.paint[garCarSel]++; if (sv.paint[garCarSel] >= 18) sv.paint[garCarSel] = -1; save_write(); }
                if (pressed(PSP_CTRL_CROSS)) {
                    if ((sv.unlocked >> garCarSel) & 1) { sv.sel = garCarSel; save_write(); snprintf(msg, sizeof msg, "%s equipado!", CARS[garCarSel].name); msgT = 2; }
                    else if (sv.coins >= CARS[garCarSel].price) { sv.coins -= CARS[garCarSel].price; sv.unlocked |= 1 << garCarSel; sv.sel = garCarSel; save_write(); snprintf(msg, sizeof msg, "Comprado!"); msgT = 2; }
                    else { snprintf(msg, sizeof msg, "Moedas insuficientes"); msgT = 2; }
                }
                if (pressed(PSP_CTRL_TRIANGLE)) garPage = 1;
            } else {
                if (pressed(PSP_CTRL_UP)) garPart = (garPart + 8) % 9;
                if (pressed(PSP_CTRL_DOWN)) garPart = (garPart + 1) % 9;
                if (pressed(PSP_CTRL_LEFT)) garCarSel = (garCarSel + 7) % 8;
                if (pressed(PSP_CTRL_RIGHT)) garCarSel = (garCarSel + 1) % 8;
                if (pressed(PSP_CTRL_TRIANGLE)) garPage = 0;
                if (pressed(PSP_CTRL_CROSS)) {
                    if (!((sv.unlocked >> garCarSel) & 1)) { snprintf(msg, sizeof msg, "Compre o carro primeiro"); msgT = 2; }
                    else if ((sv.ups[garCarSel] >> garPart) & 1) { snprintf(msg, sizeof msg, "Já instalado"); msgT = 2; }
                    else if (sv.coins >= PARTS[garPart].cost) { sv.coins -= PARTS[garPart].cost; sv.ups[garCarSel] |= 1u << garPart; save_write(); snprintf(msg, sizeof msg, "%s instalado!", PARTS[garPart].n); msgT = 2; }
                    else { snprintf(msg, sizeof msg, "Moedas insuficientes"); msgT = 2; }
                }
            }
            if (pressed(PSP_CTRL_CIRCLE)) { if (garPage) garPage = 0; else { state = ST_MENU; save_write(); } }
            sceGuStart(GU_DIRECT, dlist); draw_garage(t); sceGuFinish(); sceGuSync(0, 0); present(); } break;
        case ST_TRACKS:
            if (pressed(PSP_CTRL_UP)) setupRow = (setupRow + 2) % 3;
            if (pressed(PSP_CTRL_DOWN)) setupRow = (setupRow + 1) % 3;
            if (pressed(PSP_CTRL_LEFT) || pressed(PSP_CTRL_RIGHT)) {
                int d = pressed(PSP_CTRL_RIGHT) ? 1 : -1;
                if (setupRow == 0) trkSel = (trkSel + 7 + d) % 7; else if (setupRow == 1) sv.pilot = (sv.pilot + 3 + d) % 3; else diffSel = (diffSel + 4 + d) % 4;
            }
            if (pressed(PSP_CTRL_LTRIGGER)) trkSel = (trkSel + 4) % 7;
            if (pressed(PSP_CTRL_RTRIGGER)) trkSel = (trkSel + 3) % 7;
            if (pressed(PSP_CTRL_CIRCLE)) { state = ST_MENU; save_write(); }
            if (pressed(PSP_CTRL_CROSS)) {
                curTrack = trkSel; save_write(); ld_begin();
                ld_to(.25f, "Gerando a rodovia", TRI[curTrack].name);
                race_init();
                ld_to(.6f, "Posicionando os carros no grid", TRI[curTrack].name);
                ld_to(.85f, "Ajustando câmera e iluminação", TRI[curTrack].name);
                ld_to(1.0f, "Valendo!", TRI[curTrack].name);
                state = ST_RACE; camfp = sv.camfp; oldpad = pad; break;
            }
            sceGuStart(GU_DIRECT, dlist); draw_setup(t); sceGuFinish(); sceGuSync(0, 0); present(); break;
        case ST_ABOUT:
            if (pressed(PSP_CTRL_UP)) setRow = (setRow + 2) % 3;
            if (pressed(PSP_CTRL_DOWN)) setRow = (setRow + 1) % 3;
            if (pressed(PSP_CTRL_CIRCLE)) { state = ST_MENU; save_write(); }
            if (pressed(PSP_CTRL_CROSS) || pressed(PSP_CTRL_LEFT) || pressed(PSP_CTRL_RIGHT)) {
                if (setRow == 0) sv.autoupd = !sv.autoupd; else if (setRow == 2) sv.camfp = !sv.camfp;
                else if (pressed(PSP_CTRL_CROSS)) { do_update(1); oldpad = pad; }
            }
            sceGuStart(GU_DIRECT, dlist); draw_settings(t); sceGuFinish(); sceGuSync(0, 0); present(); break;
        case ST_RACE: {
            int quit = 0;
            if (pressed(PSP_CTRL_START)) paused = !paused;
            if (pressed(PSP_CTRL_SELECT)) { camfp = !camfp; sv.camfp = camfp; }
            if (paused) { if (pressed(PSP_CTRL_TRIANGLE)) quit = 1; }
            else race_update(dt, &pad, &quit);
            if (quit) { state = ST_MENU; curTrack = curTrack; break; }
            render_race(); present(); } break;
        default: break;
        }
    }
    net_shutdown(); sceGuTerm(); sceKernelExitGame();
    return 0;
}
