// Start Screen Plus's Peel Background page in Sony's Settings app, as Sony's
// own Start Screen page beside it (picture_page.cpp). settings_page.cpp puts it
// in Settings' layout and keeps the setting.
#pragma once

#include <stdint.h>

#include "settings.h"

// The page and the one that shows a choice before it's set, in Settings'
// layout, each with the one row that is filled here.
#define PICTURE_PAGE_ID "ssp_wallpaper_page"
#define PICTURE_ROW_ID "ssp_wallpaper_pictures"
#define PICTURE_SET_PAGE_ID "ssp_wallpaper_confirm"
#define PICTURE_SET_ROW_ID "ssp_wallpaper_set"

// The choices in the order of Sony's page (0x8111C5FA: the theme that is on, the
// photo, Default), left to right on the page, and down in the list there is without
// it: each one's name (settings_words.h) and setting. The home screen's has its
// theme's name when it has one. This is the only place with their order.
#define PEEL_ORDER(CHOICE)         \
    CHOICE("wallpaper_home", "0")    \
    CHOICE("wallpaper_own", "2")     \
    CHOICE("wallpaper_default", "1")
struct PeelChoice {
    int wallpaper;
    const char* word;
};
#define PEEL_CHOICE(name, value) {value[0] - '0', name},
constexpr PeelChoice kPeelOrder[] = {PEEL_ORDER(PEEL_CHOICE)};
#undef PEEL_CHOICE
const int kPeelChoices = sizeof(kPeelOrder) / sizeof(kPeelOrder[0]);
static_assert(WALLPAPER_OWN == 2 && WALLPAPER_DEFAULT == 1 && WALLPAPER_HOME == 0, "PEEL_ORDER's settings");

// What each part of Sony's template 0xA3DEB845 wears, as Sony's page has it
// (Settings app 0x81118E40 and 0x8111FBA2 on). PAF draws them in the template's
// order, the last one on top; tests/picture_page holds this against that.
enum PartWears { WEARS_PICTURE, WEARS_CAMERA, WEARS_CHECK, WEARS_FRAME };
struct PartLook {
    uint32_t id;
    PartWears wears;
};
constexpr PartLook kLooks[] = {
    {0xD4D9295C, WEARS_PICTURE},  // plane
    {0x606CE998, WEARS_CAMERA},   // plane
    {0xCB07092B, WEARS_CHECK},    // plane
    {0xE5F00D8C, WEARS_FRAME},    // button: a frame, clear inside
};
constexpr uint32_t partThat(PartWears what) {
    for (const PartLook& l : kLooks)
        if (l.wears == what) return l.id;
    return 0;
}

struct PicturePageSetting {
    int (*chosen)();                          // WALLPAPER_*, as the page shows it
    int (*choose)(int wallpaper);             // saved, or Sony's photo list opened: under 0 not
    const char16_t* (*word)(const char* id);  // in the system language
    int (*language)();                        // the registry's number for it
};

// Before each layout: whether the page can be shown (else the choices are a
// list). UI thread.
bool picturePageReady();
// Theme & Background was laid out with the page in it: from now on it is
// filled whenever it opens. Any thread.
void picturePageWatch(const PicturePageSetting& setting);
// Another picture was picked: its small picture is made again. UI thread.
void picturePageNewPicture();
// The home screen's page (from 0) whose picture the page shows for that choice.
int picturePageHome();
// Settings is closing its pages for good.
void picturePageStop();
