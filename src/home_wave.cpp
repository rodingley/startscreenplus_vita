/*
 * Start Screen Plus: Sony's built-in waves as still pictures (see home_wave.h).
 *
 * A wave has no picture anywhere: libpaf draws it, live, behind the home
 * screen (WaveRenderer). This draws the same thing once. How Sony does it
 * (read in 3.65's libpaf, code, numbers and shaders; the same bytes on every
 * firmware from 3.60 to 3.74):
 * - Each wave is a set of numbers (home_wave_numbers.h).
 * - A 32 x 32 patch of sea is made from a wind spectrum with random phases
 *   (0x8109EE5C) and a Fourier transform (0x81193E32).
 * - A sheet of 64 x 64 points follows a curve from near to far, raised by the
 *   sea (wave_pos.fp), and gets normals (grid_normal_8.fp).
 * - The sheet's colours are worked out for those same 64 x 64 points: a lamp,
 *   a colour facing the eye, a colour at grazing angles, fog, and its sides
 *   and ends fading to the fog's colour (wave_lit_tex.fp). They are kept in 8
 *   bits, and stretched over the sheet as it is drawn (wave.vp, wave.fp).
 * - The sky, a dome of 32 x 64 points, goes over it, see-through towards the
 *   horizon (skydome.vp).
 * - The camera can tilt with the motion sensor (0x810A6BB0). In screenshots of
 *   a home screen, weeks apart, it doesn't: it is where it rests, as here.
 * Sony's sea moves, and starts from the shell's random numbers, so no two looks
 * at it are the same: this is its first moment, from Sony's own first random
 * numbers.
 */

#include "home_wave.h"

#include <string.h>

#include "home_wave_numbers.h"

namespace {

const int kW = 960, kH = 544;
const int kSea = 32, kSheet = 64, kDomeW = 32, kDomeH = 64;
const float kPi = 3.14159265f;

// ── Sums (no C library in SceShell) ─────────────────────────────────────────

float root(float v) {
    if (!(v > 0)) return 0;
#ifdef __arm__
    __asm__("vsqrt.f32 %0, %0" : "+t"(v));
    return v;
#else
    return __builtin_sqrtf(v);
#endif
}
float least(float a, float b) { return a < b ? a : b; }
float most(float a, float b) { return a > b ? a : b; }
float unit(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
int whole(float v) {  // rounded down
    const int i = (int)v;
    return i > v ? i - 1 : i;
}

float sine(float a) {
    a = a * (1 / (2 * kPi));
    a = (a - whole(a + 0.5f)) * (2 * kPi);  // -pi to pi
    if (a > kPi / 2) a = kPi - a;
    if (a < -kPi / 2) a = -kPi - a;
    const float q = a * a;
    return a * (1 + q * (-1.6666667e-1f + q * (8.3333333e-3f + q * (-1.9841270e-4f + q * (2.7557319e-6f - q * 2.5052108e-8f)))));
}
float cosine(float a) { return sine(a + kPi / 2); }

float twoTo(float v) {
    if (v < -120) return 0;
    if (v > 120) v = 120;
    const int i = whole(v);
    const float f = (v - i) * 0.69314718f;
    union {
        uint32_t u;
        float f;
    } p = {(uint32_t)(i + 127) << 23};
    return p.f * (1 + f * (1 + f * (0.5f + f * (1.6666667e-1f + f * (4.1666667e-2f + f * (8.3333333e-3f + f * (1.3888889e-3f + f * 1.9841270e-4f)))))));
}
float log2Of(float v) {  // v over 0
    union {
        float f;
        uint32_t u;
    } p = {v};
    int e = (int)(p.u >> 23) - 127;
    p.u = (p.u & 0x7FFFFF) | 0x3F800000;
    if (p.f > 1.4142135f) p.f *= 0.5f, e++;
    const float t = (p.f - 1) / (p.f + 1), q = t * t;
    return e + t * 2.8853901f * (1 + q * (3.3333333e-1f + q * (2.0e-1f + q * (1.4285714e-1f + q * 1.1111111e-1f))));
}
float power(float v, float to) { return v > 1e-30f ? twoTo(log2Of(v) * to) : to > 0 ? 0 : 1; }
float smooth(float t) { return t * t * (3 - 2 * t); }

struct V3 {
    float x, y, z;
};
V3 v3(const float* p) { return {p[0], p[1], p[2]}; }
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 normal(V3 a) {
    const float l = dot(a, a);
    return l > 0 ? a * (1 / root(l)) : a;
}
V3 mix(V3 a, V3 b, float t) { return a + (b - a) * t; }
// Sony's lamp and sun: two angles and how far.
V3 around(const float* angle, float far) {
    const float s = sine(angle[0]) * far;
    return {s * sine(angle[1]), cosine(angle[0]) * far, s * cosine(angle[1])};
}

// ── Where the eye is ────────────────────────────────────────────────────────
// PAF's camera for widgets (0x8109AA32): 46 degrees across, so far back that a
// pixel is a pixel; the waves are measured in units of 500 (0x8109AE94).

const float kUnit = 500, kEye = 1130.80908f / kUnit;
const float kAcross = 2.3558524f, kUp = kAcross * kW / kH;

struct Seen {  // a point on the screen, and 1 over its distance
    float x, y, near;
};
Seen see(V3 p, int wide, int high) {
    const float n = 1 / most(kEye - p.z, 0.05f);  // what is nearer or behind is off the screen (tests)
    return {(p.x * n * kAcross * 0.5f + 0.5f) * wide, (0.5f - p.y * n * kUp * 0.5f) * high, n};
}

// ── The sea ─────────────────────────────────────────────────────────────────

}  // namespace

struct Wave {
    const WaveNumbers* n;
    int wide, high;            // how many pixels the screen is drawn in
    bool sheetTurn, domeTurn;  // which way round the sides that show go
    V3 row[4];                 // the sheet's place: its x, y and z across, and its middle
    float cubic[4], size[3];
    float near[kW];            // the row being drawn: 1 over the nearest distance so far
    uint8_t lit[kSheet * kSheet][3];
    uint8_t norm[kSheet * kSheet][3];
    union {
        struct {
            float re[kSea * kSea], im[kSea * kSea], high[kSea * kSea];
        } sea;                        // first
        Seen sheet[kSheet * kSheet];  // then
    } a;
    union {
        V3 point[kSheet * kSheet];  // first
        struct {
            Seen at[kDomeW * kDomeH];
            uint16_t colour[kDomeW * kDomeH][4];  // R, G, B, how solid: 32767 is 1
        } dome;                                   // then
    } b;
};
static_assert(sizeof(Wave) <= kWaveWork, "work");

namespace {

float random1(uint32_t& seed) {  // Sony's own (0x8105188C), -1 to 1 in 2056 steps
    seed = seed * 0x41C64E6Du + 0x3039u;
    return (float)((seed >> 16 & 0x7FFF) % 2056) * 2 / 2056 - 1;
}

// The heights of the 32 x 32 patch into high.
void makeSea(const WaveNumbers& n, float* re, float* im, float* high) {
    uint32_t seed = 1;
    const float l = n.wind * n.wind / n.gravity, dx = cosine(n.windDir), dy = sine(n.windDir);
    for (int j = 0, i = 0; j < kSea; j++)
        for (int k = 0; k < kSea; k++, i++) {
            const float a = random1(seed), b = random1(seed);
            const float x = kPi * k / n.patch, y = 2 * kPi * j / n.patch, q = x * x + y * y;
            float s = 0;
            if (q > 0) {
                const float along = (x * dx + y * dy) / root(q);
                s = root(twoTo((n.logA - 1 / (q * l * l)) * 1.4426950f)) / q * (along < 0 ? -along : along) * 0.70710678f;
            }
            re[i] = a * s;
            im[i] = b * s;
        }
    // Each with its mirror row's conjugate taken off, as Sony does.
    for (int j = 0; j < kSea / 2; j++)
        for (int k = 0; k < kSea; k++) {
            const int p = j * kSea + k, q = (kSea - 1 - j) * kSea + k;
            const float pr = re[p], pi = im[p], qr = re[q], qi = im[q];
            re[p] = pr - qr, im[p] = pi + qi;
            re[q] = qr - pr, im[q] = qi + pi;
        }
    // Along each row, then down each column (only the real part is kept).
    float c[kSea], s[kSea], tr[kSea], ti[kSea];
    for (int k = 0; k < kSea; k++) c[k] = cosine(2 * kPi * k / kSea), s[k] = sine(2 * kPi * k / kSea);
    for (int j = 0; j < kSea; j++) {
        float *r = re + j * kSea, *i = im + j * kSea;
        for (int x = 0; x < kSea; x++) {
            tr[x] = ti[x] = 0;
            for (int k = 0; k < kSea; k++) {
                const int t = k * x & (kSea - 1);
                tr[x] += r[k] * c[t] - i[k] * s[t];
                ti[x] += r[k] * s[t] + i[k] * c[t];
            }
        }
        memcpy(r, tr, sizeof(tr));
        memcpy(i, ti, sizeof(ti));
    }
    for (int x = 0; x < kSea; x++)
        for (int y = 0; y < kSea; y++) {
            float h = 0;
            for (int k = 0; k < kSea; k++) {
                const int t = k * y & (kSea - 1);
                h += re[k * kSea + x] * c[t] - im[k * kSea + x] * s[t];
            }
            high[y * kSea + x] = h * (625.0f / 32);
        }
}
float seaAt(const float* high, float u, float v) {  // it repeats
    const float x = u * kSea - 0.5f, y = v * kSea - 0.5f;
    const int i = whole(x), j = whole(y), m = kSea - 1;
    const float a = x - i, b = y - j;
    const float *p = high + (j & m) * kSea, *q = high + ((j + 1) & m) * kSea;
    return (p[i & m] * (1 - a) + p[(i + 1) & m] * a) * (1 - b) + (q[i & m] * (1 - a) + q[(i + 1) & m] * a) * b;
}

// ── The sheet ───────────────────────────────────────────────────────────────

float curve(const Wave& w, float v) { return ((w.cubic[0] * v + w.cubic[1]) * v + w.cubic[2]) * v + w.cubic[3]; }
V3 place(const Wave& w, V3 p) { return w.row[0] * p.x + w.row[1] * p.y + w.row[2] * p.z + w.row[3]; }

void setPlace(Wave& w) {
    const WaveNumbers& n = *w.n;
    const float *q = n.turn, l = 1 / root(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    const float x = q[0] * l, y = q[1] * l, z = q[2] * l, r = q[3] * l;
    w.row[0] = {1 - 2 * (y * y + z * z), 2 * (x * y + r * z), 2 * (x * z - r * y)};
    w.row[1] = {2 * (x * y - r * z), 1 - 2 * (x * x + z * z), 2 * (y * z + r * x)};
    w.row[2] = {2 * (x * z + r * y), 2 * (y * z - r * x), 1 - 2 * (x * x + y * y)};
    w.row[3] = v3(n.at);
    for (int i = 0; i < 3; i++) w.size[i] = n.scale[i] * n.size;
    // The curve's two ends and their slopes (0x81202F04).
    const float a = n.cross[0], b = n.cross[1], c = n.cross[2], d = n.cross[3];
    w.cubic[0] = 2 * a - 2 * b + c + d;
    w.cubic[1] = -3 * a + 3 * b - 2 * c - d;
    w.cubic[2] = c;
    w.cubic[3] = a;
}

// A point of the sheet, u across and v from near to far.
V3 sheetPoint(const Wave& w, const float* high, float nearZ, float u, float v) {
    const WaveNumbers& n = *w.n;
    const float z = 2 * curve(w, v) * w.size[2];
    V3 p = {(2 * u - 1) * w.size[0], (2 * v - 1) * w.size[1], z};
    // Sony's perspective hack: further off, the sheet is wider.
    const float wide = 1 + 0.19f * (nearZ - (place(w, p).z - kEye));
    const float a = wide * (u - 0.5f), b = v - 0.5f, turn = n.uvTurn * (kPi / 180), c = cosine(turn), s = sine(turn);
    const float up = seaAt(high, (c * a - s * b) * n.uvScale + 0.5f, (s * a + c * b) * n.uvScale + 0.5f) * n.bend * n.size;
    const float dy = 0.02f * w.size[1], dz = 2 * curve(w, v + 0.01f) * w.size[2] - z, l = 1 / root(dy * dy + dz * dz);
    return {p.x * wide, p.y - up * dz * l, p.z + up * dy * l};
}

// Between four neighbours. Past its edges the sheet stays as it is there, and
// its normals start again (Sony's texture settings, 0x810A261C).
template <class Get>
V3 between(float u, float v, bool again, Get get) {
    const float x = u * kSheet - 0.5f, y = v * kSheet - 0.5f;
    const int i = whole(x), j = whole(y), m = kSheet - 1;
    int k[4] = {i, i + 1, j, j + 1};
    for (int q = 0; q < 4; q++) k[q] = again ? k[q] & m : k[q] < 0 ? 0 : k[q] > m ? m : k[q];
    return mix(mix(get(k[2] * kSheet + k[0]), get(k[2] * kSheet + k[1]), x - i),
               mix(get(k[3] * kSheet + k[0]), get(k[3] * kSheet + k[1]), x - i), y - j);
}
uint8_t byteOf(float v) { return (uint8_t)(unit(v) * 255 + 0.5f); }
struct PointAt {
    const V3* p;
    V3 operator()(int i) const { return p[i]; }
};
struct ByteAt {
    const uint8_t (*p)[3];
    V3 operator()(int i) const { return V3{(float)p[i][0], (float)p[i][1], (float)p[i][2]} * (1.0f / 255); }
};

// The sheet's colour at a point of it (wave_lit_tex.fp). u across, v from near to far.
V3 sheetColour(const Wave& w, float u, float v, V3 lamp) {
    const WaveNumbers& n = *w.n;
    const float half = 0.5f / kSheet;
    const V3 p = place(w, between(u - half, v + half, false, PointAt{w.b.point}));
    const V3 t = between(u - half, v + half, true, ByteAt{w.norm}) * 2 - V3{1.00390625f, 1.00390625f, 1.00390625f};
    const V3 up = normal(w.row[0] * t.x + w.row[1] * t.y + w.row[2] * t.z);
    const V3 eye = V3{0, 0, kEye} - p;
    const float far = root(dot(eye, eye));
    const V3 look = eye * (1 / far), light = normal(lamp - p);
    const float facing = unit(dot(up, look)), shade = dot(up, light) * 0.5f + 0.5f;
    V3 c = v3(n.lit) * (n.diffuse * shade * shade) + v3(n.ambient);
    c = {c.x * n.color[0], c.y * n.color[1], c.z * n.color[2]};
    c = c + v3(n.center) * power(facing, n.centerPower) + v3(n.edge) * power(1 - facing, n.edgePower);
    // The fog, each colour with its own distance, brighter towards the lamp.
    const float glow = power(most(dot(light, look), 0), 8) * n.fogLight[3];
    const V3 fog = v3(n.fog), lit = mix(fog, v3(n.fogLight), glow);
    const float thick = n.fogThick[3] * n.fogScale;
    float s[3];
    for (int i = 0; i < 3; i++) s[i] = smooth(unit((far - n.fogFrom) / (n.fogThick[i] * thick)));
    c = {c.x + (lit.x - c.x) * s[0], c.y + (lit.y - c.y) * s[1], c.z + (lit.z - c.z) * s[2]};
    // The sides and ends.
    const float a = 2 * u - 1, b = 2 * v - 1;
    const float side = smooth(unit(((a < 0 ? -a : a) - n.fade[0]) / (1 - n.fade[0])));
    const float end = smooth(unit(((b < 0 ? -b : b) - n.fade[1]) / (1 - n.fade[1])));
    return mix(fog, c, (1 - side) * (1 - end));
}

// ── The sky ─────────────────────────────────────────────────────────────────

void domePoint(Wave& w, int i, float x, float y, V3 sun) {
    const WaveNumbers& n = *w.n;
    const V3 t = between(x, 1 - 2 * y, true, ByteAt{w.norm});
    const float low = smooth(unit(y / n.horizonRange));
    const float turn = (2 * n.side - kPi) * x + kPi - n.side;
    const float bow = root(0.25f - (x - 0.5f) * (x - 0.5f)) * n.curve * (1 - y);
    const float rise = (kPi / 2 - n.horizonAngle) * y + n.horizonAngle - bow;
    // The sheet's normals stir the horizon a little.
    const V3 stir = (w.row[0] * t.x + w.row[1] * t.y + w.row[2] * t.z) * (1 - y);
    const float s = sine(turn), stirBy = n.distort[0] * n.bend * n.size;
    const V3 out = {cosine(turn) * n.radius * n.xscale, s * sine(rise) * n.radius, -s * cosine(rise) * n.radius};
    const V3 p = V3{0, 0, kEye} + out + stir * stirBy;  // around where the camera rests
    w.b.dome.at[i] = see(p, w.wide, w.high);

    const float high = unit((stir.z * n.distort[1] * 10 + y - n.skyStart) / n.skyRange);
    const float glow = n.sunControl * power(most(dot(normal(V3{0, 0, kEye} - p), normal(sun - p)), 0), n.sunPower);
    const V3 horizon = mix(v3(n.horizon), v3(n.fog), n.fogAlpha);
    const V3 c = horizon + v3(n.sunColor) * glow + (v3(n.zenith) - horizon) * smooth(high);
    const float haze = unit((stir.z < 0 ? -stir.z : stir.z) * n.distort[2] * 10);
    const float v[4] = {c.x, c.y, c.z, low * (1 - haze * (1 - low * low))};
    for (int k = 0; k < 4; k++) w.b.dome.colour[i][k] = (uint16_t)(least(most(v[k], 0), 2) * 32767);
}

// ── Drawing a row ───────────────────────────────────────────────────────────

// Where a triangle crosses the middle of a row: both ends, with what it
// carries there, each divided by its distance. False when it doesn't.
template <int N>
struct Span {
    int from, to;
    float left[N + 1], step[N + 1];  // the last is 1 over the distance
};
template <int N>
struct Corner {
    Seen s;
    float v[N];
};
template <int N>
bool cross(const Corner<N>* c, bool turn, float y, int wide, Span<N>& out) {
    const float area = (c[1].s.x - c[0].s.x) * (c[2].s.y - c[0].s.y) - (c[2].s.x - c[0].s.x) * (c[1].s.y - c[0].s.y);
    if (area == 0 || (area > 0) != turn) return false;  // edge on, or its back
    float x[2], v[2][N + 1];
    int found = 0;
    for (int i = 0; i < 3 && found < 2; i++) {
        const Corner<N> *a = &c[i], *b = &c[(i + 1) % 3];
        if (a->s.y > b->s.y) {
            const Corner<N>* t = a;
            a = b;
            b = t;
        }
        if (!(a->s.y <= y && y < b->s.y)) continue;
        const float t = (y - a->s.y) / (b->s.y - a->s.y);
        x[found] = a->s.x + (b->s.x - a->s.x) * t;
        for (int k = 0; k < N; k++) v[found][k] = a->v[k] * a->s.near * (1 - t) + b->v[k] * b->s.near * t;
        v[found][N] = a->s.near * (1 - t) + b->s.near * t;
        found++;
    }
    if (found < 2 || x[0] == x[1]) return false;
    const int l = x[0] < x[1] ? 0 : 1;
    if (x[l] >= wide || x[1 - l] <= 0) return false;
    out.from = whole(most(x[l], 0) + 0.5f);
    out.to = whole(least(x[1 - l], wide) + 0.5f);  // not itself
    const float across = 1 / (x[1 - l] - x[l]);
    for (int k = 0; k <= N; k++) {
        out.step[k] = (v[1 - l][k] - v[l][k]) * across;
        out.left[k] = v[l][k] + (out.from + 0.5f - x[l]) * out.step[k];
    }
    return out.from < out.to;
}

// The side of the grid's triangles that shows: Sony leaves out the others, and
// what it draws is seen, so it is the side most of them show.
bool turnOf(const Seen* s, int w, int h) {
    int more = 0;
    for (int j = 0; j + 1 < h; j++)
        for (int i = 0; i + 1 < w; i++) {
            const Seen &a = s[j * w + i], &b = s[j * w + i + 1], &c = s[(j + 1) * w + i];
            more += (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y) > 0 ? 1 : -1;
        }
    return more > 0;
}
bool reaches(const Seen* s, int w, float y) {  // these two rows of points, this row of the screen
    bool over = false, under = false;
    for (int i = 0; i < w * 2; i++) (s[i].y <= y ? over : under) = true;
    return over && under;
}

}  // namespace

Wave* waveSetUp(int type, uint8_t* work, int (*idle)(void*), void* arg, int width, int height) {
    if (type < 0 || type >= kWaveCount || width < 1 || width > kW || height < 1 || height > kH) return NULL;
    Wave& w = *(Wave*)(((uintptr_t)work + 7) & ~(uintptr_t)7);
    const WaveNumbers& n = kWaves[type];
    w.n = &n;
    w.wide = width;
    w.high = height;
    setPlace(w);
    makeSea(n, w.a.sea.re, w.a.sea.im, w.a.sea.high);
    // How far off the near edge is (0x810A234E).
    const float nearZ = place(w, {0, -w.size[1], 2 * curve(w, 0) * w.size[2]}).z - kEye;
    for (int j = 0, i = 0; j < kSheet; j++) {
        if (idle && idle(arg) < 0) return NULL;
        for (int k = 0; k < kSheet; k++, i++)
            w.b.point[i] = sheetPoint(w, w.a.sea.high, nearZ, (k + 0.5f) / kSheet, (j + 0.5f) / kSheet);
    }
    for (int j = 0, i = 0; j < kSheet; j++)
        for (int k = 0; k < kSheet; k++, i++) {
            const int m = kSheet - 1;
            // Down less up: Sony turns this difference round for a texture it
            // has drawn (0x811A4CDC), and so the normals face the eye.
            const V3 *p = w.b.point, a = p[j * kSheet + (k < m ? k + 1 : m)] - p[j * kSheet + (k ? k - 1 : 0)],
                     b = p[(j < m ? j + 1 : m) * kSheet + k] - p[(j ? j - 1 : 0) * kSheet + k];
            const V3 c = normal({a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x});
            w.norm[i][0] = byteOf(c.x * 0.5f + 0.5f);
            w.norm[i][1] = byteOf(c.y * 0.5f + 0.5f);
            w.norm[i][2] = byteOf(c.z * 0.5f + 0.5f);
        }
    const V3 lamp = around(n.light, n.lightFar), sun = around(n.sun, n.sunFar);
    for (int j = 0, i = 0; j < kSheet; j++) {
        if (idle && idle(arg) < 0) return NULL;
        for (int k = 0; k < kSheet; k++, i++) {
            const V3 c = sheetColour(w, (k + 0.5f) / kSheet, (j + 0.5f) / kSheet, lamp);
            w.lit[i][0] = byteOf(c.x);
            w.lit[i][1] = byteOf(c.y);
            w.lit[i][2] = byteOf(c.z);
        }
    }
    for (int j = 0, i = 0; j < kSheet; j++)
        for (int k = 0; k < kSheet; k++, i++) {
            const float u = (float)k / (kSheet - 1), v = (float)j / (kSheet - 1), half = 0.5f / kSheet;
            w.a.sheet[i] = see(place(w, between(u - half, v + half, false, PointAt{w.b.point})), w.wide, w.high);
        }
    for (int j = 0, i = 0; j < kDomeH; j++) {
        if (idle && idle(arg) < 0) return NULL;
        for (int k = 0; k < kDomeW; k++, i++) domePoint(w, i, (float)k / (kDomeW - 1), (float)j / (kDomeH - 1), sun);
    }
    w.sheetTurn = turnOf(w.a.sheet, kSheet, kSheet);
    w.domeTurn = turnOf(w.b.dome.at, kDomeW, kDomeH);
    return &w;
}

void waveRow(Wave* wave, int row, float* rgb) {
    Wave& w = *wave;
    const float y = row + 0.5f;
    for (int x = 0; x < w.wide; x++) {
        w.near[x] = 0;
        memcpy(rgb + x * 3, w.n->fog, 3 * sizeof(float));  // what Sony clears the screen to
    }
    for (int j = 0; j + 1 < kSheet; j++) {
        const Seen* s = w.a.sheet + j * kSheet;
        if (!reaches(s, kSheet, y)) continue;
        for (int i = 0; i < (kSheet - 1) * 2; i++) {
            const int k = i / 2, at[2][3] = {{k, k + 1, kSheet + k}, {k + 1, kSheet + k + 1, kSheet + k}};
            Corner<2> c[3];
            for (int q = 0; q < 3; q++) {
                const int p = at[i & 1][q];
                c[q].s = s[p];
                c[q].v[0] = (float)(p % kSheet) / (kSheet - 1);
                c[q].v[1] = (float)(j + p / kSheet) / (kSheet - 1);
            }
            Span<2> l;
            if (!cross<2>(c, w.sheetTurn, y, w.wide, l)) continue;
            for (int x = l.from, d = 0; x < l.to; x++, d++) {
                const float near = l.left[2] + l.step[2] * d;
                if (near < w.near[x]) continue;
                w.near[x] = near;
                const float far = 1 / near, half = 0.5f / kSheet;
                const V3 v = between((l.left[0] + l.step[0] * d) * far - half, (l.left[1] + l.step[1] * d) * far + half, false, ByteAt{w.lit});
                memcpy(rgb + x * 3, &v, sizeof(v));
            }
        }
    }
    for (int j = 0; j + 1 < kDomeH; j++) {
        const Seen* s = w.b.dome.at + j * kDomeW;
        if (!reaches(s, kDomeW, y)) continue;
        for (int i = 0; i < (kDomeW - 1) * 2; i++) {
            const int k = i / 2, at[2][3] = {{k, k + 1, kDomeW + k}, {k + 1, kDomeW + k + 1, kDomeW + k}};
            Corner<4> c[3];
            for (int q = 0; q < 3; q++) {
                const int p = at[i & 1][q];
                c[q].s = s[p];
                for (int m = 0; m < 4; m++) c[q].v[m] = w.b.dome.colour[j * kDomeW + p][m] * (1.0f / 32767);
            }
            Span<4> l;
            if (!cross<4>(c, w.domeTurn, y, w.wide, l)) continue;
            for (int x = l.from, d = 0; x < l.to; x++, d++) {
                const float far = 1 / (l.left[4] + l.step[4] * d), solid = unit((l.left[3] + l.step[3] * d) * far);
                for (int m = 0; m < 3; m++) {
                    float& p = rgb[x * 3 + m];
                    p += ((l.left[m] + l.step[m] * d) * far - p) * solid;
                }
            }
        }
    }
    for (int i = 0; i < w.wide * 3; i++) rgb[i] = unit(rgb[i]);
}
