// An AAC song as YouTube Music homebrew keeps it (ADTS: one AAC frame after
// another, each with a small header) put in an M4A file with its title and
// cover, the kind Sony's Music app takes (m4a.cpp). The sound itself is copied
// as it is, not made again.
#pragma once
#include <stdint.h>

struct M4aTags {
    const char* title;   // UTF-8, as the rest; "" for none
    const char* artist;
    const char* album;
};

struct M4aInfo {
    uint32_t frames;    // AAC frames, 1024 samples each
    uint32_t rate;      // samples a second, as the frames' headers say
    uint32_t channels;
    uint32_t seconds;
    uint32_t skipped;   // bytes of the AAC file that aren't in a frame
    uint32_t cover;     // the cover's bytes, 0 for none
    uint32_t size;      // the M4A file's
};

enum M4aResult {
    M4A_DONE,
    M4A_NOT_AAC,  // not a file of AAC-LC frames, one or two channels, 8 to 48 kHz
    M4A_FILE      // a file couldn't be read or written
};

const int M4A_WORK = 64 * 1024;        // working memory, whatever the song's length
const int M4A_WORK_FAST = 208 * 1024;  // or this much, for bigger pieces and one read less

// Writes out from the AAC file aac and the JPEG file cover (one that isn't
// there, or isn't a JPEG, is left out). The AAC file is read three times: to
// count its frames, for their sizes, and for the sound, so the M4A's index
// can be at its start, as iTunes puts it. With M4A_WORK_FAST the sizes are kept
// from the first time (up to 12 minutes of sound): it is read twice. What is at
// out when it isn't M4A_DONE is of no use.
M4aResult makeM4a(const char* aac, const char* cover, const M4aTags& tags, const char* out, uint8_t* work,
                  int workSize, M4aInfo* info);
