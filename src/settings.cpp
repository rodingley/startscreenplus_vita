// The settings file on the Vita, and the start screen's side (settings.h).
// On ur0, beside the log: ux0 may not be there when SceShell starts.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include <stdint.h>

#include "settings.h"

void logLine(const char* fmt, ...);  // main.cpp

namespace {

const int kMaxFile = 1024;
Settings g_settings = {GLASS_STANDARD, 1, 1, 1, WALLPAPER_DEFAULT, PRIMARY_NOTIFICATIONS, 1};
volatile int g_now = -1;  // the wallpaper in the file now
const char* const kWallpaper[3] = {"Home Screen", "Default", "own picture"};

}  // namespace

int settingsRead(Settings& s) {
    char text[kMaxFile];
    settingsDefaults(s);
    // The new file alone: the Vita stopped between the two steps of a write.
    // Then its own name again: Settings may give it that between the two looks.
    const char* const paths[3] = {SETTINGS_PATH, SETTINGS_NEW, SETTINGS_PATH};
    int first = 0;
    for (int i = 0; i < 3; i++) {
        const SceUID fd = sceIoOpen(paths[i], SCE_O_RDONLY, 0);
        int n = fd;
        if (fd >= 0) {
            n = sceIoRead(fd, text, sizeof(text));
            sceIoClose(fd);
        }
        if (n > 0) {
            settingsParse(s, text, n);
            return n;
        }
        if (i == 0) first = n;
    }
    return first;
}

int settingsWrite(const Settings& s) {
    char text[kMaxFile];
    const int n = settingsFormat(s, text, sizeof(text));
    if (n < 0) return n;
    const SceUID fd = sceIoOpen(SETTINGS_NEW, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0) return fd;
    const int wrote = sceIoWrite(fd, text, n), closed = sceIoClose(fd);
    if (wrote != n || closed < 0) {
        sceIoRemove(SETTINGS_NEW);
        return wrote < 0 ? wrote : closed < 0 ? closed : -1;
    }
    sceIoRemove(SETTINGS_PATH);
    const int rc = sceIoRename(SETTINGS_NEW, SETTINGS_PATH);
    return rc < 0 ? rc : 0;
}

void settingsLoad() {
    static const char* const kGlass[3] = {"light", "standard", "dark"};
    Settings s;
    const int rc = settingsRead(s);
    g_settings = s;
    g_now = s.wallpaper;
    logLine("settings: glass %s, music %s, notifications %s, back button %s, wallpaper %s, primary panel %s, peel zoom %s (%s 0x%X)", kGlass[s.glass],
            s.music ? "on" : "off", s.notifications ? "on" : "off", s.backButton ? "on" : "off",
            kWallpaper[s.wallpaper], s.primaryPanel == PRIMARY_MUSIC ? "music" : "notifications", s.peelZoom ? "on" : "off", rc > 0 ? "file, bytes" : "no file:", (unsigned)rc);
}

float settingsGlass() { return 0.25f * (g_settings.glass + 1); }
bool settingsMusic() { return g_settings.music != 0; }
bool settingsNotifications() { return g_settings.notifications != 0; }
bool settingsBackButton() { return g_settings.backButton != 0; }
bool settingsPeelZoom() { return g_settings.peelZoom != 0; }
bool settingsMusicFirst() { return g_settings.primaryPanel == PRIMARY_MUSIC; }
int settingsWallpaper() { return g_settings.wallpaper; }
int settingsWallpaperNow() { return g_now; }

bool settingsLook(int64_t us) {
    static SceIoStat last;
    static bool again;
    static int64_t seen;
    SceIoStat now;
    sceClibMemset(&now, 0, sizeof(now));
    if (sceIoGetstat(SETTINGS_PATH, &now) < 0) return false;  // none, or just being put in place
    const bool same = now.st_size == last.st_size && !sceClibMemcmp(&now.st_mtime, &last.st_mtime, sizeof(now.st_mtime));
    if (same && !again) return false;
    last = now;
    Settings s;
    const bool read = settingsRead(s) > 0;
    // A file's time goes in steps of two seconds and its size stays: a change
    // within the step just seen doesn't show, so it's read again until that's over.
    if (!same) seen = us;
    again = us - seen < 2000000 || !read;
    if (!read) return false;
    if (g_now != s.wallpaper) logLine("settings: wallpaper %s now", kWallpaper[s.wallpaper]);
    g_now = s.wallpaper;
    return true;
}
