/*
 * Start Screen Plus: the home screen's picture into the wallpaper's file (see
 * home_picture_read.h).
 *
 * Which picture (read from SceShell and livespace_db, 26 Dec 2026): each home
 * page's row in app.db's tbl_appinfo_page names its file in themeFile. A
 * theme's is its own PNG (960 x 512); a picture chosen on the Vita is
 * ur0:shell/tabpaper/<time>.dds, made by Sony's photo export service (DXT1);
 * none is one of Sony's waves, which has no file: bgColor says which, and
 * home_wave.cpp draws it.
 *
 * The home screen shows it at 960 x 512 under the status bar, so here it lies
 * where it lies there: rows 32 to 543, not scaled, and what shows as the
 * screen peels is the home screen itself. The 32 rows behind the status bar
 * repeat the picture's first.
 *
 * A palette picture (every Sony theme's) keeps its own colours exactly; any
 * other is brought to 256 colours (median cut over 32768) and dithered. So is
 * a wave, whose few colours are first spread over the whole range: smooth
 * shades would show steps otherwise.
 */

#include "picture_p8.h"
#include <stddef.h>
#include "home_picture_read.h"

#include <string.h>

#include "home_wave.h"
#include "uzlib.h"

namespace {

const int kW = 960, kH = 544, kBar = 32, kPicH = kH - kBar;
const uint32_t kHead = 16, kPal = 1024;
const uint32_t kSmallAt = kHead + kPal + kW * kH;

uint32_t be16(const uint8_t* p) { return (uint32_t)p[0] << 8 | p[1]; }
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
uint32_t le16(const uint8_t* p) { return p[0] | (uint32_t)p[1] << 8; }
uint32_t le32(const uint8_t* p) { return le16(p) | le16(p + 2) << 16; }

bool readAll(const HomeFile& f, uint32_t at, void* to, uint32_t n) { return f.read(f.ctx, at, to, n) == (int)n; }

// ── app.db ──────────────────────────────────────────────────────────────────

struct Col {
    const uint8_t* data;
    uint32_t type, len;
};
const int kCols = 64;  // tbl_theme has the most: 67, the last ones unused
struct Db {
    const HomeFile* f;
    uint8_t* page;
    uint32_t size, usable, pages, held;
    int budget;  // pages left to read: a damaged file can't go round for ever
    Col col[kCols];  // the row being looked at
};

bool dbPage(Db& d, uint32_t no) {
    if (no == d.held) return true;
    if (!no || no > d.pages || --d.budget < 0) return false;
    d.held = 0;
    if (!readAll(*d.f, (no - 1) * d.size, d.page, d.size)) return false;
    d.held = no;
    return true;
}

// SQLite's variable-length number; 0 bytes when it runs past the end.
int varint(const uint8_t* p, const uint8_t* end, uint64_t* v) {
    uint64_t n = 0;
    for (int i = 0; i < 9; i++) {
        if (p + i >= end) return 0;
        if (i == 8) {
            *v = n << 8 | p[i];
            return 9;
        }
        n = n << 7 | (p[i] & 0x7F);
        if (!(p[i] & 0x80)) {
            *v = n;
            return i + 1;
        }
    }
    return 0;
}

int64_t colInt(const Col& c) {
    if (c.type == 9) return 1;
    if (c.type < 1 || c.type > 6) return 0;
    uint64_t v = c.data[0] & 0x80 ? ~(uint64_t)0 : 0;
    for (uint32_t i = 0; i < c.len; i++) v = v << 8 | c.data[i];
    return (int64_t)v;
}
bool colIs(const Col& c, const char* s) {
    uint32_t n = 0;  // (no strlen in SceShell)
    while (s[n]) n++;
    return c.type >= 13 && (c.type & 1) && c.len == n && !memcmp(c.data, s, n);
}

// A row's first want columns, as many as lie in the page itself.
int columns(const uint8_t* rec, const uint8_t* end, Col* c, int want) {
    static const uint8_t kLen[10] = {0, 1, 2, 3, 4, 6, 8, 8, 0, 0};
    uint64_t head;
    const int h = varint(rec, end, &head);
    if (!h || head < (uint64_t)h || head > (uint64_t)(end - rec)) return 0;
    const uint8_t *p = rec + h, *hEnd = rec + head, *body = hEnd;
    int n = 0;
    while (n < want && p < hEnd) {
        uint64_t t;
        const int k = varint(p, hEnd, &t);
        if (!k || t == 10 || t == 11 || t > 0x7FFFFFFF) break;
        p += k;
        const uint32_t len = t < 10 ? kLen[t] : (uint32_t)(t - 12) / 2;
        if (len > (uint32_t)(end - body)) break;
        c[n].data = body;
        c[n].type = (uint32_t)t;
        c[n].len = len;
        body += len;
        n++;
    }
    return n;
}

typedef int (*RowFn)(const Col* c, int n, void* arg);  // not 0 stops

// Every row of a table, in order: 0 all seen, the RowFn's answer, or -1.
int walk(Db& d, uint32_t root, int depth, RowFn fn, void* arg) {
    if (depth > 8 || !dbPage(d, root)) return -1;
    const uint32_t at = root == 1 ? 100 : 0;
    const uint8_t kind = d.page[at];
    if (kind != 13 && kind != 5) return -1;
    const uint32_t cells = be16(d.page + at + 3), list = at + (kind == 5 ? 12 : 8);
    if (list + cells * 2 > d.usable) return -1;
    for (uint32_t i = 0; i < cells; i++) {
        if (!dbPage(d, root)) return -1;  // (a child was read over it)
        const uint32_t cell = be16(d.page + list + i * 2);
        if (cell + 4 >= d.usable) return -1;
        const uint8_t *p = d.page + cell, *end = d.page + d.usable;
        if (kind == 5) {
            const int r = walk(d, be32(p), depth + 1, fn, arg);
            if (r) return r;
            continue;
        }
        uint64_t len, id;
        const int a = varint(p, end, &len);
        const int b = a ? varint(p + a, end, &id) : 0;
        if (!b) return -1;
        p += a + b;
        // A long row goes on in other pages: only what is in this one is read.
        const uint32_t max = d.usable - 35, min = (d.usable - 12) * 32 / 255 - 23;
        uint32_t local = (uint32_t)len;
        if (len > max) {
            const uint32_t k = min + (uint32_t)((len - min) % (d.usable - 4));
            local = k <= max ? k : min;
        }
        if (local > (uint32_t)(end - p)) return -1;
        const int n = columns(p, p + local, d.col, kCols);
        const int r = fn(d.col, n, arg);
        if (r) return r;
    }
    if (kind == 5) {
        if (!dbPage(d, root)) return -1;
        return walk(d, be32(d.page + at + 8), depth + 1, fn, arg);
    }
    return 0;
}

struct Table {
    const char* name;
    uint32_t root;
};
int findTable(const Col* c, int n, void* arg) {  // type, name, tbl_name, rootpage
    Table& t = *(Table*)arg;
    if (n < 4 || !colIs(c[0], "table") || !colIs(c[1], t.name)) return 0;
    t.root = (uint32_t)colInt(c[3]);
    return 1;
}

struct Wanted {
    int pageNo;
    HomePage* page;
};
int findRow(const Col* c, int n, void* arg) {  // pageId, pageNo, themeFile, bgColor, texWidth, texHeight, imageWidth, ...
    Wanted* w = (Wanted*)arg;
    if (n < 3 || c[1].type > 9 || !c[1].type || colInt(c[1]) != w->pageNo) return 0;
    if (c[2].type >= 13 && (c[2].type & 1)) {
        if (c[2].len >= sizeof(w->page->path)) return -1;
        memcpy(w->page->path, c[2].data, c[2].len);
        w->page->path[c[2].len] = 0;
    }
    if (!w->page->path[0] && n >= 4) {  // SceShell's own rule: past 31 is the first
        const uint32_t v = (uint32_t)colInt(c[3]);
        w->page->wave = v > 31 ? 0 : (int)v;
    }
    if (n >= 8) {
        const int64_t iw = colInt(c[6]), ih = colInt(c[7]);
        if (iw > 0 && iw <= 4096 && ih > 0 && ih <= 4096) {
            w->page->imageWidth = (int)iw;
            w->page->imageHeight = (int)ih;
        }
    }
    return 1;
}

// ── The wallpaper's file ────────────────────────────────────────────────────

struct Out {
    const HomeOut* o;
    int y;  // the picture's row next
};
void header(uint8_t* h, uint32_t w, uint32_t ht) {
    memcpy(h, "SSPW", 4);
    const uint32_t v[2] = {1, w | ht << 16};
    for (int i = 0; i < 4; i++) {
        h[4 + i] = (uint8_t)(v[0] >> (8 * i));
        h[8 + i] = (uint8_t)(v[1] >> (8 * i));
        h[12 + i] = (uint8_t)(w >> (8 * i));
    }
}
bool put(const HomeOut& o, uint32_t at, const void* p, uint32_t n) { return o.write(o.ctx, at, p, n) == (int)n; }

bool putRow(Out& t, const uint8_t* row) {
    const uint32_t first = kHead + kPal;
    if (!t.y)
        for (int y = 0; y < kBar; y++)
            if (!put(*t.o, first + y * kW, row, kW)) return false;
    return put(*t.o, first + (kBar + t.y++) * kW, row, kW);
}

// ── Pictures, a row at a time ───────────────────────────────────────────────

const uint32_t kBuf = 4096, kDict = 32768, kMaxSide = 2048;
const uint32_t kRowMax = (kMaxSide * 4 + 1 + 15) & ~15u;  // a PNG row, 8 bits a sample

struct Picture {
    const HomeFile* f;
    uint32_t w, h, y;
    bool png;
    // PNG
    int type, depth, channels;
    uint32_t rowBytes, bpp;
    uint8_t *cur, *prev, *dict, *buf;
    uint32_t next, left;  // the next chunk, and what is left of this IDAT
    uint32_t from;
    struct uzlib_uncomp z;
    // DDS
    uint32_t dataAt, block, held;
    uint8_t* blocks;
};
uint8_t g_none;

int moreData(struct uzlib_uncomp* z) {
    // (Settings can be at two pictures at once, each on its own thread.)
    Picture& p = *(Picture*)((uint8_t*)z - offsetof(Picture, z));
    z->source = z->source_limit = &g_none;
    while (!p.left) {
        uint8_t c[8];
        if (!readAll(*p.f, p.next, c, 8)) return -1;
        const uint32_t len = be32(c);
        if (len > 0x7FFFFFFF - 12 - p.next || !memcmp(c + 4, "IEND", 4)) return -1;
        p.from = p.next + 8;
        p.next += 12 + len;
        if (!memcmp(c + 4, "IDAT", 4)) p.left = len;
    }
    const uint32_t n = p.left < kBuf ? p.left : kBuf;
    if (!readAll(*p.f, p.from, p.buf, n)) return -1;
    p.from += n;
    p.left -= n;
    z->source = p.buf + 1;
    z->source_limit = p.buf + n;
    return p.buf[0];
}

// The memory a picture is read with: kReadWork from mem.
const uint32_t kReadWork = kBuf + kDict + kRowMax * 2;

int openPng(Picture& p, const uint8_t* h, uint8_t* pal, uint8_t* mem) {
    p.png = true;
    p.w = be32(h + 16);
    p.h = be32(h + 20);
    p.depth = h[24];
    p.type = h[25];
    p.channels = p.type == 0 || p.type == 3 ? 1 : p.type == 2 ? 3 : p.type == 4 ? 2 : p.type == 6 ? 4 : 0;
    const bool small = (p.type == 0 || p.type == 3) && (p.depth == 1 || p.depth == 2 || p.depth == 4);
    if (memcmp(h + 12, "IHDR", 4) || !p.channels || (p.depth != 8 && !small) || h[26] || h[27] || h[28]) return -2;
    if (!p.w || !p.h || p.w > kMaxSide || p.h > kMaxSide) return -2;
    p.rowBytes = (p.w * p.channels * p.depth + 7) / 8;
    p.bpp = p.depth < 8 ? 1 : p.channels;
    p.buf = mem;
    p.dict = p.buf + kBuf;
    p.cur = p.dict + kDict;
    p.prev = p.cur + kRowMax;
    memset(p.prev, 0, kRowMax);
    // The palette lies before the first IDAT.
    memset(pal, 0, 768);
    bool havePal = false;
    for (uint32_t at = 8;;) {
        uint8_t c[8];
        if (!readAll(*p.f, at, c, 8)) return -3;
        const uint32_t len = be32(c);
        if (!memcmp(c + 4, "IDAT", 4)) {
            p.next = at;
            break;
        }
        if (len > 0x7FFFFFFF - 12 - at || !memcmp(c + 4, "IEND", 4)) return -3;
        if (!memcmp(c + 4, "PLTE", 4)) {
            if (len > 768 || !readAll(*p.f, at + 8, pal, len)) return -3;
            havePal = true;
        }
        at += 12 + len;
    }
    if (p.type == 3 && !havePal) return -3;
    if (p.type == 0)  // grey: its own shades as a palette
        for (int i = 0, m = (1 << p.depth) - 1; i <= m; i++) pal[i * 3] = pal[i * 3 + 1] = pal[i * 3 + 2] = (uint8_t)(i * 255 / m);
    p.left = 0;
    uzlib_uncompress_init(&p.z, p.dict, kDict);
    p.z.source_read_cb = moreData;
    p.z.source = p.z.source_limit = &g_none;
    uzlib_get_byte(&p.z);
    if (uzlib_get_byte(&p.z) & 0x20) return -3;
    return 0;
}

int openDds(Picture& p, const uint8_t* h, uint8_t* mem) {
    p.png = false;
    p.h = le32(h + 12);
    p.w = le32(h + 16);
    if (le32(h + 4) != 124 || !p.w || !p.h || p.w > kMaxSide || p.h > kMaxSide) return -2;
    const uint8_t* cc = h + 84;
    if (!memcmp(cc, "DXT1", 4)) p.block = 8;
    else if (!memcmp(cc, "DXT3", 4) || !memcmp(cc, "DXT5", 4)) p.block = 16;  // (its colours; Sony writes DXT1)
    else return -2;
    p.dataAt = 128;
    p.blocks = mem;
    p.held = ~0u;
    return 0;
}

int openPicture(Picture& p, const HomeFile& f, uint8_t* pal, uint8_t* mem) {
    uint8_t h[128];
    memset(&p, 0, sizeof(p));
    p.f = &f;
    memset(h, 0, sizeof(h));
    const int n = f.read(f.ctx, 0, h, sizeof(h));
    if (n < 0) return -1;
    static const uint8_t kPng[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    if (n >= 33 && !memcmp(h, kPng, 8)) return openPng(p, h, pal, mem);
    if (n == 128 && !memcmp(h, "DDS ", 4)) return openDds(p, h, mem);
    return -2;
}

uint8_t paeth(int a, int b, int c) {
    const int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
    return (uint8_t)(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

bool pngRow(Picture& p) {
    uint8_t* t = p.cur;
    p.cur = p.prev;
    p.prev = t;
    if (!p.y) memset(p.prev, 0, kRowMax);
    p.z.dest_start = p.z.dest = p.cur;
    p.z.dest_limit = p.cur + 1 + p.rowBytes;
    while (p.z.dest < p.z.dest_limit) {
        const int r = uzlib_uncompress(&p.z);
        if (r < 0 || (r == TINF_DONE && p.z.dest < p.z.dest_limit)) return false;
    }
    uint8_t* r = p.cur + 1;
    const uint8_t* up = p.prev + 1;
    const int f = p.cur[0];
    if (f > 4) return false;
    for (uint32_t i = 0; i < p.rowBytes && f; i++) {
        const int a = i >= p.bpp ? r[i - p.bpp] : 0, b = up[i], c = i >= p.bpp ? up[i - p.bpp] : 0;
        r[i] = (uint8_t)(r[i] + (f == 1 ? a : f == 2 ? b : f == 3 ? (a + b) / 2 : paeth(a, b, c)));
    }
    p.y++;
    return true;
}

uint32_t pngIndex(const Picture& p, uint32_t x) {
    const uint8_t* r = p.cur + 1;
    if (p.depth == 8) return r[x];
    const uint32_t bit = x * p.depth;
    return (r[bit / 8] >> (8 - p.depth - bit % 8)) & ((1u << p.depth) - 1);
}

void rgb565(uint32_t v, int* c) {
    const int r = v >> 11, g = v >> 5 & 63, b = v & 31;
    c[0] = r << 3 | r >> 2;
    c[1] = g << 2 | g >> 4;
    c[2] = b << 3 | b >> 2;
}

// The next row as R, G, B.
bool nextRow(Picture& p, const uint8_t* pal, uint8_t* rgb) {
    if (p.png) {
        if (!pngRow(p)) return false;
        for (uint32_t x = 0; x < p.w; x++, rgb += 3) {
            if (p.type == 0 || p.type == 3) {
                memcpy(rgb, pal + pngIndex(p, x) * 3, 3);
            } else {
                const uint8_t* q = p.cur + 1 + x * p.bpp;
                rgb[0] = q[0];
                rgb[1] = q[p.channels >= 3 ? 1 : 0];
                rgb[2] = q[p.channels >= 3 ? 2 : 0];
            }
        }
        return true;
    }
    const uint32_t across = (p.w + 3) / 4, line = p.y / 4;
    if (line != p.held) {
        if (!readAll(*p.f, p.dataAt + line * across * p.block, p.blocks, across * p.block)) return false;
        p.held = line;
    }
    const int sub = p.y & 3;
    for (uint32_t b = 0, x = 0; b < across; b++) {
        const uint8_t* q = p.blocks + b * p.block + (p.block - 8);
        const uint32_t c0 = le16(q), c1 = le16(q + 2);
        int c[4][3];
        rgb565(c0, c[0]);
        rgb565(c1, c[1]);
        for (int i = 0; i < 3; i++) {
            if (c0 > c1 || p.block == 16) {
                c[2][i] = (2 * c[0][i] + c[1][i]) / 3;
                c[3][i] = (c[0][i] + 2 * c[1][i]) / 3;
            } else {
                c[2][i] = (c[0][i] + c[1][i]) / 2;
                c[3][i] = 0;
            }
        }
        for (int i = 0; i < 4 && x < p.w; i++, x++, rgb += 3) {
            const int* s = c[q[4 + sub] >> (2 * i) & 3];
            rgb[0] = (uint8_t)s[0], rgb[1] = (uint8_t)s[1], rgb[2] = (uint8_t)s[2];
        }
    }
    p.y++;
    return true;
}

// ── To 960 x 512 ────────────────────────────────────────────────────────────

// Fills 960 x 512 with the middle of the picture, at its own size when that
// is what it is (every picture Sony's home screen makes or takes).
struct Fit {
    Picture* p;
    const uint8_t* pal;
    uint32_t w, h;       // the picture's part used
    uint32_t step;       // of it, for each pixel here, 16.16
    uint32_t x0, y0;     // where it starts, 16.16
    int row[2];          // the two rows held
    uint8_t* rgb;        // a whole row read, kMaxSide * 3
    uint8_t* held[2];    // two rows across, 960 * 3
};

void fitInit(Fit& f, Picture& p, const uint8_t* pal, const HomePage& pg, uint8_t* mem) {
    f.p = &p;
    f.pal = pal;
    f.w = pg.imageWidth && (uint32_t)pg.imageWidth < p.w ? pg.imageWidth : p.w;
    f.h = pg.imageHeight && (uint32_t)pg.imageHeight < p.h ? pg.imageHeight : p.h;
    const uint32_t sx = (f.w << 16) / kW, sy = (f.h << 16) / kPicH;
    f.step = sx < sy ? sx : sy;
    f.x0 = ((f.w << 16) - f.step * kW) / 2;
    f.y0 = ((f.h << 16) - f.step * kPicH) / 2;
    f.row[0] = f.row[1] = -1;
    f.rgb = mem;
    f.held[0] = mem + kMaxSide * 3;
    f.held[1] = f.held[0] + kW * 3;
}
const uint32_t kFitWork = kMaxSide * 3 + 960 * 3 * 2;

// Where pixel i here lies in the picture: the pixel before it and how far on.
void place(uint32_t start, uint32_t step, int i, uint32_t n, uint32_t* a, uint32_t* b, uint32_t* t) {
    int64_t v = (int64_t)start + (int64_t)step * i + step / 2 - 32768;
    if (v < 0) v = 0;
    *a = (uint32_t)(v >> 16);
    *t = (uint32_t)(v >> 8) & 255;
    if (*a >= n - 1) *a = n - 1, *t = 0;
    *b = *a + 1 < n ? *a + 1 : *a;
}

bool fitHold(Fit& f, uint32_t y) {  // rows a then b, always going down
    if (f.row[0] == (int)y || f.row[1] == (int)y) return true;
    while (f.p->y <= y)
        if (!nextRow(*f.p, f.pal, f.rgb)) return false;
    const int k = f.row[0] < f.row[1] ? 0 : 1;
    f.row[k] = (int)y;
    for (int x = 0; x < kW; x++) {
        uint32_t a, b, t;
        place(f.x0, f.step, x, f.w, &a, &b, &t);
        for (int i = 0; i < 3; i++)
            f.held[k][x * 3 + i] = (uint8_t)((f.rgb[a * 3 + i] * (256 - t) + f.rgb[b * 3 + i] * t + 128) >> 8);
    }
    return true;
}

bool fitRow(Fit& f, int y, uint8_t* out) {
    uint32_t a, b, t;
    place(f.y0, f.step, y, f.h, &a, &b, &t);
    if (!fitHold(f, a) || !fitHold(f, b)) return false;
    const uint8_t *ra = f.held[f.row[0] == (int)a ? 0 : 1], *rb = f.held[f.row[0] == (int)b ? 0 : 1];
    for (int i = 0; i < kW * 3; i++) out[i] = (uint8_t)((ra[i] * (256 - t) + rb[i] * t + 128) >> 8);
    return true;
}

// ── To 256 colours ──────────────────────────────────────────────────────────

const uint32_t kCells = 32768;
uint32_t cellOf(int r, int g, int b) { return (uint32_t)(r >> 3) << 10 | (uint32_t)(g >> 3) << 5 | (uint32_t)(b >> 3); }

struct Box {
    uint8_t lo[3], hi[3];
    uint32_t n;
};
uint32_t count(const uint16_t* hist, int r, int g, int b) { return hist[r << 10 | g << 5 | b]; }

void shrink(const uint16_t* hist, Box& x) {  // to the colours in it
    uint8_t lo[3] = {31, 31, 31}, hi[3] = {0, 0, 0};
    x.n = 0;
    for (int r = x.lo[0]; r <= x.hi[0]; r++)
        for (int g = x.lo[1]; g <= x.hi[1]; g++)
            for (int b = x.lo[2]; b <= x.hi[2]; b++) {
                const uint32_t c = count(hist, r, g, b);
                if (!c) continue;
                x.n += c;
                const int v[3] = {r, g, b};
                for (int i = 0; i < 3; i++) {
                    if (v[i] < lo[i]) lo[i] = (uint8_t)v[i];
                    if (v[i] > hi[i]) hi[i] = (uint8_t)v[i];
                }
            }
    if (x.n) memcpy(x.lo, lo, 3), memcpy(x.hi, hi, 3);
}

// Median cut: the box with the most to gain is split where half its pixels lie.
int palette(const uint16_t* hist, Box* box, uint8_t* pal, int most = 256) {
    for (int i = 0; i < 3; i++) box[0].lo[i] = 0, box[0].hi[i] = 31;
    shrink(hist, box[0]);
    int n = 1;
    while (n < most) {
        int best = -1, axis = 0;
        uint64_t gain = 0;
        for (int i = 0; i < n; i++)
            for (int a = 0; a < 3; a++) {
                const uint32_t d = box[i].hi[a] - box[i].lo[a];
                const uint64_t g = (uint64_t)box[i].n * d * d;
                if (d && g > gain) gain = g, best = i, axis = a;
            }
        if (best < 0) break;
        Box& x = box[best];
        uint32_t line[32] = {0};
        for (int r = x.lo[0]; r <= x.hi[0]; r++)
            for (int g = x.lo[1]; g <= x.hi[1]; g++)
                for (int b = x.lo[2]; b <= x.hi[2]; b++) line[axis == 0 ? r : axis == 1 ? g : b] += count(hist, r, g, b);
        int cut = x.lo[axis];
        for (uint32_t sum = line[cut]; cut < x.hi[axis] - 1 && sum * 2 < x.n; sum += line[cut]) cut++;
        Box& y = box[n++];
        y = x;
        x.hi[axis] = (uint8_t)cut;
        y.lo[axis] = (uint8_t)(cut + 1);
        shrink(hist, x);
        shrink(hist, y);
    }
    memset(pal, 0, 768);
    for (int i = 0; i < n; i++) {
        uint64_t s[3] = {0, 0, 0};
        for (int r = box[i].lo[0]; r <= box[i].hi[0]; r++)
            for (int g = box[i].lo[1]; g <= box[i].hi[1]; g++)
                for (int b = box[i].lo[2]; b <= box[i].hi[2]; b++) {
                    const uint32_t c = count(hist, r, g, b);
                    s[0] += (uint64_t)c * (r << 3 | r >> 2);
                    s[1] += (uint64_t)c * (g << 3 | g >> 2);
                    s[2] += (uint64_t)c * (b << 3 | b >> 2);
                }
        for (int k = 0; k < 3 && box[i].n; k++) pal[i * 3 + k] = (uint8_t)((s[k] + box[i].n / 2) / box[i].n);
    }
    return n;
}

int nearest(const uint8_t* pal, int n, int r, int g, int b) {
    int best = 0, bestD = 0x7FFFFFFF;
    for (int i = 0; i < n; i++) {
        const int dr = r - pal[i * 3], dg = g - pal[i * 3 + 1], db = b - pal[i * 3 + 2];
        const int d = dr * dr * 2 + dg * dg * 4 + db * db;
        if (d < bestD) bestD = d, best = i;
    }
    return best;
}

// A box's mean is never its brightest nor its darkest colour, and dithering
// only mixes what is there: the rest of the 256 go, one at a time, to the
// colour of the picture farthest from all so far.
void addEdges(const uint16_t* hist, uint8_t* pal, int n) {
    for (; n < 256; n++) {
        int worst = 0, far = -1;
        for (int i = 0; i < (int)kCells; i++) {
            if (!hist[i]) continue;
            const int r = i >> 10, g = i >> 5 & 31, b = i & 31, v[3] = {r << 3 | r >> 2, g << 3 | g >> 2, b << 3 | b >> 2};
            const uint8_t* q = pal + nearest(pal, n, v[0], v[1], v[2]) * 3;
            const int d = (v[0] - q[0]) * (v[0] - q[0]) + (v[1] - q[1]) * (v[1] - q[1]) + (v[2] - q[2]) * (v[2] - q[2]);
            if (d > far) far = d, worst = i;
        }
        const int c[3] = {worst >> 10, worst >> 5 & 31, worst & 31};
        for (int k = 0; k < 3; k++) pal[n * 3 + k] = (uint8_t)(c[k] << 3 | c[k] >> 2);
    }
}

int clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

// The 256 colours of a picture whose own range, lo to hi, was spread over 24
// to 231 (by: that step), spread out the same way (made) and as they are (real).
void spreadPalette(const uint16_t* hist, Box* box, const float* lo, const float* hi, const float* by, uint8_t* made,
                   uint8_t* real) {
    addEdges(hist, made, palette(hist, box, made, 216));
    // As the file will have them, so that nothing is lost in the rounding.
    for (int i = 0; i < 768; i++) {
        const int k = i % 3;
        real[i] = (uint8_t)clamp((int)((lo[k] + (made[i] - 24) * (hi[k] - lo[k]) / 207) * 255 + 0.5f));
        made[i] = (uint8_t)clamp((int)((real[i] / 255.0f - lo[k]) * by[k] + 24.5f));
    }
}

// Floyd and Steinberg's dithering, turning at each row. The nearest colour for
// each of the 32768 is found once, when first met (near: 0xFFFF until then).
struct Dither {
    const uint8_t* pal;
    int n, w, y;
    uint16_t* near;
    int16_t* err[2];  // (w + 2) * 3 each
};
void ditherInit(Dither& d, const uint8_t* pal, int n, int w, uint16_t* near, int16_t* err) {
    d.pal = pal;
    d.n = n;
    d.w = w;
    d.y = 0;
    d.near = near;
    d.err[0] = err;
    d.err[1] = err + (w + 2) * 3;
    memset(near, 0xFF, kCells * 2);
    memset(err, 0, (w + 2) * 3 * 2 * sizeof(int16_t));
}
const uint32_t kDitherErr = (960 + 2) * 3 * 2 * 2;

void ditherRow(Dither& d, const uint8_t* rgb, uint8_t* out) {
    int16_t *now = d.err[d.y & 1], *next = d.err[~d.y & 1];
    memset(next, 0, (d.w + 2) * 3 * sizeof(int16_t));
    const int dir = d.y & 1 ? -1 : 1;
    for (int k = 0, x = dir > 0 ? 0 : d.w - 1; k < d.w; k++, x += dir) {
        int v[3];
        for (int i = 0; i < 3; i++) v[i] = clamp(rgb[x * 3 + i] + (now[(x + 1) * 3 + i] + 8) / 16);
        uint16_t& c = d.near[cellOf(v[0], v[1], v[2])];
        if (c == 0xFFFF) c = (uint16_t)nearest(d.pal, d.n, (v[0] & ~7) | 4, (v[1] & ~7) | 4, (v[2] & ~7) | 4);
        out[x] = (uint8_t)c;
        for (int i = 0; i < 3; i++) {
            const int e = v[i] - d.pal[c * 3 + i];
            now[(x + 1 + dir) * 3 + i] = (int16_t)(now[(x + 1 + dir) * 3 + i] + e * 7);
            next[(x + 1 - dir) * 3 + i] = (int16_t)(next[(x + 1 - dir) * 3 + i] + e * 3);
            next[(x + 1) * 3 + i] = (int16_t)(next[(x + 1) * 3 + i] + e * 5);
            next[(x + 1 + dir) * 3 + i] = (int16_t)(next[(x + 1 + dir) * 3 + i] + e);
        }
    }
    d.y++;
}

bool putHead(const HomeOut& o, uint32_t at, uint32_t w, uint32_t h, const uint8_t* pal) {
    uint8_t b[16 + 1024];
    header(b, w, h);
    for (int i = 0; i < 256; i++) {
        memcpy(b + 16 + i * 4, pal + i * 3, 3);
        b[16 + i * 4 + 3] = 255;
    }
    return put(o, at, b, sizeof(b));
}

struct Idle {
    int (*fn)(void*);
    void* arg;
    bool stop() { return fn && fn(arg) < 0; }
};

// The small copy, from the big one just written: each pixel the middle of
// four, in the same colours (named: as the file has them).
int makeSmall(const HomeOut& o, const uint8_t* pal, const uint8_t* named, uint8_t* work, Idle idle) {
    uint16_t* near = (uint16_t*)work;
    int16_t* err = (int16_t*)(work + kCells * 2);
    uint8_t *two = (uint8_t*)err + kDitherErr, *rgb = two + kW * 2, *out = rgb + kW / 2 * 3;
    Dither d;
    ditherInit(d, pal, 256, kW / 2, near, err);
    if (!putHead(o, kSmallAt, kW / 2, kH / 2, named)) return -4;
    for (int y = 0; y < kH / 2; y++) {
        if (idle.stop()) return -5;
        if (o.read(o.ctx, kHead + kPal + y * 2 * kW, two, kW * 2) != kW * 2) return -4;
        for (int x = 0; x < kW / 2; x++) {
            const uint8_t *a = pal + two[x * 2] * 3, *b = pal + two[x * 2 + 1] * 3, *c = pal + two[kW + x * 2] * 3,
                          *e = pal + two[kW + x * 2 + 1] * 3;
            for (int i = 0; i < 3; i++) rgb[x * 3 + i] = (uint8_t)((a[i] + b[i] + c[i] + e[i] + 2) / 4);
        }
        ditherRow(d, rgb, out);
        if (!put(o, kSmallAt + kHead + kPal + y * (kW / 2), out, kW / 2)) return -4;
    }
    return 0;
}

}  // namespace

namespace {

// Every row of one of app.db's tables, a consistent whole: 0 all seen, the
// RowFn's answer, or -1.
int readTable(const HomeFile& db, const char* name, uint8_t* work, RowFn fn, void* arg) {
    uint8_t h[100];
    if (!readAll(db, 0, h, 100) || memcmp(h, "SQLite format 3", 16)) return -1;
    Db d;
    d.f = &db;
    d.page = work;
    d.size = be16(h + 16);
    d.usable = d.size - h[20];
    d.pages = be32(h + 28);
    d.held = 0;
    d.budget = 400;
    // UTF-8, and a page the working memory holds (Sony's are 4096). A
    // write-ahead log (2) would keep the newest rows elsewhere; Sony uses none.
    if (d.size < 512 || d.size > kHomeDbWork || (d.size & (d.size - 1)) || h[20] > 32 || h[18] != 1 || h[19] != 1 ||
        be32(h + 56) != 1 || d.pages > 0x7FFFFFFF / d.size)
        return -1;
    Table t = {name, 0};
    if (walk(d, 1, 0, findTable, &t) != 1) return -1;
    const int r = walk(d, t.root, 0, fn, arg);
    // Written while it was read? Its change counter says.
    uint8_t again[4];
    if (r < 0 || !readAll(db, 24, again, 4) || memcmp(again, h + 24, 4)) return -1;
    return r;
}

struct Titled {
    const char* theme;
    char* package;  // NULL: not asked for
    int packageRoom;
    int language;
    uint16_t* title;
    int room, n;
};
int titleRow(const Col* c, int n, void* arg) {  // id, 3 files, contentVer, lastModifiedTime, size, type, titleDefault, ...
    Titled& t = *(Titled*)arg;
    // Its folder is its id: ux0:theme/<content id> or ux0:customtheme/<name>.
    static const char kStore[] = "ux0:theme/", kUnlocked[] = "ur0:shell/theme";
    if (n < 9 || c[0].type < 13 || !(c[0].type & 1) || !c[0].len) return 0;
    for (uint32_t i = 0; i < c[0].len; i++)
        if (!t.theme[i] || (uint8_t)t.theme[i] != c[0].data[i]) return 0;
    if (t.theme[c[0].len]) return 0;
    if (t.package && c[1].type >= 13 && (c[1].type & 1) && c[1].len) {
        // A file in that folder, or a whole path. (An overlong one: none.)
        bool whole = false;
        for (uint32_t i = 0; i < c[1].len; i++) whole = whole || c[1].data[i] == ':';
        const bool store = c[0].len > sizeof(kStore) - 1 && !memcmp(t.theme, kStore, sizeof(kStore) - 1);
        const uint32_t folder = store ? sizeof(kUnlocked) - 1 : c[0].len, dir = whole ? 0 : folder + 1;
        if (dir + c[1].len < (uint32_t)t.packageRoom) {
            if (dir) {
                memcpy(t.package, store ? kUnlocked : t.theme, folder);
                t.package[folder] = '/';
            }
            memcpy(t.package + dir, c[1].data, c[1].len);
            t.package[dir + c[1].len] = 0;
        }
    }
    const int own = 10 + t.language * 2;  // title0, provider0, title1, ...
    for (int k = t.language >= 0 && own < n ? own : 8;; k = 8) {
        if (c[k].type >= 12 && !(c[k].type & 1) && c[k].len >= 2) {  // UTF-16, no end
            const int most = (int)(c[k].len / 2), len = most < t.room ? most : t.room - 1;
            t.n = 0;
            for (int i = 0; i < len; i++) {
                const uint16_t v = (uint16_t)(c[k].data[i * 2] | c[k].data[i * 2 + 1] << 8);
                if (!v) break;
                t.title[t.n++] = v < 0x20 ? 0x20 : v;
            }
            t.title[t.n] = 0;
            if (t.n) return 1;
        }
        if (k == 8) return 1;
    }
}

}  // namespace

int homeReadPage(const HomeFile& db, int pageNo, uint8_t* work, HomePage* page) {
    memset(page, 0, sizeof(*page));
    page->wave = -1;
    Wanted w = {pageNo, page};
    return readTable(db, "tbl_appinfo_page", work, findRow, &w);
}

int homeReadTitle(const HomeFile& db, const char* theme, int language, uint8_t* work, uint16_t* title, int room, char* package,
                  int packageRoom) {
    Titled t = {theme, package, packageRoom, language, title, room, 0};
    title[0] = 0;
    if (package) package[0] = 0;
    const int r = readTable(db, "tbl_theme", work, titleRow, &t);
    return r < 0 ? r : t.n;
}

int homeMake(const HomeFile& in, const HomePage&, const HomeOut& out, uint8_t* work, int (*idleFn)(void*), void* arg) {
    // The working memory: reading, fitting, then what 256 colours need.
    static_assert(kReadWork + kFitWork + kCells * 2 + kDitherErr + 960 * 4 + 256 * sizeof(Box) <= kHomeMakeWork, "work");
    static_assert(kMaxSide / 4 * 16 <= kReadWork, "blocks");
    uint8_t* mem = (uint8_t*)(((uintptr_t)work + 15) & ~(uintptr_t)15);
    uint8_t *reading = mem, *fitting = mem + kReadWork, *rest = fitting + ((kFitWork + 15) & ~15u);
    Idle idle = {idleFn, arg};
    uint8_t pal[768];
    Picture p;
    int r = openPicture(p, in, pal, reading);
    if (r < 0) return r;
    Out t = {&out, 0};
    const bool own = p.png && (p.type == 0 || p.type == 3);
    if (own && p.w == (uint32_t)kW && p.h == (uint32_t)kPicH) {  // its own colours, its own size: as it is
        if (!putHead(out, 0, kW, kH, pal)) return -4;
        for (int y = 0; y < kPicH; y++) {
            if (idle.stop()) return -5;
            if (!pngRow(p)) return -3;
            for (int x = 0; x < kW; x++) fitting[x] = (uint8_t)pngIndex(p, x);
            if (!putRow(t, fitting)) return -4;
        }
        return makeSmall(out, pal, pal, rest, idle);
    }
    return kHomeConvert;
}

namespace {
// The picture's rows for the photos' converter, from the top again for each of its times through.
struct Converting {
    const HomeFile* in;
    const HomePage* page;
    const HomeOut* out;
    uint8_t *reading, *fitting, *rgb;
    Idle idle;
    Picture p;
    Fit f;
    uint8_t pal[768];
    int last, rc;  // the row before; why it stopped

    static bool read(void* ctx, int y, uint32_t* to) {
        Converting& c = *(Converting*)ctx;
        if (c.idle.stop()) return c.rc = -5, false;
        if (y < c.last) {
            c.rc = openPicture(c.p, *c.in, c.pal, c.reading);
            if (c.rc < 0) return false;
            fitInit(c.f, c.p, c.pal, *c.page, c.fitting);
        }
        c.last = y;
        // Under the status bar, all of it; its first row again behind the bar.
        if (!fitRow(c.f, y < kBar ? 0 : y - kBar, c.rgb)) return c.rc = -3, false;
        for (int x = 0; x < kW; x++) to[x] = c.rgb[x * 3] | (uint32_t)c.rgb[x * 3 + 1] << 8 | (uint32_t)c.rgb[x * 3 + 2] << 16;
        return true;
    }
    static bool write(void* ctx, uint32_t at, const void* from, uint32_t n) {
        Converting& c = *(Converting*)ctx;
        if (!put(*c.out, at, from, n)) return c.rc = -4, false;
        return true;
    }
};
}  // namespace

int homeConvert(const HomeFile& in, const HomePage& page, const HomeOut& out, uint8_t* work, int (*idleFn)(void*), void* arg) {
    static_assert(16 + kPictureWork + kReadWork + 16 + kFitWork + kW * 3 + sizeof(Converting) + 16 <= kHomeConvertWork, "work");
    uint8_t* const mem = (uint8_t*)(((uintptr_t)work + 15) & ~(uintptr_t)15);
    uint8_t* const reading = mem + kPictureWork;
    Converting& c = *(Converting*)(reading + ((kReadWork + 15) & ~15u));
    c.in = &in;
    c.page = &page;
    c.out = &out;
    c.reading = reading;
    c.fitting = (uint8_t*)&c + ((sizeof(Converting) + 15) & ~15u);
    c.rgb = c.fitting + kFitWork;
    c.idle = {idleFn, arg};
    c.last = kH;  // the first row opens it
    c.rc = 0;
    const PictureRows rows = {Converting::read, Converting::write, &c};
    return makePicture(rows, mem) ? 0 : c.rc;
}

int homeMakeWave(int type, const HomeOut& out, uint8_t* work, int (*idleFn)(void*), void* arg) {
    static_assert(16 + kWaveWork + kCells * 2 + kDitherErr + kW * 3 * sizeof(float) + kW * 4 + 256 * sizeof(Box) <= kHomeWaveWork, "work");
    if (type < 0 || type >= kWaveCount) return -2;
    uint8_t *mem = (uint8_t*)(((uintptr_t)work + 15) & ~(uintptr_t)15), *rest = mem + kWaveWork;
    uint16_t* hist = (uint16_t*)rest;
    float* px = (float*)(rest + kCells * 2 + kDitherErr);
    uint8_t *rgb = (uint8_t*)(px + kW * 3), *row = rgb + kW * 3;
    Idle idle = {idleFn, arg};
    Wave* wave = waveSetUp(type, mem, idleFn, arg);
    if (!wave) return -5;
    // How far each of red, green and blue goes, then the colours there are:
    // every fourth row says enough. From here on 24 to 231 is that range: past
    // it is room for what the dithering carries over, or shades would shift.
    float lo[3] = {1, 1, 1}, hi[3] = {0, 0, 0}, by[3] = {0, 0, 0};
    memset(hist, 0, kCells * 2);
    uint8_t made[768], real[768];
    for (int pass = 0; pass < 3; pass++) {
        Dither d;
        if (pass == 1)
            for (int i = 0; i < 3; i++) by[i] = hi[i] > lo[i] ? 207 / (hi[i] - lo[i]) : 0;
        if (pass == 2) {
            spreadPalette(hist, (Box*)(row + kW), lo, hi, by, made, real);
            if (!putHead(out, 0, kW, kH, real)) return -4;
            ditherInit(d, made, 256, kW, hist, (int16_t*)(rest + kCells * 2));
        }
        for (int y = 0; y < kH; y += pass < 2 ? 4 : 1) {
            if (idle.stop()) return -5;
            waveRow(wave, y, px);
            for (int i = 0; i < kW * 3; i++) {
                const int k = i % 3;
                if (pass) rgb[i] = (uint8_t)clamp((int)((px[i] - lo[k]) * by[k] + 24.5f));
                else if (px[i] < lo[k]) lo[k] = px[i];
                if (!pass && px[i] > hi[k]) hi[k] = px[i];
            }
            if (pass == 1)
                for (int x = 0; x < kW; x++) {
                    uint16_t& c = hist[cellOf(rgb[x * 3], rgb[x * 3 + 1], rgb[x * 3 + 2])];
                    if (c < 0xFFFF) c++;
                }
            if (pass < 2) continue;
            ditherRow(d, rgb, row);
            if (!put(out, kHead + kPal + y * kW, row, kW)) return -4;
        }
    }
    return makeSmall(out, made, real, rest, idle);
}

// ── Small pictures ──────────────────────────────────────────────────────────

namespace {

const int kTw = kThumbW, kTh = kThumbH;
// First what a source is read in, then its pixels.
const uint32_t kThumbSource = 16 + kWaveWork + kTw * 2 * 3 * sizeof(float);
static_assert(kThumbSource + kTw * kTh * 3 * sizeof(float) + 32 <= kThumbWork, "work");

uint8_t* aligned(uint8_t* p) { return (uint8_t*)(((uintptr_t)p + 15) & ~(uintptr_t)15); }
float* thumbPixels(uint8_t* work) { return (float*)aligned(work + kThumbSource); }

// The pixels as they are.
int thumbFull(uint8_t* work, uint8_t* out, SmallSize to) {
    const float* px = thumbPixels(work);
    const int line = (to.w + 7) & ~7;
    for (int y = 0; y < to.h; y++)
        for (int x = 0; x < line; x++, out += 4) {
            const float* const p = px + (y * to.w + (x < to.w ? x : to.w - 1)) * 3;
            for (int k = 0; k < 3; k++) out[k] = (uint8_t)clamp((int)(p[k] * 255 + 0.5f));
            out[3] = 255;
        }
    return 0;
}

// Row s of a piece of w x h into every row of the small picture that covers any
// of it, each pixel there the middle of what it covers.
void addRow(float* px, SmallSize to, const uint8_t* rgb, uint32_t w, uint32_t s, uint32_t h) {
    const uint32_t tw = to.w, th = to.h;
    for (uint32_t ty = s * th / h; ty < th; ty++) {
        const uint32_t from = ty * h / th, end = ((ty + 1) * h + th - 1) / th;
        if (from > s) break;
        if (s >= end) continue;
        float* row = px + ty * tw * 3;
        for (uint32_t x = 0; x < tw; x++) {
            const uint32_t a = x * w / tw, b = ((x + 1) * w + tw - 1) / tw;
            uint32_t sum[3] = {0, 0, 0};
            for (uint32_t q = a; q < b; q++)
                for (int k = 0; k < 3; k++) sum[k] += rgb[q * 3 + k];
            for (int k = 0; k < 3; k++) row[x * 3 + k] += sum[k] / (255.0f * (b - a) * (end - from));
        }
    }
}

}  // namespace

int thumbImage(const HomeFile& file, uint8_t* out, uint8_t* work, int (*idleFn)(void*), void* arg, SmallSize to, bool bar) {
    const uint32_t tw = to.w, th = to.h;
    if (to.w < 1 || to.h < 1 || to.w > kTw || to.h > kTh) return -2;
    static_assert(kReadWork + kMaxSide * 3 + 16 <= kThumbSource, "reading");
    uint8_t *mem = aligned(work), *rgb = mem + kReadWork, pal[768];
    Picture p;
    const int r = openPicture(p, file, pal, mem);
    if (r < 0) return r;
    // The middle of it, as wide or as high as it goes in this shape.
    // Under the status bar as the wallpaper's converter has it: one in a theme's shape
    // whole below the bar, of any other what is below it.
    const uint32_t above = bar && themeShape(p.w, p.h) ? (p.h * kPictureBar + (kH - kPictureBar) / 2) / (kH - kPictureBar) : 0;
    uint32_t w = p.w, h = p.h + above;
    if (w * th > h * tw) w = h * tw / th;
    else h = w * th / tw;
    if (!w) w = 1;
    if (!h) h = 1;
    const uint32_t x0 = (p.w - w) / 2, y0 = (p.h + above - h) / 2, dark = bar ? y0 + h * kPictureBar / kH : 0;
    Idle idle = {idleFn, arg};
    float* px = thumbPixels(work);
    memset(px, 0, tw * th * 3 * sizeof(float));
    for (uint32_t y = 0; y < y0 + h; y++) {
        if (!(y & 7) && idle.stop()) return -5;
        if (y >= above && !nextRow(p, pal, rgb)) return -3;
        if (y < y0 || y < above || y < dark) continue;  // (black there)
        addRow(px, to, rgb + x0 * 3, w, y - y0, h);
    }
    return thumbFull(work, out, to);
}

int thumbPhoto(const HomeFile& file, uint8_t* out, uint8_t* work, int (*idleFn)(void*), void* arg, SmallSize to, bool bar) {
    if (to.w < 1 || to.h < 1 || to.w > kTw || to.h > kTh) return -2;
    uint8_t *pal = aligned(work), *row = pal + kPal, *rgb = row + kW, head[kHead], want[kHead];
    header(want, kW, kH);
    if (!readAll(file, 0, head, kHead) || !readAll(file, kHead, pal, kPal)) return -1;
    // How wide it is shown (own_picture.h): the screen's 960 are the middle of that.
    const uint32_t shown = head[6] | head[7] << 8;
    head[6] = head[7] = 0;
    if (memcmp(head, want, kHead) || (shown && (shown < (uint32_t)kW || shown > 4096))) return -2;
    const uint32_t w = shown ? (uint32_t)kW * kW / shown : (uint32_t)kW;
    const uint32_t x0 = (kW - w) / 2;
    Idle idle = {idleFn, arg};
    float* px = thumbPixels(work);
    memset(px, 0, to.w * to.h * 3 * sizeof(float));
    for (uint32_t y = bar ? kPictureBar : 0; y < (uint32_t)kH; y++) {  // (black above)
        if (!(y & 7) && idle.stop()) return -5;
        if (!readAll(file, kHead + kPal + y * kW, row, kW)) return -1;
        for (int x = 0; x < kW; x++) memcpy(rgb + x * 3, pal + row[x] * 4, 3);
        addRow(px, to, rgb + x0 * 3, w, y, kH);
    }
    return thumbFull(work, out, to);
}

int thumbSmaller(const uint8_t* made, SmallSize is, bool palette, uint8_t* out, uint8_t* work, int (*idleFn)(void*), void* arg, SmallSize to) {
    if (to.w < 1 || to.h < 1 || to.w > is.w || to.h > is.h || to.w > kTw || to.h > kTh || is.w > kW || is.h > kH) return -2;
    uint8_t* const rgb = aligned(work);
    uint32_t w = is.w, h = is.h;
    if (w * to.h > h * to.w) w = h * to.w / to.h;
    else h = w * to.h / to.w;
    const uint32_t x0 = (is.w - w) / 2, y0 = (is.h - h) / 2, line = (is.w + 7) & ~7;
    Idle idle = {idleFn, arg};
    float* px = thumbPixels(work);
    memset(px, 0, to.w * to.h * 3 * sizeof(float));
    for (uint32_t y = 0; y < h; y++) {
        if (!(y & 7) && idle.stop()) return -5;
        const uint32_t at = (y0 + y) * line + x0;
        for (uint32_t x = 0; x < w; x++) memcpy(rgb + x * 3, made + (palette ? made[kPal + at + x] : at + x) * 4, 3);
        addRow(px, to, rgb, w, y, h);
    }
    return thumbFull(work, out, to);
}

int thumbWave(int wave, uint8_t* out, uint8_t* work, int (*idleFn)(void*), void* arg) {
    if (wave < 0 || wave >= kWaveCount) return -2;
    uint8_t* mem = aligned(work);
    Wave* w = waveSetUp(wave, mem, idleFn, arg, kTw * 2, kTh * 2);
    if (!w) return -5;
    Idle idle = {idleFn, arg};
    float *row = (float*)(mem + kWaveWork), *px = thumbPixels(work);
    memset(px, 0, kTw * kTh * 3 * sizeof(float));
    for (int y = 0; y < kTh * 2; y++) {  // each pixel the middle of four
        if (idle.stop()) return -5;
        waveRow(w, y, row);
        float* to = px + y / 2 * kTw * 3;
        for (int i = 0; i < kTw * 2 * 3; i++) to[i / 6 * 3 + i % 3] += row[i] * 0.25f;
    }
    return thumbFull(work, out, {kTw, kTh});
}

namespace {

// A word of a resource file's string table, its end included.
bool wordAt(const uint8_t* strs, uint32_t size, uint32_t at, const char* word) {
    uint32_t n = 1;  // (no strlen in SceShell)
    while (word[n - 1]) n++;
    return n <= size && at <= size - n && !memcmp(strs + at, word, n);
}

struct Packed {
    uint32_t at, size;  // where in the file
    uint32_t whole;     // its size unpacked, 0 when it isn't packed
};

// A texture's data in a resource file: its tree of elements, each with its
// attributes (name, type, two numbers), then the tables they point into.
bool findTexture(const uint8_t* d, uint32_t size, uint32_t id, Packed* out) {
    if (size < 80 || memcmp(d, "RCOF", 4)) return false;
    uint32_t t[18];
    for (int i = 0; i < 18; i++) t[i] = le32(d + 8 + i * 4);
    const uint32_t tree = t[0], treeN = t[1], ints = t[4], intN = t[5], strs = t[6], strN = t[7], files = t[16], fileN = t[17];
    if (tree > size || treeN > size - tree || ints > size || intN > size - ints || strs > size || strN > size - strs ||
        files > size || fileN > size - files)
        return false;
    for (uint32_t o = 0; treeN >= 28 && o <= treeN - 28;) {
        const uint8_t* e = d + tree + o;
        const uint32_t n = le32(e + 4);
        if (n > (treeN - o - 28) / 16) return false;
        const bool texture = wordAt(d + strs, strN, le32(e), "texture");
        bool mine = false, zlib = false;
        uint32_t from = 0, bytes = 0, whole = 0;
        for (uint32_t i = 0; texture && i < n; i++) {
            const uint8_t* a = e + 28 + i * 16;
            const uint32_t name = le32(a), type = le32(a + 4), x = le32(a + 8), y = le32(a + 12);
            if ((type == 11 || type == 12) && wordAt(d + strs, strN, name, "id"))
                mine = intN >= 8 && x <= intN - 8 && le32(d + ints + x + 4) == id;
            else if (type == 8 && wordAt(d + strs, strN, name, "src")) from = x, bytes = y;
            else if (type == 1 && wordAt(d + strs, strN, name, "origsize")) whole = x;
            else if (type == 3 && wordAt(d + strs, strN, name, "compress")) zlib = wordAt(d + strs, strN, x, "on");
        }
        if (mine) {
            if (from > fileN || bytes > fileN - from || (zlib && !whole)) return false;
            out->at = files + from;
            out->size = bytes;
            out->whole = zlib ? whole : 0;
            return true;
        }
        o += 28 + n * 16;
    }
    return false;
}

struct Gim {  // Sony's pictures: here a byte a pixel and 256 colours of 4 bytes
    const uint8_t *px, *pal;
    int w, h, line;
    bool blocks;  // in blocks 16 across and 8 down, or row by row
};
bool openGim(const uint8_t* d, uint32_t size, Gim* g) {
    if (size < 64 || memcmp(d, "MIG.00.1PSP", 11)) return false;
    memset(g, 0, sizeof(*g));
    // Blocks: 2 the root and 3 a picture, with others inside; 4 pixels, 5 colours.
    for (uint32_t o = 16; o <= size - 16;) {
        const uint32_t kind = le16(d + o), n = le32(d + o + 4), data = le32(d + o + 12);
        if (n < 16 || n > size - o) return false;
        if (kind == 2 || kind == 3) {
            o += 16;
            continue;
        }
        if ((kind == 4 || kind == 5) && data == 16 && n >= 16 + 48) {
            const uint8_t* h = d + o + 16;
            const uint32_t format = le16(h + 4), order = le16(h + 6), w = le16(h + 8), ht = le16(h + 10), at = le32(h + 28);
            if (at > n - 16) return false;
            const uint32_t room = n - 16 - at;
            if (kind == 5) {
                if (format != 3 || w < 256 || room < 1024) return false;
                g->pal = h + at;
            } else {
                const uint32_t line = (w + 15) & ~15u, rows = order ? (ht + 7) & ~7u : ht;
                if (format != 5 || order > 1 || !w || !ht || w > 1024 || ht > 1024 || room / line < rows) return false;
                g->px = h + at;
                g->w = w;
                g->h = ht;
                g->line = line;
                g->blocks = order == 1;
            }
        }
        o += n;
    }
    return g->px && g->pal;
}

}  // namespace

int smallTexture(const HomeFile& rco, uint32_t size, uint32_t id, uint8_t* out, SmallSize* is, uint8_t* work) {
    uint8_t* file = aligned(work);
    const uint32_t room = kThumbWork - 16;
    Packed t;
    if (size > room || !readAll(rco, 0, file, size)) return -1;
    if (!findTexture(file, size, id, &t)) return -2;
    const uint8_t* gim = file + t.at;
    uint32_t n = t.size;
    if (t.whole) {
        uint8_t* to = aligned(file + size);
        const uint32_t used = (uint32_t)(to - file);
        if (used > room || t.whole > room - used) return -2;
        static struct uzlib_uncomp z;
        memset(&z, 0, sizeof(z));
        uzlib_uncompress_init(&z, NULL, 0);
        if (t.size < 6 || (gim[0] & 15) != 8 || (gim[1] & 32) || (gim[0] << 8 | gim[1]) % 31) return -3;  // zlib's head
        z.source = gim + 2;
        z.source_limit = gim + t.size;
        z.dest_start = z.dest = to;
        z.dest_limit = to + t.whole;
        const int r = uzlib_uncompress(&z);
        if ((r != TINF_OK && r != TINF_DONE) || z.dest != to + t.whole) return -3;
        gim = to;
        n = t.whole;
    }
    return smallGim(gim, n, out, kSmallRoom, is);
}

int thumbTexture(const HomeFile& rco, uint32_t size, uint32_t id, uint8_t* out, SmallSize* is, uint8_t* work, int (*idle)(void*), void* arg) {
    static_assert(kSmallRoom <= kThumbSize, "room");
    const int r = smallTexture(rco, size, id, out, is, work);
    if (r < 0) return r;
    const SmallSize was = *is;
    if (was.w > kThumbW || was.h > kThumbH) *is = {kThumbW, kThumbH};
    return thumbSmaller(out, was, true, out, work, idle, arg, *is);
}

int smallGim(const uint8_t* gim, uint32_t n, uint8_t* out, uint32_t room, SmallSize* is) {
    Gim g;
    if (!openGim(gim, n, &g)) return -2;
    // (The GPU's rows are a multiple of eight pixels.)
    if (g.w & 7 || room < kPal || (uint32_t)(g.w * g.h) > room - kPal) return -2;
    memcpy(out, g.pal, kPal);
    for (int y = 0; y < g.h; y++)
        for (int x = 0; x < g.w; x++)
            out[kPal + y * g.w + x] = g.px[g.blocks ? y / 8 * g.line * 8 + x / 16 * 128 + (y & 7) * 16 + (x & 15) : y * g.line + x];
    is->w = g.w;
    is->h = g.h;
    return 0;
}
