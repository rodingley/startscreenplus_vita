/*
 * Start Screen Plus: the picture on power_manage_plugin's two pages with Sony's
 * blue (texture 0xCA707736, 120 x 68, drawn over a plane of 960 x 544). With
 * the start screen's peel (wallpaper.cpp) they are every place Sony uses it.
 *
 * - 0x2D42C31C, the plane 0xD487E9DD alone: the start screen's setup opens it
 *   first of all (3.65: 0x23B94A) and it stays under the start screen until that
 *   has gone (0x23D5C6), so it shows between the peel's end and what comes next.
 *   It is given the picture once that is loaded, still covered by the start
 *   screen.
 * - 0x892604C8, the passcode screen: the plane 0xD1312BD0 with the passcode's
 *   text box. SceShell opens it for each unlock with a passcode and closes it
 *   when the passcode is right or the screen is left (0x239F12, 0x23A282 and
 *   0x239DD4, the only places that name it); the passcodes in Settings are
 *   another app's. Plugin::PageOpen (its import in SceShell is hooked) gives the
 *   page back whole, Sony's blue on it, and Sony's code finds its parts straight
 *   after (0x239F82, 0x239FFA). It is given the picture there, before anything is
 *   drawn: on the next time round the UI loop, a frame of blue was drawn first.
 *
 * Sony asks Plugin::PageRoot whether a page is open (0x23A36C), and so does
 * this, ten times a second and as soon as the picture is ready, for a page that
 * opened before it was. Each open page is given it once.
 *
 * On the passcode screen, with the picture or Sony's blue, the keypad's keys wear Sony's
 * dark key, the one its hide key has, as the panels are dark:
 * the picture on each key's own widget, given the way ime_plugin gives it, once
 * its page has the keypad. ime_plugin makes it first and queues its sliding in
 * (3.65: 0x81002640, 0x810028D6). They get Sony's blue and grey back after the
 * screen has gone (passcode_keys.h).
 *
 * While they are dark, a pressed key lights as the music panel's buttons do: their glow on the key's own glow plane.
 *
 * Sony's text box, signs, focus, sound, check and unlock aren't touched, and if anything
 * isn't as expected, Sony's blue stays, with a log line.
 */

#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <taihen.h>

#include <limits>  // before PAF's headers: their vector uses it without including it
#include <stdint.h>

#include <paf.h>

#include "paf_call.h"
#include "passcode_keys.h"
#include "wallpaper_passcode.h"

void logLine(const char* fmt, ...);

namespace {

// ── PAF, looked up at run time (no PAF imports, as in main.cpp) ────────────
struct PassPafFn {
    const char* name;
    uint32_t lib, nid;
    uintptr_t fn;
};
PassPafFn g_passPaf[] = {
    {"Plugin::Find", 0x4D9A9DD0, 0x004D98CC, 0},
    {"Plugin::PageRoot", 0x4D9A9DD0, 0x16A302B9, 0},
    {"Widget::FindChild", 0x073F8C68, 0x9D304F4A, 0},
    {"Plane::TypeName", 0x073F8C68, 0x60C533C8, 0},
    {"Plane::SetTexture", 0x073F8C68, 0x440A9334, 0},
    {"Widget::SetSize", 0x073F8C68, 0x046AA07D, 0},
};
enum { PASS_FIND, PASS_PAGE_ROOT, PASS_FIND_CHILD, PASS_PLANE_TYPE, PASS_SET_TEXTURE, PASS_SET_SIZE };

typedef paf::Plugin* (*FindFn)(const char*);
typedef paf::ui::Widget* (*PageRootFn)(const paf::Plugin*, const paf::IDParam&);
typedef paf::ui::Widget* (*FindChildFn)(paf::ui::Widget*, const paf::IDParam&, int);
typedef const char* (*TypeNameFn)();
typedef bool (*IsInheritFn)(paf::ui::Widget*, const char*);
// Its first argument is an intrusive_ptr, one pointer in memory: only read,
// and the plane adds a reference of its own.
typedef int (*SetTextureFn)(paf::ui::Widget*, paf::graph::Surface* const*, int, uint32_t);

// (math::v4 const&, Timer*, int32_t id, int32_t opt, float delay, AnimCB, void*)
typedef int (*PlaneSizeFn)(paf::ui::Widget*, const float*, void*, int, int, float, void*, void*) SONY_FLOATS;

const uint32_t kPasscodePage = 0x892604C8;   // power_manage_plugin: the passcode screen
const uint32_t kPasscodePlane = 0xD1312BD0;  // its plane, with Sony's blue
const uint32_t kUnderPage = 0x2D42C31C;      // the page under the start screen
const uint32_t kUnderPlane = 0xD487E9DD;     // its plane, with Sony's blue

struct HashID {  // laid out like paf::IDParam, without constructing one
    char str[sizeof(paf::IDParam) - sizeof(uint32_t)];
    uint32_t hash;
};

// ── State (UI thread only) ──────────────────────────────────────────────────
int g_found;              // 0 not looked up yet, 1 all found, -1 not (Sony's blue from then on)
struct BluePage {
    uint32_t page, plane;
    const char* name;
    paf::ui::Widget* open;  // as it was seen, NULL when it isn't open
    bool tried, ours;       // it was given the picture, and took it
};
BluePage g_pages[2] = {
    {kPasscodePage, kPasscodePlane, "passcode screen", NULL, false, false},
    {kUnderPage, kUnderPlane, "under the start screen", NULL, false, false},
};
enum { PAGE_PASSCODE, PAGE_UNDER };
bool g_openSeen;              // the passcode screen's opening is seen (pageOpenHook)
paf::graph::Surface* g_had;   // the picture there was the time before: compared, never used
int g_rest;                   // times round the UI loop until the pages are looked for again

bool userPointer(const void* p) {
    const uint32_t v = (uint32_t)p;
    return v >= 0x80000000u && v < 0xA0000000u && !(v & 3);
}

// In ScePaf's code, where its vtables are: not in the heap's range.
bool inPaf(const void* p) {
    static uint32_t text, size;
    if (!size) {
        tai_module_info_t ti;
        sceClibMemset(&ti, 0, sizeof(ti));
        ti.size = sizeof(ti);
        SceKernelModuleInfo mi;
        sceClibMemset(&mi, 0, sizeof(mi));
        mi.size = sizeof(mi);
        if (taiGetModuleInfo("ScePaf", &ti) < 0 || sceKernelGetModuleInfo(ti.modid, &mi) < 0) return false;
        text = (uint32_t)mi.segments[0].vaddr;
        size = mi.segments[0].memsz;
    }
    return !((uint32_t)p & 3) && (uint32_t)p - text < size;
}

bool findPassPaf() {
    if (g_found) return g_found > 0;
    g_found = 1;
    for (unsigned i = 0; i < sizeof(g_passPaf) / sizeof(g_passPaf[0]); i++) {
        PassPafFn& f = g_passPaf[i];
        const int rc = taiGetModuleExportFunc("ScePaf", f.lib, f.nid, &f.fn);
        if (rc >= 0 && f.fn) continue;
        logLine("wallpaper: passcode screen: %s not exported (0x%08X), Sony's blue stays", f.name, (unsigned)rc);
        g_found = -1;
    }
    return g_found > 0;
}

paf::ui::Widget* openPage(paf::Plugin* power, uint32_t which) {
    if (!userPointer(power)) return NULL;
    HashID id;
    sceClibMemset(&id, 0, sizeof(id));
    id.hash = which;
    paf::ui::Widget* page = ((PageRootFn)g_passPaf[PASS_PAGE_ROOT].fn)(power, *(const paf::IDParam*)&id);
    return userPointer(page) ? page : NULL;
}

// Gives a page's plane the picture, once each time it opens.
void dress(BluePage& p, paf::graph::Surface* picture, const char* when) {
    p.tried = true;
    HashID id;
    sceClibMemset(&id, 0, sizeof(id));
    id.hash = p.plane;
    paf::ui::Widget* plane = ((FindChildFn)g_passPaf[PASS_FIND_CHILD].fn)(p.open, *(const paf::IDParam*)&id, 0);
    if (!userPointer(plane)) {
        logLine("wallpaper: %s: its plane not found, Sony's blue stays", p.name);
        return;
    }
    const uint32_t* vt = *(const uint32_t* const*)plane;
    if (!inPaf(vt) || !((IsInheritFn)vt[0x64 / 4])(plane, ((TypeNameFn)g_passPaf[PASS_PLANE_TYPE].fn)())) {
        logLine("wallpaper: %s: not a plane, Sony's blue stays", p.name);
        return;
    }
    const int rc = ((SetTextureFn)g_passPaf[PASS_SET_TEXTURE].fn)(plane, &picture, 0, 0);
    p.ours = rc >= 0;
    // Sony's planes are 960 x 544, and what is on them is in their middle, which stays.
    const float wide = wallpaperWide();
    if (p.ours && wide != 960) {
        const float size[4] __attribute__((aligned(16))) = {wide, 544, 0, 0};
        ((PlaneSizeFn)g_passPaf[PASS_SET_SIZE].fn)(plane, size, NULL, 0x10004 /* ANIM_SIZE */, 0, 0.0f, NULL, NULL);
    }
    if (!p.ours) logLine("wallpaper: %s: not taken, Sony's blue stays, %s (0x%08X)", p.name, when, (unsigned)rc);
}

// Plugin::PageOpen(id, param), as SceShell calls it.
tai_hook_ref_t g_openRef;
paf::ui::Widget* pageOpenHook(paf::Plugin* plugin, const HashID* id, const void* param) {
    typedef paf::ui::Widget* (*F)(paf::Plugin*, const HashID*, const void*);
    // SceShell can come here before taiHEN has given the ref.
    while (!__atomic_load_n(&g_openRef, __ATOMIC_ACQUIRE)) sceKernelDelayThread(100);
    const bool passcode = userPointer(id) && id->hash == kPasscodePage;
    const _tai_hook_user* cur = (const _tai_hook_user*)g_openRef;
    const _tai_hook_user* next = (const _tai_hook_user*)cur->next;
    paf::ui::Widget* page = next ? ((F)next->func)(plugin, id, param) : ((F)cur->old)(plugin, id, param);
    if (!passcode || !userPointer(page)) return page;
    if (!findPassPaf()) return page;
    BluePage& p = g_pages[PAGE_PASSCODE];
    p.open = page;  // (its keys are dark with Sony's blue too)
    p.tried = p.ours = false;
    if (paf::graph::Surface* picture = wallpaperPicture()) dress(p, picture, "as it opened");
    return page;
}

// ── The keypad's keys ───────────────────────────────────────────────────────
PassPafFn g_keyPaf[] = {
    {"Handler::AddEventListener", 0x073F8C68, 0xFB7FE189, 0},
    {"Plugin::GetTexture", 0x4D9A9DD0, 0x38FFFE8E, 0},
    {"Surface::Release", 0xA070D6A7, 0x9FAF51CF, 0},
};
enum { KEY_ADD_LISTENER, KEY_GET_TEXTURE, KEY_RELEASE };
typedef int (*AddListenerFn)(paf::ui::Handler*, int, paf::ui::EventListener*, bool);
typedef void (*GetTextureFn)(paf::graph::Surface** ret, paf::Plugin*, const paf::IDParam&);
typedef void (*ReleaseFn)(paf::graph::Surface*);
typedef void (*SetSizeFn)(paf::graph::DrawObj*, const float*);
typedef paf::intrusive_ptr<paf::graph::Surface> SurfacePtr;  // one pointer in memory

const uint32_t kImePage = 0x9917A0AB;  // ime_plugin: its only page
const int kKeyPicture = 1, kKeyGlow = 3;  // which of a key's planes has its picture, and its press

int g_keysFound;                       // as g_found
paf::ui::Widget* g_keys[kPasscodeButtons];
uint32_t g_keyCodes[kPasscodeButtons];
bool g_keysDark;                       // g_keys wear the dark key now
int g_keysGen;                         // which keypad (its marker says which went)
paf::ui::Widget* g_keysMarked;         // its hide key, NULL once it has gone
bool g_keysSaid;
SceInt64 g_keysFrom;                   // since when it is looked for
int64_t g_keysSince;
int g_keysRest;                        // rounds until it is looked for again

// The keypad's lifetime: a marker on its hide key, deleted by PAF with it.
class KeysMarker : public paf::ui::EventListener {
public:
    explicit KeysMarker(int gen) : m_gen(gen) { m_autodelete = true; }
    virtual ~KeysMarker() {
        if (m_gen != g_keysGen) return;
        g_keysDark = false;
        g_keysMarked = NULL;
    }
    virtual int32_t Do(int32_t, paf::ui::Handler*, paf::ui::Event*) { return 0; }
private:
    int m_gen;
};
char g_keysMarkerMem[4][sizeof(KeysMarker)] __attribute__((aligned(8)));

bool findKeysPaf() {
    if (g_keysFound) return g_keysFound > 0;
    g_keysFound = 1;
    for (unsigned i = 0; i < sizeof(g_keyPaf) / sizeof(g_keyPaf[0]); i++) {
        PassPafFn& f = g_keyPaf[i];
        const int rc = taiGetModuleExportFunc("ScePaf", f.lib, f.nid, &f.fn);
        if (rc >= 0 && f.fn) continue;
        logLine("wallpaper: passcode keys: %s not exported (0x%08X), Sony's blue keys stay", f.name, (unsigned)rc);
        g_keysFound = -1;
    }
    return g_keysFound > 0;
}

// One of ime_plugin's keys: only it names its buttons so.
bool isKey(paf::ui::Widget* w) {
    const char* type = w->GetTypeName();
    return type && !sceClibStrncmp(type, "imeButton", 10);
}

// Looks for the passcode's keypad under w.
bool findKeypad(paf::ui::Widget* w, int depth) {
    paf::ui::Widget* keys[kPasscodeButtons];
    KeySeen seen[kPasscodeButtons];
    int n = 0;
    for (paf::list<paf::ui::Widget*>::iterator it = w->GetChildrenBegin(); it != w->GetChildrenEnd(); ++it) {
        paf::ui::Widget* key = *it;
        if (!isKey(key)) {
            if (depth < 8 && findKeypad(key, depth + 1)) return true;
            continue;
        }
        if (n < kPasscodeButtons) {
            keys[n] = key;
            seen[n].code = *(const uint32_t*)((uint32_t)key + 0x2C8);
            seen[n].picture = *(const uint32_t*)((uint32_t)key + 0x2CC);
        }
        n++;
    }
    if (!isPasscodeKeypad(seen, n)) return false;
    for (int i = 0; i < n; i++) {
        g_keys[i] = keys[i];
        g_keyCodes[i] = seen[i].code;
    }
    return true;
}

int giveKey(int i, paf::graph::Surface* s, int plane) {
    return g_keys[i]->SetTexture(*(const SurfacePtr*)&s, plane, 0);  // the key adds a reference of its own
}

// ── A press ─────────────────────────────────────────────────────────────────
paf::graph::Surface* g_glow;           // the music buttons' glow, kept once found

// ime_plugin gives a key its glow and the glow's size as each press begins (3.65:
// 0x81016704, 0x81008AD6), after this round and before the first picture of its fade
// in, so the next round changes both. It is added to what is under it, as the buttons'
// is. Nothing to give back: Sony's come with the next press, on any keypad.
// A number's sign turns blue with it (0x8100A100) and stays so, as the dots and the D-pad's
// highlight are blue too.
void glowsTick() {
    if (!g_keysDark || !g_glow) return;
    for (int i = 0; i < kPasscodeButtons; i++) {
        if (g_keyCodes[i] >= kCodeBox) continue;
        paf::graph::Surface* has = NULL;
        g_keys[i]->GetTexture(*(SurfacePtr*)&has, kKeyGlow, 0);
        if (has) ((ReleaseFn)g_keyPaf[KEY_RELEASE].fn)(has);  // only compared
        if (!has || has == g_glow || giveKey(i, g_glow, kKeyGlow) < 0) continue;
        const float size[4] __attribute__((aligned(16))) = {kGlowW, kGlowH, 0, 0};
        paf::graph::DrawObj* const plane = g_keys[i]->GetDrawObj(kKeyGlow);
        if (plane) ((const SetSizeFn*)*(const uint32_t*)plane)[0x2C / 4](plane, size);
    }
}

// Sony's own back on the numbers and delete.
bool sonysKeys(paf::Plugin* ime) {
    paf::graph::Surface* own[2] = {NULL, NULL};
    for (int i = 0; i < 2; i++) {
        HashID id;
        sceClibMemset(&id, 0, sizeof(id));
        id.hash = i ? kKeyGrey : kKeyBlue;
        ((GetTextureFn)g_keyPaf[KEY_GET_TEXTURE].fn)(&own[i], ime, *(const paf::IDParam*)&id);
    }
    const bool both = own[0] && own[1];
    for (int i = 0; both && i < kPasscodeButtons; i++)
        if (g_keyCodes[i] < kCodeBox && g_keyCodes[i] != kCodeHide) giveKey(i, own[g_keyCodes[i] == kCodeDelete], kKeyPicture);
    for (int i = 0; i < 2; i++)
        if (own[i]) ((ReleaseFn)g_keyPaf[KEY_RELEASE].fn)(own[i]);
    return both;
}

void darkKeys(paf::Plugin* ime) {
    int hide = 0;
    while (g_keyCodes[hide] != kCodeHide) hide++;
    paf::graph::Surface* dark = NULL;
    g_keys[hide]->GetTexture(*(SurfacePtr*)&dark, kKeyPicture, 0);
    if (!dark) return;  // not loaded yet: the next round
    int rc = 0;
    if (g_keysMarked != g_keys[hide]) {  // once for a keypad: ime_plugin keeps it from one unlock to the next
        const int gen = g_keysGen + 1;
        KeysMarker* m = new (g_keysMarkerMem[gen % 4]) KeysMarker(gen);
        rc = ((AddListenerFn)g_keyPaf[KEY_ADD_LISTENER].fn)(g_keys[hide], 0x100006 /* CB_COMMAND, never sent */, m, false);
        if (rc >= 0) {
            g_keysGen = gen;
            g_keysMarked = g_keys[hide];
        }
    }
    if (rc >= 0) {
        g_keysDark = true;
        for (int i = 0; rc >= 0 && i < kPasscodeButtons; i++)
            if (g_keyCodes[i] < kCodeBox && i != hide) rc = giveKey(i, dark, kKeyPicture);
        if (rc < 0) {
            sonysKeys(ime);
            g_keysDark = false;
        }
    }
    ((ReleaseFn)g_keyPaf[KEY_RELEASE].fn)(dark);
    if (g_keysDark && !g_glow) {  // PAF looks in its common resource for what ime_plugin doesn't have
        HashID id;
        sceClibMemset(&id, 0, sizeof(id));
        id.hash = kButtonGlow;
        ((GetTextureFn)g_keyPaf[KEY_GET_TEXTURE].fn)(&g_glow, ime, *(const paf::IDParam*)&id);
        if (!g_glow) logLine("wallpaper: passcode keys: the buttons' glow not found, a press stays Sony's");
    }
    if (rc >= 0) return;
    g_keysFound = -1;  // never tried again
    logLine("wallpaper: passcode keys: not taken, Sony's blue keys stay (0x%08X)", (unsigned)rc);
}

void keysTick() {
    const SceInt64 now = sceKernelGetProcessTimeWide();
    const KeysStep step = keysStep(g_pages[PAGE_PASSCODE].open != NULL, g_keysDark, now, &g_keysSince);
    if (step == KEYS_LEAVE) {
        g_keysFrom = 0;
        return;
    }
    if (!findKeysPaf()) return;
    if (step == KEYS_SONYS) {
        paf::Plugin* const ime = ((FindFn)g_passPaf[PASS_FIND].fn)("ime_plugin");
        if (!userPointer(ime) || !sonysKeys(ime)) {
            g_keysSince = now;  // again in a second
            return;
        }
        g_keysDark = false;
        return;
    }
    if (!g_keysFrom) {
        g_keysFrom = now;
        g_keysSaid = false;
        g_keysRest = 0;
    }
    // Every round for the first second, as it comes, then ten times a second.
    if (g_keysRest > 0) {
        g_keysRest--;
        return;
    }
    if (now - g_keysFrom > 1000000) g_keysRest = 5;
    paf::Plugin* const ime = ((FindFn)g_passPaf[PASS_FIND].fn)("ime_plugin");
    paf::ui::Widget* page = openPage(ime, kImePage);
    if (page && findKeypad(page, 0)) {
        darkKeys(ime);
    } else if (!g_keysSaid && now - g_keysFrom > 5000000) {
        g_keysSaid = true;
        logLine("wallpaper: passcode keys: no keypad as expected after 5 s, Sony's blue keys stay");
    }
}

void keypadTick() {
    keysTick();
    glowsTick();
}

}  // namespace

void wallpaperPasscodeTick(paf::graph::Surface* picture) {
    const bool same = picture == g_had;
    g_had = picture;
    // Default, and no passcode screen: nothing to do. (Its opening not seen: it is looked for.)
    if (!picture && !g_pages[0].open && !g_pages[1].open && !g_keysDark && g_openSeen) return;
    if (!findPassPaf()) return;
    // Finding the plugin takes PAF's lock on its list of them: six calls to the
    // kernel. A new picture and a new start screen are looked at straight away and
    // the passcode screen gets its picture as it opens, so what is left, a page
    // closing, is looked for ten times a second.
    if (same && g_openSeen && g_rest > 0) {
        g_rest--;
        keypadTick();  // each round: Sony's keypad comes when it likes
        return;
    }
    g_rest = 5;
    paf::Plugin* const power = ((FindFn)g_passPaf[PASS_FIND].fn)("power_manage_plugin");
    for (int i = 0; i < 2; i++) {
        BluePage& p = g_pages[i];
        paf::ui::Widget* open = openPage(power, p.page);
        if (open != p.open) {
            p.open = open;
            p.tried = p.ours = false;
        }
        if (open && picture && !p.tried) dress(p, picture, "once open");
    }
    keypadTick();
}

// Its setup has just opened a new page under the start screen.
void wallpaperPasscodeScreen() {
    g_pages[PAGE_UNDER].open = NULL;
    g_rest = 0;
}

void wallpaperWatchPasscode() {
    const SceUID uid = taiHookFunctionImport(&g_openRef, "SceShell", 0x4D9A9DD0, 0x30B442D9, (const void*)pageOpenHook);
    g_openSeen = uid >= 0;
    if (uid < 0) logLine("wallpaper: passcode screen: its opening isn't seen (0x%08X), the picture comes a frame later", (unsigned)uid);
}

bool wallpaperPasscodeShowing() { return g_pages[PAGE_PASSCODE].open && g_pages[PAGE_PASSCODE].ours; }
