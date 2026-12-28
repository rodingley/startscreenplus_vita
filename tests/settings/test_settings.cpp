// The settings file's test, run by every make: what is written is read back,
// and a missing, damaged or made-up file never gives a value out of range.
#include "settings.h"
#include "settings_rows.h"

#include <cstdio>
#include <cstring>

static int g_failed;
static void want(bool ok, const char* what) {
    if (!ok && ++g_failed <= 10) std::printf("settings: FAILED: %s\n", what);
}
static bool standard(const Settings& s) {
    return s.glass == GLASS_STANDARD && s.music == 1 && s.notifications == 1 && s.backButton == 1 &&
           s.wallpaper == WALLPAPER_DEFAULT && s.primaryPanel == PRIMARY_NOTIFICATIONS && s.peelZoom == 1;
}
static Settings read(const char* text) {
    Settings s;
    settingsParse(s, text, (int)std::strlen(text));
    return s;
}

int main() {
    want(standard(read("")), "no file: the standard settings");
    want(standard(read("glass=3\nmusic=2\nwallpaper=9\nback_button=-1\nnotifications=\nglass\n=1\n#music=0\nxmusic=0\nmusic=00\nprimary_panel=2\nprimary=1\n")),
         "values that can't be are passed over");
    const Settings r = read("wallpaper=0\r\n  glass=2 \r\nnotifications=0");
    want(r.wallpaper == WALLPAPER_HOME && r.glass == GLASS_DARK && r.notifications == 0 && r.music == 1, "read as written");
    // Sony's waves were choices once, 3 to 33: Default now, whatever is before it.
    for (int i = 3; i < 100; i++) {
        char old[64];
        std::snprintf(old, sizeof(old), "glass=2\nwallpaper=%d\n", i);
        want(read(old).wallpaper == WALLPAPER_DEFAULT && read(old).glass == GLASS_DARK, "a wave that was chosen is Default");
    }
    // A theme could be chosen by name once: the home screen's picture now.
    want(read("wallpaper=1\ntheme=ux0:customtheme/My theme = 2 \xE2\x98\x85\nmusic=0\n").wallpaper == WALLPAPER_HOME &&
             read("glass=0\ntheme=ux0:theme/PCSF00688-P000000000002914").wallpaper == WALLPAPER_HOME, "a theme that was chosen is the home screen's");
    want(standard(read("theme=\ntheme= \nxtheme=a\ntheme\n")), "no theme's name: passed over");
    want(read("primary_panel=1\n").primaryPanel == PRIMARY_MUSIC, "the music the primary panel");
    want(read("peel_zoom=0\n").peelZoom == 0, "the zoom off");
    int all = 0;
    char text[512];
    for (int g = 0; g < 3; g++)
        for (int b = 0; b < 16; b++)
            for (int w = 0; w < 6; w++, all++) {
                Settings s = {g, b & 1, b >> 1 & 1, b >> 2 & 1, w % 3, w / 3, b >> 3};
                Settings back;
                const int n = settingsFormat(s, text, sizeof(text));
                settingsParse(back, text, n);
                want(n > 0 && !std::memcmp(&s, &back, sizeof(s)), "written and read back");
                want(settingsFormat(s, text, n - 1) < 0, "too little room refused");
            }
    // The rows that come and go: Primary Panel with both panels on; Panel Opacity
    // with one on, and no custom theme.
    for (int b = 0; b < 8; b++) {
        const bool m = b & 1, n = b >> 1 & 1, theme = b >> 2 & 1;
        const Settings s = {1, m, n, 1, 1, 0, 1};
        want(rowShows(ROW_PRIMARY_PANEL, s, theme) == (m && n), "Primary Panel there with both panels only");
        want(rowShows(ROW_GLASS, s, theme) == ((m || n) && !theme), "Panel Opacity there when it does something only");
    }
    want(isCustomTheme("ux0:theme/PCSF00688-P000000000002914") && isCustomTheme("ux0:customtheme/VitaTheme") &&
             isCustomTheme("ur0:customtheme/Next") && isCustomTheme("uma0:x") == false, "custom themes known");
    want(!isCustomTheme("") && !isCustomTheme("u") && !isCustomTheme("vs0:data/internal/theme") && !isCustomTheme("default"),
         "Sony's own theme isn't a custom one");
    unsigned seed = 1;
    for (int i = 0; i < 20000; i++) {
        const Settings s = {1, 1, 1, 1, 1, 1, 1};
        const int n = settingsFormat(s, text, sizeof(text));
        for (int k = 0; k < 4; k++) {
            seed = seed * 1103515245u + 12345u;
            text[(seed >> 8) % (unsigned)n] = (char)(seed >> 20);
        }
        Settings back;
        settingsParse(back, text, n);
        for (int k = 0; k < kSettings; k++)
            want(settingsValid(k, *settingsField(back, k)), "a value out of range");
    }
    if (g_failed) return 1;
    std::printf("settings: %d sets written and read back, 20000 damaged files read safely\n", all);
    return 0;
}
