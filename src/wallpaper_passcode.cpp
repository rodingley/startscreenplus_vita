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
 * On the passcode screen, with the picture or Sony's blue, the keys are the music panel's
 * buttons (theme_colours.h): the panels' background, Sony's button plate, and the signs, the
 * words above and a press's light, under the sign, in the panels' text's colour: a theme's, or
 * Panel Opacity's dark and white. The bar behind the words is that background too, its line the panels' outline. The four dots, their glow and
 * the glow of a number as it is pressed are in the colour a theme gives new notifications'
 * glow, or Sony's blue. The blue of Sony's blue keys is taken away: a shadow under each and some round the numbers. All are Sony's own pictures: only their 256 colours are changed
 * (mode_icons.cpp), and each is given in place of Sony's as Sony's code gives that.
 *
 * A picture is given to each key's own widget the way ime_plugin gives it, once its page has
 * the keypad. ime_plugin makes it first and queues its sliding in (3.65: 0x81002640,
 * 0x810028D6). They get Sony's own back after the screen has gone (passcode_keys.h). With no
 * room for the colours, they wear Sony's dark key, the one its hide key has. The outline round
 * the key the D-pad is on is in the glow's colour while the screen is open.
 *
 * Sony's text box, signs, sound, check and unlock aren't touched, and if anything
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

#include "mode_icons.h"
#include "notify_panel.h"
#include "paf_call.h"
#include "passcode_keys.h"
#include "settings.h"
#include "theme_colours.h"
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
    if (paf::graph::Surface* picture = wallpaperAfterPeel()) dress(p, picture, "as it opened");
    return page;
}

// ── The keypad's keys ───────────────────────────────────────────────────────
PassPafFn g_keyPaf[] = {
    {"Handler::AddEventListener", 0x073F8C68, 0xFB7FE189, 0},
    {"Plugin::GetTexture", 0x4D9A9DD0, 0x38FFFE8E, 0},
    {"Surface::Release", 0xA070D6A7, 0x9FAF51CF, 0},
    {"Widget::SetColor", 0x073F8C68, 0x627CDA4E, 0},
    {"TextObj::DrawObjType", 0xA070D6A7, 0xF408D743, 0},
};
enum { KEY_ADD_LISTENER, KEY_GET_TEXTURE, KEY_RELEASE, KEY_SET_COLOR, KEY_TEXT_TYPE };
typedef int (*AddListenerFn)(paf::ui::Handler*, int, paf::ui::EventListener*, bool);
typedef void (*GetTextureFn)(paf::graph::Surface** ret, paf::Plugin*, const paf::IDParam&);
typedef void (*ReleaseFn)(paf::graph::Surface*);
typedef void (*SetSizeFn)(paf::graph::DrawObj*, const float*);
typedef void (*ObjColorFn)(paf::graph::DrawObj*, const float*);
typedef bool (*ObjIsFn)(paf::graph::DrawObj*, const char* type);
typedef paf::intrusive_ptr<paf::graph::Surface> SurfacePtr;  // one pointer in memory

const uint32_t kImePage = 0x9917A0AB;  // ime_plugin: its only page
const int kKeyShadow = 0, kKeyPicture = 1, kKeySign = 2, kKeyGlow = 3;  // which of a key's planes has its shadow, its picture, its sign, and its press

int g_keysFound;                       // as g_found
paf::ui::Widget* g_keys[kPasscodeButtons];
uint32_t g_keyCodes[kPasscodeButtons];
bool g_keysDark;                       // g_keys wear the dark key now
bool g_inked;                          // and are the panels' buttons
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
        g_keysDark = g_inked = false;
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
paf::graph::Surface* g_buttonGlow;     // the music buttons' glow, kept once found

// ── In the panels' colours ────────────────────────────────────────────────────
// ime_plugin's (3.65: 0x81016704, 0x81065518, 0x81016BAC): the ten numbers' signs as they are
// pressed (0xBAD2EE55 on), the ten at rest (0xF3EC391A on), white with some of Sony's blue round
// them, a dot (0xB8A10D0D), and its glow once a number is in (0xA76581FD). Ours are over the pixels
// of the ones ime_plugin has given its keys: asking PAF for one takes 12 ms, whatever its size, as
// it reads it from its file, so the passcode screen came up choppy with 23 of them, one a picture
// (on the Vita, 30 Dec 2026).
const uint32_t kButtonPlate = 0x74319925;  // (common_resource.rco)
const int kRest = 10, kDot = 20, kDotGlow = 21, kKeysOwn = 22;  // which is which: a pressed number's is its own, one's at rest from kRest on
const int kGlowAt = kKeysOwn, kPlateAt = kKeysOwn + 1, kBarAt = kKeysOwn + 2, kRecoloured = kKeysOwn + 3;  // and the buttons' glow, their plate and the bar
Recoloured g_ours[kRecoloured];
paf::graph::Surface* g_sonys[kKeysOwn];  // what each is over, to be given back (its copy keeps it)
uint32_t g_coloured, g_stays;          // those in the colours they are to have now; those PAF wouldn't make
uint8_t g_glowNow[4];                  // the glow's colour they are in
const int kSignSide = 60, kDotSide = 64;
paf::graph::Surface* g_looked[kPasscodeButtons][2];    // what a key's two planes had when last looked at, not one of Sony's
// The bar behind the words (0xBDED84DD, 960 x 64, ime_plugin's only one of that size).
const int kBarW = 960, kBarH = 64;
paf::graph::Surface* g_bar;            // Sony's, kept once found
bool g_barOurs, g_barStays;            // the page's bar has been given ours; it can't be
int g_oursGiven;                       // how many times a key was, for the log
uint32_t g_bareSigns;                  // the numbers whose sign has no colour of the keys' on it now
PanelColours g_panel __attribute__((aligned(16)));  // the panels'
float g_keyInk[4] __attribute__((aligned(16)));     // their text's
float g_keySize[4] __attribute__((aligned(16)));    // a key's picture's size, as Sony has it
paf::graph::Surface* g_plate;          // Sony's plate, kept once found
paf::graph::Surface* g_inkGlow;        // the buttons' glow in it, NULL for Sony's white
const float kWhite[4] __attribute__((aligned(16))) = {1, 1, 1, 1};
// The shadow under each key (0xF239E45C: 000C69, 10 wider than the key all round) is the blue
// key's, not our button's, which has a black one of its own: its colour as Sony has it (3.65:
// 0x81007C14), and none.
const float kSonysShadow[4] __attribute__((aligned(16))) = {1, 1, 1, 0.7f}, kNoShadow[4] __attribute__((aligned(16))) = {1, 1, 1, 0};

uint32_t rgba(const float* c) {
    uint32_t v = 0;
    for (int i = 3; i >= 0; i--) v = v << 8 | (uint32_t)(c[i] * 255 + 0.5f);
    return v;
}

bool sameColour(uint32_t a, uint32_t b) {  // but for how it was rounded
    for (int i = 0; i < 4; i++, a >>= 8, b >>= 8) {
        const int off = (int)(a & 0xFF) - (int)(b & 0xFF);
        if (off < -1 || off > 1) return false;
    }
    return true;
}

void setObjColour(int key, int obj, const float* c) {
    paf::graph::DrawObj* const o = g_keys[key]->GetDrawObj(obj);
    if (o) ((const ObjColorFn*)*(const uint32_t*)o)[0x30 / 4](o, c);
}

// What a widget draws (passcode_keys.h), none if it isn't as expected.
Drawn* drawnBy(paf::ui::Widget* part, uint32_t* count) {
    Drawn* const all = *(Drawn* const*)((uint32_t)part + 0x24C);
    *count = *(const uint32_t*)((uint32_t)part + 0x250);
    if (!userPointer(all) || *count >= 32) *count = 0;
    return all;
}

// The words over the keypad: every part of ime_plugin's page with text of its own, its keys
// aside. from: the colour it is to have now, so nothing else is touched.
int wordsIn(paf::ui::Widget* w, const float* from, const float* to, int depth) {
    int done = 0;
    for (paf::list<paf::ui::Widget*>::iterator it = w->GetChildrenBegin(); it != w->GetChildrenEnd(); ++it) {
        paf::ui::Widget* part = *it;
        if (isKey(part)) continue;
        uint32_t count;
        const Drawn* const objs = drawnBy(part, &count);
        bool words = false;
        for (uint32_t i = 0; i < count && !words; i++) {
            paf::graph::DrawObj* const o = (paf::graph::DrawObj*)objs[i][0];
            words = userPointer(o) && inPaf(*(const void* const*)o) &&
                    ((const ObjIsFn*)*(const uint32_t*)o)[0](o, ((TypeNameFn)g_keyPaf[KEY_TEXT_TYPE].fn)());
        }
        if (words && sameColour(*(const uint32_t*)((uint32_t)part + 0x1B0), rgba(from))) {  // (its colour: 0x152D58 in libpaf)
            ((PlaneSizeFn)g_keyPaf[KEY_SET_COLOR].fn)(part, to, NULL, 0x10001 /* ANIM_COLOR */, 0, 0.0f, NULL, NULL);
            done++;
        }
        if (depth < 6) done += wordsIn(part, from, to, depth + 1);
    }
    return done;
}

void setObjSize(int key, int obj, const float* size) {
    paf::graph::DrawObj* const o = g_keys[key]->GetDrawObj(obj);
    if (o) ((const SetSizeFn*)*(const uint32_t*)o)[0x2C / 4](o, size);
}

// PAF looks in its common resource for what ime_plugin doesn't have.
paf::graph::Surface* sonysPicture(paf::Plugin* ime, uint32_t which) {
    HashID id;
    sceClibMemset(&id, 0, sizeof(id));
    id.hash = which;
    paf::graph::Surface* s = NULL;
    ((GetTextureFn)g_keyPaf[KEY_GET_TEXTURE].fn)(&s, ime, *(const paf::IDParam*)&id);
    return s;
}

void plateInFn(const uint8_t* was, const void* arg, uint8_t* to) { plateIn(was, *(const PanelColours*)arg, to); }
void barInFn(const uint8_t* was, const void* arg, uint8_t* to) { barIn(was, *(const PanelColours*)arg, to); }
const uint8_t* glowNow() {
    const uint8_t* const theme = notifyThemeGlow();
    return theme ? theme : kSonysGlow;
}
void sameIn(const uint8_t* was, const void*, uint8_t* to) { sceClibMemcpy(to, was, 4); }
void inkIn(const uint8_t* was, const void* arg, uint8_t* to) {
    for (int i = 0; i < 4; i++) to[i] = (uint8_t)(was[i] * ((const float*)arg)[i] + 0.5f);
}
void plainInFn(const uint8_t* was, const void*, uint8_t* to) { plainIn(was, to); }
void glowInFn(const uint8_t* was, const void* arg, uint8_t* to) { glowIn(was, (const uint8_t*)arg, to); }

// The keys have just been made dark: the panels' buttons instead.
void inkKeys(paf::Plugin* ime, paf::ui::Widget* page) {
    if (g_inked) return;
    if (!notifyThemeColours(g_panel.edge, g_panel.bg, g_panel.text)) g_panel = {{0, 0, 0, settingsGlass()}, {1, 1, 1, 1}, {1, 1, 1, kFrameAlpha}};  // Panel Opacity's, as the panels (rodi, 29 Dec 2026)
    if (!g_plate) g_plate = sonysPicture(ime, kButtonPlate);
    paf::graph::Surface* const plate =
        g_plate && recolourReady(g_ours, kRecoloured) ? recolouredCopy(g_ours[kPlateAt], g_plate, plateInFn, &g_panel) : NULL;
    int key = 0;
    while (g_keyCodes[key] >= kCodeBox) key++;  // (the digits' boxes are smaller)
    paf::graph::DrawObj* const first = g_keys[key]->GetDrawObj(kKeyPicture);
    if (!plate || !first) {  // all of it or nothing: dark signs on dark keys couldn't be read
        logLine("wallpaper: passcode screen: %s, the keys stay dark", g_plate ? "no room for the panels' colours" : "the buttons' plate not found");
        return;
    }
    g_inked = true;
    g_bareSigns = 0;
    g_barOurs = false;
    g_oursGiven = 0;
    sceClibMemset(g_looked, 0, sizeof(g_looked));
    const uint8_t* const glow = glowNow();
    if (sceClibMemcmp(g_glowNow, glow, 3)) g_coloured &= ((1u << kDot) - 1) & ~((1u << kRest) - 1);  // (those at rest have none of it)
    sceClibMemcpy(g_glowNow, glow, 3);
    sceClibMemcpy(g_keyInk, g_panel.text, sizeof(g_keyInk));
    sceClibMemcpy(g_keySize, (const void*)((uint32_t)first + 0x18), sizeof(g_keySize));  // (as ime_plugin keeps it: 0x81006DB8)
    // Its margins are drawn outside its size, as the glow's (passcode_keys.h).
    const float size[4] __attribute__((aligned(16))) = {kGlowW, kGlowH, 0, 0};
    int under = 0;
    for (int i = 0; i < kPasscodeButtons; i++) {
        if (g_keyCodes[i] >= kCodeBox) continue;
        giveKey(i, plate, kKeyPicture);
        setObjColour(i, kKeyShadow, kNoShadow);
        setObjSize(i, kKeyPicture, size);
        setObjColour(i, kKeySign, g_keyInk);
        lightHow(g_keys[i]->GetDrawObj(kKeyGlow), g_keyInk);
        // Its light under its sign, as under the icons on the music panel's buttons (rodi, 28 Dec 2026).
        uint32_t count;
        Drawn* const all = drawnBy(g_keys[i], &count);
        under += drawUnder(all, count, kKeyGlow, kKeySign);
    }
    g_inkGlow = NULL;
    if (rgba(g_keyInk) != rgba(kWhite) && g_buttonGlow) g_inkGlow = recolouredCopy(g_ours[kGlowAt], g_buttonGlow, inkIn, g_keyInk);
    const int words = wordsIn(page, kWhite, g_keyInk, 0);
    logLine("wallpaper: passcode screen in the panels' colours: background %08X, text %08X, %d words, light %s under %d signs, glow %02X%02X%02X, a key's picture was %d x %d",
            (unsigned)__builtin_bswap32(rgba(g_panel.bg)), (unsigned)__builtin_bswap32(rgba(g_keyInk)), words, g_inkGlow ? "in it" : "white", under, glow[0],
            glow[1], glow[2], (int)g_keySize[0], (int)g_keySize[1]);
}

paf::graph::Surface* pressGlow() { return g_inkGlow ? g_inkGlow : g_buttonGlow; }

// Which of ours a plane of a key has or is to have, by what it has now (-1: none), and gives it.
int oursOn(int key, int plane, int side, int pressed, int rest, paf::graph::Surface** looked) {
    paf::graph::Surface* has = NULL;
    g_keys[key]->GetTexture(*(SurfacePtr*)&has, plane, 0);
    if (has) ((ReleaseFn)g_keyPaf[KEY_RELEASE].fn)(has);  // only compared: the key has it
    if (!has || has == *looked) return -1;
    if (has == g_ours[pressed].copy) return pressed;
    if (has == g_ours[rest].copy) return rest;
    *looked = has;  // unless it is given one
    int which = has == g_sonys[pressed] ? pressed : has == g_sonys[rest] ? rest : -1;
    if (which < 0) {
        const uint8_t* const colours = pictureColours(has, side, side);
        if (!colours) return -1;
        which = pressed != rest && restSign(colours) ? rest : pressed;
    }
    const uint32_t bit = 1u << which;
    if (g_stays & bit) return -1;
    if (!(g_coloured & bit)) {
        if (!g_sonys[which]) g_sonys[which] = has;
        if (!recolouredCopy(g_ours[which], g_sonys[which], which >= kRest && which < kDot ? plainInFn : sonysGlow(g_glowNow) ? sameIn : glowInFn, g_glowNow)) {
            logLine("wallpaper: passcode screen: picture %d stays Sony's", which);
            g_stays |= bit;
            return -1;
        }
        g_coloured |= bit;
    }
    if (giveKey(key, g_ours[which].copy, plane) < 0) return -1;
    *looked = NULL;
    g_oursGiven++;
    return which;
}
// Sony's own there again, if it has one of ours.
void sonysOn(int key, int plane) {
    paf::graph::Surface* has = NULL;
    g_keys[key]->GetTexture(*(SurfacePtr*)&has, plane, 0);
    if (has) ((ReleaseFn)g_keyPaf[KEY_RELEASE].fn)(has);
    for (int i = 0; has && i < kKeysOwn; i++)
        if (has == g_ours[i].copy) giveKey(key, g_sonys[i], plane);
}

bool giveBar(paf::ui::Widget* w, bool ours, int depth);
// The keys and the words white again, and the bar black, as Sony's are.
void inkBack(paf::ui::Widget* page) {
    if (!g_inked) return;
    g_inked = false;
    logLine("wallpaper: passcode screen: its bar was %s, a dot or a number was given ours %d times", g_barOurs ? "ours" : "Sony's", g_oursGiven);
    for (int i = 0; i < kPasscodeButtons; i++) {
        if (g_keyCodes[i] >= kCodeBox) {
            sonysOn(i, kKeyPicture);
            sonysOn(i, kKeyGlow);
            continue;
        }
        sonysOn(i, kKeySign);
        setObjSize(i, kKeyPicture, g_keySize);
        setObjColour(i, kKeyShadow, kSonysShadow);
        setObjColour(i, kKeySign, kWhite);
        lightHow(g_keys[i]->GetDrawObj(kKeyGlow), kWhite);  // as ime_plugin made it (0x81007B42)
        uint32_t count;
        Drawn* const all = drawnBy(g_keys[i], &count);
        drawUnder(all, count, kKeySign, kKeyGlow);
    }
    if (page) wordsIn(page, g_keyInk, kWhite, 0);
    if (page && g_barOurs) giveBar(page, false, 0);
}

// The bar behind the words, somewhere under the page: ours, or Sony's again.
bool giveBar(paf::ui::Widget* w, bool ours, int depth) {
    for (paf::list<paf::ui::Widget*>::iterator it = w->GetChildrenBegin(); it != w->GetChildrenEnd(); ++it) {
        paf::ui::Widget* const part = *it;
        if (isKey(part)) continue;
        paf::graph::Surface* has = NULL;
        part->GetTexture(*(SurfacePtr*)&has, 0, 0);
        if (has) ((ReleaseFn)g_keyPaf[KEY_RELEASE].fn)(has);
        paf::graph::Surface* const made = g_ours[kBarAt].copy;
        if (has && (has == made || pictureColours(has, kBarW, kBarH))) {
            if (!g_bar) g_bar = has;  // (the copy keeps it: recolouredCopy)
            paf::graph::Surface* const to = ours ? recolouredCopy(g_ours[kBarAt], g_bar, barInFn, &g_panel) : g_bar;
            if (!to) {
                logLine("wallpaper: passcode screen: the bar stays Sony's");
                g_bar = NULL;
                g_barStays = true;  // not tried again
            }
            return to && part->SetTexture(*(const SurfacePtr*)&to, 0, 0) >= 0;
        }
        if (depth < 6 && giveBar(part, ours, depth + 1)) return true;
    }
    return false;
}

// The outline round the key the D-pad is on is in the glow's colour too (rodi, 28 Dec 2026). PAF has
// one for all of SceShell, two in fact, a player's each, and their colour is kept in its Environment
// (3.65: 0x13D20A). It is read again as the outline comes or its button's state changes (0x14268C):
// told that it has (none, as when no button has it), so Sony's is back on the next screen's too.
const uint32_t kOutlines[2] = {0x160, 0x200};
const uint32_t kOutlineColour = 0x30, kOutlineState = 0x74;
uint32_t g_outlines;                // SceShell's Environment while they are in ours
float g_outline[4];                 // the colour they were given
void outlineTick(bool open) {
    const uint8_t* const glow = glowNow();
    const bool ours = open && g_inked && !sonysGlow(glow);
    if (ours == (g_outlines != 0)) return;
    const uint32_t env = ours ? *(const uint32_t*)((uint32_t)g_keys[0] + 0x164) : g_outlines;
    if (!userPointer((const void*)env)) return;
    if (ours)
        for (int i = 0; i < 4; i++) g_outline[i] = i < 3 ? glow[i] / 255.0f : 1;
    int done = 0;
    for (uint32_t at : kOutlines) {
        if (!outlineTo((float*)(env + at + kOutlineColour), ours ? kSonysOutline : g_outline, ours ? g_outline : kSonysOutline)) continue;
        *(int*)(env + at + kOutlineState) = 0;
        done++;
    }
    g_outlines = ours ? env : 0;
    static bool said;
    if (!said || done != 2) logLine("wallpaper: passcode screen: the D-pad's outline %s (%d of 2)", ours ? "in the glow's colour" : "Sony's again", done);
    said = true;
}

// The numbers' signs, the dots and their glow: ime_plugin gives its own again as each comes
// (0x81016704, 0x81016BAC), and a round later it is ours. A pressed number's sign is in the
// glow's colour, so it has none of the words' on it then.
void oursTick() {
    for (int i = 0; i < kPasscodeButtons; i++) {
        const uint32_t code = g_keyCodes[i];
        if (code >= kCodeBox) {
            oursOn(i, kKeyPicture, kDotSide, kDot, kDot, &g_looked[i][0]);
            oursOn(i, kKeyGlow, kDotSide, kDotGlow, kDotGlow, &g_looked[i][1]);
        } else if (code >= '0' && code <= '9') {
            const int digit = (int)(code - '0'), which = oursOn(i, kKeySign, kSignSide, digit, kRest + digit, &g_looked[i][0]);
            const bool pressed = which == digit;
            if (pressed == (g_bareSigns >> i & 1)) continue;
            g_bareSigns ^= 1u << i;
            setObjColour(i, kKeySign, pressed ? kWhite : g_keyInk);
        }
    }
}

// ime_plugin gives a key its glow and the glow's size as each press begins (3.65:
// 0x81016704, 0x81008AD6), after this round and before the first picture of its fade
// in, so the next round changes both. It is added to what is under it, as the buttons'
// is. Nothing to give back: Sony's come with the next press, on any keypad.
// A number's sign turns blue with it (0x8100A100): with a theme, in its glow's colour.
void glowsTick() {
    paf::graph::Surface* const glow = pressGlow();
    if (!g_keysDark || !glow) return;
    for (int i = 0; i < kPasscodeButtons; i++) {
        if (g_keyCodes[i] >= kCodeBox) continue;
        paf::graph::Surface* has = NULL;
        g_keys[i]->GetTexture(*(SurfacePtr*)&has, kKeyGlow, 0);
        if (has) ((ReleaseFn)g_keyPaf[KEY_RELEASE].fn)(has);  // only compared
        if (!has || has == glow || giveKey(i, glow, kKeyGlow) < 0) continue;
        const float size[4] __attribute__((aligned(16))) = {kGlowW, kGlowH, 0, 0};
        setObjSize(i, kKeyGlow, size);
    }
}

// What the keys had, each with a reference of ours: given back as they were, as asking PAF for
// a picture takes 12 ms.
paf::graph::Surface* g_keysHad[kPasscodeButtons];
void hadGone() {
    for (paf::graph::Surface*& had : g_keysHad) {
        if (had) ((ReleaseFn)g_keyPaf[KEY_RELEASE].fn)(had);
        had = NULL;
    }
}
void sonysKeys() {
    for (int i = 0; i < kPasscodeButtons; i++)
        if (g_keysHad[i]) giveKey(i, g_keysHad[i], kKeyPicture);
    hadGone();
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
        hadGone();  // (a keypad that went with its keys dark)
        for (int i = 0; i < kPasscodeButtons; i++)
            if (g_keyCodes[i] < kCodeBox) g_keys[i]->GetTexture(*(SurfacePtr*)&g_keysHad[i], kKeyPicture, 0);
        for (int i = 0; rc >= 0 && i < kPasscodeButtons; i++)
            if (g_keyCodes[i] < kCodeBox && i != hide) rc = giveKey(i, dark, kKeyPicture);
        if (rc < 0) {
            sonysKeys();
            g_keysDark = false;
        }
    }
    ((ReleaseFn)g_keyPaf[KEY_RELEASE].fn)(dark);
    if (g_keysDark && !g_buttonGlow) {
        g_buttonGlow = sonysPicture(ime, kButtonGlow);
        if (!g_buttonGlow) logLine("wallpaper: passcode keys: the buttons' glow not found, a press stays Sony's");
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
        sonysKeys();
        inkBack(userPointer(ime) ? openPage(ime, kImePage) : NULL);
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
        if (g_keysDark) inkKeys(ime, page);
    } else if (!g_keysSaid && now - g_keysFrom > 5000000) {
        g_keysSaid = true;
        logLine("wallpaper: passcode keys: no keypad as expected after 5 s, Sony's blue keys stay");
    }
}

void keypadTick() {
    keysTick();
    glowsTick();
    const bool open = g_pages[PAGE_PASSCODE].open != NULL;
    outlineTick(open);
    if (!open || !g_keysDark || !g_inked) return;
    oursTick();
    // Words that come later too ("The passcode is not correct."), ten times a second.
    static int rest;
    const bool look = --rest < 0;
    if (look) rest = 5;
    if (!look) return;
    paf::Plugin* const ime = ((FindFn)g_passPaf[PASS_FIND].fn)("ime_plugin");
    paf::ui::Widget* const page = userPointer(ime) ? openPage(ime, kImePage) : NULL;
    if (page) wordsIn(page, kWhite, g_keyInk, 0);
    if (page && !g_barOurs && !g_barStays) g_barOurs = giveBar(page, true, 0);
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
    // The buttons' plate and glow once, now rather than as the first passcode screen comes. (If
    // power_manage_plugin doesn't give them, ime_plugin does then.)
    if ((g_plate && g_buttonGlow) || !findPassPaf() || !findKeysPaf()) return;
    paf::Plugin* const power = ((FindFn)g_passPaf[PASS_FIND].fn)("power_manage_plugin");
    if (!userPointer(power)) return;
    if (!g_plate) g_plate = sonysPicture(power, kButtonPlate);
    if (!g_buttonGlow) g_buttonGlow = sonysPicture(power, kButtonGlow);
}

void wallpaperWatchPasscode() {
    const SceUID uid = taiHookFunctionImport(&g_openRef, "SceShell", 0x4D9A9DD0, 0x30B442D9, (const void*)pageOpenHook);
    g_openSeen = uid >= 0;
    if (uid < 0) logLine("wallpaper: passcode screen: its opening isn't seen (0x%08X), the picture comes a frame later", (unsigned)uid);
}

bool wallpaperPasscodeShowing() { return g_pages[PAGE_PASSCODE].open && g_pages[PAGE_PASSCODE].ours; }
