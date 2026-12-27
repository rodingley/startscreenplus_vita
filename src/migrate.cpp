/*
 * Moving Start Screen Music's users to Start Screen Plus.
 *
 * Start Screen Music 1.1.5's updater puts the 2.0 plugin where 1.1.5 was
 * loaded from (ur0:tai/startscreenmusic.suprx, or wherever config.txt named
 * it), so 2.0 first starts under the old name. Then:
 * - It copies itself to StartScreenPlus.suprx in the same folder, and its own
 *   line in taiHEN's config.txt (the line SceShell loaded it from) names that
 *   file instead, or goes where SceShell already loads a
 *   StartScreenPlus.suprx, so it never loads twice. The change is made in
 *   place, the same length, so config.txt is there and whole at every moment
 *   (without it taiHEN loads nothing, an SD2Vita's driver included, and nothing
 *   here could put it right). The config as it was is
 *   kept beside it (config_before_StartScreenPlus.txt). The plugin runs on as
 *   normal.
 * - At the next start, loaded as StartScreenPlus.suprx, the old file has
 *   served its last boot: once no config.txt names it, it goes, with 1.1.5's
 *   log and update files.
 * - The Settings app loads the plugin too, for its page: "*NPXS10015" and the
 *   plugin's path are added at the end of the config that loads it into
 *   SceShell, at any start where they aren't there.
 * - The covers and the song library move from ux0:data/startscreenmusic to
 *   DATA_DIR, once.
 *
 * Every step is a log line, with its error code when it fails. A failure
 * leaves config.txt as it was, and the move is tried again at the next
 * start. Nothing else is touched.
 *
 * All of it on a thread of its own, once SceShell has started: the memory
 * card may not be there yet, or take minutes to answer after a restart, and
 * nothing but the covers waits for the move.
 */
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <taihen.h>

#include <stdint.h>

#include "config_edit.h"
#include "migrate.h"
#include "own_picture.h"

void logLine(const char* fmt, ...);  // main.cpp
// sysmem_stub.S
extern "C" SceUID ssm_sceKernelAllocMemBlock(const char* name, int type, SceSize size, const void* opt);
extern "C" int ssm_sceKernelFreeMemBlock(SceUID uid);
extern "C" int ssm_sceKernelGetMemBlockBase(SceUID uid, void** base);

namespace {

#define MODULE_NAME "StartScreenPlus"  // as in exports.yml
#define OLD_NAME "startscreenmusic.suprx"
#define NEW_NAME "StartScreenPlus.suprx"
#define OLD_DATA_DIR "ux0:data/startscreenmusic"
#define BACKUP_NAME "config_before_StartScreenPlus.txt"
#define TEMP_NAME "config_StartScreenPlus.new"
#define SETTINGS "NPXS10015"  // the Settings app

// taiHEN reads ux0:tai/config.txt when there is one, else ur0:tai/config.txt.
const char* const kConfigs[2] = {"ux0:tai/config.txt", "ur0:tai/config.txt"};
// Start Screen Music's own files, in ur0:tai wherever its plugin was.
const char* const kOldFiles[3] = {"ur0:tai/startscreenmusic_log.txt", "ur0:tai/startscreenmusic_log_prev.txt",
                                  "ur0:tai/startscreenmusic_update.txt"};

const int kMemUserRw = 0x0C20D060;      // SCE_KERNEL_MEMBLOCK_TYPE_USER_RW
const int kNotThere = (int)0x80010002;  // no such file
const int kMaxConfig = 64 * 1024;
const int kAdded = 320;  // room for the Settings app's lines: a path (under 256), its title and line ends
const int kMinPlugin = 8 * 1024, kMaxPlugin = 1024 * 1024;  // as the updater's
const int kChunk = 16 * 1024;
const int kUx0Wait = 300;  // seconds

SceUID g_done = -1;  // signalled once the move is done
char g_own[256];     // where the plugin was loaded from
char g_next[256];    // where SceShell loads it from at the next restart

// ── Memory and files ────────────────────────────────────────────────────────
struct Block {
    SceUID uid;
    uint8_t* p;
};

// n bytes of SceShell's memory, for a moment. When it is short: another try
// every 5 seconds for a minute.
bool allocate(Block& b, int n) {
    for (int tries = 0;; tries++) {
        int rc = b.uid = ssm_sceKernelAllocMemBlock("StartScreenPlusMove", kMemUserRw, (n + 0xFFF) & ~0xFFF, NULL);
        b.p = NULL;
        if (b.uid >= 0) {
            rc = ssm_sceKernelGetMemBlockBase(b.uid, (void**)&b.p);
            if (rc >= 0 && b.p) return true;
            ssm_sceKernelFreeMemBlock(b.uid);
            b.uid = -1;
        }
        if (tries == 12) {
            logLine("migrate: no memory for %d KB (0x%08X)", (n + 1023) >> 10, (unsigned)rc);
            return false;
        }
        sceKernelDelayThread(5 * 1000 * 1000);
    }
}

void release(Block& b) {
    if (b.uid >= 0) ssm_sceKernelFreeMemBlock(b.uid);
    b.uid = -1;
    b.p = NULL;
}

int statOf(const char* path, SceIoStat& st) {
    sceClibMemset(&st, 0, sizeof(st));
    return sceIoGetstat(path, &st);
}

// The file at path into buf: how many bytes (cap means it may be bigger
// than that), or an error code.
int readAll(const char* path, uint8_t* buf, int cap) {
    const SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) return fd;
    int n = 0;
    while (n < cap) {
        const int got = sceIoRead(fd, buf + n, cap - n);
        if (got < 0) {
            n = got;
            break;
        }
        if (got == 0) break;
        n += got;
    }
    sceIoClose(fd);
    return n;
}

// name in the folder of path.
void inFolder(const char* path, const char* name, char* out, int cap) {
    int n = nameAt(path, textLength(path));
    if (n > cap - 1) n = cap - 1;
    sceClibMemcpy(out, path, n);
    sceClibSnprintf(out + n, cap - n, "%s", name);
}

uint32_t fnv(uint32_t h, const uint8_t* p, int n) {
    for (int i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

// The size and hash of the file at path, read through buf (kChunk bytes):
// 0, or an error code.
int hashFile(const char* path, uint8_t* buf, int& size, uint32_t& hash) {
    size = 0;
    hash = 2166136261u;
    const SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) return fd;
    int rc = 0;
    for (;;) {
        const int got = sceIoRead(fd, buf, kChunk);
        if (got <= 0) {
            rc = got;
            break;
        }
        hash = fnv(hash, buf, got);
        size += got;
        if (size > kMaxPlugin) {
            rc = -1;
            break;
        }
    }
    sceIoClose(fd);
    return rc;
}

// 0 when the file at path is a plugin (a signed ELF, "SCE" and a 0, of a
// sane size), else why not: an error code (kNotThere: no file), or -1.
int pluginAt(const char* path) {
    SceIoStat st;
    int rc = statOf(path, st);
    if (rc < 0) return rc;
    if (SCE_S_ISDIR(st.st_mode) || st.st_size < kMinPlugin || st.st_size > kMaxPlugin) return -1;
    uint8_t head[4] = {0, 0, 0, 0};
    rc = readAll(path, head, 4);
    if (rc != 4) return rc < 0 ? rc : -1;
    return head[0] == 'S' && head[1] == 'C' && head[2] == 'E' && head[3] == 0 ? 0 : -1;
}

// This plugin's file copied to path: written as path.new, read back (the same
// size and bytes, and a plugin), then renamed (config.txt doesn't load path
// yet, so what was there can go first). True when done.
bool copyOwnFile(const char* path) {
    Block b;
    if (!allocate(b, kChunk)) return false;
    char temp[310];
    sceClibSnprintf(temp, sizeof(temp), "%s.new", path);
    int size = 0, backSize = 0;
    uint32_t hash = 2166136261u, backHash = 0;
    const SceUID from = sceIoOpen(g_own, SCE_O_RDONLY, 0);
    const SceUID to = from >= 0 ? sceIoOpen(temp, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666) : -1;
    int rc = from < 0 ? from : to < 0 ? to : 0;
    while (rc == 0) {
        const int got = sceIoRead(from, b.p, kChunk);
        if (got <= 0) {
            rc = got;
            break;
        }
        if (size + got > kMaxPlugin) rc = -1;
        else if (sceIoWrite(to, b.p, got) != got) rc = -1;
        hash = fnv(hash, b.p, got);
        size += got;
    }
    if (to >= 0 && sceIoClose(to) < 0 && rc == 0) rc = -1;
    if (from >= 0) sceIoClose(from);
    if (rc == 0) rc = hashFile(temp, b.p, backSize, backHash);
    if (rc == 0 && (backSize != size || backHash != hash)) rc = -1;
    if (rc == 0) rc = pluginAt(temp);
    if (rc == 0) {
        sceIoRemove(path);
        rc = sceIoRename(temp, path);
    }
    if (rc < 0) sceIoRemove(temp);
    release(b);
    logLine("migrate: %s %s from %s (%d bytes, read back %d, 0x%08X)", path, rc >= 0 ? "made" : "NOT made", g_own,
            size, backSize, (unsigned)rc);
    return rc >= 0;
}

// The file at path is this plugin's, byte for byte.
bool sameAsOwn(const char* path) {
    if (pluginAt(path) != 0) return false;
    Block b;
    if (!allocate(b, kChunk)) return false;
    int size = 0, ownSize = 0;
    uint32_t hash = 0, ownHash = 0;
    const bool same = hashFile(path, b.p, size, hash) == 0 && hashFile(g_own, b.p, ownSize, ownHash) == 0 &&
                      size == ownSize && hash == ownHash;
    release(b);
    return same;
}

// ── Where the plugin was loaded from ────────────────────────────────────────
// Its own module, found by an address in its own code, so the right one even
// if a second copy of it was loaded; by its name (as 1.x's updater found it)
// if that fails. 0, or an error code; how says which way.
int ownPath(char* out, int cap, const char*& how) {
    SceKernelModuleInfo mi;
    sceClibMemset(&mi, 0, sizeof(mi));
    mi.size = sizeof(mi);
    how = "by address";
    int rc = sceKernelGetModuleIdByAddr((void*)reinterpret_cast<uintptr_t>(&ownPath));
    if (rc >= 0) rc = sceKernelGetModuleInfo(rc, &mi);
    if (rc < 0 || !mi.path[0]) {
        logLine("migrate: own module not found by address (0x%08X), by name instead", (unsigned)rc);
        how = "by name";
        tai_module_info_t ti;
        sceClibMemset(&ti, 0, sizeof(ti));
        ti.size = sizeof(ti);
        sceClibMemset(&mi, 0, sizeof(mi));
        mi.size = sizeof(mi);
        rc = taiGetModuleInfo(MODULE_NAME, &ti);
        if (rc >= 0) rc = sceKernelGetModuleInfo(ti.modid, &mi);
    }
    if (rc < 0) return rc;
    if (!mi.path[0]) return -1;
    sceClibMemcpy(out, mi.path, cap - 1);
    out[cap - 1] = 0;
    return 0;
}

// ── The memory card ─────────────────────────────────────────────────────────
// ux0 may be mounted after SceShell starts (an SD2Vita through StorageMgr):
// a look every second, for 5 minutes.
bool waitForUx0() {
    const SceInt64 start = sceKernelGetProcessTimeWide();
    SceUID d = -1;
    for (int tries = 0; tries <= kUx0Wait; tries++) {
        d = sceIoDopen("ux0:/");
        if (d >= 0) break;
        sceKernelDelayThread(1000 * 1000);
    }
    const int s = (int)((sceKernelGetProcessTimeWide() - start) / 1000000);
    if (d < 0) {
        logLine("migrate: no ux0 after %d s (0x%08X)", s, (unsigned)d);
        return false;
    }
    sceIoDclose(d);
    logLine("migrate: ux0 there after %d s", s);
    return true;
}

void moveDataFolder() {
    SceIoStat st;
    int rc = statOf(OLD_DATA_DIR, st);
    if (rc < 0 || !SCE_S_ISDIR(st.st_mode)) {
        if (rc != kNotThere) logLine("migrate: " OLD_DATA_DIR " not a folder (0x%08X): left as it is", (unsigned)rc);
        return;
    }
    rc = statOf(DATA_DIR, st);
    if (rc != kNotThere) {
        logLine("migrate: " OLD_DATA_DIR " left as it is: " DATA_DIR " is there already (0x%08X)", (unsigned)rc);
        return;
    }
    rc = sceIoRename(OLD_DATA_DIR, DATA_DIR);
    logLine("migrate: " OLD_DATA_DIR " %s " DATA_DIR " (0x%08X)", rc >= 0 ? "moved to" : "NOT moved to", (unsigned)rc);
}

// ── config.txt ──────────────────────────────────────────────────────────────
struct Config {
    const char* path;
    bool there;   // the file is there
    bool change;  // and will change
    Block mem;    // the file as it is (in), as it will be (out), and read back (check)
    uint8_t* in;
    uint8_t* out;
    uint8_t* check;
    int len, newLen;
    ConfigEdit edit;
};

// The whole config into c.mem, with room after it for its changed version
// and for reading that back: false when it isn't there or can't be read
// (logged).
bool readConfig(Config& c) {
    c.there = c.change = false;
    c.mem.uid = -1;
    c.mem.p = c.in = c.out = c.check = NULL;
    c.len = c.newLen = 0;
    SceIoStat st;
    const int rc = statOf(c.path, st);
    if (rc < 0) {
        logLine("migrate: %s not there (0x%08X)", c.path, (unsigned)rc);
        return false;
    }
    c.there = true;
    if (SCE_S_ISDIR(st.st_mode) || st.st_size > kMaxConfig) {
        logLine("migrate: %s isn't a config.txt (%d bytes): left as it is", c.path, (int)st.st_size);
        return false;
    }
    const int size = (int)st.st_size;
    if (!allocate(c.mem, 3 * (size + kAdded))) return false;
    c.in = c.mem.p;
    c.out = c.in + size + kAdded;
    c.check = c.out + size + kAdded;
    const int got = readAll(c.path, c.in, size + 1);
    if (got != size) {
        logLine("migrate: %s not read (0x%08X, %d bytes expected)", c.path, (unsigned)got, size);
        release(c.mem);
        return false;
    }
    c.len = size;
    return true;
}

// k.out with the Settings app's lines for path: its new length, or the length
// it had when they are there already or can't be added (logged).
int withSettings(Config& k, const char* path) {
    // Worked out in check, which is as big, then taken into out.
    const int n = addToTitle((const char*)k.out, k.newLen, SETTINGS, path, (char*)k.check, k.len + kAdded);
    if (n == k.newLen) return n;
    if (n < 0) {
        logLine("migrate: %s: no line for the Settings app (%s, %d)", k.path,
                n == CONFIG_NOT_READ ? "taiHEN doesn't read to its end" : "it can't be added", n);
        return k.newLen;
    }
    sceClibMemcpy(k.out, k.check, n);
    logLine("migrate: %s: %s for the Settings app too", k.path, path);
    return n;
}

// The config as it was, as BACKUP_NAME beside it: written as TEMP_NAME, read
// back, then renamed, so it is whole or not there.
int keepConfig(Config& c, const char* backup) {
    char temp[64];
    inFolder(c.path, TEMP_NAME, temp, sizeof(temp));
    const SceUID fd = sceIoOpen(temp, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    int rc = fd;
    if (fd >= 0) {
        rc = sceIoWrite(fd, c.in, c.len);
        const int closed = sceIoClose(fd);
        if (rc == c.len && closed < 0) rc = closed;
    }
    if (rc == c.len) rc = readAll(temp, c.check, c.len + 1);
    if (rc >= 0) rc = rc == c.len && !sceClibMemcmp(c.check, c.in, c.len) ? 0 : -1;
    if (rc == 0) {
        sceIoRemove(backup);
        rc = sceIoRename(temp, backup);
    }
    if (rc < 0) sceIoRemove(temp);
    return rc;
}

// n bytes at at, in the file at path as it is: nothing else of it changes.
int writeAt(const char* path, const uint8_t* p, int at, int n) {
    const SceUID fd = sceIoOpen(path, SCE_O_WRONLY, 0);
    if (fd < 0) return fd;
    int rc = (int)sceIoLseek(fd, at, SCE_SEEK_SET);
    if (rc == at) rc = sceIoWrite(fd, p, n);
    else if (rc >= 0) rc = -1;
    const int closed = sceIoClose(fd);
    return rc < 0 ? rc : rc != n ? -1 : closed < 0 ? closed : 0;
}

// c.out into its config, in place: only the bytes that differ are written (the
// old name's, one short run), then what is added at the end. The config as it
// was is kept beside it first (again: over an earlier move's; else only when
// there is none). True when the file reads back as it should; else the bytes
// that changed are put back.
bool changeConfig(Config& c, bool again) {
    char backup[64];
    inFolder(c.path, BACKUP_NAME, backup, sizeof(backup));
    SceIoStat st;
    int rc = again || statOf(backup, st) < 0 ? keepConfig(c, backup) : 0;
    if (rc < 0) {
        logLine("migrate: %s not kept as %s (0x%08X): left as it is", c.path, backup, (unsigned)rc);
        return false;
    }
    int from = 0, to = c.len;  // the bytes that change
    while (from < to && c.in[from] == c.out[from]) from++;
    while (to > from && c.in[to - 1] == c.out[to - 1]) to--;
    if (to > from) rc = writeAt(c.path, c.out + from, from, to - from);
    int added = 0;
    if (rc >= 0 && c.newLen > c.len) added = writeAt(c.path, c.out + c.len, c.len, c.newLen - c.len);
    const int got = readAll(c.path, c.check, c.newLen + 1);
    if (rc >= 0 && got >= c.len && !sceClibMemcmp(c.check, c.out, c.len)) {
        const bool all = got == c.newLen && !sceClibMemcmp(c.check, c.out, c.newLen);
        logLine("migrate: %s changed (%d bytes, %d before%s, 0x%08X); as it was: %s", c.path, got, c.len,
                all ? "" : "; the Settings app's line NOT whole", (unsigned)added, backup);
        return true;
    }
    const int back = to > from ? writeAt(c.path, c.in + from, from, to - from) : 0;
    logLine("migrate: %s not changed (0x%08X, read back %d); put back as it was (0x%08X)", c.path, (unsigned)rc, got,
            (unsigned)back);
    return false;
}

// ── Loaded as startscreenmusic.suprx: the new name ──────────────────────────
void moveFromOldName(bool ux0) {
    char newPath[300];
    inFolder(g_own, NEW_NAME, newPath, sizeof(newPath));
    Config c[2];
    char other[2][256];
    bool copy = false;
    for (int i = 0; i < 2; i++) {
        Config& k = c[i];
        k.path = kConfigs[i];
        k.there = k.change = false;
        k.mem.uid = -1;
        k.edit.renamed = k.edit.removed = 0;
        other[i][0] = 0;
        if (i == 0 && !ux0) {
            logLine("migrate: %s not read: no ux0", k.path);
            continue;
        }
        if (!readConfig(k)) continue;
        k.newLen = rewriteConfig((const char*)k.in, k.len, g_own, NEW_NAME, (char*)k.out, k.len, &k.edit);
        if (k.newLen < 0) {
            logLine("migrate: %s left as it is (%s, %d)", k.path,
                    k.newLen == CONFIG_HAS_NUL ? "a 0 byte in it" : k.newLen == CONFIG_NO_ROOM ? "no room" : "names",
                    k.newLen);
        } else if (!k.edit.renamed && !k.edit.removed) {
            logLine("migrate: %s doesn't load %s into SceShell: left as it is", k.path, g_own);
            // Listed twice: this start's other copy has made the move.
            if (configLoads((const char*)k.in, k.len, "main", newPath)) sceClibSnprintf(g_next, sizeof(g_next), "%s", newPath);
        } else {
            k.change = true;
            logLine("migrate: %s: %d line(s) to name " NEW_NAME ", %d to take out", k.path, k.edit.renamed,
                    k.edit.removed);
            if (k.edit.existingAt >= 0) {
                const int n = k.edit.existingLen < 255 ? k.edit.existingLen : 255;
                sceClibMemcpy(other[i], k.in + k.edit.existingAt, n);
                other[i][n] = 0;
            }
            if (k.edit.renamed) {
                copy = true;
            } else {
                // Taking the line out leaves SceShell loading the other file:
                // only if that one is a plugin.
                const int rc = pluginAt(other[i]);
                if (rc != 0) {
                    logLine("migrate: %s: SceShell's other line names %s, not a plugin (0x%08X): left as it is",
                            k.path, other[i], (unsigned)rc);
                    k.change = false;
                }
            }
        }
        if (!k.change) release(k.mem);
    }
    // The new file, beside the old one. One already there (left by a move cut
    // short, perhaps of an older version) is kept only when it is this one.
    if (copy) {
        const bool kept = sameAsOwn(newPath);
        if (kept) logLine("migrate: %s is there already: kept", newPath);
        if (!kept && !copyOwnFile(newPath))
            for (int i = 0; i < 2; i++)
                if (c[i].change && c[i].edit.renamed) {
                    logLine("migrate: %s left as it is: no %s", c[i].path, newPath);
                    c[i].change = false;
                    release(c[i].mem);
                }
    }
    // The configs. Which file loads at the next start comes from the one
    // taiHEN read: the first that loaded this file.
    const int taihens = c[0].edit.renamed || c[0].edit.removed ? 0 : 1;
    for (int i = 0; i < 2; i++) {
        Config& k = c[i];
        if (!k.change) continue;
        // Its lines for the Settings app (where the line was taken out, the
        // other file adds its own).
        if (k.edit.renamed) k.newLen = withSettings(k, newPath);
        if (changeConfig(k, k.edit.renamed > 0) && i == taihens) {
            if (k.edit.renamed) sceClibSnprintf(g_next, sizeof(g_next), "%s", newPath);
            else sceClibSnprintf(g_next, sizeof(g_next), "%s", other[i]);
            logLine("migrate: the next start loads %s; %s goes after it", g_next, g_own);
        }
        release(k.mem);
    }
}

// ── The Settings app loads it too ───────────────────────────────────────────
void addToSettings(bool ux0) {
    for (int i = 0; i < 2; i++) {
        Config k;
        k.path = kConfigs[i];
        if ((i == 0 && !ux0) || !readConfig(k)) continue;
        if (configLoads((const char*)k.in, k.len, "main", g_own)) {
            sceClibMemcpy(k.out, k.in, k.len);
            k.newLen = k.len;
            k.newLen = withSettings(k, g_own);
            if (k.newLen > k.len) changeConfig(k, false);
        }
        release(k.mem);
    }
}

// ── Loaded as StartScreenPlus.suprx: the old file's last boot is over ───────
void removeLeft(const char* path) {
    SceIoStat st;
    if (statOf(path, st) < 0 || SCE_S_ISDIR(st.st_mode)) return;
    const int rc = sceIoRemove(path);
    logLine("migrate: %s %s (0x%08X)", path, rc >= 0 ? "deleted" : "NOT deleted", (unsigned)rc);
}

void tidyOldFile(bool ux0) {
    char oldPath[300], left[310];
    inFolder(g_own, OLD_NAME, oldPath, sizeof(oldPath));
    // What an update or a move cut short left.
    sceClibSnprintf(left, sizeof(left), "%s.old", oldPath);
    removeLeft(left);
    sceClibSnprintf(left, sizeof(left), "%s.new", oldPath);
    removeLeft(left);
    sceClibSnprintf(left, sizeof(left), "%s.new", g_own);
    removeLeft(left);
    for (int i = ux0 ? 0 : 1; i < 2; i++) {
        inFolder(kConfigs[i], TEMP_NAME, left, sizeof(left));
        removeLeft(left);
    }
    SceIoStat st;
    int rc = statOf(oldPath, st);
    if (rc < 0 || SCE_S_ISDIR(st.st_mode)) {
        if (rc != kNotThere) logLine("migrate: %s not looked at (0x%08X)", oldPath, (unsigned)rc);
        else
            for (int i = 0; i < 3; i++) removeLeft(kOldFiles[i]);
        return;
    }
    if (!ux0) {
        logLine("migrate: %s kept for now: no ux0 to read %s", oldPath, kConfigs[0]);
        return;
    }
    for (int i = 0; i < 2; i++) {
        Config k;
        k.path = kConfigs[i];
        if (!readConfig(k)) {
            if (!k.there) continue;  // not there: it names nothing
            logLine("migrate: %s kept: %s not read", oldPath, k.path);
            return;
        }
        const bool names = configNames((const char*)k.in, k.len, oldPath);
        release(k.mem);
        if (names) {
            logLine("migrate: %s kept: %s still names it", oldPath, k.path);
            return;
        }
    }
    // The plugin itself last: while it is there, this is tried again.
    for (int i = 0; i < 3; i++) removeLeft(kOldFiles[i]);
    rc = sceIoRemove(oldPath);
    logLine("migrate: %s has served its last start: %s (0x%08X)", oldPath, rc >= 0 ? "deleted" : "NOT deleted",
            (unsigned)rc);
}

int migrateThread(SceSize, void*) {
    const char* how = "";
    const int rc = ownPath(g_own, sizeof(g_own), how);
    if (rc < 0) {
        logLine("migrate: own path not found (0x%08X): nothing moved", (unsigned)rc);
    } else {
        sceClibSnprintf(g_next, sizeof(g_next), "%s", g_own);
        logLine("migrate: Start Screen Plus %s loaded from %s (found %s)", SSM_VERSION, g_own, how);
        const bool ux0 = waitForUx0();
        if (ux0) moveDataFolder();
        const int n = textLength(g_own);
        if (hasName(g_own, n, OLD_NAME)) moveFromOldName(ux0);
        else if (hasName(g_own, n, NEW_NAME)) tidyOldFile(ux0);
        else logLine("migrate: loaded under another name: its line in config.txt left as it is");
        if (!hasName(g_own, n, OLD_NAME)) addToSettings(ux0);
    }
    if (g_done >= 0) sceKernelSignalSema(g_done, 1);
    return sceKernelExitDeleteThread(0);
}

}  // namespace

void startMigration() {
    g_done = sceKernelCreateSema("StartScreenPlusMoved", 0, 0, 1, NULL);
    const SceUID t = sceKernelCreateThread("StartScreenPlusMove", migrateThread, 0x10000100, 0x4000, 0, 0, NULL);
    const int rc = t >= 0 ? sceKernelStartThread(t, 0, NULL) : t;
    if (rc < 0) {
        logLine("migrate: thread not started (0x%08X)", (unsigned)rc);
        if (t >= 0) sceKernelDeleteThread(t);
        if (g_done >= 0) sceKernelSignalSema(g_done, 1);
    }
}

void waitForMigration() {
    if (g_done >= 0 && sceKernelWaitSema(g_done, 1, NULL) >= 0) sceKernelSignalSema(g_done, 1);
}

bool nextBootPath(char* out, int cap) {
    waitForMigration();
    if (g_next[0]) {
        sceClibSnprintf(out, cap, "%s", g_next);
        return true;
    }
    const char* how = "";
    return ownPath(out, cap, how) >= 0;
}
