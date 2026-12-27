// Shuffle and repeat on the music panel (src/music_modes.h), on the computer: what a tap
// asks for and shows, against a stand-in for SceShell's music service that behaves as
// its code does: a call returns before the status has changed, repeat 2 and shuffle 0
// are refused, and the Music app can change either at any time.
#include <stdio.h>
#include <string.h>

#include "music_modes.h"

static int g_failed;
#define CHECK(c)                                                       \
    do {                                                               \
        if (!(c)) {                                                    \
            printf("modes: line %d: not so: %s\n", __LINE__, #c);      \
            g_failed++;                                                \
        }                                                              \
    } while (0)

struct Service {
    uint32_t status[2] = {SHUFFLE_OFF, REPEAT_OFF};  // what it says
    uint32_t next[2] = {SHUFFLE_OFF, REPEAT_OFF};    // what it has been told
    int64_t due[2] = {0, 0};
    int64_t takes = 30000;  // from the call to the status
    int calls = 0;
    bool answers = true;
    int set(int mode, int v, int64_t now) {
        calls++;
        if (mode == MODE_REPEAT ? v != 0 && v != 1 && v != 3 : v != 1 && v != 2) return (int)0x80100E00;
        next[mode] = (uint32_t)v;
        due[mode] = now + takes;
        return 0;
    }
    bool poll(int64_t now, uint32_t st[2]) {
        for (int i = 0; i < 2; i++)
            if (now >= due[i]) status[i] = next[i];
        memset(st, 0, 8);  // as the plugin clears it
        if (answers) memcpy(st, status, 8);
        return answers;
    }
};

// The plugin's side of it, as main.cpp has it: press on the UI thread, then the music
// thread's askMode and pollMusic.
struct Panel {
    Service& s;
    int said[2] = {SHUFFLE_OFF, REPEAT_OFF};  // what the service last said
    int shownAtOnce = -1;
    ModeAsk asks[2] = {};
    explicit Panel(Service& of) : s(of) {}
    bool tap(int mode, int64_t now) {
        ModeAsk& a = asks[mode];
        if (!a.take(modeNext(mode, said[mode]))) return false;
        shownAtOnce = shows(mode);
        uint32_t st[2];
        int is[2] = {-1, -1};
        if (s.poll(now, st)) modesSaid(st[0], st[1], is);
        if (is[mode] < 0) {
            a.drop();
            return false;
        }
        const int to = modeNext(mode, is[mode]);
        if (s.set(mode, to, now) < 0) {
            a.drop();
            return false;
        }
        a.sent(is[mode], to, now);
        return true;
    }
    void poll(int64_t now) {
        uint32_t st[2];
        if (s.poll(now, st)) modesSaid(st[0], st[1], said);
        for (int i = 0; i < 2; i++) asks[i].answered(said[i], now);
    }
    int shows(int mode) { return asks[mode].showing(said[mode]); }
};

int main() {
    // The Music app's order and pictures.
    CHECK(modeNext(MODE_REPEAT, REPEAT_OFF) == REPEAT_ALL);
    CHECK(modeNext(MODE_REPEAT, REPEAT_ALL) == REPEAT_ONE);
    CHECK(modeNext(MODE_REPEAT, REPEAT_ONE) == REPEAT_OFF);
    CHECK(modeNext(MODE_SHUFFLE, SHUFFLE_OFF) == SHUFFLE_ON);
    CHECK(modeNext(MODE_SHUFFLE, SHUFFLE_ON) == SHUFFLE_OFF);
    for (int v = -3; v < 9; v++) {  // whatever it is, only what the service takes is asked for
        CHECK(modeKnown(MODE_REPEAT, modeNext(MODE_REPEAT, v)));
        CHECK(modeKnown(MODE_SHUFFLE, modeNext(MODE_SHUFFLE, v)));
        CHECK(modeIconOf(MODE_REPEAT, v) == (v == REPEAT_ONE ? ICON_REPEAT_ONE : ICON_REPEAT));
        CHECK(modeIconOf(MODE_SHUFFLE, v) == ICON_SHUFFLE);
        CHECK(modeOn(MODE_REPEAT, v) == (v == REPEAT_ALL || v == REPEAT_ONE));
        CHECK(modeOn(MODE_SHUFFLE, v) == (v == SHUFFLE_ON));
    }
    // Sony's lime made white, its shadow and how much of each shows left as they were.
    {
        uint8_t c[256 * 4];
        for (int i = 0; i < 256; i++) {
            const uint8_t lime[4] = {0xDE, 0xFD, 0x4D, (uint8_t)i}, dark[4] = {0, 0, 0, (uint8_t)i};
            memcpy(c + i * 4, i & 1 ? lime : dark, 4);
        }
        modeIconWhite(c);
        for (int i = 0; i < 256; i++)
            CHECK(c[i * 4] == (i & 1 ? 0xFD : 0) && c[i * 4 + 1] == c[i * 4] && c[i * 4 + 2] == c[i * 4] && c[i * 4 + 3] == i);
    }

    // Tap by tap, each seen before the next.
    {
        Service s;
        Panel p(s);
        int64_t t = 1000000;
        p.poll(t);
        const int order[6] = {REPEAT_ALL, REPEAT_ONE, REPEAT_OFF, REPEAT_ALL, REPEAT_ONE, REPEAT_OFF};
        for (int i = 0; i < 6; i++) {
            CHECK(p.tap(MODE_REPEAT, t));
            CHECK(p.shownAtOnce == order[i]);
            p.poll(t + 1000);  // the call is back, the status isn't: it doesn't flick back
            CHECK(p.said[MODE_REPEAT] != order[i] && p.shows(MODE_REPEAT) == order[i]);
            p.poll(t += 50000);
            CHECK(p.shows(MODE_REPEAT) == order[i]);
        }
        CHECK(p.tap(MODE_SHUFFLE, t));
        p.poll(t += 50000);
        CHECK(p.shows(MODE_SHUFFLE) == SHUFFLE_ON && p.shows(MODE_REPEAT) == REPEAT_OFF);
    }
    // Two quick taps: the second isn't taken from the old status, so never the same twice.
    {
        Service s;
        Panel p(s);
        p.poll(0);
        CHECK(p.tap(MODE_SHUFFLE, 0));
        CHECK(!p.tap(MODE_SHUFFLE, 10000));
        CHECK(p.tap(MODE_REPEAT, 10000));  // the other one is its own
        CHECK(s.calls == 2);
        p.poll(50000);
        CHECK(p.shows(MODE_SHUFFLE) == SHUFFLE_ON);
        CHECK(p.tap(MODE_SHUFFLE, 60000));
        p.poll(100000);
        CHECK(p.shows(MODE_SHUFFLE) == SHUFFLE_OFF);
    }
    // Changed in the Music app: shown at the next look, and the next tap goes on from it.
    {
        Service s;
        Panel p(s);
        p.poll(0);
        s.set(MODE_REPEAT, REPEAT_ONE, 0);
        p.poll(250000);
        CHECK(p.shows(MODE_REPEAT) == REPEAT_ONE);
        s.set(MODE_REPEAT, REPEAT_ALL, 250000);  // and again, not seen before the tap
        CHECK(p.tap(MODE_REPEAT, 300000));
        CHECK(p.shownAtOnce == REPEAT_OFF);  // from what it last said; asked for from what it is
        p.poll(400000);
        CHECK(p.shows(MODE_REPEAT) == REPEAT_ONE);
        // Changed there while a tap waits: that ends the wait too.
        s.takes = 500000;
        CHECK(p.tap(MODE_REPEAT, 400000));
        s.status[1] = s.next[1] = REPEAT_ALL;
        s.due[1] = 0;
        p.poll(450000);
        CHECK(p.asks[MODE_REPEAT].step == ModeAsk::NONE && p.shows(MODE_REPEAT) == REPEAT_ALL);
    }
    // The service doesn't answer (the Vita wakes): nothing is asked for, and nothing
    // changes on the panel: a cleared status would read as repeat all.
    {
        Service s;
        Panel p(s);
        p.poll(0);
        s.answers = false;
        p.poll(250000);
        CHECK(p.shows(MODE_REPEAT) == REPEAT_OFF && p.shows(MODE_SHUFFLE) == SHUFFLE_OFF);
        CHECK(!p.tap(MODE_REPEAT, 300000) && s.calls == 0);
        CHECK(p.shows(MODE_REPEAT) == REPEAT_OFF);  // shown for a moment, and taken back
        s.answers = true;
        CHECK(p.tap(MODE_REPEAT, 400000));  // and the button isn't stuck
    }
    // Taken but never done: 2 s, then the button is free again and shows what it says.
    {
        Service s;
        Panel p(s);
        s.takes = 1ll << 40;
        p.poll(0);
        CHECK(p.tap(MODE_REPEAT, 0));
        p.poll(1999999);
        CHECK(!p.tap(MODE_REPEAT, 1999999));
        p.poll(2000000);
        CHECK(p.shows(MODE_REPEAT) == REPEAT_OFF);
        CHECK(p.tap(MODE_REPEAT, 2000001));
    }
    // Words that aren't its: what was said before stays.
    {
        int said[kModes] = {SHUFFLE_ON, REPEAT_ONE};
        modesSaid(0, 2, said);
        CHECK(said[0] == SHUFFLE_ON && said[1] == REPEAT_ONE);
        modesSaid(7, 0xFFFFFFFFu, said);
        CHECK(said[0] == SHUFFLE_ON && said[1] == REPEAT_ONE);
        modesSaid(1, 3, said);
        CHECK(said[0] == SHUFFLE_OFF && said[1] == REPEAT_OFF);
    }
    CHECK(!strcmp(modeWord(MODE_REPEAT, 0), "all") && !strcmp(modeWord(MODE_REPEAT, 2), "not known"));
    printf("modes: %s\n", g_failed ? "FAILED" : "shuffle and repeat right");
    return g_failed != 0;
}
