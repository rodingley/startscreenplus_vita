// The panels' colours on the passcode screen (wallpaper_passcode.cpp). No system
// calls: tests/keys runs it.
#pragma once

#include <stdint.h>

struct PanelColours {  // the start screen's panels': red, green, blue, alpha, 0 to 1
    float bg[4], text[4], edge[4];  // (edge: the outline's)
};

// One colour (R, G, B, 0 to 1, times its alpha) over another, as bytes.
inline void overIn(const float* top, float topA, const float* under, float underA, uint8_t* to) {
    const float rest = underA * (1 - topA), a = topA + rest;
    for (int i = 0; i < 3; i++) to[i] = (uint8_t)(a > 0 ? (top[i] * topA + under[i] * rest) / a * 255 + 0.5f : 0);
    to[3] = (uint8_t)(a * 255 + 0.5f);
}
// A colour of the music panel's button plate (common_resource.rco 0x74319925) with the text's
// colour on it, over the panel's background: what one of those buttons is on its panel. The
// plate's black is its shadow, and what is clear is outside that: nothing is under either.
inline void plateIn(const uint8_t* was, const PanelColours& p, uint8_t* to) {
    int most = was[0];
    for (int i = 1; i < 3; i++) most = was[i] > most ? was[i] : most;
    const float in = !was[3] ? 0 : most >= 0x30 ? 1 : most / (float)0x30;  // (its edge, half shadow)
    float c[3];
    for (int i = 0; i < 3; i++) c[i] = was[i] / 255.0f * p.text[i];
    overIn(c, was[3] / 255.0f * p.text[3], p.bg, p.bg[3] * in, to);
}
// The bar behind the words (ime_plugin.rco 0xBDED84DD: black, 39 of 255, and its bottom line,
// 106): the panel's background and the panel's outline (rodi, 30 Dec 2026), which has no
// background under it on the panels either.
const int kBarAlpha = 39;
inline void barIn(const uint8_t* was, const PanelColours& p, uint8_t* to) {
    const float* const c = was[3] > kBarAlpha ? p.edge : p.bg;
    overIn(c, was[3] ? c[3] : 0, c, 0, to);
}

// A number's sign without the blue Sony has round it (183EC6, up to 38 of 255): the number
// itself goes from 858BD3 to white, so what is on the way there from that blue is its edge.
// White, for the words' colour on it to be that colour alone.
inline void plainIn(const uint8_t* was, uint8_t* to) {
    const int blue = 0x18, number = 0x76;
    const int part = was[0] <= blue ? 0 : was[0] >= number ? 255 : (was[0] - blue) * 255 / (number - blue);
    to[0] = to[1] = to[2] = 255;
    to[3] = (uint8_t)((was[3] * part + 127) / 255);
}

// Which of a number's two signs these colours are of: the one at rest is white (244 and more in
// ime_plugin.rco, the same file on every firmware), the pressed one a light blue (214 at most).
inline bool restSign(const uint8_t* colours) {
    for (int i = 0; i < 256; i++) {
        const uint8_t* const c = colours + i * 4;
        if (c[3] >= 200 && c[0] >= 230 && c[1] >= 230 && c[2] >= 230) return true;
    }
    return false;
}

// The light of what is pressed takes the words' colour, white on Sony's own: PAF adds it to
// what is under it (BlendType 2 at the picture's +0x30), and light words' colour shows so.
// Added, a dark one would be nothing: it is laid over instead (1, as any picture is).
inline bool darkWords(const float* c) { return 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2] < 0.5f; }
inline void lightHow(void* obj, const float* words) {
    if (!obj) return;
    uint32_t& how = *(uint32_t*)((char*)obj + 0x30);
    how = (how & ~0xFu) | (darkWords(words) ? 1 : 2);
}

// What SceShell has for a theme that says no glow (3.65: 0x3BC572), and what there is without one: Sony's blue.
const uint8_t kSonysGlow[4] = {0x38, 0xB6, 0xFF, 0xFF};
inline bool sonysGlow(const uint8_t* rgb) { return rgb[0] == kSonysGlow[0] && rgb[1] == kSonysGlow[1] && rgb[2] == kSonysGlow[2]; }

// The outline round the button the D-pad is on: its colour as PAF keeps it for all of SceShell
// (3.65: 0x140BB8, red, green, blue, alpha), and it works out the rest itself (0x1A8996). Taken
// for another only where it is the one it should be, so nobody else's is ever changed.
const float kSonysOutline[4] = {0, 0xBF / 255.0f, 1, 1};
inline bool outlineIs(const float* c, const float* other) {
    for (int i = 0; i < 4; i++)
        if (c[i] - other[i] > 0.002f || other[i] - c[i] > 0.002f) return false;
    return true;
}
inline bool outlineTo(float* now, const float* from, const float* to) {
    if (!outlineIs(now, from)) return false;
    for (int i = 0; i < 4; i++) now[i] = to[i];
    return true;
}

// One of Sony's blue glows' colours (R, G, B, A) in another: as bright and as white as it was.
inline void glowIn(const uint8_t* was, const uint8_t* rgb, uint8_t* to) {
    int most = was[0], least = was[0], top = rgb[0];
    for (int i = 1; i < 3; i++) {
        most = was[i] > most ? was[i] : most;
        least = was[i] < least ? was[i] : least;
        top = rgb[i] > top ? rgb[i] : top;
    }
    for (int i = 0; i < 3; i++) to[i] = (uint8_t)(least + (top ? (most - least) * rgb[i] / top : 0));
    to[3] = was[3];
}
