/*
 * The peel with a button: holding the back button peels the start screen,
 * as it closes a LiveArea.
 *
 * How Sony does it on the LiveArea (read in every firmware's own files):
 * - livearea_plugin's peel is PAF's own page turn widget (paf::ui::PageTurn),
 *   and SceShell gives it the keycode PAD_ESCAPE (Widget::SetKeycode 0x20;
 *   3.65 SceShell 0x296BF2). PAF's page turn has its own keycode handler (its
 *   vtable's slot 0x14), so while the back button is held it peels itself,
 *   and sends the same events a finger peel sends. topmenu_plugin's tip
 *   0x91F58A2F says it: press and hold the button until the LiveArea is
 *   peeled.
 * - SceShell takes the keycode away and gives it back as the LiveArea comes
 *   and goes (ClearKeycode / SetKeycode, 3.65 0x29763C and 0x29769E).
 * - PAD_ESCAPE is PAF's back button: ○, or × on a Japanese setup.
 *
 * The start screen's peel is the same widget: the start screen setup makes a
 * PageTurn (3.65 0x23B9C6) and keeps it at +0x24 of its object, with no
 * keycode. Its listeners are Sony's: 0x10000002 fades the clock with the peel,
 * 0x10000003 (peeled) calls the lock screen's Unlock(0) and plays sound 0x1C,
 * so the passcode screen shows if one is set; 0x10000005 springs it back.
 * PAF sends 0x10000004 too, but only to a page turn with a listener for it
 * (libpaf 0x102F3A looks for one as each turn begins): a finger moved out past
 * the corner then ends with it and not with 0x10000005. Sony's start screen has
 * none, so nothing here may listen for it: its page turn flag (+0x2D) would stay
 * set, and the lock makes a new start screen, its notifications gone, at a sleep.
 * Giving it PAD_ESCAPE makes the start screen peel on the same hold, with
 * PAF's own animation and timing, and everything after it is Sony's.
 *
 * Once peeled, PAF hides the page turn in 600 ms: it comes 200 nearer in the
 * first 300 (all of it, the picture behind too: 24% bigger) and fades from 270
 * to 570 (libpaf 0x1016E2, the same on every firmware). Under it is Sony's page
 * with the same blue (wallpaper_passcode.cpp): with a picture on both, it is seen
 * twice, big and at its size. With Peel Zoom off its coming nearer is taken away
 * (still) and it only fades. Showing a page turn again starts from its own place (0x1013D6),
 * whatever this left.
 *
 * Ours: the keycode is given only while the back button is up and nothing
 * else is held (no other button, no finger on the screen), and is never
 * changed while the back button is down, so a hold only counts when the back
 * button went down alone, and a hold in progress is never cut. It is taken away
 * only a few times round the loop after the back button came up: PAF may not
 * have seen that yet, and a page turn whose key has gone never hears of it
 * (libpaf 0x150612): it would stay curled, deaf to a finger.
 */

#include <psp2/ctrl.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/touch.h>
#include <taihen.h>

#include <limits>  // before PAF's headers: their vector uses it without including it
#include <stdint.h>

#include <paf.h>

#include "notify_panel.h"
#include "paf_call.h"
#include "settings.h"

#include "peel.h"
#include "wallpaper.h"

void logLine(const char* fmt, ...);

namespace {

// ── PAF, looked up at run time (no PAF imports, as in main.cpp) ────────────
struct PeelPafFn {
    const char* name;
    uint32_t lib, nid;
    uintptr_t fn;
};
PeelPafFn g_peelPaf[] = {
    {"Widget::SetKeycode", 0x073F8C68, 0x21125870, 0},  // SceShell's own import
    {"Widget::ClearKeycode", 0x073F8C68, 0x164BFFA5, 0},  // SceShell's own import
    {"Handler::AddEventListener", 0x073F8C68, 0xFB7FE189, 0},
    {"Widget::SetPos", 0x073F8C68, 0xE29AB31F, 0},
    {"ScePafMisc::(the button setup in use)", 0x3D643CE8, 0x9CB5D72E, 0},
};
enum { PEEL_SET_KEYCODE, PEEL_CLEAR_KEYCODE, PEEL_ADD_LISTENER, PEEL_SET_POS, PEEL_BUTTON_SETUP };
typedef int (*SetupFn)();

typedef int (*KeycodeFn)(paf::ui::Widget*, uint32_t);
typedef int (*AddListenerFn)(paf::ui::Handler*, int, paf::ui::EventListener*, bool);
typedef const char* (*TypeNameFn)(const paf::ui::Widget*);
// (math::v4 const&, Timer*, int32_t id, int32_t opt, float delay, AnimCB, void*)
typedef int (*SetPosFn)(paf::ui::Widget*, const float*, void*, int, int, float, void*, void*) SONY_FLOATS;
struct WidgetPlace : paf::ui::Widget {
    const float* pos() const { return (const float*)&m_pos; }
};

const uint32_t kPadEscape = 0x20;  // paf::inputdevice::pad PAD_ESCAPE: the back button

// ── Where the start screen setup keeps its page turn ───────────────────────
// Every firmware from 3.60 to 3.74: each SceShell's NID, and where its start
// screen setup stores the new PageTurn at +0x24 of its object
// (str.w r7, [r8, #0x24], right after the PageTurn constructor's call), found
// in that firmware's own SceShell. Checked by its bytes before +0x24 is read.

struct PeelFw {
    uint32_t nid, store;  // offset in segment 0
};
const PeelFw kPeelFw[] = {
    {0x0552F692, 0x23B930},  // 3.60
    {0x532155E5, 0x23B930},  // 3.61
    {0xBB4B0A3E, 0x23B9CC},  // 3.63
    {0x5549BF1F, 0x23B9CC},  // 3.65
    {0x34B4D82E, 0x23B9CC},  // 3.67
    {0x12DAC0F3, 0x23B9CC},  // 3.68
    {0x0703C828, 0x23B9CC},  // 3.69
    {0x2053B5A5, 0x23B9CC},  // 3.70
    {0xF476E785, 0x23B9CC},  // 3.71
    {0x939FFBE9, 0x23B9CC},  // 3.72
    {0x734D476A, 0x23B9CC},  // 3.73
    {0x51CB6207, 0x23B9CC},  // 3.74
};
const uint8_t kStoreBytes[4] = {0xC8, 0xF8, 0x24, 0x70};  // str.w r7, [r8, #0x24]
const uint32_t kPageTurnAt = 0x24;
// Where SceShell writes the part of the page's texture that shows (3.65:
// 0x23B7B2 to 0x23B7C2): the page turn's drawn object, what it is drawn with,
// and four floats there.
const uint32_t kTurnObj = 0x2F0, kTurnDrawn = 0x70, kTurnPart = 0x30;

// ── The lock's own state, read for the log only ────────────────────────────
// SceShell's function that sets the lock's state (3.65 0x23497C; 0 is the start
// screen). Asked for the state it is in, as at a sleep and a wake, it keeps the
// screen it has, unless that start screen's page turn flag is set: then it makes
// a new one. The address of the lock's object is in the function.

struct LockFw {
    uint32_t nid, setState;  // Thumb function, offset in segment 0
};
const LockFw kLockFw[] = {
    {0x0552F692, 0x2348E0},  // 3.60
    {0x532155E5, 0x2348E0},  // 3.61
    {0xBB4B0A3E, 0x23497C},  // 3.63
    {0x5549BF1F, 0x23497C},  // 3.65
    {0x34B4D82E, 0x23497C},  // 3.67
    {0x12DAC0F3, 0x23497C},  // 3.68
    {0x0703C828, 0x23497C},  // 3.69
    {0x2053B5A5, 0x23497C},  // 3.70
    {0xF476E785, 0x23497C},  // 3.71
    {0x939FFBE9, 0x23497C},  // 3.72
    {0x734D476A, 0x23497C},  // 3.73
    {0x51CB6207, 0x23497C},  // 3.74
};

// ── Buttons ─────────────────────────────────────────────────────────────────
// Every button the Vita (and a PS TV's controller) reports, the back button
// taken out when used. The headphone bit is not a button.
const uint32_t kAllButtons = SCE_CTRL_SELECT | SCE_CTRL_L3 | SCE_CTRL_R3 | SCE_CTRL_START | SCE_CTRL_UP |
                             SCE_CTRL_RIGHT | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_LTRIGGER |
                             SCE_CTRL_RTRIGGER | SCE_CTRL_L1 | SCE_CTRL_R1 | SCE_CTRL_TRIANGLE |
                             SCE_CTRL_CIRCLE | SCE_CTRL_CROSS | SCE_CTRL_SQUARE | SCE_CTRL_PSBUTTON |
                             SCE_CTRL_VOLUP | SCE_CTRL_VOLDOWN | SCE_CTRL_POWER;

// ── State (UI thread only) ──────────────────────────────────────────────────
int g_checked;  // 0 not yet, 1 this SceShell is in kPeelFw with the right bytes, -1 not
bool g_pafFound;
paf::ui::Widget* g_turn;  // this start screen's page turn, NULL when gone
int g_gen;                // which start screen (the marker says which went)
uint32_t g_back;          // the back button on this setup (SCE_CTRL_CIRCLE or SCE_CTRL_CROSS)
bool g_armed;             // the page turn has the keycode
bool g_backDown;
bool g_holdCounts;        // this hold started with the back button alone
SceInt64 g_holdSince;
uint32_t g_lastOthers;
int g_busy;               // times round the loop with something else held (or Sony's screen over it), the back button up
const uint32_t* const* g_lock;  // where SceShell keeps the lock's object, NULL if not found
bool g_screenOff;               // the screen is off, as SceShell was last told (3.65: 0x2359A6)

bool findPeelPaf() {
    if (g_pafFound) return true;
    bool all = true;
    for (unsigned i = 0; i < sizeof(g_peelPaf) / sizeof(g_peelPaf[0]); i++) {
        PeelPafFn& f = g_peelPaf[i];
        if (f.fn) continue;
        const int rc = taiGetModuleExportFunc("ScePaf", f.lib, f.nid, &f.fn);
        if (rc < 0 || !f.fn) {
            f.fn = 0;
            all = false;
            logLine("peel: %s not exported (0x%08X)", f.name, (unsigned)rc);
        }
    }
    g_pafFound = all;
    return all;
}

bool userPointer(uint32_t v) { return v >= 0x80000000u && v < 0xA0000000u && !(v & 3); }

void findLock(uint32_t nid, const uint8_t* text, uint32_t size) {
    uint32_t off = 0, v = 0;
    for (unsigned i = 0; i < sizeof(kLockFw) / sizeof(kLockFw[0]); i++)
        if (kLockFw[i].nid == nid) off = kLockFw[i].setState;
    bool ok = off && off + 20 <= size;
    for (int i = 0; ok && i < 2; i++) {  // movw r0; movt r0, 12 bytes in
        const uint8_t* p = text + off + 12 + i * 4;
        const uint32_t a = p[0] | p[1] << 8, b = p[2] | p[3] << 8;
        ok = (a & 0xFBF0) == (i ? 0xF2C0u : 0xF240u) && !(b & 0x8F00);
        v |= ((a & 0xF) << 12 | (a >> 10 & 1) << 11 | (b >> 12 & 7) << 8 | (b & 0xFF)) << (i * 16);
    }
    if (ok && userPointer(v)) g_lock = (const uint32_t* const*)v;
    else logLine("lock: its state not found");
}

// This SceShell keeps the page turn at +0x24: its NID in kPeelFw and the
// store there. Once per boot.
bool shellChecked() {
    if (g_checked) return g_checked > 0;
    g_checked = -1;
    tai_module_info_t ti;
    sceClibMemset(&ti, 0, sizeof(ti));
    ti.size = sizeof(ti);
    if (taiGetModuleInfo("SceShell", &ti) < 0) return false;
    uint32_t off = 0;
    for (unsigned i = 0; i < sizeof(kPeelFw) / sizeof(kPeelFw[0]); i++)
        if (kPeelFw[i].nid == ti.module_nid) off = kPeelFw[i].store;
    if (!off) {
        logLine("peel: SceShell 0x%08X: firmware not supported, no button peel", (unsigned)ti.module_nid);
        return false;
    }
    SceKernelModuleInfo mi;
    sceClibMemset(&mi, 0, sizeof(mi));
    mi.size = sizeof(mi);
    if (sceKernelGetModuleInfo(ti.modid, &mi) < 0 || off + 4 > mi.segments[0].memsz) return false;
    const uint8_t* p = (const uint8_t*)mi.segments[0].vaddr + off;
    if (sceClibMemcmp(p, kStoreBytes, 4)) {
        logLine("peel: SceShell 0x%08X: page turn store not where expected (%02X %02X %02X %02X), no button peel",
                (unsigned)ti.module_nid, p[0], p[1], p[2], p[3]);
        return false;
    }
    g_checked = 1;
    findLock(ti.module_nid, (const uint8_t*)mi.segments[0].vaddr, mi.segments[0].memsz);
    return true;
}

// A PAF widget whose type is "pageturn": its vtable in ScePaf's code and its
// GetTypeName (slot 0x68, the same on every firmware's PAF) saying so.
bool isPageTurn(uint32_t p) {
    if (p < 0x80000000u || p >= 0xA0000000u || (p & 3)) return false;
    tai_module_info_t ti;
    sceClibMemset(&ti, 0, sizeof(ti));
    ti.size = sizeof(ti);
    if (taiGetModuleInfo("ScePaf", &ti) < 0) return false;
    SceKernelModuleInfo mi;
    sceClibMemset(&mi, 0, sizeof(mi));
    mi.size = sizeof(mi);
    if (sceKernelGetModuleInfo(ti.modid, &mi) < 0) return false;
    const uint32_t lo = (uint32_t)mi.segments[0].vaddr, hi = lo + mi.segments[0].memsz;
    const uint32_t vt = *(const uint32_t*)p;
    if (vt < lo || vt + 0x6C > hi || (vt & 3)) return false;
    const uint32_t fn = ((const uint32_t*)vt)[0x68 / 4];
    if (fn < lo || fn >= hi) return false;
    const char* name = ((TypeNameFn)fn)((const paf::ui::Widget*)p);
    return (uint32_t)name >= lo && (uint32_t)name < hi && !sceClibStrncmp(name, "pageturn", 9);
}

// The back button PAF takes for this SceShell: the one its page turn answers to. It reads
// /CONFIG/SYSTEM/button_assign once, as SceShell starts (libpaf 0x56C98), so not the
// setting itself, which HENkaku Settings changes at once: 0 is ×, 1 is ○.
void readButtonSetup() { g_back = ((SetupFn)g_peelPaf[PEEL_BUTTON_SETUP].fn)() ? SCE_CTRL_CIRCLE : SCE_CTRL_CROSS; }

void arm(bool on) {
    if (!g_turn || on == g_armed) return;
    const int rc = ((KeycodeFn)g_peelPaf[on ? PEEL_SET_KEYCODE : PEEL_CLEAR_KEYCODE].fn)(g_turn, kPadEscape);
    g_armed = on;
    if (rc < 0) logLine("peel: %s 0x%08X", on ? "SetKeycode" : "ClearKeycode", (unsigned)rc);
}

// Sony's page turn's events, logged (Sony's own listeners do the work).
void onTurnEvent(int32_t type, paf::ui::Handler*, paf::ui::Event* e, void*);

class TurnListener : public paf::ui::EventListener {
public:
    explicit TurnListener(int id) : m_id(id) { m_autodelete = false; }
    virtual int32_t Do(int32_t type, paf::ui::Handler* self, paf::ui::Event* e) {
        if (!m_killed) onTurnEvent(m_id, self, e, NULL);
        (void)type;
        return 0;
    }
private:
    int m_id;
};
const int kTurnEvents[3] = {1, 3, 5};  // never 4: see the top
TurnListener* g_turnListeners[3];
char g_turnListenerMem[3][sizeof(TurnListener)] __attribute__((aligned(8)));

// This start screen's lifetime: a marker on the page turn, deleted by PAF
// with it.
void turnGone(int gen) {
    if (gen != g_gen) return;
    g_turn = NULL;
    g_armed = false;
    g_backDown = false;
    g_holdCounts = false;
}
class TurnMarker : public paf::ui::EventListener {
public:
    explicit TurnMarker(int gen) : m_gen(gen) { m_autodelete = true; }
    virtual ~TurnMarker() { turnGone(m_gen); }
    virtual int32_t Do(int32_t, paf::ui::Handler*, paf::ui::Event*) { return 0; }
private:
    int m_gen;
};
char g_turnMarkerMem[4][sizeof(TurnMarker)] __attribute__((aligned(8)));

// Whether it is being peeled, or springs back.
bool g_moving;
SceInt64 g_moveSince, g_moveEnds;  // g_moveEnds: 0 while the finger or button still leads
float g_restZ;                     // how near the page was before it began
bool g_peeled;                     // peeled, with Peel Zoom off: kept where it is
int g_kept, g_nearest;             // times it was put back, and how near it had come at most

void moveBegins() {
    if (!g_moving) {
        g_moveSince = sceKernelGetProcessTimeWide();
        if (g_turn) g_restZ = ((const WidgetPlace*)g_turn)->pos()[2];
    }
    g_peeled = false;
    g_moving = true;
    g_moveEnds = 0;
    logHold(LOG_PEEL, true);
}
// Sony's animation still runs after the event: the lines wait for it too.
// (A slow finger's peel can have been given up on by now: it is followed again.)
void moveEnds() {
    g_moveSince = sceKernelGetProcessTimeWide();
    g_moveEnds = g_moveSince + 700000;
    if (!g_moving) logHold(LOG_PEEL, true);
    g_moving = true;
}

// Before it is drawn any nearer, and again if PAF moves it after.
void still() {
    if (!g_peeled || !g_turn) return;
    const float* at = ((const WidgetPlace*)g_turn)->pos();
    const float nearer = at[2] - g_restZ;
    if (g_kept && nearer > -0.01f && nearer < 0.01f) return;
    if ((int)nearer > g_nearest) g_nearest = (int)nearer;
    g_kept++;
    const float v[4] __attribute__((aligned(16))) = {at[0], at[1], g_restZ, at[3]};
    ((SetPosFn)g_peelPaf[PEEL_SET_POS].fn)(g_turn, v, NULL, 0x10000 /* ANIM_MOVE */, 0, 0.0f, NULL, NULL);
}

void moveTick() {
    if (!g_moving) return;
    still();
    const SceInt64 now = sceKernelGetProcessTimeWide();
    // Over, or 5 s with no end seen: never left holding the log.
    if ((g_moveEnds && now > g_moveEnds) || now - g_moveSince > 5000000) {
        g_moving = false;
        if (g_peeled) logLine("peel: Peel Zoom is off, kept still (put back %d times, at most %d of 200 nearer)", g_kept, g_nearest);
        g_peeled = false;
        logHold(LOG_PEEL, false);
    }
}

void onTurnEvent(int32_t id, paf::ui::Handler*, paf::ui::Event*, void*) {
    const bool button = g_backDown && g_holdCounts;
    const int ms = button ? (int)((sceKernelGetProcessTimeWide() - g_holdSince) / 1000) : -1;
    switch (id) {
    case 1:
        moveBegins();
        notifyPeelBegan();
        break;
    case 3:
        moveEnds();
        g_peeled = !settingsPeelZoom();
        g_kept = g_nearest = 0;
        still();
        if (button) logLine("peel: peeled by the button after %d ms: Sony unlocks (passcode screen if set)", ms);
        else logLine("peel: peeled by a finger: Sony unlocks (passcode screen if set)");
        break;
    case 5:
        moveEnds();
        if (button) logLine("peel: sprang back after %d ms of the button", ms);
        else logLine("peel: sprang back");
        break;
    }
}

// Whether SceShell has been told that the screen is off.
void screenTick() {
    if (!g_lock) return;
    const uint32_t* const l = *g_lock;
    if (userPointer((uint32_t)l)) g_screenOff = *(const uint8_t*)((uint32_t)l + 0x50) != 0;
}

}  // namespace

void peelStartScreen(uint32_t lockObj) {
    g_turn = NULL;
    g_armed = false;
    g_backDown = false;
    g_holdCounts = false;
    if (!shellChecked() || !findPeelPaf()) return;
    if (lockObj < 0x80000000u || lockObj >= 0xA0000000u || (lockObj & 3)) {
        logLine("peel: start screen object not found");
        return;
    }
    const uint32_t turn = *(const uint32_t*)(lockObj + kPageTurnAt);
    if (!isPageTurn(turn)) {
        logLine("peel: no page turn at +0x24 (0x%08X), no button peel", (unsigned)turn);
        return;
    }
    paf::ui::Widget* w = (paf::ui::Widget*)turn;
    const AddListenerFn add = (AddListenerFn)g_peelPaf[PEEL_ADD_LISTENER].fn;
    const int gen = g_gen + 1;
    TurnMarker* m = new (g_turnMarkerMem[gen % 4]) TurnMarker(gen);
    const int rc = add(w, 0x100006 /* CB_COMMAND, never sent: only its lifetime */, m, false);
    if (rc < 0) {
        logLine("peel: marker 0x%08X, no button peel", (unsigned)rc);
        return;
    }
    g_gen = gen;
    g_turn = w;
    for (int i = 0; i < 3; i++) {
        if (!g_turnListeners[i]) g_turnListeners[i] = new (g_turnListenerMem[i]) TurnListener(kTurnEvents[i]);
        add(w, 0x10000000 + kTurnEvents[i], g_turnListeners[i], false);
    }
    // Armed only from the first tick that sees nothing held.
    g_lastOthers = 0xFFFFFFFFu;
    g_busy = 0;
    logLine("peel: start screen %d: page turn found, the button peel is ready", gen);
}

bool peelMoving() { return g_moving; }

bool peelPart(float* part) {
    if (!g_turn) return false;
    const uint32_t obj = *(const uint32_t*)((uint32_t)g_turn + kTurnObj);
    if (obj < 0x80000000u || obj >= 0xA0000000u || (obj & 3)) return false;
    const uint32_t drawn = *(const uint32_t*)(obj + kTurnDrawn);
    if (drawn < 0x80000000u || drawn >= 0xA0000000u || (drawn & 3)) return false;
    sceClibMemcpy(part, (const void*)(drawn + kTurnPart), 4 * sizeof(float));
    return true;
}
bool lockScreenOff() { return g_screenOff; }

void peelTick() {
    moveTick();
    screenTick();
    if (!g_turn || !settingsBackButton()) return;  // off in Settings: Sony's finger peel only
    SceCtrlData pad;
    sceClibMemset(&pad, 0, sizeof(pad));
    if (sceCtrlPeekBufferPositive(0, &pad, 1) < 0) return;
    if (!g_backDown) readButtonSetup();  // (a hold is never cut)
    const bool back = (pad.buttons & g_back) != 0;
    const uint32_t others = pad.buttons & kAllButtons & ~g_back;
    SceTouchData touch;
    sceClibMemset(&touch, 0, sizeof(touch));
    const bool finger = sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1) >= 0 && touch.reportNum > 0;
    if (!back) {
        if (g_backDown) {
            g_backDown = false;
            g_holdCounts = false;
        }
        // Only here, with the back button up: a hold is never cut.
        // (With one of Sony's screens over it the button is that screen's.)
        g_busy = others || finger || sonyScreenOver(g_turn) ? g_busy + 1 : 0;
        if (!g_busy) arm(true);
        else if (g_busy > 3) arm(false);
        g_lastOthers = others | (finger ? 0x80000000u : 0);
        return;
    }
    g_busy = 0;
    if (g_backDown) return;
    g_backDown = true;
    g_holdSince = sceKernelGetProcessTimeWide();
    g_holdCounts = g_armed;
    if (g_armed) {
        // As a finger on the peel does: the Vita doesn't go to sleep in the middle of the
        // hold. (The start screen's own buttons for that are only
        // PS and the volume: 0x23B93E on 3.65.) Once a press.
        sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
        return;
    }
    if (g_lastOthers == 0xFFFFFFFFu)
        logLine("peel: hold not counted: held since the start screen came");
    else if (!g_lastOthers)
        logLine("peel: hold not counted: one of Sony's screens is over the start screen");
    else
        logLine("peel: hold not counted: buttons 0x%08X%s held first", (unsigned)(g_lastOthers & 0x7FFFFFFFu),
                (g_lastOthers & 0x80000000u) ? " and a finger" : "");
}
