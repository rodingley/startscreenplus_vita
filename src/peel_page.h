// What the Peel Background page does, as Sony's Start Screen page beside it
// (3.65's Settings app; the same code from 3.60 to 3.74). picture_page.cpp and
// settings_page.cpp do it. No system calls: tests/picture_page runs it.
#pragma once
#include <stdint.h>

#include "settings.h"

// A box's picture is on it: the photo only while it is the one in use, or else
// Sony's empty tile, the camera over either (0x8111FD1C, 0x8111FE8E).
inline bool boxShows(int wallpaper, int chosen) { return wallpaper != WALLPAPER_OWN || chosen == WALLPAPER_OWN; }

// A small picture: there once the thread has it, then PAF's to draw.
enum { PICTURE_NONE, PICTURE_ASKED, PICTURE_MADE, PICTURE_NOT_MADE, PICTURE_LEAVING };
// A box has a small picture of its own, as Sony's page: the home screen's its theme's
// (0x81118E40 by 0x8111381A) or its picture made small, Default the one Sony's page has
// for it (0x811797B2). Without one, the picture itself. (The second page always has that:
// 0x81115E0E.) small: how far it is.
inline bool boxOfSmall(int wallpaper, int small) { return wallpaper != WALLPAPER_OWN && small != PICTURE_NOT_MADE; }
// Its name is told before the small one is.
inline bool nameKnown(int package) { return package == PICTURE_MADE || package == PICTURE_NOT_MADE; }
// The thread can begin on both: nothing draws either any more.
inline bool homeAsked(int home, int package) { return home == PICTURE_ASKED && package == PICTURE_ASKED; }

// The check mark's place: the one in use, none under the second page
// (0x811167A4) and again once it goes (0x81116686).
const int kNoMark = -1;
inline int markOn(int chosen, bool covered) { return covered ? kNoMark : chosen; }

// A picture comes up in 300 ms, a photo at once (0x8111D6EE).
inline float pictureAlpha(int wallpaper, int64_t sinceUs) {
    return wallpaper == WALLPAPER_OWN || sinceUs >= 300000 ? 1 : sinceUs <= 0 ? 0 : sinceUs / 300000.0f;
}

// A tap: on the photo's box Sony's list, at once and with nothing set
// (0x8111FA26); on another the second page (0x81116C8C), or without one it's set.
enum PeelTap { TAP_LIST, TAP_SECOND, TAP_SET };
inline PeelTap peelTap(int wallpaper, bool second) {
    return wallpaper == WALLPAPER_OWN ? TAP_LIST : second ? TAP_SECOND : TAP_SET;
}
// The setting once the list is over: the photo only when it's there, made
// (0x81120148, 0x81116CA6).
inline int afterPhoto(int chosen, bool made) { return made ? (int)WALLPAPER_OWN : chosen; }

// Select (0x811164E4): "Please wait..." first, then it's set, then back.
enum PeelStep { PEEL_NOTHING, PEEL_WAIT, PEEL_SET };
struct PeelSelect {
    int ticks = 0;  // since it was pressed, 0: it wasn't
};
inline PeelStep peelPressed(PeelSelect& s) {
    if (s.ticks) return PEEL_NOTHING;  // twice
    s.ticks = 1;
    return PEEL_WAIT;
}
inline PeelStep peelSelect(PeelSelect& s) {
    if (!s.ticks || ++s.ticks < 3) return PEEL_NOTHING;  // the box is drawn first
    s.ticks = 0;
    return PEEL_SET;
}

// Sony has the word under the photo's box at this size in three languages, as
// the registry numbers them (0x8111968C); 0: as the template has it.
inline float photoWordSize(int language) { return language >= 10 && language <= 12 ? 20 : 0; }
