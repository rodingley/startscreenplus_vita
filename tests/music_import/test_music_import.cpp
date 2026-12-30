// Songs downloaded in YouTube Music homebrew into the Music app, run by every
// make: src/m4a.cpp and src/music_import.cpp themselves, on a memory card in
// memory, with Sony's service played by a stand-in that does what the real one
// was read to do (a copy in ux0:music/<two letters>, then a row in its
// database, with a journal while it writes).
// - The M4A: every box's size, every sample found through the index and
//   compared with the AAC file's own, the times, the tags and the cover; then
//   20000 damaged AAC files.
// - The app's list: each way JSON writes a letter, cut at every byte, damaged.
// - The power going at every file step of adding two songs, and a second time
//   while it puts itself right: in the end both are in the Music app, once,
//   whole, and nothing is left over.
// - What the user does: deleting, downloading again, another app running, a
//   full card, a song Sony won't take.
// - The thread, second by second: when it looks, and that it leaves the card
//   alone in the first minute, with the app closed and while a game runs.
// usage: test_music_import <folder with the sample files>
//        test_music_import m4a <aac> <jpg> <out.m4a>   (one file, for ffprobe)
#include <map>
#include <random>
#include <string>
#include <vector>

#include <psp2/kernel/threadmgr.h>
int passTime(unsigned us);
#define sceKernelDelayThread passTime
inline int sceKernelGetThreadId() { return 1; }
int g_priority = 191;
inline int sceKernelChangeThreadPriority(int, int p) { return g_priority = p, 0; }
// The notification (src/song_notice.cpp), counted.
int g_notices, g_noticeKind;
char g_noticeTitle[256];
void songNoticePost(int kind, const char* title) {
    g_notices++;
    g_noticeKind = kind;
    snprintf(g_noticeTitle, sizeof(g_noticeTitle), "%s", title);
}
#include "music_import.cpp"
#undef sceKernelDelayThread

typedef std::string Str;
struct Cut {};

namespace {

// ── The card ───────────────────────────────────────────────────────────────
struct Open {
    Str path;
    size_t at;
    bool write;
};
struct Folder {
    std::vector<Str> names;
    size_t at;
};
std::map<Str, Str> g_files;
std::map<Str, int> g_dates;
std::map<int, Open> g_open;
std::map<int, Folder> g_folders;
int g_nextFd, g_clock, g_step, g_cutAt, g_cutHow;
int g_cardUses;     // files asked for
bool g_appOpen = true;  // the downloads' own app
long g_space = -1;  // bytes the card can still take, or -1: plenty
bool g_talk;

bool before() {
    g_step++;
    if (g_step == g_cutAt && g_cutHow == 0) throw Cut();
    return g_step == g_cutAt && g_cutHow == 1;
}
void after() {
    if (g_step == g_cutAt) throw Cut();
}
bool isFolder(const Str& k) { return g_files.count(k + "/") != 0; }

// ── Sony's side ────────────────────────────────────────────────────────────
int g_answer;       // what the service says next, 0: it adds the song
bool g_leaves;      // it leaves half a file when it says no
int g_asks;         // how often it was asked
bool g_otherApp, g_otherAppSoon, g_lowBattery, g_background, g_noCategory;
bool g_noExport;

const Str kDb = "ux0:mms/music/AVContent.db", kJournal = kDb + "-journal";
void openDb() {  // as SQLite does: what was half written is taken back
    if (g_files.count(kJournal)) {
        const Str was = g_files[kJournal];
        before();
        g_files[kDb] = was;
        after();
        before();
        g_files.erase(kJournal);
        after();
    }
}

int fakeExport(const char* path, const void* param, void*, CancelFn cancel, ProgressFn told, void*, char* out, SceSize cap) {
    g_asks++;
    told(NULL, 0), told(NULL, 90);
    for (int i = 0; i < 128; i++)
        if (((const char*)param)[i]) return (int)0x80105301;
    const Str from = path, name = from.substr(from.rfind('/') + 1);
    if (!g_files.count(from) || from.size() < 5 || from.substr(from.size() - 4) != ".m4a") return (int)0x80105302;
    const Str data = g_files[from], dir = "ux0:music/bc", to = dir + "/" + name;
    if (g_answer && !g_leaves) return g_answer;
    if (!isFolder(dir)) before(), g_files[dir + "/"] = "", after();
    for (int half = 1; half <= 2; half++) {
        before();
        g_files[to] = data.substr(0, data.size() * half / 2);
        after();
        if (g_answer) return g_answer;
        for (int i = 0; i < 16; i++)
            if (cancel(NULL)) return (int)0x8010530A;
        if (g_otherAppSoon) g_otherApp = true;
    }
    openDb();
    before();
    g_files[kJournal] = g_files[kDb];
    after();
    const Str row = "music0:/bc/" + name + "\n";
    if (before()) {
        g_files[kDb] += row.substr(0, row.size() / 2);
        throw Cut();
    }
    g_files[kDb] += row;
    after();
    before();
    g_files.erase(kJournal);
    after();
    snprintf(out, cap, "music0:/bc/%s", name.c_str());
    return 0;
}
int g_exportLoaded;  // how often, less the times it was let go

int g_failed;
void check(bool ok, const Str& what) {
    if (ok) return;
    if (g_failed++ < 20) printf("WRONG: %s\n", what.c_str());
}

}  // namespace

void waitForMigration() {}
void logLine(const char* fmt, ...) {
    if (!g_talk) return;
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
}
SceUID sceIoOpen(const char* path, int flags, int) {
    g_cardUses++;
    const Str k = path;
    if (isFolder(k)) return kNotThere;
    const bool there = g_files.count(k) != 0;
    if (!there && !(flags & SCE_O_CREAT)) return kNotThere;
    if (!there || flags & SCE_O_TRUNC) {
        if (!there && !isFolder(k.substr(0, k.rfind('/')))) return kNotThere;
        before();
        g_files[k] = "";
        g_dates[k] = ++g_clock;
        after();
    }
    g_open[++g_nextFd] = {k, 0, (flags & SCE_O_WRONLY) != 0};
    return g_nextFd;
}
int sceIoRead(SceUID fd, void* p, SceSize n) {
    Open& o = g_open.at(fd);
    const Str& f = g_files[o.path];
    const size_t left = o.at < f.size() ? f.size() - o.at : 0;
    if (n > left) n = (SceSize)left;
    memcpy(p, f.data() + o.at, n);
    o.at += n;
    return (int)n;
}
int sceIoWrite(SceUID fd, const void* p, SceSize n) {
    Open& o = g_open.at(fd);
    if (!o.write) return -1;
    Str& f = g_files[o.path];
    const size_t grow = o.at + n > f.size() ? o.at + n - f.size() : 0;
    if (g_space >= 0 && (long)grow > g_space) return (int)0x8001001C;
    if (g_space >= 0) g_space -= (long)grow;
    const size_t part = before() ? n / 2 : n;
    if (o.at + part > f.size()) f.resize(o.at + part);
    memcpy(&f[0] + o.at, p, part);
    g_dates[o.path] = ++g_clock;
    after();
    o.at += part;
    return (int)n;
}
SceOff sceIoLseek(SceUID fd, SceOff at, int from) {
    Open& o = g_open.at(fd);
    return (SceOff)(o.at = (size_t)(from == SCE_SEEK_END ? (SceOff)g_files[o.path].size() + at : at));
}
int sceIoClose(SceUID fd) { return g_open.erase(fd) ? 0 : -1; }
int sceIoMkdir(const char* path, int) {
    if (isFolder(path)) return (int)0x80010011;
    before();
    g_files[Str(path) + "/"] = "";
    after();
    return 0;
}
int sceIoRemove(const char* path) {
    if (!g_files.count(path)) return kNotThere;
    before();
    if (g_space >= 0) g_space += (long)g_files[path].size();  // as a card gives it back
    g_files.erase(path);
    after();
    return 0;
}
int sceIoGetstat(const char* path, SceIoStat* st) {
    g_cardUses++;
    memset(st, 0, sizeof(*st));
    if (isFolder(path)) return st->st_mode = 1, 0;
    if (!g_files.count(path)) return kNotThere;
    st->st_size = (SceOff)g_files[path].size();
    st->st_mtime.year = 2026, st->st_mtime.month = 12, st->st_mtime.day = 27;
    st->st_mtime.second = (unsigned short)(g_dates[path] % 60), st->st_mtime.microsecond = (unsigned)g_dates[path];
    return 0;
}
SceUID sceIoDopen(const char* path) {
    if (!isFolder(path)) return kNotThere;
    Folder d = {{}, 0};
    const Str base = Str(path) + "/";
    for (const auto& x : g_files) {
        if (x.first.size() <= base.size() || x.first.compare(0, base.size(), base)) continue;
        const Str rest = x.first.substr(base.size());
        const size_t slash = rest.find('/');
        if (slash == Str::npos || slash == rest.size() - 1) d.names.push_back(rest);
    }
    g_folders[++g_nextFd] = d;
    return g_nextFd;
}
int sceIoDread(SceUID fd, SceIoDirent* e) {
    Folder& d = g_folders.at(fd);
    if (d.at == d.names.size()) return 0;
    Str n = d.names[d.at++];
    const bool folder = n.back() == '/';
    if (folder) n.pop_back();
    memset(e, 0, sizeof(*e));
    snprintf(e->d_name, sizeof(e->d_name), "%s", n.c_str());
    e->d_stat.st_mode = folder ? 1 : 0;
    // (the file's size: its path isn't kept, so it's looked up by name)
    for (const auto& x : g_files)
        if (!folder && x.first.size() > n.size() && x.first.compare(x.first.size() - n.size() - 1, Str::npos, "/" + n) == 0 &&
            x.first.compare(0, 9, "ux0:music") == 0)
            e->d_stat.st_size = (SceOff)x.second.size();
    return 1;
}
int sceIoDclose(SceUID fd) { return g_folders.erase(fd) ? 0 : -1; }
int sceAppMgrGetRunningAppIdListForShell(SceInt32* ids, int) { 
    int n = 0;
    ids[n++] = 1;
    if (g_appOpen) ids[n++] = 2;
    if (g_background) ids[n++] = 4;
    if (g_otherApp) ids[n++] = 3;
    return n;
}
SceUID sceAppMgrGetProcessIdByAppIdForShell(SceInt32 id) { return 100 + id; }
int sceAppMgrGetDevInfo(const char*, uint64_t* size, uint64_t* left) {
    *size = 1ull << 34, *left = g_space < 0 ? 1ull << 33 : (uint64_t)g_space;
    return 0;
}
int sceAppMgrGetNameById(SceUID pid, char* name) {
    strcpy(name, pid == 101 ? "NPXS10009" : pid == 102 ? "YTMV00001" : pid == 104 ? "BACK00001" : "PCSF00001");
    return 0;
}
int sceAppMgrAppParamGetString(int pid, int param, char* s, SceSize n) {
    if (param != 8 || n < 4) return -1;
    if (pid == 103 && g_noCategory) return -1;
    strcpy(s, pid == 104 ? "gdd" : pid == 101 ? "gda" : "gd");
    return 0;
}
int scePowerIsLowBattery() { return g_lowBattery; }
int scePowerIsPowerOnline() { return 0; }
extern "C" int sceSysmoduleLoadModuleInternal(SceSysmoduleInternalModuleId id) {
    if (id != SCE_SYSMODULE_INTERNAL_MUSIC_EXPORT || g_noExport) return (int)0x805A1000;
    return g_exportLoaded++, 0;
}
extern "C" int sceSysmoduleUnloadModuleInternal(SceSysmoduleInternalModuleId) { return g_exportLoaded--, 0; }
int taiGetModuleExportFunc(const char* module, uint32_t, uint32_t nid, uintptr_t* fn) {
    // As taiHEN does: only what is loaded in the process, never one of the kernel's own
    // modules (SceSysmodule looked up here was why no song was added, 27 Dec 2026).
    if (strcmp(module, "SceMusicExport") || nid != 0x08000579 || !g_exportLoaded) return -1;
    *fn = (uintptr_t)fakeExport;
    return 0;
}
std::vector<std::vector<uint8_t>> g_blocks;
bool g_littleMemory;  // only the smaller working memory is to be had
extern "C" SceUID ssm_sceKernelAllocMemBlock(const char*, int, SceSize size, const void*) {
    if (g_littleMemory && size > 128 * 1024) return -1;
    g_blocks.emplace_back(size);
    return (SceUID)g_blocks.size() - 1;
}
extern "C" int ssm_sceKernelFreeMemBlock(SceUID uid) { return std::vector<uint8_t>().swap(g_blocks[(size_t)uid]), 0; }
extern "C" int ssm_sceKernelGetMemBlockBase(SceUID uid, void** base) { return *base = g_blocks[(size_t)uid].data(), 0; }

namespace {

// ── Files of this computer ─────────────────────────────────────────────────
Str fromDisk(const Str& path) {
    Str s;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) {
        printf("no %s\n", path.c_str());
        throw 1;
    }
    char b[4096];
    for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0;) s.append(b, n);
    fclose(f);
    return s;
}

// ── The M4A, read back ─────────────────────────────────────────────────────
uint32_t be(const Str& s, size_t at) {
    if (at + 4 > s.size()) throw Str("past the end");
    return (uint32_t)(uint8_t)s[at] << 24 | (uint32_t)(uint8_t)s[at + 1] << 16 | (uint32_t)(uint8_t)s[at + 2] << 8 | (uint8_t)s[at + 3];
}
typedef std::map<Str, std::pair<size_t, size_t>> Boxes;  // "moov/trak/tkhd": its body's start and end
void boxes(const Str& s, size_t at, size_t end, const Str& in, Boxes& out) {
    while (at < end) {
        const uint32_t n = be(s, at);
        const Str type = s.substr(at + 4, 4), path = in + type;
        if (n < 8 || at + n > end) throw Str("a box runs over: " + path);
        if (out.count(path)) throw Str("twice: " + path);
        out[path] = {at + 8, at + n};
        size_t skip = 0;
        const bool within = type == "moov" || type == "trak" || type == "mdia" || type == "minf" || type == "stbl" ||
                            type == "udta" || type == "ilst" || type == "dinf" || type[0] == '\xA9' || type == "covr";
        if (type == "meta") skip = 4;
        else if (type == "stsd") skip = 8;
        else if (type == "mp4a") skip = 28;
        if (within || skip) boxes(s, at + 8 + skip, at + n, path + "/", out);
        at += n;
    }
    if (at != end) throw Str("sizes don't add up in " + in);
}

struct Read {
    std::vector<Str> samples;
    uint32_t rate, channels, length;
    Str title, artist, album, cover;
};
Read readM4a(const Str& s) {
    Boxes b;
    boxes(s, 0, s.size(), "", b);
    const auto at = [&](const char* p) {
        if (!b.count(p)) throw Str("no " + Str(p));
        return b[p].first;
    };
    Read r;
    const Str t = "moov/trak/mdia/minf/stbl/";
    const size_t mdhd = at("moov/trak/mdia/mdhd"), stts = at((t + "stts").c_str()), stsc = at((t + "stsc").c_str());
    const size_t stsz = at((t + "stsz").c_str()), stco = at((t + "stco").c_str()), mp4a = at((t + "stsd/mp4a").c_str());
    const size_t esds = at((t + "stsd/mp4a/esds").c_str());
    r.rate = be(s, mdhd + 12);
    r.length = be(s, mdhd + 16);
    r.channels = be(s, mp4a + 16) >> 16;
    check(be(s, mp4a + 24) == r.rate << 16 && be(s, at("moov/mvhd") + 12) == r.rate && be(s, at("moov/mvhd") + 16) == r.length &&
              be(s, at("moov/trak/tkhd") + 20) == r.length, "the times differ");
    const uint32_t samples = be(s, stsz + 8);
    check(be(s, stts + 4) == 1 && be(s, stts + 8) == samples && be(s, stts + 12) == 1024 && r.length == samples * 1024, "stts");
    const uint32_t config = (uint32_t)(uint8_t)s[esds + 35] << 8 | (uint8_t)s[esds + 36];
    static const uint32_t rates[12] = {96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000};
    check(config >> 11 == 2 && rates[config >> 7 & 15] == r.rate && (config >> 3 & 15) == r.channels, "the decoder's settings");
    const uint32_t runs = be(s, stsc + 4), chunks = be(s, stco + 4);
    size_t end = at("mdat");
    uint32_t n = 0;
    for (uint32_t c = 1, run = 0; c <= chunks; c++) {
        if (run + 1 < runs && be(s, stsc + 8 + (run + 1) * 12) <= c) run++;
        size_t where = be(s, stco + 4 + 4 * c);
        check(where == end, "a chunk isn't where the last one ends");
        for (uint32_t k = be(s, stsc + 12 + run * 12); k; k--, n++) {
            if (n == samples) throw Str("too many samples in the chunks");
            const uint32_t size = be(s, stsz + 12 + 4 * n);
            r.samples.push_back(s.substr(where, size));
            where += size;
        }
        end = where;
    }
    check(n == samples && end == s.size() && end == b["mdat"].second, "the sound's end");
    const auto tag = [&](const char* p) {
        const Str key = "moov/udta/meta/ilst/" + Str(p) + "/data";
        return b.count(key) ? s.substr(b[key].first + 8, b[key].second - b[key].first - 8) : Str();
    };
    r.title = tag("\xA9nam"), r.artist = tag("\xA9" "ART"), r.album = tag("\xA9" "alb"), r.cover = tag("covr");
    return r;
}

std::vector<Str> adts(const Str& s) {  // a whole file's frames
    std::vector<Str> out;
    for (size_t at = 0; at + 7 <= s.size();) {
        const size_t n = ((uint8_t)s[at + 3] & 3) << 11 | (uint8_t)s[at + 4] << 3 | (uint8_t)s[at + 5] >> 5;
        out.push_back(s.substr(at + 7, n - 7));
        at += n;
    }
    return out;
}
Str madeUp(int frames, int longest, int rate, int channels, std::mt19937& rng, bool crc = false) {
    Str s;
    for (int i = 0; i < frames; i++) {
        const int head = crc ? 9 : 7, n = head + 1 + (int)(rng() % (unsigned)longest);
        const uint8_t h[7] = {0xFF, (uint8_t)(crc ? 0xF0 : 0xF1), (uint8_t)(1 << 6 | rate << 2 | channels >> 2),
                              (uint8_t)((channels & 3) << 6 | n >> 11), (uint8_t)(n >> 3), (uint8_t)((n & 7) << 5 | 0x1F), 0xFC};
        s.append((const char*)h, 7);
        for (int k = 7; k < n; k++) s += (char)(rng() % 255);  // (no 0xFF: no header in the sound)
    }
    return s;
}

M4aResult convert(const Str& aac, const Str& jpg, const M4aTags& tags, Str& out, M4aInfo& info) {
    g_files = {{"ux0:t/", ""}, {"ux0:t/a.aac", aac}};
    if (!jpg.empty()) g_files["ux0:t/a.jpg"] = jpg;
    std::vector<uint8_t> work(M4A_WORK);
    const M4aResult r = makeM4a("ux0:t/a.aac", "ux0:t/a.jpg", tags, "ux0:t/a.m4a", work.data(), M4A_WORK, &info);
    out = g_files.count("ux0:t/a.m4a") ? g_files["ux0:t/a.m4a"] : Str();
    // And with the bigger pieces: the same file, whatever it came from.
    std::vector<uint8_t> more(M4A_WORK_FAST);
    M4aInfo info2;
    g_files.erase("ux0:t/a.m4a");
    const M4aResult r2 = makeM4a("ux0:t/a.aac", "ux0:t/a.jpg", tags, "ux0:t/a.m4a", more.data(), M4A_WORK_FAST, &info2);
    const Str out2 = g_files.count("ux0:t/a.m4a") ? g_files["ux0:t/a.m4a"] : Str();
    check(r2 == r && (r != M4A_DONE || (out2 == out && !memcmp(&info, &info2, sizeof(info)))), "the bigger pieces made another file");
    check(g_open.empty(), "a file left open");
    return r;
}

void muxer(const Str& stereo, const Str& mono, const Str& cover) {
    std::mt19937 rng(1);
    const M4aTags tags = {"Caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC", "Someone", ""};
    Str out;
    M4aInfo info;
    const auto good = [&](const Str& what, const Str& aac, const std::vector<Str>& frames, uint32_t rate, uint32_t channels) {
        check(convert(aac, cover, tags, out, info) == M4A_DONE, what + ": not made");
        const Read r = readM4a(out);
        check(r.samples == frames, what + ": the sound differs");
        check(r.rate == rate && r.channels == channels && info.frames == frames.size() && info.size == out.size(), what + ": its numbers");
        check(r.title == tags.title && r.artist == tags.artist && r.album.empty() && r.cover == cover, what + ": its tags");
    };
    good("44.1 kHz", stereo, adts(stereo), 44100, 2);
    good("48 kHz", mono, adts(mono), 48000, 1);
    for (int frames : {10, 11, 43, 44, 45, 86, 87, 5000, 180000})  // (180000: over an hour, more than 4096 chunks' worth of seconds)
        for (int crc = 0; crc < 2; crc++) {
            const Str s = madeUp(frames, frames > 5000 ? 20 : 700, 4, 2, rng, crc != 0);
            std::vector<Str> want;
            for (size_t at = 0; at < s.size();) {
                const size_t n = ((uint8_t)s[at + 3] & 3) << 11 | (uint8_t)s[at + 4] << 3 | (uint8_t)s[at + 5] >> 5;
                want.push_back(s.substr(at + (crc ? 9 : 7), n - (crc ? 9 : 7)));
                at += n;
            }
            good(std::to_string(frames) + " frames", s, want, 44100, 2);
        }
    // (the longest frames there are)
    const Str big = madeUp(40, 8184, 3, 2, rng);
    good("long frames", big, adts(big), 48000, 2);
    // Bytes between frames: a cut one, a tag. The rest is all there.
    const std::vector<Str> all = adts(stereo);
    const Str junk = stereo + "ID3\x04" + Str(60, 'x') + stereo + stereo.substr(0, 50);
    check(convert(junk, "", tags, out, info) == M4A_DONE, "junk between: not made");
    const Read r = readM4a(out);
    std::vector<Str> most(all.begin(), all.end() - 1);  // (the frame before the tag has none right after it)
    most.insert(most.end(), all.begin(), all.end());
    check(r.samples == most && r.cover.empty() && info.skipped > 100, "junk between: its frames");
    // Not for the Music app.
    check(convert("", "", tags, out, info) == M4A_NOT_AAC, "an empty file");
    check(convert(cover + cover, "", tags, out, info) == M4A_NOT_AAC, "a picture");
    check(convert(madeUp(50, 100, 4, 6, rng), "", tags, out, info) == M4A_NOT_AAC, "six channels");
    check(convert(madeUp(50, 100, 0, 2, rng), "", tags, out, info) == M4A_NOT_AAC, "96 kHz");
    check(convert(stereo, "RIFF" + Str(500, 'w'), tags, out, info) == M4A_DONE && !info.cover, "a WebP cover is left out");
    // A full card, wherever it fills up.
    for (long room = 0; room < 40000; room += 997) {
        g_space = room;
        const M4aResult full = convert(stereo + stereo + stereo, cover, tags, out, info);
        check(full == (out.size() == info.size && full == M4A_DONE ? M4A_DONE : M4A_FILE), "a full card");
        g_space = -1;
    }
    int made = 0;
    for (int i = 0; i < 20000; i++) {
        Str s = i % 2 ? stereo : mono;
        for (int k = 1 + (int)(rng() % 8); k; k--) {
            const size_t at = rng() % s.size();
            if (rng() % 3 == 0) s.erase(at, rng() % 300);
            else if (rng() % 3 == 0) s.insert(at, Str(rng() % 300, (char)rng()));
            else s[at] = (char)rng();
            if (s.empty()) break;
        }
        if (convert(s, i % 3 ? Str() : cover.substr(0, rng() % cover.size()), tags, out, info) != M4A_DONE) continue;
        made++;
        const Read x = readM4a(out);
        check(x.samples.size() == info.frames && x.title == tags.title, "a damaged file");
    }
    check(made > 5000, "damaged files: only " + std::to_string(made) + " made");
}

// ── The app's list ─────────────────────────────────────────────────────────
std::vector<Song> g_got;
void gather(const Song& s) { g_got.push_back(s); }
bool parse(const Str& json, int cap) {
    g_got.clear();
    g_files = {{"ux0:t/", ""}, {"ux0:t/l", json}};
    std::vector<uint8_t> buf((size_t)cap);
    const bool ok = readList("ux0:t/l", buf.data(), cap, gather);
    check(g_open.empty(), "the list left open");
    return ok;
}
void lists() {
    const Str a = "[{\"id\":\"dQw4w9WgXcQ\",\"title\":\"A \\\"b\\\" \\u00e9\\ud83d\\ude00\\/ \xC3\xA9\",\"artist\":\"X\",\"album\":\"\",\"thumb\":"
                  "\"https://i/x.jpg\",\"dur\":212,\"frames\":9144,\"dur_ms\":212340},"
                  "{\"id\":\"-_abcdefghi\",\"title\":\"Two\",\"artist\":null,\"x\":{\"y\":[1,-2.5e3,true,{\"id\":\"no\"}]},\"album\":\"Z\"},"
                  "{\"id\":\"../../../ab\",\"title\":\"bad\"},{\"id\":\"dQw4w9WgXcQ2\"},{}]";
    for (int cap : {1, 7, 4096}) {
        check(parse(a, cap) && g_got.size() == 2, "the list");
        if (g_got.size() == 2) {
            check(g_got[0].title == Str("A \"b\" \xC3\xA9\xF0\x9F\x98\x80/ \xC3\xA9") && g_got[0].artist == Str("X"), "its first song");
            check(g_got[1].id == Str("-_abcdefghi") && !g_got[1].artist[0] && g_got[1].album == Str("Z"), "its second song");
        }
    }
    for (size_t n = 0; n < a.size(); n++) check(!parse(a.substr(0, n), 64), "a list cut short was taken as whole");
    check(parse("[]", 9) && g_got.empty() && parse(" [ ] \n", 9) && !parse("[]x", 9) && !parse("{}", 9), "empty lists");
    Str longTitle;
    for (int i = 0; i < 300; i++) longTitle += "\xE6\x97\xA5";
    check(parse("[{\"id\":\"dQw4w9WgXcQ\",\"title\":\"" + longTitle + "\"}]", 64) && g_got.size() == 1 && strlen(g_got[0].title) == 255,
          "a long title is cut after a whole letter");
    std::mt19937 rng(2);
    for (int i = 0; i < 100000; i++) {
        Str s = a;
        for (int k = 1 + (int)(rng() % 6); k; k--) {
            const size_t at = rng() % s.size();
            if (rng() % 4 == 0) s.erase(at, rng() % 20);
            else s[at] = rng() % 2 ? "\"\\{}[],:u"[rng() % 9] : (char)rng();
            if (s.empty()) break;
        }
        parse(s, 1 + (int)(rng() % 100));
        for (const Song& x : g_got) check(goodId(x.id), "a bad ID");
    }
}

// ── A Vita with both apps ──────────────────────────────────────────────────
const Str A = "aaaaaaaaaa1", B = "bbbbbbbbbb2", C = "ccccccccc-_";
// The user's own music: a song, and one of the downloads copied from a computer, named with its ID alone.
const Str kCopy = "aa/Mine [" + A + "].m4a";
const Str kFolder = "ux0:data/vitube-music/", kOwn = "music0:/aa/mine.mp3\nmusic0:/" + kCopy + "\n";
Str g_aac, g_jpg;
std::vector<std::pair<Str, Str>> g_downloads;  // ID and title, the newest first
void writeDownloads() {
    Str s = "[";
    for (const auto& d : g_downloads)
        s += Str(s.size() > 1 ? "," : "") + "{\"id\":\"" + d.first + "\",\"title\":\"" + d.second + "\",\"artist\":\"Someone\",\"album\":\"\",\"dur\":2}";
    g_files[kFolder + "downloads.json"] = s + "]";
    g_dates[kFolder + "downloads.json"] = ++g_clock;
}
void download(const Str& id, const Str& title) {
    g_files[kFolder + "downloads/" + id + ".aac"] = g_aac;
    g_files[kFolder + "downloads/" + id + ".jpg"] = g_jpg;
    g_downloads.insert(g_downloads.begin(), {id, title});
    writeDownloads();
}
void deleteDownload(const Str& id) {
    for (size_t i = 0; i < g_downloads.size(); i++)
        if (g_downloads[i].first == id) g_downloads.erase(g_downloads.begin() + (long)i--);
    writeDownloads();
    g_files.erase(kFolder + "downloads/" + id + ".aac");
    g_files.erase(kFolder + "downloads/" + id + ".jpg");
}
void newVita() {
    g_files = {{"ux0:data/", ""}, {kFolder, ""}, {kFolder + "downloads/", ""}, {"ux0:music/", ""}, {"ux0:music/aa/", ""},
               {"ux0:music/aa/mine.mp3", "mine"}, {"ux0:music/" + kCopy, "a copy"}, {"ux0:mms/music/", ""}, {kDb, kOwn}, {"ux0:app/YTMV00001/", ""}};
    g_downloads.clear();
    g_open.clear();
    g_folders.clear();
    memset(&g_list, 0, sizeof(g_list));
    g_answer = g_asks = 0;
    g_exportLoaded = 0;
    g_leaves = g_background = g_noCategory = g_otherApp = g_otherAppSoon = g_lowBattery = g_noExport = false;
    g_space = -1;
    g_step = g_cutAt = 0;
}
Pass run(int times = 40) {  // as the thread does, the waits left out
    static bool s_fast;
    s_fast = !s_fast;  // each working memory in turn
    g_workSize = s_fast ? M4A_WORK_FAST : M4A_WORK;
    std::vector<uint8_t> work((size_t)g_workSize);
    std::vector<Added> songs((size_t)kMaxSongs);
    Pass p = LATER;
    for (int i = 0; i < times && p != ALL_ADDED; i++) p = onePass(work.data(), songs.data());
    return p;
}
int filesOf(const Str& id) {
    int n = 0;
    for (const auto& x : g_files) n += x.first.compare(0, 10, "ux0:music/") == 0 && x.first.find("[SSP " + id + "]") != Str::npos;
    return n;
}
int rowsOf(const Str& id) {
    int n = 0;
    for (size_t at = 0; (at = g_files[kDb].find("[SSP " + id + "]", at)) != Str::npos; at++) n++;
    return n;
}
void whole(const Str& when) {  // every download in the Music app, once, and nothing left over
    for (const auto& d : g_downloads) {
        check(filesOf(d.first) == 1 && rowsOf(d.first) == 1, when + ": " + d.second + " is there " + std::to_string(filesOf(d.first)) +
                                                                 " times, with " + std::to_string(rowsOf(d.first)) + " rows");
        check(g_files[kFolder + "downloads/" + d.first + ".aac"] == g_aac, when + ": the download changed");
    }
    size_t rows = 0;
    for (const char c : g_files[kDb]) rows += c == '\n';
    size_t songs = 0;
    for (const auto& x : g_files) {
        if (x.first.compare(0, 10, "ux0:music/") == 0 && x.first.back() != '/') {
            songs++;
            if (x.first != "ux0:music/aa/mine.mp3" && x.first != "ux0:music/" + kCopy) {
                const Read r = readM4a(x.second);
                check(r.samples == adts(g_aac) && r.cover == g_jpg && r.artist == "Someone", when + ": the song");
            }
        }
        check(x.first.compare(0, 7 + sizeof(TEMP_DIR) - 7, TEMP_DIR "/") || x.first.back() == '/', when + ": left over: " + x.first);
    }
    check(songs == rows && g_files[kDb].compare(0, kOwn.size(), kOwn) == 0 && g_files["ux0:music/aa/mine.mp3"] == "mine" &&
              g_files["ux0:music/" + kCopy] == "a copy",
          when + ": the user's own music");
    check(!g_files.count(kJournal), when + ": the database is still being put right");
    check(g_open.empty() && g_folders.empty(), when + ": a file left open");
    check(!g_exportLoaded, when + ": Sony's export left loaded");
}
void start() { g_exportLoaded = 0, g_open.clear(), g_folders.clear(), memset(&g_list, 0, sizeof(g_list)); }


int powerCuts() {
    int cuts = 0;
    const auto begin = [&] {
        newVita();
        download(A, "First: 1/2.");
        download(B, "Second");
    };
    const auto once = [&](int at, int how) {  // false when there was no such step
        g_step = 0, g_cutAt = at, g_cutHow = how;
        bool cut = false;
        try {
            run();
        } catch (const Cut&) {
            cut = true;
        }
        g_cutAt = 0;
        start();
        return cut;
    };
    for (int how = 0; how < 3; how++)
        for (int at = 1;; at++) {
            begin();
            if (!once(at, how)) break;
            cuts++;
            const std::map<Str, Str> then = g_files;
            const Str when = "the power gone at step " + std::to_string(at) + (how == 0 ? " (before)" : how == 1 ? " (halfway)" : " (after)");
            check(run() == ALL_ADDED, when + ": not finished");
            whole(when);
            for (int second = 1; second < 400; second += how == 1 ? 1 : 3) {
                g_files = then;
                start();
                if (!once(second, how)) break;
                cuts++;
                check(run() == ALL_ADDED, when + ", again at " + std::to_string(second) + ": not finished");
                whole(when + ", again at " + std::to_string(second));
            }
        }
    return cuts;
}

void uses() {
    newVita();
    download(A, "First");
    check(run() == ALL_ADDED && g_asks == 1, "one song");
    whole("one song");
    download(B, "Second");
    check(run() == ALL_ADDED && g_asks == 2, "one more");
    whole("one more");
    check(run() == ALL_ADDED && g_asks == 2, "nothing new, nothing asked");
    // Deleted in the Music app: it stays deleted.
    const auto deleteInMusic = [](const Str& id) {
        for (auto x = g_files.begin(); x != g_files.end();)
            x = x->first.compare(0, 10, "ux0:music/") == 0 && x->first.find("[SSP " + id) != Str::npos ? g_files.erase(x) : ++x;
        Str& db = g_files[kDb];
        const size_t at = db.find("[SSP " + id + "]"), from = db.rfind('\n', at) + 1;
        db.erase(from, db.find('\n', at) + 1 - from);
    };
    deleteInMusic(A);
    download(C, "Third");
    check(run() == ALL_ADDED && g_asks == 3 && filesOf(A) == 0 && filesOf(C) == 1, "deleted in the Music app: it came back");
    // Deleted in both, then downloaded again: it's back.
    deleteDownload(A);
    check(run() == ALL_ADDED && g_asks == 3, "deleted in its app");
    download(A, "First");
    check(run() == ALL_ADDED && g_asks == 4, "downloaded again");
    whole("downloaded again");
    // Deleted in its app only: it stays; downloaded again: still once.
    deleteDownload(B);
    check(run() == ALL_ADDED && filesOf(B) == 1, "deleted in its app: gone from the Music app too");
    download(B, "Second");
    check(run() == ALL_ADDED && g_asks == 4, "downloaded again, there already");
    whole("downloaded again, there already");
    // The list of what was added lost: nothing twice.
    g_files.erase(LIST_PATH);
    check(run() == ALL_ADDED && g_asks == 4, "its list lost");
    whole("its list lost");

    // The oldest first.
    newVita();
    download(A, "First"), download(B, "Second"), download(C, "Third");
    check(run() == ALL_ADDED && g_files[kDb].find("SSP " + A) < g_files[kDb].find("SSP " + B) && g_files[kDb].find("SSP " + B) < g_files[kDb].find("SSP " + C), "the order");
    whole("three at once");

    // A full card (Sony's service, then this one), a busy service: later, however often.
    for (int answer : {EXPORT_NO_SPACE, EXPORT_BUSY, EXPORT_NOT_WRITTEN, EXPORT_CANCELLED, EXPORT_FULL_LIST})
        for (int leaves = 0; leaves < 2; leaves++) {
            newVita();
            download(A, "First");
            g_answer = answer, g_leaves = leaves != 0;
            check(run(10) == LATER && g_asks == 10, "not now");
            g_answer = 0;
            check(run() == ALL_ADDED, "and then");
            whole("later");
        }
    newVita();
    download(A, "First");
    for (int i = 0; i < 10; i++) g_space = 3000, check(run(1) == LATER, "no room");
    g_space = -1;
    check(run() == ALL_ADDED && g_asks == 1, "room again");
    whole("room again");
    // A song Sony won't take is left out after three tries, and the others go in at once.
    newVita();
    download(A, "First"), download(B, "Second");
    g_answer = (int)0x8010530B, g_leaves = true;
    check(run(1) == LATER, "refused once");
    g_answer = 0, g_leaves = false;
    check(run(1) == MORE && filesOf(B) == 1 && filesOf(A) == 1, "another song waited for the one that failed");
    g_answer = (int)0x8010530B, g_leaves = true;
    check(run() == ALL_ADDED && g_asks == 4, "refused three times");
    check(filesOf(A) + rowsOf(A) <= 1 && filesOf(B) == 1, "refused");
    // Its sound gone, or not AAC.
    newVita();
    download(A, "First"), download(B, "Second"), download(C, "Third");
    g_files.erase(kFolder + "downloads/" + A + ".aac");
    g_files[kFolder + "downloads/" + B + ".aac"] = Str(5000, 'x');
    check(run() == ALL_ADDED && g_asks == 1 && filesOf(C) == 1, "a sound gone, one not AAC");
    // No such export in this firmware: nothing is lost.
    newVita();
    download(A, "First");
    g_noExport = true;
    check(run(10) == LATER, "no export");
    g_noExport = false;
    check(run() == ALL_ADDED, "the export there");
    whole("the export there");
    // A game starts in the middle.
    newVita();
    download(A, "First");
    check(!notNow(), "the Music app and the download's own app are all right");
    g_background = true;
    check(!notNow() && !whatRuns().other, "an app's background part is all right");
    g_otherApp = true;
    check(notNow(), "a game is not, with one there");
    g_noCategory = true;
    check(notNow(), "nor an app of no known kind");
    g_otherApp = g_noCategory = false;
    g_otherAppSoon = true;
    check(run(1) == LATER && notNow() && rowsOf(A) == 0, "a game started: it went on");
    g_otherApp = g_otherAppSoon = false;
    g_lowBattery = true;
    check(notNow(), "a low battery");
    g_lowBattery = false;
    check(run() == ALL_ADDED, "the game over");
    whole("the game over");
    // The app's list half written.
    newVita();
    download(A, "First");
    const Str list = g_files[kFolder + "downloads.json"];
    g_files[kFolder + "downloads.json"] = list.substr(0, list.size() - 1);
    check(run(3) == LATER && g_asks == 0, "a list half written");
    g_files[kFolder + "downloads.json"] = list;
    check(run() == ALL_ADDED, "the list whole");
    whole("the list whole");
    // Names.
    char path[256];
    const auto name = [&](const Str& title) {
        Song s;
        memset(&s, 0, sizeof(s));
        snprintf(s.title, sizeof(s.title), "%s", title.c_str());
        memcpy(s.id, A.c_str(), 12);
        tempPath(s, path, sizeof(path));
        return Str(path).substr(sizeof(TEMP_DIR));
    };
    check(name("a/b:c. 50%") == "a_b_c_ 50_ [SSP " + A + "].m4a" && name("  ") == "Song [SSP " + A + "].m4a" && name("") == "Song [SSP " + A + "].m4a",
          "file names");
    Str wide;
    for (int i = 0; i < 80; i++) wide += "\xE6\x97\xA5";
    check(name(wide) == wide.substr(0, 78) + " [SSP " + A + "].m4a", "a long name is cut after a whole letter");
}

// ── The thread ─────────────────────────────────────────────────────────────
struct Stop {};
int g_second, g_until;
void (*g_happens)(int second);

// What the thread did from the Vita's start, each second given to happens first.
void live(int seconds, void (*happens)(int)) {
    g_notices = 0;
    g_second = g_cardUses = 0;
    g_until = seconds;
    g_happens = happens;
    try {
        importThread(0, NULL);
    } catch (const Stop&) {
    }
    g_happens = NULL;
}

void thread() {
    static int s_at60, s_atClosed, s_atGame;
    // The app closed all along: nothing before a minute, one look, then nothing.
    newVita();
    download(A, "First");
    g_appOpen = false;
    live(4000, [](int s) {
        if (s == 57) s_at60 = g_cardUses;
        if (s == 90) s_atClosed = g_cardUses;
    });
    check(s_at60 == 0, "the card was used in the first minute");
    check(g_asks == 1, "a download from before the start");
    check(g_notices == 1 && !strcmp(g_noticeTitle, "First"), "its notification, once");
    check(g_cardUses == s_atClosed, "the card was used with the app closed and nothing to do");
    whole("the first look");
    // No downloads at all: the same.
    newVita();
    live(4000, [](int s) {
        if (s == 90) s_atClosed = g_cardUses;
    });
    check(s_atClosed > 0 && g_cardUses == s_atClosed && !g_asks, "no downloads: it went on looking");
    check(!g_notices, "no downloads: no notification");
    // Opened later: a download is added within seconds, the last one as the app closes too.
    newVita();
    live(1000, [](int s) {
        if (s == 199) g_appOpen = true;
        if (s == 300) download(A, "First");
        if (s == 307) check(filesOf(A) == 1, "a download while the app is open");
        if (s == 500) download(B, "Second"), g_appOpen = false;
        if (s == 520) check(filesOf(B) == 1, "the last download before the app closed"), s_atClosed = g_cardUses;
    });
    check(g_asks == 2 && g_cardUses == s_atClosed, "after the app closed");
    whole("opened later");
    // Opened in the first minute: at once.
    newVita();
    live(60, [](int s) {
        if (s == 20) g_appOpen = true, download(A, "First");
        if (s == 27) check(filesOf(A) == 1, "opened in the first minute");
    });
    // An app's background part: nothing waits for it.
    newVita();
    g_background = g_appOpen = true;
    live(400, [](int s) {
        if (s == 100) download(A, "First");
        if (s == 103) check(filesOf(A) == 1, "a download with an app's background part there");
        if (s == 200) download(B, "Second"), download(C, "Third"), g_appOpen = false;
        if (s == 215) check(filesOf(B) == 1 && filesOf(C) == 1, "two more as the app closed");
    });
    whole("an app's background part");
    check(g_notices == 2 && !strcmp(g_noticeTitle, "Third"), "two at once: one notification, the last one's");
    check(g_priority == kLowest, "left at its working priority");
    // Little memory left in SceShell: slower, not never.
    newVita();
    g_littleMemory = g_appOpen = true;
    live(200, [](int s) {
        if (s == 100) download(A, "First");
        if (s == 107) check(filesOf(A) == 1, "a download with little memory");
    });
    check(g_workSize == M4A_WORK, "the smaller memory taken");
    g_littleMemory = false;
    whole("little memory");
    // A game with a download waiting: the card is the game's until it's over.
    newVita();
    g_appOpen = true;
    live(1000, [](int s) {
        if (s == 100) download(A, "First"), g_appOpen = false, g_otherApp = true;
        if (s == 110) s_atGame = g_cardUses;
        if (s == 800) check(g_cardUses == s_atGame && !g_asks, "the card was used while a game ran"), g_otherApp = false;
        if (s == 810) check(filesOf(A) == 1, "the game over: not added");
    });
    whole("a game");
    // A full card: tried again by itself with the app closed, less and less often.
    newVita();
    download(A, "First");
    g_appOpen = false;
    g_answer = EXPORT_NO_SPACE;
    g_notices = 0;
    live(4000, [](int s) {
        if (s == 2000) {
            check(g_asks > 3 && g_asks < 12, "a full card: tried " + std::to_string(g_asks) + " times"), g_answer = 0;
            check(g_notices == 1 && g_noticeKind == NOTICE_CARD_FULL && !strcmp(g_noticeTitle, "First"), "a full card: said once");
        }
    });
    check(g_notices == 2 && g_noticeKind == NOTICE_ADDED, "room again: said to be added");
    whole("room again, the app closed");
    // No room for the song's own file, then a full list: each said once, and again after a song has gone in.
    newVita();
    g_appOpen = true;
    g_notices = 0;
    g_space = 3000;
    live(9000, [](int s) {
        if (s == 100) download(A, "First");
        if (s == 2000) check(g_notices == 1 && g_noticeKind == NOTICE_CARD_FULL, "no room: said once, not " + std::to_string(g_notices)), g_space = -1, g_answer = EXPORT_FULL_LIST;
        if (s == 5000) check(g_notices == 2 && g_noticeKind == NOTICE_LIST_FULL, "a full list: said once, not " + std::to_string(g_notices)), g_answer = 0;
        if (s == 7000) check(g_notices == 3 && g_noticeKind == NOTICE_ADDED, "added"), g_answer = EXPORT_NO_SPACE, download(B, "Second");
    });
    check(g_notices == 4 && g_noticeKind == NOTICE_CARD_FULL && !strcmp(g_noticeTitle, "Second"), "full again after a song: said again");
    g_answer = 0;
    // A song too long for what is left, though that alone is no full card: said too.
    newVita();
    g_fullTold = 0;  // (another Vita: nothing said on it yet)
    g_notices = 0;
    const long kMb = 1024 * 1024;
    g_space = 17 * kMb;
    live(4000, [](int sec) {
        if (sec != 100) return;
        download(A, "A long mix");
        Str& aac = g_files[kFolder + "downloads/" + A + ".aac"];
        const Str one = aac;
        while (aac.size() < 20u * 1024 * 1024) aac += one;
    });
    check(g_notices == 1 && g_noticeKind == NOTICE_CARD_FULL && !strcmp(g_noticeTitle, "A long mix"), "no room for a long song: said once, not " + std::to_string(g_notices));
    check(g_space > 17 * kMb - 4096, "and what was made of it gone");
    g_space = -1;
    g_appOpen = true;
}

}  // namespace

int passTime(unsigned us) {
    if (!g_happens) return 0;
    for (unsigned s = 0; s < us / 1000000; s++) {
        if (++g_second > g_until) throw Stop();
        g_happens(g_second);
    }
    return 0;
}

int main(int argc, char** argv) try {
    if (argc == 5 && !strcmp(argv[1], "m4a")) {
        Str out;
        M4aInfo info;
        const M4aTags tags = {"Caf\xC3\xA9 title", "The artist", "The album"};
        const M4aResult r = convert(fromDisk(argv[2]), fromDisk(argv[3]), tags, out, info);
        printf("%d: %u frames, %u Hz, %u channels, %u s, %u bytes over\n", r, info.frames, info.rate, info.channels, info.seconds, info.skipped);
        FILE* f = fopen(argv[4], "wb");
        if (r != M4A_DONE || !f) return 1;
        fwrite(out.data(), 1, out.size(), f);
        return fclose(f) ? 1 : 0;
    }
    if (argc < 2) return printf("usage: test_music_import <folder with the sample files>\n"), 1;
    const Str dir = argv[1];
    g_talk = argc > 2;
    g_aac = fromDisk(dir + "/stereo_44100.aac"), g_jpg = fromDisk(dir + "/cover.jpg");
    muxer(g_aac, fromDisk(dir + "/mono_48000.aac"), g_jpg);
    lists();
    uses();
    thread();
    const int cuts = powerCuts();
    if (g_failed) return printf("music import: %d WRONG\n", g_failed), 1;
    printf("music import: M4A files, 20000 damaged songs, 100000 damaged lists, %d power cuts: all right\n", cuts);
    return 0;
} catch (const Str& what) {
    printf("WRONG: the M4A file: %s\n", what.c_str());
    return 1;
}
