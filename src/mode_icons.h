// The Music app's shuffle and repeat pictures for the music panel (mode_icons.cpp).
#pragma once
#include <stdint.h>

namespace paf {
namespace graph {
class Surface;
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
