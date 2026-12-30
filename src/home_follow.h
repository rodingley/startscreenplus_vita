// When the home screen's page is looked at and its picture's file made, for the
// Peel Background setting's Home Screen (home_picture.cpp). No system calls:
// tests/settings runs it against the settings file.
#pragma once
#include <stdint.h>

// ── SceShell's UI loop: which page ──────────────────────────────────────────
struct HomeFollow {
    int page = -1;        // whose file is wanted, or -1
    int seen = -1;        // at the last look
    int unknown = 0;      // looks it couldn't be told at
    int64_t next = 0;     // when to look again (us)
};
// Whether to look at the page now.
inline bool homeLookDue(HomeFollow& f, int64_t now) {
    if (now < f.next) return false;
    f.next = now + 2000000;
    return true;
}
// What was seen: page (from 0), or -1 when it can't be told now; canTell: PAF has
// what it takes. True when another page's file is wanted (f.page).
inline bool homeLooked(HomeFollow& f, int page, bool canTell) {
    if (page < 0) {
        if (f.page >= 0) return false;                 // the one before stays
        if (canTell && ++f.unknown < 5) return false;  // it may come yet
        page = 0;
    }
    // A page passed on the way to another isn't made: the same one twice. The first one is.
    const bool settled = page == f.seen || f.page < 0;
    f.seen = page;
    if (!settled || page == f.page) return false;
    f.page = page;
    return true;
}

// Each round of the loop, after a look or none. The page is followed whatever is chosen: a theme put
// on in Settings chooses its own picture, and which page it is can't be told from there. wanted:
// the thread's, -1 with another choice; last: the last one told. True when the thread is to wake.
template <class Page>  // int, or volatile int
inline bool homeTold(const HomeFollow& f, bool chosen, Page& wanted, Page& last) {
    if (f.page >= 0 && last != f.page) last = f.page;
    const int now = chosen ? f.page : -1;
    if (now == wanted) return false;
    wanted = now;
    return now >= 0;
}

// ── The thread, once a round ────────────────────────────────────────────────
// Whose picture: the page wanted, or while none can be told the last one.
inline int homePageOf(int wanted, int last) { return wanted >= 0 ? wanted : last; }
// How long it rests (us): one look at the settings file's time each round. Over
// two seconds, a step of a file's time; twice a second while the Settings app is in front
// or was within half a minute, where a theme or the picture is changed, so it is there for
// the next start screen.
inline uint32_t homeRest(bool chosen, bool inSettings) { return inSettings ? 500000 : chosen ? 5000000 : 3000000; }
// Whether the file is to be looked over now: another page wanted, the settings
// or app.db written or another theme on; else every fourth round, as app.db's time goes in steps and the
// picture's own file can change alone. After the first two once more a round
// later: Settings may just be making the first page's (settings_page.cpp).
inline bool homeRound(int& rests, bool woken, bool settingsRead, bool dbWritten) {
    if (!woken && !settingsRead && !dbWritten && ++rests < 4) return false;
    rests = woken || settingsRead ? 3 : 0;
    return true;
}
