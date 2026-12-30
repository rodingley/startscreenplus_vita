/*
 * Start Screen Plus: the notification panel and the two-panel layout.
 *
 * The panel is Sony's own start-screen notification list (power_manage_plugin's
 * 0xF8423B8D group, filled by SceShell's own job), made to do what the home
 * screen's notification panel does: every notification Sony reads shows (its
 * cap of 3 raised), three rows at most with the rest scrolling, a tap opens
 * the app the home screen's way, long text slides along. The music panel
 * (main.cpp) is laid out beside it.
 */
#pragma once

#include <stdint.h>

namespace paf {
namespace ui {
class Widget;
}
}

// At module start, with SceShell's module: patches and hooks, each checked
// against this firmware's table first. Nothing is changed if anything is off.
void notifyInit(uint32_t shellNid, int shellModid, const uint8_t* shellText, uint32_t shellTextSize);
// At module stop: Sony's code as it was.
void notifyStop();
// Each new start screen, before the music panel is added: SceShell's start
// screen object (the setup function's first argument) and its page.
void notifyScreen(uint32_t lockObj, paf::ui::Widget* page);
// After the music panel is added: Sony's list becomes ours, or stays Sony's when nothing
// says how long this start screen is up (watched: addPanel's answer).
void notifyOpen(bool watched);
// Every UI tick: whether the start screen and the music panel are up.
void notifyTick(bool screenAlive, bool musicShown);
// The UI thread's log lines wait in memory while any of them is on (main.cpp).
enum { LOG_PEEL = 1, LOG_LIST = 2, LOG_TICK = 4, LOG_SETUP = 8 };
void logHold(int who, bool on);
// Sony's page turn began a peel (peel.cpp): a tap's launch is over.
void notifyPeelBegan();
// One of Sony's screens lies over this widget of the start screen's and takes its touches:
// a dialog, a call, the power-off screen. (The touch panel and the buttons are read here
// directly, so what is meant for it would reach what lies under it too.)
bool sonyScreenOver(paf::ui::Widget* ours);
// How far Sony has faded the notifications as the screen peels (1: not at all).
float notifyFade();
// The click of the music panel's buttons, played here in place of PAF's, which is lost
// when no sound came just before it. A button made: its own switched off (false: it
// stays PAF's). A finger landed on it. It was pressed. Every UI tick.
bool ownSound(paf::ui::Widget* button);
void clickLanded(paf::ui::Widget* button);
void clickSoon(paf::ui::Widget* button);
void clickTick(bool screenAlive);
// One of Sony's common sounds, by its number, after a button's click still to come.
void commonSoon(int number);
// The custom theme's notification colours (red, green, blue, alpha, 0 to 1),
// as Sony's rows take them, for this start screen; false without a custom
// theme. A background with alpha 0 is none.
bool notifyThemeColours(float border[4], float bg[4], float font[4]);
const float kFrameAlpha = 0.24f;  // without one: the outline's white, as Sony draws it round the notifications
// Its new notifications' glow's (R, G, B, A), until the next start screen: NULL without one.
const uint8_t* notifyThemeGlow();

// The start screen's four panel slots, in screen pixels
// with the status bar (picture y + 32): each panel's glass 386 x 212 from
// these corners, columns 7 empty pixels apart and rows 8, its content 7 empty
// pixels inside the glass (so 8 from the glass's outermost pixel). The lines
// between notifications are part of the panel, not of its content.
const float kSlotGlassX[2] = {46, 439};
const float kSlotGlassY[2] = {72, 292};
const float kSlotGlassW = 386, kSlotGlassH = 212;
const float kContentInset = 8;

// Defined in main.cpp: the music panel moved into the slot content whose top
// left is (contentLeft, contentTop) on the screen (dead centre in it).
void placeMusicPanel(float contentLeft, float contentTop);
// Defined in main.cpp: the music panel's play button on this start screen
// (there with the panel hidden too), NULL when there is none.
paf::ui::Widget* musicButton();
// One of PAF's own timers, for what moves or changes size: how long, and which curve.
void* pafTimer(float ms, int curve);
