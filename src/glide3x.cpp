// TAK Remaster: a Glide 3.x implementation on Direct3D 11 for Total Annihilation: Kingdoms.
// The game loads glide3x.dll by itself when its renderer is set to "Glide 3.x (Full-Screen)".
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <mmsystem.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d3dcompiler.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <emmintrin.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
#define API extern "C" __stdcall

// ---------------------------------------------------------------- log / config
static FILE *g_log;
static char g_dir[MAX_PATH];      // folder of this DLL, with a trailing backslash
static char g_out[MAX_PATH];      // folder of the settings and the log, the same one outside tests
static void logf(const char *f, ...) {
    if (!g_log) return;
    va_list a; va_start(a, f); vfprintf(g_log, f, a); va_end(a);
    fputc('\n', g_log); fflush(g_log);
}
static struct {
    int log = 0;
    int test = 0;
    int outW = 0, outH = 0;       // 0 = the monitor's resolution
    int real = 1;                 // show the picture in the window (tests: only when TAKR_PRESENT=1)
    int vsync = 1, vulkan = 0;    // vulkan: draw through DXVK (takremaster\\dxvk)
    float ui = 0, world = 0;      // output pixels per game pixel, 0 = automatic
    int unitTex = 1; int cardUnits = 1; int unitDetail = 0;           // units are rasterised 1, 2, 4 or 8 times larger, 0 = automatic
    int smooth = 1, hdTerrain = 1, hdSprites = 1, hdEffects = 1;
    int logicalW = 0, logicalH = 0; bool fog = true, ring = true, smoothUnits = true, fastRows = true, smallMem = false;
} cfg;

// ---------------------------------------------------------------- Glide state
struct TexInfo { int smallLod, largeLod, aspect, format; void *data; };
struct State {
    int ccFunc, ccFactor, ccLocal, ccOther, ccInvert;
    int acFunc, acFactor, acLocal, acOther, acInvert;
    int tcFunc, tcFactor, taFunc, taFactor, tcInvert, taInvert;
    int srcRGB, dstRGB, srcA, dstA;
    int atFunc, atRef;
    int ckMode; u32 ckValue;
    u32 constColor;
    int depthMode, depthFunc, depthMask, depthBias;
    int maskRGB, maskA;
    int clip[4];
    int minFilter, magFilter, clampS, clampT;
    u32 texAddr;
    int fog;                      // the fog of war, drawn from the smooth picture made of it
};
static State st;
static int g_w = 640, g_h = 480;
static struct { int off = 0; int on = 0; } g_layout[0x60];
static int g_layoutParam[0x60];
static int g_layoutMode[0x60];
static u32 g_palette[256]; static u64 g_paletteHash;
static u32 g_frame;
static int g_logFrame;            // log every draw of this frame
enum { P_FRAME, P_DRAW, P_UPLOAD, P_CONVERT, P_PACK, P_PRESENT, P_N };                      // where the frame time goes (log only)
static double g_ms[P_N], g_sum[P_N], g_msPerTick; static u32 g_draws, g_ups, g_sumDraws, g_slow; static double g_worst; static u64 g_upBytes;
static inline u64 tick() { LARGE_INTEGER q; QueryPerformanceCounter(&q); return q.QuadPart; }
struct Timer { int k; u64 t; Timer(int k) : k(k), t(cfg.log ? tick() : 0) {} ~Timer() { if (cfg.log) g_ms[k] += (tick() - t) * g_msPerTick; } };

static u64 hash64(const void *p, size_t n, u64 h = 0x9E3779B97F4A7C15ull) {
    const u8 *b = (const u8 *)p;
    while (n >= 8) { u64 v; memcpy(&v, b, 8); h = (h ^ v) * 0xff51afd7ed558ccdull; h ^= h >> 32; b += 8; n -= 8; }
    u64 v = 0; memcpy(&v, b, n); h = (h ^ v ^ n) * 0xc4ceb9fe1a85ec53ull; return h ^ (h >> 29);
}

// ---------------------------------------------------------------- D3D11
static ID3D11Device *dev; static ID3D11DeviceContext *ctx;
static IDXGISwapChain1 *swap;
static ID3D11Texture2D *rtTex, *dsTex; static ID3D11RenderTargetView *rtv; static ID3D11DepthStencilView *dsv;
static ID3D11VertexShader *vs; static ID3D11PixelShader *ps; static ID3D11InputLayout *il;
static ID3D11Buffer *vb, *cb;
static ID3D11Texture2D *cvPal; static ID3D11ShaderResourceView *cvPalV; static u64 cvPalHash, cvKey = ~0ull;      // colours of the units' pictures
static ID3D11RasterizerState *rs;
static ID3D11SamplerState *samp[2][2][2];
static int g_outW, g_outH;
static int g_winW, g_winH;             // the window: smaller than the output when the output is larger than the monitor
static HWND g_hwnd;
#define REL(x) do { if (x) { (x)->Release(); (x) = 0; } } while (0)

struct Vtx { float x, y, z; float c[4]; float s, t, q; float b[4]; };   // b: texture area of the primitive
struct CB {
    float scr[4];
    int cc[4]; int cc2[4];
    int ac[4]; int ac2[4];
    int tc[4]; int tc2[4];
    float konst[4];
    float key[4];
    float at[4];                  // func, ref, texture bound, -
    float hs[4];                  // texture coordinate scale of a packed texture
    float ex[4];                  // cut-out edges as coverage, colour premultiplied by it, HD texture, linear filter
};
static const int VBMAX = 65536;
static int g_vbAt = VBMAX;
static Vtx *g_batch; static int g_batchN;
static State g_batchState;

static const char *HLSL = R"(
cbuffer C : register(b0) { float4 scr; int4 cc, cc2, ac, ac2, tc, tc2; float4 konst; float4 key; float4 at; float4 hs; float4 ex; };
Texture2D tex : register(t0); SamplerState smp : register(s0); Texture2D<uint> uix : register(t1); Texture2D<uint4> upal : register(t2);
struct VI { float3 p : POSITION; float4 c : COLOR; float3 t : TEXCOORD; float4 b : BOUNDS; };
struct VO { float4 p : SV_Position; float4 c : COLOR; float3 t : TEXCOORD; nointerpolation float4 b : BOUNDS; };
VO vsmain(VI i) {
    VO o; o.p = float4(i.p.x * scr.x - 1, 1 - i.p.y * scr.y, i.p.z, 1); o.c = i.c; o.t = i.t; o.b = i.b; return o;
}
float3 fac3(int f, float3 loc, float la, float oa, float4 tx) {
    if (f == 1) return loc; if (f == 2) return oa; if (f == 3) return la; if (f == 4) return tx.a; if (f == 5) return tx.rgb;
    if (f == 8) return 1; if (f == 9) return 1 - loc; if (f == 10) return 1 - oa; if (f == 11) return 1 - la; if (f == 12) return 1 - tx.a;
    return 0;
}
float3 comb3(int fn, float3 f, float3 loc, float la, float3 oth) {
    if (fn == 1) return loc; if (fn == 2) return la;
    if (fn == 3) return f * oth; if (fn == 4) return f * oth + loc; if (fn == 5) return f * oth + la;
    if (fn == 6) return f * (oth - loc); if (fn == 7) return f * (oth - loc) + loc; if (fn == 8) return f * (oth - loc) + la;
    if (fn == 9) return f * -loc + loc; if (fn == 16) return f * -loc + la;
    return 0;
}
bool isKey(float4 c) { return (key.w > 0 && all(abs(c.rgb - key.rgb) < 0.6 / 255)) || (ex.x > 1 && c.a < 0.01); }      // ex.x = 2: transparent by alpha (pointers), the colour below it is the key colour too
// Bilinear filter that leaves the key colour out: returns the colour, cov = covered part.
float4 cutout(float2 uv, float2 sz, out float cov) {
    float2 p = uv * sz - 0.5, f = frac(p); int2 b = (int2)floor(p); float4 sum = 0; cov = 0;
    [unroll] for (int k = 0; k < 4; k++) {
        int2 o = int2(k & 1, k >> 1); float2 w2 = o ? f : 1 - f; float w = w2.x * w2.y;
        float4 c = tex.Load(int3(clamp(b + o, 0, (int2)sz - 1), 0)); if (!isKey(c)) { if (ex.x > 2.5) w *= c.a; sum += c * w; cov += w; }      // ex.x = 3: units, alpha = covered part of the pixel
    }
    return sum / max(cov, 1e-4);
}
// Fog of war: x = never seen, y = not seen now, both blurred. Cubic B-spline (four linear samples), then the edge is made narrower again.
float4 fogAt(float2 uv, float2 sz) {
    float2 p = uv * sz - 0.5, b = floor(p), f = p - b, f2 = f * f, f3 = f2 * f, w1 = (4 - 6 * f2 + 3 * f3) / 6, w3 = f3 / 6, g0 = (1 - f) * (1 - f) * (1 - f) / 6 + w1, g1 = 1 - g0;
    float2 h0 = (b - 0.5 + w1 / g0) / sz, h1 = (b + 1.5 + w3 / g1) / sz;
    float2 m = g0.y * (g0.x * tex.Sample(smp, h0).xy + g1.x * tex.Sample(smp, float2(h1.x, h0.y)).xy) + g1.y * (g0.x * tex.Sample(smp, float2(h0.x, h1.y)).xy + g1.x * tex.Sample(smp, h1).xy);
    m = smoothstep(0.22, 0.78, m); float g = (1 - m.x) * m.y * 8 / 15, a = m.x + g; return float4((g / max(a, 1e-4)).xxx, a);
}
// A unit: its picture has several colour numbers for every point of the screen. Weigh all of them near the point (a tent as wide as two
// points), exactly where the unit stands: smooth outlines, quiet textures, and no blur when it moves by a part of a point.
float4 unitAt(float2 uv, float2 sz, float4 b, out float cov) {
    float2 p = uv * sz, R = clamp(abs(ddx(p)) + abs(ddy(p)), 1, 4); p -= 0.5; int2 lo = max((int2)ceil(p - R), (int2)(b.xy * sz + 0.01)), hi = min((int2)floor(p + R), (int2)(b.zw * sz - 0.01)); float4 s = 0; float n = 0;
    [loop] for (int y = lo.y; y <= hi.y; y++) [loop] for (int x = lo.x; x <= hi.x; x++) {
        float2 w = saturate(1 - abs(float2(x, y) - p) / R); uint4 c = upal.Load(int3(uix.Load(int3(x, y, 0)), 0, 0)); if (c.a) { float k = w.x * w.y; s.rgb += c.rgb * (k * k); s.a += k * k; n += k; }
    }
    cov = saturate((n / (R.x * R.y) - 0.5) * 1.3 + 0.5); return float4(s.rgb / (max(s.a, 1e-5) * 255), 1);
}
float4 psmain(VO i) : SV_Target {
    float4 it = saturate(i.c);
    float4 tx = 0; float cov = 1;
    if (at.z > 0) {
        float2 sz; if (ex.x > 4.5) uix.GetDimensions(sz.x, sz.y); else tex.GetDimensions(sz.x, sz.y); float2 uv = i.t.xy / i.t.z * hs.xy, h = 0.5 / sz; float4 b = i.b * hs.xyxy;
        float2 lo = min(b.xy + h, b.zw), hi = max(b.zw - h, lo); if (ex.w > 0) uv = clamp(uv, lo, hi);
        if (ex.x > 4.5) tx = unitAt(uv, sz, b, cov);
        else if (ex.x > 3.5) tx = fogAt(uv, sz);
        else if (ex.z > 1.5) tx = tex.Sample(smp, uv);      // effects have an alpha channel of their own
        else if (ex.z > 0) { tx = tex.Sample(smp, uv); cov = tx.a; tx.a = 1; }
        else if (ex.x > 0) { tx = cutout(uv, sz, cov); if (ex.x > 2.5) tx.a = 1; }
        else { tx = tex.Sample(smp, uv); if (isKey(tx)) discard; }
        if (cov < 0.004) discard;
        // texture combine for one TMU: local = texel, other = 0
        float3 t3 = comb3(tc.x, fac3(tc.y, tx.rgb, tx.a, 0, 0), tx.rgb, tx.a, 0);
        float ta = comb3(tc.z, fac3(tc.w, tx.aaa, tx.a, 0, 0), tx.aaa, tx.a, 0).x;
        if (tc2.x) t3 = 1 - t3; if (tc2.y) ta = 1 - ta;
        tx = saturate(float4(t3, ta));
    }
    float al = ac.z == 0 ? it.a : konst.a;
    float ao = ac.w == 0 ? it.a : ac.w == 1 ? tx.a : konst.a;
    float3 cl = cc.z == 0 ? it.rgb : konst.rgb;
    float3 co = cc.w == 0 ? it.rgb : cc.w == 1 ? tx.rgb : konst.rgb;
    float a = saturate(comb3(ac.x, fac3(ac.y, al.xxx, al, ao, tx.aaaa), al.xxx, al, ao.xxx).x);
    if (ac2.x) a = 1 - a;
    float3 c = saturate(comb3(cc.x, fac3(cc.y, cl, al, ao, tx), cl, al, co));
    if (cc2.x) c = 1 - c;
    float r = at.y; int f = (int)at.x; const float e = 0.5 / 255;
    bool keep = f == 7 ? true : f == 0 ? false : f == 1 ? a < r - e : f == 2 ? abs(a - r) <= e : f == 3 ? a <= r + e : f == 4 ? a > r + e : f == 5 ? abs(a - r) > e : a >= r - e;
    if (!keep) discard;
    if (ex.y > 0) return float4(c * cov, ex.y > 1 ? cov : a * cov);
    return float4(c, a * cov);
}
)";

struct KeyBlend { u32 k; ID3D11BlendState *s; }; static KeyBlend blends[64]; static int nBlends;
struct KeyDepth { u32 k; ID3D11DepthStencilState *s; }; static KeyDepth depths[64]; static int nDepths;

static ID3D11BlendState *getBlend(State s, bool cover) {
    if (cover && s.srcRGB == 4 && s.dstRGB == 0) s.dstRGB = s.dstA = 5;      // opaque with soft edges: premultiplied colour
    u32 k = s.srcRGB | s.dstRGB << 4 | s.srcA << 8 | s.dstA << 12 | s.maskRGB << 16 | s.maskA << 17;
    for (int i = 0; i < nBlends; i++) if (blends[i].k == k) return blends[i].s;
    auto m = [](int f, bool src, bool alpha) {
        switch (f) {
            case 0: return D3D11_BLEND_ZERO; case 1: return D3D11_BLEND_SRC_ALPHA;
            case 2: return alpha ? (src ? D3D11_BLEND_DEST_ALPHA : D3D11_BLEND_SRC_ALPHA) : (src ? D3D11_BLEND_DEST_COLOR : D3D11_BLEND_SRC_COLOR);
            case 3: return D3D11_BLEND_DEST_ALPHA; case 4: return D3D11_BLEND_ONE; case 5: return D3D11_BLEND_INV_SRC_ALPHA;
            case 6: return alpha ? (src ? D3D11_BLEND_INV_DEST_ALPHA : D3D11_BLEND_INV_SRC_ALPHA) : (src ? D3D11_BLEND_INV_DEST_COLOR : D3D11_BLEND_INV_SRC_COLOR);
            case 7: return D3D11_BLEND_INV_DEST_ALPHA; case 15: return D3D11_BLEND_SRC_ALPHA_SAT;
        }
        return D3D11_BLEND_ONE;
    };
    D3D11_BLEND_DESC d = {}; auto &t = d.RenderTarget[0];
    t.SrcBlend = m(s.srcRGB, true, false); t.DestBlend = m(s.dstRGB, false, false); t.BlendOp = D3D11_BLEND_OP_ADD;
    t.SrcBlendAlpha = m(s.srcA, true, true); t.DestBlendAlpha = m(s.dstA, false, true); t.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    t.BlendEnable = !(t.SrcBlend == D3D11_BLEND_ONE && t.DestBlend == D3D11_BLEND_ZERO);
    t.RenderTargetWriteMask = (s.maskRGB ? 7 : 0) | (s.maskA ? 8 : 0);
    ID3D11BlendState *r = 0; dev->CreateBlendState(&d, &r);
    if (nBlends < 64) { blends[nBlends].k = k; blends[nBlends++].s = r; }
    return r;
}
static ID3D11DepthStencilState *getDepth(const State &s) {
    int on = s.depthMode != 0; u32 k = on ? (1 | s.depthFunc << 1 | (s.depthMask ? 16 : 0)) : 0;
    for (int i = 0; i < nDepths; i++) if (depths[i].k == k) return depths[i].s;
    D3D11_DEPTH_STENCIL_DESC d = {}; d.DepthEnable = on; d.DepthWriteMask = s.depthMask ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
    d.DepthFunc = (D3D11_COMPARISON_FUNC)(s.depthFunc + 1);
    ID3D11DepthStencilState *r = 0; dev->CreateDepthStencilState(&d, &r);
    if (nDepths < 64) { depths[nDepths].k = k; depths[nDepths++].s = r; }
    return r;
}

// ---------------------------------------------------------------- textures
struct Tex {
    u32 addr = 0, size = 0; int w = 0, h = 0, fmt = 0; u8 *raw = 0; size_t rawN = 0, rawCap = 0;
    u64 sum = 0, pal = 0, packPal = 0; bool dirty = true, summed = false; u32 uploads = 0;      // pal: palette of the converted picture, packPal: of the looked up one
    ID3D11Texture2D *t = 0; ID3D11ShaderResourceView *v = 0; int tw = 0, th = 0;
    ID3D11Texture2D *it = 0; ID3D11ShaderResourceView *iv = 0;      // a unit: its colour numbers
    int pack = -2;                // record in a texture pack, -1 = none, -2 = not looked up yet
    bool unit = false;            // a unit's picture
    u64 movie = 0;                // a piece of a small movie of the menu: its key in the pack
    u64 hash() { if (!summed) { sum = hash64(raw, rawN, fmt); summed = true; } return sum; }      // made only when it is needed: a moving unit is a new large picture in every frame
};
static Tex *g_tex[16384]; static int g_nTex;
static void dropViews(Tex *t) { REL(t->v); REL(t->t); REL(t->iv); REL(t->it); }
// The memory of dropped pictures is used again: new memory of this size is slow, and units change their pictures all the time.
static struct { u8 *p; size_t n; } g_spare[64]; static int g_nSpare;
static u8 *takeRaw(size_t n, size_t &cap) {
    int b = -1; for (int i = 0; i < g_nSpare; i++) if (g_spare[i].n >= n && g_spare[i].n <= n * 2 && (b < 0 || g_spare[i].n < g_spare[b].n)) b = i;
    if (b < 0) { cap = n; return (u8 *)malloc(n); }
    u8 *p = g_spare[b].p; cap = g_spare[b].n; g_spare[b] = g_spare[--g_nSpare]; return p;
}
static void giveRaw(u8 *p, size_t n) { if (p && n >= 0x4000 && g_nSpare < 64) { g_spare[g_nSpare].p = p; g_spare[g_nSpare++].n = n; } else free(p); }
static u32 *g_conv; static size_t g_convN;

static int texAt(u32 addr) { int a = 0, b = g_nTex; while (a < b) { int m = (a + b) / 2; if (g_tex[m]->addr < addr) a = m + 1; else b = m; } return a; }      // sorted by address
static Tex *findTex(u32 addr) { int i = texAt(addr); return i < g_nTex && g_tex[i]->addr == addr ? g_tex[i] : 0; }
static void addTex(Tex *t) { int i = texAt(t->addr); memmove(g_tex + i + 1, g_tex + i, (g_nTex - i) * sizeof *g_tex); g_tex[i] = t; g_nTex++; }
static void freeTex(int i) { Tex *t = g_tex[i]; dropViews(t); giveRaw(t->raw, t->rawCap); delete t; g_nTex--; memmove(g_tex + i, g_tex + i + 1, (g_nTex - i) * sizeof *g_tex); }
static int bpp(int f) { return f < 8 ? 1 : 2; }
static void lodDims(int lod, int aspect, int &w, int &h) {
    w = h = 1 << lod;
    if (aspect > 0) h = w >> aspect; else if (aspect < 0) w = h >> -aspect;
    if (w < 1) w = 1; if (h < 1) h = 1;
}
static u32 texBytes(const TexInfo *i) {
    u32 n = 0; int w, h;
    for (int l = i->smallLod; l <= i->largeLod; l++) { lodDims(l, i->aspect, w, h); n += w * h * bpp(i->format); }
    return (n + 15) & ~15u;
}
static inline u32 rgba(u32 r, u32 g, u32 b, u32 a) { return r | g << 8 | b << 16 | a << 24; }
static inline u32 cvt(int f, u32 v) {
    switch (f) {
        case 0: return rgba((v >> 5) * 255 / 7, (v >> 2 & 7) * 255 / 7, (v & 3) * 85, 255);
        case 2: return rgba(255, 255, 255, v); case 3: return rgba(v, v, v, 255);
        case 4: { u32 i = (v & 15) * 17; return rgba(i, i, i, (v >> 4) * 17); }
        case 5: { u32 c = g_palette[v]; return rgba(c >> 16 & 255, c >> 8 & 255, c & 255, 255); }
        case 10: { u32 r = v >> 11, g = v >> 5 & 63, b = v & 31; return rgba(r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2, 255); }
        case 11: { u32 r = v >> 10 & 31, g = v >> 5 & 31, b = v & 31; return rgba(r << 3 | r >> 2, g << 3 | g >> 2, b << 3 | b >> 2, v & 0x8000 ? 255 : 0); }
        case 12: return rgba((v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17, (v >> 12) * 17);
        case 13: { u32 i = v & 255; return rgba(i, i, i, v >> 8); }
        case 14: { u32 c = g_palette[v & 255]; return rgba(c >> 16 & 255, c >> 8 & 255, c & 255, v >> 8); }
    }
    return 0xffff00ff;
}
static u32 *convert(Tex *t) {
    Timer tm(P_CONVERT);
    size_t n = (size_t)t->w * t->h;
    if (g_convN < n) { free(g_conv); g_conv = (u32 *)malloc(n * 4); g_convN = n; }
    if (bpp(t->fmt) == 1) { u32 lut[256]; for (int i = 0; i < 256; i++) lut[i] = cvt(t->fmt, i); for (size_t i = 0; i < n; i++) g_conv[i] = lut[t->raw[i]]; }
    else { const u16 *p = (const u16 *)t->raw; for (size_t i = 0; i < n; i++) g_conv[i] = cvt(t->fmt, p[i]); }
    return g_conv;
}
// A unit's picture is drawn twice as large as the screen needs: four pixels make one, which gives smooth edges and more than 256 colours.
static u32 *convertUnit(const Tex *t, u32 key) {
    Timer tm(P_CONVERT); int w = t->w / 2, h = t->h / 2; size_t n = (size_t)w * h; if (g_convN < n) { free(g_conv); g_conv = (u32 *)malloc(n * 4); g_convN = n; }
    static u32 part[256]; static u64 pal; static u32 pk;      // red, green and blue in 10 bits each; 0 = transparent, the top bit = a visible pixel
    static u8 cnt[256]; if (pal != g_paletteHash || pk != key || !pal) { pal = g_paletteHash; pk = key; for (int i = 0; i < 256; i++) { u32 c = g_palette[i]; cnt[i] = (c & 0xffffff) != key; part[i] = cnt[i] ? (c >> 16 & 255) << 20 | (c >> 8 & 255) << 10 | (c & 255) : 0; } }
    int e = 0; while (e < 255 && cnt[e]) e++; const bool empty = !cnt[e]; const __m128i none = _mm_set1_epi8((char)e);      // the transparent colour
    for (int y = 0; y < h; y++) {
        const u8 *a = t->raw + y * 2 * t->w, *b = a + t->w; u32 *o = g_conv + (size_t)y * w;
        for (int x = 0; x < w; x++, a += 2, b += 2) {
            while (empty && x + 8 <= w && _mm_movemask_epi8(_mm_and_si128(_mm_cmpeq_epi8(_mm_loadu_si128((const __m128i *)a), none), _mm_cmpeq_epi8(_mm_loadu_si128((const __m128i *)b), none))) == 0xffff) { memset(o + x, 0, 32); x += 8; a += 16; b += 16; }
            if (x >= w) break;
            int k = cnt[a[0]] + cnt[a[1]] + cnt[b[0]] + cnt[b[1]]; if (!k) { o[x] = 0; continue; }
            u32 c = part[a[0]] + part[a[1]] + part[b[0]] + part[b[1]], R = c >> 20, G = c >> 10 & 1023, B = c & 1023;
            o[x] = k == 4 ? rgba((R + 2) >> 2, (G + 2) >> 2, (B + 2) >> 2, 255) : rgba(R / k, G / k, B / k, k * 255 / 4);
        }
    }
    return g_conv;
}
static void writeBmp(const char *path, const u32 *px, int w, int h, int stridePx) {
    FILE *f = fopen(path, "wb"); if (!f) return;
    u8 hd[54] = { 'B', 'M' }; u32 sz = 54 + w * h * 4; memcpy(hd + 2, &sz, 4); hd[10] = 54; hd[14] = 40; int nh = -h;
    memcpy(hd + 18, &w, 4); memcpy(hd + 22, &nh, 4); hd[26] = 1; hd[28] = 32; fwrite(hd, 1, 54, f);
    u32 *row = (u32 *)malloc(w * 4);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) { u32 c = px[y * stridePx + x]; row[x] = (c & 0xff00ff00) | (c >> 16 & 255) | (c & 255) << 16; }
        fwrite(row, 4, w, f);
    }
    free(row); fclose(f);
}
static int g_dumpTex;

// ---------------------------------------------------------------- high resolution texture packs
#pragma pack(push, 1)
struct TerRec { u8 sig[768]; u64 off; u32 size; u16 w, mips; u32 name, xy; };             // found by its look: 16x16 average colours
struct SprRec { u64 key; u64 off; u32 size; u16 W, H, w, h, mips, pad; };                // found by the hash of the uploaded data (and of the palette); W x H = whole texture, w x h = stored part
struct PicRec { u64 key; u16 W, H, w, h; u8 sig[576]; };                                 // pictures from jpg files, found by their look: 16x12 average colours
struct FxRec { u64 key; u64 off; u32 size; u16 W, H, w, h, mips, pad, smp[16]; };         // effects: found by the w x h pixels of the frame, what lies around them in the texture is old memory; smp: 4x4 of these pixels
#pragma pack(pop)
struct Loaded { ID3D11ShaderResourceView *v; u32 size, used; };
static TerRec *g_ter; static int g_nTer; static Loaded *g_terL; static HANDLE g_terF = INVALID_HANDLE_VALUE;
static SprRec *g_spr; static int g_nSpr; static Loaded *g_sprL; static HANDLE g_sprF = INVALID_HANDLE_VALUE;
static PicRec *g_pic; static int g_nPic; static u64 g_hdLimit = 768ull << 20;
static FxRec *g_fx; static int g_nFx; static Loaded *g_fxL; static HANDLE g_fxF = INVALID_HANDLE_VALUE;
static u8 *g_det, *g_fine;
static u64 g_hdBytes; static u32 g_hdHit, g_hdMiss;
static void *loadFile(const char *p, size_t &n) {
    FILE *f = fopen(p, "rb"); if (!f) return 0; fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET); void *d = malloc(n + 1); if (d) n = fread(d, 1, n, f); fclose(f); return d;
}
static void openPacks() {
    char p[MAX_PATH]; size_t n;
    snprintf(p, sizeof p, "%stakremaster\\terrain.bin", g_dir); if (cfg.hdTerrain) g_terF = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
    if (g_terF != INVALID_HANDLE_VALUE) { snprintf(p, sizeof p, "%stakremaster\\terrain.idx", g_dir); g_ter = (TerRec *)loadFile(p, n); g_nTer = g_ter ? (int)(n / sizeof(TerRec)) : 0; g_terL = (Loaded *)calloc(g_nTer + 1, sizeof(Loaded));
        snprintf(p, sizeof p, "%stakremaster\\terrain.det", g_dir); g_det = (u8 *)loadFile(p, n); if (g_det && n == (size_t)g_nTer * 1088) g_fine = g_det + g_nTer * 64; else if (g_det && n != (size_t)g_nTer * 64) { free(g_det); g_det = 0; } }
    snprintf(p, sizeof p, "%stakremaster\\sprites.bin", g_dir); if (cfg.hdSprites) g_sprF = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
    if (g_sprF != INVALID_HANDLE_VALUE) { snprintf(p, sizeof p, "%stakremaster\\sprites.idx", g_dir); g_spr = (SprRec *)loadFile(p, n); g_nSpr = g_spr ? (int)(n / sizeof(SprRec)) : 0; g_sprL = (Loaded *)calloc(g_nSpr + 1, sizeof(Loaded));
        snprintf(p, sizeof p, "%stakremaster\\sprites.pic", g_dir); g_pic = (PicRec *)loadFile(p, n); g_nPic = g_pic ? (int)(n / sizeof(PicRec)) : 0; }
    snprintf(p, sizeof p, "%stakremaster\\effects.bin", g_dir); if (cfg.hdEffects) g_fxF = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
    if (g_fxF != INVALID_HANDLE_VALUE) { snprintf(p, sizeof p, "%stakremaster\\effects.idx", g_dir); g_fx = (FxRec *)loadFile(p, n); g_nFx = g_fx ? (int)(n / sizeof(FxRec)) : 0; g_fxL = (Loaded *)calloc(g_nFx + 1, sizeof(Loaded)); }
    auto whole = [](HANDLE f, u64 end) { LARGE_INTEGER z; return f != INVALID_HANDLE_VALUE && GetFileSizeEx(f, &z) && (u64)z.QuadPart >= end; };      // an unfinished copy: play without this pack
    u64 e = 0; for (int i = 0; i < g_nTer; i++) if (g_ter[i].off + g_ter[i].size > e) e = g_ter[i].off + g_ter[i].size; if (g_nTer && !whole(g_terF, e)) { logf("terrain.bin is too short"); g_nTer = 0; }
    e = 0; for (int i = 0; i < g_nSpr; i++) if (g_spr[i].off + g_spr[i].size > e) e = g_spr[i].off + g_spr[i].size; if (g_nSpr && !whole(g_sprF, e)) { logf("sprites.bin is too short"); g_nSpr = g_nPic = 0; }
    e = 0; for (int i = 0; i < g_nFx; i++) if (g_fx[i].off + g_fx[i].size > e) e = g_fx[i].off + g_fx[i].size; if (g_nFx && !whole(g_fxF, e)) { logf("effects.bin is too short"); g_nFx = 0; }
    logf("packs: %d terrain pieces, %d sprites, %d pictures, %d effects", g_nTer, g_nSpr, g_nPic, g_nFx);
}
static ID3D11ShaderResourceView *loadPacked(HANDLE f, u64 off, u32 size, int w, int h, int mips, DXGI_FORMAT fmt, int blockBytes) {
    static u8 *buf; static u32 cap; if (cap < size) { free(buf); buf = (u8 *)malloc(size); cap = size; }
    LARGE_INTEGER o; o.QuadPart = off; DWORD got = 0; if (!SetFilePointerEx(f, o, 0, FILE_BEGIN) || !ReadFile(f, buf, size, &got, 0) || got != size) return 0;
    D3D11_SUBRESOURCE_DATA d[14] = {}; u32 at = 0;
    for (int i = 0, sw = w, sh = h; i < mips && i < 14; i++, sw = (sw + 1) / 2, sh = (sh + 1) / 2) { int bw = (sw + 3) / 4, bh = (sh + 3) / 4; d[i].pSysMem = buf + at; d[i].SysMemPitch = bw * blockBytes; at += bw * bh * blockBytes; }
    if (at > size) return 0;
    D3D11_TEXTURE2D_DESC t = {}; t.Width = w; t.Height = h; t.MipLevels = mips; t.ArraySize = 1; t.Format = fmt; t.SampleDesc.Count = 1; t.Usage = D3D11_USAGE_IMMUTABLE; t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D *x = 0; ID3D11ShaderResourceView *v = 0; if (FAILED(dev->CreateTexture2D(&t, d, &x))) return 0;
    dev->CreateShaderResourceView(x, 0, &v); x->Release(); return v;
}
static void evict() {
    static int n; if (!(n++ & 15)) { MEMORYSTATUSEX m; m.dwLength = sizeof m; if (GlobalMemoryStatusEx(&m) && m.ullAvailVirtual < 400ull << 20) { u64 l = g_hdBytes / 4 * 3; if (l < 64ull << 20) l = 64ull << 20; if (l < g_hdLimit) { g_hdLimit = l; logf("address space is short, packed textures limited to %u MB", (u32)(l >> 20)); } } }                 // the game has only 2 GB of address space, keep the least recently used textures out of it
    while (g_hdBytes > g_hdLimit) {
        Loaded *o = 0; for (int i = 0; i < g_nTer; i++) if (g_terL[i].v && (!o || g_terL[i].used < o->used)) o = &g_terL[i];
        for (int i = 0; i < g_nSpr; i++) if (g_sprL[i].v && (!o || g_sprL[i].used < o->used)) o = &g_sprL[i];
        for (int i = 0; i < g_nFx; i++) if (g_fxL[i].v && (!o || g_fxL[i].used < o->used)) o = &g_fxL[i];
        if (!o || o->used + 2 > g_frame) return; REL(o->v); g_hdBytes -= o->size;
    }
}
// Terrain is uploaded as 256-colour pieces of the original pictures: find the picture that looks the same.
static int findTerrain(Tex *t, const u32 *px) {
    if (!g_nTer || t->fmt != 5 || t->w != t->h || t->w < 64 || t->w > 256) return -1;
    u8 sig[768]; int c = t->w / 16;
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        u32 r = 0, g = 0, b = 0; for (int j = 0; j < c; j++) for (int i = 0; i < c; i++) { u32 v = px[(y * c + j) * t->w + x * c + i]; r += v & 255; g += v >> 8 & 255; b += v >> 16 & 255; }
        u8 *o = sig + (y * 16 + x) * 3; o[0] = r / (c * c); o[1] = g / (c * c); o[2] = b / (c * c);
    }
    // Roughness of 8x8 cells tells pictures with the same average colours apart (tools/terrain_detail.py).
    int det[64] = {}, n = t->w / 2, q = n / 8; static int yv[128 * 128];
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) { int m = 0; for (int k = 0; k < 4; k++) { u32 v = px[(y * 2 + (k >> 1)) * t->w + x * 2 + (k & 1)]; m += (v & 255) + (v >> 8 & 255) + (v >> 16 & 255); } yv[y * n + x] = m; }
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) det[y / q * 8 + x / q] += (x + 1 < n ? abs(yv[y * n + x + 1] - yv[y * n + x]) : 0) + (y + 1 < n ? abs(yv[(y + 1) * n + x] - yv[y * n + x]) : 0);
    for (int k = 0; k < 64; k++) { det[k] /= q * q * 6; if (det[k] > 255) det[k] = 255; }
    // Unused parts of a picture are black, in the game they all have one dark colour of the palette.
    static u16 *used; if (!used) { used = (u16 *)calloc(g_nTer, 2); for (int i = 0; i < g_nTer; i++) for (int k = 0; k < 768; k += 3) { const u8 *a = g_ter[i].sig + k; used[i] += a[0] > 3 || a[1] > 3 || a[2] > 3; } }
    enum { NC = 32 }; int ci[NC], nc = 0, keep = g_fine ? NC : 1; u32 cs[NC], cd[NC];      // the best candidates; the right picture differs by up to 1.4 levels (rounding to 256 colours), others by 50 and more
    for (int i = 0; i < g_nTer; i++) {
        if (g_ter[i].w != t->w * 4 || used[i] < 8) continue; u32 d = 0, lim = nc == keep && cs[nc - 1] < 1536 ? cs[nc - 1] : 1536; const u8 *a = g_ter[i].sig, *u = 0;
        for (int k = 0; k < 768 && d < lim; k += 48) for (int c = k; c < k + 48; c += 3) {
            const u8 *o = a + c, *g = sig + c;
            if (o[0] <= 3 && o[1] <= 3 && o[2] <= 3) { if (!u) u = g; o = u; if (g[0] > 24 || g[1] > 24 || g[2] > 24) d = 1 << 20; }
            d += abs((int)o[0] - (int)g[0]) + abs((int)o[1] - (int)g[1]) + abs((int)o[2] - (int)g[2]);
        }
        if (d >= lim) continue; u32 e = 0; if (g_det) for (int k = 0; k < 64; k++) e += abs((int)g_det[i * 64 + k] - det[k]);
        e = d + e * 3; if (nc == keep && e >= cs[nc - 1]) continue; int z = nc < keep ? nc++ : nc - 1; while (z && cs[z - 1] > e) { cs[z] = cs[z - 1]; ci[z] = ci[z - 1]; cd[z] = cd[z - 1]; z--; } cs[z] = e; ci[z] = i; cd[z] = d;
    }
    int at = nc ? 0 : -1;
    if (nc > 1) {      // look-alikes: compare the brightness of 32x32 cells, without the common difference (the game's colours are a bit off)
        int m = t->w / 32; static int f[1024]; memset(f, 0, sizeof f); u32 bs = ~0u;
        for (int y = 0; y < t->w; y++) for (int x = 0; x < t->w; x++) { u32 v = px[y * t->w + x]; f[y / m * 32 + x / m] += (v & 255) + (v >> 8 & 255) + (v >> 16 & 255); }
        for (int k = 0; k < 1024; k++) f[k] /= 3 * m * m;
        for (int c = 0; c < nc; c++) {
            const u8 *g = g_fine + (size_t)ci[c] * 1024; int hist[512] = {}, mid = 0, a = 0; for (int k = 0; k < 1024; k++) hist[f[k] - g[k] + 255]++; while ((a += hist[mid]) < 512) mid++; mid -= 255;
            u32 sum = 0, big = 0; for (int k = 0; k < 1024; k++) { u32 v = abs(f[k] - g[k] - mid); sum += v; if (v > big) big = v; } sum += big * 32; if (sum < bs) { bs = sum; at = c; }
        }
    }
    int best = at < 0 ? -1 : ci[at]; u32 bd = at < 0 ? 0 : cd[at];
    if (cfg.log) logf("terrain %016llx %dx%d -> %d name %08x at %d,%d difference %.2f", (unsigned long long)t->hash(), t->w, t->h, best, best >= 0 ? g_ter[best].name : 0, best >= 0 ? g_ter[best].xy & 0xffff : 0, best >= 0 ? g_ter[best].xy >> 16 : 0, bd / 768.f);
    return best;
}
static int findSprite(u64 key) {
    int a = 0, b = g_nSpr; while (a < b) { int m = (a + b) / 2; if (g_spr[m].key < key) a = m + 1; else b = m; }
    return a < g_nSpr && g_spr[a].key == key ? a : -1;
}
static int findPicture(Tex *t) {
    if (!g_nPic || t->fmt != 11) return -1; const u16 *px = (const u16 *)t->raw; int best = -1; u32 bd = 576 * 6;
    int w = 0, h = 0; static u8 sig[576];
    for (int i = 0; i < g_nPic; i++) {
        const PicRec &r = g_pic[i]; if (r.W != t->w || r.H != t->h) continue;
        if (r.w != w || r.h != h) {
            w = r.w; h = r.h; static u32 sum[192][4]; memset(sum, 0, sizeof sum);
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { u32 c = px[y * t->w + x], *o = sum[y * 12 / h * 16 + x * 16 / w]; u32 R = c >> 10 & 31, G = c >> 5 & 31, B = c & 31; o[0] += R << 3 | R >> 2; o[1] += G << 3 | G >> 2; o[2] += B << 3 | B >> 2; o[3]++; }
            for (int k = 0; k < 192; k++) for (int q = 0; q < 3; q++) sig[k * 3 + q] = sum[k][3] ? sum[k][q] / sum[k][3] : 0;
        }
        u32 d = 0; for (int k = 0; k < 576 && d < bd; k++) d += abs((int)sig[k] - (int)r.sig[k]);
        if (d < bd) { bd = d; best = i; }
    }
    if (best >= 0 && cfg.log) logf("picture %016llx %dx%d -> %d difference %.2f", (unsigned long long)t->hash(), t->w, t->h, best, bd / 576.f);
    return best >= 0 ? findSprite(g_pic[best].key) : -1;
}
static int findEffect(const Tex *t) {
    if (!g_nFx || t->fmt != 12) return -1; const u16 *px = (const u16 *)t->raw; int best = -1;
    for (int i = 0; i < g_nFx; i++) {
        const FxRec &r = g_fx[i]; if (r.W != t->w * 4 || r.H != t->h * 4) continue; int w = r.w / 4, h = r.h / 4; bool same = true;
        if (w > t->w || h > t->h || (best >= 0 && r.w * r.h <= g_fx[best].w * g_fx[best].h)) continue;
        for (int k = 0; k < 16 && same; k++) same = px[(2 * (k >> 2) + 1) * h / 8 * t->w + (2 * (k & 3) + 1) * w / 8] == r.smp[k];
        if (!same) continue; static u16 buf[256 * 256]; for (int y = 0; y < h; y++) memcpy(buf + y * w, px + y * t->w, w * 2);
        if (hash64(buf, (size_t)w * h * 2, 12ull | (u64)w << 16 | (u64)h << 32) == r.key) best = i;
    }
    return best;
}
static bool g_hdFx;                    // the packed texture used last is an effect
static float g_hdS = 1, g_hdT = 1;     // whole texture / stored part of the packed texture used last
static ID3D11ShaderResourceView *hdOf(Tex *t, bool ground) {
    Timer tm(P_PACK); bool pal = t->fmt == 5 || t->fmt == 14; if (pal && t->packPal != g_paletteHash) { t->pack = -2; t->packPal = g_paletteHash; }
    if (t->pack == -2) {
        t->pack = !g_nSpr ? -1 : t->movie ? findSprite(t->movie) : findSprite(pal ? t->hash() ^ g_paletteHash * 3 : t->hash()); if (t->pack < 0 && !pal && !t->movie) t->pack = findPicture(t); if (t->pack >= 0) t->pack += 1 << 24;
        else if (t->fmt == 12) { t->pack = findEffect(t); if (t->pack >= 0) t->pack += 2 << 24; }
        else if (!ground) t->pack = -1;
        else { static u64 kh[4096]; static int kv[4096]; int k = (int)(t->hash() ^ g_paletteHash) & 4095; u64 h = t->hash() ^ g_paletteHash * 3; if (kh[k] != h) { kv[k] = findTerrain(t, convert(t)); kh[k] = h; } t->pack = kv[k]; }
        if (t->pack >= 0) g_hdHit++; else g_hdMiss++;
        if (cfg.test && t->pack < 0 && !ground && !t->movie) {      // which pictures still have no 4x version
            logf("no 4x %016llx %dx%d fmt %d", (unsigned long long)t->hash(), t->w, t->h, t->fmt); char p[MAX_PATH]; snprintf(p, sizeof p, "%sdump\\miss_%016llx_%dx%d_%d.raw", g_out, (unsigned long long)t->hash(), t->w, t->h, t->fmt);
            if (FILE *f = fopen(p, "wb")) { fwrite(t->raw, 1, t->rawN, f); if (pal) fwrite(g_palette, 1, 1024, f); fclose(f); }
        }
    }
    if (t->pack < 0) return 0;
    int kind = t->pack >> 24, i = t->pack & 0xffffff; bool spr = kind == 1; g_hdFx = kind == 2; Loaded &l = g_hdFx ? g_fxL[i] : spr ? g_sprL[i] : g_terL[i]; l.used = g_frame;
    g_hdS = spr ? (float)g_spr[i].W / g_spr[i].w : 1; g_hdT = spr ? (float)g_spr[i].H / g_spr[i].h : 1; if (g_hdFx) { g_hdS = (float)g_fx[i].W / g_fx[i].w; g_hdT = (float)g_fx[i].H / g_fx[i].h; }
    if (!l.v) {
        // Reading from a slow disk must not stop the game: at most 8 ms per frame, the rest is drawn from the original texture until its turn comes.
        static u32 frame; static double spent; if (frame != g_frame) { frame = g_frame; spent = 0; } if (spent > (t->movie ? 40 : 8)) return 0;      // (a movie that is sharp in one frame and not in the next one would flicker)
        u64 q0 = tick();
        evict();
        if (g_hdFx) { FxRec &r = g_fx[i]; l.v = loadPacked(g_fxF, r.off, r.size, r.w, r.h, r.mips, DXGI_FORMAT_BC7_UNORM, 16); l.size = r.size; }
        else if (spr) { SprRec &r = g_spr[i]; l.v = loadPacked(g_sprF, r.off, r.size, r.w, r.h, r.mips, DXGI_FORMAT_BC7_UNORM, 16); l.size = r.size; }
        else { TerRec &r = g_ter[i]; l.v = loadPacked(g_terF, r.off, r.size, r.w, r.w, r.mips, DXGI_FORMAT_BC1_UNORM, 8); l.size = r.size; }
        if (!l.v) { logf("cannot load packed texture %d", i); t->pack = -1; return 0; }
        g_hdBytes += l.size; spent += (tick() - q0) * g_msPerTick;
    }
    return l.v;
}
// The picture of a unit goes to the card as the game drew it, with the palette; the shader does the rest.
static bool cardUnit(Tex *t, u32 key) {
    if (!cvPalV) return false; Timer tm(P_CONVERT);
    if (!t->iv || t->tw != t->w || t->th != t->h) {      // (the game may put a picture of another size at the same address)
        dropViews(t); D3D11_TEXTURE2D_DESC d = {}; d.Width = t->w; d.Height = t->h; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_R8_UINT; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(dev->CreateTexture2D(&d, 0, &t->it)) || FAILED(dev->CreateShaderResourceView(t->it, 0, &t->iv))) { logf("no memory of the card for a unit %dx%d", t->w, t->h); dropViews(t); return false; }
        t->tw = t->w; t->th = t->h; t->dirty = true;
    }
    if (cvKey != key || cvPalHash != g_paletteHash) {
        cvKey = key; cvPalHash = g_paletteHash; u32 c[256]; for (int i = 0; i < 256; i++) { u32 q = g_palette[i] & 0xffffff; c[i] = q == key ? 0 : rgba(q >> 16, q >> 8 & 255, q & 255, 1); }
        ctx->UpdateSubresource(cvPal, 0, 0, c, 1024, 0);
    }
    if (t->dirty) ctx->UpdateSubresource(t->it, 0, 0, t->raw, t->w, 0);
    t->dirty = false; return true;
}
static ID3D11ShaderResourceView *bindTex(Tex *t, bool &hd, bool ground, bool half, u32 key) {
    hd = false; bool pal = t->fmt == 5 || t->fmt == 14, fresh = t->v && !t->dirty && t->tw == (half ? t->w / 2 : t->w) && (!pal || t->pal == g_paletteHash);
    if (!half && (g_nTer || g_nSpr || g_nFx)) if (ID3D11ShaderResourceView *v = hdOf(t, ground)) { hd = true; if (!g_dumpTex) return v; }
    if (half && !g_dumpTex && cardUnit(t, key)) return t->iv;
    if (fresh) return t->v;
    u32 *px = half ? convertUnit(t, key) : convert(t); int W = half ? t->w / 2 : t->w, H = half ? t->h / 2 : t->h;
    if (!t->t || t->tw != W || t->th != H) {
        dropViews(t);
        D3D11_TEXTURE2D_DESC d = {}; d.Width = W; d.Height = H; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(dev->CreateTexture2D(&d, 0, &t->t))) { logf("CreateTexture2D %dx%d failed", t->w, t->h); return 0; }
        dev->CreateShaderResourceView(t->t, 0, &t->v); t->tw = W; t->th = H;
    }
    ctx->UpdateSubresource(t->t, 0, 0, px, W * 4, 0);
    t->dirty = false; t->pal = g_paletteHash;
    if (g_dumpTex) {                  // raw data and palette, to build a sprite pack from
        char p[MAX_PATH]; snprintf(p, sizeof p, "%sdump\\%016llx_%d_%dx%d.raw", g_out, (unsigned long long)t->hash(), t->fmt, t->w, t->h);
        if (GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES) { FILE *f = fopen(p, "wb"); if (f) { fwrite(t->raw, 1, t->rawN, f); if (pal) fwrite(g_palette, 4, 256, f); fclose(f); } }
    }
    return hd ? hdOf(t, ground) : t->v;
}

// ---------------------------------------------------------------- drawing
static bool g_scaled;                 // the output is larger than the game's picture
static bool unitHalf();               // units are drawn at least twice as large as they are shown
static ID3D11SamplerState *getSampler(const State &s, bool linear) {
    int f = linear || s.magFilter || s.minFilter ? 1 : 0, u = s.clampS == 1, v = s.clampT == 1;
    ID3D11SamplerState *&r = samp[f][u][v];
    if (!r) {
        D3D11_SAMPLER_DESC d = {}; d.Filter = f ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : D3D11_FILTER_MIN_MAG_MIP_POINT;
        d.AddressU = u ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP; d.AddressV = v ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP; d.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        d.MaxLOD = D3D11_FLOAT32_MAX; d.MaxAnisotropy = 1; d.MipLODBias = -0.35f; dev->CreateSamplerState(&d, &r);
    }
    return r;
}
static bool usesTexture(const State &s) {
    auto fac = [](int f) { return f == 4 || f == 5 || f == 12; };
    return s.ccOther == 1 || (s.acOther == 1 && s.acFunc >= 3 && s.acFunc <= 8) || (s.ccFunc >= 3 && fac(s.ccFactor)) || (s.acFunc >= 3 && fac(s.acFactor));      // (plain lines keep "alpha from the picture" set but do not use it: the ring of a selected unit)
}
static ID3D11Texture2D *g_fogT; static ID3D11ShaderResourceView *g_fogV;
static void flush() {
    if (!g_batchN || !dev) { g_batchN = 0; return; }
    Timer tm(P_DRAW); g_draws++;
    const State &s = g_batchState;
    if (g_vbAt + g_batchN > VBMAX) g_vbAt = 0;
    D3D11_MAPPED_SUBRESOURCE m; int first = g_vbAt;
    if (FAILED(ctx->Map(vb, 0, first ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD, 0, &m))) { g_batchN = 0; return; }
    memcpy((Vtx *)m.pData + first, g_batch, g_batchN * sizeof(Vtx)); ctx->Unmap(vb, 0); g_vbAt += g_batchN;
    CB c = {};
    c.scr[0] = 2.0f / g_outW; c.scr[1] = 2.0f / g_outH;
    c.cc[0] = s.ccFunc; c.cc[1] = s.ccFactor; c.cc[2] = s.ccLocal; c.cc[3] = s.ccOther; c.cc2[0] = s.ccInvert;
    c.ac[0] = s.acFunc; c.ac[1] = s.acFactor; c.ac[2] = s.acLocal; c.ac[3] = s.acOther; c.ac2[0] = s.acInvert;
    c.tc[0] = s.tcFunc; c.tc[1] = s.tcFactor; c.tc[2] = s.taFunc; c.tc[3] = s.taFactor; c.tc2[0] = s.tcInvert; c.tc2[1] = s.taInvert;
    c.konst[0] = (s.constColor >> 16 & 255) / 255.f; c.konst[1] = (s.constColor >> 8 & 255) / 255.f; c.konst[2] = (s.constColor & 255) / 255.f; c.konst[3] = (s.constColor >> 24) / 255.f;
    c.key[0] = (s.ckValue >> 16 & 255) / 255.f; c.key[1] = (s.ckValue >> 8 & 255) / 255.f; c.key[2] = (s.ckValue & 255) / 255.f; c.key[3] = s.ckMode ? 1.f : 0.f;
    c.at[0] = (float)s.atFunc; c.at[1] = s.atRef / 255.f;
    ID3D11ShaderResourceView *v = 0; bool hd = false, smooth = g_scaled && cfg.smooth;
    bool inner = true, half = false, fx = false; int fmt = -1;
    if (s.fog) v = g_fogV; else if (usesTexture(s)) { Tex *t = findTex(s.texAddr); if (t) { half = cfg.smooth && t->unit && unitHalf() && s.ckMode && t->fmt == 5 && t->w > 1 && t->h > 1; v = bindTex(t, hd, !s.ckMode, half, s.ckValue & 0xffffff); fx = hd && g_hdFx; inner = fx || t->fmt != 12; fmt = t->fmt; } }
    c.at[2] = v ? 1.f : 0.f; bool cover = v && !fx && (hd || (smooth && s.ckMode)), alpha = v && !hd && smooth && !s.ckMode && fmt == 11 && s.srcRGB == 1 && s.dstRGB == 5;
    c.hs[0] = hd ? g_hdS : 1; c.hs[1] = hd ? g_hdT : 1; bool card = half && v && v != findTex(s.texAddr)->v; c.ex[0] = card ? 5.f : half && v ? 3.f : cover ? 1.f : alpha ? 2.f : 0.f; c.ex[1] = cover && s.srcRGB == 4 ? (s.dstRGB == 0 ? 2.f : 1.f) : 0.f; c.ex[2] = fx ? 2.f : hd ? 1.f : 0.f; c.ex[3] = (smooth || hd) && inner ? 1.f : 0.f; if (s.fog) { c.ex[0] = 4; c.ex[1] = c.ex[2] = c.ex[3] = 0; }
    ctx->UpdateSubresource(cb, 0, 0, &c, 0, 0);
    UINT stride = sizeof(Vtx), off = 0;
    ctx->IASetVertexBuffers(0, 1, &vb, &stride, &off); ctx->IASetInputLayout(il); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vs, 0, 0); ctx->PSSetShader(ps, 0, 0); ctx->VSSetConstantBuffers(0, 1, &cb); ctx->PSSetConstantBuffers(0, 1, &cb);
    ID3D11ShaderResourceView *views[3] = { card ? 0 : v, card ? v : 0, card ? cvPalV : 0 }; ctx->PSSetShaderResources(0, 3, views); ID3D11SamplerState *sm = getSampler(s, smooth || hd || half || s.fog); ctx->PSSetSamplers(0, 1, &sm);
    float bf[4] = {}; ctx->OMSetBlendState(getBlend(s, cover), bf, ~0u); ctx->OMSetDepthStencilState(getDepth(s), 0); ctx->OMSetRenderTargets(1, &rtv, dsv);
    ctx->RSSetState(rs);
    D3D11_VIEWPORT vp = { 0, 0, (float)g_outW, (float)g_outH, 0, 1 }; ctx->RSSetViewports(1, &vp);
    D3D11_RECT r = { s.clip[0], s.clip[1], s.clip[2], s.clip[3] };
    ctx->RSSetScissorRects(1, &r);
    ctx->Draw(g_batchN, first);
    g_batchN = 0;
}
static State g_cur;                   // state of the primitive being drawn, clip window in output pixels
static Vtx *emit(int n) {
    if (g_batchN && (g_batchN + n > VBMAX || memcmp(&g_batchState, &g_cur, sizeof g_cur))) flush();
    if (!g_batchN) g_batchState = g_cur;
    Vtx *r = g_batch + g_batchN; g_batchN += n; return r;
}
static float g_texScaleS = 1 / 256.f, g_texScaleT = 1 / 256.f;
static void texScale() {
    Tex *t = findTex(st.texAddr); g_texScaleS = g_texScaleT = 1 / 256.f;
    if (t) { if (t->w > t->h) g_texScaleT *= (float)t->w / t->h; else if (t->h > t->w) g_texScaleS *= (float)t->h / t->w; }
}
static void rd(const void *p, Vtx &v) {
    const u8 *b = (const u8 *)p; auto F = [&](int id) { return *(const float *)(b + g_layoutParam[id]); };
    v.x = F(1); v.y = F(1 + 0) , v.y = *(const float *)(b + g_layoutParam[1] + 4);
    v.z = g_layoutMode[2] ? F(2) / 65535.f : 0; if (v.z < 0) v.z = 0; if (v.z > 1) v.z = 1;
    float q = g_layoutMode[4] ? F(4) : 1; if (g_layoutMode[0x50]) q = F(0x50);
    if (g_layoutMode[0x30]) { u32 c = *(const u32 *)(b + g_layoutParam[0x30]); v.c[0] = (c >> 16 & 255) / 255.f; v.c[1] = (c >> 8 & 255) / 255.f; v.c[2] = (c & 255) / 255.f; v.c[3] = (c >> 24) / 255.f; }
    else {
        if (g_layoutMode[0x20]) { const float *c = (const float *)(b + g_layoutParam[0x20]); v.c[0] = c[0] / 255.f; v.c[1] = c[1] / 255.f; v.c[2] = c[2] / 255.f; } else v.c[0] = v.c[1] = v.c[2] = 1;
        v.c[3] = g_layoutMode[0x10] ? F(0x10) / 255.f : 1;
    }
    if (g_layoutMode[0x40]) { const float *s = (const float *)(b + g_layoutParam[0x40]); v.s = s[0] * g_texScaleS; v.t = s[1] * g_texScaleT; } else v.s = v.t = 0;
    v.q = q != 0 ? q : 1;
}
static const char *stateStr(const State &s) {
    static char b[256]; Tex *t = usesTexture(s) ? findTex(s.texAddr) : 0;
    snprintf(b, sizeof b, "cc%d,%d,%d,%d ac%d,%d,%d,%d bl%d,%d at%d,%d ck%d,%06x k%08x z%d,%d,%d f%d cl%d,%d,%d,%d tex %016llx %dx%d f%d", s.ccFunc, s.ccFactor, s.ccLocal, s.ccOther, s.acFunc, s.acFactor, s.acLocal, s.acOther,
             s.srcRGB, s.dstRGB, s.atFunc, s.atRef, s.ckMode, s.ckValue & 0xffffff, s.constColor, s.depthMode, s.depthFunc, s.depthMask, s.magFilter, s.clip[0], s.clip[1], s.clip[2], s.clip[3], t ? (unsigned long long)t->hash() : 0ull, t ? t->w : 0, t ? t->h : 0, t ? t->fmt : -1);
    return b;
}
static const char *stackStr() {
    static char b[160]; int n = 0; u32 *f = (u32 *)__builtin_frame_address(0); u32 lo = (u32)(uintptr_t)f; b[0] = 0;
    for (int i = 0; i < 24 && n < 140; i++) {
        if ((u32)(uintptr_t)f < lo || (u32)(uintptr_t)f > lo + 0x20000 || ((uintptr_t)f & 3)) break;
        u32 r = f[1]; if (r >= 0x401000 && r < 0x5ea000) n += snprintf(b + n, sizeof b - n, "%x>", r);
        u32 *g = (u32 *)(uintptr_t)f[0]; if (g <= f) break; f = g;
    }
    return b;
}
// The game draws one picture of g_w x g_h. In a battle its parts are placed on the screen separately:
// the world is scaled by g_ws, everything of the interface by g_ui and kept at its edge of the screen.
struct XF { float ax, bx, ay, by; };
static XF X = { 1, 0, 1, 0 };
static float g_ui = 1, g_ws = 1, g_fit = 1, g_fitX, g_fitY;
static bool g_world[2];               // the battle view was drawn in this / the previous frame
static u32 g_worldLo, g_worldHi, g_curLo, g_curHi, g_mapLo, g_mapHi;      // code of the battle view, of the cursor and of the map drawing
static float g_dlg[2][4];             // screen area of dialogs in this / the previous frame
static POINT g_phys, g_logi;          // the pointer on the screen and in the game's picture
static bool g_box;                     // a piece of a real window was drawn in this frame
static float g_let[2][4];             // text without a window in this / the previous frame, game pixels
static bool g_tab[2];                 // the map over the whole battle view (Tab) was drawn in this / the previous frame
static int g_vw, g_vh; static float g_zoom = 1;      // the battle view of the game; smaller than the picture and enlarged when the map is small
static u32 g_winLo, g_winHi;           // code that draws an ordinary window (the chat line is one)
static float g_fogX, g_fogY;           // the part of the fog of war being drawn
static bool g_fogOn; static int g_fogN; static Vtx g_fogQ[1024][4]; static State g_fogSt; static Tex *g_fogSrc;      // its quads, kept until the smooth picture is made
static u32 g_ringLo, g_ringHi;         // code that draws the ring of a selected unit
static bool g_inUnit; static float g_ux, g_uy, g_sx, g_sy; static float g_fracX, g_fracY; static u8 *g_unitNow; static u32 g_oRoot, g_oPic;      // places in a unit's model: its first part, its picture
 static int g_unitN = 1;
enum { G_FIT, G_WORLD, G_MINI, G_PANEL, G_BAR, G_LEFT, G_TEXT, G_DIALOG, G_DIM, G_CURSOR, G_BUILD };
static bool g_dlgSeen; static float g_bld[2][4];      // a dialog was drawn in this frame; screen area of the build menu
static bool unitHalf() { return g_unitN / 2 >= g_ws * 0.99f; }
static bool inGame() { return g_world[0] || g_world[1]; }
static bool stackIn(u32 a, u32 b) {
    u32 *f = (u32 *)__builtin_frame_address(0); u32 lo = (u32)(uintptr_t)f; if (!a) return false;
    for (int i = 0; i < 40; i++) { if ((u32)(uintptr_t)f < lo || (u32)(uintptr_t)f > lo + 0x20000 || ((uintptr_t)f & 3)) break; if (f[1] > a && f[1] <= b) return true; u32 *g = (u32 *)(uintptr_t)f[0]; if (g <= f) break; f = g; }
    return false;
}
static float viewW() { return g_w - 128.f; } static float viewH() { return g_h - 48.f; }
static float mapVW() { return g_vw > 0 ? (float)g_vw : viewW(); } static float mapVH() { return g_vh > 0 ? (float)g_vh : viewH(); }
static float outVW() { return g_outW - 128 * g_ui; } static float outVH() { return g_outH - 48 * g_ui; }
static void setX(float ax, float bx, float ay, float by) { X.ax = ax; X.bx = bx; X.ay = ay; X.by = by; }
static int place(float x0, float y0, float x1, float y1, bool worldClip, bool point) {
    float u = g_ui, W = (float)g_outW, H = (float)g_outH, vw = viewW(), vh = viewH(), ew = mapVW(), eh = mapVH();
    if (!inGame()) { setX(g_fit, g_fitX, g_fit, g_fitY); return G_FIT; }
    if (g_zoom > 1.001f && (point ? worldClip && g_tab[1] : x0 < vw - 0.5f && stackIn(g_mapLo, g_mapHi))) { if (!point) g_tab[0] = true; setX(cfg.world, 0, cfg.world, 0); return G_WORLD; }      // the Tab map is not enlarged
    if (worldClip) { setX(g_ws, 0, g_ws, 0); return G_WORLD; }
    if (!point && stackIn(g_curLo, g_curHi)) { setX(u, g_phys.x - g_logi.x * u, u, g_phys.y - g_logi.y * u); return G_CURSOR; }
    if (!point && x0 < vw - 0.5f && stackIn(g_mapLo, g_mapHi)) { setX(g_ws, 0, g_ws, 0); return G_WORLD; }      // the map over the whole battle view (Tab)
    float rx = W - g_w * u, by = H - g_h * u, cx = outVW() / 2 - vw / 2 * u;
    if (x0 >= vw - 0.5f) {
        if (y1 <= 128.5f) { setX(u, rx, u, 0); return G_MINI; }
        setX(u, rx, u, by);
        if (y0 <= 129 && y1 >= g_h - 1.f && !point) { float a = (H - 128 * u) / (y1 - y0); X.ay = a; X.by = 128 * u - y0 * a; }   // background between the map and the panel
        return G_PANEL;
    }
    if (y0 >= vh - 1.5f) {
        if (x0 <= 8 && x1 <= 72 && !point) { setX(u, 0, u, by); return G_LEFT; }
        if (x1 - x0 >= 400) { setX(u, outVW() - vw * u, u, by); return G_BAR; }
        if (!point && stackIn(g_winLo, g_winHi)) { setX(u, 0, u, by); return G_LEFT; }      // the chat line being typed
        setX(u, cx, u, by); return G_BAR;
    }
    if (x0 <= 0.5f && y0 <= 0.5f && x1 >= ew - 0.5f && y1 >= eh - 0.5f) {
        float tx = x1 > vw + 1 ? W : outVW(), ty = y1 > vh + 2 ? H : outVH(); setX(tx / (x1 - x0), -x0 * tx / (x1 - x0), ty / (y1 - y0), -y0 * ty / (y1 - y0)); if (!point) g_dlgSeen = true; return G_DIM;
    }
    if (!point && stackIn(g_worldLo, g_worldHi)) {       // messages over the battle view
        bool mid = fabsf((x0 + x1) / 2 - vw / 2) < 4, low = y0 > vh / 2, clock = x0 >= vw - 160 && y1 < 23.5f;
        setX(u, clock ? outVW() - vw * u : mid ? cx : 0, u, low ? outVH() - vh * u : 0); return G_TEXT;
    }
    if (!g_dlgSeen && y0 >= vh - 52 && !point) { setX(u, 0, u, outVH() - vh * u); return G_BUILD; }
    if (!point && (x1 - x0 > 60 || y1 - y0 > 60)) g_dlgSeen = g_box = true;      // letters alone ("Paused") are not a dialog
    float cy = outVH() / 2 - vh / 2 * u;
    if (!g_box && !point) {
        float *l = g_let[0]; const float *b = g_let[1]; l[0] = fminf(l[0], x0); l[1] = fminf(l[1], y0); l[2] = fmaxf(l[2], x1); l[3] = fmaxf(l[3], y1);
        if (b[2] > b[0] && (b[0] * u + cx < 0 || b[2] * u + cx > outVW())) cx = outVW() / 2 - (b[0] + b[2]) / 2 * u;
        if (b[3] > b[1] && (b[1] * u + cy < 0 || b[3] * u + cy > outVH())) cy = outVH() / 2 - (b[1] + b[3]) / 2 * u;
    }
    setX(u, cx, u, cy); return G_DIALOG;
}
// Screen position -> position in the game's picture.
static POINT toGame(POINT p) {
    float x = (float)p.x, y = (float)p.y, u = g_ui, W = (float)g_outW, H = (float)g_outH; const float *d = g_dlg[1]; int lx, ly;
    if (!inGame()) { lx = (int)floorf((x - g_fitX) / g_fit); ly = (int)floorf((y - g_fitY) / g_fit); }
    else if (d[2] > d[0] && x >= d[0] && x < d[2] && y >= d[1] && y < d[3]) { lx = (int)floorf((x - outVW() / 2) / u + viewW() / 2); ly = (int)floorf((y - outVH() / 2) / u + viewH() / 2); }
    else if (g_bld[1][2] > g_bld[1][0] && x >= g_bld[1][0] && x < g_bld[1][2] && y >= g_bld[1][1] && y < g_bld[1][3]) { lx = (int)floorf(x / u); ly = (int)floorf(viewH() - (outVH() - y) / u); }
    else if (x >= outVW()) {
        lx = (int)floorf(g_w - (W - x) / u); if (lx < viewW()) lx = (int)viewW();
        if (y < 128 * u) ly = (int)floorf(y / u); else { ly = (int)floorf(g_h - (H - y) / u); if (ly < 128) ly = 128; }
    }
    else if (y >= outVH()) {
        ly = (int)floorf(g_h - (H - y) / u); if (ly < viewH()) ly = (int)viewH();
        lx = x < 72 * u ? (int)floorf(x / u) : (int)floorf((x - outVW() / 2) / u + viewW() / 2); if (lx > viewW() - 1) lx = (int)viewW() - 1;
    }
    else { float k = g_tab[1] ? cfg.world : g_ws, mx = g_tab[1] ? viewW() : mapVW(), my = g_tab[1] ? viewH() : mapVH(); lx = (int)floorf(x / k); ly = (int)floorf(y / k); if (lx > mx - 1) lx = (int)mx - 1; if (ly > my - 1) ly = (int)my - 1; }
    if (p.x <= 0) lx = 0; if (p.y <= 0) ly = 0; if (p.x >= g_outW - 1) lx = g_w - 1; if (p.y >= g_outH - 1) ly = g_h - 1;      // the edges scroll the map
    POINT r = { lx < 0 ? 0 : lx > g_w - 1 ? g_w - 1 : lx, ly < 0 ? 0 : ly > g_h - 1 ? g_h - 1 : ly }; return r;
}
static POINT toScreen(POINT p) {
    XF k = X; bool wc = inGame() && p.x < (g_tab[1] ? viewW() : mapVW()) && p.y < (g_tab[1] ? viewH() : mapVH()); place((float)p.x, (float)p.y, p.x + 1.f, p.y + 1.f, wc, true);
    POINT r = { (LONG)floorf((p.x + 0.5f) * X.ax + X.bx), (LONG)floorf((p.y + 0.5f) * X.ay + X.by) }; X = k; return r;
}
static inline void xf(Vtx &v) { v.x = v.x * X.ax + X.bx; v.y = v.y * X.ay + X.by; }
static void tri(const Vtx &a, const Vtx &b, const Vtx &c) { Vtx *o = emit(3); o[0] = a; o[1] = b; o[2] = c; xf(o[0]); xf(o[1]); xf(o[2]); }
static void quad(const Vtx &a, const Vtx &b, const Vtx &c, const Vtx &d) { tri(a, b, c); tri(a, c, d); }
static void line(Vtx a, Vtx b) {
    float dx = b.x - a.x, dy = b.y - a.y, l = sqrtf(dx * dx + dy * dy); if (l < 1e-3f) { dx = 1; dy = 0; l = 1; }
    dx *= 0.5f / l; dy *= 0.5f / l; a.x += 0.5f; a.y += 0.5f; b.x += 0.5f; b.y += 0.5f;
    Vtx p[4] = { a, b, b, a };
    p[0].x += -dy - dx; p[0].y += dx - dy; p[1].x += -dy + dx; p[1].y += dx + dy; p[2].x += dy + dx; p[2].y += -dx + dy; p[3].x += dy - dx; p[3].y += -dx - dy;
    quad(p[0], p[1], p[2], p[3]);
}
// The ring under a selected unit. The game draws twelve short lines of one pixel, six turning left and six turning right: hard to see on a
// large screen. From the first six the ellipse is known; draw it whole, with a dark rim, and the turning pieces brighter on top of it.
static float g_ringP[24][2]; static int g_ringN;
static void ringArc(const float *e, float a0, float a1, float w, float soft, const float *c, float al) {      // e: centre and two half axes on the screen
    int n = (int)(fabsf(a1 - a0) / 6.2831853f * 72) + 1; float k = 0; Vtx p[2][4] = {}; const float at[4] = { -w - soft, -w, w, w + soft };
    for (int i = 0; i <= n; i++) {
        float t = a0 + (a1 - a0) * i / n, co = cosf(t), si = sinf(t), x = e[0] + e[2] * co + e[4] * si, y = e[1] + e[3] * co + e[5] * si, dx = -e[2] * si + e[4] * co, dy = -e[3] * si + e[5] * co, l = sqrtf(dx * dx + dy * dy); if (l < 1e-3f) l = 1; dx /= l; dy /= l;
        for (int j = 0; j < 4; j++) { Vtx &v = p[i & 1][j]; v.x = x + dy * at[j]; v.y = y - dx * at[j]; v.q = 1; v.c[0] = c[0]; v.c[1] = c[1]; v.c[2] = c[2]; v.c[3] = j == 1 || j == 2 ? al : 0; }
        if (i) { const Vtx *A = p[(i - 1) & 1], *B = p[i & 1]; for (int j = 0; j < 3; j++) { Vtx *o = emit(6); o[0] = A[j]; o[1] = B[j]; o[2] = B[j + 1]; o[3] = A[j]; o[4] = B[j + 1]; o[5] = A[j + 1]; } }
    }
}
static bool ring(const Vtx &a, const Vtx &b) {      // true: the line is taken
    if (g_ringN >= 12) g_ringN = 0; float *p = g_ringP[g_ringN * 2]; p[0] = a.x; p[1] = a.y; p[2] = b.x; p[3] = b.y; if (++g_ringN < 12) return true;
    float e[6] = {}; for (int i = 0; i < 6; i++) { float t = i * 1.0471976f; for (int k = 0; k < 2; k++) { float v = g_ringP[i * 2][k]; e[k] += v / 6; e[2 + k] += v * cosf(t) / 3; e[4 + k] += v * sinf(t) / 3; } }
    float kx = X.ax, ky = X.ay; e[0] = (e[0] + 0.5f) * kx + X.bx; e[1] = (e[1] + 0.5f) * ky + X.by; e[2] *= kx; e[4] *= kx; e[3] *= ky; e[5] *= ky;
    float turn[2]; { const float *q = g_ringP[12]; float x = (q[0] - 0.5f) * kx + X.bx - e[0], y = (q[1] + 0.5f) * ky + X.by - e[1], d = e[2] * e[5] - e[3] * e[4]; if (fabsf(d) < 1e-3f) return true; turn[0] = 0; turn[1] = atan2f((e[2] * y - e[3] * x) / d, (x * e[5] - y * e[4]) / d); }      // where the pieces turning the other way start
    State o = g_cur; g_cur.ccFunc = g_cur.acFunc = 1; g_cur.ccLocal = g_cur.ccOther = g_cur.acLocal = g_cur.acOther = 0; g_cur.ccInvert = g_cur.acInvert = 0; g_cur.srcRGB = 1; g_cur.dstRGB = 5; g_cur.srcA = 4; g_cur.dstA = 0; g_cur.ckMode = 0; g_cur.atFunc = 7; g_cur.depthMode = 0;
    float u = kx < 1 ? 1 : kx, black[3] = {}, hi[3]; for (int k = 0; k < 3; k++) hi[k] = a.c[k] + (1 - a.c[k]) * 0.35f;
    ringArc(e, 0, 6.2831853f, 0.75f * u, 0.9f * u, black, 0.5f); ringArc(e, 0, 6.2831853f, 0.3f * u, 0.45f * u, a.c, 0.8f);
    const float arc = 0.3141593f; for (int k = 0; k < 2; k++) for (int i = 0; i < 6; i++) { float t = turn[k] + i * 1.0471976f; ringArc(e, t, k ? t + arc : t - arc, 0.7f * u, 0.5f * u, hi, 1); }
    g_cur = o; return true;
}
static void setClip(int group) {
    int *c = g_cur.clip; bool full = c[0] <= 0 && c[1] <= 0 && c[2] >= g_w && c[3] >= g_h;
    if (full && group == G_FIT) { c[0] = (int)g_fitX; c[1] = (int)g_fitY; c[2] = (int)ceilf(g_fitX + g_w * g_fit - 0.01f); c[3] = (int)ceilf(g_fitY + g_h * g_fit - 0.01f); }
    else if (full) { c[0] = c[1] = 0; c[2] = g_outW; c[3] = g_outH; }
    else { float a = c[0] * X.ax + X.bx, b = c[1] * X.ay + X.by, d = c[2] * X.ax + X.bx, e = c[3] * X.ay + X.by; c[0] = (int)floorf(a + 0.01f); c[1] = (int)floorf(b + 0.01f); c[2] = (int)ceilf(d - 0.01f); c[3] = (int)ceilf(e - 0.01f); }
    if (group == G_WORLD) { int w = (int)ceilf(outVW()), h = (int)ceilf(outVH()); if (c[2] > w) c[2] = w; if (c[3] > h) c[3] = h; }
    if (c[0] < 0) c[0] = 0; if (c[1] < 0) c[1] = 0; if (c[2] > g_outW) c[2] = g_outW; if (c[3] > g_outH) c[3] = g_outH; if (c[2] < c[0]) c[2] = c[0]; if (c[3] < c[1]) c[3] = c[1];
}
static void prim(int mode, int n, const void *const *pp, const u8 *base, u32 stride) {
    if (n <= 0 || !dev) return;
    static Vtx *v; static int cap; if (cap < n) { cap = n + 256; v = (Vtx *)realloc(v, cap * sizeof(Vtx)); }
    texScale();
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, b[4] = { 1e9f, 1e9f, -1e9f, -1e9f };
    for (int i = 0; i < n; i++) {
        rd(pp ? pp[i] : base + i * stride, v[i]); v[i].x += g_fogX; v[i].y += g_fogY;
        if (g_inUnit && !i) if (Tex *t = findTex(st.texAddr)) t->unit = true;
        if (g_inUnit && g_unitN > 1) { v[i].x = g_ux + (v[i].x - g_ux) / g_unitN; v[i].y = g_uy + (v[i].y - g_uy) / g_unitN; }
        if (g_inUnit) { v[i].x += g_sx; v[i].y += g_sy; }
        x0 = fminf(x0, v[i].x); x1 = fmaxf(x1, v[i].x); y0 = fminf(y0, v[i].y); y1 = fmaxf(y1, v[i].y);
        float s = v[i].s / v[i].q, t = v[i].t / v[i].q; b[0] = fminf(b[0], s); b[1] = fminf(b[1], t); b[2] = fmaxf(b[2], s); b[3] = fmaxf(b[3], t);
    }
    for (int i = 0; i < n; i++) memcpy(v[i].b, b, sizeof b);
    bool wc = cfg.logicalW && g_w == cfg.logicalW && g_h == cfg.logicalH && st.clip[0] == 0 && st.clip[1] == 0 && ((st.clip[2] == g_w - 128 && st.clip[3] == g_h - 48) || (g_vw && st.clip[2] == g_vw && st.clip[3] == g_vh));
    if (wc) g_world[0] = true;
    int group = place(x0, y0, x1, y1, wc, false);
    if ((group == G_DIALOG && g_box) || group == G_BUILD) { float *d = group == G_BUILD ? g_bld[0] : g_dlg[0], r[4] = { x0 * X.ax + X.bx, y0 * X.ay + X.by, x1 * X.ax + X.bx, y1 * X.ay + X.by }; d[0] = fminf(d[0], r[0]); d[1] = fminf(d[1], r[1]); d[2] = fmaxf(d[2], r[2]); d[3] = fmaxf(d[3], r[3]); }
    // Smoothing mixes in what lies under a button's edge in the picture below it: let interface pictures cover half a pixel more.
    // A plain box that hides a part of such a picture (the empty part of the mana bar) moves the sides it shares with it as well.
    static float big[4]; static int bigGroup = -1; bool ui = g_scaled && cfg.smooth && n == 4 && (mode == 5 || mode == 3) && group != G_WORLD && group != G_CURSOR && group != G_DIM && group != G_TEXT && x1 > x0 && y1 > y0;
    if (ui && st.ckMode && usesTexture(st)) {
        float kx = (b[2] - b[0]) / (x1 - x0) / 2, ky = (b[3] - b[1]) / (y1 - y0) / 2;
        for (int i = 0; i < 4; i++) { float sx = v[i].x == x0 ? -1.f : v[i].x == x1 ? 1.f : 0.f, sy = v[i].y == y0 ? -1.f : v[i].y == y1 ? 1.f : 0.f; v[i].x += sx / 2; v[i].y += sy / 2; if (v[i].q == 1) { v[i].s += sx * kx; v[i].t += sy * ky; } }
        big[0] = x0; big[1] = y0; big[2] = x1; big[3] = y1; bigGroup = group;
    } else if (ui && group == bigGroup && !st.ckMode && x0 > big[0] - 1.6f && y0 > big[1] - 1.6f && x1 < big[2] + 1.6f && y1 < big[3] + 1.6f) {
        Tex *t = usesTexture(st) ? findTex(st.texAddr) : 0;
        if (!t || (t->w <= 2 && t->h <= 2)) { float m[4] = { fabsf(x0 - big[0]) < 0.6f ? -0.5f : 0.f, fabsf(y0 - big[1]) < 0.6f ? -0.5f : 0.f, fabsf(big[2] - x1) < 0.6f ? 0.5f : 0.f, fabsf(big[3] - y1) < 0.6f ? 0.5f : 0.f }; for (int i = 0; i < 4; i++) { v[i].x += v[i].x == x0 ? m[0] : v[i].x == x1 ? m[2] : 0.f; v[i].y += v[i].y == y0 ? m[1] : v[i].y == y1 ? m[3] : 0.f; } }
    }
    g_cur = st; setClip(group);
    if (g_logFrame) logf("D m%d n%d [%.2f %.2f %.2f %.2f] uv %.4f,%.4f q%.3f z%.4f c%.2f,%.2f,%.2f,%.2f stk %s | g%d %s", mode, n, x0, y0, x1, y1, v[0].s, v[0].t, v[0].q, v[0].z, v[0].c[0], v[0].c[1], v[0].c[2], v[0].c[3], stackStr(), group, stateStr(st));
    if (g_fogOn && n == 4 && mode == 5 && group == G_WORLD && g_fogN < 1024) if (Tex *t = findTex(st.texAddr)) if (t->fmt == 12 && t->w == 128 && t->h == 128) {
        memcpy(g_fogQ[g_fogN], v, 4 * sizeof(Vtx)); for (int i = 0; i < 4; i++) xf(g_fogQ[g_fogN][i]); g_fogN++; g_fogSt = g_cur; g_fogSrc = t; return;
    }
    if (cfg.ring && mode == 2 && n == 2 && group == G_WORLD && stackIn(g_ringLo, g_ringHi)) { if (ring(v[0], v[1])) return; } else if (group == G_WORLD) g_ringN = 0;
    // The bottom bar is a repeated 512 pixel picture: with a small interface on a wide screen it needs more copies.
    int copies = 1; if (group == G_BAR && x1 - x0 >= 400 && x0 <= 0) while (copies < 16 && x0 * X.ax + X.bx - (copies - 1) * 512 * X.ax > 0) copies++;
    for (int k = 0; k < copies; k++, X.bx -= 512 * X.ax) switch (mode) {
        case 0: for (int i = 0; i < n; i++) { Vtx a = v[i], b = a, c = a, d = a; b.x += 1; c.x += 1; c.y += 1; d.y += 1; quad(a, b, c, d); } break;
        case 1: for (int i = 0; i + 1 < n; i++) line(v[i], v[i + 1]); break;
        case 2: for (int i = 0; i + 1 < n; i += 2) line(v[i], v[i + 1]); break;
        case 3: case 5: case 8: for (int i = 1; i + 1 < n; i++) tri(v[0], v[i], v[i + 1]); break;
        case 4: case 7: for (int i = 0; i + 2 < n; i++) tri(v[i], v[i + 1], v[i + 2]); break;
        case 6: for (int i = 0; i + 2 < n; i += 3) tri(v[i], v[i + 1], v[i + 2]); break;
    }
}

// ---------------------------------------------------------------- device setup
static bool compile(const char *entry, const char *target, ID3DBlob **out, const char *src = HLSL) {
    HMODULE m = LoadLibraryA("d3dcompiler_47.dll"); if (!m) { logf("no d3dcompiler_47.dll"); return false; }
    auto f = (pD3DCompile)GetProcAddress(m, "D3DCompile"); ID3DBlob *e = 0;
    HRESULT hr = f(src, strlen(src), 0, 0, 0, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, out, &e);
    if (FAILED(hr)) logf("shader %s: %s", entry, e ? (char *)e->GetBufferPointer() : "?");
    REL(e); return SUCCEEDED(hr);
}
static void makeTargets() {
    REL(rtv); REL(rtTex); REL(dsv); REL(dsTex);
    D3D11_TEXTURE2D_DESC d = {}; d.Width = g_outW; d.Height = g_outH; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    dev->CreateTexture2D(&d, 0, &rtTex); dev->CreateRenderTargetView(rtTex, 0, &rtv);
    d.Format = DXGI_FORMAT_D32_FLOAT; d.BindFlags = D3D11_BIND_DEPTH_STENCIL; dev->CreateTexture2D(&d, 0, &dsTex); dev->CreateDepthStencilView(dsTex, 0, &dsv);
    float z[4] = { 0, 0, 0, 1 }; ctx->ClearRenderTargetView(rtv, z); ctx->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 1, 0);
}
// DXVK's d3d11.dll must use DXVK's dxgi.dll, but Windows gives it the system one, which is already loaded in the game.
static int rebindImports(HMODULE mod, const char *dll, HMODULE to) {
    u8 *b = (u8 *)mod; auto nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew); auto &dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]; int n = 0;
    if (!dd.VirtualAddress) return 0;
    for (auto d = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd.VirtualAddress); d->Name; d++) {
        if (_stricmp((char *)b + d->Name, dll) || !d->OriginalFirstThunk) continue;
        auto o = (IMAGE_THUNK_DATA *)(b + d->OriginalFirstThunk); auto t = (IMAGE_THUNK_DATA *)(b + d->FirstThunk);
        for (; o->u1.AddressOfData; o++, t++) {
            FARPROC f = IMAGE_SNAP_BY_ORDINAL(o->u1.Ordinal) ? GetProcAddress(to, (LPCSTR)(uintptr_t)(o->u1.Ordinal & 0xffff)) : GetProcAddress(to, (char *)((IMAGE_IMPORT_BY_NAME *)(b + o->u1.AddressOfData))->Name);
            if (!f) return -1; DWORD old; VirtualProtect(&t->u1.Function, 4, PAGE_READWRITE, &old); t->u1.Function = (DWORD)(uintptr_t)f; VirtualProtect(&t->u1.Function, 4, old, &old); n++;
        }
    }
    return n;
}
static bool initD3D() {
    if (dev) return true;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0, got; HRESULT hr = E_FAIL;
    for (int vk = cfg.vulkan; vk >= 0 && FAILED(hr); vk--) {
        HMODULE m = 0;
        if (vk) {
            char p[MAX_PATH]; SetEnvironmentVariableA("DXVK_LOG_LEVEL", cfg.log ? "info" : "none"); if (!cfg.log) SetEnvironmentVariableA("DXVK_LOG_PATH", "none"); else SetEnvironmentVariableA("DXVK_LOG_PATH", g_out);
            snprintf(p, sizeof p, "%stakremaster\\dxvk\\dxgi.dll", g_dir); HMODULE x = LoadLibraryExA(p, 0, LOAD_WITH_ALTERED_SEARCH_PATH);
            snprintf(p, sizeof p, "%stakremaster\\dxvk\\d3d11.dll", g_dir); m = x ? LoadLibraryExA(p, 0, LOAD_WITH_ALTERED_SEARCH_PATH) : 0;
            DWORD err = m ? 0 : GetLastError(); int n = m ? rebindImports(m, "dxgi.dll", x) : 0; if (n <= 0) m = 0;
            logf("Vulkan: dxgi %p, d3d11 %p, error %lu, %d imports bound", x, m, err, n);
        } else { char p[MAX_PATH]; UINT n = GetSystemDirectoryA(p, MAX_PATH - 16); strcpy(p + n, "\\d3d11.dll"); m = LoadLibraryA(p); }      // by its path: DXVK's may be loaded under the same name
        if (!m) continue;
        auto f = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(m, "D3D11CreateDevice"); if (!f) continue;
        hr = f(0, D3D_DRIVER_TYPE_HARDWARE, 0, D3D11_CREATE_DEVICE_SINGLETHREADED, &fl, 1, D3D11_SDK_VERSION, &dev, &got, &ctx);
        static bool had; static int tries; if (SUCCEEDED(hr)) { had = true; tries = 0; }
        if (FAILED(hr) && !vk && (!had || ++tries > 50)) { logf("D3D11CreateDevice failed %08lx, trying WARP", hr); hr = f(0, D3D_DRIVER_TYPE_WARP, 0, 0, &fl, 1, D3D11_SDK_VERSION, &dev, &got, &ctx); }
        logf("%s device: %08lx", vk ? "Vulkan" : "Direct3D 11", hr); if (vk && FAILED(hr)) { dev = 0; ctx = 0; }
    }
    if (FAILED(hr)) return false;
    ID3DBlob *a = 0, *b = 0; if (!compile("vsmain", "vs_4_0", &a) || !compile("psmain", "ps_4_0", &b)) return false;
    dev->CreateVertexShader(a->GetBufferPointer(), a->GetBufferSize(), 0, &vs); dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), 0, &ps);
    D3D11_INPUT_ELEMENT_DESC e[4] = { { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "BOUNDS", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0 } };
    dev->CreateInputLayout(e, 4, a->GetBufferPointer(), a->GetBufferSize(), &il); REL(a); REL(b);
    D3D11_BUFFER_DESC d = {}; d.ByteWidth = VBMAX * sizeof(Vtx); d.Usage = D3D11_USAGE_DYNAMIC; d.BindFlags = D3D11_BIND_VERTEX_BUFFER; d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE; dev->CreateBuffer(&d, 0, &vb);
    d = {}; d.ByteWidth = (sizeof(CB) + 15) & ~15; d.BindFlags = D3D11_BIND_CONSTANT_BUFFER; dev->CreateBuffer(&d, 0, &cb);
    D3D11_RASTERIZER_DESC r = {}; r.FillMode = D3D11_FILL_SOLID; r.CullMode = D3D11_CULL_NONE; r.ScissorEnable = TRUE; r.DepthClipEnable = FALSE; dev->CreateRasterizerState(&r, &rs);
    if (!g_batch) g_batch = (Vtx *)malloc(VBMAX * sizeof(Vtx));
    if (cfg.cardUnits) {
        D3D11_TEXTURE2D_DESC q = {}; q.Width = 256; q.Height = 1; q.MipLevels = 1; q.ArraySize = 1; q.Format = DXGI_FORMAT_R8G8B8A8_UINT; q.SampleDesc.Count = 1; q.BindFlags = D3D11_BIND_SHADER_RESOURCE; cvKey = ~0ull;
        if (SUCCEEDED(dev->CreateTexture2D(&q, 0, &cvPal))) dev->CreateShaderResourceView(cvPal, 0, &cvPalV);
        logf("units are averaged by the card: %d", cvPalV != 0);
    }
    REL(a); REL(b);
    return true;
}
static HWND g_swapWnd;
static bool makeSwap(HWND h) {
    if (swap && g_swapWnd == h) return true;
    REL(swap); IDXGIDevice *d = 0; IDXGIAdapter *a = 0; IDXGIFactory2 *f = 0;
    dev->QueryInterface(IID_IDXGIDevice, (void **)&d); if (d) d->GetAdapter(&a); if (a) a->GetParent(IID_IDXGIFactory2, (void **)&f);
    if (a) { DXGI_ADAPTER_DESC ad; a->GetDesc(&ad); logf("adapter %ls", ad.Description); }
    DXGI_SWAP_CHAIN_DESC1 s = {}; s.Width = g_outW; s.Height = g_outH; s.Format = DXGI_FORMAT_R8G8B8A8_UNORM; s.SampleDesc.Count = 1; s.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; s.BufferCount = 2; s.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; s.Scaling = DXGI_SCALING_STRETCH;
    HRESULT hr = f ? f->CreateSwapChainForHwnd(dev, h, &s, 0, 0, &swap) : E_FAIL;
    if (FAILED(hr) && f) { s.SwapEffect = DXGI_SWAP_EFFECT_DISCARD; s.BufferCount = 1; hr = f->CreateSwapChainForHwnd(dev, h, &s, 0, 0, &swap); }
    if (f) f->MakeWindowAssociation(h, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    if (d) { IDXGIDevice1 *d1 = 0; d->QueryInterface(IID_IDXGIDevice1, (void **)&d1); if (d1) { d1->SetMaximumFrameLatency(1); d1->Release(); } }
    REL(f); REL(a); REL(d); g_swapWnd = h; logf("swap chain %dx%d: %08lx", g_outW, g_outH, hr); return SUCCEEDED(hr);
}
static bool g_lost;
static void present() {
    if (!swap) return; ID3D11Texture2D *b = 0; if (FAILED(swap->GetBuffer(0, IID_ID3D11Texture2D, (void **)&b))) return;
    ctx->CopyResource(b, rtTex); b->Release(); HRESULT hr = swap->Present(cfg.vsync ? 1 : 0, 0); static HRESULT last; if (hr != last) { logf("present %08lx at frame %u", hr, g_frame); last = hr; }
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == DXGI_ERROR_DEVICE_HUNG || hr == DXGI_ERROR_DRIVER_INTERNAL_ERROR) { logf("device lost: %08lx", dev->GetDeviceRemovedReason()); g_lost = true; }
}
static u32 *readback(int &w, int &h, int &pitch, ID3D11Texture2D **stg) {
    flush(); D3D11_TEXTURE2D_DESC d; rtTex->GetDesc(&d); d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(dev->CreateTexture2D(&d, 0, stg))) return 0;
    ctx->CopyResource(*stg, rtTex); D3D11_MAPPED_SUBRESOURCE m; if (FAILED(ctx->Map(*stg, 0, D3D11_MAP_READ, 0, &m))) { REL(*stg); return 0; }
    w = d.Width; h = d.Height; pitch = m.RowPitch / 4; return (u32 *)m.pData;
}
static void shot(const char *path) {
    int w, h, p; ID3D11Texture2D *s = 0; u32 *px = readback(w, h, p, &s); if (!px) return;
    writeBmp(path, px, w, h, p); ctx->Unmap(s, 0); REL(s); logf("shot %s frame %u", path, g_frame);
}

static void rbDrop();
// The driver was restarted or updated: create everything again. The pictures are kept in memory.
static ID3D11Texture2D *lfbT; static ID3D11ShaderResourceView *lfbV;
static void recover() {
    if (dev) {
        rbDrop(); g_batchN = 0; ctx->ClearState(); for (int i = 0; i < g_nTex; i++) { dropViews(g_tex[i]); g_tex[i]->dirty = true; }
        for (int i = 0; i < g_nTer; i++) REL(g_terL[i].v); for (int i = 0; i < g_nSpr; i++) REL(g_sprL[i].v); for (int i = 0; i < g_nFx; i++) REL(g_fxL[i].v); g_hdBytes = 0; REL(cvPalV); REL(cvPal); cvKey = ~0ull;
        for (int i = 0; i < nBlends; i++) REL(blends[i].s); for (int i = 0; i < nDepths; i++) REL(depths[i].s); nBlends = nDepths = 0;
        for (auto &a : samp) for (auto &b : a) for (auto &c : b) REL(c);
        REL(lfbV); REL(lfbT); REL(g_fogV); REL(g_fogT); REL(rtv); REL(dsv); REL(rtTex); REL(dsTex); REL(vs); REL(ps); REL(il); REL(vb); REL(cb); REL(rs); REL(swap); g_swapWnd = 0; g_vbAt = VBMAX;
        ctx->Flush(); REL(ctx); REL(dev);
    }
    if (!initD3D()) { logf("cannot create the device again yet"); if (dev) return; Sleep(200); return; }
    makeTargets(); if (cfg.real) makeSwap(g_hwnd); g_lost = false; logf("device created again");
}

// ---------------------------------------------------------------- hooks into the game's import table
static bool hookImport(HMODULE mod, const char *dll, const char *name, void *fn, void **old) {
    u8 *b = (u8 *)mod; auto nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    auto &dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]; if (!dd.VirtualAddress) return false;
    for (auto d = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd.VirtualAddress); d->Name; d++) {
        if (_stricmp((char *)b + d->Name, dll)) continue;
        auto n = (IMAGE_THUNK_DATA *)(b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk)); auto t = (IMAGE_THUNK_DATA *)(b + d->FirstThunk);
        for (; n->u1.AddressOfData; n++, t++) {
            if (IMAGE_SNAP_BY_ORDINAL(n->u1.Ordinal)) continue;
            if (strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(b + n->u1.AddressOfData))->Name, name)) continue;
            DWORD o; VirtualProtect(&t->u1.Function, 4, PAGE_READWRITE, &o); if (old) *old = (void *)t->u1.Function; t->u1.Function = (DWORD)(uintptr_t)fn; VirtualProtect(&t->u1.Function, 4, o, &o); return true;
        }
    }
    return false;
}
// Any window size can be a Glide "resolution": mode 14 (1600x1200 in the game) becomes logicalW x logicalH.
static u8 *findCode(const char *pat, const char *mask) {
    u8 *b = (u8 *)GetModuleHandleA(0); auto nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew); auto s = IMAGE_FIRST_SECTION(nt);
    size_t n = strlen(mask), end = s->Misc.VirtualSize - n; b += s->VirtualAddress;
    for (size_t i = 0; i < end; i++) { size_t k = 0; while (k < n && (mask[k] == '?' || b[i + k] == (u8)pat[k])) k++; if (k == n) return b + i; }
    return 0;
}
static void poke(void *at, const void *d, size_t n) { DWORD o; VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &o); memcpy(at, d, n); VirtualProtect(at, n, o, &o); FlushInstructionCache(GetCurrentProcess(), at, n); }
static void hookJump(void *at, void *to) { u8 j[5] = { 0xE9 }; int d = (int)((u8 *)to - ((u8 *)at + 5)); memcpy(j + 1, &d, 4); poke(at, j, 5); }
static int __stdcall modeIndex(int w, int h) {
    if (w == cfg.logicalW && h == cfg.logicalH) return 14;
    static const int t[][3] = { { 320, 200, 0 }, { 320, 240, 1 }, { 512, 384, 3 }, { 640, 480, 7 }, { 800, 600, 8 }, { 960, 720, 9 }, { 1024, 768, 12 }, { 1280, 1024, 13 } };
    for (auto &m : t) if (m[0] == w && m[1] == h) return m[2];
    logf("mode %dx%d is not available", w, h); return 0xff;
}
static LONG WINAPI (*oRegQuery)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
static LONG WINAPI hRegQuery(HKEY k, LPCSTR n, LPDWORD r, LPDWORD t, LPBYTE d, LPDWORD c) {
    int v = n && !_stricmp(n, "InGameScreenWidth") ? cfg.logicalW : n && !_stricmp(n, "InGameScreenHeight") ? cfg.logicalH : 0;
    if (!v) return oRegQuery(k, n, r, t, d, c);
    if (t) *t = REG_DWORD; if (d && c && *c >= 4) memcpy(d, &v, 4); if (c) *c = 4; return ERROR_SUCCESS;
}
static LONG WINAPI (*oRegSet)(HKEY, LPCSTR, DWORD, DWORD, const BYTE *, DWORD);
static LONG WINAPI hRegSet(HKEY k, LPCSTR n, DWORD r, DWORD t, const BYTE *d, DWORD c) { return n && (!_stricmp(n, "InGameScreenWidth") || !_stricmp(n, "InGameScreenHeight")) ? ERROR_SUCCESS : oRegSet(k, n, r, t, d, c); }      // the size made up here is of no use without this DLL
static void installModeHooks() {
    if (!cfg.logicalW) return;
    // mov [ebp-3Ch],1600 / mov [ebp-38h],1200 in the mode list
    u8 *a = findCode("\xC7\x45\xC4\x40\x06\x00\x00\xC7\x45\xC8\xB0\x04\x00\x00", "xxxxxxxxxxxxxx");
    // int ModeIndex(int w, int h): push ebp / mov ebp,esp / mov eax,[ebp+8] / cmp eax,856 / jg
    u8 *f = findCode("\x55\x8B\xEC\x8B\x45\x08\x3D\x58\x03\x00\x00\x0F\x8F", "xxxxxxxxxxxxx");
    bool r = a && f && hookImport(GetModuleHandleA(0), "ADVAPI32.dll", "RegQueryValueExA", (void *)hRegQuery, (void **)&oRegQuery);
    if (r) { bool q = hookImport(GetModuleHandleA(0), "ADVAPI32.dll", "RegSetValueExA", (void *)hRegSet, (void **)&oRegSet); if (!q) logf("RegSetValueExA not hooked"); poke(a + 3, &cfg.logicalW, 4); poke(a + 10, &cfg.logicalH, 4); hookJump(f, (void *)modeIndex); } else cfg.logicalW = 0;      // unknown version of the game: plain scaling
    logf("mode hooks: list %p, index %p, registry %d, logical %dx%d", a, f, r, cfg.logicalW, cfg.logicalH);
    u8 *w = findCode("\x6A\x01\x6A\x01\xE8\x00\x00\x00\x00\xE8\x00\x00\x00\x00\xA1\x00\x00\x00\x00\x8B\x88", "xxxxx????x????x????xx");
    if (w) { g_worldLo = (u32)(uintptr_t)w - 0x5d; g_worldHi = (u32)(uintptr_t)w + 0x88; }
    u8 *c = findCode("\x55\x8B\xEC\x81\xEC\xA8\x00\x00\x00\x56\x8B\xF1\x57\x8A\x46\x1F\x84\xC0\x0F\x84", "xxxxxxxxxxxxxxxxxxxx");
    if (c) { g_curLo = (u32)(uintptr_t)c; g_curHi = g_curLo + 0x1d0; }
    u8 *m = findCode("\x55\x8B\xEC\x81\xEC\xB4\x00\x00\x00\x56\x57\x8B\xF9\xE8", "xxxxxxxxxxxxxx"); if (m) { g_mapLo = (u32)(uintptr_t)m; g_mapHi = g_mapLo + 0x853; } logf("map drawing %p", m);
    logf("battle view code %p, cursor code %p", w, c);
    u8 *y = findCode("\x56\x8B\xF1\xE8\x00\x00\x00\x00\x84\xC0\x74\x59\x8B\x46\x3C\x8B\x4E\x48\x8B\x04\x81\x83\xF8\xFF\x7E\x26", "xxxx????xxxxxxxxxxxxxxxxxx"); if (y) { g_winLo = (u32)(uintptr_t)y; g_winHi = g_winLo + 0x6e; } logf("window code %p", y);
}
// Units are drawn by the processor into small 256-colour pictures. Here they are made 2 or 4 times larger
// (the vertex shift >>16 becomes >>15 or >>14, depth stays as it was) and shrunk back when they are drawn.
typedef void (__fastcall *DrawSprite)(void *, int, int, int, int);
static DrawSprite oDrawSprite;
static void __fastcall hDrawSprite(void *self, int, int x, int y, int alpha) {
    g_ux = (float)x; g_uy = (float)y; g_sx = g_fracX; g_sy = g_fracY;
    if (u8 *u = g_unitNow) if (self != *(u8 **)(u + 0xc0) + g_oPic) { int h = *(int *)(u + 0x6c); g_sy -= h / 131072.f - (float)((h >> 16) >> 1); }      // (the shadow lies on the ground)
    g_inUnit = true; oDrawSprite(self, 0, x, y, alpha); g_inUnit = false; }
static u8 *g_cave; static int g_caveN;
static void jumpToCave(u8 *at, int skip, const u8 *code, int n) {      // replaces the instructions at..at+skip
    u8 *c = g_cave + g_caveN; memcpy(c, code, n); c[n] = 0xE9; int d = (int)(at + skip - (c + n + 5)); memcpy(c + n + 1, &d, 4); g_caveN += n + 8; hookJump(at, c);
}
// The fog of war of the picture is kept by the game in a table of 64 x 64 cells of 32 pixels. When more of the map is seen
// (4K at x1) the table overflows and the game crashes: draw the fog in parts that fit, moving the camera for each of them.
typedef void (__fastcall *DrawFog)(void *);
static DrawFog oDrawFog; static u8 **g_game; static u32 g_oCam[2], g_oView[2], g_oMap[2];
// The game draws the fog from a picture with one point for 16 x 16 pixels of the map, and its cells are two points wide: the edge is a
// staircase. Make two masks of it (never seen, not seen now), let them follow changes softly, blur them and draw the fog from these.
static const int FT = 144, FO = 8, FR = 5, FB = 40;      // size of the picture, place of the game's picture in it, radius of the blur, border around the map
static float *g_fm[2]; static u32 *g_fSeen, g_fNow; static int g_fW, g_fH; static u64 g_fTick; static float g_fStep = 1;
static void fogFrame(int mw, int mh) {      // map size in points
    u64 t = tick(); static u64 hz; if (!hz) { LARGE_INTEGER q; QueryPerformanceFrequency(&q); hz = q.QuadPart; }
    double dt = g_fTick ? (double)(t - g_fTick) / hz : 9; g_fTick = t; g_fNow++; int W = mw + 2 * FB, H = mh + 2 * FB;
    if (W != g_fW || H != g_fH) { for (int i = 0; i < 2; i++) { free(g_fm[i]); g_fm[i] = (float *)malloc(W * H * 4); } free(g_fSeen); g_fSeen = (u32 *)malloc(W * H * 4); g_fW = W; g_fH = H; dt = 9; }
    if (dt > 1 && g_fSeen) memset(g_fSeen, 0, W * H * 4);      // a new battle
    g_fStep = 1 - expf((float)-dt / 0.12f);
}
static void fogPart(void *self, int cx, int cy) {
    g_fogN = 0; g_fogOn = cfg.fog && dev && g_fSeen; oDrawFog(self); g_fogOn = false; if (!g_fogN) return;
    float b[4] = { 9, 9, -9, -9 }; for (int q = 0; q < g_fogN; q++) for (int i = 0; i < 4; i++) { const Vtx &v = g_fogQ[q][i]; b[0] = fminf(b[0], v.s); b[1] = fminf(b[1], v.t); b[2] = fmaxf(b[2], v.s); b[3] = fmaxf(b[3], v.t); }
    int i0[2], i1[2], o[2]; for (int k = 0; k < 2; k++) {
        i0[k] = (int)floorf(b[k] * 128 - 0.49f); i1[k] = (int)floorf(b[k + 2] * 128 - 0.51f) + 1; if (i0[k] < 0) i0[k] = 0; if (i1[k] > 127) i1[k] = 127; if (i1[k] < i0[k]) return;
        o[k] = (int)floorf((k ? cy : cx) / 16.f - b[k] * 128 + 0.5f) + FB;      // the point 0 of the picture on the map
    }
    if (g_logFrame) logf("fog: %d quads, camera %d,%d, picture from %.3f,%.3f to %.3f,%.3f, on the map %d,%d", g_fogN, cx, cy, b[0] * 128, b[1] * 128, b[2] * 128, b[3] * 128, o[0] - FB, o[1] - FB);
    const u16 *px = (const u16 *)g_fogSrc->raw;
    for (int y = i0[1]; y <= i1[1]; y++) for (int x = i0[0]; x <= i1[0]; x++) {
        int X = x + o[0], Y = y + o[1]; if (X < 0 || Y < 0 || X >= g_fW || Y >= g_fH) continue; int k = Y * g_fW + X; if (g_fSeen[k] == g_fNow) continue;
        int a = px[y * 128 + x] >> 12; float s = g_fSeen[k] == g_fNow - 1 && g_fSeen[k] ? g_fStep : 1, u = a > 11, w = a > 4; g_fSeen[k] = g_fNow;
        if (s == 1) { g_fm[0][k] = u; g_fm[1][k] = w; } else { g_fm[0][k] += (u - g_fm[0][k]) * s; g_fm[1][k] += (w - g_fm[1][k]) * s; }
    }
    static float in[160][160], mid[160][160], G[FR + 1]; static u32 out[160][160]; if (!G[0]) { float t = 0; for (int i = 0; i <= FR; i++) { G[i] = expf(-i * i / (2 * 1.9f * 1.9f)); t += i ? 2 * G[i] : G[i]; } for (int i = 0; i <= FR; i++) G[i] /= t; }
    int E = FR + 3, w = i1[0] - i0[0] + 1 + 2 * E, h = i1[1] - i0[1] + 1 + 2 * E; memset(out, 0, sizeof out);
    for (int c = 0; c < 2; c++) {
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {      // what lies beside the view is known from before, or is taken like the edge
            int px = x + i0[0] - E, py = y + i0[1] - E, X = px + o[0], Y = py + o[1]; bool ok = X >= 0 && Y >= 0 && X < g_fW && Y < g_fH && g_fSeen[Y * g_fW + X];
            if (!ok) { px = px < i0[0] ? i0[0] : px > i1[0] ? i1[0] : px; py = py < i0[1] ? i0[1] : py > i1[1] ? i1[1] : py; X = px + o[0]; Y = py + o[1]; X = X < 0 ? 0 : X >= g_fW ? g_fW - 1 : X; Y = Y < 0 ? 0 : Y >= g_fH ? g_fH - 1 : Y; }
            in[y][x] = g_fm[c][Y * g_fW + X];
        }
        for (int y = 0; y < h; y++) for (int x = FR; x < w - FR; x++) { const float *q = &in[y][x]; float t = q[0] * G[0]; for (int i = 1; i <= FR; i++) t += (q[i] + q[-i]) * G[i]; mid[y][x] = t; }
        for (int y = FR; y < h - FR; y++) for (int x = FR; x < w - FR; x++) { float t = mid[y][x] * G[0]; for (int i = 1; i <= FR; i++) t += (mid[y + i][x] + mid[y - i][x]) * G[i]; out[y][x] |= (u32)(t * 255 + 0.5f) << (8 * c); }
    }
    if (!g_fogT) {
        D3D11_TEXTURE2D_DESC d = {}; d.Width = d.Height = FT; d.MipLevels = d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(dev->CreateTexture2D(&d, 0, &g_fogT))) return; dev->CreateShaderResourceView(g_fogT, 0, &g_fogV);
    }
    flush(); int L = i0[0] - 3 + FO, T = i0[1] - 3 + FO; D3D11_BOX box = { (UINT)L, (UINT)T, 0, (UINT)(L + w - 2 * FR), (UINT)(T + h - 2 * FR), 1 }; ctx->UpdateSubresource(g_fogT, 0, &box, &out[FR][FR], sizeof out[0], 0);
    g_cur = g_fogSt; g_cur.fog = 1;
    for (int q = 0; q < g_fogN; q++) { Vtx *v = g_fogQ[q]; for (int i = 0; i < 4; i++) { v[i].s = (v[i].s * 128 + FO) / FT; v[i].t = (v[i].t * 128 + FO) / FT; } Vtx *e = emit(6); e[0] = v[0]; e[1] = v[1]; e[2] = v[2]; e[3] = v[0]; e[4] = v[2]; e[5] = v[3]; }
    flush();
}
static void __fastcall hDrawFog(void *self) {
    enum { MAX = 1792 }; int *c[2], *w[2], m[2], c0[2], w0[2], n[2], z[2];
    for (int i = 0; i < 2; i++) {
        c[i] = (int *)(*g_game + g_oCam[i]); w[i] = (int *)(*g_game + g_oView[i]); m[i] = *(int *)(*g_game + g_oMap[i]) * 16; c0[i] = *c[i]; w0[i] = *w[i];
        n[i] = (w0[i] + MAX - 1) / MAX; if (n[i] < 1) n[i] = 1; z[i] = (w0[i] / n[i] + 31) & ~31; if (n[i] == 1) z[i] = w0[i];
    }
    if (cfg.fog && dev && m[0] > 0 && m[1] > 0 && m[0] < 65536 && m[1] < 65536) fogFrame(m[0] / 16, m[1] / 16);
    if (n[0] == 1 && n[1] == 1) { fogPart(self, c0[0], c0[1]); return; }
    for (int j = 0; j < n[1]; j++) for (int i = 0; i < n[0]; i++) {
        int o[2] = { i * z[0], j * z[1] }; bool in = true;
        for (int k = 0; k < 2; k++) { *c[k] = c0[k] + o[k]; *w[k] = w0[k] - o[k] < z[k] ? w0[k] - o[k] : z[k]; if (*w[k] <= 0 || (o[k] && *c[k] + 192 > m[k])) in = false; }      // nothing of the map there
        g_fogX = (float)o[0]; g_fogY = (float)o[1]; if (in) fogPart(self, *c[0], *c[1]);
    }
    for (int k = 0; k < 2; k++) { *c[k] = c0[k]; *w[k] = w0[k]; } g_fogX = g_fogY = 0;
}
// A map smaller than the battle view (4K at x1) makes the camera negative and the game crashes: show no more than the map, enlarged to fill the screen.
typedef void (__cdecl *ClampCam)();
static ClampCam oClampCam, oClampAim; static u8 *(__cdecl *g_miniMap)(); static bool g_miniOld; static u32 g_oRect, g_oMapPx[2]; static u8 **g_camGame;
static void fitView() {
    u8 *g = g_camGame ? *g_camGame : 0; if (!g || !cfg.logicalW) return; int *r = (int *)(g + g_oRect), mw = *(int *)(g + g_oMapPx[0]), mh = *(int *)(g + g_oMapPx[1]);      // r: left, top, right, bottom, width, height; 25, 26: width and height in cells of 16
    float W = cfg.logicalW - 128.f, H = cfg.logicalH - 48.f, f = 1; if (r[4] <= 0 || r[5] <= 0 || mw < 64 || mh < 64) return;
    f = fmaxf(1, fmaxf(W / mw, H / mh)); int w = (int)(W / f + 0.01f), h = (int)(H / f + 0.01f); if (w > mw) w = mw; if (h > mh) h = mh;
    if (r[4] == w && r[5] == h && g_vw == w && g_vh == h) return;
    r[2] = r[0] + w - 1; r[3] = r[1] + h - 1; r[4] = w; r[5] = h; r[25] = (w + 15) / 16; r[26] = (h + 15) / 16; g_vw = w; g_vh = h; g_zoom = fmaxf(W / w, H / h); g_miniOld = true; g_ws = cfg.world * g_zoom; if (g_zoom > 1.001f) g_scaled = true; logf("battle view %dx%d of the map %dx%d, enlarged x%.3f", w, h, mw, mh, g_zoom);
}
static void __cdecl hClampCam() {
    fitView(); oClampCam(); if (!g_miniOld || !g_miniMap) return; g_miniOld = false; u8 *g = *g_camGame, *m = g_miniMap(); int *r = (int *)(g + g_oRect);      // the frame on the small map was made for the old size
    if (m) { *(int *)(m + 0x40) = r[25] * 16 * *(int *)(m + 0x30) / *(int *)(g + g_oMapPx[0]); *(int *)(m + 0x44) = r[26] * 16 * *(int *)(m + 0x34) / *(int *)(g + g_oMapPx[1]); }
}
static void __cdecl hClampAim() { fitView(); oClampAim(); }
static void installFitView() {
    static const char *P = "\xA1\0\0\0\0\x56\x8B\x88\0\0\0\0\x8B\x90\0\0\0\0\x8B\xB0\0\0\0\0\x2B\xCA\x8B\x90\0\0\0\0\x2B\xD6\x8B\xB0\0\0\0\0\x85\xF6\x7D\x0C";
    u8 *f = findCode(P, "x????xxx????xx????xx????xxxx????xxxx????xxxx"); if (!f || memcmp(f + 0x80, f, 36)) { logf("camera code %p not known", f); return; }
    u32 vw = *(u32 *)(f + 14), vh = *(u32 *)(f + 20); if (vh != vw + 4) { logf("camera code differs"); return; }
    u8 *t = (u8 *)VirtualAlloc(0, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (!t) return;
    for (int i = 0; i < 2; i++) { u8 *a = f + 0x80 * i, *b = t + 16 * i; memcpy(b, a, 5); b[5] = 0xE9; int d = (int)(a + 5 - (b + 10)); memcpy(b + 6, &d, 4); }
    g_camGame = *(u8 ***)(f + 1); g_oMapPx[0] = *(u32 *)(f + 8); g_oMapPx[1] = *(u32 *)(f + 28); g_oRect = vw - 16;
    if (f[0x68] == 0xE8) g_miniMap = (u8 *(__cdecl *)())(f + 0x6D + *(int *)(f + 0x69));
    oClampCam = (ClampCam)t; oClampAim = (ClampCam)(t + 16); hookJump(f, (void *)hClampCam); hookJump(f + 0x80, (void *)hClampAim); logf("camera %p, view at %x, map at %x %x", f, g_oRect, g_oMapPx[0], g_oMapPx[1]);
}
// ---------------------------------------------------------------- smooth movement of the units
typedef void (__stdcall *DrawWorld)(int, int);
static DrawWorld oDrawWorld; static u32 g_oUnit0, g_oSeen, g_oSeenN, g_oTick; static int g_animLog;
struct Piece { u8 *def; int off[3]; u16 ang[3], pad; int pos[3]; u8 *vtx; u16 done, flags; Piece *next, *child; u32 more; };      // a part of a model as the game keeps it
// The game moves the units and the parts of their models 30 times a second, whatever the frame rate. Between two such steps draw them on
// the way from the last but one state to the last one (so everything is shown a thirtieth of a second later). The direction a unit
// faces is left alone. The state in between is written into the game's own data for the time of the drawing and taken back after it.
struct Pose { int off[3]; u16 ang[3]; };
struct UnitAnim { u8 *m; int n, seen, lvl, fresh; bool moves, saved; int pos[2][3], posWas[3], posSet[3]; Pose *p[3], *set, *base; };      // p: last but one step, last step, state to take back
static UnitAnim g_ua[8192]; static int g_step, g_tPrev, g_tNow = -1, g_lvls = 4; static float g_stepAt; static double g_worldMs;      // g_stepAt: 0..1 between the two steps
static bool stepClock(int T) {              // true: the game has made a step
    static u64 hz, last, at[16]; static int val[16], n; static double D; if (!hz) { LARGE_INTEGER q; QueryPerformanceFrequency(&q); hz = q.QuadPart; }
    u64 t = tick(); double dt = last ? (double)(t - last) / hz : 0; last = t; bool step = T != g_tNow;
    if (step) {
        if (T < g_tNow || T > g_tNow + 40 || (n && (double)(t - at[(n - 1) & 15]) / hz > 0.3)) { n = 0; D = T; g_tPrev = T; } else g_tPrev = g_tNow;
        g_tNow = T; g_step++; at[n & 15] = t; val[n & 15] = T; n++;
    }
    int k = n > 16 ? n & 15 : 0, e = (n - 1) & 15; double rate = n > 2 ? (val[e] - val[k]) / ((double)(at[e] - at[k]) / hz + 1e-6) : 60;
    D += dt * rate; D += ((g_tPrev + g_tNow) * 0.5 - D) * (1 - exp(-dt / 0.25)); if (D < g_tPrev) D = g_tPrev; if (D > g_tNow) D = g_tNow;      // steady time that stays between the steps
    g_stepAt = g_tNow > g_tPrev ? (float)((D - g_tPrev) / (g_tNow - g_tPrev)) : 1; return step;
}
static int mid(int a, int b, float f, int jump) { int d = b - a; return d > jump || d < -jump ? b : a + (int)lroundf(d * f); }
static void poseGet(Piece *P, int n, Pose *o) { for (int i = 0; i < n; i++) { memcpy(o[i].off, P[i].off, 12); memcpy(o[i].ang, P[i].ang, 6); } }
static void poseSet(Piece *P, int n, const Pose *o) { for (int i = 0; i < n; i++) { memcpy(P[i].off, o[i].off, 12); memcpy(P[i].ang, o[i].ang, 6); } }
static void __stdcall hDrawWorld(int a, int b) {
    u8 *g = *g_game; if (!g || !cfg.smoothUnits) { u64 t = tick(); oDrawWorld(a, b); g_worldMs += (tick() - t) * g_msPerTick; return; }
    int n = *(int *)(g + g_oSeenN); u16 *id = *(u16 **)(g + g_oSeen); u8 *U = *(u8 **)(g + g_oUnit0); if (!U || !id || n < 0 || n > 8192) n = 0;
    bool made = stepClock(*(int *)(g + g_oTick)); float f = g_stepAt; int L = g_lvls, q = L > 1 ? (int)(f * L + 0.5f) : 1; static u16 list[8192]; int N = 0;
    for (int i = 0; i < n; i++) {
        int k = id[i]; u8 *u = U + k * 312; if (!k || k >= 8192 || !(*(u32 *)(u + 0x130) & 0x1000000)) continue; u8 *m = *(u8 **)(u + 0xc0); if (!m) continue; int c = *(int *)m; if (c < 1 || c > 256) continue;
        UnitAnim &A = g_ua[k]; Piece *P = (Piece *)(m + g_oRoot + 4), *root = *(Piece **)(m + g_oRoot); int *pos = (int *)(u + 0x68); if (A.saved || root < P || root >= P + c) continue;
        if (A.m != m || A.n != c) { free(A.base); A.base = A.p[0] = (Pose *)malloc(4 * c * sizeof(Pose)); if (!A.base) { A.m = 0; continue; } for (int j = 1; j < 3; j++) A.p[j] = A.p[0] + j * c; A.set = A.p[0] + 3 * c; A.m = m; A.n = c; A.seen = -9; }
        if (A.seen != g_step) {
            bool go = A.seen == g_step - 1; if (go) { Pose *x = A.p[0]; A.p[0] = A.p[1]; A.p[1] = x; memcpy(A.pos[0], A.pos[1], 12); }
            poseGet(P, c, A.p[1]); memcpy(A.pos[1], pos, 12); if (!go) { memcpy(A.p[0], A.p[1], c * sizeof(Pose)); memcpy(A.pos[0], pos, 12); }
            A.moves = memcmp(A.p[0], A.p[1], c * sizeof(Pose)) != 0; A.seen = g_step; A.lvl = -1;
        }
        bool walks = memcmp(A.pos[0], A.pos[1], 12) != 0; if (!A.moves && !walks) continue;
        poseGet(P, c, A.p[2]); memcpy(A.posWas, pos, 12); A.saved = true; list[N++] = k;
        for (int j = 0; j < 3; j++) { if (walks && pos[j] == A.pos[1][j]) pos[j] = mid(A.pos[0][j], pos[j], f, 64 << 16); A.posSet[j] = pos[j]; }
        if (!A.moves || L < 2) { memcpy(A.set, A.p[2], c * sizeof(Pose)); continue; }
        if (A.lvl == q && *(int *)(m + 8) == 1 && *(int *)(m + 4) != 0 && A.fresh == *(int *)(m + 4)) { *(int *)(m + 8) = 0; memcpy(A.set, A.p[2], c * sizeof(Pose)); continue; }      // the picture of this pose is there already
        for (int j = 0; j < c; j++) { const Pose &x = A.p[0][j], &y = A.p[1][j]; Pose &z = A.set[j]; float h = (float)q / L;
            for (int e = 0; e < 3; e++) { z.off[e] = mid(x.off[e], y.off[e], h, 12 << 16); short d = (short)(y.ang[e] - x.ang[e]); z.ang[e] = d > 0x3800 || d < -0x3800 ? (h < 0.5f ? x : y).ang[e] : (u16)(x.ang[e] + (int)lroundf(d * h)); }
            if (abs((short)(y.ang[0] - x.ang[0])) > 0x3800 || abs((short)(y.ang[1] - x.ang[1])) > 0x3800 || abs((short)(y.ang[2] - x.ang[2])) > 0x3800) memcpy(z.ang, (h < 0.5f ? x : y).ang, 6);      // the same direction written with other angles
        }
        poseSet(P, c, A.set); made = true; *(int *)(m + 8) = 1; *(int *)(m + 4) = 0; if (root) root->done = 0; A.lvl = q;
    }
    if (g_animLog > 0) { g_animLog--; for (int i = 0; i < N && i < 4; i++) { UnitAnim &A = g_ua[list[i]]; logf("anim T%d %d at %.3f level %d of %d u%d pos %.3f %.3f ang %x", g_tNow, g_step, f, q, L, list[i], A.posSet[0] / 65536.f, A.posSet[2] / 65536.f, A.n > 7 ? A.set[7].ang[0] : 0); } }
    u64 t0 = tick(); oDrawWorld(a, b); u64 t1 = tick();
    for (int i = 0; i < N; i++) {
        UnitAnim &A = g_ua[list[i]]; u8 *u = U + list[i] * 312, *m = A.m; int *pos = (int *)(u + 0x68); Piece *P = (Piece *)(m + g_oRoot + 4), *root = *(Piece **)(m + g_oRoot); A.saved = false; if (*(u8 **)(u + 0xc0) != m) continue;
        for (int j = 0; j < 3; j++) if (pos[j] == A.posSet[j]) pos[j] = A.posWas[j];
        if (!A.moves || L < 2) continue;
        for (int j = 0; j < A.n; j++) { for (int e = 0; e < 3; e++) if (P[j].off[e] == A.set[j].off[e]) P[j].off[e] = A.p[2][j].off[e]; for (int e = 0; e < 3; e++) if (P[j].ang[e] == A.set[j].ang[e]) P[j].ang[e] = A.p[2][j].ang[e]; }
        *(int *)(m + 8) = 1; if (root) root->done = 0; A.fresh = *(int *)(m + 4);      // the game works the points out again when it needs them
    }
    // More poses between two steps cost time of the processor: take as many as fit. Counted are the frames in which pictures of units were made.
    g_worldMs += (t1 - t0) * g_msPerTick; static double sum; static int cnt; static u64 from; static double hz; if (!hz) { LARGE_INTEGER h; QueryPerformanceFrequency(&h); hz = (double)h.QuadPart; } if (!from) from = t1;
    if (made) { sum += (t1 - t0) / hz * 1000; cnt++; } if (t1 - from > hz / 2 && cnt > 3) { double ms = sum / cnt; if (ms > 11 && g_lvls > 1) g_lvls /= 2; else if (ms < 7 && g_lvls < 4) g_lvls *= 2; sum = 0; cnt = 0; from = t1; }
}
// The game puts a unit on whole pixels of its own picture. Give it the rest of its place, or it trembles when the picture is enlarged.
typedef void (__stdcall *DrawUnit)(u8 *);
static double g_pLava; static u64 g_pPix; static int g_pUnits;      // measured by tests
static DrawUnit oDrawUnit; static int g_load, g_crowd;
static void __stdcall hDrawUnit(u8 *u) { const int *p = (const int *)(u + 0x68); g_unitNow = u; g_fracX = (p[0] & 0xffff) / 65536.f; g_fracY = (p[2] & 0xffff) / 65536.f; bool made = *(int *)(*(u8 **)(u + 0xc0) + 4) == 0; g_pUnits += made; oDrawUnit(u);
    for (int i = 0; i < g_crowd; i++) { u8 *m = *(u8 **)(u + 0xc0); if (made) { *(int *)(m + 8) = 1; *(int *)(m + 4) = 0; if (Piece *q = *(Piece **)(m + g_oRoot)) q->done = 0; } oDrawUnit(u); }      // test: as if there were more of them
    if (g_load > 0) { u64 t = tick(); u8 *m = *(u8 **)(u + 0xc0); for (int i = 0; i < g_load; i++) { *(int *)(m + 8) = 1; *(int *)(m + 4) = 0; if (Piece *q = *(Piece **)(m + g_oRoot)) q->done = 0; oDrawUnit(u); } flush(); logf("load: %d pictures of a unit, %.3f ms each", g_load, (tick() - t) * g_msPerTick / g_load); g_load = 0; }      // test
    g_unitNow = 0; g_fracX = g_fracY = 0; }
static void installSmoothUnits() {
    u8 *w = findCode("\x55\x8B\xEC\x81\xEC\x40\x01\x00\x00\x53\x56\x57\xE8\x00\x00\x00\x00\x8B\xC8\xE8\x00\x00\x00\x00\x8B\xF8\xA1\x00\x00\x00\x00\x33\xDB", "xxxxxxxxxxxxx????xxx????xxx????xx");
    u8 *l = findCode("\x8B\x86\x00\x00\x00\x00\x8B\xBE\x00\x00\x00\x00\x85\xC0\xC7\x45\xFC\x00\x00\x00\x00\x0F\x8E\x00\x00\x00\x00\x66\x8B\x07\x66\x85\xC0\x74\x00\x8B\x96\x00\x00\x00\x00\x25\xFF\xFF\x00\x00\x8D\x0C\x80\xC1\xE1\x03\x2B\xC8\x8D\x0C\xCA", "xx????xx????xxxxxxxxxxx????xxxxxxx?xx????xxxxxxxxxxxxxxxx");
    u8 *f = findCode("\x55\x8B\xEC\x83\xEC\x08\x56\x57\xE8\x00\x00\x00\x00\x8B\x0D\x00\x00\x00\x00\x8B\xD0\x2B\x91\x00\x00\x00\x00\x89\x91", "xxxxxxxxx????xx????xxxx????xx"); logf("smooth units: %p %p %p", w, l, f);
    if (!w || !l || !f || !g_game) return;
    g_oSeenN = *(u32 *)(l + 2); g_oSeen = *(u32 *)(l + 8); g_oUnit0 = *(u32 *)(l + 37); g_oTick = *(u32 *)(f + 23) + 16;
    u8 *t = (u8 *)VirtualAlloc(0, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (!t) return;
    memcpy(t, w, 9); t[9] = 0xE9; int d = (int)(w + 9 - (t + 14)); memcpy(t + 10, &d, 4); oDrawWorld = (DrawWorld)t; hookJump(w, (void *)hDrawWorld);
    u8 *u = findCode("\x55\x8B\xEC\x57\x8B\x7D\x08\x8B\x87\xA8\x00\x00\x00\x85\xC0\x75\x00\x56\x57\xE8", "xxxxxxxxxxxxxxxx?xxx"); logf("  unit %p, list at %x, tick at %x", u, g_oSeen, g_oTick); if (!u) return;
    u8 *tr = u + 0x18 + *(int *)(u + 0x14), *q = findCode("\x8D\x9E\x00\x00\x00\x00\x8D\x45\xF0\x6A\x01\x50\x8B\xCB\xE8", "xx????xxxxxxxxx"); if (tr[0x29] != 0x8B || tr[0x2A] != 0x91 || !q) { logf("  model code %p, %p not known", tr, q); cfg.smoothUnits = false; return; }
    g_oRoot = *(u32 *)(tr + 0x2B); g_oPic = *(u32 *)(q + 2); logf("  model: parts at %x, picture at %x", g_oRoot, g_oPic);
    t += 32; memcpy(t, u, 7); t[7] = 0xE9; d = (int)(u + 7 - (t + 12)); memcpy(t + 8, &d, 4); oDrawUnit = (DrawUnit)t; hookJump(u, (void *)hDrawUnit);
}
static void installRing() {
    u8 *f = findCode("\x55\x8B\xEC\x81\xEC\x94\x04\x00\x00\xA1\x00\x00\x00\x00\x8B\x88\x00\x00\x00\x00\x85\xC9\x0F\x85", "xxxxxxxxxx????xx????xxxx"); logf("selection ring %p", f);
    if (f) { g_ringLo = (u32)(uintptr_t)f; g_ringHi = g_ringLo + 28 + *(int *)(f + 24) + 8; }
}
static void installFog() {
    u8 *f = findCode("\x55\x8B\xEC\xB8\xB4\x11\x00\x00\xE8\x00\x00\x00\x00\xA1\x00\x00\x00\x00\x53\x8B\xD9\x56", "xxxxxxxxx????x????xxxx"); logf("fog %p", f);
    if (!f || f[0xc3] != 0x8b || f[0xc9] != 0x8b || f[0xf3] != 0x8b || f[0x10c] != 0x8b || f[0x183] != 0x8b || f[0x19f] != 0x8b) { logf("fog of war code not found"); return; }
    u8 *t = (u8 *)VirtualAlloc(0, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (!t) return;
    g_game = *(u8 ***)(f + 14); g_oCam[0] = *(u32 *)(f + 0xc5); g_oCam[1] = *(u32 *)(f + 0xcb); g_oView[0] = *(u32 *)(f + 0xf5); g_oView[1] = *(u32 *)(f + 0x10e); g_oMap[0] = *(u32 *)(f + 0x185); g_oMap[1] = *(u32 *)(f + 0x1a1);
    memcpy(t, f, 8); t[8] = 0xE9; int d = (int)(f + 8 - (t + 13)); memcpy(t + 9, &d, 4); oDrawFog = (DrawFog)t; hookJump(f, (void *)hDrawFog);
    logf("  camera %x %x view %x %x map %x %x", g_oCam[0], g_oCam[1], g_oView[0], g_oView[1], g_oMap[0], g_oMap[1]);
}
// The textures of the units (8x8 to 64x64 pixels) are read once by the game. Right after that each picture that is known
// (size and content) gets a larger one from takremaster\units.bin; a face of a model always takes the whole picture.
// A picture wider than 256 is not drawn by the game at all.
struct UnitRec { u32 h0, h1; u16 w, h; u32 off[2]; u8 k[2]; u16 pad; };      // [0] for UnitDetail 2, [1] for 4
typedef void (__cdecl *LoadUnitTex)();
static LoadUnitTex oLoadUnitTex; static u32 g_oUtN, g_oUtList; static u8 **g_utGame; static UnitRec *g_unitRec; static int g_nUnitRec; static u8 *g_unitPx; static u32 g_unitFrom, g_unitTo;
static void __cdecl hLoadUnitTex() {
    oLoadUnitTex(); int n = g_nUnitRec, seen = 0, done = 0, set = cfg.unitDetail >= 4; UnitRec *R = g_unitRec; u8 *g = *g_utGame; if (!g) return;
    int c = *(int *)(g + g_oUtN); u8 **list = *(u8 ***)(g + g_oUtList); if (!list || c < 0 || c > 4096) return;
    for (int i = 0; i < c; i++) {
        u8 *f = list[i]; if (!f) continue; int e = *(short *)(f + 4);
        for (int j = 0; j < e; j++) {
            u8 *a = *(u8 **)(f + 12 + 4 * j); int m = *(u16 *)a;
            for (int q = 0; q < m; q++) {
                u8 *r = *(u8 **)(a + 0x28 + 8 * q); u32 w = *(u16 *)r, h = *(u16 *)(r + 2); if (!w || !h || w > 256 || h > 256 || r[9] || r[10]) continue;      // only plain pictures
                seen++; const u8 *d = *(const u8 **)(r + 16); u32 h0 = 0x811c9dc5, h1 = 0x01234567; for (u32 x = 0; x < w * h; x++) { h0 = (h0 ^ d[x]) * 16777619u; h1 = (h1 + d[x]) * 2654435761u; h1 ^= h1 >> 15; }
                int lo = 0, hi = n; while (lo < hi) { int z = (lo + hi) / 2; if (R[z].h0 < h0 || (R[z].h0 == h0 && R[z].h1 < h1)) lo = z + 1; else hi = z; }
                while (lo < n && R[lo].h0 == h0 && R[lo].h1 == h1 && (R[lo].w != w || R[lo].h != h)) lo++;
                if (lo >= n || R[lo].h0 != h0 || R[lo].h1 != h1) continue; u32 k = R[lo].k[set], o = R[lo].off[set]; if (k < 2 || k > 4 || w * k > 256 || o < g_unitFrom || o + w * h * k * k > g_unitTo) continue;
                *(u8 **)(r + 16) = g_unitPx + (o - g_unitFrom); *(u16 *)r = (u16)(w * k); *(u16 *)(r + 2) = (u16)(h * k); done++;
            }
        }
    }
    logf("unit textures: %d files, %d of %d pictures replaced", c, done, seen);
}
static void installUnitTextures() {
    u8 *f = findCode("\x55\x8B\xEC\x81\xEC\x1C\x02\x00\x00\x53\x56\x57\x68\x00\x00\x00\x00\x68\x00\x00\x00\x00\x8D\x85\xFC\xFE\xFF\xFF\x68", "xxxxxxxxxxxxx????x????xxxxxxx");
    if (!f || f[0x3c] != 0x8b || f[0x3d] != 0x15 || f[0x51] != 0x89 || f[0x52] != 0x8a || f[0x75] != 0x89 || f[0x76] != 0xb1) { logf("unit texture code %p not known", f); return; }
    char p[MAX_PATH + 40]; snprintf(p, sizeof p, "%stakremaster\\units.bin", g_dir); FILE *F = fopen(p, "rb"); if (!F) { logf("no unit textures"); return; }
    u32 hd[4] = { 0 }; fread(hd, 1, 16, F); fseek(F, 0, SEEK_END); u32 end = (u32)ftell(F), rec = 16 + hd[1] * (u32)sizeof(UnitRec); bool good = hd[0] == 0x32554b54 && hd[1] && hd[1] <= 100000 && hd[2] >= rec && hd[2] <= end;
    if (good) {
        g_unitFrom = cfg.unitDetail >= 4 ? hd[2] : rec; g_unitTo = cfg.unitDetail >= 4 ? end : hd[2]; g_nUnitRec = (int)hd[1]; g_unitRec = (UnitRec *)malloc(rec - 16); g_unitPx = (u8 *)malloc(g_unitTo - g_unitFrom + 1);
        fseek(F, 16, SEEK_SET); good = g_unitRec && g_unitPx && fread(g_unitRec, 1, rec - 16, F) == rec - 16; fseek(F, (long)g_unitFrom, SEEK_SET); good = good && fread(g_unitPx, 1, g_unitTo - g_unitFrom, F) == g_unitTo - g_unitFrom;
    }
    fclose(F); if (!good) { logf("units.bin is damaged"); free(g_unitRec); free(g_unitPx); g_unitRec = 0; g_unitPx = 0; return; }
    u8 *t = (u8 *)VirtualAlloc(0, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (!t) return;
    g_utGame = *(u8 ***)(f + 0x3e); g_oUtN = *(u32 *)(f + 0x53); g_oUtList = *(u32 *)(f + 0x77);
    memcpy(t, f, 9); t[9] = 0xE9; int d = (int)(f + 9 - (t + 14)); memcpy(t + 10, &d, 4); oLoadUnitTex = (LoadUnitTex)t; hookJump(f, (void *)hLoadUnitTex);
    logf("unit textures: code %p, %u pictures, %u KB, list at %x, %x", f, hd[1], (g_unitTo - g_unitFrom) >> 10, g_oUtN, g_oUtList);
}
// The burning lava on a building that is being made is computed for every pixel of its picture: keep its size with the larger picture.
static int g_unitK; static short g_lava[1024];

static void __fastcall hLava(void *, int, u8 *pic, int t) {
    if (!pic) return; u64 q0 = tick(); g_pPix += *(u16 *)pic * *(u16 *)(pic + 2); int w = *(u16 *)pic, h = *(u16 *)(pic + 2), k = g_unitK, m = (128 << k) - 1, add = (u8)(t >> 2); u8 key = pic[8], *p = *(u8 **)(pic + 16);
    static int *by; static int cap; if (cap < w) { cap = w + 256; by = (int *)realloc(by, cap * sizeof(int)); if (!by) { cap = 0; return; } }
    for (int x = 0; x < w; x++) by[x] = g_lava[(((t << k) + x) >> 1) & m] >> (4 - k);
    for (int y = 0; y < h; y++) {
        int bx = g_lava[y & m] >> (4 - k);
        for (int x = 0; x < w; x++, p++) if (*p != key) *p = (u8)((((g_lava[(by[x] + y) & m] + g_lava[(bx + x) & m]) >> 4) + add & 0x7f) + 0x20);
    }
    g_pLava += (tick() - q0) * g_msPerTick;
}
// The game packs a unit's picture into a buffer of 256 KB; a larger picture may not fit: say that it cannot be packed.
static int (__fastcall *oPackPic)(void *, int, u8 *);
static int __fastcall hPackPic(void *self, int, u8 *pic) { return *(u16 *)pic * *(u16 *)(pic + 2) > 0x20000 ? 0 : oPackPic(self, 0, pic); }
// The left and right ends of a polygon's rows are kept in a table of 2000 rows: give it 16384.
static bool moveEdgeTable() {
    u8 *f = findCode("\x8B\x71\x04\x89\x7D\xD0\x89\x35\0\0\0\0\x8B\x59\x04", "xxxxxxxx????xxx"); if (!f) return false;
    u32 old = *(u32 *)(f + 8) + 4; u8 *b = (u8 *)GetModuleHandleA(0); auto nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew); auto s = IMAGE_FIRST_SECTION(nt); b += s->VirtualAddress;
    u8 *at[16]; int n = 0; for (size_t i = 3; i + 4 <= s->Misc.VirtualSize; i++) {
        u32 v = *(u32 *)(b + i) - old; if (v >= 0x28) continue;
        bool known = (v == 0 || v == 4 || v == 0x18) && ((b[i - 1] >= 0xB8 && b[i - 1] <= 0xBF) || (b[i - 3] == 0xC7 && b[i - 2] == 0x45)); if (!known || n == 16) return false; at[n++] = b + i;
    }
    if (n != 8) return false; u8 *t = (u8 *)VirtualAlloc(0, 16384 * 0x28, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); if (!t) return false;
    for (int i = 0; i < n; i++) { u32 v = *(u32 *)at[i] - old + (u32)(uintptr_t)t; poke(at[i], &v, 4); }
    return true;
}
// The rows of a unit's polygons are filled point by point with every number kept in memory. The same four loops, but quick:
// with or without a depth picture, with or without a shade. bp: the frame of the game's function, n: points, u: place in the texture.
#define AT(o) (*(u32 *)(bp + (o)))
static void __cdecl rowZS(u8 *bp, int n, u32 u) {
    u8 *d = (u8 *)AT(0x1c), *z = (u8 *)AT(-0x18); const u8 *tab = (u8 *)AT(-0x2c), *tex = (u8 *)AT(-0xc); const u8 key = bp[0x14]; const int sh = AT(0x24) & 31; u32 v = AT(0x18), q = AT(-0x10); const u32 du = AT(-8), dv = AT(0x10), dq = AT(-0x14);
    for (int i = 0; i < n; i++, u += du, v += dv, q += dq) { u8 t, h = (u8)(q >> 16); if (z[i] <= h && (t = tex[((u32)((int)v >> 16) << sh) + ((int)u >> 16)]) != key) { d[i] = tab[t]; z[i] = h; } }
}
static void __cdecl rowZ(u8 *bp, int n, u32 u) {
    u8 *d = (u8 *)AT(0x1c), *z = (u8 *)AT(-0x18); const u8 *tex = (u8 *)AT(-0xc); const u8 key = bp[0x14]; const int sh = AT(0x24) & 31; u32 v = AT(0x18), q = AT(-0x10); const u32 du = AT(-8), dv = AT(0x10), dq = AT(-0x14);
    for (int i = 0; i < n; i++, u += du, v += dv, q += dq) { u8 t, h = (u8)(q >> 16); if (h > z[i] && (t = tex[(v >> 16 << sh) + (u >> 16)]) != key) { d[i] = t; z[i] = h; } }
}
static void __cdecl rowS(u8 *bp, int n, u32 u) {
    u8 *d = (u8 *)AT(0x1c); const u8 *tab = (u8 *)AT(-0x2c), *tex = (u8 *)AT(-0xc); const u8 key = bp[0x14]; const int sh = AT(0x24) & 31; u32 v = AT(0x18); const u32 du = AT(-8), dv = AT(0x10);
    for (int i = 0; i < n; i++, u += du, v += dv) { u8 t = tex[((u32)((int)v >> 16) << sh) + ((int)u >> 16)]; if (t != key) d[i] = tab[t]; }
}
static void __cdecl rowP(u8 *bp, int n, u32 u) {
    u8 *d = (u8 *)AT(0x1c); const u8 *tex = (u8 *)AT(-0xc); const u8 key = bp[0x14]; const int sh = AT(0x24) & 31; u32 v = AT(0x18); const u32 du = AT(-8), dv = AT(0x10);
    for (int i = 0; i < n; i++, u += du, v += dv) { u8 t = tex[(v >> 16 << sh) + (u >> 16)]; if (t != key) d[i] = t; }
}
#undef AT
// The shadow: every point that is not transparent becomes black.
static void __stdcall hBlacken(u8 *pic) {
    int n = *(u16 *)pic * *(u16 *)(pic + 2), i = 0; u8 *p = *(u8 **)(pic + 16), key = pic[8]; const __m128i k = _mm_set1_epi8((char)key);
    for (; i + 16 <= n; i += 16) { __m128i a = _mm_loadu_si128((__m128i *)(p + i)); _mm_storeu_si128((__m128i *)(p + i), _mm_and_si128(a, _mm_cmpeq_epi8(a, k))); }
    for (; i < n; i++) if (p[i] != key) p[i] = 0;
}
static void installRows() {
    u8 *a = findCode("\x47\x89\x7D\xDC\x8B\x7D\xE8\x8B\x45\xF0\xC1\xF8\x10\x8A\x0F", "xxxxxxxxxxxxxxx"); if (!a || memcmp(a + 0x85, "\x89\x4D\xF0\x89\x7D\xD8\x60\x8B\x45\x1C\x8B\x5D\xE8", 13) || memcmp(a + 0x125, "\x47\x89\x7D\xD8\x8B\x7D\x18\x8B\x4D\x24\x8B\xD7", 12) || memcmp(a + 0x180, "\x89\x7D\xD8\x60\x8B\x45\x1C\x8B\x5D\xF4", 10) || memcmp(a + 0x1C1, "\x8B\x75\xDC\x8B\x5D\x08\x8B\x55\xE4", 9)) { logf("  rows of polygons: code not known"); return; }
    auto put = [&](int at, int back, const char *head, int hn, void *fn) {      // head: the instructions before the call that leave the count in edi and push u
        u8 *c = g_cave + g_caveN, *q = c; memcpy(q, head, hn); q += hn; *q++ = 0x57; *q++ = 0x55; *q++ = 0xE8; int d = (int)((u8 *)fn - (q + 4)); memcpy(q, &d, 4); q += 4; *q++ = 0x83; *q++ = 0xC4; *q++ = 12; *q++ = 0xE9; d = (int)(a + back - (q + 4)); memcpy(q, &d, 4); q += 4; g_caveN += (int)(q - c) + 4; hookJump(a + at, c); };
    put(0, 0x1C4, "\x47\x53", 2, (void *)rowZS); put(0x85, 0x1C1, "\x89\x4D\xF0\xFF\x75\xD4", 6, (void *)rowZ); put(0x125, 0x1C4, "\x47\x53", 2, (void *)rowS); put(0x180, 0x1C1, "\xFF\x75\xD4", 3, (void *)rowP);
    u8 *b = findCode("\x55\x8B\xEC\x8B\x55\x08\x33\xC0\x33\xC9\x56\x66\x8B\x42\x02\x66\x8B\x0A\x0F\xAF\xC1\x8B\x4A\x10", "xxxxxxxxxxxxxxxxxxxxxxxx"); if (b) hookJump(b, (void *)hBlacken); logf("  rows of polygons %p, shadow %p", a, b);
}
// The pictures of units live in one block of memory that is used round and round: the newest picture throws out the oldest ones.
// Its size follows the resolution, not our finer pictures: it was so small that units were painted anew in every frame, and a
// building site (two big pictures at once) lost one of them and the game crashed.
static u32 __cdecl unitMemory(u32 size) {
    u64 want = (u64)size * g_unitN * g_unitN, big = 0; MEMORY_BASIC_INFORMATION m; for (u8 *p = 0; VirtualQuery(p, &m, sizeof m); p = (u8 *)m.BaseAddress + m.RegionSize) { if (m.State == MEM_FREE && m.RegionSize > big) big = m.RegionSize; if ((u8 *)m.BaseAddress + m.RegionSize <= p) break; }
    u64 most = big / 3 < (256u << 20) ? big / 3 : 256u << 20; if (want > most) want = most; want &= ~(u64)4095; if (want < size) want = size; logf("memory for pictures of units: %u KB -> %u KB, largest free block %u MB", size >> 10, (u32)(want >> 10), (u32)(big >> 20)); return (u32)want;
}
static void installUnitMemory() {
    u8 *a = findCode("\xBE\xFF\x0F\x00\x00\x2B\xF0\x8B\x4A\x10\x81\xE6\x00\xF0\xFF\xFF\x56\xE8", "xxxxxxxxxxxxxxxxxx"); if (!a) { logf("  memory of units: code not known"); return; }
    u8 c[] = { 0x81, 0xE6, 0x00, 0xF0, 0xFF, 0xFF, 0x51, 0x56, 0xB8, 0, 0, 0, 0, 0xFF, 0xD0, 0x5E, 0x59, 0x8B, 0xF0 }; void *f = (void *)unitMemory; memcpy(c + 9, &f, 4); jumpToCave(a + 10, 6, c, sizeof c);      // and esi, ~4095; push ecx; push esi; call unitMemory; pop esi; pop ecx; mov esi, eax
}
static void installUnitDetail(int n) {
    int k = n == 8 ? 3 : n == 4 ? 2 : n == 2 ? 1 : 0; if (!k) return;
    u8 *d = findCode("\x55\x8B\xEC\x81\xEC\xA8\x00\x00\x00\x53\x56\x8B\xD9\xE8\x00\x00\x00\x00\x8B\xC8\xE8\x00\x00\x00\x00\x8B\xF0\x33\xC0\x3D", "xxxxxxxxxxxxxx????xxx????xxxxx");
    u8 *b = findCode("\xC1\xF9\x10\xC1\xF8\x10\x0F\xBF\xF1\x0F\xBF\xC8\x8A\x45\x18\xC1\xFA\x10", "xxxxxxxxxxxxxxxxxx");
    u8 *v = findCode("\x8B\x03\x8B\x53\x04\xC1\xF8\x10\xC1\xFA\x10\x0F\xBF\xF0\x0F\xBF\xC2\x8B\x53\x08\xF7\xDA\xC1\xFA\x10", "xxxxxxxxxxxxxxxxxxxxxxxxx");
    u8 *z = findCode("\x83\xE2\x4B\x83\xC2\x32\x03\xD0\x89\x51\x08", "xxxxxxxxxxx");
    u8 *a = findCode("\x8A\x5A\x0E\x84\xDB\x0F\x84\x00\x00\x00\x00\x8B\x55\x0C", "xxxxxxx????xxx");
    u8 *h = findCode("\x8B\x56\x04\x8B\x3E\xC1\xFA\x10\x0F\xBF\xD2\xC1\xFF\x10\x8B\xC2\x83\xC2\x19\x0F\xBF\xFF\xC1\xF8\x02\x03\xF8\x89\x39\x8B\x7E\x08\xF7\xDF\xC1\xFF\x10", "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
    logf("unit detail %d: %p %p %p %p %p %p", n, d, b, v, z, a, h);
    if (!d || !b || !v || !z || !a || !h) return;
    g_cave = (u8 *)VirtualAlloc(0, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (!g_cave) return;
    u8 sh = 16 - k, je[2] = { 0x90, 0xE9 };
    poke(b + 2, &sh, 1); poke(b + 5, &sh, 1); poke(b + 17, &sh, 1);
    poke(v + 7, &sh, 1); poke(v + 10, &sh, 1); poke(v + 24, &sh, 1);
    poke(a + 5, je, 2);                                                 // the old 2x anti-aliasing is not needed (and its buffer is too small)
    u8 zc[] = { 0x83, 0xE2, 0x4B, 0x83, 0xC2, 0x32, 0xC1, 0xF8, (u8)k, 0x03, 0xD0, 0x89, 0x51, 0x08 }; jumpToCave(z, 11, zc, sizeof zc);
    u8 hc[] = { 0x8B, 0xC2, 0xC1, 0xFA, (u8)k, 0x83, 0xC2, 0x19 }; jumpToCave(h + 14, 5, hc, sizeof hc);
    poke(h + 7, &sh, 1); poke(h + 13, &sh, 1); poke(h + 36, &sh, 1);
    u8 *t = g_cave + g_caveN; memcpy(t, d, 9); t[9] = 0xE9; int r = (int)(d + 9 - (t + 14)); memcpy(t + 10, &r, 4); g_caveN += 16; oDrawSprite = (DrawSprite)t; hookJump(d, (void *)hDrawSprite);
    g_unitN = n; g_unitK = k; for (int i = 0; i < 128 << k; i++) g_lava[i] = (short)lroundf(sinf(i * 3.14159265f / (64 << k)) * 1024);
    u8 *l = findCode("\x55\x8B\xEC\x8B\x55\x08\x57\x85\xD2\x74\0\x8B\x42\x10\x33\xFF\x66\x39\x7A\x02", "xxxxxxxxxx?xxxxxxxxx"); if (l) hookJump(l, (void *)hLava);
    u8 *q = findCode("\x55\x8B\xEC\x81\xEC\x20\x04\x00\x00\x53\x56\x57\x8B\x7D\x08\x33\xC0\x33\xD2\x8B\x4F\x10", "xxxxxxxxxxxxxxxxxxxxxx");
    if (q) { t = g_cave + g_caveN; memcpy(t, q, 9); t[9] = 0xE9; r = (int)(q + 9 - (t + 14)); memcpy(t + 10, &r, 4); g_caveN += 16; oPackPic = (int(__fastcall *)(void *, int, u8 *))t; hookJump(q, (void *)hPackPic); }
    bool e = moveEdgeTable(); logf("  lava %p, packing %p, table of rows moved %d", l, q, e); if (cfg.fastRows) installRows(); if (!cfg.smallMem) installUnitMemory();
}
// ---------------------------------------------------------------- the pointer and the window
static u8 g_keys[256];
static BOOL (WINAPI *oGetCursorPos)(POINT *) = GetCursorPos;
static WNDPROC g_oldProc;
static void screenRect(RECT &r) { POINT p = { 0, 0 }; ClientToScreen(g_hwnd, &p); r.left = p.x; r.top = p.y; r.right = p.x + g_winW; r.bottom = p.y + g_winH; }
static POINT winToOut(POINT p) { if (g_winW != g_outW) p.x = p.x >= g_winW - 1 ? g_outW - 1 : MulDiv(p.x, g_outW, g_winW); if (g_winH != g_outH) p.y = p.y >= g_winH - 1 ? g_outH - 1 : MulDiv(p.y, g_outH, g_winH); return p; }
static POINT outToWin(POINT p) { if (g_winW != g_outW) p.x = MulDiv(p.x, g_winW, g_outW); if (g_winH != g_outH) p.y = MulDiv(p.y, g_winH, g_outH); return p; }
static BOOL WINAPI hGetCursorPos(POINT *p) {
    if (!g_hwnd) return oGetCursorPos(p);
    if (!cfg.test) { POINT q; if (!oGetCursorPos(&q)) return FALSE; ScreenToClient(g_hwnd, &q); g_phys = winToOut(q); }
    g_logi = toGame(g_phys); *p = g_logi; return TRUE;
}
static BOOL WINAPI hSetCursorPos(int x, int y) {
    if (!g_hwnd) return cfg.test ? TRUE : SetCursorPos(x, y);
    POINT p = { x, y }; p = toScreen(p); g_phys = p; if (cfg.test) return TRUE; p = outToWin(p); ClientToScreen(g_hwnd, &p); return SetCursorPos(p.x, p.y);
}
static BOOL WINAPI hClipCursor(const RECT *r) { if (cfg.test) return TRUE; if (!r || !g_hwnd) return ClipCursor(r); RECT s; screenRect(s); return ClipCursor(&s); }
static BOOL WINAPI hGetWindowRect(HWND h, RECT *r) { if (h != g_hwnd || !g_hwnd) return GetWindowRect(h, r); r->left = r->top = 0; r->right = g_w; r->bottom = g_h; return TRUE; }
static BOOL WINAPI hGetClientRect(HWND h, RECT *r) { if (h != g_hwnd || !g_hwnd) return GetClientRect(h, r); r->left = r->top = 0; r->right = g_w; r->bottom = g_h; return TRUE; }
static BOOL WINAPI hSetWindowPos(HWND h, HWND a, int x, int y, int w, int t, UINT f) { if (h == g_hwnd && g_hwnd) f |= SWP_NOMOVE | SWP_NOSIZE; return SetWindowPos(h, a, x, y, w, t, f); }
static LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST && m != WM_MOUSEWHEEL) { POINT p = { (short)LOWORD(l), (short)HIWORD(l) }; p = toGame(winToOut(p)); l = MAKELPARAM(p.x, p.y); }
    if (m == WM_ERASEBKGND) return 1;
    return CallWindowProcA(g_oldProc, h, m, w, l);
}
static void takeWindow(HWND h) {
    static HWND taken; if (taken == h) return; taken = h;
    if (cfg.real) {
        HMONITOR m = MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY); MONITORINFO i = { sizeof i }; GetMonitorInfoA(m, &i); int x = i.rcMonitor.left, y = i.rcMonitor.top, mw = i.rcMonitor.right - x, mh = i.rcMonitor.bottom - y;
        if (g_outW > mw || g_outH > mh) { float k = fminf((float)mw / g_outW, (float)mh / g_outH); g_winW = (int)lroundf(g_outW * k); g_winH = (int)lroundf(g_outH * k); }
        x += (mw - g_winW) / 2; y += (mh - g_winH) / 2;
        SetWindowLongA(h, GWL_STYLE, WS_POPUP | WS_VISIBLE); SetWindowLongA(h, GWL_EXSTYLE, GetWindowLongA(h, GWL_EXSTYLE) & ~(WS_EX_CLIENTEDGE | WS_EX_WINDOWEDGE | WS_EX_DLGMODALFRAME));
        SetWindowPos(h, 0, x, y, g_winW, g_winH, SWP_NOZORDER | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }
    RECT r; GetWindowRect(h, &r); logf("window %ld,%ld %ldx%ld", r.left, r.top, r.right - r.left, r.bottom - r.top);
    g_oldProc = (WNDPROC)SetWindowLongA(h, GWL_WNDPROC, (LONG)(uintptr_t)wndProc);
}
static void installInputHooks() {
    HMODULE e = GetModuleHandleA(0);
    hookImport(e, "USER32.dll", "GetCursorPos", (void *)hGetCursorPos, 0); hookImport(e, "USER32.dll", "SetCursorPos", (void *)hSetCursorPos, 0);
    hookImport(e, "USER32.dll", "ClipCursor", (void *)hClipCursor, 0); hookImport(e, "USER32.dll", "GetWindowRect", (void *)hGetWindowRect, 0);
    hookImport(e, "USER32.dll", "GetClientRect", (void *)hGetClientRect, 0); hookImport(e, "USER32.dll", "SetWindowPos", (void *)hSetWindowPos, 0);
}
static HWND WINAPI tGetForegroundWindow() { return g_hwnd; }
static HWND WINAPI tGetActiveWindow() { return g_hwnd; }
static SHORT WINAPI tKeyState(int k) { return g_keys[k & 255] ? (SHORT)0x8000 : 0; }
static int WINAPI tQuickPlay(void *, int) { return 1; }
static void WINAPI tStartStream(void *) {}
static int WINAPI tBinkSound(void *, void *) { return 0; }
static void WINAPI tPauseStream(void *, int) {}
static void WINAPI tQuickVolume(void *, int, int) {}
static void WINAPI tStreamVolume(void *, int) {}
static UINT WINAPI tWaveVolume(void *, DWORD) { return 0; }
static DWORD g_t0, g_v0; static float g_speed = 1; static DWORD (WINAPI *oTime)() = timeGetTime;
static DWORD WINAPI tTime() { DWORD t = oTime(); if (g_speed == 1 && !g_t0) return t; return g_v0 + (DWORD)((t - g_t0) * (double)g_speed); }
static DWORD g_k0, g_kv; static LONGLONG g_q0, g_qv;
static DWORD WINAPI tTick() { DWORD t = GetTickCount(); return g_t0 ? g_kv + (DWORD)((t - g_k0) * (double)g_speed) : t; }
static BOOL WINAPI tQpc(LARGE_INTEGER *q) { LARGE_INTEGER t; QueryPerformanceCounter(&t); q->QuadPart = g_t0 ? g_qv + (LONGLONG)((t.QuadPart - g_q0) * (double)g_speed) : t.QuadPart; return TRUE; }
// Test: where does the time go? Looks at the main thread every millisecond.
static HANDLE g_profT; static DWORD WINAPI profThread(void *n) {
    static u32 at[4096], cnt[4096]; int k = 0, all = 0; memset(cnt, 0, sizeof cnt); timeBeginPeriod(1);
    for (int i = 0; i < (int)(intptr_t)n; i++) {
        Sleep(1); CONTEXT c; c.ContextFlags = CONTEXT_CONTROL; if (SuspendThread(g_profT) == (DWORD)-1) break; bool ok = GetThreadContext(g_profT, &c); ResumeThread(g_profT); if (!ok) continue;
        u32 a = c.Eip & ~31u; all++; int j = 0; while (j < k && at[j] != a) j++; if (j == k) { if (k == 4096) continue; at[k++] = a; } cnt[j]++;
    }
    timeEndPeriod(1); for (int t = 0; t < 40; t++) { int b = 0; for (int j = 1; j < k; j++) if (cnt[j] > cnt[b]) b = j; if (cnt[b] * 200 < (u32)all) break; char m[MAX_PATH] = ""; HMODULE h = 0; GetModuleHandleExA(6, (const char *)(uintptr_t)at[b], &h); if (h) GetModuleFileNameA(h, m, sizeof m); const char *z = strrchr(m, '\\'); logf("prof %4.1f%% %08x %s+%x", cnt[b] * 100. / all, at[b], z ? z + 1 : m, at[b] - (u32)(uintptr_t)h); cnt[b] = 0; }
    CloseHandle(g_profT); return 0;
}
static void profile(int ms) { DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_profT, 0, FALSE, DUPLICATE_SAME_ACCESS); CloseHandle(CreateThread(0, 0, profThread, (void *)(intptr_t)ms, 0, 0)); }
static void setSpeed(float k) { LARGE_INTEGER q, r; tQpc(&q); QueryPerformanceCounter(&r); DWORD a = tTick(), v = tTime(); g_k0 = GetTickCount(); g_kv = a; g_q0 = r.QuadPart; g_qv = q.QuadPart; g_t0 = oTime(); g_v0 = v; g_speed = k; }
static void installTestHooks() {
    HMODULE e = GetModuleHandleA(0);
    hookImport(e, "USER32.dll", "GetForegroundWindow", (void *)tGetForegroundWindow, 0); hookImport(e, "USER32.dll", "GetActiveWindow", (void *)tGetActiveWindow, 0); hookImport(e, "USER32.dll", "GetFocus", (void *)tGetActiveWindow, 0);
    hookImport(e, "USER32.dll", "GetAsyncKeyState", (void *)tKeyState, 0); hookImport(e, "USER32.dll", "GetKeyState", (void *)tKeyState, 0);
    hookImport(e, "mss32.dll", "_AIL_quick_play@8", (void *)tQuickPlay, 0); hookImport(e, "mss32.dll", "_AIL_start_stream@4", (void *)tStartStream, 0);
    hookImport(e, "binkw32.dll", "_BinkSetSoundSystem@8", (void *)tBinkSound, 0);
    bool q = hookImport(e, "mss32.dll", "_AIL_pause_stream@8", (void *)tPauseStream, 0); q &= hookImport(e, "mss32.dll", "_AIL_quick_set_volume@12", (void *)tQuickVolume, 0);
    q &= hookImport(e, "mss32.dll", "_AIL_set_stream_volume@8", (void *)tStreamVolume, 0); q &= hookImport(e, "WINMM.dll", "waveOutSetVolume", (void *)tWaveVolume, 0); logf("sound off: %d", q); hookImport(e, "WINMM.dll", "timeGetTime", (void *)tTime, 0); hookImport(e, "KERNEL32.dll", "GetTickCount", (void *)tTick, 0); hookImport(e, "KERNEL32.dll", "QueryPerformanceCounter", (void *)tQpc, 0);
}

// ---------------------------------------------------------------- test script: "<frame> <command> [args]" per line
struct Cmd { u32 frame; char op[16]; char arg[200]; };
static Cmd g_cmds[1024]; static int g_nCmds, g_cmdAt;
static void loadScript(const char *p) {
    FILE *f = fopen(p, "r"); if (!f) return; char l[300]; u32 last = 0;
    while (g_nCmds < 1024 && fgets(l, sizeof l, f)) {
        Cmd c = {}; char fr[32]; if (l[0] == '#' || sscanf(l, "%31s %15s %199[^\n]", fr, c.op, c.arg) < 2) continue;
        c.frame = fr[0] == '+' ? last + atoi(fr + 1) : atoi(fr); last = c.frame; g_cmds[g_nCmds++] = c;
    }
    fclose(f);
}
static void runScript() {
    while (g_cmdAt < g_nCmds && g_cmds[g_cmdAt].frame <= g_frame) {
        Cmd &c = g_cmds[g_cmdAt++]; int x = 0, y = 0; sscanf(c.arg, "%d %d", &x, &y); auto at = [] { POINT p = outToWin(g_phys); return MAKELPARAM(p.x, p.y); }; LPARAM lp = at();
        logf("script %u: %s %s", g_frame, c.op, c.arg);
        if (!strcmp(c.op, "move")) { g_phys.x = x; g_phys.y = y; PostMessageA(g_hwnd, WM_MOUSEMOVE, g_keys[VK_LBUTTON] ? MK_LBUTTON : 0, at()); }
        else if (!strcmp(c.op, "gmove")) { POINT p = { x, y }; g_phys = toScreen(p); PostMessageA(g_hwnd, WM_MOUSEMOVE, g_keys[VK_LBUTTON] ? MK_LBUTTON : 0, at()); logf("  -> %ld,%ld", g_phys.x, g_phys.y); }
        else if (!strcmp(c.op, "vmove")) {            // thousandths of the battle view
            g_phys.x = (LONG)(outVW() * x / 1000); g_phys.y = (LONG)(outVH() * y / 1000); PostMessageA(g_hwnd, WM_MOUSEMOVE, g_keys[VK_LBUTTON] ? MK_LBUTTON : 0, at()); }
        else if (!strcmp(c.op, "activate")) PostMessageA(g_hwnd, WM_ACTIVATE, 1, 0);
        else if (!strcmp(c.op, "ldown")) { g_keys[VK_LBUTTON] = 1; PostMessageA(g_hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lp); }
        else if (!strcmp(c.op, "lup")) { g_keys[VK_LBUTTON] = 0; PostMessageA(g_hwnd, WM_LBUTTONUP, 0, lp); }
        else if (!strcmp(c.op, "rdown")) { g_keys[VK_RBUTTON] = 1; PostMessageA(g_hwnd, WM_RBUTTONDOWN, MK_RBUTTON, lp); }
        else if (!strcmp(c.op, "rup")) { g_keys[VK_RBUTTON] = 0; PostMessageA(g_hwnd, WM_RBUTTONUP, 0, lp); }
        else if (!strcmp(c.op, "kdown")) { g_keys[x & 255] = 1; PostMessageA(g_hwnd, WM_KEYDOWN, x, 1 | MapVirtualKeyA(x, 0) << 16); }
        else if (!strcmp(c.op, "kup")) { g_keys[x & 255] = 0; PostMessageA(g_hwnd, WM_KEYUP, x, 0xC0000001 | MapVirtualKeyA(x, 0) << 16); }
        else if (!strcmp(c.op, "char")) PostMessageA(g_hwnd, WM_CHAR, x, 1);
        else if (!strcmp(c.op, "shot")) { char p[MAX_PATH]; snprintf(p, sizeof p, "%s%s.bmp", g_out, c.arg); shot(p); }
        else if (!strcmp(c.op, "lost")) g_lost = true;
        else if (!strcmp(c.op, "away")) { PostMessageA(g_hwnd, WM_ACTIVATEAPP, 0, 0); PostMessageA(g_hwnd, WM_ACTIVATE, 0, 0); PostMessageA(g_hwnd, WM_KILLFOCUS, 0, 0); }
        else if (!strcmp(c.op, "speed")) setSpeed((float)atof(c.arg));
        else if (!strcmp(c.op, "log")) g_logFrame = 2;
        else if (!strcmp(c.op, "dump")) g_dumpTex = x;
        else if (!strcmp(c.op, "anim")) g_animLog = x;
        else if (!strcmp(c.op, "load")) g_load = x;
        else if (!strcmp(c.op, "crowd")) g_crowd = x;
        else if (!strcmp(c.op, "prof")) profile(x);
        else if (!strcmp(c.op, "smooth")) cfg.smoothUnits = x != 0;
        else if (!strcmp(c.op, "mark")) { static u64 t; static u32 f; static double m; u64 q = tick(); if (x) logf("mark %d: %.2f ms a frame, %d poses, world %.2f ms, lava %.2f ms %.0f Kpix, %.1f pictures of units", x, (q - t) * g_msPerTick / (g_frame - f), g_lvls, (g_worldMs - m) / (g_frame - f), g_pLava / (g_frame - f), g_pPix / 1000. / (g_frame - f), (double)g_pUnits / (g_frame - f)); g_pLava = 0; g_pPix = 0; g_pUnits = 0; t = q; f = g_frame; m = g_worldMs; }
        else if (!strcmp(c.op, "effects")) { static int n; if (!n) n = g_nFx; g_nFx = x ? n : 0; for (int i = 0; i < g_nTex; i++) { g_tex[i]->pack = -2; g_tex[i]->dirty = true; } }
        else if (!strcmp(c.op, "quit")) { logf("quit"); if (g_log) fclose(g_log); TerminateProcess(GetCurrentProcess(), 0); }
    }
}

// ---------------------------------------------------------------- Glide API
#define LOGCALL(...) do { if (cfg.log > 1) logf(__VA_ARGS__); } while (0)
API const char *grGetString(u32 n) {
    logf("grGetString %x", n);
    switch (n) { case 0xa0: return " "; case 0xa1: return "Voodoo3 (tm)"; case 0xa2: return "Glide"; case 0xa3: return "TAK Remaster"; case 0xa4: return "3.10"; }
    return "";
}
API u32 grGet(u32 p, u32 len, int *v) {
    int r = 0, n = 4;
    switch (p) {
        case 0x01: r = 16; break; case 0x02: if (len >= 16) { v[0] = 5; v[1] = 6; v[2] = 5; v[3] = 0; n = 16; r = 5; } break;
        case 0x03: r = 0xffff; break; case 0x04: r = 64; break; case 0x05: r = 256; break; case 0x06: r = 4096; break; case 0x07: r = 4096; break;
        case 0x08: r = 0; break; case 0x09: r = 1; break; case 0x0a: r = 1024; break; case 0x0b: r = 3; break; case 0x0c: r = 32 << 20; break; case 0x0d: r = 256 << 20; break; case 0x0e: r = 0; break;
        case 0x0f: r = 1; break; case 0x10: r = 0; break; case 0x11: r = 1; break; case 0x12: r = 0; break; case 0x13: r = 1; break; case 0x14: r = 0; break; case 0x15: case 0x16: r = 2; break;
        case 0x24: r = 16; break; case 0x27: case 0x28: if (len >= 8) { v[0] = 0; v[1] = 65535; n = 8; } break; case 0x2a: r = 8; break;
        default: logf("grGet %x unknown", p); return 0;
    }
    if (n == 4) v[0] = r;
    logf("grGet %x = %d", p, v[0]); return n;
}
API int grReset(u32) { return 1; }
API void *grGetProcAddress(char *n) { logf("grGetProcAddress %s", n); return 0; }
API void grGlideInit() { logf("grGlideInit"); }
API void grGlideShutdown() { logf("grGlideShutdown"); }
API void grGlideGetState(void *p) { memcpy(p, &st, sizeof st); }
API void grGlideSetState(const void *p) { memcpy(&st, p, sizeof st); }
API void grSplash(float, float, float, float, u32) {}
API void grSstSelect(int) {}
API int grSelectContext(u32) { return 1; }

struct Res { int w, h; };
static Res resOf(int e) {
    static const Res t[] = { { 320, 200 }, { 320, 240 }, { 400, 256 }, { 512, 384 }, { 640, 200 }, { 640, 350 }, { 640, 400 }, { 640, 480 }, { 800, 600 }, { 960, 720 }, { 856, 480 }, { 512, 256 }, { 1024, 768 }, { 1280, 1024 }, { 1600, 1200 }, { 400, 300 } };
    if (e == 14 && cfg.logicalW) return { cfg.logicalW, cfg.logicalH };
    return e >= 0 && e < 16 ? t[e] : Res{ 640, 480 };
}
API int grQueryResolutions(const int *, int *out) {
    static const int m[] = { 7, 8, 12, 13, 14 }; int n = sizeof m / 4;
    if (out) for (int i = 0; i < n; i++) { out[i * 4] = m[i]; out[i * 4 + 1] = 0; out[i * 4 + 2] = 2; out[i * 4 + 3] = 1; }
    return n * 16;
}
API u32 grSstWinOpen(HWND h, int res, int, int cf, int org, int nc, int na) {
    Res r = resOf(res); if (res == 0xff) { RECT c; GetClientRect(h, &c); r = { (int)c.right, (int)c.bottom }; }
    g_w = r.w; g_h = r.h; g_outW = cfg.outW; g_outH = cfg.outH; if (!g_winW) { g_winW = g_outW; g_winH = g_outH; } g_ui = cfg.ui; g_ws = cfg.world * g_zoom;
    g_fit = fminf((float)g_outW / g_w, (float)g_outH / g_h); g_fitX = floorf((g_outW - g_w * g_fit) / 2); g_fitY = floorf((g_outH - g_h * g_fit) / 2); g_scaled = g_ui != 1 || g_ws != 1 || g_fit != 1; g_world[0] = g_world[1] = false;
    takeWindow(h); g_hwnd = h;
    logf("grSstWinOpen hwnd %p res %d -> %dx%d, output %dx%d, colour %d origin %d buffers %d/%d", h, res, g_w, g_h, g_outW, g_outH, cf, org, nc, na);
    if (!initD3D()) return 0;
    static bool packs; if (!packs) { packs = true; openPacks(); }
    makeTargets(); if (cfg.real) makeSwap(h);
    st.clip[0] = st.clip[1] = 0; st.clip[2] = g_w; st.clip[3] = g_h; st.maskRGB = 1; st.maskA = 1; st.srcRGB = st.srcA = 4; st.atFunc = 7; st.depthFunc = 1; st.constColor = ~0u;
    return 1;
}
API int grSstWinClose(u32) { logf("grSstWinClose"); flush(); while (g_nTex) freeTex(0); return 1; }
API void grSstOrigin(int o) { logf("grSstOrigin %d", o); }
API void grCoordinateSpace(int m) { logf("grCoordinateSpace %d", m); }
API void grViewport(int x, int y, int w, int h) { logf("grViewport %d %d %d %d", x, y, w, h); }
API void grDepthRange(float, float) {}
API void grVertexLayout(u32 p, int off, int mode) { if (p < 0x60) { g_layoutParam[p] = off; g_layoutMode[p] = mode; } logf("grVertexLayout %x %d %d", p, off, mode); }
API void grEnable(u32 m) { logf("grEnable %x", m); }
API void grDisable(u32 m) { logf("grDisable %x", m); }
API void grDisableAllEffects() {}

API void grBufferClear(u32 c, u32 a, u32 z) {
    flush(); if (g_logFrame) logf("clear %08x %u %u", c, a, z); if (!rtv) return;
    float f[4] = { (c >> 16 & 255) / 255.f, (c >> 8 & 255) / 255.f, (c & 255) / 255.f, (a & 255) / 255.f };
    if (st.maskRGB) ctx->ClearRenderTargetView(rtv, f);
    if (st.depthMask) ctx->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, (z & 0xffff) / 65535.f, 0);
}
static void frameStats() {
    if (!g_msPerTick) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); g_msPerTick = 1000. / f.QuadPart; }
    if (!cfg.log) return; static u64 last; static u32 n;
    u64 t = tick(); double ms = last ? (t - last) * g_msPerTick : 0; last = t; g_ms[P_FRAME] = ms;
    MEMORYSTATUSEX ms2 = { sizeof ms2 }; auto rep = [&](const char *what, const double *v, double k, u32 dr) {
        GlobalMemoryStatusEx(&ms2); size_t raw = 0; for (int i = 0; i < g_nTex; i++) raw += g_tex[i]->rawCap;
        logf("%s frame %u: %.1f ms (draw %.1f, upload %.1f, convert %.1f, pack %.1f, present %.1f), %u draws, %u uploads %.1f MB, %d textures %u MB, packed %u/%u %u MB, free address space %u MB",
            what, g_frame, v[0] * k, v[P_DRAW] * k, v[P_UPLOAD] * k, v[P_CONVERT] * k, v[P_PACK] * k, v[P_PRESENT] * k, dr, g_ups, g_upBytes / 1048576., g_nTex, (u32)(raw >> 20), g_hdHit, g_hdHit + g_hdMiss, (u32)(g_hdBytes >> 20), (u32)(ms2.ullAvailVirtual >> 20)); };
    if (ms > 100 && g_slow++ < 200) rep("SLOW", g_ms, 1, g_draws);
    if (ms > g_worst) g_worst = ms;
    for (int i = 0; i < P_N; i++) { g_sum[i] += g_ms[i]; g_ms[i] = 0; } g_sumDraws += g_draws; g_draws = 0;
    if (++n == 300) { rep("AVG", g_sum, 1. / n, g_sumDraws / n); logf("  worst %.1f ms, %.1f fps", g_worst, 1000. * n / g_sum[P_FRAME]); n = 0; g_worst = 0; g_sumDraws = 0; g_ups = 0; g_upBytes = 0; memset(g_sum, 0, sizeof g_sum); }
}
API void grBufferSwap(u32 iv) { rbDrop();
    flush(); if (g_logFrame) { logf("swap %u frame %u textures %d", iv, g_frame, g_nTex); g_logFrame--; }
    bool battle = inGame(); if (battle) fitView(); g_world[1] = g_world[0]; g_world[0] = false; g_tab[1] = g_tab[0]; g_tab[0] = false; memcpy(g_dlg[1], g_dlg[0], sizeof g_dlg[0]); g_dlg[0][0] = g_dlg[0][1] = 1e9f; g_dlg[0][2] = g_dlg[0][3] = -1e9f; memcpy(g_bld[1], g_bld[0], sizeof g_bld[0]); memcpy(g_bld[0], g_dlg[0], sizeof g_bld[0]); memcpy(g_let[1], g_let[0], sizeof g_let[0]); memcpy(g_let[0], g_dlg[0], sizeof g_let[0]); g_box = false; g_dlgSeen = false;
    { Timer tm(P_PRESENT); present(); } g_frame++; frameStats(); if (g_lost) recover();
    if (battle && !inGame() && rtv) { float z[4] = {}; ctx->ClearRenderTargetView(rtv, z); }      // back to the menu: clean the black bars
    if (cfg.test) runScript();
}
API void grRenderBuffer(int b) { logf("grRenderBuffer %d", b); }
API void grFinish() { flush(); }
API void grFlush() { flush(); }

API void grDrawPoint(const void *p) { const void *a[1] = { p }; prim(0, 1, a, 0, 0); }
API void grDrawLine(const void *p, const void *q) { const void *a[2] = { p, q }; prim(2, 2, a, 0, 0); }
API void grDrawTriangle(const void *p, const void *q, const void *r) { const void *a[3] = { p, q, r }; prim(6, 3, a, 0, 0); }
API void grAADrawTriangle(const void *p, const void *q, const void *r, int, int, int) { const void *a[3] = { p, q, r }; prim(6, 3, a, 0, 0); }
API void grDrawVertexArray(u32 m, u32 n, void **pp) { prim(m, n, pp, 0, 0); }
API void grDrawVertexArrayContiguous(u32 m, u32 n, void *p, u32 stride) { prim(m, n, 0, (u8 *)p, stride); }

API void grAlphaBlendFunction(int a, int b, int c, int d) { st.srcRGB = a; st.dstRGB = b; st.srcA = c; st.dstA = d; }
API void grAlphaCombine(int f, int fac, int l, int o, int i) { st.acFunc = f; st.acFactor = fac; st.acLocal = l; st.acOther = o; st.acInvert = i; }
API void grAlphaControlsITRGBLighting(int) {}
API void grAlphaTestFunction(int f) { st.atFunc = f; }
API void grAlphaTestReferenceValue(u32 v) { st.atRef = v & 255; }
API void grChromakeyMode(int m) { st.ckMode = m; }
API void grChromakeyValue(u32 v) { st.ckValue = v; }
API void grClipWindow(u32 a, u32 b, u32 c, u32 d) { st.clip[0] = a; st.clip[1] = b; st.clip[2] = c; st.clip[3] = d; }
API void grColorCombine(int f, int fac, int l, int o, int i) { st.ccFunc = f; st.ccFactor = fac; st.ccLocal = l; st.ccOther = o; st.ccInvert = i; }
API void grColorMask(int r, int a) { st.maskRGB = r != 0; st.maskA = a != 0; }
API void grCullMode(int) {}
API void grConstantColorValue(u32 v) { st.constColor = v; }
API void grDepthBiasLevel(int v) { st.depthBias = v; }
API void grDepthBufferFunction(int f) { st.depthFunc = f; }
API void grDepthBufferMode(int m) { st.depthMode = m; if (g_logFrame) logf("depthmode %d", m); }
API void grDepthMask(int m) { st.depthMask = m != 0; }
API void grDitherMode(int) {}
API void grFogColorValue(u32) {}
API void grFogMode(int m) { logf("grFogMode %d", m); }
API void grFogTable(const u8 *) {}
API void grLoadGammaTable(u32 n, u32 *, u32 *, u32 *) { logf("grLoadGammaTable %u", n); }
API int grCheckForRoom(int) { return 1; }

API u32 grTexCalcMemRequired(int s, int l, int a, int f) { TexInfo i = { s, l, a, f, 0 }; return texBytes(&i); }
API u32 grTexTextureMemRequired(u32, TexInfo *i) { return texBytes(i); }
API u32 grTexMinAddress(int) { return 0; }
API u32 grTexMaxAddress(int) { return 256u << 20; }
API void grTexNCCTable(int) {}
API void grTexSource(int, u32 addr, u32, TexInfo *) { st.texAddr = addr; }
API void grTexClampMode(int, int s, int t) { st.clampS = s; st.clampT = t; }
API void grTexCombine(int, int a, int b, int c, int d, int e, int f) { st.tcFunc = a; st.tcFactor = b; st.taFunc = c; st.taFactor = d; st.tcInvert = e; st.taInvert = f; }
API void grTexDetailControl(int, int, u8, float) {}
API void grTexFilterMode(int, int mn, int mg) { st.minFilter = mn; st.magFilter = mg; }
API void grTexLodBiasValue(int, float) {}
API void grTexMipMapMode(int, int, int) {}
API void grTexMultibase(int, int) {}
API void grTexMultibaseAddress(int, int, u32, u32, TexInfo *) {}
// The figures of the main menu move in small Bink movies. The game puts a frame on the screen in pieces of 128 x 128 points: say which
// piece of which frame a new texture is, the pack has it four times larger (tools/movie_pack.py).
struct Bink { u32 w, h, w2, h2, n, frame; };      // (the frame shown, counted from 1)
static struct { Bink *b; char name[32]; } g_movies[16]; static struct { Bink *b; const u8 *px; int pitch, w, h, frame, next; u32 at; char name[32]; } g_mv;
static Bink *(WINAPI *oBinkOpen)(const char *, u32); static int (WINAPI *oBinkCopy)(Bink *, void *, int, u32, u32, u32, u32); static void (WINAPI *oBinkClose)(Bink *);
static Bink *WINAPI hBinkOpen(const char *f, u32 flags) {
    Bink *b = oBinkOpen(f, flags); if (!b || (uintptr_t)f < 65536) return b; const char *n = f; for (const char *c = f; *c; c++) if (*c == '\\' || *c == '/') n = c + 1;
    int k = 0; while (k < 15 && g_movies[k].b && g_movies[k].b != b) k++; g_movies[k].b = b; char *o = g_movies[k].name; int i = 0; for (; n[i] && n[i] != '.' && i < 31; i++) o[i] = (char)tolower(n[i]); o[i] = 0;
    if (cfg.log) logf("movie %s %ux%u, %u frames", o, b->w, b->h, b->n); return b;
}
static void WINAPI hBinkClose(Bink *b) { for (auto &m : g_movies) if (m.b == b) m.b = 0; if (g_mv.b == b) g_mv.b = 0; oBinkClose(b); }
static int WINAPI hBinkCopy(Bink *b, void *to, int pitch, u32 rows, u32 x, u32 y, u32 flags) {
    int r = oBinkCopy(b, to, pitch, rows, x, y, flags); g_mv.b = 0; if (!b || x || y) return r;
    for (auto &m : g_movies) if (m.b == b) { strcpy(g_mv.name, m.name); g_mv.b = b; g_mv.px = (const u8 *)to; g_mv.pitch = pitch; g_mv.w = b->w; g_mv.h = b->h; g_mv.frame = b->frame; g_mv.next = 0; g_mv.at = g_frame; if (g_logFrame || cfg.log > 1) logf("movie %s frame %d, %u %u %u %u %u %u %u %u flags %x", m.name, g_mv.frame, ((u32 *)b)[0], ((u32 *)b)[1], ((u32 *)b)[2], ((u32 *)b)[3], ((u32 *)b)[4], ((u32 *)b)[5], ((u32 *)b)[6], ((u32 *)b)[7], flags); break; }
    return r;
}
static void installMovies() {
    HMODULE e = GetModuleHandleA(0); bool k = hookImport(e, "binkw32.dll", "_BinkOpen@8", (void *)hBinkOpen, (void **)&oBinkOpen) && hookImport(e, "binkw32.dll", "_BinkClose@4", (void *)hBinkClose, (void **)&oBinkClose) && hookImport(e, "binkw32.dll", "_BinkCopyToBuffer@28", (void *)hBinkCopy, (void **)&oBinkCopy);
    logf("menu movies: %d", k);
}
static u64 movieKey(const Tex *t) {
    if (!g_mv.b || g_mv.at != g_frame || t->fmt != 10 || t->w != 128 || t->h != 128) return 0; int nx = (g_mv.w + 127) / 128, ny = (g_mv.h + 127) / 128, all = nx * ny;      // column by column, as the game does it
    for (int q = 0; q < all; q++) {
        int k = (g_mv.next + q) % all, x = k / ny * 128, y = k % ny * 128, w = g_mv.w - x < 128 ? g_mv.w - x : 128, h = g_mv.h - y < 128 ? g_mv.h - y : 128; bool same = true;
        for (int j = 0; j < h && same; j++) same = !memcmp(t->raw + j * 256, g_mv.px + (size_t)(y + j) * g_mv.pitch + x * 2, w * 2);
        if (!same) continue; g_mv.next = k + 1; char b[64]; int n = snprintf(b, sizeof b, "%s/%d/%d", g_mv.name, g_mv.frame, k); return hash64(b, n, 99);
    }
    return 0;
}
API void grTexDownloadMipMap(int tmu, u32 addr, u32, TexInfo *i) {
    if (tmu) return;
    int w, h; lodDims(i->largeLod, i->aspect, w, h); u32 size = texBytes(i); size_t n = (size_t)w * h * bpp(i->format);
    Timer tm(P_UPLOAD); g_ups++; g_upBytes += n;
    if (g_batchN) flush();
    Tex *t = findTex(addr); if (t) t->pack = -2;
    int k = texAt(addr); while (k > 0 && g_tex[k - 1]->addr + g_tex[k - 1]->size > addr) k--;      // (textures never overlap each other)
    while (k < g_nTex && g_tex[k]->addr < addr + size) if (g_tex[k] == t) k++; else freeTex(k);
    if (!t) { if (g_nTex >= 16383) freeTex(0); t = new Tex; t->addr = addr; addTex(t); }
    if (t->rawCap < n) { giveRaw(t->raw, t->rawCap); t->raw = takeRaw(n, t->rawCap); }
    memcpy(t->raw, i->data, n); t->rawN = n; t->addr = addr; t->size = size; t->w = w; t->h = h; t->fmt = i->format; t->summed = false; t->dirty = true; t->unit = false; t->movie = movieKey(t); t->uploads++;
    if (g_logFrame || cfg.log > 1) logf("upload @%08x %dx%d f%d %016llx n%u", addr, w, h, i->format, (unsigned long long)t->hash(), t->uploads);
}
API void grTexDownloadMipMapLevel(int, u32, int, int, int, int, u32, void *) { logf("grTexDownloadMipMapLevel!"); }
API int grTexDownloadMipMapLevelPartial(int, u32, int, int, int, int, u32, void *, int, int) { logf("grTexDownloadMipMapLevelPartial!"); return 0; }
API void grTexDownloadTable(int type, void *d) {
    if (type == 1 || type == 2) { u64 h = hash64(d, 1024); if (h != g_paletteHash) { flush(); memcpy(g_palette, d, 1024); g_paletteHash = h; } }
    if (g_logFrame) logf("palette %d %016llx", type, (unsigned long long)g_paletteHash);
}
API void grTexDownloadTablePartial(int type, void *d, int a, int b) { flush(); if (type == 1 || type == 2) { memcpy(g_palette + a, d, (b - a + 1) * 4); g_paletteHash = hash64(g_palette, 1024); } }

struct LfbInfo { int size; void *ptr; u32 stride; int mode; int origin; };
static u16 *g_lfb; static int g_lfbCap;
API void grLfbConstantAlpha(u32) {}
API void grLfbConstantDepth(u32) {}
API void grLfbWriteColorSwizzle(int, int) {}
API void grLfbWriteColorFormat(int) {}
API int grLfbWriteRegion(int buf, u32 dx, u32 dy, int fmt, u32 w, u32 h, int pipe, int stride, void *data);
static ID3D11Texture2D *rbT; static u32 *rbP; static int rbW, rbH, rbPitch; static u64 rbKey;
static void rbDrop() { if (rbT) { ctx->Unmap(rbT, 0); REL(rbT); rbP = 0; } }
static int readRegion(u32 x, u32 y, u32 w, u32 h, u32 dstStride, void *dst) {
    if (!dev || !rtTex) return 0; flush(); u64 key = (u64)g_frame << 32 | g_draws;       // the game reads the picture row by row: copy it from the card once
    if (!rbT || rbKey != key) { rbDrop(); rbP = readback(rbW, rbH, rbPitch, &rbT); rbKey = key; if (!rbP) return 0; }
    for (u32 j = 0; j < h; j++) {
        u16 *o = (u16 *)((u8 *)dst + j * dstStride); int sy = (int)((y + j + 0.5f) * g_fit + g_fitY); if (sy >= rbH) sy = rbH - 1;
        for (u32 i = 0; i < w; i++) { int sx = (int)((x + i + 0.5f) * g_fit + g_fitX); if (sx >= rbW) sx = rbW - 1; u32 c = rbP[sy * rbPitch + sx]; o[i] = (u16)((c & 0xf8) << 8 | (c >> 5 & 0x7e0) | (c >> 19 & 31)); }
    }
    return 1;
}
API int grLfbLock(int type, int buf, int mode, int org, int pipe, LfbInfo *i) {
    logf("grLfbLock type %d buf %d mode %d", type, buf, mode);
    int n = g_w * g_h; if (g_lfbCap < n) { free(g_lfb); g_lfb = (u16 *)malloc(n * 2); g_lfbCap = n; }
    readRegion(0, 0, g_w, g_h, g_w * 2, g_lfb); i->ptr = g_lfb; i->stride = g_w * 2; i->mode = 0; i->origin = 0; return 1;
}
API int grLfbUnlock(int type, int buf) { if (type & 1) grLfbWriteRegion(buf, 0, 0, 0, g_w, g_h, 0, g_w * 2, g_lfb); return 1; }
API int grLfbReadRegion(int, u32 x, u32 y, u32 w, u32 h, u32 stride, void *dst) { if (g_logFrame) logf("lfbread %u %u %u %u", x, y, w, h); return readRegion(x, y, w, h, stride, dst); }
API int grLfbWriteRegion(int buf, u32 dx, u32 dy, int fmt, u32 w, u32 h, int pipe, int stride, void *data) {
    if (g_logFrame || cfg.log > 1) logf("lfbwrite buf %d %u,%u %ux%u fmt %d pipe %d stride %d", buf, dx, dy, w, h, fmt, pipe, stride);
    flush(); if (!dev || !w || !h) return 1;
    size_t n = (size_t)w * h; if (g_convN < n) { free(g_conv); g_conv = (u32 *)malloc(n * 4); g_convN = n; }
    for (u32 y = 0; y < h; y++) {
        const u8 *r = (const u8 *)data + (ptrdiff_t)y * stride; u32 *o = g_conv + y * w;
        for (u32 x = 0; x < w; x++) {
            if (fmt == 0) o[x] = cvt(10, ((const u16 *)r)[x]); else if (fmt == 1) o[x] = cvt(11, ((const u16 *)r)[x]) | 0xff000000; else if (fmt == 2) o[x] = cvt(11, ((const u16 *)r)[x]);
            else if (fmt == 4) o[x] = rgba(r[x * 3 + 2], r[x * 3 + 1], r[x * 3], 255); else { u32 c = ((const u32 *)r)[x]; o[x] = (c & 0xff00ff00) | (c >> 16 & 255) | (c & 255) << 16; }
        }
    }
    ID3D11Texture2D *&t = lfbT; ID3D11ShaderResourceView *&v = lfbV; static u32 tw, th;
    if (!t || tw != w || th != h) {
        REL(v); REL(t); D3D11_TEXTURE2D_DESC d = {}; d.Width = w; d.Height = h; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(dev->CreateTexture2D(&d, 0, &t))) return 0; dev->CreateShaderResourceView(t, 0, &v); tw = w; th = h;
    }
    ctx->UpdateSubresource(t, 0, 0, g_conv, w * 4, 0);
    // Draw through the normal path with a fixed state and this texture.
    Tex tmp; State keep = st; st = State{}; st.ccFunc = 3; st.ccFactor = 8; st.ccOther = 1; st.acFunc = 3; st.acFactor = 8; st.acOther = 1; st.tcFunc = st.taFunc = 1; st.srcRGB = st.srcA = 4; st.atFunc = 7; st.maskRGB = st.maskA = 1;
    st.clip[2] = g_w; st.clip[3] = g_h; st.minFilter = st.magFilter = 1; st.clampS = st.clampT = 1; st.texAddr = 0xfffffff0;
    tmp.addr = 0xfffffff0; tmp.w = tmp.tw = w; tmp.h = tmp.th = h; tmp.t = t; tmp.v = v; tmp.dirty = false; tmp.pack = -1; addTex(&tmp);
    Vtx q[4] = {}; for (int i = 0; i < 4; i++) { q[i].q = 1; q[i].x = (float)dx + (i == 1 || i == 2 ? w : 0); q[i].y = (float)dy + (i >= 2 ? h : 0); q[i].s = i == 1 || i == 2 ? 1.f : 0.f; q[i].t = i >= 2 ? 1.f : 0.f; q[i].c[3] = 1; }
    for (auto &e : q) { e.b[2] = e.b[3] = 1; } place(q[0].x, q[0].y, q[2].x, q[2].y, false, false); g_cur = st; setClip(G_FIT);
    quad(q[0], q[1], q[2], q[3]); flush(); st = keep; g_nTex--;
    return 1;
}

// ---------------------------------------------------------------- entry
static LONG CALLBACK onCrash(EXCEPTION_POINTERS *e) {
    DWORD c = e->ExceptionRecord->ExceptionCode; static int n; if ((c != 0xC0000005 && c != 0xC0000094 && c != 0xC00000FD && c != 0xC000001D) || n++ > 4) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT *r = e->ContextRecord; char b[400]; int k = 0; HMODULE m = 0; char mn[MAX_PATH] = "?"; GetModuleHandleExA(6, (LPCSTR)(uintptr_t)r->Eip, &m); if (m) GetModuleFileNameA(m, mn, sizeof mn);
    u32 f = r->Ebp; for (int i = 0; i < 24 && f > r->Esp - 64 && f < r->Esp + 0x40000 && !(f & 3); i++) { k += snprintf(b + k, sizeof b - k, "%x>", ((u32 *)(uintptr_t)f)[1]); u32 g = *(u32 *)(uintptr_t)f; if (g <= f) break; f = g; }
    logf("CRASH %08lx at %08lx (%s+%lx) address %08lx  eax %lx ebx %lx ecx %lx edx %lx esi %lx edi %lx ebp %lx esp %lx frame %u stack %s", c, r->Eip, strrchr(mn, '\\') ? strrchr(mn, '\\') + 1 : mn, r->Eip - (u32)(uintptr_t)m, (DWORD)e->ExceptionRecord->ExceptionInformation[1], r->Eax, r->Ebx, r->Ecx, r->Edx, r->Esi, r->Edi, r->Ebp, r->Esp, g_frame, b);
    return EXCEPTION_CONTINUE_SEARCH;
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, void *) {
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(h);
    GetModuleFileNameA(h, g_dir, MAX_PATH); char *s = strrchr(g_dir, '\\'); if (s) s[1] = 0;
    char ini[MAX_PATH]; strcpy(g_out, g_dir); char od[MAX_PATH]; if (GetEnvironmentVariableA("TAKR_OUT", od, sizeof od)) snprintf(g_out, sizeof g_out, "%s\\", od);
    snprintf(ini, sizeof ini, "%stakremaster.ini", g_out);
    // The launcher's three doors. original: the library refuses to load, for the game it is the same as if it were not there.
    char mode[32]; GetPrivateProfileStringA("Mode", "Game", "remaster", mode, sizeof mode, ini); if (!_stricmp(mode, "original")) return FALSE;
    const bool classic = !_stricmp(mode, "classic");
    // The game loads the DLL once just to list renderers and frees it; the hooks below must survive that.
    HMODULE pin; GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCSTR)&DllMain, &pin);
    cfg.log = GetPrivateProfileIntA("Debug", "Log", 0, ini);
    char script[MAX_PATH] = {}; if (GetEnvironmentVariableA("TAKR_SCRIPT", script, sizeof script)) { cfg.test = 1; if (cfg.log < 1) cfg.log = 1; }
    if (cfg.log) { char p[MAX_PATH]; snprintf(p, sizeof p, "%stakremaster.log", g_out); g_log = fopen(p, "wb"); }
    logf("TAK Remaster glide3x loaded, test %d", cfg.test); if (cfg.log) AddVectoredExceptionHandler(1, onCrash);
    SetProcessDPIAware();
    auto num = [&](const char *sec, const char *key, float def) { char b[64]; GetPrivateProfileStringA(sec, key, "", b, sizeof b, ini); for (char *c = b; *c; c++) if (*c == ',') *c = '.'; float v = (float)atof(b); return v > 0 ? v : def; };
    float W = cfg.outW = (int)num("Display", "Width", (float)GetSystemMetrics(SM_CXSCREEN)), H = cfg.outH = (int)num("Display", "Height", (float)GetSystemMetrics(SM_CYSCREEN));
    cfg.vsync = GetPrivateProfileIntA("Display", "VSync", 1, ini);
    { char b[32]; GetPrivateProfileStringA("Display", "Api", "d3d11", b, sizeof b, ini); cfg.vulkan = !_stricmp(b, "vulkan"); }
    float u = num("Interface", "Scale", fmaxf(1, H / 720)); u = fmaxf(0.5f, fminf(u, fminf(H / 480, W / 640)));
    float w = num("World", "Scale", u); w = fminf(w, fminf((H - 48 * u) / 432, (W - 128 * u) / 512)); if (w < 0.5f) w = 0.5f;
    int vw = ((int)ceilf((W - 128 * u) / w - 0.01f) + 7) & ~7, vh = ((int)ceilf((H - 48 * u) / w - 0.01f) + 7) & ~7;
    cfg.ui = u; cfg.world = w; cfg.logicalW = vw + 128; cfg.logicalH = vh + 48;
    int ud = GetPrivateProfileIntA("World", "UnitDetail", 0, ini); cfg.smooth = GetPrivateProfileIntA("Textures", "Smooth", 1, ini); cfg.fog = GetPrivateProfileIntA("World", "SmoothFog", 1, ini) != 0; cfg.ring = GetPrivateProfileIntA("World", "SelectionRing", 1, ini) != 0; cfg.smoothUnits = GetPrivateProfileIntA("World", "SmoothMotion", 1, ini) != 0; cfg.fastRows = GetPrivateProfileIntA("World", "SlowRows", 0, ini) == 0; cfg.smallMem = GetPrivateProfileIntA("World", "SmallMemory", 0, ini) != 0; cfg.unitDetail = ud ? ud : (w <= 1.01f ? 1 : w <= 2.01f ? 2 : 4) * (cfg.smooth ? 2 : 1);
    cfg.cardUnits = GetPrivateProfileIntA("Debug", "CardUnits", 1, ini); cfg.hdTerrain = GetPrivateProfileIntA("Textures", "Terrain", 1, ini); cfg.hdSprites = GetPrivateProfileIntA("Textures", "Sprites", 1, ini); cfg.unitTex = GetPrivateProfileIntA("Textures", "Units", 1, ini); cfg.hdEffects = GetPrivateProfileIntA("Textures", "Effects", 1, ini);
    // classic: the look of the original game in every way (its own pictures, hard pixels, units as fine as they were, stepped fog); resolution, scale, smooth motion and all fixes stay
    if (classic) { cfg.hdTerrain = cfg.hdSprites = cfg.unitTex = cfg.hdEffects = 0; cfg.smooth = 0; cfg.fog = false; cfg.unitDetail = 1; logf("original pictures"); }
    logf("output %dx%d, interface x%.3f, world x%.3f, game picture %dx%d, unit detail %d", cfg.outW, cfg.outH, u, w, cfg.logicalW, cfg.logicalH, cfg.unitDetail);
    { char e[8]; cfg.real = !cfg.test || (GetEnvironmentVariableA("TAKR_PRESENT", e, sizeof e) && e[0] == '1'); }
    installModeHooks(); installFog(); installRing(); installSmoothUnits(); installFitView(); installUnitDetail(cfg.unitDetail); if (cfg.unitTex && cfg.unitDetail > 1) installUnitTextures(); installInputHooks();
    if (cfg.hdSprites) installMovies();
    if (cfg.test) { loadScript(script); installTestHooks(); char d[MAX_PATH]; snprintf(d, sizeof d, "%sdump", g_out); CreateDirectoryA(d, 0); }
    return TRUE;
}
