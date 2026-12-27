// The picture behind the first start screen after a restart, every make:
// src/wallpaper.cpp itself, with PAF, the files, the clock and SceShell's threads
// made up here. Sony's setup of the start screen puts its own blue there; as
// wallpaperScreen returns, still inside that setup, ours has to be there.
// And with a photo of the user's own on the start screen, where each of its
// pixels then lies (src/peel_fit.h; 2.0 showed it stretched).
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

namespace {

// ── The Vita ────────────────────────────────────────────────────────────────
const SceInt64 kMs = 1000, kSecond = 1000000;
int g_setting;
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
    ((float*)self)[12] = ((float*)self)[13] = 1;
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
    g_nextTry = g_lastUsed = g_nextBack = g_goneAt = 0;
#ifndef BEFORE_READ_AHEAD
    g_begun = false;
    g_ahead = 0;
#endif
    fake::now = 7 * kSecond;
}

}  // namespace

void logLine(const char*, ...) {}
bool peelMoving() { return false; }
bool peelPart(float* part) {
    memcpy(part, g_page, sizeof(g_page));
    return true;
}
int homePictureMade() { return 0; }
void wallpaperPasscodeTick(paf::graph::Surface*) {}
void wallpaperPasscodeScreen() {}
bool g_under;  // the page under the start screen has the picture
bool wallpaperPasscodeShowing() { return false; }
bool wallpaperPasscodeUnder() { return g_under; }
int settingsWallpaper() { return g_setting; }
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
    return g_fds;
}
int sceIoRead(SceUID fd, void* p, SceSize n) {
    const SceOff at = g_open.at(fd);
    memset(p, 7, n);
    if (n == sizeof(PictureHead)) {
        const Size& s = kSizes[at ? 1 : 0];
        const PictureHead h = {{'S', 'S', 'P', 'W'}, 1, (uint16_t)s.w, (uint16_t)s.h, (uint32_t)s.w};
        memcpy(p, &h, sizeof(h));
    }
    g_open[fd] += n;
    return (int)n;
}
SceOff sceIoLseek(SceUID fd, SceOff at, int from) { return g_open.at(fd) = from == SCE_SEEK_END ? kOwnPictureSize : at; }
int sceIoClose(SceUID fd) { return g_open.erase(fd) ? 0 : -1; }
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
    const int first = (int)(g_over[(void*)g_behindNow].first - (g_memory + kPalette)) / 960;
    *px = (g_page[0] + x / 960 * g_page[2]) * scale[0] * side.first;
    *py = (g_page[1] + y / 512 * g_page[3]) * scale[1] * side.second + first;
}

void photos() {
    printf("wallpaper: a photo on the start screen\n");
    // Sizes Sony's Settings app makes of photos: 30:17, 4:3, 16:9, upright, square, small, very wide.
    static const int kPhotos[][2] = {{960, 544}, {960, 720}, {967, 544}, {960, 1706}, {960, 960}, {640, 480}, {480, 272}, {1024, 512}, {1269, 544}};
    restart(WALLPAPER_OWN);
    g_refs.clear();
    ticksTo(13 * kSecond);
    setUp();
    for (auto& p : kPhotos) {
        photo(p[0], p[1]);
        tick();
        float x0, y0, x1, y1, xm, ym;
        from(0, 0, &x0, &y0);
        from(960, 512, &x1, &y1);
        from(480, 256, &xm, &ym);
        const float across = (x1 - x0) / 960, down = (y1 - y0) / 512, extra = 1 + 2 * g_page[0] / g_page[2];
        char what[120];
        snprintf(what, sizeof(what), "%d x %d: from %.1f %.1f to %.1f %.1f", p[0], p[1], x0, y0, x1, y1);
        check(fabsf(across - down) < 0.0005f && fabsf(xm - 480) < 0.6f && fabsf(ym - 288) < 0.6f && fabsf(across * extra - 1) < 0.0005f &&
                  x0 > -0.6f && x1 < 960.6f && y0 > 31.4f && y1 < 544.6f && ours() && g_taken.size() == 1,
              what);
    }
    g_page[0] = g_page[1] = 0, g_page[2] = g_page[3] = 1;
    tick();
    check(g_behindNow == g_behind, "as it is again with a theme");
    g_page[2] = NAN;
    tick();
    check(g_behindNow == g_behind, "and with a part that makes no sense");
    g_page[2] = 1;
    photo(960, 720);
    tick();
    check(g_behindNow == g_fitted, "a photo again");
    wallpaperGone();
    ticksTo(fake::now + 7 * kSecond);
    check(!ours() && g_taken.empty() && !g_fitted, "all of it given back once the start screen has gone");
    for (auto& r : g_refs)
        if (r.second && r.first != &g_blue) check(false, "a surface still held");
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
    photos();
    printf("wallpaper: the peel's end\n");
    restart(WALLPAPER_OWN);
    ticksTo(13 * kSecond);
    setUp();
    ticksTo(20 * kSecond);
    check(!wallpaperStays(), "the page grows as Sony's does over anything else");
    g_under = true;
    check(ours() && wallpaperStays(), "and stays where it is over the same picture");
    printf("wallpaper: Default\n");
    restart(WALLPAPER_DEFAULT);
    ticksTo(13 * kSecond);
    setUp();
    ticksTo(20 * kSecond);
    check(!ours() && !g_asked && g_taken.empty() && fake::threads.empty(), "nothing looked up, read or changed");
    check(!wallpaperStays(), "and Sony's ending as it is");
    if (g_failed) printf("wallpaper_start: %d check(s) FAILED\n", g_failed);
    return g_failed != 0;
}
