/*
 * Settings > Theme & Background > Start Screen Plus > Peel Background: the
 * picture behind the peel, chosen as Sony's own start screen's is, on the page
 * beside it (Theme & Background > Start Screen; 3.65's Settings app).
 *
 * Sony's page (0x811167EE) is one row of up to three: pictures 226 x 128 with
 * round corners in a frame, the name under each, a check mark on the one in use
 * and a camera on the photo one. A tap on the photo opens Sony's photo list;
 * on another it opens a second page with that one larger and a button, which
 * sets it and goes back (0x81116C8C, 0x81115E0E, 0x81116370). Here the same,
 * from the same parts, all of theme_settings_plugin (one file on every firmware
 * from 3.60 to 3.74):
 * - the row is template 0xC5591F0D: the row Sony's page makes (0xD546D56F, in a
 *   list moved down by 98) with that move in it, 110 down in all;
 * - each picture is template 0xA3DEB845 (picture_page.h, kLooks);
 * - the second page is template 0x01260F21.
 * Settings gives each of our rows, a <user_custom> in the layout, a list item
 * and a box in it, both named after it, and leaves what goes in to the page's
 * owner (system_settings_core 0x81008A86).
 *
 * The three: what the home screen shows, its first page's picture or, when it
 * is the one in use, the page SceShell follows (home_picture.cpp), with the name
 * of the theme that is on, from app.db; the photo while it is the one in use, or else
 * Sony's empty tile; and Sony's blue. How they are chosen: peel_page.h. The first page
 * has that theme's small picture, as Sony's page and the Themes list have it, and the
 * second the home screen's itself.
 *
 * Settings may make a row again at any time, so no widget is kept from one tick
 * to the next. With nothing to do a tick looks at none at all: a row can't go
 * without its buttons, and their listeners say so as they go. The pictures are
 * read as Start Screen Plus opens, on a thread with the priority of Sony's own
 * for them, so they are there as the page in it opens; the home screen's is looked at
 * again then. Their memory, from PAF's GraphMem, is given back once Start Screen Plus
 * has closed and nothing uses them: Settings has about 1 MB left as Theme & Background
 * opens (30 Dec 2026), and the rest of it is Sony's pages'. Nothing is hooked, and the one
 * address used is in Sony's button (kOffColour).
 */
#include <psp2/io/fcntl.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <taihen.h>

#include <limits>  // before PAF's headers: their vector uses it without including it
#include <new>
#include <stdint.h>

#include <paf.h>

#include "home_picture_file.h"
#include "own_picture.h"
#include "page_row.h"
#include "paf_call.h"
#include "peel_page.h"
#include "picture_page.h"
#include "set_page.h"

void logLine(const char* fmt, ...);  // main.cpp
// sysmem_stub.S
extern "C" SceUID ssm_sceKernelAllocMemBlock(const char* name, int type, SceSize size, const void* opt);
extern "C" int ssm_sceKernelFreeMemBlock(SceUID uid);
extern "C" int ssm_sceKernelGetMemBlockBase(SceUID uid, void** base);

namespace {

using paf::graph::Surface;
using paf::ui::Widget;

// ── PAF, looked up at run time (no PAF imports, as in main.cpp) ────────────
struct PageFn {
    const char* name;
    uint32_t lib, nid;
    uintptr_t fn;
};
PageFn g_pagePaf[] = {
    {"Plugin::Find", 0x4D9A9DD0, 0x004D98CC, 0},
    {"Plugin::PageRoot", 0x4D9A9DD0, 0x16A302B9, 0},
    {"Plugin::TemplateOpen", 0x4D9A9DD0, 0xAB0DB9B0, 0},
    {"Plugin::GetTexture", 0x4D9A9DD0, 0x38FFFE8E, 0},
    {"MainThreadCallList::Register", 0x3C1965CD, 0x6735B503, 0},
    {"MainThreadCallList::Unregister", 0x3C1965CD, 0x4A8115D5, 0},
    {"Widget::FindChild", 0x073F8C68, 0x9D304F4A, 0},
    {"Widget::SetSize", 0x073F8C68, 0x046AA07D, 0},
    {"Widget::SetMetaAlpha", 0x073F8C68, 0x543F0959, 0},
    {"Widget::GetSize", 0x073F8C68, 0x2F924BAD, 0},
    {"Handler::AddEventListener", 0x073F8C68, 0xFB7FE189, 0},
    {"Widget::(takes the focus)", 0x073F8C68, 0x6A9532CE, 0},
    {"ButtonBase::Disable", 0x073F8C68, 0xA1173889, 0},
    {"Text::(its letters' size)", 0x073F8C68, 0x39B15B98, 0},
    {"ListView::GetListItem", 0x073F8C68, 0x52DD2529, 0},
    {"ListView::SetCellSize", 0x073F8C68, 0x344C6106, 0},
    {"ListView::GetCellSize", 0x073F8C68, 0xEFC9567F, 0},
    {"Plane::SetTexture", 0x073F8C68, 0x440A9334, 0},
    {"Button::SetTexture", 0x073F8C68, 0xEE87354F, 0},
    {"Widget::Hide", 0x073F8C68, 0x4588699E, 0},
    {"Box::TypeName", 0x073F8C68, 0x065D3B50, 0},
    {"Plane::TypeName", 0x073F8C68, 0x60C533C8, 0},
    {"Button::TypeName", 0x073F8C68, 0xB773464D, 0},
    {"ListView::TypeName", 0x073F8C68, 0x7D86A619, 0},
    {"::operator new", 0xA7D28DAE, 0xFC5CD359, 0},  // ScePafStdc
    {"::operator delete", 0xA7D28DAE, 0x1B77082E, 0},
    {"GraphMem::AllocOSMemory", 0xA070D6A7, 0xBBE8F063, 0},
    {"GraphMem::FreeOSMemory", 0xA070D6A7, 0x167F6801, 0},
    {"Surface::operator new", 0xA070D6A7, 0x6EA3E8FF, 0},
    {"Surface::Surface (over memory)", 0xA070D6A7, 0xB2ECA849, 0},
    {"Surface::AddRef", 0xA070D6A7, 0x29FC820B, 0},
    {"Surface::Release", 0xA070D6A7, 0x9FAF51CF, 0},
    {"Surface::GetPagePtr", 0xA070D6A7, 0x87657577, 0},
    {"Surface::GetRawTexture", 0xA070D6A7, 0xF3A83569, 0},
};
enum {
    P_FIND, P_ROOT, P_OPEN, P_GET_TEXTURE, P_CALLS_ADD, P_CALLS_REMOVE, P_CHILD, P_SIZE, P_ALPHA, P_GET_SIZE, P_LISTEN,
    P_FOCUS, P_DISABLE, P_LETTERS, P_ITEM, P_CELL_SIZE, P_GET_CELL, P_PLANE_TEXTURE, P_BUTTON_TEXTURE, P_HIDE, P_BOX_TYPE, P_PLANE_TYPE,
    P_BUTTON_TYPE, P_LIST_TYPE, P_PAF_NEW, P_PAF_DELETE, P_ALLOC, P_FREE, P_NEW, P_SURFACE, P_ADDREF, P_RELEASE, P_PAGE_PTR, P_RAW,
    P_COUNT
};
static_assert(sizeof(g_pagePaf) / sizeof(g_pagePaf[0]) == P_COUNT, "g_pagePaf and its names");

// An intrusive_ptr is one pointer in memory; these are given its address.
typedef paf::Plugin* (*FindFn)(const char*);
typedef Widget* (*RootFn)(const paf::Plugin*, const paf::IDParam&);
typedef int (*OpenFn)(paf::Plugin*, Widget*, const paf::IDParam&, const void* param);
typedef void (*GetTextureFn)(Surface** ret, paf::Plugin*, const paf::IDParam&);
typedef void (*CallsFn)(void (*)(void*), void*);
typedef Widget* (*ChildFn)(Widget*, const paf::IDParam&, int);
typedef void (*SetV4Fn)(Widget*, const float* v, void* timer, int anim, int, float, void*, void*) SONY_FLOATS;
typedef void (*AlphaFn)(Widget*, float alpha, void* timer, int anim, int, float, void*, void*) SONY_FLOATS;
typedef void (*HideFn)(Widget*, void* timer, int, float delay, void*) SONY_FLOATS;
typedef int (*ListenFn)(Widget*, int type, paf::ui::EventListener*, bool);
typedef int (*FocusFn)(Widget*, const void* how);
typedef void (*DisableFn)(Widget*, bool);
typedef int (*LettersFn)(Widget*, float size, int, int, int) SONY_FLOATS;
typedef Widget* (*ItemFn)(Widget* list, int segment, int cell);
typedef void (*CellSizeFn)(Widget*, int segment, int cell, const float* size);
typedef void (*GetCellFn)(float* size, Widget* list, int segment, int cell);
typedef const float* (*GetSizeFn)(const Widget*, int);
typedef int (*PlaneTextureFn)(Widget*, Surface* const*, int object, uint32_t texture);
typedef void (*ButtonTextureFn)(Widget*, Surface* const*);
typedef const char* (*TypeNameFn)();
typedef void* (*AllocFn)(int device, uint32_t size, const char* name, void* option);
typedef void (*FreeFn)(int device, void*);
typedef void* (*NewFn)(uint32_t size);
typedef void (*SurfaceFn)(void* self, int w, int h, int mode, int order, int pages, void* memory, int lineBytes,
                          int levels, int flag);
typedef int (*RefFn)(void*);
typedef void* (*PagePtrFn)(const Surface*, int page);
typedef const uint32_t* (*RawFn)(Surface*);

// (Not for those with SONY_FLOATS: a template drops it from its type.)
template <class F>
F paf_(int i) { return (F)g_pagePaf[i].fn; }

// Opening one of our pages, and going back to one, as Sony's page does
// (system_settings_core). Without them a tap sets the choice at once.
typedef int (*PageFnCall)(const char* xml, const char* page, const char* style);
typedef int (*BackFn)(const char* page, int);
uintptr_t g_openPage, g_goBack;

const uint32_t kSurfaceSize = 148;                   // what Sony's code asks for it
const int kRgba8888 = 4, kLinear = 1;                // ImageMode, ImageOrder
const int kMainMemory = 0;                           // GraphMem::DeviceType

// ── Sony's parts ────────────────────────────────────────────────────────────
const char kThemePlugin[] = "theme_settings_plugin", kThemeXml[] = "theme_settings.xml";
const uint32_t kPageList = 0x90531F74;     // system_settings_main: a page's list
const uint32_t kRowTemplate = 0xC5591F0D;  // a box with three places
const uint32_t kPlaces[kPeelChoices] = {0x924617CB, 0xBFF29A68, 0xC4D94024};
const uint32_t kPlane = partThat(WEARS_PICTURE), kSymbol = partThat(WEARS_CAMERA), kCheck = partThat(WEARS_CHECK),
               kButton = partThat(WEARS_FRAME);
const uint32_t kName = 0x9CCA1A2F;         // text
const uint32_t kCamera = 0x684716CF;       // texture: a folder with a camera
const uint32_t kFrame = 0xA6B4269E;        // texture: the frame, as the template has it
const uint32_t kEmpty = 0x8E336A76;        // texture: the frame of a photo tile with no photo
const uint32_t kSetTemplate = 0x01260F21;  // the second page's
const uint32_t kSetGroup = 0xC510BB55;     // all of it
const uint32_t kSetPicture = 0x9705E3E5;   // plane, 360 x 204
const uint32_t kSetButton = 0xD472D16E;
const uint32_t kTitle = 0x857FDA14;        // system_settings_main: a page's title
const int kOffColour = 0x28C;              // ButtonBase: its word's colour while it is off, four floats or NULL
const int kJobPriority = 0x10000114;       // of PAF's job threads, which run Sony's: 20 below the app's own
const uint32_t kStartBlue = 0xCA707736;    // power_manage_plugin: behind the start screen
const char kPowerRco[] = "vs0:vsh/shell/power_manage_plugin.rco";
const char kAppDb[] = "ur0:shell/db/app.db";
const float kRowW = 840, kRowH = 304;      // the template's own height
const float kSetH = 448;                   // the second page's: all below the title
const int kTickWork = 2000;                // us a tick puts into the page, but for its first piece

// PAF's number for a name (IDParam::ID2IDHash): the first four bytes of its SHA-1.
constexpr uint32_t turned(uint32_t v, int n) { return v << n | v >> (32 - n); }
constexpr uint32_t idOf(const char* name) {
    uint8_t m[64] = {};
    int n = 0;
    for (; name[n]; n++) m[n] = (uint8_t)name[n];
    m[n] = 0x80;
    m[62] = (uint8_t)(n * 8 >> 8);
    m[63] = (uint8_t)(n * 8);
    uint32_t w[80] = {}, h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)m[i * 4] << 24 | (uint32_t)m[i * 4 + 1] << 16 | (uint32_t)m[i * 4 + 2] << 8 | m[i * 4 + 3];
    for (int i = 16; i < 80; i++) w[i] = turned(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) {
        const uint32_t f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
        const uint32_t k = i < 20 ? 0x5A827999 : i < 40 ? 0x6ED9EBA1 : i < 60 ? 0x8F1BBCDC : 0xCA62C1D6;
        const uint32_t t = turned(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = turned(b, 30);
        b = a;
        a = t;
    }
    return h[0] + a;
}
static_assert(idOf("") == 0xDA39A3EE, "SHA-1");  // Sony's files have it as the number of no name
static_assert(sizeof(OUR_PAGE_ID) < 50 && sizeof(PICTURE_ROW_ID) < 50 && sizeof(PICTURE_PAGE_ID) < 50, "one block of SHA-1");
static_assert(sizeof(PICTURE_SET_ROW_ID) < 50 && sizeof(PICTURE_SET_PAGE_ID) < 50, "one block of SHA-1");
constexpr uint32_t kOursId = idOf(OUR_PAGE_ID), kPageId = idOf(PICTURE_PAGE_ID), kRowId = idOf(PICTURE_ROW_ID);
constexpr uint32_t kSetPageId = idOf(PICTURE_SET_PAGE_ID), kSetRowId = idOf(PICTURE_SET_ROW_ID);

struct HashID {  // laid out like paf::IDParam, without constructing one
    char str[sizeof(paf::IDParam) - sizeof(uint32_t)];
    uint32_t hash;
};
struct NamedBy {
    HashID id;
    explicit NamedBy(uint32_t hash) {
        sceClibMemset(&id, 0, sizeof(id));
        id.hash = hash;
    }
    operator const paf::IDParam&() const { return *(const paf::IDParam*)&id; }
};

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

// The widget of that name and kind in root, or NULL.
Widget* part(Widget* root, uint32_t id, int type) {
    Widget* w = paf_<ChildFn>(P_CHILD)(root, NamedBy(id), 0);
    if (!userPointer(w) || !inPaf(*(const void* const*)w)) return NULL;
    return type < 0 || w->IsInherit(paf_<TypeNameFn>(type)()) ? w : NULL;
}
void setSize(Widget* w, float x, float y) {
    const float v[4] __attribute__((aligned(16))) = {x, y, 0, 0};
    ((SetV4Fn)g_pagePaf[P_SIZE].fn)(w, v, NULL, 0x10004 /* ANIM_SIZE */, 0, 0.0f, NULL, NULL);
}
void setAlpha(Widget* w, float a) {
    ((AlphaFn)g_pagePaf[P_ALPHA].fn)(w, a, NULL, 0x10003 /* ANIM_META_ALPHA */, 0, 0.0f, NULL, NULL);
}
uint32_t nameOf(const Widget* w) {  // its number, read as home_picture.cpp does
    struct Named : Widget {
        uint32_t hash() const { return ((const HashID*)&m_name)->hash; }
    };
    return static_cast<const Named*>(w)->hash();
}
Surface* texture(paf::Plugin* plugin, uint32_t id) {  // a reference to release, or NULL
    Surface* s = NULL;
    if (userPointer(plugin)) paf_<GetTextureFn>(P_GET_TEXTURE)(&s, plugin, NamedBy(id));
    return s;
}

// ── The choices, as they stand ──────────────────────────────────────────────
// Pictures, PICTURE_* (peel_page.h): each choice's, and the small ones of the home screen
// and of Default. All are made alike (thumbFull); the second page has the home screen's
// and Default's as the peel has them, bigger.
const int kPackage = kPeelChoices, kStart = kPeelChoices + 1;
const int kPictures = kPeelChoices + 2;
volatile int g_picture[kPictures];
SmallSize g_size[kPictures];  // set before it is told
const SmallSize kBox = {226, 128};  // as big as Sony's page draws it
const uint32_t kBoxRoom = ((kBox.w + 7) & ~7) * kBox.h * 4;
static_assert(!(kBoxRoom & 63) && !(kThumbSize & 63), "room");
uint32_t roomFor(int i) { return i >= kPeelChoices || kPeelOrder[i].wallpaper == WALLPAPER_OWN ? kBoxRoom : kThumbSize; }
int smallOf(int wallpaper) { return wallpaper == WALLPAPER_HOME ? kPackage : kStart; }

PicturePageSetting g_setting;
int g_found;     // 0 not looked up yet, 1 all found, -1 not
bool g_failed;   // one of Sony's parts wasn't there: a list from the next layout on
bool g_watching;
int g_away;      // ticks since Theme & Background was last seen
int g_left;      // and since one of our pages was
const int kLeft = 10;  // more than from one page to the next
bool g_closing;  // told already that they have gone
bool g_open;     // the page or its second one
bool g_ready;    // with memory for its pictures, or none to be had: g_picture is this opening's
SceInt64 g_openedAt;
int g_ticks;     // since it opened
int g_turn;      // every tick
volatile bool g_again[kPeelChoices];  // the picture is another by now
volatile bool g_homeLook;             // whether the home screen's is: for the thread

// The row: how far it is filled, and what it shows.
int g_first;              // the choice in the first place: peelFirst, as the page opened
int g_dressed;            // the choices from there on that have their place done
bool g_filled;
const int kNotKnown = -2;
int g_marked;             // the setting whose place has the check mark, or kNoMark
bool g_worn[kPeelChoices];
SceInt64 g_wornAt[kPeelChoices];  // while it comes up, else 0
int g_focusOn = -1;       // the place that gets the focus back
bool g_covered;           // the second page is over it
bool g_named;             // the home screen's place has its name
volatile bool g_rowGone;  // one of its buttons went
// The second page.
int g_tapped = -1;        // whose place, or -1
SetPage g_set;            // how far it is (set_page.h)
bool g_setWorn;           // it has its picture
SceInt64 g_setWornAt;     // while it comes up, else 0
PeelSelect g_select;
int g_firstHigh;          // the first page's row, as a tap finds it: whether a height can be told
volatile bool g_setGone;

// The home screen's name, written by the thread before its picture is told.
char16_t g_name[128];
volatile int g_homePage;  // whose picture it is, from 0

int pictureOf(int i) {
    return g_ready && boxShows(kPeelOrder[i].wallpaper, g_setting.chosen()) ? g_picture[i] : PICTURE_NONE;
}
// What a place on the first page shows, and how far that is.
int shownIn(int i, int* which) {
    const int small = smallOf(kPeelOrder[i].wallpaper), is = g_ready ? g_picture[small] : PICTURE_NONE;
    const bool has = boxOfSmall(kPeelOrder[i].wallpaper, is);
    *which = has ? small : i;
    return has ? is : pictureOf(i);
}
bool homeNamed() { return g_ready && nameKnown(g_picture[kPackage]); }
int placeOf(int wallpaper) {
    for (int i = 0; i < kPeelChoices; i++)
        if (kPeelOrder[i].wallpaper == wallpaper) return i;
    return -1;
}

void tapped(int i);
void setPressed();

// A button was pressed: one for each, in PAF's memory and deleted by PAF with
// it, as Sony's own are.
const int kSetPress = kPeelChoices;
class Press : public paf::ui::EventListener {
public:
    explicit Press(int at) : m_at(at) { m_autodelete = true; }
    virtual int32_t Do(int32_t, paf::ui::Handler*, paf::ui::Event*) {
        if (g_open) m_at == kSetPress ? setPressed() : tapped(m_at);
        return 0;
    }
    virtual ~Press() { (m_at == kSetPress ? g_setGone : g_rowGone) = true; }  // its row is going
    static void operator delete(void* p) { paf_<void (*)(void*)>(P_PAF_DELETE)(p); }
private:
    int m_at;
};
void listen(Widget* button, int at) {
    void* const mem = paf_<NewFn>(P_PAF_NEW)(sizeof(Press));
    if (mem) paf_<ListenFn>(P_LISTEN)(button, 0x10000008 /* CB_BTN_DECIDE */, new (mem) Press(at), true);
}

// ── Getting the pictures: the thread ─────────────────────────────────────────
uint8_t* g_memory;
Surface* g_surface[kPictures];
int g_leftAt[kPictures];  // the tick only we had it again
volatile bool g_working, g_enough;
SceInt64 g_closedAt;
bool g_waitSaid;

uint8_t* roomOf(int i) {
    uint8_t* at = g_memory;
    for (int k = 0; k < i; k++) at += roomFor(k);
    return at;
}

struct WorkBlock {
    SceUID uid;
    uint8_t* base;
    explicit WorkBlock(uint32_t n) : uid(-1), base(NULL) {
        uid = ssm_sceKernelAllocMemBlock("StartScreenPlusThumbs", 0x0C20D060 /* USER_RW */, (n + 0xFFF) & ~0xFFFu, NULL);
        if (uid >= 0 && ssm_sceKernelGetMemBlockBase(uid, (void**)&base) < 0) base = NULL;
    }
    ~WorkBlock() {
        if (uid >= 0) ssm_sceKernelFreeMemBlock(uid);
    }
};
struct ReadFile {
    SceUID fd;
    explicit ReadFile(const char* path) : fd(sceIoOpen(path, SCE_O_RDONLY, 0)) {}
    ~ReadFile() {
        if (fd >= 0) sceIoClose(fd);
    }
    operator HomeFile() { return HomeFile{read, this}; }
    static int read(void* c, uint32_t at, void* to, uint32_t n) { return sceIoPread(((ReadFile*)c)->fd, to, n, at); }
};
int notEnough(void*) { return g_enough ? -1 : 0; }

int ofPhoto(uint8_t* out, SmallSize* is, uint8_t* work) {
    *is = kBox;
    {
        ReadFile whole(OWN_PICTURE_WHOLE_FILE);
        if (whole.fd >= 0) {
            const int rc = thumbPhoto(whole, out, work, notEnough, NULL, *is);
            if (rc == 0 || rc == -5) return rc;
        }
    }
    ReadFile f(OWN_PICTURE_FILE);
    return f.fd < 0 ? f.fd : thumbPhoto(f, out, work, notEnough, NULL, *is);
}
// Sony's own small picture for its default start screen.
int ofStart(uint8_t* out, SmallSize* is, uint8_t* work) {
    ReadFile f("vs0:data/internal/theme/defaultTheme_startScreen.png");
    *is = kBox;
    return f.fd < 0 ? f.fd : thumbImage(f, out, work, notEnough, NULL, *is);
}
int ofBlue(uint8_t* out, SmallSize* is, uint8_t* work) {
    ReadFile f(kPowerRco);
    if (f.fd < 0) return f.fd;
    const SceOff size = sceIoLseek(f.fd, 0, SCE_SEEK_END);
    if (size <= 0 || size > 0x100000) return -1;
    return thumbTexture(f, (uint32_t)size, kStartBlue, out, is, work, notEnough, NULL);
}

// The home screen's, both of them.
HomeBox g_box;
int findBox(uint8_t* work, bool anyName, HomeBox* box, uint16_t* name, int room) {
    char theme[kThemeName];
    g_setting.theme(theme);
    ReadFile db(kAppDb);
    return db.fd < 0 ? db.fd : homeBoxFind(db, g_setting.chosen() == WALLPAPER_HOME, theme, g_setting.language(), anyName, work, box, name, room);
}
const int kNoPackage = 1;
int ofPackage(uint8_t* out, SmallSize* is, uint8_t* work) {
    if (!g_box.package.path[0]) return kNoPackage;
    ReadFile f(g_box.package.path);
    *is = kBox;
    return f.fd < 0 ? f.fd : thumbImage(f, out, work, notEnough, NULL, *is);
}
void tellPackage(int rc) {
    __sync_synchronize();
    g_picture[kPackage] = rc ? PICTURE_NOT_MADE : PICTURE_MADE;
    if (rc < 0) logLine("picture page: the theme's small picture can't be had (0x%08X) %.200s", (unsigned)rc, g_box.package.path);
}
// The peel shows Sony's blue for a page with a picture that can't be made, so
// this does too.
int ofHome(uint8_t* out, SmallSize* is, uint8_t* work) {
    int n = -1;
    for (int tries = 0; tries < 5 && n < 0; tries++) {  // Sony may be writing it
        if (tries) sceKernelDelayThread(200000);
        if (g_enough) return -5;
        n = findBox(work, tries == 4, &g_box, (uint16_t*)g_name, sizeof(g_name) / 2);
    }
    if (n < 0) return n;
    g_homePage = n;
    if (!((uint16_t*)g_name)[0]) logLine("picture page: the theme that is on has no name in the list of themes: Home Screen");
    const int small = ofPackage(roomOf(kPackage), &g_size[kPackage], work);
    if (small == -5) return -5;
    tellPackage(small);  // on the page before the other is begun
    if (!g_box.there) return ofBlue(out, is, work);
    const HomePage& page = g_box.page;
    int rc = homeBoxRead(g_box.line, out, is, work, notEnough, NULL);
    if (rc == 1) {
        if (!page.path[0]) {
            rc = thumbWave(page.wave, out, work, notEnough, NULL);
        } else {
            ReadFile f(page.path);
            rc = f.fd < 0 ? f.fd : thumbImage(f, out, work, notEnough, NULL, {kThumbW, kThumbH}, true);
        }
        is->w = kThumbW;
        is->h = kThumbH;
        if (!rc) homeBoxKeep(g_box.line, out);
    }
    if (rc == -5) return rc;
    if (rc == -2 || rc == -3) return ofBlue(out, is, work);
    // A theme without a small picture, or none: this one made small.
    if (!rc && small) {
        const int made = thumbSmaller(out, *is, false, roomOf(kPackage), work, notEnough, NULL, g_size[kPackage] = kBox);
        if (made == -5) return -5;
        if (!made) tellPackage(0);
    }
    return rc;
}
// Whether either is another by now: a theme or a background was set meanwhile.
bool homeChanged(uint8_t* work) {
    static HomeBox now;
    uint16_t name[1];
    return findBox(work, false, &now, name, 1) >= 0 && now.there && !homeBoxSame(now, g_box);
}

// The home screen's last: it can take longest.
int nextPicture() {
    int next = -1;
    for (int i = 0; i < kPeelChoices; i++) {
        const bool home = kPeelOrder[i].wallpaper == WALLPAPER_HOME;
        if (home && !g_setting.themeOn()) continue;  // no place for it
        if (home ? next < 0 && homeAsked(g_picture[i], g_picture[kPackage]) :
            g_picture[i] == PICTURE_ASKED && (next < 0 || kPeelOrder[next].wallpaper == WALLPAPER_HOME)) next = i;
    }
    return next;
}

void getPictures() {
    WorkBlock work(kThumbWork);
    if (!work.base) logLine("picture page: no memory to make its pictures (0x%08X)", (unsigned)work.uid);
    for (int i; !g_enough && ((i = nextPicture()) >= 0 || g_homeLook);) {
        if (i < 0) {
            g_homeLook = false;
            __sync_synchronize();
            if (work.base && homeChanged(work.base)) g_again[placeOf(WALLPAPER_HOME)] = true;
            continue;
        }
        uint8_t* const out = roomOf(i);
        const int what = kPeelOrder[i].wallpaper;
        if (what == WALLPAPER_DEFAULT && work.base) {
            const int small = ofStart(roomOf(kStart), &g_size[kStart], work.base);
            if (small == -5) break;
            __sync_synchronize();
            g_picture[kStart] = small ? PICTURE_NOT_MADE : PICTURE_MADE;
            if (small) logLine("picture page: Sony's small picture for Default can't be had (0x%08X)", (unsigned)small);
        } else if (what == WALLPAPER_DEFAULT) {
            g_picture[kStart] = PICTURE_NOT_MADE;
        }
        const int rc = !work.base                  ? -10
                       : what == WALLPAPER_OWN     ? ofPhoto(out, &g_size[i], work.base)
                       : what == WALLPAPER_DEFAULT ? ofBlue(out, &g_size[i], work.base)
                                                   : ofHome(out, &g_size[i], work.base);
        if (rc == -5) break;
        if (what == WALLPAPER_HOME && g_picture[kPackage] == PICTURE_ASKED) tellPackage(rc);  // not come to
        __sync_synchronize();
        g_picture[i] = rc ? PICTURE_NOT_MADE : PICTURE_MADE;
        if (rc) logLine("picture page: %s: no picture (0x%08X)", kPeelOrder[i].word, (unsigned)rc);
    }
}
int thumbThread(SceSize, void*) {
    getPictures();  // on its own, so what it took is given back: nothing after the next call runs
    __sync_synchronize();
    g_working = false;
    return sceKernelExitDeleteThread(0);
}

void startThread() {
    g_working = true;
    __sync_synchronize();
    SceUID t = sceKernelCreateThread("StartScreenPlusThumbs", thumbThread, kJobPriority, 0x8000, 0, 0, NULL);
    if (t < 0) t = sceKernelCreateThread("StartScreenPlusThumbs", thumbThread, 0x10000100, 0x8000, 0, 0, NULL);
    const int rc = t < 0 ? t : sceKernelStartThread(t, 0, NULL);
    if (rc >= 0) return;
    if (t >= 0) sceKernelDeleteThread(t);
    g_working = false;
    static bool said;
    if (!said) logLine("picture page: no thread (0x%08X)", (unsigned)rc);
    said = true;
}

// ── PAF's side of the pictures: the UI thread ───────────────────────────────
// Every reference of ours.
int release(int i) {
    int left = 0;
    if (g_surface[i]) left |= paf_<RefFn>(P_RELEASE)(g_surface[i]);
    g_surface[i] = NULL;
    return left;
}
bool onlyOurs(Surface* s) {
    paf_<RefFn>(P_ADDREF)(s);
    return paf_<RefFn>(P_RELEASE)(s) == 1;
}
// PAF's surface over a picture, as wallpaper.cpp makes the wallpaper's: once,
// for both pages. NULL when PAF won't have it.
Surface* const* surfaceOf(int i) {
    if (g_surface[i]) return &g_surface[i];
    uint8_t* const pixels = roomOf(i);
    void* mem = paf_<NewFn>(P_NEW)(kSurfaceSize);
    if (!mem) return NULL;
    paf_<SurfaceFn>(P_SURFACE)(mem, g_size[i].w, g_size[i].h, kRgba8888, kLinear, 1, pixels, 0, 1, 0);
    Surface* s = (Surface*)mem;
    paf_<RefFn>(P_ADDREF)(s);
    g_surface[i] = s;
    const uint32_t* t = paf_<RawFn>(P_RAW)(s);  // the GPU's own words
    if (paf_<PagePtrFn>(P_PAGE_PTR)(s, 0) == pixels && t && (t[2] & ~3u) == (uint32_t)pixels) return &g_surface[i];
    logLine("picture page: PAF didn't take picture %d", i);
    release(i);
    return NULL;
}

// Once Start Screen Plus is there: what is left of the time before goes first.
bool givenBack(bool now);
void getMemory() {
    if (!givenBack(false)) return;
    g_enough = g_homeLook = false;
    g_name[0] = 0;
    const uint32_t size = (uint32_t)(roomOf(kPictures) - roomOf(0) + 0xFFF) & ~0xFFFu;
    g_memory = (uint8_t*)paf_<AllocFn>(P_ALLOC)(kMainMemory, size, "StartScreenPlusThumbs", NULL);
    if (!g_memory) logLine("picture page: no memory for its pictures (%u KB)", (unsigned)(size / 1024));
    for (int i = 0; i < kPeelChoices; i++) {
        g_again[i] = false;
        g_picture[i] = !g_memory ? PICTURE_NOT_MADE : kPeelOrder[i].wallpaper == WALLPAPER_OWN ? PICTURE_NONE : PICTURE_ASKED;
    }
    g_picture[kPackage] = g_picture[kStart] = g_memory ? PICTURE_ASKED : PICTURE_NOT_MADE;
    g_ready = true;
}

// Once Start Screen Plus has gone: the thread stopped, every reference of ours, then
// the memory. True when there is nothing left to give back.
bool givenBack(bool now) {
    g_enough = true;
    if (!g_memory) return !g_working;
    if (g_working) return false;
    // The GPU has long finished with them.
    if (!now && sceKernelGetProcessTimeWide() - g_closedAt < 250000) return false;
    for (int i = 0; i < kPictures; i++) {
        if (!g_surface[i] || onlyOurs(g_surface[i])) continue;
        if (!g_waitSaid) logLine("picture page: PAF still uses a picture, freed later");
        g_waitSaid = true;
        g_closedAt = sceKernelGetProcessTimeWide();
        return false;
    }
    int left = 0;
    for (int i = 0; i < kPictures; i++) left |= release(i);
    if (left) logLine("picture page: PAF still holds a picture, their memory stays");
    else paf_<FreeFn>(P_FREE)(kMainMemory, g_memory);
    g_memory = NULL;
    return true;
}

// ── The page and its second one: looked up at every use ─────────────────────
Widget* rootOf(paf::Plugin* theme, uint32_t page) {
    Widget* w = userPointer(theme) ? paf_<RootFn>(P_ROOT)(theme, NamedBy(page)) : NULL;
    return userPointer(w) ? w : NULL;
}
int g_madeAgain;    // rows the list had let go of, got back

// A page's one row: Settings' item for it, and the box we fill.
struct Row {
    Widget *list, *item, *box;
    Row() : list(NULL), item(NULL), box(NULL) {}
    Row(Widget* page, uint32_t id, float height) : list(part(page, kPageList, P_LIST_TYPE)), item(NULL), box(NULL) {
        if (!list) return;
        struct First {  // for page_row.h
            const Row& row;
            float height;
            bool gave;
            Widget* item() const {
                Widget* w = paf_<ItemFn>(P_ITEM)(row.list, 0, 0);
                return userPointer(w) && inPaf(*(const void* const*)w) ? w : NULL;
            }
            void give() {
                gave = true;
                row.size(height);
            }
        } first = {*this, height, false};
        Widget* const w = rowThere(first);
        if (first.gave && w) g_madeAgain++;
        if (!w || nameOf(w) != id) return;
        item = w;
        box = part(item, id, P_BOX_TYPE);
    }
    // The list may make or let go of the row in it.
    void size(float height) const {
        const float size[4] __attribute__((aligned(16))) = {kRowW, height, 0, 0};
        paf_<CellSizeFn>(P_CELL_SIZE)(list, 0, 0, size);
    }
    // As Settings does when a row's height changes (system_settings_core
    // 0x810137AE).
    void show(float height) const {
        setAlpha(box, 1);
        setSize(item, kRowW, height);
        size(height);
    }
    int cell() const {  // the height the list has for it
        float v[4] __attribute__((aligned(16))) = {0, 0, 0, 0};
        if (list) paf_<GetCellFn>(P_GET_CELL)(v, list, 0, 0);
        return v[1] > 0 && v[1] < 10000 ? (int)v[1] : 0;
    }
};
// A widget's height, 0 when it can't be told.
int heightOf(const Widget* w) {
    const float* v = w ? paf_<GetSizeFn>(P_GET_SIZE)(w, 0) : NULL;
    return userPointer(v) && v[1] > 0 && v[1] < 10000 ? (int)v[1] : 0;
}
int open(paf::Plugin* theme, uint32_t id, Widget* in) {
    const void* param[2] = {NULL, NULL};  // TemplateOpenParam: no event table, no sibling
    return paf_<OpenFn>(P_OPEN)(theme, in, NamedBy(id), param);
}
// A paf::wstring is {data, length, allocator}; this one points at ours, which
// the text copies.
void setText(Widget* w, const char16_t* s) {
    struct {
        const char16_t* ptr;
        uint32_t count, alloc;
    } str = {s, 0, 0};
    while (s[str.count]) str.count++;
    w->SetString(*(const paf::wstring*)&str);
}
void setFrame(paf::Plugin* theme, Widget* button, uint32_t id) {
    Surface* s = texture(theme, id);
    if (!s) return;
    paf_<ButtonTextureFn>(P_BUTTON_TEXTURE)(button, &s);
    paf_<RefFn>(P_RELEASE)(s);
}
// A place without its picture; the photo's is Sony's empty tile (0x8111FBA2).
void empty(paf::Plugin* theme, Widget* place, int i) {
    Widget *plane = part(place, kPlane, P_PLANE_TYPE), *button = part(place, kButton, P_BUTTON_TYPE);
    Surface* const none = NULL;
    if (!plane || !button) return;
    paf_<PlaneTextureFn>(P_PLANE_TEXTURE)(plane, &none, 0, 1);
    setAlpha(plane, 0);
    if (kPeelOrder[i].wallpaper == WALLPAPER_OWN) setFrame(theme, button, kEmpty);
}
// The name of a place: its theme's for the home screen's, once it's known.
const char16_t* nameOfPlace(int i) {
    const bool known = kPeelOrder[i].wallpaper == WALLPAPER_HOME && homeNamed();
    __sync_synchronize();
    return known && g_name[0] ? g_name : g_setting.word(kPeelOrder[i].word);
}

bool dress(paf::Plugin* theme, Widget* place, int i) {
    Widget *symbol = part(place, kSymbol, P_PLANE_TYPE), *button = part(place, kButton, P_BUTTON_TYPE),
           *name = part(place, kName, -1);
    if (!part(place, kPlane, P_PLANE_TYPE) || !part(place, kCheck, P_PLANE_TYPE) || !symbol || !button || !name) return false;
    if (kPeelOrder[i].wallpaper == WALLPAPER_OWN) {
        if (Surface* s = texture(theme, kCamera)) {
            setSize(symbol, 96, 78);  // as big as it is
            paf_<PlaneTextureFn>(P_PLANE_TEXTURE)(symbol, &s, 0, 0);
            setAlpha(symbol, 1);
            paf_<RefFn>(P_RELEASE)(s);
        }
        if (!boxShows(WALLPAPER_OWN, g_setting.chosen()) || !ownPictureThere()) empty(theme, place, i);
        const float letters = photoWordSize(g_setting.language());
        if (letters > 0) ((LettersFn)g_pagePaf[P_LETTERS].fn)(name, letters, 1, 0, 0);
    }
    if (kPeelOrder[i].wallpaper != WALLPAPER_HOME) setText(name, nameOfPlace(i));
    listen(button, i);
    return true;
}

// This tick's time, but always one thing.
SceInt64 g_until;
bool g_begun;
bool timeLeft() {
    const bool yes = !g_begun || sceKernelGetProcessTimeWide() < g_until;
    g_begun = true;
    return yes;
}

const char* g_why;  // the row can't be filled
int g_whyCode;
bool cant(const char* why, int code) {
    g_why = why;
    g_whyCode = code;
    return false;
}
void tellRow(const char* what, int code, const Row& row) {
    logLine("picture page: %s (0x%08X), %d ms after it opened (list %d, item %d, row %d, content %d; item %d high, box %d, cell %d; "
            "%d of %d places dressed; made again %d times)", what, (unsigned)code, (int)((sceKernelGetProcessTimeWide() - g_openedAt) / 1000),
            row.list != NULL, row.item != NULL, row.box != NULL, row.box && part(row.box, kPlaces[0], -1), heightOf(row.item),
            heightOf(row.box), row.cell(), g_dressed, kPeelChoices, g_madeAgain);
}

// The place of a choice.
uint32_t placeFor(int i) { return kPlaces[i - g_first]; }

// The row: false when something of Sony's isn't as expected.
bool fillRow(paf::Plugin* theme, Widget* page) {
    const Row row(page, kRowId, kRowH);
    if (!row.box) return true;  // Settings hasn't made it yet
    if (!g_filled && !part(row.box, kPlaces[0], -1)) {
        g_dressed = g_first;
        g_rowGone = false;  // told of the one before
        timeLeft();  // this tick's one thing, if it's slow
        const int rc = open(theme, kRowTemplate, row.box);
        if (rc < 0) return cant("Sony's row didn't open", rc);
        if (!part(row.box, kPlaces[0], -1)) return cant("Sony's row came without its places", rc);
        row.size(kRowH);
    }
    for (; g_dressed < kPeelChoices; g_dressed++) {
        if (!timeLeft()) return true;
        Widget* place = part(row.box, placeFor(g_dressed), -1);
        if (!place) return cant("Sony's row lacks a place", g_dressed);
        if (!dress(theme, place, g_dressed)) return cant("a place of Sony's row lacks a part", g_dressed);
    }
    if (!g_filled) {
        g_filled = true;
        g_marked = kNotKnown;
        g_named = false;
        for (int i = 0; i < kPeelChoices; i++) g_worn[i] = false, g_wornAt[i] = 0;
        // Sony's page starts on its first one (0x8111701A).
        Widget* first = part(row.box, kPlaces[0], -1);
        first = first ? part(first, kButton, P_BUTTON_TYPE) : NULL;
        if (first) paf_<FocusFn>(P_FOCUS)(first, NULL);
        // A place with nothing in it, as Sony's row has it (0x811184F4).
        for (int i = kPeelChoices - g_first; i < kPeelChoices; i++) {
            Widget* const place = part(row.box, kPlaces[i], -1);
            Widget* const button = place ? part(place, kButton, P_BUTTON_TYPE) : NULL;
            if (!button) return cant("Sony's row lacks a place", i);
            ((HideFn)g_pagePaf[P_HIDE].fn)(button, NULL, 2, 0.0f, NULL);
            setAlpha(place, 0);
        }
        row.show(kRowH);
        return true;  // dressed further from the next tick
    }
    const int mark = markOn(g_setting.chosen(), g_covered);
    const SceInt64 now = sceKernelGetProcessTimeWide();
    for (int i = g_first; i < kPeelChoices; i++) {
        Widget* place = part(row.box, placeFor(i), -1);
        if (!place) return cant("Sony's row lost a place", i);
        if (g_marked != mark)
            if (Widget* check = part(place, kCheck, P_PLANE_TYPE)) setAlpha(check, kPeelOrder[i].wallpaper == mark ? 1 : 0);
        if (g_focusOn == i) {
            if (Widget* button = part(place, kButton, P_BUTTON_TYPE)) paf_<FocusFn>(P_FOCUS)(button, NULL);
            g_focusOn = -1;
        }
        int which;
        const int is = shownIn(i, &which);
        __sync_synchronize();
        if (kPeelOrder[i].wallpaper == WALLPAPER_HOME && !g_named && homeNamed()) {
            if (Widget* name = part(place, kName, -1)) setText(name, nameOfPlace(i));
            g_named = true;
        }
        if (is != PICTURE_MADE && g_worn[i]) {
            empty(theme, place, i);
            g_worn[i] = false;
            g_wornAt[i] = 0;
        }
        if (g_wornAt[i]) {
            const float alpha = pictureAlpha(kPeelOrder[i].wallpaper, now - g_wornAt[i]);
            if (Widget* plane = part(place, kPlane, P_PLANE_TYPE)) setAlpha(plane, alpha);
            if (alpha >= 1) g_wornAt[i] = 0;
        }
        if (is != PICTURE_MADE || g_worn[i]) continue;
        g_worn[i] = true;  // or not to be had: not asked for again
        Widget *plane = part(place, kPlane, P_PLANE_TYPE), *button = part(place, kButton, P_BUTTON_TYPE);
        Surface* const* s = plane && button ? surfaceOf(which) : NULL;
        if (!s) continue;
        paf_<PlaneTextureFn>(P_PLANE_TEXTURE)(plane, s, 0, 1);
        setAlpha(plane, pictureAlpha(kPeelOrder[i].wallpaper, 0));
        g_wornAt[i] = now;
        if (kPeelOrder[i].wallpaper == WALLPAPER_OWN) setFrame(theme, button, kFrame);
    }
    g_marked = mark;
    return true;
}
bool rowWants() {
    if (!g_filled || g_marked != markOn(g_setting.chosen(), g_covered) || g_focusOn >= 0) return true;
    for (int i = g_first; i < kPeelChoices; i++) {
        int which;
        if ((shownIn(i, &which) == PICTURE_MADE) != g_worn[i] || g_wornAt[i]) return true;
        if (kPeelOrder[i].wallpaper == WALLPAPER_HOME && !g_named && homeNamed()) return true;
    }
    return false;
}

int choose(int i) { return g_setting.choose(kPeelOrder[i].wallpaper); }
void chooseNow(int i) {
    const int rc = choose(i);
    if (rc < 0) sonysError(rc);
}
// Select on the second page, or that page given up: Sony's box, and the rest
// once it's on the screen.
void setPressed() {
    if (peelPressed(g_select) == PEEL_WAIT) sonysWait(true);
}
void selectTick() {
    if (peelSelect(g_select) != PEEL_SET) return;
    const int rc = g_tapped >= 0 ? choose(g_tapped) : 0;
    sonysWait(false);
    const int back = ((BackFn)g_goBack)(PICTURE_PAGE_ID, 0);
    if (back < 0) logLine("picture page: didn't go back (0x%08X)", (unsigned)back);
    if (rc < 0) sonysError(rc);
}
void tapped(int i) {
    if (ownPicturePicking()) return;  // the photo list is on its way over this page
    if (peelTap(kPeelOrder[i].wallpaper, g_openPage && g_goBack) != TAP_SECOND) {
        chooseNow(i);
        return;
    }
    // The first page's row, seen just now, says whether a height can be told.
    g_firstHigh = 0;
    if (Widget* page = rootOf(paf_<FindFn>(P_FIND)(kThemePlugin), kPageId)) g_firstHigh = heightOf(Row(page, kRowId, kRowH).item);
    g_tapped = i;
    g_setWorn = false;
    g_setWornAt = 0;
    setPageTapped(g_set, sceKernelGetProcessTimeWide());
    const int rc = ((PageFnCall)g_openPage)(kThemeXml, PICTURE_SET_PAGE_ID, NULL);
    if (rc >= 0) return;
    logLine("picture page: the second page didn't open (0x%08X): %s set at once", (unsigned)rc, kPeelOrder[i].word);
    g_set = SetPage();
    chooseNow(i);
}

// The template of the second page, in its row: false when Sony's parts aren't
// as expected.
bool fillSet(paf::Plugin* theme, Widget* page, const Row& row) {
    if (open(theme, kSetTemplate, row.box) < 0) return false;
    Widget *all = part(row.box, kSetGroup, -1), *button = all ? part(all, kSetButton, P_BUTTON_TYPE) : NULL;
    if (!button) return false;
    listen(button, kSetPress);
    // The one in use already: off, its word as white as before (0x811162C4). (Default is
    // there to be picked while it only stands in for the theme's picture.)
    if (kPeelOrder[g_tapped].wallpaper == g_setting.saved()) {
        float*& colour = *(float**)((uint32_t)button + kOffColour);
        if (!colour) colour = (float*)paf_<NewFn>(P_PAF_NEW)(4 * sizeof(float));  // the button's to delete
        for (int k = 0; colour && k < 4; k++) colour[k] = 1;
        paf_<DisableFn>(P_DISABLE)(button, false);
    }
    if (Widget* title = part(page, kTitle, -1)) setText(title, nameOfPlace(g_tapped));
    g_setWorn = false;
    row.show(kSetH);
    return true;
}

// The second page, larger than the first one's: the one tapped, and the button
// that sets it. Its own tick, whatever becomes of the first page's row under it.
void secondTick(paf::Plugin* theme, Widget* second, SceInt64 now) {
    if (g_setGone) {
        g_setGone = false;
        g_setWorn = false;
        g_setWornAt = 0;
        setPageGone(g_set);
    }
    if (g_set.over) return;
    if (second && g_setWornAt) {
        const float alpha = pictureAlpha(WALLPAPER_DEFAULT, now - g_setWornAt);
        const Row row(second, kSetRowId, kSetH);
        Widget* plane = row.box ? part(row.box, kSetPicture, P_PLANE_TYPE) : NULL;
        if (plane) setAlpha(plane, alpha);
        if (!plane || alpha >= 1) g_setWornAt = 0;
    }
    const bool wear = second && g_tapped >= 0 && !g_setWorn && pictureOf(g_tapped) == PICTURE_MADE;
    if (!wear && !setPageLook(g_set, second)) return;
    const Row row = second ? Row(second, kSetRowId, kSetH) : Row();
    SetPageSeen s;
    s.open = second != NULL;
    s.row = row.box && g_tapped >= 0;  // (not whose it is: nothing to fill it with)
    s.content = s.row && part(row.box, kSetGroup, -1);
    s.measured = g_firstHigh >= (int)kRowH / 2;
    const int cell = row.cell();
    s.tall = heightOf(row.item) >= (int)kSetH / 2 && cell >= (int)kSetH / 2;
    const SceInt64 since = g_set.since;
    const SetPageStep step = setPageStep(g_set, s, now);
    const char* did = step == SET_GIVE_UP ? "given up" : NULL;
    if (step == SET_FILL && !fillSet(theme, second, row)) {
        did = "Sony's parts aren't as expected, given up";
        g_set.over = true;
    }
    if (step == SET_AGAIN) row.show(kSetH);
    if (did)
        logLine("picture page: second page: %s after %d ms (page %d, list %d, item %d, row %d, content %d; item %d high, "
                "box %d, cell %d, before that; the first page's %d; rows made again %d times; picture %d, %d)", did,
                (int)((now - since) / 1000), s.open, row.list != NULL, row.item != NULL, row.box != NULL, s.content,
                heightOf(row.item), heightOf(row.box), cell, g_firstHigh, g_madeAgain,
                g_tapped >= 0 ? pictureOf(g_tapped) : -1, g_setWorn);
    if (g_set.over) return setPressed();
    if (!wear || !s.content) return;
    __sync_synchronize();
    Widget* plane = part(row.box, kSetPicture, P_PLANE_TYPE);
    if (!plane) return;
    g_setWorn = true;
    if (Surface* const* t = surfaceOf(g_tapped)) {
        paf_<PlaneTextureFn>(P_PLANE_TEXTURE)(plane, t, 0, 0);
        setAlpha(plane, pictureAlpha(WALLPAPER_DEFAULT, 0));
        g_setWornAt = now;
    }
    if (Widget* title = part(second, kTitle, -1)) setText(title, nameOfPlace(g_tapped));  // known by now
}

void pageClosed() {
    g_open = false;
    g_set = SetPage();
    g_tapped = -1;
    for (int i = 0; i < kPeelChoices; i++) g_worn[i] = false;
}

// One that is another by now goes, once nothing draws it, and is asked for again.
void leaves(int i, bool worn) {
    if (g_picture[i] != PICTURE_LEAVING || worn) return;
    if (!g_surface[i] || (g_leftAt[i] && g_turn - g_leftAt[i] > 4)) {  // the GPU's last frames with it
        release(i);
        __sync_synchronize();
        g_picture[i] = PICTURE_ASKED;
    } else if (!g_leftAt[i] && onlyOurs(g_surface[i])) {
        g_leftAt[i] = g_turn;
    }
}
// Asks for what isn't there yet, and for what is another by now: the one before
// goes first.
void picturesTick() {
    if (!g_ready) return getMemory();
    if (!g_memory) return;
    if (ownPicturePicking()) {
        g_enough = true;
        return;
    }
    if (!g_working) g_enough = false;
    for (int i = 0; i < kPeelChoices; i++) {
        if (g_picture[i] == PICTURE_NONE && boxShows(kPeelOrder[i].wallpaper, g_setting.chosen())) {
            g_picture[i] = PICTURE_ASKED;
            g_again[i] = false;  // (asked for the first time: it is the new one)
        }
        if (g_again[i] && g_picture[i] != PICTURE_ASKED) {
            g_again[i] = false;
            g_leftAt[i] = 0;
            if (kPeelOrder[i].wallpaper == WALLPAPER_HOME) {
                g_named = false;
                g_leftAt[kPackage] = 0;
                g_picture[kPackage] = PICTURE_LEAVING;
            }
            g_picture[i] = PICTURE_LEAVING;
        }
        leaves(i, g_worn[i]);
        if (kPeelOrder[i].wallpaper == WALLPAPER_HOME) leaves(kPackage, g_worn[i]);
    }
    if (!g_working && (nextPicture() >= 0 || g_homeLook)) startThread();
}

// second: the second page is over this one.
void pageTick(paf::Plugin* theme, Widget* page, bool second) {
    g_ticks++;
    if (g_rowGone) {
        g_rowGone = false;
        g_dressed = g_first;
        g_filled = false;
    }
    // Back from the second page: the focus on the one that was tapped (0x81118B4E).
    if (g_covered && !second) g_focusOn = g_tapped;
    g_covered = second;
    // Under the second page a row that went is left until this one is back.
    const bool look = page && (g_filled || !second);
    const bool ok = !look || !rowWants() || fillRow(theme, page);
    // It must be there by now; without it there is no page.
    if (!ok || (g_ticks == 300 && look && !g_filled)) {
        tellRow(ok ? "its row can't be filled: a list from the next time on" : g_why, ok ? 0 : g_whyCode, Row(page, kRowId, kRowH));
        g_failed = true;
    }
}

void tick(void*) {
    const SceInt64 from = sceKernelGetProcessTimeWide();
    g_until = from + kTickWork;
    g_begun = false;
    paf::Plugin* theme = paf_<FindFn>(P_FIND)(kThemePlugin);
    Widget *page = rootOf(theme, kPageId), *second = rootOf(theme, kSetPageId);
    g_turn++;
    g_away = userPointer(theme) ? 0 : g_away + 1;
    selectTick();
    if (!page && !second && g_open) pageClosed();
    const bool here = page || second || rootOf(theme, kOursId) || (ownPicturePicking() && !g_away);
    g_left = here ? 0 : g_left + 1;
    if (g_away || g_left > kLeft) {
        if (!g_closing) {
            g_closedAt = from;
            g_waitSaid = g_ready = false;
            g_setting.left();
        }
        g_closing = true;
        if (!givenBack(false) || g_away <= 600) return;
        paf_<CallsFn>(P_CALLS_REMOVE)(tick, NULL);
        g_watching = false;
        return;
    }
    if (!here) return;
    g_closing = false;
    if (!g_failed) picturesTick();
    if (!page && !second) return;
    if (!g_open) {
        g_open = true;
        g_ticks = g_madeAgain = 0;
        g_focusOn = -1;
        g_first = g_dressed = peelFirst(g_setting.themeOn());
        g_filled = g_named = g_rowGone = g_covered = false;
        g_marked = kNotKnown;
        for (int i = 0; i < kPeelChoices; i++) g_worn[i] = false;
        g_homeLook = g_ready && !g_first;
        g_openedAt = from;
    }
    if (!g_failed) pageTick(theme, page, second != NULL);
    secondTick(theme, second, from);
}

}  // namespace

bool picturePageReady() {
    if (g_failed) return false;
    if (!g_found) {
        g_found = 1;
        for (int i = 0; i < P_COUNT; i++) {
            PageFn& f = g_pagePaf[i];
            const int rc = taiGetModuleExportFunc("ScePaf", f.lib, f.nid, &f.fn);
            if (rc >= 0 && f.fn) continue;
            logLine("picture page: %s not exported (0x%08X): a list instead", f.name, (unsigned)rc);
            g_found = -1;
        }
        if (taiGetModuleExportFunc("SceSystemSettingsCore", 0x4562B26E, 0x670F0D27, &g_openPage) < 0) g_openPage = 0;
        if (taiGetModuleExportFunc("SceSystemSettingsCore", 0x4562B26E, 0xF101BDF9, &g_goBack) < 0) g_goBack = 0;
        if (!g_openPage || !g_goBack) logLine("picture page: no second page: a tap sets the picture at once");
    }
    return g_found > 0;
}

void picturePageWatch(const PicturePageSetting& setting) {
    g_setting = setting;
    __sync_synchronize();
    if (g_watching || g_found <= 0) return;
    g_watching = true;
    g_away = g_left = 0;
    paf_<CallsFn>(P_CALLS_ADD)(tick, NULL);
}

void picturePageNewPicture() {
    const int photo = placeOf(WALLPAPER_OWN);
    g_again[photo] = true;
    g_focusOn = photo;
}
bool picturePageStill() { return !g_working; }
int picturePageHome() { return g_homePage; }

void picturePageStop() {
    if (!g_watching) return;
    g_watching = false;
    paf_<CallsFn>(P_CALLS_REMOVE)(tick, NULL);
    if (g_open) pageClosed();
    g_enough = true;
    if (g_memory) sceKernelDelayThread(50000);  // the GPU's last frame with them
    for (int i = 0; i < 100 && !givenBack(true); i++) sceKernelDelayThread(10000);
    g_ready = false;
}
