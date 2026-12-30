// The start screen's "Your Picture" wallpaper: picked in the Settings app with
// Sony's own picture list (the one Theme & Background > Start Screen opens),
// then made into a small file SceShell can show without decoding anything.
#pragma once

#include <stdint.h>

#include "settings.h"

#define OWN_PICTURE_FILE PICTURE_DIR "/own_picture.p8"
// The same picture with nothing cut off its sides, squeezed to the file's width: only
// for one wider than the screen. Shown while Sony's own setting has that photo on the
// start screen (wallpaper.cpp), as Sony's page is the middle of a whole photo.
#define OWN_PICTURE_WHOLE_FILE PICTURE_DIR "/own_picture_whole.p8"

// The file: two pictures one after the other, 960 x 544 and then 480 x 272
// (for when the first one's memory can't be had). Each is this header, 256
// colours of 4 bytes (red, green, blue, 255) and stride x height bytes, one a
// pixel, top row first. Little-endian, as the Vita is.
struct OwnPictureHeader {
    char magic[4];     // "SSPW"
    uint16_t version;  // 1
    uint16_t shown;    // how wide it is shown on the screen, 544 high; 0: 960
    uint16_t width;
    uint16_t height;
    uint32_t stride;  // bytes a row
};
const int kOwnPictureW = 960, kOwnPictureH = 544;
const int kOwnPictureRecord = 16 + 256 * 4 + kOwnPictureW * kOwnPictureH;
const int kOwnPictureSmall = 16 + 256 * 4 + (kOwnPictureW / 2) * (kOwnPictureH / 2);
const int kOwnPictureSize = kOwnPictureRecord + kOwnPictureSmall;  // 654880

enum OwnPictureResult {
    OWN_PICTURE_DONE,       // the new picture is saved
    OWN_PICTURE_CANCELLED,  // closed without picking one
    OWN_PICTURE_FAILED,     // Sony's error box says so, the log why
};

// Opens Sony's picture list over the Settings app, after so many frames and on
// its UI thread, so any of its threads can call this. False when it can't, or
// one is open: done is then never called. Otherwise done is called once, on the
// UI thread, when the picture is saved or it's clear that none will be.
// Cancelled or failed, the picture picked before is untouched. Only for the
// Settings app.
bool ownPicturePick(int frames, void (*done)(OwnPictureResult result, void* arg), void* arg);

// Whether one is being picked, from the call above until its done.
bool ownPicturePicking();

// Sony's "Please wait..." over the Settings app, and its box for an error with
// the error's number. On its UI thread.
void sonysWait(bool on);
void sonysError(int code);

// The 8 MB more a photo needs in the Settings app, once as long as it runs: there is this
// plugin's page and Sony's own Start Screen page (0x811140EE), and whichever asks first, the
// other uses the same. ask: Sony's function, on the UI thread, where both ask. 0 or an error.
class PhotoMemory {
public:
    template <class Ask>
    int have(Ask ask) {
        if (m_there) return 0;
        const int rc = ask();
        m_there = rc >= 0;
        return rc;
    }
    bool there() const { return m_there; }

private:
    bool m_there = false;
};
const int kPhotoMemory = 8 << 20;
// Sony's page asks (settings_page.cpp).
int sonysPhotoMemory(int (*ask)(int size, int unknown), int size, int unknown);

// Whether a picture has been picked before (the file is there, whole).
bool ownPictureThere();
