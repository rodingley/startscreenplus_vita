// A big PNG, a row at a time: see big_png.h.
#include "big_png.h"

#include <string.h>

#include "picture_p8.h"
#include "uzlib.h"

namespace {

const uint32_t kBuf = 4096, kDict = 32768;

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

struct Png {
    const PngFile* f;
    uint32_t w, h;
    int depth, type, channels;
    uint32_t rowBytes, step;  // step: bytes to the pixel before, for the filters
    uint8_t *cur, *prev, *buf;
    uint32_t next, left, from;  // the next chunk; what's left of this IDAT, and where
    uint8_t colours[256][4];    // of a palette, or of the greys
    struct uzlib_uncomp z;
};
Png* g_png;  // for uzlib's callback: one picture at a time
uint8_t g_none;

bool readAll(const PngFile& f, uint32_t at, void* to, uint32_t n) { return f.read(f.ctx, at, to, n) == (int)n; }

int moreData(struct uzlib_uncomp* z) {
    Png& p = *g_png;
    z->source = z->source_limit = &g_none;
    while (!p.left) {
        uint8_t c[8];
        if (!readAll(*p.f, p.next, c, 8)) return -1;
        const uint32_t len = be32(c);
        if (len > 0x7FFFFFFF - 12 - p.next || memcmp(c + 4, "IDAT", 4)) return -1;  // (they follow each other)
        p.from = p.next + 8;
        p.next += 12 + len;
        p.left = len;
    }
    const uint32_t n = p.left < kBuf ? p.left : kBuf;
    if (!readAll(*p.f, p.from, p.buf, n)) return -1;
    p.from += n;
    p.left -= n;
    z->source = p.buf + 1;
    z->source_limit = p.buf + n;
    return p.buf[0];
}

bool readHead(const PngFile& f, Png& p) {
    static const uint8_t kSign[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    uint8_t h[29];
    if (!readAll(f, 0, h, sizeof(h)) || memcmp(h, kSign, 8) || memcmp(h + 12, "IHDR", 4)) return false;
    p.f = &f;
    p.w = be32(h + 16);
    p.h = be32(h + 20);
    p.depth = h[24];
    p.type = h[25];
    const int d = p.depth;
    const bool small = d == 1 || d == 2 || d == 4;
    p.channels = p.type == 0 || p.type == 3 ? 1 : p.type == 2 ? 3 : p.type == 4 ? 2 : p.type == 6 ? 4 : 0;
    if (!p.channels || h[26] || h[27] || h[28]) return false;  // (h[28]: interlaced)
    if (d != 8 && !(d == 16 && p.type != 3) && !(small && p.channels == 1)) return false;
    if (!p.w || !p.h || p.w > (uint32_t)kBigPngSide || p.h > (uint32_t)kBigPngSide) return false;
    p.rowBytes = (p.w * p.channels * d + 7) / 8;
    p.step = (p.channels * d + 7) / 8;
    return true;
}

// The palette and how see-through its colours are, up to the first IDAT.
bool readColours(Png& p) {
    memset(p.colours, 0, sizeof(p.colours));
    for (int i = 0; i < 256; i++) p.colours[i][3] = 255;
    if (p.type == 0 && p.depth <= 8)
        for (int i = 0, most = (1 << p.depth) - 1; i <= most; i++)
            p.colours[i][0] = p.colours[i][1] = p.colours[i][2] = (uint8_t)(i * 255 / most);
    bool have = p.type != 3;
    uint8_t* const t = p.buf;  // (free until the picture is unpacked)
    for (uint32_t at = 8;;) {
        uint8_t c[8];
        if (!readAll(*p.f, at, c, 8)) return false;
        const uint32_t len = be32(c);
        if (!memcmp(c + 4, "IDAT", 4)) {
            p.next = at;
            return have;
        }
        if (len > 0x7FFFFFFF - 12 - at || !memcmp(c + 4, "IEND", 4)) return false;
        if (p.type == 3 && !memcmp(c + 4, "PLTE", 4)) {
            if (len > 768 || !readAll(*p.f, at + 8, t, len)) return false;
            for (uint32_t i = 0; i < len / 3; i++) memcpy(p.colours[i], t + i * 3, 3);
            have = true;
        }
        if (p.type == 3 && !memcmp(c + 4, "tRNS", 4)) {
            if (len > 256 || !readAll(*p.f, at + 8, t, len)) return false;
            for (uint32_t i = 0; i < len; i++) p.colours[i][3] = t[i];
        }
        at += 12 + len;
    }
}

uint8_t paeth(int a, int b, int c) {
    const int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
    return (uint8_t)(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

bool nextRow(Png& p) {
    uint8_t* const t = p.cur;
    p.cur = p.prev;
    p.prev = t;
    p.z.dest_start = p.z.dest = p.cur;
    p.z.dest_limit = p.cur + 1 + p.rowBytes;
    while (p.z.dest < p.z.dest_limit) {
        const int r = uzlib_uncompress(&p.z);
        if (r < 0 || (r == TINF_DONE && p.z.dest < p.z.dest_limit)) return false;
    }
    uint8_t* const r = p.cur + 1;
    const uint8_t* const up = p.prev + 1;
    const uint32_t n = p.rowBytes, s = p.step < n ? p.step : n;
    switch (p.cur[0]) {
        case 0: break;
        case 1:
            for (uint32_t i = s; i < n; i++) r[i] = (uint8_t)(r[i] + r[i - s]);
            break;
        case 2:
            for (uint32_t i = 0; i < n; i++) r[i] = (uint8_t)(r[i] + up[i]);
            break;
        case 3:
            for (uint32_t i = 0; i < s; i++) r[i] = (uint8_t)(r[i] + up[i] / 2);
            for (uint32_t i = s; i < n; i++) r[i] = (uint8_t)(r[i] + (r[i - s] + up[i]) / 2);
            break;
        case 4:
            for (uint32_t i = 0; i < s; i++) r[i] = (uint8_t)(r[i] + up[i]);
            for (uint32_t i = s; i < n; i++) r[i] = (uint8_t)(r[i] + paeth(r[i - s], up[i], up[i - s]));
            break;
        default: return false;
    }
    return true;
}

// Pixel x of the row, over black.
void pixel(const Png& p, uint32_t x, uint32_t* c) {
    const uint8_t* const r = p.cur + 1;
    uint32_t a = 255;
    if (p.type == 3 || (p.type == 0 && p.depth <= 8)) {
        const uint32_t bit = x * p.depth;
        const uint8_t* const k =
            p.colours[p.depth == 8 ? r[x] : (r[bit / 8] >> (8 - p.depth - bit % 8)) & ((1u << p.depth) - 1)];
        c[0] = k[0], c[1] = k[1], c[2] = k[2], a = k[3];
    } else {
        const int wide = p.depth / 8;  // of 16 bits, the high ones
        const uint8_t* const q = r + x * p.step;
        const bool grey = p.channels < 3;
        c[0] = q[0], c[1] = q[grey ? 0 : wide], c[2] = q[grey ? 0 : 2 * wide];
        if (!(p.channels & 1)) a = q[(p.channels - 1) * wide];
    }
    if (a != 255)
        for (int i = 0; i < 3; i++) c[i] = (c[i] * a + 127) / 255;
}

// Where the screen's pixels lie in the picture, one way, in 1/256 of a pixel
// of it: pixel i is from at(i) to at(i + 1).
struct Way {
    uint64_t from, length;
    uint32_t screen;
    uint32_t at(uint32_t i) const { return (uint32_t)(from + length * i / screen); }
};

}  // namespace

bool bigPngSize(const PngFile& f, int* width, int* height) {
    Png p;
    if (!readHead(f, p)) return false;
    *width = (int)p.w;
    *height = (int)p.h;
    return true;
}

void bigPngAt(int width, int height, int* outW, int* outH) {
    static_assert(kBigPngWidest == kPictureWidest, "one widest");
    static_assert(2 * kBigPngWidest * 3 * 4 <= 512 * 1024 / 8, "kBigPngWork is too small");
    *outW = kBigPngW;
    *outH = kBigPngH;
    const int whole = wholeWidth(width, height);
    if (themeShape(width, height)) *outH = kBigPngH - kPictureBar;
    else if (whole) *outW = whole & ~1;  // (even: its middle 960 are whole pixels)
    while (*outH == kBigPngH && themeShape(*outW, kBigPngH)) *outW += 2;  // (nor taken for a theme's then)
}

bool bigPngRead(const PngFile& f, uint8_t* out, uint8_t* work) {
    static Png s_png;
    Png& p = s_png;
    memset(&p, 0, sizeof(p));
    if (!readHead(f, p) || p.w < (uint32_t)kBigPngW || p.h < (uint32_t)kBigPngH) return false;
    // uzlib's window first, then what's read of the file, the rows, the sums.
    uint8_t* const dict = work;
    p.buf = dict + kDict;
    p.cur = p.buf + kBuf;
    p.prev = p.cur + kBigPngSide * 8 + 8;
    uint32_t* const sum = (uint32_t*)(p.prev + kBigPngSide * 8 + 8);  // the screen row that is being added up
    if (!readColours(p)) return false;
    memset(p.cur, 0, p.rowBytes + 1);
    g_png = &p;
    uzlib_uncompress_init(&p.z, dict, kDict);
    p.z.source_read_cb = moreData;
    p.z.source = p.z.source_limit = &g_none;
    const int cmf = uzlib_get_byte(&p.z), flags = uzlib_get_byte(&p.z);
    if (p.z.eof || (cmf & 15) != 8 || (flags & 0x20)) return false;

    int outW, outH;
    bigPngAt((int)p.w, (int)p.h, &outW, &outH);
    const uint32_t cols = (uint32_t)outW, rows = (uint32_t)outH;
    // All of it, or the biggest 960:544 piece, from the middle (as picture_p8.cpp takes it).
    const uint64_t wide = (uint64_t)p.w << 8, tall = (uint64_t)p.h << 8;
    uint64_t cropW = wide, cropH = tall;
    if (cols == (uint32_t)kBigPngW && rows == (uint32_t)kBigPngH) {
        if (cropW * kBigPngH > cropH * kBigPngW) cropW = cropH * kBigPngW / kBigPngH;
        else cropH = cropW * kBigPngH / kBigPngW;
    }
    const Way across = {(wide - cropW) / 2, cropW, cols}, down = {(tall - cropH) / 2, cropH, rows};

    // Each screen pixel is all it covers of the picture, each pixel there by
    // how much of it. A row is brought to its width first, with 16 bits a colour,
    // then added to the one or two screen rows it lies in.
    uint32_t* const row = sum + cols * 3;
    memset(sum, 0, cols * 3 * 4);
    uint32_t y = 0;  // the screen's row
    const uint32_t end = down.at(rows);
    for (uint32_t line = 0; line < p.h && y < rows; line++) {
        if (!nextRow(p)) return false;
        const uint32_t top = line << 8, bottom = top + 256;
        if (bottom <= down.at(0) || top >= end) continue;
        for (uint32_t x = 0; x < cols; x++) {
            const uint32_t a = across.at(x), b = across.at(x + 1);
            uint64_t s[3] = {0, 0, 0};
            for (uint32_t i = a >> 8; i << 8 < b && i < p.w; i++) {
                const uint32_t l = i << 8, from = l > a ? l : a, to = l + 256 < b ? l + 256 : b;
                uint32_t c[3];
                pixel(p, i, c);
                for (int j = 0; j < 3; j++) s[j] += (uint64_t)c[j] * (to - from);
            }
            for (int j = 0; j < 3; j++) row[x * 3 + j] = b > a ? (uint32_t)((s[j] << 8) / (b - a)) : 0;
        }
        while (y < rows) {
            const uint32_t a = down.at(y), b = down.at(y + 1);
            const uint32_t from = top > a ? top : a, to = bottom < b ? bottom : b;
            if (to > from)
                for (uint32_t i = 0; i < cols * 3; i++) sum[i] += row[i] * (to - from) / 256;
            if (b > bottom) break;  // more of it in the next line
            uint8_t* o = out + cols * 4 * y;
            const uint32_t tallness = b > a ? b - a : 1;
            for (uint32_t x = 0; x < cols; x++, o += 4) {
                for (int j = 0; j < 3; j++) {
                    const uint32_t v = (sum[x * 3 + j] + tallness / 2) / tallness;
                    o[j] = (uint8_t)(v > 255 ? 255 : v);
                }
                o[3] = 255;
            }
            memset(sum, 0, cols * 3 * 4);
            y++;
        }
    }
    return y == rows;
}
