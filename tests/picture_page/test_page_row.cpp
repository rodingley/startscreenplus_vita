// The Peel Background page's row (src/page_row.h), run by every make against a
// list that does as PAF's and Settings do together (check_row.py holds every
// firmware's code against this):
// - a page is made with its row, 80 high and empty, and shows it;
// - some frames later the row's box is ready, and the row and its cell get the
//   box's height, whatever that is: 0 for an empty one (Settings 0x810137AE);
//   the same again whenever something was put in;
// - a new height lays the list out at once: with no height in all no row shows
//   and the row is let go of; with one, a row that isn't there is made, empty;
//   the height it has already does nothing.
// PAF's own code for which rows show (0x810F498C), run with these heights in a
// view 448 high: 80: one; 0: none; 304: one; 304, 0, 0: the first; 304, 304, 0:
// the first two. The page before this one had several and filled the first two
// at its first look, so it came up; this one's only row was gone by its second.
#include <cstdio>
#include <cstdlib>

#include "page_row.h"

static int g_failed;
static void want(bool ok, const char* what, int seed) {
    if (!ok && ++g_failed <= 20) std::printf("page row: FAILED: %s (%d)\n", what, seed);
}

struct Widget {
    int content;  // height of what is in it
};
struct List {
    Widget row = {0};
    bool there = true;
    int high = 80, frame = 0, readyAt = 0, late, made = 1;

    explicit List(int l) : late(l) { readyAt = l; }
    void changed() { readyAt = frame + late; }
    void lay() {
        if (!high) {
            there = false;
            readyAt = -1;
        } else if (!there) {
            there = true;
            row.content = 0;
            made++;
            changed();
        }
    }
    void size(int h) {
        if (h == high) return;
        high = h;
        lay();
    }
    void frameEnds() {
        if (there && readyAt >= 0 && frame >= readyAt) {
            readyAt = -1;
            size(row.content);
        }
        frame++;
    }
};

struct Plan {
    int late;      // frames from something put in to the box being ready
    int before;    // ticks until the pictures of the time before are given back
    int dress;     // ticks it takes to dress the row
    int upset[2];  // frames at which Settings takes the row's height away
};
struct Page {
    List& list;
    const Plan& plan;
    int tick = 0, dressed = 0, fills = 0;
    bool isReady = false, isFilled = false;

    // As picture_page.cpp's Row and fillRow.
    struct First {
        List& l;
        Widget* item() { return l.there ? &l.row : nullptr; }
        void give() { l.size(304); }
    };
    bool put(Widget* w) {
        if (!w) return true;
        if (!w->content) {
            w->content = 304;
            dressed = 0;
            isFilled = false;
            fills++;
            list.changed();
            list.size(304);
        }
        if (++dressed < plan.dress) return true;
        isFilled = true;
        list.size(304);
        return true;
    }
    bool wants() const { return !isFilled || !list.there || !list.row.content; }  // (the buttons' listeners tell)
    bool fill() {
        First f = {list};
        return put(rowThere(f));
    }
    void getReady() { isReady = tick >= plan.before; }

    // The page of the morning of 27 December: memory first, the row as it is.
    void asItWas() {
        if (tick < plan.before) return;
        if (!isReady) return getReady();
        if (wants()) put(list.there ? &list.row : nullptr);
    }
};
struct Result {
    int empty;  // the longest it stood empty, in frames
    bool full, ready;
    int fills, made;
};
static Result run(const Plan& p, bool asItWas) {
    List l(p.late);
    Page page = {l, p};
    Result r = {0, false, false, 0, 0};
    int empty = 0;
    for (int f = 0; f < 300; f++) {
        for (int u : p.upset)
            if (u == f) l.size(0);
        page.tick = f;
        if (asItWas) page.asItWas();
        else want(!page.wants() || page.fill(), "nothing is amiss", f), page.getReady();
        l.frameEnds();
        empty = l.there && l.row.content && l.high ? 0 : empty + 1;
        if (empty > r.empty) r.empty = empty;
    }
    r.full = l.there && l.row.content == 304 && l.high == 304;
    r.ready = page.isReady;
    r.fills = page.fills;
    r.made = l.made;
    return r;
}

int main() {
    const Plan vita = {0, 0, 2, {-1, -1}};
    Result r = run(vita, true);
    want(!r.full && r.empty == 300 && !r.fills, "as it was: empty to the end", 0);
    r = run(vita, false);
    want(r.full && !r.empty && r.fills == 1 && r.made == 1 && r.ready, "filled at the first look, and it stays", 1);
    Plan p = vita;
    p.before = 40;
    r = run(p, false);
    want(r.full && !r.empty && r.ready, "the pictures of the time before don't hold it up", 2);
    p = vita;
    p.upset[0] = 60;
    r = run(p, false);
    want(r.full && r.made == 2 && r.fills == 2 && !r.empty, "let go of: made again and filled in the same tick", 3);
    p.upset[0] = 0;
    r = run(p, false);
    want(r.full && r.made == 2 && r.fills == 1 && !r.empty, "gone before the first look: the same", 4);
    srand(1);
    int lost = 0, was = 0;
    for (int i = 0; i < 100000; i++) {
        const Plan q = {rand() % 6, rand() % 3 ? 0 : rand() % 60, 1 + rand() % 4,
                        {rand() % 2 ? 1 + rand() % 250 : -1, rand() % 3 ? -1 : 1 + rand() % 250}};
        r = run(q, false);
        want(r.full && r.ready, "full at the end", i);
        want(!r.empty, "never seen empty", i);
        want(r.fills == r.made, "each row filled once", i);
        lost += r.made > 1;
        was += !run(q, true).full;
    }
    want(lost > 10000 && was > 10000, "what it is about happens", 0);
    if (g_failed) return 1;
    std::printf("page row: 100000 openings, let go of in %d: never empty; as it was %d stayed so\n", lost, was);
    return 0;
}
