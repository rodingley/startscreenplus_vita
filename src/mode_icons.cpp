/*
 * Start Screen Plus: the Music app's shuffle and repeat pictures.
 *
 * SceShell doesn't have them: they're in the Music app's own resources, read there by
 * the cover thread with its no-cover square (main.cpp), so nothing of Sony's comes with
 * the plugin. Three of 64 x 64, a byte a pixel with 256 colours each: 16 KB, once, for as
 * long as SceShell runs. Never in PAF's texture pools, which hold about one cover: PAF's
 * own allocator gives them memory the GPU sees, and the surfaces are made over it, as
 * the wallpaper's (wallpaper.cpp).
 */

#include <psp2/kernel/clib.h>
#include <taihen.h>

#include <limits>  // before PAF's headers: their vector uses it without including it
#include <stdint.h>

#include <paf.h>

#include "glow_shapes.h"
#include "mode_icons.h"
#include "music_modes.h"

void logLine(const char* fmt, ...);

// SceSysmem, from src/sysmem_stub.S.
struct FreeMemoryKinds {
    int size, user, cdram, phycont;
};
extern "C" int ssm_sceKernelGetFreeMemorySize(FreeMemoryKinds* info);

const uint32_t kModeIconIds[kModeIcons] = {
    0x8603C40E,  // tex_shuffle_on
    0xD13D846D,  // tex_repeat_on (all)
    0x054CAC3F,  // tex_repeat_on1
};

namespace {

using paf::graph::Surface;
using paf::graph::SurfaceCLUT;

struct IconPafFn {
    const char* name;
    uint32_t lib, nid;
    uintptr_t fn;
};
IconPafFn g_iconPaf[] = {
    {"GraphMem::AllocOSMemory", 0xA070D6A7, 0xBBE8F063, 0},
    {"Surface::operator new", 0xA070D6A7, 0x6EA3E8FF, 0},
    {"Surface::Surface (over memory)", 0xA070D6A7, 0xB2ECA849, 0},
    {"Surface::AddRef", 0xA070D6A7, 0x29FC820B, 0},
    {"Surface::GetPagePtr", 0xA070D6A7, 0x87657577, 0},
    {"Surface::GetRawTexture", 0xA070D6A7, 0xF3A83569, 0},
    {"Surface::AttachCLUT", 0xA070D6A7, 0xA5E7D5C0, 0},
    {"SurfaceCLUT::operator new", 0xA070D6A7, 0x105DE194, 0},
    {"SurfaceCLUT::SurfaceCLUT (over memory)", 0xA070D6A7, 0x8D0521BE, 0},
    {"SurfaceCLUT::AddRef", 0xA070D6A7, 0xE57F91FC, 0},
};
enum { I_ALLOC, I_NEW, I_SURFACE, I_ADDREF, I_PAGE_PTR, I_RAW, I_ATTACH, I_CLUT_NEW, I_CLUT, I_CLUT_ADDREF };

typedef void* (*AllocFn)(int device, uint32_t size, const char* name, void* option);
typedef void* (*NewFn)(uint32_t size);
typedef void (*SurfaceFn)(void* self, int w, int h, int mode, int order, int pages, void* memory, int lineBytes,
                          int levels, int flag);
typedef int (*RefFn)(void*);
typedef void* (*PagePtrFn)(const Surface*, int page);
typedef const uint32_t* (*RawFn)(Surface*);
typedef int (*AttachFn)(Surface*, SurfaceCLUT* const*);
typedef void (*ClutFn)(void* self, int mode, void* palette, int entries);

template <class F>
F paf_(int i) { return (F)g_iconPaf[i].fn; }

const uint32_t kSurfaceSize = 148, kClutSize = 40;   // what Sony's code asks for each
const int kIndex8 = 22, kRgba8888 = 4, kLinear = 1;  // ImageMode, ImageMode, ImageOrder
const int kMainMemory = 0;                           // GraphMem::DeviceType
const int kBlankSide = 16;
const uint32_t kBlankBytes = 256 * 4;  // all nothing: its colours, and its pixels are the first of them
const uint32_t kRoom = (kModeIcons * kModeIconBytes + kBlankBytes + 0xFFF) & ~0xFFFu;

uint8_t* g_room;
volatile bool g_read;
Surface* g_icons[kModeIcons + 1];  // the last one the blank
bool g_tried[kModeIcons + 1];

SurfaceCLUT* coloursAt(void* colours) {
    void* c = paf_<NewFn>(I_CLUT_NEW)(kClutSize);
    if (!c) return NULL;
    paf_<ClutFn>(I_CLUT)(c, kRgba8888, colours, 256);
    paf_<RefFn>(I_CLUT_ADDREF)(c);
    return (SurfaceCLUT*)c;
}

// A picture over pixels and colours that are there already, with a reference of its own.
Surface* pictureOver(int w, int h, int order, int levels, void* pixels, void* colours) {
    SurfaceCLUT* clut = coloursAt(colours);
    void* mem = clut ? paf_<NewFn>(I_NEW)(kSurfaceSize) : NULL;
    if (!mem) return NULL;
    // One page; a line is as long as PAF makes it for that width.
    paf_<SurfaceFn>(I_SURFACE)(mem, w, h, kIndex8, order, 1, pixels, 0, levels, 0);
    Surface* s = (Surface*)mem;
    paf_<RefFn>(I_ADDREF)(s);
    const int rc = paf_<AttachFn>(I_ATTACH)(s, &clut);
    // The GPU's own words, as sceGxmTextureGetData and GetPalette read them.
    const uint32_t* t = paf_<RawFn>(I_RAW)(s);
    if (rc >= 0 && paf_<PagePtrFn>(I_PAGE_PTR)(s, 0) == pixels && t && (t[2] & ~3u) == (uint32_t)(uintptr_t)pixels &&
        t[3] << 6 == (uint32_t)(uintptr_t)colours)
        return s;
    logLine("pictures: PAF didn't take one of %d x %d (0x%08X)", w, h, (unsigned)rc);
    return NULL;
}

Surface* surfaceAt(int i) {
    uint8_t* const colours = g_room + i * kModeIconBytes;
    const bool blank = i == kModeIcons;
    const int side = blank ? kBlankSide : kModeIconSide;
    return pictureOver(side, side, kLinear, 1, blank ? colours : colours + 256 * 4, colours);
}

bool findIconPaf() {
    for (unsigned i = 0; i < sizeof(g_iconPaf) / sizeof(g_iconPaf[0]); i++) {
        IconPafFn& f = g_iconPaf[i];
        const int rc = f.fn ? 0 : taiGetModuleExportFunc("ScePaf", f.lib, f.nid, &f.fn);
        if (rc >= 0 && f.fn) continue;
        f.fn = 0;
        logLine("pictures: %s not exported (0x%08X)", f.name, (unsigned)rc);
        return false;
    }
    return true;
}

// Memory the GPU sees, for good, all 0. What the kernel says is free of main memory is 2 to
// 3 MB less than there is, and 256 KB stay for the rest of SceShell (as wallpaper.cpp's
// kPlaces has it).
uint8_t* roomFor(uint32_t bytes, const char* name) {
    FreeMemoryKinds m;
    sceClibMemset(&m, 0, sizeof(m));
    m.size = sizeof(m);
    const int rc = ssm_sceKernelGetFreeMemorySize(&m);
    const bool room = rc >= 0 && m.user + (2 << 20) >= (int)bytes + (256 << 10);
    uint8_t* const at = room ? (uint8_t*)paf_<AllocFn>(I_ALLOC)(kMainMemory, bytes, name, NULL) : NULL;
    if (at) sceClibMemset(at, 0, bytes);
    else logLine("%s: %d KB %s (0x%08X, said free %d KB)", name, (int)(bytes >> 10), room ? "refused" : "not to spare", (unsigned)rc, m.user / 1024);
    return at;
}

Surface* made(int i) {
    if (!g_read) return NULL;
    if (!g_tried[i]) {
        g_tried[i] = true;
        g_icons[i] = surfaceAt(i);
    }
    return g_icons[i];
}

}  // namespace

uint8_t* modeIconRoom() {
    if (!g_room && findIconPaf()) g_room = roomFor(kRoom, "StartScreenPlusModes");
    return g_room;
}

void modeIconsRead() {
    __sync_synchronize();
    g_read = true;
}

bool modeIconsReady() {
    if (!g_read) return false;
    __sync_synchronize();
    return true;
}

Surface* modeIcon(int icon) { return made(icon); }
Surface* modeIconBlank() { return made(kModeIcons); }

// ── Sony's pictures in other colours ────────────────────────────────────────
// Where PAF keeps them in a picture (3.65: 0x8A326, 0x899F8, 0x848E8), the same on every
// firmware's PAF as far as ime_plugin's own reading of them goes (its 0x34EE).
namespace {
template <class T>
T& at(void* p, uint32_t off) { return *(T*)((uint32_t)(uintptr_t)p + off); }
const uint32_t kMode = 4, kWidth = 0x1C, kHeight = 0x1E, kOrder = 0x20, kSizes = 0x2C, kSizesEnd = 0x40, kLevels = 0x62, kPages = 0x64, kPixels = 0x6C,
               kClut = 0x7C, kDivided = 0x84, kDividedEnd = 0x94;
const uint32_t kClutBytes = 0x1E, kClutAt = 0x24;

// The 256 colours of one of Sony's, or NULL when it hasn't those.
uint8_t* coloursOf(Surface* s) {
    void* const clut = at<int>(s, kMode) == kIndex8 ? at<void*>(s, kClut) : NULL;
    if (!clut || at<int>(clut, kMode) != kRgba8888 || at<int16_t>(clut, kClutBytes) != 256 * 4) return NULL;
    return at<uint8_t*>(clut, kClutAt);
}
}  // namespace

bool recolourReady(Recoloured* r, int count) {
    static int refused;
    if (r[0].colours) return true;
    if (refused == 3) return false;  // no more room is coming
    uint8_t* const room = findIconPaf() ? roomFor(((uint32_t)count * 256 * 4 + 0xFFF) & ~0xFFFu, "StartScreenPlusColours") : NULL;
    if (!room) refused++;
    for (int i = 0; room && i < count; i++) r[i].colours = room + i * 256 * 4;
    return room != NULL;
}

const uint8_t* pictureColours(Surface* s, int w, int h) {
    return at<int16_t>(s, kWidth) == w && at<int16_t>(s, kHeight) == h ? coloursOf(s) : NULL;
}

Surface* recolouredCopy(Recoloured& r, Surface* sonys, ColourFn fn, const void* arg) {
    const uint8_t* const from = coloursOf(sonys);
    if (!from) return NULL;
    if (!r.copy) {
        if (at<int16_t>(sonys, kPages) != 1) return NULL;
        Surface* const s = pictureOver(at<int16_t>(sonys, kWidth), at<int16_t>(sonys, kHeight), at<int>(sonys, kOrder), at<int16_t>(sonys, kLevels),
                                       at<void*>(sonys, kPixels), r.colours);
        // Laid out as Sony's is, or it isn't the same picture.
        if (!s || sceClibMemcmp(&at<uint8_t>(s, kSizes), &at<uint8_t>(sonys, kSizes), kSizesEnd - kSizes)) {
            logLine("pictures: a copy isn't laid out as Sony's: Sony's stays");
            return NULL;
        }
        sceClibMemcpy(&at<uint8_t>(s, kDivided), &at<uint8_t>(sonys, kDivided), kDividedEnd - kDivided);  // how it is divided, 3x3
        paf_<RefFn>(I_ADDREF)(sonys);  // its pixels are under ours: never let go
        r.copy = s;
    }
    for (int i = 0; i < 256; i++) fn(from + i * 4, arg, r.colours + i * 4);
    return r.copy;
}

bool roundGlows(Surface* top, Surface* middle, Surface* made[2]) {
    static uint8_t* room;
    static bool tried;
    if (tried) return made[0] && made[1];
    tried = true;
    const uint8_t* const colours = findIconPaf() ? coloursOf(top) : NULL;
    const uint8_t* const others = colours ? coloursOf(middle) : NULL;
    for (Surface* s : {top, middle})
        if (!others || at<int16_t>(s, kWidth) != kGlowSide || at<int16_t>(s, kHeight) != kGlowSide || at<int16_t>(s, kPages) != 1 || at<int16_t>(s, kLevels) != 1) {
            logLine("pictures: Sony's list lights aren't as expected: square ones");
            return false;
        }
    const int order = at<int>(top, kOrder);
    const uint8_t* const pixels = at<uint8_t*>(top, kPixels);
    const uint32_t down = order == at<int>(middle, kOrder) ? downBits(pixels, colours, at<uint8_t*>(middle, kPixels), others, order == kLinear) : 0;
    if (down) room = roomFor((256 * 4 + 2 * kGlowPixels + 0xFFF) & ~0xFFFu, "StartScreenPlusLights");
    logLine("pictures: the round lights: order %d, down %03X%s", order, (unsigned)down, room ? "" : ": square ones");
    if (!room) return false;
    uint8_t* const turned = room + 256 * 4;
    sceClibMemcpy(room, colours, 256 * 4);
    turnGlow(pixels, down, turned, turned + kGlowPixels);
    __sync_synchronize();
    for (int i = 0; i < 2; i++) {
        made[i] = pictureOver(kGlowSide, kGlowSide, order, 1, turned + i * kGlowPixels, room);
        if (!made[i]) return false;
        if (sceClibMemcmp(&at<uint8_t>(made[i], kSizes), &at<uint8_t>(top, kSizes), kSizesEnd - kSizes)) {
            logLine("pictures: a round light isn't laid out as Sony's: square ones");
            made[i] = NULL;
            return false;
        }
        sceClibMemcpy(&at<uint8_t>(made[i], kDivided), &at<uint8_t>(top, kDivided), kDividedEnd - kDivided);  // 3x3
    }
    return true;
}
