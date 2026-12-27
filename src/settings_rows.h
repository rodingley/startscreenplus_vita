// Which of the settings page's rows show, as they come and go in Sony's own
// pages (Accessibility > Closed Captions): only those that do something now. No system calls: tests/settings runs it.
#pragma once

#include "settings.h"

// The ones that can go, and the ones that make them.
enum { ROW_PRIMARY_PANEL, ROW_GLASS, kRowsThatGo };
const char* const kRowThatGoes[kRowsThatGo] = {"ssp_primary_panel", "ssp_glass"};
const char* const kRowThatMakes[2] = {"ssp_music", "ssp_notifications"};

// Primary Panel: with two panels to choose from. Panel Opacity: with a panel,
// and no custom theme, which colours both itself.
inline bool rowShows(int row, const Settings& s, bool customTheme) {
    if (row == ROW_PRIMARY_PANEL) return s.music && s.notifications;
    return (s.music || s.notifications) && !customTheme;
}

// The theme in use, as the registry has it: a custom one is on the memory card
// or in ur0:, Sony's own in vs0: or none at all.
inline bool isCustomTheme(const char* theme) {
    return (theme[0] == 'u' && (theme[1] == 'x' || theme[1] == 'r')) && theme[2] == '0' && theme[3] == ':';
}
