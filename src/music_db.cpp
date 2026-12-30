/*
 * A song in Sony's list. The calls and their order are SceShell's own (3.65: 0x810F1AC6,
 * which counts the songs there), the same on 3.60 to 3.74. The list is opened to be read
 * only: with the flags Sony gives (6) SQLite would make an empty one where there is none.
 */
#include <psp2/kernel/clib.h>
#include <taihen.h>

#include "music_db.h"

namespace {

struct DbFn {
    const char* module;
    uint32_t lib, nid;
    uintptr_t fn;
};
DbFn g_db[] = {
    {"SceDbutil", 0x36F82E95, 0xFD7DD749, 0},  // a connection
    {"SceDbutil", 0x36F82E95, 0x453787A2, 0},  // and its end
    {"SceDbutil", 0x36F82E95, 0x56D53123, 0},  // open
    {"SceDbutil", 0x36F82E95, 0x4F1DCDC4, 0},  // close
    {"SceDbutil", 0x36F82E95, 0x0E387A6B, 0},  // a question
    {"SceDbutil", 0x36F82E95, 0x1B0116F3, 0},  // its next row
    {"SceDbutil", 0x36F82E95, 0xBFA19C63, 0},  // a value in it
    {"SceDbutil", 0x36F82E95, 0x6C4E78DA, 0},  // the question let go
};
enum { D_MAKE, D_UNMAKE, D_OPEN, D_CLOSE, D_PREPARE, D_STEP, D_VALUE, D_RELEASE };
int g_dbFound;

struct Text {  // a paf::string over ours
    const char* s;
    uint32_t n, alloc;
};
struct Value {
    int type, name, bytes, unused;
    union {
        int64_t number;
        const char* text;
    };
};
static_assert(sizeof(Value) == 0x18, "as Sony's");
enum { NUMBER = 1, TEXT = 3 };
const int kReadOnly = 1;

bool findCalls() {
    if (g_dbFound) return g_dbFound > 0;
    g_dbFound = 1;
    for (unsigned i = 0; i < sizeof(g_db) / sizeof(g_db[0]); i++)
        if (taiGetModuleExportFunc(g_db[i].module, g_db[i].lib, g_db[i].nid, &g_db[i].fn) < 0 || !g_db[i].fn) g_dbFound = -1;
    return g_dbFound > 0;
}
Text over(const char* s) {
    Text t = {s, 0, 0};
    while (s[t.n]) t.n++;
    return t;
}

// One question asked, each row of its answer given to row until it says enough. 0, or
// Sony's error, under 0.
typedef bool (*RowFn)(const Value* v, void* arg);
int ask(const char* question, int columns, RowFn row, void* arg) {
    if (!findCalls()) return -1;
    uint32_t db[64] __attribute__((aligned(16)));  // (Sony's is 184 bytes)
    ((void* (*)(void*))g_db[D_MAKE].fn)(db);
    const Text path = over("ux0:/mms/music/AVContent.db"), text = over(question);
    int rc = ((int (*)(void*, const Text*, int))g_db[D_OPEN].fn)(db, &path, kReadOnly);
    if (!rc) {
        void* answer = NULL;
        rc = ((int (*)(void*, const Text*, void**))g_db[D_PREPARE].fn)(db, &text, &answer);
        while (!rc && answer) {
            const int step = ((int (*)(void*, int))g_db[D_STEP].fn)(answer, 1);  // 0: a row, 1: no more
            if (step) {
                rc = step == 1 ? 0 : step;
                break;
            }
            Value v[7];
            sceClibMemset(v, 0, sizeof(v));
            for (int i = 0; i < columns; i++) ((int (*)(void*, int, Value*))g_db[D_VALUE].fn)(answer, i, &v[i]);
            if (row(v, arg)) break;
        }
        ((void (*)(void*))g_db[D_CLOSE].fn)(db);
        if (answer) ((int (*)(void*))g_db[D_RELEASE].fn)(answer);
    }
    ((void* (*)(void*))g_db[D_UNMAKE].fn)(db);
    return rc > 0 ? -rc : rc;
}

#define SONG "SELECT mrid,title,album_name,artist,content_path,icon_offset,icon_size FROM tbl_Music WHERE "

const char* textOf(const Value& v) { return v.type == TEXT && v.text ? v.text : ""; }
// A row of SONG's into song; false for a file whose name is too long to open.
bool songOf(const Value* v, MusicDbSong* song) {
    const char* const path = textOf(v[4]);
    if (!path[0] || v[4].bytes >= (int)sizeof(song->path)) return false;
    song->id = v[0].number;
    musicDbCut(song->title, textOf(v[1]), kSongText);
    musicDbCut(song->album, textOf(v[2]), kSongText);
    musicDbCut(song->artist, textOf(v[3]), kSongText);
    musicDbCut(song->path, path, sizeof(song->path));
    const bool cover = v[5].type == NUMBER && v[6].type == NUMBER && v[5].number > 0 && v[6].number > 0 && v[5].number < 0x7FFFFFFF &&
                       v[6].number < 0x7FFFFFFF;
    song->coverAt = cover ? (uint32_t)v[5].number : 0;
    song->coverSize = cover ? (uint32_t)v[6].number : 0;
    return true;
}

struct Finding {
    bool (*matches)(const char*, const char*, void*);
    void* arg;
    MusicDbSong* song;
    bool found;
};
bool findRow(const Value* v, void* arg) {
    Finding& f = *(Finding*)arg;
    return f.found = f.matches(textOf(v[2]), textOf(v[3]), f.arg) && songOf(v, f.song);
}
struct Listing {
    MusicDbSong* songs;
    int count, most;
};
bool listRow(const Value* v, void* arg) {
    Listing& l = *(Listing*)arg;
    if (songOf(v, &l.songs[l.count])) l.count++;
    return l.count == l.most;
}
bool newestRow(const Value* v, void* arg) {
    if (v[0].type == NUMBER) *(int64_t*)arg = v[0].number;
    return true;
}

}  // namespace

void musicDbCut(char* to, const char* from, int cap) {
    int n = 0;
    for (; from[n] && n < cap - 1; n++) to[n] = from[n];
    while (n && from[n] && ((uint8_t)from[n] & 0xC0) == 0x80) n--;
    to[n] = 0;
}

int musicDbFind(const char* title, bool (*matches)(const char*, const char*, void*), void* arg, MusicDbSong* song) {
    static const char kFrom[] = SONG "trim(title)=trim('", kTo[] = "') COLLATE NOCASE";
    char question[sizeof(kFrom) + sizeof(kTo) + 2 * kSongText];
    int n = sizeof(kFrom) - 1;
    sceClibMemcpy(question, kFrom, n);
    for (int i = 0; title[i] && i < kSongText - 1; i++) {
        if (title[i] == '\'') question[n++] = '\'';
        question[n++] = title[i];
    }
    sceClibMemcpy(question + n, kTo, sizeof(kTo));
    Finding f = {matches, arg, song, false};
    const int rc = ask(question, 7, findRow, &f);
    return f.found ? 1 : rc;
}

int musicDbNewest(int64_t* id) {
    *id = 0;
    const int rc = ask("SELECT max(mrid) FROM tbl_Music", 1, newestRow, id);
    return rc ? rc : *id > 0;
}

int musicDbAfter(int64_t id, MusicDbSong* songs, int most) {
    char number[24];
    int at = sizeof(number) - 1;
    number[at] = 0;
    uint64_t left = id > 0 ? (uint64_t)id : 0;
    do number[--at] = (char)('0' + left % 10);
    while (left /= 10);
    char question[320];
    sceClibSnprintf(question, sizeof(question), "%s", SONG "mrid>");
    int n = sceClibStrnlen(question, sizeof(question));
    sceClibSnprintf(question + n, sizeof(question) - n, "%s AND icon_size>0 ORDER BY mrid LIMIT %d", number + at, most);
    Listing l = {songs, 0, most};
    const int rc = ask(question, 7, listRow, &l);
    return l.count ? l.count : rc;
}
