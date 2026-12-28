// The own-picture file's maker: see picture_p8.h.
//
// The picture is read a row at a time, with whole numbers and two
// colours in one 32-bit word, so it takes less time than the photo's decoding.
#include "picture_p8.h"

#include <stddef.h>

#include "own_picture.h"

namespace {

const int kW = kOwnPictureW, kH = kOwnPictureH;
const int kBins = 32 * 32 * 32;
const uint16_t kEmpty = 0xFFFF;
const int kTaps = 4;  // the most samples a pixel is made of, each way

// The samples one pixel of the screen is made of, one way: the first one's
// place, and their weights, 256 in all.
struct Taps {
    int at;
    uint16_t k[kTaps];
};

// The pixels nearest to one of the 256 (refine).
struct Group {
    uint32_t count, sum[3];
    uint8_t lo[3], hi[3];
};

struct Work {
    union {
        uint32_t count[kBins];    // how many pixels of each 5-5-5 colour
        uint16_t nearest[65536];  // each 5-6-5 colour's nearest of the 256
        uint32_t seen[kBins];     // colours looked up before, each with its nearest (Seen)
    };
    union {
        uint32_t far[kBins];  // how far each colour in used is from the 256
        Group group[256];
    };
    uint16_t used[kBins];  // the 5-5-5 colours that are there
    Taps across[kW];
    uint32_t line[kTaps][kW];  // rows of the picture, as wide as the screen
    int lineIs[kTaps];         // which rows they are
    uint32_t row[2][kW];       // the screen's last two rows
    int16_t error[(kW + 2) * 3], smallError[(kW + 2) * 3];
    uint8_t made[kW];  // a row in the 256 colours
};
static_assert(sizeof(Work) <= (unsigned)kPictureWork, "kPictureWork is too small");

int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// ── Reading the picture the right way up ────────────────────────────────────
// One way (across or down) of the picture the right way up.
struct Way {
    int size;      // its pixels, those passed over left out
    int32_t from;  // the crop's edge, 16.16
    int32_t step;  // one screen pixel, 16.16
    int taps;
    int next;  // bytes from one pixel to the next
};
struct Reader {
    const uint8_t* corner;  // the top left pixel, the right way up
    Way x, y;
    bool solid;  // no alpha to speak of
};

// from and length: the crop, 16.16; screen: the pixels it becomes.
Way way(int size, int64_t from, int64_t length, int screen, int next) {
    Way w;
    w.step = (int32_t)(length / screen);
    // Much bigger than the screen: every second pixel does, or every third...
    const int pass = w.step / (3 << 16) + 1;
    w.size = size / pass;
    w.step /= pass;
    w.from = (int32_t)(from / pass);
    w.taps = w.step <= 1 << 16 ? 2 : ((w.step + 0xFFFF) >> 16) + 1;
    if (w.taps > w.size) w.taps = w.size;
    w.next = next * pass;
    return w;
}

// Screen pixel i's samples. In a picture smaller than the screen it's between
// two pixels; in a bigger one it's all it covers, each by how much of it.
void taps(const Way& w, int i, Taps& t) {
    for (int j = 0; j < kTaps; j++) t.k[j] = 0;
    const int last = w.size - w.taps;
    int32_t p = w.from + i * w.step;
    if (w.step <= 1 << 16) {
        p += w.step / 2 - 0x8000;  // pixel centres
        t.at = p >> 16;
        int part = (p >> 8) & 0xFF;
        if (t.at < 0) t.at = part = 0;
        if (t.at > last) {
            t.at = last;
            part = w.taps > 1 ? 256 : 0;
        }
        t.k[0] = (uint16_t)(256 - part);
        if (w.taps > 1) t.k[1] = (uint16_t)part;
        else t.k[0] = 256;
        return;
    }
    const int32_t end = p + w.step;
    t.at = clamp(p >> 16, 0, last);
    int left = 256, most = 0;
    for (int j = 0; j < w.taps; j++) {
        const int32_t a = (t.at + j) << 16, b = a + 0x10000;
        const int32_t covered = (end < b ? end : b) - (p > a ? p : a);
        if (covered <= 0) continue;
        t.k[j] = (uint16_t)(((uint32_t)covered >> 4) * 256 / ((uint32_t)w.step >> 4));
        left -= t.k[j];
        if (t.k[j] > t.k[most]) most = j;
    }
    t.k[most] = (uint16_t)(t.k[most] + left);  // what rounding left over
}

const uint32_t kTwo = 0x00FF00FF, kHalf = 0x00800080;  // red and blue at once

// Over black, where it's see-through.
uint32_t overBlack(uint32_t p) {
    const uint32_t a = p >> 24, k = a + (a >> 7);  // 0 to 256
    return (((p & kTwo) * k + kHalf) >> 8 & kTwo) | (((p >> 8 & 0xFF) * k + 0x80) & 0xFF00);
}

template <int N, bool kSolid>
void readLine(const uint8_t* from, int next, const Taps* t, uint32_t* out) {
    for (int x = 0; x < kW; x++, t++) {
        const uint8_t* p = from + t->at;
        uint32_t two = kHalf, green = 0x80;
        for (int j = 0; j < N; j++, p += next) {
            const uint32_t c = kSolid ? *(const uint32_t*)p : overBlack(*(const uint32_t*)p);
            two += (c & kTwo) * t->k[j];
            green += (c >> 8 & 0xFF) * t->k[j];
        }
        *out++ = (two >> 8 & kTwo) | (green & 0xFF00);
    }
}

// Row i of the picture, as wide as the screen.
const uint32_t* line(Work* w, const Reader& r, int i) {
    const int slot = i & (kTaps - 1);
    uint32_t* const out = w->line[slot];
    if (w->lineIs[slot] == i) return out;
    w->lineIs[slot] = i;
    typedef void (*Fn)(const uint8_t*, int, const Taps*, uint32_t*);
    static const Fn kFn[2][kTaps] = {
        {readLine<1, false>, readLine<2, false>, readLine<3, false>, readLine<4, false>},
        {readLine<1, true>, readLine<2, true>, readLine<3, true>, readLine<4, true>},
    };
    kFn[r.solid][r.x.taps - 1](r.corner + i * r.y.next, r.x.next, w->across, out);
    return out;
}

template <int N>
void mixLines(const uint32_t* const* in, const uint16_t* k, uint32_t* out) {
    for (int x = 0; x < kW; x++) {
        uint32_t two = kHalf, green = 0x80;
        for (int j = 0; j < N; j++) {
            const uint32_t c = in[j][x];
            two += (c & kTwo) * k[j];
            green += (c >> 8 & 0xFF) * k[j];
        }
        *out++ = (two >> 8 & kTwo) | (green & 0xFF00);
    }
}

// Row y of the screen: red, green, blue and 0 in each word.
void readRow(Work* w, const Reader& r, int y, uint32_t* out) {
    Taps t;
    taps(r.y, y, t);
    const uint32_t* in[kTaps];
    for (int j = 0; j < r.y.taps; j++) in[j] = line(w, r, t.at + j);
    switch (r.y.taps) {
        case 1: mixLines<1>(in, t.k, out); break;
        case 2: mixLines<2>(in, t.k, out); break;
        case 3: mixLines<3>(in, t.k, out); break;
        default: mixLines<4>(in, t.k, out);
    }
}

bool openReader(const RgbaPicture& in, Reader& r, bool whole) {
    // 16.16 positions hold up to 32767.
    if (!in.pixels || in.width < 1 || in.height < 1 || in.width > 16384 || in.height > 16384) return false;
    if (in.pitch < in.width * 4 || (in.pitch & 3)) return false;
    const int o = in.orientation;
    const bool turned = o >= 5 && o <= 8;
    // Which of the stored corners is the top left, the right way up.
    const bool right = o == 2 || o == 3 || o == 7 || o == 8, bottom = o == 3 || o == 4 || o == 6 || o == 7;
    r.corner = in.pixels + (bottom ? (in.height - 1) * in.pitch : 0) + (right ? (in.width - 1) * 4 : 0);
    const int across = right ? -4 : 4, down = bottom ? -in.pitch : in.pitch;
    const int upW = turned ? in.height : in.width, upH = turned ? in.width : in.height;
    // The biggest 960:544 piece, from the middle.
    const int64_t wide = (int64_t)upW << 16, tall = (int64_t)upH << 16;
    int64_t cropW = wide, cropH = tall;
    if (cropW * kH > cropH * kW)
        cropW = cropH * kW / kH;
    else
        cropH = cropW * kH / kW;
    int64_t fromY = (tall - cropH) / 2;
    if (whole) {
        cropW = wide;
        cropH = tall;
        fromY = 0;
    } else if (themeShape(upW, upH)) {  // (what is above its first row is that row again: taps)
        cropW = wide;
        fromY = -tall * kPictureBar / (kH - kPictureBar);
        cropH = tall - fromY;
    }
    r.x = way(upW, (wide - cropW) / 2, cropW, kW, turned ? down : across);
    r.y = way(upH, fromY, cropH, kH, turned ? across : down);
    // A picture with no alpha may come with zeros there.
    uint32_t all = 0xFFFFFFFF, any = 0;
    for (int y = 0; y < in.height && (!(any >> 24) || all >> 24 == 255); y++) {
        const uint32_t* p = (const uint32_t*)(in.pixels + y * in.pitch);
        const uint32_t* const end = p + in.width;
        for (; end - p >= 4; p += 4) {
            all &= p[0] & p[1] & p[2] & p[3];
            any |= p[0] | p[1] | p[2] | p[3];
        }
        for (; p < end; p++) {
            all &= *p;
            any |= *p;
        }
    }
    r.solid = !(any >> 24) || all >> 24 == 255;
    return true;
}

// Where the rows come from, and whether they still do.
struct Rows {
    const PictureRows& from;
    bool going;
    void read(int y, uint32_t* rgb) { going = going && from.read(from.ctx, y, rgb); }
    void write(uint32_t at, const void* p, uint32_t n) { going = going && from.write(from.ctx, at, p, n); }
};

// How often each colour is there, from every other screen pixel of every
// other row.
void countColours(Work* w, Rows& r) {
    for (int i = 0; i < kBins; i++) w->count[i] = 0;
    for (int y = 0; y < kH && r.going; y += 2) {
        r.read(y, w->row[0]);
        for (int x = y >> 1 & 1; x < kW; x += 2) {
            const uint32_t p = w->row[0][x];
            w->count[(p >> 3 & 31) << 10 | (p >> 11 & 31) << 5 | (p >> 19 & 31)]++;
        }
    }
}

// ── The 256 colours: median cut ─────────────────────────────────────────────
struct Box {
    uint8_t lo[3], hi[3];  // red, green, blue, 0 to 31, both included
    uint32_t count;
};

int bin(int red, int green, int blue) { return red << 10 | green << 5 | blue; }

// Pulls the box in around its colours, and counts them.
void shrink(const uint32_t* count, Box& b) {
    uint8_t lo[3] = {31, 31, 31}, hi[3] = {0, 0, 0};
    b.count = 0;
    int c[3];
    for (c[0] = b.lo[0]; c[0] <= b.hi[0]; c[0]++)
        for (c[1] = b.lo[1]; c[1] <= b.hi[1]; c[1]++)
            for (c[2] = b.lo[2]; c[2] <= b.hi[2]; c[2]++) {
                const uint32_t n = count[bin(c[0], c[1], c[2])];
                if (!n) continue;
                b.count += n;
                for (int i = 0; i < 3; i++) {
                    if (c[i] < lo[i]) lo[i] = (uint8_t)c[i];
                    if (c[i] > hi[i]) hi[i] = (uint8_t)c[i];
                }
            }
    for (int i = 0; i < 3; i++) {
        b.lo[i] = lo[i];
        b.hi[i] = hi[i];
    }
}

// The eye sees green best, blue least.
const int kEye[3] = {3, 4, 2};

int longest(const Box& b, int* length) {
    int best = 0;
    *length = 0;
    for (int i = 0; i < 3; i++) {
        const int l = (b.hi[i] - b.lo[i]) * kEye[i];
        if (l > *length) {
            *length = l;
            best = i;
        }
    }
    return best;
}

// Splits a at the middle of its pixels along its longest side.
void split(const uint32_t* count, Box& a, Box& b) {
    int length;
    const int axis = longest(a, &length);
    uint32_t slice[32];
    for (int i = 0; i < 32; i++) slice[i] = 0;
    int c[3];
    for (c[0] = a.lo[0]; c[0] <= a.hi[0]; c[0]++)
        for (c[1] = a.lo[1]; c[1] <= a.hi[1]; c[1]++)
            for (c[2] = a.lo[2]; c[2] <= a.hi[2]; c[2]++) slice[c[axis]] += count[bin(c[0], c[1], c[2])];
    int cut = a.lo[axis];
    uint32_t seen = slice[cut];
    while (cut < a.hi[axis] - 1 && seen < a.count / 2) seen += slice[++cut];
    b = a;
    a.hi[axis] = (uint8_t)cut;
    b.lo[axis] = (uint8_t)(cut + 1);
    shrink(count, a);
    shrink(count, b);
}

int distance(int r, int g, int b, const uint8_t* p) {
    const int dr = r - p[0], dg = g - p[1], db = b - p[2];
    return dr * dr * kEye[0] + dg * dg * kEye[1] + db * db * kEye[2];
}

int wide(int c) { return c << 3 | c >> 2; }  // 0 to 31 as 0 to 255

// The palette goes by green, so a colour's nearest is looked for from its own
// green outwards, until green alone is further off than the best so far.
void sortByGreen(uint32_t* palette, int n) {
    for (int i = 1; i < n; i++) {
        const uint32_t p = palette[i];
        int j = i;
        for (; j > 0 && (palette[j - 1] >> 8 & 0xFF) > (p >> 8 & 0xFF); j--) palette[j] = palette[j - 1];
        palette[j] = p;
    }
}

int nearestOf(const uint8_t* palette, int n, int r, int g, int b, int* howFar) {
    int up = 0;
    for (int half = 256; half; half >>= 1)
        if (up + half <= n && palette[(up + half - 1) * 4 + 1] < g) up += half;
    int down = up - 1, best = 0, least = 0x7FFFFFFF;
    while (up < n || down >= 0) {
        if (up < n) {
            const int d = palette[up * 4 + 1] - g;
            const int all = distance(r, g, b, palette + up * 4);
            if (all < least) {
                least = all;
                best = up;
            }
            up = d * d * kEye[1] >= least ? n : up + 1;
        }
        if (down >= 0) {
            const int d = palette[down * 4 + 1] - g;
            const int all = distance(r, g, b, palette + down * 4);
            if (all < least) {
                least = all;
                best = down;
            }
            down = d * d * kEye[1] >= least ? -1 : down - 1;
        }
    }
    *howFar = least;
    return best;
}

// An average never reaches the brightest and darkest colours it's made of, and
// dithering can only mix colours that are there. So the last kEdges of the 256
// go, one at a time, to the picture's colour that is worst served so far.
const int kEdges = 48;

void addEdges(Work* w, uint8_t* palette, int have) {
    int n = 0, worst = 0;
    for (int i = 0; i < kBins; i++)
        if (w->count[i]) w->used[n++] = (uint16_t)i;
    sortByGreen((uint32_t*)palette, have);
    for (int i = 0; i < n; i++) {
        const int c = w->used[i];
        int d;
        nearestOf(palette, have, wide(c >> 10), wide(c >> 5 & 31), wide(c & 31), &d);
        w->far[i] = (uint32_t)d;
        if (w->far[i] > w->far[worst]) worst = i;
    }
    for (int k = have; k < 256; k++) {
        uint8_t* p = palette + k * 4;
        const int c = w->used[worst];
        p[0] = (uint8_t)wide(c >> 10);
        p[1] = (uint8_t)wide(c >> 5 & 31);
        p[2] = (uint8_t)wide(c & 31);
        p[3] = 255;
        worst = 0;
        for (int i = 0; i < n; i++) {
            const int u = w->used[i];
            const uint32_t d = (uint32_t)distance(wide(u >> 10), wide(u >> 5 & 31), wide(u & 31), p);
            if (d < w->far[i]) w->far[i] = d;
            if (w->far[i] > w->far[worst]) worst = i;
        }
    }
    sortByGreen((uint32_t*)palette, 256);
}

// The nearest to exactly this colour, remembered: a smooth picture has the
// same few thousand colours again and again.
struct Seen {
    uint32_t* at;  // kBins of them: the colour, then its nearest in the low 8 bits

    static uint32_t place(uint32_t colour) { return colour * 2654435761u >> 17; }
    void forget() {
        for (int i = 0; i < kBins; i++) at[i] = 0xFFFFFFFF;
        at[place(0xFFFFFF)] = 0;  // white's own place must not look like white
    }
    int nearest(const uint8_t* palette, int n, int r, int g, int b) {
        const uint32_t colour = (uint32_t)(r << 16 | g << 8 | b);
        uint32_t& known = at[place(colour)];
        if (known >> 8 != colour) {
            int d;
            known = colour << 8 | (uint32_t)nearestOf(palette, n, r, g, b, &d);
        }
        return known & 0xFF;
    }
};

// A smooth picture in few colours (a dark blue fading out) has fewer 5-5-5
// colours than there is room for: steps of 8, which dithering turns into dots
// that show. So the places left over go to finer steps, from the pixels
// themselves: each colour becomes the average of the pixels nearest to it, and
// the ones with many pixels, far apart, are made two, until all 256 are used.
const int kRefine = 12;  // times through every fourth pixel of every fourth row

void refine(Work* w, Rows& r, uint8_t* palette, int n) {
    Group* const group = w->group;
    Seen seen = {w->seen};
    int settled = 0;  // times through with nothing left to split
    for (int pass = 0; pass < kRefine && settled < 3 && r.going; pass++) {
        sortByGreen((uint32_t*)palette, n);
        seen.forget();
        for (int i = 0; i < n; i++) {
            Group& g = group[i];
            g.count = 0;
            for (int j = 0; j < 3; j++) {
                g.sum[j] = 0;
                g.lo[j] = 255;
                g.hi[j] = 0;
            }
        }
        for (int y = pass & 3; y < kH; y += 4) {
            r.read(y, w->row[0]);
            for (int x = ((y >> 2) + pass) & 3; x < kW; x += 4) {
                const uint32_t p = w->row[0][x];
                const uint8_t c[3] = {(uint8_t)p, (uint8_t)(p >> 8), (uint8_t)(p >> 16)};
                Group& g = group[seen.nearest(palette, n, c[0], c[1], c[2])];
                g.count++;
                for (int j = 0; j < 3; j++) {
                    g.sum[j] += c[j];
                    if (c[j] < g.lo[j]) g.lo[j] = c[j];
                    if (c[j] > g.hi[j]) g.hi[j] = c[j];
                }
            }
        }
        for (int i = 0; i < n; i++)
            if (group[i].count)
                for (int j = 0; j < 3; j++) palette[i * 4 + j] = (uint8_t)((group[i].sum[j] + group[i].count / 2) / group[i].count);
        const int before = n;
        while (n < 256) {
            int best = -1, axis = 0, apart = 0;
            uint64_t most = 0;
            for (int i = 0; i < before; i++) {
                const Group& g = group[i];
                if (!g.count) continue;
                int along = 0, length = 0;
                for (int j = 0; j < 3; j++)
                    if ((g.hi[j] - g.lo[j]) * kEye[j] > length) {
                        length = (g.hi[j] - g.lo[j]) * kEye[j];
                        along = j;
                    }
                const uint64_t v = (uint64_t)g.count * (uint32_t)(length * length);
                if (g.hi[along] - g.lo[along] >= 2 && v > most) {
                    most = v;
                    best = i;
                    axis = along;
                    apart = g.hi[along] - g.lo[along];
                }
            }
            if (best < 0) break;
            uint8_t* const a = palette + best * 4;
            uint8_t* const b = palette + n * 4;
            const int step = (apart + 3) / 4;
            for (int j = 0; j < 4; j++) b[j] = a[j];
            a[axis] = (uint8_t)clamp(a[axis] - step, 0, 255);
            b[axis] = (uint8_t)clamp(b[axis] + step, 0, 255);
            group[best].count = 0;  // once each time through
            n++;
        }
        settled = n == before ? settled + 1 : 0;
    }
    for (int i = n; i < 256; i++)
        for (int j = 0; j < 4; j++) palette[i * 4 + j] = palette[j];
    sortByGreen((uint32_t*)palette, 256);
}

// True when there were fewer colours than places, and refine filled them.
bool makePalette(Work* w, Rows& r, uint8_t* palette) {
    const uint32_t* const count = w->count;
    Box box[256 - kEdges];
    for (int i = 0; i < 3; i++) {
        box[0].lo[i] = 0;
        box[0].hi[i] = 31;
    }
    shrink(count, box[0]);
    int n = 1;
    while (n < 256 - kEdges) {
        // The box where a split helps most: many pixels, far apart.
        int best = -1;
        uint64_t most = 0;
        for (int i = 0; i < n; i++) {
            int length;
            longest(box[i], &length);
            const uint64_t v = (uint64_t)box[i].count * (uint32_t)(length * length);
            if (v > most) {
                most = v;
                best = i;
            }
        }
        if (best < 0) break;  // no more colours
        split(count, box[best], box[n]);
        n++;
    }
    for (int i = 0; i < n; i++) {
        uint64_t sum[3] = {0, 0, 0};
        const Box& b = box[i];
        int c[3];
        for (c[0] = b.lo[0]; c[0] <= b.hi[0]; c[0]++)
            for (c[1] = b.lo[1]; c[1] <= b.hi[1]; c[1]++)
                for (c[2] = b.lo[2]; c[2] <= b.hi[2]; c[2]++) {
                    const uint32_t k = count[bin(c[0], c[1], c[2])];
                    for (int j = 0; j < 3; j++) sum[j] += (uint64_t)k * (uint32_t)wide(c[j]);
                }
        for (int j = 0; j < 3; j++) palette[i * 4 + j] = (uint8_t)((sum[j] + b.count / 2) / b.count);
        palette[i * 4 + 3] = 255;
    }
    if (n < 256 - kEdges) {
        refine(w, r, palette, n);
        return true;
    }
    addEdges(w, palette, n);
    return false;
}

// ── Each pixel's colour of the 256 ──────────────────────────────────────────
// One row, each pixel's rounding spread over the pixels after it (Floyd and
// Steinberg's way), every other row right to left so no pattern leans.
// error: what the row before left for each pixel, the first at 3; what this
// row leaves takes its place, a pixel behind.
// table: each 5-6-5 colour's nearest, filled as they come; or NULL and seen,
// which goes by the exact colour, for a palette finer than that (refine).
void ditherRow(uint16_t* table, Seen* seen, const uint8_t* palette, const uint32_t* rgb, int width, int y, int16_t* error,
               uint8_t* out) {
    const int dir = y & 1 ? -1 : 1, last = y & 1 ? -1 : width;
    int x = y & 1 ? width - 1 : 0;
    int16_t* e = error + (x + 1) * 3;
    int ahead[3] = {0, 0, 0};                    // for the next pixel
    int behind[3] = {0, 0, 0}, under[3] = {0, 0, 0};  // for the row under: the pixel before, and this one
    for (; x != last; x += dir, e += dir * 3) {
        const uint32_t p = rgb[x];
        const int r = clamp((int)(p & 0xFF) + ((e[0] + ahead[0] + 8) >> 4), 0, 255);
        const int g = clamp((int)(p >> 8 & 0xFF) + ((e[1] + ahead[1] + 8) >> 4), 0, 255);
        const int b = clamp((int)(p >> 16 & 0xFF) + ((e[2] + ahead[2] + 8) >> 4), 0, 255);
        int t;
        if (table) {
            int d;
            uint16_t& known = table[(r >> 3) << 11 | (g >> 2) << 5 | b >> 3];
            if (known == kEmpty)
                known = (uint16_t)nearestOf(palette, 256, (r & 0xF8) | r >> 5, (g & 0xFC) | g >> 6, (b & 0xF8) | b >> 5, &d);
            t = known;
        } else {
            t = seen->nearest(palette, 256, r, g, b);
        }
        out[x] = (uint8_t)t;
        const uint8_t* const c = palette + t * 4;
        const int off[3] = {r - c[0], g - c[1], b - c[2]};
        int16_t* const before = e - dir * 3;
        for (int i = 0; i < 3; i++) {
            before[i] = (int16_t)(behind[i] + off[i] * 3);
            behind[i] = under[i] + off[i] * 5;
            under[i] = off[i];
            ahead[i] = off[i] * 7;
        }
    }
    for (int i = 0; i < 3; i++) e[i - dir * 3] = (int16_t)behind[i];
}

void writeHead(Rows& r, uint32_t at, int width, int height, const uint8_t* palette, int shown) {
    const OwnPictureHeader h = {{'S', 'S', 'P', 'W'}, 1, (uint16_t)shown, (uint16_t)width, (uint16_t)height, (uint32_t)width};
    r.write(at, &h, sizeof(h));
    r.write(at + sizeof(h), palette, 1024);
}

// A picture in memory, into memory.
struct InMemory {
    Work* w;
    Reader r;
    uint8_t* out;
    static bool read(void* c, int y, uint32_t* rgb) {
        InMemory& m = *(InMemory*)c;
        readRow(m.w, m.r, y, rgb);
        return true;
    }
    static bool write(void* c, uint32_t at, const void* from, uint32_t n) {
        uint8_t* const to = ((InMemory*)c)->out + at;
        for (uint32_t i = 0; i < n; i++) to[i] = ((const uint8_t*)from)[i];
        return true;
    }
};

}  // namespace

void ownPictureDecodeSize(int width, int height, int orientation, int* outW, int* outH) {
    const bool turned = orientation >= 5 && orientation <= 8;
    const int needW = turned ? kH : kW, needH = turned ? kW : kH;
    int n = 0;
    while (n < 3 && width >> (n + 1) >= needW && height >> (n + 1) >= needH) n++;
    *outW = width >> n;
    *outH = height >> n;
}

bool ownPictureSmallerSize(int width, int height, int* w, int* h) {
    int next = (int)((int64_t)*w * 7 / 8), nextH = (int)((int64_t)height * next / width);
    for (int n = 1; n < 8; n++)
        if (width >> n < *w && width >> n >= next) {
            next = width >> n;
            nextH = height >> n;
            break;
        }
    if (next < 120 || nextH < 120) return false;
    *w = next;
    *h = nextH;
    return true;
}

bool makeOwnPicture(const RgbaPicture& in, uint8_t* out, void* work, int shown) {
    InMemory m;
    m.w = (Work*)work;
    m.out = out;
    if (!openReader(in, m.r, shown != 0)) return false;
    for (int x = 0; x < kW; x++) {
        taps(m.r.x, x, m.w->across[x]);
        m.w->across[x].at *= m.r.x.next;
    }
    for (int i = 0; i < kTaps; i++) m.w->lineIs[i] = -1;
    const PictureRows rows = {InMemory::read, InMemory::write, &m};
    return makePicture(rows, work, shown);
}

bool makePicture(const PictureRows& from, void* work, int shown) {
    Work* w = (Work*)work;
    Rows r = {from, true};
    for (int i = 0; i < (kW + 2) * 3; i++) w->error[i] = w->smallError[i] = 0;
    countColours(w, r);
    if (!r.going) return false;
    uint32_t colours[256];
    uint8_t* const palette = (uint8_t*)colours;
    Seen seen = {w->seen};
    uint16_t* const nearest = makePalette(w, r, palette) ? NULL : w->nearest;
    if (nearest)
        for (int i = 0; i < 65536; i++) nearest[i] = kEmpty;
    else
        seen.forget();

    writeHead(r, 0, kW, kH, palette, shown);
    writeHead(r, kOwnPictureRecord, kW / 2, kH / 2, palette, shown);
    for (int y = 0; y < kH && r.going; y++) {
        uint32_t* const row = w->row[y & 1];
        r.read(y, row);
        ditherRow(nearest, &seen, palette, row, kW, y, w->error, w->made);
        r.write(16 + 1024 + y * kW, w->made, kW);
        if (!(y & 1)) continue;
        // The small one: each pixel the average of four.
        uint32_t* const up = w->row[0];
        for (int x = 0; x < kW / 2; x++) {
            const uint32_t a = up[x * 2], b = up[x * 2 + 1], c = row[x * 2], d = row[x * 2 + 1];
            const uint32_t two = (a & kTwo) + (b & kTwo) + (c & kTwo) + (d & kTwo) + 0x00020002;
            const uint32_t green = (a >> 8 & 0xFF) + (b >> 8 & 0xFF) + (c >> 8 & 0xFF) + (d >> 8 & 0xFF) + 2;
            up[x] = (two >> 2 & kTwo) | (green >> 2) << 8;
        }
        ditherRow(nearest, &seen, palette, up, kW / 2, y >> 1, w->smallError, w->made);
        r.write(kOwnPictureRecord + 16 + 1024 + (y >> 1) * (kW / 2), w->made, kW / 2);
    }
    return r.going;
}
