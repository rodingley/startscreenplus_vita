// Start Screen Plus's settings: chosen in Sony's Settings app
// (settings_page.cpp), kept in SETTINGS_PATH, and read by the start screen's
// side at each start screen.
#pragma once

#include <stdint.h>

#define SETTINGS_PATH "ur0:tai/StartScreenPlus_settings.txt"
#define SETTINGS_NEW SETTINGS_PATH ".new"
// The pictures' folder, also on ur0: there from the start, as the memory card isn't.
#define PICTURE_DIR "ur0:data/StartScreenPlus"

enum { GLASS_LIGHT, GLASS_STANDARD, GLASS_DARK };  // 25, 50 and 75% black
enum { WALLPAPER_HOME, WALLPAPER_DEFAULT, WALLPAPER_OWN };
enum { PRIMARY_NOTIFICATIONS, PRIMARY_MUSIC };

struct Settings {
    int glass;          // GLASS_*
    int music;          // the music panel, 0 or 1
    int notifications;  // the notification panel, 0 or 1 (0: none at all)
    int backButton;     // a hold of the back button peels, 0 or 1
    int wallpaper;      // WALLPAPER_*
    int primaryPanel;   // PRIMARY_*: which one is in the primary place when both show
    int peelZoom;       // Sony's zoom once the start screen is peeled, 0 or 1 (0: it stays still)
};

// ── The file (no system calls: settings_file.cpp, tested on the host) ───────
// The settings in the registry's way: a key each, by number.
const int kSettings = 7;
const char* settingsKey(int i);
int* settingsField(Settings& s, int i);
// As they are with no file, or for a value that is missing or can't be: the
// standard glass, both panels, the notifications the primary one, the button
// peel, Sony's zoom, and Sony's own wallpaper.
void settingsDefaults(Settings& s);
void settingsParse(Settings& s, const char* text, int len);
bool settingsValid(int i, int value);
// The file's text: its length, or -1 when it doesn't fit in cap.
int settingsFormat(const Settings& s, char* out, int cap);

// ── On the Vita (settings.cpp) ──────────────────────────────────────────────
// The file as it is now; the defaults when it can't be read. Its error code
// (or how many bytes were read).
int settingsRead(Settings& s);
// A new file first, then in the old one's place: 0, or an error code.
int settingsWrite(const Settings& s);

// The start screen's side: read once at each start screen, with a log line,
// before anything uses them.
void settingsLoad();
float settingsGlass();  // the dark's alpha
bool settingsMusic();
bool settingsNotifications();
bool settingsBackButton();
bool settingsPeelZoom();
bool settingsMusicFirst();  // the music is the primary panel
int settingsWallpaper();  // WALLPAPER_*

// Between start screens: the wallpaper as the file has it now, -1 before the
// first start screen. Those above stay as that start screen read them.
int settingsWallpaperNow();
// Looks whether the file was written since the last time, by its time and
// size, and reads it then. True when it was read. us: the time now. For one
// thread, off the UI's.
bool settingsLook(int64_t us);
