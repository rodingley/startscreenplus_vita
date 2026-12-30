/*
 * "Your Picture": picking the start screen's wallpaper in the Settings app.
 *
 * Sony's Settings app picks the start screen's own picture with scePhotoImportDialog
 * (3.65's Settings app: 0x8111FAA8, and the same code on every firmware from 3.60
 * to 3.74), inside its own process. This opens the same list the same way, so
 * every picture the Photos app knows is there, ones added with Content
 * Manager or as a folder too.
 *
 * The picture is then opened with PAF's Image, the calls Sony's own job makes
 * (0x8111494C), scaled as it's decoded, on a thread of its own; picture_p8.cpp
 * makes the file SceShell shows. Everything PAF uses for it is in a heap of
 * its own, in a memory block allocated here first: PAF's heap stops the app
 * when it can't have its memory, this just says so in the log.
 *
 * PAF makes a picture with a palette whole, at its own size, and Settings is
 * stopped when that is more than there is memory for (2.0: a 1920 x 1080 PNG in
 * 256 colours). So a big PNG is read by big_png.cpp instead, a row at a time.
 *
 * While it works, it does what Sony's own picker does: its thread has the
 * priority of PAF's job threads, which run Sony's (0x81053DA2 in libpaf), the
 * Vita doesn't go to sleep by itself (0x81119878, 0x81119882), and "Please
 * wait..." is shown (0x811122AA) until it's done. An app's threads stop while
 * the app is suspended (the PS button, the start screen) and go on when it's
 * back. Settings closed before it's done: nothing has changed, as on Sony's page.
 *
 * A picture that can't be used is told in Sony's error box, in the words
 * Sony's page has for it (0x81116CA6).
 */
#include <psp2/appmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/photo_import_dialog.h>
#include <taihen.h>

#include <stddef.h>
#include <stdint.h>

#include "big_png.h"
#include "own_picture.h"
#include "picture_p8.h"
#include "picture_page.h"

void logLine(const char* fmt, ...);  // main.cpp
// sysmem_stub.S
extern "C" SceUID ssm_sceKernelAllocMemBlock(const char* name, int type, SceSize size, const void* opt);
extern "C" int ssm_sceKernelFreeMemBlock(SceUID uid);
extern "C" int ssm_sceKernelGetMemBlockBase(SceUID uid, void** base);
extern "C" int sceAppMgrGrowMemory(int size, int unknown);  // not in vitasdk's header
extern "C" int scePowerCancelRequest(void);                  // nor this one

namespace {

#define OWN_PICTURE_NEW OWN_PICTURE_FILE ".new"  // either file's, until it is whole

// ── Sony's functions, looked up when a picture is picked ────────────────────
struct DialogFn {
    const char* module;
    uint32_t lib, nid;
    uintptr_t fn;
};
DialogFn g_dialog[] = {
    {"SceCommonDialog", 0xE537816C, 0x73EE7C9C, 0},  // scePhotoImportDialogInit
    {"SceCommonDialog", 0xE537816C, 0x032206D8, 0},  // scePhotoImportDialogGetStatus
    {"SceCommonDialog", 0xE537816C, 0xD855414C, 0},  // scePhotoImportDialogGetResult
    {"SceCommonDialog", 0xE537816C, 0x7FE5BD77, 0},  // scePhotoImportDialogTerm
};
enum { DLG_INIT, DLG_STATUS, DLG_RESULT, DLG_TERM, DLG_COUNT };
static_assert(sizeof(g_dialog) / sizeof(g_dialog[0]) == DLG_COUNT, "g_dialog and its names");

// Sony's message boxes. Without them there's just no "Please wait...", and an
// error is only in the log.
DialogFn g_box[] = {
    {"SceCommonGuiDialog", 0x4B4AAE97, 0x6CE14F66, 0},  // Dialog::Show
    {"SceCommonGuiDialog", 0x4B4AAE97, 0xBC311DC0, 0},  // Dialog::Close
    {"SceCommonGuiDialog", 0x4B4AAE97, 0x696DB9C9, 0},  // Dialog::Dialog
    {"SceCommonGuiDialog", 0x4B4AAE97, 0x20B141F1, 0},  // ErrorDialog::Show
};
enum { BOX_SHOW, BOX_CLOSE, BOX_MAKE, BOX_ERROR };
const uint32_t kBusyBox = 0x2A68B4A4;     // Param::s_dialogTextSmallBusy, a variable
const uint32_t kPleaseWait = 0x632B6733;  // msg_wait, in PAF's common resource

// What was wrong, as Sony's own job numbers it (0x811157D4), and its words, in
// theme_settings_plugin and PAF's common resource. Any other error has the
// last ones, with its number.
enum : uint32_t {
    WRONG_KIND = 0x80103511,
    WRONG_DATA = 0x80103512,
    WRONG_MEMORY = 0x80103513,
    WRONG_OTHER = 0x80103514,
};
const uint32_t kWrongKind = 0x37B4D36A;    // This file is not compatible with this system.
const uint32_t kWrongData = 0xC8FAD0B6;    // The file is corrupt.
const uint32_t kWrongMemory = 0x07E31811;  // System memory is low.
const uint32_t kWrongOther = 0xC51AA4A4;   // msg_error_occurred: An error has occurred.

struct PafFn {
    const char* name;
    uint32_t lib, nid;
    uintptr_t fn;
};
PafFn g_paf[] = {
    {"MainThreadCallList::Register", 0x3C1965CD, 0x6735B503, 0},
    {"MainThreadCallList::Unregister", 0x3C1965CD, 0x4A8115D5, 0},
    {"HeapAllocator::HeapAllocator", 0x3D643CE8, 0xA2B0BF4D, 0},  // ScePafMisc
    {"HeapAllocator::~HeapAllocator", 0x3D643CE8, 0x25238A3A, 0},
    {"Image::Open", 0x3D643CE8, 0xFAA808C2, 0},
    {"Image::GetMode", 0x3D643CE8, 0x147115CE, 0},
    {"Image::GetOriginalExtent", 0x3D643CE8, 0xF262A130, 0},
    {"Image::GetExtent", 0x3D643CE8, 0xEBEBC3F0, 0},
    {"Image::GetMemPitch", 0x3D643CE8, 0x63963609, 0},
    {"Image::SetDecExtent", 0x3D643CE8, 0x1E66D069, 0},
    {"Image::ConvertMode", 0x3D643CE8, 0x29E8BCA7, 0},
    {"Image::ToBuffer", 0x3D643CE8, 0x502BC2CF, 0},
    {"::operator delete", 0xA7D28DAE, 0x1B77082E, 0},  // ScePafStdc
    {"Plugin::Find", 0x4D9A9DD0, 0x004D98CC, 0},
    {"Plugin::GetString", 0x4D9A9DD0, 0x19CEFDA7, 0},
    {"paf::(the last error with a file)", 0x3D643CE8, 0xE9A4171E, 0},
};
enum {
    CALLS_ADD, CALLS_REMOVE, HEAP_MAKE, HEAP_END, IMG_OPEN, IMG_MODE, IMG_ORIGINAL, IMG_EXTENT, IMG_PITCH,
    IMG_SET_DEC, IMG_CONVERT, IMG_BUFFER, PAF_DELETE, PLUGIN_FIND, PLUGIN_STRING, LAST_ERROR, PAF_COUNT
};
static_assert(sizeof(g_paf) / sizeof(g_paf[0]) == PAF_COUNT, "g_paf and its names");

bool there(const char* name, uint32_t nid, int rc, uintptr_t& at) {
    if (rc >= 0 && at) return true;
    at = 0;
    logLine("own picture: %s 0x%08X isn't there (0x%08X)", name, (unsigned)nid, (unsigned)rc);
    return false;
}

bool findAll() {
    for (int i = 0; i < DLG_COUNT; i++) {
        DialogFn& d = g_dialog[i];
        if (!d.fn && !there(d.module, d.nid, taiGetModuleExportFunc(d.module, d.lib, d.nid, &d.fn), d.fn)) return false;
    }
    for (int i = 0; i < PAF_COUNT; i++) {
        PafFn& f = g_paf[i];
        if (!f.fn && !there(f.name, f.nid, taiGetModuleExportFunc("ScePaf", f.lib, f.nid, &f.fn), f.fn)) return false;
    }
    return true;
}

template <typename F>
F dialog(int i) {
    return (F)g_dialog[i].fn;
}
template <typename F>
F paf(int i) {
    return (F)g_paf[i].fn;
}

// ── PAF's types, as those functions use them ────────────────────────────────
struct Extent {
    int width, height;
};
struct Buffer {
    uint8_t* data;
    uint32_t size;
};
struct Counter {
    void* object;
    int strong, weak;
    void (*remove)(void* object);
};
struct Image {  // a SharedPtr<Image>
    void* object;
    Counter* counter;
};
// ImageMode_RGBA8888: red first in memory (PAF's screen format for it is
// GXM's U8U8U8U8_ABGR, whose lowest byte is red).
const int kRgba = 4;
const int kSmooth = 8;  // the scaling Sony's job asks for
const int kHeapObject = 0x60;

void letGo(Image& i) {
    Counter* const c = i.counter;
    i.object = NULL;
    i.counter = NULL;
    if (!c || __atomic_fetch_sub(&c->strong, 1, __ATOMIC_SEQ_CST) != 1) return;
    c->remove(c->object);
    if (__atomic_fetch_sub(&c->weak, 1, __ATOMIC_SEQ_CST) == 1) paf<void (*)(void*)>(PAF_DELETE)(c);
}

struct Block {
    SceUID uid;
    void* base;
};

bool allocate(Block& b, const char* name, int size) {
    b.base = NULL;
    b.uid = ssm_sceKernelAllocMemBlock(name, 0x0C20D060 /* USER_RW */, (size + 0xFFF) & ~0xFFF, NULL);
    if (b.uid >= 0 && ssm_sceKernelGetMemBlockBase(b.uid, &b.base) >= 0 && b.base) return true;
    if (b.uid >= 0) ssm_sceKernelFreeMemBlock(b.uid);
    b.base = NULL;
    return false;
}

void release(Block& b) {
    if (b.base) ssm_sceKernelFreeMemBlock(b.uid);
    b.base = NULL;
}

// Sony's page asks for 8 MB more for the app, once as long as Settings runs
// (0x8111411A), when a photo has been picked. Here before Sony's list opens: the list is
// read into Settings, which has next to nothing left with this plugin's page open, and
// PAF stops the app when it can't have its memory. Both pages use the same 8 MB
// (own_picture.h): each gives back what it took of it once its photo is made (Sony's: 0x811158D2).
PhotoMemory g_photoMemory;
struct FreeMemory {
    int size, user, gpu, phycont;
};
extern "C" int ssm_sceKernelGetFreeMemorySize(FreeMemory* info);
int memoryLeft() {  // KB
    FreeMemory left = {sizeof(left), 0, 0, 0};
    return ssm_sceKernelGetFreeMemorySize(&left) < 0 ? -1 : left.user / 1024;
}
int moreMemory() {
    if (g_photoMemory.there()) return 0;
    const int before = memoryLeft(), rc = g_photoMemory.have([] { return sceAppMgrGrowMemory(kPhotoMemory, 1); });
    logLine("own picture: 8 MB more for Sony's list: 0x%08X, %d KB left, %d before", (unsigned)rc, memoryLeft(), before);
    return rc;
}

// ── The picture that was picked ─────────────────────────────────────────────
const int kInfoSize = 0x570;  // what Sony's Settings app gives it
union {
    uint32_t align[kInfoSize / 4];
    struct {
        char path[0x528];
        int type;         // 6: a pair of pictures for 3D (MPO)
        int orientation;  // the photo's EXIF one
    } s;
} g_info;
ScePhotoImportDialogParam g_param;

enum { IDLE, WAITING, OPEN, WORKING, SAVED, NOT_SAVED };
int g_state;
int g_ticks;
int g_boxShown = -1;
uint32_t g_wrong;  // why there is no picture: WRONG_* or Sony's own error
void (*g_done)(OwnPictureResult, void*);
void* g_doneArg;

int state() { return __atomic_load_n(&g_state, __ATOMIC_ACQUIRE); }
void setState(int s) { __atomic_store_n(&g_state, s, __ATOMIC_RELEASE); }

// A new file first, then in the old one's place.
bool save(const char* path, const uint8_t* data, int size) {
    sceIoMkdir("ur0:data", 0777);
    sceIoMkdir(PICTURE_DIR, 0777);
    const SceUID fd = sceIoOpen(OWN_PICTURE_NEW, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    int rc = fd;
    if (fd >= 0) {
        int at = 0;
        while (at < size) {
            rc = sceIoWrite(fd, data + at, size - at > 65536 ? 65536 : size - at);
            if (rc <= 0) break;
            at += rc;
        }
        // On the storage itself before the old one goes, as Sony's is (0x1157D4 in Settings).
        const int synced = at == size ? sceIoSyncByFd(fd, 0) : 0;
        const int closed = sceIoClose(fd);
        if (at == size) rc = synced < 0 ? synced : closed;
        else if (rc >= 0) rc = -1;
        if (rc >= 0) {
            // The picture before's whole one goes only now: until here nothing of it has.
            if (!sceClibStrcmp(path, OWN_PICTURE_FILE)) sceIoRemove(OWN_PICTURE_WHOLE_FILE);
            sceIoRemove(path);
            rc = sceIoRename(OWN_PICTURE_NEW, path);
        }
        if (rc < 0) sceIoRemove(OWN_PICTURE_NEW);
    }
    if (rc < 0) logLine("own picture: not saved (0x%08X)", (unsigned)rc);
    return rc >= 0;
}

// Both files of the picture. in: all of it, w x h before it was made smaller.
bool makeFiles(const RgbaPicture& in, int w, int h, uint8_t* out, void* work) {
    const bool turned = in.orientation >= 5 && in.orientation <= 8;
    const int shown = turned ? wholeWidth(h, w) : wholeWidth(w, h);
    const SceInt64 from = sceKernelGetProcessTimeWide();
    if (!makeOwnPicture(in, out, work)) {
        logLine("own picture: not made");
        return false;
    }
    if (!save(OWN_PICTURE_FILE, out, kOwnPictureSize)) return false;
    // Without this one the picture is still shown, only a little bigger than Sony's.
    const bool whole = shown && makeOwnPicture(in, out, work, shown) && save(OWN_PICTURE_WHOLE_FILE, out, kOwnPictureSize);
    logLine("own picture: made from %d x %d (of %d x %d), %d wide when whole%s, in %d ms", in.width, in.height, w, h, shown,
            shown && !whole ? ": not made" : "", (int)((sceKernelGetProcessTimeWide() - from) / 1000));
    return true;
}

// What PAF found wrong with the picture, as Sony's job takes it.
uint32_t wrongWithIt() {
    const uint32_t e = paf<uint32_t (*)()>(LAST_ERROR)();
    logLine("own picture: PAF says 0x%08X", (unsigned)e);
    return e == 0x80AF5500 ? WRONG_KIND : e == 0x80AF5501 ? WRONG_DATA : e == 0x80AF5507 ? WRONG_MEMORY : WRONG_OTHER;
}

// The picture's pixels made into its files, in out. heap is a PAF HeapAllocator.
bool decode(void* heap, int64_t heapSize, uint8_t* out, void* work) {
    typedef void (*OpenFn)(Image*, const char*, void*, int, int64_t, uint32_t);
    typedef void (*ExtentFn)(Extent*, const void*);
    Image image = {NULL, NULL};
    paf<OpenFn>(IMG_OPEN)(&image, g_info.s.path, heap, 0, 0, 0);
    if (!image.object) {
        logLine("own picture: can't be opened: %s", g_info.s.path);
        g_wrong = wrongWithIt();
        letGo(image);
        return false;
    }
    Extent whole = {0, 0}, want = {0, 0};
    paf<ExtentFn>(IMG_ORIGINAL)(&whole, image.object);
    const int mode = paf<int (*)(const void*)>(IMG_MODE)(image.object);
    ownPictureDecodeSize(whole.width, whole.height, g_info.s.orientation, &want.width, &want.height);
    bool ok = false;
    // What it takes made whole: its own pixels and four bytes for each.
    if (mode != kRgba && (int64_t)whole.width * whole.height * 5 > heapSize * 3 / 4) {
        logLine("own picture: too big to be made whole: %d x %d, mode %d", whole.width, whole.height, mode);
        g_wrong = WRONG_MEMORY;
    } else if (whole.width > 0 && whole.height > 0) {
        if (mode != kRgba) {
            Image rgba = {NULL, NULL};
            paf<void (*)(Image*, void*, int, int)>(IMG_CONVERT)(&rgba, image.object, kRgba, 0);
            letGo(image);
            image = rgba;
        }
        // A size PAF hasn't the memory for gives nothing, then a smaller one is
        // tried. A picture made from a palette (converted above) is all or none.
        Buffer b = {NULL, 0};
        while (image.object) {
            const bool scaled = mode == kRgba && (want.width != whole.width || want.height != whole.height);
            // Not every kind can be scaled as it's decoded; then it's all of it.
            if (scaled) paf<int (*)(void*, const Extent*, int)>(IMG_SET_DEC)(image.object, &want, kSmooth);
            paf<void (*)(Buffer*, void*, int)>(IMG_BUFFER)(&b, image.object, 1);
            if (b.data || mode != kRgba) break;
            logLine("own picture: no memory for it at %d x %d", want.width, want.height);
            if (!ownPictureSmallerSize(whole.width, whole.height, &want.width, &want.height)) break;
        }
        if (b.data) {
            Extent is = {0, 0};
            paf<ExtentFn>(IMG_EXTENT)(&is, image.object);
            const uint32_t pitch = paf<uint32_t (*)(const void*, uint32_t)>(IMG_PITCH)(image.object, 0);
            const bool sane = is.width > 0 && is.height > 0 && is.width <= 16384 && is.height <= 16384 &&
                              pitch >= (uint32_t)is.width * 4 && pitch <= 16384 * 4 &&
                              (uint64_t)pitch * is.height <= b.size;
            if (!sane)
                logLine("own picture: decoded at %d x %d, %u bytes a row, %u bytes: not as expected", is.width, is.height,
                        (unsigned)pitch, (unsigned)b.size);
            const RgbaPicture p = {b.data, is.width, is.height, (int)pitch, g_info.s.orientation};
            ok = sane && makeFiles(p, whole.width, whole.height, out, work);
        } else {
            logLine("own picture: can't be decoded: %d x %d, mode %d, orientation %d, type %d", whole.width, whole.height, mode,
                    g_info.s.orientation, g_info.s.type);
            g_wrong = wrongWithIt();
        }
    }
    letGo(image);
    return ok;
}

// ── A big PNG ───────────────────────────────────────────────────────────────
int readFile(void* fd, uint32_t at, void* to, uint32_t n) { return sceIoPread(*(const SceUID*)fd, to, n, at); }

// Pixels from which big_png.cpp reads it: as many PAF still makes with ease.
const int kBigPng = 1000000;

// 1 made, 0 not one of those (PAF's then), under 0 it is one and wasn't made.
int makeBigPng(uint8_t* out, void* work) {
    if (g_info.s.orientation > 1) return 0;
    SceUID fd = sceIoOpen(g_info.s.path, SCE_O_RDONLY, 0);
    if (fd < 0) return 0;
    const PngFile file = {readFile, &fd};
    int w = 0, h = 0, made = 0;
    if (bigPngSize(file, &w, &h) && w >= kBigPngW && h >= kBigPngH && (int64_t)w * h > kBigPng) {
        Block b;
        if (allocate(b, "StartScreenPlusPng", kBigPngSize + kBigPngWork)) {
            uint8_t* const pixels = (uint8_t*)b.base;
            made = bigPngRead(file, pixels, pixels + kBigPngSize) ? 1 : -1;
            int atW, atH;
            bigPngAt(w, h, &atW, &atH);
            const RgbaPicture p = {pixels, atW, atH, atW * 4, 1};
            if (made < 0) g_wrong = WRONG_DATA;
            else if (!makeFiles(p, w, h, out, work)) made = -1;
            release(b);
        } else {
            made = -1;
            g_wrong = WRONG_MEMORY;
            logLine("own picture: no memory for the PNG (0x%08X)", (unsigned)b.uid);
        }
        logLine("own picture: PNG of %d x %d read a row at a time: %s", w, h, made > 0 ? "made" : "not made");
    }
    sceIoClose(fd);
    return made;
}

bool makeFile() {
    Block own, heap;
    g_wrong = WRONG_OTHER;
    if (!allocate(own, "StartScreenPlusPicture", kOwnPictureSize + kPictureWork)) {
        g_wrong = WRONG_MEMORY;
        logLine("own picture: no memory (0x%08X)", (unsigned)own.uid);
        return false;
    }
    // Where the Photos app's own pictures are read through.
    char mount[16];
    sceClibMemset(mount, 0, sizeof(mount));
    const int mounted = sceAppMgrAppDataMount(100, mount);
    if (mounted < 0) logLine("own picture: photos not mounted (0x%08X)", (unsigned)mounted);
    const int png = makeBigPng((uint8_t*)own.base, (uint8_t*)own.base + kOwnPictureSize);
    if (png) {
        if (mounted >= 0) sceAppMgrUmount(mount);
        release(own);
        return png > 0;
    }
    // Sony's job has 10 MB.
    static const int kSizes[] = {10 << 20, 8 << 20, 6 << 20};
    int size = 0;
    for (int i = 0; i < 3 && !size; i++)
        if (allocate(heap, "StartScreenPlusDecode", kSizes[i])) size = kSizes[i];
    bool ok = false;
    if (size) {
        uint32_t object[kHeapObject / 4];
        sceClibMemset(object, 0, sizeof(object));
        paf<void (*)(void*, void*, uint32_t, const char*, const void*)>(HEAP_MAKE)(object, heap.base, size,
                                                                                   "StartScreenPlusDecode", NULL);
        ok = decode(object, size, (uint8_t*)own.base, (uint8_t*)own.base + kOwnPictureSize);
        paf<void (*)(void*)>(HEAP_END)(object);
        release(heap);
    } else {
        logLine("own picture: no memory to decode it (0x%08X)", (unsigned)heap.uid);
        g_wrong = WRONG_MEMORY;
    }
    if (mounted >= 0) sceAppMgrUmount(mount);
    release(own);
    return ok;
}

int workThread(SceSize, void*) {
    const bool ok = makeFile();
    logLine("own picture: %s", ok ? "saved" : "failed");
    setState(ok ? SAVED : NOT_SAVED);
    return sceKernelExitDeleteThread(0);
}

// ── On the UI thread ────────────────────────────────────────────────────────
void tick(void* arg);
void startWork();
void workDone(OwnPictureResult result);

// A variable another module exports: taiHEN only looks up functions.
const void* exportedVariable(const char* module, uint32_t lib, uint32_t nid) {
    struct Exports {
        uint8_t size, unknown;
        uint16_t version, flags, functions, variables, unknown2;
        uint32_t unknown3, lib;
        const char* name;
        const uint32_t* nids;
        void* const* entries;
    };
    tai_module_info_t ti;
    sceClibMemset(&ti, 0, sizeof(ti));
    ti.size = sizeof(ti);
    if (taiGetModuleInfo(module, &ti) < 0) return NULL;
    for (uintptr_t at = ti.exports_start; at + sizeof(Exports) <= ti.exports_end;) {
        const Exports* const e = (const Exports*)at;
        if (e->size < sizeof(Exports)) break;
        if (e->lib == lib)
            for (int i = e->functions; i < e->functions + e->variables; i++)
                if (e->nids[i] == nid) return e->entries[i];
        at += e->size;
    }
    return NULL;
}

void boxPressed(int, int, void*) {}  // it has no buttons

struct WStr {  // a paf::wstring's layout; Sony only reads it
    const wchar_t* text;
    unsigned length;
    int allocator;
};

bool findBox() {
    bool found = true;
    for (unsigned i = 0; i < sizeof(g_box) / sizeof(g_box[0]); i++) {
        DialogFn& d = g_box[i];
        if (!d.fn && !there(d.module, d.nid, taiGetModuleExportFunc(d.module, d.lib, d.nid, &d.fn), d.fn)) found = false;
    }
    return found;
}

// One of Sony's own texts, in the system language: its text is NULL when
// Theme & Background isn't there any more.
WStr sonysText(void* plugin, uint32_t which) {
    struct {  // a paf::IDParam's
        WStr name;
        uint32_t hash;
    } const id = {{L"", 0, 0}, which};
    WStr s = {plugin ? paf<const wchar_t* (*)(void*, const void*)>(PLUGIN_STRING)(plugin, &id) : NULL, 0, 0};
    while (s.text && s.text[s.length]) s.length++;
    return s;
}

void* themePlugin() { return paf<void* (*)(const char*)>(PLUGIN_FIND)("theme_settings_plugin"); }

void showBusy() {
    const bool found = findBox();
    const void* const kind = exportedVariable("SceCommonGuiDialog", 0x4B4AAE97, kBusyBox);
    void* const plugin = themePlugin();
    const WStr message = sonysText(plugin, kPleaseWait);
    if (found && kind && message.text) {
        const WStr title = {L"", 0, 0};
        g_boxShown = ((int (*)(void*, const WStr*, const WStr*, const void*, void (*)(int, int, void*), void*))
                          g_box[BOX_SHOW].fn)(plugin, &title, &message, kind, boxPressed, NULL);
    }
    if (g_boxShown < 0) logLine("own picture: \"Please wait\" not shown (%d)", g_boxShown);
}

void hideBusy() {
    if (g_boxShown >= 0) ((int (*)(int))g_box[BOX_CLOSE].fn)(g_boxShown);
    g_boxShown = -1;
}

// What Sony's error box is made from (its own fields: Dialog::Dialog fills the
// first ones), as Sony's Settings app fills it in (0x811129EC).
struct alignas(16) ErrorBox {
    uint8_t dialog[0x44];
    uint32_t error;
    int unknown1;
    int app;       // -2: this one
    int unknown2;  // 2
    int code[2];   // 1 and 2: the error's number is shown, 0 and 0: it isn't
    int unknown3;
    WStr message;
    int none1[4];
    WStr more;
    int none2[8];
    uint8_t unknown4, ok, unknown5, unknown6;  // ok: 1, a button to close it
    int none3[3];
    void* listener[2];  // none: the box closes by itself
};
static_assert(offsetof(ErrorBox, error) == 0x44, "ErrorBox");
static_assert(offsetof(ErrorBox, app) == 0x4C, "ErrorBox");
static_assert(offsetof(ErrorBox, unknown2) == 0x50, "ErrorBox");
static_assert(offsetof(ErrorBox, code) == 0x54, "ErrorBox");
static_assert(offsetof(ErrorBox, message) == 0x60, "ErrorBox");
static_assert(offsetof(ErrorBox, more) == 0x7C, "ErrorBox");
static_assert(offsetof(ErrorBox, ok) == 0xA9, "ErrorBox");
static_assert(offsetof(ErrorBox, listener) == 0xB8, "ErrorBox");

// g_wrong, as Sony's page says it: these three in words alone, any other with
// its number.
void showWrong() {
    const uint32_t e = g_wrong;
    const uint32_t text = e == WRONG_KIND     ? kWrongKind
                          : e == WRONG_DATA   ? kWrongData
                          : e == WRONG_MEMORY ? kWrongMemory
                                              : kWrongOther;
    int shown = -1;
    ErrorBox box;
    sceClibMemset(&box, 0, sizeof(box));
    box.message = sonysText(themePlugin(), text);
    if (findBox() && box.message.text) {
        ((void (*)(void*))g_box[BOX_MAKE].fn)(&box);
        box.error = e;
        box.app = -2;
        box.unknown2 = 2;
        if (text == kWrongOther) box.code[0] = 1, box.code[1] = 2;
        box.more.text = L"";
        box.ok = 1;
        shown = ((int (*)(void*))g_box[BOX_ERROR].fn)(&box);
    }
    logLine("own picture: error 0x%08X %s (%d)", (unsigned)e, shown >= 0 ? "shown" : "not shown", shown);
}

void finish(OwnPictureResult result) {
    if (result == OWN_PICTURE_FAILED) showWrong();
    paf<void (*)(void (*)(void*), void*)>(CALLS_REMOVE)(tick, NULL);
    void (*const done)(OwnPictureResult, void*) = g_done;
    void* const arg = g_doneArg;
    setState(IDLE);
    done(result, arg);
}

void failed(uint32_t wrong) {
    g_wrong = wrong;
    finish(OWN_PICTURE_FAILED);
}

void openList() {
    if (moreMemory() < 0) return failed(WRONG_MEMORY);  // as Sony's page then
    sceClibMemset(&g_info, 0, sizeof(g_info));
    scePhotoImportDialogParamInit(&g_param);
    // As Sony's Settings app sets them.
    g_param.unk_0x50 = 0;
    g_param.unk_0x54 = 7;
    g_param.unk_0x58 = 1;
    g_param.unk_0x5C = &g_info;
    const int rc = dialog<int (*)(ScePhotoImportDialogParam*)>(DLG_INIT)(&g_param);
    if (rc < 0) {
        logLine("own picture: the list didn't open (0x%08X)", (unsigned)rc);
        return failed(rc);
    }
    g_ticks = 0;
    setState(OPEN);
}

void listClosed() {
    ScePhotoImportDialogResult r;
    sceClibMemset(&r, 0, sizeof(r));
    const int got = dialog<int (*)(ScePhotoImportDialogResult*)>(DLG_RESULT)(&r);
    const int ended = dialog<int (*)()>(DLG_TERM)();
    g_info.s.path[sizeof(g_info.s.path) - 1] = 0;
    if (got < 0 || ended < 0)
        logLine("own picture: list closed (0x%08X 0x%08X), result %d", (unsigned)got, (unsigned)ended, (int)r.result);
    if (got < 0) return failed(got);
    if (r.result != 0 || !g_info.s.path[0]) return finish(OWN_PICTURE_CANCELLED);
    startWork();
}

void startWork() {
    setState(WORKING);
    showBusy();
    sceKernelPowerLock(SCE_KERNEL_POWER_TICK_DEFAULT);
    // PAF's job threads' priority: 20 below the app's own.
    SceUID t = sceKernelCreateThread("StartScreenPlusPicture", workThread, 0x10000114, 0x40000, 0, 0, NULL);
    if (t < 0) t = sceKernelCreateThread("StartScreenPlusPicture", workThread, 0x10000100, 0x40000, 0, 0, NULL);
    const int rc = t < 0 ? t : sceKernelStartThread(t, 0, NULL);
    if (rc >= 0) return;
    if (t >= 0) sceKernelDeleteThread(t);
    logLine("own picture: no thread (0x%08X)", (unsigned)rc);
    g_wrong = WRONG_OTHER;
    workDone(OWN_PICTURE_FAILED);
}

void workDone(OwnPictureResult result) {
    scePowerCancelRequest();
    sceKernelPowerUnlock(SCE_KERNEL_POWER_TICK_DEFAULT);
    hideBusy();
    finish(result);
}

// Every frame while a picture is being picked.
void tick(void*) {
    switch (state()) {
        case WAITING:
            // (The page's own pictures are left first: their working memory is given back.)
            if (--g_ticks < 0 && (picturePageStill() || g_ticks < -300)) openList();
            break;
        case OPEN: {
            const int s = dialog<int (*)()>(DLG_STATUS)();
            if (s == SCE_COMMON_DIALOG_STATUS_RUNNING) {
                g_ticks = 0;
            } else if (s == SCE_COMMON_DIALOG_STATUS_FINISHED) {
                listClosed();
            } else if (++g_ticks >= 120) {
                logLine("own picture: the list has gone (0x%08X)", (unsigned)s);
                failed(WRONG_OTHER);
            }
            break;
        }
        case SAVED: workDone(OWN_PICTURE_DONE); break;
        case NOT_SAVED: workDone(OWN_PICTURE_FAILED); break;
    }
}

}  // namespace

bool ownPicturePicking() { return state() != IDLE; }
bool ownPicturePick(int frames, void (*done)(OwnPictureResult result, void* arg), void* arg) {
    int idle = IDLE;
    if (!done || !__atomic_compare_exchange_n(&g_state, &idle, WORKING, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
        return false;
    if (!findAll()) {
        setState(IDLE);
        return false;
    }
    g_ticks = frames;
    g_done = done;
    g_doneArg = arg;
    setState(WAITING);
    paf<void (*)(void (*)(void*), void*)>(CALLS_ADD)(tick, NULL);
    return true;
}

int sonysPhotoMemory(int (*ask)(int, int), int size, int unknown) {
    if (size != kPhotoMemory) return ask(size, unknown);
    const bool there = g_photoMemory.there();
    const int before = memoryLeft(), rc = g_photoMemory.have([=] { return ask(size, unknown); });
    logLine("own picture: Sony's page asks for its 8 MB: %s (0x%08X), %d KB left, %d before", there ? "there already" : "new", (unsigned)rc,
            memoryLeft(), before);
    return rc;
}

void sonysWait(bool on) {
    if (state() != IDLE || !findAll()) return;  // (a photo's own box)
    if (!on) hideBusy();
    else if (g_boxShown < 0) showBusy();
}
void sonysError(int code) {
    if (state() != IDLE || !findAll()) return;
    g_wrong = (uint32_t)code;
    showWrong();
}

bool ownPictureThere() {
    SceIoStat st;
    sceClibMemset(&st, 0, sizeof(st));
    return sceIoGetstat(OWN_PICTURE_FILE, &st) >= 0 && st.st_size == kOwnPictureSize;
}
