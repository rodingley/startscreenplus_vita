// The picture behind the first start screen after a restart, every make:
// src/wallpaper.cpp itself, with PAF, the files, the clock and SceShell's threads
// made up here. Sony's setup of the start screen puts its own blue there; as
// wallpaperScreen returns, still inside that setup, ours has to be there.
// And with a photo of the user's own on the start screen, where each pixel of every
// kind of picture then lies (src/peel_fit.h).
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vita.h"

namespace fake {
SceInt64 now;  // us since SceShell started
SceInt64 clock_() { return now; }
struct Thread {
    int (*run)(SceSize, void*);
    int priority;
    bool going;
};
std::vector<Thread> threads;
SceUID create(const char*, int (*f)(SceSize, void*), int priority, int, int, int, void*) {
    threads.push_back({f, priority, false});
    return (SceUID)threads.size() - 1;
}
int start(SceUID t, SceSize, void*) { return threads[(size_t)t].going = true, 0; }
}  // namespace fake
#define sceKernelGetProcessTimeWide fake::clock_
#define sceKernelCreateThread fake::create
#define sceKernelStartThread fake::start
inline int sceKernelGetThreadId() { return 0; }
inline int sceKernelChangeThreadPriority(int, int) { return 0; }
#include "wallpaper.cpp"
#include "picture_p8.h"
#include "settings_rows.h"

namespace {

// ── The Vita ────────────────────────────────────────────────────────────────
const SceInt64 kMs = 1000, kSecond = 1000000;
int g_setting;
bool g_themeOn = true;  // another theme than the Vita's own
int g_reg[3];  // Sony's setting: 1 for a photo on the start screen, and its size
int g_shownInFile;  // the whole picture's width in its file
int g_wholeCut;     // bytes missing at its end
std::map<int, std::string> g_name;
SceInt64 g_cardAt, g_busyTo;  // ux0 is there from then; no thread of the lowest priority runs until then
std::set<std::string> g_files;
std::map<int, SceOff> g_open;
int g_fds, g_asked, g_failed;
const void* g_behindNow;  // PAF's one picture behind the page turns; NULL: Sony's blue
std::map<void*, int> g_refs;
std::map<void*, std::pair<uint8_t*, uint32_t>> g_over;  // a surface: its pixels, and the palette for the GPU
std::map<void*, void*> g_palettes;
std::set<void*> g_taken;
char g_power, g_blue;

void* make(uint32_t n) { return calloc(1, n); }
int addRef(void* s) { return ++g_refs[s]; }
int release(void* s) { return --g_refs[s]; }
std::map<void*, std::pair<int, int>> g_sides;
void surface(void* self, int w, int h, int, int, int, void* pixels, int, int, int) {
    g_over[self] = {(uint8_t*)pixels, 0};
    g_sides[self] = {w, h};
    ((float*)self)[12] = (float)w / ((w + 7) & ~7);  // (a line is a multiple of 8: PAF, 3.65: 0x8108A1B6)
    ((float*)self)[13] = 1;
}
float g_page[4] = {0, 0, 1, 1};  // the part of its texture the start screen is
void clut(void* self, int, void* palette, int) { g_palettes[self] = palette; }
int attach(Surface* s, SurfaceCLUT* const* c) { return g_over[s].second = (uint32_t)(uintptr_t)g_palettes[*c], 0; }
void* page(const Surface* s, int) { return g_over[(void*)s].first; }
const uint32_t* raw(Surface* s) {
    static uint32_t words[4];
    words[2] = (uint32_t)(uintptr_t)g_over[s].first;
    words[3] = g_over[s].second >> 6;
    return words;
}
void setBehind(Surface* const* s) {
    if (g_behindNow && g_behindNow != &g_blue) release((void*)g_behindNow);
    g_behindNow = *s;
    if (g_behindNow != &g_blue) addRef(*s);
}
void* alloc(int, uint32_t n, const char*, void*) {
    void* p = aligned_alloc(4096, n);
    g_taken.insert(p);
    return p;
}
void give(int, void* p) {
    g_taken.erase(p);
    free(p);
}
paf::Plugin* find(const char*) { return (paf::Plugin*)&g_power; }
void texture(Surface** ret, paf::Plugin*, const paf::IDParam&) { *ret = (Surface*)&g_blue; }

void tick() {
    fake::now += 16 * kMs;
    wallpaperTick();
    for (size_t i = 0; i < fake::threads.size(); i++) {
        fake::Thread& t = fake::threads[i];
        if (!t.going || (t.priority == 191 && fake::now < g_busyTo)) continue;
        t.going = false;
        t.run(0, NULL);
    }
}
void ticksTo(SceInt64 at) { while (fake::now < at) tick(); }
void setUp() {  // of the start screen: Sony's, then ours
    if (g_behindNow && g_behindNow != &g_blue) release((void*)g_behindNow);
    g_behindNow = &g_blue;
    wallpaperScreen();
}
bool ours() { return g_behindNow && g_behindNow != &g_blue; }

void check(bool ok, const char* what) {
    if (!ok) g_failed++;
    printf("  %-4s %s\n", ok ? "ok" : "FAIL", what);
}

// A Vita just restarted, its loop coming round for the first time at 7 s.
void restart(int setting) {
    fake::threads.clear();
    g_files = {OWN_PICTURE_FILE, HOME_PICTURE_FILE};
    g_setting = setting;
    g_reg[0] = g_reg[1] = g_reg[2] = 0;
    g_wide = 0;
    g_cardAt = 0;
    g_busyTo = 0;
    g_asked = 0;
    g_behindNow = NULL;
    g_job = JOB_NONE;
    g_whole = g_behind = g_fitted = NULL;
    g_clut = NULL;
    g_memory = NULL;
    g_taken.clear();
    g_active = g_screen = g_shown = false;
    g_want = g_have = WALLPAPER_DEFAULT;
    g_found = 0;
    g_tries = 0;
    g_madeRead = homePictureMade();
    g_nextTry = g_lastUsed = g_nextBack = g_goneAt = 0;
#ifndef BEFORE_READ_AHEAD
    g_begun = false;
    g_ahead = 0;
#endif
    fake::now = 7 * kSecond;
}

}  // namespace

void logLine(const char*, ...) {}
int g_madeNow;
bool peelMoving() { return false; }
bool peelPart(float* part) {
    memcpy(part, g_page, sizeof(g_page));
    return true;
}
int homePictureMade() { return g_madeNow; }
void wallpaperPasscodeTick(paf::graph::Surface*) {}
void wallpaperPasscodeScreen() {}
bool wallpaperPasscodeShowing() { return false; }
int settingsPeel(const Settings& s) { return peelWith(s.wallpaper, g_themeOn); }
int settingsWallpaper() { return peelWith(g_setting, g_themeOn); }
int settingsRead(Settings& s) {
    memset(&s, 0, sizeof(s));
    s.wallpaper = g_setting;
    return 1;
}
extern "C" int ssm_sceKernelGetFreeMemorySize(FreeMemoryInfo* m) {
    m->user = m->cdram = 16 << 20;
    return 0;
}
SceUID sceIoOpen(const char* path, int, int) {
    if (!g_files.count(path) || (!strncmp(path, "ux0:", 4) && fake::now < g_cardAt)) return -1;
    g_open[++g_fds] = 0;
    g_name[g_fds] = path;
    return g_fds;
}
int sceIoRead(SceUID fd, void* p, SceSize n) {
    const SceOff at = g_open.at(fd);
    memset(p, 7, n);
    // (each pixel says its column, near enough to find it again)
    if (n > sizeof(PictureHead) + 1) for (SceSize i = 0; i < n; i++) ((uint8_t*)p)[i] = (uint8_t)((at + i) % 251);
    if (n == sizeof(PictureHead)) {
        const Size& s = kSizes[at ? 1 : 0];
        const PictureHead h = {{'S', 'S', 'P', 'W'}, 1, (uint16_t)(g_name[fd] == OWN_PICTURE_WHOLE_FILE ? g_shownInFile : 0), (uint16_t)s.w, (uint16_t)s.h, (uint32_t)s.w};
        memcpy(p, &h, sizeof(h));
    }
    g_open[fd] += n;
    return (int)n;
}
SceOff sceIoLseek(SceUID fd, SceOff at, int from) { return g_open.at(fd) = from == SCE_SEEK_END ? kOwnPictureSize - (g_name[fd] == OWN_PICTURE_WHOLE_FILE ? g_wholeCut : 0) : at; }
int sceIoClose(SceUID fd) { return g_open.erase(fd) ? 0 : -1; }
int sceRegMgrGetKeyInt(const char*, const char* name, int* v) {
    *v = g_reg[!strcmp(name, "wallpaper") ? 0 : !strcmp(name, "wallpaper_tex_w") ? 1 : 2];
    return 0;
}
int taiGetModuleExportFunc(const char*, uint32_t, uint32_t nid, uintptr_t* fn) {
    static const std::map<uint32_t, uintptr_t> k = {
        {0x004D98CC, (uintptr_t)find},    {0x38FFFE8E, (uintptr_t)texture}, {0x7DA2F4DE, (uintptr_t)setBehind},
        {0xBBE8F063, (uintptr_t)alloc},   {0x167F6801, (uintptr_t)give},    {0x6EA3E8FF, (uintptr_t)make},
        {0xB2ECA849, (uintptr_t)surface}, {0x29FC820B, (uintptr_t)addRef},  {0x9FAF51CF, (uintptr_t)release},
        {0x87657577, (uintptr_t)page},    {0xF3A83569, (uintptr_t)raw},     {0xA5E7D5C0, (uintptr_t)attach},
        {0x105DE194, (uintptr_t)make},    {0x8D0521BE, (uintptr_t)clut},    {0xE57F91FC, (uintptr_t)addRef},
        {0xFBAF7B7F, (uintptr_t)release}};
    g_asked++;
    *fn = k.at(nid);
    return 0;
}

// The part SceShell gives of a photo of w x h (3.65: 0x23B67E to 0x23B7A8).
void photo(int w, int h) {
    int tw = 4, th = 4;
    while (tw < w) tw *= 2;
    while (th < h) th *= 2;
    float cw = (float)w, ch = (float)h;
    if (cw / 30 < ch / 17) ch = (float)(int)(cw / 30 * 17);
    else if (cw / 30 > ch / 17) cw = (float)(int)(ch / 17 * 30);
    g_page[0] = (w - cw) / 2 / tw;
    g_page[2] = cw / tw;
    const float top = (h - ch) / 2 / th, tall = ch / th;
    g_page[1] = top + tall / 17;
    g_page[3] = tall - tall / 17;
}

// Where the screen's pixel x, y (y from under the status bar) is taken from in
// our picture, as PAF draws it: the page's part of 0 to 1, times the scale.
void from(float x, float y, float* px, float* py) {
    const float* const scale = (const float*)g_behindNow + 12;
    const std::pair<int, int> side = g_sides[(void*)g_behindNow];
    const int line = (side.first + 7) & ~7, first = (int)(g_over[(void*)g_behindNow].first - (g_memory + kPalette)) / line;
    *px = (g_page[0] + x / 960 * g_page[2]) * scale[0] * line;
    *py = (g_page[1] + y / 512 * g_page[3]) * scale[1] * side.second + first;
}

// Every picture there can be behind the peel, over every photo there can be on the start
// screen through Sony's own setting: each is on the peel where the passcode screen has it,
// at the same size, to the pixel. And made of the same photo, where Sony's page has it.
// (2.0 stretched it; 2.0.1 had it a little bigger over a photo wider than the screen.)
enum Kind { SAME_PHOTO, ANOTHER, HOME };
void everyPicture() {
    // What was picked. Sony's size of it (Settings, 3.65: 0x81114836): itself up to 1024 x 1024, a
    // JPEG's exact half, quarter or eighth if that is, else what fits in 960 x 544, cut to whole pixels.
    static const int kPicked[][3] = {{960, 512, 0}, {967, 544, 0}, {1024, 512, 0}, {480, 270, 0}, {1920, 1080, 0}, {1920, 1080, 1}, {3840, 2160, 1},
                                     {2340, 1080, 0}, {2400, 1080, 0}, {1366, 768, 0}, {1920, 1024, 0}, {2560, 1080, 0}, {2858, 1080, 0},
                                     {960, 544, 0}, {960, 720, 0}, {960, 960, 0}, {640, 480, 0}, {1080, 1920, 0}, {4032, 3024, 1}, {3000, 1000, 0}};
    static const char* const kWhat[] = {"the same photo", "another picture", "the home screen's"};
    for (int kind : {SAME_PHOTO, ANOTHER, HOME}) {
        printf("wallpaper: %s, over a photo on the start screen\n", kWhat[kind]);
        for (auto& from_ : kPicked) {
            int p[2] = {from_[0], from_[1]};
            if (p[0] > 1024 || p[1] > 1024) {
                int n = 2;
                while (from_[2] && n < 8 && (p[0] % n || p[1] % n || p[0] / n > 1024 || p[1] / n > 1024)) n *= 2;
                if (from_[2]) p[0] /= n, p[1] /= n;
                else if (p[1] / (p[0] / 960.f) <= 544) p[1] = (int)(p[1] / (p[0] / 960.f)), p[0] = 960;
                else p[0] = (int)(p[0] / (p[1] / 544.f)), p[1] = 544;
            }
            restart(kind == HOME ? WALLPAPER_HOME : WALLPAPER_OWN);
            g_refs.clear();
            const int whole = wholeWidth(from_[0], from_[1]);
            if (kind == SAME_PHOTO && whole) g_files.insert(OWN_PICTURE_WHOLE_FILE);
            g_shownInFile = whole;
            g_reg[0] = 1, g_reg[1] = p[0], g_reg[2] = p[1];
            ticksTo(13 * kSecond);
            g_page[0] = g_page[1] = 0, g_page[2] = g_page[3] = 1;
            setUp();  // (its photo comes a little later)
            tick();
            // Until its photo is there the page is the whole of its texture: ours in its place, to
            // the 16 pixels a texture can begin at, and never past a line's end.
            bool before = ours() && g_behindNow == g_behind;
            {
                const int c = g_sides[g_whole].first, l = (c + 7) & ~7;
                const float sx = ((const float*)g_behind)[12];
                const int at = (int)(g_over[g_behind].first - (g_memory + kPalette)) % l;
                for (int x = 0; x <= 960; x += 60)
                    before &= fabsf((at + x / 960.f * sx * l) / c - ((x - 480.f) / wallpaperWide() + 0.5f)) * wallpaperWide() < 16.5f * wallpaperWide() / c;
                before &= at % 16 == 0 && at + sx * l < l + 0.01f;
            }
            photo(p[0], p[1]);
            tick();
            int tw = 4, th = 4;
            while (tw < p[0]) tw *= 2;
            while (th < p[1]) th *= 2;
            const int cols = g_sides[g_whole].first, line = (cols + 7) & ~7;
            const uint8_t* const pixels = g_memory + kPalette;
            float worst = 0, off = 0;
            bool lie = true;
            for (int y = 0; y <= 512; y += 64)
                for (int x = 0; x <= 960; x += 60) {
                    float ox, oy;
                    from((float)x, (float)y, &ox, &oy);
                    // Of all of ours, 0 to 1: on the peel, Sony's page, on the passcode screen.
                    const float ux = ox / cols, uy = oy / 544, wide = wallpaperWide();
                    const float sx = (g_page[0] + x / 960.f * g_page[2]) * tw / p[0], sy = (g_page[1] + y / 512.f * g_page[3]) * th / p[1];
                    const float kx = (x - 480.f) / wide + 0.5f, ky = (y + 32) / 544.f;
                    if (kind == SAME_PHOTO && whole) worst = std::max(worst, std::max(fabsf(ux - sx) * wide, fabsf(uy - sy) * 544));
                    off = std::max(off, std::max(fabsf(ux - kx) * wide, fabsf(uy - ky) * 544));
                }
            // The file's own pixels in their places, and its edges in the room beside them.
            const int side = (cols - 960) / 2;
            for (int y = 0; y < 544; y += 17)
                for (int x = 0; x < line; x++) {
                    const int of = std::min(std::max(x - side, 0), 959);
                    lie &= pixels[y * line + x] == (uint8_t)((sizeof(PictureHead) + kPalette + y * 960 + of) % 251);
                }
            // 960 of ours are 960 of the screen: 0.1% at most for whole pixels at the sides.
            const float size = wallpaperWide() / cols * (cols == 960 ? 960 / wallpaperWide() : 1);
            char what[200];
            snprintf(what, sizeof(what), "%d x %d (Sony's %d x %d), %.1f wide, %d at each side: %.2f pixels from the passcode screen, %.2f from Sony's page",
                     from_[0], from_[1], p[0], p[1], wallpaperWide(), side, off, worst);
            check(before && worst < 0.1f && off < 0.6f && lie && fabsf(size - 1) < 0.0012f && ours() && g_taken.size() == 1 && (cols > 960) == (wallpaperWide() > 961 && !(kind == SAME_PHOTO && whole)), what);
            wallpaperGone();
            ticksTo(fake::now + 7 * kSecond);
            bool held = !g_taken.empty() || g_fitted;
            for (auto& r : g_refs) held |= r.second && r.first != &g_blue;
            if (held) check(false, "not all of it given back once the start screen has gone");
        }
    }
    printf("wallpaper: no photo of Sony's on the start screen\n");
    for (int i = 0; i < 4; i++) {
        restart(WALLPAPER_OWN);
        g_files.insert(OWN_PICTURE_WHOLE_FILE);
        g_shownInFile = 1020;
        g_reg[0] = i == 0 ? 0 : i == 1 ? 2 : 1, g_reg[1] = i == 3 ? 4096 : 960, g_reg[2] = i == 3 ? 200 : 512;
        if (i == 2) g_files.erase(OWN_PICTURE_WHOLE_FILE);
        ticksTo(13 * kSecond);
        g_page[0] = g_page[1] = 0, g_page[2] = g_page[3] = 1;
        if (i == 2) g_page[2] = NAN;
        setUp();
        tick();
        static const char* const kWhat2[] = {"Sony's own start screen: as it is", "a theme's: as it is", "a part that makes no sense: as it is, nothing breaks", "a photo wider than any surface: as it is"};
        check(ours() && g_behindNow == g_behind && (i == 2 || wallpaperWide() == 960), kWhat2[i]);
    }
    // Another photo set and the Vita locked again at once, ours still in memory for the one before.
    restart(WALLPAPER_OWN);
    g_reg[0] = 1, g_reg[1] = 960, g_reg[2] = 544;
    ticksTo(13 * kSecond);
    g_page[0] = g_page[1] = 0, g_page[2] = g_page[3] = 1;
    setUp();
    tick();
    const bool narrow = ours() && wallpaperWide() == 960;
    wallpaperGone();
    ticksTo(fake::now + kSecond);
    g_reg[1] = 1024, g_reg[2] = 512;
    setUp();
    ticksTo(fake::now + 5 * kSecond);
    check(narrow && ours() && wallpaperWide() > 1080 && g_taken.size() == 1, "another photo set and locked at once: made again for that one");
    // The whole file cut short: the other one.
    restart(WALLPAPER_OWN);
    g_files.insert(OWN_PICTURE_WHOLE_FILE);
    g_shownInFile = 1020;
    g_wholeCut = 1;
    g_reg[0] = 1, g_reg[1] = 1020, g_reg[2] = 544;
    ticksTo(13 * kSecond);
    setUp();
    tick();
    check(ours() && g_side > 0, "the whole file cut short: its middle shown");
    g_wholeCut = 0;
    g_page[0] = g_page[1] = 0, g_page[2] = g_page[3] = 1;
}

int main() {
    for (int s : {WALLPAPER_HOME, WALLPAPER_OWN}) {
        printf("wallpaper: %s\n", s == WALLPAPER_OWN ? "own picture" : "Home Screen");
        // As on a PCH-1000: the start screen 5 s and more after our first round.
        restart(s);
        ticksTo(13 * kSecond);
        check(!g_behindNow, "nothing of PAF's changed before the start screen");
        setUp();
        check(ours(), "the first start screen has the picture as its setup ends");
        ticksTo(20 * kSecond);
        check(ours() && g_taken.size() == 1, "and keeps it");
        wallpaperGone();
        ticksTo(27 * kSecond);
        check(!ours() && g_taken.empty(), "Sony's blue is back and the memory free once it has gone");
        setUp();
        ticksTo(28 * kSecond);
        check(ours(), "the next start screen has it too");

        restart(s);
        g_cardAt = 60 * kSecond;
        ticksTo(13 * kSecond);
        setUp();
        check(ours(), "at once with the memory card not there yet");

        restart(s);
        g_busyTo = 30 * kSecond;
        ticksTo(13 * kSecond);
        setUp();
        check(ours(), "at once with SceShell too busy for its lowest threads");

        restart(s);  // the hook puts our round on SceShell's loop then
        setUp();
        ticksTo(fake::now + 100 * kMs);
        check(ours(), "within 0.1 s when the start screen comes before our first round");

        restart(s);
        g_files.clear();
        ticksTo(12 * kSecond);
        g_files = {OWN_PICTURE_FILE, HOME_PICTURE_FILE};  // moved there, or made, meanwhile
        ticksTo(15 * kSecond);
        setUp();
        check(ours(), "at once when the file came late");

        restart(s);
        g_files.clear();
        ticksTo(13 * kSecond);
        setUp();
        ticksTo(40 * kSecond);
        check(!ours() && g_taken.empty(), "Sony's blue with no file");

        restart(s);
        ticksTo(10 * kSecond);
        check(g_taken.size() == 1, "read ahead of the start screen");
        ticksTo(80 * kSecond);
        check(g_taken.empty() && !g_behindNow, "given back when none comes for a minute");
        setUp();
        ticksTo(fake::now + 100 * kMs);
        check(ours(), "and read for one that does");
    }
    printf("wallpaper: another picture made for the home screen\n");
    restart(WALLPAPER_HOME);
    ticksTo(13 * kSecond);
    setUp();
    const void* const before = g_behindNow;
    int reads = g_fds;
    g_madeNow++;
    ticksTo(fake::now + 30 * kSecond);
    check(ours() && g_behindNow == before && g_fds == reads, "while the start screen is up: the one there stays");
    wallpaperGone();
    ticksTo(fake::now + 500 * kMs);
    setUp();
    ticksTo(fake::now + 1500 * kMs);
    check(ours() && g_fds == reads + 1 && g_taken.size() == 1, "the next start screen has it, half a second later too");
    reads = g_fds;
    wallpaperGone();
    ticksTo(fake::now + 500 * kMs);
    setUp();
    check(ours() && g_fds == reads, "and it is read once");
    everyPicture();
    printf("wallpaper: Default\n");
    restart(WALLPAPER_DEFAULT);
    ticksTo(13 * kSecond);
    setUp();
    ticksTo(20 * kSecond);
    check(!ours() && !g_asked && g_taken.empty() && fake::threads.empty(), "nothing looked up, read or changed");
    printf("wallpaper: Home Screen, the Vita's own theme on\n");
    g_themeOn = false;
    restart(WALLPAPER_HOME);
    ticksTo(13 * kSecond);
    setUp();
    ticksTo(20 * kSecond);
    check(!ours() && !g_asked && g_taken.empty() && fake::threads.empty(), "Sony's blue, nothing looked up, read or changed");
    wallpaperGone();
    ticksTo(27 * kSecond);
    g_themeOn = true;
    setUp();
    ticksTo(28 * kSecond);
    check(ours(), "a theme picked: its picture at the next start screen");
    wallpaperGone();
    ticksTo(29 * kSecond);
    g_themeOn = false;
    setUp();
    ticksTo(30 * kSecond);
    check(!ours(), "back to the Vita's own: Sony's blue at the next one");
    wallpaperGone();
    ticksTo(40 * kSecond);
    check(!ours() && g_taken.empty(), "and the memory free");
    if (g_failed) printf("wallpaper_start: %d check(s) FAILED\n", g_failed);
    return g_failed != 0;
}
