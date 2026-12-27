// The update from Start Screen Music, run by every make: 1.1.5's updater (its
// file steps) and src/migrate.cpp itself, start after start, with the power
// going at every single file step (before it, halfway through a write, after
// it), and then a second time while it puts itself right. taiHEN's own parser
// says what each start loads. At every start: every other plugin loads, and
// the Vita is never without a config.txt. In the end: Start Screen Plus, once,
// under its own name, in SceShell and in Settings, and nothing of the old left.
// usage: test_power_cut [log: the first case, start by start, with its log]
#include <taihen/parser.h>

#include <map>
#include <string>
#include <vector>

#define SSM_VERSION "2.0"
#include "migrate.cpp"

namespace {

typedef std::map<std::string, std::string> Files;  // folders end in /
struct Cut {};

Files g_files;
int g_step, g_cutAt, g_cutHow;  // how: 0 before the step, 1 halfway, 2 after it
int g_space;                    // bytes ur0 can hold, or -1: plenty
bool g_ux0;                     // there once SceShell runs
std::string g_running;          // the plugin's path
bool g_talk;
struct Open {
    std::string path;
    size_t at;
    bool write;
};
std::map<int, Open> g_open;
int g_nextFd;

std::string key(const char* p) {  // as samePath compares
    std::string o;
    for (; *p; p++) {
        const char c = *p >= 'A' && *p <= 'Z' ? (char)(*p + 32) : *p;
        if (c == '/' && !o.empty() && (o.back() == '/' || o.back() == ':')) continue;
        o += c;
    }
    return o;
}
bool gone(const std::string& k) { return !g_ux0 && k.compare(0, 4, "ux0:") == 0; }
bool isFolder(const std::string& k) { return g_files.count(k + "/") != 0; }
size_t ur0Used() {
    size_t used = 0;
    for (const auto& x : g_files)
        if (x.first.compare(0, 4, "ur0:") == 0) used += x.second.size();
    return used;
}

// One more file step; true when it is to happen by halves.
bool before() {
    g_step++;
    if (g_step == g_cutAt && g_cutHow == 0) throw Cut();
    return g_step == g_cutAt && g_cutHow == 1;
}
void after() {
    if (g_step == g_cutAt) throw Cut();
}

}  // namespace

void logLine(const char* fmt, ...) {
    if (!g_talk) return;
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
}

SceUID sceIoOpen(const char* path, int flags, int) {
    const std::string k = key(path);
    if (gone(k) || isFolder(k)) return kNotThere;
    if (!g_files.count(k) && !(flags & SCE_O_CREAT)) return kNotThere;
    if ((flags & SCE_O_TRUNC) || !g_files.count(k)) {
        before();
        g_files[k] = "";
        after();
    }
    g_open[++g_nextFd] = {k, 0, (flags & SCE_O_WRONLY) != 0};
    return g_nextFd;
}
int sceIoRead(SceUID fd, void* p, SceSize n) {
    Open& o = g_open.at(fd);
    const std::string& f = g_files[o.path];
    const size_t left = o.at < f.size() ? f.size() - o.at : 0;
    if (n > left) n = (SceSize)left;
    memcpy(p, f.data() + o.at, n);
    o.at += n;
    return (int)n;
}
int sceIoWrite(SceUID fd, const void* p, SceSize n) {
    Open& o = g_open.at(fd);
    if (!o.write) return -1;
    std::string& f = g_files[o.path];
    const size_t grow = o.at + n > f.size() ? o.at + n - f.size() : 0;
    if (g_space >= 0 && o.path.compare(0, 4, "ur0:") == 0 && ur0Used() + grow > (size_t)g_space)
        return (int)0x8001001C;  // no space left
    // Halfway: a file that grows, by half; bytes changed in place, only where
    // they run over a sector's end (a sector is written whole or not at all).
    size_t part = n;
    if (before()) part = grow ? n / 2 : 512 - o.at % 512 < n ? 512 - o.at % 512 : n;
    if (o.at + part > f.size()) f.resize(o.at + part);
    memcpy(&f[0] + o.at, p, part);
    o.at += part;
    after();
    return (int)n;
}
SceOff sceIoLseek(SceUID fd, SceOff at, int) { return (SceOff)(g_open.at(fd).at = (size_t)at); }
int sceIoClose(SceUID fd) { return g_open.erase(fd) ? 0 : -1; }
int sceIoRemove(const char* path) {
    const std::string k = key(path);
    if (gone(k) || !g_files.count(k)) return kNotThere;
    before();
    g_files.erase(k);
    after();
    return 0;
}
// A name that is taken is refused, the stricter of what the Vita may do.
int sceIoRename(const char* from, const char* to) {
    const std::string a = key(from), b = key(to);
    if (gone(a) || (!g_files.count(a) && !isFolder(a))) return kNotThere;
    if (g_files.count(b) || isFolder(b)) return (int)0x80010011;
    before();
    Files next;
    for (const auto& x : g_files) {
        const bool in = x.first == a || x.first.compare(0, a.size() + 1, a + "/") == 0;
        next[in ? b + x.first.substr(a.size()) : x.first] = x.second;
    }
    g_files = next;
    after();
    return 0;
}
int sceIoGetstat(const char* path, SceIoStat* st) {
    const std::string k = key(path);
    if (gone(k)) return kNotThere;
    st->st_mode = isFolder(k) ? 1 : 0;
    if (st->st_mode) return 0;
    if (!g_files.count(k)) return kNotThere;
    st->st_size = (SceOff)g_files[k].size();
    return 0;
}
int sceIoMkdir(const char*, int) { return 0; }
SceUID sceIoDopen(const char*) { return g_ux0 ? 1 : kNotThere; }
int sceIoDclose(SceUID) { return 0; }
int sceKernelGetModuleIdByAddr(void*) { return 1; }
int sceKernelGetModuleInfo(SceUID, SceKernelModuleInfo* mi) {
    snprintf(mi->path, sizeof(mi->path), "%s", g_running.c_str());
    return 0;
}
std::vector<std::vector<uint8_t>> g_blocks;
extern "C" SceUID ssm_sceKernelAllocMemBlock(const char*, int, SceSize size, const void*) {
    g_blocks.emplace_back(size);
    return (SceUID)g_blocks.size() - 1;
}
extern "C" int ssm_sceKernelFreeMemBlock(SceUID uid) {
    std::vector<uint8_t>().swap(g_blocks[(size_t)uid]);
    return 0;
}
extern "C" int ssm_sceKernelGetMemBlockBase(SceUID uid, void** base) {
    *base = g_blocks[(size_t)uid].data();
    return 0;
}

namespace {

// ── The Vita, start after start ─────────────────────────────────────────────
std::string plugin(char version) { return std::string("SCE\0", 4) + std::string(20000, version); }
void collect(const char* path, void* list) { static_cast<std::vector<std::string>*>(list)->push_back(path); }
std::vector<std::string> loads(const std::string& config, const char* title) {
    std::vector<std::string> list;
    taihen_config_parse(config.c_str(), title, collect, &list);
    return list;
}
bool ours(const std::string& p) {
    return hasName(p.c_str(), (int)p.size(), OLD_NAME) || hasName(p.c_str(), (int)p.size(), NEW_NAME);
}
// Our line half changed, across a sector's end: it names no file.
bool torn(const std::string& p) { return !ours(p) && key(p.c_str()).find("tai/startscreen") != std::string::npos; }
std::vector<std::string> others(const std::string& config, const char* title) {
    std::vector<std::string> list;
    for (const std::string& p : loads(config, title))
        if (!ours(p) && !torn(p)) list.push_back(p);
    return list;
}

// Start Screen Music's updater once it has GitHub's answer: 1.0 to 1.1.5 all
// take these steps.
#define OLD_GUARD "ur0:tai/startscreenmusic_update.txt"
void install(const std::string& path, const std::string& next) {
    const std::string temp = path + ".new", old = path + ".old";
    SceUID fd = sceIoOpen(temp.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0);
    bool done = fd >= 0;
    for (size_t at = 0; done && at < next.size(); at += 16384) {
        const size_t n = next.size() - at < 16384 ? next.size() - at : 16384;
        done = sceIoWrite(fd, next.data() + at, (SceSize)n) == (int)n;
    }
    if (fd >= 0) sceIoClose(fd);
    if (done) {
        sceIoRemove(old.c_str());
        done = sceIoRename(path.c_str(), old.c_str()) >= 0;
        if (done && sceIoRename(temp.c_str(), path.c_str()) < 0) {
            sceIoRename(old.c_str(), path.c_str());
            done = false;
        }
        if (done) sceIoRemove(old.c_str());
    }
    if (!done) {
        sceIoRemove(temp.c_str());
        return;
    }
    fd = sceIoOpen(OLD_GUARD, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0);
    if (fd >= 0) {
        sceIoWrite(fd, "done", 4);
        sceIoClose(fd);
    }
}

struct Case {
    const char* name;
    const char* ur0;   // ur0:tai/config.txt, or NULL
    const char* ux0;   // ux0:tai/config.txt, or NULL
    bool ux0AtBoot;    // taiHEN sees ux0 (a Sony card); else it comes later (an SD2Vita)
    bool ux0Later;     // SceShell sees ux0
    const char* old;   // where Start Screen Music is
    const char* extra; // a Start Screen Plus there already, or NULL
    const char* end;   // where Start Screen Plus is in the end
};
#define KERNEL "*KERNEL\nur0:tai/storagemgr.skprx\n"
#define REST "*NPXS10015\nur0:tai/henkaku.suprx\n*NPXS10016\nur0:tai/henkaku.suprx\n"
#define FILL "............................................................................................................"
#define OLD_FILE "ur0:tai/startscreenmusic.suprx"
#define NEW_FILE "ur0:tai/startscreenplus.suprx"
const Case kCases[] = {
    {"ur0", KERNEL "*main\nur0:tai/henkaku.suprx\n" OLD_FILE "\nur0:tai/shellbat.suprx\n" REST, NULL, false, true, OLD_FILE, NULL, NEW_FILE},
    {"no memory card", KERNEL "*main\n" OLD_FILE "\n" REST, NULL, false, false, OLD_FILE, NULL, NEW_FILE},
    {"CRLF, no last line end", "*KERNEL\r\nur0:tai/storagemgr.skprx\r\n*main\r\n\t" OLD_FILE " \r\nur0:tai/shellbat.suprx", NULL, false, true, OLD_FILE, NULL, NEW_FILE},
    {"CR only", "*KERNEL\rur0:tai/storagemgr.skprx\r*main\r" OLD_FILE "\rur0:tai/shellbat.suprx\r", NULL, false, true, OLD_FILE, NULL, NEW_FILE},
    {"ux0", KERNEL "*main\nur0:tai/henkaku.suprx\n", KERNEL "*main\nux0:tai/startscreenmusic.suprx\nux0:tai/shellbat.suprx\n" REST, true, true, "ux0:tai/startscreenmusic.suprx", NULL, "ux0:tai/startscreenplus.suprx"},
    {"both configs", KERNEL "*main\n" OLD_FILE "\n", KERNEL "*main\n" OLD_FILE "\n" REST, true, true, OLD_FILE, NULL, NEW_FILE},
    {"ux0's config not read by taiHEN", KERNEL "*main\n" OLD_FILE "\n" REST, KERNEL "*main\nux0:tai/shellbat.suprx\n", false, true, OLD_FILE, NULL, NEW_FILE},
    {"a commented line too", KERNEL "*main\n#" OLD_FILE "\n" OLD_FILE "\nur0:tai/shellbat.suprx\n", NULL, false, true, OLD_FILE, NULL, NEW_FILE},
    {"twice", KERNEL "*main\n" OLD_FILE "\nur0:tai/shellbat.suprx\n" OLD_FILE "\n", NULL, false, true, OLD_FILE, NULL, NEW_FILE},
    {"both names", KERNEL "*main\n" OLD_FILE "\nur0:tai/StartScreenPlus.suprx\nur0:tai/shellbat.suprx\n", NULL, false, true, OLD_FILE, NEW_FILE, NEW_FILE},
    {"another folder", KERNEL "*main\nur0:/plugins/StartScreenMusic.suprx\n" REST, NULL, false, true, "ur0:plugins/startscreenmusic.suprx", NULL, "ur0:plugins/startscreenplus.suprx"},
    {"its line across two sectors", KERNEL "#" FILL FILL "\n#..............." FILL FILL "\n*main\n" OLD_FILE "\nur0:tai/shellbat.suprx\n" REST, NULL, false, true, OLD_FILE, NULL, NEW_FILE},
    {"under *ALL", KERNEL "*ALL\n" OLD_FILE "\n*main\nur0:tai/shellbat.suprx\n", NULL, false, true, OLD_FILE, NULL, NEW_FILE},
};

int g_failed;
long g_runs, g_holes, g_torn;
void fail(const Case& c, const std::string& what, const std::string& where) {
    if (++g_failed > 6) return;
    printf("power_cut: %s, %s: %s\n", c.name, where.c_str(), what.c_str());
    for (const auto& x : g_files) printf("  %s (%zu)\n", x.first.c_str(), x.second.size());
    for (const char* p : {"ux0:tai/config.txt", "ur0:tai/config.txt"})
        if (g_files.count(p)) printf("--- %s\n%s---\n", p, g_files[p].c_str());
}

void setUp(const Case& c) {
    g_files.clear();
    if (c.ur0) g_files["ur0:tai/config.txt"] = c.ur0;
    if (c.ux0) g_files["ux0:tai/config.txt"] = c.ux0;
    g_files[c.old] = plugin('1');
    if (c.extra) g_files[c.extra] = plugin('2');
    for (const char* f : kOldFiles)
        if (key(f) != OLD_GUARD) g_files[key(f)] = "old";
    g_files["ux0:data/startscreenmusic/"] = "";
    g_files["ux0:data/startscreenmusic/library.bin"] = "songs";
    g_space = -1;
}

const char* configPath(const Case& c) {
    return c.ux0AtBoot && g_files.count("ux0:tai/config.txt") ? "ux0:tai/config.txt" : "ur0:tai/config.txt";
}

// One start: what taiHEN loads runs. False when the power went. ran: how many
// of ours did; next: the file migrate.cpp says the next start loads.
bool start(const Case& c, int cutAt, int how, int& ran, std::string* next) {
    g_step = 0;
    g_cutAt = cutAt;
    g_cutHow = how;
    g_open.clear();
    g_blocks.clear();
    g_ux0 = c.ux0Later || c.ux0AtBoot;
    std::vector<std::string> run;
    std::vector<char> version;
    for (const std::string& p : loads(g_files[configPath(c)], "main")) {
        const auto f = g_files.find(key(p.c_str()));
        if (!ours(p) || f == g_files.end() || f->second.size() != plugin('1').size()) continue;
        run.push_back(p);
        version.push_back(f->second[4]);
    }
    ran = (int)run.size();
    try {
        for (size_t i = 0; i < run.size(); i++) {
            g_running = run[i];
            if (version[i] == '1') {
                if (!g_files.count(OLD_GUARD)) install(run[i], plugin('2'));
                continue;
            }
            g_own[0] = g_next[0] = 0;
            migrateThread(0, NULL);
            if (next) *next = g_next;
        }
    } catch (Cut&) {
        return false;
    }
    return true;
}

// What must be so whenever the Vita starts. False only in 1.1.5's own gap:
// its plugin between its two names.
bool healthy(const Case& c, const std::string& where) {
    for (int i = 0; i < 2; i++) {
        const char* was = i ? c.ux0 : c.ur0;
        const char* path = i ? "ux0:tai/config.txt" : "ur0:tai/config.txt";
        if (!was) continue;
        if (!g_files.count(path)) {
            fail(c, std::string("no ") + path, where);
            continue;
        }
        for (const char* t : {"KERNEL", "main", "NPXS10016", "PCSE00001"})
            if (others(g_files[path], t) != others(was, t))
                fail(c, std::string("other plugins not as they were for ") + t, where);
        // (A line cut short here names a file that isn't there.)
        const std::vector<std::string> a = others(g_files[path], "NPXS10015"), b = others(was, "NPXS10015");
        if (a.size() < b.size() || !std::equal(b.begin(), b.end(), a.begin()))
            fail(c, "other plugins not as they were for Settings", where);
    }
    return g_files.count(c.old) || g_files.count(c.end) || !g_files.count(std::string(c.old) + ".old");
}

void finished(const Case& c, const std::string& where) {
    const std::string config = g_files[configPath(c)];
    int shell = 0, settings = 0;
    for (const std::string& p : loads(config, "main"))  // (a line may name an old file that is gone: nothing loads)
        if (ours(p) && g_files.count(key(p.c_str()))) shell += key(p.c_str()) == c.end ? 1 : 100;
    for (const std::string& p : loads(config, "NPXS10015")) settings += key(p.c_str()) == c.end;
    if (shell != 1 || settings != 1)
        fail(c, "loaded " + std::to_string(shell) + " times by SceShell, " + std::to_string(settings) + " by Settings", where);
    if (g_files[c.end] != plugin('2')) fail(c, "not 2.0", where);
    // The other config, when the power went before its turn, still names the old
    // file: it stays, for the day taiHEN reads that one.
    bool named = false;
    for (const char* p : {"ux0:tai/config.txt", "ur0:tai/config.txt"})
        for (const std::string& l : loads(g_files.count(p) ? g_files[p] : "", "main")) named = named || key(l.c_str()) == c.old;
    for (const auto& x : g_files) {
        const std::string& f = x.first;
        if (named && f.find("tai/startscreenmusic") != std::string::npos && f.find(".new") == std::string::npos) continue;
        // Without ux0 its config can't be read, so the old files stay.
        if (!g_ux0 && (f.compare(0, 4, "ux0:") == 0 || f.find("startscreenmusic") != std::string::npos)) continue;
        if (f.find(".new") != std::string::npos || f.find(".old") != std::string::npos ||
            f.find("startscreenmusic") != std::string::npos)
            fail(c, "left behind: " + f, where);
    }
    std::string backup = configPath(c);
    const char* was = backup[1] == 'x' ? c.ux0 : c.ur0;
    backup.replace(backup.size() - 10, 10, BACKUP_NAME);
    // (Letters in any case: the power gone halfway through "StartScreenPlus" can
    // leave "StartScreenmusic", still the old file to the Vita, and the config is
    // kept again as it is then.)
    if (key(g_files[key(backup.c_str())].c_str()) != key(was)) fail(c, "the config kept isn't the one there was", where);
    if (g_ux0 && g_files["ux0:data/startscreenplus/library.bin"] != "songs") fail(c, "the song library didn't move", where);
}

// Starts until nothing changes any more.
void settle(const Case& c, const std::string& where) {
    std::string next;
    for (int i = 0; i < 8; i++) {
        if (!healthy(c, where)) {
            g_holes++;
            return;
        }
        for (const std::string& p : loads(g_files[configPath(c)], "main"))
            if (torn(p)) {
                g_torn++;
                return;
            }
        const Files was = g_files;
        const std::string expected = next;
        int ran;
        next.clear();
        start(c, 0, 0, ran, &next);
        if (!ran) return fail(c, "neither runs", where);
        if (!expected.empty() && ran == 1 && key(expected.c_str()) != key(g_running.c_str()))
            fail(c, "the next start was to load " + expected + ", but it loaded " + g_running, where);
        if (g_files == was) return finished(c, where);
    }
    fail(c, "never settles", where);
}

// Every step of every start cut, in turn, and depth more cuts after it.
void cuts(const Case& c, int depth, const std::string& where) {
    for (int n = 0; n < 6; n++) {
        const Files before = g_files;
        int ran;
        start(c, 0, 0, ran, NULL);
        const int steps = g_step;
        const Files done = g_files;
        for (int k = 1; k <= steps; k++)
            for (int how = 0; how < 3; how++) {
                g_files = before;
                start(c, k, how, ran, NULL);
                const Files cut = g_files;
                const std::string at = where + "start " + std::to_string(n + 1) + " step " + std::to_string(k) + "." + std::to_string(how);
                g_runs++;
                settle(c, at);
                g_files = cut;
                if (depth && healthy(c, at)) cuts(c, depth - 1, at + ", then ");
            }
        g_files = done;
        if (done == before) break;
    }
}

}  // namespace

int main(int argc, char**) {
    if (argc > 1) {
        g_talk = true;
        setUp(kCases[0]);
        for (int i = 0, ran; i < 4; i++) {
            printf("--- start %d\n", i + 1);
            start(kCases[0], 0, 0, ran, NULL);
        }
        printf("---\n%s---\n", g_files["ur0:tai/config.txt"].c_str());
        return 0;
    }
    for (const Case& c : kCases) {
        const long runs = g_runs, holes = g_holes, across = g_torn;
        const int failed = g_failed;
        setUp(c);
        settle(c, "no cut");
        setUp(c);
        cuts(c, 1, "");
        // Room on ur0, from none to plenty: what fits happens, nothing breaks,
        // and with room again it finishes.
        for (int room = 0; room < 64000; room += room < 1200 ? 40 : 1000) {
            const std::string at = "room for " + std::to_string(room);
            setUp(c);
            g_space = (int)ur0Used() + room;
            for (int i = 0, ran; i < 5; i++) {
                healthy(c, at);
                start(c, 0, 0, ran, NULL);
                if (!ran) fail(c, "neither runs", at);
            }
            g_space = -1;
            settle(c, at + ", then plenty");
        }
        printf("  %-4s %-32s %ld power cuts, %ld in Start Screen Music's own gap, %ld across two sectors\n", g_failed == failed ? "ok" : "FAIL",
               c.name, g_runs - runs, g_holes - holes, g_torn - across);
        if (std::string(c.name).find("across") == std::string::npos ? g_torn != across : g_torn == across)
            fail(c, "the line across two sectors not as expected", c.name);
    }
    // An older copy left under the new name (a move cut short, then an update
    // under the old name) doesn't come back in place of the newer one.
    setUp(kCases[0]);
    g_files[kCases[0].old] = plugin('2');
    g_files[kCases[0].end] = plugin('0');
    settle(kCases[0], "an older copy there");
    if (g_failed) {
        printf("power_cut: %d check(s) FAILED\n", g_failed);
        return 1;
    }
    printf("power_cut: %ld power cuts: every start loads every other plugin, and all but %ld (Start Screen Music's own gap) and %ld (the line half changed across two sectors) end in Start Screen Plus\n",
           g_runs, g_holes, g_torn);
    return 0;
}
