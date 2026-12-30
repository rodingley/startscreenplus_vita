// The Wallpaper setting's Home Screen choice: the file of a home page's picture
// (home_picture_file.cpp), made by SceShell as the home screen changes
// (home_picture.cpp) and by the Settings app as the choice is set
// (settings_page.cpp), at the same time if it comes to that.
#pragma once

#include <stdint.h>

#include "home_picture_read.h"
#include "settings.h"

// The file wallpaper.cpp shows for Home Screen (its format: home_picture_read.h).
// Not there: the page has no picture (one of Sony's waves) or it isn't made
// yet, and Sony's own blue stays.
#define HOME_PICTURE_FILE PICTURE_DIR "/wallpaper_home.p8"
// What it was made from, in a line: "2 <the picture's path> ..." (1 before 2.1) or "1 wave <n>".
#define HOME_PICTURE_FROM PICTURE_DIR "/wallpaper_home.txt"
const int kHomeLine = 640;  // room for the line
// The last few that were there before, each with its line (.txt): a theme that is chosen again,
// or a page gone back to, has its picture at once. SceShell's alone.
#define HOME_KEPT PICTURE_DIR "/wallpaper_kept"
const int kHomeKept = 3;

struct HomeMaker {
    const char* half;    // where it's written until it is whole: a file of each one's own
    bool knowsPage;      // SceShell knows the page shown: its picture replaces another made meanwhile
    bool (*wanted)();    // false: stop, another choice was made
};
// The file for that home page (from 0), unless it is there already. True when
// one was put there. Only from one thread of a process, not its UI thread.
bool homePictureMake(const HomeMaker& who, int page);

// For the settings page (picture_page.cpp): the home screen's box, its picture
// made once and kept, so it's there as the page opens.
#define HOME_BOX_FILE PICTURE_DIR "/home_box.p8"
// The page it is of and the picture there, the small one of the theme that is on (no
// path: it has none), and what each is, in a line as
// above, the small one's empty without its file.
struct HomeBox {
    HomePage page, package;
    char line[kHomeLine], packageLine[kHomeLine];
    bool there;  // the page's own picture's file
};
// The page's number from 0, or under 0 (app.db can't be read now), and the name
// of the theme that is on (its folder) in the system language. followed: that choice is in use. anyName:
// a list of themes that can't be read is none.
int homeBoxFind(const HomeFile& db, bool followed, const char* theme, int language, bool anyName, uint8_t* work, HomeBox* box, uint16_t* name, int room);
bool homeBoxSame(const HomeBox& a, const HomeBox& b);
// The small picture of that line: 0 read, 1 to be made, under 0 none can be.
int homeBoxRead(const char* line, uint8_t* out, SmallSize* is, uint8_t* work, int (*idle)(void*), void* arg);
void homeBoxKeep(const char* line, const uint8_t* picture);  // kThumbSize bytes
