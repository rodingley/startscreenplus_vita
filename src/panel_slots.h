// Which slot each panel is in (notify_panel.h's kSlotGlassX and kSlotGlassY),
// for the clock's place, what shows and the Primary Panel setting. No system
// calls: tested on the host (tests/slots).
#pragma once

struct Slot {
    int col, row;  // 0 left, 1 right; 0 top, 1 bottom
};
struct Slots {
    Slot notifications, music;
};

// The primary place is in line with the clock, on the left: above a bottom left one (0),
// below a top left one (1), beside a bottom right one (2). A panel alone is there; with
// both, the primary one is, and the other is in line with it, on the left too if there is
// room (the peel is on the right): above it for a bottom right clock, else beside it.
// Never cornerwise. The clock is never moved or covered. A panel that
// isn't shown waits where it would be, so it never comes in across the other.
inline Slots panelSlots(int clock, bool notifications, bool music, bool musicFirst) {
    const int row = clock == 0 ? 0 : 1;
    const Slot primary = {0, row}, other = {clock == 2 ? 0 : 1, clock == 2 ? 0 : row};
    const Slots s = {musicFirst && music ? other : primary, !musicFirst && notifications ? other : primary};
    return s;
}
