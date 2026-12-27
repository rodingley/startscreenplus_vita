// A picture made into the own-picture file (own_picture.h): turned the right
// way up, cropped to the screen's shape, scaled, and cut down to 256 colours
// with dithering. No system calls: the same code runs on the Vita and in the
// host test (tests/own_picture).
#pragma once

#include <stdint.h>

struct RgbaPicture {
    const uint8_t* pixels;  // red, green, blue, alpha
    int width, height;
    int pitch;        // bytes a row
    int orientation;  // as a photo's EXIF says, 1 to 8 (anything else is 1)
};

const int kPictureWork = 384 * 1024;  // bytes of memory it works in

// Writes kOwnPictureSize bytes to out; out and work (kPictureWork bytes) are
// aligned to 4. False, with nothing written, when the picture makes no sense.
bool makeOwnPicture(const RgbaPicture& in, uint8_t* out, void* work);

// The size to decode a width x height picture at: all of it, or the smallest
// half, quarter or eighth that covers the screen. PAF makes those of a photo
// in the memory of the result; any other size takes up to three times that.
void ownPictureDecodeSize(int width, int height, int orientation, int* outW, int* outH);

// The next size to try when there wasn't the memory for *w x *h: an eighth
// smaller, or the half, quarter and so on that comes before that. False when
// it would be too small to look like anything.
bool ownPictureSmallerSize(int width, int height, int* w, int* h);
