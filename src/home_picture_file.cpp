/*
 * Start Screen Plus: the file of a home page's picture (home_picture_file.h).
 *
 * The page's row in app.db says which picture (home_picture_read.cpp), its own
 * or the wave Sony draws there (home_wave.cpp), as a still. HOME_PICTURE_FROM
 * says in a line what the file was made from: the same line, the same file.
 *
 * SceShell and the Settings app can both be at it, and an app stops wherever it
 * is when the start screen comes up. So each writes a file of its own, and puts
 * it in place in steps that leave, wherever they stop or meet the other's,
 * either a file with its own line or none (then it's made again): both are
 * removed, the line first; the line is written, only if there is none; the
 * file gets its name, only if there is none; and with another's line there by
 * then, both go. tests/home_picture runs the two against each other.
 *
 * SceShell keeps the last few it had in place (HOME_KEPT), so going back to one is a rename.
 * It takes the line first, so the file is that line's unless another's line is there after:
 * then it isn't kept.
 */

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include "home_picture_file.h"

void logLine(const char* fmt, ...);
extern "C" SceUID ssm_sceKernelAllocMemBlock(const char* name, int type, SceSize size, const void* opt);
extern "C" int ssm_sceKernelFreeMemBlock(SceUID uid);
extern "C" int ssm_sceKernelGetMemBlockBase(SceUID uid, void** base);

namespace {

const int kMemUserRw = 0x0C20D060, kMemVideoRw = 0x09408060;
const char kAppDb[] = "ur0:shell/db/app.db";
const char kFrom[] = HOME_PICTURE_FROM;
const int kPagesMost = 10;  // of the home screen

void makeFolder() {
    sceIoMkdir("ur0:data", 0777);
    sceIoMkdir(PICTURE_DIR, 0777);
}

struct File {
    SceUID fd;
};
int readAt(void* c, uint32_t at, void* to, uint32_t n) { return sceIoPread(((File*)c)->fd, to, n, at); }

// Rows are written together, 16 KB at a time.
const uint32_t kGather = 16384;
struct Gather {
    SceUID fd;
    uint8_t* buf;
    uint32_t from, n;
    int flush() {
        const uint32_t want = n;
        n = 0;
        return !want || sceIoPwrite(fd, buf, want, from) == (int)want ? 0 : -1;
    }
};
int writeAt(void* c, uint32_t at, const void* p, uint32_t n) {
    Gather& g = *(Gather*)c;
    if (g.n && (at != g.from + g.n || g.n + n > kGather) && g.flush() < 0) return -1;
    if (n > kGather) return -1;
    if (!g.n) g.from = at;
    sceClibMemcpy(g.buf + g.n, p, n);
    g.n += n;
    return (int)n;
}
int readBack(void* c, uint32_t at, void* to, uint32_t n) {
    Gather& g = *(Gather*)c;
    // Only what is still gathered and asked for goes out first.
    if (g.n && at + n > g.from && at < g.from + g.n && g.flush() < 0) return -1;
    return sceIoPread(g.fd, to, n, at);
}

struct Going {
    const HomeMaker* who;
    int rows;
};
int keepGoing(void* c) {
    Going& g = *(Going*)c;
    if (!g.who->wanted()) return -1;
    if (!(++g.rows & 7)) sceKernelDelayThread(1000);
    return 0;
}

struct Block {
    SceUID uid;
    uint8_t* base;
    explicit Block(uint32_t n) : uid(-1), base(NULL) {
        uid = ssm_sceKernelAllocMemBlock("StartScreenPlusHome", kMemUserRw, (n + 0xFFF) & ~0xFFFu, NULL);
        // SceShell can be short of main memory where it isn't of the GPU's (slower).
        if (uid < 0) uid = ssm_sceKernelAllocMemBlock("StartScreenPlusHome", kMemVideoRw, (n + 0x3FFFF) & ~0x3FFFFu, NULL);
        if (uid >= 0 && ssm_sceKernelGetMemBlockBase(uid, (void**)&base) < 0) base = NULL;
    }
    ~Block() {
        if (uid >= 0) ssm_sceKernelFreeMemBlock(uid);
    }
};

// ── The line ────────────────────────────────────────────────────────────────
// What the file is made from, what the line was before, and what it is now.
char g_line[kHomeLine], g_had[kHomeLine], g_now[kHomeLine];
// After the line when no file could be made from it.
const char kNone[] = "\nnone";

// It begins with 1, or for a picture with 2: those are made by the photos' converter
// since 2.1 (or go in as they are), and one made before is made again.
// The Vita copies the pictures of a PlayStation Store theme there each time that is put on,
// under the same names: their date says nothing, what is in them does (32 pieces of it, the
// last bytes too, where a PNG has its check).
const char kCopied[] = "ur0:shell/theme/";
bool sumOf(const char* path, uint32_t size, uint32_t* sum) {
    const int kPieces = 32, kPiece = 512;
    uint8_t piece[kPiece];
    const SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) return false;
    uint32_t h = 2166136261u;
    bool ok = true;
    for (int i = 0; ok && i < kPieces; i++) {
        const uint32_t at = size > (uint32_t)kPiece ? (uint32_t)((uint64_t)(size - kPiece) * i / (kPieces - 1)) : 0;
        const int n = sceIoPread(fd, piece, kPiece, at);
        ok = n > 0;
        for (int k = 0; k < n; k++) h = (h ^ piece[k]) * 16777619u;
    }
    sceIoClose(fd);
    *sum = h;
    return ok;
}

// False when the picture isn't there (its card not in, or not yet).
bool describe(const HomePage& p, char* line) {
    sceClibMemset(line, 0, kHomeLine);
    if (!p.path[0]) {
        if (p.wave < 0) sceClibSnprintf(line, kHomeLine, "1 no picture");
        else sceClibSnprintf(line, kHomeLine, "1 wave %d", p.wave);
        return true;
    }
    SceIoStat st;
    sceClibMemset(&st, 0, sizeof(st));
    if (sceIoGetstat(p.path, &st) < 0) return false;
    const SceDateTime& t = st.st_mtime;
    sceClibSnprintf(line, kHomeLine, "2 %s %dx%d %u bytes %04d-%02d-%02d %02d:%02d:%02d", p.path, p.imageWidth,
                    p.imageHeight, (unsigned)st.st_size, t.year, t.month, t.day, t.hour, t.minute, t.second);
    if (sceClibStrncmp(p.path, kCopied, sizeof(kCopied) - 1)) return true;
    static char dated[kHomeLine];  // read once for each copy
    static uint32_t sum;
    if (sceClibStrncmp(dated, line, kHomeLine)) {
        if (!sumOf(p.path, (uint32_t)st.st_size, &sum)) return dated[0] = 0, false;
        sceClibMemcpy(dated, line, kHomeLine);
    }
    sceClibMemset(line, 0, kHomeLine);
    sceClibSnprintf(line, kHomeLine, "2 %s %dx%d %u bytes, sum %08X", p.path, p.imageWidth, p.imageHeight, (unsigned)st.st_size, (unsigned)sum);
    return true;
}
void readLine(const char* path, char* to, SceSize size) {
    sceClibMemset(to, 0, size);
    const SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) return;
    sceIoRead(fd, to, size - 1);
    sceIoClose(fd);
}
// Whether what the line says is there was made from what "from" says.
bool madeFrom(const char* from, const char* line) {
    const unsigned n = sceClibStrnlen(from, kHomeLine);
    if (sceClibStrncmp(line, from, n)) return false;
    if (!sceClibStrncmp(line + n, kNone, sizeof(kNone))) return true;
    // The file itself, whole: it can have been deleted, or lost with a card.
    SceIoStat st;
    sceClibMemset(&st, 0, sizeof(st));
    return !line[n] && sceIoGetstat(HOME_PICTURE_FILE, &st) >= 0 && st.st_size == (SceOff)kHomeFileSize;
}
// Whether a line is of that page's picture, whenever it was made.
bool lineOf(const char* line, const HomePage& p) {
    static char start[sizeof(p.path) + 16];
    if (p.path[0]) sceClibSnprintf(start, sizeof(start), "1 %s ", p.path);
    else sceClibSnprintf(start, sizeof(start), "1 wave %d", p.wave);
    const int n = (int)sceClibStrnlen(start, sizeof(start));
    return line[0] && !sceClibStrncmp(line + 1, start + 1, n - 1) && (p.path[0] || !line[n]);
}

// ── The file ────────────────────────────────────────────────────────────────
void removeMade() {
    sceIoRemove(kFrom);
    sceIoRemove(HOME_PICTURE_FILE);
}

// The half file, whole now, in place with its line (NULL: only the line, that
// none could be made). See the top. 0, or -4.
int putThere(const char* half) {
    removeMade();
    const SceUID fd = sceIoOpen(kFrom, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_EXCL, 0666);
    if (fd < 0) return -4;
    sceIoWrite(fd, g_line, sceClibStrnlen(g_line, sizeof(g_line)));
    if (!half) sceIoWrite(fd, kNone, sizeof(kNone) - 1);
    sceIoClose(fd);
    if (!half) return 0;
    const bool named = sceIoRename(half, HOME_PICTURE_FILE) >= 0;
    readLine(kFrom, g_now, sizeof(g_now));
    if (named && !sceClibStrncmp(g_now, g_line, sizeof(g_line))) return 0;
    removeMade();
    return -4;
}

// ── The ones from before ────────────────────────────────────────────────────
struct KeptPaths {
    char picture[sizeof(HOME_KEPT) + 8], line[sizeof(HOME_KEPT) + 8];
    explicit KeptPaths(int slot) {
        sceClibSnprintf(picture, sizeof(picture), HOME_KEPT "%d.p8", slot);
        sceClibSnprintf(line, sizeof(line), HOME_KEPT "%d.txt", slot);
    }
};
bool isThere(const char* path, SceOff size) {
    SceIoStat st;
    sceClibMemset(&st, 0, sizeof(st));
    return sceIoGetstat(path, &st) >= 0 && (size < 0 || st.st_size == size);
}
// Which has that line's picture, or -1.
int keptOf(const char* line) {
    for (int i = 0; i < kHomeKept; i++) {
        const KeptPaths kept(i);
        readLine(kept.line, g_now, sizeof(g_now));
        if (g_now[0] && !sceClibStrncmp(g_now, line, sizeof(g_now)) && isThere(kept.picture, kHomeFileSize)) return i;
    }
    return -1;
}
// It becomes the half file, whole. Its line goes first: a picture without one is nothing's.
bool takeKept(int slot, const char* half) {
    const KeptPaths kept(slot);
    sceIoRemove(kept.line);
    sceIoRemove(half);
    return sceIoRename(kept.picture, half) >= 0;
}
int freeKept() {
    static int oldest;
    for (int i = 0; i < kHomeKept; i++)
        if (!isThere(KeptPaths(i).line, -1)) return i;
    return oldest = (oldest + 1) % kHomeKept;
}
// The one in place is kept, before another takes its place.
void keepMade(int slot) {
    static const char kTaken[] = HOME_KEPT ".new";
    const KeptPaths kept(slot);
    sceIoRemove(kept.line);
    sceIoRemove(kept.picture);
    sceIoRemove(kTaken);
    if (sceIoRename(kFrom, kTaken) < 0) return;
    readLine(kTaken, g_now, sizeof(g_now));
    const bool wave = !sceClibStrncmp(g_now, "1 wave ", 7);
    bool whole = wave || g_now[0] == '2';  // (not one of before 2.1: made again)
    for (int i = wave ? 7 : 0; g_now[i]; i++) whole = whole && (wave ? g_now[i] >= '0' && g_now[i] <= '9' : g_now[i] != '\n');
    whole = whole && sceIoRename(HOME_PICTURE_FILE, kept.picture) >= 0;
    if (whole && isThere(kept.picture, kHomeFileSize) && !isThere(kFrom, -1) && sceIoRename(kTaken, kept.line) >= 0) return;
    if (whole) sceIoRemove(kept.picture);
    sceIoRemove(kTaken);
}

typedef int (*MakeFn)(const HomeFile& in, const HomePage& page, const HomeOut& out, uint8_t* work, int (*idle)(void*), void* arg);
int writeWith(const HomeMaker& who, const HomePage& p, MakeFn make, uint32_t work) {
    const bool wave = !make;
    Block mem(work + kGather);
    if (!mem.base) return -10;  // short of memory: tried again later
    File in = {wave ? -1 : sceIoOpen(p.path, SCE_O_RDONLY, 0)};
    if (!wave && in.fd < 0) return -1;
    makeFolder();
    Gather g = {sceIoOpen(who.half, SCE_O_RDWR | SCE_O_CREAT | SCE_O_TRUNC, 0666), mem.base + work, 0, 0};
    int rc = -4;
    if (g.fd >= 0) {
        Going going = {&who, 0};
        const HomeFile from = {readAt, &in};
        const HomeOut to = {writeAt, readBack, &g};
        rc = wave ? homeMakeWave(p.wave, to, mem.base, keepGoing, &going) : make(from, p, to, mem.base, keepGoing, &going);
        if (!rc && g.flush() < 0) rc = -4;
        if (sceIoClose(g.fd) < 0 && !rc) rc = -4;
    }
    if (in.fd >= 0) sceIoClose(in.fd);
    return rc;
}

int writeHalf(const HomeMaker& who, const HomePage& p) {
    if (!p.path[0]) return writeWith(who, p, NULL, kHomeWaveWork);
    const int rc = writeWith(who, p, homeMake, kHomeMakeWork);
    return rc == kHomeConvert ? writeWith(who, p, homeConvert, kHomeConvertWork) : rc;
}

// What happened last, so each thing is logged once.
int g_saidPage = -2, g_saidRc = -100;
void say(int page, int rc, const char* what, const char* path) {
    if (page == g_saidPage && rc == g_saidRc) return;
    g_saidPage = page;
    g_saidRc = rc;
    logLine("home picture: page %d: %s (%d) %.200s", page + 1, what, rc, path);
}

}  // namespace

bool homePictureMake(const HomeMaker& who, int page) {
    static HomePage p;
    int rc;
    {
        Block mem(kHomeDbWork);
        if (!mem.base) return false;
        File db = {sceIoOpen(kAppDb, SCE_O_RDONLY, 0)};
        if (db.fd < 0) return say(page, db.fd, "app.db not opened", ""), false;
        const HomeFile f = {readAt, &db};
        rc = homeReadPage(f, page, mem.base, &p);
        sceIoClose(db.fd);
    }
    if (rc < 0) return say(page, rc, "app.db not readable now", ""), false;
    if (!describe(p, g_line)) return say(page, -1, "its picture isn't there", p.path), false;
    readLine(kFrom, g_had, sizeof(g_had));
    if (madeFrom(g_line, g_had)) return false;
    if (!p.path[0] && p.wave < 0) {  // no such page: Sony's blue
        putThere(NULL);
        return say(page, rc, "no picture of its own, Sony's blue stays", ""), false;
    }
    const int kept = who.knowsPage ? keptOf(g_line) : -1;
    const bool back = kept >= 0 && takeKept(kept, who.half);
    rc = back ? 0 : writeHalf(who, p);
    if (!rc) {
        // Made meanwhile by the other: the very same, or one that knows better.
        readLine(kFrom, g_now, sizeof(g_now));
        const bool same = madeFrom(g_line, g_now);
        if (same || (!who.knowsPage && sceClibStrncmp(g_now, g_had, sizeof(g_had)))) {
            sceIoRemove(who.half);
            return same;
        }
        if (who.knowsPage) keepMade(kept >= 0 ? kept : freeKept());
        rc = putThere(who.half);
    }
    if (!rc) {
        const char* const how = back ? "has the one from before of" : "made from";
        if (p.path[0]) logLine("home picture: page %d %s %.200s", page + 1, how, p.path);
        else logLine("home picture: page %d %s Sony's wave %d", page + 1, how, p.wave);
        return true;
    }
    sceIoRemove(who.half);
    if (rc == -2 || rc == -3) putThere(NULL);  // not one this reads: not tried again until it changes
    say(page, rc, rc == -5 ? "stopped, another wallpaper chosen" : rc == -10 ? "not enough memory now" :
        rc == -2 && !p.path[0] ? "a wave this doesn't know, Sony's blue stays" : "not made", p.path);
    return false;
}

namespace {

// The home screen's page whose picture is behind the peel, or will be. The one
// the file was made from (followed: that choice is in use) while it's still one of the home screen's, as another theme can be on by
// now, else the first: which page is shown is SceShell's to know. Its number,
// or under 0 (app.db can't be read now). fromFile: the file has its picture.
int homePictureBox(const HomeFile& db, bool followed, uint8_t* work, HomePage* page, bool* fromFile) {
    static char line[kHomeLine];
    sceClibMemset(line, 0, sizeof(line));
    if (followed) readLine(kFrom, line, sizeof(line));
    *fromFile = false;
    for (int n = 0; line[0] && n < kPagesMost; n++) {
        const int rc = homeReadPage(db, n, work, page);
        if (rc < 0) return rc;
        if (!rc) break;
        if (!lineOf(line, *page)) continue;
        *fromFile = true;
        return n;
    }
    const int rc = homeReadPage(db, 0, work, page);
    return rc < 0 ? rc : 0;
}

}  // namespace

// ── The settings page's box ─────────────────────────────────────────────────
// A small file: the line, then the picture at 360 x 204. The line is written
// last: one that is stopped at any moment has none, and is made again.

int homeBoxFind(const HomeFile& db, bool followed, const char* theme, int language, bool anyName, uint8_t* work, HomeBox* box, uint16_t* name, int room) {
    bool fromFile = false;
    sceClibMemset(box, 0, sizeof(*box));
    const int n = homePictureBox(db, followed, work, &box->page, &fromFile);
    if (n < 0) return n;
    char* const small = box->package.path;
    if (homeReadTitle(db, theme, language, work, name, room, small, sizeof(box->package.path)) < 0) {
        if (!anyName) return -1;
        small[0] = 0;
    }
    if (small[0] && !describe(box->package, box->packageLine)) box->packageLine[0] = 0;
    box->there = describe(box->page, box->line);
    return n;
}
bool homeBoxSame(const HomeBox& a, const HomeBox& b) {
    return !sceClibStrncmp(a.line, b.line, kHomeLine) && !sceClibStrncmp(a.packageLine, b.packageLine, kHomeLine);
}

int homeBoxRead(const char* line, uint8_t* out, SmallSize* is, uint8_t* work, int (*idle)(void*), void* arg) {
    static char had[kHomeLine];
    readLine(kFrom, had, sizeof(had));
    if (madeFrom(line, had)) {
        if (had[sceClibStrnlen(line, kHomeLine)]) return -2;  // none could be made
        File f = {sceIoOpen(HOME_PICTURE_FILE, SCE_O_RDONLY, 0)};
        // A picture is under the status bar, a wave behind it too.
        *is = {kThumbW, kThumbH};
        const int rc = f.fd < 0 ? f.fd : thumbPhoto({readAt, &f}, out, work, idle, arg, *is, sceClibStrncmp(line, "1 wave", 6) != 0);
        if (f.fd >= 0) sceIoClose(f.fd);
        if (!rc || rc == -5) return rc;
    }
    const SceUID fd = sceIoOpen(HOME_BOX_FILE, SCE_O_RDONLY, 0);
    if (fd < 0) return 1;
    const bool ok = sceIoRead(fd, had, sizeof(had)) == (int)sizeof(had) && !sceClibStrncmp(had, line, kHomeLine) &&
                    sceIoRead(fd, out, kThumbSize) == (int)kThumbSize;
    sceIoClose(fd);
    is->w = kThumbW;
    is->h = kThumbH;
    return ok ? 0 : 1;
}

void homeBoxKeep(const char* line, const uint8_t* picture) {
    makeFolder();
    const SceUID fd = sceIoOpen(HOME_BOX_FILE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0) return;
    if (sceIoPwrite(fd, picture, kThumbSize, kHomeLine) == (int)kThumbSize) sceIoPwrite(fd, line, kHomeLine, 0);
    sceIoClose(fd);
}
