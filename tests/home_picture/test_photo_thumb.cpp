// Image's small picture on the Peel Background page (thumbPhoto), run on this computer:
// of the files made of a picked picture (src/picture_p8.cpp), it is the middle of the
// picture in the screen's shape, made smaller smoothly, as Sony's own page has it. Before
// it was the peel's small copy, whose top rows are the first one again for a theme's
// shape, and that showed. And files cut short or of another kind are refused.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "home_picture_read.h"
#include "own_picture.h"
#include "picture_p8.h"

typedef std::vector<uint8_t> Bytes;
static int g_wrong;
static void check(bool ok, const char* what) {
    if (!ok) g_wrong++, printf("photo thumb: %s\n", what);
}
static int readBytes(void* ctx, uint32_t at, void* to, uint32_t n) {
    const Bytes& b = *(const Bytes*)ctx;
    if (at >= b.size()) return 0;
    n = std::min(n, (uint32_t)(b.size() - at));
    memcpy(to, &b[at], n);
    return (int)n;
}
const SmallSize kSmall = {226, 128};
const int kLine = (226 + 7) & ~7;

static Bytes fileOf(const Bytes& rgba, int w, int h, int shown) {
    std::vector<uint32_t> o(kOwnPictureSize / 4), work(kPictureWork / 4);
    const RgbaPicture p = {rgba.data(), w, h, w * 4, 1};
    check(makeOwnPicture(p, (uint8_t*)o.data(), work.data(), shown), "not made");
    return Bytes((uint8_t*)o.data(), (uint8_t*)o.data() + kOwnPictureSize);
}
static int thumb(Bytes& file, Bytes& out) {
    static std::vector<uint32_t> work(kThumbWork / 4);
    out.assign(kLine * kSmall.h * 4, 0);
    return thumbPhoto({readBytes, &file}, out.data(), (uint8_t*)work.data(), NULL, NULL, kSmall);
}
static const uint8_t* at(const Bytes& t, int x, int y) { return &t[(y * kLine + x) * 4]; }

// Lines and rings, as the picture it was seen with.
static Bytes rings(int w, int h) {
    Bytes b((size_t)w * h * 4, 255);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const double k = 512. / h, dx = (x + .5 - w / 2.) * k, dy = (y + .5 - h / 2.) * k, r = std::hypot(dx, dy);
            const bool line = std::fabs(dx) < 2 || std::fabs(dy) < 2 || std::fabs(std::remainder(r, 80)) < 2;
            const uint8_t c[3] = {(uint8_t)(line ? 255 : 120), (uint8_t)(line ? 255 : 30), (uint8_t)(line ? 255 : 30 + x * 60 / w)};
            memcpy(&b[((size_t)y * w + x) * 4], c, 3);
        }
    return b;
}

int main(int argc, char** argv) {
    if (argc == 5) {  // a real one, to look at: raw RGBA in, its size, the small picture out
        const int w = atoi(argv[2]), h = atoi(argv[3]);
        Bytes b((size_t)w * h * 4), t;
        FILE* f = fopen(argv[1], "rb");
        if (!f || fread(b.data(), 1, b.size(), f) != b.size()) return 2;
        fclose(f);
        Bytes file = fileOf(b, w, h, wholeWidth(w, h));
        if (thumb(file, t)) return 2;
        f = fopen(argv[4], "wb");
        for (int y = 0; f && y < kSmall.h; y++)
            for (int x = 0; x < kSmall.w; x++) fwrite(at(t, x, y), 1, 3, f);
        return f && !fclose(f) ? 0 : 2;
    }
    static const int kSizes[][2] = {{960, 512}, {960, 544}, {1920, 1080}, {2340, 1080}, {960, 1200}, {1440, 544}};
    for (auto& s : kSizes) {
        const int w = s[0], h = s[1], shown = wholeWidth(w, h);
        const Bytes b = rings(w, h);
        Bytes file = fileOf(b, w, h, shown), t;
        char what[96];
        snprintf(what, sizeof(what), "%d x %d: no small picture", w, h);
        check(thumb(file, t) == 0, what);
        // What it should be: the middle, each pixel the average of what it covers.
        const double cw = std::min((double)w, h * 960 / 544.), ch = std::min((double)h, w * 544 / 960.);
        double sum = 0, top = 0;
        for (int y = 0; y < kSmall.h; y++)
            for (int x = 0; x < kSmall.w; x++) {
                double want[3] = {0, 0, 0};
                for (int j = 0; j < 8; j++)
                    for (int i = 0; i < 8; i++) {
                        const int px = (int)((w - cw) / 2 + (x + (i + .5) / 8) / kSmall.w * cw), py = (int)((h - ch) / 2 + (y + (j + .5) / 8) / kSmall.h * ch);
                        for (int k = 0; k < 3; k++) want[k] += b[((size_t)py * w + px) * 4 + k] / 64.;
                    }
                for (int k = 0; k < 3; k++) {
                    const double off = std::fabs(at(t, x, y)[k] - want[k]) / 3;
                    sum += off / (kSmall.w * kSmall.h);
                    if (y < 8) top += off / (kSmall.w * 8);
                }
            }
        snprintf(what, sizeof(what), "%d x %d: %.1f of 255 off, its top rows %.1f (5 allowed)", w, h, sum, top);
        if (getenv("SHOW")) printf("%s\n", what);
        check(sum < 5 && top < 5, what);
    }
    // The home screen's, under the status bar: black there, all of the picture below it, from the
    // wallpaper's file and from the picture itself alike.
    {
        const Bytes picture = rings(960, 512);
        Bytes b(960 * 544 * 4, 255), t(kLine * kSmall.h * 4);
        for (size_t i = 0; i < 960 * 32 * 4; i += 4) b[i] = 0, b[i + 1] = 255, b[i + 2] = 0;  // (never seen)
        memcpy(&b[960 * 32 * 4], picture.data(), picture.size());
        Bytes file = fileOf(b, 960, 544, 0);
        static uint8_t work[kThumbWork];
        check(thumbPhoto({readBytes, &file}, t.data(), work, NULL, NULL, kSmall, true) == 0, "no small picture from under the bar");
        double sum = 0;
        for (int y = 0; y < kSmall.h; y++)
            for (int x = 0; x < kSmall.w; x++) {
                double want = 0;
                for (int j = 0; j < 64; j++) {
                    const int px = (int)((x + (j % 8 + .5) / 8) / kSmall.w * 960), py = (int)((y + (j / 8 + .5) / 8) / kSmall.h * 544) - 32;
                    want += py < 0 ? 0 : picture[((size_t)py * 960 + px) * 4] / 64.;
                }
                sum += std::fabs(at(t, x, y)[0] - want) / (kSmall.w * kSmall.h);
            }
        check(sum < 5 && !at(t, 100, 3)[0] && !at(t, 100, 3)[1] && at(t, 100, 20)[0] > 60, "from under the bar: not all of it, with black above");
    }
    Bytes good = fileOf(rings(960, 512), 960, 512, 1020), t;
    for (size_t n : {0, 10, 16, 1000, 1040, 5000, 500000}) {
        Bytes b(good.begin(), good.begin() + (long)n);
        check(thumb(b, t) == -1, "one cut short isn't refused");
    }
    for (int i = 0; i < 16; i++) {
        Bytes b = good;
        b[(size_t)i] ^= 0x90;
        const int rc = thumb(b, t);
        check(i == 6 || i == 7 || rc == -2, "another kind of file isn't refused");
    }
    if (!g_wrong) printf("photo thumb: %d shapes, each its middle as Sony's page has it; damaged files refused\n", (int)(sizeof(kSizes) / sizeof(kSizes[0])));
    return g_wrong != 0;
}
