// The passcode screen's dark keys (src/passcode_keys.h), on every keypad and keyboard in
// each firmware's own ime_plugin.elf: exactly one of them, the one with the passcode's
// four boxes, is taken for the passcode's, and only while the start screen's passcode
// screen is open. Each of its keys is the size its glow is made for, and
// Sony's own code gives every key its own glow again as each press begins. Every make.
//
// usage: test_keys <folder of the firmwares>
#include <stdio.h>
#include <string.h>

#include <initializer_list>
#include <string>
#include <vector>

#include "passcode_keys.h"
#include "glow_shapes.h"
#include "theme_colours.h"

static int g_bad;
#define CHECK(x, ...) \
    do {              \
        if (!(x)) { g_bad++; printf("  MISS "); printf(__VA_ARGS__); printf("\n"); } \
    } while (0)

static std::vector<uint8_t> readAll(const std::string& path) {
    std::vector<uint8_t> d;
    if (FILE* f = fopen(path.c_str(), "rb")) {
        uint8_t b[65536];
        for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0;) d.insert(d.end(), b, b + n);
        fclose(f);
    }
    return d;
}

static void when() {
    int64_t since = 0;
    CHECK(keysStep(true, false, 5, &since) == KEYS_DARK, "it opens, whatever is behind it: dark");
    CHECK(keysStep(true, true, 6, &since) == KEYS_LEAVE, "dark once");
    CHECK(keysStep(false, true, 10, &since) == KEYS_LEAVE, "still sliding away");
    CHECK(keysStep(false, true, 999999, &since) == KEYS_LEAVE, "still sliding away, later");
    CHECK(keysStep(false, true, 1000010, &since) == KEYS_SONYS, "a second after it went: Sony's");
    CHECK(keysStep(true, true, 20, &since) == KEYS_LEAVE && !since, "open again within it: still dark");
    CHECK(keysStep(false, false, 50, &since) == KEYS_LEAVE, "no passcode screen: another keypad, never touched");
}

// The value a MOVW and a MOVT put in a register.
static uint32_t loaded(const uint8_t* movw, const uint8_t* movt) {
    uint32_t v[2];
    const uint8_t* const at[2] = {movw, movt};
    for (int i = 0; i < 2; i++) {
        const uint32_t a = at[i][0] | at[i][1] << 8, b = at[i][2] | at[i][3] << 8;
        v[i] = (a & 15) << 12 | (a >> 10 & 1) << 11 | (b >> 12 & 7) << 8 | (b & 0xFF);
    }
    return v[1] << 16 | v[0];
}

// A press's glow, in the passcode keypad's own code (3.65: 0x8101672E): up to '9' the
// one loaded before, up to 0x10001 (delete) one, up to 0x10003 (hide) another.
static void glows(const std::vector<uint8_t>& d, const char* v) {
    static const uint8_t kPick[] = {0x05, 0xDC, 0x2F, 0x2C, 0x40, 0xF3, 0x14, 0x81, 0x39, 0x2C, 0x0F, 0xDD, 0x10, 0xE1, 0x02,
                                    0x20, 0xC0, 0xF2, 0x01, 0x00, 0x84, 0x42, 0x03, 0xDC, 0xB4, 0xF1, 0x01, 0x1F, 0x16, 0xDD,
                                    0x07, 0xE1, 0x03, 0x20, 0xC0, 0xF2, 0x01, 0x00, 0x84, 0x42, 0x15, 0xDD, 0x01, 0xE1};
    int n = 0;
    for (size_t i = 12; i + 0x60 < d.size(); i += 2) {
        if (memcmp(&d[i], kPick, sizeof(kPick))) continue;
        n++;
        CHECK(loaded(&d[i - 12], &d[i - 4]) == 0x5FD2B4D9, "%s: a number's glow", v);
        CHECK(loaded(&d[i + 0x4C], &d[i + 0x50]) == 0x056AB7D0, "%s: delete's glow", v);
        CHECK(loaded(&d[i + 0x56], &d[i + 0x5A]) == 0xEE9B9654, "%s: hide's glow", v);
    }
    CHECK(n == 1, "%s: where a press picks its glow found %d times", v, n);
}

// The keys and the bar in a theme's colours, and Sony's blue glows in its glow's.
static void colours() {
    const PanelColours persona = {{1, 0xF5 / 255.0f, 0xC2 / 255.0f, 0x86 / 255.0f}, {0, 0, 0, 1}, {1, 0.5f, 0, 1}};
    const PanelColours next = {{0x18 / 255.0f, 0x1A / 255.0f, 0x1E / 255.0f, 0xE6 / 255.0f}, {1, 1, 1, 1}, {0, 0, 0, 0}};
    const PanelColours none = {{1, 1, 1, 0}, {1, 1, 1, 1}, {0.5f, 1, 0, 0.5f}};
    const PanelColours glass = {{0, 0, 0, 0.5f}, {1, 1, 1, 1}, {1, 1, 1, 0.24f}};  // no theme
    for (const PanelColours* p : {&persona, &next, &none, &glass}) {
        for (int i = 0; i < 1 << 16; i++) {  // a button on its panel: the same picture as the plate drawn over the background
            const uint8_t grey = (uint8_t)(i >> 8), a = (uint8_t)i, was[4] = {grey, grey, grey, a};
            uint8_t to[4];
            plateIn(was, *p, to);
            if (!grey) CHECK(to[3] == a && !to[0] && !to[1] && !to[2], "the plate's shadow with something under it");
            if (!a) CHECK(!to[3], "the background where the plate is clear");
            if (grey < 0x30 || !a) continue;
            for (int k = 0; k < 3; k++)
                for (float screen : {0.0f, 0.5f, 1.0f}) {
                    const float under = p->bg[k] * p->bg[3] + screen * (1 - p->bg[3]);
                    const float want = grey / 255.0f * p->text[k] * (a / 255.0f) + under * (1 - a / 255.0f);
                    const float got = to[k] / 255.0f * (to[3] / 255.0f) + screen * (1 - to[3] / 255.0f);
                    CHECK(want - got < 1.6f / 255 && got - want < 1.6f / 255, "a key isn't the panel's button");
                }
        }
        const uint8_t bar[4] = {0, 0, 0, kBarAlpha}, line[4] = {0, 0, 0, 106};
        uint8_t to[4];
        barIn(bar, *p, to);
        for (int k = 0; k < 4 && p->bg[3] > 0; k++) CHECK(to[k] == (uint8_t)(p->bg[k] * 255 + 0.5f), "the bar isn't the panel's background");
        barIn(line, *p, to);
        for (int k = 0; k < 4 && (k == 3 || p->edge[3] > 0); k++) CHECK(to[k] == (uint8_t)(p->edge[k] * 255 + 0.5f), "the bar's line isn't the panel's outline");
        const uint8_t clear[4] = {0, 0, 0, 0};
        barIn(clear, *p, to);
        CHECK(!to[3], "something where the bar has nothing");
    }
    // A number's sign at rest: the blue round it gone, the number itself (858BD3 to white) as solid as it was, its edge in between.
    for (int a = 0; a < 256; a++) {
        uint8_t to[4], before = 0;
        for (int part = 0; part <= 109; part++) {  // from that blue to the number's darkest
            const uint8_t was[4] = {(uint8_t)(0x18 + part), (uint8_t)(0x3E + part * 77 / 109), (uint8_t)(0xC6 + part * 13 / 109), (uint8_t)a};
            plainIn(was, to);
            CHECK(to[0] == 255 && to[1] == 255 && to[2] == 255 && to[3] >= before && (part || !to[3]) && (part < 94 || to[3] == a), "a number's edge");
            before = to[3];
        }
        const uint8_t white[4] = {250, 250, 250, (uint8_t)a};
        plainIn(white, to);
        CHECK(to[3] == a, "a number less solid than Sony's");
    }
    // Which of a number's two signs it is, by the lightest of its solid colours: 244 to 251 in the ten at
    // rest, 199 to 214 in the ten pressed; what is clear is white in both (ime_plugin.rco).
    for (int least = 199; least <= 251; least++) {
        uint8_t colours[256 * 4] = {0x18, 0x3E, 0xC6, 0};
        for (int k = 0; k < 4; k++) colours[255 * 4 + k] = k < 3 ? 255 : 0;
        for (int k = 0; k < 4; k++) colours[100 * 4 + k] = (uint8_t)(k < 2 ? least : 255);
        if (least <= 214 || least >= 244) CHECK(restSign(colours) == (least >= 244), "a number's sign taken for its other one");
    }
    // The light of what is pressed: added in a light words' colour, laid over in a dark one, the rest of the picture's word as it was.
    const struct { float c[4]; uint32_t how; const char* name; } kWords[] = {
        {{1, 1, 1, 1}, 2, "none, and Next"}, {{0, 0, 0, 1}, 1, "Persona 4 Golden and Uncharted"}, {{0x2F / 255.0f, 0x29 / 255.0f, 0x08 / 255.0f, 1}, 1, "Tearaway"},
        {{1, 0xB8 / 255.0f, 0x4B / 255.0f, 1}, 2, "an orange one"}, {{1, 0, 0, 1}, 1, "a red one"}};
    for (const auto& w : kWords)
        for (uint32_t was : {1u, 2u, 0x1A2F1u, 0x1A2F2u}) {
            uint32_t obj[16] = {};
            obj[0x30 / 4] = was;
            lightHow(obj, w.c);
            CHECK(obj[0x30 / 4] == ((was & ~0xFu) | w.how), "%s: the light of what is pressed", w.name);
        }
    lightHow(0, kWords[0].c);
    // The D-pad's outline: taken for the theme's only from Sony's, and back only from that one.
    const float glow[4] = {0xCA / 255.0f, 0, 0, 1}, others[4] = {0, 1, 0, 1}, asKept[4] = {0, 0.7490196228f, 1, 1};
    float now[4];
    memcpy(now, asKept, sizeof(now));
    CHECK(outlineTo(now, kSonysOutline, glow) && !memcmp(now, glow, sizeof(now)), "the outline isn't the glow's");
    CHECK(!outlineTo(now, kSonysOutline, others) && !memcmp(now, glow, sizeof(now)), "an outline that isn't Sony's changed");
    CHECK(outlineTo(now, glow, kSonysOutline) && outlineIs(now, asKept), "the outline isn't Sony's again");
    // A key's light under its sign, and back, each found by its number as before, the rest where it was.
    for (uint32_t first : {0u, 1u}) {
        Drawn all[4], was[4];
        uint32_t n = 0;
        for (uint32_t i = first; i < 4; i++, n++) all[n][0] = 100 + i, all[n][1] = 200 + i, all[n][2] = 0x5A800007 | i << 3;
        memcpy(was, all, sizeof(all));
        for (int again = 0; again < 2; again++) {
            CHECK(drawUnder(all, n, 3, 2), "a key's light and sign are there");
            CHECK(!memcmp(all, was, (n - 2) * sizeof(Drawn)) && !memcmp(all[n - 2], was[n - 1], sizeof(Drawn)) && !memcmp(all[n - 1], was[n - 2], sizeof(Drawn)),
                  "a key's light isn't just under its sign");
        }
        for (int again = 0; again < 2; again++) CHECK(drawUnder(all, n, 2, 3) && !memcmp(all, was, n * sizeof(Drawn)), "a key isn't as Sony made it again");
        CHECK(!drawUnder(all, n, 9, 2) && !drawUnder(all, n, 3, 9) && !drawUnder(all, 0, 3, 2) && !memcmp(all, was, n * sizeof(Drawn)), "one that isn't there");
    }
    const uint8_t sonys[3] = {0x38, 0xB6, 0xFF}, blue[3] = {0x12, 0xE6, 0xFF}, red[3] = {0xCA, 0, 0}, black[3] = {0, 0, 0}, white[3] = {255, 255, 255};
    CHECK(sonysGlow(sonys) && !sonysGlow(blue) && !sonysGlow(red), "Sony's own glow known");
    for (int i = 0; i < 1 << 16; i++) {
        const uint8_t was[4] = {(uint8_t)(i & 0xF0), (uint8_t)(i >> 4 & 0xF0), (uint8_t)(i >> 8 & 0xF0), (uint8_t)i};
        const int most = was[0] > was[1] ? (was[0] > was[2] ? was[0] : was[2]) : was[1] > was[2] ? was[1] : was[2];
        const int least = was[0] < was[1] ? (was[0] < was[2] ? was[0] : was[2]) : was[1] < was[2] ? was[1] : was[2];
        for (const uint8_t* c : {blue, red, white}) {
            uint8_t to[4];
            glowIn(was, c, to);
            const int m = to[0] > to[1] ? (to[0] > to[2] ? to[0] : to[2]) : to[1] > to[2] ? to[1] : to[2];
            CHECK(m == most && to[3] == was[3], "a glow as bright and as clear as Sony's");
            if (c == red) CHECK(to[0] == most && to[1] == least && to[2] == least, "a red one red, its white as white");
        }
        uint8_t to[4];
        glowIn(was, black, to);
        CHECK(to[0] == least && to[1] == least && to[2] == least, "none with a black one");
    }
}

// The round lights, from pictures laid out in every way PAF may have them.
static void lights() {
    enum { LINES, DOWN_FIRST, ACROSS_FIRST };
    for (int how : {LINES, DOWN_FIRST, ACROSS_FIRST}) {
        const auto at = [&](int x, int y) {
            if (how == LINES) return y * kGlowSide + x;
            int i = 0;
            for (int b = 0; b < 6; b++) i |= (y >> b & 1) << (2 * b + (how == ACROSS_FIRST)) | (x >> b & 1) << (2 * b + (how == DOWN_FIRST));
            return i;
        };
        // As Sony's: bright at the edges, brighter to the right and the bottom by a little, the
        // top one's two top corners (not quite alike) clear; and its colours in another order.
        const auto alpha = [](int x, int y, bool top) {
            if (top && y < 8 && (x < 8 - y || x > 56 + y)) return 0;
            const int in = x < y ? (x < 63 - y ? x : 63 - y) : (y < 63 - x ? y : 63 - x);
            return 230 - 6 * in + x / 16 + y / 16;
        };
        uint8_t top[kGlowPixels], middle[kGlowPixels], bottom[kGlowPixels], lone[kGlowPixels], a[1024] = {}, b[1024] = {};
        for (int i = 0; i < 256; i++) a[i * 4 + 3] = (uint8_t)i, b[i * 4 + 3] = (uint8_t)(255 - i);
        for (int y = 0; y < kGlowSide; y++)
            for (int x = 0; x < kGlowSide; x++) top[at(x, y)] = (uint8_t)alpha(x, y, true), middle[at(x, y)] = (uint8_t)(255 - alpha(x, y, false));
        const uint32_t down = downBits(top, a, middle, b, how == LINES);
        CHECK(down == (how == LINES ? 0xFC0u : how == DOWN_FIRST ? 0x555u : 0xAAAu), "the lights' order %d: %03X", how, (unsigned)down);
        turnGlow(top, down, bottom, lone);
        bool same = true;
        for (int y = 0; y < kGlowSide; y++)
            for (int x = 0; x < kGlowSide; x++)
                same &= bottom[at(x, y)] == top[at(x, 63 - y)] && lone[at(x, y)] == top[at(x, y < 32 ? y : 63 - y)];
        CHECK(same, "a bottom row's or a lone one's light, order %d", how);
        CHECK(how == LINES || !downBits(middle, b, middle, b, false), "an order read from two pictures alike");
    }
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    when();
    colours();
    lights();
    static const char* const kVersions[] = {"3.60", "3.61", "3.63", "3.65", "3.67", "3.68",
                                            "3.69", "3.70", "3.71", "3.72", "3.73", "3.74"};
    int others0 = -1;
    for (const char* v : kVersions) {
        const std::vector<uint8_t> d = readAll(std::string(argv[1]) + "/" + v + "/vs0/vsh/shell/ime_plugin.elf");
        CHECK(d.size() > 0x1000, "%s: no ime_plugin.elf", v);
        if (d.size() <= 0x1000) continue;
        const auto word = [&](size_t at) {
            uint32_t w = 0;
            if (at + 4 <= d.size()) memcpy(&w, &d[at], 4);
            return w;
        };
        const uint32_t ph = word(0x1C), off = word(ph + 4), at = word(ph + 8), size = word(ph + 16);
        int passcode = 0, others = 0;
        // Each keypad: how many parts, where their table is; each part 6 words, numbered from 0.
        for (size_t o = off; o + 8 <= off + size; o += 4) {
            const uint32_t n = word(o), table = word(o + 4) - at;
            if (n < 4 || n > 80 || (table & 3) || table >= size || table + n * 24 > size) continue;
            uint32_t i = 0;
            while (i < n && (word(off + table + i * 24) & 0xFF) == i) i++;
            if (i < n) continue;
            std::vector<KeySeen> k;
            for (i = 0; i < n; i++)
                if (!(word(off + table + i * 24) & 0xF00))  // a button (0x810077CC on 3.65), not a bar or a list
                    k.push_back({word(off + table + i * 24 + 4), word(off + table + i * 24 + 8)});
            if (!isPasscodeKeypad(k.data(), (int)k.size())) {
                others++;
                continue;
            }
            passcode++;
            for (i = 0; i < n; i++)  // width and height, 16 bits each
                CHECK(word(off + table + i * 24 + 4) >= kCodeBox || !word(off + table + i * 24 + 4) ||
                          word(off + table + i * 24 + 16) == ((uint32_t)(kGlowH + 10) << 16 | (uint32_t)(kGlowW + 10)),
                      "%s: a key's size", v);
            // Not with a key fewer, one more, or one already changed.
            CHECK(!isPasscodeKeypad(k.data(), (int)k.size() - 1), "%s: a key fewer", v);
            k.push_back(k[0]);
            CHECK(!isPasscodeKeypad(k.data(), (int)k.size()), "%s: a key more", v);
            k.pop_back();
            for (KeySeen& key : k)
                if (key.code == '5') key.picture = kKeyDark;
            CHECK(!isPasscodeKeypad(k.data(), (int)k.size()), "%s: another picture on 5", v);
        }
        glows(d, v);
        CHECK(passcode == 1, "%s: %d keypads taken for the passcode's", v, passcode);
        CHECK(others >= 10, "%s: only %d others found", v, others);
        CHECK(others0 < 0 || others == others0, "%s: %d others, %d before", v, others, others0);
        others0 = others;
    }
    printf("keys: the passcode's keypad and %d others on each firmware, %s\n", others0, g_bad ? "WRONG" : "only the passcode's dark, each press given its glow again");
    return g_bad != 0;
}
