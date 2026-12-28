// A picture made into the own-picture file (own_picture.h): turned the right
// way up, cropped to the screen's shape, scaled, and cut down to 256 colours
// with dithering. No system calls: the same code runs on the Vita and in the
// host test (tests/own_picture).
#pragma once

#include <stdint.h>

// A picture in the shape of a theme's (960 x 512) is shown as Sony shows a theme's
// start screen picture: under the status bar, all of it, so the two line up. Its top
// row goes on behind the bar. Any other shape fills the 960 x 544 of the screen.
// (Within a pixel each way: a photo decoded at half its size is rounded.)
const int kPictureBar = 32;
inline bool themeShape(int width, int height) {
    const int64_t off = (int64_t)width * 512 - (int64_t)height * 960;
    return height >= 64 && off <= 960 + 512 && off >= -(960 + 512);
}

// How wide a picture is when it is as high as the screen's 544, when that is wider
// than the screen: Sony's start screen shows the middle of it. 0 for any other, and
// for one so wide that squeezed to 960 it would lose too much.
const int kPictureWidest = 1440;
inline int wholeWidth(int width, int height) {
    if (width < 1 || height < 1) return 0;
    const int64_t w = ((int64_t)width * 544 * 2 + height) / (2 * (int64_t)height);
    return w >= 962 && w <= kPictureWidest ? (int)w : 0;
}

struct RgbaPicture {
    const uint8_t* pixels;  // red, green, blue, alpha
    int width, height;
    int pitch;        // bytes a row
    int orientation;  // as a photo's EXIF says, 1 to 8 (anything else is 1)
};

const int kPictureWork = 384 * 1024;  // bytes of memory it works in

// Writes kOwnPictureSize bytes to out; out and work (kPictureWork bytes) are
// aligned to 4. False, with nothing written, when the picture makes no sense.
// shown: 0, or its wholeWidth for the file with nothing cut off its sides.
bool makeOwnPicture(const RgbaPicture& in, uint8_t* out, void* work, int shown = 0);

// The same for a picture that isn't in memory (the home screen's: home_picture_read.cpp),
// and into a file: its rows as the screen has them, 0 to 543, each red, green and blue in
// a word. They are asked for from the top down several times over: a row before the last
// one is the beginning of the next time.
struct PictureRows {
    bool (*read)(void* ctx, int y, uint32_t* rgb);  // 960 words; false: it stops there
    bool (*write)(void* ctx, uint32_t at, const void* from, uint32_t n);
    void* ctx;
};
// kOwnPictureSize bytes are written, in parts, unless it stops: then false.
bool makePicture(const PictureRows& rows, void* work, int shown = 0);

// The size to decode a width x height picture at: all of it, or the smallest
// half, quarter or eighth that covers the screen. PAF makes those of a photo
// in the memory of the result; any other size takes up to three times that.
void ownPictureDecodeSize(int width, int height, int orientation, int* outW, int* outH);

// The next size to try when there wasn't the memory for *w x *h: an eighth
// smaller, or the half, quarter and so on that comes before that. False when
// it would be too small to look like anything.
bool ownPictureSmallerSize(int width, int height, int* w, int* h);
