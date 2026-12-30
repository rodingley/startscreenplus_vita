// The home screen's picture, read and made into the wallpaper's own file
// (home_picture.cpp). No PAF and no Vita calls: tests/home_picture runs all of
// it on the computer, on real, made-up and damaged files.
#pragma once
#include <stdint.h>

// A file, read from the start or from anywhere in it. read: the bytes read
// (fewer at the end), under 0 for an error.
struct HomeFile {
    int (*read)(void* ctx, uint32_t at, void* to, uint32_t n);
    void* ctx;
};
// Where the wallpaper's file is written, and read back for its small copy.
struct HomeOut {
    int (*write)(void* ctx, uint32_t at, const void* from, uint32_t n);
    int (*read)(void* ctx, uint32_t at, void* to, uint32_t n);
    void* ctx;
};

struct HomePage {
    char path[512];             // its picture, empty for one of Sony's waves
    int imageWidth, imageHeight;  // the picture's part of the file, 0 if not said
    int wave;                     // no picture: Sony's wave there, 0 to 31; -1 with one, or no such page
};
// Working memory for each.
const uint32_t kHomeDbWork = 16384;
const uint32_t kHomeMakeWork = 0x26000;  // 152 KB
const uint32_t kHomeConvertWork = 0x74000;  // 464 KB
const uint32_t kHomeWaveWork = 0x38000;  // 224 KB

// app.db's row for a home page (SQLite's own file format, read only):
// 1 read, 0 no such page, under 0 not readable now (being written, or damaged).
int homeReadPage(const HomeFile& db, int pageNo, uint8_t* work, HomePage* page);

// The wallpaper's file: 16 bytes ("SSPW", version 1, width, height, bytes a
// row), 256 colours (R, G, B, A), one byte a pixel, top row first; the picture
// at 960 x 544, then again at 480 x 272.
const uint32_t kHomeFileSize = 16 + 1024 + 960 * 544 + 16 + 1024 + 480 * 272;

// Every row calls idle (may be NULL); under 0 from it stops the work.
// 0, or under 0: -1 can't be read, -2 not a picture this reads, -3 damaged,
// -4 can't be written, -5 stopped.
// A picture that has its own 256 colours and size, as a theme's does, goes in as it is.
// For any other it's kHomeConvert, with nothing written: homeConvert makes that one, by
// the converter of a picked photo (picture_p8.h).
const int kHomeConvert = 1;
int homeMake(const HomeFile& in, const HomePage& page, const HomeOut& out, uint8_t* work, int (*idle)(void*), void* arg);
int homeConvert(const HomeFile& in, const HomePage& page, const HomeOut& out, uint8_t* work, int (*idle)(void*), void* arg);
// The same file of one of Sony's waves (home_wave.h): -2 for one it doesn't know.
int homeMakeWave(int wave, const HomeOut& out, uint8_t* work, int (*idle)(void*), void* arg);

// A theme's name (theme: its folder, as the registry has the one that is on), as
// Settings' theme pages show it: app.db's tbl_theme, in the system language (as the
// registry numbers them) or the theme's own. UTF-16, its end included in room;
// its length, 0 for one that isn't in the list, or -1 as above.
// package: that theme's small picture, as Sony's Themes list and Start Screen
// page have it (packageImageFilePath, Settings app 0x8111381A), its whole path;
// empty for none. A theme from the PlayStation Store is locked in its folder: SceShell
// keeps all of the one that is on, unlocked, in ur0:shell/theme (3.65: 0x5AFC, 0x520C).
int homeReadTitle(const HomeFile& db, const char* theme, int language, uint8_t* work, uint16_t* title, int room, char* package = 0,
                  int packageRoom = 0);

// Small pictures, for the settings page (picture_page.cpp): R, G, B, A for each pixel, top
// row first, a row a multiple of eight pixels (the GPU's). 0, or under 0 as above.
struct SmallSize {
    int w, h;
};
// First, read as it is, a texture (id) in one of Sony's resource files (size bytes, all of
// it in the working memory): 256 colours, then a byte a pixel.
const uint32_t kSmallRoom = 1024 + 480 * 272;
int smallTexture(const HomeFile& rco, uint32_t size, uint32_t id, uint8_t* out, SmallSize* is, uint8_t* work);
// And one of those textures, unpacked already (a GIM, n bytes), into room bytes.
int smallGim(const uint8_t* gim, uint32_t n, uint8_t* out, uint32_t room, SmallSize* is);
// Made, all of them alike, at the size Sony's Start Screen pages show them largest or
// smaller: the middle of a picture file (PNG or DDS), in this shape.
// bar: as it is behind the status bar's black, for the home screen's.
const int kThumbW = 360, kThumbH = 204;
const uint32_t kThumbSize = kThumbW * kThumbH * 4;
const uint32_t kThumbWork = 0x118000;  // 1120 KB of working memory
int thumbImage(const HomeFile& file, uint8_t* out, uint8_t* work, int (*idle)(void*), void* arg, SmallSize to = {kThumbW, kThumbH}, bool bar = false);
// Of a wallpaper's file, as Sony's page shows a photo: its middle, in the screen's shape.
// (Not its own small copy: that is half the peel's.)
int thumbPhoto(const HomeFile& file, uint8_t* out, uint8_t* work, int (*idle)(void*), void* arg, SmallSize to, bool bar = false);
// Of one already in memory, is big (palette: one of smallTexture's); out can be made itself.
int thumbSmaller(const uint8_t* made, SmallSize is, bool palette, uint8_t* out, uint8_t* work, int (*idle)(void*), void* arg, SmallSize to);
// Of one of Sony's textures, as smallTexture finds it (out: kThumbSize bytes): at its own
// size when it is smaller than the box (Sony's blue is 120 x 68), which PAF then fills.
int thumbTexture(const HomeFile& rco, uint32_t size, uint32_t id, uint8_t* out, SmallSize* is, uint8_t* work, int (*idle)(void*), void* arg);
int thumbWave(int wave, uint8_t* out, uint8_t* work, int (*idle)(void*), void* arg);
