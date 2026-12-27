#pragma once

#include <stdint.h>

// The start screen peeled with a hold of the back button, as Sony's LiveArea
// is (peel.cpp). Both on SceShell's UI thread.

// From the start screen setup hook, after Sony's setup: its object.
void peelStartScreen(uint32_t lockObj);
// Every time round SceShell's UI loop.
void peelTick();
// The start screen is moving under a finger or peeling now.
bool peelMoving();
// The part of its texture (x, y, width, height, of 0 to 1) the start screen's
// page turn shows as the page. False with no page turn, or not as expected.
bool peelPart(float* part);
// SceShell has been told the screen is off (it goes on drawing until the Vita sleeps).
bool lockScreenOff();
