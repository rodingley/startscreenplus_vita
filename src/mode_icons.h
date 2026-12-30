// The Music app's shuffle and repeat pictures for the music panel (mode_icons.cpp).
#pragma once
#include <stdint.h>

namespace paf {
namespace graph {
class Surface;
class SurfaceCLUT;
}
}

extern const uint32_t kModeIconIds[];  // as music_modes.h's ICON_...
const int kModeIconSide = 64;
const uint32_t kModeIconBytes = 256 * 4 + kModeIconSide * kModeIconSide;  // its colours, then its pixels

// The cover thread: where the pictures go, one after another (NULL: no room now), and
// then that all of them are there.
uint8_t* modeIconRoom();
void modeIconsRead();
// The UI thread: whether they are, and one as a texture, or one with nothing on it
// (NULL when PAF wouldn't make it). They're kept: never to be let go.
bool modeIconsReady();
paf::graph::Surface* modeIcon(int icon);
paf::graph::Surface* modeIconBlank();

// One of Sony's pictures of 256 colours in other ones (UI thread): a copy over its pixels.
struct Recoloured {
    uint8_t* colours;                      // 256 of them, R, G, B, A
    paf::graph::Surface* copy;
};
typedef void (*ColourFn)(const uint8_t* was, const void* arg, uint8_t* to);
// Memory for that many, kept once there; false: none now.
bool recolourReady(Recoloured* r, int count);
// The 256 colours of a picture of that size, NULL when it isn't one.
const uint8_t* pictureColours(paf::graph::Surface* s, int w, int h);
// Kept: never to be let go. NULL: PAF wouldn't make it.
paf::graph::Surface* recolouredCopy(Recoloured& r, paf::graph::Surface* sonys, ColourFn fn, const void* arg);
// Sony's list lights for a bottom row (made[0]) and a lone one (made[1]), from its top row's and
// its middle one's (UI thread). Kept: never to be let go. false: not made, once and for all.
bool roundGlows(paf::graph::Surface* top, paf::graph::Surface* middle, paf::graph::Surface* made[2]);
