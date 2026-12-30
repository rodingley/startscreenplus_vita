#pragma once

#include <stdint.h>

// The passcode screen's keypad with the panels' buttons (or Sony's dark key): which keys it
// has and when it wears them (wallpaper_passcode.cpp). Apart
// from PAF, so tests/keys runs it on every keypad in every firmware's own
// ime_plugin.
//
// ime_plugin makes each keypad from a table of its own (3.65: 0x81009C4E; each key
// 0x810077AC: where it is, its code, its picture, its sign). Only the passcode's has
// the four boxes for the digits (0x81065518, used by 0x81016E34 alone): the ten
// numbers with the blue key, delete with the grey one, hide with the dark one. The
// three pictures are one size, and ime_plugin tells keys apart by them nowhere: they
// are asked for together, each time. A key's sign, its shadow, the focus round it
// and its press are apart from its picture.
//
// A pressed key's glow is a picture too, given by the key's code as each press begins
// (0x81016704). On those keys it is the glow of impose_plugin's previous, play and
// next (their style 0x0657A539): white, divided 3x3, added. PAF draws it 7 further out
// than its size on each side (the picture's margins), and on those buttons its size is
// the button's body, 106 x 46; a key is 320 x 80 with its body 5 in from each side.

struct KeySeen {
    uint32_t code, picture;
};

const uint32_t kKeyBlue = 0xE67DAF48, kKeyGrey = 0x9A7C387B, kKeyDark = 0x7CE71C88;  // ime_plugin.rco
const uint32_t kButtonGlow = 0x9B7BED4B;  // common_resource.rco
const float kGlowW = 320 - 2 * 5, kGlowH = 80 - 2 * 5;
const uint32_t kCodeDelete = 0x10001, kCodeHide = 0x10003, kCodeBox = 0x10700;       // four boxes from there
const int kPasscodeButtons = 16;

// These buttons, all there are side by side, are the passcode's keypad, as Sony makes it.
inline bool isPasscodeKeypad(const KeySeen* k, int n) {
    if (n != kPasscodeButtons) return false;
    uint32_t seen = 0;
    for (int i = 0; i < n; i++) {
        const uint32_t c = k[i].code, p = k[i].picture;
        const int bit = c >= '0' && c <= '9' && p == kKeyBlue ? (int)(c - '0')
                      : c == kCodeDelete && p == kKeyGrey     ? 10
                      : c == kCodeHide && p == kKeyDark       ? 11
                      : c >= kCodeBox && c < kCodeBox + 4     ? 12 + (int)(c - kCodeBox)
                                                              : -1;
        if (bit < 0 || (seen >> bit & 1)) return false;
        seen |= 1u << bit;
    }
    return true;
}

// What a widget draws, in the order it is drawn (libpaf, 3.65: Widget::OnDraw 0x154A4C): three
// words each, the last with the number PAF knows it by (GetDrawObj, 0x15F7F2). Everything in
// PAF finds one by that number, so where it is in the list is only what is on top.
typedef uint32_t Drawn[3];
inline uint32_t drawnNumber(const Drawn& d) { return d[2] << 0x15 >> 0x18; }
// under is drawn before over, each in the other's place if it was after. False if one isn't there.
inline bool drawUnder(Drawn* all, uint32_t n, uint32_t under, uint32_t over) {
    uint32_t u = n, o = n;
    for (uint32_t i = 0; i < n; i++) {
        if (u == n && drawnNumber(all[i]) == under) u = i;
        if (o == n && drawnNumber(all[i]) == over) o = i;
    }
    if (u == n || o == n) return false;
    for (int k = 0; k < 3 && u > o; k++) {
        const uint32_t was = all[u][k];
        all[u][k] = all[o][k];
        all[o][k] = was;
    }
    return true;
}

enum KeysStep { KEYS_LEAVE, KEYS_DARK, KEYS_SONYS };
// What to do now: whether the start screen's passcode screen is open, whatever is behind
// it, and whether the keypad is dark already.
// ime_plugin keeps the keypad for the next passcode anybody asks for, so it gets Sony's
// keys back a second after the screen has gone, once it has slid out of sight.
inline KeysStep keysStep(bool open, bool dark, int64_t now, int64_t* since) {
    if (open) {
        *since = 0;
        return dark ? KEYS_LEAVE : KEYS_DARK;
    }
    if (!dark) return KEYS_LEAVE;
    if (!*since) *since = now;
    return now - *since >= 1000000 ? KEYS_SONYS : KEYS_LEAVE;
}
