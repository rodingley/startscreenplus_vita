// Which slot each panel is in, checked by every make: every clock, what shows
// and the Primary Panel setting.
#include "fill_parts.h"
#include "finger.h"
#include "panel_slots.h"

#include <cstdio>

static int g_failed;
static void want(bool ok, const char* what, int clock, bool n, bool m, bool first) {
    if (ok) return;
    g_failed++;
    std::printf("slots: FAILED: %s (clock %d, notifications %d, music %d, music first %d)\n", what, clock, n, m, first);
}
static bool same(Slot a, Slot b) { return a.col == b.col && a.row == b.row; }

// Which finger a panel follows.
struct Report {
    uint8_t id;
    int16_t x, y;
};
static void fingers() {
    const auto ok = [](const char* what, bool good) {
        if (!good) g_failed++, std::printf("fingers: FAILED: %s\n", what);
    };
    const Report thumb = {5, 20, 900}, a = {6, 800, 400}, b = {7, 1000, 400};
    {
        FingerWatch w;
        ok("none", !w.look(&a, 0, false).down);
        Finger f = w.look(&a, 1, false);
        ok("a finger lands", f.down && f.landed && f.x == 400 && f.y == 200);
        f = w.look(&a, 1, true);
        ok("and stays", f.down && !f.landed);
        const Report both[2] = {a, b}, swapped[2] = {b, a};
        ok("a second one meanwhile isn't it", w.look(both, 2, true).x == 400);
        ok("wherever it is in the list", w.look(swapped, 2, true).x == 400);
        ok("lifted", !w.look(&b, 1, true).down);
        ok("the one still there never landed", !w.look(&b, 1, false).down);
    }
    {
        FingerWatch w;
        w.look(&thumb, 1, false);
        const Report both[2] = {thumb, a};
        Finger f = w.look(both, 2, false);
        ok("a tap beside a resting thumb", f.landed && f.x == 400);
        ok("lifted: the tap, not the thumb", !w.look(&thumb, 1, true).down);
        f = w.look(both, 2, false);
        ok("again", f.landed && f.x == 400);
    }
    {
        FingerWatch w;
        w.look(&a, 1, false);
        const Finger f = w.look(&b, 1, true);
        ok("another between two looks", f.down && f.landed && f.x == 500);
    }
}

// The background's parts and the lines between them, over every way down a list of rows and as the panel grows.
static void parts() {
    const auto ok = [](bool is, const char* what, float a, float b) {
        if (!is && ++g_failed <= 10) std::printf("parts: FAILED: %s (%.2f, %.2f)\n", what, a, b);
    };
    FillPart p[kFillParts];
    for (int rows = 1; rows <= 6; rows++)
        for (int down = 0; down <= (rows > 3 ? rows - 3 : 0) * 70 * 4; down++)
            for (float high = 34; high <= (rows < 3 ? rows * 70 - 2 : 208); high += 2) {
                const float moved = down / 4.0f;
                float lines[8], open = 0;
                int count = 0;
                for (int i = 0; i + 1 < rows; i++) {
                    const float l = i * 70 + 68 - moved;
                    if (l > 0 && l < high) lines[count++] = l;
                    if (l >= 44 && high - l - 2 >= 44) open += 2;
                }
                const int n = fillParts(lines, count, high, p);
                float all = 0, at = 0;
                for (int i = 0; i < n; i++) {
                    ok(p[i].top >= at - 0.001f && p[i].high > 0, "parts over each other", p[i].top, at);
                    if (n > 2 || high >= 68) ok(p[i].high >= 34 - 0.001f, "one too low for its corners", p[i].high, high);
                    all += p[i].high;
                    if (i && p[i].top - at > 0.001f) {  // a line there, over none of the background when it is all open
                        bool one = false;
                        for (int k = 0; k < count; k++) one = one || (at >= lines[k] - 0.001f && p[i].top <= lines[k] + 2.001f);
                        ok(one, "a gap where no line is", at, p[i].top);
                    }
                    at = p[i].top + p[i].high;
                }
                ok(p[0].top == 0 && at > high - 0.001f && at < high + 0.001f, "not from end to end", at, high);
                ok(high - all >= open - 0.001f, "a line with background under it", high - all, open);
                if (!down && high == 208 && rows >= 3)
                    ok(n == 3 && p[0].high == 68 && p[1].top == 70 && p[1].high == 68 && p[2].top == 140 && p[2].high == 68, "three rows at rest", p[1].top, p[2].top);
            }
}

int main() {
    fingers();
    parts();
    const Slot clocks[3] = {{0, 1}, {0, 0}, {1, 1}};    // the clock's own: bottom left, top left, bottom right
    const Slot primary[3] = {{0, 0}, {0, 1}, {0, 1}};   // in line with the clock, on the left
    const Slot other[3] = {{1, 0}, {1, 1}, {0, 0}};     // in line with the primary one
    int all = 0;
    for (int c = 0; c < 3; c++)
        for (int k = 0; k < 8; k++, all++) {
            const bool n = k & 1, m = k >> 1 & 1, first = k >> 2 & 1;
            const Slots s = panelSlots(c, n, m, first);
            if (n) want(!same(s.notifications, clocks[c]), "the notifications on the clock", c, n, m, first);
            if (m) want(!same(s.music, clocks[c]), "the music on the clock", c, n, m, first);
            if (n && !m) want(same(s.notifications, primary[c]), "notifications alone, not in line with the clock", c, n, m, first);
            if (m && !n) want(same(s.music, primary[c]), "music alone, not in line with the clock", c, n, m, first);
            if (n && m) {
                want(same(first ? s.music : s.notifications, primary[c]), "the primary panel elsewhere", c, n, m, first);
                want(same(first ? s.notifications : s.music, other[c]), "the other panel elsewhere", c, n, m, first);
            }
            const auto line = [](Slot a, Slot b) { return a.row == b.row || a.col == b.col; };
            want(line(s.notifications, s.music), "the panels cornerwise", c, n, m, first);
            want(line(primary[c], clocks[c]), "the primary panel cornerwise from the clock", c, n, m, first);
            // One that comes in is in its own slot already: only the one that shows moves.
            const Slots both = panelSlots(c, true, true, first);
            if (n && !m) want(same(s.music, both.music), "the music would come in elsewhere", c, n, m, first);
            if (m && !n) want(same(s.notifications, both.notifications), "the notifications would come in elsewhere", c, n, m, first);
        }
    if (g_failed) return 1;
    std::printf("slots: both panels right in all %d cases\n", all);
    return 0;
}
