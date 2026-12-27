// SceShell following a choice made in the Settings app (every make): the
// settings file as Settings writes it (src/settings.cpp), on a card whose times
// go in steps of two seconds, looked at as the home picture's thread does
// (src/home_follow.h), by a made-up clock. The page the home screen shows must
// be asked for within seconds of the choice, whatever was chosen in between and
// at whatever step of a write the look comes; the start screen must keep the
// settings it came up with; and with nothing new, a look is one call.
#include <map>
#include <string>

#include <stdlib.h>

#include "home_follow.h"
#include "settings.h"
#include "vita.h"

void logLine(const char*, ...) {}

// ── The card and the clock ──────────────────────────────────────────────────
struct Kept {
    std::string text;
    int64_t time;
};
static std::map<std::string, Kept> g_files;
static std::map<int, std::pair<std::string, size_t>> g_open;
static int64_t g_now;  // us
static int g_nextFd, g_calls;
static bool g_writing, g_looking;
static void between();  // the thread may come in at any step of Settings' write

static void step() {
    g_calls++;
    if (g_writing && !g_looking) between();
}
SceUID sceIoOpen(const char* path, int flags, int) {
    step();
    if (!g_files.count(path) && !(flags & SCE_O_CREAT)) return -2;
    if (flags & SCE_O_TRUNC || !g_files.count(path)) g_files[path] = {"", g_now};
    g_open[++g_nextFd] = {path, 0};
    return g_nextFd;
}
int sceIoRead(SceUID fd, void* p, SceSize n) {
    step();
    auto& o = g_open.at(fd);
    const std::string t = g_files.count(o.first) ? g_files[o.first].text.substr(o.second, n) : "";
    memcpy(p, t.data(), t.size());
    o.second += t.size();
    return (int)t.size();
}
int sceIoWrite(SceUID fd, const void* p, SceSize n) {
    step();
    Kept& f = g_files[g_open.at(fd).first];
    f.text.append((const char*)p, n);
    f.time = g_now;
    return (int)n;
}
int sceIoClose(SceUID fd) {
    step();
    g_open.erase(fd);
    return 0;
}
int sceIoRemove(const char* path) {
    step();
    return g_files.erase(path) ? 0 : -2;
}
int sceIoRename(const char* from, const char* to) {
    step();
    if (!g_files.count(from) || g_files.count(to)) return -2;
    g_files[to] = g_files[from];
    g_files.erase(from);
    return 0;
}
int sceIoGetstat(const char* path, SceIoStat* st) {
    step();
    if (!g_files.count(path)) return -2;
    const int64_t s = g_files[path].time / 2000000 * 2;  // in steps of two seconds
    st->st_size = (SceOff)g_files[path].text.size();
    st->st_mtime.hour = (unsigned short)(s / 3600);
    st->st_mtime.minute = (unsigned short)(s / 60 % 60);
    st->st_mtime.second = (unsigned short)(s % 60);
    return 0;
}

// ── SceShell: its UI loop and the home picture's thread, as home_picture.cpp ─
static HomeFollow g_follow;
static int g_wanted, g_page, g_made, g_rests, g_rounds;  // g_page: shown (-1: can't be told); g_made: the last one the file was made for
static int64_t g_threadAt;
static bool g_woken, g_canTell;
static bool chosen() { return settingsWallpaperNow() == WALLPAPER_HOME; }
static void threadRuns() {
    g_looking = true;
    g_rounds++;
    const bool read = settingsLook(g_now);
    if (chosen() && g_wanted >= 0 && homeRound(g_rests, g_woken, read, false)) g_made = g_wanted;
    g_woken = false;
    g_looking = false;
    g_threadAt = g_now + homeRest(chosen());
}
static void between() {
    if (rand() % 4 == 0) threadRuns();
}
static void pass(int64_t us) {  // time goes by, 16 ms a round of the UI loop
    for (const int64_t end = g_now + us; g_now < end; g_now += 16667) {
        if (homeLookDue(g_follow, chosen(), g_now)) {
            if (homeLooked(g_follow, g_page, g_canTell)) g_wanted = g_follow.page, g_woken = true;
        } else if (!chosen()) {
            g_wanted = -1;
        }
        if (g_woken || g_now >= g_threadAt) threadRuns();
    }
}
static void choose(int wallpaper) {  // in Settings
    Settings s;
    settingsDefaults(s);
    s.wallpaper = wallpaper;
    s.glass = GLASS_DARK;
    g_writing = true;
    settingsWrite(s);
    g_writing = false;
}

static int bad;
static void want(bool ok, const char* what) {
    if (!ok && ++bad <= 20) printf("follow: FAILED: %s\n", what);
}

int main() {
    g_canTell = true;
    g_wanted = g_made = g_page = -1;
    want(settingsWallpaperNow() == -1, "before the first start screen: nothing");
    settingsLoad();  // no file: Default
    want(settingsWallpaper() == WALLPAPER_DEFAULT && settingsWallpaperNow() == WALLPAPER_DEFAULT, "no file: Default");
    g_calls = 0;
    pass(60000000);
    want(g_calls >= 19 && g_calls <= 21 && g_wanted < 0, "no file: one look every three seconds, no more");

    int most = 0;
    for (int round = 0; round < 3000; round++) {
        // Some choices one after another, then Home Screen, at any time.
        g_page = rand() % 10;
        pass(rand() % 7000000);
        for (int n = rand() % 4; n > 0; n--) {
            choose(rand() % 3);
            pass(rand() % 3000000);
        }
        const int shown = settingsWallpaper(), page = g_page;
        const float glass = settingsGlass();
        choose(WALLPAPER_HOME);
        g_made = -1;
        const int64_t from = g_now;
        while (g_made != page && g_now - from < 30000000) pass(16667);
        const int took = (int)((g_now - from) / 1000);
        if (took > most) most = took;
        want(g_made == page, "Home Screen chosen: the page shown is asked for");
        g_made = -1;  // Settings' own can have come after it
        pass(5100000);
        want(chosen() && g_made == page, "and looked over once more after Settings' own");
        want(settingsWallpaper() == shown && settingsGlass() == glass, "the start screen keeps the settings it came up with");
        if (rand() % 2) {
            settingsLoad();  // the next start screen
            want(settingsWallpaper() == WALLPAPER_HOME && settingsGlass() == 0.75f, "the next one has the new ones");
        }
        // Another page, then none that can be told (the one before stays).
        g_page = (page + 1) % 10;
        pass(4100000);
        want(g_made == g_page, "another page: asked for");
        g_made = g_page = -1;
        pass(21000000);
        want(g_made == (page + 1) % 10, "a page that can't be told: the one before stays, looked over every 20 s");
        // And not chosen any more.
        choose(1 + rand() % 2);
        pass(10100000);
        want(!chosen() && g_wanted < 0, "another choice: not followed any more");
        g_calls = 0;
        pass(30000000);
        want(g_calls >= 9 && g_calls <= 11, "nothing new: one call every three seconds");
    }
    // Never to be told: the first page's.
    for (int tell = 0; tell < 2; tell++) {
        g_canTell = tell;
        g_page = -1;
        g_made = -1;
        choose(WALLPAPER_HOME);
        pass(tell ? 8000000 : 6000000);
        want(g_made == (tell ? -1 : 0), "no page: the first one's, after a while if it may come yet");
        pass(10000000);
        want(g_made == 0, "no page at all: the first one's");
        choose(WALLPAPER_DEFAULT);
        pass(10100000);
    }
    if (bad) return 1;
    printf("follow: 3000 choices of Home Screen, each page asked for within %.1f s, the start screen's settings as they were\n", most / 1000.0);
    return 0;
}
