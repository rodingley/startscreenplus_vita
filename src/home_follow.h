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
// Whether to look at the page now. chosen: Home Screen is, in the file as it is now.
inline bool homeLookDue(HomeFollow& f, bool chosen, int64_t now) {
    if (!chosen) {
        f = HomeFollow();
        return false;
    }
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
    // A page passed on the way to another isn't made: the same one twice.
    const bool settled = page == f.seen;
    f.seen = page;
    if (!settled || page == f.page) return false;
    f.page = page;
    return true;
}

// ── The thread, once a round ────────────────────────────────────────────────
// How long it rests (us): one look at the settings file's time each round. Over
// two seconds, a step of a file's time.
inline uint32_t homeRest(bool chosen) { return chosen ? 5000000 : 3000000; }
// Whether the file is to be looked over now: another page wanted, the settings
// or app.db written; else every 20 s, as app.db's time goes in steps and the
// picture's own file can change alone. After the first two once more a round
// later: Settings may just be making the first page's (settings_page.cpp).
inline bool homeRound(int& rests, bool woken, bool settingsRead, bool dbWritten) {
    if (!woken && !settingsRead && !dbWritten && ++rests < 4) return false;
    rests = woken || settingsRead ? 3 : 0;
    return true;
}
