/*
 * Songs downloaded in YouTube Music homebrew, added to the Music app.
 *
 * Such an app keeps its downloads in its own folder, as bare AAC with a list
 * of their titles, where the Music app never looks. Each one is made into an
 * M4A file with its title and cover (m4a.cpp), and Sony's own export adds it:
 * sceMusicExportFromFile, as Sony's store and VitaShell add theirs. It hands
 * the file to Sony's media service, which copies it to ux0:music and writes
 * the Music app's database itself: nothing here ever writes to that database.
 * The download stays as it is, in its app.
 *
 * The app's list is looked at a minute after the Vita starts, when the card has
 * less to do, and every second while the app is open (its date and size,
 * nothing more, until they change): only the app changes it. With the app
 * closed and nothing waiting, the card is left alone. One song at a time, the
 * oldest first, and not while a game or another app runs, nor on a low battery.
 * The part of an app that works in the background isn't in the way. The thread
 * has the lowest priority, and SceShell's ordinary one while it adds a song: at
 * the lowest it waits for the card far longer than the card takes.
 *
 * What was added is listed in LIST_PATH, 16 bytes a song, written before Sony
 * is asked and again after:
 * - A song is added once. One deleted in the Music app stays deleted, as long
 *   as its download is there; downloaded again, it is added again.
 * - One deleted in its own app stays in the Music app, as a song copied from a
 *   computer does.
 * - The power gone in the middle: the M4A file being made is thrown away; a
 *   copy Sony's service had half made, or not yet told the Music app of, is
 *   removed and the song added anew; one it had finished is counted as added.
 *   (Its file's name ends in [SSP and the download's own ID], so it is never mistaken,
 *   not even for the same song copied from a computer, named with the ID alone.)
 * - A song that fails three times, or takes the Vita with it three times, is
 *   left alone.
 */
#include <psp2/appmgr.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/sysmodule.h>
#include <taihen.h>

#include <stdint.h>

#include "m4a.h"
#include "migrate.h"
#include "music_import.h"
#include "song_notice.h"

void logLine(const char* fmt, ...);  // main.cpp
// sysmem_stub.S
extern "C" SceUID ssm_sceKernelAllocMemBlock(const char* name, int type, SceSize size, const void* opt);
extern "C" int ssm_sceKernelFreeMemBlock(SceUID uid);
extern "C" int ssm_sceKernelGetMemBlockBase(SceUID uid, void** base);

namespace {

// ── The apps whose downloads are added ─────────────────────────────────────
// One row each: an app that keeps a list of its downloads as a JSON array,
// the newest first, of objects with "id" (YouTube's), "title", "artist" and
// "album", and each one's sound and cover as <folder><id>.aac and .jpg.
struct MusicApp {
    const char* name;
    const char* titleId;
    const char* list;
    const char* folder;
};
const MusicApp kApps[] = {
    {"ViTube Music", "YTMV00001", "ux0:data/vitube-music/downloads.json", "ux0:data/vitube-music/downloads/"},
};
const int kAppCount = sizeof(kApps) / sizeof(kApps[0]);

#define LIST_PATH DATA_DIR "/music_added.bin"
#define TEMP_DIR DATA_DIR "/music_new"
#define MUSIC_DIR "ux0:music"
#define DATABASE "ux0:mms/music/AVContent.db"

const int kMemUserRw = 0x0C20D060;  // SCE_KERNEL_MEMBLOCK_TYPE_USER_RW
const int kNotThere = (int)0x80010002;  // no such file
const int kIdLength = 11;
const int kMaxSongs = 4096;  // listed (64 KB in memory while a song is added)
const int kLook = 3;         // seconds between looks
const int kLookOpen = 1;     // and with one of the apps open
const int kFirstLook = 60;   // and until the first one
const int kTries = 3;
const int kLowest = 191, kOrdinary = 0x10000100;  // thread priorities

// ── Sony's export, looked up when needed ───────────────────────────────────
struct SonyFn {
    const char* module;
    uint32_t lib, nid;
    uintptr_t fn;
};
SonyFn g_export = {"SceMusicExport", 0xF2E30EED, 0x08000579, 0};  // sceMusicExportFromFile
const SceSysmoduleInternalModuleId kExportModule = SCE_SYSMODULE_INTERNAL_MUSIC_EXPORT;
const int kExportWork = 64 * 1024;
static_assert(kExportWork <= M4A_WORK, "the same memory serves both");

typedef int (*CancelFn)(void*);
typedef void (*ProgressFn)(void*, int);
typedef int (*ExportFn)(const char* path, const void* param, void* work, CancelFn cancel, ProgressFn progress,
                        void* user, char* out, SceSize outSize);

enum {  // what it answers when it isn't the song's fault
    EXPORT_FULL_LIST = (int)0x80105303,  // 10,000 songs, all the Music app holds
    EXPORT_BUSY = (int)0x80105305,       // its service didn't start
    EXPORT_NO_SPACE = (int)0x80105307,
    EXPORT_NOT_WRITTEN = (int)0x80105308,
    EXPORT_CANCELLED = (int)0x8010530A,
    EXPORT_NO_CARD = (int)0x8010530C,
    EXPORT_NOT_READY = (int)0x8010530D
};

bool find(SonyFn& f) {
    if (!f.fn && (taiGetModuleExportFunc(f.module, f.lib, f.nid, &f.fn) < 0 || !f.fn)) f.fn = 0;
    return f.fn != 0;
}

// ── When, and when not to ──────────────────────────────────────────────────
// What is there, running or waiting behind the LiveArea: one of the apps above,
// and a game or any other app (the Vita's own, NPXS..., are all right), which
// gets the memory card and the processor to itself. Sony's name for an app's
// background part is its category, gdd (gpd in a patch).
struct Running {
    bool app, other;
};
char g_inTheWay[32];  // the other's title ID, for the log
char g_category[8];   // and its category
char g_behind[32];    // a background part's title ID, for the log
bool isBackground(SceUID pid) {
    sceClibMemset(g_category, 0, sizeof(g_category));
    if (sceAppMgrAppParamGetString(pid, SCE_APPMGR_APP_PARAM_CATEGORY, g_category, 4) < 0) g_category[0] = 0;
    return g_category[0] == 'g' && (g_category[1] == 'd' || g_category[1] == 'p') && g_category[2] == 'd';
}
Running whatRuns() {
    Running r = {false, false};
    SceInt32 ids[16];
    const int n = sceAppMgrGetRunningAppIdListForShell(ids, 16);
    for (int i = 0; i < n && i < 16; i++) {
        const SceUID pid = sceAppMgrGetProcessIdByAppIdForShell(ids[i]);
        char title[32];
        sceClibMemset(title, 0, sizeof(title));
        if (pid <= 0 || sceAppMgrGetNameById(pid, title) < 0 || !title[0]) continue;
        bool one = false;
        for (int k = 0; k < kAppCount; k++) one = one || !sceClibStrncmp(title, kApps[k].titleId, sizeof(title));
        r.app = r.app || one;
        if (one || r.other || !sceClibStrncmp(title, "NPXS", 4)) continue;
        if (isBackground(pid)) {
            sceClibMemcpy(g_behind, title, sizeof(g_behind));
            continue;
        }
        sceClibMemcpy(g_inTheWay, title, sizeof(g_inTheWay));
        r.other = true;
    }
    return r;
}
bool notNow() {
    g_inTheWay[0] = 0;
    return (scePowerIsLowBattery() && !scePowerIsPowerOnline()) || whatRuns().other;
}

// Sony's export asks before each 16 KB it reads.
int g_asked;
int cancelIf(void*) { return ++g_asked % 16 == 0 && notNow(); }

// For the log: when Sony's service had its first piece of the song, and its last
// (Sony says 90 then); the rest is the Music app's list.
SceInt64 g_firstPiece, g_lastPiece;
void progress(void*, int percent) {
    const SceInt64 now = sceKernelGetProcessTimeWide();
    if (!g_firstPiece) g_firstPiece = now;
    if (percent >= 90 && !g_lastPiece) g_lastPiece = now;
}

// ── The app's list ─────────────────────────────────────────────────────────
struct Song {
    char id[kIdLength + 1];
    char title[256], artist[192], album[192];
};
Song g_song, g_oldest;  // the one being read, and the oldest one not added yet

struct Reader {
    SceUID fd;
    uint8_t* buf;
    int cap, len, pos;
    bool failed;
};
int peek(Reader& r) {  // -1 at the end
    if (r.pos == r.len && !r.failed) {
        r.len = sceIoRead(r.fd, r.buf, r.cap);
        r.pos = 0;
        if (r.len < 0) r.failed = true, r.len = 0;
    }
    return r.pos < r.len ? r.buf[r.pos] : -1;
}
int take(Reader& r) {
    const int c = peek(r);
    if (c >= 0) r.pos++;
    return c;
}
int nextMark(Reader& r) {  // past any space
    int c;
    while ((c = peek(r)) == ' ' || c == '\t' || c == '\n' || c == '\r') r.pos++;
    return c;
}
bool mark(Reader& r, char c) {
    if (nextMark(r) != c) return false;
    r.pos++;
    return true;
}

int hex4(Reader& r) {
    int v = 0;
    for (int i = 0; i < 4; i++) {
        const int c = take(r);
        const int d = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
        if (d < 0) return -1;
        v = v << 4 | d;
    }
    return v;
}

// A string, as UTF-8, into out (NULL: nowhere): what doesn't fit is left off
// after a whole character.
bool readString(Reader& r, char* out, int cap) {
    if (!mark(r, '"')) return false;
    int n = 0;
    bool full = !out;
    const auto put = [&](const char* s, int k) {
        if (full || n + k >= cap) full = true;
        else
            for (int i = 0; i < k; i++) out[n++] = s[i];
    };
    int held = 0;  // the first half of a character given in two \u's
    for (;;) {
        int c = take(r);
        if (c < 0x20) return false;
        if (c == '"') break;
        if (c != '\\') {
            char s[4] = {(char)c};
            const int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
            for (int i = 1; i <= more; i++) {
                const int d = peek(r);
                if ((d & 0xC0) != 0x80 || d < 0) return false;  // not UTF-8: the file is damaged
                s[i] = (char)take(r);
            }
            if (more == 0 && c >= 0x80) return false;
            put(s, more + 1);
            continue;
        }
        c = take(r);
        if (c == 'u') {
            int v = hex4(r);
            if (v < 0) return false;
            if (v >= 0xD800 && v < 0xDC00) {
                held = v;
                continue;
            }
            if (v >= 0xDC00 && v < 0xE000) {
                if (!held) continue;
                v = 0x10000 + ((held & 0x3FF) << 10) + (v & 0x3FF);
            }
            held = 0;
            if (v < 0x20) continue;
            char s[4];
            int k = 0;
            if (v < 0x80) s[k++] = (char)v;
            else {
                if (v < 0x800) s[k++] = (char)(0xC0 | v >> 6);
                else {
                    if (v < 0x10000) s[k++] = (char)(0xE0 | v >> 12);
                    else s[k++] = (char)(0xF0 | v >> 18), s[k++] = (char)(0x80 | (v >> 12 & 63));
                    s[k++] = (char)(0x80 | (v >> 6 & 63));
                }
                s[k++] = (char)(0x80 | (v & 63));
            }
            put(s, k);
        } else if (c == '"' || c == '\\' || c == '/') {
            const char s = (char)c;
            put(&s, 1);
        } else if (c == 'b' || c == 'f' || c == 'n' || c == 'r' || c == 't') {
            put(" ", 1);
        } else {
            return false;
        }
    }
    if (out) out[n] = 0;
    return true;
}

// Any value, passed over.
bool passValue(Reader& r) {
    int deep = 0;
    do {
        const int c = nextMark(r);
        if (c < 0) return false;
        if (c == '"') {
            if (!readString(r, NULL, 0)) return false;
        } else {
            r.pos++;
            if (c == '{' || c == '[') deep++;
            else if (c == '}' || c == ']') {
                if (--deep < 0) return false;
            }
        }
    } while (deep > 0);
    // (a number's or a word's other letters)
    for (int c; (c = peek(r)) == '.' || c == '-' || c == '+' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == 'E';)
        r.pos++;
    return true;
}

bool sameText(const char* a, const char* b) { return !sceClibStrncmp(a, b, 1024); }

bool goodId(const char* id) {  // (it becomes part of a path)
    int n = 0;
    for (; id[n]; n++) {
        const char c = id[n];
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_')) return false;
    }
    return n == kIdLength;
}

// Every song in the list, one after another, to each. False when the list
// isn't whole (the app may be writing it at this moment), whatever came before.
bool readList(const char* path, uint8_t* buf, int cap, void (*each)(const Song&)) {
    Reader r = {sceIoOpen(path, SCE_O_RDONLY, 0), buf, cap, 0, 0, false};
    if (r.fd < 0) return false;
    bool ok = mark(r, '[');
    if (ok && !mark(r, ']')) {
        do {
            sceClibMemset(&g_song, 0, sizeof(g_song));
            char longId[kIdLength + 2] = "";
            ok = mark(r, '{');
            if (ok && !mark(r, '}')) {
                do {
                    char key[16];
                    ok = readString(r, key, sizeof(key)) && mark(r, ':');
                    if (!ok) break;
                    const bool text = nextMark(r) == '"';
                    if (text && sameText(key, "id")) ok = readString(r, longId, sizeof(longId));
                    else if (text && sameText(key, "title")) ok = readString(r, g_song.title, sizeof(g_song.title));
                    else if (text && sameText(key, "artist")) ok = readString(r, g_song.artist, sizeof(g_song.artist));
                    else if (text && sameText(key, "album")) ok = readString(r, g_song.album, sizeof(g_song.album));
                    else ok = passValue(r);
                } while (ok && mark(r, ','));
                ok = ok && mark(r, '}');
            }
            if (ok && goodId(longId)) {
                sceClibMemcpy(g_song.id, longId, sizeof(g_song.id));
                each(g_song);
            }
        } while (ok && mark(r, ','));
        ok = ok && mark(r, ']');
    }
    ok = ok && nextMark(r) < 0 && !r.failed;
    sceIoClose(r.fd);
    return ok;
}

// ── What was added ─────────────────────────────────────────────────────────
enum { ASKED = 1, ADDED, REFUSED, GONE };  // GONE: no longer among the downloads
struct Added {
    char id[kIdLength];
    uint8_t state;  // and, in its upper half, how often it was asked for
    uint32_t size;  // the M4A file's
};
static_assert(sizeof(Added) == 16, "Added is written as it is");
// The file: 16 bytes that say what it is, then the songs. The last of them is
// 1 until every download there was when it was made has been gone through:
// until then, songs may be in the Music app from before it was lost.
const char kMagic[15] = {'S', 'S', 'P', ' ', 'm', 'u', 's', 'i', 'c', ' ', '1', 0, 0, 0, 0};

struct List {
    Added* songs;
    int count;
    bool look;  // see kMagic
    uint8_t seen[kMaxSongs / 8];
    int waiting;      // downloads not added yet
    int waitingApp;   // g_oldest's
    int app;          // the one being read
    char aside[kIdLength + 1];  // the song that couldn't be added last: any other goes first
};
List g_list;

int stateOf(const Added& a) { return a.state & 15; }
uint8_t asked(int tries) { return (uint8_t)(ASKED | tries << 4); }

bool writeAt(uint32_t at, const void* p, int n) {
    const SceUID fd = sceIoOpen(LIST_PATH, SCE_O_WRONLY, 0);
    if (fd < 0) return false;
    const bool ok = sceIoLseek(fd, at, SCE_SEEK_SET) == (SceOff)at && sceIoWrite(fd, p, n) == n;
    return sceIoClose(fd) >= 0 && ok;
}
bool writeSong(int i) { return writeAt(16 + i * 16, &g_list.songs[i], 16); }
bool writeHead(bool look) {
    char head[16];
    sceClibMemcpy(head, kMagic, 15);
    head[15] = look;
    return writeAt(0, head, 16);
}

// The list into memory; a new, empty one when there is none. False when it is
// there but can't be read (the card is out, say).
bool openList(Added* songs) {
    g_list.songs = songs;
    g_list.count = 0;
    g_list.look = true;
    SceUID fd = sceIoOpen(LIST_PATH, SCE_O_RDONLY, 0);
    if (fd < 0 && fd != kNotThere) return false;
    if (fd >= 0) {
        char head[16];
        const int got = sceIoRead(fd, head, 16);
        const bool ours = got == 16 && !sceClibMemcmp(head, kMagic, 15);
        const int n = ours ? sceIoRead(fd, songs, kMaxSongs * 16) : 0;
        sceIoClose(fd);
        if (got < 0 || n < 0) return false;
        if (ours) {
            g_list.count = n / 16;
            g_list.look = head[15] != 0;
            return true;
        }
    }
    sceIoMkdir(DATA_DIR, 0777);
    fd = sceIoOpen(LIST_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0) return false;
    sceIoClose(fd);
    return writeHead(true);
}

int listed(const char* id) {
    for (int i = 0; i < g_list.count; i++)
        if (!sceClibMemcmp(g_list.songs[i].id, id, kIdLength)) return i;
    return -1;
}

// Each download, the newest first: the last one left over is the oldest.
void look(const Song& s) {
    const int i = listed(s.id);
    if (i >= 0) g_list.seen[i / 8] |= (uint8_t)(1 << i % 8);
    if (i >= 0 && (stateOf(g_list.songs[i]) == ADDED || stateOf(g_list.songs[i]) == REFUSED)) return;
    if (++g_list.waiting > 1 && sameText(s.id, g_list.aside)) return;
    g_list.waitingApp = g_list.app;
    sceClibMemcpy(&g_oldest, &s, sizeof(s));
}

// Where the song goes in the list: its own place, or a new one.
int placeFor(const char* id) {
    int i = listed(id);
    if (i >= 0) return i;
    if (g_list.count < kMaxSongs) i = g_list.count;
    else
        for (int k = 0; k < g_list.count && i < 0; k++)
            if (stateOf(g_list.songs[k]) == GONE) i = k;
    if (i < 0) return -1;
    sceClibMemset(&g_list.songs[i], 0, 16);
    sceClibMemcpy(g_list.songs[i].id, id, kIdLength);
    if (i == g_list.count) g_list.count++;
    return i;
}

// ── The Music app's side ───────────────────────────────────────────────────
// The song's file in ux0:music, by the ID its name ends in: Sony's service
// puts each in a folder of two letters there. Its path in path, its size in
// size; false when there is none.
bool inMusic(const char* id, char* path, int cap, uint32_t& size) {
    const SceUID top = sceIoDopen(MUSIC_DIR);
    if (top < 0) return false;
    char tail[kIdLength + 11];
    const int tailLength = sceClibSnprintf(tail, sizeof(tail), "[SSP %s].m4a", id);
    SceIoDirent e;
    bool found = false;
    sceClibMemset(&e, 0, sizeof(e));
    while (!found && sceIoDread(top, &e) > 0) {
        if (!SCE_S_ISDIR(e.d_stat.st_mode) || sceClibStrnlen(e.d_name, 3) != 2) continue;
        const int n = sceClibSnprintf(path, cap, MUSIC_DIR "/%s", e.d_name);
        const SceUID d = sceIoDopen(path);
        if (d < 0) continue;
        while (!found && sceIoDread(d, &e) > 0) {
            const int len = (int)sceClibStrnlen(e.d_name, sizeof(e.d_name));
            if (len < tailLength || n + 1 + len >= cap || sceClibMemcmp(e.d_name + len - tailLength, tail, tailLength)) continue;
            sceClibSnprintf(path + n, cap - n, "/%s", e.d_name);
            size = (uint32_t)e.d_stat.st_size;
            found = true;
        }
        sceIoDclose(d);
    }
    sceIoDclose(top);
    return found;
}

// Whether the Music app's database names that file: 1, 0, or -1 when it can't
// be read. Read only, and only after the power went while Sony's service was
// adding the song. The name is looked for as it is and in two-byte letters.
int inDatabase(const char* id, uint8_t* buf, int cap) {
    char name[kIdLength + 5];  // as in the file's name: "SSP " and the ID
    const int length = sceClibSnprintf(name, sizeof(name), "SSP %s", id);
    SceIoStat st;
    // A journal beside it: what was being written will be taken back. (It is
    // there for a moment whenever the database is written to, so look twice.)
    if (sceIoGetstat(DATABASE "-journal", &st) >= 0) {
        sceKernelDelayThread(2 * 1000 * 1000);
        if (sceIoGetstat(DATABASE "-journal", &st) >= 0) return 0;
    }
    const SceUID fd = sceIoOpen(DATABASE, SCE_O_RDONLY, 0);
    if (fd < 0) return fd == kNotThere ? 0 : -1;
    int kept = 0, result = 0;
    while (!result) {
        const int got = sceIoRead(fd, buf + kept, cap - kept);
        if (got <= 0) {
            if (got < 0) result = -1;
            break;
        }
        const int n = kept + got;
        for (int i = 0; i + length <= n && !result; i++) {
            if (buf[i] != (uint8_t)name[0]) continue;
            for (int step = 1; step <= 2 && !result; step++) {
                int k = 1;
                while (k < length && i + k * step < n && buf[i + k * step] == (uint8_t)name[k]) k++;
                if (k == length) result = 1;
            }
        }
        kept = n < length * 2 ? n : length * 2;
        sceClibMemmove(buf, buf + n - kept, kept);
    }
    sceIoClose(fd);
    return result;
}

// ── Adding one ─────────────────────────────────────────────────────────────
// Whatever is left of a song being made when the power went.
void clearTemp() {
    const SceUID d = sceIoDopen(TEMP_DIR);
    if (d < 0) return;
    SceIoDirent e;
    sceClibMemset(&e, 0, sizeof(e));
    while (sceIoDread(d, &e) > 0) {
        char path[sizeof(TEMP_DIR) + 256];
        if (SCE_S_ISDIR(e.d_stat.st_mode)) continue;
        sceClibSnprintf(path, sizeof(path), TEMP_DIR "/%s", e.d_name);
        sceIoRemove(path);
    }
    sceIoDclose(d);
}

// TEMP_DIR/<title> [SSP <id>].m4a: Sony's service keeps the name. Letters a file's
// name can't have, and dots, become _; at most 80 bytes of the title.
void tempPath(const Song& s, char* out, int cap) {
    char name[84];
    int n = 0;
    for (const char* c = s.title; *c && n < 80; c++) {
        const uint8_t b = (uint8_t)*c;
        bool bad = b < 0x20 || b == 0x7F;
        for (const char* k = "\\/:*?\"<>|.%"; *k && !bad; k++) bad = *c == *k;
        name[n++] = bad ? '_' : *c;
    }
    while (n > 0 && s.title[n] && ((uint8_t)s.title[n] & 0xC0) == 0x80) n--;  // no half character
    while (n > 0 && name[n - 1] == ' ') n--;
    name[n] = 0;
    int skip = 0;
    while (name[skip] == ' ') skip++;
    sceClibSnprintf(out, cap, TEMP_DIR "/%s [SSP %s].m4a", name[skip] ? name + skip : "Song", s.id);
}

enum Result {
    SONG_DONE,  // added, or never to be
    SONG_LATER  // not now: tried again after a while
};

int g_workSize = M4A_WORK;  // the memory at work
char g_addedTitle[256];     // the last song added, its notification still to come
int g_full;                 // what stopped the last one: NOTICE_CARD_FULL, NOTICE_LIST_FULL or 0
char g_fullTitle[256];
int g_fullTold;             // said already: once, until a song goes in again

void cantAdd(int full, const char* title) {
    g_full = full;
    sceClibSnprintf(g_fullTitle, sizeof(g_fullTitle), "%s", title);
}
// Too full for a file of that many bytes (its own gone again), and Sony's copy of it.
bool cardFull(uint64_t bytes) {
    uint64_t room = 0, left = 0;
    return sceAppMgrGetDevInfo("ux0:", &room, &left) >= 0 && left < 16 * 1024 * 1024 + bytes;
}

Result addSong(uint8_t* work) {
    const Song& s = g_oldest;
    const MusicApp& app = kApps[g_list.waitingApp];
    const int at = placeFor(s.id);
    if (at < 0) return SONG_LATER;
    Added& a = g_list.songs[at];
    clearTemp();
    const int before = stateOf(a);
    int tries = before == ASKED ? a.state >> 4 : 0;
    char path[256];
    uint32_t size = 0;
    // Asked for before, or downloaded again, or this list is new: it may be there.
    if ((before || g_list.look) && inMusic(s.id, path, sizeof(path), size)) {
        const int known = before != ASKED ? 1 : size != a.size ? 0 : inDatabase(s.id, work, M4A_WORK);
        if (known < 0) return SONG_LATER;
        if (known) {
            a.state = ADDED;
            logLine("music app: \"%s\" is there already (%s)", s.title, path);
            return writeSong(at) ? SONG_DONE : SONG_LATER;
        }
        const int rc = sceIoRemove(path);
        logLine("music app: a copy of \"%s\" left unfinished removed (0x%08X)", s.title, (unsigned)rc);
        if (rc < 0) return SONG_LATER;
    }
    if (tries >= kTries) {
        a.state = REFUSED;
        logLine("music app: \"%s\" left out after %d tries", s.title, tries);
        return writeSong(at) ? SONG_DONE : SONG_LATER;
    }

    char aac[128], cover[128];
    sceClibSnprintf(aac, sizeof(aac), "%s%s.aac", app.folder, s.id);
    sceClibSnprintf(cover, sizeof(cover), "%s%s.jpg", app.folder, s.id);
    sceIoMkdir(DATA_DIR, 0777);
    sceIoMkdir(TEMP_DIR, 0777);
    SceIoStat st;
    if (sceIoGetstat(aac, &st) == kNotThere) {  // removed by hand: its app would have taken it off its list
        a.state = REFUSED;
        logLine("music app: \"%s\": %s isn't there", s.title, aac);
        return writeSong(at) ? SONG_DONE : SONG_LATER;
    }
    // Noted before anything is made: a song that takes the Vita with it is
    // left alone after a few times.
    a.size = 0;
    a.state = asked(tries + 1);
    if (!writeSong(at)) {
        if (cardFull(0)) cantAdd(NOTICE_CARD_FULL, s.title[0] ? s.title : s.id);
        return SONG_LATER;
    }
    tempPath(s, path, sizeof(path));
    M4aTags tags = {s.title[0] ? s.title : s.id, s.artist, s.album};
    M4aInfo info;
    const SceInt64 from = sceKernelGetProcessTimeWide();
    const M4aResult made = makeM4a(aac, cover, tags, path, work, g_workSize, &info);
    if (made != M4A_DONE) {
        sceIoRemove(path);
        logLine("music app: \"%s\" from %s: %s (%u frames, %u bytes over)", s.title, app.name,
                made == M4A_NOT_AAC ? "not AAC the Music app plays" : "a file not read or written",
                (unsigned)info.frames, (unsigned)info.skipped);
        if (made != M4A_NOT_AAC && cardFull(st.st_size)) cantAdd(NOTICE_CARD_FULL, tags.title);
        a.state = made == M4A_NOT_AAC ? (uint8_t)REFUSED : asked(tries);
        return writeSong(at) && made == M4A_NOT_AAC ? SONG_DONE : SONG_LATER;
    }

    a.size = info.size;
    if (!writeSong(at)) {  // never asked for without a note of it
        sceIoRemove(path);
        return SONG_LATER;
    }
    const SceInt64 madeAt = sceKernelGetProcessTimeWide();
    char where[256];
    where[0] = 0;
    int rc = EXPORT_NOT_READY;
    const int loaded = sceSysmoduleLoadModuleInternal(kExportModule);
    if (loaded >= 0 && find(g_export)) {
        static const uint32_t param[128 / 4] = {0};  // nothing in it yet, Sony's own check says
        g_asked = 0;
        g_firstPiece = g_lastPiece = 0;
        rc = ((ExportFn)g_export.fn)(path, param, work, cancelIf, progress, NULL, where, sizeof(where));
        where[sizeof(where) - 1] = 0;
    } else {
        logLine("music app: Sony's export not there (0x%08X)", (unsigned)loaded);
    }
    if (loaded >= 0) sceSysmoduleUnloadModuleInternal(kExportModule);
    g_export.fn = 0;  // (it may be somewhere else the next time)
    sceIoRemove(path);
    if (rc >= 0)
        logLine("music app: \"%s\" added (%s; %u KB: made %d ms, Sony's service %d, copied %d, listed %d%s%s)", s.title,
                where, (unsigned)(info.size / 1024), (int)((madeAt - from) / 1000), (int)((g_firstPiece - madeAt) / 1000),
                (int)((g_lastPiece - g_firstPiece) / 1000), (int)((sceKernelGetProcessTimeWide() - g_lastPiece) / 1000),
                g_behind[0] ? "; behind: " : "", g_behind);
    else logLine("music app: \"%s\" NOT added (0x%08X)", s.title, (unsigned)rc);
    if (rc >= 0) {
        a.state = ADDED;
        sceClibSnprintf(g_addedTitle, sizeof(g_addedTitle), "%s", tags.title);
        return writeSong(at) ? SONG_DONE : SONG_LATER;
    }
    if (rc == EXPORT_NO_SPACE) cantAdd(NOTICE_CARD_FULL, tags.title);
    if (rc == EXPORT_FULL_LIST) cantAdd(NOTICE_LIST_FULL, tags.title);
    // Whatever it left is looked for, and removed, before the next try.
    const bool notTheSong = rc == EXPORT_FULL_LIST || rc == EXPORT_BUSY || rc == EXPORT_NO_SPACE ||
                            rc == EXPORT_NOT_WRITTEN || rc == EXPORT_CANCELLED || rc == EXPORT_NO_CARD ||
                            rc == EXPORT_NOT_READY;
    if (notTheSong) {
        a.state = asked(tries);
        writeSong(at);
    }
    return SONG_LATER;
}

// ── Going through the downloads ────────────────────────────────────────────
enum Pass {
    ALL_ADDED,  // nothing left to do until an app's list changes
    MORE,       // one song done, another waits
    LATER       // something in the way
};

// One song, if there is one to add.
Pass onePass(uint8_t* work, Added* songs) {
    if (!openList(songs)) return LATER;
    sceClibMemset(g_list.seen, 0, sizeof(g_list.seen));
    g_list.waiting = 0;
    bool every = true;  // every app's list there and whole
    for (g_list.app = 0; g_list.app < kAppCount; g_list.app++) {
        SceIoStat st;
        if (sceIoGetstat(kApps[g_list.app].list, &st) < 0) {
            every = false;
            continue;
        }
        if (!readList(kApps[g_list.app].list, work, 16 * 1024, look)) return LATER;
    }
    // Downloads deleted in their app since: added again if downloaded again.
    for (int i = 0; every && i < g_list.count; i++) {
        Added& a = g_list.songs[i];
        if (g_list.seen[i / 8] >> i % 8 & 1 || stateOf(a) == GONE) continue;
        a.state = GONE;
        if (!writeSong(i)) return LATER;
    }
    if (!g_list.waiting) {
        clearTemp();
        if (g_list.look && !writeHead(false)) return LATER;
        return ALL_ADDED;
    }
    const bool last = g_list.waiting == 1;
    const bool done = addSong(work) == SONG_DONE;
    sceClibMemcpy(g_list.aside, done ? "" : g_oldest.id, done ? 1 : sizeof(g_oldest.id));
    if (!done) return LATER;
    if (!last) return MORE;
    return !g_list.look || writeHead(false) ? ALL_ADDED : LATER;
}

// The apps' lists as last seen: none for one that isn't installed.
struct Stamp {
    SceOff size;
    SceDateTime time;
};
bool readStamps(Stamp* s) {
    bool any = false;
    sceClibMemset(s, 0, sizeof(Stamp) * kAppCount);
    for (int i = 0; i < kAppCount; i++) {
        char app[32];
        SceIoStat st;
        sceClibSnprintf(app, sizeof(app), "ux0:app/%s", kApps[i].titleId);
        sceClibMemset(&st, 0, sizeof(st));
        if (sceIoGetstat(kApps[i].list, &st) < 0) continue;
        const SceOff size = st.st_size;
        const SceDateTime time = st.st_mtime;
        if (sceIoGetstat(app, &st) < 0) continue;
        s[i].size = size;
        s[i].time = time;
        any = true;
    }
    return any;
}

int importThread(SceSize, void*) {
    waitForMigration();  // the data folder may be moving to its new name
    Stamp now[kAppCount], done[kAppCount], tried[kAppCount];
    sceClibMemset(done, 0, sizeof(done));
    sceClibMemset(tried, 0, sizeof(tried));
    bool look = true;     // the lists may have changed since they were gone through
    bool wasOpen = false; // one of the apps, the time before
    bool told = false;    // that it waits
    int wait = kFirstLook;  // seconds until the next try
    int next = kLook;       // and after that one
    for (;;) {
        const int nap = wasOpen ? kLookOpen : kLook;
        sceKernelDelayThread(nap * 1000 * 1000);
        if (wait > 0) wait -= nap;
        const bool open = whatRuns().app;
        const bool mayChange = open || wasOpen;  // (once more after it has closed)
        wasOpen = open;
        look = look || mayChange;
        if (!look || (wait > 0 && !mayChange) || (told && notNow())) continue;
        if (!readStamps(now) || !sceClibMemcmp(now, done, sizeof(now))) {
            look = false;
            continue;
        }
        // (a new download is tried at once, whatever came of the one before)
        const bool changed = sceClibMemcmp(now, tried, sizeof(now)) != 0;
        if (wait > 0 && !changed) continue;
        if (notNow()) {
            if (!told)
                logLine("music app: new downloads wait (%s %s)", g_inTheWay[0] ? g_inTheWay : "low battery",
                        g_inTheWay[0] ? g_category : "");
            told = true;
            continue;
        }
        told = false;
        if (changed) next = kLook;
        sceClibMemcpy(tried, now, sizeof(now));
        void* base = NULL;
        // (the smaller when SceShell hasn't as much left)
        g_workSize = M4A_WORK_FAST;
        SceUID uid = ssm_sceKernelAllocMemBlock("StartScreenPlusMusic", kMemUserRw, g_workSize + kMaxSongs * 16, NULL);
        if (uid < 0) {
            g_workSize = M4A_WORK;
            uid = ssm_sceKernelAllocMemBlock("StartScreenPlusMusic", kMemUserRw, g_workSize + kMaxSongs * 16, NULL);
        }
        Pass p = LATER;
        if (uid >= 0 && ssm_sceKernelGetMemBlockBase(uid, &base) >= 0 && base) {
            sceKernelChangeThreadPriority(sceKernelGetThreadId(), kOrdinary);
            do {
                p = onePass((uint8_t*)base, (Added*)((uint8_t*)base + g_workSize));
                if (p == MORE) next = kLook;
            } while (p == MORE && !notNow());
            // One for all that were added in one go: not one each, a new list can bring dozens.
            if (g_addedTitle[0]) g_fullTold = 0;
            if (g_full && g_full != g_fullTold) songNoticePost(g_fullTold = g_full, g_fullTitle);
            else if (g_addedTitle[0]) songNoticePost(NOTICE_ADDED, g_addedTitle);
            g_addedTitle[0] = 0;
            g_full = 0;
            sceKernelChangeThreadPriority(sceKernelGetThreadId(), kLowest);
        }
        if (uid >= 0) ssm_sceKernelFreeMemBlock(uid);
        if (p == ALL_ADDED) {
            sceClibMemcpy(done, now, sizeof(now));
        } else if (p == LATER) {
            wait = next;
            next = next < 1800 ? next * 2 : 3600;
        }
    }
    return 0;
}

}  // namespace

void startMusicImport() {
    const SceUID t = sceKernelCreateThread("StartScreenPlusMusic", importThread, kLowest, 0x8000, 0, 0, NULL);
    if (t >= 0) sceKernelStartThread(t, 0, NULL);
    else logLine("music app: no thread (0x%08X)", (unsigned)t);
}
