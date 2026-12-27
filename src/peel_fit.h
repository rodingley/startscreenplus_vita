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
#pragma once

// part: x, y, width and height, of a texture's 0 to 1.
struct PeelFit {
    int first, rows;     // the rows of ours the surface is said to have: from this one (can be before it), so many
    float across, down;  // its scale
};

inline bool peelPartWhole(const float* part) {
    return part[0] == 0 && part[1] == 0 && part[2] == 1 && part[3] == 1;
}

// Ours: h rows of w, whose first bar are under the status bar. False when part
// makes no sense, or the photo is so long that it can't be done.
inline bool peelFit(const float* part, int w, int h, int bar, PeelFit* fit) {
    const float x = part[0], y = part[1], pw = part[2], ph = part[3];
    // (the comparisons are false for what isn't a number)
    if (!(x >= 0 && y >= 0 && pw >= 0.01f && ph >= 0.01f && x + pw <= 1.001f && y + ph <= 1.001f)) return false;
    const float seen = (float)(h - bar), middle = bar + seen / 2;
    // A photo wider than the screen has its part begin further right. A surface
    // can't begin before its rows do, so ours is shown that much bigger from its
    // middle, both ways alike: by 0.7% for a 16:9 photo, whose sides are 3.5 pixels.
    const float bigger = 1 + 2 * x / pw;
    if (!(bigger <= 2)) return false;
    const float top = middle - seen / 2 / bigger - seen * y / (bigger * ph);
    fit->first = (int)(top + 4096.5f) - 4096;
    fit->rows = h - fit->first;
    if (fit->first < -3500 || fit->rows > 4096 || fit->rows < 1) return false;
    fit->across = 1 / (bigger * pw);
    fit->down = seen / (bigger * ph * fit->rows);
    (void)w;
    return true;
}
