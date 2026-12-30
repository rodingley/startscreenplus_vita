/*
 * The notification Sony's downloads end with, for the songs music_import.cpp adds: the
 * song's title, "The content has been added to [Music]." (SceShell 0x1743FE on 3.65), and a
 * tap opens the Music app at the song (0x124DE2: the same start, address and number). It is
 * kept as an app's own, under the Music app's name and icon, as Trophies and Friends keep
 * theirs, not among the store's downloads, which SceShell clears up itself. One at a time:
 * a newer one takes its place. When the memory card or the Music app is full, it says that,
 * in Sony's words. SceLsdb writes it, and tells every list of notifications.
 */
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/lsdb.h>
#include <taihen.h>

#include "music_db.h"
#include "song_notice.h"

void logLine(const char* fmt, ...);

namespace {

struct SonyFn {
    const char* module;
    uint32_t lib, nid;
    uintptr_t fn;
};
SonyFn g_insert = {"SceLsdb", 0x6BC25E17, 0x315B9FD6, 0};  // sceLsdbInsertNewEvent

char g_words[384];  // UTF-8
int g_kind;
char g_title[256];
enum { NONE, ASKED, GOING };
int g_posting;  // (atomics only)

int add(char* to, int at, int room, const wchar_t* s) {
    for (; *s; s++) {
        const uint32_t c = (uint16_t)*s;
        if (at + 4 > room) break;
        if (c < 0x80) to[at++] = (char)c;
        else if (c < 0x800) {
            to[at++] = (char)(0xC0 | c >> 6);
            to[at++] = (char)(0x80 | (c & 0x3F));
        } else {
            to[at++] = (char)(0xE0 | c >> 12);
            to[at++] = (char)(0x80 | (c >> 6 & 0x3F));
            to[at++] = (char)(0x80 | (c & 0x3F));
        }
    }
    to[at] = 0;
    return at;
}

void put(SceLsdbString& to, const char* s) {
    to.data = (char*)s;  // only read
    to.length = sceClibStrnlen(s, 1024);
}

int postThread(SceSize, void*) {
    static SceLsdbNewEvent e;
    static char where[96];
    sceClibMemset(&e, 0, sizeof(e));
    SceLsdbString* const empty[] = {&e.icon_path, &e.title, &e.description, &e.exec_title_id, &e.exec_argument, &e.update_time};
    for (SceLsdbString* s : empty) put(*s, "");
    for (SceLsdbString& s : e.message_args) put(s, "");
    int64_t song = 0;
    const int known = g_kind == NOTICE_ADDED ? musicDbNewest(&song) : 0;  // the one just added
    if (known == 1) sceClibSnprintf(where, sizeof(where), "music:browse?category=ALL&content_id=%llu", (unsigned long long)song);
    else sceClibSnprintf(where, sizeof(where), "music:browse?category=ALL");
    put(e.title_id, "NPXS10009");
    put(e.item_id, "0");
    e.message_type = 0xA00;  // an app's own, one with a title: SceShell shows other apps' without (0x164B7A), but for Trophies'
    e.action_type_low = 2;   // a tap starts the app below
    e.new_flag = 1;
    e.popup_flag = 1;
    put(e.icon_path, "vs0:app/NPXS10009/sce_sys/icon0.png");
    put(e.title, g_title);
    put(e.description, g_words);
    e.exec_mode = 0x70000;
    put(e.exec_title_id, "NPXS10009");
    put(e.exec_argument, where);
    const int rc = ((int (*)(SceLsdbNewEvent*, int))g_insert.fn)(&e, 1);
    logLine("music app: notification %d for \"%s\", %s: 0x%08X", g_kind, g_title, where, (unsigned)rc);
    __atomic_store_n(&g_posting, NONE, __ATOMIC_RELEASE);
    return sceKernelExitDeleteThread(0);
}

}  // namespace

void songNoticePost(int kind, const char* title) {
    if (__atomic_load_n(&g_posting, __ATOMIC_ACQUIRE) != NONE) return;
    g_kind = kind;
    sceClibSnprintf(g_title, sizeof(g_title), "%s", title);
    __atomic_store_n(&g_posting, ASKED, __ATOMIC_RELEASE);
}

int songNoticeAsked() { return __atomic_load_n(&g_posting, __ATOMIC_ACQUIRE) == ASKED ? g_kind : -1; }

void songNoticeWords(const wchar_t* words, const wchar_t* music) {
    const char* why = !words || !music ? "Sony's words not found" : NULL;
    if (!why && !g_insert.fn && (taiGetModuleExportFunc(g_insert.module, g_insert.lib, g_insert.nid, &g_insert.fn) < 0 || !g_insert.fn)) {
        g_insert.fn = 0;
        why = "Sony's table not found";
    }
    if (!why) {
        int at = 0;
        for (const wchar_t* s = words; *s; s++) {
            const wchar_t one[2] = {*s, 0};
            if (s[0] == '%' && s[1] == '1') at = add(g_words, at, sizeof(g_words), music), s++;
            else at = add(g_words, at, sizeof(g_words), one);
        }
        __atomic_store_n(&g_posting, GOING, __ATOMIC_RELEASE);
        // SQLite needs more stack than the UI thread is to give it, and the table is a file.
        const SceUID t = sceKernelCreateThread("StartScreenPlusNotice", postThread, 0x10000100, 0x10000, 0, 0, NULL);
        if (t >= 0 && sceKernelStartThread(t, 0, NULL) >= 0) return;
        if (t >= 0) sceKernelDeleteThread(t);
        why = "no thread";
    }
    __atomic_store_n(&g_posting, NONE, __ATOMIC_RELEASE);
    logLine("music app: no notification: %s", why);
}

