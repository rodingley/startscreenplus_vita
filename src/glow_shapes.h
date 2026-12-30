// The light of a pressed notification at the panel's round corners: Sony's list glow has a
// top row's picture with its two top corners round, and these make the bottom row's and a
// lone one's of it (mode_icons.cpp). No system calls: tests/keys runs it.
#pragma once

#include <stdint.h>

const int kGlowSide = 64;
const uint32_t kGlowPixels = kGlowSide * kGlowSide;

// Which bits of a pixel's place in the picture's memory are how far down it is: laid out line
// by line, or in the GPU's own order, where down and across take turns bit by bit. Which of
// them comes first is read from the pictures: where a top row's differs from a middle one's
// is at the top alone, so turned upside down no such place is on another. 0: neither.
inline uint32_t downBits(const uint8_t* top, const uint8_t* topColours, const uint8_t* middle, const uint8_t* middleColours, bool lines) {
    if (lines) return (kGlowSide - 1) * kGlowSide;
    uint32_t found = 0;
    for (uint32_t bits = 0x555; bits <= 0xAAA; bits += 0x555) {
        bool differs = false, meets = false;
        for (uint32_t i = 0; i < kGlowPixels; i++) {
            const uint32_t t = i ^ bits;
            const bool here = topColours[top[i] * 4 + 3] != middleColours[middle[i] * 4 + 3];
            differs |= here;
            meets |= here && topColours[top[t] * 4 + 3] != middleColours[middle[t] * 4 + 3];
        }
        if (differs && !meets) {
            if (found) return 0;
            found = bits;
        }
    }
    return found;
}
// The bottom row's: the top one upside down; a lone one's: its lower half so.
inline void turnGlow(const uint8_t* top, uint32_t down, uint8_t* bottom, uint8_t* lone) {
    const uint32_t half = down & ~(down >> 1);  // (lines: the highest of its bits)
    uint32_t lower = half;
    while (lower & (lower - 1)) lower &= lower - 1;
    for (uint32_t i = 0; i < kGlowPixels; i++) {
        bottom[i] = top[i ^ down];
        lone[i] = i & lower ? bottom[i] : top[i];
    }
}
