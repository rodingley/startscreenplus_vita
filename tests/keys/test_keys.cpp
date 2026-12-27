// The passcode screen's dark keys (src/passcode_keys.h), on every keypad and keyboard in
// each firmware's own ime_plugin.elf: exactly one of them, the one with the passcode's
// four boxes, is taken for the passcode's, and only while the start screen's passcode
// screen is open. Each of its keys is the size its glow is made for, and
// Sony's own code gives every key its own glow again as each press begins. Every make.
//
// usage: test_keys <folder of the firmwares>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "passcode_keys.h"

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

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    when();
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
