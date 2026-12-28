// A big PNG, read a row at a time in little memory (own_picture.cpp). PAF
// unpacks one whole: 33 MB for 3840 x 2160, of the 10 there are. No system
// calls: tests/own_picture runs it on the computer, on damaged files too.
#pragma once

#include <stdint.h>

// A file, read from anywhere in it: the bytes read, under 0 for an error.
struct PngFile {
    int (*read)(void* ctx, uint32_t at, void* to, uint32_t n);
    void* ctx;
};

const int kBigPngW = 960, kBigPngH = 544;
const int kBigPngWidest = 1440;  // kPictureWidest
const uint32_t kBigPngSize = kBigPngWidest * kBigPngH * 4;
const int kBigPngSide = 16384;  // the longest side it reads
const uint32_t kBigPngWork = 4096 + 32768 + 2 * (kBigPngSide * 8 + 8) + 512 * 1024 / 8;  // bytes of memory it works in

// Its size, when it's a PNG this reads (any kind but interlaced ones).
bool bigPngSize(const PngFile& f, int* width, int* height);
// The size it's read at: 960 x 512 in a theme's shape, 544 high for one with a
// wholeWidth (picture_p8.h), and 960 x 544, its middle, for any other.
void bigPngAt(int width, int height, int* outW, int* outH);
// It at that size: red, green, blue and 255, over black where it's see-through. For a picture at least that big, both
// ways. out and work are aligned to 8. False: damaged, or none this reads.
bool bigPngRead(const PngFile& f, uint8_t* out, uint8_t* work);
