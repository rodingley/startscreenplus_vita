/*
 * Start Screen Plus: the home screen's picture as the wallpaper (see
 * home_picture.h).
 *
 * Which page: the home screen's pages are groups 0xC691233F in the scroll view
 * 0x0E61B084 (applauncher_plugin's templates 0x795B9E68 and 0xC65C4136), opened
 * into topmenu_plugin's page 0x5E9535B3. The page shown is the one nearest the
 * scroll view's focus, as SceShell finds it (0xA974E and 0x285A3C on 3.65);
 * its number is how many lie above it. All by ID and NID: no offsets.
 *
 * Its picture is made into the wallpaper's file (home_picture_file.cpp; the
 * Settings app does it too, as the choice is set) on a thread of its own,
 * only when the page, its row or the picture's own file changed: a theme's while it is
 * put on (themeHook), 5 s after a change of page at most (20 s for the file alone).
 * It looks at the lowest priority and makes one behind SceShell's own threads, not
 * after everything on the Vita, as somebody waits for it; it stands still while the
 * start screen peels.
 *
 * The start screen keeps the settings it came up with (settingsLoad); this
 * goes by the settings file as it is now, which the same thread looks at every
 * few seconds. The page is followed whatever is chosen, as a theme put on in
 * Settings chooses its picture, and Settings can only make the first page's. The
 * home screen's page is there behind an app too: SceShell opens it once.
 */

#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <taihen.h>

#include <limits>  // before PAF's headers: their vector uses it without including it
#include <stdint.h>

#include <paf.h>

#include <psp2/appmgr.h>

#include "home_follow.h"
#include "home_picture.h"
#include "home_picture_file.h"
#include "peel.h"
#include "settings.h"

void logLine(const char* fmt, ...);
void writeHeldLog();  // main.cpp

namespace {

const char kAppDb[] = "ur0:shell/db/app.db";

const uint32_t kHomePage = 0x5E9535B3;    // topmenu_plugin: the home screen
const uint32_t kPagesView = 0x0E61B084;   // applauncher_plugin: its pages' scroll view
const uint32_t kOnePage = 0xC691233F;     // applauncher_plugin: a page

struct HpFn {
    const char* name;
    uint32_t lib, nid;
    uintptr_t fn;
};
HpFn g_hp[] = {
    {"Plugin::Find", 0x4D9A9DD0, 0x004D98CC, 0},
    {"Plugin::PageRoot", 0x4D9A9DD0, 0x16A302B9, 0},
    {"Widget::FindChild", 0x073F8C68, 0x9D304F4A, 0},
    {"ScrollViewBase::GetViewFocus", 0x073F8C68, 0xDE4C0601, 0},
};
enum { HP_FIND, HP_ROOT, HP_CHILD, HP_FOCUS };
int g_found;  // 0 not looked up yet, 1 all there, -1 one missing

bool findHp() {
    if (g_found) return g_found > 0;
    g_found = 1;
    for (unsigned i = 0; i < sizeof(g_hp) / sizeof(g_hp[0]); i++) {
        HpFn& f = g_hp[i];
        const int rc = taiGetModuleExportFunc("ScePaf", f.lib, f.nid, &f.fn);
        if (rc < 0 || !f.fn) {
            logLine("home picture: paf %s not exported (0x%08X): the first page's picture", f.name, (unsigned)rc);
            g_found = -1;
        }
    }
    return g_found > 0;
}

struct HpID {  // laid out like paf::IDParam, without constructing one
    char str[sizeof(paf::IDParam) - sizeof(uint32_t)];
    uint32_t hash;
};
struct HpWidget : paf::ui::Widget {
    float y() const { return ((const float*)&m_pos)[1]; }
    uint32_t hash() const { return ((const HpID*)&m_name)->hash; }
};
bool pointer(const void* p) {
    const uint32_t v = (uint32_t)p;
    return v >= 0x80000000u && v < 0xA0000000u && !(v & 3);
}

// The home screen's page now, from 0; -1 when it can't be told.
int homePageNow() {
    typedef paf::Plugin* (*FindFn)(const char*);
    typedef paf::ui::Widget* (*RootFn)(const paf::Plugin*, const paf::IDParam&);
    typedef paf::ui::Widget* (*ChildFn)(paf::ui::Widget*, const paf::IDParam&, int);
    typedef void (*FocusFn)(float* ret, paf::ui::Widget*);
    if (!findHp()) return -1;
    paf::Plugin* top = ((FindFn)g_hp[HP_FIND].fn)("topmenu_plugin");
    if (!pointer(top)) return -1;
    HpID id;
    sceClibMemset(&id, 0, sizeof(id));
    id.hash = kHomePage;
    paf::ui::Widget* root = ((RootFn)g_hp[HP_ROOT].fn)(top, *(const paf::IDParam*)&id);
    if (!pointer(root)) return -1;
    id.hash = kPagesView;
    paf::ui::Widget* view = ((ChildFn)g_hp[HP_CHILD].fn)(root, *(const paf::IDParam*)&id, 0);
    if (!pointer(view)) return -1;
    float at[2] __attribute__((aligned(8))) = {0, 0};
    ((FocusFn)g_hp[HP_FOCUS].fn)(at, view);
    float ys[16];
    int n = 0, best = -1;
    float bestD = 0;
    for (paf::list<paf::ui::Widget*>::iterator it = view->GetChildrenBegin(); it != view->GetChildrenEnd() && n < 16; ++it) {
        if (!pointer(*it)) return -1;
        const HpWidget* w = static_cast<const HpWidget*>(*it);
        if (w->hash() != kOnePage) continue;
        const float y = w->y(), d = y > at[1] ? y - at[1] : at[1] - y;
        if (best < 0 || d < bestD) best = n, bestD = d;
        ys[n++] = y;
    }
    if (best < 0) return -1;
    int above = 0;  // y is up: the first page lies highest
    for (int i = 0; i < n; i++)
        if (ys[i] > ys[best] + 1) above++;
    return above;
}

// ── The thread ──────────────────────────────────────────────────────────────

HomeFollow g_follow;             // the UI thread's
volatile int g_pageWanted = -1;  // its page, for the thread
// The last page there was, for a choice made in Settings: which one it is can't be told with
// Settings in front of it.
volatile int g_pageLast = -1;
volatile int g_made;
SceUID g_wakeUp = -1;
bool g_threadTried;

bool homeWanted() { return settingsWallpaperNow() == WALLPAPER_HOME; }

extern "C" int sceAppMgrGetStatusByName(const char* name, SceAppMgrAppStatus* status);  // (in the stubs, not in vitasdk's header)
bool settingsInFront() {
    SceAppMgrAppStatus app;
    sceClibMemset(&app, 0, sizeof(app));
    return sceAppMgrGetStatusByName("NPXS10015", &app) == 0 && app.is_active;
}

// Whether app.db was written since the last time asked.
bool dbWritten() {
    static SceIoStat last;
    SceIoStat now;
    sceClibMemset(&now, 0, sizeof(now));
    if (sceIoGetstat(kAppDb, &now) < 0) return false;
    const bool same = now.st_size == last.st_size && !sceClibMemcmp(&now.st_mtime, &last.st_mtime, sizeof(now.st_mtime));
    last = now;
    return !same;
}

// Every row or so of a picture being made.
bool homeWantedStill() {
    while (peelMoving()) sceKernelDelayThread(20000);
    return homeWanted();
}

const int kLowest = 191, kOrdinary = 0x10000100, kBehind = kOrdinary + 16;  // SceShell's threads are at kOrdinary and before

// A theme is being put on (themeHook): that many times, and up to which one is answered.
volatile int g_asked;
volatile bool g_putOn;  // Sony's part of it went well
SceUID g_answer = -1;

// One round. true: the file was made.
bool homeLook(int& rests, bool woken, bool asked) {
    const bool settings = settingsLook(sceKernelGetProcessTimeWide());
    int page = homePageOf(g_pageWanted, g_pageLast);
    if (page < 0 && asked) page = 0;  // never told: the first, as when it can't be
    if (!homeWanted() || page < 0) return false;
    if (!homeRound(rests, woken, settings, dbWritten())) return false;
    const SceInt64 from = sceKernelGetProcessTimeWide();
    sceKernelChangeThreadPriority(sceKernelGetThreadId(), asked ? kOrdinary : kBehind);
    const bool made = homePictureMake({HOME_PICTURE_FILE ".new", true, homeWantedStill}, page);
    sceKernelChangeThreadPriority(sceKernelGetThreadId(), kLowest);
    if (!made) return false;
    g_made = g_made + 1;
    logLine("home picture: there after %d ms%s", (int)((sceKernelGetProcessTimeWide() - from) / 1000), asked ? ", as the theme was put on" : "");
    return true;
}

int homeThread(SceSize, void*) {
    SceInt64 inSettings = 0;  // when Settings was in front last: a theme just chosen there
    int answered = 0;
    for (int rests = 0;;) {
        const SceInt64 now = sceKernelGetProcessTimeWide();
        if (settingsInFront()) inSettings = now;
        SceUInt wait = homeRest(homeWanted(), inSettings && now - inSettings < 30000000);
        const bool woken = sceKernelWaitSema(g_wakeUp, 1, &wait) >= 0;
        writeHeldLog();
        const int asked = g_asked;
        __sync_synchronize();
        if (asked != answered && g_putOn) settingsThemePicked();
        // (Again if nothing was made: app.db can still be being written.)
        for (int tries = asked != answered ? 3 : 1; !homeLook(rests, woken, asked != answered) && --tries > 0;) sceKernelDelayThread(100000);
        if (asked == answered) continue;
        answered = asked;
        sceKernelSignalSema(g_answer, 1);
    }
    return 0;
}

// ── As a theme is put on ────────────────────────────────────────────────────
// SceShell's own function for it (the theme's folder, NULL for the Vita's own), on a thread of
// its jobs: Settings shows "Please wait..." until it is done. Deleting the theme that is on comes
// here too (0x63B8). Peel Background goes with it and the theme's picture is made before
// it says so, so nothing changes after (rodi, 30 Dec 2026). Every firmware's, found by its 3.65
// code (tools/check_firmwares.py checks this table on every make).
struct ThemeFw {
    uint32_t nid, putOn;  // Thumb function, offset in segment 0
};
const ThemeFw kThemeFw[] = {
    {0x0552F692, 0x5EC2},  // 3.60
    {0x532155E5, 0x5EC2},  // 3.61
    {0xBB4B0A3E, 0x5F1A},  // 3.63
    {0x5549BF1F, 0x5F1A},  // 3.65
    {0x34B4D82E, 0x5F1A},  // 3.67
    {0x12DAC0F3, 0x5F1A},  // 3.68
    {0x0703C828, 0x5F1A},  // 3.69
    {0x2053B5A5, 0x5F1A},  // 3.70
    {0xF476E785, 0x5F1A},  // 3.71
    {0x939FFBE9, 0x5F1A},  // 3.72
    {0x734D476A, 0x5F1A},  // 3.73
    {0x51CB6207, 0x5F1A},  // 3.74
};
const uint8_t kPutOnBytes[6] = {0x2D, 0xE9, 0xF0, 0x47, 0xB4, 0xB0};  // stmdb sp!, {r4-r10, lr}; sub sp, #0xD0
const SceUInt kLongest = 10000000;  // more than it has taken: then as before, on its own later

tai_hook_ref_t g_themeRef;
int themeHook(const char* theme) {
    typedef int (*F)(const char*);
    // SceShell can come here before taiHEN has given the ref.
    while (!__atomic_load_n(&g_themeRef, __ATOMIC_ACQUIRE)) sceKernelDelayThread(100);
    const _tai_hook_user* cur = (const _tai_hook_user*)g_themeRef;
    const _tai_hook_user* next = (const _tai_hook_user*)cur->next;
    const int rc = next ? ((F)next->func)(theme) : ((F)cur->old)(theme);
    if (g_wakeUp < 0 || g_answer < 0) return rc;
    const SceInt64 from = sceKernelGetProcessTimeWide();
    sceKernelPollSema(g_answer, 1);  // one that came too late the last time
    g_putOn = rc == 0;
    __sync_synchronize();
    g_asked = g_asked + 1;
    __sync_synchronize();
    sceKernelSignalSema(g_wakeUp, 1);
    SceUInt wait = kLongest;
    const int waited = sceKernelWaitSema(g_answer, 1, &wait);
    logLine("home picture: a theme was put on (0x%08X), %d ms more for its picture%s", (unsigned)rc, (int)((sceKernelGetProcessTimeWide() - from) / 1000),
            waited < 0 ? ": too long, it comes later" : "");
    return rc;
}

void startThread() {
    g_threadTried = true;
    g_answer = sceKernelCreateSema("StartScreenPlusTheme", 0, 0, 1, NULL);
    g_wakeUp = sceKernelCreateSema("StartScreenPlusHome", 0, 0, 1, NULL);
    SceUID th = sceKernelCreateThread("StartScreenPlusHome", homeThread, kLowest, 0x4000, 0, 0, NULL);
    if (th < 0) th = sceKernelCreateThread("StartScreenPlusHome", homeThread, kOrdinary, 0x4000, 0, 0, NULL);
    const int rc = th < 0 ? th : g_wakeUp < 0 ? g_wakeUp : sceKernelStartThread(th, 0, NULL);
    if (rc >= 0) return;
    logLine("home picture: its thread didn't start (0x%08X)", (unsigned)rc);
    g_wakeUp = -1;
}

}  // namespace

int homePictureMade() { return g_made; }

void homePictureTick() {
    if (settingsWallpaperNow() < 0) return;  // no start screen yet
    if (!g_threadTried) startThread();
    if (g_wakeUp < 0) return;
    if (homeLookDue(g_follow, sceKernelGetProcessTimeWide())) {
        const int page = homePageNow();
        homeLooked(g_follow, page, g_found > 0);
    }
    if (homeTold(g_follow, settingsHomeSet(), g_pageWanted, g_pageLast)) sceKernelSignalSema(g_wakeUp, 1);
}

void homePictureWatchThemes() {
    tai_module_info_t ti;
    sceClibMemset(&ti, 0, sizeof(ti));
    ti.size = sizeof(ti);
    SceKernelModuleInfo mi;
    sceClibMemset(&mi, 0, sizeof(mi));
    mi.size = sizeof(mi);
    if (taiGetModuleInfo("SceShell", &ti) < 0 || sceKernelGetModuleInfo(ti.modid, &mi) < 0) return;
    const ThemeFw* fw = NULL;
    for (const ThemeFw& f : kThemeFw)
        if (f.nid == ti.module_nid) fw = &f;
    if (!fw || sceClibMemcmp((const uint8_t*)mi.segments[0].vaddr + fw->putOn, kPutOnBytes, sizeof(kPutOnBytes))) {
        logLine("home picture: a theme being put on isn't seen: its picture comes a little later");
        return;
    }
    tai_offset_args_t args;
    sceClibMemset(&args, 0, sizeof(args));
    args.size = sizeof(args);
    args.modid = ti.modid;
    args.segidx = 0;
    args.offset = fw->putOn;
    args.thumb = 1;
    args.source = (const void*)themeHook;
    const SceUID uid = taiHookFunctionOffsetForUser(&g_themeRef, &args);
    if (uid < 0) logLine("home picture: a theme being put on isn't seen (0x%08X): its picture comes a little later", (unsigned)uid);
}
