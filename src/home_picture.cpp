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
 * Settings app does it too, as the choice is set) on a thread of the lowest
 * priority, only when the page, its row or the picture's own file changed:
 * about 5 s after a change of page or theme at most (20 s for the file alone),
 * and never as the start screen comes up.
 *
 * The start screen keeps the settings it came up with (settingsLoad); this
 * goes by the settings file as it is now, which the same thread looks at every
 * few seconds. So the page is followed within seconds of the choice, while the
 * user is still in Settings, which can only make the first page's picture. The
 * home screen's page is there behind an app too: SceShell opens it once.
 */

#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <taihen.h>

#include <limits>  // before PAF's headers: their vector uses it without including it
#include <stdint.h>

#include <paf.h>

#include "home_follow.h"
#include "home_picture.h"
#include "home_picture_file.h"
#include "settings.h"

void logLine(const char* fmt, ...);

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
volatile int g_made;
SceUID g_wakeUp = -1;
bool g_threadTried;

bool homeWanted() { return settingsWallpaperNow() == WALLPAPER_HOME; }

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

int homeThread(SceSize, void*) {
    for (int rests = 0;;) {
        SceUInt wait = homeRest(homeWanted());
        const bool woken = sceKernelWaitSema(g_wakeUp, 1, &wait) >= 0;
        const bool settings = settingsLook(sceKernelGetProcessTimeWide());
        const int page = g_pageWanted;
        if (!homeWanted() || page < 0) continue;
        if (!homeRound(rests, woken, settings, dbWritten())) continue;
        if (homePictureMake({HOME_PICTURE_FILE ".new", true, homeWanted}, page)) g_made = g_made + 1;
    }
    return 0;
}

void startThread() {
    g_threadTried = true;
    g_wakeUp = sceKernelCreateSema("StartScreenPlusHome", 0, 0, 1, NULL);
    SceUID th = sceKernelCreateThread("StartScreenPlusHome", homeThread, 191, 0x4000, 0, 0, NULL);
    if (th < 0) th = sceKernelCreateThread("StartScreenPlusHome", homeThread, 0x10000100, 0x4000, 0, 0, NULL);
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
    const bool chosen = homeWanted();
    if (!homeLookDue(g_follow, chosen, sceKernelGetProcessTimeWide())) {
        if (!chosen) g_pageWanted = -1;
        return;
    }
    const int page = homePageNow();
    if (!homeLooked(g_follow, page, g_found > 0)) return;
    g_pageWanted = g_follow.page;
    sceKernelSignalSema(g_wakeUp, 1);
}
