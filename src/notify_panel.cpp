/*
 * Start Screen Plus: the notification panel and the two-panel layout (see
 * notify_panel.h).
 *
 * Sony's start-screen notification list, as SceShell builds it (read from
 * every firmware's SceShell, 26 Dec 2026; 3.65 offsets):
 * - The start screen object (the setup function's first argument): +0x1C the
 *   notification group 0xF8423B8D (frame plane 0x162D2A4E holding the list
 *   view 0xAA713A89), +0x34 the custom theme (null without one), +0x40 the
 *   events shown, a vector {data, count, capacity} of {event, reference}.
 * - UpdateList (0x23F6CA) keeps events updated since the lock began with
 *   new_flag 1, newest first, at most 3: five immediates, the same bytes on
 *   every firmware, raised here to 64 (what Sony's job asks the database for).
 * - The frame sizing callback (0x23FAA2) sizes the frame to every row (cell
 *   width + 4, rows x cell height + 2): sized again here to 3 rows at most;
 *   the list view scrolls the rest and cuts it at its edges (see cutAtEdges).
 *   It is the callback of a layout object that Sony's setup puts in place of
 *   the list's own (list +0x214),
 *   which is what keeps a PAF list's rows right as it scrolls: that part is
 *   done here too (see sizeFrameHook).
 * - The row factory's Create (0x429B20) opens template 0x1124B9A6 for each
 *   row as it comes into view: each new row is adjusted after Sony's.
 * - A row is the home screen panel's own class (mode 0 here, 1 there). What sets
 *   its time, "x Minutes Ago" or a date (0x17D448), does so in mode 1 alone: it is
 *   run as in mode 1 for the rows here (see showTime). So is what gives an icon its
 *   look (0x17C0A4), flat in mode 0 (see iconLookHook).
 * Anything not as expected leaves Sony's list as Sony made it, with a log line.
 */

#include <psp2/appmgr.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/touch.h>
#include <taihen.h>

#include <limits>  // before PAF's headers: their vector uses it without including it
#include <stdint.h>

#include <paf.h>

#include "fill_parts.h"
#include "finger.h"
#include "mode_icons.h"
#include "notify_panel.h"
#include "panel_slots.h"
#include "paf_call.h"
#include "theme_colours.h"
#include "peel.h"
#include "settings.h"

void logLine(const char* fmt, ...);

namespace {

// ── SceShell, per firmware ──────────────────────────────────────────────────
// Each SceShell's NID and its offsets (segment 0, Thumb) of UpdateList, the
// frame sizing callback, the row factory's Create, a row's time, its icon's look and its words laid out,
// each found once in
// that firmware's own SceShell by its whole 3.65 code (calls and MOVW/MOVT
// values masked; tools/check_firmwares.py checks this table on every make).

struct NotifyFw {
    uint32_t nid, updateList, sizeFrame, rowCreate, rowTime, iconLook, laidOut;
};
const NotifyFw kNotifyFw[] = {
    {0x0552F692, 0x23F62E, 0x23FA06, 0x4296D8, 0x17D380, 0x17BFDC, 0x17DC14},  // 3.60
    {0x532155E5, 0x23F62E, 0x23FA06, 0x4296D8, 0x17D380, 0x17BFDC, 0x17DC14},  // 3.61
    {0xBB4B0A3E, 0x23F6CA, 0x23FAA2, 0x429778, 0x17D448, 0x17C0A4, 0x17DCDC},  // 3.63
    {0x5549BF1F, 0x23F6CA, 0x23FAA2, 0x429B20, 0x17D448, 0x17C0A4, 0x17DCDC},  // 3.65
    {0x34B4D82E, 0x23F6CA, 0x23FAA2, 0x429B20, 0x17D448, 0x17C0A4, 0x17DCDC},  // 3.67
    {0x12DAC0F3, 0x23F6CA, 0x23FAA2, 0x429B20, 0x17D448, 0x17C0A4, 0x17DCDC},  // 3.68
    {0x0703C828, 0x23F6CA, 0x23FAA2, 0x429B40, 0x17D448, 0x17C0A4, 0x17DCDC},  // 3.69
    {0x2053B5A5, 0x23F6CA, 0x23FAA2, 0x429B40, 0x17D448, 0x17C0A4, 0x17DCDC},  // 3.70
    {0xF476E785, 0x23F6CA, 0x23FAA2, 0x429B40, 0x17D448, 0x17C0A4, 0x17DCDC},  // 3.71
    {0x939FFBE9, 0x23F6CA, 0x23FAA2, 0x429B40, 0x17D448, 0x17C0A4, 0x17DCDC},  // 3.72
    {0x734D476A, 0x23F6CA, 0x23FAA2, 0x429B40, 0x17D448, 0x17C0A4, 0x17DCDC},  // 3.73
    {0x51CB6207, 0x23F6CA, 0x23FAA2, 0x429B40, 0x17D448, 0x17C0A4, 0x17DCDC},  // 3.74
};

// Bytes changed inside a function of the table above: {the function (its
// column, 0 UpdateList), where in it, how many bytes, Sony's, ours}. Each is
// checked before anything is written.
struct ShellPatch {
    uint32_t fn, at, size;
    uint8_t old[4], now[4];
};
const ShellPatch kCapPatch[] = {
    {0, 0x068, 4, {0xBE, 0xF1, 0x03, 0x0F}, {0xBE, 0xF1, 0x40, 0x0F}},  // cmp.w lr, #3 -> #64 (taking events)
    {0, 0x07A, 4, {0xBE, 0xF1, 0x03, 0x0F}, {0xBE, 0xF1, 0x40, 0x0F}},  // cmp.w lr, #3 -> #64 (the loop's end)
    {0, 0x228, 2, {0x03, 0x28}, {0x40, 0x28}},                          // cmp r0, #3 -> #64 (rows kept)
    {0, 0x23E, 2, {0x02, 0x22}, {0x3F, 0x22}},                          // movs r2, #2 -> #63 (the oldest row)
    {0, 0x26A, 2, {0x03, 0x28}, {0x40, 0x28}},                          // cmp r0, #3 -> #64 (rows to add)
    // b (past the oldest row) -> subs r4, #1: a row taken away moves the ones under it up one, which
    // Sony's count of rows doesn't follow. It then runs on to the oldest row, 63: none is there.
    {0, 0x238, 2, {0x05, 0xE0}, {0x01, 0x3C}},
};
const unsigned kPatches = sizeof(kCapPatch) / sizeof(kCapPatch[0]);
const int kCap = 64;  // what Sony's job asks the database for

// The hooked functions start by saving r4 to r11 and lr (stmdb sp!, {r4-r11, lr}),
// a row's time r4 to r8 and lr.
const uint8_t kPush[4] = {0x2D, 0xE9, 0xF0, 0x4F}, kPushTime[4] = {0x2D, 0xE9, 0xF0, 0x41};
const uint8_t kPushIcon[4] = {0xF0, 0xB5, 0x83, 0xB0};  // an icon's look: push {r4-r7, lr}; sub sp, #12
const uint8_t kPushLaid[4] = {0x70, 0xB5, 0x0D, 0x1C};  // a row's words laid out: push {r4-r6, lr}; adds r5, r1, #0

// ── PAF, looked up at run time ─────────────────────────────────────────────
// NIDs: SHA-1 of the mangled name + "PAF". Those SceShell imports itself are
// its own (the scroll bar's margins, 0x46F36554, has no known name);
// Widget::SetBehind, ListView::OnPartsLayoutUpdated and
// ScrollViewBase::SetDefaultScrollBar and SetHorizontalScrollBar are computed
// from their mangled names (libpaf exports each, checked on every firmware by
// tools/check_firmwares.py).
struct NfFn {
    const char* name;
    uint32_t lib, nid;
    uintptr_t fn;
};
NfFn g_nf[] = {
    {"Plugin::Find", 0x4D9A9DD0, 0x004D98CC, 0},
    {"Plugin::GetInterface", 0x4D9A9DD0, 0x1DF2C6FD, 0},
    {"Plugin::TemplateOpen", 0x4D9A9DD0, 0xAB0DB9B0, 0},
    {"Plugin::GetTexture", 0x4D9A9DD0, 0x38FFFE8E, 0},
    {"Framework::Instance", 0x4D9A9DD0, 0xF72FC59E, 0},
    {"Framework::PlayCommonSE", 0x4D9A9DD0, 0xA818BBB4, 0},
    {"Framework::GetSoundInstance", 0x4D9A9DD0, 0xD6FB2581, 0},
    {"Widget::(play its sound)", 0x073F8C68, 0x2B1A1493, 0},
    {"Widget::FindChild", 0x073F8C68, 0x9D304F4A, 0},
    {"Widget::SetPos", 0x073F8C68, 0xE29AB31F, 0},
    {"Widget::SetSize", 0x073F8C68, 0x046AA07D, 0},
    {"Widget::SetColor", 0x073F8C68, 0x627CDA4E, 0},
    {"Widget::SetScale", 0x073F8C68, 0xEE467CF8, 0},
    {"Widget::SetRot", 0x073F8C68, 0xF50BF15B, 0},
    {"Widget::SetBehind", 0x073F8C68, 0xD0476CB0, 0},
    {"ListView::GetCellNum", 0x073F8C68, 0x57D78B6F, 0},
    {"ListView::GetListItem", 0x073F8C68, 0x52DD2529, 0},
    {"ListView::GetCellSizeDefault", 0x073F8C68, 0xA012BCAE, 0},
    {"ListView::SetCellSizeDefault", 0x073F8C68, 0xA2061BF4, 0},
    {"ListView::OnPartsLayoutUpdated", 0x073F8C68, 0x95BDB620, 0},
    {"ScrollViewBase::(view margin)", 0x073F8C68, 0x4D675B11, 0},
    {"ScrollViewBase::GetViewFocus", 0x073F8C68, 0xDE4C0601, 0},
    {"ScrollViewBase::GetViewFocusTarget", 0x073F8C68, 0xC347E909, 0},
    {"ScrollViewBase::(move the view focus)", 0x073F8C68, 0x851295F3, 0},
    {"ScrollViewBase::SetDefaultScrollBar", 0x073F8C68, 0x7BA99370, 0},
    {"ScrollViewBase::SetHorizontalScrollBar", 0x073F8C68, 0x12672606, 0},
    {"ScrollViewBase::(scroll bar margins)", 0x073F8C68, 0x46F36554, 0},
    {"PlaneObj::SetScaleMode", 0xA070D6A7, 0x14F2FA80, 0},
    {"TextObj::DrawObjType", 0xA070D6A7, 0xF408D743, 0},
    {"TextObj::SetLayoutAttribute (v2)", 0xA070D6A7, 0x9D1F6796, 0},
    {"TextObj::SetLayoutAttribute (bool)", 0xA070D6A7, 0x70FB2F76, 0},
    {"TextObj::GetBounds", 0xA070D6A7, 0xE73E0E33, 0},
    {"TextObj::GetLength", 0xA070D6A7, 0x3B798744, 0},
    {"TextObj::GetLineCount", 0xA070D6A7, 0xA1B995E7, 0},
    {"ListView::InsertCell", 0x073F8C68, 0x82515E71, 0},
    {"ListView::DeleteCell", 0x073F8C68, 0xCBA27AAC, 0},
    {"TextObj::SetStyleAttribute (v4)", 0xA070D6A7, 0xC67B9EFB, 0},
    {"TextObj::SetStyleAttribute (bool)", 0xA070D6A7, 0x2C21F568, 0},
    {"Plugin::PageRoot", 0x4D9A9DD0, 0x16A302B9, 0},
    {"DateTime::ParseSQLiteDateTime", 0x3D643CE8, 0x900114B8, 0},
    {"DateTime::ConvertDateTimeToRtcTick", 0x3D643CE8, 0x08943D3E, 0},
    {"rtc::GetCurrentNetworkTick", 0x3D643CE8, 0x6DB38377, 0},
    {"Framework::GetEnvironmentInstance", 0x4D9A9DD0, 0x2FB738A8, 0},
    {"ListView::BlockSync", 0x073F8C68, 0x434B1CB8, 0},
    {"ListView::UnblockSync", 0x073F8C68, 0x4FBC907B, 0},
    {"::operator new", 0xA7D28DAE, 0xFC5CD359, 0},
    {"Timer::~Timer", 0x3D643CE8, 0x70E604B9, 0},
    {"Timer::InitTimer", 0x3D643CE8, 0x06BD5A37, 0},
    {"ScrollViewBase::BlockUpdateViewPort", 0x073F8C68, 0x4A3F4C93, 0},
    {"ScrollViewBase::UnblockUpdateViewPort", 0x073F8C68, 0x32D35C22, 0},
    {"Widget::SetMetaAlpha", 0x073F8C68, 0x543F0959, 0},
};
enum {
    NF_FIND, NF_INTERFACE, NF_OPEN, NF_TEXTURE, NF_FRAMEWORK, NF_SOUND, NF_SOUND_OUT, NF_WIDGET_SOUND, NF_FIND_CHILD, NF_SET_POS, NF_SET_SIZE,
    NF_SET_COLOR, NF_SET_SCALE, NF_SET_ROT, NF_BEHIND, NF_CELL_NUM, NF_LIST_ITEM,
    NF_CELL_SIZE_GET, NF_CELL_SIZE_DEFAULT, NF_LIST_LAYOUT, NF_VIEW_MARGIN, NF_VIEW_FOCUS, NF_VIEW_TARGET, NF_MOVE_FOCUS, NF_DEFAULT_BARS, NF_HBAR, NF_BAR_MARGIN,
    NF_SCALE_MODE, NF_TOBJ_TYPE, NF_TOBJ_V2, NF_TOBJ_BOOL, NF_TOBJ_BOUNDS, NF_TOBJ_LENGTH, NF_TOBJ_LINES,
    NF_INSERT_CELL, NF_DELETE_CELL, NF_TOBJ_COLOR, NF_TOBJ_FLAG, NF_PAGE_ROOT, NF_PARSE_TIME, NF_TO_TICK, NF_NOW, NF_ENVIRONMENT,
    NF_BLOCK_SYNC, NF_UNBLOCK_SYNC, NF_NEW, NF_TIMER_END, NF_TIMER_INIT, NF_HOLD_BAR, NF_FREE_BAR, NF_ALPHA, NF_COUNT
};

bool findNf() {
    bool all = true;
    for (unsigned i = 0; i < sizeof(g_nf) / sizeof(g_nf[0]); i++) {
        NfFn& f = g_nf[i];
        if (f.fn) continue;
        const int rc = taiGetModuleExportFunc("ScePaf", f.lib, f.nid, &f.fn);
        if (rc < 0 || !f.fn) {
            f.fn = 0;
            all = false;
            logLine("notifications: paf %s not exported (0x%08X)", f.name, (unsigned)rc);
        }
    }
    return all;
}

typedef paf::Plugin* (*PluginFindFn)(const char*);
typedef void* (*InterfaceFn)(const paf::Plugin*, int);
typedef void (*AlphaFn)(paf::ui::Widget*, float, void*, int, int, float, void*, void*) SONY_FLOATS;
typedef int (*TemplateOpenFn)(paf::Plugin*, paf::ui::Widget*, const paf::IDParam&, const void*);
typedef void (*GetTextureFn)(void* ret, paf::Plugin*, const paf::IDParam&);
typedef void* (*FrameworkFn)();
typedef void* (*EnvironmentFn)(void* framework);
typedef int (*SoundFn)(void* framework, int no, float volume, bool evenIfOff) SONY_FLOATS;
typedef const uint8_t* (*SoundOutFn)(void* framework);
typedef int (*WidgetSoundFn)(paf::ui::Widget*, int no);
typedef paf::ui::Widget* (*FindChildFn)(paf::ui::Widget*, const paf::IDParam&, int);
typedef int (*SetV4Fn)(paf::ui::Widget*, const float*, void*, int, int, float, void*, void*) SONY_FLOATS;
typedef int (*SetRotFn)(paf::ui::Widget*, const float*, int, void*, int, int, float, void*, void*) SONY_FLOATS;
typedef int (*BehindFn)(paf::ui::Widget*, paf::ui::Widget*);
typedef const char* (*TypeNameFn)();
typedef uint32_t (*CellNumFn)(paf::ui::Widget*, int);
typedef paf::ui::Widget* (*ListItemFn)(paf::ui::Widget*, int, int);
typedef void (*CellSizeGetFn)(float* ret, paf::ui::Widget*, int);
typedef void (*CellSizeDefaultFn)(paf::ui::Widget*, int, const float*);
typedef void (*ListLayoutFn)(paf::ui::Widget*, bool changed);
typedef void (*ViewFocusFn)(float* ret, paf::ui::Widget*);
typedef void (*ViewMarginFn)(paf::ui::Widget*, const float*);
typedef void (*MoveFocusFn)(paf::ui::Widget*, const float* focus, void* timer, bool, bool);
typedef void (*ScaleModeFn)(paf::graph::PlaneObj*, int, int);
typedef void (*UnlockLaunchFn)(int skipPasscode, const char* titleId, const char* argument);
// A paf::wstring's layout ({data, length, allocator}), built without its
// constructor or destructor (they would import PAF's allocator).
struct WStr {
    wchar_t* ptr;
    size_t count;
    uint32_t alloc;
};
typedef void* (*DrawObjFn)(paf::ui::Widget*, int);
typedef bool (*ObjIsFn)(const void* obj, const char* type);
typedef void (*ObjV4Fn)(void* obj, const float*);
typedef int (*TObjV2Fn)(void* textObj, int attr, const float* v2);
typedef int (*TObjBoolFn)(void* textObj, int attr, bool on);
typedef int (*TObjBoundsFn)(void* textObj, float* v2);
typedef int (*TObjCountFn)(void* textObj, uint32_t*);
typedef int (*TObjFlagFn)(void* textObj, int attr, uint32_t from, uint32_t count, bool on);
typedef paf::ui::Widget* (*PageRootFn)(const paf::Plugin*, const paf::IDParam&);
typedef int (*TObjColorFn)(void* textObj, int attr, uint32_t from, uint32_t count, const float* v4);
typedef void (*CellsFn)(paf::ui::Widget*, int segment, int at, uint32_t count);
typedef void (*ParseTimeFn)(void* dateTime, const char*);
typedef uint64_t (*ToTickFn)(void* dateTime);
typedef int (*NowFn)(uint64_t*);
typedef void (*SyncFn)(paf::ui::Widget*);
typedef void* (*NewFn)(uint32_t size);
typedef void* (*TimerEndFn)(void* timer);
typedef void (*TimerInitFn)(void* timer, float ms, int curve, int repeat, int, const float* param) SONY_FLOATS;

struct HashID {  // laid out like paf::IDParam, without constructing one
    char str[sizeof(paf::IDParam) - sizeof(uint32_t)];
    uint32_t hash;
};

paf::ui::Widget* findChild(paf::ui::Widget* root, uint32_t hash) {
    HashID id;
    sceClibMemset(&id, 0, sizeof(id));
    id.hash = hash;
    return ((FindChildFn)g_nf[NF_FIND_CHILD].fn)(root, *(const paf::IDParam*)&id, 0);
}
void setV4(int fn, int anim, paf::ui::Widget* w, float a, float b, float c, float d, void* timer = NULL) {
    const float v[4] __attribute__((aligned(16))) = {a, b, c, d};
    ((SetV4Fn)g_nf[fn].fn)(w, v, timer, anim, 0, 0.0f, NULL, NULL);
}
// One of PAF's own timers, made as Sony's code makes them (0x16FEFE in 3.65's SceShell): 28
// bytes of PAF's, its vtable, how long and which curve. What it is given to lets it go.
// (Its destructor is what puts the vtable there: a new one has nothing else for it to free.)
void* newTimer(float ms, int curve, const float* param) {
    void* const t = ((NewFn)g_nf[NF_NEW].fn)(28);
    if (!t) return NULL;
    sceClibMemset(t, 0, 28);
    ((TimerEndFn)g_nf[NF_TIMER_END].fn)(t);
    ((TimerInitFn)g_nf[NF_TIMER_INIT].fn)(t, ms, curve, 0, 0, param);
    return t;
}
void setPos(paf::ui::Widget* w, float x, float y) { setV4(NF_SET_POS, 0x10000, w, x, y, 0, 0); }
void setSize(paf::ui::Widget* w, float x, float y) { setV4(NF_SET_SIZE, 0x10004, w, x, y, 0, 0); }
void setScale(paf::ui::Widget* w, float k) { setV4(NF_SET_SCALE, 0x10005, w, k, k, 1, 0); }
void setColor(paf::ui::Widget* w, const float* c) { setV4(NF_SET_COLOR, 0x10001, w, c[0], c[1], c[2], c[3]); }

// Read only: where a widget is, how big.
struct WAccess : paf::ui::Widget {
    const float* pos() const { return (const float*)&m_pos; }
    const float* size() const { return (const float*)&m_size; }
    const float* scale() const { return (const float*)&m_scale; }
};
struct PlaneAccess : paf::ui::Plane {
    paf::graph::PlaneObj* obj() const { return m_planeobj; }
};

// Textures as main.cpp holds them: references kept for good.
struct TexPtr : paf::intrusive_ptr<paf::graph::Surface> {
    void set(paf::graph::Surface* s) { m_ptr = s; }
};
union TexRef {
    TexPtr ptr;
    explicit TexRef(paf::graph::Surface* s) : ptr() { ptr.set(s); }
    ~TexRef() {}
};

// ── Pointers checked before use ─────────────────────────────────────────────
uint32_t g_pafText, g_pafTextSize;
uint32_t g_shellText, g_shellTextSize;

bool looksLikePointer(uint32_t v) { return v >= 0x80000000u && v < 0xA0000000u && !(v & 3); }
bool findPafText() {
    if (g_pafTextSize) return true;
    tai_module_info_t ti;
    sceClibMemset(&ti, 0, sizeof(ti));
    ti.size = sizeof(ti);
    if (taiGetModuleInfo("ScePaf", &ti) < 0) return false;
    SceKernelModuleInfo mi;
    sceClibMemset(&mi, 0, sizeof(mi));
    mi.size = sizeof(mi);
    if (sceKernelGetModuleInfo(ti.modid, &mi) < 0) return false;
    g_pafText = (uint32_t)mi.segments[0].vaddr;
    g_pafTextSize = mi.segments[0].memsz;
    return true;
}
// In ScePaf's code (its vtables and names too). looksLikePointer is for what is
// on the heap: ScePaf's own vtables didn't pass it on the Vita (26 Dec 2026).
bool inPaf(uint32_t v) { return findPafText() && v - g_pafText < g_pafTextSize; }
// A PAF widget: its vtable in ScePaf's code and a sane size.
bool looksLikeWidget(uint32_t p) {
    if (!looksLikePointer(p) || !inPaf(*(const uint32_t*)p)) return false;
    const float* sz = (const float*)(p + 0x48);  // m_size
    return sz[0] >= 0 && sz[0] <= 4096 && sz[1] >= 0 && sz[1] <= 4096;
}
// A Sony string {data, length}: NUL-terminated where it says, in user memory.
const char* lsdbString(uint32_t at, uint32_t maxLen) {
    const uint32_t data = ((const uint32_t*)at)[0], len = ((const uint32_t*)at)[1];
    if (data < 0x80000000u || data >= 0xA0000000u || len > maxLen) return NULL;
    return ((const char*)data)[len] == 0 ? (const char*)data : NULL;
}

// ── State ───────────────────────────────────────────────────────────────────
int g_shellModid = -1;
const NotifyFw* g_fw;
SceUID g_capUid[kPatches];
bool g_capOn;
tai_hook_ref_t g_sizeRef, g_createRef, g_updateRef, g_timeRef, g_iconRef, g_laidRef;
SceUID g_sizeUid = -1, g_createUid = -1, g_updateUid = -1, g_timeUid = -1, g_iconUid = -1, g_laidUid = -1;
bool g_hooked;  // the hooks in and the cap raised

// This start screen's (valid while g_ready).
bool g_ready;
uint32_t g_obj;
paf::ui::Widget *g_frame, *g_list, *g_fill[kFillParts];
float g_cellH = 70, g_cellW;  // a row's pitch (kRowPitch) and width
int g_layout;  // the clock: 0 bottom left, 1 top left, 2 bottom right
uint32_t g_listFlags;  // the list's event bits as Sony left them
bool g_fillOn;     // the glass inside Sony's frame, under the rows, which have no background then
int g_rows, g_framedRows = -1, g_loggedN = -1;
float g_baseFocus;  // the list's view focus (y) with the list at its top: half the list down

// The theme's notification colours (red, green, blue, alpha, 0 to 1), read
// at each start screen: Sony's rows take them, and so does the music panel.
bool g_themed;
float g_tBorder[4], g_tBg[4], g_tFont[4];
uint8_t g_tGlow[4];

// Rows are walked again a few ticks after Sony makes one (the words come
// later): ticks since the last row was made, -1 when done.
int g_walkTick = -1;
SceInt64 g_wordsAt;  // when the words were last moved

paf::Plugin* g_impose;
paf::graph::Surface* g_fillTex;

const uint32_t kFrameId = 0x162D2A4E;    // power_manage_plugin: the notifications' frame plane
const uint32_t kListId = 0xAA713A89;     // its list view
const uint32_t kRowBgId = 0xD5558737;    // a row's background plane
const uint32_t kRowItemId = 0x63678FEE;  // a row's list item
const uint32_t kRowLineId = 0xA9FCABDC;  // the line under a row
const uint32_t kRowDrawerId = 0x0CB08F6A;  // a row's CompositeDrawer: its icon, words and "new" mark
const uint32_t kRowIconId = 0xB3760529;    // its AppIconSimple
const uint32_t kNfPlate = 0x1FF37238;    // impose_plugin: a quick menu row and its divider plane
const uint32_t kNfFillTex = 0x3982F37E;  // power_manage_plugin: the filled box

void releaseCap() {
    if (!g_capOn) return;
    for (unsigned i = 0; i < kPatches; i++)
        if (g_capUid[i] >= 0) taiInjectRelease(g_capUid[i]);
    g_capOn = false;
}

void cutAtEdges(bool on);

// Something wasn't as expected: Sony's list as Sony made it, from now on.
void giveBack(const char* why) {
    logLine("notifications: %s: Sony's own list from now on", why);
    releaseCap();
    if (g_ready && g_list) {
        *(uint32_t*)((uint32_t)g_list + 8) = g_listFlags;
        cutAtEdges(false);
    }
    g_ready = false;
    g_hooked = false;
}

// ── The frame, its dark glass and the layout ────────────────────────────────
// Screen pixels (status bar included, 960 x 544). The start screen's four
// slots (notify_panel.h): each panel's glass is 386 x 212. The notifications'
// glass is Sony's frame itself, and as in Sony's own start-screen list each
// notification is a panel of its own:
// all the same height, from the frame's 2 px border to Sony's 2 px line under
// it, which is the border two of them share and meets the frame on both sides. There is
// no background under that line, as there is none under the frame: both are the outline's.
// Each is 68 high (a pitch of 70), no line after the last: the glass is 72 for
// 1, 142 for 2, 212 for 3 and more, from the 4th scrolling by whole rows;
// top-anchored in its slot, nothing with no rows. The icon and the words stay
// in the 370 wide content (7 empty pixels inside the glass), 64 high and in
// the middle of their own panel.
const float kSlideUs = 300000;  // a panel's slide to another slot
const float kBorder = 2;                              // the frame's own
const float kListMaxH = kSlotGlassH - 2 * kBorder;    // 208
const float kCellW = kSlotGlassW - 2 * kBorder;       // 382
const float kContentW = kSlotGlassW - 2 * kContentInset, kContentH = 64;  // 370: a row's, in its middle
const float kRowPitch = 70, kRowBgH = 68, kRowLineH = 2, kContentDown = (kRowBgH - kContentH) / 2;
// A row's content as the home screen's panel lays it out (its row class in
// mode 1: a 766 x 90 row, the icon 64 x 64 12 from the left, the words' box
// 85 from the left and 91 from the right, read from SceShell 0x17C9AA and
// 0x17CF64 on 3.65), scaled evenly to our content's height (64 / 90): Sony's
// start-screen rows are the same class in mode 0, laid out for 694 x 76.
// In unscaled units our row is 370 / k wide; positions from its top middle.
const float kRowScale = kContentH / 90;
const float kRowHalfW = kContentW / 2 / kRowScale;  // 260.2
const float kIconSize = 64, kIconX = -kRowHalfW + 12 + 32, kIconY = -45;   // its middle (dead centre in 90)
const float kWordsLeft = -kRowHalfW + 85, kWordsRight = kRowHalfW - 91;
// The row's middle is -45; the words' capitals sat 1 pixel above it there
// (measured on the Vita, 26 Dec 2026, 21:54), so 1 pixel lower.
const float kWordsY = -45 - 1 / kRowScale;

// The time, at the bottom right as there: a box 210 wide, right aligned, 24 from the
// right, its middle 80 down (0x17D5D4 and 0x17D5EE). There it stands as the home panel's
// own at 64 / 90: the "M"s' middles 52.26 and 52.17 px down the row (the Vita's
// screenshots of 27 Dec 2026, 00:43 and 00:47).
const float kTimeW = 210, kTimeX = kRowHalfW - 24 - kTimeW / 2, kTimeY = -80;

float g_frameLeft, g_frameTop, g_frameW, g_frameH, g_listH;
// A panel's glass, on its way from one slot to another or in one.
struct Mover {
    float from[2], to[2], now[2];
    bool placed;
    SceInt64 at;  // it slides since then (0: it doesn't)
};
Mover g_musicMove, g_notifyMove;
paf::ui::Widget* g_group;     // Sony's notification group
paf::ui::Widget *g_offGroup, *g_offFrame;  // it and what is in it, hidden (off in Settings)

// Sizes and places are set only when they differ: Sony's layouter, wrapped
// by sizeFrameHook, runs on the list's layout passes (cells made as they
// scroll into view among them), and setting a widget again each pass could
// disturb a scroll in progress.
bool near(float a, float b) { return a - b < 0.01f && b - a < 0.01f; }
void setSizeIf(paf::ui::Widget* w, float x, float y) {
    const float* v = static_cast<const WAccess*>(w)->size();
    if (!near(v[0], x) || !near(v[1], y)) setSize(w, x, y);
}
void setPosIf(paf::ui::Widget* w, float x, float y) {
    const float* v = static_cast<const WAccess*>(w)->pos();
    if (!near(v[0], x) || !near(v[1], y)) setPos(w, x, y);
}
void setScaleIf(paf::ui::Widget* w, float k) {
    const float* v = static_cast<const WAccess*>(w)->scale();
    if (!near(v[0], k) || !near(v[1], k)) setScale(w, k);
}
// Shown at this size, or hidden: not drawn at no size either (main.cpp's scaleOrHide).
void scaleOrHideIf(paf::ui::Widget* w, float k) {
    setScaleIf(w, k);
    const float alpha = k > 0 ? 1 : 0;
    if (!near(w->GetMetaAlpha(), alpha)) ((AlphaFn)g_nf[NF_ALPHA].fn)(w, alpha, NULL, 0x10003 /* ANIM_META_ALPHA */, 0, 0.0f, NULL, NULL);
}

float rowsScrolled();
// The rows' lines as they are now, from the list's top, then the background round them
// (fill_parts.h): g_fill[0] is the first part, [1] the last, [2] one between.
void dressFill() {
    if (!g_fillOn) return;
    const float frameH = static_cast<const WAccess*>(g_frame)->size()[1];  // as it is now: it may be growing
    const float w = g_rows ? g_frameW - 2 * kBorder : 0, h = g_rows ? frameH - 2 * kBorder : 0;
    float lines[8];
    int count = 0;
    const float scrolled = g_rows > 1 ? rowsScrolled() : 0;
    for (int i = 0; i + 1 < g_rows && i < 64 && count < 8; i++) {
        const uint32_t row = (uint32_t)((ListItemFn)g_nf[NF_LIST_ITEM].fn)(g_list, 0, i);
        if (!looksLikeWidget(row)) continue;  // not made (out of view)
        // (A row's own place is its middle, from the first one's top.)
        const float line = -((const WAccess*)row)->pos()[1] - kRowPitch / 2 - scrolled + kRowBgH;
        if (line > 0 && line < h) lines[count++] = line;
    }
    FillPart parts[kFillParts];
    const int n = fillParts(lines, count, h, parts);
    for (int i = 0; i < kFillParts; i++) {
        const int p = i == 0 ? 0 : i == 1 ? n - 1 : n == kFillParts ? 1 : -1;
        const float high = p < 0 ? 0 : parts[p].high;
        setSizeIf(g_fill[i], high > 0 ? w : 0, high);
        // From the frame's origin, its top centre, y up. (Placed round the origin itself, it
        // sat half a panel too high: seen on the Vita, 26 Dec 2026, 19:31.)
        if (p >= 0) setPosIf(g_fill[i], 0, -kBorder - parts[p].top - high / 2);
    }
}

// To a slot: on its way there (ease-out, 0.3 s) when smooth, else at once. True when it moved.
bool moveTo(Mover& m, Slot s, bool smooth, SceInt64 now) {
    const float to[2] = {kSlotGlassX[s.col], kSlotGlassY[s.row]};
    if (!m.placed || to[0] != m.to[0] || to[1] != m.to[1]) {
        sceClibMemcpy(m.from, m.now, sizeof(m.from));
        sceClibMemcpy(m.to, to, sizeof(m.to));
        m.at = m.placed && smooth ? now : 0;
    }
    float t = m.at ? (float)(now - m.at) / kSlideUs : 1;
    if (t >= 1) {
        t = 1;
        m.at = 0;
    }
    const float e = 1 - (1 - t) * (1 - t) * (1 - t);
    const bool moved = !m.placed || m.at || m.now[0] != to[0] || m.now[1] != to[1];
    for (int i = 0; i < 2; i++) m.now[i] = t == 1 ? to[i] : m.from[i] + (to[i] - m.from[i]) * e;
    m.placed = true;
    return moved;
}

// Sony's frame where the layout puts it (its origin is its top centre), and
// its list inside its border (the list's own origin is its top).
void placeFrame() {
    if (!g_frame) return;
    const float all = g_rows * kRowPitch - kRowLineH;  // no line after the last row
    g_listH = !g_rows ? 0 : all < kListMaxH ? all : kListMaxH;
    g_frameW = kSlotGlassW;
    g_frameH = g_rows ? g_listH + 2 * kBorder : 0;
    if (!g_notifyMove.placed)
        moveTo(g_notifyMove, panelSlots(g_layout, true, false, settingsMusicFirst()).notifications, false, 0);
    g_frameLeft = g_notifyMove.now[0];
    g_frameTop = g_notifyMove.now[1];
    setPosIf(g_frame, g_frameLeft + g_frameW / 2 - 480, 272 - g_frameTop);
    setPosIf(g_list, 0, -kBorder);
}

// At rest the first row's top is the list's top, to the pixel. PAF puts a list
// there by itself, at once, as long as its rows fit (ListView::SyncViewSize),
// but ours didn't fit: every cell is 70 (68 and the line), so the rows were
// 2 px longer than the list. (Giving the last cell 68 did nothing: PAF's
// SetCellSize only works in the layout with a size for each cell, which this
// list isn't in.) So the rows' end is set 2 px higher, with PAF's own view
// margin: as long as the list while they fit, whole rows more once they don't.
void trimRows() {
    const float m[4] __attribute__((aligned(16))) = {0, 0, 0, -kRowLineH};  // left, top, right, bottom
    ((ViewMarginFn)g_nf[NF_VIEW_MARGIN].fn)(g_list, m);
}

// ── A notification coming in ────────────────────────────────────────────────
// What the home screen's panel does (3.65's SceShell 0x173278, 0x16FBE8, the same on every
// firmware): the new row goes in at the top and PAF's list keeps its place, the rows on
// screen staying where they are with the new one above them (libpaf 0xF666C and 0xF5E68);
// the list takes its new height at once and the frame grows to it over 0.4 s, a little too
// far and back (PAF's curve 76); and PAF then slides the list down to its top, if all of it
// fits (0x11F14E: 0.2 s x the fourth root of the way, curve 23). With more rows than fit it
// stays there, the new one out of sight. Here it slides to the top then too, in PAF's own way: for the home panel's way, g_toTop is
// never set (updateListHook).
bool g_touching, g_tracking;  // a finger is on the screen; it landed on the list
bool g_toTop;    // a new one is above: to it, once no finger holds the list and it lies still
bool g_handOn;   // a finger had the list, and it hasn't come to rest since
bool g_listMoving;  // since the picture before
SceInt64 g_growFrom;  // the frame is growing since then (0: it isn't), to this
float g_growTo;
const float kGrowMs = 400, kGrowBounce = 0.1f, kSlideMs = 200;
const int kGrowCurve = 76, kSlideCurve = 23;

bool rowsFit() { return g_rows * kRowPitch - kRowLineH <= kListMaxH; }
float viewY(int fn) {
    float v[2] __attribute__((aligned(8))) = {0, 0};
    ((ViewFocusFn)g_nf[fn].fn)(v, g_list);
    return v[1];
}
// How far down the list is scrolled, in pixels: its view focus against the
// focus it has at the top.
float rowsScrolled() { return g_baseFocus - viewY(NF_VIEW_FOCUS); }
// To there: at once, or as the timer goes. (Its last argument ends what a finger began.)
void scrollTo(float px, void* timer) {
    const float to[2] __attribute__((aligned(8))) = {0, g_baseFocus - px};
    ((MoveFocusFn)g_nf[NF_MOVE_FOCUS].fn)(g_list, to, timer, true, true);
}
// Nobody sees it move as the screen peels or while it is off.
bool atOnce() { return peelMoving() || lockScreenOff(); }

bool growing() { return g_growFrom && sceKernelGetProcessTimeWide() - g_growFrom < (SceInt64)(kGrowMs + 50) * 1000; }
void sizeFrame() {
    const float* now = static_cast<const WAccess*>(g_frame)->size();
    if (growing() && near(g_growTo, g_frameH) && !atOnce()) return;
    const bool was = g_growFrom != 0;
    g_growFrom = 0;
    if (g_rows && now[1] > 1 && near(now[0], g_frameW) && !near(now[1], g_frameH) && !atOnce()) {
        if (void* t = newTimer(kGrowMs, kGrowCurve, &kGrowBounce)) {
            setV4(NF_SET_SIZE, 0x10004, g_frame, g_frameW, g_frameH, 0, 0, t);
            g_growFrom = sceKernelGetProcessTimeWide();
            g_growTo = g_frameH;
            return;
        }
    }
    if (was) setSize(g_frame, g_frameW, g_frameH);  // (it ends one that isn't over)
    else setSizeIf(g_frame, g_frameW, g_frameH);
}

float rootOf(float x) {
    __asm__("vsqrt.f32 %0, %0" : "+t"(x));
    return x;
}
// Down to its top from there, as long as PAF takes for that way. The widget that carries the
// rows is put there by itself, before the list hears of it: told to go anywhere but its top,
// a list whose rows all fit goes to the top at once (SyncViewSize, libpaf 0xF62D6). On its
// way there it is left alone.
void slideFrom(float px) {
    paf::ui::Widget* const rows = (paf::ui::Widget*)((const uint32_t*)g_list)[0x290 / 4];
    void* const t = atOnce() || near(px, 0) || !looksLikeWidget((uint32_t)rows)
                        ? NULL
                        : newTimer(kSlideMs * rootOf(rootOf(px < 0 ? -px : px)), kSlideCurve, NULL);
    if (t) setPosIf(rows, 0, px - g_baseFocus);
    scrollTo(0, t);
}
// Every tick, after the finger is read.
void slideToTop() {
    if (g_tracking) g_handOn = true;
    if (g_tracking || (g_handOn && g_listMoving)) return;
    g_handOn = false;
    if (!g_rows || (!g_toTop && !rowsFit())) return;
    g_toTop = false;
    if (!near(viewY(NF_VIEW_TARGET), g_baseFocus)) slideFrom(rowsScrolled());  // else there, or on the way
}

// The scroll bar is there only when there is more than fits. PAF shows it whenever what it
// last worked out is longer than the list (libpaf 0x11748E), and rows sliding down to the
// top count for longer: the way still to go is added. So while rows that all fit slide, and
// from before one comes in, PAF leaves its bar as it is (its own count for that, +0x39C);
// letting go, it works the bar out again (0x118348).
bool g_barHeld;
void holdBar(bool on) {
    if (on != g_barHeld) ((SyncFn)g_nf[on ? NF_HOLD_BAR : NF_FREE_BAR].fn)(g_list);
    g_barHeld = on;
}
uint32_t scrollBar() {  // 0 without one
    const uint32_t l = (uint32_t)g_list, bar = *(const uint32_t*)(l + 0x298);
    return looksLikeWidget(bar) ? bar : 0;
}
bool barShown() {
    const uint32_t bar = scrollBar();
    return bar && (*(const uint8_t*)(bar + 0x196) & 0x80);
}
// Every tick, after slideToTop.
void keepBar() {
    holdBar(rowsFit() && viewY(NF_VIEW_FOCUS) != viewY(NF_VIEW_TARGET));
    if (g_barHeld || !rowsFit() || !barShown()) return;
    // As on the Vita once, three rows at rest (27 Dec 2026, 11:20): worked out again (which
    // also puts it at the top exactly).
    holdBar(true);
    holdBar(false);
}

// A row leaving the panel is cut at the list's edge, to the pixel, by PAF itself.
// How PAF cuts a list is in the low 4 bits of its word at +0x190
// (read where it draws one, 0xE47C0 and 0xE4B2A in libpaf, the same on every
// firmware):
// - 0, as every list starts: the GPU's region clip alone, which goes by tiles of
//   32 x 32, so rows went on up to 31 px past the list (seen on the Vita,
//   26 Dec 2026, 19:46);
// - 1: the clip of the picture the GPU draws into too, which goes by pixels
//   (2 and 3 are the region clip again, rounded the other ways).
// Sony's own code sets 1 the same way, by hand, for panels that change size (their
// opening and closing: 0x346AF2, 0x347B04, 0x3538B4 and 0x354192 in 3.65's SceShell)
// and 0 again after. PAF works out the list's place as it draws the rows, so both
// are always the same picture's.
// Each time PAF changes that clip it ends the GPU's pass and starts another (once
// before the rows, once after), and each of its passes goes over the whole 960 x 544
// picture. So 1 is on only in the pictures where a row really is over an edge. In
// the others every row is in its place, and the ones outside the list are hidden
// (their parts scaled to nothing: the tiles would show the next one).
// Decided by placeRows in the list's layout pass, once in every picture: after
// everything that moves the list, before anything is drawn (libpaf's order: this
// plugin's tick, the touches, the lists' moves and layouts, the drawing).
const int kRowsShown = 3;
float g_placedAt;   // how far it was scrolled in it
int g_placed;       // what the rows were last set for: how many, and the first one shown
bool g_rowsNew;     // rows were made or laid out since
void cutAtEdges(bool on) {
    const uint32_t l = (uint32_t)g_list;
    uint32_t& how = *(uint32_t*)(l + 0x190);
    if ((how & 0xF) != (on ? 1u : 0u)) how = (how & ~0xFu) | (on ? 1u : 0u);
}

// The row at the list's top when every row made is in its place, or -1. Each row's
// own place counts too: PAF moves rows by themselves for a moment after one goes,
// and past either end by less than the focus says.
bool within(float a, float b) { return a - b < 0.05f && b - a < 0.05f; }
int firstInPlace(float scrolled) {
    const int first = (int)(scrolled / kRowPitch + 0.5f);
    if (!within(scrolled, first * kRowPitch) || (first && first + kRowsShown > g_rows)) return -1;
    for (int i = 0; i < g_rows && i < 64; i++) {
        const uint32_t row = (uint32_t)((ListItemFn)g_nf[NF_LIST_ITEM].fn)(g_list, 0, i);
        if (looksLikeWidget(row) && !within(((const WAccess*)row)->pos()[1], -(i + 0.5f) * kRowPitch)) return -1;
    }
    return first;
}

// The frame's corners are round (14 px, 12 inside its border): a line on its way
// past one as the list moves ends at the curve, not on the wallpaper outside it.
void lineInCorners(paf::ui::Widget* line, float fromTop) {
    const float fromEnd = g_frameH - fromTop - kRowLineH, d = fromTop < fromEnd ? fromTop : fromEnd;
    const float up = 14 - d, in = up <= 0 ? 144 : 144 - up * up;
    setSizeIf(line, kSlotGlassW - 2 * (14 - (in > 0 ? __builtin_sqrtf(in) : 0)), kRowLineH);
}

void linesInCorners(float scrolled) {
    for (int i = 0; i < g_rows && i < 64; i++) {
        paf::ui::Widget* row = ((ListItemFn)g_nf[NF_LIST_ITEM].fn)(g_list, 0, i);
        if (!looksLikeWidget((uint32_t)row)) continue;  // not made (out of view)
        paf::ui::Widget* line = findChild(row, kRowLineId);
        // (A row's own place is its middle, from the first one's top.)
        const float top = -((const WAccess*)row)->pos()[1] - kRowPitch / 2 - scrolled;
        if (line) lineInCorners(line, kBorder + top + kRowBgH);
    }
}

// Ticks left in which the log's lines wait (logHold): rows just came or went, or the
// list moved or was touched, within the last second.
const int kBusyTicks = 60;
int g_busyTicks;

bool rowBgSpare();
void placeRows() {
    const float scrolled = g_rows ? rowsScrolled() : 0;
    g_listMoving = !near(scrolled, g_placedAt);
    if (g_listMoving || g_rowsNew || g_busyTicks > 0) {
        linesInCorners(scrolled);
        dressFill();
    }
    g_placedAt = scrolled;
    const int first = firstInPlace(scrolled);
    cutAtEdges(first < 0);
    const int key = g_rows * 256 + first + 1;
    if (key == g_placed && !g_rowsNew) return;
    g_placed = key;
    g_rowsNew = false;
    for (int i = 0; i < g_rows && i < 64; i++) {
        paf::ui::Widget* row = ((ListItemFn)g_nf[NF_LIST_ITEM].fn)(g_list, 0, i);
        if (!looksLikeWidget((uint32_t)row)) continue;  // not made (out of view)
        const bool in = first < 0 || (i >= first && i < first + kRowsShown);
        paf::ui::Widget* drawer = findChild(row, kRowDrawerId);
        if (drawer) scaleOrHideIf(drawer, in ? kRowScale : 0);
        paf::ui::Widget* bg = rowBgSpare() ? NULL : findChild(row, kRowBgId);
        if (bg) scaleOrHideIf(bg, in ? 1 : 0);
        // The line under it: none after the last row, nor after the last one shown.
        paf::ui::Widget* line = findChild(row, kRowLineId);
        if (line) scaleOrHideIf(line, in && i + 1 < g_rows && (first < 0 || i + 1 < first + kRowsShown) ? 1 : 0);
    }
}


int g_restRows;  // the rows there were when the list was last sized
// After Sony's sizing: our frame and list for the rows there are.
void sizeOurs() {
    const uint32_t n = ((CellNumFn)g_nf[NF_CELL_NUM].fn)(g_list, 0);
    g_rows = (int)n;
    // The first ones are simply there; else the rows on screen stay where they are as the
    // list changes its height (PAF keeps its middle's place).
    const float was = g_restRows ? rowsScrolled() : 0, base = g_baseFocus;
    const bool first = n && !g_restRows;
    if ((int)n != g_restRows) {
        g_busyTicks = kBusyTicks;
        logHold(LOG_LIST, true);  // (PAF's layout pass comes here too)
    }
    g_restRows = (int)n;
    placeFrame();
    g_baseFocus = -(n ? g_listH : kRowBgH) / 2;
    sizeFrame();  // nothing with no rows (Sony's layouter sizes it to every row)
    // With no rows, one row high: left at the 228 px of Sony's file, PAF put
    // the first row at the top of that, and the list had to come back from it.
    setSizeIf(g_list, g_cellW, n ? g_listH : kRowBgH);
    if (!n && !near(base, g_baseFocus)) scrollTo(0, NULL);  // (none left: at its top, for the bar)
    if (n && (first || !near(base, g_baseFocus)) && !near(rowsScrolled(), was)) {
        if (rowsFit()) slideFrom(was);
        else scrollTo(was, NULL);
    }
    dressFill();
    if ((n || g_loggedN > 0) && ((int)g_listH != g_framedRows || (int)n != g_loggedN))
        logLine("notifications: %u, frame %dx%d, list %dx%d", (unsigned)n, (int)g_frameW, (int)g_frameH, (int)g_cellW,
                (int)g_listH);
    g_framedRows = (int)g_listH;
    g_loggedN = (int)n;
}

// The rows' size when it changes (kRowPitch high): the default for new rows,
// and every row made.
void setCellWidth(float w) {
    if (w == g_cellW) return;
    g_cellW = w;
    g_cellH = kRowPitch;
    const float cs[4] __attribute__((aligned(16))) = {w, g_cellH, 0, 0};
    ((CellSizeDefaultFn)g_nf[NF_CELL_SIZE_DEFAULT].fn)(g_list, 0, cs);
    const uint32_t n = ((CellNumFn)g_nf[NF_CELL_NUM].fn)(g_list, 0);
    sizeOurs();
    if (n) g_walkTick = 0;  // the rows made already, to the new width
}

SceInt64 g_screenAt;  // when this start screen was set up

// Both panels to their slots (panel_slots.h). One slides over when the other
// comes or goes while it shows; as the start screen begins, while the screen
// is off and while it peels, it is simply there.
void layout(bool notifs, bool music) {
    const Slots slots = panelSlots(g_layout, notifs, music, settingsMusicFirst());
    setCellWidth(kCellW);
    const SceInt64 now = sceKernelGetProcessTimeWide();
    const bool smooth = now - g_screenAt > 1000000 && !atOnce();
    if (moveTo(g_notifyMove, slots.notifications, smooth && notifs, now)) placeFrame();
    if (moveTo(g_musicMove, slots.music, smooth && music, now))
        placeMusicPanel(g_musicMove.now[0] + kContentInset, g_musicMove.now[1] + kContentInset);
}

// ── Scrolling ───────────────────────────────────────────────────────────────
// Sony's own list scrolling, as the home screen's panel's: PAF's layout pass
// for the rows (sizeFrameHook), the list's touch turned back on (Sony switches
// off its point events, 0x40, at setup), and
// the scroll bar the start screen takes away (0x23C432 on 3.65) given back as
// the home panel keeps it: PAF's default bars, the horizontal one taken off
// again, and the home panel's {8, 8, 9, 0} (0x1717DA), nearer the side. Here only taps are read.
bool g_moved;
int g_startX, g_startY;
SceInt64 g_landedAt;  // when
SceInt64 g_tapBlockUntil;
// The app a tap opens once the start screen has unlocked (see tapRow).
char g_tapTitle[32], g_tapArg[2048];
uint32_t g_tapAction, g_tapMode;  // the notification's action type and exec_mode
uint32_t g_tapId[2];              // its row in the table
bool g_tapPending;
UnlockLaunchFn g_tapUnlock;  // the unlock of a tap whose press sound is still to play, NULL when none is
int g_tapRow;

void giveScrollBar() {
    if (!g_nf[NF_DEFAULT_BARS].fn || !g_nf[NF_HBAR].fn || !g_nf[NF_BAR_MARGIN].fn) {
        logLine("scroll: no scroll bar (PAF's functions not found)");
        return;
    }
    typedef void (*BarsFn)(paf::ui::Widget*);
    typedef void (*BarFn)(paf::ui::Widget*, void*);
    typedef void (*MarginFn)(paf::ui::Widget*, const float*);
    ((BarsFn)g_nf[NF_DEFAULT_BARS].fn)(g_list);
    ((BarFn)g_nf[NF_HBAR].fn)(g_list, NULL);
    // In a theme's words' colour, as the music panel's bar: PAF gives it to its slider as well
    // (0x123086 in libpaf), and shows and hides the bar by its alpha alone (0x11748E).
    const uint32_t bar = scrollBar();
    if (g_themed && bar) setColor((paf::ui::Widget*)bar, g_tFont);
    // The view margin (trimRows) counts in the bar's own too: 2 px given back at its end.
    // From the content's side 6, the home panel's 9 at the rows' 64 / 90 (at 9 it stood 1 px from
    // the times), and 8 from its ends: the list is 6 past the content all round.
    const float m[4] __attribute__((aligned(16))) = {14, 14 + kRowLineH, 12, 0};
    ((MarginFn)g_nf[NF_BAR_MARGIN].fn)(g_list, m);
}

void tapRow();
void warmOutput();
int rowUnder(int y);
uint32_t rowAt(uint32_t i);
void lightRow(uint32_t row, bool tapped);
void pressRow(int y);
int pressedRow();

FingerWatch g_finger;
// How far a finger goes before it is no tap any more: 2.3 mm in PAF (0x147BEC in libpaf). A
// list with more than fits takes it sooner when it goes up or down, 1.27 mm (0x11B552).
const int kTapSlip = 20, kListTakes = 11;

void driveList() {
    SceTouchData t;
    sceClibMemset(&t, 0, sizeof(t));
    const int fingers = sceTouchPeek(SCE_TOUCH_PORT_FRONT, &t, 1) >= 0 ? (int)t.reportNum : 0;
    const Finger f = g_finger.look(t.report, fingers, g_tracking);
    bool tapped = false;
    if (g_tracking && !g_moved && sonyScreenOver(g_list)) g_moved = true;  // one came up under the finger: it has it
    // The list takes a drag only when there are more rows than fit, so with
    // everything showing it stays still; its bar, too, is
    // shown by PAF only then. Changed only between touches.
    if (!f.down) {
        const uint32_t events = rowsFit() ? g_listFlags & ~0x40u : g_listFlags | 0x40;
        uint32_t& now = *(uint32_t*)((uint32_t)g_list + 8);
        if ((now ^ events) & 0x40) now = (now & ~0x40u) | (events & 0x40);
        tapped = g_tracking && !g_moved;
        if (tapped) tapRow();
        g_tracking = g_touching = false;
    } else if (f.landed) {  // only a finger landing on the list is ours
        // (One that lifted as this one came down, between two looks: its tap first.)
        tapped = g_tracking && !g_moved;
        if (tapped) tapRow();
        g_touching = true;
        g_tracking = g_rows > 0 && f.x >= g_frameLeft && f.x < g_frameLeft + g_frameW && f.y >= g_frameTop &&
                     f.y < g_frameTop + g_frameH && !sonyScreenOver(g_list);
        if (g_tracking) warmOutput();
        g_moved = g_tracking && g_listMoving;  // it only stops a list on the move, as PAF's do (0x11A8E2)
        g_landedAt = sceKernelGetProcessTimeWide();
        g_startX = f.x;
        g_startY = f.y;
        pressRow(g_tracking && !g_moved ? f.y : -1);
    } else if (g_tracking) {
        const int dx = f.x - g_startX, dy = f.y - g_startY;
        // Held half a second it is no tap any more, as on the home panel's rows (0x174FFC).
        if (dx * dx + dy * dy > kTapSlip * kTapSlip || (!rowsFit() && dy * dy > kListTakes * kListTakes) ||
            sceKernelGetProcessTimeWide() - g_landedAt > 500000)
            g_moved = true;
    }
    const int under = f.down && g_tracking && !g_moved ? pressedRow() : -1;
    lightRow(under < 0 ? 0 : rowAt((uint32_t)under), tapped);
}

// ── Which event each row shows ──────────────────────────────────────────────
// The one source is Sony's own list (g_obj +0x40), filled from the table the home
// screen's panel reads, each time that table changes. Kept here is only what each
// row was made with, to see when it is no longer that list's.
void* drawObj(paf::ui::Widget* drawer, int index);
void setObjPos(void* obj, float x, float y);
uint32_t callNext(tai_hook_ref_t ref, uint32_t a, uint32_t b, uint32_t c, uint32_t d);

// What an event holds, a number for each part: its 17 strings (their places as in
// SceShell's own copy, 0x23D71C), then all its other words but its row in the table, its
// count of changes (0xF8) and whether it is new (0x2C), which no row shows.
const uint8_t kEventStrings[] = {0x00, 0x0C, 0x30, 0x44, 0x50, 0x5C, 0x68, 0x74, 0x80, 0x8C, 0x98, 0xA4, 0xB0, 0xBC, 0xCC, 0xD8, 0xE4};
const uint8_t kEventWords[] = {0x20, 0x24, 0x28, 0x3C, 0x40, 0xC8, 0xF0, 0xF4, 0xFC};
const int kStrings = sizeof(kEventStrings), kSays = kStrings + sizeof(kEventWords);
void saysOf(uint32_t ev, uint16_t* says) {
    for (int i = 0; i < kSays; i++) {
        uint32_t h = 2166136261u;
        if (i < kStrings) {
            const char* s = lsdbString(ev + kEventStrings[i], 4096);
            for (; s && *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
        } else h = (h ^ *(const uint32_t*)(ev + kEventWords[i - kStrings])) * 16777619u;
        says[i] = (uint16_t)(h ^ h >> 16);
    }
}

struct MadeRow {
    uint32_t row, item, drawer;  // the row, Sony's item in it (its class) and that item's drawer
    uint32_t id[2], hash;        // its event's row in the table, and its count of changes
    uint64_t at;                 // when it came
    int age;                     // the time it shows (timeKey)
    uint16_t says[kSays];        // what is in it (saysOf)
};
MadeRow g_made[64];
MadeRow* g_making;  // the row Sony's Create is making now

struct Event {
    uint32_t id[2], hash;
};
Event eventOf(uint32_t ev) {
    const uint32_t* id = (const uint32_t*)(ev + 0x18);
    const Event e = {{id[0], id[1]}, *(const uint32_t*)(ev + 0xF8)};
    return e;
}
bool sameEvent(const uint32_t* a, const uint32_t* b) { return a[0] == b[0] && a[1] == b[1]; }

// The notification a finger landed on. A new one puts every row one down, and the list
// can follow the finger a little before that counts as a drag: the row at that height is
// then another one, and only the one that was pressed may light up and open.
Event g_pressed;

// Sony's list now: how many events, and one of them (0: not readable).
uint32_t listCount() {
    const uint32_t count = ((const uint32_t*)g_obj)[0x44 / 4];
    return count <= 64 ? count : 0;
}
uint32_t listEvent(uint32_t row) {
    const uint32_t data = ((const uint32_t*)g_obj)[0x40 / 4];
    if (row >= listCount() || !looksLikePointer(data)) return 0;
    const uint32_t ev = ((const uint32_t*)data)[row * 2];
    return looksLikePointer(ev) ? ev : 0;
}
bool rowOff(uint32_t ev);
void pressRow(int y) {
    const int row = y < 0 ? -1 : rowUnder(y);
    const uint32_t ev = row < 0 ? 0 : listEvent((uint32_t)row);
    sceClibMemset(&g_pressed, 0, sizeof(g_pressed));
    if (ev && !rowOff(ev)) g_pressed = eventOf(ev);
}
int pressedRow() {  // -1: none, or it has gone
    if (!g_pressed.id[0] && !g_pressed.id[1]) return -1;
    for (uint32_t i = 0; i < listCount(); i++) {
        const uint32_t ev = listEvent(i);
        if (ev && sameEvent(eventOf(ev).id, g_pressed.id)) return (int)i;
    }
    return -1;
}
uint32_t rowAt(uint32_t i) {
    const uint32_t row = (uint32_t)((ListItemFn)g_nf[NF_LIST_ITEM].fn)(g_list, 0, (int)i);
    return looksLikeWidget(row) ? row : 0;  // 0: not made (out of view)
}
MadeRow* madeRow(uint32_t row) {
    for (int i = 0; row && i < 64; i++)
        if (g_made[i].row == row) return &g_made[i];
    return NULL;
}
// A place for a row being made: rows that are gone are let go first when none is free.
MadeRow* freeMadeRow() {
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < 64; i++)
            if (!g_made[i].row) return &g_made[i];
        const uint32_t n = ((CellNumFn)g_nf[NF_CELL_NUM].fn)(g_list, 0);
        for (int i = 0; i < 64; i++) {
            bool there = false;
            for (uint32_t k = 0; k < n && k < 64 && !there; k++) there = rowAt(k) == g_made[i].row;
            if (!there) g_made[i].row = 0;
        }
    }
    return NULL;
}

// An event's time as a tick, as Sony reads it (0x23F706), 0 without one.
uint64_t eventTick(uint32_t ev) {
    const char* time = lsdbString(ev + 0xE4, 64);
    if (!time || !*time) return 0;
    uint32_t dateTime[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    ((ParseTimeFn)g_nf[NF_PARSE_TIME].fn)(dateTime, time);
    return ((ToTickFn)g_nf[NF_TO_TICK].fn)(dateTime);
}

// One of the row class's own functions, run for a row here as for a row in the home
// screen's panel: the item's mode (+0x118) is 1 while it runs.
void asHomeRow(tai_hook_ref_t fn, uint32_t item, uint32_t widget) {
    int& mode = *(int*)(item + 0x118);
    const int was = mode;
    mode = 1;
    callNext(fn, item, widget, 0, 0);
    mode = was;
}

const float* objPos(void* obj) { return (const float*)((uint32_t)obj + 8); }  // its place, then its size

// ── The time on each row ────────────────────────────────────────────────────
// "x Minutes Ago", "x Hours Ago" or, after a day, the date: Sony's own words, font and
// clock, made by the home screen panel's own function (0x17D448, the drawer's DrawObj
// 2), which only does it for a row in mode 1. The colour is the row's words' where a theme sets one.
// A time that changes stays as high as it was put when PAF laid the row out (laidOutHook).
void showTime(uint32_t item, uint32_t drawer, bool again) {
    void* const before = again ? drawObj((paf::ui::Widget*)drawer, 2) : NULL;
    const float y = before ? objPos(before)[1] : kTimeY;
    asHomeRow(g_timeRef, item, drawer);
    void* time = drawObj((paf::ui::Widget*)drawer, 2);
    if (!time) return;
    setObjPos(time, kTimeX, y);
    ((TObjFlagFn)g_nf[NF_TOBJ_FLAG].fn)(time, 12 /* shadow */, 0, 0, true);  // as the start screen's words have (0x17CF64)
    if (g_themed) ((TObjColorFn)g_nf[NF_TOBJ_COLOR].fn)(time, 2, 0, 0, g_tFont);
}

// What the time says now, as a number that changes when the words do (0x34385E: whole
// minutes to an hour, whole hours to a day, then the date). The home panel sets it
// only as it makes its rows, each time it opens; this one stays on the screen.
int timeKey(uint64_t at) {
    uint64_t now = 0;
    if (((NowFn)g_nf[NF_NOW].fn)(&now) < 0 || !at) return -1;
    if (now < at) return 0;
    const uint32_t minutes = (uint32_t)((now - at) / 60000000u);
    return minutes < 2 ? 1 : minutes < 60 ? (int)minutes : minutes < 1440 ? 60 + (int)(minutes / 60) : 100;
}
SceInt64 g_timesAt;
void keepTimes() {
    const SceInt64 now = sceKernelGetProcessTimeWide();
    if (now - g_timesAt < 500000) return;
    g_timesAt = now;
    const uint32_t n = ((CellNumFn)g_nf[NF_CELL_NUM].fn)(g_list, 0);
    for (uint32_t i = 0; i < n && i < 64; i++) {
        MadeRow* m = madeRow(rowAt(i));
        if (!m || !m->item) continue;
        const int age = timeKey(m->at);
        if (age == m->age) continue;
        m->age = age;
        showTime(m->item, m->drawer, true);
    }
}

// ── The list filled ─────────────────────────────────────────────────────────
// Sony's UpdateList remakes a row only for a new time or picture, and puts every new
// one at the top; the home screen's panel remakes its rows for any change (0x171DE2, an
// event's count of changes). So once Sony has filled the list, a row that isn't its
// event's any more, as it is now, is made again by Sony's own factory, in its place.
void remakeRow(uint32_t i) {
    ((CellsFn)g_nf[NF_DELETE_CELL].fn)(g_list, 0, (int)i, 1);
    ((CellsFn)g_nf[NF_INSERT_CELL].fn)(g_list, 0, (int)i, 1);
}
bool showsItsEvent(uint32_t i) {
    const uint32_t row = rowAt(i), ev = listEvent(i);
    if (!row) return true;  // made with the list's event when it comes into view
    const MadeRow* m = madeRow(row);
    if (!m || !ev) return false;
    const Event e = eventOf(ev);
    return sameEvent(m->id, e.id) && m->hash == e.hash;
}
// Sony writes each notification into its table twice, a moment apart, the second time only
// to say that it has been seen coming (0x2C, seen on the Vita, 27 Dec 2026, 16:24). The row
// made again for that came back without its words for a while: PAF lays words out later. So
// a row whose event still says the same stays as it is.
bool saysTheSame(uint32_t i) {
    MadeRow* m = madeRow(rowAt(i));
    const uint32_t ev = listEvent(i);
    if (!m || !ev) return false;
    const Event e = eventOf(ev);
    if (!sameEvent(m->id, e.id)) return false;
    uint16_t now[kSays];
    saysOf(ev, now);
    int k = 0;
    while (k < kSays && now[k] == m->says[k]) k++;
    if (k < kSays) return false;
    m->hash = e.hash;
    return true;
}

void fillDone() {
    const uint32_t want = listCount(), n = ((CellNumFn)g_nf[NF_CELL_NUM].fn)(g_list, 0);
    ((SyncFn)g_nf[NF_BLOCK_SYNC].fn)(g_list);  // laid out once for all of it, as the home panel does
    if (n > want) ((CellsFn)g_nf[NF_DELETE_CELL].fn)(g_list, 0, (int)want, n - want);
    if (n < want) ((CellsFn)g_nf[NF_INSERT_CELL].fn)(g_list, 0, (int)n, want - n);
    for (uint32_t i = 0; i < want && i < n; i++)
        if (!showsItsEvent(i) && !saysTheSame(i)) remakeRow(i);
    ((SyncFn)g_nf[NF_UNBLOCK_SYNC].fn)(g_list);
}

// ── A row under the finger ──────────────────────────────────────────────────
// Lit from the moment it is touched until the finger lifts or drags, as the home
// screen's rows are: the light of their button (indicator_plugin's style 0xA04D2130), in
// the words' colour as every button of ours, coming and going as PAF's buttons' does
// (0x810E150E in libpaf): there in 100 ms, gone in 400, and after a tap gone in 600.
// It is on the row's own background plane, which has nothing else to do while the glass
// (or nothing, as a theme says) is under the list; 4 in from the row's edges. In the panel's
// round corners it is round too: that list has a picture for its top row (no code of 3.65's
// gives it), and the bottom row's is that one upside down (glow_shapes.h).
uint32_t g_litRow;
uint32_t g_fadeRow, g_flashRow;     // the one whose light is going, and one tapped, lit to the full first
SceInt64 g_fadeUntil, g_flashAt;
paf::graph::Surface* g_rowGlow[4];  // a middle, a top, a bottom and a lone row's, kept once found
const uint32_t kRowGlow[2] = {0xA753C6D6, 0xFDE42E83};  // indicator_plugin: tex_list_glow, tex_list_top_glow
const float kLightIn = 4;
bool rowBgSpare() { return g_fillOn || (g_themed && !(g_tBg[3] > 0)); }

void lightTo(paf::ui::Widget* bg, float alpha, float ms, int curve) {
    const AlphaFn set = (AlphaFn)g_nf[NF_ALPHA].fn;
    set(bg, bg->GetMetaAlpha(), NULL, 0x10003 /* ANIM_META_ALPHA */, 0, 0.0f, NULL, NULL);  // the fade before it ends here
    set(bg, alpha, ms > 0 ? newTimer(ms, curve, NULL) : NULL, 0x10003, 0, 0.0f, NULL, NULL);
}
bool dressLight(paf::ui::Widget* bg, uint32_t row) {
    paf::Plugin* const home = g_rowGlow[0] ? NULL : ((PluginFindFn)g_nf[NF_FIND].fn)("indicator_plugin");
    if (home) {
        for (int i = 0; i < 2; i++) {
            HashID id;
            sceClibMemset(&id, 0, sizeof(id));
            id.hash = kRowGlow[i];
            TexRef ref(NULL);
            ((GetTextureFn)g_nf[NF_TEXTURE].fn)(&ref.ptr, home, *(const paf::IDParam*)&id);
            g_rowGlow[i] = ref.ptr.get();
        }
        const bool round = g_rowGlow[0] && g_rowGlow[1] && roundGlows(g_rowGlow[1], g_rowGlow[0], g_rowGlow + 2);
        for (int i = 1; i < 4 && !round; i++) g_rowGlow[i] = g_rowGlow[0];
        logLine("notifications: a pressed one's light: %s", !g_rowGlow[0] ? "not found, none" : round ? "the home screen list's" : "the home screen list's, square");
    }
    // Which it is among the three shown.
    const int first = firstInPlace(rowsScrolled()), last = g_rows - 1 < first + kRowsShown - 1 ? g_rows - 1 : first + kRowsShown - 1;
    const int shape = first < 0 ? 0 : (rowAt((uint32_t)first) == row ? 1 : 0) | (rowAt((uint32_t)last) == row ? 2 : 0);
    paf::graph::DrawObj* const obj = g_rowGlow[shape] ? bg->GetDrawObj(0) : NULL;
    if (!obj) return false;
    bg->SetTexture(*(const paf::intrusive_ptr<paf::graph::Surface>*)&g_rowGlow[shape]);  // one pointer in memory: the plane adds a reference of its own
    const float white[4] = {1, 1, 1, 1};
    lightHow(obj, g_themed ? g_tFont : white);
    setColor(bg, g_themed ? g_tFont : white);
    setSizeIf(bg, g_cellW - 2 * kLightIn, kRowBgH - 2 * kLightIn);
    setPosIf(bg, 0, -kLightIn);
    setScaleIf(bg, 1);
    return true;
}
paf::ui::Widget* spareBg(uint32_t row) {
    const uint32_t n = row && rowBgSpare() ? ((CellNumFn)g_nf[NF_CELL_NUM].fn)(g_list, 0) : 0;
    for (uint32_t i = 0; i < n && i < 64; i++)
        if (rowAt(i) == row) return findChild((paf::ui::Widget*)row, kRowBgId);
    return NULL;  // it has gone
}
// tapped: the finger that had one lit has just tapped it.
void lightRow(uint32_t row, bool tapped) {
    const SceInt64 now = sceKernelGetProcessTimeWide();
    if (g_flashRow && now - g_flashAt >= 50000) {
        if (paf::ui::Widget* bg = spareBg(g_flashRow)) lightTo(bg, 0, 600, 7);
        g_flashRow = 0;
    }
    if (row == g_litRow) return;
    if (paf::ui::Widget* bg = spareBg(g_litRow)) {
        g_fadeRow = g_litRow;
        g_fadeUntil = now + (tapped ? 650000 : 400000);
        if (tapped) {
            g_flashRow = g_litRow;
            g_flashAt = now;
        }
        lightTo(bg, tapped ? 1 : 0, tapped ? 50 : 400, 0x15);
    }
    if (g_flashRow == row) g_flashRow = 0;
    if (g_fadeRow == row) g_fadeRow = 0;
    paf::ui::Widget* const bg = spareBg(row);
    if (bg && dressLight(bg, row)) lightTo(bg, 1, 100, 0x15);
    g_litRow = row;
}
// A row made or laid out again: its light as it is now.
void keepLight(paf::ui::Widget* bg, uint32_t row) {
    if (row == g_litRow && dressLight(bg, row)) return lightTo(bg, 1, 0, 0);
    if (row == g_fadeRow && sceKernelGetProcessTimeWide() < g_fadeUntil) return;
    scaleOrHideIf(bg, 0);
}

// ── A tap on a row ──────────────────────────────────────────────────────────
// As the home screen's: Sony's press sound (common sound 1, a button's
// decide), then power_manage_plugin's UnlockAndLaunch (interface 1, +0x44)
// with no app: Sony's unlock, the passcode screen first if one is set (never
// skipped). The start screen goes when Sony opens the passcode screen too, so
// its going isn't enough: once it has gone and SceShell has no lock screen
// left (unlocked), the app is launched as the home screen's panel launches it
// (0x175238 on 3.65):
// sceAppMgrLaunchAppByName, so its LiveArea opens, with Sony's opening, and
// the app starts from it at that notification by itself; the other action
// types the same way, each as that panel opens it (launchTapped). (UnlockAndLaunch's
// own launch, sceAppMgrLaunchAppByNameForShell, starts the app at once.)
// A peel begun before then, or a new start screen (the passcode screen left
// with no passcode, the screen turned off), means the tap's launch is over.
//
// The lock screen is what UnlockAndLaunch itself looks at first: MOVW/MOVT r3
// with the address of power_manage's object, then its word 0x10, 0 when
// nothing is locked (the start and passcode screens are each kept there). The
// address is read from that code; NULL if it isn't as on Sony's firmwares.
const uint32_t* g_lockHolder;  // where power_manage's object is
const uint32_t* lockHolder(UnlockLaunchFn unlock) {
    const uint8_t* p = (const uint8_t*)((uint32_t)unlock & ~1u);
    // ldr r5, [r3]; adds r7, r2, #0; ldr r2, [r5, #0x10]
    const uint8_t next[6] = {0x1D, 0x68, 0x17, 0x1C, 0x2A, 0x69};
    if (sceClibMemcmp(p + 12, next, sizeof(next))) return NULL;
    uint32_t at = 0;
    for (int i = 0; i < 2; i++) {
        const uint32_t a = p[4 + i * 4] | p[5 + i * 4] << 8, b = p[6 + i * 4] | p[7 + i * 4] << 8;
        if ((a & 0xFBF0) != (i ? 0xF2C0u : 0xF240u) || (b & 0x8F00) != 0x0300) return NULL;
        at |= ((a & 0xF) << 12 | (a >> 10 & 1) << 11 | (b >> 12 & 7) << 8 | (b & 0xFF)) << (i * 16);
    }
    return looksLikePointer(at) && looksLikePointer(*(const uint32_t*)at) ? (const uint32_t*)at : NULL;
}
bool stillLocked() { return !g_lockHolder || ((const uint32_t*)*g_lockHolder)[0x10 / 4] != 0; }

// A function of one of Sony's plugins, from its interface 1, as Sony's own tap
// gets it: only one in SceShell's code that starts as it does on every firmware.
uint32_t sonyInterfaceFn(const char* plugin, uint32_t at, uint8_t push) {
    paf::Plugin* p = ((PluginFindFn)g_nf[NF_FIND].fn)(plugin);
    if (!p) return 0;
    const uint32_t tbl = (uint32_t)((InterfaceFn)g_nf[NF_INTERFACE].fn)(p, 1);
    if (!looksLikePointer(tbl)) return 0;
    const uint32_t fn = ((const uint32_t*)tbl)[at / 4];
    if (!(fn & 1) || fn < g_shellText || fn >= g_shellText + g_shellTextSize) return 0;
    const uint8_t* code = (const uint8_t*)(fn & ~1u);
    return code[0] == push && code[1] == 0xB5 ? fn : 0;  // push {r4.., lr}
}

// What Sony's home screen panel does for each action type (0x175238 on 3.65);
// it does nothing for the others.
bool tapOpens(uint32_t action) { return action == 1 || action == 2 || action == 8 || action == 11; }
// The types a download's, an installation's or an update's row gives download_plugin.
bool tapDownload(uint32_t action) { return (action >= 3 && action <= 6) || action == 9 || action == 10; }
// The action a tap on an event's row does there, 0 for none. The rows of downloads and
// updates (an event type under 0x100, but 0x40 to 0x4F and 0x80 to 0x8F, an app's own
// progress) are a class of their own with its own tap (0x179668 on 3.65, the same code on
// every firmware). While one is under way or has stopped, its row can't be pressed at all.
bool rowOff(uint32_t ev) {
    const uint32_t t = ((const uint32_t*)ev)[0x20 / 4];
    if (t > 0xFF || (t & 0xF0) == 0x40 || (t & 0xF0) == 0x80) return false;
    return t != 7 && t != 8 && !(t >= 0x50 && t <= 0x52);
}
uint32_t tapAction(uint32_t ev) {
    const uint32_t t = ((const uint32_t*)ev)[0x20 / 4], action = ((const uint32_t*)ev)[0x28 / 4];
    if (rowOff(ev)) return 0;
    if (t > 0xFF || (t & 0xF0) == 0x40 || (t & 0xF0) == 0x80) return tapOpens(action) ? action : 0;
    if (tapDownload(action)) return action;
    return t != 8 && t != 0x52 && tapOpens(action) ? action : 0;
}

// A tap in the home screen's panel closes it, and closing it marks what it listed as
// seen (0x17034A to 0x164A18): the number on the home screen goes, and no notification
// is new any more. Here the ones this panel listed are, once the tap has unlocked, one
// at a time with the function the home panel has for one (0x17F48E). In a thread of its
// own: the table is a file. Every other listener is told by Sony's own table.
struct LsdbFn {
    const char* module;
    uint32_t lib, nid;
    uintptr_t fn;
};
LsdbFn g_lsdb[] = {
    {"SceLsdb", 0x6BC25E17, 0x919C0934, 0},  // sceLsdbNewEventDatabaseInit
    {"SceLsdb", 0x6BC25E17, 0x4C137FCC, 0},  // sceLsdbNewEventDatabaseOpen
    {"SceLsdb", 0x6BC25E17, 0x464351D0, 0},  // sceLsdbUpdateNewEventFlags
    {"SceLsdb", 0x6BC25E17, 0x937405B5, 0},  // sceLsdbNewEventDatabaseClose
};
Event g_seen[64];  // what the panel listed at the tap
int g_seenCount;
SceUID g_seenThread = -1;

int seenThread(SceSize, void*) {
    static uint32_t db, event[64];  // a SceLsdbNewEvent, 0x100 bytes
    static char none[4];
    sceClibMemset(event, 0, sizeof(event));
    // Its strings, all empty: only its row in the table says which it is, and new_flag is 0.
    for (int i = 0; i < kStrings; i++) event[kEventStrings[i] / 4] = (uint32_t)none;
    static uint32_t control[4] = {0, 1000, 1000, 0};  // a reference's count, never let go
    control[0] = (uint32_t)event;
    const uint32_t ref[2] = {(uint32_t)event, (uint32_t)control};
    ((void* (*)(uint32_t*))g_lsdb[0].fn)(&db);
    const int open = ((int (*)(uint32_t*))g_lsdb[1].fn)(&db);
    int last = 0;
    for (int i = 0; open >= 0 && i < g_seenCount; i++) {
        event[0x18 / 4] = g_seen[i].id[0];
        event[0x1C / 4] = g_seen[i].id[1];
        const int rc = ((int (*)(uint32_t*, const uint32_t*, uint32_t))g_lsdb[2].fn)(&db, ref, 1);
        if (rc < 0) last = rc;
    }
    if (open >= 0) ((int (*)(uint32_t*))g_lsdb[3].fn)(&db);
    if (open < 0 || last < 0)
        logLine("tap: not every notification listed marked as seen (0x%08X, 0x%08X)", (unsigned)open, (unsigned)last);
    g_seenThread = -1;
    return sceKernelExitDeleteThread(0);
}

void markSeen() {
    if (g_seenCount <= 0 || g_seenThread >= 0) return;
    for (unsigned i = 0; i < sizeof(g_lsdb) / sizeof(g_lsdb[0]); i++) {
        LsdbFn& sony = g_lsdb[i];
        if (!sony.fn && (taiGetModuleExportFunc(sony.module, sony.lib, sony.nid, &sony.fn) < 0 || !sony.fn)) {
            sony.fn = 0;
            logLine("tap: Sony's notification table 0x%08X not found, none marked as seen", (unsigned)sony.nid);
            return;
        }
    }
    const SceUID thread = sceKernelCreateThread("StartScreenPlusSeen", seenThread, 0x10000100, 0x10000, 0, 0, NULL);
    if (thread < 0) {
        logLine("tap: no thread to mark them as seen: 0x%08X", (unsigned)thread);
        return;
    }
    g_seenThread = thread;
    if (sceKernelStartThread(thread, 0, NULL) < 0) {
        sceKernelDeleteThread(thread);
        g_seenThread = -1;
    }
}

void launchTapped() {
    g_tapPending = false;
    markSeen();
    if (!g_tapAction) return;  // nothing to open: the unlock only
    const char* how = "";
    int rc = 0;
    if (g_tapAction == 2) {  // the app, its LiveArea first
        how = "sceAppMgrLaunchAppByName";
        rc = sceAppMgrLaunchAppByName((int)g_tapMode, g_tapTitle, g_tapArg);
    } else if (g_tapAction == 11) {  // an address
        how = "sceAppMgrLaunchAppByUri";
        rc = sceAppMgrLaunchAppByUri((int)(g_tapMode | 0x100000), g_tapArg);
    } else if (g_tapAction == 8) {  // the LiveArea, at what the argument says (NULL without one)
        typedef void (*LiveAreaFn)(const char* title, const char* arg);
        const LiveAreaFn fn = (LiveAreaFn)sonyInterfaceFn("livearea_plugin", 0x2C, 0x70);
        how = fn ? "livearea_plugin" : "livearea_plugin not as expected, nothing opened";
        if (fn) fn(g_tapTitle, g_tapArg[0] ? g_tapArg : NULL);
    } else if (tapDownload(g_tapAction)) {  // a download or an update: what download_plugin does for it
        typedef int (*DownloadFn)(uint32_t idLow, uint32_t idHigh);
        const DownloadFn fn = (DownloadFn)sonyInterfaceFn("download_plugin", 0x18, 0x30);
        how = fn ? "download_plugin" : "download_plugin not as expected, nothing opened";
        if (fn) rc = fn(g_tapId[0], g_tapId[1]);
    } else {  // 1: the home screen, at the app's icon
        typedef void (*IconFn)(const WStr* title, int);
        static WStr title;  // a paf::string has the same layout; Sony only reads it
        title.ptr = (wchar_t*)g_tapTitle;
        title.count = sceClibStrnlen(g_tapTitle, sizeof(g_tapTitle));
        const IconFn fn = (IconFn)sonyInterfaceFn("applauncher_plugin", 0x10, 0x10);
        how = fn ? "applauncher_plugin" : "applauncher_plugin not as expected, nothing opened";
        if (fn) fn(&title, 1);
    }
    logLine("tap: action %u, %s opened as the home screen's panel opens it (%s, mode 0x%X): 0x%08X",
            (unsigned)g_tapAction, g_tapAction == 11 ? g_tapArg : g_tapTitle, how, (unsigned)g_tapMode, (unsigned)rc);
}

UnlockLaunchFn unlockAndLaunch() {
    paf::Plugin* power = ((PluginFindFn)g_nf[NF_FIND].fn)("power_manage_plugin");
    if (!power) return NULL;
    const uint32_t tbl = (uint32_t)((InterfaceFn)g_nf[NF_INTERFACE].fn)(power, 1);
    if (!looksLikePointer(tbl)) return NULL;
    const uint32_t fn = ((const uint32_t*)tbl)[0x44 / 4];
    // In SceShell's code, Thumb, starting stmdb sp!, {r4-r8, lr} (the same on every firmware).
    if (!(fn & 1) || fn < g_shellText || fn >= g_shellText + g_shellTextSize) return NULL;
    const uint8_t* p = (const uint8_t*)(fn & ~1u);
    if (p[0] != 0x2D || p[1] != 0xE9 || p[2] != 0xF0 || p[3] != 0x41) return NULL;
    return (UnlockLaunchFn)fn;
}

// The press sound. A home screen panel row's button has sound 0x20413274,
// whose decide is common_resource's 0x48D64CF1, "_common_snd01", PAF's common
// sound 1; so has the music panel's play button (0x243E9955). It is played by
// that button, hidden or not, through the function PAF's buttons play theirs
// with (0x15FCC0 in libpaf); without the button, by PlayCommonSE with the same
// values (flag false: silent when SceShell has the interface's sounds off).
//
// PAF played it to its end and nothing was heard, twice (26 Dec 2026), while
// taps on the hidden button had been heard. The sound is one click in its
// first 10 ms, and between sounds PAF stops its output and the kernel's mixer
// sleeps: a click alone after a silence has to start both. So a finger landing
// on the list starts a silent sound, and the click comes with the output
// running: at the lift, or kWarm after the landing if that's later.
//
// The music panel's buttons had the same fault, only sometimes: PAF plays their click itself, at the lift. So their own is switched
// off (its bit in the button) and played here, the same one, in the same way.
const uint32_t kOutStarted = 0x594;                  // paf::sound::Output: how many sounds started so far
const int kDecide = 4;                               // PAF's number for a button's decide sound
const int kSilent = 54;                              // common sound 54, at volume 0: 570 ms
const SceInt64 kWarm = 150000, kSilentFor = 500000;  // (a little less than it lasts)
const uint32_t kSounds = 0x274;                      // Widget: a bit for each of its sounds that plays (0x15FCD4 in libpaf)
SceInt64 g_runsFrom, g_runsUntil;  // the output runs without a break

const uint8_t* soundOutput(void** fw) {
    *fw = ((FrameworkFn)g_nf[NF_FRAMEWORK].fn)();
    const uint8_t* out = *fw ? ((SoundOutFn)g_nf[NF_SOUND_OUT].fn)(*fw) : NULL;
    return looksLikePointer((uint32_t)out) ? out : NULL;
}

void runOutput() {
    const SceInt64 now = sceKernelGetProcessTimeWide();
    if (now >= g_runsUntil) g_runsFrom = now;
    g_runsUntil = now + kSilentFor;
    void* fw;
    if (soundOutput(&fw)) ((SoundFn)g_nf[NF_SOUND].fn)(fw, kSilent, 0.0f, false);
}

void warmOutput() {
    runOutput();
}

// Ready for a click; if it has stopped (a long press), started again first.
bool outputWarm() {
    const SceInt64 now = sceKernelGetProcessTimeWide();
    if (now >= g_runsUntil) runOutput();
    return now - g_runsFrom >= kWarm;
}

uint32_t& soundsOf(paf::ui::Widget* w) { return *(uint32_t*)((uint32_t)w + kSounds); }

// By this button of the music panel's (its own switched on for it), or without one.
void playPress(paf::ui::Widget* button) {
    void* fw;
    const uint8_t* out = soundOutput(&fw);
    if (!out) {
        logLine("tap: press sound: PAF has no sound output");
        return;
    }
    const uint32_t before = *(const uint32_t*)(out + kOutStarted);
    if (button) {
        const uint32_t sounds = soundsOf(button);
        soundsOf(button) = sounds | 1u << kDecide;
        ((WidgetSoundFn)g_nf[NF_WIDGET_SOUND].fn)(button, kDecide);
        soundsOf(button) = sounds;
    }
    if (*(const uint32_t*)(out + kOutStarted) == before) ((SoundFn)g_nf[NF_SOUND].fn)(fw, 1, 1.0f, false);
}

void unlockTapped() {
    const UnlockLaunchFn fn = g_tapUnlock;
    g_tapUnlock = NULL;
    g_tapBlockUntil = sceKernelGetProcessTimeWide() + 1000000;
    playPress(musicButton());
    g_lockHolder = lockHolder(fn);
    if (!g_tapAction) {  // nothing to open, as on the home screen's panel: the unlock only
        g_tapPending = g_lockHolder != NULL;
        fn(0, "", "");
        return;
    }
    if (g_lockHolder) {
        g_tapPending = true;
        fn(0, "", "");
    } else if (g_tapAction != 2) {
        fn(0, "", "");
        logLine("tap: row %d, %s, action %u: lock screen not found in Sony's code, unlock only", g_tapRow, g_tapTitle,
                (unsigned)g_tapAction);
    } else {  // Sony's own launch after the unlock: the app at once, no LiveArea first
        fn(0, g_tapTitle, g_tapArg);
        logLine("tap: row %d, %s, action 2: lock screen not found in Sony's code, Sony's own unlock and launch",
                g_tapRow, g_tapTitle);
    }
}

// The row at a finger's height, -1 when none is there. On the 2 px line under a row it
// counts as that row (the one above the line).
int rowUnder(int y) {
    const float seen = y - (g_frameTop + kBorder);
    const int row = seen < 0 || seen >= g_listH ? -1 : (int)((seen + rowsScrolled()) / kRowPitch);
    return row < g_rows ? row : -1;
}

void tapRow() {
    const SceInt64 now = sceKernelGetProcessTimeWide();
    if (now < g_tapBlockUntil) return;  // one press a tap: the last one is still unlocking
    const int row = pressedRow();
    const uint32_t count = listCount();
    if (row < 0 || (uint32_t)row >= count) {
        logLine("tap: no notification there");
        return;
    }
    const uint32_t ev = listEvent((uint32_t)row);
    if (!ev) {
        logLine("tap: row %d: no event", row);
        return;
    }
    const MadeRow* made = madeRow(rowAt((uint32_t)row));
    if (made && !sameEvent(made->id, eventOf(ev).id)) {  // only what the row says opens
        logLine("tap: row %d shows another event than the list's: nothing opened: WRONG", row);
        return;
    }
    g_seenCount = 0;
    for (uint32_t i = 0; i < count; i++)
        if (const uint32_t e = listEvent(i)) g_seen[g_seenCount++] = eventOf(e);
    const char* title = lsdbString(ev + 0xCC, 64);   // exec_title_id
    const char* arg = lsdbString(ev + 0xD8, 2048);   // exec_argument
    const uint32_t action = ((const uint32_t*)ev)[0x28 / 4];
    const UnlockLaunchFn fn = unlockAndLaunch();
    if (!fn) {
        logLine("tap: row %d, %s, action %u: UnlockAndLaunch not as expected, nothing done", row, title ? title : "?",
                (unsigned)action);
        return;
    }
    g_tapBlockUntil = now + 1000000;
    const int argLen = arg ? (int)sceClibStrnlen(arg, sizeof(g_tapArg)) : 0;
    const int titleLen = title ? (int)sceClibStrnlen(title, sizeof(g_tapTitle)) : 0;
    // (Copied before the unlock: Sony frees the event with the start screen.)
    g_tapAction = 0;
    const uint32_t does = tapAction(ev);
    if (does && (tapDownload(does) || (does == 11 ? argLen : titleLen) > 0) && titleLen < (int)sizeof(g_tapTitle) &&
        argLen < (int)sizeof(g_tapArg)) {
        g_tapAction = does;
        g_tapId[0] = eventOf(ev).id[0];
        g_tapId[1] = eventOf(ev).id[1];
        g_tapMode = ((const uint32_t*)ev)[0xC8 / 4];  // exec_mode
        sceClibMemset(g_tapTitle, 0, sizeof(g_tapTitle));
        if (titleLen) sceClibMemcpy(g_tapTitle, title, titleLen);
        sceClibMemset(g_tapArg, 0, sizeof(g_tapArg));
        if (argLen) sceClibMemcpy(g_tapArg, arg, argLen);
    } else {
        logLine("tap: row %d, %s, action %u: nothing to open", row, title ? title : "?", (unsigned)action);
    }
    g_tapRow = row;
    g_tapUnlock = fn;
    if (outputWarm()) unlockTapped();
}

// ── Rows ────────────────────────────────────────────────────────────────────
// A drawer's DrawObj (its vtable's slot 0xF8, Widget::GetDrawObj), or NULL.
void* drawObj(paf::ui::Widget* drawer, int index) {
    void* obj = ((const DrawObjFn*)*(const uint32_t*)drawer)[0xF8 / 4](drawer, index);
    return looksLikePointer((uint32_t)obj) && inPaf(*(const uint32_t*)obj) ? obj : NULL;
}
void objV4(void* obj, int slot, float a, float b, float c, float d) {
    const float v[4] __attribute__((aligned(16))) = {a, b, c, d};
    ((const ObjV4Fn*)*(const uint32_t*)obj)[slot / 4](obj, v);
}
void setObjPos(void* obj, float x, float y) { objV4(obj, 0x28, x, y, 0, 0); }

// Sony's yellow mark (the drawer's DrawObj 3, a plane), which only some rows
// have: Sony makes it when a bit of the row's own data is set (0x1747AC on
// 3.65), and the words then start kMarkW further right and are that much
// shorter (0x17D02A); a second line doesn't move. Where the home panel has it:
// right of the icon (0x17CCFA, mode 1: 55 right of the icon's middle), halfway down
// the row, or level with the title over a second line. True for a row that has it.
// Every tick: Sony may make it at any time.
const float kMarkX = kIconX + 55, kMarkW = 30;
bool placeMark(void* mark, float y) {
    if (!mark) return false;
    const float* at = objPos(mark);
    if (!near(at[0], kMarkX) || !near(at[1], y)) setObjPos(mark, kMarkX, y);
    return true;
}

// A row's words, each line sliding when it is too long, as
// the music panel's. Sony's own text objects are kept (so their font, colour
// and bold stay Sony's): the drawer's DrawObj 0, which every row has (SceShell
// 0x17CF64 and 0x17E372 on 3.65), and DrawObj 1, a smaller line under it, in
// the rows whose event has a title and a description (0x17E518). Each is given
// the home panel's place for it and is moved inside its box as PAF's own
// ticker moves a Text's (libpaf 3.65 0x811ACD9E and 0x811AD982, the same code
// on every firmware): word wrap and ellipsis off, then its visible position
// from 0 to the words' whole width at 60 a second, 2 seconds after it starts;
// gone for a second; back over a second; and again. Words that fit stay still.
const float kTickerSpeed = 60, kTickerWait = 2000, kTickerGone = 1000, kTickerBack = 1000;  // a second; ms
// Two lines: the title's capitals 21 to 41 down a row of 90, the second line's 54.7 to
// 68, as the home panel's (the Vita's screenshots of 27 Dec 2026, 00:47 and 00:48). Until
// Sony's own function has put them there (placeLines).
const float kTitleY = -32.4f, kUnderY = -62.3f;
const float kTimeGap = 12;  // from a second line's end to the time
// Text layout attributes (named by TextObjParam::SetEach, 0x81087626).
enum { kSize = 6, kVisiblePos = 7, kVisibleSize = 8, kAdjustX = 9, kAdjustY = 10, kWordWrap = 13, kEllipsis = 15 };

struct WordsLine {
    void* obj;    // Sony's text object
    float width;  // its words' (0: not laid out yet)
    float tall;   // as many lines of them as it has
    float box;    // the width it was given
    float ms;     // how far into the ticker's round
};
struct RowWords {
    bool two;  // two lines
    WordsLine line[2];
    void* placed[2];  // the texts Sony's own function has placed, how high they were
    float tall[2];
    float y[3];       // and where it put them and the mark
    float timeW;      // the time's words' width, 0 without one
};
RowWords g_words[65];  // by the row's place in g_made (the last: one not in there)

void* wordsObj(paf::ui::Widget* drawer, int index) {
    void* obj = drawObj(drawer, index);
    const char* type = ((TypeNameFn)g_nf[NF_TOBJ_TYPE].fn)();
    return obj && ((const ObjIsFn*)*(const uint32_t*)obj)[0](obj, type) ? obj : NULL;  // DrawObj::IsInherit
}
uint32_t wordsLength(void* obj) {
    uint32_t n = 0;
    return obj && ((TObjCountFn)g_nf[NF_TOBJ_LENGTH].fn)(obj, &n) >= 0 ? n : 0;
}

// One line in its box, `ms` after the last time. Setting what is already set
// does nothing in PAF, so Sony laying the words out again (SetText: new words,
// its own box and place) is seen here and put right at once, from the start.
void slideLine(void* obj, WordsLine& l, float left, float right, float y, float ms) {
    const TObjBoolFn setBool = (TObjBoolFn)g_nf[NF_TOBJ_BOOL].fn;
    const TObjV2Fn setV2 = (TObjV2Fn)g_nf[NF_TOBJ_V2].fn;
    const float box[2] = {right - left, 0}, none[2] = {0, 0};
    setBool(obj, kAdjustX, false);
    setBool(obj, kAdjustY, true);  // as high as its words
    setBool(obj, kWordWrap, false);
    setBool(obj, kEllipsis, false);
    setV2(obj, kVisibleSize, none);  // its box
    int moved = setV2(obj, kSize, box);
    const float x = left + box[0] / 2;
    const float* pos = (const float*)((uint32_t)obj + 8);
    if (!near(pos[0], x)) moved |= 1;
    if (!near(pos[0], x) || !near(pos[1], y)) setObjPos(obj, x, y);
    // It slides on when only the time beside it is new: Sony then moves the lines up or down,
    // and the second is made wider or narrower here.
    if (!near(l.box, box[0])) moved = 0;
    l.box = box[0];
    // An error until PAF has laid the words out (another thread does): as they were till then.
    float bounds[2] = {0, 0};
    const int rc = ((TObjBoundsFn)g_nf[NF_TOBJ_BOUNDS].fn)(obj, bounds);
    if (rc < 0) bounds[0] = bounds[1] = 0;
    if (l.obj != obj || moved || (rc >= 0 && !near(l.width, bounds[0]))) {
        l.obj = obj;
        l.width = l.tall = 0;
        l.ms = 0;
    }
    if (rc >= 0) {
        l.width = bounds[0];
        l.tall = bounds[1];
    }
    float at[2] = {0, 0}, shown = 1;
    if (l.width > box[0]) {
        const float slide = l.width / kTickerSpeed * 1000;
        const float round = kTickerWait + slide + kTickerGone + kTickerBack;
        l.ms += ms;
        if (l.ms >= round) l.ms = 0;
        const float t = l.ms - kTickerWait;
        if (t >= slide)
            shown = t < slide + kTickerGone ? 0 : (t - slide - kTickerGone) / kTickerBack;
        else if (t > 0)
            at[0] = l.width * t / slide;
    }
    setV2(obj, kVisiblePos, at);
    objV4(obj, 0x30, 1, 1, 1, shown);  // DrawObj::SetColor, as the ticker fades (Sony's colour is the text style's)
}

// Where the lines go once PAF has laid them out: the row's own class's function for it, which
// Sony runs for the home panel's rows then (0x17DCDC, its slot 0x38: 0x17E928 for a title and
// a line under it), in the home panel's mode. Up and down only: it puts the title's first
// baseline 41 down (38 when the line under it is two), the second line's capitals' middle 61,
// the time's baseline 80, and the mark level with the title. It counts from the middle of each
// text's object, by the object's own height, which PAF makes the words' only as it updates the
// object, after it has laid them out (TextObj::Update, libpaf 0x86060). Asked before that it
// puts the text up to half its height too high (the Vita, 27 Dec 2026, 11:37 and 11:52): so
// only once every text's object is as high as its words.
typedef int (*PlaceFn)(uint32_t item, paf::ui::Widget* drawer, int laidOut);
bool g_placeLogged;
PlaceFn placeFn(uint32_t item) {
    const uint32_t vt = looksLikePointer(item) ? *(const uint32_t*)item : 0;
    if (vt & 3 || vt < g_shellText || vt >= g_shellText + g_shellTextSize - 64) return NULL;
    const uint32_t place = *(const uint32_t*)(vt + 0x38);
    return place & 1 && place >= g_shellText && place < g_shellText + g_shellTextSize ? (PlaceFn)place : NULL;
}
uint32_t linesOf(void* obj) {
    uint32_t n = 0;
    return obj && ((TObjCountFn)g_nf[NF_TOBJ_LINES].fn)(obj, &n) >= 0 ? n : 0;
}
bool asHighAsItsWords(void* words) {
    float b[2] = {0, 0};
    return linesOf(words) && ((TObjBoundsFn)g_nf[NF_TOBJ_BOUNDS].fn)(words, b) >= 0 &&
           near(*(const float*)((uint32_t)words + 0x1C), b[1]);
}
void placeLines(uint32_t item, paf::ui::Widget* drawer, void* const* text, void* mark, RowWords& w) {
    void* time = wordsObj(drawer, 2);
    if (!asHighAsItsWords(text[0]) || (text[1] && !asHighAsItsWords(text[1])) ||
        (wordsLength(time) && !asHighAsItsWords(time)))
        return;
    for (int i = 0; i < 2; i++) {
        w.placed[i] = text[i];
        w.tall[i] = text[i] ? w.line[i].tall : 0;
    }
    const PlaceFn place = placeFn(item);
    if (place) {
        int& mode = *(int*)(item + 0x118);
        const int was = mode;
        mode = 1;
        place(item, drawer, 1);
        mode = was;
        w.y[0] = objPos(text[0])[1];
        w.y[1] = text[1] ? objPos(text[1])[1] : kUnderY;
        w.y[2] = mark ? objPos(mark)[1] : kIconY;
    }
    if (!place && !g_placeLogged) {
        logLine("row lines: Sony's function not as expected, placed as measured");
        g_placeLogged = true;
    }
}

// The time's width, 0 without one, -1 until PAF has laid it out.
float measureTime(paf::ui::Widget* drawer) {
    void* time = wordsObj(drawer, 2);
    float b[2] = {0, 0};
    if (!wordsLength(time)) return 0;
    return ((TObjBoundsFn)g_nf[NF_TOBJ_BOUNDS].fn)(time, b) < 0 ? -1 : b[0];
}

void slideWords(uint32_t row, paf::ui::Widget* drawer, float ms) {
    const MadeRow* made = madeRow(row);
    RowWords& w = g_words[made ? made - g_made : 64];
    const float timeW = measureTime(drawer);
    if (timeW >= 0) w.timeW = timeW;
    void* const mark = drawObj(drawer, 3);
    void* text[2] = {wordsObj(drawer, 0), wordsObj(drawer, 1)};
    if (!wordsLength(text[0])) {  // Sony sets them when the event's data arrives, after the row is made
        placeMark(mark, kIconY);
        return;
    }
    w.two = wordsLength(text[1]) > 0;
    if (!w.two) text[1] = NULL;
    // One line stands halfway down. With more, Sony's function says where, each time they are
    // laid out anew; it is told by how high they are.
    const bool more = w.two || linesOf(text[0]) > 1;
    if (!more || w.placed[0] != text[0] || w.placed[1] != text[1]) {
        w.placed[0] = w.placed[1] = NULL;
        w.y[0] = w.two ? kTitleY : kWordsY;
        w.y[1] = kUnderY;
        w.y[2] = w.two ? kTitleY + 1 / kRowScale : kIconY;
    }
    const float left = kWordsLeft + (mark ? kMarkW : 0);
    // The second line ends before the time, as low as its tails.
    float right = kRowHalfW - 24 - w.timeW - kTimeGap;
    if (!w.timeW || right > kWordsRight) right = kWordsRight;
    // What an app was busy with (0x40 to 0x4F, or 0x80 to 0x8F done) has it 5 further in (0x1763E2).
    const uint32_t kind = made && made->item ? *(const uint32_t*)(made->item + 0x28) & ~0xFu : 0;
    const float underLeft = kWordsLeft + (kind == 0x40 || kind == 0x80 ? 5 : 0);
    slideLine(text[0], w.line[0], left, kWordsRight, w.y[0], ms);
    if (w.two) slideLine(text[1], w.line[1], underLeft, right, w.y[1], ms);
    if (more && (w.placed[0] != text[0] || !near(w.tall[0], w.line[0].tall) || (w.two && !near(w.tall[1], w.line[1].tall))))
        placeLines(made ? made->item : 0, drawer, text, mark, w);
    placeMark(mark, w.y[2]);
}

// A row's words by its item, at once: not a tick later, by which time a picture has shown them.
void placeWordsNow(const MadeRow& m) {
    if (!looksLikeWidget(m.row) || !looksLikeWidget(m.drawer)) return;
    slideWords(m.row, (paf::ui::Widget*)m.drawer, 0);
}

// PAF has laid out a row's words (its listener for that, 0x17DCDC). Sony makes them hidden, and
// here the row's class puts them in their place and shows them, by the row's mode: in the start
// screen's they showed for a picture where the old panel had them, until our next tick moved
// them. For a row of ours it runs as
// for one of the home panel's, and our places are given before anything is drawn. The item
// keeps its own mode: Sony reads that for a tap as well.
uint32_t laidOutHook(uint32_t type, uint32_t drawer, uint32_t event, uint32_t item) {
    const MadeRow* made = NULL;
    for (int i = 0; g_ready && item && !made && i < 64; i++)
        if (g_made[i].row && g_made[i].item == item) made = &g_made[i];
    if (!made || *(const int*)(item + 0x118)) return callNext(g_laidRef, type, drawer, event, item);
    *(int*)(item + 0x118) = 1;
    const uint32_t ret = callNext(g_laidRef, type, drawer, event, item);
    *(int*)(item + 0x118) = 0;
    placeWordsNow(*made);
    return ret;
}

// The words of every row made, each tick. Time passes only here, so a slide
// waits while the screen peels.
void lookForWords() {
    const SceInt64 now = sceKernelGetProcessTimeWide();
    float ms = (now - g_wordsAt) / 1000.0f;
    // After a pause (Sony's own, up to 0.12 s as one comes in) they go on from where they were.
    if (ms > 40) ms = 1000 / 60.0f;
    g_wordsAt = now;
    const uint32_t n = ((CellNumFn)g_nf[NF_CELL_NUM].fn)(g_list, 0);
    for (uint32_t i = 0; i < n && i < 64; i++) {
        paf::ui::Widget* row = ((ListItemFn)g_nf[NF_LIST_ITEM].fn)(g_list, 0, (int)i);
        if (!looksLikeWidget((uint32_t)row)) continue;  // not made (out of view)
        paf::ui::Widget* drawer = findChild(row, kRowDrawerId);
        if (drawer) slideWords((uint32_t)row, drawer, ms);
    }
}

// A row to the cell's width: Sony's line (made 694 wide) to the cell, its
// background to the row's content (clear of the frame's round corners), or hidden
// but for a finger's light while it isn't needed (keepLight); its icon and words where the home panel
// puts them, scaled.
void adjustRow(paf::ui::Widget* row) {
    paf::ui::Widget* bg = findChild(row, kRowBgId);
    paf::ui::Widget* line = findChild(row, kRowLineId);
    // (Their layout puts them from the row's top, as Sony's 1 and 75 down: here 2 and 68.)
    if (bg && rowBgSpare()) {
        keepLight(bg, (uint32_t)row);
    } else if (bg) {
        setSizeIf(bg, kContentW, kContentH);
        setPosIf(bg, 0, -kContentDown);
    }
    if (line) {  // (in the theme's border's colour already, by Sony's own code: none with a clear one)
        setSizeIf(line, g_cellW, kRowLineH);
        setPosIf(line, 0, -kRowBgH);
    }
    paf::ui::Widget* drawer = findChild(row, kRowDrawerId);
    if (!drawer) return;
    setPosIf(drawer, 0, -kContentDown);  // the content's top middle
    scaleOrHideIf(drawer, kRowScale);
    paf::ui::Widget* icon = findChild(drawer, kRowIconId);
    if (icon) {
        setSizeIf(icon, kIconSize, kIconSize);
        setPosIf(icon, kIconX, kIconY);
    }
}

// Every row Sony has made now: laid out.
void walkRows() {
    const uint32_t n = ((CellNumFn)g_nf[NF_CELL_NUM].fn)(g_list, 0);
    for (uint32_t i = 0; i < n && i < 64; i++) {
        paf::ui::Widget* row = ((ListItemFn)g_nf[NF_LIST_ITEM].fn)(g_list, 0, (int)i);
        if (!looksLikeWidget((uint32_t)row)) continue;  // not made (out of view)
        adjustRow(row);
        g_rowsNew = true;
    }
}

// ── Hooks ───────────────────────────────────────────────────────────────────
// TAI_CONTINUE written out (its macro casts to a no-argument function).
uint32_t callNext(tai_hook_ref_t ref, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    typedef uint32_t (*Orig)(uint32_t, uint32_t, uint32_t, uint32_t);
    const _tai_hook_user* cur = (const _tai_hook_user*)ref;
    const _tai_hook_user* next = (const _tai_hook_user*)cur->next;
    return next ? ((Orig)next->func)(a, b, c, d) : ((Orig)cur->old)(a, b, c, d);
}

// The list's layout pass, on every tick. A PAF list has a layout object of its
// own (made in ScrollViewBase's constructor, at the list's +0x214), which runs
// ListView::OnPartsLayoutUpdated, told whether anything in the list moved (the
// object's +0xC): it makes the rows coming into view, takes away the ones gone
// and puts each in its place. Sony's start screen list never scrolls, so its
// setup puts the frame sizing there instead (0x23C554 on 3.65; the home
// screen's panel keeps PAF's). Rows then moved only while a finger dragged:
// let go past the end, they stayed as far off as the pull had stretched them,
// with the focus and the bar right (seen on the Vita, 26 Dec 2026, 22:11), and
// a flick would have left the rows further on unmade. So PAF's own pass is run
// here first, as PAF's object runs it before its callback. Sony's sizing reads
// the same +0xC, on every firmware.
// Sony's sizing goes by the number of rows alone, and in every pass where anything
// moved it looks each row's background picture up again (in power_manage_plugin,
// then for the rows between the first and the last, which have none, all through
// common_resource too), sets it, and starts the frame's opening again. It never ran
// for a scroll before, as Sony's list has none: so it runs only once rows came, went
// or were made.
bool g_sonyDue;   // it has something to do
int g_sonyRows;   // the rows it last ran for
bool g_passLogged;  // once a boot
uint32_t sizeFrameHook(uint32_t cb, uint32_t lv, uint32_t c, uint32_t d) {
    if (!g_ready || lv != (uint32_t)g_list) return callNext(g_sizeRef, cb, lv, c, d);
    const bool can = looksLikePointer(cb), moved = can && *(const uint8_t*)(cb + 0xC) != 0;
    if (can) ((ListLayoutFn)g_nf[NF_LIST_LAYOUT].fn)(g_list, moved);
    else if (!g_passLogged) {
        logLine("scroll: PAF's own layout pass NOT run (no layout object)");
        g_passLogged = true;
    }
    const int n = (int)((CellNumFn)g_nf[NF_CELL_NUM].fn)(g_list, 0);
    uint32_t ret = 0;  // what Sony's returns
    if (!can || (moved && !growing() && (g_sonyDue || n != g_sonyRows))) {
        const float* size = static_cast<const WAccess*>(g_frame)->size();
        const float w = size[0], h = size[1];
        ret = callNext(g_sizeRef, cb, lv, c, d);
        setSizeIf(g_frame, w, h);  // Sony's is every row's, at once: ours grows from what is seen
        g_sonyDue = false;
        g_sonyRows = n;
    }
    sizeOurs();
    placeRows();
    return ret;
}

void recordEvent(MadeRow& m, uint32_t ev) {
    const Event e = eventOf(ev);
    m.id[0] = e.id[0];
    m.id[1] = e.id[1];
    m.hash = e.hash;
    m.at = eventTick(ev);
    m.age = timeKey(m.at);
    saysOf(ev, m.says);
}

uint32_t updateListHook(uint32_t obj, uint32_t table, uint32_t c, uint32_t d) {
    if (!g_ready || obj != g_obj || !looksLikePointer(table)) return callNext(g_updateRef, obj, table, c, d);
    g_busyTicks = kBusyTicks;
    logHold(LOG_LIST, true);
    const uint32_t newest = listEvent(0);
    const uint64_t came = newest ? eventTick(newest) : 0;
    Event first = {{0, 0}, 0};
    if (newest) first = eventOf(newest);
    const float was = newest && g_restRows ? rowsScrolled() : 0;
    if (rowsFit()) holdBar(true);  // (keepBar, this picture, lets go if they don't any more)
    const uint32_t ret = callNext(g_updateRef, obj, table, c, d);
    fillDone();
    const uint32_t now = listEvent(0), n = listCount();
    if (!now || eventTick(now) <= came) return ret;
    g_toTop = true;  // a new one, or one that came again
    // As many as before, and they all fit: PAF has put them at the top already. (With more,
    // the list's new height is what does that: sizeOurs.)
    if ((int)n > g_restRows || !rowsFit()) return ret;
    for (uint32_t i = 1; i < n; i++)
        if (const uint32_t ev = listEvent(i))
            if (sameEvent(eventOf(ev).id, first.id)) slideFrom(was + i * kRowPitch);
    return ret;
}

// A row's time, as Sony's item asks for it: for the rows of the start screen's list only.
uint32_t rowTimeHook(uint32_t item, uint32_t drawer, uint32_t c, uint32_t d) {
    if (!g_ready || !g_making || !looksLikePointer(item) || !looksLikeWidget(drawer) || *(const int*)(item + 0x118))
        return callNext(g_timeRef, item, drawer, c, d);
    MadeRow& m = *g_making;
    m.item = item;
    m.drawer = drawer;
    recordEvent(m, item + 0x8);  // the item's own copy of its event
    showTime(item, drawer, false);
    return 0;
}

// A row's icon has its picture now: its look, by PAF's own function for it (0xDA786 in
// libpaf). Sony gives an event's own picture (a trophy's) none, the square it is; every
// other icon is cut round and gets the bubble's highlight (_common_texture_icon_highlight),
// but in the start screen's rows, which it leaves flat on purpose. Here they get it, as in
// the home screen's panel. Where the highlight isn't there PAF leaves the icon flat.
uint32_t iconLookHook(uint32_t entry, uint32_t icon, uint32_t c, uint32_t d) {
    bool ours = g_ready && looksLikePointer(entry) && looksLikeWidget(icon);
    bool made = g_making != NULL;  // (its picture can be there before the row is)
    for (int i = 0; ours && !made && i < 64; i++) made = g_made[i].row && g_made[i].item == entry;
    if (!ours || !made || *(const int*)(entry + 0x118)) return callNext(g_iconRef, entry, icon, c, d);
    asHomeRow(g_iconRef, entry, icon);
    return 0;
}

uint32_t rowCreateHook(uint32_t factory, uint32_t param, uint32_t c, uint32_t d) {
    // CreateParam: {list_view, segment, cell, parent}
    const bool ours = g_ready && looksLikePointer(param) && ((const uint32_t*)param)[0] == (uint32_t)g_list;
    MadeRow* const m = ours ? freeMadeRow() : NULL;
    if (m) {
        sceClibMemset(m, 0, sizeof(*m));
        sceClibMemset(&g_words[m - g_made], 0, sizeof(g_words[0]));
    }
    g_making = m;
    const uint32_t row = callNext(g_createRef, factory, param, c, d);
    g_making = NULL;
    if (ours && looksLikeWidget(row)) {
        if (MadeRow* const before = madeRow(row)) before->row = 0;  // the same memory, another row
        if (m) {
            m->row = row;
            const uint32_t* asked = (const uint32_t*)param;
            const uint32_t ev = m->item ? 0 : listEvent(asked[2]);
            if (ev) recordEvent(*m, ev);  // (Sony's item asked for no time)
        }
        adjustRow((paf::ui::Widget*)row);
        if (m) placeWordsNow(*m);  // their box is ours before PAF first lays them out
        g_rowsNew = g_sonyDue = true;
        g_busyTicks = kBusyTicks;
        g_walkTick = 0;
    }
    return row;
}

bool bytesAre(const uint8_t* p, const uint8_t* want, uint32_t n) {
    for (uint32_t i = 0; i < n; i++)
        if (p[i] != want[i]) return false;
    return true;
}

SceUID hookAt(tai_hook_ref_t* ref, uint32_t off, const void* fn) {
    tai_offset_args_t args;
    sceClibMemset(&args, 0, sizeof(args));
    args.size = sizeof(args);
    args.modid = g_shellModid;
    args.segidx = 0;
    args.offset = off;
    args.thumb = 1;
    args.source = fn;
    return taiHookFunctionOffsetForUser(ref, &args);
}

// The fill: the box twice, the second turned round (its bottom corners come out square in
// PAF, see main.cpp's glass), and a plain part between, with no picture. Quick menu divider
// planes opened into Sony's frame and put behind its list, so they move, scale and fade with it.
paf::ui::Widget* openFill(paf::graph::Surface* box) {
    paf::ui::Widget* parent = g_frame;
    int before = 0;
    for (paf::list<paf::ui::Widget*>::iterator it = parent->GetChildrenBegin(); it != parent->GetChildrenEnd(); ++it)
        before++;
    HashID id;
    sceClibMemset(&id, 0, sizeof(id));
    id.hash = kNfPlate;
    const void* param[2] = {NULL, NULL};
    if (((TemplateOpenFn)g_nf[NF_OPEN].fn)(g_impose, parent, *(const paf::IDParam*)&id, param) < 0) return NULL;
    paf::ui::Widget* added[2] = {NULL, NULL};
    int count = 0;
    for (paf::list<paf::ui::Widget*>::iterator it = parent->GetChildrenBegin(); it != parent->GetChildrenEnd(); ++it) {
        if (count >= before && count < before + 2) added[count - before] = *it;
        count++;
    }
    if (count != before + 2 || !added[0] || !added[1]) return NULL;
    setScale(added[0], 0);  // the row, and not drawn at no size either (main.cpp's scaleOrHide)
    ((AlphaFn)g_nf[NF_ALPHA].fn)(added[0], 0, NULL, 0x10003 /* ANIM_META_ALPHA */, 0, 0.0f, NULL, NULL);
    paf::ui::Widget* w = added[1];
    setSize(w, 0, 0);
    const int rc = ((BehindFn)g_nf[NF_BEHIND].fn)(w, g_list);
    if (rc < 0) {
        logLine("notifications: fill behind the list 0x%08X", (unsigned)rc);
        return NULL;
    }
    const uint32_t obj = (uint32_t)((const PlaneAccess*)w)->obj();
    if (looksLikePointer(obj) && g_nf[NF_SCALE_MODE].fn)
        ((ScaleModeFn)g_nf[NF_SCALE_MODE].fn)((paf::graph::PlaneObj*)obj, 0, 0);
    TexRef ref(box);
    w->SetTexture(ref.ptr);
    const float dark[4] = {0, 0, 0, settingsGlass()};
    setColor(w, g_themed ? g_tBg : dark);  // as the music panel's
    return w;
}

}  // namespace

void notifyInit(uint32_t shellNid, int shellModid, const uint8_t* shellText, uint32_t shellTextSize) {
    g_shellModid = shellModid;
    g_shellText = (uint32_t)shellText;
    g_shellTextSize = shellTextSize;
    for (unsigned i = 0; i < sizeof(kNotifyFw) / sizeof(kNotifyFw[0]); i++)
        if (kNotifyFw[i].nid == shellNid) g_fw = &kNotifyFw[i];
    if (!g_fw) {
        logLine("notifications: SceShell 0x%08X not in the table: Sony's own list", (unsigned)shellNid);
        return;
    }
    const uint32_t fns[4] = {g_fw->updateList, g_fw->sizeFrame, g_fw->rowCreate, g_fw->rowTime};
    for (int i = 0; i < 4; i++)
        if (fns[i] + 0x600 > shellTextSize || !bytesAre(shellText + fns[i], i == 3 ? kPushTime : kPush, 4)) {
            logLine("notifications: function %d not where expected (0x%X): Sony's own list", i, (unsigned)fns[i]);
            return;
        }
    for (unsigned i = 0; i < kPatches; i++)
        if (!bytesAre(shellText + fns[kCapPatch[i].fn] + kCapPatch[i].at, kCapPatch[i].old, kCapPatch[i].size)) {
            logLine("notifications: cap byte %u not Sony's 3: Sony's own list", i);
            return;
        }
    g_sizeUid = hookAt(&g_sizeRef, g_fw->sizeFrame, (const void*)sizeFrameHook);
    g_createUid = hookAt(&g_createRef, g_fw->rowCreate, (const void*)rowCreateHook);
    g_updateUid = hookAt(&g_updateRef, g_fw->updateList, (const void*)updateListHook);
    g_timeUid = hookAt(&g_timeRef, g_fw->rowTime, (const void*)rowTimeHook);
    if (g_sizeUid < 0 || g_createUid < 0 || g_updateUid < 0 || g_timeUid < 0) {
        logLine("notifications: hooks 0x%08X 0x%08X 0x%08X 0x%08X: Sony's own list", (unsigned)g_sizeUid,
                (unsigned)g_createUid, (unsigned)g_updateUid, (unsigned)g_timeUid);
        notifyStop();
        return;
    }
    // Without this one only the icons are as Sony's start screen has them.
    if (g_fw->iconLook + 0x100 <= shellTextSize && bytesAre(shellText + g_fw->iconLook, kPushIcon, 4))
        g_iconUid = hookAt(&g_iconRef, g_fw->iconLook, (const void*)iconLookHook);
    // Without this one the words are only moved a picture later, by our tick.
    if (g_fw->laidOut + 0x100 <= shellTextSize && bytesAre(shellText + g_fw->laidOut, kPushLaid, 4))
        g_laidUid = hookAt(&g_laidRef, g_fw->laidOut, (const void*)laidOutHook);
    if (g_laidUid < 0) logLine("notifications: words laid out not hooked (0x%08X)", (unsigned)g_laidUid);
    if (g_iconUid < 0) logLine("notifications: icon look not hooked (0x%08X): flat icons", (unsigned)g_iconUid);
    for (unsigned i = 0; i < kPatches; i++) g_capUid[i] = -1;
    g_capOn = true;
    for (unsigned i = 0; i < kPatches; i++) {
        g_capUid[i] = taiInjectData(shellModid, 0, fns[kCapPatch[i].fn] + kCapPatch[i].at, kCapPatch[i].now,
                                    kCapPatch[i].size);
        if (g_capUid[i] < 0) {
            logLine("notifications: cap patch %u 0x%08X: Sony's own list", i, (unsigned)g_capUid[i]);
            notifyStop();
            return;
        }
    }
    g_hooked = true;
    logLine("notifications: SceShell 0x%08X: cap raised to %d, list, frame, rows and times hooked", (unsigned)shellNid, kCap);
}

void notifyStop() {
    releaseCap();
    if (g_sizeUid >= 0) taiHookRelease(g_sizeUid, g_sizeRef);
    if (g_createUid >= 0) taiHookRelease(g_createUid, g_createRef);
    if (g_updateUid >= 0) taiHookRelease(g_updateUid, g_updateRef);
    if (g_timeUid >= 0) taiHookRelease(g_timeUid, g_timeRef);
    if (g_iconUid >= 0) taiHookRelease(g_iconUid, g_iconRef);
    if (g_laidUid >= 0) taiHookRelease(g_laidUid, g_laidRef);
    g_sizeUid = g_createUid = g_updateUid = g_timeUid = g_iconUid = g_laidUid = -1;
    g_tapPending = false;
    g_tapUnlock = NULL;
    g_hooked = false;
    g_ready = false;
}

void notifyScreen(uint32_t lockObj, paf::ui::Widget*) {
    g_ready = false;
    g_tapPending = false;  // a new lock: an earlier tap's launch is over
    g_tapUnlock = NULL;
    g_frame = g_list = g_fill[0] = g_fill[1] = g_fill[2] = g_group = g_offGroup = g_offFrame = NULL;
    g_obj = 0;
    g_rows = 0;
    g_framedRows = g_loggedN = -1;
    g_cellW = 0;
    g_touching = g_tracking = g_toTop = g_handOn = g_barHeld = false;
    g_growFrom = 0;
    g_restRows = 0;
    g_listH = 0;
    g_musicMove.placed = g_notifyMove.placed = false;
    g_walkTick = -1;
    sceClibMemset(g_words, 0, sizeof(g_words));
    sceClibMemset(g_made, 0, sizeof(g_made));
    g_making = NULL;
    g_litRow = g_fadeRow = g_flashRow = 0;
    g_timesAt = 0;
    g_screenAt = sceKernelGetProcessTimeWide();
    g_busyTicks = 0;
    g_sonyDue = true;
    g_sonyRows = 0;
    g_listMoving = g_rowsNew = false;
    g_placedAt = 0;
    g_placed = 0;
    // The look, for both panels. With a custom theme
    // they follow it exactly, as Sony's rows do: its notification background
    // (none when its alpha is 0: the theme meant none), border and text
    // colours. Without one, the standard look: the dark glass inside Sony's
    // frame, words white. Sony's row backgrounds are hidden on either glass.
    g_themed = false;
    const uint32_t theme = looksLikePointer(lockObj) ? ((const uint32_t*)lockObj)[0x34 / 4] : 0;
    if (theme && looksLikePointer(theme)) {
        const uint8_t* b = (const uint8_t*)(theme + 0x340);  // background, border, text: bytes R, G, B, A
        for (int i = 0; i < 4; i++) {
            g_tBg[i] = b[i] / 255.0f;
            g_tBorder[i] = b[4 + i] / 255.0f;
            g_tFont[i] = b[8 + i] / 255.0f;
            g_tGlow[i] = ((const uint8_t*)theme)[0x358 + i];  // its new notifications'
        }
        g_themed = true;
        logLine("look: theme %s background, background %02X%02X%02X%02X, border %02X%02X%02X%02X, text %02X%02X%02X%02X",
                b[3] ? "with" : "without", b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11]);
    } else {
        logLine("look: standard (dark glass, Sony's frame white 24%%, words white)%s",
                theme ? "; the theme object wasn't readable" : "");
    }
    const bool found = findNf();  // (the music panel and the peel ask sonyScreenOver too)
    if (found && !g_impose) g_impose = ((PluginFindFn)g_nf[NF_FIND].fn)("impose_plugin");
    if (!g_hooked && settingsNotifications()) return;  // Sony's own list (off in Settings hides that too)
    if (!found) return giveBack("PAF functions missing");
    if (!looksLikePointer(lockObj)) return giveBack("start screen object not found");
    const uint32_t group = ((const uint32_t*)lockObj)[0x1C / 4];
    if (!looksLikeWidget(group)) return giveBack("notification group not found");
    g_group = (paf::ui::Widget*)group;
    if (!settingsNotifications()) {  // off in Settings: none at all, Sony's list hidden with its group
        g_offGroup = (paf::ui::Widget*)group;
        setScale(g_offGroup, 0);
        g_offFrame = findChild(g_offGroup, kFrameId);  // (its own fade is what the music panel follows)
        logLine("notifications: off in Settings");
        return;
    }
    g_frame = findChild((paf::ui::Widget*)group, kFrameId);
    g_list = g_frame ? findChild(g_frame, kListId) : NULL;
    if (!g_frame || !g_list) return giveBack("frame or list not found");
    if (theme && !looksLikePointer(theme)) return giveBack("theme not readable");
    g_obj = lockObj;
}

void notifyOpen(bool watched) {
    if (!g_obj || !g_list) return;  // Sony's own list, or none
    if (!watched) return giveBack("the music panel didn't open, so this start screen can't be followed");
    const uint32_t theme = ((const uint32_t*)g_obj)[0x34 / 4];
    const int dl = theme ? *(const int*)(theme + 0x338) : 0;
    g_layout = dl == 1 ? 1 : dl == 2 ? 2 : 0;  // as Sony reads m_dateLayout
    float cs[4] __attribute__((aligned(16))) = {0, 0, 0, 0};
    ((CellSizeGetFn)g_nf[NF_CELL_SIZE_GET].fn)(cs, g_list, 0);
    if (cs[1] < 40 || cs[1] > 120) return giveBack("rows not the size expected");
    // (Sony's cells are 76; ours are kRowPitch, set below with their width.)
    const float focus = viewY(NF_VIEW_FOCUS);
    g_baseFocus = 0;
    // Its event bits as Sony left them (driveList turns its touch on when there is more than fits).
    g_listFlags = *(const uint32_t*)((uint32_t)g_list + 8);  // Handler::m_event_enable
    trimRows();
    giveScrollBar();
    // The glass, in a theme's colour when it sets one, as the music panel's: on the rows
    // alone it stopped short of it all round, and the two weren't the same size. None when the theme meant none.
    g_fillOn = false;
    if (!g_themed || g_tBg[3] > 0) {
        paf::Plugin* power = ((PluginFindFn)g_nf[NF_FIND].fn)("power_manage_plugin");
        if (power && !g_fillTex) {
            HashID id;
            sceClibMemset(&id, 0, sizeof(id));
            id.hash = kNfFillTex;
            TexRef ref(NULL);
            ((GetTextureFn)g_nf[NF_TEXTURE].fn)(&ref.ptr, power, *(const paf::IDParam*)&id);
            g_fillTex = ref.ptr.get();
        }
        if (g_impose && g_fillTex) {
            for (int i = 0; i < kFillParts && (!i || g_fill[i - 1]); i++) g_fill[i] = openFill(i < 2 ? g_fillTex : NULL);
        }
        g_fillOn = g_fill[kFillParts - 1] != NULL;
        if (g_fillOn && g_nf[NF_SET_ROT].fn) {
            const float rot[4] __attribute__((aligned(16))) = {0, 0, 3.14159265f, 0};  // the lower half turned round
            ((SetRotFn)g_nf[NF_SET_ROT].fn)(g_fill[1], rot, 0, NULL, 0x10006, 0, 0.0f, NULL, NULL);
        }
        if (!g_fillOn) {
            for (paf::ui::Widget*& part : g_fill) {
                if (part) setSize(part, 0, 0);
                part = NULL;
            }
        }
    }
    g_ready = true;
    setCellWidth(kCellW);
    logLine("notifications: start screen, clock %d, theme %s, %s, rows %dx%d, list events 0x%X, focus %d",
            g_layout, theme ? "custom" : "none", g_fillOn ? g_themed ? "glass in the theme's colour" : "dark glass" : g_themed && !(g_tBg[3] > 0) ? "no glass, as the theme" : "NO GLASS",
            (int)g_cellW, (int)g_cellH, (unsigned)g_listFlags, (int)focus);
}

// Where a widget's scene is in the order PAF draws and touches them in, as PAF works it
// out: the higher, the further back.
uint32_t sceneDepth(uint32_t widget) {
    const uint32_t scene = *(const uint32_t*)(widget + 0x16C);
    return scene ? *(const uint32_t*)(scene + 0x284) << 8 | (255 - *(const uint8_t*)(scene + 0x18C)) : 0;
}

// "You cannot play any more today.", over all the screen and in front of the start screen
// (0x14161E: its place 0x21, the start screen's 0x1B), but no modal widget as the rest are.
bool playTimeUp() {
    if (!g_impose) return false;
    HashID id;
    sceClibMemset(&id, 0, sizeof(id));
    id.hash = 0x561E4D15;
    return ((PageRootFn)g_nf[NF_PAGE_ROOT].fn)(g_impose, *(const paf::IDParam*)&id) != NULL;
}

// PAF's own rule for who gets a touch (libpaf 0x13D43A): while a modal widget is up, all
// that lies behind it, or level with it, gets none. Every dialog of Sony's is one
// (common_gui_dialog 0x5E98: an incoming call or invitation, an error, a removed memory
// card), and so is the power-off screen (SceShell 0x236F7A). PAF picks the front one each
// time round its loop (0x13CC32), one that takes touches outside it too (+0xEC) and one that
// closes nothing (+0xF0). One behind the start screen, still open as the Vita locked, takes
// nothing from it. Looked for among the ones there are now: a pick can be gone by the next.
bool sonyScreenOver(paf::ui::Widget* ours) {
    if (!ours || !g_nf[NF_FRAMEWORK].fn || !g_nf[NF_ENVIRONMENT].fn) return false;
    void* const fw = ((FrameworkFn)g_nf[NF_FRAMEWORK].fn)();
    const uint32_t env = fw ? (uint32_t)((EnvironmentFn)g_nf[NF_ENVIRONMENT].fn)(fw) : 0;
    if (!env) return false;
    if (playTimeUp()) return true;
    const uint32_t outside = *(const uint32_t*)(env + 0xEC), full = *(const uint32_t*)(env + 0xF0);
    if (!outside && !full) return false;
    const uint32_t *modal = *(const uint32_t* const*)(env + 0xFC), count = *(const uint32_t*)(env + 0x100);
    for (uint32_t i = 0; i < count; i++, modal += 0x20 / 4)
        if (*modal && (*modal == outside || *modal == full) && sceneDepth(*modal) <= sceneDepth((uint32_t)ours)) return true;
    return false;
}

void notifyPeelBegan() {
    if (g_tapPending || g_tapUnlock) logLine("tap: a peel began first, the app isn't opened");
    g_tapPending = false;
    g_tapUnlock = NULL;
}

void notifyTick(bool screenAlive, bool musicShown) {
    if (!screenAlive) {
        g_tapUnlock = NULL;  // it went before the tap's unlock: that tap is over
        if (g_tapPending && !stillLocked()) launchTapped();
        g_ready = false;
        g_frame = g_list = g_fill[0] = g_fill[1] = g_fill[2] = g_group = g_offGroup = g_offFrame = NULL;
        return;
    }
    if (g_offGroup) setScaleIf(g_offGroup, 0);  // whatever Sony does with it
    if (g_offFrame) scaleOrHideIf(g_offFrame, 0);
    if (!g_ready) return;
    if (g_listMoving || g_touching) g_busyTicks = kBusyTicks;
    if (g_busyTicks > 0) g_busyTicks--;
    logHold(LOG_LIST, g_busyTicks > 0);
    if (g_tapUnlock && outputWarm()) unlockTapped();
    const uint32_t n = ((CellNumFn)g_nf[NF_CELL_NUM].fn)(g_list, 0);
    if ((int)n != g_rows) sizeOurs();
    layout(n > 0, musicShown);
    driveList();
    slideToTop();
    keepBar();
    keepTimes();
    if (g_walkTick >= 0 && !peelMoving()) {  // nothing looked for while the screen peels
        g_walkTick++;
        if (g_walkTick == 1 || g_walkTick == 5 || g_walkTick == 15 || g_walkTick == 30 || g_walkTick == 60)
            walkRows();
        if (g_walkTick >= 60) g_walkTick = -1;
    }
    if (g_rows > 0 && (!peelMoving() || g_walkTick >= 0)) lookForWords();  // (a row that comes during a peel is laid out too)
}

float notifyFade() { return g_group ? g_group->GetMetaAlpha() : 1; }

// ── The music panel's clicks ────────────────────────────────────────────────
paf::ui::Widget* g_click;  // the button whose click is still to play
int g_common;  // the common sound to play, 0 for none

bool ownSound(paf::ui::Widget* button) {
    if (!button || !g_nf[NF_FRAMEWORK].fn || !g_nf[NF_SOUND].fn || !g_nf[NF_SOUND_OUT].fn || !g_nf[NF_WIDGET_SOUND].fn)
        return false;
    soundsOf(button) &= ~(1u << kDecide);
    return true;
}
void clickSoon(paf::ui::Widget* button) {
    if (button && !(soundsOf(button) & 1u << kDecide)) g_click = button;  // (else PAF has played it)
}
void clickLanded(paf::ui::Widget* button) {
    if (ownSound(button)) warmOutput();
}
void* pafTimer(float ms, int curve) { return newTimer(ms, curve, NULL); }
void commonSoon(int number) {
    g_common = number;
    warmOutput();
}
void clickTick(bool screenAlive) {
    if (!screenAlive) {
        g_click = NULL;
        g_common = 0;
    }
    if ((!g_click && !g_common) || !outputWarm()) return;
    if (g_click) playPress(g_click);
    g_click = NULL;
    void* fw;
    if (g_common && soundOutput(&fw)) ((SoundFn)g_nf[NF_SOUND].fn)(fw, g_common, 1.0f, false);
    g_common = 0;
}

const uint8_t* notifyThemeGlow() { return g_themed ? g_tGlow : NULL; }

bool notifyThemeColours(float border[4], float bg[4], float font[4]) {
    if (!g_themed) return false;
    sceClibMemcpy(border, g_tBorder, sizeof(g_tBorder));
    sceClibMemcpy(bg, g_tBg, sizeof(g_tBg));
    sceClibMemcpy(font, g_tFont, sizeof(g_tFont));
    return true;
}
