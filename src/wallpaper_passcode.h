#pragma once

#include <paf.h>

// The picture when it's ready to be shown, or NULL (wallpaper.cpp).
paf::graph::Surface* wallpaperPicture();
// The one for the passcode screen: none after a peel with Sony's blue behind it, as the two
// are one picture, even when it is ready by then.
paf::graph::Surface* wallpaperAfterPeel();
// How wide it is to be drawn, 544 high: 960, or more for one whose sides are off the screen.
float wallpaperWide();

// The wallpaper on the passcode screen and on the page under the start screen
// (wallpaper_passcode.cpp). All on SceShell's UI thread.

// Every time round SceShell's UI loop, after the start screen has gone too:
// the picture to show there, or NULL for Sony's own blue (the passcode screen's keys
// are dark with either). The picture stays the caller's: each page takes a
// reference of its own and drops it when Sony closes it.
void wallpaperPasscodeTick(paf::graph::Surface* picture);
// After the start screen's setup.
void wallpaperPasscodeScreen();
// Once ScePaf has loaded: sees the passcode screen open.
void wallpaperWatchPasscode();
// The passcode screen is up with the picture: don't free or replace it.
bool wallpaperPasscodeShowing();
