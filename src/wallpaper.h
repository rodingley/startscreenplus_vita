#pragma once

// The wallpaper behind the start screen's peel and behind the passcode screen
// (wallpaper.cpp), when Settings has Home Screen or an own picture. With
// Default nothing is loaded or changed here (the passcode screen's keys are dark with it
// too: wallpaper_passcode.cpp). All on SceShell's UI thread.

// From the start screen setup hook, after Sony's setup and settingsLoad(): the
// first one since the Vita started has its picture at once, read ahead of it.
void wallpaperScreen();
// The start screen's page is being deleted.
void wallpaperGone();
// What is behind the start screen's peel is also what is under the start screen.
bool wallpaperStays();
// Every time round SceShell's UI loop, after the start screen has gone too.
void wallpaperTick();
