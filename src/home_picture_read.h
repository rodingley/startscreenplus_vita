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
int homeMake(const HomeFile& in, const HomePage& page, const HomeOut& out, uint8_t* work, int (*idle)(void*), void* arg);
// The same file of one of Sony's waves (home_wave.h): -2 for one it doesn't know.
int homeMakeWave(int wave, const HomeOut& out, uint8_t* work, int (*idle)(void*), void* arg);

// The name of the theme a picture belongs to (its file's path), as Settings'
// theme pages show it: app.db's tbl_theme, in the system language (as the
// registry numbers them) or the theme's own. UTF-16, its end included in room;
// its length, 0 for a picture that is no theme's, or -1 as above.
// package: that theme's small picture, as Sony's Themes list and Start Screen
// page have it (packageImageFilePath, Settings app 0x8111381A), its whole path;
// empty for none.
int homeReadTitle(const HomeFile& db, const char* picture, int language, uint8_t* work, uint16_t* title, int room, char* package = 0,
                  int packageRoom = 0);

// Small pictures, for the settings page (picture_page.cpp): 256 colours (R, G,
// B, A), then a byte a pixel, top row first. 0, or under 0 as above.
const uint32_t kSmallRoom = 1024 + 480 * 272;  // room for any of them
struct SmallSize {
    int w, h;
};
// Read as they are: a wallpaper file's own small copy, and a texture (id) in
// one of Sony's resource files (size bytes, all of it in the working memory).
int smallCopy(const HomeFile& file, uint8_t* out, SmallSize* is);
int smallTexture(const HomeFile& rco, uint32_t size, uint32_t id, uint8_t* out, SmallSize* is, uint8_t* work);
// And one of those textures, unpacked already (a GIM, n bytes), into room bytes.
int smallGim(const uint8_t* gim, uint32_t n, uint8_t* out, uint32_t room, SmallSize* is);
// Made, at the size Sony's Start Screen pages show them largest: of a picture
// file (PNG or DDS; the middle of it, in this shape), and of one of Sony's waves.
const int kThumbW = 360, kThumbH = 204;
const uint32_t kThumbSize = 1024 + kThumbW * kThumbH;
const uint32_t kThumbWork = 0x118000;  // 1120 KB of working memory
// (to: another size, no larger. Its rows are a multiple of eight bytes, as the GPU's.)
int thumbImage(const HomeFile& file, uint8_t* out, uint8_t* work, int (*idle)(void*), void* arg, SmallSize to = {kThumbW, kThumbH});
int thumbWave(int wave, uint8_t* out, uint8_t* work, int (*idle)(void*), void* arg);
