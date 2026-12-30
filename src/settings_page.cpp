/*
 * Settings > Theme & Background > Start Screen Plus.
 *
 * The same plugin file loads in the Settings app too (*NPXS10015 in taiHEN's
 * config.txt; the plugin adds the line itself). The page is added the way HENkaku
 * adds its own: no addresses, only functions the Settings app imports, all
 * the same on every firmware (3.60 to 3.74):
 * - Settings lays each page out from an XML text (scePafMiscLoadXmlLayout).
 *   Theme & Background's (plugin theme_settings_plugin, the same text on
 *   every firmware) gets one more row, under Start Screen.
 * - The rows' values are registry keys of our own, /CONFIG/STARTSCREENPLUS/...,
 *   answered here from the settings file; the registry is never touched.
 * - The rows' words are answered here.
 * Every other page, key and word passes on unchanged, other plugins' too.
 * A row that would do nothing isn't there (settings_rows.h): Settings asks the
 * page's owner about each row as it makes a page, and the owner has a row looked
 * at again once a switch it depends on is set (Closed Captions, 0x8100B9F8).
 * Theme & Background answers through a table of functions, in Settings' own
 * memory: ours stand in two of its places and pass every other row on.
 * Peel Background is a page like Sony's Start Screen page (picture_page.cpp),
 * with a second one that shows a choice before it's set, as Sony's has; or a
 * list when that can't be made. The photo choice opens Sony's own picture list
 * (own_picture.cpp), and the home screen's makes its file at once
 * (home_picture_file.cpp).
 * Sony's code for the page passes over rows it doesn't know (read in 3.65's
 * Settings app: 0x8110E586, 0x8110E7A8, 0x8110EA4E).
 */
#include <psp2/io/fcntl.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/registrymgr.h>
#include <taihen.h>

#include <stdint.h>

#include "home_picture_file.h"
#include "own_picture.h"
#include "peel_page.h"
#include "picture_page.h"
#include "settings.h"
#include "settings_page.h"
#include "settings_rows.h"
#include "settings_words.h"

void logLine(const char* fmt, ...);  // main.cpp
// sysmem_stub.S
extern "C" SceUID ssm_sceKernelAllocMemBlock(const char* name, int type, SceSize size, const void* opt);
extern "C" int ssm_sceKernelFreeMemBlock(SceUID uid);
extern "C" int ssm_sceKernelGetMemBlockBase(SceUID uid, void** base);

namespace {

#define CATEGORY "/CONFIG/STARTSCREENPLUS"
#define ROW(kind, name, hint) \
    "      <" kind " id=\"ssp_" name "\" title=\"msg_ssp_" name "\"" hint " icon=\"tex_spanner\" key=\"" CATEGORY "/" name "\""
#define HINT(name) " hint=\"msg_ssp_" name "_hint\""
#define CHOICE(name, value) \
    "        <list_item id=\"ssp_" name "\" title=\"msg_ssp_" name "\" value=\"" value "\"/>\n"
// A choice in the words of another row.
#define CHOICE_AS(name, word, value) \
    "        <list_item id=\"ssp_" name "\" title=\"msg_ssp_" word "\" value=\"" value "\"/>\n"

const char kPage[] =
    "    <setting_list id=\"" OUR_PAGE_ID "\" title=\"msg_ssp_start_screen_plus\" icon=\"tex_spanner\">\n"
    ROW("toggle_switch", "music", HINT("music")) "/>\n"
    ROW("toggle_switch", "notifications", HINT("notifications")) "/>\n"
    ROW("list", "primary_panel", HINT("primary_panel")) ">\n"
    CHOICE_AS("primary_notifications", "notifications", "0")
    CHOICE_AS("primary_music", "music", "1")
    "      </list>\n"
    ROW("list", "glass", HINT("glass")) ">\n"
    CHOICE("glass_solid", "3")  // in the order of Sony's own ("Window Opacity", 3.65: 0x8123A110)
    CHOICE("glass_dark", "2")
    CHOICE("glass_standard", "1")
    CHOICE("glass_light", "0")
    CHOICE("glass_clear", "4")
    "      </list>\n";

// Peel Background, as a page of pictures: one row, for picture_page.cpp to fill.
const char kPeelPage[] = "      <setting_list id=\"" PICTURE_PAGE_ID "\" title=\"msg_ssp_wallpaper\"" HINT("wallpaper")
                         " icon=\"tex_spanner\">\n"
                         "        <user_custom id=\"" PICTURE_ROW_ID "\"/>\n"
                         "      </setting_list>\n";
// Its second page: beside Theme & Background's own, as Sony's is, not in one.
const char kSetPage[] = "  <setting_list id=\"" PICTURE_SET_PAGE_ID "\" title=\"\">\n"
                        "    <user_custom id=\"" PICTURE_SET_ROW_ID "\"/>\n"
                        "  </setting_list>\n\n";
const char kLayoutEnd[] = "</system_settings>";

// And as a list, of the same choices.
const char kPeelList[] = ROW("list", "wallpaper", HINT("wallpaper")) ">\n" PEEL_ORDER(CHOICE) "      </list>\n";
const char kPeelListNoTheme[] = ROW("list", "wallpaper", HINT("wallpaper")) ">\n" PEEL_ALWAYS(CHOICE) "      </list>\n";

const char kPageEnd[] =
    ROW("toggle_switch", "peel_zoom", HINT("peel_zoom")) "/>\n"
    ROW("toggle_switch", "back_button", HINT("back_button")) "/>\n"
    "    </setting_list>\n\n";

// The words follow the system language (settings_words.h), read when Settings
// starts, as Settings itself does; English when it can't be read.
int g_language = LANG_ENGLISH_US;

void readLanguage() {
    int l = -1;
    const int rc = sceRegMgrGetKeyInt("/CONFIG/SYSTEM", "language", &l);
    g_language = rc >= 0 && l >= 0 && l < kLanguages ? l : LANG_ENGLISH_US;
    if (rc < 0 || l != g_language)
        logLine("settings page: language %d (0x%08X): English", l, (unsigned)rc);
}

// ── The settings ────────────────────────────────────────────────────────────
Settings g_shown;  // as the page shows them
bool g_haveFile;

Settings& shown() {
    if (!g_haveFile) {
        settingsRead(g_shown);
        g_haveFile = true;
    }
    return g_shown;
}

// Our pages have been left: read again for the next time, as a theme put on in between
// changes Peel Background (settingsThemePicked, in SceShell).
void pagesLeft() { g_haveFile = false; }

// Saved, or under 0 and as it was. In the file as it is now, for the same reason.
int save(int i, int value) {
    Settings s, file;
    s = shown();
    if (settingsRead(file) > 0) s = file;
    *settingsField(s, i) = value;
    const int rc = settingsWrite(s);
    if (rc >= 0) g_shown = s;
    logLine("settings page: %s set to %d, %s (0x%08X)", settingsKey(i), value, rc < 0 ? "NOT saved" : "saved", (unsigned)rc);
    return rc;
}

// Another theme than the Vita's own is on: asked for at every tick, looked up twice a second.
bool themeOn() {
    static SceInt64 at;
    static bool on;
    const SceInt64 now = sceKernelGetProcessTimeWide();
    if (at && now - at < 500000) return on;
    at = now;
    return on = settingsThemeOn();
}

int indexOf(const char* name) {
    for (int i = 0; name && i < kSettings; i++)
        if (!sceClibStrcmp(name, settingsKey(i))) return i;
    return -1;
}

// Peel Background's setting: saved, or as it was.
int setPeel(int value) { return save(indexOf("wallpaper"), value); }

// The photo list is over. Only a photo that is there, made, sets anything.
void picked(OwnPictureResult result, void*) {
    const bool made = result == OWN_PICTURE_DONE;
    const int rc = made ? setPeel(afterPhoto(shown().wallpaper, made)) : 0;
    if (rc < 0) sonysError(rc);
    else if (made) picturePageNewPicture();
}

// The home screen's picture was chosen: its file is made now, so the first
// start screen has it at once; SceShell only starts on it there. On a thread of
// the lowest priority; closed before it's done, SceShell makes it.
enum { HOME_IDLE, HOME_MAKING, HOME_AGAIN };
int g_home;  // changed by atomics only
volatile bool g_homeStop;

bool homeWanted() { return !g_homeStop && g_shown.wallpaper == WALLPAPER_HOME; }

int homeThread(SceSize, void*) {
    int making;
    do {
        __atomic_store_n(&g_home, HOME_MAKING, __ATOMIC_SEQ_CST);
        if (homeWanted()) homePictureMake({HOME_PICTURE_FILE ".settings.new", false, homeWanted}, picturePageHome());
        making = HOME_MAKING;  // or chosen again meanwhile
    } while (!__atomic_compare_exchange_n(&g_home, &making, HOME_IDLE, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
    return sceKernelExitDeleteThread(0);
}

void makeHomePicture() {
    if (__atomic_exchange_n(&g_home, HOME_AGAIN, __ATOMIC_SEQ_CST) != HOME_IDLE) return;
    SceUID t = sceKernelCreateThread("StartScreenPlusHome", homeThread, 191, 0x4000, 0, 0, NULL);
    if (t < 0) t = sceKernelCreateThread("StartScreenPlusHome", homeThread, 0x10000100, 0x4000, 0, 0, NULL);
    const int rc = t < 0 ? t : sceKernelStartThread(t, 0, NULL);
    if (rc >= 0) return;
    if (t >= 0) sceKernelDeleteThread(t);
    __atomic_store_n(&g_home, HOME_IDLE, __ATOMIC_SEQ_CST);
    logLine("settings page: no thread for the home screen's picture (0x%08X)", (unsigned)rc);
}

// Settings is closing: it stops within a few rows.
void stopHomePicture() {
    g_homeStop = true;
    for (int i = 0; i < 100 && __atomic_load_n(&g_home, __ATOMIC_SEQ_CST) != HOME_IDLE; i++) sceKernelDelayThread(10000);
}

// A choice of Peel Background's, on the page: under 0, not saved.
int choosePeel(int value) {
    if (value == WALLPAPER_OWN) return ownPicturePick(0, picked, NULL), 0;
    if (shown().wallpaper == value) return 0;
    const int rc = setPeel(value);
    if (rc >= 0 && value == WALLPAPER_HOME) makeHomePicture();
    return rc;
}
int chosenPeel() { return peelWith(shown().wallpaper, themeOn()); }
int savedPeel() { return shown().wallpaper; }

bool startsWith(const char* s, const char* with, unsigned n) { return s && !sceClibStrncmp(s, with, n); }

bool ours(const char* category) {
    const unsigned n = sizeof(CATEGORY) - 1;
    return startsWith(category, CATEGORY, n) && (!category[n] || category[n] == '/');
}

// One of our words in the system language, or NULL.
const char16_t* wordFor(const char* id) {
    for (unsigned i = 0; i < kWordsNum; i++)
        if (!sceClibStrcmp(id, kWords[i].id)) return kWords[i].text[g_language];
    return NULL;
}
const char16_t* wordOf(const char* id) {
    const char16_t* text = wordFor(id);
    return text ? text : u"";
}
int language() { return g_language; }

// ── The rows that come and go ───────────────────────────────────────────────
typedef int (*VisibleFn)(const char* id, bool* visible);
typedef int (*ChangedFn)(const char* id, const char* value, void* row);
const uint32_t kVisible = 0xC, kChanged = 0x1C;  // their places in the table
uintptr_t* g_places;     // the table
VisibleFn g_sonysVisible;
ChangedFn g_sonysChanged;
int g_shows[kRowsThatGo];  // as Settings was last told: -1 not yet

int visibleOurs(const char* id, bool* visible) {
    const int rc = g_sonysVisible(id, visible);
    for (int i = 0; id && visible && i < kRowsThatGo; i++) {
        if (sceClibStrcmp(id, kRowThatGoes[i])) continue;
        g_shows[i] = *visible = rowShows(i, shown(), settingsPanelsThemed());
    }
    return rc;
}

// After a switch is set (setIntHook) and shows it: SetVisible's own name isn't
// known; it asks visibleOurs, then puts the row in or takes it out.
int changedOurs(const char* id, const char* value, void* row) {
    const int rc = g_sonysChanged(id, value, row);
    if (!id || (sceClibStrcmp(id, kRowThatMakes[0]) && sceClibStrcmp(id, kRowThatMakes[1]))) return rc;
    static uintptr_t again;
    if (!again && taiGetModuleExportFunc("SceSystemSettingsCore", 0x4562B26E, 0x84029629, &again) < 0) again = 0;
    const bool theme = settingsPanelsThemed();
    for (int i = 0; again && i < kRowsThatGo; i++) {
        const bool to = rowShows(i, shown(), theme);
        if (g_shows[i] < 0 || g_shows[i] == to) continue;
        const int done = ((int (*)(const char*, bool))again)(kRowThatGoes[i], false);
        logLine("settings page: %s %s (0x%08X)", kRowThatGoes[i], to ? "there" : "gone", (unsigned)done);
    }
    return rc;
}

// In SceSettings: its code (segment 0) or its memory (segment 1).
bool inSettings(uintptr_t at, int segment) {
    static SceKernelModuleInfo mi;
    if (!mi.size) {
        tai_module_info_t ti;
        sceClibMemset(&ti, 0, sizeof(ti));
        ti.size = sizeof(ti);
        mi.size = sizeof(mi);
        if (taiGetModuleInfo("SceSettings", &ti) < 0 || sceKernelGetModuleInfo(ti.modid, &mi) < 0) mi.size = 0;
    }
    const uintptr_t from = (uintptr_t)mi.segments[segment].vaddr;
    return mi.size && at >= from && at < from + mi.segments[segment].memsz;
}

// Once Theme & Background has handed it over; not as expected: every row stays.
void takePlaces() {
    static bool tried;
    if (g_places || tried) return;
    uintptr_t find = 0, get = 0;
    if (taiGetModuleExportFunc("ScePaf", 0x4D9A9DD0, 0x004D98CC, &find) < 0 ||  // Plugin::Find
        taiGetModuleExportFunc("ScePaf", 0x4D9A9DD0, 0x1DF2C6FD, &get) < 0)     // Plugin::GetInterface
        return;
    void* theme = ((void* (*)(const char*))find)("theme_settings_plugin");
    uintptr_t* table = theme ? ((uintptr_t* (*)(void*, int))get)(theme, 1) : NULL;
    if (!table) return;  // not yet
    tried = true;
    uintptr_t &visible = table[kVisible / 4], &changed = table[kChanged / 4];
    if (((uintptr_t)table & 3) || !inSettings((uintptr_t)table, 1) || !inSettings((uintptr_t)table + kChanged, 1) ||
        !inSettings(visible, 0) || !inSettings(changed, 0)) {
        logLine("settings page: Theme & Background's functions aren't as expected: every row stays");
        return;
    }
    g_sonysVisible = (VisibleFn)visible;
    g_sonysChanged = (ChangedFn)changed;
    for (int i = 0; i < kRowsThatGo; i++) g_shows[i] = -1;
    g_places = table;
    visible = (uintptr_t)visibleOurs;
    changed = (uintptr_t)changedOurs;
    logLine("settings page: rows come and go, a theme on the panels: %s", settingsPanelsThemed() ? "yes" : "no");
}

void givePlacesBack() {
    if (!g_places) return;
    g_places[kVisible / 4] = (uintptr_t)g_sonysVisible;
    g_places[kChanged / 4] = (uintptr_t)g_sonysChanged;
    g_places = NULL;
}

// ── Hooks ───────────────────────────────────────────────────────────────────
enum { H_LOAD, H_UNLOAD, H_LAYOUT, H_GET_INT, H_SET_INT, H_KEYS_INFO, H_TEXT, H_GROW, H_COUNT };
tai_hook_ref_t g_refs[H_COUNT];
SceUID g_uids[H_COUNT] = {-1, -1, -1, -1, -1, -1, -1, -1};
SceUID g_core = -1;  // system_settings_core

// The next function in a hook's chain (TAI_CONTINUE, whose cast C++ rejects).
template <typename F>
F nextOf(int h) {
    const _tai_hook_user* cur = (const _tai_hook_user*)g_refs[h];
    const _tai_hook_user* next = (const _tai_hook_user*)cur->next;
    return (F)(next ? next->func : cur->old);
}

int find(const char* text, int size, const char* what) {
    const int n = (int)sceClibStrnlen(what, 256);
    for (int i = 0; i + n <= size; i++)
        if (text[i] == what[0] && !sceClibStrncmp(text + i, what, n)) return i;
    return -1;
}

// Theme & Background's layout with our page in it, in memory kept for the
// app's lifetime (the page may be laid out again).
char* g_text;
int g_textRoom;

// PlayStation TV has no start screen: SceShell never opens it there, and Sony's
// own Start Screen row is hidden. Asked as the Settings app asks it (ScePafMisc).
bool playStationTv() {
    uintptr_t fn = 0;
    return taiGetModuleExportFunc("ScePaf", 0x3D643CE8, 0xAF4FC3F4, &fn) >= 0 && fn && ((int (*)())fn)() == 1;
}

int layoutHook(int a, const char* xml, int size, int d) {
    typedef int (*F)(int, const char*, int, int);
    const F next = nextOf<F>(H_LAYOUT);
    if (!xml || size < 200 || size > 64 * 1024 || find(xml, 200, "plugin=\"theme_settings_plugin\"") < 0 ||
        playStationTv())
        return next(a, xml, size, d);
    int at = find(xml, size, "<setting_list id=\"setting_list_home_screen\"");
    const int end = find(xml, size, kLayoutEnd);
    if (at < 0 || end < at) {
        logLine("settings page: Theme & Background isn't as expected: not added");
        return next(a, xml, size, d);
    }
    while (at > 0 && xml[at - 1] != '\n') at--;
    const bool page = picturePageReady();
    const int n = size + sizeof(kPage) + sizeof(kPeelList) + sizeof(kPeelPage) + sizeof(kPageEnd) + sizeof(kSetPage);
    if (g_textRoom < n) {
        const int room = (n + 0xFFF) & ~0xFFF;
        void* base = NULL;
        const SceUID b = ssm_sceKernelAllocMemBlock("StartScreenPlusPage", 0x0C20D060 /* USER_RW */, room, NULL);
        if (b < 0 || ssm_sceKernelGetMemBlockBase(b, &base) < 0 || !base) {
            if (b >= 0) ssm_sceKernelFreeMemBlock(b);
            logLine("settings page: no memory (0x%08X): not added", (unsigned)b);
            return next(a, xml, size, d);
        }
        g_text = (char*)base;
        g_textRoom = room;
    }
    sceClibMemcpy(g_text, xml, at);
    int to = at;
    const auto add = [&to](const char* text, int bytes) {
        sceClibMemcpy(g_text + to, text, bytes);
        to += bytes;
    };
    add(kPage, sizeof(kPage) - 1);
    if (page) add(kPeelPage, sizeof(kPeelPage) - 1);
    else if (themeOn()) add(kPeelList, sizeof(kPeelList) - 1);
    else add(kPeelListNoTheme, sizeof(kPeelListNoTheme) - 1);
    add(kPageEnd, sizeof(kPageEnd) - 1);
    add(xml + at, end - at);
    if (page) add(kSetPage, sizeof(kSetPage) - 1);
    add(xml + end, size - end);
    const int rc = next(a, g_text, to, d);
    takePlaces();
    if (page) picturePageWatch({chosenPeel, savedPeel, choosePeel, wordOf, language, themeOn, settingsTheme, pagesLeft});
    return rc;
}

int getIntHook(const char* category, const char* name, int* value) {
    if (!ours(category)) return nextOf<int (*)(const char*, const char*, int*)>(H_GET_INT)(category, name, value);
    const int i = indexOf(name);
    if (!value) return 0;
    *value = i >= 0 ? *settingsField(shown(), i) : 0;
    if (i >= 0 && settingsField(shown(), i) == &g_shown.wallpaper) *value = chosenPeel();
    return 0;
}

int setIntHook(const char* category, const char* name, int value) {
    if (!ours(category)) {
        const int rc = nextOf<int (*)(const char*, const char*, int)>(H_SET_INT)(category, name, value);
        // Restore Default Settings (0xBDFA6 in Settings on 3.65), where Sony's start screen
        // picture goes too: ours with it, and every setting. The Vita restarts after it.
        if (rc >= 0 && value == 0x20 && category && name && !sceClibStrcmp(category, "/CONFIG/SYSTEM") &&
            !sceClibStrcmp(name, "init_settings")) {
            const char* const files[4] = {SETTINGS_PATH, SETTINGS_NEW, OWN_PICTURE_FILE, OWN_PICTURE_WHOLE_FILE};
            for (const char* file : files) sceIoRemove(file);
            g_haveFile = false;
            logLine("settings page: Sony's defaults restored: ours too");
        }
        return rc;
    }
    const int i = indexOf(name);
    if (i < 0 || !settingsValid(i, value)) return 0;
    if (settingsField(shown(), i) == &g_shown.wallpaper) {
        if (value == WALLPAPER_OWN) ownPicturePick(30, picked, NULL);  // that list closes first
        else if (const int rc = choosePeel(value)) sonysError(rc);
        return 0;
    }
    // Saved, or as it was, with Sony's error: as Peel Background's.
    const int rc = save(i, value);
    if (rc < 0) sonysError(rc);
    return 0;
}

struct KeysInfo {
    int size;
    const char* name;
    int type, unknown;
};

int keysInfoHook(const char* category, KeysInfo* info, int c) {
    if (!ours(category)) return nextOf<int (*)(const char*, KeysInfo*, int)>(H_KEYS_INFO)(category, info, c);
    if (info) info->type = 0x00040000;  // a number
    return 0;
}

const char16_t* textHook(void* a, const char** id) {
    if (id && startsWith(*id, "msg_ssp_", 8)) {
        readLanguage();  // it can change while Settings is open, and Sony asks for every word again
        takePlaces();  // our page's title, asked for before the page is made
        if (const char16_t* text = wordFor(*id + 8)) return text;
    }
    return nextOf<const char16_t* (*)(void*, const char**)>(H_TEXT)(a, id);
}

// Sony's Start Screen page, once a photo is picked there: one 8 MB for it and ours.
int growHook(int size, int unknown) {
    typedef int (*F)(int, int);
    return sonysPhotoMemory(nextOf<F>(H_GROW), size, unknown);
}

void release(int h) {
    if (g_uids[h] >= 0) taiHookRelease(g_uids[h], g_refs[h]);
    g_uids[h] = -1;
}

SceUID loadHook(const char* path, SceSize args, void* argp, int flags, SceKernelLMOption* opt, int* status) {
    typedef SceUID (*F)(const char*, SceSize, void*, int, SceKernelLMOption*, int*);
    static const char kCore[] = "vs0:app/NPXS10015/system_settings_core.suprx";
    const SceUID uid = nextOf<F>(H_LOAD)(path, args, argp, flags, opt, status);
    if (uid < 0 || !startsWith(path, kCore, sizeof(kCore) - 1)) return uid;
    g_core = uid;
    g_homeStop = false;
    readLanguage();
    // The values and words first: with any missing, no page.
    g_uids[H_GET_INT] = taiHookFunctionImport(&g_refs[H_GET_INT], "SceSystemSettingsCore", 0xC436F916, 0x16DDF3DC,
                                              (const void*)getIntHook);  // sceRegMgrGetKeyInt
    g_uids[H_SET_INT] = taiHookFunctionImport(&g_refs[H_SET_INT], "SceSystemSettingsCore", 0xC436F916, 0xD72EA399,
                                              (const void*)setIntHook);  // sceRegMgrSetKeyInt
    g_uids[H_KEYS_INFO] = taiHookFunctionImport(&g_refs[H_KEYS_INFO], "SceSystemSettingsCore", 0xC436F916, 0x58421DD1,
                                                (const void*)keysInfoHook);  // sceRegMgrGetKeysInfo
    g_uids[H_TEXT] = taiHookFunctionImport(&g_refs[H_TEXT], "SceSystemSettingsCore", 0x4D9A9DD0, 0x19CEFDA7,
                                           (const void*)textHook);  // scePafToplevelGetText
    if (g_uids[H_GET_INT] >= 0 && g_uids[H_SET_INT] >= 0 && g_uids[H_KEYS_INFO] >= 0 && g_uids[H_TEXT] >= 0)
        g_uids[H_LAYOUT] = taiHookFunctionImport(&g_refs[H_LAYOUT], "SceSettings", 0x3D643CE8, 0x19FE55A8,
                                                 (const void*)layoutHook);  // scePafMiscLoadXmlLayout
    if (g_uids[H_LAYOUT] >= 0) {
        g_uids[H_GROW] = taiHookFunctionImport(&g_refs[H_GROW], "SceSettings", 0x8AF17416, 0x842FCE8C,
                                               (const void*)growHook);  // sceAppMgrGrowMemory
        if (g_uids[H_GROW] < 0) logLine("settings page: Sony's page asks for 8 MB of its own (0x%08X)", (unsigned)g_uids[H_GROW]);
    } else
        logLine("settings page: not hooked (0x%08X 0x%08X 0x%08X 0x%08X 0x%08X)", (unsigned)g_uids[H_GET_INT],
                (unsigned)g_uids[H_SET_INT], (unsigned)g_uids[H_KEYS_INFO], (unsigned)g_uids[H_TEXT],
                (unsigned)g_uids[H_LAYOUT]);
    return uid;
}

int unloadHook(SceUID uid, SceSize args, void* argp, int flags, SceKernelULMOption* opt, int* status) {
    typedef int (*F)(SceUID, SceSize, void*, int, SceKernelULMOption*, int*);
    if (uid >= 0 && uid == g_core) {
        g_core = -1;
        givePlacesBack();
        picturePageStop();
        stopHomePicture();
        for (int h = H_LAYOUT; h < H_COUNT; h++) release(h);
    }
    return nextOf<F>(H_UNLOAD)(uid, args, argp, flags, opt, status);
}

}  // namespace

// Another module of this name in this app already: a second copy of the plugin
// (config.txt naming it twice, or under *ALL too), or Start Screen Music.
bool otherModule(const char* name) {
    SceUID ids[128];
    SceSize n = sizeof(ids) / sizeof(ids[0]);
    const SceUID own = sceKernelGetModuleIdByAddr((void*)reinterpret_cast<uintptr_t>(&otherModule));
    if (own < 0 || sceKernelGetModuleList(0xFF, ids, &n) < 0) return false;
    for (SceSize i = 0; i < n && i < sizeof(ids) / sizeof(ids[0]); i++) {
        SceKernelModuleInfo mi;
        sceClibMemset(&mi, 0, sizeof(mi));
        mi.size = sizeof(mi);
        if (ids[i] != own && sceKernelGetModuleInfo(ids[i], &mi) >= 0 &&
            !sceClibStrcmp(mi.module_name, name))
            return true;
    }
    return false;
}

bool settingsPageStart() {
    tai_module_info_t ti;
    sceClibMemset(&ti, 0, sizeof(ti));
    ti.size = sizeof(ti);
    if (taiGetModuleInfo((const char*)TAI_MAIN_MODULE, &ti) < 0 || !sceClibStrcmp(ti.name, "SceShell")) return false;
    if (sceClibStrcmp(ti.name, "SceSettings") || otherModule("StartScreenPlus")) return true;
    g_uids[H_UNLOAD] = taiHookFunctionImport(&g_refs[H_UNLOAD], "SceSettings", 0xCAE9ACE6, 0x2415F8A4,
                                             (const void*)unloadHook);  // sceKernelStopUnloadModule
    if (g_uids[H_UNLOAD] >= 0)
        g_uids[H_LOAD] = taiHookFunctionImport(&g_refs[H_LOAD], "SceSettings", 0xCAE9ACE6, 0x2DCC4AFA,
                                               (const void*)loadHook);  // sceKernelLoadStartModule
    if (g_uids[H_LOAD] < 0)
        logLine("settings page: Settings not hooked (0x%08X 0x%08X)", (unsigned)g_uids[H_UNLOAD],
                (unsigned)g_uids[H_LOAD]);
    return true;
}

void settingsPageStop() {
    givePlacesBack();
    picturePageStop();
    stopHomePicture();
    for (int h = H_COUNT - 1; h >= 0; h--) release(h);
}
