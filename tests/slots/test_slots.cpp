// Which slot each panel is in, checked by every make: every clock, what shows
// and the Primary Panel setting.
#include "panel_slots.h"

#include <cstdio>

static int g_failed;
static void want(bool ok, const char* what, int clock, bool n, bool m, bool first) {
    if (ok) return;
    g_failed++;
    std::printf("slots: FAILED: %s (clock %d, notifications %d, music %d, music first %d)\n", what, clock, n, m, first);
}
static bool same(Slot a, Slot b) { return a.col == b.col && a.row == b.row; }

int main() {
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
