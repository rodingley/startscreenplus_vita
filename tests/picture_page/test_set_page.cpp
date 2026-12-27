// The Peel Background's second page (src/set_page.h), run by every make against
// a made-up Settings that can do each thing late, again, or not at all: the page
// may come late or never, its row late, go and come again, and lose its height;
// Sony's template may not stay in it. The user must never look at an empty page
// for much more than a second, a page that is fine is never closed under him,
// and once it stands it isn't looked at any more.
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

#include "set_page.h"

static int g_failed;
static void want(bool ok, const char* what, int seed) {
    if (!ok && ++g_failed <= 20) std::printf("set page: FAILED: %s (%d)\n", what, seed);
}

struct Plan {
    int page, row;          // ms after the tap, -1: never
    int remade[2];          // ms at which Settings makes the row again, -1: not
    int late;               // ms after that the old one's button says so
    int shrunk;             // ms after a fill at which the row loses its height, -1: not
    bool stays;             // and sizing it again doesn't help
    bool sticks, measured;  // the template stays in; the first page's row could be measured
    int leaves;             // ms at which the user goes back, -1: not
    int flickers = 0;       // the template goes again this long (ms) after each fill
    bool told = false;      // and its button says so
    int misses = 0;         // fills that put nothing in, before one does
};
struct Result {
    int empty, looks, fills, end;  // ms of the longest empty time; end: when it was given up, or -1
    bool full;                     // at the end
};

static Result run(const Plan& p) {
    SetPage s;
    Result r = {0, 0, 0, -1, false};
    setPageTapped(s, 1000);
    bool content = false, tall = false;
    int filled = -1, goneAt = -1, empty = 0;
    for (int ms = 0; ms < 7000; ms += 16) {
        const int64_t now = 1000 + ms * 1000ll;
        const bool open = p.page >= 0 && ms >= p.page && (p.leaves < 0 || ms < p.leaves), row = open && p.row >= 0 && ms >= p.page + p.row;
        for (int at : p.remade)
            if (at >= 0 && ms >= at && ms < at + 16 && row) {
                if (content) goneAt = ms + p.late;
                content = false;
            }
        if (goneAt >= 0 && ms >= goneAt) goneAt = -1, setPageGone(s);
        if (content && p.shrunk >= 0 && filled >= 0 && ms - filled >= p.shrunk) tall = false, filled = p.stays ? filled : -1;
        if (p.flickers && content && ms - filled >= p.flickers) {
            content = false;
            if (p.told) setPageGone(s);
        }
        if (!open) content = false;
        if (setPageLook(s, open)) {
            if (ms > 5700) r.looks++;
            const SetPageStep step = setPageStep(s, {open, row, content, p.measured, content && tall}, now);
            if (step == SET_FILL) {
                want(!content, "never filled twice", ms);
                r.fills++;
                content = p.sticks && r.fills > p.misses;
                tall = true;
                filled = ms;
            }
            if (step == SET_AGAIN) tall = true;
            if (step == SET_GIVE_UP) {
                r.end = ms;
                break;
            }
        }
        const bool seen = content && tall;
        if (open && !seen) empty += 16;
        else empty = 0;
        if (empty > r.empty) r.empty = empty;
    }
    r.full = content && tall;
    return r;
}

int main() {
    const Plan fine = {16, 16, {-1, -1}, 0, -1, false, true, true, -1};
    Result r = run(fine);
    want(r.end < 0 && r.full && r.empty <= 32 && r.fills == 1 && !r.looks, "as it should be: filled at once, then left alone", 0);
    Plan p = fine;
    p.leaves = 700;
    r = run(p);
    want(r.end < 0 && !r.looks, "the user goes back: nothing is set", 1);
    p = fine;
    p.page = -1;
    want(run(p).end >= 1000 && run(p).end < 1040, "Settings opens no page: the choice is set", 2);
    p = fine;
    p.row = -1;
    want(run(p).end >= 1000 && run(p).end < 1040, "no row: the choice is set, and back", 3);
    p = fine;
    p.sticks = false;
    want(run(p).end >= 1000 && run(p).end < 1040, "a row that doesn't keep it: the same", 4);
    p = fine;
    p.shrunk = 50;
    r = run(p);
    want(r.end < 0 && r.full && r.empty < 400, "the row loses its height: sized again", 5);
    p.stays = true;
    want(run(p).end >= 1000 && run(p).end < 1100, "and again: given up", 6);
    p.measured = false;
    want(run(p).end < 0, "a height that can't be told isn't gone by", 7);
    p = fine;
    p.misses = 3;
    r = run(p);
    want(r.end < 0 && r.full && r.fills == 4 && r.empty < 500, "a fill that puts nothing in: tried again", 8);
    for (int ms : {16, 48, 160, 480})
        for (bool told : {false, true}) {
            p = fine;
            p.flickers = ms;
            p.told = told;
            want(run(p).end >= 0 && run(p).end < 5500, "one that goes again and again: given up", ms);
        }
    srand(1);
    int ended = 0;
    for (int i = 0; i < 200000; i++) {
        Plan q = {rand() % 300, rand() % 300, {-1, -1}, rand() % 80, -1, false, rand() % 8 != 0, rand() % 4 != 0, -1};
        if (rand() % 3 == 0) q.row = rand() % 3 ? rand() % 900 : -1;
        if (rand() % 6 == 0) q.page = -1;
        for (int& at : q.remade)
            if (rand() % 3 == 0) at = rand() % 4000;
        if (rand() % 3 == 0) q.shrunk = rand() % 600, q.stays = rand() % 2;
        if (rand() % 5 == 0) q.leaves = 320 + rand() % 3000;
        r = run(q);
        ended += r.end >= 0;
        if (q.measured) want(r.empty <= 1100, "never empty for more than about a second", i);
        const bool good = q.page >= 0 && q.row >= 0 && q.row < 900 && q.sticks && !(q.measured && q.shrunk >= 0) && (q.leaves < 0 || q.leaves > q.page + q.row);
        if (good) want(r.end < 0, "a page that is fine is never closed", i);
        if (good && q.leaves < 0 && q.shrunk < 0) want(r.full, "and is full", i);
    }
    if (g_failed) return 1;
    std::printf("set page: 200000 ways Settings could go about it, %d given up, none left empty for more than about a second\n", ended);
    return 0;
}
