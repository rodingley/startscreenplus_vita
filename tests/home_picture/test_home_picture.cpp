// The home screen's picture into the wallpaper's file, run on this computer
// (every make): app.db's page rows, a theme's PNG, the photo export service's
// DXT1 .dds and other pictures, each checked, then thousands of damaged copies
// of each, which must never read or write outside their memory (built with the
// address and undefined-behaviour sanitizers) nor go on for ever. And every one
// of Sony's waves, against what Sony's own shaders draw with the same numbers
// (files/waves.bin: each wave's 8 x 4 parts, their mean colours). The small
// pictures of the settings page too, from each of their sources.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <atomic>
#include <thread>
#include <vector>

#include "home_picture_read.h"
#include "home_wave.h"
#include "picture_p8.h"

typedef std::vector<uint8_t> Bytes;

static int fileRead(void* c, uint32_t at, void* to, uint32_t n) {
    const Bytes& b = *(const Bytes*)c;
    if (at >= b.size()) return 0;
    if (n > b.size() - at) n = (uint32_t)(b.size() - at);
    memcpy(to, b.data() + at, n);
    return (int)n;
}
static int outWrite(void* c, uint32_t at, const void* from, uint32_t n) {
    Bytes& b = *(Bytes*)c;
    if (at > kHomeFileSize || n > kHomeFileSize - at) {
        printf("wrote past the wallpaper's file\n");
        abort();
    }
    memcpy(b.data() + at, from, n);
    return (int)n;
}
static Bytes load(const std::string& p) {
    Bytes b;
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) {
        printf("no %s\n", p.c_str());
        exit(1);
    }
    uint8_t t[4096];
    for (size_t n; (n = fread(t, 1, sizeof(t), f)) > 0;) b.insert(b.end(), t, t + n);
    fclose(f);
    return b;
}
static int bad;
static void want(bool ok, const char* what) {
    printf("  %s %s\n", ok ? "ok  " : "BAD ", what);
    if (!ok) bad++;
}
static uint32_t seed = 1;
static uint32_t rnd() { return (seed = seed * 1664525u + 1013904223u) >> 8; }

static int convert(Bytes& in, const HomePage& pg, Bytes& out, int (*idle)(void*) = NULL) {
    uint8_t* work = (uint8_t*)malloc(kHomeConvertWork);
    HomeFile f = {fileRead, &in};
    HomeOut o = {outWrite, fileRead, &out};
    const int r = homeConvert(f, pg, o, work, idle, NULL);
    free(work);
    return r;
}
static int make(Bytes& in, const HomePage& pg, Bytes& out) {
    // Exactly the working memory it asks for, so a byte past it is seen.
    uint8_t* work = (uint8_t*)malloc(kHomeMakeWork);
    HomeFile f = {fileRead, &in};
    HomeOut o = {outWrite, fileRead, &out};
    const int r = homeMake(f, pg, o, work, NULL, NULL);
    free(work);
    return r == kHomeConvert ? convert(in, pg, out) : r;
}
static const uint8_t* at(const Bytes& o, bool small, int x, int y) {
    const uint32_t s = small ? 1040 + 960 * 544 : 0;
    return &o[s + 16 + o[s + 1040 + y * (small ? 480 : 960) + x] * 4];
}
static int makeWave(int wave, Bytes& out, int (*idle)(void*)) {
    uint8_t* work = (uint8_t*)malloc(kHomeWaveWork);
    HomeOut o = {outWrite, fileRead, &out};
    const int r = homeMakeWave(wave, o, work, idle, NULL);
    free(work);
    return r;
}
static int stopNow(void*) { return -1; }
// The furthest a part's mean colour is from Sony's.
static float farthest(const Bytes& o, bool small, const uint8_t* sony) {
    const int w = small ? 60 : 120, h = small ? 68 : 136;
    float most = 0;
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 8; i++) {
            long s[3] = {0, 0, 0};
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++)
                    for (int k = 0; k < 3; k++) s[k] += at(o, small, i * w + x, j * h + y)[k];
            for (int k = 0; k < 3; k++) {
                const float d = (float)s[k] / (w * h) - sony[(j * 8 + i) * 3 + k];
                if (d > most) most = d;
                if (-d > most) most = -d;
            }
        }
    return most;
}
static int row(Bytes& db, int no, HomePage* pg) {
    uint8_t* work = (uint8_t*)malloc(kHomeDbWork);
    HomeFile f = {fileRead, &db};
    const int r = homeReadPage(f, no, work, pg);
    free(work);
    return r;
}
static std::string titled(Bytes& db, const char* picture, int language, int room = 128) {
    uint8_t* work = (uint8_t*)malloc(kHomeDbWork);
    uint16_t* t = (uint16_t*)malloc(room * 2);
    HomeFile f = {fileRead, &db};
    const int r = homeReadTitle(f, picture, language, work, t, room);
    std::string s = r < 0 ? "refused" : "";
    for (int i = 0; i < r; i++) s += t[i] < 128 ? (char)t[i] : '?';
    if (r >= 0 && (r >= room || t[r])) s = "no end";
    free(work);
    free(t);
    return s;
}
// A small picture: which source, then how far its parts are from Sony's.
static SmallSize g_small;  // of the last one
static int thumb(int kind, int wave, Bytes& in, Bytes& out, int (*idle)(void*) = NULL) {
    uint8_t *work = (uint8_t*)malloc(kThumbWork), *to = (uint8_t*)malloc(kThumbSize);
    memset(to, 0, kThumbSize);
    g_small = {kThumbW, kThumbH};
    HomeFile f = {fileRead, &in};
    const int r = kind == 0   ? thumbWave(wave, to, work, idle, NULL)
                  : kind == 1 ? thumbPhoto(f, to, work, idle, NULL, g_small)
                  : kind == 3 ? thumbImage(f, to, work, idle, NULL)
                              : smallTexture(f, (uint32_t)in.size(), 0xCA707736, to, &g_small, work);
    out.assign(to, to + kThumbSize);
    free(work);
    free(to);
    return r;
}
static float thumbFarthest(const Bytes& o, const uint8_t* sony) {
    float most = 0;
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 8; i++) {
            const int wide = g_small.w, high = g_small.h, w = wide / 8;
            float s[3] = {0, 0, 0};
            for (int y = j * high / 4; y * 4 < (j + 1) * high; y++) {
                const float in = (y * 4 < j * high || (y + 1) * 4 > (j + 1) * high) ? 0.5f : 1;
                for (int x = 0; x < w; x++)
                    for (int k = 0; k < 3; k++) s[k] += in * o[(y * wide + i * w + x) * 4 + k];
            }
            for (int k = 0; k < 3; k++) {
                const float d = s[k] / (w * high / 4.0f) - sony[(j * 8 + i) * 3 + k];
                if (d > most) most = d;
                if (-d > most) most = -d;
            }
        }
    return most;
}
static bool near(const uint8_t* c, int r, int g, int b, int by) {
    return abs(c[0] - r) <= by && abs(c[1] - g) <= by && abs(c[2] - b) <= by && c[3] == 255;
}
// The mean of a patch: what the eye makes of the dithering.
static bool patch(const Bytes& o, bool small, int x, int y, int r, int g, int b, int by) {
    int s[3] = {0, 0, 0};
    for (int j = -4; j < 4; j++)
        for (int i = -4; i < 4; i++)
            for (int k = 0; k < 3; k++) s[k] += at(o, small, x + i, y + j)[k];
    const uint8_t m[4] = {(uint8_t)(s[0] / 64), (uint8_t)(s[1] / 64), (uint8_t)(s[2] / 64), 255};
    if (!near(m, r, g, b, by)) printf("  %d,%d: %d %d %d, not %d %d %d\n", x, y, m[0], m[1], m[2], r, g, b);
    return near(m, r, g, b, by);
}
static bool heads(const Bytes& o) {
    static const uint8_t a[16] = {'S', 'S', 'P', 'W', 1, 0, 0, 0, 0xC0, 3, 0x20, 2, 0xC0, 3, 0, 0};
    static const uint8_t b[16] = {'S', 'S', 'P', 'W', 1, 0, 0, 0, 0xE0, 1, 0x10, 1, 0xE0, 1, 0, 0};
    return !memcmp(&o[0], a, 16) && !memcmp(&o[1040 + 960 * 544], b, 16);
}

// The small picture of the theme a picture is from.
static std::string packaged(const Bytes& db, const char* picture, int room = 512) {
    std::vector<uint8_t> work(kHomeDbWork);
    std::vector<char> to(room, '?');
    uint16_t title[128];
    Bytes in = db;
    HomeFile f = {fileRead, &in};
    const int r = homeReadTitle(f, picture, 1, work.data(), title, 128, to.data(), room);
    return r < 0 ? "refused" : memchr(to.data(), 0, room) ? to.data() : "no end";
}
// That row's own bytes, changed: the first column after its folder.
static Bytes repacked(Bytes db, const std::string& theme, const char* name, int type) {
    const std::string at = theme + "a.png";
    for (size_t k = 0; k + at.size() <= db.size(); k++) {
        if (memcmp(&db[k], at.data(), at.size())) continue;
        if (name) memcpy(&db[k + theme.size()], name, 5);
        for (size_t h = k; type && h > k - 200; h--)  // the row's types, before it: 13 + twice as long
            if (db[h - 1] == 13 + 2 * theme.size() && db[h] == 13 + 2 * 5) db[h] = (uint8_t)type, type = 0;
    }
    return db;
}
// A picture file at Sony's size for a box: 226 x 128 in full colour, 232 pixels a row.
static bool g_past;  // one wrote past its room
static int small226(Bytes& in, Bytes& out, SmallSize is = {226, 128}, int (*idle)(void*) = NULL) {
    std::vector<uint8_t> work(kThumbWork), to(232 * 128 * 4 + 16, 0xA5);
    HomeFile f = {fileRead, &in};
    const int r = thumbImage(f, to.data(), work.data(), idle, NULL, is);
    for (size_t i = 232 * 128 * 4; i < to.size(); i++) g_past |= to[i] != 0xA5;
    out.assign(to.begin(), to.end() - 16);
    return r;
}

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    const std::string dir = argc > 1 ? argv[1] : ".";
    const int rounds = argc > 2 ? atoi(argv[2]) : 60;
    want(kHomeFileSize == 654880, "the wallpaper's file is 654880 bytes");
    Bytes db = load(dir + "/app.db");
    HomePage p;
    want(row(db, 0, &p) == 1 && !strcmp(p.path, "ux0:customtheme/Test/bg.png") && p.imageWidth == 960 && p.imageHeight == 512 && p.wave == -1,
         "page 0: the theme's picture");
    want(row(db, 1, &p) == 1 && !strcmp(p.path, "ur0:shell/tabpaper/63900000000000000.dds"), "page 1: a chosen picture");
    want(row(db, 2, &p) == 1 && !p.path[0] && p.wave == 0, "page 2: the first wave (4294967295), no picture");
    bool waves = true;  // the same row, other waves
    for (int i = 0; i < 40; i++) {
        static const uint8_t kAll[6] = {0, 0, 255, 255, 255, 255};
        Bytes b = db;
        int found = 0;
        for (size_t k = 0; k + 6 <= b.size(); k++)
            if (!memcmp(&b[k], kAll, 6)) memset(&b[k], 0, 6), b[k + 5] = (uint8_t)i, found++;
        waves = waves && found && row(b, 2, &p) == 1 && !p.path[0] && p.wave == (i > 31 ? 0 : i);
    }
    want(waves, "page 2: waves 0 to 31, past them the first");
    want(row(db, 9, &p) == 1 && !strcmp(p.path, "ur0:last.dds") && p.imageHeight == 508, "page 9: the last of many rows");
    want(row(db, 7, &p) == 0 && p.wave == -1, "page 7: no such page");
    want(row(db, 3, &p) == -1, "page 3: a path too long is refused");

    Bytes out(kHomeFileSize);
    HomePage none;
    memset(&none, 0, sizeof(none));
    Bytes theme = load(dir + "/theme.png");
    bool same = make(theme, none, out) == 0 && heads(out);
    for (int y = 0; same && y < 544; y++)
        for (int x = 0; same && x < 960; x++) {
            const int v = (x / 4 + (y < 32 ? 0 : y - 32) / 2) & 255;
            same = out[1040 + y * 960 + x] == v;
        }
    for (int i = 0; same && i < 256; i++) same = near(&out[16 + i * 4], i, 255 - i, (i * 7) & 255, 0);
    want(same, "theme.png: every pixel and colour as in the theme, 32 rows down");
    // One converter for the home screen's picture and for a picked photo: the same
    // 960 x 512 picture through both is the same file, to the byte.
    {
        std::vector<uint32_t> rgba(960 * 512), photo(kHomeFileSize / 4), work(kPictureWork / 4);
        for (int i = 0; i < 960 * 512; i++) memcpy(&rgba[i], &out[16 + out[1040 + 32 * 960 + i] * 4], 4);
        const RgbaPicture in = {(const uint8_t*)rgba.data(), 960, 512, 3840, 1};
        Bytes home(kHomeFileSize);
        want(makeOwnPicture(in, (uint8_t*)photo.data(), work.data()) && convert(theme, none, home) == 0 && !memcmp(home.data(), photo.data(), kHomeFileSize),
             "the home screen's picture and a photo: the same converter, the same file");
        want(convert(theme, none, home, stopNow) == -5, "and it stops when told");
    }
    Bytes colour = load(dir + "/colour.png");
    bool ok = make(colour, none, out) == 0 && heads(out);
    // 300 x 200 fills 960 x 512 by its width: 3.2 times, rows 20 to 180.
    for (int y = 60; ok && y < 530; y += 60)
        for (int x = 40; ok && x < 930; x += 90) {
            const int r = (int)(x / 3.2) * 255 / 299, g = (int)(20 + (y - 32) / 3.2) * 255 / 199;
            ok = patch(out, false, x, y, r, g, 128, 6) && patch(out, true, x / 2, y / 2, r, g, 128, 8);
        }
    want(ok, "colour.png: fills the screen, its colours right, small copy too");
    Bytes dds = load(dir + "/tabpaper.dds");
    ok = make(dds, none, out) == 0 && heads(out);
    for (int y = 60; ok && y < 530; y += 60)
        for (int x = 44; ok && x < 930; x += 88) ok = patch(out, false, x, y, x / 8 * 2, (y - 32) / 8 * 4, 64, 9);
    want(ok, "tabpaper.dds: DXT1");
    HomePage part = none;
    part.imageWidth = 240;
    part.imageHeight = 128;
    ok = make(dds, part, out) == 0 && patch(out, false, 480, 288, 60, 64, 64, 9);
    want(ok, "tabpaper.dds: only the picture's part of the file");
    Bytes alpha = load(dir + "/alpha.png"), grey = load(dir + "/grey4.png");
    want(make(alpha, none, out) == 0 && make(grey, none, out) == 0, "alpha.png, grey4.png: read");

    const Bytes sony = load(dir + "/waves.bin");
    want(sony.size() == (size_t)kWaveCount * 96, "waves.bin: 31 waves");
    float most = 0, mostThumb = 0;
    Bytes little, unused;
    bool thumbs = true;
    for (int i = 0; i < kWaveCount; i++) {
        if (makeWave(i, out, NULL) != 0 || !heads(out)) {
            want(false, "a wave made");
            continue;
        }
        const float big = farthest(out, false, &sony[i * 96]), small = farthest(out, true, &sony[i * 96]);
        if (big > 3 || small > 3) printf("  wave %d: %.1f and %.1f from Sony's\n", i, big, small);
        if (big > most) most = big;
        if (small > most) most = small;
        for (int kind = 0; kind < 2; kind++) {  // drawn small, and from the file just made
            thumbs = thumb(kind, i, out, little) == 0 && thumbs;
            const float far = thumbFarthest(little, &sony[i * 96]);
            if (far > mostThumb) mostThumb = far;
            if (argc > 3) {
                const std::string to = std::string(argv[3]) + (kind ? "/file" : "/thumb") + std::to_string(i) + ".p8";
                FILE* f = fopen(to.c_str(), "wb");
                if (f) fwrite(little.data(), 1, little.size(), f), fclose(f);
            }
        }
        // The first, where its sky is still: a Vita's home screen, 3 December 2026.
        if (!i)
            want(patch(out, false, 5, 96, 18, 41, 153, 4) && patch(out, false, 5, 152, 26, 57, 176, 4) &&
                     patch(out, false, 5, 208, 32, 76, 208, 4) && patch(out, false, 5, 264, 26, 85, 245, 4),
                 "wave 0: a Vita screenshot's colours");
        if (argc > 3) {
            const std::string to = std::string(argv[3]) + "/wave" + std::to_string(i) + ".p8";
            FILE* f = fopen(to.c_str(), "wb");
            if (f) fwrite(out.data(), 1, out.size(), f), fclose(f);
        }
    }
    printf("  every wave's parts at most %.2f of 255 from Sony's shaders\n", most);
    want(most <= 3, "all 31 waves, big and small, as Sony's shaders draw them");
    printf("  every small picture's parts at most %.2f of 255 from Sony's shaders\n", mostThumb);
    want(thumbs && mostThumb <= 4, "small pictures: all 31 waves, drawn and from their files");
    want(thumb(0, 31, unused, little) == -2 && thumb(0, 0, unused, little, stopNow) == -5 && thumb(1, 0, colour, little) < 0,
         "small pictures: no such wave, stopped, not a wallpaper's file: refused");
    Bytes texture;
    ok = true;
    for (const char* file : {"/texture.rco", "/texture_rows.rco"}) {  // its pixels in blocks, and row by row as Sony's blue
        texture = load(dir + file);
        ok = thumb(2, 0, texture, little) == 0 && g_small.w == 120 && g_small.h == 68 && ok;
        for (int y = 0; ok && y < 68; y++)
            for (int x = 0; ok && x < 120; x++) {
                const uint8_t* c = &little[little[1024 + y * 120 + x] * 4];
                ok = abs(c[0] - x * 2) <= 1 && abs(c[1] - (255 - x * 2)) <= 1 && c[3] == 255;
            }
    }
    want(ok, "small pictures: a texture out of a resource file");
    // Picture files made small: the middle of each, in this shape.
    ok = thumb(3, 0, colour, little) == 0;
    const int part300 = 300 * kThumbH / kThumbW, over = (200 - part300) / 2;  // rows of its 300 x 200, and those left out above
    for (int y = 5; ok && y < kThumbH - 4; y += 16)
        for (int x = 5; ok && x < kThumbW - 4; x += 16) {
            int s[3] = {0, 0, 0};
            for (int j = -4; j < 4; j++)
                for (int i = -4; i < 4; i++)
                    for (int k = 0; k < 3; k++) s[k] += little[((y + j) * kThumbW + x + i) * 4 + k];
            const int r = (int)(x * 300.0 / kThumbW * 255 / 299), g = (int)((over + y * (double)part300 / kThumbH) * 255 / 199);
            ok = abs(s[0] / 64 - r) <= 8 && abs(s[1] / 64 - g) <= 8 && abs(s[2] / 64 - 128) <= 8;
        }
    want(ok, "small pictures: a picture file, the middle of it");
    ok = thumb(3, 0, theme, little) == 0 && thumb(3, 0, dds, little) == 0 && thumb(3, 0, alpha, little) == 0 &&
         thumb(3, 0, grey, little) == 0;
    want(ok && thumb(3, 0, theme, little, stopNow) == -5 && thumb(3, 0, db, little) == -2, "small pictures: every kind of picture file");
    // A theme's package image, as it is made for the first page.
    ok = small226(colour, little) == 0;
    const int part226 = 300 * 128 / 226, over226 = (200 - part226) / 2;
    for (int y = 5; ok && y < 124; y += 8)
        for (int x = 5; ok && x < 222; x += 8) {
            int s[3] = {0, 0, 0};
            for (int j = -4; j < 4; j++)
                for (int i = -4; i < 4; i++)
                    for (int k = 0; k < 3; k++) s[k] += little[((y + j) * 232 + x + i) * 4 + k];
            ok = abs(s[0] / 64 - (int)(x * 300.0 / 226 * 255 / 299)) <= 8 && abs(s[1] / 64 - (int)((over226 + y * (double)part226 / 128) * 255 / 199)) <= 8 &&
                 abs(s[2] / 64 - 128) <= 8;
        }
    for (int y = 0; ok && y < 128; y++)
        for (int x = 226; ok && x < 232; x++) ok = !memcmp(&little[(y * 232 + x) * 4], &little[(y * 232 + 225) * 4], 4);
    want(ok, "a package image: 226 x 128, the middle of it, its rows filled up");
    ok = small226(theme, little) == 0 && small226(dds, little) == 0 && small226(alpha, little) == 0 && small226(grey, little) == 0;
    Bytes half(colour.begin(), colour.begin() + colour.size() / 2), empty;
    want(ok && small226(half, little) < 0 && small226(empty, little) < 0 && small226(db, little) == -2 && small226(colour, little, {226, 128}, stopNow) == -5 &&
             small226(colour, little, {361, 128}) == -2 && small226(colour, little, {226, 0}) == -2,
         "a package image: any kind and size; cut short, empty, another file, stopped: refused");
    // One made before made smaller still: the same as from the file.
    {
        Bytes made, from;
        ok = thumb(3, 0, colour, made) == 0 && small226(colour, from) == 0;
        std::vector<uint8_t> work(kThumbWork), to(232 * 128 * 4);
        ok = ok && thumbSmaller(made.data(), {kThumbW, kThumbH}, false, to.data(), work.data(), NULL, NULL, {226, 128}) == 0;
        double off = 0;
        for (size_t i = 0; i < to.size(); i++) off += abs(to[i] - from[i]) / (double)to.size();
        want(ok && off < 1 && thumbSmaller(made.data(), {120, 68}, false, to.data(), work.data(), NULL, NULL, {226, 128}) == -2, "one made before made smaller, never made bigger");
        // And Sony's blue as the page has it: 120 x 68, smaller than the box, so at its own size.
        for (const char* file : {"/texture.rco", "/texture_rows.rco"}) {
            Bytes rco = load(dir + file);
            std::vector<uint8_t> blue(kThumbSize);
            HomeFile f = {fileRead, &rco};
            SmallSize is = {0, 0};
            ok = thumbTexture(f, (uint32_t)rco.size(), 0xCA707736, blue.data(), &is, work.data(), NULL, NULL) == 0 && is.w == 120 && is.h == 68;
            for (int y = 0; ok && y < 68; y++)
                for (int x = 0; ok && x < 120; x++) {
                    const uint8_t* c = &blue[(y * 120 + x) * 4];
                    ok = abs(c[0] - x * 2) <= 1 && abs(c[1] - (255 - x * 2)) <= 1 && c[3] == 255;
                }
            want(ok, "Default's: Sony's blue at its own size, smaller than the box");
        }
    }
    // Settings can be at two at once, each on a thread of its own: each reads its own.
    {
        Bytes one, two, got[2];
        std::atomic<bool> same(small226(colour, one) == 0 && small226(alpha, two) == 0 && one != two);
        std::thread other([&] { for (int i = 0; i < 20; i++) if (small226(alpha, got[1]) || got[1] != two) same = false; });
        for (int i = 0; i < 20; i++) if (small226(colour, got[0]) || got[0] != one) same = false;
        other.join();
        want(same.load(), "two pictures at once: each its own");
    }
    want(makeWave(-1, out, NULL) == -2 && makeWave(31, out, NULL) == -2, "waves -1 and 31: refused");
    want(makeWave(0, out, stopNow) == -5, "a wave: stops when told");

    Bytes* kinds[] = {&colour, &dds, &alpha, &grey, &theme};
    int made = 0, refused = 0;
    for (int i = 0; i < rounds; i++) {
        Bytes b = *kinds[i % 5];
        for (int k = rnd() % 8; k >= 0; k--) b[rnd() % (i & 1 && b.size() > 200 ? 200 : b.size())] = (uint8_t)rnd();
        if (i % 3 == 0) b.resize(rnd() % b.size());
        HomePage pg = none;
        if (i & 2) pg.imageWidth = 1 + rnd() % 4096, pg.imageHeight = 1 + rnd() % 4096;
        if (make(b, pg, out) == 0) made++;
        else refused++;
    }
    int small = 0;
    for (int i = 0; i < rounds * 20; i++) {
        Bytes b = texture;
        for (int k = rnd() % 6; k >= 0; k--) b[rnd() % (i & 1 ? 420 : b.size())] = (uint8_t)rnd();
        if (i % 5 == 0) b.resize(rnd() % b.size());
        if (thumb(2, 0, b, little) == 0) small++;
        if (i % 4) continue;
        Bytes c = i & 4 ? colour : dds;
        for (int k = rnd() % 6; k >= 0; k--) c[rnd() % (i & 8 ? 200 : c.size())] = (uint8_t)rnd();
        if (i % 5 == 0) c.resize(rnd() % c.size());
        thumb(3, 0, c, little);
        small226(c, little);
    }
    printf("  %d damaged resource files (%d still read)\n", rounds * 20, small);
    want(!g_past, "package images, whole and damaged: none past its room");
    // The name of the theme a picture is from (made-up themes in themes.db).
    Bytes themes = load(dir + "/themes.db");
    want(titled(themes, "ux0:customtheme/One/bg.png", 1) == "One" && titled(themes, "ux0:customtheme/One/a/b.png", 19) == "One",
         "a theme with one name: that, in every language");
    want(titled(themes, "ux0:theme/ABCD00001-TWO/bg.png", 1) == "Two in English" && titled(themes, "ux0:theme/ABCD00001-TWO/bg.png", 4) == "Zwei" &&
             titled(themes, "ux0:theme/ABCD00001-TWO/bg.png", 6) == "Two" && titled(themes, "ux0:theme/ABCD00001-TWO/bg.png", 19) == "Iki" &&
             titled(themes, "ux0:theme/ABCD00001-TWO/bg.png", -1) == "Two" && titled(themes, "ux0:theme/ABCD00001-TWO/bg.png", 9000) == "Two",
         "a theme's name in the system language, or its own");
    want(titled(themes, "ux0:customtheme/One more/bg.png", 1) == "One more" && titled(themes, "ux0:customtheme/One", 1).empty() &&
             titled(themes, "ux0:customtheme/On/bg.png", 1).empty() && titled(themes, "ur0:user/00/photo.png", 1).empty() && titled(themes, "", 1).empty(),
         "another theme's, a photo's, none: no name");
    want(titled(themes, "ux0:customtheme/Long/bg.png", 1).size() == 127 && titled(themes, "ux0:customtheme/Long/bg.png", 1, 4) == "LLL" &&
             titled(themes, "ux0:customtheme/None/bg.png", 1).empty() && titled(themes, "ux0:customtheme/Wide/bg.png", 3) == "Wide",
         "a name too long is cut, one that is empty is none, a row past its page has its own");
    want(titled(db, "ux0:customtheme/One/bg.png", 1) == "refused", "no table of themes: refused");
    const std::string one = "ux0:customtheme/One", more = "ux0:customtheme/One more", two = "ux0:theme/ABCD00001-TWO";
    want(packaged(themes, "ux0:customtheme/One/bg.png") == one + "/a.png" && packaged(themes, "ux0:customtheme/One/a/b.png") == one + "/a.png" &&
             packaged(themes, "ux0:theme/ABCD00001-TWO/bg.png") == two + "/a.png",
         "a theme's package image: the file in its own folder");
    want(packaged(themes, "ux0:customtheme/One more/bg.png") == more + "/a.png", "two themes with one name for it: each its own folder's");
    want(packaged(themes, "ux0:customtheme/None/bg.png") == "ux0:customtheme/None/a.png", "a theme without a name: its package image all the same");
    want(packaged(themes, "ur0:user/00/photo.png").empty() && packaged(themes, "ux0:customtheme/On/bg.png").empty() &&
             packaged(themes, "ux0:customtheme/One").empty() && packaged(themes, "").empty(),
         "a photo, a wave, another folder: no package image");
    const Bytes whole = repacked(themes, one, "ur0:p", 0), blob = repacked(themes, one, NULL, 22);
    want(whole != themes && packaged(whole, "ux0:customtheme/One/bg.png") == "ur0:p" && packaged(whole, "ux0:customtheme/One more/bg.png") == more + "/a.png",
         "a package image with a whole path: that");
    want(blob != themes && packaged(blob, "ux0:customtheme/One/bg.png").empty() && titled(*const_cast<Bytes*>(&blob), "ux0:customtheme/One/bg.png", 1) == "One",
         "a theme that has none: none, its name all the same");
    want(packaged(themes, "ux0:customtheme/One/bg.png", (int)one.size() + 7) == one + "/a.png" && packaged(themes, "ux0:customtheme/One/bg.png", (int)one.size() + 6).empty(),
         "a path too long for its room: none");
    int names = 0;
    bool ends = true;
    for (int i = 0; i < rounds * 100; i++) {
        Bytes b = themes;
        for (int k = rnd() % 12; k >= 0; k--) b[rnd() % b.size()] = (uint8_t)rnd();
        if (i % 5 == 0) b.resize(rnd() % b.size());
        const std::string n = titled(b, i & 1 ? "ux0:customtheme/One/bg.png" : "ux0:theme/ABCD00001-TWO/bg.png", (int)(rnd() % 20));
        ends = ends && n != "no end" && packaged(b, i & 1 ? "ux0:customtheme/One/bg.png" : "ux0:theme/ABCD00001-TWO/bg.png", 64) != "no end";
        names += n != "refused" && !n.empty();
    }
    want(ends, "damaged ones: every name and path ends");
    printf("  %d damaged lists of themes (%d names read)\n", rounds * 100, names);
    int found = 0;
    for (int i = 0; i < rounds * 200; i++) {
        Bytes b = db;
        for (int k = rnd() % 12; k >= 0; k--) b[(rnd() % (i & 1 ? 4096 : b.size()))] = (uint8_t)rnd();
        if (i % 5 == 0) b.resize(rnd() % b.size());
        if (row(b, (int)(rnd() % 12), &p) == 1) found++;
    }
    printf("home_picture: %d damaged pictures (%d still made, %d refused), %d damaged app.db (%d rows read): none out of bounds\n",
           rounds, made, refused, rounds * 200, found);
    return bad ? 1 : 0;
}
