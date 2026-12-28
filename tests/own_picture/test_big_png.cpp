// The reader of big PNGs (src/big_png.cpp), run on this computer: every kind of
// PNG it reads, made here with all five filters, against the picture they were
// made from; and damaged ones, which must only be refused.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "big_png.h"

typedef std::vector<uint8_t> Bytes;

static int g_wrong;
static void check(bool ok, const char* what) {
    if (!ok) g_wrong++, printf("big png: %s\n", what);
}

static int readBytes(void* ctx, uint32_t at, void* to, uint32_t n) {
    const Bytes& b = *(const Bytes*)ctx;
    if (at >= b.size()) return 0;
    if (n > b.size() - at) n = (uint32_t)(b.size() - at);
    memcpy(to, &b[at], n);
    return (int)n;
}

static void put32(Bytes& b, uint32_t v) {
    for (int i = 24; i >= 0; i -= 8) b.push_back((uint8_t)(v >> i));
}
static void chunk(Bytes& b, const char* name, const Bytes& d) {
    put32(b, (uint32_t)d.size());
    b.insert(b.end(), name, name + 4);
    b.insert(b.end(), d.begin(), d.end());
    put32(b, 0);  // (its sum isn't looked at)
}

// The picture they all are: greys, so each kind can say it.
static int shade(int x, int y, int w, int h) { return (x * 128 / w + y * 127 / h); }

static uint8_t paeth(int a, int b, int c) {
    const int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return (uint8_t)(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

static Bytes png(int w, int h, int type, int depth, int alpha) {
    const int channels = type == 2 ? 3 : type == 4 ? 2 : type == 6 ? 4 : 1;
    const int n = (w * channels * depth + 7) / 8, step = (channels * depth + 7) / 8;
    Bytes rows, last(n, 0), now(n), line;
    for (int y = 0; y < h; y++) {
        std::fill(now.begin(), now.end(), 0);
        for (int x = 0; x < w; x++) {
            const int v = shade(x, y, w, h);
            if (depth < 8) {
                const int bit = x * depth;
                now[bit / 8] = (uint8_t)(now[bit / 8] | (v >> (8 - depth)) << (8 - depth - bit % 8));
            } else {
                for (int c = 0; c < channels; c++) {
                    const bool a = !(channels & 1) && c == channels - 1;
                    now[x * step + c * depth / 8] = (uint8_t)(a ? alpha : type == 3 ? 255 - v : v);
                }
            }
        }
        const int f = y % 5;
        rows.push_back((uint8_t)f);
        for (int i = 0; i < n; i++) {
            const int a = i >= step ? now[i - step] : 0, b = last[i], c = i >= step ? last[i - step] : 0;
            rows.push_back((uint8_t)(now[i] - (f == 0 ? 0 : f == 1 ? a : f == 2 ? b : f == 3 ? (a + b) / 2 : paeth(a, b, c))));
        }
        last = now;
    }
    Bytes z = {0x78, 0x01};  // in blocks that aren't packed
    for (size_t at = 0; at < rows.size();) {
        const size_t k = rows.size() - at < 65535 ? rows.size() - at : 65535;
        z.push_back(at + k == rows.size());
        z.push_back((uint8_t)k), z.push_back((uint8_t)(k >> 8)), z.push_back((uint8_t)~k), z.push_back((uint8_t)(~k >> 8));
        z.insert(z.end(), rows.begin() + (long)at, rows.begin() + (long)(at + k));
        at += k;
    }
    put32(z, 0);
    Bytes b = {0x89, 'P', 'N', 'G', 13, 10, 26, 10}, head;
    put32(head, (uint32_t)w), put32(head, (uint32_t)h);
    for (int v : {depth, type, 0, 0, 0}) head.push_back((uint8_t)v);
    chunk(b, "IHDR", head);
    if (type == 3) {
        Bytes colours, clear;
        for (int i = 0; i < 256; i++) {  // (their numbers go the other way)
            for (int j = 0; j < 3; j++) colours.push_back((uint8_t)(255 - i));
            clear.push_back((uint8_t)alpha);
        }
        chunk(b, "PLTE", colours);
        chunk(b, "tRNS", clear);
    }
    chunk(b, "tEXt", Bytes(50, 'x'));
    for (size_t at = 0; at < z.size(); at += 70001)
        chunk(b, "IDAT", Bytes(z.begin() + (long)at, z.begin() + (long)(at + 70001 < z.size() ? at + 70001 : z.size())));
    chunk(b, "IEND", Bytes());
    return b;
}

static bool readIt(const Bytes& b, Bytes& out) {
    Bytes copy = b;
    const PngFile f = {readBytes, &copy};
    // (on its own and no bigger, so a byte too far is seen)
    uint64_t* const o = (uint64_t*)malloc(kBigPngSize);
    uint64_t* const w = (uint64_t*)malloc(kBigPngWork);
    int width, height;
    const bool ok = bigPngSize(f, &width, &height) && bigPngRead(f, (uint8_t*)o, (uint8_t*)w);
    int atW = 0, atH = 0;
    if (ok) bigPngAt(width, height, &atW, &atH);
    if (ok) out.assign((uint8_t*)o, (uint8_t*)o + atW * atH * 4);
    free(o);
    free(w);
    return ok;
}

int main() {
    static const struct {
        int w, h, type, depth, alpha;
    } k[] = {{1920, 1080, 3, 8, 255}, {1920, 1080, 3, 8, 128}, {3840, 2160, 2, 8, 255}, {1080, 1920, 6, 8, 100}, {960, 544, 6, 8, 255},
             {2000, 700, 0, 4, 255},  {1500, 900, 0, 1, 255},  {1300, 1500, 4, 8, 200}, {1200, 1000, 2, 16, 255}, {1100, 1100, 6, 16, 50},
             {16384, 544, 0, 8, 255}, {960, 5000, 0, 8, 255},   {1920, 1024, 3, 8, 255}, {1920, 1024, 2, 8, 255}, {3840, 2048, 6, 8, 255}, {1500, 800, 2, 8, 255}, {2560, 1080, 2, 8, 255}};
    Bytes out;
    for (auto& p : k) {
        const Bytes b = png(p.w, p.h, p.type, p.depth, p.alpha);
        char what[96];
        snprintf(what, sizeof(what), "%d x %d, kind %d, %d bits: not read", p.w, p.h, p.type, p.depth);
        if (!readIt(b, out)) {
            check(false, what);
            continue;
        }
        // All of one in a theme's shape or up to 1440 wide at 544 high, the middle of any other.
        int W, H;
        bigPngAt(p.w, p.h, &W, &H);
        const bool theme = p.w * 512 == p.h * 960, whole = !theme && p.w * 544. / p.h >= 962 && p.w * 544. / p.h <= 1440;
        check(H == (theme ? 512 : 544) && (whole ? fabs(W - p.w * 544. / p.h) <= 1.5 && !(W & 1) : W == 960), "read at another size");
        const double sx = theme || whole ? p.w / (double)W : fmin(p.w / 960., p.h / 544.), sy = theme || whole ? p.h / (double)H : sx;
        const double left = (p.w - W * sx) / 2, up = (p.h - H * sy) / 2;
        double worst = 0;
        // (one or four bits a pixel: what it is on average, over 32 x 32)
        const int by = p.depth < 8 ? 32 : 1;
        for (int y = 0; y + by <= H; y += by == 1 ? 7 : 32)
            for (int x = 0; x + by <= W; x += by == 1 ? 11 : 32) {
                double got = 0, is = 0;
                for (int j = 0; j < by; j++)
                    for (int i = 0; i < by; i++) {
                        got += out[(size_t)((y + j) * W + x + i) * 4];
                        double v = shade((int)(left + (x + i + .5) * sx), (int)(up + (y + j + .5) * sy), p.w, p.h);
                        if (p.depth < 8) v = ((int)v >> (8 - p.depth)) * 255 / ((1 << p.depth) - 1);
                        is += v * p.alpha / 255;
                    }
                worst = fmax(worst, fabs(got - is) / (by * by));
            }
        snprintf(what, sizeof(what), "%d x %d, kind %d, %d bits: %.2f off", p.w, p.h, p.type, p.depth, worst);
        check(worst < (p.depth < 8 ? 8 : 2.5), what);
    }
    check(!readIt(png(900, 700, 2, 8, 255), out), "one narrower than the screen isn't refused");
    Bytes b = png(1000, 600, 6, 8, 255);
    b[28] = 1;
    check(!readIt(b, out), "an interlaced one isn't refused");
    srand(1);
    const Bytes good = png(1100, 700, 3, 8, 200);
    for (int i = 0; i < 300; i++) {
        b = good;
        for (int j = rand() % 6; j >= 0; j--) b[(size_t)rand() % (rand() % 2 ? 2000 : b.size())] = (uint8_t)rand();
        if (rand() % 3 == 0) b.resize((size_t)rand() % b.size());
        readIt(b, out);
    }
    if (!g_wrong) printf("big png: all %d kinds read, 300 damaged ones no harm\n", (int)(sizeof(k) / sizeof(k[0])));
    return g_wrong != 0;
}
