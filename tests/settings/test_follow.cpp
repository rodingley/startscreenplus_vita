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
static bool g_writing, g_looking, g_unreadable;
static void between();  // the thread may come in at any step of Settings' write

static void step() {
    g_calls++;
    if (g_writing && !g_looking) between();
}
SceUID sceIoOpen(const char* path, int flags, int) {
    step();
    if (!g_files.count(path) && !(flags & SCE_O_CREAT)) return (int)0x80010002;
    if (g_unreadable && !(flags & SCE_O_CREAT)) return (int)0x80010005;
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
int sceIoSyncByFd(SceUID, int) { return 0; }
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

static std::string g_theme = "ux0:theme/one";
int sceRegMgrGetKeyInt(const char*, const char*, int* value) { return *value = 2, 0; }
int sceRegMgrGetKeyStr(const char*, const char* name, char* value, SceSize size) {
    if (strcmp(name, "current_theme")) abort();
    snprintf(value, size, "%s", g_theme.c_str());
    return 0;
}

// ── SceShell: its UI loop and the home picture's thread, as home_picture.cpp ─
static HomeFollow g_follow;
static int g_last = -1, g_wanted, g_page, g_made, g_rests, g_rounds;  // g_page: shown (-1: can't be told); g_made: the last one the file was made for
static int64_t g_threadAt;
static bool g_woken, g_canTell, g_inSettings;  // g_inSettings: the Settings app is in front
static bool chosen() { return settingsWallpaperNow() == WALLPAPER_HOME; }
static void threadRuns() {
    g_looking = true;
    g_rounds++;
    const bool read = settingsLook(g_now);
    const int page = homePageOf(g_wanted, g_last);
    if (chosen() && page >= 0 && homeRound(g_rests, g_woken, read, false)) g_made = page;
    g_woken = false;
    g_looking = false;
    g_threadAt = g_now + homeRest(chosen(), g_inSettings);
}
static void between() {
    if (rand() % 4 == 0) threadRuns();
}
static void pass(int64_t us) {  // time goes by, 16 ms a round of the UI loop
    for (const int64_t end = g_now + us; g_now < end; g_now += 16667) {
        if (homeLookDue(g_follow, g_now)) homeLooked(g_follow, g_page, g_canTell);
        if (homeTold(g_follow, settingsHomeSet(), g_wanted, g_last)) g_woken = true;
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

static void putOn(const char* theme) {  // in Settings: SceShell's hook, then its thread at once
    g_theme = theme;
    settingsThemePicked();
    threadRuns();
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
        g_page = g_last = g_wanted = -1;
        g_follow = HomeFollow();  // as SceShell has just started
        g_made = -1;
        choose(WALLPAPER_HOME);
        pass(tell ? 8000000 : 6000000);
        want(g_made == (tell ? -1 : 0), "no page: the first one's, after a while if it may come yet");
        pass(10000000);
        want(g_made == 0, "no page at all: the first one's");
        choose(WALLPAPER_DEFAULT);
        pass(10100000);
    }
    // A theme changed in Settings: its picture is made within the second, from the Vita's own too, and
    // looked over again soon after, as the list may be written later.
    g_canTell = g_inSettings = true;
    for (int round = 0; round < 1000; round++) {
        g_page = rand() % 10;
        g_theme = round & 1 ? "vs0:data/internal/theme" : "ux0:theme/one";
        choose(WALLPAPER_HOME);
        pass(16000000 + rand() % 2000000);
        g_theme = round & 2 ? "ux0:theme/two" : "ux0:customtheme/three";
        g_made = -1;
        pass(1000000);
        want(g_made == g_page, "another theme in Settings: its picture within a second");
        g_made = -1;
        pass(2100000);
        want(g_made == g_page, "and looked over again soon after");
    }
    // The Vita's own theme since it started, another put on in Settings (on the Vita, 30 Dec 2026: the
    // page wasn't followed without a theme, and the picture before was there).
    for (int round = 0; round < 1000; round++) {
        choose(WALLPAPER_DEFAULT);
        pass(3100000);
        g_wanted = g_last = -1;
        g_follow = HomeFollow();
        g_theme = "";
        choose(WALLPAPER_HOME);
        const int page = g_page = rand() % 10;
        pass(16000000 + rand() % 2000000);
        want(!chosen() && settingsHomeSet(), "the Vita's own theme: Default, though the theme's is set");
        g_page = -1;
        pass(rand() % 20000000);
        g_theme = "ux0:theme/two";
        g_made = -1;
        pass(1000000);
        want(g_made == page, "from the Vita's own theme to another: its picture within a second");
    }
    // With none on for a moment while it is put on, and the home screen's page not to be told with
    // Settings in front of it (on the Vita, 30 Dec 2026: ten seconds later the picture before was
    // still there).
    for (int round = 0; round < 1000; round++) {
        const int page = g_page = rand() % 10;
        g_theme = "ux0:theme/one";
        choose(WALLPAPER_HOME);
        pass(16000000 + rand() % 2000000);
        g_page = -1;
        pass(rand() % 3000000);
        g_theme = "";
        pass(rand() % 4000000);
        g_theme = "ux0:theme/two";
        g_made = -1;
        pass(1000000);
        want(g_made == page, "another theme, none for a moment: its picture within a second");
    }
    g_inSettings = false;
    // The Vita's own theme and others in turn, whatever was chosen: the theme's picture is
    // Default without one and back with the next, by itself; the others stay.
    g_canTell = true;
    int slowest = 0;
    for (int round = 0; round < 1000; round++) {
        const int set = rand() % 3;
        g_page = rand() % 10;
        g_theme = "ux0:theme/one";
        choose(set);
        pass(16000000);
        const std::string file = g_files[SETTINGS_PATH].text;
        g_theme = rand() % 2 ? "" : "vs0:data/internal/theme";
        settingsLoad();  // at once, a start screen
        want(settingsWallpaper() == (set == WALLPAPER_HOME ? (int)WALLPAPER_DEFAULT : set), "the Vita's own theme: Default for the theme's, the others as they are");
        pass(rand() % 9000000);
        want(settingsWallpaperNow() == settingsWallpaper(), "and in between");
        g_made = -1;
        pass(30000000);
        want(g_made < 0 && (set != WALLPAPER_HOME || g_wanted == g_page), "the page is followed then, for the next theme, and nothing is made");
        g_made = -1;
        g_theme = "ux0:theme/two";
        const int64_t from = g_now;
        while (set == WALLPAPER_HOME && g_made != g_page && g_now - from < 30000000) pass(16667);
        if ((int)((g_now - from) / 1000) > slowest) slowest = (int)((g_now - from) / 1000);
        want(set != WALLPAPER_HOME || g_made == g_page, "the next theme: its picture is asked for");
        settingsLoad();
        want(settingsWallpaper() == set && g_files[SETTINGS_PATH].text == file, "and shown; the setting was never written");
    }
    // A theme put on takes Peel Background with it, whatever was picked, a photo too, as Sony's start
    // screen: its picture, there at once, or Default with the Vita's own; nothing else of the file changes,
    // and what is picked after it stays. The page is known though another choice was on.
    g_inSettings = true;
    for (int round = 0; round < 3000; round++) {
        const int set = rand() % 3;
        g_page = rand() % 10;
        g_theme = rand() % 2 ? "ux0:theme/one" : "";
        choose(set);
        pass(9000000);
        const int page = g_page;
        g_page = -1;  // Settings in front
        pass(rand() % 9000000);
        static const char* const themes[] = {"ux0:theme/one", "ux0:customtheme/three", "pd0:theme", "vs0:data/internal/theme", ""};
        const int which = rand() % 5, to = which < 3 ? WALLPAPER_HOME : WALLPAPER_DEFAULT;
        g_made = -1;
        putOn(themes[which]);
        Settings s;
        want(settingsRead(s) > 0 && s.wallpaper == to, "a theme put on: Peel Background goes with it");
        want(s.glass == GLASS_DARK && s.music == 1 && s.notifications == 1 && s.backButton == 1 && s.peelZoom == 1 && s.primaryPanel == PRIMARY_NOTIFICATIONS, "and no other setting");
        want(settingsWallpaperNow() == to, "for the next start screen at once");
        if (which < 3 && set != WALLPAPER_HOME) want(g_made == page, "its picture made in \"Please wait\", the page last seen");
        pass(rand() % 9000000);
        want(settingsWallpaperNow() == to, "and it stays");
        choose(WALLPAPER_OWN);
        pass(3100000);
        want(settingsWallpaperNow() == WALLPAPER_OWN, "a photo picked after it stays");
    }
    // With no file yet, and with one that can't be read: never written over.
    g_files.clear();
    g_theme = "";
    putOn("");
    want(g_files.empty(), "no file and the Vita's own theme: nothing to write");
    putOn("ux0:theme/one");
    want(settingsWallpaperNow() == WALLPAPER_HOME && g_files.size() == 1, "no file: made for the theme");
    choose(WALLPAPER_OWN);
    pass(3100000);
    const std::string before = g_files[SETTINGS_PATH].text;
    g_unreadable = true;
    settingsThemePicked();
    g_unreadable = false;
    want(g_files[SETTINGS_PATH].text == before && g_files.size() == 1, "one that can't be read isn't written over");
    if (bad) return 1;
    printf("follow: 3000 themes put on, Peel Background with each\n");
    printf("follow: 1000 changes of theme, the next one's picture asked for within %.1f s\n", slowest / 1000.0);
    printf("follow: 3000 choices of Home Screen, each page asked for within %.1f s, the start screen's settings as they were\n", most / 1000.0);
    return 0;
}
