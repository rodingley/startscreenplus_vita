/*
 * Start Screen Plus: a picture behind the start screen's peel and behind the
 * passcode screen, in place of Sony's blue.
 *
 * How Sony does it (read in libpaf and SceShell; 3.65 offsets):
 * - The start screen's setup takes power_manage_plugin's texture 0xCA707736
 *   and hands it to PAF (0x23B99E, ScePafGraphics 0x7DA2F4DE) before it makes
 *   its page turn. PAF keeps one such picture for every page turn, LiveAreas
 *   too, and takes and drops references of its own. So ours goes in after
 *   Sony's setup, and Sony's goes back a second after the start screen has
 *   gone (not at once: a last frame of the peel would be drawn blue).
 * - The page turn is 960 x 512 under the status bar (0x23B9E2) with a border
 *   of 32 that stays closed (0x23BA72), its picture drawn over all of it: a
 *   picture of the whole screen is lined up when its first 32 rows are left
 *   out, and the passcode screen shows the same picture whole.
 *   With a photo of the user's own on the start screen it would be stretched:
 *   peel_fit.h.
 *
 * The picture is a file made in Settings (own_picture.p8) or from the home
 * screen (wallpaper_home.p8): 8 bits a pixel with a palette, twice, one after the other, 960 x 544 and 480 x 272.
 * The first is used when SceShell has the memory to spare, else the second,
 * else Sony's blue stays. It never goes in PAF's texture pools (a full one
 * stops SceShell): PAF's own allocator gives it memory of its own (GraphMem,
 * which also maps it for the GPU: main memory, the kind Fruitpeel's picture is
 * in too, else video memory), and the surfaces are made over that, as SceShell
 * makes one over a screenshot (0x244CAC). All of it is freed once the start
 * screen and the passcode screen have gone.
 *
 * The file is read, and the memory taken and given back, on a thread of its
 * own that waits while the start screen peels. After a restart that is done
 * ahead, from SceShell's first rounds: the first start screen comes seconds
 * later, and has the picture as Sony's setup of it ends. Anything not as expected
 * leaves Sony's blue, with a log line.
 */

#include <psp2/io/fcntl.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/registrymgr.h>
#include <taihen.h>

#include <limits>  // before PAF's headers: their vector uses it without including it
#include <stdint.h>

#include <paf.h>

#include "home_picture.h"
#include "home_picture_file.h"
#include "own_picture.h"
#include "peel.h"
#include "peel_fit.h"
#include "settings.h"
#include "wallpaper.h"
#include "wallpaper_passcode.h"

void logLine(const char* fmt, ...);

// SceSysmem, from src/sysmem_stub.S.
struct FreeMemoryInfo {
    int size, user, cdram, phycont;
};
extern "C" int ssm_sceKernelGetFreeMemorySize(FreeMemoryInfo* info);

namespace {

using paf::graph::Surface;
using paf::graph::SurfaceCLUT;

// ── PAF, looked up at run time (no PAF imports, as in main.cpp) ────────────
// NIDs: SHA-1 of the mangled name + "PAF"; 0x7DA2F4DE is SceShell's own import
// and has no known name.
struct WallPafFn {
    const char* name;
    uint32_t lib, nid;
    uintptr_t fn;
};
WallPafFn g_wallPaf[] = {
    {"Plugin::Find", 0x4D9A9DD0, 0x004D98CC, 0},
    {"Plugin::GetTexture", 0x4D9A9DD0, 0x38FFFE8E, 0},
    {"PageTurnObj::(the picture behind)", 0xA070D6A7, 0x7DA2F4DE, 0},
    {"GraphMem::AllocOSMemory", 0xA070D6A7, 0xBBE8F063, 0},
    {"GraphMem::FreeOSMemory", 0xA070D6A7, 0x167F6801, 0},
    {"Surface::operator new", 0xA070D6A7, 0x6EA3E8FF, 0},
    {"Surface::Surface (over memory)", 0xA070D6A7, 0xB2ECA849, 0},
    {"Surface::AddRef", 0xA070D6A7, 0x29FC820B, 0},
    {"Surface::Release", 0xA070D6A7, 0x9FAF51CF, 0},
    {"Surface::GetPagePtr", 0xA070D6A7, 0x87657577, 0},
    {"Surface::GetRawTexture", 0xA070D6A7, 0xF3A83569, 0},
    {"Surface::AttachCLUT", 0xA070D6A7, 0xA5E7D5C0, 0},
    {"SurfaceCLUT::operator new", 0xA070D6A7, 0x105DE194, 0},
    {"SurfaceCLUT::SurfaceCLUT (over memory)", 0xA070D6A7, 0x8D0521BE, 0},
    {"SurfaceCLUT::AddRef", 0xA070D6A7, 0xE57F91FC, 0},
    {"SurfaceCLUT::Release", 0xA070D6A7, 0xFBAF7B7F, 0},
};
enum {
    W_FIND, W_GET_TEXTURE, W_SET_BEHIND, W_ALLOC, W_FREE, W_NEW, W_SURFACE, W_ADDREF, W_RELEASE, W_PAGE_PTR,
    W_RAW, W_ATTACH, W_CLUT_NEW, W_CLUT, W_CLUT_ADDREF, W_CLUT_RELEASE
};

// An intrusive_ptr is one pointer in memory; these are given its address.
typedef paf::Plugin* (*FindFn)(const char*);
typedef void (*GetTextureFn)(Surface** ret, paf::Plugin*, const paf::IDParam&);
typedef void (*SetBehindFn)(Surface* const*);
typedef void* (*AllocFn)(int device, uint32_t size, const char* name, void* option);
typedef void (*FreeFn)(int device, void*);
typedef void* (*NewFn)(uint32_t size);
typedef void (*SurfaceFn)(void* self, int w, int h, int mode, int order, int pages, void* memory, int lineBytes,
                          int levels, int flag);
typedef int (*RefFn)(void*);
typedef void* (*PagePtrFn)(const Surface*, int page);
typedef const uint32_t* (*RawFn)(Surface*);
typedef int (*AttachFn)(Surface*, SurfaceCLUT* const*);
typedef void (*ClutFn)(void* self, int mode, void* palette, int entries);

template <class F>
F paf_(int i) { return (F)g_wallPaf[i].fn; }

const uint32_t kSurfaceSize = 148, kClutSize = 40;  // what Sony's code asks for each
const uint32_t kSurfaceScale = 0x30;                 // in a Surface: two floats (libpaf 3.65: 0x8108A1B6, 0x810CAF84)
const int kIndex8 = 22, kRgba8888 = 4, kLinear = 1;  // ImageMode, ImageMode, ImageOrder
const int kMainMemory = 0, kVideoMemory = 1;         // GraphMem::DeviceType: uncached main memory, CDRAM
const uint32_t kPowerBlue = 0xCA707736;              // power_manage_plugin: Sony's blue

struct HashID {  // laid out like paf::IDParam, without constructing one
    char str[sizeof(paf::IDParam) - sizeof(uint32_t)];
    uint32_t hash;
};

// ── The file ────────────────────────────────────────────────────────────────
struct PictureHead {
    char magic[4];  // "SSPW"
    uint16_t version, shown;
    uint16_t width, height;
    uint32_t stride;
};
const uint32_t kPalette = 256 * 4;
struct Size {
    int w, h, bar;  // bar: the status bar's rows, which the peel leaves out
};
const Size kSizes[2] = {{960, 544, 32}, {480, 272, 16}};
inline uint32_t bytesOf(const Size& s) { return kPalette + s.w * s.h; }
// In memory there can be room at both sides (peel_fit.h): side pixels each, and a line
// is a multiple of 8.
inline int lineOf(const Size& s, int side) { return (s.w + 2 * side + 7) & ~7; }
inline uint32_t roomFor(const Size& s, int side) { return kPalette + lineOf(s, side) * s.h; }
// Where the picture can go, the first with room. What the kernel says is free
// is less than there is: whole megabytes only, and of main memory 2 MB less
// again (SceSysmem 0x81010EA2, the same from 3.60 to 3.74), so SceShell's 0
// is 2 to 3 MB and it can be below zero. keep is left free for the rest of
// SceShell; for video memory that's two pictures of the whole screen.
struct Place {
    const char* name;
    int device, step;  // step: what PAF rounds the size up to
    int unsaid, keep;
};
const Place kPlaces[2] = {
    {"main memory", kMainMemory, 0x1000, 2 << 20, 256 << 10},
    {"video memory", kVideoMemory, 0x40000, 0, 4 << 20},
};

// ── The thread's job ────────────────────────────────────────────────────────
enum { JOB_NONE, JOB_RUNNING, JOB_LOADED, JOB_FAILED, JOB_FREED };
volatile int g_job;
const char* g_path;    // JOB_RUNNING: the file to load, or NULL to free g_memory
uint8_t* g_memory;     // the palette, then the pixels
int g_device;          // where g_memory is
const Size* g_size;    // which of kSizes it holds
int g_side;            // its room at each side
float g_wide;          // how wide all of that is on the screen: 960, or as wide as Sony's photo there

// ── State (UI thread only) ──────────────────────────────────────────────────
int g_found;            // 0 not looked up yet, 1 all found, -1 not (Sony's blue from then on)
bool g_active;          // something wanted, loaded or loading
bool g_screen;          // the start screen is up
int g_want = WALLPAPER_DEFAULT, g_have = WALLPAPER_DEFAULT;
Surface *g_whole, *g_behind;  // the picture whole, and without the status bar's rows
Surface* g_fitted;            // and as the page turn needs it with a photo on the start screen
float g_part[4];              // the part of that photo g_fitted is for
SurfaceCLUT* g_clut;
bool g_bluePeel;        // the last start screen went with Sony's blue behind it
bool g_shown;           // g_behind is PAF's picture behind the page turns
bool g_backSaid;
int g_tries;
int g_madeRead;         // homePictureMade() as the home screen's was read
SceInt64 g_nextTry, g_lastUsed, g_nextBack, g_goneAt;
bool g_begun;           // looked at the settings, or a start screen came first
SceInt64 g_ahead;       // until then a picture read ahead of the first start screen is kept
const int kAhead = 60000000;

bool findWallPaf() {
    if (g_found) return g_found > 0;
    g_found = 1;
    for (unsigned i = 0; i < sizeof(g_wallPaf) / sizeof(g_wallPaf[0]); i++) {
        WallPafFn& f = g_wallPaf[i];
        const int rc = taiGetModuleExportFunc("ScePaf", f.lib, f.nid, &f.fn);
        if (rc >= 0 && f.fn) continue;
        logLine("wallpaper: %s not exported (0x%08X), Sony's blue stays", f.name, (unsigned)rc);
        g_found = -1;
    }
    return g_found > 0;
}

void waitForPeel() {
    while (peelMoving()) sceKernelDelayThread(50000);
}

bool readAll(SceUID fd, uint8_t* to, uint32_t n) {
    while (n) {
        waitForPeel();
        const uint32_t part = n < 0x10000 ? n : 0x10000;
        if (sceIoRead(fd, to, part) != (int)part) return false;
        to += part;
        n -= part;
    }
    return true;
}

// Memory for a picture, or NULL. Its place goes in g_device.
uint8_t* memoryFor(const Size& s, int side) {
    for (int i = 0; i < 2; i++) {
        const Place& p = kPlaces[i];
        const int need = (int)((roomFor(s, side) + p.step - 1) & ~(p.step - 1));
        FreeMemoryInfo m;
        sceClibMemset(&m, 0, sizeof(m));
        m.size = sizeof(m);
        const int rc = ssm_sceKernelGetFreeMemorySize(&m);
        const int said = p.device == kMainMemory ? m.user : m.cdram;
        const bool room = rc >= 0 && said + p.unsaid >= need + p.keep;
        waitForPeel();
        uint8_t* mem = room ? (uint8_t*)paf_<AllocFn>(W_ALLOC)(p.device, need, "StartScreenPlusWallpaper", NULL) : NULL;
        g_device = p.device;
        if (mem) return mem;
        logLine("wallpaper: %dx%d, %d KB of %s: %s (0x%08X, said free: main %d KB, video %d KB, contiguous %d KB)", s.w,
                s.h, need / 1024, p.name, room ? "refused" : "too little free", (unsigned)rc, m.user / 1024,
                m.cdram / 1024, m.phycont / 1024);
    }
    return NULL;
}

// How wide the photo is that Sony's setting has on the start screen, 544 high. 0 with a
// theme or Sony's own there. SceShell reads the same as it makes its page (3.65: 0x2405C6
// to 0x240604), so it's known before there is one.
float sonysPhotoWide() {
    int which = 0, w = 0, h = 0;
    if (sceRegMgrGetKeyInt("/CONFIG/THEME", "wallpaper", &which) < 0 || which != 1 ||
        sceRegMgrGetKeyInt("/CONFIG/THEME", "wallpaper_tex_w", &w) < 0 ||
        sceRegMgrGetKeyInt("/CONFIG/THEME", "wallpaper_tex_h", &h) < 0 || w < 1 || h < 1 || w > 4096 || h > 4096)
        return 0;
    return 960.0f * w / (int)((float)h / 17 * 30);  // its page, in whole pixels of it (3.65: 0x23B67E)
}

// The picked picture's file: the whole one when it's as wide as Sony's photo, as it is
// when both are the same picture. Sony shows a photo's middle, a theme's as it is.
const char* ownFile(float photo) {
    PictureHead h;
    sceClibMemset(&h, 0, sizeof(h));
    const SceUID fd = photo > 960 ? sceIoOpen(OWN_PICTURE_WHOLE_FILE, SCE_O_RDONLY, 0) : -1;
    if (fd >= 0) {
        const SceOff all = 2 * sizeof(h) + bytesOf(kSizes[0]) + bytesOf(kSizes[1]);
        if (sceIoLseek(fd, 0, SCE_SEEK_END) != all || sceIoLseek(fd, 0, SCE_SEEK_SET) != 0 || sceIoRead(fd, &h, sizeof(h)) != (int)sizeof(h) ||
            sceClibMemcmp(h.magic, "SSPW", 4) || h.version != 1)
            h.shown = 0;  // the other file then
        sceIoClose(fd);
    }
    const bool whole = h.shown > 960 && samePhotoWide(h.shown, photo);
    logLine("wallpaper: Sony's photo is %d wide, the picture %d: %s", (int)(photo + 0.5f), h.shown, whole ? "whole" : "its middle");
    return whole ? OWN_PICTURE_WHOLE_FILE : OWN_PICTURE_FILE;
}

// The picture, read to the end of its memory, into its lines: each with its first and
// last pixel again in the room at its sides.
void spread(uint8_t* pixels, const Size& s, int side) {
    const int line = lineOf(s, side);
    const uint8_t* from = pixels + (line - s.w) * s.h;
    for (int y = 0; y < s.h && line != s.w; y++, from += s.w) {
        if (!(y & 31)) waitForPeel();
        uint8_t* const to = pixels + y * line;
        sceClibMemmove(to + side, from, s.w);
        sceClibMemset(to, to[side], side);
        sceClibMemset(to + side + s.w, to[side + s.w - 1], line - side - s.w);
    }
}

// The first of the file's two pictures that SceShell has the memory for.
int load(const char* path) {
    float photo = sonysPhotoWide();
    if (photo > 4096) {  // no surface is as wide
        logLine("wallpaper: Sony's photo is too wide to allow for, the peel's picture is stretched");
        photo = 0;
    }
    if (!sceClibStrcmp(path, OWN_PICTURE_FILE)) path = ownFile(photo);
    const SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) {
        logLine("wallpaper: %s not opened (0x%08X), Sony's blue stays", path, (unsigned)fd);
        return JOB_FAILED;
    }
    const uint32_t all = 2 * sizeof(PictureHead) + bytesOf(kSizes[0]) + bytesOf(kSizes[1]);
    int result = JOB_FAILED;
    uint32_t at = 0;
    if (sceIoLseek(fd, 0, SCE_SEEK_END) != (SceOff)all) {
        logLine("wallpaper: %s isn't a whole picture file, Sony's blue stays", path);
        sceIoClose(fd);
        return result;
    }
    for (int i = 0; i < 2 && result != JOB_LOADED; i++) {
        const Size& s = kSizes[i];
        PictureHead h;
        if (sceIoLseek(fd, at, SCE_SEEK_SET) != (SceOff)at || sceIoRead(fd, &h, sizeof(h)) != (int)sizeof(h) ||
            sceClibMemcmp(h.magic, "SSPW", 4) || h.version != 1 || h.width != s.w || h.height != s.h ||
            h.stride != (uint32_t)s.w) {
            logLine("wallpaper: %s: picture %d isn't %dx%d, Sony's blue stays", path, i + 1, s.w, s.h);
            break;
        }
        at += sizeof(h) + bytesOf(s);
        const int side = photo > 960 && h.shown <= 960 ? (int)((photo - 960) * s.w / 1920 + 0.5f) : 0;
        uint8_t* mem = memoryFor(s, side);
        if (!mem) {
            logLine("wallpaper: no memory for %dx%d: %s", s.w, s.h, i ? "Sony's blue stays" : "the smaller one instead");
            continue;
        }
        const uint32_t pixels = s.w * s.h;
        if (!readAll(fd, mem, kPalette) || !readAll(fd, mem + roomFor(s, side) - pixels, pixels)) {
            logLine("wallpaper: %s not read, Sony's blue stays", path);
            paf_<FreeFn>(W_FREE)(g_device, mem);
            break;
        }
        g_memory = mem;
        g_size = &s;
        spread(mem + kPalette, s, side);
        g_side = side;
        g_wide = photo > 960 ? photo : 960;
        result = JOB_LOADED;
    }
    sceIoClose(fd);
    return result;
}

int jobThread(SceSize, void*) {
    int result;
    if (g_path) {
        waitForPeel();
        result = load(g_path);
    } else {
        waitForPeel();
        paf_<FreeFn>(W_FREE)(g_device, g_memory);
        g_memory = NULL;
        result = JOB_FREED;
    }
    __sync_synchronize();
    g_job = result;
    return sceKernelExitDeleteThread(0);
}

bool startJob(const char* path) {
    g_path = path;
    g_job = JOB_RUNNING;
    __sync_synchronize();
    // Reading takes the card's time, hardly the processor's: at SceShell's
    // default priority from its first step, as SceShell is busy while it starts.
    // Freeing at the lowest, or the default when SceShell won't take that.
    SceUID t = path ? -1 : sceKernelCreateThread("StartScreenPlusWallpaper", jobThread, 191, 0x4000, 0, 0, NULL);
    if (t < 0) t = sceKernelCreateThread("StartScreenPlusWallpaper", jobThread, 0x10000100, 0x4000, 0, 0, NULL);
    const int rc = t < 0 ? t : sceKernelStartThread(t, 0, NULL);
    if (rc >= 0) return true;
    if (t >= 0) sceKernelDeleteThread(t);
    g_job = JOB_NONE;
    logLine("wallpaper: no thread (0x%08X)", (unsigned)rc);
    return false;
}

// ── PAF's surfaces over the picture ─────────────────────────────────────────

// How many hold it, us included.
int holders(Surface* s) {
    paf_<RefFn>(W_ADDREF)(s);
    return paf_<RefFn>(W_RELEASE)(s);
}

// scale: across and down, NULL for its own.
Surface* surfaceOver(int w, int h, uint8_t* pixels, const float* scale = NULL) {
    void* mem = paf_<NewFn>(W_NEW)(kSurfaceSize);
    if (!mem) return NULL;
    // Linear, one page, one level; a line is the width, made a multiple of 8.
    paf_<SurfaceFn>(W_SURFACE)(mem, w, h, kIndex8, kLinear, 1, pixels, 0, 1, 0);
    Surface* s = (Surface*)mem;
    paf_<RefFn>(W_ADDREF)(s);
    const int rc = paf_<AttachFn>(W_ATTACH)(s, &g_clut);
    // The GPU's own words, as sceGxmTextureGetData and GetPalette read them.
    const uint32_t* t = paf_<RawFn>(W_RAW)(s);
    // How much of the texture is the picture: all but what a line has more. PAF
    // takes it from here each time it draws the page turn.
    float* const all = (float*)((uint8_t*)s + kSurfaceScale);
    if (rc >= 0 && paf_<PagePtrFn>(W_PAGE_PTR)(s, 0) == pixels && t && (t[2] & ~3u) == (uint32_t)(uintptr_t)pixels &&
        t[3] << 6 == (uint32_t)(uintptr_t)g_memory && (!scale || (all[0] > 0.9f && all[0] <= 1 && all[1] == 1))) {
        if (scale) {
            all[0] *= scale[0];
            all[1] = scale[1];
        }
        return s;
    }
    logLine("wallpaper: PAF didn't take the %dx%d picture (0x%08X), Sony's blue stays", w, h, (unsigned)rc);
    paf_<RefFn>(W_RELEASE)(s);
    return NULL;
}

// Every reference of ours; false when PAF still has one, and the memory stays.
bool letGo() {
    int left = 0;
    if (g_whole) left |= paf_<RefFn>(W_RELEASE)(g_whole);
    if (g_behind) left |= paf_<RefFn>(W_RELEASE)(g_behind);
    if (g_fitted) left |= paf_<RefFn>(W_RELEASE)(g_fitted);
    if (g_clut) left |= paf_<RefFn>(W_CLUT_RELEASE)(g_clut);
    g_whole = g_behind = g_fitted = NULL;
    g_clut = NULL;
    if (left) logLine("wallpaper: PAF still holds the picture, its memory stays");
    return !left;
}

bool makeSurfaces() {
    void* c = paf_<NewFn>(W_CLUT_NEW)(kClutSize);
    if (!c) return false;
    paf_<ClutFn>(W_CLUT)(c, kRgba8888, g_memory, 256);
    g_clut = (SurfaceCLUT*)c;
    paf_<RefFn>(W_CLUT_ADDREF)(g_clut);
    uint8_t* pixels = g_memory + kPalette;
    const Size& s = *g_size;
    const int cols = s.w + 2 * g_side;
    g_whole = surfaceOver(cols, s.h, pixels);
    // Until SceShell has its photo the page is the whole of its texture: ours is the middle
    // 960 of the screen then, to the 16 pixels a texture can begin at.
    const float seen = 960 / g_wide, scale[2] = {seen, 1};
    const int from = (int)(cols * (1 - seen) / 2) & ~15;
    if (g_whole) g_behind = surfaceOver(cols, s.h - s.bar, pixels + s.bar * lineOf(s, g_side) + from, scale);
    return g_behind != NULL;
}

void freeMemory() {
    g_have = WALLPAPER_DEFAULT;
    if (letGo()) {
        if (!startJob(NULL)) {
            paf_<FreeFn>(W_FREE)(g_device, g_memory);
            g_memory = NULL;
        }
    } else {
        g_memory = NULL;  // PAF's for good
    }
}

// Sony's blue behind the page turns again, as its own setup does it.
void sonysBack(SceInt64 now) {
    if (now < g_nextBack) return;
    g_nextBack = now + 1000000;
    static Surface* blue;  // kept once found (120 x 68): PAF reads it from its file each time it is asked, 12 ms
    paf::Plugin* power = blue ? NULL : paf_<FindFn>(W_FIND)("power_manage_plugin");
    if (power) {
        HashID id;
        sceClibMemset(&id, 0, sizeof(id));
        id.hash = kPowerBlue;
        paf_<GetTextureFn>(W_GET_TEXTURE)(&blue, power, *(const paf::IDParam*)&id);
    }
    if (!blue) {
        if (!g_backSaid) logLine("wallpaper: Sony's blue not found yet, the picture stays until it is");
        g_backSaid = true;
        return;
    }
    paf_<SetBehindFn>(W_SET_BEHIND)(&blue);
    g_shown = false;
}

// The part of its texture the start screen's page is, as SceShell gave it to
// the page turn. All of it when there's no page turn to ask.
void partNow(float* part) {
    if (peelPart(part)) return;
    part[0] = part[1] = 0;
    part[2] = part[3] = 1;
}

bool samePart(const float* a, const float* b) { return !sceClibMemcmp(a, b, 4 * sizeof(float)); }

void showBehind() {
    float part[4];
    partNow(part);
    Surface* show = g_behind;
    PeelFit fit = {0, 0, 1, 1};
    if (!peelPartWhole(part)) {
        const Size& s = *g_size;
        if (g_fitted && !samePart(part, g_part)) {
            // (PAF may hold it still, and lets it go below.)
            paf_<RefFn>(W_RELEASE)(g_fitted);
            g_fitted = NULL;
        }
        if (peelFit(part, s.h, s.bar, &fit)) {
            const float scale[2] = {fit.across, fit.down};
            if (!g_fitted) g_fitted = surfaceOver(s.w + 2 * g_side, fit.rows, g_memory + kPalette + fit.first * lineOf(s, g_side), scale);
            if (g_fitted) show = g_fitted;
        }
        if (show != g_fitted || !samePhotoWide(peelPhotoWide(part), g_wide))
            logLine("wallpaper: the start screen's photo can't be allowed for, the peel's picture is stretched");
    }
    sceClibMemcpy(g_part, part, sizeof(g_part));
    paf_<SetBehindFn>(W_SET_BEHIND)(&show);
    g_shown = true;
    g_nextBack = 0;
    g_backSaid = false;
    const int k = 100000;
    logLine("wallpaper: shown behind the peel (%dx%d, %d wide; the page is %d %d %d %d of its texture, rows from %d, scale %d %d)", g_size->w,
            g_size->h, (int)(g_wide + 0.5f), (int)(part[0] * k), (int)(part[1] * k), (int)(part[2] * k), (int)(part[3] * k), fit.first,
            (int)(fit.across * k), (int)(fit.down * k));
}

// SceShell gives the page turn its photo when that has been read, some time
// after the start screen's setup.
bool partChanged() {
    float part[4];
    partNow(part);
    return !samePart(part, g_part);
}

// The first round of SceShell's loop, with no start screen yet: its picture is
// read now. (settingsLoad is the start screen's.)
void readAhead(SceInt64 now) {
    Settings s;
    settingsRead(s);
    s.wallpaper = settingsPeel(s);
    if (s.wallpaper == WALLPAPER_DEFAULT || !findWallPaf()) return;
    g_want = s.wallpaper;
    g_active = true;
    g_tries = 5;
    g_ahead = now + kAhead;
}

}  // namespace

void wallpaperScreen() {
    g_begun = true;
    g_ahead = 0;
    g_want = settingsWallpaper();
    g_screen = true;
    g_bluePeel = false;
    g_shown = false;  // Sony's setup has just put its own there
    wallpaperPasscodeScreen();
    if (g_want == WALLPAPER_DEFAULT) return;
    if (!findWallPaf()) {
        g_want = WALLPAPER_DEFAULT;
        return;
    }
    // Another photo of Sony's since it was read: made for that one, once nothing has it.
    if (g_behind) {
        const float photo = sonysPhotoWide(), wide = photo > 960 && photo <= 4096 ? photo : 960;
        // Or another of the home screen's was made since. (One made while a start screen is up isn't
        // put there: nothing changes while it is looked at.)
        if (!samePhotoWide(wide, g_wide) || (g_have == WALLPAPER_HOME && g_madeRead != homePictureMade())) g_have = WALLPAPER_DEFAULT;
    }
    g_active = true;
    g_tries = 5;  // a picture can be moved here, or made, after the first start screen
    g_nextTry = 0;
    if (wallpaperPicture() && !peelMoving()) showBehind();
}

void wallpaperGone() {
    g_bluePeel = g_screen && !g_shown;
    g_screen = false;
    g_goneAt = sceKernelGetProcessTimeWide();
}

paf::graph::Surface* wallpaperPicture() {
    return g_behind && g_have == g_want ? g_whole : NULL;
}

paf::graph::Surface* wallpaperAfterPeel() { return g_bluePeel ? NULL : wallpaperPicture(); }

float wallpaperWide() { return g_wide; }

void wallpaperTick() {
    const bool ready = wallpaperPicture() != NULL;
    const SceInt64 now = sceKernelGetProcessTimeWide();
    if (!g_begun) {
        g_begun = true;
        readAhead(now);
    }
    const bool ahead = now < g_ahead;
    // (One that comes during a peel can't be behind it any more, so not under it either.)
    wallpaperPasscodeTick(ahead || (g_screen && !g_shown && peelMoving()) ? NULL : wallpaperAfterPeel());
    if (!g_active) return;  // Default
    if (g_job == JOB_RUNNING) return;
    if (g_job != JOB_NONE) {
        __sync_synchronize();
        const int was = g_job;
        g_job = JOB_NONE;
        if (was == JOB_LOADED) {
            g_lastUsed = now;
            if (!makeSurfaces()) {
                g_tries = 0;
                freeMemory();
            }
            return;  // shown from the next tick
        }
        if (was == JOB_FAILED) {
            g_have = WALLPAPER_DEFAULT;
            g_nextTry = now + 2000000;
        }
    }
    const bool passcode = wallpaperPasscodeShowing();
    // Or a page of Sony's still has it: the rest is counted from when it let go,
    // as the GPU may still be drawing that page's last frame.
    const bool held = g_behind && (holders(g_whole) > 1 || holders(g_behind) > 1 || (g_fitted && holders(g_fitted) > 1));
    if (g_shown || passcode || held || ((g_screen || ahead) && ready)) g_lastUsed = now;
    if (g_shown && !g_screen && now - g_goneAt >= 1000000) sonysBack(now);
    if (g_screen && ready && !peelMoving() && (!g_shown || partChanged())) showBehind();
    if (g_behind) {
        // The passcode screen opens a moment after the peel; then nothing
        // draws it any more, and the GPU has long finished with it.
        const int rest = ready ? 3000000 : 1000000;
        if (g_shown || passcode || now - g_lastUsed < rest || peelMoving()) return;
        freeMemory();
        return;
    }
    if ((g_screen || ahead) && g_want != WALLPAPER_DEFAULT) {
        // The home screen's picture can be made while the start screen is up, when
        // there was none: Settings, which makes it as it's chosen, was stopped
        // before it was done.
        if (g_want == WALLPAPER_HOME && g_madeRead != homePictureMade()) {
            g_madeRead = homePictureMade();
            if (g_tries < 1) g_tries = 1;
            g_nextTry = 0;
        }
        if (g_tries > 0 && now >= g_nextTry && !peelMoving()) {
            g_tries--;
            g_nextTry = now + 2000000;
            g_have = g_want;
            g_madeRead = homePictureMade();
            startJob(g_want == WALLPAPER_OWN ? OWN_PICTURE_FILE : HOME_PICTURE_FILE);
        }
        return;
    }
    g_active = false;
}
