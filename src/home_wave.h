// One of Sony's built-in waves as a still picture (home_wave.cpp). No PAF and
// no Vita calls: tests/home_picture draws all of them on the computer.
#pragma once
#include <stdint.h>

const int kWaveCount = 31;           // 0 to 30, as app.db and Sony's themes number them
const uint32_t kWaveWork = 0x20000;  // 128 KB

struct Wave;  // in the working memory

// Its sea, light and sky, worked out once; NULL when there is no such wave.
// idle: called now and then (may be NULL), under 0 from it stops, NULL too.
// width x height: how many pixels the whole screen is drawn in, 960 x 544 at
// most (fewer for a small picture of the wave).
Wave* waveSetUp(int type, uint8_t* work, int (*idle)(void*), void* arg, int width = 960, int height = 544);
// A row of the screen, width pixels, row 0 the top: R, G, B, 0 to 1.
void waveRow(Wave* wave, int row, float* rgb);
