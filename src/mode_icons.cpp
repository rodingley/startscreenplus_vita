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

Surface* surfaceAt(int i) {
    uint8_t* const colours = g_room + i * kModeIconBytes;
    uint8_t* const pixels = i < kModeIcons ? colours + 256 * 4 : colours;
    const int side = i < kModeIcons ? kModeIconSide : kBlankSide;
    void* c = paf_<NewFn>(I_CLUT_NEW)(kClutSize);
    void* mem = c ? paf_<NewFn>(I_NEW)(kSurfaceSize) : NULL;
    if (!mem) return NULL;
    paf_<ClutFn>(I_CLUT)(c, kRgba8888, colours, 256);
    SurfaceCLUT* clut = (SurfaceCLUT*)c;
    paf_<RefFn>(I_CLUT_ADDREF)(clut);
    // Linear, one page, one level; a line is the width (a multiple of 8).
    paf_<SurfaceFn>(I_SURFACE)(mem, side, side, kIndex8, kLinear, 1, pixels, 0, 1, 0);
    Surface* s = (Surface*)mem;
    paf_<RefFn>(I_ADDREF)(s);
    const int rc = paf_<AttachFn>(I_ATTACH)(s, &clut);
    // The GPU's own words, as sceGxmTextureGetData and GetPalette read them.
    const uint32_t* t = paf_<RawFn>(I_RAW)(s);
    if (rc >= 0 && paf_<PagePtrFn>(I_PAGE_PTR)(s, 0) == pixels && t && (t[2] & ~3u) == (uint32_t)(uintptr_t)pixels &&
        t[3] << 6 == (uint32_t)(uintptr_t)colours)
        return s;
    logLine("shuffle and repeat: PAF didn't take picture %d (0x%08X)", i, (unsigned)rc);
    return NULL;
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
    if (g_room) return g_room;
    for (unsigned i = 0; i < sizeof(g_iconPaf) / sizeof(g_iconPaf[0]); i++) {
        IconPafFn& f = g_iconPaf[i];
        const int rc = f.fn ? 0 : taiGetModuleExportFunc("ScePaf", f.lib, f.nid, &f.fn);
        if (rc >= 0 && f.fn) continue;
        f.fn = 0;
        logLine("shuffle and repeat: %s not exported (0x%08X)", f.name, (unsigned)rc);
        return NULL;
    }
    // What the kernel says is free of main memory is 2 to 3 MB less than there is, and
    // 256 KB stay for the rest of SceShell (as wallpaper.cpp's kPlaces has it).
    FreeMemoryKinds m;
    sceClibMemset(&m, 0, sizeof(m));
    m.size = sizeof(m);
    const int rc = ssm_sceKernelGetFreeMemorySize(&m);
    const bool room = rc >= 0 && m.user + (2 << 20) >= (int)kRoom + (256 << 10);
    if (room) g_room = (uint8_t*)paf_<AllocFn>(I_ALLOC)(kMainMemory, kRoom, "StartScreenPlusModes", NULL);
    if (g_room) sceClibMemset(g_room, 0, kRoom);
    else logLine("shuffle and repeat: %d KB %s (0x%08X, said free %d KB)", (int)(kRoom >> 10), room ? "refused" : "not to spare",
                 (unsigned)rc, m.user / 1024);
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
