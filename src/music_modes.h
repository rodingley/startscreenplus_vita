// Shuffle and repeat, as SceShell's music service numbers them, and what the Music
// app makes of them (3.65: 0x81013B20 and 0x81013D50 for a tap, 0x81013598 and
// 0x810132CC for what it shows; the same on every firmware). No Vita calls: tests/modes
// runs all of it on the computer.
#pragma once
#include <stdint.h>

enum { MODE_SHUFFLE, MODE_REPEAT, kModes };
enum { SHUFFLE_OFF = 1, SHUFFLE_ON = 2 };
enum { REPEAT_ALL = 0, REPEAT_ONE = 1, REPEAT_OFF = 3 };  // (the service refuses 2)

inline bool modeKnown(int mode, int v) {
    return mode == MODE_SHUFFLE ? v == SHUFFLE_OFF || v == SHUFFLE_ON : v == REPEAT_ALL || v == REPEAT_ONE || v == REPEAT_OFF;
}
// A status' two words; one that isn't theirs leaves what was said before.
inline void modesSaid(uint32_t shuffle, uint32_t repeat, int said[kModes]) {
    if (modeKnown(MODE_SHUFFLE, (int)shuffle)) said[MODE_SHUFFLE] = (int)shuffle;
    if (modeKnown(MODE_REPEAT, (int)repeat)) said[MODE_REPEAT] = (int)repeat;
}
// What a tap asks for: off and on; all, one, off and round again.
inline int modeNext(int mode, int v) {
    if (mode == MODE_SHUFFLE) return v == SHUFFLE_OFF ? SHUFFLE_ON : SHUFFLE_OFF;
    return v == REPEAT_ALL ? REPEAT_ONE : v == REPEAT_ONE ? REPEAT_OFF : REPEAT_ALL;
}

// The Music app's pictures for them: each kind once, as on and off are the same one.
enum { ICON_SHUFFLE, ICON_REPEAT, ICON_REPEAT_ONE, kModeIcons };
inline int modeIconOf(int mode, int v) {
    return mode == MODE_SHUFFLE ? ICON_SHUFFLE : v == REPEAT_ONE ? ICON_REPEAT_ONE : ICON_REPEAT;
}
inline bool modeOn(int mode, int v) { return mode == MODE_SHUFFLE ? v == SHUFFLE_ON : v == REPEAT_ALL || v == REPEAT_ONE; }
// Its 256 colours (R, G, B, A) are lime over a dark shadow: the lime made white, so the
// panel's ink colours it as it does the others.
inline void modeIconWhite(uint8_t* colours) {
    for (int i = 0; i < 256; i++) {
        uint8_t* c = colours + i * 4;
        uint8_t most = c[0] > c[1] ? c[0] : c[1];
        if (c[2] > most) most = c[2];
        c[0] = c[1] = c[2] = most;
    }
}
inline const char* modeWord(int mode, int v) {
    if (!modeKnown(mode, v)) return "not known";
    return !modeOn(mode, v) ? "off" : mode == MODE_SHUFFLE ? "on" : v == REPEAT_ONE ? "one" : "all";
}

// A tap's way through. The service answers the call before its status says so, so a
// second tap taken from the status now would ask for the same again: as in the Music
// app, the button takes no other tap until the status has changed, for 2 s at most.
struct ModeAsk {
    enum { NONE, QUEUED, SENT };
    volatile int step;  // the UI thread takes it from NONE to QUEUED, the music thread the rest
    int shows;          // the panel's, until it is answered
    int was, wanted;
    int64_t at;  // when the call returned

    bool take(int next) {
        if (step != NONE) return false;
        shows = next;
        step = QUEUED;
        return true;
    }
    void sent(int from, int to, int64_t now) {
        was = from;
        wanted = to;
        at = now;
        step = SENT;
    }
    void drop() { step = NONE; }
    int showing(int said) const { return step != NONE ? shows : said; }
    // A status asked for after the call: true when it ends the wait.
    bool answered(int said, int64_t now) {
        if (step != SENT || (said == was && now - at < 2000000)) return false;
        step = NONE;
        return true;
    }
};
