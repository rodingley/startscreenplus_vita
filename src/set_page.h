// The Peel Background's second page (picture_page.cpp): what to do about it now.
// It must never be left empty: with anything of it not there a second after the
// tap, the choice is set and the first page comes back, as without that page.
// No system calls: tests/picture_page runs it.
#pragma once
#include <stdint.h>

struct SetPageSeen {
    bool open;      // the page is there
    bool row;       // and Settings' row in it
    bool content;   // and Sony's template in that
    bool measured;  // a row's height can be told: the first page's was
    bool tall;      // this one's is as it should be
};
enum SetPageStep {
    SET_NOTHING,
    SET_FILL,       // put the template in, and the row at its height
    SET_AGAIN,      // the row at its height once more
    SET_GIVE_UP,    // set the choice, and back
};
struct SetPage {
    int64_t since = 0;   // the tap (us), 0: none
    int64_t empty = 0;   // since when it has been there without all of it, 0: it isn't so
    int64_t stands = 0;  // since when all of it stands
    int64_t filled = 0;  // the last time the template went in
    int lost = 0;        // how often what stood went again before a second was over
    bool wasOpen = false, again = false, settled = false, over = false;
};
const int64_t kSetPageMost = 1000000;  // us without what it needs
const int kSetPageLost = 8;            // Settings makes a row again once or twice, not on and on

// Tapped, and Settings said it opens the page.
inline void setPageTapped(SetPage& p, int64_t now) {
    p = SetPage();
    p.since = now;
}
// Its content went (a button's listener tells): Settings made the row again.
inline void setPageGone(SetPage& p) {
    p.empty = p.stands = p.filled = 0;
    p.lost++;
    p.again = p.settled = false;
}
// Whether the page needs looking at at all: not once all of it stands.
inline bool setPageLook(const SetPage& p, bool open) { return !p.over && (open ? !p.settled : p.since != 0); }

inline SetPageStep setPageStep(SetPage& p, const SetPageSeen& s, int64_t now) {
    if (!s.open) {
        if (p.wasOpen || !p.since) {  // the user went back
            p = SetPage();
            return SET_NOTHING;
        }
        if (now - p.since < kSetPageMost) return SET_NOTHING;
        p.over = true;
        return SET_GIVE_UP;
    }
    p.wasOpen = true;
    if (s.row && s.content && (!s.measured || s.tall)) {
        if (!p.stands) p.stands = now;
        if (now - p.stands >= 100000) p.empty = 0;  // not for a frame only
        // Settings sizes the row itself once more as the template gets ready:
        // looked at until that's long past.
        if (now - p.stands >= kSetPageMost) p.settled = true, p.lost = 0;
        return SET_NOTHING;
    }
    if (p.stands && !s.content) p.empty = 0, p.lost++;  // it stood, and Settings made its row again: filled again
    p.stands = 0;
    if (!p.empty) p.empty = now;
    if (now - p.empty >= kSetPageMost || p.lost > kSetPageLost) {
        p.over = true;
        return SET_GIVE_UP;
    }
    if (s.row && !s.content && (!p.filled || now - p.filled >= 100000)) {
        p.filled = now;
        return SET_FILL;
    }
    if (s.row && s.content && !p.again && now - p.empty >= 200000) {
        p.again = true;
        return SET_AGAIN;
    }
    return SET_NOTHING;
}
