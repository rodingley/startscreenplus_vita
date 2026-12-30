// Which of the settings page's rows show, as they come and go in Sony's own
// pages (Accessibility > Closed Captions): only those that do something now. No system calls: tests/settings runs it.
#pragma once

#include "settings.h"

// The ones that can go, and the ones that make them.
enum { ROW_PRIMARY_PANEL, ROW_GLASS, kRowsThatGo };
const char* const kRowThatGoes[kRowsThatGo] = {"ssp_primary_panel", "ssp_glass"};
const char* const kRowThatMakes[2] = {"ssp_music", "ssp_notifications"};

// Primary Panel: with two panels to choose from. Panel Opacity: without a theme's own
// colours, which take its place. With both panels off too: the passcode screen has it.
inline bool rowShows(int row, const Settings& s, bool themed) {
    if (row == ROW_PRIMARY_PANEL) return s.music && s.notifications;
    return !themed;
}

// Whether a theme other than the Vita's own is on, by the registry's name for it, as SceShell
// (3.65: 0x520C) and Settings' Start Screen page (0x8111C5FA) tell it. The one way every
// setting asks.
inline bool themeIsOn(const char* theme) {
    const char* const own = "vs0:data/internal/theme";
    int i = 0;
    while (own[i] && theme[i] == own[i]) i++;
    return theme[0] && (own[i] || theme[i]);
}
// Whether it is on the start screen too, and so on the panels: with a photo or Default
// picked there (/CONFIG/THEME/wallpaper, 1 and 0; 2 is the theme's) SceShell gives the start
// screen no theme (3.65: 0x23B85A). read: under 0 it couldn't be, and it has the theme.
inline bool themeOnPanels(bool themeOn, int read, int wallpaper) { return themeOn && (read < 0 || wallpaper == 2); }
// Peel Background once a theme has been put on, whatever it was before, a photo too: the theme's
// picture, or Default with the Vita's own. As SceShell does with the start screen's (0x568A:
// /CONFIG/THEME/wallpaper 2 or 0) and every page's of the home screen (rodi, 30 Dec 2026).
inline int peelForTheme(bool themeOn) { return themeOn ? (int)WALLPAPER_HOME : (int)WALLPAPER_DEFAULT; }
// The Peel Background for a setting. With the Vita's own theme on, the start screen has
// Sony's blue (SceShell 0x568A), so the theme's picture is that one too; the setting
// stays, and the next theme has its own again.
inline int peelWith(int wallpaper, bool themeOn) {
    return wallpaper == WALLPAPER_HOME && !themeOn ? (int)WALLPAPER_DEFAULT : wallpaper;
}
