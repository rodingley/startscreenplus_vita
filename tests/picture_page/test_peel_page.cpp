// The Peel Background page's rules (src/peel_page.h) and its order, run by every
// make through a user's taps: each as Sony's Start Screen page has it, from the
// addresses beside them. The page of the morning of 27 December is run too: it
// showed the photo behind the camera while another was in use, set the photo
// before one was picked, and kept its check mark under the second page.
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

typedef int SceUID;
typedef unsigned int SceSize;
#include "peel_page.h"
#include "picture_page.h"

static int g_failed;
static void want(bool ok, const char* what, int seed = 0) {
    if (!ok && ++g_failed <= 20) std::printf("peel page: FAILED: %s (%d)\n", what, seed);
}

enum End { PICKED, CANCELLED, GONE };  // the photo list's: GONE, a photo that isn't there any more
struct Page {
    bool asItWas;
    int chosen;     // saved
    bool photo;     // one was made before
    int tapped = -1;
    bool second = false, list = false, wait = false;
    PeelSelect select = PeelSelect();

    void tap(int wallpaper) {
        const PeelTap t = peelTap(wallpaper, true);
        if (t == TAP_LIST) {
            if (asItWas && photo) chosen = WALLPAPER_OWN;
            list = true;
        } else if (t == TAP_SECOND) {
            tapped = wallpaper;
            second = true;
        } else {
            chosen = wallpaper;
        }
    }
    void listOver(End end) {
        list = false;
        chosen = afterPhoto(chosen, end == PICKED);
        photo |= end == PICKED;
    }
    void press() { wait |= peelPressed(select) == PEEL_WAIT; }
    void tick(bool saves) {
        if (peelSelect(select) != PEEL_SET) return;
        want(wait, "Please wait is on before it's set");
        if (saves) chosen = tapped;
        wait = second = false;
    }
    bool photoShown() const { return asItWas ? photo : photo && boxShows(WALLPAPER_OWN, chosen); }
    int mark() const { return asItWas ? chosen : markOn(chosen, second); }
};

// What is wrong with a page after a user's taps, or NULL.
static const char* walk(unsigned seed, bool asItWas) {
    srand(seed);
    Page p = {asItWas, rand() % 3, false};
    p.photo = p.chosen == WALLPAPER_OWN || rand() % 2;
    for (int i = 0; i < 12; i++) {
        const int was = p.chosen, tap = kPeelOrder[rand() % kPeelChoices].wallpaper;
        p.tap(tap);
        if (p.chosen != was) return "a tap alone sets nothing";
        if (p.list != (tap == WALLPAPER_OWN) || p.second == p.list) return "the photo's box opens the list, another the second page";
        if (p.list) {
            const End end = (End)(rand() % 3);
            p.listOver(end);
            if (p.chosen != (end == PICKED ? (int)WALLPAPER_OWN : was)) return "only a photo that is made is set";
        } else {
            if (p.mark() != kNoMark) return "no check mark under the second page";
            const int does = rand() % 3;  // back, Select, Select twice with a card that can't be written
            if (does == 0) p.second = false;
            for (int k = 0; k < does; k++) p.press();
            for (int k = 0; k < 6; k++) p.tick(does == 1);
            if (p.second || p.wait) return "it ends on the first page, with nothing over it";
            if (p.chosen != (does == 1 ? tap : was)) return "Select sets it, back and an error don't";
        }
        if (p.mark() != p.chosen) return "the check mark on the one in use";
        if (p.photoShown() != (p.chosen == WALLPAPER_OWN)) return "the photo only while it is the one in use";
    }
    return NULL;
}

// The home screen's box from Theme & Background's opening on: the thread's steps
// and the page's, in any order, with either picture there or not, and both made
// again. What is drawn is never one the thread writes.
static const char* box(unsigned seed, int* small) {
    srand(seed);
    int home = PICTURE_ASKED, package = PICTURE_ASKED, worn = -1,  again = rand() % 3;  // worn: 0 the picture itself, 1 the small one
    bool named = false, hasSmall = rand() % 2, hasHome = rand() % 4, shrinks = rand() % 4;
    for (int i = 0; i < 400; i++) {
        switch (rand() % 3) {
            case 0:  // the thread
                if (homeAsked(home, package)) {
                    if (worn >= 0) return "one that is drawn is written over";
                    if (rand() % 3) break;
                    named = true;
                    package = hasSmall ? PICTURE_MADE : PICTURE_NOT_MADE;
                } else if (home == PICTURE_ASKED && nameKnown(package)) {
                    // (without a small one, this one is made small, told first)
                    if (package == PICTURE_NOT_MADE && hasHome && shrinks) package = PICTURE_MADE;
                    home = hasHome ? PICTURE_MADE : PICTURE_NOT_MADE;
                }
                break;
            case 1: {  // the first page
                const bool one = boxOfSmall(WALLPAPER_HOME, package);
                const int is = one ? package : home;
                if (nameKnown(package) && !named) return "the name is there before it is told";
                if (is != PICTURE_MADE) worn = -1;
                else if (worn < 0) worn = one;
                if (worn == 1 && package != PICTURE_MADE) return "a small picture that isn't there";
                if (worn == 0 && (package != PICTURE_NOT_MADE || home != PICTURE_MADE)) return "the picture itself where the theme's belongs";
                break;
            }
            case 2:  // another theme, once both are there; each is asked for again when nothing draws it
                if (home == PICTURE_LEAVING && worn < 0) home = PICTURE_ASKED;
                if (package == PICTURE_LEAVING && worn < 0) package = PICTURE_ASKED;
                if (again && home != PICTURE_ASKED && home != PICTURE_LEAVING && rand() % 8 == 0) {
                    again--, home = package = PICTURE_LEAVING, named = false;
                    hasSmall = rand() % 2;
                }
                break;
        }
    }
    if (homeAsked(home, package) || home == PICTURE_LEAVING || again) return NULL;  // still at it
    *small += worn == 1;
    if (worn != (hasSmall || (hasHome && shrinks) ? 1 : hasHome ? 0 : -1)) return "the theme's small picture, or else the picture itself";
    return NULL;
}

int main() {
    // 0x8111C5FA: the theme that is on, the photo, Default.
    want(kPeelChoices == 3 && kPeelOrder[0].wallpaper == WALLPAPER_HOME && kPeelOrder[1].wallpaper == WALLPAPER_OWN &&
             kPeelOrder[2].wallpaper == WALLPAPER_DEFAULT, "the order");
    want(peelFirst(true) == 0 && kPeelOrder[peelFirst(false)].wallpaper == WALLPAPER_OWN, "without a theme: the photo and Default");
    for (int chosen : {(int)WALLPAPER_HOME, (int)WALLPAPER_DEFAULT, (int)WALLPAPER_OWN})
        want(boxShows(WALLPAPER_HOME, chosen) && boxShows(WALLPAPER_DEFAULT, chosen), "the other two always have their picture", chosen);
    want(pictureAlpha(WALLPAPER_OWN, 0) == 1, "a photo is there at once");
    want(pictureAlpha(WALLPAPER_HOME, 0) == 0 && pictureAlpha(WALLPAPER_DEFAULT, 150000) == 0.5f && pictureAlpha(WALLPAPER_HOME, 300000) == 1 &&
             pictureAlpha(WALLPAPER_HOME, 1ll << 40) == 1 && pictureAlpha(WALLPAPER_HOME, -5) == 0, "the others come up in 300 ms");
    want(peelTap(WALLPAPER_HOME, false) == TAP_SET && peelTap(WALLPAPER_OWN, false) == TAP_LIST, "without a second page");
    want(photoWordSize(9) == 0 && photoWordSize(10) == 20 && photoWordSize(12) == 20 && photoWordSize(13) == 0, "the photo's word");
    int was = 0;
    for (int i = 0; i < 20000; i++) {
        const char* wrong = walk(i, false);
        want(!wrong, wrong ? wrong : "", i);
        was += walk(i, true) != NULL;
    }
    want(was > 19000, "the page as it was is caught", was);
    want(!boxOfSmall(WALLPAPER_OWN, PICTURE_MADE), "the photo's box has the photo");
    for (int w : {(int)WALLPAPER_HOME, (int)WALLPAPER_DEFAULT})
        want(boxOfSmall(w, PICTURE_ASKED) && boxOfSmall(w, PICTURE_MADE) && !boxOfSmall(w, PICTURE_NOT_MADE),
             "the others wait for their small picture, and have the picture itself only without one", w);
    int small = 0;
    for (int i = 0; i < 20000; i++) {
        const char* wrong = box(i, &small);
        want(!wrong, wrong ? wrong : "", i);
    }
    want(small > 2000, "small pictures shown", small);
    if (g_failed) return 1;
    std::printf("peel page: 20000 users, all as on Sony's page; as it was %d of them weren't\n", was);
    return 0;
}
