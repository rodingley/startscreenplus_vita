// The own-picture file's maker (src/picture_p8.cpp), run on this computer:
// every way up a photo can be, sizes from 1 x 1 to very long, see-through
// pictures, a smooth dark one and damaged sizes; the file read back and compared with the picture.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "own_picture.h"
#include "picture_p8.h"

static int g_wrong;
#define CHECK(ok, ...) \
    do { \
        if (!(ok)) { \
            g_wrong++; \
            printf("own picture: "); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

typedef std::vector<uint8_t> Bytes;

// A smooth picture, the right way up: red grows to the right, green down,
// blue a wave. x and y from 0 to 1.
static void colour(double x, double y, double* c) {
    c[0] = 20 + 215 * x;
    c[1] = 20 + 215 * y;
    const double d = (x - 0.5) * (x - 0.5) + (y - 0.5) * (y - 0.5);
    c[2] = 240 - 400 * d;
}

// The picture as a camera held that way stores it: w x h is the stored size.
static Bytes stored(int w, int h, int pitch, int orientation, int alpha) {
    Bytes b((size_t)pitch * h, 0xEE);
    for (int sy = 0; sy < h; sy++)
        for (int sx = 0; sx < w; sx++) {
            double u = (sx + 0.5) / w, v = (sy + 0.5) / h, x = u, y = v;
            switch (orientation) {
                case 2: x = 1 - u; break;
                case 3: x = 1 - u; y = 1 - v; break;
                case 4: y = 1 - v; break;
                case 5: x = v; y = u; break;
                case 6: x = 1 - v; y = u; break;
                case 7: x = 1 - v; y = 1 - u; break;
                case 8: x = v; y = 1 - u; break;
            }
            double c[3];
            colour(x, y, c);
            for (int i = 0; i < 3; i++) b[(size_t)sy * pitch + sx * 4 + i] = (uint8_t)(c[i] + 0.5);
            b[(size_t)sy * pitch + sx * 4 + 3] = (uint8_t)alpha;
        }
    return b;
}

static bool make(const RgbaPicture& p, Bytes& out, int shown = 0) {
    std::vector<uint32_t> o(kOwnPictureSize / 4), work(kPictureWork / 4);
    const bool ok = makeOwnPicture(p, (uint8_t*)o.data(), work.data(), shown);
    out.assign((uint8_t*)o.data(), (uint8_t*)o.data() + kOwnPictureSize);
    return ok;
}

static const uint8_t* record(const Bytes& f, int which, const char* what, int shown = 0) {
    const uint8_t* p = f.data() + (which ? kOwnPictureRecord : 0);
    OwnPictureHeader h;
    memcpy(&h, p, sizeof(h));
    const int w = which ? 480 : 960, t = which ? 272 : 544;
    CHECK(!memcmp(h.magic, "SSPW", 4) && h.version == 1 && h.shown == shown && h.width == w && h.height == t && (int)h.stride == w,
          "%s: picture %d's header is wrong", what, which);
    for (int i = 0; i < 256; i++) CHECK(p[16 + i * 4 + 3] == 255, "%s: colour %d isn't solid", what, i);
    return p + 16;
}

// The picture in the file against the one it should be: 8 x 8 averages, as the
// eye sees dithering. The picture has far more than 256 colours, so some corner
// is always off. The limits come from a well-known maker of 256-colour pictures
// (Pillow's, median cut and dithering): on this one its worst is 25 of 255 and
// its average 0.67. This must do better than that: 16, and 0.65.
static void compare(const Bytes& f, double upW, double upH, double bright, const char* what, int shown = 0) {
    double cw = upW, ch = upH;
    if (cw * 544 > ch * 960) cw = ch * 960 / 544; else ch = cw * 544 / 960;
    // A theme's shape: all of it from row 32 down, its first row above that.
    const bool theme = !shown && themeShape((int)upW, (int)upH);
    if (shown) cw = upW, ch = upH;  // all of it
    if (theme) cw = upW, ch = upH * 544 / 512;
    const double top = theme ? upH - ch : (upH - ch) / 2;
    for (int which = 0; which < 2; which++) {
        const uint8_t* p = record(f, which, what, shown);
        const int w = which ? 480 : 960, h = which ? 272 : 544;
        double worst = 0, sum = 0;
        for (int by = 0; by < h; by += 8)
            for (int bx = 0; bx < w; bx += 8) {
                double is[3] = {0, 0, 0}, want[3] = {0, 0, 0};
                for (int y = by; y < by + 8; y++)
                    for (int x = bx; x < bx + 8; x++) {
                        double c[3];
                        colour(((upW - cw) / 2 + (x + 0.5) / w * cw) / upW, std::max(0.5 * ch / 544, top + (y + 0.5) / h * ch) / upH, c);
                        for (int i = 0; i < 3; i++) {
                            is[i] += p[p[1024 + y * w + x] * 4 + i] / 64.0;
                            want[i] += c[i] * bright / 64.0;
                        }
                    }
                for (int i = 0; i < 3; i++) {
                    const double off = std::abs(is[i] - want[i]);
                    worst = std::max(worst, off);
                    sum += off / (3 * (w / 8) * (h / 8));
                }
            }
        CHECK(worst <= 16, "%s: picture %d is %.1f of 255 off somewhere (16 allowed)", what, which, worst);
        CHECK(sum <= 0.65, "%s: picture %d is %.2f of 255 off on average (0.65 allowed)", what, which, sum);
    }
}

// A dark blue light fading out (a peel picture made for the Next theme):
// in 5-5-5 steps it had under 100 colours, and the dots of its dithering
// showed. Each pixel by itself, as that is what a dot is: 1.5 of 255 off on
// average allowed (it was 4.5), and nowhere more than 12.
static void darkBlue() {
    const int w = 960, h = 544;
    Bytes b((size_t)w * h * 4, 255), out;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const double d = std::min(1.0, std::hypot((x - 480) / 820.0, (y - 370) / 330.0)), k = (1 + std::cos(M_PI * d)) / 2;
            const double c[3] = {30 * k * k * k, 4 + 180 * k * k, 14 + 230 * k};
            for (int i = 0; i < 3; i++) b[((size_t)y * w + x) * 4 + i] = (uint8_t)(c[i] + 0.5);
        }
    const RgbaPicture p = {b.data(), w, h, w * 4, 1};
    CHECK(make(p, out), "dark blue: not made");
    const uint8_t* f = record(out, 0, "dark blue");
    double sum = 0;
    int worst = 0;
    for (int i = 0; i < w * h; i++)
        for (int j = 0; j < 3; j++) {
            const int off = std::abs(f[f[1024 + i] * 4 + j] - b[(size_t)i * 4 + j]);
            sum += off / (3.0 * w * h);
            worst = std::max(worst, off);
        }
    CHECK(sum <= 1.5, "dark blue: %.2f of 255 off a pixel (1.5 allowed): dots will show", sum);
    CHECK(worst <= 12, "dark blue: a pixel is %d of 255 off (12 allowed)", worst);
    if (getenv("SHOW")) printf("dark blue: %.2f, worst %d\n", sum, worst);
}

int main(int argc, char** argv) {
    CHECK(kOwnPictureSize == 654880 && sizeof(OwnPictureHeader) == 16, "the file's size changed");

    // A real picture, for looking at: raw RGBA in, its size, the file out.
    if (argc == 5) {
        const int w = atoi(argv[2]), h = atoi(argv[3]);
        Bytes b((size_t)w * h * 4), out;
        FILE* f = fopen(argv[1], "rb");
        if (!f || fread(b.data(), 1, b.size(), f) != b.size()) return 2;
        fclose(f);
        const RgbaPicture p = {b.data(), w, h, w * 4, 1};
        if (!make(p, out)) return 2;
        f = fopen(argv[4], "wb");
        if (!f || fwrite(out.data(), 1, out.size(), f) != out.size()) return 2;
        return fclose(f) ? 2 : 0;
    }

    int made = 0;
    char what[96];
    const int sizes[][2] = {{960, 544}, {960, 720}, {1280, 960}, {480, 272}, {1000, 1000}, {544, 960}, {2592, 1944}, {3000, 700},
                            {960, 512}, {512, 960}, {1920, 1024}, {1875, 1000}, {480, 256}, {937, 500}, {1920, 1080}, {1080, 1920}, {2340, 1080}, {967, 544}};
    for (const auto& s : sizes)
        for (int o = 0; o <= 8; o++) {
            if (made >= 18 && o != 1 && o != 6) continue;  // every way up at the first two sizes
            const int pitch = s[0] * 4 + (o % 3) * 32;
            const Bytes b = stored(s[0], s[1], pitch, o, 255);
            const RgbaPicture p = {b.data(), s[0], s[1], pitch, o};
            Bytes out;
            snprintf(what, sizeof(what), "%d x %d, orientation %d", s[0], s[1], o);
            CHECK(make(p, out), "%s: not made", what);
            compare(out, o >= 5 ? s[1] : s[0], o >= 5 ? s[0] : s[1], 1, what);
            made++;
            const int upW = o >= 5 ? s[1] : s[0], upH = o >= 5 ? s[0] : s[1], shown = wholeWidth(upW, upH);
            if (!shown) continue;
            snprintf(what, sizeof(what), "%d x %d, orientation %d, whole", s[0], s[1], o);
            CHECK(make(p, out, shown), "%s: not made", what);
            compare(out, upW, upH, 1, what, shown);
            made++;
        }
    // No alpha at all is solid; half see-through is over black.
    for (int alpha = 0; alpha <= 128; alpha += 128) {
        const Bytes b = stored(960, 544, 3840, 1, alpha);
        const RgbaPicture p = {b.data(), 960, 544, 3840, 1};
        Bytes out;
        snprintf(what, sizeof(what), "alpha %d", alpha);
        CHECK(make(p, out), "%s: not made", what);
        compare(out, 960, 544, alpha ? 128 / 255.0 : 1, what);
        made++;
    }
    // One colour, two colours, and noise, at odd sizes (nothing read or
    // written outside: the compiler's own checks stop the test).
    srand(1);
    for (int i = 0; i < 60; i++) {
        const int w = i < 2 ? 1 : 1 + rand() % (i % 5 ? 300 : 3000), h = i == 0 ? 1 : 1 + rand() % (i % 7 ? 300 : 2000);
        Bytes b((size_t)w * h * 4), out;
        for (auto& v : b) v = i % 3 == 0 ? 77 : i % 3 == 1 ? (rand() & 1) * 255 : rand();
        const RgbaPicture p = {b.data(), w, h, w * 4, rand() % 10};
        CHECK(make(p, out), "%d x %d: not made", w, h);
        record(out, 0, "random");
        record(out, 1, "random");
        made++;
    }
    darkBlue();
    made++;
    // 960 x 512, a theme's own size: its pixels one for one, under the status bar, and
    // no other usual shape taken for it.
    {
        Bytes b((size_t)960 * 512 * 4, 255), out;
        for (int y = 0; y < 512; y++)
            for (int x = 0; x < 960; x++)
                for (int i = 0; i < 3; i++) b[((size_t)y * 960 + x) * 4 + i] = ((x / 8 + y / 8) & 1) ? 255 : 0;
        const RgbaPicture p = {b.data(), 960, 512, 3840, 1};
        CHECK(make(p, out), "960 x 512: not made");
        const uint8_t* f = record(out, 0, "960 x 512");
        int wrong = 0;
        for (int y = 0; y < 544; y++)
            for (int x = 0; x < 960; x++) wrong += f[f[1024 + y * 960 + x] * 4] != b[((size_t)std::max(0, y - 32) * 960 + x) * 4];
        CHECK(!wrong, "960 x 512: %d pixels aren't where a theme's are", wrong);
        made++;
    }
    const int others[][2] = {{960, 544}, {1920, 1080}, {1280, 720}, {960, 540}, {4032, 3024}, {1024, 512}, {2000, 1000}, {1366, 768}, {177, 100}, {512, 960}};
    for (const auto& s : others) CHECK(!themeShape(s[0], s[1]), "%d x %d taken for a theme's shape", s[0], s[1]);
    // Which are wider than the screen, and how wide.
    const int wides[][3] = {{960, 544, 0}, {960, 545, 0}, {961, 544, 0}, {960, 512, 1020}, {1920, 1080, 967}, {1280, 720, 967}, {1024, 512, 1088}, {2340, 1080, 1179},
                            {960, 720, 0}, {1080, 1920, 0}, {3000, 700, 0}, {16384, 1, 0}, {1, 16384, 0}, {0, 5, 0}, {5, 0, 0}};
    for (const auto& s : wides) CHECK(wholeWidth(s[0], s[1]) == s[2], "%d x %d is %d wide, not %d", s[0], s[1], wholeWidth(s[0], s[1]), s[2]);
    // Sizes that make no sense.
    const uint8_t one[4] = {0, 0, 0, 0};
    const RgbaPicture bad[] = {{NULL, 1, 1, 4, 1}, {one, 0, 1, 4, 1}, {one, 1, -1, 4, 1}, {one, 1, 1, 3, 1}, {one, 20000, 1, 80000, 1}};
    for (const auto& p : bad) {
        Bytes out;
        CHECK(!make(p, out), "%d x %d, pitch %d was taken", p.width, p.height, p.pitch);
    }
    // The sizes asked of the decoder: first all, a half, a quarter or an eighth,
    // the smallest that covers the screen; then ever smaller, in its shape,
    // with none of the halves left out.
    for (int i = 0; i < 200000; i++) {
        const int w = 1 + rand() % 12000, h = 1 + rand() % 12000, o = rand() % 10;
        int a, b;
        ownPictureDecodeSize(w, h, o, &a, &b);
        const bool turned = o >= 5 && o <= 8;
        const int nw = turned ? 544 : 960, nh = turned ? 960 : 544;
        int n = 0;
        while (n < 4 && (a != w >> n || b != h >> n)) n++;
        CHECK(n < 4, "%d x %d decoded at %d x %d: not a half of it", w, h, a, b);
        CHECK(n == 0 || (a >= nw && b >= nh), "%d x %d decoded at %d x %d: too small", w, h, a, b);
        CHECK(n == 3 || w >> (n + 1) < nw || h >> (n + 1) < nh, "%d x %d decoded at %d x %d: too big", w, h, a, b);
        int tries = 0;
        for (int c = a, d = b; ownPictureSmallerSize(w, h, &c, &d); a = c, b = d) {
            CHECK(c < a && d <= b && c >= 120 && d >= 120 && c >= a * 7 / 8, "%d x %d: %d x %d after %d x %d", w, h, c, d, a, b);
            const double shape = (double)w * d / ((double)h * c);
            CHECK(shape > 0.99 && shape < 1.01, "%d x %d decoded at %d x %d: out of shape", w, h, c, d);
            for (int k = 1; k < 8; k++) CHECK(w >> k >= a || w >> k <= c, "%d x %d: %d left out", w, h, w >> k);
            if (++tries > 60 || g_wrong > 20) break;
        }
        CHECK(tries <= 60, "%d x %d: no end to the sizes", w, h);
        if (g_wrong > 20) break;
    }
    // The 8 MB: asked for once, whichever page asks first and however often; again after a no.
    for (int first = 0; first < 3; first++) {
        PhotoMemory m;
        int asked = 0;
        const auto no = [&] { return asked++, (int)0x80800001; };
        const auto yes = [&] { return asked++, 0; };
        for (int i = 0; i < first; i++) CHECK(m.have(no) < 0 && !m.there(), "8 MB: there after a no");
        for (int i = 0; i < 4; i++) CHECK(m.have(yes) == 0 && m.there(), "8 MB: not there after a yes");
        CHECK(m.have(no) == 0, "8 MB: asked for again though there");
        CHECK(asked == first + 1, "8 MB: asked for %d times, not %d", asked, first + 1);
    }
    if (!g_wrong) printf("own picture: %d pictures made and read back, all as they should be\n", made);
    return g_wrong != 0;
}
