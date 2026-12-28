// Where our picture has to lie so that Sony's page turn shows it as the
// passcode screen does (wallpaper.cpp). Plain numbers: tests/wallpaper runs it.
//
// With a photo of the user's own on the start screen, SceShell gives the page
// turn the part of the photo's texture that is the page (3.65: 0x23B7A8): the
// texture's sides are powers of two (1024 x 1024 for 960 x 544), the photo
// keeps its own shape, and its middle is used. PAF draws the picture behind
// with that same part of it, times the picture's own scale. Sony's blue has
// nothing in it to see that by; a picture is stretched, and lies too low.
// With a theme or Sony's own start screen that part is the whole: nothing to do.
//
// So every picture, whichever it is, is as wide as that photo in memory: one made of a
// photo as wide with nothing cut off (own_picture.h, OWN_PICTURE_WHOLE_FILE), any other
// with room at its sides. Its middle is the photo's middle then, to the pixel.
#pragma once

// part: x, y, width and height, of a texture's 0 to 1.
struct PeelFit {
    int first, rows;     // the rows of ours the surface is said to have: from this one (can be before it), so many
    float across, down;  // its scale
};

// How wide that photo is when it's as high as the screen, where the page is 960 of it:
// the same is cut off both its sides.
inline float peelPhotoWide(const float* part) { return 960 * (1 + 2 * part[0] / part[2]); }
// (Sony cuts both the photo's height and its page's width to whole pixels: under half a
// percent off, for one 1440 wide.)
inline bool samePhotoWide(float a, float b) { return a - b <= a / 200 && b - a <= a / 200; }

inline bool peelPartWhole(const float* part) {
    return part[0] == 0 && part[1] == 0 && part[2] == 1 && part[3] == 1;
}

// Ours: h rows, as wide as the photo, whose first bar are under the status bar. False when
// part makes no sense, or the photo is so long that it can't be done.
inline bool peelFit(const float* part, int h, int bar, PeelFit* fit) {
    const float x = part[0], y = part[1], pw = part[2], ph = part[3];
    // (the comparisons are false for what isn't a number)
    if (!(x >= 0 && y >= 0 && pw >= 0.01f && ph >= 0.01f && x + pw <= 1.001f && y + ph <= 1.001f)) return false;
    const float seen = (float)(h - bar), top = bar - seen * y / ph;
    fit->first = (int)(top + 4096.5f) - 4096;
    fit->rows = h - fit->first;
    if (fit->first < -3500 || fit->rows > 4096 || fit->rows < 1) return false;
    fit->across = 1 / (pw + 2 * x);
    fit->down = seen / (ph * fit->rows);
    return true;
}
