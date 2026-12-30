// The settings file's text (settings.h). No system calls: the same code runs
// on the Vita and in the host test (tests/settings).
#include "settings.h"

namespace {

struct Item {
    const char* key;
    int Settings::*field;
    int standard, most;  // values run from 0 to most
};
const Item kItems[kSettings] = {
    {"glass", &Settings::glass, GLASS_STANDARD, GLASS_CLEAR},
    {"music", &Settings::music, 1, 1},
    {"notifications", &Settings::notifications, 1, 1},
    {"back_button", &Settings::backButton, 1, 1},
    {"wallpaper", &Settings::wallpaper, WALLPAPER_DEFAULT, WALLPAPER_OWN},
    {"primary_panel", &Settings::primaryPanel, PRIMARY_NOTIFICATIONS, PRIMARY_MUSIC},
    {"peel_zoom", &Settings::peelZoom, 1, 1},
};

bool blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }

}  // namespace

const char* settingsKey(int i) { return kItems[i].key; }
int* settingsField(Settings& s, int i) { return &(s.*kItems[i].field); }
bool settingsValid(int i, int value) { return value >= 0 && value <= kItems[i].most; }

void settingsDefaults(Settings& s) {
    for (int i = 0; i < kSettings; i++) s.*kItems[i].field = kItems[i].standard;
}

// key=digit lines; anything else is passed over: a number that isn't a choice
// any more is Default. A theme could be chosen by name once, theme=<name> in
// place of the wallpaper's line: that is the home screen's picture now.
void settingsParse(Settings& s, const char* text, int len) {
    settingsDefaults(s);
    for (int pos = 0; pos < len;) {
        int end = pos;
        while (end < len && text[end] != '\n') end++;
        int a = pos, b = end;
        while (a < b && blank(text[a])) a++;
        while (b > a && blank(text[b - 1])) b--;
        for (int i = 0; i < kSettings; i++) {
            int k = 0;
            while (kItems[i].key[k] && a + k < b && text[a + k] == kItems[i].key[k]) k++;
            if (kItems[i].key[k] || a + k + 2 != b || text[a + k] != '=') continue;
            const int v = text[a + k + 1] - '0';
            if (settingsValid(i, v)) s.*kItems[i].field = v;
        }
        static const char kTheme[] = "theme=";
        int k = 0;
        while (kTheme[k] && a + k < b && text[a + k] == kTheme[k]) k++;
        if (!kTheme[k] && a + k < b) s.wallpaper = WALLPAPER_HOME;
        pos = end + 1;
    }
}

int settingsFormat(const Settings& s, char* out, int cap) {
    static const char kTop[] = "# Start Screen Plus: Settings > Theme & Background > Start Screen Plus\n";
    int n = 0;
    for (const char* p = kTop; *p; p++) {
        if (n == cap) return -1;
        out[n++] = *p;
    }
    for (int i = 0; i < kSettings; i++) {
        for (const char* p = kItems[i].key; *p; p++) {
            if (n == cap) return -1;
            out[n++] = *p;
        }
        if (n + 3 > cap) return -1;
        out[n++] = '=';
        out[n++] = (char)('0' + s.*kItems[i].field);
        out[n++] = '\n';
    }
    return n;
}
