// The config.txt test, run by every make: src/config_edit.cpp changes the
// user's own taiHEN config, so its result is checked byte for byte, and as
// taiHEN's own parser (taihen-parser/, the version taiHEN builds with) reads
// it, on real-looking configs (configs/) and on made-up and damaged ones.
// usage: test_config_edit <configs folder>
#include <taihen/lexer.h>
#include <taihen/parser.h>

#include "config_edit.h"

#include <dirent.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace {

const char* const kNew = "StartScreenPlus.suprx";
const char* const kTitles[] = {"main", "KERNEL", "NPXS10015", "NPXS10016", "PCSE00001"};
int g_failed;

void fail(const std::string& what, const std::string& config) {
    if (++g_failed > 10) return;
    std::printf("config_edit: %s\n--- config (%zu bytes) ---\n", what.c_str(), config.size());
    for (unsigned char c : config) {
        if (c == '\n') std::printf("\\n\n");
        else if (c == '\r') std::printf("\\r");
        else if (c == '\t') std::printf("\\t");
        else if (c < 32 || c > 126) std::printf("\\x%02X", c);
        else std::putchar(c);
    }
    std::printf("\n---\n");
}

// ── taiHEN's reading ────────────────────────────────────────────────────────
void collect(const char* path, void* list) { static_cast<std::vector<std::string>*>(list)->push_back(path); }

std::vector<std::string> taihenLoads(const std::string& text, const char* title) {
    std::vector<std::string> list;
    taihen_config_parse(text.c_str(), title, collect, &list);
    return list;
}

struct Seen {
    size_t line;  // where the path's line starts in the config
    std::string path;
};

// taihen_config_parse step for step, on taiHEN's own lexer, noting where each
// path's line starts (checked against taihen_config_parse every time).
std::vector<Seen> loadsWithLines(const std::string& text, const char* title) {
    taihen_config_lexer ctx;
    taihen_config_init_lexer(&ctx, text.c_str());
    int halt = 0, record = 0;
    std::vector<Seen> out;
    for (;;) {
        const char* at = ctx.input;
        if (taihen_config_lex(&ctx) <= 0) break;
        switch (ctx.token) {
        case CONFIG_SECTION_HALT_TOKEN:
            halt = 1;
            break;
        case CONFIG_SECTION_NAME_TOKEN:
            record = (!std::strcmp(ctx.line_pos, "ALL") && std::strcmp(title, "KERNEL")) ||
                     !std::strcmp(title, ctx.line_pos);
            break;
        case CONFIG_SECTION_TOKEN:
            if (record && halt) return out;
            halt = 0;
            break;
        case CONFIG_PATH_TOKEN:
            if (record) out.push_back({(size_t)(at - text.c_str()), ctx.line_pos});
            break;
        default:
            break;
        }
    }
    return out;
}

// ── What should come out, worked out here on its own ────────────────────────
std::string lowerOf(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

std::string normal(const std::string& p) {
    std::string o;
    for (char c : lowerOf(p)) {
        if (c == '/' && !o.empty() && (o.back() == '/' || o.back() == ':')) continue;
        o += c;
    }
    return o;
}

std::string nameOf(const std::string& p) {
    const size_t at = p.find_last_of("/:");
    return at == std::string::npos ? p : p.substr(at + 1);
}

bool space(char c) { return c == ' ' || c == '\t' || c == '\v' || c == '\f' || c == '\r' || c == '\n'; }

struct Plan {
    std::string out;
    std::map<size_t, std::string> renamed;  // line start: its new path
    std::map<size_t, bool> removed;
};

Plan plan(const std::string& in, const std::string& oldPath) {
    Plan p;
    const std::vector<Seen> shell = loadsWithLines(in, "main");
    bool loaded = false;
    for (const Seen& s : shell)
        if (lowerOf(nameOf(s.path)) == lowerOf(kNew)) loaded = true;
    for (const Seen& s : shell) {
        if (normal(s.path) != normal(oldPath)) continue;
        if (loaded) p.removed[s.line] = true;
        else p.renamed[s.line] = s.path.substr(0, s.path.size() - nameOf(s.path).size()) + kNew;
        loaded = true;
    }
    // Line by line: a line ends at \r or \n, a \r\n kept together.
    for (size_t pos = 0; pos < in.size();) {
        size_t end = in.find_first_of("\r\n", pos);
        if (end == std::string::npos) end = in.size();
        size_t next = end;
        if (next < in.size()) next += in[next] == '\r' && next + 1 < in.size() && in[next + 1] == '\n' ? 2 : 1;
        if (p.removed.count(pos) || p.renamed.count(pos)) {  // the new text, spaces to the old path's end
            size_t a = pos, b = end;
            while (a < b && space(in[a])) a++;
            while (b > a && space(in[b - 1])) b--;
            std::string now = p.removed.count(pos) ? std::string("# ") + kNew : p.renamed[pos];
            now.resize(b - a, ' ');
            p.out += in.substr(pos, a - pos) + now + in.substr(b, next - b);
        } else {
            p.out += in.substr(pos, next - pos);
        }
        pos = next;
    }
    return p;
}

bool namesOwn(const std::string& in, const std::string& path) {
    for (size_t pos = 0; pos <= in.size();) {
        size_t end = in.find_first_of("\r\n", pos);
        if (end == std::string::npos) end = in.size();
        size_t a = pos, b = end;
        while (a < b && space(in[a])) a++;
        while (b > a && space(in[b - 1])) b--;
        if (a < b && in[a] != '#' && in[a] != '*' && normal(in.substr(a, b - a)) == normal(path)) return true;
        if (end == in.size()) break;
        pos = end + 1;
    }
    return false;
}

// ── One config ──────────────────────────────────────────────────────────────
struct Result {
    int n;
    ConfigEdit edit;
    std::string out;
};

Result rewrite(const std::string& in, const std::string& oldPath, size_t cap) {
    // Exactly cap bytes, so the address checker sees any write past them.
    std::vector<char> buf(cap ? cap : 1);
    Result r;
    r.n = rewriteConfig(in.data(), (int)in.size(), oldPath.c_str(), kNew, cap ? buf.data() : nullptr, (int)cap,
                        &r.edit);
    if (r.n > 0) r.out.assign(buf.data(), (size_t)r.n);
    return r;
}

// The Settings app's lines added at the end: it loads the plugin once, and
// every other title, and everything before the end, stays as it was.
void checkAdded(const std::string& in, const std::string& label) {
    const std::string path = std::string("ur0:tai/") + kNew;
    std::vector<char> buf(in.size() + 64);
    const int n = addToTitle(in.data(), (int)in.size(), "NPXS10015", path.c_str(), buf.data(), (int)buf.size());
    const std::vector<std::string> before = taihenLoads(in, "NPXS10015");
    bool there = false;
    for (const std::string& s : before)
        if (lowerOf(nameOf(s)) == lowerOf(kNew)) there = true;
    for (const char* title : kTitles) {
        if (!std::strcmp(title, "KERNEL")) continue;
        bool loads = false;
        for (const std::string& s : taihenLoads(in, title)) loads = loads || normal(s) == normal(path);
        if (configLoads(in.data(), (int)in.size(), title, path.c_str()) != loads)
            fail(label + ": configLoads differs for " + title, in);
    }
    if (n == CONFIG_NOT_READ) {  // then a line there would do nothing
        if (there || taihenLoads(in + "\n*NPXS10015\n" + path + "\n", "NPXS10015") != before)
            fail(label + ": the Settings app's lines refused, yet taiHEN would read them", in);
        return;
    }
    if (n < 0 || (there ? n != (int)in.size() : n <= (int)in.size()) || in.compare(0, in.size(), buf.data(), in.size())) {
        fail(label + ": the Settings app's lines came out wrong (" + std::to_string(n) + ")", in);
        return;
    }
    const std::string out(buf.data(), (size_t)n);
    for (const char* title : kTitles) {
        std::vector<std::string> want = taihenLoads(in, title);
        if (!there && !std::strcmp(title, "NPXS10015")) want.push_back(path);
        if (taihenLoads(out, title) != want) fail(label + ": with the Settings app's lines, taiHEN loads something else for " + title, in);
    }
    std::vector<char> small((size_t)n ? n : 1);
    if (n && addToTitle(in.data(), (int)in.size(), "NPXS10015", path.c_str(), small.data(), n - 1) != CONFIG_NO_ROOM && !there &&
        n - 1 < (int)in.size())
        fail(label + ": too little room for the Settings app's lines not refused", in);
    // The power gone while they are written: whatever part got there, nothing else changes, and the next go puts it right.
    for (int part = (int)in.size() + 1; part < n; part++) {
        const std::string cut = out.substr(0, (size_t)part);
        for (const char* title : kTitles)
            if (std::strcmp(title, "NPXS10015") && taihenLoads(cut, title) != taihenLoads(in, title))
                fail(label + ": the Settings app's lines cut short change what taiHEN loads for " + title, in);
        std::vector<char> next(cut.size() + 64);
        const int m = addToTitle(cut.data(), part, "NPXS10015", path.c_str(), next.data(), (int)next.size());
        int count = 0;
        if (m > 0)
            for (const std::string& s : taihenLoads(std::string(next.data(), (size_t)m), "NPXS10015")) count += s == path;
        if (count != 1) fail(label + ": not put right after a cut at " + std::to_string(part), in);
    }
}

void check(const std::string& in, const std::string& oldPath, const std::string& label) {
    const Result r = rewrite(in, oldPath, in.size());
    if (configNames(in.data(), (int)in.size(), oldPath.c_str()) != namesOwn(in, oldPath))
        fail(label + ": configNames differs", in);
    if (in.find('\0') != std::string::npos) {
        if (r.n != CONFIG_HAS_NUL) fail(label + ": a 0 byte not refused", in);
        return;
    }
    // taiHEN's lexer step for step is taiHEN's parser.
    for (const char* title : kTitles) {
        std::vector<std::string> seen;
        for (const Seen& s : loadsWithLines(in, title)) seen.push_back(s.path);
        if (seen != taihenLoads(in, title)) fail(label + ": the test's reading differs from taiHEN's", in);
    }
    Plan p = plan(in, oldPath);
    if (r.n < 0 || r.out != p.out || r.edit.renamed != (int)p.renamed.size() ||
        r.edit.removed != (int)p.removed.size()) {
        char why[160];
        std::snprintf(why, sizeof(why), ": came out %d bytes (%d renamed, %d out), expected %zu (%zu, %zu)", r.n,
                      r.edit.renamed, r.edit.removed, p.out.size(), p.renamed.size(), p.removed.size());
        fail(label + why, in);
        return;
    }
    if (r.out.size() != in.size()) fail(label + ": came out another length", in);
    // What taiHEN loads from the result, for every title: as before, but the
    // old line renamed or gone.
    for (const char* title : kTitles) {
        std::vector<std::string> want;
        for (const Seen& s : loadsWithLines(in, title)) {
            if (p.removed.count(s.line)) continue;
            want.push_back(p.renamed.count(s.line) ? p.renamed[s.line] : s.path);
        }
        if (taihenLoads(r.out, title) != want) fail(label + ": taiHEN loads something else from the result for " + title, in);
    }
    // SceShell loads one file of the new name, and none of the old, when the old one was there.
    if (!p.renamed.empty() || !p.removed.empty()) {
        int news = 0, olds = 0;
        for (const std::string& s : taihenLoads(r.out, "main")) {
            if (lowerOf(nameOf(s)) == lowerOf(kNew)) news++;
            if (normal(s) == normal(oldPath)) olds++;
        }
        if (olds || !news) fail(label + ": SceShell still loads the old file, or no new one", in);
    }
    // Once is enough: a second go changes nothing.
    const Result again = rewrite(r.out, oldPath, r.out.size());
    if (again.n != (int)r.out.size() || again.out != r.out || again.edit.renamed || again.edit.removed)
        fail(label + ": a second go changed it again", in);
    // Too little room: refused, nothing written past it.
    if (!p.out.empty() && rewrite(in, oldPath, p.out.size() - 1).n != CONFIG_NO_ROOM)
        fail(label + ": too little room not refused", in);
    checkAdded(r.out, label);
}

// ── Made-up configs ─────────────────────────────────────────────────────────
uint64_t g_seed = 0x5353503230ull;
unsigned rnd(unsigned n) {
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 7;
    g_seed ^= g_seed << 17;
    return (unsigned)(g_seed % n);
}
template <size_t N>
const char* pick(const char* const (&a)[N]) {
    return a[rnd(N)];
}

const char* const kOldPaths[] = {"ur0:tai/startscreenmusic.suprx", "ux0:tai/StartScreenMusic.suprx",
                                 "ur0:/tai/startscreenmusic.suprx", "ur0:tai/plugins/startscreenmusic.suprx"};
const char* const kFolders[] = {"ur0:tai/", "ux0:tai/", "ur0:/tai/", "UR0:TAI/", "ur0:tai//", "ux0:/tai/",
                                "ur0:tai/plugins/", "ux0:data/tai/", ""};
const char* const kNames[] = {"startscreenmusic.suprx", "StartScreenMusic.suprx", "STARTSCREENMUSIC.SUPRX",
                              "StartScreenPlus.suprx", "startscreenplus.suprx", "henkaku.suprx", "shellbat.suprx",
                              "startscreenmusic.suprx.bak", "xstartscreenmusic.suprx", "storagemgr.skprx"};
const char* const kSections[] = {"*KERNEL", "*main", "*ALL", "*NPXS10015", "*NPXS10016", "*!main", "* main",
                                 "*\tmain ", "*MAIN", "*", "*!", "*! ALL", "*PCSE00001", "*main #", "*!KERNEL"};
const char* const kComments[] = {"# ur0:tai/startscreenmusic.suprx", "#ur0:tai/startscreenmusic.suprx",
                                 "  # main is a special titleid for SceShell", "", "   ", "\t", "#"};
const char* const kSpaces[] = {"", "", "", " ", "\t", "  ", "\v", "\f", " \t "};
const char* const kEnds[] = {"\n", "\n", "\n", "\r\n", "\r\n", "\r", "\n\r", "\r\r\n"};

std::string madeUp() {
    std::string s;
    const unsigned lines = rnd(24);
    for (unsigned i = 0; i < lines; i++) {
        std::string line;
        switch (rnd(10)) {
        case 0:
        case 1:
            line = pick(kSections);
            break;
        case 2:
            line = pick(kComments);
            break;
        case 3: {  // around taiHEN's 256-byte limit
            line = std::string(rnd(2) ? "# " : "ur0:tai/") + std::string(250 + rnd(10), 'x');
            break;
        }
        case 4: {  // anything at all
            const unsigned n = rnd(12);
            for (unsigned k = 0; k < n; k++) line += (char)(rnd(8) ? 32 + rnd(95) : rnd(256));
            break;
        }
        default:
            line = std::string(pick(kSpaces)) + pick(kFolders) + pick(kNames) + pick(kSpaces);
            break;
        }
        s += line;
        if (i + 1 < lines || rnd(4)) s += pick(kEnds);
    }
    return s;
}

// A real config, damaged a little.
std::string damaged(const std::string& base) {
    static const char kBytes[] = "\r\n*!#/: \t\v\0aZ.";
    std::string s = base;
    const unsigned edits = 1 + rnd(4);
    for (unsigned i = 0; i < edits; i++) {
        const size_t at = s.empty() ? 0 : rnd((unsigned)s.size() + 1);
        const char c = rnd(4) ? kBytes[rnd(sizeof(kBytes) - 1)] : (char)rnd(256);
        switch (rnd(3)) {
        case 0:
            s.insert(at, 1, c);
            break;
        case 1:
            if (at < s.size()) s.erase(at, 1);
            break;
        default:
            if (at < s.size()) s[at] = c;
            break;
        }
    }
    return s;
}

std::string readFile(const std::string& path) {
    std::string s;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return s;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
    std::fclose(f);
    return s;
}

// What each real-looking config must come to.
struct Expect {
    const char* file;
    const char* oldPath;
    int renamed, removed;
    const char* has;     // the result must hold this
    const char* hasNot;  // and not this (or "")
};
const Expect kExpect[] = {
    {"henkaku.txt", "ur0:tai/startscreenmusic.suprx", 1, 0, "ur0:tai/henkaku.suprx\nur0:tai/StartScreenPlus.suprx \n*NPXS10015", "startscreenmusic"},
    {"henkaku.txt", "ur0:/tai/StartScreenMusic.suprx", 1, 0, "ur0:tai/StartScreenPlus.suprx \n", "startscreenmusic"},
    {"henkaku.txt", "ux0:tai/startscreenmusic.suprx", 0, 0, "ur0:tai/startscreenmusic.suprx\n", "StartScreenPlus"},
    {"busy.txt", "ur0:tai/startscreenmusic.suprx", 1, 0, "ur0:tai/pngshot.suprx\nur0:tai/StartScreenPlus.suprx \nur0:tai/NoTrpDrm.suprx\n#ur0:tai/startscreenmusic.suprx\n", ""},
    {"crlf.txt", "ur0:tai/startscreenmusic.suprx", 1, 0, "\r\n   ur0:tai/StartScreenPlus.suprx  \t\r\nur0:tai/shellbat.suprx\r\n", "StartScreenMusic"},
    {"ux0_no_newline.txt", "ux0:tai/startscreenmusic.suprx", 1, 0, "ux0:tai/henkaku.suprx\nux0:tai/StartScreenPlus.suprx ", "startscreenmusic"},
    {"both_names.txt", "ur0:tai/startscreenmusic.suprx", 0, 1, "*main\n# StartScreenPlus.suprx       \nur0:tai/shellbat.suprx\n*ALL\nux0:tai/StartScreenPlus.suprx\n", "startscreenmusic"},
    {"twice.txt", "ur0:tai/startscreenmusic.suprx", 1, 1, "*main\nur0:tai/StartScreenPlus.suprx \nur0:tai/pngshot.suprx\n*main\n# StartScreenPlus.suprx        \n", "startscreenmusic"},
    {"halt.txt", "ur0:tai/startscreenmusic.suprx", 0, 0, "*main\nur0:tai/startscreenmusic.suprx\n", "StartScreenPlus"},
    {"long_line.txt", "ur0:tai/startscreenmusic.suprx", 0, 0, "\nur0:tai/startscreenmusic.suprx\n", "StartScreenPlus"},
};

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::printf("usage: test_config_edit <configs folder>\n");
        return 2;
    }
    const std::string dir = argv[1];
    std::vector<std::string> real;
    DIR* d = opendir(dir.c_str());
    if (!d) {
        std::printf("config_edit: no %s\n", dir.c_str());
        return 2;
    }
    while (dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name.size() > 4 && name.compare(name.size() - 4, 4, ".txt") == 0) real.push_back(readFile(dir + "/" + name));
    }
    closedir(d);
    // Every real-looking config as it should come out.
    int listed = 0;
    for (const Expect& x : kExpect) {
        const std::string in = readFile(dir + "/" + x.file);
        const Result r = rewrite(in, x.oldPath, in.size());
        const bool ok = !in.empty() && r.n >= 0 && r.edit.renamed == x.renamed && r.edit.removed == x.removed &&
                        r.out.find(x.has) != std::string::npos &&
                        (!*x.hasNot || r.out.find(x.hasNot) == std::string::npos) &&
                        (x.renamed || x.removed || r.out == in);
        std::printf("  %-4s %-20s %-36s %d renamed, %d out\n", ok ? "ok" : "FAIL", x.file, x.oldPath, r.edit.renamed,
                    r.edit.removed);
        if (!ok) fail(std::string(x.file) + ": not as expected", in);
        check(in, x.oldPath, x.file);
        listed++;
    }
    // ... with SceShell's other line for both_names.txt where migrate.cpp reads it.
    {
        const std::string in = readFile(dir + "/both_names.txt");
        const Result r = rewrite(in, "ur0:tai/startscreenmusic.suprx", in.size());
        if (r.edit.existingAt < 0 || in.substr(r.edit.existingAt, r.edit.existingLen) != "ux0:tai/StartScreenPlus.suprx")
            fail("both_names.txt: SceShell's other line not found", in);
    }
    const int kMade = 20000, kDamaged = 20000;
    for (int i = 0; i < kMade; i++) check(madeUp(), pick(kOldPaths), "made-up config " + std::to_string(i));
    for (int i = 0; i < kDamaged; i++)
        check(damaged(real[rnd((unsigned)real.size())]), pick(kOldPaths), "damaged config " + std::to_string(i));
    if (g_failed) {
        std::printf("config_edit: %d check(s) FAILED\n", g_failed);
        return 1;
    }
    std::printf("config_edit: %d real-looking configs (%zu files), %d made-up and %d damaged ones: all as taiHEN reads them\n",
                listed, real.size(), kMade, kDamaged);
    return 0;
}
