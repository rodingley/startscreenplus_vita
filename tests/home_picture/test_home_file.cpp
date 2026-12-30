// The file of the home screen's picture (src/home_picture_file.cpp), made by
// SceShell and by the Settings app at once: the two run against each other,
// changing over at any step with a file (every make). An app stops wherever it
// is when the start screen comes up, or is closed there, so each of those steps
// is tried, then thousands of mixtures, on a card that does each of three
// things either way. The picture must never be left with another's line, and the
// next time SceShell looks it must end with its own page's. The page and the name on the
// settings page too, with Sony's standard theme on and with another.
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <stdlib.h>

#include "home_picture_file.h"
#include "vita.h"

// ── The card ────────────────────────────────────────────────────────────────
struct Kept {
    std::string start;  // its first bytes; the rest of a picture isn't looked at
    SceOff size = 0;
    int day = 0;
};
typedef std::shared_ptr<Kept> File;
static std::map<std::string, File> g_files;
struct Open {
    File file;
    std::string path;
    SceOff at;
};
static std::map<int, Open> g_open;
static int g_nextFd, g_blocks;
static bool g_renamesOver, g_noExclusive, g_keepsOpen;  // the card's ways

static void step();

SceUID sceIoOpen(const char* path, int flags, int) {
    step();
    const auto f = g_files.find(path);
    if (f == g_files.end() && !(flags & SCE_O_CREAT)) return -2;
    if (f != g_files.end() && (flags & SCE_O_EXCL) && !g_noExclusive) return -17;
    if (f == g_files.end()) g_files[path] = File(new Kept);
    else if (flags & SCE_O_TRUNC) *f->second = Kept();
    g_open[++g_nextFd] = {g_files[path], path, 0};
    return g_nextFd;
}
int sceIoPread(SceUID fd, void* p, SceSize n, SceOff at) {
    const std::string& f = g_open.at(fd).file->start;
    if (at >= (SceOff)f.size()) return 0;
    if (n > f.size() - at) n = (SceSize)(f.size() - at);
    memcpy(p, f.data() + at, n);
    return (int)n;
}
int sceIoRead(SceUID fd, void* p, SceSize n) {
    step();
    const int got = sceIoPread(fd, p, n, g_open.at(fd).at);
    g_open.at(fd).at += got;
    return got;
}
int sceIoPwrite(SceUID fd, const void* p, SceSize n, SceOff at) {
    step();
    Kept& f = *g_open.at(fd).file;
    if (at < 4096) {
        if (f.start.size() < at + n) f.start.resize(at + n);
        memcpy(&f.start[at], p, n);
    }
    if (f.size < at + (SceOff)n) f.size = at + n;
    return (int)n;
}
int sceIoWrite(SceUID fd, const void* p, SceSize n) {
    sceIoPwrite(fd, p, n, g_open.at(fd).at);
    g_open.at(fd).at += n;
    return (int)n;
}
int sceIoClose(SceUID fd) {
    step();
    g_open.erase(fd);
    return 0;
}
int sceIoRemove(const char* path) {
    step();
    if (!g_files.count(path)) return -2;
    for (const auto& o : g_open)
        if (g_keepsOpen && o.second.path == path && o.second.file == g_files[path]) return -16;
    g_files.erase(path);
    return 0;
}
int sceIoRename(const char* from, const char* to) {
    step();
    if (!g_files.count(from)) return -2;
    if (g_files.count(to) && !g_renamesOver) return -17;
    g_files[to] = g_files[from];
    g_files.erase(from);
    return 0;
}
int sceIoGetstat(const char* path, SceIoStat* st) {
    step();
    if (!g_files.count(path)) return -2;
    st->st_size = g_files[path]->size;
    st->st_mtime.day = (unsigned short)g_files[path]->day;
    return 0;
}
int sceIoMkdir(const char*, int) { return 0; }
extern "C" SceUID ssm_sceKernelAllocMemBlock(const char*, int, SceSize, const void*) {
    g_blocks++;
    return 1;
}
extern "C" int ssm_sceKernelFreeMemBlock(SceUID) { return g_blocks--, 0; }
extern "C" int ssm_sceKernelGetMemBlockBase(SceUID, void** base) {
    static thread_local std::vector<uint8_t> t_room(kHomeConvertWork + 64 * 1024);
    *base = t_room.data();
    return 0;
}

// ── A picture: only what it is of ───────────────────────────────────────────
static const char kBad[] = "ux0:bad.png", kPhoto[] = "ur0:shell/tabpaper/63900000000000000.dds", kTheme[] = "ux0:customtheme/One/bg.png";
static int g_makes;
static int written(const HomeOut& out, const std::string& what, int (*idle)(void*), void* arg) {
    g_makes++;
    for (int i = 0; i < 9; i++)
        if (idle(arg) < 0) return -5;
    const uint8_t last = 0;
    if (out.write(out.ctx, 0, what.c_str(), (uint32_t)what.size() + 1) < 0) return -4;
    return out.write(out.ctx, kHomeFileSize - 1, &last, 1) < 0 ? -4 : 0;
}
static int fakeMake(const HomeFile&, const HomePage& p, const HomeOut& out, uint8_t*, int (*idle)(void*), void* arg) {
    return !strcmp(p.path, kBad) ? -2 : !strcmp(p.path, kPhoto) ? kHomeConvert : written(out, p.path, idle, arg);
}
static int fakeConvert(const HomeFile&, const HomePage& p, const HomeOut& out, uint8_t*, int (*idle)(void*), void* arg) {
    return strcmp(p.path, kPhoto) ? -2 : written(out, p.path, idle, arg);  // only what homeMake leaves to it
}
static int fakeWave(int wave, const HomeOut& out, uint8_t*, int (*idle)(void*), void* arg) {
    return wave > 30 ? -2 : written(out, "wave " + std::to_string(wave), idle, arg);
}

static bool g_boxBar;  // under the status bar's black
static int fakePhoto(const HomeFile&, uint8_t* out, uint8_t*, int (*)(void*), void*, SmallSize to, bool bar) {
    if (to.w != kThumbW || to.h != kThumbH) return -9;
    out[0] = 'F';
    g_boxBar = bar;
    return 0;
}

// The source twice, as each program has its own.
#include "migrate.h"
#define homeMake fakeMake
#define homeConvert fakeConvert
#define homeMakeWave fakeWave
#define thumbPhoto fakePhoto
namespace shell {
void logLine(const char*, ...) {}
#include "home_picture_file.cpp"
}
namespace settings {
void logLine(const char*, ...) {}
#include "home_picture_file.cpp"
}
#undef homeMake
#undef homeConvert
#undef homeMakeWave
#undef thumbPhoto

// ── The two programs: one runs at a time, a step with a file at a time ──────
struct Closed {};
class Program {
public:
    explicit Program(void (*what)()) : m_what(what) {}
    ~Program() {
        if (m_thread.joinable()) close();
    }
    // Lets it do its next step; false once it's done.
    bool next() {
        if (m_done) return false;
        std::unique_lock<std::mutex> l(m_lock);
        m_turn = true;
        if (!m_thread.joinable()) m_thread = std::thread([this] { run(); });
        m_wake.notify_all();
        m_wake.wait(l, [this] { return !m_turn; });
        if (m_done) l.unlock(), m_thread.join();
        return !m_done;
    }
    void all() { while (next()) {} }
    void close() {  // its files with it
        m_closed = true;
        all();
    }
    void wait() {  // on its own thread: for its next turn
        std::unique_lock<std::mutex> l(m_lock);
        m_turn = false;
        m_wake.notify_all();
        m_wake.wait(l, [this] { return m_turn; });
        if (m_closed) throw Closed();
    }
    static thread_local Program* t_me;
private:
    void run() {
        t_me = this;
        try {
            m_what();
        } catch (const Closed&) {
        }
        std::unique_lock<std::mutex> l(m_lock);
        m_done = true;
        m_turn = false;
        m_wake.notify_all();
    }
    void (*m_what)();
    std::thread m_thread;
    std::mutex m_lock;
    std::condition_variable m_wake;
    bool m_turn = false, m_done = false, m_closed = false;
};
thread_local Program* Program::t_me;
static void step() {
    if (Program::t_me && !std::uncaught_exceptions()) Program::t_me->wait();
}

static int g_shellPage, g_settingsPage;
static bool yes() { return true; }
static bool no() { return false; }
static void shellRuns() { shell::homePictureMake({HOME_PICTURE_FILE ".new", true, yes}, g_shellPage); }
static void settingsRuns() { settings::homePictureMake({HOME_PICTURE_FILE ".settings.new", false, yes}, g_settingsPage); }

// ── What must hold ──────────────────────────────────────────────────────────
static int bad;
static void want(bool ok, const char* what) {
    printf("  %s %s\n", ok ? "ok  " : "BAD ", what);
    if (!ok) bad++;
}
static const std::string* textOf(const char* path) { return g_files.count(path) ? &g_files[path]->start : NULL; }
// The picture there and its line are of the same one, or it isn't used.
static bool ofOne(const char* from, const char* file) {
    const std::string *line = textOf(from), *is = textOf(file);
    if (!line || !is) return true;
    const std::string what = is->c_str();
    if (line->find("\nnone") != std::string::npos) return false;
    // (One made before 2.1 begins with 1, and is made again: right() doesn't take it.)
    const bool wave = !what.compare(0, 5, "wave "), old = !wave && line->compare(0, 2, "2 ");
    return (!old || what == "ux0:customtheme/Old/bg.png") && !line->compare(2, what.size(), what) && (*line)[1] == ' ' && (*line)[0] == (wave || old ? '1' : '2') && (line->size() == 2 + what.size() || (*line)[2 + what.size()] == ' ');
}
// And of each one kept from before.
static bool together() {
    bool ok = ofOne(HOME_PICTURE_FROM, HOME_PICTURE_FILE);
    for (int i = 0; i < kHomeKept; i++) {
        const std::string kept = HOME_KEPT + std::to_string(i);
        ok = ok && ofOne((kept + ".txt").c_str(), (kept + ".p8").c_str());
        const std::string* const line = textOf((kept + ".txt").c_str());
        ok = ok && (!line || (*line)[0] == '2' || !line->compare(0, 7, "1 wave "));  // none of before 2.1
    }
    return ok;
}
// It's that page's: its picture, or none for one there can't be.
static const char* g_pages[] = {"wave 0", "wave 5", kPhoto, NULL};
static bool right() {
    const std::string *line = textOf(HOME_PICTURE_FROM), *is = textOf(HOME_PICTURE_FILE);
    const char* page = g_pages[g_shellPage];
    if (!page) return line && !is && line->find("\nnone") != std::string::npos;
    return line && is && together() && is->c_str() == std::string(page) && g_files[HOME_PICTURE_FILE]->size == kHomeFileSize;
}
static void put(const char* path, const std::string& s, SceOff size = 0) {
    g_files[path] = File(new Kept);
    g_files[path]->start = s;
    g_files[path]->size = size ? size : (SceOff)s.size();
}
static std::string g_db;
static void start(int before, int ways) {
    g_files.clear();
    g_open.clear();
    put("ur0:shell/db/app.db", g_db);
    put(kPhoto, "photo");
    put(kTheme, "theme");
    put(kBad, "bad");
    g_renamesOver = ways & 1;
    g_noExclusive = ways & 2;
    g_keepsOpen = ways & 4;
    if (before == 1) put(HOME_PICTURE_FROM, "1 ux0:customtheme/Old/bg.png 960x512 9 bytes"), put(HOME_PICTURE_FILE, "ux0:customtheme/Old/bg.png", kHomeFileSize);
    if (before == 2) put(HOME_PICTURE_FROM, "1 wave 5"), put(HOME_PICTURE_FILE, "wave 5", kHomeFileSize);
    if (before == 3) put(HOME_PICTURE_FROM, "1 ux0:customtheme/Old/bg.png 960x512 9 bytes\nnone");
    if (before == 4) put(HOME_PICTURE_FILE, "wave 5", kHomeFileSize);
}

static std::string load(const std::string& p) {
    std::string b;
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) {
        printf("no %s\n", p.c_str());
        exit(1);
    }
    char t[4096];
    for (size_t n; (n = fread(t, 1, sizeof(t), f)) > 0;) b.append(t, n);
    fclose(f);
    return b;
}
// The settings page's box: what is read for a line, "F" the wallpaper file's own.
static char g_boxLine[kHomeLine];
static uint8_t g_boxPicture[kThumbSize];
static void boxKept() { settings::homeBoxKeep(g_boxLine, g_boxPicture); }
static std::string boxRead(const char* line) {
    static uint8_t out[kThumbSize];
    char padded[kHomeLine] = {};
    strncpy(padded, line, kHomeLine - 1);
    memset(out, 0, sizeof(out));
    SmallSize is = {0, 0};
    const int rc = settings::homeBoxRead(padded, out, &is, NULL, NULL, NULL);
    if (rc) return std::to_string(rc);
    if (out[0] == 'F' && !out[1] && is.w == kThumbW && is.h == kThumbH) return g_boxBar ? "the file's under the bar" : "the file's";
    return is.w == kThumbW && is.h == kThumbH && !memcmp(out, g_boxPicture, kThumbSize) ? "the box's" : "wrong";
}
static bool boxes() {
    g_files.clear();
    for (uint32_t i = 0; i < kThumbSize; i++) g_boxPicture[i] = (uint8_t)(i * 7 + i / 256);
    strcpy(g_boxLine, "1 wave 3");
    bool ok = boxRead("1 wave 3") == "1";
    boxKept();
    ok = ok && boxRead("1 wave 3") == "the box's" && boxRead("1 wave 30") == "1" && boxRead("1 wave") == "1";
    put(HOME_PICTURE_FROM, "1 wave 3");  // its file has gone
    ok = ok && boxRead("1 wave 3") == "the box's";
    put(HOME_PICTURE_FILE, "wave 3", kHomeFileSize);
    ok = ok && boxRead("1 wave 3") == "the file's" && boxRead("1 wave 4") == "1";
    put(HOME_PICTURE_FROM, "2 ux0:a.png 960x512 5 bytes");  // under the status bar, not the bar's rows
    ok = ok && boxRead("2 ux0:a.png 960x512 5 bytes") == "the file's under the bar";
    put(HOME_PICTURE_FROM, "1 wave 3\nnone");
    ok = ok && boxRead("1 wave 3") == "-2";
    // Settings closed at any step of keeping another: that one, whole, or none.
    for (int at = 0, more = 1; more; at++) {
        g_files.clear();
        strcpy(g_boxLine, "1 wave 3");
        boxKept();
        strcpy(g_boxLine, "1 wave 4");
        {
            Program p(boxKept);
            for (int i = 0; i < at && more; i++) more = p.next();
        }
        g_open.clear();
        const std::string is = boxRead("1 wave 4"), was = boxRead("1 wave 3");
        ok = ok && (is == "1" || is == "the box's") && (more || is == "the box's") && (was == "1" || (was == "the box's" && is == "1"));
    }
    return ok;
}
static int readString(void* c, uint32_t at, void* to, uint32_t n) {
    const std::string& s = *(const std::string*)c;
    if (at >= s.size()) return 0;
    if (n > s.size() - at) n = (uint32_t)(s.size() - at);
    memcpy(to, s.data() + at, n);
    return (int)n;
}
// What the settings page shows for the home screen: "<page>: <picture>, <name>".
static const char kOne[] = "ux0:customtheme/One", kVitas[] = "vs0:data/internal/theme";
static std::string box(std::string db, const char* line, const char* theme = kVitas) {
    g_files.clear();
    if (line) put(HOME_PICTURE_FROM, line);
    std::vector<uint8_t> work(kHomeDbWork);
    HomeFile f = {readString, &db};
    HomePage p;
    bool fromFile;
    uint16_t title[128];
    const int n = shell::homePictureBox(f, line != NULL, work.data(), &p, &fromFile);
    if (n < 0) return "refused";
    std::string s = std::to_string(n) + (fromFile ? ", the file: " : ": ") + (p.path[0] ? p.path : "wave " + std::to_string(p.wave)) + ", ";
    const int m = homeReadTitle(f, theme, 1, work.data(), title, 128);
    for (int i = 0; i < m; i++) s += (char)title[i];
    return s + (m < 0 ? "refused" : m ? "" : "no name");
}

// All of the home screen's box, with those files there: "<page>: <its line> | <its theme's small one's>, <name>".
static HomeBox g_last;
static std::string found(std::string db, bool followed, const char* theme = kOne, int language = 1, bool any = false) {
    std::vector<uint8_t> work(kHomeDbWork);
    HomeFile f = {readString, &db};
    uint16_t name[128];
    memset(&g_last, 0xEE, sizeof(g_last));
    const int n = settings::homeBoxFind(f, followed, theme, language, any, work.data(), &g_last, name, 128);
    if (n < 0) return "refused";
    std::string s = std::to_string(n) + ": " + (g_last.there ? g_last.line : "gone") + " | " + (g_last.package.path[0] ? g_last.package.path : "none") +
                    " " + g_last.packageLine + ", ";
    for (int i = 0; name[i]; i++) s += (char)name[i];
    return s;
}
static bool packages(const std::string& wave, const std::string& photo, const std::string& theme) {
    static const char kSmall[] = "ux0:customtheme/One/package.png";
    const std::string is = "0: 2 ux0:customtheme/One/bg.png 960x512 5 bytes 0000-00-00 00:00:00 | ", small = kSmall,
                      line = small + " 2 " + small + " 0x0 7 bytes 0000-00-00 00:00:00";
    g_files.clear();
    put(kTheme, "theme"), put(kPhoto, "photo");
    bool ok = found(theme, false) == is + small + " , One";  // its file isn't there
    const HomeBox without = g_last;
    put(kSmall, "package");
    ok = ok && found(theme, false) == is + line + ", One" && !settings::homeBoxSame(g_last, without);
    const HomeBox with = g_last;
    ok = ok && found(theme, false, kOne, 4) == is + line + ", One" && settings::homeBoxSame(g_last, with);  // another language, the same pictures
    put(kSmall, "package, another");
    found(theme, false);
    ok = ok && !settings::homeBoxSame(g_last, with);
    put(kSmall, "package"), put(kTheme, "theme, another");
    found(theme, false);
    ok = ok && !settings::homeBoxSame(g_last, with);
    g_files.erase(kTheme);  // the picture's own file has gone
    ok = ok && found(theme, false) == "0: gone | " + line + ", One";
    // The Vita's own theme: neither. The theme's, whatever is on the home screen with it.
    ok = ok && found(wave, false, kVitas) == "0: 1 wave 0 | none , " && found(photo, false, kVitas).find(" | none , ") != std::string::npos;
    ok = ok && found(theme, false, "") == "0: gone | none , " && found(theme, false, "ux0:customtheme/Gone") == "0: gone | none , ";
    put(HOME_PICTURE_FROM, "1 wave 31");  // the page SceShell follows is another, a wave
    ok = ok && found(theme, true) == "1: 1 wave 31 | " + line + ", One";
    return ok && found("not a database", false) == "refused";
}

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    const std::string dir = argc > 1 ? argv[1] : ".";
    const int rounds = argc > 2 ? atoi(argv[2]) : 2000;
    const std::string wave = load(dir + "/standard_wave.db"), photo = load(dir + "/standard_photo.db"), theme = load(dir + "/theme_on.db");

    want(box(wave, NULL) == "0: wave 0, no name", "Sony's standard theme: its wave, no theme's name");
    want(box(photo, NULL) == std::string("0: ") + kPhoto + ", no name", "the standard theme with a photo on the page: the photo, no theme's name");
    want(box(theme, NULL, kOne) == std::string("0: ") + kTheme + ", One", "a theme: its picture and its name");
    want(box(wave, "1 wave 5") == "1, the file: wave 5, no name" &&
             box(wave, (std::string("2 ") + kPhoto + " 960x512 5 bytes").c_str()) == std::string("2, the file: ") + kPhoto + ", no name",
         "in use: the page SceShell follows");
    want(box(wave, (std::string("2 ") + kTheme + " 960x512 5 bytes").c_str()) == "0: wave 0, no name" &&
             box(theme, "1 wave 0", kOne) == std::string("0: ") + kTheme + ", One" && box(wave, "1 wave 50") == "0: wave 0, no name" &&
             box(wave, "") == "0: wave 0, no name" && box(wave, "1 no picture") == "0: wave 0, no name",
         "in use, but from the theme before, or damaged: the first page");
    want(box("not a database", NULL) == "refused", "app.db being written: refused");

    want(packages(wave, photo, theme), "a theme's small picture: found with its page, told apart when either file is another, none with the Vita's own theme");
    want(boxes(), "the settings page's own small picture: kept, read again, never another's or half of one");

    // Settings stopped at each of its steps, for good or until later; and with
    // the shell's stopped there while Settings does all of its own.
    g_db = wave;
    int stops = 0, wrong = 0;
    const auto hold = [&wrong](bool ok) { wrong += !ok; };
    for (int ways = 0; ways < 8; ways++)
        for (int before = 0; before < 5; before++)
            for (int pages = 0; pages < 3; pages++)
                for (int how = 0; how < 3; how++) {
                    g_shellPage = pages;
                    g_settingsPage = pages == 2;
                    for (int at = 0, more = 1; more; at++) {
                        start(before, ways);
                        Program first(how == 2 ? shellRuns : settingsRuns);
                        for (int i = 0; i < at && more; i++) more = first.next();
                        stops++;
                        if (how == 1) first.close(), g_open.clear();  // the app was closed
                        {
                            Program second(how == 2 ? settingsRuns : shellRuns);
                            second.all();
                        }
                        hold(together());
                        if (how == 1) hold(right());
                        first.all();
                        hold(together());
                        Program again(shellRuns);
                        again.all();
                        hold(right());
                        hold(!g_blocks && g_open.empty());
                    }
                }
    want(!wrong, "stopped at every step, by the other and for good");
    srand(1);
    int changes = 0;
    for (int i = 0; i < rounds; i++) {
        start(rand() % 5, rand() % 8);
        g_shellPage = rand() % 3;
        g_settingsPage = rand() % 3;
        Program a(shellRuns), b(settingsRuns);
        for (bool x = true, y = true; x || y; changes++) {
            Program& p = rand() % 2 ? a : b;
            for (int n = 1 + rand() % (i % 3 ? 3 : 12); n > 0; n--) (&p == &a ? x : y) = p.next();
        }
        hold(together());
        for (int back = 0; back < 3; back++) {  // then to other pages, those kept from before too
            Program again(shellRuns);
            again.all();
            hold(right() && together());
            hold(!g_blocks && g_open.empty());
            hold(!g_files.count(HOME_PICTURE_FILE ".new") && !g_files.count(HOME_PICTURE_FILE ".settings.new") && !g_files.count(HOME_KEPT ".new"));
            g_shellPage = rand() % 3;
        }
    }
    want(!wrong, "both at once");

    // SceShell stopped (the Vita off) at every step of going back to one it keeps.
    int makes = 0;
    for (int ways = 0; ways < 8; ways++)
        for (int at = 0, more = 1; more; at++) {
            start(0, ways);
            for (int page : {0, 1, 2, 0}) g_shellPage = page, shellRuns();
            hold(right() && together());
            g_shellPage = 1;
            g_makes = 0;
            {
                Program p(shellRuns);
                for (int i = 0; i < at && more; i++) more = p.next();
            }
            g_open.clear();
            if (!more) makes += g_makes;  // it was a rename
            hold(together());
            for (int page : {1, 2, 0}) g_shellPage = page, shellRuns(), hold(right() && together());
        }
    want(!wrong && !makes, "one from before: there again without being made, and stopped at every step");

    // A Store theme's picture, copied again each time that theme is put on: the same one is known
    // again whatever its date, another under its name isn't.
    static const char kStore[] = "ur0:shell/theme/abcdefghijklmnopqrst.png";  // (as long as kPhoto)
    static_assert(sizeof(kStore) == sizeof(kPhoto), "in its place in app.db");
    g_pages[2] = kStore;
    for (size_t at; (at = g_db.find(kPhoto)) != std::string::npos;) g_db.replace(at, sizeof(kStore) - 1, kStore);
    makes = 0;
    for (int day = 1; day < 9; day++) {
        if (day == 1) start(0, 0);
        put(kStore, std::string(3000, 'a') + (day < 5 ? "one" : "two"));
        g_files[kStore]->day = day;
        g_makes = 0;
        g_shellPage = 2;
        shellRuns();
        hold(right() && together());
        makes += g_makes != (day == 1 || day == 5);
        g_shellPage = 0;
        shellRuns();
        hold(right() && together());
    }
    want(!wrong && !makes, "a Store theme put on again: its picture there without being made, another's made");
    g_pages[2] = kPhoto;
    g_db = wave;

    // Settings alone, as a choice is set: the shell then has nothing to make.
    start(1, 0);
    g_shellPage = g_settingsPage = 0;
    want(settings::homePictureMake({HOME_PICTURE_FILE ".settings.new", false, yes}, 0) && right() &&
             !shell::homePictureMake({HOME_PICTURE_FILE ".new", true, yes}, 0) && right(),
         "set in Settings: there for the first start screen");
    start(1, 0);
    want(!settings::homePictureMake({HOME_PICTURE_FILE ".settings.new", false, no}, 0) && together() &&
             !g_files.count(HOME_PICTURE_FILE ".settings.new"),
         "another choice meanwhile: stopped, nothing left behind");
    g_db = theme;  // its second page has a wave there isn't
    start(1, 0);
    want(!shell::homePictureMake({HOME_PICTURE_FILE ".new", true, yes}, 1) && !textOf(HOME_PICTURE_FILE) && textOf(HOME_PICTURE_FROM) &&
             *textOf(HOME_PICTURE_FROM) == "1 wave 31\nnone",
         "a page with none that can be made: Sony's blue");
    printf("home_file: Settings and SceShell at it together: %d stops, %d mixtures with %d changes over\n", stops, rounds, changes);
    return bad || wrong ? 1 : 0;
}
